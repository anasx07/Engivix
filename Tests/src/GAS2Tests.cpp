#include <gtest/gtest.h>
#include "Engivix/GAS/GAS.h"
#include "Engivix/GAS/CurveTable.h"
#include "Engivix/GAS/AttributeAggregator.h"
#include "Engivix/GAS/GameplayCueManager.h"
#include "Engivix/GAS/AbilityTask.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include <memory>
#include <vector>
#include <string>

using namespace Engivix;

// -----------------------------------------------------------------------------
// Test 1: Gameplay Cue Manager - Registration, Dispatching & Hierarchical Routing
// -----------------------------------------------------------------------------
TEST(GAS2Tests, GameplayCueManager_DispatchAndHierarchicalRouting) {
    auto& cueManager = GameplayCueManager::Get();
    cueManager.ClearRecords();

    bool hitImpactExecuted = false;
    float receivedMagnitude = 0.0f;
    glm::vec3 receivedLocation(0.0f);

    // Register handler for "GameplayCue.Combat.HitImpact"
    cueManager.RegisterHandler("GameplayCue.Combat.HitImpact", [&](EGameplayCueEvent ev, const GameplayCueParameters& params) {
        if (ev == EGameplayCueEvent::OnExecute) {
            hitImpactExecuted = true;
            receivedMagnitude = params.Magnitude;
            receivedLocation = params.Location;
        }
    });

    bool generalCombatExecuted = false;
    // Register fallback handler for "GameplayCue.Combat"
    cueManager.RegisterHandler("GameplayCue.Combat", [&](EGameplayCueEvent ev, const GameplayCueParameters& params) {
        generalCombatExecuted = true;
    });

    // 1. Dispatch exact cue
    GameplayCueParameters params1;
    params1.Magnitude = 45.0f;
    params1.Location = glm::vec3(10.0f, 1.5f, -5.0f);
    cueManager.ExecuteGameplayCue({}, "GameplayCue.Combat.HitImpact", params1);

    EXPECT_TRUE(hitImpactExecuted);
    EXPECT_FLOAT_EQ(receivedMagnitude, 45.0f);
    EXPECT_FLOAT_EQ(receivedLocation.x, 10.0f);
    EXPECT_FLOAT_EQ(receivedLocation.y, 1.5f);
    EXPECT_FLOAT_EQ(receivedLocation.z, -5.0f);

    // 2. Dispatch sub-tag -> should route hierarchically to parent handler
    hitImpactExecuted = false;
    GameplayCueParameters params2;
    params2.Magnitude = 90.0f;
    cueManager.ExecuteGameplayCue({}, "GameplayCue.Combat.HitImpact.SwordCrit", params2);
    EXPECT_TRUE(hitImpactExecuted);
    EXPECT_FLOAT_EQ(receivedMagnitude, 90.0f);

    // 3. Dispatch sibling tag -> routes to "GameplayCue.Combat" fallback
    GameplayCueParameters params3;
    cueManager.ExecuteGameplayCue({}, "GameplayCue.Combat.BlockSpark", params3);
    EXPECT_TRUE(generalCombatExecuted);
}

