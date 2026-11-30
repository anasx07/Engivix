#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/DynamicLibrary.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Reflect/ClassDB.h"

#include <string>
#include <unordered_map>
#include <functional>
#include <vector>
#include <memory>

namespace Engivix {

    class IScriptBackend;
    class CppScriptBackend;
    class LuaScriptBackend;

    class ENGIVIX_API ScriptEngine
    {
    public:
        using ScriptCreator = std::function<ScriptableEntity*()>;

        static void Init();
        static void Shutdown();

        static void RegisterScript(const std::string& name, ScriptCreator creator);
        static ScriptableEntity* CreateScript(const std::string& name);

        static std::vector<ReflectableVariable> GetScriptVariables(const std::string& name);

        static Variant GetScriptProperty(const std::string& scriptName, ScriptableEntity* instance, const std::string& propertyName);
        static bool SetScriptProperty(const std::string& scriptName, ScriptableEntity* instance, const std::string& propertyName, const Variant& value);
        static Variant InvokeScriptMethod(const std::string& scriptName, ScriptableEntity* instance, const std::string& methodName, const std::vector<Variant>& args = {});

        static bool LoadAppBinary(const std::string& path);

        static std::vector<std::string> GetAvailableScripts();

        static IScriptBackend* RegisterBackend(std::unique_ptr<IScriptBackend> backend);
        static void UnregisterBackend(IScriptBackend* backend);
        static IScriptBackend* FindBackend(const std::string& scriptName);

        static CppScriptBackend& GetCppBackend();
        static LuaScriptBackend& GetLuaBackend();

    private:
        static std::vector<DynamicLibrary> s_LoadedLibraries;
    };

    template<typename T>
    class ScriptRegistrar
    {
    public:
        ScriptRegistrar(const std::string& name)
        {
            ScriptEngine::RegisterScript(name, []() { return new T(); });
        }
    };

}

#define REGISTER_SCRIPT(type) static Engivix::ScriptRegistrar<type> s_##type##_Registrar(#type)
