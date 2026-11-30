#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ComponentReflection.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <functional>
#include <algorithm>

namespace Engivix {

    class Scene;
    class Entity;

    /// Primary locomotion and physics state for the Kinematic Character Controller
    enum class MovementMode : uint8_t {
        None = 0,     ///< Character is completely frozen/immobilized
        Walking,      ///< Standard grounded locomotion with stairs, slope handling & friction
        Falling,      ///< Airborne state governed by gravity scale, air control & terminal fall speed
        Crouching,    ///< Low-profile locomotion with reduced speed and capsule clearance
        Sliding,      ///< Ground slide with dynamic slope acceleration and velocity conversion
        Flying,       ///< 3D unconstrained locomotion (noclip / spectator / swimming)
        Custom        ///< User-defined movement modes (wall run, zipline, etc.)
    };

    /// Controller input intent passed every frame
    struct MovementInput {
        glm::vec3 MoveDirection = glm::vec3(0.0f); ///< Normalized desired movement direction (world space)
        bool WantsSprint = false;                 ///< Sprint button is held
        bool WantsCrouch = false;                 ///< Crouch button is held / toggled
        bool WantsJump = false;                   ///< Jump button is held
        bool JumpJustPressed = false;             ///< Jump button transition: Up -> Down
        bool JumpJustReleased = false;            ///< Jump button transition: Down -> Up (for variable jump height)
    };

    /// Advanced AAA Kinematic Character Controller (KCC) & Movement Component
    /// Features:
    /// - Jolt CharacterVirtual Capsule sweep & slide with sub-stepping
    /// - Step-Climbing (walk up stairs < MaxStepHeight without blocking)
    /// - Stick-to-floor down stairs and slopes
    /// - Steep slope sliding when slope angle > MaxSlopeAngle
    /// - Platform inertia & momentum carryover from moving bodies/trains/elevators
    /// - Juicy Platforming: Coyote Time (150ms) & Jump Buffering (120ms)
    /// - Variable Jump Cut-Off (holding jump = high jump, tapping = low jump)
    /// - Air Control & Terminal Velocity clamping
    /// - Sprint-to-Slide with downhill slope momentum boost
    struct ENGIVIX_API CharacterMovementComponent {
        // ────── 1. Locomotion Tuning ──────
        MovementMode Mode = MovementMode::Walking;
        float WalkSpeed = 5.0f;               ///< Base walking velocity (m/s)
        float SprintSpeed = 9.5f;             ///< Sprint velocity (m/s)
        float CrouchSpeed = 2.5f;             ///< Crouch locomotion velocity (m/s)
        float Acceleration = 45.0f;           ///< Horizontal acceleration rate (m/s^2)
        float GroundFriction = 8.0f;          ///< Ground deceleration friction coefficient
        float BrakingDeceleration = 12.0f;    ///< Braking deceleration when input is zero (m/s^2)
        float TurnSmoothing = 14.0f;          ///< Mesh rotation slerp smoothing factor
        bool OrientRotationToMovement = true; ///< Automatically orient actor towards movement direction
        bool UseControllerDesiredRotation = false; ///< Rotate toward DesiredFacingYaw when strafing/locked-on
        float DesiredFacingYaw = 0.0f;        ///< Target facing yaw in radians when strafing/locked-on

        // ────── 2. Slopes & Stairs (Sweep & Slide) ──────
        float MaxSlopeAngle = glm::radians(50.0f); ///< Maximum walkable slope angle (radians)
        float MaxStepHeight = 0.45f;               ///< Maximum vertical step obstacle for stair climbing (m)
        float StickToFloorDistance = 0.5f;         ///< Downward snap distance for stair/slope adherence (m)
        float SlopeSlideFriction = 0.8f;           ///< Reduced friction when sliding on steep slopes
        float SlopeSlideGravityBoost = 1.25f;      ///< Downhill gravity acceleration multiplier

