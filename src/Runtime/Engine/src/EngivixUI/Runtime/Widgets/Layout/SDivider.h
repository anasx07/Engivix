#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"

namespace Engivix::UI {

enum class EDividerOrientation { Horizontal, Vertical };

// A simple line separator widget
class SDivider : public SLeafWidget {
public:
    SDivider& orientation(EDividerOrientation o) {
        m_orientation = o;
        return *this;
    }
    
    SDivider& thickness(float t) {
        m_thickness = t;
        return *this;
    }
    
    SDivider& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (m_orientation == EDividerOrientation::Horizontal) {
            return { 0.0f, m_thickness }; // Fill width, fixed height
        } else {
            return { m_thickness, 0.0f }; // Fixed width, fill height
        }
    }

    virtual void onPaint(const PaintContext& context) const override {
        glm::vec4 rect = {
            context.parentGeometry.absolutePosition().x,
            context.parentGeometry.absolutePosition().y,
            context.parentGeometry.size().x,
            context.parentGeometry.size().y
        };
        
        context.renderer.drawRect(rect, m_color);
    }

private:
    EDividerOrientation m_orientation = EDividerOrientation::Horizontal;
    float m_thickness = 1.0f;
    glm::vec4 m_color = {0.3f, 0.3f, 0.35f, 1.0f};
};

} // namespace Engivix::UI





