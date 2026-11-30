#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Gameplay/TargetDummyScript.h"
#include "Engivix/Gameplay/ThirdPersonCharacterScript.h"
#include "Engivix/Gameplay/Combat/CombatSystem.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include <glm/gtc/constants.hpp>

using namespace Engivix;

TEST(TargetDummyTests, AutomatedSetup_ConfiguresAllComponentsAndState) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings settings;
    settings.Name = "TestDummy";
    settings.SpawnPosition = glm::vec3(0.0f, 1.5f, 0.0f);
    settings.MaxHealth = 150.0f;
    settings.MaxPoise = 70.0f;
    settings.EnableHealthBar = true;

    Entity dummy = GameplayPhysicsAutomations::SetupTargetDummy(scene, settings, false);
    scene->OnRuntimeStart();

    EXPECT_TRUE(dummy.IsValid());
    EXPECT_TRUE(dummy.HasComponent<TransformComponent>());
    EXPECT_TRUE(dummy.HasComponent<MeshRendererComponent>());
    EXPECT_TRUE(dummy.HasComponent<CapsuleColliderComponent>());
    EXPECT_TRUE(dummy.HasComponent<RigidbodyComponent>());
    EXPECT_TRUE(dummy.HasComponent<CombatComponent>());
    EXPECT_TRUE(dummy.HasComponent<HurtboxComponent>());
    EXPECT_TRUE(dummy.HasComponent<FloatingHealthBarComponent>());
    EXPECT_TRUE(dummy.HasComponent<NativeScriptComponent>());

    auto& combat = dummy.GetComponent<CombatComponent>();
    EXPECT_FLOAT_EQ(combat.Health, 150.0f);
    EXPECT_FLOAT_EQ(combat.MaxHealth, 150.0f);
    EXPECT_FLOAT_EQ(combat.Poise, 70.0f);
    EXPECT_FLOAT_EQ(combat.MaxPoise, 70.0f);
    EXPECT_FALSE(combat.IsDead);
    EXPECT_FALSE(combat.IsStaggered);

    auto& hurtbox = dummy.GetComponent<HurtboxComponent>();
    EXPECT_EQ(hurtbox.Hurtboxes.size(), 3u); // Head, Torso, Legs

    auto& nsc = dummy.GetComponent<NativeScriptComponent>();
    auto* script = dynamic_cast<TargetDummyScript*>(nsc.Instance);
    ASSERT_NE(script, nullptr);
    EXPECT_EQ(script->State, ETargetDummyState::Idle);
    EXPECT_FLOAT_EQ(script->GetHealthRatio(), 1.0f);
    EXPECT_FLOAT_EQ(script->GetPoiseRatio(), 1.0f);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, LocalizedMeleeAttack_HeadshotMultiplierApplied) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings settings;
    settings.SpawnPosition = glm::vec3(0.0f, 0.0f, 0.0f);
    settings.MaxHealth = 200.0f;
    Entity dummy = GameplayPhysicsAutomations::SetupTargetDummy(scene, settings, false);

    // Attacker entity sweeping weapon tracer directly across dummy's head (y = 1.65m)
    auto attacker = scene->CreateEntity("Attacker");
    auto& atkTracer = attacker.AddComponent<MeleeWeaponTracerComponent>();
    atkTracer.TracerRadius = 0.2f;
    atkTracer.BaseDamage = 40.0f;
    atkTracer.BasePoiseDamage = 20.0f;
    atkTracer.StartAttack(0.5f);

    atkTracer.PreviousSamplePositions = {
        glm::vec3(-1.0f, 1.65f, 0.0f),
        glm::vec3(-1.0f, 1.70f, 0.0f)
    };
    atkTracer.CurrentSamplePositions = {
        glm::vec3(1.0f, 1.65f, 0.0f),
        glm::vec3(1.0f, 1.70f, 0.0f)
    };
    atkTracer.HasPreviousFrame = true;

    scene->OnRuntimeStart();

    auto* script = dynamic_cast<TargetDummyScript*>(dummy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(script, nullptr);

    DamageEvent recordedEvent;
    bool callbackFired = false;
    script->OnDummyHit = [&](const DamageEvent& ev) {
        recordedEvent = ev;
        callbackFired = true;
    };

    CombatSystem::Update(scene.get(), 0.016f);

    EXPECT_TRUE(callbackFired);
    // 40 base damage * 2.0 headshot multiplier = 80 damage
    EXPECT_FLOAT_EQ(recordedEvent.BodyPartMultiplier, 2.0f);
    EXPECT_FLOAT_EQ(recordedEvent.FinalDamage, 80.0f);
    EXPECT_FLOAT_EQ(dummy.GetComponent<CombatComponent>().Health, 120.0f);
    EXPECT_FLOAT_EQ(script->GetHealthRatio(), 120.0f / 200.0f);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, HeavyCrateCollisionImpact_DamagesDummyAndTriggersWobble) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings settings;
    settings.SpawnPosition = glm::vec3(0.0f, 1.5f, 0.0f);
    settings.MaxHealth = 150.0f;
    settings.MaxPoise = 70.0f;
    Entity dummy = GameplayPhysicsAutomations::SetupTargetDummy(scene, settings, false);

    // Create a 50kg heavy physics crate colliding at 3.5 m/s
    auto crate = scene->CreateEntity("HeavyCrate");
    auto& crateTc = crate.GetComponent<TransformComponent>();
    crateTc.Translation = glm::vec3(0.0f, 1.5f, -1.2f);
    auto& crateRb = crate.AddComponent<RigidbodyComponent>();
    crateRb.Type = RigidbodyComponent::BodyType::Dynamic;
    crateRb.Mass = 50.0f;

    auto& crateImpact = crate.AddComponent<PhysicsImpactSoundComponent>();
    crateImpact.LastImpactVelocity = 3.5f;

    scene->OnRuntimeStart();

    auto* script = dynamic_cast<TargetDummyScript*>(dummy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(script, nullptr);

    bool hitCallbackFired = false;
    DamageEvent hitResult;
    script->OnDummyHit = [&](const DamageEvent& ev) {
        hitCallbackFired = true;
        hitResult = ev;
    };

    // Trigger collision contact
    script->OnCollisionBegin(crate);

    EXPECT_TRUE(hitCallbackFired);
    // Impulse J = 50kg * 3.5m/s = 175 Ns
    // Damage = 175 * 0.15 = 26.25 damage
    EXPECT_FLOAT_EQ(hitResult.FinalDamage, 26.25f);
    EXPECT_FLOAT_EQ(dummy.GetComponent<CombatComponent>().Health, 150.0f - 26.25f);
    // Poise Damage = 175 * 0.25 = 43.75 poise damage
    EXPECT_FLOAT_EQ(hitResult.FinalPoiseDamage, 43.75f);
    EXPECT_FLOAT_EQ(dummy.GetComponent<CombatComponent>().Poise, 70.0f - 43.75f);

    // Spring wobble velocity should be non-zero after impact
    EXPECT_NE(script->WobbleVelocity, glm::vec2(0.0f));

    // Update spring wobble over 50ms
    script->OnUpdate(0.05f);
    EXPECT_NE(script->WobbleAngle, glm::vec2(0.0f));

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, PoiseBreakAndStagger_ReelsBackAndRecovers) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings settings;
    settings.MaxHealth = 200.0f;
    settings.MaxPoise = 50.0f;
    Entity dummy = GameplayPhysicsAutomations::SetupTargetDummy(scene, settings, false);

    scene->OnRuntimeStart();

    auto* script = dynamic_cast<TargetDummyScript*>(dummy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(script, nullptr);

    bool staggerFired = false;
    script->OnDummyStagger = [&]() {
        staggerFired = true;
    };

    // Apply hit with 80 base poise damage (exceeding 50 max poise)
    script->ApplyDamage(40.0f, EDamageType::Physical, glm::vec3(0.0f, 0.0f, 1.0f), 80.0f);

    EXPECT_TRUE(staggerFired);
    EXPECT_TRUE(script->IsStaggered());
    EXPECT_EQ(script->State, ETargetDummyState::Staggered);
    EXPECT_FLOAT_EQ(dummy.GetComponent<CombatComponent>().Poise, 0.0f);

    // Advance time past StaggerDuration (0.85s)
    script->OnUpdate(0.90f);

    EXPECT_FALSE(script->IsStaggered());
    EXPECT_EQ(script->State, ETargetDummyState::Idle);
    // Poise restored upon recovery
    EXPECT_FLOAT_EQ(dummy.GetComponent<CombatComponent>().Poise, 50.0f);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, FatalDamage_TriggersDeathFallAndDisablesHurtbox) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings settings;
    settings.SpawnPosition = glm::vec3(0.0f, 1.5f, 0.0f);
    settings.MaxHealth = 100.0f;
    Entity dummy = GameplayPhysicsAutomations::SetupTargetDummy(scene, settings, false);

    scene->OnRuntimeStart();

    auto* script = dynamic_cast<TargetDummyScript*>(dummy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(script, nullptr);

    bool deathFired = false;
    script->OnDummyDeath = [&]() {
        deathFired = true;
    };

    // Apply lethal damage
    script->ApplyDamage(150.0f, EDamageType::Physical, glm::vec3(0.0f, 0.0f, 1.0f));

    EXPECT_TRUE(deathFired);
    EXPECT_TRUE(script->IsDead());
    EXPECT_EQ(script->State, ETargetDummyState::Falling);
    EXPECT_FLOAT_EQ(dummy.GetComponent<CombatComponent>().Health, 0.0f);

    // Hurtbox must be disabled upon death to prevent further intercepting
    EXPECT_FALSE(dummy.GetComponent<HurtboxComponent>().Enabled);

    // Advance simulation through falling duration (0.65s)
    script->OnUpdate(0.70f);

    EXPECT_EQ(script->State, ETargetDummyState::Dead);
    auto& tc = dummy.GetComponent<TransformComponent>();
    // Pitch rotated to 90 degrees (~1.5708 rad)
    EXPECT_NEAR(tc.Rotation.x, glm::radians(90.0f), 0.02f);
    // Center of mass lowered towards the ground
    EXPECT_LT(tc.Translation.y, 1.5f);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, NavMeshPatrol_AdvancesWaypointsAndWaits) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings settings;
    settings.Name = "PatrolEnemy";
    settings.SpawnPosition = glm::vec3(0.0f, 1.0f, 0.0f);
    settings.IsPatrol = true;
    settings.PatrolWaypoints = {
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(4.0f, 1.0f, 0.0f),
        glm::vec3(8.0f, 1.0f, 0.0f)
    };

    Entity enemy = GameplayPhysicsAutomations::SetupTargetDummy(scene, settings, false);
    scene->OnRuntimeStart();

    auto* script = dynamic_cast<TargetDummyScript*>(enemy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(script, nullptr);

    EXPECT_EQ(script->Mode, EAIMode::PatrolWaypoints);
    EXPECT_EQ(script->State, ETargetDummyState::Patrolling);
    EXPECT_EQ(script->PatrolWaypoints.size(), 3u);

    // Manually supply an active path to verify waypoint progression
    script->m_ActivePath = { glm::vec3(4.0f, 1.0f, 0.0f) };
    script->m_PathIndex = 0;

    size_t reachedIndex = 999;
    script->OnWaypointReached = [&](size_t idx) {
        reachedIndex = idx;
    };

    // Move close to first waypoint
    enemy.GetComponent<TransformComponent>().Translation = glm::vec3(3.9f, 1.0f, 0.0f);
    script->OnUpdate(0.1f);

    // Upon arrival, active path clears and wait timer begins
    EXPECT_TRUE(script->m_ActivePath.empty());
    EXPECT_GT(script->m_WaitTimer, 0.0f);
    EXPECT_EQ(reachedIndex, 0u);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, PlatformerPlayground_SpawnsInteractiveTargetDummy) {
    auto scene = std::make_shared<Scene>();

    PlaygroundSetupSettings settings;
    settings.IncludeTargetDummy = true;

    GameplayPhysicsAutomations::SetupPlatformerPlayground(scene, settings, false);
    scene->OnRuntimeStart();

    bool foundDummy = false;
    for (auto [entity, tag] : scene->GetRegistry().view<TagComponent>().each()) {
        if (tag.Tag == "InteractiveTargetDummy") {
            foundDummy = true;
            Entity e(entity, scene.get());
            EXPECT_TRUE(e.HasComponent<CombatComponent>());
            EXPECT_TRUE(e.HasComponent<HurtboxComponent>());
            EXPECT_TRUE(e.HasComponent<FloatingHealthBarComponent>());
            EXPECT_TRUE(e.HasComponent<NativeScriptComponent>());
            auto* script = dynamic_cast<TargetDummyScript*>(e.GetComponent<NativeScriptComponent>().Instance);
            EXPECT_NE(script, nullptr);
            break;
        }
    }

    EXPECT_TRUE(foundDummy);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, CombatAI_AggroPerceptionAndLineOfSight) {
    PhysicsWorld::Init();
    PhysicsWorld3D::Init();

    auto scene = std::make_shared<Scene>();

    TargetDummySettings enemySettings;
    enemySettings.Name = "GuardAI";
    enemySettings.SpawnPosition = glm::vec3(0.0f, 0.0f, 0.0f);
    enemySettings.EnableCombatAI = true;
    enemySettings.AggroRadius = 10.0f;
    Entity enemy = GameplayPhysicsAutomations::SetupTargetDummy(scene, enemySettings, false);

    // Player outside aggro radius initially (z = -15m)
    Entity player = scene->CreateEntity("TestPlayer");
    auto& playerTc = player.GetComponent<TransformComponent>();
    playerTc.Translation = glm::vec3(0.0f, 0.0f, -15.0f);
    player.AddComponent<PlayerControllerComponent>();
    player.AddComponent<CombatComponent>();

    // Static concrete wall between z = -3m and z = -4m (tall enough to block LOS raycast at y = 1.45m)
    Entity wall = scene->CreateEntity("BlockingWall");
    wall.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 1.5f, -3.5f);
    auto& wallBc = wall.AddComponent<BoxColliderComponent>();
    wallBc.Size = glm::vec3(5.0f, 2.0f, 0.4f);

    scene->OnRuntimeStart();

    auto* ai = dynamic_cast<TargetDummyScript*>(enemy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(ai, nullptr);
    EXPECT_EQ(ai->Mode, EAIMode::CombatAI);
    EXPECT_TRUE(enemy.HasComponent<BlackboardComponent>());
    EXPECT_TRUE(enemy.HasComponent<BehaviorTreeComponent>());
    EXPECT_TRUE(enemy.HasComponent<MeleeWeaponTracerComponent>());

    // 1. Out of range -> no aggro
    ai->OnUpdate(0.016f);
    EXPECT_FALSE(ai->HasAggro);

    // 2. Move within AggroRadius (z = -7m), still behind wall -> LOS blocks aggro!
    playerTc.Translation = glm::vec3(0.0f, 0.0f, -7.0f);
    ai->OnUpdate(0.016f);
    EXPECT_FALSE(ai->HasAggro);

    // 3. Move in front of wall within AggroRadius (z = -2.5m) -> unobstructed LOS acquires aggro!
    playerTc.Translation = glm::vec3(0.0f, 0.0f, -2.5f);
    ai->LoseAggroRadius = 12.0f;
    ai->OnUpdate(0.016f);
    EXPECT_TRUE(ai->HasAggro);
    EXPECT_EQ(ai->TargetPlayer.GetHandle(), player.GetHandle());
    EXPECT_TRUE(enemy.GetComponent<BlackboardComponent>().Get<bool>("HasAggro"));

    // 4. Move far away beyond LoseAggroRadius -> drops aggro!
    playerTc.Translation = glm::vec3(0.0f, 0.0f, -20.0f);
    ai->OnUpdate(0.016f);
    EXPECT_FALSE(ai->HasAggro);

    scene->OnRuntimeStop();
    PhysicsWorld::Shutdown();
}

