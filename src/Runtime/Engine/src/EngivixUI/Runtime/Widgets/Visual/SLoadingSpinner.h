#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <cmath>

namespace Engivix::UI {

// Animated loading spinner widget
class SLoadingSpinner : public SLeafWidget {
public:
    SLoadingSpinner& size(float s) {
        m_size = s;
        return *this;
    }
    
    SLoadingSpinner& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }
    
    SLoadingSpinner& thickness(float t) {
        m_thickness = t;
        return *this;
    }
    
    SLoadingSpinner& speed(float s) {
        m_speed = s;
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        return { m_size, m_size };
    }

    //=========================================================================
    // Custom Animation Needs - Spinner always needs to rotate
    //=========================================================================
    // The spinner always needs tick for continuous rotation animation.
    //=========================================================================
    virtual bool needsTick() const override {
        return true; // Always need to rotate
    }

    virtual void onTick(float deltaTime) override {
        m_angle += m_speed * deltaTime;
        if (m_angle > 6.28318f) m_angle -= 6.28318f;
    }

    virtual void onPaint(const PaintContext& context) const override {
        float cx = context.parentGeometry.absolutePosition().x + context.parentGeometry.size().x / 2.0f;
        float cy = context.parentGeometry.absolutePosition().y + context.parentGeometry.size().y / 2.0f;
        float radius = std::min(context.parentGeometry.size().x, context.parentGeometry.size().y) / 2.0f - m_thickness;
        
        // Draw spinning arc using multiple segments
        const int segments = 8;
        const float arcLength = 4.2f; // ~240 degrees
        
        for (int i = 0; i < segments; ++i) {
            float startAngle = m_angle + (arcLength * i / segments);
            float endAngle = m_angle + (arcLength * (i + 1) / segments);
            
            // Calculate segment positions
            float x1 = cx + radius * std::cos(startAngle);
            float y1 = cy + radius * std::sin(startAngle);
            float x2 = cx + radius * std::cos(endAngle);
            float y2 = cy + radius * std::sin(endAngle);
            
            // Fade alpha along the arc
            float alpha = m_color.a * (1.0f - (float)i / segments * 0.7f);
            glm::vec4 segColor = {m_color.r, m_color.g, m_color.b, alpha};
            
            // Draw segment as a small rect
            float halfT = m_thickness / 2.0f;
            float minX = std::min(x1, x2) - halfT;
            float minY = std::min(y1, y2) - halfT;
            float maxX = std::max(x1, x2) + halfT;
            float maxY = std::max(y1, y2) + halfT;
            glm::vec4 rect = { minX, minY, maxX - minX, maxY - minY };  // width, height
            context.renderer.drawRoundedRect(rect, segColor, halfT);
        }
        
        // Draw center dot
        float dotSize = m_thickness * 2.0f;
        glm::vec4 centerRect = {
            cx - m_thickness, cy - m_thickness,
            dotSize, dotSize  // width, height
        };
        context.renderer.drawRoundedRect(centerRect, m_color, m_thickness);
    }

private:
    float m_size = 40.0f;
    glm::vec4 m_color = {0.4f, 0.7f, 0.9f, 1.0f};
    float m_thickness = 3.0f;
    float m_speed = 3.0f; // radians per second
    mutable float m_angle = 0.0f;
};

} // namespace Engivix::UI




