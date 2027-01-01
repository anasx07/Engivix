#include "CornerGeometryCache.h"
#include <algorithm>
#include <cmath>

namespace Engivix::UI {

// Helpers
static const float PI = 3.14159265359f;
static const float HALF_PI = PI * 0.5f;

CornerGeometryCache& CornerGeometryCache::get() {
    static CornerGeometryCache instance;
    return instance;
}

const CornerGeometryCache::Mesh& CornerGeometryCache::getMesh(CornerShape shape, int segments, float shapeParam) {
    std::lock_guard<std::mutex> lock(m_mutex);

    segments = std::clamp(segments, 1, 128);
    shapeParam = std::isfinite(shapeParam) ? std::clamp(shapeParam, 0.1f, 32.0f) : 4.0f;

    CacheKey key{shape, segments, shapeParam};
    
    // Check cache
    auto it = m_cache.find(key);
    if (it != m_cache.end()) {
        return it->second;
    }
    
    // Generate
    Mesh mesh;
    switch (shape) {
        case CornerShape::Round:
            mesh = generateRound(segments);
            break;
        case CornerShape::Bevel:
            mesh = generateBevel();
            break;
        case CornerShape::Notch:
            mesh = generateNotch(shapeParam);
            break;
        case CornerShape::Scoop:
            mesh = generateScoop(segments);
            break;
        case CornerShape::Squircle:
            mesh = generateSquircle(segments, shapeParam);
            break;
    }
    
    // Store
    return m_cache.emplace(key, std::move(mesh)).first->second;
}

CornerGeometryCache::Mesh CornerGeometryCache::generateRound(int segments) {
    Mesh mesh;
    // Fan from (0,0) - which is the corner center (radius distance from edge)
    // Actually, for "normalized" corner, we want the OUTER curve.
    // If we draw a rounded rect, we often draw central quad + 4 corners.
    // Normalized corner fits in [0,1]x[0,1] box.
    // Top-Right corner: Center is (0,0)? Or (0,0) is inner corner?
    // Let's convention: (0,0) is the CENTER of the corner arc.
    // So the corner vertex is at (0,0), and the arc goes from (1,0) to (0,1)?
    // No.
    // 
    // Top-Left corner of a rect at (0,0) with radius R.
    // Center of arc is (R, R).
    // Arc goes from (0, R) to (R, 0).
    //
    // Normalized Cache: Center at (0,0). Arc radius 1.
    // Fan covers the quadrant.
    // Used for all 4 corners by rotation.
    // 
    // Standard Quadrant: Top-Right (0 to 90 degrees / 0 to PI/2).
    // Points on circle.
    // Center (0,0) is the pivot.
    // Vertices: (0,0), then arc points.
    
    mesh.vertices.push_back({0, 0}); // Center pivot
    
    for (int i = 0; i <= segments; ++i) {
        float theta = (float)i / segments * HALF_PI;
        // Top-Right quadrant: cos, sin are positive.
        // But in Screen Space Y is down.
        // Let's generate standard arithmetic quadrant I (X+, Y+) and handle rotation in renderer.
        float x = std::cos(theta);
        float y = std::sin(theta); 
        mesh.vertices.push_back({x, y});
    }
    
    // Indices (Fan)
    for (int i = 0; i < segments; ++i) {
        mesh.indices.push_back(0);
        mesh.indices.push_back(i + 1);
        mesh.indices.push_back(i + 2);
    }
    
    return mesh;
}

CornerGeometryCache::Mesh CornerGeometryCache::generateBevel() {
    Mesh mesh;
    // Simple triangle?
    // (0,0), (1,0), (0,1)
    // Bevel is a diagonal cut.
    // Wait, Bevel REMOVES the corner.
    // A standard rect has a "Sharp" corner at (1,1) relative to center?
    //
    // If we draw Procedural Geometry:
    // We fill the "inside" of the shape.
    // The "Bevel" shape fills the area bounded by the cut.
    // 
    // Defined by normalized radius 1.
    // Points: (0,0) -> Center.
    // (1,0) -> Edge point 1.
    // (0,1) -> Edge point 2.
    // Triangle (0,0)-(1,0)-(0,1) IS the bevel corner filler.
    // The cut line is from (1,0) to (0,1).
    // Everything "beyond" that line is empty (bevel cut).
    
    mesh.vertices.push_back({0, 0});
    mesh.vertices.push_back({1, 0});
    mesh.vertices.push_back({0, 1});
    
    mesh.indices.push_back(0);
    mesh.indices.push_back(1);
    mesh.indices.push_back(2);
    
    return mesh;
}

CornerGeometryCache::Mesh CornerGeometryCache::generateNotch(float param) {
    Mesh mesh;
    // Notch is a rectangular cut into the corner.
    // param controls the notch depth (0.0 = no notch/bevel, 1.0 = full L-shape)
    // Clamp to valid range
    float depth = std::clamp(param, 0.1f, 0.9f);
    
    // Vertices:
    // 0: (0,0) Center
    // 1: (1,0) Right edge
    // 2: (depth, depth) Notch inner corner
    // 3: (0,1) Top edge
    
    mesh.vertices.push_back({0, 0});
    mesh.vertices.push_back({1, 0});
    mesh.vertices.push_back({depth, depth}); // Use param for notch depth
    mesh.vertices.push_back({0, 1});
    
    // 2 Triangles: 0-1-2, 0-2-3
    mesh.indices.push_back(0);
    mesh.indices.push_back(1);
    mesh.indices.push_back(2);
    
    mesh.indices.push_back(0);
    mesh.indices.push_back(2);
    mesh.indices.push_back(3);
    
    return mesh;
}

CornerGeometryCache::Mesh CornerGeometryCache::generateScoop(int segments) {
    Mesh mesh;
    // Scoop is an INVERTED round.
    // Concave arc.
    // Center (0,0).
    // Edges (1,0) and (0,1).
    // Arc goes INWARD towards (0,0) but not reaching it?
    // 
    // Usually "Scoop" means the corner is "bitten".
    // Drawn as:
    // (0,0)
    // (1,0)
    // Arc from (1,0) curving TOWARDS (0,0) or (1,1)?
    // Inverse Arc center is at (1,1)?
    //
    // Let's assume Scallop/Scoop.
    // Arc center at (1,1) radius 1.
    // Points from (1,0) to (0,1).
    // This removes the corner.
    // The FILLED area is the rest.
    //
    // Vertices: (0,0), then the arc points?
    // Arc from (1,0) -> (0,1) centered at (1,1).
    // Wait, if centered at (1,1), dist((1,0), (1,1)) = 1.
    // dist((0,1), (1,1)) = 1.
    // Yes.
    // So we trace arc from (1,0) to (0,1) around (1,1).
    
    mesh.vertices.push_back({0, 0});
    
    // Fan? No, it's concave.
    // We need to support concave mesh or fan from (0,0).
    // (0,0) connects to all arc points.
    // Arc points: P(t) = (1,1) + (cos(t), sin(t)) * 1?
    // Angle range:
    // (1,0) corresponds to -90 deg (-PI/2) relative to (1,1)?
    // (1,0) - (1,1) = (0, -1). Yes, -PI/2 (270).
    // (0,1) - (1,1) = (-1, 0). Yes, PI (180).
    // So angle from 270 down to 180.
    
    for (int i = 0; i <= segments; ++i) {
        float t = (float)i / segments;
        // Angle from -PI/2 to -PI.
        float theta = -HALF_PI - (t * HALF_PI); 
        
        float x = 1.0f + std::cos(theta);
        float y = 1.0f + std::sin(theta);
        mesh.vertices.push_back({x, y});
    }
    
    // Fan from 0,0
    for (int i = 0; i < segments; ++i) {
        mesh.indices.push_back(0);
        mesh.indices.push_back(i + 1);
        mesh.indices.push_back(i + 2);
    }
    
    return mesh;
}

CornerGeometryCache::Mesh CornerGeometryCache::generateSquircle(int segments, float exponent) {
    Mesh mesh;
    // Superellipse: |x|^n + |y|^n = 1
    // For rendering the corner FILL, we need to cover the entire corner box.
    // Strategy: Fan from (0,0) to:
    //   1. Start at (1, 0) - right edge
    //   2. Trace the squircle curve inward toward (0.7, 0.7) region
    //   3. End at (0, 1) - top edge
    // But this leaves a gap between the squircle curve and the (1,1) corner.
    //
    // Better strategy: Use a different mesh topology.
    // Draw the squircle as the OUTER boundary of the fill region.
    // Fan from internal center to the squircle curve points.
    
    // For now, keep the simple fan but ensure vertices hit (1,0) and (0,1) exactly
    mesh.vertices.push_back({0, 0});  // Center of fan
    
    float power = 2.0f / exponent;
    
    // Ensure first vertex is exactly (1, 0)
    mesh.vertices.push_back({1.0f, 0.0f});
    
    for (int i = 1; i < segments; ++i) {
        float theta = (float)i / segments * HALF_PI;
        
        float c = std::cos(theta);
        float s = std::sin(theta);
        
        float x = std::pow(c, power);
        float y = std::pow(s, power);
        
        mesh.vertices.push_back({x, y});
    }
    
    // Ensure last vertex is exactly (0, 1)
    mesh.vertices.push_back({0.0f, 1.0f});
    
    for (int i = 0; i < segments; ++i) {
        mesh.indices.push_back(0);
        mesh.indices.push_back(i + 1);
        mesh.indices.push_back(i + 2);
    }
    
    return mesh;
}

} // namespace Engivix::UI
