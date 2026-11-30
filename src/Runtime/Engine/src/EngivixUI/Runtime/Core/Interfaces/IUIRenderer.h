#pragma once
#include "Engivix/Core/Ref.h"

//=============================================================================
// IUIRenderer.h - Abstract interface for UI rendering
//
// Allows EngivixUI widgets to render via either OpenGL (UIRenderer) or 
// Vulkan (VulkanUIRenderer) backends.
//=============================================================================

#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Geometry/FTransform2D.h"
#include <vector>
#include <cstdint>
#include <string>
#include <memory>
#include "EngivixUI/Runtime/Core/Styles/CornerShape.h"

namespace Engivix::UI {

class DynamicUIAtlas;
class SWidget;
struct Geometry;
class FSlateWindowElementList;
//-----------------------------------------------------------------------------
// TextureHandle - Backend-agnostic texture reference
// 
// For OpenGL: cast to/from unsigned int (GLuint)
//-----------------------------------------------------------------------------
using TextureHandle = void*;

// Helper to convert GLuint to TextureHandle
inline TextureHandle toTextureHandle(unsigned int glTexture) {
    return reinterpret_cast<TextureHandle>(static_cast<uintptr_t>(glTexture));
}

// Helper to convert TextureHandle to GLuint
inline unsigned int fromTextureHandle(TextureHandle handle) {
    return static_cast<unsigned int>(reinterpret_cast<uintptr_t>(handle));
}

//-----------------------------------------------------------------------------
// Text effects for SDF rendering (shared struct)
//-----------------------------------------------------------------------------
struct FTextEffectsBase {
    float smoothing = 0.02f;
    float fontMode = 0.0f;  // -1.0 = bitmap, 0.0 = SDF, 1.0 = MSDF
    float outlineWidth = 0.0f;
    glm::vec4 outlineColor = {0,0,0,1};
    float glowWidth = 0.0f;
    glm::vec4 glowColor = {1,1,1,0.5f};
    bool shadowEnabled = false;
    glm::vec2 shadowOffset = {2,2};
    float shadowSoftness = 0.1f;
    glm::vec4 shadowColor = {0,0,0,0.5f};
};

using FTextEffects = FTextEffectsBase;

//-----------------------------------------------------------------------------
// Advanced rectangle effects (SDF-based)
//-----------------------------------------------------------------------------
struct FAdvancedRectEffects {
    CornerSpec corners;
    glm::vec4 color = {1,1,1,1};
    
    // Shadow
    bool shadowEnabled = false;
    bool shadowInset = false;
    bool shadowBleed = false; // [Robust Industry Solution] Allow shadow to bleed outside widget scissor
    float shadowBlur = 0.0f;
    glm::vec2 shadowOffset = {0,0};
    glm::vec4 shadowColor = {0,0,0,0.5f};
    
    // Border
    float borderWidth = 0.0f;
    glm::vec4 borderColor = {0,0,0,1};
};

//-----------------------------------------------------------------------------
// RenderLayer - Explicit rendering layers for proper Z-ordering
//
// Commands are bucketed by layer before being sorted by Z-index within layer.
// This prevents clipping and z-order artifacts between UI layers.
//-----------------------------------------------------------------------------
enum class RenderLayer : uint8_t {
    Background = 0,  // Lowest layer: window backgrounds, distant elements
    Content    = 1,  // Main widget content (default)
    Overlay    = 2,  // Overlays within windows (e.g., local tooltips)
    Popup      = 3,  // Popups, dropdowns, context menus
    Tooltip    = 4,  // Tooltips (above popups)
    Cursor     = 5,  // Drag preview, cursor overlays
    
    COUNT      = 6   // Number of layers (for iteration)
};

//-----------------------------------------------------------------------------
// IUIRenderer - Abstract interface for UI rendering backends
//-----------------------------------------------------------------------------
class IUIRenderer {
public:
    virtual ~IUIRenderer() = default;
    
    /// Dynamic texture packing atlas for thumbnails and icons (NVRHI backend)
    virtual DynamicUIAtlas* GetDynamicAtlas() { return nullptr; }
    
    //-------------------------------------------------------------------------
    // Frame lifecycle
    //-------------------------------------------------------------------------
    
    /// Begin frame - call before any drawing
    virtual void beginFrame(const glm::mat4& projection) = 0;
    
    /// End frame - flushes all draw commands (OpenGL version)
    virtual void endFrame() = 0;

    /// Shutdown the renderer and release resources
    virtual void shutdown() = 0;

    /// Set global alpha for all subsequent draw commands
    virtual void setGlobalAlpha(float alpha) = 0;

    /// Set active render layer for subsequent draw commands
    /// Default is RenderLayer::Content
    virtual void setRenderLayer(RenderLayer layer) = 0;

    /// Set viewport size (for coordinate conversions)
    virtual void setViewport(float width, float height) = 0;
    
    /// Set the clear color for dirty regions (default is usually transparent)
    virtual void setClearColor(const glm::vec4& color) = 0;
    
    /// Get draw call count for this frame
    virtual int getDrawCallCount() const = 0;
    
