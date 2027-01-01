#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <glm/gtc/constants.hpp>
#include <array>
#include <cmath>

namespace Engivix {

    void CharacterMovementComponent::UpdateMovement(float deltaTime, const MovementInput& input, Scene* scene, Entity entity) {
        if (!std::isfinite(deltaTime) || deltaTime <= 0.0f || !entity.IsValid()) return;

        PhysicsWorld* pw = scene ? scene->GetPhysicsWorld() : nullptr;
        uint32_t handle = (uint32_t)entity.GetHandle();

        // ────── 1. Query Physics World Ground State ──────
        if (pw && pw->Is3DEnabled()) {
            IsGrounded = pw->IsCharacterSupported(handle) || pw->IsCharacterOnGround(handle);
            IsOnSteepSlope = pw->IsCharacterOnSteepGround(handle);
            GroundNormal = pw->GetCharacterGroundNormal(handle);
            GroundVelocity = pw->GetCharacterGroundVelocity(handle);
            Velocity = pw->GetCharacterLinearVelocity(handle);

            if (IsGrounded && ImpartPlatformVelocity) {
                LastPlatformVelocity = GroundVelocity;
            } else if (!IsGrounded) {
                // Preserve LastPlatformVelocity for coyote/jump window? Kept until landed/zeroed on ground
            }
        } else {
            if (IsGrounded && ImpartPlatformVelocity) {
                LastPlatformVelocity = GroundVelocity;
            }
        }

        float curSlopeAngle = std::acos(glm::clamp(GroundNormal.y, -1.0f, 1.0f));
        glm::vec3 downhillHoriz(GroundNormal.x, 0.0f, GroundNormal.z);
        float downhillHorizLen = glm::length(downhillHoriz);
        bool onSlideSlope = IsGrounded && (IsOnSteepSlope || (curSlopeAngle >= SlideSlopeThresholdAngle && downhillHorizLen > 0.01f));

        // ────── 2. Ground & Landing Detection ──────
        if (!WasGrounded && IsGrounded) {
            // Landing occurred
            CurrentJumpCount = 0;
            CoyoteTimer = 0.0f;
            float impactSpeed = std::abs(Velocity.y);

            if (Mode == MovementMode::Falling) {
                MovementMode oldMode = Mode;
                Mode = IsCrouching ? MovementMode::Crouching : MovementMode::Walking;
                if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
            }

            if (OnLanded) OnLanded(impactSpeed);

            // Process Jump Buffering: If jump was buffered shortly before landing, fire it now
            if (JumpBufferTimer > 0.0f) {
                JumpBufferTimer = 0.0f;
                PerformJump(scene, entity);
                return;
            }
        } else if (WasGrounded && !IsGrounded && Mode != MovementMode::Falling) {
            // Walked off an edge without jumping: start Coyote Time window
            CoyoteTimer = CoyoteTimeDuration;
            MovementMode oldMode = Mode;
            Mode = MovementMode::Falling;
            if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
        }

        // ────── 3. Decrement Platforming Timers ──────
        if (CoyoteTimer > 0.0f) {
            CoyoteTimer = std::max(0.0f, CoyoteTimer - deltaTime);
        }
        if (JumpBufferTimer > 0.0f) {
            JumpBufferTimer = std::max(0.0f, JumpBufferTimer - deltaTime);
        }

        // ────── 4. Jump Inputs ──────
        if (input.JumpJustPressed) {
            if (CanJump()) {
                PerformJump(scene, entity);
                if (pw && pw->Is3DEnabled()) {
                    pw->SetCharacterLinearVelocity(handle, Velocity);
                } else if (entity.HasComponent<TransformComponent>()) {
                    entity.GetComponent<TransformComponent>().Translation += Velocity * deltaTime;
                }
                WasGrounded = false;
                return;
            } else {
                // Not grounded or past coyote time: buffer jump input
                JumpBufferTimer = JumpBufferDuration;
            }
        }

        if (input.JumpJustReleased) {
            StopJumping();
        }

        // ────── 5. Dynamic Crouch, Ceiling Clearance Check & Slope Slide ──────
        float moveInputLen = glm::length(glm::vec2(input.MoveDirection.x, input.MoveDirection.z));
        IsSprinting = input.WantsSprint && (moveInputLen > 0.01f) && !input.WantsCrouch && !IsCrouching && !IsSliding;

        // Trigger slide automatically on steep slopes or when pressing crouch at sprint speed / on an incline ramp
        if (!IsSliding && IsGrounded) {
            if (IsOnSteepSlope || (input.WantsCrouch && (GetCurrentHorizontalSpeed() >= MinSlideSpeed || onSlideSlope))) {
                StartSlide();
                // Align slide vector downhill if player initiated slide from standstill/slow speed on a ramp
                if (downhillHorizLen > 0.01f && GetCurrentHorizontalSpeed() < MinSlideSpeed) {
                    SlideDirection = downhillHoriz / downhillHorizLen;
                    SlideCurrentSpeed = std::max(SlideCurrentSpeed, MinSlideSpeed);
                }
            }
        }

        bool wantsLowProfile = input.WantsCrouch || IsSliding || IsOnSteepSlope;
        if (IsCrouching && !wantsLowProfile) {
            CeilingBlocked = !CanStandUp(scene, entity);
            if (!CeilingBlocked) {
                IsCrouching = false;
                if (Mode == MovementMode::Crouching) {
                    MovementMode oldMode = Mode;
                    Mode = IsGrounded ? MovementMode::Walking : MovementMode::Falling;
                    if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
                }
            } else {
                // Blocked by low ceiling overhead -> remain crouched
                IsCrouching = true;
                if (IsGrounded && !IsSliding && Mode != MovementMode::Crouching) {
                    MovementMode oldMode = Mode;
                    Mode = MovementMode::Crouching;
                    if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
                }
            }
        } else if (wantsLowProfile) {
            CeilingBlocked = false;
            if (!IsCrouching) {
                IsCrouching = true;
                if (IsGrounded && !IsSliding && Mode != MovementMode::Crouching) {
                    MovementMode oldMode = Mode;
                    Mode = MovementMode::Crouching;
                    if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
                }
            }
        } else {
            CeilingBlocked = false;
        }

        // Sync live physical & ECS Capsule height between StandingHeight and CrouchingHeight
        float desiredHeight = (IsCrouching || IsSliding) ? CrouchingHeight : StandingHeight;
        if (std::abs(desiredHeight - CurrentCapsuleHeight) > 0.01f) {
            bool resized = true;
            if (pw && pw->Is3DEnabled()) {
                resized = pw->SetCharacterShapeDimensions(handle, desiredHeight, CapsuleRadius);
            } else if (entity.HasComponent<CapsuleColliderComponent>()) {
                auto& cap = entity.GetComponent<CapsuleColliderComponent>();
                if (entity.HasComponent<TransformComponent>()) {
                    entity.GetComponent<TransformComponent>().Translation.y += (desiredHeight - CurrentCapsuleHeight) * 0.5f;
                }
                cap.Height = desiredHeight;
                cap.Radius = CapsuleRadius;
            }
            if (resized) {
                CurrentCapsuleHeight = desiredHeight;
            } else if (desiredHeight > CurrentCapsuleHeight) {
                // Physics shape expansion rejected due to obstruction
                CeilingBlocked = true;
                IsCrouching = true;
                if (!IsSliding && IsGrounded) Mode = MovementMode::Crouching;
            }
        }

        // ────── 6. Locomotion Mode Simulation ──────
        if (Mode == MovementMode::Sliding) {
            if (!onSlideSlope) {
                SlideTimer -= deltaTime;
            }

            // Accelerate downhill along incline slope normal
            if (downhillHorizLen > 0.01f) {
                glm::vec3 downhillDir = downhillHoriz / downhillHorizLen;
                float sinSlope = std::sin(curSlopeAngle);
                glm::vec3 slideVec = SlideDirection * SlideCurrentSpeed;
                slideVec += downhillDir * (9.81f * GravityScale * sinSlope * SlopeSlideGravityBoost * deltaTime);
                float newSpd = glm::length(glm::vec2(slideVec.x, slideVec.z));
                if (newSpd > 0.001f) {
                    SlideDirection = glm::normalize(glm::vec3(slideVec.x, 0.0f, slideVec.z));
                    SlideCurrentSpeed = std::min(newSpd, MaxSlideSpeed);
                }
            }

            // Apply slide friction deceleration (reduced on slopes)
            float effectiveFriction = onSlideSlope ? (SlideFriction * SlopeSlideFriction) : SlideFriction;
            float slideDecel = BrakingDeceleration * effectiveFriction * deltaTime;
            SlideCurrentSpeed = std::max(0.0f, SlideCurrentSpeed - slideDecel);

            bool shouldExitSlide = !IsGrounded || (!onSlideSlope && !IsOnSteepSlope && (SlideCurrentSpeed < MinSlideSpeed * 0.6f || SlideTimer <= 0.0f));
            if (shouldExitSlide) {
                if (!input.WantsCrouch) {
                    CeilingBlocked = !CanStandUp(scene, entity);
                    IsCrouching = CeilingBlocked;
                } else {
                    IsCrouching = true;
                }
                StopSlide();
            } else {
                Velocity.x = SlideDirection.x * SlideCurrentSpeed;
                Velocity.z = SlideDirection.z * SlideCurrentSpeed;
            }
        } else if (Mode == MovementMode::Walking || Mode == MovementMode::Crouching) {
            float targetSpeed = IsCrouching ? CrouchSpeed : (IsSprinting ? SprintSpeed : WalkSpeed);
            glm::vec3 horizVel(Velocity.x, 0.0f, Velocity.z);

            if (moveInputLen > 0.001f) {
                glm::vec3 targetHorizVel = input.MoveDirection * targetSpeed;
                glm::vec3 delta = targetHorizVel - horizVel;
                float maxAccel = Acceleration * deltaTime;

                const float deltaLen = glm::length(delta);
                if (deltaLen > maxAccel && deltaLen > 1e-6f) {
                    delta = (delta / deltaLen) * maxAccel;
                }
                horizVel += delta;
            } else {
                // Braking deceleration with ground friction
                float curSpeed = glm::length(horizVel);
                if (curSpeed > 0.001f) {
                    float drop = BrakingDeceleration * GroundFriction * deltaTime;
                    float newSpeed = std::max(0.0f, curSpeed - drop);
                    horizVel = (horizVel / curSpeed) * newSpeed;
                }
            }

            // Steep slope slide down
            if (IsOnSteepSlope) {
                glm::vec3 gravity(0.0f, -9.81f, 0.0f);
                glm::vec3 steepSlide = gravity - glm::dot(gravity, GroundNormal) * GroundNormal;
                horizVel += steepSlide * SlopeSlideGravityBoost * deltaTime;
            }

            Velocity.x = horizVel.x;
            Velocity.z = horizVel.z;
        } else if (Mode == MovementMode::Falling) {
            // Mid-air lateral control
            glm::vec3 horizVel(Velocity.x, 0.0f, Velocity.z);
            if (moveInputLen > 0.001f) {
                glm::vec3 targetAirVel = input.MoveDirection * WalkSpeed;
                glm::vec3 airDelta = (targetAirVel - horizVel) * AirControl * Acceleration * deltaTime;
                horizVel += airDelta;
            }

            // Aerodynamic air drag
            horizVel *= std::clamp(1.0f - AirFriction * deltaTime, 0.0f, 1.0f);
            Velocity.x = horizVel.x;
            Velocity.z = horizVel.z;

            // Gravity integration
            float g = -9.81f * GravityScale;
            Velocity.y += g * deltaTime;
            if (Velocity.y < -TerminalFallSpeed) {
                Velocity.y = -TerminalFallSpeed;
            }
        }

        // ────── 7. Push Velocity to Physics or Kinematic Transform ──────
        if (pw && pw->Is3DEnabled()) {
            pw->SetCharacterLinearVelocity(handle, Velocity);
        } else if (entity.HasComponent<TransformComponent>()) {
            // Headless / fallback simulation (includes moving platform carryover if grounded)
            glm::vec3 netDisp = Velocity * deltaTime;
            if (IsGrounded && ImpartPlatformVelocity) {
                netDisp += GroundVelocity * deltaTime;
            }
            entity.GetComponent<TransformComponent>().Translation += netDisp;
        }

        // ────── 8. Orient Rotation to Movement or Controller/Lock-On Desired Yaw ──────
        if (entity.HasComponent<TransformComponent>()) {
            bool hasTargetYaw = false;
            float targetYaw = 0.0f;

            if (OrientRotationToMovement) {
                float horizSpeed = GetCurrentHorizontalSpeed();
                if (horizSpeed > 0.1f) {
                    targetYaw = atan2(-Velocity.x, -Velocity.z);
                    hasTargetYaw = true;
                }
            } else if (UseControllerDesiredRotation) {
                targetYaw = DesiredFacingYaw;
                hasTargetYaw = true;
            }

            if (hasTargetYaw) {
                auto& tc = entity.GetComponent<TransformComponent>();
                glm::vec3 curForward = tc.GetOrientation() * glm::vec3(0.0f, 0.0f, -1.0f);
                float curYaw = std::atan2(-curForward.x, -curForward.z);
                float diff = glm::mod(targetYaw - curYaw + glm::pi<float>(), glm::two_pi<float>()) - glm::pi<float>();
                float newYaw = curYaw + diff * glm::clamp(TurnSmoothing * deltaTime, 0.0f, 1.0f);
                newYaw = glm::mod(newYaw + glm::pi<float>(), glm::two_pi<float>()) - glm::pi<float>();
                tc.SetRotation(glm::vec3(0.0f, newYaw, 0.0f));
                if (pw && pw->Is3DEnabled()) {
                    pw->SetCharacterRotation(handle, tc.GetOrientation());
                }
            }
        }

        WasGrounded = IsGrounded;
    }

