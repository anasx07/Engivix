//=============================================================================
// SDrawCanvas.h - HTML5-style Canvas Drawing Widget
//
// Provides a 2D drawing surface for custom rendering, similar to HTML5 <canvas>.
// Supports drawing primitives, text, images, and transformations.
//=============================================================================

#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include <vector>
#include <memory>
#include <functional>

namespace Engivix::UI {

//=============================================================================
// Canvas Drawing Commands
//=============================================================================
// Canvas uses a command-based rendering system. Drawing operations are
// recorded as commands and executed during the paint phase.
//=============================================================================

struct ECanvasLineCap {
    enum Type { Butt, Round, Square };
};

struct ECanvasLineJoin {
    enum Type { Miter, Round, Bevel };
};

//=============================================================================
// Forward Declarations
//=============================================================================
class ICanvasCommand;

//=============================================================================
// SDrawCanvas - 2D Drawing Surface Widget
//=============================================================================
// SDrawCanvas provides a retained-mode drawing surface where you can:
// - Draw shapes (lines, rectangles, circles, paths)
// - Draw text and images
// - Apply transformations (translate, rotate, scale)
// - Use various fill and stroke styles
//
// Example:
//   auto canvas = SNew(SDrawCanvas).width(400).height(300);
//   canvas->begin()
//     ->fillStyle(glm::vec4(1, 0, 0, 1))
//     ->fillRect(10, 10, 100, 100)
//     ->strokeStyle(glm::vec4(0, 0, 1, 1))
//     ->lineWidth(2)
//     ->strokeRect(10, 10, 100, 100)
//   ->end();
//=============================================================================
class ENG_UI_CORE_API SDrawCanvas : public SLeafWidget {
public:
    SDrawCanvas() = default;
    virtual ~SDrawCanvas() = default;

    //=========================================================================
    // Size Configuration
    //=========================================================================
    SDrawCanvas& width(float w) { m_desiredSize.x = w; invalidateCache(); return *this; }
    SDrawCanvas& height(float h) { m_desiredSize.y = h; invalidateCache(); return *this; }
    SDrawCanvas& size(float w, float h) { return width(w).height(h); }
    SDrawCanvas& size(const glm::vec2& s) { return size(s.x, s.y); }

    //=========================================================================
    // Drawing Context - Fluent API for Drawing Operations
    //=========================================================================
    // All drawing operations return the canvas for chaining.
    // Operations are recorded and executed during paint phase.
    //=========================================================================

    // Start a new drawing sequence (clears previous commands)
    SDrawCanvas* begin() {
        m_commands.clear();
        return this;
    }

    // Complete the drawing sequence (invalidates for repaint)
    SDrawCanvas* end() {
        invalidateLayout();
        return this;
    }

    //=========================================================================
    // Shape Drawing
    //=========================================================================

    /// Draw a filled rectangle
    SDrawCanvas* fillRect(float x, float y, float w, float h) {
        addCommand([x, y, w, h, fillStyle = m_fillStyle](const PaintContext& ctx, const Geometry& geo) {
            glm::vec2 absPos = geo.render.absolutePosition + glm::vec2{x, y} * geo.render.scale;
            glm::vec2 absSize = glm::vec2{w, h} * geo.render.scale;
            ctx.renderer.drawRect({absPos.x, absPos.y, absSize.x, absSize.y}, fillStyle);
        });
        return this;
    }

    /// Draw a rectangle outline
    SDrawCanvas* strokeRect(float x, float y, float w, float h) {
        addCommand([x, y, w, h, strokeStyle = m_strokeStyle, lineWidth = m_lineWidth](const PaintContext& ctx, const Geometry& geo) {
            glm::vec2 absPos = geo.render.absolutePosition + glm::vec2{x, y} * geo.render.scale;
            glm::vec2 absSize = glm::vec2{w, h} * geo.render.scale;
            ctx.renderer.drawRoundedRectOutline({absPos.x, absPos.y, absSize.x, absSize.y},
                                                   strokeStyle, 0.0f, lineWidth);
        });
        return this;
    }

    /// Draw a filled circle
    SDrawCanvas* fillCircle(float x, float y, float radius) {
        addCommand([x, y, radius, fillStyle = m_fillStyle](const PaintContext& ctx, const Geometry& geo) {
            glm::vec2 center = geo.render.absolutePosition + glm::vec2{x, y} * geo.render.scale;
            float scaledRadius = radius * geo.render.scale;
            ctx.renderer.drawRoundedRect({center.x - scaledRadius, center.y - scaledRadius,
                                             scaledRadius * 2, scaledRadius * 2},
                                            fillStyle, scaledRadius);
        });
        return this;
    }

