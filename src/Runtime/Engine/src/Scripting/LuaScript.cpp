#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scripting/LuaScriptBackend.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Input.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/ComponentRegistry.h"
#include "Engivix/Application.h"

#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/MessageQueue.h"
#include "Engivix/UI/IGUI.h"
#include <fstream>
#include <string_view>
#include <nlohmann/json.hpp>
#include "Engivix/Reflect/ClassDB.h"

extern "C" {
    #include "lua.h"
    #include "lualib.h"
    #include "lauxlib.h"
}

namespace Engivix {

    struct LuaSelfGuard {
        LuaSelfGuard(lua_State* L, LuaScript* script) : m_L(L) {
            lua_getfield(m_L, LUA_REGISTRYINDEX, "self");
            m_Previous = lua_touserdata(m_L, -1);
            lua_pop(m_L, 1);

            lua_pushlightuserdata(m_L, script);
            lua_setfield(m_L, LUA_REGISTRYINDEX, "self");
        }
        ~LuaSelfGuard() {
            if (m_Previous) {
                lua_pushlightuserdata(m_L, m_Previous);
            } else {
                lua_pushnil(m_L);
            }
            lua_setfield(m_L, LUA_REGISTRYINDEX, "self");
        }
        lua_State* m_L;
        void* m_Previous = nullptr;
    };

    static int Lua_Panic(lua_State* L);
    static void SetupGlobalLuaState(lua_State* L);

    static lua_State* s_GlobalLuaState = nullptr;
    
    static std::recursive_mutex& GetGlobalLuaMutex() {
        static std::recursive_mutex s_Mutex;
        return s_Mutex;
    }

    lua_State* GetGlobalLuaState() {
        std::lock_guard lock(GetGlobalLuaMutex());
        if (!s_GlobalLuaState) {
            s_GlobalLuaState = luaL_newstate();
            lua_atpanic(s_GlobalLuaState, Lua_Panic);
            luaL_openlibs(s_GlobalLuaState);
            SetupGlobalLuaState(s_GlobalLuaState);
        }
        return s_GlobalLuaState;
    }

    ENGIVIX_API void CloseGlobalLuaState() {
        std::lock_guard lock(GetGlobalLuaMutex());
        if (s_GlobalLuaState) {
            lua_close(s_GlobalLuaState);
            s_GlobalLuaState = nullptr;
        }
    }

    static int Lua_Panic(lua_State* L) {
        const char* msg = lua_tostring(L, -1);
        ENG_CORE_ERROR("Lua PANIC: Unprotected error in call: {0}", msg ? msg : "unknown");
        return 0;
    }

    bool LuaScript::GetGlobalBoolean(const std::string& name, bool defaultVal) const {
        if (!L) return defaultVal;
        std::lock_guard lock(GetGlobalLuaMutex());
        lua_getglobal(L, name.c_str());
        bool result = lua_isboolean(L, -1) ? (lua_toboolean(L, -1) != 0) : defaultVal;
        lua_pop(L, 1);
        return result;
    }

    int64_t LuaScript::GetGlobalInteger(const std::string& name, int64_t defaultVal) const {
        if (!L) return defaultVal;
        std::lock_guard lock(GetGlobalLuaMutex());
        lua_getglobal(L, name.c_str());
        int64_t result = lua_isnumber(L, -1) ? static_cast<int64_t>(lua_tointeger(L, -1)) : defaultVal;
        lua_pop(L, 1);
        return result;
    }

    double LuaScript::GetGlobalNumber(const std::string& name, double defaultVal) const {
        if (!L) return defaultVal;
        std::lock_guard lock(GetGlobalLuaMutex());
        lua_getglobal(L, name.c_str());
        double result = lua_isnumber(L, -1) ? lua_tonumber(L, -1) : defaultVal;
        lua_pop(L, 1);
        return result;
    }

    std::string LuaScript::GetGlobalString(const std::string& name, const std::string& defaultVal) const {
        if (!L) return defaultVal;
        std::lock_guard lock(GetGlobalLuaMutex());
        lua_getglobal(L, name.c_str());
        std::string result = defaultVal;
        if (const char* s = lua_tostring(L, -1)) {
            result = s;
        }
        lua_pop(L, 1);
        return result;
    }

    // --- Lua API Bridges ---
    
    static int Lua_Input_IsKeyPressed(lua_State* L) {
        int keycode = (int)luaL_checkinteger(L, 1);
        bool pressed = Input::IsKeyPressed(static_cast<KeyCode>(keycode));
        lua_pushboolean(L, pressed);
        return 1;
    }

    static int Lua_Input_IsKeyJustPressed(lua_State* L) {
        int keycode = (int)luaL_checkinteger(L, 1);
        bool pressed = Input::IsKeyJustPressed(static_cast<KeyCode>(keycode));
        lua_pushboolean(L, pressed);
        return 1;
    }

    static int Lua_Input_IsGamepadButtonPressed(lua_State* L) {
        int gamepadId = (int)luaL_checkinteger(L, 1);
        int button = (int)luaL_checkinteger(L, 2);
        bool pressed = Input::IsGamepadButtonPressed(gamepadId, button);
        lua_pushboolean(L, pressed);
        return 1;
    }

    static int Lua_Input_GetGamepadAxis(lua_State* L) {
        int gamepadId = (int)luaL_checkinteger(L, 1);
        int axis = (int)luaL_checkinteger(L, 2);
        float val = Input::GetGamepadAxis(gamepadId, axis);
        lua_pushnumber(L, val);
        return 1;
    }

    static int Lua_Input_IsGamepadConnected(lua_State* L) {
        int gamepadId = (int)luaL_checkinteger(L, 1);
        bool connected = Input::IsGamepadConnected(gamepadId);
        lua_pushboolean(L, connected);
        return 1;
    }

    static int Lua_Input_GetGamepadName(lua_State* L) {
        int gamepadId = (int)luaL_checkinteger(L, 1);
        std::string name = Input::GetGamepadName(gamepadId);
        lua_pushstring(L, name.c_str());
        return 1;
    }

    static int Lua_Input_AddActionMapping(lua_State* L) {
        const char* actionName = luaL_checkstring(L, 1);
        int keycode = (int)luaL_checkinteger(L, 2);
        Input::AddActionMapping(actionName, static_cast<KeyCode>(keycode));
        return 0;
    }

    static int Lua_Input_IsActionPressed(lua_State* L) {
        const char* actionName = luaL_checkstring(L, 1);
        bool pressed = Input::IsActionPressed(actionName);
        lua_pushboolean(L, pressed);
        return 1;
    }

    static int Lua_Input_AddGamepadActionMapping(lua_State* L) {
        const char* actionName = luaL_checkstring(L, 1);
        int button = (int)luaL_checkinteger(L, 2);
        Input::AddGamepadActionMapping(actionName, static_cast<GamepadButton>(button));
        return 0;
    }

    static int Lua_Input_AddAxisMapping(lua_State* L) {
        const char* axisName = luaL_checkstring(L, 1);
        int positiveKey = (int)luaL_checkinteger(L, 2);
        int negativeKey = (int)luaL_checkinteger(L, 3);
        Input::AddAxisMapping(axisName, static_cast<KeyCode>(positiveKey), static_cast<KeyCode>(negativeKey));
        return 0;
    }

    static int Lua_Input_GetAxisValue(lua_State* L) {
        const char* axisName = luaL_checkstring(L, 1);
        float val = Input::GetAxisValue(axisName);
        lua_pushnumber(L, val);
        return 1;
    }

    static int Lua_Input_AddGamepadAxisMapping(lua_State* L) {
        const char* axisName = luaL_checkstring(L, 1);
        int axis = (int)luaL_checkinteger(L, 2);
        float scale = (float)luaL_optnumber(L, 3, 1.0);
        Input::AddGamepadAxisMapping(axisName, static_cast<GamepadAxis>(axis), scale);
        return 0;
    }

    static int Lua_Input_ClearActionMapping(lua_State* L) {
        const char* actionName = luaL_checkstring(L, 1);
        Input::ClearActionMapping(actionName);
        return 0;
    }

    static int Lua_Input_GetActionKeys(lua_State* L) {
        const char* actionName = luaL_checkstring(L, 1);
        const auto& keys = Input::GetActionKeys(actionName);
        lua_newtable(L);
        for (size_t i = 0; i < keys.size(); i++) {
            lua_pushinteger(L, (lua_Integer)keys[i]);
            lua_rawseti(L, -2, i + 1);
        }
        return 1;
    }

    static int Lua_Input_GetActionGamepadButtons(lua_State* L) {
        const char* actionName = luaL_checkstring(L, 1);
        const auto& buttons = Input::GetActionGamepadButtons(actionName);
        lua_newtable(L);
        for (size_t i = 0; i < buttons.size(); i++) {
            lua_pushinteger(L, (lua_Integer)buttons[i]);
            lua_rawseti(L, -2, i + 1);
        }
        return 1;
    }

    static int Lua_Input_ClearAxisMapping(lua_State* L) {
        const char* axisName = luaL_checkstring(L, 1);
        Input::ClearAxisMapping(axisName);
        return 0;
    }

    static int Lua_Input_GetAxisMappings(lua_State* L) {
        const char* axisName = luaL_checkstring(L, 1);
        const auto& mappings = Input::GetAxisMappings(axisName);
        lua_newtable(L);
        for (size_t i = 0; i < mappings.size(); i++) {
            lua_newtable(L);
            lua_pushinteger(L, (lua_Integer)mappings[i].Positive);
            lua_setfield(L, -2, "positive");
            lua_pushinteger(L, (lua_Integer)mappings[i].Negative);
            lua_setfield(L, -2, "negative");
            lua_pushinteger(L, (lua_Integer)mappings[i].GamepadAxis);
            lua_setfield(L, -2, "gamepadAxis");
            lua_pushnumber(L, mappings[i].GamepadScale);
            lua_setfield(L, -2, "gamepadScale");
            lua_rawseti(L, -2, i + 1);
        }
        return 1;
    }

    static int Lua_Character_Jump(lua_State* L) {
        float speed = (float)luaL_checknumber(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto entity = self->GetEntity();
            if (entity.IsValid() && entity.HasComponent<CharacterControllerComponent>()) {
                if (auto scene = entity.GetScene()) {
                    if (auto physics = scene->GetPhysicsWorld()) {
                        physics->JumpCharacter((uint32_t)entity.GetHandle(), speed);
                    }
                }
            }
        }
        return 0;
    }