// -----------------------------------------------------------------------------
// Test 2: Gameplay Cue Manager - Automatic Triggering via GameplayEffectSpec
// -----------------------------------------------------------------------------
TEST(GAS2Tests, GameplayCueManager_AutomaticEffectCueTriggering) {
    auto scene = std::make_shared<Scene>();
    Entity actor = scene->CreateEntity("MageHero");
    actor.AddComponent<AbilitySystemComponent>();
    actor.AddComponent<AttributeSetComponent>();
    actor.AddComponent<GameplayTagComponent>();

    auto& cueManager = GameplayCueManager::Get();
    cueManager.ClearRecords();

    bool fireballExploded = false;
    bool burnActive = false;
    bool burnRemoved = false;

    cueManager.RegisterHandler("GameplayCue.Magic.Fireball", [&](EGameplayCueEvent ev, const GameplayCueParameters& p) {
        if (ev == EGameplayCueEvent::OnExecute) fireballExploded = true;
    });

    cueManager.RegisterHandler("GameplayCue.Status.Burning", [&](EGameplayCueEvent ev, const GameplayCueParameters& p) {
        if (ev == EGameplayCueEvent::OnActive) burnActive = true;
        if (ev == EGameplayCueEvent::OnRemove) burnRemoved = true;
    });

    // 1. Instant Damage Effect with Fireball Explosion Cue
    GameplayEffectSpec instantDamage;
    instantDamage.Duration = -1.0f; // Instant
    instantDamage.Modifiers.push_back({ "Health", AttributeModifier::ModifierType::FlatAdd, -100.0f });
    instantDamage.GameplayCues.push_back(GameplayTagsManager::Get().RequestGameplayTag("GameplayCue.Magic.Fireball"));
    instantDamage.CueParameters.Magnitude = 100.0f;

    ApplyGameplayEffect(actor, instantDamage);
    EXPECT_TRUE(fireballExploded);

    // 2. Duration Burning DoT Effect with Burning Cue
    GameplayEffectSpec burningDot;
    burningDot.Duration = 5.0f;
    burningDot.GameplayCues.push_back(GameplayTagsManager::Get().RequestGameplayTag("GameplayCue.Status.Burning"));

    ApplyGameplayEffect(actor, burningDot);
    EXPECT_TRUE(burnActive);
    EXPECT_FALSE(burnRemoved);

    // Verify Active Cue exists
    auto& asc = actor.GetComponent<AbilitySystemComponent>();
    EXPECT_FALSE(asc.AppliedEffects.empty());
    uint32_t effectId = asc.AppliedEffects.back().Id;

    // 3. Remove Effect -> triggers OnRemove
    RemoveGameplayEffect(actor, effectId);
    EXPECT_TRUE(burnRemoved);
}

// -----------------------------------------------------------------------------
// Test 3: Attribute Aggregators & Curve Tables - Leveling Progression
// -----------------------------------------------------------------------------
TEST(GAS2Tests, AttributeAggregator_CurveTableLevelProgression) {
    auto curveTable = std::make_shared<CurveTable>();

    // Setup Health Progression Curve:
    // Level 1: 100 HP, Level 10: 500 HP, Level 50: 2500 HP, Level 100: 5000 HP
    curveTable->SetCurve("Hero.Health", {
        { 1.0f, 100.0f },
        { 10.0f, 500.0f },
        { 50.0f, 2500.0f },
        { 100.0f, 5000.0f }
    }, ECurveInterpMode::Linear);

    // Setup Mana Progression Curve with Cubic Spline
    curveTable->SetCurve("Hero.Mana", {
        { 1.0f, 50.0f },
        { 50.0f, 500.0f },
        { 100.0f, 1000.0f }
    }, ECurveInterpMode::Cubic);

    AttributeSetComponent attrs;
    attrs.BindCurve("Health", "Hero.Health", curveTable);
    attrs.BindCurve("Mana", "Hero.Mana", curveTable);

    // Level 1:
    EXPECT_EQ(attrs.Level, 1u);
    EXPECT_FLOAT_EQ(attrs.GetBaseValue("Health"), 100.0f);
    EXPECT_FLOAT_EQ(attrs.GetCurrentValue("Health"), 100.0f);
    EXPECT_FLOAT_EQ(attrs.GetBaseValue("Mana"), 50.0f);

    // Level up to Level 10:
    attrs.SetLevel(10);
    EXPECT_FLOAT_EQ(attrs.GetBaseValue("Health"), 500.0f);
    EXPECT_FLOAT_EQ(attrs.GetCurrentValue("Health"), 500.0f);

    // Add Modifiers: +50 FlatAdd and +10% PercentMultiply
    attrs.AddModifier("Health", AttributeModifier::ModifierType::FlatAdd, 50.0f, 1);
    attrs.AddModifier("Health", AttributeModifier::ModifierType::PercentMultiply, 0.10f, 1);

    // Current = (500 + 50) * (1.0 + 0.10) = 605.0f
    EXPECT_FLOAT_EQ(attrs.GetCurrentValue("Health"), 605.0f);

    // Test Clamping: clamp Health between [0, 400]
    attrs.SetClamp("Health", 0.0f, 400.0f);
    EXPECT_FLOAT_EQ(attrs.GetCurrentValue("Health"), 400.0f);

    // Dynamic Max clamp against MaxHealth
    attrs.SetBaseValue("MaxHealth", 550.0f);
    attrs.SetDynamicMaxClamp("Health", "MaxHealth", 0.0f);
    // 605 is clamped to MaxHealth = 550
    EXPECT_FLOAT_EQ(attrs.GetCurrentValue("Health"), 550.0f);
}

