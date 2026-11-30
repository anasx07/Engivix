#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Data/Property.h"
#include "SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Text/MathExpressionEvaluator.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"

#include <string>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <format>
#include <initializer_list>
#include <cmath>
#include <functional>

namespace Engivix::UI {

// ============================================================================
// SNumberField - Numeric input with Math Evaluation, Drag Scrubbing & Reset
// ============================================================================
class SNumberField : public SCompoundWidget {
public:
    enum class EType { Integer, Float };
    
    using FOnValueChanged = std::function<void(float)>;
    using FOnValueCommitted = std::function<void(float)>;

    SNumberField() {
        m_inputBox = CreateRef<SEditableText>();
        m_label = CreateRef<SLabel>();
        m_label->text("");
        m_label->setVisibility(EVisibility::Collapsed);
        
        // Allow numeric and math expression characters (+, -, *, /, %, ^, (), letters for pi/sqrt/etc.)
        m_inputBox->setInputFilter([](unsigned int c) {
            return (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' ||
                   c == '*' || c == '/' || c == '%' || c == '^' || c == '(' || c == ')' ||
                   c == ',' || c == ' ' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        });
        
        m_inputBox->onTextCommitted([this](const std::string& text) {
            parseAndCommit(text);
        });

        // Small yellow reset arrow button (â†º) to restore default value in 1 click
        m_resetBtn = SNew(SButton).padding(2, 1).widthOverride(16.0f).heightOverride(16.0f)
            .tooltip("Reset to Default")
            .content(SNew(SIcon).iconName("rotate-ccw").iconSize(11).color(glm::vec4(0.95f, 0.75f, 0.20f, 1.0f)))
            .onClicked([this]() {
                if (m_hasDefaultValue) {
                    setValueInternal(m_defaultValue);
                    if (m_onValueCommitted) m_onValueCommitted(m_value);
                }
            }).widget;
        m_resetBtn->color(glm::vec4(0.0f));
        m_resetBtn->normal().color(glm::vec4(0.0f));
        m_resetBtn->hovered().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.08f));
        m_resetBtn->clicked().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.15f));
        m_resetBtn->visibility(EVisibility::Collapsed);
        
        updateText();
        
        // Build internal layout
        auto row = Engivix::UI::HStack().spacing(4.0f);
        
        *row << Engivix::UI::hSlot().autoWidth().vCenter()[m_label];
        *row << Engivix::UI::hSlot().fill(1.0f)[m_inputBox];
        *row << Engivix::UI::hSlot().autoWidth().vCenter()[m_resetBtn];
        
        setContent(row);
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }
    
    SNumberField& type(EType t) {
        m_type = t;
        updateText();
        return *this;
    }
    
    SNumberField& value(float v) {
        m_value = v;
        updateText();
        updateResetButton();
        return *this;
    }
    
    SNumberField& label(const std::string& text) {
        m_label->text(text);
        m_label->setVisibility(text.empty() ? EVisibility::Collapsed : EVisibility::Visible);
        return *this;
    }
    
    SNumberField& min(float v) { m_min = v; return *this; }
    SNumberField& max(float v) { m_max = v; return *this; }
    
    float getValue() const { return m_value; }
    void previewValue(float v) { setValueInternal(v); }
    void commitValue(float v) {
        setValueInternal(v);
        if (m_onValueCommitted) m_onValueCommitted(m_value);
    }
    Ref<SEditableText> getInputBox() const { return m_inputBox; }

    // --- Reset to Default (â†º) ---
    SNumberField& defaultValue(float def) {
        m_defaultValue = def;
        m_hasDefaultValue = true;
        updateResetButton();
        return *this;
    }
    
    SNumberField& showResetToDefault(bool show = true) {
        m_showResetToDefault = show;
        updateResetButton();
        return *this;
    }
    
    bool hasDefaultValue() const { return m_hasDefaultValue; }
    float getDefaultValue() const { return m_defaultValue; }
    
    void updateResetButton() {
        if (!m_resetBtn) return;
        bool isModified = m_hasDefaultValue && m_showResetToDefault && (std::abs(m_value - m_defaultValue) > 1e-4f);
        m_resetBtn->visibility(isModified ? EVisibility::Visible : EVisibility::Collapsed);
    }
    
    SNumberField& onValueChanged(FOnValueChanged handler) {
        m_onValueChanged = handler;
        return *this;
    }
    SNumberField& onChanged(FOnValueChanged handler) { return onValueChanged(handler); }
    
    SNumberField& onValueCommitted(FOnValueCommitted handler) {
        m_onValueCommitted = handler;
        return *this;
    }
    
    SNumberField& style(const FEditableTextStyle& s) {
        m_inputBox->style(s);
        return *this;
    }

    SNumberField& font(std::shared_ptr<IFontRenderer> fr) {
        m_inputBox->font(fr);
        m_label->font(fr);
        return *this;
    }

    // Two-way binding to TProperty<float>
    SNumberField& bindValue(TProperty<float>& property) {
        // Property -> Widget
        m_bindingHandle = property.SubscribeAndCall([this](float v) {
            if (m_value != v) {
                m_value = v;
                updateText();
                updateResetButton();
            }
        });
        // Widget -> Property
        m_boundProperty = &property;
        return *this;
    }

    // --- Painting ---
    virtual bool isTextInputWidget() const override { return true; }
    virtual void onPaint(const PaintContext& context) const override {
        // Draw Focus Ring (if field or its internal input has focus)
        if (isFocused() || m_inputBox->isFocused()) {
            glm::vec4 rect = {
                m_AllottedGeometry.absolutePosition().x,
                m_AllottedGeometry.absolutePosition().y,
                m_AllottedGeometry.size().x,
                m_AllottedGeometry.size().y
            };
            context.drawFocusRingDefault(rect, 4.0f);
        }
        
        // Elevate layer for inner input box and reset button above field background / focus ring
        if (context.elementList) {
            context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
        }

        SCompoundWidget::onPaint(context);

        if (context.elementList) {
            context.elementList->PopLayer();
        }
    }

    // --- Mouse Input for Dragging with Modifier Speeds & Infinite Wrap ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        // Dragging Logic from label or field
        if (mouseEvent.button == EKeys::LeftMouseButton && m_label->isVisible() && m_isLabelHovered) {
             m_isDragging = true;
             m_dragStartValue = m_value;
             m_lastMousePos = mouseEvent.position;
             CommandHistory::BeginTransaction("Drag Property");
             return FReply::Handled().capture(); 
        }

        // Focus Logic
        if (mouseEvent.button == EKeys::LeftMouseButton && m_enabled && m_isHovered) {
             m_isFocused = true;
             if (m_inputBox) {
                 return FReply::Handled().setFocus(m_inputBox);
             }
             return FReply::Handled().setFocus();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isDragging) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
            if (m_onValueCommitted) m_onValueCommitted(m_value);
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        SCompoundWidget::onMouseMove(myGeometry, mouseEvent);
        if (m_isDragging) {
            float delta = mouseEvent.position.x - m_lastMousePos.x;
            
            glm::vec2 winSize(1920.0f, 1080.0f);
            if (UIApplication::isSet()) {
                winSize = UIApplication::get().getHostWindowSize();
            }

            // Ignore large jump when mouse wraps around screen edge
            if (std::abs(delta) > winSize.x * 0.4f) {
                delta = 0.0f;
            }

            // Modifier Speeds:
            // Shift = x10 Fast
            // Alt = x0.05 High Precision
            // Ctrl = x0.1 Fine
            float speedMult = 1.0f;
            if (mouseEvent.hasShift()) speedMult = 10.0f;
            else if (mouseEvent.hasAlt()) speedMult = 0.05f;
            else if (mouseEvent.hasCtrl()) speedMult = 0.1f;

            float sensitivity = (m_type == EType::Integer) ? 0.1f : 0.01f;
            float newValue = m_value + delta * sensitivity * speedMult;
            if (m_type == EType::Integer) {
                newValue = std::round(newValue);
            }
            setValueInternal(newValue);

            // Infinite Mouse Wrap
            if (mouseEvent.position.x >= winSize.x - 4.0f) {
                glm::vec2 wrapPos(4.0f, mouseEvent.position.y);
                if (UIApplication::isSet()) UIApplication::get().setMousePosition(wrapPos);
                m_lastMousePos = wrapPos;
            } else if (mouseEvent.position.x <= 4.0f) {
                glm::vec2 wrapPos(winSize.x - 4.0f, mouseEvent.position.y);
                if (UIApplication::isSet()) UIApplication::get().setMousePosition(wrapPos);
                m_lastMousePos = wrapPos;
            } else {
                m_lastMousePos = mouseEvent.position;
            }
        }
    }
    
    virtual void onDrag(const glm::vec2& mousePos) override {
        // Fallback for drag interfaces without FMouseEvent
        if (m_isDragging) {
            float delta = mousePos.x - m_lastMousePos.x;
            float sensitivity = (m_type == EType::Integer) ? 0.1f : 0.01f;
            float newValue = m_value + delta * sensitivity;
            if (m_type == EType::Integer) newValue = std::round(newValue);
            setValueInternal(newValue);
            m_lastMousePos = mousePos;
        }
    }

    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override {
        if (m_isDragging) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
            if (m_onValueCommitted) m_onValueCommitted(m_value);
        }
        SCompoundWidget::onFocusLost(newFocus);
    }
    
    // Custom hit testing to detect hover on label
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        m_lastMousePos = point;
        
        auto hit = SCompoundWidget::hitTestChildren(point);
        if (hit == m_label) {
            m_isLabelHovered = true;
            return AsShared(); // Hijack label hit to handle drag
        } else {
            m_isLabelHovered = false;
        }
        
        return hit;
    }

