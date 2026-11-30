#include "SDockingTabWell.h"
#include "SDockNode.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#include "SFloatingDockPanel.h"
#include "FDockTabDragDropOp.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Menu/SContextMenu.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <algorithm>

namespace Engivix::UI {

    SDockingTabWell::SDockingTabWell() {
    }

    void SDockingTabWell::construct() {
        m_tabStrip = SNew(SHorizontalBox).spacing(2.0f);

        m_scrollBox = SNew(SScrollBox).orientation(SScrollBox::EOrientation::Horizontal);
        m_scrollBox->showScrollbar(false);
        m_scrollBox->setContent(m_tabStrip);

        m_overflowButton = SNew(SButton)
            .padding(4.0f, 4.0f)
            .glass()
            .onClicked([this]() { openOverflowMenu(); })
            .content(
                SNew(SImage)
                    .iconName("chevron-down")
                    .size(12.0f, 12.0f)
                    .color(glm::vec4(0.7f, 0.7f, 0.7f, 0.9f))
            );

        auto wellLayout = SNew(SHorizontalBox);
        *wellLayout << Engivix::UI::hSlot().fill(1.0f).vFill()[m_scrollBox];
        *wellLayout << Engivix::UI::hSlot().autoWidth().vCenter().p(2.0f, 2.0f)[m_overflowButton];

        setContent(wellLayout);
    }

    void SDockingTabWell::addTab(Ref<SDockTab> tab, bool setActive) {
        if (!tab) return;

        auto it = std::find(m_tabs.begin(), m_tabs.end(), tab);
        if (it != m_tabs.end()) {
            if (setActive) {
                setActiveTab(tab);
            }
            return;
        }

        m_tabs.push_back(tab);

        tab->onActivate([this](Ref<SDockTab> t) {
            setActiveTab(t);
        });

        tab->onClose([this](Ref<SDockTab> t) {
            closeTab(t);
        });

        tab->onContextMenu([this](Ref<SDockTab> t, const glm::vec2& screenPos) {
            openTabContextMenu(t, screenPos);
        });

        rebuildTabs();

        if (setActive || m_tabs.size() == 1) {
            setActiveTab(tab);
        }
    }

    void SDockingTabWell::removeTab(Ref<SDockTab> tab) {
        if (!tab || tab->isPinned()) return;

        auto it = std::find(m_tabs.begin(), m_tabs.end(), tab);
        if (it == m_tabs.end()) return;

        m_tabs.erase(it);

        if (m_activeTab == tab) {
            if (!m_tabs.empty()) {
                setActiveTab(m_tabs.front());
            } else {
                m_activeTab = nullptr;
                if (m_onTabActivated) m_onTabActivated(nullptr);
            }
        }

        rebuildTabs();

        if (m_onTabClosed) {
            m_onTabClosed(tab);
        }

        if (tab) {
            tab->notifyClosed();
        }

        invalidateLayout();
    }

    void SDockingTabWell::clearTabs() {
        auto tabsCopy = m_tabs;
        m_tabs.clear();
        m_activeTab = nullptr;
        for (auto& tab : tabsCopy) {
            if (tab) {
                tab->notifyClosed();
            }
        }
        if (m_tabStrip) {
            m_tabStrip->clearSlots();
        }
        invalidateLayout();
    }

    void SDockingTabWell::setActiveTab(Ref<SDockTab> tab) {
        if (m_activeTab == tab) return;
        m_activeTab = tab;

        for (auto& t : m_tabs) {
            t->setActive(t == tab);
        }

        scrollToActiveTab();

        if (m_onTabActivated) {
            m_onTabActivated(tab);
        }

        if (m_tabStrip) m_tabStrip->invalidateLayout();
        if (m_scrollBox) {
            m_scrollBox->invalidateLayout();
            if (m_scrollBox->getGeometry().isRenderValid()) {
                m_scrollBox->arrangeChildren(m_scrollBox->getGeometry());
            }
        }
        invalidateLayout();
    }

    int SDockingTabWell::getTabIndex(Ref<SDockTab> tab) const {
        if (!tab) return -1;
        auto it = std::find(m_tabs.begin(), m_tabs.end(), tab);
        if (it != m_tabs.end()) {
            return static_cast<int>(std::distance(m_tabs.begin(), it));
        }
        return -1;
    }

    void SDockingTabWell::moveTab(Ref<SDockTab> tab, int newIndex) {
        if (!tab) return;
        int curIdx = getTabIndex(tab);
        if (curIdx == -1 || curIdx == newIndex) return;

        newIndex = std::clamp(newIndex, 0, static_cast<int>(m_tabs.size()) - 1);
        m_tabs.erase(m_tabs.begin() + curIdx);
        m_tabs.insert(m_tabs.begin() + newIndex, tab);

        rebuildTabs();
        setActiveTab(tab);

        if (m_onTabMoved) {
            m_onTabMoved(tab, newIndex);
        }

        invalidateLayout();
    }