// -----------------------------------------------------------------------------
// Test 4: Latent Ability Tasks Lifecycle & Broadcasting
// -----------------------------------------------------------------------------
TEST(GAS2Tests, LatentAbilityTasks_LifecycleAndBroadcasting) {
    // 1. WaitDelay Task
    auto delayTask = AbilityTask_WaitDelay::WaitDelay(nullptr, {}, 0.1f);
    EXPECT_TRUE(delayTask->IsActive());
    EXPECT_FALSE(delayTask->IsFinished());

    bool delayFinished = false;
    delayTask->OnFinish.AddLambda([&]() { delayFinished = true; });

    delayTask->Tick(0.05f);
    EXPECT_FALSE(delayFinished);
    delayTask->Tick(0.06f); // 0.11s >= 0.1s
    EXPECT_TRUE(delayFinished);
    EXPECT_TRUE(delayTask->IsFinished());

    // 2. WaitOverlap Task
    auto overlapTask = AbilityTask_WaitOverlap::WaitOverlap(nullptr, {}, 2.0f);
    bool overlapFired = false;
    overlapTask->OnOverlap.AddLambda([&](Entity other) { overlapFired = true; });

    overlapTask->NotifyOverlap({});
    EXPECT_TRUE(overlapFired);
    EXPECT_TRUE(overlapTask->IsFinished());

    // 3. PlayMontageAndWait Task & Cancellation
    auto montageTask = AbilityTask_PlayMontageAndWait::PlayMontageAndWait(nullptr, {}, "Attack_Combo1", 0.5f, 1.0f);
    bool interruptedFired = false;
    montageTask->OnInterrupted.AddLambda([&]() { interruptedFired = true; });

    montageTask->Tick(0.2f);
    EXPECT_FALSE(montageTask->IsFinished());
    montageTask->Cancel();
    EXPECT_TRUE(interruptedFired);
    EXPECT_TRUE(montageTask->IsFinished());
}

