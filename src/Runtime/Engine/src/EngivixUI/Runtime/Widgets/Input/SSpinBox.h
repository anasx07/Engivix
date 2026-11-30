#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/MathExpressionEvaluator.h"
#include "Engivix/Core/CommandHistory.h"
#include <functional>
#include <sstream>
#include <iomanip>
#include <cmath>
#include <format>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// FSpinBoxStyle now in Core/Styles/InputStyles.h

// ============================================================================
// SSpinBox - Numeric input with +/- buttons, drag scrubbing & math expressions
// ============================================================================
template<typename T = float>
class SSpinBox : public SCompoundWidget {
public:
    // Value
    SSpinBox& value(T val) {
        m_value = std::clamp(val, m_min, m_max);
        m_bCacheDirty = true;
        return *this;
    }
    
    T getValue() const { return m_value; }

    // Default Value & Reset (↺)
    SSpinBox& defaultValue(T def) {
        m_defaultValue = def;
        m_hasDefaultValue = true;
        return *this;
    }

    SSpinBox& showResetToDefault(bool show = true) {
        m_showResetToDefault = show;
        return *this;
    }

    bool hasDefaultValue() const { return m_hasDefaultValue; }
    T getDefaultValue() const { return m_defaultValue; }

    void resetToDefault() {
        if (m_hasDefaultValue) {
            setValue(m_defaultValue);
        }
    }
    
    // Range
    SSpinBox& min(T minVal) { m_min = minVal; m_value = std::clamp(m_value, m_min, m_max); return *this; }
    SSpinBox& max(T maxVal) { m_max = maxVal; m_value = std::clamp(m_value, m_min, m_max); return *this; }
    SSpinBox& range(T minVal, T maxVal) { m_min = minVal; m_max = maxVal; m_value = std::clamp(m_value, m_min, m_max); return *this; }
    
    // Step
    SSpinBox& step(T s) { m_step = s; return *this; }
    
    // Precision (for floats)
    SSpinBox& precision(int p) { m_precision = p; return *this; }
    
    // Size
    SSpinBox& width(float w) { m_width = w; return *this; }
    SSpinBox& height(float h) { m_height = h; return *this; }
    
    // Style setter - unified fluent API
    SSpinBox& style(const FSpinBoxStyle& s) { m_style = s; return *this; }
    
    // Allow drag to adjust
    SSpinBox& draggable(bool d) { m_draggable = d; return *this; }
    SSpinBox& dragSensitivity(float s) { m_dragSensitivity = s; return *this; }
    
    // Callback
    SSpinBox& onValueChanged(std::function<void(T)> callback) {
        m_onValueChanged = callback;
        return *this;
    }
    SSpinBox& onChanged(std::function<void(T)> callback) { return onValueChanged(callback); }

