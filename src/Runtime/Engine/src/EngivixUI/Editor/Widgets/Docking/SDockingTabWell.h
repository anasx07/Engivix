#pragma once

#include "Engivix/Core.h"

#include "Engivix/Core/Ref.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "SDockTab.h"
#include "DockingStyle.h"
#include <vector>
#include <memory>
#include <functional>
#include <string>

namespace Engivix::UI {

    class SDockNode;
    class SHorizontalBox;
    class SScrollBox;
    class SButton;

    /**
     * @brief Unreal Engine 5 Slate SDockingTabWell equivalent.
     * Manages a horizontal strip of SDockTabs, smooth scrolling, tab reordering,
     * visual drag-and-drop insertion marker, middle-click closing, tab overflow menu,
     * and right-click context menus (Close, Close Others, Close to Right, Undock/Float).
     */
    class ENG_UI_EDITOR_API SDockingTabWell : public SCompoundWidget {
    public:
        using FOnTabCallback = std::function<void(Ref<SDockTab>)>;
        using FOnTabReorderCallback = std::function<void(Ref<SDockTab>, int newIndex)>;
        using FOnTearOffCallback = std::function<void(Ref<SDockTab>)>;

        SDockingTabWell();
        virtual ~SDockingTabWell() = default;

        void construct();

        // Node association
        void setDockNode(SDockNode* node) { m_dockNode = node; }
        SDockNode* getDockNode() const { return m_dockNode; }

        // Tab Management
        void addTab(Ref<SDockTab> tab, bool setActive = false);
        void removeTab(Ref<SDockTab> tab);
        void clearTabs();
        void setActiveTab(Ref<SDockTab> tab);
        Ref<SDockTab> getActiveTab() const { return m_activeTab; }
        const std::vector<Ref<SDockTab>>& getTabs() const { return m_tabs; }
        bool hasTabs() const { return !m_tabs.empty(); }
        int getTabIndex(Ref<SDockTab> tab) const;
        void moveTab(Ref<SDockTab> tab, int newIndex);

        // Styling
        void setTabHeight(float height) { m_tabHeight = height; invalidateLayout(); }
        float getTabHeight() const { return m_tabHeight; }
        void setDockStyle(const FDockStyle& style) { m_style = style; invalidateLayout(); }
        const FDockStyle& getDockStyle() const { return m_style; }

        // Scrolling & navigation
        void scrollToTab(Ref<SDockTab> tab);
        void scrollToActiveTab();

        // Drag & Drop
        virtual bool canAcceptDrop(const FDragDropEvent& event) const override;
        virtual void onDragEnter(const FDragDropEvent& event) override;
        virtual void onDragOver(const FDragDropEvent& event) override;
        virtual void onDragLeave() override;
        virtual bool onDrop(const FDragDropEvent& event) override;

        int determineDropTabIndex(const glm::vec2& mousePos) const;

        // Custom painting: Visual tab insertion marker caret / line
        virtual void onPaint(const PaintContext& context) const override;

        // Context Menu & Tab actions
        void openTabContextMenu(Ref<SDockTab> tab, const glm::vec2& screenPos);
        void openOverflowMenu();

        // Callbacks
        void onTabActivated(FOnTabCallback cb) { m_onTabActivated = cb; }
        void onTabClosed(FOnTabCallback cb) { m_onTabClosed = cb; }
        void onTabMoved(FOnTabReorderCallback cb) { m_onTabMoved = cb; }
        void onTearOff(FOnTearOffCallback cb) { m_onTearOff = cb; }

        // Tab Commands
        void closeTab(Ref<SDockTab> tab);
        void closeAllTabs();
        void closeOtherTabs(Ref<SDockTab> keepTab);
        void closeTabsToTheRight(Ref<SDockTab> pivotTab);
        void tearOffTab(Ref<SDockTab> tab);

    private:
        void rebuildTabs();
        void updateOverflowButtonVisibility();

        SDockNode* m_dockNode = nullptr;
        std::vector<Ref<SDockTab>> m_tabs;
        Ref<SDockTab> m_activeTab;

        Ref<SHorizontalBox> m_tabStrip;
        Ref<SScrollBox> m_scrollBox;
        Ref<SButton> m_overflowButton;

        float m_tabHeight = 32.0f;
        FDockStyle m_style;

        // Drag & Drop Indicator State
        bool m_isDragOver = false;
        int m_dropInsertIndex = -1;
        float m_dropMarkerX = 0.0f;

        // Callbacks
        FOnTabCallback m_onTabActivated;
        FOnTabCallback m_onTabClosed;
        FOnTabReorderCallback m_onTabMoved;
        FOnTearOffCallback m_onTearOff;
    };

} // namespace Engivix::UI