    bool CharacterMovementComponent::CanStandUp(Scene* scene, Entity entity) const {
        if (!scene || !entity || !entity.HasComponent<TransformComponent>()) return true;

        PhysicsWorld* pw = scene->GetPhysicsWorld();
        if (!pw || !pw->Is3DEnabled()) return true;

        float currentHeight = CurrentCapsuleHeight;
        if (entity.HasComponent<CapsuleColliderComponent>()) {
            currentHeight = entity.GetComponent<CapsuleColliderComponent>().Height;
        }
        if (currentHeight >= StandingHeight - 0.01f) return true;

        glm::vec3 centerPos = entity.GetComponent<TransformComponent>().Translation;
        if (entity.HasComponent<CapsuleColliderComponent>()) {
            centerPos += entity.GetComponent<CapsuleColliderComponent>().Offset;
        }

        // Bottom of current crouched capsule to top of standing capsule (+ 5cm safety margin)
        float currentBottomY = centerPos.y - (currentHeight * 0.5f);
        float standingTopY = currentBottomY + StandingHeight + 0.05f;
        float rayLength = std::max(0.1f, standingTopY - centerPos.y);

        float r = CapsuleRadius * 0.65f;
        const std::array<glm::vec3, 5> offsets = {{
            glm::vec3(0.0f, 0.0f, 0.0f),
            glm::vec3( r,   0.0f, 0.0f),
            glm::vec3(-r,   0.0f, 0.0f),
            glm::vec3(0.0f, 0.0f,  r),
            glm::vec3(0.0f, 0.0f, -r)
        }};

        uint32_t selfID = (uint32_t)entity.GetHandle();
        glm::vec3 up(0.0f, 1.0f, 0.0f);
        for (const auto& off : offsets) {
            HitResult hit = pw->RaycastIgnoring(centerPos + off, up, rayLength, selfID);
            if (hit.Hit && hit.EntityID != selfID) {
                return false;
            }
        }
        return true;
    }

