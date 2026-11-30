#pragma once

//=============================================================================
// FTransform2D.h - 2D Transform for widget rendering
//
// Provides composable transforms with position, scale, rotation, and pivot.
// Used by PaintContext to build a transform hierarchy during rendering.
//=============================================================================

#include <cassert>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cmath>

namespace Engivix::UI {

//-----------------------------------------------------------------------------
// FTransform2D - 2D Transform with position, scale, rotation, and pivot
//-----------------------------------------------------------------------------
struct FTransform2D {
    glm::vec2 position{0.0f, 0.0f};   // Local offset from parent
    glm::vec2 scale{1.0f, 1.0f};      // Local scale (multiplicative with parent)
    float rotation = 0.0f;             // Rotation in radians
    glm::vec2 pivot{0.0f, 0.0f};      // Pivot point for rotation (pixel offset from top-left)
    
    //-------------------------------------------------------------------------
    // Constructors
    //-------------------------------------------------------------------------
    
    FTransform2D() = default;
    
    explicit FTransform2D(const glm::vec2& pos) 
        : position(pos) {}
    
    FTransform2D(const glm::vec2& pos, const glm::vec2& scl)
        : position(pos), scale(scl) {}
    
    FTransform2D(const glm::vec2& pos, const glm::vec2& scl, float rot)
        : position(pos), scale(scl), rotation(rot) {}
    
    FTransform2D(const glm::vec2& pos, const glm::vec2& scl, float rot, const glm::vec2& piv)
        : position(pos), scale(scl), rotation(rot), pivot(piv) {}
    
    //-------------------------------------------------------------------------
    // Identity transform
    //-------------------------------------------------------------------------
    
    static FTransform2D Identity() {
        return FTransform2D();
    }
    
    bool isIdentity() const {
        return position == glm::vec2(0) && 
               scale == glm::vec2(1) && 
               rotation == 0.0f;
    }
    
    //-------------------------------------------------------------------------
    // Matrix conversion
    //-------------------------------------------------------------------------
    
    /// Convert to 3x3 transformation matrix for 2D operations
    glm::mat3 toMatrix() const {
        // Order: Translate to pivot -> Scale -> Rotate -> Translate back -> Translate to position
        float cosR = std::cos(rotation);
        float sinR = std::sin(rotation);
        
        // Combined matrix: T(position) * T(pivot) * R(rotation) * S(scale) * T(-pivot)
        float tx = position.x + pivot.x - (pivot.x * cosR - pivot.y * sinR) * scale.x - pivot.x + (pivot.x * cosR + pivot.y * sinR);
        float ty = position.y + pivot.y - (pivot.x * sinR + pivot.y * cosR) * scale.y - pivot.y + (-pivot.x * sinR + pivot.y * cosR);

        float data[9] = {
            scale.x * cosR,  scale.x * sinR, 0.0f,  // Col 0
            -scale.y * sinR, scale.y * cosR, 0.0f,  // Col 1
            tx,              ty,             1.0f   // Col 2 (Translation)
        };
        return glm::make_mat3(data);
    }
    
    /// Convert to 4x4 matrix for GPU (homogeneous coordinates)
    glm::mat4 toMatrix4() const {
        glm::mat3 m3 = toMatrix();
        const float* p = glm::value_ptr(m3);
        float data[16] = {
            p[0], p[1], 0.0f, 0.0f, // Col 0
            p[3], p[4], 0.0f, 0.0f, // Col 1
            0.0f, 0.0f, 1.0f, 0.0f, // Col 2
            p[6], p[7], 0.0f, 1.0f  // Col 3
        };
        return glm::make_mat4(data);
    }
    
    //-------------------------------------------------------------------------
    // Transform operations
    //-------------------------------------------------------------------------
    
