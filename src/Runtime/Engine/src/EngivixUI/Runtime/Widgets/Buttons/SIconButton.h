#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include "../Visual/SIcon.h"
#include "SButton.h"
#include <functional>

namespace Engivix::UI {

// SIconButton - Minimal button with icon (Composition Refactor)
class SIconButton : public SCompoundWidget {
public:
    using FOnClicked = std::function<void()>;
    
    SIconButton() {
        m_button = CreateRef<SButton>();
        m_icon = CreateRef<SIcon>();
        
        m_button->setContent(m_icon);
        m_button->onClicked([this]() {
            if(m_onClicked && m_enabled) m_onClicked();
        });
        
        setContent(m_button);
    }
    
    SIconButton& iconTexture(unsigned int texId) {
        m_icon->texture(texId);
        return *this;
    }
    
    SIconButton& iconTexture(TextureHandle tex) {
        m_icon->texture(tex);
        return *this;
    }

    SIconButton& icon(const std::string& name) {
        m_icon->iconName(name);
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SIconButton& style(const FIconButtonStyle& s) {
        m_style = s;
        updateInternalStyle();
        return *this;
    }
    
    SIconButton& onClicked(FOnClicked handler) {
        m_onClicked = handler;
        return *this;
    }
    
    SIconButton& tooltip(const std::string& tip) {
        m_tooltip = tip;
        // Tooltip support depends on SCompoundWidget mechanics or SButton?
        // Inherited widgets might need to set tooltip on the internal button?
        // Assume SWidget tooltip mechanism. 
        // If SWidget has setTooltip, we should call it on ourselves or m_button.
        // Let's assume standard SWidget usage:
        // setTooltip(tip); 
        // But for now just storing it as original code did. 
        return *this;
    }

    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override {
        // Original SIconButton had fixed size style.Size
        return {m_style.Size, m_style.Size};
    }

    virtual void onTick(float deltaTime) override {
        SCompoundWidget::onTick(deltaTime);
        
        glm::vec4 iconColor = m_style.IconColor;
        
        if (!m_button->isEnabled()) { // Changed from isFocusable to isEnabled for consistency with IconColorDisabled
             iconColor = m_style.IconColorDisabled;
        } else if (m_button->isPressed()) {
             iconColor = m_style.IconColorPressed; // Changed from IconColorHovered to IconColorPressed
        } else if (m_button->isHovered()) {
             iconColor = m_style.IconColorHovered;
        }
        
        m_icon->color(iconColor);
    }
    
    // --- Compatibility ---
    // Fluent enabled setter (setEnabled() removed for API consistency)
    SIconButton& enabled(bool e) {
        m_enabled = e;
        m_button->enabled(e);
        return *this;
    }

private:
    void updateInternalStyle() {
        FButtonStyle bs;
        bs.Normal = m_style.Normal;
        bs.Hovered = m_style.Hovered;
        bs.Pressed = m_style.Pressed;
        bs.Disabled = m_style.Disabled;
        bs.CornerConfig = m_style.CornerConfig;
        
        // SIconButton had fixed size logic in computeDesiredSize, 
        // but internal content padding matters for icon positioning?
        // Original logic: "x = geo.absolutePosition.x + (geo.size.x - iconSize) * 0.5f;" (Centered)
        // SButton aligns content to Center by default.
        
        m_icon->setWidthOverride(m_style.IconSize);
        m_icon->setHeightOverride(m_style.IconSize);
        
        m_button->style(bs);
    }

    Ref<SButton> m_button;
    Ref<SIcon> m_icon;
    
    FIconButtonStyle m_style;
    FOnClicked m_onClicked;
    std::string m_tooltip;
    bool m_enabled = true;
};

} // namespace Engivix::UI





