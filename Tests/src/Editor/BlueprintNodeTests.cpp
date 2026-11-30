#include <gtest/gtest.h>
#include "Engivix/Core/BlueprintFiber.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Core/GraphSerialization.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/Service.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintCompiler.h"
#include "Editor/Panels/BlueprintEditorPanel/SBlueprintPreview.h"
#include "Editor/Viewport/BlueprintViewportClient.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "Engivix/Core/VFS.h"
#include <filesystem>

namespace Engivix {

    inline void CompilePin(const Engivix::UI::GraphPin* uiPin, RuntimePin& outPin) {
        if (!uiPin) return;

        outPin.Id = uiPin->id;
        outPin.Name = uiPin->name;
        
        switch (uiPin->type) {
            case Engivix::UI::PinType::Float: outPin.Type = "Float"; break;
            case Engivix::UI::PinType::Integer: outPin.Type = "Int"; break;
            case Engivix::UI::PinType::Boolean: outPin.Type = "Bool"; break;
            case Engivix::UI::PinType::String: outPin.Type = "String"; break;
            case Engivix::UI::PinType::Vector2: outPin.Type = "Vector2"; break;
            case Engivix::UI::PinType::Vector3: outPin.Type = "Vector3"; break;
            case Engivix::UI::PinType::Vector4: outPin.Type = "Vector4"; break;
            case Engivix::UI::PinType::Color: outPin.Type = "Color"; break;
            case Engivix::UI::PinType::Object: outPin.Type = "Object"; break;
            case Engivix::UI::PinType::Delegate: outPin.Type = "Delegate"; break;
            case Engivix::UI::PinType::Array: outPin.Type = "Array"; break;
            case Engivix::UI::PinType::Wildcard: outPin.Type = "Wildcard"; break;
            default: outPin.Type = "Flow"; break;
        }

        outPin.DefaultValue = uiPin->defaultValue;
        outPin.Direction = (uiPin->direction == Engivix::UI::PinDirection::Input) ? RuntimePinDirection::Input : RuntimePinDirection::Output;
        outPin.IsSplit = uiPin->isSplit;
        outPin.IsSubPin = uiPin->isSubPin;
        if (uiPin->parentPin) outPin.ParentPinId = uiPin->parentPin->id;

        // Compile Links
        for (const auto& link : uiPin->links) {
            if (!link || !link->isValid()) continue;
            if (outPin.Direction == RuntimePinDirection::Input) {
                if (link->startPin && link->startPin->node) {
                    outPin.Links.push_back({link->startPin->node->id, link->startPin->name});
                }
            } else {
                if (link->endPin && link->endPin->node) {
                    outPin.Links.push_back({link->endPin->node->id, link->endPin->name});
                }
            }
        }
    }

    inline std::shared_ptr<RuntimeGraph> CompileGraph(Ref<Engivix::UI::Graph> uiGraph) {
        if (!uiGraph) return nullptr;
        auto outRuntimeGraph = std::make_shared<RuntimeGraph>();

        for (const auto& uiNode : uiGraph->getNodes()) {
            RuntimeNode rtNode;
            rtNode.Id = uiNode->id;
            rtNode.NodeType = uiNode->nodeType;
            rtNode.Title = uiNode->title;
            rtNode.VariableId = uiNode->variableId;
            rtNode.IsPure = uiNode->isPure;
            rtNode.HasBreakpoint = uiNode->hasBreakpoint;

            // Compile Input Pins
            for (const auto& pin : uiNode->inputPins) {
                RuntimePin rtPin;
                CompilePin(pin.get(), rtPin);
                rtNode.InputPins.push_back(rtPin);
            }

            // Compile Output Pins
            for (const auto& pin : uiNode->outputPins) {
                RuntimePin rtPin;
                CompilePin(pin.get(), rtPin);
                rtNode.OutputPins.push_back(rtPin);
            }

            outRuntimeGraph->Nodes[rtNode.Id] = rtNode;
        }
        return outRuntimeGraph;
    }

    struct FiberTestVM {
        std::shared_ptr<RuntimeGraph> LastRtGraph;
        std::shared_ptr<CompiledBlueprintIR> IR;
        ExecutionContext Ctx;
        Entity Owner;
        std::vector<BlueprintFunction> Functions;
        std::unordered_map<std::string, BPVariant> PendingVars;
        float PendingDeltaTime = 0.016f;

        ~FiberTestVM() {
            if (Ctx.FiberId != 0) {
                BlueprintFiberVM::UnregisterFiberContext(Ctx.FiberId);
            }
            if (Owner) {
                BlueprintFiberVM::UnregisterContext(Owner);
            }
        }

        void SetOwnerEntity(Entity owner) {
            Owner = owner;
            Ctx.OwnerEntity = owner;
            Ctx.ActiveScene = owner.GetScene();
            if (IR && Owner) {
                BlueprintFiberVM::RegisterContext(Owner, &Ctx, IR.get());
            }
        }

        void RegisterFunction(const std::string& name, std::shared_ptr<RuntimeGraph> graph) {
            for (auto& fn : Functions) {
                if (fn.Name == name) {
                    fn.Graph = std::move(graph);
                    IR.reset();
                    return;
                }
            }
            BlueprintFunction fn;
            fn.Name = name;
            fn.Graph = std::move(graph);
            Functions.push_back(std::move(fn));
            IR.reset();
        }

        void EnsureIR(const std::shared_ptr<RuntimeGraph>& rtGraph) {
            if (!rtGraph) return;
            if (IR && LastRtGraph == rtGraph) return;

            if (Ctx.FiberId != 0) {
                BlueprintFiberVM::UnregisterFiberContext(Ctx.FiberId);
            }
            std::vector<BlueprintVariable> vars;
            vars.reserve(PendingVars.size());
            for (const auto& [name, _] : PendingVars) {
                BlueprintVariable v;
                v.Id = UUID();
                v.Name = name;
                v.Type = BlueprintVariableType::Float;
                vars.push_back(std::move(v));
            }
            IR = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars, Functions);
            LastRtGraph = rtGraph;
            if (IR) {
                Ctx = BlueprintFiberVM::CreateContext(*IR, Owner, Owner ? Owner.GetScene() : nullptr);
                Ctx.DeltaTime = PendingDeltaTime;
                for (const auto& [name, val] : PendingVars) {
                    BlueprintFiberVM::SetVariable(Ctx, *IR, name, val);
                }
                BlueprintFiberVM::RegisterFiberContext(&Ctx, IR.get());
                if (Owner) {
                    BlueprintFiberVM::RegisterContext(Owner, &Ctx, IR.get());
                }
            }
        }

        void SetVariable(const std::string& name, const BPVariant& val) {
            PendingVars[name] = val;
            if (IR) {
                BlueprintFiberVM::SetVariable(Ctx, *IR, name, val);
            }
        }

        BPVariant GetVariable(const std::string& name, const BPVariant& def = 0.0f) const {
            if (IR && IR->FindVariableSlot(name) != kInvalidIRVarSlot) {
                return BlueprintFiberVM::GetVariable(Ctx, *IR, name, def);
            }
            auto it = PendingVars.find(name);
            return (it != PendingVars.end()) ? it->second : def;
        }

        void ExecuteEvent(const std::shared_ptr<RuntimeGraph>& rtGraph, const std::string& eventName, const std::vector<BPVariant>& args = {}) {
            EnsureIR(rtGraph);
            if (IR && !eventName.empty()) {
                BlueprintFiberVM::ExecuteEvent(Ctx, *IR, eventName, args);
            }
        }

        void Tick(float dt) {
            PendingDeltaTime = dt;
            if (IR) {
                BlueprintFiberVM::StepFiber(Ctx, *IR, dt);
            } else {
                Ctx.DeltaTime = dt;
            }
        }

        void BindEvent(const std::string& dispatcherName, const BPDelegate& del) {
            BlueprintFiberVM::BindEvent(Ctx, dispatcherName, del);
        }

        void UnbindEvent(const std::string& dispatcherName, const BPDelegate& del) {
            BlueprintFiberVM::UnbindEvent(Ctx, dispatcherName, del);
        }

        void BroadcastEvent(const std::string& dispatcherName) {
            if (IR) {
                BlueprintFiberVM::BroadcastEvent(Ctx, *IR, dispatcherName);
            } else {
                CompiledBlueprintIR emptyIr;
                BlueprintFiberVM::BroadcastEvent(Ctx, emptyIr, dispatcherName);
            }
        }

        const std::unordered_map<std::string, BPVariant>& GetLastReturnValues() const {
            return Ctx.LastReturnValues;
        }

