#include "Engivix/Gameplay/Combat/CombatSystem.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    float CombatSystem::DistPointToSegment(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, glm::vec3& outClosest) {
        glm::vec3 ab = b - a;
        float lenSq = glm::dot(ab, ab);
        if (lenSq < 1e-6f) {
            outClosest = a;
            return glm::length(p - a);
        }
        float t = std::clamp(glm::dot(p - a, ab) / lenSq, 0.0f, 1.0f);
        outClosest = a + t * ab;
        return glm::length(p - outClosest);
    }

    bool CombatSystem::TestSegmentToSegment(
        const glm::vec3& p1, const glm::vec3& q1,
        const glm::vec3& p2, const glm::vec3& q2,
        float& outDistSq, glm::vec3& outClosest1, glm::vec3& outClosest2
    ) {
        glm::vec3 d1 = q1 - p1;
        glm::vec3 d2 = q2 - p2;
        glm::vec3 r = p1 - p2;

        float a = glm::dot(d1, d1);
        float e = glm::dot(d2, d2);
        float f = glm::dot(d2, r);

        float s = 0.0f;
        float t = 0.0f;

        if (a <= 1e-6f && e <= 1e-6f) {
            s = t = 0.0f;
            outClosest1 = p1;
            outClosest2 = p2;
            outDistSq = glm::dot(outClosest1 - outClosest2, outClosest1 - outClosest2);
            return true;
        }

        if (a <= 1e-6f) {
            s = 0.0f;
            t = std::clamp(f / e, 0.0f, 1.0f);
        } else {
            float c = glm::dot(d1, r);
            if (e <= 1e-6f) {
                t = 0.0f;
                s = std::clamp(-c / a, 0.0f, 1.0f);
            } else {
                float bVal = glm::dot(d1, d2);
                float denom = a * e - bVal * bVal;

                if (denom != 0.0f) {
                    s = std::clamp((bVal * f - c * e) / denom, 0.0f, 1.0f);
                } else {
                    s = 0.0f;
                }

                t = (bVal * s + f) / e;

                if (t < 0.0f) {
                    t = 0.0f;
                    s = std::clamp(-c / a, 0.0f, 1.0f);
                } else if (t > 1.0f) {
                    t = 1.0f;
                    s = std::clamp((bVal - c) / a, 0.0f, 1.0f);
                }
            }
        }

        outClosest1 = p1 + d1 * s;
        outClosest2 = p2 + d2 * t;
        glm::vec3 diff = outClosest1 - outClosest2;
        outDistSq = glm::dot(diff, diff);
        return true;
    }

    void CombatSystem::Update(Scene* scene, float deltaTime) {
        if (!scene || deltaTime <= 0.0f) return;

        // 1. Update Combat Components (Poise, Stagger, Parrying)
        auto combatView = scene->GetRegistry().view<CombatComponent>();
        for (auto ent : combatView) {
            auto& combat = combatView.get<CombatComponent>(ent);
            combat.UpdateCombat(deltaTime, Entity(ent, scene), scene);
        }

        // 2. Continuous Swept Melee Tracing & Hit Detection
        auto tracerView = scene->GetRegistry().view<MeleeWeaponTracerComponent>();
        auto hurtboxView = scene->GetRegistry().view<HurtboxComponent>();

        for (auto attackerEnt : tracerView) {
            auto& tracer = tracerView.get<MeleeWeaponTracerComponent>(attackerEnt);
            if (!tracer.IsActive) continue;

            Entity attackerEntity(attackerEnt, scene);
            uint32_t attackerID = (uint32_t)attackerEnt;

            // Update Attack Duration
            tracer.AttackTimer -= deltaTime;
            if (tracer.AttackTimer <= 0.0f) {
                tracer.StopAttack();
                continue;
            }

            // Update multi-hit cooldown timers
            if (tracer.AllowMultiHit) {
                for (auto it = tracer.MultiHitTimers.begin(); it != tracer.MultiHitTimers.end(); ) {
                    it->second -= deltaTime;
                    if (it->second <= 0.0f) it = tracer.MultiHitTimers.erase(it);
                    else ++it;
                }
            }

            // Query current blade sample points in world space
            if (tracer.CurrentSamplePositions.empty()) {
                tracer.GetSamplePoints(attackerEntity, tracer.CurrentSamplePositions);
            }

            // Need at least 1 previous frame of history to sweep continuously
            if (!tracer.HasPreviousFrame || tracer.PreviousSamplePositions.size() != tracer.CurrentSamplePositions.size()) {
                tracer.PreviousSamplePositions = tracer.CurrentSamplePositions;
                tracer.HasPreviousFrame = true;
                tracer.CurrentSamplePositions.clear();
                continue;
            }

            // Test against all registered hurtbox entities in the scene
            for (auto targetEnt : hurtboxView) {
                if (targetEnt == attackerEnt) continue; // Cannot hit self

                uint32_t targetID = (uint32_t)targetEnt;

                // Hit deduplication check
                if (!tracer.AllowMultiHit) {
                    if (tracer.HitEntitiesThisSwing.find(targetID) != tracer.HitEntitiesThisSwing.end()) {
                        continue;
                    }
                } else {
                    if (tracer.MultiHitTimers.find(targetID) != tracer.MultiHitTimers.end()) {
                        continue;
                    }
                }

                auto& targetHurtboxComp = hurtboxView.get<HurtboxComponent>(targetEnt);
                if (!targetHurtboxComp.Enabled) continue;

                Entity targetEntity(targetEnt, scene);
                bool hitOccurred = false;
                DamageEvent hitEvent;

                // Test each body part hurtbox
                for (const auto& shape : targetHurtboxComp.Hurtboxes) {
                    if (shape.IsInvulnerable) continue;

                    glm::vec3 hStart(0.0f), hEnd(0.0f);
                    float hRadius = 0.0f;
                    if (!targetHurtboxComp.GetHurtboxWorldSegment(shape, targetEntity, hStart, hEnd, hRadius)) {
                        continue;
                    }

                    float maxCombinedRadius = tracer.TracerRadius + hRadius;
                    float maxDistSq = maxCombinedRadius * maxCombinedRadius;

                    // Continuous Sweep Test 1: Each blade sample point sweeping between t-1 and t
                    size_t sampleCount = tracer.CurrentSamplePositions.size();
                    for (size_t i = 0; i < sampleCount; ++i) {
                        const glm::vec3& pPrev = tracer.PreviousSamplePositions[i];
                        const glm::vec3& pCurr = tracer.CurrentSamplePositions[i];

                        float distSq = 0.0f;
                        glm::vec3 cWeapon(0.0f), cHurtbox(0.0f);
                        TestSegmentToSegment(pPrev, pCurr, hStart, hEnd, distSq, cWeapon, cHurtbox);

                        if (distSq <= maxDistSq) {
                            hitOccurred = true;

                            hitEvent.AttackerEntityID = attackerID;
                            hitEvent.TargetEntityID = targetID;
                            hitEvent.BaseDamage = tracer.BaseDamage;
                            hitEvent.PoiseDamage = tracer.BasePoiseDamage;
                            hitEvent.DamageType = tracer.DamageType;
                            hitEvent.HitBodyPart = shape.Part;
                            hitEvent.HitBoneName = shape.BoneName;
                            hitEvent.BodyPartMultiplier = shape.DamageMultiplier;
                            hitEvent.IsCritical = (shape.Part == EBodyPart::Head);
                            hitEvent.HitPoint = cHurtbox;

                            glm::vec3 normal = cHurtbox - cWeapon;
                            float normalLen = glm::length(normal);
                            hitEvent.HitNormal = (normalLen > 1e-4f) ? (normal / normalLen) : glm::vec3(0.0f, 1.0f, 0.0f);
                            hitEvent.ImpactImpulse = hitEvent.HitNormal * tracer.KnockbackForce;
                            break;
                        }
                    }

                    if (hitOccurred) break;

                    // Continuous Sweep Test 2: Blade segment at current frame [pCurr[i], pCurr[i+1]]
                    for (size_t i = 0; i + 1 < sampleCount; ++i) {
                        const glm::vec3& p0 = tracer.CurrentSamplePositions[i];
                        const glm::vec3& p1 = tracer.CurrentSamplePositions[i + 1];

                        float distSq = 0.0f;
                        glm::vec3 cWeapon(0.0f), cHurtbox(0.0f);
                        TestSegmentToSegment(p0, p1, hStart, hEnd, distSq, cWeapon, cHurtbox);

                        if (distSq <= maxDistSq) {
                            hitOccurred = true;

                            hitEvent.AttackerEntityID = attackerID;
                            hitEvent.TargetEntityID = targetID;
                            hitEvent.BaseDamage = tracer.BaseDamage;
                            hitEvent.PoiseDamage = tracer.BasePoiseDamage;
                            hitEvent.DamageType = tracer.DamageType;
                            hitEvent.HitBodyPart = shape.Part;
                            hitEvent.HitBoneName = shape.BoneName;
                            hitEvent.BodyPartMultiplier = shape.DamageMultiplier;
                            hitEvent.IsCritical = (shape.Part == EBodyPart::Head);
                            hitEvent.HitPoint = cHurtbox;

                            glm::vec3 normal = cHurtbox - cWeapon;
                            float normalLen = glm::length(normal);
                            hitEvent.HitNormal = (normalLen > 1e-4f) ? (normal / normalLen) : glm::vec3(0.0f, 1.0f, 0.0f);
                            hitEvent.ImpactImpulse = hitEvent.HitNormal * tracer.KnockbackForce;
                            break;
                        }
                    }

                    if (hitOccurred) break;
                }

                // Process resolved hit on target
                if (hitOccurred) {
                    tracer.HitEntitiesThisSwing.insert(targetID);
                    if (tracer.AllowMultiHit) {
                        tracer.MultiHitTimers[targetID] = tracer.MultiHitInterval;
                    }

                    DamageEvent resolvedHit = hitEvent;
                    if (targetEntity.HasComponent<CombatComponent>()) {
                        resolvedHit = targetEntity.GetComponent<CombatComponent>().ProcessIncomingHit(hitEvent, targetEntity, scene);
                    }

                    // Apply physical knockback impulse
                    if (resolvedHit.Reaction != ECombatReaction::Parried) {
                        if (targetEntity.HasComponent<CharacterMovementComponent>()) {
                            targetEntity.GetComponent<CharacterMovementComponent>().Velocity += resolvedHit.ImpactImpulse;
                        }
                        if (scene->GetPhysicsWorld() && scene->GetPhysicsWorld()->Is3DEnabled() && targetEntity.HasComponent<RigidbodyComponent>()) {
                            scene->GetPhysicsWorld()->AddLinearImpulse(targetID, resolvedHit.ImpactImpulse);
                        }
                    }
                }
            }

            // Advance sample history for continuous sweeping next frame
            tracer.PreviousSamplePositions = tracer.CurrentSamplePositions;
            tracer.CurrentSamplePositions.clear();
        }
    }

}
