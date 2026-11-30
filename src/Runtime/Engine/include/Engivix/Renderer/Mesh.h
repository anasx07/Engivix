#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include <vector>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <string>

namespace Engivix {

    #define MAX_BONE_INFLUENCE 4

    struct Vertex {
        glm::vec3 Position;
        glm::vec3 Normal;
        glm::vec2 TexCoord;
        glm::vec3 Tangent;
        glm::vec3 Bitangent;

        // Skeletal animation attributes
        int BoneIDs[MAX_BONE_INFLUENCE] = { -1, -1, -1, -1 };
        float BoneWeights[MAX_BONE_INFLUENCE] = { 0.0f, 0.0f, 0.0f, 0.0f };
    };

    struct BoundingSphere {
        glm::vec3 Center = {0.0f, 0.0f, 0.0f};
        float Radius = 1.0f;
        glm::vec3 Min = {-0.5f, -0.5f, -0.5f};
        glm::vec3 Max = { 0.5f,  0.5f,  0.5f};
    };

    struct Submesh {
        uint32_t BaseVertex = 0;
        uint32_t BaseIndex = 0;
        uint32_t IndexCount = 0;
        uint32_t MaterialIndex = 0;
        BoundingSphere Bounds;
        std::string Name;
    };

    struct ExtractedMaterialInfo {
        uint32_t MaterialIndex = 0;
        std::string Name;
        std::string AlbedoTexture;
        std::string NormalTexture;
        std::string RoughnessTexture;
        std::string MetallicTexture;
        std::string AOTexture;
        std::string EmissiveTexture;
        glm::vec4 BaseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        glm::vec3 EmissiveColor = { 0.0f, 0.0f, 0.0f };
        float Metallic = 0.0f;
        float Roughness = 0.5f;
        bool AlphaMasked = false;
        bool Translucent = false;
        float AlphaCutoff = 0.5f;
        bool DoubleSided = false;
    };

    enum class EAxisConversion {
        Auto = 0,     // Keep authored file/Assimp node coordinate system
        ZUpToYUp,     // Rotate -90 deg around X (Blender Z-Up -> Engine Y-Up)
        Plus90X,      // Rotate +90 deg around X
        FlipY180      // Rotate 180 deg around Y
    };

    struct ExtractedMeshNode {
        std::string Name;
        int ParentIndex = -1;
        glm::vec3 LocalTranslation{ 0.0f };
        glm::quat LocalRotation{ 1.0f, 0.0f, 0.0f, 0.0f };
        glm::vec3 LocalScale{ 1.0f };
        int UniqueMeshIndex = -1; // -1 for pure transform/group nodes
    };

    struct ExtractedUniqueMesh {
        std::string Name;
        std::vector<Vertex> Vertices;
        std::vector<uint32_t> Indices;
        std::vector<Submesh> Submeshes;
        std::vector<uint32_t> MaterialIndices; // Per local submesh slot -> Assimp scene material index
        BoundingSphere Bounds;
    };

    struct ExtractedSceneHierarchy {
        std::vector<ExtractedUniqueMesh> UniqueMeshes;
        std::vector<ExtractedMeshNode> Nodes; // Topological parent-before-child order
    };

    class ENGIVIX_API Mesh : public Asset {
    public:
        Mesh(const std::string& filepath);
        Mesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);
        Mesh(const std::string& filepath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);
        Mesh(const std::string& filepath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<Submesh>& submeshes);
        Mesh(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<Submesh>& submeshes);
        ~Mesh();

        static bool LoadFromFile(const std::string& filepath, std::vector<Vertex>& outVertices, std::vector<uint32_t>& outIndices, std::vector<Submesh>* outSubmeshes = nullptr);
        static bool CookToFile(const std::string& sourcePath, const std::string& cookedPath);
        static bool SaveToExMesh(const std::string& filepath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, const std::vector<Submesh>& submeshes);
        static bool LoadFromExMesh(const std::string& filepath, std::vector<Vertex>& outVertices, std::vector<uint32_t>& outIndices, std::vector<Submesh>* outSubmeshes = nullptr);
        static bool ExtractMaterialsFromFile(const std::string& filepath, std::vector<ExtractedMaterialInfo>& outMaterials, const std::string& embeddedTextureOutDir = "");
        static bool ExtractSceneHierarchy(const std::string& filepath, ExtractedSceneHierarchy& outHierarchy, float scale = 1.0f, bool flipNormals = false, EAxisConversion axisConversion = EAxisConversion::Auto);
        static bool InspectAssetInfo(const std::string& filepath, bool& outHasSkeleton, uint32_t& outBoneCount, uint32_t& outAnimationCount);

