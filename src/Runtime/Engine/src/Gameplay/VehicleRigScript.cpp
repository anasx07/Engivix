#include "Engivix/Gameplay/VehicleRigScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/Scene.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>

namespace Engivix {

    REGISTER_SCRIPT(VehicleRigScript);

    void VehicleRigScript::OnCreate() {
        ReflectFloat("MaxSpeed", &MaxSpeed, { Attribute::Range(5.0f, 100.0f) });
        ReflectFloat("Acceleration", &Acceleration, { Attribute::Range(2.0f, 50.0f) });
        ReflectFloat("BrakeForce", &BrakeForce, { Attribute::Range(5.0f, 60.0f) });
        ReflectFloat("MaxSteerAngle", &MaxSteerAngle, { Attribute::Range(10.0f, 50.0f) });
        ReflectFloat("EngineRPM", &m_EngineRPM);
        ReflectInt("CurrentGear", &m_CurrentGear);

        if (HasComponent<AttributeSetComponent>()) {
            auto& attrs = GetComponent<AttributeSetComponent>();
            float ms = attrs.GetBaseValue("MaxSpeed");
            if (ms > 0.0f) MaxSpeed = ms;
        }

        m_CameraYaw = GetRotation().y;
        FindOrCacheCamera();
        CacheWheelEntities();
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

        std::string targetTag = "Vehicle_ChaseCamera";
        m_CameraEntity = GetScene()->FindEntityByTag(targetTag);
        return m_CameraEntity;
    }

    void VehicleRigScript::CacheWheelEntities() {
        m_WheelEntities.clear();
        Entity self = GetEntity();
        if (!self.HasComponent<RelationshipComponent>()) return;

        auto& rel = self.GetComponent<RelationshipComponent>();
        entt::entity cur = rel.FirstChild;
        while (cur != entt::null && GetScene()->GetRegistry().valid(cur)) {
            Entity child(cur, GetScene());
            if (child.HasComponent<TagComponent>()) {
                const auto& tag = child.GetComponent<TagComponent>().Tag;
                if (tag.rfind("Wheel_", 0) == 0) {
                    m_WheelEntities.push_back(child);
                }
            }
            if (child.HasComponent<RelationshipComponent>()) {
                cur = child.GetComponent<RelationshipComponent>().NextSibling;
            } else {
                break;
            }
        }
    }

