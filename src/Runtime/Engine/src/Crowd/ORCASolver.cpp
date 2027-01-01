#include "Engivix/Crowd/ORCASolver.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    bool ORCASolver::ComputeORCALine(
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
    ) {
        const glm::vec2 relPos = neighborPos - agentPos;
        const glm::vec2 relVel = agentVel - neighborVel;
        const float combinedRadius = agentRadius + neighborRadius;
        const float combinedRadiusSq = Sqr(combinedRadius);
        const float distSq = AbsSq(relPos);

        glm::vec2 u(0.0f);

        if (distSq > combinedRadiusSq) {
            // No current collision -> project onto truncated velocity obstacle cone
            const float invTimeHorizon = 1.0f / std::max(0.001f, timeHorizon);
            const glm::vec2 w = relVel - invTimeHorizon * relPos;
            const float wLengthSq = AbsSq(w);
            const float dotProduct1 = glm::dot(w, relPos);

            if (dotProduct1 < 0.0f && Sqr(dotProduct1) > combinedRadiusSq * wLengthSq) {
                // Project on cutoff circle
                const float wLength = std::sqrt(wLengthSq);
                if (wLength < RVO_EPSILON) {
                    return false;
                }
                const glm::vec2 unitW = w / wLength;
                outLine.direction = glm::vec2(unitW.y, -unitW.x);
                u = (combinedRadius * invTimeHorizon - wLength) * unitW;
            } else {
                // Project on cone legs
                const float leg = std::sqrt(std::max(0.0f, distSq - combinedRadiusSq));

                if (Det(relPos, w) > 0.0f) {
                    // Left leg
                    outLine.direction = glm::vec2(
                        relPos.x * leg - relPos.y * combinedRadius,
                        relPos.x * combinedRadius + relPos.y * leg
                    ) / distSq;
                } else {
                    // Right leg
                    outLine.direction = -glm::vec2(
                        relPos.x * leg + relPos.y * combinedRadius,
                        -relPos.x * combinedRadius + relPos.y * leg
                    ) / distSq;
                }

                const float dotProduct2 = glm::dot(relVel, outLine.direction);
                u = dotProduct2 * outLine.direction - relVel;
            }
        } else {
            // Collision / penetration -> separate within timeStep
            const float invTimeStep = 1.0f / std::max(0.001f, timeStep);
            const glm::vec2 w = relVel - invTimeStep * relPos;
            const float wLength = glm::length(w);

            if (wLength > RVO_EPSILON) {
                const glm::vec2 unitW = w / wLength;
                outLine.direction = glm::vec2(unitW.y, -unitW.x);
                u = (combinedRadius * invTimeStep - wLength) * unitW;
            } else {
                outLine.direction = glm::vec2(0.0f, 1.0f);
                u = glm::vec2(0.0f);
            }
        }

        outLine.point = agentVel + avoidanceWeight * u;
        return true;
    }

    bool ORCASolver::SolveLinearProgram1D(
        const std::vector<ORCALine>& lines,
        size_t lineNo,
        float radius,
        const glm::vec2& optVelocity,
        bool directionOpt,
        glm::vec2& result
    ) {
        const float dotProduct = glm::dot(lines[lineNo].point, lines[lineNo].direction);
        const float discriminant = Sqr(dotProduct) + Sqr(radius) - AbsSq(lines[lineNo].point);

        if (discriminant < 0.0f) {
            // Speed circle and linear constraint line do not intersect
            return false;
        }

        const float sqrtDiscriminant = std::sqrt(discriminant);
        float tLeft = -dotProduct - sqrtDiscriminant;
        float tRight = -dotProduct + sqrtDiscriminant;

        for (size_t i = 0; i < lineNo; ++i) {
            const float denominator = Det(lines[lineNo].direction, lines[i].direction);
            const float numerator = Det(lines[i].direction, lines[lineNo].point - lines[i].point);

            if (std::abs(denominator) <= RVO_EPSILON) {
                // Lines are (almost) parallel
                if (numerator < 0.0f) {
                    return false;
                }
                continue;
            }

            const float t = numerator / denominator;

            if (denominator >= 0.0f) {
                // Line i bounds line lineNo on the right
                tRight = std::min(tRight, t);
            } else {
                // Line i bounds line lineNo on the left
                tLeft = std::max(tLeft, t);
            }

            if (tLeft > tRight) {
                return false;
            }
        }

        if (directionOpt) {
            // Optimize direction
            if (glm::dot(optVelocity, lines[lineNo].direction) > 0.0f) {
                result = lines[lineNo].point + tRight * lines[lineNo].direction;
            } else {
                result = lines[lineNo].point + tLeft * lines[lineNo].direction;
            }
        } else {
            // Optimize closest point to optVelocity
            const float t = glm::dot(lines[lineNo].direction, optVelocity - lines[lineNo].point);

            if (t < tLeft) {
                result = lines[lineNo].point + tLeft * lines[lineNo].direction;
            } else if (t > tRight) {
                result = lines[lineNo].point + tRight * lines[lineNo].direction;
            } else {
                result = lines[lineNo].point + t * lines[lineNo].direction;
            }
        }

        return true;
    }

    size_t ORCASolver::SolveLinearProgram2D(
        const std::vector<ORCALine>& lines,
        float radius,
        const glm::vec2& optVelocity,
        bool directionOpt,
        glm::vec2& result
    ) {
        if (directionOpt) {
            result = optVelocity * radius;
        } else if (AbsSq(optVelocity) > Sqr(radius)) {
            result = NormalizeSafe(optVelocity) * radius;
        } else {
            result = optVelocity;
        }

        for (size_t i = 0; i < lines.size(); ++i) {
            if (Det(lines[i].direction, lines[i].point - result) > 0.0f) {
                // Result violates constraint i -> compute new optimal candidate
                const glm::vec2 tempResult = result;

                if (!SolveLinearProgram1D(lines, i, radius, optVelocity, directionOpt, result)) {
                    result = tempResult;
                    return i;
                }
            }
        }

        return lines.size();
    }

    void ORCASolver::SolveLinearProgram3D(
        const std::vector<ORCALine>& lines,
        size_t numObstLines,
        size_t beginLine,
        float radius,
        glm::vec2& result
    ) {
        float distance = 0.0f;
        thread_local std::vector<ORCALine> projLines;

        for (size_t i = beginLine; i < lines.size(); ++i) {
            if (Det(lines[i].direction, lines[i].point - result) > distance) {
                // Result violates line i -> relax all non-obstacle lines
                projLines.assign(lines.begin(), lines.begin() + static_cast<ptrdiff_t>(numObstLines));

                for (size_t j = numObstLines; j < i; ++j) {
                    ORCALine line;
                    float determinant = Det(lines[i].direction, lines[j].direction);

                    if (std::abs(determinant) <= RVO_EPSILON) {
                        // Lines are parallel
                        if (glm::dot(lines[i].direction, lines[j].direction) > 0.0f) {
                            // Same direction -> skip
                            continue;
                        } else {
                            // Opposite direction -> average points
                            line.point = 0.5f * (lines[i].point + lines[j].point);
                        }
                    } else {
                        line.point = lines[i].point + (Det(lines[j].direction, lines[i].point - lines[j].point) / determinant) * lines[i].direction;
                    }

                    line.direction = NormalizeSafe(lines[j].direction - lines[i].direction);
                    projLines.push_back(line);
                }

                const glm::vec2 tempResult = result;
                const glm::vec2 optDir(-lines[i].direction.y, lines[i].direction.x);

                if (SolveLinearProgram2D(projLines, radius, optDir, true, result) < projLines.size()) {
                    result = tempResult;
                }

                distance = Det(lines[i].direction, lines[i].point - result);
            }
        }
    }

    glm::vec2 ORCASolver::ComputeNewVelocity(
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
    ) {
        thread_local std::vector<ORCALine> orcaLines;
        orcaLines.clear();
        if (orcaLines.capacity() < neighborCount) {
            orcaLines.reserve(neighborCount);
        }

        for (uint32_t k = 0; k < neighborCount; ++k) {
            ORCALine line;
            if (ComputeORCALine(pos, vel, radius, neighbors[k].Position, neighbors[k].Velocity, neighbors[k].Radius, timeHorizon, timeStep, avoidanceWeight, line)) {
                orcaLines.push_back(line);
            }
        }

        glm::vec2 newVel(0.0f);
        size_t lineFail = SolveLinearProgram2D(orcaLines, maxSpeed, prefVel, false, newVel);

        if (lineFail < orcaLines.size()) {
            // LP2 failed due to infeasible mutual constraints -> relax in LP3
            SolveLinearProgram3D(orcaLines, 0, lineFail, maxSpeed, newVel);
        }

        return newVel;
    }

}
