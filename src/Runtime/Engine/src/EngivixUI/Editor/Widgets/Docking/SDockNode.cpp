#include "SDockNode.h"
#include "SDockingTabWell.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Core/Utilities/ColorUtils.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "FDockTabDragDropOp.h"
#include "SFloatingDockPanel.h"
#include "SMissingTabPlaceholder.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Engivix/Window.h"


namespace Engivix::UI {

    SDockNode::SDockNode() {
    }

    void SDockNode::setLocked(bool locked) {
        m_isLocked = locked;
        
        // Recursively set lock on children
        if (m_childA) m_childA->setLocked(locked);
        if (m_childB) m_childB->setLocked(locked);
    }

    void SDockNode::setDockStyle(const FDockStyle& style) {
        m_style = style;
        if (m_tabWell) {
            m_tabWell->setDockStyle(style);
        }
        if (m_tabBarBorder && style.tabHeight > 0.0f) {
            m_tabBarBorder->heightOverride(style.tabHeight);
            invalidateLayout();
        }
        if (m_childA) m_childA->setDockStyle(style);
        if (m_childB) m_childB->setDockStyle(style);
    }

    void SDockNode::construct() {
        // Use Global Theme
        const auto& palette = Theme::get().getPalette();

        // 1. Spawn UI Components within construct() to ensure shared_from_this() is valid for setContent()
        m_leafLayout = SNew(SVerticalBox);
        m_tabWell = SNew(SDockingTabWell);
        m_tabWell->setDockNode(this);
        m_tabWell->setDockStyle(m_style);

        m_tabWell->onTabActivated([this](Ref<SDockTab> tab) {
            if (m_activeTab != tab) {
                setActiveTab(tab);
            }
        });

        m_tabWell->onTabClosed([this](Ref<SDockTab> tab) {
            removeTab(tab);
        });

        m_tabWell->onTabMoved([this](Ref<SDockTab> tab, int newIndex) {
            moveTab(tab, newIndex);
        });

        m_tabWell->onTearOff([this](Ref<SDockTab> tab) {
            tearOffTab(tab);
        });

        m_contentArea = SNew(SBox);

        UILogger::info("[SDockNode::construct] leafLayout={}, tabWell={}, contentArea={}",
            (m_leafLayout != nullptr), (m_tabWell != nullptr), (m_contentArea != nullptr));

        // Styling
        float tabHeight = m_style.tabHeight > 0.0f ? m_style.tabHeight : 32.0f;
        glm::vec4 tabWellBg = (tabHeight >= 32.0f) ? glm::vec4(0.08f, 0.085f, 0.095f, 1.0f) : palette.Surface;
        m_tabBarBorder = SNew(SBorder)
            .color(tabWellBg)
            .p(0)
            .heightOverride(tabHeight)
            .content(m_tabWell);

        auto contentBorder = Engivix::UI::Border()
            .color(palette.SurfaceVariant) // Zinc 700 - match active tab content
            .p(0)
            .content(m_contentArea);

        *m_leafLayout << Engivix::UI::vSlot().autoHeight().hAlign(HAlign::Fill)[m_tabBarBorder];
        *m_leafLayout << Engivix::UI::vSlot().fill(1.0f).hAlign(HAlign::Fill)[contentBorder];

        setContent(m_leafLayout);
    }

    void SDockNode::addTab(Ref<SDockTab> tab, bool setActive) {
        if (!tab) {
            UILogger::error("[SDockNode::addTab] tab is NULL!");
            return;
        }

        if (!m_contentArea) {
            construct();
        }
        
        if (!isLeaf()) {
            if (m_childA) {
                m_childA->addTab(tab, setActive);
            } else if (m_childB) {
                m_childB->addTab(tab, setActive);
            }
            return;
        }

        auto it = std::find(m_tabs.begin(), m_tabs.end(), tab);
        if (it != m_tabs.end()) {
            if (setActive) {
                setActiveTab(tab);
            }
            return; // Already exists
        }

        m_tabs.push_back(tab);
        
        UILogger::info("[SDockNode::addTab] Added tab '{}', content={}, m_contentArea={}",
            tab->getTabId(), (tab->getContent() != nullptr), (m_contentArea != nullptr));

        if (m_tabWell) {
            m_tabWell->addTab(tab, setActive);
        }

        if (setActive || m_tabs.size() == 1) {
            setActiveTab(tab);
        }
        invalidateLayout();
    }

    void SDockNode::clearTabs() {
        if (!m_contentArea) {
            construct();
        }
        auto tabsCopy = m_tabs;
        m_tabs.clear();
        m_activeTab = nullptr;
        for (auto& tab : tabsCopy) {
            if (tab) {
                tab->setActive(false);
                tab->notifyClosed();
            }
        }
        if (m_tabWell) m_tabWell->clearTabs();
        if (m_tabBar) m_tabBar->clearSlots();
        if (m_contentArea) m_contentArea->setContent(Engivix::UI::Box());
    }

