#pragma once
#include <string>
#include <vector>
#include <unordered_map>
#include <functional>
#include <memory>
#include <typeinfo>
#include <utility>
#include <stdexcept>
#include <cstring>
#include <cstdlib>
#include <glm/glm.hpp>
#include "Engivix/Core/Variant.h"

namespace Engivix {

    // Helper to unpack std::vector<Variant> into C++ method arguments
    template<typename TClass, typename TReturn, typename... TArgs, size_t... Is>
    Variant InvokeMethodHelper(TReturn(TClass::* method)(TArgs...), TClass* instance, const std::vector<Variant>& args, std::index_sequence<Is...>) {
        if constexpr (std::is_void_v<TReturn>) {
            (instance->*method)(ConvertVariant<std::decay_t<TArgs>>(args[Is])...);
            return Variant();
        } else {
            return Variant((instance->*method)(ConvertVariant<std::decay_t<TArgs>>(args[Is])...));
        }
    }

    template<typename TClass, typename TReturn, typename... TArgs>
    Variant InvokeMethod(TReturn(TClass::* method)(TArgs...), void* instance, const std::vector<Variant>& args) {
        if (args.size() < sizeof...(TArgs)) {
            throw std::runtime_error("Not enough arguments to invoke method");
        }
        return InvokeMethodHelper(method, static_cast<TClass*>(instance), args, std::make_index_sequence<sizeof...(TArgs)>{});
    }

    template<typename TClass, typename TReturn, typename... TArgs, size_t... Is>
    Variant InvokeMethodHelperConst(TReturn(TClass::* method)(TArgs...) const, const TClass* instance, const std::vector<Variant>& args, std::index_sequence<Is...>) {
        if constexpr (std::is_void_v<TReturn>) {
            (instance->*method)(ConvertVariant<std::decay_t<TArgs>>(args[Is])...);
            return Variant();
        } else {
            return Variant((instance->*method)(ConvertVariant<std::decay_t<TArgs>>(args[Is])...));
        }
    }

    template<typename TClass, typename TReturn, typename... TArgs>
    Variant InvokeMethodConst(TReturn(TClass::* method)(TArgs...) const, void* instance, const std::vector<Variant>& args) {
        if (args.size() < sizeof...(TArgs)) {
            throw std::runtime_error("Not enough arguments to invoke method");
        }
        return InvokeMethodHelperConst(method, static_cast<const TClass*>(instance), args, std::make_index_sequence<sizeof...(TArgs)>{});
    }

    class ClassDB {
    public:
        struct Property {
            std::string Name;
            std::string TypeName;
            std::function<Variant(void*)> Getter;
            std::function<void(void*, const Variant&)> Setter;
        };

        struct Method {
            std::string Name;
            std::string ReturnType;
            std::vector<std::string> ParamTypes;
            bool IsCallable = false;
            bool IsConsoleCommand = false;
            bool IsPure = false;
            std::string Category;
            std::string Description;
            std::function<Variant(void*, const std::vector<Variant>&)> Invoker;
        };

        struct ClassInfo {
            std::string Name;
            uint64_t TypeId = 0;
            std::unordered_map<std::string, Property> Properties;
            std::unordered_map<std::string, Method> Methods;
            std::vector<std::string> Interfaces;
            std::unordered_map<uint64_t, std::function<void*(void*)>> InterfaceCasters;
        };

        static ClassDB& Get() {
            static ClassDB instance;
            return instance;
        }

        template<typename TClass>
        static void RegisterClass(const std::string& className, uint64_t typeId = 0) {
            auto& db = Get();
            db.m_Classes[className].Name = className;
            db.m_Classes[className].TypeId = typeId;
            if (typeId != 0) {
                db.m_TypeIdToClassName[typeId] = className;
            }
        }

        template<typename TClass, typename TInterface>
        static void RegisterInterface(const std::string& className, const std::string& interfaceName) {
            auto& db = Get();
            // Cast<TInterface> looks up the runtime type name. Keep the display
            // name for Implements(), but key the caster with the same type name.
            const char* interfaceTypeName = typeid(TInterface).name();
            uint64_t hash = 14695981039346656037ULL;
            for (const char* c = interfaceTypeName; *c != '\0'; ++c) {
                hash ^= static_cast<uint64_t>(static_cast<unsigned char>(*c));
                hash *= 1099511628211ULL;
            }
            db.m_Classes[className].Interfaces.push_back(interfaceName);
            db.m_Classes[className].InterfaceCasters[hash] = [](void* instance) -> void* {
                if (!instance) return nullptr;
                return static_cast<void*>(static_cast<TInterface*>(static_cast<TClass*>(instance)));
            };
        }

