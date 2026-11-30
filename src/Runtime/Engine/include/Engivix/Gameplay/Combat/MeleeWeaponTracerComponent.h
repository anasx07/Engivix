#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <unordered_set>
#include <unordered_map>

namespace Engivix {

    class Entity;
    class Scene;

    /// Continuous Capsule/Sphere-Swept Weapon Hitbox Component for Melee Combat.
    /// Eliminates tunneling/phasing at variable framerates by sweeping blade sockets between frames.
    struct ENGIVIX_API MeleeWeaponTracerComponent {
        std::string SocketBoneName = "RightHand"; ///< Attached skeletal bone on wielder (e.g. "RightHand")
        glm::vec3 BaseOffset = glm::vec3(0.0f, 0.10f, 0.0f); ///< Base/hilt of weapon blade
        glm::vec3 TipOffset = glm::vec3(0.0f, 1.15f, 0.0f);  ///< Tip of weapon blade (e.g. 1.05m blade length)
        int IntermediateSamples = 3; ///< Samples between base & tip (total sample points = 2 + IntermediateSamples)
        float TracerRadius = 0.12f;  ///< Thickness of the swept capsule along the blade

        // Attack Properties
        float BaseDamage = 35.0f;
        float BasePoiseDamage = 25.0f;
        EDamageType DamageType = EDamageType::Slash;
        float KnockbackForce = 6.5f;

        // Activation State
        bool IsActive = false;
        float AttackDuration = 0.40f;
        float AttackTimer = 0.0f;

        // Hit Deduplication: An attack swing only hits an entity once unless multi-hit is enabled
        std::unordered_set<uint32_t> HitEntitiesThisSwing;
        bool AllowMultiHit = false;
        float MultiHitInterval = 0.25f;
        std::unordered_map<uint32_t, float> MultiHitTimers;

        // Frame-Accurate History for Continuous Sweeps
        std::vector<glm::vec3> PreviousSamplePositions;
        std::vector<glm::vec3> CurrentSamplePositions;
        bool HasPreviousFrame = false;

        MeleeWeaponTracerComponent() = default;
        MeleeWeaponTracerComponent(const MeleeWeaponTracerComponent&) = default;

        /// Triggers an attack swing window with hit detection active
        void StartAttack(float duration = 0.40f);

        /// Ends the attack swing and clears deduplication tracking
        void StopAttack();

        /// Retrieves the current world-space positions of all blade sample points
        void GetSamplePoints(Entity owner, std::vector<glm::vec3>& outSamples) const;

        ENG_COMPONENT(MeleeWeaponTracerComponent, 1,
            Reflect::MakeField("SocketBoneName", &MeleeWeaponTracerComponent::SocketBoneName),
            Reflect::MakeField("BaseOffset", &MeleeWeaponTracerComponent::BaseOffset),
            Reflect::MakeField("TipOffset", &MeleeWeaponTracerComponent::TipOffset),
            Reflect::MakeField("IntermediateSamples", &MeleeWeaponTracerComponent::IntermediateSamples),
            Reflect::MakeField("TracerRadius", &MeleeWeaponTracerComponent::TracerRadius),
            Reflect::MakeField("BaseDamage", &MeleeWeaponTracerComponent::BaseDamage),
            Reflect::MakeField("BasePoiseDamage", &MeleeWeaponTracerComponent::BasePoiseDamage),
            Reflect::MakeField("KnockbackForce", &MeleeWeaponTracerComponent::KnockbackForce),
            Reflect::MakeField("IsActive", &MeleeWeaponTracerComponent::IsActive),
            Reflect::MakeField("AttackDuration", &MeleeWeaponTracerComponent::AttackDuration)
        )
    };

}