        static void ClearSharedDispatchers() {
            BlueprintFiberVM::ClearSharedDispatchers();
        }
    };

    TEST(BlueprintNodeTests, VectorMathNodes) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // We use a dummy set_var node to pull the value of our math nodes
        auto setVarNode = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
        setVarNode->nodeType = "set_var";
        setVarNode->variableId = "TestResult";
        setVarNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVarNode->addInputPin("Value", Engivix::UI::PinType::Float);
        setVarNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarNode);

        auto dotNode = CreateRef<Engivix::UI::GraphNode>("dot", "Dot Product");
        dotNode->nodeType = "math_dot_product";
        dotNode->isPure = true;
        dotNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "1, 0, 0";
        dotNode->addInputPin("B", Engivix::UI::PinType::Vector3)->defaultValue = "0, 1, 0";
        auto dotOut = dotNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        graph->addNode(dotNode);

        graph->addLink(dotOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVarNode->findInputPin("Exec"));

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
        
        // Dot product of (1,0,0) and (0,1,0) should be 0
        EXPECT_EQ(std::get<float>(vm.GetVariable("TestResult", 99.0f)), 0.0f);
    }

    TEST(BlueprintNodeTests, EntityScaleNode) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
        Scene scene;
        Entity ent = scene.CreateEntity();
        vm.SetOwnerEntity(ent);

        auto setScaleNode = CreateRef<Engivix::UI::GraphNode>("set_scale", "Set Scale");
        setScaleNode->nodeType = "entity_set_scale";
        setScaleNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setScaleNode->addInputPin("Target", Engivix::UI::PinType::Object); // Defaults to self
        setScaleNode->addInputPin("Scale", Engivix::UI::PinType::Vector3)->defaultValue = "2, 3, 4";
        setScaleNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setScaleNode);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setScaleNode->findInputPin("Exec"));

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");

        auto scale = ent.GetComponent<TransformComponent>().Scale;
        EXPECT_EQ(scale.x, 2.0f);
        EXPECT_EQ(scale.y, 3.0f);
        EXPECT_EQ(scale.z, 4.0f);
    }

    TEST(BlueprintNodeTests, PureMathAndDivisionSafety) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVarNode = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
        setVarNode->nodeType = "set_var";
        setVarNode->variableId = "MathResult";
        setVarNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVarNode->addInputPin("Value", Engivix::UI::PinType::Float);
        setVarNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarNode);

        // test math_add
        auto addNode = CreateRef<Engivix::UI::GraphNode>("add", "Math Add");
        addNode->nodeType = "math_add";
        addNode->isPure = true;
        addNode->addInputPin("A", Engivix::UI::PinType::Float)->defaultValue = "15.0";
        addNode->addInputPin("B", Engivix::UI::PinType::Float)->defaultValue = "27.0";
        auto addOut = addNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        graph->addNode(addNode);

        graph->addLink(addOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVarNode->findInputPin("Exec"));

        auto compiledGraph = CompileGraph(graph);
        vm.ExecuteEvent(compiledGraph, "event_begin_play");
        EXPECT_NEAR(std::get<float>(vm.GetVariable("MathResult", 0.0f)), 42.0f, 0.001f);

        // Test division by zero safety
        auto divNode = CreateRef<Engivix::UI::GraphNode>("div", "Math Divide");
        divNode->nodeType = "math_divide";
        divNode->isPure = true;
        divNode->addInputPin("A", Engivix::UI::PinType::Float)->defaultValue = "10.0";
        divNode->addInputPin("B", Engivix::UI::PinType::Float)->defaultValue = "0.0";
        auto divOut = divNode->addOutputPin("Value", Engivix::UI::PinType::Float);

        auto graph2 = Engivix::CreateRef<Engivix::UI::Graph>();
        graph2->addNode(setVarNode);
        graph2->addNode(divNode);
        graph2->addNode(eventNode);
        graph2->addLink(divOut, valPin);
        graph2->addLink(eventNode->findOutputPin("Exec"), setVarNode->findInputPin("Exec"));

        vm.ExecuteEvent(CompileGraph(graph2), "event_begin_play");
        EXPECT_NEAR(std::get<float>(vm.GetVariable("MathResult", 99.0f)), 0.0f, 0.001f); // Division by zero returns 0.0f safely
    }

    TEST(BlueprintNodeTests, StringFormatSafety) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVarNode = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
        setVarNode->nodeType = "set_var";
        setVarNode->variableId = "StringResult";
        setVarNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVarNode->addInputPin("Value", Engivix::UI::PinType::String);
        setVarNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarNode);

        // Create string_format node
        auto formatNode = CreateRef<Engivix::UI::GraphNode>("format", "String Format");
        formatNode->nodeType = "string_format";
        formatNode->isPure = true;
        formatNode->addInputPin("Format", Engivix::UI::PinType::String)->defaultValue = "Hello {0} World {1}";
        formatNode->addInputPin("Arg0", Engivix::UI::PinType::String)->defaultValue = "{0} nesting test"; // testing our infinite loop fix!
        formatNode->addInputPin("Arg1", Engivix::UI::PinType::String)->defaultValue = "OK";
        auto formatOut = formatNode->addOutputPin("Value", Engivix::UI::PinType::String);
        graph->addNode(formatNode);

        graph->addLink(formatOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVarNode->findInputPin("Exec"));

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
        
        std::string res = std::get<std::string>(vm.GetVariable("StringResult", ""));
        EXPECT_EQ(res, "Hello {0} nesting test World OK");
    }

    TEST(BlueprintNodeTests, CastingAndCaches) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVarNode = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
        setVarNode->nodeType = "set_var";
        setVarNode->variableId = "IntResult";
        setVarNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVarNode->addInputPin("Value", Engivix::UI::PinType::Integer);
        setVarNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarNode);

        // Create cast_to_int node
        auto castNode = CreateRef<Engivix::UI::GraphNode>("cast", "Cast to Int");
        castNode->nodeType = "cast_to_int";
        castNode->isPure = true;
        castNode->addInputPin("Value", Engivix::UI::PinType::Float)->defaultValue = "56.78";
        auto castOut = castNode->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(castNode);

        graph->addLink(castOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVarNode->findInputPin("Exec"));

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
        
        EXPECT_EQ(std::get<int>(vm.GetVariable("IntResult", 0)), 56);
    }

    TEST(BlueprintNodeTests, DoOnceNode) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        auto beginExec = eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);

        auto doOnceNode = CreateRef<Engivix::UI::GraphNode>("do_once_1", "Do Once");
        doOnceNode->nodeType = "do_once";
        auto doOnceExec = doOnceNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto doOnceReset = doOnceNode->addInputPin("Reset", Engivix::UI::PinType::Execution);
        doOnceNode->addInputPin("StartClosed", Engivix::UI::PinType::Boolean)->defaultValue = "false";
        auto doOnceOut = doOnceNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(doOnceNode);

        auto setVarNode = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
        setVarNode->nodeType = "set_var";
        setVarNode->variableId = "Counter";
        auto setExec = setVarNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVarNode->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "1";
        setVarNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarNode);

        graph->addLink(beginExec, doOnceExec);
        graph->addLink(doOnceOut, setExec);

        // Wire reset event before compiling the graph into IR
        auto resetEventNode = CreateRef<Engivix::UI::GraphNode>("reset_ev", "Reset Event");
        resetEventNode->nodeType = "event_reset";
        auto resetExec = resetEventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(resetEventNode);
        graph->addLink(resetExec, doOnceReset);

        vm.SetVariable("Counter", 0);
        auto rtGraph = CompileGraph(graph);

        // First execution -> should fire
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<int>(vm.GetVariable("Counter", 0)), 1);

        // Second execution without reset -> should NOT fire
        vm.SetVariable("Counter", 0);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<int>(vm.GetVariable("Counter", 0)), 0);

        // Fire reset event
        vm.ExecuteEvent(rtGraph, "event_reset");

        // Now execute begin_play again -> should fire!
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<int>(vm.GetVariable("Counter", 0)), 1);
    }

    TEST(BlueprintNodeTests, FlipFlopNode) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("tick", "Event Tick");
        eventNode->nodeType = "event_tick";
        auto tickExec = eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);

        auto flipFlop = CreateRef<Engivix::UI::GraphNode>("ff", "Flip Flop");
        flipFlop->nodeType = "flip_flop";
        auto ffExec = flipFlop->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto ffA = flipFlop->addOutputPin("A", Engivix::UI::PinType::Execution);
        auto ffB = flipFlop->addOutputPin("B", Engivix::UI::PinType::Execution);
        flipFlop->addOutputPin("IsA", Engivix::UI::PinType::Boolean);
        graph->addNode(flipFlop);

        auto setVarA = CreateRef<Engivix::UI::GraphNode>("set_a", "Set A");
        setVarA->nodeType = "set_var";
        setVarA->variableId = "Side";
        auto setAExec = setVarA->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVarA->addInputPin("Value", Engivix::UI::PinType::String)->defaultValue = "SideA";
        setVarA->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarA);

        auto setVarB = CreateRef<Engivix::UI::GraphNode>("set_b", "Set B");
        setVarB->nodeType = "set_var";
        setVarB->variableId = "Side";
        auto setBExec = setVarB->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVarB->addInputPin("Value", Engivix::UI::PinType::String)->defaultValue = "SideB";
        setVarB->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarB);

        graph->addLink(tickExec, ffExec);
        graph->addLink(ffA, setAExec);
        graph->addLink(ffB, setBExec);

        auto rtGraph = CompileGraph(graph);

        // 1st tick -> SideA
        vm.ExecuteEvent(rtGraph, "event_tick");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("Side", "")), "SideA");

        // 2nd tick -> SideB
        vm.ExecuteEvent(rtGraph, "event_tick");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("Side", "")), "SideB");

        // 3rd tick -> SideA
        vm.ExecuteEvent(rtGraph, "event_tick");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("Side", "")), "SideA");
    }

    TEST(BlueprintNodeTests, GateNode) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto gate = CreateRef<Engivix::UI::GraphNode>("gate_1", "Gate");
        gate->nodeType = "gate";
        auto enterPin = gate->addInputPin("Enter", Engivix::UI::PinType::Execution);
        auto openPin = gate->addInputPin("Open", Engivix::UI::PinType::Execution);
        auto closePin = gate->addInputPin("Close", Engivix::UI::PinType::Execution);
        auto togglePin = gate->addInputPin("Toggle", Engivix::UI::PinType::Execution);
        gate->addInputPin("StartClosed", Engivix::UI::PinType::Boolean)->defaultValue = "true";
        auto exitPin = gate->addOutputPin("Exit", Engivix::UI::PinType::Execution);
        graph->addNode(gate);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Var");
        setVar->nodeType = "set_var";
        setVar->variableId = "Passed";
        auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar->addInputPin("Value", Engivix::UI::PinType::Boolean)->defaultValue = "true";
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto evEnter = CreateRef<Engivix::UI::GraphNode>("ev_enter", "Ev Enter");
        evEnter->nodeType = "event_enter";
        auto evEnterOut = evEnter->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evEnter);

        auto evOpen = CreateRef<Engivix::UI::GraphNode>("ev_open", "Ev Open");
        evOpen->nodeType = "event_open";
        auto evOpenOut = evOpen->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evOpen);

        auto evClose = CreateRef<Engivix::UI::GraphNode>("ev_close", "Ev Close");
        evClose->nodeType = "event_close";
        auto evCloseOut = evClose->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evClose);

        graph->addLink(evEnterOut, enterPin);
        graph->addLink(evOpenOut, openPin);
        graph->addLink(evCloseOut, closePin);
        graph->addLink(exitPin, setExec);

        auto rtGraph = CompileGraph(graph);

        // 1. Initial: StartClosed=true -> Enter should not pass
        vm.SetVariable("Passed", false);
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_FALSE(std::get<bool>(vm.GetVariable("Passed", false)));

        // 2. Open gate
        vm.ExecuteEvent(rtGraph, "event_open");

        // 3. Now Enter -> should pass
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_TRUE(std::get<bool>(vm.GetVariable("Passed", false)));

        // 4. Close gate
        vm.SetVariable("Passed", false);
        vm.ExecuteEvent(rtGraph, "event_close");
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_FALSE(std::get<bool>(vm.GetVariable("Passed", false)));
    }

    TEST(BlueprintNodeTests, DoNNode) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto doN = CreateRef<Engivix::UI::GraphNode>("don_1", "Do N");
        doN->nodeType = "do_n";
        auto enterPin = doN->addInputPin("Enter", Engivix::UI::PinType::Execution);
        doN->addInputPin("N", Engivix::UI::PinType::Integer)->defaultValue = "3";
        auto resetPin = doN->addInputPin("Reset", Engivix::UI::PinType::Execution);
        auto exitPin = doN->addOutputPin("Exit", Engivix::UI::PinType::Execution);
        doN->addOutputPin("Counter", Engivix::UI::PinType::Integer);
        graph->addNode(doN);

        auto evEnter = CreateRef<Engivix::UI::GraphNode>("ev_enter", "Ev Enter");
        evEnter->nodeType = "event_enter";
        auto evEnterOut = evEnter->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evEnter);

        auto evReset = CreateRef<Engivix::UI::GraphNode>("ev_reset", "Ev Reset");
        evReset->nodeType = "event_reset";
        auto evResetOut = evReset->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evReset);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Var");
        setVar->nodeType = "set_var";
        setVar->variableId = "ExecCount";
        auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Integer);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        graph->addLink(evEnterOut, enterPin);
        graph->addLink(evResetOut, resetPin);
        graph->addLink(exitPin, setExec);
        graph->addLink(doN->findOutputPin("Counter"), valPin);

        auto rtGraph = CompileGraph(graph);

        vm.SetVariable("ExecCount", 0);
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<int>(vm.GetVariable("ExecCount", 0)), 1);

        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<int>(vm.GetVariable("ExecCount", 0)), 2);

        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<int>(vm.GetVariable("ExecCount", 0)), 3);

        // 4th execution -> Should NOT fire, counter stays at 3
        vm.SetVariable("ExecCount", 999);
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<int>(vm.GetVariable("ExecCount", 0)), 999);

        // Reset -> can execute again
        vm.ExecuteEvent(rtGraph, "event_reset");
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<int>(vm.GetVariable("ExecCount", 0)), 1);
    }

    TEST(BlueprintNodeTests, RetriggerableDelayNode) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        ev->nodeType = "event_begin_play";
        auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(ev);

        auto delay = CreateRef<Engivix::UI::GraphNode>("delay_1", "Retriggerable Delay");
        delay->nodeType = "retriggerable_delay";
        auto dExec = delay->addInputPin("Exec", Engivix::UI::PinType::Execution);
        delay->addInputPin("Duration", Engivix::UI::PinType::Float)->defaultValue = "0.2";
        auto dOut = delay->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(delay);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Var");
        setVar->nodeType = "set_var";
        setVar->variableId = "CompletedCount";
        auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "1";
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        graph->addLink(evOut, dExec);
        graph->addLink(dOut, setExec);

        auto rtGraph = CompileGraph(graph);

        vm.SetVariable("CompletedCount", 0);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // Advance by 0.1s (not completed yet)
        vm.Tick(0.1f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("CompletedCount", 0)), 0);

        // Retrigger! This should reset the timer countdown to 0.2s
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // Advance by another 0.1s -> total elapsed since start is 0.2s, but since retrigger it's only 0.1s!
        vm.Tick(0.1f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("CompletedCount", 0)), 0);

        // Advance by another 0.15s -> now 0.25s since retrigger -> Completed fires!
        vm.Tick(0.15f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("CompletedCount", 0)), 1);
    }

    TEST(BlueprintNodeTests, IsValidNodes) {
        FiberTestVM vm;
        Scene scene;
        Entity validEnt = scene.CreateEntity();
        Entity invalidEnt;

        auto graph = CreateRef<Engivix::UI::Graph>();

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Var");
        setVar->nodeType = "set_var";
        setVar->variableId = "Result";
        setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Boolean);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto pureValid = CreateRef<Engivix::UI::GraphNode>("pure_valid", "Is Valid Pure");
        pureValid->nodeType = "is_valid_pure";
        pureValid->isPure = true;
        auto inputPin = pureValid->addInputPin("Input", Engivix::UI::PinType::Object);
        auto retPin = pureValid->addOutputPin("Return", Engivix::UI::PinType::Boolean);
        graph->addNode(pureValid);

        auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        ev->nodeType = "event_begin_play";
        auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(ev);

        graph->addLink(evOut, setVar->findInputPin("Exec"));
        graph->addLink(retPin, valPin);

        auto getVar = CreateRef<Engivix::UI::GraphNode>("get_var", "Get Var");
        getVar->nodeType = "get_var";
        getVar->isPure = true;
        getVar->variableId = "TargetEnt";
        auto getOut = getVar->addOutputPin("Value", Engivix::UI::PinType::Object);
        graph->addNode(getVar);
        graph->addLink(getOut, inputPin);

        auto rtGraph = CompileGraph(graph);

        vm.SetVariable("TargetEnt", validEnt);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_TRUE(std::get<bool>(vm.GetVariable("Result", false)));

        vm.SetVariable("TargetEnt", invalidEnt);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_FALSE(std::get<bool>(vm.GetVariable("Result", true)));
    }

    TEST(BlueprintNodeTests, SelectNode) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Var");
        setVar->nodeType = "set_var";
        setVar->variableId = "SelectedColor";
        setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::String);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto select = CreateRef<Engivix::UI::GraphNode>("sel", "Select");
        select->nodeType = "select";
        select->isPure = true;
        auto idxPin = select->addInputPin("Index", Engivix::UI::PinType::Boolean);
        select->addInputPin("A", Engivix::UI::PinType::String)->defaultValue = "Red";
        select->addInputPin("B", Engivix::UI::PinType::String)->defaultValue = "Blue";
        auto retPin = select->addOutputPin("Return", Engivix::UI::PinType::String);
        graph->addNode(select);

        auto getVar = CreateRef<Engivix::UI::GraphNode>("get_idx", "Get Var");
        getVar->nodeType = "get_var";
        getVar->isPure = true;
        getVar->variableId = "Condition";
        graph->addNode(getVar);

        auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        ev->nodeType = "event_begin_play";
        auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(ev);

        graph->addLink(evOut, setVar->findInputPin("Exec"));
        graph->addLink(getVar->addOutputPin("Value", Engivix::UI::PinType::Boolean), idxPin);
        graph->addLink(retPin, valPin);

        auto rtGraph = CompileGraph(graph);

        // When Condition == false -> Selects "A" ("Red")
        vm.SetVariable("Condition", false);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("SelectedColor", "")), "Red");

        // When Condition == true -> Selects "B" ("Blue")
        vm.SetVariable("Condition", true);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("SelectedColor", "")), "Blue");
    }

    TEST(BlueprintNodeTests, GameplayTagNodes) {
        FiberTestVM vm;
        Scene scene;
        Entity ent = scene.CreateEntity();
        auto& tagComp = ent.AddComponent<GameplayTagComponent>();
        tagComp.AddTag("Character.Player.Warrior");
        tagComp.AddTag("Status.Buff.Speed");
        vm.SetOwnerEntity(ent);

        // 1. Test tag_matches (hierarchical match)
        {
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Var");
            setVar->nodeType = "set_var";
            setVar->variableId = "TagResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Boolean);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto tagMatches = CreateRef<Engivix::UI::GraphNode>("matches", "Matches Tag");
            tagMatches->nodeType = "tag_matches";
            tagMatches->isPure = true;
            tagMatches->addInputPin("Tag", Engivix::UI::PinType::String)->defaultValue = "Character.Player.Warrior";
            tagMatches->addInputPin("Other", Engivix::UI::PinType::String)->defaultValue = "Character.Player";
            tagMatches->addInputPin("Exact", Engivix::UI::PinType::Boolean)->defaultValue = "false";
            auto retPin = tagMatches->addOutputPin("Return", Engivix::UI::PinType::Boolean);
            graph->addNode(tagMatches);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(ev);

            graph->addLink(evOut, setVar->findInputPin("Exec"));
            graph->addLink(retPin, valPin);

            auto rtGraph = CompileGraph(graph);

            // Hierarchical match: "Character.Player.Warrior" matches "Character.Player" -> true
            vm.ExecuteEvent(rtGraph, "event_begin_play");
            EXPECT_TRUE(std::get<bool>(vm.GetVariable("TagResult", false)));
        }

        // 2. Test tag_has_tag node
        {
            auto graph2 = CreateRef<Engivix::UI::Graph>();

            auto setVar2 = CreateRef<Engivix::UI::GraphNode>("set_var2", "Set Var 2");
            setVar2->nodeType = "set_var";
            setVar2->variableId = "TagResult";
            setVar2->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin2 = setVar2->addInputPin("Value", Engivix::UI::PinType::Boolean);
            setVar2->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph2->addNode(setVar2);

            auto ev2 = CreateRef<Engivix::UI::GraphNode>("begin2", "Begin Play 2");
            ev2->nodeType = "event_begin_play";
            auto evOut2 = ev2->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph2->addNode(ev2);

            auto tagHasTag = CreateRef<Engivix::UI::GraphNode>("has_tag", "Actor Has Tag");
            tagHasTag->nodeType = "tag_has_tag";
            tagHasTag->isPure = true;
            tagHasTag->addInputPin("Target", Engivix::UI::PinType::Object);
            tagHasTag->addInputPin("Tag", Engivix::UI::PinType::String)->defaultValue = "Status.Buff";
            tagHasTag->addInputPin("Exact", Engivix::UI::PinType::Boolean)->defaultValue = "false";
            auto retHasPin = tagHasTag->addOutputPin("Return", Engivix::UI::PinType::Boolean);
            graph2->addNode(tagHasTag);

            graph2->addLink(evOut2, setVar2->findInputPin("Exec"));
            graph2->addLink(retHasPin, valPin2);

            vm.ExecuteEvent(CompileGraph(graph2), "event_begin_play");
            EXPECT_TRUE(std::get<bool>(vm.GetVariable("TagResult", false)));
        }

        // 3. Test tag_has_any node
        {
            auto graph3 = CreateRef<Engivix::UI::Graph>();

            auto setVar3 = CreateRef<Engivix::UI::GraphNode>("set_var3", "Set Var 3");
            setVar3->nodeType = "set_var";
            setVar3->variableId = "TagResult";
            setVar3->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin3 = setVar3->addInputPin("Value", Engivix::UI::PinType::Boolean);
            setVar3->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph3->addNode(setVar3);

            auto ev3 = CreateRef<Engivix::UI::GraphNode>("begin3", "Begin Play 3");
            ev3->nodeType = "event_begin_play";
            auto evOut3 = ev3->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph3->addNode(ev3);

            auto tagHasAny = CreateRef<Engivix::UI::GraphNode>("has_any", "Actor Has Any Tags");
            tagHasAny->nodeType = "tag_has_any";
            tagHasAny->isPure = true;
            tagHasAny->addInputPin("Target", Engivix::UI::PinType::Object);
            tagHasAny->addInputPin("Tags", Engivix::UI::PinType::String)->defaultValue = "Status.Debuff, Character.Player";
            auto retAnyPin = tagHasAny->addOutputPin("Return", Engivix::UI::PinType::Boolean);
            graph3->addNode(tagHasAny);

            graph3->addLink(evOut3, setVar3->findInputPin("Exec"));
            graph3->addLink(retAnyPin, valPin3);

            vm.ExecuteEvent(CompileGraph(graph3), "event_begin_play");
            EXPECT_TRUE(std::get<bool>(vm.GetVariable("TagResult", false)));
        }

        // 4. Test make_gameplay_tag node
        {
            auto graph4 = CreateRef<Engivix::UI::Graph>();

            auto setVar4 = CreateRef<Engivix::UI::GraphNode>("set_var4", "Set Var 4");
            setVar4->nodeType = "set_var";
            setVar4->variableId = "CreatedTag";
            setVar4->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin4 = setVar4->addInputPin("Value", Engivix::UI::PinType::String);
            setVar4->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph4->addNode(setVar4);

            auto ev4 = CreateRef<Engivix::UI::GraphNode>("begin4", "Begin Play 4");
            ev4->nodeType = "event_begin_play";
            auto evOut4 = ev4->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph4->addNode(ev4);

            auto makeTag = CreateRef<Engivix::UI::GraphNode>("make_tag", "Make Literal GameplayTag");
            makeTag->nodeType = "make_gameplay_tag";
            makeTag->isPure = true;
            makeTag->addInputPin("TagName", Engivix::UI::PinType::String)->defaultValue = "Weapon.Ranged.Pistol";
            auto retTagPin = makeTag->addOutputPin("Tag", Engivix::UI::PinType::String);
            graph4->addNode(makeTag);

            graph4->addLink(evOut4, setVar4->findInputPin("Exec"));
            graph4->addLink(retTagPin, valPin4);

            vm.ExecuteEvent(CompileGraph(graph4), "event_begin_play");
            EXPECT_EQ(std::get<std::string>(vm.GetVariable("CreatedTag", "")), "Weapon.Ranged.Pistol");
        }
    }

    TEST(BlueprintNodeTests, SequenceNodeExecution) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        ev->nodeType = "event_begin_play";
        auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(ev);

        auto seq = CreateRef<Engivix::UI::GraphNode>("seq", "Sequence");
        seq->nodeType = "sequence";
        auto seqIn = seq->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto then0 = seq->addOutputPin("Then 0", Engivix::UI::PinType::Execution);
        auto then1 = seq->addOutputPin("Then 1", Engivix::UI::PinType::Execution);
        graph->addNode(seq);

        auto setVar0 = CreateRef<Engivix::UI::GraphNode>("set0", "Set Var 0");
        setVar0->nodeType = "set_var";
        setVar0->variableId = "Branch0";
        auto set0In = setVar0->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar0->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "100";
        setVar0->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar0);

        auto setVar1 = CreateRef<Engivix::UI::GraphNode>("set1", "Set Var 1");
        setVar1->nodeType = "set_var";
        setVar1->variableId = "Branch1";
        auto set1In = setVar1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar1->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "200";
        setVar1->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar1);

        graph->addLink(evOut, seqIn);
        graph->addLink(then0, set0In);
        graph->addLink(then1, set1In);

        vm.SetVariable("Branch0", 0);
        vm.SetVariable("Branch1", 0);

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");

        EXPECT_EQ(std::get<int>(vm.GetVariable("Branch0", 0)), 100);
        EXPECT_EQ(std::get<int>(vm.GetVariable("Branch1", 0)), 200);
    }

    TEST(BlueprintNodeTests, MultiGateNodeExecution) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto evEnter = CreateRef<Engivix::UI::GraphNode>("ev_enter", "Ev Enter");
        evEnter->nodeType = "event_enter";
        auto evEnterOut = evEnter->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evEnter);

        auto mg = CreateRef<Engivix::UI::GraphNode>("mg", "MultiGate");
        mg->nodeType = "multi_gate";
        auto mgIn = mg->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto mgReset = mg->addInputPin("Reset", Engivix::UI::PinType::Execution);
        mg->addInputPin("IsRandom", Engivix::UI::PinType::Boolean)->defaultValue = "false";
        mg->addInputPin("Loop", Engivix::UI::PinType::Boolean)->defaultValue = "false";
        mg->addInputPin("StartIndex", Engivix::UI::PinType::Integer)->defaultValue = "0";
        auto out0 = mg->addOutputPin("Out 0", Engivix::UI::PinType::Execution);
        auto out1 = mg->addOutputPin("Out 1", Engivix::UI::PinType::Execution);
        graph->addNode(mg);

        auto setVar0 = CreateRef<Engivix::UI::GraphNode>("set0", "Set Var 0");
        setVar0->nodeType = "set_var";
        setVar0->variableId = "ActiveGate";
        auto set0In = setVar0->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar0->addInputPin("Value", Engivix::UI::PinType::String)->defaultValue = "Gate0";
        setVar0->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar0);

        auto setVar1 = CreateRef<Engivix::UI::GraphNode>("set1", "Set Var 1");
        setVar1->nodeType = "set_var";
        setVar1->variableId = "ActiveGate";
        auto set1In = setVar1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar1->addInputPin("Value", Engivix::UI::PinType::String)->defaultValue = "Gate1";
        setVar1->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar1);

        graph->addLink(evEnterOut, mgIn);
        graph->addLink(out0, set0In);
        graph->addLink(out1, set1In);

        auto evReset = CreateRef<Engivix::UI::GraphNode>("ev_reset", "Ev Reset");
        evReset->nodeType = "event_reset";
        auto evResetOut = evReset->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(evReset);
        graph->addLink(evResetOut, mgReset);

        auto rtGraph = CompileGraph(graph);

        // 1st pulse -> Gate 0
        vm.SetVariable("ActiveGate", "");
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("ActiveGate", "")), "Gate0");

        // 2nd pulse -> Gate 1
        vm.SetVariable("ActiveGate", "");
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("ActiveGate", "")), "Gate1");

        // 3rd pulse (Loop=false) -> no output fired
        vm.SetVariable("ActiveGate", "None");
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("ActiveGate", "")), "None");

        // Now test reset
        vm.ExecuteEvent(rtGraph, "event_reset");

        // Pulse after reset -> Gate 0 fires again!
        vm.ExecuteEvent(rtGraph, "event_enter");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("ActiveGate", "")), "Gate0");
    }

    TEST(BlueprintNodeTests, AdvancedVectorMathSuite) {
        FiberTestVM vm;

        // 1. Dot Product with non-zero angle
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "DotResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto dotNode = CreateRef<Engivix::UI::GraphNode>("dot", "Dot Product");
            dotNode->nodeType = "math_dot_product";
            dotNode->isPure = true;
            dotNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "1, 2, 3";
            dotNode->addInputPin("B", Engivix::UI::PinType::Vector3)->defaultValue = "4, 5, 6";
            auto dotOut = dotNode->addOutputPin("Value", Engivix::UI::PinType::Float);
            graph->addNode(dotNode);
            graph->addLink(dotOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            // 1*4 + 2*5 + 3*6 = 4 + 10 + 18 = 32
            EXPECT_NEAR(std::get<float>(vm.GetVariable("DotResult", 0.0f)), 32.0f, 0.001f);
        }

        // 2. Cross Product
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "CrossResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Vector3);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto crossNode = CreateRef<Engivix::UI::GraphNode>("cross", "Cross Product");
            crossNode->nodeType = "math_cross_product";
            crossNode->isPure = true;
            crossNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "1, 0, 0";
            crossNode->addInputPin("B", Engivix::UI::PinType::Vector3)->defaultValue = "0, 1, 0";
            auto crossOut = crossNode->addOutputPin("Value", Engivix::UI::PinType::Vector3);
            graph->addNode(crossNode);
            graph->addLink(crossOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            glm::vec3 res = std::get<glm::vec3>(vm.GetVariable("CrossResult", glm::vec3(0.0f)));
            EXPECT_NEAR(res.x, 0.0f, 0.001f);
            EXPECT_NEAR(res.y, 0.0f, 0.001f);
            EXPECT_NEAR(res.z, 1.0f, 0.001f);
        }

        // 3. Vector Length and Distance
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "DistResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto distNode = CreateRef<Engivix::UI::GraphNode>("dist", "Distance");
            distNode->nodeType = "vector_distance";
            distNode->isPure = true;
            distNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "1, 2, 3";
            distNode->addInputPin("B", Engivix::UI::PinType::Vector3)->defaultValue = "4, 6, 3";
            auto distOut = distNode->addOutputPin("Value", Engivix::UI::PinType::Float);
            graph->addNode(distNode);
            graph->addLink(distOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            // Distance between (1,2,3) and (4,6,3) is sqrt(3^2 + 4^2) = 5.0
            EXPECT_NEAR(std::get<float>(vm.GetVariable("DistResult", 0.0f)), 5.0f, 0.001f);
        }

        // 4. Vector Normalize
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "NormResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Vector3);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto normNode = CreateRef<Engivix::UI::GraphNode>("norm", "Normalize");
            normNode->nodeType = "vector_normalize";
            normNode->isPure = true;
            normNode->addInputPin("V", Engivix::UI::PinType::Vector3)->defaultValue = "0, 5, 0";
            auto normOut = normNode->addOutputPin("Value", Engivix::UI::PinType::Vector3);
            graph->addNode(normNode);
            graph->addLink(normOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            glm::vec3 res = std::get<glm::vec3>(vm.GetVariable("NormResult", glm::vec3(0.0f)));
            EXPECT_NEAR(res.x, 0.0f, 0.001f);
            EXPECT_NEAR(res.y, 1.0f, 0.001f);
            EXPECT_NEAR(res.z, 0.0f, 0.001f);
        }
    }

    TEST(BlueprintNodeTests, OverloadedMathNodes) {
        FiberTestVM vm;

        // 1. Vector + Vector addition
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "VecAddResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Vector3);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto addNode = CreateRef<Engivix::UI::GraphNode>("add", "Math Add");
            addNode->nodeType = "math_add";
            addNode->isPure = true;
            addNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "1, 2, 3";
            addNode->addInputPin("B", Engivix::UI::PinType::Vector3)->defaultValue = "4, 5, 6";
            auto addOut = addNode->addOutputPin("Value", Engivix::UI::PinType::Vector3);
            graph->addNode(addNode);
            graph->addLink(addOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            glm::vec3 res = std::get<glm::vec3>(vm.GetVariable("VecAddResult", glm::vec3(0.0f)));
            EXPECT_EQ(res.x, 5.0f);
            EXPECT_EQ(res.y, 7.0f);
            EXPECT_EQ(res.z, 9.0f);
        }

        // 2. Vector * Float multiplication (scalar scaling)
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "VecMulResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Vector3);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto mulNode = CreateRef<Engivix::UI::GraphNode>("mul", "Math Multiply");
            mulNode->nodeType = "math_multiply";
            mulNode->isPure = true;
            mulNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "2, 3, 4";
            mulNode->addInputPin("B", Engivix::UI::PinType::Float)->defaultValue = "3.0";
            auto mulOut = mulNode->addOutputPin("Value", Engivix::UI::PinType::Vector3);
            graph->addNode(mulNode);
            graph->addLink(mulOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            glm::vec3 res = std::get<glm::vec3>(vm.GetVariable("VecMulResult", glm::vec3(0.0f)));
            EXPECT_EQ(res.x, 6.0f);
            EXPECT_EQ(res.y, 9.0f);
            EXPECT_EQ(res.z, 12.0f);
        }

        // 3. Vector Lerp
        {
            auto graph = CreateRef<Engivix::UI::Graph>();
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_var", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "VecLerpResult";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Vector3);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            auto lerpNode = CreateRef<Engivix::UI::GraphNode>("lerp", "Math Lerp");
            lerpNode->nodeType = "math_lerp";
            lerpNode->isPure = true;
            lerpNode->addInputPin("A", Engivix::UI::PinType::Vector3)->defaultValue = "0, 10, 0";
            lerpNode->addInputPin("B", Engivix::UI::PinType::Vector3)->defaultValue = "10, 20, 0";
            lerpNode->addInputPin("Alpha", Engivix::UI::PinType::Float)->defaultValue = "0.5";
            auto lerpOut = lerpNode->addOutputPin("Value", Engivix::UI::PinType::Vector3);
            graph->addNode(lerpNode);
            graph->addLink(lerpOut, valPin);

            auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
            ev->nodeType = "event_begin_play";
            graph->addNode(ev);
            graph->addLink(ev->addOutputPin("Exec", Engivix::UI::PinType::Execution), setVar->findInputPin("Exec"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            glm::vec3 res = std::get<glm::vec3>(vm.GetVariable("VecLerpResult", glm::vec3(0.0f)));
            EXPECT_NEAR(res.x, 5.0f, 0.001f);
            EXPECT_NEAR(res.y, 15.0f, 0.001f);
            EXPECT_NEAR(res.z, 0.0f, 0.001f);
        }

        {
            // Event Tick Delta Seconds injection test
            FiberTestVM vm;
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto tickNode = CreateRef<Engivix::UI::GraphNode>("tick_1", "Event Tick");
            tickNode->nodeType = "event_tick";
            auto tickExec = tickNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            auto tickDelta = tickNode->addOutputPin("Delta Seconds", Engivix::UI::PinType::Float);
            graph->addNode(tickNode);

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_delta", "Set SavedDelta");
            setVar->nodeType = "set_var";
            setVar->variableId = "SavedDelta";
            auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto setVal = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setVar);

            graph->addLink(tickExec, setExec);
            graph->addLink(tickDelta, setVal);

            auto rtGraph = CompileGraph(graph);

            // 1. Pass positional argument (0.01667f)
            vm.ExecuteEvent(rtGraph, "event_tick", { 0.01667f });
            EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("SavedDelta", 0.0f)), 0.01667f);

            // 2. Next tick with 0.03333f
            vm.ExecuteEvent(rtGraph, "event_tick", { 0.03333f });
            EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("SavedDelta", 0.0f)), 0.03333f);

            // 3. Explicit tick delta argument
            vm.ExecuteEvent(rtGraph, "event_tick", { 0.05f });
            EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("SavedDelta", 0.0f)), 0.05f);

            // 4. Fallback to StepFiber delta time
            vm.Tick(0.02f);
            vm.ExecuteEvent(rtGraph, "event_tick");
            EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("SavedDelta", 0.0f)), 0.02f);
        }
    }

    TEST(BlueprintNodeTests, UE5_KismetMath_FInterpAndVInterp) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVarF = CreateRef<Engivix::UI::GraphNode>("set_f", "Set FInterp");
        setVarF->nodeType = "set_var";
        setVarF->variableId = "FInterpResult";
        setVarF->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valFPin = setVarF->addInputPin("Value", Engivix::UI::PinType::Float);
        setVarF->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVarF);

        auto finterp = CreateRef<Engivix::UI::GraphNode>("finterp", "FInterp To");
        finterp->nodeType = "math_finterp_to";
        finterp->isPure = true;
        finterp->addInputPin("Current", Engivix::UI::PinType::Float)->defaultValue = "0.0";
        finterp->addInputPin("Target", Engivix::UI::PinType::Float)->defaultValue = "10.0";
        finterp->addInputPin("DeltaTime", Engivix::UI::PinType::Float)->defaultValue = "0.1";
        finterp->addInputPin("InterpSpeed", Engivix::UI::PinType::Float)->defaultValue = "5.0";
        auto fOut = finterp->addOutputPin("Return", Engivix::UI::PinType::Float);
        graph->addNode(finterp);
        graph->addLink(fOut, valFPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVarF->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // FInterpTo: current + (target - current) * clamp(dt * speed, 0, 1) = 0 + 10 * 0.5 = 5.0f
        EXPECT_NEAR(std::get<float>(vm.GetVariable("FInterpResult", 0.0f)), 5.0f, 0.001f);
    }

    TEST(BlueprintNodeTests, UE5_KismetMath_MapRangeAndAngle) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_map", "Set MapRange");
        setVar->nodeType = "set_var";
        setVar->variableId = "MapResult";
        setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto mapNode = CreateRef<Engivix::UI::GraphNode>("map", "Map Range Clamped");
        mapNode->nodeType = "math_map_range_clamped";
        mapNode->isPure = true;
        mapNode->addInputPin("Value", Engivix::UI::PinType::Float)->defaultValue = "5.0";
        mapNode->addInputPin("InRangeA", Engivix::UI::PinType::Float)->defaultValue = "0.0";
        mapNode->addInputPin("InRangeB", Engivix::UI::PinType::Float)->defaultValue = "10.0";
        mapNode->addInputPin("OutRangeA", Engivix::UI::PinType::Float)->defaultValue = "0.0";
        mapNode->addInputPin("OutRangeB", Engivix::UI::PinType::Float)->defaultValue = "100.0";
        auto mapOut = mapNode->addOutputPin("Return", Engivix::UI::PinType::Float);
        graph->addNode(mapNode);
        graph->addLink(mapOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVar->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_NEAR(std::get<float>(vm.GetVariable("MapResult", 0.0f)), 50.0f, 0.001f);
    }

    TEST(BlueprintNodeTests, UE5_KismetMath_DirectionVectors) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_fwd", "Set Forward");
        setVar->nodeType = "set_var";
        setVar->variableId = "ForwardVector";
        setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Vector3);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto fwdNode = CreateRef<Engivix::UI::GraphNode>("fwd", "Get Forward Vector");
        fwdNode->nodeType = "math_get_forward_vector";
        fwdNode->isPure = true;
        fwdNode->addInputPin("Rotation", Engivix::UI::PinType::Vector3)->defaultValue = "0, 0, 0";
        auto fwdOut = fwdNode->addOutputPin("Return", Engivix::UI::PinType::Vector3);
        graph->addNode(fwdNode);
        graph->addLink(fwdOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVar->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        glm::vec3 fwd = std::get<glm::vec3>(vm.GetVariable("ForwardVector"));
        EXPECT_NEAR(fwd.x, 0.0f, 0.001f);
        EXPECT_NEAR(fwd.y, 0.0f, 0.001f);
        EXPECT_NEAR(fwd.z, -1.0f, 0.001f);
    }

    TEST(BlueprintNodeTests, UE5_KismetString_Operations) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_str", "Set String");
        setVar->nodeType = "set_var";
        setVar->variableId = "TrimResult";
        setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::String);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto trimNode = CreateRef<Engivix::UI::GraphNode>("trim", "Trim String");
        trimNode->nodeType = "string_trim";
        trimNode->isPure = true;
        trimNode->addInputPin("SourceString", Engivix::UI::PinType::String)->defaultValue = "   EngivixEngine   ";
        auto trimOut = trimNode->addOutputPin("Return", Engivix::UI::PinType::String);
        graph->addNode(trimNode);
        graph->addLink(trimOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVar->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<std::string>(vm.GetVariable("TrimResult")), "EngivixEngine");
    }

    TEST(BlueprintNodeTests, UE5_KismetArray_FindAndReverse) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto bpArr = std::make_shared<BPArray>();
        bpArr->elements = { 10.0f, 20.0f, 30.0f, 40.0f };
        vm.SetVariable("MyArray", bpArr);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_idx", "Set Index");
        setVar->nodeType = "set_var";
        setVar->variableId = "FoundIndex";
        setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setVar->addInputPin("Value", Engivix::UI::PinType::Integer);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar);

        auto getArr = CreateRef<Engivix::UI::GraphNode>("get_arr", "Get Array");
        getArr->nodeType = "get_var";
        getArr->title = "MyArray";
        getArr->isPure = true;
        auto arrOut = getArr->addOutputPin("Value", Engivix::UI::PinType::Array);
        graph->addNode(getArr);

        auto findNode = CreateRef<Engivix::UI::GraphNode>("find", "Array Find");
        findNode->nodeType = "array_find";
        findNode->isPure = true;
        auto arrIn = findNode->addInputPin("Array", Engivix::UI::PinType::Array);
        findNode->addInputPin("Item", Engivix::UI::PinType::Float)->defaultValue = "30.0";
        auto findOut = findNode->addOutputPin("Index", Engivix::UI::PinType::Integer);
        graph->addNode(findNode);
        graph->addLink(arrOut, arrIn);
        graph->addLink(findOut, valPin);

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);
        graph->addLink(eventNode->findOutputPin("Exec"), setVar->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");
        EXPECT_EQ(std::get<int>(vm.GetVariable("FoundIndex")), 2);
    }

    TEST(BlueprintNodeTests, EcsQueryReturnsEntities) {
        auto scene = std::make_shared<Scene>();
        Entity e1 = scene->CreateEntity("E1");
        e1.AddComponent<SpriteRendererComponent>();

        Entity e2 = scene->CreateEntity("E2");
        e2.AddComponent<SpriteRendererComponent>();

        Entity e3 = scene->CreateEntity("E3"); // No SpriteRendererComponent
        (void)e3;

        FiberTestVM vm;
        vm.SetOwnerEntity(e1);

        auto graph = CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        auto evExec = eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);

        auto ecsQueryNode = CreateRef<Engivix::UI::GraphNode>("query", "EcsQuery");
        ecsQueryNode->nodeType = "ecs_query";
        auto qExecIn = ecsQueryNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        ecsQueryNode->addInputPin("Includes", Engivix::UI::PinType::String)->defaultValue = "SpriteRendererComponent";
        ecsQueryNode->addInputPin("Excludes", Engivix::UI::PinType::String)->defaultValue = "";
        ecsQueryNode->addInputPin("Ors", Engivix::UI::PinType::String)->defaultValue = "";
        ecsQueryNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        ecsQueryNode->addOutputPin("Entities", Engivix::UI::PinType::Array);
        graph->addNode(ecsQueryNode);

        graph->addLink(evExec, qExecIn);

        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        auto lastReturns = vm.GetLastReturnValues();
        ASSERT_TRUE(lastReturns.find("query_Entities") != lastReturns.end());
        auto arrVal = lastReturns["query_Entities"];
        ASSERT_TRUE(std::holds_alternative<std::shared_ptr<BPArray>>(arrVal));
        auto bpArr = std::get<std::shared_ptr<BPArray>>(arrVal);
        ASSERT_NE(bpArr, nullptr);
        EXPECT_EQ(bpArr->elements.size(), 2);
        for (const auto& elem : bpArr->elements) {
            EXPECT_TRUE(std::holds_alternative<Entity>(elem));
            Entity ent = std::get<Entity>(elem);
            EXPECT_TRUE(ent.IsValid());
            EXPECT_TRUE(ent.HasComponent<SpriteRendererComponent>());
        }
    }

    TEST(BlueprintNodeTests, BlueprintRoundtripSerializationWithLinks) {
        VFS::Init();
        std::filesystem::path tempDir = "./test_blueprint_roundtrip_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::string bpPath = (tempDir / "TestBP.exbp").string();

        auto blueprint = CreateRef<BlueprintAsset>();
        blueprint->BlueprintName = "TestBP";

        auto uiGraph = CreateRef<Engivix::UI::Graph>();

        auto beginPlayNode = NodeRegistry<BlueprintDomain>::Get().CreateNode("event_begin_play");
        ASSERT_NE(beginPlayNode, nullptr);
        auto printNode = NodeRegistry<BlueprintDomain>::Get().CreateNode("print_string");
        ASSERT_NE(printNode, nullptr);

        uiGraph->addNode(beginPlayNode);
        uiGraph->addNode(printNode);

        auto* beginExecOut = beginPlayNode->findOutputPin("Exec");
        ASSERT_NE(beginExecOut, nullptr);
        auto* printExecIn = printNode->findInputPin("Exec");
        ASSERT_NE(printExecIn, nullptr);

        auto* link = uiGraph->addLink(beginExecOut, printExecIn);
        ASSERT_NE(link, nullptr);
        EXPECT_EQ(uiGraph->getLinks().size(), 1);

        // Serialize EditorData (simulating editor save)
        nlohmann::json editorData;
        nlohmann::json mgJ;
        GraphSerialization::SerializeGraph(mgJ, uiGraph.get());
        editorData["main_graph"] = mgJ;
        blueprint->EditorData = editorData.dump();

        // Compile RuntimeGraph
        blueprint->GeneratedClass = std::make_shared<BlueprintGeneratedClass>();
        blueprint->GeneratedClass->MainGraph = CompileGraph(uiGraph);

        // Serialize to .exbp
        BlueprintSerializer::Serialize(bpPath, blueprint);

        // Deserialize from .exbp
        auto desBlueprint = CreateRef<BlueprintAsset>();
        EXPECT_TRUE(BlueprintSerializer::Deserialize(bpPath, desBlueprint));

        // Verify runtime graph links
        ASSERT_NE(desBlueprint->GeneratedClass, nullptr);
        ASSERT_NE(desBlueprint->GeneratedClass->MainGraph, nullptr);
        auto* desRtBegin = desBlueprint->GeneratedClass->MainGraph->GetNode(beginPlayNode->id);
        ASSERT_NE(desRtBegin, nullptr);
        auto* desRtExecOut = desRtBegin->FindOutputPin("Exec");
        ASSERT_NE(desRtExecOut, nullptr);
        EXPECT_FALSE(desRtExecOut->Links.empty());

        // Verify UI Graph deserialization (simulating editor reload)
        EXPECT_FALSE(desBlueprint->EditorData.empty());
        nlohmann::json desEditorData = nlohmann::json::parse(desBlueprint->EditorData);
        ASSERT_TRUE(desEditorData.contains("main_graph"));

        auto desUiGraph = CreateRef<Engivix::UI::Graph>();
        auto nodeFactory = [](const std::string& type) {
            return NodeRegistry<BlueprintDomain>::Get().CreateNode(type);
        };
        EXPECT_TRUE(GraphSerialization::DeserializeGraph(desEditorData["main_graph"], desUiGraph.get(), nodeFactory));

        EXPECT_EQ(desUiGraph->getLinkCount(), 1);
        auto* desBeginPlay = desUiGraph->findNodeById(beginPlayNode->id);
        ASSERT_NE(desBeginPlay, nullptr);
        auto* desPrint = desUiGraph->findNodeById(printNode->id);
        ASSERT_NE(desPrint, nullptr);

        auto* desExecOut = desBeginPlay->findOutputPin("Exec");
        ASSERT_NE(desExecOut, nullptr);
        EXPECT_TRUE(desExecOut->isConnected());

        auto* desExecIn = desPrint->findInputPin("Exec");
        ASSERT_NE(desExecIn, nullptr);
        EXPECT_TRUE(desExecIn->isConnected());

        const auto& links = desUiGraph->getLinks();
        ASSERT_EQ(links.size(), 1);
        EXPECT_EQ(links[0]->startPin, desExecOut);
        EXPECT_EQ(links[0]->endPin, desExecIn);
    }

    TEST(BlueprintNodeTests, GraphNodePropertiesAndSerialization) {
        auto node = CreateRef<Engivix::UI::GraphNode>("node_var_1", "Health");
        node->nodeType = "get_var";
        node->variableId = "1001";
        node->properties["VarName"] = "Health";

        EXPECT_EQ(node->properties["VarName"], "Health");
        EXPECT_EQ(node->Properties["VarName"], "Health");

        // Copy constructor
        Engivix::UI::GraphNode copyNode(*node);
        EXPECT_EQ(copyNode.properties["VarName"], "Health");
        EXPECT_EQ(copyNode.Properties["VarName"], "Health");

        // Copy assignment
        Engivix::UI::GraphNode assignedNode("id2", "title2");
        assignedNode = copyNode;
        EXPECT_EQ(assignedNode.properties["VarName"], "Health");
        EXPECT_EQ(assignedNode.Properties["VarName"], "Health");

        // Serialization to JSON
        nlohmann::json j = node->toJson();
        ASSERT_TRUE(j.contains("properties"));
        EXPECT_EQ(j["properties"]["VarName"], "Health");

        // Deserialization from JSON
        Engivix::UI::GraphNode desNode("fresh_id", "fresh_title");
        desNode.fromJson(j);
        EXPECT_EQ(desNode.properties["VarName"], "Health");
        EXPECT_EQ(desNode.Properties["VarName"], "Health");
    }

    TEST(BlueprintNodeTests, VariableRefactoringRenameAcrossGraphs) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto bp = CreateRef<BlueprintAsset>();
        BlueprintVariable var;
        var.Id = 1001;
        var.Name = "Health";
        var.Type = BlueprintVariableType::Float;
        var.DefaultValue = "100.0";
        bp->Variables.push_back(var);

        auto state = std::make_shared<BlueprintEditorPanel::State>();
        state->CurrentBlueprint = bp;
        state->BlueprintGraph = CreateRef<Engivix::UI::Graph>();
        state->ConstructionGraph = CreateRef<Engivix::UI::Graph>();
        state->FunctionGraphs["CustomFunc"] = CreateRef<Engivix::UI::Graph>();

        // Node in Main Graph (matched by variableId)
        auto mainGetNode = CreateRef<Engivix::UI::GraphNode>("main_get", "Health");
        mainGetNode->nodeType = "get_var";
        mainGetNode->variableId = "1001";
        mainGetNode->properties["VarName"] = "Health";
        mainGetNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        state->BlueprintGraph->addNode(mainGetNode);

        // Node in Main Graph (matched by variable name in variableId)
        auto mainSetNode = CreateRef<Engivix::UI::GraphNode>("main_set", "Health");
        mainSetNode->nodeType = "set_var";
        mainSetNode->variableId = "Health";
        mainSetNode->properties["VarName"] = "Health";
        mainSetNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        mainSetNode->addInputPin("Value", Engivix::UI::PinType::Float);
        mainSetNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        state->BlueprintGraph->addNode(mainSetNode);

        // Node in Construction Graph (matched by title)
        auto constGetNode = CreateRef<Engivix::UI::GraphNode>("const_get", "Health");
        constGetNode->nodeType = "get_var";
        constGetNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        state->ConstructionGraph->addNode(constGetNode);

        // Node in Function Graph (matched by properties["VarName"])
        auto funcSetNode = CreateRef<Engivix::UI::GraphNode>("func_set", "OldTitle");
        funcSetNode->nodeType = "set_var";
        funcSetNode->properties["VarName"] = "Health";
        funcSetNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        funcSetNode->addInputPin("Value", Engivix::UI::PinType::Float);
        state->FunctionGraphs["CustomFunc"]->addNode(funcSetNode);

        // Perform Rename
        BlueprintEditorPanel::ExecuteRenameVariable(state, "Health", "Shield");

        // Verify Blueprint asset
        EXPECT_EQ(bp->Variables[0].Name, "Shield");

        // Verify Main Graph nodes
        EXPECT_EQ(mainGetNode->title, "Shield");
        EXPECT_EQ(mainGetNode->properties["VarName"], "Shield");
        auto* outPin = mainGetNode->findOutputPin("Value");
        ASSERT_NE(outPin, nullptr);
        EXPECT_EQ(outPin->defaultValue, "Shield");

        EXPECT_EQ(mainSetNode->title, "Shield");
        EXPECT_EQ(mainSetNode->properties["VarName"], "Shield");

        // Verify Construction Graph node
        EXPECT_EQ(constGetNode->title, "Shield");
        EXPECT_EQ(constGetNode->properties["VarName"], "Shield");

        // Verify Function Graph node
        EXPECT_EQ(funcSetNode->title, "Shield");
        EXPECT_EQ(funcSetNode->properties["VarName"], "Shield");

        // Test Undo
        CommandHistory::Undo();

        EXPECT_EQ(bp->Variables[0].Name, "Health");
        EXPECT_EQ(mainGetNode->title, "Health");
        EXPECT_EQ(mainGetNode->properties["VarName"], "Health");
        EXPECT_EQ(mainSetNode->title, "Health");
        EXPECT_EQ(mainSetNode->properties["VarName"], "Health");
        EXPECT_EQ(constGetNode->title, "Health");
        EXPECT_EQ(constGetNode->properties["VarName"], "Health");
        EXPECT_EQ(funcSetNode->title, "Health");
        EXPECT_EQ(funcSetNode->properties["VarName"], "Health");
    }

    TEST(BlueprintNodeTests, VariableRefactoringDeleteCascadeAcrossGraphs) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto bp = CreateRef<BlueprintAsset>();
        BlueprintVariable var;
        var.Id = 2002;
        var.Name = "Mana";
        var.Type = BlueprintVariableType::Float;
        var.DefaultValue = "50.0";
        bp->Variables.push_back(var);

        auto state = std::make_shared<BlueprintEditorPanel::State>();
        state->CurrentBlueprint = bp;
        state->BlueprintGraph = CreateRef<Engivix::UI::Graph>();
        state->ConstructionGraph = CreateRef<Engivix::UI::Graph>();
        state->FunctionGraphs["Heal"] = CreateRef<Engivix::UI::Graph>();

        auto getNode = CreateRef<Engivix::UI::GraphNode>("get_mana", "Mana");
        getNode->nodeType = "get_var";
        getNode->variableId = "2002";
        getNode->properties["VarName"] = "Mana";
        state->BlueprintGraph->addNode(getNode);

        auto funcNode = CreateRef<Engivix::UI::GraphNode>("func_mana", "Mana");
        funcNode->nodeType = "set_var";
        funcNode->properties["VarName"] = "Mana";
        state->FunctionGraphs["Heal"]->addNode(funcNode);

        EXPECT_EQ(state->BlueprintGraph->getNodeCount(), 1);
        EXPECT_EQ(state->FunctionGraphs["Heal"]->getNodeCount(), 1);

        // Execute Delete
        BlueprintEditorPanel::ExecuteDeleteVariable(state, var);

        EXPECT_TRUE(bp->Variables.empty());
        EXPECT_EQ(state->BlueprintGraph->getNodeCount(), 0);
        EXPECT_EQ(state->FunctionGraphs["Heal"]->getNodeCount(), 0);

        // Execute Undo
        CommandHistory::Undo();

        EXPECT_EQ(bp->Variables.size(), 1);
        EXPECT_EQ(bp->Variables[0].Name, "Mana");
        EXPECT_EQ(state->BlueprintGraph->getNodeCount(), 1);
        EXPECT_EQ(state->FunctionGraphs["Heal"]->getNodeCount(), 1);
    }

    TEST(BlueprintNodeTests, AutoArrangeNodesLayoutAndUndo) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto graph = CreateRef<Engivix::UI::Graph>();
        auto panel = CreateRef<Engivix::UI::SGraphPanel>();
        panel->setGraph(graph);

        // Create 3 execution nodes deliberately scrambled in positions
        auto beginPlay = NodeRegistry<BlueprintDomain>::Get().CreateNode("event_begin_play");
        ASSERT_NE(beginPlay, nullptr);
        beginPlay->position = glm::vec2(600.0f, 300.0f);

        auto printNode = NodeRegistry<BlueprintDomain>::Get().CreateNode("print_string");
        ASSERT_NE(printNode, nullptr);
        printNode->position = glm::vec2(100.0f, 100.0f);

        auto setLocation = NodeRegistry<BlueprintDomain>::Get().CreateNode("entity_set_location");
        ASSERT_NE(setLocation, nullptr);
        setLocation->position = glm::vec2(200.0f, 500.0f);

        graph->addNode(beginPlay);
        graph->addNode(printNode);
        graph->addNode(setLocation);

        // beginPlay (Exec) -> printNode (Exec) -> setLocation (Exec)
        auto* bpExec = beginPlay->findOutputPin("Exec");
        auto* printIn = printNode->findInputPin("Exec");
        auto* printOut = printNode->findOutputPin("Exec");
        auto* setIn = setLocation->findInputPin("Exec");

        ASSERT_NE(bpExec, nullptr);
        ASSERT_NE(printIn, nullptr);
        ASSERT_NE(printOut, nullptr);
        ASSERT_NE(setIn, nullptr);

        graph->addLink(bpExec, printIn);
        graph->addLink(printOut, setIn);

        panel->syncNodeWidgets();

        // Initially, positions are scrambled
        EXPECT_GT(beginPlay->position.x, printNode->position.x);

        // Run autoArrangeNodes
        panel->autoArrangeNodes();

        // In DAG layout: beginPlay (layer 0) < printNode (layer 1) < setLocation (layer 2)
        EXPECT_LT(beginPlay->position.x, printNode->position.x);
        EXPECT_LT(printNode->position.x, setLocation->position.x);

        // Undo should restore original positions
        CommandHistory::Undo();

        EXPECT_FLOAT_EQ(beginPlay->position.x, 600.0f);
        EXPECT_FLOAT_EQ(beginPlay->position.y, 300.0f);
        EXPECT_FLOAT_EQ(printNode->position.x, 100.0f);
        EXPECT_FLOAT_EQ(printNode->position.y, 100.0f);
        EXPECT_FLOAT_EQ(setLocation->position.x, 200.0f);
        EXPECT_FLOAT_EQ(setLocation->position.y, 500.0f);
    }

    TEST(BlueprintNodeTests, SmartAutoCastTypesAndExecution) {
        using PT = Engivix::UI::PinType;

        // 1. Verify Auto-Cast Node Mappings
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Float, PT::Integer), "cast_to_int");
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Integer, PT::Float), "cast_to_float");
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Float, PT::String), "cast_to_string");
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Integer, PT::Boolean), "cast_to_bool");
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Object, PT::Vector3), "entity_get_location");
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Vector3, PT::Vector2), "vector3_to_vector2");
        EXPECT_EQ(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Vector2, PT::Vector3), "vector2_to_vector3");

        // Same type or wildcards should return empty (direct connect)
        EXPECT_TRUE(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Float, PT::Float).empty());
        EXPECT_TRUE(Engivix::UI::GraphPin::getAutoCastNodeType(PT::Wildcard, PT::Integer).empty());

        // 2. VM Execution of cast_to_bool
        {
            FiberTestVM vm;
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto beginPlay = NodeRegistry<BlueprintDomain>::Get().CreateNode("event_begin_play");
            auto castBool = NodeRegistry<BlueprintDomain>::Get().CreateNode("cast_to_bool");
            ASSERT_NE(castBool, nullptr);
            castBool->findInputPin("Value")->defaultValue = "1";

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_bool", "Set Result");
            setVar->nodeType = "set_var";
            setVar->variableId = "BoolResult";
            setVar->addInputPin("Exec", PT::Execution);
            setVar->addInputPin("Value", PT::Boolean);

            graph->addNode(beginPlay);
            graph->addNode(castBool);
            graph->addNode(setVar);

            graph->addLink(beginPlay->findOutputPin("Exec"), setVar->findInputPin("Exec"));
            graph->addLink(castBool->findOutputPin("Return"), setVar->findInputPin("Value"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            EXPECT_EQ(std::get<bool>(vm.GetVariable("BoolResult")), true);
        }

        // 3. VM Execution of vector3_to_vector2
        {
            FiberTestVM vm;
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto beginPlay = NodeRegistry<BlueprintDomain>::Get().CreateNode("event_begin_play");

            auto makeV3 = NodeRegistry<BlueprintDomain>::Get().CreateNode("make_vector");
            makeV3->findInputPin("X")->defaultValue = "4.0";
            makeV3->findInputPin("Y")->defaultValue = "9.0";
            makeV3->findInputPin("Z")->defaultValue = "15.0";

            auto castVec2 = NodeRegistry<BlueprintDomain>::Get().CreateNode("vector3_to_vector2");
            ASSERT_NE(castVec2, nullptr);

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_v2", "Set Result");
            setVar->nodeType = "set_var";
            setVar->variableId = "Vec2Result";
            setVar->addInputPin("Exec", PT::Execution);
            setVar->addInputPin("Value", PT::Vector2);

            graph->addNode(beginPlay);
            graph->addNode(makeV3);
            graph->addNode(castVec2);
            graph->addNode(setVar);

            graph->addLink(beginPlay->findOutputPin("Exec"), setVar->findInputPin("Exec"));
            graph->addLink(makeV3->findOutputPin("Result"), castVec2->findInputPin("Vector"));
            graph->addLink(castVec2->findOutputPin("Result"), setVar->findInputPin("Value"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            auto val = vm.GetVariable("Vec2Result");
            EXPECT_TRUE(std::holds_alternative<glm::vec2>(val));
            glm::vec2 res = std::get<glm::vec2>(val);
            EXPECT_FLOAT_EQ(res.x, 4.0f);
            EXPECT_FLOAT_EQ(res.y, 9.0f);
        }

        // 4. VM Execution of vector2_to_vector3
        {
            FiberTestVM vm;
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto beginPlay = NodeRegistry<BlueprintDomain>::Get().CreateNode("event_begin_play");

            auto makeV3 = NodeRegistry<BlueprintDomain>::Get().CreateNode("make_vector");
            makeV3->findInputPin("X")->defaultValue = "12.0";
            makeV3->findInputPin("Y")->defaultValue = "24.0";
            makeV3->findInputPin("Z")->defaultValue = "0.0";

            auto castVec2 = NodeRegistry<BlueprintDomain>::Get().CreateNode("vector3_to_vector2");

            auto castVec3 = NodeRegistry<BlueprintDomain>::Get().CreateNode("vector2_to_vector3");
            ASSERT_NE(castVec3, nullptr);
            castVec3->findInputPin("Z")->defaultValue = "7.5";

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_v3", "Set Result");
            setVar->nodeType = "set_var";
            setVar->variableId = "Vec3Result";
            setVar->addInputPin("Exec", PT::Execution);
            setVar->addInputPin("Value", PT::Vector3);

            graph->addNode(beginPlay);
            graph->addNode(makeV3);
            graph->addNode(castVec2);
            graph->addNode(castVec3);
            graph->addNode(setVar);

            graph->addLink(beginPlay->findOutputPin("Exec"), setVar->findInputPin("Exec"));
            graph->addLink(makeV3->findOutputPin("Result"), castVec2->findInputPin("Vector"));
            graph->addLink(castVec2->findOutputPin("Result"), castVec3->findInputPin("Vector"));
            graph->addLink(castVec3->findOutputPin("Result"), setVar->findInputPin("Value"));

            vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");
            auto val = vm.GetVariable("Vec3Result");
            EXPECT_TRUE(std::holds_alternative<glm::vec3>(val));
            glm::vec3 res = std::get<glm::vec3>(val);
            EXPECT_FLOAT_EQ(res.x, 12.0f);
            EXPECT_FLOAT_EQ(res.y, 24.0f);
            EXPECT_FLOAT_EQ(res.z, 7.5f);
        }
    }

    TEST(BlueprintNodeTests, ContextSensitiveWireDropFiltering) {
        using PT = Engivix::UI::PinType;
        const auto& allDefs = NodeRegistry<BlueprintDomain>::Get().GetDefinitions();

        // 1. Output Exec wire filter: should only match nodes having an Input Exec pin
        std::vector<std::string> execCompatible;
        for (const auto& def : allDefs) {
            bool hasExecInput = false;
            for (const auto& p : def.Pins) {
                if (p.IsInput && p.Type == PT::Execution) {
                    hasExecInput = true;
                    break;
                }
            }
            if (hasExecInput) execCompatible.push_back(def.TypeName);
        }

        EXPECT_FALSE(execCompatible.empty());
        EXPECT_NE(std::find(execCompatible.begin(), execCompatible.end(), "print_string"), execCompatible.end());
        EXPECT_NE(std::find(execCompatible.begin(), execCompatible.end(), "branch"), execCompatible.end());
        EXPECT_NE(std::find(execCompatible.begin(), execCompatible.end(), "sequence"), execCompatible.end());
        EXPECT_EQ(std::find(execCompatible.begin(), execCompatible.end(), "math_add"), execCompatible.end());
        EXPECT_EQ(std::find(execCompatible.begin(), execCompatible.end(), "vector_length"), execCompatible.end());

        // 2. Output Vector3 wire filter: should match vector operations and auto-castable nodes
        std::vector<std::string> vec3Compatible;
        for (const auto& def : allDefs) {
            bool isComp = false;
            for (const auto& p : def.Pins) {
                if (p.IsInput && p.Type != PT::Execution) {
                    if (Engivix::UI::GraphPin::areTypesCompatible(PT::Vector3, p.Type) || 
                        p.Type == PT::Wildcard || 
                        Engivix::UI::GraphPin::canAutoCast(PT::Vector3, p.Type)) {
                        isComp = true;
                        break;
                    }
                }
            }
            if (isComp) vec3Compatible.push_back(def.TypeName);
        }

        EXPECT_FALSE(vec3Compatible.empty());
        EXPECT_NE(std::find(vec3Compatible.begin(), vec3Compatible.end(), "break_vector"), vec3Compatible.end());
        EXPECT_NE(std::find(vec3Compatible.begin(), vec3Compatible.end(), "vector_length"), vec3Compatible.end());
        EXPECT_NE(std::find(vec3Compatible.begin(), vec3Compatible.end(), "vector3_to_vector2"), vec3Compatible.end());
        EXPECT_NE(std::find(vec3Compatible.begin(), vec3Compatible.end(), "entity_set_location"), vec3Compatible.end());
    }

    TEST(BlueprintNodeTests, ForLoop_IndexOutputPinEvaluatedInLoopBody) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Event BeginPlay
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        auto beginExec = eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);

        // ForLoop: FirstIndex = 1, LastIndex = 4
        auto forLoop = CreateRef<Engivix::UI::GraphNode>("loop1", "For Loop");
        forLoop->nodeType = "for_loop";
        auto loopExecIn = forLoop->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto firstPin = forLoop->addInputPin("FirstIndex", Engivix::UI::PinType::Integer);
        firstPin->defaultValue = "1";
        auto lastPin = forLoop->addInputPin("LastIndex", Engivix::UI::PinType::Integer);
        lastPin->defaultValue = "4";
        auto loopBodyPin = forLoop->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        auto loopIndexPin = forLoop->addOutputPin("Index", Engivix::UI::PinType::Integer);
        forLoop->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(forLoop);

        // Inside LoopBody: Sum = Sum + ForLoop.Index
        auto getSum = CreateRef<Engivix::UI::GraphNode>("get_sum", "Get Sum");
        getSum->nodeType = "get_var";
        getSum->isPure = true;
        getSum->variableId = "Sum";
        auto sumValOut = getSum->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(getSum);

        auto addNode = CreateRef<Engivix::UI::GraphNode>("add_index", "Add");
        addNode->nodeType = "math_add";
        addNode->isPure = true;
        auto addPinA = addNode->addInputPin("A", Engivix::UI::PinType::Integer);
        auto addPinB = addNode->addInputPin("B", Engivix::UI::PinType::Integer);
        auto addResult = addNode->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(addNode);

        auto setSum = CreateRef<Engivix::UI::GraphNode>("set_sum", "Set Sum");
        setSum->nodeType = "set_var";
        setSum->variableId = "Sum";
        setSum->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setValIn = setSum->addInputPin("Value", Engivix::UI::PinType::Integer);
        setSum->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setSum);

        // Also track the last evaluated index directly
        auto setLastIndex = CreateRef<Engivix::UI::GraphNode>("set_last_idx", "Set Last Index");
        setLastIndex->nodeType = "set_var";
        setLastIndex->variableId = "LastIndex";
        setLastIndex->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setLastValIn = setLastIndex->addInputPin("Value", Engivix::UI::PinType::Integer);
        setLastIndex->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setLastIndex);

        // Connections
        graph->addLink(beginExec, loopExecIn);
        graph->addLink(loopBodyPin, setSum->findInputPin("Exec"));
        graph->addLink(setSum->findOutputPin("Exec"), setLastIndex->findInputPin("Exec"));

        graph->addLink(sumValOut, addPinA);
        graph->addLink(loopIndexPin, addPinB);
        graph->addLink(addResult, setValIn);
        graph->addLink(loopIndexPin, setLastValIn);

        vm.SetVariable("Sum", 0);
        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // Sum should be 1 + 2 + 3 + 4 = 10 (not 0!)
        EXPECT_EQ(std::get<int>(vm.GetVariable("Sum")), 10);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LastIndex")), 4);
    }

    TEST(BlueprintNodeTests, ForLoopWithBreak_IndexOutputPinEvaluatedInLoopBody) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        auto beginExec = eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);

        auto forLoop = CreateRef<Engivix::UI::GraphNode>("loop_break", "For Loop With Break");
        forLoop->nodeType = "for_loop_with_break";
        auto loopExecIn = forLoop->addInputPin("Exec", Engivix::UI::PinType::Execution);
        forLoop->addInputPin("Break", Engivix::UI::PinType::Execution);
        forLoop->addInputPin("FirstIndex", Engivix::UI::PinType::Integer)->defaultValue = "10";
        forLoop->addInputPin("LastIndex", Engivix::UI::PinType::Integer)->defaultValue = "20";
        auto loopBodyPin = forLoop->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        auto loopIndexPin = forLoop->addOutputPin("Index", Engivix::UI::PinType::Integer);
        forLoop->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(forLoop);

        auto setLastIndex = CreateRef<Engivix::UI::GraphNode>("set_idx", "Set Last Index");
        setLastIndex->nodeType = "set_var";
        setLastIndex->variableId = "ObservedIndex";
        setLastIndex->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setValIn = setLastIndex->addInputPin("Value", Engivix::UI::PinType::Integer);
        setLastIndex->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setLastIndex);

        graph->addLink(beginExec, loopExecIn);
        graph->addLink(loopBodyPin, setLastIndex->findInputPin("Exec"));
        graph->addLink(loopIndexPin, setValIn);

        vm.SetVariable("ObservedIndex", -1);
        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // The observed index in the last iteration (20) must be 20, not 0!
        EXPECT_EQ(std::get<int>(vm.GetVariable("ObservedIndex")), 20);
    }

    TEST(BlueprintNodeTests, ForLoop_NestedLoopsIndependentIndex) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        auto beginExec = eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(eventNode);

        // Outer ForLoop: 1 to 2
        auto outerLoop = CreateRef<Engivix::UI::GraphNode>("outer_loop", "Outer For Loop");
        outerLoop->nodeType = "for_loop";
        outerLoop->addInputPin("Exec", Engivix::UI::PinType::Execution);
        outerLoop->addInputPin("FirstIndex", Engivix::UI::PinType::Integer)->defaultValue = "1";
        outerLoop->addInputPin("LastIndex", Engivix::UI::PinType::Integer)->defaultValue = "2";
        outerLoop->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        auto outerIndexPin = outerLoop->addOutputPin("Index", Engivix::UI::PinType::Integer);
        outerLoop->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(outerLoop);

        // Inner ForLoop: 10 to 11
        auto innerLoop = CreateRef<Engivix::UI::GraphNode>("inner_loop", "Inner For Loop");
        innerLoop->nodeType = "for_loop";
        innerLoop->addInputPin("Exec", Engivix::UI::PinType::Execution);
        innerLoop->addInputPin("FirstIndex", Engivix::UI::PinType::Integer)->defaultValue = "10";
        innerLoop->addInputPin("LastIndex", Engivix::UI::PinType::Integer)->defaultValue = "11";
        innerLoop->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        auto innerIndexPin = innerLoop->addOutputPin("Index", Engivix::UI::PinType::Integer);
        innerLoop->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(innerLoop);

        // Add Outer.Index + Inner.Index
        auto addIndices = CreateRef<Engivix::UI::GraphNode>("add_indices", "Add Indices");
        addIndices->nodeType = "math_add";
        addIndices->isPure = true;
        auto addInA = addIndices->addInputPin("A", Engivix::UI::PinType::Integer);
        auto addInB = addIndices->addInputPin("B", Engivix::UI::PinType::Integer);
        auto addOut = addIndices->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(addIndices);

        // Sum = Sum + (Outer.Index + Inner.Index)
        auto getSum = CreateRef<Engivix::UI::GraphNode>("get_sum2", "Get Sum");
        getSum->nodeType = "get_var";
        getSum->isPure = true;
        getSum->variableId = "NestedSum";
        auto sumOut = getSum->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(getSum);

        auto addTotal = CreateRef<Engivix::UI::GraphNode>("add_total", "Add Total");
        addTotal->nodeType = "math_add";
        addTotal->isPure = true;
        auto totalInA = addTotal->addInputPin("A", Engivix::UI::PinType::Integer);
        auto totalInB = addTotal->addInputPin("B", Engivix::UI::PinType::Integer);
        auto totalOut = addTotal->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(addTotal);

        auto setSum = CreateRef<Engivix::UI::GraphNode>("set_nested_sum", "Set Nested Sum");
        setSum->nodeType = "set_var";
        setSum->variableId = "NestedSum";
        setSum->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setVal = setSum->addInputPin("Value", Engivix::UI::PinType::Integer);
        setSum->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setSum);

        // Connections
        graph->addLink(beginExec, outerLoop->findInputPin("Exec"));
        graph->addLink(outerLoop->findOutputPin("LoopBody"), innerLoop->findInputPin("Exec"));
        graph->addLink(innerLoop->findOutputPin("LoopBody"), setSum->findInputPin("Exec"));

        graph->addLink(outerIndexPin, addInA);
        graph->addLink(innerIndexPin, addInB);

        graph->addLink(sumOut, totalInA);
        graph->addLink(addOut, totalInB);
        graph->addLink(totalOut, setVal);

        vm.SetVariable("NestedSum", 0);
        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // (1 + 10) + (1 + 11) + (2 + 10) + (2 + 11) = 11 + 12 + 12 + 13 = 48!
        EXPECT_EQ(std::get<int>(vm.GetVariable("NestedSum")), 48);
    }

    TEST(BlueprintNodeTests, SetTimerByEvent_CustomEventDelegateConnection) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Custom Event node: title is the event name ("OnTimerTick")
        auto customEv = CreateRef<Engivix::UI::GraphNode>("custom_ev1", "OnTimerTick");
        customEv->nodeType = "custom_event";
        auto evExecOut = customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto evDelegateOut = customEv->addOutputPin("Delegate", Engivix::UI::PinType::Delegate);
        graph->addNode(customEv);

        // When Custom Event fires, it sets variable "TimerTriggered" to 1
        auto setTriggered = CreateRef<Engivix::UI::GraphNode>("set_triggered", "Set Variable");
        setTriggered->nodeType = "set_var";
        setTriggered->variableId = "TimerTriggered";
        setTriggered->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setTriggered->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "1";
        setTriggered->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setTriggered);

        // Event Begin Play
        auto beginNode = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        beginNode->nodeType = "event_begin_play";
        auto beginExec = beginNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(beginNode);

        // Set Timer by Event node
        auto timerNode = CreateRef<Engivix::UI::GraphNode>("timer1", "Set Timer by Event");
        timerNode->nodeType = "timer_set";
        timerNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto timeIn = timerNode->addInputPin("Time", Engivix::UI::PinType::Float);
        timeIn->defaultValue = "0.05";
        auto loopIn = timerNode->addInputPin("Looping", Engivix::UI::PinType::Boolean);
        loopIn->defaultValue = "false";
        auto eventIn = timerNode->addInputPin("Event", Engivix::UI::PinType::Delegate);
        timerNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        timerNode->addOutputPin("Handle", Engivix::UI::PinType::Integer);
        graph->addNode(timerNode);

        // Links
        graph->addLink(beginExec, timerNode->findInputPin("Exec"));
        graph->addLink(evDelegateOut, eventIn);
        graph->addLink(evExecOut, setTriggered->findInputPin("Exec"));

        vm.SetVariable("TimerTriggered", 0);
        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        EXPECT_EQ(std::get<int>(vm.GetVariable("TimerTriggered")), 0);

        // Tick by 0.02s (< 0.05s)
        vm.Tick(0.02f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("TimerTriggered")), 0);

        // Tick by 0.04s (total 0.06s > 0.05s) -> should trigger!
        vm.Tick(0.04f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("TimerTriggered")), 1);
    }

    TEST(BlueprintNodeTests, BindEvent_EventDispatcherBroadcast) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Custom Event node: title is "OnDispatched"
        auto customEv = CreateRef<Engivix::UI::GraphNode>("custom_ev2", "OnDispatched");
        customEv->nodeType = "custom_event";
        auto evExecOut = customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto evDelegateOut = customEv->addOutputPin("Delegate", Engivix::UI::PinType::Delegate);
        graph->addNode(customEv);

        // When Custom Event fires, it sets "DispatchedCount" to 100
        auto setCount = CreateRef<Engivix::UI::GraphNode>("set_count", "Set Variable");
        setCount->nodeType = "set_var";
        setCount->variableId = "DispatchedCount";
        setCount->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setCount->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "100";
        setCount->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setCount);

        // Event Begin Play
        auto beginNode = CreateRef<Engivix::UI::GraphNode>("begin2", "Begin Play");
        beginNode->nodeType = "event_begin_play";
        auto beginExec = beginNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(beginNode);

        // Bind Event node
        auto bindNode = CreateRef<Engivix::UI::GraphNode>("bind1", "Bind Event");
        bindNode->nodeType = "bind_event";
        bindNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto nameIn = bindNode->addInputPin("EventName", Engivix::UI::PinType::String);
        nameIn->defaultValue = "PlayerJumped";
        auto eventIn = bindNode->addInputPin("Event", Engivix::UI::PinType::Delegate);
        auto bindExecOut = bindNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(bindNode);

        // Call Event Dispatcher node
        auto callDispNode = CreateRef<Engivix::UI::GraphNode>("call_disp1", "Call Event Dispatcher");
        callDispNode->nodeType = "call_event_dispatcher";
        callDispNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto dispNameIn = callDispNode->addInputPin("EventName", Engivix::UI::PinType::String);
        dispNameIn->defaultValue = "PlayerJumped";
        callDispNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(callDispNode);

        // Links
        graph->addLink(beginExec, bindNode->findInputPin("Exec"));
        graph->addLink(bindExecOut, callDispNode->findInputPin("Exec"));
        graph->addLink(evDelegateOut, eventIn);
        graph->addLink(evExecOut, setCount->findInputPin("Exec"));

        vm.SetVariable("DispatchedCount", 0);
        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        // Should have fired synchronously or directly during dispatch
        EXPECT_EQ(std::get<int>(vm.GetVariable("DispatchedCount")), 100);
    }

    TEST(BlueprintNodeTests, CreateEvent_PureNodeDelegateCreation) {
        FiberTestVM vm;
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Custom Event node: title is "TargetAction"
        auto customEv = CreateRef<Engivix::UI::GraphNode>("custom_ev3", "TargetAction");
        customEv->nodeType = "custom_event";
        auto evExecOut = customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        customEv->addOutputPin("Delegate", Engivix::UI::PinType::Delegate);
        graph->addNode(customEv);

        auto setTargetVal = CreateRef<Engivix::UI::GraphNode>("set_target_val", "Set Variable");
        setTargetVal->nodeType = "set_var";
        setTargetVal->variableId = "TargetVal";
        setTargetVal->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setTargetVal->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "777";
        setTargetVal->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setTargetVal);

        // Create Event Pure Node
        auto createEvNode = CreateRef<Engivix::UI::GraphNode>("create_ev_node", "Create Event");
        createEvNode->nodeType = "create_event";
        createEvNode->isPure = true;
        auto evNameIn = createEvNode->addInputPin("EventName", Engivix::UI::PinType::String);
        evNameIn->defaultValue = "TargetAction";
        auto createdDelegateOut = createEvNode->addOutputPin("Event", Engivix::UI::PinType::Delegate);
        graph->addNode(createEvNode);

        // Begin Play -> Bind Event -> Call Dispatcher
        auto beginNode = CreateRef<Engivix::UI::GraphNode>("begin3", "Begin Play");
        beginNode->nodeType = "event_begin_play";
        auto beginExec = beginNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(beginNode);

        auto bindNode = CreateRef<Engivix::UI::GraphNode>("bind2", "Bind Event");
        bindNode->nodeType = "bind_event";
        bindNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto nameIn = bindNode->addInputPin("EventName", Engivix::UI::PinType::String);
        nameIn->defaultValue = "FireSignal";
        auto eventIn = bindNode->addInputPin("Event", Engivix::UI::PinType::Delegate);
        auto bindExecOut = bindNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(bindNode);

        auto callDisp = CreateRef<Engivix::UI::GraphNode>("call_disp2", "Call Event Dispatcher");
        callDisp->nodeType = "call_event_dispatcher";
        callDisp->addInputPin("Exec", Engivix::UI::PinType::Execution);
        callDisp->addInputPin("EventName", Engivix::UI::PinType::String)->defaultValue = "FireSignal";
        callDisp->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(callDisp);

        // Links
        graph->addLink(beginExec, bindNode->findInputPin("Exec"));
        graph->addLink(bindExecOut, callDisp->findInputPin("Exec"));
        graph->addLink(createdDelegateOut, eventIn); // Create Event -> Bind Event
        graph->addLink(evExecOut, setTargetVal->findInputPin("Exec"));

        vm.SetVariable("TargetVal", 0);
        auto rtGraph = CompileGraph(graph);
        vm.ExecuteEvent(rtGraph, "event_begin_play");

        EXPECT_EQ(std::get<int>(vm.GetVariable("TargetVal")), 777);
    }

    TEST(BlueprintNodeTests, CrossEntity_EventDispatcherBroadcast_SceneWide) {
        FiberTestVM::ClearSharedDispatchers();

        // Fiber 1 represents Entity 1
        auto vm1 = std::make_shared<FiberTestVM>();
        auto graph1 = Engivix::CreateRef<Engivix::UI::Graph>();

        // Custom Event in graph 1: "OnGlobalAlarm" -> Sets "AlarmCount" to 42
        auto customEv = CreateRef<Engivix::UI::GraphNode>("alarm_ev", "OnGlobalAlarm");
        customEv->nodeType = "custom_event";
        auto evExecOut = customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto evDelegateOut = customEv->addOutputPin("Delegate", Engivix::UI::PinType::Delegate);
        graph1->addNode(customEv);

        auto setAlarm = CreateRef<Engivix::UI::GraphNode>("set_alarm", "Set Variable");
        setAlarm->nodeType = "set_var";
        setAlarm->variableId = "AlarmCount";
        setAlarm->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setAlarm->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "42";
        setAlarm->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph1->addNode(setAlarm);

        auto beginNode1 = CreateRef<Engivix::UI::GraphNode>("begin_e1", "Begin Play");
        beginNode1->nodeType = "event_begin_play";
        auto beginExec1 = beginNode1->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph1->addNode(beginNode1);

        auto bindNode1 = CreateRef<Engivix::UI::GraphNode>("bind_e1", "Bind Event");
        bindNode1->nodeType = "bind_event";
        bindNode1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        bindNode1->addInputPin("EventName", Engivix::UI::PinType::String)->defaultValue = "GlobalAlarmTriggered";
        auto eventIn1 = bindNode1->addInputPin("Event", Engivix::UI::PinType::Delegate);
        bindNode1->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph1->addNode(bindNode1);

        graph1->addLink(beginExec1, bindNode1->findInputPin("Exec"));
        graph1->addLink(evDelegateOut, eventIn1);
        graph1->addLink(evExecOut, setAlarm->findInputPin("Exec"));

        auto rtGraph1 = CompileGraph(graph1);
        vm1->SetVariable("AlarmCount", 0);
        // Entity 1 executes begin play and binds to GlobalAlarmTriggered
        vm1->ExecuteEvent(rtGraph1, "event_begin_play");
        EXPECT_EQ(std::get<int>(vm1->GetVariable("AlarmCount")), 0);

        // Fiber 2 represents Entity 2 (completely separate context!)
        auto vm2 = std::make_shared<FiberTestVM>();
        auto graph2 = Engivix::CreateRef<Engivix::UI::Graph>();

        auto beginNode2 = CreateRef<Engivix::UI::GraphNode>("begin_e2", "Begin Play");
        beginNode2->nodeType = "event_begin_play";
        auto beginExec2 = beginNode2->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph2->addNode(beginNode2);

        auto callDispNode2 = CreateRef<Engivix::UI::GraphNode>("call_disp_e2", "Call Event Dispatcher");
        callDispNode2->nodeType = "call_event_dispatcher";
        callDispNode2->addInputPin("Exec", Engivix::UI::PinType::Execution);
        callDispNode2->addInputPin("EventName", Engivix::UI::PinType::String)->defaultValue = "GlobalAlarmTriggered";
        callDispNode2->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph2->addNode(callDispNode2);

        graph2->addLink(beginExec2, callDispNode2->findInputPin("Exec"));

        auto rtGraph2 = CompileGraph(graph2);
        // Entity 2 broadcasts the event
        vm2->ExecuteEvent(rtGraph2, "event_begin_play");

        // Entity 1's custom event must have executed!
        EXPECT_EQ(std::get<int>(vm1->GetVariable("AlarmCount")), 42);

        FiberTestVM::ClearSharedDispatchers();
    }

    TEST(BlueprintNodeTests, CrossEntity_EventDispatcherBroadcast_Targeted) {
        FiberTestVM::ClearSharedDispatchers();

        // Create a real Scene with two entities
        auto scene = std::make_shared<Scene>();
        Entity entity1 = scene->CreateEntity("Entity1");
        Entity entity2 = scene->CreateEntity("Entity2");

        auto& bc1 = entity1.AddComponent<BlueprintComponent>();
        auto& bc2 = entity2.AddComponent<BlueprintComponent>();

        auto vm1 = std::make_shared<FiberTestVM>();
        auto vm2 = std::make_shared<FiberTestVM>();
        vm1->SetOwnerEntity(entity1);
        vm2->SetOwnerEntity(entity2);

        // Graph 1: In Entity 1, define Custom Event "OnBossDamaged" -> sets "PlayerScore" to 999
        auto graph1 = Engivix::CreateRef<Engivix::UI::Graph>();
        auto customEv = CreateRef<Engivix::UI::GraphNode>("boss_ev", "OnBossDamaged");
        customEv->nodeType = "custom_event";
        auto evExecOut = customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto evDelegateOut = customEv->addOutputPin("Delegate", Engivix::UI::PinType::Delegate);
        graph1->addNode(customEv);

        auto setScore = CreateRef<Engivix::UI::GraphNode>("set_score", "Set Variable");
        setScore->nodeType = "set_var";
        setScore->variableId = "PlayerScore";
        setScore->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setScore->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "999";
        setScore->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph1->addNode(setScore);

        graph1->addLink(evExecOut, setScore->findInputPin("Exec"));
        auto rtGraph1 = CompileGraph(graph1);
        vm1->SetVariable("PlayerScore", 0);
        vm1->EnsureIR(rtGraph1);
        bc1.RuntimeInstance = &vm1->Ctx;

        // Graph 2: In Entity 2 (Boss), Call Event Dispatcher "OnTakeDamage"
        auto graph2 = Engivix::CreateRef<Engivix::UI::Graph>();
        auto callDisp = CreateRef<Engivix::UI::GraphNode>("call_take_damage", "Call Event Dispatcher");
        callDisp->nodeType = "call_event_dispatcher";
        callDisp->addInputPin("Exec", Engivix::UI::PinType::Execution);
        callDisp->addInputPin("EventName", Engivix::UI::PinType::String)->defaultValue = "OnTakeDamage";
        callDisp->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph2->addNode(callDisp);

        auto rtGraph2 = CompileGraph(graph2);
        vm2->EnsureIR(rtGraph2);
        bc2.RuntimeInstance = &vm2->Ctx;

        // Targeted Bind: vm1 explicitly binds to Entity2's "OnTakeDamage" dispatcher!
        BPDelegate del(entity1, "OnBossDamaged", vm1->Ctx.FiberId);
        vm2->BindEvent("OnTakeDamage", del);

        // Entity 2 calls dispatcher
        vm2->BroadcastEvent("OnTakeDamage");

        // Entity 1 received and processed it
        EXPECT_EQ(std::get<int>(vm1->GetVariable("PlayerScore")), 999);

        // Now test unbinding
        vm1->SetVariable("PlayerScore", 0);
        vm2->UnbindEvent("OnTakeDamage", del);
        vm2->BroadcastEvent("OnTakeDamage");

        // Should NOT fire again
        EXPECT_EQ(std::get<int>(vm1->GetVariable("PlayerScore")), 0);

        FiberTestVM::ClearSharedDispatchers();
    }

    TEST(BlueprintNodeTests, Delegate_UAF_PreventedWhenVMIsDestroyed) {
        auto scene = std::make_shared<Scene>();
        Entity entityHost = scene->CreateEntity("HostEntity");
        Entity entityTarget = scene->CreateEntity("TargetEntity");

        auto vmHost = std::make_shared<FiberTestVM>();
        vmHost->SetOwnerEntity(entityHost);

        // Bind event pointing to a temporary Fiber context that will be destroyed
        uint64_t destroyedFiberId = 0;
        {
            auto vmTemp = std::make_shared<FiberTestVM>();
            vmTemp->SetOwnerEntity(entityTarget);
            auto emptyRt = std::make_shared<RuntimeGraph>();
            vmTemp->EnsureIR(emptyRt);
            destroyedFiberId = vmTemp->Ctx.FiberId;
            BPDelegate del(entityTarget, "OnTempEvent", destroyedFiberId);
            vmHost->BindEvent("TestDispatcher", del);
            // vmTemp is destroyed when exiting this block (unregisters FiberId & Entity)
        }

        ExecutionContext* lookupCtx = nullptr;
        const CompiledBlueprintIR* lookupIr = nullptr;
        EXPECT_FALSE(BlueprintFiberVM::GetContextForFiberId(destroyedFiberId, lookupCtx, lookupIr));

        // Broadcasting dispatcher should safely skip the expired fiber delegate without crash or UAF!
        EXPECT_NO_THROW({
            vmHost->BroadcastEvent("TestDispatcher");
        });

        // Also test timer execution safely completes when target fiber is destroyed
        EXPECT_NO_THROW({
            vmHost->Tick(0.1f);
        });

        FiberTestVM::ClearSharedDispatchers();
    }

    TEST(BlueprintNodeTests, FunctionCall_ParametersPropagateToFunctionEntryOutputPins) {
        FiberTestVM vm;

        // 1. Create Function Graph: "AddNumbers"
        auto funcGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto entry = CreateRef<Engivix::UI::GraphNode>("entry", "AddNumbers");
        entry->nodeType = "function_entry";
        auto entryExec = entry->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto entryA = entry->addOutputPin("A", Engivix::UI::PinType::Float);
        auto entryB = entry->addOutputPin("B", Engivix::UI::PinType::Float);
        funcGraph->addNode(entry);

        auto addNode = CreateRef<Engivix::UI::GraphNode>("add", "Add");
        addNode->nodeType = "math_add";
        addNode->isPure = true;
        auto addPinA = addNode->addInputPin("A", Engivix::UI::PinType::Float);
        auto addPinB = addNode->addInputPin("B", Engivix::UI::PinType::Float);
        auto addResult = addNode->addOutputPin("Result", Engivix::UI::PinType::Float);
        funcGraph->addNode(addNode);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_sum", "Set Variable");
        setVar->nodeType = "set_var";
        setVar->variableId = "SumResult";
        auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setVal = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        funcGraph->addNode(setVar);

        // Connect function entry pins to math_add and set_var
        funcGraph->addLink(entryExec, setExec);
        funcGraph->addLink(entryA, addPinA);
        funcGraph->addLink(entryB, addPinB);
        funcGraph->addLink(addResult, setVal);

        vm.RegisterFunction("AddNumbers", CompileGraph(funcGraph));

        // 2. Create Main Caller Graph
        auto mainGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto beginPlay = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
        beginPlay->nodeType = "event_begin_play";
        auto beginExec = beginPlay->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        mainGraph->addNode(beginPlay);

        auto callNode = CreateRef<Engivix::UI::GraphNode>("caller", "AddNumbers");
        callNode->nodeType = "function_call";
        auto callExec = callNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto callPinA = callNode->addInputPin("A", Engivix::UI::PinType::Float);
        callPinA->defaultValue = "15.0";
        auto callPinB = callNode->addInputPin("B", Engivix::UI::PinType::Float);
        callPinB->defaultValue = "27.0";
        callNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        mainGraph->addNode(callNode);

        mainGraph->addLink(beginExec, callExec);

        vm.SetVariable("SumResult", 0.0f);
        vm.ExecuteEvent(CompileGraph(mainGraph), "event_begin_play");

        EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("SumResult")), 42.0f);
    }

    TEST(BlueprintNodeTests, FunctionCall_ReturnValueAndPositionalPins) {
        FiberTestVM vm;

        // Function: "MultiplyAndReturn"
        auto funcGraph = Engivix::CreateRef<Engivix::UI::Graph>();
        auto entry = CreateRef<Engivix::UI::GraphNode>("entry", "MultiplyAndReturn");
        entry->nodeType = "function_entry";
        auto entryExec = entry->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto entryX = entry->addOutputPin("ArgX", Engivix::UI::PinType::Float);
        auto entryY = entry->addOutputPin("ArgY", Engivix::UI::PinType::Float);
        funcGraph->addNode(entry);

        auto mulNode = CreateRef<Engivix::UI::GraphNode>("mul", "Multiply");
        mulNode->nodeType = "math_multiply";
        mulNode->isPure = true;
        auto mulA = mulNode->addInputPin("A", Engivix::UI::PinType::Float);
        auto mulB = mulNode->addInputPin("B", Engivix::UI::PinType::Float);
        auto mulRes = mulNode->addOutputPin("Result", Engivix::UI::PinType::Float);
        funcGraph->addNode(mulNode);

        auto retNode = CreateRef<Engivix::UI::GraphNode>("ret", "Return");
        retNode->nodeType = "function_return";
        auto retExec = retNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto retVal = retNode->addInputPin("ReturnVal", Engivix::UI::PinType::Float);
        funcGraph->addNode(retNode);

        funcGraph->addLink(entryExec, retExec);
        funcGraph->addLink(entryX, mulA);
        funcGraph->addLink(entryY, mulB);
        funcGraph->addLink(mulRes, retVal);

        vm.RegisterFunction("MultiplyAndReturn", CompileGraph(funcGraph));

        // Main Graph: Calls MultiplyAndReturn(6.0, 7.0) and assigns result to "FinalProduct"
        auto mainGraph = Engivix::CreateRef<Engivix::UI::Graph>();
        auto beginPlay = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
        beginPlay->nodeType = "event_begin_play";
        auto beginExec = beginPlay->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        mainGraph->addNode(beginPlay);

        auto callNode = CreateRef<Engivix::UI::GraphNode>("caller", "MultiplyAndReturn");
        callNode->nodeType = "function_call";
        auto callExec = callNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto callIn1 = callNode->addInputPin("In1", Engivix::UI::PinType::Float);
        callIn1->defaultValue = "6.0";
        auto callIn2 = callNode->addInputPin("In2", Engivix::UI::PinType::Float);
        callIn2->defaultValue = "7.0";
        auto callExecOut = callNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto callResult = callNode->addOutputPin("OutResult", Engivix::UI::PinType::Float);
        mainGraph->addNode(callNode);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_prod", "Set Variable");
        setVar->nodeType = "set_var";
        setVar->variableId = "FinalProduct";
        auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setVal = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        mainGraph->addNode(setVar);

        mainGraph->addLink(beginExec, callExec);
        mainGraph->addLink(callExecOut, setExec);
        mainGraph->addLink(callResult, setVal);

        vm.SetVariable("FinalProduct", 0.0f);
        vm.ExecuteEvent(CompileGraph(mainGraph), "event_begin_play");

        EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("FinalProduct")), 42.0f);
    }

    TEST(BlueprintNodeTests, FunctionCall_RecursionDoesNotOverwriteReturnValues) {
        FiberTestVM vm;

        // Create recursive function: Fib(N)
        // If N <= 1 return N
        // Else return Fib(N-1) + Fib(N-2)
        auto fibGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto entry = CreateRef<Engivix::UI::GraphNode>("entry", "Fib");
        entry->nodeType = "function_entry";
        auto entryExec = entry->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto entryN = entry->addOutputPin("N", Engivix::UI::PinType::Float);
        fibGraph->addNode(entry);

        auto cmp = CreateRef<Engivix::UI::GraphNode>("cmp", "LessEqual");
        cmp->nodeType = "math_less_equal";
        cmp->isPure = true;
        auto cmpA = cmp->addInputPin("A", Engivix::UI::PinType::Float);
        auto cmpB = cmp->addInputPin("B", Engivix::UI::PinType::Float);
        cmpB->defaultValue = "1.0";
        auto cmpRes = cmp->addOutputPin("Result", Engivix::UI::PinType::Boolean);
        fibGraph->addNode(cmp);

        auto branch = CreateRef<Engivix::UI::GraphNode>("br", "Branch");
        branch->nodeType = "branch";
        auto brExec = branch->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto brCond = branch->addInputPin("Condition", Engivix::UI::PinType::Boolean);
        auto brTrue = branch->addOutputPin("True", Engivix::UI::PinType::Execution);
        auto brFalse = branch->addOutputPin("False", Engivix::UI::PinType::Execution);
        fibGraph->addNode(branch);

        auto retBase = CreateRef<Engivix::UI::GraphNode>("ret_base", "Return Base");
        retBase->nodeType = "function_return";
        auto retBaseExec = retBase->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto retBaseVal = retBase->addInputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(retBase);

        auto sub1 = CreateRef<Engivix::UI::GraphNode>("sub1", "Sub1");
        sub1->nodeType = "math_subtract";
        sub1->isPure = true;
        auto sub1A = sub1->addInputPin("A", Engivix::UI::PinType::Float);
        auto sub1B = sub1->addInputPin("B", Engivix::UI::PinType::Float);
        sub1B->defaultValue = "1.0";
        auto sub1Res = sub1->addOutputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(sub1);

        auto call1 = CreateRef<Engivix::UI::GraphNode>("call1", "Fib");
        call1->nodeType = "function_call";
        auto call1Exec = call1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto call1In = call1->addInputPin("N", Engivix::UI::PinType::Float);
        auto call1ExecOut = call1->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto call1Res = call1->addOutputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(call1);

        auto sub2 = CreateRef<Engivix::UI::GraphNode>("sub2", "Sub2");
        sub2->nodeType = "math_subtract";
        sub2->isPure = true;
        auto sub2A = sub2->addInputPin("A", Engivix::UI::PinType::Float);
        auto sub2B = sub2->addInputPin("B", Engivix::UI::PinType::Float);
        sub2B->defaultValue = "2.0";
        auto sub2Res = sub2->addOutputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(sub2);

        auto call2 = CreateRef<Engivix::UI::GraphNode>("call2", "Fib");
        call2->nodeType = "function_call";
        auto call2Exec = call2->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto call2In = call2->addInputPin("N", Engivix::UI::PinType::Float);
        auto call2ExecOut = call2->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        auto call2Res = call2->addOutputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(call2);

        auto addRec = CreateRef<Engivix::UI::GraphNode>("add_rec", "Add");
        addRec->nodeType = "math_add";
        addRec->isPure = true;
        auto addRecA = addRec->addInputPin("A", Engivix::UI::PinType::Float);
        auto addRecB = addRec->addInputPin("B", Engivix::UI::PinType::Float);
        auto addRecRes = addRec->addOutputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(addRec);

        auto retRec = CreateRef<Engivix::UI::GraphNode>("ret_rec", "Return Rec");
        retRec->nodeType = "function_return";
        auto retRecExec = retRec->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto retRecVal = retRec->addInputPin("Result", Engivix::UI::PinType::Float);
        fibGraph->addNode(retRec);

        // Wiring
        fibGraph->addLink(entryExec, brExec);
        fibGraph->addLink(entryN, cmpA);
        fibGraph->addLink(cmpRes, brCond);

        fibGraph->addLink(brTrue, retBaseExec);
        fibGraph->addLink(entryN, retBaseVal);

        fibGraph->addLink(brFalse, call1Exec);
        fibGraph->addLink(entryN, sub1A);
        fibGraph->addLink(sub1Res, call1In);

        fibGraph->addLink(call1ExecOut, call2Exec);
        fibGraph->addLink(entryN, sub2A);
        fibGraph->addLink(sub2Res, call2In);

        fibGraph->addLink(call2ExecOut, retRecExec);
        fibGraph->addLink(call1Res, addRecA);
        fibGraph->addLink(call2Res, addRecB);
        fibGraph->addLink(addRecRes, retRecVal);

        vm.RegisterFunction("Fib", CompileGraph(fibGraph));

        // Test Fib(4) == 3.0f
        {
            auto mainGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            auto startExec = start->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            mainGraph->addNode(start);

            auto mainCall = CreateRef<Engivix::UI::GraphNode>("main_call", "Fib");
            mainCall->nodeType = "function_call";
            auto mainCallExec = mainCall->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto mainCallIn = mainCall->addInputPin("N", Engivix::UI::PinType::Float);
            mainCallIn->defaultValue = "4.0";
            auto mainCallExecOut = mainCall->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            auto mainCallRes = mainCall->addOutputPin("Result", Engivix::UI::PinType::Float);
            mainGraph->addNode(mainCall);

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_res", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "FibResult";
            auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto setVal = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            mainGraph->addNode(setVar);

            mainGraph->addLink(startExec, mainCallExec);
            mainGraph->addLink(mainCallExecOut, setExec);
            mainGraph->addLink(mainCallRes, setVal);

            vm.SetVariable("FibResult", 0.0f);
            vm.ExecuteEvent(CompileGraph(mainGraph), "event_begin_play");

            EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("FibResult")), 3.0f);
        }

        // Test Fib(5) == 5.0f
        {
            auto mainGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            auto startExec = start->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            mainGraph->addNode(start);

            auto mainCall = CreateRef<Engivix::UI::GraphNode>("main_call", "Fib");
            mainCall->nodeType = "function_call";
            auto mainCallExec = mainCall->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto mainCallIn = mainCall->addInputPin("N", Engivix::UI::PinType::Float);
            mainCallIn->defaultValue = "5.0";
            auto mainCallExecOut = mainCall->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            auto mainCallRes = mainCall->addOutputPin("Result", Engivix::UI::PinType::Float);
            mainGraph->addNode(mainCall);

            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_res", "Set Variable");
            setVar->nodeType = "set_var";
            setVar->variableId = "FibResult5";
            auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto setVal = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            mainGraph->addNode(setVar);

            mainGraph->addLink(startExec, mainCallExec);
            mainGraph->addLink(mainCallExecOut, setExec);
            mainGraph->addLink(mainCallRes, setVal);

            vm.SetVariable("FibResult5", 0.0f);
            vm.ExecuteEvent(CompileGraph(mainGraph), "event_begin_play");

            EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("FibResult5")), 5.0f);
        }
    }

    TEST(BlueprintNodeTests, FunctionCall_PureFunctionCallMultipleTimesDifferentInputs) {
        FiberTestVM vm;

        // Pure Function: Square(X) -> X * X
        auto funcGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto entry = CreateRef<Engivix::UI::GraphNode>("entry", "Square");
        entry->nodeType = "function_entry";
        auto entryX = entry->addOutputPin("X", Engivix::UI::PinType::Float);
        funcGraph->addNode(entry);

        auto mul = CreateRef<Engivix::UI::GraphNode>("mul", "Multiply");
        mul->nodeType = "math_multiply";
        mul->isPure = true;
        auto mulA = mul->addInputPin("A", Engivix::UI::PinType::Float);
        auto mulB = mul->addInputPin("B", Engivix::UI::PinType::Float);
        auto mulRes = mul->addOutputPin("Result", Engivix::UI::PinType::Float);
        funcGraph->addNode(mul);

        auto ret = CreateRef<Engivix::UI::GraphNode>("ret", "Return");
        ret->nodeType = "function_return";
        auto retVal = ret->addInputPin("Result", Engivix::UI::PinType::Float);
        funcGraph->addNode(ret);

        funcGraph->addLink(entryX, mulA);
        funcGraph->addLink(entryX, mulB);
        funcGraph->addLink(mulRes, retVal);

        vm.RegisterFunction("Square", CompileGraph(funcGraph));

        // Main Graph: SumOfSquares = Square(3.0) + Square(4.0) -> 9.0 + 16.0 = 25.0
        auto mainGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
        start->nodeType = "event_begin_play";
        auto startExec = start->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        mainGraph->addNode(start);

        auto callSquare3 = CreateRef<Engivix::UI::GraphNode>("sq3", "Square");
        callSquare3->nodeType = "function_call";
        callSquare3->isPure = true;
        auto sq3In = callSquare3->addInputPin("X", Engivix::UI::PinType::Float);
        sq3In->defaultValue = "3.0";
        auto sq3Out = callSquare3->addOutputPin("Result", Engivix::UI::PinType::Float);
        mainGraph->addNode(callSquare3);

        auto callSquare4 = CreateRef<Engivix::UI::GraphNode>("sq4", "Square");
        callSquare4->nodeType = "function_call";
        callSquare4->isPure = true;
        auto sq4In = callSquare4->addInputPin("X", Engivix::UI::PinType::Float);
        sq4In->defaultValue = "4.0";
        auto sq4Out = callSquare4->addOutputPin("Result", Engivix::UI::PinType::Float);
        mainGraph->addNode(callSquare4);

        auto add = CreateRef<Engivix::UI::GraphNode>("add", "Add");
        add->nodeType = "math_add";
        add->isPure = true;
        auto addA = add->addInputPin("A", Engivix::UI::PinType::Float);
        auto addB = add->addInputPin("B", Engivix::UI::PinType::Float);
        auto addRes = add->addOutputPin("Result", Engivix::UI::PinType::Float);
        mainGraph->addNode(add);

        auto setVar = CreateRef<Engivix::UI::GraphNode>("set_sum", "Set Variable");
        setVar->nodeType = "set_var";
        setVar->variableId = "SumOfSquares";
        auto setExec = setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setVal = setVar->addInputPin("Value", Engivix::UI::PinType::Float);
        setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        mainGraph->addNode(setVar);

        mainGraph->addLink(startExec, setExec);
        mainGraph->addLink(sq3Out, addA);
        mainGraph->addLink(sq4Out, addB);
        mainGraph->addLink(addRes, setVal);

        vm.SetVariable("SumOfSquares", 0.0f);
        vm.ExecuteEvent(CompileGraph(mainGraph), "event_begin_play");

        EXPECT_FLOAT_EQ(std::get<float>(vm.GetVariable("SumOfSquares")), 25.0f);
    }

    TEST(BlueprintNodeTests, ForLoop_WithDelayPausesEachIteration) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        ev->nodeType = "event_begin_play";
        auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(ev);

        auto forLoop = CreateRef<Engivix::UI::GraphNode>("for_loop", "For Loop");
        forLoop->nodeType = "for_loop";
        auto flExec = forLoop->addInputPin("Exec", Engivix::UI::PinType::Execution);
        forLoop->addInputPin("FirstIndex", Engivix::UI::PinType::Integer)->defaultValue = "0";
        forLoop->addInputPin("LastIndex", Engivix::UI::PinType::Integer)->defaultValue = "2";
        auto loopBody = forLoop->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        auto loopIndex = forLoop->addOutputPin("Index", Engivix::UI::PinType::Integer);
        auto completed = forLoop->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(forLoop);

        auto delay = CreateRef<Engivix::UI::GraphNode>("delay", "Delay");
        delay->nodeType = "timer_delay";
        auto dExec = delay->addInputPin("Exec", Engivix::UI::PinType::Execution);
        delay->addInputPin("Duration", Engivix::UI::PinType::Float)->defaultValue = "0.5";
        auto dCompleted = delay->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(delay);

        // In loop body after delay: increment IterationsRan
        auto getCount = CreateRef<Engivix::UI::GraphNode>("get_count", "Get IterationsRan");
        getCount->nodeType = "get_var";
        getCount->variableId = "IterationsRan";
        getCount->isPure = true;
        auto getCountVal = getCount->addOutputPin("Value", Engivix::UI::PinType::Integer);
        graph->addNode(getCount);

        auto addOne = CreateRef<Engivix::UI::GraphNode>("add_one", "Add");
        addOne->nodeType = "math_add";
        addOne->isPure = true;
        auto addA = addOne->addInputPin("A", Engivix::UI::PinType::Integer);
        auto addB = addOne->addInputPin("B", Engivix::UI::PinType::Integer);
        addB->defaultValue = "1";
        auto addRes = addOne->addOutputPin("Result", Engivix::UI::PinType::Integer);
        graph->addNode(addOne);

        auto setCount = CreateRef<Engivix::UI::GraphNode>("set_count", "Set IterationsRan");
        setCount->nodeType = "set_var";
        setCount->variableId = "IterationsRan";
        auto setExec = setCount->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto setVal = setCount->addInputPin("Value", Engivix::UI::PinType::Integer);
        setCount->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setCount);

        // When loop completes: set LoopFinished = 1
        auto setDone = CreateRef<Engivix::UI::GraphNode>("set_done", "Set Done");
        setDone->nodeType = "set_var";
        setDone->variableId = "LoopFinished";
        auto doneExec = setDone->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setDone->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "1";
        setDone->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setDone);

        graph->addLink(evOut, flExec);
        graph->addLink(loopBody, dExec);
        graph->addLink(dCompleted, setExec);
        graph->addLink(getCountVal, addA);
        graph->addLink(addRes, setVal);
        graph->addLink(completed, doneExec);

        vm.SetVariable("IterationsRan", 0);
        vm.SetVariable("LoopFinished", 0);

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");

        // Immediately after ExecuteEvent: Iteration 0 hit Delay and yielded.
        // It must NOT have run all iterations!
        EXPECT_EQ(std::get<int>(vm.GetVariable("IterationsRan", 0)), 0);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LoopFinished", 0)), 0);

        // 0.2s: Delay still running
        vm.Tick(0.2f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("IterationsRan", 0)), 0);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LoopFinished", 0)), 0);

        // +0.35s (total 0.55s): Iteration 0 delay completes!
        // IterationsRan incremented to 1. Iteration 1 starts and hits Delay!
        vm.Tick(0.35f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("IterationsRan", 0)), 1);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LoopFinished", 0)), 0);

        // 0.2s: Iteration 1 delay still running
        vm.Tick(0.2f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("IterationsRan", 0)), 1);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LoopFinished", 0)), 0);

        // +0.35s (total 1.10s): Iteration 1 delay completes!
        // IterationsRan incremented to 2. Iteration 2 starts and hits Delay!
        vm.Tick(0.35f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("IterationsRan", 0)), 2);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LoopFinished", 0)), 0);

        // +0.55s: Iteration 2 delay completes!
        // IterationsRan incremented to 3. Loop completes!
        vm.Tick(0.55f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("IterationsRan", 0)), 3);
        EXPECT_EQ(std::get<int>(vm.GetVariable("LoopFinished", 0)), 1);
    }

    TEST(BlueprintNodeTests, Sequence_WithDelayPreservesOrderAndVariables) {
        FiberTestVM vm;
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto ev = CreateRef<Engivix::UI::GraphNode>("begin", "Begin Play");
        ev->nodeType = "event_begin_play";
        auto evOut = ev->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(ev);

        auto seq = CreateRef<Engivix::UI::GraphNode>("seq", "Sequence");
        seq->nodeType = "sequence";
        auto seqIn = seq->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto then0 = seq->addOutputPin("Then 0", Engivix::UI::PinType::Execution);
        auto then1 = seq->addOutputPin("Then 1", Engivix::UI::PinType::Execution);
        graph->addNode(seq);

        auto delay = CreateRef<Engivix::UI::GraphNode>("delay", "Delay");
        delay->nodeType = "timer_delay";
        auto dExec = delay->addInputPin("Exec", Engivix::UI::PinType::Execution);
        delay->addInputPin("Duration", Engivix::UI::PinType::Float)->defaultValue = "0.3";
        auto dOut = delay->addOutputPin("Completed", Engivix::UI::PinType::Execution);
        graph->addNode(delay);

        auto setVar0 = CreateRef<Engivix::UI::GraphNode>("set0", "Set Var 0");
        setVar0->nodeType = "set_var";
        setVar0->variableId = "Branch0";
        auto set0In = setVar0->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar0->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "100";
        setVar0->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar0);

        auto setVar1 = CreateRef<Engivix::UI::GraphNode>("set1", "Set Var 1");
        setVar1->nodeType = "set_var";
        setVar1->variableId = "Branch1";
        auto set1In = setVar1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setVar1->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "200";
        setVar1->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        graph->addNode(setVar1);

        graph->addLink(evOut, seqIn);
        graph->addLink(then0, dExec);
        graph->addLink(dOut, set0In);
        graph->addLink(then1, set1In);

        vm.SetVariable("Branch0", 0);
        vm.SetVariable("Branch1", 0);

        vm.ExecuteEvent(CompileGraph(graph), "event_begin_play");

        // Sibling branch (Then 1) must execute immediately and NOT be stalled by Then 0's delay!
        EXPECT_EQ(std::get<int>(vm.GetVariable("Branch0", 0)), 0);
        EXPECT_EQ(std::get<int>(vm.GetVariable("Branch1", 0)), 200);

        // Advance past delay
        vm.Tick(0.35f);
        EXPECT_EQ(std::get<int>(vm.GetVariable("Branch0", 0)), 100);
        EXPECT_EQ(std::get<int>(vm.GetVariable("Branch1", 0)), 200);
    }

    TEST(BlueprintNodeTests, BuildDetailsPanel_NullBlueprintDoesNotStackOverflow) {
        auto state = std::make_shared<BlueprintEditorPanel::State>();
        state->CurrentBlueprint = nullptr;
        state->SelectedNode.reset();
        state->SelectedComponentName.clear();

        // Must early return empty SBox without unbounded mutual recursion or stack overflow
        auto widget = BlueprintEditorPanel::BuildDetailsPanel(state);
        EXPECT_NE(widget, nullptr);
    }

    TEST(BlueprintNodeTests, CyclicParentId_DoesNotStackOverflow) {
        std::vector<BlueprintAsset::BlueprintComponentNode> components;
        
        BlueprintAsset::BlueprintComponentNode nodeA;
        nodeA.Id = UUID(101);
        nodeA.ParentId = 102; // A's parent is B
        nodeA.Position = { 1.0f, 0.0f, 0.0f };
        nodeA.Scale = { 1.0f, 1.0f, 1.0f };

        BlueprintAsset::BlueprintComponentNode nodeB;
        nodeB.Id = UUID(102);
        nodeB.ParentId = 101; // B's parent is A (Cyclic dependency!)
        nodeB.Position = { 2.0f, 0.0f, 0.0f };
        nodeB.Scale = { 1.0f, 1.0f, 1.0f };

        components.push_back(nodeA);
        components.push_back(nodeB);

        // Traversal must break cycle without stack overflow
        glm::mat4 transformA = BlueprintViewportClient::GetComponentWorldTransformHelper(nodeA, components);
        glm::mat4 transformB = BlueprintViewportClient::GetComponentWorldTransformHelper(nodeB, components);
        
        EXPECT_FALSE(std::isnan(transformA[3][0]));
        EXPECT_FALSE(std::isnan(transformB[3][0]));
    }

    TEST(BlueprintNodeTests, BlueprintCompiler_RobustnessAndCycleDetection) {
        // 1. Guard against invalid / null links in CompilePin
        Engivix::UI::GraphPin dummyPin;
        dummyPin.id = "pin1";
        dummyPin.name = "InPin";
        dummyPin.direction = Engivix::UI::PinDirection::Input;
        dummyPin.type = Engivix::UI::PinType::Float;
        dummyPin.links.push_back(nullptr);
        auto brokenLink = CreateRef<Engivix::UI::GraphLink>("broken", nullptr, nullptr);
        dummyPin.links.push_back(brokenLink);
        RuntimePin rtPin;
        EXPECT_NO_THROW(BlueprintCompiler::CompilePin(&dummyPin, rtPin));
        EXPECT_EQ(rtPin.Links.size(), 0);

        // 2. Pure Cycle Detection using 3-color DFS on pure nodes only
        auto pureGraph = CreateRef<Engivix::UI::Graph>();
        auto p1 = CreateRef<Engivix::UI::GraphNode>("p1", "Add Pure");
        p1->nodeType = "math_add";
        p1->isPure = true;
        auto* p1InA = p1->addInputPin("A", Engivix::UI::PinType::Float);
        auto* p1Out = p1->addOutputPin("Result", Engivix::UI::PinType::Float);

        auto p2 = CreateRef<Engivix::UI::GraphNode>("p2", "Multiply Pure");
        p2->nodeType = "math_multiply";
        p2->isPure = true;
        auto* p2InA = p2->addInputPin("A", Engivix::UI::PinType::Float);
        auto* p2Out = p2->addOutputPin("Result", Engivix::UI::PinType::Float);

        pureGraph->addNode(p1);
        pureGraph->addNode(p2);

        // P1 -> P2 and P2 -> P1 (Pure cycle)
        auto l1 = CreateRef<Engivix::UI::GraphLink>("l1", p1Out, p2InA);
        p1Out->links.push_back(l1);
        p2InA->links.push_back(l1);
        pureGraph->addLink(l1);

        auto l2 = CreateRef<Engivix::UI::GraphLink>("l2", p2Out, p1InA);
        p2Out->links.push_back(l2);
        p1InA->links.push_back(l2);
        pureGraph->addLink(l2);

        auto pureMsgs = BlueprintCompiler::Compile(pureGraph);
        bool foundPureCycle = false;
        for (const auto& m : pureMsgs) {
            if (m.Severity == CompileMessage::Level::Error && m.Message.find("Pure evaluation loop") != std::string::npos) {
                foundPureCycle = true;
            }
        }
        EXPECT_TRUE(foundPureCycle);

        // 3. Exec Cycle Detection using Tarjan SCC
        auto execGraph = CreateRef<Engivix::UI::Graph>();
        auto e1 = CreateRef<Engivix::UI::GraphNode>("e1", "Node1");
        e1->nodeType = "print_string";
        e1->isPure = false;
        auto* e1In = e1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* e1Out = e1->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto e2 = CreateRef<Engivix::UI::GraphNode>("e2", "Node2");
        e2->nodeType = "print_string";
        e2->isPure = false;
        auto* e2In = e2->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* e2Out = e2->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        execGraph->addNode(e1);
        execGraph->addNode(e2);

        // E1 -> E2 -> E1 (Mutual execution cycle)
        auto el1 = CreateRef<Engivix::UI::GraphLink>("el1", e1Out, e2In);
        e1Out->links.push_back(el1);
        e2In->links.push_back(el1);
        execGraph->addLink(el1);

        auto el2 = CreateRef<Engivix::UI::GraphLink>("el2", e2Out, e1In);
        e2Out->links.push_back(el2);
        e1In->links.push_back(el2);
        execGraph->addLink(el2);

        auto execMsgs = BlueprintCompiler::Compile(execGraph);
        bool foundExecCycle = false;
        for (const auto& m : execMsgs) {
            if (m.Severity == CompileMessage::Level::Error && m.Message.find("Cyclic execution flow detected") != std::string::npos) {
                foundExecCycle = true;
            }
        }
        EXPECT_TRUE(foundExecCycle);

        // 4. Self-loop Exec Cycle Detection
        auto selfLoopGraph = CreateRef<Engivix::UI::Graph>();
        auto selfNode = CreateRef<Engivix::UI::GraphNode>("self_node", "SelfLoop");
        selfNode->nodeType = "print_string";
        selfNode->isPure = false;
        auto* sIn = selfNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* sOut = selfNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
        selfLoopGraph->addNode(selfNode);

        auto sl = CreateRef<Engivix::UI::GraphLink>("sl", sOut, sIn);
        sOut->links.push_back(sl);
        sIn->links.push_back(sl);
        selfLoopGraph->addLink(sl);

        auto slMsgs = BlueprintCompiler::Compile(selfLoopGraph);
        bool foundSelfLoop = false;
        for (const auto& m : slMsgs) {
            if (m.Severity == CompileMessage::Level::Error && m.Message.find("Cyclic execution flow detected") != std::string::npos) {
                foundSelfLoop = true;
            }
        }
        EXPECT_TRUE(foundSelfLoop);
    }

    TEST(BlueprintNodeTests, BlueprintCompiler_TypeCompatibilityAndReachabilityDeadCode) {
        using namespace Engivix::UI;

        // 1. areTypesCompatible: Reject mixed Execution / Wildcard / Data pins
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Wildcard, PinType::Execution));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Execution, PinType::Wildcard));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Float, PinType::Execution));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Execution, PinType::Float));
        EXPECT_TRUE(GraphPin::areTypesCompatible(PinType::Execution, PinType::Execution));

        // 2. areTypesCompatible: Enforce directional string casts
        EXPECT_TRUE(GraphPin::areTypesCompatible(PinType::Float, PinType::String));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::String, PinType::Float));
        EXPECT_TRUE(GraphPin::areTypesCompatible(PinType::Object, PinType::String));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::String, PinType::Object));
        EXPECT_TRUE(GraphPin::areTypesCompatible(PinType::Integer, PinType::String));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::String, PinType::Integer));

        // 3. areTypesCompatible: Enforce containerType matching
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Float, PinType::Float, PinContainerType::Array, PinContainerType::None));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Float, PinType::Float, PinContainerType::None, PinContainerType::Array));
        EXPECT_TRUE(GraphPin::areTypesCompatible(PinType::Float, PinType::Float, PinContainerType::Array, PinContainerType::Array));
        EXPECT_FALSE(GraphPin::areTypesCompatible(PinType::Float, PinType::String, PinContainerType::Array, PinContainerType::Array));
        EXPECT_TRUE(GraphPin::areTypesCompatible(PinType::Array, PinType::Float, PinContainerType::None, PinContainerType::Array));

        // 4. Compiler Type Validation on graph with container mismatch
        {
            auto typeGraph = CreateRef<Graph>();
            auto nArr = CreateRef<GraphNode>("narr", "ArrayNode");
            auto* pOutArr = nArr->addOutputPin("ArrOut", PinType::Float);
            pOutArr->containerType = PinContainerType::Array;

            auto nScalar = CreateRef<GraphNode>("nscalar", "ScalarNode");
            auto* pInScalar = nScalar->addInputPin("ScalarIn", PinType::Float);
            pInScalar->containerType = PinContainerType::None;

            typeGraph->addNode(nArr);
            typeGraph->addNode(nScalar);

            auto l = CreateRef<GraphLink>("l_arr_scalar", pOutArr, pInScalar);
            pOutArr->links.push_back(l);
            pInScalar->links.push_back(l);
            typeGraph->addLink(l);

            auto msgs = BlueprintCompiler::Compile(typeGraph);
            bool foundTypeMismatch = false;
            for (const auto& m : msgs) {
                if (m.Severity == CompileMessage::Level::Error && m.Message.find("Type mismatch") != std::string::npos) {
                    foundTypeMismatch = true;
                    break;
                }
            }
            EXPECT_TRUE(foundTypeMismatch);
        }

        // 5. Dead Code Reachability (Entry-Root BFS): Disconnected chain flags ALL unreachable nodes
        {
            auto deadGraph = CreateRef<Graph>();
            auto nA = CreateRef<GraphNode>("nodeA", "Node A");
            nA->nodeType = "print_string";
            nA->isPure = false;
            auto* aIn = nA->addInputPin("Exec", PinType::Execution);
            auto* aOut = nA->addOutputPin("Exec", PinType::Execution);

            auto nB = CreateRef<GraphNode>("nodeB", "Node B");
            nB->nodeType = "print_string";
            nB->isPure = false;
            auto* bIn = nB->addInputPin("Exec", PinType::Execution);
            auto* bOut = nB->addOutputPin("Exec", PinType::Execution);

            deadGraph->addNode(nA);
            deadGraph->addNode(nB);

            // Connect A -> B, but no event root exists in deadGraph
            auto linkAB = CreateRef<GraphLink>("link_ab", aOut, bIn);
            aOut->links.push_back(linkAB);
            bIn->links.push_back(linkAB);
            deadGraph->addLink(linkAB);

            auto msgs = BlueprintCompiler::Compile(deadGraph);
            bool foundWarningA = false;
            bool foundWarningB = false;
            for (const auto& m : msgs) {
                if (m.Severity == CompileMessage::Level::Warning && m.Message.find("Dead code warning") != std::string::npos) {
                    if (m.NodeId == nA->id) foundWarningA = true;
                    if (m.NodeId == nB->id) foundWarningB = true;
                }
            }
            EXPECT_TRUE(foundWarningA);
            EXPECT_TRUE(foundWarningB);
            EXPECT_TRUE(nA->hasWarning);
            EXPECT_TRUE(nB->hasWarning);

            // Now connect an event entry root -> Node A
            auto evNode = CreateRef<GraphNode>("ev_begin", "Begin Play");
            evNode->nodeType = "event_begin_play";
            evNode->isPure = false;
            auto* evOut = evNode->addOutputPin("Exec", PinType::Execution);
            deadGraph->addNode(evNode);

            auto linkEvA = CreateRef<GraphLink>("link_ev_a", evOut, aIn);
            evOut->links.push_back(linkEvA);
            aIn->links.push_back(linkEvA);
            deadGraph->addLink(linkEvA);

            auto msgsConnected = BlueprintCompiler::Compile(deadGraph);
            bool foundAnyDeadWarning = false;
            for (const auto& m : msgsConnected) {
                if (m.Severity == CompileMessage::Level::Warning && m.Message.find("Dead code warning") != std::string::npos) {
                    foundAnyDeadWarning = true;
                }
            }
            EXPECT_FALSE(foundAnyDeadWarning);
            EXPECT_FALSE(nA->hasWarning);
            EXPECT_FALSE(nB->hasWarning);
        }
    }

    TEST(BlueprintNodeTests, CameraRotationLookNodesRegistrationAndExecution) {
        auto yawNode = NodeRegistry<BlueprintDomain>::Get().CreateNode("add_controller_yaw_input");
        ASSERT_NE(yawNode, nullptr);
        EXPECT_EQ(yawNode->nodeType, "add_controller_yaw_input");
        ASSERT_NE(yawNode->findInputPin("Exec"), nullptr);
        ASSERT_NE(yawNode->findInputPin("Val"), nullptr);
        ASSERT_NE(yawNode->findOutputPin("Exec"), nullptr);

        auto pitchNode = NodeRegistry<BlueprintDomain>::Get().CreateNode("add_controller_pitch_input");
        ASSERT_NE(pitchNode, nullptr);
        EXPECT_EQ(pitchNode->nodeType, "add_controller_pitch_input");
        ASSERT_NE(pitchNode->findInputPin("Exec"), nullptr);
        ASSERT_NE(pitchNode->findInputPin("Val"), nullptr);
        ASSERT_NE(pitchNode->findOutputPin("Exec"), nullptr);

        auto axisNode = NodeRegistry<BlueprintDomain>::Get().CreateNode("input_axis");
        ASSERT_NE(axisNode, nullptr);
        ASSERT_NE(axisNode->findInputPin("AxisName"), nullptr);
        ASSERT_NE(axisNode->findOutputPin("Return"), nullptr);
    }

    TEST(BlueprintNodeTests, GameplayParityNodesRegisteredAndSupported) {
        const std::vector<std::pair<std::string, bool>> expectedNodes = {
            // Collision & Trigger Events
            {"event_collision_begin", false},
            {"event_collision_end", false},
            {"event_trigger_enter", false},
            {"event_trigger_exit", false},
            // Audio & Buses
            {"audio_play_2d", false},
            {"audio_play_at", false},
            {"audio_play_music", false},
            {"audio_crossfade_music", false},
            {"audio_stop_music", false},
            {"audio_pause", false},
            {"audio_resume", false},
            {"audio_stop", false},
            {"audio_set_bus_volume", false},
            {"audio_get_bus_volume", true},
            {"audio_set_bus_muted", false},
            {"audio_is_bus_muted", true},
            {"audio_pause_bus", false},
            {"audio_resume_bus", false},
            // UI & Navigation
            {"ui_set_visible", false},
            {"ui_is_visible", true},
            {"ui_set_text", false},
            {"ui_set_value", false},
            {"ui_get_value", true},
            {"ui_set_focus", false},
            {"ui_navigate", false},
            {"ui_submit", false},
            {"ui_get_focused", true},
            // Materials & Hit Flash
            {"material_apply", false},
            {"material_set_color", false},
            {"material_set_scalar", false},
            {"material_get_scalar", true},
            {"material_set_hit_flash", false},
            {"material_trigger_hit_flash", false},
            // VFX, Camera & Lights
            {"particle_burst", false},
            {"camera_get_main", true},
            {"camera_set_fov", false},
            {"camera_shake", false},
            {"camera_set_spring_arm_angles", false},
            {"light_set_color", false},
            {"light_set_intensity", false},
            {"light_set_radius", false},
            // Physics Extended & Queries
            {"physics_add_force", false},
            {"physics_add_torque", false},
            {"physics_apply_impulse", false},
            {"physics_set_linear_velocity", false},
            {"physics_get_linear_velocity", true},
            {"physics_teleport", false},
            {"physics_is_grounded", true},
            {"physics_raycast", false},
            {"physics_overlap_sphere", false},
            {"physics_set_friction", false},
            {"physics_set_restitution", false},
            // Scene, Cursor & Gamepad
            {"scene_set_paused", false},
            {"scene_is_paused", true},
            {"scene_load_level", false},
            {"input_gamepad_button_pressed", true},
            {"input_gamepad_axis", true},
            {"input_set_cursor_locked", false},
            {"input_is_cursor_locked", true}
        };

        auto graph = CreateRef<Engivix::UI::Graph>();
        auto beginPlay = NodeRegistry<BlueprintDomain>::Get().CreateNode("event_begin_play");
        ASSERT_NE(beginPlay, nullptr);
        graph->addNode(beginPlay);

        for (size_t idx = 0; idx < expectedNodes.size(); ++idx) {
            const auto& [typeName, expectedPure] = expectedNodes[idx];
            auto node = NodeRegistry<BlueprintDomain>::Get().CreateNode(typeName);
            ASSERT_NE(node, nullptr) << "Failed to create node: " << typeName;
            EXPECT_EQ(node->nodeType, typeName);
            EXPECT_EQ(node->isPure, expectedPure) << "Pure mismatch on node: " << typeName;

            const ENodeType mapped = GetBlueprintNodeType(typeName);
            if (typeName.rfind("event_", 0) == 0) {
                EXPECT_EQ(mapped, ENodeType::CustomEvent) << typeName;
            } else {
                EXPECT_NE(mapped, ENodeType::Unknown) << "ENodeType::Unknown for " << typeName;
                EXPECT_EQ(IsBlueprintPureNodeType(mapped), expectedPure) << "IsBlueprintPureNodeType mismatch for " << typeName;
            }
            graph->addNode(node);
        }

        std::vector<CompileMessage> messages;
        auto ir = BlueprintCompiler::CompileToIR(graph.get(), {}, messages);
        ASSERT_NE(ir, nullptr);
        EXPECT_TRUE(BlueprintFiberVM::SupportsGraph(*ir));
        EXPECT_NE(ir->FindEventEntry("event_collision_begin"), kInvalidIRIndex);
        EXPECT_NE(ir->FindEventEntry("event_collision_end"), kInvalidIRIndex);
        EXPECT_NE(ir->FindEventEntry("event_trigger_enter"), kInvalidIRIndex);
        EXPECT_NE(ir->FindEventEntry("event_trigger_exit"), kInvalidIRIndex);
    }

}
