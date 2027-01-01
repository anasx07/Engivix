#include "Engivix/Renderer/Meshlet.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace Engivix {

    static constexpr float M_PI_F = 3.14159265358979323846f;

    std::vector<Meshlet> MeshletBuilder::BuildMeshlets(
        const std::vector<Vertex>& vertices,
        const std::vector<uint32_t>& indices,
        std::vector<uint32_t>& outMeshletVertices,
        std::vector<uint8_t>& outMeshletTriangles,
        uint32_t maxVertices,
        uint32_t maxTriangles
    ) {
        std::vector<Meshlet> meshlets;
        if (vertices.empty() || indices.empty() || indices.size() < 3) {
            return meshlets;
        }

        maxVertices = std::clamp(maxVertices, 3u, MAX_VERTICES);
        maxTriangles = std::clamp(maxTriangles, 1u, MAX_TRIANGLES);

        const uint32_t numTriangles = static_cast<uint32_t>(indices.size() / 3);

        // Build vertex-to-triangle adjacency list for cluster locality
        std::vector<std::vector<uint32_t>> vertexTriangles(vertices.size());
        for (uint32_t t = 0; t < numTriangles; ++t) {
            uint32_t i0 = indices[3 * t + 0];
            uint32_t i1 = indices[3 * t + 1];
            uint32_t i2 = indices[3 * t + 2];
            if (i0 < vertices.size()) vertexTriangles[i0].push_back(t);
            if (i1 < vertices.size()) vertexTriangles[i1].push_back(t);
            if (i2 < vertices.size()) vertexTriangles[i2].push_back(t);
        }

        std::vector<uint8_t> triangleAdded(numTriangles, 0);
        uint32_t remainingTriangles = numTriangles;
        uint32_t nextSeedCandidate = 0;

        // Hoisted per-meshlet scratch buffers + generation-stamped queue mask (O(1) reset, zero per-meshlet allocations)
        std::unordered_map<uint32_t, uint8_t> localVertexMap;
        std::vector<uint32_t> localVertices;
        std::vector<uint8_t> localTriangles;
        std::vector<uint32_t> candidateQueue;
        std::vector<uint32_t> inQueueStamp(numTriangles, 0);
        uint32_t currentStamp = 0;

        localVertexMap.reserve(maxVertices);
        localVertices.reserve(maxVertices);
        localTriangles.reserve(static_cast<size_t>(maxTriangles) * 3uz);
        candidateQueue.reserve(static_cast<size_t>(maxTriangles) * 3uz);

        while (remainingTriangles > 0) {
            // Find seed triangle
            while (nextSeedCandidate < numTriangles && triangleAdded[nextSeedCandidate]) {
                nextSeedCandidate++;
            }
            if (nextSeedCandidate >= numTriangles) break;

            uint32_t seedTriangle = nextSeedCandidate;

            Meshlet meshlet;
            meshlet.VertexOffset = static_cast<uint32_t>(outMeshletVertices.size());
            meshlet.TriangleOffset = static_cast<uint32_t>(outMeshletTriangles.size());

            ++currentStamp;
            if (currentStamp == 0) {
                std::fill(inQueueStamp.begin(), inQueueStamp.end(), 0u);
                currentStamp = 1;
            }
            localVertexMap.clear();
            localVertices.clear();
            localTriangles.clear();
            candidateQueue.clear();

            auto addTriangleToCluster = [&](uint32_t t) {
                triangleAdded[t] = 1;
                remainingTriangles--;

                for (int i = 0; i < 3; ++i) {
                    const uint32_t globalV = indices[3 * t + i];
                    if (globalV >= vertices.size()) continue;
                    auto it = localVertexMap.find(globalV);
                    if (it == localVertexMap.end()) {
                        uint8_t localIdx = static_cast<uint8_t>(localVertices.size());
                        localVertexMap[globalV] = localIdx;
                        localVertices.push_back(globalV);
                        localTriangles.push_back(localIdx);
                    } else {
                        localTriangles.push_back(it->second);
                    }
                }

                // Add adjacent triangles sharing vertices to candidate queue
                for (int i = 0; i < 3; ++i) {
                    const uint32_t globalV = indices[3 * t + i];
                    if (globalV < vertexTriangles.size()) {
                        for (uint32_t adjT : vertexTriangles[globalV]) {
                            if (!triangleAdded[adjT] && inQueueStamp[adjT] != currentStamp) {
                                candidateQueue.push_back(adjT);
                                inQueueStamp[adjT] = currentStamp;
                            }
                        }
                    }
                }
            };

            addTriangleToCluster(seedTriangle);

            // Greedily grow cluster using candidate triangles with highest vertex reuse
            while (!candidateQueue.empty() && (localTriangles.size() / 3) < maxTriangles) {
                int bestCandidateIdx = -1;
                int minNewVertices = 4;

                for (size_t c = 0; c < candidateQueue.size(); ++c) {
                    uint32_t cand = candidateQueue[c];
                    if (triangleAdded[cand]) continue;

                    int newVerts = 0;
                    for (int i = 0; i < 3; ++i) {
                        uint32_t gv = indices[3 * cand + i];
                        if (localVertexMap.find(gv) == localVertexMap.end()) {
                            newVerts++;
                        }
                    }

                    if (localVertices.size() + newVerts <= maxVertices) {
                        if (newVerts < minNewVertices) {
                            minNewVertices = newVerts;
                            bestCandidateIdx = static_cast<int>(c);
                            if (newVerts == 0) break; // Maximum reuse (0 new vertices)
                        }
                    }
                }

                if (bestCandidateIdx >= 0) {
                    uint32_t chosenTriangle = candidateQueue[bestCandidateIdx];
                    candidateQueue[bestCandidateIdx] = candidateQueue.back();
                    candidateQueue.pop_back();
                    addTriangleToCluster(chosenTriangle);
                } else {
                    // No candidate triangle fits into current vertex budget
                    break;
                }
            }

            meshlet.VertexCount = static_cast<uint32_t>(localVertices.size());
            meshlet.TriangleCount = static_cast<uint32_t>(localTriangles.size() / 3);

            // Append to global arrays
            outMeshletVertices.insert(outMeshletVertices.end(), localVertices.begin(), localVertices.end());
            outMeshletTriangles.insert(outMeshletTriangles.end(), localTriangles.begin(), localTriangles.end());

            // Compute cluster bounds and cone
            ComputeBoundsAndNormalCone(vertices, indices, seedTriangle, meshlet.TriangleCount, meshlet);

            // Recalculate exact bounds from meshlet's own vertices to guarantee precision
            if (!localVertices.empty()) {
                glm::vec3 bMin(1e9f);
                glm::vec3 bMax(-1e9f);
                glm::vec3 centroid(0.0f);

                for (uint32_t gv : localVertices) {
                    if (gv < vertices.size()) {
                        const glm::vec3& pos = vertices[gv].Position;
                        bMin = glm::min(bMin, pos);
                        bMax = glm::max(bMax, pos);
                        centroid += pos;
                    }
                }
                centroid /= static_cast<float>(localVertices.size());
                meshlet.BoundingBoxMin = bMin;
                meshlet.BoundingBoxMax = bMax;
                meshlet.BoundingCenter = centroid;

                float maxRadiusSq = 0.0f;
                for (uint32_t gv : localVertices) {
                    if (gv < vertices.size()) {
                        const glm::vec3& pos = vertices[gv].Position;
                        maxRadiusSq = std::max(maxRadiusSq, glm::dot(pos - centroid, pos - centroid));
                    }
                }
                meshlet.BoundingRadius = std::sqrt(maxRadiusSq);

                // Normal cone calculation from meshlet's triangles
                glm::vec3 normalSum(0.0f);
                std::vector<glm::vec3> faceNormals;
                faceNormals.reserve(meshlet.TriangleCount);

                for (size_t t = 0; t < localTriangles.size(); t += 3) {
                    uint32_t v0 = localVertices[localTriangles[t + 0]];
                    uint32_t v1 = localVertices[localTriangles[t + 1]];
                    uint32_t v2 = localVertices[localTriangles[t + 2]];

                    if (v0 < vertices.size() && v1 < vertices.size() && v2 < vertices.size()) {
                        glm::vec3 p0 = vertices[v0].Position;
                        glm::vec3 p1 = vertices[v1].Position;
                        glm::vec3 p2 = vertices[v2].Position;

                        glm::vec3 fn = glm::cross(p1 - p0, p2 - p0);
                        float fnLen = glm::length(fn);
                        if (fnLen > 1e-6f) {
                            fn /= fnLen;
                            normalSum += fn;
                            faceNormals.push_back(fn);
                        }
                    }
                }

                meshlet.ConeApex = centroid;
                float normalSumLen = glm::length(normalSum);
                if (normalSumLen > 1e-5f) {
                    meshlet.ConeAxis = normalSum / normalSumLen;

                    float maxAngle = 0.0f;
                    for (const auto& fn : faceNormals) {
                        float cosAngle = glm::clamp(glm::dot(meshlet.ConeAxis, fn), -1.0f, 1.0f);
                        float angle = std::acos(cosAngle);
                        maxAngle = std::max(maxAngle, angle);
                    }

                    if (maxAngle < (M_PI_F * 0.5f)) {
                        meshlet.ConeCutoff = -std::sin(maxAngle);
                    } else {
                        meshlet.ConeCutoff = -2.0f; // Cone spans >= 90 degrees, cannot cull
                    }
                } else {
                    meshlet.ConeAxis = glm::vec3(0.0f, 1.0f, 0.0f);
                    meshlet.ConeCutoff = -2.0f;
                }
            }

            meshlets.push_back(meshlet);
        }

        return meshlets;
    }

    void MeshletBuilder::ComputeBoundsAndNormalCone(
        const std::vector<Vertex>& vertices,
        const std::vector<uint32_t>& indices,
        uint32_t triangleOffset,
        uint32_t triangleCount,
        Meshlet& inOutMeshlet
    ) {
        if (vertices.empty() || indices.empty() || triangleCount == 0) {
            return;
        }

        uint32_t startIdx = triangleOffset * 3;
        if (startIdx + triangleCount * 3 > indices.size()) {
            startIdx = triangleOffset; // Treat as raw index offset fallback
            if (startIdx + triangleCount * 3 > indices.size()) {
                return;
            }
        }

        glm::vec3 bMin(1e9f);
        glm::vec3 bMax(-1e9f);
        glm::vec3 centroid(0.0f);
        uint32_t totalVerts = 0;

        glm::vec3 normalSum(0.0f);
        std::vector<glm::vec3> faceNormals;
        faceNormals.reserve(triangleCount);

        for (uint32_t t = 0; t < triangleCount; ++t) {
            uint32_t i0 = indices[startIdx + 3 * t + 0];
            uint32_t i1 = indices[startIdx + 3 * t + 1];
            uint32_t i2 = indices[startIdx + 3 * t + 2];

            if (i0 < vertices.size() && i1 < vertices.size() && i2 < vertices.size()) {
                const glm::vec3& p0 = vertices[i0].Position;
                const glm::vec3& p1 = vertices[i1].Position;
                const glm::vec3& p2 = vertices[i2].Position;

                bMin = glm::min(bMin, glm::min(p0, glm::min(p1, p2)));
                bMax = glm::max(bMax, glm::max(p0, glm::max(p1, p2)));
                centroid += p0 + p1 + p2;
                totalVerts += 3;

                glm::vec3 fn = glm::cross(p1 - p0, p2 - p0);
                float fnLen = glm::length(fn);
                if (fnLen > 1e-6f) {
                    fn /= fnLen;
                    normalSum += fn;
                    faceNormals.push_back(fn);
                }
            }
        }

        if (totalVerts > 0) {
            centroid /= static_cast<float>(totalVerts);
        } else {
            centroid = glm::vec3(0.0f);
        }

        inOutMeshlet.BoundingBoxMin = bMin;
        inOutMeshlet.BoundingBoxMax = bMax;
        inOutMeshlet.BoundingCenter = centroid;
        inOutMeshlet.ConeApex = centroid;

        float maxDistSq = 0.0f;
        for (uint32_t t = 0; t < triangleCount; ++t) {
            uint32_t i0 = indices[startIdx + 3 * t + 0];
            uint32_t i1 = indices[startIdx + 3 * t + 1];
            uint32_t i2 = indices[startIdx + 3 * t + 2];

            if (i0 < vertices.size() && i1 < vertices.size() && i2 < vertices.size()) {
                maxDistSq = std::max(maxDistSq, glm::dot(vertices[i0].Position - centroid, vertices[i0].Position - centroid));
                maxDistSq = std::max(maxDistSq, glm::dot(vertices[i1].Position - centroid, vertices[i1].Position - centroid));
                maxDistSq = std::max(maxDistSq, glm::dot(vertices[i2].Position - centroid, vertices[i2].Position - centroid));
            }
        }
        inOutMeshlet.BoundingRadius = std::sqrt(maxDistSq);

        float normalSumLen = glm::length(normalSum);
        if (normalSumLen > 1e-5f) {
            inOutMeshlet.ConeAxis = normalSum / normalSumLen;

            float maxAngle = 0.0f;
            for (const auto& fn : faceNormals) {
                float cosAngle = glm::clamp(glm::dot(inOutMeshlet.ConeAxis, fn), -1.0f, 1.0f);
                float angle = std::acos(cosAngle);
                maxAngle = std::max(maxAngle, angle);
            }

            if (maxAngle < (M_PI_F * 0.5f)) {
                inOutMeshlet.ConeCutoff = -std::sin(maxAngle);
            } else {
                inOutMeshlet.ConeCutoff = -2.0f;
            }
        } else {
            inOutMeshlet.ConeAxis = glm::vec3(0.0f, 1.0f, 0.0f);
            inOutMeshlet.ConeCutoff = -2.0f;
        }
    }

    std::vector<Meshlet> MeshletBuilder::GenerateClusterLODs(
        const std::vector<Meshlet>& baseMeshlets,
        const std::vector<Vertex>& vertices,
        uint32_t maxLODLevels,
        float baseDistance
    ) {
        std::vector<Meshlet> allMeshlets;
        if (baseMeshlets.empty()) {
            return allMeshlets;
        }

        maxLODLevels = std::clamp(maxLODLevels, 1u, 6u);
        baseDistance = std::max(baseDistance, 5.0f);

        // LOD 0 Meshlets
        for (auto m : baseMeshlets) {
            m.LODLevel = 0;
            m.LODError = m.BoundingRadius * 0.01f;
            m.MinDistance = 0.0f;
            m.MaxDistance = baseDistance;
            allMeshlets.push_back(m);
        }

        std::vector<Meshlet> previousLevel = baseMeshlets;

        // Generate hierarchical higher LOD levels
        for (uint32_t lod = 1; lod < maxLODLevels; ++lod) {
            float minDist = baseDistance * static_cast<float>(1 << (lod - 1));
            float maxDist = (lod == maxLODLevels - 1) ? 100000.0f : baseDistance * static_cast<float>(1 << lod);

            std::vector<Meshlet> currentLevel;
            size_t numClusters = previousLevel.size();

            // Merge pairs of clusters into parent LOD clusters
            for (size_t i = 0; i < numClusters; i += 2) {
                Meshlet parent = previousLevel[i];
                parent.LODLevel = lod;
                parent.MinDistance = minDist;
                parent.MaxDistance = maxDist;

                if (i + 1 < numClusters) {
                    const Meshlet& second = previousLevel[i + 1];

                    // Combined AABB
                    parent.BoundingBoxMin = glm::min(parent.BoundingBoxMin, second.BoundingBoxMin);
                    parent.BoundingBoxMax = glm::max(parent.BoundingBoxMax, second.BoundingBoxMax);
                    parent.BoundingCenter = 0.5f * (parent.BoundingBoxMin + parent.BoundingBoxMax);
                    parent.BoundingRadius = glm::length(parent.BoundingBoxMax - parent.BoundingCenter);

                    // Combined Cone
                    glm::vec3 combinedAxis = parent.ConeAxis + second.ConeAxis;
                    float len = glm::length(combinedAxis);
                    if (len > 1e-4f) {
                        parent.ConeAxis = combinedAxis / len;
                        parent.ConeApex = parent.BoundingCenter;
                        parent.ConeCutoff = std::max(parent.ConeCutoff, second.ConeCutoff);
                    } else {
                        parent.ConeCutoff = -2.0f;
                    }

                    parent.TriangleCount = (parent.TriangleCount + second.TriangleCount) / 2; // Decimated proxy representation
                }

                parent.LODError = parent.BoundingRadius * 0.05f * static_cast<float>(1 << lod);
                currentLevel.push_back(parent);
                allMeshlets.push_back(parent);
            }

            previousLevel = std::move(currentLevel);
        }

        return allMeshlets;
    }

    bool MeshletBuilder::IsConeBackfacing(
        const glm::vec3& coneApex,
        const glm::vec3& coneAxis,
        float coneCutoff,
        const glm::vec3& cameraPos
    ) {
        if (coneCutoff < -1.0f) {
            return false; // Cone angle >= 90 degrees, cannot be culled
        }
        glm::vec3 toCam = cameraPos - coneApex;
        float distSq = glm::dot(toCam, toCam);
        if (distSq < 1e-6f) {
            return false;
        }
        glm::vec3 viewDir = toCam / std::sqrt(distSq);
        return glm::dot(viewDir, coneAxis) < coneCutoff;
    }

}
