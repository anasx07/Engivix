#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/Audio/AudioCue.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/MessageQueue.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Input.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/Gameplay/VehicleRigScript.h"
#include "Gameplay/GameplayRuntimeHelpers.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string_view>

extern "C" {
    #include "lua.h"
    #include "lualib.h"
    #include "lauxlib.h"
}
#include <fstream>
#include <mutex>
#include <unordered_map>
#include <vector>
#ifdef _WIN32
#include <Windows.h>
#endif

namespace Engivix {

    namespace {
        std::mutex& GetLuaUIBindingsMutex() {
            static std::mutex s_Mutex;
            return s_Mutex;
        }

        std::unordered_map<std::string, std::string>& GetLuaUIStringBindings() {
            static std::unordered_map<std::string, std::string> s_Strings;
            return s_Strings;
        }

        std::unordered_map<std::string, float>& GetLuaUIFloatBindings() {
            static std::unordered_map<std::string, float> s_Floats;
            return s_Floats;
        }

        inline bool IsFiniteVec3(const glm::vec3& v) noexcept {
            return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
        }

        LuaScript* GetCurrentLuaSelf(lua_State* L) {
            lua_getfield(L, LUA_REGISTRYINDEX, "self");
            auto* self = static_cast<LuaScript*>(lua_touserdata(L, -1));
            lua_pop(L, 1);
            return self;
        }

        Scene* GetCurrentLuaScene(lua_State* L) {
            if (auto* self = GetCurrentLuaSelf(L)) {
                return self->GetScene();
            }
            if (Service<SceneManager>::IsRegistered()) {
                return Service<SceneManager>::Get().GetActiveScene().get();
            }
            return nullptr;
        }

        int PushHitResultTable(lua_State* L, const HitResult& hitResult) {
            lua_newtable(L);
            lua_pushboolean(L, hitResult.Hit);
            lua_setfield(L, -2, "hit");
            lua_pushinteger(L, static_cast<lua_Integer>(hitResult.EntityID));
            lua_setfield(L, -2, "entityID");
            lua_pushnumber(L, hitResult.Distance);
            lua_setfield(L, -2, "distance");

            lua_newtable(L);
            lua_pushnumber(L, hitResult.Position.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, hitResult.Position.y); lua_setfield(L, -2, "y");
            lua_pushnumber(L, hitResult.Position.z); lua_setfield(L, -2, "z");
            lua_setfield(L, -2, "position");

            lua_newtable(L);
            lua_pushnumber(L, hitResult.Normal.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, hitResult.Normal.y); lua_setfield(L, -2, "y");
            lua_pushnumber(L, hitResult.Normal.z); lua_setfield(L, -2, "z");
            lua_setfield(L, -2, "normal");
            return 1;
        }

        int Lua_ProjectRequireSearcher(lua_State* L) {
            const char* moduleName = luaL_checkstring(L, 1);
            std::string rel = moduleName ? moduleName : "";
            std::replace(rel.begin(), rel.end(), '.', '/');
            if (!rel.ends_with(".lua")) {
                rel += ".lua";
            }

            std::string resolved = ResolveLuaProjectPath(rel);
            std::error_code ec;
            if (!resolved.empty() && std::filesystem::exists(resolved, ec)) {
                if (luaL_loadfile(L, resolved.c_str()) != LUA_OK) {
                    return lua_error(L);
                }
                return 1;
            }
            if (!resolved.empty() && VFS::Exists(resolved)) {
                auto bytes = VFS::ReadFile(resolved);
                if (!bytes.empty()) {
                    std::string chunkName = "@" + resolved;
                    if (luaL_loadbuffer(L, reinterpret_cast<const char*>(bytes.data()), bytes.size(), chunkName.c_str()) != LUA_OK) {
                        return lua_error(L);
                    }
                    return 1;
                }
            }
            lua_pushfstring(L, "\n\tno Engivix project module '%s'", rel.c_str());
            return 1;
        }
    }

    std::string ResolveLuaProjectPath(const std::string& rawPath) {
        return GameplayHelpers::ResolveProjectPath(rawPath);
    }

    // --- Extended Input / Mouse / Cursor ---
    static int Lua_Input_IsKeyReleased(lua_State* L) {
        int keycode = static_cast<int>(luaL_checkinteger(L, 1));
        lua_pushboolean(L, Input::IsKeyReleased(static_cast<KeyCode>(keycode)));
        return 1;
    }

    static int Lua_Input_IsMouseButtonPressed(lua_State* L) {
        int btn = static_cast<int>(luaL_checkinteger(L, 1));
        lua_pushboolean(L, Input::IsMouseButtonPressed(static_cast<KeyCode>(btn)));
        return 1;
    }

    static int Lua_Input_IsMouseButtonJustPressed(lua_State* L) {
        int btn = static_cast<int>(luaL_checkinteger(L, 1));
        lua_pushboolean(L, Input::IsMouseButtonJustPressed(static_cast<KeyCode>(btn)));
        return 1;
    }

    static int Lua_Input_IsMouseButtonReleased(lua_State* L) {
        int btn = static_cast<int>(luaL_checkinteger(L, 1));
        lua_pushboolean(L, Input::IsMouseButtonReleased(static_cast<KeyCode>(btn)));
        return 1;
    }

    static int Lua_Input_GetMousePosition(lua_State* L) {
        glm::vec2 pos = Input::GetMousePosition();
        lua_pushnumber(L, pos.x);
        lua_pushnumber(L, pos.y);
        return 2;
    }

    static int Lua_Input_GetMouseDelta(lua_State* L) {
        glm::vec2 delta = Input::GetMouseDelta();
        lua_pushnumber(L, delta.x);
        lua_pushnumber(L, delta.y);
        return 2;
    }

    static int Lua_Input_SetCursorLocked(lua_State* L) {
        bool locked = lua_toboolean(L, 1) != 0;
        Input::SetCursorMode(locked ? CursorMode::Locked : CursorMode::Normal);
        return 0;
    }

    static int Lua_Input_IsCursorLocked(lua_State* L) {
        lua_pushboolean(L, Input::IsCursorLocked());
        return 1;
    }

