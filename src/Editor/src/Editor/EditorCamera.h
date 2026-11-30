#pragma once
#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>

namespace Engivix {

    class ENG_EDITOR_CORE_API EditorCamera
    {
    public:
        EditorCamera() { UpdateView(); UpdateProjection(); }
        EditorCamera(float fov, float aspectRatio, float nearClip, float farClip);

        void OnUpdate(float ts, bool isViewportHovered, bool isGizmoDragging = false);
        bool IsRightMouseDragging() const { return m_RightMouseDragging; }

        void Focus(const glm::vec3& focusPoint, float targetDistance = -1.0f);

        float GetFOV() const { return m_FOV; }
        float GetAspectRatio() const { return m_AspectRatio; }
        float GetNearClip() const { return m_NearClip; }
        float GetFarClip() const { return m_FarClip; }

        inline float GetDistance() const { return m_Distance; }
        inline void SetDistance(float distance) { m_Distance = distance; UpdateView(); }

        inline void SetViewportSize(float width, float height) {
            if (m_ViewportWidth == width && m_ViewportHeight == height) return;
            m_ViewportWidth = width;
            m_ViewportHeight = height;
            UpdateProjection();
        }

        const glm::mat4& GetViewMatrix() const { return m_ViewMatrix; }
        glm::mat4 GetViewProjection() const { return m_Projection * m_ViewMatrix; }
        const glm::mat4& GetProjection() const { return m_Projection; }

        glm::vec3 GetUpDirection() const;
        glm::vec3 GetRightDirection() const;
        glm::vec3 GetForwardDirection() const;
        const glm::vec3& GetPosition() const { return m_Position; }
        glm::quat GetOrientation() const;

        float GetPitch() const { return m_Pitch; }
        float GetYaw() const { return m_Yaw; }
        void SetPitch(float pitch) { m_Pitch = pitch; UpdateView(); }
        void SetYaw(float yaw) { m_Yaw = yaw; UpdateView(); }

        const glm::vec3& GetFocalPoint() const { return m_FocalPoint; }
        void SetFocalPoint(const glm::vec3& focalPoint) { m_FocalPoint = focalPoint; UpdateView(); }
        void MouseZoom(float delta, float ts = 1.0f);

        float GetSpeed() const { return m_Speed; }
        void SetSpeed(float speed) { m_Speed = speed; }
        void SetEnablePhysicsCollision(bool enable) { m_EnablePhysicsCollision = enable; UpdateView(); }
        bool IsPhysicsCollisionEnabled() const { return m_EnablePhysicsCollision; }
        void CycleSpeed() {
            if (m_Speed < 4.0f) m_Speed = 5.0f;
            else if (m_Speed < 8.0f) m_Speed = 10.0f;
            else if (m_Speed < 18.0f) m_Speed = 20.0f;
            else if (m_Speed < 35.0f) m_Speed = 40.0f;
            else m_Speed = 2.5f;
        }

    private:
        void UpdateProjection();
        void UpdateView();

        void MousePan(const glm::vec2& delta, float ts);
        void MouseRotate(const glm::vec2& delta);

        glm::vec3 CalculatePosition() const;

        std::pair<float, float> PanSpeed() const;
        float RotationSpeed() const;
        float ZoomSpeed() const;

    private:
        float m_FOV = 45.0f, m_AspectRatio = 1.778f, m_NearClip = 0.1f, m_FarClip = 1000.0f;

        glm::mat4 m_ViewMatrix = glm::mat4(1.0f);
        glm::mat4 m_Projection = glm::mat4(1.0f);

        glm::vec3 m_Position = { 0.0f, 0.0f, 0.0f };
        glm::vec3 m_FocalPoint = { 0.0f, 0.0f, 0.0f };

        glm::vec2 m_InitialMousePosition = { 0.0f, 0.0f };
        glm::vec2 m_PreFlyMousePosition = { 0.0f, 0.0f };

        float m_Distance = 10.0f;
        float m_Speed = 10.0f;
        float m_Pitch = -0.523f, m_Yaw = -0.785f; // ~30 degrees down, 45 degrees right

        float m_ViewportWidth = 1280, m_ViewportHeight = 720;
        
        bool m_FirstUpdate = true;
        bool m_RightMouseDragging = false;
        bool m_IsDragging = false;
        bool m_EnablePhysicsCollision = false;

        // Smooth Focus Transition
        bool m_IsTransitioning = false;
        glm::vec3 m_StartFocalPoint = {0.0f, 0.0f, 0.0f};
        glm::vec3 m_TargetFocalPoint = {0.0f, 0.0f, 0.0f};
        float m_StartDistance = 10.0f;
        float m_TargetDistance = 10.0f;
        float m_TransitionDuration = 0.2f;
        float m_TransitionTime = 0.0f;
    };

}
