#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "SDockTab.h"
#include "SDockingTabWell.h"
#include "DockingStyle.h"
#include "EngivixUI/Runtime/Core/Interfaces/IDockSystemHost.h"
#include <vector>
#include <memory>
#include <string>
#include <nlohmann/json.hpp>
#include <functional>

namespace Engivix::UI {

    class SHorizontalBox;
    class SVerticalBox;
    class SBox;
    class SBorder;
    class SScrollBox;
    class SFloatingDockPanel;

    enum class EDockSplit {
        None,
        Left,
        Right,
        Top,
        Bottom
    };

    /**
     * @brief A recursive node in the docking tree.
     * Can be a LEAF (holds tabs) or a SPLIT (holds 2 child nodes).
     */
    class ENG_UI_EDITOR_API SDockNode : public SCompoundWidget {
    public:
        SDockNode();

        // --- Configuration ---
        void construct();
        
        // Add a tab to this node (converts to Leaf if needed)
        void addTab(Ref<SDockTab> tab, bool setActive = true);
        
        // Remove a tab
        void removeTab(Ref<SDockTab> tab);
        
        // Clear all tabs
        void clearTabs();

        // Split this node
        // @param direction: Split direction
        // @param ratio: 0.0-1.0 (default 0.5)
        // @param newContent: Optional tab to put in the new split
        void split(EDockSplit direction, float ratio, Ref<SDockTab> newContent = nullptr);
        void setupSplit(EDockSplit direction, float ratio, Ref<SDockNode> childA, Ref<SDockNode> childB);

        // --- State Query ---
        bool isLeaf() const { return m_splitType == EDockSplit::None; }
        bool hasTabs() const { return !m_tabs.empty(); }
        
        Ref<SDockNode> getChildA() const { return m_childA; }
        Ref<SDockTab> getActiveTab() const { return m_activeTab; }
        void setActiveTab(Ref<SDockTab> tab);
        Ref<SDockTab> findTabById(const std::string& id) const;
        Ref<SDockNode> getChildB() const { return m_childB; }
        Ref<SDockingTabWell> getTabWell() const { return m_tabWell; }
        
        // --- Layout ---
        // Refresh the internal widget structure based on state
        void updateLayout();

        // --- Locking ---
        void setLocked(bool locked);
        bool isLocked() const { return m_isLocked; }

        // --- Input ---
        virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;

        // --- Painting ---
        virtual void onPaint(const PaintContext& context) const override;

        // --- Persistence ---
        nlohmann::json saveState() const;
        void loadState(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& tabSpawner);

    public:
        // --- Drag and Drop ---
        virtual bool canAcceptDrop(const FDragDropEvent& event) const override;
        virtual void onDragEnter(const FDragDropEvent& event) override;
        virtual void onDragOver(const FDragDropEvent& event) override;
        virtual void onDragLeave() override;
        virtual bool onDrop(const FDragDropEvent& event) override;

        // --- Tab Reordering ---
        void moveTab(Ref<SDockTab> tab, int newIndex);
        int getTabIndex(Ref<SDockTab> tab) const;

        // --- Split Node Management ---
        bool isSplitNode() const { return m_splitType != EDockSplit::None; }
        void collapseSplit(); // Convert split node back to leaf node with all tabs
        void checkAndCollapse(Ref<SDockNode> emptyChild); // Check if a child is empty and collapse if possible
        void adoptChild(Ref<SDockNode> survivor); // Adopt another node's content into this one
        std::vector<Ref<SDockTab>> getAllTabs() const; // Get all tabs in this node and children

        // --- Tab Access ---
        const std::vector<Ref<SDockTab>>& getTabs() const { return m_tabs; }

        // --- Floating Panel Management ---
        Ref<SFloatingDockPanel> tearOffTab(Ref<SDockTab> tab); // Create a floating panel with the tab
        Ref<SFloatingDockPanel> tearOffTabs(const std::vector<Ref<SDockTab>>& tabs); // Create a floating panel with multiple tabs

        bool isPointOverTabBar(const glm::vec2& mousePos) const;
        EDockSplit getSplitDirection(const glm::vec2& mousePos) const;

        void setHoveredForDocking(bool hovered, EDockSplit splitDir = EDockSplit::None) { 
            m_hoveredForDocking = hovered; 
            m_hoveredSplitDirection = splitDir;
            invalidateLayout(); 
        }
        bool isHoveredForDocking() const { return m_hoveredForDocking; }

        void scrollToActiveTab();

        // --- Host and Style ---
        void setDockHost(IDockSystemHost* host);
        void setDockStyle(const FDockStyle& style);
        IDockSystemHost* getDockHost() const { return m_dockHost; }
        const FDockStyle& getDockStyle() const { return m_style; }

    private:
        // Tree Structure
        WeakRef<SDockNode> m_dockParent;
        IDockSystemHost* m_dockHost = nullptr;
        FDockStyle m_style;
        Ref<SDockNode> m_childA;
        Ref<SDockNode> m_childB;
        EDockSplit m_splitType = EDockSplit::None;
        float m_splitRatio = 0.5f;

        // Leaf Data
        std::vector<Ref<SDockTab>> m_tabs;
        Ref<SDockTab> m_activeTab;

        // UI Components
        Ref<SSplitter> m_splitter;
        
        // Leaf UI
        Ref<SVerticalBox> m_leafLayout;
        Ref<SBorder> m_tabBarBorder;
        Ref<SDockingTabWell> m_tabWell;
        Ref<SScrollBox> m_tabBarScrollBox;
        Ref<SHorizontalBox> m_tabBar;
        Ref<SBox> m_contentArea;

        bool m_isRebuildingTabBar = false;
        bool m_isLocked = false;
        bool m_hoveredForDocking = false;
        EDockSplit m_hoveredSplitDirection = EDockSplit::None;

        // Drag and Drop State
        bool m_isDragOver = false;
        EDockSplit m_dropSplitDirection = EDockSplit::None;
        float m_dropSplitRatio = 0.5f;
        int m_dropTabIndex = -1; // Index where tab should be inserted

        // Helpers
        void rebuildTabBar();
        EDockSplit determineSplitDirection(const FDragDropEvent& event) const;
        float determineSplitRatio(const FDragDropEvent& event) const;
        void showDropIndicator(EDockSplit direction, float ratio);
        void hideDropIndicator();
        int determineDropTabIndex(const FDragDropEvent& event) const;
        bool isDragOverTabBar(const FDragDropEvent& event) const;
    };

} // namespace Engivix::UI





