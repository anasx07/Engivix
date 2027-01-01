#include "Engivix/Animation/PhysicalHitReaction.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    void PhysicalHitReactionSolver::ApplyImpact(
        HitReactionState& state,
        const HitReactionConfig& config,
        const glm::vec3& hitDirectionLocal,
        float impulseMagnitude
    ) {
        if (impulseMagnitude <= 0.0f) return;

        const float len = glm::length(hitDirectionLocal);
        const glm::vec3 dir = (len > 1e-4f) ? (hitDirectionLocal / len) : glm::vec3(0.0f, 0.0f, -1.0f);

        // Convert linear hit direction into upper-body recoil torque (cross(up, dir)):
        // - Hit from front (+Z -> dir = -Z) pitches torso backward (-X rotation)
        // - Hit from right (+X -> dir = -X) rolls torso left (+Z rotation)
        const glm::vec3 up(0.0f, 1.0f, 0.0f);
        glm::vec3 torqueAxis = glm::cross(up, dir);
        const float axisLen = glm::length(torqueAxis);
        if (axisLen > 1e-4f) {
            torqueAxis /= axisLen;
        } else {
            torqueAxis = glm::vec3(1.0f, 0.0f, 0.0f);
        }

        const float kickSpeed = impulseMagnitude * config.ImpulseToAngularVel;
        state.AngularVelocity += torqueAxis * kickSpeed;

        const float velMag = glm::length(state.AngularVelocity);
        if (velMag > config.MaxAngularVelocity) {
            state.AngularVelocity = (state.AngularVelocity / velMag) * config.MaxAngularVelocity;
        }

        state.BlendWeight = 1.0f;
        state.RemainingTime = std::max(0.05f, config.RecoveryDuration);
        state.Active = true;
    }

    void PhysicalHitReactionSolver::Step(
        HitReactionState& state,
        const HitReactionConfig& config,
        float deltaTime
    ) {
        if (!state.Active || deltaTime <= 0.0f) return;

        // Clamp large frame hitches into fixed substeps for unconditional spring stability.
        constexpr float kMaxSubstep = 1.0f / 60.0f;
        float remaining = std::min(deltaTime, 0.1f);
        const float maxTiltRad = glm::radians(std::max(1.0f, config.MaxTiltAngleDegrees));

        while (remaining > 0.0f) {
            const float dt = std::min(remaining, kMaxSubstep);
            remaining -= dt;

            // PD spring driving AngularOffset -> 0
            const glm::vec3 accel = -config.Stiffness * state.AngularOffset - config.Damping * state.AngularVelocity;
            state.AngularVelocity += accel * dt;

            const float velMag = glm::length(state.AngularVelocity);
            if (velMag > config.MaxAngularVelocity) {
                state.AngularVelocity = (state.AngularVelocity / velMag) * config.MaxAngularVelocity;
            }

            state.AngularOffset += state.AngularVelocity * dt;
            const float offsetMag = glm::length(state.AngularOffset);
            if (offsetMag > maxTiltRad) {
                state.AngularOffset = (state.AngularOffset / offsetMag) * maxTiltRad;
            }
        }

        state.RemainingTime = std::max(0.0f, state.RemainingTime - deltaTime);
        const float duration = std::max(0.05f, config.RecoveryDuration);
        state.BlendWeight = glm::clamp(state.RemainingTime / duration, 0.0f, 1.0f);

        if (state.RemainingTime <= 0.0f &&
            glm::length(state.AngularOffset) < 1e-3f &&
            glm::length(state.AngularVelocity) < 1e-2f) {
            state.AngularOffset = glm::vec3(0.0f);
            state.AngularVelocity = glm::vec3(0.0f);
            state.BlendWeight = 0.0f;
            state.Active = false;
        }
    }

    glm::quat PhysicalHitReactionSolver::GetBoneRotationOffset(const HitReactionState& state) {
        if (!state.Active || state.BlendWeight <= 1e-4f) {
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }
        const glm::vec3 weighted = state.AngularOffset * state.BlendWeight;
        return glm::quat(weighted);
    }

}