    void CharacterMovementComponent::PerformJump(Scene* scene, Entity entity) {
        Velocity.y = JumpZVelocity;

        // Impart moving platform inertia
        if (ImpartPlatformMomentumOnJump && glm::length(LastPlatformVelocity) > 0.01f) {
            glm::vec3 platformImpulse = LastPlatformVelocity;
            float pLen = glm::length(platformImpulse);
            if (pLen > MaxPlatformInheritedVelocity) {
                platformImpulse = (platformImpulse / pLen) * MaxPlatformInheritedVelocity;
            }
            Velocity.x += platformImpulse.x;
            Velocity.z += platformImpulse.z;
        }

        IsGrounded = false;
        CoyoteTimer = 0.0f;
        JumpBufferTimer = 0.0f;
        CurrentJumpCount++;

        MovementMode oldMode = Mode;
        Mode = MovementMode::Falling;

        if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
        if (OnJumped) OnJumped();

        if (scene && scene->GetPhysicsWorld() && scene->GetPhysicsWorld()->Is3DEnabled()) {
            scene->GetPhysicsWorld()->SetCharacterLinearVelocity((uint32_t)entity.GetHandle(), Velocity);
        }
    }

    void CharacterMovementComponent::StopJumping() {
        if (Mode == MovementMode::Falling && Velocity.y > 0.0f) {
            Velocity.y *= JumpCutOffMultiplier;
        }
    }

    void CharacterMovementComponent::StartSlide() {
        if (IsSliding) return;

        IsSliding = true;
        IsCrouching = true;
        MovementMode oldMode = Mode;
        Mode = MovementMode::Sliding;

        glm::vec2 horiz(Velocity.x, Velocity.z);
        float currentSpeed = glm::length(horiz);
        if (currentSpeed > 0.001f) {
            SlideDirection = glm::vec3(horiz.x / currentSpeed, 0.0f, horiz.y / currentSpeed);
        } else {
            SlideDirection = glm::vec3(0.0f, 0.0f, 1.0f);
        }

        SlideCurrentSpeed = std::clamp(currentSpeed + SlideImpulseBoost, MinSlideSpeed, MaxSlideSpeed);
        SlideTimer = SlideDuration;

        if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
        if (OnSlideStarted) OnSlideStarted();
    }

    void CharacterMovementComponent::StopSlide() {
        if (!IsSliding) return;

        IsSliding = false;
        MovementMode oldMode = Mode;
        Mode = IsCrouching ? MovementMode::Crouching : MovementMode::Walking;

        if (OnMovementModeChanged) OnMovementModeChanged(oldMode, Mode);
        if (OnSlideEnded) OnSlideEnded();
    }

}
