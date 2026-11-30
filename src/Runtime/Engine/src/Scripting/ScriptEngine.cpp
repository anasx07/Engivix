#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/LuaScriptBackend.h"
#include "Engivix/Scripting/Abstraction/IScriptBackend.h"
#include "Engivix/Scripting/Cpp/CppScriptBackend.h"
#include "Engivix/Scripting/ScriptPlugin.h"
#include "Engivix/Scripting/BlueprintScriptBackend.h"
#include "Engivix/Core/Plugin.h"
#include "Engivix/Core/Log.h"
#include <mutex>

namespace Engivix {

    static std::recursive_mutex& GetScriptMutex() {
        static std::recursive_mutex s_ScriptMutex;
        return s_ScriptMutex;
    }

    static std::unordered_map<std::string, ScriptEngine::ScriptCreator>& GetScriptRegistry() {
        static std::unordered_map<std::string, ScriptEngine::ScriptCreator> s_ScriptRegistry;
        return s_ScriptRegistry;
    }

    static std::unordered_map<std::string, ScriptEngine::ScriptCreator>& GetBuiltinScriptRegistry() {
        static std::unordered_map<std::string, ScriptEngine::ScriptCreator> s_BuiltinScriptRegistry;
        return s_BuiltinScriptRegistry;
    }

    static std::vector<std::string>& GetAvailableScriptsList() {
        static std::vector<std::string> s_AvailableScripts;
        return s_AvailableScripts;
    }

    std::vector<DynamicLibrary> ScriptEngine::s_LoadedLibraries;

    static bool s_ScriptEngineInitialized = false;
    static std::vector<IScriptBackend*> s_Backends;
    static std::vector<std::unique_ptr<IScriptBackend>> s_CustomBackends;
    static std::unique_ptr<CppScriptBackend> s_CppBackend;
    static std::unique_ptr<LuaScriptBackend> s_LuaBackend;
    static std::unique_ptr<BlueprintScriptBackend> s_BlueprintBackend;

    void ScriptEngine::Init()
    {
        std::lock_guard lock(GetScriptMutex());
        s_ScriptEngineInitialized = true;
        
        // Restore statically registered built-in engine scripts if cleared by prior Shutdown
        auto& registry = GetScriptRegistry();
        auto& available = GetAvailableScriptsList();
        for (const auto& [name, creator] : GetBuiltinScriptRegistry()) {
            if (registry.find(name) == registry.end()) {
                registry[name] = creator;
                available.push_back(name);
            }
        }
        
        // Ensure static script backend instances are allocated
        if (!s_LuaBackend) {
            s_LuaBackend = std::make_unique<LuaScriptBackend>();
        }
        if (!s_CppBackend) {
            s_CppBackend = std::make_unique<CppScriptBackend>();
        }
        if (!s_BlueprintBackend) {
            s_BlueprintBackend = std::make_unique<BlueprintScriptBackend>();
        }

        s_Backends.clear();
        s_Backends.push_back(s_CppBackend.get());
        s_Backends.push_back(s_LuaBackend.get());
        s_Backends.push_back(s_BlueprintBackend.get());

        // Register built-in adapters with provider callbacks (no duplicate backend allocation)
        auto& pm = PluginManager::Get();
        if (pm.GetPluginsOfType<IScriptPlugin>().empty()) {
            pm.RegisterBuiltin(std::make_unique<ScriptPluginAdapter>(
                "CppScriptBackend",
                []() -> IScriptBackend* { return s_CppBackend.get(); }));

            pm.RegisterBuiltin(std::make_unique<ScriptPluginAdapter>(
                "LuaScriptBackend",
                []() -> IScriptBackend* { return s_LuaBackend.get(); }));

            pm.RegisterBuiltin(std::make_unique<ScriptPluginAdapter>(
                "BlueprintScriptBackend",
                []() -> IScriptBackend* { return s_BlueprintBackend.get(); }));
        }

        ENG_CORE_INFO("ScriptEngine Initialized with {} script backends.", s_Backends.size());
    }

    void ScriptEngine::Shutdown()
    {
        std::lock_guard lock(GetScriptMutex());
        s_ScriptEngineInitialized = false;
        s_Backends.clear();
        s_CustomBackends.clear();
        auto& registry = GetScriptRegistry();
        auto& available = GetAvailableScriptsList();
        const auto& builtins = GetBuiltinScriptRegistry();
        registry.clear();
        available.clear();
        for (const auto& [name, creator] : builtins) {
            registry[name] = creator;
            available.push_back(name);
        }
        s_LoadedLibraries.clear();

        s_CppBackend.reset();
        s_BlueprintBackend.reset();
        s_LuaBackend.reset();
        CloseGlobalLuaState();
    }

    // Internal helper — must be called with GetScriptMutex() held
    static IScriptBackend* FindBackendInternal(const std::string& scriptName)
    {
        for (auto* backend : s_Backends)
        {
            if (backend && backend->Supports(scriptName))
                return backend;
        }
        return nullptr;
    }