    /// Get current render layer
    virtual RenderLayer getRenderLayer() const = 0;

    /// Set DPI scale factor for font and coordinate scaling
    virtual void setDPIScale(float scale) = 0;

    /// Get DPI scale factor
    virtual float getDPIScale() const { return 1.0f; }

    /// Clear all cached textures/handles
    virtual void clearTextureCache() = 0;
    
    /// Entry point to draw a widget tree
    virtual void DrawTree(const Ref<SWidget>& root, const Geometry& rootGeometry) = 0;
    
    //-------------------------------------------------------------------------
    // UE 5.8 Slate Batching & Invalidation Support
    //-------------------------------------------------------------------------
    virtual void SetActiveElementList(FSlateWindowElementList* list) {}
    virtual FSlateWindowElementList* GetActiveElementList() { return nullptr; }
    
    //-------------------------------------------------------------------------
    // First-Class Viewport Framebuffer & Texture Primitive Rendering
    //-------------------------------------------------------------------------
    
    /// Draw viewport framebuffer texture directly as a first-class UI render primitive with clipping, DPI scaling, and transform support
    virtual void drawViewportFramebuffer(const glm::vec4& rect, uint32_t colorAttachmentId, 
                                         const glm::vec4& uvRect = {0.0f, 1.0f, 1.0f, -1.0f},
                                         const glm::vec4& tintColor = {1.0f, 1.0f, 1.0f, 1.0f},
                                         float cornerRadius = 0.0f) {
        if (cornerRadius > 0.0f) {
            drawTexturedRoundedRect(rect, uvRect, toTextureHandle(colorAttachmentId), tintColor, cornerRadius);
        } else {
            drawTexturedRect(rect, uvRect, toTextureHandle(colorAttachmentId), tintColor);
        }
    }

    /// Draw raw texture handle directly as a first-class UI render primitive with clipping, DPI scaling, and transform support
    virtual void drawTexture(const glm::vec4& rect, TextureHandle texture, 
                             const glm::vec4& uvRect = {0.0f, 0.0f, 1.0f, 1.0f},
                             const glm::vec4& tintColor = {1.0f, 1.0f, 1.0f, 1.0f},
                             float cornerRadius = 0.0f) {
        if (cornerRadius > 0.0f) {
            drawTexturedRoundedRect(rect, uvRect, texture, tintColor, cornerRadius);
        } else {
            drawTexturedRect(rect, uvRect, texture, tintColor);
        }
    }

    /// Begin viewport render pass (flushes UI quad batch, manages GL viewport/scissor state)
    virtual void beginViewportRenderPass(const glm::vec4& viewportRect) = 0;

    /// End viewport render pass (restores GL viewport/scissor state and UI pipeline)
    virtual void endViewportRenderPass() = 0;
    
    //-------------------------------------------------------------------------
    // Dirty Region Tracking
    //-------------------------------------------------------------------------
    
    /// Mark a region of the screen as dirty (needs repaint)
    virtual void InvalidateRegion(const glm::vec4& rect) = 0;
    
    /// Clear all dirty regions (usually called after flushing)
    virtual void ClearDirtyRegions() = 0;
    
    //-------------------------------------------------------------------------
    // Drawing primitives
    //-------------------------------------------------------------------------
    
    /// Draw solid rectangle
    virtual void drawRect(const glm::vec4& rect, const glm::vec4& color) = 0;
    
    /// Draw gradient rectangle
    enum class EGradientType { Vertical, Horizontal, Diagonal };
    virtual void drawGradientRect(const glm::vec4& rect, const glm::vec4& colorStart, 
                                  const glm::vec4& colorEnd, EGradientType type,
                                  const glm::vec4& cornerRadii = glm::vec4(0.0f)) = 0;
    
    /// Draw rotated rectangle
    virtual void drawRotatedRect(const glm::vec2& center, const glm::vec2& size, 
                                 float rotation, const glm::vec4& color, float cornerRadius = 0.0f) = 0;
    
    /// Draw rounded rectangle
    virtual void drawRoundedRect(const glm::vec4& rect, const glm::vec4& color, 
                                 float cornerRadius, int segments = 16) = 0;
    
    /// Draw rounded rectangle outline (Legacy wrapper)
    virtual void drawRoundedRectOutline(const glm::vec4& rect, const glm::vec4& color,
                                        float cornerRadius, float lineWidth = 1.0f, 
                                        int segments = 16) {
        drawRoundedRectStroke(rect, color, cornerRadius, lineWidth, segments);
    }

    /// Draw rectangle outline
    virtual void drawRectOutline(const glm::vec4& rect, const glm::vec4& color, float lineWidth = 1.0f) {
        drawRoundedRectStroke(rect, color, 0.0f, lineWidth, 4);
    }

    /// True implementation of rounded rect outline
    virtual void drawRoundedRectStroke(const glm::vec4& rect, const glm::vec4& color,
                                        float cornerRadius, float lineWidth, 
                                        int segments) = 0;

    
    /// Draw textured rounded rectangle (for circular avatar clipping, etc.)
    virtual void drawTexturedRoundedRect(const glm::vec4& rect, const glm::vec4& uvRect,
                                         TextureHandle texture, const glm::vec4& color,
                                         float cornerRadius, int segments = 32) = 0;
    
