#pragma once
#include <vector>
#include <memory>
#include <string>
#include <unordered_set>
#include <functional>
#include "Engivix/Core/Service.h"
#include "Engivix/Core/SystemGraph.h"

namespace Engivix {

    class IAppModule;

    class AppBuilder {
    public:
        AppBuilder() = default;
        ~AppBuilder() = default;

        // Register a plugin
        AppBuilder& AddPlugin(std::shared_ptr<IAppModule> plugin);

        // Add systems directly through the app builder
        AppBuilder& AddSystem(const std::string& name, std::unordered_set<std::string> reads, std::unordered_set<std::string> writes, std::function<void()> work) {
            m_SystemGraph.AddSystem(name, std::move(reads), std::move(writes), std::move(work));
            return *this;
        }

        SystemGraph& GetSystemGraph() { return m_SystemGraph; }

        void RunSystems() {
            m_SystemGraph.Execute();
        }

    private:
        std::vector<std::shared_ptr<IAppModule>> m_Plugins;
        SystemGraph m_SystemGraph;
    };

} // namespace Engivix
