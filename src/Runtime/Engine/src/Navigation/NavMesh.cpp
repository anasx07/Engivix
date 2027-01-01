#include "Engivix/Navigation/NavMesh.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"
#include <queue>
#include <unordered_map>
#include <cmath>
#include <algorithm>
#include <array>
#include <limits>

namespace Engivix {

    NavMesh::NavMesh(const NavMeshBuildSettings& settings)
        : m_Settings(settings) {
    }

    int NavMesh::GetGridIndex(int x, int z) const {
        if (!IsInBounds(x, z)) return -1;
        return z * m_Width + x;
    }

    bool NavMesh::IsInBounds(int x, int z) const {
        return x >= 0 && x < m_Width && z >= 0 && z < m_Depth;
    }

    struct ObstacleAABB {
        glm::vec3 Min;
        glm::vec3 Max;
    };

    void NavMesh::Build(Scene* scene) {
        if (!scene) return;
        std::lock_guard<std::recursive_mutex> regLock(scene->GetRegistryMutex());
        // 1. Check for custom NavMeshBoundsComponent
        {
            auto viewBounds = scene->GetRegistry().view<NavMeshBoundsComponent>();
            for (auto ent : viewBounds) {
                auto& bc = viewBounds.get<NavMeshBoundsComponent>(ent);
                glm::mat4 wt = scene->GetWorldTransform(ent);
                glm::vec3 worldCenter = glm::vec3(wt * glm::vec4(bc.Center, 1.0f));
                m_Settings.Bounds.Min = worldCenter - bc.Extents;
                m_Settings.Bounds.Max = worldCenter + bc.Extents;
                break;
            }
        }

        m_Settings.CellSize = std::isfinite(m_Settings.CellSize) ? std::max(0.1f, m_Settings.CellSize) : 0.5f;
        constexpr int kMaxGridDim = 2048;
        const float spanX = std::max(0.0f, m_Settings.Bounds.Max.x - m_Settings.Bounds.Min.x);
        const float spanZ = std::max(0.0f, m_Settings.Bounds.Max.z - m_Settings.Bounds.Min.z);
        m_Width = std::clamp(static_cast<int>(std::ceil(spanX / m_Settings.CellSize)), 1, kMaxGridDim);
        m_Depth = std::clamp(static_cast<int>(std::ceil(spanZ / m_Settings.CellSize)), 1, kMaxGridDim);

        size_t totalCells = static_cast<size_t>(m_Width) * static_cast<size_t>(m_Depth);
        m_Nodes.clear();
        m_Nodes.resize(totalCells);
        m_Tiles.clear();
        m_Tiles.reserve(totalCells);
        m_WalkableNodeCount = 0;

        // 2. Collect static obstacles and ground/terrain floors in the scene
        struct GroundPlane {
            ObstacleAABB aabb;
            float TopY = 0.0f;
        };

        static constexpr std::array<glm::vec3, 8> cornerSigns = {{
            { -1.0f, -1.0f, -1.0f },
            {  1.0f, -1.0f, -1.0f },
            { -1.0f,  1.0f, -1.0f },
            {  1.0f,  1.0f, -1.0f },
            { -1.0f, -1.0f,  1.0f },
            {  1.0f, -1.0f,  1.0f },
            { -1.0f,  1.0f,  1.0f },
            {  1.0f,  1.0f,  1.0f }
        }};

        std::vector<GroundPlane> groundPlanes;
        std::vector<ObstacleAABB> obstacles;

        if (scene) {
            auto view = scene->GetRegistry().view<TransformComponent>();
            for (auto ent : view) {
                Entity entity{ ent, scene };
                std::string tag = entity.HasComponent<TagComponent>() ? entity.GetComponent<TagComponent>().Tag : "";
                
                // Ignore temporary or editor helper entities
                if (tag.find("__PhysicsDrop_Floor__") != std::string::npos) continue;

                // Ground plane detection: if it's explicitly named ground/floor/terrain, treat as walkable floor
                bool isGround = (tag.find("Ground") != std::string::npos || tag.find("Floor") != std::string::npos ||
                                 tag.find("ground") != std::string::npos || tag.find("floor") != std::string::npos ||
                                 tag.find("Terrain") != std::string::npos || tag.find("terrain") != std::string::npos);

                bool isObstacle = false;
                if (!isGround) {
                    if (entity.HasComponent<BoxColliderComponent>() ||
                        entity.HasComponent<MeshColliderComponent>() ||
                        entity.HasComponent<SphereColliderComponent>() ||
                        entity.HasComponent<CapsuleColliderComponent>()) {
                        // If it has Rigidbody with Dynamic, it's a movable prop, not a static navigation blocker
                        if (entity.HasComponent<RigidbodyComponent>()) {
                            if (entity.GetComponent<RigidbodyComponent>().Type != RigidbodyComponent::BodyType::Dynamic) {
                                isObstacle = true;
                            }
                        } else {
                            isObstacle = true;
                        }
                    } else if (entity.HasComponent<MeshRendererComponent>()) {
                        isObstacle = true;
                    }
                }

                if (isObstacle || isGround) {
                    auto& tc = entity.GetComponent<TransformComponent>();
                    glm::mat4 worldTransform = scene ? scene->GetWorldTransform(ent) : tc.GetTransform();
                    glm::vec3 offset(0.0f);
                    glm::vec3 halfExtents(0.5f);

                    if (entity.HasComponent<BoxColliderComponent>()) {
                        const auto& bc = entity.GetComponent<BoxColliderComponent>();
                        offset = bc.Offset;
                        halfExtents = glm::max(bc.Size, glm::vec3(0.01f));
                    } else if (entity.HasComponent<SphereColliderComponent>()) {
                        const auto& sc = entity.GetComponent<SphereColliderComponent>();
                        offset = sc.Offset;
                        halfExtents = glm::vec3(glm::max(sc.Radius, 0.01f));
                    } else if (entity.HasComponent<CapsuleColliderComponent>()) {
                        const auto& cc = entity.GetComponent<CapsuleColliderComponent>();
                        offset = cc.Offset;
                        halfExtents = glm::vec3(glm::max(cc.Radius, 0.01f), glm::max(cc.Height * 0.5f, 0.01f), glm::max(cc.Radius, 0.01f));
                    }

                    glm::vec3 worldMin(std::numeric_limits<float>::max());
                    glm::vec3 worldMax(std::numeric_limits<float>::lowest());

                    for (int c = 0; c < 8; ++c) {
                        glm::vec3 localCorner = offset + cornerSigns[c] * halfExtents;
                        glm::vec3 worldCorner = glm::vec3(worldTransform * glm::vec4(localCorner, 1.0f));
                        worldMin = glm::min(worldMin, worldCorner);
                        worldMax = glm::max(worldMax, worldCorner);
                    }

                    if (isGround) {
                        GroundPlane gp;
                        gp.aabb.Min = worldMin;
                        gp.aabb.Max = worldMax;
                        gp.TopY = worldMax.y;
                        groundPlanes.push_back(gp);
                    } else if (isObstacle) {
                        // Ensure minimum obstacle thickness
                        if (worldMax.x - worldMin.x < 0.2f) {
                            float midX = (worldMin.x + worldMax.x) * 0.5f;
                            worldMin.x = midX - 0.1f;
                            worldMax.x = midX + 0.1f;
                        }
                        if (worldMax.z - worldMin.z < 0.2f) {
                            float midZ = (worldMin.z + worldMax.z) * 0.5f;
                            worldMin.z = midZ - 0.1f;
                            worldMax.z = midZ + 0.1f;
                        }

                        // Minkowski sum expansion by agent radius in X and Z
                        ObstacleAABB aabb;
                        aabb.Min = worldMin - glm::vec3(m_Settings.AgentRadius, 0.0f, m_Settings.AgentRadius);
                        aabb.Max = worldMax + glm::vec3(m_Settings.AgentRadius, 0.0f, m_Settings.AgentRadius);
                        obstacles.push_back(aabb);
                    }
                }
            }
        }

        // 3. Initialize nodes and determine walkability
        for (int z = 0; z < m_Depth; ++z) {
            for (int x = 0; x < m_Width; ++x) {
                int idx = z * m_Width + x;
                float worldX = m_Settings.Bounds.Min.x + (x + 0.5f) * m_Settings.CellSize;
                float worldZ = m_Settings.Bounds.Min.z + (z + 0.5f) * m_Settings.CellSize;
                
                float worldY = 0.0f; // Default level floor plane
                bool foundCellGround = false;
                for (const auto& gp : groundPlanes) {
                    if (worldX >= gp.aabb.Min.x && worldX <= gp.aabb.Max.x &&
                        worldZ >= gp.aabb.Min.z && worldZ <= gp.aabb.Max.z) {
                        if (!foundCellGround || gp.TopY > worldY) {
                            worldY = gp.TopY;
                            foundCellGround = true;
                        }
                    }
                }
                if (!foundCellGround && !groundPlanes.empty()) {
                    worldY = groundPlanes[0].TopY;
                }

                m_Nodes[idx].GridX = x;
                m_Nodes[idx].GridZ = z;
                m_Nodes[idx].Position = glm::vec3(worldX, worldY, worldZ);
                m_Nodes[idx].Walkable = true;

                // Check against all obstacles
                for (const auto& obs : obstacles) {
                    if (worldX >= obs.Min.x && worldX <= obs.Max.x &&
                        worldZ >= obs.Min.z && worldZ <= obs.Max.z) {
                        // Vertical clearance check: obstacle must overlap agent height [worldY, worldY + AgentHeight]
                        if (obs.Max.y >= worldY && obs.Min.y <= worldY + m_Settings.AgentHeight) {
                            m_Nodes[idx].Walkable = false;
                            break;
                        }
                    }
                }

                if (m_Nodes[idx].Walkable) {
                    m_WalkableNodeCount++;
                }

                NavMeshTile tile;
                tile.Center = m_Nodes[idx].Position;
                tile.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
                tile.Size = m_Settings.CellSize;
                tile.Walkable = m_Nodes[idx].Walkable;
                m_Tiles.push_back(tile);
            }
        }

        // 4. Build 8-directional graph connectivity
        static constexpr std::array<int, 8> dx = { 1, -1, 0,  0,  1, -1,  1, -1 };
        static constexpr std::array<int, 8> dz = { 0,  0, 1, -1,  1,  1, -1, -1 };
        const float diagCost = std::sqrt(2.0f) * m_Settings.CellSize;
        const float cardCost = m_Settings.CellSize;

        for (int z = 0; z < m_Depth; ++z) {
            for (int x = 0; x < m_Width; ++x) {
                int currIdx = z * m_Width + x;
                if (!m_Nodes[currIdx].Walkable) continue;

                m_Nodes[currIdx].Neighbors.clear();
                m_Nodes[currIdx].NeighborCosts.clear();

                for (int dir = 0; dir < 8; ++dir) {
                    int nx = x + dx[dir];
                    int nz = z + dz[dir];

                    if (!IsInBounds(nx, nz)) continue;
                    int nIdx = nz * m_Width + nx;
                    if (!m_Nodes[nIdx].Walkable) continue;

                    // Height step check: cannot step higher than MaxStepHeight
                    if (std::abs(m_Nodes[currIdx].Position.y - m_Nodes[nIdx].Position.y) > m_Settings.MaxStepHeight) {
                        continue;
                    }

                    // For diagonals, ensure both adjacent orthogonal cells are walkable (prevent clipping sharp corners)
                    if (dir >= 4) {
                        int ortho1 = z * m_Width + nx;
                        int ortho2 = nz * m_Width + x;
                        if (!m_Nodes[ortho1].Walkable || !m_Nodes[ortho2].Walkable) {
                            continue;
                        }
                    }

                    float cost = (dir < 4) ? cardCost : diagCost;
                    float dy = m_Nodes[currIdx].Position.y - m_Nodes[nIdx].Position.y;
                    if (std::abs(dy) > 0.001f) {
                        cost = std::sqrt(cost * cost + dy * dy);
                    }
                    m_Nodes[currIdx].Neighbors.push_back(static_cast<uint32_t>(nIdx));
                    m_Nodes[currIdx].NeighborCosts.push_back(cost);
                }
            }
        }
    }

