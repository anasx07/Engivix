#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Core/KeyCodes.h"
#include <glm/glm.hpp>

namespace Engivix {

    enum class CharacterLocomotionState : uint8_t {
        Idle = 0,
        Walk,
        Run,
        JumpStart,
        InAir,
        LandRecovery
    };

    inline std::string LocomotionStateToString(CharacterLocomotionState state) {
        switch (state) {
            case CharacterLocomotionState::Idle:         return "Idle";
            case CharacterLocomotionState::Walk:         return "Walk";
            case CharacterLocomotionState::Run:          return "Run";
            case CharacterLocomotionState::JumpStart:    return "JumpStart";
            case CharacterLocomotionState::InAir:        return "InAir";
            case CharacterLocomotionState::LandRecovery: return "LandRecovery";
            default:                                     return "Idle";
        }
    }

    inline CharacterLocomotionState StringToLocomotionState(const std::string& str) {
        if (str == "Walk")                          return CharacterLocomotionState::Walk;
        if (str == "Run")                           return CharacterLocomotionState::Run;
        if (str == "JumpStart" || str == "Jump")    return CharacterLocomotionState::JumpStart;
        if (str == "InAir" || str == "Falling")     return CharacterLocomotionState::InAir;
        if (str == "LandRecovery" || str == "Landing") return CharacterLocomotionState::LandRecovery;
        return CharacterLocomotionState::Idle;
    }

    class ENGIVIX_API ThirdPersonCharacterScript : public ScriptableEntity {
    public:
        // --- Virtual Hooks for Blueprint & C++ Customization ---
        virtual void OnMovementUpdated(float deltaTime, const glm::vec3& velocity) {}
        virtual void OnJump() {}
        virtual void OnJumpStart() {}
        virtual void OnAirborne() {}
        virtual void OnLandRecovery(float impactSpeed) {}
        virtual void OnLanded() {}
        virtual void OnSprintStateChanged(bool isSprinting) {}
        virtual void OnLocomotionStateChanged(CharacterLocomotionState oldState, CharacterLocomotionState newState) {}
        virtual void OnAnimationStateChanged(const std::string& oldState, const std::string& newState) {}
        virtual void OnCustomPhysicsMode(float deltaTime) {}

        // --- Combat Hooks ---
        virtual void OnAttack() {}
        virtual void OnDamaged(const DamageEvent& event) {}
        virtual void OnParrySuccess(Entity attacker) {}
        virtual void OnParriedBy(Entity defender) {}
        virtual void OnPoiseBroken() {}
        virtual void OnFootstep(EPhysicalSurface surface, bool isRightFoot, const std::string& soundPath) {}
        virtual void OnLockOnTargetAcquired(Entity target) {}
        virtual void OnLockOnTargetLost() {}

        // --- Lifecycle ---
        void OnCreate() override;
        void OnUpdate(float deltaTime) override;
        void OnDestroy() override;
        void OnAnimNotify(const AnimNotifyEvent& notify) override;

        CharacterMovementComponent& GetMovement();
        CombatComponent& GetCombat();
        MeleeWeaponTracerComponent& GetWeaponTracer();
        HurtboxComponent& GetHurtboxes();

        // --- Configurable Properties ---
        float WalkSpeed = 5.5f;
        float SprintSpeed = 9.5f;
        float JumpForce = 7.5f;
        float MouseSensitivity = 0.18f;
        float TurnSmoothing = 14.0f;
        float CameraPitch = -15.0f;
        float CameraYaw = 0.0f;
        float MinPitch = -75.0f;
        float MaxPitch = 75.0f;

        float StepIntervalWalk = 0.45f;
        float StepIntervalSprint = 0.28f;

        // --- Skeletal Animation Locomotion Assets ---
        std::string IdleAnimPath = "";
        std::string WalkAnimPath = "";
        std::string RunAnimPath = "";
        std::string JumpAnimPath = "";       ///< Fallback / single-clip jump if detailed clips not set
        std::string JumpStartAnimPath = "";  ///< Takeoff / liftoff anticipation
        std::string InAirAnimPath = "";      ///< Airborne / falling loop
        std::string LandAnimPath = "";       ///< Touchdown landing recovery

        // --- Jump / Fall State Machine Tuning ---
        float JumpStartDuration = 0.25f;     ///< Time window for JumpStart takeoff before entering InAir
        float LandRecoveryDuration = 0.22f;  ///< Landing crouch recovery duration before returning to locomotion
        float LandCancelSpeed = 1.5f;        ///< If moving faster than this, quickly blend land into walk/run
        float JumpStartBlendTime = 0.08f;    ///< CrossFade time into Jump_Start
        float InAirBlendTime = 0.15f;        ///< CrossFade time into In_Air_Loop
        float LandRecoveryBlendTime = 0.06f; ///< CrossFade time into Land_Recovery
        float LocomotionBlendTime = 0.20f;   ///< CrossFade time back into Idle/Walk/Run

