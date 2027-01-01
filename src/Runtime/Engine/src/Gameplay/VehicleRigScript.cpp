#include "Engivix/Gameplay/VehicleRigScript.h"
#include "Engivix/Gameplay/VehicleAISystem.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Material.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>

namespace Engivix {

    REGISTER_SCRIPT(VehicleRigScript);

    void VehicleRigScript::OnCreate() {
        ReflectFloat("MaxSpeed", &MaxSpeed, { Attribute::Range(5.0f, 100.0f) });
        ReflectFloat("Acceleration", &Acceleration, { Attribute::Range(2.0f, 50.0f) });
        ReflectFloat("BrakeForce", &BrakeForce, { Attribute::Range(5.0f, 60.0f) });
        ReflectFloat("MaxSteerAngle", &MaxSteerAngle, { Attribute::Range(10.0f, 50.0f) });
        ReflectFloat("SuspensionRestLength", &SuspensionRestLength, { Attribute::Range(0.2f, 1.5f) });
        ReflectFloat("LateralGrip", &LateralGrip, { Attribute::Range(1.0f, 20.0f) });
        ReflectFloat("DriftLateralGrip", &DriftLateralGrip, { Attribute::Range(0.5f, 10.0f) });
        ReflectBool("UseExternalInput", &UseExternalInput);
        ReflectFloat("EngineRPM", &m_EngineRPM);
        ReflectInt("CurrentGear", &m_CurrentGear);

        if (HasComponent<VehicleComponent>()) {
            auto& vc = GetComponent<VehicleComponent>();
            const bool loadedAsset = !vc.ConfigAssetPath.empty() && vc.LoadFromAsset(vc.ConfigAssetPath);
            if (!loadedAsset && vc.Preset != static_cast<int>(VehiclePreset::Custom)) {
                vc.ApplyPreset(static_cast<VehiclePreset>(vc.Preset));
            }
            MaxSpeed = vc.MaxSpeed;
            Acceleration = vc.Acceleration;
            BrakeForce = vc.BrakeForce;
            ReverseSpeed = vc.ReverseSpeed;
            MaxSteerAngle = vc.MaxSteerAngle;
            SteerSpeed = vc.SteerSpeed;
            WheelRadius = vc.WheelRadius;
            SuspensionRestLength = vc.SuspensionRestLength;
            SuspensionStiffness = vc.SuspensionStiffness;
            SuspensionDamper = vc.SuspensionDamper;
            LateralGrip = vc.LateralGrip;
            DriftLateralGrip = vc.DriftLateralGrip;
            AerodynamicDrag = vc.AerodynamicDrag;
            UseExternalInput = vc.UseExternalInput;
        } else if (HasComponent<AttributeSetComponent>()) {
            auto& attrs = GetComponent<AttributeSetComponent>();
            float ms = attrs.GetBaseValue("MaxSpeed");
            if (ms > 0.0f) MaxSpeed = ms;
        }

        m_YawRad = GetRotation().y;
        m_CameraYaw = m_YawRad;
        FindOrCacheCamera();
        CacheWheelEntities();

        if (PhysicsWorld* pw = GetScene()->GetRegistry().ctx().find<PhysicsWorld>()) {
            pw->SetUseCCD((uint32_t)GetEntity().GetHandle(), true);
        }
    }

    void VehicleRigScript::OnDestroy() {
    }

    Entity VehicleRigScript::FindOrCacheCamera() {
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

        // AI / externally-controlled vehicles must never steal the player's global chase camera
        const bool hasAIController = self.HasComponent<VehicleAIControllerComponent>() && self.GetComponent<VehicleAIControllerComponent>().Enabled;
        const bool isExternal = hasAIController || UseExternalInput || (self.HasComponent<VehicleComponent>() && self.GetComponent<VehicleComponent>().UseExternalInput);
        if (isExternal) {
            return Entity{};
        }

        std::string targetTag = "Vehicle_ChaseCamera";
        m_CameraEntity = GetScene()->FindEntityByTag(targetTag);
        return m_CameraEntity;
    }

