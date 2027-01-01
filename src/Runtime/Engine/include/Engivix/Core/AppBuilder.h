#pragma once
#include <vector>
#include <memory>
#include <string>
#include <functional>
#include "Engivix/Core/Service.h"
#include "Engivix/Scene/Scene.h"

namespace Engivix {

    class IAppModule;

    class AppBuilder {
    public:
        AppBuilder() : m_Scene(std::make_shared<Scene>()) {}
        explicit AppBuilder(std::shared_ptr<Scene> scene) : m_Scene(std::move(scene)) {}
        ~AppBuilder() = default;

        // Register a plugin
        AppBuilder& AddPlugin(std::shared_ptr<IAppModule> plugin);

        // Register a Bevy-style typed Read/Write system directly on the unified Scene DAG scheduler.
        template<typename Reads, typename Writes, typename Func>
        AppBuilder& AddTypedSystem(const std::string& name, Func&& work) {
            if (m_Scene) {
                m_Scene->AddTypedSystem<Reads, Writes>(std::forward<Func>(work)).Named(name);
            }
            return *this;
        }

        // Legacy untyped system registration routed through the unified Scene DAG scheduler.
        AppBuilder& AddSystem(const std::string& name, std::function<void()> work) {
            if (m_Scene) {
                m_Scene->AddTypedSystem<Read<>, Write<>>(std::move(work)).Named(name);
            }
            return *this;
        }

        std::shared_ptr<Scene> GetScene() const { return m_Scene; }

        void RunSystems(float deltaTime = 0.0f) {
            if (m_Scene) {
                m_Scene->UpdateRuntime(deltaTime);
            }
        }

    private:
        std::vector<std::shared_ptr<IAppModule>> m_Plugins;
        std::shared_ptr<Scene> m_Scene;
    };

} // namespace Engivix
