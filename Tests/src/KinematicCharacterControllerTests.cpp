#include <gtest/gtest.h>
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Gameplay/MovingPlatformScript.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Gameplay/TargetDummyScript.h"
#include <filesystem>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <memory>

using namespace Engivix;

// -----------------------------------------------------------------------------
// Test 1: Ground Locomotion, Acceleration, Sprinting & Braking Deceleration
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, LocomotionAccelerationBrakingAndSprinting) {
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("TestPlayer");
    auto& tc = entity.GetComponent<TransformComponent>();
    tc.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    tc.Rotation = glm::vec3(0.0f, 0.0f, 0.0f);

    CharacterMovementComponent movement;
    movement.WalkSpeed = 5.0f;
    movement.SprintSpeed = 10.0f;
    movement.Acceleration = 50.0f;
    movement.BrakingDeceleration = 10.0f;
    movement.GroundFriction = 8.0f;
    movement.IsGrounded = true;
    movement.WasGrounded = true;

    // 1. Walk Forward Acceleration
    MovementInput input;
    input.MoveDirection = glm::vec3(0.0f, 0.0f, 1.0f); // Forward
    input.WantsSprint = false;

    // Step 0.05s -> Accel = 50 * 0.05 = 2.5 m/s
    movement.UpdateMovement(0.05f, input, scene.get(), entity);
    EXPECT_EQ(movement.Mode, MovementMode::Walking);
    EXPECT_NEAR(movement.Velocity.z, 2.5f, 0.05f);

    // Step another 0.1s -> Accel reaches max WalkSpeed (5.0 m/s)
    movement.UpdateMovement(0.1f, input, scene.get(), entity);
    EXPECT_NEAR(movement.Velocity.z, 5.0f, 0.05f);
    EXPECT_NEAR(movement.GetCurrentHorizontalSpeed(), 5.0f, 0.05f);

    // 2. Sprinting Acceleration
    input.WantsSprint = true;
    // Step 0.2s -> Accelerate from 5.0 m/s to SprintSpeed (10.0 m/s)
    movement.UpdateMovement(0.2f, input, scene.get(), entity);
    EXPECT_TRUE(movement.IsSprinting);
    EXPECT_NEAR(movement.Velocity.z, 10.0f, 0.1f);

    // 3. Braking Deceleration (Zero Input)
    input.MoveDirection = glm::vec3(0.0f);
    input.WantsSprint = false;
    // Braking rate = BrakingDecel (10) * GroundFriction (8) = 80 m/s^2
    // Over 0.05s -> drops 4.0 m/s from 10.0 to 6.0 m/s
    movement.UpdateMovement(0.05f, input, scene.get(), entity);
    EXPECT_NEAR(movement.Velocity.z, 6.0f, 0.1f);

    // Over another 0.1s -> completely stops
    movement.UpdateMovement(0.1f, input, scene.get(), entity);
    EXPECT_NEAR(movement.Velocity.z, 0.0f, 0.01f);
}

// -----------------------------------------------------------------------------
// Test 2: Juicy Platforming - Coyote Time & Variable Jump Height
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, JuicyPlatforming_CoyoteTimeAndVariableJumpCutOff) {
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("TestPlatformer");

    CharacterMovementComponent movement;
    movement.JumpZVelocity = 9.0f;
    movement.CoyoteTimeDuration = 0.15f; // 150 ms
    movement.JumpCutOffMultiplier = 0.5f;
    movement.IsGrounded = true;
    movement.WasGrounded = true;

    bool jumpEventFired = false;
    movement.OnJumped = [&]() { jumpEventFired = true; };

    // 1. Walk off an edge (transition from Grounded -> Airborne)
    movement.IsGrounded = false;
    MovementInput input;
    input.MoveDirection = glm::vec3(1.0f, 0.0f, 0.0f);

    movement.UpdateMovement(0.02f, input, scene.get(), entity);
    EXPECT_EQ(movement.Mode, MovementMode::Falling);
    EXPECT_GT(movement.CoyoteTimer, 0.0f);
    EXPECT_NEAR(movement.CoyoteTimer, 0.13f, 0.01f);
    EXPECT_TRUE(movement.CanJump()); // Player can still jump in mid-air during coyote window!

    // 2. Press Jump while in Coyote Time (100ms after stepping off ledge)
    movement.UpdateMovement(0.08f, input, scene.get(), entity);
    EXPECT_NEAR(movement.CoyoteTimer, 0.05f, 0.01f);
    EXPECT_TRUE(movement.CanJump());

    input.JumpJustPressed = true;
    movement.UpdateMovement(0.01f, input, scene.get(), entity);

    EXPECT_TRUE(jumpEventFired);
    EXPECT_NEAR(movement.Velocity.y, 9.0f, 0.01f);
    EXPECT_EQ(movement.CoyoteTimer, 0.0f); // Coyote timer consumed
    EXPECT_EQ(movement.CurrentJumpCount, 1);

    // 3. Variable Jump Height: Player releases Spacebar mid-ascent
    // Releasing Space cuts upward velocity by 50%
    input.JumpJustPressed = false;
    input.JumpJustReleased = true;
    movement.UpdateMovement(0.01f, input, scene.get(), entity);

    // Upward speed cut from 9.0 to ~4.5 m/s
    EXPECT_NEAR(movement.Velocity.y, 4.5f, 0.3f);
}

