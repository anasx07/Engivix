#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Renderer/Mesh.h"
#include <vector>
#include <string>
#include <functional>

namespace Engivix {

    using LODProgressCallback = std::function<void(int currentLOD, int totalLODs, float progressFraction)>;

    struct LODResult {
        std::vector<Vertex> Vertices;
        std::vector<uint32_t> Indices;
        size_t OriginalTriangleCount = 0;
        size_t ResultTriangleCount = 0;
    };

    class ENGIVIX_API MeshLODGenerator {
    public:
        /**
         * Decimates vertices and indices using Quadric Error Metric (QEM) edge collapse.
         * targetRatio: e.g. 0.5f for 50%, 0.2f for 20%.
         */
        static LODResult Decimate(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, float targetRatio);

        /**
         * Exports vertices and indices to a standard Wavefront .obj file.
         */
        static bool ExportToObj(const std::string& outputPath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices);

        /**
         * Automatically generates LOD files (LOD1 at 50%, LOD2 at 20%) for a given mesh asset path on disk.
         * Writes files as <stem>_LOD1.obj, <stem>_LOD2.obj and imports them into AssetManager.
         * Populates outLODHandles with [LOD0, LOD1, LOD2] and outLODDistances with threshold distances.
         */
        static bool GenerateLODFiles(const std::string& sourceMeshPath,
                                     std::vector<AssetHandle>& outLODHandles,
                                     std::vector<float>& outLODDistances,
                                     const std::vector<float>& ratios = { 0.5f, 0.2f },
                                     const std::vector<float>& distances = { 15.0f, 35.0f },
                                     LODProgressCallback progressCb = nullptr,
                                     BoundingSphere* outBaseBounds = nullptr);
    };

}
