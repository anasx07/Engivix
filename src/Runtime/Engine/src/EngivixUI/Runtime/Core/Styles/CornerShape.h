#pragma once

#include <glm/glm.hpp>
#include <algorithm>

namespace Engivix::UI {

//-----------------------------------------------------------------------------
// Supported Corner Shapes
//-----------------------------------------------------------------------------
enum class CornerShape {
    Sharp,      // Explicit sharp corner (90-degree angle)
    Round,      // Classic rounded corner (default)
    Bevel,      // Straight diagonal cut
    Notch,      // Inward rectangular cut
    Scoop,      // Inward curved cut
    Squircle    // Superellipse-based continuous curve
};

//-----------------------------------------------------------------------------
// Per-Corner Configuration
//-----------------------------------------------------------------------------
struct CornerSpec {
    struct Corner {
        CornerShape shape = CornerShape::Round;
        float radius = 0.0f; // Radius in pixels (0 = sharp)
        
        // Shape-specific parameters:
        // Squircle exponent: usually 4.0 or more. 2.0 = Circle.
        // Bevel/Notch: radius controls the cut size.
        float shapeParam = 4.0f; 

        bool isSharp() const { return shape == CornerShape::Sharp || radius <= 0.001f; }
        
        bool operator==(const Corner& other) const {
            return shape == other.shape && 
                   std::abs(radius - other.radius) < 0.001f &&
                   std::abs(shapeParam - other.shapeParam) < 0.001f;
        }
        bool operator!=(const Corner& other) const { return !(*this == other); }
    };

    Corner topLeft;
    Corner topRight;
    Corner bottomRight;
    Corner bottomLeft;

    //-------------------------------------------------------------------------
    // Constructors & Factories
    //-------------------------------------------------------------------------
    
    CornerSpec() = default;

    // Uniform radius, default shape (Round)
    explicit CornerSpec(float uniformRadius) {
        uniform(uniformRadius);
    }

    // Uniform radius and shape
    CornerSpec(CornerShape shape, float radius) {
        uniform(shape, radius);
    }
    
    //-------------------------------------------------------------------------
    // Setters (fluent API)
    //-------------------------------------------------------------------------

    CornerSpec& uniform(float radius) {
        return uniform(CornerShape::Round, radius);
    }

    CornerSpec& uniform(CornerShape shape, float radius, float param = 4.0f) {
        topLeft = {shape, radius, param};
        topRight = {shape, radius, param};
        bottomRight = {shape, radius, param};
        bottomLeft = {shape, radius, param};
        return *this;
    }
    
    // Set individual radii (TopLeft, TopRight, BottomRight, BottomLeft)
    CornerSpec& setRadii(float tl, float tr, float br, float bl) {
        topLeft.radius = tl;
        topRight.radius = tr;
        bottomRight.radius = br;
        bottomLeft.radius = bl;
        return *this;
    }
    
    // Per-corner fluent setters
    CornerSpec& setTopLeft(CornerShape shape, float radius, float param = 4.0f) {
        topLeft = {shape, radius, param};
        return *this;
    }
    
    CornerSpec& setTopRight(CornerShape shape, float radius, float param = 4.0f) {
        topRight = {shape, radius, param};
        return *this;
    }
    
    CornerSpec& setBottomRight(CornerShape shape, float radius, float param = 4.0f) {
        bottomRight = {shape, radius, param};
        return *this;
    }
    
    CornerSpec& setBottomLeft(CornerShape shape, float radius, float param = 4.0f) {
        bottomLeft = {shape, radius, param};
        return *this;
    }

    //-------------------------------------------------------------------------
    // Helpers
    //-------------------------------------------------------------------------
    
    bool isUniform() const {
        return topLeft == topRight && topRight == bottomRight && bottomRight == bottomLeft;
    }
    
    bool isSharp() const {
        return topLeft.isSharp() && topRight.isSharp() && 
               bottomRight.isSharp() && bottomLeft.isSharp();
    }
    
    // Get uniform radius (uses topLeft, assumes uniform)
    float getRadius() const { return topLeft.radius; }
    
    // Check if any corner uses complex shapes (anything other than Round or Sharp)
    // Useful for optimization if we have a fast-path for simple rounded rects
    bool hasComplexShapes() const {
        auto isSimple = [](CornerShape s) { 
            return s == CornerShape::Round || s == CornerShape::Sharp; 
        };
        return !isSimple(topLeft.shape) || !isSimple(topRight.shape) ||
               !isSimple(bottomRight.shape) || !isSimple(bottomLeft.shape);
    }
    
    //-------------------------------------------------------------------------
    // Animation / Interpolation
    //-------------------------------------------------------------------------
    
    /// Lerp a single corner (radius and param interpolated, shape from 'a' if t < 0.5, else 'b')
    static Corner lerpCorner(const Corner& a, const Corner& b, float t) {
        Corner result;
        result.shape = (t < 0.5f) ? a.shape : b.shape;
        result.radius = a.radius + (b.radius - a.radius) * t;
        result.shapeParam = a.shapeParam + (b.shapeParam - a.shapeParam) * t;
        return result;
    }
    
    /// Lerp between two corner specs for smooth transitions (e.g., hover animations)
    static CornerSpec lerp(const CornerSpec& a, const CornerSpec& b, float t) {
        CornerSpec result;
        result.topLeft = lerpCorner(a.topLeft, b.topLeft, t);
        result.topRight = lerpCorner(a.topRight, b.topRight, t);
        result.bottomRight = lerpCorner(a.bottomRight, b.bottomRight, t);
        result.bottomLeft = lerpCorner(a.bottomLeft, b.bottomLeft, t);
        return result;
    }
};

} // namespace Engivix::UI