        // ────── 3. Jumping & Air Control (Juicy Platforming) ──────
        float JumpZVelocity = 8.5f;           ///< Vertical jump impulse velocity (m/s)
        float AirControl = 0.35f;             ///< Lateral steering authority while airborne (0.0 to 1.0)
        float AirFriction = 0.4f;             ///< Lateral aerodynamic drag while falling
        float GravityScale = 1.8f;            ///< Gravity multiplier for snappy platformer responsiveness
        float TerminalFallSpeed = 50.0f;      ///< Maximum allowed downward falling velocity (m/s)
        float JumpCutOffMultiplier = 0.5f;    ///< Upward velocity reduction ratio on early jump release
        int MaxJumpCount = 1;                 ///< Multi-jump allowance (1 = single jump, 2 = double jump)
        int CurrentJumpCount = 0;             ///< Number of jumps performed since last grounded

        // ────── 4. Platforming Buffers ──────
        float CoyoteTimeDuration = 0.15f;     ///< Time window after leaving ledge to still jump (seconds)
        float JumpBufferDuration = 0.12f;     ///< Time window before landing where jump input is buffered (seconds)

        // ────── 5. Sprint-to-Slide Mechanics ──────
        float MinSlideSpeed = 3.5f;           ///< Minimum speed required to initiate slide (m/s)
        float MaxSlideSpeed = 14.0f;          ///< Maximum slide speed cap (m/s)
        float SlideFriction = 1.2f;           ///< Sliding friction deceleration coefficient
        float SlideDuration = 1.2f;           ///< Maximum duration of a slide before auto-recovering (seconds)
        float SlideImpulseBoost = 2.0f;       ///< Initial speed kick upon triggering slide (m/s)
        float SlideSlopeThresholdAngle = glm::radians(18.0f); ///< Ground slope angle at or above which crouching initiates a downhill slide

        // ────── 6. Moving Platform Inertia Carryover ──────
        bool ImpartPlatformVelocity = true;         ///< Synchronize velocity with moving floor/elevator
        bool ImpartPlatformMomentumOnJump = true;   ///< Transfer platform momentum to air velocity on jump
        float MaxPlatformInheritedVelocity = 25.0f; ///< Cap on inherited platform speed (m/s)

        // ────── 7. Stance Dimensions ──────
        float StandingHeight = 1.8f;
        float CrouchingHeight = 1.0f;
        float CapsuleRadius = 0.4f;
        float CurrentCapsuleHeight = 1.8f;
        bool CeilingBlocked = false;                ///< True when overhead geometry prevents standing up from crouch

        // ────── 8. Runtime State ──────
        glm::vec3 Velocity = glm::vec3(0.0f);
        glm::vec3 GroundNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec3 GroundVelocity = glm::vec3(0.0f);
        glm::vec3 LastPlatformVelocity = glm::vec3(0.0f);
        glm::vec3 SlideDirection = glm::vec3(0.0f);
        float SlideCurrentSpeed = 0.0f;
        float SlideTimer = 0.0f;
        float CoyoteTimer = 0.0f;
        float JumpBufferTimer = 0.0f;
        bool IsGrounded = true;
        bool WasGrounded = true;
        bool IsOnSteepSlope = false;
        bool IsSliding = false;
        bool IsCrouching = false;
        bool IsSprinting = false;

        // ────── 9. Event Callbacks ──────
        std::function<void(MovementMode oldMode, MovementMode newMode)> OnMovementModeChanged;
        std::function<void()> OnJumped;
        std::function<void(float impactSpeed)> OnLanded;
        std::function<void()> OnSlideStarted;
        std::function<void()> OnSlideEnded;

        // ────── 10. Core API ──────
        CharacterMovementComponent() = default;
        CharacterMovementComponent(const CharacterMovementComponent&) = default;

        /// Updates character movement simulation for the current frame
        void UpdateMovement(float deltaTime, const MovementInput& input, Scene* scene, Entity entity);

        /// Evaluates if character is in a valid state to initiate a jump
        bool CanJump() const {
            return (IsGrounded || CoyoteTimer > 0.0f) && (CurrentJumpCount < MaxJumpCount);
        }

        /// Performs upward ceiling raycasts to verify there is clearance to stand up to StandingHeight
        bool CanStandUp(Scene* scene, Entity entity) const;

        /// Executes a jump immediately with platform momentum
        void PerformJump(Scene* scene, Entity entity);

        /// Cuts upward jump velocity on early key release (variable jump height)
        void StopJumping();

        /// Manually enters slide mode
        void StartSlide();

        /// Ends slide mode and transitions to walking or crouching
        void StopSlide();

