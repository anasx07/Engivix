#pragma once

#include <cassert>
#include <assert.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include "EngivixUI/Runtime/Core/Utilities/UIAssert.h"

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// Alignment enums (moved from SWidget.h to avoid circular dependency)
enum class HAlign {
    Left,
    Center,
    Right,
    Fill
};

enum class VAlign {
    Top,
    Center,
    Bottom,
    Fill
};

// Helper for handling XYWH vs LTRB coordinates explicitly
struct FRect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;

    //-------------------------------------------------------------------------
    // Constructors
    //-------------------------------------------------------------------------

    FRect() = default;
    FRect(float x_, float y_, float w, float h) : x(x_), y(y_), width(w), height(h) {}
    FRect(const glm::vec2& pos, const glm::vec2& size) : x(pos.x), y(pos.y), width(size.x), height(size.y) {}
    explicit FRect(const glm::vec4& v) : x(v.x), y(v.y), width(v.z), height(v.w) {}

    //-------------------------------------------------------------------------
    // Accessors
    //-------------------------------------------------------------------------

    float left() const { return x; }
    float top() const { return y; }
    float right() const { return x + width; }
    float bottom() const { return y + height; }

    glm::vec2 position() const { return {x, y}; }
    glm::vec2 size() const { return {width, height}; }
    glm::vec2 center() const { return {x + width * 0.5f, y + height * 0.5f}; }

    glm::vec2 topLeft() const { return {x, y}; }
    glm::vec2 topRight() const { return {right(), y}; }
    glm::vec2 bottomLeft() const { return {x, bottom()}; }
    glm::vec2 bottomRight() const { return {right(), bottom()}; }

    //-------------------------------------------------------------------------
    // Conversions
    //-------------------------------------------------------------------------

    /// Convert to glm::vec4 as (x, y, width, height)
    glm::vec4 toVec4() const { return {x, y, width, height}; }
    glm::vec4 toXYWH() const { return toVec4(); }

    /// Convert to glm::vec4 as (left, top, right, bottom)
    glm::vec4 toLTRB() const { return {x, y, right(), bottom()}; }

    //-------------------------------------------------------------------------
    // Hit Testing
    //-------------------------------------------------------------------------

    bool contains(const glm::vec2& point) const {
        return point.x >= x && point.x < right() &&
               point.y >= y && point.y < bottom();
    }

    bool contains(float px, float py) const {
        return contains({px, py});
    }

    bool containsInclusive(const glm::vec2& point) const {
        return point.x >= x && point.x <= right() &&
               point.y >= y && point.y <= bottom();
    }

    //-------------------------------------------------------------------------
    // Intersection & Union
    //-------------------------------------------------------------------------

    bool intersects(const FRect& other) const {
        return !(right() <= other.x || other.right() <= x ||
                 bottom() <= other.y || other.bottom() <= y);
    }

    FRect intersection(const FRect& other) const {
        float l = std::max(x, other.x);
        float t = std::max(y, other.y);
        float r = std::min(right(), other.right());
        float b = std::min(bottom(), other.bottom());

        if (r <= l || b <= t) return FRect(); // Empty
        return FRect(l, t, r - l, b - t);
    }

    FRect unionWith(const FRect& other) const {
        if (width <= 0 || height <= 0) return other;
        if (other.width <= 0 || other.height <= 0) return *this;

        float l = std::min(x, other.x);
        float t = std::min(y, other.y);
        float r = std::max(right(), other.right());
        float b = std::max(bottom(), other.bottom());
        return FRect(l, t, r - l, b - t);
    }

    //-------------------------------------------------------------------------
    // Transformations
    //-------------------------------------------------------------------------

    FRect translated(float dx, float dy) const {
        return FRect(x + dx, y + dy, width, height);
    }

    FRect translated(const glm::vec2& delta) const {
        return translated(delta.x, delta.y);
    }

    FRect inflated(float amount) const {
        return FRect(x - amount, y - amount, width + 2*amount, height + 2*amount);
    }

    FRect inflated(float h, float v) const {
        return FRect(x - h, y - v, width + 2*h, height + 2*v);
    }

    FRect deflated(float amount) const {
        return inflated(-amount);
    }

    FRect scaled(float factor) const {
        return FRect(x * factor, y * factor, width * factor, height * factor);
    }

    //-------------------------------------------------------------------------
    // Validation
    //-------------------------------------------------------------------------

    bool isEmpty() const { return width <= 0 || height <= 0; }
    bool isValid() const { return width > 0 && height > 0; }

    //-------------------------------------------------------------------------
    // Static Factories
    //-------------------------------------------------------------------------

    static FRect fromLTRB(float left, float top, float right, float bottom) {
        return FRect(left, top, right - left, bottom - top);
    }

    static FRect fromPosSize(const glm::vec2& pos, const glm::vec2& size) {
        return FRect(pos, size);
    }

    static FRect fromCenterSize(const glm::vec2& center, const glm::vec2& size) {
        return FRect(center.x - size.x * 0.5f, center.y - size.y * 0.5f, size.x, size.y);
    }

    //-------------------------------------------------------------------------
    // Operators
    //-------------------------------------------------------------------------

    bool operator==(const FRect& other) const {
        return x == other.x && y == other.y &&
               width == other.width && height == other.height;
    }

    bool operator!=(const FRect& other) const {
        return !(*this == other);
    }
};