// -----------------------------------------------------------------------------
// Test 3: Juicy Platforming - Jump Buffering On Pre-Landing
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, JuicyPlatforming_JumpBufferingOnPreLanding) {
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("TestBufferPlayer");

    CharacterMovementComponent movement;
    movement.JumpZVelocity = 8.5f;
    movement.JumpBufferDuration = 0.12f; // 120 ms
    movement.Mode = MovementMode::Falling;
    movement.IsGrounded = false;
    movement.WasGrounded = false;
    movement.Velocity.y = -6.0f; // Falling fast towards ground

    bool jumpFiredOnLanding = false;
    movement.OnJumped = [&]() { jumpFiredOnLanding = true; };

    // 1. Player presses Jump 120ms BEFORE touching the ground
    MovementInput input;
    input.JumpJustPressed = true;

    movement.UpdateMovement(0.02f, input, scene.get(), entity);
    EXPECT_FALSE(jumpFiredOnLanding); // Did not jump mid-air (no coyote time)
    EXPECT_NEAR(movement.JumpBufferTimer, 0.12f, 0.01f);

    // 2. Advance time 50ms (still falling in air, buffer ticking down: 0.12 - 0.05 = 0.07s)
    input.JumpJustPressed = false;
    movement.UpdateMovement(0.05f, input, scene.get(), entity);
    EXPECT_NEAR(movement.JumpBufferTimer, 0.07f, 0.01f);
    EXPECT_FALSE(jumpFiredOnLanding);

    // 3. Next frame: Character touches ground!
    // Jump buffering must immediately trigger the jump on the exact landing frame!
    movement.IsGrounded = true;
    movement.UpdateMovement(0.016f, input, scene.get(), entity);

    EXPECT_TRUE(jumpFiredOnLanding);
    EXPECT_NEAR(movement.Velocity.y, 8.5f, 0.01f);
    EXPECT_EQ(movement.JumpBufferTimer, 0.0f); // Buffer cleared
}

// -----------------------------------------------------------------------------
// Test 4: Sprint-to-Slide Mechanics, Slope Boost & Auto-Recovery
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, SprintToSlide_SlopeAccelerationAndSlideRecovery) {
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("TestSlider");

    CharacterMovementComponent movement;
    movement.MinSlideSpeed = 3.5f;
    movement.MaxSlideSpeed = 15.0f;
    movement.SlideImpulseBoost = 2.0f;
    movement.SlideFriction = 0.5f;
    movement.SlideDuration = 1.0f;
    movement.SlopeSlideGravityBoost = 1.5f;
    movement.IsGrounded = true;
    movement.WasGrounded = true;

    bool slideStarted = false;
    bool slideEnded = false;
    movement.OnSlideStarted = [&]() { slideStarted = true; };
    movement.OnSlideEnded = [&]() { slideEnded = true; };

    // 1. Sprinting forward at 8.0 m/s
    movement.Velocity = glm::vec3(0.0f, 0.0f, 8.0f);
    movement.IsSprinting = true;

    // 2. Press Crouch while sprinting -> Triggers Slide!
    MovementInput input;
    input.MoveDirection = glm::vec3(0.0f, 0.0f, 1.0f);
    input.WantsSprint = true;
    input.WantsCrouch = true;

    movement.UpdateMovement(0.02f, input, scene.get(), entity);
    EXPECT_TRUE(slideStarted);
    EXPECT_EQ(movement.Mode, MovementMode::Sliding);
    EXPECT_TRUE(movement.IsSliding);
    // Speed boosted from 8.0 + 2.0 = 10.0 m/s
    EXPECT_NEAR(movement.SlideCurrentSpeed, 10.0f, 0.2f);

    // 3. Downhill Slope Slide: Ground normal tilted downhill forward (+Z component)
    float angle = glm::radians(25.0f);
    movement.GroundNormal = glm::vec3(0.0f, std::cos(angle), std::sin(angle));

    // Slide down slope for 0.1s -> Downhill gravity component accelerates slide!
    float speedBefore = movement.SlideCurrentSpeed;
    movement.UpdateMovement(0.1f, input, scene.get(), entity);
    EXPECT_GT(movement.SlideCurrentSpeed, speedBefore); // Gained speed downhill!

    // 4. Flat ground deceleration -> drops below MinSlideSpeed (3.5 m/s) -> Ends Slide
    movement.GroundNormal = glm::vec3(0.0f, 1.0f, 0.0f); // Flat ground
    movement.SlideFriction = 3.0f; // Higher friction for fast test deceleration

    for (int i = 0; i < 30 && movement.IsSliding; ++i) {
        movement.UpdateMovement(0.05f, input, scene.get(), entity);
    }

    EXPECT_TRUE(slideEnded);
    EXPECT_FALSE(movement.IsSliding);
    EXPECT_EQ(movement.Mode, MovementMode::Crouching); // WantsCrouch is still true -> Crouching
}

