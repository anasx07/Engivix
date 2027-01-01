#include "Engivix/Crowd/SpatialHashGrid.h"
#include <algorithm>
#include <cstring>

namespace Engivix {

    SpatialHashGrid::SpatialHashGrid(float cellSize, uint32_t bucketCount, uint32_t initialCapacity)
        : m_CellSize((std::isfinite(cellSize) && cellSize >= 0.1f) ? cellSize : 0.1f),
          m_InvCellSize(1.0f / m_CellSize)
    {
        // Round bucketCount to next power of 2, clamped to prevent uint32_t shift overflow
        const uint32_t clampedBuckets = std::clamp(bucketCount, 16u, 1u << 24);
        uint32_t p = 16u;
        while (p < clampedBuckets) p <<= 1;
        m_BucketCount = p;

        m_Buckets.resize(m_BucketCount, -1);
        m_Entries.reserve(initialCapacity);
    }

    void SpatialHashGrid::Clear() {
        std::memset(m_Buckets.data(), -1, m_Buckets.size() * sizeof(int32_t));
        m_Entries.clear();
    }

    void SpatialHashGrid::Reserve(uint32_t count) {
        m_Entries.reserve(count);
    }

    void SpatialHashGrid::SetCellSize(float cellSize) {
        m_CellSize = std::max(0.1f, cellSize);
        m_InvCellSize = 1.0f / m_CellSize;
    }

    void SpatialHashGrid::Insert(uint32_t agentId, const glm::vec2& position, float radius, const glm::vec2& velocity) {
        if (!std::isfinite(position.x) || !std::isfinite(position.y)) return;
        int32_t cx = static_cast<int32_t>(std::floor(position.x * m_InvCellSize));
        int32_t cy = static_cast<int32_t>(std::floor(position.y * m_InvCellSize));
        uint32_t bucket = HashCoords(cx, cy);

        SpatialAgent entry;
        entry.AgentId = agentId;
        entry.Position = position;
        entry.Velocity = velocity;
        entry.Radius = radius;
        entry.Next = m_Buckets[bucket];

        m_Buckets[bucket] = static_cast<int32_t>(m_Entries.size());
        m_Entries.push_back(entry);
    }

    uint32_t SpatialHashGrid::QueryNeighbors(
        uint32_t queryingAgentId,
        const glm::vec2& position,
        float range,
        uint32_t maxNeighbors,
        CrowdNeighbor* outNeighbors
    ) const {
        if (!outNeighbors || maxNeighbors == 0 || !std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(range) || range < 0.0f) return 0;

        constexpr int32_t kMaxCellRadius = 64;
        const float rangeSq = range * range;
        const int32_t centerX = static_cast<int32_t>(std::floor(position.x * m_InvCellSize));
        const int32_t centerY = static_cast<int32_t>(std::floor(position.y * m_InvCellSize));
        const int32_t minX = std::max(centerX - kMaxCellRadius, static_cast<int32_t>(std::floor((position.x - range) * m_InvCellSize)));
        const int32_t maxX = std::min(centerX + kMaxCellRadius, static_cast<int32_t>(std::floor((position.x + range) * m_InvCellSize)));
        const int32_t minY = std::max(centerY - kMaxCellRadius, static_cast<int32_t>(std::floor((position.y - range) * m_InvCellSize)));
        const int32_t maxY = std::min(centerY + kMaxCellRadius, static_cast<int32_t>(std::floor((position.y + range) * m_InvCellSize)));

        uint32_t count = 0;
        float maxDistSqInSet = rangeSq;
        uint32_t maxIdxInSet = 0;

        for (int32_t y = minY; y <= maxY; ++y) {
            for (int32_t x = minX; x <= maxX; ++x) {
                uint32_t bucket = HashCoords(x, y);
                int32_t entryIdx = m_Buckets[bucket];

                while (entryIdx != -1) {
                    const SpatialAgent& agent = m_Entries[entryIdx];
                    if (agent.AgentId != queryingAgentId) {
                        glm::vec2 diff = agent.Position - position;
                        float distSq = glm::dot(diff, diff);

                        if (distSq <= rangeSq) {
                            if (count < maxNeighbors) {
                                outNeighbors[count] = { agent.AgentId, agent.Position, agent.Velocity, agent.Radius, distSq };
                                if (distSq > maxDistSqInSet || count == 0) {
                                    maxDistSqInSet = distSq;
                                    maxIdxInSet = count;
                                }
                                count++;
                            } else if (distSq < maxDistSqInSet) {
                                // Replace the farthest neighbor
                                outNeighbors[maxIdxInSet] = { agent.AgentId, agent.Position, agent.Velocity, agent.Radius, distSq };

                                // Find new farthest
                                maxDistSqInSet = outNeighbors[0].DistSq;
                                maxIdxInSet = 0;
                                for (uint32_t k = 1; k < count; ++k) {
                                    if (outNeighbors[k].DistSq > maxDistSqInSet) {
                                        maxDistSqInSet = outNeighbors[k].DistSq;
                                        maxIdxInSet = k;
                                    }
                                }
                            }
                        }
                    }
                    entryIdx = agent.Next;
                }
            }
        }

        return count;
    }

    std::vector<CrowdNeighbor> SpatialHashGrid::QueryNeighbors(
        uint32_t queryingAgentId,
        const glm::vec2& position,
        float range,
        uint32_t maxNeighbors
    ) const {
        std::vector<CrowdNeighbor> result;
        if (maxNeighbors == 0) return result;
        result.resize(maxNeighbors);

        uint32_t count = QueryNeighbors(queryingAgentId, position, range, maxNeighbors, result.data());
        result.resize(count);
        return result;
    }

}
