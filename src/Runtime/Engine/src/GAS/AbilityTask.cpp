#include "Engivix/GAS/AbilityTask.h"
#include "Engivix/Input.h"
#include "Engivix/Scene/Components.h"
#include <cmath>

namespace Engivix {

    // -------------------------------------------------------------------------
    // AbilityTask_WaitDelay
    // -------------------------------------------------------------------------
    std::shared_ptr<AbilityTask_WaitDelay> AbilityTask_WaitDelay::WaitDelay(
        GameplayAbility* ability, Entity actor, float time
    ) {
        auto task = std::shared_ptr<AbilityTask_WaitDelay>(new AbilityTask_WaitDelay(ability, actor, time));
        task->Activate();
        return task;
    }

    void AbilityTask_WaitDelay::Activate() {
        m_IsActive = true;
        m_IsFinished = false;
        m_ElapsedTime = 0.0f;

        if (m_Duration <= 0.0f) {
            EndTask();
            OnFinish.Broadcast();
        }
    }

    void AbilityTask_WaitDelay::Tick(float deltaTime) {
        if (!m_IsActive || m_IsFinished || !std::isfinite(deltaTime) || deltaTime < 0.0f) return;

        m_ElapsedTime += deltaTime;
        if (m_ElapsedTime >= m_Duration) {
            EndTask();
            OnFinish.Broadcast();
        }
    }

    // -------------------------------------------------------------------------
    // AbilityTask_WaitInputRelease
    // -------------------------------------------------------------------------
    std::shared_ptr<AbilityTask_WaitInputRelease> AbilityTask_WaitInputRelease::WaitInputRelease(
        GameplayAbility* ability, Entity actor, KeyCode key
    ) {
        auto task = std::shared_ptr<AbilityTask_WaitInputRelease>(new AbilityTask_WaitInputRelease(ability, actor, key));
        task->Activate();
        return task;
    }

    void AbilityTask_WaitInputRelease::Activate() {
        m_IsActive = true;
        m_IsFinished = false;
        m_HeldTime = 0.0f;
    }

    void AbilityTask_WaitInputRelease::Tick(float deltaTime) {
        if (!m_IsActive || m_IsFinished || !std::isfinite(deltaTime) || deltaTime < 0.0f) return;

        m_HeldTime += deltaTime;
        if (m_Key != KeyCode::Unknown) {
            if (!Input::IsKeyPressed(m_Key)) {
                EndTask();
                OnRelease.Broadcast(m_HeldTime);
            }
        }
    }

    // -------------------------------------------------------------------------
    // AbilityTask_WaitOverlap
    // -------------------------------------------------------------------------
    std::shared_ptr<AbilityTask_WaitOverlap> AbilityTask_WaitOverlap::WaitOverlap(
        GameplayAbility* ability, Entity actor, float timeout
    ) {
        auto task = std::shared_ptr<AbilityTask_WaitOverlap>(new AbilityTask_WaitOverlap(ability, actor, timeout));
        task->Activate();
        return task;
    }

    void AbilityTask_WaitOverlap::Activate() {
        m_IsActive = true;
        m_IsFinished = false;
        m_ElapsedTime = 0.0f;
    }

    void AbilityTask_WaitOverlap::Tick(float deltaTime) {
        if (!m_IsActive || m_IsFinished || !std::isfinite(deltaTime) || deltaTime < 0.0f) return;

        m_ElapsedTime += deltaTime;
        if (m_Timeout > 0.0f && m_ElapsedTime >= m_Timeout) {
            EndTask();
            OnTimeout.Broadcast();
        }
    }

    void AbilityTask_WaitOverlap::NotifyOverlap(Entity other) {
        if (!m_IsActive || m_IsFinished) return;

        EndTask();
        OnOverlap.Broadcast(other);
    }

    // -------------------------------------------------------------------------
    // AbilityTask_PlayMontageAndWait
    // -------------------------------------------------------------------------
    std::shared_ptr<AbilityTask_PlayMontageAndWait> AbilityTask_PlayMontageAndWait::PlayMontageAndWait(
        GameplayAbility* ability,
        Entity actor,
        const std::string& montageName,
        float duration,
        float playRate
    ) {
        auto task = std::shared_ptr<AbilityTask_PlayMontageAndWait>(
            new AbilityTask_PlayMontageAndWait(ability, actor, montageName, duration, playRate)
        );
        task->Activate();
        return task;
    }

    void AbilityTask_PlayMontageAndWait::Activate() {
        m_IsActive = true;
        m_IsFinished = false;
        m_ElapsedTime = 0.0f;

        // If actor has an AnimatorComponent, trigger animation if available
        if (m_OwnerActor.IsValid() && m_OwnerActor.HasComponent<AnimatorComponent>()) {
            // Animator setup or trigger
        }

        if (m_Duration <= 0.0f) {
            EndTask();
            OnCompleted.Broadcast();
        }
    }

    void AbilityTask_PlayMontageAndWait::Tick(float deltaTime) {
        if (!m_IsActive || m_IsFinished || !std::isfinite(deltaTime) || deltaTime < 0.0f) return;

        m_ElapsedTime += deltaTime * std::max(0.01f, m_PlayRate);
        if (m_ElapsedTime >= m_Duration) {
            EndTask();
            OnCompleted.Broadcast();
        }
    }

    void AbilityTask_PlayMontageAndWait::Cancel() {
        if (m_IsActive && !m_IsFinished) {
            EndTask();
            OnInterrupted.Broadcast();
        }
    }

}
