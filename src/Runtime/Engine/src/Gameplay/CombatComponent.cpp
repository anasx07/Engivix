#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>

namespace Engivix {

    void CombatComponent::StartBlock() {
        if (!IsStaggered && !IsDead) {
            IsBlocking = true;
        }
    }

    void CombatComponent::StopBlock() {
        IsBlocking = false;
    }

    bool CombatComponent::TriggerParry() {
        if (IsStaggered || IsDead || ParryCooldownTimer > 0.0f) {
            return false;
        }

        IsParrying = true;
        ParryTimer = ParryWindowDuration;
        ParryCooldownTimer = ParryCooldownDuration;
        return true;
    }

    void CombatComponent::UpdateCombat(float deltaTime, Entity owner, Scene* scene) {
        if (deltaTime <= 0.0f) return;

        // 1. Parry Window Countdown
        if (ParryTimer > 0.0f) {
            ParryTimer -= deltaTime;
            if (ParryTimer <= 0.0f) {
                IsParrying = false;
            }
        }

        // 2. Parry Cooldown Countdown
        if (ParryCooldownTimer > 0.0f) {
            ParryCooldownTimer -= deltaTime;
        }

        // 3. Stagger Countdown
        if (IsStaggered) {
            StaggerTimer -= deltaTime;
            if (StaggerTimer <= 0.0f) {
                IsStaggered = false;
                Poise = MaxPoise; // Fully restore poise upon recovery from stagger
                if (OnStaggerRecovered) OnStaggerRecovered();
            }
        } else if (!IsDead && Poise < MaxPoise) {
            // 4. Poise Regeneration after cooldown
            if (PoiseRecoveryTimer > 0.0f) {
                PoiseRecoveryTimer -= deltaTime;
            } else {
                Poise = std::min(MaxPoise, Poise + PoiseRecoveryRate * deltaTime);
            }
        }

        // 5. Single Source of Truth: When Gameplay Ability System (GAS) is attached,
        // it serves as the authoritative source of truth for Health and MaxHealth.
        if (owner && owner.HasComponent<AttributeSetComponent>()) {
            auto& attrs = owner.GetComponent<AttributeSetComponent>();
            Health = attrs.GetCurrentValue("Health");
            float gasMax = attrs.GetCurrentValue("MaxHealth");
            if (gasMax > 0.0f) {
                MaxHealth = gasMax;
            }
        }
    }

