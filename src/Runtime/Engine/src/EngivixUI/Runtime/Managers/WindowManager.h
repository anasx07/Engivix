#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "Managers/PopupManager.h"
#include <vector>
#include <memory>
#include <glm/glm.hpp>

namespace Engivix::UI {

class ENG_UI_CORE_API FWindowManager {
public:
    FWindowManager() = default;
    
    // --- Window Management ---
    
    // Set the main application root (background/desktop)
    void setRootWidget(Ref<SWidget> root) { m_rootWidget = root; }
    Ref<SWidget> getRootWidget() const { return m_rootWidget; }
    
    // Add a top-level window (dialogs, windows)
    void addWindow(Ref<SWidget> window);
    void removeWindow(Ref<SWidget> window);
    void bringToFront(Ref<SWidget> window);
    
    const std::vector<Ref<SWidget>>& getWindows() const { return m_windows; }
    
    // --- Layout & Logic ---
    
    void tick(float deltaTime);
    void arrange(const glm::vec2& screenSize, float scaleFactor = 1.0f);

    //=========================================================================
    // Root Fix: Global Animation Awareness
    //=========================================================================
    // Returns true if any managed widget (root or windows) requires ticking.
    // Facilitates "Game-Loop style" rendering when animations are active.
    //=========================================================================
    bool needsTick() const;
    
    // --- Hit Testing ---
    
    // Returns the deepest widget at the given position, 
    // respecting Z-order (Popups > Active Drag > Windows > Root)
    Ref<SWidget> hitTest(const glm::vec2& screenPos);
    
private:
    Ref<SWidget> m_rootWidget;
    std::vector<Ref<SWidget>> m_windows;
    
    // Helpers
    void tickWidget(Ref<SWidget> widget, float deltaTime);
    Ref<SWidget> hitTestWidget(Ref<SWidget> widget, const glm::vec2& pos);
};

} // namespace Engivix::UI




