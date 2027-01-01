#pragma once

#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

namespace Engivix {

    struct VehicleAIControlOutput {
        float Throttle = 0.0f;
        float Steer = 0.0f;
        bool Handbrake = false;
    };

    class VehicleAISystem {
    public:
        struct SplineSample {
            glm::vec3 Position{ 0.0f };
            glm::vec3 Tangent{ 0.0f, 0.0f, 1.0f };
            glm::vec3 Right{ 1.0f, 0.0f, 0.0f };
            float ArcLength = 0.0f;
            float Curvature = 0.0f;
        };

        struct CachedSpline {
            std::vector<SplineSample> Samples;
            float TotalLength = 0.0f;
            float RoadWidth = 20.0f;
            bool ClosedLoop = true;
            size_t SourcePointCount = 0;
            glm::vec3 FirstPoint{ 0.0f };
        };

        struct AgentRuntimeState {
            float StuckTimer = 0.0f;
            float ReverseTimer = 0.0f;
            float ReverseSteer = 0.0f;
            float OffKilterTimer = 0.0f;
            float DynamicLaneOffset = 0.0f;
            int ConsecutiveStucks = 0;
            int LastClosestIdx = -1;
        };

        static glm::vec3 EvalCatmullRom(const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t) {
            const float t2 = t * t;
            const float t3 = t2 * t;
            return 0.5f * (
                (2.0f * p1) +
                (-p0 + p2) * t +
                (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3
            );
        }

        static CachedSpline BuildSplineCache(const RoadSplineComponent& spline, const glm::mat4& worldMat) {
            CachedSpline cache;
            cache.RoadWidth = std::max(6.0f, spline.RoadWidth);
            cache.ClosedLoop = spline.ClosedLoop;
            const auto& pts = spline.ControlPoints;
            const size_t n = pts.size();
            if (n < 2) return cache;

            cache.SourcePointCount = n;
            cache.FirstPoint = pts[0];

            constexpr int kSamplesPerSeg = 16;
            const size_t segCount = spline.ClosedLoop ? n : (n - 1);
            cache.Samples.reserve(segCount * kSamplesPerSeg);

            auto getPt = [&](int idx) -> glm::vec3 {
                int wrapped = spline.ClosedLoop
                    ? ((idx % static_cast<int>(n)) + static_cast<int>(n)) % static_cast<int>(n)
                    : std::clamp(idx, 0, static_cast<int>(n) - 1);
                return glm::vec3(worldMat * glm::vec4(pts[wrapped], 1.0f));
            };

            float accumLen = 0.0f;
            for (size_t i = 0; i < segCount; ++i) {
                const glm::vec3 p0 = getPt(static_cast<int>(i) - 1);
                const glm::vec3 p1 = getPt(static_cast<int>(i));
                const glm::vec3 p2 = getPt(static_cast<int>(i) + 1);
                const glm::vec3 p3 = getPt(static_cast<int>(i) + 2);
                for (int s = 0; s < kSamplesPerSeg; ++s) {
                    const float t = static_cast<float>(s) / static_cast<float>(kSamplesPerSeg);
                    SplineSample smp;
                    smp.Position = EvalCatmullRom(p0, p1, p2, p3, t);
                    if (!cache.Samples.empty()) {
                        accumLen += glm::length(smp.Position - cache.Samples.back().Position);
                    }
                    smp.ArcLength = accumLen;
                    cache.Samples.push_back(smp);
                }
            }

            const size_t total = cache.Samples.size();
            if (total < 3) return cache;
            if (spline.ClosedLoop) {
                cache.TotalLength = accumLen + glm::length(cache.Samples.front().Position - cache.Samples.back().Position);
            } else {
                cache.TotalLength = accumLen;
            }

            // Compute tangents, right vectors, and signed/unsigned curvature at each sample
            for (size_t i = 0; i < total; ++i) {
                const size_t iPrev = spline.ClosedLoop ? ((i + total - 1) % total) : (i > 0 ? i - 1 : 0);
                const size_t iNext = spline.ClosedLoop ? ((i + 1) % total) : std::min(i + 1, total - 1);
                glm::vec3 d = cache.Samples[iNext].Position - cache.Samples[iPrev].Position;
                d.y = 0.0f;
                const float len = glm::length(d);
                const glm::vec3 tang = (len > 1e-4f) ? (d / len) : glm::vec3(0.0f, 0.0f, 1.0f);
                cache.Samples[i].Tangent = tang;
                // Consistent with VehicleRigScript (+Y up, +Z forward -> sRight = cross(Up, Fwd))
                cache.Samples[i].Right = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), tang));
            }

