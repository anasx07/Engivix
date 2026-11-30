#pragma once

#include "Engivix/Core.h"
#include "Engivix/Crowd/SpatialHashGrid.h"
#include <glm/glm.hpp>
#include <vector>
#include <cstdint>

namespace Engivix {

    // -------------------------------------------------------------------------
    // ORCALine: Directed 2D constraint line in velocity space
    // Valid permissible half-plane is on the left: det(direction, v - point) >= 0
    // -------------------------------------------------------------------------
    struct ORCALine {
        glm::vec2 point = glm::vec2(0.0f);
        glm::vec2 direction = glm::vec2(0.0f);
    };

    // -------------------------------------------------------------------------
    // ORCASolver: Optimal Reciprocal Collision Avoidance (ORCA / RVO2)
    // -------------------------------------------------------------------------
    class ENGIVIX_API ORCASolver {
    public:
        static constexpr float RVO_EPSILON = 0.00001f;

        /// Computes the reciprocal ORCA line constraint for a pair of agents
        static bool ComputeORCALine(
            const glm::vec2& agentPos,
            const glm::vec2& agentVel,
            float agentRadius,
            const glm::vec2& neighborPos,
            const glm::vec2& neighborVel,
            float neighborRadius,
            float timeHorizon,
            float timeStep,
            float avoidanceWeight,
            ORCALine& outLine
        );

        /// 1D Linear Program along a single line constraint
        static bool SolveLinearProgram1D(
            const std::vector<ORCALine>& lines,
            size_t lineNo,
            float radius,
            const glm::vec2& optVelocity,
            bool directionOpt,
            glm::vec2& result
        );

        /// 2D Linear Program over all line constraints within maximum speed circle
        /// Returns lines.size() on success, or index of the first failing line
        static size_t SolveLinearProgram2D(
            const std::vector<ORCALine>& lines,
            float radius,
            const glm::vec2& optVelocity,
            bool directionOpt,
            glm::vec2& result
        );

        /// 3D Linear Program relaxation fallback for mutually infeasible dense bottlenecks
        static void SolveLinearProgram3D(
            const std::vector<ORCALine>& lines,
            size_t numObstLines,
            size_t beginLine,
            float radius,
            glm::vec2& result
        );

        /// High-level single agent velocity computation given neighbor array
        static glm::vec2 ComputeNewVelocity(
            const glm::vec2& pos,
            const glm::vec2& vel,
            float radius,
            float maxSpeed,
            const glm::vec2& prefVel,
            float timeHorizon,
            float timeStep,
            float avoidanceWeight,
            const CrowdNeighbor* neighbors,
            uint32_t neighborCount
        );

    private:
        [[nodiscard]] static inline float Det(const glm::vec2& a, const glm::vec2& b) noexcept {
            return a.x * b.y - a.y * b.x;
        }

        [[nodiscard]] static inline float Sqr(float a) noexcept {
            return a * a;
        }

        [[nodiscard]] static inline float AbsSq(const glm::vec2& a) noexcept {
            return glm::dot(a, a);
        }

        [[nodiscard]] static inline glm::vec2 NormalizeSafe(const glm::vec2& a) noexcept {
            float len = glm::length(a);
            return (len > RVO_EPSILON) ? (a / len) : glm::vec2(0.0f);
        }
    };

}
