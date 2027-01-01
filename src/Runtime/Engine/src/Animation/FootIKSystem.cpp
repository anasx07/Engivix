#include "Engivix/Animation/FootIKSystem.h"
#include "Engivix/Animation/InverseKinematics.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/Log.h"

#define GLM_ENABLE_EXPERIMENTAL
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <cctype>

namespace Engivix {

    namespace {
        std::string ToLower(const std::string& str) {
            std::string s = str;
            std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            return s;
        }

        bool MatchesSide(const std::string& nameLower, bool isLeft) {
            if (isLeft) {
                return nameLower.find("left") != std::string::npos ||
                       nameLower.find("_l") != std::string::npos ||
                       nameLower.find(".l") != std::string::npos ||
                       nameLower.ends_with("_l") ||
                       nameLower.ends_with(".l");
            } else {
                return nameLower.find("right") != std::string::npos ||
                       nameLower.find("_r") != std::string::npos ||
                       nameLower.find(".r") != std::string::npos ||
                       nameLower.ends_with("_r") ||
                       nameLower.ends_with(".r");
            }
        }

        std::string FindBoneByPatterns(
            const Skeleton& skeleton,
            const std::vector<std::string>& patterns,
            bool matchSide = false,
            bool isLeft = true,
            const std::vector<std::string>& excludePatterns = {}
        ) {
            for (const auto& [boneName, info] : skeleton.BoneInfoMap) {
                std::string lower = ToLower(boneName);

                bool excluded = false;
                for (const auto& exc : excludePatterns) {
                    if (lower.find(exc) != std::string::npos) {
                        excluded = true;
                        break;
                    }
                }
                if (excluded) continue;

                if (matchSide && !MatchesSide(lower, isLeft)) {
                    continue;
                }

                for (const auto& pat : patterns) {
                    if (lower.find(pat) != std::string::npos) {
                        return boneName;
                    }
                }
            }
            return "";
        }
    }

    bool FootIKSystem::AutoResolveBones(FootIKComponent& ikComp, const Skeleton& skeleton) {
        if (skeleton.BoneInfoMap.empty()) return false;

        // 1. Pelvis
        if (ikComp.PelvisBone.empty() || !skeleton.HasBone(ikComp.PelvisBone)) {
            ikComp.PelvisBone = FindBoneByPatterns(skeleton, { "pelvis", "hips", "hip" }, false, true, {});
        }

        // 2. Left Leg (Hip / Thigh, Knee / Calf / Shin, Foot / Ankle)
        if (ikComp.LeftHipBone.empty() || !skeleton.HasBone(ikComp.LeftHipBone)) {
            ikComp.LeftHipBone = FindBoneByPatterns(skeleton, { "thigh", "upperleg", "upleg" }, true, true, {});
        }
        if (ikComp.LeftKneeBone.empty() || !skeleton.HasBone(ikComp.LeftKneeBone)) {
            ikComp.LeftKneeBone = FindBoneByPatterns(skeleton, { "calf", "shin", "lowerleg", "knee", "leg" }, true, true, { "upper", "up" });
        }
        if (ikComp.LeftFootBone.empty() || !skeleton.HasBone(ikComp.LeftFootBone)) {
            ikComp.LeftFootBone = FindBoneByPatterns(skeleton, { "foot", "ankle" }, true, true, { "toe" });
        }

        // 3. Right Leg
        if (ikComp.RightHipBone.empty() || !skeleton.HasBone(ikComp.RightHipBone)) {
            ikComp.RightHipBone = FindBoneByPatterns(skeleton, { "thigh", "upperleg", "upleg" }, true, false, {});
        }
        if (ikComp.RightKneeBone.empty() || !skeleton.HasBone(ikComp.RightKneeBone)) {
            ikComp.RightKneeBone = FindBoneByPatterns(skeleton, { "calf", "shin", "lowerleg", "knee", "leg" }, true, false, { "upper", "up" });
        }
        if (ikComp.RightFootBone.empty() || !skeleton.HasBone(ikComp.RightFootBone)) {
            ikComp.RightFootBone = FindBoneByPatterns(skeleton, { "foot", "ankle" }, true, false, { "toe" });
        }

        bool leftValid = skeleton.HasBone(ikComp.LeftHipBone) &&
                         skeleton.HasBone(ikComp.LeftKneeBone) &&
                         skeleton.HasBone(ikComp.LeftFootBone);

        bool rightValid = skeleton.HasBone(ikComp.RightHipBone) &&
                          skeleton.HasBone(ikComp.RightKneeBone) &&
                          skeleton.HasBone(ikComp.RightFootBone);

        if (leftValid && rightValid) {
            ikComp.BonesResolved = true;
            ENG_CORE_INFO("FootIKSystem: Auto-resolved bones: Pelvis='{}', Left=['{}','{}','{}'], Right=['{}','{}','{}']",
                ikComp.PelvisBone, ikComp.LeftHipBone, ikComp.LeftKneeBone, ikComp.LeftFootBone,
                ikComp.RightHipBone, ikComp.RightKneeBone, ikComp.RightFootBone);
            return true;
        }

        return false;
    }

