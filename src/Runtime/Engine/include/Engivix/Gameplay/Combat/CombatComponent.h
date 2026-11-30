#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include <glm/glm.hpp>
#include <functional>

namespace Engivix {

    class Entity;
    class Scene;

    /// Primary combat state machine component: Health, Poise, Stagger, Blocking & Parrying
    struct ENGIVIX_API CombatComponent {
        // ────── 1. Health & Vitality ──────
        float Health = 100.0f;
        float MaxHealth = 100.0f;
        bool IsDead = false;

        // ────── 2. Poise & Stagger Mechanics ──────
        float Poise = 100.0f;                 ///< Current poise/posture bar
        float MaxPoise = 100.0f;              ///< Maximum poise before poise break
        float PoiseRecoveryRate = 25.0f;       ///< Poise points regenerated per second
        float PoiseRecoveryDelay = 2.5f;       ///< Seconds without damage before poise starts regenerating
        float PoiseRecoveryTimer = 0.0f;
        bool IsStaggered = false;             ///< True when character is reeling from poise break or guard break
        float StaggerTimer = 0.0f;
        float StaggerDuration = 0.90f;        ///< Duration in seconds of the stagger immobilization

        // ────── 3. Blocking System ──────
        bool IsBlocking = false;              ///< Actively raising guard / shield
        float BlockDamageMitigation = 0.70f;  ///< Percentage of damage absorbed on block (0.70 = 70% absorbed, 30% taken)
        float BlockPoiseCostMultiplier = 1.0f;///< Multiplier converting absorbed damage into poise drain
        float BlockMaxAngle = 120.0f;         ///< Maximum frontal cone angle in degrees to absorb attacks

        // ────── 4. Frame-Accurate Parry Window ──────
        bool IsParrying = false;              ///< True during active parry timing window
        float ParryTimer = 0.0f;
        float ParryWindowDuration = 0.22f;    ///< Parry active window (220 ms)
        float ParryCooldownTimer = 0.0f;
        float ParryCooldownDuration = 0.45f;  ///< Cooldown before another parry can be attempted
        float CounterStaggerDuration = 1.6f;  ///< Stagger duration inflicted on attacker when parried

        // ────── 5. Combat Event Callbacks ──────
        std::function<void(const DamageEvent&)> OnDamageReceived;
        std::function<void(Entity attacker)> OnSuccessfulParry;
        std::function<void(Entity parriedBy)> OnAttackParried;
        std::function<void()> OnPoiseBreak;
        std::function<void()> OnStaggerRecovered;
        std::function<void()> OnDeath;

        CombatComponent() = default;
        CombatComponent(const CombatComponent&) = default;

        /// Engages block
        void StartBlock();

        /// Releases block
        void StopBlock();

        /// Initiates a parry window if not on cooldown or staggered
        bool TriggerParry();

        /// Processes an incoming damage event against current combat state (Parry -> Block -> Normal Hit)
        DamageEvent ProcessIncomingHit(const DamageEvent& incomingHit, Entity owner, Scene* scene);

        /// Updates poise regeneration, stagger countdown, and parry timers
        void UpdateCombat(float deltaTime, Entity owner, Scene* scene);

        ENG_COMPONENT(CombatComponent, 1,
            Reflect::MakeField("Health", &CombatComponent::Health),
            Reflect::MakeField("MaxHealth", &CombatComponent::MaxHealth),
            Reflect::MakeField("Poise", &CombatComponent::Poise),
            Reflect::MakeField("MaxPoise", &CombatComponent::MaxPoise),
            Reflect::MakeField("PoiseRecoveryRate", &CombatComponent::PoiseRecoveryRate),
            Reflect::MakeField("PoiseRecoveryDelay", &CombatComponent::PoiseRecoveryDelay),
            Reflect::MakeField("StaggerDuration", &CombatComponent::StaggerDuration),
            Reflect::MakeField("BlockDamageMitigation", &CombatComponent::BlockDamageMitigation),
            Reflect::MakeField("BlockPoiseCostMultiplier", &CombatComponent::BlockPoiseCostMultiplier),
            Reflect::MakeField("BlockMaxAngle", &CombatComponent::BlockMaxAngle),
            Reflect::MakeField("ParryWindowDuration", &CombatComponent::ParryWindowDuration),
            Reflect::MakeField("ParryCooldownDuration", &CombatComponent::ParryCooldownDuration),
            Reflect::MakeField("CounterStaggerDuration", &CombatComponent::CounterStaggerDuration),
            Reflect::MakeField("IsBlocking", &CombatComponent::IsBlocking),
            Reflect::MakeField("IsStaggered", &CombatComponent::IsStaggered),
            Reflect::MakeField("IsDead", &CombatComponent::IsDead)
        )
    };

}
