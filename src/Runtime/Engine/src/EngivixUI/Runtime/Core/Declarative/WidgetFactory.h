#pragma once

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
// Text
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Text/SLabel.h"
// Buttons
#include "Widgets/Buttons/SButton.h"
#include "Widgets/Buttons/SButtonWithIcon.h"
#include "Widgets/Buttons/SIconButton.h"
#include "Widgets/Buttons/SRadioButton.h"
#include "Widgets/Buttons/SToggleButton.h"
// Input
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SCheckbox.h"
#include "Widgets/Input/SColorPicker.h"
#include "Widgets/Input/SComboBox.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Input/SSwitch.h"
// Layout
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SGridPanel.h"
#include "Widgets/Layout/SOverlay.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Layout/SSplitter.h"
// Visual & Feedback
#include "Widgets/Visual/SImage.h"
#include "Widgets/Feedback/SProgressBar.h"
// Menus
#include "Widgets/Menu/SMenuBar.h"

#include "Core/Interfaces/IFontRenderer.h"
#include <memory>
#include <functional>

namespace Engivix::UI {

// ============================================================================
// Quick Widget Creation Helpers
// ============================================================================

// Forward declaration
template <typename T> struct WidgetBuilder;

// Create any widget with automatic type deduction and Fluent Builder wrapper!
template<typename T, typename... Args>
[[deprecated("Use SNew(T, ...) instead for consistent Slate-style syntax")]]
inline WidgetBuilder<T> Make(Args&&... args) {
    return WidgetBuilder<T>(std::make_shared<T>(std::forward<Args>(args)...));
}

// ============================================================================
// WidgetFactory - Pre-configured widget creation
// ============================================================================
// Wrapper to enable dot syntax chaining
template <typename T>
struct WidgetBuilder {
    std::shared_ptr<T> widget;

    WidgetBuilder(std::shared_ptr<T> w) : widget(w) {}

    // Implicit conversion
    operator std::shared_ptr<T>() const { return widget; }
    operator Ref<SWidget>() const { return widget; }

    // Access underlying widget members via ->
    T* operator->() const { return widget.get(); }

    // --- Common Fluent Properties ---
    // These forward calls to the underlying widget and return the Builder for chaining.
    // If the widget doesn't support the method, it will cause a compile error (SFINAE-like behavior).

    template<typename... Args>
    WidgetBuilder& padding(Args&&... args) {
        widget->padding(std::forward<Args>(args)...);
        return *this;
    }

    template<typename... Args>
    WidgetBuilder& color(Args&&... args) {
        widget->color(std::forward<Args>(args)...);
        return *this;
    }

    template<typename... Args>
    WidgetBuilder& width(Args&&... args) {
        widget->widthOverride(std::forward<Args>(args)...);
        return *this;
    }

    template<typename... Args>
    WidgetBuilder& height(Args&&... args) {
        widget->heightOverride(std::forward<Args>(args)...); 
        return *this;
    }
    
    // Fix for height argument usage
    template<typename Arg>
    WidgetBuilder& heightOverride(Arg&& arg) {
        widget->heightOverride(std::forward<Arg>(arg));
        return *this;
    }

    // Fluent Wrappers
    WidgetBuilder& slot(Ref<SWidget> child) {
        widget->addSlot(child);
        return *this;
    }
    
    // Support nested builder for slot
    template <typename U>
    WidgetBuilder& slot(const WidgetBuilder<U>& childBuilder) {
        widget->addSlot(childBuilder.widget);
        return *this;
    }

    // For Single Content Widgets (Border, Button, etc.)
    WidgetBuilder& content(Ref<SWidget> child) {
        widget->setContent(child);
        return *this;
    }
    
    template <typename U>
    WidgetBuilder& content(const WidgetBuilder<U>& childBuilder) {
        widget->setContent(childBuilder.widget);
        return *this;
    }
    
    // Style/Config forwarding (optional, can just use ->)
};

class WidgetFactory {
public:
    // Set default font for all text widgets
    WidgetFactory& setDefaultFont(std::shared_ptr<IFontRenderer> font) {
        m_defaultFont = std::move(font);
        return *this;
    }
    
    std::shared_ptr<IFontRenderer> getDefaultFont() const { return m_defaultFont; }
    
    // ========== Text Widgets ==========
    
    // ========== Text Widgets ==========
    
    [[deprecated("Use SNew(STextBlock).text(...)")]]
    WidgetBuilder<STextBlock> Text(const std::string& text) const {
        auto widget = CreateRef<STextBlock>();
        widget->text(text);
        if (m_defaultFont) widget->font(m_defaultFont);
        return WidgetBuilder<STextBlock>(widget);
    }
    
