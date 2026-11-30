#pragma once

#include "Engivix/Core.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Crowd/SpatialHashGrid.h"
#include "Engivix/Crowd/ORCASolver.h"
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>
#include <memory>

namespace Engivix {

    class Scene;
    struct TransformComponent;

    // -------------------------------------------------------------------------
    // AgentSimProxy: Internal SoA-friendly pointer view for fast parallel dispatch
    // -------------------------------------------------------------------------
    struct AgentSimProxy {
        glm::vec3* Position = nullptr;
        glm::vec3* LinearVelocity = nullptr;
        CrowdAgentComponent* Agent = nullptr;
        TransformComponent* Transform = nullptr;
    };

    // -------------------------------------------------------------------------
    // CrowdSimulationSystem: Data-Oriented Mass AI & RVO2 Simulation Engine
    // -------------------------------------------------------------------------
    class ENGIVIX_API CrowdSimulationSystem {
    public:
        static CrowdSimulationSystem& Get();

        explicit CrowdSimulationSystem(float cellSize = 3.0f, CrowdPlaneMode planeMode = CrowdPlaneMode::XZ);
        ~CrowdSimulationSystem() = default;

        CrowdSimulationSystem(const CrowdSimulationSystem&) = delete;
        CrowdSimulationSystem& operator=(const CrowdSimulationSystem&) = delete;

        /// Simulates crowd agents in an EnTT Scene
        void Update(Scene* scene, float deltaTime);

        /// Low-level batch simulation over arbitrary contiguous or indexed agent arrays
        void SimulateAgents(std::vector<AgentSimProxy>& agents, float deltaTime);

        // Configuration
        void SetPlaneMode(CrowdPlaneMode mode) noexcept { m_PlaneMode = mode; }
        [[nodiscard]] CrowdPlaneMode GetPlaneMode() const noexcept { return m_PlaneMode; }

        void SetCellSize(float cellSize) { m_SpatialGrid.SetCellSize(cellSize); }
        [[nodiscard]] float GetCellSize() const noexcept { return m_SpatialGrid.GetCellSize(); }

        void SetParallelBatchSize(uint32_t batchSize) noexcept { m_ParallelBatchSize = batchSize; }
        [[nodiscard]] uint32_t GetParallelBatchSize() const noexcept { return m_ParallelBatchSize; }

        [[nodiscard]] SpatialHashGrid& GetSpatialGrid() noexcept { return m_SpatialGrid; }
        [[nodiscard]] const SpatialHashGrid& GetSpatialGrid() const noexcept { return m_SpatialGrid; }

        [[nodiscard]] double GetLastSimulationDurationMs() const noexcept { return m_LastSimulationDurationMs; }
        [[nodiscard]] uint32_t GetLastSimulatedAgentCount() const noexcept { return m_LastSimulatedAgentCount; }

    private:
        CrowdPlaneMode m_PlaneMode = CrowdPlaneMode::XZ;
        uint32_t m_ParallelBatchSize = 512;
        SpatialHashGrid m_SpatialGrid;

        // Reusable pre-allocated flat buffers for zero runtime heap allocations
        std::vector<AgentSimProxy> m_CachedProxies;
        std::vector<glm::vec2> m_ComputedVelocities;

        double m_LastSimulationDurationMs = 0.0;
        uint32_t m_LastSimulatedAgentCount = 0;
    };

}