// -----------------------------------------------------------------------------
// Test 5: Moving Platform Inertia Carryover
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, MovingPlatform_InertiaAndMomentumCarryover) {
    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("TestPlatformRider");

    CharacterMovementComponent movement;
    movement.JumpZVelocity = 8.0f;
    movement.ImpartPlatformMomentumOnJump = true;
    movement.IsGrounded = true;
    movement.WasGrounded = true;

    // Simulate character riding a fast-moving train / platform:
    // Platform linear velocity = (12.0 m/s along X, 0.0, 4.0 m/s along Z)
    glm::vec3 platformVelocity = glm::vec3(12.0f, 0.0f, 4.0f);
    movement.GroundVelocity = platformVelocity;
    movement.LastPlatformVelocity = platformVelocity;

    // 1. Standing still on moving platform (Input = 0)
    MovementInput input;
    movement.UpdateMovement(0.05f, input, scene.get(), entity);
    EXPECT_EQ(movement.LastPlatformVelocity, platformVelocity);

    // 2. Jump off the moving train!
    input.JumpJustPressed = true;
    movement.UpdateMovement(0.02f, input, scene.get(), entity);

    // Vertical velocity is JumpZVelocity (8.0 m/s)
    EXPECT_NEAR(movement.Velocity.y, 8.0f, 0.01f);
    // Horizontal velocity inherited the platform's full inertia!
    EXPECT_NEAR(movement.Velocity.x, 12.0f, 0.01f);
    EXPECT_NEAR(movement.Velocity.z, 4.0f, 0.01f);
    EXPECT_EQ(movement.Mode, MovementMode::Falling);
}

// -----------------------------------------------------------------------------
// Test 6: Steep Slope Sliding & Step Climbing Configuration
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, SteepSlopeSlidingAndStepClimbingConfiguration) {
    CharacterMovementComponent movement;
    EXPECT_NEAR(movement.MaxStepHeight, 0.45f, 0.01f);
    EXPECT_NEAR(movement.StickToFloorDistance, 0.5f, 0.01f);
    EXPECT_NEAR(glm::degrees(movement.MaxSlopeAngle), 50.0f, 0.1f);

    auto scene = std::make_shared<Scene>();
    Entity entity = scene->CreateEntity("SteepSlopePlayer");

    movement.IsGrounded = true;
    movement.WasGrounded = true;
    movement.IsOnSteepSlope = true; // Standing on steep cliff
    // Ground normal facing X+ (slide downhill towards X+)
    movement.GroundNormal = glm::normalize(glm::vec3(0.866f, 0.5f, 0.0f));

    MovementInput input; // Zero input
    movement.UpdateMovement(0.1f, input, scene.get(), entity);

    // Gravity projected along steep slope forces downhill slide
    EXPECT_GT(movement.Velocity.x, 0.0f);
}

