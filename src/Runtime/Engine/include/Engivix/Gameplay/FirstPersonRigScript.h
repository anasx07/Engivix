#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Core/KeyCodes.h"
#include <glm/glm.hpp>

namespace Engivix {

    class ENGIVIX_API FirstPersonRigScript : public ScriptableEntity {
    public:
        // --- Virtual Hooks for Blueprint & C++ Customization ---
        virtual void OnMovementUpdated(float deltaTime, const glm::vec3& velocity) {}
        virtual void OnJump() {}
        virtual void OnLanded() {}
        virtual void OnSprintStateChanged(bool isSprinting) {}
        virtual void OnCustomPhysicsMode(float deltaTime) {}
        virtual void OnFootstep(EPhysicalSurface surface, bool isRightFoot, const std::string& soundPath) {}

        // --- Lifecycle ---
        void OnCreate() override;
        void OnUpdate(float deltaTime) override;
        void OnDestroy() override;

        // --- Configurable Properties ---
        float WalkSpeed = 6.0f;
        float SprintSpeed = 11.0f;
        float JumpForce = 7.2f;
        float MouseSensitivity = 0.16f;
        float EyeHeight = 1.65f;
        float CameraPitch = 0.0f;
        float MinPitch = -85.0f;
        float MaxPitch = 85.0f;

        float BaseFOV = 72.0f;
        float SprintFOV = 84.0f;

        // --- Surface-Aware Footstep Audio ---
        bool EnableSurfaceFootsteps = true;
        float FootstepVolumeWalk = 0.55f;
        float FootstepVolumeSprint = 0.85f;
        float FootstepPitchVariation = 0.08f;
        float FootstepRayDistance = 1.0f;
        EPhysicalSurface CurrentGroundSurface = EPhysicalSurface::Default;
        std::string LastFootstepSound = "";

        void PlayFootstepAudio(bool isRightFoot = false);
        void PlayLandingAudio(float impactSpeed);

    private:
        Entity FindOrCacheCamera();
        void UpdateHeadBobAndFOV(float deltaTime, bool isMoving, bool isGrounded);
        void UpdateGAS(float deltaTime, bool isMoving, bool wantsSprint, bool isGrounded);

    private:
        Entity m_CameraEntity;
        bool m_WasGrounded = true;
        bool m_IsSprinting = false;
        bool m_CursorLocked = true;
        float m_HeadBobTimer = 0.0f;
        float m_LandingDip = 0.0f;
        bool m_BobStepTriggered = false;
        bool m_NextFootIsRight = false;
    };

}
