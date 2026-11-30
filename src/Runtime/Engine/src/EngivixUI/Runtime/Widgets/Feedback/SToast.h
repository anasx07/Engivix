#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include <string>
#include <functional>

namespace Engivix::UI {

enum class EToastType {
    Info,
    Success,
    Warning,
    Error
};

// ============================================================================
// SToast - Transient notification
// ============================================================================
class SToast : public SCompoundWidget {
public:
    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        rebuild();
    }

    SToast& message(const std::string& msg) { m_message = msg; return *this; }
    SToast& type(EToastType t) { m_type = t; return *this; }
    SToast& duration(float seconds) { m_duration = seconds; return *this; }
    
    SToast& font(std::shared_ptr<IFontRenderer> fr) { m_fontRenderer = std::move(fr); return *this; }
    
    // Callback when toast expires
    SToast& onExpired(std::function<void()> cb) { m_onExpired = cb; return *this; }

    //=========================================================================
    // Custom Animation Needs - Toast fade in/out animation
    //=========================================================================
    // This widget needs tick for fade in/out and auto-dismiss timing.
    //=========================================================================
    virtual bool needsTick() const override {
        return m_elapsed < m_duration; // Need tick until duration expires
    }

    // --- Lifecycle ---
    virtual void onTick(float deltaTime) override {
        // Fade In
        if (m_elapsed < m_fadeInTime) {
            m_opacity = m_elapsed / m_fadeInTime;
        } 
        // Fade Out
        else if (m_elapsed > m_duration - m_fadeOutTime) {
            float remaining = m_duration - m_elapsed;
            m_opacity = remaining / m_fadeOutTime;
            if (m_opacity < 0) m_opacity = 0;
        } 
        // Hold
        else {
            m_opacity = 1.0f;
        }
        
        m_elapsed += deltaTime;
        
        if (m_elapsed >= m_duration) {
            if (m_onExpired) m_onExpired();
             // In a real system, manager would remove this widget
        }
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        // Apply opacity to children?
        // SCompoundWidget doesn't propagate opacity auto yet.
        // We handle painting manually or set opacity on child? 
        // SBorder has color, we can modulate alpha.
        // SLabel has color, modulate alpha.
        
        // Hack: Modify content color before paint? 
        // Better: Custom paint that applies alpha to everything drawn?
        // UIRenderer doesn't have global alpha stack.
        
        // We'll update the border color alpha in onTick or rebuild?
        // onTick is cleaner. But we need to access the children.
        
        // Optimization: Just set opacity in onPaint before calling base.
        // BUT base calls children onPaint which uses their stored colors.
        
        // Let's manually paint internal border with alpha.
        if (m_contentWidget) {
            // Check if content is SBorder
            auto border = dynamic_pointer_cast<SBorder>(m_contentWidget);
            if (border) {
                glm::vec4 c = border->getColor();
                c.a = m_baseAlpha * m_opacity;
                border->color(c);
                
                // Content of border (Label)
                auto lbl = dynamic_pointer_cast<SLabel>(border->getContent());
                if (lbl) {
                    glm::vec4 tc = lbl->getColor(); // defaults?
                    tc.a = m_opacity; // assuming white/black text
                    lbl->color(tc);
                }
            }
        }
        
        SCompoundWidget::onPaint(context);
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        const_cast<SToast*>(this)->construct();
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        const_cast<SToast*>(this)->construct();
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    void rebuild() {
        auto border = CreateRef<SBorder>();
        
        const auto& theme = Application::currentTheme();
        glm::vec4 typeColor = theme.AccentPrimary; // Default for Info
        
        switch(m_type) {
            case EToastType::Info:    typeColor = theme.AccentPrimary; break;
            case EToastType::Success: typeColor = theme.SuccessColor; break;
            case EToastType::Warning: typeColor = theme.WarningColor; break;
            case EToastType::Error:   typeColor = theme.ErrorColor; break;
        }
        
        // Use theme colors for border
        border->color(theme.BackgroundSecondary); // Background color of the toast
        border->borderColor(typeColor); // Accent border color based on type
        m_baseAlpha = border->getColor().a; // Store base alpha from the theme's background color
        border->cornerRadius(6.0f);
        border->padding(FMargin(15, 10));
        
        auto label = CreateRef<SLabel>();
        label->text(m_message);
        label->color(theme.TextColor); // Use theme text color
        if (m_fontRenderer) label->font(m_fontRenderer);
        
        border->setContent(label);
        
        m_contentWidget = border; // Store for alpha update
        setContent(border);
    }

    std::string m_message;
    EToastType m_type = EToastType::Info;
    float m_duration = 3.0f;
    float m_elapsed = 0.0f;
    float m_fadeInTime = 0.3f;
    float m_fadeOutTime = 0.5f;
    float m_opacity = 0.0f;
    float m_baseAlpha = 1.0f;
    
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    std::function<void()> m_onExpired;
    
    Ref<SWidget> m_contentWidget;
    bool m_constructed = false;
};

} // namespace Engivix::UI





