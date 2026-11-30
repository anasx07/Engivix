#pragma once

#include "Engivix/Core.h"

#include <string>
#include <unordered_map>
#include <functional>
#include <memory>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix::UI {

/**
 * @brief UIHotReloadSystem - Manages runtime replacement of C++ widgets.
 */
class ENG_UI_CORE_API UIHotReloadSystem {
public:
    static UIHotReloadSystem& Get();

    /**
     * @brief Register a widget for hot reload tracking.
     * @param widget The widget instance.
     * @param id A unique identifier for this widget instance in the UI.
     * @param factory A function that creates a new instance of the widget.
     */
    void RegisterInternal(Ref<SWidget> widget, std::string id, std::function<Ref<SWidget>()> factory);

    /**
     * @brief Template helper for registration.
     */
    template<typename T>
    void Register(std::shared_ptr<T> widget, std::string id) {
        RegisterInternal(widget, std::move(id), []() {
            return std::make_shared<T>();
        });
    }

    /**
     * @brief Call when the DLL is reloaded to rebuild changed widgets.
     */
    void ReloadChangedWidgets();

    /**
     * @brief Mark a type as modified (simulated for now, would come from engine).
     */
    void MarkTypeModified(const std::string& typeName);

private:
    UIHotReloadSystem() = default;

    struct WidgetMetadata {
        std::string typeName;
        std::string widgetId;
        std::function<Ref<SWidget>()> rebuildFn;
        WeakRef<SWidget> instance;
    };

    std::unordered_map<void*, WidgetMetadata> m_widgets;
    std::unordered_map<std::string, bool> m_modifiedTypes;

    bool wasTypeModified(const std::string& typeName);
    void replaceInPlace(Ref<SWidget> oldWidget, Ref<SWidget> newWidget);
};

// Convenience macro 
// Note: In a real hot reload system, we'd use __FILE__ and __LINE__ to help uniqueness
#define ENG_UI_HOT_RELOADABLE(widget, id) \
    ::Engivix::UI::UIHotReloadSystem::Get().Register(widget, id)

} // namespace Engivix::UI




