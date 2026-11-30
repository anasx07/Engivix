#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include <functional>

namespace Engivix::UI {

// FToggleButtonStyle now in Core/Styles/ButtonStyles.h
// Local struct compatibility: uses same field names

class SToggleButton : public SCompoundWidget {
public:
    using FOnToggled = std::function<void(bool)>;
    
    SToggleButton& isToggled(bool toggled) {
        m_isToggled = toggled;
        return *this;
    }
    SToggleButton& isOn(bool on) { return isToggled(on); }
    
    // Style setter - unified fluent API (no more pointer overload)
    SToggleButton& style(const FToggleButtonStyle& s) {
        m_style = s;
        return *this;
    }
    
    SToggleButton& onToggled(FOnToggled handler) {
        m_onToggled = handler;
        return *this;
    }
    SToggleButton& onChanged(FOnToggled handler) { return onToggled(handler); }
    
    SToggleButton& padding(const FMargin& m) { m_style.ContentPadding = m; return *this; }
    SToggleButton& padding(float uniform) { return padding(FMargin(uniform)); }
    SToggleButton& padding(float h, float v) { return padding(FMargin(h, v)); }
    SToggleButton& padding(float l, float t, float r, float b) { return padding(FMargin(l, t, r, b)); }

    SToggleButton& p(const FMargin& m) { return padding(m); }
    SToggleButton& p(float val) { return padding(val); }
    SToggleButton& p(float h, float v) { return padding(h, v); }
    SToggleButton& p(float l, float t, float r, float b) { return padding(l, t, r, b); }
    
    bool getIsToggled() const { return m_isToggled; }
    
    // --- Input ---
    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_enabled) {
            m_isPressed = true;
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed) {
            m_isPressed = false;
            if (m_isHovered) {
                m_isToggled = !m_isToggled;
                if (m_onToggled) {
                    m_onToggled(m_isToggled);
                }
            }
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    // --- Keyboard Input ---
    virtual bool isFocusable() const override { return m_enabled; }

    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (!m_enabled) return FReply::Unhandled();
        EKeys key = keyEvent.key;
        if (key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) {
            m_isPressed = true;
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onKeyUp(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (!m_enabled) return FReply::Unhandled();
        EKeys key = keyEvent.key;
        if ((key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) && m_isPressed) {
            m_isPressed = false;
            m_isToggled = !m_isToggled;
            if (m_onToggled) m_onToggled(m_isToggled);
            return FReply::Handled(); 
        }
        return FReply::Unhandled();
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; m_isPressed = false; }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        glm::vec2 contentSize = SCompoundWidget::computeDesiredSize();
        // Style is always valid
        contentSize.x += m_style.ContentPadding.horizontal();
        contentSize.y += m_style.ContentPadding.vertical();
        return contentSize;
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        if (!m_content) return;
        
        FMargin padding = m_style.ContentPadding;
        
        Geometry contentGeo = allottedGeometry;
        contentGeo.render.absolutePosition.x += padding.Left;
        contentGeo.render.absolutePosition.y += padding.Top;
        contentGeo.render.size.x -= padding.horizontal();
        contentGeo.render.size.y -= padding.vertical();
        
        m_content->arrangeChildren(contentGeo);
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        // Style is always valid
        
        const FBrush* brush;
        if (m_isToggled) {
            if (m_isPressed) brush = &m_style.PressedOn;
            else if (m_isHovered) brush = &m_style.HoveredOn;
            else brush = &m_style.NormalOn;
        } else {
            if (m_isPressed) brush = &m_style.PressedOff;
            else if (m_isHovered) brush = &m_style.HoveredOff;
            else brush = &m_style.NormalOff;
        }
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        const CornerSpec& corners = m_style.CornerConfig;
        if (corners.isSharp()) {
            context.renderer.drawRect(rect, brush->TintColor);
        } else if (corners.hasComplexShapes() || !corners.isUniform()) {
            context.renderer.drawShape(rect, corners, brush->TintColor);
        } else {
            context.renderer.drawRoundedRect(rect, brush->TintColor, corners.topLeft.radius);
        }
        
        SCompoundWidget::onPaint(context);
    }

private:
    FToggleButtonStyle m_style;
    FOnToggled m_onToggled;
    bool m_isToggled = false;
    bool m_isHovered = false;
    bool m_isPressed = false;
};

} // namespace Engivix::UI