    bool NavMesh::IsPointWalkable(const glm::vec3& point, float tolerance) const {
        if (m_Nodes.empty() || m_Width <= 0 || m_Depth <= 0) return false;

        int gx = static_cast<int>(std::floor((point.x - m_Settings.Bounds.Min.x) / m_Settings.CellSize));
        int gz = static_cast<int>(std::floor((point.z - m_Settings.Bounds.Min.z) / m_Settings.CellSize));

        int idx = GetGridIndex(gx, gz);
        if (idx >= 0 && idx < static_cast<int>(m_Nodes.size())) {
            return m_Nodes[idx].Walkable;
        }
        return false;
    }

    glm::vec3 NavMesh::GetClosestWalkablePoint(const glm::vec3& point) const {
        if (m_Nodes.empty()) return point;

        int gx = static_cast<int>(std::floor((point.x - m_Settings.Bounds.Min.x) / m_Settings.CellSize));
        int gz = static_cast<int>(std::floor((point.z - m_Settings.Bounds.Min.z) / m_Settings.CellSize));

        int directIdx = GetGridIndex(gx, gz);
        if (directIdx >= 0 && directIdx < static_cast<int>(m_Nodes.size()) && m_Nodes[directIdx].Walkable) {
            return m_Nodes[directIdx].Position;
        }

        // Search radially outward for closest walkable cell
        float bestDistSq = std::numeric_limits<float>::max();
        glm::vec3 bestPoint = point;

        int searchRadius = 15;
        for (int rz = std::max(0, gz - searchRadius); rz <= std::min(m_Depth - 1, gz + searchRadius); ++rz) {
            for (int rx = std::max(0, gx - searchRadius); rx <= std::min(m_Width - 1, gx + searchRadius); ++rx) {
                int idx = rz * m_Width + rx;
                if (m_Nodes[idx].Walkable) {
                    glm::vec3 diff = point - m_Nodes[idx].Position;
                    float distSq = glm::dot(diff, diff);
                    if (distSq < bestDistSq) {
                        bestDistSq = distSq;
                        bestPoint = m_Nodes[idx].Position;
                    }
                }
            }
        }

        return bestPoint;
    }

