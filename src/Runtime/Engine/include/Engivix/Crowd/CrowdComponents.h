#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ComponentReflection.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <cstdint>

namespace Engivix {

    // -------------------------------------------------------------------------
    // VelocityComponent: General-purpose kinematic/dynamic velocity & acceleration
    // -------------------------------------------------------------------------
    struct ENGIVIX_API VelocityComponent {
        glm::vec3 LinearVelocity = glm::vec3(0.0f);
        glm::vec3 Acceleration = glm::vec3(0.0f);
        float MaxSpeed = 10.0f;

        VelocityComponent() = default;
        VelocityComponent(const VelocityComponent&) = default;
        VelocityComponent(const glm::vec3& linearVelocity, float maxSpeed = 10.0f)
            : LinearVelocity(linearVelocity), MaxSpeed(maxSpeed) {}

        [[nodiscard]] float GetSpeed() const noexcept {
            return glm::length(LinearVelocity);
        }

        [[nodiscard]] float GetSpeedSq() const noexcept {
            return glm::dot(LinearVelocity, LinearVelocity);
        }

        [[nodiscard]] glm::vec2 GetVelocity2D(bool xz = true) const noexcept {
            return xz ? glm::vec2(LinearVelocity.x, LinearVelocity.z) : glm::vec2(LinearVelocity.x, LinearVelocity.y);
        }

        void SetVelocity2D(const glm::vec2& v2d, bool xz = true) noexcept {
            if (xz) {
                LinearVelocity.x = v2d.x;
                LinearVelocity.z = v2d.y;
            } else {
                LinearVelocity.x = v2d.x;
                LinearVelocity.y = v2d.y;
            }
        }

        ENG_COMPONENT(VelocityComponent, 1,
            Reflect::MakeField("LinearVelocity", &VelocityComponent::LinearVelocity),
            Reflect::MakeField("Acceleration", &VelocityComponent::Acceleration),
            Reflect::MakeField("MaxSpeed", &VelocityComponent::MaxSpeed)
        )
    };

    // -------------------------------------------------------------------------
    // CrowdAgentState: High-level state of a crowd agent in simulation
    // -------------------------------------------------------------------------
    enum class CrowdAgentState : uint8_t {
        Idle = 0,
        Moving = 1,
        Avoiding = 2,
        Arrived = 3,
        Stuck = 4
    };

    // -------------------------------------------------------------------------
    // CrowdPlaneMode: Simulation ground plane orientation
    // -------------------------------------------------------------------------
    enum class CrowdPlaneMode : uint8_t {
        XZ = 0, // Standard 3D game ground plane (Y is Up)
        XY = 1  // 2D top-down or side plane (Z is Up/Depth)
    };

    // -------------------------------------------------------------------------
    // CrowdAgentComponent: ORCA / RVO2 navigation & avoidance configuration
    // -------------------------------------------------------------------------
    struct ENGIVIX_API CrowdAgentComponent {
        glm::vec3 TargetPosition = glm::vec3(0.0f);
        glm::vec3 PreferredVelocity = glm::vec3(0.0f);

        float Radius = 0.5f;                    ///< Physical boundary radius in meters
        float MaxSpeed = 5.0f;                  ///< Maximum allowed navigation speed
        float TimeHorizon = 2.0f;               ///< Time horizon (tau) for reciprocal agent-agent avoidance
        float TimeHorizonObst = 1.0f;           ///< Time horizon for static obstacle avoidance
        float NeighborDistance = 6.0f;          ///< Maximum radius to search for neighboring crowd agents
        uint32_t MaxNeighbors = 15;             ///< Maximum number of neighbors considered in ORCA lines
        float AvoidanceWeight = 0.5f;           ///< Reciprocity factor (0.5 = 50/50 equal sharing, 1.0 = fully avoids, 0.0 = bulldozes)
        float StoppingDistance = 0.25f;         ///< Distance to TargetPosition considered arrived
        bool AutoCalculatePreferredVelocity = true; ///< If true, steers directly towards TargetPosition at MaxSpeed

        CrowdAgentState State = CrowdAgentState::Moving;
        bool Active = true;
        uint32_t AgentId = 0;                   ///< Fast internal lookup index

        CrowdAgentComponent() = default;
        CrowdAgentComponent(const CrowdAgentComponent&) = default;
        CrowdAgentComponent(const glm::vec3& target, float radius = 0.5f, float maxSpeed = 5.0f)
            : TargetPosition(target), Radius(radius), MaxSpeed(maxSpeed) {}

        ENG_COMPONENT(CrowdAgentComponent, 1,
            Reflect::MakeField("TargetPosition", &CrowdAgentComponent::TargetPosition),
            Reflect::MakeField("Radius", &CrowdAgentComponent::Radius),
            Reflect::MakeField("MaxSpeed", &CrowdAgentComponent::MaxSpeed),
            Reflect::MakeField("TimeHorizon", &CrowdAgentComponent::TimeHorizon),
            Reflect::MakeField("NeighborDistance", &CrowdAgentComponent::NeighborDistance),
            Reflect::MakeField("AvoidanceWeight", &CrowdAgentComponent::AvoidanceWeight),
            Reflect::MakeField("Active", &CrowdAgentComponent::Active)
        )
    };

}