        template<typename TInterface>
        static TInterface* Cast(const std::string& className, void* instance) {
            if (!instance) return nullptr;
            auto& db = Get();
            auto it = db.m_Classes.find(className);
            if (it != db.m_Classes.end()) {
                std::string ifaceName = typeid(TInterface).name();
                uint64_t hash = 14695981039346656037ULL;
                for (char c : ifaceName) {
                    hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
                    hash *= 1099511628211ULL;
                }
                auto casterIt = it->second.InterfaceCasters.find(hash);
                if (casterIt != it->second.InterfaceCasters.end() && casterIt->second) {
                    return static_cast<TInterface*>(casterIt->second(instance));
                }
            }
            return nullptr;
        }

        static bool Implements(const std::string& className, const std::string& interfaceName) {
            auto& db = Get();
            auto it = db.m_Classes.find(className);
            if (it != db.m_Classes.end()) {
                for (const auto& iface : it->second.Interfaces) {
                    if (iface == interfaceName) return true;
                }
            }
            return false;
        }

        template<typename TClass, typename TProp>
        static void RegisterProperty(const std::string& className, const std::string& propName, TProp TClass::* member) {
            auto& db = Get();
            Property prop;
            prop.Name = propName;
            prop.TypeName = typeid(TProp).name();
            prop.Getter = [member](void* instance) -> Variant {
                return Variant(static_cast<TClass*>(instance)->*member);
            };
            prop.Setter = [member](void* instance, const Variant& val) {
                static_cast<TClass*>(instance)->*member = ConvertVariant<TProp>(val);
            };
            db.m_Classes[className].Properties[propName] = prop;
        }

        // Full RegisterMethod with metadata (UHT style)
        template<typename TClass, typename TReturn, typename... TArgs>
        static void RegisterMethod(const std::string& className, const std::string& methodName,
                                   TReturn(TClass::* method)(TArgs...),
                                   bool isCallable = false, bool isConsoleCommand = false, bool isPure = false,
                                   const std::string& category = "", const std::string& description = "") {
            auto& db = Get();
            Method m;
            m.Name = methodName;
            m.ReturnType = typeid(TReturn).name();
            m.ParamTypes = { typeid(TArgs).name()... };
            m.IsCallable = isCallable;
            m.IsConsoleCommand = isConsoleCommand;
            m.IsPure = isPure;
            m.Category = category;
            m.Description = description;
            m.Invoker = [method](void* instance, const std::vector<Variant>& args) -> Variant {
                return InvokeMethod(method, instance, args);
            };
            db.m_Classes[className].Methods[methodName] = m;
            if (isConsoleCommand) {
                db.m_ConsoleCommands[methodName] = { className, methodName };
            }
        }

        template<typename TClass, typename TReturn, typename... TArgs>
        static void RegisterMethod(const std::string& className, const std::string& methodName,
                                   TReturn(TClass::* method)(TArgs...) const,
                                   bool isCallable = false, bool isConsoleCommand = false, bool isPure = false,
                                   const std::string& category = "", const std::string& description = "") {
            auto& db = Get();
            Method m;
            m.Name = methodName;
            m.ReturnType = typeid(TReturn).name();
            m.ParamTypes = { typeid(TArgs).name()... };
            m.IsCallable = isCallable;
            m.IsConsoleCommand = isConsoleCommand;
            m.IsPure = isPure;
            m.Category = category;
            m.Description = description;
            m.Invoker = [method](void* instance, const std::vector<Variant>& args) -> Variant {
                return InvokeMethodConst(method, instance, args);
            };
            db.m_Classes[className].Methods[methodName] = m;
            if (isConsoleCommand) {
                db.m_ConsoleCommands[methodName] = { className, methodName };
            }
        }

        // Overload for backward compatibility
        template<typename TClass, typename TReturn, typename... TArgs>
        static void RegisterMethod(const std::string& className, const std::string& methodName, TReturn(TClass::* method)(TArgs...)) {
            RegisterMethod(className, methodName, method, true, false, false);
        }

        template<typename TClass, typename TReturn, typename... TArgs>
        static void RegisterMethod(const std::string& className, const std::string& methodName, TReturn(TClass::* method)(TArgs...) const) {
            RegisterMethod(className, methodName, method, true, false, false);
        }

        static Variant GetProperty(const std::string& className, const std::string& propName, void* instance) {
            auto& db = Get();
            auto classIt = db.m_Classes.find(className);
            if (classIt != db.m_Classes.end()) {
                auto propIt = classIt->second.Properties.find(propName);
                if (propIt != classIt->second.Properties.end() && propIt->second.Getter) {
                    return propIt->second.Getter(instance);
                }
            }
            return Variant();
        }