    bool NavMesh::Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHit) const {
        if (m_Nodes.empty() || m_Settings.CellSize <= 0.0f) return false;

        float dist = glm::distance(start, end);
        if (!std::isfinite(dist) || dist < 0.001f) return false;

        int steps = std::clamp(static_cast<int>(std::ceil(dist / (m_Settings.CellSize * 0.4f))), 2, 10000);
        glm::vec3 dir = (end - start) / static_cast<float>(steps);

        for (int i = 0; i <= steps; ++i) {
            glm::vec3 p = start + dir * static_cast<float>(i);
            if (!IsPointWalkable(p)) {
                if (outHit) *outHit = p;
                return true; // Hit an obstacle
            }
        }
        return false;
    }

    void NavMesh::SmoothPath(std::vector<glm::vec3>& path) const {
        if (path.size() <= 2) return;

        std::vector<glm::vec3> smoothed;
        smoothed.push_back(path.front());

        size_t current = 0;
        while (current < path.size() - 1) {
            size_t next = path.size() - 1;
            for (; next > current + 1; --next) {
                // If line of sight is clear, skip intermediate waypoints
                if (!Raycast(path[current], path[next])) {
                    break;
                }
            }
            smoothed.push_back(path[next]);
            current = next;
        }

        path = std::move(smoothed);
    }

    std::vector<glm::vec3> NavMesh::FindPath(const glm::vec3& start, const glm::vec3& goal) const {
        std::vector<glm::vec3> path;
        if (m_Nodes.empty() || m_WalkableNodeCount == 0) return path;

        glm::vec3 validStart = GetClosestWalkablePoint(start);
        glm::vec3 validGoal = GetClosestWalkablePoint(goal);

        int startGx = static_cast<int>(std::floor((validStart.x - m_Settings.Bounds.Min.x) / m_Settings.CellSize));
        int startGz = static_cast<int>(std::floor((validStart.z - m_Settings.Bounds.Min.z) / m_Settings.CellSize));
        int startIdx = GetGridIndex(startGx, startGz);

        int goalGx = static_cast<int>(std::floor((validGoal.x - m_Settings.Bounds.Min.x) / m_Settings.CellSize));
        int goalGz = static_cast<int>(std::floor((validGoal.z - m_Settings.Bounds.Min.z) / m_Settings.CellSize));
        int goalIdx = GetGridIndex(goalGx, goalGz);

        if (startIdx < 0 || goalIdx < 0 || !m_Nodes[startIdx].Walkable || !m_Nodes[goalIdx].Walkable) {
            return path;
        }

        if (startIdx == goalIdx) {
            path.push_back(start);
            path.push_back(goal);
            return path;
        }

        // A* Priority Queue
        struct PQNode {
            uint32_t Index;
            float FScore;
            bool operator>(const PQNode& other) const { return FScore > other.FScore; }
        };

        std::priority_queue<PQNode, std::vector<PQNode>, std::greater<PQNode>> openSet;
        std::vector<float> gScore(m_Nodes.size(), std::numeric_limits<float>::infinity());
        std::vector<uint32_t> cameFrom(m_Nodes.size(), 0xffffffff);
        std::vector<bool> closedSet(m_Nodes.size(), false);

        gScore[startIdx] = 0.0f;
        float hStart = glm::distance(m_Nodes[startIdx].Position, m_Nodes[goalIdx].Position);
        openSet.push({ static_cast<uint32_t>(startIdx), hStart });

        bool found = false;

        while (!openSet.empty()) {
            uint32_t current = openSet.top().Index;
            openSet.pop();

            if (current == static_cast<uint32_t>(goalIdx)) {
                found = true;
                break;
            }

            if (closedSet[current]) continue;
            closedSet[current] = true;

            const auto& node = m_Nodes[current];
            for (size_t i = 0; i < node.Neighbors.size(); ++i) {
                uint32_t neighbor = node.Neighbors[i];
                if (closedSet[neighbor]) continue;

                float tentativeG = gScore[current] + node.NeighborCosts[i];
                if (tentativeG < gScore[neighbor]) {
                    cameFrom[neighbor] = current;
                    gScore[neighbor] = tentativeG;
                    float h = glm::distance(m_Nodes[neighbor].Position, m_Nodes[goalIdx].Position);
                    openSet.push({ neighbor, tentativeG + h });
                }
            }
        }

        if (found) {
            std::vector<glm::vec3> rawPath;
            uint32_t curr = static_cast<uint32_t>(goalIdx);
            while (curr != static_cast<uint32_t>(startIdx)) {
                rawPath.push_back(m_Nodes[curr].Position);
                curr = cameFrom[curr];
            }
            rawPath.push_back(validStart);
            std::reverse(rawPath.begin(), rawPath.end());

            // Add original start & goal if walkable
            if (rawPath.size() > 0) rawPath.front() = start;
            rawPath.push_back(goal);

            // Smooth the path with String Pulling
            SmoothPath(rawPath);
            return rawPath;
        }

        return path;
    }

}
