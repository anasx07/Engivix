#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Styles/VisualStyles.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <functional>

namespace Engivix::UI {

enum class EToastType { Info, Success, Warning, Error };

// Toast notification with auto-dismiss functionality
class SToast : public SCompoundWidget {
public:
    SToast() {
    }
    
    SToast& type(EToastType t) {
        m_type = t;
        return *this;
    }
    
    SToast& message(const std::string& m) {
        m_message = m;
        rebuild();
        return *this;
    }
    
    SToast& duration(float seconds) {
        m_duration = seconds;
        return *this;
    }
    
    SToast& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }

    SToast& onDismiss(std::function<void()> callback) {
        m_onDismiss = callback;
        return *this;
    }
    
    SToast& show() {
        if (!m_constructed) {
            m_constructed = true;
            rebuild();
        }
        m_visible = true;
        m_timer = 0.0f;
        m_alpha = 1.0f;
        return *this;
    }
    
    bool isVisible() const { return m_visible; }

    //=========================================================================
    // Custom Animation Needs - Toast auto-dismiss and fade
    //=========================================================================
    // This widget needs tick when visible for auto-dismiss and fade animation.
    //=========================================================================
    virtual bool needsTick() const override {
        return m_visible;
    }

    virtual void onTick(float deltaTime) override {
        if (!m_visible) return;
        
        m_timer += deltaTime;
        
        // Fade out during last 0.5 seconds
        float fadeStart = m_duration - 0.5f;
        if (m_timer > fadeStart) {
            m_alpha = 1.0f - (m_timer - fadeStart) / 0.5f;
            if (m_alpha < 0.0f) m_alpha = 0.0f;
        }
        
        // Auto-dismiss
        if (m_timer >= m_duration) {
            m_visible = false;
            if (m_onDismiss) m_onDismiss();
        }
        
        SCompoundWidget::onTick(deltaTime);
    }

    // Style setter - unified fluent API (no more pointer overload)
    SToast& style(const FNotificationStyle& s) { m_style = s; return *this; }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_visible) return;
        
        glm::vec4 color;
        switch (m_type) {
            case EToastType::Success: color = m_style.SuccessColor; break;
            case EToastType::Warning: color = m_style.WarningColor; break;
            case EToastType::Error: color = m_style.ErrorColor; break;
            default: color = m_style.InfoColor; break;
        }
        color.a = m_alpha;
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        context.renderer.drawRoundedRect(rect, color, m_style.CornerRadius);
        SCompoundWidget::onPaint(context);
    }

private:
    void rebuild() {
        if (!m_constructed) return;
        auto padded = CreateRef<SBox>();
        padded->padding(m_style.Padding);
        
        auto label = CreateRef<SLabel>();
        label->text(m_message);
        if (m_fontRenderer) label->font(m_fontRenderer);
        
        padded->setContent(label);
        setContent(padded);
    }

    EToastType m_type = EToastType::Info;
    std::string m_message;
    float m_duration = 3.0f;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    std::function<void()> m_onDismiss;
    
    bool m_visible = false;
    float m_timer = 0.0f;
    float m_alpha = 1.0f;
    bool m_constructed = false;
    
    FNotificationStyle m_style;
};

} // namespace Engivix::UI






