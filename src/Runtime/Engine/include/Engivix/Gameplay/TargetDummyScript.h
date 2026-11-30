#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include <glm/glm.hpp>
#include <vector>
#include <functional>
#include <string>

namespace Engivix {

    /// AI Behavior Mode for Target Dummy
    enum class EAIMode : uint8_t {
        StationaryDummy = 0,   ///< Stands in place, reacts with spring wobble, poise breaks, and knockback
        PatrolWaypoints,       ///< Uses NavMesh to patrol between waypoints, stops and reacts when hit
        Wander,                ///< Wanders randomly within an area via NavMesh
        CombatAI               ///< Active Combat AI: Perception (Aggro/LOS) -> NavMesh Chase -> Windup Attack -> Recovery
    };

    /// High-level State of the Target Dummy / Combat AI
    enum class ETargetDummyState : uint8_t {
        Idle = 0,
        Patrolling,
        Chasing,
        AttackWindup,
        Attacking,
        AttackRecovery,
        Staggered,
        Falling,
        Dead
    };

    inline const char* TargetDummyStateToString(ETargetDummyState state) {
        switch (state) {
            case ETargetDummyState::Idle:           return "Idle";
            case ETargetDummyState::Patrolling:     return "Patrolling";
            case ETargetDummyState::Chasing:        return "Chasing";
            case ETargetDummyState::AttackWindup:   return "AttackWindup";
            case ETargetDummyState::Attacking:      return "Attacking";
            case ETargetDummyState::AttackRecovery: return "AttackRecovery";
            case ETargetDummyState::Staggered:      return "Staggered";
            case ETargetDummyState::Falling:        return "Falling";
            case ETargetDummyState::Dead:           return "Dead";
            default:                                return "Unknown";
        }
    }

    inline ETargetDummyState StringToTargetDummyState(const std::string& str) {
        if (str == "Patrolling")     return ETargetDummyState::Patrolling;
        if (str == "Chasing")        return ETargetDummyState::Chasing;
        if (str == "AttackWindup")   return ETargetDummyState::AttackWindup;
        if (str == "Attacking")      return ETargetDummyState::Attacking;
        if (str == "AttackRecovery") return ETargetDummyState::AttackRecovery;
        if (str == "Staggered")      return ETargetDummyState::Staggered;
        if (str == "Falling")        return ETargetDummyState::Falling;
        if (str == "Dead")           return ETargetDummyState::Dead;
        return ETargetDummyState::Idle;
    }

    /// Interactive Training Target Dummy and Patrol AI Script
    /// Integrates CombatComponent, localized HurtboxComponent, NavMesh pathfinding,
    /// heavy physics crate collision reactions, spring wobble dynamics, and physical death collapse.
    class ENGIVIX_API TargetDummyScript : public ScriptableEntity {
    public:
        // ────── 1. AI & State Configuration ──────
        EAIMode Mode = EAIMode::StationaryDummy;
        ETargetDummyState State = ETargetDummyState::Idle;

        // ────── 2. Combat & Health Stats ──────
        float MaxHealth = 150.0f;
        float MaxPoise = 70.0f;
        float PoiseRecoveryRate = 20.0f;
        float StaggerDuration = 0.85f;

        // ────── 3. Physics Crate & Prop Collisions ──────
        float MinCrateImpactSpeed = 1.0f;          ///< Minimum closing speed (m/s) to trigger crate damage
        float CrateDamageMultiplier = 0.15f;       ///< Converts impact impulse (m * v) into health damage
        float CratePoiseDamageMultiplier = 0.25f;  ///< Converts impact impulse into poise damage
        float MinCollisionDamage = 10.0f;
        float MaxCollisionDamage = 250.0f;
        float KnockbackMultiplier = 0.4f;          ///< Impulse transmitted as knockback to the dummy
        float ImpactCooldownDuration = 0.12f;      ///< Debounce period between repeated collision hits
        float m_ImpactCooldownTimer = 0.0f;

        // ────── 4. Procedural Spring Wobble Dynamics ──────
        glm::vec2 WobbleAngle = glm::vec2(0.0f);     ///< (Pitch, Roll) angular deflection in radians
        glm::vec2 WobbleVelocity = glm::vec2(0.0f);  ///< Angular velocity
        float WobbleStiffness = 38.0f;               ///< Spring restorative force
        float WobbleDamping = 6.5f;                  ///< Spring oscillation damping
        float MaxWobbleAngle = 0.55f;                ///< Maximum tilt angle (~31 degrees)

        // ────── 5. Death & Fall Collapse Mechanics ──────
        float DeathFallDuration = 0.65f;             ///< Duration to fall flat to ground upon death
        float m_DeathFallTimer = 0.0f;
        float m_FallPitch = 0.0f;                    ///< Rotation pitch towards floor (0 to 90 deg)
        float m_InitialY = 0.0f;
        glm::vec3 m_FallDirection = glm::vec3(0.0f, 0.0f, 1.0f);

        // ────── 6. NavMesh Patrol AI ──────
        std::vector<glm::vec3> PatrolWaypoints;
        size_t CurrentWaypointIndex = 0;
        float PatrolSpeed = 2.2f;
        float WaypointWaitTime = 2.0f;
        float m_WaitTimer = 0.0f;
        std::vector<glm::vec3> m_ActivePath;
        size_t m_PathIndex = 0;
        float WaypointArrivalThreshold = 0.45f;

