#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/Scene.h"

namespace Engivix {

    void ScriptableEntity::AddLinearImpulse2D(const glm::vec2& impulse)
    {
        if (auto* pw = m_Entity.GetScene()->GetPhysicsWorld()) {
            pw->AddLinearImpulse2D((uint32_t)m_Entity.GetHandle(), impulse);
        }
    }

    void ScriptableEntity::SetLinearVelocity2D(const glm::vec2& velocity)
    {
        if (auto* pw = m_Entity.GetScene()->GetPhysicsWorld()) {
            pw->SetLinearVelocity2D((uint32_t)m_Entity.GetHandle(), velocity);
        }
    }

    void ScriptableEntity::AddLinearImpulse3D(const glm::vec3& impulse)
    {
        if (auto* pw = m_Entity.GetScene()->GetPhysicsWorld()) {
            pw->AddLinearImpulse((uint32_t)m_Entity.GetHandle(), impulse);
        }
    }

    void ScriptableEntity::SetLinearVelocity3D(const glm::vec3& velocity)
    {
        if (auto* pw = m_Entity.GetScene()->GetPhysicsWorld()) {
            pw->SetLinearVelocity((uint32_t)m_Entity.GetHandle(), velocity);
        }
    }

    TimerHandle ScriptableEntity::SetTimer(float rate, std::function<void()> callback, bool loop) {
        return m_Entity.GetScene()->GetTimerManager().SetTimer(rate, std::move(callback), loop);
    }

    void ScriptableEntity::ClearTimer(TimerHandle handle) {
        m_Entity.GetScene()->GetTimerManager().ClearTimer(handle);
    }

}
