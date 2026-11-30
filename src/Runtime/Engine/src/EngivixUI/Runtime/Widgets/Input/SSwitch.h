#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "Data/Property.h"
#include "Renderer/UIBackend.h"
#include <functional>

namespace Engivix::UI {

// FSwitchStyle now in Core/Styles/InputStyles.h

// Toggle switch (mobile style)
class SSwitch : public SLeafWidget {
public:
    using FOnToggled = std::function<void(bool)>;
    
    SSwitch& isOn(bool on) {
        m_isOn = on;
        m_animProgress = on ? 1.0f : 0.0f;
        return *this;
    }
    
    SSwitch& isOn(bool* ptr) {
        if (ptr) {
            isOn(*ptr);
            // Optionally set up auto-sync? For now, just set initial state.
        }
        return *this;
    }
    
    SSwitch& onToggled(FOnToggled handler) {
        m_onToggled = handler;
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SSwitch& style(const FSwitchStyle& s) {
        m_style = s;
        return *this;
    }
    
    bool getIsOn() const { return m_isOn; }
    
    // Two-way binding to TProperty<bool>
    SSwitch& bindOn(TProperty<bool>& property) {
        // Property -> Widget
        m_bindingHandle = property.SubscribeAndCall([this](bool v) {
            if (m_isOn != v) {
                m_isOn = v;
                m_animProgress = v ? 1.0f : 0.0f;
            }
        });
        // Widget -> Property
        m_boundProperty = &property;
        return *this;
    }
    
    // --- Input ---
    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_enabled) {
            m_isOn = !m_isOn;
            // Push to bound property
            if (m_boundProperty) {
                m_boundProperty->Set(m_isOn);
            }
            if (m_onToggled) m_onToggled(m_isOn);
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isHovered) {
            // The toggle logic has moved to onMouseButtonDown for immediate feedback.
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; }

    //=========================================================================
    // Custom Animation Needs - Always tick when animating
    //=========================================================================
    // This widget has custom animation state (m_animProgress) for smooth thumb
    // animation. We override needsTick() to ensure we're ticked while the
    // switch is animating between on/off states.
    //=========================================================================
    virtual bool needsTick() const override {
        float target = m_isOn ? 1.0f : 0.0f;
        return std::abs(m_animProgress - target) > 0.01f;
    }

    // --- Animation ---
    virtual void onTick(float deltaTime) override {
        // Smooth animation towards target state
        float target = m_isOn ? 1.0f : 0.0f;
        float speed = 8.0f; // Animation speed multiplier
        
        if (m_animProgress < target) {
            m_animProgress = std::min(m_animProgress + deltaTime * speed, target);
        } else if (m_animProgress > target) {
            m_animProgress = std::max(m_animProgress - deltaTime * speed, target);
        }
    }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return {m_style.Width, m_style.Height};
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        const auto& theme = UIApplication::currentTheme();
        const auto& style = theme.Switch;
        
        float h = m_style.Height;
        float w = m_style.Width;
        float r = h * 0.5f;
        
        glm::vec4 rect = {
            context.parentGeometry.absolutePosition.x,
            context.parentGeometry.absolutePosition.y,
            w,
            h
        };
        
        // Draw Track
        glm::vec4 trackColor;
        
        if (m_isOn) {
            // Check Style override
            if (m_style.TrackOn.Type == EBrushType::Color) trackColor = m_style.TrackOn.TintColor;
            else trackColor = theme.AccentPrimary;
        } else {
            if (m_style.TrackOff.Type == EBrushType::Color) trackColor = m_style.TrackOff.TintColor;
            else trackColor = theme.BackgroundTertiary;
        }
        
        if (m_isHovered && !m_isOn && m_style.TrackOff.Type != EBrushType::Color) {
             trackColor = theme.BackgroundSecondary; // Subtle highlight only if not overridden
        }
        
        context.renderer.drawRoundedRect(rect, trackColor, r);
        
        // Draw Thumb - use m_animProgress for smooth animation
        float thumbSize = h - m_style.ThumbPadding * 2;
        float thumbTravel = w - h; // Total distance thumb can move
        float thumbX = context.parentGeometry.absolutePosition.x + m_style.ThumbPadding + (thumbTravel * m_animProgress);
        float thumbY = context.parentGeometry.absolutePosition.y + m_style.ThumbPadding;
        
        glm::vec4 thumbRect = {thumbX, thumbY, thumbSize, thumbSize};
        
        glm::vec4 thumbColor = theme.ForegroundPrimary;
        if (m_style.Thumb.Type == EBrushType::Color) thumbColor = m_style.Thumb.TintColor;
        
        context.renderer.drawRoundedRect(thumbRect, thumbColor, thumbSize * 0.5f);
    }

private:
    bool m_isOn = false;
    bool m_isHovered = false;
    bool m_enabled = true;
    FSwitchStyle m_style; // Default style
    FOnToggled m_onToggled;
    mutable float m_animProgress = 0.0f; // Animation progress 0.0 (off) to 1.0 (on)
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    TProperty<bool>* m_boundProperty = nullptr;
};

} // namespace Engivix::UI





