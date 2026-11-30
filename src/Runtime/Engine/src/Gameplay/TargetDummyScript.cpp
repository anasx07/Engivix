#include "Engivix/Gameplay/TargetDummyScript.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Core/Log.h"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

namespace Engivix {

    REGISTER_SCRIPT(TargetDummyScript);
    static ScriptRegistrar<PatrolAIScript> s_PatrolAIScript_Registrar("PatrolAIScript");
    static ScriptRegistrar<CombatEnemyScript> s_CombatEnemyScript_Registrar("CombatEnemyScript");

    namespace {
        class BTCallbackNode : public BTNode {
        public:
            using Fn = std::function<EBTStatus(Entity, float)>;
            BTCallbackNode(const std::string& name, Fn fn) : m_Fn(std::move(fn)) { Name = name; }
        protected:
            EBTStatus OnTick(Entity entity, float dt) override {
                return m_Fn ? m_Fn(entity, dt) : EBTStatus::Failure;
            }
        private:
            Fn m_Fn;
        };
    }

    void TargetDummyScript::OnCreate() {
        auto entity = GetEntity();
        if (!entity) return;

        auto& tc = GetComponent<TransformComponent>();
        m_InitialY = tc.Translation.y;
        glm::vec3 initFwd = tc.GetForward();
        m_FacingYaw = std::atan2(-initFwd.x, -initFwd.z);

        // ────── 1. Ensure CombatComponent ──────
        if (!entity.HasComponent<CombatComponent>()) {
            entity.AddComponent<CombatComponent>();
        }
        auto& combat = entity.GetComponent<CombatComponent>();
        if (combat.MaxHealth <= 0.0f) {
            combat.MaxHealth = MaxHealth;
            combat.Health = MaxHealth;
        } else {
            MaxHealth = combat.MaxHealth;
        }
        if (combat.MaxPoise <= 0.0f) {
            combat.MaxPoise = MaxPoise;
            combat.Poise = MaxPoise;
        } else {
            MaxPoise = combat.MaxPoise;
        }
        combat.PoiseRecoveryRate = PoiseRecoveryRate;
        combat.StaggerDuration = StaggerDuration;
        combat.IsDead = false;
        combat.IsStaggered = false;

        // Hook up Combat callbacks
        combat.OnDamageReceived = [this](const DamageEvent& ev) {
            DamageFlashTimer = 0.15f;
            TriggerWobbleImpulse(ev.ImpactImpulse, glm::length(ev.ImpactImpulse));

            // Alert CombatAI when struck even from outside FOV
            if (Mode == EAIMode::CombatAI && ev.AttackerEntityID != 0xFFFFFFFF && GetScene()) {
                Entity attacker((entt::entity)ev.AttackerEntityID, GetScene());
                if (attacker.IsValid() && attacker.HasComponent<TransformComponent>()) {
                    AcquireAggro(attacker);
                }
            }

            // Optional impact sound
            if (HasComponent<AudioSourceComponent>()) {
                auto& asc = GetComponent<AudioSourceComponent>();
                asc.IsPlaying = true;
            }

            if (OnDummyHit) {
                OnDummyHit(ev);
            }
        };

        combat.OnPoiseBreak = [this]() {
            AbortAttack();
            State = ETargetDummyState::Staggered;
            TriggerWobbleImpulse(glm::vec3(0.0f, 0.0f, -1.0f), 45.0f);
            if (OnDummyStagger) {
                OnDummyStagger();
            }
        };

        combat.OnAttackParried = [this](Entity parriedBy) {
            AbortAttack();
            State = ETargetDummyState::Staggered;
            TriggerWobbleImpulse(glm::vec3(0.0f, 0.0f, 1.0f), 65.0f);
            if (OnParried) {
                OnParried(parriedBy);
            }
            if (OnDummyStagger) {
                OnDummyStagger();
            }
        };

        combat.OnStaggerRecovered = [this]() {
            if (State != ETargetDummyState::Dead && State != ETargetDummyState::Falling) {
                if (Mode == EAIMode::CombatAI && HasAggro && TargetPlayer) {
                    State = ETargetDummyState::Chasing;
                } else if (Mode == EAIMode::PatrolWaypoints || (!PatrolWaypoints.empty() && Mode == EAIMode::CombatAI)) {
                    State = ETargetDummyState::Patrolling;
                } else {
                    State = ETargetDummyState::Idle;
                }
            }
        };

        combat.OnDeath = [this]() {
            AbortAttack();
            ClearAggro();
            State = ETargetDummyState::Falling;
            m_DeathFallTimer = 0.0f;
            m_FallPitch = 0.0f;

            // Disable localized hurtboxes so dead bodies don't intercept hits
            if (HasComponent<HurtboxComponent>()) {
                GetComponent<HurtboxComponent>().Enabled = false;
            }

            if (OnDummyDeath) {
                OnDummyDeath();
            }
        };

        // ────── 2. Ensure HurtboxComponent ──────
        if (!entity.HasComponent<HurtboxComponent>()) {
            auto& hurtbox = entity.AddComponent<HurtboxComponent>();
            hurtbox.Hurtboxes.clear();

            // Head (offset y = 0.0m -> with humanoid fallback at y = 1.65m, radius 0.22m, 2.0x headshot critical multiplier)
            HurtboxShape head;
            head.Name = "Head";
            head.BoneName = "";
            head.Part = EBodyPart::Head;
            head.LocalOffset = { 0.0f, 0.0f, 0.0f };
            head.Radius = 0.22f;
            head.Height = 0.0f;
            head.DamageMultiplier = 2.0f;
            head.PoiseDamageMultiplier = 2.5f;
            hurtbox.Hurtboxes.push_back(head);

            // Torso (offset y = 0.0m -> with humanoid fallback at y = 1.0m, radius 0.30m, height 0.5m, 1.0x standard multiplier)
            HurtboxShape torso;
            torso.Name = "Torso";
            torso.BoneName = "";
            torso.Part = EBodyPart::Torso;
            torso.LocalOffset = { 0.0f, 0.0f, 0.0f };
            torso.Radius = 0.30f;
            torso.Height = 0.5f;
            torso.DamageMultiplier = 1.0f;
            torso.PoiseDamageMultiplier = 1.0f;
            hurtbox.Hurtboxes.push_back(torso);

            // Legs (offset y = -0.15m -> with humanoid fallback at y = 0.30m, radius 0.22m, height 0.45m, 0.8x low-damage multiplier)
            HurtboxShape legs;
            legs.Name = "Legs";
            legs.BoneName = "";
            legs.Part = EBodyPart::LeftLeg;
            legs.LocalOffset = { 0.0f, -0.15f, 0.0f };
            legs.Radius = 0.22f;
            legs.Height = 0.45f;
            legs.DamageMultiplier = 0.8f;
            legs.PoiseDamageMultiplier = 0.8f;
            hurtbox.Hurtboxes.push_back(legs);
        }

        // ────── 3. Ensure FloatingHealthBarComponent ──────
        if (ShowFloatingHealthBar && !entity.HasComponent<FloatingHealthBarComponent>()) {
            auto& hb = entity.AddComponent<FloatingHealthBarComponent>();
            hb.HeightOffset = HealthBarHeight;
            hb.BarWidth = HealthBarWidth;
            hb.BarHeight = HealthBarThickness;
        }

        if (HasComponent<NativeScriptComponent>()) {
            auto& nsc = GetComponent<NativeScriptComponent>();
            auto itWp = nsc.StoredVariables.find("PatrolWaypoints");
            if (itWp != nsc.StoredVariables.end() && itWp->second.type() == typeid(std::vector<glm::vec3>)) {
                PatrolWaypoints = std::any_cast<std::vector<glm::vec3>>(itWp->second);
            }
            auto itAggro = nsc.StoredVariables.find("AggroRadius");
            if (itAggro != nsc.StoredVariables.end() && itAggro->second.type() == typeid(float)) {
                AggroRadius = std::any_cast<float>(itAggro->second);
            }
            auto itDmg = nsc.StoredVariables.find("AttackDamage");
            if (itDmg != nsc.StoredVariables.end() && itDmg->second.type() == typeid(float)) {
                AttackDamage = std::any_cast<float>(itDmg->second);
            }
        }

        if (Mode == EAIMode::CombatAI) {
            if (!entity.HasComponent<BlackboardComponent>()) {
                entity.AddComponent<BlackboardComponent>();
            }
            if (!entity.HasComponent<BehaviorTreeComponent>()) {
                entity.AddComponent<BehaviorTreeComponent>();
            }
            if (!entity.HasComponent<MeleeWeaponTracerComponent>()) {
                entity.AddComponent<MeleeWeaponTracerComponent>();
            }
            auto& tracer = entity.GetComponent<MeleeWeaponTracerComponent>();
            tracer.SocketBoneName = "";
            tracer.BaseDamage = AttackDamage;
            tracer.BasePoiseDamage = AttackPoiseDamage;
            tracer.KnockbackForce = AttackKnockback;
            tracer.TracerRadius = 0.22f;
            tracer.StopAttack();

            BuildCombatBehaviorTree();
            State = PatrolWaypoints.empty() ? ETargetDummyState::Idle : ETargetDummyState::Patrolling;
        } else if (Mode == EAIMode::PatrolWaypoints) {
            State = ETargetDummyState::Patrolling;
        } else {
            State = ETargetDummyState::Idle;
        }
    }

