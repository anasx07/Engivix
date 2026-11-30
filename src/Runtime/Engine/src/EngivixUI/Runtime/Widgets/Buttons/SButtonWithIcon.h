#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/ButtonStyles.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "../Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "SButton.h"
#include <functional>
#include <string>

namespace Engivix::UI {

// SButtonWithIcon - Button with icon and text (Refactored to use Composition)
class SButtonWithIcon : public SCompoundWidget {
public:
    using FOnClicked = std::function<void()>;
    
    SButtonWithIcon() {
        m_button = CreateRef<SButton>();
        m_contentBox = Engivix::UI::HStack();
        m_icon = CreateRef<SIcon>();
        m_label = CreateRef<STextBlock>();
        
        // Default layout: Icon | Label
        // Use addSlot(widget) to properly register children via addChild()
        *m_contentBox << Engivix::UI::hSlot().autoWidth().vCenter()[m_icon];
        *m_contentBox << Engivix::UI::hSlot().fill(1.0f).vCenter().hLeft()[m_label];
        
        m_contentBox->spacing(6.0f); // Default spacing
        
        m_button->setContent(m_contentBox);
        m_button->setOnClicked([this]() {
            if(m_onClicked) m_onClicked();
        });
        
        setContent(m_button);
    }
    
    SButtonWithIcon& text(const std::string& t) {
        m_label->text(t);
        updateLayout(); 
        return *this;
    }
    
    SButtonWithIcon& iconTexture(unsigned int texId) {
        m_icon->texture(texId);
        updateLayout();
        return *this;
    }
    
    SButtonWithIcon& iconTexture(TextureHandle tex) {
        m_icon->texture(tex);
        updateLayout();
        return *this;
    }
    
    SButtonWithIcon& iconName(const std::string& name) {
        m_icon->iconName(name);
        updateLayout();
        return *this;
    }
    
    SButtonWithIcon& iconPosition(bool iconOnLeft) {
        // Rebuild or just reorder? Rebuild is safer with slot system
        m_contentBox->clearSlots();
        if (iconOnLeft) {
            *m_contentBox << Engivix::UI::hSlot().autoWidth().vCenter()[m_icon];
            *m_contentBox << Engivix::UI::hSlot().fill(1.0f).vCenter()[m_label];
        } else {
            *m_contentBox << Engivix::UI::hSlot().fill(1.0f).vCenter().hRight()[m_label];
            *m_contentBox << Engivix::UI::hSlot().autoWidth().vCenter()[m_icon];
        }
        return *this;
    }
    
    SButtonWithIcon& variant(EButtonVariant v) {
        m_variant = v;
        updateInternalStyle();
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SButtonWithIcon& style(const FButtonWithIconStyle& s) {
        m_style = s;
        m_stylePtr = &m_style;
        updateInternalStyle();
        return *this;
    }
    
    // Note: void setOnClicked() removed for fluent API consistency
    SButtonWithIcon& onClicked(FOnClicked handler) {
        m_onClicked = handler;
        return *this;
    }

    SButtonWithIcon& font(std::shared_ptr<IFontRenderer> fr) {
        m_label->font(std::move(fr));
        return *this;
    }

    SButtonWithIcon& enabled(bool e) {
        m_button->setEnabled(e);
        return *this;
    }
    
    bool isEnabled() const { return m_button->isFocusable(); } // Check enablement
    
    // API compatibility - no longer needed overrides for mouse input
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return m_button->getDesiredSize();
    }

    virtual void onTick(float deltaTime) override {
        SCompoundWidget::onTick(deltaTime);
        
        // Sync Colors
        if (!m_stylePtr) return;
        const auto& s = *m_stylePtr;
        
        glm::vec4 targetTextColor = s.SolidText; // Default
        glm::vec4 targetIconColor = s.SolidText;
        
        if (!m_button->isFocusable()) {
             targetTextColor = s.DisabledText;
             targetIconColor = s.DisabledText;
        } else {
             switch(m_variant) {
                 case EButtonVariant::Solid:
                     targetTextColor = s.SolidText;
                     targetIconColor = s.SolidText;
                     break;
                 case EButtonVariant::Outline:
                     targetTextColor = s.OutlineText;
                     targetIconColor = s.OutlineText;
                     break;
                 case EButtonVariant::Ghost:
                     targetTextColor = s.GhostText;
                     targetIconColor = s.GhostText;
                     break;
                 case EButtonVariant::Link:
                     targetTextColor = s.GhostText;
                     targetIconColor = s.GhostText;
                     break;
             }
        }
        
        // Use animation? SButton uses Spring.
        if (!m_animInitialized) {
            m_textAnim.setCurrent(targetTextColor);
            m_iconAnim.setCurrent(targetIconColor);
            m_animInitialized = true;
        }
        
        m_textAnim.setTarget(targetTextColor);
        m_iconAnim.setTarget(targetIconColor);
        
        // Match SButton animation speed (approx)
        m_textAnim.springTick(25.0f, 0.75f, deltaTime);
        m_iconAnim.springTick(25.0f, 0.75f, deltaTime);
        
        m_label->color(m_textAnim.current());
        m_icon->color(m_iconAnim.current());
    }

private:
    void updateLayout() {
        bool hasIcon = (m_icon->getTexture() != nullptr);
        bool hasText = !m_label->getText().empty();
        

        m_icon->setWidthOverride(m_style.IconSize);
        m_icon->setHeightOverride(m_style.IconSize);
        
        m_contentBox->spacing((hasIcon && hasText) ? m_style.Spacing : 0.0f);
        m_icon->setVisibility((hasIcon || !hasText) ? EVisibility::Visible : EVisibility::Collapsed); 
    }

    void updateInternalStyle() {
        if (!m_stylePtr) return;
        
        // Use shared helper
        FButtonStyle bs = ButtonStyleFromVariant(*m_stylePtr, m_variant);
        m_button->style(bs);
        
        updateLayout();
    }

    Ref<SButton> m_button;
    Ref<SHorizontalBox> m_contentBox;
    Ref<SIcon> m_icon;
    Ref<STextBlock> m_label;
    
    FButtonWithIconStyle m_style;
    const FButtonWithIconStyle* m_stylePtr = &m_style; 
    
    EButtonVariant m_variant = EButtonVariant::Solid;
    FOnClicked m_onClicked;
    
    // Animation
    FAnimatedColor m_textAnim;
    FAnimatedColor m_iconAnim;
    bool m_animInitialized = false;
};

} // namespace Engivix::UI






