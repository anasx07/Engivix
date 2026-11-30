#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "Animation/Animation.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <functional>
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// FToolButtonStyle now in Core/Styles/MenuStyles.h

// A toolbar button (icon-based)
class SToolButton : public SLeafWidget {
public:
    using FOnClicked = std::function<void()>;
    
    SToolButton& icon(const std::string& iconChar) {
        m_iconChar = iconChar;
        return *this;
    }
    
    SToolButton& tooltip(const std::string& tip) {
        m_tooltip = tip;
        return *this;
    }
    
    SToolButton& onClicked(FOnClicked handler) {
        m_onClicked = handler;
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SToolButton& style(const FToolButtonStyle& s) {
        m_style = s;
        m_bgAnim.setCurrent(s.Normal);
        m_bgAnim.setTarget(s.Normal);
        return *this;
    }
    
    SToolButton& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        const FToolButtonStyle& s = m_style;
        return {s.Size, s.Size};
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        const FToolButtonStyle& s = m_style;
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition.x,
            m_AllottedGeometry.absolutePosition.y,
            m_AllottedGeometry.size.x,
            m_AllottedGeometry.size.y
        };
        
        // Background - use animated color
        glm::vec4 bg = m_bgAnim.current();
        
        if (s.CornerRadius > 0) {
            context.renderer.drawRoundedRect(rect, bg, s.CornerRadius);
        } else {
            context.renderer.drawRect(rect, bg);
        }
        
        // Icon character
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (fr && !m_iconChar.empty()) {
            float cx = rect.x + rect.z / 2.0f - 5.0f;
            float cy = rect.y + rect.w / 2.0f + 5.0f;
            
            TextUtils::drawText(context.renderer, fr, m_iconChar, cx, cy, s.IconColor);
        }
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { 
        m_isHovered = true; 
        m_bgAnim.setTarget(m_style.Hovered);
    }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { 
        m_isHovered = false; 
        m_isPressed = false; 
        m_bgAnim.setTarget(m_style.Normal);
    }

    virtual bool needsTick() const override {
        if (SWidget::needsTick()) return true;
        if (m_bgAnim.isAnimating()) return true;
        return false;
    }
    
    // Implement onTick for color animation
    virtual void onTick(float deltaTime) override {
        m_bgAnim.springTick(20.0f, 0.7f, deltaTime);
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isHovered && m_enabled) {
            if (m_onClicked) m_onClicked();
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed) {
            m_isPressed = false;
            if (m_onClicked) {
                m_onClicked();
            }
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }

private:
    std::string m_iconChar;
    std::string m_tooltip;
    FOnClicked m_onClicked;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FToolButtonStyle m_style;
    bool m_isHovered = false;
    bool m_isPressed = false;
    
    // Animated background color
    mutable FAnimatedColor m_bgAnim;
};

} // namespace Engivix::UI