    void TargetDummyScript::OnCollisionBegin(Entity other) {
        if (IsDead() || m_ImpactCooldownTimer > 0.0f || !other) return;

        // Check if other is a dynamic physics body (e.g. crate, rock, vehicle)
        float bodyMass = 0.0f;
        glm::vec3 bodyVel(0.0f);

        if (other.HasComponent<RigidbodyComponent>()) {
            auto& rb = other.GetComponent<RigidbodyComponent>();
            if (rb.Type == RigidbodyComponent::BodyType::Static) return;
            bodyMass = rb.Mass > 0.0f ? rb.Mass : 15.0f;

            if (auto* pw = GetScene()->GetPhysicsWorld()) {
                bodyVel = pw->GetLinearVelocity((uint32_t)other.GetHandle());
            }

            // Fallback: check PhysicsImpactSoundComponent for recorded contact speed
            if (glm::length(bodyVel) < 0.05f && other.HasComponent<PhysicsImpactSoundComponent>()) {
                float lastSpeed = other.GetComponent<PhysicsImpactSoundComponent>().LastImpactVelocity;
                if (lastSpeed > 0.1f) {
                    auto& myTc = GetComponent<TransformComponent>();
                    auto& otherTc = other.GetComponent<TransformComponent>();
                    glm::vec3 dir = myTc.Translation - otherTc.Translation;
                    dir.y = 0.0f;
                    if (glm::length(dir) > 0.001f) {
                        bodyVel = glm::normalize(dir) * lastSpeed;
                    }
                }
            }
        }

        float impactSpeed = glm::length(bodyVel);
        if (impactSpeed >= MinCrateImpactSpeed && bodyMass > 0.0f) {
            // Calculate kinetic impulse: J = m * v
            float impulseMagnitude = bodyMass * impactSpeed;
            float damage = std::clamp(impulseMagnitude * CrateDamageMultiplier, MinCollisionDamage, MaxCollisionDamage);
            float poiseDamage = std::clamp(impulseMagnitude * CratePoiseDamageMultiplier, 15.0f, 150.0f);

            glm::vec3 hitNormal = (impactSpeed > 0.001f) ? glm::normalize(bodyVel) : glm::vec3(0.0f, 0.0f, 1.0f);
            hitNormal.y = 0.0f;
            if (glm::length(hitNormal) > 0.001f) {
                hitNormal = glm::normalize(hitNormal);
            }

            // Record fall direction in case of fatal impact
            m_FallDirection = hitNormal;

            DamageEvent ev;
            ev.AttackerEntityID = (uint32_t)other.GetHandle();
            ev.TargetEntityID = (uint32_t)GetEntity().GetHandle();
            ev.BaseDamage = damage;
            ev.FinalDamage = damage;
            ev.PoiseDamage = poiseDamage;
            ev.FinalPoiseDamage = poiseDamage;
            ev.DamageType = EDamageType::Blunt;
            ev.HitBodyPart = EBodyPart::Torso;
            ev.HitPoint = other.GetComponent<TransformComponent>().Translation;
            ev.ImpactImpulse = hitNormal * impulseMagnitude;

            if (HasComponent<CombatComponent>()) {
                auto& combat = GetComponent<CombatComponent>();
                combat.ProcessIncomingHit(ev, GetEntity(), GetScene());
            }

            // Physical knockback impulse to target dummy
            if (auto* pw = GetScene()->GetPhysicsWorld()) {
                pw->AddLinearImpulse((uint32_t)GetEntity().GetHandle(), hitNormal * (impulseMagnitude * KnockbackMultiplier));
            }

            m_ImpactCooldownTimer = ImpactCooldownDuration;
        }
    }