private:
    void setValueInternal(float v) {
        if (m_min < m_max) {
            v = std::clamp(v, m_min, m_max);
        }
        
        if (m_value != v) {
            m_value = v;
            updateText();
            updateResetButton();
            // Push to bound property
            if (m_boundProperty) {
                m_boundProperty->Set(m_value);
            }
            if (m_onValueChanged) m_onValueChanged(m_value);
        }
    }

    void parseAndCommit(const std::string& text) {
        double result = 0.0;
        if (MathExpressionEvaluator::Evaluate(text, result, static_cast<double>(m_value))) {
            if (m_type == EType::Integer) result = std::round(result);
            setValueInternal(static_cast<float>(result));
            if (m_onValueCommitted) m_onValueCommitted(m_value);
        } else {
            try {
                float v = std::stof(text);
                if (m_type == EType::Integer) v = std::round(v);
                setValueInternal(v);
                if (m_onValueCommitted) m_onValueCommitted(m_value);
            } catch (...) {
                updateText();
            }
        }
    }
    
    void updateText() {
        if (m_type == EType::Integer) {
            m_inputBox->text(std::to_string((int)m_value));
        } else {
            std::string s = std::format("{:.3f}", m_value);
            // Remove trailing zeros
            s.erase(s.find_last_not_of('0') + 1, std::string::npos);
            if (s.back() == '.') s.pop_back();
            m_inputBox->text(s);
        }
    }

    Ref<SEditableText> m_inputBox;
    Ref<SLabel> m_label;
    Ref<SButton> m_resetBtn;
    
    EType m_type = EType::Float;
    float m_value = 0.0f;
    float m_min = 0.0f;
    float m_max = 0.0f; // If min >= max, no limit
    
    bool m_hasDefaultValue = false;
    float m_defaultValue = 0.0f;
    bool m_showResetToDefault = true;

    FOnValueChanged m_onValueChanged;
    FOnValueCommitted m_onValueCommitted;
    
    // Drag interaction
    bool m_isDragging = false;
    bool m_isLabelHovered = false;
    float m_dragStartValue = 0.0f;
    glm::vec2 m_lastMousePos = {0,0};
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    TProperty<float>* m_boundProperty = nullptr;

    bool m_isFocused = false;
    bool m_isHovered = false;

    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; m_isLabelHovered = false; }
};

} // namespace Engivix::UI
