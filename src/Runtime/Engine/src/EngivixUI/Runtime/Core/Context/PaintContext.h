#pragma once

#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Geometry/FTransform2D.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include <chrono>
#include <cmath>

namespace Engivix::UI {

class FSlateWindowElementList;

// Drawing context passed to OnPaint
struct PaintContext {
    IUIRenderer& renderer;
    Geometry parentGeometry;
    mutable FSlateWindowElementList* elementList = nullptr;
    mutable uint32_t layerId = 0;
    
    // Clipping support - clips all drawing to the specified rectangle
    void pushClipRect(const glm::vec4& rect) const {
        renderer.pushClipRect(rect);
    }
    
    void pushClipRect(const Geometry& geo) const {
        // Use safe access pattern - skip clipping if geometry not valid
        if (const auto* render = geo.tryGetRender()) {
            glm::vec4 rect = {
                render->absolutePosition.x,
                render->absolutePosition.y,
                render->size.x,
                render->size.y
            };
            renderer.pushClipRect(rect);
        }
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
    
    // Visibility Culling: Check if widget bounds intersect visible area
    bool isInVisibleArea(const Geometry& widgetGeo) const {
        // Get current clip rect from renderer (if any)
        glm::vec4 clipRect = renderer.getCurrentClipRect();

        // If no clipping active, widget is visible
        if (clipRect.z <= 0 || clipRect.w <= 0) {
            return true;  // No clip = always visible
        }

        // Use safe access pattern - check if render geometry is valid
        const auto* render = widgetGeo.tryGetRender();
        if (!render) {
            // No valid render geometry - assume visible (will be rendered anyway)
            return true;
        }

        // AABB intersection test
        float widgetLeft = render->absolutePosition.x;
        float widgetTop = render->absolutePosition.y;
        float widgetRight = widgetLeft + render->size.x;
        float widgetBottom = widgetTop + render->size.y;

        float clipLeft = clipRect.x;
        float clipTop = clipRect.y;
        float clipRight = clipRect.x + clipRect.z;
        float clipBottom = clipRect.y + clipRect.w;

        // Check for intersection
        return !(widgetRight < clipLeft || widgetLeft > clipRight ||
                 widgetBottom < clipTop || widgetTop > clipBottom);
    }
    
    //-------------------------------------------------------------------------
    // Transform Stack (for hierarchical transforms)
    //-------------------------------------------------------------------------
    
    /// Push a local transform onto the stack
    void pushTransform(const FTransform2D& transform) const {
        renderer.pushTransform(transform);
    }
    
    /// Pop transform from the stack
    void popTransform() const {
        renderer.popTransform();
    }
    
    /// Get current composed world transform
    FTransform2D getCurrentTransform() const {
        return renderer.getCurrentTransform();
    }
    
    /// Transform a local rect to world space using current transform
    glm::vec4 transformRect(const glm::vec4& localRect) const {
        return renderer.getCurrentTransform().transformRect(localRect);
    }
    
    /// Transform a local point to world space
    glm::vec2 transformPoint(const glm::vec2& localPoint) const {
        return renderer.getCurrentTransform().transformPoint(localPoint);
    }
    
    //-------------------------------------------------------------------------
    // Focus Ring Drawing
    //-------------------------------------------------------------------------
    
    /// Draw a focus ring around a widget's bounds
    /// @param rect The widget's bounding rectangle {x, y, width, height}
    /// @param color Focus ring color
    /// @param width Line width
    /// @param offset Distance from widget edge
    /// @param cornerRadius Corner rounding (use 0 for sharp corners)
    void drawFocusRing(const glm::vec4& rect, 
                       const glm::vec4& color = {0.4f, 0.65f, 1.0f, 0.9f},
                       float width = 2.0f,
                       float offset = 2.0f,
                       float cornerRadius = 4.0f) const {
        const auto& style = GetGlobalFocusRingStyle();

        // Pulsating animation factor for breathing / glowing focus ring
        static auto startTime = std::chrono::steady_clock::now();
        auto now = std::chrono::steady_clock::now();
        float elapsed = std::chrono::duration<float>(now - startTime).count();
        float pulse = 0.5f + 0.5f * std::sin(elapsed * style.PulseSpeed);

        if (style.EnableGlow) {
            float glowSpread = style.GlowRadius + pulse * 2.0f;
            glm::vec4 glowRect = {
                rect.x - (offset + glowSpread * 0.5f),
                rect.y - (offset + glowSpread * 0.5f),
                rect.z + (offset + glowSpread * 0.5f) * 2.0f,
                rect.w + (offset + glowSpread * 0.5f) * 2.0f
            };
            glm::vec4 glowCol = style.GlowColor;
            glowCol.a *= (0.35f + 0.45f * pulse);
            renderer.drawRoundedRectOutline(glowRect, glowCol, cornerRadius + offset + glowSpread * 0.5f, glowSpread * 0.5f);
        }

        // Crisp inner ring with subtle breathing alpha
        glm::vec4 ringRect = {
            rect.x - offset,
            rect.y - offset,
            rect.z + offset * 2.0f,
            rect.w + offset * 2.0f
        };
        glm::vec4 animatedColor = color;
        animatedColor.a *= (0.80f + 0.20f * pulse);
        renderer.drawRoundedRectOutline(ringRect, animatedColor, cornerRadius + offset, width);
    }
    
    /// Draw focus ring using global style
    void drawFocusRingDefault(const glm::vec4& rect, float widgetCornerRadius = 0.0f) const {
        const auto& style = GetGlobalFocusRingStyle();
        float radius = style.UseWidgetRadius ? widgetCornerRadius : style.CornerRadius;
        drawFocusRing(rect, style.Color, style.Width, style.Offset, radius);
    }
    
    //-------------------------------------------------------------------------
    // Ripple Effect Drawing (Material Design)
    //-------------------------------------------------------------------------
    
    /// Draw a ripple effect circle
    /// @param origin The center point of the ripple (in absolute coordinates)
    /// @param radius Current radius of the ripple
    /// @param color Ripple color with alpha
    /// @param clipRect Widget bounds to clip the ripple (ripple should stay inside)
    void drawRipple(const glm::vec2& origin, float radius, 
                    const glm::vec4& color, const glm::vec4& clipRect) const {
        if (radius <= 0.0f || color.a <= 0.001f) return;
        
        // Push clip to keep ripple inside widget bounds
        pushClipRect(clipRect);
        
        // Draw filled circle for ripple using annulus sector (0 to 2PI)
        renderer.drawAnnulusSector(origin, 0.0f, radius, 0.0f, 6.283185f, color, 32);
        
        popClipRect();
    }
};

} // namespace Engivix::UI