// -----------------------------------------------------------------------------
// Test 7: Kinematic Moving Platform / Elevator Lifts Player & Dynamic Crate
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, MovingPlatform_LiftsPlayerAndDynamicCrateWithKinematicPhysics) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Kinematic elevator at y = 1.0, moving +3.0m upward at 2.0 m/s
    Entity elevator = scene->CreateEntity("TestElevator");
    elevator.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.0f, 0.0f);
    elevator.GetComponent<TransformComponent>().Scale = glm::vec3(4.0f, 0.4f, 4.0f);
    auto& elevBox = elevator.AddComponent<BoxColliderComponent>();
    elevBox.Size = glm::vec3(2.0f, 0.2f, 2.0f);
    elevBox.Friction = 0.9f;
    auto& elevRb = elevator.AddComponent<RigidbodyComponent>();
    elevRb.Type = RigidbodyComponent::BodyType::Kinematic;
    elevRb.GravityEnabled = false;
    auto& elevNsc = elevator.AddComponent<NativeScriptComponent>();
    elevNsc.Bind<MovingPlatformScript>();
    elevNsc.ScriptName = "MovingPlatformScript";
    elevNsc.StoredVariables["EndOffset"] = glm::vec3(0.0f, 3.0f, 0.0f);
    elevNsc.StoredVariables["Speed"] = 2.0f;
    elevNsc.StoredVariables["WaitTimeAtEnds"] = 0.5f;

    // Dynamic physics crate resting on elevator top (top = 1.2m, crate half = 0.4m -> y = 1.61m)
    Entity crate = scene->CreateEntity("CargoCrate");
    crate.GetComponent<TransformComponent>().Translation = glm::vec3(1.0f, 1.61f, 0.0f);
    crate.GetComponent<TransformComponent>().Scale = glm::vec3(0.8f);
    auto& crateBox = crate.AddComponent<BoxColliderComponent>();
    crateBox.Size = glm::vec3(0.4f);
    crateBox.Friction = 0.85f;
    auto& crateRb = crate.AddComponent<RigidbodyComponent>();
    crateRb.Type = RigidbodyComponent::BodyType::Dynamic;
    crateRb.Mass = 10.0f;

    // KCC Player standing on elevator top (top = 1.2m, capsule half = 0.9m -> y = 2.11m)
    Entity player = scene->CreateEntity("ElevatorPlayer");
    player.GetComponent<TransformComponent>().Translation = glm::vec3(-0.8f, 2.11f, 0.0f);
    auto& cap = player.AddComponent<CapsuleColliderComponent>();
    cap.Height = 1.8f;
    cap.Radius = 0.4f;
    player.AddComponent<CharacterControllerComponent>();
    auto& cmc = player.AddComponent<CharacterMovementComponent>();
    cmc.StandingHeight = 1.8f;
    cmc.CurrentCapsuleHeight = 1.8f;

    scene->OnRuntimeStart();

    float initialElevY = elevator.GetComponent<TransformComponent>().Translation.y;
    float initialPlayerY = player.GetComponent<TransformComponent>().Translation.y;
    float initialCrateY = crate.GetComponent<TransformComponent>().Translation.y;

    MovementInput idleInput;
    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 60; ++i) { // 1.0 second @ 2.0 m/s -> ~2.0m climb
        scene->OnUpdateRuntime(dt);
        cmc.UpdateMovement(dt, idleInput, scene.get(), player);
    }

    float finalElevY = elevator.GetComponent<TransformComponent>().Translation.y;
    float finalPlayerY = player.GetComponent<TransformComponent>().Translation.y;
    float finalCrateY = crate.GetComponent<TransformComponent>().Translation.y;

    EXPECT_NEAR(finalElevY - initialElevY, 2.0f, 0.15f);
    EXPECT_GT(finalPlayerY - initialPlayerY, 1.6f);
    EXPECT_GT(finalCrateY - initialCrateY, 1.6f);
    EXPECT_TRUE(cmc.IsGrounded);
    EXPECT_GT(cmc.GroundVelocity.y, 0.5f);
    EXPECT_GT(cmc.LastPlatformVelocity.y, 0.5f);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

// -----------------------------------------------------------------------------
// Test 8: Dynamic Crouch Shrinks Capsule & Enforces Ceiling Raycast Clearance
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, DynamicCrouch_ShrinksCapsuleAndRespectsCeilingRaycast) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    // Floor: top at y = 0.5m
    Entity floor = scene->CreateEntity("CrouchFloor");
    floor.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    floor.AddComponent<BoxColliderComponent>().Size = glm::vec3(20.0f, 0.5f, 20.0f);
    floor.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    // Low ceiling block at z = -5.0: bottom at 1.90 - 0.15 = 1.75m -> clearance = 1.25m (fits 1.0m crouch, blocks 1.8m stand!)
    Entity ceiling = scene->CreateEntity("LowCeiling");
    ceiling.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.90f, -5.0f);
    ceiling.AddComponent<BoxColliderComponent>().Size = glm::vec3(3.0f, 0.15f, 3.0f);
    ceiling.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    // Player standing in open air at z = 0 (center y = 0.5 + 0.9 = 1.40m)
    Entity player = scene->CreateEntity("CrouchPlayer");
    player.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.40f, 0.0f);
    auto& cap = player.AddComponent<CapsuleColliderComponent>();
    cap.Height = 1.8f;
    cap.Radius = 0.4f;
    player.AddComponent<CharacterControllerComponent>();

    CharacterMovementComponent cmc;
    cmc.StandingHeight = 1.8f;
    cmc.CrouchingHeight = 1.0f;
    cmc.CapsuleRadius = 0.4f;
    cmc.CurrentCapsuleHeight = 1.8f;

    scene->OnRuntimeStart();

    MovementInput input;
    const float dt = 1.0f / 60.0f;

    // 1. Settle grounded standing
    for (int i = 0; i < 6; ++i) {
        cmc.UpdateMovement(dt, input, scene.get(), player);
        scene->OnUpdateRuntime(dt);
    }
    EXPECT_FALSE(cmc.IsCrouching);
    EXPECT_FLOAT_EQ(player.GetComponent<CapsuleColliderComponent>().Height, 1.8f);

    // 2. Press Crouch -> capsule shrinks cleanly to 1.0m while feet remain near floor top (0.5m)
    input.WantsCrouch = true;
    cmc.UpdateMovement(dt, input, scene.get(), player);
    scene->OnUpdateRuntime(dt);
    EXPECT_TRUE(cmc.IsCrouching);
    EXPECT_EQ(cmc.Mode, MovementMode::Crouching);
    EXPECT_FLOAT_EQ(cmc.CurrentCapsuleHeight, 1.0f);
    EXPECT_FLOAT_EQ(player.GetComponent<CapsuleColliderComponent>().Height, 1.0f);
    EXPECT_FALSE(cmc.CeilingBlocked);

    // 3. Move crouched player underneath LowCeiling (z = -5.0, bottom at y = 0.5 + 0.5 = 1.0m)
    scene->GetPhysicsWorld()->SetCharacterPosition((uint32_t)player.GetHandle(), glm::vec3(0.0f, 1.02f, -5.0f));
    player.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.02f, -5.0f);

    // Release crouch while ceiling is overhead -> Ceiling Raycast MUST keep player crouched!
    input.WantsCrouch = false;
    cmc.UpdateMovement(dt, input, scene.get(), player);
    scene->OnUpdateRuntime(dt);
    EXPECT_FALSE(cmc.CanStandUp(scene.get(), player));
    EXPECT_TRUE(cmc.CeilingBlocked);
    EXPECT_TRUE(cmc.IsCrouching);
    EXPECT_EQ(cmc.Mode, MovementMode::Crouching);
    EXPECT_FLOAT_EQ(player.GetComponent<CapsuleColliderComponent>().Height, 1.0f);

    // 4. Exit ceiling back to open sky (z = 2.0) -> now Ceiling Raycast clears and player stands up!
    scene->GetPhysicsWorld()->SetCharacterPosition((uint32_t)player.GetHandle(), glm::vec3(0.0f, 1.02f, 2.0f));
    player.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.02f, 2.0f);
    cmc.UpdateMovement(dt, input, scene.get(), player);
    scene->OnUpdateRuntime(dt);
    EXPECT_TRUE(cmc.CanStandUp(scene.get(), player));
    EXPECT_FALSE(cmc.CeilingBlocked);
    EXPECT_FALSE(cmc.IsCrouching);
    EXPECT_EQ(cmc.Mode, MovementMode::Walking);
    EXPECT_FLOAT_EQ(player.GetComponent<CapsuleColliderComponent>().Height, 1.8f);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

