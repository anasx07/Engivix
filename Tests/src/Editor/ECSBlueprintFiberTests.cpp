#include <gtest/gtest.h>
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Scripting/BlueprintScriptInstance.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/Input.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintCompiler.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include <glm/glm.hpp>

using namespace Engivix;
using namespace Engivix::UI;

namespace {

    static void Connect(Ref<Graph> graph, GraphPin* outPin, GraphPin* inPin) {
        static int s_LinkCounter = 0;
        auto l = CreateRef<GraphLink>("link_ecs_" + std::to_string(++s_LinkCounter), outPin, inPin);
        outPin->links.push_back(l);
        inPin->links.push_back(l);
        graph->addLink(l);
    }

} // anonymous namespace

// -----------------------------------------------------------------------------
// Test 1: Sequential EcsQuery Iteration on Official EnTT Scene
// -----------------------------------------------------------------------------
TEST(ECSBlueprintFiberTests, SequentialEcsQueryIteration) {
    Scene scene;

    // Spawn 60 entities with TransformComponent & VelocityComponent
    for (int i = 0; i < 60; ++i) {
        Entity e = scene.CreateEntity("Moving");
        e.GetComponent<TransformComponent>().Translation = { static_cast<float>(i), 0.0f, 0.0f };
        e.AddComponent<VelocityComponent>(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f);
    }

    // Spawn 40 entities with only TransformComponent (should NOT match Transform+Velocity query)
    for (int i = 0; i < 40; ++i) {
        Entity e = scene.CreateEntity("Static");
        e.GetComponent<TransformComponent>().Translation = { static_cast<float>(i), 10.0f, 0.0f };
    }

    auto graph = CreateRef<Graph>();

    std::vector<BlueprintVariable> vars;
    BlueprintVariable countVar;
    countVar.Id = UUID();
    countVar.Name = "VisitedCount";
    countVar.Type = BlueprintVariableType::Float;
    countVar.DefaultValue = "0.0";
    vars.push_back(countVar);

    auto bpNode = CreateRef<GraphNode>("node_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    auto queryNode = CreateRef<GraphNode>("node_query", "EcsQuery");
    queryNode->nodeType = "ecs_query";
    auto* inQueryExec = queryNode->addInputPin("Exec", PinType::Execution);
    auto* inIncludes = queryNode->addInputPin("Includes", PinType::String);
    inIncludes->defaultValue = "Transform, Velocity";
    auto* outBody = queryNode->addOutputPin("LoopBody", PinType::Execution);
    auto* outCompleted = queryNode->addOutputPin("Completed", PinType::Execution);
    graph->addNode(queryNode);

    auto getVarNode = CreateRef<GraphNode>("node_get_var", "VisitedCount");
    getVarNode->nodeType = "get_var";
    getVarNode->isPure = true;
    getVarNode->variableId = "VisitedCount";
    auto* outGetVarVal = getVarNode->addOutputPin("Value", PinType::Float);
    graph->addNode(getVarNode);

    auto addNode = CreateRef<GraphNode>("node_add", "Add");
    addNode->nodeType = "math_add";
    addNode->isPure = true;
    auto* inAddA = addNode->addInputPin("A", PinType::Float);
    auto* inAddB = addNode->addInputPin("B", PinType::Float);
    inAddB->defaultValue = "1.0";
    auto* outAddVal = addNode->addOutputPin("Result", PinType::Float);
    graph->addNode(addNode);

    auto setVarNode = CreateRef<GraphNode>("node_set_var", "Set VisitedCount");
    setVarNode->nodeType = "set_var";
    setVarNode->variableId = "VisitedCount";
    auto* inSetExec = setVarNode->addInputPin("Exec", PinType::Execution);
    auto* inSetVal = setVarNode->addInputPin("Value", PinType::Float);
    graph->addNode(setVarNode);

    auto doneNode = CreateRef<GraphNode>("node_done", "Print String");
    doneNode->nodeType = "print_string";
    auto* inDoneExec = doneNode->addInputPin("Exec", PinType::Execution);
    auto* inDoneStr = doneNode->addInputPin("InString", PinType::String);
    inDoneStr->defaultValue = "SequentialQueryDone";
    graph->addNode(doneNode);

    Connect(graph, outBpExec, inQueryExec);
    Connect(graph, outBody, inSetExec);
    Connect(graph, outGetVarVal, inAddA);
    Connect(graph, outAddVal, inSetVal);
    Connect(graph, outCompleted, inDoneExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, messages);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir, {}, &scene);
    uint16_t varSlot = ir->FindVariableSlot("VisitedCount");
    EXPECT_NE(varSlot, kInvalidIRVarSlot);

    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Completed);

    EXPECT_FLOAT_EQ(std::get<float>(ctx.InstanceVarSlots[varSlot]), 60.0f);
    EXPECT_EQ(ctx.ExecutionLog.size(), 1);
    EXPECT_EQ(ctx.ExecutionLog[0], "SequentialQueryDone");
}

