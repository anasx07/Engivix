#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "SDockNode.h"
#include <nlohmann/json.hpp>

namespace Engivix::UI {

class SWindow;

class ENG_UI_EDITOR_API SFloatingDockPanel : public SCompoundWidget {
public:
    SFloatingDockPanel();
    
    static Ref<SFloatingDockPanel> Create(Ref<SDockTab> tab);
    static Ref<SFloatingDockPanel> Create(std::vector<Ref<SDockTab>> tabs);
    
    void construct();
    
    // Get the dock node containing the tabs
    Ref<SDockNode> getDockNode() const { return m_dockNode; }
    
    // Add a tab to the floating panel
    void addTab(Ref<SDockTab> tab);
    
    // Remove a tab from the floating panel
    void removeTab(Ref<SDockTab> tab);
    
    // Get all tabs in the floating panel
    const std::vector<Ref<SDockTab>>& getTabs() const;
    
    // Check if the floating panel is empty
    bool isEmpty() const;
    
    // Dock the floating panel to another dock node
    void dockTo(Ref<SDockNode> targetNode, EDockSplit splitDir = EDockSplit::None);
    
    // Close the floating panel
    void close();

    void setHostWindow(Ref<SWindow> window);
    Ref<SWindow> getHostWindow() const { return m_window; }

    // --- Host and Style ---
    void setDockHost(IDockSystemHost* host);
    void setDockStyle(const FDockStyle& style);

    // --- Persistence ---
    nlohmann::json saveState() const;
    void loadState(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& tabSpawner);
    
private:
    Ref<SWindow> m_window;
    Ref<SDockNode> m_dockNode;
    IDockSystemHost* m_dockHost = nullptr;
    FDockStyle m_style;
};

} // namespace Engivix::UI




