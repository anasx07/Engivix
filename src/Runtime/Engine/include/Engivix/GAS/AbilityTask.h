#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Core/Delegates.h"
#include "Engivix/Core/KeyCodes.h"
#include <string>
#include <memory>
#include <vector>
#include <functional>

namespace Engivix {

    class GameplayAbility;

    // -------------------------------------------------------------------------
    // AbilityTask: Latent asynchronous task running within an ability lifecycle
    // -------------------------------------------------------------------------
    class ENGIVIX_API AbilityTask : public std::enable_shared_from_this<AbilityTask> {
    public:
        virtual ~AbilityTask() = default;

        virtual void Activate() = 0;
        virtual void Tick(float deltaTime) {}
        virtual void Cancel() { EndTask(); }

        void EndTask() {
            m_IsActive = false;
            m_IsFinished = true;
        }

        [[nodiscard]] bool IsActive() const noexcept { return m_IsActive; }
        [[nodiscard]] bool IsFinished() const noexcept { return m_IsFinished; }
        [[nodiscard]] Entity GetOwnerActor() const noexcept { return m_OwnerActor; }

    protected:
        AbilityTask(GameplayAbility* ownerAbility, Entity ownerActor)
            : m_OwnerAbility(ownerAbility), m_OwnerActor(ownerActor) {}

        GameplayAbility* m_OwnerAbility = nullptr;
        Entity m_OwnerActor;
        bool m_IsActive = false;
        bool m_IsFinished = false;
    };

    // -------------------------------------------------------------------------
    // AbilityTask_WaitDelay
    // -------------------------------------------------------------------------
    class ENGIVIX_API AbilityTask_WaitDelay : public AbilityTask {
    public:
        static std::shared_ptr<AbilityTask_WaitDelay> WaitDelay(GameplayAbility* ability, Entity actor, float time);

        void Activate() override;
        void Tick(float deltaTime) override;

        TMulticastDelegate<> OnFinish;

    private:
        AbilityTask_WaitDelay(GameplayAbility* ability, Entity actor, float time)
            : AbilityTask(ability, actor), m_Duration(time) {}

        float m_Duration = 0.0f;
        float m_ElapsedTime = 0.0f;
    };

    // -------------------------------------------------------------------------
    // AbilityTask_WaitInputRelease
    // -------------------------------------------------------------------------
    class ENGIVIX_API AbilityTask_WaitInputRelease : public AbilityTask {
    public:
        static std::shared_ptr<AbilityTask_WaitInputRelease> WaitInputRelease(GameplayAbility* ability, Entity actor, KeyCode key);

        void Activate() override;
        void Tick(float deltaTime) override;

        TMulticastDelegate<float> OnRelease; // Broadcasts elapsed held time

    private:
        AbilityTask_WaitInputRelease(GameplayAbility* ability, Entity actor, KeyCode key)
            : AbilityTask(ability, actor), m_Key(key) {}

        KeyCode m_Key = KeyCode::Unknown;
        float m_HeldTime = 0.0f;
    };

    // -------------------------------------------------------------------------
    // AbilityTask_WaitOverlap
    // -------------------------------------------------------------------------
    class ENGIVIX_API AbilityTask_WaitOverlap : public AbilityTask {
    public:
        static std::shared_ptr<AbilityTask_WaitOverlap> WaitOverlap(GameplayAbility* ability, Entity actor, float timeout = 5.0f);

        void Activate() override;
        void Tick(float deltaTime) override;
        void NotifyOverlap(Entity other);

        TMulticastDelegate<Entity> OnOverlap;
        TMulticastDelegate<> OnTimeout;

    private:
        AbilityTask_WaitOverlap(GameplayAbility* ability, Entity actor, float timeout)
            : AbilityTask(ability, actor), m_Timeout(timeout) {}

        float m_Timeout = 5.0f;
        float m_ElapsedTime = 0.0f;
    };

    // -------------------------------------------------------------------------
    // AbilityTask_PlayMontageAndWait
    // -------------------------------------------------------------------------
    class ENGIVIX_API AbilityTask_PlayMontageAndWait : public AbilityTask {
    public:
        static std::shared_ptr<AbilityTask_PlayMontageAndWait> PlayMontageAndWait(
            GameplayAbility* ability,
            Entity actor,
            const std::string& montageName,
            float duration = 1.0f,
            float playRate = 1.0f
        );

        void Activate() override;
        void Tick(float deltaTime) override;
        void Cancel() override;

        TMulticastDelegate<> OnCompleted;
        TMulticastDelegate<> OnInterrupted;

    private:
        AbilityTask_PlayMontageAndWait(GameplayAbility* ability, Entity actor, std::string montageName, float duration, float rate)
            : AbilityTask(ability, actor), m_MontageName(std::move(montageName)), m_Duration(duration), m_PlayRate(rate) {}

        std::string m_MontageName;
        float m_Duration = 1.0f;
        float m_PlayRate = 1.0f;
        float m_ElapsedTime = 0.0f;
    };

}