// Convenience alias matching user's naming preference
using Rect = FRect;

// ============================================================================
// NEW TWO-PHASE GEOMETRY SYSTEM
// ============================================================================

/// Widget lifecycle states - tracks when geometry is valid
enum class WidgetLifecycle : uint8_t {
    /// Initial invalid state
    None = 0,

    /// Widget has been constructed but not yet attached to a parent
    Created,

    /// Widget's construct() method has been called
    Constructed,

    /// Widget has been added to a parent widget
    Attached,

    /// Widget needs layout recalculation
    LayoutDirty,

    /// Widget layout has been computed, render geometry is valid
    LayoutValid
};

/// Phase 1: Local Geometry (relative to parent)
/// This is always valid after widget construction and doesn't require layout
struct LocalGeometry {
    /// Position relative to parent widget's content area
    glm::vec2 localPosition{0, 0};

    /// Desired size of the widget
    glm::vec2 size{0, 0};

    /// Scale factor
    float scale = 1.0f;

    /// Padding applied by parent
    FMargin padding{0};

    /// Horizontal alignment in parent slot
    HAlign horizontalAlignment = HAlign::Fill;

    /// Vertical alignment in parent slot
    VAlign verticalAlignment = VAlign::Fill;

    /// Default constructor
    LocalGeometry() = default;

    /// Convenience constructor
    LocalGeometry(const glm::vec2& pos, const glm::vec2& sz, float sc = 1.0f)
        : localPosition(pos), size(sz), scale(sc) {}

    /// Equality operator
    bool operator==(const LocalGeometry& other) const {
        return localPosition == other.localPosition &&
               size == other.size &&
               scale == other.scale;
    }

    bool operator!=(const LocalGeometry& other) const {
        return !(*this == other);
    }
};

/// Phase 2: Render Geometry (absolute coordinates)
/// This is only valid after layout has been computed
struct RenderGeometry {
    /// Absolute position in screen space (computed during layout)
    glm::vec2 absolutePosition{0, 0};

    /// Final size after layout
    glm::vec2 size{0, 0};

    /// Scale factor
    float scale = 1.0f;

    /// World transformation matrix (for rendering)
    glm::mat4 worldTransform{1};

    /// Flag indicating if render geometry has been computed
    bool isValid = false;

    /// Default constructor
    RenderGeometry() = default;

    /// Convenience constructor
    RenderGeometry(const glm::vec2& absPos, const glm::vec2& sz, float sc = 1.0f)
        : absolutePosition(absPos), size(sz), scale(sc) {}