// -----------------------------------------------------------------------------
// Test 2: Parallel EcsQuery Iteration via TaskScheduler on Official EnTT Scene
// -----------------------------------------------------------------------------
TEST(ECSBlueprintFiberTests, ParallelEcsQueryWithTaskScheduler) {
    bool initializedByTest = false;
    if (!TaskScheduler::Get().IsRunning()) {
        TaskScheduler::Get().Initialize(4);
        initializedByTest = true;
    }

    Scene scene;
    const uint32_t NUM_ENTITIES = 5000;

    for (uint32_t i = 0; i < NUM_ENTITIES; ++i) {
        Entity e = scene.CreateEntity("Agent");
        e.GetComponent<TransformComponent>().Translation = { 0.0f, 0.0f, 0.0f };
        e.AddComponent<VelocityComponent>(glm::vec3(5.0f, 10.0f, 15.0f), 20.0f);
    }

    auto graph = CreateRef<Graph>();

    auto bpNode = CreateRef<GraphNode>("node_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    auto queryNode = CreateRef<GraphNode>("node_query", "EcsQuery");
    queryNode->nodeType = "ecs_query";
    auto* inQueryExec = queryNode->addInputPin("Exec", PinType::Execution);
    auto* inIncludes = queryNode->addInputPin("Includes", PinType::String);
    inIncludes->defaultValue = "Transform, Velocity";
    auto* inParallel = queryNode->addInputPin("Parallel", PinType::Boolean);
    inParallel->defaultValue = "true";
    auto* inBatchSize = queryNode->addInputPin("BatchSize", PinType::Integer);
    inBatchSize->defaultValue = "256";
    auto* outBody = queryNode->addOutputPin("LoopBody", PinType::Execution);
    auto* outCompleted = queryNode->addOutputPin("Completed", PinType::Execution);
    graph->addNode(queryNode);

    auto setLocNode = CreateRef<GraphNode>("node_set_loc", "EntitySetLocation");
    setLocNode->nodeType = "entity_set_location";
    auto* inSetLocExec = setLocNode->addInputPin("Exec", PinType::Execution);
    auto* inLocPin = setLocNode->addInputPin("Location", PinType::Vector3);
    inLocPin->defaultValue = "(777.0, 888.0, 999.0)";
    graph->addNode(setLocNode);

    auto doneNode = CreateRef<GraphNode>("node_done", "Print String");
    doneNode->nodeType = "print_string";
    auto* inDoneExec = doneNode->addInputPin("Exec", PinType::Execution);
    auto* inDoneStr = doneNode->addInputPin("InString", PinType::String);
    inDoneStr->defaultValue = "ParallelQueryFinished";
    graph->addNode(doneNode);

    Connect(graph, outBpExec, inQueryExec);
    Connect(graph, outBody, inSetLocExec);
    Connect(graph, outCompleted, inDoneExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), {}, messages);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir, {}, &scene);
    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Completed);
    EXPECT_EQ(ctx.ExecutionLog.size(), 1);
    EXPECT_EQ(ctx.ExecutionLog[0], "ParallelQueryFinished");

    size_t verifiedCount = 0;
    auto view = scene.GetRegistry().view<TransformComponent, VelocityComponent>();
    for (auto ent : view) {
        const auto& tc = view.get<TransformComponent>(ent);
        EXPECT_FLOAT_EQ(tc.Translation.x, 777.0f);
        EXPECT_FLOAT_EQ(tc.Translation.y, 888.0f);
        EXPECT_FLOAT_EQ(tc.Translation.z, 999.0f);
        verifiedCount++;
    }
    EXPECT_EQ(verifiedCount, NUM_ENTITIES);

    if (initializedByTest) {
        TaskScheduler::Get().Shutdown();
    }
}

// -----------------------------------------------------------------------------
// Test 3: Dynamic Component Tag Mutation Inside Loop Body
// -----------------------------------------------------------------------------
TEST(ECSBlueprintFiberTests, ComponentMutationInsideLoopBody) {
    Scene scene;
    std::vector<entt::entity> entities;
    for (int i = 0; i < 25; ++i) {
        Entity e = scene.CreateEntity("Target");
        e.GetComponent<TransformComponent>().Translation = { static_cast<float>(i), 0.0f, 0.0f };
        entities.push_back(e.GetHandle());
    }

    auto graph = CreateRef<Graph>();

    auto bpNode = CreateRef<GraphNode>("node_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    auto queryNode = CreateRef<GraphNode>("node_query", "EcsQuery");
    queryNode->nodeType = "ecs_query";
    auto* inQueryExec = queryNode->addInputPin("Exec", PinType::Execution);
    auto* inIncludes = queryNode->addInputPin("Includes", PinType::String);
    inIncludes->defaultValue = "Transform";
    auto* outBody = queryNode->addOutputPin("LoopBody", PinType::Execution);
    auto* outCompleted = queryNode->addOutputPin("Completed", PinType::Execution);
    graph->addNode(queryNode);

    auto setCompNode = CreateRef<GraphNode>("node_set_comp", "EntitySetComponent");
    setCompNode->nodeType = "entity_set_component";
    auto* inSetExec = setCompNode->addInputPin("Exec", PinType::Execution);
    auto* inCompName = setCompNode->addInputPin("CompName", PinType::String);
    inCompName->defaultValue = "DeadTag";
    graph->addNode(setCompNode);

    Connect(graph, outBpExec, inQueryExec);
    Connect(graph, outBody, inSetExec);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), {}, messages);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir, {}, &scene);
    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Completed);

    // Verify all 25 entities now have the EnTT sparse tag pool entry for "DeadTag"
    const auto* deadPool = scene.GetRegistry().storage(entt::hashed_string{ "EngivixECSTag::DeadTag" }.value());
    ASSERT_NE(deadPool, nullptr);
    for (entt::entity ent : entities) {
        EXPECT_TRUE(scene.GetRegistry().valid(ent));
        EXPECT_TRUE(deadPool->contains(ent));
    }
}

