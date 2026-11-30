#include <gtest/gtest.h>
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scripting/BlueprintScriptInstance.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintCompiler.h"
#include <filesystem>
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"

using namespace Engivix;
using namespace Engivix::UI;

static void Connect(Ref<Graph> graph, GraphPin* outPin, GraphPin* inPin) {
    static int s_LinkCounter = 0;
    auto l = CreateRef<GraphLink>("link_" + std::to_string(++s_LinkCounter), outPin, inPin);
    outPin->links.push_back(l);
    inPin->links.push_back(l);
    graph->addLink(l);
}

TEST(BlueprintIRTests, MultiPassCompiler_DenseSlotsAndLiteralTable) {
    auto graph = CreateRef<Graph>();

    // Variable definitions
    std::vector<BlueprintVariable> vars;
    BlueprintVariable speedVar;
    speedVar.Id = UUID();
    speedVar.Name = "MovementSpeed";
    speedVar.Type = BlueprintVariableType::Float;
    speedVar.DefaultValue = "600.0";
    vars.push_back(speedVar);

    BlueprintVariable isAliveVar;
    isAliveVar.Id = UUID();
    isAliveVar.Name = "bIsAlive";
    isAliveVar.Type = BlueprintVariableType::Bool;
    isAliveVar.DefaultValue = "true";
    vars.push_back(isAliveVar);

    // Node 1: Event BeginPlay
    auto beginPlayNode = CreateRef<GraphNode>("node_bp", "Begin Play");
    beginPlayNode->nodeType = "event_begin_play";
    auto* outExecPin = beginPlayNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(beginPlayNode);

    // Node 2: Print String with default literal
    auto printNode = CreateRef<GraphNode>("node_print", "Print String");
    printNode->nodeType = "print_string";
    auto* inExecPin = printNode->addInputPin("Exec", PinType::Execution);
    auto* inStringPin = printNode->addInputPin("InString", PinType::String);
    inStringPin->defaultValue = "Hello Flat IR!";
    graph->addNode(printNode);

    // Link: BeginPlay -> Print String
    Connect(graph, outExecPin, inExecPin);

    // 2. Compile to IR
    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, messages);
    ASSERT_NE(ir, nullptr);

    // 3. Verify Dense Variable Slots
    EXPECT_EQ(ir->VariableSlotNames.size(), 2);
    EXPECT_EQ(ir->VariableSlotNames[0], "MovementSpeed");
    EXPECT_EQ(ir->VariableSlotNames[1], "bIsAlive");

    uint16_t speedSlot = ir->FindVariableSlot("MovementSpeed");
    uint16_t aliveSlot = ir->FindVariableSlot("bIsAlive");
    EXPECT_EQ(speedSlot, 0);
    EXPECT_EQ(aliveSlot, 1);
    EXPECT_FLOAT_EQ(std::get<float>(ir->DefaultVariableValues[speedSlot]), 600.0f);
    EXPECT_TRUE(std::get<bool>(ir->DefaultVariableValues[aliveSlot]));

    // 4. Verify O(1) Event Entry Table
    uint32_t entryNodeIdx = ir->FindEventEntry("event_begin_play");
    EXPECT_NE(entryNodeIdx, kInvalidIRIndex);
    const auto* entryNode = ir->GetNode(entryNodeIdx);
    ASSERT_NE(entryNode, nullptr);
    EXPECT_EQ(entryNode->Title, "Begin Play");

    // 5. Verify Pre-Parsed Literal Pool
    EXPECT_GE(ir->Literals.size(), 1);
    const auto* printIRNode = ir->GetNode(1);
    ASSERT_NE(printIRNode, nullptr);
    const auto* stringPin = ir->FindInputPin(printIRNode, "InString");
    ASSERT_NE(stringPin, nullptr);
    EXPECT_NE(stringPin->LiteralIdx, kInvalidIRIndex);
    const auto* lit = ir->GetLiteral(stringPin->LiteralIdx);
    ASSERT_NE(lit, nullptr);
    EXPECT_EQ(std::get<std::string>(*lit), "Hello Flat IR!");
}