    /// Get the bounding rectangle in screen space
    FRect toRect() const {
        return FRect::fromPosSize(absolutePosition, size);
    }

    /// Get the center point in screen space
    glm::vec2 center() const {
        return absolutePosition + size * 0.5f;
    }

    /// Check if a point (in screen space) is within this geometry
    bool contains(const glm::vec2& screenPoint) const {
        return screenPoint.x >= absolutePosition.x &&
               screenPoint.x < absolutePosition.x + size.x &&
               screenPoint.y >= absolutePosition.y &&
               screenPoint.y < absolutePosition.y + size.y;
    }

    /// Check if a point (in local space) is within this geometry
    bool containsLocal(const glm::vec2& localPoint) const {
        return localPoint.x >= 0 && localPoint.x < size.x &&
               localPoint.y >= 0 && localPoint.y < size.y;
    }

    /// Transform a local point to screen space
    glm::vec2 localToScreen(const glm::vec2& localPoint) const {
        return absolutePosition + localPoint;
    }

    /// Transform a screen point to local space
    glm::vec2 screenToLocal(const glm::vec2& screenPoint) const {
        return screenPoint - absolutePosition;
    }

    /// Equality operator
    bool operator==(const RenderGeometry& other) const {
        return absolutePosition == other.absolutePosition &&
               size == other.size &&
               scale == other.scale &&
               isValid == other.isValid;
    }

    bool operator!=(const RenderGeometry& other) const {
        return !(*this == other);
    }
};

/// Combined Geometry struct for convenience
/// Maintains backward compatibility while adding explicit lifecycle tracking
///
/// The geometry is stored in two phases:
/// 1. Local Geometry: Position and size relative to parent widget (always valid after attachment)
/// 2. Render Geometry: Absolute screen position and final size (valid only after layout)
///
/// This two-phase approach enables proper layout computation while maintaining
/// backward compatibility with existing code.
/**
 * Geometry - Represents the physical layout of a widget in two phases.
 * 
 * THE TWO-PHASE SYSTEM:
 * 1. Local Phase (Phase 1): During `computeDesiredSize()`, we determine what space a widget
 *    WANTS to occupy relative to its own coordinate system.
 * 2. Render Phase (Phase 2): During `arrangeChildren()`, the parent determines exactly 
 *    WHERE the widget will be placed in screen space (Absolute Coordinates).
 * 
 * LIFECYCLE & VALIDITY:
 * - A Geometry object is "Invalid" until it has passed through the Render Phase.
 * - `isValid()` or `isRenderValid()` should be checked before accessing absolute screen coordinates.
 * - `lifecycle` tracks the progression from `Uninitialized` -> `LocalValid` -> `LayoutValid`.
 * 
 * Use the convenience accessors (size(), absolutePosition(), etc.) for safer access.
 */
struct Geometry {
    /// Render geometry (absolute screen coordinates)
    /// Only valid after layout has been performed (check: isRenderValid() or lifecycle == LayoutValid)
    RenderGeometry render;

    /// Local geometry (relative to parent widget)
    /// Always valid after the widget has been attached to the widget tree
    LocalGeometry local;

    /// Widget lifecycle state
    WidgetLifecycle lifecycle = WidgetLifecycle::Created;

    /// Default constructor
    Geometry() = default;

    /// Backward compatibility constructor for code using {position, size} pattern
    Geometry(const glm::vec2& pos, const glm::vec2& sz, float sc = 1.0f) 
        : render(pos, sz, sc) {
        render.isValid = true;
        lifecycle = WidgetLifecycle::LayoutValid;
    }

    // --- Modern Accessors (Preferred) ---

    /** Checks if the geometry has been processed by the layout engine and has valid screen coordinates. */
    bool isValid() const { return lifecycle == WidgetLifecycle::LayoutValid; }
    bool isRenderValid() const { return isValid(); }