// -----------------------------------------------------------------------------
// Test 4: Exclusion Filtering (Includes=Transform, Excludes=DeadTag)
// -----------------------------------------------------------------------------
TEST(ECSBlueprintFiberTests, ExclusionFilteringNoneComps) {
    Scene scene;

    // 40 alive entities
    for (int i = 0; i < 40; ++i) {
        Entity e = scene.CreateEntity("Alive");
        e.GetComponent<TransformComponent>().Translation = { 10.0f, 20.0f, 30.0f };
    }

    // 20 dead entities tagged in EnTT sparse pool
    auto& deadPool = scene.GetRegistry().storage<uint8_t>(entt::hashed_string{ "EngivixECSTag::DeadTag" }.value());
    for (int i = 0; i < 20; ++i) {
        Entity e = scene.CreateEntity("Dead");
        e.GetComponent<TransformComponent>().Translation = { 10.0f, 20.0f, 30.0f };
        deadPool.emplace(e.GetHandle(), uint8_t{ 1 });
    }

    auto graph = CreateRef<Graph>();

    std::vector<BlueprintVariable> vars;
    BlueprintVariable aliveVar;
    aliveVar.Id = UUID();
    aliveVar.Name = "AliveCount";
    aliveVar.Type = BlueprintVariableType::Float;
    aliveVar.DefaultValue = "0.0";
    vars.push_back(aliveVar);

    auto bpNode = CreateRef<GraphNode>("node_bp", "Begin Play");
    bpNode->nodeType = "event_begin_play";
    auto* outBpExec = bpNode->addOutputPin("Output", PinType::Execution);
    graph->addNode(bpNode);

    auto queryNode = CreateRef<GraphNode>("node_query", "EcsQuery");
    queryNode->nodeType = "ecs_query";
    auto* inQueryExec = queryNode->addInputPin("Exec", PinType::Execution);
    auto* inIncludes = queryNode->addInputPin("Includes", PinType::String);
    inIncludes->defaultValue = "Transform";
    auto* inExcludes = queryNode->addInputPin("Excludes", PinType::String);
    inExcludes->defaultValue = "DeadTag";
    auto* outBody = queryNode->addOutputPin("LoopBody", PinType::Execution);
    graph->addNode(queryNode);

    auto getVarNode = CreateRef<GraphNode>("node_get_var", "AliveCount");
    getVarNode->nodeType = "get_var";
    getVarNode->isPure = true;
    getVarNode->variableId = "AliveCount";
    auto* outGetVarVal = getVarNode->addOutputPin("Value", PinType::Float);
    graph->addNode(getVarNode);

    auto addNode = CreateRef<GraphNode>("node_add", "Add");
    addNode->nodeType = "math_add";
    addNode->isPure = true;
    auto* inAddA = addNode->addInputPin("A", PinType::Float);
    auto* inAddB = addNode->addInputPin("B", PinType::Float);
    inAddB->defaultValue = "1.0";
    auto* outAddVal = addNode->addOutputPin("Result", PinType::Float);
    graph->addNode(addNode);

    auto setVarNode = CreateRef<GraphNode>("node_set_var", "Set AliveCount");
    setVarNode->nodeType = "set_var";
    setVarNode->variableId = "AliveCount";
    auto* inSetExec = setVarNode->addInputPin("Exec", PinType::Execution);
    auto* inSetVal = setVarNode->addInputPin("Value", PinType::Float);
    graph->addNode(setVarNode);

    Connect(graph, outBpExec, inQueryExec);
    Connect(graph, outBody, inSetExec);
    Connect(graph, outGetVarVal, inAddA);
    Connect(graph, outAddVal, inSetVal);

    std::vector<CompileMessage> messages;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, messages);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir, {}, &scene);
    uint16_t varSlot = ir->FindVariableSlot("AliveCount");

    EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
    EXPECT_EQ(status, EFiberStatus::Completed);

    // Exactly 40 alive entities visited; DeadTag entities were excluded
    EXPECT_FLOAT_EQ(std::get<float>(ctx.InstanceVarSlots[varSlot]), 40.0f);
}

namespace {
    static Ref<GraphNode> AddRegNode(Ref<Graph> graph, const std::string& id, const std::string& type) {
        auto node = NodeRegistry<BlueprintDomain>::Get().CreateNode(type);
        EXPECT_NE(node, nullptr) << "NodeRegistry missing: " << type;
        if (node) {
            node->id = id;
            graph->addNode(node);
        }
        return node;
    }