        /// Returns horizontal speed in m/s (ignoring vertical component)
        float GetCurrentHorizontalSpeed() const {
            return glm::length(glm::vec2(Velocity.x, Velocity.z));
        }

        /// Reflection registration for details panel and serialization
        ENG_COMPONENT(CharacterMovementComponent, 2,
            Reflect::MakeField("WalkSpeed", &CharacterMovementComponent::WalkSpeed),
            Reflect::MakeField("SprintSpeed", &CharacterMovementComponent::SprintSpeed),
            Reflect::MakeField("CrouchSpeed", &CharacterMovementComponent::CrouchSpeed),
            Reflect::MakeField("Acceleration", &CharacterMovementComponent::Acceleration),
            Reflect::MakeField("GroundFriction", &CharacterMovementComponent::GroundFriction),
            Reflect::MakeField("BrakingDeceleration", &CharacterMovementComponent::BrakingDeceleration),
            Reflect::MakeField("TurnSmoothing", &CharacterMovementComponent::TurnSmoothing),
            Reflect::MakeField("OrientRotationToMovement", &CharacterMovementComponent::OrientRotationToMovement),
            Reflect::MakeField("UseControllerDesiredRotation", &CharacterMovementComponent::UseControllerDesiredRotation),
            Reflect::MakeField("DesiredFacingYaw", &CharacterMovementComponent::DesiredFacingYaw),
            Reflect::MakeField("MaxSlopeAngle", &CharacterMovementComponent::MaxSlopeAngle),
            Reflect::MakeField("MaxStepHeight", &CharacterMovementComponent::MaxStepHeight),
            Reflect::MakeField("StickToFloorDistance", &CharacterMovementComponent::StickToFloorDistance),
            Reflect::MakeField("SlopeSlideFriction", &CharacterMovementComponent::SlopeSlideFriction),
            Reflect::MakeField("SlopeSlideGravityBoost", &CharacterMovementComponent::SlopeSlideGravityBoost),
            Reflect::MakeField("JumpZVelocity", &CharacterMovementComponent::JumpZVelocity),
            Reflect::MakeField("AirControl", &CharacterMovementComponent::AirControl),
            Reflect::MakeField("AirFriction", &CharacterMovementComponent::AirFriction),
            Reflect::MakeField("GravityScale", &CharacterMovementComponent::GravityScale),
            Reflect::MakeField("TerminalFallSpeed", &CharacterMovementComponent::TerminalFallSpeed),
            Reflect::MakeField("JumpCutOffMultiplier", &CharacterMovementComponent::JumpCutOffMultiplier),
            Reflect::MakeField("MaxJumpCount", &CharacterMovementComponent::MaxJumpCount),
            Reflect::MakeField("CoyoteTimeDuration", &CharacterMovementComponent::CoyoteTimeDuration),
            Reflect::MakeField("JumpBufferDuration", &CharacterMovementComponent::JumpBufferDuration),
            Reflect::MakeField("MinSlideSpeed", &CharacterMovementComponent::MinSlideSpeed),
            Reflect::MakeField("MaxSlideSpeed", &CharacterMovementComponent::MaxSlideSpeed),
            Reflect::MakeField("SlideFriction", &CharacterMovementComponent::SlideFriction),
            Reflect::MakeField("SlideDuration", &CharacterMovementComponent::SlideDuration),
            Reflect::MakeField("SlideImpulseBoost", &CharacterMovementComponent::SlideImpulseBoost),
            Reflect::MakeField("SlideSlopeThresholdAngle", &CharacterMovementComponent::SlideSlopeThresholdAngle),
            Reflect::MakeField("ImpartPlatformVelocity", &CharacterMovementComponent::ImpartPlatformVelocity),
            Reflect::MakeField("ImpartPlatformMomentumOnJump", &CharacterMovementComponent::ImpartPlatformMomentumOnJump),
            Reflect::MakeField("MaxPlatformInheritedVelocity", &CharacterMovementComponent::MaxPlatformInheritedVelocity),
            Reflect::MakeField("StandingHeight", &CharacterMovementComponent::StandingHeight),
            Reflect::MakeField("CrouchingHeight", &CharacterMovementComponent::CrouchingHeight),
            Reflect::MakeField("CapsuleRadius", &CharacterMovementComponent::CapsuleRadius)
        )
    };

}