    DamageEvent CombatComponent::ProcessIncomingHit(const DamageEvent& incomingHit, Entity owner, Scene* scene) {
        DamageEvent result = incomingHit;
        if (IsDead) {
            result.Reaction = ECombatReaction::None;
            result.FinalDamage = 0.0f;
            return result;
        }

        auto applyDamage = [&](float dmg) {
            if (owner && owner.HasComponent<AttributeSetComponent>()) {
                auto& attrs = owner.GetComponent<AttributeSetComponent>();
                float cur = attrs.GetCurrentValue("Health");
                float next = std::max(0.0f, cur - dmg);
                attrs.SetBaseValue("Health", next);
                Health = next;
            } else {
                Health = std::max(0.0f, Health - dmg);
            }
        };

        // Reset poise recovery timer on any hit
        PoiseRecoveryTimer = PoiseRecoveryDelay;

        // Determine frontal angle relative to owner orientation
        glm::vec3 ownerPos = glm::vec3(0.0f);
        glm::vec3 forward = glm::vec3(0.0f, 0.0f, -1.0f);

        if (owner && owner.HasComponent<TransformComponent>()) {
            const auto& tc = owner.GetComponent<TransformComponent>();
            ownerPos = tc.Translation;
            forward = tc.GetForward();
        }

        glm::vec3 toAttacker = incomingHit.HitPoint - ownerPos;
        if (scene && incomingHit.AttackerEntityID != 0xFFFFFFFF && scene->GetRegistry().valid((entt::entity)incomingHit.AttackerEntityID)) {
            Entity attacker((entt::entity)incomingHit.AttackerEntityID, scene);
            if (attacker.HasComponent<TransformComponent>()) {
                toAttacker = attacker.GetComponent<TransformComponent>().Translation - ownerPos;
            }
        }
        toAttacker.y = 0.0f; // 2D planar cone check
        float distToAttacker = glm::length(toAttacker);

        float hitAngleDegrees = 0.0f;
        if (distToAttacker > 0.001f) {
            toAttacker /= distToAttacker;
            float dotProduct = glm::clamp(glm::dot(forward, toAttacker), -1.0f, 1.0f);
            hitAngleDegrees = glm::degrees(std::acos(dotProduct));
        }

        bool isFacingAttack = (hitAngleDegrees <= (BlockMaxAngle * 0.5f));

        // ────── Check Frame-Accurate Parry ──────
        if (IsParrying && isFacingAttack) {
            result.Reaction = ECombatReaction::Parried;
            result.FinalDamage = 0.0f;
            result.FinalPoiseDamage = 0.0f;

            if (OnSuccessfulParry) {
                Entity attacker = scene ? Entity((entt::entity)incomingHit.AttackerEntityID, scene) : Entity();
                OnSuccessfulParry(attacker);
            }

            // Stagger and penalize the attacker!
            if (scene && scene->GetRegistry().valid((entt::entity)incomingHit.AttackerEntityID)) {
                Entity attacker((entt::entity)incomingHit.AttackerEntityID, scene);
                if (attacker.HasComponent<CombatComponent>()) {
                    auto& attackerCombat = attacker.GetComponent<CombatComponent>();
                    attackerCombat.Poise = 0.0f;
                    attackerCombat.IsStaggered = true;
                    attackerCombat.StaggerTimer = CounterStaggerDuration;
                    if (attackerCombat.OnAttackParried) {
                        attackerCombat.OnAttackParried(owner);
                    }
                }
                if (attacker.HasComponent<MeleeWeaponTracerComponent>()) {
                    attacker.GetComponent<MeleeWeaponTracerComponent>().StopAttack();
                }
            }

            if (OnDamageReceived) OnDamageReceived(result);
            return result;
        }

        // ────── Check Block ──────
        if (IsBlocking && isFacingAttack) {
            float mitigatedDamage = incomingHit.BaseDamage * incomingHit.BodyPartMultiplier * (1.0f - BlockDamageMitigation);
            float poiseCost = (incomingHit.BaseDamage * BlockPoiseCostMultiplier) + (incomingHit.PoiseDamage * incomingHit.BodyPartMultiplier * 0.5f);

            Poise -= poiseCost;
            if (Poise <= 0.0f) {
                // Guard Break Stagger!
                Poise = 0.0f;
                IsBlocking = false;
                IsStaggered = true;
                StaggerTimer = StaggerDuration * 1.5f; // Extended vulnerability on guard break
                result.Reaction = ECombatReaction::GuardBreak;

                // Bleed-through damage
                result.FinalDamage = incomingHit.BaseDamage * incomingHit.BodyPartMultiplier * 0.5f;
                applyDamage(result.FinalDamage);

                if (OnPoiseBreak) OnPoiseBreak();
            } else {
                result.Reaction = ECombatReaction::Blocked;
                result.FinalDamage = mitigatedDamage;
                applyDamage(result.FinalDamage);
            }

            result.FinalPoiseDamage = poiseCost;
            if (Health <= 0.0f) {
                Health = 0.0f;
                IsDead = true;
                result.Reaction = ECombatReaction::Dead;
                if (OnDeath) OnDeath();
            }

            if (OnDamageReceived) OnDamageReceived(result);
            return result;
        }

        // ────── Normal Unblocked Hit ──────
        float rawDamage = incomingHit.BaseDamage * incomingHit.BodyPartMultiplier;
        float rawPoiseDamage = incomingHit.PoiseDamage * incomingHit.BodyPartMultiplier;

        result.FinalDamage = rawDamage;
        result.FinalPoiseDamage = rawPoiseDamage;
        applyDamage(rawDamage);
        Poise -= rawPoiseDamage;

        if (Health <= 0.0f) {
            Health = 0.0f;
            IsDead = true;
            result.Reaction = ECombatReaction::Dead;
            if (OnDeath) OnDeath();
        } else if (Poise <= 0.0f) {
            Poise = 0.0f;
            IsStaggered = true;
            StaggerTimer = StaggerDuration;
            result.Reaction = ECombatReaction::PoiseBreak;
            if (OnPoiseBreak) OnPoiseBreak();
        } else {
            result.Reaction = ECombatReaction::NormalHit;
        }

        if (OnDamageReceived) OnDamageReceived(result);
        return result;
    }

}
