#pragma once

#include "Engivix/Core.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include <glm/glm.hpp>
#include <vector>

namespace Engivix {

    class Scene;
    class Entity;
    struct HurtboxComponent;
    struct HurtboxShape;
    struct MeleeWeaponTracerComponent;
    struct CombatComponent;

    /// Coordinator system for frame-accurate swept weapon tracing, hurtbox evaluation, and combat resolution
    class ENGIVIX_API CombatSystem {
    public:
        /// Main update called every frame during runtime simulation
        static void Update(Scene* scene, float deltaTime);

        /// Segment-to-segment minimum squared distance algorithm in 3D space
        static bool TestSegmentToSegment(
            const glm::vec3& p1, const glm::vec3& q1,
            const glm::vec3& p2, const glm::vec3& q2,
            float& outDistSq, glm::vec3& outClosest1, glm::vec3& outClosest2
        );

        /// Point to segment minimum distance
        static float DistPointToSegment(const glm::vec3& p, const glm::vec3& a, const glm::vec3& b, glm::vec3& outClosest);
    };

}