TEST(TargetDummyTests, CombatAI_ChasesPlayerAndUpdatesBehaviorTree) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings enemySettings;
    enemySettings.Name = "ChaserGuard";
    enemySettings.SpawnPosition = glm::vec3(0.0f, 0.0f, 0.0f);
    enemySettings.EnableCombatAI = true;
    enemySettings.AggroRadius = 15.0f;
    Entity enemy = GameplayPhysicsAutomations::SetupTargetDummy(scene, enemySettings, false);

    Entity player = scene->CreateEntity("ChaseTargetPlayer");
    player.GetComponent<TransformComponent>().Translation = glm::vec3(6.0f, 0.0f, -6.0f);
    player.AddComponent<PlayerControllerComponent>();
    player.AddComponent<CombatComponent>();

    scene->OnRuntimeStart();

    auto* ai = dynamic_cast<TargetDummyScript*>(enemy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(ai, nullptr);
    ai->PerceptionFOV = 360.0f;
    ai->RequireLineOfSight = false;
    ai->ChaseSpeed = 5.0f;
    ai->AttackRange = 2.0f;

    float initialDist = glm::distance(
        enemy.GetComponent<TransformComponent>().Translation,
        player.GetComponent<TransformComponent>().Translation
    );

    // Tick CombatAI for 0.6s -> must chase closer and record ChaseTarget BT node
    for (int i = 0; i < 35; ++i) {
        ai->OnUpdate(0.016f);
    }

    EXPECT_TRUE(ai->HasAggro);
    EXPECT_EQ(ai->State, ETargetDummyState::Chasing);

    float finalDist = glm::distance(
        enemy.GetComponent<TransformComponent>().Translation,
        player.GetComponent<TransformComponent>().Translation
    );
    EXPECT_LT(finalDist, initialDist - 1.5f);

    auto& bt = enemy.GetComponent<BehaviorTreeComponent>();
    EXPECT_TRUE(bt.ActiveNodesThisFrame.find("ChaseTarget") != bt.ActiveNodesThisFrame.end());

    // Verify facing points toward player (-Z local forward)
    glm::vec3 toPlayer = glm::normalize(player.GetComponent<TransformComponent>().Translation - enemy.GetComponent<TransformComponent>().Translation);
    glm::vec3 forward = enemy.GetComponent<TransformComponent>().GetForward();
    EXPECT_GT(glm::dot(forward, toPlayer), 0.90f);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, CombatAI_AttackWindupTelegraphAndMeleeHit) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings enemySettings;
    enemySettings.Name = "AttackerGuard";
    enemySettings.SpawnPosition = glm::vec3(0.0f, 0.0f, 0.0f);
    enemySettings.EnableCombatAI = true;
    enemySettings.AttackDamage = 30.0f;
    Entity enemy = GameplayPhysicsAutomations::SetupTargetDummy(scene, enemySettings, false);

    // Player standing right in front within AttackRange (-Z at z = -1.2m)
    Entity player = scene->CreateEntity("VictimPlayer");
    player.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 0.0f, -1.2f);
    player.AddComponent<PlayerControllerComponent>();
    auto& pCombat = player.AddComponent<CombatComponent>();
    pCombat.MaxHealth = 100.0f;
    pCombat.Health = 100.0f;
    pCombat.MaxPoise = 80.0f;
    pCombat.Poise = 80.0f;
    auto& pHurtbox = player.AddComponent<HurtboxComponent>();
    pHurtbox.SetupHumanoidHurtboxes();

    scene->OnRuntimeStart();

    auto* ai = dynamic_cast<TargetDummyScript*>(enemy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(ai, nullptr);
    ai->RequireLineOfSight = false;
    ai->AttackRange = 2.2f;
    ai->AttackWindupDuration = 0.40f;
    ai->AttackActiveDuration = 0.30f;
    ai->AttackRecoveryDuration = 0.30f;

    bool windupStarted = false;
    bool strikeStarted = false;
    ai->OnAttackWindupStart = [&]() { windupStarted = true; };
    ai->OnAttackStrike = [&]() { strikeStarted = true; };

    // 1. Frame 1 triggers AttackWindup telegraph (hitbox MUST stay inactive during windup)
    ai->OnUpdate(0.02f);
    EXPECT_TRUE(windupStarted);
    EXPECT_EQ(ai->State, ETargetDummyState::AttackWindup);
    EXPECT_FALSE(enemy.GetComponent<MeleeWeaponTracerComponent>().IsActive);

    // Advance most of windup
    ai->OnUpdate(0.30f);
    EXPECT_EQ(ai->State, ETargetDummyState::AttackWindup);
    EXPECT_GT(ai->GetWindupProgress(), 0.70f);
    EXPECT_FLOAT_EQ(pCombat.Health, 100.0f);

    // 2. Finish windup -> enters Attacking & activates swept weapon hitbox -> hits player!
    for (int i = 0; i < 12; ++i) {
        ai->OnUpdate(0.02f);
        CombatSystem::Update(scene.get(), 0.02f);
    }

    EXPECT_TRUE(strikeStarted);
    EXPECT_LT(pCombat.Health, 100.0f); // Player received swept strike damage
    EXPECT_LT(pCombat.Poise, 80.0f);

    // 3. Recovery completes -> returns to AttackRecovery / Chasing
    for (int i = 0; i < 20; ++i) {
        ai->OnUpdate(0.02f);
    }
    EXPECT_FALSE(enemy.GetComponent<MeleeWeaponTracerComponent>().IsActive);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, CombatAI_PlayerBlockAndParryStaggersEnemy) {
    auto scene = std::make_shared<Scene>();

    TargetDummySettings enemySettings;
    enemySettings.Name = "DuelGuard";
    enemySettings.SpawnPosition = glm::vec3(0.0f, 0.0f, 0.0f);
    enemySettings.EnableCombatAI = true;
    enemySettings.AttackDamage = 40.0f;
    Entity enemy = GameplayPhysicsAutomations::SetupTargetDummy(scene, enemySettings, false);

    // Player facing the enemy (+Z toward 0,0,0 -> Rotation.y = pi) within melee range
    Entity player = scene->CreateEntity("DuelistPlayer");
    auto& playerTc = player.GetComponent<TransformComponent>();
    playerTc.Translation = glm::vec3(0.0f, 0.0f, -1.2f);
    playerTc.SetRotation(glm::vec3(0.0f, glm::pi<float>(), 0.0f));
    player.AddComponent<PlayerControllerComponent>();

    auto& pCombat = player.AddComponent<CombatComponent>();
    pCombat.MaxHealth = 100.0f;
    pCombat.Health = 100.0f;
    pCombat.BlockDamageMitigation = 0.75f; // Blocks 75% damage
    pCombat.CounterStaggerDuration = 1.6f;
    auto& pHurtbox = player.AddComponent<HurtboxComponent>();
    pHurtbox.SetupHumanoidHurtboxes();

    scene->OnRuntimeStart();

    auto* ai = dynamic_cast<TargetDummyScript*>(enemy.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(ai, nullptr);
    ai->RequireLineOfSight = false;
    ai->AttackRange = 2.2f;
    ai->AttackWindupDuration = 0.20f;
    ai->AttackActiveDuration = 0.25f;
    ai->AttackCooldown = 0.0f;

    // --- Part A: Test Blocking ---
    pCombat.StartBlock();
    ai->AcquireAggro(player);
    for (int i = 0; i < 18; ++i) {
        ai->OnUpdate(0.02f);
        CombatSystem::Update(scene.get(), 0.02f);
    }
    // Player blocked hit -> absorbed 75% of 40 (only 10 damage on Torso or 7.5 on Arm)
    EXPECT_GE(pCombat.Health, 85.0f);
    EXPECT_LT(pCombat.Health, 100.0f);
    pCombat.StopBlock();

    // Finish recovery cleanly
    for (int i = 0; i < 40; ++i) {
        ai->OnUpdate(0.02f);
        CombatSystem::Update(scene.get(), 0.02f);
    }

    // --- Part B: Test Frame-Accurate Parry ---
    bool enemyParriedCallbackFired = false;
    ai->OnParried = [&](Entity by) {
        enemyParriedCallbackFired = (by.GetHandle() == player.GetHandle());
    };

    float healthBeforeParry = pCombat.Health;
    // Start enemy windup, then player triggers Parry right before strike lands
    ai->StartAttackWindup();
    ai->OnUpdate(0.18f);
    CombatSystem::Update(scene.get(), 0.18f);

    EXPECT_TRUE(pCombat.TriggerParry());

    for (int i = 0; i < 8; ++i) {
        ai->OnUpdate(0.02f);
        CombatSystem::Update(scene.get(), 0.02f);
    }

    EXPECT_TRUE(enemyParriedCallbackFired);
    EXPECT_FLOAT_EQ(pCombat.Health, healthBeforeParry); // Zero damage taken on parry
    EXPECT_EQ(ai->State, ETargetDummyState::Staggered);
    EXPECT_TRUE(enemy.GetComponent<CombatComponent>().IsStaggered);
    EXPECT_FLOAT_EQ(enemy.GetComponent<CombatComponent>().Poise, 0.0f);
    EXPECT_FALSE(enemy.GetComponent<MeleeWeaponTracerComponent>().IsActive);

    scene->OnRuntimeStop();
}

TEST(TargetDummyTests, PlatformerPlayground_SpawnsCombatGuardAI) {
    auto scene = std::make_shared<Scene>();

    PlaygroundSetupSettings settings;
    settings.IncludeTargetDummy = true;
    settings.IncludeCombatEnemy = true;

    GameplayPhysicsAutomations::SetupPlatformerPlayground(scene, settings, false);
    scene->OnRuntimeStart();

    bool foundCombatGuard = false;
    for (auto [entity, tag] : scene->GetRegistry().view<TagComponent>().each()) {
        if (tag.Tag == "CombatGuardAI") {
            foundCombatGuard = true;
            Entity e(entity, scene.get());
            EXPECT_TRUE(e.HasComponent<BlackboardComponent>());
            EXPECT_TRUE(e.HasComponent<BehaviorTreeComponent>());
            EXPECT_TRUE(e.HasComponent<MeleeWeaponTracerComponent>());
            auto* script = dynamic_cast<CombatEnemyScript*>(e.GetComponent<NativeScriptComponent>().Instance);
            ASSERT_NE(script, nullptr);
            EXPECT_EQ(script->Mode, EAIMode::CombatAI);
            break;
        }
    }

    EXPECT_TRUE(foundCombatGuard);

    scene->OnRuntimeStop();
}