    void VehicleRigScript::OnUpdate(float deltaTime) {
        if (deltaTime <= 0.0f) return;

        PhysicsWorld* pw = GetScene()->GetRegistry().ctx().find<PhysicsWorld>();

        // 1. Inputs (Throttle, Steer, Handbrake)
        float throttleInput = 0.0f;
        float steerInput = 0.0f;
        bool isHandbraking = Input::IsKeyPressed(KeyCode::Space);

        if (Input::IsKeyPressed(KeyCode::W) || Input::IsKeyPressed(KeyCode::Up)) throttleInput += 1.0f;
        if (Input::IsKeyPressed(KeyCode::S) || Input::IsKeyPressed(KeyCode::Down)) throttleInput -= 1.0f;
        if (Input::IsKeyPressed(KeyCode::A) || Input::IsKeyPressed(KeyCode::Left)) steerInput -= 1.0f;
        if (Input::IsKeyPressed(KeyCode::D) || Input::IsKeyPressed(KeyCode::Right)) steerInput += 1.0f;

        bool isBraking = false;
        bool isReversing = false;

        // 2. Acceleration / Deceleration / Braking
        if (throttleInput > 0.0f) {
            if (m_CurrentSpeed < 0.0f) {
                // Reverse braking
                m_CurrentSpeed = std::min(0.0f, m_CurrentSpeed + BrakeForce * deltaTime);
                isBraking = true;
            } else {
                m_CurrentSpeed = std::min(MaxSpeed, m_CurrentSpeed + Acceleration * throttleInput * deltaTime);
            }
        } else if (throttleInput < 0.0f) {
            if (m_CurrentSpeed > 0.5f) {
                // Forward braking
                m_CurrentSpeed = std::max(0.0f, m_CurrentSpeed - BrakeForce * deltaTime);
                isBraking = true;
            } else {
                // Reverse
                m_CurrentSpeed = std::max(-ReverseSpeed, m_CurrentSpeed - (Acceleration * 0.7f) * deltaTime);
                isReversing = true;
            }
        } else {
            // Natural coasting & friction
            float coastDecel = 3.5f * deltaTime;
            if (m_CurrentSpeed > 0.0f) m_CurrentSpeed = std::max(0.0f, m_CurrentSpeed - coastDecel);
            else if (m_CurrentSpeed < 0.0f) m_CurrentSpeed = std::min(0.0f, m_CurrentSpeed + coastDecel);
        }

        // Handbrake drift deceleration
        if (isHandbraking) {
            float hbDecel = 12.0f * deltaTime;
            if (m_CurrentSpeed > 0.0f) m_CurrentSpeed = std::max(0.0f, m_CurrentSpeed - hbDecel);
            else if (m_CurrentSpeed < 0.0f) m_CurrentSpeed = std::min(0.0f, m_CurrentSpeed + hbDecel);
        }

        // 3. Steering with High-Speed Stability
        float speedRatio = glm::clamp(abs(m_CurrentSpeed) / (MaxSpeed * 0.7f), 0.0f, 1.0f);
        float effectiveMaxSteer = glm::mix(MaxSteerAngle, MaxSteerAngle * 0.45f, speedRatio);
        float targetSteerAngle = steerInput * effectiveMaxSteer;
        m_CurrentSteerAngle = glm::mix(m_CurrentSteerAngle, targetSteerAngle, glm::clamp(SteerSpeed * deltaTime, 0.0f, 1.0f));

        // 4. Vehicle Turning (Ackermann approximation)
        if (abs(m_CurrentSpeed) > 0.05f) {
            float turnDirection = m_CurrentSpeed >= 0.0f ? 1.0f : -1.0f;
            float turnRate = (m_CurrentSpeed / 3.2f) * sin(glm::radians(m_CurrentSteerAngle)) * turnDirection;
            GetRotation().y += turnRate * deltaTime;

            // Subtle body roll when cornering
            float targetRoll = -steerInput * speedRatio * glm::radians(3.5f);
            GetRotation().z = glm::mix(GetRotation().z, targetRoll, glm::clamp(7.0f * deltaTime, 0.0f, 1.0f));
        } else {
            GetRotation().z = glm::mix(GetRotation().z, 0.0f, glm::clamp(6.0f * deltaTime, 0.0f, 1.0f));
        }

        // 5. Displacement
        float vehYawRad = GetRotation().y;
        glm::vec3 fwd = glm::vec3(sin(vehYawRad), 0.0f, -cos(vehYawRad));
        glm::vec3 vehicleVelocity = fwd * m_CurrentSpeed;

        if (HasComponent<RigidbodyComponent>() && pw) {
            pw->SetLinearVelocity((uint32_t)GetEntity().GetHandle(), vehicleVelocity);
        } else {
            GetTranslation() += vehicleVelocity * deltaTime;
        }

        // 6. Wheel Animation (Steering & Spin)
        m_WheelRotationAngle += (m_CurrentSpeed / WheelRadius) * deltaTime;
        for (auto& wheel : m_WheelEntities) {
            if (!wheel || !wheel.HasComponent<TransformComponent>() || !wheel.HasComponent<TagComponent>()) continue;
            auto& wt = wheel.GetComponent<TransformComponent>();
            const auto& tag = wheel.GetComponent<TagComponent>().Tag;

            if (tag == "Wheel_FL" || tag == "Wheel_FR") {
                // Front wheels steer + spin
                wt.Rotation = glm::vec3(m_WheelRotationAngle, glm::radians(m_CurrentSteerAngle), glm::radians(90.0f));
            } else {
                // Rear wheels spin
                wt.Rotation = glm::vec3(m_WheelRotationAngle, 0.0f, glm::radians(90.0f));
            }
        }

        // 7. Transmission, RPM, and Engine Audio
        UpdateTransmissionAndAudio(deltaTime);

        // 8. GAS State & Attributes
        UpdateGAS(deltaTime, throttleInput, isBraking, isReversing, isHandbraking);

        // 9. Chase Camera Follow
        UpdateChaseCamera(deltaTime, pw);

        // 10. Virtual Hooks
        OnVehicleThrottle(throttleInput);
        OnVehicleSteer(steerInput);
        OnVehicleBrake(isBraking ? 1.0f : 0.0f);
        OnCustomPhysicsMode(deltaTime);
    }