TEST(BlueprintIRTests, MultiPassCompiler_ImmutableIROnError) {
    auto graph = CreateRef<Graph>();

    // Duplicate BeginPlay events (must trigger compile error!)
    auto bpNode1 = CreateRef<GraphNode>("bp1", "Begin Play");
    bpNode1->nodeType = "event_begin_play";
    graph->addNode(bpNode1);

    auto bpNode2 = CreateRef<GraphNode>("bp2", "Begin Play");
    bpNode2->nodeType = "event_begin_play";
    graph->addNode(bpNode2);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), {}, messages);
    // Must return nullptr on error to preserve running immutable IR!
    EXPECT_EQ(ir, nullptr);
    EXPECT_FALSE(messages.empty());
}

TEST(BlueprintIRTests, FiberExecution_SetGetVarAndBranch) {
    auto graph = CreateRef<Graph>();

    // Define Score variable
    std::vector<BlueprintVariable> vars;
    BlueprintVariable scoreVar;
    scoreVar.Id = UUID();
    scoreVar.Name = "Score";
    scoreVar.Type = BlueprintVariableType::Float;
    scoreVar.DefaultValue = "10.0";
    vars.push_back(scoreVar);

    // Event BeginPlay
    auto bpNode = CreateRef<GraphNode>("n_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    // SetVar Node (Score = 25.0)
    auto setNode = CreateRef<GraphNode>("n_set", "Score");
    setNode->nodeType = "set_var";
    setNode->variableId = "Score";
    auto* inSetExec = setNode->addInputPin("Exec", PinType::Execution);
    auto* inSetVal = setNode->addInputPin("Value", PinType::Float);
    inSetVal->defaultValue = "25.0";
    auto* outSetExec = setNode->addOutputPin("Then", PinType::Execution);
    graph->addNode(setNode);

    // Print Node
    auto printNode = CreateRef<GraphNode>("n_print", "Print String");
    printNode->nodeType = "print_string";
    auto* inPrintExec = printNode->addInputPin("Exec", PinType::Execution);
    auto* inPrintStr = printNode->addInputPin("InString", PinType::String);
    inPrintStr->defaultValue = "Score updated successfully!";
    graph->addNode(printNode);

    Connect(graph, outBpExec, inSetExec);
    Connect(graph, outSetExec, inPrintExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, messages);
    ASSERT_NE(ir, nullptr);

    // Execute via Fiber
    auto ctx = BlueprintFiberVM::CreateContext(*ir);
    uint16_t scoreSlot = ir->FindVariableSlot("Score");
    EXPECT_FLOAT_EQ(std::get<float>(ctx.InstanceVarSlots[scoreSlot]), 10.0f); // Default value

    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Completed);
    EXPECT_FLOAT_EQ(std::get<float>(ctx.InstanceVarSlots[scoreSlot]), 25.0f); // Updated value
    EXPECT_EQ(ctx.ExecutionLog.size(), 1);
    EXPECT_EQ(ctx.ExecutionLog[0], "Score updated successfully!");
}

TEST(BlueprintIRTests, FiberExecution_ForLoop) {
    auto graph = CreateRef<Graph>();

    // Event BeginPlay
    auto bpNode = CreateRef<GraphNode>("n_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    // ForLoop (First=1, Last=3)
    auto loopNode = CreateRef<GraphNode>("n_loop", "ForLoop");
    loopNode->nodeType = "for_loop";
    auto* inLoopExec = loopNode->addInputPin("Exec", PinType::Execution);
    auto* inFirst = loopNode->addInputPin("FirstIndex", PinType::Integer);
    inFirst->defaultValue = "1";
    auto* inLast = loopNode->addInputPin("LastIndex", PinType::Integer);
    inLast->defaultValue = "3";
    auto* outBody = loopNode->addOutputPin("LoopBody", PinType::Execution);
    auto* outCompleted = loopNode->addOutputPin("Completed", PinType::Execution);
    graph->addNode(loopNode);

    // Body Print
    auto bodyPrint = CreateRef<GraphNode>("n_body_print", "Print String");
    bodyPrint->nodeType = "print_string";
    auto* inBodyPrintExec = bodyPrint->addInputPin("Exec", PinType::Execution);
    auto* inBodyStr = bodyPrint->addInputPin("InString", PinType::String);
    inBodyStr->defaultValue = "Loop Step";
    graph->addNode(bodyPrint);

    // Completed Print
    auto compPrint = CreateRef<GraphNode>("n_comp_print", "Print String");
    compPrint->nodeType = "print_string";
    auto* inCompExec = compPrint->addInputPin("Exec", PinType::Execution);
    auto* inCompStr = compPrint->addInputPin("InString", PinType::String);
    inCompStr->defaultValue = "Done!";
    graph->addNode(compPrint);

    Connect(graph, outBpExec, inLoopExec);
    Connect(graph, outBody, inBodyPrintExec);
    Connect(graph, outCompleted, inCompExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), {}, messages);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir);
    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Completed);
    // 3 loop steps + 1 done print = 4 logs
    EXPECT_EQ(ctx.ExecutionLog.size(), 4);
    EXPECT_EQ(ctx.ExecutionLog[0], "Loop Step");
    EXPECT_EQ(ctx.ExecutionLog[1], "Loop Step");
    EXPECT_EQ(ctx.ExecutionLog[2], "Loop Step");
    EXPECT_EQ(ctx.ExecutionLog[3], "Done!");
}

