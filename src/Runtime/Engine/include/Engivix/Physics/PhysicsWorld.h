#pragma once
#include "Engivix/Core.h"
#include "Engivix/Physics/IPhysicsWorld.h"
#include <memory>
#include <glm/glm.hpp>

namespace Engivix {

    class Scene;
    class PhysicsWorld2D;
    class PhysicsWorld3D;

    // Unified physics world — owns both 2D and 3D backends internally.
    // Scene interacts with a single PhysicsWorld instead of two separate worlds.
    class ENGIVIX_API PhysicsWorld {
    public:
        using Create2DFn = std::unique_ptr<IPhysicsWorld>(*)(Scene*);
        using Create3DFn = std::unique_ptr<IPhysicsWorld>(*)(Scene*);
        using InitFn = void(*)();
        using ShutdownFn = void(*)();

        static void Register2D(Create2DFn fn);
        static void Register3D(Create3DFn fn, InitFn initFn = nullptr, ShutdownFn shutdownFn = nullptr);

        static void Init();
        static void Shutdown();

        PhysicsWorld(Scene* scene);
        ~PhysicsWorld();

        // Scene lifecycle (calls both 2D and 3D backends)
        void OnRuntimeStart();
        void OnRuntimeStop();
        void Step(float fixedDeltaTime);
        void OnUpdateRuntime(float deltaTime); // Directly forwards to Step(deltaTime)

        // ────── Unified Queries ──────

        HitResult Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance);
        HitResult RaycastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float distance, uint32_t ignoreEntityID);
        HitResult SphereCast(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance);
        HitResult SphereCastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance, uint32_t ignoreEntityID);

        // ────── Rigidbody ──────

        void DestroyBody(uint32_t entityID);
        void AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse);
        void AddForce(uint32_t entityID, const glm::vec3& force);
        void AddForceAtPosition(uint32_t entityID, const glm::vec3& force, const glm::vec3& worldPosition);
        void AddTorque(uint32_t entityID, const glm::vec3& torque);
        void AddAngularImpulse(uint32_t entityID, const glm::vec3& angularImpulse);
        void SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity);
        glm::vec3 GetLinearVelocity(uint32_t entityID);
        void SetAngularVelocity(uint32_t entityID, const glm::vec3& angularVelocity);
        glm::vec3 GetAngularVelocity(uint32_t entityID);
        void SetUseCCD(uint32_t entityID, bool useCCD);
        bool IsUsingCCD(uint32_t entityID);
        void Teleport(uint32_t entityID, const glm::vec3& position, bool resetVelocity = false);
        void TeleportTransform(uint32_t entityID, const glm::vec3& position, const glm::vec3& eulerRotation, bool resetVelocity = true);
        void SetFriction(uint32_t entityID, float friction);
        float GetFriction(uint32_t entityID);
        void SetRestitution(uint32_t entityID, float restitution);
        float GetRestitution(uint32_t entityID);

        // 2D-specific
        void AddLinearImpulse2D(uint32_t entityID, const glm::vec2& impulse);
        void SetLinearVelocity2D(uint32_t entityID, const glm::vec2& velocity);

        // ────── Character Controller (3D) ──────

        void MoveCharacter(uint32_t entityID, const glm::vec3& velocity, float deltaTime);
        void JumpCharacter(uint32_t entityID, float jumpSpeed);
        bool IsCharacterSupported(uint32_t entityID);
        bool IsCharacterOnGround(uint32_t entityID);
        bool IsCharacterOnSteepGround(uint32_t entityID);
        glm::vec3 GetCharacterGroundNormal(uint32_t entityID);
        glm::vec3 GetCharacterGroundVelocity(uint32_t entityID);
        glm::vec3 GetCharacterLinearVelocity(uint32_t entityID);
        void SetCharacterLinearVelocity(uint32_t entityID, const glm::vec3& velocity);
        void SetCharacterPosition(uint32_t entityID, const glm::vec3& position);
        void SetCharacterRotation(uint32_t entityID, const glm::quat& rotation);
        bool SetCharacterShapeDimensions(uint32_t entityID, float height, float radius);

        // ────── Backend Access ──────

        IPhysicsWorld* Get2D() { return m_World2D.get(); }
        IPhysicsWorld* Get3D() { return m_World3D.get(); }

        bool Is2DEnabled() const { return m_World2D != nullptr; }
        bool Is3DEnabled() const { return m_World3D != nullptr; }
        float GetAccumulator() const { return m_Accumulator; }

    private:
        Scene* m_Scene = nullptr;
        std::unique_ptr<IPhysicsWorld> m_World2D;
        std::unique_ptr<IPhysicsWorld> m_World3D;
        float m_Accumulator = 0.0f;
    };

}
