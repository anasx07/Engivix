#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Gameplay/Combat/CombatTypes.h"
#include "Engivix/Gameplay/Combat/HurtboxComponent.h"
#include "Engivix/Gameplay/Combat/MeleeWeaponTracerComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Gameplay/Combat/CombatSystem.h"

using namespace Engivix;

TEST(CombatTests, ContinuousSweptTrace_DetectsHighSpeedSwingWithoutTunneling) {
    auto scene = std::make_shared<Scene>();

    // Target Entity with a torso hurtbox centered at the origin (0, 0, 0)
    auto target = scene->CreateEntity("TargetDummy");
    auto& targetTrans = target.GetComponent<TransformComponent>();
    targetTrans.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto& targetHurtbox = target.AddComponent<HurtboxComponent>();
    targetHurtbox.Hurtboxes.clear();
    HurtboxShape shape;
    shape.Name = "CenterHurtbox";
    shape.BoneName = "";
    shape.LocalOffset = glm::vec3(0.0f, 0.0f, 0.0f);
    shape.Radius = 0.5f;
    shape.Height = 1.0f;
    shape.Part = EBodyPart::Torso;
    shape.DamageMultiplier = 1.0f;
    targetHurtbox.Hurtboxes.push_back(shape);

    auto& targetCombat = target.AddComponent<CombatComponent>();
    targetCombat.Health = 100.0f;
    targetCombat.MaxHealth = 100.0f;

    // Attacker Entity with MeleeWeaponTracerComponent
    auto attacker = scene->CreateEntity("Attacker");
    auto& attackerTrans = attacker.GetComponent<TransformComponent>();
    attackerTrans.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto& attackerTracer = attacker.AddComponent<MeleeWeaponTracerComponent>();
    attackerTracer.TracerRadius = 0.15f;
    attackerTracer.BaseDamage = 25.0f;
    attackerTracer.BasePoiseDamage = 30.0f;

    // Start an attack
    attackerTracer.StartAttack(0.5f);

    // Frame t-1: Blade positions at x = -3.0m (left of target)
    attackerTracer.PreviousSamplePositions = {
        glm::vec3(-3.0f, 0.0f, 0.0f),
        glm::vec3(-3.0f, 0.5f, 0.0f),
        glm::vec3(-3.0f, 1.0f, 0.0f)
    };
    attackerTracer.HasPreviousFrame = true;

    // Frame t: Blade swept across to x = +3.0m at extreme velocity (6m in 16ms = 375 m/s)
    attackerTracer.CurrentSamplePositions = {
        glm::vec3(3.0f, 0.0f, 0.0f),
        glm::vec3(3.0f, 0.5f, 0.0f),
        glm::vec3(3.0f, 1.0f, 0.0f)
    };

    bool hitCallbackReceived = false;
    targetCombat.OnDamageReceived = [&](const DamageEvent& ev) {
        hitCallbackReceived = true;
    };

    // Run combat system update
    CombatSystem::Update(scene.get(), 0.016f);

    // Continuous segment trace must detect the hit between t-1 and t, completely preventing tunneling
    EXPECT_TRUE(hitCallbackReceived);
    EXPECT_LT(targetCombat.Health, 100.0f);
    EXPECT_TRUE(attackerTracer.HitEntitiesThisSwing.count((uint32_t)target.GetHandle()) > 0);
}

TEST(CombatTests, LocalizedHurtbox_HeadshotDamageMultiplierApplied) {
    auto scene = std::make_shared<Scene>();

    // Target Entity with Humanoid Hurtbox setup (Head = 2.5x, Torso = 1.0x)
    auto target = scene->CreateEntity("Target");
    auto& targetTrans = target.GetComponent<TransformComponent>();
    targetTrans.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    auto& targetHurtbox = target.AddComponent<HurtboxComponent>();
    targetHurtbox.SetupHumanoidHurtboxes(); // Head offset at y = 1.7m, radius 0.22m, multiplier 2.5x

    auto& targetCombat = target.AddComponent<CombatComponent>();
    targetCombat.Health = 200.0f;
    targetCombat.MaxHealth = 200.0f;

    // Attacker aiming weapon sweep directly across the head (y = 1.7m)
    auto attacker = scene->CreateEntity("Attacker");
    auto& attackerTracer = attacker.AddComponent<MeleeWeaponTracerComponent>();
    attackerTracer.TracerRadius = 0.15f;
    attackerTracer.BaseDamage = 40.0f;
    attackerTracer.StartAttack(0.5f);

    attackerTracer.PreviousSamplePositions = {
        glm::vec3(-1.0f, 1.7f, 0.0f),
        glm::vec3(-1.0f, 1.8f, 0.0f)
    };
    attackerTracer.CurrentSamplePositions = {
        glm::vec3(1.0f, 1.7f, 0.0f),
        glm::vec3(1.0f, 1.8f, 0.0f)
    };
    attackerTracer.HasPreviousFrame = true;

    DamageEvent recordedResult;
    targetCombat.OnDamageReceived = [&](const DamageEvent& ev) {
        recordedResult = ev;
    };

    CombatSystem::Update(scene.get(), 0.016f);

    // 40 base damage * 2.5 headshot multiplier = 100 damage
    EXPECT_FLOAT_EQ(recordedResult.BodyPartMultiplier, 2.5f);
    EXPECT_FLOAT_EQ(recordedResult.FinalDamage, 100.0f);
    EXPECT_FLOAT_EQ(targetCombat.Health, 100.0f);
}

