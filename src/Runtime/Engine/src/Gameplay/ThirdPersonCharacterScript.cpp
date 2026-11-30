#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/UI/UIEngine.h"
#include "EngivixUI/Runtime/Animation/AnimGraph.h"
#include "Engivix/Core/GraphSerialization.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

namespace Engivix {

    REGISTER_SCRIPT(ThirdPersonCharacterScript);
    static ScriptRegistrar<ThirdPersonCharacterScript> s_PlayerMovementScript_Registrar("PlayerMovementScript");

    void ThirdPersonCharacterScript::OnCreate() {
        // Reflect parameters to Details Panel
        ReflectFloat("WalkSpeed", &WalkSpeed, { Attribute::Range(1.0f, 25.0f), Attribute::Tooltip("Walking speed in m/s") });
        ReflectFloat("SprintSpeed", &SprintSpeed, { Attribute::Range(2.0f, 40.0f), Attribute::Tooltip("Sprinting speed in m/s") });
        ReflectFloat("JumpForce", &JumpForce, { Attribute::Range(1.0f, 20.0f), Attribute::Tooltip("Vertical jump impulse") });
        ReflectFloat("MouseSensitivity", &MouseSensitivity, { Attribute::Range(0.01f, 1.0f) });
        ReflectFloat("TurnSmoothing", &TurnSmoothing, { Attribute::Range(1.0f, 30.0f) });
        ReflectBool("IsSprinting", &m_IsSprinting);
        ReflectString("IdleAnimPath", &IdleAnimPath);
        ReflectString("WalkAnimPath", &WalkAnimPath);
        ReflectString("RunAnimPath", &RunAnimPath);
        ReflectString("JumpAnimPath", &JumpAnimPath);
        ReflectString("JumpStartAnimPath", &JumpStartAnimPath);
        ReflectString("InAirAnimPath", &InAirAnimPath);
        ReflectString("LandAnimPath", &LandAnimPath);
        ReflectFloat("JumpStartDuration", &JumpStartDuration, { Attribute::Range(0.05f, 1.0f) });
        ReflectFloat("LandRecoveryDuration", &LandRecoveryDuration, { Attribute::Range(0.05f, 1.0f) });
        ReflectFloat("LandCancelSpeed", &LandCancelSpeed, { Attribute::Range(0.1f, 10.0f) });
        ReflectBool("EnableSurfaceFootsteps", &EnableSurfaceFootsteps);
        ReflectFloat("FootstepVolumeWalk", &FootstepVolumeWalk);
        ReflectFloat("FootstepVolumeSprint", &FootstepVolumeSprint);
        ReflectFloat("FootstepPitchVariation", &FootstepPitchVariation);
        ReflectFloat("LockOnMaxDistance", &LockOnMaxDistance, { Attribute::Range(5.0f, 60.0f) });
        ReflectFloat("LockOnBreakDistance", &LockOnBreakDistance, { Attribute::Range(5.0f, 80.0f) });
        ReflectFloat("LockOnFOV", &LockOnFOV, { Attribute::Range(30.0f, 180.0f) });
        ReflectBool("StrafeWhenAiming", &StrafeWhenAiming);

        PhysicalImpactMatrix::EnsureDefaultAudioFilesExist();

        // Sync initial values from AttributeSet if present
        if (HasComponent<AttributeSetComponent>()) {
            auto& attrs = GetComponent<AttributeSetComponent>();
            float ws = attrs.GetBaseValue("WalkSpeed");
            if (ws > 0.0f) WalkSpeed = ws;
            float ss = attrs.GetBaseValue("SprintSpeed");
            if (ss > 0.0f) SprintSpeed = ss;
            float jf = attrs.GetBaseValue("JumpForce");
            if (jf > 0.0f) JumpForce = jf;
        }

        // Register entity-scoped HUD Data Bindings for UI Engine
        Entity self = GetEntity();
        uint32_t entId = static_cast<uint32_t>(self.GetHandle());
        UIEngine::RegisterEntityFloatBinding(entId, "Player.HealthRatio", [self]() mutable -> float {
            if (self.IsValid() && self.HasComponent<AttributeSetComponent>()) {
                auto& attrs = self.GetComponent<AttributeSetComponent>();
                float maxH = attrs.GetCurrentValue("MaxHealth");
                if (maxH <= 0.0f) maxH = 100.0f;
                float curH = attrs.GetCurrentValue("Health");
                return glm::clamp(curH / maxH, 0.0f, 1.0f);
            }
            return 1.0f;
        });

        UIEngine::RegisterEntityFloatBinding(entId, "Player.StaminaRatio", [self]() mutable -> float {
            if (self.IsValid() && self.HasComponent<AttributeSetComponent>()) {
                auto& attrs = self.GetComponent<AttributeSetComponent>();
                float maxS = attrs.GetCurrentValue("MaxStamina");
                if (maxS <= 0.0f) maxS = 100.0f;
                float curS = attrs.GetCurrentValue("Stamina");
                return glm::clamp(curS / maxS, 0.0f, 1.0f);
            }
            return 1.0f;
        });

        UIEngine::RegisterStringBinding("Player.HealthText", [self]() mutable -> std::string {
            if (self.IsValid() && self.HasComponent<AttributeSetComponent>()) {
                auto& attrs = self.GetComponent<AttributeSetComponent>();
                int curH = (int)attrs.GetCurrentValue("Health");
                int maxH = (int)attrs.GetBaseValue("MaxHealth");
                if (maxH <= 0) maxH = 100;
                return std::to_string(curH) + " / " + std::to_string(maxH);
            }
            return "100 / 100";
        });

        UIEngine::RegisterStringBinding("Player.StaminaText", [self]() mutable -> std::string {
            if (self.IsValid() && self.HasComponent<AttributeSetComponent>()) {
                auto& attrs = self.GetComponent<AttributeSetComponent>();
                int curS = (int)attrs.GetCurrentValue("Stamina");
                int maxS = (int)attrs.GetBaseValue("MaxStamina");
                if (maxS <= 0) maxS = 100;
                return std::to_string(curS) + " / " + std::to_string(maxS);
            }
            return "100 / 100";
        });

        UIEngine::RegisterEntityFloatBinding(entId, "Player.LockOnActive", [this]() -> float {
            return m_IsLockedOn ? 1.0f : 0.0f;
        });

        UIEngine::RegisterEntityFloatBinding(entId, "Player.LockOnTargetHealthRatio", [this]() -> float {
            if (m_IsLockedOn && m_LockOnTarget && m_LockOnTarget.IsValid() && m_LockOnTarget.HasComponent<CombatComponent>()) {
                const auto& tc = m_LockOnTarget.GetComponent<CombatComponent>();
                if (tc.MaxHealth > 0.0f) {
                    return glm::clamp(tc.Health / tc.MaxHealth, 0.0f, 1.0f);
                }
            }
            return 0.0f;
        });

        UIEngine::RegisterStringBinding("Player.LockOnTargetName", [this]() -> std::string {
            if (m_IsLockedOn && m_LockOnTarget && m_LockOnTarget.IsValid() && m_LockOnTarget.HasComponent<TagComponent>()) {
                return m_LockOnTarget.GetComponent<TagComponent>().Tag;
            }
            return "";
        });

        if (std::abs(CameraYaw) < 0.001f && HasComponent<TransformComponent>()) {
            glm::vec3 fwd = GetComponent<TransformComponent>().GetOrientation() * glm::vec3(0.0f, 0.0f, -1.0f);
            CameraYaw = glm::degrees(std::atan2(-fwd.x, -fwd.z));
        }
        if (HasComponent<CameraSpringArmComponent>()) {
            auto& arm = GetComponent<CameraSpringArmComponent>();
            if (std::abs(arm.TargetOffset.x - 0.35f) < 0.01f) {
                arm.TargetOffset = { 0.0f, 0.0f, 0.0f };
            }
        }
        m_ArmInitialized = false;
        m_CursorLocked = true;
        Input::SetCursorMode(CursorMode::Locked);

        FindOrCacheCamera();

        // Initialize CharacterMovementComponent & callbacks (preserve serialized/Inspector values if component already existed)
        bool hadPreExistingCMC = HasComponent<CharacterMovementComponent>();
        auto& movement = GetMovement();
        if (hadPreExistingCMC) {
            WalkSpeed = movement.WalkSpeed;
            SprintSpeed = movement.SprintSpeed;
            JumpForce = movement.JumpZVelocity;
            TurnSmoothing = movement.TurnSmoothing;
        } else {
            movement.WalkSpeed = WalkSpeed;
            movement.SprintSpeed = SprintSpeed;
            movement.JumpZVelocity = JumpForce;
            movement.TurnSmoothing = TurnSmoothing;
        }
        if (HasComponent<CapsuleColliderComponent>()) {
            const auto& cc = GetComponent<CapsuleColliderComponent>();
            if (cc.Height > 0.1f) {
                movement.StandingHeight = cc.Height;
                movement.CurrentCapsuleHeight = cc.Height;
            }
            if (cc.Radius > 0.05f) {
                movement.CapsuleRadius = cc.Radius;
            }
        }

        // Initialize Combat & Hitbox/Hurtbox Systems
        auto& combat = GetCombat();
        GetHurtboxes();
        GetWeaponTracer();

        combat.OnDamageReceived = [this](const DamageEvent& e) {
            OnDamaged(e);
        };
        combat.OnSuccessfulParry = [this](Entity attacker) {
            OnParrySuccess(attacker);
        };
        combat.OnAttackParried = [this](Entity defender) {
            OnParriedBy(defender);
        };
        combat.OnPoiseBreak = [this]() {
            OnPoiseBroken();
        };

        movement.OnJumped = [this]() {
            if (HasComponent<GameplayTagComponent>()) {
                GetComponent<GameplayTagComponent>().AddTag("State.Jumping");
            }
            m_LocomotionState = CharacterLocomotionState::JumpStart;
            m_JumpStateTimer = JumpStartDuration;
            OnJump();
            OnJumpStart();
            if (HasComponent<AudioSourceComponent>()) {
                auto& asc = GetComponent<AudioSourceComponent>();
                asc.SoundPath = "EngineContent/Sounds/Jump.wav";
                asc.Volume = 0.8f;
                asc.IsPlaying = true;
            }
        };

        movement.OnLanded = [this](float impactSpeed) {
            m_ImpactSpeedOnLanding = impactSpeed;
            m_LocomotionState = CharacterLocomotionState::LandRecovery;
            m_LandStateTimer = LandRecoveryDuration;
            OnLanded();
            OnLandRecovery(impactSpeed);
            PlayLandingAudio(impactSpeed);
        };
    }

