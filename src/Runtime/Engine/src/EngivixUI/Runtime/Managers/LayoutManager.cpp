#include "Managers/LayoutManager.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Geometry/YogaSolver.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "IWindowHost.h"
#include <algorithm>
#include <stack>
#include <set>
#include <vector>
#include <unordered_set>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

using namespace Engivix;

namespace Engivix::UI {

LayoutManager& LayoutManager::get() {
    static LayoutManager instance;
    return instance;
}

void LayoutManager::invalidateLayout(Ref<SWidget> widget) {
    if (!widget) return;
    std::lock_guard<std::mutex> lock(m_dirtyMutex);
    m_dirtySet.insert(widget);
}

void LayoutManager::processLayout() {
    std::set<WeakRef<SWidget>, SWidgetWeakLess> dirty;
    {
        std::lock_guard<std::mutex> lock(m_dirtyMutex);
        if (m_dirtySet.empty()) return;
        dirty = std::move(m_dirtySet);
        m_dirtySet.clear();
    }

    // Use a set to uniquely identify roots
    std::set<Ref<SWidget>> roots;
    std::vector<WeakRef<SWidget>> skippedWidgets;
    
    std::unordered_set<SWidget*> activeWindows;
    SWidget* appRootPtr = nullptr;
    bool hasApp = UIApplication::isSet();
    if (hasApp) {
        const auto& windows = UIApplication::get().getWindows();
        for (const auto& w : windows) {
            if (w) activeWindows.insert(w.get());
        }
        auto appRoot = UIApplication::get().getRootWidget();
        appRootPtr = appRoot.get();
    }

    // 1. Identify Roots (with Subtree Isolation support)
    for (auto& weakWidget : dirty) {
        auto widget = weakWidget.lock();
        if (!widget) continue;
        
        Ref<SWidget> root = widget;
        while (auto parent = root->getParent()) {
            if (parent->isLayoutIsolated()) {
                // Subtree Isolation: Only stop climbing if the isolated container
                // already has a valid, non-zero render geometry size.
                // If it hasn't been laid out yet, it must climb to the root window!
                if (parent->getGeometry().isRenderValid() && 
                    parent->getGeometry().size().x > 0.0f && 
                    parent->getGeometry().size().y > 0.0f) {
                    root = parent;
                    break;
                }
            }
            root = parent;
        }

        bool isKnownRoot = !hasApp ||
                           (appRootPtr && root.get() == appRootPtr) || 
                           (activeWindows.find(root.get()) != activeWindows.end()) ||
                           (root->isLayoutIsolated() && root->getGeometry().isRenderValid() && 
                            root->getGeometry().size().x > 0.0f && root->getGeometry().size().y > 0.0f);
        
        if (isKnownRoot) {
            roots.insert(root);
        } else {
            skippedWidgets.push_back(weakWidget);
        }
    }

    // 2. Process Roots
    for (const auto& root : roots) {
        if (!root) continue;
        
        // STEP 1: Linearize the tree (DFS) with cycle detection
        std::vector<Ref<SWidget>> linearTree;
        std::unordered_set<SWidget*> visited; 
        std::stack<Ref<SWidget>> stack;
        
        stack.push(root);
        while (!stack.empty()) {
            auto current = stack.top();
            stack.pop();
            
            if (!current || visited.count(current.get())) continue;
            visited.insert(current.get());
            
            linearTree.push_back(current);
            
            current->onVisitChildren([&](Ref<SWidget> child) {
                if (child && child->participatesInLayout()) {
                    stack.push(child);
                }
            });
        }
        
        // STEP 2: Bottom-Up Sizing with Change Detection
        for (auto it = linearTree.rbegin(); it != linearTree.rend(); ++it) {
            auto& widget = *it;
            if (!widget) continue;
            
            try {
                auto [size, changed] = widget->getDesiredSizeAndChanged();
            } catch (const std::exception& e) {
                UILogger::error("LayoutManager: Exception during computeDesiredSize: {}", e.what());
            } catch (...) {
                UILogger::error("LayoutManager: Unknown exception during computeDesiredSize");
            }
        }
        
        // STEP 3: Top-Down Arrangement
        // Never solve layout with zero dimensions - an unarranged widget must receive its size first!
        if (root->getGeometry().size().x > 0.0f && root->getGeometry().size().y > 0.0f) {
            try {
                YogaSolver::solve(root, root->getGeometry().size().x, root->getGeometry().size().y);
            } catch (const std::exception& e) {
                UILogger::error("LayoutManager: Exception during Yoga layout solve: {}", e.what());
            } catch (...) {
                UILogger::error("LayoutManager: Unknown exception during Yoga layout solve");
            }
        }
    }
    
    // 3. Restore skipped widgets
    if (!skippedWidgets.empty()) {
        std::lock_guard<std::mutex> lock(m_dirtyMutex);
        for (auto& sw : skippedWidgets) {
            if (!sw.expired()) {
                m_dirtySet.insert(sw);
            }
        }
    }

    m_currentVersion++;
}

} // namespace Engivix::UI