// -----------------------------------------------------------------------------
// Test 9: Playground MovingPlatforms/CrouchTunnel Spawn & Incline Ramp Slope Slide
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, SlopeSlide_AcceleratesDownhillOnInclineRampAndPlaygroundSetup) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    PlaygroundSetupSettings settings;
    settings.IncludeTargetDummy = false;
    settings.IncludeCombatEnemy = false;
    settings.IncludeMovingPlatforms = true;
    settings.IncludeCrouchTunnel = true;
    GameplayPhysicsAutomations::SetupPlatformerPlayground(scene, settings, false);

    // Verify Playground spawns Kinematic Elevator, Shuttle, Crouch Tunnel, and Incline Ramp
    Entity elev = scene->FindEntityByTag("Elevator_Platform");
    Entity shuttle = scene->FindEntityByTag("Moving_Shuttle_Platform");
    Entity tunnelCeil = scene->FindEntityByTag("Crouch_Tunnel_Ceiling");
    Entity ramp = scene->FindEntityByTag("Incline_Ramp");
    ASSERT_TRUE(elev.IsValid());
    ASSERT_TRUE(shuttle.IsValid());
    ASSERT_TRUE(tunnelCeil.IsValid());
    ASSERT_TRUE(ramp.IsValid());
    EXPECT_EQ(elev.GetComponent<RigidbodyComponent>().Type, RigidbodyComponent::BodyType::Kinematic);
    EXPECT_EQ(elev.GetComponent<NativeScriptComponent>().ScriptName, "MovingPlatformScript");

    // Test real downhill Slope Slide on a 25-degree incline ramp facing -Z
    auto slideScene = std::make_shared<Scene>();
    Entity slideRamp = slideScene->CreateEntity("TestRamp");
    slideRamp.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 2.0f, 0.0f);
    slideRamp.GetComponent<TransformComponent>().Rotation = glm::vec3(glm::radians(-25.0f), 0.0f, 0.0f);
    slideRamp.AddComponent<BoxColliderComponent>().Size = glm::vec3(3.0f, 0.25f, 6.0f);
    slideRamp.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    Entity slider = slideScene->CreateEntity("SliderPlayer");
    slider.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 3.25f, 1.0f);
    auto& sliderCap = slider.AddComponent<CapsuleColliderComponent>();
    sliderCap.Height = 1.8f;
    sliderCap.Radius = 0.4f;
    slider.AddComponent<CharacterControllerComponent>();

    CharacterMovementComponent cmc;
    cmc.StandingHeight = 1.8f;
    cmc.CrouchingHeight = 1.0f;
    cmc.CurrentCapsuleHeight = 1.8f;

    slideScene->OnRuntimeStart();

    const float dt = 1.0f / 60.0f;
    MovementInput settle;
    for (int i = 0; i < 15; ++i) {
        cmc.UpdateMovement(dt, settle, slideScene.get(), slider);
        slideScene->OnUpdateRuntime(dt);
    }
    EXPECT_TRUE(cmc.IsGrounded);
    EXPECT_LT(cmc.GroundNormal.y, 0.94f); // Standing on ~25 deg ramp

    // Initiate crouch on incline ramp -> immediately enters downhill Slope Slide and shrinks capsule
    float startZ = slider.GetComponent<TransformComponent>().Translation.z;
    MovementInput crouchSlide;
    crouchSlide.WantsCrouch = true;
    for (int i = 0; i < 20; ++i) {
        cmc.UpdateMovement(dt, crouchSlide, slideScene.get(), slider);
        slideScene->OnUpdateRuntime(dt);
    }

    EXPECT_TRUE(cmc.IsSliding);
    EXPECT_EQ(cmc.Mode, MovementMode::Sliding);
    EXPECT_FLOAT_EQ(slider.GetComponent<CapsuleColliderComponent>().Height, 1.0f);
    EXPECT_LT(slider.GetComponent<TransformComponent>().Translation.z, startZ - 0.3f); // Slid downhill along -Z
    EXPECT_GT(cmc.GetCurrentHorizontalSpeed(), cmc.CrouchSpeed);

    slideScene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

