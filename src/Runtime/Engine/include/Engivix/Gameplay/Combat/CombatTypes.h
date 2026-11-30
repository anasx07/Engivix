#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <string>
#include <cstdint>

namespace Engivix {

    /// Body part classification for localized hurtboxes
    enum class EBodyPart : uint8_t {
        Head = 0,
        Torso,
        LeftArm,
        RightArm,
        LeftLeg,
        RightLeg,
        Custom
    };

    /// Damage classification type
    enum class EDamageType : uint8_t {
        Physical = 0,
        Slash,
        Blunt,
        Pierce,
        Fire,
        Lightning,
        PoiseOnly
    };

    /// Combat hit reaction outcome evaluated on target
    enum class ECombatReaction : uint8_t {
        None = 0,
        NormalHit,    ///< Standard impact with health and poise damage
        Blocked,      ///< Frontal block active: damage mitigated, poise cost taken
        Parried,      ///< Precise parry active: 0 damage taken, attacker is staggered
        PoiseBreak,   ///< Normal hit reduced poise to 0: character enters stagger state
        GuardBreak,   ///< Blocking hit reduced poise to 0: shield broken, extended stagger
        Dead          ///< Health reduced to 0
    };

    /// Comprehensive payload generated when an attack tracer contacts a hurtbox
    struct DamageEvent {
        uint32_t AttackerEntityID = 0xFFFFFFFF;
        uint32_t TargetEntityID = 0xFFFFFFFF;

        float BaseDamage = 35.0f;
        float FinalDamage = 35.0f;
        float PoiseDamage = 25.0f;
        float FinalPoiseDamage = 25.0f;

        EDamageType DamageType = EDamageType::Physical;
        EBodyPart HitBodyPart = EBodyPart::Torso;
        std::string HitBoneName = "";
        float BodyPartMultiplier = 1.0f;

        glm::vec3 HitPoint = glm::vec3(0.0f);
        glm::vec3 HitNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec3 ImpactImpulse = glm::vec3(0.0f);

        ECombatReaction Reaction = ECombatReaction::NormalHit;
        bool IsCritical = false;
    };

}