    void ScriptEngine::RegisterScript(const std::string& name, ScriptCreator creator)
    {
        std::lock_guard lock(GetScriptMutex());
        if (!s_ScriptEngineInitialized) {
            GetBuiltinScriptRegistry()[name] = creator;
        }
        auto& registry = GetScriptRegistry();
        auto& available = GetAvailableScriptsList();
        if (registry.find(name) == registry.end())
        {
            registry[name] = std::move(creator);
            available.push_back(name);
            if (Log::GetCoreLogger()) {
                ENG_CORE_INFO("Registered script: {0}", name);
            }
        }
        else
        {
            registry[name] = std::move(creator);
            if (Log::GetCoreLogger()) {
                ENG_CORE_INFO("Updated script registration (hot-reload): {0}", name);
            }
        }
    }

    ScriptableEntity* ScriptEngine::CreateScript(const std::string& name)
    {
        std::lock_guard lock(GetScriptMutex());
        IScriptBackend* backend = FindBackendInternal(name);
        if (backend && backend != s_CppBackend.get())
            return backend->CreateInstance(name);

        auto& registry = GetScriptRegistry();
        auto it = registry.find(name);
        if (it != registry.end())
            return it->second();

        if (Log::GetCoreLogger()) {
            ENG_CORE_ERROR("Attempted to create unknown script: {0}", name);
        }
        return nullptr;
    }

    std::vector<ReflectableVariable> ScriptEngine::GetScriptVariables(const std::string& name)
    {
        std::lock_guard lock(GetScriptMutex());
        IScriptBackend* backend = FindBackendInternal(name);
        if (backend && backend != s_CppBackend.get())
            return backend->GetVariables(name);

        auto& registry = GetScriptRegistry();
        auto it = registry.find(name);
        if (it != registry.end())
        {
            ScriptableEntity* instance = it->second();
            if (instance) {
                std::vector<ReflectableVariable> vars = instance->GetReflectedVariables();
                delete instance;
                return vars;
            }
        }
        return {};
    }

    Variant ScriptEngine::GetScriptProperty(const std::string& scriptName, ScriptableEntity* instance, const std::string& propertyName)
    {
        std::lock_guard lock(GetScriptMutex());
        IScriptBackend* backend = FindBackendInternal(scriptName);
        if (backend)
            return backend->GetProperty(scriptName, instance, propertyName);
        return ClassDB::GetProperty(scriptName, propertyName, instance);
    }

    bool ScriptEngine::SetScriptProperty(const std::string& scriptName, ScriptableEntity* instance, const std::string& propertyName, const Variant& value)
    {
        std::lock_guard lock(GetScriptMutex());
        IScriptBackend* backend = FindBackendInternal(scriptName);
        if (backend)
            return backend->SetProperty(scriptName, instance, propertyName, value);
        return ClassDB::SetProperty(scriptName, propertyName, instance, value);
    }

    Variant ScriptEngine::InvokeScriptMethod(const std::string& scriptName, ScriptableEntity* instance, const std::string& methodName, const std::vector<Variant>& args)
    {
        std::lock_guard lock(GetScriptMutex());
        IScriptBackend* backend = FindBackendInternal(scriptName);
        if (backend)
            return backend->InvokeMethod(scriptName, instance, methodName, args);
        return ClassDB::Invoke(scriptName, methodName, instance, args);
    }

    bool ScriptEngine::LoadAppBinary(const std::string& path)
    {
        return GetCppBackend().LoadBinary(path);
    }

    std::vector<std::string> ScriptEngine::GetAvailableScripts()
    {
        std::lock_guard lock(GetScriptMutex());
        return GetAvailableScriptsList();
    }

    IScriptBackend* ScriptEngine::RegisterBackend(std::unique_ptr<IScriptBackend> backend)
    {
        std::lock_guard lock(GetScriptMutex());
        if (!backend) return nullptr;
        IScriptBackend* ptr = backend.get();
        s_Backends.push_back(ptr);
        s_CustomBackends.push_back(std::move(backend));
        return ptr;
    }

    void ScriptEngine::UnregisterBackend(IScriptBackend* backend)
    {
        std::lock_guard lock(GetScriptMutex());
        auto it = std::find(s_Backends.begin(), s_Backends.end(), backend);
        if (it != s_Backends.end()) {
            s_Backends.erase(it);
        }
        auto cit = std::find_if(s_CustomBackends.begin(), s_CustomBackends.end(),
            [backend](const std::unique_ptr<IScriptBackend>& b) { return b.get() == backend; });
        if (cit != s_CustomBackends.end()) {
            s_CustomBackends.erase(cit);
        }
    }

    IScriptBackend* ScriptEngine::FindBackend(const std::string& scriptName)
    {
        std::lock_guard lock(GetScriptMutex());
        for (auto* backend : s_Backends)
        {
            if (backend->Supports(scriptName))
                return backend;
        }
        return nullptr;
    }

    CppScriptBackend& ScriptEngine::GetCppBackend()
    {
        std::lock_guard lock(GetScriptMutex());
        if (!s_CppBackend) {
            Init();
        }
        return *s_CppBackend;
    }

    LuaScriptBackend& ScriptEngine::GetLuaBackend()
    {
        std::lock_guard lock(GetScriptMutex());
        if (!s_LuaBackend) {
            Init();
        }
        return *s_LuaBackend;
    }

}