TEST(CombatTests, PoiseBreakAndStagger_TriggersWhenPoiseDepleted) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("Victim");

    auto& combat = entity.AddComponent<CombatComponent>();
    combat.Health = 100.0f;
    combat.MaxHealth = 100.0f;
    combat.Poise = 30.0f;
    combat.MaxPoise = 100.0f;
    combat.StaggerDuration = 1.2f;

    DamageEvent incomingHit;
    incomingHit.BaseDamage = 20.0f;
    incomingHit.PoiseDamage = 40.0f; // Exceeds current poise (30)
    incomingHit.DamageType = EDamageType::Physical;

    DamageEvent result = combat.ProcessIncomingHit(incomingHit, entity, scene.get());

    EXPECT_FLOAT_EQ(combat.Poise, 0.0f);
    EXPECT_TRUE(combat.IsStaggered);
    EXPECT_FLOAT_EQ(combat.StaggerTimer, 1.2f);
    EXPECT_EQ(result.Reaction, ECombatReaction::PoiseBreak);
}

TEST(CombatTests, ParryTimingWindow_DeflectsDamageAndStaggersAttacker) {
    auto scene = std::make_shared<Scene>();

    // Defender
    auto defender = scene->CreateEntity("Defender");
    auto& defTrans = defender.GetComponent<TransformComponent>();
    defTrans.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
    defTrans.Rotation = glm::vec3(0.0f, 0.0f, 0.0f); // Facing -Z
    auto& defCombat = defender.AddComponent<CombatComponent>();
    defCombat.Health = 100.0f;
    defCombat.CounterStaggerDuration = 1.5f;

    // Attacker positioned in front of defender (z = -2.0m)
    auto attacker = scene->CreateEntity("Attacker");
    auto& atkTrans = attacker.GetComponent<TransformComponent>();
    atkTrans.Translation = glm::vec3(0.0f, 0.0f, -2.0f);
    auto& atkCombat = attacker.AddComponent<CombatComponent>();
    atkCombat.Poise = 100.0f;

    // Defender activates parry
    defCombat.TriggerParry();
    EXPECT_TRUE(defCombat.IsParrying);

    // Incoming attack from frontal cone
    DamageEvent attackHit;
    attackHit.AttackerEntityID = (uint32_t)attacker.GetHandle();
    attackHit.HitPoint = glm::vec3(0.0f, 0.0f, -1.0f);
    attackHit.BaseDamage = 50.0f;
    attackHit.PoiseDamage = 30.0f;

    DamageEvent res = defCombat.ProcessIncomingHit(attackHit, defender, scene.get());

    // Parry deflection: 0 damage taken, attacker poise broken and staggered
    EXPECT_EQ(res.Reaction, ECombatReaction::Parried);
    EXPECT_FLOAT_EQ(res.FinalDamage, 0.0f);
    EXPECT_FLOAT_EQ(defCombat.Health, 100.0f);
    EXPECT_TRUE(atkCombat.IsStaggered);
    EXPECT_FLOAT_EQ(atkCombat.StaggerTimer, 1.5f);
}

TEST(CombatTests, ShieldBlock_MitigatesDamageAndDetectsGuardBreak) {
    auto scene = std::make_shared<Scene>();
    auto entity = scene->CreateEntity("Defender");

    auto& combat = entity.AddComponent<CombatComponent>();
    combat.Health = 100.0f;
    combat.MaxHealth = 100.0f;
    combat.Poise = 100.0f;
    combat.MaxPoise = 100.0f;
    combat.BlockDamageMitigation = 0.70f; // 70% mitigation
    combat.BlockPoiseCostMultiplier = 0.2f;
    combat.StaggerDuration = 1.0f;

    combat.StartBlock();
    EXPECT_TRUE(combat.IsBlocking);

    // 1. Normal frontal block with plenty of poise (100 damage, 20 poise damage)
    DamageEvent normalHit;
    normalHit.HitPoint = glm::vec3(0.0f, 0.0f, -1.0f);
    normalHit.BaseDamage = 100.0f;
    normalHit.PoiseDamage = 20.0f;

    DamageEvent normalResult = combat.ProcessIncomingHit(normalHit, entity, scene.get());

    // 70% mitigated = 30 damage taken
    EXPECT_EQ(normalResult.Reaction, ECombatReaction::Blocked);
    EXPECT_FLOAT_EQ(normalResult.FinalDamage, 30.0f);
    EXPECT_FLOAT_EQ(combat.Health, 70.0f);
    EXPECT_FALSE(combat.IsStaggered);

    // 2. Heavy attack depleting remaining poise to 0 -> triggers Guard Break!
    DamageEvent heavyHit;
    heavyHit.HitPoint = glm::vec3(0.0f, 0.0f, -1.0f);
    heavyHit.BaseDamage = 100.0f;
    heavyHit.PoiseDamage = 200.0f; // Completely crushes remaining poise

    DamageEvent breakResult = combat.ProcessIncomingHit(heavyHit, entity, scene.get());

    // Guard break triggers extended stagger and 50% penetrative bleed damage
    EXPECT_EQ(breakResult.Reaction, ECombatReaction::GuardBreak);
    EXPECT_TRUE(combat.IsStaggered);
    EXPECT_FLOAT_EQ(breakResult.FinalDamage, 50.0f);
    EXPECT_FLOAT_EQ(combat.Health, 20.0f);
    EXPECT_FLOAT_EQ(combat.Poise, 0.0f);
}