        static bool SetProperty(const std::string& className, const std::string& propName, void* instance, const Variant& val) {
            auto& db = Get();
            auto classIt = db.m_Classes.find(className);
            if (classIt != db.m_Classes.end()) {
                auto propIt = classIt->second.Properties.find(propName);
                if (propIt != classIt->second.Properties.end() && propIt->second.Setter) {
                    propIt->second.Setter(instance, val);
                    return true;
                }
            }
            return false;
        }

        static Variant Invoke(const std::string& className, const std::string& methodName, void* instance, const std::vector<Variant>& args = {}) {
            auto& db = Get();
            auto classIt = db.m_Classes.find(className);
            if (classIt != db.m_Classes.end()) {
                auto methodIt = classIt->second.Methods.find(methodName);
                if (methodIt != classIt->second.Methods.end() && methodIt->second.Invoker) {
                    return methodIt->second.Invoker(instance, args);
                }
            }
            return Variant();
        }

        static const Method* GetMethod(const std::string& className, const std::string& methodName) {
            auto& db = Get();
            auto classIt = db.m_Classes.find(className);
            if (classIt != db.m_Classes.end()) {
                auto methodIt = classIt->second.Methods.find(methodName);
                if (methodIt != classIt->second.Methods.end()) {
                    return &methodIt->second;
                }
            }
            return nullptr;
        }

        static std::vector<std::string> GetConsoleCommands() {
            auto& db = Get();
            std::vector<std::string> cmds;
            cmds.reserve(db.m_ConsoleCommands.size());
            for (const auto& [name, target] : db.m_ConsoleCommands) {
                cmds.push_back(name);
            }
            return cmds;
        }

        static bool ExecuteConsoleCommand(const std::string& cmdLine, void* contextInstance = nullptr) {
            if (cmdLine.empty()) return false;
            auto& db = Get();

            // Simple tokenization by whitespace
            std::vector<std::string> tokens;
            size_t start = 0, end = 0;
            while ((start = cmdLine.find_first_not_of(" \t\r\n", end)) != std::string::npos) {
                end = cmdLine.find_first_of(" \t\r\n", start);
                tokens.push_back(cmdLine.substr(start, end - start));
            }
            if (tokens.empty()) return false;

            std::string cmdName = tokens[0];
            auto cmdIt = db.m_ConsoleCommands.find(cmdName);
            if (cmdIt == db.m_ConsoleCommands.end()) return false;

            const auto& [className, methodName] = cmdIt->second;
            auto classIt = db.m_Classes.find(className);
            if (classIt == db.m_Classes.end()) return false;
            auto methodIt = classIt->second.Methods.find(methodName);
            if (methodIt == classIt->second.Methods.end()) return false;

            std::vector<Variant> args;
            for (size_t i = 1; i < tokens.size(); ++i) {
                const auto& tok = tokens[i];
                const std::string* expectedType = i - 1 < methodIt->second.ParamTypes.size()
                    ? &methodIt->second.ParamTypes[i - 1]
                    : nullptr;

                if (expectedType && *expectedType == typeid(bool).name() &&
                    (tok == "true" || tok == "false" || tok == "1" || tok == "0")) {
                    args.emplace_back(tok == "true" || tok == "1");
                    continue;
                }
                if (expectedType && (*expectedType == typeid(std::string).name() ||
                                     *expectedType == typeid(const char*).name() ||
                                     *expectedType == typeid(char*).name())) {
                    args.emplace_back(tok);
                    continue;
                }

                // Parse numeric arguments before generic boolean tokens. This
                // preserves 0/1 as integers unless the parameter is actually bool.
                char* endp = nullptr;
                long lVal = std::strtol(tok.c_str(), &endp, 10);
                if (*endp == '\0' && endp != tok.c_str()) {
                    args.emplace_back(static_cast<int>(lVal));
                    continue;
                }

                float fVal = std::strtof(tok.c_str(), &endp);
                if (*endp == '\0' && endp != tok.c_str()) {
                    args.emplace_back(fVal);
                } else if (tok == "true" || tok == "false") {
                    args.emplace_back(tok == "true");
                } else {
                    args.emplace_back(tok);
                }
            }

            Invoke(className, methodName, contextInstance, args);
            return true;
        }

        static std::string GetClassNameByTypeId(uint64_t typeId) {
            auto& db = Get();
            auto it = db.m_TypeIdToClassName.find(typeId);
            if (it != db.m_TypeIdToClassName.end()) {
                return it->second;
            }
            return "";
        }

        const std::unordered_map<std::string, ClassInfo>& GetClasses() const { return m_Classes; }

    private:
        ClassDB() = default;
        std::unordered_map<std::string, ClassInfo> m_Classes;
        std::unordered_map<uint64_t, std::string> m_TypeIdToClassName;
        std::unordered_map<std::string, std::pair<std::string, std::string>> m_ConsoleCommands;
    };

} // namespace Engivix