    static BlueprintVariable MakeFloatVar(const std::string& name, const std::string& defVal = "0.0") {
        BlueprintVariable v;
        v.Id = UUID();
        v.Name = name;
        v.Type = BlueprintVariableType::Float;
        v.DefaultValue = defVal;
        return v;
    }

    static BlueprintVariable MakeBoolVar(const std::string& name, const std::string& defVal = "false") {
        BlueprintVariable v;
        v.Id = UUID();
        v.Name = name;
        v.Type = BlueprintVariableType::Bool;
        v.DefaultValue = defVal;
        return v;
    }

    static BlueprintVariable MakeStringVar(const std::string& name, const std::string& defVal = "") {
        BlueprintVariable v;
        v.Id = UUID();
        v.Name = name;
        v.Type = BlueprintVariableType::String;
        v.DefaultValue = defVal;
        return v;
    }
}

TEST(ECSBlueprintFiberTests, GameplayParity_AudioAndMixerExecution) {
    Scene scene;
    auto& mixer = AudioMixer::Get();
    const float origVol = mixer.GetBusVolume(AudioBus::SFX);
    const bool origMuted = mixer.IsBusMuted(AudioBus::SFX);

    auto graph = CreateRef<Graph>();
    std::vector<BlueprintVariable> vars = {
        MakeFloatVar("BusVolOut", "0.0"),
        MakeBoolVar("BusMutedOut", "false")
    };

    auto evBegin = AddRegNode(graph, "n_begin", "event_begin_play");
    auto play2d = AddRegNode(graph, "n_play2d", "audio_play_2d");
    auto setBusVol = AddRegNode(graph, "n_setbusvol", "audio_set_bus_volume");
    auto setBusMute = AddRegNode(graph, "n_setbusmute", "audio_set_bus_muted");
    auto stopSnd = AddRegNode(graph, "n_stop", "audio_stop");
    auto getBusVol = AddRegNode(graph, "n_getbusvol", "audio_get_bus_volume");
    auto isBusMute = AddRegNode(graph, "n_isbusmute", "audio_is_bus_muted");

    auto setVarVol = AddRegNode(graph, "n_set_vol", "set_var");
    setVarVol->variableId = "BusVolOut";
    auto* varVolIn = setVarVol->inputPins[1].get();

    auto setVarMute = AddRegNode(graph, "n_set_mute", "set_var");
    setVarMute->variableId = "BusMutedOut";
    auto* varMuteIn = setVarMute->inputPins[1].get();

    play2d->findInputPin("SoundPath")->defaultValue = "assets/audio/click.wav";
    play2d->findInputPin("Volume")->defaultValue = "0.8";
    play2d->findInputPin("Bus")->defaultValue = "SFX";

    setBusVol->findInputPin("Bus")->defaultValue = "SFX";
    setBusVol->findInputPin("Volume")->defaultValue = "0.35";
    setBusMute->findInputPin("Bus")->defaultValue = "SFX";
    setBusMute->findInputPin("Muted")->defaultValue = "true";

    getBusVol->findInputPin("Bus")->defaultValue = "SFX";
    isBusMute->findInputPin("Bus")->defaultValue = "SFX";

    Connect(graph, evBegin->findOutputPin("Exec"), play2d->findInputPin("Exec"));
    Connect(graph, play2d->findOutputPin("Exec"), setBusVol->findInputPin("Exec"));
    Connect(graph, setBusVol->findOutputPin("Exec"), setBusMute->findInputPin("Exec"));
    Connect(graph, setBusMute->findOutputPin("Exec"), stopSnd->findInputPin("Exec"));
    Connect(graph, play2d->findOutputPin("AudioEntity"), stopSnd->findInputPin("Target"));
    Connect(graph, stopSnd->findOutputPin("Exec"), setVarVol->findInputPin("Exec"));
    Connect(graph, getBusVol->findOutputPin("Volume"), varVolIn);
    Connect(graph, setVarVol->findOutputPin("Exec"), setVarMute->findInputPin("Exec"));
    Connect(graph, isBusMute->findOutputPin("Muted"), varMuteIn);

    std::vector<CompileMessage> msgs;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, msgs);
    ASSERT_NE(ir, nullptr);
    ASSERT_TRUE(BlueprintFiberVM::SupportsGraph(*ir));

    auto ctx = BlueprintFiberVM::CreateContext(*ir, {}, &scene);
    EXPECT_EQ(BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play"), EFiberStatus::Completed);

    // Verify 2D audio entity created & stopped
    auto audioView = scene.GetRegistry().view<AudioSourceComponent>();
    ASSERT_EQ(audioView.size(), 1u);
    for (auto e : audioView) {
        const auto& asc = audioView.get<AudioSourceComponent>(e);
        EXPECT_EQ(asc.Bus, AudioBus::SFX);
        EXPECT_FALSE(asc.IsPlaying);
        EXPECT_NEAR(asc.Volume, 0.8f, 0.001f);
    }

    EXPECT_NEAR(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("BusVolOut")]), 0.35f, 0.001f);
    EXPECT_TRUE(std::get<bool>(ctx.InstanceVarSlots[ir->FindVariableSlot("BusMutedOut")]));

    mixer.SetBusVolume(AudioBus::SFX, origVol);
    mixer.SetBusMuted(AudioBus::SFX, origMuted);
}

