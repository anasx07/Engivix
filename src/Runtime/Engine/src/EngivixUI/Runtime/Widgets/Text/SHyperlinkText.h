#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// Hyperlink text - clickable text link
class SHyperlinkText : public SLeafWidget {
public:
    using FOnClicked = std::function<void()>;
    
    SHyperlinkText& text(const std::string& t) {
        m_text = t;
        return *this;
    }
    
    SHyperlinkText& url(const std::string& u) {
        m_url = u;
        return *this;
    }
    
    SHyperlinkText& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }
    
    SHyperlinkText& hoverColor(const glm::vec4& c) {
        m_hoverColor = c;
        return *this;
    }
    
    SHyperlinkText& onClicked(FOnClicked handler) {
        m_onClicked = handler;
        return *this;
    }
    
    SHyperlinkText& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isHovered && m_onClicked) {
            m_onClicked();
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed) {
            m_isPressed = false;
            // Only trigger if still hovered
            if (m_isHovered) {
                if (m_onClicked) {
                    m_onClicked();
                }
            }
            return FReply::Handled();
        }
        m_isPressed = false;
        return FReply::Unhandled();
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; m_isPressed = false; }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        // Use TextUtils which handles font fallback
        if (!TextUtils::hasFontRenderer(m_fontRenderer) || m_text.empty()) {
            return {0, 16.0f};
        }
        
        float width = TextUtils::measureTextWidth(m_fontRenderer, m_text);
        float height = TextUtils::getLineHeight(m_fontRenderer);
        return {width, height};
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        if (!TextUtils::hasFontRenderer(m_fontRenderer) || m_text.empty()) return;
        
        glm::vec4 textColor = m_isHovered ? m_hoverColor : m_color;
        
        float x = context.parentGeometry.absolutePosition().x;
        float y = context.parentGeometry.absolutePosition().y + TextUtils::getAscent(m_fontRenderer);
        float startX = x;
        
        float finalX = TextUtils::drawText(context.renderer, m_fontRenderer, m_text, x, y, textColor);
        
        // Draw underline
        float underlineY = y + 2.0f;
        context.renderer.drawRect({startX, underlineY, finalX, underlineY + 1}, textColor);
    }

private:
    std::string m_text;
    std::string m_url;
    glm::vec4 m_color = {0.4f, 0.6f, 1.0f, 1.0f}; // Link blue
    glm::vec4 m_hoverColor = {0.6f, 0.8f, 1.0f, 1.0f};
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FOnClicked m_onClicked;
    bool m_isHovered = false;
    bool m_isPressed = false;
};

} // namespace Engivix::UI




