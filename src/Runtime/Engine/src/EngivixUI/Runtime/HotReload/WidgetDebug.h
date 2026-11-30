#pragma once

//=============================================================================
// WidgetDebug.h - Debug utilities for EngivixUI widget development
//
// Provides visual debugging overlays, logging, and inspection tools.
// All features are controlled by static flags for easy runtime toggling.
//=============================================================================

#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <functional>
#include <iostream>
#include <chrono>
#include <cstdio>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"  // For Geometry, PaintContext, SWidget

namespace Engivix::UI {

//=============================================================================
// WidgetDebug - Static debug utilities for widget development
//=============================================================================
class WidgetDebug {
public:
    //-------------------------------------------------------------------------
    // Debug Flags (toggle at runtime)
    //-------------------------------------------------------------------------
    
    /// Show red outline around all widget bounds
    static inline bool ShowBounds = false;
    
    /// Show coordinate system markers (origin cross, axes)
    static inline bool ShowOrigin = false;
    
    /// Log layout invalidation propagation to console
    static inline bool LogLayoutInvalidation = false;
    
    /// Highlight widgets with stale (dirty) cached geometries
    static inline bool HighlightStaleGeometry = false;
    
    /// Show widget class names as labels
    static inline bool ShowWidgetNames = false;
    
    /// Show size information overlay
    static inline bool ShowSizeInfo = false;
    
    /// Enable all debug overlays
    static void enableAll() {
        ShowBounds = true;
        ShowOrigin = true;
        LogLayoutInvalidation = true;
        HighlightStaleGeometry = true;
        ShowWidgetNames = true;
        ShowSizeInfo = true;
    }
    
    /// Disable all debug overlays
    static void disableAll() {
        ShowBounds = false;
        ShowOrigin = false;
        LogLayoutInvalidation = false;
        HighlightStaleGeometry = false;
        ShowWidgetNames = false;
        ShowSizeInfo = false;
    }
    
    //-------------------------------------------------------------------------
    // Debug Colors
    //-------------------------------------------------------------------------
    
    static inline glm::vec4 BoundsColor = {1.0f, 0.0f, 0.0f, 0.8f};       // Red
    static inline glm::vec4 StaleColor = {1.0f, 0.5f, 0.0f, 0.3f};        // Orange overlay
    static inline glm::vec4 OriginColor = {0.0f, 1.0f, 0.0f, 1.0f};       // Green
    static inline glm::vec4 AxisXColor = {1.0f, 0.0f, 0.0f, 1.0f};        // Red (X)
    static inline glm::vec4 AxisYColor = {0.0f, 0.0f, 1.0f, 1.0f};        // Blue (Y)
    static inline glm::vec4 LabelBgColor = {0.0f, 0.0f, 0.0f, 0.7f};      // Dark background
    static inline glm::vec4 LabelTextColor = {1.0f, 1.0f, 1.0f, 1.0f};    // White text
    
    //-------------------------------------------------------------------------
    // Drawing Helpers
    //-------------------------------------------------------------------------
    
    /// Draw widget bounds outline
    static void drawBounds(IUIRenderer& renderer, const Geometry& geo, 
                           const glm::vec4& color = BoundsColor, float thickness = 1.0f) {
        float x = geo.absolutePosition.x;
        float y = geo.absolutePosition.y;
        float w = geo.size.x;
        float h = geo.size.y;
        
        // Top edge
        renderer.drawRect({x, y, w, thickness}, color);
        // Bottom edge
        renderer.drawRect({x, y + h - thickness, w, thickness}, color);
        // Left edge
        renderer.drawRect({x, y, thickness, h}, color);
        // Right edge
        renderer.drawRect({x + w - thickness, y, thickness, h}, color);
    }
    
    /// Draw coordinate origin marker at position
    static void drawOriginMarker(IUIRenderer& renderer, const glm::vec2& origin, 
                                  float size = 20.0f) {
        // X axis (red, pointing right)
        renderer.drawRect({origin.x, origin.y - 1, size, 2}, AxisXColor);
        // Y axis (blue, pointing down)
        renderer.drawRect({origin.x - 1, origin.y, 2, size}, AxisYColor);
        // Origin dot (green)
        renderer.drawRect({origin.x - 3, origin.y - 3, 6, 6}, OriginColor);
    }
    
    /// Draw stale geometry highlight (semi-transparent overlay)
    static void drawStaleHighlight(IUIRenderer& renderer, const Geometry& geo) {
        renderer.drawRect({
            geo.absolutePosition.x,
            geo.absolutePosition.y,
            geo.size.x,
            geo.size.y
        }, StaleColor);
    }
    
