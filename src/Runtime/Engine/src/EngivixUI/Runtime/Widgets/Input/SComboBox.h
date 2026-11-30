#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
// #include "Renderer/VulkanUIRenderer.h" // Removed legacy Vulkan dependency
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/EventBus.h"
#include "Engivix/Events.h"

#include "../Menu/SMenu.h"
#include "Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"

namespace Engivix::UI {

// Forward declarations
class SComboBox;

struct FComboBoxItem {
    std::string label;
    bool enabled = true;
    void* userData = nullptr;
    
    FComboBoxItem() = default;
    FComboBoxItem(const std::string& l) : label(l) {}
};

class SComboBox : public SCompoundWidget {
private:
    // Private member variables (must be declared before public methods that use them)
    // --- Dependencies ---
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    Ref<SMenu> m_dropdownMenu;
    std::function<void(int, const FComboBoxItem&)> m_onSelectionChanged;

    // --- State ---
    bool m_isHovered = false;
    glm::vec2 m_lastMousePos{0, 0};
    int m_selectedIndex = -1;

    // --- Data ---
    std::vector<FComboBoxItem> m_items;
    std::string m_placeholder = "Select...";
    std::string m_customText;
    bool m_useCustomText = false;
    FComboBoxStyle m_style;
    float m_width = 200.0f;
    float m_height = 32.0f;
    
    static inline FComboBoxStyle s_defaultStyle;

public:
    SComboBox& addItem(const std::string& label) {
        m_items.emplace_back(label);
        return *this;
    }
    
    SComboBox& setItems(const std::vector<FComboBoxItem>& items) {
        m_items = items;
        return *this;
    }
    
    SComboBox& setCustomText(const std::string& text) {
        m_customText = text;
        m_useCustomText = true;
        invalidate(EInvalidateReason::Paint, false);
        return *this;
    }

    SComboBox& clearCustomText() {
        m_useCustomText = false;
        invalidate(EInvalidateReason::Paint, false);
        return *this;
    }

    SComboBox& selectIndex(int index) {
        m_selectedIndex = index;
        m_useCustomText = false;
        invalidate(EInvalidateReason::Paint, false);
        return *this;
    }
    
    SComboBox& font(std::shared_ptr<IFontRenderer> font) {
        m_fontRenderer = std::move(font);
        return *this;
    }

    SComboBox& onSelectionChanged(std::function<void(int, const FComboBoxItem&)> handler) {
        m_onSelectionChanged = handler;
        return *this;
    }
    SComboBox& onChanged(std::function<void(int, const FComboBoxItem&)> handler) { return onSelectionChanged(handler); }
    SComboBox& onChanged(std::function<void(int)> handler) {
        m_onSelectionChanged = [handler](int idx, const FComboBoxItem&) { handler(idx); };
        return *this;
    }

    SComboBox& items(const std::vector<std::string>& labels) {
        m_items.clear();
        for (const auto& l : labels) m_items.emplace_back(l);
        return *this;
    }
    SComboBox& items(const std::vector<FComboBoxItem>& items) {
        m_items = items;
        return *this;
    }
    
    SComboBox& placeholder(const std::string& p) {
        m_placeholder = p;
        return *this;
    }

    FComboBoxItem getSelectedItem() const {
        if (m_selectedIndex >= 0 && m_selectedIndex < (int)m_items.size()) {
            return m_items[m_selectedIndex];
        }
        return FComboBoxItem("");
    }

    int getSelectedIndex() const { return m_selectedIndex; }

    // --- Sizing ---
    SComboBox& width(float w) { m_width = w; widthOverride(w); invalidate(EInvalidateReason::Layout); return *this; }
    SComboBox& height(float h) { m_height = h; heightOverride(h); invalidate(EInvalidateReason::Layout); return *this; }
    
    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override {
        return {m_width, m_height};
    }
    
