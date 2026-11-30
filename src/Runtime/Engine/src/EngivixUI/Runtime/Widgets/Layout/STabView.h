#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/LayoutStyles.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include <functional>

namespace Engivix::UI {

// ============================================================================
// FTabItem - Data for a single tab (label, icon, content)
// ============================================================================
struct FTabItem {
    std::string label;
    std::string icon;   // Feather icon name (optional, empty = no icon)
    Ref<SWidget> content;
};

// ============================================================================
// STabView - UE5-Style Tabbed Container Widget
// ============================================================================
// Unified tab widget used by all editor panels. Provides:
// - Accent underline on active tab (UE5 signature)
// - Icon + label tabs with active/inactive text colors
// - Dark tab bar background with separator line
// - Content area that swaps on tab click
// - Fully styleable via FTabViewStyle
// ============================================================================
class STabView : public SCompoundWidget {
public:
    using FOnTabChanged = std::function<void(int oldIndex, int newIndex)>;

    STabView() {}

    // --- Tab Management ---
    STabView& addTab(const std::string& label, Ref<SWidget> content) {
        m_tabs.push_back({label, "", content});
        if (m_activeTab < 0) m_activeTab = 0;
        rebuild();
        return *this;
    }

    STabView& addTab(const std::string& label, const std::string& icon, Ref<SWidget> content) {
        m_tabs.push_back({label, icon, content});
        if (m_activeTab < 0) m_activeTab = 0;
        rebuild();
        return *this;
    }

    STabView& removeTab(int index) {
        if (index >= 0 && index < (int)m_tabs.size()) {
            int old = m_activeTab;
            bool wasActive = (index == old);
            m_tabs.erase(m_tabs.begin() + index);
            if (m_tabs.empty()) {
                m_activeTab = -1;
            } else if (index < old) {
                m_activeTab--;
            } else if (m_activeTab >= (int)m_tabs.size()) {
                m_activeTab = (int)m_tabs.size() - 1;
            }
            rebuild();
            if (m_onTabChanged && (wasActive || m_activeTab != old)) {
                m_onTabChanged(old, m_activeTab);
            }
        }
        return *this;
    }

    STabView& setTabLabel(int index, const std::string& label) {
        if (index >= 0 && index < (int)m_tabs.size()) {
            m_tabs[index].label = label;
            rebuild();
        }
        return *this;
    }

    STabView& activeTab(int index, bool force = false) {
        if (index >= 0 && index < (int)m_tabs.size() && (force || index != m_activeTab)) {
            int old = m_activeTab;
            m_activeTab = index;
            updateTabVisuals();
            updateContent();
            if (m_onTabChanged) m_onTabChanged(old, index);
        }
        return *this;
    }

    const std::vector<FTabItem>& getTabs() const { return m_tabs; }

    // --- Configuration ---
    STabView& style(const FTabViewStyle& s) {
        m_style = s;
        rebuild();
        return *this;
    }

    STabView& onTabChanged(FOnTabChanged cb) {
        m_onTabChanged = std::move(cb);
        return *this;
    }

    STabView& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        rebuild();
        return *this;
    }

    // --- State Query ---
    int getActiveTab() const { return m_activeTab; }
    int getTabCount() const { return (int)m_tabs.size(); }

    // --- Lifecycle ---
    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_constructed) {
            const_cast<STabView*>(this)->m_constructed = true;
            const_cast<STabView*>(this)->rebuild();
        }
        return SCompoundWidget::computeDesiredSize();
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        if (!m_constructed) {
            const_cast<STabView*>(this)->m_constructed = true;
            const_cast<STabView*>(this)->rebuild();
        }
        SCompoundWidget::onArrangeChildren(allottedGeometry);
    }

