#pragma once
#include <glm/glm.hpp>
#include "Engivix/Scene/Components.h"
#include "Engivix/Core.h"

namespace Engivix::UI {

    enum class GizmoType { 
        None, 
        TranslateX, TranslateY, TranslateZ,
        TranslateXY, TranslateYZ, TranslateXZ,
        RotateX, RotateY, RotateZ,
        ScaleX, ScaleY, ScaleZ, ScaleGlobal 
    };

    enum class GizmoMode { Translate, Rotate, Scale };

    class ENG_EDITOR_CORE_API Gizmo {
    public:
        /**
         * Performs a hit test against the transformation gizmos using a ray from the camera.
         */
        static bool HitTest(const glm::vec3& rayOrigin, const glm::vec3& rayDir, const Engivix::TransformComponent& transform, GizmoMode mode, GizmoType& outType, bool isWorldSpace = false);

        /**
         * Renders the 3D gizmos for the given transform and mode.
         */
        static void Draw(const Engivix::TransformComponent& transform, GizmoMode mode, GizmoType hoveredType = GizmoType::None, bool isWorldSpace = false, float scaleFactor = 1.0f);

        /**
         * Performs a 2D hit test (fallback for 2D mode).
         */
        static bool HitTest2D(const glm::vec2& worldPos, const Engivix::TransformComponent& transform, GizmoType& outType);

        /**
         * Calculates 3D translation delta from 2D mouse movement, projecting the active 3D axis
         * onto screen space and respecting camera orientation and World/Local coordinate space.
         */
        static glm::vec3 CalculateTranslationDelta(
            const glm::vec2& mouseDelta,
            GizmoType activeGizmo,
            const Engivix::TransformComponent& transform,
            const glm::mat4& viewProj,
            const glm::vec4& viewportRect,
            bool isWorldSpace,
            bool fineSpeed = false,
            const glm::vec2* currentMousePos = nullptr
        );

        /**
         * Calculates scale delta from 2D mouse movement along the projected axis.
         */
        static glm::vec3 CalculateScaleDelta(
            const glm::vec2& mouseDelta,
            GizmoType activeGizmo,
            const Engivix::TransformComponent& transform,
            const glm::mat4& viewProj,
            const glm::vec4& viewportRect,
            bool isWorldSpace,
            bool fineSpeed = false
        );

        /**
         * Calculates rotation delta around the active rotation axis based on screen-space tangent movement.
         */
        static float CalculateRotationDelta(
            const glm::vec2& mouseDelta,
            const glm::vec2& mousePos,
            GizmoType activeGizmo,
            const Engivix::TransformComponent& transform,
            const glm::mat4& viewMatrix,
            const glm::mat4& viewProj,
            const glm::vec4& viewportRect,
            bool isWorldSpace,
            bool fineSpeed = false
        );
    };

}
