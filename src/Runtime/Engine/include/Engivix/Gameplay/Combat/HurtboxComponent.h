#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ComponentReflection.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string>
#include <vector>

namespace Engivix {

    class Entity;

    /// Definition of an individual bone-attached hurtbox volume (Sphere or Capsule)
    struct HurtboxShape {
        std::string Name = "Torso";
        std::string BoneName = "Spine";          ///< Attached skeletal bone (e.g. "Head", "Spine", "LeftArm")
        EBodyPart Part = EBodyPart::Torso;
        glm::vec3 LocalOffset = glm::vec3(0.0f); ///< Offset from bone socket origin in local space
        float Radius = 0.25f;                    ///< Collision sphere/capsule radius (meters)
        float Height = 0.45f;                    ///< Capsule length along local Y axis (0.0 = pure sphere)
        float DamageMultiplier = 1.0f;           ///< Localized damage multiplier (Head = 2.5x, Limbs = 0.75x)
        float PoiseDamageMultiplier = 1.0f;      ///< Localized poise damage multiplier
        bool IsInvulnerable = false;             ///< If true, hits are ignored (e.g. roll i-frames)
    };

    /// Component attached to actors to register precise, bone-attached damage reception zones
    struct ENGIVIX_API HurtboxComponent {
        std::vector<HurtboxShape> Hurtboxes;
        bool Enabled = true;

        HurtboxComponent();
        HurtboxComponent(const HurtboxComponent&) = default;

        /// Convenience setup configuring standard Head, Torso, Arms, and Legs
        void SetupHumanoidHurtboxes();

        /// Computes the active world-space capsule line segment [outStart, outEnd] and radius
        /// by evaluating the attached bone's socket transform from AnimatorComponent, or fallback to TransformComponent.
        bool GetHurtboxWorldSegment(const HurtboxShape& shape, Entity entity, glm::vec3& outStart, glm::vec3& outEnd, float& outRadius) const;

        ENG_COMPONENT(HurtboxComponent, 1,
            Reflect::MakeField("Enabled", &HurtboxComponent::Enabled)
        )
    };

}
