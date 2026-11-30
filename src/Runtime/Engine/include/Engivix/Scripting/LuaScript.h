#pragma once
#include "Engivix/Scene/ScriptableEntity.h"
#include <string>
#include <filesystem>

struct lua_State;

namespace Engivix {

    ENGIVIX_API std::string ResolveLuaProjectPath(const std::string& rawPath);
    void RegisterLuaGameplayBindings(lua_State* L);

    class ENGIVIX_API LuaScript : public ScriptableEntity {
    public:
        LuaScript(const std::string& filePath);
        virtual ~LuaScript();

        virtual void OnCreate() override;
        virtual void OnUpdate(float deltaTime) override;
        virtual void OnFixedUpdate(float fixedDeltaTime) override;
        virtual void OnDestroy() override;
        virtual void CallMethod(const std::string& methodName) override;

        void AttachToEntityAndCreate(Entity entity) {
            m_Entity = entity;
            OnCreate();
        }

        const std::string& GetFilePath() const { return m_FilePath; }
        void TriggerReload();

        virtual void OnCollisionBegin(Entity other) override;
        virtual void OnCollisionEnd(Entity other) override;
        virtual void OnTriggerEnter(Entity other) override;
        virtual void OnTriggerExit(Entity other) override;
        virtual void OnAnimNotify(const AnimNotifyEvent& notify) override;

        lua_State* GetLuaState() const { return L; }

        bool GetGlobalBoolean(const std::string& name, bool defaultVal = false) const;
        int64_t GetGlobalInteger(const std::string& name, int64_t defaultVal = 0) const;
        double GetGlobalNumber(const std::string& name, double defaultVal = 0.0) const;
        std::string GetGlobalString(const std::string& name, const std::string& defaultVal = "") const;

        std::shared_ptr<bool> m_Alive;
        std::shared_ptr<bool> m_HasError;

    private:
        void CreateEnvironmentTable();
        void ClearCachedRefs();
        int m_EnvRef = -1;
        int m_OnCreateRef = -1;
        int m_OnUpdateRef = -1;
        int m_OnFixedUpdateRef = -1;
        int m_OnDestroyRef = -1;
        std::string m_FilePath;
        lua_State* L = nullptr;
        std::filesystem::file_time_type m_LastWriteTime;
    };

}