    void SDockingTabWell::rebuildTabs() {
        if (!m_tabStrip) return;
        m_tabStrip->clearSlots();
        for (auto& t : m_tabs) {
            *m_tabStrip << Engivix::UI::hSlot().autoWidth()[t];
        }
        m_tabStrip->invalidateLayout();
        if (m_scrollBox) {
            m_scrollBox->invalidateLayout();
            if (m_scrollBox->getGeometry().isRenderValid()) {
                m_scrollBox->arrangeChildren(m_scrollBox->getGeometry());
            }
        }
        invalidateLayout();
    }

    void SDockingTabWell::scrollToActiveTab() {
        if (!m_activeTab) return;
        scrollToTab(m_activeTab);
    }

    void SDockingTabWell::scrollToTab(Ref<SDockTab> tab) {
        if (!tab || !m_scrollBox) return;

        float offset = 0.0f;
        bool found = false;
        for (auto& t : m_tabs) {
            if (t == tab) {
                found = true;
                break;
            }
            offset += t->computeDesiredSize().x + 2.0f;
        }

        if (found) {
            float viewport = m_scrollBox->getViewportSize();
            float currentScroll = m_scrollBox->getScrollOffset();
            float tabWidth = tab->computeDesiredSize().x;

            if (viewport <= 0.001f) {
                return;
            }

            if (offset < currentScroll) {
                m_scrollBox->setScrollOffset(offset);
            } else if (offset + tabWidth > currentScroll + viewport) {
                m_scrollBox->setScrollOffset(offset + tabWidth - viewport);
            }
        }
    }

    int SDockingTabWell::determineDropTabIndex(const glm::vec2& mousePos) const {
        if (m_tabs.empty()) return 0;

        for (size_t i = 0; i < m_tabs.size(); ++i) {
            const auto& geo = m_tabs[i]->getGeometry();
            if (geo.size().x <= 0.1f) continue;
            float centerX = geo.absolutePosition().x + (geo.size().x * 0.5f);
            if (mousePos.x < centerX) {
                return static_cast<int>(i);
            }
        }

        return static_cast<int>(m_tabs.size());
    }

    bool SDockingTabWell::canAcceptDrop(const FDragDropEvent& event) const {
        if (!event.operation) return false;
        return FDockTabDragDropOp::IsDockTabDrag(event.operation);
    }

    void SDockingTabWell::onDragEnter(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return;
        m_isDragOver = true;
        m_dropInsertIndex = determineDropTabIndex(event.mousePosition);
        invalidateLayout();
    }

    void SDockingTabWell::onDragOver(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return;
        int newIdx = determineDropTabIndex(event.mousePosition);
        if (newIdx != m_dropInsertIndex) {
            m_dropInsertIndex = newIdx;
            invalidateLayout();
        }
    }

    void SDockingTabWell::onDragLeave() {
        m_isDragOver = false;
        m_dropInsertIndex = -1;
        invalidateLayout();
    }

    bool SDockingTabWell::onDrop(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return false;

        auto dragOp = std::dynamic_pointer_cast<FDockTabDragDropOp>(event.operation);
        if (!dragOp) return false;

        auto tab = dragOp->getDraggedTab();
        if (!tab) return false;

        if (auto sourceNode = dragOp->getSourceNode()) {
            sourceNode->removeTab(tab);
        }

        int insertIdx = (m_dropInsertIndex >= 0) ? m_dropInsertIndex : static_cast<int>(m_tabs.size());
        insertIdx = std::clamp(insertIdx, 0, static_cast<int>(m_tabs.size()));

        m_tabs.insert(m_tabs.begin() + insertIdx, tab);
        rebuildTabs();
        setActiveTab(tab);

        m_isDragOver = false;
        m_dropInsertIndex = -1;
        invalidateLayout();

        UILogger::info("[SDockingTabWell] Dropped tab '{}' at index {}", tab->getTitle(), insertIdx);
        return true;
    }

