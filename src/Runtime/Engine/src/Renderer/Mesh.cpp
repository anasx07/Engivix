#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/VFS.h"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>
#include <nlohmann/json.hpp>
#include <stb_image_write.h>
#include <glm/gtc/matrix_transform.hpp>
#include <fstream>
#include <filesystem>
#include <float.h>
#include <functional>
#include <unordered_map>
#include <algorithm>
#include <cctype>
#include <cstring>
#include <type_traits>

namespace Engivix {

    static constexpr uint32_t kExMeshMagic = 0x484D5845u; // "EXMH"
    static constexpr uint32_t kExMeshVersion = 1u;
    static_assert(std::is_trivially_copyable_v<Vertex>, "Vertex must remain trivially copyable for .exmesh binary serialization.");

    static bool LoadMeshSourceFile(
        const std::string& filepath,
        std::vector<Vertex>& outVertices,
        std::vector<uint32_t>& outIndices,
        std::vector<Submesh>* outSubmeshes
    );

    static std::string ToLowerExt(const std::string& s) {
        std::string out = s;
        std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    }

    static glm::mat4 AxisConversionToMatrix(EAxisConversion mode) {
        switch (mode) {
            case EAxisConversion::ZUpToYUp:
                return glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            case EAxisConversion::Plus90X:
                return glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f));
            case EAxisConversion::FlipY180:
                return glm::rotate(glm::mat4(1.0f), glm::radians(180.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            case EAxisConversion::Auto:
            default:
                return glm::mat4(1.0f);
        }
    }

    static EAxisConversion ParseAxisConversionMeta(const nlohmann::json& metaJson) {
        if (!metaJson.contains("AxisConversion")) return EAxisConversion::Auto;
        const auto& v = metaJson["AxisConversion"];
        if (v.is_number_integer()) {
            int idx = std::clamp(v.get<int>(), 0, 3);
            return static_cast<EAxisConversion>(idx);
        }
        if (v.is_string()) {
            std::string s = ToLowerExt(v.get<std::string>());
            if (s == "zuptoyup" || s == "z_up_to_y_up" || s == "blender") return EAxisConversion::ZUpToYUp;
            if (s == "plus90x" || s == "+90x") return EAxisConversion::Plus90X;
            if (s == "flipy180" || s == "180y") return EAxisConversion::FlipY180;
        }
        return EAxisConversion::Auto;
    }

    static BoundingSphere ComputeVerticesBounds(const std::vector<Vertex>& vertices, uint32_t startVertex = 0, uint32_t vertexCount = 0) {
        BoundingSphere bounds;
        if (vertices.empty() || startVertex >= vertices.size()) {
            bounds.Center = glm::vec3(0.0f);
            bounds.Min = glm::vec3(0.0f);
            bounds.Max = glm::vec3(0.0f);
            bounds.Radius = 0.0f;
            return bounds;
        }
        size_t end = (vertexCount == 0) ? vertices.size() : std::min(vertices.size(), static_cast<size_t>(startVertex) + vertexCount);
        glm::vec3 minPt(FLT_MAX), maxPt(-FLT_MAX);
        for (size_t i = startVertex; i < end; ++i) {
            minPt = glm::min(minPt, vertices[i].Position);
            maxPt = glm::max(maxPt, vertices[i].Position);
        }
        bounds.Min = minPt;
        bounds.Max = maxPt;
        bounds.Center = (minPt + maxPt) * 0.5f;
        bounds.Radius = glm::length(maxPt - bounds.Center);
        return bounds;
    }