        bool LoadAnimGraph(const std::string& animGraphPath);

        // --- Surface-Aware Footstep Audio ---
        bool EnableSurfaceFootsteps = true;
        float FootstepVolumeWalk = 0.55f;
        float FootstepVolumeSprint = 0.85f;
        float FootstepPitchVariation = 0.08f;
        float FootstepRayDistance = 1.0f;
        EPhysicalSurface CurrentGroundSurface = EPhysicalSurface::Default;
        std::string LastFootstepSound = "";
        std::string LastAnimNotify = "";

        void PlayFootstepAudio(bool isRightFoot = false);
        void PlayLandingAudio(float impactSpeed);

        // --- Lock-On Combat & Directional Strafing (BlendSpace2D) ---
        float LockOnMaxDistance = 22.0f;           ///< Max target acquisition distance (m)
        float LockOnBreakDistance = 28.0f;         ///< Auto-unlock if target exceeds this range (m)
        float LockOnFOV = 120.0f;                  ///< Camera forward cone angle (degrees) for lock-on selection
        float LockOnCameraSmoothing = 10.0f;       ///< Smooth orbit camera tracking speed
        float LockOnCameraPitchBias = 8.0f;        ///< Downward camera pitch bias for over-the-shoulder framing
        glm::vec3 LockOnReticleOffset = { 0.0f, 1.35f, 0.0f }; ///< Vertical offset for reticle on target torso/head
        glm::vec4 LockOnReticleColor = { 1.0f, 0.82f, 0.15f, 1.0f }; ///< Gold diamond target reticle color
        float LockOnReticleSize = 0.28f;           ///< World-space radius of reticle indicator
        bool RequireLockOnLineOfSight = false;     ///< Optional physics raycast visibility check
        bool StrafeWhenAiming = true;              ///< Strafe (face camera/target) when guarding/aiming or locked on
        float LockOnSwitchMouseThreshold = 35.0f;  ///< Mouse X delta flick threshold to switch target

        bool ToggleLockOn();
        bool AcquireLockOnTarget();
        bool SetLockOnTarget(Entity target);
        void ClearLockOn();
        bool SwitchLockOnTarget(float directionRight);
        bool IsValidLockOnCandidate(Entity candidate) const;

        bool IsLockedOn() const { return m_IsLockedOn; }
        bool IsStrafing() const { return m_IsStrafing; }
        Entity GetLockOnTarget() const { return m_LockOnTarget; }
        float GetCurrentDirectionAngle() const { return m_CurrentDirectionAngle; }
        glm::vec3 GetLockOnReticleWorldPosition() const;
        void RenderLockOnReticle();

        CharacterLocomotionState GetLocomotionState() const { return m_LocomotionState; }
        bool IsAirborne() const {
            return m_LocomotionState == CharacterLocomotionState::JumpStart ||
                   m_LocomotionState == CharacterLocomotionState::InAir;
        }
        bool IsLanding() const { return m_LocomotionState == CharacterLocomotionState::LandRecovery; }
        float GetImpactSpeedOnLanding() const { return m_ImpactSpeedOnLanding; }

        void UpdateAnimation(float deltaTime);

    private:
        Entity FindOrCacheCamera();
        void UpdateCameraSpringArm(float deltaTime, PhysicsWorld* pw);
        void UpdateLockOn(float deltaTime, PhysicsWorld* pw);
        void UpdateGAS(float deltaTime, bool isMoving, bool isSprinting, bool isGrounded);

    private:
        Entity m_CameraEntity;
        Entity m_LockOnTarget;
        bool m_IsLockedOn = false;
        bool m_IsStrafing = false;
        float m_CurrentDirectionAngle = 0.0f;
        float m_ReticlePulsePhase = 0.0f;
        float m_TargetSwitchCooldown = 0.0f;
        glm::vec3 m_CurrentArmPos = { 0.0f, 0.0f, 0.0f };
        bool m_ArmInitialized = false;
        bool m_WasGrounded = true;
        bool m_IsSprinting = false;
        bool m_CursorLocked = true;
        float m_StepTimer = 0.0f;
        bool m_NextFootIsRight = false;
        std::string m_CurrentAnimState = "Idle";
        CharacterLocomotionState m_LocomotionState = CharacterLocomotionState::Idle;
        float m_JumpStateTimer = 0.0f;
        float m_LandStateTimer = 0.0f;
        float m_ImpactSpeedOnLanding = 0.0f;
        std::string m_LoadedAnimGraphPath = "";
    };

}