    // --- Mouse Input ---
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { m_isHovered = true; }
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { m_isHovered = false; }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && isEnabled()) {
            if (isOpen()) {
                closeDropdown();
            } else {
                ENG_CORE_INFO("SComboBox: Opening dropdown");
                openDropdown();
            }
            return FReply::Handled().setFocus();
        }
        return FReply::Unhandled();
    }
    
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        m_lastMousePos = mouseEvent.position;
    }
    
    // --- Keyboard ---
    virtual bool isFocusable() const override { return true; }
    
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override {
        EKeys key = keyEvent.key;
        if (!isOpen() && isEnabled()) {
             if (key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) {
                 openDropdown();
                 return FReply::Handled();
             }
        }
        return FReply::Unhandled();
    }
    
    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override {
        // [FIX] Don't close if focus moved to the menu itself or its children
        if (m_dropdownMenu && newFocus) {
             if (newFocus == m_dropdownMenu || newFocus->hasAncestor(m_dropdownMenu.get())) {
                return; // SAFE
             }
        }
        closeDropdown(); // Assuming hideDropdown was a typo and should be closeDropdown
        setFocused(false);
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_AllottedGeometry;
        
        // Main button background
        glm::vec4 rect = {
            geo.absolutePosition().x,
            geo.absolutePosition().y,
            geo.size().x,
            geo.size().y
        };
        
        bool enabled = isEnabled();
        glm::vec4 bgColor = (enabled && m_isHovered) ? m_style.BackgroundHovered.TintColor : m_style.Background.TintColor;
        
        // Border
        glm::vec4 borderColor = m_style.Border.TintColor;
        
        // Text
        std::string displayText = m_useCustomText ? m_customText : (m_selectedIndex >= 0 ? m_items[m_selectedIndex].label : m_placeholder);
        glm::vec4 textColor = (m_useCustomText || m_selectedIndex >= 0) ? m_style.Text.TintColor : m_style.Placeholder.TintColor;
        
        // Arrow
        glm::vec4 arrowColor = m_style.Arrow.TintColor;
        
        if (!enabled) {
            bgColor.a *= 0.5f;
            borderColor.a *= 0.5f;
            textColor.a *= 0.5f;
            arrowColor.a *= 0.5f;
        }

        context.renderer.drawRoundedRect(rect, bgColor, m_style.Corners.getRadius());
        context.renderer.drawRoundedRectOutline(rect, borderColor, m_style.Corners.getRadius(), 1.0f);
        
        std::shared_ptr<IFontRenderer> activeFont = TextUtils::getActiveFont(m_fontRenderer);
        float ascent = TextUtils::getAscent(activeFont);
        float x = geo.absolutePosition().x + m_style.Padding.Left;
        float y = geo.absolutePosition().y + (geo.size().y + ascent) / 2.0f - 2;
        
        // Text rendered below after arrow calculation
        
        float arrowSize = 12.0f; // Larger for icon
        float arrowX = geo.absolutePosition().x + geo.size().x - m_style.Padding.Right - arrowSize;
        float arrowY = geo.absolutePosition().y + (geo.size().y - arrowSize) / 2.0f;
        context.renderer.drawIcon({arrowX, arrowY, arrowSize, arrowSize}, "chevron-down", arrowColor);

        // Safe clipped text rendering with ellipsis truncation
        float maxTextX = arrowX - 6.0f;
        float availableWidth = maxTextX - x;
        if (availableWidth > 8.0f && !displayText.empty()) {
            std::string renderText = displayText;
            if (TextUtils::measureTextWidth(activeFont, renderText) > availableWidth) {
                float ellipsisWidth = TextUtils::measureTextWidth(activeFont, "...");
                float targetWidth = availableWidth - ellipsisWidth;
                if (targetWidth > 0.0f) {
                    while (!renderText.empty() && TextUtils::measureTextWidth(activeFont, renderText) > targetWidth) {
                        while (!renderText.empty() && ((static_cast<unsigned char>(renderText.back()) & 0xC0) == 0x80)) {
                            renderText.pop_back();
                        }
                        if (!renderText.empty()) {
                            renderText.pop_back();
                        }
                    }
                    renderText += "...";
                } else {
                    renderText = "...";
                }
                const_cast<SComboBox*>(this)->setTooltip(displayText);
            }
            TextUtils::drawTextClipped(context.renderer, activeFont, renderText, x, y, textColor, maxTextX);
        }

        // Focus Ring
        if (isFocused()) {
            context.drawFocusRingDefault(rect, m_style.Corners.getRadius());
        }
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (m_AllottedGeometry.contains(point)) {
            return AsShared();
        }
        return nullptr;
    }
    
    virtual void onPopupDismissed() override {
        closeDropdown();
    }

private:
    // Private method definitions
    bool isOpen() const { return m_dropdownMenu && m_dropdownMenu->isOpen(); }

    void openDropdown() {
        if (m_items.empty()) return;
        
        m_dropdownMenu = SNew(SMenu);
        m_dropdownMenu->matchAnchorWidth(true);
        float maxH = (m_style.DropdownMaxHeight > 0.0f) ? m_style.DropdownMaxHeight : 220.0f;
        m_dropdownMenu->maxHeight(maxH);

        FMenuStyle menuStyle;
        menuStyle.Background = m_style.DropdownBackground;
        menuStyle.BorderColor = m_style.DropdownBorder;
        menuStyle.BorderWidth = 1.0f;
        menuStyle.CornerRadius = m_style.Corners.getRadius();
        m_dropdownMenu->style(menuStyle);

        m_dropdownMenu->onDismissed([this]() {
            m_dropdownMenu = nullptr;
        });
        
        for (size_t i = 0; i < m_items.size(); ++i) {
            auto& item = m_items[i];
            auto menuItem = SNew(SMenuItem)
                .label(item.label)
                .enabled(item.enabled);

            if ((int)i == m_selectedIndex) {
                FMenuItemStyle itemStyle;
                itemStyle.Background = m_style.ItemSelected;
                menuItem->style(itemStyle);
            }
            
            int index = static_cast<int>(i);
            menuItem->onClicked([this, index]() {
                selectItem(index);
                closeDropdown();
            });
            
            m_dropdownMenu->addItem(menuItem);
        }
        
        // Show as a dropdown anchored to this combobox
        if (auto self = AsShared()) {
            m_dropdownMenu->show(self);
        }
    }
    
    void closeDropdown() {
        if (m_dropdownMenu) {
            // UILogger::info("SComboBox::closeDropdown");
            m_dropdownMenu->hide();
            m_dropdownMenu = nullptr;
        }
    }
    
    void selectItem(int index) {
        if (index >= 0 && index < static_cast<int>(m_items.size()) && m_items[index].enabled) {
            ENG_CORE_INFO("SComboBox: Selecting item {} ({})", index, m_items[index].label);
            m_selectedIndex = index;
        m_useCustomText = false;
        invalidate(EInvalidateReason::Paint, false);
            if (m_onSelectionChanged) {
                m_onSelectionChanged(index, m_items[index]);
            }
            invalidate(EInvalidateReason::Paint, false);
            
            if (Service<EventBus>::IsRegistered()) {
                Service<EventBus>::Get().Publish(Engivix::UISelectionChangedEvent{
                    "SComboBox", 
                    m_items[index].label
                });
            }
        }
    }


};

} // namespace Engivix::UI






