#define GLM_ENABLE_EXPERIMENTAL
#include "Engivix/Animation/InverseKinematics.h"
#include <glm/gtx/norm.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>

namespace Engivix {

    glm::quat InverseKinematics::RotationBetweenVectors(const glm::vec3& v1, const glm::vec3& v2) {
        if (glm::length2(v1) < 1e-6f || glm::length2(v2) < 1e-6f) {
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }

        glm::vec3 u1 = glm::normalize(v1);
        glm::vec3 u2 = glm::normalize(v2);

        float dot = glm::clamp(glm::dot(u1, u2), -1.0f, 1.0f);
        if (dot > 0.999999f) {
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }
        if (dot < -0.999999f) {
            // 180 degree rotation around any orthogonal axis
            glm::vec3 ortho = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), u1);
            if (glm::length2(ortho) < 0.001f) {
                ortho = glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), u1);
            }
            return glm::angleAxis(glm::pi<float>(), glm::normalize(ortho));
        }

        glm::vec3 axis = glm::cross(u1, u2);
        float s = std::sqrt((1.0f + dot) * 2.0f);
        float invS = 1.0f / s;
        return glm::normalize(glm::quat(s * 0.5f, axis.x * invS, axis.y * invS, axis.z * invS));
    }

    TwoBoneIKResult InverseKinematics::SolveTwoBoneIK(const TwoBoneIKParams& params) {
        TwoBoneIKResult result;

        glm::vec3 a = params.RootPos;
        glm::vec3 b = params.MidPos;
        glm::vec3 c = params.EndPos;
        glm::vec3 target = params.TargetPos;

        float len1 = params.UpperLength > 0.0f ? params.UpperLength : glm::distance(a, b);
        float len2 = params.LowerLength > 0.0f ? params.LowerLength : glm::distance(b, c);

        if (len1 < 0.0001f || len2 < 0.0001f) {
            result.NewMidPos = b;
            result.NewEndPos = c;
            return result;
        }

        glm::vec3 toTarget = target - a;
        float distToTarget = glm::length(toTarget);
        if (distToTarget < 0.0001f) {
            toTarget = glm::vec3(0.0f, -1.0f, 0.0f);
            distToTarget = 0.0001f;
        }

        // Clamp target distance to reachable range
        float maxReach = (len1 + len2) * 0.9999f;
        float minReach = std::abs(len1 - len2) * 1.0001f;
        if (minReach < 0.001f) minReach = 0.001f;
        float clampedDist = std::clamp(distToTarget, minReach, maxReach);

        glm::vec3 targetDir = toTarget / distToTarget;

        // Law of Cosines:
        // len2^2 = len1^2 + clampedDist^2 - 2 * len1 * clampedDist * cos(alpha)
        float cosAlpha = (len1 * len1 + clampedDist * clampedDist - len2 * len2) / (2.0f * len1 * clampedDist);
        cosAlpha = std::clamp(cosAlpha, -1.0f, 1.0f);
        float alpha = std::acos(cosAlpha);

        // Pole vector determines bend direction
        glm::vec3 pole = params.PoleTarget;
        if (glm::length2(pole) < 0.0001f) {
            pole = glm::vec3(0.0f, 0.0f, 1.0f);
        }

        // Project pole vector onto plane perpendicular to targetDir
        glm::vec3 poleProj = pole - targetDir * glm::dot(pole, targetDir);
        if (glm::length2(poleProj) < 0.0001f) {
            // Fallback: pick any perpendicular axis
            glm::vec3 perp = glm::cross(targetDir, glm::vec3(1.0f, 0.0f, 0.0f));
            if (glm::length2(perp) < 0.001f) {
                perp = glm::cross(targetDir, glm::vec3(0.0f, 1.0f, 0.0f));
            }
            poleProj = perp;
        }
        glm::vec3 bendDir = glm::normalize(poleProj);

        // New mid position in plane
        glm::vec3 newMid = a + targetDir * (len1 * std::cos(alpha)) + bendDir * (len1 * std::sin(alpha));
        glm::vec3 newEnd = a + targetDir * clampedDist;

        // Calculate rotation deltas
        glm::vec3 origUpperDir = glm::normalize(b - a);
        glm::vec3 newUpperDir = glm::normalize(newMid - a);
        glm::quat q1 = RotationBetweenVectors(origUpperDir, newUpperDir);

        glm::vec3 origLowerDir = glm::normalize(c - b);
        glm::vec3 newLowerDir = glm::normalize(newEnd - newMid);
        // Lower bone direction transformed by upper bone's rotation
        glm::vec3 rotatedLowerDir = q1 * origLowerDir;
        glm::quat q2 = RotationBetweenVectors(rotatedLowerDir, newLowerDir);

        float w = std::clamp(params.Weight, 0.0f, 1.0f);
        result.RootRotationDelta = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), q1, w));
        result.MidRotationDelta = glm::normalize(glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), q2, w));
        result.NewMidPos = glm::mix(b, newMid, w);
        result.NewEndPos = glm::mix(c, newEnd, w);
        result.Success = true;

        return result;
    }

} // namespace Engivix