    void SDockNode::removeTab(Ref<SDockTab> tab) {
        if (!tab) return;
        
        // Safety: Do not remove pinned tabs via UI events
        if (tab->isPinned()) {
            return;
        }

        auto it = std::find(m_tabs.begin(), m_tabs.end(), tab);
        if (it != m_tabs.end()) {
            // Record in history before removal
            if (m_dockHost) {
                m_dockHost->recordClosedTab(tab->saveState());
            }

            m_tabs.erase(it);
            tab->setActive(false);
            tab->notifyClosed();
            
            // Re-select active tab if we removed the active one
            if (m_activeTab == tab) {
                if (!m_tabs.empty()) {
                    setActiveTab(m_tabs[0]);
                } else {
                    m_activeTab = nullptr;
                    if (m_contentArea) {
                        m_contentArea->setContent(Engivix::UI::Box());
                    }
                }
            }
            
            // Update UI
            if (m_tabWell) {
                m_tabWell->removeTab(tab);
            }

            // Notify parent to check for empty nodes and collapse if needed
            if (m_tabs.empty()) {
                if (auto parent = m_dockParent.lock()) {
                    parent->checkAndCollapse(dynamic_pointer_cast<SDockNode>(shared_from_this()));
                }
            }
        }
    }

    void SDockNode::split(EDockSplit direction, float ratio, Ref<SDockTab> newContent) {
        if (direction == EDockSplit::None) return;

        // 1. Create Child A and Child B
        m_childA = SNew(SDockNode);
        m_childA->setDockStyle(m_style);
        m_childA->setDockHost(m_dockHost);
        m_childA->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());