    static void AppendAiMeshGeometry(
        const aiMesh* mesh,
        const glm::mat4& nodeWorld,
        bool applyTransform,
        bool flipNormals,
        std::vector<Vertex>& outVertices,
        std::vector<uint32_t>& outIndices,
        std::vector<Submesh>* outSubmeshes,
        std::unordered_map<std::string, int>& boneNameToIDMap,
        int& boneCounter,
        uint32_t materialSlotOverride = UINT32_MAX
    ) {
        if (!mesh) return;
        const uint32_t vertexOffset = static_cast<uint32_t>(outVertices.size());
        const uint32_t indexOffset = static_cast<uint32_t>(outIndices.size());

        // Leave skinned meshes in bind/mesh space unless bone matrices are rebased with it
        const bool applyNodeTransform = applyTransform && (mesh->mNumBones == 0);
        const glm::mat4 worldMat = applyNodeTransform ? nodeWorld : glm::mat4(1.0f);
        const glm::mat3 worldMat3(worldMat);
        const float det3 = glm::determinant(worldMat3);
        const bool hasReflection = (det3 < 0.0f);
        const glm::mat3 normalMat = (std::abs(det3) > 1e-8f) ? glm::transpose(glm::inverse(worldMat3)) : glm::mat3(1.0f);

        for (unsigned int i = 0; i < mesh->mNumVertices; i++) {
            Vertex vertex;
            glm::vec3 localPos(mesh->mVertices[i].x, mesh->mVertices[i].y, mesh->mVertices[i].z);
            vertex.Position = applyNodeTransform ? glm::vec3(worldMat * glm::vec4(localPos, 1.0f)) : localPos;

            if (mesh->HasNormals()) {
                glm::vec3 n(mesh->mNormals[i].x, mesh->mNormals[i].y, mesh->mNormals[i].z);
                if (applyNodeTransform && glm::dot(n, n) > 1e-10f) {
                    n = normalMat * n;
                    float len = glm::length(n);
                    if (len > 1e-6f) n /= len;
                }
                if (flipNormals) n = -n;
                vertex.Normal = n;
            } else {
                vertex.Normal = { 0.0f, 0.0f, 0.0f };
            }

            if (mesh->mTextureCoords[0]) {
                vertex.TexCoord = { mesh->mTextureCoords[0][i].x, mesh->mTextureCoords[0][i].y };
            } else {
                vertex.TexCoord = { 0.0f, 0.0f };
            }

            if (mesh->HasTangentsAndBitangents()) {
                glm::vec3 t(mesh->mTangents[i].x, mesh->mTangents[i].y, mesh->mTangents[i].z);
                glm::vec3 b(mesh->mBitangents[i].x, mesh->mBitangents[i].y, mesh->mBitangents[i].z);
                if (applyNodeTransform) {
                    t = worldMat3 * t;
                    b = worldMat3 * b;
                    if (glm::length(t) > 1e-6f) t = glm::normalize(t);
                    if (glm::length(b) > 1e-6f) b = glm::normalize(b);
                }
                vertex.Tangent = t;
                vertex.Bitangent = b;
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

        for (unsigned int b = 0; b < mesh->mNumBones; b++) {
            aiBone* bone = mesh->mBones[b];
            std::string boneName = bone->mName.C_Str();
            int boneID = -1;
            if (boneNameToIDMap.find(boneName) == boneNameToIDMap.end()) {
                boneID = boneCounter++;
                boneNameToIDMap[boneName] = boneID;
            } else {
                boneID = boneNameToIDMap[boneName];
            }

            for (unsigned int w = 0; w < bone->mNumWeights; w++) {
                unsigned int localVertexId = bone->mWeights[w].mVertexId;
                float weight = bone->mWeights[w].mWeight;
                unsigned int globalVertexId = vertexOffset + localVertexId;
                if (globalVertexId < outVertices.size()) {
                    for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                        if (outVertices[globalVertexId].BoneIDs[slot] < 0) {
                            outVertices[globalVertexId].BoneIDs[slot] = boneID;
                            outVertices[globalVertexId].BoneWeights[slot] = weight;
                            break;
                        }
                    }
                }
            }
        }

        float totalWindingDot = 0.0f;
        int windingSamples = 0;
        if (mesh->HasNormals()) {
            for (unsigned int i = 0; i < mesh->mNumFaces && windingSamples < 100; i++) {
                aiFace& face = mesh->mFaces[i];
                if (face.mNumIndices == 3) {
                    unsigned int i0 = face.mIndices[0];
                    unsigned int i1 = face.mIndices[1];
                    unsigned int i2 = face.mIndices[2];
                    glm::vec3 p0 = { mesh->mVertices[i0].x, mesh->mVertices[i0].y, mesh->mVertices[i0].z };
                    glm::vec3 p1 = { mesh->mVertices[i1].x, mesh->mVertices[i1].y, mesh->mVertices[i1].z };
                    glm::vec3 p2 = { mesh->mVertices[i2].x, mesh->mVertices[i2].y, mesh->mVertices[i2].z };
                    glm::vec3 fn = glm::cross(p1 - p0, p2 - p0);
                    glm::vec3 n0 = { mesh->mNormals[i0].x, mesh->mNormals[i0].y, mesh->mNormals[i0].z };
                    totalWindingDot += glm::dot(fn, n0);
                    windingSamples++;
                }
            }
        }
        bool invertWinding = (windingSamples > 0 && totalWindingDot < 0.0f);
        if (hasReflection) invertWinding = !invertWinding;

        for (unsigned int i = 0; i < mesh->mNumFaces; i++) {
            aiFace face = mesh->mFaces[i];
            if (face.mNumIndices == 3 && invertWinding) {
                outIndices.push_back(vertexOffset + face.mIndices[0]);
                outIndices.push_back(vertexOffset + face.mIndices[2]);
                outIndices.push_back(vertexOffset + face.mIndices[1]);
            } else {
                for (unsigned int j = 0; j < face.mNumIndices; j++) {
                    outIndices.push_back(vertexOffset + face.mIndices[j]);
                }
            }
        }

        if (outSubmeshes) {
            Submesh sub;
            sub.BaseVertex = 0;
            sub.BaseIndex = indexOffset;
            sub.IndexCount = static_cast<uint32_t>(outIndices.size()) - indexOffset;
            sub.MaterialIndex = (materialSlotOverride != UINT32_MAX) ? materialSlotOverride : mesh->mMaterialIndex;
            sub.Name = mesh->mName.C_Str();
            sub.Bounds = ComputeVerticesBounds(outVertices, vertexOffset, mesh->mNumVertices);
            outSubmeshes->push_back(std::move(sub));
        }
    }

    static glm::mat4 AiMatrixToGlm(const aiMatrix4x4& from) {
        glm::mat4 to;
        to[0][0] = from.a1; to[1][0] = from.a2; to[2][0] = from.a3; to[3][0] = from.a4;
        to[0][1] = from.b1; to[1][1] = from.b2; to[2][1] = from.b3; to[3][1] = from.b4;
        to[0][2] = from.c1; to[1][2] = from.c2; to[2][2] = from.c3; to[3][2] = from.c4;
        to[0][3] = from.d1; to[1][3] = from.d2; to[2][3] = from.d3; to[3][3] = from.d4;
        return to;
    }

    static std::string ResolveMeshFilePath(const std::string& filepath) {
        std::string resolvedPath = VFS::Resolve(filepath);
        std::error_code ec;
        if (resolvedPath.empty() || !std::filesystem::exists(resolvedPath, ec)) {
            if (std::filesystem::exists(filepath, ec)) {
                return filepath;
            }
            std::filesystem::path current = std::filesystem::current_path();
            for (int i = 0; i < 5; ++i) {
                std::filesystem::path candidates[] = {
                    current / filepath,
                    (!resolvedPath.empty() ? (current / resolvedPath) : std::filesystem::path{}),
                    current / "src" / "Engine" / filepath
                };
                for (const auto& cand : candidates) {
                    if (!cand.empty() && std::filesystem::exists(cand, ec)) {
                        return cand.lexically_normal().string();
                    }
                }
                if (!current.has_parent_path() || current == current.parent_path()) break;
                current = current.parent_path();
            }
            if (resolvedPath.empty()) resolvedPath = filepath;
        }
        return resolvedPath;
    }

    static const aiScene* ReadAiSceneForMesh(
        Assimp::Importer& importer,
        const std::string& filepath,
        const std::string& resolvedPath,
        unsigned int flags,
        std::vector<uint8_t>& memBuf
    ) {
        std::error_code ec;
        if (!resolvedPath.empty() && std::filesystem::exists(resolvedPath, ec)) {
            return importer.ReadFile(resolvedPath, flags);
        }
        memBuf = VFS::ReadFile(filepath);
        if (memBuf.empty() && !resolvedPath.empty()) {
            memBuf = VFS::ReadFile(resolvedPath);
        }
        if (!memBuf.empty()) {
            std::string ext = std::filesystem::path(filepath).extension().string();
            if (!ext.empty() && ext.front() == '.') ext.erase(0, 1);
            return importer.ReadFileFromMemory(memBuf.data(), memBuf.size(), flags, ext.empty() ? nullptr : ext.c_str());
        }
        return nullptr;
    }

    bool Mesh::ExtractMaterialsFromFile(
        const std::string& filepath,
        std::vector<ExtractedMaterialInfo>& outMaterials,
        const std::string& embeddedTextureOutDir
    ) {
        outMaterials.clear();
        std::string resolvedPath = ResolveMeshFilePath(filepath);
        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = ReadAiSceneForMesh(importer, filepath, resolvedPath, 0, memBuf);
        if (!scene || !scene->mMaterials || scene->mNumMaterials == 0) {
            return false;
        }

        std::string meshStem = std::filesystem::path(resolvedPath.empty() ? filepath : resolvedPath).stem().string();
        std::filesystem::path texOutDir = embeddedTextureOutDir.empty()
            ? std::filesystem::path(resolvedPath.empty() ? filepath : resolvedPath).parent_path()
            : std::filesystem::path(embeddedTextureOutDir);

        auto resolveAiTexture = [&](aiMaterial* mat, std::initializer_list<aiTextureType> types) -> std::string {
            for (aiTextureType type : types) {
                if (mat->GetTextureCount(type) == 0) continue;
                aiString aiPath;
                if (mat->GetTexture(type, 0, &aiPath) != AI_SUCCESS) continue;
                std::string raw = aiPath.C_Str();
                if (raw.empty()) continue;

                // Extract Assimp embedded textures ("*0", etc.) or glTF embedded buffer textures
                const aiTexture* embedded = scene->GetEmbeddedTexture(raw.c_str());
                if (embedded) {
                    std::string idxStr = (raw[0] == '*') ? raw.substr(1) : std::filesystem::path(raw).stem().string();
                    std::string ext = ".png";
                    if (embedded->mHeight == 0 && embedded->achFormatHint[0] != '\0') {
                        std::string hint(embedded->achFormatHint);
                        if (hint == "jpg" || hint == "jpeg") ext = ".jpg";
                        else if (hint == "bmp") ext = ".bmp";
                        else if (hint == "tga") ext = ".tga";
                    }
                    std::error_code ec;
                    std::filesystem::create_directories(texOutDir, ec);
                    std::filesystem::path outTexPath = texOutDir / (meshStem + "_tex_" + idxStr + ext);
                    if (!std::filesystem::exists(outTexPath, ec)) {
                        if (embedded->mHeight == 0) {
                            std::ofstream fout(outTexPath, std::ios::binary);
                            if (fout.is_open()) {
                                fout.write(reinterpret_cast<const char*>(embedded->pcData), embedded->mWidth);
                            }
                        } else {
                            // aiTexel is BGRA8
                            std::vector<unsigned char> rgba(static_cast<size_t>(embedded->mWidth) * embedded->mHeight * 4);
                            for (unsigned int p = 0; p < embedded->mWidth * embedded->mHeight; ++p) {
                                rgba[p * 4 + 0] = embedded->pcData[p].r;
                                rgba[p * 4 + 1] = embedded->pcData[p].g;
                                rgba[p * 4 + 2] = embedded->pcData[p].b;
                                rgba[p * 4 + 3] = embedded->pcData[p].a;
                            }
                            stbi_write_png(outTexPath.string().c_str(), static_cast<int>(embedded->mWidth), static_cast<int>(embedded->mHeight), 4, rgba.data(), static_cast<int>(embedded->mWidth) * 4);
                        }
                    }
                    return outTexPath.generic_string();
                }

                return raw;
            }
            return "";
        };

        unsigned int materialLimit = scene->mNumMaterials;
        if (scene->mNumMeshes > 0) {
            unsigned int maxUsed = 0;
            bool anyMeshMat = false;
            for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
                if (scene->mMeshes[m]) {
                    maxUsed = std::max(maxUsed, scene->mMeshes[m]->mMaterialIndex);
                    anyMeshMat = true;
                }
            }
            if (anyMeshMat && maxUsed + 1 < materialLimit) {
                materialLimit = maxUsed + 1;
            }
        }

        outMaterials.reserve(materialLimit);
        for (unsigned int i = 0; i < materialLimit; ++i) {
            aiMaterial* mat = scene->mMaterials[i];
            if (!mat) continue;

            ExtractedMaterialInfo info;
            info.MaterialIndex = i;

            aiString name;
            if (mat->Get(AI_MATKEY_NAME, name) == AI_SUCCESS && name.length > 0) {
                info.Name = name.C_Str();
            } else {
                info.Name = meshStem + "_Mat" + std::to_string(i);
            }

            aiColor4D color(1.0f, 1.0f, 1.0f, 1.0f);
            if (mat->Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS ||
                mat->Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS) {
                info.BaseColor = { color.r, color.g, color.b, color.a };
            }

            aiColor3D emissive(0.0f, 0.0f, 0.0f);
            if (mat->Get(AI_MATKEY_COLOR_EMISSIVE, emissive) == AI_SUCCESS) {
                info.EmissiveColor = { emissive.r, emissive.g, emissive.b };
            }

            float val = 0.0f;
            if (mat->Get(AI_MATKEY_METALLIC_FACTOR, val) == AI_SUCCESS) info.Metallic = val;
            if (mat->Get(AI_MATKEY_ROUGHNESS_FACTOR, val) == AI_SUCCESS) info.Roughness = val;

            int twoSided = 0;
            if (mat->Get(AI_MATKEY_TWOSIDED, twoSided) == AI_SUCCESS && twoSided != 0) {
                info.DoubleSided = true;
            }

            aiString alphaMode;
            if (mat->Get("$mat.gltf.alphaMode", 0, 0, alphaMode) == AI_SUCCESS) {
                std::string mode = alphaMode.C_Str();
                if (mode == "MASK") info.AlphaMasked = true;
                else if (mode == "BLEND") info.Translucent = true;
            }
            float alphaCutoff = 0.5f;
            if (mat->Get("$mat.gltf.alphaCutoff", 0, 0, alphaCutoff) == AI_SUCCESS) {
                info.AlphaCutoff = alphaCutoff;
            }
            float opacity = 1.0f;
            if (mat->Get(AI_MATKEY_OPACITY, opacity) == AI_SUCCESS && opacity < 0.99f && !info.AlphaMasked) {
                info.Translucent = true;
                info.BaseColor.a = std::min(info.BaseColor.a, opacity);
            }
            if (mat->GetTextureCount(aiTextureType_OPACITY) > 0 && !info.Translucent) {
                info.AlphaMasked = true;
            }

            info.AlbedoTexture    = resolveAiTexture(mat, { aiTextureType_BASE_COLOR, aiTextureType_DIFFUSE });
            info.NormalTexture    = resolveAiTexture(mat, { aiTextureType_NORMALS, aiTextureType_HEIGHT });
            info.RoughnessTexture = resolveAiTexture(mat, { aiTextureType_DIFFUSE_ROUGHNESS, aiTextureType_SHININESS });
            info.MetallicTexture  = resolveAiTexture(mat, { aiTextureType_METALNESS });
            info.AOTexture        = resolveAiTexture(mat, { aiTextureType_AMBIENT_OCCLUSION, aiTextureType_LIGHTMAP });
            info.EmissiveTexture  = resolveAiTexture(mat, { aiTextureType_EMISSIVE });

            outMaterials.push_back(std::move(info));
        }

        return !outMaterials.empty();
    }

