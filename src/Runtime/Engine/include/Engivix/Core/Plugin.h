#pragma once
#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <memory>
#include <map>

namespace Engivix {

    struct PluginVersion {
        uint32_t Major = 1;
        uint32_t Minor = 0;
        uint32_t Patch = 0;
    };

    enum class PluginType : uint8_t {
        Unknown = 0,
        Script,
        Physics,
        Render,
        Tool,
        Count
    };

    // ────── Base Plugin Interface ──────

    class IPlugin {
    public:
        virtual ~IPlugin() = default;

        virtual const char* GetName() const = 0;
        virtual PluginVersion GetVersion() const { return { 1, 0, 0 }; }
        virtual PluginType GetType() const = 0;
        virtual bool Initialize() = 0;
        virtual void Shutdown() = 0;
        virtual void Update(float /*deltaTime*/) {}
    };

    // ────── Specialized Plugin Interfaces ──────

    class IScriptBackend; // forward from Scripting/Abstraction/

    class ENGIVIX_API IScriptPlugin : public IPlugin {
    public:
        PluginType GetType() const final { return PluginType::Script; }
        virtual IScriptBackend* GetBackend() = 0;
    };

    class ENGIVIX_API IPhysicsPlugin : public IPlugin {
    public:
        PluginType GetType() const final { return PluginType::Physics; }
        // Future: GetWorld(), etc.
    };

    class ENGIVIX_API IToolPlugin : public IPlugin {
    public:
        PluginType GetType() const final { return PluginType::Tool; }
        // Editor tools register here: material editor, blueprint editor, terrain, etc.
        virtual void OnEditorInit(class EditorUI* /*editor*/) {}
        virtual void OnEditorShutdown() {}
    };

    // ────── DLL Export Convention ──────
    // Every plugin DLL must export these:
    //   extern "C" ENGIVIX_API uint32_t GetPluginABIVersion();
    //   extern "C" ENGIVIX_API IPlugin* CreatePlugin();
    //   extern "C" ENGIVIX_API void DestroyPlugin(IPlugin*);
    // ──────

    #define ENGIVIX_ABI_VERSION 1

    using CreatePluginFn = IPlugin*(*)();
    using DestroyPluginFn = void(*)(IPlugin*);

    // ────── Plugin Manager ──────

    class ENGIVIX_API PluginManager {
    public:
        PluginManager() = default;
        static PluginManager& Get();

        // Register a built-in (statically linked) plugin.
        // Returns false if a plugin with the same name is already registered.
        bool RegisterBuiltin(std::unique_ptr<IPlugin> plugin);

        // Load all .dll/.so plugins from a directory.
        // Each DLL must export CreatePlugin / DestroyPlugin.
        size_t LoadPluginsFrom(const std::string& directoryPath);

        // Unload a plugin by name. Built-in plugins are not unloaded (no-op).
        bool UnloadPlugin(const std::string& name);

        // Get all plugins of a given type (uses virtual GetType()).
        template<typename T>
        std::vector<T*> GetPluginsOfType() {
            std::vector<T*> result;
            for (auto it = m_Registry.begin(); it != m_Registry.end(); ++it) {
                auto* p = dynamic_cast<T*>(it->second.Plugin.get());
                if (p) result.push_back(p);
            }
            return result;
        }

        template<PluginType PT>
        std::vector<IPlugin*> GetPlugins() {
            std::vector<IPlugin*> result;
            for (auto it = m_Registry.begin(); it != m_Registry.end(); ++it) {
                if (it->second.Plugin->GetType() == PT) {
                    result.push_back(it->second.Plugin.get());
                }
            }
            return result;
        }

        IPlugin* FindPlugin(const std::string& name);

        void ShutdownAll();

        bool IsLoaded(const std::string& name) const;
        const std::vector<std::string>& GetLoadOrder() const { return m_LoadOrder; }

    private:
        struct PluginEntry {
            std::shared_ptr<IPlugin> Plugin;
            std::shared_ptr<class DynamicLibrary> Library; // Null for built-in
        };

        std::map<std::string, PluginEntry> m_Registry;
        std::vector<std::string> m_LoadOrder;
    };

    // ────── Convenience macro ──────

    #define ENG_DECLARE_PLUGIN_TYPE(TYPE) \
        Engivix::PluginType GetType() const override { return Engivix::PluginType::TYPE; }

}