TEST(BlueprintIRTests, FiberExecution_LatentDelaySuspensionAndResumption) {
    auto graph = CreateRef<Graph>();

    // Event BeginPlay
    auto bpNode = CreateRef<GraphNode>("n_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    // TimerDelay Node (0.5s)
    auto delayNode = CreateRef<GraphNode>("n_delay", "Delay");
    delayNode->nodeType = "timer_delay";
    auto* inDelayExec = delayNode->addInputPin("Exec", PinType::Execution);
    auto* inDuration = delayNode->addInputPin("Duration", PinType::Float);
    inDuration->defaultValue = "0.5";
    auto* outDelayExec = delayNode->addOutputPin("Completed", PinType::Execution);
    graph->addNode(delayNode);

    // Print Node
    auto printNode = CreateRef<GraphNode>("n_print", "Print String");
    printNode->nodeType = "print_string";
    auto* inPrintExec = printNode->addInputPin("Exec", PinType::Execution);
    auto* inPrintStr = printNode->addInputPin("InString", PinType::String);
    inPrintStr->defaultValue = "Resumed after delay!";
    graph->addNode(printNode);

    Connect(graph, outBpExec, inDelayExec);
    Connect(graph, outDelayExec, inPrintExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), {}, messages);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir);

    // 1. Initial execution hits delay and must suspend!
    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Suspended);
    EXPECT_FLOAT_EQ(ctx.RemainingDelay, 0.5f);
    EXPECT_EQ(ctx.ExecutionLog.size(), 0);

    // 2. Step 0.2s - still suspended
    status = BlueprintFiberVM::StepFiber(ctx, *ir, 0.2f);
    EXPECT_EQ(status, EFiberStatus::Suspended);
    EXPECT_FLOAT_EQ(ctx.RemainingDelay, 0.3f);
    EXPECT_EQ(ctx.ExecutionLog.size(), 0);

    // 3. Step 0.35s - timer elapses, fiber resumes and completes!
    status = BlueprintFiberVM::StepFiber(ctx, *ir, 0.35f);
    EXPECT_EQ(status, EFiberStatus::Completed);
    EXPECT_EQ(ctx.ExecutionLog.size(), 1);
    EXPECT_EQ(ctx.ExecutionLog[0], "Resumed after delay!");
}

