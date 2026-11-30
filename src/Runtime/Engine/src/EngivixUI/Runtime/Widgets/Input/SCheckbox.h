#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "Data/Property.h"
#include "Data/Observable.h"
#include <functional>

namespace Engivix::UI {

// FCheckboxStyle now in Core/Styles/InputStyles.h

class SCheckbox : public SCompoundWidget {
public:
    using FOnCheckStateChanged = std::function<void(bool)>;

    SCheckbox() {
        setFocusable(true);
        setCursor(ECursorType::Hand);
    }
    
    SCheckbox& isChecked(bool checked) {
        m_isChecked = checked;
        return *this;
    }
    
    SCheckbox& isChecked(bool* ptr) {
        m_isChecked = ptr;
        return *this;
    }

    SCheckbox& isChecked(std::function<bool()> getter, std::function<void(const bool&)> setter) {
        m_isChecked = TObservable<bool>(std::move(getter), std::move(setter));
        return *this;
    }
    
    SCheckbox& onCheckStateChanged(FOnCheckStateChanged handler) {
        m_onCheckStateChanged = handler;
        return *this;
    }
    SCheckbox& onChanged(FOnCheckStateChanged handler) { return onCheckStateChanged(handler); }

    SCheckbox& label(const std::string& t) {
        auto lbl = CreateRef<SLabel>();
        lbl->text(t);
        setContent(lbl);
        return *this;
    }

    // Style setter - unified fluent API (no more pointer overload)
    SCheckbox& style(const FCheckboxStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Two-way binding to TProperty<bool>
    SCheckbox& bindChecked(TProperty<bool>& property) {
        // Property -> Widget
        m_bindingHandle = property.SubscribeAndCall([this](bool v) {
            m_isChecked = v;
        });
        // Widget -> Property
        m_boundProperty = &property;
        return *this;
    }
    
    // Declarative content
    SCheckbox& operator[](Ref<SWidget> content) {
        setContent(content);
        return *this;
    }
    
    bool isChecked() const { return m_isChecked.Get(); }
    
    // --- Input ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && isEnabled()) {
            GetInputState().isPressed = true;
            return FReply::Handled().setFocus().capture();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && isPressed()) {
            GetInputState().isPressed = false;
            
            bool wasHovered = m_isHovered || GetInputState().isHovered || containsPoint(mouseEvent.position);
            if (wasHovered) {
                bool newState = !m_isChecked.Get();
                m_isChecked.Set(newState);
                
                // Push to bound property
                if (m_boundProperty) {
                    m_boundProperty->Set(newState);
                }
                if (m_onCheckStateChanged) {
                    m_onCheckStateChanged(newState);
                }
                invalidate(EInvalidateReason::Paint, false);
            }
            
            return FReply::Handled().release();
        }
        GetInputState().isPressed = false;
        return FReply::Unhandled();
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; GetInputState().isPressed = false; }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        float boxSize = m_style.BoxSize;
        glm::vec2 contentSize = SCompoundWidget::computeDesiredSize();
        float width = boxSize + 6.0f + contentSize.x;
        if (contentSize.x == 0.0f) {
            width = std::max(width, 100.0f); // Generous 100px hit area if no label is set!
        }
        return {width, std::max(boxSize, contentSize.y)};
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        if (m_content) {
            float boxSize = m_style.BoxSize;
            Geometry contentGeo;
            contentGeo.render.absolutePosition = {
                allottedGeometry.absolutePosition().x + boxSize + 6.0f,
                allottedGeometry.absolutePosition().y
            };
            contentGeo.render.size = {
                allottedGeometry.size().x - boxSize - 6.0f,
                allottedGeometry.size().y
            };
            contentGeo.render.scale = allottedGeometry.scale();
            m_content->arrangeChildren(contentGeo);
        }
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        float boxSize = m_style.BoxSize;
        float cornerRadius = m_style.Corners.getRadius();
        
        bool checked = m_isChecked.Get();
        
        bool enabled = isEnabled();
        FBrush bg = checked ? m_style.CheckedNormal : m_style.UncheckedNormal;
        if (enabled && m_isHovered) {
             bg = checked ? m_style.CheckedHovered : m_style.UncheckedHovered;
        }
        
        glm::vec4 bgColor = bg.TintColor;
        glm::vec4 checkColor = m_style.CheckmarkColor.TintColor;
        
        if (!enabled) {
            bgColor.a *= 0.5f;
            checkColor.a *= 0.5f;
        }
        
        // Draw Box
        glm::vec2 myPos = m_AllottedGeometry.absolutePosition();
        if (myPos.x == 0.0f && myPos.y == 0.0f && m_AllottedGeometry.size().x == 0.0f) {
            myPos = context.parentGeometry.absolutePosition();
        }
        float h = m_AllottedGeometry.size().y > 0.0f ? m_AllottedGeometry.size().y : boxSize;
        glm::vec4 boxRect = {
            myPos.x,
            myPos.y + (h - boxSize) * 0.5f,
            boxSize,
            boxSize
        };
        
        context.renderer.drawRoundedRect(boxRect, bgColor, cornerRadius);
        
        // Draw Checkmark
        if (checked) {
            float pad = 2.0f; // Slightly less padding for icon
            glm::vec4 checkRect = {
                boxRect.x + pad, boxRect.y + pad,
                boxRect.z - pad * 2.0f, boxRect.w - pad * 2.0f
            };
            glm::vec4 finalCheckColor = m_style.CheckmarkColor.TintColor;
            if (!enabled) finalCheckColor.a *= 0.5f;
            context.renderer.drawIcon(checkRect, "check", finalCheckColor);
        }
        
        // Draw Content
        SCompoundWidget::onPaint(context);
    }

private:
    FCheckboxStyle m_style;
    TObservable<bool> m_isChecked = false;
    bool m_isHovered = false;
    FOnCheckStateChanged m_onCheckStateChanged;
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    TProperty<bool>* m_boundProperty = nullptr;
};

} // namespace Engivix::UI