private:
    // =========================================================================
    // Full rebuild of tab bar + content area
    // =========================================================================
    void rebuild() {
        if (!m_constructed) return;
        const FTabViewStyle& s = m_style;

        // Clear cached refs
        m_tabButtons.clear();
        m_tabAccents.clear();
        m_tabLabels.clear();
        m_tabIcons.clear();

        // --- Tab bar row ---
        auto tabBarRow = SNew(SHorizontalBox).spacing(s.TabSpacing);

        for (int i = 0; i < (int)m_tabs.size(); ++i) {
            const auto& tab = m_tabs[i];
            bool isActive = (i == m_activeTab);

            // Label
            auto label = SNew(STextBlock)
                .text(tab.label)
                .fontSize(s.FontSize)
                .color(isActive ? s.TextActive : s.TextInactive);
            m_tabLabels.push_back(label.widget);

            // Icon + Label row
            auto tabContent = SNew(SHorizontalBox).spacing(s.IconLabelSpacing);

            if (!tab.icon.empty()) {
                auto icon = SNew(SIcon).iconName(tab.icon).size(s.IconSize)
                    .color(isActive ? s.TextActive : s.TextInactive);
                m_tabIcons.push_back(icon.widget);
                *tabContent << hSlot().autoWidth().vCenter().content(icon);
            } else {
                m_tabIcons.push_back(nullptr);
            }
            *tabContent << hSlot().autoWidth().vCenter().content(label);

            // Accent underline — uses SBox for proper Yoga height support
            auto accent = SNew(SBox).heightOverride(s.AccentHeight);
            accent->hFill();
            accent->backgroundColor(isActive ? s.AccentColor : glm::vec4(0, 0, 0, 0));
            m_tabAccents.push_back(accent.widget);

            // Tab button
            auto btn = SNew(SButton)
                .content(tabContent)
                .color(isActive ? s.TabActive : s.TabNormal)
                .hovered(Set::Color(isActive ? s.TabActive : s.TabHovered))
                .clicked(Set::Color(s.TabPressed))
                .cornerRadius(s.CornerRadius)
                .padding(s.TabPadding);
            m_tabButtons.push_back(btn.widget);

            // Column: button + accent
            auto tabColumn = SNew(SVerticalBox);
            tabColumn->heightOverride(s.TabHeight);
            *tabColumn << vSlot().fill().content(btn);
            *tabColumn << vSlot().autoHeight().hFill().content(accent);

            // Click handler
            auto self = weak_from_this().lock();
            if (self) {
                WeakRef<STabView> weakSelf = static_pointer_cast<STabView>(self);
                btn->onClicked([weakSelf, i]() {
                    if (auto strong = weakSelf.lock()) {
                        strong->activeTab(i);
                    }
                });
            }

            *tabBarRow << hSlot().autoWidth().content(tabColumn);
        }

        // Tab bar container — SBorder with dark bg
        auto tabBar = SNew(SBorder)
            .backgroundColor(s.BarBg)
            .padding(2, 0, 2, 0);
        tabBar->setContent(tabBarRow);

        // Separator line — SBox for Yoga height
        auto separator = SNew(SBox).heightOverride(s.SeparatorHeight);
        separator->hFill();
        separator->backgroundColor(s.SeparatorColor);

        // Content area — SBox with fill alignment for proper layout
        m_contentBox = SNew(SBox);
        m_contentBox->hAlign(HAlign::Fill);
        m_contentBox->vAlign(VAlign::Fill);
        updateContent();

        // Main layout
        auto mainCol = SNew(SVerticalBox);
        *mainCol << vSlot().autoHeight().hFill().content(tabBar);
        *mainCol << vSlot().autoHeight().hFill().content(separator);
        *mainCol << vSlot().fill().hFill().content(m_contentBox);

        setContent(mainCol);
    }

    // =========================================================================
    // Update tab visual states without full rebuild
    // =========================================================================
    void updateTabVisuals() {
        const FTabViewStyle& s = m_style;
        for (int i = 0; i < (int)m_tabButtons.size(); ++i) {
            bool isActive = (i == m_activeTab);
            m_tabButtons[i]->color(isActive ? s.TabActive : s.TabNormal);
            m_tabButtons[i]->hovered(Set::Color(isActive ? s.TabActive : s.TabHovered));
            m_tabAccents[i]->backgroundColor(isActive ? s.AccentColor : glm::vec4(0, 0, 0, 0));
            m_tabLabels[i]->color(isActive ? s.TextActive : s.TextInactive);
            if (m_tabIcons[i]) {
                m_tabIcons[i]->color(isActive ? s.TextActive : s.TextInactive);
            }
        }
    }

    // =========================================================================
    // Swap content area to active tab's widget
    // =========================================================================
    void updateContent() {
        if (!m_contentBox) return;
        if (m_activeTab >= 0 && m_activeTab < (int)m_tabs.size() && m_tabs[m_activeTab].content) {
            m_contentBox->setContent(m_tabs[m_activeTab].content);
        } else {
            m_contentBox->setContent(nullptr);
        }
    }

    // --- Data ---
    std::vector<FTabItem> m_tabs;
    int m_activeTab = -1;
    FTabViewStyle m_style;
    FOnTabChanged m_onTabChanged;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    bool m_constructed = false;

    // --- Cached widget refs for reactive updates ---
    std::vector<Ref<SButton>> m_tabButtons;
    std::vector<Ref<SBox>> m_tabAccents;
    std::vector<Ref<STextBlock>> m_tabLabels;
    std::vector<Ref<SIcon>> m_tabIcons;
    Ref<SBox> m_contentBox;
};

} // namespace Engivix::UI
