#include "Engivix/Gameplay/FirstPersonRigScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/Scene.h"
#include <algorithm>

namespace Engivix {

    REGISTER_SCRIPT(FirstPersonRigScript);

    void FirstPersonRigScript::OnCreate() {
        ReflectFloat("WalkSpeed", &WalkSpeed, { Attribute::Range(1.0f, 25.0f) });
        ReflectFloat("SprintSpeed", &SprintSpeed, { Attribute::Range(2.0f, 40.0f) });
        ReflectFloat("JumpForce", &JumpForce, { Attribute::Range(1.0f, 20.0f) });
        ReflectFloat("MouseSensitivity", &MouseSensitivity, { Attribute::Range(0.01f, 1.0f) });
        ReflectFloat("EyeHeight", &EyeHeight, { Attribute::Range(0.5f, 2.5f) });
        ReflectFloat("BaseFOV", &BaseFOV, { Attribute::Range(50.0f, 110.0f) });
        ReflectFloat("SprintFOV", &SprintFOV, { Attribute::Range(60.0f, 120.0f) });
        ReflectBool("IsSprinting", &m_IsSprinting);
        ReflectBool("EnableSurfaceFootsteps", &EnableSurfaceFootsteps);
        ReflectFloat("FootstepVolumeWalk", &FootstepVolumeWalk);
        ReflectFloat("FootstepVolumeSprint", &FootstepVolumeSprint);
        ReflectFloat("FootstepPitchVariation", &FootstepPitchVariation);

        PhysicalImpactMatrix::EnsureDefaultAudioFilesExist();

        if (HasComponent<AttributeSetComponent>()) {
            auto& attrs = GetComponent<AttributeSetComponent>();
            float ws = attrs.GetBaseValue("WalkSpeed");
            if (ws > 0.0f) WalkSpeed = ws;
            float ss = attrs.GetBaseValue("SprintSpeed");
            if (ss > 0.0f) SprintSpeed = ss;
            float jf = attrs.GetBaseValue("JumpForce");
            if (jf > 0.0f) JumpForce = jf;
        }

        FindOrCacheCamera();
        m_CursorLocked = true;
        Input::SetCursorMode(CursorMode::Locked);
    }

    void FirstPersonRigScript::OnDestroy() {
        m_CursorLocked = false;
        Input::SetCursorMode(CursorMode::Normal);
    }

    Entity FirstPersonRigScript::FindOrCacheCamera() {
        if (m_CameraEntity && m_CameraEntity.GetScene() == GetScene()) {
            return m_CameraEntity;
        }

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

        std::string targetTag = "FirstPerson_Camera";
        m_CameraEntity = GetScene()->FindEntityByTag(targetTag);
        return m_CameraEntity;
    }

