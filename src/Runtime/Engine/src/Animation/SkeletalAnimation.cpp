#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Animation/InverseKinematics.h"
#include "Engivix/Animation/BlendSpace2D.h"
#include "Engivix/Animation/MotionMatching.h"
#include "Engivix/Animation/PhysicalHitReaction.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/DerivedDataCache.h"
#include "Engivix/Core/Log.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/matrix_decompose.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>
#include <nlohmann/json.hpp>

namespace Engivix {

    namespace {
        // Strips rig namespace prefixes (e.g. "mixamorig:Hips", "mixamorig5:Hips",
        // "Armature|Hips", "Rig:Spine") so any Mixamo/Blender/Maya animation plays
        // seamlessly on any matching humanoid skeleton without re-downloading or renaming.
        std::string NormalizeBoneNameForRetarget(const std::string& name) {
            size_t cut = 0;
            const size_t colonPos = name.rfind(':');
            if (colonPos != std::string::npos && colonPos + 1 < name.size()) {
                cut = std::max(cut, colonPos + 1);
            }
            const size_t pipePos = name.rfind('|');
            if (pipePos != std::string::npos && pipePos + 1 < name.size()) {
                cut = std::max(cut, pipePos + 1);
            }
            return (cut > 0) ? name.substr(cut) : name;
        }

        glm::mat4 ConvertAssimpMatrix(const aiMatrix4x4& from) {
            glm::mat4 to;
            to[0][0] = from.a1; to[1][0] = from.a2; to[2][0] = from.a3; to[3][0] = from.a4;
            to[0][1] = from.b1; to[1][1] = from.b2; to[2][1] = from.b3; to[3][1] = from.b4;
            to[0][2] = from.c1; to[1][2] = from.c2; to[2][2] = from.c3; to[3][2] = from.c4;
            to[0][3] = from.d1; to[1][3] = from.d2; to[2][3] = from.d3; to[3][3] = from.d4;
            return to;
        }

        void ReadNodeHierarchy(const aiNode* src, SkeletonNode& dest) {
            dest.Name = src->mName.data;
            dest.Transformation = ConvertAssimpMatrix(src->mTransformation);
            dest.Children.resize(src->mNumChildren);
            for (uint32_t i = 0; i < src->mNumChildren; ++i) {
                ReadNodeHierarchy(src->mChildren[i], dest.Children[i]);
            }
        }

        void CollectBoneLinesRecursive(
            const SkeletonNode& node,
            const std::unordered_map<std::string, glm::mat4>& transforms,
            std::vector<std::pair<glm::vec3, glm::vec3>>& outLines
        ) {
            auto parentIt = transforms.find(node.Name);
            if (parentIt != transforms.end()) {
                glm::vec3 parentPos = glm::vec3(parentIt->second[3]);
                for (const auto& child : node.Children) {
                    auto childIt = transforms.find(child.Name);
                    if (childIt != transforms.end()) {
                        glm::vec3 childPos = glm::vec3(childIt->second[3]);
                        outLines.push_back({ parentPos, childPos });
                    }
                    CollectBoneLinesRecursive(child, transforms, outLines);
                }
            } else {
                for (const auto& child : node.Children) {
                    CollectBoneLinesRecursive(child, transforms, outLines);
                }
            }
        }

        void CollectBoneNamesRecursive(
            const SkeletonNode& node,
            std::vector<std::string>& outNames,
            std::unordered_set<std::string>& visited
        ) {
            if (!node.Name.empty() && visited.find(node.Name) == visited.end()) {
                outNames.push_back(node.Name);
                visited.insert(node.Name);
            }
            for (const auto& child : node.Children) {
                CollectBoneNamesRecursive(child, outNames, visited);
            }
        }

        const aiScene* LoadAiSceneFromDiskOrVFS(
            Assimp::Importer& importer,
            const std::string& filepath,
            unsigned int flags,
            std::vector<uint8_t>& memBuf
        ) {
#ifdef AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS
            importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
#endif
            std::error_code ec;
            std::filesystem::path fp(filepath);
            if (fp.is_absolute() && std::filesystem::exists(fp, ec)) {
                return importer.ReadFile(fp.string(), flags);
            }
            std::string resolved = VFS::Resolve(filepath);
            if (!resolved.empty() && std::filesystem::exists(resolved, ec)) {
                return importer.ReadFile(resolved, flags);
            }
            if (std::filesystem::exists(fp, ec)) {
                return importer.ReadFile(filepath, flags);
            }
            memBuf = VFS::ReadFile(filepath);
            if (memBuf.empty() && !resolved.empty()) {
                memBuf = VFS::ReadFile(resolved);
            }
            if (!memBuf.empty()) {
                std::string animExt = std::filesystem::path(filepath).extension().string();
                if (!animExt.empty() && animExt.front() == '.') animExt.erase(0, 1);
                return importer.ReadFileFromMemory(memBuf.data(), memBuf.size(), flags, animExt.empty() ? nullptr : animExt.c_str());
            }
            return nullptr;
        }

        Ref<Skeleton> BuildSkeletonFromAiScene(const aiScene* scene) {
            if (!scene || !scene->mRootNode) return nullptr;
            auto skel = CreateRef<Skeleton>();
            skel->GlobalInverseTransform = glm::inverse(ConvertAssimpMatrix(scene->mRootNode->mTransformation));
            ReadNodeHierarchy(scene->mRootNode, skel->RootNode);

            // Traverse meshes in the EXACT same node-hierarchy order as Mesh::LoadFromFile
            // so Vertex::BoneIDs and Skeleton::BoneInfoMap::ID are guaranteed 100% identical
            // for multi-submesh FBX/glTF characters (e.g. Visor + Body).
            std::vector<const aiMesh*> orderedMeshes;
            orderedMeshes.reserve(scene->mNumMeshes);
            std::vector<bool> visitedMesh(scene->mNumMeshes, false);
            auto collectNodeMeshes = [&](auto& self, const aiNode* node) -> void {
                if (!node) return;
                for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
                    unsigned int meshIdx = node->mMeshes[i];
                    if (meshIdx < scene->mNumMeshes && scene->mMeshes[meshIdx] && !visitedMesh[meshIdx]) {
                        visitedMesh[meshIdx] = true;
                        orderedMeshes.push_back(scene->mMeshes[meshIdx]);
                    }
                }
                for (unsigned int c = 0; c < node->mNumChildren; ++c) {
                    self(self, node->mChildren[c]);
                }
            };
            collectNodeMeshes(collectNodeMeshes, scene->mRootNode);
            for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
                if (!visitedMesh[m] && scene->mMeshes[m]) {
                    orderedMeshes.push_back(scene->mMeshes[m]);
                }
            }

