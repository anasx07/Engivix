#include "HotReload.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include <iostream>
#include <typeinfo>

namespace Engivix::UI {

UIHotReloadSystem& UIHotReloadSystem::Get() {
    static UIHotReloadSystem instance;
    return instance;
}

void UIHotReloadSystem::RegisterInternal(Ref<SWidget> widget, std::string id, std::function<Ref<SWidget>()> factory) {
    if (!widget) return;

    WidgetMetadata meta;
    meta.typeName = typeid(*widget).name();
    meta.widgetId = std::move(id);
    meta.rebuildFn = std::move(factory);
    meta.instance = widget;

    m_widgets[widget.get()] = std::move(meta);
}

void UIHotReloadSystem::MarkTypeModified(const std::string& typeName) {
    m_modifiedTypes[typeName] = true;
}

bool UIHotReloadSystem::wasTypeModified(const std::string& typeName) {
    auto it = m_modifiedTypes.find(typeName);
    return it != m_modifiedTypes.end() && it->second;
}

void UIHotReloadSystem::ReloadChangedWidgets() {
    std::vector<void*> toRemove;
    std::unordered_map<void*, WidgetMetadata> toAdd;

    for (auto& [ptr, meta] : m_widgets) {
        auto oldWidget = meta.instance.lock();
        if (!oldWidget) {
            toRemove.push_back(ptr);
            continue;
        }

        if (wasTypeModified(meta.typeName)) {
            ENG_CORE_INFO("[HotReload] Rebuilding widget {} of type {}", meta.widgetId, meta.typeName);
            
            auto newWidget = meta.rebuildFn();
            if (newWidget) {
                replaceInPlace(oldWidget, newWidget);
                
                // Track the new instance
                WidgetMetadata newMeta = meta;
                newMeta.instance = newWidget;
                
                toRemove.push_back(ptr);
                toAdd[newWidget.get()] = std::move(newMeta);
            }
        }
    }

    // Cleanup
    for (void* p : toRemove) m_widgets.erase(p);
    for (auto& [p, m] : toAdd) m_widgets[p] = std::move(m);
    
    m_modifiedTypes.clear();
}

void UIHotReloadSystem::replaceInPlace(Ref<SWidget> oldWidget, Ref<SWidget> newWidget) {
    if (!oldWidget || !newWidget) return;

    auto parent = oldWidget->getParent();
    if (!parent) {
        ENG_CORE_ERROR("[HotReload] Error: Cannot replace root widget in-place (no parent)");
        return;
    }

    // Check SPanel
    if (auto panel = dynamic_pointer_cast<SPanel>(parent)) {
        panel->replaceChild(oldWidget, newWidget);
        return;
    }

    // Check SCompoundWidget
    if (auto compound = dynamic_pointer_cast<SCompoundWidget>(parent)) {
        compound->replaceChild(oldWidget, newWidget);
        return;
    }

    ENG_CORE_ERROR("[HotReload] Error: Parent type does not support replaceChild");
}

} // namespace Engivix::UI