TEST(ECSBlueprintFiberTests, GameplayParity_UIFocusAndWidgetsExecution) {
    Scene scene;
    Entity uiEnt = scene.CreateEntity("HUD");
    auto& uiComp = uiEnt.AddComponent<UIComponent>();

    auto root = CreateRef<IGUICanvasPanel>();
    root->SetName("Root");
    auto panel = CreateRef<IGUIBox>(IGUIBox::Orientation::Vertical);
    panel->SetName("PauseBox");

    auto label = CreateRef<IGUIText>("Initial");
    label->SetName("StatusLabel");

    auto slider = CreateRef<IGUISlider>(0.2f);
    slider->SetName("MasterSlider");

    bool btnClicked = false;
    auto btn1 = CreateRef<IGUIButton>("Resume");
    btn1->SetName("BtnResume");
    auto btn2 = CreateRef<IGUIButton>("Quit");
    btn2->SetName("BtnQuit");
    btn2->SetOnClicked([&btnClicked]() { btnClicked = true; });

    panel->AddChild(label);
    panel->AddChild(slider);
    panel->AddChild(btn1);
    panel->AddChild(btn2);
    root->AddChild(panel);
    uiComp.IGUIRoot = root;
    UIEngine::ResolveRootWidget(uiComp);

    auto graph = CreateRef<Graph>();
    std::vector<BlueprintVariable> vars = {
        MakeBoolVar("VisibleOut", "false"),
        MakeFloatVar("SliderValOut", "0.0"),
        MakeStringVar("FocusedOut", "")
    };

    auto evBegin = AddRegNode(graph, "n_begin", "event_begin_play");
    auto setVis = AddRegNode(graph, "n_setvis", "ui_set_visible");
    auto setTxt = AddRegNode(graph, "n_settxt", "ui_set_text");
    auto setVal = AddRegNode(graph, "n_setval", "ui_set_value");
    auto setFocus = AddRegNode(graph, "n_setfocus", "ui_set_focus");
    auto nav = AddRegNode(graph, "n_nav", "ui_navigate");
    auto submit = AddRegNode(graph, "n_submit", "ui_submit");

    auto isVis = AddRegNode(graph, "n_isvis", "ui_is_visible");
    auto getVal = AddRegNode(graph, "n_getval", "ui_get_value");
    auto getFocus = AddRegNode(graph, "n_getfocus", "ui_get_focused");

    auto svVis = AddRegNode(graph, "n_sv_vis", "set_var");
    svVis->variableId = "VisibleOut";
    auto svVal = AddRegNode(graph, "n_sv_val", "set_var");
    svVal->variableId = "SliderValOut";
    auto svFocus = AddRegNode(graph, "n_sv_focus", "set_var");
    svFocus->variableId = "FocusedOut";

    setVis->findInputPin("WidgetName")->defaultValue = "StatusLabel";
    setVis->findInputPin("Visible")->defaultValue = "true";
    setTxt->findInputPin("WidgetName")->defaultValue = "StatusLabel";
    setTxt->findInputPin("Text")->defaultValue = "BlueprintUpdated";
    setVal->findInputPin("WidgetName")->defaultValue = "MasterSlider";
    setVal->findInputPin("Value")->defaultValue = "0.75";
    setFocus->findInputPin("WidgetName")->defaultValue = "BtnResume";
    nav->findInputPin("Direction")->defaultValue = "Down";

    isVis->findInputPin("WidgetName")->defaultValue = "StatusLabel";
    getVal->findInputPin("WidgetName")->defaultValue = "MasterSlider";

    Connect(graph, evBegin->findOutputPin("Exec"), setVis->findInputPin("Exec"));
    Connect(graph, setVis->findOutputPin("Exec"), setTxt->findInputPin("Exec"));
    Connect(graph, setTxt->findOutputPin("Exec"), setVal->findInputPin("Exec"));
    Connect(graph, setVal->findOutputPin("Exec"), setFocus->findInputPin("Exec"));
    Connect(graph, setFocus->findOutputPin("Exec"), nav->findInputPin("Exec"));
    Connect(graph, nav->findOutputPin("Exec"), svFocus->findInputPin("Exec"));
    Connect(graph, getFocus->findOutputPin("WidgetName"), svFocus->inputPins[1].get());
    Connect(graph, svFocus->findOutputPin("Exec"), submit->findInputPin("Exec"));
    Connect(graph, submit->findOutputPin("Exec"), svVis->findInputPin("Exec"));
    Connect(graph, isVis->findOutputPin("Visible"), svVis->inputPins[1].get());
    Connect(graph, svVis->findOutputPin("Exec"), svVal->findInputPin("Exec"));
    Connect(graph, getVal->findOutputPin("Value"), svVal->inputPins[1].get());

    std::vector<CompileMessage> msgs;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, msgs);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir, uiEnt, &scene);
    EXPECT_EQ(BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play"), EFiberStatus::Completed);

    EXPECT_EQ(label->GetText(), "BlueprintUpdated");
    EXPECT_NEAR(slider->GetValue(), 0.75f, 0.001f);
    EXPECT_TRUE(std::get<bool>(ctx.InstanceVarSlots[ir->FindVariableSlot("VisibleOut")]));
    EXPECT_NEAR(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("SliderValOut")]), 0.75f, 0.001f);
    EXPECT_EQ(std::get<std::string>(ctx.InstanceVarSlots[ir->FindVariableSlot("FocusedOut")]), "BtnQuit");
    EXPECT_TRUE(btnClicked);
}