    /// Draw textured rectangle (using TextureHandle for backend-agnostic textures)
    virtual void drawTexturedRect(const glm::vec4& rect, const glm::vec4& uvRect,
                                  TextureHandle texture, const glm::vec4& color,
                                  bool useSDF = false) = 0;
    
    /// Draw textured rectangle (convenience overload for OpenGL texture IDs)
    void drawTexturedRect(const glm::vec4& rect, const glm::vec4& uvRect,
                          unsigned int glTexture, const glm::vec4& color,
                          bool useSDF = false) {
        drawTexturedRect(rect, uvRect, toTextureHandle(glTexture), color, useSDF);
    }
    
    /// Draw SDF text with effects
    virtual void drawSDFText(const glm::vec4& rect, const glm::vec4& uvRect,
                             TextureHandle texture, const glm::vec4& color,
                             const FTextEffectsBase& effects) = 0;
    
    /// Draw SDF text (convenience overload for OpenGL texture IDs)
    void drawSDFText(const glm::vec4& rect, const glm::vec4& uvRect,
                     unsigned int glTexture, const glm::vec4& color,
                     const FTextEffectsBase& effects) {
        drawSDFText(rect, uvRect, toTextureHandle(glTexture), color, effects);
    }
    
    /// Draw annulus sector (ring segment)
    virtual void drawAnnulusSector(const glm::vec2& center, float innerRadius, 
                                   float outerRadius, float startAngle, float endAngle,
                                   const glm::vec4& color, int segments = 32) = 0;

    /// Draw a solid triangle
    virtual void drawTriangle(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2,
                              const glm::vec4& color) = 0;

    /// Draw Icon using name lookup (from IconLibrary)
    virtual void drawIcon(const glm::vec4& rect, const std::string& iconName, const glm::vec4& color) = 0;

    /// Draw blurred/frosted glass rectangle (glassmorphism effect)
    /// @param rect Position and size {x, y, width, height}
    /// @param blurColor Tint color for the frosted effect
    /// @param blurStrength Blur intensity 0.0-1.0 (affects opacity falloff)
    /// @param cornerRadius Corner rounding
    /// @note This is an approximation using layered semi-transparent rects
    virtual void drawBlurredRect(const glm::vec4& rect, const glm::vec4& blurColor,
                                 float blurStrength = 0.5f, float cornerRadius = 0.0f) = 0;

    // Advanced Shapes
    virtual void drawShape(const glm::vec4& rect, const CornerSpec& corners, 
                           const glm::vec4& color) = 0;
                           
    virtual void drawTexturedShape(const glm::vec4& rect, const glm::vec4& uvRect,
                                   TextureHandle texture, const CornerSpec& corners,
                                   const glm::vec4& color) = 0;
    
    /// Draw shape outline with complex corners
    virtual void drawShapeOutline(const glm::vec4& rect, const CornerSpec& corners,
                                  const glm::vec4& color, float lineWidth = 1.0f,
                                  int segments = 32) = 0;

    /// Draw advanced rectangle with SDF-based corners and shadows
    virtual void drawAdvancedRect(const glm::vec4& rect, const FAdvancedRectEffects& effects) = 0;
    
    //-------------------------------------------------------------------------
    // Clipping
    //-------------------------------------------------------------------------
    
    /// Push clip rectangle (intersection with current clip)
    virtual void pushClipRect(const glm::vec4& rect) = 0;
    
    /// Push clip shape (Rounded Rect etc.)
    virtual void pushClipShape(const glm::vec4& rect, const CornerSpec& corners) = 0;

    /// Pop clip rectangle or shape
    virtual void popClipRect() = 0;
    
    /// Alias for popClipRect when used with shapes
    void popClipShape() { popClipRect(); }
    
    /// Get current clip rectangle (for visibility culling)
    /// Returns {0,0,0,0} if no clipping active
    virtual glm::vec4 getCurrentClipRect() const = 0;

    /// Reset clipping to initial state (full screen)
    virtual void resetClipping() = 0;
    
    //-------------------------------------------------------------------------
    // Transform Stack (for hierarchical transforms)
    //-------------------------------------------------------------------------
    
    /// Push a local transform onto the stack (composes with parent)
    virtual void pushTransform(const FTransform2D& transform) {
        m_transformStack.push_back(
            m_transformStack.empty() 
                ? transform 
                : transform.compose(m_transformStack.back())
        );
    }
    
    /// Pop transform from the stack
    virtual void popTransform() {
        if (!m_transformStack.empty()) {
            m_transformStack.pop_back();
        }
    }
    
    /// Get current composed world transform
    virtual FTransform2D getCurrentTransform() const {
        return m_transformStack.empty() ? FTransform2D::Identity() : m_transformStack.back();
    }
    
    /// Check if any transform is active
    bool hasActiveTransform() const {
        return !m_transformStack.empty() && !m_transformStack.back().isIdentity();
    }

protected:
    std::vector<FTransform2D> m_transformStack;
    

};

} // namespace Engivix::UI