// -----------------------------------------------------------------------------
// Test 10: Scene Save/Load & DuplicateEntity Serialization of CharacterMovementComponent
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, Serialization_SceneSaveLoadAndDuplicatePreservesAllSettings) {
    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("CustomHero");
    auto& cmc = player.AddComponent<CharacterMovementComponent>();

    cmc.WalkSpeed = 7.25f;
    cmc.SprintSpeed = 13.5f;
    cmc.CrouchSpeed = 3.15f;
    cmc.Acceleration = 60.0f;
    cmc.MaxSlopeAngle = glm::radians(42.5f);
    cmc.MaxStepHeight = 0.55f;
    cmc.SlopeSlideFriction = 0.65f;
    cmc.SlopeSlideGravityBoost = 1.6f;
    cmc.JumpZVelocity = 11.2f;
    cmc.AirControl = 0.72f;
    cmc.AirFriction = 0.25f;
    cmc.GravityScale = 2.1f;
    cmc.MaxJumpCount = 2;
    cmc.CoyoteTimeDuration = 0.22f;
    cmc.JumpBufferDuration = 0.18f;
    cmc.MinSlideSpeed = 4.2f;
    cmc.MaxSlideSpeed = 16.5f;
    cmc.SlideImpulseBoost = 2.8f;
    cmc.SlideSlopeThresholdAngle = glm::radians(16.0f);
    cmc.ImpartPlatformVelocity = true;
    cmc.ImpartPlatformMomentumOnJump = false;
    cmc.MaxPlatformInheritedVelocity = 19.0f;
    cmc.StandingHeight = 2.0f;
    cmc.CrouchingHeight = 0.9f;
    cmc.CapsuleRadius = 0.35f;

    // 1. Verify DuplicateEntity copies CharacterMovementComponent via AllComponents
    Entity dup = scene->DuplicateEntity(player);
    ASSERT_TRUE(dup.IsValid());
    ASSERT_TRUE(dup.HasComponent<CharacterMovementComponent>());
    EXPECT_FLOAT_EQ(dup.GetComponent<CharacterMovementComponent>().WalkSpeed, 7.25f);
    EXPECT_EQ(dup.GetComponent<CharacterMovementComponent>().MaxJumpCount, 2);
    EXPECT_FLOAT_EQ(dup.GetComponent<CharacterMovementComponent>().StandingHeight, 2.0f);

    // 2. Verify full .exlvl Scene Save -> Load round-trip
    std::string scenePath = (std::filesystem::temp_directory_path() / "test_cmc_roundtrip.exlvl").string();
    {
        SceneSerializer serializer(scene);
        serializer.Serialize(scenePath);
    }

    auto loadedScene = std::make_shared<Scene>();
    {
        SceneSerializer serializer(loadedScene);
        ASSERT_TRUE(serializer.Deserialize(scenePath));
    }

    Entity loadedPlayer = loadedScene->FindEntityByTag("CustomHero");
    ASSERT_TRUE(loadedPlayer.IsValid());
    ASSERT_TRUE(loadedPlayer.HasComponent<CharacterMovementComponent>());
    const auto& lcmc = loadedPlayer.GetComponent<CharacterMovementComponent>();

    EXPECT_FLOAT_EQ(lcmc.WalkSpeed, 7.25f);
    EXPECT_FLOAT_EQ(lcmc.SprintSpeed, 13.5f);
    EXPECT_FLOAT_EQ(lcmc.CrouchSpeed, 3.15f);
    EXPECT_FLOAT_EQ(lcmc.Acceleration, 60.0f);
    EXPECT_NEAR(lcmc.MaxSlopeAngle, glm::radians(42.5f), 0.001f);
    EXPECT_FLOAT_EQ(lcmc.MaxStepHeight, 0.55f);
    EXPECT_FLOAT_EQ(lcmc.SlopeSlideFriction, 0.65f);
    EXPECT_FLOAT_EQ(lcmc.SlopeSlideGravityBoost, 1.6f);
    EXPECT_FLOAT_EQ(lcmc.JumpZVelocity, 11.2f);
    EXPECT_FLOAT_EQ(lcmc.AirControl, 0.72f);
    EXPECT_FLOAT_EQ(lcmc.AirFriction, 0.25f);
    EXPECT_FLOAT_EQ(lcmc.GravityScale, 2.1f);
    EXPECT_EQ(lcmc.MaxJumpCount, 2);
    EXPECT_FLOAT_EQ(lcmc.CoyoteTimeDuration, 0.22f);
    EXPECT_FLOAT_EQ(lcmc.JumpBufferDuration, 0.18f);
    EXPECT_FLOAT_EQ(lcmc.MinSlideSpeed, 4.2f);
    EXPECT_FLOAT_EQ(lcmc.MaxSlideSpeed, 16.5f);
    EXPECT_FLOAT_EQ(lcmc.SlideImpulseBoost, 2.8f);
    EXPECT_NEAR(lcmc.SlideSlopeThresholdAngle, glm::radians(16.0f), 0.001f);
    EXPECT_TRUE(lcmc.ImpartPlatformVelocity);
    EXPECT_FALSE(lcmc.ImpartPlatformMomentumOnJump);
    EXPECT_FLOAT_EQ(lcmc.MaxPlatformInheritedVelocity, 19.0f);
    EXPECT_FLOAT_EQ(lcmc.StandingHeight, 2.0f);
    EXPECT_FLOAT_EQ(lcmc.CrouchingHeight, 0.9f);
    EXPECT_FLOAT_EQ(lcmc.CapsuleRadius, 0.35f);

    std::filesystem::remove(scenePath);
}