TEST(ECSBlueprintFiberTests, GameplayParity_MaterialVFXCameraLightSceneAndGamepad) {
    Scene scene;
    Entity meshEnt = scene.CreateEntity("Fighter");
    meshEnt.AddComponent<MeshRendererComponent>();

    Entity camEnt = scene.CreateEntity("MainCam");
    auto& cam = camEnt.AddComponent<CameraComponent>();
    cam.Primary = true;

    Entity lightEnt = scene.CreateEntity("BeaconLight");
    lightEnt.AddComponent<PointLightComponent>();

    Input::SetHeadlessMode(true);
    GamepadState gp;
    gp.Connected = true;
    gp.Buttons[0] = true; // Gamepad A
    gp.Axes[0] = 0.6f;    // LeftX
    Input::InjectGamepadState(0, gp);

    auto graph = CreateRef<Graph>();
    std::vector<BlueprintVariable> vars = {
        MakeFloatVar("RoughnessOut", "0.0"),
        MakeBoolVar("PausedOut", "false"),
        MakeBoolVar("GpAOut", "false"),
        MakeFloatVar("GpAxisOut", "0.0"),
        MakeBoolVar("CursorLockedOut", "false")
    };

    auto evBegin = AddRegNode(graph, "n_begin", "event_begin_play");
    auto flash = AddRegNode(graph, "n_flash", "material_trigger_hit_flash");
    auto setScalar = AddRegNode(graph, "n_setscalar", "material_set_scalar");
    auto burst = AddRegNode(graph, "n_burst", "particle_burst");
    auto camGet = AddRegNode(graph, "n_camget", "camera_get_main");
    auto camFov = AddRegNode(graph, "n_camfov", "camera_set_fov");
    auto camShake = AddRegNode(graph, "n_camshake", "camera_shake");
    auto setLightInt = AddRegNode(graph, "n_lint", "light_set_intensity");
    auto setLightRad = AddRegNode(graph, "n_lrad", "light_set_radius");
    auto pauseScene = AddRegNode(graph, "n_pause", "scene_set_paused");
    auto lockCursor = AddRegNode(graph, "n_lock", "input_set_cursor_locked");

    auto getScalar = AddRegNode(graph, "n_getscalar", "material_get_scalar");
    auto isPaused = AddRegNode(graph, "n_ispaused", "scene_is_paused");
    auto gpBtn = AddRegNode(graph, "n_gpbtn", "input_gamepad_button_pressed");
    auto gpAxis = AddRegNode(graph, "n_gpaxis", "input_gamepad_axis");
    auto cursorLocked = AddRegNode(graph, "n_curlock", "input_is_cursor_locked");

    auto svScalar = AddRegNode(graph, "n_sv_scalar", "set_var"); svScalar->variableId = "RoughnessOut";
    auto svPaused = AddRegNode(graph, "n_sv_paused", "set_var"); svPaused->variableId = "PausedOut";
    auto svGpA = AddRegNode(graph, "n_sv_gpa", "set_var"); svGpA->variableId = "GpAOut";
    auto svGpAx = AddRegNode(graph, "n_sv_gpax", "set_var"); svGpAx->variableId = "GpAxisOut";
    auto svCur = AddRegNode(graph, "n_sv_cur", "set_var"); svCur->variableId = "CursorLockedOut";

    flash->findInputPin("Duration")->defaultValue = "0.4";
    flash->findInputPin("Intensity")->defaultValue = "3.0";
    setScalar->findInputPin("ParamName")->defaultValue = "Roughness";
    setScalar->findInputPin("Value")->defaultValue = "0.22";
    getScalar->findInputPin("ParamName")->defaultValue = "Roughness";
    burst->findInputPin("Preset")->defaultValue = "goal";
    burst->findInputPin("Location")->defaultValue = "1,2,3";
    camFov->findInputPin("FOV")->defaultValue = "75.0";
    camShake->findInputPin("Intensity")->defaultValue = "0.5";
    camShake->findInputPin("Duration")->defaultValue = "0.35";
    setLightInt->findInputPin("Intensity")->defaultValue = "12.5";
    setLightRad->findInputPin("Radius")->defaultValue = "18.0";
    pauseScene->findInputPin("Paused")->defaultValue = "true";
    lockCursor->findInputPin("Locked")->defaultValue = "true";
    gpBtn->findInputPin("GamepadId")->defaultValue = "0";
    gpBtn->findInputPin("Button")->defaultValue = "0";
    gpAxis->findInputPin("GamepadId")->defaultValue = "0";
    gpAxis->findInputPin("Axis")->defaultValue = "0";

    Connect(graph, evBegin->findOutputPin("Exec"), flash->findInputPin("Exec"));
    Connect(graph, flash->findOutputPin("Exec"), setScalar->findInputPin("Exec"));
    Connect(graph, setScalar->findOutputPin("Exec"), burst->findInputPin("Exec"));
    Connect(graph, burst->findOutputPin("Exec"), camFov->findInputPin("Exec"));
    Connect(graph, camGet->findOutputPin("Camera"), camFov->findInputPin("Target"));
    Connect(graph, camFov->findOutputPin("Exec"), camShake->findInputPin("Exec"));
    Connect(graph, camShake->findOutputPin("Exec"), pauseScene->findInputPin("Exec"));
    Connect(graph, pauseScene->findOutputPin("Exec"), lockCursor->findInputPin("Exec"));
    Connect(graph, lockCursor->findOutputPin("Exec"), svScalar->findInputPin("Exec"));
    Connect(graph, getScalar->findOutputPin("Value"), svScalar->inputPins[1].get());
    Connect(graph, svScalar->findOutputPin("Exec"), svPaused->findInputPin("Exec"));
    Connect(graph, isPaused->findOutputPin("Paused"), svPaused->inputPins[1].get());
    Connect(graph, svPaused->findOutputPin("Exec"), svGpA->findInputPin("Exec"));
    Connect(graph, gpBtn->findOutputPin("Pressed"), svGpA->inputPins[1].get());
    Connect(graph, svGpA->findOutputPin("Exec"), svGpAx->findInputPin("Exec"));
    Connect(graph, gpAxis->findOutputPin("Value"), svGpAx->inputPins[1].get());
    Connect(graph, svGpAx->findOutputPin("Exec"), svCur->findInputPin("Exec"));
    Connect(graph, cursorLocked->findOutputPin("Locked"), svCur->inputPins[1].get());

    std::vector<CompileMessage> msgs;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, msgs);
    ASSERT_NE(ir, nullptr);

    auto ctx = BlueprintFiberVM::CreateContext(*ir, meshEnt, &scene);
    EXPECT_EQ(BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play"), EFiberStatus::Completed);

    // Hit flash + scalar
    const auto& mr = meshEnt.GetComponent<MeshRendererComponent>();
    EXPECT_NEAR(mr.HitFlashDuration, 0.4f, 0.001f);
    EXPECT_NEAR(mr.HitFlashPeakAmount, 3.0f, 0.001f);
    EXPECT_NEAR(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("RoughnessOut")]), 0.22f, 0.001f);

    // Particle burst spawned
    EXPECT_EQ(scene.GetRegistry().view<ParticleEmitterComponent>().size(), 1u);

    // Camera FOV updated
    EXPECT_NEAR(cam.PerspFOV, glm::radians(75.0f), 0.001f);

    // Light intensity & radius via lightEnt context
    auto lightGraph = CreateRef<Graph>();
    auto lBegin = AddRegNode(lightGraph, "l_begin", "event_begin_play");
    auto lInt = AddRegNode(lightGraph, "l_int", "light_set_intensity");
    auto lRad = AddRegNode(lightGraph, "l_rad", "light_set_radius");
    lInt->findInputPin("Intensity")->defaultValue = "12.5";
    lRad->findInputPin("Radius")->defaultValue = "18.0";
    Connect(lightGraph, lBegin->findOutputPin("Exec"), lInt->findInputPin("Exec"));
    Connect(lightGraph, lInt->findOutputPin("Exec"), lRad->findInputPin("Exec"));
    auto lightIr = BlueprintCompiler::CompileToIR(lightGraph.get(), {}, msgs);
    auto lightCtx = BlueprintFiberVM::CreateContext(*lightIr, lightEnt, &scene);
    EXPECT_EQ(BlueprintFiberVM::ExecuteEvent(lightCtx, *lightIr, "event_begin_play"), EFiberStatus::Completed);
    EXPECT_NEAR(lightEnt.GetComponent<PointLightComponent>().Intensity, 12.5f, 0.001f);
    EXPECT_NEAR(lightEnt.GetComponent<PointLightComponent>().Radius, 18.0f, 0.001f);

    // Pause + Gamepad + Cursor locked
    EXPECT_TRUE(scene.IsPaused());
    EXPECT_TRUE(std::get<bool>(ctx.InstanceVarSlots[ir->FindVariableSlot("PausedOut")]));
    EXPECT_TRUE(std::get<bool>(ctx.InstanceVarSlots[ir->FindVariableSlot("GpAOut")]));
    EXPECT_NEAR(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("GpAxisOut")]), 0.6f, 0.001f);
    EXPECT_TRUE(std::get<bool>(ctx.InstanceVarSlots[ir->FindVariableSlot("CursorLockedOut")]));

    Input::SetCursorMode(CursorMode::Normal);
    Input::InjectGamepadState(0, GamepadState{});
    Input::SetHeadlessMode(false);
}