    void ThirdPersonCharacterScript::OnDestroy() {
        m_CursorLocked = false;
        Input::SetCursorMode(CursorMode::Normal);
        m_ArmInitialized = false;
        m_CameraEntity = Entity();
    }

    void ThirdPersonCharacterScript::OnAnimNotify(const AnimNotifyEvent& notify) {
        LastAnimNotify = notify.Name;

        if (notify.Name == "Footstep_Left" || notify.Name == "Footstep_L") {
            PlayFootstepAudio(false);
        } else if (notify.Name == "Footstep_Right" || notify.Name == "Footstep_R") {
            PlayFootstepAudio(true);
        } else if (notify.Name == "Footstep") {
            m_NextFootIsRight = !m_NextFootIsRight;
            PlayFootstepAudio(m_NextFootIsRight);
        } else if (notify.Name == "Attack_Swing_Start" || notify.Name == "Hitbox_Start") {
            float dur = 0.40f;
            if (!notify.Payload.empty()) {
                try { dur = std::max(0.05f, std::stof(notify.Payload)); } catch (...) {}
            }
            GetWeaponTracer().StartAttack(dur);
        } else if (notify.Name == "Attack_Swing_End" || notify.Name == "Hitbox_End") {
            GetWeaponTracer().StopAttack();
        }
    }

    CharacterMovementComponent& ThirdPersonCharacterScript::GetMovement() {
        if (!HasComponent<CharacterMovementComponent>()) {
            return GetEntity().AddComponent<CharacterMovementComponent>();
        }
        return GetComponent<CharacterMovementComponent>();
    }

    CombatComponent& ThirdPersonCharacterScript::GetCombat() {
        if (!HasComponent<CombatComponent>()) {
            return GetEntity().AddComponent<CombatComponent>();
        }
        return GetComponent<CombatComponent>();
    }

    MeleeWeaponTracerComponent& ThirdPersonCharacterScript::GetWeaponTracer() {
        if (!HasComponent<MeleeWeaponTracerComponent>()) {
            return GetEntity().AddComponent<MeleeWeaponTracerComponent>();
        }
        return GetComponent<MeleeWeaponTracerComponent>();
    }

    HurtboxComponent& ThirdPersonCharacterScript::GetHurtboxes() {
        if (!HasComponent<HurtboxComponent>()) {
            return GetEntity().AddComponent<HurtboxComponent>();
        }
        return GetComponent<HurtboxComponent>();
    }

