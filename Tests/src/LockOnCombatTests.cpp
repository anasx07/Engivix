#include <gtest/gtest.h>
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Gameplay/TargetDummyScript.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include "Engivix/Animation/BlendSpace2D.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Input.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/InputManager.h"
#include "Engivix/Window.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <cmath>

using namespace Engivix;

namespace {
    class HeadlessTestWindow : public IPlatformWindow {
    public:
        void ProcessEvents() override {}
        void OnUpdate() override {}
        unsigned int GetWidth() const override { return 1280; }
        unsigned int GetHeight() const override { return 720; }
        void SetTitle(const std::string&) override {}
        void SetVSync(bool) override {}
        bool IsVSync() const override { return false; }
        void Close() override {}
        bool IsClosed() const override { return false; }
        void SetCursor(int) override {}
        void* GetNativeWindow() const override { return nullptr; }
        void MakeContextCurrent() override {}
        void SetEventCallback(const EventCallbackFn&) override {}
    };

    Entity SpawnDummyTarget(const std::shared_ptr<Scene>& scene, const std::string& name, const glm::vec3& pos, bool isDead = false) {
        Entity enemy = scene->CreateEntity(name);
        enemy.GetComponent<TransformComponent>().Translation = pos;
        auto& combat = enemy.AddComponent<CombatComponent>();
        combat.MaxHealth = 100.0f;
        combat.Health = isDead ? 0.0f : 100.0f;
        combat.IsDead = isDead;
        enemy.AddComponent<HurtboxComponent>();
        return enemy;
    }
}

TEST(LockOnCombatTests, AcquireAndToggleNearestValidTarget) {
    auto scene = std::make_shared<Scene>();

    Entity player = scene->CreateEntity("Player");
    player.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();
    player.AddComponent<AnimatorComponent>();

    // Non-combat crate closer than enemies -> must be ignored
    Entity crate = scene->CreateEntity("WoodCrate");
    crate.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, -2.0f };

    // Dead enemy closer than living ones -> must be ignored
    SpawnDummyTarget(scene, "DeadEnemy", { 0.0f, 0.0f, -3.5f }, true);

    // Living enemies in front (-Z)
    Entity nearEnemy = SpawnDummyTarget(scene, "NearEnemy", { 0.0f, 0.0f, -6.0f }, false);
    SpawnDummyTarget(scene, "FarEnemy", { 0.0f, 0.0f, -15.0f }, false);

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->CameraYaw = 0.0f; // Looking toward -Z

    EXPECT_FALSE(script->IsLockedOn());
    EXPECT_TRUE(script->AcquireLockOnTarget());
    EXPECT_TRUE(script->IsLockedOn());
    EXPECT_TRUE(script->IsStrafing());
    EXPECT_EQ(script->GetLockOnTarget().GetHandle(), nearEnemy.GetHandle());

    auto& cmc = script->GetMovement();
    EXPECT_FALSE(cmc.OrientRotationToMovement);
    EXPECT_TRUE(cmc.UseControllerDesiredRotation);

    // Toggle off restores free orient-to-movement locomotion
    EXPECT_FALSE(script->ToggleLockOn());
    EXPECT_FALSE(script->IsLockedOn());
    EXPECT_FALSE(script->IsStrafing());
    EXPECT_TRUE(cmc.OrientRotationToMovement);
    EXPECT_FALSE(cmc.UseControllerDesiredRotation);

    scene->OnRuntimeStop();
}

TEST(LockOnCombatTests, SwitchTargetLeftAndRight) {
    auto scene = std::make_shared<Scene>();

    Entity player = scene->CreateEntity("Player");
    player.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    Entity leftEnemy   = SpawnDummyTarget(scene, "LeftEnemy",   { -4.0f, 0.0f, -8.0f });
    Entity centerEnemy = SpawnDummyTarget(scene, "CenterEnemy", {  0.0f, 0.0f, -7.0f });
    Entity rightEnemy  = SpawnDummyTarget(scene, "RightEnemy",  {  4.0f, 0.0f, -8.0f });

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->CameraYaw = 0.0f;

    ASSERT_TRUE(script->SetLockOnTarget(centerEnemy));
    EXPECT_EQ(script->GetLockOnTarget().GetHandle(), centerEnemy.GetHandle());

    // Switch right (+1.0f) -> should pick RightEnemy
    EXPECT_TRUE(script->SwitchLockOnTarget(1.0f));
    EXPECT_EQ(script->GetLockOnTarget().GetHandle(), rightEnemy.GetHandle());

    // Switch left (-1.0f) twice -> back to center or left
    EXPECT_TRUE(script->SwitchLockOnTarget(-1.0f));
    EXPECT_EQ(script->GetLockOnTarget().GetHandle(), centerEnemy.GetHandle());

    EXPECT_TRUE(script->SwitchLockOnTarget(-1.0f));
    EXPECT_EQ(script->GetLockOnTarget().GetHandle(), leftEnemy.GetHandle());

    scene->OnRuntimeStop();
}