    /// Compose this transform with a parent transform
    /// Result is: parent * this (this transform applied in parent's space)
    FTransform2D compose(const FTransform2D& parent) const {
        FTransform2D result;
        
        // Compose position (rotate and scale child position by parent, then add)
        float cosP = std::cos(parent.rotation);
        float sinP = std::sin(parent.rotation);
        
        result.position.x = parent.position.x + 
            (position.x * cosP - position.y * sinP) * parent.scale.x;
        result.position.y = parent.position.y + 
            (position.x * sinP + position.y * cosP) * parent.scale.y;
        
        // Compose scale (multiplicative)
        result.scale = parent.scale * scale;
        
        // Compose rotation (additive)
        result.rotation = parent.rotation + rotation;
        
        // Pivot stays local
        result.pivot = pivot;
        
        return result;
    }
    
    /// Transform a local point to world space
    glm::vec2 transformPoint(const glm::vec2& localPoint) const {
        float cosR = std::cos(rotation);
        float sinR = std::sin(rotation);
        
        // Translate to pivot, rotate, scale, translate back, then apply position
        glm::vec2 p = localPoint - pivot;
        glm::vec2 rotated = {
            p.x * cosR - p.y * sinR,
            p.x * sinR + p.y * cosR
        };
        glm::vec2 scaled = rotated * scale;
        return scaled + pivot + position;
    }
    
    /// Transform a local rect (x, y, w, h) to world space bounds
    /// For rotated transforms, returns axis-aligned bounding box
    glm::vec4 transformRect(const glm::vec4& localRect) const {
        // Get the four corners
        glm::vec2 corners[4] = {
            {localRect.x, localRect.y},
            {localRect.x + localRect.z, localRect.y},
            {localRect.x + localRect.z, localRect.y + localRect.w},
            {localRect.x, localRect.y + localRect.w}
        };
        
        // Transform each corner
        for (int i = 0; i < 4; ++i) {
            corners[i] = transformPoint(corners[i]);
        }
        
        // Find AABB
        glm::vec2 minP = corners[0];
        glm::vec2 maxP = corners[0];
        for (int i = 1; i < 4; ++i) {
            minP = glm::min(minP, corners[i]);
            maxP = glm::max(maxP, corners[i]);
        }
        
        return {minP.x, minP.y, maxP.x - minP.x, maxP.y - minP.y};
    }
    
    /// Inverse transform a world point to local space
    glm::vec2 inverseTransformPoint(const glm::vec2& worldPoint) const {
        float cosR = std::cos(-rotation);
        float sinR = std::sin(-rotation);
        
        // Reverse operations
        glm::vec2 p = worldPoint - position - pivot;
        glm::vec2 unscaled = p / scale;
        glm::vec2 unrotated = {
            unscaled.x * cosR - unscaled.y * sinR,
            unscaled.x * sinR + unscaled.y * cosR
        };
        return unrotated + pivot;
    }
    
    //-------------------------------------------------------------------------
    // Builder pattern setters
    //-------------------------------------------------------------------------
    
    FTransform2D& setPosition(const glm::vec2& pos) { position = pos; return *this; }
    FTransform2D& setScale(const glm::vec2& scl) { scale = scl; return *this; }
    FTransform2D& setScale(float uniformScale) { scale = {uniformScale, uniformScale}; return *this; }
    FTransform2D& setRotation(float rad) { rotation = rad; return *this; }
    FTransform2D& setRotationDegrees(float deg) { rotation = glm::radians(deg); return *this; }
    FTransform2D& setPivot(const glm::vec2& piv) { pivot = piv; return *this; }
    
    //-------------------------------------------------------------------------
    // Operators
    //-------------------------------------------------------------------------
    
    bool operator==(const FTransform2D& other) const {
        return position == other.position && 
               scale == other.scale && 
               rotation == other.rotation &&
               pivot == other.pivot;
    }
    
    bool operator!=(const FTransform2D& other) const {
        return !(*this == other);
    }
};

} // namespace Engivix::UI
