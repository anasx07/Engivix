#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <vector>
#include <memory>
#include <string>

namespace Engivix {

    class Scene;

    struct NavMeshNode {
        glm::vec3 Position = glm::vec3(0.0f);
        bool Walkable = true;
        int GridX = 0;
        int GridZ = 0;
        std::vector<uint32_t> Neighbors;
        std::vector<float> NeighborCosts;
    };

    struct NavMeshTile {
        glm::vec3 Center = glm::vec3(0.0f);
        glm::vec3 Normal = glm::vec3(0.0f, 1.0f, 0.0f);
        float Size = 0.5f;
        bool Walkable = true;
    };

    struct NavMeshBounds {
        glm::vec3 Min = { -40.0f, -5.0f, -40.0f };
        glm::vec3 Max = {  40.0f, 15.0f,  40.0f };
    };

    struct NavMeshBuildSettings {
        float CellSize = 0.5f;
        float AgentRadius = 0.5f;
        float AgentHeight = 1.8f;
        float MaxStepHeight = 0.4f;
        float MaxSlopeAngle = 45.0f;
        NavMeshBounds Bounds;
    };

    class ENGIVIX_API NavMesh {
    public:
        NavMesh(const NavMeshBuildSettings& settings = NavMeshBuildSettings{});
        ~NavMesh() = default;

        // Builds or bakes the navigation mesh from the current static scene geometry and obstacles
        void Build(Scene* scene);

        // A* Pathfinding from start to goal with String Pulling / Line-of-Sight smoothing
        std::vector<glm::vec3> FindPath(const glm::vec3& start, const glm::vec3& goal) const;

        // Returns true if the query point is within a walkable navigation cell
        bool IsPointWalkable(const glm::vec3& point, float tolerance = 0.5f) const;

        // Returns the closest walkable point on the NavMesh to the given query position
        glm::vec3 GetClosestWalkablePoint(const glm::vec3& point) const;

        // Line-of-sight raycast on the walkable surface
        bool Raycast(const glm::vec3& start, const glm::vec3& end, glm::vec3* outHit = nullptr) const;

        // Accessors for tiles and debug visualizer
        const std::vector<NavMeshTile>& GetTiles() const { return m_Tiles; }
        const std::vector<NavMeshNode>& GetNodes() const { return m_Nodes; }
        uint32_t GetWalkableNodeCount() const { return m_WalkableNodeCount; }
        uint32_t GetTotalNodeCount() const { return (uint32_t)m_Nodes.size(); }
        const NavMeshBuildSettings& GetSettings() const { return m_Settings; }

    private:
        int GetGridIndex(int x, int z) const;
        bool IsInBounds(int x, int z) const;
        void SmoothPath(std::vector<glm::vec3>& path) const;

    private:
        NavMeshBuildSettings m_Settings;
        int m_Width = 0;
        int m_Depth = 0;
        std::vector<NavMeshNode> m_Nodes;
        std::vector<NavMeshTile> m_Tiles;
        uint32_t m_WalkableNodeCount = 0;
    };

}