TEST(LockOnCombatTests, AutoUnlockOnTargetDeathOrOutOfRange) {
    ServiceRegistry registry;
    HeadlessTestWindow window;
    InputManager inputManager(window);
    registry.SetInstance(inputManager);

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("Player");
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    Entity enemy = SpawnDummyTarget(scene, "Enemy", { 0.0f, 0.0f, -8.0f });

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->LockOnBreakDistance = 20.0f;

    ASSERT_TRUE(script->SetLockOnTarget(enemy));
    EXPECT_TRUE(script->IsLockedOn());

    // 1. Target dies -> must auto-unlock on next update
    enemy.GetComponent<CombatComponent>().IsDead = true;
    script->OnUpdate(0.016f);
    EXPECT_FALSE(script->IsLockedOn());

    // 2. Revive and lock on again, then move beyond LockOnBreakDistance -> auto-unlock
    enemy.GetComponent<CombatComponent>().IsDead = false;
    ASSERT_TRUE(script->SetLockOnTarget(enemy));
    enemy.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, -25.0f };
    script->OnUpdate(0.016f);
    EXPECT_FALSE(script->IsLockedOn());

    scene->OnRuntimeStop();
    registry.ShutdownAll();
}

TEST(LockOnCombatTests, DirectionalStrafingUpdatesRotationAndBlendSpace2D) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();
    ServiceRegistry registry;
    HeadlessTestWindow window;
    InputManager inputManager(window);
    registry.SetInstance(inputManager);

    auto scene = std::make_shared<Scene>();

    // Static Floor with top at Y = 0.5f
    Entity floorEnt = scene->CreateEntity("StaticFloor");
    floorEnt.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
    auto& floorBc = floorEnt.AddComponent<BoxColliderComponent>();
    floorBc.Size = { 30.0f, 0.5f, 30.0f };

    Entity player = scene->CreateEntity("StrafePlayer");
    auto& tc = player.GetComponent<TransformComponent>();
    tc.Translation = { 0.0f, 0.5f, 0.0f };
    tc.Rotation = { 0.0f, 0.0f, 0.0f }; // Initially facing -Z

    auto& cc = player.AddComponent<CharacterControllerComponent>();
    cc.Mass = 75.0f;
    auto& cap = player.AddComponent<CapsuleColliderComponent>();
    cap.Height = 1.8f;
    cap.Radius = 0.4f;
    cap.Offset = { 0.0f, 0.9f, 0.0f };

    auto& anim = player.AddComponent<AnimatorComponent>();
    auto bs2D = CreateRef<BlendSpace2D>();
    bs2D->Name = "StrafeBS";
    bs2D->XMin = -180.0f;
    bs2D->XMax = 180.0f;
    bs2D->YMin = 0.0f;
    bs2D->YMax = 10.0f;
    anim.SetBlendSpace2D(bs2D);

    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    // Enemy to the East (+X) -> camera & player must rotate to -90 deg (-pi/2 rad) to face +X
    Entity eastEnemy = SpawnDummyTarget(scene, "EastEnemy", { 12.0f, 0.5f, 0.0f });

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->CameraYaw = -90.0f; // Looking East toward EastEnemy
    script->TurnSmoothing = 30.0f;
    script->LockOnCameraSmoothing = 25.0f;

    ASSERT_TRUE(script->SetLockOnTarget(eastEnemy));

    // Settle onto floor & orient toward EastEnemy
    for (int i = 0; i < 15; ++i) {
        scene->OnUpdateRuntime(0.016f);
    }

    // Hold 'A' (Strafe Left) -> player orbits North (-Z) while continuously facing EastEnemy: DirectionAngle ~ -90 deg
    inputManager.GetState().SetKeyState(KeyCode::A, true);
    for (int i = 0; i < 25; ++i) {
        scene->OnUpdateRuntime(0.016f);
    }

    auto getActualYaw = [](const TransformComponent& transform) {
        glm::vec3 fwd = transform.GetOrientation() * glm::vec3(0.0f, 0.0f, -1.0f);
        return std::atan2(-fwd.x, -fwd.z);
    };

    glm::vec3 eastPos = eastEnemy.GetComponent<TransformComponent>().Translation;
    float expectedYawLeft = std::atan2(-(eastPos.x - tc.Translation.x), -(eastPos.z - tc.Translation.z));
    EXPECT_NEAR(getActualYaw(tc), expectedYawLeft, 0.08f);
    EXPECT_NEAR(script->GetCurrentDirectionAngle(), -90.0f, 12.0f);
    EXPECT_NEAR(anim.BlendSpaceDirection, -90.0f, 12.0f);
    EXPECT_GT(anim.BlendSpaceSpeed, 2.5f);
    EXPECT_NEAR(anim.RuntimeAnimator->GetBlendSpace2DPosition().x, -90.0f, 12.0f);

    // Release 'A', Hold 'D' (Strafe Right) -> player orbits South (+Z) while facing EastEnemy: DirectionAngle ~ +90 deg
    inputManager.GetState().SetKeyState(KeyCode::A, false);
    inputManager.GetState().SetKeyState(KeyCode::D, true);
    for (int i = 0; i < 35; ++i) {
        scene->OnUpdateRuntime(0.016f);
    }
    float expectedYawRight = std::atan2(-(eastPos.x - tc.Translation.x), -(eastPos.z - tc.Translation.z));
    EXPECT_NEAR(getActualYaw(tc), expectedYawRight, 0.08f);
    EXPECT_NEAR(script->GetCurrentDirectionAngle(), 90.0f, 12.0f);
    EXPECT_GT(anim.BlendSpaceSpeed, 2.5f);

    // Release 'D', Hold 'S' (Backpedal) -> player retreats West while facing EastEnemy: |DirectionAngle| ~ 180 deg
    inputManager.GetState().SetKeyState(KeyCode::D, false);
    inputManager.GetState().SetKeyState(KeyCode::S, true);
    for (int i = 0; i < 35; ++i) {
        scene->OnUpdateRuntime(0.016f);
    }
    float expectedYawBack = std::atan2(-(eastPos.x - tc.Translation.x), -(eastPos.z - tc.Translation.z));
    EXPECT_NEAR(getActualYaw(tc), expectedYawBack, 0.08f);
    EXPECT_NEAR(std::abs(script->GetCurrentDirectionAngle()), 180.0f, 15.0f);
    EXPECT_GT(anim.BlendSpaceSpeed, 2.5f);

    scene->OnRuntimeStop();
    registry.ShutdownAll();
    PhysicsWorld::Shutdown();
}