    static int Lua_Character_SetVelocity(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto entity = self->GetEntity();
            if (entity.IsValid() && entity.HasComponent<CharacterControllerComponent>()) {
                if (auto scene = entity.GetScene()) {
                    if (auto physics = scene->GetPhysicsWorld()) {
                        physics->MoveCharacter((uint32_t)entity.GetHandle(), glm::vec3(x, y, z), 0.0f);
                    }
                }
            } else if (entity.IsValid() && entity.HasComponent<RigidbodyComponent>()) {
                if (auto scene = entity.GetScene()) {
                    if (auto physics = scene->GetPhysicsWorld()) {
                        physics->SetLinearVelocity((uint32_t)entity.GetHandle(), glm::vec3(x, y, z));
                    }
                }
            }
        }
        return 0;
    }

    static int Lua_Physics_Raycast(lua_State* L) {
        float ox = (float)luaL_checknumber(L, 1);
        float oy = (float)luaL_checknumber(L, 2);
        float oz = (float)luaL_checknumber(L, 3);
        float dx = (float)luaL_checknumber(L, 4);
        float dy = (float)luaL_checknumber(L, 5);
        float dz = (float)luaL_checknumber(L, 6);
        float distance = (float)luaL_checknumber(L, 7);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        HitResult hitResult;
        if (self) {
            auto entity = self->GetEntity();
            if (auto scene = entity.GetScene()) {
                if (auto physics = scene->GetPhysicsWorld()) {
                    hitResult = physics->Raycast(glm::vec3(ox, oy, oz), glm::vec3(dx, dy, dz), distance);
                }
            }
        }

        lua_newtable(L);

        lua_pushboolean(L, hitResult.Hit);
        lua_setfield(L, -2, "hit");

        lua_pushinteger(L, (lua_Integer)hitResult.EntityID);
        lua_setfield(L, -2, "entityID");

        lua_pushnumber(L, hitResult.Distance);
        lua_setfield(L, -2, "distance");

        // Position: { x, y, z }
        lua_newtable(L);
        lua_pushnumber(L, hitResult.Position.x);
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, hitResult.Position.y);
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, hitResult.Position.z);
        lua_setfield(L, -2, "z");
        lua_setfield(L, -2, "position");

        // Normal: { x, y, z }
        lua_newtable(L);
        lua_pushnumber(L, hitResult.Normal.x);
        lua_setfield(L, -2, "x");
        lua_pushnumber(L, hitResult.Normal.y);
        lua_setfield(L, -2, "y");
        lua_pushnumber(L, hitResult.Normal.z);
        lua_setfield(L, -2, "z");
        lua_setfield(L, -2, "normal");

        return 1;
    }

    static std::vector<std::string> ParseLuaStringTable(lua_State* L, int argIdx) {
        std::vector<std::string> list;
        if (lua_istable(L, argIdx)) {
            int len = (int)lua_rawlen(L, argIdx);
            for (int i = 1; i <= len; ++i) {
                lua_rawgeti(L, argIdx, i);
                if (lua_isstring(L, -1)) {
                    list.push_back(lua_tostring(L, -1));
                }
                lua_pop(L, 1);
            }
        }
        return list;
    }

    static int Lua_ECS_Query(lua_State* L) {
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        auto* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (!self) {
            lua_newtable(L);
            return 1;
        }

        auto entity = self->GetEntity();
        auto scene = entity.GetScene();
        if (!scene) {
            lua_newtable(L);
            return 1;
        }

        std::vector<std::string> includeList = ParseLuaStringTable(L, 1);
        std::vector<std::string> excludeList = ParseLuaStringTable(L, 2);
        std::vector<std::string> orList = ParseLuaStringTable(L, 3);

        auto& reg = scene->GetRegistry();
        std::vector<uint32_t> matchingEntities;

        for (auto ent : reg.storage<entt::entity>()) {
            if (!reg.valid(ent)) continue;

            bool matches = true;

            // 1. Check Include
            for (const auto& compName : includeList) {
                bool hasComp = false;
                ForEachComponent(AllComponents{}, [&]<typename T>() {
                    if (std::string_view(T::GetTypeName()) == compName) {
                        if (reg.template any_of<T>(ent)) {
                            hasComp = true;
                        }
                    }
                });
                if (!hasComp) {
                    matches = false;
                    break;
                }
            }
            if (!matches) continue;

            // 2. Check Exclude
            for (const auto& compName : excludeList) {
                bool hasComp = false;
                ForEachComponent(AllComponents{}, [&]<typename T>() {
                    if (std::string_view(T::GetTypeName()) == compName) {
                        if (reg.template any_of<T>(ent)) {
                            hasComp = true;
                        }
                    }
                });
                if (hasComp) {
                    matches = false;
                    break;
                }
            }
            if (!matches) continue;

            // 3. Check Or
            if (!orList.empty()) {
                bool matchesOr = false;
                for (const auto& compName : orList) {
                    ForEachComponent(AllComponents{}, [&]<typename T>() {
                        if (std::string_view(T::GetTypeName()) == compName) {
                            if (reg.template any_of<T>(ent)) {
                                matchesOr = true;
                            }
                        }
                    });
                    if (matchesOr) break;
                }
                if (!matchesOr) matches = false;
            }

            if (matches) {
                matchingEntities.push_back((uint32_t)ent);
            }
        }

        lua_newtable(L);
        for (size_t i = 0; i < matchingEntities.size(); ++i) {
            lua_pushinteger(L, matchingEntities[i]);
            lua_rawseti(L, -2, (int)(i + 1));
        }

        return 1;
    }

    static int Lua_Sky_TransitionToPreset(lua_State* L) {
        const char* presetName = luaL_checkstring(L, 1);
        float duration = (float)luaL_checknumber(L, 2);
        
        auto scene = Application::Get().GetActiveScene();
        if (scene) {
            auto view = scene->GetRegistry().view<SkySphereComponent>();
            for (auto entity : view) {
                auto& sky = view.get<SkySphereComponent>(entity);
                sky.TransitionToPreset(presetName, duration);
                break;
            }
        }
        return 0;
    }

    static void RegisterSkyAPI(lua_State* L) {
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Sky_TransitionToPreset);
        lua_setfield(L, -2, "TransitionToPreset");
        lua_setglobal(L, "Sky");
    }

    static int Lua_Log(lua_State* L) {
        const char* msg = luaL_checkstring(L, 1);
        ENG_INFO("[Lua] {0}", msg);
        return 0;
    }

    static int Lua_GetPosition(lua_State* L) {
        // We get the 'this' pointer from the Lua registry
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().IsValid() && self->GetEntity().HasComponent<TransformComponent>()) {
            auto& pos = self->GetEntity().GetComponent<TransformComponent>().Translation;
            lua_pushnumber(L, pos.x);
            lua_pushnumber(L, pos.y);
            lua_pushnumber(L, pos.z);
            return 3;
        }
        return 0;
    }

    static int Lua_SetPosition(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().IsValid() && self->GetEntity().HasComponent<TransformComponent>()) {
            auto& tc = self->GetEntity().GetComponent<TransformComponent>();
            tc.Translation = { x, y, z };
            tc.DirtyTick++;
        }
        return 0;
    }

    static constexpr int kMaxLuaJsonDepth = 64;

    static nlohmann::json LuaValueToJson(lua_State* L, int idx, int depth = 0) {
        if (depth >= kMaxLuaJsonDepth) {
            return nullptr;
        }
        int type = lua_type(L, idx);
        switch (type) {
            case LUA_TNIL:
                return nullptr;
            case LUA_TBOOLEAN:
                return (bool)lua_toboolean(L, idx);
            case LUA_TNUMBER: {
                if (lua_isinteger(L, idx)) {
                    return (int64_t)lua_tointeger(L, idx);
                } else {
                    return (double)lua_tonumber(L, idx);
                }
            }
            case LUA_TSTRING:
                return lua_tostring(L, idx);
            case LUA_TTABLE: {
                if (!lua_checkstack(L, 4)) return nullptr;
                const int absIdx = lua_absindex(L, idx);
                nlohmann::json j;
                bool isArray = true;
                size_t arrayLen = 0;
                
                lua_pushnil(L);
                while (lua_next(L, absIdx) != 0) {
                    if (lua_type(L, -2) != LUA_TNUMBER || !lua_isinteger(L, -2)) {
                        isArray = false;
                        lua_pop(L, 2); // pop both value AND key
                        break;
                    }
                    int64_t key = lua_tointeger(L, -2);
                    if (key <= 0) {
                        isArray = false;
                        lua_pop(L, 2); // pop both value AND key
                        break;
                    }
                    arrayLen = std::max(arrayLen, static_cast<size_t>(key));
                    lua_pop(L, 1);
                }

                if (isArray) {
                    size_t actualCount = 0;
                    lua_pushnil(L);
                    while (lua_next(L, absIdx) != 0) {
                        actualCount++;
                        lua_pop(L, 1);
                    }
                    if (arrayLen != actualCount) {
                        isArray = false;
                    }
                }

                if (isArray && arrayLen > 0) {
                    j = nlohmann::json::array();
                    for (size_t i = 1; i <= arrayLen; ++i) {
                        lua_rawgeti(L, absIdx, static_cast<lua_Integer>(i));
                        j.push_back(LuaValueToJson(L, -1, depth + 1));
                        lua_pop(L, 1);
                    }
                } else {
                    j = nlohmann::json::object();
                    lua_pushnil(L);
                    while (lua_next(L, absIdx) != 0) {
                        std::string key;
                        if (lua_type(L, -2) == LUA_TSTRING) {
                            key = lua_tostring(L, -2);
                        } else if (lua_type(L, -2) == LUA_TNUMBER) {
                            key = std::to_string(lua_tonumber(L, -2));
                        } else {
                            key = "unsupported_key";
                        }
                        j[key] = LuaValueToJson(L, -1, depth + 1);
                        lua_pop(L, 1);
                    }
                }
                return j;
            }
            default:
                return nullptr;
        }
    }

    static void JsonToLuaValue(lua_State* L, const nlohmann::json& j, int depth = 0) {
        if (depth >= kMaxLuaJsonDepth || !lua_checkstack(L, 4)) {
            lua_pushnil(L);
            return;
        }
        if (j.is_null()) {
            lua_pushnil(L);
        } else if (j.is_boolean()) {
            lua_pushboolean(L, j.get<bool>());
        } else if (j.is_number_integer()) {
            lua_pushinteger(L, j.get<int64_t>());
        } else if (j.is_number_unsigned()) {
            lua_pushinteger(L, j.get<uint64_t>());
        } else if (j.is_number_float()) {
            lua_pushnumber(L, j.get<double>());
        } else if (j.is_string()) {
            lua_pushstring(L, j.get<std::string>().c_str());
        } else if (j.is_array()) {
            lua_newtable(L);
            for (size_t i = 0; i < j.size(); ++i) {
                JsonToLuaValue(L, j[i], depth + 1);
                lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
            }
        } else if (j.is_object()) {
            lua_newtable(L);
            for (auto it = j.begin(); it != j.end(); ++it) {
                lua_pushstring(L, it.key().c_str());
                JsonToLuaValue(L, it.value(), depth + 1);
                lua_settable(L, -3);
            }
        } else {
            lua_pushnil(L);
        }
    }

    static int Lua_SaveGame(lua_State* L) {
        if (!lua_istable(L, 1)) {
            ENG_CORE_ERROR("[Lua SaveGame] Argument 1 must be a table.");
            lua_pushboolean(L, false);
            return 1;
        }
        const char* path = luaL_checkstring(L, 2);

        std::string pathStr = path;
        if (pathStr.find("assets") != 0 && pathStr.find("EngineContent") != 0) {
            pathStr = "assets/" + pathStr;
        }
        std::string physicalPath = VFS::Resolve(pathStr);

        std::filesystem::path parentDir = std::filesystem::path(physicalPath).parent_path();
        if (!std::filesystem::exists(parentDir)) {
            std::filesystem::create_directories(parentDir);
        }

        try {
            nlohmann::json j = LuaValueToJson(L, 1);
            std::ofstream file(physicalPath);
            if (file.is_open()) {
                file << j.dump(4);
                file.close();
                lua_pushboolean(L, true);
                return 1;
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("[Lua SaveGame] Error: {0}", e.what());
        }

        lua_pushboolean(L, false);
        return 1;
    }

    static int Lua_LoadGame(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);

        std::string pathStr = path;
        if (pathStr.find("assets") != 0 && pathStr.find("EngineContent") != 0) {
            pathStr = "assets/" + pathStr;
        }
        std::string physicalPath = VFS::Resolve(pathStr);

        if (!std::filesystem::exists(physicalPath)) {
            lua_pushnil(L);
            return 1;
        }

        try {
            std::ifstream file(physicalPath);
            if (file.is_open()) {
                nlohmann::json j;
                file >> j;
                file.close();
                JsonToLuaValue(L, j);
                return 1;
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("[Lua LoadGame] Error: {0}", e.what());
        }

        lua_pushnil(L);
        return 1;
    }

    static int Lua_SetBoxColliderSize(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<BoxColliderComponent>()) {
            auto& bc = self->GetEntity().GetComponent<BoxColliderComponent>();
            bc.Size = { x, y, z };
        }
        return 0;
    }

    static int Lua_SetCapsuleColliderSize(lua_State* L) {
        float radius = (float)luaL_checknumber(L, 1);
        float height = (float)luaL_checknumber(L, 2);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<CapsuleColliderComponent>()) {
            auto& cc = self->GetEntity().GetComponent<CapsuleColliderComponent>();
            cc.Radius = radius;
            cc.Height = height;
        }
        return 0;
    }

    static int Lua_SetBoxColliderOffset(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<BoxColliderComponent>()) {
            auto& bc = self->GetEntity().GetComponent<BoxColliderComponent>();
            bc.Offset = { x, y, z };
        }
        return 0;
    }

    static int Lua_SetCapsuleColliderOffset(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<CapsuleColliderComponent>()) {
            auto& cc = self->GetEntity().GetComponent<CapsuleColliderComponent>();
            cc.Offset = { x, y, z };
        }
        return 0;
    }

    // Never lock sm.MeshCached to AssetManager's async placeholder cube!
    static Ref<Skeleton> ResolveEntitySkeleton(Entity entity, AnimatorComponent& anim) {
        if (entity.HasComponent<SkeletalMeshComponent>()) {
            auto& sm = entity.GetComponent<SkeletalMeshComponent>();
            if (sm.MeshCached && sm.MeshCached->GetSkeleton()) {
                return sm.MeshCached->GetSkeleton();
            }
            if (sm.MeshData && AssetManager::IsAssetLoaded(sm.MeshData)) {
                auto realMesh = AssetManager::GetMesh(sm.MeshData);
                if (realMesh) {
                    sm.MeshCached = realMesh;
                    if (auto skel = realMesh->GetSkeleton()) return skel;
                }
            } else {
                sm.MeshCached = nullptr; // Clear stale placeholder if cached prematurely
            }
        }
        return anim.RuntimeAnimator ? anim.RuntimeAnimator->GetSkeleton() : nullptr;
    }

    static int Lua_PlayAnimation(lua_State* L) {
        const char* animPath = luaL_checkstring(L, 1);
        bool loop = lua_isboolean(L, 2) ? (bool)lua_toboolean(L, 2) : true;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            Ref<Skeleton> skeleton = ResolveEntitySkeleton(self->GetEntity(), anim);
            anim.Play(animPath, skeleton, loop);
        }
        return 0;
    }

    static int Lua_CrossFadeAnimation(lua_State* L) {
        const char* targetAnim = luaL_checkstring(L, 1);
        float duration = lua_isnumber(L, 2) ? (float)lua_tonumber(L, 2) : 0.25f;
        bool loop = lua_isboolean(L, 3) ? (bool)lua_toboolean(L, 3) : true;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            Ref<Skeleton> skeleton = ResolveEntitySkeleton(self->GetEntity(), anim);
            anim.CrossFade(targetAnim, skeleton, duration, loop);
        }
        return 0;
    }

    static int Lua_SetAnimationSpeed(lua_State* L) {
        float speed = lua_isnumber(L, 1) ? static_cast<float>(lua_tonumber(L, 1)) : 1.0f;
        speed = std::clamp(speed, 0.0f, 4.0f);
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);
        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            anim.PlaybackSpeed = speed;
            if (anim.RuntimeAnimator) {
                anim.RuntimeAnimator->SetPlaybackSpeed(speed);
            }
        }
        return 0;
    }

    static int Lua_SetInertializationEnabled(lua_State* L) {
        bool enabled = lua_toboolean(L, 1) != 0;
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);
        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (!anim.RuntimeAnimator) anim.RuntimeAnimator = CreateRef<Animator>();
            anim.RuntimeAnimator->SetInertializationEnabled(enabled);
        }
        return 0;
    }

    static int Lua_PlayUpperBodyLayer(lua_State* L) {
        const char* animPath = luaL_checkstring(L, 1);
        float weight = lua_isnumber(L, 2) ? (float)lua_tonumber(L, 2) : 1.0f;
        bool loop = lua_isboolean(L, 3) ? (bool)lua_toboolean(L, 3) : false;
        const char* maskBone = lua_isstring(L, 4) ? lua_tostring(L, 4) : "Spine";

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            Ref<Skeleton> skeleton = ResolveEntitySkeleton(self->GetEntity(), anim);
            if (!anim.RuntimeAnimator) anim.RuntimeAnimator = CreateRef<Animator>(skeleton);
            else if (skeleton && !anim.RuntimeAnimator->GetSkeleton()) anim.RuntimeAnimator->SetSkeleton(skeleton);
            if (auto clip = AnimationClip::LoadFromFile(animPath, skeleton)) {
                anim.RuntimeAnimator->PlayUpperBodyLayer(clip, weight, loop, maskBone);
            }
        }
        return 0;
    }

    static int Lua_ClearUpperBodyLayer(lua_State* L) {
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) anim.RuntimeAnimator->ClearUpperBodyLayer();
        }
        return 0;
    }

    static int Lua_TriggerHitReaction(lua_State* L) {
        const float dx = (float)luaL_checknumber(L, 1);
        const float dy = (float)luaL_checknumber(L, 2);
        const float dz = (float)luaL_checknumber(L, 3);
        const float impulse = lua_isnumber(L, 4) ? (float)lua_tonumber(L, 4) : 120.0f;
        const char* boneName = lua_isstring(L, 5) ? lua_tostring(L, 5) : "";

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) {
                anim.RuntimeAnimator->TriggerHitReaction(glm::vec3(dx, dy, dz), impulse, boneName);
            }
        }
        return 0;
    }

    static int Lua_SetMotionMatchingEnabled(lua_State* L) {
        const bool enabled = lua_toboolean(L, 1) != 0;
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) {
                anim.RuntimeAnimator->SetMotionMatchingEnabled(enabled);
            }
        }
        return 0;
    }

    static int Lua_AddMotionPose(lua_State* L) {
        const char* clipPath = luaL_checkstring(L, 1);
        const float vx = (float)luaL_checknumber(L, 2);
        const float vz = (float)luaL_checknumber(L, 3);
        const float fx = lua_isnumber(L, 4) ? (float)lua_tonumber(L, 4) : 0.0f;
        const float fz = lua_isnumber(L, 5) ? (float)lua_tonumber(L, 5) : 1.0f;
        const float timestamp = lua_isnumber(L, 6) ? (float)lua_tonumber(L, 6) : 0.0f;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) {
                anim.RuntimeAnimator->AddMotionPose(clipPath, timestamp, glm::vec2(vx, vz), glm::vec2(fx, fz));
            }
        }
        return 0;
    }

    static int Lua_UpdateMotionMatching(lua_State* L) {
        const float vx = (float)luaL_checknumber(L, 1);
        const float vz = (float)luaL_checknumber(L, 2);
        const float fx = (float)luaL_checknumber(L, 3);
        const float fz = (float)luaL_checknumber(L, 4);
        const float dt = (float)luaL_checknumber(L, 5);
        const float blendDur = lua_isnumber(L, 6) ? (float)lua_tonumber(L, 6) : 0.15f;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        bool changed = false;
        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) {
                changed = anim.RuntimeAnimator->UpdateMotionMatching(glm::vec2(vx, vz), glm::vec2(fx, fz), dt, blendDur);
            }
        }
        lua_pushboolean(L, changed ? 1 : 0);
        return 1;
    }

    static int Lua_SetRootMotionEnabled(lua_State* L) {
        bool enabled = lua_toboolean(L, 1) != 0;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) anim.RuntimeAnimator->SetRootMotionEnabled(enabled);
        }
        return 0;
    }

    static int Lua_ConsumeRootMotionDelta(lua_State* L) {
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        glm::vec3 d(0.0f);
        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator) d = anim.RuntimeAnimator->ConsumeRootMotionDelta();
        }
        lua_pushnumber(L, d.x);
        lua_pushnumber(L, d.y);
        lua_pushnumber(L, d.z);
        return 3;
    }

    static int Lua_SetBlendWeight(lua_State* L) {
        float weight = (float)luaL_checknumber(L, 1);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            anim.SetBlendWeight(weight);
        }
        return 0;
    }

    static int Lua_SetAimOffset(lua_State* L) {
        float pitch = (float)luaL_checknumber(L, 1);
        float yaw = lua_isnumber(L, 2) ? (float)lua_tonumber(L, 2) : 0.0f;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            anim.SetAimOffset(pitch, yaw);
        }
        return 0;
    }

    static int Lua_GetSocketPosition(lua_State* L) {
        const char* socketName = luaL_checkstring(L, 1);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<AnimatorComponent>()) {
            auto& anim = self->GetEntity().GetComponent<AnimatorComponent>();
            glm::mat4 socketLocal = anim.GetSocketTransform(socketName);
            glm::mat4 worldMat(1.0f);
            if (self->GetEntity().HasComponent<TransformComponent>()) {
                worldMat = self->GetEntity().GetComponent<TransformComponent>().GetTransform();
            }
            glm::vec4 worldPos = worldMat * socketLocal * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
            lua_pushnumber(L, worldPos.x);
            lua_pushnumber(L, worldPos.y);
            lua_pushnumber(L, worldPos.z);
            return 3;
        }
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, 0.0);
        return 3;
    }

    static int Lua_SetMaterialTextureOffset(lua_State* L) {
        const char* matName = luaL_checkstring(L, 1);
        float x = (float)luaL_checknumber(L, 2);
        float y = (float)luaL_checknumber(L, 3);

        auto mat = AssetManager::FindMaterialByName(matName);
        if (mat) {
            mat->SetVector2("TextureOffset", {x, y});
            mat->SetVector2("u_TextureOffset", {x, y});
        }
        return 0;
    }

    static int Lua_SetMaterialScalar(lua_State* L) {
        const char* matName = luaL_checkstring(L, 1);
        const char* paramName = luaL_checkstring(L, 2);
        float value = (float)luaL_checknumber(L, 3);

        auto mat = AssetManager::FindMaterialByName(matName);
        if (mat) {
            mat->SetScalar(paramName, value);
        }
        return 0;
    }

    static int Lua_SetMaterialVector2(lua_State* L) {
        const char* matName = luaL_checkstring(L, 1);
        const char* paramName = luaL_checkstring(L, 2);
        float x = (float)luaL_checknumber(L, 3);
        float y = (float)luaL_checknumber(L, 4);

        auto mat = AssetManager::FindMaterialByName(matName);
        if (mat) {
            mat->SetVector2(paramName, {x, y});
        }
        return 0;
    }

    static int Lua_SetMaterialVector3(lua_State* L) {
        const char* matName = luaL_checkstring(L, 1);
        const char* paramName = luaL_checkstring(L, 2);
        float x = (float)luaL_checknumber(L, 3);
        float y = (float)luaL_checknumber(L, 4);
        float z = (float)luaL_checknumber(L, 5);

        auto mat = AssetManager::FindMaterialByName(matName);
        if (mat) {
            mat->SetVector3(paramName, {x, y, z});
        }
        return 0;
    }

    static int Lua_SetMaterialVector4(lua_State* L) {
        const char* matName = luaL_checkstring(L, 1);
        const char* paramName = luaL_checkstring(L, 2);
        float x = (float)luaL_checknumber(L, 3);
        float y = (float)luaL_checknumber(L, 4);
        float z = (float)luaL_checknumber(L, 5);
        float w = (float)luaL_checknumber(L, 6);

        auto mat = AssetManager::FindMaterialByName(matName);
        if (mat) {
            mat->SetVector4(paramName, {x, y, z, w});
        }
        return 0;
    }

    static int Lua_GetRotation(lua_State* L) {
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<TransformComponent>()) {
            auto& rot = self->GetEntity().GetComponent<TransformComponent>().Rotation;
            lua_pushnumber(L, rot.x);
            lua_pushnumber(L, rot.y);
            lua_pushnumber(L, rot.z);
            return 3;
        }
        return 0;
    }

    static int Lua_SetRotation(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<TransformComponent>()) {
            auto& tc = self->GetEntity().GetComponent<TransformComponent>();
            tc.Rotation = { x, y, z };
            tc.DirtyTick++;
        }
        return 0;
    }

    static int Lua_GetScale(lua_State* L) {
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<TransformComponent>()) {
            auto& scale = self->GetEntity().GetComponent<TransformComponent>().Scale;
            lua_pushnumber(L, scale.x);
            lua_pushnumber(L, scale.y);
            lua_pushnumber(L, scale.z);
            return 3;
        }
        return 0;
    }

    static int Lua_SetScale(lua_State* L) {
        float x = (float)luaL_checknumber(L, 1);
        float y = (float)luaL_checknumber(L, 2);
        float z = (float)luaL_checknumber(L, 3);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<TransformComponent>()) {
            auto& tc = self->GetEntity().GetComponent<TransformComponent>();
            tc.Scale = { x, y, z };
            tc.DirtyTick++;
        }
        return 0;
    }

    static int Lua_SpawnPrefab(lua_State* L) {
        const char* prefabPath = luaL_checkstring(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            if (scene) {
                Entity spawned = scene->CreateEntityFromPrefab(prefabPath);
                if (spawned) {
                    lua_pushinteger(L, (lua_Integer)(uint32_t)spawned.GetHandle());
                    return 1;
                }
            }
        }
        lua_pushnil(L);
        return 1;
    }

    static int Lua_DestroyEntity(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            if (scene) {
                entt::entity handle = (entt::entity)entityId;
                if (scene->GetRegistry().valid(handle)) {
                    MessageQueue::Get().Push([scene, handle]() {
                        if (scene->GetRegistry().valid(handle)) {
                            scene->DestroyEntity({ handle, scene });
                        }
                    });
                }
            }
        }
        return 0;
    }

    static int Lua_SetActive(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        bool active = lua_toboolean(L, 2) != 0;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle)) {
                // 1. TagComponent IsVisible (renders/hides meshes & lights)
                if (scene->GetRegistry().all_of<TagComponent>(handle)) {
                    scene->GetRegistry().get<TagComponent>(handle).IsVisible = active;
                }

                // 2. NativeScriptComponent state (enables/disables ticking/updates)
                if (scene->GetRegistry().all_of<NativeScriptComponent>(handle)) {
                    auto& nsc = scene->GetRegistry().get<NativeScriptComponent>(handle);
                    nsc.Enabled = active;
                    if (nsc.Instance) {
                        nsc.Instance->SetEnabled(active);
                    }
                }
            }
        }
        return 0;
    }

    static int Lua_IsActive(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle)) {
                if (scene->GetRegistry().all_of<TagComponent>(handle)) {
                    lua_pushboolean(L, scene->GetRegistry().get<TagComponent>(handle).IsVisible);
                    return 1;
                }
            }
        }
        lua_pushboolean(L, false);
        return 1;
    }

    static int Lua_GetEntityPosition(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                auto& pos = scene->GetRegistry().get<TransformComponent>(handle).Translation;
                lua_pushnumber(L, pos.x);
                lua_pushnumber(L, pos.y);
                lua_pushnumber(L, pos.z);
                return 3;
            }
        }
        return 0;
    }

    static int Lua_SetEntityPosition(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        float x = (float)luaL_checknumber(L, 2);
        float y = (float)luaL_checknumber(L, 3);
        float z = (float)luaL_checknumber(L, 4);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                auto& tc = scene->GetRegistry().get<TransformComponent>(handle);
                tc.Translation.x = x;
                tc.Translation.y = y;
                tc.Translation.z = z;
                tc.SetDirty();
                scene->MarkSceneTransformDirty();
            }
        }
        return 0;
    }

    static int Lua_GetEntityRotation(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                auto& rot = scene->GetRegistry().get<TransformComponent>(handle).Rotation;
                lua_pushnumber(L, rot.x);
                lua_pushnumber(L, rot.y);
                lua_pushnumber(L, rot.z);
                return 3;
            }
        }
        return 0;
    }

    static int Lua_SetEntityRotation(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        float x = (float)luaL_checknumber(L, 2);
        float y = (float)luaL_checknumber(L, 3);
        float z = (float)luaL_checknumber(L, 4);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                auto& rot = scene->GetRegistry().get<TransformComponent>(handle).Rotation;
                rot.x = x;
                rot.y = y;
                rot.z = z;
            }
        }
        return 0;
    }

    static int Lua_GetEntityScale(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                auto& scale = scene->GetRegistry().get<TransformComponent>(handle).Scale;
                lua_pushnumber(L, scale.x);
                lua_pushnumber(L, scale.y);
                lua_pushnumber(L, scale.z);
                return 3;
            }
        }
        return 0;
    }

    static int Lua_SetEntityScale(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        float x = (float)luaL_checknumber(L, 2);
        float y = (float)luaL_checknumber(L, 3);
        float z = (float)luaL_checknumber(L, 4);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                auto& scale = scene->GetRegistry().get<TransformComponent>(handle).Scale;
                scale.x = x;
                scale.y = y;
                scale.z = z;
            }
        }
        return 0;
    }

    static int Lua_FindEntityByTag(lua_State* L) {
        const char* tag = luaL_checkstring(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            if (scene) {
                Entity ent = scene->FindEntityByTag(tag);
                if (ent) {
                    lua_pushinteger(L, (lua_Integer)(uint32_t)ent.GetHandle());
                    return 1;
                }
            }
        }
        lua_pushnil(L);
        return 1;
    }

    static int Lua_GetEntityTag(lua_State* L) {
        uint32_t entityId = (uint32_t)luaL_checkinteger(L, 1);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self) {
            auto scene = self->GetScene();
            entt::entity handle = (entt::entity)entityId;
            if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TagComponent>(handle)) {
                auto& tag = scene->GetRegistry().get<TagComponent>(handle).Tag;
                lua_pushstring(L, tag.c_str());
                return 1;
            }
        }
        lua_pushnil(L);
        return 1;
    }

    // --- IGUI Lua API ---

    static Ref<IGUIWidget> FindIGUIWidget(Ref<IGUIWidget> root, const std::string& name) {
        if (!root) return nullptr;
        if (root->GetName() == name) return root;
        for (auto& child : root->GetChildren()) {
            auto found = FindIGUIWidget(child, name);
            if (found) return found;
        }
        return nullptr;
    }

    static int Lua_IGUI_SetText(lua_State* L) {
        const char* widgetName = luaL_checkstring(L, 1);
        const char* text = luaL_checkstring(L, 2);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<UIComponent>()) {
            auto iguiRoot = self->GetEntity().GetComponent<UIComponent>().IGUIRoot;
            auto widget = FindIGUIWidget(iguiRoot, widgetName);
            if (widget) {
                if (auto txt = dynamic_pointer_cast<IGUIText>(widget)) {
                    txt->SetText(text);
                }
                else if (auto btn = dynamic_pointer_cast<IGUIButton>(widget)) {
                    btn->SetLabel(text);
                }
            }
        }
        return 0;
    }

    static int Lua_IGUI_OnClicked(lua_State* L) {
        const char* widgetName = luaL_checkstring(L, 1);
        if (!lua_isfunction(L, 2)) return 0;
        
        lua_pushvalue(L, 2);
        int funcRef = luaL_ref(L, LUA_REGISTRYINDEX);
        
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (self && self->GetEntity().HasComponent<UIComponent>()) {
            auto iguiRoot = self->GetEntity().GetComponent<UIComponent>().IGUIRoot;
            auto widget = FindIGUIWidget(iguiRoot, widgetName);
            if (widget) {
                if (auto btn = dynamic_pointer_cast<IGUIButton>(widget)) {
                    lua_State* state = L;
                    auto alive = self->m_Alive;
                    auto hasError = self->m_HasError;
                    LuaScript* selfPtr = self;
                    btn->SetOnClicked([state, funcRef, alive, hasError, selfPtr]() {
                        if (!*alive || *hasError) return;
                        LuaSelfGuard guard(state, selfPtr);
                        lua_rawgeti(state, LUA_REGISTRYINDEX, funcRef);
                        if (lua_pcall(state, 0, 0, 0) != LUA_OK) {
                            ENG_CORE_ERROR("Lua OnClicked Error: {0}", lua_tostring(state, -1));
                            lua_pop(state, 1);
                            *hasError = true;
                        }
                    });
                }
            }
        }
        return 0;
    }

    constexpr uint32_t Fnv1aHash(const char* str) {
        uint32_t hash = 2166136261u;
        while (*str) {
            hash ^= static_cast<uint8_t>(*str++);
            hash *= 16777619u;
        }
        return hash;
    }

    struct LuaUserdata {
        bool IsComponent = false;
        void* RawInstance = nullptr;
        Scene* ScenePtr = nullptr;
        entt::entity EntityID{ entt::null };
        uint32_t ComponentHash = 0;
    };

    struct ComponentDispatch {
        uint32_t Hash = 0;
        const char* Name = nullptr;
        void* (*Get)(entt::registry&, entt::entity) = nullptr;
        void* (*GetOrEmplace)(entt::registry&, entt::entity) = nullptr;
        bool (*Has)(const entt::registry&, entt::entity) = nullptr;
    };

    static const std::unordered_map<uint32_t, ComponentDispatch>& GetComponentDispatchTable() {
        static const std::unordered_map<uint32_t, ComponentDispatch> s_Table = []() {
            std::unordered_map<uint32_t, ComponentDispatch> table;
            ForEachComponent(AllComponents{}, [&]<typename T>() {
                uint32_t hash = Fnv1aHash(T::GetTypeName());
                ComponentDispatch d;
                d.Hash = hash;
                d.Name = T::GetTypeName();
                d.Get = [](entt::registry& reg, entt::entity ent) -> void* {
                    return reg.template any_of<T>(ent) ? &reg.template get<T>(ent) : nullptr;
                };
                d.GetOrEmplace = [](entt::registry& reg, entt::entity ent) -> void* {
                    if (!reg.template any_of<T>(ent)) {
                        reg.template emplace<T>(ent);
                    }
                    return &reg.template get<T>(ent);
                };
                d.Has = [](const entt::registry& reg, entt::entity ent) -> bool {
                    return reg.template any_of<T>(ent);
                };
                table[hash] = d;
            });
            return table;
        }();
        return s_Table;
    }

    static void* ResolveComponent(lua_State* L, const LuaUserdata& ud) {
        if (!ud.IsComponent) {
            return ud.RawInstance;
        }
        
        Scene* scene = ud.ScenePtr;
        if (!scene || !Scene::IsSceneActive(scene)) {
            luaL_error(L, "Attempt to access component from a destroyed Scene");
            return nullptr;
        }
        
        if (!scene->GetRegistry().valid(ud.EntityID)) {
            luaL_error(L, "Attempt to access component from a destroyed Entity");
            return nullptr;
        }
        
        const auto& table = GetComponentDispatchTable();
        auto it = table.find(ud.ComponentHash);
        if (it != table.end()) {
            void* compPtr = it->second.Get(scene->GetRegistry(), ud.EntityID);
            if (compPtr) return compPtr;
        }
        
        luaL_error(L, "Attempt to access component that has been removed from the Entity");
        return nullptr;
    }

    static int Lua_ClassDB_GC(lua_State* L) {
        LuaUserdata* ud = (LuaUserdata*)lua_touserdata(L, 1);
        if (ud) {
            ud->~LuaUserdata();
        }
        return 0;
    }

    static Variant GetLuaValueAsVariant(lua_State* L, int idx) {
        if (idx < 0 && idx > LUA_REGISTRYINDEX) {
            idx = lua_gettop(L) + idx + 1; // Convert relative index to absolute index
        }
        int type = lua_type(L, idx);
        switch (type) {
            case LUA_TNIL:
                return Variant();
            case LUA_TBOOLEAN:
                return Variant((bool)lua_toboolean(L, idx));
            case LUA_TNUMBER: {
                double num = lua_tonumber(L, idx);
                return Variant(num);
            }
            case LUA_TSTRING:
                return Variant(std::string(lua_tostring(L, idx)));
            case LUA_TLIGHTUSERDATA:
                return Variant(lua_touserdata(L, idx));
            case LUA_TUSERDATA: {
                LuaUserdata* ud = (LuaUserdata*)lua_touserdata(L, idx);
                if (ud) {
                    void* resolved = ResolveComponent(L, *ud);
                    return Variant(resolved);
                }
                return Variant(lua_touserdata(L, idx));
            }
            case LUA_TTABLE: {
                lua_getfield(L, idx, "x");
                lua_getfield(L, idx, "y");
                lua_getfield(L, idx, "z");
                lua_getfield(L, idx, "w");
                bool hasX = !lua_isnil(L, -4);
                bool hasY = !lua_isnil(L, -3);
                bool hasZ = !lua_isnil(L, -2);
                bool hasW = !lua_isnil(L, -1);
                
                Variant res;
                if (hasX && hasY && hasZ && hasW) {
                    res = Variant(glm::vec4(lua_tonumber(L, -4), lua_tonumber(L, -3), lua_tonumber(L, -2), lua_tonumber(L, -1)));
                } else if (hasX && hasY && hasZ) {
                    res = Variant(glm::vec3(lua_tonumber(L, -4), lua_tonumber(L, -3), lua_tonumber(L, -2)));
                } else if (hasX && hasY) {
                    res = Variant(glm::vec2(lua_tonumber(L, -4), lua_tonumber(L, -3)));
                } else {
                    res = Variant();
                }
                lua_pop(L, 4);
                return res;
            }
            default:
                return Variant();
        }
    }

    static void PushVariantToLua(lua_State* L, const Variant& val) {
        switch (val.VarType) {
            case Variant::Type::Nil:
                lua_pushnil(L);
                break;
            case Variant::Type::Bool:
                lua_pushboolean(L, val.Value.AsBool);
                break;
            case Variant::Type::Int:
                lua_pushinteger(L, val.Value.AsInt);
                break;
            case Variant::Type::Float:
                lua_pushnumber(L, val.Value.AsFloat);
                break;
            case Variant::Type::Double:
                lua_pushnumber(L, val.Value.AsDouble);
                break;
            case Variant::Type::Pointer:
                lua_pushlightuserdata(L, val.Value.AsPointer);
                break;
            case Variant::Type::String:
                lua_pushstring(L, val.Value.AsString);
                break;
            case Variant::Type::Vec2: {
                glm::vec2 v = val.Value.AsVec2;
                lua_createtable(L, 0, 2);
                lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
                lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
                break;
            }
            case Variant::Type::Vec3: {
                glm::vec3 v = val.Value.AsVec3;
                lua_createtable(L, 0, 3);
                lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
                lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
                lua_pushnumber(L, v.z); lua_setfield(L, -2, "z");
                break;
            }
            case Variant::Type::Vec4: {
                glm::vec4 v = val.Value.AsVec4;
                lua_createtable(L, 0, 4);
                lua_pushnumber(L, v.x); lua_setfield(L, -2, "x");
                lua_pushnumber(L, v.y); lua_setfield(L, -2, "y");
                lua_pushnumber(L, v.z); lua_setfield(L, -2, "z");
                lua_pushnumber(L, v.w); lua_setfield(L, -2, "w");
                break;
            }
        }
    }

    static int Lua_ClassDB_MethodDispatch(lua_State* L) {
        const char* className = lua_tostring(L, lua_upvalueindex(1));
        const char* methodName = lua_tostring(L, lua_upvalueindex(2));

        LuaUserdata* ud = (LuaUserdata*)lua_touserdata(L, 1);
        if (!ud) {
            return luaL_error(L, "Attempt to invoke method %s on invalid C++ instance", methodName ? methodName : "unknown");
        }
        void* instance = ResolveComponent(L, *ud);
        if (!instance) {
            return 0;
        }

        auto& db = ClassDB::Get();
        const auto& classes = db.GetClasses();
        auto it = classes.find(className);
        if (it == classes.end()) {
            return luaL_error(L, "Class %s is not registered in ClassDB", className);
        }
        auto mit = it->second.Methods.find(methodName);
        if (mit == it->second.Methods.end()) {
            return luaL_error(L, "Method %s is not found in Class %s", methodName, className);
        }

        int numArgs = lua_gettop(L) - 1;
        std::vector<Variant> args;
        if (numArgs > 0) {
            args.reserve(numArgs);
            for (int i = 0; i < numArgs; i++) {
                args.push_back(GetLuaValueAsVariant(L, i + 2));
            }
        }

        try {
            Variant result = mit->second.Invoker(instance, args);
            PushVariantToLua(L, result);
            return 1;
        } catch (const std::exception& e) {
            return luaL_error(L, "Error invoking method %s on class %s: %s", methodName, className, e.what());
        }
    }

    static int Lua_ClassDB_Index(lua_State* L) {
        LuaUserdata* ud = (LuaUserdata*)lua_touserdata(L, 1);
        if (!ud) {
            return luaL_error(L, "Attempt to index null or invalid C++ instance");
        }
        void* instance = ResolveComponent(L, *ud);
        if (!instance) {
            return 0;
        }

        const char* key = luaL_checkstring(L, 2);

        if (!lua_getmetatable(L, 1)) {
            return luaL_error(L, "Userdata has no metatable");
        }

        // Check if method is pre-registered on metatable
        lua_getfield(L, -1, key);
        if (!lua_isnil(L, -1)) {
            lua_remove(L, -2); // Remove metatable from stack, leaving method closure
            return 1;
        }
        lua_pop(L, 1); // Pop nil

        lua_getfield(L, -1, "__classname");
        const char* className = lua_tostring(L, -1);
        lua_pop(L, 2); // Pop __classname and metatable

        if (!className) {
            return luaL_error(L, "Attempt to index non-ClassDB userdata");
        }

        auto& db = ClassDB::Get();
        const auto& classes = db.GetClasses();
        auto it = classes.find(className);
        if (it == classes.end()) {
            return luaL_error(L, "Class %s is not registered in ClassDB", className);
        }

        const auto& classInfo = it->second;

        // Fallback for dynamically added methods
        auto mit = classInfo.Methods.find(key);
        if (mit != classInfo.Methods.end()) {
            lua_pushstring(L, className);
            lua_pushstring(L, key);
            lua_pushcclosure(L, Lua_ClassDB_MethodDispatch, 2);
            return 1;
        }

        auto pit = classInfo.Properties.find(key);
        if (pit != classInfo.Properties.end()) {
            try {
                Variant result = pit->second.Getter(instance);
                PushVariantToLua(L, result);
                return 1;
            } catch (const std::exception& e) {
                return luaL_error(L, "Error getting property %s on class %s: %s", key, className, e.what());
            }
        }

        lua_pushnil(L);
        return 1;
    }

    static int Lua_ClassDB_NewIndex(lua_State* L) {
        LuaUserdata* ud = (LuaUserdata*)lua_touserdata(L, 1);
        if (!ud) {
            return luaL_error(L, "Attempt to set property on null or invalid C++ instance");
        }
        void* instance = ResolveComponent(L, *ud);
        if (!instance) {
            return 0;
        }

        const char* key = luaL_checkstring(L, 2);

        if (!lua_getmetatable(L, 1)) {
            return luaL_error(L, "Userdata has no metatable");
        }
        lua_getfield(L, -1, "__classname");
        const char* className = lua_tostring(L, -1);
        lua_pop(L, 2);

        if (!className) {
            return luaL_error(L, "Attempt to set property on non-ClassDB userdata");
        }

        auto& db = ClassDB::Get();
        const auto& classes = db.GetClasses();
        auto it = classes.find(className);
        if (it == classes.end()) {
            return luaL_error(L, "Class %s is not registered in ClassDB", className);
        }

        const auto& classInfo = it->second;
        auto pit = classInfo.Properties.find(key);
        if (pit == classInfo.Properties.end()) {
            return luaL_error(L, "Property %s is not found on class %s", key, className);
        }

        Variant val = GetLuaValueAsVariant(L, 3);
        try {
            pit->second.Setter(instance, val);
            return 0;
        } catch (const std::exception& e) {
            return luaL_error(L, "Error setting property %s on class %s: %s", key, className, e.what());
        }
    }

    static void EnsureClassDBMetatable(lua_State* L, const std::string& className) {
        std::string metaName = "ClassDB_Meta_" + className;
        int created = luaL_newmetatable(L, metaName.c_str());
        if (created) {
            lua_pushstring(L, className.c_str());
            lua_setfield(L, -2, "__classname");

            lua_pushcfunction(L, Lua_ClassDB_Index);
            lua_setfield(L, -2, "__index");

            lua_pushcfunction(L, Lua_ClassDB_NewIndex);
            lua_setfield(L, -2, "__newindex");

            lua_pushcfunction(L, Lua_ClassDB_GC);
            lua_setfield(L, -2, "__gc");
        }

        auto& db = ClassDB::Get();
        const auto& classes = db.GetClasses();
        auto it = classes.find(className);
        if (it != classes.end()) {
            for (const auto& [methodName, methodInfo] : it->second.Methods) {
                lua_pushstring(L, className.c_str());
                lua_pushstring(L, methodName.c_str());
                lua_pushcclosure(L, Lua_ClassDB_MethodDispatch, 2);
                lua_setfield(L, -2, methodName.c_str());
            }
        }
        lua_pop(L, 1);
    }

    static void PushClassDBInstance(lua_State* L, const std::string& className, void* instance) {
        if (!instance) {
            lua_pushnil(L);
            return;
        }
        EnsureClassDBMetatable(L, className);
        LuaUserdata* ud = (LuaUserdata*)lua_newuserdata(L, sizeof(LuaUserdata));
        new (ud) LuaUserdata(); // Placement new
        ud->IsComponent = false;
        ud->RawInstance = instance;
        
        std::string metaName = "ClassDB_Meta_" + className;
        luaL_setmetatable(L, metaName.c_str());
    }

    static void PushCachedClassDBInstance(lua_State* L, const std::string& className, uint32_t entID, uint32_t targetHash, void* instance, Scene* scene, entt::entity ent) {
        if (!instance) {
            lua_pushnil(L);
            return;
        }

        lua_getfield(L, LUA_REGISTRYINDEX, "ECS_Component_Cache");
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            
            lua_pushvalue(L, -1);
            lua_setfield(L, LUA_REGISTRYINDEX, "ECS_Component_Cache");
        }

        lua_pushinteger(L, entID);
        lua_gettable(L, -2);
        if (lua_isnil(L, -1)) {
            lua_pop(L, 1);
            lua_newtable(L);
            
            lua_newtable(L);
            lua_pushstring(L, "v");
            lua_setfield(L, -2, "__mode");
            lua_setmetatable(L, -2);
            
            lua_pushinteger(L, entID);
            lua_pushvalue(L, -2);
            lua_settable(L, -4);
        }

        lua_pushinteger(L, targetHash);
        lua_gettable(L, -2);
        if (!lua_isnil(L, -1)) {
            lua_replace(L, -3);
            lua_pop(L, 2);
            return;
        }

        lua_pop(L, 1);

        EnsureClassDBMetatable(L, className);
        LuaUserdata* ud = (LuaUserdata*)lua_newuserdata(L, sizeof(LuaUserdata));
        new (ud) LuaUserdata(); // Placement new
        ud->IsComponent = true;
        ud->ScenePtr = scene;
        ud->EntityID = ent;
        ud->ComponentHash = targetHash;

        std::string metaName = "ClassDB_Meta_" + className;
        luaL_setmetatable(L, metaName.c_str());

        lua_pushinteger(L, targetHash);
        lua_pushvalue(L, -2);
        lua_settable(L, -4);

        lua_replace(L, -3);
        lua_pop(L, 1);
    }

    static void RegisterRuntimeReflectionRegistry(lua_State* L) {
        auto& db = ClassDB::Get();
        const auto& classes = db.GetClasses();

        for (const auto& [name, classInfo] : classes) {
            EnsureClassDBMetatable(L, name);
        }
    }

    static int Lua_ECS_GetComponent(lua_State* L) {
        uint32_t entID = (uint32_t)luaL_checkinteger(L, 1);
        const char* compName = luaL_checkstring(L, 2);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        auto* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (!self) {
            lua_pushnil(L);
            return 1;
        }

        auto scene = self->GetEntity().GetScene();
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }

        auto ent = (entt::entity)entID;
        if (!scene->GetRegistry().valid(ent)) {
            lua_pushnil(L);
            return 1;
        }

        uint32_t targetHash = Fnv1aHash(compName);
        void* compPtr = nullptr;
        const auto& table = GetComponentDispatchTable();
        auto it = table.find(targetHash);
        if (it != table.end()) {
            compPtr = it->second.Get(scene->GetRegistry(), ent);
        }

        if (compPtr) {
            PushCachedClassDBInstance(L, compName, entID, targetHash, compPtr, scene, ent);
        } else {
            lua_pushnil(L);
        }
        return 1;
    }

    static int Lua_ECS_AddComponent(lua_State* L) {
        uint32_t entID = (uint32_t)luaL_checkinteger(L, 1);
        const char* compName = luaL_checkstring(L, 2);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        auto* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (!self) {
            lua_pushnil(L);
            return 1;
        }

        auto scene = self->GetEntity().GetScene();
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }

        auto ent = (entt::entity)entID;
        if (!scene->GetRegistry().valid(ent)) {
            lua_pushnil(L);
            return 1;
        }

        uint32_t targetHash = Fnv1aHash(compName);
        void* compPtr = nullptr;
        const auto& table = GetComponentDispatchTable();
        auto it = table.find(targetHash);
        if (it != table.end()) {
            compPtr = it->second.GetOrEmplace(scene->GetRegistry(), ent);
        }

        if (compPtr) {
            PushCachedClassDBInstance(L, compName, entID, targetHash, compPtr, scene, ent);
        } else {
            lua_pushnil(L);
        }
        return 1;
    }

    static int Lua_ECS_HasComponent(lua_State* L) {
        uint32_t entID = (uint32_t)luaL_checkinteger(L, 1);
        const char* compName = luaL_checkstring(L, 2);

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        auto* self = (LuaScript*)lua_touserdata(L, -1);
        lua_pop(L, 1);

        if (!self) {
            lua_pushboolean(L, false);
            return 1;
        }

        auto scene = self->GetEntity().GetScene();
        if (!scene) {
            lua_pushboolean(L, false);
            return 1;
        }

        auto ent = (entt::entity)entID;
        if (!scene->GetRegistry().valid(ent)) {
            lua_pushboolean(L, false);
            return 1;
        }

        uint32_t targetHash = Fnv1aHash(compName);
        bool hasComp = false;
        const auto& table = GetComponentDispatchTable();
        auto it = table.find(targetHash);
        if (it != table.end()) {
            hasComp = it->second.Has(scene->GetRegistry(), ent);
        }

        lua_pushboolean(L, hasComp);
        return 1;
    }

    static void SetupGlobalLuaState(lua_State* L) {
        // Register API functions
        lua_register(L, "Log", Lua_Log);
        lua_register(L, "GetPosition", Lua_GetPosition);
        lua_register(L, "SetPosition", Lua_SetPosition);
        lua_register(L, "GetRotation", Lua_GetRotation);
        lua_register(L, "SetRotation", Lua_SetRotation);
        lua_register(L, "GetScale", Lua_GetScale);
        lua_register(L, "SetScale", Lua_SetScale);
        
        lua_register(L, "SpawnPrefab", Lua_SpawnPrefab);
        lua_register(L, "DestroyEntity", Lua_DestroyEntity);
        lua_register(L, "SetActive", Lua_SetActive);
        lua_register(L, "IsActive", Lua_IsActive);
        
        lua_register(L, "GetEntityPosition", Lua_GetEntityPosition);
        lua_register(L, "SetEntityPosition", Lua_SetEntityPosition);
        lua_register(L, "GetEntityRotation", Lua_GetEntityRotation);
        lua_register(L, "SetEntityRotation", Lua_SetEntityRotation);
        lua_register(L, "GetEntityScale", Lua_GetEntityScale);
        lua_register(L, "SetEntityScale", Lua_SetEntityScale);
        
        lua_register(L, "FindEntityByTag", Lua_FindEntityByTag);
        lua_register(L, "GetEntityTag", Lua_GetEntityTag);
        
        lua_register(L, "IGUI_SetText", Lua_IGUI_SetText);
        lua_register(L, "IGUI_OnClicked", Lua_IGUI_OnClicked);

        // Material API
        lua_register(L, "SetMaterialTextureOffset", Lua_SetMaterialTextureOffset);
        lua_register(L, "SetMaterialScalar", Lua_SetMaterialScalar);
        lua_register(L, "SetMaterialVector2", Lua_SetMaterialVector2);
        lua_register(L, "SetMaterialVector3", Lua_SetMaterialVector3);
        lua_register(L, "SetMaterialVector4", Lua_SetMaterialVector4);

        // Save / Load Game API
        lua_register(L, "SaveGame", Lua_SaveGame);
        lua_register(L, "LoadGame", Lua_LoadGame);

        // Skeletal Animation API
        lua_register(L, "PlayAnimation", Lua_PlayAnimation);
        lua_register(L, "CrossFadeAnimation", Lua_CrossFadeAnimation);
        lua_register(L, "SetAnimationSpeed", Lua_SetAnimationSpeed);
        lua_register(L, "SetInertializationEnabled", Lua_SetInertializationEnabled);
        lua_register(L, "PlayUpperBodyLayer", Lua_PlayUpperBodyLayer);
        lua_register(L, "ClearUpperBodyLayer", Lua_ClearUpperBodyLayer);
        lua_register(L, "TriggerHitReaction", Lua_TriggerHitReaction);
        lua_register(L, "SetMotionMatchingEnabled", Lua_SetMotionMatchingEnabled);
        lua_register(L, "AddMotionPose", Lua_AddMotionPose);
        lua_register(L, "UpdateMotionMatching", Lua_UpdateMotionMatching);
        lua_register(L, "SetRootMotionEnabled", Lua_SetRootMotionEnabled);
        lua_register(L, "ConsumeRootMotionDelta", Lua_ConsumeRootMotionDelta);
        lua_register(L, "SetBlendWeight", Lua_SetBlendWeight);
        lua_register(L, "SetAimOffset", Lua_SetAimOffset);
        lua_register(L, "GetSocketPosition", Lua_GetSocketPosition);

        // Collider Size & Offset API
        lua_register(L, "SetBoxColliderSize", Lua_SetBoxColliderSize);
        lua_register(L, "SetCapsuleColliderSize", Lua_SetCapsuleColliderSize);
        lua_register(L, "SetBoxColliderOffset", Lua_SetBoxColliderOffset);
        lua_register(L, "SetCapsuleColliderOffset", Lua_SetCapsuleColliderOffset);

        // Input Table
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Input_IsKeyPressed);
        lua_setfield(L, -2, "IsKeyPressed");
        lua_pushcfunction(L, Lua_Input_IsKeyJustPressed);
        lua_setfield(L, -2, "IsKeyJustPressed");
        lua_pushcfunction(L, Lua_Input_IsGamepadButtonPressed);
        lua_setfield(L, -2, "IsGamepadButtonPressed");
        lua_pushcfunction(L, Lua_Input_GetGamepadAxis);
        lua_setfield(L, -2, "GetGamepadAxis");
        lua_pushcfunction(L, Lua_Input_IsGamepadConnected);
        lua_setfield(L, -2, "IsGamepadConnected");
        lua_pushcfunction(L, Lua_Input_GetGamepadName);
        lua_setfield(L, -2, "GetGamepadName");
        lua_pushcfunction(L, Lua_Input_AddActionMapping);
        lua_setfield(L, -2, "AddActionMapping");
        lua_pushcfunction(L, Lua_Input_IsActionPressed);
        lua_setfield(L, -2, "IsActionPressed");
        lua_pushcfunction(L, Lua_Input_AddGamepadActionMapping);
        lua_setfield(L, -2, "AddGamepadActionMapping");
        lua_pushcfunction(L, Lua_Input_AddAxisMapping);
        lua_setfield(L, -2, "AddAxisMapping");
        lua_pushcfunction(L, Lua_Input_GetAxisValue);
        lua_setfield(L, -2, "GetAxisValue");
        lua_pushcfunction(L, Lua_Input_AddGamepadAxisMapping);
        lua_setfield(L, -2, "AddGamepadAxisMapping");
        lua_pushcfunction(L, Lua_Input_ClearActionMapping);
        lua_setfield(L, -2, "ClearActionMapping");
        lua_pushcfunction(L, Lua_Input_GetActionKeys);
        lua_setfield(L, -2, "GetActionKeys");
        lua_pushcfunction(L, Lua_Input_GetActionGamepadButtons);
        lua_setfield(L, -2, "GetActionGamepadButtons");
        lua_pushcfunction(L, Lua_Input_ClearAxisMapping);
        lua_setfield(L, -2, "ClearAxisMapping");
        lua_pushcfunction(L, Lua_Input_GetAxisMappings);
        lua_setfield(L, -2, "GetAxisMappings");
        lua_setglobal(L, "Input");

        // Register Sky API
        RegisterSkyAPI(L);

        // KeyCode Table
        lua_newtable(L);
        lua_pushinteger(L, (int)KeyCode::Space); lua_setfield(L, -2, "Space");
        lua_pushinteger(L, (int)KeyCode::W); lua_setfield(L, -2, "W");
        lua_pushinteger(L, (int)KeyCode::A); lua_setfield(L, -2, "A");
        lua_pushinteger(L, (int)KeyCode::S); lua_setfield(L, -2, "S");
        lua_pushinteger(L, (int)KeyCode::D); lua_setfield(L, -2, "D");
        lua_pushinteger(L, (int)KeyCode::Up); lua_setfield(L, -2, "Up");
        lua_pushinteger(L, (int)KeyCode::Down); lua_setfield(L, -2, "Down");
        lua_pushinteger(L, (int)KeyCode::Left); lua_setfield(L, -2, "Left");
        lua_pushinteger(L, (int)KeyCode::Right); lua_setfield(L, -2, "Right");
        lua_pushinteger(L, (int)KeyCode::Escape); lua_setfield(L, -2, "Escape");
        lua_setglobal(L, "KeyCode");

        // GamepadButton Table
        lua_newtable(L);
        lua_pushinteger(L, (int)GamepadButton::A); lua_setfield(L, -2, "A");
        lua_pushinteger(L, (int)GamepadButton::B); lua_setfield(L, -2, "B");
        lua_pushinteger(L, (int)GamepadButton::X); lua_setfield(L, -2, "X");
        lua_pushinteger(L, (int)GamepadButton::Y); lua_setfield(L, -2, "Y");
        lua_pushinteger(L, (int)GamepadButton::LeftBumper); lua_setfield(L, -2, "LeftBumper");
        lua_pushinteger(L, (int)GamepadButton::RightBumper); lua_setfield(L, -2, "RightBumper");
        lua_pushinteger(L, (int)GamepadButton::Back); lua_setfield(L, -2, "Back");
        lua_pushinteger(L, (int)GamepadButton::Start); lua_setfield(L, -2, "Start");
        lua_pushinteger(L, (int)GamepadButton::Guide); lua_setfield(L, -2, "Guide");
        lua_pushinteger(L, (int)GamepadButton::LeftThumb); lua_setfield(L, -2, "LeftThumb");
        lua_pushinteger(L, (int)GamepadButton::RightThumb); lua_setfield(L, -2, "RightThumb");
        lua_pushinteger(L, (int)GamepadButton::DPadUp); lua_setfield(L, -2, "DPadUp");
        lua_pushinteger(L, (int)GamepadButton::DPadRight); lua_setfield(L, -2, "DPadRight");
        lua_pushinteger(L, (int)GamepadButton::DPadDown); lua_setfield(L, -2, "DPadDown");
        lua_pushinteger(L, (int)GamepadButton::DPadLeft); lua_setfield(L, -2, "DPadLeft");
        lua_setglobal(L, "GamepadButton");

        // GamepadAxis Table
        lua_newtable(L);
        lua_pushinteger(L, (int)GamepadAxis::LeftX); lua_setfield(L, -2, "LeftX");
        lua_pushinteger(L, (int)GamepadAxis::LeftY); lua_setfield(L, -2, "LeftY");
        lua_pushinteger(L, (int)GamepadAxis::RightX); lua_setfield(L, -2, "RightX");
        lua_pushinteger(L, (int)GamepadAxis::RightY); lua_setfield(L, -2, "RightY");
        lua_pushinteger(L, (int)GamepadAxis::LeftTrigger); lua_setfield(L, -2, "LeftTrigger");
        lua_pushinteger(L, (int)GamepadAxis::RightTrigger); lua_setfield(L, -2, "RightTrigger");
        lua_setglobal(L, "GamepadAxis");

        // Register Character/Physics methods
        lua_register(L, "Jump", Lua_Character_Jump);
        lua_register(L, "SetVelocity", Lua_Character_SetVelocity);
        lua_register(L, "Raycast", Lua_Physics_Raycast);

        // Physics Table
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Physics_Raycast);
        lua_setfield(L, -2, "Raycast");
        lua_setglobal(L, "Physics");

        // ECS Table
        lua_newtable(L);
        lua_pushcfunction(L, Lua_ECS_Query);
        lua_setfield(L, -2, "Query");
        lua_pushcfunction(L, Lua_ECS_GetComponent);
        lua_setfield(L, -2, "GetComponent");
        lua_pushcfunction(L, Lua_ECS_AddComponent);
        lua_setfield(L, -2, "AddComponent");
        lua_pushcfunction(L, Lua_ECS_HasComponent);
        lua_setfield(L, -2, "HasComponent");
        lua_setglobal(L, "ECS");

        // Register all ClassDB classes, methods, and properties automatically!
        RegisterRuntimeReflectionRegistry(L);
        RegisterLuaGameplayBindings(L);
    }

    LuaScript::LuaScript(const std::string& filePath)
        : m_FilePath(ResolveLuaProjectPath(filePath))
    {
        m_Alive = std::make_shared<bool>(true);
        m_HasError = std::make_shared<bool>(false);
        m_EnvRef = LUA_REFNIL;
        m_OnCreateRef = LUA_REFNIL;
        m_OnUpdateRef = LUA_REFNIL;
        m_OnFixedUpdateRef = LUA_REFNIL;
        m_OnDestroyRef = LUA_REFNIL;

        L = GetGlobalLuaState();
        std::error_code ec;
        m_LastWriteTime = std::filesystem::exists(m_FilePath, ec) ? std::filesystem::last_write_time(m_FilePath, ec) : std::filesystem::file_time_type();

        CreateEnvironmentTable();
    }

    void LuaScript::CreateEnvironmentTable() {
        lua_newtable(L); // [ env ]

        lua_newtable(L); // [ env, meta ]
        lua_getglobal(L, "_G"); // [ env, meta, _G ]
        lua_setfield(L, -2, "__index"); // meta.__index = _G -> [ env, meta ]
        lua_setmetatable(L, -2); // env.__metatable = meta -> [ env ]

        m_EnvRef = luaL_ref(L, LUA_REGISTRYINDEX); // registry[m_EnvRef] = env
    }

    void LuaScript::ClearCachedRefs() {
        if (L && L == s_GlobalLuaState) {
            if (m_OnCreateRef != LUA_REFNIL) {
                luaL_unref(L, LUA_REGISTRYINDEX, m_OnCreateRef);
                m_OnCreateRef = LUA_REFNIL;
            }
            if (m_OnUpdateRef != LUA_REFNIL) {
                luaL_unref(L, LUA_REGISTRYINDEX, m_OnUpdateRef);
                m_OnUpdateRef = LUA_REFNIL;
            }
            if (m_OnFixedUpdateRef != LUA_REFNIL) {
                luaL_unref(L, LUA_REGISTRYINDEX, m_OnFixedUpdateRef);
                m_OnFixedUpdateRef = LUA_REFNIL;
            }
            if (m_OnDestroyRef != LUA_REFNIL) {
                luaL_unref(L, LUA_REGISTRYINDEX, m_OnDestroyRef);
                m_OnDestroyRef = LUA_REFNIL;
            }
        } else {
            m_OnCreateRef = LUA_REFNIL;
            m_OnUpdateRef = LUA_REFNIL;
            m_OnFixedUpdateRef = LUA_REFNIL;
            m_OnDestroyRef = LUA_REFNIL;
        }
    }

    LuaScript::~LuaScript() {
        if (m_Alive) *m_Alive = false;
        if (L && L == s_GlobalLuaState) {
            ClearCachedRefs();
            if (m_EnvRef != LUA_REFNIL) {
                luaL_unref(L, LUA_REGISTRYINDEX, m_EnvRef);
                m_EnvRef = LUA_REFNIL;
            }
        }
    }

    void LuaScript::OnCreate() {
        if (*m_HasError) return;

        LuaSelfGuard guard(L, this);

        // Retrieve env table
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // Set 'Entity' table inside our environment table
        auto entity = GetEntity();
        lua_newtable(L); // [ env, entityTable ]
        lua_pushnumber(L, (uint32_t)entity.GetHandle()); // [ env, entityTable, id ]
        lua_setfield(L, -2, "id"); // entityTable.id = id -> [ env, entityTable ]
        lua_setfield(L, -2, "Entity"); // env.Entity = entityTable -> [ env ]

        // Load file as chunk (disk first, VFS/pak fallback)
        int loadResult = LUA_ERRFILE;
        std::error_code ec;
        if (std::filesystem::exists(m_FilePath, ec)) {
            loadResult = luaL_loadfile(L, m_FilePath.c_str());
        } else {
            std::vector<uint8_t> scriptBytes = VFS::ReadFile(m_FilePath);
            if (!scriptBytes.empty()) {
                std::string chunkName = "@" + m_FilePath;
                loadResult = luaL_loadbuffer(L, reinterpret_cast<const char*>(scriptBytes.data()), scriptBytes.size(), chunkName.c_str());
            } else {
                lua_pushfstring(L, "cannot open %s: No such file or pak entry", m_FilePath.c_str());
            }
        }
        if (loadResult != LUA_OK) { // [ env, chunk_or_err ]
            const char* error = lua_tostring(L, -1);
            ENG_CORE_ERROR("Lua Load Error: {0}", error);
            lua_pop(L, 2); // pop error and env
            *m_HasError = true;
            return;
        } // [ env, chunk ]

        // Bind chunk to env table as its _ENV
        lua_pushvalue(L, -2); // [ env, chunk, env ]
        lua_setupvalue(L, -2, 1); // [ env, chunk ]

        // Execute the chunk
        if (lua_pcall(L, 0, 0, 0) != LUA_OK) { // [ env, err ]
            const char* error = lua_tostring(L, -1);
            ENG_CORE_ERROR("Lua Execution Error: {0}", error);
            lua_pop(L, 2); // pop error and env
            *m_HasError = true;
            return;
        } // [ env ]

        // Cache and reference standard Lua callbacks
        lua_getfield(L, -1, "OnCreate"); // [ env, OnCreate_func_or_nil ]
        if (lua_isfunction(L, -1)) {
            m_OnCreateRef = luaL_ref(L, LUA_REGISTRYINDEX); // registry[m_OnCreateRef] = OnCreate_func -> [ env ]
        } else {
            lua_pop(L, 1);
        }

        lua_getfield(L, -1, "OnUpdate"); // [ env, OnUpdate_func_or_nil ]
        if (lua_isfunction(L, -1)) {
            m_OnUpdateRef = luaL_ref(L, LUA_REGISTRYINDEX); // registry[m_OnUpdateRef] = OnUpdate_func -> [ env ]
        } else {
            lua_pop(L, 1);
        }

        lua_getfield(L, -1, "OnFixedUpdate"); // [ env, OnFixedUpdate_func_or_nil ]
        if (lua_isfunction(L, -1)) {
            m_OnFixedUpdateRef = luaL_ref(L, LUA_REGISTRYINDEX);
        } else {
            lua_pop(L, 1);
        }

        lua_getfield(L, -1, "OnDestroy"); // [ env, OnDestroy_func_or_nil ]
        if (lua_isfunction(L, -1)) {
            m_OnDestroyRef = luaL_ref(L, LUA_REGISTRYINDEX); // registry[m_OnDestroyRef] = OnDestroy_func -> [ env ]
        } else {
            lua_pop(L, 1);
        }

        // Run OnCreate if found
        if (m_OnCreateRef != LUA_REFNIL) {
            auto hasError = m_HasError;
            lua_rawgeti(L, LUA_REGISTRYINDEX, m_OnCreateRef); // [ OnCreate_func ]
            if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnCreate Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        }

        lua_pop(L, 1); // pop env
    }

    void LuaScript::TriggerReload() {
        if (!L || L != s_GlobalLuaState) return;
        ENG_CORE_INFO("LuaScript: Event-driven hot-reloading triggered for '{}'", m_FilePath);
        *m_HasError = false;
        ClearCachedRefs();
        if (m_EnvRef != LUA_REFNIL) {
            luaL_unref(L, LUA_REGISTRYINDEX, m_EnvRef);
            m_EnvRef = LUA_REFNIL;
        }
        CreateEnvironmentTable();
        OnCreate();
    }

    void LuaScript::OnUpdate(float deltaTime) {
        if (*m_HasError || !L || L != s_GlobalLuaState) return;

        if (m_OnUpdateRef != LUA_REFNIL) {
            auto hasError = m_HasError;
            LuaSelfGuard guard(L, this);
            lua_rawgeti(L, LUA_REGISTRYINDEX, m_OnUpdateRef); // [ OnUpdate_func ]
            lua_pushnumber(L, deltaTime); // [ OnUpdate_func, dt ]
            if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnUpdate Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        }
    }

    void LuaScript::OnFixedUpdate(float fixedDeltaTime) {
        if (*m_HasError || !L || L != s_GlobalLuaState) return;

        if (m_OnFixedUpdateRef != LUA_REFNIL) {
            auto hasError = m_HasError;
            LuaSelfGuard guard(L, this);
            lua_rawgeti(L, LUA_REGISTRYINDEX, m_OnFixedUpdateRef);
            lua_pushnumber(L, fixedDeltaTime);
            if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnFixedUpdate Error: {0}", error ? error : "unknown");
                lua_pop(L, 1);
                *hasError = true;
            }
        }
    }

    void LuaScript::OnDestroy() {
        if (*m_HasError || !L || L != s_GlobalLuaState) return;

        if (m_OnDestroyRef != LUA_REFNIL) {
            auto hasError = m_HasError;
            LuaSelfGuard guard(L, this);
            lua_rawgeti(L, LUA_REGISTRYINDEX, m_OnDestroyRef); // [ OnDestroy_func ]
            if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnDestroy Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        }
    }

    void LuaScript::CallMethod(const std::string& methodName) {
        if (*m_HasError || !L || L != s_GlobalLuaState || m_EnvRef == LUA_REFNIL) return;

        auto hasError = m_HasError;
        LuaSelfGuard guard(L, this);

        // Retrieve env table
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // Get function from env table
        lua_getfield(L, -1, methodName.c_str()); // [ env, func_or_nil ]
        if (lua_isfunction(L, -1)) {
            if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua Error calling {0}: {1}", methodName, error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        } else {
            lua_pop(L, 1); // pop nil/non-func
        }

        lua_pop(L, 1); // pop env
    }

    void LuaScript::OnCollisionBegin(Entity other) {
        if (*m_HasError || !L || L != s_GlobalLuaState || m_EnvRef == LUA_REFNIL) return;

        auto hasError = m_HasError;
        LuaSelfGuard guard(L, this);

        // Retrieve env table
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // Get function from env table
        lua_getfield(L, -1, "OnCollisionBegin"); // [ env, OnCollisionBegin_func_or_nil ]
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 1); // pop nil/non-func
            lua_getfield(L, -1, "OnCollisionEnter"); // [ env, OnCollisionEnter_func_or_nil ]
        }

        if (lua_isfunction(L, -1)) {
            lua_pushinteger(L, (lua_Integer)(uint32_t)other.GetHandle()); // [ env, func, other_id ]

            if (lua_pcall(L, 1, 0, 0) != LUA_OK) { // [ env, err ]
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnCollisionBegin Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        } else {
            lua_pop(L, 1); // pop nil/non-func
        }

        lua_pop(L, 1); // pop env
    }

    void LuaScript::OnCollisionEnd(Entity other) {
        if (*m_HasError || !L || L != s_GlobalLuaState || m_EnvRef == LUA_REFNIL) return;

        auto hasError = m_HasError;
        LuaSelfGuard guard(L, this);

        // Retrieve env table
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // Get function from env table
        lua_getfield(L, -1, "OnCollisionEnd"); // [ env, OnCollisionEnd_func_or_nil ]
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 1); // pop nil/non-func
            lua_getfield(L, -1, "OnCollisionExit"); // [ env, OnCollisionExit_func_or_nil ]
        }

        if (lua_isfunction(L, -1)) {
            lua_pushinteger(L, (lua_Integer)(uint32_t)other.GetHandle()); // [ env, func, other_id ]

            if (lua_pcall(L, 1, 0, 0) != LUA_OK) { // [ env, err ]
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnCollisionEnd Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        } else {
            lua_pop(L, 1); // pop nil/non-func
        }

        lua_pop(L, 1); // pop env
    }

    void LuaScript::OnTriggerEnter(Entity other) {
        if (*m_HasError || !L || L != s_GlobalLuaState || m_EnvRef == LUA_REFNIL) return;

        auto hasError = m_HasError;
        LuaSelfGuard guard(L, this);

        // Retrieve env table
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // Get function from env table
        lua_getfield(L, -1, "OnTriggerEnter"); // [ env, OnTriggerEnter_func_or_nil ]

        if (lua_isfunction(L, -1)) {
            lua_pushinteger(L, (lua_Integer)(uint32_t)other.GetHandle()); // [ env, func, other_id ]

            if (lua_pcall(L, 1, 0, 0) != LUA_OK) { // [ env, err ]
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnTriggerEnter Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        } else {
            lua_pop(L, 1); // pop nil/non-func
        }

        lua_pop(L, 1); // pop env
    }

    void LuaScript::OnAnimNotify(const AnimNotifyEvent& notify) {
        if (*m_HasError || !L || L != s_GlobalLuaState || m_EnvRef == LUA_REFNIL) return;

        auto alive = m_Alive;
        auto hasError = m_HasError;
        LuaSelfGuard guard(L, this);

        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // 1. Dispatch generic OnAnimNotify(notifyName, payload)
        lua_getfield(L, -1, "OnAnimNotify");
        if (lua_isfunction(L, -1)) {
            lua_pushstring(L, notify.Name.c_str());
            lua_pushstring(L, notify.Payload.c_str());
            if (lua_pcall(L, 2, 0, 0) != LUA_OK) {
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnAnimNotify Error: {0}", error ? error : "unknown");
                lua_pop(L, 1);
                *hasError = true;
            }
        } else {
            lua_pop(L, 1);
        }

        // 2. Also allow direct handler named after notify (e.g. function Footstep_Left(payload))
        if (*alive && !*hasError && !notify.Name.empty()) {
            lua_getfield(L, -1, notify.Name.c_str());
            if (lua_isfunction(L, -1)) {
                lua_pushstring(L, notify.Payload.c_str());
                if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
                    const char* error = lua_tostring(L, -1);
                    ENG_CORE_ERROR("Lua AnimNotify '{}' Error: {}", notify.Name, error ? error : "unknown");
                    lua_pop(L, 1);
                    *hasError = true;
                }
            } else {
                lua_pop(L, 1);
            }
        }

        lua_pop(L, 1); // pop env
    }

    void LuaScript::OnTriggerExit(Entity other) {
        if (*m_HasError || !L || L != s_GlobalLuaState || m_EnvRef == LUA_REFNIL) return;

        auto hasError = m_HasError;
        LuaSelfGuard guard(L, this);

        // Retrieve env table
        lua_rawgeti(L, LUA_REGISTRYINDEX, m_EnvRef); // [ env ]

        // Get function from env table
        lua_getfield(L, -1, "OnTriggerExit"); // [ env, OnTriggerExit_func_or_nil ]

        if (lua_isfunction(L, -1)) {
            lua_pushinteger(L, (lua_Integer)(uint32_t)other.GetHandle()); // [ env, func, other_id ]

            if (lua_pcall(L, 1, 0, 0) != LUA_OK) { // [ env, err ]
                const char* error = lua_tostring(L, -1);
                ENG_CORE_ERROR("Lua OnTriggerExit Error: {0}", error ? error : "unknown");
                lua_pop(L, 1); // pop error
                *hasError = true;
            }
        } else {
            lua_pop(L, 1); // pop nil/non-func
        }

        lua_pop(L, 1); // pop env
    }

}