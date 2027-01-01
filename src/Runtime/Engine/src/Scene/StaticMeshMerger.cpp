#include "Engivix/Scene/StaticMeshMerger.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <fstream>
#include <filesystem>
#include <glm/gtc/matrix_transform.hpp>

namespace Engivix {

    // Helper: recursively compute world-space transform of an entity
    static glm::mat4 GetEntityWorldTransform(Entity entity, int depth = 0) {
        if (!entity.IsValid() || !entity.HasComponent<TransformComponent>() || depth > 128) {
            return glm::mat4(1.0f);
        }
        glm::mat4 transform = entity.GetComponent<TransformComponent>().GetTransform();
        if (entity.HasComponent<RelationshipComponent>()) {
            auto parentHandle = entity.GetComponent<RelationshipComponent>().Parent;
            if (parentHandle != entt::null) {
                Entity parentEntity(parentHandle, entity.GetScene());
                if (parentEntity.IsValid()) {
                    transform = GetEntityWorldTransform(parentEntity, depth + 1) * transform;
                }
            }
        }
        return transform;
    }

    // Helper: load mesh data using Assimp into vertices and indices vectors
    static bool LoadMeshData(const std::string& filepath, std::vector<Vertex>& outVertices, std::vector<uint32_t>& outIndices, std::vector<Submesh>& outSubmeshes) {
        Assimp::Importer importer;
        const aiScene* scene = importer.ReadFile(filepath, aiProcess_Triangulate | aiProcess_GenSmoothNormals | aiProcess_CalcTangentSpace | aiProcess_FlipUVs | aiProcess_JoinIdenticalVertices);
        if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
            ENG_CORE_ERROR("StaticMeshMerger: Failed to load mesh from path: {0}, error: {1}", filepath, importer.GetErrorString());
            return false;
        }

        ENG_CORE_INFO("StaticMeshMerger: Assimp successfully loaded scene from path: {0}. Meshes count: {1}", filepath, scene->mNumMeshes);

        outSubmeshes.clear();
        for (unsigned int m = 0; m < scene->mNumMeshes; m++) {
            aiMesh* mesh = scene->mMeshes[m];
            if (!mesh) continue;
            if (outVertices.size() + mesh->mNumVertices > std::numeric_limits<uint32_t>::max()) {
                ENG_CORE_ERROR("StaticMeshMerger: Merged vertex count exceeds uint32_t limit!");
                return false;
            }
            ENG_CORE_INFO("StaticMeshMerger: Submesh {0} has {1} vertices, {2} faces", m, mesh->mNumVertices, mesh->mNumFaces);
            const uint32_t vertexOffset = static_cast<uint32_t>(outVertices.size());
            const uint32_t indexOffset = static_cast<uint32_t>(outIndices.size());
            outVertices.reserve(outVertices.size() + mesh->mNumVertices);
            outIndices.reserve(outIndices.size() + static_cast<size_t>(mesh->mNumFaces) * 3uz);

            for (unsigned int i = 0; i < mesh->mNumVertices; i++) {
                Vertex vertex;
                vertex.Position = { mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z };

                if (mesh->HasNormals()) {
                    vertex.Normal = { mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z };
                } else {
                    vertex.Normal = { 0.0f, 0.0f, 0.0f };
                }

                if (mesh->mTextureCoords[0]) {
                    vertex.TexCoord = { mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y };
                } else {
                    vertex.TexCoord = { 0.0f, 0.0f };
                }

                if (mesh->HasTangentsAndBitangents()) {
                    vertex.Tangent   = { mesh->mTangents[i].x,   mesh->mTangents[i].y,   mesh->mTangents[i].z };
                    vertex.Bitangent = { mesh->mBitangents[i].x, mesh->mBitangents[i].y, mesh->mBitangents[i].z };
                } else {
                    vertex.Tangent   = { 0.0f, 0.0f, 0.0f };
                    vertex.Bitangent = { 0.0f, 0.0f, 0.0f };
                }

                for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                    vertex.BoneIDs[slot] = -1;
                    vertex.BoneWeights[slot] = 0.0f;
                }

                outVertices.push_back(vertex);
            }

            for (unsigned int i = 0; i < mesh->mNumFaces; i++) {
                aiFace face = mesh->mFaces[i];
                for (unsigned int j = 0; j < face.mNumIndices; j++)
                    outIndices.push_back(vertexOffset + face.mIndices[j]);
            }

