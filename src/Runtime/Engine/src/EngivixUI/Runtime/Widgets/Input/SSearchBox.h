#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include <string>
#include <functional>

namespace Engivix::UI {

// SSearchBox - Search input with icon, clear button, and instant search
class SSearchBox : public SCompoundWidget {
public:
    using FOnTextChanged = std::function<void(const std::string&)>;
    using FOnSearch = std::function<void(const std::string&)>;
    
    SSearchBox() {
        m_inputBox = CreateRef<SEditableText>();
        m_clearButton = CreateRef<SButton>();
        m_iconSpacer = CreateRef<SSpacer>(); // Use Spacer
        
        m_style = Theme::searchBoxStyle();

        // Setup Input Box
        m_inputBox->placeholder("Search...");
        
        // Force zero padding on inner text widget to rely on container padding/alignment
        FEditableTextStyle inputStyle;
        inputStyle.Padding = FMargin(0.0f);
        // Ensure background is transparent so it doesn't overlap search box background
        inputStyle.Background.TintColor = {0,0,0,0};
        inputStyle.BorderWidth = 0.0f;
        inputStyle.TextBrush = m_style.Text;
        inputStyle.PlaceholderBrush = FBrush::Color(m_style.PlaceholderColor);
        m_inputBox->style(inputStyle);
        
        m_inputBox->onTextChanged([this](const std::string& text) {
            updateClearButtonVisibility();
            if (m_onTextChanged) m_onTextChanged(text);
        });
        m_inputBox->onTextCommitted([this](const std::string& text) {
            if (m_onSearch) m_onSearch(text);
        });
        
        // Hook into focus events for styling
        // Note: SEditableText doesn't expose onFocus callbacks directly via public API setter that accepts multiple,
        // but we can wrap it if needed. However, SEditableText::m_onFocusGained isn't a public callback member.
        // Instead, we can poll isFocused() in onPaint or just check m_inputBox->isFocused().
        
        // Setup Clear Button
        // Simple "X" button style (we'll override generic button style or use a custom paint)
        m_clearButton->onClicked([this]() {
            clear();
        });
        m_clearButton->content(CreateRef<SBox>()); // Placeholder content
        // We'll custom paint the X in the button or use text

        constructLayout();
        updateClearButtonVisibility();
    }
    
    SSearchBox& placeholder(const std::string& p) {
        m_inputBox->placeholder(p);
        return *this;
    }
    
    SSearchBox& searchText(const std::string& t) {
        m_inputBox->text(t);
        updateClearButtonVisibility();
        return *this;
    }
    SSearchBox& text(const std::string& t) { return searchText(t); }
    SSearchBox& value(const std::string& t) { return searchText(t); }
    
    SSearchBox& onTextChanged(FOnTextChanged callback) {
        m_onTextChanged = callback;
        return *this;
    }
    SSearchBox& onChanged(FOnTextChanged callback) { return onTextChanged(callback); }
    
    SSearchBox& onSearch(FOnSearch callback) {
        m_onSearch = callback;
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SSearchBox& style(const FSearchBoxStyle& s) {
        m_style = s;
        if (m_inputBox) {
            FEditableTextStyle inputStyle = m_inputBox->getStyle();
            inputStyle.TextBrush = m_style.Text;
            inputStyle.PlaceholderBrush = FBrush::Color(m_style.PlaceholderColor);
            m_inputBox->style(inputStyle);
        }
        // Update spacer width based on new style
        // Icon is drawn at Padding.Left, size IconSize
        float iconSpace = m_style.Padding.Left + m_style.IconSize + m_style.Gap;
        m_iconSpacer->width(iconSpace);

        // Apply padding to content box (Right only)
        // Left is handled by spacer to accommodate icon
        if (m_contentBox) {
            m_contentBox->padding(FMargin(0, 0, m_style.Padding.Right, 0));
            // Ensure proper UE5 height
            m_contentBox->minHeight(26.0f); 
            m_contentBox->heightOverride(26.0f);
        }

        invalidateLayout();
        return *this;
    }

    SSearchBox& font(std::shared_ptr<IFontRenderer> fr) {
        m_inputBox->font(std::move(fr));
        return *this;
    }

    const std::string& getText() const { return m_inputBox->getText(); }
    
    void clear() {
        m_inputBox->text("");
        updateClearButtonVisibility();
        if (m_onTextChanged) m_onTextChanged("");
    }
    
    void selectAll() {
        if (m_inputBox) m_inputBox->selectAll();
    }
    
    // Forward focus to input box
    virtual bool isFocusable() const override { return true; }
    virtual bool isTextInputWidget() const override { return true; }
    
    virtual void onFocusGained() override {
        if (m_inputBox) m_inputBox->onFocusGained();
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            // Forward focus to the input box
            if (m_inputBox) {
                m_inputBox->onFocusGained();
            }
            return FReply::Handled().setFocus();
        }
        return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
    }
    
    // Forward keyboard input to input box
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        if (m_inputBox) return m_inputBox->onKeyDown(myGeometry, keyEvent);
        return FReply::Unhandled();
    }
    