TEST(ECSBlueprintFiberTests, GameplayParity_OverlapSphereAndCollisionTriggerEvents) {
    ScriptEngine::Init();
    Scene scene;

    Entity collider = scene.CreateEntity("EnemyCollider");
    collider.GetComponent<TransformComponent>().Translation = { 42.0f, 0.0f, 0.0f };
    collider.AddComponent<SphereColliderComponent>().Radius = 1.5f;

    auto graph = CreateRef<Graph>();
    std::vector<BlueprintVariable> vars = {
        MakeFloatVar("CollisionOtherX", "-1.0"),
        MakeFloatVar("TriggerOtherX", "-1.0"),
        MakeFloatVar("OverlapCountOut", "0.0")
    };

    // OnCollisionBegin -> get OtherEntity location.X -> set CollisionOtherX -> overlap_sphere(0,0,0, 100)
    auto evCol = AddRegNode(graph, "ev_col", "event_collision_begin");
    auto getColLoc = AddRegNode(graph, "n_col_loc", "entity_get_location");
    auto brkCol = AddRegNode(graph, "n_col_brk", "break_vector");
    auto svCol = AddRegNode(graph, "n_sv_col", "set_var"); svCol->variableId = "CollisionOtherX";
    auto overlap = AddRegNode(graph, "n_overlap", "physics_overlap_sphere");
    overlap->findInputPin("Center")->defaultValue = "42,0,0";
    overlap->findInputPin("Radius")->defaultValue = "3.0";
    auto castCnt = AddRegNode(graph, "n_cast_cnt", "cast_to_float");
    auto svCnt = AddRegNode(graph, "n_sv_cnt", "set_var"); svCnt->variableId = "OverlapCountOut";

    Connect(graph, evCol->findOutputPin("Exec"), svCol->findInputPin("Exec"));
    Connect(graph, evCol->findOutputPin("OtherEntity"), getColLoc->findInputPin("Target"));
    Connect(graph, getColLoc->findOutputPin("Location"), brkCol->findInputPin("Vector"));
    Connect(graph, brkCol->findOutputPin("X"), svCol->inputPins[1].get());
    Connect(graph, svCol->findOutputPin("Exec"), overlap->findInputPin("Exec"));
    Connect(graph, overlap->findOutputPin("Exec"), svCnt->findInputPin("Exec"));
    Connect(graph, overlap->findOutputPin("Count"), castCnt->findInputPin("Value"));
    Connect(graph, castCnt->findOutputPin("Return"), svCnt->inputPins[1].get());

    // OnTriggerEnter -> get OtherEntity location.X -> set TriggerOtherX
    auto evTrig = AddRegNode(graph, "ev_trig", "event_trigger_enter");
    auto getTrigLoc = AddRegNode(graph, "n_trig_loc", "entity_get_location");
    auto brkTrig = AddRegNode(graph, "n_trig_brk", "break_vector");
    auto svTrig = AddRegNode(graph, "n_sv_trig", "set_var"); svTrig->variableId = "TriggerOtherX";

    Connect(graph, evTrig->findOutputPin("Exec"), svTrig->findInputPin("Exec"));
    Connect(graph, evTrig->findOutputPin("OtherEntity"), getTrigLoc->findInputPin("Target"));
    Connect(graph, getTrigLoc->findOutputPin("Location"), brkTrig->findInputPin("Vector"));
    Connect(graph, brkTrig->findOutputPin("X"), svTrig->inputPins[1].get());

    std::vector<CompileMessage> msgs;
    auto ir = BlueprintCompiler::CompileToIR(graph.get(), vars, msgs);
    ASSERT_NE(ir, nullptr);

    auto bpAsset = CreateRef<BlueprintAsset>();
    bpAsset->Handle = 9988776655ULL;
    bpAsset->BlueprintName = "BP_CollisionTriggerParity";
    bpAsset->Variables = vars;
    bpAsset->GeneratedClass->MainGraph = std::make_shared<RuntimeGraph>(); // CompileToIR already produced IR; cache IR directly
    bpAsset->GeneratedClass->CompiledIR = ir;
    AssetManager::AddAssetToCache(bpAsset->Handle, bpAsset);

    Entity player = scene.CreateEntity("PlayerActor");
    auto& bc = player.AddComponent<BlueprintComponent>();
    bc.BlueprintAsset = bpAsset->Handle;
    bc.BlueprintName = bpAsset->BlueprintName;

    scene.OnRuntimeStart();

    ASSERT_TRUE(player.HasComponent<NativeScriptComponent>());
    auto* scriptInst = player.GetComponent<NativeScriptComponent>().Instance;
    auto* bpInst = dynamic_cast<BlueprintScriptInstance*>(scriptInst);
    ASSERT_NE(bpInst, nullptr);

    scriptInst->OnCollisionBegin(collider);
    scriptInst->OnTriggerEnter(collider);

    const auto& ctx = bpInst->GetFiberContext();
    EXPECT_NEAR(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("CollisionOtherX")]), 42.0f, 0.001f);
    EXPECT_NEAR(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("TriggerOtherX")]), 42.0f, 0.001f);
    EXPECT_GE(std::get<float>(ctx.InstanceVarSlots[ir->FindVariableSlot("OverlapCountOut")]), 1.0f);

    scene.OnRuntimeStop();
}
