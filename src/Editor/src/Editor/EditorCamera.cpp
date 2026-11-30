#include "EditorCamera.h"
#include "Engivix/Input.h"
#include "Engivix/Core/KeyCodes.h"
#include "Engivix/Application.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Physics/IPhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld.h"

namespace Engivix {

    EditorCamera::EditorCamera(float fov, float aspectRatio, float nearClip, float farClip)
        : m_FOV(fov), m_AspectRatio(aspectRatio), m_NearClip(nearClip), m_FarClip(farClip)
    {
        UpdateView();
        UpdateProjection();
    }

    void EditorCamera::Focus(const glm::vec3& focusPoint, float targetDistance)
    {
        m_IsTransitioning = true;
        m_StartFocalPoint = m_FocalPoint;
        m_TargetFocalPoint = focusPoint;
        m_StartDistance = m_Distance;
        m_TargetDistance = (targetDistance > 0.0f) ? targetDistance : m_Distance;
        m_TransitionTime = 0.0f;

        if (m_TargetDistance > m_FarClip) m_TargetDistance = 10.0f;
        if (m_TargetDistance < m_NearClip * 2.0f) m_TargetDistance = m_NearClip * 2.0f;
    }

    void EditorCamera::UpdateProjection()
    {
        // Guard against zero or degenerate viewport: glm::perspective asserts
        // aspect > 0, which fails when the widget hasn't completed its first
        // layout pass and delivers a 0×0 size.
        if (m_ViewportWidth < 1.0f || m_ViewportHeight < 1.0f) return;

        m_AspectRatio = m_ViewportWidth / m_ViewportHeight;
        m_Projection = glm::perspective(glm::radians(m_FOV), m_AspectRatio, m_NearClip, m_FarClip);
    }

    void EditorCamera::UpdateView()
    {
        m_Position = CalculatePosition();

        glm::quat orientation = GetOrientation();
        m_ViewMatrix = glm::translate(glm::mat4(1.0f), m_Position) * glm::toMat4(orientation);
        m_ViewMatrix = glm::inverse(m_ViewMatrix);
    }

    std::pair<float, float> EditorCamera::PanSpeed() const
    {
        float x = std::min(m_ViewportWidth / 1000.0f, 2.4f);
        float xFactor = 0.0366f * (x * x) - 0.1778f * x + 0.3021f;

        float y = std::min(m_ViewportHeight / 1000.0f, 2.4f);
        float yFactor = 0.0366f * (y * y) - 0.1778f * y + 0.3021f;

        // Scale panning speed dynamically based on focal distance:
        // very close -> super precise/slow, very far -> rapid and heavy
        float distanceFactor = m_Distance * 0.1f;
        distanceFactor = glm::clamp(distanceFactor, 0.05f, 10.0f);

        return { xFactor * distanceFactor, yFactor * distanceFactor };
    }

    float EditorCamera::RotationSpeed() const
    {
        return 0.8f;
    }

    float EditorCamera::ZoomSpeed() const
    {
        float distance = m_Distance * 0.2f;
        distance = std::max(distance, 0.0f);
        float speed = distance * distance;
        // Ensure a solid minimum speed so the zoom never locks up when extremely close
        speed = glm::clamp(speed, 0.5f, 100.0f);
        return speed;
    }

    void EditorCamera::OnUpdate(float ts, bool isViewportHovered, bool isGizmoDragging)
    {
        bool rightPressed = Input::IsMouseButtonPressed(KeyCode::RightMouseButton);
        bool middlePressed = Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton);
        bool altPressed = Input::IsKeyPressed(KeyCode::LeftAlt);
        bool leftPressed = Input::IsMouseButtonPressed(KeyCode::LeftMouseButton);

        bool wasDragging = m_RightMouseDragging || m_IsDragging;

