#include <gtest/gtest.h>
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Navigation/NavMesh.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Input.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/IGUISerializer.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Renderer/Renderer3D.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <glm/glm.hpp>

namespace Engivix {

    TEST(GameplayPhysicsAutomations, ConvertToPhysicsProp_AutoCollisionMassAndSoundFX) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("WoodenCrate");

        auto& tc = entity.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 5.0f, 0.0f);
        tc.Scale = glm::vec3(2.0f, 1.0f, 3.0f); // Dimensions: 2m x 1m x 3m

        auto& mesh = entity.AddComponent<MeshRendererComponent>();

        EXPECT_FALSE(entity.HasComponent<RigidbodyComponent>());
        EXPECT_FALSE(entity.HasComponent<BoxColliderComponent>());
        EXPECT_FALSE(entity.HasComponent<AudioSourceComponent>());
        EXPECT_FALSE(entity.HasComponent<PhysicsImpactSoundComponent>());

        // Convert to Physics Prop
        PhysicsPropSettings settings;
        settings.Density = 150.0f; // 150 kg/m^3
        bool success = GameplayPhysicsAutomations::ConvertToPhysicsProp(scene, (entt::entity)entity, settings, false);
        EXPECT_TRUE(success);

        // 1. Verify RigidbodyComponent
        EXPECT_TRUE(entity.HasComponent<RigidbodyComponent>());
        auto& rb = entity.GetComponent<RigidbodyComponent>();
        EXPECT_EQ(rb.Type, RigidbodyComponent::BodyType::Dynamic);
        EXPECT_TRUE(rb.GravityEnabled);

        // 2. Verify Auto-Collision fitting
        EXPECT_TRUE(entity.HasComponent<BoxColliderComponent>());
        auto& box = entity.GetComponent<BoxColliderComponent>();
        EXPECT_NEAR(box.Size.x, 1.0f, 0.01f);
        EXPECT_NEAR(box.Size.y, 0.5f, 0.01f);
        EXPECT_NEAR(box.Size.z, 1.5f, 0.01f);

        // 3. Verify Mass computation from volume:
        // Volume = 2 * 1 * 3 = 6 m^3 -> Mass = 6 * 150 = 900 kg
        EXPECT_NEAR(rb.Mass, 900.0f, 0.1f);

        // 4. Verify Sound FX on impact automation
        EXPECT_TRUE(entity.HasComponent<AudioSourceComponent>());
        auto& asc = entity.GetComponent<AudioSourceComponent>();
        EXPECT_TRUE(asc.Is3D);
        EXPECT_FALSE(asc.IsLooping);
        EXPECT_GT(asc.MaxDistance, 10.0f);

        EXPECT_TRUE(entity.HasComponent<PhysicsImpactSoundComponent>());
        auto& impact = entity.GetComponent<PhysicsImpactSoundComponent>();
        EXPECT_NEAR(impact.MinImpactVelocity, 1.0f, 0.01f);
        EXPECT_GT(impact.VolumeScale, 0.0f);
    }

    TEST(GameplayPhysicsAutomations, ConvertToPhysicsProp_UndoRedo) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("MetalBarrel");
        entity.GetComponent<TransformComponent>().Scale = glm::vec3(1.0f);

        EXPECT_FALSE(entity.HasComponent<RigidbodyComponent>());

        // Convert with undo registration
        GameplayPhysicsAutomations::ConvertToPhysicsProp(scene, (entt::entity)entity, PhysicsPropSettings{}, true);
        EXPECT_TRUE(entity.HasComponent<RigidbodyComponent>());
        EXPECT_TRUE(entity.HasComponent<BoxColliderComponent>());

        // Undo
        CommandHistory::Undo();
        // The entity state was restored to before conversion
        EXPECT_FALSE(entity.HasComponent<RigidbodyComponent>());
        EXPECT_FALSE(entity.HasComponent<BoxColliderComponent>());

        // Redo
        CommandHistory::Redo();
        EXPECT_TRUE(entity.HasComponent<RigidbodyComponent>());
        EXPECT_TRUE(entity.HasComponent<BoxColliderComponent>());
    }

    TEST(GameplayPhysicsAutomations, SetupPlayerCharacter_CompleteRigging) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto scene = std::make_shared<Scene>();

        CharacterSetupSettings settings;
        settings.CharacterName = "HeroCharacter";
        settings.SpawnPosition = glm::vec3(10.0f, 2.0f, -5.0f);
        settings.MoveSpeed = 7.5f;

        Entity player = GameplayPhysicsAutomations::SetupPlayerCharacter(scene, settings, false);
        EXPECT_TRUE((bool)player);

        // 1. Tag & Transform
        EXPECT_EQ(player.GetComponent<TagComponent>().Tag, "HeroCharacter");
        EXPECT_NEAR(player.GetComponent<TransformComponent>().Translation.x, 10.0f, 0.001f);
        EXPECT_NEAR(player.GetComponent<TransformComponent>().Translation.y, 2.0f, 0.001f);
        EXPECT_NEAR(player.GetComponent<TransformComponent>().Translation.z, -5.0f, 0.001f);

        // 2. Character Controller & Capsule Collider
        EXPECT_TRUE(player.HasComponent<CharacterControllerComponent>());
        auto& cc = player.GetComponent<CharacterControllerComponent>();
        EXPECT_NEAR(cc.Mass, 75.0f, 0.01f);

        EXPECT_TRUE(player.HasComponent<CapsuleColliderComponent>());
        auto& cap = player.GetComponent<CapsuleColliderComponent>();
        EXPECT_NEAR(cap.Radius, 0.4f, 0.01f);
        EXPECT_NEAR(cap.Height, 1.8f, 0.01f);

        // 3. Camera Spring Arm
        EXPECT_TRUE(player.HasComponent<CameraSpringArmComponent>());
        auto& arm = player.GetComponent<CameraSpringArmComponent>();
        EXPECT_NEAR(arm.TargetArmLength, 3.5f, 0.01f);
        EXPECT_NEAR(arm.SocketOffset.y, 1.6f, 0.01f);
        EXPECT_TRUE(arm.DoCollisionTest);

        // 4. Movement Logic (PlayerControllerComponent & Blueprint & Script)
        EXPECT_TRUE(player.HasComponent<PlayerControllerComponent>());
        EXPECT_NEAR(player.GetComponent<PlayerControllerComponent>().MoveSpeed, 7.5f, 0.01f);

        EXPECT_TRUE(player.HasComponent<BlueprintComponent>());
        EXPECT_EQ(player.GetComponent<BlueprintComponent>().BlueprintName, "BP_ThirdPersonCharacter");

        EXPECT_TRUE(player.HasComponent<NativeScriptComponent>());
        EXPECT_EQ(player.GetComponent<NativeScriptComponent>().ScriptName, "ThirdPersonCharacterScript");

        // 5. Child Camera Entity
        Entity camChild = player.GetChild("HeroCharacter_Camera");
        EXPECT_TRUE((bool)camChild);
        EXPECT_TRUE(camChild.HasComponent<CameraComponent>());
        EXPECT_TRUE(camChild.GetComponent<CameraComponent>().Primary);
    }

    TEST(GameplayPhysicsAutomations, ThirdPersonCameraLookAndSpringArmUpdate) {
        auto scene = std::make_shared<Scene>();
        CharacterSetupSettings settings;
        settings.CharacterName = "PlayerChar";
        Entity player = GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, settings, false);

        EXPECT_TRUE(player.HasComponent<CameraSpringArmComponent>());
        auto& arm = player.GetComponent<CameraSpringArmComponent>();
        arm.EnableCameraLag = false; // Immediate for deterministic test

        Entity cam = player.GetChild("PlayerChar_Camera");
        ASSERT_TRUE((bool)cam);

        // Frame 1: initial arm position
        arm.Yaw = 0.0f;
        arm.Pitch = 0.0f;
        scene->UpdateCameraSpringArms(0.016f);

        auto camPos1 = cam.GetComponent<TransformComponent>().Translation;
        EXPECT_NEAR(camPos1.y, arm.SocketOffset.y, 0.05f);
        EXPECT_NEAR(camPos1.z, arm.TargetArmLength, 0.05f);

        // Frame 2: Rotate Yaw by 90 degrees -> camera should move to X axis
        arm.Yaw = 90.0f;
        scene->UpdateCameraSpringArms(0.016f);

        auto camPos2 = cam.GetComponent<TransformComponent>().Translation;
        EXPECT_NEAR(camPos2.x, arm.TargetArmLength, 0.05f);
        EXPECT_NEAR(camPos2.z, 0.0f, 0.05f);

        // Primary camera flag verification
        EXPECT_TRUE(cam.GetComponent<CameraComponent>().Primary);
    }

    TEST(GameplayPhysicsAutomations, OrientRotationToMovement_CharacterMovementComponent) {
        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("TestChar");
        auto& tc = entity.GetComponent<TransformComponent>();
        tc.Rotation = glm::vec3(0.0f);
        tc.SetRotation(glm::vec3(0.0f));

        auto& cmc = entity.AddComponent<CharacterMovementComponent>();
        cmc.OrientRotationToMovement = true;
        cmc.TurnSmoothing = 50.0f; // Fast convergence for test
        cmc.Acceleration = 1000.0f;
        cmc.WalkSpeed = 5.0f;

        // 1. Move Right (+X)
        MovementInput input;
        input.MoveDirection = glm::vec3(1.0f, 0.0f, 0.0f);
        for (int i = 0; i < 10; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        // Turning to +X should give yaw close to -pi/2 (-1.57 rad)
        EXPECT_NEAR(tc.Rotation.y, -glm::half_pi<float>(), 0.1f);
        glm::vec3 fwdRight = tc.GetForward();
        EXPECT_NEAR(fwdRight.x, 1.0f, 0.1f);
        EXPECT_NEAR(fwdRight.z, 0.0f, 0.1f);

        // 2. Move Forward (-Z)
        input.MoveDirection = glm::vec3(0.0f, 0.0f, -1.0f);
        for (int i = 0; i < 10; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        // Turning to -Z should give yaw close to 0.0
        EXPECT_NEAR(tc.Rotation.y, 0.0f, 0.1f);
        glm::vec3 fwdFwd = tc.GetForward();
        EXPECT_NEAR(fwdFwd.x, 0.0f, 0.1f);
        EXPECT_NEAR(fwdFwd.z, -1.0f, 0.1f);

        // 3. Move Left (-X)
        input.MoveDirection = glm::vec3(-1.0f, 0.0f, 0.0f);
        for (int i = 0; i < 10; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        // Turning to -X should give yaw close to +pi/2 (+1.57 rad)
        EXPECT_NEAR(tc.Rotation.y, glm::half_pi<float>(), 0.1f);
        glm::vec3 fwdLeft = tc.GetForward();
        EXPECT_NEAR(fwdLeft.x, -1.0f, 0.1f);
        EXPECT_NEAR(fwdLeft.z, 0.0f, 0.1f);

        // 4. Move Backward (+Z)
        input.MoveDirection = glm::vec3(0.0f, 0.0f, 1.0f);
        for (int i = 0; i < 10; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        // Turning to +Z should give yaw close to pi or -pi
        EXPECT_NEAR(std::abs(tc.Rotation.y), glm::pi<float>(), 0.1f);
        glm::vec3 fwdBwd = tc.GetForward();
        EXPECT_NEAR(fwdBwd.x, 0.0f, 0.1f);
        EXPECT_NEAR(fwdBwd.z, 1.0f, 0.1f);
    }

    TEST(GameplayPhysicsAutomations, NavMesh_AStarPathfindingAndObstacleAvoidance) {
        auto scene = std::make_shared<Scene>();

        // Place a solid wall obstacle in the center: from X = -2 to +2, Z = -2 to +2
        auto wall = scene->CreateEntity("StoneWall");
        auto& tc = wall.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 1.0f, 0.0f);
        tc.Scale = glm::vec3(1.0f);

        auto& box = wall.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(2.0f, 1.0f, 2.0f);

        auto& rb = wall.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Static;

        // Build NavMesh
        NavMeshBuildSettings settings;
        settings.CellSize = 0.5f;
        settings.AgentRadius = 0.5f;
        settings.Bounds.Min = glm::vec3(-15.0f, -2.0f, -15.0f);
        settings.Bounds.Max = glm::vec3(15.0f, 5.0f, 15.0f);

        NavMesh navMesh(settings);
        navMesh.Build(scene.get());

        EXPECT_GT(navMesh.GetWalkableNodeCount(), 0u);

        // Obstacle center (0, 0, 0) must be UNWALKABLE
        EXPECT_FALSE(navMesh.IsPointWalkable(glm::vec3(0.0f, 0.0f, 0.0f)));

        // Open areas must be WALKABLE
        EXPECT_TRUE(navMesh.IsPointWalkable(glm::vec3(-8.0f, 0.0f, 0.0f)));
        EXPECT_TRUE(navMesh.IsPointWalkable(glm::vec3(8.0f, 0.0f, 0.0f)));

        // Path from West (-8, 0, 0) to East (+8, 0, 0)
        auto path = navMesh.FindPath(glm::vec3(-8.0f, 0.0f, 0.0f), glm::vec3(8.0f, 0.0f, 0.0f));
        EXPECT_GE(path.size(), 2u);

        // Path must reach the goal
        EXPECT_NEAR(path.front().x, -8.0f, 0.6f);
        EXPECT_NEAR(path.back().x, 8.0f, 0.6f);

        // None of the waypoints may pass inside the obstacle bounding box [-2.0, 2.0]
        for (const auto& pt : path) {
            bool insideObstacle = (std::abs(pt.x) < 2.0f && std::abs(pt.z) < 2.0f);
            EXPECT_FALSE(insideObstacle) << "Waypoint (" << pt.x << ", " << pt.z << ") clipped into obstacle!";
        }
    }

    TEST(GameplayPhysicsAutomations, NavMesh_AutoBackgroundGenerationAndSceneDirty) {
        auto scene = std::make_shared<Scene>();

        auto& manager = NavMeshManager::Get();
        EXPECT_TRUE(manager.IsAutoGenerateEnabled());

        // Perform initial synchronous bake
        manager.BakeSync(scene);
        auto initialNavMesh = manager.GetNavMesh();
        EXPECT_NE(initialNavMesh, nullptr);
        uint32_t initialWalkable = initialNavMesh->GetWalkableNodeCount();

        // Add a new obstacle entity (simulates user dragging an obstacle in viewport)
        auto newObstacle = scene->CreateEntity("NewObstacle");
        newObstacle.GetComponent<TransformComponent>().Translation = glm::vec3(5.0f, 1.0f, 5.0f);
        newObstacle.GetComponent<TransformComponent>().Scale = glm::vec3(3.0f, 2.0f, 3.0f);
        newObstacle.AddComponent<BoxColliderComponent>().Size = glm::vec3(1.5f, 1.0f, 1.5f);

        // Notify scene dirty
        manager.NotifySceneChanged(scene);

        // Simulate frame update passing debounce threshold (0.15s)
        manager.Update(scene, 0.2f);

        // Wait for background worker thread to finish bake (with timeout)
        int timeoutMs = 2000;
        while ((manager.IsBaking() || manager.GetNavMesh() == initialNavMesh) && timeoutMs > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            timeoutMs -= 20;
        }

        auto updatedNavMesh = manager.GetNavMesh();
        EXPECT_NE(updatedNavMesh, nullptr);
        // The newly added obstacle should make (5, 0, 5) unwalkable!
        EXPECT_FALSE(updatedNavMesh->IsPointWalkable(glm::vec3(5.0f, 0.0f, 5.0f)));
    }

    TEST(GameplayPhysicsAutomations, NavMesh_RotatedWallObstacle) {
        auto scene = std::make_shared<Scene>();

        // Place a wall obstacle rotated 90 degrees around Y:
        // Local size: X half-extent = 4.0, Z half-extent = 0.5 (long along X)
        // Rotated 90 deg: X half-extent = 0.5, Z half-extent = 4.0 (long along Z)
        auto wall = scene->CreateEntity("RotatedWall");
        auto& tc = wall.GetComponent<TransformComponent>();
        tc.Translation = glm::vec3(0.0f, 1.0f, 0.0f);
        tc.SetRotation(glm::vec3(0.0f, glm::radians(90.0f), 0.0f));

        auto& box = wall.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(4.0f, 1.0f, 0.5f);

        NavMeshBuildSettings settings;
        settings.CellSize = 0.5f;
        settings.AgentRadius = 0.5f;
        settings.Bounds.Min = glm::vec3(-10.0f, -2.0f, -10.0f);
        settings.Bounds.Max = glm::vec3(10.0f, 5.0f, 10.0f);

        NavMesh navMesh(settings);
        navMesh.Build(scene.get());

        // (0, 0, 2.5) lies directly inside the rotated wall (along Z) -> UNWALKABLE
        EXPECT_FALSE(navMesh.IsPointWalkable(glm::vec3(0.0f, 0.0f, 2.5f)));

        // (2.5, 0, 0) is well outside the rotated wall (which now only spans X in [-1.0, 1.0]) -> WALKABLE
        EXPECT_TRUE(navMesh.IsPointWalkable(glm::vec3(2.5f, 0.0f, 0.0f)));
    }

    TEST(GameplayPhysicsAutomations, NavMesh_HierarchyParentOffset) {
        auto scene = std::make_shared<Scene>();

        // Parent entity (e.g. Room / Prefab) at (6, 0, 6)
        auto parent = scene->CreateEntity("RoomPrefab");
        parent.GetComponent<TransformComponent>().Translation = glm::vec3(6.0f, 0.0f, 6.0f);

        // Child wall entity at local offset (0, 1, 0)
        auto childWall = scene->CreateEntity("Pillar");
        childWall.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.0f, 0.0f);
        auto& box = childWall.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(1.0f, 1.0f, 1.0f);

        scene->ParentEntity(childWall, parent);

        NavMeshBuildSettings settings;
        settings.CellSize = 0.5f;
        settings.AgentRadius = 0.5f;
        settings.Bounds.Min = glm::vec3(-10.0f, -2.0f, -10.0f);
        settings.Bounds.Max = glm::vec3(10.0f, 5.0f, 10.0f);

        NavMesh navMesh(settings);
        navMesh.Build(scene.get());

        // In world space, child obstacle is at (6, 1, 6) -> UNWALKABLE
        EXPECT_FALSE(navMesh.IsPointWalkable(glm::vec3(6.0f, 0.0f, 6.0f)));

        // Origin (0, 0, 0) has no obstacle -> WALKABLE
        EXPECT_TRUE(navMesh.IsPointWalkable(glm::vec3(0.0f, 0.0f, 0.0f)));
    }

    TEST(GameplayPhysicsAutomations, NavMesh_ElevatedGroundPlane) {
        auto scene = std::make_shared<Scene>();

        // Create an elevated ground entity at Y = 3.0, half-thickness 0.5 -> top at Y = 3.5
        auto ground = scene->CreateEntity("Ground_Roof");
        ground.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 3.0f, 0.0f);
        auto& box = ground.AddComponent<BoxColliderComponent>();
        box.Size = glm::vec3(10.0f, 0.5f, 10.0f);

        NavMeshBuildSettings settings;
        settings.CellSize = 0.5f;
        settings.AgentRadius = 0.5f;
        settings.Bounds.Min = glm::vec3(-8.0f, -1.0f, -8.0f);
        settings.Bounds.Max = glm::vec3(8.0f, 10.0f, 8.0f);

        NavMesh navMesh(settings);
        navMesh.Build(scene.get());

        // Verify walkable nodes picked up the elevated floor height (Y = 3.5)
        for (const auto& node : navMesh.GetNodes()) {
            if (node.Walkable) {
                EXPECT_NEAR(node.Position.y, 3.5f, 0.01f);
            }
        }

        // Path waypoints should also sit on the elevated floor
        auto path = navMesh.FindPath(glm::vec3(-4.0f, 3.5f, 0.0f), glm::vec3(4.0f, 3.5f, 0.0f));
        ASSERT_GE(path.size(), 2u);
        for (const auto& pt : path) {
            EXPECT_NEAR(pt.y, 3.5f, 0.01f);
        }
    }

    TEST(GameplayPhysicsAutomations, EnsureThirdPersonBlueprintAsset_ContainsSprintStaminaAndVars) {
        std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "EngivixTest_BPAsset";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        std::string bpPath = GameplayPhysicsAutomations::EnsureThirdPersonBlueprintAsset(tempDir.string());
        EXPECT_FALSE(bpPath.empty());

        auto bpAsset = CreateRef<BlueprintAsset>();
        bool ok = BlueprintSerializer::Deserialize(bpPath, bpAsset);
        ASSERT_TRUE(ok);

        // Check required variables
        bool hasWalk = false, hasSprint = false, hasStamina = false, hasMaxStamina = false, hasIsSprinting = false;
        for (const auto& var : bpAsset->Variables) {
            if (var.Name == "WalkSpeed") hasWalk = true;
            if (var.Name == "SprintSpeed") hasSprint = true;
            if (var.Name == "Stamina") hasStamina = true;
            if (var.Name == "MaxStamina") hasMaxStamina = true;
            if (var.Name == "IsSprinting") hasIsSprinting = true;
        }
        EXPECT_TRUE(hasWalk);
        EXPECT_TRUE(hasSprint);
        EXPECT_TRUE(hasStamina);
        EXPECT_TRUE(hasMaxStamina);
        EXPECT_TRUE(hasIsSprinting);

        // Check EditorData has the sprint node and LeftShift input
        EXPECT_NE(bpAsset->EditorData.find("character_sprint"), std::string::npos);
        EXPECT_NE(bpAsset->EditorData.find("LeftShift"), std::string::npos);
        EXPECT_NE(bpAsset->EditorData.find("node_sprint_stamina"), std::string::npos);

        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(GameplayPhysicsAutomations, SprintAndStamina_BlueprintVMExecution) {
        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("SprintChar");
        auto& pctrl = entity.AddComponent<PlayerControllerComponent>();
        pctrl.MoveSpeed = 5.5f;

        auto& attrs = entity.AddComponent<AttributeSetComponent>();
        attrs.SetBaseValue("Stamina", 100.0f);
        attrs.SetBaseValue("MaxStamina", 100.0f);
        entity.AddComponent<GameplayTagComponent>();

        auto graph = std::make_shared<RuntimeGraph>();

        // Event Tick
        RuntimeNode tickNode;
        tickNode.Id = "tick";
        tickNode.NodeType = "event_tick";
        tickNode.OutputPins.push_back({"tick_out_exec", "Exec", "Flow", "", RuntimePinDirection::Output, false, false, "", {{"sprint", "Exec"}}});
        tickNode.OutputPins.push_back({"tick_out_dt", "Delta Seconds", "Float", "1.0", RuntimePinDirection::Output, false, false, "", {{"sprint", "DeltaTime"}}});
        graph->Nodes[tickNode.Id] = tickNode;

        // Character Sprint Node
        RuntimeNode sprintNode;
        sprintNode.Id = "sprint";
        sprintNode.NodeType = "character_sprint";
        sprintNode.InputPins.push_back({"sprint_in_exec", "Exec", "Flow", "", RuntimePinDirection::Input, false, false, "", {{"tick", "Exec"}}});
        sprintNode.InputPins.push_back({"sprint_in_target", "Target", "Object", "", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_wants", "WantsSprint", "Bool", "true", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_ismoving", "IsMoving", "Bool", "true", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_walk", "WalkSpeed", "Float", "5.5", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_sprint", "SprintSpeed", "Float", "9.5", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_drain", "DrainRate", "Float", "25.0", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_regen", "RegenRate", "Float", "20.0", RuntimePinDirection::Input, false, false, "", {}});
        sprintNode.InputPins.push_back({"sprint_in_dt", "DeltaTime", "Float", "1.0", RuntimePinDirection::Input, false, false, "", {{"tick", "Delta Seconds"}}});

        sprintNode.OutputPins.push_back({"sprint_out_exec", "Exec", "Flow", "", RuntimePinDirection::Output, false, false, "", {}});
        sprintNode.OutputPins.push_back({"sprint_out_speed", "CurrentSpeed", "Float", "0.0", RuntimePinDirection::Output, false, false, "", {}});
        sprintNode.OutputPins.push_back({"sprint_out_issprinting", "IsSprinting", "Bool", "false", RuntimePinDirection::Output, false, false, "", {}});
        sprintNode.OutputPins.push_back({"sprint_out_stam", "Stamina", "Float", "100.0", RuntimePinDirection::Output, false, false, "", {}});
        sprintNode.OutputPins.push_back({"sprint_out_ratio", "StaminaRatio", "Float", "1.0", RuntimePinDirection::Output, false, false, "", {}});
        graph->Nodes[sprintNode.Id] = sprintNode;

        std::vector<BlueprintVariable> vars = {
            BlueprintVariable{ UUID(), "Stamina", BlueprintVariableType::Float, "100.0" },
            BlueprintVariable{ UUID(), "MaxStamina", BlueprintVariableType::Float, "100.0" }
        };
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(graph.get(), vars);
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir, entity, scene.get());

        // Frame 1 (dt = 1.0s): WantsSprint=true, IsMoving=true
        // Stamina should drain from 100.0 to 75.0 (drainRate = 25.0/s)
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 1.0f });

        EXPECT_NEAR(attrs.GetCurrentValue("Stamina"), 75.0f, 0.1f);
        EXPECT_NEAR(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, "Stamina", 0.0f)), 75.0f, 0.1f);
        EXPECT_TRUE(pctrl.IsSprinting);
        EXPECT_NEAR(pctrl.MoveSpeed, 9.5f, 0.1f);

        // Frame 2, 3, 4 (total 3s more of sprinting -> 75 - 75 = 0.0 stamina -> EXHAUSTION!)
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 1.0f });
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 1.0f });
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_tick", { 1.0f });

        EXPECT_NEAR(attrs.GetCurrentValue("Stamina"), 0.0f, 0.1f);
        // Exhausted: player MUST drop back to walk speed 5.5 and stop sprinting
        EXPECT_FALSE(pctrl.IsSprinting);
        EXPECT_NEAR(pctrl.MoveSpeed, 5.5f, 0.1f);

        // Frame 5: WantsSprint=false -> player stops sprinting, regenerates stamina
        graph->Nodes["sprint"].InputPins[2].DefaultValue = "false"; // WantsSprint = false
        graph->Nodes["sprint"].InputPins[2].CachedDefaultVariant.reset();
        auto ir2 = BlueprintIRBuilder::BuildFromRuntimeGraph(graph.get(), vars);
        // Preserve Stamina/MaxStamina slots from ctx
        BlueprintFiberVM::SetVariable(ctx, *ir2, "Stamina", BlueprintFiberVM::GetVariable(ctx, *ir, "Stamina", 0.0f));
        BlueprintFiberVM::SetVariable(ctx, *ir2, "MaxStamina", 100.0f);
        ctx.OutputPinValues.resize(ir2->OutputPins.size(), 0.0f);
        ctx.OutputPinEpoch.resize(ir2->OutputPins.size(), 0);
        BlueprintFiberVM::ExecuteEvent(ctx, *ir2, "event_tick", { 1.0f }); // 1.0s of regen at 20.0/s -> stamina = 20.0f
        EXPECT_NEAR(attrs.GetCurrentValue("Stamina"), 20.0f, 0.1f);
        EXPECT_FALSE(pctrl.IsSprinting);
        EXPECT_NEAR(pctrl.MoveSpeed, 5.5f, 0.1f);

        BlueprintFiberVM::ExecuteEvent(ctx, *ir2, "event_tick", { 1.0f }); // 2nd sec -> stamina = 40.0f
        EXPECT_NEAR(attrs.GetCurrentValue("Stamina"), 40.0f, 0.1f);
    }

    TEST(GameplayPhysicsAutomations, CharacterMovementComponent_SprintSpeedTransition) {
        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("CMC_Char");
        auto& cmc = entity.AddComponent<CharacterMovementComponent>();
        cmc.WalkSpeed = 5.5f;
        cmc.SprintSpeed = 9.5f;
        cmc.Acceleration = 50.0f;

        MovementInput input;
        input.MoveDirection = glm::vec3(0.0f, 0.0f, -1.0f);
        input.WantsSprint = false;

        // Walk for 1.0s
        for (int i = 0; i < 20; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        EXPECT_NEAR(cmc.GetCurrentHorizontalSpeed(), 5.5f, 0.2f);

        // Sprint for 1.0s
        input.WantsSprint = true;
        for (int i = 0; i < 20; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        EXPECT_NEAR(cmc.GetCurrentHorizontalSpeed(), 9.5f, 0.2f);

        // Release sprint -> back to walk speed
        input.WantsSprint = false;
        for (int i = 0; i < 20; ++i) {
            cmc.UpdateMovement(0.05f, input, scene.get(), entity);
        }
        EXPECT_NEAR(cmc.GetCurrentHorizontalSpeed(), 5.5f, 0.2f);
    }

    TEST(GameplayPhysicsAutomations, PlayerHUD_DeserializationAndHierarchy) {
        std::string jsonStr = GameplayPhysicsAutomations::GetDefaultPlayerHUDJSON();
        Ref<IGUIWidget> root = IGUISerializer::Deserialize(jsonStr);
        ASSERT_NE(root, nullptr);
        EXPECT_EQ(root->GetName(), "PlayerHUD");

        // Verify Health Label & Bar
        auto healthLabel = root->FindChild<IGUIText>("HealthLabel");
        ASSERT_NE(healthLabel, nullptr);
        EXPECT_EQ(healthLabel->GetText(), "HEALTH");
        EXPECT_EQ(healthLabel->GetAnchor(), "BottomLeft");

        auto healthBar = root->FindChild<IGUIProgressBar>("HealthBar");
        ASSERT_NE(healthBar, nullptr);
        EXPECT_EQ(healthBar->GetBindPath(), "Player.HealthRatio");
        EXPECT_FLOAT_EQ(healthBar->GetValue(), 1.0f);
        EXPECT_EQ(healthBar->GetAnchor(), "BottomLeft");
        EXPECT_NEAR(healthBar->GetSize().x, 260.0f, 0.01f);
        EXPECT_NEAR(healthBar->GetSize().y, 16.0f, 0.01f);

        // Verify Stamina Label & Bar
        auto staminaLabel = root->FindChild<IGUIText>("StaminaLabel");
        ASSERT_NE(staminaLabel, nullptr);
        EXPECT_EQ(staminaLabel->GetText(), "STAMINA");
        EXPECT_EQ(staminaLabel->GetAnchor(), "BottomLeft");

        auto staminaBar = root->FindChild<IGUIProgressBar>("StaminaBar");
        ASSERT_NE(staminaBar, nullptr);
        EXPECT_EQ(staminaBar->GetBindPath(), "Player.StaminaRatio");
        EXPECT_FLOAT_EQ(staminaBar->GetValue(), 1.0f);
        EXPECT_EQ(staminaBar->GetAnchor(), "BottomLeft");
        EXPECT_NEAR(staminaBar->GetSize().x, 220.0f, 0.01f);
        EXPECT_NEAR(staminaBar->GetSize().y, 12.0f, 0.01f);

        // Verify Crosshair Image
        auto crosshair = root->FindChild<IGUIImage>("Crosshair");
        ASSERT_NE(crosshair, nullptr);
        EXPECT_EQ(crosshair->GetTexturePath(), "crosshair");
        EXPECT_EQ(crosshair->GetAnchor(), "Center");
        EXPECT_NEAR(crosshair->GetOffset().x, -12.0f, 0.01f);
        EXPECT_NEAR(crosshair->GetOffset().y, -12.0f, 0.01f);
        EXPECT_NEAR(crosshair->GetSize().x, 24.0f, 0.01f);
        EXPECT_NEAR(crosshair->GetSize().y, 24.0f, 0.01f);
    }

    TEST(GameplayPhysicsAutomations, PlayerHUD_DynamicDataBindingAndSetup) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto scene = std::make_shared<Scene>();

        CharacterSetupSettings settings;
        settings.CharacterName = "HUD_Hero";
        settings.EnableHUD = true;

        Entity player = GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, settings, false);
        ASSERT_TRUE((bool)player);
        EXPECT_TRUE(player.HasComponent<UIComponent>());
        auto& ui = player.GetComponent<UIComponent>();
        EXPECT_EQ(ui.Space, EUISpace::ScreenSpace);
        EXPECT_FALSE(ui.SerializedUI.empty());

        // Start runtime to instantiate scripts and inflate UI
        scene->OnRuntimeStart();

        EXPECT_NE(ui.IGUIRoot, nullptr);
        auto healthBar = ui.IGUIRoot->FindChild<IGUIProgressBar>("HealthBar");
        auto staminaBar = ui.IGUIRoot->FindChild<IGUIProgressBar>("StaminaBar");
        ASSERT_NE(healthBar, nullptr);
        ASSERT_NE(staminaBar, nullptr);

        // Initially 100% health & 100% stamina
        EXPECT_FLOAT_EQ(healthBar->GetValue(), 1.0f);
        EXPECT_FLOAT_EQ(staminaBar->GetValue(), 1.0f);

        // Simulate taking damage & draining stamina
        auto& attrs = player.GetComponent<AttributeSetComponent>();
        attrs.SetBaseValue("Health", 60.0f);
        attrs.SetBaseValue("Stamina", 45.0f);
        if (player.HasComponent<CombatComponent>()) {
            player.GetComponent<CombatComponent>().Health = 60.0f;
        }

        // Update scene runtime (ticks scripts and updates UIEngine bindings)
        scene->UpdateRuntime(0.016f);

        EXPECT_NEAR(healthBar->GetValue(), 0.6f, 0.01f);
        EXPECT_NEAR(staminaBar->GetValue(), 0.45f, 0.01f);

        scene->OnRuntimeStop();
    }

    TEST(GameplayPhysicsAutomations, PlayerHUD_EnsureAssetCreatedOnDisk) {
        std::string path = GameplayPhysicsAutomations::EnsurePlayerHUDAsset();
        EXPECT_FALSE(path.empty());
        EXPECT_TRUE(std::filesystem::exists(path));
    }

    TEST(GameplayPhysicsAutomations, Playground_StairsAndPlatformingSetup) {
        auto scene = std::make_shared<Scene>();

        PlaygroundSetupSettings settings;
        settings.Origin = glm::vec3(0.0f, 0.0f, 0.0f);
        GameplayPhysicsAutomations::SetupPlatformerPlayground(scene, settings, false);

        // 1. Verify Stairs (8 steps)
        for (int i = 1; i <= 8; ++i) {
            std::string name = "Stair_Step_" + std::to_string(i);
            Entity step = scene->FindEntityByTag(name);
            ASSERT_TRUE((bool)step) << "Failed to find " << name;
            EXPECT_TRUE(step.HasComponent<BoxColliderComponent>());
            EXPECT_TRUE(step.HasComponent<RigidbodyComponent>());
            auto& rb = step.GetComponent<RigidbodyComponent>();
            EXPECT_EQ(rb.Type, RigidbodyComponent::BodyType::Static);

            auto& tc = step.GetComponent<TransformComponent>();
            auto& bc = step.GetComponent<BoxColliderComponent>();

            // Step riser height must be <= CharacterController MaxStepHeight (0.45m)
            float stepThickness = tc.Scale.y;
            EXPECT_LE(stepThickness, 0.45f);
            EXPECT_NEAR(stepThickness, 0.25f, 0.01f);
        }

        // 2. Verify Elevated Terrace
        Entity terrace = scene->FindEntityByTag("Elevated_Terrace");
        ASSERT_TRUE((bool)terrace);
        EXPECT_TRUE(terrace.HasComponent<BoxColliderComponent>());
        EXPECT_NEAR(terrace.GetComponent<TransformComponent>().Translation.y, 3.3f, 0.1f);

        // 3. Verify Incline Ramp
        Entity ramp = scene->FindEntityByTag("Incline_Ramp");
        ASSERT_TRUE((bool)ramp);
        EXPECT_TRUE(ramp.HasComponent<BoxColliderComponent>());
        auto& rampTc = ramp.GetComponent<TransformComponent>();
        // Check rotation angle is within MaxSlopeAngle (45 deg = 0.785 rad)
        EXPECT_LE(std::abs(rampTc.Rotation.x), 0.785f);
        EXPECT_NEAR(std::abs(rampTc.Rotation.x), 0.3805f, 0.05f);

        // 4. Verify Jumping Platforms & Summit
        Entity p1 = scene->FindEntityByTag("Jump_Platform_1");
        Entity p2 = scene->FindEntityByTag("Jump_Platform_2");
        Entity p3 = scene->FindEntityByTag("Jump_Platform_3");
        Entity pGoal = scene->FindEntityByTag("Jump_Platform_Goal");
        Entity beacon = scene->FindEntityByTag("Summit_Beacon");
        ASSERT_TRUE((bool)p1);
        ASSERT_TRUE((bool)p2);
        ASSERT_TRUE((bool)p3);
        ASSERT_TRUE((bool)pGoal);
        ASSERT_TRUE((bool)beacon);

        // Ascending elevation
        EXPECT_LT(p1.GetComponent<TransformComponent>().Translation.y, p2.GetComponent<TransformComponent>().Translation.y);
        EXPECT_LT(p2.GetComponent<TransformComponent>().Translation.y, p3.GetComponent<TransformComponent>().Translation.y);
        EXPECT_LT(p3.GetComponent<TransformComponent>().Translation.y, pGoal.GetComponent<TransformComponent>().Translation.y);

        // 5. Verify Pushable Dynamic Crates
        Entity crateGround = scene->FindEntityByTag("Pushable_Crate_Ground");
        Entity crateTowerBase = scene->FindEntityByTag("Pushable_Crate_Tower_Base");
        Entity crateTowerTop = scene->FindEntityByTag("Pushable_Crate_Tower_Top");
        Entity crateHeavy = scene->FindEntityByTag("Pushable_Crate_Heavy");
        Entity crateTerrace = scene->FindEntityByTag("Pushable_Crate_Terrace");

        ASSERT_TRUE((bool)crateGround);
        ASSERT_TRUE((bool)crateTowerBase);
        ASSERT_TRUE((bool)crateTowerTop);
        ASSERT_TRUE((bool)crateHeavy);
        ASSERT_TRUE((bool)crateTerrace);

        EXPECT_EQ(crateGround.GetComponent<RigidbodyComponent>().Type, RigidbodyComponent::BodyType::Dynamic);
        EXPECT_TRUE(crateGround.GetComponent<RigidbodyComponent>().GravityEnabled);
        EXPECT_GT(crateGround.GetComponent<RigidbodyComponent>().Mass, 0.0f);
        EXPECT_EQ(crateHeavy.GetComponent<RigidbodyComponent>().Type, RigidbodyComponent::BodyType::Dynamic);
        EXPECT_GE(crateHeavy.GetComponent<RigidbodyComponent>().Mass, 40.0f);

        // 6. Verify Hurdles & Slalom
        Entity hurdle1 = scene->FindEntityByTag("Hurdle_Barrier_1");
        Entity hurdle2 = scene->FindEntityByTag("Hurdle_Barrier_2");
        Entity slalom1 = scene->FindEntityByTag("Slalom_Pillar_1");
        Entity slalom2 = scene->FindEntityByTag("Slalom_Pillar_2");
        Entity slalom3 = scene->FindEntityByTag("Slalom_Pillar_3");

        ASSERT_TRUE((bool)hurdle1);
        ASSERT_TRUE((bool)hurdle2);
        ASSERT_TRUE((bool)slalom1);
        ASSERT_TRUE((bool)slalom2);
        ASSERT_TRUE((bool)slalom3);
        EXPECT_TRUE(hurdle1.HasComponent<BoxColliderComponent>());
        // Hurdle height should be > MaxStepHeight (0.45) so player must jump over it
        EXPECT_GT(hurdle1.GetComponent<TransformComponent>().Scale.y, 0.45f);
    }

    TEST(GameplayPhysicsAutomations, Playground_PushableCratePhysicsSimulation) {
        auto scene = std::make_shared<Scene>();

        // Static ground
        Entity ground = scene->CreateEntity("Ground");
        ground.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        ground.GetComponent<TransformComponent>().Scale = { 20.0f, 1.0f, 20.0f };
        auto& gbc = ground.AddComponent<BoxColliderComponent>();
        gbc.Size = { 10.0f, 0.5f, 10.0f };
        auto& grb = ground.AddComponent<RigidbodyComponent>();
        grb.Type = RigidbodyComponent::BodyType::Static;

        // Dynamic pushable crate
        Entity crate = scene->CreateEntity("TestCrate");
        crate.GetComponent<TransformComponent>().Translation = { 0.0f, 1.5f, 0.0f };
        crate.GetComponent<TransformComponent>().Scale = { 1.0f, 1.0f, 1.0f };
        auto& cbc = crate.AddComponent<BoxColliderComponent>();
        cbc.Size = { 0.5f, 0.5f, 0.5f };
        auto& crb = crate.AddComponent<RigidbodyComponent>();
        crb.Type = RigidbodyComponent::BodyType::Dynamic;
        crb.Mass = 15.0f;
        crb.GravityEnabled = true;

        scene->OnRuntimeStart();

        // Simulate falling onto the ground under gravity
        for (int i = 0; i < 20; ++i) {
            scene->UpdateRuntime(0.016f);
        }

        // Crate should settle near y = 1.0 (ground top surface 0.5 + crate half extent 0.5)
        float settledY = crate.GetComponent<TransformComponent>().Translation.y;
        EXPECT_NEAR(settledY, 1.0f, 0.15f);

        scene->OnRuntimeStop();
    }

    TEST(GameplayPhysicsAutomations, TwoWayPhysics_InnerRigidBodyRaycastAndDetection) {
        auto scene = std::make_shared<Scene>();

        Entity character = scene->CreateEntity("PlayerHero");
        character.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        auto& cc = character.AddComponent<CharacterControllerComponent>();
        cc.EnableInnerRigidBody = true;
        cc.InnerBodyFraction = 0.9f;

        auto& caps = character.AddComponent<CapsuleColliderComponent>();
        caps.Radius = 0.4f;
        caps.Height = 1.8f;

        scene->OnRuntimeStart();

        // 1. Verify inner body was created in the physics system
        EXPECT_NE(cc.RuntimeInnerBodyID, 0xffffffff);

        // 2. Raycast from outside towards the player capsule should hit the inner rigid body!
        auto& pw = scene->GetRegistry().ctx().get<PhysicsWorld>();
        HitResult hit = pw.Raycast({ 5.0f, 1.0f, 0.0f }, { -1.0f, 0.0f, 0.0f }, 10.0f);
        EXPECT_TRUE(hit.Hit);
        EXPECT_EQ(hit.EntityID, (uint32_t)character.GetHandle());

        scene->OnRuntimeStop();
        EXPECT_EQ(cc.RuntimeInnerBodyID, 0xffffffff);
    }

    TEST(GameplayPhysicsAutomations, TwoWayPhysics_HeavyBoulderKnocksBackPlayer) {
        auto scene = std::make_shared<Scene>();

        // Static ground
        Entity ground = scene->CreateEntity("Ground");
        ground.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        auto& gbc = ground.AddComponent<BoxColliderComponent>();
        gbc.Size = { 50.0f, 0.5f, 50.0f };
        auto& grb = ground.AddComponent<RigidbodyComponent>();
        grb.Type = RigidbodyComponent::BodyType::Static;

        // Player (75kg) at (0, 1.0, 0)
        Entity player = scene->CreateEntity("Player");
        player.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        auto& cc = player.AddComponent<CharacterControllerComponent>();
        cc.Mass = 75.0f;
        cc.EnableInnerRigidBody = true;
        cc.EnableTwoWayPush = true;
        auto& caps = player.AddComponent<CapsuleColliderComponent>();
        caps.Radius = 0.4f;
        caps.Height = 1.8f;

        // Heavy boulder (500kg) at (3.0, 1.0, 0) rolling towards player at (-8, 0, 0)
        Entity boulder = scene->CreateEntity("HeavyBoulder");
        boulder.GetComponent<TransformComponent>().Translation = { 3.0f, 1.0f, 0.0f };
        auto& bbc = boulder.AddComponent<BoxColliderComponent>();
        bbc.Size = { 0.8f, 0.8f, 0.8f };
        auto& brb = boulder.AddComponent<RigidbodyComponent>();
        brb.Type = RigidbodyComponent::BodyType::Dynamic;
        brb.Mass = 500.0f;
        brb.LinearDamping = 0.0f;

        scene->OnRuntimeStart();

        auto& pw = scene->GetRegistry().ctx().get<PhysicsWorld>();
        pw.SetLinearVelocity((uint32_t)boulder.GetHandle(), { -8.0f, 0.0f, 0.0f });

        // Simulate 25 physics steps
        for (int i = 0; i < 25; ++i) {
            scene->UpdateRuntime(0.016f);
        }

        // The heavy 500kg boulder should have pushed the player backward (negative X)
        float playerX = player.GetComponent<TransformComponent>().Translation.x;
        EXPECT_LT(playerX, -0.2f);

        scene->OnRuntimeStop();
    }

    TEST(GameplayPhysicsAutomations, TwoWayPhysics_AddLinearImpulseAppliesToCharacter) {
        auto scene = std::make_shared<Scene>();

        Entity player = scene->CreateEntity("Hero");
        player.GetComponent<TransformComponent>().Translation = { 0.0f, 1.0f, 0.0f };
        auto& cc = player.AddComponent<CharacterControllerComponent>();
        cc.Mass = 100.0f;
        auto& caps = player.AddComponent<CapsuleColliderComponent>();
        caps.Radius = 0.4f;
        caps.Height = 1.8f;

        scene->OnRuntimeStart();

        auto& pw = scene->GetRegistry().ctx().get<PhysicsWorld>();
        // Add impulse of 500 N*s in Z direction -> should produce 5 m/s velocity (500 / 100)
        pw.AddLinearImpulse((uint32_t)player.GetHandle(), { 0.0f, 0.0f, 500.0f });

        glm::vec3 vel = pw.GetCharacterLinearVelocity((uint32_t)player.GetHandle());
        EXPECT_NEAR(vel.z, 5.0f, 0.01f);

        scene->OnRuntimeStop();
    }

    TEST(GameplayPhysicsAutomations, ActiveProjectRouting_WritesBlueprintAndHUDToProjectContent) {
        std::filesystem::path tempProj = std::filesystem::temp_directory_path() / "Engivix_ActiveProjRoutingTest";
        std::filesystem::remove_all(tempProj);
        std::filesystem::create_directories(tempProj / "Content");

        struct ScopedRoot {
            std::string Prev;
            explicit ScopedRoot(const std::string& p) : Prev(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
            }
            ~ScopedRoot() { VFS::SetActiveProjectRoot(Prev); }
        } guard(tempProj.string());

        AssetHandle bpHandle = 0;
        std::string bpPath = GameplayPhysicsAutomations::EnsureThirdPersonBlueprintAsset("", &bpHandle);
        std::string hudPath = GameplayPhysicsAutomations::EnsurePlayerHUDAsset("");

        std::filesystem::path expectedBp = std::filesystem::weakly_canonical(tempProj / "Content" / "Blueprints" / "BP_ThirdPersonCharacter.exbp");
        std::filesystem::path expectedHud = std::filesystem::weakly_canonical(tempProj / "Content" / "UI" / "PlayerHUD.exui");
        EXPECT_EQ(std::filesystem::weakly_canonical(bpPath), expectedBp);
        EXPECT_EQ(std::filesystem::weakly_canonical(hudPath), expectedHud);
        EXPECT_TRUE(std::filesystem::exists(expectedBp));
        EXPECT_TRUE(std::filesystem::exists(expectedHud));
        EXPECT_NE((uint64_t)bpHandle, 0ULL);

        auto scene = std::make_shared<Scene>();
        CharacterSetupSettings charSettings;
        Entity hero = GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, charSettings, false);
        ASSERT_TRUE((bool)hero);
        ASSERT_TRUE(hero.HasComponent<UIComponent>());
        EXPECT_EQ(hero.GetComponent<UIComponent>().AssetPath, "Content/UI/PlayerHUD.exui");

        std::filesystem::remove_all(tempProj);
    }

    TEST(GameplayPhysicsAutomations, RollingCube_TorqueJumpAndSpringArmFollows) {
        std::filesystem::path tempProj = std::filesystem::temp_directory_path() / "engivix_rolling_cube_test";
        std::filesystem::remove_all(tempProj);
        std::filesystem::create_directories(tempProj / "Scripts");

        std::filesystem::path luaPath = tempProj / "Scripts" / "RollTest.lua";
        {
            std::ofstream sf(luaPath);
            sf << R"(
                g_SelfId = nil
                g_WasGrounded = false
                g_Jumped = false
                g_MaxAngSpeed = 0.0
                function OnCreate()
                    g_SelfId = GetSelfEntityID()
                    if g_SelfId then
                        SetPrimitiveMesh(g_SelfId, "Sphere")
                    end
                end
                function OnUpdate(dt)
                    if not g_SelfId then return end
                    local grounded = Physics.IsGrounded(g_SelfId)
                    if grounded then
                        g_WasGrounded = true
                        Physics.AddTorque(g_SelfId, -30.0, 0.0, 0.0)
                        Physics.AddForce(g_SelfId, 0.0, 0.0, -14.0)
                        if not g_Jumped then
                            Physics.ApplyImpulse(g_SelfId, 0.0, 8.0, 0.0)
                            g_Jumped = true
                        end
                    end
                    local wx, wy, wz = Physics.GetAngularVelocity(g_SelfId)
                    local spd = math.sqrt(wx*wx + wy*wy + wz*wz)
                    if spd > g_MaxAngSpeed then g_MaxAngSpeed = spd end
                end
            )";
        }

        struct ScopedRoot {
            std::string Prev;
            explicit ScopedRoot(const std::string& p) : Prev(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
            }
            ~ScopedRoot() { VFS::SetActiveProjectRoot(Prev); }
        } rootGuard(tempProj.string());

        ScriptEngine::Init();
        auto scene = std::make_shared<Scene>();

        Entity ground = scene->CreateEntity("Ground");
        ground.GetComponent<TransformComponent>().Translation = { 0.0f, -0.5f, 0.0f };
        ground.GetComponent<TransformComponent>().Scale = { 40.0f, 1.0f, 40.0f };
        auto& gbc = ground.AddComponent<BoxColliderComponent>();
        gbc.Size = { 0.5f, 0.5f, 0.5f };
        gbc.Friction = 0.95f;

        Entity cube = scene->CreateEntity("RollingCube");
        cube.GetComponent<TransformComponent>().Translation = { 0.0f, 0.65f, 0.0f };
        auto& rb = cube.AddComponent<RigidbodyComponent>();
        rb.Type = RigidbodyComponent::BodyType::Dynamic;
        rb.Mass = 1.5f;
        rb.FixedRotation = false;
        auto& cbc = cube.AddComponent<BoxColliderComponent>();
        cbc.Size = { 0.5f, 0.5f, 0.5f };
        cbc.Friction = 0.95f;

        auto& arm = cube.AddComponent<CameraSpringArmComponent>();
        arm.TargetArmLength = 7.0f;
        arm.EnableCameraLag = true;
        arm.CameraLagSpeed = 8.0f;
        arm.Pitch = -20.0f;
        arm.InheritPitch = false;
        arm.InheritYaw = false;
        arm.InheritRoll = false;

        cube.AddComponent<NativeScriptComponent>().BindByName("Scripts/RollTest.lua");

        Entity cam = scene->CreateEntity("RollingCube_Camera");
        cam.GetComponent<TransformComponent>().Translation = { 0.0f, 3.0f, 7.0f };
        cam.AddComponent<CameraComponent>().Primary = true;

        const float startCamZ = cam.GetComponent<TransformComponent>().Translation.z;
        scene->OnRuntimeStart();

        for (int i = 0; i < 45; ++i) {
            scene->UpdateRuntime(1.0f / 60.0f);
        }

        const auto& cubeTc = cube.GetComponent<TransformComponent>();
        const auto& camTc = cam.GetComponent<TransformComponent>();

        // Cube rolled forward (-Z), rotated via AddTorque, and camera spring arm trailed behind smoothly
        EXPECT_LT(cubeTc.Translation.z, -0.2f);
        EXPECT_LT(camTc.Translation.z, startCamZ);
        EXPECT_GT(glm::length(cubeTc.Rotation), 0.1f);
        EXPECT_NE(scene->GetPhysicsWorld(), nullptr);
        EXPECT_GT(glm::length(scene->GetPhysicsWorld()->GetAngularVelocity((uint32_t)cube.GetHandle())), 0.5f);

        // Sphere mesh preserved across SetPrimitiveMesh("Sphere") even without Renderer3D::Init()
        ASSERT_TRUE(cube.HasComponent<MeshRendererComponent>());
        const auto& mrc = cube.GetComponent<MeshRendererComponent>();
        ASSERT_NE(mrc.MeshCached.GetPtr(), nullptr);
        EXPECT_NE(Renderer3D::GetSphereMesh().GetPtr(), nullptr);
        EXPECT_NE(Renderer3D::GetSphereMesh().GetPtr(), Renderer3D::GetCubeMesh().GetPtr());
        EXPECT_EQ(mrc.MeshCached.GetPtr(), Renderer3D::GetSphereMesh().GetPtr());

        scene->OnRuntimeStop();
        std::filesystem::remove_all(tempProj);
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_MultiplePlayStopPlayCyclesWithTaskScheduler) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(levelPath)) {
            GTEST_SKIP() << "RollingCubeGame project not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            bool HadTaskScheduler = false;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
                HadTaskScheduler = TaskScheduler::Get().IsRunning();
                if (!HadTaskScheduler) {
                    TaskScheduler::Get().Initialize(4);
                }
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                if (!HadTaskScheduler && TaskScheduler::Get().IsRunning()) {
                    TaskScheduler::Get().Shutdown();
                }
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));

        for (int cycle = 0; cycle < 3; ++cycle) {
            sceneManager.OnScenePlay();
            ASSERT_TRUE(sceneManager.IsPlaying()) << "Cycle " << cycle;
            EXPECT_TRUE(Input::IsCursorLocked()) << "Cycle " << cycle;

            auto playScene = sceneManager.GetActiveScene();
            ASSERT_NE(playScene, nullptr) << "Cycle " << cycle;

            Entity sphere = playScene->FindEntityByTag("RollingSphere");
            ASSERT_TRUE(sphere) << "Cycle " << cycle;
            const float startZ = sphere.GetComponent<TransformComponent>().Translation.z;

            // Let sphere settle on floor, then hold W and press Space
            for (int f = 0; f < 90; ++f) {
                Input::BeginHeadlessFrame();
                Input::InjectKeyState(KeyCode::W, f >= 25);
                Input::InjectKeyState(KeyCode::Space, f == 55);
                TaskScheduler::Get().FlushWorkerQueues();
                playScene->UpdateRuntime(1.0f / 60.0f);
                TaskScheduler::Get().DispatchMainThread();
            }

            EXPECT_LT(sphere.GetComponent<TransformComponent>().Translation.z, startZ - 0.2f) << "Cycle " << cycle;
            EXPECT_NE(playScene->GetPhysicsWorld(), nullptr) << "Cycle " << cycle;

            sceneManager.OnSceneStop();
            EXPECT_FALSE(sceneManager.IsPlaying()) << "Cycle " << cycle;
            EXPECT_FALSE(Input::IsCursorLocked()) << "Cycle " << cycle;
        }

        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_WASD_DirectionsMatchCamera) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(levelPath)) {
            GTEST_SKIP() << "RollingCubeGame project not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        auto runDirectionTest = [&](KeyCode key, float& outDeltaX, float& outDeltaZ) {
            Input::SetHeadlessMode(true);
            SceneManager sceneManager;
            ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));
            sceneManager.OnScenePlay();
            auto playScene = sceneManager.GetActiveScene();
            ASSERT_NE(playScene, nullptr);
            Entity sphere = playScene->FindEntityByTag("RollingSphere");
            ASSERT_TRUE(sphere);

            // Settle on ground first
            for (int f = 0; f < 30; ++f) {
                Input::BeginHeadlessFrame();
                playScene->UpdateRuntime(1.0f / 60.0f);
            }
            const glm::vec3 startPos = sphere.GetComponent<TransformComponent>().Translation;

            for (int f = 0; f < 45; ++f) {
                Input::BeginHeadlessFrame();
                Input::InjectKeyState(key, true);
                playScene->UpdateRuntime(1.0f / 60.0f);
            }
            const glm::vec3 endPos = sphere.GetComponent<TransformComponent>().Translation;
            outDeltaX = endPos.x - startPos.x;
            outDeltaZ = endPos.z - startPos.z;

            sceneManager.OnSceneStop();
        };

        float dx = 0.0f, dz = 0.0f;
        runDirectionTest(KeyCode::W, dx, dz);
        EXPECT_LT(dz, -0.5f); // W rolls forward (-Z toward ramp)

        runDirectionTest(KeyCode::S, dx, dz);
        EXPECT_GT(dz, 0.5f);  // S rolls backward (+Z toward camera)

        runDirectionTest(KeyCode::D, dx, dz);
        EXPECT_GT(dx, 0.5f);  // D rolls right (+X)

        runDirectionTest(KeyCode::A, dx, dz);
        EXPECT_LT(dx, -0.5f); // A rolls left (-X)

        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_ExuiHUDLoadsAndUpdatesBindings) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(levelPath)) {
            GTEST_SKIP() << "RollingCubeGame project not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));

        auto editScene = sceneManager.GetActiveScene();
        ASSERT_NE(editScene, nullptr);
        Entity hudEntity = editScene->FindEntityByTag("RollingHUD");
        ASSERT_TRUE(hudEntity);
        ASSERT_TRUE(hudEntity.HasComponent<UIComponent>());
        EXPECT_EQ(hudEntity.GetComponent<UIComponent>().AssetPath, "Content/UI/RollingHUD.exui");

        sceneManager.OnScenePlay();
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);
        Entity playHud = playScene->FindEntityByTag("RollingHUD");
        ASSERT_TRUE(playHud);
        auto& ui = playHud.GetComponent<UIComponent>();
        ASSERT_NE(ui.IGUIRoot, nullptr);
        ASSERT_NE(ui.RootWidget, nullptr);

        auto speedBar = ui.IGUIRoot->FindChild<IGUIProgressBar>("SpeedBar");
        auto speedLabel = ui.IGUIRoot->FindChild<IGUIText>("SpeedLabel");
        auto timerText = ui.IGUIRoot->FindChild<IGUIText>("TimerText");
        auto jumpsText = ui.IGUIRoot->FindChild<IGUIText>("JumpsText");
        auto groundedText = ui.IGUIRoot->FindChild<IGUIText>("GroundedText");
        auto controlsText = ui.IGUIRoot->FindChild<IGUIText>("ControlsText");
        auto jumpGlyph = ui.IGUIRoot->FindChild<IGUIInputGlyph>("JumpGlyph");
        ASSERT_NE(speedBar, nullptr);
        ASSERT_NE(speedLabel, nullptr);
        ASSERT_NE(timerText, nullptr);
        ASSERT_NE(jumpsText, nullptr);
        ASSERT_NE(groundedText, nullptr);
        ASSERT_NE(controlsText, nullptr);
        ASSERT_NE(jumpGlyph, nullptr);

        // Settle on ground, roll with W, and press Space to jump
        for (int f = 0; f < 90; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(KeyCode::W, f >= 25);
            Input::InjectKeyState(KeyCode::Space, f == 55);
            playScene->UpdateRuntime(1.0f / 60.0f);
        }

        EXPECT_GT(speedBar->GetValue(), 0.05f);
        EXPECT_NE(speedLabel->GetText(), "SPEED: 0.0 m/s");
        EXPECT_NE(timerText->GetText(), "TIME: 00:00.0");
        EXPECT_EQ(jumpsText->GetText(), "JUMPS: 1");

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_CollectsCoinsAndResetsOnR) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(levelPath)) {
            GTEST_SKIP() << "RollingCubeGame project not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));
        sceneManager.OnScenePlay();
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);

        Entity coin1 = playScene->FindEntityByTag("Coin_1");
        ASSERT_TRUE(coin1);
        EXPECT_TRUE(coin1.GetComponent<TagComponent>().IsVisible);

        Entity playHud = playScene->FindEntityByTag("RollingHUD");
        ASSERT_TRUE(playHud);
        auto& ui = playHud.GetComponent<UIComponent>();
        ASSERT_NE(ui.IGUIRoot, nullptr);
        auto coinsText = ui.IGUIRoot->FindChild<IGUIText>("CoinsText");
        auto coinsBar = ui.IGUIRoot->FindChild<IGUIProgressBar>("CoinsBar");
        ASSERT_NE(coinsText, nullptr);
        ASSERT_NE(coinsBar, nullptr);
        EXPECT_EQ(coinsText->GetText(), "COINS: 0 / 8");
        EXPECT_FLOAT_EQ(coinsBar->GetValue(), 0.0f);

        // Settle, then roll straight ahead with W through Coin_1 at Z = -1.0
        for (int f = 0; f < 140; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(KeyCode::W, f >= 20);
            playScene->UpdateRuntime(1.0f / 60.0f);
        }

        EXPECT_FALSE(coin1.GetComponent<TagComponent>().IsVisible);
        EXPECT_NE(coinsText->GetText(), "COINS: 0 / 8");
        EXPECT_GE(coinsBar->GetValue(), 1.0f / 8.0f - 0.001f);

        // Press R to reset level & respawn coins
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::W, false);
        Input::InjectKeyState(KeyCode::R, true);
        playScene->UpdateRuntime(1.0f / 60.0f);

        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::R, false);
        playScene->UpdateRuntime(1.0f / 60.0f);

        EXPECT_TRUE(coin1.GetComponent<TagComponent>().IsVisible);
        EXPECT_EQ(coinsText->GetText(), "COINS: 0 / 8");
        EXPECT_FLOAT_EQ(coinsBar->GetValue(), 0.0f);

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_MainMenuButtonsAndLevelTransition) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path menuPath = projRoot / "Content" / "Levels" / "MainMenu.exlvl";
        const std::filesystem::path defaultPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(menuPath) || !std::filesystem::exists(defaultPath)) {
            GTEST_SKIP() << "RollingCubeGame levels not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(menuPath.string()));
        sceneManager.OnScenePlay();

        auto menuScene = sceneManager.GetActiveScene();
        ASSERT_NE(menuScene, nullptr);
        EXPECT_FALSE(Input::IsCursorLocked());

        Entity menuCtrl = menuScene->FindEntityByTag("MainMenuController");
        ASSERT_TRUE(menuCtrl);
        ASSERT_TRUE(menuCtrl.HasComponent<UIComponent>());
        auto& menuUi = menuCtrl.GetComponent<UIComponent>();
        ASSERT_NE(menuUi.IGUIRoot, nullptr);

        auto playBtn = menuUi.IGUIRoot->FindChild<IGUIButton>("PlayButton");
        auto controlsBtn = menuUi.IGUIRoot->FindChild<IGUIButton>("ControlsButton");
        auto graphicsBtn = menuUi.IGUIRoot->FindChild<IGUIButton>("GraphicsButton");
        auto quitBtn = menuUi.IGUIRoot->FindChild<IGUIButton>("QuitButton");
        auto graphicsInfo = menuUi.IGUIRoot->FindChild<IGUIText>("GraphicsInfoText");
        auto infoTitle = menuUi.IGUIRoot->FindChild<IGUIText>("InfoTitleText");
        auto infoBody = menuUi.IGUIRoot->FindChild<IGUIText>("InfoBodyText");
        ASSERT_NE(playBtn, nullptr);
        ASSERT_NE(controlsBtn, nullptr);
        ASSERT_NE(graphicsBtn, nullptr);
        ASSERT_NE(quitBtn, nullptr);
        ASSERT_NE(graphicsInfo, nullptr);
        ASSERT_NE(infoTitle, nullptr);
        ASSERT_NE(infoBody, nullptr);
        EXPECT_EQ(playBtn->GetOnClickFuncName(), "OnPlayClicked");
        EXPECT_EQ(controlsBtn->GetOnClickFuncName(), "OnControlsClicked");
        EXPECT_EQ(graphicsBtn->GetOnClickFuncName(), "OnSwitchGraphicsClicked");
        EXPECT_EQ(quitBtn->GetOnClickFuncName(), "OnQuitClicked");

        // Trigger OnControlsClicked via Lua Script instance (same path as UIEngine::TriggerEvent)
        auto& nsc = menuCtrl.GetComponent<NativeScriptComponent>();
        ASSERT_NE(nsc.Instance, nullptr);
        nsc.Instance->CallMethod("OnControlsClicked");
        menuScene->UpdateRuntime(1.0f / 60.0f);
        EXPECT_EQ(infoTitle->GetText(), "CONTROLS");
        EXPECT_FALSE(infoBody->GetText().empty());

        nsc.Instance->CallMethod("OnControlsClicked");
        menuScene->UpdateRuntime(1.0f / 60.0f);
        EXPECT_EQ(infoTitle->GetText(), "");

        // Verify LoadScene while playing cleanly transitions runtime to Default.exlvl
        ASSERT_TRUE(sceneManager.LoadScene(defaultPath.string()));
        auto gameScene = sceneManager.GetActiveScene();
        ASSERT_NE(gameScene, nullptr);
        EXPECT_TRUE(sceneManager.IsPlaying());
        EXPECT_TRUE(Input::IsCursorLocked());

        Entity sphere = gameScene->FindEntityByTag("RollingSphere");
        Entity gameHud = gameScene->FindEntityByTag("RollingHUD");
        ASSERT_TRUE(sphere);
        ASSERT_TRUE(gameHud);
        EXPECT_NE(gameHud.GetComponent<UIComponent>().IGUIRoot, nullptr);

        sceneManager.OnSceneStop();
        EXPECT_FALSE(sceneManager.IsPlaying());
        EXPECT_FALSE(Input::IsCursorLocked());
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, MovingPlatform_CarriesDynamicRider) {
        PhysicsWorld3D::Init();
        auto scene = std::make_shared<Scene>();

        Entity platform = scene->CreateEntity("MovingPlatform");
        platform.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        platform.AddComponent<BoxColliderComponent>().Size = { 3.0f, 0.5f, 3.0f };
        platform.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Kinematic;

        Entity rider = scene->CreateEntity("DynamicRider");
        rider.GetComponent<TransformComponent>().Translation = { 0.0f, 1.05f, 0.0f };
        rider.AddComponent<SphereColliderComponent>().Radius = 0.5f;
        auto& riderRb = rider.AddComponent<RigidbodyComponent>();
        riderRb.Type = RigidbodyComponent::BodyType::Dynamic;
        riderRb.Mass = 1.0f;

        scene->OnRuntimeStart();

        // Settle the sphere onto the platform top surface (y = 0.5 + 0.5 = 1.0)
        for (int i = 0; i < 20; ++i) {
            scene->UpdateRuntime(1.0f / 60.0f);
        }

        // Slide kinematic platform horizontally in +X over 25 frames (+2.0m total)
        for (int i = 0; i < 25; ++i) {
            auto& pt = platform.GetComponent<TransformComponent>();
            pt.Translation.x += 0.08f;
            scene->UpdateRuntime(1.0f / 60.0f);
        }

        const float finalPlatX = platform.GetComponent<TransformComponent>().Translation.x;
        const float finalRiderX = rider.GetComponent<TransformComponent>().Translation.x;
        const float finalRiderY = rider.GetComponent<TransformComponent>().Translation.y;

        EXPECT_NEAR(finalPlatX, 2.0f, 0.01f);
        EXPECT_GT(finalRiderX, 1.5f);
        EXPECT_NEAR(finalRiderX, finalPlatX, 0.5f);
        EXPECT_GT(finalRiderY, 0.85f);

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, MovingPlatform_RotatingTurntableCarriesAndRotatesRider) {
        PhysicsWorld3D::Init();
        auto scene = std::make_shared<Scene>();

        Entity turntable = scene->CreateEntity("Turntable");
        turntable.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        turntable.AddComponent<BoxColliderComponent>().Size = { 5.0f, 0.5f, 5.0f };
        turntable.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Kinematic;

        // Place dynamic crate offset +1.5m along +X on the turntable top surface (y = 0.5 + 0.5 = 1.0)
        Entity crateRider = scene->CreateEntity("CrateRider");
        crateRider.GetComponent<TransformComponent>().Translation = { 1.5f, 1.02f, 0.0f };
        crateRider.AddComponent<BoxColliderComponent>().Size = { 0.5f, 0.5f, 0.5f };
        auto& crateRb = crateRider.AddComponent<RigidbodyComponent>();
        crateRb.Type = RigidbodyComponent::BodyType::Dynamic;
        crateRb.Mass = 2.0f;

        scene->OnRuntimeStart();

        // Settle crate onto turntable
        for (int i = 0; i < 15; ++i) {
            scene->UpdateRuntime(1.0f / 60.0f);
        }

        // Rotate turntable in-place (deltaPos == 0) by +90 degrees (+pi/2 rad) over 60 frames (1.0s).
        // Offset (+1.5, 0, 0) rotated +90 deg around +Y orbits to (0, 0, -1.5).
        const int frames = 60;
        const float stepYaw = glm::half_pi<float>() / static_cast<float>(frames);
        for (int i = 0; i < frames; ++i) {
            turntable.GetComponent<TransformComponent>().Rotation.y += stepYaw;
            scene->UpdateRuntime(1.0f / 60.0f);
        }

        const glm::vec3 finalPos = crateRider.GetComponent<TransformComponent>().Translation;
        const glm::vec3 finalRot = crateRider.GetComponent<TransformComponent>().Rotation;
        EXPECT_NEAR(finalPos.x, 0.0f, 0.35f) << "finalPos=(" << finalPos.x << "," << finalPos.y << "," << finalPos.z << ")";
        EXPECT_NEAR(finalPos.z, -1.5f, 0.35f) << "finalPos=(" << finalPos.x << "," << finalPos.y << "," << finalPos.z << ")";
        EXPECT_GT(finalPos.y, 0.85f);

        // Verify rider orientation also rotated with turntable (+90 deg yaw)
        const glm::quat platQuat = turntable.GetComponent<TransformComponent>().GetOrientation();
        const glm::quat riderQuat = crateRider.GetComponent<TransformComponent>().GetOrientation();
        EXPECT_GT(std::abs(glm::dot(platQuat, riderQuat)), 0.90f)
            << "finalRot=(" << finalRot.x << "," << finalRot.y << "," << finalRot.z << ")";

        scene->OnRuntimeStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_EscPauseMenuAndResume) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path defaultPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(defaultPath)) {
            GTEST_SKIP() << "RollingCubeGame level not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();
        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(defaultPath.string()));
        sceneManager.OnScenePlay();
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);

        Entity sphere = playScene->FindEntityByTag("RollingSphere");
        Entity playHud = playScene->FindEntityByTag("RollingHUD");
        ASSERT_TRUE(sphere);
        ASSERT_TRUE(playHud);
        auto& ui = playHud.GetComponent<UIComponent>();
        ASSERT_NE(ui.IGUIRoot, nullptr);
        auto pausePanel = ui.IGUIRoot->FindChild<IGUIBorder>("PausePanel");
        auto timerText = ui.IGUIRoot->FindChild<IGUIText>("TimerText");
        ASSERT_NE(pausePanel, nullptr);
        ASSERT_NE(timerText, nullptr);

        // Roll forward briefly
        for (int f = 0; f < 30; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(KeyCode::W, true);
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_FALSE(playScene->IsPaused());
        EXPECT_FALSE(pausePanel->IsVisible());
        EXPECT_TRUE(Input::IsCursorLocked());

        // Press ESC to open Pause Menu
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::W, false);
        Input::InjectKeyState(KeyCode::Escape, true);
        playScene->UpdateRuntime(1.0f / 60.0f);
        // Step 1 more frame so VisibilityBindPath applies on PausePanel
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::Escape, false);
        playScene->UpdateRuntime(1.0f / 60.0f);

        EXPECT_TRUE(playScene->IsPaused());
        EXPECT_TRUE(pausePanel->IsVisible());
        EXPECT_FALSE(Input::IsCursorLocked());

        const glm::vec3 pausedPos = sphere.GetComponent<TransformComponent>().Translation;
        const std::string pausedTime = timerText->GetText();

        // Stepping while paused with W held must keep sphere & timer frozen
        for (int f = 0; f < 20; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(KeyCode::W, true);
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_NEAR(sphere.GetComponent<TransformComponent>().Translation.z, pausedPos.z, 0.001f);
        EXPECT_EQ(timerText->GetText(), pausedTime);

        // Press ESC again to resume cleanly
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::W, false);
        Input::InjectKeyState(KeyCode::Escape, true);
        playScene->UpdateRuntime(1.0f / 60.0f);
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::Escape, false);
        playScene->UpdateRuntime(1.0f / 60.0f);

        EXPECT_FALSE(playScene->IsPaused());
        EXPECT_FALSE(pausePanel->IsVisible());
        EXPECT_TRUE(Input::IsCursorLocked());

        // Trigger OnRestartClicked while paused -> must unpause AND teleport dynamic sphere back to StartPoint
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::Escape, true);
        playScene->UpdateRuntime(1.0f / 60.0f);
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::Escape, false);
        playScene->UpdateRuntime(1.0f / 60.0f);
        ASSERT_TRUE(playScene->IsPaused());

        auto& nsc = sphere.GetComponent<NativeScriptComponent>();
        ASSERT_NE(nsc.Instance, nullptr);
        nsc.Instance->CallMethod("OnRestartClicked");
        for (int f = 0; f < 5; ++f) {
            Input::BeginHeadlessFrame();
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_FALSE(playScene->IsPaused());
        EXPECT_FALSE(pausePanel->IsVisible());
        EXPECT_GT(sphere.GetComponent<TransformComponent>().Translation.z, 3.0f);
        EXPECT_GE(sphere.GetComponent<TransformComponent>().Translation.y, 1.0f);

        // Falling below Y = -8.0 must teleport dynamic physics body cleanly back onto StartPoint
        sphere.GetComponent<TransformComponent>().Translation = { 0.0f, -15.0f, 4.0f };
        for (int f = 0; f < 5; ++f) {
            Input::BeginHeadlessFrame();
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_GE(sphere.GetComponent<TransformComponent>().Translation.y, 1.0f);
        EXPECT_NEAR(sphere.GetComponent<TransformComponent>().Translation.z, 4.0f, 0.5f);

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_CourseSensors_OnTriggerEnterWarpAndBoost) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path defaultPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(defaultPath)) {
            GTEST_SKIP() << "RollingCubeGame level not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();
        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(defaultPath.string()));
        sceneManager.OnScenePlay();
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);

        Entity sphere = playScene->FindEntityByTag("RollingSphere");
        Entity boost1 = playScene->FindEntityByTag("BoostPad_1");
        Entity portalBlue = playScene->FindEntityByTag("Portal_Blue_1");
        Entity portalOrange = playScene->FindEntityByTag("Portal_Orange_1");
        Entity checkpoint1 = playScene->FindEntityByTag("Checkpoint_1");
        ASSERT_TRUE(sphere && boost1 && portalBlue && portalOrange && checkpoint1);
        EXPECT_TRUE(boost1.GetComponent<BoxColliderComponent>().IsTrigger);
        EXPECT_TRUE(portalBlue.GetComponent<BoxColliderComponent>().IsTrigger);
        EXPECT_TRUE(checkpoint1.GetComponent<BoxColliderComponent>().IsTrigger);

        // Place sphere directly onto BoostPad_1 sensor -> OnTriggerEnter must boost Z velocity forward (-Z)
        playScene->GetPhysicsWorld()->Teleport((uint32_t)sphere.GetHandle(), { 0.0f, 0.55f, -3.5f }, true);
        for (int i = 0; i < 4; ++i) {
            Input::BeginHeadlessFrame();
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_LT(playScene->GetPhysicsWorld()->GetLinearVelocity((uint32_t)sphere.GetHandle()).z, -4.0f);

        // Teleport sphere into Portal_Blue_1 trigger -> OnTriggerEnter must warp it to Portal_Orange_1!
        const glm::vec3 bluePos = portalBlue.GetComponent<TransformComponent>().Translation;
        const glm::vec3 orangePos = portalOrange.GetComponent<TransformComponent>().Translation;
        playScene->GetPhysicsWorld()->Teleport((uint32_t)sphere.GetHandle(), bluePos, true);
        for (int i = 0; i < 4; ++i) {
            Input::BeginHeadlessFrame();
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        const glm::vec3 postWarp = sphere.GetComponent<TransformComponent>().Translation;
        EXPECT_NEAR(postWarp.x, orangePos.x, 1.0f);
        EXPECT_LT(glm::distance(postWarp, orangePos), 4.0f);

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_GamepadAndKeyboardPauseMenuNavigation) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
        if (!std::filesystem::exists(levelPath)) {
            GTEST_SKIP() << "RollingCubeGame level not present";
        }

        struct ScopedEnv {
            std::string PrevRoot;
            explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                GamepadState empty{};
                Input::InjectGamepadState(0, empty);
                Input::SetCursorMode(CursorMode::Normal);
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string());

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));
        sceneManager.OnScenePlay();
        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);

        Entity sphere = playScene->FindEntityByTag("RollingSphere");
        Entity playHud = playScene->FindEntityByTag("RollingHUD");
        ASSERT_TRUE(sphere);
        ASSERT_TRUE(playHud);
        auto& ui = playHud.GetComponent<UIComponent>();
        ASSERT_NE(ui.IGUIRoot, nullptr);
        auto pausePanel = ui.IGUIRoot->FindChild<IGUIBorder>("PausePanel");
        ASSERT_NE(pausePanel, nullptr);

        // 1. Roll forward off StartPoint
        for (int f = 0; f < 45; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(KeyCode::W, f >= 15);
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        Input::BeginHeadlessFrame();
        Input::InjectKeyState(KeyCode::W, false);
        playScene->UpdateRuntime(1.0f / 60.0f);
        ASSERT_LT(sphere.GetComponent<TransformComponent>().Translation.z, 2.5f);

        // 2. Press Gamepad Start -> Opens PausePanel, unlocks cursor, auto-focuses ResumeButton
        GamepadState gp{};
        gp.Connected = true;
        auto pulseGpButton = [&](GamepadButton btn) {
            Input::BeginHeadlessFrame();
            gp.Buttons[static_cast<int>(btn)] = 1;
            Input::InjectGamepadState(0, gp);
            playScene->UpdateRuntime(1.0f / 60.0f);
            Input::BeginHeadlessFrame();
            gp.Buttons[static_cast<int>(btn)] = 0;
            Input::InjectGamepadState(0, gp);
            playScene->UpdateRuntime(1.0f / 60.0f);
        };

        pulseGpButton(GamepadButton::Start);
        EXPECT_TRUE(playScene->IsPaused());
        EXPECT_TRUE(pausePanel->IsVisible());
        EXPECT_FALSE(Input::IsCursorLocked());
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "ResumeButton");

        // 3. D-Pad Down focuses PauseRestartButton, D-Pad Down again focuses PauseMenuButton, Up returns to PauseRestartButton, A activates RESTART LEVEL
        pulseGpButton(GamepadButton::DPadDown);
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "PauseRestartButton");
        pulseGpButton(GamepadButton::DPadDown);
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "PauseMenuButton");
        pulseGpButton(GamepadButton::DPadUp);
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "PauseRestartButton");

        pulseGpButton(GamepadButton::A);
        for (int i = 0; i < 4; ++i) {
            Input::BeginHeadlessFrame();
            playScene->UpdateRuntime(1.0f / 60.0f);
        }
        EXPECT_FALSE(playScene->IsPaused());
        EXPECT_FALSE(pausePanel->IsVisible());
        EXPECT_TRUE(Input::IsCursorLocked());
        EXPECT_GT(sphere.GetComponent<TransformComponent>().Translation.z, 3.0f);

        // 4. Pause with Escape, navigate keyboard Arrows Down -> Up -> Enter to RESUME
        auto pulseKey = [&](KeyCode key) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(key, true);
            playScene->UpdateRuntime(1.0f / 60.0f);
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(key, false);
            playScene->UpdateRuntime(1.0f / 60.0f);
        };

        pulseKey(KeyCode::Escape);
        EXPECT_TRUE(playScene->IsPaused());
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "ResumeButton");

        pulseKey(KeyCode::Down);
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "PauseRestartButton");
        pulseKey(KeyCode::Up);
        EXPECT_EQ(UIEngine::GetFocusedWidgetName(playScene.get()), "ResumeButton");

        pulseKey(KeyCode::Enter);
        EXPECT_FALSE(playScene->IsPaused());
        EXPECT_FALSE(pausePanel->IsVisible());
        EXPECT_TRUE(Input::IsCursorLocked());

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_MainMenuAudioMixerModalAndPersistence) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path menuPath = projRoot / "Content" / "Levels" / "MainMenu.exlvl";
        if (!std::filesystem::exists(menuPath)) {
            GTEST_SKIP() << "RollingCubeGame MainMenu level not present";
        }

        const std::filesystem::path settingsPath = projRoot / "Saved" / "Config" / "GameUserSettings.json";
        struct ScopedEnv {
            std::string PrevRoot;
            std::filesystem::path SettingsFile;
            bool HadFile = false;
            std::string BackupContent;

            explicit ScopedEnv(const std::string& p, const std::filesystem::path& sf)
                : PrevRoot(VFS::GetActiveProjectRoot()), SettingsFile(sf) {
                if (std::filesystem::exists(SettingsFile)) {
                    HadFile = true;
                    std::ifstream in(SettingsFile);
                    BackupContent.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                }
                AudioMixer::Get().ResetDefaults();
                VFS::SetActiveProjectRoot(p);
                Input::SetHeadlessMode(true);
            }
            ~ScopedEnv() {
                Input::SetHeadlessMode(false);
                AudioMixer::Get().ResetDefaults();
                if (HadFile) {
                    std::ofstream out(SettingsFile);
                    out << BackupContent;
                } else {
                    std::error_code ec;
                    std::filesystem::remove(SettingsFile, ec);
                }
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } envGuard(projRoot.string(), settingsPath);

        PhysicsWorld3D::Init();
        ScriptEngine::Init();

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(menuPath.string()));
        sceneManager.OnScenePlay();

        auto menuScene = sceneManager.GetActiveScene();
        ASSERT_NE(menuScene, nullptr);
        Entity menuCtrl = menuScene->FindEntityByTag("MainMenuController");
        ASSERT_TRUE(menuCtrl);
        auto& ui = menuCtrl.GetComponent<UIComponent>();
        ASSERT_NE(ui.IGUIRoot, nullptr);

        auto audioBtn = ui.IGUIRoot->FindChild<IGUIButton>("AudioButton");
        auto audioPanel = ui.IGUIRoot->FindChild<IGUIBorder>("AudioPanel");
        auto masterSlider = ui.IGUIRoot->FindChild<IGUISlider>("MasterSlider");
        auto sfxSlider = ui.IGUIRoot->FindChild<IGUISlider>("SFXSlider");
        auto musicSlider = ui.IGUIRoot->FindChild<IGUISlider>("MusicSlider");
        auto audioBackBtn = ui.IGUIRoot->FindChild<IGUIButton>("AudioBackButton");
        ASSERT_NE(audioBtn, nullptr);
        ASSERT_NE(audioPanel, nullptr);
        ASSERT_NE(masterSlider, nullptr);
        ASSERT_NE(sfxSlider, nullptr);
        ASSERT_NE(musicSlider, nullptr);
        ASSERT_NE(audioBackBtn, nullptr);
        EXPECT_FALSE(audioPanel->IsVisible());

        // Open AudioMixer modal cleanly
        auto& nsc = menuCtrl.GetComponent<NativeScriptComponent>();
        ASSERT_NE(nsc.Instance, nullptr);
        nsc.Instance->CallMethod("OnAudioMenuClicked");
        menuScene->UpdateRuntime(1.0f / 60.0f);
        EXPECT_TRUE(audioPanel->IsVisible());

        // Scrub sliders via Lua handlers and save
        masterSlider->SetValue(0.65f);
        sfxSlider->SetValue(0.50f);
        musicSlider->SetValue(0.35f);
        nsc.Instance->CallMethod("OnMasterVolumeChanged");
        nsc.Instance->CallMethod("OnSFXVolumeChanged");
        nsc.Instance->CallMethod("OnMusicVolumeChanged");
        nsc.Instance->CallMethod("OnCloseAudioClicked");
        menuScene->UpdateRuntime(1.0f / 60.0f);
        EXPECT_FALSE(audioPanel->IsVisible());

        EXPECT_NEAR(AudioMixer::Get().GetBusVolume(AudioBus::Master), 0.65f, 0.01f);
        EXPECT_NEAR(AudioMixer::Get().GetBusVolume(AudioBus::SFX), 0.50f, 0.01f);
        EXPECT_NEAR(AudioMixer::Get().GetBusVolume(AudioBus::Music), 0.35f, 0.01f);
        EXPECT_TRUE(std::filesystem::exists(settingsPath));

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }

}