    void SDockingTabWell::onPaint(const PaintContext& context) const {
        SCompoundWidget::onPaint(context);

        if (!m_isDragOver || m_dropInsertIndex < 0) return;

        // Visual Drag & Drop insertion indicator line
        float markerX = 0.0f;
        auto geo = getGeometry();
        if (m_tabs.empty()) {
            markerX = geo.absolutePosition().x + 8.0f;
        } else if (m_dropInsertIndex >= static_cast<int>(m_tabs.size())) {
            const auto& lastTabGeo = m_tabs.back()->getGeometry();
            markerX = lastTabGeo.absolutePosition().x + lastTabGeo.size().x + 2.0f;
        } else {
            const auto& tabGeo = m_tabs[m_dropInsertIndex]->getGeometry();
            markerX = tabGeo.absolutePosition().x - 2.0f;
        }

        auto& renderer = context.renderer;
        float y = geo.absolutePosition().y + 2.0f;
        float h = geo.size().y - 4.0f;
        glm::vec4 markerColor = glm::vec4(0.2f, 0.65f, 1.0f, 0.95f);

        // Vertical highlight bar
        renderer.drawRoundedRect({ markerX - 1.5f, y, 3.0f, h }, markerColor, 1.5f);

        // Top & bottom caps
        renderer.drawRoundedRect({ markerX - 4.0f, y, 8.0f, 3.0f }, markerColor, 1.0f);
        renderer.drawRoundedRect({ markerX - 4.0f, y + h - 3.0f, 8.0f, 3.0f }, markerColor, 1.0f);
    }

    void SDockingTabWell::openTabContextMenu(Ref<SDockTab> tab, const glm::vec2& screenPos) {
        if (!tab) return;

        auto menu = CreateRef<SContextMenu>();

        // 1. Close Tab
        if (!tab->isPinned()) {
            menu->addItem("Close", [this, tab]() {
                closeTab(tab);
            });
        }

        // 2. Close Other Tabs
        if (m_tabs.size() > 1) {
            menu->addItem("Close Others", [this, tab]() {
                closeOtherTabs(tab);
            });
        }

        // 3. Close Tabs to the Right
        int idx = getTabIndex(tab);
        if (idx >= 0 && idx < static_cast<int>(m_tabs.size()) - 1) {
            menu->addItem("Close Tabs to the Right", [this, tab]() {
                closeTabsToTheRight(tab);
            });
        }

        // 4. Close All Tabs
        menu->addItem("Close All", [this]() {
            closeAllTabs();
        });

        menu->addSeparator();

        // 4. Undock / Float
        if (!tab->isPinned()) {
            menu->addItem("Undock", [this, tab]() {
                tearOffTab(tab);
            });
        }

        menu->addSeparator();

        // 5. Pin / Unpin
        std::string pinLabel = tab->isPinned() ? "Unpin Tab" : "Pin Tab";
        menu->addItem(pinLabel, [tab]() {
            tab->pinned(!tab->isPinned());
        });

        menu->show(screenPos);
    }

    void SDockingTabWell::openOverflowMenu() {
        if (m_tabs.empty() || !m_overflowButton) return;

        auto menu = CreateRef<SContextMenu>();

        for (auto& t : m_tabs) {
            std::string label = t->getTitle();
            if (t == m_activeTab) {
                label = "[*] " + label;
            }
            menu->addItem(label, [this, t]() {
                setActiveTab(t);
                scrollToTab(t);
            });
        }

        auto geo = m_overflowButton->getGeometry();
        glm::vec2 popupPos = geo.absolutePosition() + glm::vec2(0.0f, geo.size().y);
        menu->show(popupPos);
    }

    void SDockingTabWell::closeTab(Ref<SDockTab> tab) {
        if (!tab || tab->isPinned()) return;

        if (m_dockNode) {
            m_dockNode->removeTab(tab);
        } else {
            removeTab(tab);
        }
    }

    void SDockingTabWell::closeAllTabs() {
        auto tabsCopy = m_tabs;
        for (auto& t : tabsCopy) {
            if (!t->isPinned()) {
                closeTab(t);
            }
        }
    }

    void SDockingTabWell::closeOtherTabs(Ref<SDockTab> keepTab) {
        if (!keepTab) return;

        auto tabsCopy = m_tabs;
        for (auto& t : tabsCopy) {
            if (t != keepTab && !t->isPinned()) {
                closeTab(t);
            }
        }
    }

    void SDockingTabWell::closeTabsToTheRight(Ref<SDockTab> pivotTab) {
        if (!pivotTab) return;

        int pivotIdx = getTabIndex(pivotTab);
        if (pivotIdx < 0) return;

        auto tabsCopy = m_tabs;
        for (size_t i = pivotIdx + 1; i < tabsCopy.size(); ++i) {
            if (!tabsCopy[i]->isPinned()) {
                closeTab(tabsCopy[i]);
            }
        }
    }

    void SDockingTabWell::tearOffTab(Ref<SDockTab> tab) {
        if (!tab || tab->isPinned()) return;

        if (m_onTearOff) {
            m_onTearOff(tab);
        } else if (m_dockNode) {
            m_dockNode->tearOffTab(tab);
        }
    }

} // namespace Engivix::UI
