#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scene/Components.h"
#include <glm/glm.hpp>

namespace Engivix {

    /// Reusable Kinematic Moving Platform / Elevator controller.
    /// Drives TransformComponent smoothly between StartPosition and (StartPosition + EndOffset)
    /// so PhysicsWorld3D::MoveKinematic transfers physical momentum to players and dynamic crates.
    class ENGIVIX_API MovingPlatformScript : public ScriptableEntity {
    public:
        glm::vec3 StartPosition = { 0.0f, 0.0f, 0.0f };
        glm::vec3 EndOffset = { 0.0f, 3.0f, 0.0f };
        float Speed = 2.0f;            ///< Linear travel speed (m/s)
        float WaitTimeAtEnds = 1.0f;   ///< Pause duration at each endpoint (seconds)
        bool PingPong = true;          ///< Shuttle back and forth automatically
        bool Active = true;
        bool UseInitialEntityPosition = true;

        // Runtime State
        glm::vec3 CurrentVelocity = { 0.0f, 0.0f, 0.0f };
        float Progress = 0.0f;         ///< Normalized [0.0, 1.0] path progress
        bool MovingForward = true;
        float WaitTimer = 0.0f;

        MovingPlatformScript();
        void OnCreate() override;
        void OnUpdate(float deltaTime) override;
    };

}
