#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Animation/InverseKinematics.h"
#include "Engivix/Animation/BlendSpace2D.h"
#include "Engivix/Core/VFS.h"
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
#include <unordered_set>
#include <nlohmann/json.hpp>

namespace Engivix {

    namespace {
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
            std::error_code ec;
            std::string resolved = VFS::Resolve(filepath);
            if (!resolved.empty() && std::filesystem::exists(resolved, ec)) {
                return importer.ReadFile(resolved, flags);
            }
            if (std::filesystem::exists(filepath, ec)) {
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

            for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
                const aiMesh* mesh = scene->mMeshes[m];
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

        void DeserializeSkeletonNode(const nlohmann::json& j, SkeletonNode& node) {
            node.Name = j.value("Name", "");
            if (j.contains("Transform") && j["Transform"].is_array() && j["Transform"].size() == 16) {
                for (int c = 0; c < 4; ++c) {
                    for (int r = 0; r < 4; ++r) {
                        node.Transformation[c][r] = j["Transform"][c * 4 + r].get<float>();
                    }
                }
            }
            node.Children.clear();
            if (j.contains("Children") && j["Children"].is_array()) {
                for (const auto& ch : j["Children"]) {
                    SkeletonNode childNode;
                    DeserializeSkeletonNode(ch, childNode);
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
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".exskel") {
            return LoadFromExskel(filepath);
        }
        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, filepath, aiProcess_LimitBoneWeights, memBuf);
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
            std::transform(low.begin(), low.end(), low.begin(), ::tolower);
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
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("AnimationClip::SaveToExanim: Failed saving '{}': {}", exanimPath, e.what());
            return false;
        }
    }

    Ref<AnimationClip> AnimationClip::LoadFromFile(const std::string& filepath, Ref<Skeleton> skeleton) {
        std::filesystem::path path(filepath);
        std::string ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        std::string animFilePath = filepath;
        std::string exanimFilePath = "";
        int animIndex = 0;

        if (ext == ".exanim") {
            exanimFilePath = filepath;
            std::error_code ec;
            nlohmann::json j;
            bool parsed = false;
            if (std::filesystem::exists(path, ec)) {
                std::ifstream f(path);
                if (f.is_open()) {
                    try { f >> j; parsed = true; } catch (...) {}
                }
            } else if (VFS::Exists(filepath)) {
                auto bytes = VFS::ReadFile(filepath);
                if (!bytes.empty()) {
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
                        return clip;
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
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, animFilePath, aiProcess_Triangulate | aiProcess_LimitBoneWeights, animMemBuf);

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
                        return clip;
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
        return clip;
    }

    std::vector<Ref<AnimationClip>> AnimationClip::LoadAllFromFile(const std::string& filepath, Ref<Skeleton> skeleton) {
        std::vector<Ref<AnimationClip>> clips;
        std::string ext = std::filesystem::path(filepath).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        if (ext == ".exanim") {
            if (auto single = LoadFromFile(filepath, skeleton)) clips.push_back(single);
            return clips;
        }

        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = LoadAiSceneFromDiskOrVFS(importer, filepath, aiProcess_Triangulate | aiProcess_LimitBoneWeights, memBuf);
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

    Animator::Animator(Ref<Skeleton> skeleton)
        : m_Skeleton(skeleton) {
        m_FinalBoneMatrices.resize(MAX_BONES_SUPPORTED, glm::mat4(1.0f));
        if (m_Skeleton) {
            CalculateBoneTransform(m_Skeleton->RootNode, glm::mat4(1.0f));
        }
    }

    void Animator::SetSkeleton(Ref<Skeleton> skeleton) {
        m_Skeleton = skeleton;
        if (m_FinalBoneMatrices.empty()) {
            m_FinalBoneMatrices.resize(MAX_BONES_SUPPORTED, glm::mat4(1.0f));
        }
        if (m_Skeleton) {
            CalculateBoneTransform(m_Skeleton->RootNode, glm::mat4(1.0f));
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
            CalculateBoneTransform(m_Skeleton->RootNode, glm::mat4(1.0f));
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
                CalculateBlendedBoneTransform(
                    m_Skeleton->RootNode,
                    glm::mat4(1.0f),
                    m_CurrentAnimation.get(), m_CurrentTime,
                    m_TargetAnimation.get(), m_TargetTime,
                    blendWeight
                );
            } else if (m_IsBlendSpaceActive && m_TargetAnimation) {
                CalculateBlendedBoneTransform(
                    m_Skeleton->RootNode,
                    glm::mat4(1.0f),
                    m_CurrentAnimation.get(), m_CurrentTime,
                    m_TargetAnimation.get(), m_TargetTime,
                    m_BlendSpaceFactor
                );
            } else {
                CalculateBoneTransform(m_Skeleton->RootNode, glm::mat4(1.0f));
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

        if (m_BoneGlobalTransforms.empty()) {
            const_cast<Animator*>(this)->CalculateBoneTransform(m_Skeleton->RootNode, glm::mat4(1.0f));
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

        m_TargetAnimation = targetAnim;
        m_TargetTime = 0.0f;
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
        if (!spineBone.empty()) m_AimSpineBone = spineBone;
    }

    void Animator::SetAimPitch(float pitchDegrees) {
        m_AimPitch = glm::radians(pitchDegrees);
    }

    bool Animator::GetSocketTransform(const std::string& socketBoneName, glm::mat4& outTransform) const {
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
        if (!m_IsPlaying) return;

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
                    CalculateMultiBlendedBoneTransform(
                        m_Skeleton->RootNode,
                        glm::mat4(1.0f),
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
                CalculateBlendedBoneTransform(
                    m_Skeleton->RootNode,
                    glm::mat4(1.0f),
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
                CalculateBlendedBoneTransform(
                    m_Skeleton->RootNode,
                    glm::mat4(1.0f),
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
                CalculateBoneTransform(m_Skeleton->RootNode, glm::mat4(1.0f));
            }
        }
    }

    void Animator::CalculateBoneTransform(const SkeletonNode& node, const glm::mat4& parentTransform) {
        std::string nodeName = node.Name;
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
        std::string nodeName = node.Name;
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
        std::string nodeName = node.Name;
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
        for (const auto& [name, transform] : m_BoneGlobalTransforms) {
            const BoneInfo* boneInfo = m_Skeleton->GetBoneInfo(name);
            if (boneInfo && boneInfo->ID >= 0 && boneInfo->ID < MAX_BONES_SUPPORTED) {
                m_FinalBoneMatrices[boneInfo->ID] = m_Skeleton->GlobalInverseTransform * transform * boneInfo->OffsetMatrix;
            }
        }
    }

} // namespace Engivix
