#include "Engivix/Core/Plugin.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/DynamicLibrary.h"
#include <filesystem>

namespace Engivix {

    PluginManager& PluginManager::Get() {
        static PluginManager s_Instance;
        return s_Instance;
    }

    bool PluginManager::RegisterBuiltin(std::unique_ptr<IPlugin> plugin) {
        if (!plugin) return false;
        const std::string name = plugin->GetName();
        if (m_Registry.find(name) != m_Registry.end()) {
            ENG_CORE_WARN("PluginManager: Plugin '{}' already registered, skipping.", name);
            return false;
        }
        ENG_CORE_INFO("PluginManager: Registered built-in plugin '{}' (type={})",
            name, (int)plugin->GetType());

        if (!plugin->Initialize()) {
            ENG_CORE_ERROR("PluginManager: Plugin '{}' failed to initialize.", name);
            return false;
        }

        PluginEntry entry;
        entry.Plugin = std::shared_ptr<IPlugin>(std::move(plugin));
        m_Registry[name] = std::move(entry);
        m_LoadOrder.push_back(name);
        return true;
    }

    size_t PluginManager::LoadPluginsFrom(const std::string& directoryPath) {
        std::error_code ec;
        if (!std::filesystem::exists(directoryPath, ec) || ec) return 0;

        size_t loaded = 0;
        for (const auto& dirEntry : std::filesystem::directory_iterator(directoryPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (ec) break;
            if (!dirEntry.is_regular_file(ec) || ec) { ec.clear(); continue; }
            auto ext = dirEntry.path().extension().string();
#ifdef ENG_PLATFORM_WINDOWS
            if (ext != ".dll") continue;
#else
            if (ext != ".so") continue;
#endif

            auto lib = std::make_shared<DynamicLibrary>();
            if (!lib->Load(dirEntry.path().string())) {
                ENG_CORE_WARN("PluginManager: Failed to load '{}'", dirEntry.path().string());
                continue;
            }

            using GetABIVersionFn = uint32_t();
            auto getABIVersion = lib->GetSymbol<GetABIVersionFn>("GetPluginABIVersion");
            if (!getABIVersion) {
                ENG_CORE_ERROR("PluginManager: '{}' rejected - missing GetPluginABIVersion export (ABI mismatch)",
                    dirEntry.path().filename().string());
                continue;
            }
            uint32_t pluginABI = getABIVersion();
            if (pluginABI != ENGIVIX_ABI_VERSION) {
                ENG_CORE_ERROR("PluginManager: '{}' rejected - ABI version mismatch (Engine: {}, Plugin: {})",
                    dirEntry.path().filename().string(), ENGIVIX_ABI_VERSION, pluginABI);
                continue;
            }

            using CreateFnRaw = IPlugin*();
            auto createFn = lib->GetSymbol<CreateFnRaw>("CreatePlugin");
            if (!createFn) {
                ENG_CORE_WARN("PluginManager: '{}' missing CreatePlugin export",
                    dirEntry.path().filename().string());
                continue;
            }

            using DestroyFnRaw = void(IPlugin*);
            auto destroyFn = lib->GetSymbol<DestroyFnRaw>("DestroyPlugin");
            if (!destroyFn) {
                ENG_CORE_WARN("PluginManager: '{}' missing DestroyPlugin export",
                    dirEntry.path().filename().string());
                continue;
            }

            IPlugin* plugin = createFn();
            if (!plugin) {
                ENG_CORE_ERROR("PluginManager: CreatePlugin() returned null for '{}'",
                    dirEntry.path().filename().string());
                continue;
            }

            const std::string name = plugin->GetName();
            if (m_Registry.find(name) != m_Registry.end()) {
                ENG_CORE_WARN("PluginManager: Plugin '{}' already registered, skipping DLL '{}'.",
                    name, dirEntry.path().filename().string());
                destroyFn(plugin);
                continue;
            }

            if (!plugin->Initialize()) {
                ENG_CORE_ERROR("PluginManager: Plugin '{}' failed to initialize.", name);
                destroyFn(plugin);
                continue;
            }

            PluginEntry entry;
            // Capture `lib` by value so the DLL stays loaded until after destroyFn(p) finishes
            entry.Plugin = std::shared_ptr<IPlugin>(plugin, [destroyFn, lib](IPlugin* p) {
                if (p) destroyFn(p);
            });
            entry.Library = std::move(lib);
            m_Registry[name] = std::move(entry);
            m_LoadOrder.push_back(name);
 
            ENG_CORE_INFO("PluginManager: Loaded plugin '{}' from '{}' (type={})",
                name, dirEntry.path().filename().string(), (int)plugin->GetType());
            ++loaded;
        }
        return loaded;
    }

    bool PluginManager::UnloadPlugin(const std::string& name) {
        auto it = m_Registry.find(name);
        if (it == m_Registry.end()) return false;
 
        if (!it->second.Library) {
            ENG_CORE_INFO("PluginManager: Cannot unload built-in plugin '{}'.", name);
            return false;
        }
 
        it->second.Plugin->Shutdown();

        // Remove from load order
        auto loadIt = std::find(m_LoadOrder.begin(), m_LoadOrder.end(), name);
        if (loadIt != m_LoadOrder.end()) {
            m_LoadOrder.erase(loadIt);
        }

        m_Registry.erase(it);
        ENG_CORE_INFO("PluginManager: Unloaded plugin '{}'.", name);
        return true;
    }

    IPlugin* PluginManager::FindPlugin(const std::string& name) {
        auto it = m_Registry.find(name);
        return it != m_Registry.end() ? it->second.Plugin.get() : nullptr;
    }

    void PluginManager::ShutdownAll() {
        // 1. Shut down all plugins in reverse order of loading
        for (auto it = m_LoadOrder.rbegin(); it != m_LoadOrder.rend(); ++it) {
            auto regIt = m_Registry.find(*it);
            if (regIt != m_Registry.end() && regIt->second.Plugin) {
                regIt->second.Plugin->Shutdown();
            }
        }

        // 2. Shut down any remaining plugins not in load order
        for (auto& [name, entry] : m_Registry) {
            auto loadIt = std::find(m_LoadOrder.begin(), m_LoadOrder.end(), name);
            if (loadIt == m_LoadOrder.end() && entry.Plugin) {
                entry.Plugin->Shutdown();
            }
        }

        // 3. Destroy/unload dynamic libraries (DLLs) in reverse loading order to ensure dependent plugins unload first
        for (auto it = m_LoadOrder.rbegin(); it != m_LoadOrder.rend(); ++it) {
            m_Registry.erase(*it);
        }
        m_LoadOrder.clear();

        // 4. Clear registry completely
        m_Registry.clear();
    }

    bool PluginManager::IsLoaded(const std::string& name) const {
        return m_Registry.find(name) != m_Registry.end();
    }

}