            Submesh sub;
            sub.BaseVertex = 0;
            sub.BaseIndex = indexOffset;
            sub.IndexCount = static_cast<uint32_t>(outIndices.size()) - indexOffset;
            sub.MaterialIndex = mesh->mMaterialIndex;
            sub.Name = mesh->mName.C_Str();
            outSubmeshes.push_back(sub);
        }
        return true;
    }

    // Helper: export vertices and indices to OBJ file
    static bool ExportToOBJ(const std::string& filepath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<Submesh>& submeshes = {}) {
        std::ofstream out(filepath);
        if (!out.is_open()) {
            ENG_CORE_ERROR("StaticMeshMerger: Failed to open output file for export: {0}", filepath);
            return false;
        }

        out << "# Engivix Merged Static Mesh\n";
        out << "# Vertices: " << vertices.size() << "\n";
        out << "# Indices: " << indices.size() << "\n";
        out << "# Submeshes: " << submeshes.size() << "\n\n";

        // Positions
        for (const auto& v : vertices) {
            out << "v " << v.Position.x << " " << v.Position.y << " " << v.Position.z << "\n";
        }
        out << "\n";

        // Texture coordinates (flip Y because OpenGL / OBJ typically flip)
        for (const auto& v : vertices) {
            out << "vt " << v.TexCoord.x << " " << 1.0f - v.TexCoord.y << "\n";
        }
        out << "\n";

        // Normals
        for (const auto& v : vertices) {
            out << "vn " << v.Normal.x << " " << v.Normal.y << " " << v.Normal.z << "\n";
        }
        out << "\n";

        if (!submeshes.empty()) {
            for (size_t s = 0; s < submeshes.size(); ++s) {
                const auto& sub = submeshes[s];
                std::string subName = sub.Name.empty() ? ("Submesh_" + std::to_string(s)) : sub.Name;
                out << "g " << subName << "\n";
                out << "usemtl Material_" << sub.MaterialIndex << "\n";

                size_t start = sub.BaseIndex;
                size_t end = start + sub.IndexCount;
                for (size_t i = start; i + 2 < end && i + 2 < indices.size(); i += 3) {
                    uint32_t idx1 = indices[i] + 1;
                    uint32_t idx2 = indices[i + 1] + 1;
                    uint32_t idx3 = indices[i + 2] + 1;
                    out << "f " << idx1 << "/" << idx1 << "/" << idx1 << " "
                        << idx2 << "/" << idx2 << "/" << idx2 << " "
                        << idx3 << "/" << idx3 << "/" << idx3 << "\n";
                }
                out << "\n";
            }
        } else {
            // Faces (1-indexed in OBJ format)
            for (size_t i = 0; i + 2 < indices.size(); i += 3) {
                uint32_t idx1 = indices[i] + 1;
                uint32_t idx2 = indices[i + 1] + 1;
                uint32_t idx3 = indices[i + 2] + 1;
                out << "f " << idx1 << "/" << idx1 << "/" << idx1 << " "
                    << idx2 << "/" << idx2 << "/" << idx2 << " "
                    << idx3 << "/" << idx3 << "/" << idx3 << "\n";
            }
        }

        return true;
    }

    Entity StaticMeshMerger::MergeStaticMeshes(std::shared_ptr<Scene> scene, const std::vector<Entity>& entities, const std::string& outputFilename) {
        ENG_CORE_INFO("StaticMeshMerger: Starting merge of {0} entities...", entities.size());
        if (!scene || entities.size() < 2) {
            ENG_CORE_WARN("StaticMeshMerger: Invalid scene or less than 2 entities selected.");
            return {};
        }

        std::vector<Vertex> mergedVertices;
        std::vector<uint32_t> mergedIndices;
        std::vector<Submesh> mergedSubmeshes;
        std::vector<AssetHandle> mergedMaterials;
        std::unordered_map<AssetHandle, uint32_t> materialToSlotMap;

        auto getOrAddMaterialSlot = [&](AssetHandle mat) -> uint32_t {
            auto it = materialToSlotMap.find(mat);
            if (it != materialToSlotMap.end()) {
                return it->second;
            }
            uint32_t slot = static_cast<uint32_t>(mergedMaterials.size());
            mergedMaterials.push_back(mat);
            materialToSlotMap[mat] = slot;
            return slot;
        };

        // Establish the first entity as the root transform origin
        Entity rootEntity = entities.front();
        if (!rootEntity.HasComponent<TransformComponent>()) {
            ENG_CORE_ERROR("StaticMeshMerger: First selected entity must have a TransformComponent.");
            return {};
        }

        glm::mat4 rootWorldTransform = GetEntityWorldTransform(rootEntity);
        glm::mat4 invRootWorldTransform = glm::inverse(rootWorldTransform);

        for (Entity entity : entities) {
            if (!entity.HasComponent<TransformComponent>() || !entity.HasComponent<MeshRendererComponent>()) {
                ENG_CORE_WARN("StaticMeshMerger: Skipping entity without TransformComponent or MeshRendererComponent.");
                continue;
            }

            auto& mrc = entity.GetComponent<MeshRendererComponent>();
            if (mrc.MeshData == 0 && !mrc.MeshCached) continue;

            std::vector<Vertex> tempVertices;
            std::vector<uint32_t> tempIndices;
            std::vector<Submesh> entitySubmeshes;

            if (mrc.MeshCached && !mrc.MeshCached->GetVertices().empty()) {
                tempVertices = mrc.MeshCached->GetVertices();
                tempIndices = mrc.MeshCached->GetIndices();
                entitySubmeshes = mrc.MeshCached->GetSubmeshes();
            } else if (mrc.MeshData != 0) {
                std::string meshPath = AssetManager::GetPath(mrc.MeshData);
                if (!meshPath.empty()) {
                    std::string physicalMeshPath = VFS::Resolve(meshPath);
                    LoadMeshData(physicalMeshPath, tempVertices, tempIndices, entitySubmeshes);
                }
            } else if (mrc.MeshCached && !mrc.MeshCached->GetPath().empty()) {
                std::string physicalMeshPath = VFS::Resolve(mrc.MeshCached->GetPath());
                LoadMeshData(physicalMeshPath, tempVertices, tempIndices, entitySubmeshes);
            }

            if (tempVertices.empty()) continue;

            ENG_CORE_INFO("StaticMeshMerger: Loaded {0} vertices, {1} indices for entity '{2}'",
                tempVertices.size(), tempIndices.size(), entity.GetComponent<TagComponent>().Tag);

            // Calculate relative transform of this entity to the root entity
            glm::mat4 entityWorldTransform = GetEntityWorldTransform(entity);
            glm::mat4 relativeTransform = invRootWorldTransform * entityWorldTransform;
            glm::mat3 normalMatrix = glm::transpose(glm::inverse(glm::mat3(relativeTransform)));

            // Transform all vertices relative to root
            uint32_t vertexOffset = (uint32_t)mergedVertices.size();
            for (auto& v : tempVertices) {
                v.Position = glm::vec3(relativeTransform * glm::vec4(v.Position, 1.0f));
                v.Normal = glm::normalize(normalMatrix * v.Normal);
                v.Tangent = glm::normalize(normalMatrix * v.Tangent);
                v.Bitangent = glm::normalize(normalMatrix * v.Bitangent);
            }

            uint32_t indexOffset = (uint32_t)mergedIndices.size();
            std::string entityTag = entity.GetComponent<TagComponent>().Tag;

            // Handle submeshes and material slots for this entity
            if (entitySubmeshes.empty()) {
                // Single material entity -> one submesh
                AssetHandle entityMat = mrc.GetMaterial(0);
                uint32_t slot = getOrAddMaterialSlot(entityMat);

                Submesh sub;
                sub.BaseVertex = 0;
                sub.BaseIndex = indexOffset;
                sub.IndexCount = (uint32_t)tempIndices.size();
                sub.MaterialIndex = slot;
                sub.Name = entityTag;
                mergedSubmeshes.push_back(sub);
            } else {
                // Entity already has multiple submeshes
                for (size_t s = 0; s < entitySubmeshes.size(); ++s) {
                    const auto& srcSub = entitySubmeshes[s];
                    AssetHandle subMat = mrc.GetMaterial(srcSub.MaterialIndex);
                    uint32_t slot = getOrAddMaterialSlot(subMat);

                    Submesh sub;
                    sub.BaseVertex = 0;
                    sub.BaseIndex = indexOffset + srcSub.BaseIndex;
                    sub.IndexCount = srcSub.IndexCount;
                    sub.MaterialIndex = slot;
                    std::string subName = (srcSub.Name.empty() || srcSub.Name == "defaultobject")
                        ? (!entityTag.empty() ? (entitySubmeshes.size() > 1 ? (entityTag + "_" + std::to_string(s)) : entityTag) : ("Submesh_" + std::to_string(s)))
                        : srcSub.Name;
                    sub.Name = subName;
                    mergedSubmeshes.push_back(sub);
                }
            }

            // Append transformed geometry
            mergedVertices.insert(mergedVertices.end(), tempVertices.begin(), tempVertices.end());
            for (uint32_t idx : tempIndices) {
                mergedIndices.push_back(vertexOffset + idx);
            }
        }

        if (mergedVertices.empty()) {
            ENG_CORE_ERROR("StaticMeshMerger: Merged mesh contains 0 vertices. Aborting.");
            return {};
        }

        // Export to physical output path resolved via VFS
        std::string physicalOutputPath = VFS::Resolve(outputFilename);
        ENG_CORE_INFO("StaticMeshMerger: Exporting {0} vertices, {1} indices, {2} submeshes to {3}",
            mergedVertices.size(), mergedIndices.size(), mergedSubmeshes.size(), physicalOutputPath);
        std::filesystem::create_directories(std::filesystem::path(physicalOutputPath).parent_path());

        if (!ExportToOBJ(physicalOutputPath, mergedVertices, mergedIndices, mergedSubmeshes)) {
            ENG_CORE_ERROR("StaticMeshMerger: Failed to export merged mesh to OBJ path: {0}", physicalOutputPath);
            return {};
        }

        ENG_CORE_INFO("StaticMeshMerger: Registering merged mesh asset in AssetManager");
        // Register the new merged asset path so future loads resolve to the correct file.
        AssetHandle mergedMeshHandle = AssetManager::ImportAsset(outputFilename);

        // Construct the GPU mesh directly from the already-merged vertex/index data
        // and inject it into the AssetManager cache immediately. This bypasses the
        // async disk-read + Assimp parse path, eliminating placeholder flickering on
        // the first frame the merged actor is rendered.
        auto newMesh = CreateRef<Mesh>(physicalOutputPath, mergedVertices, mergedIndices, mergedSubmeshes);
        AssetManager::AddAssetToCache(mergedMeshHandle, newMesh);


        ENG_CORE_INFO("StaticMeshMerger: Creating merged scene actor");
        // Create the new merged entity in the scene
        std::string rootName = rootEntity.GetComponent<TagComponent>().Tag;
        Entity mergedEntity = scene->CreateEntity(rootName + "_Merged");

        // Assign the root's local transform parameters (since all relative positions are merged relative to it)
        auto& rootLocalTransform = rootEntity.GetComponent<TransformComponent>();
        auto& mergedTransform = mergedEntity.GetComponent<TransformComponent>();
        mergedTransform.Translation = rootLocalTransform.Translation;
        mergedTransform.Rotation = rootLocalTransform.Rotation;
        mergedTransform.Scale = rootLocalTransform.Scale;

        // Assign parent relationship if root had one
        if (rootEntity.HasComponent<RelationshipComponent>()) {
            auto parent = rootEntity.GetComponent<RelationshipComponent>().Parent;
            if (parent != entt::null) {
                mergedEntity.SetParent(Entity{ parent, scene.get() });
            }
        }

        // Add MeshRendererComponent with merged asset and multi-material slots
        auto& mergedMrc = mergedEntity.AddComponent<MeshRendererComponent>();
        mergedMrc.MeshData = mergedMeshHandle;
        mergedMrc.Materials = mergedMaterials;
        mergedMrc.Material = mergedMaterials.empty() ? AssetHandle(0) : mergedMaterials[0];
        mergedMrc.MeshCached = newMesh;
        mergedMrc.CachedMeshHandle = mergedMeshHandle;
        mergedMrc.MeshCachedLoaded = true;

        ENG_CORE_INFO("StaticMeshMerger: Merging completed successfully with {0} material slots!", mergedMaterials.size());

        ENG_CORE_INFO("StaticMeshMerger: Merging completed successfully!");
        return mergedEntity;
    }

}
