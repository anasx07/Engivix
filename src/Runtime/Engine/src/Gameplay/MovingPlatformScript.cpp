#include "Engivix/Gameplay/MovingPlatformScript.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    REGISTER_SCRIPT(MovingPlatformScript);

    MovingPlatformScript::MovingPlatformScript() {
        ReflectVec3("EndOffset", &EndOffset);
        ReflectFloat("Speed", &Speed, { Attribute::Range(0.1f, 50.0f), Attribute::Tooltip("Platform travel speed in m/s") });
        ReflectFloat("WaitTimeAtEnds", &WaitTimeAtEnds, { Attribute::Range(0.0f, 30.0f), Attribute::Tooltip("Pause duration at endpoints (s)") });
        ReflectBool("PingPong", &PingPong);
        ReflectBool("Active", &Active);
    }

    void MovingPlatformScript::OnCreate() {
        if (UseInitialEntityPosition && HasComponent<TransformComponent>()) {
            StartPosition = GetComponent<TransformComponent>().Translation;
        }
        Progress = std::clamp(Progress, 0.0f, 1.0f);
        MovingForward = true;
        WaitTimer = 0.0f;
        CurrentVelocity = glm::vec3(0.0f);
    }

    void MovingPlatformScript::OnUpdate(float deltaTime) {
        if (!std::isfinite(deltaTime) || deltaTime <= 0.0f || !HasComponent<TransformComponent>()) return;

        auto& tc = GetComponent<TransformComponent>();
        if (!Active) {
            CurrentVelocity = glm::vec3(0.0f);
            return;
        }

        float totalDist = glm::length(EndOffset);
        if (totalDist < 0.0001f || Speed <= 0.0001f) {
            CurrentVelocity = glm::vec3(0.0f);
            return;
        }

        if (WaitTimer > 0.0f) {
            WaitTimer = std::max(0.0f, WaitTimer - deltaTime);
            CurrentVelocity = glm::vec3(0.0f);
            return;
        }

        glm::vec3 prevPos = tc.Translation;
        float progressStep = (Speed * deltaTime) / totalDist;

        if (MovingForward) {
            Progress += progressStep;
            if (Progress >= 1.0f) {
                Progress = 1.0f;
                if (PingPong) {
                    MovingForward = false;
                    WaitTimer = WaitTimeAtEnds;
                } else {
                    Active = false;
                }
            }
        } else {
            Progress -= progressStep;
            if (Progress <= 0.0f) {
                Progress = 0.0f;
                if (PingPong) {
                    MovingForward = true;
                    WaitTimer = WaitTimeAtEnds;
                } else {
                    Active = false;
                }
            }
        }

        glm::vec3 nextPos = StartPosition + EndOffset * Progress;
        tc.Translation = nextPos;
        tc.IsWorldDirty = true;
        CurrentVelocity = (nextPos - prevPos) / deltaTime;
    }

}