    /// Draw a circle outline
    SDrawCanvas* strokeCircle(float x, float y, float radius) {
        addCommand([x, y, radius, strokeStyle = m_strokeStyle, lineWidth = m_lineWidth](const PaintContext& ctx, const Geometry& geo) {
            glm::vec2 center = geo.render.absolutePosition + glm::vec2{x, y} * geo.render.scale;
            float scaledRadius = radius * geo.render.scale;
            ctx.renderer.drawRoundedRectOutline({center.x - scaledRadius, center.y - scaledRadius,
                                                 scaledRadius * 2, scaledRadius * 2},
                                                strokeStyle, 0.0f, lineWidth);
        });
        return this;
    }

    /// Draw a line from (x1, y1) to (x2, y2)
    SDrawCanvas* drawLine(float x1, float y1, float x2, float y2) {
        addCommand([x1, y1, x2, y2, strokeStyle = m_strokeStyle, lineWidth = m_lineWidth](const PaintContext& ctx, const Geometry& geo) {
            glm::vec2 start = geo.render.absolutePosition + glm::vec2{x1, y1} * geo.render.scale;
            glm::vec2 end = geo.render.absolutePosition + glm::vec2{x2, y2} * geo.render.scale;

            float thickness = lineWidth * geo.render.scale;
            float len = glm::distance(start, end);
            if (len < 0.001f) return;

            glm::vec2 center = (start + end) * 0.5f;
            float angle = std::atan2(end.y - start.y, end.x - start.x);

            ctx.renderer.drawRotatedRect(center, {len, thickness}, angle, strokeStyle);
        });
        return this;
    }

    //=========================================================================
    // Style Configuration
    //=========================================================================

    SDrawCanvas* fillStyle(const glm::vec4& color) { m_fillStyle = color; return this; }
    SDrawCanvas* strokeStyle(const glm::vec4& color) { m_strokeStyle = color; return this; }
    SDrawCanvas* lineWidth(float width) { m_lineWidth = width; return this; }
    SDrawCanvas* lineCap(ECanvasLineCap::Type cap) { m_lineCap = cap; return this; }
    SDrawCanvas* lineJoin(ECanvasLineJoin::Type join) { m_lineJoin = join; return this; }

    //=========================================================================
    // Canvas Operations
    //=========================================================================

    /// Clear the entire canvas with a color (default: transparent)
    SDrawCanvas* clear(const glm::vec4& color = glm::vec4(0, 0, 0, 0)) {
        addCommand([color](const PaintContext& ctx, const Geometry& geo) {
            glm::vec4 rect = {geo.render.absolutePosition.x, geo.render.absolutePosition.y,
                             geo.render.size.x, geo.render.size.y};
            ctx.renderer.drawRect(rect, color);
        });
        return this;
    }

    /// Clear all drawing commands
    SDrawCanvas* clearCommands() {
        m_commands.clear();
        invalidateLayout();
        return this;
    }

    //=========================================================================
    // Callback-based Drawing (Alternative API)
    //=========================================================================
    // Instead of using the fluent API, you can provide a callback that
    // will be invoked during the paint phase with a drawing context.
    //=========================================================================
    using DrawCallback = std::function<void(const PaintContext&, const Geometry&)>;

    SDrawCanvas* onDraw(DrawCallback callback) {
        m_drawCallback = callback;
        invalidateLayout();
        return this;
    }

    //=========================================================================
    // SWidget Overrides
    //=========================================================================

    virtual glm::vec2 computeDesiredSize() const override {
        return m_desiredSize;
    }

    virtual void onPaint(const PaintContext& context) const override;

protected:
    using DrawCommandFn = std::function<void(const PaintContext&, const Geometry&)>;

    void addCommand(DrawCommandFn cmd) {
        m_commands.push_back(std::move(cmd));
    }

    // Drawing state
    glm::vec4 m_fillStyle = {1, 1, 1, 1};
    glm::vec4 m_strokeStyle = {0, 0, 0, 1};
    float m_lineWidth = 1.0f;
    ECanvasLineCap::Type m_lineCap = ECanvasLineCap::Butt;
    ECanvasLineJoin::Type m_lineJoin = ECanvasLineJoin::Miter;

    // Canvas properties
    glm::vec2 m_desiredSize = {100, 100};  // Default 100x100

    // Recorded drawing commands
    std::vector<DrawCommandFn> m_commands;

    // Alternative: callback-based drawing
    DrawCallback m_drawCallback;
};

//=============================================================================
// Convenience Helper Functions
//=============================================================================

inline Ref<SDrawCanvas> CreateDrawCanvas(float width, float height) {
    auto canvas = SNew(SDrawCanvas);
    canvas->size(width, height);
    return canvas;
}

inline Ref<SDrawCanvas> CreateDrawCanvas(const glm::vec2& size) {
    auto canvas = SNew(SDrawCanvas);
    canvas->size(size);
    return canvas;
}

} // namespace Engivix::UI




