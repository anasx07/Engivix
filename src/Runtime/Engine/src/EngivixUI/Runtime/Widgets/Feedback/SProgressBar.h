#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include <algorithm>

namespace Engivix::UI {

enum class EProgressBarType {
    Linear,
    Circular
};

// ============================================================================
// SProgressBar - Progress indicator
// ============================================================================
class SProgressBar : public SLeafWidget {
public:
    SProgressBar& value(float v) { m_value = std::clamp(v, 0.0f, 1.0f); return *this; }
    SProgressBar& color(const glm::vec4& c) { m_color = c; return *this; }
    SProgressBar& gradientColor(const glm::vec4& c) { m_gradientColor = c; m_useGradient = true; return *this; }
    SProgressBar& type(EProgressBarType t) { m_type = t; return *this; }
    SProgressBar& thickness(float t) { m_thickness = t; return *this; }

    SProgressBar& padding(const FMargin& m) { SWidget::padding(m); return *this; }
    SProgressBar& padding(float uniform) { return padding(FMargin(uniform)); }
    SProgressBar& padding(float h, float v) { return padding(FMargin(h, v)); }
    SProgressBar& padding(float l, float t, float r, float b) { return padding(FMargin(l, t, r, b)); }

    SProgressBar& p(const FMargin& m) { return padding(m); }
    SProgressBar& p(float val) { return padding(val); }
    SProgressBar& p(float h, float v) { return padding(h, v); }
    SProgressBar& p(float l, float t, float r, float b) { return padding(l, t, r, b); }

    float getValue() const { return m_value; }
    
    virtual glm::vec2 computeDesiredSize() const override {
        if (m_type == EProgressBarType::Circular) return {40.0f, 40.0f};
        return {100.0f, 10.0f}; // Linear
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_AllottedGeometry;
        
        // Resolve Colors
        glm::vec4 fillColor = (m_color.a == 0.0f) ? Theme::accentPrimary() : m_color;
        glm::vec4 trackColor = Theme::backgroundTertiary();
        
        if (m_type == EProgressBarType::Linear) {
            // Track
            context.renderer.drawRoundedRect({
                context.parentGeometry.absolutePosition().x, context.parentGeometry.absolutePosition().y,
                geo.size().x, geo.size().y
            }, trackColor, geo.size().y * 0.5f);
            
            // Fill
            float fillW = geo.size().x * m_value;
            if (fillW > 0) {
                glm::vec4 rect = {
                    context.parentGeometry.absolutePosition().x, context.parentGeometry.absolutePosition().y,
                    fillW, geo.size().y
                };
                
                if (m_useGradient) {
                    context.renderer.drawGradientRect(rect, fillColor, m_gradientColor, IUIRenderer::EGradientType::Horizontal);
                } else {
                    context.renderer.drawRoundedRect(rect, fillColor, geo.size().y * 0.5f);
                }
            }
        } else {
            // Circular
            float w = geo.size().x;
            float h = geo.size().y;
            float radius = std::min(w, h) * 0.5f;
            glm::vec2 center = {context.parentGeometry.absolutePosition().x + w*0.5f, context.parentGeometry.absolutePosition().y + h*0.5f};
            float innerR = radius - m_thickness;
            if (innerR < 0) innerR = 0;
            
            // Track
            context.renderer.drawAnnulusSector(center, innerR, radius, 0, 6.28f, trackColor);
            
            // Fill
            float angle = m_value * 6.28f;
            // Draw from top (-PI/2)
            context.renderer.drawAnnulusSector(center, innerR, radius, -1.57f, -1.57f + angle, fillColor);
        }
    }

private:
    float m_value = 0.0f; // 0..1
    glm::vec4 m_color = {0.0f, 0.0f, 0.0f, 0.0f}; // Default to theme
    glm::vec4 m_gradientColor = {0.3f, 0.6f, 0.9f, 1.0f};
    bool m_useGradient = false;
    EProgressBarType m_type = EProgressBarType::Linear;
    float m_thickness = 4.0f;
};

} // namespace Engivix::UI




