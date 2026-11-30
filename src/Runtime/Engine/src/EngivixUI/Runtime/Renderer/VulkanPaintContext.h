#pragma once

//=============================================================================
// VulkanPaintContext.h - Paint context for Vulkan UI rendering
//
// Equivalent to PaintContext but for VulkanUIRenderer.
//=============================================================================

#include "EngivixUI/Runtime/Core/Base/SWidget.h"  // For Geometry
#include "VulkanUIRenderer.h"

namespace Engivix::UI {

// Forward declaration
struct Geometry;

//-----------------------------------------------------------------------------
// VulkanPaintContext - Drawing context for Vulkan-based widget painting
//-----------------------------------------------------------------------------
struct VulkanPaintContext {
    VulkanUIRenderer& renderer;
    Geometry parentGeometry;
    
    // Clipping support
    void pushClipRect(const glm::vec4& rect) const {
        renderer.pushClipRect(rect);
    }
    
    void pushClipRect(const Geometry& geo) const {
        glm::vec4 rect = {
            geo.absolutePosition.x, 
            geo.absolutePosition.y,
            geo.absolutePosition.x + geo.size.x,
            geo.absolutePosition.y + geo.size.y
        };
        renderer.pushClipRect(rect);
    }

    void pushClipShape(const glm::vec4& rect, const CornerSpec& corners) const {
        renderer.pushClipShape(rect, corners);
    }
    
    void popClipRect() const {
        renderer.popClipRect();
    }

    void popClipShape() const {
        renderer.popClipShape();
    }
};

} // namespace Engivix::UI




