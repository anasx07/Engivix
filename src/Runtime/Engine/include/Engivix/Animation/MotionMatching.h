#pragma once

#include "Engivix/Core.h"
#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace Engivix {

    // Pose-Search Motion Matching (Frostbite FC26 / UE5 Pose Search standard).
    // Matches desired future trajectory + current foot/hip pose against a baked
    // feature database to select the smoothest animation clip & timestamp without
    // brittle hand-wired state-machine transitions.

    inline constexpr size_t kMotionTrajectorySamples = 3; // +0.2s, +0.4s, +0.6s

    struct ENGIVIX_API MotionPoseFeature {
        uint32_t ClipIndex = 0;
        float Timestamp = 0.0f;

        // Character-local 2D future trajectory (XZ plane).
        std::array<glm::vec2, kMotionTrajectorySamples> FuturePos{};
        std::array<glm::vec2, kMotionTrajectorySamples> FutureDir{};

        // Current pose matching features (character-local).
        glm::vec3 LeftFootPos{ 0.0f };
        glm::vec3 RightFootPos{ 0.0f };
        glm::vec3 LeftFootVel{ 0.0f };
        glm::vec3 RightFootVel{ 0.0f };
        glm::vec3 HipVel{ 0.0f };
    };

    struct ENGIVIX_API MotionMatchingWeights {
        float TrajectoryPosWeight = 1.5f;
        float TrajectoryDirWeight = 1.0f;
        float FootPosWeight = 0.8f;
        float FootVelWeight = 0.6f;
        float HipVelWeight = 1.0f;
        // Negative bias applied to the currently playing clip/neighbor window to prevent jitter.
        float SameClipBias = 0.15f;
        float SameClipTimeWindow = 0.20f;
    };

    struct ENGIVIX_API MotionMatchingQuery {
        std::array<glm::vec2, kMotionTrajectorySamples> FuturePos{};
        std::array<glm::vec2, kMotionTrajectorySamples> FutureDir{};
        glm::vec3 LeftFootPos{ 0.0f };
        glm::vec3 RightFootPos{ 0.0f };
        glm::vec3 LeftFootVel{ 0.0f };
        glm::vec3 RightFootVel{ 0.0f };
        glm::vec3 HipVel{ 0.0f };

        bool HasActivePose = false;
        uint32_t ActiveClipIndex = 0;
        float ActiveTime = 0.0f;
    };

    struct ENGIVIX_API MotionMatchResult {
        bool Valid = false;
        uint32_t ClipIndex = 0;
        float Timestamp = 0.0f;
        float Cost = 0.0f;
        bool ChangedClip = false;
    };

    class ENGIVIX_API MotionMatchingDatabase {
    public:
        void Clear() { m_Poses.clear(); }
        void Reserve(size_t count) { m_Poses.reserve(count); }
        void AddPose(const MotionPoseFeature& feature) { m_Poses.push_back(feature); }

        size_t GetPoseCount() const noexcept { return m_Poses.size(); }
        const std::vector<MotionPoseFeature>& GetPoses() const noexcept { return m_Poses; }

        // Builds a simple locomotion trajectory feature directly from a constant XZ velocity & facing.
        // Convenient for prototyping or populating databases from clip root-motion metadata.
        static MotionPoseFeature MakeLocomotionFeature(
            uint32_t clipIndex,
            float timestamp,
            const glm::vec2& localVelocityXZ,
            const glm::vec2& localFacingXZ
        );

        float ComputeCost(
            const MotionPoseFeature& candidate,
            const MotionMatchingQuery& query,
            const MotionMatchingWeights& weights
        ) const;

        MotionMatchResult QueryBestMatch(
            const MotionMatchingQuery& query,
            const MotionMatchingWeights& weights = {}
        ) const;

    private:
        std::vector<MotionPoseFeature> m_Poses;
    };

    // Stateful runtime controller that queries the database at SearchInterval Hz
    // (default 0.10s = 10 Hz, matching UE5 / Frostbite practice).
    class ENGIVIX_API MotionMatcher {
    public:
        float SearchInterval = 0.10f;
        float BlendDuration = 0.15f;
        MotionMatchingWeights Weights{};

        void Reset();
        MotionMatchResult Update(
            const MotionMatchingDatabase& db,
            const MotionMatchingQuery& query,
            float deltaTime
        );

        uint32_t GetActiveClipIndex() const noexcept { return m_ActiveClipIndex; }
        float GetActiveTime() const noexcept { return m_ActiveTime; }
        bool HasActivePose() const noexcept { return m_HasActivePose; }

    private:
        bool m_HasActivePose = false;
        uint32_t m_ActiveClipIndex = 0;
        float m_ActiveTime = 0.0f;
        float m_TimeSinceLastSearch = 0.0f;
    };

}
