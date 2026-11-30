#include <gtest/gtest.h>
#include "Editor/Viewport/LevelViewportClient.h"
#include "Editor/EditorCamera.h"
#include "EditorApp.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>

namespace Engivix {

    static glm::quat TestRotationBetweenVectors(glm::vec3 start, glm::vec3 dest) {
        start = glm::normalize(start);
        dest = glm::normalize(dest);

        float cosTheta = glm::dot(start, dest);
        glm::vec3 rotationAxis;

        if (cosTheta < -1.0f + 0.001f) {
            rotationAxis = glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), start);
            if (glm::length(rotationAxis) < 0.01f)
                rotationAxis = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), start);
            rotationAxis = glm::normalize(rotationAxis);
            return glm::angleAxis(glm::pi<float>(), rotationAxis);
        }

        if (cosTheta > 1.0f - 0.001f) {
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }

        rotationAxis = glm::cross(start, dest);
        float s = std::sqrt((1.0f + cosTheta) * 2.0f);
        float invs = 1.0f / s;

        return glm::quat(
            s * 0.5f,
            rotationAxis.x * invs,
            rotationAxis.y * invs,
            rotationAxis.z * invs
        );
    }

    TEST(LevelViewportAutomations, SurfaceAlignmentQuaternionMath) {
        glm::vec3 up(0.0f, 1.0f, 0.0f);

        // 1. Horizontal ground (normal 0, 1, 0) -> identity
        {
            glm::quat q = TestRotationBetweenVectors(up, glm::vec3(0.0f, 1.0f, 0.0f));
            glm::vec3 rotated = q * up;
            EXPECT_NEAR(rotated.x, 0.0f, 0.001f);
            EXPECT_NEAR(rotated.y, 1.0f, 0.001f);
            EXPECT_NEAR(rotated.z, 0.0f, 0.001f);
        }

        // 2. Wall facing +X (normal 1, 0, 0)
        {
            glm::quat q = TestRotationBetweenVectors(up, glm::vec3(1.0f, 0.0f, 0.0f));
            glm::vec3 rotated = q * up;
            EXPECT_NEAR(rotated.x, 1.0f, 0.001f);
            EXPECT_NEAR(rotated.y, 0.0f, 0.001f);
            EXPECT_NEAR(rotated.z, 0.0f, 0.001f);
        }

        // 3. Wall facing +Z (normal 0, 0, 1)
        {
            glm::quat q = TestRotationBetweenVectors(up, glm::vec3(0.0f, 0.0f, 1.0f));
            glm::vec3 rotated = q * up;
            EXPECT_NEAR(rotated.x, 0.0f, 0.001f);
            EXPECT_NEAR(rotated.y, 0.0f, 0.001f);
            EXPECT_NEAR(rotated.z, 1.0f, 0.001f);
        }

        // 4. Ceiling facing down (normal 0, -1, 0)
        {
            glm::quat q = TestRotationBetweenVectors(up, glm::vec3(0.0f, -1.0f, 0.0f));
            glm::vec3 rotated = q * up;
            EXPECT_NEAR(rotated.x, 0.0f, 0.001f);
            EXPECT_NEAR(rotated.y, -1.0f, 0.001f);
            EXPECT_NEAR(rotated.z, 0.0f, 0.001f);
        }

        // 5. 45-degree slope
        {
            glm::vec3 slopeNormal = glm::normalize(glm::vec3(0.0f, 1.0f, 1.0f));
            glm::quat q = TestRotationBetweenVectors(up, slopeNormal);
            glm::vec3 rotated = q * up;
            EXPECT_NEAR(rotated.x, slopeNormal.x, 0.001f);
            EXPECT_NEAR(rotated.y, slopeNormal.y, 0.001f);
            EXPECT_NEAR(rotated.z, slopeNormal.z, 0.001f);
        }
    }

    TEST(LevelViewportAutomations, CalculateEntityWorldAABBAndBottomOffset) {
        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("TestBox");
        auto& tc = entity.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(2.0f, 5.0f, 3.0f);

        auto& box = entity.AddComponent<BoxColliderComponent>();
        box.Offset = glm::vec3(0.0f);
        box.Size = glm::vec3(0.5f, 0.5f, 0.5f); // 1x1x1 unit box

        glm::vec3 worldMin, worldMax;
        LevelViewportClient::CalculateEntityWorldAABB(scene, (entt::entity)entity, worldMin, worldMax);

        EXPECT_NEAR(worldMin.x, 1.5f, 0.001f);
        EXPECT_NEAR(worldMax.x, 2.5f, 0.001f);
        EXPECT_NEAR(worldMin.y, 4.5f, 0.001f);
        EXPECT_NEAR(worldMax.y, 5.5f, 0.001f);
        EXPECT_NEAR(worldMin.z, 2.5f, 0.001f);
        EXPECT_NEAR(worldMax.z, 3.5f, 0.001f);

        float bottomOffset = tc.Translation.y - worldMin.y;
        EXPECT_NEAR(bottomOffset, 0.5f, 0.001f);
    }

    TEST(LevelViewportAutomations, RaycastSceneAgainstGroundPlaneAndEntities) {
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();
        LevelViewportClient client(selection);

        // 1. Raycast straight down to ground plane at Y = 0
        {
            glm::vec3 rayOrigin(0.0f, 10.0f, 0.0f);
            glm::vec3 rayDir(0.0f, -1.0f, 0.0f);
            auto hit = client.RaycastScene(rayOrigin, rayDir, entt::null, scene);
            EXPECT_TRUE(hit.Hit);
            EXPECT_NEAR(hit.Point.y, 0.0f, 0.001f);
            EXPECT_NEAR(hit.Normal.y, 1.0f, 0.001f);
        }

        // 2. Add an obstacle entity at (0, 2, 0) with 1x1x1 size (top is at Y = 2.5)
        auto obstacle = scene->CreateEntity("Obstacle");
        auto& tc = obstacle.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 2.0f, 0.0f);
        auto& box = obstacle.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(0.5f, 0.5f, 0.5f);

        // Raycast straight down hitting top of obstacle at Y = 2.5
        {
            glm::vec3 rayOrigin(0.0f, 10.0f, 0.0f);
            glm::vec3 rayDir(0.0f, -1.0f, 0.0f);
            auto hit = client.RaycastScene(rayOrigin, rayDir, entt::null, scene);
            EXPECT_TRUE(hit.Hit);
            EXPECT_NEAR(hit.Point.y, 2.5f, 0.001f);
            EXPECT_NEAR(hit.Normal.y, 1.0f, 0.001f);
            EXPECT_EQ(hit.Entity, (entt::entity)obstacle);

            // Raycast ignoring obstacle -> should pass through and hit ground at Y = 0
            auto hitIgnored = client.RaycastScene(rayOrigin, rayDir, (entt::entity)obstacle, scene);
            EXPECT_TRUE(hitIgnored.Hit);
            EXPECT_NEAR(hitIgnored.Point.y, 0.0f, 0.001f);
        }
    }

    TEST(LevelViewportAutomations, SnapToFloorAndUndoRedo) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();
        LevelViewportClient client(selection);

        // Create an entity at Y = 6.0 with size 1x1x1 (bottom is at 5.5, offset = 0.5)
        auto entity = scene->CreateEntity("FloatingCube");
        auto& tc = entity.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 6.0f, 0.0f);
        auto& box = entity.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(0.5f, 0.5f, 0.5f);

        selection->SetSelection((entt::entity)entity);

        // Snap to floor (ground plane at Y = 0)
        client.SnapSelectedToFloor(scene);

        // New position should be Y = 0.5 (bottom touching Y = 0)
        EXPECT_NEAR(entity.GetComponent<TransformComponent>().Translation.y, 0.5f, 0.001f);

        // Undo should restore position back to Y = 6.0
        CommandHistory::Undo();
        EXPECT_NEAR(entity.GetComponent<TransformComponent>().Translation.y, 6.0f, 0.001f);

        // Redo should snap it back to Y = 0.5
        CommandHistory::Redo();
        EXPECT_NEAR(entity.GetComponent<TransformComponent>().Translation.y, 0.5f, 0.001f);
    }

    TEST(LevelViewportAutomations, CameraFocusSmoothDistanceFraming) {
        EditorCamera camera(45.0f, 1.778f, 0.1f, 1000.0f);
        camera.SetDistance(50.0f);
        camera.SetFocalPoint(glm::vec3(0.0f));

        glm::vec3 targetPos(15.0f, 3.0f, -8.0f);
        float targetDistance = 12.0f;

        camera.Focus(targetPos, targetDistance);

        // Update through transition duration
        camera.OnUpdate(0.125f, false); // halfway
        EXPECT_GT(camera.GetFocalPoint().x, 0.0f);
        EXPECT_LT(camera.GetFocalPoint().x, 15.0f);
        EXPECT_LT(camera.GetDistance(), 50.0f);
        EXPECT_GT(camera.GetDistance(), 12.0f);

        camera.OnUpdate(0.2f, false); // complete transition
        EXPECT_NEAR(camera.GetFocalPoint().x, 15.0f, 0.01f);
        EXPECT_NEAR(camera.GetFocalPoint().y, 3.0f, 0.01f);
        EXPECT_NEAR(camera.GetFocalPoint().z, -8.0f, 0.01f);
        EXPECT_NEAR(camera.GetDistance(), 12.0f, 0.01f);
    }

    TEST(LevelViewportAutomations, FocusEntitiesFromOutlinerDirect) {
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();

        auto ent1 = scene->CreateEntity("Box1");
        ent1.GetComponent<TransformComponent>().Translation = glm::vec3(-10.0f, 2.0f, 0.0f);
        auto& box1 = ent1.AddComponent<BoxColliderComponent>();
        box1.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        auto ent2 = scene->CreateEntity("Box2");
        ent2.GetComponent<TransformComponent>().Translation = glm::vec3(10.0f, 2.0f, 0.0f);
        auto& box2 = ent2.AddComponent<BoxColliderComponent>();
        box2.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        std::vector<entt::entity> multiSel = { (entt::entity)ent1, (entt::entity)ent2 };
        selection->SetSelection(multiSel);

        EditorCamera camera(45.0f, 1.778f, 0.1f, 1000.0f);
        camera.SetDistance(100.0f);
        camera.SetFocalPoint(glm::vec3(50.0f, 50.0f, 50.0f));

        // Directly invoke static method as executed from Outliner context menu
        LevelViewportClient::FocusEntities(scene, selection, camera);

        // Center of -10 and +10 should be 0.0 in X, 2.0 in Y
        camera.OnUpdate(0.3f, false);
        EXPECT_NEAR(camera.GetFocalPoint().x, 0.0f, 0.05f);
        EXPECT_NEAR(camera.GetFocalPoint().y, 2.0f, 0.05f);
    }

    TEST(LevelViewportAutomations, SurfaceNormalWallAndSlopeAlignment) {
        // 1. Floor normal (0, 1, 0)
        {
            glm::quat q = LevelViewportClient::ComputeSurfaceAlignment(glm::vec3(0.0f, 1.0f, 0.0f));
            glm::vec3 up = q * glm::vec3(0.0f, 1.0f, 0.0f);
            EXPECT_NEAR(up.x, 0.0f, 0.001f);
            EXPECT_NEAR(up.y, 1.0f, 0.001f);
            EXPECT_NEAR(up.z, 0.0f, 0.001f);
        }

        // 2. Ceiling normal (0, -1, 0)
        {
            glm::quat q = LevelViewportClient::ComputeSurfaceAlignment(glm::vec3(0.0f, -1.0f, 0.0f));
            glm::vec3 up = q * glm::vec3(0.0f, 1.0f, 0.0f);
            EXPECT_NEAR(up.x, 0.0f, 0.001f);
            EXPECT_NEAR(up.y, -1.0f, 0.001f);
            EXPECT_NEAR(up.z, 0.0f, 0.001f);
        }

        // 3. Wall facing +X (normal 1, 0, 0)
        // Up should point World Up (0, 1, 0), Forward should point outward (1, 0, 0)
        {
            glm::quat q = LevelViewportClient::ComputeSurfaceAlignment(glm::vec3(1.0f, 0.0f, 0.0f));
            glm::vec3 up = q * glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 fwd = q * glm::vec3(0.0f, 0.0f, 1.0f);
            EXPECT_NEAR(up.x, 0.0f, 0.001f);
            EXPECT_NEAR(up.y, 1.0f, 0.001f);
            EXPECT_NEAR(up.z, 0.0f, 0.001f);

            EXPECT_NEAR(fwd.x, 1.0f, 0.001f);
            EXPECT_NEAR(fwd.y, 0.0f, 0.001f);
            EXPECT_NEAR(fwd.z, 0.0f, 0.001f);
        }

        // 4. Wall facing +Z (normal 0, 0, 1)
        {
            glm::quat q = LevelViewportClient::ComputeSurfaceAlignment(glm::vec3(0.0f, 0.0f, 1.0f));
            glm::vec3 up = q * glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 fwd = q * glm::vec3(0.0f, 0.0f, 1.0f);
            EXPECT_NEAR(up.x, 0.0f, 0.001f);
            EXPECT_NEAR(up.y, 1.0f, 0.001f);
            EXPECT_NEAR(up.z, 0.0f, 0.001f);

            EXPECT_NEAR(fwd.x, 0.0f, 0.001f);
            EXPECT_NEAR(fwd.y, 0.0f, 0.001f);
            EXPECT_NEAR(fwd.z, 1.0f, 0.001f);
        }

        // 5. Wall facing -X (normal -1, 0, 0)
        {
            glm::quat q = LevelViewportClient::ComputeSurfaceAlignment(glm::vec3(-1.0f, 0.0f, 0.0f));
            glm::vec3 up = q * glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec3 fwd = q * glm::vec3(0.0f, 0.0f, 1.0f);
            EXPECT_NEAR(up.x, 0.0f, 0.001f);
            EXPECT_NEAR(up.y, 1.0f, 0.001f);
            EXPECT_NEAR(up.z, 0.0f, 0.001f);

            EXPECT_NEAR(fwd.x, -1.0f, 0.001f);
            EXPECT_NEAR(fwd.y, 0.0f, 0.001f);
            EXPECT_NEAR(fwd.z, 0.0f, 0.001f);
        }
    }

    TEST(LevelViewportAutomations, SnapEntitiesToSurfaceAndUndo) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();

        // Create an obstacle wall at X = 5.0 facing -X (normal is -1, 0, 0)
        auto wall = scene->CreateEntity("Wall");
        wall.GetComponent<TransformComponent>().Translation = glm::vec3(5.0f, 1.0f, 0.0f);
        auto& wallBox = wall.AddComponent<BoxColliderComponent>();
        wallBox.Size = glm::vec3(0.2f, 2.0f, 2.0f); // Extends X from 4.8 to 5.2

        // Create a prop floating at X = 4.0, Y = 1.0, Z = 0.0
        auto prop = scene->CreateEntity("PictureFrame");
        auto& propTr = prop.GetComponent<TransformComponent>();
        propTr.Translation = glm::vec3(4.0f, 1.0f, 0.0f);
        auto& propBox = prop.AddComponent<BoxColliderComponent>();
        propBox.Size = glm::vec3(0.1f, 0.5f, 0.5f);

        selection->SetSelection((entt::entity)prop);

        // Snap to surface
        LevelViewportClient::SnapEntitiesToSurface(scene, selection);

        // Prop should be snapped close to the wall (face is at 4.8, offset is 0.5 -> 4.3)
        float snappedX = prop.GetComponent<TransformComponent>().Translation.x;
        EXPECT_NEAR(snappedX, 4.3f, 0.05f);

        // Undo should restore initial position X = 4.0
        CommandHistory::Undo();
        EXPECT_NEAR(prop.GetComponent<TransformComponent>().Translation.x, 4.0f, 0.01f);

        // Redo should re-apply snap
        CommandHistory::Redo();
        EXPECT_NEAR(prop.GetComponent<TransformComponent>().Translation.x, snappedX, 0.01f);
    }

    TEST(LevelViewportAutomations, PhysicsDropSettlesPropsOnFloor) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();

        // Create two cubes floating high in the air
        auto cube1 = scene->CreateEntity("Cube1");
        cube1.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 4.0f, 0.0f);
        auto& b1 = cube1.AddComponent<BoxColliderComponent>();
        b1.Size = glm::vec3(0.5f, 0.5f, 0.5f);

        auto cube2 = scene->CreateEntity("Cube2");
        cube2.GetComponent<TransformComponent>().Translation = glm::vec3(1.5f, 5.0f, 0.0f);
        auto& b2 = cube2.AddComponent<BoxColliderComponent>();
        b2.Size = glm::vec3(0.5f, 0.5f, 0.5f);

        std::vector<entt::entity> sel = { (entt::entity)cube1, (entt::entity)cube2 };
        selection->SetSelection(sel);

        // Execute physics drop
        LevelViewportClient::PhysicsDropEntities(scene, selection);

        // Both cubes should have fallen downwards and settled near the ground (Y < 2.5)
        float settledY1 = cube1.GetComponent<TransformComponent>().Translation.y;
        float settledY2 = cube2.GetComponent<TransformComponent>().Translation.y;
        EXPECT_LT(settledY1, 2.5f);
        EXPECT_GT(settledY1, -0.2f);
        EXPECT_LT(settledY2, 2.5f);
        EXPECT_GT(settledY2, -0.2f);

        // Undo should restore both cubes to their original elevated positions
        CommandHistory::Undo();
        EXPECT_NEAR(cube1.GetComponent<TransformComponent>().Translation.y, 4.0f, 0.01f);
        EXPECT_NEAR(cube2.GetComponent<TransformComponent>().Translation.y, 5.0f, 0.01f);

        // Redo should re-apply the dropped resting positions
        CommandHistory::Redo();
        EXPECT_NEAR(cube1.GetComponent<TransformComponent>().Translation.y, settledY1, 0.01f);
        EXPECT_NEAR(cube2.GetComponent<TransformComponent>().Translation.y, settledY2, 0.01f);
    }

    TEST(LevelViewportAutomations, SmartScatterFoliageBrush) {
        auto scene = std::make_shared<Scene>();

        LevelViewportClient::FoliageScatterSettings settings;
        settings.BrushRadius = 4.0f;
        settings.Density = 6;
        settings.MinScale = 0.8f;
        settings.MaxScale = 1.2f;
        settings.RandomYaw = true;
        settings.AlignToNormal = true;
        settings.SelectedPrimitive = "Cube";

        glm::vec3 center(10.0f, 0.0f, 10.0f);
        glm::vec3 normal(0.0f, 1.0f, 0.0f);

        auto spawned = LevelViewportClient::ScatterFoliage(scene, center, normal, settings);

        EXPECT_EQ(spawned.size(), 6);

        for (auto ent : spawned) {
            ASSERT_TRUE(scene->GetRegistry().valid(ent));
            ASSERT_TRUE(scene->GetRegistry().all_of<TransformComponent>(ent));
            ASSERT_TRUE(scene->GetRegistry().all_of<MeshRendererComponent>(ent));

            const auto& tc = scene->GetRegistry().get<TransformComponent>(ent);
            float distFromCenter = glm::distance(glm::vec2(tc.Translation.x, tc.Translation.z), glm::vec2(center.x, center.z));
            EXPECT_LE(distFromCenter, settings.BrushRadius + 0.1f);

            EXPECT_GE(tc.Scale.x, 0.79f);
            EXPECT_LE(tc.Scale.x, 1.21f);
        }
    }

    TEST(LevelViewportAutomations, EnvironmentAtmosphere1ClickSetup) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();

        // 1. Create ExteriorDaylight environment
        bool success = EnvironmentAtmosphereManager::CreateEnvironment(scene, EnvironmentPreset::ExteriorDaylight);
        EXPECT_TRUE(success);

        entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
        EXPECT_TRUE(sun != entt::null);
        EXPECT_TRUE(scene->GetRegistry().all_of<DirectionalLightComponent>(sun));
        EXPECT_TRUE(scene->GetRegistry().all_of<TransformComponent>(sun));

        entt::entity sky = EnvironmentAtmosphereManager::FindSkySphere(scene);
        EXPECT_TRUE(sky != entt::null);
        EXPECT_TRUE(scene->GetRegistry().all_of<SkySphereComponent>(sky));

        entt::entity pp = EnvironmentAtmosphereManager::FindPostProcessVolume(scene);
        EXPECT_TRUE(pp != entt::null);
        EXPECT_TRUE(scene->GetRegistry().all_of<PostProcessVolumeComponent>(pp));
        EXPECT_TRUE(scene->GetRegistry().get<PostProcessVolumeComponent>(pp).Unbound);

        // 2. Undo creation
        CommandHistory::Undo();
        EXPECT_TRUE(EnvironmentAtmosphereManager::FindPrimarySun(scene) == entt::null);
        EXPECT_TRUE(EnvironmentAtmosphereManager::FindSkySphere(scene) == entt::null);
        EXPECT_TRUE(EnvironmentAtmosphereManager::FindPostProcessVolume(scene) == entt::null);

        // 3. Redo creation
        CommandHistory::Redo();
        EXPECT_TRUE(EnvironmentAtmosphereManager::FindPrimarySun(scene) != entt::null);
        EXPECT_TRUE(EnvironmentAtmosphereManager::FindSkySphere(scene) != entt::null);
        EXPECT_TRUE(EnvironmentAtmosphereManager::FindPostProcessVolume(scene) != entt::null);

        // 4. Test OvercastStorm preset
        bool stormSuccess = EnvironmentAtmosphereManager::CreateEnvironment(scene, EnvironmentPreset::OvercastStorm);
        EXPECT_TRUE(stormSuccess);
        entt::entity stormSky = EnvironmentAtmosphereManager::FindSkySphere(scene);
        EXPECT_TRUE(stormSky != entt::null);
        const auto& stormSkyComp = scene->GetRegistry().get<SkySphereComponent>(stormSky);
        EXPECT_GT(stormSkyComp.CloudsDensity, 0.7f);
    }

    TEST(LevelViewportAutomations, TimeOfDaySolarCalculations) {
        // High Noon: Sun forward pointing straight down
        {
            glm::vec3 noonForward(0.0f, -1.0f, 0.0f);
            auto atmo = EnvironmentAtmosphereManager::CalculateAtmosphereFromSunDirection(noonForward);
            EXPECT_EQ(atmo.PhaseName, "Daylight");
            EXPECT_GE(atmo.SunIntensity, 2.0f);
            EXPECT_GT(atmo.SunElevationDegrees, 80.0f);
        }

        // Golden Hour Sunset: Sun near horizon (forward slightly down)
        {
            glm::vec3 sunsetForward(0.99f, -0.05f, 0.0f);
            auto atmo = EnvironmentAtmosphereManager::CalculateAtmosphereFromSunDirection(sunsetForward);
            EXPECT_EQ(atmo.PhaseName, "Golden Hour Sunset");
            // Sunset sun has warm golden/red hue: red > blue
            EXPECT_GT(atmo.SunColor.r, atmo.SunColor.b);
            EXPECT_GT(atmo.HorizonTint.r, atmo.HorizonTint.b);
        }

        // Night / Moonlight: Sun pointing upwards (sun below horizon)
        {
            glm::vec3 nightForward(0.0f, 0.8f, -0.6f);
            auto atmo = EnvironmentAtmosphereManager::CalculateAtmosphereFromSunDirection(nightForward);
            EXPECT_EQ(atmo.PhaseName, "Night / Moonlight");
            EXPECT_LE(atmo.SunIntensity, 0.5f);
            // Moonlight is cool bluish: blue > red
            EXPECT_GT(atmo.SunColor.b, atmo.SunColor.r);
        }
    }

    TEST(LevelViewportAutomations, DynamicSunAngleUpdatesAtmosphere) {
        auto scene = std::make_shared<Scene>();
        EnvironmentAtmosphereManager::CreateEnvironment(scene, EnvironmentPreset::ExteriorDaylight);

        entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
        entt::entity sky = EnvironmentAtmosphereManager::FindSkySphere(scene);
        ASSERT_TRUE(sun != entt::null);
        ASSERT_TRUE(sky != entt::null);

        // Rotate sun to sunset angle (-5 deg pitch, 75 deg yaw)
        EnvironmentAtmosphereManager::SetSunAngles(scene, -5.0f, 75.0f);

        const auto& sunLight = scene->GetRegistry().get<DirectionalLightComponent>(sun);
        const auto& skyComp = scene->GetRegistry().get<SkySphereComponent>(sky);

        // Sunlight and horizon should have shifted towards warm sunset tones
        EXPECT_GT(sunLight.Color.r, sunLight.Color.b);
        EXPECT_GT(skyComp.HorizonTint.r, skyComp.HorizonTint.b);
    }

    TEST(LevelViewportAutomations, IndividualActorSpawningAndComponents) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();

        // 1. PostProcess Volume
        {
            auto entity = scene->CreateEntity("PostProcess Volume");
            auto& pp = entity.AddComponent<PostProcessVolumeComponent>();
            pp.Unbound = true;
            pp.Priority = 1.0f;
            pp.BloomEnabled = true;
            pp.BloomThreshold = 0.8f;
            pp.AutoExposure.Enabled = true;

            EXPECT_TRUE(entity.HasComponent<PostProcessVolumeComponent>());
            EXPECT_TRUE(entity.GetComponent<PostProcessVolumeComponent>().Unbound);
            EXPECT_EQ(entity.GetComponent<PostProcessVolumeComponent>().Priority, 1.0f);
        }

        // 2. Sky Atmosphere
        {
            auto entity = scene->CreateEntity("Sky Atmosphere");
            entity.AddComponent<SkySphereComponent>();
            EXPECT_TRUE(entity.HasComponent<SkySphereComponent>());
            EXPECT_GT(entity.GetComponent<SkySphereComponent>().PlanetRadius, 1000.0f);
        }

        // 3. Directional Light
        {
            auto entity = scene->CreateEntity("Directional Light");
            auto& t = entity.GetComponent<TransformComponent>();
            t.Translation = glm::vec3{0, 10, 0};
            t.Rotation = { glm::radians(-45.0f), glm::radians(45.0f), 0.0f };
            entity.AddComponent<DirectionalLightComponent>();
            EXPECT_TRUE(entity.HasComponent<DirectionalLightComponent>());
            EXPECT_EQ(entity.GetComponent<DirectionalLightComponent>().Intensity, 1.0f);
        }

        // 4. Point Light
        {
            auto entity = scene->CreateEntity("Point Light");
            entity.AddComponent<PointLightComponent>();
            EXPECT_TRUE(entity.HasComponent<PointLightComponent>());
        }

        // 5. Camera
        {
            auto entity = scene->CreateEntity("Camera");
            entity.AddComponent<CameraComponent>();
            EXPECT_TRUE(entity.HasComponent<CameraComponent>());
        }

        // 6. Reflection Probe
        {
            auto entity = scene->CreateEntity("Reflection Probe");
            entity.AddComponent<ReflectionProbeComponent>();
            EXPECT_TRUE(entity.HasComponent<ReflectionProbeComponent>());
            EXPECT_EQ(entity.GetComponent<ReflectionProbeComponent>().Resolution, 512.0f);
        }

        // 7. Audio Source
        {
            auto entity = scene->CreateEntity("Audio Source");
            entity.AddComponent<AudioSourceComponent>();
            EXPECT_TRUE(entity.HasComponent<AudioSourceComponent>());
            EXPECT_EQ(entity.GetComponent<AudioSourceComponent>().Volume, 1.0f);
        }

        // 8. Test Undo/Redo creation command with individual actor
        {
            auto undoScene = std::make_shared<Scene>();
            auto ppEntity = undoScene->CreateEntity("PostProcess Volume");
            ppEntity.AddComponent<PostProcessVolumeComponent>().Unbound = true;
            entt::entity handle = ppEntity.GetHandle();

            auto cmd = std::make_shared<EntityCreateCommand>(undoScene, handle);
            CommandHistory::ExecuteCommand(cmd);
            EXPECT_TRUE(undoScene->GetRegistry().valid(handle));

            CommandHistory::Undo();
            EXPECT_FALSE(undoScene->GetRegistry().valid(handle));
            EXPECT_TRUE(undoScene->GetRegistry().view<PostProcessVolumeComponent>().empty());

            CommandHistory::Redo();
            entt::entity redoneHandle = cmd->GetEntity();
            EXPECT_TRUE(undoScene->GetRegistry().valid(redoneHandle));
            EXPECT_FALSE(undoScene->GetRegistry().view<PostProcessVolumeComponent>().empty());
            EXPECT_TRUE(Entity(redoneHandle, undoScene.get()).GetComponent<PostProcessVolumeComponent>().Unbound);
        }
    }

    TEST(LevelViewportAutomations, MultiEntityGizmoCentroidAndTransformation) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();
        LevelViewportClient client(selection);

        // Create 3 entities along the X axis
        auto ent1 = scene->CreateEntity("Cube1");
        ent1.GetComponent<TransformComponent>().Translation = glm::vec3(-2.0f, 0.0f, 0.0f);
        ent1.GetComponent<TransformComponent>().Scale = glm::vec3(1.0f);

        auto ent2 = scene->CreateEntity("Cube2");
        ent2.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 0.0f, 0.0f);
        ent2.GetComponent<TransformComponent>().Scale = glm::vec3(1.0f);

        auto ent3 = scene->CreateEntity("Cube3");
        ent3.GetComponent<TransformComponent>().Translation = glm::vec3(2.0f, 0.0f, 0.0f);
        ent3.GetComponent<TransformComponent>().Scale = glm::vec3(1.0f);

        std::vector<entt::entity> entities = { (entt::entity)ent1, (entt::entity)ent2, (entt::entity)ent3 };
        selection->SetSelection(entities);

        // 1. Check centroid calculation
        glm::vec3 centroid = client.GetSelectionCentroid(scene);
        EXPECT_NEAR(centroid.x, 0.0f, 0.001f);
        EXPECT_NEAR(centroid.y, 0.0f, 0.001f);
        EXPECT_NEAR(centroid.z, 0.0f, 0.001f);

        TransformComponent gizmoTransform = client.GetSelectionGizmoTransform(scene);
        EXPECT_NEAR(gizmoTransform.Translation.x, 0.0f, 0.001f);
        EXPECT_NEAR(gizmoTransform.Translation.y, 0.0f, 0.001f);
        EXPECT_NEAR(gizmoTransform.Translation.z, 0.0f, 0.001f);
        EXPECT_NEAR(gizmoTransform.Scale.x, 1.0f, 0.001f);
        EXPECT_NEAR(gizmoTransform.Scale.y, 1.0f, 0.001f);
        EXPECT_NEAR(gizmoTransform.Scale.z, 1.0f, 0.001f);

        // 2. Test Multi-Entity Translation via single CompositeCommand
        {
            glm::vec3 moveDelta(10.0f, 5.0f, -2.0f);
            std::vector<std::shared_ptr<ICommand>> commands;
            for (auto ent : entities) {
                auto currentTc = scene->GetRegistry().get<TransformComponent>(ent);
                auto newTc = currentTc;
                newTc.Translation += moveDelta;
                commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, ent, newTc));
            }
            auto compCmd = std::make_shared<CompositeCommand>(commands, "Multi-Entity Translation");
            CommandHistory::ExecuteCommand(compCmd);

            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, 8.0f, 0.001f);
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.y, 5.0f, 0.001f);
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.z, -2.0f, 0.001f);

            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.x, 10.0f, 0.001f);
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.y, 5.0f, 0.001f);
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.z, -2.0f, 0.001f);

            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 12.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.y, 5.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.z, -2.0f, 0.001f);

            // Undo restores all 3 entities in a single step
            CommandHistory::Undo();
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, -2.0f, 0.001f);
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.x, 0.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 2.0f, 0.001f);

            // Redo moves all 3 back
            CommandHistory::Redo();
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, 8.0f, 0.001f);
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.x, 10.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 12.0f, 0.001f);

            // Reset for next test
            CommandHistory::Undo();
        }

        // 3. Test Multi-Entity Rotation around Centroid
        {
            glm::vec3 pivot = client.GetSelectionCentroid(scene); // (0, 0, 0)
            glm::quat deltaQuat = glm::angleAxis(glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));

            std::vector<std::shared_ptr<ICommand>> commands;
            for (auto ent : entities) {
                auto currentTc = scene->GetRegistry().get<TransformComponent>(ent);
                auto newTc = currentTc;
                glm::vec3 relPos = currentTc.Translation - pivot;
                newTc.Translation = pivot + (deltaQuat * relPos);
                newTc.SetRotation(deltaQuat * currentTc.GetOrientation());
                commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, ent, newTc));
            }
            auto compCmd = std::make_shared<CompositeCommand>(commands, "Multi-Entity Rotation");
            CommandHistory::ExecuteCommand(compCmd);

            // ent1 (-2, 0, 0) rotated +90 deg around Y: (cos(90)*(-2), 0, -sin(90)*(-2)) = (0, 0, 2)
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, 0.0f, 0.001f);
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.z, 2.0f, 0.001f);

            // ent2 (0, 0, 0) stays at 0
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.x, 0.0f, 0.001f);
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.z, 0.0f, 0.001f);

            // ent3 (2, 0, 0) rotated +90 deg around Y: (0, 0, -2)
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 0.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.z, -2.0f, 0.001f);

            // Undo
            CommandHistory::Undo();
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, -2.0f, 0.001f);
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.z, 0.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 2.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.z, 0.0f, 0.001f);
        }

        // 4. Test Multi-Entity Scaling relative to Centroid
        {
            glm::vec3 pivot = client.GetSelectionCentroid(scene); // (0, 0, 0)
            glm::vec3 scaleMultiplier(2.0f);

            std::vector<std::shared_ptr<ICommand>> commands;
            for (auto ent : entities) {
                auto currentTc = scene->GetRegistry().get<TransformComponent>(ent);
                auto newTc = currentTc;
                glm::vec3 relPos = currentTc.Translation - pivot;
                newTc.Translation = pivot + (relPos * scaleMultiplier);
                newTc.Scale = currentTc.Scale * scaleMultiplier;
                commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, ent, newTc));
            }
            auto compCmd = std::make_shared<CompositeCommand>(commands, "Multi-Entity Scaling");
            CommandHistory::ExecuteCommand(compCmd);

            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, -4.0f, 0.001f);
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Scale.x, 2.0f, 0.001f);

            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.x, 0.0f, 0.001f);
            EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Scale.x, 2.0f, 0.001f);

            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 4.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Scale.x, 2.0f, 0.001f);

            // Undo
            CommandHistory::Undo();
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.x, -2.0f, 0.001f);
            EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Scale.x, 1.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Translation.x, 2.0f, 0.001f);
            EXPECT_NEAR(ent3.GetComponent<TransformComponent>().Scale.x, 1.0f, 0.001f);
        }
    }


    TEST(LevelViewportAutomations, AltDragDuplicateAndTransformInPlace) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();

        // Create 2 source entities
        auto ent1 = scene->CreateEntity("SourceMesh1");
        ent1.GetComponent<TransformComponent>().Translation = glm::vec3(-5.0f, 1.0f, 0.0f);
        auto ent2 = scene->CreateEntity("SourceMesh2");
        ent2.GetComponent<TransformComponent>().Translation = glm::vec3(5.0f, 1.0f, 0.0f);

        std::vector<entt::entity> originalSelection = { (entt::entity)ent1, (entt::entity)ent2 };
        selection->SetSelection(originalSelection);

        // 1. Duplicate in-place
        std::vector<entt::entity> clones;
        for (auto orig : originalSelection) {
            Entity src = { orig, scene.get() };
            Entity clone = scene->DuplicateEntity(src);
            clones.push_back(clone.GetHandle());
        }
        ASSERT_EQ(clones.size(), 2);
        selection->SetSelection(clones);

        // Clones start at exact same positions as originals
        EXPECT_NEAR(scene->GetRegistry().get<TransformComponent>(clones[0]).Translation.x, -5.0f, 0.001f);
        EXPECT_NEAR(scene->GetRegistry().get<TransformComponent>(clones[1]).Translation.x, 5.0f, 0.001f);

        // 2. Drag clones along Z by +10 units
        scene->GetRegistry().get<TransformComponent>(clones[0]).Translation.z += 10.0f;
        scene->GetRegistry().get<TransformComponent>(clones[1]).Translation.z += 10.0f;

        // 3. Register AltDuplicateDragCommand into CommandHistory
        auto altCmd = std::make_shared<AltDuplicateDragCommand>(scene, originalSelection, clones, selection);
        CommandHistory::ExecuteCommand(altCmd);

        // Clones exist and are positioned at +10 Z
        EXPECT_TRUE(scene->GetRegistry().valid(clones[0]));
        EXPECT_TRUE(scene->GetRegistry().valid(clones[1]));
        EXPECT_NEAR(scene->GetRegistry().get<TransformComponent>(clones[0]).Translation.z, 10.0f, 0.001f);
        EXPECT_NEAR(scene->GetRegistry().get<TransformComponent>(clones[1]).Translation.z, 10.0f, 0.001f);
        // Originals remain untouched
        EXPECT_NEAR(ent1.GetComponent<TransformComponent>().Translation.z, 0.0f, 0.001f);
        EXPECT_NEAR(ent2.GetComponent<TransformComponent>().Translation.z, 0.0f, 0.001f);

        // 4. Single Undo: clones destroyed, selection restored to originals!
        CommandHistory::Undo();
        EXPECT_FALSE(scene->GetRegistry().valid(clones[0]));
        EXPECT_FALSE(scene->GetRegistry().valid(clones[1]));
        EXPECT_EQ(selection->SelectedEntities.size(), 2);
        EXPECT_EQ(selection->SelectedEntities[0], (entt::entity)ent1);
        EXPECT_EQ(selection->SelectedEntities[1], (entt::entity)ent2);

        // 5. Redo: clones recreated at dragged position +10 Z!
        CommandHistory::Redo();
        EXPECT_EQ(selection->SelectedEntities.size(), 2);
        auto redoneClones = altCmd->GetClonedEntities();
        ASSERT_EQ(redoneClones.size(), 2);
        EXPECT_TRUE(scene->GetRegistry().valid(redoneClones[0]));
        EXPECT_TRUE(scene->GetRegistry().valid(redoneClones[1]));
        EXPECT_NEAR(scene->GetRegistry().get<TransformComponent>(redoneClones[0]).Translation.z, 10.0f, 0.001f);
        EXPECT_NEAR(scene->GetRegistry().get<TransformComponent>(redoneClones[1]).Translation.z, 10.0f, 0.001f);
    }

    TEST(LevelViewportAutomations, ViewportDropStaticMeshActorAtRaycastHit) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();
        LevelViewportClient client(selection);
        client.SetViewportRect(glm::vec4(0.0f, 0.0f, 1920.0f, 1080.0f));

        // Create an obstacle floor at Y = 2.0 with a collider
        auto floor = scene->CreateEntity("RaisedFloor");
        floor.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 2.0f, 0.0f);
        auto& box = floor.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(10.0f, 0.1f, 10.0f);

        // Center of viewport (960, 540)
        // Scene passed directly

        client.HandleAssetDrop(glm::vec2(960.0f, 540.0f), "Assets/Models/TestProp.fbx", scene);

        // Verify a new entity was created and selected
        ASSERT_TRUE(selection->GetPrimary() != entt::null);
        entt::entity spawned = selection->GetPrimary();
        EXPECT_TRUE(scene->GetRegistry().valid(spawned));
        EXPECT_TRUE(scene->GetRegistry().all_of<MeshRendererComponent>(spawned));
        EXPECT_TRUE(scene->GetRegistry().all_of<TagComponent>(spawned));
        EXPECT_EQ(scene->GetRegistry().get<TagComponent>(spawned).Tag, "TestProp");

        // Verify Undo destroys the spawned actor
        CommandHistory::Undo();
        EXPECT_FALSE(scene->GetRegistry().valid(spawned));

        // Verify Redo restores the spawned actor
        CommandHistory::Redo();
        EXPECT_EQ(scene->GetRegistry().view<MeshRendererComponent>().size(), 1);
    }

    TEST(LevelViewportAutomations, ViewportDropMaterialOntoExistingMesh) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        auto scene = std::make_shared<Scene>();
        auto selection = std::make_shared<SelectionState>();
        LevelViewportClient client(selection);
        client.SetViewportRect(glm::vec4(0.0f, 0.0f, 1920.0f, 1080.0f));

        // Scene passed directly

        // Create an existing actor with MeshRendererComponent
        auto target = scene->CreateEntity("StaticMeshActor");
        auto& tc = target.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 0.5f, 0.0f);
        auto& box = target.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(0.5f, 0.5f, 0.5f);
        auto& mrc = target.AddComponent<MeshRendererComponent>();
        mrc.Material = AssetManager::ImportAsset("Assets/Materials/Wood.exmat");

        EXPECT_EQ(mrc.Material, AssetManager::ImportAsset("Assets/Materials/Wood.exmat"));

        // Drop a new .exmat onto the actor (mouse over target)
        client.HandleAssetDrop(glm::vec2(960.0f, 540.0f), "Assets/Materials/GoldMetal.exmat", scene);

        // Verify material was updated on target's MeshRendererComponent
        auto updatedMrc = target.GetComponent<MeshRendererComponent>();
        EXPECT_EQ(updatedMrc.Material, AssetManager::ImportAsset("Assets/Materials/GoldMetal.exmat"));

        // Verify Undo restores original material
        CommandHistory::Undo();
        EXPECT_EQ(target.GetComponent<MeshRendererComponent>().Material, AssetManager::ImportAsset("Assets/Materials/Wood.exmat"));

        // Verify Redo re-applies the new material
        CommandHistory::Redo();
        EXPECT_EQ(target.GetComponent<MeshRendererComponent>().Material, AssetManager::ImportAsset("Assets/Materials/GoldMetal.exmat"));
    }
}
