#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/VisualStyles.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>

namespace Engivix::UI {

enum class ENotificationType { Info, Success, Warning, Error };

// FNotificationStyle now in Core/Styles/VisualStyles.h

// Toast-style notification widget
class SNotification : public SCompoundWidget {
public:
    SNotification() {
    }
    
    SNotification& type(ENotificationType t) {
        m_type = t;
        return *this;
    }
    
    SNotification& title(const std::string& t) {
        m_title = t;
        rebuild();
        return *this;
    }
    
    SNotification& message(const std::string& m) {
        m_message = m;
        rebuild();
        return *this;
    }
    
    SNotification& style(const FNotificationStyle& s) {
        m_style = &s;
        return *this;
    }
    
    SNotification& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<SNotification*>(this)->m_constructed = true;
            const_cast<SNotification*>(this)->rebuild();
        }
        return SCompoundWidget::computeDesiredSize();
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<SNotification*>(this)->m_constructed = true;
            const_cast<SNotification*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_constructed) {
            const_cast<SNotification*>(this)->m_constructed = true;
            const_cast<SNotification*>(this)->rebuild();
        }

        const FNotificationStyle& style = m_style ? *m_style : s_defaultStyle;
        
        glm::vec4 color;
        switch (m_type) {
            case ENotificationType::Success: color = style.SuccessColor; break;
            case ENotificationType::Warning: color = style.WarningColor; break;
            case ENotificationType::Error: color = style.ErrorColor; break;
            default: color = style.InfoColor; break;
        }
        
        glm::vec4 rect = {
            m_AllottedGeometry.absolutePosition().x,
            m_AllottedGeometry.absolutePosition().y,
            m_AllottedGeometry.size().x,
            m_AllottedGeometry.size().y
        };
        
        // Draw background
        context.renderer.drawRoundedRect(rect, color, style.CornerRadius);
        
        // Draw accent bar on left
        glm::vec4 accentRect = { rect.x, rect.y, rect.x + 4.0f, rect.w };
        glm::vec4 accentColor = color * 0.7f;
        accentColor.a = 1.0f;
        context.renderer.drawRect(accentRect, accentColor);
        
        // Draw content
        SCompoundWidget::onPaint(context);
    }

private:
    void rebuild() {
        if (!m_constructed) return;
        auto col = Engivix::UI::VStack().spacing(4.0f);
        
        if (!m_title.empty()) {
            auto titleLabel = Engivix::UI::Label(m_title);
            if (m_fontRenderer) titleLabel.font(m_fontRenderer);
            *col << titleLabel;
        }
        
        if (!m_message.empty()) {
            auto msgLabel = Engivix::UI::Label(m_message);
            if (m_fontRenderer) msgLabel.font(m_fontRenderer);
            *col << msgLabel;
        }
        
        auto padded = Engivix::UI::Box()
            .p(16, 10, 10, 10) // Extra left padding for accent
            .content(col);
        
        setContent(padded);
    }

    ENotificationType m_type = ENotificationType::Info;
    std::string m_title;
    std::string m_message;
    const FNotificationStyle* m_style = nullptr;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    
    static inline FNotificationStyle s_defaultStyle;
    bool m_constructed = false;
};

} // namespace Engivix::UI