TEST(LockOnCombatTests, CameraTracksLockedTargetAndReticlePosition) {
    ServiceRegistry registry;
    HeadlessTestWindow window;
    InputManager inputManager(window);
    registry.SetInstance(inputManager);

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("CamPlayer");
    player.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    // Enemy positioned to the South-East (+5, 0, +5) behind player initially
    Entity enemy = SpawnDummyTarget(scene, "TargetEnemy", { 5.0f, 0.0f, 5.0f });

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->CameraYaw = 0.0f; // Initially facing -Z (0 deg)
    script->LockOnCameraSmoothing = 20.0f;

    ASSERT_TRUE(script->SetLockOnTarget(enemy));

    // Run several updates so camera smoothly swings to face (5, 0, 5):
    // atan2(-5, -5) = -135 degrees
    for (int i = 0; i < 30; ++i) {
        script->OnUpdate(0.016f);
    }

    EXPECT_NEAR(script->CameraYaw, -135.0f, 5.0f);

    // Verify reticle position aligns with enemy position + LockOnReticleOffset
    glm::vec3 expectedReticle = enemy.GetComponent<TransformComponent>().Translation + script->LockOnReticleOffset;
    glm::vec3 actualReticle = script->GetLockOnReticleWorldPosition();
    EXPECT_NEAR(actualReticle.x, expectedReticle.x, 0.01f);
    EXPECT_NEAR(actualReticle.y, expectedReticle.y, 0.01f);
    EXPECT_NEAR(actualReticle.z, expectedReticle.z, 0.01f);

    scene->OnRuntimeStop();
    registry.ShutdownAll();
}

TEST(LockOnCombatTests, GameplayTagsAndInputToggleWithTab) {
    ServiceRegistry registry;
    HeadlessTestWindow window;
    InputManager inputManager(window);
    registry.SetInstance(inputManager);

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("TagPlayer");
    player.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
    auto& tags = player.AddComponent<GameplayTagComponent>();
    auto& nsc = player.AddComponent<NativeScriptComponent>();
    nsc.Bind<ThirdPersonCharacterScript>();

    SpawnDummyTarget(scene, "LockTarget", { 0.0f, 0.0f, -8.0f });

    scene->OnRuntimeStart();

    auto* script = static_cast<ThirdPersonCharacterScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    script->CameraYaw = 0.0f;

    EXPECT_FALSE(tags.HasTag("State.LockedOn"));
    EXPECT_FALSE(tags.HasTag("State.Strafing"));

    // Press Tab to toggle Lock-On ON
    inputManager.GetState().SetKeyState(KeyCode::Tab, true);
    script->OnUpdate(0.016f);
    EXPECT_TRUE(script->IsLockedOn());
    EXPECT_TRUE(tags.HasTag("State.LockedOn"));
    EXPECT_TRUE(tags.HasTag("State.Strafing"));

    // Release Tab then press Tab again to toggle Lock-On OFF
    inputManager.GetState().SetKeyState(KeyCode::Tab, false);
    inputManager.BeginFrame();
    script->OnUpdate(0.016f);
    EXPECT_TRUE(script->IsLockedOn());

    inputManager.GetState().SetKeyState(KeyCode::Tab, true);
    script->OnUpdate(0.016f);
    EXPECT_FALSE(script->IsLockedOn());
    EXPECT_FALSE(tags.HasTag("State.LockedOn"));
    EXPECT_FALSE(tags.HasTag("State.Strafing"));

    scene->OnRuntimeStop();
    registry.ShutdownAll();
}