    /// Draw corner markers (useful for seeing exact bounds)
    static void drawCornerMarkers(IUIRenderer& renderer, const Geometry& geo,
                                   const glm::vec4& color = BoundsColor, float size = 8.0f) {
        float x = geo.absolutePosition.x;
        float y = geo.absolutePosition.y;
        float w = geo.size.x;
        float h = geo.size.y;
        float t = 2.0f; // thickness
        
        // Top-left corner
        renderer.drawRect({x, y, size, t}, color);
        renderer.drawRect({x, y, t, size}, color);
        
        // Top-right corner
        renderer.drawRect({x + w - size, y, size, t}, color);
        renderer.drawRect({x + w - t, y, t, size}, color);
        
        // Bottom-left corner
        renderer.drawRect({x, y + h - t, size, t}, color);
        renderer.drawRect({x, y + h - size, t, size}, color);
        
        // Bottom-right corner
        renderer.drawRect({x + w - size, y + h - t, size, t}, color);
        renderer.drawRect({x + w - t, y + h - size, t, size}, color);
    }
    
    //-------------------------------------------------------------------------
    // Logging Helpers
    //-------------------------------------------------------------------------
    
    /// Log layout invalidation with widget info
    static void logLayoutInvalidation(const std::string& widgetName, 
                                       const std::string& reason = "") {
        if (!LogLayoutInvalidation) return;
        
        auto now = std::chrono::system_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()).count() % 100000;
        
        std::cout << "[" << ms << "ms] Layout invalidated: " << widgetName;
        if (!reason.empty()) {
            std::cout << " (" << reason << ")";
        }
        std::cout << std::endl;
    }
    
    /// Log with custom tag
    static void log(const std::string& tag, const std::string& message) {
        auto now = std::chrono::system_clock::now();
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()).count() % 100000;
        
        std::cout << "[" << ms << "ms] [" << tag << "] " << message << std::endl;
    }
    
    //-------------------------------------------------------------------------
    // Widget Inspection
    //-------------------------------------------------------------------------
    
    /// Format geometry info as string
    static std::string formatGeometry(const Geometry& geo) {
        char buf[128];
        snprintf(buf, sizeof(buf), "pos(%.1f, %.1f) size(%.1f x %.1f)",
                 geo.absolutePosition.x, geo.absolutePosition.y,
                 geo.size.x, geo.size.y);
        return std::string(buf);
    }
    
    /// Format size as string
    static std::string formatSize(const glm::vec2& size) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%.1f x %.1f", size.x, size.y);
        return std::string(buf);
    }
    
    //-------------------------------------------------------------------------
    // Performance Tracking
    //-------------------------------------------------------------------------
    
    /// Track layout pass count per frame
    static inline int LayoutPassCount = 0;
    
    /// Track paint call count per frame
    static inline int PaintCallCount = 0;
    
    /// Reset per-frame counters (call at frame start)
    static void resetFrameCounters() {
        LayoutPassCount = 0;
        PaintCallCount = 0;
    }
    
    /// Increment layout pass counter
    static void trackLayoutPass() { ++LayoutPassCount; }
    
    /// Increment paint call counter
    static void trackPaintCall() { ++PaintCallCount; }
    
    //-------------------------------------------------------------------------
    // Hierarchy Visualization
    //-------------------------------------------------------------------------
    
    /// Print widget hierarchy to console (call with root widget)
    template<typename WidgetPtr>
    static void printHierarchy(const WidgetPtr& widget, int depth = 0) {
        if (!widget) return;
        
        std::string indent(depth * 2, ' ');
        std::cout << indent << "- " << typeid(*widget).name();
        
        if (widget->hasWidgetId()) {
            std::cout << " #" << widget->getWidgetId();
        }
        
        std::cout << " " << formatGeometry(widget->getAllottedGeometry());
        
        if (!widget->isVisible()) {
            std::cout << " [HIDDEN]";
        }
        if (!widget->isEnabled()) {
            std::cout << " [DISABLED]";
        }
        
        std::cout << std::endl;
        
        // Visit children
        widget->onVisitChildren([depth](auto child) {
            printHierarchy(child, depth + 1);
        });
    }
};

//=============================================================================
// DebugPaintContext - Wrapper that adds debug overlays to painting
//=============================================================================
struct DebugPaintContext {
    const PaintContext& context;
    bool drawBoundsAfter = true;
    
    explicit DebugPaintContext(const PaintContext& ctx) : context(ctx) {}
    
    /// Call after widget painting to add debug overlays
    void drawDebugOverlays(const Geometry& geo, bool isLayoutDirty = false, 
                           bool isSizeDirty = false) const {
        if (WidgetDebug::ShowBounds) {
            WidgetDebug::drawBounds(context.renderer, geo);
        }
        
        if (WidgetDebug::ShowOrigin) {
            WidgetDebug::drawOriginMarker(context.renderer, geo.absolutePosition);
        }
        
        if (WidgetDebug::HighlightStaleGeometry && (isLayoutDirty || isSizeDirty)) {
            WidgetDebug::drawStaleHighlight(context.renderer, geo);
        }
        
        WidgetDebug::trackPaintCall();
    }
};

} // namespace Engivix::UI




