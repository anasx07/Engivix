#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Core/KeyCodes.h"
#include <glm/glm.hpp>
#include <vector>

namespace Engivix {

    class ENGIVIX_API VehicleRigScript : public ScriptableEntity {
    public:
        // --- Virtual Hooks for Blueprint & C++ Customization ---
        virtual void OnVehicleThrottle(float throttle) {}
        virtual void OnVehicleSteer(float steer) {}
        virtual void OnVehicleBrake(float brake) {}
        virtual void OnGearShift(int newGear) {}
        virtual void OnCustomPhysicsMode(float deltaTime) {}

        // --- Lifecycle ---
        void OnCreate() override;
        void OnUpdate(float deltaTime) override;
        void OnDestroy() override;

        // --- Configurable Properties ---
        float MaxSpeed = 48.0f;      // ~172 km/h
        float Acceleration = 16.0f;
        float BrakeForce = 22.0f;
        float ReverseSpeed = 12.0f;
        float MaxSteerAngle = 32.0f;
        float SteerSpeed = 10.0f;
        float WheelRadius = 0.35f;

        float CameraDistance = 6.2f;
        float CameraHeight = 2.1f;
        float CameraLagSpeed = 6.0f;

    private:
        Entity FindOrCacheCamera();
        void CacheWheelEntities();
        void UpdateTransmissionAndAudio(float deltaTime);
        void UpdateChaseCamera(float deltaTime, PhysicsWorld* pw);
        void UpdateGAS(float deltaTime, float throttle, bool isBraking, bool isReversing, bool isHandbraking);

    private:
        Entity m_CameraEntity;
        std::vector<Entity> m_WheelEntities;
        float m_CurrentSpeed = 0.0f;
        float m_CurrentSteerAngle = 0.0f;
        int m_CurrentGear = 1;
        float m_EngineRPM = 850.0f;
        float m_WheelRotationAngle = 0.0f;
        float m_CameraYaw = 0.0f;
        glm::vec3 m_CurrentArmPos = { 0.0f, 0.0f, 0.0f };
        bool m_ArmInitialized = false;
    };

}