// -----------------------------------------------------------------------------
// Test 11: Full End-to-End Playtest after Scene Save/Reload
// Exercises: Serialized CharacterMovementComponent, Moving Elevator, Crouch Tunnel,
// Surface Footsteps via AnimNotify, Lock-On & Combat Hit vs Interactive Target Dummy
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, FullPlaytestIntegration_PlaygroundSaveReloadAndSystems) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto authorScene = std::make_shared<Scene>();

    PlaygroundSetupSettings pgSettings;
    pgSettings.IncludeMovingPlatforms = true;
    pgSettings.IncludeCrouchTunnel = true;
    pgSettings.IncludeTargetDummy = true;
    pgSettings.IncludeCombatEnemy = true;
    GameplayPhysicsAutomations::SetupPlatformerPlayground(authorScene, pgSettings, false);

    // Spawn player and tune Inspector settings directly on CharacterMovementComponent
    CharacterSetupSettings charSettings;
    charSettings.CharacterName = "PlaytestHero";
    charSettings.SpawnPosition = { -0.5f, 1.4f, 7.5f };
    Entity hero = GameplayPhysicsAutomations::SetupThirdPersonCharacter(authorScene, charSettings, false);
    ASSERT_TRUE(hero.IsValid());

    auto& heroCmc = hero.GetComponent<CharacterMovementComponent>();
    heroCmc.MaxJumpCount = 2;
    heroCmc.JumpZVelocity = 9.8f;
    heroCmc.CrouchSpeed = 3.2f;

    // Save authored level to disk & reload into fresh runtime Scene
    std::string levelPath = (std::filesystem::temp_directory_path() / "test_full_playtest.exlvl").string();
    {
        SceneSerializer serializer(authorScene);
        serializer.Serialize(levelPath);
    }

    auto playScene = std::make_shared<Scene>();
    {
        SceneSerializer serializer(playScene);
        ASSERT_TRUE(serializer.Deserialize(levelPath));
    }

    Entity reloadedHero = playScene->FindEntityByTag("PlaytestHero");
    Entity reloadedElev = playScene->FindEntityByTag("Elevator_Platform");
    Entity reloadedTunnel = playScene->FindEntityByTag("Crouch_Tunnel_Ceiling");
    Entity reloadedDummy = playScene->FindEntityByTag("InteractiveTargetDummy");
    ASSERT_TRUE(reloadedHero.IsValid());
    ASSERT_TRUE(reloadedElev.IsValid());
    ASSERT_TRUE(reloadedTunnel.IsValid());
    ASSERT_TRUE(reloadedDummy.IsValid());

    // Confirm CharacterMovementComponent Inspector tweaks survived reload
    ASSERT_TRUE(reloadedHero.HasComponent<CharacterMovementComponent>());
    EXPECT_EQ(reloadedHero.GetComponent<CharacterMovementComponent>().MaxJumpCount, 2);
    EXPECT_FLOAT_EQ(reloadedHero.GetComponent<CharacterMovementComponent>().JumpZVelocity, 9.8f);
    EXPECT_FLOAT_EQ(reloadedHero.GetComponent<CharacterMovementComponent>().CrouchSpeed, 3.2f);

    // Attach timeline AnimNotifies to verify runtime animation dispatch inside reloaded playtest
    auto playClip = CreateRef<AnimationClip>();
    playClip->Name = "PlaytestStride";
    playClip->TicksPerSecond = 25.0f;
    playClip->Duration = 50.0f;
    playClip->AddNotify("Footstep_Left", 0.10f);
    playClip->AddNotify("Attack_Swing_Start", 0.25f, "0.4");
    auto& animComp = reloadedHero.HasComponent<AnimatorComponent>()
        ? reloadedHero.GetComponent<AnimatorComponent>()
        : reloadedHero.AddComponent<AnimatorComponent>();
    animComp.RuntimeAnimator = CreateRef<Animator>();
    animComp.RuntimeAnimator->PlayAnimation(playClip, true);
    if (!reloadedHero.HasComponent<MeleeWeaponTracerComponent>()) {
        reloadedHero.AddComponent<MeleeWeaponTracerComponent>();
    }

    playScene->OnRuntimeStart();

    auto* heroScript = dynamic_cast<ThirdPersonCharacterScript*>(reloadedHero.GetComponent<NativeScriptComponent>().Instance);
    EXPECT_NE(heroScript, nullptr);
    if (heroScript) {
        heroScript->LockOnMaxDistance = 25.0f;
        heroScript->CameraYaw = 140.0f; // Face toward InteractiveTargetDummy (-2.5, 2.0, 9.5) with clear LOS

        float elevStartY = reloadedElev.GetComponent<TransformComponent>().Translation.y;

        // Step simulation 0.35s -> triggers Elevator motion + AnimNotifies (Footstep_Left + Attack_Swing_Start)
        const float dt = 1.0f / 60.0f;
        for (int i = 0; i < 21; ++i) {
            playScene->OnUpdateRuntime(dt);
        }

        EXPECT_GT(reloadedElev.GetComponent<TransformComponent>().Translation.y, elevStartY + 0.3f);
        EXPECT_EQ(heroScript->LastAnimNotify, "Attack_Swing_Start");
        EXPECT_TRUE(reloadedHero.GetComponent<MeleeWeaponTracerComponent>().IsActive);
        EXPECT_FALSE(heroScript->LastFootstepSound.empty());

        // Test Lock-On against Target Dummy
        EXPECT_TRUE(heroScript->ToggleLockOn());
        EXPECT_TRUE(heroScript->IsLockedOn());
        EXPECT_EQ(heroScript->GetLockOnTarget().GetHandle(), reloadedDummy.GetHandle());
    }

    playScene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
    std::filesystem::remove(levelPath);
}