    void TargetDummyScript::OnUpdate(float deltaTime) {
        if (deltaTime <= 0.0f) return;

        // Timers
        if (m_ImpactCooldownTimer > 0.0f) m_ImpactCooldownTimer -= deltaTime;
        if (DamageFlashTimer > 0.0f) DamageFlashTimer -= deltaTime;
        if (m_AttackCooldownTimer > 0.0f) m_AttackCooldownTimer = std::max(0.0f, m_AttackCooldownTimer - deltaTime);

        // Update Combat state (poise regeneration, stagger countdown)
        if (HasComponent<CombatComponent>()) {
            GetComponent<CombatComponent>().UpdateCombat(deltaTime, GetEntity(), GetScene());
        }

        // State Machine
        if (State == ETargetDummyState::Falling) {
            UpdateDeathFall(deltaTime);
        } else if (State == ETargetDummyState::Dead) {
            // Remained fallen on the ground
        } else {
            if (State != ETargetDummyState::Staggered) {
                if (Mode == EAIMode::CombatAI) {
                    UpdateCombatAI(deltaTime);
                } else if (State == ETargetDummyState::Patrolling) {
                    UpdateNavMeshPatrol(deltaTime);
                }
            }

            UpdateSpringWobble(deltaTime);

            if (ShowFloatingHealthBar) {
                RenderHealthBar();
            }
            if (ShowAttackTelegraph && IsAttacking()) {
                RenderCombatTelegraph();
            }
        }
    }

    void TargetDummyScript::ApplyDamage(float amount, EDamageType type, const glm::vec3& hitDir, float poiseDamage) {
        if (IsDead() || !HasComponent<CombatComponent>()) return;

        m_FallDirection = hitDir;

        float pDmg = (poiseDamage >= 0.0f) ? poiseDamage : (amount * 0.75f);

        DamageEvent ev;
        ev.AttackerEntityID = 0xFFFFFFFF;
        ev.TargetEntityID = (uint32_t)GetEntity().GetHandle();
        ev.BaseDamage = amount;
        ev.FinalDamage = amount;
        ev.PoiseDamage = pDmg;
        ev.FinalPoiseDamage = pDmg;
        ev.BodyPartMultiplier = 1.0f;
        ev.DamageType = type;
        ev.HitBodyPart = EBodyPart::Torso;
        ev.HitPoint = GetComponent<TransformComponent>().Translation;
        ev.ImpactImpulse = hitDir * (amount * 2.0f);

        GetComponent<CombatComponent>().ProcessIncomingHit(ev, GetEntity(), GetScene());
    }

    void TargetDummyScript::ApplyImpulse(const glm::vec3& impulse) {
        float len = glm::length(impulse);
        if (len > 0.001f) {
            TriggerWobbleImpulse(impulse, len);
            if (auto* pw = GetScene()->GetPhysicsWorld()) {
                pw->AddLinearImpulse((uint32_t)GetEntity().GetHandle(), impulse * KnockbackMultiplier);
            }
        }
    }

    void TargetDummyScript::ResetDummy(const glm::vec3& position) {
        AbortAttack();
        ClearAggro();

        auto& tc = GetComponent<TransformComponent>();
        tc.Translation = position;
        tc.SetRotation(glm::vec3(0.0f));
        m_InitialY = position.y;
        m_FacingYaw = 0.0f;
        m_AttackCooldownTimer = 0.0f;
        WobbleAngle = glm::vec2(0.0f);
        WobbleVelocity = glm::vec2(0.0f);
        m_DeathFallTimer = 0.0f;
        m_FallPitch = 0.0f;

        if (HasComponent<CombatComponent>()) {
            auto& combat = GetComponent<CombatComponent>();
            combat.Health = MaxHealth;
            combat.Poise = MaxPoise;
            combat.IsDead = false;
            combat.IsStaggered = false;
        }

        if (HasComponent<HurtboxComponent>()) {
            GetComponent<HurtboxComponent>().Enabled = true;
        }

        if (Mode == EAIMode::CombatAI) {
            State = PatrolWaypoints.empty() ? ETargetDummyState::Idle : ETargetDummyState::Patrolling;
        } else {
            State = (Mode == EAIMode::PatrolWaypoints ? ETargetDummyState::Patrolling : ETargetDummyState::Idle);
        }
    }