    // Helper: set up VAO attributes for locations 0-4, and skeletal attributes at locations 10-11
    static void SetupVertexAttributes() {
        // Location 0: Position (vec3)
        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Position));

        // Location 1: Normal (vec3)
        GraphicsAPI::EnableVertexAttribArray(1);
        GraphicsAPI::VertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Normal));

        // Location 2: TexCoord (vec2)
        GraphicsAPI::EnableVertexAttribArray(2);
        GraphicsAPI::VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, TexCoord));

        // Location 3: Tangent (vec3)
        GraphicsAPI::EnableVertexAttribArray(3);
        GraphicsAPI::VertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Tangent));

        // Location 4: Bitangent (vec3)
        GraphicsAPI::EnableVertexAttribArray(4);
        GraphicsAPI::VertexAttribPointer(4, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, Bitangent));

        // Location 14: BoneIDs (ivec4)
        GraphicsAPI::EnableVertexAttribArray(14);
        GraphicsAPI::VertexAttribIPointer(14, 4, GL_INT, sizeof(Vertex), (void*)offsetof(Vertex, BoneIDs));

        // Location 15: BoneWeights (vec4)
        GraphicsAPI::EnableVertexAttribArray(15);
        GraphicsAPI::VertexAttribPointer(15, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), (void*)offsetof(Vertex, BoneWeights));
    }

    bool Mesh::SaveToExMesh(
        const std::string& filepath,
        const std::vector<Vertex>& vertices,
        const std::vector<uint32_t>& indices,
        const std::vector<Submesh>& submeshes
    ) {
        if (filepath.empty()) return false;
        std::filesystem::path p(filepath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        std::ofstream out(filepath, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            ENG_CORE_ERROR("Mesh::SaveToExMesh: Failed to open '{}' for writing", filepath);
            return false;
        }

        const uint32_t vertexCount = static_cast<uint32_t>(vertices.size());
        const uint32_t indexCount = static_cast<uint32_t>(indices.size());
        const uint32_t submeshCount = static_cast<uint32_t>(submeshes.size());

        out.write(reinterpret_cast<const char*>(&kExMeshMagic), sizeof(kExMeshMagic));
        out.write(reinterpret_cast<const char*>(&kExMeshVersion), sizeof(kExMeshVersion));
        out.write(reinterpret_cast<const char*>(&vertexCount), sizeof(vertexCount));
        out.write(reinterpret_cast<const char*>(&indexCount), sizeof(indexCount));
        out.write(reinterpret_cast<const char*>(&submeshCount), sizeof(submeshCount));

        if (vertexCount > 0) {
            out.write(reinterpret_cast<const char*>(vertices.data()), static_cast<std::streamsize>(vertexCount) * sizeof(Vertex));
        }
        if (indexCount > 0) {
            out.write(reinterpret_cast<const char*>(indices.data()), static_cast<std::streamsize>(indexCount) * sizeof(uint32_t));
        }

        for (const auto& sub : submeshes) {
            out.write(reinterpret_cast<const char*>(&sub.BaseVertex), sizeof(sub.BaseVertex));
            out.write(reinterpret_cast<const char*>(&sub.BaseIndex), sizeof(sub.BaseIndex));
            out.write(reinterpret_cast<const char*>(&sub.IndexCount), sizeof(sub.IndexCount));
            out.write(reinterpret_cast<const char*>(&sub.MaterialIndex), sizeof(sub.MaterialIndex));
            out.write(reinterpret_cast<const char*>(&sub.Bounds.Center), sizeof(sub.Bounds.Center));
            out.write(reinterpret_cast<const char*>(&sub.Bounds.Radius), sizeof(sub.Bounds.Radius));
            out.write(reinterpret_cast<const char*>(&sub.Bounds.Min), sizeof(sub.Bounds.Min));
            out.write(reinterpret_cast<const char*>(&sub.Bounds.Max), sizeof(sub.Bounds.Max));
            uint32_t nameLen = static_cast<uint32_t>(sub.Name.size());
            out.write(reinterpret_cast<const char*>(&nameLen), sizeof(nameLen));
            if (nameLen > 0) {
                out.write(sub.Name.data(), nameLen);
            }
        }

        return out.good();
    }

    bool Mesh::LoadFromFile(
        const std::string& filepath,
        std::vector<Vertex>& outVertices,
        std::vector<uint32_t>& outIndices,
        std::vector<Submesh>* outSubmeshes
    ) {
        if (ToLowerExt(std::filesystem::path(filepath).extension().string()) == ".exmesh") {
            return LoadFromExMesh(filepath, outVertices, outIndices, outSubmeshes);
        }

        const std::string cookedPath = filepath + ".cooked";
        const std::string cookedResolvedPath = ResolveMeshFilePath(cookedPath);
        std::error_code ec;
        const bool cookedOnDisk = std::filesystem::exists(cookedResolvedPath, ec);
        if (cookedOnDisk || VFS::Exists(cookedPath)) {
            bool cookedIsCurrent = true;
            const std::string sourceResolvedPath = ResolveMeshFilePath(filepath);
            ec.clear();
            if (cookedOnDisk && std::filesystem::exists(sourceResolvedPath, ec)) {
                const auto cookedTime = std::filesystem::last_write_time(cookedResolvedPath, ec);
                if (!ec) {
                    auto isNewerThanCook = [&cookedTime](const std::string& dependencyPath) {
                        std::error_code dependencyError;
                        if (!std::filesystem::exists(dependencyPath, dependencyError) || dependencyError) return false;
                        const auto dependencyTime = std::filesystem::last_write_time(dependencyPath, dependencyError);
                        return !dependencyError && dependencyTime > cookedTime;
                    };
                    cookedIsCurrent = !isNewerThanCook(sourceResolvedPath) &&
                        !isNewerThanCook(sourceResolvedPath + ".meta");
                }
            }
            if (cookedIsCurrent) {
                std::vector<Vertex> cookedVertices;
                std::vector<uint32_t> cookedIndices;
                std::vector<Submesh> cookedSubmeshes;
                if (LoadFromExMesh(cookedPath, cookedVertices, cookedIndices, &cookedSubmeshes)) {
                    outVertices = std::move(cookedVertices);
                    outIndices = std::move(cookedIndices);
                    if (outSubmeshes) *outSubmeshes = std::move(cookedSubmeshes);
                    return true;
                }
            }
        }

        return LoadMeshSourceFile(filepath, outVertices, outIndices, outSubmeshes);
    }

    bool Mesh::CookToFile(const std::string& sourcePath, const std::string& cookedPath) {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;
        std::vector<Submesh> submeshes;
        if (!LoadMeshSourceFile(sourcePath, vertices, indices, &submeshes)) {
            ENG_CORE_ERROR("Mesh::CookToFile: Failed to import source mesh '{}'", sourcePath);
            return false;
        }
        if (vertices.empty() || indices.empty()) {
            ENG_CORE_ERROR("Mesh::CookToFile: Source mesh '{}' contains no triangle geometry", sourcePath);
            return false;
        }
        return SaveToExMesh(cookedPath, vertices, indices, submeshes);
    }

    bool Mesh::LoadFromExMesh(
        const std::string& filepath,
        std::vector<Vertex>& outVertices,
        std::vector<uint32_t>& outIndices,
        std::vector<Submesh>* outSubmeshes
    ) {
        std::vector<uint8_t> bytes;
        std::string resolvedPath = ResolveMeshFilePath(filepath);
        std::error_code ec;
        std::string physicalPath = (!resolvedPath.empty() && std::filesystem::exists(resolvedPath, ec)) ? resolvedPath : filepath;

        if (!physicalPath.empty() && std::filesystem::exists(physicalPath, ec)) {
            std::ifstream in(physicalPath, std::ios::binary | std::ios::ate);
            if (in.is_open()) {
                auto sz = in.tellg();
                if (sz > 0) {
                    bytes.resize(static_cast<size_t>(sz));
                    in.seekg(0);
                    in.read(reinterpret_cast<char*>(bytes.data()), sz);
                }
            }
        } else {
            bytes = VFS::ReadFile(filepath);
            if (bytes.empty() && !resolvedPath.empty()) {
                bytes = VFS::ReadFile(resolvedPath);
            }
        }

        size_t offset = 0;
        auto readRaw = [&](void* dst, size_t len) -> bool {
            if (len == 0) return true;
            if (offset + len > bytes.size()) return false;
            std::memcpy(dst, bytes.data() + offset, len);
            offset += len;
            return true;
        };

        uint32_t magic = 0, version = 0, vertexCount = 0, indexCount = 0, submeshCount = 0;
        if (!readRaw(&magic, sizeof(magic)) || !readRaw(&version, sizeof(version)) ||
            !readRaw(&vertexCount, sizeof(vertexCount)) || !readRaw(&indexCount, sizeof(indexCount)) ||
            !readRaw(&submeshCount, sizeof(submeshCount))) {
            return false;
        }
        if (magic != kExMeshMagic || version != kExMeshVersion) {
            return false;
        }

        const size_t vBytes = static_cast<size_t>(vertexCount) * sizeof(Vertex);
        const size_t iBytes = static_cast<size_t>(indexCount) * sizeof(uint32_t);
        if (offset + vBytes + iBytes > bytes.size()) {
            return false;
        }

        outVertices.resize(vertexCount);
        outIndices.resize(indexCount);
        if (!readRaw(outVertices.data(), vBytes) || !readRaw(outIndices.data(), iBytes)) {
            return false;
        }

        if (outSubmeshes) {
            outSubmeshes->clear();
            outSubmeshes->reserve(submeshCount);
        }
        for (uint32_t s = 0; s < submeshCount; ++s) {
            Submesh sub;
            uint32_t nameLen = 0;
            if (!readRaw(&sub.BaseVertex, sizeof(sub.BaseVertex)) ||
                !readRaw(&sub.BaseIndex, sizeof(sub.BaseIndex)) ||
                !readRaw(&sub.IndexCount, sizeof(sub.IndexCount)) ||
                !readRaw(&sub.MaterialIndex, sizeof(sub.MaterialIndex)) ||
                !readRaw(&sub.Bounds.Center, sizeof(sub.Bounds.Center)) ||
                !readRaw(&sub.Bounds.Radius, sizeof(sub.Bounds.Radius)) ||
                !readRaw(&sub.Bounds.Min, sizeof(sub.Bounds.Min)) ||
                !readRaw(&sub.Bounds.Max, sizeof(sub.Bounds.Max)) ||
                !readRaw(&nameLen, sizeof(nameLen))) {
                return false;
            }
            if (nameLen > 4096 || offset + nameLen > bytes.size()) {
                return false;
            }
            if (nameLen > 0) {
                sub.Name.resize(nameLen);
                if (!readRaw(sub.Name.data(), nameLen)) return false;
            }
            if (outSubmeshes) {
                outSubmeshes->push_back(std::move(sub));
            }
        }

        return true;
    }

    static bool LoadMeshSourceFile(
        const std::string& filepath,
        std::vector<Vertex>& outVertices,
        std::vector<uint32_t>& outIndices,
        std::vector<Submesh>* outSubmeshes
    ) {
        if (ToLowerExt(std::filesystem::path(filepath).extension().string()) == ".exmesh") {
            return Mesh::LoadFromExMesh(filepath, outVertices, outIndices, outSubmeshes);
        }

        float scale = 1.0f;
        bool flipNormals = false;
        EAxisConversion axisConversion = EAxisConversion::Auto;
        std::string resolvedPath = ResolveMeshFilePath(filepath);

        std::string metaPath = resolvedPath + ".meta";
        nlohmann::json metaJson;
        bool hasMetaJson = false;
        std::error_code ec;
        if (std::filesystem::exists(metaPath, ec)) {
            std::ifstream in(metaPath);
            if (in.is_open()) {
                try { in >> metaJson; hasMetaJson = true; } catch (...) {}
            }
        } else {
            std::string vfsMetaPath = filepath + ".meta";
            if (VFS::Exists(vfsMetaPath)) {
                auto metaBytes = VFS::ReadFile(vfsMetaPath);
                if (!metaBytes.empty()) {
                    try { metaJson = nlohmann::json::parse(metaBytes.begin(), metaBytes.end()); hasMetaJson = true; } catch (...) {}
                }
            }
        }
        if (hasMetaJson) {
            if (metaJson.contains("Scale")) scale = metaJson["Scale"];
            if (metaJson.contains("FlipNormals")) flipNormals = metaJson["FlipNormals"];
            axisConversion = ParseAxisConversionMeta(metaJson);
        }

        Assimp::Importer importer;
        importer.SetPropertyFloat(AI_CONFIG_GLOBAL_SCALE_FACTOR_KEY, scale);
#ifdef AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS
        importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
#endif

        unsigned int flags = aiProcess_Triangulate
            | aiProcess_GenSmoothNormals
            | aiProcess_CalcTangentSpace
            | aiProcess_FlipUVs
            | aiProcess_JoinIdenticalVertices
            | aiProcess_LimitBoneWeights
            | aiProcess_GlobalScale;

        std::vector<uint8_t> memBuf;
        const aiScene* scene = ReadAiSceneForMesh(importer, filepath, resolvedPath, flags, memBuf);

        if (!scene || scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE || !scene->mRootNode) {
            ENG_CORE_ERROR("ERROR::ASSIMP::{0} (path: {1})", importer.GetErrorString(), resolvedPath);
            return false;
        }

        outVertices.clear();
        outIndices.clear();
        if (outSubmeshes) {
            outSubmeshes->clear();
        }

        std::unordered_map<std::string, int> boneNameToIDMap;
        int boneCounter = 0;

        std::vector<std::pair<aiMesh*, glm::mat4>> meshInstances;
        std::vector<bool> visitedMesh(scene->mNumMeshes, false);
        std::function<void(const aiNode*, const glm::mat4&)> collectNodeMeshes =
            [&](const aiNode* node, const glm::mat4& parentTransform) {
                if (!node) return;
                glm::mat4 globalTransform = parentTransform * AiMatrixToGlm(node->mTransformation);
                for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
                    unsigned int meshIdx = node->mMeshes[i];
                    if (meshIdx < scene->mNumMeshes && scene->mMeshes[meshIdx]) {
                        visitedMesh[meshIdx] = true;
                        meshInstances.emplace_back(scene->mMeshes[meshIdx], globalTransform);
                    }
                }
                for (unsigned int c = 0; c < node->mNumChildren; ++c) {
                    collectNodeMeshes(node->mChildren[c], globalTransform);
                }
            };
        const glm::mat4 rootAxisMat = AxisConversionToMatrix(axisConversion);
        collectNodeMeshes(scene->mRootNode, rootAxisMat);
        for (unsigned int m = 0; m < scene->mNumMeshes; m++) {
            if (!visitedMesh[m] && scene->mMeshes[m]) {
                meshInstances.emplace_back(scene->mMeshes[m], rootAxisMat);
            }
        }

        for (const auto& [mesh, nodeWorld] : meshInstances) {
            AppendAiMeshGeometry(mesh, nodeWorld, true, flipNormals, outVertices, outIndices, outSubmeshes, boneNameToIDMap, boneCounter);
        }
        return true;
    }

    bool Mesh::ExtractSceneHierarchy(
        const std::string& filepath,
        ExtractedSceneHierarchy& outHierarchy,
        float scale,
        bool flipNormals,
        EAxisConversion axisConversion
    ) {
        outHierarchy.UniqueMeshes.clear();
        outHierarchy.Nodes.clear();

        if (ToLowerExt(std::filesystem::path(filepath).extension().string()) == ".exmesh") {
            ExtractedUniqueMesh single;
            single.Name = std::filesystem::path(filepath).stem().string();
            if (!LoadFromExMesh(filepath, single.Vertices, single.Indices, &single.Submeshes)) {
                return false;
            }
            single.Bounds = ComputeVerticesBounds(single.Vertices);
            for (const auto& sub : single.Submeshes) {
                if (std::find(single.MaterialIndices.begin(), single.MaterialIndices.end(), sub.MaterialIndex) == single.MaterialIndices.end()) {
                    single.MaterialIndices.push_back(sub.MaterialIndex);
                }
            }
            outHierarchy.UniqueMeshes.push_back(std::move(single));
            ExtractedMeshNode root;
            root.Name = std::filesystem::path(filepath).stem().string();
            root.ParentIndex = -1;
            root.UniqueMeshIndex = 0;
            outHierarchy.Nodes.push_back(std::move(root));
            return true;
        }

        std::string resolvedPath = ResolveMeshFilePath(filepath);
        Assimp::Importer importer;
        importer.SetPropertyFloat(AI_CONFIG_GLOBAL_SCALE_FACTOR_KEY, scale);
#ifdef AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS
        importer.SetPropertyBool(AI_CONFIG_IMPORT_FBX_PRESERVE_PIVOTS, false);
#endif

        unsigned int flags = aiProcess_Triangulate
            | aiProcess_GenSmoothNormals
            | aiProcess_CalcTangentSpace
            | aiProcess_FlipUVs
            | aiProcess_JoinIdenticalVertices
            | aiProcess_GlobalScale;

        std::vector<uint8_t> memBuf;
        const aiScene* scene = ReadAiSceneForMesh(importer, filepath, resolvedPath, flags, memBuf);
        if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode || scene->mNumMeshes == 0) {
            ENG_CORE_ERROR("Mesh::ExtractSceneHierarchy: Failed to load scene '{}' ({})", resolvedPath, importer.GetErrorString());
            return false;
        }

        std::function<bool(const aiNode*)> subtreeHasMesh = [&](const aiNode* node) -> bool {
            if (!node) return false;
            if (node->mNumMeshes > 0) return true;
            for (unsigned int c = 0; c < node->mNumChildren; ++c) {
                if (subtreeHasMesh(node->mChildren[c])) return true;
            }
            return false;
        };

        std::unordered_map<std::string, int> signatureToUniqueMeshIndex;
        std::unordered_map<std::string, int> uniqueMeshNameCounts;
        std::vector<bool> visitedMesh(scene->mNumMeshes, false);

        auto getOrCreateUniqueMesh = [&](const std::vector<unsigned int>& nodeMeshes, const std::string& preferredName) -> int {
            if (nodeMeshes.empty()) return -1;

            std::string sig;
            for (size_t i = 0; i < nodeMeshes.size(); ++i) {
                if (i > 0) sig += ",";
                sig += std::to_string(nodeMeshes[i]);
            }
            if (auto it = signatureToUniqueMeshIndex.find(sig); it != signatureToUniqueMeshIndex.end()) {
                return it->second;
            }

            ExtractedUniqueMesh unique;
            std::string baseName = preferredName;
            if (baseName.empty() || baseName == "RootNode" || baseName == "Scene") {
                const aiMesh* firstMesh = scene->mMeshes[nodeMeshes[0]];
                if (firstMesh && firstMesh->mName.length > 0) {
                    baseName = firstMesh->mName.C_Str();
                } else {
                    baseName = "Part_" + std::to_string(outHierarchy.UniqueMeshes.size());
                }
            }
            int count = ++uniqueMeshNameCounts[baseName];
            unique.Name = (count > 1) ? (baseName + "_" + std::to_string(count)) : baseName;

            std::unordered_map<std::string, int> boneMap;
            int boneCounter = 0;
            std::unordered_map<uint32_t, uint32_t> sceneMatToLocalSlot;

            for (unsigned int meshIdx : nodeMeshes) {
                if (meshIdx >= scene->mNumMeshes || !scene->mMeshes[meshIdx]) continue;
                const aiMesh* am = scene->mMeshes[meshIdx];
                visitedMesh[meshIdx] = true;

                uint32_t localSlot = 0;
                if (auto slotIt = sceneMatToLocalSlot.find(am->mMaterialIndex); slotIt != sceneMatToLocalSlot.end()) {
                    localSlot = slotIt->second;
                } else {
                    localSlot = static_cast<uint32_t>(unique.MaterialIndices.size());
                    sceneMatToLocalSlot[am->mMaterialIndex] = localSlot;
                    unique.MaterialIndices.push_back(am->mMaterialIndex);
                }

                // Extract geometry in node-local space (Node transform sits on the Scene Entity)
                AppendAiMeshGeometry(
                    am,
                    glm::mat4(1.0f),
                    false,
                    flipNormals,
                    unique.Vertices,
                    unique.Indices,
                    &unique.Submeshes,
                    boneMap,
                    boneCounter,
                    localSlot
                );
            }

            if (unique.Vertices.empty() || unique.Indices.empty()) {
                return -1;
            }

            unique.Bounds = ComputeVerticesBounds(unique.Vertices);
            int idx = static_cast<int>(outHierarchy.UniqueMeshes.size());
            signatureToUniqueMeshIndex[sig] = idx;
            outHierarchy.UniqueMeshes.push_back(std::move(unique));
            return idx;
        };

        std::string fileStem = std::filesystem::path(resolvedPath.empty() ? filepath : resolvedPath).stem().string();

        std::function<void(const aiNode*, int)> visitNode = [&](const aiNode* node, int parentNodeIdx) {
            if (!node) return;
            if (parentNodeIdx >= 0 && !subtreeHasMesh(node)) return;

            std::string rawName = node->mName.C_Str();
            if (parentNodeIdx < 0 && (rawName.empty() || rawName == "RootNode" || rawName == "Scene")) {
                rawName = fileStem.empty() ? "SceneRoot" : fileStem;
            } else if (rawName.empty()) {
                rawName = "Node_" + std::to_string(outHierarchy.Nodes.size());
            }

            aiVector3D aiScale(1.0f, 1.0f, 1.0f), aiPos(0.0f, 0.0f, 0.0f);
            aiQuaternion aiRot;
            if (parentNodeIdx < 0 && axisConversion != EAxisConversion::Auto) {
                glm::mat4 rootGlm = AxisConversionToMatrix(axisConversion) * AiMatrixToGlm(node->mTransformation);
                glm::vec3 scl(glm::length(glm::vec3(rootGlm[0])), glm::length(glm::vec3(rootGlm[1])), glm::length(glm::vec3(rootGlm[2])));
                glm::mat3 rotM(
                    scl.x > 1e-5f ? glm::vec3(rootGlm[0]) / scl.x : glm::vec3(1, 0, 0),
                    scl.y > 1e-5f ? glm::vec3(rootGlm[1]) / scl.y : glm::vec3(0, 1, 0),
                    scl.z > 1e-5f ? glm::vec3(rootGlm[2]) / scl.z : glm::vec3(0, 0, 1)
                );
                aiPos = aiVector3D(rootGlm[3].x, rootGlm[3].y, rootGlm[3].z);
                aiScale = aiVector3D(scl.x, scl.y, scl.z);
                glm::quat rq = glm::normalize(glm::quat_cast(rotM));
                aiRot = aiQuaternion(rq.w, rq.x, rq.y, rq.z);
            } else {
                node->mTransformation.Decompose(aiScale, aiRot, aiPos);
            }

            ExtractedMeshNode entry;
            entry.Name = rawName;
            entry.ParentIndex = parentNodeIdx;
            entry.LocalTranslation = glm::vec3(aiPos.x, aiPos.y, aiPos.z);
            entry.LocalRotation = glm::normalize(glm::quat(aiRot.w, aiRot.x, aiRot.y, aiRot.z));
            entry.LocalScale = glm::vec3(aiScale.x, aiScale.y, aiScale.z);

            std::vector<unsigned int> nodeMeshes;
            nodeMeshes.reserve(node->mNumMeshes);
            for (unsigned int i = 0; i < node->mNumMeshes; ++i) {
                if (node->mMeshes[i] < scene->mNumMeshes && scene->mMeshes[node->mMeshes[i]]) {
                    nodeMeshes.push_back(node->mMeshes[i]);
                }
            }
            entry.UniqueMeshIndex = getOrCreateUniqueMesh(nodeMeshes, rawName);

            const int thisIdx = static_cast<int>(outHierarchy.Nodes.size());
            outHierarchy.Nodes.push_back(std::move(entry));

            for (unsigned int c = 0; c < node->mNumChildren; ++c) {
                visitNode(node->mChildren[c], thisIdx);
            }
        };

        visitNode(scene->mRootNode, -1);

        // Attach any orphan Assimp meshes not referenced by any aiNode under Root
        for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
            if (!visitedMesh[m] && scene->mMeshes[m]) {
                int uniqueIdx = getOrCreateUniqueMesh({ m }, scene->mMeshes[m]->mName.C_Str());
                if (uniqueIdx >= 0) {
                    ExtractedMeshNode orphan;
                    orphan.Name = outHierarchy.UniqueMeshes[uniqueIdx].Name;
                    orphan.ParentIndex = outHierarchy.Nodes.empty() ? -1 : 0;
                    orphan.UniqueMeshIndex = uniqueIdx;
                    outHierarchy.Nodes.push_back(std::move(orphan));
                }
            }
        }

        return !outHierarchy.Nodes.empty() && !outHierarchy.UniqueMeshes.empty();
    }

    bool Mesh::InspectAssetInfo(
        const std::string& filepath,
        bool& outHasSkeleton,
        uint32_t& outBoneCount,
        uint32_t& outAnimationCount
    ) {
        outHasSkeleton = false;
        outBoneCount = 0;
        outAnimationCount = 0;

        std::string ext = ToLowerExt(std::filesystem::path(filepath).extension().string());
        if (ext == ".exmesh" || filepath.empty()) {
            return std::filesystem::exists(filepath);
        }

        std::string resolvedPath = ResolveMeshFilePath(filepath);
        Assimp::Importer importer;
        std::vector<uint8_t> memBuf;
        const aiScene* scene = ReadAiSceneForMesh(importer, filepath, resolvedPath, 0, memBuf);
        if (!scene) {
            return false;
        }

        std::unordered_set<std::string> uniqueBones;
        for (unsigned int m = 0; m < scene->mNumMeshes; ++m) {
            const aiMesh* mesh = scene->mMeshes[m];
            if (!mesh) continue;
            for (unsigned int b = 0; b < mesh->mNumBones; ++b) {
                if (mesh->mBones[b]) {
                    uniqueBones.insert(mesh->mBones[b]->mName.C_Str());
                }
            }
        }
        outBoneCount = static_cast<uint32_t>(uniqueBones.size());
        outAnimationCount = scene->mNumAnimations;
        outHasSkeleton = (outBoneCount > 0);
        return true;
    }

    Mesh::Mesh(const std::string& filepath)
        : m_Path(filepath)
    {
        m_Alive = std::make_shared<bool>(true);

        TaskScheduler::Get().Enqueue([this, filepath, alive = m_Alive]() {
            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;
            std::vector<Submesh> submeshes;
            
            if (!LoadFromFile(filepath, vertices, indices, &submeshes)) {
                return;
            }

            Ref<Skeleton> extractedSkel;
            for (const auto& v : vertices) {
                if (v.BoneIDs[0] >= 0) {
                    extractedSkel = Skeleton::ExtractFromFile(filepath);
                    break;
                }
            }

            if (!*alive) {
                return;
            }

            TaskScheduler::Get().EnqueueMainThread([this, vertices = std::move(vertices), indices = std::move(indices), submeshes = std::move(submeshes), extractedSkel = std::move(extractedSkel), alive]() {
                if (!*alive) {
                    return;
                }
                m_Submeshes = std::move(submeshes);
                if (extractedSkel) {
                    m_Skeleton = std::move(extractedSkel);
                }
                SetData(vertices, indices);
            });
        });
    }

    Mesh::Mesh(const std::string& filepath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices)
        : m_Path(filepath)
    {
        SetData(vertices, indices);
    }

    Mesh::Mesh(const std::string& filepath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<Submesh>& submeshes)
        : m_Path(filepath), m_Submeshes(submeshes)
    {
        SetData(vertices, indices);
    }

    Mesh::Mesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<Submesh>& submeshes)
        : m_Submeshes(submeshes)
    {
        SetData(vertices, indices);
    }

    Mesh::Mesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices)
        : m_Vertices(vertices), m_Indices(indices), m_IndexCount((uint32_t)indices.size())
    {
        Handle = AssetHandle();
        // Compute bounding sphere
        {
            glm::vec3 minPt(FLT_MAX), maxPt(-FLT_MAX);
            for (auto& v : vertices) {
                minPt = glm::min(minPt, v.Position);
                maxPt = glm::max(maxPt, v.Position);
            }
            m_Bounds.Center = (minPt + maxPt) * 0.5f;
            m_Bounds.Radius = glm::distance(minPt, maxPt) * 0.5f;
            m_Bounds.Min = minPt;
            m_Bounds.Max = maxPt;
            if (m_Bounds.Radius < 0.01f) m_Bounds.Radius = 1.0f;
        }

        m_VertexBufferSize = vertices.size() * sizeof(Vertex);
        if (vertices.size() < 65536) {
            m_IndexType = GL_UNSIGNED_SHORT;
            m_IndexBufferSize = indices.size() * sizeof(uint16_t);
        } else {
            m_IndexType = GL_UNSIGNED_INT;
            m_IndexBufferSize = indices.size() * sizeof(uint32_t);
        }

        if (!GraphicsAPI::GetImpl()) return;

        GraphicsAPI::GenVertexArrays(1, &m_VAO);
        GraphicsAPI::BindVertexArray(m_VAO);

        m_VertexBufferSize = vertices.size() * sizeof(Vertex);
        GraphicsAPI::GenBuffers(1, &m_VBO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, m_VBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, m_VertexBufferSize, vertices.data(), GL_STATIC_DRAW);

        GraphicsAPI::GenBuffers(1, &m_IBO);
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_IBO);
        if (vertices.size() < 65536) {
            m_IndexType = GL_UNSIGNED_SHORT;
            m_IndexBufferSize = indices.size() * sizeof(uint16_t);
            std::vector<uint16_t> localIndices(indices.begin(), indices.end());
            GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, m_IndexBufferSize, localIndices.data(), GL_STATIC_DRAW);
        } else {
            m_IndexType = GL_UNSIGNED_INT;
            m_IndexBufferSize = indices.size() * sizeof(uint32_t);
            GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, m_IndexBufferSize, indices.data(), GL_STATIC_DRAW);
        }

        SetupVertexAttributes();
        GraphicsAPI::BindVertexArray(0);
    }

    void Mesh::SetData(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices)
    {
        m_Vertices = vertices;
        m_Indices = indices;

        if (m_VAO != 0) {
            Renderer3D::UnregisterInstancedVAO(m_VAO);
            GraphicsAPI::DeleteVertexArrays(1, &m_VAO);
            m_VAO = 0;
        }
        m_ConfiguredInstanceVBO = 0;
        if (m_VBO != 0) {
            GraphicsAPI::DeleteBuffers(1, &m_VBO);
            m_VBO = 0;
        }
        if (m_IBO != 0) {
            GraphicsAPI::DeleteBuffers(1, &m_IBO);
            m_IBO = 0;
        }

        m_IndexCount = (uint32_t)indices.size();

        {
            glm::vec3 minPt(FLT_MAX), maxPt(-FLT_MAX);
            for (auto& v : vertices) {
                minPt = glm::min(minPt, v.Position);
                maxPt = glm::max(maxPt, v.Position);
            }
            m_Bounds.Center = (minPt + maxPt) * 0.5f;
            m_Bounds.Radius = glm::distance(minPt, maxPt) * 0.5f;
            m_Bounds.Min = minPt;
            m_Bounds.Max = maxPt;
            if (m_Bounds.Radius < 0.01f) m_Bounds.Radius = 1.0f;
        }

        m_VertexBufferSize = vertices.size() * sizeof(Vertex);
        if (vertices.size() < 65536) {
            m_IndexType = GL_UNSIGNED_SHORT;
            m_IndexBufferSize = indices.size() * sizeof(uint16_t);
        } else {
            m_IndexType = GL_UNSIGNED_INT;
            m_IndexBufferSize = indices.size() * sizeof(uint32_t);
        }

        if (!GraphicsAPI::GetImpl()) return;

        GraphicsAPI::GenVertexArrays(1, &m_VAO);
        GraphicsAPI::BindVertexArray(m_VAO);

        m_VertexBufferSize = vertices.size() * sizeof(Vertex);
        GraphicsAPI::GenBuffers(1, &m_VBO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, m_VBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, m_VertexBufferSize, vertices.data(), GL_STATIC_DRAW);

        GraphicsAPI::GenBuffers(1, &m_IBO);
        GraphicsAPI::BindBuffer(GL_ELEMENT_ARRAY_BUFFER, m_IBO);
        if (vertices.size() < 65536) {
            m_IndexType = GL_UNSIGNED_SHORT;
            m_IndexBufferSize = indices.size() * sizeof(uint16_t);
            std::vector<uint16_t> localIndices(indices.begin(), indices.end());
            GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, m_IndexBufferSize, localIndices.data(), GL_STATIC_DRAW);
        } else {
            m_IndexType = GL_UNSIGNED_INT;
            m_IndexBufferSize = indices.size() * sizeof(uint32_t);
            GraphicsAPI::BufferData(GL_ELEMENT_ARRAY_BUFFER, m_IndexBufferSize, indices.data(), GL_STATIC_DRAW);
        }

        SetupVertexAttributes();
        GraphicsAPI::BindVertexArray(0);
    }

    Mesh::~Mesh()
    {
        if (m_Alive) {
            *m_Alive = false;
        }
        if (m_VAO != 0) {
            Renderer3D::UnregisterInstancedVAO(m_VAO);
        }
        if (GraphicsAPI::GetImpl()) {
            if (m_VAO) GraphicsAPI::DeleteVertexArrays(1, &m_VAO);
            if (m_VBO) GraphicsAPI::DeleteBuffers(1, &m_VBO);
            if (m_IBO) GraphicsAPI::DeleteBuffers(1, &m_IBO);
        }
    }

    void Mesh::Draw() const
    {
        if (m_VAO == 0) return;
        GraphicsAPI::BindVertexArray(m_VAO);
        GraphicsAPI::DrawElements(GL_TRIANGLES, m_IndexCount, m_IndexType, nullptr);
    }

    void Mesh::DrawInstanced(uint32_t instanceCount) const
    {
        if (m_VAO == 0) return;
        GraphicsAPI::BindVertexArray(m_VAO);
        GraphicsAPI::DrawElementsInstanced(GL_TRIANGLES, m_IndexCount, m_IndexType, nullptr, instanceCount);
    }

    void Mesh::DrawSubmesh(uint32_t submeshIndex) const
    {
        if (m_VAO == 0) return;
        if (m_Submeshes.empty() || submeshIndex >= m_Submeshes.size()) {
            Draw();
            return;
        }
        const auto& sub = m_Submeshes[submeshIndex];
        if (sub.IndexCount == 0) return;

        GraphicsAPI::BindVertexArray(m_VAO);
        size_t indexSize = (m_IndexType == GL_UNSIGNED_SHORT) ? sizeof(uint16_t) : sizeof(uint32_t);
        void* offset = (void*)(uintptr_t)(sub.BaseIndex * indexSize);
        GraphicsAPI::DrawElements(GL_TRIANGLES, sub.IndexCount, m_IndexType, offset);
    }

    void Mesh::DrawSubmeshInstanced(uint32_t submeshIndex, uint32_t instanceCount) const
    {
        if (m_VAO == 0 || instanceCount == 0) return;
        if (m_Submeshes.empty() || submeshIndex >= m_Submeshes.size()) {
            DrawInstanced(instanceCount);
            return;
        }
        const auto& sub = m_Submeshes[submeshIndex];
        if (sub.IndexCount == 0) return;

        GraphicsAPI::BindVertexArray(m_VAO);
        size_t indexSize = (m_IndexType == GL_UNSIGNED_SHORT) ? sizeof(uint16_t) : sizeof(uint32_t);
        void* offset = (void*)(uintptr_t)(sub.BaseIndex * indexSize);
        GraphicsAPI::DrawElementsInstanced(GL_TRIANGLES, sub.IndexCount, m_IndexType, offset, instanceCount);
    }

    Ref<Mesh> Mesh::CreateCube()
    {
        // Per-face tangents: aligned with texture U axis (horizontal on the face)
        // Bitangent: aligned with texture V axis (vertical on the face), recalc'd in shader
        std::vector<Vertex> vertices = {
            // Front face (Z+), Normal=(0,0,1), Tangent=(1,0,0), Bitangent=(0,1,0)
            {{-0.5f, -0.5f,  0.5f}, {0.0f, 0.0f,  1.0f}, {0.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},
            {{ 0.5f, -0.5f,  0.5f}, {0.0f, 0.0f,  1.0f}, {1.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},
            {{ 0.5f,  0.5f,  0.5f}, {0.0f, 0.0f,  1.0f}, {1.0f, 1.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},
            {{-0.5f,  0.5f,  0.5f}, {0.0f, 0.0f,  1.0f}, {0.0f, 1.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},

            // Back face (Z-), Normal=(0,0,-1), Tangent=(-1,0,0), Bitangent=(0,1,0)
            {{ 0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},
            {{-0.5f, -0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},
            {{-0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {1.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},
            {{ 0.5f,  0.5f, -0.5f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f, 0.0f}, {0.0f,  1.0f, 0.0f}},

            // Left face (X-), Normal=(-1,0,0), Tangent=(0,0,1), Bitangent=(0,1,0)
            {{-0.5f, -0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f,  1.0f}, {0.0f,  1.0f, 0.0f}},
            {{-0.5f, -0.5f,  0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f,  1.0f}, {0.0f,  1.0f, 0.0f}},
            {{-0.5f,  0.5f,  0.5f}, {-1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f,  1.0f}, {0.0f,  1.0f, 0.0f}},
            {{-0.5f,  0.5f, -0.5f}, {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f,  1.0f}, {0.0f,  1.0f, 0.0f}},

            // Right face (X+), Normal=(1,0,0), Tangent=(0,0,-1), Bitangent=(0,1,0)
            {{ 0.5f, -0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f,  1.0f, 0.0f}},
            {{ 0.5f, -0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f,  1.0f, 0.0f}},
            {{ 0.5f,  0.5f, -0.5f}, {1.0f, 0.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f,  1.0f, 0.0f}},
            {{ 0.5f,  0.5f,  0.5f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, -1.0f}, {0.0f,  1.0f, 0.0f}},

            // Top face (Y+), Normal=(0,1,0), Tangent=(1,0,0), Bitangent=(0,0,-1)
            {{-0.5f,  0.5f,  0.5f}, {0.0f,  1.0f, 0.0f}, {0.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
            {{ 0.5f,  0.5f,  0.5f}, {0.0f,  1.0f, 0.0f}, {1.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
            {{ 0.5f,  0.5f, -0.5f}, {0.0f,  1.0f, 0.0f}, {1.0f, 1.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},
            {{-0.5f,  0.5f, -0.5f}, {0.0f,  1.0f, 0.0f}, {0.0f, 1.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}},

            // Bottom face (Y-), Normal=(0,-1,0), Tangent=(1,0,0), Bitangent=(0,0,1)
            {{-0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f,  1.0f}},
            {{ 0.5f, -0.5f, -0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 0.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f,  1.0f}},
            {{ 0.5f, -0.5f,  0.5f}, {0.0f, -1.0f, 0.0f}, {1.0f, 1.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f,  1.0f}},
            {{-0.5f, -0.5f,  0.5f}, {0.0f, -1.0f, 0.0f}, {0.0f, 1.0f}, { 1.0f, 0.0f, 0.0f}, {0.0f, 0.0f,  1.0f}},
        };

        std::vector<uint32_t> indices;
        for (uint32_t i = 0; i < 6; i++) {
            uint32_t offset = i * 4;
            indices.push_back(offset + 0);
            indices.push_back(offset + 1);
            indices.push_back(offset + 2);
            indices.push_back(offset + 2);
            indices.push_back(offset + 3);
            indices.push_back(offset + 0);
        }

        auto mesh = CreateRef<Mesh>(vertices, indices);
        mesh->Handle = AssetHandle();
        return mesh;
    }

    Ref<Mesh> Mesh::CreateCone(uint32_t segments, float radius, float height)
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        // Cone along +Y axis: base at y = 0.0f, apex at (0, height, 0)
        float slope = radius / height;
        for (uint32_t i = 0; i <= segments; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segments);
            float cosA = std::cos(angle);
            float sinA = std::sin(angle);

            glm::vec3 normal = glm::normalize(glm::vec3(cosA, slope, sinA));
            glm::vec3 tangent = glm::normalize(glm::vec3(-sinA, 0.0f, cosA));
            glm::vec3 bitangent = glm::cross(normal, tangent);

            // Base vertex
            Vertex vBase;
            vBase.Position = glm::vec3(radius * cosA, 0.0f, radius * sinA);
            vBase.Normal = normal;
            vBase.Tangent = tangent;
            vBase.Bitangent = bitangent;
            vBase.TexCoord = glm::vec2((float)i / (float)segments, 0.0f);
            vertices.push_back(vBase);

            // Apex vertex
            Vertex vApex;
            vApex.Position = glm::vec3(0.0f, height, 0.0f);
            vApex.Normal = normal;
            vApex.Tangent = tangent;
            vApex.Bitangent = bitangent;
            vApex.TexCoord = glm::vec2((float)i / (float)segments, 1.0f);
            vertices.push_back(vApex);
        }

        for (uint32_t i = 0; i < segments; ++i) {
            uint32_t base0 = i * 2;
            uint32_t apex0 = base0 + 1;
            uint32_t base1 = (i + 1) * 2;

            indices.push_back(base0);
            indices.push_back(apex0);
            indices.push_back(base1);
        }

        // Base cap (facing -Y)
        uint32_t baseCenterIdx = (uint32_t)vertices.size();
        Vertex vCenter;
        vCenter.Position = glm::vec3(0.0f, 0.0f, 0.0f);
        vCenter.Normal = glm::vec3(0.0f, -1.0f, 0.0f);
        vCenter.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        vCenter.Bitangent = glm::vec3(0.0f, 0.0f, -1.0f);
        vCenter.TexCoord = glm::vec2(0.5f, 0.5f);
        vertices.push_back(vCenter);

        uint32_t baseRimStart = (uint32_t)vertices.size();
        for (uint32_t i = 0; i <= segments; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segments);
            float cosA = std::cos(angle);
            float sinA = std::sin(angle);

            Vertex vRim;
            vRim.Position = glm::vec3(radius * cosA, 0.0f, radius * sinA);
            vRim.Normal = glm::vec3(0.0f, -1.0f, 0.0f);
            vRim.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            vRim.Bitangent = glm::vec3(0.0f, 0.0f, -1.0f);
            vRim.TexCoord = glm::vec2(0.5f + 0.5f * cosA, 0.5f + 0.5f * sinA);
            vertices.push_back(vRim);
        }

        for (uint32_t i = 0; i < segments; ++i) {
            indices.push_back(baseCenterIdx);
            indices.push_back(baseRimStart + i);
            indices.push_back(baseRimStart + i + 1);
        }

        auto mesh = CreateRef<Mesh>(vertices, indices);
        mesh->Handle = AssetHandle();
        return mesh;
    }

    Ref<Mesh> Mesh::CreateCylinder(uint32_t segments, float radius, float height)
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        // Side vertices: y from 0.0f to height
        for (uint32_t i = 0; i <= segments; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segments);
            float cosA = std::cos(angle);
            float sinA = std::sin(angle);

            glm::vec3 normal = glm::vec3(cosA, 0.0f, sinA);
            glm::vec3 tangent = glm::vec3(-sinA, 0.0f, cosA);
            glm::vec3 bitangent = glm::vec3(0.0f, 1.0f, 0.0f);
            float u = (float)i / (float)segments;

            Vertex vBot;
            vBot.Position = glm::vec3(radius * cosA, 0.0f, radius * sinA);
            vBot.Normal = normal;
            vBot.Tangent = tangent;
            vBot.Bitangent = bitangent;
            vBot.TexCoord = glm::vec2(u, 0.0f);
            vertices.push_back(vBot);

            Vertex vTop;
            vTop.Position = glm::vec3(radius * cosA, height, radius * sinA);
            vTop.Normal = normal;
            vTop.Tangent = tangent;
            vTop.Bitangent = bitangent;
            vTop.TexCoord = glm::vec2(u, 1.0f);
            vertices.push_back(vTop);
        }

        for (uint32_t i = 0; i < segments; ++i) {
            uint32_t b0 = i * 2;
            uint32_t t0 = b0 + 1;
            uint32_t b1 = (i + 1) * 2;
            uint32_t t1 = b1 + 1;

            indices.push_back(b0);
            indices.push_back(t0);
            indices.push_back(t1);

            indices.push_back(b0);
            indices.push_back(t1);
            indices.push_back(b1);
        }

        // Top cap (facing +Y)
        uint32_t topCenterIdx = (uint32_t)vertices.size();
        Vertex vTopCenter;
        vTopCenter.Position = glm::vec3(0.0f, height, 0.0f);
        vTopCenter.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
        vTopCenter.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        vTopCenter.Bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
        vTopCenter.TexCoord = glm::vec2(0.5f, 0.5f);
        vertices.push_back(vTopCenter);

        uint32_t topRimStart = (uint32_t)vertices.size();
        for (uint32_t i = 0; i <= segments; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segments);
            float cosA = std::cos(angle);
            float sinA = std::sin(angle);

            Vertex vRim;
            vRim.Position = glm::vec3(radius * cosA, height, radius * sinA);
            vRim.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
            vRim.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            vRim.Bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
            vRim.TexCoord = glm::vec2(0.5f + 0.5f * cosA, 0.5f + 0.5f * sinA);
            vertices.push_back(vRim);
        }

        for (uint32_t i = 0; i < segments; ++i) {
            indices.push_back(topCenterIdx);
            indices.push_back(topRimStart + i + 1);
            indices.push_back(topRimStart + i);
        }

        // Bottom cap (facing -Y)
        uint32_t botCenterIdx = (uint32_t)vertices.size();
        Vertex vBotCenter;
        vBotCenter.Position = glm::vec3(0.0f, 0.0f, 0.0f);
        vBotCenter.Normal = glm::vec3(0.0f, -1.0f, 0.0f);
        vBotCenter.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        vBotCenter.Bitangent = glm::vec3(0.0f, 0.0f, -1.0f);
        vBotCenter.TexCoord = glm::vec2(0.5f, 0.5f);
        vertices.push_back(vBotCenter);

        uint32_t botRimStart = (uint32_t)vertices.size();
        for (uint32_t i = 0; i <= segments; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segments);
            float cosA = std::cos(angle);
            float sinA = std::sin(angle);

            Vertex vRim;
            vRim.Position = glm::vec3(radius * cosA, 0.0f, radius * sinA);
            vRim.Normal = glm::vec3(0.0f, -1.0f, 0.0f);
            vRim.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            vRim.Bitangent = glm::vec3(0.0f, 0.0f, -1.0f);
            vRim.TexCoord = glm::vec2(0.5f + 0.5f * cosA, 0.5f + 0.5f * sinA);
            vertices.push_back(vRim);
        }

        for (uint32_t i = 0; i < segments; ++i) {
            indices.push_back(botCenterIdx);
            indices.push_back(botRimStart + i);
            indices.push_back(botRimStart + i + 1);
        }

        auto mesh = CreateRef<Mesh>(vertices, indices);
        mesh->Handle = AssetHandle();
        return mesh;
    }

    Ref<Mesh> Mesh::CreateTorus(float majorRadius, float tubeRadius, uint32_t radialSegments, uint32_t tubularSegments, bool inXZ)
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        for (uint32_t i = 0; i <= radialSegments; ++i) {
            float u = (float)i * (2.0f * 3.14159265f / (float)radialSegments);
            float cosU = std::cos(u);
            float sinU = std::sin(u);

            for (uint32_t j = 0; j <= tubularSegments; ++j) {
                float v = (float)j * (2.0f * 3.14159265f / (float)tubularSegments);
                float cosV = std::cos(v);
                float sinV = std::sin(v);

                Vertex vert;
                if (inXZ) {
                    vert.Position = glm::vec3(
                        (majorRadius + tubeRadius * cosV) * cosU,
                        tubeRadius * sinV,
                        (majorRadius + tubeRadius * cosV) * sinU
                    );

                    vert.Normal = glm::normalize(glm::vec3(
                        cosV * cosU,
                        sinV,
                        cosV * sinU
                    ));

                    vert.Tangent = glm::normalize(glm::vec3(-sinU, 0.0f, cosU));
                } else {
                    vert.Position = glm::vec3(
                        (majorRadius + tubeRadius * cosV) * cosU,
                        (majorRadius + tubeRadius * cosV) * sinU,
                        tubeRadius * sinV
                    );

                    vert.Normal = glm::normalize(glm::vec3(
                        cosV * cosU,
                        cosV * sinU,
                        sinV
                    ));

                    vert.Tangent = glm::normalize(glm::vec3(-sinU, cosU, 0.0f));
                }

                vert.Bitangent = glm::cross(vert.Normal, vert.Tangent);
                vert.TexCoord = glm::vec2((float)i / (float)radialSegments, (float)j / (float)tubularSegments);

                for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                    vert.BoneIDs[slot] = -1;
                    vert.BoneWeights[slot] = 0.0f;
                }

                vertices.push_back(vert);
            }
        }

        uint32_t stride = tubularSegments + 1;
        for (uint32_t i = 0; i < radialSegments; ++i) {
            for (uint32_t j = 0; j < tubularSegments; ++j) {
                uint32_t a = i * stride + j;
                uint32_t b = (i + 1) * stride + j;
                uint32_t c = (i + 1) * stride + (j + 1);
                uint32_t d = i * stride + (j + 1);

                if (inXZ) {
                    indices.push_back(a);
                    indices.push_back(d);
                    indices.push_back(b);

                    indices.push_back(b);
                    indices.push_back(d);
                    indices.push_back(c);
                } else {
                    indices.push_back(a);
                    indices.push_back(b);
                    indices.push_back(d);

                    indices.push_back(b);
                    indices.push_back(c);
                    indices.push_back(d);
                }
            }
        }

        auto mesh = CreateRef<Mesh>(vertices, indices);
        mesh->Handle = AssetHandle();
        return mesh;
    }

    Ref<Mesh> Mesh::CreateGizmoTorus(float majorRadius, float tubeRadius, uint32_t radialSegments, uint32_t tubularSegments)
    {
        return CreateTorus(majorRadius, tubeRadius, radialSegments, tubularSegments, true /* inXZ */);
    }


    Ref<Mesh> Mesh::CreateSphere(float radius, uint32_t rings, uint32_t sectors) {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        float const R = 1.0f / (float)(rings - 1);
        float const S = 1.0f / (float)(sectors - 1);

        for (uint32_t r = 0; r < rings; ++r) {
            float theta = (float)r * 3.14159265358979323846f * R;
            float sinTheta = std::sin(theta);
            float cosTheta = std::cos(theta);

            for (uint32_t s = 0; s < sectors; ++s) {
                float phi = (float)s * 2.0f * 3.14159265358979323846f * S;
                float sinPhi = std::sin(phi);
                float cosPhi = std::cos(phi);

                float x = cosPhi * sinTheta;
                float y = cosTheta;
                float z = sinPhi * sinTheta;

                Vertex vert;
                vert.Position = glm::vec3(x * radius, y * radius, z * radius);
                vert.Normal = glm::vec3(x, y, z);
                vert.TexCoord = glm::vec2((float)s * S, (float)r * R);

                vert.Tangent = (std::abs(sinTheta) > 1e-5f) ? glm::normalize(glm::vec3(-sinPhi, 0.0f, cosPhi)) : glm::vec3(1.0f, 0.0f, 0.0f);
                vert.Bitangent = glm::cross(vert.Normal, vert.Tangent);

                for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                    vert.BoneIDs[slot] = -1;
                    vert.BoneWeights[slot] = 0.0f;
                }

                vertices.push_back(vert);
            }
        }

        for (uint32_t r = 0; r < rings - 1; ++r) {
            for (uint32_t s = 0; s < sectors - 1; ++s) {
                uint32_t i0 = r * sectors + s;
                uint32_t i1 = r * sectors + (s + 1);
                uint32_t i2 = (r + 1) * sectors + (s + 1);
                uint32_t i3 = (r + 1) * sectors + s;

                indices.push_back(i0);
                indices.push_back(i1);
                indices.push_back(i2);

                indices.push_back(i0);
                indices.push_back(i2);
                indices.push_back(i3);
            }
        }

        auto mesh = CreateRef<Mesh>(vertices, indices);
        mesh->Handle = AssetHandle();
        return mesh;
    }

    Ref<Mesh> Mesh::CreateCamera()
    {
        std::vector<Vertex> vertices;
        std::vector<uint32_t> indices;

        auto addBox = [&](const glm::vec3& minPt, const glm::vec3& maxPt) {
            glm::vec3 c[8] = {
                { minPt.x, minPt.y, maxPt.z }, // 0
                { maxPt.x, minPt.y, maxPt.z }, // 1
                { maxPt.x, maxPt.y, maxPt.z }, // 2
                { minPt.x, maxPt.y, maxPt.z }, // 3
                { maxPt.x, minPt.y, minPt.z }, // 4
                { minPt.x, minPt.y, minPt.z }, // 5
                { minPt.x, maxPt.y, minPt.z }, // 6
                { maxPt.x, maxPt.y, minPt.z }  // 7
            };

            struct FaceDef { int i0, i1, i2, i3; glm::vec3 n; };
            FaceDef faces[6] = {
                { 0, 1, 2, 3, { 0,  0,  1} },
                { 4, 5, 6, 7, { 0,  0, -1} },
                { 5, 0, 3, 6, {-1,  0,  0} },
                { 1, 4, 7, 2, { 1,  0,  0} },
                { 3, 2, 7, 6, { 0,  1,  0} },
                { 5, 4, 1, 0, { 0, -1,  0} }
            };

            for (int f = 0; f < 6; f++) {
                uint32_t fStart = (uint32_t)vertices.size();
                glm::vec3 n = faces[f].n;
                glm::vec3 t = (std::abs(n.y) > 0.9f) ? glm::vec3(1, 0, 0) : glm::normalize(glm::cross(glm::vec3(0, 1, 0), n));
                glm::vec3 bt = glm::cross(n, t);

                int idxs[4] = { faces[f].i0, faces[f].i1, faces[f].i2, faces[f].i3 };
                glm::vec2 uvs[4] = { {0, 0}, {1, 0}, {1, 1}, {0, 1} };
                for (int v = 0; v < 4; v++) {
                    Vertex vert;
                    vert.Position = c[idxs[v]];
                    vert.Normal = n;
                    vert.TexCoord = uvs[v];
                    vert.Tangent = t;
                    vert.Bitangent = bt;
                    for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                        vert.BoneIDs[slot] = -1;
                        vert.BoneWeights[slot] = 0.0f;
                    }
                    vertices.push_back(vert);
                }

                indices.push_back(fStart + 0);
                indices.push_back(fStart + 1);
                indices.push_back(fStart + 2);
                indices.push_back(fStart + 2);
                indices.push_back(fStart + 3);
                indices.push_back(fStart + 0);
            }
        };

        // 1. Camera Body Box
        addBox(glm::vec3(-0.16f, -0.12f, -0.15f), glm::vec3(0.16f, 0.12f, 0.20f));

        // 2. Viewfinder Top Box
        addBox(glm::vec3(-0.08f, 0.12f, -0.05f), glm::vec3(0.08f, 0.20f, 0.15f));

        // 3. Lens Cylinder (along -Z from z = -0.15f to z = -0.32f, radius = 0.10f)
        uint32_t segs = 16;
        float r = 0.10f;
        float zNear = -0.15f;
        float zFar = -0.32f;
        uint32_t cylStart = (uint32_t)vertices.size();

        for (uint32_t i = 0; i <= segs; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segs);
            float ca = std::cos(angle);
            float sa = std::sin(angle);
            glm::vec3 n(ca, sa, 0.0f);
            glm::vec3 t(-sa, ca, 0.0f);
            glm::vec3 bt(0.0f, 0.0f, -1.0f);

            Vertex v0;
            v0.Position = glm::vec3(r * ca, r * sa, zNear);
            v0.Normal = n; v0.Tangent = t; v0.Bitangent = bt;
            v0.TexCoord = glm::vec2((float)i / segs, 0.0f);
            for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                v0.BoneIDs[slot] = -1;
                v0.BoneWeights[slot] = 0.0f;
            }
            vertices.push_back(v0);

            Vertex v1;
            v1.Position = glm::vec3(r * ca, r * sa, zFar);
            v1.Normal = n; v1.Tangent = t; v1.Bitangent = bt;
            v1.TexCoord = glm::vec2((float)i / segs, 1.0f);
            for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                v1.BoneIDs[slot] = -1;
                v1.BoneWeights[slot] = 0.0f;
            }
            vertices.push_back(v1);
        }

        for (uint32_t i = 0; i < segs; ++i) {
            uint32_t i0 = cylStart + i * 2;
            uint32_t i1 = cylStart + i * 2 + 1;
            uint32_t i2 = cylStart + (i + 1) * 2 + 1;
            uint32_t i3 = cylStart + (i + 1) * 2;

            indices.push_back(i0); indices.push_back(i1); indices.push_back(i2);
            indices.push_back(i2); indices.push_back(i3); indices.push_back(i0);
        }

        // Lens Front Cap (facing -Z at zFar)
        uint32_t capCenter = (uint32_t)vertices.size();
        Vertex vCenter;
        vCenter.Position = glm::vec3(0.0f, 0.0f, zFar);
        vCenter.Normal = glm::vec3(0.0f, 0.0f, -1.0f);
        vCenter.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
        vCenter.Bitangent = glm::vec3(0.0f, 1.0f, 0.0f);
        vCenter.TexCoord = glm::vec2(0.5f, 0.5f);
        for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
            vCenter.BoneIDs[slot] = -1;
            vCenter.BoneWeights[slot] = 0.0f;
        }
        vertices.push_back(vCenter);

        uint32_t rimStart = (uint32_t)vertices.size();
        for (uint32_t i = 0; i <= segs; ++i) {
            float angle = (float)i * (2.0f * 3.14159265f / (float)segs);
            Vertex vRim;
            vRim.Position = glm::vec3(r * std::cos(angle), r * std::sin(angle), zFar);
            vRim.Normal = glm::vec3(0.0f, 0.0f, -1.0f);
            vRim.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            vRim.Bitangent = glm::vec3(0.0f, 1.0f, 0.0f);
            vRim.TexCoord = glm::vec2(0.5f + 0.5f * std::cos(angle), 0.5f + 0.5f * std::sin(angle));
            for (int slot = 0; slot < MAX_BONE_INFLUENCE; slot++) {
                vRim.BoneIDs[slot] = -1;
                vRim.BoneWeights[slot] = 0.0f;
            }
            vertices.push_back(vRim);
        }

        for (uint32_t i = 0; i < segs; ++i) {
            indices.push_back(capCenter);
            indices.push_back(rimStart + i + 1);
            indices.push_back(rimStart + i);
        }

        auto mesh = CreateRef<Mesh>(vertices, indices);
        mesh->Handle = AssetHandle();
        return mesh;
    }

}