    void FootIKSystem::Update(Scene* scene, float deltaTime) {
        if (!scene || !std::isfinite(deltaTime) || deltaTime < 0.0f) return;

        auto* physicsWorld = scene->GetPhysicsWorld();
        auto& registry = scene->GetRegistry();

        struct FootIKWorkItem {
            entt::entity EntityHandle = entt::null;
            FootIKComponent* IKComp = nullptr;
            AnimatorComponent* AnimComp = nullptr;
            glm::mat4 ActorWorldTransform = glm::mat4(1.0f);
            glm::quat ActorRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            glm::vec3 ActorUp = glm::vec3(0.0f, 1.0f, 0.0f);
        };

        thread_local std::vector<FootIKWorkItem> workItems;
        workItems.clear();
        struct ClearWorkItemsGuard {
            std::vector<FootIKWorkItem>& items;
            ~ClearWorkItemsGuard() { items.clear(); }
        } clearGuard{ workItems };
        auto view = registry.view<FootIKComponent, AnimatorComponent, TransformComponent>();
        workItems.reserve(view.size_hint());

        const float decayAlpha = glm::clamp(deltaTime * 10.0f, 0.0f, 1.0f);
        const float weightAlpha = glm::clamp(deltaTime * 12.0f, 0.0f, 1.0f);

        for (auto entityHandle : view) {
            auto& ikComp = view.get<FootIKComponent>(entityHandle);
            auto& animComp = view.get<AnimatorComponent>(entityHandle);
            auto& transformComp = view.get<TransformComponent>(entityHandle);

            if (!ikComp.Enabled || ikComp.Weight <= 0.0001f || !physicsWorld) {
                // Smoothly decay offsets and weight when disabled or in Edit Mode (no physics world)
                ikComp.CurrentWeight = glm::mix(ikComp.CurrentWeight, 0.0f, decayAlpha);
                ikComp.CurrentLeftOffset = glm::mix(ikComp.CurrentLeftOffset, 0.0f, decayAlpha);
                ikComp.CurrentRightOffset = glm::mix(ikComp.CurrentRightOffset, 0.0f, decayAlpha);
                ikComp.CurrentPelvisOffset = glm::mix(ikComp.CurrentPelvisOffset, 0.0f, decayAlpha);
                ikComp.CurrentLeftFootRot = glm::slerp(ikComp.CurrentLeftFootRot, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), decayAlpha);
                ikComp.CurrentRightFootRot = glm::slerp(ikComp.CurrentRightFootRot, glm::quat(1.0f, 0.0f, 0.0f, 0.0f), decayAlpha);
                continue;
            }

            if (!animComp.RuntimeAnimator || !animComp.RuntimeAnimator->GetSkeleton()) continue;

            // Check if grounded and optionally fade FootIK weight during fast running/sprinting (UE5/Unity standard)
            bool isGrounded = true;
            float speedScale = 1.0f;
            if (registry.all_of<CharacterMovementComponent>(entityHandle)) {
                const auto& moveComp = registry.get<CharacterMovementComponent>(entityHandle);
                if (ikComp.DisableInAir) {
                    isGrounded = moveComp.IsGrounded;
                }
                if (ikComp.EnableSpeedWeightFade && ikComp.SpeedFadeEnd > ikComp.SpeedFadeStart + 0.01f) {
                    const float hSpeed = std::sqrt(moveComp.Velocity.x * moveComp.Velocity.x + moveComp.Velocity.z * moveComp.Velocity.z);
                    const float t = glm::clamp((hSpeed - ikComp.SpeedFadeStart) / (ikComp.SpeedFadeEnd - ikComp.SpeedFadeStart), 0.0f, 1.0f);
                    speedScale = glm::mix(1.0f, glm::clamp(ikComp.MinRunWeight, 0.0f, 1.0f), t);
                }
            }

            float targetWeight = isGrounded ? (ikComp.Weight * speedScale) : 0.0f;
            ikComp.CurrentWeight = glm::mix(ikComp.CurrentWeight, targetWeight, weightAlpha);
            if (ikComp.CurrentWeight <= 0.001f) continue;

            glm::mat4 actorWorldTransform = scene->GetWorldTransform(entityHandle);
            glm::quat actorRot = transformComp.GetOrientation();
            glm::vec3 actorUp = actorRot * glm::vec3(0.0f, 1.0f, 0.0f);
            actorUp = glm::length2(actorUp) < 0.0001f ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::normalize(actorUp);

            workItems.push_back({ entityHandle, &ikComp, &animComp, actorWorldTransform, actorRot, actorUp });
        }

