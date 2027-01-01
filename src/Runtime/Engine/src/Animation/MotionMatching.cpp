#include "Engivix/Animation/MotionMatching.h"
#include <cmath>
#include <limits>

namespace Engivix {

    namespace {
        inline float SqDist2(const glm::vec2& a, const glm::vec2& b) {
            const glm::vec2 d = a - b;
            return glm::dot(d, d);
        }

        inline float SqDist3(const glm::vec3& a, const glm::vec3& b) {
            const glm::vec3 d = a - b;
            return glm::dot(d, d);
        }
    }

    MotionPoseFeature MotionMatchingDatabase::MakeLocomotionFeature(
        uint32_t clipIndex,
        float timestamp,
        const glm::vec2& localVelocityXZ,
        const glm::vec2& localFacingXZ
    ) {
        MotionPoseFeature f{};
        f.ClipIndex = clipIndex;
        f.Timestamp = timestamp;
        constexpr float kSampleTimes[kMotionTrajectorySamples] = { 0.2f, 0.4f, 0.6f };
        const glm::vec2 normDir = glm::length(localFacingXZ) > 1e-4f
            ? glm::normalize(localFacingXZ)
            : glm::vec2(0.0f, 1.0f);

        for (size_t i = 0; i < kMotionTrajectorySamples; ++i) {
            f.FuturePos[i] = localVelocityXZ * kSampleTimes[i];
            f.FutureDir[i] = normDir;
        }
        f.HipVel = glm::vec3(localVelocityXZ.x, 0.0f, localVelocityXZ.y);
        return f;
    }

    float MotionMatchingDatabase::ComputeCost(
        const MotionPoseFeature& candidate,
        const MotionMatchingQuery& query,
        const MotionMatchingWeights& weights
    ) const {
        float cost = 0.0f;

        for (size_t i = 0; i < kMotionTrajectorySamples; ++i) {
            cost += weights.TrajectoryPosWeight * SqDist2(candidate.FuturePos[i], query.FuturePos[i]);
            cost += weights.TrajectoryDirWeight * SqDist2(candidate.FutureDir[i], query.FutureDir[i]);
        }

        cost += weights.FootPosWeight * (
            SqDist3(candidate.LeftFootPos, query.LeftFootPos) +
            SqDist3(candidate.RightFootPos, query.RightFootPos)
        );
        cost += weights.FootVelWeight * (
            SqDist3(candidate.LeftFootVel, query.LeftFootVel) +
            SqDist3(candidate.RightFootVel, query.RightFootVel)
        );
        cost += weights.HipVelWeight * SqDist3(candidate.HipVel, query.HipVel);

        // Continuing-pose hysteresis: slightly favor staying on the active clip near current time.
        if (query.HasActivePose &&
            candidate.ClipIndex == query.ActiveClipIndex &&
            std::fabs(candidate.Timestamp - query.ActiveTime) <= weights.SameClipTimeWindow) {
            cost -= weights.SameClipBias;
        }

        return cost;
    }

    MotionMatchResult MotionMatchingDatabase::QueryBestMatch(
        const MotionMatchingQuery& query,
        const MotionMatchingWeights& weights
    ) const {
        MotionMatchResult result{};
        if (m_Poses.empty()) {
            return result;
        }

        float bestCost = std::numeric_limits<float>::max();
        size_t bestIdx = 0;
        for (size_t i = 0; i < m_Poses.size(); ++i) {
            const float c = ComputeCost(m_Poses[i], query, weights);
            if (c < bestCost) {
                bestCost = c;
                bestIdx = i;
            }
        }

        const auto& best = m_Poses[bestIdx];
        result.Valid = true;
        result.ClipIndex = best.ClipIndex;
        result.Timestamp = best.Timestamp;
        result.Cost = bestCost;
        result.ChangedClip = !query.HasActivePose || (best.ClipIndex != query.ActiveClipIndex);
        return result;
    }

    void MotionMatcher::Reset() {
        m_HasActivePose = false;
        m_ActiveClipIndex = 0;
        m_ActiveTime = 0.0f;
        m_TimeSinceLastSearch = 0.0f;
    }

    MotionMatchResult MotionMatcher::Update(
        const MotionMatchingDatabase& db,
        const MotionMatchingQuery& query,
        float deltaTime
    ) {
        if (deltaTime > 0.0f) {
            m_ActiveTime += deltaTime;
            m_TimeSinceLastSearch += deltaTime;
        }

        MotionMatchResult result{};
        if (db.GetPoseCount() == 0) {
            return result;
        }

        if (!m_HasActivePose || m_TimeSinceLastSearch >= SearchInterval) {
            MotionMatchingQuery q = query;
            q.HasActivePose = m_HasActivePose;
            q.ActiveClipIndex = m_ActiveClipIndex;
            q.ActiveTime = m_ActiveTime;

            result = db.QueryBestMatch(q, Weights);
            if (result.Valid) {
                m_HasActivePose = true;
                m_ActiveClipIndex = result.ClipIndex;
                m_ActiveTime = result.Timestamp;
            }
            m_TimeSinceLastSearch = 0.0f;
        } else {
            result.Valid = true;
            result.ClipIndex = m_ActiveClipIndex;
            result.Timestamp = m_ActiveTime;
            result.ChangedClip = false;
        }
        return result;
    }

}
