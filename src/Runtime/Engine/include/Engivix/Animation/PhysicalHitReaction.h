#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Engivix {

    // Active Ragdoll / PD-Controller Physical Hit-Reaction Solver
    // (Rockstar RAGE Euphoria / UE5 Physical Animation pattern).
    // Converts world-space impact impulses into a critically-damped angular
    // recoil offset layered on top of spine/chest/head bones.

    struct ENGIVIX_API HitReactionConfig {
        float Stiffness = 140.0f;             // Proportional gain (kp)
        float Damping = 18.0f;                // Derivative gain (kd)
        float MaxAngularVelocity = 14.0f;     // rad/s clamp
        float MaxTiltAngleDegrees = 35.0f;    // max recoil tilt clamp
        float RecoveryDuration = 0.65f;       // seconds before weight fades to 0
        float ImpulseToAngularVel = 0.08f;    // scales raw impact impulse into rad/s kick
    };

    struct ENGIVIX_API HitReactionState {
        // Local Euler offset (pitch=X, yaw=Y, roll=Z) in radians.
        glm::vec3 AngularOffset{ 0.0f };
        glm::vec3 AngularVelocity{ 0.0f };
        float BlendWeight = 0.0f;
        float RemainingTime = 0.0f;
        bool Active = false;
    };

    class ENGIVIX_API PhysicalHitReactionSolver {
    public:
        // Applies a directional world-space impact impulse to the reaction spring.
        // hitDirectionLocal should be expressed in the character's local frame (Y-up, +Z forward).
        static void ApplyImpact(
            HitReactionState& state,
            const HitReactionConfig& config,
            const glm::vec3& hitDirectionLocal,
            float impulseMagnitude
        );

        // Advances the PD spring with semi-implicit Euler integration (stable at variable dt).
        static void Step(
            HitReactionState& state,
            const HitReactionConfig& config,
            float deltaTime
        );

        // Returns the current bone rotation offset quaternion (weighted by BlendWeight).
        static glm::quat GetBoneRotationOffset(const HitReactionState& state);
    };

}
