#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ScriptableEntity.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>
#include <glm/gtc/quaternion.hpp>

#include <Jolt/Jolt.h>
#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/Reference.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Collision/Shape/OffsetCenterOfMassShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/ConvexHullShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Renderer/Mesh.h"
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/MotionQuality.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Character/CharacterVirtual.h>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <cmath>
#include <span>

namespace Engivix {

    namespace {
        inline float SanitizeExtent(float v, float minVal = 0.01f) noexcept {
            return std::isfinite(v) ? std::max(minVal, std::abs(v)) : minVal;
        }

        inline JPH::Quat SanitizeQuat(const glm::quat& q) noexcept {
            if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
                return JPH::Quat::sIdentity();
            }
            const float lenSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
            if (lenSq < 1e-8f) {
                return JPH::Quat::sIdentity();
            }
            const float invLen = 1.0f / std::sqrt(lenSq);
            return JPH::Quat(q.x * invLen, q.y * invLen, q.z * invLen, q.w * invLen);
        }
    }

    namespace Math {
        using Engivix::DecomposeTransform;
    }

    struct BodyPairKey {
        uint32_t ID1 = 0;
        uint32_t ID2 = 0;

        BodyPairKey() = default;
        BodyPairKey(const JPH::BodyID& b1, const JPH::BodyID& b2) {
            uint32_t i1 = b1.GetIndexAndSequenceNumber();
            uint32_t i2 = b2.GetIndexAndSequenceNumber();
            if (i1 < i2) {
                ID1 = i1;
                ID2 = i2;
            } else {
                ID1 = i2;
                ID2 = i1;
            }
        }

        bool operator==(const BodyPairKey& other) const {
            return ID1 == other.ID1 && ID2 == other.ID2;
        }
    };

    struct BodyPairHash {
        size_t operator()(const BodyPairKey& k) const noexcept {
            size_t h1 = std::hash<uint32_t>{}(k.ID1);
            size_t h2 = std::hash<uint32_t>{}(k.ID2);
            return h1 ^ (h2 + 0x9e3779b9 + (h1 << 6) + (h1 >> 2));
        }
    };

    struct ContactPairInfo {
        entt::entity EntityA = entt::null;
        entt::entity EntityB = entt::null;
        bool IsSensor = false;
    };

    class JoltContactListener : public JPH::ContactListener {
    public:
        Scene* m_Scene = nullptr;
        JPH::PhysicsSystem* m_PhysicsSystem = nullptr;

        void RemoveBodyContacts(const JPH::BodyID& bodyID) {
            uint32_t id = bodyID.GetIndexAndSequenceNumber();
            std::lock_guard<std::mutex> lock(m_ContactMutex);
            for (auto it = m_ActiveContacts.begin(); it != m_ActiveContacts.end(); ) {
                if (it->first.ID1 == id || it->first.ID2 == id) {
                    it = m_ActiveContacts.erase(it);
                } else {
                    ++it;
                }
            }
        }

        void RemoveEntityContacts(entt::entity ent) {
            std::lock_guard<std::mutex> lock(m_ContactMutex);
            for (auto it = m_ActiveContacts.begin(); it != m_ActiveContacts.end(); ) {
                if (it->second.EntityA == ent || it->second.EntityB == ent) {
                    if (it->second.IsSensor) {
                        uint64_t pk = MakeEntityPairKey(it->second.EntityA, it->second.EntityB);
                        auto rcIt = m_EntityTriggerRefCount.find(pk);
                        if (rcIt != m_EntityTriggerRefCount.end()) {
                            if (--rcIt->second <= 0) m_EntityTriggerRefCount.erase(rcIt);
                        }
                    }
                    it = m_ActiveContacts.erase(it);
                } else {
                    ++it;
                }
            }
        }

        void NotifyCharacterTriggerBegin(entt::entity a, entt::entity b) {
            std::lock_guard<std::mutex> lock(m_ContactMutex);
            RecordTriggerBeginLocked(a, b);
        }

        void NotifyCharacterTriggerEnd(entt::entity a, entt::entity b) {
            std::lock_guard<std::mutex> lock(m_ContactMutex);
            RecordTriggerEndLocked(a, b);
        }

        JPH::ValidateResult OnContactValidate(const JPH::Body& inBody1, const JPH::Body& inBody2, JPH::RVec3Arg inBaseOffset, const JPH::CollideShapeResult& inCollisionResult) override {
            return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
        }

        void OnContactAdded(const JPH::Body& inBody1, const JPH::Body& inBody2, const JPH::ContactManifold& inManifold, JPH::ContactSettings& ioSettings) override {
            std::lock_guard<std::mutex> lock(m_ContactMutex);
            entt::entity a = (entt::entity)inBody1.GetUserData();
            entt::entity b = (entt::entity)inBody2.GetUserData();
            if (!m_Scene) return;

            bool isSensor = inBody1.IsSensor() || inBody2.IsSensor();
            bool isNew = false;
            {
                BodyPairKey key(inBody1.GetID(), inBody2.GetID());
                auto it = m_ActiveContacts.find(key);
                if (it == m_ActiveContacts.end()) {
                    m_ActiveContacts[key] = { a, b, isSensor };
                    isNew = true;
                }
            }

            if (isNew) {
                if (isSensor) {
                    RecordTriggerBeginLocked(a, b);
                } else {
                    JPH::Vec3 relVel = inBody1.GetLinearVelocity() - inBody2.GetLinearVelocity();
                    m_DeferredEvents.push_back({ a, b, uint8_t(0), relVel.Length() });
                }
            }
        }

        void OnContactRemoved(const JPH::SubShapeIDPair& inSubShapePair) override {
            std::lock_guard<std::mutex> lock(m_ContactMutex);
            JPH::BodyID b1 = inSubShapePair.GetBody1ID();
            JPH::BodyID b2 = inSubShapePair.GetBody2ID();

            // If other contacts between this body pair are still present in the current step, don't dispatch exit yet
            if (m_PhysicsSystem && m_PhysicsSystem->WereBodiesInContact(b1, b2)) {
                return;
            }

            entt::entity a = entt::null;
            entt::entity b = entt::null;
            bool isSensor = false;
            bool wasActive = false;

            {
                BodyPairKey key(b1, b2);
                auto it = m_ActiveContacts.find(key);
                if (it != m_ActiveContacts.end()) {
                    a = it->second.EntityA;
                    b = it->second.EntityB;
                    isSensor = it->second.IsSensor;
                    wasActive = true;
                    m_ActiveContacts.erase(it);
                }
            }

            if (wasActive) {
                if (isSensor) {
                    RecordTriggerEndLocked(a, b);
                } else {
                    m_DeferredEvents.push_back({ a, b, uint8_t(1), 0.0f });
                }
            }
        }

        void FlushDeferredEvents() {
            m_DispatchEvents.clear();
            {
                std::lock_guard<std::mutex> lock(m_ContactMutex);
                if (m_DeferredEvents.empty()) return;
                m_DispatchEvents.swap(m_DeferredEvents);
            }
            if (!m_Scene) return;

            auto getEntitySurface = [&](entt::entity ent) -> EPhysicalSurface {
                if (!m_Scene || !m_Scene->GetRegistry().valid(ent)) return EPhysicalSurface::Default;
                if (m_Scene->GetRegistry().all_of<PhysicalMaterialComponent>(ent)) {
                    return m_Scene->GetRegistry().get<PhysicalMaterialComponent>(ent).SurfaceType;
                }
                if (m_Scene->GetRegistry().all_of<PhysicsImpactSoundComponent>(ent)) {
                    return m_Scene->GetRegistry().get<PhysicsImpactSoundComponent>(ent).SurfaceType;
                }
                return EPhysicalSurface::Default;
            };

            auto triggerImpactSound = [&](entt::entity ent, EPhysicalSurface mySurf, EPhysicalSurface otherSurf, float relSpeed) {
                if (!m_Scene || !m_Scene->GetRegistry().valid(ent)) return;
                if (m_Scene->GetRegistry().all_of<PhysicsImpactSoundComponent>(ent)) {
                    auto& impact = m_Scene->GetRegistry().get<PhysicsImpactSoundComponent>(ent);
                    auto eval = PhysicalImpactMatrix::Get().EvaluateImpact(
                        mySurf, otherSurf, relSpeed, impact.MinImpactVelocity, impact.MaxImpactVelocity, impact.VolumeScale
                    );
                    if (eval.ShouldPlay) {
                        impact.LastHitSurface = otherSurf;
                        impact.LastImpactVelocity = relSpeed;
                        impact.LastImpactVolume = eval.Volume;
                        impact.LastPlayedSound = eval.SoundPath;

                        if (m_Scene->GetRegistry().all_of<AudioSourceComponent>(ent)) {
                            auto& audio = m_Scene->GetRegistry().get<AudioSourceComponent>(ent);
                            audio.SoundPath = eval.SoundPath;
                            audio.Volume = eval.Volume;
                            audio.Pitch = eval.Pitch;
                            audio.IsPlaying = true;
                        }
                    }
                }
            };

            for (const auto& ev : m_DispatchEvents) {
                if (!m_Scene->GetRegistry().valid(ev.EntityA) || !m_Scene->GetRegistry().valid(ev.EntityB)) continue;
                if (ev.Type == 2) {
                    DispatchTriggerEvent(ev.EntityA, ev.EntityB, true);
                    DispatchTriggerEvent(ev.EntityB, ev.EntityA, true);
                } else if (ev.Type == 3) {
                    DispatchTriggerEvent(ev.EntityA, ev.EntityB, false);
                    DispatchTriggerEvent(ev.EntityB, ev.EntityA, false);
                } else if (ev.Type == 0) {
                    DispatchEvent(ev.EntityA, ev.EntityB, true);
                    DispatchEvent(ev.EntityB, ev.EntityA, true);

                    EPhysicalSurface surfA = getEntitySurface(ev.EntityA);
                    EPhysicalSurface surfB = getEntitySurface(ev.EntityB);
                    triggerImpactSound(ev.EntityA, surfA, surfB, ev.RelSpeed);
                    triggerImpactSound(ev.EntityB, surfB, surfA, ev.RelSpeed);
                } else if (ev.Type == 1) {
                    DispatchEvent(ev.EntityA, ev.EntityB, false);
                    DispatchEvent(ev.EntityB, ev.EntityA, false);
                }
            }
        }

    private:
        struct DeferredContactEvent {
            entt::entity EntityA = entt::null;
            entt::entity EntityB = entt::null;
            uint8_t Type = 0; // 0=CollisionBegin, 1=CollisionEnd, 2=TriggerEnter, 3=TriggerExit
            float RelSpeed = 0.0f;
        };

        std::mutex m_ContactMutex;
        std::unordered_map<BodyPairKey, ContactPairInfo, BodyPairHash> m_ActiveContacts;
        std::unordered_map<uint64_t, int> m_EntityTriggerRefCount;
        std::vector<DeferredContactEvent> m_DeferredEvents;
        std::vector<DeferredContactEvent> m_DispatchEvents;

        static uint64_t MakeEntityPairKey(entt::entity a, entt::entity b) {
            uint32_t u1 = static_cast<uint32_t>(a);
            uint32_t u2 = static_cast<uint32_t>(b);
            if (u1 > u2) std::swap(u1, u2);
            return (static_cast<uint64_t>(u1) << 32) | static_cast<uint64_t>(u2);
        }

        void RecordTriggerBeginLocked(entt::entity a, entt::entity b) {
            if (a == b || a == entt::null || b == entt::null) return;
            uint64_t pk = MakeEntityPairKey(a, b);
            int& count = m_EntityTriggerRefCount[pk];
            if (count == 0) {
                m_DeferredEvents.push_back({ a, b, uint8_t(2), 0.0f });
            }
            count++;
        }

        void RecordTriggerEndLocked(entt::entity a, entt::entity b) {
            if (a == b || a == entt::null || b == entt::null) return;
            uint64_t pk = MakeEntityPairKey(a, b);
            auto it = m_EntityTriggerRefCount.find(pk);
            if (it == m_EntityTriggerRefCount.end()) return;
            if (--it->second <= 0) {
                m_EntityTriggerRefCount.erase(it);
                m_DeferredEvents.push_back({ a, b, uint8_t(3), 0.0f });
            }
        }

        void DispatchEvent(entt::entity entity, entt::entity other, bool begin) {
            if (!m_Scene || !m_Scene->GetRegistry().valid(entity) || !m_Scene->GetRegistry().valid(other)) return;
            if (m_Scene->GetRegistry().all_of<NativeScriptComponent>(entity)) {
                auto& nsc = m_Scene->GetRegistry().get<NativeScriptComponent>(entity);
                if (nsc.Instance) {
                    if (begin) nsc.Instance->OnCollisionBegin({ other, m_Scene });
                    else nsc.Instance->OnCollisionEnd({ other, m_Scene });
                }
            }
        }

        void DispatchTriggerEvent(entt::entity entity, entt::entity other, bool begin) {
            if (!m_Scene || !m_Scene->GetRegistry().valid(entity) || !m_Scene->GetRegistry().valid(other)) return;
            if (m_Scene->GetRegistry().all_of<NativeScriptComponent>(entity)) {
                auto& nsc = m_Scene->GetRegistry().get<NativeScriptComponent>(entity);
                if (nsc.Instance) {
                    if (begin) nsc.Instance->OnTriggerEnter({ other, m_Scene });
                    else nsc.Instance->OnTriggerExit({ other, m_Scene });
                }
            }
        }
    };

    class JoltCharacterContactListener : public JPH::CharacterContactListener {
    public:
        Scene* m_Scene = nullptr;
        JPH::PhysicsSystem* m_PhysicsSystem = nullptr;
        JoltContactListener* m_ContactListener = nullptr;
        std::mutex m_SensorMutex;
        std::unordered_map<uint64_t, std::pair<entt::entity, entt::entity>> m_ActiveCharSensors;

        void OnContactAdded(const JPH::CharacterVirtual* inCharacter, const JPH::CharacterContact& inContact, JPH::CharacterContactSettings& ioSettings) override {
            if (HandleSensorContact(inCharacter, inContact.mBodyB, ioSettings)) {
                return;
            }
            ioSettings.mCanPushCharacter = true;
            ioSettings.mCanReceiveImpulses = true;
        }

        void OnContactPersisted(const JPH::CharacterVirtual* inCharacter, const JPH::CharacterContact& inContact, JPH::CharacterContactSettings& ioSettings) override {
            if (HandleSensorContact(inCharacter, inContact.mBodyB, ioSettings)) {
                return;
            }
            ioSettings.mCanPushCharacter = true;
            ioSettings.mCanReceiveImpulses = true;
        }

        void OnContactRemoved(const JPH::CharacterVirtual* inCharacter, const JPH::BodyID& inBodyID2, const JPH::SubShapeID& inSubShapeID2) override {
            (void)inSubShapeID2;
            if (!inCharacter || inBodyID2.IsInvalid()) return;
            uint32_t charId = static_cast<uint32_t>(inCharacter->GetUserData());
            uint64_t key = (static_cast<uint64_t>(charId) << 32) | static_cast<uint64_t>(inBodyID2.GetIndexAndSequenceNumber());
            std::pair<entt::entity, entt::entity> pair{ entt::null, entt::null };
            bool found = false;
            {
                std::lock_guard<std::mutex> lock(m_SensorMutex);
                auto it = m_ActiveCharSensors.find(key);
                if (it != m_ActiveCharSensors.end()) {
                    pair = it->second;
                    m_ActiveCharSensors.erase(it);
                    found = true;
                }
            }
            if (found && m_ContactListener) {
                m_ContactListener->NotifyCharacterTriggerEnd(pair.first, pair.second);
            }
        }

    private:
        bool HandleSensorContact(const JPH::CharacterVirtual* inCharacter, const JPH::BodyID& bodyB, JPH::CharacterContactSettings& ioSettings) {
            if (!m_PhysicsSystem || !inCharacter || bodyB.IsInvalid()) return false;
            const auto& bi = m_PhysicsSystem->GetBodyInterfaceNoLock();
            if (!bi.IsSensor(bodyB)) return false;

            ioSettings.mCanPushCharacter = false;
            ioSettings.mCanReceiveImpulses = false;

            entt::entity charEnt = static_cast<entt::entity>(inCharacter->GetUserData());
            entt::entity sensorEnt = static_cast<entt::entity>(bi.GetUserData(bodyB));
            uint64_t key = (static_cast<uint64_t>(static_cast<uint32_t>(charEnt)) << 32) | static_cast<uint64_t>(bodyB.GetIndexAndSequenceNumber());
            bool inserted = false;
            {
                std::lock_guard<std::mutex> lock(m_SensorMutex);
                inserted = m_ActiveCharSensors.emplace(key, std::make_pair(charEnt, sensorEnt)).second;
            }
            if (inserted && m_ContactListener) {
                m_ContactListener->NotifyCharacterTriggerBegin(charEnt, sensorEnt);
            }
            return true;
        }

    public:

        void OnContactSolve(
            const JPH::CharacterVirtual* inCharacter,
            const JPH::BodyID& inBodyID2,
            const JPH::SubShapeID& inSubShapeID2,
            JPH::RVec3Arg inContactPosition,
            JPH::Vec3Arg inContactNormal,
            JPH::Vec3Arg inContactVelocity,
            const JPH::PhysicsMaterial* inContactMaterial,
            JPH::Vec3Arg inCharacterVelocity,
            JPH::Vec3& ioNewCharacterVelocity
        ) override {
            if (!m_PhysicsSystem || inBodyID2.IsInvalid() || !inCharacter) return;

            JPH::BodyInterface& bi = m_PhysicsSystem->GetBodyInterface();
            JPH::EMotionType motionType2 = bi.GetMotionType(inBodyID2);
            if (motionType2 == JPH::EMotionType::Static) return;

            bool enableInteraction = true;
            bool enableTwoWay = true;
            float pushFactor = 0.15f;
            float minImpulse = 2.0f;
            float maxImpulse = 1000.0f;
            float restitution = 0.1f;
            float pushResistance = 1.0f;

            if (m_Scene) {
                entt::entity e = (entt::entity)inCharacter->GetUserData();
                if (m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<CharacterControllerComponent>(e)) {
                    const auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
                    if (!cc.EnablePhysicsInteraction) return;
                    enableInteraction = cc.EnablePhysicsInteraction;
                    enableTwoWay = cc.EnableTwoWayPush;
                    pushFactor = cc.PushForceFactor;
                    minImpulse = cc.MinPushImpulse;
                    maxImpulse = cc.MaxPushImpulse;
                    restitution = cc.RestitutionAgainstBodies;
                    pushResistance = std::max(0.01f, cc.PushResistanceFactor);
                }
            }

            if (!enableInteraction) return;

            float charMass = inCharacter->GetMass();
            if (!std::isfinite(charMass) || charMass <= 0.0001f) return;
            float invMass2 = 0.0f;

            if (motionType2 == JPH::EMotionType::Dynamic) {
                JPH::BodyLockRead lock(m_PhysicsSystem->GetBodyLockInterface(), inBodyID2);
                if (lock.Succeeded()) {
                    invMass2 = lock.GetBody().GetMotionProperties()->GetInverseMass();
                }
            }

            // inContactNormal points from Body2 towards Character
            JPH::Vec3 normal = inContactNormal;

            // Relative closing velocity along contact normal
            // vClosing > 0 means the two bodies are colliding along the normal
            float vClosing = (inContactVelocity - inCharacterVelocity).Dot(normal);

            if (vClosing > 0.001f) {
                float invMassTotal = (1.0f / charMass) + invMass2;
                if (invMassTotal > 0.0f) {
                    float impulseMagnitude = ((1.0f + restitution) * vClosing) / invMassTotal;

                    // 1. Two-Way Physics: Heavy body / moving platform pushes character
                    if (enableTwoWay) {
                        float charDeltaSpeed = (impulseMagnitude / charMass) / pushResistance;
                        JPH::Vec3 charPush = normal * charDeltaSpeed;
                        // Avoid pushing downwards into floor when already grounded
                        if (charPush.GetY() < 0.0f && inCharacter->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround) {
                            charPush.SetY(0.0f);
                        }
                        ioNewCharacterVelocity += charPush;
                    }

                    // 2. Character pushes dynamic body (with pushFactor & clamping)
                    if (motionType2 == JPH::EMotionType::Dynamic) {
                        float bodyImpulseMag = std::clamp(impulseMagnitude * pushFactor, minImpulse, maxImpulse);
                        JPH::Vec3 bodyPushDir = -normal;
                        bodyPushDir.SetY(0.0f); // Keep push largely horizontal for natural gameplay feel
                        float lenSq = bodyPushDir.LengthSq();
                        if (lenSq > 1e-4f) {
                            bodyPushDir = bodyPushDir / std::sqrt(lenSq);
                            bi.AddImpulse(inBodyID2, bodyPushDir * bodyImpulseMag, inContactPosition);
                        }
                    }
                }
            } else if (motionType2 == JPH::EMotionType::Dynamic) {
                // Fallback for character actively walking into stationary body
                JPH::Vec3 pushDir = -normal;
                pushDir.SetY(0.0f);
                float lenSq = pushDir.LengthSq();
                if (lenSq > 1e-4f) {
                    pushDir = pushDir / std::sqrt(lenSq);
                    float charSpeed = inCharacterVelocity.Length();
                    if (charSpeed > 0.01f) {
                        float rawImpulse = charSpeed * charMass * pushFactor;
                        float impulseMagnitude = std::clamp(rawImpulse, minImpulse, maxImpulse);
                        bi.AddImpulse(inBodyID2, pushDir * impulseMagnitude, inContactPosition);
                    }
                }
            }
        }
    };

    namespace Layers { static constexpr JPH::ObjectLayer NON_MOVING = 0; static constexpr JPH::ObjectLayer MOVING = 1; static constexpr JPH::ObjectLayer NUM_LAYERS = 2; }

    class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
    public:
        BPLayerInterfaceImpl() { mObjectToBroadPhase[Layers::NON_MOVING] = JPH::BroadPhaseLayer(0); mObjectToBroadPhase[Layers::MOVING] = JPH::BroadPhaseLayer(1); }
        uint32_t GetNumBroadPhaseLayers() const override { return 2; }
        JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer inLayer) const override { return mObjectToBroadPhase[inLayer]; }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
        const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer inLayer) const override { return "Layer"; }
