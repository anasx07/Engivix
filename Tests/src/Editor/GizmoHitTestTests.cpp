#include <gtest/gtest.h>
#include "Editor/LevelViewport/Gizmo/Gizmo.h"
#include "Editor/EditorCamera.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>

namespace Engivix {

    TEST(GizmoHitTestTests, UnrotatedGizmoTranslateAxesAndPlanes) {
        TransformComponent transform;
        transform.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        transform.Rotation = glm::vec3(0.0f, 0.0f, 0.0f);

        // Distance = 5.0f -> scaleFactor = std::max(0.05f, 5.0f * 0.12f) = 0.6f
        const float dist = 5.0f;
        const float scaleFactor = dist * 0.12f;

        // 1. Hit +X handle (TranslateX)
        {
            glm::vec3 rayOrigin(0.5f * scaleFactor, 0.0f, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::TranslateX);
        }

        // 2. Hit +Y handle (TranslateY)
        {
            glm::vec3 rayOrigin(0.0f, 0.5f * scaleFactor, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::TranslateY);
        }

        // 3. Hit +Z handle (TranslateZ) - camera looking from side (+X looking towards origin)
        {
            glm::vec3 rayOrigin(dist, 0.0f, 0.5f * scaleFactor);
            glm::vec3 rayDir(-1.0f, 0.0f, 0.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::TranslateZ);
        }

        // 4. Hit XY Plane handle
        {
            glm::vec3 rayOrigin(0.22f * scaleFactor, 0.22f * scaleFactor, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::TranslateXY);
        }
    }

    TEST(GizmoHitTestTests, RotatedGizmoLocalCoordinateRayTransformation) {
        TransformComponent transform;
        transform.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        // Rotate 45 degrees around Z axis
        transform.Rotation = glm::vec3(0.0f, 0.0f, glm::radians(45.0f));

        const float dist = 5.0f;
        const float scaleFactor = dist * 0.12f;

        // In local space, TranslateX handle is along local +X at distance d = 0.5f * scaleFactor.
        // In world space, rotated 45 degrees around Z, it is located at:
        // worldX = d * cos(45°), worldY = d * sin(45°), worldZ = 0
        const float cos45 = std::cos(glm::radians(45.0f));
        const float sin45 = std::sin(glm::radians(45.0f));
        const float d = 0.5f * scaleFactor;

        glm::vec3 rotatedHandleWorldPos(d * cos45, d * sin45, 0.0f);

        // 1. Ray aiming directly at the rotated local-space X handle
        {
            glm::vec3 rayOrigin(rotatedHandleWorldPos.x, rotatedHandleWorldPos.y, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::TranslateX);
        }

        // 2. Ray aiming at unrotated world +X position should NOT hit TranslateX in local space mode
        {
            glm::vec3 rayOrigin(d, 0.0f, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_NE(hitType, UI::GizmoType::TranslateX);
        }

        // 3. Rotated TranslateXY plane handle:
        // Local offset: (0.22, 0.22, 0.0) * scaleFactor
        // Rotated by 45° around Z:
        // worldX = (0.22 * cos45 - 0.22 * sin45) * scaleFactor = 0.0f
        // worldY = (0.22 * sin45 + 0.22 * cos45) * scaleFactor = 0.22 * sqrt(2) * scaleFactor
        const float planeWorldY = (0.22f * sin45 + 0.22f * cos45) * scaleFactor;
        {
            glm::vec3 rayOrigin(0.0f, planeWorldY, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::TranslateXY);
        }
    }

    TEST(GizmoHitTestTests, RotatedGizmo90DegreesAroundY) {
        TransformComponent transform;
        transform.Translation = glm::vec3(10.0f, 5.0f, -2.0f); // Non-zero translation
        // Rotate 90 degrees around Y: local +X becomes world -Z, local +Z becomes world +X
        transform.Rotation = glm::vec3(0.0f, glm::radians(90.0f), 0.0f);

        const float dist = 6.0f;
        const float scaleFactor = dist * 0.12f;
        const float handleDist = 0.5f * scaleFactor;

        // Local +Z points along world +X.
        // World pos = origin + (handleDist, 0, 0)
        glm::vec3 targetWorldPos = transform.Translation + glm::vec3(handleDist, 0.0f, 0.0f);
        glm::vec3 rayOrigin = targetWorldPos + glm::vec3(0.0f, 0.0f, dist);
        glm::vec3 rayDir(0.0f, 0.0f, -1.0f);

        UI::GizmoType hitType = UI::GizmoType::None;
        bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, false);
        EXPECT_TRUE(hit);
        EXPECT_EQ(hitType, UI::GizmoType::TranslateZ);

        // Local +X points along world -Z.
        // World pos = origin + (0, 0, -handleDist)
        glm::vec3 targetXPos = transform.Translation + glm::vec3(0.0f, 0.0f, -handleDist);
        glm::vec3 rayOriginX = targetXPos + glm::vec3(dist, 0.0f, 0.0f);
        glm::vec3 rayDirX(-1.0f, 0.0f, 0.0f);

        UI::GizmoType hitTypeX = UI::GizmoType::None;
        bool hitX = UI::Gizmo::HitTest(rayOriginX, rayDirX, transform, UI::GizmoMode::Translate, hitTypeX, false);
        EXPECT_TRUE(hitX);
        EXPECT_EQ(hitTypeX, UI::GizmoType::TranslateX);
    }

