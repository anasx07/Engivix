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
        float MaxSpeed = 46.0f;      // ~165 km/h
        float Acceleration = 15.0f;
        float BrakeForce = 24.0f;
        float ReverseSpeed = 12.0f;
        float MaxSteerAngle = 32.0f;
        float SteerSpeed = 9.0f;
        float WheelRadius = 0.35f;

        // 4-Wheel Raycast Suspension Tuning
        float SuspensionRestLength = 0.55f;
        float SuspensionStiffness = 38.0f;
        float SuspensionDamper = 5.5f;
        float LateralGrip = 9.5f;
        float DriftLateralGrip = 2.1f;
        float AerodynamicDrag = 0.08f;

        // Decoupled Input (set true for AI opponents or custom Lua/Blueprint driving)
        bool UseExternalInput = false;
        void SetExternalInput(float throttle, float steer, bool handbrake) {
            m_ExternalThrottle = glm::clamp(throttle, -1.0f, 1.0f);
            m_ExternalSteer = glm::clamp(steer, -1.0f, 1.0f);
            m_ExternalHandbrake = handbrake;
        }

        float CameraDistance = 6.2f;
        float CameraHeight = 2.1f;
        float CameraLagSpeed = 6.0f;
        float CameraAutoRecenterDelay = 1.2f;
        float CameraAutoRecenterSpeed = 3.2f;
        float CameraBaseFOVDeg = 60.0f;
        float CameraMaxSpeedFOVDeg = 76.0f;

        // Read-only telemetry
        bool IsGrounded() const { return m_GroundedWheels > 0; }
        int GetGroundedWheelCount() const { return m_GroundedWheels; }
        float GetCurrentSpeed() const { return m_CurrentSpeed; }
        float GetEngineRPM() const { return m_EngineRPM; }
        int GetCurrentGear() const { return m_CurrentGear; }
        float GetWheelbase() const { return m_Wheelbase; }
        float GetTrackWidth() const { return m_TrackWidth; }

    private:
        Entity FindOrCacheCamera();
        void CacheWheelEntities();
        void UpdateTransmissionAndAudio(float deltaTime);
        void UpdateChaseCamera(float deltaTime, PhysicsWorld* pw);
        void UpdateGAS(float deltaTime, float throttle, bool isBraking, bool isReversing, bool isHandbraking);

    private:
        struct WheelVisualBinding {
            Entity entity;
            int cornerIndex = -1; // 0=FL, 1=FR, 2=RL, 3=RR
            bool isFront = false;
            bool isDisc = false;
            glm::vec3 restLocalPos{ 0.0f };
            glm::quat restLocalRot{ 1.0f, 0.0f, 0.0f, 0.0f };
            glm::vec3 localSpinAxis{ 1.0f, 0.0f, 0.0f };
            glm::vec3 localSteerAxis{ 0.0f, 1.0f, 0.0f };
            float restCarY = 0.35f;
            float parentUpScale = 1.0f;
        };

        Entity m_CameraEntity;
        std::vector<Entity> m_WheelEntities;
        std::vector<WheelVisualBinding> m_WheelBindings;
        float m_CurrentSpeed = 0.0f;
        float m_CurrentSteerAngle = 0.0f;
        int m_CurrentGear = 1;
        float m_EngineRPM = 850.0f;
        float m_WheelRotationAngle = 0.0f;
        float m_CameraYaw = 0.0f;
        glm::vec3 m_CurrentArmPos = { 0.0f, 0.0f, 0.0f };
        bool m_ArmInitialized = false;

        // Suspension & chassis feel state (auto-populated from Wheel_FL/FR/RL/RR child transforms)
        glm::vec3 m_WheelMounts[4] = {
            { -0.98f, 0.65f,  1.30f }, // FL
            {  0.98f, 0.65f,  1.30f }, // FR
            { -0.98f, 0.65f, -1.30f }, // RL
            {  0.98f, 0.65f, -1.30f }  // RR
        };
        float m_Wheelbase = 2.60f;
        float m_TrackWidth = 1.96f;
        float m_ExternalThrottle = 0.0f;
        float m_ExternalSteer = 0.0f;
        bool m_ExternalHandbrake = false;

        int m_GroundedWheels = 0;
        float m_WheelCompression[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        float m_WheelVisualY[4] = { 0.35f, 0.35f, 0.35f, 0.35f };
        float m_WheelOmega[4] = { 0.0f, 0.0f, 0.0f, 0.0f };      // Per-wheel angular velocity (rad/s)
        float m_WheelAngle[4] = { 0.0f, 0.0f, 0.0f, 0.0f };      // Per-wheel accumulated spin angle (rad)
        float m_WheelSlipRatio[4] = { 0.0f, 0.0f, 0.0f, 0.0f };  // Per-wheel longitudinal slip ratio
        float m_FlippedTimer = 0.0f;
        float m_YawRad = 0.0f;
        float m_VisualPitch = 0.0f;
        float m_VisualRoll = 0.0f;

        // Forza-style free-orbit + auto-recenter + dynamic FOV state
        float m_OrbitYawOffset = 0.0f;
        float m_OrbitPitchOffset = 0.0f;
        float m_TimeSinceOrbitInput = 999.0f;
        bool m_WasOrbiting = false;
        glm::vec2 m_LastMousePos = { 0.0f, 0.0f };

        // Forza/GT Gearbox Shift Delay, Clutch Kick, Exhaust Pop & Acoustic Doppler/Reverb state
        float m_ShiftTimer = 0.0f;
        float m_ClutchKickTimer = 0.0f;
        float m_ExhaustPopTimer = 0.0f;
        float m_PrevThrottleInput = 0.0f;
        float m_TunnelReverbFactor = 0.0f;
        glm::vec3 m_PrevCarPos = { 0.0f, 0.0f, 0.0f };
        glm::vec3 m_PrevListenerPos = { 0.0f, 0.0f, 0.0f };
        bool m_HasPrevDopplerPos = false;

        // Continuous Dynamic Skidmark Ribbon Meshes (2 ribbons: RL & RR — zero Outliner decal spam!)
        struct RibbonSample {
            glm::vec3 Left{ 0.0f };
            glm::vec3 Right{ 0.0f };
            float Alpha = 1.0f;
            bool BreakStrip = false;
        };
        entt::entity m_SkidRibbonEntity[2] = { entt::null, entt::null };
        std::vector<RibbonSample> m_SkidRibbonPoints[2];
        bool m_WasWheelSkidding[2] = { false, false };
        float m_SkidmarkCooldown = 0.0f;

        // Single GPU Particle Emitter for Drift Tire Smoke (zero sphere-puff entity spam!)
        entt::entity m_DriftSmokeEmitterEntity = entt::null;
    };

}