    WidgetBuilder<STextBlock> Text(const std::string& text, const glm::vec4& color) const {
        auto widget = CreateRef<STextBlock>();
        widget->text(text);
        if (m_defaultFont) widget->font(m_defaultFont);
        widget->color(color);
        return WidgetBuilder<STextBlock>(widget);
    }
    
    // Label (lightweight text display)
    // Label (lightweight text display)
    [[deprecated("Use SNew(SLabel).text(...)")]]
    WidgetBuilder<SLabel> Label(const std::string& text) const {
        auto widget = CreateRef<SLabel>();
        widget->text(text);
        if (m_defaultFont) widget->font(m_defaultFont);
        return WidgetBuilder<SLabel>(widget);
    }
    
    WidgetBuilder<SLabel> Label(const std::string& text, const glm::vec4& color) const {
        auto widget = CreateRef<SLabel>();
        widget->text(text);
        if (m_defaultFont) widget->font(m_defaultFont);
        widget->color(color);
        return WidgetBuilder<SLabel>(widget);
    }
    
    // ========== Button Widgets ==========
    
    // ========== Button Widgets ==========
    
    [[deprecated("Use SNew(SButton).content(SNew(SLabel).text(...)).onClicked(...)")]]
    WidgetBuilder<SButton> Button(const std::string& label, std::function<void()> onClick = nullptr) const {
        auto btn = CreateRef<SButton>();
        auto labelWidget = CreateRef<SLabel>(); // Create internally, don't use builder here to avoid recursion lookup 
        labelWidget->text(label);
        if (m_defaultFont) labelWidget->font(m_defaultFont);
        
        btn->setContent(labelWidget);
        if (onClick) btn->onClicked(std::move(onClick));
        return WidgetBuilder<SButton>(btn);
    }
    
    // ========== Input Widgets ==========
    
    // ========== Input Widgets ==========
    
    [[deprecated("Use SNew(SEditableText).placeholder(...)")]]
    WidgetBuilder<SEditableText> TextInput(const std::string& placeholder = "") const {
        auto input = CreateRef<SEditableText>();
        if (!placeholder.empty()) input->placeholder(placeholder);
        if (m_defaultFont) input->font(m_defaultFont);
        return WidgetBuilder<SEditableText>(input);
    }
    
    // ========== Layout Widgets ==========
    
    // ========== Layout Widgets ==========
    
    [[deprecated("Use SNew(SHorizontalBox).spacing(...)")]]
    WidgetBuilder<SHorizontalBox> Row(float spacing = 0.0f) const {
        auto box = CreateRef<SHorizontalBox>();
        if (spacing > 0) box->spacing(spacing);
        return WidgetBuilder<SHorizontalBox>(box);
    }
    
    [[deprecated("Use SNew(SVerticalBox).spacing(...)")]]
    WidgetBuilder<SVerticalBox> Column(float spacing = 0.0f) const {
        auto box = CreateRef<SVerticalBox>();
        if (spacing > 0) box->spacing(spacing);
        return WidgetBuilder<SVerticalBox>(box);
    }
    
    [[deprecated("Use SNew(SBox).width(...).height(...)")]]
    WidgetBuilder<SBox> Box(float width = 0, float height = 0) const {
        auto box = CreateRef<SBox>();
        if (width > 0) box->widthOverride(width);
        if (height > 0) box->heightOverride(height);
        return WidgetBuilder<SBox>(box);
    }
    
    WidgetBuilder<SBox> Spacer(float size) const {
        auto box = CreateRef<SBox>();
        box->widthOverride(size);
        box->heightOverride(size);
        return WidgetBuilder<SBox>(box);
    }
    
    WidgetBuilder<SBox> HorizontalSpacer(float width) const {
        auto box = CreateRef<SBox>();
        box->widthOverride(width);
        box->heightOverride(1);
        return WidgetBuilder<SBox>(box);
    }
    
    WidgetBuilder<SBox> VerticalSpacer(float height) const {
        auto box = CreateRef<SBox>();
        box->widthOverride(1);
        box->heightOverride(height);
        return WidgetBuilder<SBox>(box);
    }

private:
    std::shared_ptr<IFontRenderer> m_defaultFont = nullptr;
};

// ============================================================================
// Global Factory Singleton
// ============================================================================
inline WidgetFactory& UI() {
    static WidgetFactory instance;
    return instance;
}

} // namespace Engivix::UI






