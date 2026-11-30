#include "SFloatingDockPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#ifdef _WIN32
#include <windows.h>
#endif

namespace Engivix::UI {

SFloatingDockPanel::SFloatingDockPanel() {
}

Ref<SFloatingDockPanel> SFloatingDockPanel::Create(Ref<SDockTab> tab) {
    auto panel = CreateRef<SFloatingDockPanel>();
    panel->construct();
    if (tab) {
        panel->addTab(tab);
    }
    return panel;
}

Ref<SFloatingDockPanel> SFloatingDockPanel::Create(std::vector<Ref<SDockTab>> tabs) {
    auto panel = CreateRef<SFloatingDockPanel>();
    panel->construct();
    for (auto& tab : tabs) {
        panel->addTab(tab);
    }
    return panel;
}

void SFloatingDockPanel::construct() {
    m_dockNode = SNew(SDockNode);
    m_dockNode->setDockStyle(m_style);
    m_dockNode->setDockHost(m_dockHost);
    m_dockNode->construct();
    
    setContent(m_dockNode);
}

void SFloatingDockPanel::addTab(Ref<SDockTab> tab) {
    if (m_dockNode) {
        m_dockNode->addTab(tab);
    }
}

void SFloatingDockPanel::removeTab(Ref<SDockTab> tab) {
    if (m_dockNode) {
        m_dockNode->removeTab(tab);
    }
}

const std::vector<Ref<SDockTab>>& SFloatingDockPanel::getTabs() const {
    static std::vector<Ref<SDockTab>> emptyTabs;
    if (!m_dockNode) {
        return emptyTabs;
    }
    return m_dockNode->getTabs();
}

bool SFloatingDockPanel::isEmpty() const {
    if (!m_dockNode) {
        return true;
    }
    return m_dockNode->getTabs().empty();
}

void SFloatingDockPanel::dockTo(Ref<SDockNode> targetNode, EDockSplit splitDir) {
    if (!targetNode || !m_dockNode) {
        return;
    }
    
    // Get all tabs from the floating panel
    auto tabs = getTabs();
    if (tabs.empty()) {
        close();
        return;
    }
    
    if (splitDir != EDockSplit::None) {
        // Remove from current
        for (auto& tab : tabs) {
            m_dockNode->removeTab(tab);
        }
        
        // Split targetNode in the given direction and place the first tab in the new split
        targetNode->split(splitDir, m_style.initialSplitRatio, tabs[0]);
        
        // Find the newly created leaf child node where tabs[0] was put
        bool newInA = (splitDir == EDockSplit::Left || splitDir == EDockSplit::Top);
        Ref<SDockNode> newLeafNode = newInA ? targetNode->getChildA() : targetNode->getChildB();
        
        // Add the rest of the tabs to that same new leaf node
        if (newLeafNode) {
            for (size_t i = 1; i < tabs.size(); ++i) {
                newLeafNode->addTab(tabs[i]);
            }
        }
    } else {
        // Stacking dock (re-dock back as tabs)
        for (auto& tab : tabs) {
            m_dockNode->removeTab(tab);
            targetNode->addTab(tab);
        }
    }
    
    // Close the floating panel
    close();
}

void SFloatingDockPanel::close() {
    if (m_window) {
        m_window->close();
    }
}

nlohmann::json SFloatingDockPanel::saveState() const {
    if (!m_dockNode) return nlohmann::json::object();
    return m_dockNode->saveState();
}

void SFloatingDockPanel::loadState(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& tabSpawner) {
    if (!m_dockNode) {
        construct();
    }
    m_dockNode->loadState(j, tabSpawner);
}

void SFloatingDockPanel::setDockHost(IDockSystemHost* host) {
    m_dockHost = host;
    if (m_dockNode) m_dockNode->setDockHost(host);
}

void SFloatingDockPanel::setDockStyle(const FDockStyle& style) {
    m_style = style;
    if (m_dockNode) m_dockNode->setDockStyle(style);
}

void SFloatingDockPanel::setHostWindow(Ref<SWindow> window) {
    m_window = window;
    if (window) {
        WeakRef<SWindow> weakWin = window;
        WeakRef<SFloatingDockPanel> weakSelf = AsShared<SFloatingDockPanel>();
        
        window->onCloseRequested([weakSelf]() {
            auto self = weakSelf.lock();
            if (!self) return true;

            bool hasUnsaved = false;
            std::string unsavedTabsList = "";
            for (const auto& tab : self->getTabs()) {
                if (tab) {
                    std::string title = tab->getTitle();
                    if (!title.empty() && title.back() == '*') {
                        hasUnsaved = true;
                        if (!unsavedTabsList.empty()) {
                            unsavedTabsList += ", ";
                        }
                        unsavedTabsList += title.substr(0, title.size() - 1);
                    }
                }
            }

            if (hasUnsaved) {
#ifdef _WIN32
                std::string message = "Save changes to the following modified assets before closing?\n\n" + unsavedTabsList;
                int result = MessageBoxA(NULL, message.c_str(), "Unsaved Changes", MB_YESNOCANCEL | MB_ICONQUESTION);
                if (result == IDYES) {
                    UILogger::info("User clicked YES to save modified assets: {}", unsavedTabsList);
                    return true;
                } else if (result == IDNO) {
                    UILogger::info("User clicked NO to discard changes for assets: {}", unsavedTabsList);
                    return true;
                } else {
                    return false; // Cancel close
                }
#else
                return true;
#endif
            }

            return true;
        });

        // Track the currently hovered dock node and its split direction across callbacks
        auto currentlyHoveredNode = std::make_shared<WeakRef<SDockNode>>();
        auto currentHoverSplit = std::make_shared<EDockSplit>(EDockSplit::None);

        window->setOnDrag([currentlyHoveredNode, currentHoverSplit, weakWin](const glm::vec2& mousePos) {
            auto window = weakWin.lock();
            if (!window) return;

            Ref<SWidget> hitWidget = nullptr;
            const auto& windows = UIApplication::get().getWindows();
            for (size_t i = windows.size(); i > 0; --i) {
                const auto& win = windows[i - 1];
                if (win && win != window) {
                    hitWidget = win->hitTestChildren(mousePos);
                    if (hitWidget) break;
                }
            }

            if (!hitWidget) {
                auto rootWidget = UIApplication::get().getRootWidget();
                if (rootWidget) {
                    hitWidget = rootWidget->hitTestChildren(mousePos);
                }
            }

            Ref<SDockNode> targetDockNode = nullptr;
            auto current = hitWidget;
            while (current) {
                targetDockNode = dynamic_pointer_cast<SDockNode>(current);
                if (targetDockNode) {
                    break;
                }
                current = current->getParent();
            }

            Ref<SDockNode> finalTarget = nullptr;
            EDockSplit hoverSplit = EDockSplit::None;

            if (targetDockNode) {
                if (targetDockNode->isPointOverTabBar(mousePos)) {
                    finalTarget = targetDockNode;
                    hoverSplit = EDockSplit::None;
                } else {
                    EDockSplit edgeSplit = targetDockNode->getSplitDirection(mousePos);
                    if (edgeSplit != EDockSplit::None) {
                        finalTarget = targetDockNode;
                        hoverSplit = edgeSplit;
                    }
                }
            }

            auto prevNode = currentlyHoveredNode->lock();
            if (prevNode != finalTarget || *currentHoverSplit != hoverSplit) {
                if (prevNode) {
                    prevNode->setHoveredForDocking(false, EDockSplit::None);
                }
                if (finalTarget) {
                    finalTarget->setHoveredForDocking(true, hoverSplit);
                }
                *currentlyHoveredNode = finalTarget;
                *currentHoverSplit = hoverSplit;
            }
        });
        
        window->setOnDragEnd([weakWin, weakSelf, currentlyHoveredNode, currentHoverSplit]() {
            auto window = weakWin.lock();
            auto self = weakSelf.lock();
            if (!window || !self) return;

            // Clear any active docking preview highlight
            auto prevNode = currentlyHoveredNode->lock();
            if (prevNode) {
                prevNode->setHoveredForDocking(false, EDockSplit::None);
                currentlyHoveredNode->reset();
                *currentHoverSplit = EDockSplit::None;
            }

            auto* inputRouter = UIApplication::get().getInputRouter();
            if (inputRouter) {
                glm::vec2 mousePos = inputRouter->getLastMousePosition();

                Ref<SWidget> hitWidget = nullptr;
                const auto& windows = UIApplication::get().getWindows();
                for (size_t i = windows.size(); i > 0; --i) {
                    const auto& win = windows[i - 1];
                    if (win && win != window) {
                        hitWidget = win->hitTestChildren(mousePos);
                        if (hitWidget) break;
                    }
                }

                if (!hitWidget) {
                    auto rootWidget = UIApplication::get().getRootWidget();
                    if (rootWidget) {
                        hitWidget = rootWidget->hitTestChildren(mousePos);
                    }
                }

                Ref<SDockNode> targetDockNode = nullptr;
                auto current = hitWidget;
                while (current) {
                    targetDockNode = dynamic_pointer_cast<SDockNode>(current);
                    if (targetDockNode) {
                        break;
                    }
                    current = current->getParent();
                }

                if (targetDockNode) {
                    if (targetDockNode->isPointOverTabBar(mousePos)) {
                        self->dockTo(targetDockNode, EDockSplit::None);
                    } else {
                        EDockSplit finalSplit = targetDockNode->getSplitDirection(mousePos);
                        if (finalSplit != EDockSplit::None) {
                            self->dockTo(targetDockNode, finalSplit);
                        }
                    }
                }
            }
        });
    }
}

} // namespace Engivix::UI

