#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    static PhysicsWorld::Create2DFn s_Create2DFn = nullptr;
    static PhysicsWorld::Create3DFn s_Create3DFn = nullptr;
    static PhysicsWorld::InitFn s_Init3DFn = nullptr;
    static PhysicsWorld::ShutdownFn s_Shutdown3DFn = nullptr;

    void PhysicsWorld::Register2D(Create2DFn fn) {
        s_Create2DFn = fn;
    }

    void PhysicsWorld::Register3D(Create3DFn fn, InitFn initFn, ShutdownFn shutdownFn) {
        s_Create3DFn = fn;
        s_Init3DFn = initFn;
        s_Shutdown3DFn = shutdownFn;
    }

    void PhysicsWorld::Init() {
        if (s_Init3DFn) {
            s_Init3DFn();
        }
    }

    void PhysicsWorld::Shutdown() {
        if (s_Shutdown3DFn) {
            s_Shutdown3DFn();
        }
    }

    PhysicsWorld::PhysicsWorld(Scene* scene)
        : m_Scene(scene)
    {
        if (s_Create2DFn) m_World2D = s_Create2DFn(scene);
        if (s_Create3DFn) m_World3D = s_Create3DFn(scene);
    }

    PhysicsWorld::~PhysicsWorld() = default;

    void PhysicsWorld::OnRuntimeStart() {
        m_Accumulator = 0.0f;
        if (m_World2D) m_World2D->OnRuntimeStart();
        if (m_World3D) m_World3D->OnRuntimeStart();
    }

    void PhysicsWorld::OnRuntimeStop() {
        m_Accumulator = 0.0f;
        if (m_World2D) m_World2D->OnRuntimeStop();
        if (m_World3D) m_World3D->OnRuntimeStop();
    }

    void PhysicsWorld::Step(float fixedDeltaTime) {
        if (!std::isfinite(fixedDeltaTime) || fixedDeltaTime <= 0.0f) return;
        if (m_World2D) m_World2D->OnUpdateRuntime(fixedDeltaTime);
        if (m_World3D) m_World3D->OnUpdateRuntime(fixedDeltaTime);
    }

    void PhysicsWorld::OnUpdateRuntime(float deltaTime) {
        if (!std::isfinite(deltaTime) || deltaTime <= 0.0f) return;
        m_Accumulator += std::min(deltaTime, 0.25f);
        constexpr float fixedTimeStep = 1.0f / 60.0f;
        constexpr int maxSteps = 5;
        int steps = 0;
        while (m_Accumulator >= fixedTimeStep && steps < maxSteps) {
            Step(fixedTimeStep);
            m_Accumulator -= fixedTimeStep;
            steps++;
        }
        if (m_Accumulator >= fixedTimeStep) {
            m_Accumulator = 0.0f;
        }
    }

    HitResult PhysicsWorld::Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance) {
        // Try 3D first, fall back to 2D
        if (m_World3D) {
            auto result = m_World3D->Raycast(origin, direction, distance);
            if (result.Hit) return result;
        }
        if (m_World2D) {
            return m_World2D->Raycast(origin, direction, distance);
        }
        return {};
    }

    HitResult PhysicsWorld::RaycastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float distance, uint32_t ignoreEntityID) {
        if (m_World3D) {
            auto result = m_World3D->RaycastIgnoring(origin, direction, distance, ignoreEntityID);
            if (result.Hit) return result;
        }
        if (m_World2D) {
            return m_World2D->RaycastIgnoring(origin, direction, distance, ignoreEntityID);
        }
        return {};
    }

    HitResult PhysicsWorld::SphereCast(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance) {
        if (m_World3D) {
            return Get3D()->SphereCast(origin, direction, radius, distance);
        }
        return {};
    }

    HitResult PhysicsWorld::SphereCastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance, uint32_t ignoreEntityID) {
        if (m_World3D) {
            return Get3D()->SphereCastIgnoring(origin, direction, radius, distance, ignoreEntityID);
        }
        return {};
    }

    void PhysicsWorld::DestroyBody(uint32_t entityID) {
        if (m_World3D) m_World3D->DestroyBody(entityID);
        if (m_World2D) m_World2D->DestroyBody(entityID);
    }

    void PhysicsWorld::AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse) {
        if (m_World3D) m_World3D->AddLinearImpulse(entityID, impulse);
        if (m_World2D) m_World2D->AddLinearImpulse(entityID, impulse);
    }

    void PhysicsWorld::AddForce(uint32_t entityID, const glm::vec3& force) {
        if (m_World3D) m_World3D->AddForce(entityID, force);
    }

    void PhysicsWorld::AddForceAtPosition(uint32_t entityID, const glm::vec3& force, const glm::vec3& worldPosition) {
        if (m_World3D) m_World3D->AddForceAtPosition(entityID, force, worldPosition);
    }

    void PhysicsWorld::AddTorque(uint32_t entityID, const glm::vec3& torque) {
        if (m_World3D) m_World3D->AddTorque(entityID, torque);
    }

    void PhysicsWorld::AddAngularImpulse(uint32_t entityID, const glm::vec3& angularImpulse) {
        if (m_World3D) m_World3D->AddAngularImpulse(entityID, angularImpulse);
    }

    void PhysicsWorld::SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity) {
        if (m_World3D) m_World3D->SetLinearVelocity(entityID, velocity);
        if (m_World2D) m_World2D->SetLinearVelocity(entityID, velocity);
    }

    glm::vec3 PhysicsWorld::GetLinearVelocity(uint32_t entityID) {
        if (m_World3D) return m_World3D->GetLinearVelocity(entityID);
        return glm::vec3(0.0f);
    }

    void PhysicsWorld::SetAngularVelocity(uint32_t entityID, const glm::vec3& angularVelocity) {
        if (m_World3D) m_World3D->SetAngularVelocity(entityID, angularVelocity);
    }

    glm::vec3 PhysicsWorld::GetAngularVelocity(uint32_t entityID) {
        if (m_World3D) return m_World3D->GetAngularVelocity(entityID);
        return glm::vec3(0.0f);
    }

    void PhysicsWorld::SetUseCCD(uint32_t entityID, bool useCCD) {
        if (m_World3D) m_World3D->SetUseCCD(entityID, useCCD);
    }

    bool PhysicsWorld::IsUsingCCD(uint32_t entityID) {
        if (m_World3D) return m_World3D->IsUsingCCD(entityID);
        return false;
    }

    void PhysicsWorld::Teleport(uint32_t entityID, const glm::vec3& position, bool resetVelocity) {
        if (m_World3D) {
            m_World3D->Teleport(entityID, position, resetVelocity);
            return;
        }
        if (m_Scene) {
            entt::entity e = static_cast<entt::entity>(entityID);
            if (m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<TransformComponent>(e)) {
                auto& tc = m_Scene->GetRegistry().get<TransformComponent>(e);
                tc.Translation = position;
                tc.LastCheckedTranslation = position;
                m_Scene->MarkSceneTransformDirty();
            }
        }
    }

    void PhysicsWorld::TeleportTransform(uint32_t entityID, const glm::vec3& position, const glm::vec3& eulerRotation, bool resetVelocity) {
        if (m_World3D) {
            m_World3D->TeleportTransform(entityID, position, eulerRotation, resetVelocity);
            return;
        }
        if (m_Scene) {
            entt::entity e = static_cast<entt::entity>(entityID);
            if (m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<TransformComponent>(e)) {
                auto& tc = m_Scene->GetRegistry().get<TransformComponent>(e);
                tc.Translation = position;
                tc.Rotation = eulerRotation;
                tc.LastCheckedTranslation = position;
                tc.LastCheckedRotation = eulerRotation;
                m_Scene->MarkSceneTransformDirty();
            }
        }
    }

    void PhysicsWorld::SetFriction(uint32_t entityID, float friction) {
        if (m_World3D) m_World3D->SetFriction(entityID, friction);
    }

    float PhysicsWorld::GetFriction(uint32_t entityID) {
        if (m_World3D) return m_World3D->GetFriction(entityID);
        return 0.5f;
    }

    void PhysicsWorld::SetRestitution(uint32_t entityID, float restitution) {
        if (m_World3D) m_World3D->SetRestitution(entityID, restitution);
    }

    float PhysicsWorld::GetRestitution(uint32_t entityID) {
        if (m_World3D) return m_World3D->GetRestitution(entityID);
        return 0.0f;
    }

    void PhysicsWorld::AddLinearImpulse2D(uint32_t entityID, const glm::vec2& impulse) {
        if (m_World2D) Get2D()->AddLinearImpulse2D(entityID, impulse);
    }

    void PhysicsWorld::SetLinearVelocity2D(uint32_t entityID, const glm::vec2& velocity) {
        if (m_World2D) Get2D()->SetLinearVelocity2D(entityID, velocity);
    }

    void PhysicsWorld::MoveCharacter(uint32_t entityID, const glm::vec3& velocity, float deltaTime) {
        if (m_World3D) Get3D()->MoveCharacter(entityID, velocity, deltaTime);
    }

    void PhysicsWorld::JumpCharacter(uint32_t entityID, float jumpSpeed) {
        if (m_World3D) Get3D()->JumpCharacter(entityID, jumpSpeed);
    }

    bool PhysicsWorld::IsCharacterSupported(uint32_t entityID) {
        if (m_World3D) return Get3D()->IsCharacterSupported(entityID);
        return false;
    }

    bool PhysicsWorld::IsCharacterOnGround(uint32_t entityID) {
        if (m_World3D) return Get3D()->IsCharacterOnGround(entityID);
        return false;
    }

    bool PhysicsWorld::IsCharacterOnSteepGround(uint32_t entityID) {
        if (m_World3D) return Get3D()->IsCharacterOnSteepGround(entityID);
        return false;
    }

    glm::vec3 PhysicsWorld::GetCharacterGroundNormal(uint32_t entityID) {
        if (m_World3D) return Get3D()->GetCharacterGroundNormal(entityID);
        return glm::vec3(0.0f, 1.0f, 0.0f);
    }

    glm::vec3 PhysicsWorld::GetCharacterGroundVelocity(uint32_t entityID) {
        if (m_World3D) return Get3D()->GetCharacterGroundVelocity(entityID);
        return glm::vec3(0.0f);
    }

    glm::vec3 PhysicsWorld::GetCharacterLinearVelocity(uint32_t entityID) {
        if (m_World3D) return Get3D()->GetCharacterLinearVelocity(entityID);
        return glm::vec3(0.0f);
    }

    void PhysicsWorld::SetCharacterLinearVelocity(uint32_t entityID, const glm::vec3& velocity) {
        if (m_World3D) Get3D()->SetCharacterLinearVelocity(entityID, velocity);
    }

    void PhysicsWorld::SetCharacterPosition(uint32_t entityID, const glm::vec3& position) {
        if (m_World3D) Get3D()->SetCharacterPosition(entityID, position);
    }

    void PhysicsWorld::SetCharacterRotation(uint32_t entityID, const glm::quat& rotation) {
        if (m_World3D) Get3D()->SetCharacterRotation(entityID, rotation);
    }

    bool PhysicsWorld::SetCharacterShapeDimensions(uint32_t entityID, float height, float radius) {
        if (m_World3D) return Get3D()->SetCharacterShapeDimensions(entityID, height, radius);
        return false;
    }

}
