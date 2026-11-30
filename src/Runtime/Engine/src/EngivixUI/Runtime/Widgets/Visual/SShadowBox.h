#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"

namespace Engivix::UI {

// Container with a simulated drop shadow effect
class SShadowBox : public SCompoundWidget {
public:
    SShadowBox& shadowOffset(const glm::vec2& offset) {
        m_shadowOffset = offset;
        return *this;
    }
    
    SShadowBox& shadowColor(const glm::vec4& color) {
        m_shadowColor = color;
        return *this;
    }
    
    SShadowBox& shadowBlur(float blur) {
        m_shadowBlur = blur;
        return *this;
    }
    
    SShadowBox& backgroundColor(const glm::vec4& color) {
        m_backgroundColor = color;
        return *this;
    }
    
    SShadowBox& cornerRadius(float radius) {
        m_cornerRadius = radius;
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        glm::vec2 contentSize = SCompoundWidget::computeDesiredSize();
        // Add shadow extent to desired size
        contentSize.x += std::abs(m_shadowOffset.x) + m_shadowBlur;
        contentSize.y += std::abs(m_shadowOffset.y) + m_shadowBlur;
        return contentSize;
    }

    virtual void onPaint(const PaintContext& context) const override {
        // Shadow layers (simulate blur with multiple rects at decreasing opacity)
        float blurStep = m_shadowBlur / 3.0f;
        for (int i = 2; i >= 0; --i) {
            float expansion = blurStep * (i + 1);
            float alpha = m_shadowColor.a * (0.3f - i * 0.08f);
            
            glm::vec4 shadowRect = {
                m_AllottedGeometry.absolutePosition().x + m_shadowOffset.x - expansion,
                m_AllottedGeometry.absolutePosition().y + m_shadowOffset.y - expansion,
                m_AllottedGeometry.size().x + m_shadowOffset.x + expansion,
                m_AllottedGeometry.size().y + m_shadowOffset.y + expansion
            };
            
            glm::vec4 shadowCol = {m_shadowColor.r, m_shadowColor.g, m_shadowColor.b, alpha};
            
            if (m_cornerRadius > 0) {
                context.renderer.drawRoundedRect(shadowRect, shadowCol, m_cornerRadius + expansion);
            } else {
                context.renderer.drawRect(shadowRect, shadowCol);
            }
        }
        
        // Main container background
        glm::vec4 mainRect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        if (m_cornerRadius > 0) {
            context.renderer.drawRoundedRect(mainRect, m_backgroundColor, m_cornerRadius);
        } else {
            context.renderer.drawRect(mainRect, m_backgroundColor);
        }
        
        // Draw content
        SCompoundWidget::onPaint(context);
    }

private:
    glm::vec2 m_shadowOffset = {4.0f, 4.0f};
    glm::vec4 m_shadowColor = {0.0f, 0.0f, 0.0f, 0.5f};
    float m_shadowBlur = 8.0f;
    glm::vec4 m_backgroundColor = {0.2f, 0.2f, 0.22f, 1.0f};
    float m_cornerRadius = 4.0f;
};

} // namespace Engivix::UI




