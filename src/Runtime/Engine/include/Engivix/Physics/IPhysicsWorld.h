#pragma once
#include "Engivix/Core.h"
#include <glm/glm.hpp>

namespace Engivix {

enum class PhysicsSpace {
    TwoDimensional,
    ThreeDimensional
};

struct HitResult {
    bool Hit = false;
    uint32_t EntityID = 0xffffffff;
    glm::vec3 Position = { 0.0f, 0.0f, 0.0f };
    glm::vec3 Normal = { 0.0f, 0.0f, 0.0f };
    float Distance = 0.0f;
};

class ENGIVIX_API IPhysicsWorld {
public:
    virtual ~IPhysicsWorld() = default;

    virtual PhysicsSpace GetSpace() const = 0;

    virtual void OnRuntimeStart() = 0;
    virtual void OnRuntimeStop() = 0;
    virtual void OnUpdateRuntime(float deltaTime) = 0;

    virtual void AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse) = 0;
    virtual void AddForce(uint32_t entityID, const glm::vec3& force) { (void)entityID; (void)force; }
    virtual void AddForceAtPosition(uint32_t entityID, const glm::vec3& force, const glm::vec3& worldPosition) {
        (void)worldPosition;
        AddForce(entityID, force);
    }
    virtual void AddTorque(uint32_t entityID, const glm::vec3& torque) { (void)entityID; (void)torque; }
    virtual void AddAngularImpulse(uint32_t entityID, const glm::vec3& angularImpulse) { (void)entityID; (void)angularImpulse; }
    virtual void SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity) = 0;
    virtual glm::vec3 GetLinearVelocity(uint32_t entityID) { return glm::vec3(0.0f); }
    virtual void SetAngularVelocity(uint32_t entityID, const glm::vec3& angularVelocity) { (void)entityID; (void)angularVelocity; }
    virtual glm::vec3 GetAngularVelocity(uint32_t entityID) { (void)entityID; return glm::vec3(0.0f); }
    virtual HitResult Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance) = 0;
    virtual HitResult RaycastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float distance, uint32_t ignoreEntityID) {
        (void)ignoreEntityID;
        return Raycast(origin, direction, distance);
    }
    virtual HitResult SphereCastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance, uint32_t ignoreEntityID) {
        (void)origin; (void)direction; (void)radius; (void)distance; (void)ignoreEntityID;
        return HitResult{};
    }
    virtual void DestroyBody(uint32_t entityID) {}

    virtual void AddLinearImpulse2D(uint32_t entityID, const glm::vec2& impulse) {}
    virtual void SetLinearVelocity2D(uint32_t entityID, const glm::vec2& velocity) {}
    virtual void MoveCharacter(uint32_t entityID, const glm::vec3& velocity, float deltaTime) {}
    virtual void JumpCharacter(uint32_t entityID, float jumpSpeed) {}
    virtual bool IsCharacterSupported(uint32_t entityID) { return false; }
    virtual bool IsCharacterOnGround(uint32_t entityID) { return false; }
    virtual bool IsCharacterOnSteepGround(uint32_t entityID) { return false; }
    virtual glm::vec3 GetCharacterGroundNormal(uint32_t entityID) { return glm::vec3(0.0f, 1.0f, 0.0f); }
    virtual glm::vec3 GetCharacterGroundVelocity(uint32_t entityID) { return glm::vec3(0.0f); }
    virtual glm::vec3 GetCharacterLinearVelocity(uint32_t entityID) { return glm::vec3(0.0f); }
    virtual void SetCharacterLinearVelocity(uint32_t entityID, const glm::vec3& velocity) {}
    virtual void SetCharacterPosition(uint32_t entityID, const glm::vec3& position) {}
    virtual void SetCharacterRotation(uint32_t entityID, const glm::quat& rotation) {}
    virtual bool SetCharacterShapeDimensions(uint32_t entityID, float height, float radius) {
        (void)entityID; (void)height; (void)radius;
        return false;
    }
    virtual HitResult SphereCast(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance) { return {}; }
    virtual void SetUseCCD(uint32_t entityID, bool useCCD) {}
    virtual bool IsUsingCCD(uint32_t entityID) { return false; }

    virtual void Teleport(uint32_t entityID, const glm::vec3& position, bool resetVelocity = false) {
        (void)entityID; (void)position; (void)resetVelocity;
    }
    virtual void TeleportTransform(uint32_t entityID, const glm::vec3& position, const glm::vec3& eulerRotation, bool resetVelocity = true) {
        (void)eulerRotation;
        Teleport(entityID, position, resetVelocity);
    }
    virtual void SetFriction(uint32_t entityID, float friction) { (void)entityID; (void)friction; }
    virtual float GetFriction(uint32_t entityID) { (void)entityID; return 0.5f; }
    virtual void SetRestitution(uint32_t entityID, float restitution) { (void)entityID; (void)restitution; }
    virtual float GetRestitution(uint32_t entityID) { (void)entityID; return 0.0f; }
};

}