    Entity ThirdPersonCharacterScript::FindOrCacheCamera() {
        if (m_CameraEntity && m_CameraEntity.GetScene() == GetScene() && m_CameraEntity.IsValid()) {
            return m_CameraEntity;
        }

        // 1. Check children for camera component
        Entity self = GetEntity();
        if (self.HasComponent<RelationshipComponent>()) {
            auto& rel = self.GetComponent<RelationshipComponent>();
            entt::entity cur = rel.FirstChild;
            while (cur != entt::null && GetScene()->GetRegistry().valid(cur)) {
                Entity child(cur, GetScene());
                if (child.HasComponent<CameraComponent>()) {
                    m_CameraEntity = child;
                    return m_CameraEntity;
                }
                if (child.HasComponent<RelationshipComponent>()) {
                    cur = child.GetComponent<RelationshipComponent>().NextSibling;
                } else {
                    break;
                }
            }
        }

        // 2. Search scene for camera containing CharacterName + "_Camera"
        m_CameraEntity = GetScene()->FindEntityByTag("ThirdPerson_Camera");
        if (!m_CameraEntity) {
            m_CameraEntity = GetScene()->FindEntityByTag("ThirdPersonCharacter_Camera");
        }
        return m_CameraEntity;
    }

    void ThirdPersonCharacterScript::OnUpdate(float deltaTime) {
        if (deltaTime <= 0.0f) return;

        PhysicsWorld* pw = GetScene()->GetRegistry().ctx().find<PhysicsWorld>();

        // 0. Lock-On Target Toggle (Tab or Middle Mouse Button)
        if (m_TargetSwitchCooldown > 0.0f) {
            m_TargetSwitchCooldown = std::max(0.0f, m_TargetSwitchCooldown - deltaTime);
        }
        if (Input::IsKeyJustPressed(KeyCode::Tab) || Input::IsMouseButtonJustPressed(KeyCode::MiddleMouseButton)) {
            ToggleLockOn();
        }

        // 1. Mouse Capture & Look (Orbit around character or Switch Lock-On target)
        if (Input::IsKeyPressed(KeyCode::LeftShift) && Input::IsKeyJustPressed(KeyCode::F1)) {
            m_CursorLocked = !m_CursorLocked;
            Input::SetCursorMode(m_CursorLocked ? CursorMode::Locked : CursorMode::Normal);
        }
        if (!m_CursorLocked && (Input::IsMouseButtonJustPressed(KeyCode::LeftMouseButton) || Input::IsMouseButtonJustPressed(KeyCode::RightMouseButton))) {
            m_CursorLocked = true;
            Input::SetCursorMode(CursorMode::Locked);
        }

        if (m_CursorLocked || Input::IsCursorLocked()) {
            glm::vec2 mouseDelta = Input::GetMouseDelta();
            if (m_IsLockedOn) {
                if (m_TargetSwitchCooldown <= 0.0f && std::abs(mouseDelta.x) >= LockOnSwitchMouseThreshold) {
                    if (SwitchLockOnTarget(mouseDelta.x > 0.0f ? 1.0f : -1.0f)) {
                        m_TargetSwitchCooldown = 0.35f;
                    }
                }
            } else if (glm::length(mouseDelta) > 0.0001f) {
                CameraYaw -= mouseDelta.x * MouseSensitivity;
                CameraPitch = glm::clamp(CameraPitch - mouseDelta.y * MouseSensitivity, MinPitch, MaxPitch);
            }
        }

        // 2. Movement Inputs (WASD)
        float forwardInput = 0.0f;
        float rightInput = 0.0f;
        if (Input::IsKeyPressed(KeyCode::W)) forwardInput += 1.0f;
        if (Input::IsKeyPressed(KeyCode::S)) forwardInput -= 1.0f;
        if (Input::IsKeyPressed(KeyCode::D)) rightInput += 1.0f;
        if (Input::IsKeyPressed(KeyCode::A)) rightInput -= 1.0f;

        // 3. Sprint & Crouch logic
        bool wantsSprint = Input::IsKeyPressed(KeyCode::LeftShift) || Input::IsKeyPressed(KeyCode::RightShift);
        bool wantsCrouch = Input::IsKeyPressed(KeyCode::C) || Input::IsKeyPressed(KeyCode::LeftControl) || Input::IsKeyPressed(KeyCode::RightControl);
        bool hasMoveInput = (forwardInput != 0.0f || rightInput != 0.0f);

        // 4. Combat State, Stagger, and Combat Inputs
        auto& combat = GetCombat();
        auto& tracer = GetWeaponTracer();

        if (combat.IsStaggered || combat.IsDead) {
            forwardInput = 0.0f;
            rightInput = 0.0f;
            wantsSprint = false;
            wantsCrouch = false;
            hasMoveInput = false;
        } else {
            // Attack (Left Click)
            if (Input::IsMouseButtonPressed(KeyCode::LeftMouseButton) && !tracer.IsActive) {
                tracer.StartAttack(0.40f);
                OnAttack();
            }

            // Guard / Block (Hold Right Click)
            if (Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) {
                combat.StartBlock();
            } else {
                combat.StopBlock();
            }

            // Frame-Accurate Parry Window (Press Q or F)
            if (Input::IsKeyJustPressed(KeyCode::Q) || Input::IsKeyJustPressed(KeyCode::F)) {
                combat.TriggerParry();
            }
        }

        // 4.5. Update Lock-On Combat Targeting & Strafe Facing Mode
        auto& movement = GetMovement();
        UpdateLockOn(deltaTime, pw);

        if (!m_IsLockedOn) {
            if (StrafeWhenAiming && combat.IsBlocking && !combat.IsDead) {
                movement.OrientRotationToMovement = false;
                movement.UseControllerDesiredRotation = true;
                movement.DesiredFacingYaw = glm::radians(CameraYaw);
                m_IsStrafing = true;
            } else {
                movement.OrientRotationToMovement = true;
                movement.UseControllerDesiredRotation = false;
                m_IsStrafing = false;
            }
        }

        // 5. Direction relative to Camera Yaw
        glm::quat yawQuat = glm::angleAxis(glm::radians(CameraYaw), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::vec3 camForward = yawQuat * glm::vec3(0.0f, 0.0f, -1.0f);
        glm::vec3 camRight = yawQuat * glm::vec3(1.0f, 0.0f, 0.0f);

        glm::vec3 moveDir = camForward * forwardInput + camRight * rightInput;
        if (glm::dot(moveDir, moveDir) > 0.001f) {
            moveDir = glm::normalize(moveDir);
        }

        // 5. Advanced KCC Movement (Capsule Sweep & Slide, Stairs, Slopes, Coyote Time, Jump Buffering)
        movement.WalkSpeed = WalkSpeed;
        movement.SprintSpeed = SprintSpeed;
        movement.JumpZVelocity = JumpForce;
        movement.TurnSmoothing = TurnSmoothing;

        // Check Stamina gate for sprinting
        bool canSprint = wantsSprint;
        if (HasComponent<AttributeSetComponent>()) {
            float curStam = GetComponent<AttributeSetComponent>().GetCurrentValue("Stamina");
            if (curStam <= 0.0f || (m_IsSprinting ? curStam <= 0.0f : curStam < 2.0f)) {
                canSprint = false;
            }
        }

        MovementInput moveInput;
        moveInput.MoveDirection = moveDir;
        moveInput.WantsSprint = canSprint;
        moveInput.WantsCrouch = wantsCrouch;
        bool canJump = !combat.IsStaggered && !combat.IsDead;
        moveInput.WantsJump = canJump && Input::IsKeyPressed(KeyCode::Space);
        moveInput.JumpJustPressed = canJump && Input::IsKeyJustPressed(KeyCode::Space);
        moveInput.JumpJustReleased = canJump && Input::IsKeyReleased(KeyCode::Space);

        movement.UpdateMovement(deltaTime, moveInput, GetScene(), GetEntity());

        m_IsSprinting = movement.IsSprinting;
        m_WasGrounded = movement.IsGrounded;

        // GAS update (Stamina & Tags)
        UpdateGAS(deltaTime, hasMoveInput, canSprint, movement.IsGrounded);

        // 6. Footstep Audio Rhythm (Timer fallback when active animation clip doesn't specify timeline Footstep AnimNotifies)
        bool hasTimelineFootstepNotifies = false;
        if (HasComponent<AnimatorComponent>()) {
            const auto& anim = GetComponent<AnimatorComponent>();
            if (anim.RuntimeAnimator && anim.RuntimeAnimator->ActiveClipHasNotifyPrefix("Footstep")) {
                hasTimelineFootstepNotifies = true;
            }
        }
        if (!hasTimelineFootstepNotifies && movement.IsGrounded && hasMoveInput && movement.GetCurrentHorizontalSpeed() > 0.2f) {
            m_StepTimer -= deltaTime;
            if (m_StepTimer <= 0.0f) {
                m_StepTimer = m_IsSprinting ? StepIntervalSprint : StepIntervalWalk;
                m_NextFootIsRight = !m_NextFootIsRight;
                PlayFootstepAudio(m_NextFootIsRight);
            }
        } else {
            m_StepTimer = 0.1f;
        }

        // 7. Update Camera Spring Arm & Framing
        UpdateCameraSpringArm(deltaTime, pw);

        // 8. Update Skeletal Animation (Locomotion & BlendSpace)
        UpdateAnimation(deltaTime);

        // 8.5. Draw Visual Target Lock-On Reticle
        RenderLockOnReticle();

        // 9. Virtual Callbacks for Blueprints & Extensions
        OnMovementUpdated(deltaTime, movement.Velocity);
        OnCustomPhysicsMode(deltaTime);
    }

    void ThirdPersonCharacterScript::UpdateGAS(float deltaTime, bool isMoving, bool wantsSprint, bool isGrounded) {
        // Attributes: Stamina drain / recovery
        if (HasComponent<AttributeSetComponent>()) {
            auto& attrs = GetComponent<AttributeSetComponent>();
            float stamina = attrs.GetCurrentValue("Stamina");
            float maxStamina = attrs.GetBaseValue("MaxStamina");
            if (maxStamina <= 0.0f) maxStamina = 100.0f;

            if (wantsSprint && isMoving && stamina > 2.0f) {
                if (!m_IsSprinting) {
                    m_IsSprinting = true;
                    OnSprintStateChanged(true);
                }
                stamina = std::max(0.0f, stamina - 20.0f * deltaTime);
                attrs.SetBaseValue("Stamina", stamina);
            } else {
                if (m_IsSprinting) {
                    m_IsSprinting = false;
                    OnSprintStateChanged(false);
                }
                stamina = std::min(maxStamina, stamina + 25.0f * deltaTime);
                attrs.SetBaseValue("Stamina", stamina);
            }

            // Sync controller speed
            if (HasComponent<PlayerControllerComponent>()) {
                GetComponent<PlayerControllerComponent>().MoveSpeed = m_IsSprinting ? SprintSpeed : WalkSpeed;
                GetComponent<PlayerControllerComponent>().IsSprinting = m_IsSprinting;
            }
        } else {
            m_IsSprinting = wantsSprint && isMoving;
        }

        // Gameplay Tags: State tracking
        if (HasComponent<GameplayTagComponent>()) {
            auto& tags = GetComponent<GameplayTagComponent>();
            if (isGrounded) {
                tags.AddTag("State.Grounded");
                tags.RemoveTag("State.InAir");
                tags.RemoveTag("State.Jumping");
            } else {
                tags.RemoveTag("State.Grounded");
                tags.AddTag("State.InAir");
            }

            if (isMoving) tags.AddTag("State.Moving");
            else tags.RemoveTag("State.Moving");

            if (m_IsSprinting) tags.AddTag("State.Sprinting");
            else tags.RemoveTag("State.Sprinting");

            if (m_IsLockedOn) tags.AddTag("State.LockedOn");
            else tags.RemoveTag("State.LockedOn");

            if (m_IsStrafing) tags.AddTag("State.Strafing");
            else tags.RemoveTag("State.Strafing");

            if (HasComponent<CharacterMovementComponent>()) {
                const auto& cmc = GetComponent<CharacterMovementComponent>();
                if (cmc.IsCrouching) tags.AddTag("State.Crouching");
                else tags.RemoveTag("State.Crouching");
                if (cmc.IsSliding) tags.AddTag("State.Sliding");
                else tags.RemoveTag("State.Sliding");
            }
        }
    }

    void ThirdPersonCharacterScript::UpdateCameraSpringArm(float deltaTime, PhysicsWorld* pw) {
        if (!HasComponent<CameraSpringArmComponent>()) return;
        auto& arm = GetComponent<CameraSpringArmComponent>();
        arm.Yaw = CameraYaw;
        arm.Pitch = CameraPitch;
        arm.MinPitch = MinPitch;
        arm.MaxPitch = MaxPitch;
        arm.MouseSensitivity = MouseSensitivity;

        Entity camEnt = FindOrCacheCamera();
        if (!camEnt || !camEnt.HasComponent<TransformComponent>()) return;

        glm::vec3 charPos = glm::vec3(GetEntity().GetWorldTransform()[3]);
        glm::vec3 socketOrigin = charPos + arm.SocketOffset;

        // Camera Lag on Socket Origin (character position smoothing, like Unreal Engine USpringArmComponent)
        if (arm.EnableCameraLag) {
            if (!m_ArmInitialized) {
                m_CurrentArmPos = socketOrigin;
                m_ArmInitialized = true;
            }
            float lagSpeed = std::max(1.0f, arm.CameraLagSpeed);
            float lagFactor = 1.0f - exp(-lagSpeed * deltaTime);
            m_CurrentArmPos = glm::mix(m_CurrentArmPos, socketOrigin, glm::clamp(lagFactor, 0.0f, 1.0f));
        } else {
            m_CurrentArmPos = socketOrigin;
        }

        glm::quat yawQuat = glm::angleAxis(glm::radians(CameraYaw), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::quat pitchQuat = glm::angleAxis(glm::radians(CameraPitch), glm::vec3(1.0f, 0.0f, 0.0f));
        glm::quat armRot = yawQuat * pitchQuat;

        glm::vec3 armDir = armRot * glm::vec3(0.0f, 0.0f, 1.0f);
        float targetDistance = arm.TargetArmLength;

        // Collision Probe (Sphere/Raycast check to avoid wall penetration)
        if (arm.DoCollisionTest && pw) {
            HitResult hit = pw->Raycast(m_CurrentArmPos, armDir, arm.TargetArmLength);
            bool isSelfOrChild = false;
            if (hit.Hit) {
                uint32_t hitID = hit.EntityID;
                if (hitID == (uint32_t)GetEntity().GetHandle()) {
                    isSelfOrChild = true;
                } else if (GetEntity().HasComponent<RelationshipComponent>()) {
                    entt::entity cur = GetEntity().GetComponent<RelationshipComponent>().FirstChild;
                    while (cur != entt::null && GetScene()->GetRegistry().valid(cur)) {
                        if (hitID == (uint32_t)cur) {
                            isSelfOrChild = true;
                            break;
                        }
                        if (GetScene()->GetRegistry().all_of<RelationshipComponent>(cur))
                            cur = GetScene()->GetRegistry().get<RelationshipComponent>(cur).NextSibling;
                        else
                            break;
                    }
                }
            }
            if (hit.Hit && !isSelfOrChild) {
                targetDistance = glm::clamp(hit.Distance - arm.ProbeSize, 0.4f, arm.TargetArmLength);
            }
        }

        glm::vec3 camPos = m_CurrentArmPos + armDir * targetDistance + armRot * arm.TargetOffset;

        camEnt.SetWorldTransform(camPos, armRot);
    }

    bool ThirdPersonCharacterScript::LoadAnimGraph(const std::string& animGraphPath) {
        if (animGraphPath.empty() || !std::filesystem::exists(animGraphPath)) {
            return false;
        }

        try {
            std::ifstream file(animGraphPath);
            if (!file.is_open()) return false;

            nlohmann::json j;
            file >> j;

            auto graph = CreateRef<UI::Graph>();
            auto nodeFactory = [](const std::string& type) -> Ref<UI::GraphNode> {
                if (type == "Anim3DStateNode") return CreateRef<UI::Anim3DStateNode>("", "");
                if (type == "Anim3DBlendSpaceNode") return CreateRef<UI::Anim3DBlendSpaceNode>("", "");
                if (type == "Anim3DBlendSpace2DNode") return CreateRef<UI::Anim3DBlendSpace2DNode>("", "");
                if (type == "Anim3DJumpStateMachineNode") return CreateRef<UI::Anim3DJumpStateMachineNode>("", "");
                if (type == "Anim3DAimOffsetNode") return CreateRef<UI::Anim3DAimOffsetNode>("", "");
                if (type == "Anim3DOutputPoseNode") return CreateRef<UI::Anim3DOutputPoseNode>("", "");
                if (type == "AnimStateNode") return CreateRef<UI::AnimStateNode>("", "");
                return nullptr;
            };
            GraphSerialization::DeserializeGraph(j, graph.get(), nodeFactory);

            UI::Anim3DStateMachine sm;
            sm.LoadFromGraph(graph);

            if (auto jsm = sm.GetPrimaryJumpStateMachine()) {
                if (JumpStartAnimPath.empty() && !jsm->jumpStartClipPath.empty()) JumpStartAnimPath = jsm->jumpStartClipPath;
                if (InAirAnimPath.empty() && !jsm->inAirClipPath.empty()) InAirAnimPath = jsm->inAirClipPath;
                if (LandAnimPath.empty() && !jsm->landRecoveryClipPath.empty()) LandAnimPath = jsm->landRecoveryClipPath;
                JumpStartDuration = jsm->jumpStartDuration;
                LandRecoveryDuration = jsm->landRecoveryDuration;
                LandCancelSpeed = jsm->landCancelSpeedThreshold;
                JumpStartBlendTime = jsm->jumpStartBlendTime;
                InAirBlendTime = jsm->inAirBlendTime;
                LandRecoveryBlendTime = jsm->landRecoveryBlendTime;
                LocomotionBlendTime = jsm->locomotionBlendTime;
            }

            for (const auto& [name, stateNode] : sm.GetStates()) {
                if (!stateNode) continue;
                if (name == "Idle" && IdleAnimPath.empty()) IdleAnimPath = stateNode->animationClipPath;
                else if (name == "Walk" && WalkAnimPath.empty()) WalkAnimPath = stateNode->animationClipPath;
                else if (name == "Run" && RunAnimPath.empty()) RunAnimPath = stateNode->animationClipPath;
            }

            for (const auto& [name, bsNode] : sm.GetBlendSpaces()) {
                if (!bsNode) continue;
                if (WalkAnimPath.empty() && !bsNode->clipAPath.empty()) WalkAnimPath = bsNode->clipAPath;
                if (RunAnimPath.empty() && !bsNode->clipBPath.empty()) RunAnimPath = bsNode->clipBPath;
            }

            m_LoadedAnimGraphPath = animGraphPath;
            return true;
        } catch (...) {
            return false;
        }
    }

    void ThirdPersonCharacterScript::UpdateAnimation(float deltaTime) {
        if (!HasComponent<AnimatorComponent>()) return;

        auto& anim = GetComponent<AnimatorComponent>();
        if (!anim.AnimGraphPath.empty() && anim.AnimGraphPath != m_LoadedAnimGraphPath) {
            LoadAnimGraph(anim.AnimGraphPath);
        }
        auto& movement = GetMovement();
        float speed = movement.GetCurrentHorizontalSpeed();
        bool isGrounded = movement.IsGrounded;

        // 1. Evaluate Jump / Fall / Land State Machine Transitions
        CharacterLocomotionState targetState = m_LocomotionState;

        if (m_LocomotionState == CharacterLocomotionState::JumpStart) {
            m_JumpStateTimer -= deltaTime;
            if (!isGrounded) {
                // Liftoff anticipation complete or apex reached (downward vertical velocity) -> transition to InAir
                if (m_JumpStateTimer <= 0.0f || movement.Velocity.y <= 0.0f) {
                    targetState = CharacterLocomotionState::InAir;
                    OnAirborne();
                }
            } else {
                targetState = CharacterLocomotionState::LandRecovery;
                m_LandStateTimer = LandRecoveryDuration;
                OnLandRecovery(0.0f);
            }
        }
        else if (m_LocomotionState == CharacterLocomotionState::InAir) {
            if (isGrounded) {
                // Touchdown! Enter Landing Recovery
                targetState = CharacterLocomotionState::LandRecovery;
                m_LandStateTimer = LandRecoveryDuration;
                OnLandRecovery(m_ImpactSpeedOnLanding);
            }
        }
        else if (m_LocomotionState == CharacterLocomotionState::LandRecovery) {
            m_LandStateTimer -= deltaTime;
            if (!isGrounded) {
                targetState = CharacterLocomotionState::InAir;
                OnAirborne();
            } else if (m_LandStateTimer <= (LandRecoveryDuration - 0.05f) && (speed >= LandCancelSpeed || m_LandStateTimer <= 0.0f)) {
                // Recovery complete, or player is actively moving/sprinting -> blend back to locomotion
                if (speed < 0.15f) targetState = CharacterLocomotionState::Idle;
                else if (speed <= WalkSpeed) targetState = CharacterLocomotionState::Walk;
                else targetState = CharacterLocomotionState::Run;
            }
        }
        else {
            // Grounded locomotion states: Idle, Walk, Run
            if (!isGrounded) {
                // If upward velocity > 0.5f, player initiated jump -> JumpStart
                // If velocity <= 0.5f, player walked off an edge/cliff into air -> InAir directly!
                if (movement.Velocity.y > 0.5f) {
                    targetState = CharacterLocomotionState::JumpStart;
                    m_JumpStateTimer = JumpStartDuration;
                    OnJumpStart();
                } else {
                    targetState = CharacterLocomotionState::InAir;
                    OnAirborne();
                }
            } else {
                if (speed < 0.15f) targetState = CharacterLocomotionState::Idle;
                else if (speed <= (WalkSpeed + 0.5f)) targetState = CharacterLocomotionState::Walk;
                else targetState = CharacterLocomotionState::Run;
            }
        }

        // Compute 1D BlendSpace factor (0.0 = Walk, 1.0 = Run)
        float blendFactor = 0.0f;
        if (speed >= 0.15f && SprintSpeed > WalkSpeed) {
            blendFactor = glm::clamp((speed - WalkSpeed) / (SprintSpeed - WalkSpeed), 0.0f, 1.0f);
        }
        anim.SetBlendWeight(blendFactor);

        // Directional Angle [-180, 180] for 2D Strafing Locomotion (Aiming / Lock-on / Free strafe)
        float directionAngle = 0.0f;
        if (speed >= 0.15f && HasComponent<TransformComponent>()) {
            const auto& tc = GetComponent<TransformComponent>();
            glm::vec3 localVel = glm::inverse(tc.GetOrientation()) * movement.Velocity;
            float forwardComp = -localVel.z;
            float rightComp = localVel.x;
            directionAngle = glm::degrees(std::atan2(rightComp, forwardComp));
        }
        m_CurrentDirectionAngle = directionAngle;
        anim.BlendSpaceDirection = directionAngle;
        anim.BlendSpaceSpeed = speed;

        // Feed into 2D BlendSpace if active
        if (anim.RuntimeBlendSpace2D || (anim.RuntimeAnimator && anim.RuntimeAnimator->IsBlendSpace2DActive())) {
            anim.SetBlendSpace2DPosition(directionAngle, speed);
        }

        // State Change Execution & Clip CrossFade
        if (targetState != m_LocomotionState || m_CurrentAnimState != LocomotionStateToString(targetState)) {
            CharacterLocomotionState oldState = m_LocomotionState;
            m_LocomotionState = targetState;
            std::string oldStateStr = m_CurrentAnimState;
            std::string newStateStr = LocomotionStateToString(targetState);
            m_CurrentAnimState = newStateStr;
            anim.CurrentAnimState = newStateStr;

            OnLocomotionStateChanged(oldState, targetState);
            OnAnimationStateChanged(oldStateStr, newStateStr);

            Ref<Skeleton> skeleton = nullptr;
            if (HasComponent<SkeletalMeshComponent>()) {
                auto& smc = GetComponent<SkeletalMeshComponent>();
                if (smc.MeshCached && smc.MeshCached->GetSkeleton()) {
                    skeleton = smc.MeshCached->GetSkeleton();
                }
            }

            switch (targetState) {
                case CharacterLocomotionState::JumpStart: {
                    std::string clip = !JumpStartAnimPath.empty() ? JumpStartAnimPath : JumpAnimPath;
                    if (!clip.empty()) {
                        anim.CrossFade(clip, skeleton, JumpStartBlendTime, false);
                    }
                    break;
                }
                case CharacterLocomotionState::InAir: {
                    std::string clip = !InAirAnimPath.empty() ? InAirAnimPath : JumpAnimPath;
                    if (!clip.empty()) {
                        anim.CrossFade(clip, skeleton, InAirBlendTime, true);
                    }
                    break;
                }
                case CharacterLocomotionState::LandRecovery: {
                    if (!LandAnimPath.empty()) {
                        anim.CrossFade(LandAnimPath, skeleton, LandRecoveryBlendTime, false);
                    }
                    break;
                }
                case CharacterLocomotionState::Idle: {
                    if (!IdleAnimPath.empty()) {
                        anim.CrossFade(IdleAnimPath, skeleton, LocomotionBlendTime, true);
                    }
                    break;
                }
                case CharacterLocomotionState::Walk: {
                    if (!WalkAnimPath.empty()) {
                        anim.CrossFade(WalkAnimPath, skeleton, LocomotionBlendTime, true);
                    }
                    break;
                }
                case CharacterLocomotionState::Run: {
                    if (!RunAnimPath.empty()) {
                        anim.CrossFade(RunAnimPath, skeleton, LocomotionBlendTime, true);
                    }
                    break;
                }
            }
        }
    }

    void ThirdPersonCharacterScript::PlayFootstepAudio(bool isRightFoot) {
        if (!EnableSurfaceFootsteps) return;

        Entity self = GetEntity();
        if (!self) return;

        glm::vec3 footPos = glm::vec3(0.0f);
        bool hasFootPos = false;

        // Try getting actual foot position from Animator bone sockets if available
        if (HasComponent<AnimatorComponent>()) {
            auto& animComp = GetComponent<AnimatorComponent>();
            if (animComp.RuntimeAnimator) {
                std::string boneName = isRightFoot ? "RightFoot" : "LeftFoot";
                if (HasComponent<FootIKComponent>()) {
                    auto& ik = GetComponent<FootIKComponent>();
                    boneName = isRightFoot ? ik.RightFootBone : ik.LeftFootBone;
                }
                glm::mat4 socketMat(1.0f);
                if (!boneName.empty() && animComp.RuntimeAnimator->GetSocketTransform(boneName, socketMat)) {
                    footPos = glm::vec3(self.GetWorldTransform() * socketMat[3]);
                    hasFootPos = true;
                }
            }
        }

        auto& tc = GetComponent<TransformComponent>();
        if (!hasFootPos) {
            glm::vec3 rightDir = tc.GetOrientation() * glm::vec3(1.0f, 0.0f, 0.0f);
            float sideOffset = isRightFoot ? 0.18f : -0.18f;
            footPos = tc.Translation + rightDir * sideOffset;
            if (HasComponent<CapsuleColliderComponent>()) {
                footPos.y -= GetComponent<CapsuleColliderComponent>().Height * 0.45f;
            }
        }

        uint32_t selfID = (uint32_t)self.GetHandle();
        Entity groundEnt;
        EPhysicalSurface surface = DetectSurfaceAtPosition(GetScene(), footPos, FootstepRayDistance, selfID, &groundEnt);
        CurrentGroundSurface = surface;

        float baseVol = m_IsSprinting ? FootstepVolumeSprint : FootstepVolumeWalk;
        PhysicalImpactResult res = PhysicalImpactMatrix::Get().EvaluateFootstep(surface, m_IsSprinting, baseVol / 0.60f);
        if (res.ShouldPlay && HasComponent<AudioSourceComponent>()) {
            auto& asc = GetComponent<AudioSourceComponent>();
            asc.SoundPath = res.SoundPath;
            asc.Volume = res.Volume;
            asc.Pitch = res.Pitch;
            asc.IsPlaying = true;
            LastFootstepSound = res.SoundPath;
        }

        OnFootstep(surface, isRightFoot, res.SoundPath);
    }

    void ThirdPersonCharacterScript::PlayLandingAudio(float impactSpeed) {
        Entity self = GetEntity();
        if (!self) return;

        auto& tc = GetComponent<TransformComponent>();
        uint32_t selfID = (uint32_t)self.GetHandle();
        Entity groundEnt;
        EPhysicalSurface surface = DetectSurfaceAtPosition(GetScene(), tc.Translation, FootstepRayDistance, selfID, &groundEnt);
        CurrentGroundSurface = surface;

        PhysicalImpactResult res = PhysicalImpactMatrix::Get().EvaluateLanding(surface, impactSpeed);
        if (res.ShouldPlay && HasComponent<AudioSourceComponent>()) {
            auto& asc = GetComponent<AudioSourceComponent>();
            asc.SoundPath = res.SoundPath;
            asc.Volume = res.Volume;
            asc.Pitch = res.Pitch;
            asc.IsPlaying = true;
            LastFootstepSound = res.SoundPath;
        }
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // Lock-On Combat Targeting, Camera Framing, Strafing & Visual Reticle
    // ─────────────────────────────────────────────────────────────────────────────

    bool ThirdPersonCharacterScript::IsValidLockOnCandidate(Entity candidate) const {
        Scene* scene = GetScene();
        Entity self = GetEntity();
        if (!scene || !self || !candidate || !candidate.IsValid()) return false;
        if (candidate.GetHandle() == self.GetHandle()) return false;
        if (!candidate.HasComponent<TransformComponent>()) return false;

        // Candidate must be a combat-capable entity (HurtboxComponent or CombatComponent)
        bool hasCombat = candidate.HasComponent<CombatComponent>();
        bool hasHurtbox = candidate.HasComponent<HurtboxComponent>();
        if (!hasCombat && !hasHurtbox) return false;

        if (hasCombat) {
            const auto& cc = candidate.GetComponent<CombatComponent>();
            if (cc.IsDead) return false;
        }
        if (hasHurtbox && !hasCombat) {
            if (!candidate.GetComponent<HurtboxComponent>().Enabled) return false;
        }

        return true;
    }

    bool ThirdPersonCharacterScript::ToggleLockOn() {
        if (m_IsLockedOn) {
            ClearLockOn();
            return false;
        }
        return AcquireLockOnTarget();
    }

    bool ThirdPersonCharacterScript::AcquireLockOnTarget() {
        Scene* scene = GetScene();
        Entity self = GetEntity();
        if (!scene || !self || !HasComponent<TransformComponent>()) return false;

        glm::vec3 playerPos = glm::vec3(self.GetWorldTransform()[3]);
        glm::quat camYawQuat = glm::angleAxis(glm::radians(CameraYaw), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::vec3 camForward = camYawQuat * glm::vec3(0.0f, 0.0f, -1.0f);
        float minCosAngle = std::cos(glm::radians(glm::clamp(LockOnFOV * 0.5f, 10.0f, 180.0f)));

        Entity bestTarget;
        float bestScore = 1e9f;

        auto& registry = scene->GetRegistry();
        auto view = registry.view<TransformComponent>();
        for (auto e : view) {
            Entity candidate(e, scene);
            if (!IsValidLockOnCandidate(candidate)) continue;

            glm::vec3 targetPos = glm::vec3(candidate.GetWorldTransform()[3]);
            glm::vec3 toTarget = targetPos - playerPos;
            float dist = glm::length(toTarget);
            if (dist > LockOnMaxDistance || dist < 0.01f) continue;

            glm::vec3 flatToTarget = glm::vec3(toTarget.x, 0.0f, toTarget.z);
            float flatLen = glm::length(flatToTarget);
            float alignment = 1.0f;
            if (flatLen > 0.01f) {
                alignment = glm::dot(glm::normalize(flatToTarget), glm::normalize(glm::vec3(camForward.x, 0.0f, camForward.z)));
            }

            // Enforce camera FOV cone unless target is right next to player (< 4m)
            if (dist > 4.0f && alignment < minCosAngle) continue;

            if (RequireLockOnLineOfSight) {
                if (PhysicsWorld* pw = registry.ctx().find<PhysicsWorld>()) {
                    glm::vec3 eyePos = playerPos + glm::vec3(0.0f, 1.4f, 0.0f);
                    glm::vec3 targetCenter = targetPos + LockOnReticleOffset;
                    glm::vec3 rayVec = targetCenter - eyePos;
                    float rayLen = glm::length(rayVec);
                    if (rayLen > 0.1f) {
                        HitResult hit = pw->Raycast(eyePos, rayVec / rayLen, rayLen);
                        if (hit.Hit && hit.EntityID != (uint32_t)self.GetHandle() && hit.EntityID != (uint32_t)candidate.GetHandle()) {
                            continue;
                        }
                    }
                }
            }

            float score = dist * (1.0f + (1.0f - alignment) * 1.5f);
            if (score < bestScore) {
                bestScore = score;
                bestTarget = candidate;
            }
        }

        if (bestTarget) {
            return SetLockOnTarget(bestTarget);
        }
        return false;
    }

    bool ThirdPersonCharacterScript::SetLockOnTarget(Entity target) {
        if (!IsValidLockOnCandidate(target)) return false;

        m_LockOnTarget = target;
        m_IsLockedOn = true;
        m_IsStrafing = true;
        m_ReticlePulsePhase = 0.0f;

        auto& movement = GetMovement();
        movement.OrientRotationToMovement = false;
        movement.UseControllerDesiredRotation = true;

        OnLockOnTargetAcquired(target);
        return true;
    }

    void ThirdPersonCharacterScript::ClearLockOn() {
        bool wasLocked = m_IsLockedOn;
        m_IsLockedOn = false;
        m_LockOnTarget = Entity();
        m_IsStrafing = false;

        auto& movement = GetMovement();
        movement.OrientRotationToMovement = true;
        movement.UseControllerDesiredRotation = false;

        if (wasLocked) {
            OnLockOnTargetLost();
        }
    }

    bool ThirdPersonCharacterScript::SwitchLockOnTarget(float directionRight) {
        if (!m_IsLockedOn || !GetScene() || !HasComponent<TransformComponent>()) return false;

        glm::vec3 playerPos = glm::vec3(GetEntity().GetWorldTransform()[3]);
        glm::quat camYawQuat = glm::angleAxis(glm::radians(CameraYaw), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::vec3 camRight = camYawQuat * glm::vec3(1.0f, 0.0f, 0.0f);
        glm::vec3 currentTargetPos = glm::vec3(m_LockOnTarget.GetWorldTransform()[3]);
        float currentSideProj = glm::dot(currentTargetPos - playerPos, camRight);

        Entity bestSwitch;
        float bestDist = 1e9f;

        auto& registry = GetScene()->GetRegistry();
        for (auto e : registry.view<TransformComponent>()) {
            Entity candidate(e, GetScene());
            if (candidate.GetHandle() == m_LockOnTarget.GetHandle()) continue;
            if (!IsValidLockOnCandidate(candidate)) continue;

            glm::vec3 candPos = glm::vec3(candidate.GetWorldTransform()[3]);
            float dist = glm::distance(playerPos, candPos);
            if (dist > LockOnMaxDistance) continue;

            float sideProj = glm::dot(candPos - playerPos, camRight);
            float sideDelta = sideProj - currentSideProj;

            if (directionRight > 0.0f && sideDelta <= 0.1f) continue;
            if (directionRight < 0.0f && sideDelta >= -0.1f) continue;

            float score = std::abs(sideDelta) + dist * 0.35f;
            if (score < bestDist) {
                bestDist = score;
                bestSwitch = candidate;
            }
        }

        if (bestSwitch) {
            return SetLockOnTarget(bestSwitch);
        }
        return false;
    }

    void ThirdPersonCharacterScript::UpdateLockOn(float deltaTime, PhysicsWorld* /*pw*/) {
        if (!m_IsLockedOn) return;

        if (!IsValidLockOnCandidate(m_LockOnTarget)) {
            ClearLockOn();
            return;
        }

        glm::vec3 playerPos = glm::vec3(GetEntity().GetWorldTransform()[3]);
        glm::vec3 targetPos = glm::vec3(m_LockOnTarget.GetWorldTransform()[3]);
        glm::vec3 toTarget = targetPos - playerPos;
        float dist = glm::length(toTarget);

        if (dist > LockOnBreakDistance) {
            ClearLockOn();
            return;
        }

        // 1. Face character directly toward locked target (disables movement-based rotation -> enables strafing)
        auto& movement = GetMovement();
        movement.OrientRotationToMovement = false;
        movement.UseControllerDesiredRotation = true;
        m_IsStrafing = true;

        if (dist > 0.05f) {
            glm::vec3 flatDir = glm::vec3(toTarget.x, 0.0f, toTarget.z);
            float flatLen = glm::length(flatDir);
            if (flatLen > 0.01f) {
                movement.DesiredFacingYaw = std::atan2(-flatDir.x, -flatDir.z);
            }

            // 2. Smoothly track camera toward target look point (soft over-the-shoulder framing)
            glm::vec3 armOrigin = playerPos;
            if (HasComponent<CameraSpringArmComponent>()) {
                armOrigin += GetComponent<CameraSpringArmComponent>().SocketOffset;
            }
            glm::vec3 lookTarget = targetPos + LockOnReticleOffset;
            glm::vec3 camLookVec = lookTarget - armOrigin;
            float camHorizDist = glm::length(glm::vec2(camLookVec.x, camLookVec.z));

            if (camHorizDist > 0.05f) {
                float desiredCamYawDeg = glm::degrees(std::atan2(-camLookVec.x, -camLookVec.z));
                float desiredCamPitchDeg = glm::clamp(
                    glm::degrees(std::atan2(camLookVec.y, camHorizDist)) - LockOnCameraPitchBias,
                    MinPitch, MaxPitch
                );

                float alpha = glm::clamp(LockOnCameraSmoothing * deltaTime, 0.0f, 1.0f);
                float yawDiff = std::fmod(desiredCamYawDeg - CameraYaw + 540.0f, 360.0f) - 180.0f;
                CameraYaw += yawDiff * alpha;
                CameraPitch = glm::mix(CameraPitch, desiredCamPitchDeg, alpha);
            }
        }

        m_ReticlePulsePhase += deltaTime * 4.0f;
    }

    glm::vec3 ThirdPersonCharacterScript::GetLockOnReticleWorldPosition() const {
        if (!m_IsLockedOn || !m_LockOnTarget || !m_LockOnTarget.IsValid()) {
            return glm::vec3(0.0f);
        }
        return glm::vec3(m_LockOnTarget.GetWorldTransform()[3]) + LockOnReticleOffset;
    }

    void ThirdPersonCharacterScript::RenderLockOnReticle() {
        if (!m_IsLockedOn || !IsValidLockOnCandidate(m_LockOnTarget)) return;

        glm::vec3 center = GetLockOnReticleWorldPosition();
        float pulse = 1.0f + 0.12f * std::sin(m_ReticlePulsePhase);
        float r = LockOnReticleSize * pulse;

        // Orient diamond reticle facing the active camera
        glm::quat yawQuat = glm::angleAxis(glm::radians(CameraYaw), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::quat pitchQuat = glm::angleAxis(glm::radians(CameraPitch), glm::vec3(1.0f, 0.0f, 0.0f));
        glm::quat camRot = yawQuat * pitchQuat;

        glm::vec3 right = camRot * glm::vec3(1.0f, 0.0f, 0.0f);
        glm::vec3 up = camRot * glm::vec3(0.0f, 1.0f, 0.0f);

        glm::vec3 top    = center + up * r;
        glm::vec3 bottom = center - up * r;
        glm::vec3 left   = center - right * r;
        glm::vec3 rightP = center + right * r;

        // Outer Diamond
        Renderer3D::DrawLine(top, rightP, LockOnReticleColor);
        Renderer3D::DrawLine(rightP, bottom, LockOnReticleColor);
        Renderer3D::DrawLine(bottom, left, LockOnReticleColor);
        Renderer3D::DrawLine(left, top, LockOnReticleColor);

        // Inner center dot cross
        float innerR = r * 0.25f;
        glm::vec4 innerColor = { 1.0f, 0.25f, 0.2f, 1.0f };
        Renderer3D::DrawLine(center - right * innerR, center + right * innerR, innerColor);
        Renderer3D::DrawLine(center - up * innerR, center + up * innerR, innerColor);
    }

}