    TEST(GizmoHitTestTests, WorldSpaceOverrideIgnoresEntityRotation) {
        TransformComponent transform;
        transform.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        // Entity rotated 45 degrees around Z
        transform.Rotation = glm::vec3(0.0f, 0.0f, glm::radians(45.0f));

        const float dist = 5.0f;
        const float scaleFactor = dist * 0.12f;
        const float d = 0.5f * scaleFactor;

        // In world-space mode (isWorldSpace = true), handles stay aligned with world axes.
        // Aiming at world +X should hit TranslateX!
        glm::vec3 rayOrigin(d, 0.0f, dist);
        glm::vec3 rayDir(0.0f, 0.0f, -1.0f);

        UI::GizmoType hitType = UI::GizmoType::None;
        bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Translate, hitType, /*isWorldSpace=*/true);
        EXPECT_TRUE(hit);
        EXPECT_EQ(hitType, UI::GizmoType::TranslateX);
    }

    TEST(GizmoHitTestTests, RotatedGizmoScaleAndRotateModes) {
        TransformComponent transform;
        transform.Translation = glm::vec3(2.0f, 3.0f, 4.0f);
        transform.Rotation = glm::vec3(0.0f, 0.0f, glm::radians(90.0f)); // Local +X is world +Y

        const float dist = 5.0f;
        const float scaleFactor = dist * 0.12f;

        // 1. Scale Mode: Center global scale box
        // A ray from negative Z travels toward the origin and hits the central box
        // without hitting the positive +Z axis handle first.
        {
            glm::vec3 rayOrigin = transform.Translation - glm::vec3(0.0f, 0.0f, dist);
            glm::vec3 rayDir(0.0f, 0.0f, 1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Scale, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::ScaleGlobal);
        }

        // 2. Scale Mode: ScaleX along local +X (which is world +Y)
        {
            const float d = 0.5f * scaleFactor;
            glm::vec3 rayOrigin = transform.Translation + glm::vec3(0.0f, d, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Scale, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::ScaleX);
        }

        // 3. Rotate Mode: RotateZ ring is in local XY plane
        // Pick an angle on the ring at 45 degrees (i = 4 of 32 hit points)
        // so it does not coincide with the RotateY ring at (radius, 0, 0).
        {
            const float radius = 0.75f * scaleFactor;
            const float angle = glm::radians(45.0f);
            // Local coordinate on RotateZ ring
            glm::vec3 localPt(radius * std::cos(angle), radius * std::sin(angle), 0.0f);
            // Rotate localPt by transform.Rotation (90 deg around Z):
            // (x', y', z') = (-y, x, 0)
            glm::vec3 worldOffset(-localPt.y, localPt.x, 0.0f);
            glm::vec3 rayOrigin = transform.Translation + worldOffset + glm::vec3(0.0f, 0.0f, dist);
            glm::vec3 rayDir(0.0f, 0.0f, -1.0f);
            UI::GizmoType hitType = UI::GizmoType::None;

            bool hit = UI::Gizmo::HitTest(rayOrigin, rayDir, transform, UI::GizmoMode::Rotate, hitType, false);
            EXPECT_TRUE(hit);
            EXPECT_EQ(hitType, UI::GizmoType::RotateZ);
        }
    }

    TEST(GizmoHitTestTests, CameraRotation180MaintainsDraggingDirection) {
        TransformComponent transform;
        transform.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        transform.Rotation = glm::vec3(0.0f, 0.0f, 0.0f);

        glm::vec4 viewportRect(0.0f, 0.0f, 1280.0f, 720.0f);
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1280.0f / 720.0f, 0.1f, 100.0f);

        // Camera in front (+Z looking towards origin 0,0,0)
        glm::mat4 viewFront = glm::lookAt(glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 vpFront = proj * viewFront;

        // Camera rotated 180 degrees behind (-Z looking towards origin 0,0,0)
        glm::mat4 viewBack = glm::lookAt(glm::vec3(0.0f, 0.0f, -10.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 vpBack = proj * viewBack;

        // 1. From front: moving mouse to the right (+X in screen space) moves object in world +X
        glm::vec2 mouseDeltaRight(50.0f, 0.0f);
        glm::vec3 deltaFront = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaRight, UI::GizmoType::TranslateX, transform, vpFront, viewportRect, true, false
        );
        EXPECT_GT(deltaFront.x, 0.0f);
        EXPECT_NEAR(deltaFront.y, 0.0f, 1e-4f);
        EXPECT_NEAR(deltaFront.z, 0.0f, 1e-4f);

        // 2. From back: the +X arrow projects to the LEFT on screen.
        // If the user drags mouse to the left (along the arrow), it moves in world +X!
        glm::vec2 mouseDeltaLeft(-50.0f, 0.0f);
        glm::vec3 deltaBack = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaLeft, UI::GizmoType::TranslateX, transform, vpBack, viewportRect, true, false
        );
        EXPECT_GT(deltaBack.x, 0.0f);
        EXPECT_NEAR(deltaBack.y, 0.0f, 1e-4f);
        EXPECT_NEAR(deltaBack.z, 0.0f, 1e-4f);

        // If the user drags mouse to the right (opposite the arrow on screen), it moves in world -X
        glm::vec3 deltaBackRight = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaRight, UI::GizmoType::TranslateX, transform, vpBack, viewportRect, true, false
        );
        EXPECT_LT(deltaBackRight.x, 0.0f);
    }

    TEST(GizmoHitTestTests, LocalSpaceTranslationFollowsEntityRotation) {
        TransformComponent transform;
        transform.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        // Rotate 90 degrees around Z axis: local +X becomes world +Y, local +Y becomes world -X
        transform.Rotation = glm::vec3(0.0f, 0.0f, glm::radians(90.0f));

        glm::vec4 viewportRect(0.0f, 0.0f, 1280.0f, 720.0f);
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1280.0f / 720.0f, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 vp = proj * view;

        // In Local Space (isWorldSpace = false):
        // TranslateX handle is pointing up (world +Y). Screen Y goes down, so dragging mouse UP (mouseDelta.y < 0)
        // should move the object along local +X (which is world +Y)!
        glm::vec2 mouseDeltaUp(0.0f, -50.0f);
        glm::vec3 localDelta = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaUp, UI::GizmoType::TranslateX, transform, vp, viewportRect, false, false
        );

        // Must move primarily in world Y, NOT world X!
        EXPECT_GT(localDelta.y, 0.0f);
        EXPECT_NEAR(localDelta.x, 0.0f, 1e-4f);
        EXPECT_NEAR(localDelta.z, 0.0f, 1e-4f);

        // In World Space (isWorldSpace = true):
        // TranslateX is always along world X regardless of entity rotation!
        glm::vec2 mouseDeltaRight(50.0f, 0.0f);
        glm::vec3 worldDelta = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaRight, UI::GizmoType::TranslateX, transform, vp, viewportRect, true, false
        );
        EXPECT_GT(worldDelta.x, 0.0f);
        EXPECT_NEAR(worldDelta.y, 0.0f, 1e-4f);
        EXPECT_NEAR(worldDelta.z, 0.0f, 1e-4f);
    }

    TEST(GizmoHitTestTests, RayPlaneProjectionTranslationPlanesAndLocalModes) {
        TransformComponent transform;
        transform.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        transform.Rotation = glm::vec3(0.0f, 0.0f, 0.0f);

        glm::vec4 viewportRect(0.0f, 0.0f, 1280.0f, 720.0f);
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1280.0f / 720.0f, 0.1f, 100.0f);
        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 10.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 vp = proj * view;

        // 1. World XY plane translation: moving mouse diagonally (+X right, -Y up in screen space)
        glm::vec2 mouseDeltaDiag(40.0f, -40.0f);
        glm::vec3 deltaXY = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaDiag, UI::GizmoType::TranslateXY, transform, vp, viewportRect, true, false
        );
        EXPECT_GT(deltaXY.x, 0.0f);
        EXPECT_GT(deltaXY.y, 0.0f);
        EXPECT_NEAR(deltaXY.z, 0.0f, 1e-4f);

        // 2. Rotate 90 degrees around Y: local +X becomes world -Z, local +Z becomes world +X
        transform.Rotation = glm::vec3(0.0f, glm::radians(90.0f), 0.0f);

        // In Local Space (isWorldSpace = false):
        // TranslateX should move along local +X (world -Z)
        glm::vec2 mouseDelta(50.0f, 0.0f);
        // Note: from front (looking in -Z), local +X points in -Z.
        // Test with camera at (+X looking at origin)
        glm::mat4 viewSide = glm::lookAt(glm::vec3(10.0f, 0.0f, 0.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 vpSide = proj * viewSide;

        // From +X side camera, looking toward -X:
        // Camera right is lookDir(-1, 0, 0) x up(0, 1, 0) = (0, 0, -1) [world -Z].
        // So the local +X arrow (pointing in world -Z) points to the screen RIGHT.
        // Dragging mouse to the right (along the arrow) moves in local +X (world -Z)!
        glm::vec2 mouseRight(50.0f, 0.0f);
        glm::vec3 localSideDelta = UI::Gizmo::CalculateTranslationDelta(
            mouseRight, UI::GizmoType::TranslateX, transform, vpSide, viewportRect, false, false
        );
        EXPECT_LT(localSideDelta.z, 0.0f); // moves in world -Z (which is local +X!)
        EXPECT_NEAR(localSideDelta.x, 0.0f, 1e-4f);
        EXPECT_NEAR(localSideDelta.y, 0.0f, 1e-4f);

        // 3. Current mouse position parameter test
        glm::vec2 currentMousePos(680.0f, 360.0f);
        glm::vec2 mouseDeltaH(40.0f, 0.0f);
        glm::vec3 explicitDelta = UI::Gizmo::CalculateTranslationDelta(
            mouseDeltaH, UI::GizmoType::TranslateZ, transform, vpSide, viewportRect, false, false, &currentMousePos
        );
        // Local +Z is world +X. From side camera (+X looking at origin), world +X is directly toward camera.
        // Screen projection or ray plane fallback handles this safely without division by zero.
        EXPECT_NE(glm::length(explicitDelta), 0.0f);
    }

    TEST(SplitViewViewportAspectRatios, EditorCameraPreservesPerspectiveAspectRatioInQuadView) {
        EditorCamera camera(45.0f, 1.778f, 0.1f, 1000.0f);

        // Perspective viewport in quad split (e.g. 960 x 540)
        camera.SetViewportSize(960.0f, 540.0f);
        EXPECT_FLOAT_EQ(camera.GetAspectRatio(), 960.0f / 540.0f);

        // Verify that calling SetViewportSize with the same size does not dirty or change aspect ratio
        camera.SetViewportSize(960.0f, 540.0f);
        EXPECT_FLOAT_EQ(camera.GetAspectRatio(), 960.0f / 540.0f);

        // When switching back to single view (1920 x 1080)
        camera.SetViewportSize(1920.0f, 1080.0f);
        EXPECT_FLOAT_EQ(camera.GetAspectRatio(), 1920.0f / 1080.0f);
    }

    TEST(SplitViewViewportAspectRatios, SceneViewportResizeGuardedToPerspectiveViewport) {
        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("LevelCamera");
        auto& camComp = entity.AddComponent<CameraComponent>();

        // In Quad Split, perspective viewport size is 960x540
        const uint32_t perspWidth = 960;
        const uint32_t perspHeight = 540;

        // Ortho sub-viewports might have slightly different dimensions (e.g. 950x480 with borders/toolbars)
        const uint32_t topWidth = 950;
        const uint32_t topHeight = 480;
        const uint32_t frontWidth = 952;
        const uint32_t frontHeight = 482;
        const uint32_t sideWidth = 948;
        const uint32_t sideHeight = 478;

        // Simulate resizing all viewports, but guarded such that only Perspective resizes the scene
        auto onViewportResized = [&](bool isPerspective, uint32_t w, uint32_t h) {
            if (isPerspective) {
                scene->OnViewportResize(w, h);
            }
        };

        // Resize all 4 viewports
        onViewportResized(true,  perspWidth, perspHeight);
        onViewportResized(false, topWidth, topHeight);
        onViewportResized(false, frontWidth, frontHeight);
        onViewportResized(false, sideWidth, sideHeight);

        // The scene's CameraComponent aspect ratio MUST be preserved to the perspective viewport's 960/540
        float expectedAspect = (float)perspWidth / (float)perspHeight;
        EXPECT_FLOAT_EQ(camComp.AspectRatio, expectedAspect);
    }

    TEST(SplitViewViewportAspectRatios, OrthoAndPerspectiveProjectionsMaintainIndependentAspects) {
        // Perspective viewport (e.g. 960x540 -> aspect 1.7778)
        float perspW = 960.0f;
        float perspH = 540.0f;
        float perspAspect = perspW / perspH;
        glm::mat4 perspProj = glm::perspective(glm::radians(45.0f), perspAspect, 0.1f, 1000.0f);

        // Ortho Top viewport (e.g. 800x600 -> aspect 1.3333)
        float orthoW = 800.0f;
        float orthoH = 600.0f;
        float orthoAspect = orthoW / orthoH;
        float distance = 10.0f;
        float orthoBoxH = distance * 2.0f;
        float orthoBoxW = orthoBoxH * orthoAspect;
        glm::mat4 topOrthoProj = glm::ortho(-orthoBoxW * 0.5f, orthoBoxW * 0.5f, -orthoBoxH * 0.5f, orthoBoxH * 0.5f, -1000.0f, 1000.0f);

        // Perspective proj[0][0] = 1 / (aspect * tan(fov/2)), proj[1][1] = 1 / tan(fov/2)
        // Ratio of proj[1][1] / proj[0][0] must equal perspAspect
        EXPECT_NEAR(perspProj[1][1] / perspProj[0][0], perspAspect, 1e-4f);

        // Ortho proj[0][0] = 2 / orthoBoxW, proj[1][1] = 2 / orthoBoxH
        // Ratio of proj[1][1] / proj[0][0] must equal orthoAspect
        EXPECT_NEAR(topOrthoProj[1][1] / topOrthoProj[0][0], orthoAspect, 1e-4f);
    }

} // namespace Engivix