    void FirstPersonRigScript::OnUpdate(float deltaTime) {
        if (deltaTime <= 0.0f) return;

        PhysicsWorld* pw = GetScene()->GetRegistry().ctx().find<PhysicsWorld>();

        // 1. Mouse Capture & Look
        if (Input::IsKeyPressed(KeyCode::LeftShift) && Input::IsKeyJustPressed(KeyCode::F1)) {
            m_CursorLocked = !m_CursorLocked;
            Input::SetCursorMode(m_CursorLocked ? CursorMode::Locked : CursorMode::Normal);
        }
        if (!m_CursorLocked && (Input::IsMouseButtonJustPressed(KeyCode::LeftMouseButton) || Input::IsMouseButtonJustPressed(KeyCode::RightMouseButton))) {
            m_CursorLocked = true;
            Input::SetCursorMode(CursorMode::Locked);
        }

        if (m_CursorLocked) {
            glm::vec2 mouseDelta = Input::GetMouseDelta();
            if (glm::dot(mouseDelta, mouseDelta) > 0.0001f) {
                GetRotation().y -= glm::radians(mouseDelta.x * MouseSensitivity);
                CameraPitch = glm::clamp(CameraPitch - mouseDelta.y * MouseSensitivity, MinPitch, MaxPitch);
            }
        }

        // 2. Movement Inputs (Relative to Character Yaw)
        float forwardInput = 0.0f;
        float rightInput = 0.0f;
        if (Input::IsKeyPressed(KeyCode::W)) forwardInput += 1.0f;
        if (Input::IsKeyPressed(KeyCode::S)) forwardInput -= 1.0f;
        if (Input::IsKeyPressed(KeyCode::D)) rightInput += 1.0f;
        if (Input::IsKeyPressed(KeyCode::A)) rightInput -= 1.0f;

        bool wantsSprint = Input::IsKeyPressed(KeyCode::LeftShift) || Input::IsKeyPressed(KeyCode::RightShift);
        bool hasMoveInput = (forwardInput != 0.0f || rightInput != 0.0f);

        // Ground check
        bool isGrounded = true;
        if (pw) {
            isGrounded = pw->IsCharacterSupported((uint32_t)GetEntity().GetHandle());
        }

        // Landing Detection & Impact Camera Dip
        if (!m_WasGrounded && isGrounded) {
            m_LandingDip = -0.07f;
            OnLanded();
            PlayLandingAudio(5.0f);
        }
        m_WasGrounded = isGrounded;

        // GAS update
        UpdateGAS(deltaTime, hasMoveInput, wantsSprint, isGrounded);

        // 3. Movement Direction
        float charYawRad = GetRotation().y;
        glm::vec3 fwd = glm::vec3(sin(charYawRad), 0.0f, -cos(charYawRad));
        glm::vec3 right = glm::vec3(cos(charYawRad), 0.0f, sin(charYawRad));

        glm::vec3 moveDir = fwd * forwardInput + right * rightInput;
        bool isMoving = glm::dot(moveDir, moveDir) > 0.001f;
        if (isMoving) {
            moveDir = glm::normalize(moveDir);
        }

        float currentSpeed = m_IsSprinting ? SprintSpeed : WalkSpeed;
        glm::vec3 horizontalVel = moveDir * (isMoving ? currentSpeed : 0.0f);

        // 4. Jump
        if (isGrounded && Input::IsKeyJustPressed(KeyCode::Space)) {
            if (pw) pw->JumpCharacter((uint32_t)GetEntity().GetHandle(), JumpForce);
            if (HasComponent<GameplayTagComponent>()) {
                GetComponent<GameplayTagComponent>().AddTag("State.Jumping");
            }
            OnJump();
            if (HasComponent<AudioSourceComponent>()) {
                auto& asc = GetComponent<AudioSourceComponent>();
                asc.SoundPath = "EngineContent/Sounds/Jump.wav";
                asc.Volume = 0.8f;
                asc.IsPlaying = true;
            }
        }

        // 5. Physics movement
        if (pw) {
            pw->MoveCharacter((uint32_t)GetEntity().GetHandle(), horizontalVel, deltaTime);
        } else {
            GetTranslation() += horizontalVel * deltaTime;
        }

        // 6. Procedural Head Bobbing, FOV Kick, and Footsteps
        UpdateHeadBobAndFOV(deltaTime, isMoving, isGrounded);

        // 7. Virtual Hooks
        OnMovementUpdated(deltaTime, horizontalVel);
        OnCustomPhysicsMode(deltaTime);
    }

    void FirstPersonRigScript::UpdateGAS(float deltaTime, bool isMoving, bool wantsSprint, bool isGrounded) {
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
                stamina = std::max(0.0f, stamina - 18.0f * deltaTime);
                attrs.SetBaseValue("Stamina", stamina);
            } else {
                if (m_IsSprinting) {
                    m_IsSprinting = false;
                    OnSprintStateChanged(false);
                }
                stamina = std::min(maxStamina, stamina + 25.0f * deltaTime);
                attrs.SetBaseValue("Stamina", stamina);
            }

