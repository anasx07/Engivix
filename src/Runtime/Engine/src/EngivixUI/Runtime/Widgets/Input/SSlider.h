#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "Animation/Animation.h"
#include "Data/Property.h"
#include "Data/Observable.h"
#include "Engivix/Core/CommandHistory.h"
#include <functional>
#include <algorithm>

namespace Engivix::UI {

// FSliderStyle now in Core/Styles/InputStyles.h

class SSlider : public SLeafWidget {
public:
    using FOnValueChanged = std::function<void(float)>;
    
    SSlider() {
        setFocusable(true);
    }
    
    SSlider& value(float v) {
        m_value = v;
        return *this;
    }
    
    // Pointer binding (ImGui style)
    SSlider& value(float* ptr) {
        m_value = ptr;
        return *this;
    }

    // Delegate binding
    SSlider& value(std::function<float()> getter, std::function<void(const float&)> setter) {
        m_value = TObservable<float>(std::move(getter), std::move(setter));
        return *this;
    }

    SSlider& minValue(float v) { m_minValue = v; return *this; }
    SSlider& min(float v) { return minValue(v); }
    SSlider& maxValue(float v) { m_maxValue = v; return *this; }
    SSlider& max(float v) { return maxValue(v); }
    
    // Visual customization passthrough to style
    SSlider& trackHeight(float h) { m_style.trackHeight(h); return *this; }
    SSlider& thumbSize(float s) { m_style.thumbSize(s); return *this; }
    SSlider& thumbColor(const FBrush& b) { m_style.thumbColor(b); return *this; }
    SSlider& fillColor(const FBrush& b) { m_style.fillColor(b); return *this; }
    
    SSlider& onValueChanged(FOnValueChanged handler) {
        m_onValueChanged = handler;
        return *this;
    }
    SSlider& onChanged(FOnValueChanged handler) { return onValueChanged(handler); }
    
    // Style setter - unified fluent API (no more pointer overload)
    SSlider& style(const FSliderStyle& s) {
        m_style = s;
        m_thumbAnim.setCurrent(s.ThumbColor.TintColor);
        m_thumbAnim.setTarget(s.ThumbColor.TintColor);
        return *this;
    }
    
    // Two-way binding to TProperty<float>
    SSlider& bindValue(TProperty<float>& property) {
        // Property -> Widget
        m_bindingHandle = property.SubscribeAndCall([this](float v) {
            // Only update local value if in Value mode?
            // TProperty implies ownership elsewhere, so we likely use Pointer/Delegate mode logic internally?
            // Actually, keep TProperty explicitly separate for now or refactor to TObservable completely?
            // For now, let's just sync to local value
            // But wait, m_value is Observable now. 
            // Ideally we just bind m_value to the property methods?
            /*
            m_value = TObservable<float>(
                [&property](){ return property.Get(); },
                [&property](const float& v){ property.Set(v); }
            );
            */
            // But for backward compat/specific usage, original logic:
             m_value = v;
        });
        // Widget -> Property (stored for onDrag)
        m_boundProperty = &property;
        return *this;
    }
    
    float getValue() const { return m_value.Get(); }
    
