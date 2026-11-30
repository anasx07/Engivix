#pragma once

#include "Engivix/Core.h"

#include <vector>
#include <unordered_map>
#include <mutex>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"

namespace Engivix::UI {

//-----------------------------------------------------------------------------
// CornerGeometryCache
// Creates and caches normalized geometry for corners.
// All shapes are generated with a unit radius (radius = 1.0) and origin (0,0)
// matching the inner corner point.
// Thread-safe: getMesh() uses a mutex to protect concurrent access.
//-----------------------------------------------------------------------------
class ENG_UI_CORE_API CornerGeometryCache {
public:
    static CornerGeometryCache& get();

    struct Mesh {
        std::vector<glm::vec2> vertices;
        std::vector<uint32_t> indices;
    };

    // Get cached mesh for a specific shape configuration (thread-safe)
    const Mesh& getMesh(CornerShape shape, int segments = 16, float shapeParam = 4.0f);

private:
    CornerGeometryCache() = default;

    struct CacheKey {
        CornerShape shape;
        int segments;
        float param;

        bool operator==(const CacheKey& other) const {
            return shape == other.shape && 
                   segments == other.segments && 
                   std::abs(param - other.param) < 0.001f;
        }
    };

    struct KeyHash {
        std::size_t operator()(const CacheKey& k) const {
            return std::hash<int>()(static_cast<int>(k.shape)) ^ 
                   (std::hash<int>()(k.segments) << 1) ^
                   (std::hash<float>()(k.param) << 2);
        }
    };

    mutable std::mutex m_mutex;
    std::unordered_map<CacheKey, Mesh, KeyHash> m_cache;

    // Generators
    Mesh generateRound(int segments);
    Mesh generateBevel();
    Mesh generateNotch(float param); // param = cut depth/size factor? Usually just bevel logic.
    Mesh generateScoop(int segments);
    Mesh generateSquircle(int segments, float exponent);
};

} // namespace Engivix::UI

