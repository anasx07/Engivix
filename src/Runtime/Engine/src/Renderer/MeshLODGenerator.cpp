#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"

#include <filesystem>
#include <fstream>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>

namespace Engivix {

    struct QuadricMatrix {
        std::array<double, 10> q{}; // Symmetric 4x4: 0:00, 1:01, 2:02, 3:03, 4:11, 5:12, 6:13, 7:22, 8:23, 9:33

        void AddPlane(double a, double b, double c, double d) {
            q[0] += a * a;  q[1] += a * b;  q[2] += a * c;  q[3] += a * d;
            q[4] += b * b;  q[5] += b * c;  q[6] += b * d;
            q[7] += c * c;  q[8] += c * d;
            q[9] += d * d;
        }

        QuadricMatrix& operator+=(const QuadricMatrix& other) {
            for (int i = 0; i < 10; ++i) q[i] += other.q[i];
            return *this;
        }

        double Evaluate(double x, double y, double z) const {
            return q[0] * x * x + 2.0 * q[1] * x * y + 2.0 * q[2] * x * z + 2.0 * q[3] * x
                 + q[4] * y * y + 2.0 * q[5] * y * z + 2.0 * q[6] * y
                 + q[7] * z * z + 2.0 * q[8] * z
                 + q[9];
        }
    };

    struct EdgeCandidate {
        uint32_t u = 0;
        uint32_t v = 0;
        double cost = 0.0;
        glm::vec3 targetPos{ 0.0f };

        bool operator>(const EdgeCandidate& other) const {
            return cost > other.cost;
        }
    };