    void VehicleRigScript::CacheWheelEntities() {
        m_WheelEntities.clear();
        m_WheelBindings.clear();
        Entity self = GetEntity();
        Scene* scene = GetScene();
        if (!scene || !self.HasComponent<RelationshipComponent>()) return;

        auto& reg = scene->GetRegistry();
        const glm::mat4 carWorld = scene->GetWorldTransform(self.GetHandle());
        const glm::mat4 invCarWorld = glm::inverse(carWorld);
        const glm::vec3 carRightW = glm::normalize(glm::vec3(carWorld[0]));
        const glm::vec3 carUpW    = glm::normalize(glm::vec3(carWorld[1]));

        bool foundMount[4] = { false, false, false, false };

        const VehicleComponent* vc = HasComponent<VehicleComponent>() ? &GetComponent<VehicleComponent>() : nullptr;

        auto toLowerStr = [](std::string s) {
            for (char& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
            return s;
        };

        auto parseWheelCorner = [&](const std::string& tag, const glm::vec3& carLocalPos, bool& outIsDisc) -> int {
            outIsDisc = false;
            // 1. Explicit VehicleComponent slot overrides (highest priority)
            if (vc) {
                if (!vc->WheelFL.empty() && tag == vc->WheelFL) return 0;
                if (!vc->WheelFR.empty() && tag == vc->WheelFR) return 1;
                if (!vc->WheelRL.empty() && tag == vc->WheelRL) return 2;
                if (!vc->WheelRR.empty() && tag == vc->WheelRR) return 3;
                if (!vc->WheelDiscFL.empty() && tag == vc->WheelDiscFL) { outIsDisc = true; return 0; }
                if (!vc->WheelDiscFR.empty() && tag == vc->WheelDiscFR) { outIsDisc = true; return 1; }
                if (!vc->WheelDiscRL.empty() && tag == vc->WheelDiscRL) { outIsDisc = true; return 2; }
                if (!vc->WheelDiscRR.empty() && tag == vc->WheelDiscRR) { outIsDisc = true; return 3; }
            }
            // 2. Exact conventional names
            if (tag == "Wheel_FL" || tag == "Golf_WHEEL_FLShape") return 0;
            if (tag == "Wheel_FR" || tag == "Golf_WHEEL_FRShape") return 1;
            if (tag == "Wheel_RL" || tag == "Golf_WHEEL_BLShape") return 2;
            if (tag == "Wheel_RR" || tag == "Golf_WHEEL_BRShape") return 3;
            if (tag == "WheelDisc_FL" || tag == "Golf_DISC_FLShape") { outIsDisc = true; return 0; }
            if (tag == "WheelDisc_FR" || tag == "Golf_DISC_FRShape") { outIsDisc = true; return 1; }
            if (tag == "WheelDisc_RL" || tag == "Golf_DISC_BLShape") { outIsDisc = true; return 2; }
            if (tag == "WheelDisc_RR" || tag == "Golf_DISC_BRShape") { outIsDisc = true; return 3; }

            // 3. Smart keyword + quadrant fallback for arbitrary imported car models
            const std::string low = toLowerStr(tag);
            const bool excluded = low.find("steering") != std::string::npos ||
                                  low.find("spare") != std::string::npos ||
                                  low.find("arch") != std::string::npos ||
                                  low.find("well") != std::string::npos ||
                                  low.find("liner") != std::string::npos ||
                                  low.find("mud") != std::string::npos ||
                                  low.find("bolt") != std::string::npos;
            if (excluded) return -1;

            const bool isWheelWord = low.find("wheel") != std::string::npos ||
                                     low.find("tyre") != std::string::npos ||
                                     low.find("tire") != std::string::npos ||
                                     low.find("rim") != std::string::npos;
            const bool isDiscWord = low.find("disc") != std::string::npos ||
                                    low.find("rotor") != std::string::npos ||
                                    low.find("caliper") != std::string::npos;
            if (!isWheelWord && !isDiscWord) return -1;
            outIsDisc = isDiscWord && !isWheelWord;

            if (low.find("_fl") != std::string::npos || low.find("front_l") != std::string::npos || low.find("av_g") != std::string::npos) return 0;
            if (low.find("_fr") != std::string::npos || low.find("front_r") != std::string::npos || low.find("av_d") != std::string::npos) return 1;
            if (low.find("_rl") != std::string::npos || low.find("_bl") != std::string::npos || low.find("rear_l") != std::string::npos || low.find("back_l") != std::string::npos || low.find("ar_g") != std::string::npos) return 2;
            if (low.find("_rr") != std::string::npos || low.find("_br") != std::string::npos || low.find("rear_r") != std::string::npos || low.find("back_r") != std::string::npos || low.find("ar_d") != std::string::npos) return 3;

            // Quadrant fallback using entity position in car root space
            if (carLocalPos.z >= 0.0f) return (carLocalPos.x >= 0.0f) ? 0 : 1;
            return (carLocalPos.x >= 0.0f) ? 2 : 3;
        };

        auto collectRecursive = [&](auto&& selfFn, entt::entity node, int depth) -> void {
            if (depth > 6 || node == entt::null || !reg.valid(node)) return;
            if (!reg.all_of<RelationshipComponent>(node)) return;
            entt::entity cur = reg.get<RelationshipComponent>(node).FirstChild;
            while (cur != entt::null && reg.valid(cur)) {
                Entity child(cur, scene);
                if (child.HasComponent<TagComponent>() && child.HasComponent<TransformComponent>()) {
                    const auto& tag = child.GetComponent<TagComponent>().Tag;
                    const glm::mat4 wheelWorld = scene->GetWorldTransform(cur);
                    const glm::vec3 carLocalPos = glm::vec3(invCarWorld * wheelWorld[3]);
                    bool isDisc = false;
                    int idx = parseWheelCorner(tag, carLocalPos, isDisc);
                    if (idx >= 0) {
                        const auto& wt = child.GetComponent<TransformComponent>();
                        const glm::mat4 parentWorld = scene->GetWorldTransform(node);
                        const glm::mat4 invParentWorld = glm::inverse(parentWorld);

                        // Express car right (+X, spin axle) and car up (+Y, steer/suspension axis) in parent local space
                        glm::vec3 localSpinAxis = glm::vec3(invParentWorld * glm::vec4(carRightW, 0.0f));
                        glm::vec3 localSteerAxis = glm::vec3(invParentWorld * glm::vec4(carUpW, 0.0f));
                        const float spinLen = glm::length(localSpinAxis);
                        const float steerLen = glm::length(localSteerAxis);
                        localSpinAxis = (spinLen > 1e-6f) ? (localSpinAxis / spinLen) : glm::vec3(1.0f, 0.0f, 0.0f);
                        localSteerAxis = (steerLen > 1e-6f) ? (localSteerAxis / steerLen) : glm::vec3(0.0f, 1.0f, 0.0f);
                        const float parentUpScale = (steerLen > 1e-6f) ? (1.0f / steerLen) : 1.0f;

                        WheelVisualBinding wb;
                        wb.entity = child;
                        wb.cornerIndex = idx;
                        wb.isFront = (idx == 0 || idx == 1);
                        wb.isDisc = isDisc;
                        wb.restLocalPos = wt.Translation;
                        wb.restLocalRot = glm::quat(wt.Rotation);
                        wb.localSpinAxis = localSpinAxis;
                        wb.localSteerAxis = localSteerAxis;
                        wb.restCarY = carLocalPos.y;
                        wb.parentUpScale = parentUpScale;
                        m_WheelBindings.push_back(wb);
                        m_WheelEntities.push_back(child);

                        if (!isDisc && !foundMount[idx]) {
                            m_WheelMounts[idx] = glm::vec3(
                                carLocalPos.x,
                                carLocalPos.y + SuspensionRestLength * 0.55f,
                                carLocalPos.z
                            );
                            m_WheelVisualY[idx] = carLocalPos.y;
                            foundMount[idx] = true;
                        }
                    }
                }
                selfFn(selfFn, cur, depth + 1);
                if (reg.all_of<RelationshipComponent>(cur)) {
                    cur = reg.get<RelationshipComponent>(cur).NextSibling;
                } else {
                    break;
                }
            }
        };

        collectRecursive(collectRecursive, self.GetHandle(), 0);

        // Compute real wheelbase and track width from detected wheel transforms (works for any car size!)
        if ((foundMount[0] || foundMount[1]) && (foundMount[2] || foundMount[3])) {
            float frontZ = (foundMount[0] && foundMount[1]) ? 0.5f * (m_WheelMounts[0].z + m_WheelMounts[1].z)
                         : (foundMount[0] ? m_WheelMounts[0].z : m_WheelMounts[1].z);
            float rearZ  = (foundMount[2] && foundMount[3]) ? 0.5f * (m_WheelMounts[2].z + m_WheelMounts[3].z)
                         : (foundMount[2] ? m_WheelMounts[2].z : m_WheelMounts[3].z);
            float wb = abs(frontZ - rearZ);
            if (wb > 0.5f) m_Wheelbase = wb;
        }
        if ((foundMount[0] && foundMount[1]) || (foundMount[2] && foundMount[3])) {
            float tw = (foundMount[0] && foundMount[1])
                ? abs(m_WheelMounts[1].x - m_WheelMounts[0].x)
                : abs(m_WheelMounts[3].x - m_WheelMounts[2].x);
            if (tw > 0.5f) m_TrackWidth = tw;
        }

        const int linkedWheels = (foundMount[0] ? 1 : 0) + (foundMount[1] ? 1 : 0) + (foundMount[2] ? 1 : 0) + (foundMount[3] ? 1 : 0);
        if (linkedWheels == 0) {
            const std::string carTag = HasComponent<TagComponent>() ? GetComponent<TagComponent>().Tag : "Vehicle";
            ENG_CORE_WARN("VehicleRigScript: '{}' found 0/4 wheels! Check child hierarchy or assign Wheel FL/FR/RL/RR in Details Panel (Auto-Detect Wheels).", carTag);
        }
    }

    void VehicleRigScript::OnUpdate(float deltaTime) {
        if (deltaTime <= 0.0f) return;
        const float dt = std::min(deltaTime, 0.05f); // Prevent spring explosion on lag spikes

        PhysicsWorld* pw = GetScene()->GetRegistry().ctx().find<PhysicsWorld>();
        const bool has3DPhysics = HasComponent<RigidbodyComponent>() && pw && pw->Get3D() != nullptr;
        const uint32_t entityID = (uint32_t)GetEntity().GetHandle();

        // Live sync from VehicleComponent (Basic + Advanced Details Panel tuning, editable in Edit & Play Mode!)
        float highSpeedSteerScale = 0.42f;
        float airGravity = 22.0f;
        float downforce = 0.0f;
        float maxRampLaunchSpeed = 6.2f;
        float rollingResistance = 3.2f;
        float driftYawBoostCfg = 1.48f;
        float maxBodyRollDeg = 3.0f;
        float squatDiveScale = 0.0028f;
        int numGears = 5;
        float idleRPM = 850.0f;
        float redlineRPM = 6500.0f;
        int driveType = static_cast<int>(VehicleDriveType::AWD);
        float diffBias = 0.5f;
        int physicsMode = static_cast<int>(VehiclePhysicsMode::Simulation);
        float antiRollStiffness = 18.0f;
        float wheelInertia = 1.6f;
        bool allowFlipRecovery = true;
        float autoFlipDelay = 0.0f;
        bool useSphereCastWheels = true;
        bool enableCombinedSlipEllipse = true;
        float torqueCurvePeakRatio = 0.62f;
        float shiftDuration = 0.16f;
        float clutchKickBoost = 1.22f;
        VehicleComponent* vcPtr = HasComponent<VehicleComponent>() ? &GetComponent<VehicleComponent>() : nullptr;
        // R (when upright) or Shift+R: instant UE5-style respawn at PlayerStart
        static float s_RespawnCooldown = 0.0f;
        if (s_RespawnCooldown > 0.0f) s_RespawnCooldown = std::max(0.0f, s_RespawnCooldown - dt);
        if (!UseExternalInput && s_RespawnCooldown <= 0.0f && Input::IsKeyPressed(KeyCode::R)) {
            const auto& curTc = GetComponent<TransformComponent>();
            const glm::vec3 curUp = glm::normalize(glm::quat(curTc.Rotation) * glm::vec3(0.0f, 1.0f, 0.0f));
            const bool forceShift = Input::IsKeyPressed(KeyCode::LeftShift) || Input::IsKeyPressed(KeyCode::RightShift);
            if (forceShift || curUp.y >= 0.25f) {
                if (auto* scn = GetScene()) {
                    if (scn->RespawnAtPlayerStart(GetEntity())) {
                        m_CurrentSpeed = 0.0f;
                        m_CurrentSteerAngle = 0.0f;
                        m_FlippedTimer = 0.0f;
                        s_RespawnCooldown = 0.6f;
                    }
                }
            }
        }
        if (vcPtr) {
            if (vcPtr->Preset != vcPtr->LastAppliedPreset && vcPtr->Preset != static_cast<int>(VehiclePreset::Custom)) {
                vcPtr->ApplyPreset(static_cast<VehiclePreset>(vcPtr->Preset));
            }
            physicsMode = vcPtr->PhysicsMode;
            antiRollStiffness = vcPtr->AntiRollStiffness;
            wheelInertia = std::max(0.25f, vcPtr->WheelInertia);
            allowFlipRecovery = vcPtr->AllowFlipRecovery;
            autoFlipDelay = std::max(0.0f, vcPtr->AutoFlipDelay);
            useSphereCastWheels = vcPtr->UseSphereCastWheels;
            MaxSpeed = vcPtr->MaxSpeed;
            Acceleration = vcPtr->Acceleration;
            BrakeForce = vcPtr->BrakeForce;
            ReverseSpeed = vcPtr->ReverseSpeed;
            MaxSteerAngle = vcPtr->MaxSteerAngle;
            SteerSpeed = vcPtr->SteerSpeed;
            WheelRadius = vcPtr->WheelRadius;
            SuspensionRestLength = vcPtr->SuspensionRestLength;
            SuspensionStiffness = vcPtr->SuspensionStiffness;
            SuspensionDamper = vcPtr->SuspensionDamper;
            LateralGrip = vcPtr->LateralGrip;
            DriftLateralGrip = vcPtr->DriftLateralGrip;
            AerodynamicDrag = vcPtr->AerodynamicDrag;
            UseExternalInput = vcPtr->UseExternalInput;
            highSpeedSteerScale = vcPtr->HighSpeedSteerScale;
            airGravity = vcPtr->AirGravity;
            downforce = vcPtr->Downforce;
            maxRampLaunchSpeed = vcPtr->MaxRampLaunchSpeed;
            rollingResistance = vcPtr->RollingResistance;
            driftYawBoostCfg = vcPtr->DriftYawBoost;
            maxBodyRollDeg = vcPtr->MaxBodyRollDeg;
            squatDiveScale = vcPtr->SquatDiveScale;
            numGears = std::clamp(vcPtr->NumGears, 2, 8);
            idleRPM = vcPtr->IdleRPM;
            redlineRPM = std::max(idleRPM + 500.0f, vcPtr->RedlineRPM);
            driveType = std::clamp(vcPtr->DriveType, 0, 2);
            diffBias = glm::clamp(vcPtr->DifferentialBias, 0.0f, 1.0f);
            enableCombinedSlipEllipse = vcPtr->EnableCombinedSlipEllipse;
            torqueCurvePeakRatio = glm::clamp(vcPtr->TorqueCurvePeakRPMRatio, 0.25f, 0.90f);
            shiftDuration = glm::clamp(vcPtr->ShiftDuration, 0.0f, 0.45f);
            clutchKickBoost = glm::clamp(vcPtr->ClutchKickBoost, 1.0f, 1.6f);
        }

        // 1. Inputs (Native C++ AAA VehicleAIControllerComponent -> External AI/Lua -> Player Keyboard)
        float throttleInput = 0.0f;
        float steerInput = 0.0f;
        bool isHandbraking = false;

        if (HasComponent<VehicleAIControllerComponent>() && GetComponent<VehicleAIControllerComponent>().Enabled) {
            auto& aiComp = GetComponent<VehicleAIControllerComponent>();
            VehicleAIControlOutput aiOut = VehicleAISystem::ComputeControl(
                GetScene(), GetEntity(), aiComp, pw, dt, m_CurrentSpeed, m_GroundedWheels
            );
            throttleInput = aiOut.Throttle;
            steerInput = aiOut.Steer;
            isHandbraking = aiOut.Handbrake;
        } else if (UseExternalInput) {
            throttleInput = m_ExternalThrottle;
            steerInput = m_ExternalSteer;
            isHandbraking = m_ExternalHandbrake;
        } else {
            isHandbraking = Input::IsKeyPressed(KeyCode::Space);
            if (Input::IsKeyPressed(KeyCode::W) || Input::IsKeyPressed(KeyCode::Up)) throttleInput += 1.0f;
            if (Input::IsKeyPressed(KeyCode::S) || Input::IsKeyPressed(KeyCode::Down)) throttleInput -= 1.0f;
            if (Input::IsKeyPressed(KeyCode::A) || Input::IsKeyPressed(KeyCode::Left)) steerInput -= 1.0f;
            if (Input::IsKeyPressed(KeyCode::D) || Input::IsKeyPressed(KeyCode::Right)) steerInput += 1.0f;
        }

        // Advance Forza/GT gearbox shift cut, clutch-kick boost & off-throttle exhaust pop timers
        m_ShiftTimer = std::max(0.0f, m_ShiftTimer - dt);
        m_ClutchKickTimer = std::max(0.0f, m_ClutchKickTimer - dt);
        m_ExhaustPopTimer = std::max(0.0f, m_ExhaustPopTimer - dt);
        const float rpmNormNow = glm::clamp((m_EngineRPM - idleRPM) / std::max(redlineRPM - idleRPM, 500.0f), 0.0f, 1.0f);
        if (m_PrevThrottleInput > 0.55f && throttleInput <= 0.1f && rpmNormNow > 0.55f && m_ExhaustPopTimer <= 0.0f) {
            m_ExhaustPopTimer = 0.28f;
        }
        m_PrevThrottleInput = throttleInput;

        // =====================================================================
        // SIMULATION MODE (Default): Real Jolt Rigid-Body Per-Wheel Physics
        // - Per-wheel AddForceAtPosition suspension springs + anti-roll bar
        // - True tipping, rolling, weight transfer, and falloffs on ledges
        // - Pacejka-inspired tire grip curve & AWD/FWD/RWD torque split
        // =====================================================================
        if (physicsMode == static_cast<int>(VehiclePhysicsMode::Simulation) && has3DPhysics) {
            auto& tc = GetComponent<TransformComponent>();
            const auto& rb = GetComponent<RigidbodyComponent>();
            const float mass = std::max(50.0f, rb.Mass);
            const glm::quat carQuat = tc.GetOrientation();
            const glm::vec3 carPos = tc.Translation;
            const glm::vec3 sRight = glm::normalize(carQuat * glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::vec3 sUp    = glm::normalize(carQuat * glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::vec3 sFwd   = glm::normalize(carQuat * glm::vec3(0.0f, 0.0f, 1.0f));

            const glm::vec3 linVel = pw->GetLinearVelocity(entityID);
            const glm::vec3 angVel = pw->GetAngularVelocity(entityID);
            const float forwardSpeed = glm::dot(linVel, sFwd);
            m_CurrentSpeed = forwardSpeed;
            m_YawRad = atan2(sFwd.x, sFwd.z);

            // Speed-sensitive steering angle
            const float speedRatio = glm::clamp(abs(forwardSpeed) / (MaxSpeed * 0.7f), 0.0f, 1.0f);
            const float effectiveMaxSteer = glm::mix(MaxSteerAngle, MaxSteerAngle * highSpeedSteerScale, speedRatio);
            const float targetSteerAngle = steerInput * effectiveMaxSteer;
            m_CurrentSteerAngle = glm::mix(m_CurrentSteerAngle, targetSteerAngle, glm::clamp(SteerSpeed * dt, 0.0f, 1.0f));

            const float maxRayLen = SuspensionRestLength + WheelRadius;
            const float springK = (9.81f * 0.25f / 0.38f) * (SuspensionStiffness / 38.0f);
            const float springC = 1.85f * sqrt(std::max(0.1f, springK * 0.25f)) * (SuspensionDamper / 5.5f);
            const float maxWheelSpringForce = mass * 9.81f * 2.5f;

            bool wheelHit[4] = { false, false, false, false };
            glm::vec3 wheelMountW[4];
            glm::vec3 wheelHitPos[4];
            glm::vec3 wheelHitNorm[4];
            float wheelLoad[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
            m_GroundedWheels = 0;

            const float castRadius = WheelRadius * 0.72f;
            const float castDist = SuspensionRestLength + (WheelRadius - castRadius);

            for (int i = 0; i < 4; ++i) {
                wheelMountW[i] = carPos + (sRight * m_WheelMounts[i].x) + (sUp * m_WheelMounts[i].y) + (sFwd * m_WheelMounts[i].z);
                HitResult hit = useSphereCastWheels
                    ? pw->SphereCastIgnoring(wheelMountW[i], -sUp, castRadius, castDist, entityID)
                    : pw->RaycastIgnoring(wheelMountW[i], -sUp, maxRayLen, entityID);
                const float totalHitDist = useSphereCastWheels ? (hit.Distance + castRadius) : hit.Distance;
                if (hit.Hit && totalHitDist <= maxRayLen + 0.02f) {
                    wheelHit[i] = true;
                    wheelHitPos[i] = hit.Position;
                    wheelHitNorm[i] = hit.Normal;
                    m_GroundedWheels++;

                    const float distFromMountToCenter = std::max(0.05f, totalHitDist - WheelRadius);
                    const float compression = glm::clamp(1.0f - (distFromMountToCenter / SuspensionRestLength), 0.0f, 1.4f);
                    const float compVel = (compression - m_WheelCompression[i]) / dt;
                    m_WheelCompression[i] = compression;
                    m_WheelVisualY[i] = m_WheelMounts[i].y - distFromMountToCenter;

                    // Apply TRUE suspension spring-damper force AT this wheel's corner (creates real roll/pitch torque!)
                    const float fSpring = glm::clamp((compression * springK + compVel * springC) * mass, 0.0f, maxWheelSpringForce);
                    wheelLoad[i] = fSpring;
                    pw->AddForceAtPosition(entityID, sUp * fSpring, wheelMountW[i]);
                } else {
                    m_WheelCompression[i] = glm::mix(m_WheelCompression[i], 0.0f, glm::clamp(10.0f * dt, 0.0f, 1.0f));
                    m_WheelVisualY[i] = glm::mix(m_WheelVisualY[i], m_WheelMounts[i].y - SuspensionRestLength, glm::clamp(10.0f * dt, 0.0f, 1.0f));
                }
            }

            // Real Anti-Roll Bar across Front (0-1) and Rear (2-3) axles
            const float arbK = antiRollStiffness * 0.35f * mass;
            auto applyAntiRoll = [&](int idxL, int idxR) {
                const float diff = m_WheelCompression[idxL] - m_WheelCompression[idxR];
                const float arbF = glm::clamp(diff * arbK, -mass * 9.81f * 0.6f, mass * 9.81f * 0.6f);
                // Push the more-compressed side UP and the less-compressed side DOWN to resist body roll!
                if (wheelHit[idxL]) pw->AddForceAtPosition(entityID,  sUp * arbF, wheelMountW[idxL]);
                if (wheelHit[idxR]) pw->AddForceAtPosition(entityID, -sUp * arbF, wheelMountW[idxR]);
            };
            applyAntiRoll(0, 1);
            applyAntiRoll(2, 3);

            // True AAA Drivetrain: Bell-Shaped RPM Torque Curve + Gearbox Shift Cut + Clutch Kick -> Per-Wheel Omega -> Combined-Slip Pacejka
            bool isBraking = false;
            bool isReversing = false;
            float engineAccel = 0.0f;
            const float rpmDist = (rpmNormNow - torqueCurvePeakRatio) / 0.36f;
            const float rpmTorqueCurve = 0.72f + 0.38f * std::exp(-rpmDist * rpmDist);
            const float shiftPowerCut = (m_ShiftTimer > 0.0f) ? 0.18f : 1.0f;
            const float clutchSurge = (m_ShiftTimer <= 0.0f && m_ClutchKickTimer > 0.0f) ? clutchKickBoost : 1.0f;
            if (throttleInput > 0.0f) {
                if (forwardSpeed < -0.5f && m_GroundedWheels > 0) { engineAccel = BrakeForce; isBraking = true; }
                else {
                    const float sr = glm::clamp(abs(forwardSpeed) / MaxSpeed, 0.0f, 1.0f);
                    engineAccel = Acceleration * throttleInput * rpmTorqueCurve * shiftPowerCut * clutchSurge * (1.0f - 0.45f * sr * sr);
                }
            } else if (throttleInput < 0.0f) {
                if (forwardSpeed > 0.8f && m_GroundedWheels > 0) { engineAccel = -BrakeForce; isBraking = true; }
                else {
                    engineAccel = -Acceleration * 0.65f * abs(throttleInput);
                    isReversing = true;
                }
            }

            const float frontShare = (driveType == static_cast<int>(VehicleDriveType::FWD)) ? 0.5f
                                   : (driveType == static_cast<int>(VehicleDriveType::RWD)) ? 0.0f
                                   : (0.5f * diffBias);
            const float rearShare  = (driveType == static_cast<int>(VehicleDriveType::RWD)) ? 0.5f
                                   : (driveType == static_cast<int>(VehicleDriveType::FWD)) ? 0.0f
                                   : (0.5f * (1.0f - diffBias));
            const float maxFwdOmega = (MaxSpeed / std::max(WheelRadius, 0.1f)) * 1.12f;
            const float maxRevOmega = -(ReverseSpeed / std::max(WheelRadius, 0.1f)) * 1.12f;
            float drivenWheelSpeedSum = 0.0f;
            int drivenWheelCount = 0;

            for (int i = 0; i < 4; ++i) {
                const bool isFront = (i < 2);
                const float share = isFront ? frontShare : rearShare;
                const bool isPowered = (share > 0.001f);
                const bool handbrakeLock = isHandbraking && !isFront;

                // 1. Engine & brake torques acting on wheel i
                float driveTorque = 0.0f;
                if (!isBraking && isPowered && engineAccel != 0.0f) {
                    // Respect rev limiter when free-spinning (airborne / upside down / burnout)
                    const bool overMaxFwd = (engineAccel > 0.0f && m_WheelOmega[i] >= maxFwdOmega);
                    const bool overMaxRev = (engineAccel < 0.0f && m_WheelOmega[i] <= maxRevOmega);
                    if (!overMaxFwd && !overMaxRev) {
                        driveTorque = engineAccel * mass * share * WheelRadius;
                    }
                }

                if (!wheelHit[i]) {
                    // AIRBORNE / UPSIDE-DOWN WHEEL: spins freely from engine torque or locks under handbrake/brake!
                    m_WheelSlipRatio[i] = 0.0f;
                    if (handbrakeLock || isBraking) {
                        m_WheelOmega[i] = glm::mix(m_WheelOmega[i], 0.0f, glm::clamp(22.0f * dt, 0.0f, 1.0f));
                    } else if (driveTorque != 0.0f) {
                        m_WheelOmega[i] += (driveTorque / (wheelInertia * 24.0f)) * dt;
                        m_WheelOmega[i] = glm::clamp(m_WheelOmega[i], maxRevOmega, maxFwdOmega);
                    } else {
                        // Natural bearing + drivetrain friction coastdown in air
                        m_WheelOmega[i] *= exp(-(isPowered ? 2.2f : 0.85f) * dt);
                    }
                    m_WheelAngle[i] += m_WheelOmega[i] * dt;
                    if (isPowered) {
                        drivenWheelSpeedSum += abs(m_WheelOmega[i] * WheelRadius);
                        drivenWheelCount++;
                    }
                    continue;
                }

                // GROUNDED WHEEL: compute contact velocity, slip ratio, road traction force & reaction torque
                const float steerRad = isFront ? -glm::radians(m_CurrentSteerAngle) : 0.0f;
                const glm::quat steerQ = glm::angleAxis(steerRad, sUp);
                const glm::vec3 wFwd   = glm::normalize(steerQ * sFwd);
                const glm::vec3 wRight = glm::normalize(steerQ * sRight);

                const glm::vec3 r = wheelHitPos[i] - carPos;
                const glm::vec3 wheelVel = linVel + glm::cross(angVel, r);
                const float vFwd = glm::dot(wheelVel, wFwd);
                const float vLat = glm::dot(wheelVel, wRight);

                // Compute desired longitudinal force from drivetrain / brakes / rolling resistance
                float fDrive = 0.0f;
                if (handbrakeLock) {
                    m_WheelOmega[i] = 0.0f; // Rear wheels physically lock on handbrake!
                    if (abs(vFwd) > 0.05f) {
                        fDrive = -glm::sign(vFwd) * std::min(14.0f * mass * 0.25f, abs(vFwd) * mass * 4.0f);
                    }
                } else if (isBraking) {
                    fDrive = engineAccel * mass * 0.25f;
                    m_WheelOmega[i] = glm::mix(m_WheelOmega[i], (vFwd / WheelRadius) * 0.85f, glm::clamp(18.0f * dt, 0.0f, 1.0f));
                } else if (isPowered && engineAccel != 0.0f) {
                    const float peakTraction = std::max(mass * 9.81f * 0.32f, wheelLoad[i] * 1.15f);
                    const float rawDrive = engineAccel * mass * share;
                    fDrive = glm::clamp(rawDrive, -peakTraction, peakTraction);
                    // Excess torque above tire traction limit creates authentic wheelspin / burnout!
                    const float excessTorque = (rawDrive - fDrive) * WheelRadius;
                    const float groundOmega = vFwd / std::max(WheelRadius, 0.1f);
                    const float targetOmega = glm::clamp(groundOmega + (excessTorque / (wheelInertia * 6.0f)) * 0.15f, maxRevOmega, maxFwdOmega);
                    m_WheelOmega[i] = glm::mix(m_WheelOmega[i], targetOmega, glm::clamp(16.0f * dt, 0.0f, 1.0f));
                } else {
                    if (abs(vFwd) > 0.05f) {
                        fDrive = -glm::sign(vFwd) * rollingResistance * mass * 0.25f;
                    }
                    m_WheelOmega[i] = vFwd / std::max(WheelRadius, 0.1f);
                }

                const float wheelLinearSpeed = m_WheelOmega[i] * WheelRadius;
                m_WheelSlipRatio[i] = glm::clamp((wheelLinearSpeed - vFwd) / std::max(abs(vFwd), 2.0f), -2.0f, 2.0f);
                m_WheelAngle[i] += m_WheelOmega[i] * dt;
                if (isPowered) {
                    drivenWheelSpeedSum += abs(wheelLinearSpeed);
                    drivenWheelCount++;
                }

                // Lateral tire grip + Combined-Slip Pacejka Friction Ellipse
                float grip = isHandbraking ? (isFront ? LateralGrip : DriftLateralGrip) : LateralGrip;
                if (!isHandbraking && !isFront && driveType == static_cast<int>(VehicleDriveType::RWD) && throttleInput > 0.5f && abs(steerInput) > 0.2f) {
                    grip *= 0.78f;
                }
                const float slipPenalty = 1.0f - 0.25f * glm::clamp(abs(m_WheelSlipRatio[i]), 0.0f, 1.0f);
                const float maxLatF = std::max(mass * 9.81f * 0.35f, wheelLoad[i] * (grip / 5.0f)) * slipPenalty;
                float fLat = glm::clamp(-vLat * grip * slipPenalty * mass * 0.22f, -maxLatF, maxLatF);

                if (enableCombinedSlipEllipse) {
                    // Pacejka combined-slip friction circle: longitudinal & lateral forces share the tire's total grip budget
                    const float maxLongF = std::max(mass * 9.81f * 0.36f, wheelLoad[i] * 1.25f);
                    const float nx = fDrive / std::max(maxLongF, 1.0f);
                    const float ny = fLat / std::max(maxLatF, 1.0f);
                    const float combinedMag = std::sqrt(nx * nx + ny * ny);
                    if (combinedMag > 1.0f) {
                        const float invMag = 1.0f / combinedMag;
                        fDrive *= invMag;
                        fLat *= invMag;
                    }
                }

                // Apply tire forces just below center of mass (crisp ~4-7 deg cornering lean while preserving real ledge tipping)
                const glm::vec3 tireForcePos = glm::vec3(wheelHitPos[i].x, carPos.y - 0.04f, wheelHitPos[i].z);
                pw->AddForceAtPosition(entityID, wFwd * fDrive + wRight * fLat, tireForcePos);
            }

            // Use driven wheel speed for RPM/audio when wheelspinning or revving upside down!
            if (drivenWheelCount > 0) {
                const float avgDrivenSpeed = drivenWheelSpeedSum / float(drivenWheelCount);
                if (avgDrivenSpeed > abs(m_CurrentSpeed)) {
                    m_CurrentSpeed = (throttleInput < 0.0f) ? -avgDrivenSpeed : avgDrivenSpeed;
                }
            }

            // Flip / Upright Recovery (press R when rolled over, or optional AutoFlipDelay)
            const bool isFlipped = (sUp.y < 0.25f && m_GroundedWheels == 0);
            if (isFlipped) {
                m_FlippedTimer += dt;
                const bool manualFlip = allowFlipRecovery && !UseExternalInput && Input::IsKeyPressed(KeyCode::R);
                const bool autoFlip = (autoFlipDelay > 0.0f && m_FlippedTimer >= autoFlipDelay);
                if (manualFlip || autoFlip) {
                    m_FlippedTimer = 0.0f;
                    tc.SetRotation(glm::angleAxis(m_YawRad, glm::vec3(0.0f, 1.0f, 0.0f)));
                    pw->Teleport(entityID, carPos + glm::vec3(0.0f, 0.85f, 0.0f), true);
                    pw->SetAngularVelocity(entityID, glm::vec3(0.0f));
                }
            } else {
                m_FlippedTimer = 0.0f;
            }

            // Aerodynamic drag & downforce
            pw->AddForce(entityID, -linVel * (AerodynamicDrag * mass) - sUp * (downforce * speedRatio * speedRatio * mass * 0.5f));

            // Mild rotational stabilization ONLY when 3+ wheels are solidly grounded (never blocks tipping/falling!)
            if (m_GroundedWheels >= 3) {
                pw->SetAngularVelocity(entityID, angVel * exp(-2.8f * dt));
            }

            // Wheel Visual Animation (individual per-wheel spin angle + real suspension travel + exact YXZ quaternion)
            for (auto& wb : m_WheelBindings) {
                if (!wb.entity || !wb.entity.HasComponent<TransformComponent>()) continue;
                auto& wt = wb.entity.GetComponent<TransformComponent>();
                const int ci = (wb.cornerIndex >= 0 && wb.cornerIndex < 4) ? wb.cornerIndex : 0;
                if (wb.cornerIndex >= 0 && wb.cornerIndex < 4) {
                    const float deltaY = glm::clamp(m_WheelVisualY[ci] - wb.restCarY, -0.22f, 0.22f);
                    const glm::vec3 targetLocalPos = wb.restLocalPos + wb.localSteerAxis * (deltaY / std::max(wb.parentUpScale, 1e-4f));
                    wt.Translation = glm::mix(wt.Translation, targetLocalPos, glm::clamp(20.0f * dt, 0.0f, 1.0f));
                }
                const float steerRad = wb.isFront ? -glm::radians(m_CurrentSteerAngle) : 0.0f;
                const glm::quat steerQ = glm::angleAxis(steerRad, wb.localSteerAxis);
                const glm::quat spinQ = wb.isDisc
                    ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                    : glm::angleAxis(m_WheelAngle[ci], wb.localSpinAxis);
                wt.SetRotation(steerQ * spinQ * wb.restLocalRot);
            }

            UpdateTransmissionAndAudio(dt);
            if (vcPtr) {
                vcPtr->CurrentSpeed = m_CurrentSpeed;
                vcPtr->EngineRPM = m_EngineRPM;
                vcPtr->CurrentGear = m_CurrentGear;
                vcPtr->GroundedWheels = m_GroundedWheels;
                vcPtr->Wheelbase = m_Wheelbase;
                vcPtr->TrackWidth = m_TrackWidth;
                vcPtr->IsDrifting = isHandbraking && abs(forwardSpeed) > 3.0f;
            }
            UpdateChaseCamera(dt, pw);
            UpdateGAS(dt, throttleInput, isBraking, isReversing, isHandbraking);
            return;
        }

        // 2. Orientation basis (+Z forward, +X right, +Y up) — ARCADE MODE
        glm::vec3 fwd = glm::vec3(sin(m_YawRad), 0.0f, cos(m_YawRad));
        glm::vec3 right = glm::vec3(cos(m_YawRad), 0.0f, -sin(m_YawRad));
        const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);

        // 3. Read REAL velocity from Jolt physics (preserves collisions, bounces, ramps, gravity)
        glm::vec3 currentVel(0.0f);
        if (has3DPhysics) {
            currentVel = pw->GetLinearVelocity(entityID);
        } else {
            currentVel = fwd * m_CurrentSpeed;
        }
        glm::vec3 horizVel(currentVel.x, 0.0f, currentVel.z);
        float forwardSpeed = glm::dot(horizVel, fwd);
        float lateralSpeed = glm::dot(horizVel, right);

        // 4. 4-Wheel Raycast Suspension (FL, FR, RL, RR — auto-calibrated from child wheel transforms)
        glm::mat4 worldMat = GetEntity().GetWorldTransform();
        glm::vec3 carPos = glm::vec3(worldMat[3]);
        const float maxRayLen = SuspensionRestLength + WheelRadius;

        m_GroundedWheels = 0;
        glm::vec3 avgGroundNormal(0.0f);
        float frontHeightAvg = 0.0f, rearHeightAvg = 0.0f;
        float leftHeightAvg = 0.0f, rightHeightAvg = 0.0f;
        int frontCount = 0, rearCount = 0, leftCount = 0, rightCount = 0;
        float totalSuspensionAccelY = 0.0f;

        if (has3DPhysics) {
            for (int i = 0; i < 4; ++i) {
                glm::vec3 mountWorld = carPos + (right * m_WheelMounts[i].x) + (worldUp * m_WheelMounts[i].y) + (fwd * m_WheelMounts[i].z);
                HitResult hit = pw->RaycastIgnoring(mountWorld, -worldUp, maxRayLen, entityID);
                if (hit.Hit && hit.Distance <= maxRayLen) {
                    m_GroundedWheels++;
                    avgGroundNormal += hit.Normal;
                    float distFromMountToCenter = std::max(0.05f, hit.Distance - WheelRadius);
                    float compression = glm::clamp(1.0f - (distFromMountToCenter / SuspensionRestLength), 0.0f, 1.0f);
                    float compVel = (compression - m_WheelCompression[i]) / dt;
                    m_WheelCompression[i] = compression;

                    // Spring-damper vertical acceleration contribution (per wheel = 1/4 of car mass)
                    float springAccel = (compression * SuspensionStiffness) + (compVel * SuspensionDamper);
                    totalSuspensionAccelY += std::max(0.0f, springAccel) * 0.25f;

                    m_WheelVisualY[i] = m_WheelMounts[i].y - distFromMountToCenter;

                    float groundY = hit.Position.y;
                    if (i < 2) { frontHeightAvg += groundY; frontCount++; }
                    else { rearHeightAvg += groundY; rearCount++; }
                    if (i % 2 == 0) { leftHeightAvg += groundY; leftCount++; }
                    else { rightHeightAvg += groundY; rightCount++; }
                } else {
                    m_WheelCompression[i] = glm::mix(m_WheelCompression[i], 0.0f, glm::clamp(10.0f * dt, 0.0f, 1.0f));
                    m_WheelVisualY[i] = glm::mix(m_WheelVisualY[i], m_WheelMounts[i].y - SuspensionRestLength, glm::clamp(10.0f * dt, 0.0f, 1.0f));
                }
            }
        } else {
            m_GroundedWheels = 4;
            avgGroundNormal = glm::vec3(0.0f, 4.0f, 0.0f);
            for (int i = 0; i < 4; ++i) m_WheelVisualY[i] = WheelRadius;
        }

        const bool isGrounded = (m_GroundedWheels > 0);
        if (isGrounded && glm::dot(avgGroundNormal, avgGroundNormal) > 0.0001f) {
            avgGroundNormal = glm::normalize(avgGroundNormal);
        } else {
            avgGroundNormal = worldUp;
        }

        // 5. Grounded-Only Engine Drive, Braking & Natural Coasting
        bool isBraking = false;
        bool isReversing = false;
        float accelAlongFwd = 0.0f;

        if (isGrounded) {
            // AAA Drivetrain torque split: RWD (rear only), FWD (front only), AWD (front/rear via DifferentialBias)
            const float frontFrac = float(frontCount) * 0.5f; // 0.0, 0.5, or 1.0
            const float rearFrac  = float(rearCount)  * 0.5f; // 0.0, 0.5, or 1.0
            float driveTraction = 0.0f;
            if (driveType == static_cast<int>(VehicleDriveType::RWD)) {
                driveTraction = rearFrac;
            } else if (driveType == static_cast<int>(VehicleDriveType::FWD)) {
                driveTraction = frontFrac;
            } else {
                // AWD split using DifferentialBias (0 = all rear, 0.5 = 50/50, 1 = all front)
                driveTraction = frontFrac * diffBias + rearFrac * (1.0f - diffBias);
            }
            const float brakeTraction = glm::clamp(0.45f + 0.55f * (float(m_GroundedWheels) / 4.0f), 0.0f, 1.0f);

            if (throttleInput > 0.0f) {
                if (forwardSpeed < -0.5f) {
                    forwardSpeed = std::min(0.0f, forwardSpeed + BrakeForce * brakeTraction * dt);
                    isBraking = true;
                } else {
                    // Realistic torque falloff as you approach top speed (powered wheels only!)
                    float speedRatio = glm::clamp(forwardSpeed / MaxSpeed, 0.0f, 1.0f);
                    float torqueCurve = 1.0f - 0.55f * speedRatio * speedRatio;
                    accelAlongFwd = Acceleration * throttleInput * torqueCurve * driveTraction;
                    forwardSpeed = std::min(MaxSpeed, forwardSpeed + accelAlongFwd * dt);
                }
            } else if (throttleInput < 0.0f) {
                if (forwardSpeed > 0.8f) {
                    accelAlongFwd = -BrakeForce * brakeTraction;
                    forwardSpeed = std::max(0.0f, forwardSpeed + accelAlongFwd * dt);
                    isBraking = true;
                } else {
                    accelAlongFwd = -(Acceleration * 0.65f) * driveTraction;
                    forwardSpeed = std::max(-ReverseSpeed, forwardSpeed + accelAlongFwd * dt);
                    isReversing = true;
                }
            } else {
                // Rolling resistance when coasting
                float rollDecel = rollingResistance * dt;
                if (forwardSpeed > 0.0f) forwardSpeed = std::max(0.0f, forwardSpeed - rollDecel);
                else if (forwardSpeed < 0.0f) forwardSpeed = std::min(0.0f, forwardSpeed + rollDecel);
            }

            if (isHandbraking) {
                float hbDecel = 10.5f * dt;
                if (forwardSpeed > 0.0f) forwardSpeed = std::max(0.0f, forwardSpeed - hbDecel);
                else if (forwardSpeed < 0.0f) forwardSpeed = std::min(0.0f, forwardSpeed + hbDecel);
            }
        } else {
            // Mid-air: NO engine boost! Pure ballistic flight with light air drag
            forwardSpeed *= exp(-AerodynamicDrag * dt);
        }

        // Light aerodynamic drag even on ground
        forwardSpeed *= exp(-AerodynamicDrag * 0.5f * dt);
        m_CurrentSpeed = forwardSpeed;

        // 6. Steering (Speed-Sensitive Ackermann + Handbrake Rear-End Kick)
        float speedRatio = glm::clamp(abs(forwardSpeed) / (MaxSpeed * 0.7f), 0.0f, 1.0f);
        float effectiveMaxSteer = glm::mix(MaxSteerAngle, MaxSteerAngle * highSpeedSteerScale, speedRatio);
        float targetSteerAngle = steerInput * effectiveMaxSteer;
        m_CurrentSteerAngle = glm::mix(m_CurrentSteerAngle, targetSteerAngle, glm::clamp(SteerSpeed * dt, 0.0f, 1.0f));

        if (isGrounded && abs(forwardSpeed) > 0.2f) {
            float driftYawBoost = isHandbraking ? driftYawBoostCfg : 1.0f;
            // Drivetrain handling character: RWD oversteers on throttle, FWD understeers slightly, AWD stays balanced
            float driveYawFactor = 1.0f;
            if (driveType == static_cast<int>(VehicleDriveType::RWD) && throttleInput > 0.1f) {
                driveYawFactor = 1.12f;
            } else if (driveType == static_cast<int>(VehicleDriveType::FWD) && throttleInput > 0.1f) {
                driveYawFactor = 0.88f;
            }
            // forwardSpeed is already signed (+forward / -reverse), so don't multiply by turnDirection again!
            float turnRate = (forwardSpeed / 3.4f) * sin(glm::radians(m_CurrentSteerAngle)) * driftYawBoost * driveYawFactor;
            // Right-handed +Y up with +Z forward: turning right (D, +steer) decreases yaw when moving forward;
            // when reversing (forwardSpeed < 0), rear swings right and nose swings left (+yaw), matching a real car.
            m_YawRad -= turnRate * dt;
            // Recompute basis after yaw update
            fwd = glm::vec3(sin(m_YawRad), 0.0f, cos(m_YawRad));
            right = glm::vec3(cos(m_YawRad), 0.0f, -sin(m_YawRad));
        }

        // 7. Tire Lateral Grip (normal = crisp carve, handbrake = authentic slide/drift; RWD slides looser under power)
        if (isGrounded) {
            float activeGrip = isHandbraking ? DriftLateralGrip : LateralGrip;
            if (!isHandbraking && driveType == static_cast<int>(VehicleDriveType::RWD) && throttleInput > 0.5f && abs(steerInput) > 0.2f) {
                activeGrip *= 0.78f;
            }
            lateralSpeed *= exp(-activeGrip * dt);
        }

        // 8. Weight Transfer + Terrain Pitch Alignment (Squat / Dive / Roll)
        float targetPitch = 0.0f;
        float targetRoll = 0.0f;
        if (isGrounded) {
            // Slope pitch from front vs rear wheel contact heights (uses auto-detected m_Wheelbase)
            if (frontCount > 0 && rearCount > 0) {
                float fY = frontHeightAvg / float(frontCount);
                float rY = rearHeightAvg / float(rearCount);
                targetPitch -= atan2(fY - rY, m_Wheelbase); // negative X tilts nose UP in +Z forward
            }
            // Acceleration squat / braking dive (authentic drivetrain weight-transfer character!)
            float squatFactor = 1.0f;
            if (accelAlongFwd > 0.0f) {
                if (driveType == static_cast<int>(VehicleDriveType::RWD)) squatFactor = 1.25f;
                else if (driveType == static_cast<int>(VehicleDriveType::FWD)) squatFactor = 0.45f;
                else squatFactor = 0.75f;
            }
            targetPitch -= glm::clamp(accelAlongFwd * squatDiveScale * squatFactor, -0.06f, 0.06f);

            // Cornering body roll + terrain banking (uses auto-detected m_TrackWidth)
            if (leftCount > 0 && rightCount > 0) {
                float lY = leftHeightAvg / float(leftCount);
                float rY = rightHeightAvg / float(rightCount);
                targetRoll += atan2(lY - rY, m_TrackWidth);
            }
            targetRoll += steerInput * speedRatio * glm::radians(isHandbraking ? (maxBodyRollDeg * 1.6f) : maxBodyRollDeg);
        } else {
            // Smoothly level toward velocity arc when airborne (no frozen ramp angle!)
            float velHoriz = std::max(4.0f, abs(forwardSpeed));
            targetPitch = glm::clamp(-atan2(currentVel.y, velHoriz) * 0.65f, -0.42f, 0.42f);
            targetRoll = 0.0f;
        }
        m_VisualPitch = glm::mix(m_VisualPitch, targetPitch, glm::clamp(7.0f * dt, 0.0f, 1.0f));
        m_VisualRoll  = glm::mix(m_VisualRoll,  targetRoll,  glm::clamp(7.0f * dt, 0.0f, 1.0f));

        GetRotation() = glm::vec3(m_VisualPitch, m_YawRad, m_VisualRoll);

        // 9. Apply Real Velocity, Suspension Spring & Crisp Gravity to Physics Body
        if (has3DPhysics) {
            glm::vec3 newVel = fwd * forwardSpeed + right * lateralSpeed;
            float newVelY = currentVel.y;
            if (isGrounded) {
                // Only add gentle upward suspension support when settling/falling (never rocket upward!)
                if (newVelY < 0.25f) {
                    newVelY += std::min(totalSuspensionAccelY, 14.0f) * dt;
                }
                // Follow upward ramp slope smoothly (capped so high-speed ramps feel punchy, not moon-launch)
                if (frontCount > 0 && rearCount > 0 && forwardSpeed > 1.0f) {
                    float fY = frontHeightAvg / float(frontCount);
                    float rY = rearHeightAvg / float(rearCount);
                    float slopeDyDx = (fY - rY) / m_Wheelbase;
                    if (slopeDyDx > 0.03f && slopeDyDx < 0.6f) {
                        float rampVelY = std::min(forwardSpeed * slopeDyDx, maxRampLaunchSpeed);
                        newVelY = std::max(newVelY, rampVelY);
                    }
                }
                // Aerodynamic downforce keeps hypercars planted at high speed
                if (downforce > 0.0f) {
                    newVelY -= downforce * (speedRatio * speedRatio) * dt;
                }
                newVel.y = newVelY;
                pw->SetLinearVelocity(entityID, newVel);
                pw->SetAngularVelocity(entityID, glm::vec3(0.0f));
            } else {
                // Mid-air: apply snappy real gravity (don't freeze Jolt's substep or float in the sky!)
                newVel.y = currentVel.y - airGravity * dt;
                pw->SetLinearVelocity(entityID, newVel);
                pw->SetAngularVelocity(entityID, glm::vec3(0.0f));
            }
        } else {
            GetTranslation() += (fwd * forwardSpeed + right * lateralSpeed) * dt;
        }

        // 10. Wheel Visual Animation (Suspension Travel + Steering + Spin)
        m_WheelRotationAngle += (forwardSpeed / WheelRadius) * dt;
        for (auto& wb : m_WheelBindings) {
            if (!wb.entity || !wb.entity.HasComponent<TransformComponent>()) continue;
            auto& wt = wb.entity.GetComponent<TransformComponent>();

            if (wb.cornerIndex >= 0 && wb.cornerIndex < 4) {
                // Keep tires planted on the road even when chassis squats, dives, or rolls!
                float compensatedY = m_WheelVisualY[wb.cornerIndex];
                if (isGrounded) {
                    compensatedY += m_WheelMounts[wb.cornerIndex].z * sin(m_VisualPitch)
                                  - m_WheelMounts[wb.cornerIndex].x * sin(m_VisualRoll);
                }
                const float deltaY = glm::clamp(compensatedY - wb.restCarY, -0.22f, 0.22f);
                const glm::vec3 targetLocalPos = wb.restLocalPos + wb.localSteerAxis * (deltaY / std::max(wb.parentUpScale, 1e-4f));
                wt.Translation = glm::mix(wt.Translation, targetLocalPos, glm::clamp(20.0f * dt, 0.0f, 1.0f));
            }

            const float steerRad = wb.isFront ? -glm::radians(m_CurrentSteerAngle) : 0.0f;
            const glm::quat steerQ = glm::angleAxis(steerRad, wb.localSteerAxis);
            const glm::quat spinQ = wb.isDisc
                ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                : glm::angleAxis(m_WheelRotationAngle, wb.localSpinAxis);
            wt.SetRotation(steerQ * spinQ * wb.restLocalRot);
        }

        // 11. Transmission, RPM, and Engine Audio
        UpdateTransmissionAndAudio(dt);

        // Write live read-only telemetry back to VehicleComponent
        if (vcPtr) {
            vcPtr->CurrentSpeed = m_CurrentSpeed;
            vcPtr->EngineRPM = m_EngineRPM;
            vcPtr->CurrentGear = m_CurrentGear;
            vcPtr->GroundedWheels = m_GroundedWheels;
            vcPtr->Wheelbase = m_Wheelbase;
            vcPtr->TrackWidth = m_TrackWidth;
            vcPtr->IsDrifting = isHandbraking && isGrounded && abs(lateralSpeed) > 1.5f;
        }
        (void)numGears;
        (void)idleRPM;
        (void)redlineRPM;

        // 12. GAS State & Attributes
        UpdateGAS(dt, throttleInput, isBraking, isReversing, isHandbraking);

        // 13. World-Space Chase Camera Follow (skip for AI/external-driven vehicles so they don't steal player camera)
        if (!UseExternalInput) {
            UpdateChaseCamera(dt, pw);
        }

        // 14. Virtual Hooks
        OnVehicleThrottle(throttleInput);
        OnVehicleSteer(steerInput);
        OnVehicleBrake(isBraking ? 1.0f : 0.0f);
        OnCustomPhysicsMode(dt);
    }

    void VehicleRigScript::UpdateTransmissionAndAudio(float deltaTime) {
        const float dt = std::max(deltaTime, 1e-4f);
        float absSpeed = abs(m_CurrentSpeed);

        int numGears = 6;
        float idleRPM = 850.0f;
        float redlineRPM = 7200.0f;
        float shiftDurationCfg = 0.16f;
        bool enableDoppler = true;
        float dopplerStrength = 0.85f;
        if (HasComponent<VehicleComponent>()) {
            const auto& vc = GetComponent<VehicleComponent>();
            numGears = std::clamp(vc.NumGears, 2, 8);
            idleRPM = vc.IdleRPM;
            redlineRPM = std::max(idleRPM + 500.0f, vc.RedlineRPM);
            shiftDurationCfg = glm::clamp(vc.ShiftDuration, 0.0f, 0.45f);
            enableDoppler = vc.EnableDopplerAudio;
            dopplerStrength = glm::clamp(vc.DopplerStrength, 0.0f, 1.5f);
        }

        // Progressive Multi-Gear Automatic Transmission (1..NumGears)
        const float speedNorm = glm::clamp(absSpeed / std::max(MaxSpeed, 1.0f), 0.0f, 1.0f);
        int nextGear = std::clamp(1 + static_cast<int>(speedNorm * static_cast<float>(numGears)), 1, numGears);
        const float gearStep = std::max(MaxSpeed, 1.0f) / static_cast<float>(numGears);
        const float gearMinSpeed = static_cast<float>(nextGear - 1) * gearStep * 0.85f;
        const float gearMaxSpeed = static_cast<float>(nextGear) * gearStep;

        if (nextGear != m_CurrentGear) {
            const bool isUpshift = (nextGear > m_CurrentGear);
            m_CurrentGear = nextGear;
            if (isUpshift && absSpeed > 4.0f) {
                m_ShiftTimer = shiftDurationCfg;
                m_ClutchKickTimer = 0.22f;
            } else if (!isUpshift && absSpeed > 8.0f) {
                m_ExhaustPopTimer = 0.22f; // Downshift rev-match bark
            }
            OnGearShift(nextGear);
        }

        // RPM simulation with shift drop & redline bounce
        float gearProgress = glm::clamp((absSpeed - gearMinSpeed) / std::max(1.0f, gearMaxSpeed - gearMinSpeed), 0.0f, 1.0f);
        float targetRPM = idleRPM + gearProgress * (redlineRPM - idleRPM);
        if (m_ShiftTimer > 0.0f) {
            targetRPM *= 0.82f; // Authentic RPM dip during clutch disengagement
        }
        m_EngineRPM = glm::mix(m_EngineRPM, targetRPM, glm::clamp(10.0f * dt, 0.0f, 1.0f));

        // ── 3D Doppler Shift + Tunnel AudioReverbZoneComponent Detection ──────
        float dopplerPitch = 1.0f;
        float reverbVolumeBoost = 0.0f;
        float reverbPitchWarmth = 1.0f;
        if (Scene* sc = GetScene()) {
            auto& reg = sc->GetRegistry();
            const glm::mat4 carWorld = sc->GetWorldTransform(GetEntity().GetHandle());
            const glm::vec3 carPos = glm::vec3(carWorld[3]);

            // 1. Check AudioReverbZoneComponent volumes (Tunnels / Bridges / Garages)
            float targetReverb = 0.0f;
            float bestBoost = 0.0f;
            float bestWarmth = 1.0f;
            auto reverbView = reg.view<TransformComponent, AudioReverbZoneComponent>();
            for (auto rzEnt : reverbView) {
                const auto& rz = reverbView.get<AudioReverbZoneComponent>(rzEnt);
                if (!rz.Enabled) continue;
                const glm::mat4 zoneWorld = sc->GetWorldTransform(rzEnt);
                const glm::vec3 localP = glm::vec3(glm::inverse(zoneWorld) * glm::vec4(carPos, 1.0f));
                if (std::abs(localP.x) <= rz.BoxExtent.x &&
                    std::abs(localP.y) <= rz.BoxExtent.y &&
                    std::abs(localP.z) <= rz.BoxExtent.z) {
                    if (rz.ReverbGain > targetReverb) {
                        targetReverb = glm::clamp(rz.ReverbGain, 0.0f, 1.0f);
                        bestBoost = rz.VolumeBoost;
                        bestWarmth = rz.PitchWarmth;
                    }
                }
            }
            m_TunnelReverbFactor = glm::mix(m_TunnelReverbFactor, targetReverb, glm::clamp(6.0f * dt, 0.0f, 1.0f));
            reverbVolumeBoost = m_TunnelReverbFactor * bestBoost;
            reverbPitchWarmth = glm::mix(1.0f, bestWarmth, m_TunnelReverbFactor);

            // 2. Real 3D Doppler pitch shift against the primary camera listener
            if (enableDoppler && dopplerStrength > 0.001f) {
                glm::vec3 listenerPos = carPos;
                bool foundListener = false;
                auto camView = reg.view<TransformComponent, CameraComponent>();
                for (auto cEnt : camView) {
                    if (camView.get<CameraComponent>(cEnt).Primary) {
                        listenerPos = glm::vec3(sc->GetWorldTransform(cEnt)[3]);
                        foundListener = true;
                        break;
                    }
                }
                if (foundListener) {
                    if (m_HasPrevDopplerPos) {
                        const glm::vec3 carVel = (carPos - m_PrevCarPos) / dt;
                        const glm::vec3 listenerVel = (listenerPos - m_PrevListenerPos) / dt;
                        const glm::vec3 toListener = listenerPos - carPos;
                        const float dist = glm::length(toListener);
                        if (dist > 1.2f) {
                            const glm::vec3 dir = toListener / dist;
                            const float relRadialVel = glm::dot(listenerVel - carVel, dir); // positive = moving apart
                            constexpr float kSpeedOfSound = 343.0f;
                            dopplerPitch = glm::clamp(kSpeedOfSound / std::max(120.0f, kSpeedOfSound + relRadialVel * dopplerStrength), 0.72f, 1.38f);
                        }
                    }
                    m_PrevCarPos = carPos;
                    m_PrevListenerPos = listenerPos;
                    m_HasPrevDopplerPos = true;
                }
            }
        }

        // Engine Audio Multi-Band Pitch, Shift Dip, Exhaust Pop, Doppler & Tunnel Reverb
        if (HasComponent<AudioSourceComponent>()) {
            auto& asc = GetComponent<AudioSourceComponent>();
            if (asc.SoundPath.empty()) {
                asc.SoundPath = "EngineContent/Sounds/Engine_Loop.wav";
            }
            asc.IsLooping = true;
            if (!asc.IsPlaying) {
                asc.IsPlaying = true;
            }
            const float rpmNorm = glm::clamp((m_EngineRPM - idleRPM) / std::max(redlineRPM - idleRPM, 500.0f), 0.0f, 1.0f);
            // Multi-band response curve (rich idle growl -> punchy mid -> aggressive redline)
            const float bandPitch = (rpmNorm < 0.45f)
                ? glm::mix(0.62f, 1.12f, rpmNorm / 0.45f)
                : glm::mix(1.12f, 1.95f, (rpmNorm - 0.45f) / 0.55f);
            const float popCrackle = (m_ExhaustPopTimer > 0.0f) ? (0.08f * std::sin(m_ExhaustPopTimer * 95.0f)) : 0.0f;
            asc.Pitch = glm::clamp((bandPitch + popCrackle) * dopplerPitch * reverbPitchWarmth, 0.45f, 2.35f);
            const float shiftVolDip = (m_ShiftTimer > 0.0f) ? 0.78f : 1.0f;
            const float baseVol = (0.58f + rpmNorm * 0.32f + (m_ExhaustPopTimer > 0.0f ? 0.12f : 0.0f)) * shiftVolDip;
            asc.Volume = glm::clamp(baseVol * (1.0f + reverbVolumeBoost), 0.45f, 1.35f);
        }

        // Dynamic Tire Screech Audio (modulates optional child entity 'TireScreech_Audio' from live slip/drift + tunnel reverb)
        if (HasComponent<RelationshipComponent>() && GetScene()) {
            auto& reg = GetScene()->GetRegistry();
            float maxSlip = 0.0f;
            const bool anyGrounded = (m_GroundedWheels > 0);
            for (int i = 0; i < 4; ++i) {
                if (m_WheelCompression[i] > 0.0f) {
                    maxSlip = std::max(maxSlip, std::abs(m_WheelSlipRatio[i]));
                }
            }
            const bool isDriftingNow = HasComponent<VehicleComponent>() && GetComponent<VehicleComponent>().IsDrifting;
            float screechTarget = 0.0f;
            if (anyGrounded && absSpeed > 2.0f) {
                if (isDriftingNow) {
                    screechTarget = glm::clamp(0.45f + (absSpeed / std::max(MaxSpeed, 1.0f)) * 0.45f, 0.0f, 0.90f);
                } else if (maxSlip > 0.35f) {
                    screechTarget = glm::clamp((maxSlip - 0.35f) * 0.85f, 0.0f, 0.85f);
                }
            }
            screechTarget *= (1.0f + reverbVolumeBoost * 0.85f);
            entt::entity cur = GetComponent<RelationshipComponent>().FirstChild;
            while (cur != entt::null && reg.valid(cur)) {
                if (reg.all_of<TagComponent, AudioSourceComponent>(cur) &&
                    reg.get<TagComponent>(cur).Tag == "TireScreech_Audio") {
                    auto& sAsc = reg.get<AudioSourceComponent>(cur);
                    if (sAsc.SoundPath.empty()) sAsc.SoundPath = "EngineContent/Sounds/Tire_Screech.wav";
                    sAsc.IsLooping = true;
                    sAsc.IsPlaying = true;
                    sAsc.Volume = glm::mix(sAsc.Volume, screechTarget, glm::clamp(12.0f * dt, 0.0f, 1.0f));
                    sAsc.Pitch = glm::clamp((0.85f + (absSpeed / std::max(MaxSpeed, 1.0f)) * 0.45f + maxSlip * 0.12f) * dopplerPitch * reverbPitchWarmth, 0.75f, 1.65f);
                    break;
                }
                cur = reg.all_of<RelationshipComponent>(cur) ? reg.get<RelationshipComponent>(cur).NextSibling : entt::null;
            }
        }

        // ── Continuous Dynamic Ribbon Skidmarks (2 meshes) & GPU Smoke Particles (1 emitter) ──
        if (Scene* sc = GetScene()) {
            auto& reg = sc->GetRegistry();
            bool enableSkids = true;
            bool enableSmoke = true;
            float slipThresh = 0.35f;
            int maxRibbonPoints = 96;
            std::string skidTexPath = "content/textures/t_skidmark.png";
            bool isDriftingNow = false;
            if (HasComponent<VehicleComponent>()) {
                const auto& vc = GetComponent<VehicleComponent>();
                enableSkids = vc.EnableSkidmarks;
                enableSmoke = vc.EnableDriftSmoke;
                slipThresh = std::max(0.1f, vc.SkidmarkSlipThreshold);
                maxRibbonPoints = std::clamp(vc.MaxSkidmarkDecals * 2, 24, 256);
                if (!vc.SkidmarkTexturePath.empty()) skidTexPath = vc.SkidmarkTexturePath;
                isDriftingNow = vc.IsDrifting;
            }

            const glm::mat4 carWorld = sc->GetWorldTransform(GetEntity().GetHandle());
            const glm::vec3 carPos = glm::vec3(carWorld[3]);
            const glm::vec3 carRight = glm::normalize(glm::vec3(carWorld[0]));
            const glm::vec3 carUp = glm::normalize(glm::vec3(carWorld[1]));
            const glm::vec3 carFwd = glm::normalize(glm::vec3(carWorld[2]));

            m_SkidmarkCooldown = std::max(0.0f, m_SkidmarkCooldown - dt);

            // 1. Continuous Dynamic Ribbon Skidmarks (RL = slot 0, RR = slot 1 — only 2 entities total!)
            if (enableSkids) {
                constexpr float kHalfTireWidth = 0.145f;
                for (int slot = 0; slot < 2; ++slot) {
                    const int w = 2 + slot; // 2=RL, 3=RR
                    const bool wheelGrounded = (m_WheelCompression[w] > 0.0f);
                    const bool wheelSkidding = wheelGrounded && absSpeed > 2.5f &&
                                               (isDriftingNow || std::abs(m_WheelSlipRatio[w]) > slipThresh);

                    if (!wheelSkidding) {
                        m_WasWheelSkidding[slot] = false;
                        continue;
                    }

                    const glm::vec3 contactPos = glm::vec3(carWorld * glm::vec4(m_WheelMounts[w], 1.0f));
                    const glm::vec3 groundPt = { contactPos.x, std::max(0.025f, carPos.y - 0.02f), contactPos.z };

                    auto& pts = m_SkidRibbonPoints[slot];
                    const bool needNewSample = !m_WasWheelSkidding[slot] || pts.empty() ||
                        glm::length(groundPt - 0.5f * (pts.back().Left + pts.back().Right)) >= 0.45f;

                    if (needNewSample) {
                        RibbonSample sample;
                        sample.Left = groundPt - carRight * kHalfTireWidth;
                        sample.Right = groundPt + carRight * kHalfTireWidth;
                        sample.Alpha = 0.85f;
                        sample.BreakStrip = !m_WasWheelSkidding[slot];
                        pts.push_back(sample);
                        if (static_cast<int>(pts.size()) > maxRibbonPoints) {
                            pts.erase(pts.begin());
                            if (!pts.empty()) pts.front().BreakStrip = true;
                        }
                        m_WasWheelSkidding[slot] = true;

                        // Lazily create the persistent ribbon entity once (zero Outliner spam!)
                        if (m_SkidRibbonEntity[slot] == entt::null || !reg.valid(m_SkidRibbonEntity[slot])) {
                            Entity re = sc->CreateEntity(slot == 0 ? "Skidmark_Ribbon_L" : "Skidmark_Ribbon_R");
                            auto& mrc = re.AddComponent<MeshRendererComponent>();
                            auto mesh = CreateRef<Mesh>(std::vector<Vertex>{}, std::vector<uint32_t>{});
                            mesh->Handle = AssetHandle();
                            AssetManager::AddAssetToCache(mesh->Handle, mesh);
                            mrc.MeshData = mesh->Handle;

                            auto mat = CreateRef<MaterialAsset>();
                            mat->Handle = AssetHandle();
                            mat->Properties.BlendMode = EBlendMode::Translucent;
                            mat->Properties.TwoSided = true;
                            mat->Properties.CastRayTracedShadows = false;
                            mat->SetColor("BaseColor", { 0.04f, 0.04f, 0.045f, 0.74f });
                            mat->SetScalar("Roughness", 0.88f);
                            mat->SetScalar("Metallic", 0.0f);
                            if (!skidTexPath.empty()) {
                                AssetHandle texH = AssetManager::ImportAsset(skidTexPath);
                                if (texH != 0) mat->SetTexture("AlbedoMap", texH);
                            }
                            AssetManager::AddAssetToCache(mat->Handle, mat);
                            mrc.Material = mat->Handle;
                            m_SkidRibbonEntity[slot] = re.GetHandle();
                        }

                        // Rebuild continuous quad-strip vertex/index buffers and mark GPU cache dirty
                        if (pts.size() >= 2 && reg.all_of<MeshRendererComponent>(m_SkidRibbonEntity[slot])) {
                            auto& mrc = reg.get<MeshRendererComponent>(m_SkidRibbonEntity[slot]);
                            if (auto mesh = AssetManager::GetMesh(mrc.MeshData)) {
                                std::vector<Vertex> verts;
                                std::vector<uint32_t> indices;
                                verts.reserve(pts.size() * 2);
                                indices.reserve(pts.size() * 6);

                                float vCoord = 0.0f;
                                for (size_t i = 0; i < pts.size(); ++i) {
                                    if (i > 0 && !pts[i].BreakStrip) {
                                        vCoord += glm::length(pts[i].Left - pts[i - 1].Left) * 0.5f;
                                    }
                                    Vertex vL{};
                                    vL.Position = pts[i].Left;
                                    vL.Normal = { 0.0f, 1.0f, 0.0f };
                                    vL.TexCoord = { 0.0f, vCoord };
                                    vL.Tangent = carRight;
                                    vL.Bitangent = carFwd;

                                    Vertex vR{};
                                    vR.Position = pts[i].Right;
                                    vR.Normal = { 0.0f, 1.0f, 0.0f };
                                    vR.TexCoord = { 1.0f, vCoord };
                                    vR.Tangent = carRight;
                                    vR.Bitangent = carFwd;

                                    verts.push_back(vL);
                                    verts.push_back(vR);

                                    if (i > 0 && !pts[i].BreakStrip) {
                                        const uint32_t base = static_cast<uint32_t>((i - 1) * 2);
                                        indices.push_back(base + 0);
                                        indices.push_back(base + 2);
                                        indices.push_back(base + 1);
                                        indices.push_back(base + 1);
                                        indices.push_back(base + 2);
                                        indices.push_back(base + 3);
                                    }
                                }

                                if (!indices.empty()) {
                                    mesh->SetData(verts, indices);
                                    AssetManager::MarkHandleDirty(mesh->Handle);
                                }
                            }
                        }
                    }
                }
            }

            // 2. Single GPU Particle Emitter for Tire Drift Smoke (zero sphere-puff entity spam!)
            if (enableSmoke) {
                const bool rearGrounded = (m_WheelCompression[2] > 0.0f || m_WheelCompression[3] > 0.0f);
                const float rearSlip = std::max(std::abs(m_WheelSlipRatio[2]), std::abs(m_WheelSlipRatio[3]));
                const bool smoking = rearGrounded && absSpeed > 2.5f && (isDriftingNow || rearSlip > slipThresh);

                if (smoking && (m_DriftSmokeEmitterEntity == entt::null || !reg.valid(m_DriftSmokeEmitterEntity))) {
                    Entity pe = sc->CreateEntity("DriftSmoke_GPU");
                    auto& emitter = pe.AddComponent<ParticleEmitterComponent>();
                    emitter.Type = GPUParticleType::Smoke;
                    emitter.MaxParticles = 256;
                    emitter.SpawnRate = 0.0f;
                    emitter.Lifetime = 1.15f;
                    emitter.Size = 0.52f;
                    emitter.InitialSpeed = 2.4f;
                    emitter.Spread = 1.1f;
                    emitter.Gravity = { 0.0f, 1.35f, 0.0f }; // Soft warm tire smoke rises gently
                    emitter.EnableDepthCollision = false;
                    emitter.Active = true;
                    emitter.ColorStart = { 0.82f, 0.84f, 0.88f, 0.48f };
                    emitter.ColorEnd = { 0.90f, 0.92f, 0.95f, 0.0f };
                    m_DriftSmokeEmitterEntity = pe.GetHandle();
                }

                if (m_DriftSmokeEmitterEntity != entt::null && reg.valid(m_DriftSmokeEmitterEntity) &&
                    reg.all_of<TransformComponent, ParticleEmitterComponent>(m_DriftSmokeEmitterEntity)) {
                    const glm::vec3 rearMidLocal = 0.5f * (m_WheelMounts[2] + m_WheelMounts[3]);
                    const glm::vec3 rearMidWorld = glm::vec3(carWorld * glm::vec4(rearMidLocal, 1.0f));
                    auto& pt = reg.get<TransformComponent>(m_DriftSmokeEmitterEntity);
                    pt.Translation = rearMidWorld + carUp * 0.12f - carFwd * 0.35f;

                    auto& emitter = reg.get<ParticleEmitterComponent>(m_DriftSmokeEmitterEntity);
                    const float targetRate = smoking
                        ? glm::clamp(45.0f + rearSlip * 65.0f + (isDriftingNow ? 35.0f : 0.0f), 35.0f, 140.0f)
                        : 0.0f;
                    emitter.SpawnRate = glm::mix(emitter.SpawnRate, targetRate, glm::clamp(14.0f * dt, 0.0f, 1.0f));
                    emitter.Active = (emitter.SpawnRate > 0.5f);
                }
            }
        }
    }

    void VehicleRigScript::UpdateGAS(float deltaTime, float throttle, bool isBraking, bool isReversing, bool isHandbraking) {
        if (HasComponent<AttributeSetComponent>()) {
            auto& attrs = GetComponent<AttributeSetComponent>();
            attrs.SetBaseValue("Speed", abs(m_CurrentSpeed) * 3.6f); // km/h
            attrs.SetBaseValue("EngineRPM", m_EngineRPM);
            attrs.SetBaseValue("Gear", (float)m_CurrentGear);

            // Fuel slow consumption
            float fuel = attrs.GetCurrentValue("Fuel");
            if (fuel > 0.0f && abs(throttle) > 0.01f) {
                fuel = std::max(0.0f, fuel - 0.2f * deltaTime);
                attrs.SetBaseValue("Fuel", fuel);
            }
        }

        if (HasComponent<GameplayTagComponent>()) {
            auto& tags = GetComponent<GameplayTagComponent>();
            if (abs(m_CurrentSpeed) < 0.1f && throttle == 0.0f) {
                tags.AddTag("Vehicle.Idling");
                tags.RemoveTag("Vehicle.Accelerating");
                tags.RemoveTag("Vehicle.Braking");
                tags.RemoveTag("Vehicle.Reversing");
                tags.RemoveTag("Vehicle.Drifting");
            } else {
                tags.RemoveTag("Vehicle.Idling");
                if (throttle > 0.0f) tags.AddTag("Vehicle.Accelerating");
                else tags.RemoveTag("Vehicle.Accelerating");

                if (isBraking) tags.AddTag("Vehicle.Braking");
                else tags.RemoveTag("Vehicle.Braking");

                if (isReversing) tags.AddTag("Vehicle.Reversing");
                else tags.RemoveTag("Vehicle.Reversing");

                if (isHandbraking) tags.AddTag("Vehicle.Drifting");
                else tags.RemoveTag("Vehicle.Drifting");
            }
        }
    }

    void VehicleRigScript::UpdateChaseCamera(float deltaTime, PhysicsWorld* pw) {
        Entity camEnt = FindOrCacheCamera();
        if (!camEnt || !camEnt.HasComponent<TransformComponent>()) return;

        // Keep the chase camera detached in world space during Play so it never inherits
        // chassis roll/pitch/flip from Jolt collisions or ramps.
        if (camEnt.GetParent().IsValid()) {
            camEnt.Unparent();
        }

        // Extract yaw reliably from world forward (+Z) instead of raw Euler
        glm::mat4 worldMat = GetEntity().GetWorldTransform();
        glm::vec3 vehPos = glm::vec3(worldMat[3]);
        glm::vec3 worldFwd = glm::vec3(worldMat[2]); // +Z column
        worldFwd.y = 0.0f;
        float vehYaw = (glm::dot(worldFwd, worldFwd) > 0.0001f)
            ? atan2(worldFwd.x, worldFwd.z)
            : GetRotation().y;

        // Honor CameraSpringArmComponent values from Details Panel when attached (zero ignored UI!)
        float chaseDist = std::max(CameraDistance, 7.5f);
        float camHeight = 2.5f;
        float camLag = std::max(CameraLagSpeed, 12.0f);
        float mouseSens = 0.18f;
        float minPitchDeg = -15.0f;
        float maxPitchDeg = 55.0f;
        if (HasComponent<CameraSpringArmComponent>()) {
            const auto& arm = GetComponent<CameraSpringArmComponent>();
            if (arm.TargetArmLength > 1.5f) chaseDist = arm.TargetArmLength;
            if (arm.SocketOffset.y > 0.5f) camHeight = arm.SocketOffset.y;
            if (arm.CameraLagSpeed > 0.5f) camLag = arm.CameraLagSpeed;
            if (arm.MouseSensitivity > 0.01f) mouseSens = arm.MouseSensitivity;
            minPitchDeg = glm::clamp(arm.MinPitch, -30.0f, 0.0f);
            maxPitchDeg = glm::clamp(arm.MaxPitch, 10.0f, 80.0f);
        }

        // Forza-style Free-Orbit (Right Mouse Button drag) + Auto-Recenter when driving
        bool isOrbiting = Input::IsMouseButtonPressed(KeyCode::RightMouseButton);
        if (isOrbiting) {
            glm::vec2 curMouse = Input::GetMousePosition();
            if (m_WasOrbiting) {
                glm::vec2 delta = curMouse - m_LastMousePos;
                if (glm::length(delta) > 0.1f) {
                    m_OrbitYawOffset -= glm::radians(delta.x * mouseSens);
                    m_OrbitPitchOffset = glm::clamp(
                        m_OrbitPitchOffset + glm::radians(delta.y * mouseSens),
                        glm::radians(minPitchDeg),
                        glm::radians(maxPitchDeg)
                    );
                    m_TimeSinceOrbitInput = 0.0f;
                }
            }
            m_LastMousePos = curMouse;
            m_WasOrbiting = true;
        } else {
            m_WasOrbiting = false;
            m_TimeSinceOrbitInput += deltaTime;
        }

        // When moving/accelerating and user released orbit, smoothly spring back behind the car
        if (!isOrbiting && m_TimeSinceOrbitInput >= CameraAutoRecenterDelay && abs(m_CurrentSpeed) > 1.5f) {
            float speedScale = glm::clamp(abs(m_CurrentSpeed) / std::max(MaxSpeed * 0.4f, 1.0f), 0.35f, 1.5f);
            float recenterFactor = 1.0f - exp(-CameraAutoRecenterSpeed * speedScale * deltaTime);
            m_OrbitYawOffset = glm::mix(m_OrbitYawOffset, 0.0f, glm::clamp(recenterFactor, 0.0f, 1.0f));
            m_OrbitPitchOffset = glm::mix(m_OrbitPitchOffset, 0.0f, glm::clamp(recenterFactor, 0.0f, 1.0f));
        }

        // Smooth camera follow yaw + free-orbit offset
        float diff = glm::mod(vehYaw - m_CameraYaw + glm::pi<float>(), glm::two_pi<float>()) - glm::pi<float>();
        m_CameraYaw += diff * glm::clamp(CameraLagSpeed * deltaTime, 0.0f, 1.0f);
        float finalCamYaw = m_CameraYaw + m_OrbitYawOffset;

        glm::vec3 smoothFwd = glm::vec3(sin(finalCamYaw), 0.0f, cos(finalCamYaw));
        glm::vec3 socketOrigin = vehPos + glm::vec3(0.0f, 2.2f, 0.0f);
        float pitchElev = sin(m_OrbitPitchOffset) * chaseDist;
        float horizDist = std::max(2.0f, cos(m_OrbitPitchOffset) * chaseDist);
        glm::vec3 desiredPos = vehPos - smoothFwd * horizDist + glm::vec3(0.0f, camHeight + pitchElev, 0.0f);

        if (pw && pw->Get3D() != nullptr) {
            glm::vec3 rayVec = desiredPos - socketOrigin;
            float rayLen = glm::length(rayVec);
            if (rayLen > 0.1f) {
                HitResult hit = pw->Raycast(socketOrigin, rayVec / rayLen, rayLen);
                bool isSelfOrChild = false;
                if (hit.Hit) {
                    uint32_t hitID = hit.EntityID;
                    if (hitID == (uint32_t)GetEntity().GetHandle()) {
                        isSelfOrChild = true;
                    } else if (GetEntity().HasComponent<RelationshipComponent>()) {
                        entt::entity cur = GetEntity().GetComponent<RelationshipComponent>().FirstChild;
                        while (cur != entt::null && GetScene()->GetRegistry().valid(cur)) {
                            if (hitID == (uint32_t)cur) { isSelfOrChild = true; break; }
                            if (GetScene()->GetRegistry().all_of<RelationshipComponent>(cur))
                                cur = GetScene()->GetRegistry().get<RelationshipComponent>(cur).NextSibling;
                            else break;
                        }
                    }
                }
                if (hit.Hit && !isSelfOrChild) {
                    desiredPos = socketOrigin + (rayVec / rayLen) * glm::clamp(hit.Distance - 0.3f, 1.5f, rayLen);
                }
            }
        }

        // Never dip below road level relative to car
        desiredPos.y = std::max(desiredPos.y, vehPos.y + 1.8f);

        if (!m_ArmInitialized) {
            m_CurrentArmPos = desiredPos;
            m_ArmInitialized = true;
        } else {
            float lagFactor = 1.0f - exp(-camLag * deltaTime);
            m_CurrentArmPos = glm::mix(m_CurrentArmPos, desiredPos, glm::clamp(lagFactor, 0.0f, 1.0f));
        }

        // Look ahead down the road when aligned; focus on the car when free-orbiting
        float orbitBlend = glm::clamp(abs(m_OrbitYawOffset) / 0.35f, 0.0f, 1.0f);
        glm::vec3 lookTarget = vehPos + smoothFwd * glm::mix(10.0f, 0.0f, orbitBlend) + glm::vec3(0.0f, 1.35f, 0.0f);
        glm::vec3 lookDir = lookTarget - m_CurrentArmPos;
        glm::quat worldCamRot = (glm::dot(lookDir, lookDir) > 0.0001f)
            ? glm::quatLookAt(glm::normalize(lookDir), glm::vec3(0.0f, 1.0f, 0.0f))
            : glm::quatLookAt(smoothFwd, glm::vec3(0.0f, 1.0f, 0.0f));

        camEnt.SetWorldTransform(m_CurrentArmPos, worldCamRot);

        // Speed-reactive dynamic FOV (60° idle -> 76° top speed for crisp sense of speed)
        if (camEnt.HasComponent<CameraComponent>()) {
            auto& cam = camEnt.GetComponent<CameraComponent>();
            float speedRatio = glm::clamp(abs(m_CurrentSpeed) / std::max(MaxSpeed, 1.0f), 0.0f, 1.0f);
            float targetFov = glm::radians(glm::mix(CameraBaseFOVDeg, CameraMaxSpeedFOVDeg, speedRatio * speedRatio));
            cam.PerspFOV = glm::mix(cam.PerspFOV, targetFov, glm::clamp(6.0f * deltaTime, 0.0f, 1.0f));
        }
    }

}