        // Fly mode (RMB) only starts if initiated while hovering the viewport without Alt pressed and not dragging a gizmo
        bool isFlyModeRequest = rightPressed && !altPressed && !isGizmoDragging;
        if (isFlyModeRequest && !m_RightMouseDragging) {
            if (isViewportHovered) {
                m_RightMouseDragging = true;
                m_PreFlyMousePosition = Input::GetMousePosition();
                Input::SetCursorMode(CursorMode::Locked);
            }
        } else if (!rightPressed && m_RightMouseDragging) {
            m_RightMouseDragging = false;
            Input::SetCursorMode(CursorMode::Normal);
            if (Application::HasInstance()) {
                if (m_PreFlyMousePosition.x > 0.0f && m_PreFlyMousePosition.y > 0.0f) {
                    Application::Get().GetWindow().SetCursorPosition(m_PreFlyMousePosition);
                    auto& state = Application::Get().GetInputState();
                    state.MousePos = m_PreFlyMousePosition;
                    state.LastMousePos = m_PreFlyMousePosition;
                    state.MouseDelta = { 0.0f, 0.0f };
                }
            }
        }

        // Other camera drag gestures (MMB pan, Alt+LMB orbit, Alt+MMB pan, Alt+RMB zoom)
        bool otherDraggingPressed = middlePressed || (altPressed && (leftPressed || middlePressed || rightPressed));
        if (otherDraggingPressed && !m_IsDragging) {
            if (isViewportHovered) {
                m_IsDragging = true;
            }
        } else if (!otherDraggingPressed && m_IsDragging) {
            m_IsDragging = false;
        }

        bool isCameraDragging = m_RightMouseDragging || m_IsDragging;
        bool effectivelyHovered = isViewportHovered || isCameraDragging;

        if (isCameraDragging) {
            m_IsTransitioning = false; // Interrupted by intentional user camera navigation
        }

        if (m_IsTransitioning) {
            m_TransitionTime += ts;
            float t = glm::clamp(m_TransitionTime / m_TransitionDuration, 0.0f, 1.0f);
            float easeT = t * t * (3.0f - 2.0f * t); // Cubic ease-in-out (smoothstep)
            
            m_FocalPoint = glm::mix(m_StartFocalPoint, m_TargetFocalPoint, easeT);
            m_Distance = glm::mix(m_StartDistance, m_TargetDistance, easeT);
            UpdateView();
            
            if (t >= 1.0f) {
                m_IsTransitioning = false;
            }
        }

        // If not hovering and not actively dragging, do not process camera navigation
        if (!effectivelyHovered) {
            m_InitialMousePosition = Input::GetMousePosition();
            m_FirstUpdate = true;
            return;
        }

        // Reset mouse baseline whenever a new drag session begins
        if (!wasDragging && isCameraDragging) {
            m_InitialMousePosition = Input::GetMousePosition();
            m_FirstUpdate = true;
            return;
        }
        
        if (m_FirstUpdate) {
            m_InitialMousePosition = Input::GetMousePosition();
            m_FirstUpdate = false;
            return;
        }

        const glm::vec2& mouse{ Input::GetMouseX(), Input::GetMouseY() };
        glm::vec2 delta = (mouse - m_InitialMousePosition) * 0.003f;
        m_InitialMousePosition = mouse;

        bool is2D = Application::Get().GetEngineMode() == EngineMode::Mode2D;