            if (HasComponent<PlayerControllerComponent>()) {
                GetComponent<PlayerControllerComponent>().MoveSpeed = m_IsSprinting ? SprintSpeed : WalkSpeed;
                GetComponent<PlayerControllerComponent>().IsSprinting = m_IsSprinting;
            }
        } else {
            m_IsSprinting = wantsSprint && isMoving;
        }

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
        }
    }

    void FirstPersonRigScript::UpdateHeadBobAndFOV(float deltaTime, bool isMoving, bool isGrounded) {
        Entity camEnt = FindOrCacheCamera();
        if (!camEnt || !camEnt.HasComponent<TransformComponent>()) return;

        auto& camTc = camEnt.GetComponent<TransformComponent>();

        // Recover landing dip
        m_LandingDip = glm::mix(m_LandingDip, 0.0f, glm::clamp(10.0f * deltaTime, 0.0f, 1.0f));

        // Procedural Head Bob
        float bobX = 0.0f;
        float bobY = 0.0f;

        if (isGrounded && isMoving) {
            float bobFrequency = m_IsSprinting ? 14.5f : 9.0f;
            float bobAmountY = m_IsSprinting ? 0.065f : 0.038f;
            float bobAmountX = m_IsSprinting ? 0.032f : 0.018f;

            m_HeadBobTimer += deltaTime * bobFrequency;
            float sinVal = sin(m_HeadBobTimer);
            bobY = sinVal * bobAmountY;
            bobX = cos(m_HeadBobTimer * 0.5f) * bobAmountX;

            // Trigger footstep on wave trough
            if (sinVal < -0.85f) {
                if (!m_BobStepTriggered) {
                    m_BobStepTriggered = true;
                    m_NextFootIsRight = !m_NextFootIsRight;
                    PlayFootstepAudio(m_NextFootIsRight);
                }
            } else if (sinVal > 0.0f) {
                m_BobStepTriggered = false;
            }
        } else {
            m_HeadBobTimer = 0.0f;
            m_BobStepTriggered = false;
        }

        // Camera World Translation (at player position + eye level + bob + dip)
        glm::vec3 charWorldPos = glm::vec3(GetEntity().GetWorldTransform()[3]);
        glm::vec3 worldEyePos = charWorldPos + glm::vec3(bobX, EyeHeight + bobY + m_LandingDip, 0.0f);

        // Camera Rotation (World Orientation combining Character Yaw and Pitch)
        glm::quat worldCamRot = glm::angleAxis(GetRotation().y, glm::vec3(0.0f, 1.0f, 0.0f))
                              * glm::angleAxis(glm::radians(CameraPitch), glm::vec3(1.0f, 0.0f, 0.0f));

        camEnt.SetWorldTransform(worldEyePos, worldCamRot);

        // Dynamic Sprint FOV Kick
        if (camEnt.HasComponent<CameraComponent>()) {
            auto& cam = camEnt.GetComponent<CameraComponent>();
            float targetFOV = glm::radians(m_IsSprinting ? SprintFOV : BaseFOV);
            cam.PerspFOV = glm::mix(cam.PerspFOV, targetFOV, glm::clamp(8.0f * deltaTime, 0.0f, 1.0f));
        }
    }

    void FirstPersonRigScript::PlayFootstepAudio(bool isRightFoot) {
        if (!EnableSurfaceFootsteps) return;

        Entity self = GetEntity();
        if (!self) return;

        auto& tc = GetComponent<TransformComponent>();
        float charYawRad = GetRotation().y;
        glm::vec3 right = glm::vec3(cos(charYawRad), 0.0f, sin(charYawRad));
        float sideOffset = isRightFoot ? 0.18f : -0.18f;
        glm::vec3 footPos = tc.Translation + right * sideOffset;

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

    void FirstPersonRigScript::PlayLandingAudio(float impactSpeed) {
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

}