    // Font
    SSpinBox& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        return {m_width, m_height};
    }
    
    // --- Mouse Input ---
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { 
        m_isHovered = false; 
        m_hoveredButton = EButton::None;
        if (!m_isDragging) {
            UIApplication::get().resetCursor();
        }
    }
    
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        updateHoveredButton(mouseEvent.position);
        
        if (m_isDragging) {
            float delta = mouseEvent.position.x - m_lastMousePos.x;
            glm::vec2 winSize(1920.0f, 1080.0f);
            if (UIApplication::isSet()) {
                winSize = UIApplication::get().getHostWindowSize();
            }

            // Ignore teleportation jump across monitor edge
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

            float stepAmount = static_cast<float>(m_step) * m_dragSensitivity * speedMult;
            float rawDelta = delta * stepAmount;
            
            if constexpr (std::is_integral_v<T>) {
                T change = static_cast<T>(std::round(rawDelta));
                if (change == 0 && std::abs(delta) >= 1.0f) {
                    change = (delta > 0) ? 1 : -1;
                }
                setValue(m_value + change);
            } else {
                setValue(m_value + static_cast<T>(rawDelta));
            }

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
        } else {
            m_lastMousePos = mouseEvent.position;
        }
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            m_lastMousePos = mouseEvent.position;
            EButton btn = getButtonAtPosition(mouseEvent.position);
            
            if (btn == EButton::Increment) {
                m_pressedButton = EButton::Increment;
                incrementValue();
                return FReply::Handled().setFocus();
            } else if (btn == EButton::Decrement) {
                m_pressedButton = EButton::Decrement;
                decrementValue();
                return FReply::Handled().setFocus();
            } else if (btn == EButton::Reset) {
                resetToDefault();
                return FReply::Handled().setFocus();
            } else if (m_draggable && m_enabled && !m_isEditing) {
                // Start drag
                m_isDragging = true;
                m_dragStartPos = mouseEvent.position;
                m_lastMousePos = mouseEvent.position;
                m_dragStartValue = m_value;
                CommandHistory::BeginTransaction("SpinBox Drag");
                UIApplication::get().requestCursor(ECursorType::ResizeHorizontal);
                return FReply::Handled().capture().setFocus();
            }
        } else if (mouseEvent.button == EKeys::RightMouseButton) {
            // Right-click to reset to default if modified
            if (m_hasDefaultValue && std::abs(static_cast<double>(m_value - m_defaultValue)) > 1e-5) {
                resetToDefault();
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }

    virtual FReply onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            EButton btn = getButtonAtPosition(mouseEvent.position);
            if (btn == EButton::None) {
                m_isEditing = true;
                m_editText = getValueString();
                m_isDragging = false;
                return FReply::Handled().setFocus();
            }
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            m_pressedButton = EButton::None;
            if (m_isDragging) {
                m_isDragging = false;
                CommandHistory::EndTransaction();
                UIApplication::get().resetCursor();
                return FReply::Handled().release();
            }
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }

    virtual void onMouseCaptureLost() override {
        if (m_isDragging) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
        }
        m_pressedButton = EButton::None;
        UIApplication::get().resetCursor();
    }



    virtual ECursorType onCursorQuery() const override {
        if (m_isDragging) return ECursorType::ResizeHorizontal;
        if (m_isEditing) return ECursorType::IBeam;
        return ECursorType::None;
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        m_lastMousePos = point;
        if (containsPoint(point)) {
            return AsShared();
        }
        return nullptr;
    }
    
    // --- Keyboard & Character Input ---
    virtual bool isFocusable() const override { return true; }
    virtual bool isTextInputWidget() const override { return true; }

    virtual FReply onCharInput(const Geometry& myGeometry, const FCharEvent& charEvent) override {
        if (m_isEditing) {
            unsigned int c = charEvent.codepoint;
            if ((c >= '0' && c <= '9') || c == '.' || c == '-' || c == '+' ||
                c == '*' || c == '/' || c == '%' || c == '^' || c == '(' || c == ')' ||
                c == ',' || c == ' ' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
                m_editText += static_cast<char>(c);
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (m_isEditing) {
            if (keyEvent.key == EKeys::Enter) {
                commitEditText();
                m_isEditing = false;
                return FReply::Handled();
            }
            if (keyEvent.key == EKeys::Escape) {
                m_isEditing = false;
                return FReply::Handled();
            }
            if (keyEvent.key == EKeys::Backspace) {
                if (!m_editText.empty()) {
                    m_editText.pop_back();
                }
                return FReply::Handled();
            }
            return FReply::Handled();
        }

        EKeys key = keyEvent.key;
        if (key == EKeys::Up) { // Up
            setValue(m_value + m_step);
            return FReply::Handled();
        }
        if (key == EKeys::Down) { // Down
            setValue(m_value - m_step);
            return FReply::Handled();
        }
        if (key == EKeys::Right) { // Right (fine increment)
            setValue(m_value + m_step * 0.1f);
            return FReply::Handled();
        }
        if (key == EKeys::Left) { // Left (fine decrement)
            setValue(m_value - m_step * 0.1f);
            return FReply::Handled();
        }
        if (key == EKeys::Enter) {
            m_isEditing = true;
            m_editText = getValueString();
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }
    
    virtual void onFocusGained() override {
        SCompoundWidget::onFocusGained();
        m_isFocused = true;
    }
    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override {
        SCompoundWidget::onFocusLost(newFocus);
        m_isFocused = false;
        if (m_isEditing) {
            commitEditText();
            m_isEditing = false;
        }
        if (m_isDragging) {
            m_isDragging = false;
            CommandHistory::EndTransaction();
        }
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_AllottedGeometry;
        float x = geo.absolutePosition().x;
        float y = geo.absolutePosition().y;
        float w = geo.size().x;
        float h = geo.size().y;
        
        // Main background
        float textAreaWidth = w - m_style.ButtonWidth * 2;
        glm::vec4 mainRect = {x, y, textAreaWidth, h};
        glm::vec4 bgColor = m_isHovered ? m_style.BackgroundHovered.TintColor : m_style.Background.TintColor;
        context.renderer.drawRoundedRect(mainRect, bgColor, m_style.Corners.getRadius());
        
        // Border
        glm::vec4 fullRect = {x, y, w, h};
        glm::vec4 borderColor = m_isFocused ? m_style.BorderFocused.TintColor : m_style.Border.TintColor;
        context.renderer.drawRoundedRectOutline(fullRect, borderColor, m_style.Corners.getRadius(), 1.0f);
        
        // Reset indicator dot/glyph if value is modified from default
        if (m_hasDefaultValue && m_showResetToDefault && std::abs(static_cast<double>(m_value - m_defaultValue)) > 1e-5) {
            glm::vec4 resetIndicator = {x + 5.0f, y + h * 0.5f - 2.5f, 5.0f, 5.0f};
            glm::vec4 indColor = (m_hoveredButton == EButton::Reset) ? glm::vec4(1.0f, 0.9f, 0.3f, 1.0f) : glm::vec4(0.95f, 0.75f, 0.20f, 0.85f);
            context.renderer.drawRoundedRect(resetIndicator, indColor, 2.5f);
        }

        // Value text or editing text with cursor
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (fr) {
            const std::string& displayStr = m_isEditing ? (m_editText + "|") : getValueString();
            
            // Calculate text width
            float textWidth = TextUtils::measureTextWidth(fr, displayStr);
            float ascent = TextUtils::getAscent(fr);
            
            float textX = x + (textAreaWidth - textWidth) / 2.0f;
            float textY = y + (h + ascent) / 2.0f - 1.0f; // Adjusted vertical offset
            
            glm::vec4 txtCol = m_isEditing ? glm::vec4(1.0f, 0.9f, 0.4f, 1.0f) : m_style.Text.TintColor;
            TextUtils::drawText(context.renderer, fr, displayStr, textX, textY, txtCol);
        }
        
        // Decrement button (-)
        float btnX = x + w - m_style.ButtonWidth * 2;
        glm::vec4 decRect = {btnX, y, m_style.ButtonWidth, h};
        glm::vec4 decColor = m_pressedButton == EButton::Decrement ? m_style.ButtonPressed.TintColor :
                            (m_hoveredButton == EButton::Decrement ? m_style.ButtonHovered.TintColor : m_style.Button.TintColor);
        context.renderer.drawRect(decRect, decColor);
        
        // Minus sign
        float signY = y + h / 2.0f;
        glm::vec4 minusRect = {btnX + 5, signY - 1, m_style.ButtonWidth - 10, 2.0f};
        context.renderer.drawRect(minusRect, m_style.Arrow.TintColor);
        
        // Increment button (+)
        btnX = x + w - m_style.ButtonWidth;
        glm::vec4 incRect = {btnX, y, m_style.ButtonWidth, h};
        glm::vec4 incColor = m_pressedButton == EButton::Increment ? m_style.ButtonPressed.TintColor :
                            (m_hoveredButton == EButton::Increment ? m_style.ButtonHovered.TintColor : m_style.Button.TintColor);
        context.renderer.drawRect(incRect, incColor);
        
        // Plus sign (horizontal)
        glm::vec4 plusH = {btnX + 5, signY - 1, m_style.ButtonWidth - 10, 2.0f};
        context.renderer.drawRect(plusH, m_style.Arrow.TintColor);
        // Plus sign (vertical)
        float plusX = btnX + m_style.ButtonWidth / 2.0f;
        glm::vec4 plusV = {plusX - 1, y + 6.0f, 2.0f, h - 12.0f};
        context.renderer.drawRect(plusV, m_style.Arrow.TintColor);
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }

private:
    enum class EButton { None, Increment, Decrement, Reset };
    
    void incrementValue() {
        setValue(m_value + m_step);
    }
    
    void decrementValue() {
        setValue(m_value - m_step);
    }
    
    void commitEditText() {
        double result = 0.0;
        if (MathExpressionEvaluator::Evaluate(m_editText, result, static_cast<double>(m_value))) {
            setValue(static_cast<T>(result));
        } else {
            try {
                if constexpr (std::is_integral_v<T>) {
                    setValue(static_cast<T>(std::stoll(m_editText)));
                } else {
                    setValue(static_cast<T>(std::stod(m_editText)));
                }
            } catch (...) {
            }
        }
    }

    void setValue(T newValue) {
        newValue = std::clamp(newValue, m_min, m_max);
        if (newValue != m_value) {
            m_value = newValue;
            m_bCacheDirty = true;
            if (m_onValueChanged) {
                m_onValueChanged(m_value);
            }
        }
    }
    
    const std::string& getValueString() const {
        if (m_bCacheDirty) {
            if constexpr (std::is_floating_point_v<T>) {
                m_cachedValueStr = std::format("{:.{}f}", m_value, m_precision);
            } else {
                m_cachedValueStr = std::format("{}", m_value);
            }
            m_bCacheDirty = false;
        }
        return m_cachedValueStr;
    }
    
    EButton getButtonAtPosition(const glm::vec2& pos) const {
        const auto& geo = m_AllottedGeometry;
        float x = geo.absolutePosition().x;
        float w = geo.size().x;
        
        float decX = x + w - m_style.ButtonWidth * 2;
        float incX = x + w - m_style.ButtonWidth;
        
        if (pos.x >= incX && pos.x <= x + w) {
            return EButton::Increment;
        }
        if (pos.x >= decX && pos.x < incX) {
            return EButton::Decrement;
        }
        if (m_hasDefaultValue && m_showResetToDefault && std::abs(static_cast<double>(m_value - m_defaultValue)) > 1e-5) {
            if (pos.x >= x && pos.x <= x + 16.0f) {
                return EButton::Reset;
            }
        }
        return EButton::None;
    }
    
    void updateHoveredButton(const glm::vec2& pos) {
        m_hoveredButton = getButtonAtPosition(pos);
    }
    
    bool containsPoint(const glm::vec2& point) const {
        const auto& geo = m_AllottedGeometry;
        return point.x >= geo.absolutePosition().x && point.x <= geo.absolutePosition().x + geo.size().x &&
               point.y >= geo.absolutePosition().y && point.y <= geo.absolutePosition().y + geo.size().y;
    }

    T m_value = static_cast<T>(0);
    T m_min = std::numeric_limits<T>::lowest();
    T m_max = std::numeric_limits<T>::max();
    T m_step = static_cast<T>(1);
    int m_precision = 2;
    
    float m_width = 120.0f;
    float m_height = 28.0f;
    
    bool m_draggable = true;
    float m_dragSensitivity = 0.5f;
    bool m_isDragging = false;
    glm::vec2 m_dragStartPos{0, 0};
    T m_dragStartValue = static_cast<T>(0);
    
    bool m_isHovered = false;
    bool m_isFocused = false;
    EButton m_hoveredButton = EButton::None;
    EButton m_pressedButton = EButton::None;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    bool m_isEditing = false;
    std::string m_editText;

    bool m_hasDefaultValue = false;
    T m_defaultValue = static_cast<T>(0);
    bool m_showResetToDefault = true;

    FSpinBoxStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    std::function<void(T)> m_onValueChanged;
    
    mutable std::string m_cachedValueStr;
    mutable bool m_bCacheDirty = true;
    
    static inline FSpinBoxStyle s_defaultStyle;
};

// ============================================================================
// Convenience aliases
// ============================================================================
using SFloatSpinBox = SSpinBox<float>;
using SIntSpinBox = SSpinBox<int>;

} // namespace Engivix::UI