TEST(BlueprintIRTests, FiberExecution_ConcurrentFiberIsolation) {
    auto graph = CreateRef<Graph>();

    std::vector<BlueprintVariable> vars;
    BlueprintVariable counterVar;
    counterVar.Id = UUID();
    counterVar.Name = "Counter";
    counterVar.Type = BlueprintVariableType::Float;
    counterVar.DefaultValue = "0.0";
    vars.push_back(counterVar);

    auto bpNode = CreateRef<GraphNode>("n_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    auto setNode = CreateRef<GraphNode>("n_set", "Counter");
    setNode->nodeType = "set_var";
    setNode->variableId = "Counter";
    auto* inSetExec = setNode->addInputPin("Exec", PinType::Execution);
    auto* inSetVal = setNode->addInputPin("Value", PinType::Float);
    inSetVal->defaultValue = "100.0";
    graph->addNode(setNode);

    Connect(graph, outBpExec, inSetExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, messages);
    ASSERT_NE(ir, nullptr);

    // Spawn 2 concurrent fibers on the same immutable IR
    auto fiber1 = BlueprintFiberVM::CreateContext(*ir);
    auto fiber2 = BlueprintFiberVM::CreateContext(*ir);

    uint16_t slot = ir->FindVariableSlot("Counter");
    fiber2.InstanceVarSlots[slot] = 42.0f; // Seed fiber 2 independently

    BlueprintFiberVM::ExecuteEvent(fiber1, *ir, "event_begin_play");

    // Fiber 1 was updated by the execution to 100.0f
    EXPECT_FLOAT_EQ(std::get<float>(fiber1.InstanceVarSlots[slot]), 100.0f);
    // Fiber 2 maintained its isolated state
    EXPECT_FLOAT_EQ(std::get<float>(fiber2.InstanceVarSlots[slot]), 42.0f);
}

TEST(BlueprintIRTests, BlueprintScriptInstance_ExecutesViaCompiledIRAndFiberVMOnSceneEntity) {
    ScriptEngine::Init();
    // Build a RuntimeGraph directly (as loaded from .exbp):
    // EventTick (Delta Seconds) * Speed (PropertyOverride=10.0) + PosX -> SetEntityLocation
    auto bpAsset = CreateRef<BlueprintAsset>();
    bpAsset->Handle = 987654321ULL;
    bpAsset->BlueprintName = "BP_FiberMover";

    BlueprintVariable speedVar;
    speedVar.Id = 1001ULL;
    speedVar.Name = "Speed";
    speedVar.Type = BlueprintVariableType::Float;
    speedVar.DefaultValue = "2.0";
    speedVar.IsInstanceEditable = true;
    bpAsset->Variables.push_back(speedVar);

    auto rg = std::make_shared<RuntimeGraph>();

    // Node 1: EventTick
    RuntimeNode tickNode;
    tickNode.Id = "n_tick";
    tickNode.NodeType = "event_tick";
    tickNode.Title = "Tick";
    RuntimePin tickOutExec{ "p_tick_exec", "Output", Pins::Exec, "", RuntimePinDirection::Output };
    RuntimePin tickOutDelta{ "p_tick_dt", "Delta Seconds", Pins::Float, "0.0", RuntimePinDirection::Output };
    tickOutExec.Links.push_back({ "n_setloc", "p_set_exec" });
    tickOutDelta.Links.push_back({ "n_mul", "p_mul_b" });
    tickNode.OutputPins = { tickOutExec, tickOutDelta };

    // Node 2: GetVar Speed
    RuntimeNode getSpeedNode;
    getSpeedNode.Id = "n_get_speed";
    getSpeedNode.NodeType = "get_var";
    getSpeedNode.Title = "Speed";
    getSpeedNode.VariableId = "Speed";
    getSpeedNode.IsPure = true;
    RuntimePin spdOut{ "p_spd_out", "Value", Pins::Float, "", RuntimePinDirection::Output };
    spdOut.Links.push_back({ "n_mul", "p_mul_a" });
    getSpeedNode.OutputPins = { spdOut };

    // Node 3: MathMultiply (Speed * DeltaSeconds)
    RuntimeNode mulNode;
    mulNode.Id = "n_mul";
    mulNode.NodeType = "math_multiply";
    mulNode.Title = "Multiply";
    mulNode.IsPure = true;
    RuntimePin mulInA{ "p_mul_a", "A", Pins::Float, "0.0", RuntimePinDirection::Input };
    mulInA.Links.push_back({ "n_get_speed", "p_spd_out" });
    RuntimePin mulInB{ "p_mul_b", "B", Pins::Float, "0.0", RuntimePinDirection::Input };
    mulInB.Links.push_back({ "n_tick", "p_tick_dt" });
    RuntimePin mulOut{ "p_mul_out", "Result", Pins::Float, "", RuntimePinDirection::Output };
    mulOut.Links.push_back({ "n_add", "p_add_b" });
    mulNode.InputPins = { mulInA, mulInB };
    mulNode.OutputPins = { mulOut };

    // Node 4: EntityGetLocation -> BreakVector -> X
    RuntimeNode getLocNode;
    getLocNode.Id = "n_getloc";
    getLocNode.NodeType = "entity_get_location";
    getLocNode.Title = "GetActorLocation";
    getLocNode.IsPure = true;
    RuntimePin getLocOut{ "p_getloc_out", "Location", Pins::Vector3, "", RuntimePinDirection::Output };
    getLocOut.Links.push_back({ "n_brk", "p_brk_in" });
    getLocNode.OutputPins = { getLocOut };

    RuntimeNode brkNode;
    brkNode.Id = "n_brk";
    brkNode.NodeType = "break_vector";
    brkNode.Title = "BreakVector";
    brkNode.IsPure = true;
    RuntimePin brkIn{ "p_brk_in", "In", Pins::Vector3, "", RuntimePinDirection::Input };
    brkIn.Links.push_back({ "n_getloc", "p_getloc_out" });
    RuntimePin brkOutX{ "p_brk_x", "X", Pins::Float, "", RuntimePinDirection::Output };
    brkOutX.Links.push_back({ "n_add", "p_add_a" });
    brkNode.InputPins = { brkIn };
    brkNode.OutputPins = { brkOutX };

    // Node 5: Add X + step -> MakeVector -> SetActorLocation
    RuntimeNode addNode;
    addNode.Id = "n_add";
    addNode.NodeType = "math_add";
    addNode.Title = "Add";
    addNode.IsPure = true;
    RuntimePin addInA{ "p_add_a", "A", Pins::Float, "0.0", RuntimePinDirection::Input };
    addInA.Links.push_back({ "n_brk", "p_brk_x" });
    RuntimePin addInB{ "p_add_b", "B", Pins::Float, "0.0", RuntimePinDirection::Input };
    addInB.Links.push_back({ "n_mul", "p_mul_out" });
    RuntimePin addOut{ "p_add_out", "Result", Pins::Float, "", RuntimePinDirection::Output };
    addOut.Links.push_back({ "n_mkvec", "p_mk_x" });
    addNode.InputPins = { addInA, addInB };
    addNode.OutputPins = { addOut };

    RuntimeNode mkVecNode;
    mkVecNode.Id = "n_mkvec";
    mkVecNode.NodeType = "make_vector";
    mkVecNode.Title = "MakeVector";
    mkVecNode.IsPure = true;
    RuntimePin mkInX{ "p_mk_x", "X", Pins::Float, "0.0", RuntimePinDirection::Input };
    mkInX.Links.push_back({ "n_add", "p_add_out" });
    RuntimePin mkOut{ "p_mk_out", "Out", Pins::Vector3, "", RuntimePinDirection::Output };
    mkOut.Links.push_back({ "n_setloc", "p_set_loc" });
    mkVecNode.InputPins = { mkInX };
    mkVecNode.OutputPins = { mkOut };

    RuntimeNode setLocNode;
    setLocNode.Id = "n_setloc";
    setLocNode.NodeType = "entity_set_location";
    setLocNode.Title = "SetActorLocation";
    RuntimePin setExec{ "p_set_exec", "Exec", Pins::Exec, "", RuntimePinDirection::Input };
    setExec.Links.push_back({ "n_tick", "p_tick_exec" });
    RuntimePin setLocPin{ "p_set_loc", "Location", Pins::Vector3, "", RuntimePinDirection::Input };
    setLocPin.Links.push_back({ "n_mkvec", "p_mk_out" });
    setLocNode.InputPins = { setExec, setLocPin };

    rg->Nodes[tickNode.Id] = tickNode;
    rg->Nodes[getSpeedNode.Id] = getSpeedNode;
    rg->Nodes[mulNode.Id] = mulNode;
    rg->Nodes[getLocNode.Id] = getLocNode;
    rg->Nodes[brkNode.Id] = brkNode;
    rg->Nodes[addNode.Id] = addNode;
    rg->Nodes[mkVecNode.Id] = mkVecNode;
    rg->Nodes[setLocNode.Id] = setLocNode;

    bpAsset->GeneratedClass->MainGraph = rg;
    AssetManager::AddAssetToCache(bpAsset->Handle, bpAsset);

    auto scene = std::make_shared<Scene>();
    Entity actor = scene->CreateEntity("FiberMover");
    auto& bpComp = actor.AddComponent<BlueprintComponent>();
    bpComp.BlueprintAsset = bpAsset->Handle;
    bpComp.BlueprintName = "BP_FiberMover";
    bpComp.PropertyOverrides["Speed"] = 10.0f; // Override default 2.0 -> 10.0

    scene->OnRuntimeStart();

    ASSERT_TRUE(actor.HasComponent<NativeScriptComponent>());
    auto* bpInst = dynamic_cast<BlueprintScriptInstance*>(actor.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(bpInst, nullptr);
    ASSERT_TRUE(bpInst->IsUsingFiberIR());
    ASSERT_NE(bpInst->GetCompiledIR(), nullptr);

    uint16_t speedSlot = bpInst->GetCompiledIR()->FindVariableSlot("Speed");
    ASSERT_NE(speedSlot, kInvalidIRVarSlot);
    EXPECT_FLOAT_EQ(std::get<float>(bpInst->GetFiberContext().InstanceVarSlots[speedSlot]), 10.0f);

    // Step 0.5s total -> Speed(10.0) * 0.5 = +5.0m along X
    for (int i = 0; i < 10; ++i) {
        scene->UpdateRuntime(0.05f);
    }

    EXPECT_NEAR(actor.GetComponent<TransformComponent>().Translation.x, 5.0f, 0.001f);

    scene->OnRuntimeStop();
}

TEST(BlueprintIRTests, BlueprintComponent_PropertyOverridesSerializeRoundtripInLevel) {
    ScriptEngine::Init();

    auto bpAsset = CreateRef<BlueprintAsset>();
    bpAsset->Handle = 4455667788ULL;
    bpAsset->BlueprintName = "BP_EnemyInstanceTest";
    bpAsset->Variables = {
        BlueprintVariable{ UUID(), "Speed", BlueprintVariableType::Float, "3.0", "Default", "", true },
        BlueprintVariable{ UUID(), "Level", BlueprintVariableType::Int, "1", "Default", "", true },
        BlueprintVariable{ UUID(), "Aggressive", BlueprintVariableType::Bool, "false", "Default", "", true },
        BlueprintVariable{ UUID(), "Faction", BlueprintVariableType::String, "Neutral", "Default", "", true },
        BlueprintVariable{ UUID(), "PatrolOffset", BlueprintVariableType::Vector3, "0,0,0", "Default", "", true },
        BlueprintVariable{ UUID(), "Tint", BlueprintVariableType::Vector3, "1,1,1", "Default", "", true }
    };

    auto rg = std::make_shared<RuntimeGraph>();
    RuntimeNode tickNode;
    tickNode.Id = "n_tick";
    tickNode.NodeType = "event_tick";
    tickNode.Title = "Tick";
    rg->Nodes[tickNode.Id] = tickNode;
    bpAsset->GeneratedClass->MainGraph = rg;
    AssetManager::AddAssetToCache(bpAsset->Handle, bpAsset);

    auto authorScene = std::make_shared<Scene>();
    Entity guardSlow = authorScene->CreateEntity("Guard_Slow");
    auto& bpSlow = guardSlow.AddComponent<BlueprintComponent>();
    bpSlow.BlueprintAsset = bpAsset->Handle;
    bpSlow.BlueprintName = "BP_EnemyInstanceTest";
    bpSlow.PropertyOverrides["Speed"] = 2.5f;
    bpSlow.PropertyOverrides["Level"] = 3;
    bpSlow.PropertyOverrides["Aggressive"] = false;
    bpSlow.PropertyOverrides["Faction"] = std::string("Watch");
    bpSlow.PropertyOverrides["PatrolOffset"] = glm::vec3(1.0f, 2.0f, 3.0f);
    bpSlow.PropertyOverrides["Tint"] = glm::vec4(0.1f, 0.2f, 0.9f, 1.0f);

    Entity guardFast = authorScene->CreateEntity("Guard_Fast");
    auto& bpFast = guardFast.AddComponent<BlueprintComponent>();
    bpFast.BlueprintAsset = bpAsset->Handle;
    bpFast.BlueprintName = "BP_EnemyInstanceTest";
    bpFast.PropertyOverrides["Speed"] = 14.0f;
    bpFast.PropertyOverrides["Level"] = 10;
    bpFast.PropertyOverrides["Aggressive"] = true;
    bpFast.PropertyOverrides["Faction"] = std::string("Raider");

    std::filesystem::path tempLevel = std::filesystem::temp_directory_path() / "Engivix_BPPropertyOverridesRoundtrip.exlvl";
    std::filesystem::remove(tempLevel);

    SceneSerializer authorSer(authorScene);
    authorSer.Serialize(tempLevel.string());
    ASSERT_TRUE(std::filesystem::exists(tempLevel));

    auto loadedScene = std::make_shared<Scene>();
    SceneSerializer loadSer(loadedScene);
    ASSERT_TRUE(loadSer.Deserialize(tempLevel.string()));

    Entity loadedSlow = loadedScene->FindEntityByTag("Guard_Slow");
    Entity loadedFast = loadedScene->FindEntityByTag("Guard_Fast");
    ASSERT_TRUE((bool)loadedSlow);
    ASSERT_TRUE((bool)loadedFast);

    const auto& lbpSlow = loadedSlow.GetComponent<BlueprintComponent>();
    const auto& lbpFast = loadedFast.GetComponent<BlueprintComponent>();

    ASSERT_EQ(lbpSlow.PropertyOverrides.size(), 6u);
    EXPECT_FLOAT_EQ(std::get<float>(lbpSlow.PropertyOverrides.at("Speed")), 2.5f);
    EXPECT_EQ(std::get<int>(lbpSlow.PropertyOverrides.at("Level")), 3);
    EXPECT_FALSE(std::get<bool>(lbpSlow.PropertyOverrides.at("Aggressive")));
    EXPECT_EQ(std::get<std::string>(lbpSlow.PropertyOverrides.at("Faction")), "Watch");
    EXPECT_NEAR(std::get<glm::vec3>(lbpSlow.PropertyOverrides.at("PatrolOffset")).z, 3.0f, 1e-4f);
    EXPECT_NEAR(std::get<glm::vec4>(lbpSlow.PropertyOverrides.at("Tint")).b, 0.9f, 1e-4f);

    ASSERT_EQ(lbpFast.PropertyOverrides.size(), 4u);
    EXPECT_FLOAT_EQ(std::get<float>(lbpFast.PropertyOverrides.at("Speed")), 14.0f);
    EXPECT_EQ(std::get<int>(lbpFast.PropertyOverrides.at("Level")), 10);
    EXPECT_TRUE(std::get<bool>(lbpFast.PropertyOverrides.at("Aggressive")));
    EXPECT_EQ(std::get<std::string>(lbpFast.PropertyOverrides.at("Faction")), "Raider");

    // Verify runtime FiberIR slots pick up deserialized PropertyOverrides per instance!
    loadedScene->OnRuntimeStart();
    auto* instSlow = dynamic_cast<BlueprintScriptInstance*>(loadedSlow.GetComponent<NativeScriptComponent>().Instance);
    auto* instFast = dynamic_cast<BlueprintScriptInstance*>(loadedFast.GetComponent<NativeScriptComponent>().Instance);
    ASSERT_NE(instSlow, nullptr);
    ASSERT_NE(instFast, nullptr);
    ASSERT_TRUE(instSlow->IsUsingFiberIR());
    ASSERT_TRUE(instFast->IsUsingFiberIR());

    uint16_t spdSlot = instSlow->GetCompiledIR()->FindVariableSlot("Speed");
    uint16_t lvlSlot = instSlow->GetCompiledIR()->FindVariableSlot("Level");
    uint16_t aggSlot = instSlow->GetCompiledIR()->FindVariableSlot("Aggressive");
    uint16_t facSlot = instSlow->GetCompiledIR()->FindVariableSlot("Faction");

    EXPECT_FLOAT_EQ(std::get<float>(instSlow->GetFiberContext().InstanceVarSlots[spdSlot]), 2.5f);
    EXPECT_FLOAT_EQ(std::get<float>(instFast->GetFiberContext().InstanceVarSlots[spdSlot]), 14.0f);
    EXPECT_EQ(std::get<int>(instSlow->GetFiberContext().InstanceVarSlots[lvlSlot]), 3);
    EXPECT_EQ(std::get<int>(instFast->GetFiberContext().InstanceVarSlots[lvlSlot]), 10);
    EXPECT_FALSE(std::get<bool>(instSlow->GetFiberContext().InstanceVarSlots[aggSlot]));
    EXPECT_TRUE(std::get<bool>(instFast->GetFiberContext().InstanceVarSlots[aggSlot]));
    EXPECT_EQ(std::get<std::string>(instSlow->GetFiberContext().InstanceVarSlots[facSlot]), "Watch");
    EXPECT_EQ(std::get<std::string>(instFast->GetFiberContext().InstanceVarSlots[facSlot]), "Raider");

    loadedScene->OnRuntimeStop();
    std::filesystem::remove(tempLevel);
}

TEST(BlueprintIRTests, BlueprintComponent_EntityOverrideSerializesForwardAndInPrefab) {
    auto authorScene = std::make_shared<Scene>();
    Entity slow = authorScene->CreateEntity("Guard_A");
    Entity fast = authorScene->CreateEntity("Guard_B"); // Created AFTER Guard_A (forward reference)

    auto& bpA = slow.AddComponent<BlueprintComponent>();
    bpA.BlueprintName = "BP_Pair";
    bpA.PropertyOverrides["Partner"] = fast;

    // Parent Guard_B under Guard_A so PrefabSerializer captures both entities cleanly
    authorScene->ParentEntity(fast, slow);

    std::filesystem::path tempLevel = std::filesystem::temp_directory_path() / "Engivix_BPEntityOverrideRoundtrip.exlvl";
    std::filesystem::remove(tempLevel);

    SceneSerializer ser(authorScene);
    ser.Serialize(tempLevel.string());

    auto loadedScene = std::make_shared<Scene>();
    SceneSerializer loadSer(loadedScene);
    ASSERT_TRUE(loadSer.Deserialize(tempLevel.string()));

    Entity loadedA = loadedScene->FindEntityByTag("Guard_A");
    Entity loadedB = loadedScene->FindEntityByTag("Guard_B");
    ASSERT_TRUE((bool)loadedA);
    ASSERT_TRUE((bool)loadedB);
    ASSERT_TRUE(loadedA.GetComponent<BlueprintComponent>().PropertyOverrides.count("Partner"));
    Entity resolvedPartner = std::get<Entity>(loadedA.GetComponent<BlueprintComponent>().PropertyOverrides.at("Partner"));
    EXPECT_TRUE(resolvedPartner.IsValid());
    EXPECT_EQ(resolvedPartner.GetHandle(), loadedB.GetHandle());
    EXPECT_EQ(resolvedPartner.GetUUID(), loadedB.GetUUID());

    // Prefab instantiation with preserveUUIDs = false must remap internal Partner UUID cleanly
    nlohmann::json prefabJson = PrefabSerializer::SerializeToJSON(loadedA);
    auto prefabScene = std::make_shared<Scene>();
    Entity spawnedRoot = PrefabSerializer::DeserializeFromJSON(prefabScene.get(), prefabJson, false);
    ASSERT_TRUE((bool)spawnedRoot);
    Entity spawnedPartner = prefabScene->FindEntityByTag("Guard_B");
    ASSERT_TRUE((bool)spawnedPartner);
    ASSERT_TRUE(spawnedRoot.GetComponent<BlueprintComponent>().PropertyOverrides.count("Partner"));
    Entity remappedPartner = std::get<Entity>(spawnedRoot.GetComponent<BlueprintComponent>().PropertyOverrides.at("Partner"));
    EXPECT_TRUE(remappedPartner.IsValid());
    EXPECT_EQ(remappedPartner.GetHandle(), spawnedPartner.GetHandle());
    EXPECT_NE(remappedPartner.GetUUID(), loadedB.GetUUID());

    std::filesystem::remove(tempLevel);
}
