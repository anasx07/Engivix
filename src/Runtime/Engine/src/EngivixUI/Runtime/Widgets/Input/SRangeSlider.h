#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "Data/Property.h"
#include <functional>
#include <algorithm>
#include <cmath>

namespace Engivix::UI {

// FRangeSliderStyle now in Core/Styles/InputStyles.h

// Range slider with Min and Max handles
class SRangeSlider : public SLeafWidget {
public:
    using FOnRangeChanged = std::function<void(float, float)>;
    
    SRangeSlider& range(float min, float max) {
        m_valMin = min;
        m_valMax = max;
        return *this;
    }
    
    SRangeSlider& limits(float limitMin, float limitMax) {
        m_limitMin = limitMin;
        m_limitMax = limitMax;
        return *this;
    }
    
    SRangeSlider& onRangeChanged(FOnRangeChanged handler) {
        m_onRangeChanged = handler;
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SRangeSlider& style(const FRangeSliderStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Getters
    float getMin() const { return m_valMin; }
    float getMax() const { return m_valMax; }
    glm::vec2 getRange() const { return {m_valMin, m_valMax}; }
    
    // Two-way binding to TProperty<glm::vec2> (x=min, y=max)
    SRangeSlider& bindRange(TProperty<glm::vec2>& property) {
        // Property -> Widget
        m_bindingHandle = property.SubscribeAndCall([this](glm::vec2 v) {
            if (m_valMin != v.x || m_valMax != v.y) {
                m_valMin = v.x;
                m_valMax = v.y;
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
            float mouseRelX = m_lastMousePos.x - m_AllottedGeometry.absolutePosition.x;
            float width = m_AllottedGeometry.size.x;
            float ratio = std::clamp(mouseRelX / width, 0.0f, 1.0f);
            float clickedVal = m_limitMin + ratio * (m_limitMax - m_limitMin);
            
            // Determine which handle to grab
            float distMin = std::abs(clickedVal - m_valMin);
            float distMax = std::abs(clickedVal - m_valMax);
            
            if (distMin < distMax) {
                m_grabbedHandle = 1; // Min
            } else {
                m_grabbedHandle = 2; // Max
            }
            m_isDragging = true;
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            m_isDragging = false;
            m_grabbedHandle = 0;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }
    
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        m_lastMousePos = mouseEvent.position;
        if (m_isDragging) {
            updateFromMouse(mouseEvent.position);
        }
    }
    
    // virtual void onDrag(const glm::vec2& mousePos) override - HANDLED IN onMouseMove
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        m_lastMousePos = point;
        return SLeafWidget::hitTestChildren(point);
    }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return {100.0f, 20.0f};
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        float w = m_AllottedGeometry.size.x;
        float h = m_AllottedGeometry.size.y;
        float cy = context.parentGeometry.absolutePosition.y + h * 0.5f;
        float x = context.parentGeometry.absolutePosition.x;
        
        // Track
        glm::vec4 trackRect = {x, cy - m_style.Height * 0.5f, w, m_style.Height};
        context.renderer.drawRect(trackRect, m_style.Track.TintColor);
        
        // Range Fill
        float rangeW = m_limitMax - m_limitMin;
        if (rangeW <= 0.001f) rangeW = 1.0f;
        
        float rMin = (m_valMin - m_limitMin) / rangeW;
        float rMax = (m_valMax - m_limitMin) / rangeW;
        
        float screenMin = x + rMin * w;
        float screenMax = x + rMax * w;
        
        glm::vec4 fillRect = {screenMin, cy - m_style.Height * 0.5f, screenMax - screenMin, m_style.Height};
        context.renderer.drawRect(fillRect, m_style.Range.TintColor);
        
        // Thumbs
        float thumbR = m_style.ThumbSize * 0.5f;
        
        // Min Thumb
        glm::vec4 thumbMinRect = {screenMin - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f};
        context.renderer.drawRoundedRect(thumbMinRect, m_style.Thumb.TintColor, thumbR);
        
        // Max Thumb
        glm::vec4 thumbMaxRect = {screenMax - thumbR, cy - thumbR, thumbR * 2.0f, thumbR * 2.0f};
        context.renderer.drawRoundedRect(thumbMaxRect, m_style.Thumb.TintColor, thumbR);
    }

private:
    void updateFromMouse(const glm::vec2& mousePos) {
        float mouseRelX = mousePos.x - m_AllottedGeometry.absolutePosition.x;
        float width = m_AllottedGeometry.size.x;
        if (width <= 0) return;
        
        float ratio = std::clamp(mouseRelX / width, 0.0f, 1.0f);
        float newVal = m_limitMin + ratio * (m_limitMax - m_limitMin);
        
        if (m_grabbedHandle == 1) { // Min
            m_valMin = std::min(newVal, m_valMax);
        } else if (m_grabbedHandle == 2) { // Max
            m_valMax = std::max(newVal, m_valMin);
        }
        
        // Push to bound property
        if (m_boundProperty) {
            m_boundProperty->Set({m_valMin, m_valMax});
        }
        if (m_onRangeChanged) m_onRangeChanged(m_valMin, m_valMax);
    }

    float m_valMin = 0.0f;
    float m_valMax = 1.0f;
    float m_limitMin = 0.0f;
    float m_limitMax = 1.0f;
    
    bool m_isDragging = false;
    bool m_isHovered = false;
    int m_grabbedHandle = 0; // 0=None, 1=Min, 2=Max
    glm::vec2 m_lastMousePos = {0,0};
    
    FRangeSliderStyle m_style;
    FOnRangeChanged m_onRangeChanged;
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    TProperty<glm::vec2>* m_boundProperty = nullptr;
};

} // namespace Engivix::UI