        void Draw() const;
        void DrawInstanced(uint32_t instanceCount) const;
        void DrawSubmesh(uint32_t submeshIndex) const;
        void DrawSubmeshInstanced(uint32_t submeshIndex, uint32_t instanceCount) const;

        const std::vector<Submesh>& GetSubmeshes() const { return m_Submeshes; }
        std::vector<Submesh>& GetSubmeshes() { return m_Submeshes; }
        void SetSubmeshes(const std::vector<Submesh>& submeshes) { m_Submeshes = submeshes; }
        const std::string& GetPath() const { return m_Path; }
        const BoundingSphere& GetBounds() const { return m_Bounds; }
        uint32_t GetVAO() const { return m_VAO; }
        uint32_t GetIndexType() const { return m_IndexType; }
        uint32_t GetIndexCount() const {
            if (!m_Indices.empty()) return static_cast<uint32_t>(m_Indices.size());
            return m_IndexCount;
        }
        uint32_t GetVertexCount() const {
            if (!m_Vertices.empty()) return static_cast<uint32_t>(m_Vertices.size());
            if (m_VertexBufferSize > 0) return static_cast<uint32_t>(m_VertexBufferSize / sizeof(Vertex));
            return m_IndexCount > 0 ? (m_IndexCount / 3) : 0;
        }

        const std::vector<Vertex>& GetVertices() const { return m_Vertices; }
        const std::vector<uint32_t>& GetIndices() const { return m_Indices; }

        virtual size_t GetMemoryUsage() const override {
            return sizeof(Mesh) + m_VertexBufferSize + m_IndexBufferSize;
        }

        void SetData(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);

        Ref<Skeleton> GetSkeleton() const { return m_Skeleton; }
        void SetSkeleton(Ref<Skeleton> skeleton) { m_Skeleton = skeleton; }
        bool HasSkeleton() const { return m_Skeleton != nullptr; }

        bool IsInstancedConfigured() const { return m_ConfiguredInstanceVBO != 0; }
        uint32_t GetConfiguredInstanceVBO() const { return m_ConfiguredInstanceVBO; }
        void SetConfiguredInstanceVBO(uint32_t vbo) const { m_ConfiguredInstanceVBO = vbo; }

        static Ref<Mesh> CreateCube();
        static Ref<Mesh> CreateSphere(float radius = 0.5f, uint32_t rings = 32, uint32_t sectors = 32);
        static Ref<Mesh> CreateCone(uint32_t segments = 32, float radius = 0.5f, float height = 1.0f);
        static Ref<Mesh> CreateCylinder(uint32_t segments = 32, float radius = 0.5f, float height = 1.0f);
        static Ref<Mesh> CreateTorus(float majorRadius = 0.35f, float tubeRadius = 0.15f, uint32_t radialSegments = 48, uint32_t tubularSegments = 24, bool inXZ = false);
        static Ref<Mesh> CreateGizmoTorus(float majorRadius = 1.0f, float tubeRadius = 0.035f, uint32_t radialSegments = 48, uint32_t tubularSegments = 16);
        static Ref<Mesh> CreateCamera();

    private:
        std::string m_Path;
        std::vector<Vertex> m_Vertices;
        std::vector<uint32_t> m_Indices;
        uint32_t m_VAO = 0, m_VBO = 0, m_IBO = 0;
        uint32_t m_IndexCount = 0;
        uint32_t m_IndexType = 0x1405; // GL_UNSIGNED_INT
        size_t m_VertexBufferSize = 0;
        size_t m_IndexBufferSize = 0;
        BoundingSphere m_Bounds;
        std::vector<Submesh> m_Submeshes;
        Ref<Skeleton> m_Skeleton;
        std::shared_ptr<bool> m_Alive;
        mutable uint32_t m_ConfiguredInstanceVBO = 0;
    };

}
