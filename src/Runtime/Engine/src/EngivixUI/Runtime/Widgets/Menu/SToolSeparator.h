#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"

namespace Engivix::UI {

// Vertical separator for toolbars
class SToolSeparator : public SLeafWidget {
public:
    SToolSeparator& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        return {12.0f, 24.0f};
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        float x = context.parentGeometry.absolutePosition().x + m_AllottedGeometry.size().x / 2.0f;
        FRect line = {
            x,
            context.parentGeometry.absolutePosition().y + 4.0f,
            1.0f,
            m_AllottedGeometry.size().y - 8.0f
        };
        context.renderer.drawRect(line.toXYWH(), m_color);
    }

private:
    glm::vec4 m_color = {0.4f, 0.4f, 0.4f, 1.0f};
};

} // namespace Engivix::UI