    /** Returns the absolute screen position. Assert/Check isValid() before use. */
    const glm::vec2& absolutePosition() const { return render.absolutePosition; }
    
    /** Returns the widget size. */
    const glm::vec2& size() const { return render.size; }
    
    /** Returns the current render scale (DPI aware). */
    float scale() const { return render.scale; }

    /** Converts the geometry to a rectangle [x, y, w, h]. */
    glm::vec4 toRect() const { return {render.absolutePosition.x, render.absolutePosition.y, render.size.x, render.size.y}; }

    /** Checks if a point in absolute screen space is within this widget's bounds. */
    bool contains(const glm::vec2& screenPoint) const { return render.contains(screenPoint); }

    /** Transforms a point from absolute screen space to this widget's local space. */
    glm::vec2 screenToLocal(const glm::vec2& screenPoint) const { return render.screenToLocal(screenPoint); }

    /** Transforms a point from this widget's local space to absolute screen space. */
    glm::vec2 localToScreen(const glm::vec2& localPoint) const { return render.localToScreen(localPoint); }


    // --- Lifecycle Methods ---
    
    /** Get local geometry. Required by layout system. */
    const LocalGeometry& getLocal() const { return local; }
    LocalGeometry& getLocal() { return local; }

    /** Get render geometry. Required by layout system. */
    const RenderGeometry& getRender() const { return render; }
    RenderGeometry& getRender() { return render; }
    
    /** Try to get render geometry. Returns nullptr if not yet valid. */
    const RenderGeometry* tryGetRender() const {
        return isValid() ? &render : nullptr;
    }

    /** Assert that render geometry is valid. */
    void assertRenderValid() const {
        if (!isValid()) {
            __debugbreak();
        }
    }
    
    /** Get render or fall back to a geometry based on local. Returns the render if valid. */
    const RenderGeometry& getRenderOrLocal() const {
        // If render is valid, use it. Otherwise, this is a design-time fallback.
        // In practice, this should always return render after layout.
        return render;
    }

    /** Mark layout as dirty (needs recalculation) */
    void invalidateLayout() {
        lifecycle = WidgetLifecycle::LayoutDirty;
        render.isValid = false;
    }

    /** Mark layout as valid (layout has been computed) */
    void markLayoutValid() {
        lifecycle = WidgetLifecycle::LayoutValid;
        render.isValid = true;
    }

    /// Equality operator
    bool operator==(const Geometry& other) const {
        return local == other.local &&
               render == other.render &&
               lifecycle == other.lifecycle;
    }

    bool operator!=(const Geometry& other) const {
        return !(*this == other);
    }
};

// ============================================================================
// HELPER FUNCTIONS
// ============================================================================

/// Compute render geometry from local geometry and parent render geometry
inline RenderGeometry computeRenderGeometry(
    const LocalGeometry& local,
    const RenderGeometry& parentRender
) {
    RenderGeometry render;
    render.absolutePosition = parentRender.absolutePosition + local.localPosition;
    render.size = local.size;
    render.scale = local.scale * parentRender.scale;
    render.isValid = true;

    // Compute world transform
    // Translation to absolute position
    glm::mat4 translation = glm::translate(glm::mat4(1),
        glm::vec3(render.absolutePosition, 0));
    // Scale
    glm::mat4 scaleMatrix = glm::scale(glm::mat4(1),
        glm::vec3(render.scale, render.scale, 1));
    render.worldTransform = translation * scaleMatrix;

    return render;
}

/// Transform a point from local to screen coordinates
inline glm::vec2 localToScreen(
    const glm::vec2& localPoint,
    const RenderGeometry& geo
) {
    return geo.localToScreen(localPoint);
}

/// Transform a point from screen to local coordinates
inline glm::vec2 screenToLocal(
    const glm::vec2& screenPoint,
    const RenderGeometry& geo
) {
    return geo.screenToLocal(screenPoint);
}

} // namespace Engivix::UI