    LODResult MeshLODGenerator::Decimate(const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices, float targetRatio) {
        LODResult result;
        result.OriginalTriangleCount = indices.size() / 3;

        if (vertices.empty() || indices.size() < 3 || !std::isfinite(targetRatio) || targetRatio >= 1.0f) {
            result.Vertices = vertices;
            result.Indices = indices;
            result.ResultTriangleCount = result.OriginalTriangleCount;
            return result;
        }
        targetRatio = std::clamp(targetRatio, 0.0f, 1.0f);

        size_t totalTris = indices.size() / 3;
        size_t targetTris = std::max(size_t(1), static_cast<size_t>(std::round(totalTris * targetRatio)));
        if (targetTris >= totalTris) {
            result.Vertices = vertices;
            result.Indices = indices;
            result.ResultTriangleCount = totalTris;
            return result;
        }

        size_t numVerts = vertices.size();
        std::vector<QuadricMatrix> quadrics(numVerts);
        std::vector<Vertex> currVertices = vertices;

        // 1. Calculate fundamental quadrics from original triangles
        for (size_t t = 0; t < totalTris; ++t) {
            uint32_t i0 = indices[t * 3];
            uint32_t i1 = indices[t * 3 + 1];
            uint32_t i2 = indices[t * 3 + 2];

            if (i0 >= numVerts || i1 >= numVerts || i2 >= numVerts) continue;

            const glm::vec3& p0 = vertices[i0].Position;
            const glm::vec3& p1 = vertices[i1].Position;
            const glm::vec3& p2 = vertices[i2].Position;

            glm::vec3 normal = glm::cross(p1 - p0, p2 - p0);
            float len = glm::length(normal);
            if (len > 1e-8f) {
                normal /= len;
                double d = -glm::dot(normal, p0);
                quadrics[i0].AddPlane(normal.x, normal.y, normal.z, d);
                quadrics[i1].AddPlane(normal.x, normal.y, normal.z, d);
                quadrics[i2].AddPlane(normal.x, normal.y, normal.z, d);
            }
        }

        // 2. Build unique edges and candidate collapse targets
        auto EdgeKey = [](uint32_t a, uint32_t b) -> uint64_t {
            if (a > b) std::swap(a, b);
            return (static_cast<uint64_t>(a) << 32) | static_cast<uint64_t>(b);
        };

        std::unordered_set<uint64_t> seenEdges;
        std::priority_queue<EdgeCandidate, std::vector<EdgeCandidate>, std::greater<EdgeCandidate>> edgeQueue;

        for (size_t t = 0; t < totalTris; ++t) {
            const std::array<uint32_t, 3> tri{ indices[t * 3], indices[t * 3 + 1], indices[t * 3 + 2] };
            for (int e = 0; e < 3; ++e) {
                uint32_t u = tri[e];
                uint32_t v = tri[(e + 1) % 3];
                if (u == v || u >= numVerts || v >= numVerts) continue;
                uint64_t key = EdgeKey(u, v);
                if (seenEdges.insert(key).second) {
                    QuadricMatrix Q = quadrics[u];
                    Q += quadrics[v];

                    glm::vec3 pu = currVertices[u].Position;
                    glm::vec3 pv = currVertices[v].Position;
                    glm::vec3 pmid = (pu + pv) * 0.5f;

                    double eu = Q.Evaluate(pu.x, pu.y, pu.z);
                    double ev = Q.Evaluate(pv.x, pv.y, pv.z);
                    double em = Q.Evaluate(pmid.x, pmid.y, pmid.z);

                    double minCost = eu;
                    glm::vec3 bestPos = pu;
                    if (ev < minCost) { minCost = ev; bestPos = pv; }
                    if (em < minCost) { minCost = em; bestPos = pmid; }

                    edgeQueue.push({ u, v, minCost, bestPos });
                }
            }
        }

        // 3. Union-Find Disjoint Set
        std::vector<uint32_t> parent(numVerts);
        for (uint32_t i = 0; i < numVerts; ++i) parent[i] = i;

        auto Find = [&](auto& self, uint32_t i) -> uint32_t {
            if (parent[i] == i) return i;
            return parent[i] = self(self, parent[i]);
        };

        // Track active triangles and incident triangles per vertex
        size_t activeTris = totalTris;
        std::vector<uint32_t> workingIndices = indices;
        std::vector<bool> triAlive(totalTris, true);

        // Build vertex to incident triangles adjacency list
        std::vector<std::vector<uint32_t>> vertTris(numVerts);
        for (size_t t = 0; t < totalTris; ++t) {
            uint32_t i0 = indices[t * 3];
            uint32_t i1 = indices[t * 3 + 1];
            uint32_t i2 = indices[t * 3 + 2];
            if (i0 < numVerts) vertTris[i0].push_back(static_cast<uint32_t>(t));
            if (i1 < numVerts) vertTris[i1].push_back(static_cast<uint32_t>(t));
            if (i2 < numVerts) vertTris[i2].push_back(static_cast<uint32_t>(t));
        }

        // Inverted triangle check helper (O(valence) fast check: only checks incident triangles to uRoot and vRoot)
        auto CheckNormalInversion = [&](uint32_t uRoot, uint32_t vRoot, const glm::vec3& newPos) -> bool {
            auto checkList = [&](const std::vector<uint32_t>& tList) -> bool {
                for (uint32_t t : tList) {
                    if (!triAlive[t]) continue;
                    uint32_t i0 = Find(Find, workingIndices[t * 3]);
                    uint32_t i1 = Find(Find, workingIndices[t * 3 + 1]);
                    uint32_t i2 = Find(Find, workingIndices[t * 3 + 2]);

                    if (i0 == i1 || i1 == i2 || i0 == i2) {
                        continue; // Already or will be degenerate
                    }

                    int matchCount = (i0 == uRoot || i0 == vRoot) + (i1 == uRoot || i1 == vRoot) + (i2 == uRoot || i2 == vRoot);
                    if (matchCount == 1) {
                        glm::vec3 p0 = (i0 == uRoot || i0 == vRoot) ? newPos : currVertices[i0].Position;
                        glm::vec3 p1 = (i1 == uRoot || i1 == vRoot) ? newPos : currVertices[i1].Position;
                        glm::vec3 p2 = (i2 == uRoot || i2 == vRoot) ? newPos : currVertices[i2].Position;

                        glm::vec3 nNew = glm::cross(p1 - p0, p2 - p0);
                        float lenNew = glm::length(nNew);

                        glm::vec3 orig0 = currVertices[i0].Position;
                        glm::vec3 orig1 = currVertices[i1].Position;
                        glm::vec3 orig2 = currVertices[i2].Position;
                        glm::vec3 nOrig = glm::cross(orig1 - orig0, orig2 - orig0);
                        float lenOrig = glm::length(nOrig);
                        // Scale-relative degeneracy guard (works for both cm-scaled cars and km terrains)
                        if (lenOrig > 1e-12f && lenNew < lenOrig * 1e-3f) return true;
                        if (lenOrig > 1e-12f && lenNew > 1e-12f && glm::dot(nNew / lenNew, nOrig / lenOrig) < -0.15f) {
                            return true; // Strongly flipped normal
                        }
                    }
                }
                return false;
            };

            if (checkList(vertTris[uRoot])) return true;
            if (checkList(vertTris[vRoot])) return true;
            return false;
        };

        // 4. Multi-pass Progressive Edge Collapses (rebuilds fresh candidates if queue drains before targetTris)
        auto rebuildEdgeQueue = [&]() {
            seenEdges.clear();
            edgeQueue = std::priority_queue<EdgeCandidate, std::vector<EdgeCandidate>, std::greater<EdgeCandidate>>();
            for (size_t t = 0; t < totalTris; ++t) {
                if (!triAlive[t]) continue;
                const uint32_t i0 = Find(Find, workingIndices[t * 3]);
                const uint32_t i1 = Find(Find, workingIndices[t * 3 + 1]);
                const uint32_t i2 = Find(Find, workingIndices[t * 3 + 2]);
                if (i0 == i1 || i1 == i2 || i0 == i2) continue;
                const std::array<uint32_t, 3> tri{ i0, i1, i2 };
                for (int e = 0; e < 3; ++e) {
                    uint32_t u = tri[e];
                    uint32_t v = tri[(e + 1) % 3];
                    if (u == v || u >= numVerts || v >= numVerts) continue;
                    if (seenEdges.insert(EdgeKey(u, v)).second) {
                        QuadricMatrix Q = quadrics[u];
                        Q += quadrics[v];
                        glm::vec3 pu = currVertices[u].Position;
                        glm::vec3 pv = currVertices[v].Position;
                        glm::vec3 pmid = (pu + pv) * 0.5f;
                        double eu = Q.Evaluate(pu.x, pu.y, pu.z);
                        double ev = Q.Evaluate(pv.x, pv.y, pv.z);
                        double em = Q.Evaluate(pmid.x, pmid.y, pmid.z);
                        double minCost = eu;
                        glm::vec3 bestPos = pu;
                        if (ev < minCost) { minCost = ev; bestPos = pv; }
                        if (em < minCost) { minCost = em; bestPos = pmid; }
                        edgeQueue.push({ u, v, minCost, bestPos });
                    }
                }
            }
        };

        constexpr int kMaxPasses = 6;
        for (int pass = 0; pass < kMaxPasses && activeTris > targetTris; ++pass) {
            if (pass > 0) {
                rebuildEdgeQueue();
            }
            size_t trisBeforePass = activeTris;

            while (!edgeQueue.empty() && activeTris > targetTris) {
                EdgeCandidate top = edgeQueue.top();
                edgeQueue.pop();

                uint32_t ru = Find(Find, top.u);
                uint32_t rv = Find(Find, top.v);

                if (ru == rv) continue; // Already merged

                // Always evaluate collapse candidate against current live positions on retry passes
                glm::vec3 targetPos = top.targetPos;
                if (pass > 0) {
                    glm::vec3 pu = currVertices[ru].Position;
                    glm::vec3 pv = currVertices[rv].Position;
                    targetPos = (pu + pv) * 0.5f;
                }

                // Avoid flipping triangles
                if (CheckNormalInversion(ru, rv, targetPos)) {
                    // Fallback: try collapsing rv onto ru without moving ru
                    if (!CheckNormalInversion(ru, rv, currVertices[ru].Position)) {
                        targetPos = currVertices[ru].Position;
                    } else if (!CheckNormalInversion(ru, rv, currVertices[rv].Position)) {
                        targetPos = currVertices[rv].Position;
                    } else {
                        continue;
                    }
                }

                // Perform collapse: merge rv into ru
                parent[rv] = ru;
                currVertices[ru].Position = targetPos;

                // Blend attributes
                glm::vec3 blendedNorm = currVertices[ru].Normal + currVertices[rv].Normal;
                if (glm::length(blendedNorm) > 1e-5f) {
                    currVertices[ru].Normal = glm::normalize(blendedNorm);
                }
                currVertices[ru].TexCoord = (currVertices[ru].TexCoord + currVertices[rv].TexCoord) * 0.5f;
                currVertices[ru].Tangent  = (currVertices[ru].Tangent  + currVertices[rv].Tangent)  * 0.5f;
                currVertices[ru].Bitangent= (currVertices[ru].Bitangent+ currVertices[rv].Bitangent)* 0.5f;

                quadrics[ru] += quadrics[rv];

                // Update incident triangles: mark newly degenerated triangles dead in O(1)
                auto processDegenerate = [&](const std::vector<uint32_t>& tList) {
                    for (uint32_t t : tList) {
                        if (!triAlive[t]) continue;
                        uint32_t i0 = Find(Find, workingIndices[t * 3]);
                        uint32_t i1 = Find(Find, workingIndices[t * 3 + 1]);
                        uint32_t i2 = Find(Find, workingIndices[t * 3 + 2]);
                        if (i0 == i1 || i1 == i2 || i0 == i2) {
                            triAlive[t] = false;
                            if (activeTris > 0) activeTris--;
                        }
                    }
                };

                processDegenerate(vertTris[ru]);
                processDegenerate(vertTris[rv]);

                // Merge incident living triangles from rv into ru
                std::vector<uint32_t> merged;
                merged.reserve(vertTris[ru].size() + vertTris[rv].size());
                for (uint32_t t : vertTris[ru]) {
                    if (triAlive[t]) merged.push_back(t);
                }
                for (uint32_t t : vertTris[rv]) {
                    if (triAlive[t]) merged.push_back(t);
                }
                vertTris[ru] = std::move(merged);
                vertTris[rv].clear();
            }

            if (activeTris == trisBeforePass) {
                break; // Converged — no more safe collapses possible
            }
        }

        // 5. Build final decimated mesh
        std::unordered_map<uint32_t, uint32_t> oldToNew;
        for (size_t t = 0; t < totalTris; ++t) {
            if (!triAlive[t]) continue;
            uint32_t i0 = Find(Find, workingIndices[t * 3]);
            uint32_t i1 = Find(Find, workingIndices[t * 3 + 1]);
            uint32_t i2 = Find(Find, workingIndices[t * 3 + 2]);

            if (i0 != i1 && i1 != i2 && i0 != i2) {
                uint32_t tri[3] = { i0, i1, i2 };
                for (int k = 0; k < 3; ++k) {
                    auto it = oldToNew.find(tri[k]);
                    if (it == oldToNew.end()) {
                        uint32_t newIdx = static_cast<uint32_t>(result.Vertices.size());
                        oldToNew[tri[k]] = newIdx;
                        result.Vertices.push_back(currVertices[tri[k]]);
                        result.Indices.push_back(newIdx);
                    } else {
                        result.Indices.push_back(it->second);
                    }
                }
            }
        }

        // If decimation reduced too aggressively or produced degenerate buffer, fallback safely
        if (result.Indices.empty() || result.Vertices.empty()) {
            result.Vertices = vertices;
            result.Indices = indices;
        }

        result.ResultTriangleCount = result.Indices.size() / 3;
        return result;
    }