            for (size_t i = 0; i < total; ++i) {
                const size_t iPrev = spline.ClosedLoop ? ((i + total - 2) % total) : (i >= 2 ? i - 2 : 0);
                const size_t iNext = spline.ClosedLoop ? ((i + 2) % total) : std::min(i + 2, total - 1);
                const glm::vec3 tPrev = cache.Samples[iPrev].Tangent;
                const glm::vec3 tNext = cache.Samples[iNext].Tangent;
                const float ds = std::max(0.5f, glm::length(cache.Samples[iNext].Position - cache.Samples[iPrev].Position));
                const float dTheta = std::acos(glm::clamp(glm::dot(tPrev, tNext), -1.0f, 1.0f));
                cache.Samples[i].Curvature = dTheta / ds;
            }
            return cache;
        }

        static SplineSample SampleAtArcLength(const CachedSpline& spline, float s) {
            const auto& smp = spline.Samples;
            const size_t n = smp.size();
            if (n == 0) return {};
            if (spline.ClosedLoop && spline.TotalLength > 0.01f) {
                s = std::fmod(s, spline.TotalLength);
                if (s < 0.0f) s += spline.TotalLength;
            } else {
                s = glm::clamp(s, 0.0f, spline.TotalLength);
            }

            auto it = std::lower_bound(smp.begin(), smp.end(), s, [](const SplineSample& a, float val) {
                return a.ArcLength < val;
            });
            size_t idx1 = static_cast<size_t>(std::distance(smp.begin(), it));
            if (idx1 == 0) return smp[0];
            if (idx1 >= n) return smp.back();
            size_t idx0 = idx1 - 1;
            const float segLen = std::max(1e-4f, smp[idx1].ArcLength - smp[idx0].ArcLength);
            const float alpha = glm::clamp((s - smp[idx0].ArcLength) / segLen, 0.0f, 1.0f);

            SplineSample out;
            out.Position = glm::mix(smp[idx0].Position, smp[idx1].Position, alpha);
            out.Tangent = glm::normalize(glm::mix(smp[idx0].Tangent, smp[idx1].Tangent, alpha));
            out.Right = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), out.Tangent));
            out.ArcLength = s;
            out.Curvature = glm::mix(smp[idx0].Curvature, smp[idx1].Curvature, alpha);
            return out;
        }

        static VehicleAIControlOutput ComputeControl(
            Scene* scene,
            Entity carEntity,
            VehicleAIControllerComponent& ai,
            PhysicsWorld* pw,
            float dt,
            float currentForwardSpeed,
            int groundedWheels
        ) {
            VehicleAIControlOutput out{};
            if (!scene || !ai.Enabled || !carEntity.HasComponent<TransformComponent>()) return out;

            if (ai.SkillPreset != ai.LastAppliedPreset && ai.SkillPreset != static_cast<int>(VehicleAISkillPreset::Custom)) {
                ai.ApplyPreset(static_cast<VehicleAISkillPreset>(ai.SkillPreset));
            }

            // 1. Locate target RoadSplineComponent
            auto& reg = scene->GetRegistry();
            entt::entity splineEnt = entt::null;
            auto splineView = reg.view<RoadSplineComponent, TransformComponent>();
            for (auto e : splineView) {
                const auto& rs = splineView.get<RoadSplineComponent>(e);
                if (!rs.Enabled || rs.ControlPoints.size() < 2) continue;
                if (!ai.TargetSplineTag.empty()) {
                    if (reg.all_of<TagComponent>(e) && reg.get<TagComponent>(e).Tag == ai.TargetSplineTag) {
                        splineEnt = e;
                        break;
                    }
                } else {
                    splineEnt = e;
                    break;
                }
            }
            if (splineEnt == entt::null) return out;

            const auto& rs = reg.get<RoadSplineComponent>(splineEnt);
            const uint32_t splineKey = static_cast<uint32_t>(splineEnt);
            auto& splineCacheMap = GetSplineCacheMap();
            auto cacheIt = splineCacheMap.find(splineKey);
            if (cacheIt == splineCacheMap.end() ||
                cacheIt->second.SourcePointCount != rs.ControlPoints.size() ||
                cacheIt->second.FirstPoint != rs.ControlPoints[0]) {
                splineCacheMap[splineKey] = BuildSplineCache(rs, scene->GetWorldTransform(splineEnt));
                cacheIt = splineCacheMap.find(splineKey);
            }
            const CachedSpline& spline = cacheIt->second;
            if (spline.Samples.size() < 3) return out;

            const uint32_t entityID = static_cast<uint32_t>(carEntity.GetHandle());
            auto& agentState = GetAgentStateMap()[entityID];

            const auto& tc = carEntity.GetComponent<TransformComponent>();
            const glm::vec3 carPos = tc.Translation;
            const glm::quat carQuat = glm::quat(tc.Rotation);
            const glm::vec3 sFwd = glm::normalize(carQuat * glm::vec3(0.0f, 0.0f, 1.0f));
            const glm::vec3 sRight = glm::normalize(carQuat * glm::vec3(1.0f, 0.0f, 0.0f));
            const glm::vec3 sUp = glm::normalize(carQuat * glm::vec3(0.0f, 1.0f, 0.0f));

            // 2. Closest-point projection onto racing spline
            int closestIdx = 0;
            float bestDistSq = 1e18f;
            const int nSmp = static_cast<int>(spline.Samples.size());
            for (int i = 0; i < nSmp; ++i) {
                const glm::vec3 d = spline.Samples[i].Position - carPos;
                const float d2 = d.x * d.x + d.z * d.z;
                if (d2 < bestDistSq) {
                    bestDistSq = d2;
                    closestIdx = i;
                }
            }
            agentState.LastClosestIdx = closestIdx;
            const SplineSample& closest = spline.Samples[closestIdx];
            ai.CurrentSplineT = (spline.TotalLength > 0.01f) ? (closest.ArcLength / spline.TotalLength) : 0.0f;

            // Lateral signed offset from spline centerline
            const glm::vec3 offsetFromCenter = carPos - closest.Position;
            const float lateralError = glm::dot(glm::vec3(offsetFromCenter.x, 0.0f, offsetFromCenter.z), closest.Right);
            const float halfRoad = spline.RoadWidth * 0.5f;

            // 3. Stage-1 High-Centered / Barrier-Climb / Flipped Recovery -> Clean Spline Re-Alignment
            const bool isHighCentered = (sUp.y < 0.62f) || (groundedWheels < 2 && std::abs(currentForwardSpeed) < 2.5f) || (std::abs(lateralError) > halfRoad * 1.05f);
            if (isHighCentered) {
                agentState.OffKilterTimer += dt;
            } else {
                agentState.OffKilterTimer = std::max(0.0f, agentState.OffKilterTimer - dt * 2.0f);
            }

            if (ai.ResetToSplineIfHighCentered && pw && (agentState.OffKilterTimer >= 1.35f || agentState.ConsecutiveStucks >= 2)) {
                agentState.OffKilterTimer = 0.0f;
                agentState.StuckTimer = 0.0f;
                agentState.ReverseTimer = 0.0f;
                agentState.ConsecutiveStucks = 0;
                ai.RecoveryState = 2;

                const float safeLane = glm::clamp(ai.PreferredLaneOffset, -halfRoad * 0.35f, halfRoad * 0.35f);
                glm::vec3 resetPos = closest.Position + closest.Right * safeLane + glm::vec3(0.0f, 0.65f, 0.0f);
                HitResult gHit = pw->RaycastIgnoring(resetPos + glm::vec3(0.0f, 2.5f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f), 15.0f, entityID);
                if (gHit.Hit) {
                    resetPos = gHit.Position + glm::vec3(0.0f, 0.55f, 0.0f);
                }
                const float yaw = std::atan2(closest.Tangent.x, closest.Tangent.z);
                pw->TeleportTransform(entityID, resetPos, glm::vec3(0.0f, yaw, 0.0f), true);
                return out;
            }

            // 4. Stage-2 Reverse & Counter-Steer Stuck Recovery
            if (agentState.ReverseTimer > 0.0f) {
                agentState.ReverseTimer = std::max(0.0f, agentState.ReverseTimer - dt);
                ai.RecoveryState = 1;
                out.Throttle = -0.70f;
                out.Steer = agentState.ReverseSteer;
                return out;
            }

            if (std::abs(currentForwardSpeed) < 1.5f) {
                agentState.StuckTimer += dt;
                if (agentState.StuckTimer >= std::max(0.6f, ai.StuckTimeThreshold)) {
                    agentState.StuckTimer = 0.0f;
                    agentState.ReverseTimer = std::max(0.5f, ai.ReverseDuration);
                    agentState.ConsecutiveStucks++;
                    // Steer back toward road centerline while reversing
                    agentState.ReverseSteer = (lateralError > 0.0f) ? 0.85f : -0.85f;
                    ai.RecoveryState = 1;
                    out.Throttle = -0.70f;
                    out.Steer = agentState.ReverseSteer;
                    return out;
                }
            } else {
                agentState.StuckTimer = 0.0f;
                if (currentForwardSpeed > 6.0f) {
                    agentState.ConsecutiveStucks = 0;
                }
            }
            ai.RecoveryState = 0;

            // 5. 5-Ray Forward Jolt Physics Whisker Sensor Fan (Barriers, Walls, Obstacles, Cars)
            float avoidanceSteer = 0.0f;
            float obstacleSlowdown = 1.0f;
            if (pw && ai.SensorRange > 2.0f) {
                static constexpr float kAnglesDeg[5] = { -42.0f, -18.0f, 0.0f, 18.0f, 42.0f };
                // Negative angle rotates toward +sRight (screen-left); positive angle toward -sRight (screen-right)
                static constexpr float kSteerWeights[5] = { 0.55f, 0.95f, 0.0f, -0.95f, -0.55f };
                const glm::vec3 rayOrigin = carPos + sUp * 0.65f + sFwd * 2.0f;

                float leftThreat = 0.0f;
                float rightThreat = 0.0f;
                for (int rIdx = 0; rIdx < 5; ++rIdx) {
                    const float angRad = glm::radians(kAnglesDeg[rIdx]);
                    const glm::vec3 rayDir = glm::normalize(glm::angleAxis(angRad, sUp) * sFwd);
                    const float range = (rIdx == 2) ? ai.SensorRange : (ai.SensorRange * 0.78f);
                    HitResult hit = pw->RaycastIgnoring(rayOrigin, rayDir, range, entityID);
                    if (hit.Hit && hit.Distance < range && std::abs(hit.Normal.y) < 0.65f) {
                        const float closeness = 1.0f - (hit.Distance / range);
                        const float urgency = closeness * closeness;
                        if (rIdx == 2) {
                            obstacleSlowdown = std::min(obstacleSlowdown, glm::clamp(hit.Distance / (range * 0.7f), 0.25f, 1.0f));
                        } else {
                            // Whisker hit: push away from the blocked side
                            avoidanceSteer += kSteerWeights[rIdx] * urgency * ai.AvoidanceStrength;
                            if (rIdx < 2) leftThreat = std::max(leftThreat, urgency);
                            else rightThreat = std::max(rightThreat, urgency);
                        }
                    }
                }
                if (obstacleSlowdown < 0.85f && std::abs(avoidanceSteer) < 0.15f) {
                    // Center blocked: pick the clearer side (or pull back toward centerline)
                    avoidanceSteer += (leftThreat < rightThreat) ? -0.65f : 0.65f;
                }
            }

            // 6. Multi-Car Separation / Overtaking
            float desiredLane = ai.PreferredLaneOffset;
            const float maxSafeLane = std::max(1.0f, halfRoad - 4.2f);
            auto vehView = reg.view<VehicleComponent, TransformComponent>();
            for (auto other : vehView) {
                if (other == carEntity.GetHandle()) continue;
                const glm::vec3 toOther = vehView.get<TransformComponent>(other).Translation - carPos;
                const float fwdDist = glm::dot(toOther, sFwd);
                const float rightDist = glm::dot(toOther, sRight);
                if (fwdDist > 0.5f && fwdDist < 15.0f && std::abs(rightDist) < 3.4f) {
                    const float pushDir = (rightDist >= 0.0f) ? -1.0f : 1.0f;
                    desiredLane = glm::clamp(desiredLane + pushDir * 3.8f, -maxSafeLane, maxSafeLane);
                    if (fwdDist < 6.0f) {
                        obstacleSlowdown = std::min(obstacleSlowdown, 0.55f);
                    }
                }
            }
            // Pull back gently if car is near the curb edge
            if (std::abs(lateralError) > maxSafeLane) {
                desiredLane = 0.0f;
            }
            agentState.DynamicLaneOffset = glm::mix(agentState.DynamicLaneOffset, glm::clamp(desiredLane, -maxSafeLane, maxSafeLane), glm::clamp(dt * 3.0f, 0.0f, 1.0f));

            // 7. Curvature-Based Speed & Braking Horizon Solver
            float maxCurvAhead = 0.0f;
            const float brakingHorizon = glm::clamp(18.0f + std::max(0.0f, currentForwardSpeed) * 1.15f, 18.0f, 65.0f);
            for (float distAhead = 4.0f; distAhead <= brakingHorizon; distAhead += 4.5f) {
                const SplineSample ahead = SampleAtArcLength(spline, closest.ArcLength + distAhead);
                maxCurvAhead = std::max(maxCurvAhead, ahead.Curvature);
            }
            const float cornerSpeedLimit = (maxCurvAhead > 0.002f)
                ? std::sqrt(std::max(3.0f, ai.CorneringGripG) / maxCurvAhead)
                : ai.MaxCruiseSpeed;
            const float targetSpeed = std::min(ai.MaxCruiseSpeed, cornerSpeedLimit) * obstacleSlowdown;
            ai.CurrentTargetSpeed = targetSpeed;

            // 8. Speed-Adaptive Pure Pursuit Steering
            const float lookahead = glm::clamp(ai.LookaheadBase + std::max(0.0f, currentForwardSpeed) * ai.LookaheadSpeedGain, 7.0f, 32.0f);
            const SplineSample targetSample = SampleAtArcLength(spline, closest.ArcLength + lookahead);
            const glm::vec3 targetPos = targetSample.Position + targetSample.Right * agentState.DynamicLaneOffset;

            glm::vec3 toTarget = targetPos - carPos;
            toTarget.y = 0.0f;
            const float toTargetLen = glm::length(toTarget);
            glm::vec3 toTargetDir = (toTargetLen > 1e-4f) ? (toTarget / toTargetLen) : sFwd;

            glm::vec3 fwdXZ = glm::normalize(glm::vec3(sFwd.x, 0.0f, sFwd.z) + glm::vec3(0.0f, 0.0f, 1e-5f));
            glm::vec3 rightXZ = glm::normalize(glm::vec3(sRight.x, 0.0f, sRight.z) + glm::vec3(1e-5f, 0.0f, 0.0f));
            const float angleToTarget = std::atan2(glm::dot(toTargetDir, rightXZ), glm::dot(toTargetDir, fwdXZ));

            // Negative sign matches VehicleRigScript (+steer = -sRight, -steer = +sRight)
            const float purePursuitSteer = -glm::clamp(angleToTarget * 1.75f, -1.0f, 1.0f);
            out.Steer = glm::clamp(purePursuitSteer + avoidanceSteer, -1.0f, 1.0f);

            // 9. Longitudinal Speed Controller (Proportional Throttle / Braking)
            const float speedErr = targetSpeed - currentForwardSpeed;
            if (speedErr >= 0.0f) {
                out.Throttle = glm::clamp(0.35f + speedErr * 0.12f, 0.20f, 1.0f);
            } else if (speedErr < -2.0f) {
                out.Throttle = -glm::clamp((-speedErr - 1.5f) * ai.BrakeGain, 0.15f, 0.90f);
            } else {
                out.Throttle = 0.05f; // Gentle coast
            }

            return out;
        }

        static void ClearCache() {
            GetSplineCacheMap().clear();
            GetAgentStateMap().clear();
        }

    private:
        static std::unordered_map<uint32_t, CachedSpline>& GetSplineCacheMap() {
            static std::unordered_map<uint32_t, CachedSpline> s_Map;
            return s_Map;
        }
        static std::unordered_map<uint32_t, AgentRuntimeState>& GetAgentStateMap() {
            static std::unordered_map<uint32_t, AgentRuntimeState> s_Map;
            return s_Map;
        }
    };

} // namespace Engivix
