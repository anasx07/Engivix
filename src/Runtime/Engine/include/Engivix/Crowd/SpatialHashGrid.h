#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>
#include <cmath>

namespace Engivix {

    // -------------------------------------------------------------------------
    // CrowdNeighbor: Query result representing a neighboring crowd agent
    // -------------------------------------------------------------------------
    struct CrowdNeighbor {
        uint32_t AgentId = 0;
        glm::vec2 Position = glm::vec2(0.0f);
        glm::vec2 Velocity = glm::vec2(0.0f);
        float Radius = 0.5f;
        float DistSq = 0.0f;
    };

    // -------------------------------------------------------------------------
    // SpatialAgent: Flat internal entry inside the hash grid
    // -------------------------------------------------------------------------
    struct SpatialAgent {
        uint32_t AgentId = 0;
        glm::vec2 Position = glm::vec2(0.0f);
        glm::vec2 Velocity = glm::vec2(0.0f);
        float Radius = 0.5f;
        int32_t Next = -1;
    };

    // -------------------------------------------------------------------------
    // SpatialHashGrid: High-Performance O(1) 2D Grid with Zero Runtime Allocation
    // -------------------------------------------------------------------------
    class ENGIVIX_API SpatialHashGrid {
    public:
        explicit SpatialHashGrid(float cellSize = 3.0f, uint32_t bucketCount = 65536, uint32_t initialCapacity = 65536);
        ~SpatialHashGrid() = default;

        SpatialHashGrid(const SpatialHashGrid&) = delete;
        SpatialHashGrid& operator=(const SpatialHashGrid&) = delete;
        SpatialHashGrid(SpatialHashGrid&&) noexcept = default;
        SpatialHashGrid& operator=(SpatialHashGrid&&) noexcept = default;

        /// Resets bucket heads and entry count without deallocating vector capacity (Zero Heap Allocations)
        void Clear();

        /// Pre-allocates memory for N agents to guarantee zero vector resizing
        void Reserve(uint32_t count);

        /// Inserts an agent into the spatial hash grid
        void Insert(uint32_t agentId, const glm::vec2& position, float radius, const glm::vec2& velocity);

        /// Queries closest neighbors within range without heap allocation via caller-supplied buffer
        uint32_t QueryNeighbors(
            uint32_t queryingAgentId,
            const glm::vec2& position,
            float range,
            uint32_t maxNeighbors,
            CrowdNeighbor* outNeighbors
        ) const;

        /// Queries closest neighbors returning a std::vector (convenience wrapper)
        std::vector<CrowdNeighbor> QueryNeighbors(
            uint32_t queryingAgentId,
            const glm::vec2& position,
            float range,
            uint32_t maxNeighbors
        ) const;

        [[nodiscard]] float GetCellSize() const noexcept { return m_CellSize; }
        void SetCellSize(float cellSize);

        [[nodiscard]] size_t GetAgentCount() const noexcept { return m_Entries.size(); }
        [[nodiscard]] uint32_t GetBucketCount() const noexcept { return m_BucketCount; }

    private:
        [[nodiscard]] inline uint32_t HashCoords(int32_t cx, int32_t cy) const noexcept {
            // High-dispersion integer hash
            uint32_t h = (static_cast<uint32_t>(cx) * 73856093u) ^ (static_cast<uint32_t>(cy) * 19349663u);
            return h & (m_BucketCount - 1);
        }

        float m_CellSize = 3.0f;
        float m_InvCellSize = 1.0f / 3.0f;
        uint32_t m_BucketCount = 65536;

        std::vector<int32_t> m_Buckets;      // Pre-allocated flat hash table heads
        std::vector<SpatialAgent> m_Entries; // Pre-allocated flat contiguous entries
    };

}