    // --- Runtime Entity / Primitive / Script Factory ---
    static int Lua_GetSelfEntityID(lua_State* L) {
        if (LuaScript* self = GetCurrentLuaSelf(L)) {
            Entity ent = self->GetEntity();
            if (ent) {
                lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(ent.GetHandle())));
                return 1;
            }
        }
        lua_pushnil(L);
        return 1;
    }

    static int Lua_CreateEntity(lua_State* L) {
        const char* name = luaL_optstring(L, 1, "Entity");
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }
        Entity ent = scene->CreateEntity(name ? name : "Entity");
        lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(ent.GetHandle())));
        return 1;
    }

    static int Lua_DuplicateEntity(lua_State* L) {
        uint32_t srcId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }
        entt::entity srcHandle = static_cast<entt::entity>(srcId);
        if (!scene->GetRegistry().valid(srcHandle)) {
            lua_pushnil(L);
            return 1;
        }
        Entity dup = scene->DuplicateEntity(Entity(srcHandle, scene));
        lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(dup.GetHandle())));
        return 1;
    }

    static int Lua_AttachScript(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* scriptPath = luaL_checkstring(L, 2);
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !scriptPath) {
            lua_pushboolean(L, false);
            return 1;
        }
        entt::entity handle = static_cast<entt::entity>(entId);
        if (!scene->GetRegistry().valid(handle)) {
            lua_pushboolean(L, false);
            return 1;
        }

        auto& reg = scene->GetRegistry();
        auto& nsc = reg.get_or_emplace<NativeScriptComponent>(handle);
        if (nsc.Instance) {
            if (auto* oldLua = dynamic_cast<LuaScript*>(nsc.Instance)) {
                oldLua->OnDestroy();
            }
            if (nsc.DestroyScript) nsc.DestroyScript(&nsc);
            else delete nsc.Instance;
            nsc.Instance = nullptr;
        }

        nsc.BindByName(scriptPath);
        nsc.Enabled = true;
        nsc.Instance = ScriptEngine::CreateScript(nsc.ScriptName);
        if (nsc.Instance) {
            nsc.DestroyScript = [](NativeScriptComponent* comp) {
                delete comp->Instance;
                comp->Instance = nullptr;
            };
            if (auto* luaInst = dynamic_cast<LuaScript*>(nsc.Instance)) {
                luaInst->AttachToEntityAndCreate(Entity(handle, scene));
            }
            lua_pushboolean(L, true);
            return 1;
        }
        lua_pushboolean(L, false);
        return 1;
    }

    static int Lua_SetPrimitiveMesh(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* shapeStr = luaL_optstring(L, 2, "Cube");
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) return 0;

        entt::entity handle = static_cast<entt::entity>(entId);
        if (!scene->GetRegistry().valid(handle)) return 0;

        auto& mr = scene->GetRegistry().get_or_emplace<MeshRendererComponent>(handle);
        std::string_view shape = shapeStr ? shapeStr : "Cube";
        if (shape == "Sphere" || shape == "sphere") {
            mr.MeshCached = Renderer3D::GetSphereMesh();
        } else if (shape == "Cylinder" || shape == "cylinder") {
            mr.MeshCached = Renderer3D::GetCylinderMesh();
        } else {
            mr.MeshCached = Renderer3D::GetCubeMesh();
        }
        mr.MeshData = 0;
        mr.CachedMeshHandle = 0;
        mr.MeshCachedLoaded = true;
        return 0;
    }

    static int Lua_SetMaterialColor(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float r = static_cast<float>(luaL_checknumber(L, 2));
        float g = static_cast<float>(luaL_checknumber(L, 3));
        float b = static_cast<float>(luaL_checknumber(L, 4));
        float a = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        float metallic = static_cast<float>(luaL_optnumber(L, 6, 0.0));
        float roughness = static_cast<float>(luaL_optnumber(L, 7, 0.5));

        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) return 0;
        entt::entity handle = static_cast<entt::entity>(entId);
        if (!scene->GetRegistry().valid(handle)) return 0;

        auto& mr = scene->GetRegistry().get_or_emplace<MeshRendererComponent>(handle);
        GameplayHelpers::EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return 0;
        mr.MaterialCached->SetColor("AlbedoColor", glm::vec4(r, g, b, a));
        mr.MaterialCached->SetScalar("Opacity", a);
        mr.MaterialCached->SetScalar("Metallic", metallic);
        mr.MaterialCached->SetScalar("Roughness", roughness);
        GameplayHelpers::SyncEntityMaterialCache(mr);
        return 0;
    }

    static int Lua_Material_SetScalar(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* paramName = luaL_checkstring(L, 2);
        float value = static_cast<float>(luaL_checknumber(L, 3));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (paramName) {
            GameplayHelpers::SetEntityMaterialScalar(scene, handle, paramName, value);
        }
        return 0;
    }

    static int Lua_Material_GetScalar(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* paramName = luaL_checkstring(L, 2);
        float defVal = static_cast<float>(luaL_optnumber(L, 3, 0.0));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        lua_pushnumber(L, paramName ? GameplayHelpers::GetEntityMaterialScalar(scene, handle, paramName, defVal) : defVal);
        return 1;
    }

    static int Lua_Material_SetVector2(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* paramName = luaL_checkstring(L, 2);
        float x = static_cast<float>(luaL_checknumber(L, 3));
        float y = static_cast<float>(luaL_checknumber(L, 4));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (!scene || !scene->GetRegistry().valid(handle) || !paramName) return 0;

        auto& mr = scene->GetRegistry().get_or_emplace<MeshRendererComponent>(handle);
        GameplayHelpers::EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return 0;
        mr.MaterialCached->SetVector2(paramName, glm::vec2(x, y));
        GameplayHelpers::SyncEntityMaterialCache(mr);
        return 0;
    }

    static int Lua_Material_SetVector3(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* paramName = luaL_checkstring(L, 2);
        float x = static_cast<float>(luaL_checknumber(L, 3));
        float y = static_cast<float>(luaL_checknumber(L, 4));
        float z = static_cast<float>(luaL_checknumber(L, 5));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (!scene || !scene->GetRegistry().valid(handle) || !paramName) return 0;

        auto& mr = scene->GetRegistry().get_or_emplace<MeshRendererComponent>(handle);
        GameplayHelpers::EnsureEntityMaterialInstance(mr);
        if (!mr.MaterialCached) return 0;
        mr.MaterialCached->SetVector3(paramName, glm::vec3(x, y, z));
        GameplayHelpers::SyncEntityMaterialCache(mr);
        return 0;
    }

    static int Lua_Material_SetColor(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* paramName = luaL_checkstring(L, 2);
        float r = static_cast<float>(luaL_checknumber(L, 3));
        float g = static_cast<float>(luaL_checknumber(L, 4));
        float b = static_cast<float>(luaL_checknumber(L, 5));
        float a = static_cast<float>(luaL_optnumber(L, 6, 1.0));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (paramName) {
            GameplayHelpers::SetEntityMaterialColor(scene, handle, paramName, glm::vec4(r, g, b, a));
        }
        return 0;
    }

    static int Lua_Material_SetHitFlash(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float amount = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 2)));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        glm::vec3 col(1.0f);
        const glm::vec3* colPtr = nullptr;
        if (lua_gettop(L) >= 5) {
            col = { static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)), static_cast<float>(luaL_checknumber(L, 5)) };
            colPtr = &col;
        }
        GameplayHelpers::SetEntityHitFlash(scene, handle, amount, colPtr);
        return 0;
    }

    static int Lua_Material_TriggerHitFlash(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float duration = std::max(0.001f, static_cast<float>(luaL_optnumber(L, 2, 0.25)));
        float intensity = std::max(0.0f, static_cast<float>(luaL_optnumber(L, 3, 2.0)));

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        glm::vec3 col(1.0f);
        const glm::vec3* colPtr = nullptr;
        if (lua_gettop(L) >= 6) {
            col = { static_cast<float>(luaL_checknumber(L, 4)), static_cast<float>(luaL_checknumber(L, 5)), static_cast<float>(luaL_checknumber(L, 6)) };
            colPtr = &col;
        }
        GameplayHelpers::TriggerEntityHitFlash(scene, handle, duration, intensity, colPtr);
        return 0;
    }

    static int Lua_Material_Apply(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const char* pathOrName = luaL_checkstring(L, 2);
        Scene* scene = GetCurrentLuaScene(L);
        bool ok = pathOrName ? GameplayHelpers::ApplyMaterialToEntity(scene, static_cast<entt::entity>(entId), pathOrName) : false;
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    }

    static int Lua_GetEntityForward(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
            glm::vec3 f = scene->GetRegistry().get<TransformComponent>(handle).GetForward();
            lua_pushnumber(L, f.x); lua_pushnumber(L, f.y); lua_pushnumber(L, f.z);
            return 3;
        }
        lua_pushnumber(L, 0.0); lua_pushnumber(L, 0.0); lua_pushnumber(L, -1.0);
        return 3;
    }

    static int Lua_GetEntityRight(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
            glm::vec3 r = scene->GetRegistry().get<TransformComponent>(handle).GetRight();
            lua_pushnumber(L, r.x); lua_pushnumber(L, r.y); lua_pushnumber(L, r.z);
            return 3;
        }
        lua_pushnumber(L, 1.0); lua_pushnumber(L, 0.0); lua_pushnumber(L, 0.0);
        return 3;
    }

    static int Lua_LookAt(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float tx = static_cast<float>(luaL_checknumber(L, 2));
        float ty = static_cast<float>(luaL_checknumber(L, 3));
        float tz = static_cast<float>(luaL_checknumber(L, 4));

        const glm::vec3 target(tx, ty, tz);
        if (!IsFiniteVec3(target)) return 0;

        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
            auto& tc = scene->GetRegistry().get<TransformComponent>(handle);
            glm::vec3 dir = target - tc.Translation;
            float len = glm::length(dir);
            if (len > 1e-5f) {
                dir /= len;
                const glm::vec3 up = (std::abs(dir.y) > 0.999f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                glm::quat q = glm::quatLookAt(dir, up);
                tc.SetRotation(q);
            }
        }
        return 0;
    }

    // --- Extended Physics ---
    static int Lua_Physics_RaycastIgnoring(lua_State* L) {
        float ox = static_cast<float>(luaL_checknumber(L, 1));
        float oy = static_cast<float>(luaL_checknumber(L, 2));
        float oz = static_cast<float>(luaL_checknumber(L, 3));
        float dx = static_cast<float>(luaL_checknumber(L, 4));
        float dy = static_cast<float>(luaL_checknumber(L, 5));
        float dz = static_cast<float>(luaL_checknumber(L, 6));
        float distance = static_cast<float>(luaL_checknumber(L, 7));
        uint32_t ignoreId = static_cast<uint32_t>(luaL_optinteger(L, 8, static_cast<lua_Integer>(UINT32_MAX)));

        HitResult hitResult;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                hitResult = pw->RaycastIgnoring(glm::vec3(ox, oy, oz), glm::vec3(dx, dy, dz), distance, ignoreId);
            }
        }
        return PushHitResultTable(L, hitResult);
    }

    static int Lua_Physics_ApplyImpulse(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 impulse(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(impulse)) return 0;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->AddLinearImpulse(entId, impulse);
            }
        }
        return 0;
    }

    static int Lua_Physics_AddForce(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 force(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(force)) return 0;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->AddForce(entId, force);
            }
        }
        return 0;
    }

    static int Lua_Physics_AddTorque(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 torque(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(torque)) return 0;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->AddTorque(entId, torque);
            }
        }
        return 0;
    }

    static int Lua_Physics_AddAngularImpulse(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 impulse(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(impulse)) return 0;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->AddAngularImpulse(entId, impulse);
            }
        }
        return 0;
    }

    static int Lua_Physics_SetAngularVelocity(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 omega(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(omega)) return 0;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->SetAngularVelocity(entId, omega);
            }
        }
        return 0;
    }

    static int Lua_Physics_GetAngularVelocity(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        glm::vec3 w(0.0f);
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                w = pw->GetAngularVelocity(entId);
            }
        }
        lua_pushnumber(L, w.x); lua_pushnumber(L, w.y); lua_pushnumber(L, w.z);
        return 3;
    }

    static int Lua_Physics_SetLinearVelocity(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 vel(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(vel)) return 0;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                entt::entity handle = static_cast<entt::entity>(entId);
                if (scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<CharacterControllerComponent>(handle)) {
                    pw->SetCharacterLinearVelocity(entId, vel);
                } else {
                    pw->SetLinearVelocity(entId, vel);
                }
            }
        }
        return 0;
    }

    static int Lua_Physics_GetLinearVelocity(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        glm::vec3 vel(0.0f);
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                entt::entity handle = static_cast<entt::entity>(entId);
                if (scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<CharacterControllerComponent>(handle)) {
                    vel = pw->GetCharacterLinearVelocity(entId);
                } else {
                    vel = pw->GetLinearVelocity(entId);
                }
            }
        }
        lua_pushnumber(L, vel.x); lua_pushnumber(L, vel.y); lua_pushnumber(L, vel.z);
        return 3;
    }

    static int Lua_Physics_IsGrounded(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        bool grounded = GameplayHelpers::IsEntityGrounded(scene, static_cast<entt::entity>(entId));
        lua_pushboolean(L, grounded);
        return 1;
    }

    static int Lua_Physics_Teleport(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        const glm::vec3 pos(static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)), static_cast<float>(luaL_checknumber(L, 4)));
        if (!IsFiniteVec3(pos)) return 0;
        bool resetVelocity = (lua_gettop(L) >= 5 && lua_toboolean(L, 5) != 0);
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->Teleport(entId, pos, resetVelocity);
            } else {
                entt::entity handle = static_cast<entt::entity>(entId);
                if (scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<TransformComponent>(handle)) {
                    auto& tc = scene->GetRegistry().get<TransformComponent>(handle);
                    tc.Translation = pos;
                    tc.LastCheckedTranslation = tc.Translation;
                    scene->MarkSceneTransformDirty();
                }
            }
        }
        return 0;
    }

    static int Lua_Physics_SetFriction(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float friction = static_cast<float>(luaL_checknumber(L, 2));
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->SetFriction(entId, friction);
            }
        }
        return 0;
    }

    static int Lua_Physics_GetFriction(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float friction = 0.5f;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                friction = pw->GetFriction(entId);
            }
        }
        lua_pushnumber(L, friction);
        return 1;
    }

    static int Lua_Physics_SetRestitution(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float restitution = static_cast<float>(luaL_checknumber(L, 2));
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                pw->SetRestitution(entId, restitution);
            }
        }
        return 0;
    }

    static int Lua_Physics_GetRestitution(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float restitution = 0.0f;
        if (Scene* scene = GetCurrentLuaScene(L)) {
            if (PhysicsWorld* pw = scene->GetPhysicsWorld()) {
                restitution = pw->GetRestitution(entId);
            }
        }
        lua_pushnumber(L, restitution);
        return 1;
    }

    static int Lua_Physics_OverlapSphere(lua_State* L) {
        const glm::vec3 center(static_cast<float>(luaL_checknumber(L, 1)), static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)));
        float radius = static_cast<float>(luaL_checknumber(L, 4));

        lua_newtable(L);
        if (!IsFiniteVec3(center) || !std::isfinite(radius) || radius <= 0.0f) {
            return 1;
        }
        Scene* scene = GetCurrentLuaScene(L);
        auto hits = GameplayHelpers::OverlapSphereEntities(scene, center, radius);
        for (size_t i = 0; i < hits.size(); ++i) {
            lua_newtable(L);
            lua_pushinteger(L, static_cast<lua_Integer>(hits[i].EntityID)); lua_setfield(L, -2, "entityID");
            lua_pushstring(L, hits[i].Tag.c_str()); lua_setfield(L, -2, "tag");
            lua_pushnumber(L, hits[i].Distance); lua_setfield(L, -2, "distance");
            lua_pushnumber(L, hits[i].Position.x); lua_setfield(L, -2, "x");
            lua_pushnumber(L, hits[i].Position.y); lua_setfield(L, -2, "y");
            lua_pushnumber(L, hits[i].Position.z); lua_setfield(L, -2, "z");
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        return 1;
    }

    // --- Camera / Scene / Audio / UI / HUD ---
    static int Lua_Camera_GetMain(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity cam = GameplayHelpers::FindMainCameraEntity(scene);
        if (cam != entt::null) {
            lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(cam)));
        } else {
            lua_pushnil(L);
        }
        return 1;
    }

    static int Lua_Camera_SetMain(lua_State* L) {
        uint32_t camId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) return 0;
        entt::entity target = static_cast<entt::entity>(camId);
        if (!scene->GetRegistry().valid(target) || !scene->GetRegistry().all_of<CameraComponent>(target)) return 0;

        for (auto [e, cam] : scene->GetRegistry().view<CameraComponent>().each()) {
            cam.Primary = (e == target);
        }
        return 0;
    }

    static int Lua_Camera_SetFOV(lua_State* L) {
        uint32_t camId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float fovDeg = static_cast<float>(luaL_checknumber(L, 2));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity target = static_cast<entt::entity>(camId);
        if (scene && scene->GetRegistry().valid(target) && scene->GetRegistry().all_of<CameraComponent>(target)) {
            scene->GetRegistry().get<CameraComponent>(target).PerspFOV = glm::radians(glm::clamp(fovDeg, 10.0f, 160.0f));
        }
        return 0;
    }

    static int Lua_Camera_Shake(lua_State* L) {
        float intensity = static_cast<float>(luaL_optnumber(L, 1, 0.25));
        float duration = static_cast<float>(luaL_optnumber(L, 2, 0.28));
        if (Scene* scene = GetCurrentLuaScene(L)) {
            scene->TriggerCameraShake(intensity, duration);
        }
        return 0;
    }

    static GPUParticleType ParseParticleTypeArg(lua_State* L, int idx) {
        if (lua_isinteger(L, idx) || lua_isnumber(L, idx)) {
            int val = static_cast<int>(lua_tointeger(L, idx));
            val = std::clamp(val, 0, 4);
            return static_cast<GPUParticleType>(val);
        }
        if (lua_isstring(L, idx)) {
            std::string s = lua_tostring(L, idx);
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (s == "smoke") return GPUParticleType::Smoke;
            if (s == "fire")  return GPUParticleType::Fire;
            if (s == "rain")  return GPUParticleType::Rain;
            if (s == "custom") return GPUParticleType::Custom;
        }
        return GPUParticleType::Sparks;
    }

    static entt::entity CreateParticleEntityInScene(
        Scene* scene,
        const std::string& tag,
        const glm::vec3& pos,
        const ParticleEmitterComponent& spec,
        float transientDuration
    ) {
        if (!scene) return entt::null;
        Entity ent = scene->CreateEntity(tag);
        auto& tc = ent.GetComponent<TransformComponent>();
        tc.Translation = pos;
        auto& pec = ent.AddComponent<ParticleEmitterComponent>(spec);
        pec.Active = true;
        if (transientDuration > 0.0f) {
            auto& vfx = ent.AddComponent<TransientVFXComponent>();
            vfx.TimeRemaining = transientDuration;
        }
        scene->MarkTransformDirty(ent.GetHandle());
        return ent.GetHandle();
    }

    static int Lua_Particle_Spawn(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }
        GPUParticleType type = ParseParticleTypeArg(L, 1);
        float x = static_cast<float>(luaL_checknumber(L, 2));
        float y = static_cast<float>(luaL_checknumber(L, 3));
        float z = static_cast<float>(luaL_checknumber(L, 4));
        float duration = static_cast<float>(luaL_optnumber(L, 5, 0.0));
        uint32_t count = static_cast<uint32_t>(std::clamp<lua_Integer>(luaL_optinteger(L, 6, 150), 8, 5000));

        ParticleEmitterComponent spec;
        spec.Type = type;
        spec.MaxParticles = count;
        spec.InitialSpeed = static_cast<float>(luaL_optnumber(L, 7, 8.5));
        spec.Size = static_cast<float>(luaL_optnumber(L, 8, 0.16));
        spec.Spread = static_cast<float>(luaL_optnumber(L, 9, 0.85));
        spec.Lifetime = (duration > 0.05f) ? std::min(duration, 2.0f) : 1.2f;
        spec.SpawnRate = std::max(60.0f, static_cast<float>(count) / std::max(0.25f, spec.Lifetime));
        spec.ColorStart = glm::vec4(
            static_cast<float>(luaL_optnumber(L, 10, 1.0)),
            static_cast<float>(luaL_optnumber(L, 11, 0.85)),
            static_cast<float>(luaL_optnumber(L, 12, 0.35)),
            static_cast<float>(luaL_optnumber(L, 13, 1.0))
        );
        spec.ColorEnd = glm::vec4(
            static_cast<float>(luaL_optnumber(L, 14, spec.ColorStart.r)),
            static_cast<float>(luaL_optnumber(L, 15, spec.ColorStart.g * 0.4f)),
            static_cast<float>(luaL_optnumber(L, 16, spec.ColorStart.b * 0.4f)),
            static_cast<float>(luaL_optnumber(L, 17, 0.0))
        );

        entt::entity h = CreateParticleEntityInScene(scene, "LuaParticleEmitter", { x, y, z }, spec, duration);
        if (h == entt::null) lua_pushnil(L);
        else lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(h)));
        return 1;
    }

    static int Lua_Particle_Burst(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }

        std::string preset = lua_isstring(L, 1) ? lua_tostring(L, 1) : "Sparks";
        float x = static_cast<float>(luaL_checknumber(L, 2));
        float y = static_cast<float>(luaL_checknumber(L, 3));
        float z = static_cast<float>(luaL_checknumber(L, 4));

        glm::vec3 col(1.0f);
        const glm::vec3* colPtr = nullptr;
        if (lua_isnumber(L, 5) && lua_isnumber(L, 6) && lua_isnumber(L, 7)) {
            col = { static_cast<float>(lua_tonumber(L, 5)), static_cast<float>(lua_tonumber(L, 6)), static_cast<float>(lua_tonumber(L, 7)) };
            colPtr = &col;
        }
        int count = lua_isnumber(L, 8) ? static_cast<int>(lua_tointeger(L, 8)) : -1;
        float duration = lua_isnumber(L, 9) ? static_cast<float>(lua_tonumber(L, 9)) : -1.0f;

        if (colPtr == nullptr && count <= 0 && duration <= 0.0f) {
            std::string lower = preset;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lower != "portal" && lower != "coin" && lower != "boost" && lower != "goal" &&
                lower != "smoke" && lower != "fire" && lower != "rain" && lower != "custom") {
                GPUParticleType parsed = ParseParticleTypeArg(L, 1);
                if (parsed == GPUParticleType::Smoke) preset = "smoke";
                else if (parsed == GPUParticleType::Fire) preset = "fire";
                else if (parsed == GPUParticleType::Rain) preset = "rain";
                else if (parsed == GPUParticleType::Custom) preset = "custom";
                else preset = "sparks";
            }
        }

        entt::entity h = GameplayHelpers::SpawnParticleBurstInScene(scene, preset, { x, y, z }, colPtr, count, duration);
        if (h == entt::null) lua_pushnil(L);
        else lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(h)));
        return 1;
    }

    static int Lua_Camera_SetSpringArmAngles(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float yaw = static_cast<float>(luaL_checknumber(L, 2));
        float pitch = static_cast<float>(luaL_checknumber(L, 3));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<CameraSpringArmComponent>(handle)) {
            auto& arm = scene->GetRegistry().get<CameraSpringArmComponent>(handle);
            arm.Yaw = yaw;
            arm.Pitch = glm::clamp(pitch, arm.MinPitch, arm.MaxPitch);
        }
        return 0;
    }

    static int Lua_Camera_GetSpringArmAngles(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity handle = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(handle) && scene->GetRegistry().all_of<CameraSpringArmComponent>(handle)) {
            const auto& arm = scene->GetRegistry().get<CameraSpringArmComponent>(handle);
            lua_pushnumber(L, arm.Yaw);
            lua_pushnumber(L, arm.Pitch);
            return 2;
        }
        lua_pushnumber(L, 0.0);
        lua_pushnumber(L, -20.0);
        return 2;
    }

    static int Lua_Light_SetColor(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float r = static_cast<float>(luaL_checknumber(L, 2));
        float g = static_cast<float>(luaL_checknumber(L, 3));
        float b = static_cast<float>(luaL_checknumber(L, 4));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity h = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(h)) {
            auto& reg = scene->GetRegistry();
            if (reg.all_of<PointLightComponent>(h)) reg.get<PointLightComponent>(h).Color = { r, g, b };
            if (reg.all_of<DirectionalLightComponent>(h)) reg.get<DirectionalLightComponent>(h).Color = { r, g, b };
            if (reg.all_of<SpotLightComponent>(h)) reg.get<SpotLightComponent>(h).Color = { r, g, b };
        }
        return 0;
    }

    static int Lua_Light_SetIntensity(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float intensity = std::max(0.0f, static_cast<float>(luaL_checknumber(L, 2)));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity h = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(h)) {
            auto& reg = scene->GetRegistry();
            if (reg.all_of<PointLightComponent>(h)) reg.get<PointLightComponent>(h).Intensity = intensity;
            if (reg.all_of<DirectionalLightComponent>(h)) reg.get<DirectionalLightComponent>(h).Intensity = intensity;
            if (reg.all_of<SpotLightComponent>(h)) reg.get<SpotLightComponent>(h).Intensity = intensity;
        }
        return 0;
    }

    static int Lua_Light_GetIntensity(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity h = static_cast<entt::entity>(entId);
        float out = 0.0f;
        if (scene && scene->GetRegistry().valid(h)) {
            auto& reg = scene->GetRegistry();
            if (reg.all_of<PointLightComponent>(h)) out = reg.get<PointLightComponent>(h).Intensity;
            else if (reg.all_of<DirectionalLightComponent>(h)) out = reg.get<DirectionalLightComponent>(h).Intensity;
            else if (reg.all_of<SpotLightComponent>(h)) out = reg.get<SpotLightComponent>(h).Intensity;
        }
        lua_pushnumber(L, out);
        return 1;
    }

    static int Lua_Light_SetRadius(lua_State* L) {
        uint32_t entId = static_cast<uint32_t>(luaL_checkinteger(L, 1));
        float radius = std::max(0.1f, static_cast<float>(luaL_checknumber(L, 2)));
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity h = static_cast<entt::entity>(entId);
        if (scene && scene->GetRegistry().valid(h)) {
            auto& reg = scene->GetRegistry();
            if (reg.all_of<PointLightComponent>(h)) reg.get<PointLightComponent>(h).Radius = radius;
            if (reg.all_of<SpotLightComponent>(h)) reg.get<SpotLightComponent>(h).Range = radius;
        }
        return 0;
    }

    static int Lua_Light_CreatePoint(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }
        float x = static_cast<float>(luaL_checknumber(L, 1));
        float y = static_cast<float>(luaL_checknumber(L, 2));
        float z = static_cast<float>(luaL_checknumber(L, 3));
        float r = static_cast<float>(luaL_optnumber(L, 4, 1.0));
        float g = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        float b = static_cast<float>(luaL_optnumber(L, 6, 1.0));
        float intensity = static_cast<float>(luaL_optnumber(L, 7, 4.0));
        float radius = static_cast<float>(luaL_optnumber(L, 8, 8.0));

        Entity ent = scene->CreateEntity("LuaPointLight");
        ent.GetComponent<TransformComponent>().Translation = { x, y, z };
        auto& plc = ent.AddComponent<PointLightComponent>();
        plc.Color = { r, g, b };
        plc.Intensity = intensity;
        plc.Radius = radius;
        plc.CastShadows = false;
        scene->MarkTransformDirty(ent.GetHandle());
        lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(ent.GetHandle())));
        return 1;
    }

    static int Lua_Camera_GetForward(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity cam = lua_isinteger(L, 1)
            ? static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)))
            : GameplayHelpers::FindMainCameraEntity(scene);
        if (scene && cam != entt::null && scene->GetRegistry().valid(cam) && scene->GetRegistry().all_of<TransformComponent>(cam)) {
            glm::vec3 f = scene->GetRegistry().get<TransformComponent>(cam).GetForward();
            lua_pushnumber(L, f.x); lua_pushnumber(L, f.y); lua_pushnumber(L, f.z);
            return 3;
        }
        lua_pushnumber(L, 0.0); lua_pushnumber(L, 0.0); lua_pushnumber(L, -1.0);
        return 3;
    }

    static int Lua_Camera_GetRight(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        entt::entity cam = lua_isinteger(L, 1)
            ? static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)))
            : GameplayHelpers::FindMainCameraEntity(scene);
        if (scene && cam != entt::null && scene->GetRegistry().valid(cam) && scene->GetRegistry().all_of<TransformComponent>(cam)) {
            glm::vec3 r = scene->GetRegistry().get<TransformComponent>(cam).GetRight();
            lua_pushnumber(L, r.x); lua_pushnumber(L, r.y); lua_pushnumber(L, r.z);
            return 3;
        }
        lua_pushnumber(L, 1.0); lua_pushnumber(L, 0.0); lua_pushnumber(L, 0.0);
        return 3;
    }

    static int Lua_Audio_Play(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);
        float volume = static_cast<float>(luaL_optnumber(L, 2, 1.0));
        bool loop = lua_toboolean(L, 3) != 0;
        const char* busName = luaL_optstring(L, 4, "SFX");
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !path) return 0;

        const std::string resolved = ResolveLuaProjectPath(path);
        const AudioBus bus = AudioMixer::ParseAudioBus(busName ? busName : "SFX");

        // All 2D playback (one-shot and looping) uses the pooled voice array in AudioMixer
        // with cached sound buffers instead of allocating transient ECS entities.
        const uint32_t handleId = AudioMixer::Get().PlayPooled2D(scene, resolved, volume, loop, bus);
        lua_pushinteger(L, static_cast<lua_Integer>(handleId));
        return 1;
    }

    static int Lua_Audio_PlayMusic(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !path) return 0;

        float volume = 0.7f;
        bool loop = true;
        float fadeInSec = 0.0f;
        bool crossfade = false;

        const int argc = lua_gettop(L);
        if (argc >= 2 && lua_istable(L, 2)) {
            lua_getfield(L, 2, "volume");
            if (lua_isnumber(L, -1)) volume = static_cast<float>(lua_tonumber(L, -1));
            lua_pop(L, 1);
            lua_getfield(L, 2, "loop");
            if (lua_isboolean(L, -1)) loop = (lua_toboolean(L, -1) != 0);
            lua_pop(L, 1);
            lua_getfield(L, 2, "fadeIn");
            if (lua_isnumber(L, -1)) fadeInSec = static_cast<float>(lua_tonumber(L, -1));
            lua_pop(L, 1);
            lua_getfield(L, 2, "crossfade");
            if (lua_isboolean(L, -1)) crossfade = (lua_toboolean(L, -1) != 0);
            lua_pop(L, 1);
        } else if (argc == 2 && lua_isnumber(L, 2)) {
            fadeInSec = std::max(0.0f, static_cast<float>(lua_tonumber(L, 2)));
        } else if (argc >= 3) {
            volume = static_cast<float>(luaL_optnumber(L, 2, 0.7));
            loop = (lua_toboolean(L, 3) != 0);
            fadeInSec = static_cast<float>(luaL_optnumber(L, 4, 0.0));
        }

        std::string resolved = ResolveLuaProjectPath(path);
        uint32_t id = crossfade
            ? AudioMixer::Get().CrossfadeMusic(scene, resolved, fadeInSec, volume, loop)
            : AudioMixer::Get().PlayMusic(scene, resolved, volume, loop, fadeInSec);
        lua_pushinteger(L, static_cast<lua_Integer>(id));
        return 1;
    }

    static int Lua_Audio_CrossfadeMusic(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);
        float fadeSec = static_cast<float>(luaL_optnumber(L, 2, 1.0));
        float volume = static_cast<float>(luaL_optnumber(L, 3, 0.7));
        bool loop = (lua_gettop(L) >= 4) ? (lua_toboolean(L, 4) != 0) : true;
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !path) return 0;

        uint32_t id = AudioMixer::Get().CrossfadeMusic(scene, ResolveLuaProjectPath(path), std::max(0.0f, fadeSec), volume, loop);
        lua_pushinteger(L, static_cast<lua_Integer>(id));
        return 1;
    }

    static int Lua_Audio_StopMusic(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        float fadeOutSec = static_cast<float>(luaL_optnumber(L, 1, 0.0));
        AudioMixer::Get().StopMusic(scene, std::max(0.0f, fadeOutSec));
        return 0;
    }

    static int Lua_Audio_FadeVolume(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        uint32_t id = static_cast<uint32_t>(lua_tointeger(L, 1));
        float targetFactor = static_cast<float>(luaL_checknumber(L, 2));
        float durationSec = static_cast<float>(luaL_optnumber(L, 3, 0.5));
        AudioMixer::Get().FadeSourceGain(scene, id, targetFactor, std::max(0.0f, durationSec), false);
        return 0;
    }

    static int Lua_Audio_PlaySFX(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);
        float volume = static_cast<float>(luaL_optnumber(L, 2, 1.0));
        bool loop = lua_toboolean(L, 3) != 0;
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !path) return 0;

        const uint32_t handleId = AudioMixer::Get().PlayPooled2D(scene, ResolveLuaProjectPath(path), volume, loop, AudioBus::SFX);
        lua_pushinteger(L, static_cast<lua_Integer>(handleId));
        return 1;
    }

    static int Lua_Audio_PlayAt(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);
        float x = static_cast<float>(luaL_checknumber(L, 2));
        float y = static_cast<float>(luaL_checknumber(L, 3));
        float z = static_cast<float>(luaL_checknumber(L, 4));
        float volume = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        float minDist = static_cast<float>(luaL_optnumber(L, 6, 1.0));
        float maxDist = static_cast<float>(luaL_optnumber(L, 7, 30.0));
        const char* busName = luaL_optstring(L, 8, "SFX");
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !path) return 0;

        const AudioBus bus = AudioMixer::ParseAudioBus(busName ? busName : "SFX");
        const uint32_t handleId = AudioMixer::Get().PlayPooled3D(
            scene, ResolveLuaProjectPath(path), x, y, z, volume, minDist, maxDist, false, bus);
        lua_pushinteger(L, static_cast<lua_Integer>(handleId));
        return 1;
    }

    static int Lua_Audio_SetPitch(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        const uint32_t id = static_cast<uint32_t>(lua_tointeger(L, 1));
        const float pitch = static_cast<float>(luaL_optnumber(L, 2, 1.0));
        AudioMixer::Get().SetSourcePitch(scene, id, pitch);
        return 0;
    }

    static int Lua_Audio_PlayCue(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const char* path = luaL_checkstring(L, 1);
        const float volume = static_cast<float>(luaL_optnumber(L, 2, 1.0));
        const uint32_t h = (scene && path) ? AudioCuePlayer::Get().PlayCue2D(scene, ResolveLuaProjectPath(path), volume) : 0;
        lua_pushinteger(L, static_cast<lua_Integer>(h));
        return 1;
    }

    static int Lua_Audio_PlayCueAt(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const char* path = luaL_checkstring(L, 1);
        const float x = static_cast<float>(luaL_checknumber(L, 2));
        const float y = static_cast<float>(luaL_checknumber(L, 3));
        const float z = static_cast<float>(luaL_checknumber(L, 4));
        const float volume = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        const uint32_t h = (scene && path) ? AudioCuePlayer::Get().PlayCue3D(scene, ResolveLuaProjectPath(path), x, y, z, volume) : 0;
        lua_pushinteger(L, static_cast<lua_Integer>(h));
        return 1;
    }

    static int Lua_Audio_Pause(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        AudioMixer::Get().PauseSource(scene, static_cast<uint32_t>(lua_tointeger(L, 1)));
        return 0;
    }

    static int Lua_Audio_Resume(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        AudioMixer::Get().ResumeSource(scene, static_cast<uint32_t>(lua_tointeger(L, 1)));
        return 0;
    }

    static int Lua_Audio_Stop(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        uint32_t id = static_cast<uint32_t>(lua_tointeger(L, 1));
        float fadeOutSec = static_cast<float>(luaL_optnumber(L, 2, 0.0));
        if (fadeOutSec > 0.0001f) {
            AudioMixer::Get().FadeSourceGain(scene, id, 0.0f, fadeOutSec, true);
        } else {
            AudioMixer::Get().StopSource(scene, id);
        }
        return 0;
    }

    static int Lua_Audio_IsPlaying(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const bool playing = (scene && lua_isinteger(L, 1))
            ? AudioMixer::Get().IsSourcePlaying(scene, static_cast<uint32_t>(lua_tointeger(L, 1)))
            : false;
        lua_pushboolean(L, playing);
        return 1;
    }

    static int Lua_Audio_IsPaused(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const bool paused = (scene && lua_isinteger(L, 1))
            ? AudioMixer::Get().IsSourcePaused(scene, static_cast<uint32_t>(lua_tointeger(L, 1)))
            : false;
        lua_pushboolean(L, paused);
        return 1;
    }

    static int Lua_Audio_PauseAll(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        AudioMixer::Get().PauseBus(scene, AudioBus::Master);
        return 0;
    }

    static int Lua_Audio_ResumeAll(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        AudioMixer::Get().ResumeBus(scene, AudioBus::Master);
        return 0;
    }

    static int Lua_Audio_SetVolume(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        uint32_t id = static_cast<uint32_t>(lua_tointeger(L, 1));
        float vol = static_cast<float>(luaL_checknumber(L, 2));
        AudioMixer::Get().SetSourceVolume(scene, id, vol);
        return 0;
    }

    static int Lua_Audio_GetVolume(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const float vol = (scene && lua_isinteger(L, 1))
            ? AudioMixer::Get().GetSourceVolume(scene, static_cast<uint32_t>(lua_tointeger(L, 1)))
            : 0.0f;
        lua_pushnumber(L, vol);
        return 1;
    }

    static int Lua_Audio_GetCurrentVolume(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const float vol = (scene && lua_isinteger(L, 1))
            ? AudioMixer::Get().GetSourceCurrentVolume(scene, static_cast<uint32_t>(lua_tointeger(L, 1)))
            : 0.0f;
        lua_pushnumber(L, vol);
        return 1;
    }

    static int Lua_Audio_SetBus(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene || !lua_isinteger(L, 1)) return 0;
        uint32_t id = static_cast<uint32_t>(lua_tointeger(L, 1));
        const char* busName = luaL_checkstring(L, 2);
        AudioMixer::Get().SetSourceBus(scene, id, AudioMixer::ParseAudioBus(busName ? busName : "SFX"));
        return 0;
    }

    static int Lua_Audio_GetBus(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const char* busStr = (scene && lua_isinteger(L, 1))
            ? AudioMixer::AudioBusToString(AudioMixer::Get().GetSourceBus(scene, static_cast<uint32_t>(lua_tointeger(L, 1))))
            : "SFX";
        lua_pushstring(L, busStr);
        return 1;
    }

    static int Lua_Audio_SetMasterVolume(lua_State* L) {
        AudioMixer::Get().SetBusVolume(AudioBus::Master, static_cast<float>(luaL_checknumber(L, 1)));
        AudioMixer::Get().RefreshSceneMix(GetCurrentLuaScene(L));
        return 0;
    }

    static int Lua_Audio_GetMasterVolume(lua_State* L) {
        lua_pushnumber(L, AudioMixer::Get().GetBusVolume(AudioBus::Master));
        return 1;
    }

    static int Lua_Audio_SetSFXVolume(lua_State* L) {
        AudioMixer::Get().SetBusVolume(AudioBus::SFX, static_cast<float>(luaL_checknumber(L, 1)));
        AudioMixer::Get().RefreshSceneMix(GetCurrentLuaScene(L));
        return 0;
    }

    static int Lua_Audio_GetSFXVolume(lua_State* L) {
        lua_pushnumber(L, AudioMixer::Get().GetBusVolume(AudioBus::SFX));
        return 1;
    }

    static int Lua_Audio_SetMusicVolume(lua_State* L) {
        AudioMixer::Get().SetBusVolume(AudioBus::Music, static_cast<float>(luaL_checknumber(L, 1)));
        AudioMixer::Get().RefreshSceneMix(GetCurrentLuaScene(L));
        return 0;
    }

    static int Lua_Audio_GetMusicVolume(lua_State* L) {
        lua_pushnumber(L, AudioMixer::Get().GetBusVolume(AudioBus::Music));
        return 1;
    }

    static int Lua_Audio_SetBusVolume(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        float vol = static_cast<float>(luaL_checknumber(L, 2));
        AudioMixer::Get().SetBusVolume(AudioMixer::ParseAudioBus(busName ? busName : "SFX"), vol);
        AudioMixer::Get().RefreshSceneMix(GetCurrentLuaScene(L));
        return 0;
    }

    static int Lua_Audio_GetBusVolume(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        lua_pushnumber(L, AudioMixer::Get().GetBusVolume(AudioMixer::ParseAudioBus(busName ? busName : "SFX")));
        return 1;
    }

    static int Lua_Audio_SetBusMuted(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        bool muted = lua_toboolean(L, 2) != 0;
        AudioMixer::Get().SetBusMuted(AudioMixer::ParseAudioBus(busName ? busName : "SFX"), muted);
        AudioMixer::Get().RefreshSceneMix(GetCurrentLuaScene(L));
        return 0;
    }

    static int Lua_Audio_IsBusMuted(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        lua_pushboolean(L, AudioMixer::Get().IsBusMuted(AudioMixer::ParseAudioBus(busName ? busName : "SFX")));
        return 1;
    }

    static int Lua_Audio_PauseBus(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        AudioMixer::Get().PauseBus(GetCurrentLuaScene(L), AudioMixer::ParseAudioBus(busName ? busName : "SFX"));
        return 0;
    }

    static int Lua_Audio_ResumeBus(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        AudioMixer::Get().ResumeBus(GetCurrentLuaScene(L), AudioMixer::ParseAudioBus(busName ? busName : "SFX"));
        return 0;
    }

    static int Lua_Audio_StopBus(lua_State* L) {
        const char* busName = luaL_checkstring(L, 1);
        AudioMixer::Get().StopBus(GetCurrentLuaScene(L), AudioMixer::ParseAudioBus(busName ? busName : "SFX"));
        return 0;
    }

    static int Lua_Audio_SaveSettings(lua_State* L) {
        lua_pushboolean(L, AudioMixer::Get().SaveUserSettings());
        return 1;
    }

    static int Lua_Audio_LoadSettings(lua_State* L) {
        bool ok = AudioMixer::Get().LoadUserSettings();
        AudioMixer::Get().RefreshSceneMix(GetCurrentLuaScene(L));
        lua_pushboolean(L, ok);
        return 1;
    }

    static int Lua_Script_SetTickWhenPaused(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        LuaScript* self = GetCurrentLuaSelf(L);
        if (!scene) return 0;

        entt::entity target = entt::null;
        bool enabled = false;
        if (lua_gettop(L) >= 2 && lua_isinteger(L, 1)) {
            target = static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)));
            enabled = (lua_toboolean(L, 2) != 0);
        } else {
            if (self && self->GetEntity()) {
                target = self->GetEntity().GetHandle();
            }
            enabled = (lua_toboolean(L, lua_gettop(L) >= 2 ? 2 : 1) != 0);
        }

        if (target != entt::null && scene->GetRegistry().valid(target) &&
            scene->GetRegistry().all_of<NativeScriptComponent>(target)) {
            auto& nsc = scene->GetRegistry().get<NativeScriptComponent>(target);
            nsc.TickWhenPaused = enabled;
            if (nsc.Instance) {
                nsc.Instance->SetTickWhenPaused(enabled);
            }
        }
        return 0;
    }

    static int Lua_Script_IsTickWhenPaused(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        LuaScript* self = GetCurrentLuaSelf(L);
        entt::entity target = entt::null;
        if (lua_gettop(L) >= 1 && lua_isinteger(L, 1)) {
            target = static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)));
        } else if (self && self->GetEntity()) {
            target = self->GetEntity().GetHandle();
        }
        bool result = false;
        if (scene && target != entt::null && scene->GetRegistry().valid(target) &&
            scene->GetRegistry().all_of<NativeScriptComponent>(target)) {
            const auto& nsc = scene->GetRegistry().get<NativeScriptComponent>(target);
            result = nsc.TickWhenPaused || (nsc.Instance && nsc.Instance->IsTickWhenPaused());
        }
        lua_pushboolean(L, result);
        return 1;
    }

    static int Lua_Script_SetEnabled(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        LuaScript* self = GetCurrentLuaSelf(L);
        if (!scene) return 0;

        entt::entity target = entt::null;
        bool enabled = false;
        if (lua_gettop(L) >= 2 && lua_isinteger(L, 1)) {
            target = static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)));
            enabled = (lua_toboolean(L, 2) != 0);
        } else {
            if (self && self->GetEntity()) {
                target = self->GetEntity().GetHandle();
            }
            enabled = (lua_toboolean(L, lua_gettop(L) >= 2 ? 2 : 1) != 0);
        }

        if (target != entt::null && scene->GetRegistry().valid(target) &&
            scene->GetRegistry().all_of<NativeScriptComponent>(target)) {
            auto& nsc = scene->GetRegistry().get<NativeScriptComponent>(target);
            nsc.Enabled = enabled;
            if (nsc.Instance) {
                nsc.Instance->SetEnabled(enabled);
            }
        }
        return 0;
    }

    static int Lua_Script_IsEnabled(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        LuaScript* self = GetCurrentLuaSelf(L);
        entt::entity target = entt::null;
        if (lua_gettop(L) >= 1 && lua_isinteger(L, 1)) {
            target = static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)));
        } else if (self && self->GetEntity()) {
            target = self->GetEntity().GetHandle();
        }
        bool result = false;
        if (scene && target != entt::null && scene->GetRegistry().valid(target) &&
            scene->GetRegistry().all_of<NativeScriptComponent>(target)) {
            const auto& nsc = scene->GetRegistry().get<NativeScriptComponent>(target);
            result = nsc.Enabled && (!nsc.Instance || nsc.Instance->IsEnabled());
        }
        lua_pushboolean(L, result);
        return 1;
    }

    static int Lua_Scene_LoadLevel(lua_State* L) {
        const char* path = luaL_checkstring(L, 1);
        if (!path || !Service<SceneManager>::IsRegistered()) {
            lua_pushboolean(L, false);
            return 1;
        }
        std::string resolved = ResolveLuaProjectPath(path);
        MessageQueue::Get().Push([resolved]() {
            if (Service<SceneManager>::IsRegistered()) {
                Service<SceneManager>::Get().LoadScene(resolved);
            }
        });
        lua_pushboolean(L, true);
        return 1;
    }

    static int Lua_Scene_Quit(lua_State* L) {
        (void)L;
        if (!Application::HasInstance()) return 0;
        if (Application::Get().IsEditor()) {
            Application::Get().SubmitPostFrameTask([]() {
                if (Application::HasInstance()) {
                    Application::Get().OnSceneStop();
                }
            });
        } else {
            Application::Get().SubmitPostFrameTask([]() {
                if (Application::HasInstance()) {
                    Application::Get().Close();
                }
            });
        }
        return 0;
    }

    static int Lua_Scene_GetDeltaTime(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        float dt = 0.016f;
        if (scene) {
            if (const auto* tr = scene->GetRegistry().ctx().find<TimeResource>()) {
                dt = tr->DeltaTime;
            }
        }
        lua_pushnumber(L, dt);
        return 1;
    }

    static int Lua_Scene_IsEditor(lua_State* L) {
        lua_pushboolean(L, Application::HasInstance() && Application::Get().IsEditor());
        return 1;
    }

    static int Lua_Scene_SetPaused(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        bool paused = (lua_toboolean(L, 1) != 0);
        if (scene) {
            scene->SetPaused(paused);
        }
        return 0;
    }

    static int Lua_Scene_IsPaused(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        lua_pushboolean(L, scene && scene->IsPaused());
        return 1;
    }

    namespace {
        std::string NormalizeRHIName(std::string name) {
            std::string lower = name;
            std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (lower == "d3d12" || lower == "dx12" || lower == "direct3d 12") return "Direct3D 12";
            if (lower == "d3d11" || lower == "dx11" || lower == "direct3d 11") return "Direct3D 11";
            if (lower == "vulkan" || lower == "vk") return "Vulkan";
            if (lower == "opengl" || lower == "gl" || lower == "none") return "OpenGL";
            return name;
        }

        std::string FindActiveExprojFile() {
            std::string root = VFS::GetActiveProjectRoot();
            if (root.empty()) return "";
            std::error_code ec;
            std::string fallback;
            for (const auto& entry : std::filesystem::directory_iterator(root, ec)) {
                if (!entry.is_regular_file(ec) || entry.path().extension() != ".exproj") continue;
                if (entry.path().filename() == "game.exproj") {
                    fallback = entry.path().string();
                } else {
                    return entry.path().string();
                }
            }
            return fallback;
        }

        std::vector<std::string> ReadTargetedRHIsFromExproj() {
            std::vector<std::string> result;
            std::string exproj = FindActiveExprojFile();
            if (!exproj.empty()) {
                try {
                    std::ifstream f(exproj);
                    if (f.is_open()) {
                        nlohmann::json j;
                        f >> j;
                        if (j.contains("TargetedRHIs") && j["TargetedRHIs"].is_array()) {
                            for (const auto& item : j["TargetedRHIs"]) {
                                if (item.is_string()) {
                                    std::string norm = NormalizeRHIName(item.get<std::string>());
                                    if (!norm.empty() && std::find(result.begin(), result.end(), norm) == result.end()) {
                                        result.push_back(norm);
                                    }
                                }
                            }
                        }
                        if (result.empty() && j.contains("RHIBackend") && j["RHIBackend"].is_string()) {
                            result.push_back(NormalizeRHIName(j["RHIBackend"].get<std::string>()));
                        }
                    }
                } catch (...) {}
            }
            if (result.empty()) {
                result = { "Direct3D 12", "Direct3D 11", "Vulkan" };
            }
            return result;
        }

        std::string GetGameUserSettingsPath() {
            std::string root = VFS::GetActiveProjectRoot();
            if (root.empty()) return "";
            return (std::filesystem::path(root) / "Saved" / "Config" / "GameUserSettings.json").string();
        }

        std::string ReadSavedUserRHIFromDisk() {
            std::string path = GetGameUserSettingsPath();
            if (path.empty() || !std::filesystem::exists(path)) return "";
            try {
                std::ifstream f(path);
                if (f.is_open()) {
                    nlohmann::json j;
                    f >> j;
                    if (j.contains("RHIBackend") && j["RHIBackend"].is_string()) {
                        return NormalizeRHIName(j["RHIBackend"].get<std::string>());
                    }
                }
            } catch (...) {}
            return "";
        }

        bool SaveUserRHIToDisk(const std::string& backendName) {
            std::string path = GetGameUserSettingsPath();
            if (path.empty()) return false;
            try {
                std::filesystem::create_directories(std::filesystem::path(path).parent_path());
                nlohmann::json j = nlohmann::json::object();
                if (std::filesystem::exists(path)) {
                    std::ifstream in(path);
                    if (in.is_open()) {
                        try { in >> j; } catch (...) { j = nlohmann::json::object(); }
                    }
                }
                j["RHIBackend"] = NormalizeRHIName(backendName);
                std::ofstream out(path);
                if (!out.is_open()) return false;
                out << j.dump(4);
                return true;
            } catch (...) {
                return false;
            }
        }
    }

    static int Lua_Graphics_GetActiveBackend(lua_State* L) {
        std::string backend = "Direct3D 12";
        if (NVRHIDeviceManager::Get().IsInitialized()) {
            backend = NormalizeRHIName(NVRHIContext::GetBackendString());
        } else {
            backend = "OpenGL";
        }
        lua_pushstring(L, backend.c_str());
        return 1;
    }

    static int Lua_Graphics_GetTargetedBackends(lua_State* L) {
        auto list = ReadTargetedRHIsFromExproj();
        lua_newtable(L);
        for (size_t i = 0; i < list.size(); ++i) {
            lua_pushstring(L, list[i].c_str());
            lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        }
        return 1;
    }

    static int Lua_Graphics_GetPreferredBackend(lua_State* L) {
        std::string preferred = ReadSavedUserRHIFromDisk();
        if (preferred.empty()) {
            std::string exproj = FindActiveExprojFile();
            if (!exproj.empty()) {
                try {
                    std::ifstream f(exproj);
                    if (f.is_open()) {
                        nlohmann::json j;
                        f >> j;
                        preferred = NormalizeRHIName(j.value("RHIBackend", "Direct3D 12"));
                    }
                } catch (...) {}
            }
        }
        if (preferred.empty()) {
            preferred = NVRHIDeviceManager::Get().IsInitialized() ? NormalizeRHIName(NVRHIContext::GetBackendString()) : "Direct3D 12";
        }
        lua_pushstring(L, preferred.c_str());
        return 1;
    }

    static int Lua_Graphics_SetBackend(lua_State* L) {
        const char* name = luaL_checkstring(L, 1);
        std::string normalized = NormalizeRHIName(name ? name : "");
        if (normalized.empty()) {
            lua_pushboolean(L, false);
            return 1;
        }
        bool saved = SaveUserRHIToDisk(normalized);
        lua_pushboolean(L, saved);
        return 1;
    }

    static int Lua_Graphics_RestartWithBackend(lua_State* L) {
        const char* name = luaL_checkstring(L, 1);
        std::string normalized = NormalizeRHIName(name ? name : "");
        if (normalized.empty()) {
            lua_pushboolean(L, false);
            return 1;
        }
        SaveUserRHIToDisk(normalized);

        if (!Application::HasInstance() || Application::Get().IsEditor()) {
            lua_pushboolean(L, false);
            return 1;
        }

#ifdef _WIN32
        char exeBuf[MAX_PATH] = {0};
        if (GetModuleFileNameA(nullptr, exeBuf, MAX_PATH) == 0) {
            lua_pushboolean(L, false);
            return 1;
        }
        std::string flag = "--dx12";
        if (normalized == "Vulkan") flag = "--vulkan";
        else if (normalized == "Direct3D 11") flag = "--dx11";
        else if (normalized == "OpenGL") flag = "--opengl";

        std::string cmd = "\"" + std::string(exeBuf) + "\" " + flag;
        std::string exproj = FindActiveExprojFile();
        if (!exproj.empty()) {
            cmd += " --project \"" + exproj + "\"";
        }
        std::string workDir = VFS::GetActiveProjectRoot();
        std::vector<char> cmdBuf(cmd.begin(), cmd.end());
        cmdBuf.push_back('\0');
        STARTUPINFOA si{};
        PROCESS_INFORMATION pi{};
        si.cb = sizeof(si);
        if (CreateProcessA(exeBuf, cmdBuf.data(), nullptr, nullptr, FALSE, 0, nullptr,
                           workDir.empty() ? nullptr : workDir.c_str(), &si, &pi)) {
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            Application::Get().SubmitPostFrameTask([]() {
                if (Application::HasInstance()) Application::Get().Close();
            });
            lua_pushboolean(L, true);
            return 1;
        }
#endif
        lua_pushboolean(L, false);
        return 1;
    }

    static int Lua_HUD_Message(lua_State* L) {
        const char* key = luaL_checkstring(L, 1);
        const char* text = luaL_checkstring(L, 2);
        float duration = static_cast<float>(luaL_optnumber(L, 3, 2.0));
        float r = static_cast<float>(luaL_optnumber(L, 4, 1.0));
        float g = static_cast<float>(luaL_optnumber(L, 5, 1.0));
        float b = static_cast<float>(luaL_optnumber(L, 6, 1.0));
        if (Scene* scene = GetCurrentLuaScene(L)) {
            scene->AddScreenMessage(key ? key : "HUD", duration, glm::vec4(r, g, b, 1.0f), text ? text : "");
        }
        return 0;
    }

    static int Lua_UI_SetBinding(lua_State* L) {
        const char* key = luaL_checkstring(L, 1);
        if (!key) return 0;
        std::string keyStr(key);

        auto storeFloat = [&](float val) {
            bool isNew = false;
            {
                std::lock_guard<std::mutex> lock(GetLuaUIBindingsMutex());
                isNew = (GetLuaUIFloatBindings().find(keyStr) == GetLuaUIFloatBindings().end());
                GetLuaUIFloatBindings()[keyStr] = val;
            }
            if (isNew) {
                UIEngine::RegisterFloatBinding(keyStr, [keyStr]() -> float {
                    std::lock_guard<std::mutex> lock(GetLuaUIBindingsMutex());
                    auto it = GetLuaUIFloatBindings().find(keyStr);
                    return it != GetLuaUIFloatBindings().end() ? it->second : 0.0f;
                });
            }
        };

        auto storeString = [&](const std::string& val) {
            bool isNew = false;
            {
                std::lock_guard<std::mutex> lock(GetLuaUIBindingsMutex());
                isNew = (GetLuaUIStringBindings().find(keyStr) == GetLuaUIStringBindings().end());
                GetLuaUIStringBindings()[keyStr] = val;
            }
            if (isNew) {
                UIEngine::RegisterStringBinding(keyStr, [keyStr]() -> std::string {
                    std::lock_guard<std::mutex> lock(GetLuaUIBindingsMutex());
                    auto it = GetLuaUIStringBindings().find(keyStr);
                    return it != GetLuaUIStringBindings().end() ? it->second : "";
                });
            }
        };

        if (lua_isboolean(L, 2)) {
            bool b = lua_toboolean(L, 2) != 0;
            storeFloat(b ? 1.0f : 0.0f);
            storeString(b ? "true" : "false");
        } else if (lua_isnumber(L, 2)) {
            storeFloat(static_cast<float>(lua_tonumber(L, 2)));
        } else {
            const char* strVal = lua_tostring(L, 2);
            storeString(strVal ? strVal : "");
        }
        return 0;
    }

    static Ref<IGUIWidget> FindSceneIGUIWidget(lua_State* L, int& outNextArgIdx) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) return nullptr;

        auto findInRoot = [](Ref<IGUIWidget> root, const char* name) -> Ref<IGUIWidget> {
            if (!root || !name || !*name) return nullptr;
            if (root->GetName() == name) return root;
            return root->FindChild(name);
        };

        const char* widgetName = nullptr;
        if (lua_isnumber(L, 1)) {
            uint32_t entId = (uint32_t)lua_tointeger(L, 1);
            widgetName = luaL_checkstring(L, 2);
            outNextArgIdx = 3;
            entt::entity e = (entt::entity)entId;
            if (scene->GetRegistry().valid(e) && scene->GetRegistry().all_of<UIComponent>(e)) {
                auto& ui = scene->GetRegistry().get<UIComponent>(e);
                if (!ui.IGUIRoot) UIEngine::ResolveRootWidget(ui);
                if (auto found = findInRoot(ui.IGUIRoot, widgetName)) return found;
            }
            return nullptr;
        } else if (lua_isnil(L, 1)) {
            widgetName = luaL_checkstring(L, 2);
            outNextArgIdx = 3;
        } else {
            widgetName = luaL_checkstring(L, 1);
            outNextArgIdx = 2;
        }

        // 1. Check current script's entity first
        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = static_cast<LuaScript*>(lua_touserdata(L, -1));
        lua_pop(L, 1);
        if (self && self->GetEntity().IsValid() && self->GetEntity().HasComponent<UIComponent>()) {
            auto& ui = self->GetEntity().GetComponent<UIComponent>();
            if (!ui.IGUIRoot) UIEngine::ResolveRootWidget(ui);
            if (auto found = findInRoot(ui.IGUIRoot, widgetName)) return found;
        }

        // 2. Fallback: search all UIComponents in the scene (lets Gameplay scripts drive HUD modals!)
        for (auto e : scene->GetRegistry().view<UIComponent>()) {
            auto& ui = scene->GetRegistry().get<UIComponent>(e);
            if (!ui.IGUIRoot) UIEngine::ResolveRootWidget(ui);
            if (auto found = findInRoot(ui.IGUIRoot, widgetName)) return found;
        }
        return nullptr;
    }

    static int Lua_UI_SetVisible(lua_State* L) {
        int valIdx = 2;
        Ref<IGUIWidget> widget = FindSceneIGUIWidget(L, valIdx);
        if (!widget) return 0;

        std::string vis = "Visible";
        if (lua_isboolean(L, valIdx)) {
            vis = (lua_toboolean(L, valIdx) != 0) ? "Visible" : "Collapsed";
        } else if (lua_isstring(L, valIdx)) {
            vis = lua_tostring(L, valIdx);
        } else if (lua_isnumber(L, valIdx)) {
            vis = (lua_tonumber(L, valIdx) >= 0.5) ? "Visible" : "Collapsed";
        }
        widget->SetVisibility(vis);
        return 0;
    }

    static int Lua_UI_IsVisible(lua_State* L) {
        int nextIdx = 2;
        Ref<IGUIWidget> widget = FindSceneIGUIWidget(L, nextIdx);
        lua_pushboolean(L, widget && widget->IsVisible());
        return 1;
    }

    static int Lua_UI_SetText(lua_State* L) {
        int textIdx = 2;
        Ref<IGUIWidget> widget = FindSceneIGUIWidget(L, textIdx);
        const char* text = luaL_checkstring(L, textIdx);
        if (widget) {
            if (auto txt = dynamic_pointer_cast<IGUIText>(widget)) txt->SetText(text ? text : "");
            else if (auto btn = dynamic_pointer_cast<IGUIButton>(widget)) btn->SetLabel(text ? text : "");
        }
        return 0;
    }

    static int Lua_UI_OnClicked(lua_State* L) {
        int fnIdx = 2;
        Ref<IGUIWidget> widget = FindSceneIGUIWidget(L, fnIdx);
        auto btn = dynamic_pointer_cast<IGUIButton>(widget);
        if (!btn) return 0;

        lua_getfield(L, LUA_REGISTRYINDEX, "self");
        LuaScript* self = static_cast<LuaScript*>(lua_touserdata(L, -1));
        lua_pop(L, 1);
        if (!self) return 0;

        auto alive = self->m_Alive;
        auto hasError = self->m_HasError;
        lua_State* state = L;

        if (lua_isstring(L, fnIdx)) {
            std::string funcName = lua_tostring(L, fnIdx);
            btn->SetOnClickFuncName(funcName);
            btn->SetOnClicked([state, funcName, alive, hasError]() {
                if (!alive || !*alive || (hasError && *hasError)) return;
                lua_getglobal(state, funcName.c_str());
                if (lua_isfunction(state, -1)) {
                    if (lua_pcall(state, 0, 0, 0) != LUA_OK) {
                        ENG_CORE_ERROR("Lua UI.OnClicked Error ({0}): {1}", funcName, lua_tostring(state, -1));
                        lua_pop(state, 1);
                        if (hasError) *hasError = true;
                    }
                } else {
                    lua_pop(state, 1);
                }
            });
            return 0;
        }

        if (!lua_isfunction(L, fnIdx)) return 0;
        lua_pushvalue(L, fnIdx);
        int funcRef = luaL_ref(L, LUA_REGISTRYINDEX);

        btn->SetOnClicked([state, funcRef, alive, hasError]() {
            if (!alive || !*alive || (hasError && *hasError)) return;
            lua_rawgeti(state, LUA_REGISTRYINDEX, funcRef);
            if (lua_pcall(state, 0, 0, 0) != LUA_OK) {
                ENG_CORE_ERROR("Lua UI.OnClicked Error: {0}", lua_tostring(state, -1));
                lua_pop(state, 1);
                if (hasError) *hasError = true;
            }
        });
        return 0;
    }

    static int Lua_UI_SetFocus(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        int nameIdx = 1;
        if (lua_isnumber(L, 1) || lua_isnil(L, 1)) {
            nameIdx = 2;
        }
        const char* widgetName = luaL_optstring(L, nameIdx, "");
        lua_pushboolean(L, (scene && widgetName && *widgetName) ? UIEngine::SetFocus(scene, widgetName) : false);
        return 1;
    }

    static int Lua_UI_Navigate(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        const char* dirStr = luaL_checkstring(L, 1);
        Engivix::UI::EFocusDirection dir = Engivix::UI::EFocusDirection::Down;
        if (dirStr) {
            if (_stricmp(dirStr, "Up") == 0) dir = Engivix::UI::EFocusDirection::Up;
            else if (_stricmp(dirStr, "Left") == 0) dir = Engivix::UI::EFocusDirection::Left;
            else if (_stricmp(dirStr, "Right") == 0) dir = Engivix::UI::EFocusDirection::Right;
            else dir = Engivix::UI::EFocusDirection::Down;
        }
        lua_pushboolean(L, scene ? UIEngine::NavigateFocus(scene, dir) : false);
        return 1;
    }

    static int Lua_UI_Submit(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        lua_pushboolean(L, scene ? UIEngine::SubmitFocused(scene) : false);
        return 1;
    }

    static int Lua_UI_GetFocused(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        std::string name = scene ? UIEngine::GetFocusedWidgetName(scene) : "";
        lua_pushstring(L, name.c_str());
        return 1;
    }

    static int Lua_UI_GetValue(lua_State* L) {
        int nextIdx = 2;
        Ref<IGUIWidget> widget = FindSceneIGUIWidget(L, nextIdx);
        float val = 0.0f;
        if (auto slider = dynamic_pointer_cast<IGUISlider>(widget)) {
            val = slider->GetValue();
        } else if (auto bar = dynamic_pointer_cast<IGUIProgressBar>(widget)) {
            val = bar->GetValue();
        }
        lua_pushnumber(L, val);
        return 1;
    }

    static int Lua_UI_SetValue(lua_State* L) {
        int valIdx = 2;
        Ref<IGUIWidget> widget = FindSceneIGUIWidget(L, valIdx);
        float val = static_cast<float>(luaL_checknumber(L, valIdx));
        if (auto slider = dynamic_pointer_cast<IGUISlider>(widget)) {
            slider->SetValue(val);
        } else if (auto bar = dynamic_pointer_cast<IGUIProgressBar>(widget)) {
            bar->SetValue(val);
        }
        return 0;
    }

    // =========================================================================
    // 13. Vehicle Control & Telemetry API (Player / AI / HUD)
    // =========================================================================
    static VehicleRigScript* ResolveVehicleRigFromLua(lua_State* L, int argIdx) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) return nullptr;

        Entity ent;
        if (lua_isstring(L, argIdx)) {
            const char* tag = lua_tostring(L, argIdx);
            if (tag && tag[0] != '\0') {
                ent = scene->FindEntityByTag(tag);
            }
        } else if (lua_isnumber(L, argIdx)) {
            uint32_t rawId = static_cast<uint32_t>(lua_tointeger(L, argIdx));
            auto handle = static_cast<entt::entity>(rawId);
            if (scene->GetRegistry().valid(handle)) {
                ent = Entity(handle, scene);
            }
        }
        if (!ent.IsValid() || !ent.HasComponent<NativeScriptComponent>()) return nullptr;
        return dynamic_cast<VehicleRigScript*>(ent.GetComponent<NativeScriptComponent>().Instance);
    }

    static int Lua_Vehicle_SetUseExternalInput(lua_State* L) {
        if (auto* veh = ResolveVehicleRigFromLua(L, 1)) {
            veh->UseExternalInput = (lua_toboolean(L, 2) != 0);
        }
        return 0;
    }

    static int Lua_Vehicle_SetInput(lua_State* L) {
        if (auto* veh = ResolveVehicleRigFromLua(L, 1)) {
            float throttle = static_cast<float>(luaL_optnumber(L, 2, 0.0));
            float steer    = static_cast<float>(luaL_optnumber(L, 3, 0.0));
            bool handbrake = (lua_toboolean(L, 4) != 0);
            veh->UseExternalInput = true;
            veh->SetExternalInput(throttle, steer, handbrake);
        }
        return 0;
    }

    static int Lua_Vehicle_GetSpeed(lua_State* L) {
        auto* veh = ResolveVehicleRigFromLua(L, 1);
        lua_pushnumber(L, veh ? veh->GetCurrentSpeed() : 0.0f);
        return 1;
    }

    static int Lua_Vehicle_GetSpeedKmh(lua_State* L) {
        auto* veh = ResolveVehicleRigFromLua(L, 1);
        lua_pushnumber(L, veh ? std::abs(veh->GetCurrentSpeed()) * 3.6f : 0.0f);
        return 1;
    }

    static int Lua_Vehicle_GetRPM(lua_State* L) {
        auto* veh = ResolveVehicleRigFromLua(L, 1);
        lua_pushnumber(L, veh ? veh->GetEngineRPM() : 0.0f);
        return 1;
    }

    static int Lua_Vehicle_GetGear(lua_State* L) {
        auto* veh = ResolveVehicleRigFromLua(L, 1);
        lua_pushinteger(L, veh ? veh->GetCurrentGear() : 1);
        return 1;
    }

    static int Lua_Vehicle_IsGrounded(lua_State* L) {
        auto* veh = ResolveVehicleRigFromLua(L, 1);
        lua_pushboolean(L, veh ? veh->IsGrounded() : false);
        return 1;
    }

    // =========================================================================
    // 14. PlayerStart API (UE5-style Spawn / Respawn / Grid Slots)
    // =========================================================================
    static int Lua_PlayerStart_Find(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }
        int playerIndex = static_cast<int>(luaL_optinteger(L, 1, 0));
        const char* startTag = luaL_optstring(L, 2, "");
        Entity ps = scene->FindPlayerStart(playerIndex, startTag ? startTag : "");
        if (!ps.IsValid()) {
            lua_pushnil(L);
            return 1;
        }
        lua_pushinteger(L, static_cast<lua_Integer>(static_cast<uint32_t>(ps.GetHandle())));
        return 1;
    }

    static int Lua_PlayerStart_GetPosition(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushnil(L);
            return 1;
        }
        int playerIndex = static_cast<int>(luaL_optinteger(L, 1, 0));
        const char* startTag = luaL_optstring(L, 2, "");
        Entity ps = scene->FindPlayerStart(playerIndex, startTag ? startTag : "");
        if (!ps.IsValid() || !ps.HasComponent<TransformComponent>()) {
            lua_pushnil(L);
            return 1;
        }
        const auto& pos = ps.GetComponent<TransformComponent>().Translation;
        lua_pushnumber(L, pos.x);
        lua_pushnumber(L, pos.y);
        lua_pushnumber(L, pos.z);
        return 3;
    }

    static int Lua_PlayerStart_Respawn(lua_State* L) {
        Scene* scene = GetCurrentLuaScene(L);
        if (!scene) {
            lua_pushboolean(L, 0);
            return 1;
        }
        Entity target;
        if (lua_isstring(L, 1)) {
            const char* tag = lua_tostring(L, 1);
            if (tag && tag[0] != '\0') {
                target = scene->FindEntityByTag(tag);
            }
        } else if (lua_isnumber(L, 1)) {
            auto handle = static_cast<entt::entity>(static_cast<uint32_t>(lua_tointeger(L, 1)));
            if (scene->GetRegistry().valid(handle)) {
                target = Entity(handle, scene);
            }
        }
        if (!target.IsValid()) {
            target = scene->FindPrimaryPlayerEntity("");
        }
        const char* startTag = luaL_optstring(L, 2, "");
        int playerIndex = static_cast<int>(luaL_optinteger(L, 3, 0));
        bool ok = target.IsValid() && scene->RespawnAtPlayerStart(target, startTag ? startTag : "", playerIndex);
        lua_pushboolean(L, ok ? 1 : 0);
        return 1;
    }

    void RegisterLuaGameplayBindings(lua_State* L) {
        // 1. Project-local require() searcher
        lua_getglobal(L, "package");
        if (lua_istable(L, -1)) {
#if LUA_VERSION_NUM >= 502
            lua_getfield(L, -1, "searchers");
#else
            lua_getfield(L, -1, "loaders");
#endif
            if (lua_istable(L, -1)) {
                size_t len = lua_rawlen(L, -1);
                lua_pushcfunction(L, Lua_ProjectRequireSearcher);
                lua_rawseti(L, -2, static_cast<lua_Integer>(len + 1));
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 1);

        // 2. Complete KeyCode enum entries
        lua_getglobal(L, "KeyCode");
        if (lua_istable(L, -1)) {
            auto setKey = [L](const char* name, KeyCode code) {
                lua_pushinteger(L, static_cast<lua_Integer>(code));
                lua_setfield(L, -2, name);
            };
            setKey("A", KeyCode::A); setKey("B", KeyCode::B); setKey("C", KeyCode::C); setKey("D", KeyCode::D);
            setKey("E", KeyCode::E); setKey("F", KeyCode::F); setKey("G", KeyCode::G); setKey("H", KeyCode::H);
            setKey("I", KeyCode::I); setKey("J", KeyCode::J); setKey("K", KeyCode::K); setKey("L", KeyCode::L);
            setKey("M", KeyCode::M); setKey("N", KeyCode::N); setKey("O", KeyCode::O); setKey("P", KeyCode::P);
            setKey("Q", KeyCode::Q); setKey("R", KeyCode::R); setKey("S", KeyCode::S); setKey("T", KeyCode::T);
            setKey("U", KeyCode::U); setKey("V", KeyCode::V); setKey("W", KeyCode::W); setKey("X", KeyCode::X);
            setKey("Y", KeyCode::Y); setKey("Z", KeyCode::Z);
            setKey("D0", KeyCode::D0); setKey("D1", KeyCode::D1); setKey("D2", KeyCode::D2); setKey("D3", KeyCode::D3);
            setKey("D4", KeyCode::D4); setKey("D5", KeyCode::D5); setKey("D6", KeyCode::D6); setKey("D7", KeyCode::D7);
            setKey("D8", KeyCode::D8); setKey("D9", KeyCode::D9);
            setKey("Enter", KeyCode::Enter);
            setKey("Tab", KeyCode::Tab);
            setKey("Backspace", KeyCode::Backspace);
            setKey("Delete", KeyCode::Delete);
            setKey("LeftShift", KeyCode::LeftShift);
            setKey("RightShift", KeyCode::RightShift);
            setKey("LeftControl", KeyCode::LeftControl);
            setKey("RightControl", KeyCode::RightControl);
            setKey("LeftAlt", KeyCode::LeftAlt);
            setKey("F1", KeyCode::F1); setKey("F2", KeyCode::F2); setKey("F3", KeyCode::F3); setKey("F4", KeyCode::F4);
            setKey("F5", KeyCode::F5); setKey("F6", KeyCode::F6); setKey("F7", KeyCode::F7); setKey("F8", KeyCode::F8);
        }
        lua_pop(L, 1);

        // 3. MouseButton table
        lua_newtable(L);
        lua_pushinteger(L, static_cast<lua_Integer>(KeyCode::LeftMouseButton)); lua_setfield(L, -2, "Left");
        lua_pushinteger(L, static_cast<lua_Integer>(KeyCode::RightMouseButton)); lua_setfield(L, -2, "Right");
        lua_pushinteger(L, static_cast<lua_Integer>(KeyCode::MiddleMouseButton)); lua_setfield(L, -2, "Middle");
        lua_setglobal(L, "MouseButton");

        // 4. Extend Input table with Mouse & Cursor helpers
        lua_getglobal(L, "Input");
        if (lua_istable(L, -1)) {
            lua_pushcfunction(L, Lua_Input_IsKeyReleased); lua_setfield(L, -2, "IsKeyReleased");
            lua_pushcfunction(L, Lua_Input_IsMouseButtonPressed); lua_setfield(L, -2, "IsMouseButtonPressed");
            lua_pushcfunction(L, Lua_Input_IsMouseButtonJustPressed); lua_setfield(L, -2, "IsMouseButtonJustPressed");
            lua_pushcfunction(L, Lua_Input_IsMouseButtonReleased); lua_setfield(L, -2, "IsMouseButtonReleased");
            lua_pushcfunction(L, Lua_Input_GetMousePosition); lua_setfield(L, -2, "GetMousePosition");
            lua_pushcfunction(L, Lua_Input_GetMouseDelta); lua_setfield(L, -2, "GetMouseDelta");
            lua_pushcfunction(L, Lua_Input_SetCursorLocked); lua_setfield(L, -2, "SetCursorLocked");
            lua_pushcfunction(L, Lua_Input_IsCursorLocked); lua_setfield(L, -2, "IsCursorLocked");
        }
        lua_pop(L, 1);

        // 5. Runtime Entity & Visual Primitive Factory globals
        lua_register(L, "GetSelfEntityID", Lua_GetSelfEntityID);
        lua_register(L, "CreateEntity", Lua_CreateEntity);
        lua_register(L, "DuplicateEntity", Lua_DuplicateEntity);
        lua_register(L, "AttachScript", Lua_AttachScript);
        lua_register(L, "SetPrimitiveMesh", Lua_SetPrimitiveMesh);
        lua_register(L, "SetMaterialColor", Lua_SetMaterialColor);
        lua_register(L, "GetEntityForward", Lua_GetEntityForward);
        lua_register(L, "GetEntityRight", Lua_GetEntityRight);
        lua_register(L, "LookAt", Lua_LookAt);

        // 6. Extend Physics table
        lua_getglobal(L, "Physics");
        if (lua_istable(L, -1)) {
            lua_pushcfunction(L, Lua_Physics_RaycastIgnoring); lua_setfield(L, -2, "RaycastIgnoring");
            lua_pushcfunction(L, Lua_Physics_ApplyImpulse); lua_setfield(L, -2, "ApplyImpulse");
            lua_pushcfunction(L, Lua_Physics_AddForce); lua_setfield(L, -2, "AddForce");
            lua_pushcfunction(L, Lua_Physics_AddTorque); lua_setfield(L, -2, "AddTorque");
            lua_pushcfunction(L, Lua_Physics_AddAngularImpulse); lua_setfield(L, -2, "AddAngularImpulse");
            lua_pushcfunction(L, Lua_Physics_SetLinearVelocity); lua_setfield(L, -2, "SetLinearVelocity");
            lua_pushcfunction(L, Lua_Physics_GetLinearVelocity); lua_setfield(L, -2, "GetLinearVelocity");
            lua_pushcfunction(L, Lua_Physics_SetAngularVelocity); lua_setfield(L, -2, "SetAngularVelocity");
            lua_pushcfunction(L, Lua_Physics_GetAngularVelocity); lua_setfield(L, -2, "GetAngularVelocity");
            lua_pushcfunction(L, Lua_Physics_IsGrounded); lua_setfield(L, -2, "IsGrounded");
            lua_pushcfunction(L, Lua_Physics_OverlapSphere); lua_setfield(L, -2, "OverlapSphere");
            lua_pushcfunction(L, Lua_Physics_Teleport); lua_setfield(L, -2, "Teleport");
            lua_pushcfunction(L, Lua_Physics_SetFriction); lua_setfield(L, -2, "SetFriction");
            lua_pushcfunction(L, Lua_Physics_GetFriction); lua_setfield(L, -2, "GetFriction");
            lua_pushcfunction(L, Lua_Physics_SetRestitution); lua_setfield(L, -2, "SetRestitution");
            lua_pushcfunction(L, Lua_Physics_GetRestitution); lua_setfield(L, -2, "GetRestitution");
        }
        lua_pop(L, 1);

        // 7. Camera table
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Camera_GetMain); lua_setfield(L, -2, "GetMain");
        lua_pushcfunction(L, Lua_Camera_SetMain); lua_setfield(L, -2, "SetMain");
        lua_pushcfunction(L, Lua_Camera_SetFOV); lua_setfield(L, -2, "SetFOV");
        lua_pushcfunction(L, Lua_Camera_Shake); lua_setfield(L, -2, "Shake");
        lua_pushcfunction(L, Lua_Camera_SetSpringArmAngles); lua_setfield(L, -2, "SetSpringArmAngles");
        lua_pushcfunction(L, Lua_Camera_GetSpringArmAngles); lua_setfield(L, -2, "GetSpringArmAngles");
        lua_pushcfunction(L, Lua_Camera_GetForward); lua_setfield(L, -2, "GetForward");
        lua_pushcfunction(L, Lua_Camera_GetRight); lua_setfield(L, -2, "GetRight");
        lua_setglobal(L, "Camera");

        // 7b. Particle table (GPU Sparks, Smoke, Fire, Rain & Preset Bursts)
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Particle_Spawn); lua_setfield(L, -2, "Spawn");
        lua_pushcfunction(L, Lua_Particle_Burst); lua_setfield(L, -2, "Burst");
        lua_setglobal(L, "Particle");

        // 7c. Light table (Point / Directional / Spot Light runtime control)
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Light_SetColor); lua_setfield(L, -2, "SetColor");
        lua_pushcfunction(L, Lua_Light_SetIntensity); lua_setfield(L, -2, "SetIntensity");
        lua_pushcfunction(L, Lua_Light_GetIntensity); lua_setfield(L, -2, "GetIntensity");
        lua_pushcfunction(L, Lua_Light_SetRadius); lua_setfield(L, -2, "SetRadius");
        lua_pushcfunction(L, Lua_Light_CreatePoint); lua_setfield(L, -2, "CreatePoint");
        lua_setglobal(L, "Light");

        // 8. Audio table
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Audio_Play); lua_setfield(L, -2, "Play");
        lua_pushcfunction(L, Lua_Audio_PlayMusic); lua_setfield(L, -2, "PlayMusic");
        lua_pushcfunction(L, Lua_Audio_CrossfadeMusic); lua_setfield(L, -2, "CrossfadeMusic");
        lua_pushcfunction(L, Lua_Audio_StopMusic); lua_setfield(L, -2, "StopMusic");
        lua_pushcfunction(L, Lua_Audio_FadeVolume); lua_setfield(L, -2, "FadeVolume");
        lua_pushcfunction(L, Lua_Audio_PlaySFX); lua_setfield(L, -2, "PlaySFX");
        lua_pushcfunction(L, Lua_Audio_PlayAt); lua_setfield(L, -2, "PlayAt");
        lua_pushcfunction(L, Lua_Audio_PlayCue); lua_setfield(L, -2, "PlayCue");
        lua_pushcfunction(L, Lua_Audio_PlayCueAt); lua_setfield(L, -2, "PlayCueAt");
        lua_pushcfunction(L, Lua_Audio_SetPitch); lua_setfield(L, -2, "SetPitch");
        lua_pushcfunction(L, Lua_Audio_Pause); lua_setfield(L, -2, "Pause");
        lua_pushcfunction(L, Lua_Audio_Resume); lua_setfield(L, -2, "Resume");
        lua_pushcfunction(L, Lua_Audio_Stop); lua_setfield(L, -2, "Stop");
        lua_pushcfunction(L, Lua_Audio_IsPlaying); lua_setfield(L, -2, "IsPlaying");
        lua_pushcfunction(L, Lua_Audio_IsPaused); lua_setfield(L, -2, "IsPaused");
        lua_pushcfunction(L, Lua_Audio_PauseAll); lua_setfield(L, -2, "PauseAll");
        lua_pushcfunction(L, Lua_Audio_ResumeAll); lua_setfield(L, -2, "ResumeAll");
        lua_pushcfunction(L, Lua_Audio_SetVolume); lua_setfield(L, -2, "SetVolume");
        lua_pushcfunction(L, Lua_Audio_GetVolume); lua_setfield(L, -2, "GetVolume");
        lua_pushcfunction(L, Lua_Audio_GetCurrentVolume); lua_setfield(L, -2, "GetCurrentVolume");
        lua_pushcfunction(L, Lua_Audio_SetBus); lua_setfield(L, -2, "SetBus");
        lua_pushcfunction(L, Lua_Audio_GetBus); lua_setfield(L, -2, "GetBus");
        lua_pushcfunction(L, Lua_Audio_SetMasterVolume); lua_setfield(L, -2, "SetMasterVolume");
        lua_pushcfunction(L, Lua_Audio_GetMasterVolume); lua_setfield(L, -2, "GetMasterVolume");
        lua_pushcfunction(L, Lua_Audio_SetSFXVolume); lua_setfield(L, -2, "SetSFXVolume");
        lua_pushcfunction(L, Lua_Audio_GetSFXVolume); lua_setfield(L, -2, "GetSFXVolume");
        lua_pushcfunction(L, Lua_Audio_SetMusicVolume); lua_setfield(L, -2, "SetMusicVolume");
        lua_pushcfunction(L, Lua_Audio_GetMusicVolume); lua_setfield(L, -2, "GetMusicVolume");
        lua_pushcfunction(L, Lua_Audio_SetBusVolume); lua_setfield(L, -2, "SetBusVolume");
        lua_pushcfunction(L, Lua_Audio_GetBusVolume); lua_setfield(L, -2, "GetBusVolume");
        lua_pushcfunction(L, Lua_Audio_SetBusMuted); lua_setfield(L, -2, "SetBusMuted");
        lua_pushcfunction(L, Lua_Audio_IsBusMuted); lua_setfield(L, -2, "IsBusMuted");
        lua_pushcfunction(L, Lua_Audio_PauseBus); lua_setfield(L, -2, "PauseBus");
        lua_pushcfunction(L, Lua_Audio_ResumeBus); lua_setfield(L, -2, "ResumeBus");
        lua_pushcfunction(L, Lua_Audio_StopBus); lua_setfield(L, -2, "StopBus");
        lua_pushcfunction(L, Lua_Audio_SaveSettings); lua_setfield(L, -2, "SaveSettings");
        lua_pushcfunction(L, Lua_Audio_LoadSettings); lua_setfield(L, -2, "LoadSettings");
        lua_setglobal(L, "Audio");

        lua_newtable(L);
        lua_pushstring(L, "Master"); lua_setfield(L, -2, "Master");
        lua_pushstring(L, "SFX");    lua_setfield(L, -2, "SFX");
        lua_pushstring(L, "Music");  lua_setfield(L, -2, "Music");
        lua_pushstring(L, "UI");     lua_setfield(L, -2, "UI");
        lua_setglobal(L, "AudioBus");

        // 8b. Script table (per-script lifecycle controls)
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Script_SetTickWhenPaused); lua_setfield(L, -2, "SetTickWhenPaused");
        lua_pushcfunction(L, Lua_Script_IsTickWhenPaused); lua_setfield(L, -2, "IsTickWhenPaused");
        lua_pushcfunction(L, Lua_Script_SetEnabled); lua_setfield(L, -2, "SetEnabled");
        lua_pushcfunction(L, Lua_Script_IsEnabled); lua_setfield(L, -2, "IsEnabled");
        lua_setglobal(L, "Script");

        // 9. Scene table
        lua_newtable(L);
        lua_pushcfunction(L, Lua_CreateEntity); lua_setfield(L, -2, "CreateEntity");
        lua_pushcfunction(L, Lua_DuplicateEntity); lua_setfield(L, -2, "DuplicateEntity");
        lua_pushcfunction(L, Lua_Scene_LoadLevel); lua_setfield(L, -2, "LoadLevel");
        lua_pushcfunction(L, Lua_Scene_Quit); lua_setfield(L, -2, "Quit");
        lua_pushcfunction(L, Lua_Scene_GetDeltaTime); lua_setfield(L, -2, "GetDeltaTime");
        lua_pushcfunction(L, Lua_Scene_IsEditor); lua_setfield(L, -2, "IsEditor");
        lua_pushcfunction(L, Lua_Scene_SetPaused); lua_setfield(L, -2, "SetPaused");
        lua_pushcfunction(L, Lua_Scene_IsPaused); lua_setfield(L, -2, "IsPaused");
        lua_setglobal(L, "Scene");

        // 10. HUD & UI Binding / Control helpers
        lua_newtable(L);
        lua_pushcfunction(L, Lua_HUD_Message); lua_setfield(L, -2, "Message");
        lua_setglobal(L, "HUD");

        lua_newtable(L);
        lua_pushcfunction(L, Lua_UI_SetBinding); lua_setfield(L, -2, "SetBinding");
        lua_pushcfunction(L, Lua_UI_SetVisible); lua_setfield(L, -2, "SetVisible");
        lua_pushcfunction(L, Lua_UI_IsVisible); lua_setfield(L, -2, "IsVisible");
        lua_pushcfunction(L, Lua_UI_SetText); lua_setfield(L, -2, "SetText");
        lua_pushcfunction(L, Lua_UI_OnClicked); lua_setfield(L, -2, "OnClicked");
        lua_pushcfunction(L, Lua_UI_SetFocus); lua_setfield(L, -2, "SetFocus");
        lua_pushcfunction(L, Lua_UI_Navigate); lua_setfield(L, -2, "Navigate");
        lua_pushcfunction(L, Lua_UI_Submit); lua_setfield(L, -2, "Submit");
        lua_pushcfunction(L, Lua_UI_GetFocused); lua_setfield(L, -2, "GetFocused");
        lua_pushcfunction(L, Lua_UI_GetValue); lua_setfield(L, -2, "GetValue");
        lua_pushcfunction(L, Lua_UI_SetValue); lua_setfield(L, -2, "SetValue");
        lua_setglobal(L, "UI");

        // 11. Graphics / RHI API
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Graphics_GetActiveBackend); lua_setfield(L, -2, "GetActiveBackend");
        lua_pushcfunction(L, Lua_Graphics_GetPreferredBackend); lua_setfield(L, -2, "GetPreferredBackend");
        lua_pushcfunction(L, Lua_Graphics_GetTargetedBackends); lua_setfield(L, -2, "GetTargetedBackends");
        lua_pushcfunction(L, Lua_Graphics_SetBackend); lua_setfield(L, -2, "SetBackend");
        lua_pushcfunction(L, Lua_Graphics_RestartWithBackend); lua_setfield(L, -2, "RestartWithBackend");
        lua_setglobal(L, "Graphics");

        // 12. Material runtime parameters & hit-flash API
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Material_SetScalar); lua_setfield(L, -2, "SetScalar");
        lua_pushcfunction(L, Lua_Material_GetScalar); lua_setfield(L, -2, "GetScalar");
        lua_pushcfunction(L, Lua_Material_SetVector2); lua_setfield(L, -2, "SetVector2");
        lua_pushcfunction(L, Lua_Material_SetVector3); lua_setfield(L, -2, "SetVector3");
        lua_pushcfunction(L, Lua_Material_SetColor); lua_setfield(L, -2, "SetColor");
        lua_pushcfunction(L, Lua_Material_SetHitFlash); lua_setfield(L, -2, "SetHitFlash");
        lua_pushcfunction(L, Lua_Material_TriggerHitFlash); lua_setfield(L, -2, "TriggerHitFlash");
        lua_pushcfunction(L, Lua_Material_Apply); lua_setfield(L, -2, "Apply");
        lua_setglobal(L, "Material");

        // 13. Vehicle Control & Telemetry API
        lua_newtable(L);
        lua_pushcfunction(L, Lua_Vehicle_SetUseExternalInput); lua_setfield(L, -2, "SetUseExternalInput");
        lua_pushcfunction(L, Lua_Vehicle_SetInput); lua_setfield(L, -2, "SetInput");
        lua_pushcfunction(L, Lua_Vehicle_GetSpeed); lua_setfield(L, -2, "GetSpeed");
        lua_pushcfunction(L, Lua_Vehicle_GetSpeedKmh); lua_setfield(L, -2, "GetSpeedKmh");
        lua_pushcfunction(L, Lua_Vehicle_GetRPM); lua_setfield(L, -2, "GetRPM");
        lua_pushcfunction(L, Lua_Vehicle_GetGear); lua_setfield(L, -2, "GetGear");
        lua_pushcfunction(L, Lua_Vehicle_IsGrounded); lua_setfield(L, -2, "IsGrounded");
        lua_setglobal(L, "Vehicle");

        // 14. PlayerStart API
        lua_newtable(L);
        lua_pushcfunction(L, Lua_PlayerStart_Find); lua_setfield(L, -2, "Find");
        lua_pushcfunction(L, Lua_PlayerStart_GetPosition); lua_setfield(L, -2, "GetPosition");
        lua_pushcfunction(L, Lua_PlayerStart_Respawn); lua_setfield(L, -2, "Respawn");
        lua_setglobal(L, "PlayerStart");
    }

}
