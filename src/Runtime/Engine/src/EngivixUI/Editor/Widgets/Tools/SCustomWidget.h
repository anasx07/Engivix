#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include <functional>

namespace Engivix::UI {

/**
 * SCustomWidget
 * 
 * A functional-style widget that allows defining custom behavior (Paint, Sizing, Tick)
 * inline via lambdas, reducing the need to create new classes for one-off visuals.
 * 
 * Usage:
 *    SNew(SCustomWidget)
 *       .desiredSize(glm::vec2(100, 50))
 *       .onPaint([](const PaintContext& ctx) {
 *           ctx.renderer.drawRect(..., {1,0,0,1});
 *       });
 */
class SCustomWidget : public SLeafWidget {
public:
    // --- Fluent API ---

    // Set a fixed desired size
    SCustomWidget& desiredSize(const glm::vec2& size) {
        m_fixedDesiredSize = size;
        m_useCustomSize = false;
        return *this;
    }

    // Set a dynamic sizing function
    SCustomWidget& customSize(std::function<glm::vec2()> sizeFn) {
        m_onComputeDesiredSize = sizeFn;
        m_useCustomSize = true;
        return *this;
    }

    // Set painting logic
    SCustomWidget& onPaint(std::function<void(const PaintContext&)> paintFn) {
        m_onPaint = paintFn;
        return *this;
    }

    // Set tick logic
    SCustomWidget& onTick(std::function<void(float)> tickFn) {
        m_onTick = tickFn;
        return *this;
    }
    
    // Set whether to clip content (default false)
    SCustomWidget& clip(bool enableClip) {
        m_clip = enableClip;
        return *this;
    }

public:
    // --- SWidget Overrides ---

    virtual glm::vec2 computeDesiredSize() const override {
        if (m_useCustomSize && m_onComputeDesiredSize) {
            return m_onComputeDesiredSize();
        }
        return m_fixedDesiredSize;
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (m_clip) {
             glm::vec4 clipRect = {
                context.parentGeometry.absolutePosition().x,
                context.parentGeometry.absolutePosition().y,
                m_AllottedGeometry.size().x,
                m_AllottedGeometry.size().y
            };
            context.renderer.pushClipRect(clipRect);
        }
        
        if (m_onPaint) {
            m_onPaint(context);
        }
        
        if (m_clip) {
            context.renderer.popClipRect();
        }
    }

    virtual void onTick(float deltaTime) override {
        if (m_onTick) {
            m_onTick(deltaTime);
        }
    }

private:
    glm::vec2 m_fixedDesiredSize{10.0f, 10.0f};
    bool m_useCustomSize = false;
    bool m_clip = false;

    std::function<glm::vec2()> m_onComputeDesiredSize;
    std::function<void(const PaintContext&)> m_onPaint;
    std::function<void(float)> m_onTick;
};

} // namespace Engivix::UI