    virtual FReply onCharInput(const Geometry& myGeometry, const FCharEvent& charEvent) override {
        if (m_inputBox) return m_inputBox->onCharInput(myGeometry, charEvent);
        return FReply::Unhandled();
    }
    
    // Override hit testing to prioritize children (like Clear button), then self
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        // 1. Check children first (Button, InputBox)
        auto childHit = SCompoundWidget::hitTestChildren(point);
        if (childHit) {
            return childHit;
        }

        // 2. If no child was hit, but we are inside the box bounds, return self
        // This ensures clicking the "background" or icon area focuses the box
        if (containsPoint(point)) {
            return AsShared();
        }
        return nullptr;
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        return { 120.0f, 26.0f };
    }

    // --- Layout ---
    
    void constructLayout() {
        m_contentBox = CreateRef<SBox>();
        m_contentBox->minHeight(26.0f);
        m_contentBox->heightOverride(26.0f);
        m_contentBox->padding(FMargin(0, 0, m_style.Padding.Right, 0));
        auto row = CreateRef<SHorizontalBox>();
        row->spacing(0.0f); // Spacing handled by spacer
        
        // spacer for icon
        // Icon is drawn in onPaint, we just reserve space
        float iconSpace = m_style.Padding.Left + m_style.IconSize + m_style.Gap;
        m_iconSpacer->width(iconSpace > 0.0f ? iconSpace : 26.0f); 
        *row << SHorizontalBox::Slot().autoWidth().vFill()[m_iconSpacer];
        
        // Input
        *row << SHorizontalBox::Slot().fill(1.0f).vCenter()[m_inputBox];
        
        // Clear Button
        *row << SHorizontalBox::Slot().autoWidth().vCenter()[m_clearButton];
        
        m_contentBox->setContent(row);
        setContent(m_contentBox);
    }

    virtual void onPaint(const PaintContext& context) const override {
        const FSearchBoxStyle& s = m_style;
        bool isFocused = m_inputBox->isFocused() || m_clearButton->isFocused(); // Container is focused if children are
        
        float x = m_AllottedGeometry.absolutePosition().x;
        float y = m_AllottedGeometry.absolutePosition().y;
        float w = m_AllottedGeometry.size().x;
        float h = m_AllottedGeometry.size().y;
        
        // Background
        glm::vec4 rect = {x, y, w, h};
        glm::vec4 bgColor = isFocused ? s.BackgroundFocused.TintColor : s.Background.TintColor; // Using FBrush.TintColor
        if (s.Background.Type != EBrushType::Color && !isFocused) bgColor = {0,0,0,0}; // Handle non-color brushes later
        if (s.BackgroundFocused.Type != EBrushType::Color && isFocused) bgColor = {0,0,0,0}; 
        
        context.renderer.drawRoundedRect(rect, bgColor, s.Corners.getRadius());
        
        // Border
        glm::vec4 borderColor = isFocused ? s.BorderFocused.TintColor : s.Border.TintColor;
        context.renderer.drawRoundedRectOutline(rect, borderColor, s.Corners.getRadius(), s.BorderWidth);
        
        // Draw Icon in the spacer area
        // We draw it relative to left edge + padding
        const float iconSize = s.IconSize;
        float iconX = x + s.Padding.Left; 
        
        // Exact vertical centering
        float iconY = y + (h - iconSize) / 2.0f;
        
        glm::vec4 iconCircle = {iconX, iconY, iconSize, iconSize};
        context.renderer.drawRoundedRectOutline(iconCircle, s.Icon.TintColor, iconSize / 2.0f, 1.3f);
        
        // Handle - Draw as a rotated rectangle for professional look
        float handleThickness = 1.15f; // Even sharper
        float handleLength = iconSize * 0.4f;
        
        // Position handle at approximately 4:30 on the circle
        glm::vec2 handleCenter = {
            iconX + iconSize - 1.2f + handleLength * 0.35f, 
            iconY + iconSize - 1.2f + handleLength * 0.35f
        };
        context.renderer.drawRotatedRect(handleCenter, {handleLength, handleThickness}, 45.0f, s.Icon.TintColor);
        
        // Paint children with elevated layer for text and clear button
        if (context.elementList) {
            context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
        }

        SCompoundWidget::onPaint(context);

        if (context.elementList) {
            context.elementList->PopLayer();
        }
    }

private:
    void updateClearButtonVisibility() {
        bool show = !m_inputBox->getText().empty();
        m_clearButton->setVisibility(show ? EVisibility::Visible : EVisibility::Collapsed);
    }

    Ref<SBox> m_contentBox; // Container for padding
    Ref<SEditableText> m_inputBox;
    Ref<SButton> m_clearButton;
    Ref<SSpacer> m_iconSpacer;
    
    FSearchBoxStyle m_style;
    FOnTextChanged m_onTextChanged;
    FOnSearch m_onSearch;
    
    // Access m_fontRenderer via m_inputBox
};

} // namespace Engivix::UI






