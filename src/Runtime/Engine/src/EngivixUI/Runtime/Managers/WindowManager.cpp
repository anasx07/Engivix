#include "Managers/WindowManager.h"
#include "Managers/LayoutManager.h"
#include "LayoutResolver.h"
#include <algorithm>

namespace Engivix::UI {

void FWindowManager::addWindow(Ref<SWidget> window) {
    if (window) {
        m_windows.push_back(window);
    }
}

void FWindowManager::removeWindow(Ref<SWidget> window) {
    auto it = std::remove(m_windows.begin(), m_windows.end(), window);
    if (it != m_windows.end()) {
        m_windows.erase(it, m_windows.end());
    }
}

void FWindowManager::bringToFront(Ref<SWidget> window) {
    if (!window) return;
    auto it = std::find(m_windows.begin(), m_windows.end(), window);
    if (it != m_windows.end()) {
        m_windows.erase(it);
        m_windows.push_back(window);
    }
}

void FWindowManager::tick(float deltaTime) {
    if (m_rootWidget) {
        tickWidget(m_rootWidget, deltaTime);
    }

    // Iterate a snapshot because closing a dialog/window may call removeWindow() from inside onTick().
    auto windowsSnapshot = m_windows;
    for (auto& window : windowsSnapshot) {
        if (window) {
            tickWidget(window, deltaTime);
        }
    }
}

void FWindowManager::tickWidget(Ref<SWidget> widget, float deltaTime) {
    if (!widget || !widget->isVisible()) return;

    //=========================================================================
    // Performance Optimization - Skip ticking widgets with no active updates
    //=========================================================================
    // Only tick if the widget has:
    // - Active animations
    // - Active transitions
    // - Reactive bindings (enabled, visibility, etc.)
    // This reduces CPU overhead for static UI elements
    if (!widget->needsTick()) {
        return;
    }

    // Just call tick - widgets handle their own child ticking internally
    // DO NOT call onVisitChildren here, as it causes double-ticking and
    // iterator confusion between m_slots and m_children in SVerticalBox
    widget->tick(deltaTime);
}

void FWindowManager::arrange(const glm::vec2& screenSize, float scaleFactor) {
    // 1. Prepare Roots (Update their geometry to match available space)
    if (m_rootWidget) {
        Geometry rootGeo = m_rootWidget->getGeometry();
        if (rootGeo.size() != screenSize || !rootGeo.isRenderValid() || rootGeo.scale() != scaleFactor) {
            rootGeo.render.size = screenSize;
            rootGeo.render.absolutePosition = {0, 0};
            rootGeo.render.scale = scaleFactor;
            rootGeo.render.isValid = true;
            m_rootWidget->setGeometry(rootGeo);
            
            // Invalidate to ensure Yoga solve runs on the root with the new size
            m_rootWidget->invalidateLayout();
        }
    }

    for (auto& window : m_windows) {
        if (!window) continue;

        // Resolve window position/size using constraints or desired size
        auto result = LayoutResolver::resolve(
            window->getConstraints(), 
            screenSize, 
            window->getDesiredSize() * scaleFactor
        );

        Geometry geo = window->getGeometry();
        glm::vec2 newSize = result.isValid ? result.size : window->getDesiredSize() * scaleFactor;
        glm::vec2 newPos = result.isValid ? result.position : geo.absolutePosition();

        if (geo.size() != newSize || geo.absolutePosition() != newPos || !geo.isRenderValid() || geo.scale() != scaleFactor) {
            geo.render.size = newSize;
            geo.render.absolutePosition = newPos;
            geo.render.scale = scaleFactor;
            geo.render.isValid = true;
            window->setGeometry(geo);
            
            // Invalidate window to ensure its subtree is solved
            window->invalidateLayout();
        }
    }

    // 2. Global Yoga Layout Pass
    // This iterative pass now processes all dirtied roots using high-precision Flexbox logic.
    LayoutManager::get().processLayout();
}

Ref<SWidget> FWindowManager::hitTest(const glm::vec2& screenPos) {
    // 1. Check Popups (Global TopMost)
    Ref<SWidget> hit = PopupManager::get().hitTest(screenPos);
    if (hit) return hit;
    
    // 2. Check Windows (Reverse order = Top to Bottom)
    // Use index-based reverse iteration to avoid iterator invalidation
    for (size_t i = m_windows.size(); i > 0; --i) {
        const auto& window = m_windows[i - 1];
        if (window) {
            hit = hitTestWidget(window, screenPos);
            if (hit) return hit;
        }
    }
    
    // 3. Check Root
    if (m_rootWidget) {
        hit = hitTestWidget(m_rootWidget, screenPos);
        if (hit) return hit;
    }
    
    return nullptr;
}

Ref<SWidget> FWindowManager::hitTestWidget(Ref<SWidget> widget, const glm::vec2& pos) {
    if (!widget) return nullptr;
    return widget->hitTestChildren(pos);
}

bool FWindowManager::needsTick() const {
    if (m_rootWidget && m_rootWidget->needsTick()) return true;
    for (const auto& win : m_windows) {
        if (win && win->needsTick()) return true;
    }
    return false;
}

} // namespace Engivix::UI

