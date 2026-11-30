#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/Mesh.h"
#include <vector>
#include <glm/glm.hpp>

namespace Engivix {

    struct Meshlet {
        uint32_t VertexOffset = 0;    // Offset into global meshlet vertex array
        uint32_t VertexCount = 0;     // Number of vertices (<= 64)
        uint32_t TriangleOffset = 0;  // Offset into global meshlet triangle array (in indices)
        uint32_t TriangleCount = 0;   // Number of triangles (<= 128)

        // Cluster Bounding Volume
        glm::vec3 BoundingCenter = { 0.0f, 0.0f, 0.0f };
        float BoundingRadius = 1.0f;
        glm::vec3 BoundingBoxMin = { -0.5f, -0.5f, -0.5f };
        glm::vec3 BoundingBoxMax = {  0.5f,  0.5f,  0.5f };

        // Cluster Normal Cone for backface culling
        glm::vec3 ConeApex = { 0.0f, 0.0f, 0.0f };
        glm::vec3 ConeAxis = { 0.0f, 1.0f, 0.0f };
        float ConeCutoff = 0.0f;      // -sin(max_angle_from_axis)

        // Cluster LOD metrics
        uint32_t LODLevel = 0;        // 0 = finest resolution
        float LODError = 0.0f;        // Geometric deviation in object space
        float MinDistance = 0.0f;     // Valid distance range for continuous LOD
        float MaxDistance = 10000.0f;
    };

    struct alignas(16) MeshletGPU {
        glm::vec4 BoundingCenterRadius; // xyz = center, w = radius
        glm::vec4 BoundingBoxMin;       // xyz = min, w = LODError
        glm::vec4 BoundingBoxMax;       // xyz = max, w = (float)LODLevel
        glm::vec4 ConeApexAndCutoff;    // xyz = apex, w = cone cutoff (-sin(max_angle))
        glm::vec4 ConeAxis;             // xyz = axis, w = padding
        uint32_t VertexOffset = 0;
        uint32_t VertexCount = 0;
        uint32_t TriangleOffset = 0;
        uint32_t TriangleCount = 0;
        uint32_t InstanceID = 0;
        uint32_t MaterialID = 0;
        float MinDistance = 0.0f;
        float MaxDistance = 10000.0f;
    };

    class ENGIVIX_API MeshletBuilder {
    public:
        static constexpr uint32_t MAX_VERTICES = 64;
        static constexpr uint32_t MAX_TRIANGLES = 128;

        // Partition mesh into localized meshlets with local vertex and triangle packing
        static std::vector<Meshlet> BuildMeshlets(
            const std::vector<Vertex>& vertices,
            const std::vector<uint32_t>& indices,
            std::vector<uint32_t>& outMeshletVertices,
            std::vector<uint8_t>& outMeshletTriangles,
            uint32_t maxVertices = MAX_VERTICES,
            uint32_t maxTriangles = MAX_TRIANGLES
        );

        // Compute conservative bounding sphere, AABB, and normal cone for backface culling
        static void ComputeBoundsAndNormalCone(
            const std::vector<Vertex>& vertices,
            const std::vector<uint32_t>& indices,
            uint32_t triangleOffset,
            uint32_t triangleCount,
            Meshlet& inOutMeshlet
        );

        // Generate hierarchical cluster LODs
        static std::vector<Meshlet> GenerateClusterLODs(
            const std::vector<Meshlet>& baseMeshlets,
            const std::vector<Vertex>& vertices,
            uint32_t maxLODLevels = 4,
            float baseDistance = 30.0f
        );

        // CPU evaluation for cluster backface cone culling
        static bool IsConeBackfacing(
            const glm::vec3& coneApex,
            const glm::vec3& coneAxis,
            float coneCutoff,
            const glm::vec3& cameraPos
        );
    };

}