// -----------------------------------------------------------------------------
// Test 11: Root (unparented) CharacterControllerComponent Transform Teleportation
// -----------------------------------------------------------------------------
TEST(KinematicCharacterControllerTests, RootCharacterVirtual_TransformTeleportSyncsPhysicsAndContacts) {
    PhysicsWorld::Init();
    auto scene = std::make_shared<Scene>();

    // Origin floor at Y = 0
    Entity startFloor = scene->CreateEntity("StartFloor");
    startFloor.GetComponent<TransformComponent>().Translation = { 0.0f, -0.5f, 0.0f };
    startFloor.AddComponent<BoxColliderComponent>().Size = { 10.0f, 1.0f, 10.0f };
    startFloor.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    // Far teleport destination platform at (25, 4, -30)
    Entity destFloor = scene->CreateEntity("DestFloor");
    destFloor.GetComponent<TransformComponent>().Translation = { 25.0f, 4.0f, -30.0f };
    destFloor.AddComponent<BoxColliderComponent>().Size = { 10.0f, 1.0f, 10.0f };
    destFloor.AddComponent<RigidbodyComponent>().Type = RigidbodyComponent::BodyType::Static;

    // Root CharacterController player (Parent == entt::null)
    Entity player = scene->CreateEntity("FPSPlayer");
    player.GetComponent<TransformComponent>().Translation = { 0.0f, 1.2f, 0.0f };
    auto& cap = player.AddComponent<CapsuleColliderComponent>();
    cap.Height = 1.8f;
    cap.Radius = 0.4f;
    player.AddComponent<CharacterControllerComponent>();

    scene->OnRuntimeStart();

    const float dt = 1.0f / 60.0f;
    for (int i = 0; i < 20; ++i) {
        scene->UpdateRuntime(dt);
    }

    // Teleport root player directly via TransformComponent (as Lua SetEntityPosition does)
    auto& tc = player.GetComponent<TransformComponent>();
    tc.Translation = { 25.0f, 5.6f, -30.0f };
    tc.Rotation = { 0.0f, glm::radians(90.0f), 0.0f };

    // Step simulation and verify CharacterVirtual teleported instead of snapping back to (0, y, 0)
    for (int i = 0; i < 15; ++i) {
        scene->UpdateRuntime(dt);
    }

    const auto& postTc = player.GetComponent<TransformComponent>();
    EXPECT_NEAR(postTc.Translation.x, 25.0f, 0.1f);
    EXPECT_NEAR(postTc.Translation.z, -30.0f, 0.1f);
    EXPECT_GT(postTc.Translation.y, 4.5f);
    EXPECT_NEAR(postTc.Rotation.y, glm::radians(90.0f), 0.02f);

    if (auto* pw = scene->GetPhysicsWorld()) {
        EXPECT_TRUE(pw->IsCharacterOnGround((uint32_t)player.GetHandle()));
    }

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}