    void VehicleRigScript::UpdateTransmissionAndAudio(float deltaTime) {
        float absSpeed = abs(m_CurrentSpeed);

        // Automatic Transmission 1..4
        int nextGear = 1;
        float gearMinSpeed = 0.0f;
        float gearMaxSpeed = 12.0f;

        if (absSpeed > 32.0f) {
            nextGear = 4;
            gearMinSpeed = 32.0f;
            gearMaxSpeed = MaxSpeed;
        } else if (absSpeed > 20.0f) {
            nextGear = 3;
            gearMinSpeed = 20.0f;
            gearMaxSpeed = 32.0f;
        } else if (absSpeed > 10.0f) {
            nextGear = 2;
            gearMinSpeed = 10.0f;
            gearMaxSpeed = 20.0f;
        }

        if (nextGear != m_CurrentGear) {
            m_CurrentGear = nextGear;
            OnGearShift(nextGear);
        }

        // RPM simulation
        float gearProgress = (absSpeed - gearMinSpeed) / std::max(1.0f, gearMaxSpeed - gearMinSpeed);
        float targetRPM = 900.0f + glm::clamp(gearProgress, 0.0f, 1.0f) * 5600.0f;
        m_EngineRPM = glm::mix(m_EngineRPM, targetRPM, glm::clamp(8.0f * deltaTime, 0.0f, 1.0f));

        // Engine Audio Pitch & Volume Modulation
        if (HasComponent<AudioSourceComponent>()) {
            auto& asc = GetComponent<AudioSourceComponent>();
            asc.SoundPath = "EngineContent/Sounds/Engine_Loop.wav";
            asc.IsLooping = true;
            asc.IsPlaying = true;
            asc.Volume = glm::clamp(0.65f + (absSpeed / MaxSpeed) * 0.35f, 0.6f, 1.0f);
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

        // Smooth camera follow yaw
        float vehYaw = GetRotation().y;
        float diff = glm::mod(vehYaw - m_CameraYaw + glm::pi<float>(), glm::two_pi<float>()) - glm::pi<float>();
        m_CameraYaw += diff * glm::clamp(CameraLagSpeed * deltaTime, 0.0f, 1.0f);

        glm::vec3 vehPos = glm::vec3(GetEntity().GetWorldTransform()[3]);
        glm::vec3 socketOrigin = vehPos + glm::vec3(0.0f, CameraHeight, 0.0f);

        // Behind the vehicle: direction opposite to forward (-sin, height, +cos)
        glm::vec3 armDir = glm::vec3(-sin(m_CameraYaw), 0.22f, cos(m_CameraYaw));
        armDir = glm::normalize(armDir);

        float targetDistance = CameraDistance;
        if (pw) {
            HitResult hit = pw->Raycast(socketOrigin, armDir, CameraDistance);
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
                targetDistance = glm::clamp(hit.Distance - 0.3f, 1.0f, CameraDistance);
            }
        }

        glm::vec3 desiredPos = socketOrigin + armDir * targetDistance;

        if (!m_ArmInitialized) {
            m_CurrentArmPos = desiredPos;
            m_ArmInitialized = true;
        } else {
            float lagFactor = 1.0f - exp(-CameraLagSpeed * deltaTime);
            m_CurrentArmPos = glm::mix(m_CurrentArmPos, desiredPos, glm::clamp(lagFactor, 0.0f, 1.0f));
        }

        glm::vec3 lookTarget = socketOrigin + glm::vec3(0.0f, 0.2f, 0.0f);
        glm::vec3 lookDir = lookTarget - m_CurrentArmPos;
        glm::quat worldCamRot;
        if (glm::dot(lookDir, lookDir) > 0.0001f) {
            float distHoriz = glm::length(glm::vec2(lookDir.x, lookDir.z));
            float pitch = atan2(lookDir.y, distHoriz);
            float yaw = atan2(lookDir.x, -lookDir.z);
            worldCamRot = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::angleAxis(pitch, glm::vec3(1.0f, 0.0f, 0.0f));
        } else {
            worldCamRot = glm::angleAxis(m_CameraYaw, glm::vec3(0.0f, 1.0f, 0.0f));
        }

        camEnt.SetWorldTransform(m_CurrentArmPos, worldCamRot);
    }

}
