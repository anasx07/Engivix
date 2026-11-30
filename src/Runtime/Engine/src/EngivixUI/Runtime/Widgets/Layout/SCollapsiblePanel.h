#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>

namespace Engivix::UI {

// Collapsible panel with animated height transition
class SCollapsiblePanel : public SCompoundWidget {
public:
    SCollapsiblePanel() {
    }
    
    SCollapsiblePanel& title(const std::string& t) {
        m_title = t;
        rebuild();
        return *this;
    }
    
    SCollapsiblePanel& collapsed(bool c) {
        m_targetCollapsed = c;
        if (!m_animating) {
            m_collapsed = c;
            m_animProgress = c ? 0.0f : 1.0f;
        }
        return *this;
    }
    
    SCollapsiblePanel& animationSpeed(float speed) {
        m_animSpeed = speed;
        return *this;
    }
    
    SCollapsiblePanel& headerColor(const glm::vec4& c) {
        m_headerColor = c;
        return *this;
    }
    
    SCollapsiblePanel& contentColor(const glm::vec4& c) {
        m_contentColor = c;
        return *this;
    }
    
    SCollapsiblePanel& contentWidget(Ref<SWidget> widget) {
        m_contentWidget = widget;
        m_contentHeight = widget ? widget->computeDesiredSize().y : 0.0f;
        rebuild();
        return *this;
    }
    
    SCollapsiblePanel& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }
    
    void toggle() {
        m_targetCollapsed = !m_targetCollapsed;
        m_animating = true;
    }
    
    bool isCollapsed() const { return m_collapsed; }

    virtual bool needsTick() const override {
        return m_animating || SCompoundWidget::needsTick();
    }

    virtual void onTick(float deltaTime) override {
        if (m_animating) {
            float target = m_targetCollapsed ? 0.0f : 1.0f;
            float diff = target - m_animProgress;
            
            if (std::abs(diff) < 0.005f) {
                m_animProgress = target;
                m_collapsed = m_targetCollapsed;
                m_animating = false;
                rebuild();
            } else {
                m_animProgress += diff * std::min(1.0f, m_animSpeed * deltaTime * 12.0f);
            }
            invalidateLayout();
            invalidate(EInvalidateReason::Paint);
        }
        
        SCompoundWidget::onTick(deltaTime);
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SCollapsiblePanel*>(this)->m_constructed = true;
            const_cast<SCollapsiblePanel*>(this)->rebuild();
        }
        float headerHeight = 30.0f;
        float visibleContent = m_contentHeight * m_animProgress;
        return {SCompoundWidget::computeDesiredSize().x, headerHeight + visibleContent};
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<SCollapsiblePanel*>(this)->m_constructed = true;
            const_cast<SCollapsiblePanel*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

    virtual void onPaint(const PaintContext& context) const override {
        float x = context.parentGeometry.absolutePosition.x;
        float y = context.parentGeometry.absolutePosition.y;
        float w = m_AllottedGeometry.size.x;
        float headerHeight = 30.0f;
        
        // Draw header
        glm::vec4 headerRect = {x, y, w, headerHeight};
        context.renderer.drawRect(headerRect, m_headerColor);
        
        // Draw content background (clipped by animation)
        if (m_animProgress > 0.01f) {
            float contentH = m_contentHeight * m_animProgress;
            glm::vec4 contentRect = {x, y + headerHeight, x + w, y + headerHeight + contentH};
            context.renderer.drawRect(contentRect, m_contentColor);
        }
        
        SCompoundWidget::onPaint(context);
    }

private:
    void rebuild() {
        if (!m_constructed) return;
        auto col = Engivix::UI::VStack().spacing(0);
        
        // Header button
        std::string arrow = m_collapsed ? "> " : "v ";
        auto header = Engivix::UI::Button(arrow + m_title)
            .onClicked([this]() { toggle(); });
        if (m_fontRenderer) header.font(m_fontRenderer);
        *col << header;
        
        // Content (always added but height controlled by animation)
        if (m_contentWidget && m_animProgress > 0.01f) {
            *col << m_contentWidget;
        }
        
        setContent(col);
    }

    std::string m_title = "Panel";
    bool m_collapsed = false;
    bool m_targetCollapsed = false;
    bool m_animating = false;
    float m_animProgress = 1.0f; // 0 = collapsed, 1 = expanded
    float m_animSpeed = 5.0f;
    float m_contentHeight = 0.0f;
    
    glm::vec4 m_headerColor = {0.22f, 0.22f, 0.25f, 1.0f};
    glm::vec4 m_contentColor = {0.18f, 0.18f, 0.2f, 1.0f};
    Ref<SWidget> m_contentWidget;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;
};

} // namespace Engivix::UI





