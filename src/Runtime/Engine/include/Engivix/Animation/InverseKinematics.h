#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

namespace Engivix {

    struct TwoBoneIKParams {
        glm::vec3 RootPos = glm::vec3(0.0f);     // Upper joint (Hip / Shoulder)
        glm::vec3 MidPos = glm::vec3(0.0f);      // Middle joint (Knee / Elbow)
        glm::vec3 EndPos = glm::vec3(0.0f);      // End joint (Ankle / Wrist)
        glm::vec3 TargetPos = glm::vec3(0.0f);   // Desired End position in same space
        glm::vec3 PoleTarget = glm::vec3(0.0f, 0.0f, 1.0f); // Direction knee/elbow points
        float UpperLength = 0.0f;               // If <= 0, computed from length(MidPos - RootPos)
        float LowerLength = 0.0f;               // If <= 0, computed from length(EndPos - MidPos)
        float Weight = 1.0f;                    // Blend weight between FK (0.0) and IK (1.0)
    };

    struct TwoBoneIKResult {
        glm::vec3 NewMidPos = glm::vec3(0.0f);
        glm::vec3 NewEndPos = glm::vec3(0.0f);
        glm::quat RootRotationDelta = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        glm::quat MidRotationDelta = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        bool Success = false;
    };

    class ENGIVIX_API InverseKinematics {
    public:
        /**
         * Solves analytical Two-Bone Inverse Kinematics using the Law of Cosines.
         * Produces the exact new middle joint position and additive rotation deltas.
         */
        static TwoBoneIKResult SolveTwoBoneIK(const TwoBoneIKParams& params);

        /**
         * Computes shortest arc rotation quaternion from direction vector v1 to v2.
         */
        static glm::quat RotationBetweenVectors(const glm::vec3& v1, const glm::vec3& v2);
    };

} // namespace Engivix