// -----------------------------------------------------------------------------
// Test 5: Blueprint Fiber - Latent Ability Task Execution & Non-blocking Yield
// -----------------------------------------------------------------------------
TEST(GAS2Tests, BlueprintFiber_LatentAbilityTaskExecution) {
    CompiledBlueprintIR ir;

    // Node 0: Entry Event
    IRNode entryNode;
    entryNode.NodeIdx = 0;
    entryNode.Title = "OnAbilityActivate";
    entryNode.NodeType = ENodeType::CustomEvent;
    ir.Nodes.push_back(entryNode);
    ir.EventEntryTable["OnAbilityActivate"] = 0;

    // Node 1: Latent GasWaitDelay (0.1s)
    IRNode waitNode;
    waitNode.NodeIdx = 1;
    waitNode.Title = "WaitDelay";
    waitNode.NodeType = ENodeType::GasWaitDelay;
    waitNode.InputPinOffset = 0;
    waitNode.InputPinCount = 2; // ExecIn, Duration
    waitNode.OutputPinOffset = 0;
    waitNode.OutputPinCount = 1; // Completed
    ir.Nodes.push_back(waitNode);

    // Node 2: GasExecuteCue ("GameplayCue.Magic.Fireball")
    IRNode cueNode;
    cueNode.NodeIdx = 2;
    cueNode.Title = "ExecuteCue";
    cueNode.NodeType = ENodeType::GasExecuteCue;
    cueNode.InputPinOffset = 2;
    cueNode.InputPinCount = 3; // ExecIn, CueTag, Magnitude
    cueNode.OutputPinOffset = 1;
    cueNode.OutputPinCount = 1; // Out
    ir.Nodes.push_back(cueNode);

    // Setup Pins
    // WaitNode Input 0: ExecIn
    IRPin pin0; pin0.PinIdx = 0; pin0.Name = "In"; pin0.Type = "exec";
    ir.InputPins.push_back(pin0);

    // WaitNode Input 1: Duration (0.1s literal)
    IRPin pin1; pin1.PinIdx = 1; pin1.Name = "Duration"; pin1.Type = "float";
    pin1.LiteralIdx = 0;
    ir.Literals.push_back(BPVariant(0.1f));
    ir.InputPins.push_back(pin1);

    // CueNode Input 2: ExecIn
    IRPin pin2; pin2.PinIdx = 0; pin2.Name = "In"; pin2.Type = "exec";
    ir.InputPins.push_back(pin2);

    // CueNode Input 3: CueTag literal
    IRPin pin3; pin3.PinIdx = 1; pin3.Name = "CueTag"; pin3.Type = "string";
    pin3.LiteralIdx = 1;
    ir.Literals.push_back(BPVariant(std::string("GameplayCue.Magic.Fireball")));
    ir.InputPins.push_back(pin3);

    // CueNode Input 4: Magnitude
    IRPin pin4; pin4.PinIdx = 2; pin4.Name = "Magnitude"; pin4.Type = "float";
    pin4.LiteralIdx = 2;
    ir.Literals.push_back(BPVariant(50.0f));
    ir.InputPins.push_back(pin4);

    // Output Pin 0: WaitNode Completed -> links to CueNode In (Node 2, Pin 0)
    IRPin outPin0; outPin0.PinIdx = 0; outPin0.Name = "Completed"; outPin0.Type = "exec";
    outPin0.PrimaryLink = { 2, 0 };
    ir.OutputPins.push_back(outPin0);

    // Output Pin 1: CueNode Out
    IRPin outPin1; outPin1.PinIdx = 0; outPin1.Name = "Out"; outPin1.Type = "exec";
    ir.OutputPins.push_back(outPin1);

    // Register cue handler to observe execution
    auto& cueManager = GameplayCueManager::Get();
    cueManager.ClearRecords();
    bool cueFired = false;
    float cueMag = 0.0f;
    cueManager.RegisterHandler("GameplayCue.Magic.Fireball", [&](EGameplayCueEvent ev, const GameplayCueParameters& p) {
        if (ev == EGameplayCueEvent::OnExecute) {
            cueFired = true;
            cueMag = p.Magnitude;
        }
    });

    // Create execution context and launch fiber
    ExecutionContext ctx = BlueprintFiberVM::CreateContext(ir);
    EFiberStatus status = BlueprintFiberVM::ExecuteFiber(ctx, ir, 1, 0);

    // Fiber should suspend on WaitDelay without blocking the main thread!
    EXPECT_EQ(status, EFiberStatus::Suspended);
    EXPECT_FALSE(cueFired);

    // Step with 0.05s -> still suspended
    status = BlueprintFiberVM::StepFiber(ctx, ir, 0.05f);
    EXPECT_EQ(status, EFiberStatus::Suspended);
    EXPECT_FALSE(cueFired);

    // Step with 0.06s (total 0.11s >= 0.1s) -> resumes and executes CueNode!
    status = BlueprintFiberVM::StepFiber(ctx, ir, 0.06f);
    EXPECT_EQ(status, EFiberStatus::Completed);
    EXPECT_TRUE(cueFired);
    EXPECT_FLOAT_EQ(cueMag, 50.0f);
}
