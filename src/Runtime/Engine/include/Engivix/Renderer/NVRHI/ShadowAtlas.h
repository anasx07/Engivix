#pragma once

#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Engivix {

    // Dynamic 2D Shadow Atlas tile allocator (Frostbite / Unity HDRP / Doom Eternal standard).
    //
    // Packs an arbitrary number of local shadow maps (Point light cubemap faces, Spot lights)
    // into a single 2D D32 atlas texture (default 4096x4096 = 64 MB fixed VRAM budget) using
    // a multi-resolution power-of-2 occupancy grid with distance-driven tile sizing:
    //   - 512x512 (4x4 base cells): hero / close lights
    //   - 256x256 (2x2 base cells): mid-range lights
    //   - 128x128 (1x1 base cell):  far lights (up to 1024 faces / 170 point lights!)
    //
    // Includes per-frame static cache signature checking so static lights incur 0 ms redraw cost
    // when neither geometry nor light transforms change.
    class DynamicShadowAtlas {
    public:
        static constexpr uint32_t DEFAULT_ATLAS_SIZE = 4096;
        static constexpr uint32_t MIN_TILE_SIZE = 128;
        static constexpr uint32_t MAX_TILE_SIZE = 512;

        struct TileAllocation {
            uint32_t x = 0;        // Pixel origin X in atlas
            uint32_t y = 0;        // Pixel origin Y in atlas
            uint32_t size = 0;     // Square tile size in pixels (128, 256, or 512)
            glm::vec4 uvRect{ 0.0f }; // (uMin, vMin, uScale, vScale) with half-texel inset
            bool valid = false;
        };

        struct LightKey {
            uint32_t entityID = 0;
            glm::vec3 position{ 0.0f };
            glm::vec3 direction{ 0.0f };
            float radius = 0.0f;
            float outerAngle = 0.0f;
            uint32_t tileSize = MIN_TILE_SIZE;
            bool isSpot = false;

            bool Matches(const LightKey& other) const noexcept {
                if (entityID != other.entityID || tileSize != other.tileSize || isSpot != other.isSpot) return false;
                if (std::abs(radius - other.radius) > 0.001f) return false;
                const glm::vec3 dp = position - other.position;
                if (glm::dot(dp, dp) >= 1e-6f) return false;
                if (isSpot) {
                    if (std::abs(outerAngle - other.outerAngle) > 0.01f) return false;
                    const glm::vec3 dd = direction - other.direction;
                    if (glm::dot(dd, dd) >= 1e-6f) return false;
                }
                return true;
            }
        };

        explicit DynamicShadowAtlas(uint32_t atlasSize = DEFAULT_ATLAS_SIZE)
            : m_AtlasSize(atlasSize)
            , m_GridDim(atlasSize / MIN_TILE_SIZE)
            , m_Occupancy(static_cast<size_t>(m_GridDim) * static_cast<size_t>(m_GridDim), 0)
        {
        }

        uint32_t GetAtlasSize() const noexcept { return m_AtlasSize; }
        uint32_t GetGridDim() const noexcept { return m_GridDim; }

        void Reset() {
            std::fill(m_Occupancy.begin(), m_Occupancy.end(), uint8_t(0));
            m_UsedCells = 0;
        }

        // Select ideal square tile resolution per face based on camera distance and light radius.
        static uint32_t ChooseTileSize(float distanceToCamera, float radius) noexcept {
            // Screen-space importance heuristic: ratio of radius to distance.
            const float safeDist = std::max(distanceToCamera, 0.5f);
            const float coverage = radius / safeDist;
            if (distanceToCamera < 22.0f || coverage > 0.85f) {
                return MAX_TILE_SIZE; // 512x512 per face
            }
            if (distanceToCamera < 48.0f || coverage > 0.35f) {
                return 256;           // 256x256 per face
            }
            return MIN_TILE_SIZE;     // 128x128 per face
        }

        // Allocate a square tile of requested size, gracefully degrading down to MIN_TILE_SIZE
        // when the atlas becomes crowded. Returns invalid TileAllocation only if the entire
        // atlas is 100% saturated.
        TileAllocation AllocateTile(uint32_t desiredSize) {
            uint32_t trySize = std::clamp(desiredSize, MIN_TILE_SIZE, MAX_TILE_SIZE);
            while (trySize >= MIN_TILE_SIZE) {
                const uint32_t span = trySize / MIN_TILE_SIZE;
                TileAllocation alloc = TryPlaceSquare(span, trySize);
                if (alloc.valid) {
                    return alloc;
                }
                if (trySize == MIN_TILE_SIZE) break;
                trySize /= 2;
            }
            return TileAllocation{};
        }

        // Allocate all 6 faces of a point light at the same tile resolution (degrading together
        // if needed so there are never mismatched-resolution seams across a single cubemap).
        bool AllocatePointLight(uint32_t desiredSize, TileAllocation outFaces[6], uint32_t& outActualSize) {
            uint32_t trySize = std::clamp(desiredSize, MIN_TILE_SIZE, MAX_TILE_SIZE);
            while (trySize >= MIN_TILE_SIZE) {
                const uint32_t span = trySize / MIN_TILE_SIZE;
                std::vector<uint32_t> savedCells;
                savedCells.reserve(6);
                bool allPlaced = true;

                for (int f = 0; f < 6; ++f) {
                    uint32_t gx = 0, gy = 0;
                    if (FindFreeSquare(span, gx, gy)) {
                        MarkSquare(gx, gy, span, 1);
                        savedCells.push_back(gy * m_GridDim + gx);
                        outFaces[f] = MakeAllocation(gx * MIN_TILE_SIZE, gy * MIN_TILE_SIZE, trySize);
                    } else {
                        allPlaced = false;
                        break;
                    }
                }

                if (allPlaced) {
                    outActualSize = trySize;
                    return true;
                }

                // Roll back partial placement before degrading tile size
                for (uint32_t packed : savedCells) {
                    MarkSquare(packed % m_GridDim, packed / m_GridDim, span, 0);
                }
                if (trySize == MIN_TILE_SIZE) break;
                trySize /= 2;
            }

            for (int f = 0; f < 6; ++f) outFaces[f] = TileAllocation{};
            outActualSize = 0;
            return false;
        }

        // Compare a new frame's sorted point light list against the last baked atlas cache.
        // Returns true if the atlas matches 100% and rendering can be skipped entirely.
        bool CanReuseCache(const std::vector<LightKey>& keys, size_t geometryHash) const noexcept {
            if (!m_CacheValid || geometryHash != m_LastGeometryHash) return false;
            if (keys.size() != m_CachedKeys.size()) return false;
            for (size_t i = 0; i < keys.size(); ++i) {
                if (!keys[i].Matches(m_CachedKeys[i])) return false;
            }
            return true;
        }

        void CommitCache(std::vector<LightKey> keys, size_t geometryHash) {
            m_CachedKeys = std::move(keys);
            m_LastGeometryHash = geometryHash;
            m_CacheValid = true;
        }

        void InvalidateCache() noexcept {
            m_CacheValid = false;
            m_FullClearPending = true;
            m_CachedKeys.clear();
            m_TileCache.clear();
            m_LastGeometryHash = 0;
        }

        // Per-tile dirty tracking (Frostbite / Unity HDRP / Doom Eternal standard).
        // When a single character or light moves in a 50-light level, only the tiles
        // whose bounding sphere overlaps the movement (or whose allocation changed)
        // are cleared via scissor depth-clear and re-rendered.
        struct CachedTileState {
            uint32_t x = 0;
            uint32_t y = 0;
            uint32_t size = 0;
            LightKey key;
        };

        static uint64_t MakeTileID(uint32_t entityID, uint32_t face, bool isSpot) noexcept {
            return (static_cast<uint64_t>(entityID) << 4) | (isSpot ? 8ULL : (static_cast<uint64_t>(face) & 7ULL));
        }

        bool IsFullClearPending() const noexcept { return m_FullClearPending; }
        void ClearFullClearPending() noexcept { m_FullClearPending = false; }

        bool IsTileDirty(
            uint32_t entityID,
            uint32_t face,
            bool isSpot,
            uint32_t x,
            uint32_t y,
            uint32_t size,
            const LightKey& key,
            std::span<const glm::vec4> dirtySpheres
        ) const {
            if (m_FullClearPending) return true;
            const auto it = m_TileCache.find(MakeTileID(entityID, face, isSpot));
            if (it == m_TileCache.end()) return true;
            const CachedTileState& prev = it->second;
            if (prev.x != x || prev.y != y || prev.size != size) return true;
            if (!prev.key.Matches(key)) return true;

            // Check if any moved/added/removed shadow caster overlaps this light's sphere.
            for (const glm::vec4& s : dirtySpheres) {
                const glm::vec3 d = glm::vec3(s) - key.position;
                const float sumR = s.w + key.radius;
                if (glm::dot(d, d) <= sumR * sumR) {
                    return true;
                }
            }
            return false;
        }

        void CommitTileState(
            uint32_t entityID,
            uint32_t face,
            bool isSpot,
            uint32_t x,
            uint32_t y,
            uint32_t size,
            const LightKey& key
        ) {
            CachedTileState st;
            st.x = x;
            st.y = y;
            st.size = size;
            st.key = key;
            m_TileCache[MakeTileID(entityID, face, isSpot)] = st;
        }

        void PruneStaleTiles(const std::unordered_set<uint64_t>& activeIDs) {
            for (auto it = m_TileCache.begin(); it != m_TileCache.end(); ) {
                if (activeIDs.find(it->first) == activeIDs.end()) {
                    it = m_TileCache.erase(it);
                } else {
                    ++it;
                }
            }
        }

        uint32_t GetUsedCellCount() const noexcept { return m_UsedCells; }
        uint32_t GetTotalCellCount() const noexcept { return m_GridDim * m_GridDim; }
        float GetOccupancyRatio() const noexcept {
            const uint32_t total = GetTotalCellCount();
            return total > 0 ? static_cast<float>(m_UsedCells) / static_cast<float>(total) : 0.0f;
        }

    private:
        bool FindFreeSquare(uint32_t span, uint32_t& outGx, uint32_t& outGy) const noexcept {
            if (span == 0 || span > m_GridDim) return false;
            // Align search to `span` first for minimal fragmentation (buddy-like packing).
            for (uint32_t gy = 0; gy + span <= m_GridDim; gy += span) {
                for (uint32_t gx = 0; gx + span <= m_GridDim; gx += span) {
                    if (IsSquareFree(gx, gy, span)) {
                        outGx = gx;
                        outGy = gy;
                        return true;
                    }
                }
            }
            // Fallback to unaligned scan to fill remaining holes.
            for (uint32_t gy = 0; gy + span <= m_GridDim; ++gy) {
                for (uint32_t gx = 0; gx + span <= m_GridDim; ++gx) {
                    if (IsSquareFree(gx, gy, span)) {
                        outGx = gx;
                        outGy = gy;
                        return true;
                    }
                }
            }
            return false;
        }

        bool IsSquareFree(uint32_t gx, uint32_t gy, uint32_t span) const noexcept {
            for (uint32_t y = gy; y < gy + span; ++y) {
                const size_t row = static_cast<size_t>(y) * m_GridDim;
                for (uint32_t x = gx; x < gx + span; ++x) {
                    if (m_Occupancy[row + x] != 0) return false;
                }
            }
            return true;
        }

        void MarkSquare(uint32_t gx, uint32_t gy, uint32_t span, uint8_t value) noexcept {
            for (uint32_t y = gy; y < gy + span; ++y) {
                const size_t row = static_cast<size_t>(y) * m_GridDim;
                for (uint32_t x = gx; x < gx + span; ++x) {
                    uint8_t& cell = m_Occupancy[row + x];
                    if (cell == 0 && value != 0) ++m_UsedCells;
                    else if (cell != 0 && value == 0) --m_UsedCells;
                    cell = value;
                }
            }
        }

        TileAllocation TryPlaceSquare(uint32_t span, uint32_t pixelSize) {
            uint32_t gx = 0, gy = 0;
            if (!FindFreeSquare(span, gx, gy)) {
                return TileAllocation{};
            }
            MarkSquare(gx, gy, span, 1);
            return MakeAllocation(gx * MIN_TILE_SIZE, gy * MIN_TILE_SIZE, pixelSize);
        }

        TileAllocation MakeAllocation(uint32_t px, uint32_t py, uint32_t size) const noexcept {
            TileAllocation a;
            a.x = px;
            a.y = py;
            a.size = size;
            a.valid = true;

            const float invAtlas = 1.0f / static_cast<float>(m_AtlasSize);
            // Half-texel inset prevents PCF/bilinear filtering from bleeding across neighbor tiles.
            const float pad = 0.5f * invAtlas;
            const float uMin = static_cast<float>(px) * invAtlas + pad;
            const float vMin = static_cast<float>(py) * invAtlas + pad;
            const float span = static_cast<float>(size) * invAtlas - (2.0f * pad);
            a.uvRect = glm::vec4(uMin, vMin, span, span);
            return a;
        }

        uint32_t m_AtlasSize = DEFAULT_ATLAS_SIZE;
        uint32_t m_GridDim = DEFAULT_ATLAS_SIZE / MIN_TILE_SIZE;
        std::vector<uint8_t> m_Occupancy;
        uint32_t m_UsedCells = 0;

        bool m_CacheValid = false;
        bool m_FullClearPending = true;
        size_t m_LastGeometryHash = 0;
        std::vector<LightKey> m_CachedKeys;
        std::unordered_map<uint64_t, CachedTileState> m_TileCache;
    };

} // namespace Engivix