        if (workItems.empty()) return;

        auto solveItem = [&](const FootIKWorkItem& item) {
            entt::entity entityHandle = item.EntityHandle;
            FootIKComponent& ikComp = *item.IKComp;
            AnimatorComponent& animComp = *item.AnimComp;
            auto animator = animComp.RuntimeAnimator;
            auto skeleton = animator->GetSkeleton();

            // Auto-resolve bone names if not yet resolved
            if (!ikComp.BonesResolved) {
                if (!AutoResolveBones(ikComp, *skeleton)) {
                    return;
                }
            }

            const glm::mat4& actorWorldTransform = item.ActorWorldTransform;
            const glm::quat& actorRot = item.ActorRot;
            const glm::vec3& actorUp = item.ActorUp;

            // Retrieve current foot transforms in model space
            glm::mat4 leftFootMat(1.0f);
            glm::mat4 rightFootMat(1.0f);
            if (!animator->GetSocketTransform(ikComp.LeftFootBone, leftFootMat) ||
                !animator->GetSocketTransform(ikComp.RightFootBone, rightFootMat)) {
                return;
            }

            glm::vec3 leftFootWorld = glm::vec3(actorWorldTransform * leftFootMat[3]);
            glm::vec3 rightFootWorld = glm::vec3(actorWorldTransform * rightFootMat[3]);

            float totalRayDist = ikComp.RaycastUpDistance + ikComp.RaycastDownDistance;

            // 1. Raycast Left Foot
            float leftOffsetTarget = 0.0f;
            glm::quat leftRotTarget = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            bool leftHitGround = false;

            if (physicsWorld) {
                glm::vec3 rayStart = leftFootWorld + actorUp * ikComp.RaycastUpDistance;
                HitResult hit = physicsWorld->RaycastIgnoring(rayStart, -actorUp, totalRayDist, (uint32_t)entityHandle);
                if (hit.Hit && hit.EntityID != (uint32_t)entityHandle) {
                    leftHitGround = true;
                    glm::vec3 targetAnklePos = hit.Position + actorUp * ikComp.FootHeightOffset;
                    leftOffsetTarget = glm::dot(targetAnklePos - leftFootWorld, actorUp);
                    const float minDrop = std::min(ikComp.MaxFootDropOffset, ikComp.MaxFootClimbOffset);
                    const float maxClimb = std::max(ikComp.MaxFootDropOffset, ikComp.MaxFootClimbOffset);
                    leftOffsetTarget = std::clamp(leftOffsetTarget, minDrop, maxClimb);

                    if (ikComp.AlignFootToGround && glm::length2(hit.Normal) > 0.001f) {
                        glm::vec3 n = glm::normalize(hit.Normal);
                        float cosAngle = glm::dot(actorUp, n);
                        float minCos = std::cos(glm::radians(ikComp.MaxSurfaceAngleDegrees));
                        if (cosAngle >= minCos && cosAngle < 0.9999f) {
                            glm::quat alignQ = InverseKinematics::RotationBetweenVectors(actorUp, n);
                            const float maxPitchRad = glm::radians(std::max(0.0f, ikComp.MaxFootPitchDegrees));
                            const float curAngle = glm::angle(alignQ);
                            if (curAngle > maxPitchRad && curAngle > 1e-4f) {
                                alignQ = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), alignQ, maxPitchRad / curAngle);
                            }
                            leftRotTarget = alignQ;
                        }
                    }
                }
            }

            // 2. Raycast Right Foot
            float rightOffsetTarget = 0.0f;
            glm::quat rightRotTarget = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            bool rightHitGround = false;

            if (physicsWorld) {
                glm::vec3 rayStart = rightFootWorld + actorUp * ikComp.RaycastUpDistance;
                HitResult hit = physicsWorld->RaycastIgnoring(rayStart, -actorUp, totalRayDist, (uint32_t)entityHandle);
                if (hit.Hit && hit.EntityID != (uint32_t)entityHandle) {
                    rightHitGround = true;
                    glm::vec3 targetAnklePos = hit.Position + actorUp * ikComp.FootHeightOffset;
                    rightOffsetTarget = glm::dot(targetAnklePos - rightFootWorld, actorUp);
                    const float minDrop = std::min(ikComp.MaxFootDropOffset, ikComp.MaxFootClimbOffset);
                    const float maxClimb = std::max(ikComp.MaxFootDropOffset, ikComp.MaxFootClimbOffset);
                    rightOffsetTarget = std::clamp(rightOffsetTarget, minDrop, maxClimb);

                    if (ikComp.AlignFootToGround && glm::length2(hit.Normal) > 0.001f) {
                        glm::vec3 n = glm::normalize(hit.Normal);
                        float cosAngle = glm::dot(actorUp, n);
                        float minCos = std::cos(glm::radians(ikComp.MaxSurfaceAngleDegrees));
                        if (cosAngle >= minCos && cosAngle < 0.9999f) {
                            glm::quat alignQ = InverseKinematics::RotationBetweenVectors(actorUp, n);
                            const float maxPitchRad = glm::radians(std::max(0.0f, ikComp.MaxFootPitchDegrees));
                            const float curAngle = glm::angle(alignQ);
                            if (curAngle > maxPitchRad && curAngle > 1e-4f) {
                                alignQ = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), alignQ, maxPitchRad / curAngle);
                            }
                            rightRotTarget = alignQ;
                        }
                    }
                }
            }

            // 3. Pelvis Dip: Accommodates lowest foot so legs never overstretch
            float targetPelvisOffset = 0.0f;
            if (leftHitGround || rightHitGround) {
                targetPelvisOffset = std::min(0.0f, std::min(leftOffsetTarget, rightOffsetTarget));
            }

            // Smooth interpolation
            float footInterpAlpha = glm::clamp(deltaTime * ikComp.FootInterpSpeed, 0.0f, 1.0f);
            float pelvisInterpAlpha = glm::clamp(deltaTime * ikComp.PelvisInterpSpeed, 0.0f, 1.0f);

            ikComp.CurrentLeftOffset = glm::mix(ikComp.CurrentLeftOffset, leftOffsetTarget, footInterpAlpha);
            ikComp.CurrentRightOffset = glm::mix(ikComp.CurrentRightOffset, rightOffsetTarget, footInterpAlpha);
            ikComp.CurrentPelvisOffset = glm::mix(ikComp.CurrentPelvisOffset, targetPelvisOffset, pelvisInterpAlpha);
            ikComp.CurrentLeftFootRot = glm::slerp(ikComp.CurrentLeftFootRot, leftRotTarget, footInterpAlpha);
            ikComp.CurrentRightFootRot = glm::slerp(ikComp.CurrentRightFootRot, rightRotTarget, footInterpAlpha);

            float effectiveWeight = ikComp.CurrentWeight;

            // 4. Apply Pelvis Dip
            if (!ikComp.PelvisBone.empty() && std::abs(ikComp.CurrentPelvisOffset) > 0.0001f) {
                glm::vec3 pelvisShiftModel = glm::vec3(0.0f, ikComp.CurrentPelvisOffset * effectiveWeight, 0.0f);
                animator->ApplyBoneOffset(ikComp.PelvisBone, pelvisShiftModel, true);
            }

            // Calculate relative foot adjustments above lowered pelvis
            float effectiveLeftOffset = (ikComp.CurrentLeftOffset - ikComp.CurrentPelvisOffset) * effectiveWeight;
            float effectiveRightOffset = (ikComp.CurrentRightOffset - ikComp.CurrentPelvisOffset) * effectiveWeight;

            // 5. Solve Left Leg IK (skip when offset is negligible to preserve authored animation)
            if (std::abs(effectiveLeftOffset) > 0.002f) {
                glm::mat4 hipMat(1.0f), kneeMat(1.0f), footMat(1.0f);
                if (animator->GetSocketTransform(ikComp.LeftHipBone, hipMat) &&
                    animator->GetSocketTransform(ikComp.LeftKneeBone, kneeMat) &&
                    animator->GetSocketTransform(ikComp.LeftFootBone, footMat)) {

                    glm::vec3 hipPos = glm::vec3(hipMat[3]);
                    glm::vec3 kneePos = glm::vec3(kneeMat[3]);
                    glm::vec3 footPos = glm::vec3(footMat[3]);

                    glm::vec3 targetFootPos = footPos + glm::vec3(0.0f, effectiveLeftOffset, 0.0f);

                    // Natural bend direction for pole vector
                    glm::vec3 poleTarget = (kneePos - hipPos) + (kneePos - footPos);
                    if (glm::length2(poleTarget) < 0.001f) {
                        poleTarget = glm::vec3(0.0f, 0.0f, 1.0f);
                    } else {
                        poleTarget = glm::normalize(poleTarget);
                    }

                    animator->ApplyTwoBoneIK(
                        ikComp.LeftHipBone,
                        ikComp.LeftKneeBone,
                        ikComp.LeftFootBone,
                        targetFootPos,
                        poleTarget,
                        effectiveWeight
                    );
                }
            }

            // 6. Solve Right Leg IK (skip when offset is negligible to preserve authored animation)
            if (std::abs(effectiveRightOffset) > 0.002f) {
                glm::mat4 hipMat(1.0f), kneeMat(1.0f), footMat(1.0f);
                if (animator->GetSocketTransform(ikComp.RightHipBone, hipMat) &&
                    animator->GetSocketTransform(ikComp.RightKneeBone, kneeMat) &&
                    animator->GetSocketTransform(ikComp.RightFootBone, footMat)) {

                    glm::vec3 hipPos = glm::vec3(hipMat[3]);
                    glm::vec3 kneePos = glm::vec3(kneeMat[3]);
                    glm::vec3 footPos = glm::vec3(footMat[3]);

                    glm::vec3 targetFootPos = footPos + glm::vec3(0.0f, effectiveRightOffset, 0.0f);

                    glm::vec3 poleTarget = (kneePos - hipPos) + (kneePos - footPos);
                    if (glm::length2(poleTarget) < 0.001f) {
                        poleTarget = glm::vec3(0.0f, 0.0f, 1.0f);
                    } else {
                        poleTarget = glm::normalize(poleTarget);
                    }

                    animator->ApplyTwoBoneIK(
                        ikComp.RightHipBone,
                        ikComp.RightKneeBone,
                        ikComp.RightFootBone,
                        targetFootPos,
                        poleTarget,
                        effectiveWeight
                    );
                }
            }

            // 7. Align Foot Orientations to Ground Normal
            if (ikComp.AlignFootToGround) {
                if (glm::angle(ikComp.CurrentLeftFootRot) > 0.001f) {
                    glm::quat leftRotModel = glm::inverse(actorRot) * ikComp.CurrentLeftFootRot * actorRot;
                    animator->ApplyBoneRotation(ikComp.LeftFootBone, leftRotModel, true);
                }
                if (glm::angle(ikComp.CurrentRightFootRot) > 0.001f) {
                    glm::quat rightRotModel = glm::inverse(actorRot) * ikComp.CurrentRightFootRot * actorRot;
                    animator->ApplyBoneRotation(ikComp.RightFootBone, rightRotModel, true);
                }
            }

            // 8. Synchronize GPU Skinning Matrices
            animator->RecalculateFinalMatrices();

            // 9. Update active socket transform cache without per-frame string hashmap allocations
            if (!animComp.SocketBoneName.empty()) {
                animComp.HasCachedSocketTransform = animator->GetSocketTransform(animComp.SocketBoneName, animComp.CachedSocketTransform);
            } else {
                animComp.HasCachedSocketTransform = false;
            }
        };

        auto& ts = TaskScheduler::Get();
        if (workItems.size() >= 2 && ts.IsRunning() && ts.GetActiveWorkerCount() > 0) {
            const FootIKWorkItem* itemsData = workItems.data();
            uint32_t workerCount = static_cast<uint32_t>(std::max<size_t>(2, ts.GetActiveWorkerCount()));
            uint32_t batchSize = std::max<uint32_t>(1u, static_cast<uint32_t>((workItems.size() + workerCount - 1) / workerCount));
            ts.ParallelFor(
                static_cast<uint32_t>(workItems.size()),
                batchSize,
                [&, itemsData](uint32_t startIndex, uint32_t batchCount) {
                    for (uint32_t i = 0; i < batchCount; ++i) {
                        solveItem(itemsData[startIndex + i]);
                    }
                }
            );
        } else {
            for (const auto& item : workItems) {
                solveItem(item);
            }
        }
    }

} // namespace Engivix
