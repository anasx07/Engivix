#pragma once

#include "Engivix/Core.h"
#include "IDetailCustomization.h"
#include <string>
#include <functional>
#include <vector>
#include <typeinfo>
#include <type_traits>

namespace Engivix {

    struct TransformComponent;
    struct TagComponent;

    struct DetailCustomizationEntry {
        std::string ComponentName;
        size_t ComponentTypeHash = 0;
        std::function<bool(Entity)> HasComponent;
        std::function<void(Entity)> RemoveComponent;
        std::function<std::shared_ptr<IDetailCustomization>()> Factory;
    };

    class ENG_EDITOR_CORE_API DetailCustomizationRegistry {
    public:
        // Register a customization for a specific component type
        template<typename TCustomization, typename TComponent>
        static void RegisterCustomization(const std::string& name) {
            std::function<void(Entity)> remover;
            if constexpr (!std::is_same_v<TComponent, TransformComponent> &&
                          !std::is_same_v<TComponent, TagComponent>) {
                remover = [](Entity e) {
                    if (e.HasComponent<TComponent>()) {
                        e.RemoveComponent<TComponent>();
                    }
                };
            }
            AddEntry({
                name,
                typeid(TComponent).hash_code(),
                [](Entity e) { return e.HasComponent<TComponent>(); },
                std::move(remover),
                []() { return std::make_shared<TCustomization>(); }
            });
        }

        static void AddEntry(DetailCustomizationEntry entry);
        static const std::vector<DetailCustomizationEntry>& GetEntries();
        
        static void InitDefaultCustomizations();

    private:
        static std::vector<DetailCustomizationEntry> s_Entries;
    };

}