            for (const aiMesh* mesh : orderedMeshes) {
                if (!mesh) continue;
                for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
                    const aiBone* bone = mesh->mBones[b];
                    if (!bone) continue;
                    std::string boneName = bone->mName.C_Str();
                    if (!skel->HasBone(boneName)) {
                        BoneInfo info;
                        info.ID = skel->BoneCounter++;
                        info.OffsetMatrix = ConvertAssimpMatrix(bone->mOffsetMatrix);
                        skel->BoneInfoMap[boneName] = info;
                    }
                }
            }
            return skel;
        }

        nlohmann::json SerializeSkeletonNode(const SkeletonNode& node) {
            nlohmann::json j;
            j["Name"] = node.Name;
            std::vector<float> mat(16);
            for (int c = 0; c < 4; ++c) {
                for (int r = 0; r < 4; ++r) {
                    mat[c * 4 + r] = node.Transformation[c][r];
                }
            }
            j["Transform"] = mat;
            j["Children"] = nlohmann::json::array();
            for (const auto& ch : node.Children) {
                j["Children"].push_back(SerializeSkeletonNode(ch));
            }
            return j;
        }

        constexpr int kMaxSkeletonDepth = 128;

        void DeserializeSkeletonNode(const nlohmann::json& j, SkeletonNode& node, int depth = 0) {
            if (!j.is_object() || depth > kMaxSkeletonDepth) return;
            node.Name = j.value("Name", "");
            if (j.contains("Transform") && j["Transform"].is_array() && j["Transform"].size() == 16) {
                for (int c = 0; c < 4; ++c) {
                    for (int r = 0; r < 4; ++r) {
                        const auto& elem = j["Transform"][c * 4 + r];
                        if (elem.is_number()) {
                            node.Transformation[c][r] = elem.get<float>();
                        }
                    }
                }
            }
            node.Children.clear();
            if (depth < kMaxSkeletonDepth && j.contains("Children") && j["Children"].is_array()) {
                for (const auto& ch : j["Children"]) {
                    SkeletonNode childNode;
                    DeserializeSkeletonNode(ch, childNode, depth + 1);
                    node.Children.push_back(std::move(childNode));
                }
            }
        }

        Ref<AnimationClip> BuildClipFromAiAnimation(
            const aiScene* scene,
            unsigned int animIdx,
            const std::string& filepath,
            Ref<Skeleton> skeleton
        ) {
            if (!scene || animIdx >= scene->mNumAnimations || !scene->mAnimations[animIdx]) return nullptr;
            const aiAnimation* aiAnim = scene->mAnimations[animIdx];

            auto clip = CreateRef<AnimationClip>();
            clip->Name = aiAnim->mName.C_Str();
            if (clip->Name.empty()) {
                std::string stem = std::filesystem::path(filepath).stem().string();
                clip->Name = (scene->mNumAnimations > 1) ? (stem + "_Anim" + std::to_string(animIdx)) : stem;
            }
            clip->FilePath = filepath;
            clip->Duration = static_cast<float>(aiAnim->mDuration);
            clip->TicksPerSecond = (aiAnim->mTicksPerSecond != 0.0) ? static_cast<float>(aiAnim->mTicksPerSecond) : 25.0f;
            clip->SkeletonRef = skeleton ? skeleton : BuildSkeletonFromAiScene(scene);

            for (unsigned int c = 0; c < aiAnim->mNumChannels; ++c) {
                const aiNodeAnim* channel = aiAnim->mChannels[c];
                if (!channel) continue;
                std::string boneName = channel->mNodeName.C_Str();
                BoneChannel boneChannel;
                boneChannel.Name = boneName;

                boneChannel.Positions.reserve(channel->mNumPositionKeys);
                for (unsigned int p = 0; p < channel->mNumPositionKeys; ++p) {
                    const aiVector3D& pos = channel->mPositionKeys[p].mValue;
                    boneChannel.Positions.push_back({ { pos.x, pos.y, pos.z }, static_cast<float>(channel->mPositionKeys[p].mTime) });
                }

                boneChannel.Rotations.reserve(channel->mNumRotationKeys);
                for (unsigned int r = 0; r < channel->mNumRotationKeys; ++r) {
                    const aiQuaternion& rot = channel->mRotationKeys[r].mValue;
                    boneChannel.Rotations.push_back({ { rot.w, rot.x, rot.y, rot.z }, static_cast<float>(channel->mRotationKeys[r].mTime) });
                }

                boneChannel.Scales.reserve(channel->mNumScalingKeys);
                for (unsigned int s = 0; s < channel->mNumScalingKeys; ++s) {
                    const aiVector3D& sc = channel->mScalingKeys[s].mValue;
                    boneChannel.Scales.push_back({ { sc.x, sc.y, sc.z }, static_cast<float>(channel->mScalingKeys[s].mTime) });
                }

                clip->Channels[boneName] = std::move(boneChannel);
            }
            return clip;
        }
    }

    // --- Skeleton ---

    void Skeleton::GetAllBoneNames(std::vector<std::string>& outNames) const {
        outNames.clear();
        std::unordered_set<std::string> visited;
        CollectBoneNamesRecursive(RootNode, outNames, visited);

        for (const auto& [name, info] : BoneInfoMap) {
            if (!name.empty() && visited.find(name) == visited.end()) {
                outNames.push_back(name);
                visited.insert(name);
            }
        }
    }

    bool Skeleton::SaveToExskel(const std::string& exskelPath) const {
        try {
            std::filesystem::path p(exskelPath);
            if (p.has_parent_path()) {
                std::error_code ec;
                std::filesystem::create_directories(p.parent_path(), ec);
            }

            nlohmann::json j;
            j["Type"] = "Skeleton";
            j["Version"] = 1;
            j["BoneCount"] = BoneCounter;

            std::vector<float> invMat(16);
            for (int c = 0; c < 4; ++c) {
                for (int r = 0; r < 4; ++r) {
                    invMat[c * 4 + r] = GlobalInverseTransform[c][r];
                }
            }
            j["GlobalInverseTransform"] = invMat;
            j["RootNode"] = SerializeSkeletonNode(RootNode);

            nlohmann::json bonesJson = nlohmann::json::array();
            for (const auto& [name, info] : BoneInfoMap) {
                nlohmann::json b;
                b["Name"] = name;
                b["ID"] = info.ID;
                std::vector<float> off(16);
                for (int c = 0; c < 4; ++c) {
                    for (int r = 0; r < 4; ++r) {
                        off[c * 4 + r] = info.OffsetMatrix[c][r];
                    }
                }
                b["OffsetMatrix"] = off;
                bonesJson.push_back(std::move(b));
            }
            j["Bones"] = std::move(bonesJson);

            std::ofstream out(exskelPath);
            if (!out.is_open()) return false;
            out << j.dump(4);
            return true;
        } catch (...) {
            return false;
        }
    }

    Ref<Skeleton> Skeleton::LoadFromExskel(const std::string& exskelPath) {
        try {
            nlohmann::json j;
            std::error_code ec;
            if (std::filesystem::exists(exskelPath, ec)) {
                std::ifstream in(exskelPath);
                if (!in.is_open()) return nullptr;
                in >> j;
            } else if (VFS::Exists(exskelPath)) {
                auto bytes = VFS::ReadFile(exskelPath);
                if (bytes.empty()) return nullptr;
                j = nlohmann::json::parse(bytes.begin(), bytes.end());
            } else {
                return nullptr;
            }

            auto skel = CreateRef<Skeleton>();
            skel->BoneCounter = j.value("BoneCount", 0);
            if (j.contains("GlobalInverseTransform") && j["GlobalInverseTransform"].is_array() && j["GlobalInverseTransform"].size() == 16) {
                for (int c = 0; c < 4; ++c) {
                    for (int r = 0; r < 4; ++r) {
                        skel->GlobalInverseTransform[c][r] = j["GlobalInverseTransform"][c * 4 + r].get<float>();
                    }
                }
            }
            if (j.contains("RootNode")) {
                DeserializeSkeletonNode(j["RootNode"], skel->RootNode);
            }
            if (j.contains("Bones") && j["Bones"].is_array()) {
                for (const auto& b : j["Bones"]) {
                    std::string name = b.value("Name", "");
                    if (name.empty()) continue;
                    BoneInfo info;
                    info.ID = b.value("ID", -1);
                    if (b.contains("OffsetMatrix") && b["OffsetMatrix"].is_array() && b["OffsetMatrix"].size() == 16) {
                        for (int c = 0; c < 4; ++c) {
                            for (int r = 0; r < 4; ++r) {
                                info.OffsetMatrix[c][r] = b["OffsetMatrix"][c * 4 + r].get<float>();
                            }
                        }
                    }
                    skel->BoneInfoMap[name] = info;
                }
            }
            return skel;
        } catch (...) {
            return nullptr;
        }
    }

    Ref<Skeleton> Skeleton::ExtractFromFile(const std::string& filepath) {
        std::string ext = std::filesystem::path(filepath).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        if (ext == ".exskel") {
            return LoadFromExskel(filepath);
        }
        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, filepath, aiProcess_LimitBoneWeights | aiProcess_GlobalScale, memBuf);
        return BuildSkeletonFromAiScene(scene);
    }

    // --- PhysicsAsset ---

    bool PhysicsAsset::SaveToFile(const std::string& exphysassetPath) const {
        try {
            std::filesystem::path p(exphysassetPath);
            if (p.has_parent_path()) {
                std::error_code ec;
                std::filesystem::create_directories(p.parent_path(), ec);
            }

            nlohmann::json j;
            j["Type"] = "PhysicsAsset";
            j["Version"] = 1;
            j["Name"] = Name;
            j["SkeletonPath"] = SkeletonPath;
            j["SourceMeshPath"] = SourceMeshPath;

            nlohmann::json bodiesJson = nlohmann::json::array();
            for (const auto& b : Bodies) {
                bodiesJson.push_back({
                    {"BoneName", b.BoneName},
                    {"ParentBoneName", b.ParentBoneName},
                    {"ShapeType", b.ShapeType},
                    {"Radius", b.Radius},
                    {"HalfHeight", b.HalfHeight},
                    {"LocalOffset", { b.LocalOffset.x, b.LocalOffset.y, b.LocalOffset.z }},
                    {"HalfExtents", { b.HalfExtents.x, b.HalfExtents.y, b.HalfExtents.z }},
                    {"Mass", b.Mass},
                    {"Friction", b.Friction},
                    {"Restitution", b.Restitution}
                });
            }
            j["Bodies"] = std::move(bodiesJson);

            nlohmann::json constraintsJson = nlohmann::json::array();
            for (const auto& c : Constraints) {
                constraintsJson.push_back({
                    {"BoneName", c.BoneName},
                    {"ParentBoneName", c.ParentBoneName},
                    {"SwingLimitDegrees", c.SwingLimitDegrees},
                    {"TwistLimitDegrees", c.TwistLimitDegrees},
                    {"Stiffness", c.Stiffness},
                    {"Damping", c.Damping}
                });
            }
            j["Constraints"] = std::move(constraintsJson);

            std::ofstream out(exphysassetPath);
            if (!out.is_open()) return false;
            out << j.dump(4);
            return true;
        } catch (...) {
            return false;
        }
    }

    bool PhysicsAsset::LoadFromFile(const std::string& exphysassetPath, PhysicsAsset& outAsset) {
        try {
            nlohmann::json j;
            std::error_code ec;
            if (std::filesystem::exists(exphysassetPath, ec)) {
                std::ifstream in(exphysassetPath);
                if (!in.is_open()) return false;
                in >> j;
            } else if (VFS::Exists(exphysassetPath)) {
                auto bytes = VFS::ReadFile(exphysassetPath);
                if (bytes.empty()) return false;
                j = nlohmann::json::parse(bytes.begin(), bytes.end());
            } else {
                return false;
            }

            outAsset.Name = j.value("Name", "");
            outAsset.SkeletonPath = j.value("SkeletonPath", "");
            outAsset.SourceMeshPath = j.value("SourceMeshPath", "");
            outAsset.Bodies.clear();
            outAsset.Constraints.clear();

            if (j.contains("Bodies") && j["Bodies"].is_array()) {
                for (const auto& bj : j["Bodies"]) {
                    PhysicsAssetBody b;
                    b.BoneName = bj.value("BoneName", "");
                    b.ParentBoneName = bj.value("ParentBoneName", "");
                    b.ShapeType = bj.value("ShapeType", "Capsule");
                    b.Radius = bj.value("Radius", 0.08f);
                    b.HalfHeight = bj.value("HalfHeight", 0.15f);
                    if (bj.contains("LocalOffset") && bj["LocalOffset"].is_array() && bj["LocalOffset"].size() == 3) {
                        b.LocalOffset = { bj["LocalOffset"][0], bj["LocalOffset"][1], bj["LocalOffset"][2] };
                    }
                    if (bj.contains("HalfExtents") && bj["HalfExtents"].is_array() && bj["HalfExtents"].size() == 3) {
                        b.HalfExtents = { bj["HalfExtents"][0], bj["HalfExtents"][1], bj["HalfExtents"][2] };
                    }
                    b.Mass = bj.value("Mass", 5.0f);
                    b.Friction = bj.value("Friction", 0.6f);
                    b.Restitution = bj.value("Restitution", 0.1f);
                    outAsset.Bodies.push_back(std::move(b));
                }
            }

            if (j.contains("Constraints") && j["Constraints"].is_array()) {
                for (const auto& cj : j["Constraints"]) {
                    PhysicsAssetConstraint c;
                    c.BoneName = cj.value("BoneName", "");
                    c.ParentBoneName = cj.value("ParentBoneName", "");
                    c.SwingLimitDegrees = cj.value("SwingLimitDegrees", 35.0f);
                    c.TwistLimitDegrees = cj.value("TwistLimitDegrees", 20.0f);
                    c.Stiffness = cj.value("Stiffness", 0.0f);
                    c.Damping = cj.value("Damping", 0.5f);
                    outAsset.Constraints.push_back(std::move(c));
                }
            }
            return !outAsset.Bodies.empty();
        } catch (...) {
            return false;
        }
    }

    PhysicsAsset PhysicsAsset::GenerateFromFile(const std::string& meshPath, const Ref<Skeleton>& suppliedSkel) {
        PhysicsAsset asset;
        asset.Name = std::filesystem::path(meshPath).stem().string() + "_Physics";
        asset.SourceMeshPath = meshPath;

        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, meshPath, aiProcess_Triangulate | aiProcess_GlobalScale, memBuf);
        if (!scene) return asset;

        Ref<Skeleton> skel = suppliedSkel ? suppliedSkel : BuildSkeletonFromAiScene(scene);
        if (!skel || skel->BoneInfoMap.empty()) return asset;

        struct BoneBounds {
            glm::vec3 Min{ 1e9f };
            glm::vec3 Max{ -1e9f };
            int SampleCount = 0;
        };
        std::unordered_map<std::string, BoneBounds> boneLocalBounds;

        for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
            const aiMesh* mesh = scene->mMeshes[m];
            if (!mesh) continue;
            for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
                const aiBone* bone = mesh->mBones[b];
                if (!bone) continue;
                std::string bName = bone->mName.C_Str();
                glm::mat4 offsetMat = ConvertAssimpMatrix(bone->mOffsetMatrix);
                auto& bb = boneLocalBounds[bName];
                for (unsigned int w = 0; w < bone->mNumWeights; ++w) {
                    if (bone->mWeights[w].mWeight < 0.20f) continue;
                    unsigned int vid = bone->mWeights[w].mVertexId;
                    if (vid >= mesh->mNumVertices) continue;
                    glm::vec4 vPos(mesh->mVertices[vid].x, mesh->mVertices[vid].y, mesh->mVertices[vid].z, 1.0f);
                    glm::vec3 boneLocal = glm::vec3(offsetMat * vPos);
                    bb.Min = glm::min(bb.Min, boneLocal);
                    bb.Max = glm::max(bb.Max, boneLocal);
                    bb.SampleCount++;
                }
            }
        }

        // Map nearest valid bone ancestor for joints and skip tiny leaf finger/toe bones when over-dense
        auto isFingerOrLeafTwist = [](const std::string& name) {
            std::string low = name;
            std::transform(low.begin(), low.end(), low.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            return low.find("thumb") != std::string::npos || low.find("index") != std::string::npos ||
                   low.find("middle") != std::string::npos || low.find("ring") != std::string::npos ||
                   low.find("pinky") != std::string::npos || low.find("toe") != std::string::npos ||
                   low.find("eye") != std::string::npos;
        };

        std::function<void(const SkeletonNode&, const std::string&)> visitBone =
            [&](const SkeletonNode& node, const std::string& activeParentBone) {
                std::string nextParent = activeParentBone;
                const BoneInfo* bInfo = skel->GetBoneInfo(node.Name);
                bool hasWeights = (bInfo != nullptr && boneLocalBounds.count(node.Name) && boneLocalBounds[node.Name].SampleCount > 0);
                bool includeBody = (bInfo != nullptr) && !(skel->BoneInfoMap.size() > 16 && isFingerOrLeafTwist(node.Name));

                if (includeBody) {
                    PhysicsAssetBody body;
                    body.BoneName = node.Name;
                    body.ParentBoneName = activeParentBone;

                    if (hasWeights) {
                        const auto& bb = boneLocalBounds[node.Name];
                        glm::vec3 ext = glm::max((bb.Max - bb.Min) * 0.5f, glm::vec3(0.03f));
                        body.HalfExtents = ext;
                        body.LocalOffset = (bb.Min + bb.Max) * 0.5f;
                        float maxAxis = std::max({ ext.x, ext.y, ext.z });
                        float minAxis = std::min({ ext.x, ext.y, ext.z });
                        body.Radius = std::max(0.03f, (ext.x + ext.y + ext.z - maxAxis) * 0.5f);
                        body.HalfHeight = std::max(0.04f, maxAxis - minAxis * 0.5f);
                    } else {
                        body.Radius = 0.06f;
                        body.HalfHeight = 0.12f;
                        body.HalfExtents = { 0.06f, 0.12f, 0.06f };
                    }

                    body.ShapeType = "Capsule";
                    body.Mass = std::clamp((body.Radius * body.Radius * (body.HalfHeight * 2.0f + 0.1f)) * 900.0f, 1.5f, 35.0f);
                    asset.Bodies.push_back(body);

                    if (!activeParentBone.empty()) {
                        PhysicsAssetConstraint con;
                        con.BoneName = node.Name;
                        con.ParentBoneName = activeParentBone;
                        con.SwingLimitDegrees = 35.0f;
                        con.TwistLimitDegrees = 20.0f;
                        asset.Constraints.push_back(std::move(con));
                    }
                    nextParent = node.Name;
                }

                for (const auto& ch : node.Children) {
                    visitBone(ch, nextParent);
                }
            };

        visitBone(skel->RootNode, "");
        return asset;
    }

    // --- BoneChannel ---

    int BoneChannel::GetPositionIndex(float animationTime) const {
        if (Positions.size() <= 2) return 0;
        auto it = std::upper_bound(Positions.begin(), Positions.end(), animationTime,
            [](float t, const KeyPosition& kp) { return t < kp.TimeStamp; });
        int idx = static_cast<int>(std::distance(Positions.begin(), it)) - 1;
        return std::clamp(idx, 0, static_cast<int>(Positions.size()) - 2);
    }

    int BoneChannel::GetRotationIndex(float animationTime) const {
        if (Rotations.size() <= 2) return 0;
        auto it = std::upper_bound(Rotations.begin(), Rotations.end(), animationTime,
            [](float t, const KeyRotation& kr) { return t < kr.TimeStamp; });
        int idx = static_cast<int>(std::distance(Rotations.begin(), it)) - 1;
        return std::clamp(idx, 0, static_cast<int>(Rotations.size()) - 2);
    }

    int BoneChannel::GetScaleIndex(float animationTime) const {
        if (Scales.size() <= 2) return 0;
        auto it = std::upper_bound(Scales.begin(), Scales.end(), animationTime,
            [](float t, const KeyScale& ks) { return t < ks.TimeStamp; });
        int idx = static_cast<int>(std::distance(Scales.begin(), it)) - 1;
        return std::clamp(idx, 0, static_cast<int>(Scales.size()) - 2);
    }

    float BoneChannel::GetScaleFactor(float lastTimeStamp, float nextTimeStamp, float animationTime) const {
        float midWayLength = animationTime - lastTimeStamp;
        float framesDiff = nextTimeStamp - lastTimeStamp;
        if (framesDiff <= 0.00001f) return 0.0f;
        return std::clamp(midWayLength / framesDiff, 0.0f, 1.0f);
    }

    glm::vec3 BoneChannel::InterpolatePosition(float animationTime) const {
        if (Positions.empty()) return glm::vec3(0.0f);
        if (Positions.size() == 1) return Positions[0].Position;

        int p0Index = GetPositionIndex(animationTime);
        int p1Index = p0Index + 1;
        float scaleFactor = GetScaleFactor(Positions[p0Index].TimeStamp, Positions[p1Index].TimeStamp, animationTime);
        return glm::mix(Positions[p0Index].Position, Positions[p1Index].Position, scaleFactor);
    }

    glm::quat BoneChannel::InterpolateRotation(float animationTime) const {
        if (Rotations.empty()) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        if (Rotations.size() == 1) return glm::normalize(Rotations[0].Orientation);

        int p0Index = GetRotationIndex(animationTime);
        int p1Index = p0Index + 1;
        float scaleFactor = GetScaleFactor(Rotations[p0Index].TimeStamp, Rotations[p1Index].TimeStamp, animationTime);
        return glm::normalize(glm::slerp(Rotations[p0Index].Orientation, Rotations[p1Index].Orientation, scaleFactor));
    }

    glm::vec3 BoneChannel::InterpolateScale(float animationTime) const {
        if (Scales.empty()) return glm::vec3(1.0f);
        if (Scales.size() == 1) return Scales[0].Scale;

        int p0Index = GetScaleIndex(animationTime);
        int p1Index = p0Index + 1;
        float scaleFactor = GetScaleFactor(Scales[p0Index].TimeStamp, Scales[p1Index].TimeStamp, animationTime);
        return glm::mix(Scales[p0Index].Scale, Scales[p1Index].Scale, scaleFactor);
    }

    glm::mat4 BoneChannel::Interpolate(float animationTime) const {
        glm::mat4 translation = glm::translate(glm::mat4(1.0f), InterpolatePosition(animationTime));
        glm::mat4 rotation = glm::mat4_cast(InterpolateRotation(animationTime));
        glm::mat4 scale = glm::scale(glm::mat4(1.0f), InterpolateScale(animationTime));
        return translation * rotation * scale;
    }

    // --- AnimationClip ---

    bool AnimationClip::SaveNotifiesToExanim(const std::string& exanimPath) const {
        try {
            nlohmann::json j;
            std::filesystem::path path(exanimPath);
            if (std::filesystem::exists(path)) {
                std::ifstream inFile(path);
                if (inFile.is_open()) {
                    try {
                        inFile >> j;
                    } catch (...) {
                        j = nlohmann::json::object();
                    }
                }
            }

            if (!j.is_object()) {
                j = nlohmann::json::object();
            }

            if (!j.contains("Type")) j["Type"] = "AnimationSequence";
            if (!j.contains("Version")) j["Version"] = 1;
            if (!j.contains("Metadata") || !j["Metadata"].is_object()) {
                j["Metadata"] = nlohmann::json::object();
            }
            if (!j["Metadata"].contains("Duration")) {
                j["Metadata"]["Duration"] = GetDurationInSeconds();
            }
            if (!j["Metadata"].contains("TicksPerSecond")) {
                j["Metadata"]["TicksPerSecond"] = TicksPerSecond;
            }
            if (!j["Metadata"].contains("TotalFrames")) {
                j["Metadata"]["TotalFrames"] = Duration;
            }

            nlohmann::json notifiesArr = nlohmann::json::array();
            for (const auto& notify : Notifies) {
                nlohmann::json item;
                item["Name"] = notify.Name;
                item["TimeStamp"] = notify.TimeStamp;
                item["Payload"] = notify.Payload;
                notifiesArr.push_back(item);
            }
            j["Notifies"] = notifiesArr;

            if (path.has_parent_path()) {
                std::filesystem::create_directories(path.parent_path());
            }

            std::ofstream outFile(path);
            if (!outFile.is_open()) {
                ENG_CORE_ERROR("AnimationClip: Failed to open '{}' for writing notifies", exanimPath);
                return false;
            }
            outFile << j.dump(4);
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AnimationClip: Error saving notifies to '{}': {}", exanimPath, e.what());
            return false;
        }
    }

    bool AnimationClip::LoadNotifiesFromExanim(const std::string& exanimPath) {
        try {
            nlohmann::json j;
            std::filesystem::path path(exanimPath);
            std::error_code ec;
            if (std::filesystem::exists(path, ec)) {
                std::ifstream inFile(path);
                if (!inFile.is_open()) {
                    return false;
                }
                inFile >> j;
            } else if (VFS::Exists(exanimPath)) {
                auto bytes = VFS::ReadFile(exanimPath);
                if (bytes.empty()) return false;
                j = nlohmann::json::parse(bytes.begin(), bytes.end());
            } else {
                return false;
            }

            nlohmann::json notifiesArr;
            if (j.contains("Notifies") && j["Notifies"].is_array()) {
                notifiesArr = j["Notifies"];
            } else if (j.contains("Metadata") && j["Metadata"].contains("Notifies") && j["Metadata"]["Notifies"].is_array()) {
                notifiesArr = j["Metadata"]["Notifies"];
            } else {
                return false;
            }

            Notifies.clear();
            for (const auto& item : notifiesArr) {
                AnimNotifyEvent notify;
                if (item.contains("Name") && item["Name"].is_string()) {
                    notify.Name = item["Name"].get<std::string>();
                }
                if (item.contains("TimeStamp")) {
                    if (item["TimeStamp"].is_number()) {
                        notify.TimeStamp = item["TimeStamp"].get<float>();
                    }
                } else if (item.contains("Time") && item["Time"].is_number()) {
                    notify.TimeStamp = item["Time"].get<float>();
                }
                if (item.contains("Payload") && item["Payload"].is_string()) {
                    notify.Payload = item["Payload"].get<std::string>();
                }
                Notifies.push_back(notify);
            }

            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AnimationClip: Error loading notifies from '{}': {}", exanimPath, e.what());
            return false;
        }
    }

    size_t AnimationClip::CompressChannels(float posEps, float rotEps, float scaleEps) {
        size_t removed = 0;

        auto compressVec3Keys = [](auto& keys, float eps) -> size_t {
            if (keys.size() <= 2) return 0;
            size_t dropped = 0;
            std::vector<typename std::decay_t<decltype(keys)>::value_type> kept;
            kept.reserve(keys.size());
            kept.push_back(keys.front());
            auto getVec = [](const auto& k) -> const glm::vec3& {
                if constexpr (requires { k.Position; }) return k.Position;
                else return k.Scale;
            };
            for (size_t i = 1; i + 1 < keys.size(); ++i) {
                const auto& prev = kept.back();
                const auto& curr = keys[i];
                const auto& next = keys[i + 1];
                float span = next.TimeStamp - prev.TimeStamp;
                float alpha = (span > 1e-6f) ? ((curr.TimeStamp - prev.TimeStamp) / span) : 0.0f;
                glm::vec3 interp = glm::mix(getVec(prev), getVec(next), alpha);
                if (glm::length(getVec(curr) - interp) <= eps) {
                    dropped++;
                } else {
                    kept.push_back(curr);
                }
            }
            kept.push_back(keys.back());
            keys = std::move(kept);
            return dropped;
        };

        for (auto& [boneName, ch] : Channels) {
            removed += compressVec3Keys(ch.Positions, posEps);
            removed += compressVec3Keys(ch.Scales, scaleEps);

            if (ch.Rotations.size() > 2) {
                std::vector<KeyRotation> kept;
                kept.reserve(ch.Rotations.size());
                kept.push_back(ch.Rotations.front());
                for (size_t i = 1; i + 1 < ch.Rotations.size(); ++i) {
                    const auto& prev = kept.back();
                    const auto& curr = ch.Rotations[i];
                    const auto& next = ch.Rotations[i + 1];
                    float span = next.TimeStamp - prev.TimeStamp;
                    float alpha = (span > 1e-6f) ? ((curr.TimeStamp - prev.TimeStamp) / span) : 0.0f;
                    glm::quat interp = glm::slerp(prev.Orientation, next.Orientation, alpha);
                    float dotVal = std::clamp(std::abs(glm::dot(curr.Orientation, interp)), 0.0f, 1.0f);
                    if ((1.0f - dotVal) <= rotEps) {
                        removed++;
                    } else {
                        kept.push_back(curr);
                    }
                }
                kept.push_back(ch.Rotations.back());
                ch.Rotations = std::move(kept);
            }
        }
        return removed;
    }

    bool AnimationClip::SaveToExanim(
        const std::string& exanimPath,
        const std::string& sourceMeshPath,
        int animationIndex,
        bool compressed
    ) const {
        try {
            std::filesystem::path path(exanimPath);
            if (path.has_parent_path()) {
                std::error_code ec;
                std::filesystem::create_directories(path.parent_path(), ec);
            }

            nlohmann::json j;
            j["Type"] = "AnimationSequence";
            j["Version"] = 2;
            // Persona Studio compatible top-level keys
            j["name"] = Name.empty() ? path.stem().string() : Name;
            j["duration"] = GetDurationInSeconds();
            j["fps"] = TicksPerSecond;
            j["root_motion"] = false;
            j["compressed"] = compressed;

            nlohmann::json meta;
            meta["Duration"] = GetDurationInSeconds();
            meta["TicksPerSecond"] = TicksPerSecond;
            meta["FPS"] = TicksPerSecond;
            meta["TotalFrames"] = Duration;
            meta["AnimationName"] = j["name"];
            meta["AnimationIndex"] = animationIndex;
            meta["Compressed"] = compressed;
            if (!sourceMeshPath.empty()) {
                meta["AnimationPath"] = sourceMeshPath;
                meta["SourceMeshPath"] = sourceMeshPath;
            }
            if (SkeletonRef) {
                meta["BoneCount"] = SkeletonRef->BoneCounter;
            }
            j["Metadata"] = std::move(meta);

            nlohmann::json tracks = nlohmann::json::object();
            for (const auto& [boneName, ch] : Channels) {
                nlohmann::json posArr = nlohmann::json::array();
                for (const auto& p : ch.Positions) {
                    posArr.push_back({ p.TimeStamp, p.Position.x, p.Position.y, p.Position.z });
                }
                nlohmann::json rotArr = nlohmann::json::array();
                for (const auto& r : ch.Rotations) {
                    rotArr.push_back({ r.TimeStamp, r.Orientation.w, r.Orientation.x, r.Orientation.y, r.Orientation.z });
                }
                nlohmann::json scaleArr = nlohmann::json::array();
                for (const auto& s : ch.Scales) {
                    scaleArr.push_back({ s.TimeStamp, s.Scale.x, s.Scale.y, s.Scale.z });
                }
                tracks[boneName] = {
                    {"positions", std::move(posArr)},
                    {"rotations", std::move(rotArr)},
                    {"scales", std::move(scaleArr)}
                };
            }
            j["tracks"] = std::move(tracks);

            nlohmann::json notifiesArr = nlohmann::json::array();
            nlohmann::json studioNotifiesArr = nlohmann::json::array();
            for (const auto& notify : Notifies) {
                notifiesArr.push_back({ {"Name", notify.Name}, {"TimeStamp", notify.TimeStamp}, {"Payload", notify.Payload} });
                studioNotifiesArr.push_back({ {"name", notify.Name}, {"time", notify.TimeStamp}, {"payload", notify.Payload} });
            }
            j["Notifies"] = std::move(notifiesArr);
            j["notifies"] = std::move(studioNotifiesArr);

            std::ofstream outFile(path);
            if (!outFile.is_open()) return false;
            outFile << j.dump(2);
            outFile.close();
            InvalidateCache(exanimPath);
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AnimationClip::SaveToExanim: Failed saving '{}': {}", exanimPath, e.what());
            return false;
        }
    }

    namespace {
        struct CachedAnimationClip {
            Ref<AnimationClip> Clip;
            std::filesystem::file_time_type LastWriteTime{};
            bool HasWriteTime = false;
        };

        std::mutex g_AnimationClipCacheMutex;
        std::unordered_map<std::string, CachedAnimationClip> g_AnimationClipCache;

        std::string NormalizeAnimCacheKey(const std::string& filepath) {
            std::error_code ec;
            std::filesystem::path fp(filepath);
            std::string key;
            if (fp.is_absolute() && std::filesystem::exists(fp, ec)) {
                key = filepath;
            } else {
                std::string resolved = VFS::Resolve(filepath);
                key = resolved.empty() ? filepath : resolved;
            }
            std::replace(key.begin(), key.end(), '\\', '/');
            auto norm = std::filesystem::path(key).lexically_normal().generic_string();
            if (!norm.empty()) key = std::move(norm);
#ifdef _WIN32
            std::transform(key.begin(), key.end(), key.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            });
#endif
            return key;
        }

        bool TryGetAnimFileWriteTime(const std::string& filepath, std::filesystem::file_time_type& outTime) {
            std::error_code ec;
            std::filesystem::path fp(filepath);
            if (fp.is_absolute() && std::filesystem::exists(fp, ec)) {
                outTime = std::filesystem::last_write_time(fp, ec);
                return !ec;
            }
            std::string resolved = VFS::Resolve(filepath);
            if (!resolved.empty() && std::filesystem::exists(resolved, ec)) {
                outTime = std::filesystem::last_write_time(resolved, ec);
                return !ec;
            }
            if (std::filesystem::exists(fp, ec)) {
                outTime = std::filesystem::last_write_time(fp, ec);
                return !ec;
            }
            return false;
        }
    }

    void AnimationClip::ClearCache() {
        std::lock_guard<std::mutex> lock(g_AnimationClipCacheMutex);
        g_AnimationClipCache.clear();
    }

    void AnimationClip::InvalidateCache(const std::string& filepath) {
        if (filepath.empty()) return;
        const std::string key = NormalizeAnimCacheKey(filepath);
        std::lock_guard<std::mutex> lock(g_AnimationClipCacheMutex);
        g_AnimationClipCache.erase(key);
    }

    namespace {
        constexpr char kCookedAnimMagic[8] = { 'E', 'N', 'G', 'A', 'N', 'I', 'M', '1' };
        constexpr uint32_t kCookedAnimVersion = 1;

        template <typename T>
        void AppendPOD(std::vector<uint8_t>& buf, const T& v) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
            buf.insert(buf.end(), p, p + sizeof(T));
        }

        void AppendBytes(std::vector<uint8_t>& buf, const void* data, size_t size) {
            if (size == 0) return;
            const uint8_t* p = static_cast<const uint8_t*>(data);
            buf.insert(buf.end(), p, p + size);
        }

        void AppendString(std::vector<uint8_t>& buf, const std::string& s) {
            const uint32_t len = static_cast<uint32_t>(s.size());
            AppendPOD(buf, len);
            AppendBytes(buf, s.data(), len);
        }

        template <typename T>
        bool ReadPOD(const uint8_t*& cursor, const uint8_t* end, T& out) {
            if (static_cast<size_t>(end - cursor) < sizeof(T)) return false;
            std::memcpy(&out, cursor, sizeof(T));
            cursor += sizeof(T);
            return true;
        }

        bool ReadBytes(const uint8_t*& cursor, const uint8_t* end, void* dst, size_t size) {
            if (size == 0) return true;
            if (static_cast<size_t>(end - cursor) < size) return false;
            std::memcpy(dst, cursor, size);
            cursor += size;
            return true;
        }

        bool ReadString(const uint8_t*& cursor, const uint8_t* end, std::string& out) {
            uint32_t len = 0;
            if (!ReadPOD(cursor, end, len)) return false;
            if (len > static_cast<size_t>(end - cursor)) return false;
            out.assign(reinterpret_cast<const char*>(cursor), len);
            cursor += len;
            return true;
        }
    }

    bool AnimationClip::SerializeCookedBinary(std::vector<uint8_t>& outBytes) const {
        outBytes.clear();
        AppendBytes(outBytes, kCookedAnimMagic, sizeof(kCookedAnimMagic));
        AppendPOD(outBytes, kCookedAnimVersion);
        AppendPOD(outBytes, Duration);
        AppendPOD(outBytes, TicksPerSecond);
        AppendString(outBytes, Name);

        const uint32_t chCount = static_cast<uint32_t>(Channels.size());
        AppendPOD(outBytes, chCount);
        for (const auto& [key, ch] : Channels) {
            AppendString(outBytes, key);
            const uint32_t pCount = static_cast<uint32_t>(ch.Positions.size());
            AppendPOD(outBytes, pCount);
            if (pCount > 0) AppendBytes(outBytes, ch.Positions.data(), pCount * sizeof(KeyPosition));
            const uint32_t rCount = static_cast<uint32_t>(ch.Rotations.size());
            AppendPOD(outBytes, rCount);
            if (rCount > 0) AppendBytes(outBytes, ch.Rotations.data(), rCount * sizeof(KeyRotation));
            const uint32_t sCount = static_cast<uint32_t>(ch.Scales.size());
            AppendPOD(outBytes, sCount);
            if (sCount > 0) AppendBytes(outBytes, ch.Scales.data(), sCount * sizeof(KeyScale));
        }

        const uint32_t nCount = static_cast<uint32_t>(Notifies.size());
        AppendPOD(outBytes, nCount);
        for (const auto& ev : Notifies) {
            AppendPOD(outBytes, ev.TimeStamp);
            AppendString(outBytes, ev.Name);
            AppendString(outBytes, ev.Payload);
        }
        return true;
    }

    bool AnimationClip::DeserializeCookedBinary(const uint8_t* data, size_t size) {
        if (!data || size < sizeof(kCookedAnimMagic) + sizeof(uint32_t)) return false;
        const uint8_t* cursor = data;
        const uint8_t* end = data + size;

        char magic[8] = {};
        if (!ReadBytes(cursor, end, magic, sizeof(magic))) return false;
        if (std::memcmp(magic, kCookedAnimMagic, sizeof(kCookedAnimMagic)) != 0) return false;

        uint32_t version = 0;
        if (!ReadPOD(cursor, end, version) || version != kCookedAnimVersion) return false;
        if (!ReadPOD(cursor, end, Duration)) return false;
        if (!ReadPOD(cursor, end, TicksPerSecond)) return false;
        if (!ReadString(cursor, end, Name)) return false;

        uint32_t chCount = 0;
        if (!ReadPOD(cursor, end, chCount) || chCount > 4096u) return false;
        Channels.clear();
        Channels.reserve(chCount);
        for (uint32_t i = 0; i < chCount; ++i) {
            std::string key;
            if (!ReadString(cursor, end, key)) return false;
            BoneChannel ch;
            ch.Name = key;

            uint32_t pCount = 0;
            if (!ReadPOD(cursor, end, pCount)) return false;
            if (static_cast<size_t>(pCount) > static_cast<size_t>(end - cursor) / sizeof(KeyPosition)) return false;
            ch.Positions.resize(pCount);
            if (pCount > 0 && !ReadBytes(cursor, end, ch.Positions.data(), pCount * sizeof(KeyPosition))) return false;

            uint32_t rCount = 0;
            if (!ReadPOD(cursor, end, rCount)) return false;
            if (static_cast<size_t>(rCount) > static_cast<size_t>(end - cursor) / sizeof(KeyRotation)) return false;
            ch.Rotations.resize(rCount);
            if (rCount > 0 && !ReadBytes(cursor, end, ch.Rotations.data(), rCount * sizeof(KeyRotation))) return false;

            uint32_t sCount = 0;
            if (!ReadPOD(cursor, end, sCount)) return false;
            if (static_cast<size_t>(sCount) > static_cast<size_t>(end - cursor) / sizeof(KeyScale)) return false;
            ch.Scales.resize(sCount);
            if (sCount > 0 && !ReadBytes(cursor, end, ch.Scales.data(), sCount * sizeof(KeyScale))) return false;

            Channels.emplace(std::move(key), std::move(ch));
        }

        uint32_t nCount = 0;
        if (!ReadPOD(cursor, end, nCount) || nCount > 10000u) return false;
        Notifies.clear();
        Notifies.reserve(nCount);
        for (uint32_t i = 0; i < nCount; ++i) {
            AnimNotifyEvent ev;
            if (!ReadPOD(cursor, end, ev.TimeStamp)) return false;
            if (!ReadString(cursor, end, ev.Name)) return false;
            if (!ReadString(cursor, end, ev.Payload)) return false;
            Notifies.push_back(std::move(ev));
        }
        return true;
    }

    Ref<AnimationClip> AnimationClip::LoadFromFile(const std::string& filepath, Ref<Skeleton> skeleton) {
        if (filepath.empty()) return nullptr;

        const std::string cacheKey = NormalizeAnimCacheKey(filepath);
        std::filesystem::file_time_type currentWriteTime{};
        const bool hasWriteTime = TryGetAnimFileWriteTime(filepath, currentWriteTime);

        {
            std::lock_guard<std::mutex> lock(g_AnimationClipCacheMutex);
            auto it = g_AnimationClipCache.find(cacheKey);
            if (it != g_AnimationClipCache.end() && it->second.Clip) {
                const bool mtimeMatches = (!hasWriteTime && !it->second.HasWriteTime) ||
                                          (hasWriteTime && it->second.HasWriteTime && it->second.LastWriteTime == currentWriteTime);
                if (mtimeMatches) {
                    if (!it->second.Clip->SkeletonRef && skeleton) {
                        it->second.Clip->SkeletonRef = skeleton;
                    }
                    return it->second.Clip;
                }
            }
        }

        auto storeInCache = [&](const Ref<AnimationClip>& clip) -> Ref<AnimationClip> {
            if (!clip) return nullptr;
            std::filesystem::file_time_type wt = currentWriteTime;
            const bool hasWt = hasWriteTime || TryGetAnimFileWriteTime(filepath, wt);
            std::lock_guard<std::mutex> lock(g_AnimationClipCacheMutex);
            g_AnimationClipCache[cacheKey] = CachedAnimationClip{ clip, wt, hasWt };
            return clip;
        };

        std::filesystem::path path(filepath);
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });

        std::string animFilePath = filepath;
        std::string exanimFilePath = "";
        int animIndex = 0;

        if (ext == ".exanim") {
            exanimFilePath = filepath;
            std::error_code ec;
            nlohmann::json j;
            bool parsed = false;
            std::string diskExanimPath;
            if (path.is_absolute() && std::filesystem::exists(path, ec)) {
                diskExanimPath = path.string();
            } else {
                std::string resolvedExanim = VFS::Resolve(filepath);
                if (!resolvedExanim.empty() && std::filesystem::exists(resolvedExanim, ec)) {
                    diskExanimPath = resolvedExanim;
                } else if (std::filesystem::exists(path, ec)) {
                    diskExanimPath = path.string();
                }
            }

            // Dual-format DerivedDataCache fast path (binary .exanim.cooked keyed by source JSON hash).
            // Source .exanim remains pure human/AI-readable JSON; runtime loads binary in ~0.1ms!
            uint64_t ddcKey = 0;
            if (!diskExanimPath.empty()) {
                ddcKey = DerivedDataCache::ComputeFileHash(diskExanimPath);
                if (ddcKey != 0) {
                    ddcKey = DerivedDataCache::ComputeStringHash("ENGANIM1_v1", ddcKey);
                    std::vector<uint8_t> cookedBytes;
                    if (DerivedDataCache::TryLoad("Animations", ddcKey, cookedBytes)) {
                        auto cachedClip = CreateRef<AnimationClip>();
                        if (cachedClip->DeserializeCookedBinary(cookedBytes.data(), cookedBytes.size())) {
                            cachedClip->FilePath = filepath;
                            cachedClip->SkeletonRef = skeleton;
                            return storeInCache(cachedClip);
                        }
                    }
                }
            }

            if (!diskExanimPath.empty()) {
                std::ifstream f(diskExanimPath);
                if (f.is_open()) {
                    try { f >> j; parsed = true; } catch (...) {}
                }
            } else if (VFS::Exists(filepath)) {
                auto bytes = VFS::ReadFile(filepath);
                if (!bytes.empty()) {
                    // Fast path 1: Binary ENGANIM1 blob packed directly inside Shipping .pak
                    if (bytes.size() >= sizeof(kCookedAnimMagic) &&
                        std::memcmp(bytes.data(), kCookedAnimMagic, sizeof(kCookedAnimMagic)) == 0) {
                        auto pakClip = CreateRef<AnimationClip>();
                        if (pakClip->DeserializeCookedBinary(bytes.data(), bytes.size())) {
                            pakClip->FilePath = filepath;
                            pakClip->SkeletonRef = skeleton;
                            return storeInCache(pakClip);
                        }
                    }
                    // Fast path 2: Loose .engivix_ddc/Animations/ entry keyed by exact .pak JSON hash
                    ddcKey = DerivedDataCache::ComputeHash(bytes.data(), bytes.size());
                    if (ddcKey != 0) {
                        ddcKey = DerivedDataCache::ComputeStringHash("ENGANIM1_v1", ddcKey);
                        std::vector<uint8_t> cookedBytes;
                        if (DerivedDataCache::TryLoad("Animations", ddcKey, cookedBytes)) {
                            auto cachedClip = CreateRef<AnimationClip>();
                            if (cachedClip->DeserializeCookedBinary(cookedBytes.data(), cookedBytes.size())) {
                                cachedClip->FilePath = filepath;
                                cachedClip->SkeletonRef = skeleton;
                                return storeInCache(cachedClip);
                            }
                        }
                    }
                    try { j = nlohmann::json::parse(bytes.begin(), bytes.end()); parsed = true; } catch (...) {}
                }
            }

            if (parsed) {
                // Direct standalone keyframe tracks serialized inside .exanim (Version 2)
                if (j.contains("tracks") && j["tracks"].is_object() && !j["tracks"].empty()) {
                    bool hasKeyframeArrays = false;
                    for (auto it = j["tracks"].begin(); it != j["tracks"].end(); ++it) {
                        if (it.value().is_object() && (it.value().contains("positions") || it.value().contains("rotations") || it.value().contains("scales"))) {
                            hasKeyframeArrays = true;
                            break;
                        }
                    }
                    if (hasKeyframeArrays) {
                        auto clip = CreateRef<AnimationClip>();
                        clip->Name = j.value("name", path.stem().string());
                        clip->FilePath = filepath;
                        clip->TicksPerSecond = j.value("fps", 25.0f);
                        float durSec = j.value("duration", 0.0f);
                        if (j.contains("Metadata") && j["Metadata"].is_object()) {
                            const auto& meta = j["Metadata"];
                            if (meta.contains("TicksPerSecond") && meta["TicksPerSecond"].is_number())
                                clip->TicksPerSecond = meta["TicksPerSecond"].get<float>();
                            if (meta.contains("TotalFrames") && meta["TotalFrames"].is_number())
                                clip->Duration = meta["TotalFrames"].get<float>();
                            else
                                clip->Duration = durSec * clip->TicksPerSecond;
                        } else {
                            clip->Duration = durSec * clip->TicksPerSecond;
                        }

                        if (!skeleton && j.contains("Metadata") && j["Metadata"].contains("AnimationPath")) {
                            std::string src = j["Metadata"]["AnimationPath"].get<std::string>();
                            if (!src.empty()) skeleton = Skeleton::ExtractFromFile(src);
                        }
                        clip->SkeletonRef = skeleton;

                        for (auto it = j["tracks"].begin(); it != j["tracks"].end(); ++it) {
                            if (!it.value().is_object()) continue;
                            BoneChannel ch;
                            ch.Name = it.key();
                            if (it.value().contains("positions") && it.value()["positions"].is_array()) {
                                for (const auto& k : it.value()["positions"]) {
                                    if (k.is_array() && k.size() == 4) {
                                        ch.Positions.push_back({ { k[1].get<float>(), k[2].get<float>(), k[3].get<float>() }, k[0].get<float>() });
                                    }
                                }
                            }
                            if (it.value().contains("rotations") && it.value()["rotations"].is_array()) {
                                for (const auto& k : it.value()["rotations"]) {
                                    if (k.is_array() && k.size() == 5) {
                                        ch.Rotations.push_back({ { k[1].get<float>(), k[2].get<float>(), k[3].get<float>(), k[4].get<float>() }, k[0].get<float>() });
                                    }
                                }
                            }
                            if (it.value().contains("scales") && it.value()["scales"].is_array()) {
                                for (const auto& k : it.value()["scales"]) {
                                    if (k.is_array() && k.size() == 4) {
                                        ch.Scales.push_back({ { k[1].get<float>(), k[2].get<float>(), k[3].get<float>() }, k[0].get<float>() });
                                    }
                                }
                            }
                            clip->Channels[ch.Name] = std::move(ch);
                        }
                        clip->LoadNotifiesFromExanim(filepath);
                        if (ddcKey != 0) {
                            std::vector<uint8_t> cookedBytes;
                            if (clip->SerializeCookedBinary(cookedBytes) && !cookedBytes.empty()) {
                                DerivedDataCache::Store("Animations", ddcKey, cookedBytes.data(), cookedBytes.size());
                            }
                        }
                        return storeInCache(clip);
                    }
                }

                if (j.contains("Metadata") && j["Metadata"].contains("AnimationIndex") && j["Metadata"]["AnimationIndex"].is_number_integer()) {
                    animIndex = std::max(0, j["Metadata"]["AnimationIndex"].get<int>());
                }
                std::string companion = "";
                if (j.contains("Metadata") && j["Metadata"].contains("CompanionBVH")) {
                    companion = j["Metadata"]["CompanionBVH"].get<std::string>();
                } else if (j.contains("CompanionBVH")) {
                    companion = j["CompanionBVH"].get<std::string>();
                } else if (j.contains("Metadata") && j["Metadata"].contains("AnimationPath")) {
                    companion = j["Metadata"]["AnimationPath"].get<std::string>();
                }

                if (!companion.empty()) {
                    std::filesystem::path compPath(companion);
                    if (compPath.is_relative()) {
                        compPath = path.parent_path() / compPath;
                    }
                    if (std::filesystem::exists(compPath, ec) || VFS::Exists(compPath.generic_string()) || VFS::Exists(companion)) {
                        animFilePath = std::filesystem::exists(compPath, ec) ? compPath.string() : companion;
                    }
                } else {
                    auto sameDirBvh = path.parent_path() / (path.stem().string() + ".bvh");
                    auto sameDirFbx = path.parent_path() / (path.stem().string() + ".fbx");
                    if (std::filesystem::exists(sameDirBvh, ec)) animFilePath = sameDirBvh.string();
                    else if (std::filesystem::exists(sameDirFbx, ec)) animFilePath = sameDirFbx.string();
                }
            }
        } else {
            auto compExanim = path.parent_path() / (path.stem().string() + ".exanim");
            if (std::filesystem::exists(compExanim)) {
                exanimFilePath = compExanim.string();
            }
        }

        Assimp::Importer importer;
        std::vector<uint8_t> animMemBuf;
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, animFilePath, aiProcess_Triangulate | aiProcess_LimitBoneWeights | aiProcess_GlobalScale, animMemBuf);

        if (!scene || !scene->mRootNode || scene->mNumAnimations == 0) {
            std::error_code ec;
            if (!exanimFilePath.empty() && (std::filesystem::exists(exanimFilePath, ec) || VFS::Exists(exanimFilePath))) {
                try {
                    nlohmann::json j;
                    bool parsed = false;
                    if (std::filesystem::exists(exanimFilePath, ec)) {
                        std::ifstream f(exanimFilePath);
                        if (f.is_open()) { f >> j; parsed = true; }
                    } else {
                        auto bytes = VFS::ReadFile(exanimFilePath);
                        if (!bytes.empty()) { j = nlohmann::json::parse(bytes.begin(), bytes.end()); parsed = true; }
                    }
                    if (parsed) {
                        auto clip = CreateRef<AnimationClip>();
                        clip->Name = path.stem().string();
                        clip->FilePath = filepath;
                        clip->TicksPerSecond = 30.0f;
                        if (j.contains("Metadata")) {
                            auto& meta = j["Metadata"];
                            if (meta.contains("FPS") && meta["FPS"].is_number())
                                clip->TicksPerSecond = meta["FPS"].get<float>();
                            if (meta.contains("TotalFrames") && meta["TotalFrames"].is_number())
                                clip->Duration = meta["TotalFrames"].get<float>();
                            else if (meta.contains("Duration") && meta["Duration"].is_number())
                                clip->Duration = meta["Duration"].get<float>() * clip->TicksPerSecond;
                        }
                        clip->SkeletonRef = skeleton;
                        clip->LoadNotifiesFromExanim(exanimFilePath);
                        return storeInCache(clip);
                    }
                } catch (...) {}
            }

            ENG_CORE_ERROR("AnimationClip: Failed to load animation from '{}' (target: '{}'): {}", filepath, animFilePath, importer.GetErrorString());
            return nullptr;
        }

        if (static_cast<unsigned int>(animIndex) >= scene->mNumAnimations) {
            animIndex = 0;
        }
        Ref<AnimationClip> clip = BuildClipFromAiAnimation(scene, static_cast<unsigned int>(animIndex), filepath, skeleton);
        if (clip && !exanimFilePath.empty()) {
            clip->LoadNotifiesFromExanim(exanimFilePath);
        }
        return storeInCache(clip);
    }

    std::vector<Ref<AnimationClip>> AnimationClip::LoadAllFromFile(const std::string& filepath, Ref<Skeleton> skeleton) {
        std::vector<Ref<AnimationClip>> clips;
        std::string ext = std::filesystem::path(filepath).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        if (ext == ".exanim") {
            if (auto single = LoadFromFile(filepath, skeleton)) clips.push_back(single);
            return clips;
        }

        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, filepath, aiProcess_Triangulate | aiProcess_LimitBoneWeights | aiProcess_GlobalScale, memBuf);
        if (!scene || !scene->mRootNode || scene->mNumAnimations == 0) {
            return clips;
        }

        Ref<Skeleton> sharedSkel = skeleton ? skeleton : BuildSkeletonFromAiScene(scene);
        clips.reserve(scene->mNumAnimations);
        for (unsigned int i = 0; i < scene->mNumAnimations; ++i) {
            if (auto clip = BuildClipFromAiAnimation(scene, i, filepath, sharedSkel)) {
                clips.push_back(std::move(clip));
            }
        }
        return clips;
    }

    // --- Animator ---

    struct Animator::FlatCache {
        struct FlatClipBinding {
            const AnimationClip* Clip = nullptr;
            size_t ChannelCount = 0;
            std::vector<const BoneChannel*> Channels;
        };

        std::vector<FlatBone> FlatBones;
        std::vector<std::string> FlatBoneNames;
        std::vector<glm::mat4> FlatGlobalTransforms;
        std::unordered_map<std::string, uint16_t> BoneNameToFlatIndex;
        std::unordered_map<const AnimationClip*, FlatClipBinding> ClipBindingsByClip;
        const Skeleton* CachedSkeletonPtr = nullptr;
        bool AimFlagsDirty = true;
        bool BoneMapDirty = false;

        // Upper-Body Layered Blending state (UE5 Layered Blend Per Bone)
        Ref<AnimationClip> UpperBodyClip;
        float UpperBodyTime = 0.0f;
        float UpperBodyWeight = 0.0f;
        bool UpperBodyLoop = false;
        std::string UpperBodyMaskBone = "Spine";
        std::vector<uint8_t> UpperBodyBoneMask;
        bool UpperBodyMaskDirty = true;

        // Root Motion extraction state (XZ delta in character local space)
        bool RootMotionEnabled = false;
        glm::vec3 RootMotionDelta = glm::vec3(0.0f);
        glm::vec3 PrevRootPos = glm::vec3(0.0f);
        glm::vec3 CurrentRootPos = glm::vec3(0.0f);
        bool HasPrevRootPos = false;
        uint16_t RootMotionBoneIndex = UINT16_MAX;

        // Physical Hit-Reaction state (layered PD spring on Spine/Chest + descendants)
        HitReactionState HitReaction{};
        HitReactionConfig HitReactionCfg{};
        std::string HitReactionBoneName;
        uint16_t HitReactionBoneIndex = UINT16_MAX;

        // Pose-Search Motion Matching runtime state
        bool MotionMatchingEnabled = false;
        MotionMatchingDatabase MotionDB{};

        // Inertialization Blending runtime state (UE5.3+ / Gears of War 5 single-clip transition
        // with linear & angular velocity derivatives for C1 momentum preservation)
        bool InertializationEnabled = false;
        bool InertialActive = false;
        float InertialTimer = 0.0f;
        float InertialDuration = 0.18f;
        float InertialLastWeight = 0.0f;
        bool HasPrevLocalPose = false;
        float PrevLocalDt = 0.016f;
        std::vector<glm::vec3> PrevLocalPos;
        std::vector<glm::quat> PrevLocalRot;
        std::vector<glm::vec3> InertialPosOffset;
        std::vector<glm::vec3> InertialPosVel;
        std::vector<glm::vec3> InertialRotVecOffset;
        std::vector<glm::vec3> InertialRotVecVel;
        std::vector<glm::quat> InertialRotOffset;
        MotionMatcher Matcher{};
        std::vector<std::string> MotionClipPaths;

        void ResolveHitReactionBone() {
            HitReactionBoneIndex = UINT16_MAX;
            const size_t n = FlatBoneNames.size();
            if (n == 0) return;
            auto matchName = [&](const std::string& query) -> uint16_t {
                const std::string normQ = NormalizeBoneNameForRetarget(query);
                for (size_t i = 0; i < n; ++i) {
                    if (FlatBoneNames[i] == query || NormalizeBoneNameForRetarget(FlatBoneNames[i]) == normQ) {
                        return static_cast<uint16_t>(i);
                    }
                }
                for (size_t i = 0; i < n; ++i) {
                    if (FlatBoneNames[i].find(normQ) != std::string::npos) {
                        return static_cast<uint16_t>(i);
                    }
                }
                return UINT16_MAX;
            };
            if (!HitReactionBoneName.empty()) {
                HitReactionBoneIndex = matchName(HitReactionBoneName);
                if (HitReactionBoneIndex != UINT16_MAX) return;
            }
            for (const char* candidate : { "Spine1", "Spine2", "Spine", "Chest", "UpperChest" }) {
                HitReactionBoneIndex = matchName(candidate);
                if (HitReactionBoneIndex != UINT16_MAX) return;
            }
        }

        void RebuildUpperBodyMask() {
            const size_t n = FlatBones.size();
            UpperBodyBoneMask.assign(n, 0);
            if (n == 0 || UpperBodyMaskBone.empty()) {
                UpperBodyMaskDirty = false;
                return;
            }
            const std::string targetNorm = NormalizeBoneNameForRetarget(UpperBodyMaskBone);
            uint16_t rootIdx = UINT16_MAX;
            for (size_t i = 0; i < n; ++i) {
                const std::string& bName = FlatBoneNames[i];
                if (bName == UpperBodyMaskBone || NormalizeBoneNameForRetarget(bName) == targetNorm) {
                    rootIdx = static_cast<uint16_t>(i);
                    break;
                }
            }
            if (rootIdx == UINT16_MAX) {
                // Friendly fallback substring search (e.g. "Spine" -> "mixamorig:Spine")
                for (size_t i = 0; i < n; ++i) {
                    if (FlatBoneNames[i].find(targetNorm) != std::string::npos) {
                        rootIdx = static_cast<uint16_t>(i);
                        break;
                    }
                }
            }
            if (rootIdx != UINT16_MAX) {
                UpperBodyBoneMask[rootIdx] = 1;
                // Because FlatBones is topologically sorted (ParentIndex < index), 1 linear pass marks entire subtree!
                for (size_t i = rootIdx + 1; i < n; ++i) {
                    const uint16_t p = FlatBones[i].ParentIndex;
                    if (p != UINT16_MAX && p < n && UpperBodyBoneMask[p]) {
                        UpperBodyBoneMask[i] = 1;
                    }
                }
            }
            UpperBodyMaskDirty = false;
        }

        void ResolveRootMotionBone() {
            RootMotionBoneIndex = UINT16_MAX;
            for (size_t i = 0; i < FlatBoneNames.size(); ++i) {
                std::string norm = NormalizeBoneNameForRetarget(FlatBoneNames[i]);
                if (norm == "Hips" || norm == "hips" || norm == "Pelvis" || norm == "pelvis" || norm == "Root" || norm == "root") {
                    RootMotionBoneIndex = static_cast<uint16_t>(i);
                    return;
                }
            }
        }
    };

    Animator::Animator(Ref<Skeleton> skeleton)
        : m_Skeleton(skeleton)
        , m_FlatCache(std::make_unique<FlatCache>()) {

        m_FinalBoneMatrices.resize(MAX_BONES_SUPPORTED, glm::mat4(1.0f));
        if (m_Skeleton) {
            RebuildFlatHierarchy();
            CalculateBoneTransformFlat();
        }
    }

    Animator::~Animator() = default;

    const std::unordered_map<std::string, glm::mat4>& Animator::GetBoneGlobalTransforms() const {
        if (m_FlatCache && m_FlatCache->BoneMapDirty) {
            SyncBoneGlobalTransformsMap();
        }
        return m_BoneGlobalTransforms;
    }

    void Animator::SetSkeleton(Ref<Skeleton> skeleton) {
        m_Skeleton = skeleton;
        if (m_FinalBoneMatrices.empty()) {
            m_FinalBoneMatrices.resize(MAX_BONES_SUPPORTED, glm::mat4(1.0f));
        }
        if (m_Skeleton) {
            RebuildFlatHierarchy();
            CalculateBoneTransformFlat();
        } else {
            m_FlatCache->FlatBones.clear();
            m_FlatCache->FlatBoneNames.clear();
            m_FlatCache->FlatGlobalTransforms.clear();
            m_FlatCache->BoneNameToFlatIndex.clear();
            m_FlatCache->ClipBindingsByClip.clear();
            m_FlatCache->CachedSkeletonPtr = nullptr;
            m_BoneGlobalTransforms.clear();
            m_FlatCache->BoneMapDirty = false;
        }
    }

    void Animator::PlayAnimation(Ref<AnimationClip> anim, bool loop) {
        m_CurrentAnimation = anim;
        m_CurrentTime = 0.0f;
        m_HasPrevSampled = false;
        m_TriggeredNotifiesThisFrame.clear();
        m_IsLooping = loop;
        m_IsPlaying = true;
        m_IsCrossFading = false;
        m_IsBlendSpaceActive = false;
        m_IsBlendSpace2DActive = false;
        if (anim && anim->SkeletonRef && !m_Skeleton) {
            m_Skeleton = anim->SkeletonRef;
        }
        if (m_Skeleton) {
            CalculateBoneTransformFlat();
        }
    }

    void Animator::SetCurrentTime(float time) {
        if (m_CurrentAnimation && m_CurrentAnimation->Duration > 0.0001f) {
            float dur = m_CurrentAnimation->Duration;
            if (m_IsLooping) {
                if (time > 0.0f && std::abs(time - dur) < 0.0001f) {
                    m_CurrentTime = dur;
                } else {
                    m_CurrentTime = std::fmod(time, dur);
                    if (m_CurrentTime < 0.0f) {
                        m_CurrentTime += dur;
                    }
                }
            } else {
                m_CurrentTime = std::clamp(time, 0.0f, dur);
            }
        } else {
            m_CurrentTime = std::max(0.0f, time);
        }

        // Recalculate bone transforms immediately so scrubbing in the editor is instantaneous
        if (m_Skeleton) {
            if (m_IsCrossFading && m_TargetAnimation) {
                float blendWeight = (m_CrossFadeDuration > 0.0001f) ? std::clamp(m_CrossFadeTimer / m_CrossFadeDuration, 0.0f, 1.0f) : 1.0f;
                CalculateBlendedBoneTransformFlat(
                    m_CurrentAnimation.get(), m_CurrentTime,
                    m_TargetAnimation.get(), m_TargetTime,
                    blendWeight
                );
            } else if (m_IsBlendSpaceActive && m_TargetAnimation) {
                CalculateBlendedBoneTransformFlat(
                    m_CurrentAnimation.get(), m_CurrentTime,
                    m_TargetAnimation.get(), m_TargetTime,
                    m_BlendSpaceFactor
                );
            } else {
                CalculateBoneTransformFlat();
            }
        }
    }

    void Animator::SetCurrentTimeInSeconds(float seconds) {
        float tps = (m_CurrentAnimation && m_CurrentAnimation->TicksPerSecond > 0.0001f) ? m_CurrentAnimation->TicksPerSecond : 25.0f;
        SetCurrentTime(seconds * tps);
    }

    float Animator::GetCurrentTimeInSeconds() const {
        float tps = (m_CurrentAnimation && m_CurrentAnimation->TicksPerSecond > 0.0001f) ? m_CurrentAnimation->TicksPerSecond : 25.0f;
        return (tps > 0.0001f) ? (m_CurrentTime / tps) : m_CurrentTime;
    }

    std::vector<std::pair<glm::vec3, glm::vec3>> Animator::GetDebugBoneLines() const {
        std::vector<std::pair<glm::vec3, glm::vec3>> lines;
        if (!m_Skeleton) return lines;

        if (m_FlatCache->FlatGlobalTransforms.empty()) {
            const_cast<Animator*>(this)->CalculateBoneTransformFlat();
        }
        if (m_FlatCache->BoneMapDirty) {
            SyncBoneGlobalTransformsMap();
        }

        CollectBoneLinesRecursive(m_Skeleton->RootNode, m_BoneGlobalTransforms, lines);
        return lines;
    }

    void Animator::GetAllBoneNames(std::vector<std::string>& outNames) const {
        outNames.clear();
        if (m_Skeleton) {
            m_Skeleton->GetAllBoneNames(outNames);
        }
    }

    void Animator::CrossFade(Ref<AnimationClip> targetAnim, float blendDuration, bool loop) {
        if (!m_CurrentAnimation) {
            PlayAnimation(targetAnim, loop);
            return;
        }
        if (m_CurrentAnimation == targetAnim) {
            return;
        }
        if (m_FlatCache && m_FlatCache->InertializationEnabled) {
            RequestInertialization(targetAnim, blendDuration, loop);
            return;
        }

        // UE5-style Locomotion Sync Group / Phase-Preserving CrossFade:
        // When crossfading between looping clips (e.g. Walk <-> Run <-> Strafe),
        // preserve normalized cycle phase so feet stay planted & in-sync instead of snapping to t=0!
        // One-shot actions (attacks, death, impact) always start cleanly at 0.0f.
        m_TargetAnimation = targetAnim;
        m_TargetTime = 0.0f;
        if (loop && m_IsLooping && m_CurrentAnimation && targetAnim &&
            m_CurrentAnimation->Duration > 0.001f && targetAnim->Duration > 0.001f) {
            auto isLocomotionClip = [](const AnimationClip* c) -> bool {
                std::string s = c->Name + " " + c->FilePath;
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                return s.find("walk") != std::string::npos ||
                       s.find("run") != std::string::npos ||
                       s.find("jog") != std::string::npos ||
                       s.find("sprint") != std::string::npos ||
                       s.find("strafe") != std::string::npos;
            };
            if (isLocomotionClip(m_CurrentAnimation.get()) && isLocomotionClip(targetAnim.get())) {
                float normPhase = std::fmod(m_CurrentTime, m_CurrentAnimation->Duration) / m_CurrentAnimation->Duration;
                if (normPhase < 0.0f) normPhase += 1.0f;
                m_TargetTime = normPhase * targetAnim->Duration;
            }
        }
        m_HasPrevSampled = false;
        m_TriggeredNotifiesThisFrame.clear();
        m_CrossFadeDuration = std::max(0.001f, blendDuration);
        m_CrossFadeTimer = 0.0f;
        m_IsCrossFading = true;
        m_IsLooping = loop;
        m_IsPlaying = true;
        m_IsBlendSpaceActive = false;
        m_IsBlendSpace2DActive = false;
    }

    void Animator::SetBlendSpace(Ref<AnimationClip> animA, Ref<AnimationClip> animB, float factor) {
        m_CurrentAnimation = animA;
        m_TargetAnimation = animB;
        m_BlendSpaceFactor = std::clamp(factor, 0.0f, 1.0f);
        m_IsBlendSpaceActive = true;
        m_IsBlendSpace2DActive = false;
        m_IsCrossFading = false;
        m_IsPlaying = true;
        if (animA && animA->SkeletonRef && !m_Skeleton) {
            m_Skeleton = animA->SkeletonRef;
        }
    }

    void Animator::SetBlendSpaceFactor(float factor) {
        m_BlendSpaceFactor = std::clamp(factor, 0.0f, 1.0f);
    }

    void Animator::SetBlendSpace2D(Ref<BlendSpace2D> blendSpace) {
        m_BlendSpace2D = blendSpace;
        m_IsBlendSpace2DActive = (blendSpace != nullptr);
        m_IsBlendSpaceActive = false;
        m_IsCrossFading = false;
        m_IsPlaying = true;
        if (blendSpace) {
            for (const auto& sample : blendSpace->Samples) {
                if (sample.Animation && sample.Animation->SkeletonRef && !m_Skeleton) {
                    m_Skeleton = sample.Animation->SkeletonRef;
                    break;
                }
            }
        }
    }

    void Animator::SetBlendSpace2DPosition(const glm::vec2& position) {
        m_BlendSpace2DPosition = position;
        m_IsBlendSpace2DActive = (m_BlendSpace2D != nullptr);
    }

    void Animator::SetAimOffset(float pitchRadians, float yawRadians, const std::string& spineBone) {
        m_AimPitch = pitchRadians;
        m_AimYaw = yawRadians;
        if (!spineBone.empty() && spineBone != m_AimSpineBone) {
            m_AimSpineBone = spineBone;
            m_FlatCache->AimFlagsDirty = true;
        }
    }

    void Animator::SetAimPitch(float pitchDegrees) {
        m_AimPitch = glm::radians(pitchDegrees);
    }

    bool Animator::GetSocketTransform(const std::string& socketBoneName, glm::mat4& outTransform) const {
        if (m_FlatCache->BoneMapDirty && !m_FlatCache->BoneNameToFlatIndex.empty()) {
            auto idxIt = m_FlatCache->BoneNameToFlatIndex.find(socketBoneName);
            if (idxIt != m_FlatCache->BoneNameToFlatIndex.end() && idxIt->second < m_FlatCache->FlatGlobalTransforms.size()) {
                outTransform = m_FlatCache->FlatGlobalTransforms[idxIt->second];
                return true;
            }
        }
        auto it = m_BoneGlobalTransforms.find(socketBoneName);
        if (it != m_BoneGlobalTransforms.end()) {
            outTransform = it->second;
            return true;
        }
        return false;
    }

    bool Animator::ActiveClipHasNotifyPrefix(const std::string& prefix) const {
        auto clipHasPrefix = [&](const AnimationClip* clip) -> bool {
            if (!clip) return false;
            for (const auto& n : clip->Notifies) {
                if (n.Name.rfind(prefix, 0) == 0) return true;
            }
            return false;
        };

        if (m_IsBlendSpace2DActive && m_BlendSpace2D) {
            for (const auto& sample : m_BlendSpace2D->Samples) {
                if (clipHasPrefix(sample.Animation.get())) return true;
            }
        }
        if (m_IsCrossFading || m_IsBlendSpaceActive) {
            if (clipHasPrefix(m_TargetAnimation.get())) return true;
        }
        return clipHasPrefix(m_CurrentAnimation.get());
    }

    void Animator::CheckAndTriggerNotifies(const AnimationClip* clip, float prevSec, float currSec, bool wrappedAround) {
        if (!clip || clip->Notifies.empty()) return;

        auto dispatchNotify = [&](const AnimNotifyEvent& notify) {
            m_TriggeredNotifiesThisFrame.push_back(notify);
            if (m_NotifyCallback) {
                m_NotifyCallback(notify);
            }
        };

        float durSec = clip->GetDurationInSeconds();
        if (wrappedAround) {
            // Preserve chronological order across loop boundary: first tail (prevSec, durSec], then head [0, currSec].
            for (const auto& notify : clip->Notifies) {
                if (notify.TimeStamp > prevSec && notify.TimeStamp <= durSec + 0.0001f) {
                    dispatchNotify(notify);
                }
            }
            for (const auto& notify : clip->Notifies) {
                if (notify.TimeStamp >= 0.0f && notify.TimeStamp <= currSec) {
                    dispatchNotify(notify);
                }
            }
        } else {
            for (const auto& notify : clip->Notifies) {
                bool atStart = (!m_HasPrevSampled && prevSec <= 0.0001f && notify.TimeStamp <= 0.0001f);
                if (atStart || (notify.TimeStamp > prevSec && notify.TimeStamp <= currSec)) {
                    dispatchNotify(notify);
                }
            }
        }
        m_HasPrevSampled = true;
    }

    void Animator::UpdateAnimation(float dt) {
        m_TriggeredNotifiesThisFrame.clear();
        if (!m_IsPlaying || !std::isfinite(dt) || dt < 0.0f) return;

        // Handle BlendSpace 2D (Directional Locomotion with Phase Synchronization)
        if (m_IsBlendSpace2DActive && m_BlendSpace2D && !m_BlendSpace2D->Samples.empty()) {
            auto weightedSamples = m_BlendSpace2D->EvaluateWeights(m_BlendSpace2DPosition);

            std::vector<const AnimationClip*> activeClips;
            std::vector<float> activeTimes;
            std::vector<float> activeWeights;

            float blendedDuration = 0.0f;
            float totalActiveWeight = 0.0f;
            const AnimationClip* dominantClip = nullptr;
            float maxSampleWeight = -1.0f;

            for (const auto& ws : weightedSamples) {
                if (ws.SampleIndex >= 0 && ws.SampleIndex < (int)m_BlendSpace2D->Samples.size() && ws.Weight > 0.0001f) {
                    const auto& sample = m_BlendSpace2D->Samples[ws.SampleIndex];
                    if (sample.Animation) {
                        if (ws.Weight > maxSampleWeight) {
                            maxSampleWeight = ws.Weight;
                            dominantClip = sample.Animation.get();
                        }
                        float durSec = sample.Animation->GetDurationInSeconds();
                        if (durSec > 0.0001f) {
                            blendedDuration += durSec * ws.Weight;
                            totalActiveWeight += ws.Weight;
                        }
                    }
                }
            }

            if (totalActiveWeight > 0.0001f && blendedDuration > 0.0001f) {
                blendedDuration /= totalActiveWeight;
            } else {
                blendedDuration = 1.0f;
            }

            // Advance synchronized normalized phase
            float prevPhase = m_BlendSpace2DNormalizedPhase;
            float advance = (dt * m_PlaybackSpeed) / std::max(0.001f, blendedDuration);
            float rawNextPhase = prevPhase + advance;
            bool wrapped2D = (rawNextPhase >= 1.0f);
            m_BlendSpace2DNormalizedPhase = std::fmod(rawNextPhase, 1.0f);
            if (m_BlendSpace2DNormalizedPhase < 0.0f) {
                m_BlendSpace2DNormalizedPhase += 1.0f;
            }

            if (dominantClip) {
                float domDur = dominantClip->GetDurationInSeconds();
                CheckAndTriggerNotifies(dominantClip, prevPhase * domDur, m_BlendSpace2DNormalizedPhase * domDur, wrapped2D);
            }

            if (m_Skeleton) {
                for (const auto& ws : weightedSamples) {
                    if (ws.SampleIndex >= 0 && ws.SampleIndex < (int)m_BlendSpace2D->Samples.size() && ws.Weight > 0.0001f) {
                        const auto& sample = m_BlendSpace2D->Samples[ws.SampleIndex];
                        if (sample.Animation) {
                            float clipTime = m_BlendSpace2DNormalizedPhase * sample.Animation->Duration;
                            activeClips.push_back(sample.Animation.get());
                            activeTimes.push_back(clipTime);
                            activeWeights.push_back(ws.Weight);
                        }
                    }
                }

                if (!activeClips.empty()) {
                    CalculateMultiBlendedBoneTransformFlat(
                        activeClips,
                        activeTimes,
                        activeWeights
                    );
                }
            }
            return;
        }

        // Advance primary animation
        float prevCurrentTicks = m_CurrentTime;
        bool wrappedCurrent = false;
        if (m_CurrentAnimation) {
            m_CurrentTime += m_CurrentAnimation->TicksPerSecond * dt * m_PlaybackSpeed;
            if (m_CurrentAnimation->Duration > 0.001f) {
                if (m_IsLooping) {
                    if (m_CurrentTime >= m_CurrentAnimation->Duration) {
                        wrappedCurrent = true;
                    }
                    m_CurrentTime = std::fmod(m_CurrentTime, m_CurrentAnimation->Duration);
                    if (m_CurrentTime < 0.0f) {
                        m_CurrentTime += m_CurrentAnimation->Duration;
                    }
                } else {
                    m_CurrentTime = std::clamp(m_CurrentTime, 0.0f, m_CurrentAnimation->Duration);
                }
            }
        }

        // Advance target animation if crossfading or blendspace
        float prevTargetTicks = m_TargetTime;
        bool wrappedTarget = false;
        if (m_TargetAnimation && (m_IsCrossFading || m_IsBlendSpaceActive)) {
            m_TargetTime += m_TargetAnimation->TicksPerSecond * dt * m_PlaybackSpeed;
            if (m_TargetAnimation->Duration > 0.001f) {
                if (m_IsLooping) {
                    if (m_TargetTime >= m_TargetAnimation->Duration) {
                        wrappedTarget = true;
                    }
                    m_TargetTime = std::fmod(m_TargetTime, m_TargetAnimation->Duration);
                    if (m_TargetTime < 0.0f) {
                        m_TargetTime += m_TargetAnimation->Duration;
                    }
                } else {
                    m_TargetTime = std::clamp(m_TargetTime, 0.0f, m_TargetAnimation->Duration);
                }
            }
        }

        auto ticksToSec = [](const AnimationClip* clip, float ticks) -> float {
            float tps = (clip && clip->TicksPerSecond > 0.0001f) ? clip->TicksPerSecond : 25.0f;
            return ticks / tps;
        };

        // Handle CrossFade progression & AnimNotify dispatch
        if (m_IsCrossFading) {
            m_CrossFadeTimer += dt;
            float blendWeight = std::clamp(m_CrossFadeTimer / m_CrossFadeDuration, 0.0f, 1.0f);

            if (blendWeight >= 0.35f && m_TargetAnimation) {
                CheckAndTriggerNotifies(m_TargetAnimation.get(), ticksToSec(m_TargetAnimation.get(), prevTargetTicks), ticksToSec(m_TargetAnimation.get(), m_TargetTime), wrappedTarget);
            } else if (m_CurrentAnimation) {
                CheckAndTriggerNotifies(m_CurrentAnimation.get(), ticksToSec(m_CurrentAnimation.get(), prevCurrentTicks), ticksToSec(m_CurrentAnimation.get(), m_CurrentTime), wrappedCurrent);
            }

            if (m_Skeleton) {
                CalculateBlendedBoneTransformFlat(
                    m_CurrentAnimation.get(), m_CurrentTime,
                    m_TargetAnimation.get(), m_TargetTime,
                    blendWeight
                );
            }

            if (m_CrossFadeTimer >= m_CrossFadeDuration) {
                m_CurrentAnimation = m_TargetAnimation;
                m_CurrentTime = m_TargetTime;
                m_TargetAnimation = nullptr;
                m_IsCrossFading = false;
            }
        } else if (m_IsBlendSpaceActive && m_TargetAnimation) {
            if (m_BlendSpaceFactor < 0.5f && m_CurrentAnimation) {
                CheckAndTriggerNotifies(m_CurrentAnimation.get(), ticksToSec(m_CurrentAnimation.get(), prevCurrentTicks), ticksToSec(m_CurrentAnimation.get(), m_CurrentTime), wrappedCurrent);
            } else {
                CheckAndTriggerNotifies(m_TargetAnimation.get(), ticksToSec(m_TargetAnimation.get(), prevTargetTicks), ticksToSec(m_TargetAnimation.get(), m_TargetTime), wrappedTarget);
            }

            if (m_Skeleton) {
                CalculateBlendedBoneTransformFlat(
                    m_CurrentAnimation.get(), m_CurrentTime,
                    m_TargetAnimation.get(), m_TargetTime,
                    m_BlendSpaceFactor
                );
            }
        } else {
            if (m_CurrentAnimation) {
                CheckAndTriggerNotifies(m_CurrentAnimation.get(), ticksToSec(m_CurrentAnimation.get(), prevCurrentTicks), ticksToSec(m_CurrentAnimation.get(), m_CurrentTime), wrappedCurrent);
            }
            if (m_Skeleton) {
                CalculateBoneTransformFlat();
            }
        }

        // Apply active Inertialization offset + velocity-derivative decay (UE5.3+ / Gears of War 5)
        if (m_FlatCache->InertialActive && m_Skeleton) {
            m_FlatCache->InertialTimer += dt;
            const float T = std::max(0.001f, m_FlatCache->InertialDuration);
            const float u = std::clamp(m_FlatCache->InertialTimer / T, 0.0f, 1.0f);
            // Quintic smootherstep offset decay (C2-continuous start & finish, zero overshoot)
            const float smooth = u * u * u * (u * (u * 6.0f - 15.0f) + 10.0f);
            const float w = 1.0f - smooth;
            // Hermite velocity lobe: h(0)=0, h'(0)=1 (exact outgoing velocity!), h(1)=h'(1)=h''(1)=0
            const float om = 1.0f - u;
            const float hVel = T * u * om * om * om;
            m_FlatCache->InertialLastWeight = w;

            auto expQuat = [](const glm::vec3& rotVec) -> glm::quat {
                const float angle = glm::length(rotVec);
                if (angle < 1e-5f) return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                const float half = angle * 0.5f;
                const glm::vec3 axis = rotVec / angle;
                return glm::quat(std::cos(half), axis * std::sin(half));
            };

            if (w > 0.0005f || hVel > 0.0001f) {
                const size_t n = m_FlatCache->FlatBones.size();
                const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;
                for (size_t i = 0; i < n; ++i) {
                    if (i >= m_FlatCache->InertialPosOffset.size()) break;
                    const FlatBone& fb = m_FlatCache->FlatBones[i];
                    const glm::mat4 localM = (fb.ParentIndex == UINT16_MAX)
                        ? m_FlatCache->FlatGlobalTransforms[i]
                        : glm::inverse(m_FlatCache->FlatGlobalTransforms[fb.ParentIndex]) * m_FlatCache->FlatGlobalTransforms[i];
                    glm::vec3 pos, sc, sk; glm::quat rot; glm::vec4 pp;
                    glm::decompose(localM, sc, rot, pos, sk, pp);

                    pos += m_FlatCache->InertialPosOffset[i] * w;
                    if (i < m_FlatCache->InertialPosVel.size()) {
                        pos += m_FlatCache->InertialPosVel[i] * hVel;
                    }
                    glm::vec3 rotDeltaVec = (i < m_FlatCache->InertialRotVecOffset.size())
                        ? (m_FlatCache->InertialRotVecOffset[i] * w)
                        : glm::vec3(0.0f);
                    if (i < m_FlatCache->InertialRotVecVel.size()) {
                        rotDeltaVec += m_FlatCache->InertialRotVecVel[i] * hVel;
                    }
                    rot = glm::normalize(expQuat(rotDeltaVec) * rot);

                    const glm::mat4 blendedLocal = glm::translate(glm::mat4(1.0f), pos) *
                                                   glm::mat4_cast(rot) *
                                                   glm::scale(glm::mat4(1.0f), sc);
                    const glm::mat4 globalT = (fb.ParentIndex == UINT16_MAX)
                        ? blendedLocal
                        : (m_FlatCache->FlatGlobalTransforms[fb.ParentIndex] * blendedLocal);
                    m_FlatCache->FlatGlobalTransforms[i] = globalT;
                    if (fb.BoneID >= 0 && static_cast<size_t>(fb.BoneID) < m_FinalBoneMatrices.size()) {
                        m_FinalBoneMatrices[fb.BoneID] = globalInv * globalT * fb.OffsetMatrix;
                    }
                }
                m_FlatCache->BoneMapDirty = true;
            }
            if (u >= 1.0f) {
                m_FlatCache->InertialActive = false;
                m_FlatCache->InertialLastWeight = 0.0f;
            }
        }

        // Snapshot local pose & frame dt for exact velocity-derivative inertialization on next transition
        if (m_FlatCache->InertializationEnabled && m_Skeleton && dt > 1e-4f) {
            const size_t n = m_FlatCache->FlatBones.size();
            if (m_FlatCache->FlatGlobalTransforms.size() >= n && n > 0) {
                m_FlatCache->PrevLocalPos.resize(n, glm::vec3(0.0f));
                m_FlatCache->PrevLocalRot.resize(n, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
                for (size_t i = 0; i < n; ++i) {
                    const FlatBone& fb = m_FlatCache->FlatBones[i];
                    const glm::mat4 localM = (fb.ParentIndex == UINT16_MAX)
                        ? m_FlatCache->FlatGlobalTransforms[i]
                        : glm::inverse(m_FlatCache->FlatGlobalTransforms[fb.ParentIndex]) * m_FlatCache->FlatGlobalTransforms[i];
                    glm::vec3 sc, sk; glm::vec4 pp;
                    glm::decompose(localM, sc, m_FlatCache->PrevLocalRot[i], m_FlatCache->PrevLocalPos[i], sk, pp);
                }
                m_FlatCache->PrevLocalDt = dt;
                m_FlatCache->HasPrevLocalPose = true;
            }
        }

        // Advance Upper-Body Layered clip and apply masked local blend on top of final pose
        if (m_FlatCache->UpperBodyClip && m_FlatCache->UpperBodyWeight > 0.001f && m_Skeleton) {
            auto& ubClip = m_FlatCache->UpperBodyClip;
            const float ubTps = (ubClip->TicksPerSecond > 0.0001f) ? ubClip->TicksPerSecond : 25.0f;
            m_FlatCache->UpperBodyTime += ubTps * dt;
            if (ubClip->Duration > 0.0001f) {
                if (m_FlatCache->UpperBodyLoop) {
                    m_FlatCache->UpperBodyTime = std::fmod(m_FlatCache->UpperBodyTime, ubClip->Duration);
                    if (m_FlatCache->UpperBodyTime < 0.0f) m_FlatCache->UpperBodyTime += ubClip->Duration;
                } else if (m_FlatCache->UpperBodyTime >= ubClip->Duration) {
                    m_FlatCache->UpperBodyTime = ubClip->Duration;
                    // Auto-clear non-looping upper body action when finished
                    m_FlatCache->UpperBodyClip = nullptr;
                    m_FlatCache->UpperBodyWeight = 0.0f;
                }
            }
            if (m_FlatCache->UpperBodyClip && m_FlatCache->UpperBodyWeight > 0.001f) {
                if (m_FlatCache->UpperBodyMaskDirty) m_FlatCache->RebuildUpperBodyMask();
                const BoneChannel* const* ubChannels = GetFlatClipChannels(m_FlatCache->UpperBodyClip.get(), 6);
                const size_t n = m_FlatCache->FlatBones.size();
                const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;
                const float ubW = m_FlatCache->UpperBodyWeight;
                const float ubT = m_FlatCache->UpperBodyTime;
                for (size_t i = 0; i < n; ++i) {
                    if (i >= m_FlatCache->UpperBodyBoneMask.size() || !m_FlatCache->UpperBodyBoneMask[i]) continue;
                    const FlatBone& fb = m_FlatCache->FlatBones[i];
                    if (ubChannels && ubChannels[i]) {
                        glm::mat4 baseLocal = (fb.ParentIndex == UINT16_MAX)
                            ? m_FlatCache->FlatGlobalTransforms[i]
                            : glm::inverse(m_FlatCache->FlatGlobalTransforms[fb.ParentIndex]) * m_FlatCache->FlatGlobalTransforms[i];
                        glm::vec3 bScale, bPos, bSkew; glm::quat bRot; glm::vec4 bPersp;
                        glm::decompose(baseLocal, bScale, bRot, bPos, bSkew, bPersp);
                        glm::vec3 uPos = ubChannels[i]->InterpolatePosition(ubT);
                        glm::quat uRot = ubChannels[i]->InterpolateRotation(ubT);
                        glm::vec3 uScale = ubChannels[i]->InterpolateScale(ubT);
                        glm::mat4 blendedLocal = glm::translate(glm::mat4(1.0f), glm::mix(bPos, uPos, ubW)) *
                                                 glm::mat4_cast(glm::slerp(bRot, uRot, ubW)) *
                                                 glm::scale(glm::mat4(1.0f), glm::mix(bScale, uScale, ubW));
                        const glm::mat4 globalT = (fb.ParentIndex == UINT16_MAX)
                            ? blendedLocal
                            : (m_FlatCache->FlatGlobalTransforms[fb.ParentIndex] * blendedLocal);
                        m_FlatCache->FlatGlobalTransforms[i] = globalT;
                        if (fb.BoneID >= 0) {
                            m_FinalBoneMatrices[fb.BoneID] = globalInv * globalT * fb.OffsetMatrix;
                        }
                    } else if (fb.ParentIndex != UINT16_MAX) {
                        const glm::mat4 globalT = m_FlatCache->FlatGlobalTransforms[fb.ParentIndex] * fb.LocalTransform;
                        m_FlatCache->FlatGlobalTransforms[i] = globalT;
                        if (fb.BoneID >= 0) {
                            m_FinalBoneMatrices[fb.BoneID] = globalInv * globalT * fb.OffsetMatrix;
                        }
                    }
                }
                m_FlatCache->BoneMapDirty = true;
            }
        }

        // Root Motion extraction (XZ delta from Hips/Root bone; strips XZ drift from visual pose)
        if (m_FlatCache->RootMotionEnabled && m_Skeleton && m_FlatCache->RootMotionBoneIndex != UINT16_MAX) {
            const uint16_t ri = m_FlatCache->RootMotionBoneIndex;
            if (ri < m_FlatCache->FlatGlobalTransforms.size()) {
                glm::vec3 curRoot = glm::vec3(m_FlatCache->FlatGlobalTransforms[ri][3]);
                if (m_FlatCache->HasPrevRootPos && !wrappedCurrent) {
                    glm::vec3 step(curRoot.x - m_FlatCache->PrevRootPos.x, 0.0f, curRoot.z - m_FlatCache->PrevRootPos.z);
                    // Ignore sudden teleport spikes
                    if (glm::length(step) < 1.5f) {
                        m_FlatCache->RootMotionDelta += step;
                    }
                }
                m_FlatCache->PrevRootPos = curRoot;
                m_FlatCache->CurrentRootPos = curRoot;
                m_FlatCache->HasPrevRootPos = true;

                // Strip XZ offset so mesh stays centered on gameplay capsule while Y keeps authored vertical motion
                glm::mat4 strip = glm::translate(glm::mat4(1.0f), glm::vec3(-curRoot.x, 0.0f, -curRoot.z));
                const size_t n = m_FlatCache->FlatBones.size();
                const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;
                for (size_t i = ri; i < n; ++i) {
                    const FlatBone& fb = m_FlatCache->FlatBones[i];
                    if (i == ri || (fb.ParentIndex != UINT16_MAX && fb.ParentIndex >= ri)) {
                        m_FlatCache->FlatGlobalTransforms[i] = strip * m_FlatCache->FlatGlobalTransforms[i];
                        if (fb.BoneID >= 0) {
                            m_FinalBoneMatrices[fb.BoneID] = globalInv * m_FlatCache->FlatGlobalTransforms[i] * fb.OffsetMatrix;
                        }
                    }
                }
                m_FlatCache->BoneMapDirty = true;
            }
        }

        // Physical Hit-Reaction PD-Controller (steps & layers recoil quaternion onto Spine/Chest + descendants)
        if (m_FlatCache->HitReaction.Active) {
            PhysicalHitReactionSolver::Step(m_FlatCache->HitReaction, m_FlatCache->HitReactionCfg, dt);
            if (m_FlatCache->HitReaction.Active && m_Skeleton) {
                if (m_FlatCache->HitReactionBoneIndex == UINT16_MAX) {
                    m_FlatCache->ResolveHitReactionBone();
                }
                const uint16_t hi = m_FlatCache->HitReactionBoneIndex;
                if (hi != UINT16_MAX && hi < m_FlatCache->FlatGlobalTransforms.size()) {
                    const glm::quat recoilQ = PhysicalHitReactionSolver::GetBoneRotationOffset(m_FlatCache->HitReaction);
                    const glm::vec3 pivot = glm::vec3(m_FlatCache->FlatGlobalTransforms[hi][3]);
                    const glm::mat4 recoilMat = glm::translate(glm::mat4(1.0f), pivot) *
                                                glm::mat4_cast(recoilQ) *
                                                glm::translate(glm::mat4(1.0f), -pivot);
                    const size_t n = m_FlatCache->FlatBones.size();
                    const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;
                    for (size_t i = hi; i < n; ++i) {
                        const FlatBone& fb = m_FlatCache->FlatBones[i];
                        bool isDesc = (i == hi);
                        if (!isDesc) {
                            uint16_t p = fb.ParentIndex;
                            while (p != UINT16_MAX && p >= hi) {
                                if (p == hi) { isDesc = true; break; }
                                p = m_FlatCache->FlatBones[p].ParentIndex;
                            }
                        }
                        if (isDesc) {
                            m_FlatCache->FlatGlobalTransforms[i] = recoilMat * m_FlatCache->FlatGlobalTransforms[i];
                            if (fb.BoneID >= 0) {
                                m_FinalBoneMatrices[fb.BoneID] = globalInv * m_FlatCache->FlatGlobalTransforms[i] * fb.OffsetMatrix;
                            }
                        }
                    }
                    m_FlatCache->BoneMapDirty = true;
                }
            }
        }
    }

    void Animator::EnsureFlatHierarchy() const {
        if (!m_Skeleton) return;
        if (m_FlatCache->CachedSkeletonPtr != m_Skeleton.get() || m_FlatCache->FlatBones.empty()) {
            const_cast<Animator*>(this)->RebuildFlatHierarchy();
        }
    }

    void Animator::RebuildFlatHierarchy() {
        m_FlatCache->FlatBones.clear();
        m_FlatCache->FlatBoneNames.clear();
        m_FlatCache->FlatGlobalTransforms.clear();
        m_FlatCache->BoneNameToFlatIndex.clear();
        m_FlatCache->ClipBindingsByClip.clear();
        m_FlatCache->CachedSkeletonPtr = m_Skeleton.get();
        if (!m_Skeleton) return;

        auto flatten = [&](auto& self, const SkeletonNode& node, uint16_t parentIdx) -> void {
            if (m_FlatCache->FlatBones.size() >= static_cast<size_t>(UINT16_MAX - 1)) {
                return;
            }
            const uint16_t myIdx = static_cast<uint16_t>(m_FlatCache->FlatBones.size());
            FlatBone fb{};
            fb.LocalTransform = node.Transformation;
            fb.ParentIndex = parentIdx;
            if (const BoneInfo* bi = m_Skeleton->GetBoneInfo(node.Name)) {
                if (bi->ID >= 0 && bi->ID < MAX_BONES_SUPPORTED) {
                    fb.BoneID = static_cast<int16_t>(bi->ID);
                    fb.OffsetMatrix = bi->OffsetMatrix;
                }
            }
            m_FlatCache->FlatBones.push_back(fb);
            m_FlatCache->FlatBoneNames.push_back(node.Name);
            m_FlatCache->BoneNameToFlatIndex.emplace(node.Name, myIdx);

            for (const auto& child : node.Children) {
                self(self, child, myIdx);
            }
        };

        flatten(flatten, m_Skeleton->RootNode, UINT16_MAX);
        m_FlatCache->FlatGlobalTransforms.resize(m_FlatCache->FlatBones.size(), glm::mat4(1.0f));
        m_FlatCache->AimFlagsDirty = true;
        m_FlatCache->UpperBodyMaskDirty = true;
        m_FlatCache->ResolveRootMotionBone();
        m_FlatCache->ResolveHitReactionBone();
        RefreshAimFlags();
        m_FlatCache->BoneMapDirty = true;
    }

    void Animator::PlayUpperBodyLayer(Ref<AnimationClip> clip, float weight, bool loop, const std::string& maskRootBone) {
        m_FlatCache->UpperBodyClip = clip;
        m_FlatCache->UpperBodyTime = 0.0f;
        m_FlatCache->UpperBodyWeight = std::clamp(weight, 0.0f, 1.0f);
        m_FlatCache->UpperBodyLoop = loop;
        if (!maskRootBone.empty() && m_FlatCache->UpperBodyMaskBone != maskRootBone) {
            m_FlatCache->UpperBodyMaskBone = maskRootBone;
            m_FlatCache->UpperBodyMaskDirty = true;
        }
    }

    void Animator::SetUpperBodyLayerWeight(float weight) {
        m_FlatCache->UpperBodyWeight = std::clamp(weight, 0.0f, 1.0f);
    }

    void Animator::ClearUpperBodyLayer() {
        m_FlatCache->UpperBodyClip = nullptr;
        m_FlatCache->UpperBodyTime = 0.0f;
        m_FlatCache->UpperBodyWeight = 0.0f;
    }

    bool Animator::IsUpperBodyLayerActive() const {
        return m_FlatCache->UpperBodyClip != nullptr && m_FlatCache->UpperBodyWeight > 0.001f;
    }

    void Animator::SetRootMotionEnabled(bool enabled) {
        if (m_FlatCache->RootMotionEnabled != enabled) {
            m_FlatCache->RootMotionEnabled = enabled;
            m_FlatCache->HasPrevRootPos = false;
            m_FlatCache->RootMotionDelta = glm::vec3(0.0f);
        }
    }

    bool Animator::IsRootMotionEnabled() const {
        return m_FlatCache->RootMotionEnabled;
    }

    glm::vec3 Animator::ConsumeRootMotionDelta() {
        glm::vec3 delta = m_FlatCache->RootMotionDelta;
        m_FlatCache->RootMotionDelta = glm::vec3(0.0f);
        return delta;
    }

    glm::vec3 Animator::GetRootMotionDelta() const {
        return m_FlatCache->RootMotionDelta;
    }

    void Animator::TriggerHitReaction(const glm::vec3& hitDirectionLocal, float impulseMagnitude, const std::string& boneName) {
        if (!boneName.empty()) {
            m_FlatCache->HitReactionBoneName = boneName;
            m_FlatCache->ResolveHitReactionBone();
        }
        PhysicalHitReactionSolver::ApplyImpact(m_FlatCache->HitReaction, m_FlatCache->HitReactionCfg, hitDirectionLocal, impulseMagnitude);
    }

    bool Animator::IsHitReactionActive() const {
        return m_FlatCache->HitReaction.Active;
    }

    glm::quat Animator::GetHitReactionBoneOffset() const {
        return PhysicalHitReactionSolver::GetBoneRotationOffset(m_FlatCache->HitReaction);
    }

    void Animator::SetMotionMatchingEnabled(bool enabled) {
        m_FlatCache->MotionMatchingEnabled = enabled;
        if (!enabled) {
            m_FlatCache->Matcher.Reset();
        }
    }

    bool Animator::IsMotionMatchingEnabled() const {
        return m_FlatCache->MotionMatchingEnabled;
    }

    void Animator::SetInertializationEnabled(bool enabled) {
        if (m_FlatCache) {
            m_FlatCache->InertializationEnabled = enabled;
            if (!enabled) {
                m_FlatCache->InertialActive = false;
                m_FlatCache->InertialLastWeight = 0.0f;
            }
        }
    }

    bool Animator::IsInertializationEnabled() const {
        return m_FlatCache && m_FlatCache->InertializationEnabled;
    }

    bool Animator::IsInertializing() const {
        return m_FlatCache && m_FlatCache->InertialActive;
    }

    float Animator::GetInertializationWeight() const {
        return m_FlatCache ? m_FlatCache->InertialLastWeight : 0.0f;
    }

    void Animator::RequestInertialization(Ref<AnimationClip> targetAnim, float blendDuration, bool loop) {
        if (!targetAnim) return;
        if (!m_CurrentAnimation || !m_Skeleton || !m_FlatCache) {
            PlayAnimation(targetAnim, loop);
            return;
        }
        if (m_CurrentAnimation == targetAnim) return;

        const size_t n = m_FlatCache->FlatBones.size();
        if (n == 0 || m_FlatCache->FlatGlobalTransforms.size() < n) {
            PlayAnimation(targetAnim, loop);
            return;
        }

        // 1. Capture exact current local pose (already includes any active mid-blend inertialization
        //    offset, making rapid Attack -> Dodge -> Run interrupts 100% continuous!).
        std::vector<glm::vec3> prevPos(n, glm::vec3(0.0f));
        std::vector<glm::quat> prevRot(n, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        for (size_t i = 0; i < n; ++i) {
            const FlatBone& fb = m_FlatCache->FlatBones[i];
            const glm::mat4 localM = (fb.ParentIndex == UINT16_MAX)
                ? m_FlatCache->FlatGlobalTransforms[i]
                : glm::inverse(m_FlatCache->FlatGlobalTransforms[fb.ParentIndex]) * m_FlatCache->FlatGlobalTransforms[i];
            glm::vec3 sc, sk; glm::vec4 pp;
            glm::decompose(localM, sc, prevRot[i], prevPos[i], sk, pp);
        }

        // 2. Preserve normalized locomotion phase if transitioning between looping locomotion clips
        float startTime = 0.0f;
        if (loop && m_IsLooping && m_CurrentAnimation->Duration > 0.001f && targetAnim->Duration > 0.001f) {
            auto isLoco = [](const AnimationClip* c) -> bool {
                std::string s = c->Name + " " + c->FilePath;
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
                return s.find("walk") != std::string::npos || s.find("run") != std::string::npos ||
                       s.find("jog") != std::string::npos || s.find("sprint") != std::string::npos ||
                       s.find("strafe") != std::string::npos;
            };
            if (isLoco(m_CurrentAnimation.get()) && isLoco(targetAnim.get())) {
                float phase = std::fmod(m_CurrentTime, m_CurrentAnimation->Duration) / m_CurrentAnimation->Duration;
                if (phase < 0.0f) phase += 1.0f;
                startTime = phase * targetAnim->Duration;
            }
        }

        // 3. Switch IMMEDIATELY to single active clip (zero dual-clip CrossFade!)
        m_CurrentAnimation = targetAnim;
        m_CurrentTime = startTime;
        m_TargetAnimation = nullptr;
        m_IsCrossFading = false;
        m_IsBlendSpaceActive = false;
        m_IsBlendSpace2DActive = false;
        m_IsLooping = loop;
        m_IsPlaying = true;
        m_HasPrevSampled = false;
        m_TriggeredNotifiesThisFrame.clear();

        // 4. Evaluate fresh target pose and compute residual local-space offsets
        CalculateBoneTransformFlat();

        auto logQuatVec = [](const glm::quat& qIn) -> glm::vec3 {
            glm::quat q = (qIn.w < 0.0f) ? -qIn : qIn;
            const float vecLen = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z);
            if (vecLen < 1e-5f) return glm::vec3(0.0f);
            const float angle = 2.0f * std::atan2(vecLen, std::clamp(q.w, -1.0f, 1.0f));
            return glm::vec3(q.x, q.y, q.z) * (angle / vecLen);
        };

        const bool hasVel = m_FlatCache->HasPrevLocalPose &&
                            m_FlatCache->PrevLocalDt > 1e-4f &&
                            m_FlatCache->PrevLocalPos.size() == n &&
                            m_FlatCache->PrevLocalRot.size() == n;
        const float invPrevDt = hasVel ? (1.0f / m_FlatCache->PrevLocalDt) : 0.0f;

        m_FlatCache->InertialPosOffset.resize(n, glm::vec3(0.0f));
        m_FlatCache->InertialPosVel.resize(n, glm::vec3(0.0f));
        m_FlatCache->InertialRotVecOffset.resize(n, glm::vec3(0.0f));
        m_FlatCache->InertialRotVecVel.resize(n, glm::vec3(0.0f));
        m_FlatCache->InertialRotOffset.resize(n, glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        for (size_t i = 0; i < n; ++i) {
            const FlatBone& fb = m_FlatCache->FlatBones[i];
            const glm::mat4 localM = (fb.ParentIndex == UINT16_MAX)
                ? m_FlatCache->FlatGlobalTransforms[i]
                : glm::inverse(m_FlatCache->FlatGlobalTransforms[fb.ParentIndex]) * m_FlatCache->FlatGlobalTransforms[i];
            glm::vec3 tPos, sc, sk; glm::quat tRot; glm::vec4 pp;
            glm::decompose(localM, sc, tRot, tPos, sk, pp);

            m_FlatCache->InertialPosOffset[i] = prevPos[i] - tPos;
            glm::quat qDiff = prevRot[i] * glm::inverse(tRot);
            if (qDiff.w < 0.0f) qDiff = -qDiff; // shortest arc
            qDiff = glm::normalize(qDiff);
            m_FlatCache->InertialRotOffset[i] = qDiff;
            m_FlatCache->InertialRotVecOffset[i] = logQuatVec(qDiff);

            if (hasVel) {
                glm::vec3 linVel = (prevPos[i] - m_FlatCache->PrevLocalPos[i]) * invPrevDt;
                const float linLen = glm::length(linVel);
                if (linLen > 25.0f) linVel *= (25.0f / linLen); // clamp teleport spikes
                m_FlatCache->InertialPosVel[i] = linVel;

                glm::quat qStep = prevRot[i] * glm::inverse(m_FlatCache->PrevLocalRot[i]);
                glm::vec3 angVel = logQuatVec(glm::normalize(qStep)) * invPrevDt;
                const float angLen = glm::length(angVel);
                if (angLen > 25.0f) angVel *= (25.0f / angLen);
                m_FlatCache->InertialRotVecVel[i] = angVel;
            } else {
                m_FlatCache->InertialPosVel[i] = glm::vec3(0.0f);
                m_FlatCache->InertialRotVecVel[i] = glm::vec3(0.0f);
            }
        }

        m_FlatCache->InertialTimer = 0.0f;
        m_FlatCache->InertialDuration = std::max(0.001f, blendDuration);
        m_FlatCache->InertialLastWeight = 1.0f;
        m_FlatCache->InertialActive = true;
    }

    void Animator::ClearMotionDatabase() {
        m_FlatCache->MotionDB.Clear();
        m_FlatCache->MotionClipPaths.clear();
        m_FlatCache->Matcher.Reset();
    }

    void Animator::AddMotionPose(const std::string& clipPath, float timestamp, const glm::vec2& localVelocityXZ, const glm::vec2& localFacingXZ) {
        uint32_t clipIdx = static_cast<uint32_t>(m_FlatCache->MotionClipPaths.size());
        for (size_t i = 0; i < m_FlatCache->MotionClipPaths.size(); ++i) {
            if (m_FlatCache->MotionClipPaths[i] == clipPath) {
                clipIdx = static_cast<uint32_t>(i);
                break;
            }
        }
        if (clipIdx == m_FlatCache->MotionClipPaths.size()) {
            m_FlatCache->MotionClipPaths.push_back(clipPath);
        }
        m_FlatCache->MotionDB.AddPose(
            MotionMatchingDatabase::MakeLocomotionFeature(clipIdx, timestamp, localVelocityXZ, localFacingXZ)
        );
    }

    bool Animator::UpdateMotionMatching(const glm::vec2& desiredVelocityXZ, const glm::vec2& desiredFacingXZ, float deltaTime, float blendDuration) {
        if (!m_FlatCache->MotionMatchingEnabled || m_FlatCache->MotionDB.GetPoseCount() == 0) {
            return false;
        }
        constexpr float kSampleTimes[kMotionTrajectorySamples] = { 0.2f, 0.4f, 0.6f };
        const glm::vec2 normDir = glm::length(desiredFacingXZ) > 1e-4f
            ? glm::normalize(desiredFacingXZ)
            : glm::vec2(0.0f, 1.0f);

        MotionMatchingQuery q{};
        for (size_t i = 0; i < kMotionTrajectorySamples; ++i) {
            q.FuturePos[i] = desiredVelocityXZ * kSampleTimes[i];
            q.FutureDir[i] = normDir;
        }
        q.HipVel = glm::vec3(desiredVelocityXZ.x, 0.0f, desiredVelocityXZ.y);

        const MotionMatchResult match = m_FlatCache->Matcher.Update(m_FlatCache->MotionDB, q, deltaTime);
        if (match.Valid && match.ChangedClip && match.ClipIndex < m_FlatCache->MotionClipPaths.size()) {
            const std::string& clipPath = m_FlatCache->MotionClipPaths[match.ClipIndex];
            if (auto clip = AnimationClip::LoadFromFile(clipPath, m_Skeleton)) {
                CrossFade(clip, blendDuration, true);
                return true;
            }
        }
        return false;
    }

    void Animator::RefreshAimFlags() {
        const size_t n = m_FlatCache->FlatBones.size();
        for (size_t i = 0; i < n; ++i) {
            const std::string& name = m_FlatCache->FlatBoneNames[i];
            uint8_t flags = 0;
            if (name == m_AimSpineBone || name.find("Spine") != std::string::npos || name.find("spine") != std::string::npos) {
                flags |= 0x1;
            } else if (name == m_AimHeadBone || name.find("Head") != std::string::npos || name.find("head") != std::string::npos) {
                flags |= 0x2;
            }
            m_FlatCache->FlatBones[i].AimFlags = flags;
        }
        m_FlatCache->AimFlagsDirty = false;
    }

    const BoneChannel* const* Animator::GetFlatClipChannels(const AnimationClip* clip, size_t /*cacheSlot*/) {
        if (!clip) return nullptr;
        FlatCache::FlatClipBinding& binding = m_FlatCache->ClipBindingsByClip[clip];
        const size_t boneCount = m_FlatCache->FlatBones.size();
        if (binding.Clip != clip || binding.ChannelCount != clip->Channels.size() || binding.Channels.size() != boneCount) {
            binding.Clip = clip;
            binding.ChannelCount = clip->Channels.size();
            binding.Channels.resize(boneCount, nullptr);
            size_t exactHits = 0;
            size_t retargetedHits = 0;
            std::unordered_map<std::string, const BoneChannel*> normalizedChannels;
            bool builtNormalizedMap = false;

            for (size_t i = 0; i < boneCount; ++i) {
                const std::string& boneName = m_FlatCache->FlatBoneNames[i];
                const BoneChannel* ch = clip->FindChannel(boneName);
                if (ch) {
                    ++exactHits;
                    binding.Channels[i] = ch;
                    continue;
                }
                if (!builtNormalizedMap) {
                    normalizedChannels.reserve(clip->Channels.size());
                    for (const auto& [chName, chData] : clip->Channels) {
                        normalizedChannels.emplace(NormalizeBoneNameForRetarget(chName), &chData);
                    }
                    builtNormalizedMap = true;
                }
                const std::string normBone = NormalizeBoneNameForRetarget(boneName);
                if (auto it = normalizedChannels.find(normBone); it != normalizedChannels.end()) {
                    binding.Channels[i] = it->second;
                    ++retargetedHits;
                } else {
                    binding.Channels[i] = nullptr;
                }
            }
            if (retargetedHits > 0) {
                ENG_CORE_INFO("[SkeletalAnim] Auto-retargeted {} bone(s) (exact={}) for clip '{}' via namespace prefix normalization.",
                    retargetedHits, exactHits, clip->Name.empty() ? clip->FilePath : clip->Name);
            }
        }
        return binding.Channels.data();
    }

    void Animator::SyncBoneGlobalTransformsMap() const {
        const size_t n = m_FlatCache->FlatBoneNames.size();
        if (n == m_FlatCache->FlatGlobalTransforms.size()) {
            for (size_t i = 0; i < n; ++i) {
                m_BoneGlobalTransforms[m_FlatCache->FlatBoneNames[i]] = m_FlatCache->FlatGlobalTransforms[i];
            }
        }
        m_FlatCache->BoneMapDirty = false;
    }

    void Animator::CalculateBoneTransformFlat() {
        EnsureFlatHierarchy();
        const size_t boneCount = m_FlatCache->FlatBones.size();
        if (boneCount == 0) return;

        const bool hasAim = (std::abs(m_AimPitch) > 0.001f || std::abs(m_AimYaw) > 0.001f);
        glm::mat4 aimRot(1.0f);
        if (hasAim) {
            if (m_FlatCache->AimFlagsDirty) RefreshAimFlags();
            aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
            aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
        }

        const BoneChannel* const* channels = GetFlatClipChannels(m_CurrentAnimation.get(), 0);
        const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;

        for (size_t i = 0; i < boneCount; ++i) {
            const FlatBone& fb = m_FlatCache->FlatBones[i];
            glm::mat4 nodeTransform = (channels && channels[i])
                ? channels[i]->Interpolate(m_CurrentTime)
                : fb.LocalTransform;

            if (hasAim && fb.AimFlags != 0) {
                nodeTransform = nodeTransform * aimRot;
            }

            const glm::mat4 globalTransform = (fb.ParentIndex == UINT16_MAX)
                ? nodeTransform
                : (m_FlatCache->FlatGlobalTransforms[fb.ParentIndex] * nodeTransform);
            m_FlatCache->FlatGlobalTransforms[i] = globalTransform;

            if (fb.BoneID >= 0) {
                m_FinalBoneMatrices[fb.BoneID] = globalInv * globalTransform * fb.OffsetMatrix;
            }
        }
        m_FlatCache->BoneMapDirty = true;
    }

    void Animator::CalculateBlendedBoneTransformFlat(
        const AnimationClip* animA, float timeA,
        const AnimationClip* animB, float timeB,
        float blendWeight
    ) {
        EnsureFlatHierarchy();
        const size_t boneCount = m_FlatCache->FlatBones.size();
        if (boneCount == 0) return;

        const bool hasAim = (std::abs(m_AimPitch) > 0.001f || std::abs(m_AimYaw) > 0.001f);
        glm::mat4 aimRot(1.0f);
        if (hasAim) {
            if (m_FlatCache->AimFlagsDirty) RefreshAimFlags();
            aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
            aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
        }

        const BoneChannel* const* channelsA = GetFlatClipChannels(animA, 0);
        const BoneChannel* const* channelsB = GetFlatClipChannels(animB, 1);
        const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;

        for (size_t i = 0; i < boneCount; ++i) {
            const FlatBone& fb = m_FlatCache->FlatBones[i];
            const BoneChannel* chA = channelsA ? channelsA[i] : nullptr;
            const BoneChannel* chB = channelsB ? channelsB[i] : nullptr;

            glm::mat4 nodeTransform = fb.LocalTransform;
            if (chA && chB) {
                const glm::vec3 blendedPos = glm::mix(chA->InterpolatePosition(timeA), chB->InterpolatePosition(timeB), blendWeight);
                const glm::quat blendedRot = glm::normalize(glm::slerp(chA->InterpolateRotation(timeA), chB->InterpolateRotation(timeB), blendWeight));
                const glm::vec3 blendedScale = glm::mix(chA->InterpolateScale(timeA), chB->InterpolateScale(timeB), blendWeight);
                nodeTransform = glm::translate(glm::mat4(1.0f), blendedPos) * glm::mat4_cast(blendedRot) * glm::scale(glm::mat4(1.0f), blendedScale);
            } else if (chA) {
                nodeTransform = chA->Interpolate(timeA);
            } else if (chB) {
                nodeTransform = chB->Interpolate(timeB);
            }

            if (hasAim && fb.AimFlags != 0) {
                nodeTransform = nodeTransform * aimRot;
            }

            const glm::mat4 globalTransform = (fb.ParentIndex == UINT16_MAX)
                ? nodeTransform
                : (m_FlatCache->FlatGlobalTransforms[fb.ParentIndex] * nodeTransform);
            m_FlatCache->FlatGlobalTransforms[i] = globalTransform;

            if (fb.BoneID >= 0) {
                m_FinalBoneMatrices[fb.BoneID] = globalInv * globalTransform * fb.OffsetMatrix;
            }
        }
        m_FlatCache->BoneMapDirty = true;
    }

    void Animator::CalculateMultiBlendedBoneTransformFlat(
        const std::vector<const AnimationClip*>& clips,
        const std::vector<float>& times,
        const std::vector<float>& weights
    ) {
        EnsureFlatHierarchy();
        const size_t boneCount = m_FlatCache->FlatBones.size();
        if (boneCount == 0) return;

        const bool hasAim = (std::abs(m_AimPitch) > 0.001f || std::abs(m_AimYaw) > 0.001f);
        glm::mat4 aimRot(1.0f);
        if (hasAim) {
            if (m_FlatCache->AimFlagsDirty) RefreshAimFlags();
            aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
            aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
        }

        const size_t clipCount = clips.size();
        std::vector<const BoneChannel* const*> clipChannelTables(clipCount, nullptr);
        for (size_t c = 0; c < clipCount; ++c) {
            clipChannelTables[c] = GetFlatClipChannels(clips[c], c);
        }

        const glm::mat4& globalInv = m_Skeleton->GlobalInverseTransform;

        for (size_t i = 0; i < boneCount; ++i) {
            const FlatBone& fb = m_FlatCache->FlatBones[i];
            glm::mat4 nodeTransform = fb.LocalTransform;

            glm::vec3 blendedPos(0.0f);
            glm::vec3 blendedScale(0.0f);
            glm::quat blendedRot(0.0f, 0.0f, 0.0f, 0.0f);
            float totalWeight = 0.0f;
            glm::quat referenceRot(1.0f, 0.0f, 0.0f, 0.0f);
            bool hasReference = false;

            for (size_t c = 0; c < clipCount; ++c) {
                const float w = weights[c];
                if (w <= 0.0001f) continue;

                const BoneChannel* const* table = clipChannelTables[c];
                const BoneChannel* channel = table ? table[i] : nullptr;

                glm::vec3 pos(0.0f);
                glm::quat rot(1.0f, 0.0f, 0.0f, 0.0f);
                glm::vec3 scale(1.0f);
                if (channel) {
                    pos = channel->InterpolatePosition(times[c]);
                    rot = channel->InterpolateRotation(times[c]);
                    scale = channel->InterpolateScale(times[c]);
                } else {
                    pos = glm::vec3(fb.LocalTransform[3]);
                    rot = glm::quat_cast(fb.LocalTransform);
                    scale = glm::vec3(glm::length(fb.LocalTransform[0]), glm::length(fb.LocalTransform[1]), glm::length(fb.LocalTransform[2]));
                }

                blendedPos += pos * w;
                blendedScale += scale * w;

                if (!hasReference) {
                    referenceRot = rot;
                    hasReference = true;
                } else if (glm::dot(referenceRot, rot) < 0.0f) {
                    rot = -rot;
                }

                blendedRot.w += rot.w * w;
                blendedRot.x += rot.x * w;
                blendedRot.y += rot.y * w;
                blendedRot.z += rot.z * w;
                totalWeight += w;
            }

            if (totalWeight > 0.0001f) {
                blendedRot = (glm::dot(blendedRot, blendedRot) > 0.0001f)
                    ? glm::normalize(blendedRot)
                    : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                nodeTransform = glm::translate(glm::mat4(1.0f), blendedPos) * glm::mat4_cast(blendedRot) * glm::scale(glm::mat4(1.0f), blendedScale);
            }

            if (hasAim && fb.AimFlags != 0) {
                nodeTransform = nodeTransform * aimRot;
            }

            const glm::mat4 globalTransform = (fb.ParentIndex == UINT16_MAX)
                ? nodeTransform
                : (m_FlatCache->FlatGlobalTransforms[fb.ParentIndex] * nodeTransform);
            m_FlatCache->FlatGlobalTransforms[i] = globalTransform;

            if (fb.BoneID >= 0) {
                m_FinalBoneMatrices[fb.BoneID] = globalInv * globalTransform * fb.OffsetMatrix;
            }
        }
        m_FlatCache->BoneMapDirty = true;
    }

    void Animator::CalculateBoneTransform(const SkeletonNode& node, const glm::mat4& parentTransform) {
        const std::string& nodeName = node.Name;
        glm::mat4 nodeTransform = node.Transformation;

        if (m_CurrentAnimation) {
            const BoneChannel* channel = m_CurrentAnimation->FindChannel(nodeName);
            if (channel) {
                nodeTransform = channel->Interpolate(m_CurrentTime);
            }
        }

        // Apply Aim Offset additive pitch to spine/head
        if (std::abs(m_AimPitch) > 0.001f || std::abs(m_AimYaw) > 0.001f) {
            if (nodeName == m_AimSpineBone || nodeName.find("Spine") != std::string::npos || nodeName.find("spine") != std::string::npos) {
                glm::mat4 aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
                aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                nodeTransform = nodeTransform * aimRot;
            } else if (nodeName == m_AimHeadBone || nodeName.find("Head") != std::string::npos || nodeName.find("head") != std::string::npos) {
                glm::mat4 aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
                aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                nodeTransform = nodeTransform * aimRot;
            }
        }

        glm::mat4 globalTransformation = parentTransform * nodeTransform;
        m_BoneGlobalTransforms[nodeName] = globalTransformation;

        const BoneInfo* boneInfo = m_Skeleton->GetBoneInfo(nodeName);
        if (boneInfo && boneInfo->ID >= 0 && boneInfo->ID < MAX_BONES_SUPPORTED) {
            m_FinalBoneMatrices[boneInfo->ID] = m_Skeleton->GlobalInverseTransform * globalTransformation * boneInfo->OffsetMatrix;
        }

        for (const auto& child : node.Children) {
            CalculateBoneTransform(child, globalTransformation);
        }
    }

    void Animator::CalculateBlendedBoneTransform(
        const SkeletonNode& node,
        const glm::mat4& parentTransform,
        const AnimationClip* animA, float timeA,
        const AnimationClip* animB, float timeB,
        float blendWeight
    ) {
        const std::string& nodeName = node.Name;
        glm::mat4 nodeTransform = node.Transformation;

        const BoneChannel* channelA = animA ? animA->FindChannel(nodeName) : nullptr;
        const BoneChannel* channelB = animB ? animB->FindChannel(nodeName) : nullptr;

        if (channelA && channelB) {
            glm::vec3 posA = channelA->InterpolatePosition(timeA);
            glm::vec3 posB = channelB->InterpolatePosition(timeB);
            glm::vec3 blendedPos = glm::mix(posA, posB, blendWeight);

            glm::quat rotA = channelA->InterpolateRotation(timeA);
            glm::quat rotB = channelB->InterpolateRotation(timeB);
            glm::quat blendedRot = glm::normalize(glm::slerp(rotA, rotB, blendWeight));

            glm::vec3 scA = channelA->InterpolateScale(timeA);
            glm::vec3 scB = channelB->InterpolateScale(timeB);
            glm::vec3 blendedScale = glm::mix(scA, scB, blendWeight);

            glm::mat4 tMat = glm::translate(glm::mat4(1.0f), blendedPos);
            glm::mat4 rMat = glm::mat4_cast(blendedRot);
            glm::mat4 sMat = glm::scale(glm::mat4(1.0f), blendedScale);
            nodeTransform = tMat * rMat * sMat;
        } else if (channelA) {
            nodeTransform = channelA->Interpolate(timeA);
        } else if (channelB) {
            nodeTransform = channelB->Interpolate(timeB);
        }

        // Apply Aim Offset additive pitch to spine/head
        if (std::abs(m_AimPitch) > 0.001f || std::abs(m_AimYaw) > 0.001f) {
            if (nodeName == m_AimSpineBone || nodeName.find("Spine") != std::string::npos || nodeName.find("spine") != std::string::npos) {
                glm::mat4 aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
                aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                nodeTransform = nodeTransform * aimRot;
            } else if (nodeName == m_AimHeadBone || nodeName.find("Head") != std::string::npos || nodeName.find("head") != std::string::npos) {
                glm::mat4 aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
                aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                nodeTransform = nodeTransform * aimRot;
            }
        }

        glm::mat4 globalTransformation = parentTransform * nodeTransform;
        m_BoneGlobalTransforms[nodeName] = globalTransformation;

        const BoneInfo* boneInfo = m_Skeleton->GetBoneInfo(nodeName);
        if (boneInfo && boneInfo->ID >= 0 && boneInfo->ID < MAX_BONES_SUPPORTED) {
            m_FinalBoneMatrices[boneInfo->ID] = m_Skeleton->GlobalInverseTransform * globalTransformation * boneInfo->OffsetMatrix;
        }

        for (const auto& child : node.Children) {
            CalculateBlendedBoneTransform(child, globalTransformation, animA, timeA, animB, timeB, blendWeight);
        }
    }

    void Animator::CalculateMultiBlendedBoneTransform(
        const SkeletonNode& node,
        const glm::mat4& parentTransform,
        const std::vector<const AnimationClip*>& clips,
        const std::vector<float>& times,
        const std::vector<float>& weights
    ) {
        const std::string& nodeName = node.Name;
        glm::mat4 nodeTransform = node.Transformation;

        glm::vec3 blendedPos(0.0f);
        glm::vec3 blendedScale(0.0f);
        glm::quat blendedRot(0.0f, 0.0f, 0.0f, 0.0f);
        float totalWeight = 0.0f;
        glm::quat referenceRot(1.0f, 0.0f, 0.0f, 0.0f);
        bool hasReference = false;

        for (size_t i = 0; i < clips.size(); ++i) {
            float w = weights[i];
            if (w <= 0.0001f) continue;

            glm::vec3 pos(0.0f);
            glm::quat rot(1.0f, 0.0f, 0.0f, 0.0f);
            glm::vec3 scale(1.0f);

            const AnimationClip* clip = clips[i];
            const BoneChannel* channel = clip ? clip->FindChannel(nodeName) : nullptr;
            if (channel) {
                pos = channel->InterpolatePosition(times[i]);
                rot = channel->InterpolateRotation(times[i]);
                scale = channel->InterpolateScale(times[i]);
            } else {
                pos = glm::vec3(node.Transformation[3]);
                rot = glm::quat_cast(node.Transformation);
                scale = glm::vec3(glm::length(node.Transformation[0]), glm::length(node.Transformation[1]), glm::length(node.Transformation[2]));
            }

            blendedPos += pos * w;
            blendedScale += scale * w;

            // Ensure quaternion hemisphere consistency with first sample
            if (!hasReference) {
                referenceRot = rot;
                hasReference = true;
            } else if (glm::dot(referenceRot, rot) < 0.0f) {
                rot = -rot;
            }

            blendedRot.w += rot.w * w;
            blendedRot.x += rot.x * w;
            blendedRot.y += rot.y * w;
            blendedRot.z += rot.z * w;

            totalWeight += w;
        }

        if (totalWeight > 0.0001f) {
            if (glm::dot(blendedRot, blendedRot) > 0.0001f) {
                blendedRot = glm::normalize(blendedRot);
            } else {
                blendedRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            }

            glm::mat4 tMat = glm::translate(glm::mat4(1.0f), blendedPos);
            glm::mat4 rMat = glm::mat4_cast(blendedRot);
            glm::mat4 sMat = glm::scale(glm::mat4(1.0f), blendedScale);
            nodeTransform = tMat * rMat * sMat;
        }

        // Apply Aim Offset additive pitch to spine/head
        if (std::abs(m_AimPitch) > 0.001f || std::abs(m_AimYaw) > 0.001f) {
            if (nodeName == m_AimSpineBone || nodeName.find("Spine") != std::string::npos || nodeName.find("spine") != std::string::npos) {
                glm::mat4 aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
                aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                nodeTransform = nodeTransform * aimRot;
            } else if (nodeName == m_AimHeadBone || nodeName.find("Head") != std::string::npos || nodeName.find("head") != std::string::npos) {
                glm::mat4 aimRot = glm::rotate(glm::mat4(1.0f), m_AimPitch * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f));
                aimRot = glm::rotate(aimRot, m_AimYaw * 0.5f, glm::vec3(0.0f, 1.0f, 0.0f));
                nodeTransform = nodeTransform * aimRot;
            }
        }

        glm::mat4 globalTransformation = parentTransform * nodeTransform;
        m_BoneGlobalTransforms[nodeName] = globalTransformation;

        const BoneInfo* boneInfo = m_Skeleton->GetBoneInfo(nodeName);
        if (boneInfo && boneInfo->ID >= 0 && boneInfo->ID < MAX_BONES_SUPPORTED) {
            m_FinalBoneMatrices[boneInfo->ID] = m_Skeleton->GlobalInverseTransform * globalTransformation * boneInfo->OffsetMatrix;
        }

        for (const auto& child : node.Children) {
            CalculateMultiBlendedBoneTransform(child, globalTransformation, clips, times, weights);
        }
    }

    namespace {
        const SkeletonNode* FindSkeletonNode(const SkeletonNode& node, const std::string& name) {
            if (node.Name == name) return &node;
            for (const auto& child : node.Children) {
                if (const SkeletonNode* found = FindSkeletonNode(child, name)) {
                    return found;
                }
            }
            return nullptr;
        }

        void ApplyTransformToDescendants(
            const SkeletonNode& node,
            const glm::mat4& deltaTransform,
            std::unordered_map<std::string, glm::mat4>& boneTransforms
        ) {
            for (const auto& child : node.Children) {
                auto it = boneTransforms.find(child.Name);
                if (it != boneTransforms.end()) {
                    it->second = deltaTransform * it->second;
                }
                ApplyTransformToDescendants(child, deltaTransform, boneTransforms);
            }
        }
    }

    void Animator::ApplyBoneOffset(const std::string& boneName, const glm::vec3& offsetModelSpace, bool propagateToDescendants) {
        if (!m_Skeleton) return;
        if (m_FlatCache->BoneMapDirty) SyncBoneGlobalTransformsMap();
        auto it = m_BoneGlobalTransforms.find(boneName);
        if (it == m_BoneGlobalTransforms.end()) return;

        glm::mat4 delta = glm::translate(glm::mat4(1.0f), offsetModelSpace);
        it->second = delta * it->second;

        if (propagateToDescendants) {
            if (const SkeletonNode* node = FindSkeletonNode(m_Skeleton->RootNode, boneName)) {
                ApplyTransformToDescendants(*node, delta, m_BoneGlobalTransforms);
            }
        }
    }

    void Animator::ApplyBoneRotation(const std::string& boneName, const glm::quat& rotDeltaModelSpace, bool propagateToDescendants) {
        if (!m_Skeleton) return;
        if (m_FlatCache->BoneMapDirty) SyncBoneGlobalTransformsMap();
        auto it = m_BoneGlobalTransforms.find(boneName);
        if (it == m_BoneGlobalTransforms.end()) return;

        glm::vec3 pivot = glm::vec3(it->second[3]);
        glm::mat4 rotMat = glm::mat4_cast(rotDeltaModelSpace);
        glm::mat4 toPivot = glm::translate(glm::mat4(1.0f), -pivot);
        glm::mat4 fromPivot = glm::translate(glm::mat4(1.0f), pivot);
        glm::mat4 delta = fromPivot * rotMat * toPivot;

        it->second = delta * it->second;

        if (propagateToDescendants) {
            if (const SkeletonNode* node = FindSkeletonNode(m_Skeleton->RootNode, boneName)) {
                ApplyTransformToDescendants(*node, delta, m_BoneGlobalTransforms);
            }
        }
    }

    bool Animator::ApplyTwoBoneIK(
        const std::string& rootBoneName,
        const std::string& midBoneName,
        const std::string& endBoneName,
        const glm::vec3& targetPosModelSpace,
        const glm::vec3& poleTargetModelSpace,
        float weight
    ) {
        if (!m_Skeleton || weight <= 0.0001f) return false;
        if (m_FlatCache->BoneMapDirty) SyncBoneGlobalTransformsMap();

        auto itRoot = m_BoneGlobalTransforms.find(rootBoneName);
        auto itMid = m_BoneGlobalTransforms.find(midBoneName);
        auto itEnd = m_BoneGlobalTransforms.find(endBoneName);

        if (itRoot == m_BoneGlobalTransforms.end() ||
            itMid == m_BoneGlobalTransforms.end() ||
            itEnd == m_BoneGlobalTransforms.end()) {
            return false;
        }

        glm::vec3 rootPos = glm::vec3(itRoot->second[3]);
        glm::vec3 midPos = glm::vec3(itMid->second[3]);
        glm::vec3 endPos = glm::vec3(itEnd->second[3]);

        TwoBoneIKParams params;
        params.RootPos = rootPos;
        params.MidPos = midPos;
        params.EndPos = endPos;
        params.TargetPos = targetPosModelSpace;
        params.PoleTarget = poleTargetModelSpace;
        params.Weight = weight;

        TwoBoneIKResult result = InverseKinematics::SolveTwoBoneIK(params);
        if (!result.Success) return false;

        // 1. Root joint rotation around rootPos
        glm::mat4 rotRoot = glm::mat4_cast(result.RootRotationDelta);
        glm::mat4 toRoot = glm::translate(glm::mat4(1.0f), -rootPos);
        glm::mat4 fromRoot = glm::translate(glm::mat4(1.0f), rootPos);
        glm::mat4 rootDelta = fromRoot * rotRoot * toRoot;

        itRoot->second = rootDelta * itRoot->second;

        // 2. Mid joint transformation:
        // Mid is translated & rotated by rootDelta
        itMid->second = rootDelta * itMid->second;
        // Then mid rotates around its new position
        glm::mat4 rotMid = glm::mat4_cast(result.MidRotationDelta);
        glm::mat4 toMid = glm::translate(glm::mat4(1.0f), -result.NewMidPos);
        glm::mat4 fromMid = glm::translate(glm::mat4(1.0f), result.NewMidPos);
        glm::mat4 midDelta = fromMid * rotMid * toMid;

        itMid->second = midDelta * itMid->second;

        // 3. End joint transformation
        glm::mat4 combinedEndDelta = midDelta * rootDelta;
        itEnd->second = combinedEndDelta * itEnd->second;

        // 4. Propagate to children of end bone
        if (const SkeletonNode* endNode = FindSkeletonNode(m_Skeleton->RootNode, endBoneName)) {
            ApplyTransformToDescendants(*endNode, combinedEndDelta, m_BoneGlobalTransforms);
        }

        return true;
    }

    void Animator::RecalculateFinalMatrices() {
        if (!m_Skeleton) return;
        if (m_FlatCache->BoneMapDirty) SyncBoneGlobalTransformsMap();
        for (const auto& [name, transform] : m_BoneGlobalTransforms) {
            auto idxIt = m_FlatCache->BoneNameToFlatIndex.find(name);
            if (idxIt != m_FlatCache->BoneNameToFlatIndex.end() && idxIt->second < m_FlatCache->FlatGlobalTransforms.size()) {
                m_FlatCache->FlatGlobalTransforms[idxIt->second] = transform;
            }
            const BoneInfo* boneInfo = m_Skeleton->GetBoneInfo(name);
            if (boneInfo && boneInfo->ID >= 0 && boneInfo->ID < MAX_BONES_SUPPORTED) {
                m_FinalBoneMatrices[boneInfo->ID] = m_Skeleton->GlobalInverseTransform * transform * boneInfo->OffsetMatrix;
            }
        }
    }

} // namespace Engivix
