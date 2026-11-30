#pragma once

#include "Engivix/Core.h"
#include "IDetailCustomization.h"
#include <string>
#include <functional>
#include <vector>

namespace Engivix {

    struct DetailCustomizationEntry {
        std::string ComponentName;
        std::function<bool(Entity)> HasComponent;
        std::function<std::shared_ptr<IDetailCustomization>()> Factory;
    };

    class ENG_EDITOR_CORE_API DetailCustomizationRegistry {
    public:
        // Register a customization for a specific component type
        template<typename TCustomization, typename TComponent>
        static void RegisterCustomization(const std::string& name) {
            AddEntry({
                name,
                [](Entity e) { return e.HasComponent<TComponent>(); },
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
