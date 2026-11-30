#pragma once

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include <deque>
#include <functional>
#include <chrono>
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// Notification type for styling
enum class ENotificationType {
    Info,
    Success,
    Warning,
    Error
};

// Single notification data
struct FNotification {
    std::string Title;
    std::string Message;
    ENotificationType Type = ENotificationType::Info;
    float Duration = 5.0f; // Seconds before auto-dismiss
    float ElapsedTime = 0.0f;
    float FadeProgress = 1.0f; // 1.0 = fully visible, 0.0 = faded out
    bool Dismissing = false;
    
    FNotification(const std::string& title, const std::string& msg, 
                  ENotificationType type = ENotificationType::Info, float duration = 5.0f)
        : Title(title), Message(msg), Type(type), Duration(duration) {}
};

// Notification style
struct FNotificationStyle {
    glm::vec4 InfoColor = {0.2f, 0.5f, 0.8f, 0.95f};
    glm::vec4 SuccessColor = {0.2f, 0.7f, 0.3f, 0.95f};
    glm::vec4 WarningColor = {0.9f, 0.7f, 0.2f, 0.95f};
    glm::vec4 ErrorColor = {0.8f, 0.2f, 0.2f, 0.95f};
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 TitleColor = {1.0f, 1.0f, 1.0f, 1.0f};
    float CornerRadius = FCWGStyle::Radius::Notification;
    float Width = 300.0f;
    float Padding = FCWGStyle::Spacing::Pad_MD;
    float Spacing = FCWGStyle::Spacing::Medium;
    float FadeDuration = 0.3f;
};

// SNotificationList - Toast notification display widget
class SNotificationList : public SWidget {
public:
    // Style setter - unified fluent API (no more pointer overload)
    SNotificationList& style(const FNotificationStyle& s) {
        m_style = s;
        return *this;
    }
    
    SNotificationList& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    SNotificationList& maxNotifications(int max) {
        m_maxNotifications = max;
        return *this;
    }
    
    // Add a notification
    void addNotification(const std::string& title, const std::string& message, 
                         ENotificationType type = ENotificationType::Info,
                         float duration = 5.0f) {
        m_notifications.push_back({title, message, type, duration});
        
        // Limit max notifications
        while (m_notifications.size() > (size_t)m_maxNotifications) {
            m_notifications.pop_front();
        }
    }
    
    void addInfo(const std::string& title, const std::string& message, float duration = 5.0f) {
        addNotification(title, message, ENotificationType::Info, duration);
    }
    
    void addSuccess(const std::string& title, const std::string& message, float duration = 5.0f) {
        addNotification(title, message, ENotificationType::Success, duration);
    }
    
    void addWarning(const std::string& title, const std::string& message, float duration = 5.0f) {
        addNotification(title, message, ENotificationType::Warning, duration);
    }
    
    void addError(const std::string& title, const std::string& message, float duration = 5.0f) {
        addNotification(title, message, ENotificationType::Error, duration);
    }
    
    void clearAll() {
        m_notifications.clear();
    }

    virtual glm::vec2 computeDesiredSize() const override {
        const FNotificationStyle& s = m_style ? *m_style : s_defaultStyle;
        float height = 0;
        for (const auto& n : m_notifications) {
            height += 60.0f + s.Spacing; // Approximate height per notification
        }
        return {s.Width, height};
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }

    virtual void onPaint(const PaintContext& context) const override {
        const FNotificationStyle& s = m_style ? *m_style : s_defaultStyle;
        
        float y = m_AllottedGeometry.absolutePosition().y;
        float x = m_AllottedGeometry.absolutePosition().x;
        
        for (const auto& notif : m_notifications) {
            if (notif.FadeProgress <= 0.01f) continue;
            
            // Get color based on type
            glm::vec4 bgColor;
            switch (notif.Type) {
                case ENotificationType::Success: bgColor = s.SuccessColor; break;
                case ENotificationType::Warning: bgColor = s.WarningColor; break;
                case ENotificationType::Error: bgColor = s.ErrorColor; break;
                default: bgColor = s.InfoColor; break;
            }
            
            // Apply fade
            bgColor.a *= notif.FadeProgress;
            glm::vec4 textColor = s.TextColor;
            textColor.a *= notif.FadeProgress;
            
            // Calculate notification height
            float notifHeight = 50.0f;
            
            // Draw background
            glm::vec4 rect = {x, y, s.Width, notifHeight};
            context.renderer.drawRoundedRect(rect, bgColor, s.CornerRadius);
            
            // Draw title and message
            std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
            if (fr) {
                float textX = x + s.Padding;
                float textY = y + s.Padding;
                
                // Title
                float baselineY = textY + TextUtils::getAscent(fr);
                textX = TextUtils::drawText(context.renderer, fr, notif.Title, textX, baselineY, textColor);
                
                // Message
                textX = x + s.Padding;
                baselineY += TextUtils::getLineHeight(fr);
                glm::vec4 msgColor = textColor;
                msgColor.a *= 0.8f;
                TextUtils::drawText(context.renderer, fr, notif.Message, textX, baselineY, msgColor);
            }
            
            y += notifHeight + s.Spacing;
        }
    }
    
    //=========================================================================
    // Custom Tick Needs - Always tick to update notification animations
    //=========================================================================
    // This widget has custom onTick() logic for fade animations and dismissal.
    // We override needsTick() to return true when we have active notifications.
    //=========================================================================
    virtual bool needsTick() const override {
        // Always need ticking if we have notifications (for fade/dismiss animations)
        return !m_notifications.empty();
    }

    virtual void onTick(float deltaTime) override {
        const FNotificationStyle& s = m_style ? *m_style : s_defaultStyle;
        
        // Update notifications
        for (auto& notif : m_notifications) {
            notif.ElapsedTime += deltaTime;
            
            // Start fade out when duration expires
            if (notif.ElapsedTime >= notif.Duration && !notif.Dismissing) {
                notif.Dismissing = true;
            }
            
            // Fade animation
            if (notif.Dismissing) {
                notif.FadeProgress -= deltaTime / s.FadeDuration;
                if (notif.FadeProgress < 0) notif.FadeProgress = 0;
            }
        }
        
        // Remove fully faded notifications
        while (!m_notifications.empty() && m_notifications.front().FadeProgress <= 0) {
            m_notifications.pop_front();
        }
    }

private:
    std::deque<FNotification> m_notifications;
    int m_maxNotifications = 5;
    const FNotificationStyle* m_style = nullptr;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    
    static inline FNotificationStyle s_defaultStyle;
};

} // namespace Engivix::UI