    // --- Input ---
    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_enabled) {
            m_isDragging = true;
            CommandHistory::BeginTransaction("Drag Slider");
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            if (m_isDragging) {
                m_isDragging = false;
                CommandHistory::EndTransaction();
            }
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override {
        if (m_isDragging) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
        }
        SLeafWidget::onFocusLost(newFocus);
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { 
        m_isHovered = true; 
        m_thumbAnim.setTarget(m_style.ThumbHoveredColor.TintColor);
    }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { 
        m_isHovered = false; 
        if (!m_isDragging) {
            m_thumbAnim.setTarget(m_style.ThumbColor.TintColor);
        }
    }
    
    // Implement onTick for color animation
    virtual void onTick(float deltaTime) override {
        m_thumbAnim.springTick(22.0f, 0.65f, deltaTime);
    }

    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        (void)myGeometry;
        if (!m_enabled) return FReply::Unhandled();
        if (keyEvent.key == EKeys::Left || keyEvent.key == EKeys::Right) {
            const float step = std::max(0.001f, (m_maxValue - m_minValue) * 0.05f);
            const float delta = (keyEvent.key == EKeys::Right) ? step : -step;
            const float nextVal = std::clamp(m_value.Get() + delta, m_minValue, m_maxValue);
            if (std::abs(nextVal - m_value.Get()) > 0.0001f) {
                m_value.Set(nextVal);
                if (m_boundProperty) m_boundProperty->Set(nextVal);
                if (m_onValueChanged) m_onValueChanged(nextVal);
            }
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual void onDrag(const glm::vec2& mousePos) override {
        float thumbSize = m_style.ThumbSize;
        float trackStart = m_AllottedGeometry.absolutePosition().x + thumbSize * 0.5f;
        float trackEnd = m_AllottedGeometry.absolutePosition().x + m_AllottedGeometry.size().x - thumbSize * 0.5f;
        float trackWidth = trackEnd - trackStart;
        
        if (trackWidth > 0) {
            float ratio = (mousePos.x - trackStart) / trackWidth;
            ratio = std::clamp(ratio, 0.0f, 1.0f);
            float newValue = m_minValue + ratio * (m_maxValue - m_minValue);
            
            float currentValue = m_value.Get();
            if (std::abs(newValue - currentValue) > 0.0001f) {
                m_value.Set(newValue);
                
                // Push to bound property (Legacy support)
                if (m_boundProperty) {
                    m_boundProperty->Set(newValue);
                }
                if (m_onValueChanged) {
                    m_onValueChanged(newValue);
                }
            }
        }
    }
    
    bool isDragging() const { return m_isDragging; }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return {100.0f, std::max(20.0f, m_style.TrackHeight)};
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        float thumbSize = m_style.ThumbSize;
        float trackHeight = m_style.TrackHeight;
        float cornerRadius = m_style.Corners.getRadius();
        
        float width = m_AllottedGeometry.size().x;
        float height = m_AllottedGeometry.size().y;
        float x = context.parentGeometry.absolutePosition().x;
        float y = context.parentGeometry.absolutePosition().y;
        
        float centerY = y + height * 0.5f;
        
        // Draw Track (Background)
        glm::vec4 trackRect = {
            x + thumbSize * 0.5f, centerY - trackHeight * 0.5f,
            width - thumbSize, trackHeight
        };
        context.renderer.drawRoundedRect(trackRect, m_style.TrackColor.TintColor, cornerRadius);
        
        // Draw Fill (Progress)
        float currentVal = m_value.Get();
        float ratio = (currentVal - m_minValue) / (m_maxValue - m_minValue);
        float fillWidth = (width - thumbSize) * ratio;
        
        if (fillWidth > 0) {
            glm::vec4 fillRect = {
                x + thumbSize * 0.5f, centerY - trackHeight * 0.5f,
                fillWidth, trackHeight
            };
            context.renderer.drawRoundedRect(fillRect, m_style.FillColor.TintColor, cornerRadius);
        }
        
        // Draw Thumb - use animated color
        float thumbX = x + thumbSize * 0.5f + fillWidth;
        glm::vec4 thumbRect = {
            thumbX - thumbSize * 0.5f, centerY - thumbSize * 0.5f,
            thumbSize, thumbSize
        };
        
        context.renderer.drawRoundedRect(thumbRect, m_thumbAnim.current(), thumbSize * 0.5f);
    }

private:
    FSliderStyle m_style;
    TObservable<float> m_value = 0.0f;
    float m_minValue = 0.0f;
    float m_maxValue = 1.0f;
    
    bool m_isHovered = false;
    bool m_isDragging = false;
    
    FOnValueChanged m_onValueChanged;
    
    // Animated thumb color
    mutable FAnimatedColor m_thumbAnim;
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    TProperty<float>* m_boundProperty = nullptr;

public:
    // Declarative Mixins to expose methods to SNew/SAssignNew
    template<typename T> friend struct TDeclarativeBuilder;
    
    // We need to specifically expose the overloads we added
    // The macro below likely creates a proxy calls.
    // If CWG_DECLARATIVE_MIXIN isn't set up for overloads, we might need a workaround.
    // However, looking at standard Slate, typically the Builder allows access if public.
    // But Declarative.h uses a template wrapper that only exposes SPECIFIC methods via macro, 
    // OR it inherits all methods if TDeclarativeBuilder isn't specialized weirdly.
    
    // Wait, Declarative.h "is not a member of TDeclarativeBuilder".
    // This implies TDeclarativeBuilder<SSlider> doesn't have a value() method.
    // Usually declarative builders use "CWG_DECLARATIVE_ARG" macro to generate the builder method.
};

} // namespace Engivix::UI