        // ────── 7. Floating Health Bar Visualizer ──────
        bool ShowFloatingHealthBar = true;
        float HealthBarHeight = 2.1f;
        float HealthBarWidth = 1.0f;
        float HealthBarThickness = 0.08f;
        float DamageFlashTimer = 0.0f;

        // ────── 8. Combat AI Perception, Chasing & Attack Telegraphing ──────
        bool UseBehaviorTree = true;                 ///< Execute modular BehaviorTree + BlackboardComponent for CombatAI
        float AggroRadius = 12.0f;                   ///< Detection distance to enter combat aggro (m)
        float LoseAggroRadius = 18.0f;               ///< Distance beyond which AI drops aggro and returns (m)
        float PerceptionFOV = 160.0f;                ///< Frontal cone angle (deg) for vision check (360 = omnidirectional)
        bool RequireLineOfSight = true;              ///< Raycast visibility check against blocking geometry
        glm::vec3 EyeOffset = { 0.0f, 1.45f, 0.0f }; ///< Eye height for LOS raycasts
        float ChaseSpeed = 4.2f;                     ///< Movement speed while chasing player (m/s)
        float RepathInterval = 0.25f;                ///< NavMesh chase repath cadence (seconds)
        float AttackRange = 2.2f;                    ///< Engagement radius to trigger windup attack (m)
        float TurnSmoothing = 10.0f;                 ///< Facing turn speed (rad/s)

        float AttackWindupDuration = 0.55f;          ///< Telegraph anticipation window before active strike (allows Parry/Block)
        float AttackActiveDuration = 0.28f;          ///< Active swept-weapon hitbox window duration
        float AttackRecoveryDuration = 0.65f;        ///< Post-swing recovery window before resuming movement
        float AttackCooldown = 1.15f;                ///< Minimum cooldown between consecutive swings
        float AttackDamage = 25.0f;                  ///< Base melee strike damage
        float AttackPoiseDamage = 35.0f;             ///< Base melee strike poise damage
        float AttackKnockback = 5.5f;                ///< Horizontal knockback applied on hit
        bool ShowAttackTelegraph = true;             ///< Render 3D windup warning & slash arc indicator

        Entity TargetPlayer;                         ///< Active target entity tracked by AI
        bool HasAggro = false;
        glm::vec3 LastKnownTargetPos = glm::vec3(0.0f);

        // ────── 9. Event Callbacks & Hooks ──────
        std::function<void(const DamageEvent&)> OnDummyHit;
        std::function<void()> OnDummyDeath;
        std::function<void(size_t waypointIndex)> OnWaypointReached;
        std::function<void()> OnDummyStagger;
        std::function<void(Entity target)> OnAggroAcquired;
        std::function<void()> OnAggroLost;
        std::function<void()> OnAttackWindupStart;
        std::function<void()> OnAttackStrike;
        std::function<void(Entity parriedBy)> OnParried;

    public:
        TargetDummyScript() = default;
        virtual ~TargetDummyScript() override = default;

        // ScriptableEntity Lifecycle
        virtual void OnCreate() override;
        virtual void OnUpdate(float deltaTime) override;
        virtual void OnCollisionBegin(Entity other) override;

        // Combat & Physics Actions
        void ApplyDamage(float amount, EDamageType type = EDamageType::Physical, const glm::vec3& hitDir = glm::vec3(0.0f, 0.0f, -1.0f), float poiseDamage = -1.0f);
        void ApplyImpulse(const glm::vec3& impulse);
        void ResetDummy(const glm::vec3& position);

        // Combat AI Controls
        void BuildCombatBehaviorTree();
        Entity FindPlayerTarget() const;
        bool CanPerceiveTarget(Entity target, float& outDistance) const;
        void AcquireAggro(Entity target);
        void ClearAggro();
        void StartAttackWindup();
        void AbortAttack();

        // Getters
        float GetHealthRatio() const;
        float GetPoiseRatio() const;
        bool IsDead() const { return State == ETargetDummyState::Dead || State == ETargetDummyState::Falling; }
        bool IsStaggered() const { return State == ETargetDummyState::Staggered; }
        bool IsAttacking() const { return State == ETargetDummyState::AttackWindup || State == ETargetDummyState::Attacking; }
        float GetWindupProgress() const;

        // Renders 3D billboard health bar & attack telegraph above enemy
        void RenderHealthBar();
        void RenderCombatTelegraph();

    private:
        void UpdateSpringWobble(float deltaTime);
        void UpdateDeathFall(float deltaTime);
        void UpdateNavMeshPatrol(float deltaTime);
        void UpdateCombatAI(float deltaTime);
        void UpdateNavMeshChase(float deltaTime);
        void FaceTargetDirection(const glm::vec3& dir, float deltaTime);
        void UpdateWeaponSwingOffsets(float progress);
        void TriggerWobbleImpulse(const glm::vec3& impulseDir, float magnitude);

        float m_FacingYaw = 0.0f;
        float m_RepathTimer = 0.0f;
        float m_AttackPhaseTimer = 0.0f;
        float m_AttackCooldownTimer = 0.0f;
        bool m_AttackStruckThisSwing = false;
    };

    /// Dedicated Alias for Patrol AI
    class ENGIVIX_API PatrolAIScript : public TargetDummyScript {
    public:
        PatrolAIScript() {
            Mode = EAIMode::PatrolWaypoints;
        }
    };

    /// Dedicated Alias for Active Combat AI Enemy
    class ENGIVIX_API CombatEnemyScript : public TargetDummyScript {
    public:
        CombatEnemyScript() {
            Mode = EAIMode::CombatAI;
        }
    };

}