    float TargetDummyScript::GetHealthRatio() const {
        if (!HasComponent<CombatComponent>()) return 1.0f;
        const auto& combat = GetComponent<CombatComponent>();
        return combat.MaxHealth > 0.0f ? std::clamp(combat.Health / combat.MaxHealth, 0.0f, 1.0f) : 0.0f;
    }

    float TargetDummyScript::GetPoiseRatio() const {
        if (!HasComponent<CombatComponent>()) return 1.0f;
        const auto& combat = GetComponent<CombatComponent>();
        return combat.MaxPoise > 0.0f ? std::clamp(combat.Poise / combat.MaxPoise, 0.0f, 1.0f) : 0.0f;
    }

    void TargetDummyScript::TriggerWobbleImpulse(const glm::vec3& impulseDir, float magnitude) {
        float impulseNorm = std::min(1.0f, magnitude / 100.0f);
        float kick = impulseNorm * 12.0f;

        glm::vec3 dir = impulseDir;
        dir.y = 0.0f;
        if (glm::length(dir) > 0.001f) {
            dir = glm::normalize(dir);
        } else {
            dir = glm::vec3(0.0f, 0.0f, -1.0f);
        }

        // Apply impulse to pitch (Z) and roll (X)
        WobbleVelocity.x += -dir.z * kick;
        WobbleVelocity.y += dir.x * kick;
    }

