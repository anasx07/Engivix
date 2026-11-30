#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include <functional>

namespace Engivix::UI {

// FImageButtonStyle now in Core/Styles/ButtonStyles.h

class SImageButton : public SCompoundWidget {
public:
    using FOnClicked = std::function<void()>;
    
    SImageButton& imageTexture(unsigned int texId) {
        m_imageTexture = texId;
        return *this;
    }
    SImageButton& texture(unsigned int texId) { return imageTexture(texId); }
    
    SImageButton& imageSize(const glm::vec2& size) {
        m_imageSize = size;
        return *this;
    }
    SImageButton& size(const glm::vec2& s) { return imageSize(s); }
    SImageButton& size(float x, float y) { return imageSize({x, y}); }
    SImageButton& w(float val) { m_imageSize.x = val; return *this; }
    SImageButton& h(float val) { m_imageSize.y = val; return *this; }
    
    // Style setter - unified fluent API (no more pointer overload)
    SImageButton& style(const FImageButtonStyle& s) {
        m_style = s;
        return *this;
    }
    
    SImageButton& onClicked(FOnClicked handler) {
        m_onClicked = handler;
        return *this;
    }
    
    // --- Input ---
    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_enabled) {
            m_isPressed = true;
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed && m_isHovered) {
            m_isPressed = false;
            if (m_onClicked && m_enabled) {
                m_onClicked();
            }
            return FReply::Handled();
        }
        m_isPressed = false;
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
            if (m_onClicked) m_onClicked();
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; m_isPressed = false; }
    
    // --- Hit Testing ---
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (containsPoint(point)) {
            return shared_from_this();
        }
        return nullptr;
    }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        glm::vec2 size = m_imageSize;
        glm::vec2 contentSize = SCompoundWidget::computeDesiredSize();
        size.x = std::max(size.x, contentSize.x);
        size.y = std::max(size.y, contentSize.y);
        return size;
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        glm::vec4 tint = m_style.NormalTint.TintColor;
        // CornerConfig can be used for textured rounded rects in future
        
        if (!m_enabled) {
            tint = m_style.DisabledTint.TintColor;
        } else if (m_isPressed) {
            tint = m_style.PressedTint.TintColor;
        } else if (m_isHovered) {
            tint = m_style.HoveredTint.TintColor;
        }
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        // Draw image background
        if (m_imageTexture > 0) {
            context.renderer.drawTexturedRect(rect, {0, 0, 1, 1}, m_imageTexture, tint);
        }
        
        // Draw content overlay (like text label on top)
        SCompoundWidget::onPaint(context);
    }
    
    // --- Compatibility ---
    // Fluent enabled setter (setEnabled() removed for API consistency)
    SImageButton& enabled(bool e) { m_enabled = e; return *this; }

private:
    FImageButtonStyle m_style;
    FOnClicked m_onClicked;
    unsigned int m_imageTexture = 0;
    glm::vec2 m_imageSize = {64.0f, 64.0f};
    bool m_isHovered = false;
    bool m_isPressed = false;
    bool m_enabled = true;
};

} // namespace Engivix::UI