        m_childB = SNew(SDockNode);
        m_childB->setDockStyle(m_style);
        m_childB->setDockHost(m_dockHost);
        m_childB->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());

        // Determine which child gets the OLD content and which gets the NEW content
        // Left/Top means New is A, Old is B
        // Right/Bottom means Old is A, New is B
        bool newInA = (direction == EDockSplit::Left || direction == EDockSplit::Top);
        auto oldChild = newInA ? m_childB : m_childA;
        auto newChild = newInA ? m_childA : m_childB;

        // CRITICAL: Detach tab widgets from this node's tab bar BEFORE transferring them
        // to child nodes. Without this, the same tab widget would have two parents
        // simultaneously, causing a crash.
        if (m_tabWell) {
            m_tabWell->clearTabs();
        }
        if (m_tabBar) {
            m_tabBar->clearSlots();
        }
        if (m_contentArea) {
            m_contentArea->setContent(Engivix::UI::Box()); // Clear content area too
        }

        // Transfer old tabs to the appropriate child
        for (auto& t : m_tabs) {
            oldChild->addTab(t, (t == m_activeTab));
        }

        // Add new tab to the new child
        if (newContent) {
            newChild->addTab(newContent);
        }

        // 3. Clear our leaf state
        m_tabs.clear();
        m_activeTab = nullptr;
        m_splitType = direction;
        m_splitRatio = newInA ? ratio : (1.0f - ratio); // Invert ratio if we flipped sides

        // 4. Setup Splitter UI
        updateLayout();
    }

    void SDockNode::setupSplit(EDockSplit direction, float ratio, Ref<SDockNode> childA, Ref<SDockNode> childB) {
        if (direction == EDockSplit::None || !childA || !childB) return;

        m_childA = childA;
        m_childA->setDockStyle(m_style);
        m_childA->setDockHost(m_dockHost);
        m_childA->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());

        m_childB = childB;
        m_childB->setDockStyle(m_style);
        m_childB->setDockHost(m_dockHost);
        m_childB->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());

        if (m_tabWell) {
            m_tabWell->clearTabs();
        }
        if (m_tabBar) {
            m_tabBar->clearSlots();
        }
        if (m_contentArea) {
            m_contentArea->setContent(Engivix::UI::Box());
        }

        m_tabs.clear();
        m_activeTab = nullptr;
        m_splitType = direction;
        m_splitRatio = ratio;

        updateLayout();
    }

    bool SDockNode::canAcceptDrop(const FDragDropEvent& event) const {
        if (m_isLocked) return false;
        if (!event.operation) return false;
        
        // Check local drop validity first
        if (!isDragOverTabBar(event)) {
             // If not over tab bar, we only accept if we are not a leaf (to allow split drop)
             // or if we support splitting leaf (which we do).
        }

        // Only accept dock tab drag operations
        return FDockTabDragDropOp::IsDockTabDrag(event.operation);
    }

    void SDockNode::onDragEnter(const FDragDropEvent& event) {
        if (m_isLocked) return;
        if (!canAcceptDrop(event)) return;
        
        m_isDragOver = true;
        m_dropSplitDirection = determineSplitDirection(event);
        m_dropSplitRatio = determineSplitRatio(event);
        
        // Show drop indicator
        showDropIndicator(m_dropSplitDirection, m_dropSplitRatio);
        
        UILogger::info("[SDockNode] Drag entered, split direction: {}", 
            m_dropSplitDirection == EDockSplit::Left ? "Left" : 
            m_dropSplitDirection == EDockSplit::Right ? "Right" : 
            m_dropSplitDirection == EDockSplit::Top ? "Top" : 
            m_dropSplitDirection == EDockSplit::Bottom ? "Bottom" : "None");
    }

    void SDockNode::onDragOver(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return;
        
        // Check if we're over the tab bar for reordering
        if (isDragOverTabBar(event) && hasTabs()) {
            int newIndex = determineDropTabIndex(event);
            if (m_dropTabIndex != newIndex) {
                m_dropTabIndex = newIndex;
                m_dropSplitDirection = EDockSplit::None; // Clear split direction for reordering
                showDropIndicator(EDockSplit::None, m_dropTabIndex); // Show tab reorder indicator
            }
        } else {
            // Update split direction and ratio as mouse moves
            EDockSplit newDirection = determineSplitDirection(event);
            float newRatio = determineSplitRatio(event);
            
            if (m_dropSplitDirection != newDirection || m_dropSplitRatio != newRatio) {
                m_dropSplitDirection = newDirection;
                m_dropSplitRatio = newRatio;
                m_dropTabIndex = -1; // Clear tab index for splitting
                showDropIndicator(m_dropSplitDirection, m_dropSplitRatio);
            }
        }
    }

    void SDockNode::onDragLeave() {
        m_isDragOver = false;
        hideDropIndicator();
    }


    bool SDockNode::onDrop(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return false;
        
        auto dragOp = std::dynamic_pointer_cast<FDockTabDragDropOp>(event.operation);
        if (!dragOp) return false;
        
        auto tab = dragOp->getDraggedTab();
        if (!tab) {
            UILogger::warn("[SDockNode] Dropped tab is null");
            return false;
        }

        // Find source node and remove tab from it
        auto sourceNode = dragOp->getSourceNode();
        if (sourceNode) {
            sourceNode->removeTab(tab);
        }
        
        // Check if we're dropping onto the tab bar for reordering
        if (isDragOverTabBar(event) && m_dropTabIndex != -1 && hasTabs()) {
            // ... reorder logic remains same but we need to ensure it's added
            m_tabs.insert(m_tabs.begin() + m_dropTabIndex, tab);
            rebuildTabBar();
            setActiveTab(tab);
        } else {
            // Determine where to drop the tab (split or add as tab)
            if (m_dropSplitDirection == EDockSplit::None) {
                addTab(tab, true);
            } else {
                // Split the node and add the tab to the new split
                split(m_dropSplitDirection, m_dropSplitRatio, tab);
            }
        }
        
        hideDropIndicator();
        m_isDragOver = false;
        m_dropTabIndex = -1;
        
        UILogger::info("[SDockNode] Dropped tab: {}", tab->getTitle());
        
        return true;
    }

    void SDockNode::moveTab(Ref<SDockTab> tab, int newIndex) {
        if (!tab) return;
        
        auto currentIndex = getTabIndex(tab);
        if (currentIndex == -1 || currentIndex == newIndex) return;
        
        // Clamp index to valid range
        newIndex = std::clamp(newIndex, 0, (int)m_tabs.size() - 1);
        
        // Remove from current position
        m_tabs.erase(m_tabs.begin() + currentIndex);
        
        // Insert at new position
        m_tabs.insert(m_tabs.begin() + newIndex, tab);
        
        // Update UI incrementally
        if (m_tabBar && !m_isRebuildingTabBar) {
            m_tabBar->removeChild(tab);
            m_tabBar->insertSlot(newIndex, tab).autoWidth();
        }

        setActiveTab(tab);
    }

    int SDockNode::getTabIndex(Ref<SDockTab> tab) const {
        if (!tab) return -1;
        
        auto it = std::find(m_tabs.begin(), m_tabs.end(), tab);
        if (it != m_tabs.end()) {
            return static_cast<int>(std::distance(m_tabs.begin(), it));
        }
        
        return -1;
    }

    bool SDockNode::isDragOverTabBar(const FDragDropEvent& event) const {
        if (!m_tabBar) return false;
        
        // Get tab bar geometry - we need to traverse the widget hierarchy to find it
        // For simplicity, we'll assume tab bar is at the top of the leaf layout
        // This should be enhanced with proper geometry queries
        auto nodeGeometry = getGeometry();
        float dpiScale = m_dockHost ? m_dockHost->getDPIScaleFactor() : 1.0f;
        float tabBarHeight = m_style.tabHeight * dpiScale;
        
        return event.mousePosition.y - nodeGeometry.absolutePosition().y < tabBarHeight;
    }

    int SDockNode::determineDropTabIndex(const FDragDropEvent& event) const {
        if (!m_tabBar || m_tabs.empty()) return -1;
        
        auto nodeGeometry = getGeometry();
        float tabBarTop = nodeGeometry.absolutePosition().y;
        float dpiScale = m_dockHost ? m_dockHost->getDPIScaleFactor() : 1.0f;
        float tabBarHeight = m_style.tabHeight * dpiScale;
        
        // Check if we're within the tab bar area
        if (event.mousePosition.y < tabBarTop || event.mousePosition.y > tabBarTop + tabBarHeight) {
            return -1;
        }

        // Iterate through tabs to find insertion point
        float mouseX = event.mousePosition.x;
        
        for (size_t i = 0; i < m_tabs.size(); ++i) {
            const auto& tab = m_tabs[i];
            const auto& geo = tab->getGeometry();
            
            // If current geometry is invalid/zero (e.g. init frame), fallback or skip
            if (geo.size().x <= 0.1f) continue;

            float tabCenterX = geo.absolutePosition().x + (geo.size().x / 2.0f);
            
            // If mouse is before the center of this tab, insert here
            if (mouseX < tabCenterX) {
                return static_cast<int>(i);
            }
        }
        
        // If past all tabs, insert at end
        return static_cast<int>(m_tabs.size());
    }

    void SDockNode::collapseSplit() {
        if (!isSplitNode()) return;
        
        // Collect all tabs from child nodes
        std::vector<Ref<SDockTab>> allTabs = getAllTabs();
        
        // Clear child nodes and convert to leaf
        m_childA.reset();
        m_childB.reset();
        m_splitType = EDockSplit::None;
        m_splitRatio = 0.5f;
        
        // Add all collected tabs
        m_tabs = std::move(allTabs);
        if (!m_tabs.empty()) {
            setActiveTab(m_tabs[0]);
        }
        
        rebuildTabBar();
        updateLayout();
    }

    void SDockNode::checkAndCollapse(Ref<SDockNode> emptyChild) {
        if (!isSplitNode()) return;

        // If child A is empty, replace ourselves with child B's content
        if (emptyChild == m_childA) {
            adoptChild(m_childB);
        } else if (emptyChild == m_childB) {
            adoptChild(m_childA);
        }
    }

    void SDockNode::adoptChild(Ref<SDockNode> survivor) {
        if (!survivor) return;

        if (survivor->isLeaf()) {
            // Take its tabs
            m_tabs = std::move(survivor->m_tabs);
            m_activeTab = survivor->m_activeTab;
            m_splitType = EDockSplit::None;
            m_childA.reset();
            m_childB.reset();
            rebuildTabBar();
        } else {
            // Take its split state
            m_splitType = survivor->m_splitType;
            m_splitRatio = survivor->m_splitRatio;
            m_childA = survivor->m_childA;
            m_childB = survivor->m_childB;
            
            // Re-parent children
            if (m_childA) m_childA->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());
            if (m_childB) m_childB->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());
        }

        updateLayout();

        // If we are now empty (shouldn't happen with standard adoption but for safety),
        // or if we just became a leaf and our parent needs to know?
        // Actually adoption makes us non-empty unless survivor was empty.
    }

    std::vector<Ref<SDockTab>> SDockNode::getAllTabs() const {
        std::vector<Ref<SDockTab>> allTabs;
        
        if (isSplitNode()) {
            if (m_childA) {
                auto childATabs = m_childA->getAllTabs();
                allTabs.insert(allTabs.end(), childATabs.begin(), childATabs.end());
            }
            if (m_childB) {
                auto childBTabs = m_childB->getAllTabs();
                allTabs.insert(allTabs.end(), childBTabs.begin(), childBTabs.end());
            }
        } else {
            allTabs = m_tabs;
        }
        
        return allTabs;
    }

    Ref<SFloatingDockPanel> SDockNode::tearOffTab(Ref<SDockTab> tab) {
        if (!tab) {
            return nullptr;
        }
        
        std::vector<Ref<SDockTab>> tabs;
        tabs.push_back(tab);
        return tearOffTabs(tabs);
    }

    Ref<SFloatingDockPanel> SDockNode::tearOffTabs(const std::vector<Ref<SDockTab>>& tabs) {
        if (tabs.empty()) {
            return nullptr;
        }
        
        auto geo = getGeometry();
        float width = geo.size().x;
        float height = geo.size().y;
        if (width < 400.0f) width = 800.0f;
        if (height < 300.0f) height = 600.0f;

        auto* inputRouter = UIApplication::get().getInputRouter();
        glm::vec2 mousePos = inputRouter ? inputRouter->getLastMousePosition() : glm::vec2(100.0f, 100.0f);
        glm::vec2 pos = mousePos - glm::vec2(width / 2.0f, 20.0f);

        std::string title = tabs[0]->getTitle();
        if (tabs.size() > 1) title += " + " + std::to_string(tabs.size() - 1) + " others";

        // Create SWindow
        auto window = SNew(SWindow);
        window->title(title)
              .position(pos)
              .size({width, height});

        // Create SFloatingDockPanel
        auto floatPanel = SNew(SFloatingDockPanel);
        auto host = m_dockHost ? m_dockHost : &UIApplication::get();
        floatPanel->setDockHost(host);
        floatPanel->setDockStyle(m_style);
        floatPanel->construct();
        floatPanel->setHostWindow(window);

        // Move tabs
        for (auto& tab : tabs) {
            removeTab(tab);
            floatPanel->addTab(tab);
        }

        window->setContent(floatPanel);

        // Add to application
        UIApplication::get().addWindow(window);

        return floatPanel;
    }

    bool SDockNode::isPointOverTabBar(const glm::vec2& mousePos) const {
        if (m_tabWell) {
            auto wellGeo = m_tabWell->getGeometry();
            return mousePos.x >= wellGeo.absolutePosition().x && 
                   mousePos.x <= wellGeo.absolutePosition().x + wellGeo.size().x &&
                   mousePos.y >= wellGeo.absolutePosition().y && 
                   mousePos.y <= wellGeo.absolutePosition().y + wellGeo.size().y;
        }

        auto nodeGeometry = getGeometry();
        float dpiScale = m_dockHost ? m_dockHost->getDPIScaleFactor() : 1.0f;
        float tabBarHeight = m_style.tabHeight * dpiScale;
        
        return mousePos.x >= nodeGeometry.absolutePosition().x && 
               mousePos.x <= nodeGeometry.absolutePosition().x + nodeGeometry.size().x &&
               mousePos.y >= nodeGeometry.absolutePosition().y && 
               mousePos.y <= nodeGeometry.absolutePosition().y + tabBarHeight;
    }

    EDockSplit SDockNode::getSplitDirection(const glm::vec2& mousePos) const {
        if (!isLeaf()) return EDockSplit::None;

        const float SPLIT_THRESHOLD = m_style.splitThreshold;
        auto geometry = getGeometry();
        
        float relativeX = (mousePos.x - geometry.absolutePosition().x) / geometry.size().x;
        float relativeY = (mousePos.y - geometry.absolutePosition().y) / geometry.size().y;
        
        bool left = relativeX < SPLIT_THRESHOLD;
        bool right = relativeX > 1.0f - SPLIT_THRESHOLD;
        bool top = relativeY < SPLIT_THRESHOLD;
        bool bottom = relativeY > 1.0f - SPLIT_THRESHOLD;

        float leftDist = relativeX;
        float rightDist = 1.0f - relativeX;
        float topDist = relativeY;
        float bottomDist = 1.0f - relativeY;

        float minDist = 1.0f;
        EDockSplit bestSplit = EDockSplit::None;

        if (left && leftDist < minDist) { minDist = leftDist; bestSplit = EDockSplit::Left; }
        if (right && rightDist < minDist) { minDist = rightDist; bestSplit = EDockSplit::Right; }
        if (top && topDist < minDist) { minDist = topDist; bestSplit = EDockSplit::Top; }
        if (bottom && bottomDist < minDist) { minDist = bottomDist; bestSplit = EDockSplit::Bottom; }

        return bestSplit;
    }

    EDockSplit SDockNode::determineSplitDirection(const FDragDropEvent& event) const {
        auto geometry = getGeometry();
        glm::vec2 nodePos = geometry.absolutePosition();
        glm::vec2 nodeSize = geometry.size();

        // 1. Check center 5-way compass affordance boxes first (exact UE5 Slate compass)
        glm::vec2 center = nodePos + nodeSize * 0.5f;
        float boxSize = 32.0f;
        float gap = 6.0f;
        float offset = boxSize + gap;
        float halfBox = boxSize * 0.5f;

        struct CompassGuide {
            EDockSplit dir;
            glm::vec2 pos;
        };

        CompassGuide guides[5] = {
            { EDockSplit::None,   center },
            { EDockSplit::Left,   center + glm::vec2(-offset, 0.0f) },
            { EDockSplit::Right,  center + glm::vec2(offset, 0.0f) },
            { EDockSplit::Top,    center + glm::vec2(0.0f, -offset) },
            { EDockSplit::Bottom, center + glm::vec2(0.0f, offset) }
        };

        for (const auto& g : guides) {
            if (event.mousePosition.x >= g.pos.x - halfBox && event.mousePosition.x <= g.pos.x + halfBox &&
                event.mousePosition.y >= g.pos.y - halfBox && event.mousePosition.y <= g.pos.y + halfBox) {
                return g.dir;
            }
        }

        // 2. Check outer edge threshold
        const float SPLIT_THRESHOLD = m_style.splitThreshold;
        if (nodeSize.x > 0.1f && nodeSize.y > 0.1f) {
            float relativeX = (event.mousePosition.x - nodePos.x) / nodeSize.x;
            float relativeY = (event.mousePosition.y - nodePos.y) / nodeSize.y;

            bool left = relativeX < SPLIT_THRESHOLD;
            bool right = relativeX > 1.0f - SPLIT_THRESHOLD;
            bool top = relativeY < SPLIT_THRESHOLD;
            bool bottom = relativeY > 1.0f - SPLIT_THRESHOLD;

            float distLeft = relativeX;
            float distRight = 1.0f - relativeX;
            float distTop = relativeY;
            float distBottom = 1.0f - relativeY;

            float minDist = std::min({distLeft, distRight, distTop, distBottom});

            if (minDist <= SPLIT_THRESHOLD) {
                if (minDist == distLeft) return EDockSplit::Left;
                if (minDist == distRight) return EDockSplit::Right;
                if (minDist == distTop) return EDockSplit::Top;
                if (minDist == distBottom) return EDockSplit::Bottom;
            }
        }

        return EDockSplit::None;
    }

    float SDockNode::determineSplitRatio(const FDragDropEvent& event) const {
        return m_style.initialSplitRatio;
    }

    void SDockNode::showDropIndicator(EDockSplit direction, float ratio) {
        // Just invalidate to force repaint with new state
        invalidateLayout();
    }

    void SDockNode::hideDropIndicator() {
        if (m_isDragOver) {
             invalidateLayout();
        }
    }

    void SDockNode::updateLayout() {
        if (isLeaf()) {
            setContent(m_leafLayout);
        } else {
            // Split View
            bool isHorizontal = (m_splitType == EDockSplit::Left || m_splitType == EDockSplit::Right);
            m_splitter = SNew(SSplitter)
                .orientation(isHorizontal ? ESplitDirection::Horizontal : ESplitDirection::Vertical);
            
            m_splitter->onSplitterResized([this](float newRatio) {
                m_splitRatio = newRatio;
            });
            
            m_splitter->fill(); // Ensure splitter fills the dock node

            float dpiScale = m_dockHost ? m_dockHost->getDPIScaleFactor() : 1.0f;
            float minSize = m_style.minNodeSize * dpiScale;

            *m_splitter << SSplitter::sSlot().size(m_splitRatio).min(minSize)[m_childA];
            *m_splitter << SSplitter::sSlot().size(1.0f - m_splitRatio).min(minSize)[m_childB];
            
            setContent(m_splitter);
        }
    }

    void SDockNode::onPaint(const PaintContext& context) const {


        // Paint content first (children)
        SCompoundWidget::onPaint(context);

        if (!m_isDragOver && !m_hoveredForDocking) return;

        // Draw Drag & Drop Preview
        auto& renderer = context.renderer;
        const auto& palette = Theme::get().getPalette();
        const auto& geo = getGeometry();
        glm::vec2 nodePos = geo.absolutePosition();
        glm::vec2 nodeSize = geo.size();

        // 1. Calculate active drop overlay rectangle
        glm::vec4 overlayRect = { nodePos.x, nodePos.y, nodeSize.x, nodeSize.y };
        float ratio = m_dropSplitRatio;

        switch (m_dropSplitDirection) {
            case EDockSplit::Left:
                overlayRect.z *= ratio;
                break;
            case EDockSplit::Right:
                overlayRect.x += overlayRect.z * (1.0f - ratio);
                overlayRect.z *= ratio;
                break;
            case EDockSplit::Top:
                overlayRect.w *= ratio;
                break;
            case EDockSplit::Bottom:
                overlayRect.y += overlayRect.w * (1.0f - ratio);
                overlayRect.w *= ratio;
                break;
            default: // Center / Stack
                break;
        }

        // Draw semi-transparent blue drop zone
        glm::vec4 dropColor = {0.15f, 0.45f, 0.85f, 0.28f};
        glm::vec4 borderAccent = {0.3f, 0.7f, 1.0f, 0.9f};
        renderer.drawRoundedRect(overlayRect, dropColor, 6.0f);
        renderer.drawRoundedRectOutline(overlayRect, borderAccent, 6.0f, 2.0f);

        // 2. Draw 5-Way Docking Guides Compass in Node Center
        glm::vec2 center = nodePos + nodeSize * 0.5f;
        float boxSize = 32.0f;
        float gap = 6.0f;
        float offset = boxSize + gap;

        struct GuideInfo {
            EDockSplit dir;
            glm::vec2 pos;
        };

        GuideInfo guides[5] = {
            { EDockSplit::None,   center },
            { EDockSplit::Left,   center + glm::vec2(-offset, 0.0f) },
            { EDockSplit::Right,  center + glm::vec2(offset, 0.0f) },
            { EDockSplit::Top,    center + glm::vec2(0.0f, -offset) },
            { EDockSplit::Bottom, center + glm::vec2(0.0f, offset) }
        };

        for (const auto& g : guides) {
            bool isActive = (m_dropSplitDirection == g.dir);
            glm::vec4 boxRect = { g.pos.x - boxSize * 0.5f, g.pos.y - boxSize * 0.5f, boxSize, boxSize };
            
            glm::vec4 boxBg = isActive ? glm::vec4(0.2f, 0.6f, 1.0f, 0.9f) : glm::vec4(0.12f, 0.15f, 0.22f, 0.85f);
            glm::vec4 boxBorder = isActive ? glm::vec4(1.0f, 1.0f, 1.0f, 1.0f) : glm::vec4(0.35f, 0.45f, 0.65f, 0.8f);

            renderer.drawRoundedRect(boxRect, boxBg, 5.0f);
            renderer.drawRoundedRectOutline(boxRect, boxBorder, 5.0f, 1.5f);

            // Draw directional indicator icon
            std::string iconName = "square";
            if (g.dir == EDockSplit::Left) iconName = "arrow-left";
            else if (g.dir == EDockSplit::Right) iconName = "arrow-right";
            else if (g.dir == EDockSplit::Top) iconName = "arrow-up";
            else if (g.dir == EDockSplit::Bottom) iconName = "arrow-down";

            glm::vec4 iconRect = { g.pos.x - 10.0f, g.pos.y - 10.0f, 20.0f, 20.0f };
            glm::vec4 iconColor = isActive ? glm::vec4(1.0f) : glm::vec4(0.7f, 0.8f, 0.9f, 0.9f);
            renderer.drawIcon(iconRect, iconName, iconColor);
        }
    }

    void SDockNode::rebuildTabBar() {
        if (!m_tabBar) return;
        m_isRebuildingTabBar = true;
        m_tabBar->clearSlots();
        for (auto& tab : m_tabs) {
            *m_tabBar << Engivix::UI::hSlot().autoWidth()[tab];
        }
        m_isRebuildingTabBar = false;
    }

    FReply SDockNode::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (m_dockHost) {
            m_dockHost->reportNodeFocused(dynamic_pointer_cast<SDockNode>(shared_from_this()));
        }
        return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
    }
    void SDockNode::setActiveTab(Ref<SDockTab> tab) {
        if (!m_contentArea) {
            construct();
        }
        if (m_activeTab == tab) {
            if (m_contentArea && tab && tab->getContent() && m_contentArea->getContentWidget() != tab->getContent()) {
                m_contentArea->setContent(tab->getContent());
                invalidateLayout();
            }
            return;
        }
        m_activeTab = tab;
        
        // Report focus to host when switching tabs
        if (m_dockHost) {
            m_dockHost->reportNodeFocused(dynamic_pointer_cast<SDockNode>(shared_from_this()));
        }

        if (m_tabWell) {
            m_tabWell->setActiveTab(tab);
        }

        // Update Tab States
        for (auto& t : m_tabs) {
            t->setActive(t == tab);
        }

        // Update Content
        if (m_contentArea) {
            if (tab && tab->getContent()) {
                UILogger::info("[SDockNode::setActiveTab] Setting content for tab '{}'", tab->getTabId());
                m_contentArea->setContent(tab->getContent());
            } else {
                UILogger::warn("[SDockNode::setActiveTab] tab='{}' has NO content, setting empty box",
                    tab ? tab->getTabId() : "<null>");
                m_contentArea->setContent(Engivix::UI::Box()); // Empty
            }
            // Force layout invalidation to ensure the new content is arranged
            invalidateLayout();
        } else {
            UILogger::error("[SDockNode::setActiveTab] m_contentArea is NULL! construct() was not called?");
        }

        scrollToActiveTab();
    }

    nlohmann::json SDockNode::saveState() const {
        nlohmann::json j;
        
        std::string splitStr = "None";
        switch (m_splitType) {
            case EDockSplit::Left:   splitStr = "Left"; break;
            case EDockSplit::Right:  splitStr = "Right"; break;
            case EDockSplit::Top:    splitStr = "Top"; break;
            case EDockSplit::Bottom: splitStr = "Bottom"; break;
            default: break;
        }
        j["splitType"] = splitStr;

        // CRITICAL: Sync live ratio from splitter if active
        // This ensures runtime resizing is persisted
        float currentRatio = m_splitRatio;

        if (m_splitter && m_splitType != EDockSplit::None) {
            const auto& slots = m_splitter->getSlots();
            if (slots.size() >= 2) {
                float sizeA = slots[0].flexGrow;
                float sizeB = slots[1].flexGrow;
                float total = sizeA + sizeB;
                if (total > 0.001f) {
                    currentRatio = sizeA / total;
                }
            }
        }
        
        j["splitRatio"] = currentRatio;

        if (!isLeaf()) {
            if (m_childA) j["childA"] = m_childA->saveState();
            if (m_childB) j["childB"] = m_childB->saveState();
        } else {
            nlohmann::json tabs = nlohmann::json::array();
            for (auto& tab : m_tabs) {
                nlohmann::json t = tab->saveState();
                t["active"] = (tab == m_activeTab);
                tabs.push_back(t);
            }
            j["tabs"] = tabs;
        }
        return j;
    }

    void SDockNode::loadState(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& tabSpawner) {
        clearTabs();
        
        std::string splitStr = j.value("splitType", "None");
        m_splitType = EDockSplit::None;
        if (splitStr == "Left") m_splitType = EDockSplit::Left;
        else if (splitStr == "Right") m_splitType = EDockSplit::Right;
        else if (splitStr == "Top") m_splitType = EDockSplit::Top;
        else if (splitStr == "Bottom") m_splitType = EDockSplit::Bottom;
        else if (splitStr == "1") m_splitType = EDockSplit::Right; // Legacy Horizontal
        else if (splitStr == "2") m_splitType = EDockSplit::Bottom; // Legacy Vertical

        m_splitRatio = j.value("splitRatio", 0.5f);

        if (m_splitType != EDockSplit::None) {
            Engivix::UI::UILogger::info("[SDockNode] Loading Split: {}", splitStr);
            m_childA = SNew(SDockNode);
            m_childA->setDockStyle(m_style);
            m_childA->setDockHost(m_dockHost);
            m_childA->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());
            if (j.contains("childA")) m_childA->loadState(j["childA"], tabSpawner);

            m_childB = SNew(SDockNode);
            m_childB->setDockStyle(m_style);
            m_childB->setDockHost(m_dockHost);
            m_childB->m_dockParent = dynamic_pointer_cast<SDockNode>(shared_from_this());
            if (j.contains("childB")) m_childB->loadState(j["childB"], tabSpawner);
        } else {
            if (j.contains("tabs") && j["tabs"].is_array()) {
                Engivix::UI::UILogger::info("[SDockNode] Loading Leaf with {} tabs", j["tabs"].size());
                m_isRebuildingTabBar = true; // Batch start
                for (const auto& tj : j["tabs"]) {
                    std::string id = tj.value("id", "");
                    bool active = tj.value("active", false);
                    if (!id.empty()) {
                        auto tab = tabSpawner(id);
                        if (tab) {
                            Engivix::UI::UILogger::info("[SDockNode]   Adding Tab: {}", id);
                            tab->loadState(tj); // Restore metadata
                            addTab(tab, active);
                        } else {
                            // ... placeholder logic
                            if (id != "Modes") {
                                auto placeholder = SNew(SDockTab)
                                    .tabId(id)
                                    .title("Missing: " + id)
                                    .icon("alert-circle")
                                    .content(SNew(SMissingTabPlaceholder, id));
                                
                                addTab(placeholder, active);
                                Engivix::UI::UILogger::warn("[SDockNode]   Added Placeholder for: {}", id);
                            }
                        }
                    }
                }
                m_isRebuildingTabBar = false; // Batch end
                rebuildTabBar();
            } else {
                Engivix::UI::UILogger::warn("[SDockNode] Loaded Leaf with NO tabs");
            }
        }

        updateLayout();
    }

    void SDockNode::scrollToActiveTab() {
        if (m_tabWell) {
            m_tabWell->scrollToActiveTab();
            return;
        }

        if (!m_activeTab || !m_tabBarScrollBox || !m_tabBar) return;
        
        // Calculate offset based on desired sizes of preceding tabs
        float offset = 0.0f;
        bool found = false;
        
        for (auto& tab : m_tabs) {
            if (tab == m_activeTab) {
                found = true;
                break;
            }
            offset += tab->computeDesiredSize().x;
        }
        
        if (found) {
            float viewport = m_tabBarScrollBox->getViewportSize();
            float currentScroll = m_tabBarScrollBox->getScrollOffset();
            float tabWidth = m_activeTab->computeDesiredSize().x;
            
            if (viewport <= 0.001f) {
                m_tabBarScrollBox->setScrollOffset(offset);
                return;
            }

            if (offset < currentScroll) {
                m_tabBarScrollBox->setScrollOffset(offset);
            } else if (offset + tabWidth > currentScroll + viewport) {
                m_tabBarScrollBox->setScrollOffset(offset + tabWidth - viewport);
            }
        }
    }

    void SDockNode::setDockHost(IDockSystemHost* host) {
        m_dockHost = host;
        if (m_childA) m_childA->setDockHost(host);
        if (m_childB) m_childB->setDockHost(host);
    }

    Ref<SDockTab> SDockNode::findTabById(const std::string& id) const {
        if (isLeaf()) {
            for (const auto& tab : m_tabs) {
                if (tab && tab->getTabId() == id) return tab;
            }
        } else {
            if (m_childA) {
                if (auto tab = m_childA->findTabById(id)) return tab;
            }
            if (m_childB) {
                if (auto tab = m_childB->findTabById(id)) return tab;
            }
        }
        return nullptr;
    }

} // namespace Engivix::UI