    void TargetDummyScript::UpdateSpringWobble(float deltaTime) {
        glm::vec2 springForce = -WobbleStiffness * WobbleAngle;
        glm::vec2 dampingForce = -WobbleDamping * WobbleVelocity;
        glm::vec2 acceleration = springForce + dampingForce;

        WobbleVelocity += acceleration * deltaTime;
        WobbleAngle += WobbleVelocity * deltaTime;

        WobbleAngle.x = std::clamp(WobbleAngle.x, -MaxWobbleAngle, MaxWobbleAngle);
        WobbleAngle.y = std::clamp(WobbleAngle.y, -MaxWobbleAngle, MaxWobbleAngle);

        auto& tc = GetComponent<TransformComponent>();
        glm::quat yawQuat = glm::angleAxis(m_FacingYaw, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::quat wobbleQuat = glm::quat(glm::vec3(WobbleAngle.x, 0.0f, WobbleAngle.y));
        tc.SetRotation(yawQuat * wobbleQuat);
    }

    void TargetDummyScript::UpdateDeathFall(float deltaTime) {
        m_DeathFallTimer += deltaTime;
        float t = std::clamp(m_DeathFallTimer / DeathFallDuration, 0.0f, 1.0f);
        float easeIn = t * t; // Accelerates downward under gravity

        m_FallPitch = easeIn * glm::radians(90.0f);

        auto& tc = GetComponent<TransformComponent>();
        tc.Rotation.x = m_FallPitch;
        tc.Rotation.z = 0.0f;

        // Drop center of mass to touch ground
        tc.Translation.y = m_InitialY - (easeIn * 0.70f);

        if (t >= 1.0f) {
            State = ETargetDummyState::Dead;
            if (HasComponent<AudioSourceComponent>()) {
                auto& asc = GetComponent<AudioSourceComponent>();
                asc.IsPlaying = true;
            }
        }
    }

    void TargetDummyScript::UpdateNavMeshPatrol(float deltaTime) {
        if (PatrolWaypoints.empty()) return;

        // Waiting at current waypoint
        if (m_WaitTimer > 0.0f) {
            m_WaitTimer -= deltaTime;
            if (m_WaitTimer <= 0.0f) {
                CurrentWaypointIndex = (CurrentWaypointIndex + 1) % PatrolWaypoints.size();
                auto& tc = GetComponent<TransformComponent>();
                m_ActivePath = NavMeshManager::Get().FindPath(tc.Translation, PatrolWaypoints[CurrentWaypointIndex]);
                m_PathIndex = 0;
            }
            return;
        }

        // Initialize path if not yet active
        if (m_ActivePath.empty()) {
            auto& tc = GetComponent<TransformComponent>();
            m_ActivePath = NavMeshManager::Get().FindPath(tc.Translation, PatrolWaypoints[CurrentWaypointIndex]);
            m_PathIndex = 0;
            if (m_ActivePath.empty()) {
                m_WaitTimer = WaypointWaitTime;
                return;
            }
        }

        // Advance along path
        auto& tc = GetComponent<TransformComponent>();
        glm::vec3 target = m_ActivePath[m_PathIndex];
        glm::vec3 diff = target - tc.Translation;
        diff.y = 0.0f;
        float dist = glm::length(diff);

        if (dist < WaypointArrivalThreshold) {
            m_PathIndex++;
            if (m_PathIndex >= m_ActivePath.size()) {
                m_ActivePath.clear();
                m_WaitTimer = WaypointWaitTime;
                if (OnWaypointReached) {
                    OnWaypointReached(CurrentWaypointIndex);
                }
            }
        } else {
            glm::vec3 moveDir = diff / dist;
            tc.Translation += moveDir * (PatrolSpeed * deltaTime);
            FaceTargetDirection(moveDir, deltaTime);
        }
    }

    // ─────────────────────────────────────────────────────────────────────────────
    // Active Combat AI: Perception, BehaviorTree, NavMesh Chase & Windup Attacks
    // ─────────────────────────────────────────────────────────────────────────────

    void TargetDummyScript::BuildCombatBehaviorTree() {
        if (!HasComponent<BehaviorTreeComponent>()) return;
        auto& bt = GetComponent<BehaviorTreeComponent>();

        auto rootSelector = std::make_shared<BTSelector>();
        rootSelector->Name = "CombatAI_Root";

        // Branch 1: Attack State / Initiation
        auto attackNode = std::make_shared<BTCallbackNode>("AttackSequence", [this](Entity /*e*/, float dt) -> EBTStatus {
            if (IsDead() || IsStaggered()) return EBTStatus::Failure;

            if (State == ETargetDummyState::AttackWindup) {
                m_AttackPhaseTimer -= dt;
                if (TargetPlayer && TargetPlayer.IsValid() && TargetPlayer.HasComponent<TransformComponent>()) {
                    glm::vec3 toTarget = TargetPlayer.GetComponent<TransformComponent>().Translation - GetComponent<TransformComponent>().Translation;
                    toTarget.y = 0.0f;
                    FaceTargetDirection(toTarget, dt);
                }

                // Visual windup anticipation lean back
                float windupProgress = GetWindupProgress();
                WobbleAngle.x = glm::mix(0.0f, -0.25f, windupProgress);

                if (m_AttackPhaseTimer <= 0.0f) {
                    State = ETargetDummyState::Attacking;
                    m_AttackPhaseTimer = AttackActiveDuration;
                    m_AttackStruckThisSwing = true;

                    if (HasComponent<MeleeWeaponTracerComponent>()) {
                        auto& tracer = GetComponent<MeleeWeaponTracerComponent>();
                        tracer.BaseDamage = AttackDamage;
                        tracer.BasePoiseDamage = AttackPoiseDamage;
                        tracer.KnockbackForce = AttackKnockback;
                        UpdateWeaponSwingOffsets(0.0f);
                        tracer.StartAttack(AttackActiveDuration);
                    }
                    if (OnAttackStrike) OnAttackStrike();
                }
                return EBTStatus::Running;
            }

            if (State == ETargetDummyState::Attacking) {
                m_AttackPhaseTimer -= dt;
                float swingT = 1.0f - std::clamp(m_AttackPhaseTimer / std::max(0.001f, AttackActiveDuration), 0.0f, 1.0f);
                WobbleAngle.x = glm::mix(-0.25f, 0.22f, swingT);

                if (HasComponent<MeleeWeaponTracerComponent>()) {
                    UpdateWeaponSwingOffsets(swingT);
                }

                if (m_AttackPhaseTimer <= 0.0f) {
                    if (HasComponent<MeleeWeaponTracerComponent>()) {
                        GetComponent<MeleeWeaponTracerComponent>().StopAttack();
                    }
                    State = ETargetDummyState::AttackRecovery;
                    m_AttackPhaseTimer = AttackRecoveryDuration;
                    m_AttackCooldownTimer = AttackCooldown;
                }
                return EBTStatus::Running;
            }

            if (State == ETargetDummyState::AttackRecovery) {
                m_AttackPhaseTimer -= dt;
                if (m_AttackPhaseTimer <= 0.0f) {
                    State = (HasAggro && TargetPlayer) ? ETargetDummyState::Chasing : ETargetDummyState::Idle;
                    return EBTStatus::Success;
                }
                return EBTStatus::Running;
            }

            // Trigger new attack if aggroed, within AttackRange, and cooldown elapsed
            if (HasAggro && TargetPlayer && TargetPlayer.IsValid() && TargetPlayer.HasComponent<TransformComponent>()) {
                float dist = glm::distance(
                    glm::vec3(GetComponent<TransformComponent>().Translation.x, 0.0f, GetComponent<TransformComponent>().Translation.z),
                    glm::vec3(TargetPlayer.GetComponent<TransformComponent>().Translation.x, 0.0f, TargetPlayer.GetComponent<TransformComponent>().Translation.z)
                );
                if (dist <= AttackRange && m_AttackCooldownTimer <= 0.0f) {
                    StartAttackWindup();
                    return EBTStatus::Running;
                }
            }

            return EBTStatus::Failure;
        });

        // Branch 2: Chase Perceived Player via NavMesh
        auto chaseNode = std::make_shared<BTCallbackNode>("ChaseTarget", [this](Entity /*e*/, float dt) -> EBTStatus {
            if (IsDead() || IsStaggered() || !HasAggro || !TargetPlayer || !TargetPlayer.IsValid()) {
                return EBTStatus::Failure;
            }
            UpdateNavMeshChase(dt);
            return EBTStatus::Running;
        });

        // Branch 3: Patrol Waypoints or Idle Fallback
        auto patrolIdleNode = std::make_shared<BTCallbackNode>("PatrolOrIdle", [this](Entity /*e*/, float dt) -> EBTStatus {
            if (IsDead() || IsStaggered()) return EBTStatus::Failure;
            if (!PatrolWaypoints.empty()) {
                State = ETargetDummyState::Patrolling;
                UpdateNavMeshPatrol(dt);
                return EBTStatus::Running;
            }
            State = ETargetDummyState::Idle;
            return EBTStatus::Success;
        });

        rootSelector->Children.push_back(attackNode);
        rootSelector->Children.push_back(chaseNode);
        rootSelector->Children.push_back(patrolIdleNode);
        bt.Root = rootSelector;
    }

    Entity TargetDummyScript::FindPlayerTarget() const {
        Scene* scene = GetScene();
        if (!scene) return Entity();

        Entity self = GetEntity();
        glm::vec3 myPos = GetComponent<TransformComponent>().Translation;

        Entity bestTarget;
        float bestDist = 1e9f;

        auto& reg = scene->GetRegistry();
        // Prioritize entities with PlayerControllerComponent (active player characters)
        for (auto e : reg.view<TransformComponent, PlayerControllerComponent>()) {
            if (self && e == self.GetHandle()) continue;
            Entity cand(e, scene);
            if (cand.HasComponent<CombatComponent>() && cand.GetComponent<CombatComponent>().IsDead) continue;

            float d = glm::distance(myPos, cand.GetComponent<TransformComponent>().Translation);
            if (d < bestDist) {
                bestDist = d;
                bestTarget = cand;
            }
        }
        return bestTarget;
    }

    bool TargetDummyScript::CanPerceiveTarget(Entity target, float& outDistance) const {
        outDistance = 1e9f;
        if (!target || !target.IsValid() || !target.HasComponent<TransformComponent>()) return false;
        if (target.HasComponent<CombatComponent>() && target.GetComponent<CombatComponent>().IsDead) return false;

        glm::vec3 myPos = GetComponent<TransformComponent>().Translation;
        glm::vec3 targetPos = target.GetComponent<TransformComponent>().Translation;
        outDistance = glm::distance(myPos, targetPos);

        float maxRange = HasAggro ? LoseAggroRadius : AggroRadius;
        if (outDistance > maxRange) return false;

        // Cone FOV check (only required during initial acquisition; once aggroed, keeps tracking within LoseAggroRadius)
        if (!HasAggro && PerceptionFOV < 359.0f && outDistance > 0.5f) {
            glm::vec3 fwd = glm::angleAxis(m_FacingYaw, glm::vec3(0.0f, 1.0f, 0.0f)) * glm::vec3(0.0f, 0.0f, -1.0f);
            glm::vec3 flatToTarget = glm::vec3(targetPos.x - myPos.x, 0.0f, targetPos.z - myPos.z);
            float flatLen = glm::length(flatToTarget);
            if (flatLen > 0.001f) {
                float cosAngle = glm::dot(glm::normalize(fwd), flatToTarget / flatLen);
                float minCos = std::cos(glm::radians(PerceptionFOV * 0.5f));
                if (cosAngle < minCos) return false;
            }
        }

        // Line of Sight Raycast check (offset origin outside self capsule to prevent self-intersection)
        if (RequireLineOfSight && GetScene()) {
            if (PhysicsWorld* pw = GetScene()->GetPhysicsWorld()) {
                glm::vec3 rayOrigin = myPos + EyeOffset;
                glm::vec3 rayTarget = targetPos + glm::vec3(0.0f, 1.3f, 0.0f);
                glm::vec3 rayVec = rayTarget - rayOrigin;
                float rayLen = glm::length(rayVec);
                if (rayLen > 0.7f) {
                    glm::vec3 rayDir = rayVec / rayLen;
                    float selfRadius = HasComponent<CapsuleColliderComponent>() ? GetComponent<CapsuleColliderComponent>().Radius : 0.4f;
                    float startPad = selfRadius + 0.15f;
                    HitResult hit = pw->Raycast(rayOrigin + rayDir * startPad, rayDir, rayLen - startPad);
                    uint32_t selfID = (uint32_t)GetEntity().GetHandle();
                    uint32_t targetID = (uint32_t)target.GetHandle();
                    if (hit.Hit && hit.EntityID != selfID && hit.EntityID != targetID) {
                        return false;
                    }
                }
            }
        }

        return true;
    }

    void TargetDummyScript::AcquireAggro(Entity target) {
        if (!target || !target.IsValid() || !target.HasComponent<TransformComponent>()) return;
        bool newlyAcquired = (!HasAggro || TargetPlayer.GetHandle() != target.GetHandle());
        TargetPlayer = target;
        HasAggro = true;
        LastKnownTargetPos = target.GetComponent<TransformComponent>().Translation;

        if (HasComponent<BlackboardComponent>()) {
            auto& bb = GetComponent<BlackboardComponent>();
            bb.Set<bool>("HasAggro", true);
            bb.Set<int>("TargetEntityID", static_cast<int>((uint32_t)target.GetHandle()));
        }

        if (newlyAcquired && OnAggroAcquired) {
            OnAggroAcquired(target);
        }
    }

    void TargetDummyScript::ClearAggro() {
        bool hadAggro = HasAggro;
        HasAggro = false;
        TargetPlayer = Entity();
        m_ActivePath.clear();

        if (HasComponent<BlackboardComponent>()) {
            auto& bb = GetComponent<BlackboardComponent>();
            bb.Set<bool>("HasAggro", false);
            bb.Set<int>("TargetEntityID", -1);
        }

        if (hadAggro && OnAggroLost) {
            OnAggroLost();
        }
    }

    void TargetDummyScript::StartAttackWindup() {
        State = ETargetDummyState::AttackWindup;
        m_AttackPhaseTimer = AttackWindupDuration;
        m_AttackStruckThisSwing = false;
        if (HasComponent<MeleeWeaponTracerComponent>()) {
            GetComponent<MeleeWeaponTracerComponent>().StopAttack();
        }
        if (OnAttackWindupStart) {
            OnAttackWindupStart();
        }
    }

    void TargetDummyScript::AbortAttack() {
        if (HasComponent<MeleeWeaponTracerComponent>()) {
            GetComponent<MeleeWeaponTracerComponent>().StopAttack();
        }
        m_AttackPhaseTimer = 0.0f;
        m_AttackStruckThisSwing = false;
    }

    float TargetDummyScript::GetWindupProgress() const {
        if (State != ETargetDummyState::AttackWindup || AttackWindupDuration <= 0.0001f) {
            return (State == ETargetDummyState::Attacking) ? 1.0f : 0.0f;
        }
        return std::clamp(1.0f - (m_AttackPhaseTimer / AttackWindupDuration), 0.0f, 1.0f);
    }

    void TargetDummyScript::FaceTargetDirection(const glm::vec3& dir, float deltaTime) {
        glm::vec3 flat = { dir.x, 0.0f, dir.z };
        float len = glm::length(flat);
        if (len < 0.001f) return;
        flat /= len;

        float desiredYaw = std::atan2(-flat.x, -flat.z);
        float diff = glm::mod(desiredYaw - m_FacingYaw + glm::pi<float>(), glm::two_pi<float>()) - glm::pi<float>();
        m_FacingYaw += diff * glm::clamp(TurnSmoothing * deltaTime, 0.0f, 1.0f);
        m_FacingYaw = glm::mod(m_FacingYaw + glm::pi<float>(), glm::two_pi<float>()) - glm::pi<float>();
    }

    void TargetDummyScript::UpdateWeaponSwingOffsets(float progress) {
        if (!HasComponent<MeleeWeaponTracerComponent>()) return;
        auto& tracer = GetComponent<MeleeWeaponTracerComponent>();

        // Swing across a horizontal 120-degree arc in front of the enemy (-Z forward)
        float angleRad = glm::mix(glm::radians(60.0f), glm::radians(-60.0f), std::clamp(progress, 0.0f, 1.0f));
        glm::vec3 swingDir = glm::vec3(std::sin(angleRad), 0.0f, -std::cos(angleRad));

        tracer.BaseOffset = glm::vec3(0.0f, 1.05f, 0.0f) + swingDir * 0.45f;
        tracer.TipOffset = glm::vec3(0.0f, 1.05f, 0.0f) + swingDir * std::max(1.35f, AttackRange * 0.85f);
    }

    void TargetDummyScript::UpdateNavMeshChase(float deltaTime) {
        if (!TargetPlayer || !TargetPlayer.IsValid() || !TargetPlayer.HasComponent<TransformComponent>()) return;

        State = ETargetDummyState::Chasing;
        auto& tc = GetComponent<TransformComponent>();
        glm::vec3 myPos = tc.Translation;
        glm::vec3 playerPos = TargetPlayer.GetComponent<TransformComponent>().Translation;

        glm::vec3 planarDiff = playerPos - myPos;
        planarDiff.y = 0.0f;
        float distToPlayer = glm::length(planarDiff);

        // Always orient toward the player while pursuing
        FaceTargetDirection(planarDiff, deltaTime);

        // Stop stepping closer once comfortably inside attack reach
        if (distToPlayer <= AttackRange * 0.72f) {
            return;
        }

        m_RepathTimer -= deltaTime;
        if (m_RepathTimer <= 0.0f) {
            m_RepathTimer = RepathInterval;
            std::vector<glm::vec3> navPath = NavMeshManager::Get().FindPath(myPos, playerPos);
            if (!navPath.empty()) {
                m_ActivePath = std::move(navPath);
                m_PathIndex = 0;
            } else {
                m_ActivePath.clear();
            }
        }

        glm::vec3 stepTarget = playerPos;
        if (!m_ActivePath.empty() && m_PathIndex < m_ActivePath.size()) {
            stepTarget = m_ActivePath[m_PathIndex];
            glm::vec3 wpDiff = stepTarget - myPos;
            wpDiff.y = 0.0f;
            if (glm::length(wpDiff) < WaypointArrivalThreshold) {
                m_PathIndex++;
                if (m_PathIndex < m_ActivePath.size()) {
                    stepTarget = m_ActivePath[m_PathIndex];
                } else {
                    stepTarget = playerPos;
                }
            }
        }

        glm::vec3 moveDiff = stepTarget - myPos;
        moveDiff.y = 0.0f;
        float moveDist = glm::length(moveDiff);
        if (moveDist > 0.01f) {
            glm::vec3 moveDir = moveDiff / moveDist;
            float maxStep = ChaseSpeed * deltaTime;
            float clampedStep = std::min(maxStep, std::max(0.0f, distToPlayer - AttackRange * 0.65f));
            tc.Translation += moveDir * clampedStep;
        }
    }

    void TargetDummyScript::UpdateCombatAI(float deltaTime) {
        // 1. Acquire / Validate target perception
        if (!TargetPlayer || !TargetPlayer.IsValid()) {
            Entity found = FindPlayerTarget();
            float dist = 1e9f;
            if (found && CanPerceiveTarget(found, dist)) {
                AcquireAggro(found);
            }
        } else {
            float dist = 1e9f;
            bool perceived = CanPerceiveTarget(TargetPlayer, dist);
            if (HasAggro && !perceived) {
                ClearAggro();
            } else if (!HasAggro && perceived) {
                AcquireAggro(TargetPlayer);
            } else if (HasAggro) {
                LastKnownTargetPos = TargetPlayer.GetComponent<TransformComponent>().Translation;
            }
        }

        // 2. Sync Blackboard Memory
        if (HasComponent<BlackboardComponent>()) {
            auto& bb = GetComponent<BlackboardComponent>();
            float targetDist = 1e9f;
            if (HasAggro && TargetPlayer && TargetPlayer.IsValid() && TargetPlayer.HasComponent<TransformComponent>()) {
                targetDist = glm::distance(
                    GetComponent<TransformComponent>().Translation,
                    TargetPlayer.GetComponent<TransformComponent>().Translation
                );
            }
            bb.Set<bool>("HasAggro", HasAggro);
            bb.Set<float>("TargetDistance", targetDist);
            bb.Set<bool>("InAttackRange", HasAggro && targetDist <= AttackRange);
            bb.Set<float>("WindupProgress", GetWindupProgress());
            bb.Set<std::string>("AIState", TargetDummyStateToString(State));
        }

        // 3. Execute BehaviorTree Tick
        if (UseBehaviorTree && HasComponent<BehaviorTreeComponent>()) {
            auto& bt = GetComponent<BehaviorTreeComponent>();
            if (!bt.Root) {
                BuildCombatBehaviorTree();
            }
            if (bt.Root) {
                bt.ActiveNodesThisFrame.clear();
                bt.Root->Tick(GetEntity(), deltaTime);
            }
        }
    }

    void TargetDummyScript::RenderCombatTelegraph() {
        auto& tc = GetComponent<TransformComponent>();
        glm::vec3 origin = tc.Translation + glm::vec3(0.0f, 1.1f, 0.0f);
        glm::quat yawQuat = glm::angleAxis(m_FacingYaw, glm::vec3(0.0f, 1.0f, 0.0f));

        if (State == ETargetDummyState::AttackWindup) {
            float p = GetWindupProgress();
            // Warning indicator shifts from Gold to Bright Crimson right before strike!
            glm::vec4 warnColor = glm::mix(glm::vec4(1.0f, 0.85f, 0.1f, 1.0f), glm::vec4(1.0f, 0.12f, 0.1f, 1.0f), p);
            glm::vec3 headBeacon = tc.Translation + glm::vec3(0.0f, HealthBarHeight + 0.35f, 0.0f);
            float r = 0.25f * (1.0f + 0.4f * (1.0f - p));

            Renderer3D::DrawLine(headBeacon + glm::vec3(0.0f, r, 0.0f), headBeacon + glm::vec3(r, 0.0f, 0.0f), warnColor);
            Renderer3D::DrawLine(headBeacon + glm::vec3(r, 0.0f, 0.0f), headBeacon + glm::vec3(0.0f, -r, 0.0f), warnColor);
            Renderer3D::DrawLine(headBeacon + glm::vec3(0.0f, -r, 0.0f), headBeacon + glm::vec3(-r, 0.0f, 0.0f), warnColor);
            Renderer3D::DrawLine(headBeacon + glm::vec3(-r, 0.0f, 0.0f), headBeacon + glm::vec3(0.0f, r, 0.0f), warnColor);

            // Preview forward slash danger arc
            glm::vec3 leftEdge  = origin + (yawQuat * glm::vec3(-0.85f, 0.0f, -AttackRange * 0.7f));
            glm::vec3 rightEdge = origin + (yawQuat * glm::vec3( 0.85f, 0.0f, -AttackRange * 0.7f));
            glm::vec3 tipPoint  = origin + (yawQuat * glm::vec3( 0.0f,  0.0f, -AttackRange * 0.9f));
            Renderer3D::DrawLine(origin, leftEdge, warnColor);
            Renderer3D::DrawLine(origin, rightEdge, warnColor);
            Renderer3D::DrawLine(leftEdge, tipPoint, warnColor);
            Renderer3D::DrawLine(tipPoint, rightEdge, warnColor);
        } else if (State == ETargetDummyState::Attacking && HasComponent<MeleeWeaponTracerComponent>()) {
            const auto& tracer = GetComponent<MeleeWeaponTracerComponent>();
            glm::mat4 m = tc.GetTransform();
            glm::vec3 baseW = glm::vec3(m * glm::vec4(tracer.BaseOffset, 1.0f));
            glm::vec3 tipW  = glm::vec3(m * glm::vec4(tracer.TipOffset, 1.0f));
            Renderer3D::DrawLine(baseW, tipW, glm::vec4(1.0f, 0.25f, 0.05f, 1.0f));
        }
    }

    void TargetDummyScript::RenderHealthBar() {
        if (IsDead()) return;

        auto& tc = GetComponent<TransformComponent>();
        glm::vec3 center = tc.Translation + glm::vec3(0.0f, HealthBarHeight, 0.0f);
        float hw = HealthBarWidth * 0.5f;

        float hRatio = GetHealthRatio();
        float pRatio = GetPoiseRatio();

        // Color interpolation based on remaining health
        glm::vec4 healthColor = glm::mix(
            glm::vec4(0.85f, 0.2f, 0.2f, 1.0f),  // Red
            glm::vec4(0.2f, 0.85f, 0.3f, 1.0f),  // Green
            hRatio
        );

        if (DamageFlashTimer > 0.0f) {
            healthColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f); // White hit flash
        }

        // Background Bar
        glm::vec3 bgLeft  = center + glm::vec3(-hw, 0.0f, 0.0f);
        glm::vec3 bgRight = center + glm::vec3( hw, 0.0f, 0.0f);
        Renderer3D::DrawLine(bgLeft, bgRight, glm::vec4(0.15f, 0.15f, 0.15f, 0.9f));

        // Health Fill Bar
        float fillX = -hw + (HealthBarWidth * hRatio);
        glm::vec3 hFillRight = center + glm::vec3(fillX, 0.0f, 0.0f);
        Renderer3D::DrawLine(bgLeft, hFillRight, healthColor);

        // Poise Fill Bar (underneath)
        if (pRatio > 0.0f) {
            float poiseFillX = -hw + (HealthBarWidth * pRatio);
            glm::vec3 poiseLeft = center + glm::vec3(-hw, -0.04f, 0.0f);
            glm::vec3 poiseRight = center + glm::vec3(poiseFillX, -0.04f, 0.0f);
            glm::vec4 poiseColor = (State == ETargetDummyState::Staggered)
                ? glm::vec4(1.0f, 0.4f, 0.1f, 1.0f)  // Orange broken poise
                : glm::vec4(0.95f, 0.85f, 0.2f, 1.0f); // Yellow active poise
            Renderer3D::DrawLine(poiseLeft, poiseRight, poiseColor);
        }
    }

}
