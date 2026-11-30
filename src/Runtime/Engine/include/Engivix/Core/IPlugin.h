#pragma once
#include "Engivix/Core/AppBuilder.h"

namespace Engivix {

    class IAppModule {
    public:
        virtual ~IAppModule() = default;
        virtual void Build(AppBuilder& app) = 0;
    };

    // Inline implementation of AddPlugin to resolve circular dependencies
    inline AppBuilder& AppBuilder::AddPlugin(std::shared_ptr<IAppModule> plugin) {
        if (plugin) {
            m_Plugins.push_back(plugin);
            plugin->Build(*this);
        }
        return *this;
    }

} // namespace Engivix