    bool MeshLODGenerator::ExportToObj(const std::string& outputPath, const std::vector<Vertex>& vertices, const std::vector<uint32_t>& indices) {
        std::filesystem::path p(outputPath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        std::ofstream out(outputPath, std::ios::binary);
        if (!out.is_open()) {
            ENG_CORE_ERROR("MeshLODGenerator: Failed to open file for export: {}", outputPath);
            return false;
        }

        // Batch formatting into a single memory buffer before writing once to disk (avoids slow locale ostream calls)
        std::string buffer;
        buffer.reserve(vertices.size() * 96 + (indices.size() / 3) * 40 + 256);

        char lineBuf[256];
        int hdrLen = std::snprintf(lineBuf, sizeof(lineBuf),
            "# Engivix Auto-Generated LOD Mesh\n# Vertices: %zu\n# Triangles: %zu\n\n",
            vertices.size(), indices.size() / 3);
        if (hdrLen > 0) buffer.append(lineBuf, static_cast<size_t>(hdrLen));

        for (const auto& v : vertices) {
            int n = std::snprintf(lineBuf, sizeof(lineBuf), "v %.6g %.6g %.6g\n", v.Position.x, v.Position.y, v.Position.z);
            if (n > 0) buffer.append(lineBuf, static_cast<size_t>(n));
        }
        for (const auto& v : vertices) {
            int n = std::snprintf(lineBuf, sizeof(lineBuf), "vt %.6g %.6g\n", v.TexCoord.x, v.TexCoord.y);
            if (n > 0) buffer.append(lineBuf, static_cast<size_t>(n));
        }
        for (const auto& v : vertices) {
            int n = std::snprintf(lineBuf, sizeof(lineBuf), "vn %.6g %.6g %.6g\n", v.Normal.x, v.Normal.y, v.Normal.z);
            if (n > 0) buffer.append(lineBuf, static_cast<size_t>(n));
        }
        for (size_t i = 0; i + 2 < indices.size(); i += 3) {
            uint32_t i0 = indices[i] + 1;
            uint32_t i1 = indices[i + 1] + 1;
            uint32_t i2 = indices[i + 2] + 1;
            int n = std::snprintf(lineBuf, sizeof(lineBuf), "f %u/%u/%u %u/%u/%u %u/%u/%u\n", i0, i0, i0, i1, i1, i1, i2, i2, i2);
            if (n > 0) buffer.append(lineBuf, static_cast<size_t>(n));
        }

        out.write(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        out.close();
        return true;
    }

    bool MeshLODGenerator::GenerateLODFiles(const std::string& sourceMeshPath,
                                           std::vector<AssetHandle>& outLODHandles,
                                           std::vector<float>& outLODDistances,
                                           const std::vector<float>& ratios,
                                           const std::vector<float>& distances,
                                           LODProgressCallback progressCb,
                                           BoundingSphere* outBaseBounds) {
        outLODHandles.clear();
        outLODDistances.clear();

        std::vector<Vertex> baseVertices;
        std::vector<uint32_t> baseIndices;

        if (!Mesh::LoadFromFile(sourceMeshPath, baseVertices, baseIndices) || baseVertices.empty()) {
            ENG_CORE_WARN("MeshLODGenerator: Failed to load source mesh for LOD generation: {}", sourceMeshPath);
            return false;
        }

        if (outBaseBounds) {
            glm::vec3 minPt(std::numeric_limits<float>::max());
            glm::vec3 maxPt(-std::numeric_limits<float>::max());
            for (const auto& v : baseVertices) {
                minPt = glm::min(minPt, v.Position);
                maxPt = glm::max(maxPt, v.Position);
            }
            outBaseBounds->Min = minPt;
            outBaseBounds->Max = maxPt;
            outBaseBounds->Center = (minPt + maxPt) * 0.5f;
            outBaseBounds->Radius = glm::length(maxPt - outBaseBounds->Center);
        }

        // LOD0 is the source mesh itself
        AssetHandle lod0 = AssetManager::ImportAsset(sourceMeshPath);
        outLODHandles.push_back(lod0);

        std::filesystem::path srcP(sourceMeshPath);
        std::filesystem::path parentDir = srcP.has_parent_path() ? srcP.parent_path() : std::filesystem::current_path();
        std::string stem = srcP.stem().string();

        for (size_t i = 0; i < ratios.size(); ++i) {
            float ratio = ratios[i];
            int lodLevel = static_cast<int>(i + 1);

            if (progressCb) {
                float frac = static_cast<float>(i) / static_cast<float>(ratios.size());
                progressCb(lodLevel, static_cast<int>(ratios.size()), frac);
            }

            LODResult decimated = Decimate(baseVertices, baseIndices, ratio);

            std::string lodFilename = stem + "_LOD" + std::to_string(lodLevel) + ".obj";
            std::filesystem::path lodPath = parentDir / lodFilename;
            std::string lodPathStr = lodPath.generic_string();

            if (ExportToObj(lodPathStr, decimated.Vertices, decimated.Indices)) {
                AssetHandle lodHandle = AssetManager::ImportAsset(lodPathStr);
                outLODHandles.push_back(lodHandle);

                float dist = (i < distances.size()) ? distances[i] : (15.0f * (i + 1));
                outLODDistances.push_back(dist);

                ENG_CORE_INFO("MeshLODGenerator: Generated LOD{} for '{}' -> '{}' ({} tris -> {} tris)",
                              lodLevel, stem, lodFilename, baseIndices.size() / 3, decimated.ResultTriangleCount);
            }
        }

        if (progressCb) {
            progressCb(static_cast<int>(ratios.size()), static_cast<int>(ratios.size()), 1.0f);
        }

        return outLODHandles.size() > 1;
    }

}
