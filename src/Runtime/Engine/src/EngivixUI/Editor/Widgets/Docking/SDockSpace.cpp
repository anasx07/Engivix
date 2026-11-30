#include "SDockSpace.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#include "SFloatingDockPanel.h"
#include "FDockTabDragDropOp.h"

namespace Engivix::UI {

    SDockSpace::SDockSpace() {
    }

    void SDockSpace::construct() {
        m_rootNode = SNew(SDockNode);
        m_rootNode->setDockStyle(m_style);
        m_rootNode->setDockHost(m_dockHost);
        setContent(m_rootNode);
    }

    void SDockSpace::dockTab(Ref<SDockTab> tab) {
        if (m_rootNode) {
            m_rootNode->addTab(tab);
        }
    }

    void SDockSpace::clearLayout() {
        // Re-create root node
        m_rootNode = SNew(SDockNode);
        m_rootNode->setDockStyle(m_style);
        m_rootNode->setDockHost(m_dockHost);
        setContent(m_rootNode);
    }

    void SDockSpace::setDockHost(IDockSystemHost* host) {
        m_dockHost = host;
        if (m_rootNode) {
            m_rootNode->setDockHost(host);
        }
    }

    void SDockSpace::setDockStyle(const FDockStyle& style) {
        m_style = style;
        if (m_rootNode) {
            m_rootNode->setDockStyle(style);
        }
    }

    bool SDockSpace::canAcceptDrop(const FDragDropEvent& event) const {
        if (!event.operation) return false;
        
        // Only accept dock tab drag operations
        return FDockTabDragDropOp::IsDockTabDrag(event.operation);
    }

    void SDockSpace::onDragEnter(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return;
        
        // If root node exists, forward to root node
        if (m_rootNode) {
            m_rootNode->onDragEnter(event);
        }
    }

    void SDockSpace::onDragOver(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return;
        
        // If root node exists, forward to root node
        if (m_rootNode) {
            m_rootNode->onDragOver(event);
        }
    }

    void SDockSpace::onDragLeave() {
        // If root node exists, forward to root node
        if (m_rootNode) {
            m_rootNode->onDragLeave();
        }
    }

    bool SDockSpace::onDrop(const FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return false;
        
        // If root node exists, forward to root node
        if (m_rootNode) {
            return m_rootNode->onDrop(event);
        }
        
        return false;
    }

    nlohmann::json SDockSpace::saveLayout() const {
        if (!m_rootNode) return nlohmann::json::object();
        return m_rootNode->saveState();
    }

    void SDockSpace::loadLayout(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& tabSpawner) {
        if (!j.is_object()) return;
        
        clearLayout();
        if (m_rootNode) {
            m_rootNode->loadState(j, tabSpawner);
        }
    }

    // --- FDockingLayout ---

    nlohmann::json FDockingLayout::Save(Ref<SDockSpace> mainSpace) {
        nlohmann::json j;
        
        // 1. Save Main Dock Space
        if (mainSpace) {
            j["main"] = mainSpace->saveLayout();
        }

        // 2. Save Floating Windows
        nlohmann::json floating = nlohmann::json::array();
        auto& windows = UIApplication::get().getWindows();
        
        for (auto& windowWidget : windows) {
            auto window = dynamic_pointer_cast<SWindow>(windowWidget);
            if (!window) continue;

            auto content = window->getContent();
            auto floatPanel = dynamic_pointer_cast<SFloatingDockPanel>(content);
            if (!floatPanel) continue;

            nlohmann::json winJson;
            winJson["pos"] = { window->getPosition().x, window->getPosition().y };
            winJson["size"] = { window->computeDesiredSize().x, window->computeDesiredSize().y };
            winJson["dock"] = floatPanel->saveState();
            floating.push_back(winJson);
        }
        
        j["floating"] = floating;
        return j;
    }

    void FDockingLayout::Load(Ref<SDockSpace> mainSpace, const nlohmann::json& j, FTabSpawner spawner) {
        if (!j.is_object()) return;

        // 1. Load Main Dock Space
        if (mainSpace && j.contains("main")) {
            mainSpace->loadLayout(j["main"], spawner);
        }

        // 2. Load Floating Windows
        if (j.contains("floating") && j["floating"].is_array()) {
            // Note: In a real app, we might want to close existing floating windows first
            for (const auto& winJson : j["floating"]) {
                auto window = SNew(SWindow);
                
                if (winJson.contains("pos")) {
                    window->position({ winJson["pos"][0], winJson["pos"][1] });
                }
                if (winJson.contains("size")) {
                    window->size({ winJson["size"][0], winJson["size"][1] });
                }

                auto floatPanel = SNew(SFloatingDockPanel);
                if (mainSpace) {
                    floatPanel->setDockHost(mainSpace->getDockHost());
                    floatPanel->setDockStyle(mainSpace->getDockStyle());
                }
                floatPanel->construct();
                if (winJson.contains("dock")) {
                    floatPanel->loadState(winJson["dock"], spawner);
                }
                
                floatPanel->setHostWindow(window); // CRITICAL: Link window for closing
                window->content(floatPanel);
                UIApplication::get().addWindow(window);
            }
        }
    }

}




