#pragma once
#include "Engivix/Core.h"
#include "Engivix/Physics/IPhysicsWorld.h"
#include <memory>
#include <glm/glm.hpp>

namespace Engivix {
    class Scene;

    class ENG_PHYSICS3D_API PhysicsWorld3D : public IPhysicsWorld {
    public:
        static void Init();
        static void Shutdown();

        PhysicsWorld3D(Scene* scene);
        ~PhysicsWorld3D() override;

        PhysicsSpace GetSpace() const override { return PhysicsSpace::ThreeDimensional; }

        void OnRuntimeStart() override;
        void OnRuntimeStop() override;
        void OnUpdateRuntime(float deltaTime) override;

        void AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse) override;
        void AddForce(uint32_t entityID, const glm::vec3& force) override;
        void AddForceAtPosition(uint32_t entityID, const glm::vec3& force, const glm::vec3& worldPosition) override;
        void AddTorque(uint32_t entityID, const glm::vec3& torque) override;
        void AddAngularImpulse(uint32_t entityID, const glm::vec3& angularImpulse) override;
        void SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity) override;
        glm::vec3 GetLinearVelocity(uint32_t entityID) override;
        void SetAngularVelocity(uint32_t entityID, const glm::vec3& angularVelocity) override;
        glm::vec3 GetAngularVelocity(uint32_t entityID) override;
        HitResult Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance) override;
        HitResult RaycastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float distance, uint32_t ignoreEntityID) override;
        HitResult SphereCastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance, uint32_t ignoreEntityID) override;
        void DestroyBody(uint32_t entityID) override;

        void MoveCharacter(uint32_t entityID, const glm::vec3& velocity, float deltaTime) override;
        void JumpCharacter(uint32_t entityID, float jumpSpeed) override;
        bool IsCharacterSupported(uint32_t entityID) override;
        bool IsCharacterOnGround(uint32_t entityID) override;
        bool IsCharacterOnSteepGround(uint32_t entityID) override;
        glm::vec3 GetCharacterGroundNormal(uint32_t entityID) override;
        glm::vec3 GetCharacterGroundVelocity(uint32_t entityID) override;
        glm::vec3 GetCharacterLinearVelocity(uint32_t entityID) override;
        void SetCharacterLinearVelocity(uint32_t entityID, const glm::vec3& velocity) override;
        void SetCharacterPosition(uint32_t entityID, const glm::vec3& position) override;
        void SetCharacterRotation(uint32_t entityID, const glm::quat& rotation) override;
        bool SetCharacterShapeDimensions(uint32_t entityID, float height, float radius) override;

        HitResult SphereCast(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance);
        void SetUseCCD(uint32_t entityID, bool useCCD) override;
        bool IsUsingCCD(uint32_t entityID) override;
        void Teleport(uint32_t entityID, const glm::vec3& position, bool resetVelocity = false) override;
        void TeleportTransform(uint32_t entityID, const glm::vec3& position, const glm::vec3& eulerRotation, bool resetVelocity = true) override;
        void SetFriction(uint32_t entityID, float friction) override;
        float GetFriction(uint32_t entityID) override;
        void SetRestitution(uint32_t entityID, float restitution) override;
        float GetRestitution(uint32_t entityID) override;

        float GetAccumulator() const { return m_Accumulator; }
        void ResetAccumulator() { m_Accumulator = 0.0f; }

    private:
        Scene* m_Scene = nullptr;
        void* m_PhysicsSystem = nullptr;
        void* m_JoltBoilerplate = nullptr;
        float m_Accumulator = 0.0f;
    };
}