        if (m_RightMouseDragging)
        {
            if (is2D) {
                if (std::abs(delta.x) > 1e-6f || std::abs(delta.y) > 1e-6f) {
                    MousePan(delta, ts);
                    UpdateView();
                }
            } else {
                // Fly Mode
                float speed = m_Speed;
                if (Input::IsKeyPressed(KeyCode::LeftShift)) speed *= 3.0f;

                glm::vec3 movement = {0.0f, 0.0f, 0.0f};
                if (Input::IsKeyPressed(KeyCode::W))
                    movement += GetForwardDirection() * speed * ts;
                if (Input::IsKeyPressed(KeyCode::S))
                    movement -= GetForwardDirection() * speed * ts;
                if (Input::IsKeyPressed(KeyCode::A))
                    movement -= GetRightDirection() * speed * ts;
                if (Input::IsKeyPressed(KeyCode::D))
                    movement += GetRightDirection() * speed * ts;
                if (Input::IsKeyPressed(KeyCode::Q))
                    movement += glm::vec3(0.0f, -1.0f, 0.0f) * speed * ts; // Q = Down (-Y)
                if (Input::IsKeyPressed(KeyCode::E))
                    movement += glm::vec3(0.0f, 1.0f, 0.0f) * speed * ts; // E = Up (+Y)

                bool hasMovement = (glm::length2(movement) > 1e-8f) || (std::abs(delta.x) > 1e-6f) || (std::abs(delta.y) > 1e-6f);
                if (hasMovement) {
                    glm::vec3 currentPosition = CalculatePosition();

                    m_Yaw -= delta.x * RotationSpeed();
                    m_Pitch -= delta.y * RotationSpeed();
                    m_Pitch = glm::clamp(m_Pitch, glm::radians(-89.0f), glm::radians(89.0f));

                    currentPosition += movement;
                    m_FocalPoint = currentPosition + GetForwardDirection() * m_Distance;
                    UpdateView();
                }
            }
        }
        else if (m_IsDragging && Input::IsKeyPressed(KeyCode::LeftAlt))
        {
            bool hasDelta = (std::abs(delta.x) > 1e-6f || std::abs(delta.y) > 1e-6f);
            if (Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton)) {
                if (hasDelta) { MousePan(delta, ts); UpdateView(); }
            }
            else if (Input::IsMouseButtonPressed(KeyCode::LeftMouseButton)) {
                if (hasDelta) {
                    if (!is2D) MouseRotate(delta);
                    else MousePan(delta, ts);
                    UpdateView();
                }
            }
            else if (Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) {
                if (std::abs(delta.y) > 1e-6f) {
                    MouseZoom(delta.y, ts);
                    UpdateView();
                }
            }
        }
        else if (m_IsDragging && Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton))
        {
            if (std::abs(delta.x) > 1e-6f || std::abs(delta.y) > 1e-6f) {
                MousePan(delta, ts);
                UpdateView();
            }
        }
    }

    void EditorCamera::MousePan(const glm::vec2& delta, float ts)
    {
        auto [xSpeed, ySpeed] = PanSpeed();
        m_FocalPoint += -GetRightDirection() * delta.x * xSpeed * m_Distance * ts;
        m_FocalPoint += GetUpDirection() * delta.y * ySpeed * m_Distance * ts;
    }

    void EditorCamera::MouseRotate(const glm::vec2& delta)
    {
        m_Yaw -= delta.x * RotationSpeed();
        m_Pitch -= delta.y * RotationSpeed();
        m_Pitch = glm::clamp(m_Pitch, glm::radians(-89.0f), glm::radians(89.0f));
    }

    void EditorCamera::MouseZoom(float delta, float ts)
    {
        m_Distance -= delta * ZoomSpeed() * ts;
        if (m_Distance < 1.0f)
        {
            m_FocalPoint += GetForwardDirection();
            m_Distance = 1.0f;
        }
    }

    glm::vec3 EditorCamera::GetUpDirection() const
    {
        return glm::rotate(GetOrientation(), glm::vec3(0.0f, 1.0f, 0.0f));
    }

    glm::vec3 EditorCamera::GetRightDirection() const
    {
        return glm::rotate(GetOrientation(), glm::vec3(1.0f, 0.0f, 0.0f));
    }

    glm::vec3 EditorCamera::GetForwardDirection() const
    {
        return glm::rotate(GetOrientation(), glm::vec3(0.0f, 0.0f, -1.0f));
    }

    glm::vec3 EditorCamera::CalculatePosition() const
    {
        glm::vec3 dir = -GetForwardDirection();
        float dist = m_Distance;

        if (m_EnablePhysicsCollision && !m_RightMouseDragging) {
            // Perform camera collision clipping check against the active physics world
            auto scene = Application::Get().GetActiveScene();
            if (scene) {
                auto physics = scene->GetPhysicsWorld();
                if (physics && physics->Is3DEnabled()) {
                    HitResult hit = physics->Raycast(m_FocalPoint, glm::normalize(dir), dist);
                    if (hit.Hit) {
                        // Position the camera slightly in front of the collision contact point (e.g. 0.2 units away)
                        dist = glm::max(hit.Distance - 0.2f, 0.2f);
                    }
                }
            }
        }

        return m_FocalPoint + dir * dist;
    }

    glm::quat EditorCamera::GetOrientation() const
    {
        // Y-Up orientation: Yaw around world Y, then Pitch around local X
        return glm::angleAxis(m_Yaw, glm::vec3(0.0f, 1.0f, 0.0f)) *
               glm::angleAxis(m_Pitch, glm::vec3(1.0f, 0.0f, 0.0f));
    }

}