#endif
    private:
        JPH::BroadPhaseLayer mObjectToBroadPhase[Layers::NUM_LAYERS];
    };

    class ObjectVsBroadPhaseLayerFilterImpl : public JPH::ObjectVsBroadPhaseLayerFilter {
    public:
        bool ShouldCollide(JPH::ObjectLayer inLayer1, JPH::BroadPhaseLayer inLayer2) const override {
            switch (inLayer1) {
            case Layers::NON_MOVING: return inLayer2 == JPH::BroadPhaseLayer(1);
            case Layers::MOVING: return true;
            default: return false;
            }
        }
    };

    class ObjectLayerPairFilterImpl : public JPH::ObjectLayerPairFilter {
    public:
        bool ShouldCollide(JPH::ObjectLayer inObject1, JPH::ObjectLayer inObject2) const override {
            switch (inObject1) {
            case Layers::NON_MOVING: return inObject2 == Layers::MOVING;
            case Layers::MOVING: return true;
            default: return false;
            }
        }
    };

    class BPFilterImpl : public JPH::BroadPhaseLayerFilter {
    public:
        bool ShouldCollide(JPH::BroadPhaseLayer inLayer) const override {
            return true;
        }
    };
    class ObjectFilterImpl : public JPH::ObjectLayerFilter {
    public:
        bool ShouldCollide(JPH::ObjectLayer inLayer) const override {
            return true;
        }
    };
    class BodyFilterImpl : public JPH::BodyFilter {
    public:
        bool ShouldCollide(const JPH::BodyID& inBodyID) const override {
            return true;
        }
        bool ShouldCollideLocked(const JPH::Body& inBody) const override {
            return !inBody.IsSensor();
        }
    };

    struct JoltBoilerplate {
        std::unique_ptr<JPH::TempAllocatorImpl> TempAllocator;
        std::unique_ptr<JPH::JobSystemThreadPool> JobSystem;
        std::unique_ptr<BPLayerInterfaceImpl> BPInterface;
        std::unique_ptr<ObjectLayerPairFilterImpl> ObjectLayerFilter;
        std::unique_ptr<ObjectVsBroadPhaseLayerFilterImpl> ObjectVsBPFilter;
        std::unique_ptr<JoltContactListener> ContactListener;
        std::unique_ptr<JoltCharacterContactListener> CharContactListener;
        std::unique_ptr<BPFilterImpl> BPFilter;
        std::unique_ptr<ObjectFilterImpl> ObjectFilter;
        std::unique_ptr<BodyFilterImpl> BodyFilter;
        std::unordered_map<uint32_t, uint32_t> StaticBodyIDs;
        std::unordered_map<uint32_t, glm::vec3> LastPhysicsTranslations;
        std::unordered_map<uint32_t, glm::vec3> LastPhysicsRotations;
        std::unordered_map<uint32_t, glm::vec3> LastCharacterTranslations;
        std::unordered_map<uint32_t, glm::vec3> LastCharacterRotations;
    };

    static bool s_JoltInitialized = false;

    void PhysicsWorld3D::Init() {
        if (s_JoltInitialized) return;
        JPH::RegisterDefaultAllocator();
        JPH::Factory::sInstance = new JPH::Factory();
        JPH::RegisterTypes();
        s_JoltInitialized = true;
        PhysicalImpactMatrix::EnsureDefaultAudioFilesExist();
    }

    void PhysicsWorld3D::Shutdown() {
        if (!s_JoltInitialized) return;
        JPH::UnregisterTypes();
        delete JPH::Factory::sInstance;
        JPH::Factory::sInstance = nullptr;
        s_JoltInitialized = false;
    }

    PhysicsWorld3D::PhysicsWorld3D(Scene* scene) : m_Scene(scene), m_Accumulator(0.0f) {}

    PhysicsWorld3D::~PhysicsWorld3D() {
        OnRuntimeStop();
    }

    void PhysicsWorld3D::OnRuntimeStart() {
        if (!m_Scene) return;
        if (m_PhysicsSystem || m_JoltBoilerplate) {
            OnRuntimeStop();
        }
        m_Accumulator = 0.0f;
        if (!s_JoltInitialized) {
            Init();
        }

        auto* boilerplate = new JoltBoilerplate();
        boilerplate->TempAllocator = std::make_unique<JPH::TempAllocatorImpl>(10 * 1024 * 1024);
        size_t workerCount = TaskScheduler::Get().GetActiveWorkerCount();
        boilerplate->JobSystem = std::make_unique<JPH::JobSystemThreadPool>(2048, 8, static_cast<int>(workerCount));
        boilerplate->BPInterface = std::make_unique<BPLayerInterfaceImpl>();
        boilerplate->ObjectLayerFilter = std::make_unique<ObjectLayerPairFilterImpl>();
        boilerplate->ObjectVsBPFilter = std::make_unique<ObjectVsBroadPhaseLayerFilterImpl>();
        boilerplate->ContactListener = std::make_unique<JoltContactListener>();
        boilerplate->ContactListener->m_Scene = m_Scene;
        boilerplate->CharContactListener = std::make_unique<JoltCharacterContactListener>();
        boilerplate->BPFilter = std::make_unique<BPFilterImpl>();
        boilerplate->ObjectFilter = std::make_unique<ObjectFilterImpl>();
        boilerplate->BodyFilter = std::make_unique<BodyFilterImpl>();

        m_JoltBoilerplate = boilerplate;

        auto* physicsSystem = new JPH::PhysicsSystem();
        physicsSystem->Init(1024, 0, 1024, 1024, *boilerplate->BPInterface, *boilerplate->ObjectVsBPFilter, *boilerplate->ObjectLayerFilter);
        boilerplate->ContactListener->m_PhysicsSystem = physicsSystem;
        boilerplate->CharContactListener->m_Scene = m_Scene;
        boilerplate->CharContactListener->m_PhysicsSystem = physicsSystem;
        boilerplate->CharContactListener->m_ContactListener = boilerplate->ContactListener.get();
        physicsSystem->SetContactListener(boilerplate->ContactListener.get());
        m_PhysicsSystem = physicsSystem;

        JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();

        auto CreateShapeForEntity = [&](Entity entity, const glm::vec3& worldScale, bool& isTrigger) -> JPH::Ref<JPH::Shape> {
            JPH::Ref<JPH::Shape> shape;
            isTrigger = false;

            if (entity.HasComponent<BoxColliderComponent>()) {
                auto& bc = entity.GetComponent<BoxColliderComponent>();
                JPH::Ref<JPH::Shape> baseShape = new JPH::BoxShape(JPH::Vec3(
                    SanitizeExtent(bc.Size.x * worldScale.x),
                    SanitizeExtent(bc.Size.y * worldScale.y),
                    SanitizeExtent(bc.Size.z * worldScale.z)));
                if (glm::length(bc.Offset) > 0.0001f) {
                    shape = new JPH::RotatedTranslatedShape(JPH::Vec3(bc.Offset.x * worldScale.x, bc.Offset.y * worldScale.y, bc.Offset.z * worldScale.z), JPH::Quat::sIdentity(), baseShape.GetPtr());
                } else {
                    shape = baseShape;
                }
                isTrigger = bc.IsTrigger;
            } else if (entity.HasComponent<SphereColliderComponent>()) {
                auto& sc = entity.GetComponent<SphereColliderComponent>();
                const float maxScale = std::max({ std::abs(worldScale.x), std::abs(worldScale.y), std::abs(worldScale.z) });
                JPH::Ref<JPH::Shape> baseShape = new JPH::SphereShape(SanitizeExtent(sc.Radius * maxScale));
                if (glm::length(sc.Offset) > 0.0001f) {
                    shape = new JPH::RotatedTranslatedShape(JPH::Vec3(sc.Offset.x * worldScale.x, sc.Offset.y * worldScale.y, sc.Offset.z * worldScale.z), JPH::Quat::sIdentity(), baseShape.GetPtr());
                } else {
                    shape = baseShape;
                }
                isTrigger = sc.IsTrigger;
            } else if (entity.HasComponent<CapsuleColliderComponent>()) {
                auto& cc = entity.GetComponent<CapsuleColliderComponent>();
                const float radius = SanitizeExtent(cc.Radius * std::max(std::abs(worldScale.x), std::abs(worldScale.z)));
                const float totalHeight = SanitizeExtent(cc.Height * worldScale.y, radius * 2.0f + 0.02f);
                const float halfHeightOfCylinder = std::max(0.01f, (totalHeight * 0.5f) - radius);
                JPH::Ref<JPH::Shape> baseShape = new JPH::CapsuleShape(halfHeightOfCylinder, radius);
                if (glm::length(cc.Offset) > 0.0001f) {
                    shape = new JPH::RotatedTranslatedShape(JPH::Vec3(cc.Offset.x * worldScale.x, cc.Offset.y * worldScale.y, cc.Offset.z * worldScale.z), JPH::Quat::sIdentity(), baseShape.GetPtr());
                } else {
                    shape = baseShape;
                }
                isTrigger = cc.IsTrigger;
            } else if (entity.HasComponent<MeshColliderComponent>()) {
                auto& mc = entity.GetComponent<MeshColliderComponent>();
                isTrigger = mc.IsTrigger;
                bool created = false;
                if (entity.HasComponent<MeshRendererComponent>()) {
                    auto& mrc = entity.GetComponent<MeshRendererComponent>();
                    std::vector<Vertex> loadedVerts;
                    std::vector<uint32_t> loadedInds;
                    std::span<const Vertex> verts;
                    std::span<const uint32_t> inds;
                    if (mrc.MeshCached && !mrc.MeshCached->GetVertices().empty()) {
                        verts = mrc.MeshCached->GetVertices();
                        inds = mrc.MeshCached->GetIndices();
                    } else if (mrc.MeshData) {
                        AssetMetadata meta;
                        std::string meshPath;
                        if (AssetRegistry::GetAssetData(mrc.MeshData, meta)) {
                            meshPath = meta.FilePath;
                        }
                        if (meshPath.empty()) {
                            meshPath = AssetManager::GetPath(mrc.MeshData);
                        }
                        if (meshPath.empty() && mrc.MeshCached) {
                            meshPath = mrc.MeshCached->GetPath();
                        }
                        if (!meshPath.empty()) {
                            Mesh::LoadFromFile(meshPath, loadedVerts, loadedInds);
                            verts = loadedVerts;
                            inds = loadedInds;
                        }
                    }
                    if (!verts.empty()) {
                            if (mc.IsConvex) {
                                JPH::Array<JPH::Vec3> points;
                                size_t step = std::max(size_t(1), verts.size() / 250);
                                for (size_t i = 0; i < verts.size() && points.size() < 256; i += step) {
                                    points.push_back(JPH::Vec3(verts[i].Position.x * worldScale.x, verts[i].Position.y * worldScale.y, verts[i].Position.z * worldScale.z));
                                }
                                JPH::ConvexHullShapeSettings settings(points);
                                auto shapeResult = settings.Create();
                                if (shapeResult.IsValid()) {
                                    shape = shapeResult.Get();
                                    created = true;
                                }
                            } else {
                                JPH::VertexList joltVertices;
                                joltVertices.reserve(verts.size());
                                for (const auto& v : verts) {
                                    joltVertices.push_back(JPH::Float3(v.Position.x * worldScale.x, v.Position.y * worldScale.y, v.Position.z * worldScale.z));
                                }
                                JPH::IndexedTriangleList joltTriangles;
                                const size_t vertCount = verts.size();
                                if (inds.size() >= 3) {
                                    joltTriangles.reserve(inds.size() / 3);
                                    for (size_t i = 0; i + 2 < inds.size(); i += 3) {
                                        if (inds[i] < vertCount && inds[i + 1] < vertCount && inds[i + 2] < vertCount) {
                                            joltTriangles.push_back(JPH::IndexedTriangle(inds[i], inds[i + 1], inds[i + 2], 0));
                                        }
                                    }
                                } else if (vertCount >= 3) {
                                    joltTriangles.reserve(vertCount / 3);
                                    for (size_t i = 0; i + 2 < vertCount; i += 3) {
                                        joltTriangles.push_back(JPH::IndexedTriangle(static_cast<uint32_t>(i), static_cast<uint32_t>(i + 1), static_cast<uint32_t>(i + 2), 0));
                                    }
                                }
                                if (!joltTriangles.empty()) {
                                    JPH::MeshShapeSettings settings(joltVertices, joltTriangles);
                                    auto shapeResult = settings.Create();
                                    if (shapeResult.IsValid()) {
                                        shape = shapeResult.Get();
                                        created = true;
                                    }
                                }
                            }
                        }
                    }
                if (!created) {
                    shape = new JPH::BoxShape(JPH::Vec3(
                        SanitizeExtent(0.5f * worldScale.x),
                        SanitizeExtent(0.5f * worldScale.y),
                        SanitizeExtent(0.5f * worldScale.z)));
                }
                if (shape && glm::length(mc.Offset) > 0.0001f) {
                    shape = new JPH::RotatedTranslatedShape(JPH::Vec3(mc.Offset.x * worldScale.x, mc.Offset.y * worldScale.y, mc.Offset.z * worldScale.z), JPH::Quat::sIdentity(), shape.GetPtr());
                }
            } else {
                shape = new JPH::BoxShape(JPH::Vec3(0.5f, 0.5f, 0.5f));
            }
            return shape;
        };

        auto applyColliderMaterial = [](Entity entity, JPH::BodyCreationSettings& settings) {
            if (entity.HasComponent<BoxColliderComponent>()) {
                const auto& c = entity.GetComponent<BoxColliderComponent>();
                settings.mFriction = c.Friction;
                settings.mRestitution = c.Restitution;
            } else if (entity.HasComponent<SphereColliderComponent>()) {
                const auto& c = entity.GetComponent<SphereColliderComponent>();
                settings.mFriction = c.Friction;
                settings.mRestitution = c.Restitution;
            } else if (entity.HasComponent<CapsuleColliderComponent>()) {
                const auto& c = entity.GetComponent<CapsuleColliderComponent>();
                settings.mFriction = c.Friction;
                settings.mRestitution = c.Restitution;
            } else if (entity.HasComponent<MeshColliderComponent>()) {
                const auto& c = entity.GetComponent<MeshColliderComponent>();
                settings.mFriction = c.Friction;
                settings.mRestitution = c.Restitution;
            }
        };

        // 1. Initialize Rigidbody Bodies
        auto view3d = m_Scene->GetRegistry().view<RigidbodyComponent>();
        for (auto e : view3d) {
            Entity entity = { e, m_Scene };
            auto& rb = entity.GetComponent<RigidbodyComponent>();
            
            glm::mat4 worldTransform = m_Scene->GetWorldTransform(e);
            glm::vec3 worldTranslation;
            glm::quat worldRotation;
            glm::vec3 worldScale;
            Math::DecomposeTransform(worldTransform, worldTranslation, worldRotation, worldScale);
            
            bool isTrigger = false;
            JPH::Ref<JPH::Shape> shape = CreateShapeForEntity(entity, worldScale, isTrigger);

            // Apply custom Center of Mass offset (RigidbodyComponent override, or VehicleComponent default height)
            glm::vec3 comOffset = rb.CenterOfMassOffset;
            if (glm::dot(comOffset, comOffset) < 1e-8f && entity.HasComponent<VehicleComponent>()) {
                comOffset.y = entity.GetComponent<VehicleComponent>().CenterOfMassHeight;
            }
            if (rb.Type == RigidbodyComponent::BodyType::Dynamic && shape && glm::dot(comOffset, comOffset) > 1e-8f) {
                JPH::OffsetCenterOfMassShapeSettings comSettings(JPH::Vec3(comOffset.x, comOffset.y, comOffset.z), shape.GetPtr());
                if (auto res = comSettings.Create(); res.IsValid()) {
                    shape = res.Get();
                }
            }

            JPH::BodyCreationSettings bodySettings(shape.GetPtr(), JPH::RVec3(worldTranslation.x, worldTranslation.y, worldTranslation.z), SanitizeQuat(worldRotation), static_cast<JPH::EMotionType>(rb.Type), (rb.Type == RigidbodyComponent::BodyType::Static) ? Layers::NON_MOVING : Layers::MOVING);
            bodySettings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
            bodySettings.mMassPropertiesOverride.mMass = std::max(0.01f, rb.Mass);
            bodySettings.mLinearDamping = rb.LinearDamping;
            bodySettings.mAngularDamping = rb.AngularDamping;
            if (rb.FixedRotation) {
                bodySettings.mAllowedDOFs = JPH::EAllowedDOFs::TranslationX | JPH::EAllowedDOFs::TranslationY | JPH::EAllowedDOFs::TranslationZ;
            }
            if (!rb.GravityEnabled) {
                bodySettings.mGravityFactor = 0.0f;
            }
            applyColliderMaterial(entity, bodySettings);
            bodySettings.mUserData = (uint64_t)e;
            bodySettings.mIsSensor = isTrigger;
            if (rb.UseCCD && rb.Type != RigidbodyComponent::BodyType::Static) {
                bodySettings.mMotionQuality = JPH::EMotionQuality::LinearCast;
            }
            JPH::Body* body = bodyInterface.CreateBody(bodySettings);
            if (!body) {
                ENG_CORE_ERROR("PhysicsWorld3D: Failed to create dynamic/kinematic body for entity (limit reached)!");
                rb.RuntimeBodyID = 0xffffffff;
                continue;
            }
            bodyInterface.AddBody(body->GetID(), (rb.Type == RigidbodyComponent::BodyType::Static) ? JPH::EActivation::DontActivate : JPH::EActivation::Activate);
            rb.RuntimeBodyID = body->GetID().GetIndexAndSequenceNumber();
            auto& initTc = entity.GetComponent<TransformComponent>();
            boilerplate->LastPhysicsTranslations[rb.RuntimeBodyID] = initTc.Translation;
            boilerplate->LastPhysicsRotations[rb.RuntimeBodyID] = initTc.Rotation;
        }

        // 2. Initialize Static Colliders without RigidbodyComponent (Terrain, Floors, Walls, Static Props)
        std::unordered_set<entt::entity> processedStaticEntities;
        auto registerStaticColliders = [&](auto colliderView) {
            for (auto e : colliderView) {
                if (processedStaticEntities.count(e)) continue;
                Entity entity = { e, m_Scene };
                if (entity.HasComponent<RigidbodyComponent>() || entity.HasComponent<CharacterControllerComponent>()) continue;
                processedStaticEntities.insert(e);

                glm::mat4 worldTransform = m_Scene->GetWorldTransform(e);
                glm::vec3 worldTranslation;
                glm::quat worldRotation;
                glm::vec3 worldScale;
                Math::DecomposeTransform(worldTransform, worldTranslation, worldRotation, worldScale);

                bool isTrigger = false;
                JPH::Ref<JPH::Shape> shape = CreateShapeForEntity(entity, worldScale, isTrigger);

                JPH::BodyCreationSettings bodySettings(shape.GetPtr(), JPH::RVec3(worldTranslation.x, worldTranslation.y, worldTranslation.z), SanitizeQuat(worldRotation), JPH::EMotionType::Static, Layers::NON_MOVING);
                applyColliderMaterial(entity, bodySettings);
                bodySettings.mUserData = (uint64_t)e;
                bodySettings.mIsSensor = isTrigger;
                JPH::Body* body = bodyInterface.CreateBody(bodySettings);
                if (!body) {
                    ENG_CORE_ERROR("PhysicsWorld3D: Failed to create static body for entity (limit reached)!");
                    continue;
                }
                bodyInterface.AddBody(body->GetID(), JPH::EActivation::DontActivate);
                boilerplate->StaticBodyIDs[(uint32_t)e] = body->GetID().GetIndexAndSequenceNumber();
            }
        };

        registerStaticColliders(m_Scene->GetRegistry().view<BoxColliderComponent>());
        registerStaticColliders(m_Scene->GetRegistry().view<SphereColliderComponent>());
        registerStaticColliders(m_Scene->GetRegistry().view<CapsuleColliderComponent>());
        registerStaticColliders(m_Scene->GetRegistry().view<MeshColliderComponent>());

        // 3. Initialize Character Controllers
        auto charView = m_Scene->GetRegistry().view<CharacterControllerComponent>();
        for (auto e : charView) {
            Entity entity = { e, m_Scene };
            auto& cc = entity.GetComponent<CharacterControllerComponent>();

            glm::mat4 worldTransform = m_Scene->GetWorldTransform(e);
            glm::vec3 worldTranslation;
            glm::quat worldRotation;
            glm::vec3 worldScale;
            Math::DecomposeTransform(worldTransform, worldTranslation, worldRotation, worldScale);

            JPH::Ref<JPH::Shape> shape;
            glm::vec3 offset = { 0.0f, 0.0f, 0.0f };
            float halfHeightOfCylinder = 0.5f;
            float radius = 0.4f;
            if (entity.HasComponent<CapsuleColliderComponent>()) {
                auto& caps = entity.GetComponent<CapsuleColliderComponent>();
                offset = caps.Offset;
                radius = SanitizeExtent(caps.Radius * std::max(std::abs(worldScale.x), std::abs(worldScale.z)));
                float totalHeight = SanitizeExtent(caps.Height * worldScale.y, radius * 2.0f + 0.02f);
                halfHeightOfCylinder = std::max(0.01f, (totalHeight * 0.5f) - radius);
                shape = new JPH::CapsuleShape(halfHeightOfCylinder, radius);
            } else {
                shape = new JPH::CapsuleShape(0.5f, 0.4f); // default fallback
            }

            JPH::CharacterVirtualSettings settings;
            settings.mShape = shape;
            settings.mSupportingVolume = JPH::Plane(JPH::Vec3::sAxisY(), -halfHeightOfCylinder); 
            settings.mMaxSlopeAngle = cc.MaxSlopeAngle;
            settings.mMass = std::max(0.01f, cc.Mass);

            if (cc.EnableInnerRigidBody) {
                float innerFraction = std::clamp(cc.InnerBodyFraction, 0.5f, 0.98f);
                float innerRadius = radius * innerFraction;
                float innerHalfHeight = halfHeightOfCylinder * innerFraction;
                settings.mInnerBodyShape = new JPH::CapsuleShape(innerHalfHeight, innerRadius);
                settings.mInnerBodyLayer = Layers::MOVING;
            }

            glm::vec3 charSpawnPos = worldTranslation + offset;
            JPH::CharacterVirtual* character = new JPH::CharacterVirtual(&settings, JPH::RVec3(charSpawnPos.x, charSpawnPos.y, charSpawnPos.z), SanitizeQuat(worldRotation), static_cast<uint64_t>(e), physicsSystem);
            if (boilerplate && boilerplate->CharContactListener) {
                character->SetListener(boilerplate->CharContactListener.get());
            }
            cc.RuntimeCharacter = character;
            if (boilerplate) {
                const auto& initCharTc = entity.GetComponent<TransformComponent>();
                boilerplate->LastCharacterTranslations[(uint32_t)e] = initCharTc.Translation;
                boilerplate->LastCharacterRotations[(uint32_t)e] = initCharTc.Rotation;
            }
            if (!character->GetInnerBodyID().IsInvalid()) {
                bodyInterface.SetUserData(character->GetInnerBodyID(), (uint64_t)e);
                cc.RuntimeInnerBodyID = character->GetInnerBodyID().GetIndexAndSequenceNumber();
            } else {
                cc.RuntimeInnerBodyID = 0xffffffff;
            }
        }

        physicsSystem->OptimizeBroadPhase();
    }

    void PhysicsWorld3D::OnRuntimeStop() {
        m_Accumulator = 0.0f;
        if (m_Scene) {
            auto rbView = m_Scene->GetRegistry().view<RigidbodyComponent>();
            for (auto e : rbView) {
                auto& rb = rbView.get<RigidbodyComponent>(e);
                rb.RuntimeBodyID = 0xffffffff;
            }
            auto charView = m_Scene->GetRegistry().view<CharacterControllerComponent>();
            for (auto e : charView) {
                auto& cc = charView.get<CharacterControllerComponent>(e);
                if (cc.RuntimeCharacter) {
                    delete static_cast<JPH::CharacterVirtual*>(cc.RuntimeCharacter);
                    cc.RuntimeCharacter = nullptr;
                    cc.RuntimeInnerBodyID = 0xffffffff;
                }
            }
        }

        if (m_JoltBoilerplate) {
            auto* jolt = static_cast<JoltBoilerplate*>(m_JoltBoilerplate);
            if (jolt->ContactListener) {
                jolt->ContactListener->m_PhysicsSystem = nullptr;
            }
            if (jolt->CharContactListener) {
                jolt->CharContactListener->m_PhysicsSystem = nullptr;
            }
        }

        if (m_PhysicsSystem) {
            delete static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
            m_PhysicsSystem = nullptr;
        }
        if (m_JoltBoilerplate) {
            delete static_cast<JoltBoilerplate*>(m_JoltBoilerplate);
            m_JoltBoilerplate = nullptr;
        }
    }

    void PhysicsWorld3D::DestroyBody(uint32_t entityID) {
        if (!m_PhysicsSystem || !m_Scene) return;

        auto* physicsSystem = (JPH::PhysicsSystem*)m_PhysicsSystem;
        auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
        JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();
        entt::entity e = (entt::entity)entityID;

        if (m_Scene->GetRegistry().valid(e)) {
            if (m_Scene->GetRegistry().all_of<RigidbodyComponent>(e)) {
                auto& rb = m_Scene->GetRegistry().get<RigidbodyComponent>(e);
                if (rb.RuntimeBodyID != 0xffffffff) {
                    const uint32_t oldBodyID = rb.RuntimeBodyID;
                    JPH::BodyID bodyID(oldBodyID);
                    bodyInterface.RemoveBody(bodyID);
                    bodyInterface.DestroyBody(bodyID);
                    rb.RuntimeBodyID = 0xffffffff;

                    if (jolt) {
                        jolt->LastPhysicsTranslations.erase(oldBodyID);
                        jolt->LastPhysicsRotations.erase(oldBodyID);
                        if (jolt->ContactListener) {
                            jolt->ContactListener->RemoveBodyContacts(bodyID);
                        }
                    }
                }
            }

            if (m_Scene->GetRegistry().all_of<CharacterControllerComponent>(e)) {
                auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
                if (cc.RuntimeCharacter) {
                    delete (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                    cc.RuntimeCharacter = nullptr;
                    cc.RuntimeInnerBodyID = 0xffffffff;
                }
                if (jolt) {
                    jolt->LastCharacterTranslations.erase(entityID);
                    jolt->LastCharacterRotations.erase(entityID);
                }
            }
        }

        if (jolt) {
            auto it = jolt->StaticBodyIDs.find(entityID);
            if (it != jolt->StaticBodyIDs.end()) {
                JPH::BodyID bodyID(it->second);
                bodyInterface.RemoveBody(bodyID);
                bodyInterface.DestroyBody(bodyID);
                if (jolt->ContactListener) {
                    jolt->ContactListener->RemoveBodyContacts(bodyID);
                }
                jolt->StaticBodyIDs.erase(it);
            }
            if (jolt->ContactListener) {
                jolt->ContactListener->RemoveEntityContacts(e);
            }
        }
    }

    void PhysicsWorld3D::OnUpdateRuntime(float deltaTime) {
        if (!m_PhysicsSystem || deltaTime <= 0.0f || std::isnan(deltaTime) || std::isinf(deltaTime)) return;

        // 0. Fixed-timestep accumulator & delta time clamping to prevent tunneling and spiral of death
        const float clampedDeltaTime = std::min(deltaTime, 0.25f);
        m_Accumulator += clampedDeltaTime;

        constexpr float fixedTimeStep = 1.0f / 60.0f; // Target 60Hz fixed simulation step (~16.67ms)
        constexpr int maxSteps = 4;                  // Maximum sub-steps per frame (~66.7ms physics budget)

        if (m_Accumulator < fixedTimeStep) {
            return;
        }

        auto* physicsSystem = (JPH::PhysicsSystem*)m_PhysicsSystem;
        auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
        JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();

        // 1. Sync parent-child & vehicle transforms from scene into Jolt world BEFORE updating
        auto syncView = m_Scene->GetRegistry().view<TransformComponent, RigidbodyComponent>();
        for (auto e : syncView) {
            Entity entity = { e, m_Scene };
            auto& tc = syncView.get<TransformComponent>(e);
            auto& rb = syncView.get<RigidbodyComponent>(e);
            if (rb.RuntimeBodyID == 0xffffffff) continue;

            if (entity.HasComponent<RelationshipComponent>() && entity.GetComponent<RelationshipComponent>().Parent != entt::null) {
                glm::mat4 worldTransform = m_Scene->GetWorldTransform(e);
                glm::vec3 worldTranslation;
                glm::quat worldRotation;
                glm::vec3 worldScale;
                Math::DecomposeTransform(worldTransform, worldTranslation, worldRotation, worldScale);

                JPH::BodyID bodyID(rb.RuntimeBodyID);
                bodyInterface.SetPositionAndRotation(bodyID, JPH::RVec3(worldTranslation.x, worldTranslation.y, worldTranslation.z), JPH::Quat(worldRotation.x, worldRotation.y, worldRotation.z, worldRotation.w), JPH::EActivation::Activate);
            } else if (rb.Type == RigidbodyComponent::BodyType::Kinematic) {
                JPH::BodyID bodyID(rb.RuntimeBodyID);
                glm::mat4 worldTransform = m_Scene->GetWorldTransform(e);
                glm::vec3 worldTranslation;
                glm::quat worldRotation;
                glm::vec3 worldScale;
                Math::DecomposeTransform(worldTransform, worldTranslation, worldRotation, worldScale);

                JPH::RVec3 curPos = bodyInterface.GetPosition(bodyID);
                JPH::Quat curRot = bodyInterface.GetRotation(bodyID);
                glm::vec3 prevPos(curPos.GetX(), curPos.GetY(), curPos.GetZ());
                glm::quat prevRot(curRot.GetW(), curRot.GetX(), curRot.GetY(), curRot.GetZ());

                glm::vec3 deltaPos = worldTranslation - prevPos;
                glm::quat normalizedPrevRot = glm::normalize(prevRot);
                glm::quat normalizedWorldRot = glm::normalize(worldRotation);
                if (glm::dot(normalizedWorldRot, normalizedPrevRot) < 0.0f) {
                    normalizedWorldRot = -normalizedWorldRot;
                }
                const bool hasTransDelta = glm::length(deltaPos) > 0.0001f;
                const bool hasRotDelta = std::abs(glm::dot(normalizedWorldRot, normalizedPrevRot)) < 0.999995f;

                if (hasTransDelta || hasRotDelta) {
                    const glm::quat deltaRot = hasRotDelta
                        ? (normalizedWorldRot * glm::inverse(normalizedPrevRot))
                        : glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                    const glm::quat invPrevRot = glm::inverse(normalizedPrevRot);
                    const int plannedSteps = std::min(maxSteps, std::max(1, (int)(m_Accumulator / fixedTimeStep)));
                    const float kinematicDt = fixedTimeStep * (float)plannedSteps;

                    // Carry dynamic riders resting atop moving and/or rotating kinematic platforms
                    if (entity.HasComponent<BoxColliderComponent>()) {
                        const glm::vec3 platHalf = glm::abs(entity.GetComponent<BoxColliderComponent>().Size * worldScale);

                        auto dynView = m_Scene->GetRegistry().view<TransformComponent, RigidbodyComponent>();
                        for (auto de : dynView) {
                            if (de == e) continue;
                            auto& dynRb = dynView.get<RigidbodyComponent>(de);
                            if (dynRb.Type != RigidbodyComponent::BodyType::Dynamic || dynRb.RuntimeBodyID == 0xffffffff) continue;

                            Entity dynEnt(de, m_Scene);
                            float riderHalfH = 0.5f;
                            float riderHalfXZ = 0.5f;
                            if (dynEnt.HasComponent<SphereColliderComponent>()) {
                                const auto& sc = dynEnt.GetComponent<SphereColliderComponent>();
                                float ms = std::max({ std::abs(dynEnt.GetComponent<TransformComponent>().Scale.x), std::abs(dynEnt.GetComponent<TransformComponent>().Scale.y), std::abs(dynEnt.GetComponent<TransformComponent>().Scale.z) });
                                riderHalfH = sc.Radius * ms;
                                riderHalfXZ = riderHalfH;
                            } else if (dynEnt.HasComponent<BoxColliderComponent>()) {
                                const auto& bc = dynEnt.GetComponent<BoxColliderComponent>();
                                const glm::vec3 s = glm::abs(dynEnt.GetComponent<TransformComponent>().Scale);
                                riderHalfH = bc.Size.y * s.y;
                                riderHalfXZ = std::max(bc.Size.x * s.x, bc.Size.z * s.z);
                            }

                            JPH::BodyID dynID(dynRb.RuntimeBodyID);
                            JPH::RVec3 dp = bodyInterface.GetPosition(dynID);
                            const glm::vec3 worldRel((float)dp.GetX() - prevPos.x, (float)dp.GetY() - prevPos.y, (float)dp.GetZ() - prevPos.z);
                            const glm::vec3 localRel = invPrevRot * worldRel;
                            const float riderBottomLocalY = localRel.y - riderHalfH;
                            const bool withinX = std::abs(localRel.x) <= (platHalf.x + riderHalfXZ * 0.5f);
                            const bool withinZ = std::abs(localRel.z) <= (platHalf.z + riderHalfXZ * 0.5f);
                            const bool restingOnTop = (riderBottomLocalY >= platHalf.y - 0.25f) && (riderBottomLocalY <= platHalf.y + 0.35f);

                            if (withinX && withinZ && restingOnTop) {
                                JPH::Vec3 dynVel = bodyInterface.GetLinearVelocity(dynID);
                                if (dynVel.GetY() < 1.5f) {
                                    if (hasRotDelta) {
                                        // Match kinematic linear + angular surface velocity so Jolt integrates 1.0x
                                        // orbit + yaw rotation without double-carrying or tipping on friction impulses.
                                        const glm::vec3 rotatedRel = deltaRot * worldRel;
                                        const glm::vec3 carryStep = glm::vec3(deltaPos.x, std::max(0.0f, deltaPos.y), deltaPos.z) + (rotatedRel - worldRel);
                                        const glm::vec3 carryVel = carryStep / kinematicDt;
                                        const float nextVy = (carryVel.y > 0.001f)
                                            ? std::max(dynVel.GetY(), carryVel.y)
                                            : dynVel.GetY();
                                        bodyInterface.SetLinearVelocity(dynID, JPH::Vec3(carryVel.x, nextVy, carryVel.z));

                                        if (!dynRb.FixedRotation) {
                                            glm::quat q = (deltaRot.w < 0.0f) ? -deltaRot : deltaRot;
                                            float sinHalf = std::sqrt(std::max(0.0f, 1.0f - q.w * q.w));
                                            if (sinHalf > 1e-6f) {
                                                glm::vec3 axis = glm::vec3(q.x, q.y, q.z) / sinHalf;
                                                float angSpeed = (2.0f * std::atan2(sinHalf, q.w)) / kinematicDt;
                                                bodyInterface.SetAngularVelocity(dynID, JPH::Vec3(axis.x * angSpeed, axis.y * angSpeed, axis.z * angSpeed));
                                            }
                                        }
                                        bodyInterface.ActivateBody(dynID);
                                    } else {
                                        bodyInterface.SetPosition(
                                            dynID,
                                            JPH::RVec3(dp.GetX() + deltaPos.x, dp.GetY() + std::max(0.0f, deltaPos.y), dp.GetZ() + deltaPos.z),
                                            JPH::EActivation::Activate
                                        );
                                    }
                                }
                            }
                        }
                    }

                    bodyInterface.MoveKinematic(
                        bodyID,
                        JPH::RVec3(worldTranslation.x, worldTranslation.y, worldTranslation.z),
                        JPH::Quat(worldRotation.x, worldRotation.y, worldRotation.z, worldRotation.w),
                        kinematicDt
                    );
                    if (jolt) {
                        jolt->LastPhysicsTranslations[rb.RuntimeBodyID] = tc.Translation;
                        jolt->LastPhysicsRotations[rb.RuntimeBodyID] = tc.Rotation;
                    }
                    tc.LastCheckedRotation = tc.Rotation;
                }
            } else {
                glm::vec3 prevPhysPos = tc.Translation;
                glm::vec3 prevPhysRot = tc.Rotation;
                if (jolt) {
                    if (auto posIt = jolt->LastPhysicsTranslations.find(rb.RuntimeBodyID); posIt != jolt->LastPhysicsTranslations.end()) {
                        prevPhysPos = posIt->second;
                    }
                    if (auto rotIt = jolt->LastPhysicsRotations.find(rb.RuntimeBodyID); rotIt != jolt->LastPhysicsRotations.end()) {
                        prevPhysRot = rotIt->second;
                    }
                }
                const bool transChanged = (tc.Translation.x != prevPhysPos.x || tc.Translation.y != prevPhysPos.y || tc.Translation.z != prevPhysPos.z);
                const bool rotChanged = (entity.HasComponent<NativeScriptComponent>() && entity.GetComponent<NativeScriptComponent>().ScriptName == "VehicleRigScript") ||
                                        (tc.Rotation.x != prevPhysRot.x || tc.Rotation.y != prevPhysRot.y || tc.Rotation.z != prevPhysRot.z);
                if (transChanged || rotChanged) {
                    JPH::BodyID bodyID(rb.RuntimeBodyID);
                    if (transChanged && rotChanged) {
                        glm::quat rot = tc.GetOrientation();
                        bodyInterface.SetPositionAndRotation(bodyID, JPH::RVec3(tc.Translation.x, tc.Translation.y, tc.Translation.z), JPH::Quat(rot.x, rot.y, rot.z, rot.w), JPH::EActivation::Activate);
                    } else if (transChanged) {
                        bodyInterface.SetPosition(bodyID, JPH::RVec3(tc.Translation.x, tc.Translation.y, tc.Translation.z), JPH::EActivation::Activate);
                    } else {
                        glm::quat rot = tc.GetOrientation();
                        bodyInterface.SetRotation(bodyID, JPH::Quat(rot.x, rot.y, rot.z, rot.w), JPH::EActivation::Activate);
                    }
                    if (jolt) {
                        jolt->LastPhysicsTranslations[rb.RuntimeBodyID] = tc.Translation;
                        jolt->LastPhysicsRotations[rb.RuntimeBodyID] = tc.Rotation;
                    }
                    tc.LastCheckedRotation = tc.Rotation;
                }
            }
        }

        auto charSyncView = m_Scene->GetRegistry().view<TransformComponent, CharacterControllerComponent>();
        for (auto e : charSyncView) {
            Entity entity = { e, m_Scene };
            auto& cc = charSyncView.get<CharacterControllerComponent>(e);
            if (!cc.RuntimeCharacter) continue;

            auto& tc = charSyncView.get<TransformComponent>(e);
            JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
            glm::vec3 offset = { 0.0f, 0.0f, 0.0f };
            if (entity.HasComponent<CapsuleColliderComponent>()) {
                offset = entity.GetComponent<CapsuleColliderComponent>().Offset;
            }

            const uint32_t id = (uint32_t)e;
            const bool hasParent = entity.HasComponent<RelationshipComponent>() && entity.GetComponent<RelationshipComponent>().Parent != entt::null;
            if (hasParent) {
                glm::mat4 worldTransform = m_Scene->GetWorldTransform(e);
                glm::vec3 worldTranslation;
                glm::quat worldRotation;
                glm::vec3 worldScale;
                Math::DecomposeTransform(worldTransform, worldTranslation, worldRotation, worldScale);

                glm::vec3 charPos = worldTranslation + offset;
                character->SetPosition(JPH::RVec3(charPos.x, charPos.y, charPos.z));
                character->SetRotation(JPH::Quat(worldRotation.x, worldRotation.y, worldRotation.z, worldRotation.w));
                if (jolt) {
                    jolt->LastCharacterTranslations[id] = tc.Translation;
                    jolt->LastCharacterRotations[id] = tc.Rotation;
                }
                continue;
            }

            glm::vec3 prevTrans = tc.Translation;
            glm::vec3 prevRot = tc.Rotation;
            if (jolt) {
                if (auto posIt = jolt->LastCharacterTranslations.find(id); posIt != jolt->LastCharacterTranslations.end()) {
                    prevTrans = posIt->second;
                }
                if (auto rotIt = jolt->LastCharacterRotations.find(id); rotIt != jolt->LastCharacterRotations.end()) {
                    prevRot = rotIt->second;
                }
            }
            const bool transChanged = (tc.Translation.x != prevTrans.x || tc.Translation.y != prevTrans.y || tc.Translation.z != prevTrans.z);
            const bool rotChanged = (tc.Rotation.x != prevRot.x || tc.Rotation.y != prevRot.y || tc.Rotation.z != prevRot.z);

            if (transChanged || rotChanged) {
                if (transChanged) {
                    glm::vec3 charPos = tc.Translation + offset;
                    character->SetPosition(JPH::RVec3(charPos.x, charPos.y, charPos.z));
                }
                if (rotChanged) {
                    glm::quat rot = tc.GetOrientation();
                    character->SetRotation(JPH::Quat(rot.x, rot.y, rot.z, rot.w));
                }
                if (jolt) {
                    jolt->LastCharacterTranslations[id] = tc.Translation;
                    jolt->LastCharacterRotations[id] = tc.Rotation;
                }
                tc.LastCheckedTranslation = tc.Translation;
                tc.LastCheckedRotation = tc.Rotation;
            }
        }

        // 2. Fixed-timestep simulation substepping loop
        auto charView = m_Scene->GetRegistry().view<CharacterControllerComponent>();
        int steps = 0;
        while (m_Accumulator >= fixedTimeStep && steps < maxSteps) {
            // Update character velocities and step CharacterVirtual with fixedTimeStep
            for (auto e : charView) {
                auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
                if (cc.RuntimeCharacter) {
                    JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                    JPH::Vec3 currentVelocity = character->GetLinearVelocity();
                    JPH::Vec3 gravity = physicsSystem->GetGravity();

                    if (character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround) {
                        if (currentVelocity.GetY() < 0.0f) {
                            currentVelocity.SetY(0.0f);
                        }
                        // Apply ground friction damping so character stops smoothly when movement inputs cease
                        float damping = std::exp(-10.0f * fixedTimeStep);
                        currentVelocity.SetX(currentVelocity.GetX() * damping);
                        currentVelocity.SetZ(currentVelocity.GetZ() * damping);
                        if (std::abs(currentVelocity.GetX()) < 0.01f) currentVelocity.SetX(0.0f);
                        if (std::abs(currentVelocity.GetZ()) < 0.01f) currentVelocity.SetZ(0.0f);
                    } else {
                        currentVelocity += gravity * fixedTimeStep;
                    }
                    character->SetLinearVelocity(currentVelocity);

                    JPH::CharacterVirtual::ExtendedUpdateSettings updateSettings;
                    updateSettings.mStickToFloorStepDown = JPH::Vec3(0, -cc.StickToFloorDistance, 0);
                    updateSettings.mWalkStairsStepUp = JPH::Vec3(0, cc.MaxStepHeight, 0);
                    updateSettings.mWalkStairsMinStepForward = 0.02f;
                    updateSettings.mWalkStairsStepForwardTest = 0.15f;
                    updateSettings.mWalkStairsCosAngleForwardContact = JPH::Cos(JPH::DegreesToRadians(75.0f));

                    JPH::ShapeFilter shapeFilter;
                    character->ExtendedUpdate(fixedTimeStep, gravity, updateSettings, *jolt->BPFilter, *jolt->ObjectFilter, *jolt->BodyFilter, shapeFilter, *jolt->TempAllocator);
                }
            }

            // Step Jolt physics system with fixedTimeStep (1 collision step per fixed sub-step)
            physicsSystem->Update(fixedTimeStep, 1, jolt->TempAllocator.get(), jolt->JobSystem.get());

            // Dispatch queued collision/trigger callbacks & impact sounds on the main thread (outside Jolt body locks)
            if (jolt && jolt->ContactListener) {
                jolt->ContactListener->FlushDeferredEvents();
            }

            m_Accumulator -= fixedTimeStep;
            steps++;
        }

        // If we reached max steps and still have accumulated time, discard excess to avoid spiral of death
        if (m_Accumulator >= fixedTimeStep) {
            m_Accumulator = 0.0f;
        }

        // 3. Extract resolved positions and rotations back to entities (only when simulation stepped)
        if (steps > 0) {
            for (auto e : charView) {
                auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
                if (cc.RuntimeCharacter) {
                    JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                    auto& transform = m_Scene->GetRegistry().get<TransformComponent>(e);
                    JPH::RVec3 pos = character->GetPosition();
                    JPH::Quat rot = character->GetRotation();

                    Entity entity = { e, m_Scene };
                    glm::vec3 offset = { 0.0f, 0.0f, 0.0f };
                    if (entity.HasComponent<CapsuleColliderComponent>()) {
                        offset = entity.GetComponent<CapsuleColliderComponent>().Offset;
                    }

                    glm::vec3 worldPos{ pos.GetX() - offset.x, pos.GetY() - offset.y, pos.GetZ() - offset.z };
                    glm::quat worldRot{ rot.GetW(), rot.GetX(), rot.GetY(), rot.GetZ() };
                    if (entity.HasComponent<RelationshipComponent>() && entity.GetComponent<RelationshipComponent>().Parent != entt::null) {
                        glm::mat4 parentWorldTransform = m_Scene->GetWorldTransform(entity.GetComponent<RelationshipComponent>().Parent);
                        glm::mat4 childWorldTransform = glm::translate(glm::mat4(1.0f), worldPos) * glm::toMat4(worldRot);
                        glm::mat4 childLocalTransform = glm::inverse(parentWorldTransform) * childWorldTransform;
                        
                        glm::vec3 localScale;
                        glm::quat localRot;
                        DecomposeTransform(childLocalTransform, transform.Translation, localRot, localScale);
                        transform.SetRotation(localRot);
                        transform.LastCheckedTranslation = transform.Translation;
                        transform.LastCheckedRotation = transform.Rotation;
                    } else {
                        transform.Translation = worldPos;
                        transform.SetRotation(worldRot);
                        transform.LastCheckedTranslation = transform.Translation;
                        transform.LastCheckedRotation = transform.Rotation;
                    }
                    if (jolt) {
                        jolt->LastCharacterTranslations[(uint32_t)e] = transform.Translation;
                        jolt->LastCharacterRotations[(uint32_t)e] = transform.Rotation;
                    }
                }
            }

            auto view = m_Scene->GetRegistry().view<RigidbodyComponent>();
            bool anyDynamicMoved = false;
            for (auto e : view) {
                Entity entity = { e, m_Scene };
                if (entity.HasComponent<CharacterControllerComponent>()) continue; // Managed by CharacterVirtual

                auto& transform = entity.GetComponent<TransformComponent>();
                auto& rb = entity.GetComponent<RigidbodyComponent>();
                if (rb.Type == RigidbodyComponent::BodyType::Static || rb.RuntimeBodyID == 0xffffffff) continue;

                JPH::BodyID bodyID(rb.RuntimeBodyID);
                JPH::RVec3 pos = bodyInterface.GetPosition(bodyID);
                JPH::Quat rot = bodyInterface.GetRotation(bodyID);

                glm::vec3 worldPos{ pos.GetX(), pos.GetY(), pos.GetZ() };
                glm::quat worldRot{ rot.GetW(), rot.GetX(), rot.GetY(), rot.GetZ() };

                if (entity.HasComponent<RelationshipComponent>() && entity.GetComponent<RelationshipComponent>().Parent != entt::null) {
                    glm::mat4 parentWorldTransform = m_Scene->GetWorldTransform(entity.GetComponent<RelationshipComponent>().Parent);
                    glm::mat4 childWorldTransform = glm::translate(glm::mat4(1.0f), worldPos) * glm::toMat4(worldRot);
                    glm::mat4 childLocalTransform = glm::inverse(parentWorldTransform) * childWorldTransform;
                    
                    glm::vec3 localScale;
                    glm::quat localRot;
                    Math::DecomposeTransform(childLocalTransform, transform.Translation, localRot, localScale);
                    transform.SetRotation(localRot);
                    transform.LastCheckedRotation = transform.Rotation;
                } else {
                    transform.Translation = worldPos;
                    transform.SetRotation(worldRot);
                    transform.LastCheckedRotation = transform.Rotation;
                }
                if (jolt) {
                    jolt->LastPhysicsTranslations[rb.RuntimeBodyID] = transform.Translation;
                    jolt->LastPhysicsRotations[rb.RuntimeBodyID] = transform.Rotation;
                }
                anyDynamicMoved = true;
            }
            if (anyDynamicMoved || !charView.empty()) {
                m_Scene->MarkSceneTransformDirty();
            }
        }
    }

    namespace {
        template<typename Fn>
        void WithActiveRigidbody(Scene* scene, void* physicsSysPtr, uint32_t entityID, Fn&& fn) {
            if (!scene || !physicsSysPtr) return;
            entt::entity handle = static_cast<entt::entity>(entityID);
            if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<RigidbodyComponent>(handle)) return;
            const auto& rb = scene->GetRegistry().get<RigidbodyComponent>(handle);
            if (rb.RuntimeBodyID == 0xffffffff) return;

            auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(physicsSysPtr);
            JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();
            JPH::BodyID bodyID(rb.RuntimeBodyID);
            bodyInterface.ActivateBody(bodyID);
            fn(bodyInterface, bodyID);
        }
    }

    void PhysicsWorld3D::AddLinearImpulse(uint32_t entityID, const glm::vec3& impulse) {
        if (!m_Scene) return;
        if (m_Scene->GetRegistry().all_of<RigidbodyComponent>((entt::entity)entityID)) {
            WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
                bi.AddImpulse(bodyID, JPH::Vec3(impulse.x, impulse.y, impulse.z));
            });
        } else if (m_Scene->GetRegistry().all_of<CharacterControllerComponent>((entt::entity)entityID)) {
            auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>((entt::entity)entityID);
            if (cc.RuntimeCharacter) {
                JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                JPH::Vec3 currentVel = character->GetLinearVelocity();
                float mass = std::max(0.1f, cc.Mass);
                character->SetLinearVelocity(currentVel + JPH::Vec3(impulse.x, impulse.y, impulse.z) / mass);
            }
        }
    }

    void PhysicsWorld3D::AddForce(uint32_t entityID, const glm::vec3& force) {
        WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
            bi.AddForce(bodyID, JPH::Vec3(force.x, force.y, force.z));
        });
    }

    void PhysicsWorld3D::AddForceAtPosition(uint32_t entityID, const glm::vec3& force, const glm::vec3& worldPosition) {
        WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
            bi.AddForce(bodyID, JPH::Vec3(force.x, force.y, force.z), JPH::RVec3(worldPosition.x, worldPosition.y, worldPosition.z));
        });
    }

    void PhysicsWorld3D::AddTorque(uint32_t entityID, const glm::vec3& torque) {
        WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
            bi.AddTorque(bodyID, JPH::Vec3(torque.x, torque.y, torque.z));
        });
    }

    void PhysicsWorld3D::AddAngularImpulse(uint32_t entityID, const glm::vec3& angularImpulse) {
        WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
            bi.AddAngularImpulse(bodyID, JPH::Vec3(angularImpulse.x, angularImpulse.y, angularImpulse.z));
        });
    }

    void PhysicsWorld3D::SetLinearVelocity(uint32_t entityID, const glm::vec3& velocity) {
        if (!m_Scene) return;
        if (m_Scene->GetRegistry().all_of<RigidbodyComponent>((entt::entity)entityID)) {
            WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
                bi.SetLinearVelocity(bodyID, JPH::Vec3(velocity.x, velocity.y, velocity.z));
            });
        } else if (m_Scene->GetRegistry().all_of<CharacterControllerComponent>((entt::entity)entityID)) {
            SetCharacterLinearVelocity(entityID, velocity);
        }
    }

    glm::vec3 PhysicsWorld3D::GetLinearVelocity(uint32_t entityID) {
        if (!m_Scene) return glm::vec3(0.0f);
        if (m_Scene->GetRegistry().all_of<RigidbodyComponent>((entt::entity)entityID)) {
            auto& rb = m_Scene->GetRegistry().get<RigidbodyComponent>((entt::entity)entityID);
            if (rb.RuntimeBodyID != 0xffffffff && m_PhysicsSystem) {
                auto* physicsSystem = (JPH::PhysicsSystem*)m_PhysicsSystem;
                JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();
                JPH::BodyID bodyID(rb.RuntimeBodyID);
                JPH::Vec3 vel = bodyInterface.GetLinearVelocity(bodyID);
                return glm::vec3(vel.GetX(), vel.GetY(), vel.GetZ());
            }
        } else if (m_Scene->GetRegistry().all_of<CharacterControllerComponent>((entt::entity)entityID)) {
            return GetCharacterLinearVelocity(entityID);
        }
        return glm::vec3(0.0f);
    }

    void PhysicsWorld3D::SetAngularVelocity(uint32_t entityID, const glm::vec3& angularVelocity) {
        WithActiveRigidbody(m_Scene, m_PhysicsSystem, entityID, [&](JPH::BodyInterface& bi, JPH::BodyID bodyID) {
            bi.SetAngularVelocity(bodyID, JPH::Vec3(angularVelocity.x, angularVelocity.y, angularVelocity.z));
        });
    }

    glm::vec3 PhysicsWorld3D::GetAngularVelocity(uint32_t entityID) {
        if (!m_Scene || !m_PhysicsSystem) return glm::vec3(0.0f);
        entt::entity handle = static_cast<entt::entity>(entityID);
        if (m_Scene->GetRegistry().valid(handle) && m_Scene->GetRegistry().all_of<RigidbodyComponent>(handle)) {
            const auto& rb = m_Scene->GetRegistry().get<RigidbodyComponent>(handle);
            if (rb.RuntimeBodyID != 0xffffffff) {
                auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
                JPH::Vec3 w = physicsSystem->GetBodyInterface().GetAngularVelocity(JPH::BodyID(rb.RuntimeBodyID));
                return glm::vec3(w.GetX(), w.GetY(), w.GetZ());
            }
        }
        return glm::vec3(0.0f);
    }

    void PhysicsWorld3D::SetUseCCD(uint32_t entityID, bool useCCD) {
        if (!m_Scene) return;
        const entt::entity e = static_cast<entt::entity>(entityID);
        if (m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<RigidbodyComponent>(e)) {
            auto& rb = m_Scene->GetRegistry().get<RigidbodyComponent>(e);
            rb.UseCCD = useCCD;
            if (rb.RuntimeBodyID != 0xffffffff && m_PhysicsSystem) {
                auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
                physicsSystem->GetBodyInterface().SetMotionQuality(
                    JPH::BodyID(rb.RuntimeBodyID),
                    (useCCD && rb.Type != RigidbodyComponent::BodyType::Static) ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete
                );
            }
        }
    }

    bool PhysicsWorld3D::IsUsingCCD(uint32_t entityID) {
        if (!m_Scene) return false;
        const entt::entity e = static_cast<entt::entity>(entityID);
        if (m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<RigidbodyComponent>(e)) {
            auto& rb = m_Scene->GetRegistry().get<RigidbodyComponent>(e);
            if (rb.RuntimeBodyID != 0xffffffff && m_PhysicsSystem) {
                auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
                return physicsSystem->GetBodyInterface().GetMotionQuality(JPH::BodyID(rb.RuntimeBodyID)) == JPH::EMotionQuality::LinearCast;
            }
            return rb.UseCCD;
        }
        return false;
    }

    void PhysicsWorld3D::Teleport(uint32_t entityID, const glm::vec3& position, bool resetVelocity) {
        if (!m_Scene) return;
        entt::entity e = (entt::entity)entityID;
        if (!m_Scene->GetRegistry().valid(e)) return;

        auto& reg = m_Scene->GetRegistry();
        if (reg.all_of<TransformComponent>(e)) {
            auto& tc = reg.get<TransformComponent>(e);
            tc.Translation = position;
            tc.LastCheckedTranslation = position;
        }

        auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
        auto* physicsSystem = (JPH::PhysicsSystem*)m_PhysicsSystem;

        if (reg.all_of<CharacterControllerComponent>(e)) {
            auto& cc = reg.get<CharacterControllerComponent>(e);
            if (cc.RuntimeCharacter) {
                JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                glm::vec3 offset(0.0f);
                if (reg.all_of<CapsuleColliderComponent>(e)) {
                    offset = reg.get<CapsuleColliderComponent>(e).Offset;
                }
                glm::vec3 charPos = position + offset;
                character->SetPosition(JPH::RVec3(charPos.x, charPos.y, charPos.z));
                if (resetVelocity) {
                    character->SetLinearVelocity(JPH::Vec3::sZero());
                }
                if (jolt && reg.all_of<TransformComponent>(e)) {
                    jolt->LastCharacterTranslations[entityID] = reg.get<TransformComponent>(e).Translation;
                }
            }
        } else if (physicsSystem && reg.all_of<RigidbodyComponent>(e)) {
            auto& rb = reg.get<RigidbodyComponent>(e);
            if (rb.RuntimeBodyID != 0xffffffff) {
                JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();
                JPH::BodyID bodyID(rb.RuntimeBodyID);
                JPH::EActivation activation = (rb.Type == RigidbodyComponent::BodyType::Static)
                    ? JPH::EActivation::DontActivate
                    : JPH::EActivation::Activate;
                bodyInterface.SetPosition(bodyID, JPH::RVec3(position.x, position.y, position.z), activation);
                if (resetVelocity && rb.Type != RigidbodyComponent::BodyType::Static) {
                    bodyInterface.SetLinearAndAngularVelocity(bodyID, JPH::Vec3::sZero(), JPH::Vec3::sZero());
                }
                if (jolt && reg.all_of<TransformComponent>(e)) {
                    jolt->LastPhysicsTranslations[rb.RuntimeBodyID] = reg.get<TransformComponent>(e).Translation;
                }
            }
        } else if (physicsSystem && jolt) {
            auto it = jolt->StaticBodyIDs.find(entityID);
            if (it != jolt->StaticBodyIDs.end() && it->second != 0xffffffff) {
                physicsSystem->GetBodyInterface().SetPosition(
                    JPH::BodyID(it->second),
                    JPH::RVec3(position.x, position.y, position.z),
                    JPH::EActivation::DontActivate
                );
            }
        }

        m_Scene->MarkSceneTransformDirty();
    }

    void PhysicsWorld3D::TeleportTransform(uint32_t entityID, const glm::vec3& position, const glm::vec3& eulerRotation, bool resetVelocity) {
        if (!m_Scene) return;
        entt::entity e = (entt::entity)entityID;
        if (!m_Scene->GetRegistry().valid(e)) return;

        auto& reg = m_Scene->GetRegistry();
        if (reg.all_of<TransformComponent>(e)) {
            auto& tc = reg.get<TransformComponent>(e);
            tc.Translation = position;
            tc.Rotation = eulerRotation;
            tc.LastCheckedTranslation = position;
            tc.LastCheckedRotation = eulerRotation;
        }

        const glm::quat q = glm::quat(eulerRotation);
        const JPH::Quat jQuat(q.x, q.y, q.z, q.w);

        auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
        auto* physicsSystem = (JPH::PhysicsSystem*)m_PhysicsSystem;

        if (reg.all_of<CharacterControllerComponent>(e)) {
            auto& cc = reg.get<CharacterControllerComponent>(e);
            if (cc.RuntimeCharacter) {
                JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                glm::vec3 offset(0.0f);
                if (reg.all_of<CapsuleColliderComponent>(e)) {
                    offset = reg.get<CapsuleColliderComponent>(e).Offset;
                }
                glm::vec3 charPos = position + offset;
                character->SetPosition(JPH::RVec3(charPos.x, charPos.y, charPos.z));
                character->SetRotation(jQuat);
                if (resetVelocity) {
                    character->SetLinearVelocity(JPH::Vec3::sZero());
                }
                if (jolt && reg.all_of<TransformComponent>(e)) {
                    jolt->LastCharacterTranslations[entityID] = reg.get<TransformComponent>(e).Translation;
                }
            }
        } else if (physicsSystem && reg.all_of<RigidbodyComponent>(e)) {
            auto& rb = reg.get<RigidbodyComponent>(e);
            if (rb.RuntimeBodyID != 0xffffffff) {
                JPH::BodyInterface& bodyInterface = physicsSystem->GetBodyInterface();
                JPH::BodyID bodyID(rb.RuntimeBodyID);
                JPH::EActivation activation = (rb.Type == RigidbodyComponent::BodyType::Static)
                    ? JPH::EActivation::DontActivate
                    : JPH::EActivation::Activate;
                bodyInterface.SetPositionAndRotation(bodyID, JPH::RVec3(position.x, position.y, position.z), jQuat, activation);
                if (resetVelocity && rb.Type != RigidbodyComponent::BodyType::Static) {
                    bodyInterface.SetLinearAndAngularVelocity(bodyID, JPH::Vec3::sZero(), JPH::Vec3::sZero());
                }
                if (jolt && reg.all_of<TransformComponent>(e)) {
                    jolt->LastPhysicsTranslations[rb.RuntimeBodyID] = reg.get<TransformComponent>(e).Translation;
                }
            }
        } else if (physicsSystem && jolt) {
            auto it = jolt->StaticBodyIDs.find(entityID);
            if (it != jolt->StaticBodyIDs.end() && it->second != 0xffffffff) {
                physicsSystem->GetBodyInterface().SetPositionAndRotation(
                    JPH::BodyID(it->second),
                    JPH::RVec3(position.x, position.y, position.z),
                    jQuat,
                    JPH::EActivation::DontActivate
                );
            }
        }

        m_Scene->MarkSceneTransformDirty();
    }

    namespace {
        JPH::BodyID ResolveEntityPhysicsBodyID(Scene* scene, JPH::BodyID& outSecondaryOrUnused, uint32_t entityID, uint32_t staticBodyId) {
            (void)outSecondaryOrUnused;
            entt::entity e = (entt::entity)entityID;
            if (!scene || !scene->GetRegistry().valid(e)) return JPH::BodyID();
            auto& reg = scene->GetRegistry();
            if (reg.all_of<RigidbodyComponent>(e)) {
                uint32_t id = reg.get<RigidbodyComponent>(e).RuntimeBodyID;
                if (id != 0xffffffff) return JPH::BodyID(id);
            }
            if (staticBodyId != 0xffffffff) return JPH::BodyID(staticBodyId);
            if (reg.all_of<CharacterControllerComponent>(e)) {
                uint32_t inner = reg.get<CharacterControllerComponent>(e).RuntimeInnerBodyID;
                if (inner != 0xffffffff) return JPH::BodyID(inner);
            }
            return JPH::BodyID();
        }
    }

    void PhysicsWorld3D::SetFriction(uint32_t entityID, float friction) {
        if (!m_Scene) return;
        float clamped = std::max(0.0f, friction);
        entt::entity e = (entt::entity)entityID;
        auto& reg = m_Scene->GetRegistry();
        if (!reg.valid(e)) return;

        if (reg.all_of<BoxColliderComponent>(e)) reg.get<BoxColliderComponent>(e).Friction = clamped;
        if (reg.all_of<SphereColliderComponent>(e)) reg.get<SphereColliderComponent>(e).Friction = clamped;
        if (reg.all_of<CapsuleColliderComponent>(e)) reg.get<CapsuleColliderComponent>(e).Friction = clamped;
        if (reg.all_of<MeshColliderComponent>(e)) reg.get<MeshColliderComponent>(e).Friction = clamped;

        if (m_PhysicsSystem) {
            auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
            uint32_t staticId = (jolt && jolt->StaticBodyIDs.count(entityID)) ? jolt->StaticBodyIDs[entityID] : 0xffffffff;
            JPH::BodyID unused;
            JPH::BodyID bodyID = ResolveEntityPhysicsBodyID(m_Scene, unused, entityID, staticId);
            if (!bodyID.IsInvalid()) {
                ((JPH::PhysicsSystem*)m_PhysicsSystem)->GetBodyInterface().SetFriction(bodyID, clamped);
            }
        }
    }

    float PhysicsWorld3D::GetFriction(uint32_t entityID) {
        if (!m_Scene) return 0.5f;
        entt::entity e = (entt::entity)entityID;
        auto& reg = m_Scene->GetRegistry();
        if (!reg.valid(e)) return 0.5f;

        if (m_PhysicsSystem) {
            auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
            uint32_t staticId = (jolt && jolt->StaticBodyIDs.count(entityID)) ? jolt->StaticBodyIDs[entityID] : 0xffffffff;
            JPH::BodyID unused;
            JPH::BodyID bodyID = ResolveEntityPhysicsBodyID(m_Scene, unused, entityID, staticId);
            if (!bodyID.IsInvalid()) {
                return ((JPH::PhysicsSystem*)m_PhysicsSystem)->GetBodyInterface().GetFriction(bodyID);
            }
        }
        if (reg.all_of<BoxColliderComponent>(e)) return reg.get<BoxColliderComponent>(e).Friction;
        if (reg.all_of<SphereColliderComponent>(e)) return reg.get<SphereColliderComponent>(e).Friction;
        if (reg.all_of<CapsuleColliderComponent>(e)) return reg.get<CapsuleColliderComponent>(e).Friction;
        if (reg.all_of<MeshColliderComponent>(e)) return reg.get<MeshColliderComponent>(e).Friction;
        return 0.5f;
    }

    void PhysicsWorld3D::SetRestitution(uint32_t entityID, float restitution) {
        if (!m_Scene) return;
        float clamped = std::clamp(restitution, 0.0f, 1.0f);
        entt::entity e = (entt::entity)entityID;
        auto& reg = m_Scene->GetRegistry();
        if (!reg.valid(e)) return;

        if (reg.all_of<BoxColliderComponent>(e)) reg.get<BoxColliderComponent>(e).Restitution = clamped;
        if (reg.all_of<SphereColliderComponent>(e)) reg.get<SphereColliderComponent>(e).Restitution = clamped;
        if (reg.all_of<CapsuleColliderComponent>(e)) reg.get<CapsuleColliderComponent>(e).Restitution = clamped;
        if (reg.all_of<MeshColliderComponent>(e)) reg.get<MeshColliderComponent>(e).Restitution = clamped;
        if (reg.all_of<CharacterControllerComponent>(e)) reg.get<CharacterControllerComponent>(e).RestitutionAgainstBodies = clamped;

        if (m_PhysicsSystem) {
            auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
            uint32_t staticId = (jolt && jolt->StaticBodyIDs.count(entityID)) ? jolt->StaticBodyIDs[entityID] : 0xffffffff;
            JPH::BodyID unused;
            JPH::BodyID bodyID = ResolveEntityPhysicsBodyID(m_Scene, unused, entityID, staticId);
            if (!bodyID.IsInvalid()) {
                ((JPH::PhysicsSystem*)m_PhysicsSystem)->GetBodyInterface().SetRestitution(bodyID, clamped);
            }
        }
    }

    float PhysicsWorld3D::GetRestitution(uint32_t entityID) {
        if (!m_Scene) return 0.0f;
        entt::entity e = (entt::entity)entityID;
        auto& reg = m_Scene->GetRegistry();
        if (!reg.valid(e)) return 0.0f;

        if (m_PhysicsSystem) {
            auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
            uint32_t staticId = (jolt && jolt->StaticBodyIDs.count(entityID)) ? jolt->StaticBodyIDs[entityID] : 0xffffffff;
            JPH::BodyID unused;
            JPH::BodyID bodyID = ResolveEntityPhysicsBodyID(m_Scene, unused, entityID, staticId);
            if (!bodyID.IsInvalid()) {
                return ((JPH::PhysicsSystem*)m_PhysicsSystem)->GetBodyInterface().GetRestitution(bodyID);
            }
        }
        if (reg.all_of<BoxColliderComponent>(e)) return reg.get<BoxColliderComponent>(e).Restitution;
        if (reg.all_of<SphereColliderComponent>(e)) return reg.get<SphereColliderComponent>(e).Restitution;
        if (reg.all_of<CapsuleColliderComponent>(e)) return reg.get<CapsuleColliderComponent>(e).Restitution;
        if (reg.all_of<MeshColliderComponent>(e)) return reg.get<MeshColliderComponent>(e).Restitution;
        if (reg.all_of<CharacterControllerComponent>(e)) return reg.get<CharacterControllerComponent>(e).RestitutionAgainstBodies;
        return 0.0f;
    }

    namespace {
        JPH::CharacterVirtual* GetCharacterVirtual(Scene* scene, uint32_t entityID) {
            if (!scene) return nullptr;
            const entt::entity e = static_cast<entt::entity>(entityID);
            auto& reg = scene->GetRegistry();
            if (!reg.valid(e) || !reg.all_of<CharacterControllerComponent>(e)) return nullptr;
            return static_cast<JPH::CharacterVirtual*>(reg.get<CharacterControllerComponent>(e).RuntimeCharacter);
        }
    }

    void PhysicsWorld3D::MoveCharacter(uint32_t entityID, const glm::vec3& velocity, float deltaTime) {
        (void)deltaTime;
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            JPH::Vec3 currentVel = character->GetLinearVelocity();
            character->SetLinearVelocity(JPH::Vec3(velocity.x, currentVel.GetY(), velocity.z));
        }
    }

    void PhysicsWorld3D::JumpCharacter(uint32_t entityID, float jumpSpeed) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            JPH::Vec3 vel = character->GetLinearVelocity();
            vel.SetY(jumpSpeed);
            character->SetLinearVelocity(vel);
        }
    }

    bool PhysicsWorld3D::IsCharacterSupported(uint32_t entityID) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            return character->IsSupported();
        }
        return false;
    }

    bool PhysicsWorld3D::IsCharacterOnGround(uint32_t entityID) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            return character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround;
        }
        return false;
    }

    bool PhysicsWorld3D::IsCharacterOnSteepGround(uint32_t entityID) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            return character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnSteepGround;
        }
        return false;
    }

    glm::vec3 PhysicsWorld3D::GetCharacterGroundNormal(uint32_t entityID) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            if (character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround ||
                character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnSteepGround) {
                JPH::Vec3 n = character->GetGroundNormal();
                return glm::vec3(n.GetX(), n.GetY(), n.GetZ());
            }
        }
        return glm::vec3(0.0f, 1.0f, 0.0f);
    }

    glm::vec3 PhysicsWorld3D::GetCharacterGroundVelocity(uint32_t entityID) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            if (character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnGround ||
                character->GetGroundState() == JPH::CharacterVirtual::EGroundState::OnSteepGround) {
                JPH::Vec3 v = character->GetGroundVelocity();
                return glm::vec3(v.GetX(), v.GetY(), v.GetZ());
            }
        }
        return glm::vec3(0.0f);
    }

    glm::vec3 PhysicsWorld3D::GetCharacterLinearVelocity(uint32_t entityID) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            JPH::Vec3 v = character->GetLinearVelocity();
            return glm::vec3(v.GetX(), v.GetY(), v.GetZ());
        }
        return glm::vec3(0.0f);
    }

    void PhysicsWorld3D::SetCharacterLinearVelocity(uint32_t entityID, const glm::vec3& velocity) {
        if (auto* character = GetCharacterVirtual(m_Scene, entityID)) {
            character->SetLinearVelocity(JPH::Vec3(velocity.x, velocity.y, velocity.z));
        }
    }

    void PhysicsWorld3D::SetCharacterPosition(uint32_t entityID, const glm::vec3& position) {
        entt::entity e = (entt::entity)entityID;
        if (m_Scene && m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<CharacterControllerComponent>(e)) {
            auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
            if (cc.RuntimeCharacter) {
                JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                character->SetPosition(JPH::RVec3(position.x, position.y, position.z));
                if (m_Scene->GetRegistry().all_of<TransformComponent>(e)) {
                    glm::vec3 offset(0.0f);
                    if (m_Scene->GetRegistry().all_of<CapsuleColliderComponent>(e)) {
                        offset = m_Scene->GetRegistry().get<CapsuleColliderComponent>(e).Offset;
                    }
                    auto& tc = m_Scene->GetRegistry().get<TransformComponent>(e);
                    if (!(m_Scene->GetRegistry().all_of<RelationshipComponent>(e) &&
                          m_Scene->GetRegistry().get<RelationshipComponent>(e).Parent != entt::null)) {
                        tc.Translation = position - offset;
                        tc.LastCheckedTranslation = tc.Translation;
                    }
                    if (auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate) {
                        jolt->LastCharacterTranslations[entityID] = tc.Translation;
                    }
                }
            }
        }
    }

    void PhysicsWorld3D::SetCharacterRotation(uint32_t entityID, const glm::quat& rotation) {
        entt::entity e = (entt::entity)entityID;
        if (m_Scene && m_Scene->GetRegistry().valid(e) && m_Scene->GetRegistry().all_of<CharacterControllerComponent>(e)) {
            auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
            if (cc.RuntimeCharacter) {
                JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;
                character->SetRotation(JPH::Quat(rotation.x, rotation.y, rotation.z, rotation.w));
                if (m_Scene->GetRegistry().all_of<TransformComponent>(e)) {
                    auto& tc = m_Scene->GetRegistry().get<TransformComponent>(e);
                    if (!(m_Scene->GetRegistry().all_of<RelationshipComponent>(e) &&
                          m_Scene->GetRegistry().get<RelationshipComponent>(e).Parent != entt::null)) {
                        tc.SetRotation(rotation);
                        tc.LastCheckedRotation = tc.Rotation;
                    }
                    if (auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate) {
                        jolt->LastCharacterRotations[entityID] = tc.Rotation;
                    }
                }
            }
        }
    }

    bool PhysicsWorld3D::SetCharacterShapeDimensions(uint32_t entityID, float height, float radius) {
        if (!m_Scene || !m_PhysicsSystem || !m_JoltBoilerplate) return false;
        entt::entity e = (entt::entity)entityID;
        if (!m_Scene->GetRegistry().valid(e) || !m_Scene->GetRegistry().all_of<CharacterControllerComponent>(e)) return false;

        auto& cc = m_Scene->GetRegistry().get<CharacterControllerComponent>(e);
        if (!cc.RuntimeCharacter) return false;

        auto* physicsSystem = (JPH::PhysicsSystem*)m_PhysicsSystem;
        auto* jolt = (JoltBoilerplate*)m_JoltBoilerplate;
        JPH::CharacterVirtual* character = (JPH::CharacterVirtual*)cc.RuntimeCharacter;

        glm::vec3 worldScale(1.0f);
        if (m_Scene->GetRegistry().all_of<TransformComponent>(e)) {
            worldScale = m_Scene->GetRegistry().get<TransformComponent>(e).Scale;
        }

        float prevHeight = height;
        if (m_Scene->GetRegistry().all_of<CapsuleColliderComponent>(e)) {
            prevHeight = m_Scene->GetRegistry().get<CapsuleColliderComponent>(e).Height;
        }

        float scaledRadius = std::max(0.05f, radius * std::max(worldScale.x, worldScale.z));
        float totalHeight = std::max(scaledRadius * 2.0f + 0.02f, height * worldScale.y);
        float halfHeightOfCylinder = std::max(0.01f, (totalHeight * 0.5f) - scaledRadius);
        JPH::Ref<JPH::Shape> newShape = new JPH::CapsuleShape(halfHeightOfCylinder, scaledRadius);

        // Anchor bottom of capsule to floor plane when resizing vertically
        float heightDelta = (height - prevHeight) * worldScale.y;
        JPH::RVec3 oldPos = character->GetPosition();
        if (std::abs(heightDelta) > 0.001f) {
            character->SetPosition(JPH::RVec3(oldPos.GetX(), oldPos.GetY() + heightDelta * 0.5f, oldPos.GetZ()));
        }

        if (!character->SetShape(newShape, 0.05f, *jolt->BPFilter, *jolt->ObjectFilter, *jolt->BodyFilter, JPH::ShapeFilter(), *jolt->TempAllocator)) {
            character->SetPosition(oldPos);
            return false;
        }

        if (std::abs(heightDelta) > 0.001f && m_Scene->GetRegistry().all_of<TransformComponent>(e)) {
            auto& tc = m_Scene->GetRegistry().get<TransformComponent>(e);
            tc.Translation.y += heightDelta * 0.5f;
            tc.LastCheckedTranslation = tc.Translation;
            if (jolt && jolt->LastCharacterTranslations.count(entityID)) {
                jolt->LastCharacterTranslations[entityID].y = tc.Translation.y;
            }
        }

        if (m_Scene->GetRegistry().all_of<CapsuleColliderComponent>(e)) {
            auto& caps = m_Scene->GetRegistry().get<CapsuleColliderComponent>(e);
            caps.Height = height;
            caps.Radius = radius;
        }

        if (!character->GetInnerBodyID().IsInvalid()) {
            float innerFraction = std::clamp(cc.InnerBodyFraction, 0.5f, 0.98f);
            JPH::Ref<JPH::Shape> innerShape = new JPH::CapsuleShape(halfHeightOfCylinder * innerFraction, scaledRadius * innerFraction);
            physicsSystem->GetBodyInterface().SetShape(character->GetInnerBodyID(), innerShape, false, JPH::EActivation::Activate);
        }

        return true;
    }

    HitResult PhysicsWorld3D::Raycast(const glm::vec3& origin, const glm::vec3& direction, float distance) {
        return RaycastIgnoring(origin, direction, distance, 0xFFFFFFFF);
    }

    HitResult PhysicsWorld3D::RaycastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float distance, uint32_t ignoreEntityID) {
        HitResult result;
        if (!m_PhysicsSystem || !m_JoltBoilerplate || !std::isfinite(distance) || distance <= 0.0f) return result;
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
            !std::isfinite(direction.x) || !std::isfinite(direction.y) || !std::isfinite(direction.z)) {
            return result;
        }

        auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
        auto* jolt = static_cast<JoltBoilerplate*>(m_JoltBoilerplate);

        class IgnoreEntityBodyFilter final : public JPH::BodyFilter {
        public:
            IgnoreEntityBodyFilter(const JPH::BodyFilter* base, const JPH::BodyInterface* bodyIf, uint32_t ignoreID)
                : m_Base(base), m_BodyInterface(bodyIf), m_IgnoreID(ignoreID) {}
            bool ShouldCollide(const JPH::BodyID& inBodyID) const override {
                if (m_Base && !m_Base->ShouldCollide(inBodyID)) return false;
                if (m_IgnoreID != 0xFFFFFFFF && m_BodyInterface) {
                    if ((uint32_t)m_BodyInterface->GetUserData(inBodyID) == m_IgnoreID) return false;
                }
                return true;
            }
            bool ShouldCollideLocked(const JPH::Body& inBody) const override {
                if (inBody.IsSensor()) return false;
                if (m_Base && !m_Base->ShouldCollideLocked(inBody)) return false;
                if (m_IgnoreID != 0xFFFFFFFF && (uint32_t)inBody.GetUserData() == m_IgnoreID) return false;
                return true;
            }
        private:
            const JPH::BodyFilter* m_Base;
            const JPH::BodyInterface* m_BodyInterface;
            uint32_t m_IgnoreID;
        };

        IgnoreEntityBodyFilter bodyFilter(jolt->BodyFilter.get(), &physicsSystem->GetBodyInterfaceNoLock(), ignoreEntityID);

        JPH::RRayCast ray(JPH::RVec3(origin.x, origin.y, origin.z), JPH::Vec3(direction.x, direction.y, direction.z) * distance);
        JPH::RayCastResult hit;

        if (physicsSystem->GetNarrowPhaseQuery().CastRay(JPH::RRayCast(ray), hit, *jolt->BPFilter, *jolt->ObjectFilter, bodyFilter)) {
            uint32_t entityHandle = (uint32_t)physicsSystem->GetBodyInterface().GetUserData(hit.mBodyID);
            if (!m_Scene || !m_Scene->GetRegistry().valid((entt::entity)entityHandle)) {
                return result;
            }
            result.Hit = true;
            result.EntityID = entityHandle;
            JPH::RVec3 hitPos = ray.GetPointOnRay(hit.mFraction);
            result.Position = { hitPos.GetX(), hitPos.GetY(), hitPos.GetZ() };
            result.Distance = hit.mFraction * distance;
            
            JPH::BodyLockRead lock(physicsSystem->GetBodyLockInterface(), hit.mBodyID);
            if (lock.Succeeded()) {
                const JPH::Body& body = lock.GetBody();
                JPH::Vec3 normal = body.GetWorldSpaceSurfaceNormal(hit.mSubShapeID2, hitPos);
                result.Normal = { normal.GetX(), normal.GetY(), normal.GetZ() };
            }
        }

        return result;
    }

    HitResult PhysicsWorld3D::SphereCast(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance) {
        HitResult result;
        if (!m_PhysicsSystem || !m_JoltBoilerplate || !std::isfinite(distance) || distance <= 0.0f ||
            !std::isfinite(radius) || radius <= 0.0f) {
            return result;
        }
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
            !std::isfinite(direction.x) || !std::isfinite(direction.y) || !std::isfinite(direction.z)) {
            return result;
        }

        auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
        auto* jolt = static_cast<JoltBoilerplate*>(m_JoltBoilerplate);

        JPH::Ref<JPH::SphereShape> sphere = new JPH::SphereShape(SanitizeExtent(radius));
        JPH::RShapeCast shapeCast(sphere.GetPtr(), JPH::Vec3::sReplicate(1.0f), JPH::RMat44::sTranslation(JPH::RVec3(origin.x, origin.y, origin.z)), JPH::Vec3(direction.x, direction.y, direction.z) * distance);
        
        JPH::ShapeCastSettings settings;
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;

        physicsSystem->GetNarrowPhaseQuery().CastShape(shapeCast, settings, JPH::RVec3::sZero(), collector, *jolt->BPFilter, *jolt->ObjectFilter, *jolt->BodyFilter);

        if (collector.HadHit()) {
            uint32_t entityHandle = static_cast<uint32_t>(physicsSystem->GetBodyInterface().GetUserData(collector.mHit.mBodyID2));
            if (!m_Scene || !m_Scene->GetRegistry().valid(static_cast<entt::entity>(entityHandle))) {
                return result;
            }
            result.Hit = true;
            result.EntityID = entityHandle;
            result.Distance = collector.mHit.mFraction * distance;
            JPH::RVec3 hitPos = shapeCast.GetPointOnRay(collector.mHit.mFraction) + collector.mHit.mContactPointOn2;
            result.Position = { hitPos.GetX(), hitPos.GetY(), hitPos.GetZ() };
            JPH::Vec3 normal = -collector.mHit.mPenetrationAxis;
            const float nLenSq = normal.LengthSq();
            if (nLenSq > 1e-8f) {
                normal /= std::sqrt(nLenSq);
                result.Normal = { normal.GetX(), normal.GetY(), normal.GetZ() };
            } else {
                result.Normal = { 0.0f, 1.0f, 0.0f };
            }
        }

        return result;
    }

    HitResult PhysicsWorld3D::SphereCastIgnoring(const glm::vec3& origin, const glm::vec3& direction, float radius, float distance, uint32_t ignoreEntityID) {
        HitResult result;
        if (!m_PhysicsSystem || !m_JoltBoilerplate || !std::isfinite(distance) || distance <= 0.0f ||
            !std::isfinite(radius) || radius <= 0.0f) {
            return result;
        }
        if (!std::isfinite(origin.x) || !std::isfinite(origin.y) || !std::isfinite(origin.z) ||
            !std::isfinite(direction.x) || !std::isfinite(direction.y) || !std::isfinite(direction.z)) {
            return result;
        }

        auto* physicsSystem = static_cast<JPH::PhysicsSystem*>(m_PhysicsSystem);
        auto* jolt = static_cast<JoltBoilerplate*>(m_JoltBoilerplate);

        class IgnoreEntityBodyFilter final : public JPH::BodyFilter {
        public:
            IgnoreEntityBodyFilter(const JPH::BodyFilter* base, const JPH::BodyInterface* bodyIf, uint32_t ignoreID)
                : m_Base(base), m_BodyInterface(bodyIf), m_IgnoreID(ignoreID) {}
            bool ShouldCollide(const JPH::BodyID& inBodyID) const override {
                if (m_Base && !m_Base->ShouldCollide(inBodyID)) return false;
                if (m_IgnoreID != 0xFFFFFFFF && m_BodyInterface) {
                    if ((uint32_t)m_BodyInterface->GetUserData(inBodyID) == m_IgnoreID) return false;
                }
                return true;
            }
            bool ShouldCollideLocked(const JPH::Body& inBody) const override {
                if (inBody.IsSensor()) return false;
                if (m_Base && !m_Base->ShouldCollideLocked(inBody)) return false;
                if (m_IgnoreID != 0xFFFFFFFF && (uint32_t)inBody.GetUserData() == m_IgnoreID) return false;
                return true;
            }
        private:
            const JPH::BodyFilter* m_Base;
            const JPH::BodyInterface* m_BodyInterface;
            uint32_t m_IgnoreID;
        };

        IgnoreEntityBodyFilter bodyFilter(jolt->BodyFilter.get(), &physicsSystem->GetBodyInterfaceNoLock(), ignoreEntityID);

        JPH::Ref<JPH::SphereShape> sphere = new JPH::SphereShape(SanitizeExtent(radius));
        JPH::RShapeCast shapeCast(
            sphere.GetPtr(),
            JPH::Vec3::sReplicate(1.0f),
            JPH::RMat44::sTranslation(JPH::RVec3(origin.x, origin.y, origin.z)),
            JPH::Vec3(direction.x, direction.y, direction.z) * distance
        );

        JPH::ShapeCastSettings settings;
        JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;
        physicsSystem->GetNarrowPhaseQuery().CastShape(shapeCast, settings, JPH::RVec3::sZero(), collector, *jolt->BPFilter, *jolt->ObjectFilter, bodyFilter);

        if (collector.HadHit()) {
            uint32_t entityHandle = static_cast<uint32_t>(physicsSystem->GetBodyInterface().GetUserData(collector.mHit.mBodyID2));
            if (!m_Scene || !m_Scene->GetRegistry().valid(static_cast<entt::entity>(entityHandle))) {
                return result;
            }
            result.Hit = true;
            result.EntityID = entityHandle;
            result.Distance = collector.mHit.mFraction * distance;
            const JPH::RVec3 hitPos = collector.mHit.mContactPointOn2;
            result.Position = { hitPos.GetX(), hitPos.GetY(), hitPos.GetZ() };
            JPH::Vec3 normal = -collector.mHit.mPenetrationAxis;
            const float nLenSq = normal.LengthSq();
            if (nLenSq > 1e-8f) {
                normal /= std::sqrt(nLenSq);
                result.Normal = { normal.GetX(), normal.GetY(), normal.GetZ() };
            } else {
                result.Normal = { 0.0f, 1.0f, 0.0f };
            }
        }

        return result;
    }

    struct Physics3DRegistration {
        Physics3DRegistration() {
            PhysicsWorld::Register3D(
                [](Scene* scene) -> std::unique_ptr<IPhysicsWorld> {
                    return std::make_unique<PhysicsWorld3D>(scene);
                },
                PhysicsWorld3D::Init,
                PhysicsWorld3D::Shutdown
            );
        }
    };
    static Physics3DRegistration s_3DRegistration;

}
