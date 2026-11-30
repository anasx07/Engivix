#include <gtest/gtest.h>
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/GameplayTags/GameplayTagsManager.h"
#include "Engivix/Core/GraphProcessor.h"
#include <chrono>
#include <thread>
#include <memory>
#include <atomic>
#include <mutex>

namespace Engivix {

    inline const IRNode* FindIRNode(const CompiledBlueprintIR& ir, const std::string& originalNodeId) {
        for (const auto& n : ir.Nodes) {
            if (n.OriginalNodeId == originalNodeId) return &n;
        }
        return nullptr;
    }

    struct CompileMessage {
        enum class Level {
            Info,
            Warning,
            Error
        };

        Level Severity = Level::Info;
        std::string NodeId;
        std::string Message;
    };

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

    class MockBlueprintCompiler {
    public:
        static std::vector<CompileMessage> Compile(Ref<Engivix::UI::Graph> graph) {
            std::vector<CompileMessage> messages;
            if (!graph) return messages;

            std::lock_guard<std::recursive_mutex> lock(graph->getMutex());

            // 1. Reset node error/warning flags
            for (auto& node : graph->getNodes()) {
                if (node) {
                    node->hasError = false;
                    node->hasWarning = false;
                    node->errorMessage.clear();
                }
            }

            // 2. Validate that latent actions are not inside function graphs
            bool isFunctionGraph = false;
            for (auto& node : graph->getNodes()) {
                if (node && node->nodeType == "function_entry") {
                    isFunctionGraph = true;
                    break;
                }
            }

            if (isFunctionGraph) {
                for (auto& node : graph->getNodes()) {
                    if (node && (node->nodeType == "timer_delay" || node->nodeType == "timeline")) {
                        CompileMessage msg;
                        msg.Severity = CompileMessage::Level::Error;
                        msg.NodeId = node->id;
                        msg.Message = "Latent action '" + node->title + "' is not allowed inside a function graph.";

                        node->hasError = true;
                        node->errorMessage = msg.Message;
                        messages.push_back(msg);
                    }
                }
            }

            // 3. Validate that latent actions are not inside loop bodies
            for (auto& node : graph->getNodes()) {
                if (node && (node->nodeType == "for_loop" || node->nodeType == "while_loop" || node->nodeType == "array_foreach")) {
                    Engivix::UI::GraphNode* startNode = GraphTraversal::FindNextExecNode(node.get(), "LoopBody");
                    if (startNode) {
                        std::vector<Engivix::UI::GraphNode*> reachable = GraphTraversal::CollectReachableNodes(startNode);
                        for (auto* rNode : reachable) {
                            if (rNode && (rNode->nodeType == "timer_delay" || rNode->nodeType == "timeline")) {
                                CompileMessage msg;
                                msg.Severity = CompileMessage::Level::Error;
                                msg.NodeId = rNode->id;
                                msg.Message = "Latent action '" + rNode->title + "' is not allowed inside the loop body of '" + node->title + "'.";

                                rNode->hasError = true;
                                rNode->errorMessage = msg.Message;
                                messages.push_back(msg);

                                CompileMessage loopMsg;
                                loopMsg.Severity = CompileMessage::Level::Error;
                                loopMsg.NodeId = node->id;
                                loopMsg.Message = "Loop contains unsupported latent action '" + rNode->title + "' in its body.";
                                
                                node->hasError = true;
                                node->errorMessage = loopMsg.Message;
                                messages.push_back(loopMsg);
                            }
                        }
                    }
                }
            }

            return messages;
        }
    };


    TEST(BlueprintDebuggerTests, TriggerBreakpointAndResume) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // 1. Create Event Node (Begin Play)
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 2. Create Print Node
        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::String);
        strPin->defaultValue = "Hello Debugger!";
        printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Set Breakpoint on Print Node
        printNode->hasBreakpoint = true;

        graph->addNode(eventNode);
        graph->addNode(printNode);

        // Connect Event -> Print Node
        graph->addLink(eventNode->findOutputPin("Exec"), printNode->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);

        std::atomic<bool> traceCalled{false};
        std::atomic<bool> logCalled{false};

        ctx.OnNodeTrace = [&traceCalled, printNode](const std::string& id, const std::string&) {
            if (id == printNode->id) {
                traceCalled = true;
            }
        };

        ctx.OnDetailedPrintLog = [&logCalled](const std::string& val, bool, bool, glm::vec4, float, const std::string&) {
            if (val == "Hello Debugger!") {
                logCalled = true;
            }
        };

        // 3. Execute and pause on breakpoint
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

        // 4. Verify we hit the breakpoint and paused on the print node
        EXPECT_TRUE(ctx.IsPaused);
        ASSERT_NE(ir->GetNode(ctx.PausedNodeIdx), nullptr);
        EXPECT_EQ(ir->GetNode(ctx.PausedNodeIdx)->OriginalNodeId, printNode->id);
        EXPECT_TRUE(traceCalled);
        EXPECT_FALSE(logCalled); // Shouldn't have executed print_string body yet

        // 5. Resume execution
        BlueprintFiberVM::Resume(ctx, *ir);

        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_TRUE(logCalled); // Now print_string body should have executed
    }

    TEST(BlueprintDebuggerTests, TriggerBreakpointAndStepNext) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // 1. Create Event Node (Begin Play)
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 2. Create Print Node 1
        auto printNode1 = CreateRef<Engivix::UI::GraphNode>("print_node_1", "Print String 1");
        printNode1->nodeType = "print_string";
        printNode1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin1 = printNode1->addInputPin("In String", Engivix::UI::PinType::String);
        strPin1->defaultValue = "First Print";
        printNode1->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 3. Create Print Node 2
        auto printNode2 = CreateRef<Engivix::UI::GraphNode>("print_node_2", "Print String 2");
        printNode2->nodeType = "print_string";
        printNode2->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin2 = printNode2->addInputPin("In String", Engivix::UI::PinType::String);
        strPin2->defaultValue = "Second Print";
        printNode2->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Set Breakpoint on Print Node 1
        printNode1->hasBreakpoint = true;

        graph->addNode(eventNode);
        graph->addNode(printNode1);
        graph->addNode(printNode2);

        // Connect Event -> Print 1 -> Print 2
        graph->addLink(eventNode->findOutputPin("Exec"), printNode1->findInputPin("Exec"));
        graph->addLink(printNode1->findOutputPin("Exec"), printNode2->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);

        std::atomic<int> logCount{0};
        ctx.OnDetailedPrintLog = [&logCount](const std::string&, bool, bool, glm::vec4, float, const std::string&) {
            logCount++;
        };

        // Execute
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

        EXPECT_TRUE(ctx.IsPaused);
        ASSERT_NE(ir->GetNode(ctx.PausedNodeIdx), nullptr);
        EXPECT_EQ(ir->GetNode(ctx.PausedNodeIdx)->OriginalNodeId, printNode1->id);
        EXPECT_EQ(logCount, 0);

        // Step to next node (which is Print 2)
        BlueprintFiberVM::StepNext(ctx, *ir);

        // Verify we are now paused on Print 2 and Print 1 has executed
        EXPECT_TRUE(ctx.IsPaused);
        ASSERT_NE(ir->GetNode(ctx.PausedNodeIdx), nullptr);
        EXPECT_EQ(ir->GetNode(ctx.PausedNodeIdx)->OriginalNodeId, printNode2->id);
        EXPECT_EQ(logCount, 1);

        // Resume to finish the execution
        BlueprintFiberVM::Resume(ctx, *ir);

        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_EQ(logCount, 2);
    }

    TEST(BlueprintDebuggerTests, AsyncExecutionStop) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::String);
        strPin->defaultValue = "Hello!";
        printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Set a breakpoint so we can pause and then stop
        printNode->hasBreakpoint = true;

        graph->addNode(eventNode);
        graph->addNode(printNode);

        graph->addLink(eventNode->findOutputPin("Exec"), printNode->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);

        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
        EXPECT_TRUE(ctx.IsPaused);

        // Stop execution
        BlueprintFiberVM::Stop(ctx);

        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_TRUE(ctx.StopRequested);
    }

    TEST(BlueprintDebuggerTests, SplitPinInputEvaluation) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Create Print Node
        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        
        // Add Vector3 input pin
        auto* vecPin = printNode->addInputPin("VectorVal", Engivix::UI::PinType::Vector3);
        vecPin->isSplit = true;

        // Add component sub-pins
        auto subPinX = std::make_shared<Engivix::UI::GraphPin>();
        subPinX->id = "vec_x";
        subPinX->name = "X";
        subPinX->type = Engivix::UI::PinType::Float;
        subPinX->direction = Engivix::UI::PinDirection::Input;
        subPinX->node = printNode.get();
        subPinX->parentPin = vecPin;
        subPinX->isSubPin = true;
        subPinX->defaultValue = "1.5";

        auto subPinY = std::make_shared<Engivix::UI::GraphPin>();
        subPinY->id = "vec_y";
        subPinY->name = "Y";
        subPinY->type = Engivix::UI::PinType::Float;
        subPinY->direction = Engivix::UI::PinDirection::Input;
        subPinY->node = printNode.get();
        subPinY->parentPin = vecPin;
        subPinY->isSubPin = true;
        subPinY->defaultValue = "2.7";

        auto subPinZ = std::make_shared<Engivix::UI::GraphPin>();
        subPinZ->id = "vec_z";
        subPinZ->name = "Z";
        subPinZ->type = Engivix::UI::PinType::Float;
        subPinZ->direction = Engivix::UI::PinDirection::Input;
        subPinZ->node = printNode.get();
        subPinZ->parentPin = vecPin;
        subPinZ->isSubPin = true;
        subPinZ->defaultValue = "-4.2";

        printNode->inputPins.push_back(subPinX);
        printNode->inputPins.push_back(subPinY);
        printNode->inputPins.push_back(subPinZ);

        graph->addNode(printNode);

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);
        BPVariant result = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, FindIRNode(*ir, printNode->id), "VectorVal");
        EXPECT_TRUE(std::holds_alternative<glm::vec3>(result));
        glm::vec3 v = std::get<glm::vec3>(result);
        EXPECT_NEAR(v.x, 1.5f, 0.001f);
        EXPECT_NEAR(v.y, 2.7f, 0.001f);
        EXPECT_NEAR(v.z, -4.2f, 0.001f);
    }

    TEST(BlueprintDebuggerTests, SplitPinOutputLinkEvaluation) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Create a Math Add node
        auto addNode = CreateRef<Engivix::UI::GraphNode>("add_node", "Add");
        addNode->nodeType = "math_add";
        auto* inA = addNode->addInputPin("A", Engivix::UI::PinType::Float);
        auto* inB = addNode->addInputPin("B", Engivix::UI::PinType::Float);
        inA->defaultValue = "3.0";
        inB->defaultValue = "4.5";
        auto* outVal = addNode->addOutputPin("Value", Engivix::UI::PinType::Float);

        // Create a custom get_var node
        auto getVarNode = CreateRef<Engivix::UI::GraphNode>("get_var_node", "Get Vector Var");
        getVarNode->nodeType = "get_var";
        getVarNode->title = "MyVector";
        auto* outVec = getVarNode->addOutputPin("Value", Engivix::UI::PinType::Vector3);
        outVec->isSplit = true;

        // Add component sub-pins for outVec
        auto subOutX = std::make_shared<Engivix::UI::GraphPin>();
        subOutX->id = "out_x";
        subOutX->name = "X";
        subOutX->type = Engivix::UI::PinType::Float;
        subOutX->direction = Engivix::UI::PinDirection::Output;
        subOutX->node = getVarNode.get();
        subOutX->parentPin = outVec;
        subOutX->isSubPin = true;

        auto subOutY = std::make_shared<Engivix::UI::GraphPin>();
        subOutY->id = "out_y";
        subOutY->name = "Y";
        subOutY->type = Engivix::UI::PinType::Float;
        subOutY->direction = Engivix::UI::PinDirection::Output;
        subOutY->node = getVarNode.get();
        subOutY->parentPin = outVec;
        subOutY->isSubPin = true;

        getVarNode->outputPins.push_back(subOutX);
        getVarNode->outputPins.push_back(subOutY);

        graph->addNode(addNode);
        graph->addNode(getVarNode);

        // Connect subOutY (Y component) to addNode's A pin
        graph->addLink(subOutY.get(), inA);

        auto rtGraph = CompileGraph(graph);
        std::vector<BlueprintVariable> vars = {
            BlueprintVariable{ UUID(), "MyVector", BlueprintVariableType::Vector3, "0.0, 0.0, 0.0" }
        };
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);
        BlueprintFiberVM::SetVariable(ctx, *ir, "MyVector", glm::vec3(10.0f, 20.0f, 30.0f));

        BPVariant result = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, FindIRNode(*ir, addNode->id), "A");
        EXPECT_NEAR(std::get<float>(result), 20.0f, 0.001f);
    }

    TEST(BlueprintDebuggerTests, LatentActionAsyncExecutionWithBreakpoint) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // 1. Create Event Node (Begin Play)
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 2. Create Delay Node
        auto delayNode = CreateRef<Engivix::UI::GraphNode>("delay_node", "Delay");
        delayNode->nodeType = "timer_delay";
        delayNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* durationPin = delayNode->addInputPin("Duration", Engivix::UI::PinType::Float);
        durationPin->defaultValue = "0.1";
        delayNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

        // 3. Create Print Node (after delay)
        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::String);
        strPin->defaultValue = "After Delay";
        printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Set breakpoint on the print node following the delay
        printNode->hasBreakpoint = true;

        graph->addNode(eventNode);
        graph->addNode(delayNode);
        graph->addNode(printNode);

        // Connect Event -> Delay -> Print
        graph->addLink(eventNode->findOutputPin("Exec"), delayNode->findInputPin("Exec"));
        graph->addLink(delayNode->findOutputPin("Completed"), printNode->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);

        std::atomic<bool> traceCalled{false};
        std::atomic<bool> logCalled{false};

        ctx.OnNodeTrace = [&traceCalled, printNode](const std::string& id, const std::string&) {
            if (id == printNode->id) {
                traceCalled = true;
            }
        };

        ctx.OnDetailedPrintLog = [&logCalled](const std::string& val, bool, bool, glm::vec4, float, const std::string&) {
            if (val == "After Delay") {
                logCalled = true;
            }
        };

        // Start execution up to delay suspension
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_EQ(ctx.Status, EFiberStatus::Suspended);

        // Step 0.05 seconds - delay is not completed yet (duration 0.1)
        BlueprintFiberVM::StepFiber(ctx, *ir, 0.05f);
        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_FALSE(traceCalled);

        // Step another 0.06 seconds - total 0.11 seconds. The delay finishes and hits breakpoint on printNode.
        BlueprintFiberVM::StepFiber(ctx, *ir, 0.06f);

        EXPECT_TRUE(ctx.IsPaused);
        ASSERT_NE(ir->GetNode(ctx.PausedNodeIdx), nullptr);
        EXPECT_EQ(ir->GetNode(ctx.PausedNodeIdx)->OriginalNodeId, printNode->id);
        EXPECT_TRUE(traceCalled);
        EXPECT_FALSE(logCalled); // The print body hasn't run yet because we are paused at the breakpoint.

        // Resume execution
        BlueprintFiberVM::Resume(ctx, *ir);

        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_TRUE(logCalled); // Print should now have run!
    }

    TEST(BlueprintDebuggerTests, SynchronousECSCommands) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // 1. Create Event Node (Begin Play)
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 2. Create Set Location Node
        auto setLocNode = CreateRef<Engivix::UI::GraphNode>("set_loc_node", "Set Location");
        setLocNode->nodeType = "entity_set_location";
        setLocNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* targetPin = setLocNode->addInputPin("Target", Engivix::UI::PinType::Object);
        auto* locPin = setLocNode->addInputPin("Location", Engivix::UI::PinType::Vector3);
        locPin->defaultValue = "10.0,20.0,30.0";
        setLocNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 3. Create Print Node
        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::String);
        strPin->defaultValue = "Done";
        printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(setLocNode);
        graph->addNode(printNode);

        // Connect Event -> SetLocation -> Print
        graph->addLink(eventNode->findOutputPin("Exec"), setLocNode->findInputPin("Exec"));
        graph->addLink(setLocNode->findOutputPin("Exec"), printNode->findInputPin("Exec"));

        // Setup owner entity with transform component
        auto scene = std::make_shared<Scene>();
        Entity owner = scene->CreateEntity();

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir, owner, scene.get());

        std::atomic<bool> logCalled{false};
        ctx.OnDetailedPrintLog = [&logCalled](const std::string& val, bool, bool, glm::vec4, float, const std::string&) {
            if (val == "Done") {
                logCalled = true;
            }
        };

        // Execute
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
        
        EXPECT_TRUE(logCalled);

        // Verify that the transform component was mutated on the main thread
        EXPECT_NEAR(owner.GetComponent<TransformComponent>().Translation.x, 10.0f, 0.001f);
        EXPECT_NEAR(owner.GetComponent<TransformComponent>().Translation.y, 20.0f, 0.001f);
        EXPECT_NEAR(owner.GetComponent<TransformComponent>().Translation.z, 30.0f, 0.001f);
    }

    TEST(BlueprintDebuggerTests, LoopAndFunctionCompilerValidation) {
        // --- 1. Function Graph test ---
        auto funcGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Create Function Entry node
        auto entryNode = CreateRef<Engivix::UI::GraphNode>("entry_node", "MyFunction");
        entryNode->nodeType = "function_entry";
        entryNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Create Delay node
        auto delayNode = CreateRef<Engivix::UI::GraphNode>("delay_node", "Delay");
        delayNode->nodeType = "timer_delay";
        delayNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        delayNode->addInputPin("Duration", Engivix::UI::PinType::Float);
        delayNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

        funcGraph->addNode(entryNode);
        funcGraph->addNode(delayNode);

        // Connect entryNode -> delayNode
        funcGraph->addLink(entryNode->findOutputPin("Exec"), delayNode->findInputPin("Exec"));

        // Compile
        auto funcMessages = MockBlueprintCompiler::Compile(funcGraph);
        
        // Assertions
        EXPECT_TRUE(delayNode->hasError);
        bool foundFuncError = false;
        for (const auto& msg : funcMessages) {
            if (msg.NodeId == delayNode->id && msg.Severity == CompileMessage::Level::Error) {
                foundFuncError = true;
                break;
            }
        }
        EXPECT_TRUE(foundFuncError);

        // --- 2. Loop Graph test ---
        auto loopGraph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Create Event node
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Create For Loop node
        auto loopNode = CreateRef<Engivix::UI::GraphNode>("loop_node", "For Loop");
        loopNode->nodeType = "for_loop";
        loopNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        loopNode->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        loopNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

        // Create Delay node
        auto loopDelayNode = CreateRef<Engivix::UI::GraphNode>("loop_delay_node", "Delay inside Loop");
        loopDelayNode->nodeType = "timer_delay";
        loopDelayNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        loopDelayNode->addInputPin("Duration", Engivix::UI::PinType::Float);
        loopDelayNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

        loopGraph->addNode(eventNode);
        loopGraph->addNode(loopNode);
        loopGraph->addNode(loopDelayNode);

        // Connect Event -> Loop -> Delay (in LoopBody)
        loopGraph->addLink(eventNode->findOutputPin("Exec"), loopNode->findInputPin("Exec"));
        loopGraph->addLink(loopNode->findOutputPin("LoopBody"), loopDelayNode->findInputPin("Exec"));

        // Compile
        auto loopMessages = MockBlueprintCompiler::Compile(loopGraph);

        // Assertions
        EXPECT_TRUE(loopDelayNode->hasError);
        EXPECT_TRUE(loopNode->hasError);

        bool foundLoopDelayError = false;
        bool foundLoopNodeError = false;
        for (const auto& msg : loopMessages) {
            if (msg.NodeId == loopDelayNode->id && msg.Severity == CompileMessage::Level::Error) {
                foundLoopDelayError = true;
            }
            if (msg.NodeId == loopNode->id && msg.Severity == CompileMessage::Level::Error) {
                foundLoopNodeError = true;
            }
        }
        EXPECT_TRUE(foundLoopDelayError);
        EXPECT_TRUE(foundLoopNodeError);
    }

    TEST(BlueprintDebuggerTests, DeepRecursionAndLoopStack) {
        int printCount = 0;
        auto attachLog = [&printCount](ExecutionContext& ctx) {
            ctx.OnDetailedPrintLog = [&printCount](const std::string& val, bool, bool, glm::vec4, float, const std::string&) {
                if (val == "Seq" || val == "Loop" || val == "Reached F_50") {
                    printCount++;
                }
            };
        };

        // 1. Test Deep Sequential Execution (500 sequentially linked nodes)
        {
            auto seqGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto startNode = CreateRef<Engivix::UI::GraphNode>("event", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            seqGraph->addNode(startNode);

            Engivix::UI::GraphNode* prevNode = startNode.get();
            std::string prevPin = "Exec";

            for (int i = 0; i < 500; ++i) {
                auto printNode = CreateRef<Engivix::UI::GraphNode>("print_" + std::to_string(i), "Print Sequential");
                printNode->nodeType = "print_string";
                printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
                auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::String);
                strPin->defaultValue = "Seq";
                printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
                
                seqGraph->addNode(printNode);
                seqGraph->addLink(prevNode->findOutputPin(prevPin), printNode->findInputPin("Exec"));
                prevNode = printNode.get();
            }

            printCount = 0;
            auto rtGraph = CompileGraph(seqGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);
            attachLog(ctx);
            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
            EXPECT_EQ(printCount, 500);
        }

        // 2. Test Deeply Nested Function Chain (50 levels deep)
        {
            std::vector<BlueprintFunction> functions;
            for (int i = 0; i < 50; ++i) {
                auto fGraph = Engivix::CreateRef<Engivix::UI::Graph>();
                auto entry = CreateRef<Engivix::UI::GraphNode>("entry", "F_" + std::to_string(i));
                entry->nodeType = "function_entry";
                entry->addOutputPin("Exec", Engivix::UI::PinType::Execution);
                
                auto callNode = CreateRef<Engivix::UI::GraphNode>("call", "F_" + std::to_string(i + 1));
                callNode->nodeType = "function_call";
                callNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
                callNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);
                
                fGraph->addNode(entry);
                fGraph->addNode(callNode);
                fGraph->addLink(entry->findOutputPin("Exec"), callNode->findInputPin("Exec"));
                
                BlueprintFunction fn;
                fn.Name = "F_" + std::to_string(i);
                fn.Graph = CompileGraph(fGraph);
                functions.push_back(std::move(fn));
            }

            auto f50Graph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto entry50 = CreateRef<Engivix::UI::GraphNode>("entry", "F_50");
            entry50->nodeType = "function_entry";
            entry50->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            
            auto print50 = CreateRef<Engivix::UI::GraphNode>("print", "Print String");
            print50->nodeType = "print_string";
            print50->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* strPin = print50->addInputPin("In String", Engivix::UI::PinType::String);
            strPin->defaultValue = "Reached F_50";
            print50->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            
            f50Graph->addNode(entry50);
            f50Graph->addNode(print50);
            f50Graph->addLink(entry50->findOutputPin("Exec"), print50->findInputPin("Exec"));
            BlueprintFunction fn50;
            fn50.Name = "F_50";
            fn50.Graph = CompileGraph(f50Graph);
            functions.push_back(std::move(fn50));

            // Create Event graph calling F_0
            auto eventGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto startNode = CreateRef<Engivix::UI::GraphNode>("event", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto callF0 = CreateRef<Engivix::UI::GraphNode>("callF0", "F_0");
            callF0->nodeType = "function_call";
            callF0->addInputPin("Exec", Engivix::UI::PinType::Execution);
            callF0->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            eventGraph->addNode(startNode);
            eventGraph->addNode(callF0);
            eventGraph->addLink(startNode->findOutputPin("Exec"), callF0->findInputPin("Exec"));

            printCount = 0;
            auto rtEvent = CompileGraph(eventGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtEvent.get(), {}, functions);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);
            attachLog(ctx);
            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
            EXPECT_EQ(printCount, 1);
        }

        // 3. Test Loop with 500 Iterations
        {
            auto loopGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            
            auto startNode = CreateRef<Engivix::UI::GraphNode>("event", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto loopNode = CreateRef<Engivix::UI::GraphNode>("loop", "For Loop");
            loopNode->nodeType = "for_loop";
            loopNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* firstPin = loopNode->addInputPin("FirstIndex", Engivix::UI::PinType::Integer);
            firstPin->defaultValue = "1";
            auto* lastPin = loopNode->addInputPin("LastIndex", Engivix::UI::PinType::Integer);
            lastPin->defaultValue = "500";
            loopNode->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
            loopNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

            auto printNode = CreateRef<Engivix::UI::GraphNode>("print", "Print String");
            printNode->nodeType = "print_string";
            printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::String);
            strPin->defaultValue = "Loop";
            printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            loopGraph->addNode(startNode);
            loopGraph->addNode(loopNode);
            loopGraph->addNode(printNode);

            loopGraph->addLink(startNode->findOutputPin("Exec"), loopNode->findInputPin("Exec"));
            loopGraph->addLink(loopNode->findOutputPin("LoopBody"), printNode->findInputPin("Exec"));

            printCount = 0;
            auto rtLoop = CompileGraph(loopGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtLoop.get());
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);
            attachLog(ctx);
            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
            EXPECT_EQ(printCount, 500);
        }
    }

    TEST(BlueprintDebuggerTests, TimerDeltaEvaluation) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // Create a custom print/value evaluation node linked to timer_delta
        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* strPin = printNode->addInputPin("In String", Engivix::UI::PinType::Float);
        printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // Create timer_delta node
        auto deltaNode = CreateRef<Engivix::UI::GraphNode>("delta_node", "Get World Delta Seconds");
        deltaNode->nodeType = "timer_delta";
        auto* valuePin = deltaNode->addOutputPin("Value", Engivix::UI::PinType::Float);

        graph->addNode(printNode);
        graph->addNode(deltaNode);

        // Link timer_delta to print input pin
        graph->addLink(valuePin, strPin);

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);
        
        // Assert initial/default delta time
        BPVariant resultDefault = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, FindIRNode(*ir, printNode->id), "In String");
        EXPECT_NEAR(std::get<float>(resultDefault), 0.016f, 0.0001f);

        // Step fiber with a different delta time
        BlueprintFiberVM::StepFiber(ctx, *ir, 0.033f); // 30 FPS equivalent
        
        // Evaluate input pin again and check that it evaluates to the stepped delta time!
        BPVariant result30fps = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, FindIRNode(*ir, printNode->id), "In String");
        EXPECT_NEAR(std::get<float>(result30fps), 0.033f, 0.0001f);

        // Step fiber with 120 FPS delta time
        BlueprintFiberVM::StepFiber(ctx, *ir, 0.008f);
        BPVariant result120fps = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, FindIRNode(*ir, printNode->id), "In String");
        EXPECT_NEAR(std::get<float>(result120fps), 0.008f, 0.0001f);
    }

    TEST(BlueprintDebuggerTests, AsyncGetLocationAndSetLocationZeroFrameStall) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        // 1. Begin Play Event
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        // 2. Pure Get Location Node
        auto getLocNode = CreateRef<Engivix::UI::GraphNode>("get_loc_node", "Get Location");
        getLocNode->nodeType = "entity_get_location";
        getLocNode->isPure = true;
        getLocNode->addInputPin("Target", Engivix::UI::PinType::Object);
        auto* getOutLocPin = getLocNode->addOutputPin("Location", Engivix::UI::PinType::Vector3);

        // 3. Set Location Node
        auto setLocNode = CreateRef<Engivix::UI::GraphNode>("set_loc_node", "Set Location");
        setLocNode->nodeType = "entity_set_location";
        setLocNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setLocNode->addInputPin("Target", Engivix::UI::PinType::Object);
        auto* setInLocPin = setLocNode->addInputPin("Location", Engivix::UI::PinType::Vector3);
        setLocNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(getLocNode);
        graph->addNode(setLocNode);

        // Connect Event -> SetLocation, and GetLocation -> SetLocation.Location
        graph->addLink(eventNode->findOutputPin("Exec"), setLocNode->findInputPin("Exec"));
        graph->addLink(getOutLocPin, setInLocPin);

        auto scene = std::make_shared<Scene>();
        Entity owner = scene->CreateEntity();
        owner.GetComponent<TransformComponent>().Translation = glm::vec3(42.0f, 84.0f, 126.0f);

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir, owner, scene.get());

        // Execute synchronously with zero frame stall
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

        // Verify SetLocation completed using the immediately evaluated GetLocation
        EXPECT_NEAR(owner.GetComponent<TransformComponent>().Translation.x, 42.0f, 0.001f);
        EXPECT_NEAR(owner.GetComponent<TransformComponent>().Translation.y, 84.0f, 0.001f);
        EXPECT_NEAR(owner.GetComponent<TransformComponent>().Translation.z, 126.0f, 0.001f);
    }

    TEST(BlueprintDebuggerTests, AsyncExecutionStopSafelyCancelsPendingCommands) {
        auto scene = std::make_shared<Scene>();
        Entity owner = scene->CreateEntity();

        // Pause on breakpoint and verify Stop cleanly clears execution/pause state
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto printNode = CreateRef<Engivix::UI::GraphNode>("print_node", "Print String");
        printNode->nodeType = "print_string";
        printNode->hasBreakpoint = true;
        printNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        printNode->addInputPin("In String", Engivix::UI::PinType::String);
        printNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(printNode);
        graph->addLink(eventNode->findOutputPin("Exec"), printNode->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir, owner, scene.get());

        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
        EXPECT_TRUE(ctx.IsPaused);

        BlueprintFiberVM::Stop(ctx);

        EXPECT_FALSE(ctx.IsExecuting);
        EXPECT_FALSE(ctx.IsPaused);
        EXPECT_TRUE(ctx.StopRequested);
    }

    TEST(BlueprintDebuggerTests, ConcurrentResumptionsSerializedSafely) {
        auto scene = std::make_shared<Scene>();
        Entity owner = scene->CreateEntity();

        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_node", "Begin Play");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto setNode1 = CreateRef<Engivix::UI::GraphNode>("set_node1", "Set Var");
        setNode1->nodeType = "set_var";
        setNode1->title = "Counter";
        setNode1->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setNode1->addInputPin("Value", Engivix::UI::PinType::Float);
        valPin->defaultValue = "10.0";
        setNode1->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(setNode1);
        graph->addLink(eventNode->findOutputPin("Exec"), setNode1->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        std::vector<BlueprintVariable> vars = {
            BlueprintVariable{ UUID(), "Counter", BlueprintVariableType::Float, "0.0" }
        };
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
        ASSERT_NE(ir, nullptr);

        // Execute and step independent fiber contexts across worker threads sharing the immutable IR
        std::vector<std::thread> threads;
        std::atomic<int> completedCount{0};
        for (int i = 0; i < 8; ++i) {
            threads.emplace_back([&ir, owner, &scene, &completedCount]() {
                auto ctx = BlueprintFiberVM::CreateContext(*ir, owner, scene.get());
                BlueprintFiberVM::RegisterFiberContext(&ctx, ir.get());
                auto status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
                BlueprintFiberVM::StepFiber(ctx, *ir, 0.016f);
                BlueprintFiberVM::UnregisterFiberContext(ctx.FiberId);
                if (status == EFiberStatus::Completed &&
                    std::abs(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, "Counter", 0.0f)) - 10.0f) < 1e-4f) {
                    completedCount.fetch_add(1, std::memory_order_relaxed);
                }
            });
        }
        for (auto& t : threads) {
            t.join();
        }
        EXPECT_EQ(completedCount.load(), 8);
    }

    TEST(BlueprintDebuggerTests, ForEachLoop_ArrayMutationDoesNotOutOfBounds) {
        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("event_begin_play", "Event BeginPlay");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto forEachNode = CreateRef<Engivix::UI::GraphNode>("for_each", "For Each Loop");
        forEachNode->nodeType = "array_foreach";
        forEachNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        forEachNode->addInputPin("Array", Engivix::UI::PinType::Array);
        forEachNode->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        forEachNode->addOutputPin("Item", Engivix::UI::PinType::String);
        forEachNode->addOutputPin("Index", Engivix::UI::PinType::Integer);
        forEachNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

        auto clearNode = CreateRef<Engivix::UI::GraphNode>("clear_node", "Array Clear");
        clearNode->nodeType = "array_clear";
        clearNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        clearNode->addInputPin("Array", Engivix::UI::PinType::Array);
        clearNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto setCompleted = CreateRef<Engivix::UI::GraphNode>("set_completed", "Set Completed");
        setCompleted->nodeType = "set_var";
        setCompleted->title = "CompletedRan";
        setCompleted->variableId = "CompletedRan";
        setCompleted->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto valPin = setCompleted->addInputPin("Value", Engivix::UI::PinType::Boolean);
        valPin->defaultValue = "true";
        setCompleted->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(forEachNode);
        graph->addNode(clearNode);
        graph->addNode(setCompleted);

        graph->addLink(eventNode->findOutputPin("Exec"), forEachNode->findInputPin("Exec"));
        graph->addLink(forEachNode->findOutputPin("LoopBody"), clearNode->findInputPin("Exec"));
        graph->addLink(forEachNode->findOutputPin("Completed"), setCompleted->findInputPin("Exec"));

        // Connect variable to Array pins
        auto getArrNode = CreateRef<Engivix::UI::GraphNode>("get_arr", "Get MyArr");
        getArrNode->nodeType = "get_var";
        getArrNode->title = "MyArr";
        getArrNode->variableId = "MyArr";
        getArrNode->addOutputPin("Value", Engivix::UI::PinType::Array);
        graph->addNode(getArrNode);

        graph->addLink(getArrNode->findOutputPin("Value"), forEachNode->findInputPin("Array"));
        graph->addLink(getArrNode->findOutputPin("Value"), clearNode->findInputPin("Array"));

        auto rtGraph = CompileGraph(graph);
        std::vector<BlueprintVariable> vars = {
            BlueprintVariable{ UUID(), "MyArr", BlueprintVariableType::String, "" },
            BlueprintVariable{ UUID(), "CompletedRan", BlueprintVariableType::Bool, "false" }
        };
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);

        auto bpArray = std::make_shared<BPArray>();
        bpArray->elements.push_back(std::string("Item0"));
        bpArray->elements.push_back(std::string("Item1"));
        bpArray->elements.push_back(std::string("Item2"));

        BlueprintFiberVM::SetVariable(ctx, *ir, "MyArr", bpArray);
        BlueprintFiberVM::SetVariable(ctx, *ir, "CompletedRan", false);

        // Execute: iteration 0 executes, clears array, iteration 1 must not out-of-bounds crash, routes to Completed
        BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

        EXPECT_TRUE(std::get<bool>(BlueprintFiberVM::GetVariable(ctx, *ir, "CompletedRan", false)));
        EXPECT_EQ(bpArray->elements.size(), 0);
    }

    TEST(BlueprintDebuggerTests, ThreadSafetyAndRacesRegression) {
        auto scene = std::make_shared<Scene>();
        Entity owner = scene->CreateEntity();
        auto& tagComp = owner.AddComponent<GameplayTagComponent>();
        tagComp.AddTag(GameplayTagsManager::Get().RequestGameplayTag("Combat.Attack"));

        auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
        auto evNode = CreateRef<Engivix::UI::GraphNode>("ev", "Begin Play");
        evNode->nodeType = "event_begin_play";
        evNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto tagNode = CreateRef<Engivix::UI::GraphNode>("tag_query", "Has Tag");
        tagNode->nodeType = "tag_has_tag";
        tagNode->addInputPin("Tag", Engivix::UI::PinType::String)->defaultValue = "Combat.Attack";
        tagNode->addOutputPin("ReturnValue", Engivix::UI::PinType::Boolean);

        auto shuffleNode = CreateRef<Engivix::UI::GraphNode>("shuffle", "Array Shuffle");
        shuffleNode->nodeType = "array_shuffle";
        shuffleNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* getArr = CreateRef<Engivix::UI::GraphNode>("get_arr", "Get TestArr").get();
        (void)getArr;

        auto getArrNode = CreateRef<Engivix::UI::GraphNode>("get_arr", "Get TestArr");
        getArrNode->nodeType = "get_var";
        getArrNode->title = "TestArr";
        getArrNode->addOutputPin("Value", Engivix::UI::PinType::String);

        shuffleNode->addInputPin("Array", Engivix::UI::PinType::Array);
        shuffleNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto setHasTag = CreateRef<Engivix::UI::GraphNode>("set_tag", "Set HasTag");
        setHasTag->nodeType = "set_var";
        setHasTag->title = "HasTag";
        setHasTag->addInputPin("Exec", Engivix::UI::PinType::Execution);
        setHasTag->addInputPin("Value", Engivix::UI::PinType::Boolean);
        setHasTag->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        graph->addNode(evNode);
        graph->addNode(tagNode);
        graph->addNode(getArrNode);
        graph->addNode(shuffleNode);
        graph->addNode(setHasTag);
        graph->addLink(evNode->findOutputPin("Exec"), shuffleNode->findInputPin("Exec"));
        graph->addLink(shuffleNode->findOutputPin("Exec"), setHasTag->findInputPin("Exec"));
        graph->addLink(getArrNode->findOutputPin("Value"), shuffleNode->findInputPin("Array"));
        graph->addLink(tagNode->findOutputPin("ReturnValue"), setHasTag->findInputPin("Value"));

        auto rtGraph = CompileGraph(graph);
        std::vector<BlueprintVariable> vars = {
            BlueprintVariable{ UUID(), "TestArr", BlueprintVariableType::String, "" },
            BlueprintVariable{ UUID(), "HasTag", BlueprintVariableType::Bool, "false" }
        };
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
        ASSERT_NE(ir, nullptr);

        // Run parallel ExecutionContexts sharing the immutable IR safely
        std::vector<std::thread> workers;
        for (int t = 0; t < 4; ++t) {
            workers.emplace_back([&ir, owner, &scene]() {
                auto ctx = BlueprintFiberVM::CreateContext(*ir, owner, scene.get());
                auto arr = std::make_shared<BPArray>();
                for (int i = 0; i < 20; ++i) arr->elements.push_back(i);
                BlueprintFiberVM::SetVariable(ctx, *ir, "TestArr", arr);
                for (int i = 0; i < 10; ++i) {
                    BlueprintFiberVM::StepFiber(ctx, *ir, 0.016f + 0.001f * (i % 5));
                    BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
                    EXPECT_TRUE(std::get<bool>(BlueprintFiberVM::GetVariable(ctx, *ir, "HasTag", false)));
                }
            });
        }
        for (auto& th : workers) {
            th.join();
        }

        SUCCEED();
    }

    TEST(BlueprintDebuggerTests, RecursionCap_LoopBreak_UniqueKeys_CustomEvent) {
        // 1. Enforce shared kMaxCallStackDepth on Exec FunctionCall
        {
            auto fGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto entry = CreateRef<Engivix::UI::GraphNode>("entry", "RecurseFunc");
            entry->nodeType = "function_entry";
            entry->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto callNode = CreateRef<Engivix::UI::GraphNode>("call", "RecurseFunc");
            callNode->nodeType = "function_call";
            callNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
            callNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            fGraph->addNode(entry);
            fGraph->addNode(callNode);
            fGraph->addLink(entry->findOutputPin("Exec"), callNode->findInputPin("Exec"));

            std::vector<BlueprintFunction> funcs;
            funcs.push_back(BlueprintFunction{"RecurseFunc", {}, {}, {}, CompileGraph(fGraph)});

            auto startGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto startNode = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto initialCall = CreateRef<Engivix::UI::GraphNode>("init_call", "RecurseFunc");
            initialCall->nodeType = "function_call";
            initialCall->addInputPin("Exec", Engivix::UI::PinType::Execution);
            initialCall->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            startGraph->addNode(startNode);
            startGraph->addNode(initialCall);
            startGraph->addLink(startNode->findOutputPin("Exec"), initialCall->findInputPin("Exec"));

            auto rtStart = CompileGraph(startGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtStart.get(), {}, funcs);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            EXPECT_NO_THROW(BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play"));
            EXPECT_LE(ctx.CallStack.size(), BlueprintFiberVM::kMaxCallStackDepth);
        }

        // 2. Enforce shared kMaxCallStackDepth on CallCustomEvent
        {
            auto eventGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto customEv = CreateRef<Engivix::UI::GraphNode>("cev", "RecurseCustomEv");
            customEv->nodeType = "custom_event";
            customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto callCust = CreateRef<Engivix::UI::GraphNode>("call_cev", "Call Custom Event");
            callCust->nodeType = "call_custom_event";
            callCust->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* evNamePin = callCust->addInputPin("EventName", Engivix::UI::PinType::String);
            evNamePin->defaultValue = "RecurseCustomEv";
            callCust->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            eventGraph->addNode(customEv);
            eventGraph->addNode(callCust);
            eventGraph->addLink(customEv->findOutputPin("Exec"), callCust->findInputPin("Exec"));

            // Start by calling RecurseCustomEv
            auto startNode = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto initCallCust = CreateRef<Engivix::UI::GraphNode>("init_call", "Call Custom Event");
            initCallCust->nodeType = "call_custom_event";
            initCallCust->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* initEvPin = initCallCust->addInputPin("EventName", Engivix::UI::PinType::String);
            initEvPin->defaultValue = "RecurseCustomEv";
            initCallCust->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            eventGraph->addNode(startNode);
            eventGraph->addNode(initCallCust);
            eventGraph->addLink(startNode->findOutputPin("Exec"), initCallCust->findInputPin("Exec"));

            auto rtGraph = CompileGraph(eventGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            EXPECT_NO_THROW(BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play"));
            EXPECT_LE(ctx.CallStack.size(), BlueprintFiberVM::kMaxCallStackDepth);
        }

        // 3. ForLoopWithBreak pops all inner LoopFrames on break
        {
            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            start->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto outer = CreateRef<Engivix::UI::GraphNode>("outer_loop", "ForLoop With Break");
            outer->nodeType = "for_loop_with_break";
            outer->addInputPin("Exec", Engivix::UI::PinType::Execution);
            outer->addInputPin("Break", Engivix::UI::PinType::Execution);
            auto* oFirst = outer->addInputPin("FirstIndex", Engivix::UI::PinType::Integer);
            oFirst->defaultValue = "0";
            auto* oLast = outer->addInputPin("LastIndex", Engivix::UI::PinType::Integer);
            oLast->defaultValue = "5";
            outer->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
            outer->addOutputPin("Index", Engivix::UI::PinType::Integer);
            outer->addOutputPin("Completed", Engivix::UI::PinType::Execution);

            auto inner = CreateRef<Engivix::UI::GraphNode>("inner_loop", "For Loop");
            inner->nodeType = "for_loop";
            inner->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* iFirst = inner->addInputPin("FirstIndex", Engivix::UI::PinType::Integer);
            iFirst->defaultValue = "0";
            auto* iLast = inner->addInputPin("LastIndex", Engivix::UI::PinType::Integer);
            iLast->defaultValue = "5";
            inner->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
            inner->addOutputPin("Index", Engivix::UI::PinType::Integer);
            inner->addOutputPin("Completed", Engivix::UI::PinType::Execution);

            // Connect Start -> Outer
            graph->addNode(start);
            graph->addNode(outer);
            graph->addNode(inner);
            graph->addLink(start->findOutputPin("Exec"), outer->findInputPin("Exec"));
            // Outer LoopBody -> Inner Exec
            graph->addLink(outer->findOutputPin("LoopBody"), inner->findInputPin("Exec"));
            // Inner LoopBody -> Outer Break (inner loop breaks the outer loop on its first iteration)
            graph->addLink(inner->findOutputPin("LoopBody"), outer->findInputPin("Break"));

            // Outer Completed -> SetVariable "OuterDone" = true
            auto setDone = CreateRef<Engivix::UI::GraphNode>("set_done", "Set Done");
            setDone->nodeType = "set_var";
            setDone->variableId = "OuterDone";
            setDone->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* valPin = setDone->addInputPin("Value", Engivix::UI::PinType::Boolean);
            valPin->defaultValue = "true";
            setDone->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            graph->addNode(setDone);
            graph->addLink(outer->findOutputPin("Completed"), setDone->findInputPin("Exec"));

            auto rtGraph = CompileGraph(graph);
            std::vector<BlueprintVariable> vars = {
                BlueprintVariable{ UUID(), "OuterDone", BlueprintVariableType::Bool, "false" }
            };
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

            EXPECT_TRUE(std::get<bool>(BlueprintFiberVM::GetVariable(ctx, *ir, "OuterDone", false)));
            // Crucial: All loop frames (both outer AND inner) must be popped from LoopStack!
            EXPECT_TRUE(ctx.LoopStack.empty());
        }

        // 4. ForLoop keys index by node->Id (collisions across loops with identical titles)
        {
            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            start->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto loop1 = CreateRef<Engivix::UI::GraphNode>("loop_id_1", "For Loop");
            loop1->nodeType = "for_loop";
            loop1->addInputPin("Exec", Engivix::UI::PinType::Execution);
            loop1->addInputPin("FirstIndex", Engivix::UI::PinType::Integer)->defaultValue = "10";
            loop1->addInputPin("LastIndex", Engivix::UI::PinType::Integer)->defaultValue = "10";
            loop1->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
            loop1->addOutputPin("Index", Engivix::UI::PinType::Integer);
            loop1->addOutputPin("Completed", Engivix::UI::PinType::Execution);

            auto loop2 = CreateRef<Engivix::UI::GraphNode>("loop_id_2", "For Loop");
            loop2->nodeType = "for_loop";
            loop2->addInputPin("Exec", Engivix::UI::PinType::Execution);
            loop2->addInputPin("FirstIndex", Engivix::UI::PinType::Integer)->defaultValue = "20";
            loop2->addInputPin("LastIndex", Engivix::UI::PinType::Integer)->defaultValue = "20";
            loop2->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
            loop2->addOutputPin("Index", Engivix::UI::PinType::Integer);
            loop2->addOutputPin("Completed", Engivix::UI::PinType::Execution);

            graph->addNode(start);
            graph->addNode(loop1);
            graph->addNode(loop2);
            // Start -> Loop1 -> Loop2
            graph->addLink(start->findOutputPin("Exec"), loop1->findInputPin("Exec"));
            graph->addLink(loop1->findOutputPin("Completed"), loop2->findInputPin("Exec"));

            auto rtGraph = CompileGraph(graph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

            // Loop 1 should have had index 10, Loop 2 should have had index 20, keyed by their node IDs
            ASSERT_TRUE(ctx.LastReturnValues.count("loop_id_1_Index") > 0);
            ASSERT_TRUE(ctx.LastReturnValues.count("loop_id_2_Index") > 0);
            EXPECT_EQ(std::get<int>(ctx.LastReturnValues["loop_id_1_Index"]), 10);
            EXPECT_EQ(std::get<int>(ctx.LastReturnValues["loop_id_2_Index"]), 20);
        }

        // 5. Dedicated HandleCustomEvent execution and argument forwarding
        {
            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

            // Custom event: OnDamage(DamageAmount: Float)
            auto customEv = CreateRef<Engivix::UI::GraphNode>("cev_damage", "OnDamage");
            customEv->nodeType = "custom_event";
            customEv->addOutputPin("Exec", Engivix::UI::PinType::Execution);
            customEv->addOutputPin("DamageAmount", Engivix::UI::PinType::Float);

            // Set Health = DamageAmount
            auto setVar = CreateRef<Engivix::UI::GraphNode>("set_health", "Set Health");
            setVar->nodeType = "set_var";
            setVar->variableId = "Health";
            setVar->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setVar->addInputPin("Value", Engivix::UI::PinType::Float);
            setVar->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            graph->addNode(customEv);
            graph->addNode(setVar);
            graph->addLink(customEv->findOutputPin("Exec"), setVar->findInputPin("Exec"));
            graph->addLink(customEv->findOutputPin("DamageAmount"), setVar->findInputPin("Value"));

            // Caller: Begin Play -> CallCustomEvent("OnDamage", DamageAmount = 75.0f)
            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            start->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto callCust = CreateRef<Engivix::UI::GraphNode>("call_damage", "Call Custom Event");
            callCust->nodeType = "call_custom_event";
            callCust->addInputPin("Exec", Engivix::UI::PinType::Execution);
            callCust->addInputPin("EventName", Engivix::UI::PinType::String)->defaultValue = "OnDamage";
            callCust->addInputPin("DamageAmount", Engivix::UI::PinType::Float)->defaultValue = "75.0";
            callCust->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            graph->addNode(start);
            graph->addNode(callCust);
            graph->addLink(start->findOutputPin("Exec"), callCust->findInputPin("Exec"));

            auto rtGraph = CompileGraph(graph);
            std::vector<BlueprintVariable> vars = {
                BlueprintVariable{ UUID(), "Health", BlueprintVariableType::Float, "100.0" }
            };
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, "Health", 0.0f)), 75.0f);
        }
    }

    TEST(BlueprintDebuggerTests, SequenceDelayIsolation_ResetFlowLeaks_TimelineOvershoot) {
        // 1. Sequence + Delay does NOT stall sibling branches
        {
            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            start->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto seq = CreateRef<Engivix::UI::GraphNode>("seq", "Sequence");
            seq->nodeType = "sequence";
            seq->addInputPin("Exec", Engivix::UI::PinType::Execution);
            auto* then0 = seq->addOutputPin("Then 0", Engivix::UI::PinType::Execution);
            auto* then1 = seq->addOutputPin("Then 1", Engivix::UI::PinType::Execution);

            // Then 0 -> Delay (1.0s) -> SetVariable "Branch0_Done" = true
            auto delay = CreateRef<Engivix::UI::GraphNode>("delay", "Delay");
            delay->nodeType = "timer_delay";
            delay->addInputPin("Exec", Engivix::UI::PinType::Execution);
            delay->addInputPin("Duration", Engivix::UI::PinType::Float)->defaultValue = "1.0";
            delay->addOutputPin("Completed", Engivix::UI::PinType::Execution);

            auto set0 = CreateRef<Engivix::UI::GraphNode>("set0", "Set Branch0_Done");
            set0->nodeType = "set_var";
            set0->variableId = "Branch0_Done";
            set0->addInputPin("Exec", Engivix::UI::PinType::Execution);
            set0->addInputPin("Value", Engivix::UI::PinType::Boolean)->defaultValue = "true";
            set0->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            // Then 1 -> SetVariable "Branch1_Done" = true
            auto set1 = CreateRef<Engivix::UI::GraphNode>("set1", "Set Branch1_Done");
            set1->nodeType = "set_var";
            set1->variableId = "Branch1_Done";
            set1->addInputPin("Exec", Engivix::UI::PinType::Execution);
            set1->addInputPin("Value", Engivix::UI::PinType::Boolean)->defaultValue = "true";
            set1->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            graph->addNode(start);
            graph->addNode(seq);
            graph->addNode(delay);
            graph->addNode(set0);
            graph->addNode(set1);

            graph->addLink(start->findOutputPin("Exec"), seq->findInputPin("Exec"));
            graph->addLink(then0, delay->findInputPin("Exec"));
            graph->addLink(delay->findOutputPin("Completed"), set0->findInputPin("Exec"));
            graph->addLink(then1, set1->findInputPin("Exec"));

            auto rtGraph = CompileGraph(graph);
            std::vector<BlueprintVariable> vars = {
                BlueprintVariable{ UUID(), "Branch0_Done", BlueprintVariableType::Bool, "false" },
                BlueprintVariable{ UUID(), "Branch1_Done", BlueprintVariableType::Bool, "false" }
            };
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            // Synchronous execute
            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

            // Crucial assertion: Sibling branch (Then 1) MUST have executed immediately on frame 0!
            EXPECT_TRUE(std::get<bool>(BlueprintFiberVM::GetVariable(ctx, *ir, "Branch1_Done", false)));
            // And Branch 0 is suspended, waiting for the 1.0s delay
            EXPECT_FALSE(std::get<bool>(BlueprintFiberVM::GetVariable(ctx, *ir, "Branch0_Done", false)));

            // Now step past the 1.0s duration
            BlueprintFiberVM::StepFiber(ctx, *ir, 1.2f);

            // Branch 0 continuation has completed!
            EXPECT_TRUE(std::get<bool>(BlueprintFiberVM::GetVariable(ctx, *ir, "Branch0_Done", false)));
        }

        // 2. ResetFlowStates() cleans up active timers and timelines
        {
            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();

            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            start->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            // Setup a timer
            auto timerNode = CreateRef<Engivix::UI::GraphNode>("set_timer", "Set Timer by Event");
            timerNode->nodeType = "timer_set";
            timerNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
            timerNode->addInputPin("Time", Engivix::UI::PinType::Float)->defaultValue = "5.0";
            timerNode->addInputPin("Looping", Engivix::UI::PinType::Boolean)->defaultValue = "true";
            timerNode->addInputPin("Event", Engivix::UI::PinType::Delegate);
            timerNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            // Setup a timeline
            auto tlNode = CreateRef<Engivix::UI::GraphNode>("my_tl", "Timeline");
            tlNode->nodeType = "timeline";
            tlNode->addInputPin("Play", Engivix::UI::PinType::Execution);
            tlNode->addInputPin("Length", Engivix::UI::PinType::Float)->defaultValue = "4.0";
            tlNode->addInputPin("Loop", Engivix::UI::PinType::Boolean)->defaultValue = "true";
            tlNode->addOutputPin("Update", Engivix::UI::PinType::Execution);

            graph->addNode(start);
            graph->addNode(timerNode);
            graph->addNode(tlNode);

            graph->addLink(start->findOutputPin("Exec"), timerNode->findInputPin("Exec"));
            graph->addLink(timerNode->findOutputPin("Exec"), tlNode->findInputPin("Play"));

            auto rtGraph = CompileGraph(graph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

            // Timers and timelines should be active
            EXPECT_FALSE(ctx.Timelines.empty());

            // Calling ResetFlowStates() must clean up all timers and timelines
            BlueprintFiberVM::ResetFlowStates(ctx);

            EXPECT_TRUE(ctx.ActiveTimers.empty());
            EXPECT_TRUE(ctx.Timelines.empty());
        }

        // 3. Timelines: std::fmod overshoot handling and sorted keyframes
        {
            // A. Keyframes sorting
            TimelineCurve curve;
            curve.Name = "Curve";
            curve.Keyframes = { {2.0f, 20.0f}, {0.0f, 0.0f}, {1.0f, 10.0f} }; // Unsorted!

            EXPECT_FLOAT_EQ(curve.Evaluate(0.5f), 5.0f);
            EXPECT_FLOAT_EQ(curve.Evaluate(1.5f), 15.0f);
            EXPECT_FLOAT_EQ(curve.Evaluate(0.0f), 0.0f);
            EXPECT_FLOAT_EQ(curve.Evaluate(2.0f), 20.0f);

            // Build dummy IR containing tl_fwd and tl_rev timeline nodes
            auto tlGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto tlFwdNode = CreateRef<Engivix::UI::GraphNode>("tl_fwd", "Timeline Fwd");
            tlFwdNode->nodeType = "timeline";
            tlFwdNode->addOutputPin("Update", Engivix::UI::PinType::Execution);
            tlFwdNode->addOutputPin("Value", Engivix::UI::PinType::Float);
            tlFwdNode->addOutputPin("SequenceTime", Engivix::UI::PinType::Float);
            tlFwdNode->addOutputPin("Direction", Engivix::UI::PinType::String);

            auto tlRevNode = CreateRef<Engivix::UI::GraphNode>("tl_rev", "Timeline Rev");
            tlRevNode->nodeType = "timeline";
            tlRevNode->addOutputPin("Update", Engivix::UI::PinType::Execution);
            tlRevNode->addOutputPin("Value", Engivix::UI::PinType::Float);
            tlRevNode->addOutputPin("SequenceTime", Engivix::UI::PinType::Float);
            tlRevNode->addOutputPin("Direction", Engivix::UI::PinType::String);

            tlGraph->addNode(tlFwdNode);
            tlGraph->addNode(tlRevNode);
            auto rtTlGraph = CompileGraph(tlGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtTlGraph.get());
            ASSERT_NE(ir, nullptr);

            const uint32_t fwdIdx = FindIRNode(*ir, "tl_fwd")->NodeIdx;
            const uint32_t revIdx = FindIRNode(*ir, "tl_rev")->NodeIdx;

            // B. Forward loop overshoot with std::fmod
            {
                auto ctx = BlueprintFiberVM::CreateContext(*ir);
                TimelineRuntimeState tlFwd;
                tlFwd.NodeId = "tl_fwd";
                tlFwd.Length = 2.0f;
                tlFwd.CurrentTime = 1.9f;
                tlFwd.IsPlaying = true;
                tlFwd.IsLooping = true;
                tlFwd.IsReversing = false;
                tlFwd.FloatCurve.Keyframes = { {0.0f, 0.0f}, {2.0f, 20.0f} };
                ctx.Timelines[fwdIdx] = tlFwd;

                BlueprintFiberVM::StepFiber(ctx, *ir, 0.3f); // 1.9 + 0.3 = 2.2 -> 2.2 % 2.0 = 0.2
                EXPECT_NEAR(ctx.Timelines[fwdIdx].CurrentTime, 0.2f, 1e-4f);
                EXPECT_TRUE(ctx.Timelines[fwdIdx].IsPlaying);
            }

            // C. Reverse loop overshoot with std::fmod
            {
                auto ctx = BlueprintFiberVM::CreateContext(*ir);
                TimelineRuntimeState tlRev;
                tlRev.NodeId = "tl_rev";
                tlRev.Length = 2.0f;
                tlRev.CurrentTime = 0.1f;
                tlRev.IsPlaying = true;
                tlRev.IsLooping = true;
                tlRev.IsReversing = true;
                tlRev.FloatCurve.Keyframes = { {0.0f, 0.0f}, {2.0f, 20.0f} };
                ctx.Timelines[revIdx] = tlRev;

                BlueprintFiberVM::StepFiber(ctx, *ir, 0.3f); // 0.1 - 0.3 = -0.2 -> 2.0 - 0.2 = 1.8
                EXPECT_NEAR(ctx.Timelines[revIdx].CurrentTime, 1.8f, 1e-4f);
                EXPECT_TRUE(ctx.Timelines[revIdx].IsPlaying);
            }
        }
    }

    TEST(BlueprintDebuggerTests, FullVec2_IsolateLocalVars_CanonicalizeVariables_NullEvalPin) {
        // 1. Full glm::vec2 support: Split pin, default values, BPVariantEqual, and math operations
        {
            // A. Split pin evaluation returns glm::vec2 (not glm::vec3)
            RuntimeGraph splitRt;
            RuntimeNode splitNode;
            splitNode.Id = "node_split";
            splitNode.NodeType = "custom";
            
            RuntimePin parentPin;
            parentPin.Id = "pin_v2";
            parentPin.Name = "InVector2";
            parentPin.Type = "Vector2";
            parentPin.IsSplit = true;
            parentPin.Direction = RuntimePinDirection::Input;
            splitNode.InputPins.push_back(parentPin);

            RuntimePin subPinX;
            subPinX.Id = "pin_v2_x";
            subPinX.Name = "X";
            subPinX.Type = "Float";
            subPinX.ParentPinId = "pin_v2";
            subPinX.IsSubPin = true;
            subPinX.DefaultValue = "12.5";
            subPinX.Direction = RuntimePinDirection::Input;
            splitNode.InputPins.push_back(subPinX);

            RuntimePin subPinY;
            subPinY.Id = "pin_v2_y";
            subPinY.Name = "Y";
            subPinY.Type = "Float";
            subPinY.ParentPinId = "pin_v2";
            subPinY.IsSubPin = true;
            subPinY.DefaultValue = "24.5";
            subPinY.Direction = RuntimePinDirection::Input;
            splitNode.InputPins.push_back(subPinY);
            splitRt.Nodes[splitNode.Id] = splitNode;

            // B. Default value parsing for Vector2 returns glm::vec2
            RuntimeNode defaultNode;
            defaultNode.Id = "node_default";
            RuntimePin defaultPin;
            defaultPin.Id = "pin_def";
            defaultPin.Name = "Position";
            defaultPin.Type = "Vector2";
            defaultPin.DefaultValue = "3.5, 7.5";
            defaultPin.Direction = RuntimePinDirection::Input;
            defaultNode.InputPins.push_back(defaultPin);
            splitRt.Nodes[defaultNode.Id] = defaultNode;

            auto splitIr = BlueprintIRBuilder::BuildFromRuntimeGraph(&splitRt);
            ASSERT_NE(splitIr, nullptr);
            auto splitCtx = BlueprintFiberVM::CreateContext(*splitIr);

            BPVariant splitVal = BlueprintFiberVM::EvaluateInputPin(splitCtx, *splitIr, FindIRNode(*splitIr, "node_split"), "InVector2");
            EXPECT_TRUE(std::holds_alternative<glm::vec2>(splitVal));
            EXPECT_FALSE(std::holds_alternative<glm::vec3>(splitVal));
            glm::vec2 v2Split = std::get<glm::vec2>(splitVal);
            EXPECT_FLOAT_EQ(v2Split.x, 12.5f);
            EXPECT_FLOAT_EQ(v2Split.y, 24.5f);

            BPVariant defVal = BlueprintFiberVM::EvaluateInputPin(splitCtx, *splitIr, FindIRNode(*splitIr, "node_default"), "Position");
            EXPECT_TRUE(std::holds_alternative<glm::vec2>(defVal));
            glm::vec2 v2Def = std::get<glm::vec2>(defVal);
            EXPECT_FLOAT_EQ(v2Def.x, 3.5f);
            EXPECT_FLOAT_EQ(v2Def.y, 7.5f);

            // C. BPVariantEquals with glm::vec2
            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto startNode = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto eqNode = CreateRef<Engivix::UI::GraphNode>("eq_node", "Equal");
            eqNode->nodeType = "math_equal";
            eqNode->addInputPin("A", Engivix::UI::PinType::Vector2)->defaultValue = "10.0, 20.0";
            eqNode->addInputPin("B", Engivix::UI::PinType::Vector2)->defaultValue = "10.0, 20.0";
            eqNode->addOutputPin("Result", Engivix::UI::PinType::Boolean);

            auto setEq = CreateRef<Engivix::UI::GraphNode>("set_eq", "Set");
            setEq->nodeType = "set_var";
            setEq->variableId = "EqResult";
            setEq->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setEq->addInputPin("Value", Engivix::UI::PinType::Boolean);

            graph->addNode(startNode);
            graph->addNode(eqNode);
            graph->addNode(setEq);

            graph->addLink(startNode->findOutputPin("Exec"), setEq->findInputPin("Exec"));
            graph->addLink(eqNode->findOutputPin("Result"), setEq->findInputPin("Value"));

            std::vector<BlueprintVariable> eqVars = {
                BlueprintVariable{ UUID(), "EqResult", BlueprintVariableType::Bool, "false" }
            };
            {
                auto rtEq = CompileGraph(graph);
                auto eqIr = BlueprintIRBuilder::BuildFromRuntimeGraph(rtEq.get(), eqVars);
                auto eqCtx = BlueprintFiberVM::CreateContext(*eqIr);
                BlueprintFiberVM::ExecuteEvent(eqCtx, *eqIr, "event_begin_play");
                EXPECT_TRUE(std::get<bool>(BlueprintFiberVM::GetVariable(eqCtx, *eqIr, "EqResult", false))); // Must be true!
            }

            // Not equal
            eqNode->findInputPin("B")->defaultValue = "10.0, 25.0";
            {
                auto rtEq = CompileGraph(graph);
                auto eqIr = BlueprintIRBuilder::BuildFromRuntimeGraph(rtEq.get(), eqVars);
                auto eqCtx = BlueprintFiberVM::CreateContext(*eqIr);
                BlueprintFiberVM::ExecuteEvent(eqCtx, *eqIr, "event_begin_play");
                EXPECT_FALSE(std::get<bool>(BlueprintFiberVM::GetVariable(eqCtx, *eqIr, "EqResult", true)));
            }

            // D. Vector2 Math operations
            auto mathGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto mathStart = CreateRef<Engivix::UI::GraphNode>("m_start", "Begin Play");
            mathStart->nodeType = "event_begin_play";
            mathStart->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto addNode = CreateRef<Engivix::UI::GraphNode>("add_node", "Add");
            addNode->nodeType = "math_add";
            addNode->addInputPin("A", Engivix::UI::PinType::Vector2)->defaultValue = "1.0, 2.0";
            addNode->addInputPin("B", Engivix::UI::PinType::Vector2)->defaultValue = "3.0, 4.0";
            addNode->addOutputPin("Result", Engivix::UI::PinType::Vector2);

            auto subNode = CreateRef<Engivix::UI::GraphNode>("sub_node", "Subtract");
            subNode->nodeType = "math_subtract";
            subNode->addInputPin("A", Engivix::UI::PinType::Vector2)->defaultValue = "5.0, 8.0";
            subNode->addInputPin("B", Engivix::UI::PinType::Vector2)->defaultValue = "2.0, 3.0";
            subNode->addOutputPin("Result", Engivix::UI::PinType::Vector2);

            auto mulNode = CreateRef<Engivix::UI::GraphNode>("mul_node", "Multiply");
            mulNode->nodeType = "math_multiply";
            mulNode->addInputPin("A", Engivix::UI::PinType::Vector2)->defaultValue = "2.0, 3.0";
            mulNode->addInputPin("B", Engivix::UI::PinType::Float)->defaultValue = "4.0";
            mulNode->addOutputPin("Result", Engivix::UI::PinType::Vector2);

            auto divNode = CreateRef<Engivix::UI::GraphNode>("div_node", "Divide");
            divNode->nodeType = "math_divide";
            divNode->addInputPin("A", Engivix::UI::PinType::Vector2)->defaultValue = "8.0, 12.0";
            divNode->addInputPin("B", Engivix::UI::PinType::Float)->defaultValue = "2.0";
            divNode->addOutputPin("Result", Engivix::UI::PinType::Vector2);

            auto setAdd = CreateRef<Engivix::UI::GraphNode>("set_add", "Set Add");
            setAdd->nodeType = "set_var";
            setAdd->variableId = "AddResult";
            setAdd->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setAdd->addInputPin("Value", Engivix::UI::PinType::Vector2);
            setAdd->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setSub = CreateRef<Engivix::UI::GraphNode>("set_sub", "Set Sub");
            setSub->nodeType = "set_var";
            setSub->variableId = "SubResult";
            setSub->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setSub->addInputPin("Value", Engivix::UI::PinType::Vector2);
            setSub->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setMul = CreateRef<Engivix::UI::GraphNode>("set_mul", "Set Mul");
            setMul->nodeType = "set_var";
            setMul->variableId = "MulResult";
            setMul->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setMul->addInputPin("Value", Engivix::UI::PinType::Vector2);
            setMul->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setDiv = CreateRef<Engivix::UI::GraphNode>("set_div", "Set Div");
            setDiv->nodeType = "set_var";
            setDiv->variableId = "DivResult";
            setDiv->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setDiv->addInputPin("Value", Engivix::UI::PinType::Vector2);

            mathGraph->addNode(mathStart);
            mathGraph->addNode(addNode);
            mathGraph->addNode(subNode);
            mathGraph->addNode(mulNode);
            mathGraph->addNode(divNode);
            mathGraph->addNode(setAdd);
            mathGraph->addNode(setSub);
            mathGraph->addNode(setMul);
            mathGraph->addNode(setDiv);

            mathGraph->addLink(mathStart->findOutputPin("Exec"), setAdd->findInputPin("Exec"));
            mathGraph->addLink(setAdd->findOutputPin("Exec"), setSub->findInputPin("Exec"));
            mathGraph->addLink(setSub->findOutputPin("Exec"), setMul->findInputPin("Exec"));
            mathGraph->addLink(setMul->findOutputPin("Exec"), setDiv->findInputPin("Exec"));

            mathGraph->addLink(addNode->findOutputPin("Result"), setAdd->findInputPin("Value"));
            mathGraph->addLink(subNode->findOutputPin("Result"), setSub->findInputPin("Value"));
            mathGraph->addLink(mulNode->findOutputPin("Result"), setMul->findInputPin("Value"));
            mathGraph->addLink(divNode->findOutputPin("Result"), setDiv->findInputPin("Value"));

            auto rtMath = CompileGraph(mathGraph);
            std::vector<BlueprintVariable> mathVars = {
                BlueprintVariable{ UUID(), "AddResult", BlueprintVariableType::Vector3, "" },
                BlueprintVariable{ UUID(), "SubResult", BlueprintVariableType::Vector3, "" },
                BlueprintVariable{ UUID(), "MulResult", BlueprintVariableType::Vector3, "" },
                BlueprintVariable{ UUID(), "DivResult", BlueprintVariableType::Vector3, "" }
            };
            auto mathIr = BlueprintIRBuilder::BuildFromRuntimeGraph(rtMath.get(), mathVars);
            ASSERT_NE(mathIr, nullptr);
            auto mathCtx = BlueprintFiberVM::CreateContext(*mathIr);
            BlueprintFiberVM::ExecuteEvent(mathCtx, *mathIr, "event_begin_play");

            glm::vec2 addV = std::get<glm::vec2>(BlueprintFiberVM::GetVariable(mathCtx, *mathIr, "AddResult"));
            EXPECT_FLOAT_EQ(addV.x, 4.0f);
            EXPECT_FLOAT_EQ(addV.y, 6.0f);

            glm::vec2 subV = std::get<glm::vec2>(BlueprintFiberVM::GetVariable(mathCtx, *mathIr, "SubResult"));
            EXPECT_FLOAT_EQ(subV.x, 3.0f);
            EXPECT_FLOAT_EQ(subV.y, 5.0f);

            glm::vec2 mulV = std::get<glm::vec2>(BlueprintFiberVM::GetVariable(mathCtx, *mathIr, "MulResult"));
            EXPECT_FLOAT_EQ(mulV.x, 8.0f);
            EXPECT_FLOAT_EQ(mulV.y, 12.0f);

            glm::vec2 divV = std::get<glm::vec2>(BlueprintFiberVM::GetVariable(mathCtx, *mathIr, "DivResult"));
            EXPECT_FLOAT_EQ(divV.x, 4.0f);
            EXPECT_FLOAT_EQ(divV.y, 6.0f);
        }

        // 2. Isolate LocalVars: member set_var does not clobber LocalVars and vice versa
        {
            auto fGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto entry = CreateRef<Engivix::UI::GraphNode>("fn_entry", "MyFunction");
            entry->nodeType = "function_entry";
            entry->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setMember = CreateRef<Engivix::UI::GraphNode>("set_member", "Score");
            setMember->nodeType = "set_var";
            setMember->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setMember->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "500";
            setMember->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setLocal = CreateRef<Engivix::UI::GraphNode>("set_local", "Score");
            setLocal->nodeType = "set_local_var";
            setLocal->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setLocal->addInputPin("Value", Engivix::UI::PinType::Integer)->defaultValue = "250";
            setLocal->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto getLocal = CreateRef<Engivix::UI::GraphNode>("get_local", "Score");
            getLocal->nodeType = "get_local_var";
            getLocal->addOutputPin("Value", Engivix::UI::PinType::Integer);

            auto getMember = CreateRef<Engivix::UI::GraphNode>("get_member", "Score");
            getMember->nodeType = "get_var";
            getMember->addOutputPin("Value", Engivix::UI::PinType::Integer);

            auto obsLocal = CreateRef<Engivix::UI::GraphNode>("obs_local", "ObservedLocalScore");
            obsLocal->nodeType = "set_var";
            obsLocal->addInputPin("Exec", Engivix::UI::PinType::Execution);
            obsLocal->addInputPin("Value", Engivix::UI::PinType::Integer);
            obsLocal->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto obsMember = CreateRef<Engivix::UI::GraphNode>("obs_member", "ObservedMemberScore");
            obsMember->nodeType = "set_var";
            obsMember->addInputPin("Exec", Engivix::UI::PinType::Execution);
            obsMember->addInputPin("Value", Engivix::UI::PinType::Integer);
            obsMember->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            fGraph->addNode(entry);
            fGraph->addNode(setMember);
            fGraph->addNode(setLocal);
            fGraph->addNode(getLocal);
            fGraph->addNode(getMember);
            fGraph->addNode(obsLocal);
            fGraph->addNode(obsMember);

            fGraph->addLink(entry->findOutputPin("Exec"), setMember->findInputPin("Exec"));
            fGraph->addLink(setMember->findOutputPin("Exec"), setLocal->findInputPin("Exec"));
            fGraph->addLink(setLocal->findOutputPin("Exec"), obsLocal->findInputPin("Exec"));
            fGraph->addLink(obsLocal->findOutputPin("Exec"), obsMember->findInputPin("Exec"));
            fGraph->addLink(getLocal->findOutputPin("Value"), obsLocal->findInputPin("Value"));
            fGraph->addLink(getMember->findOutputPin("Value"), obsMember->findInputPin("Value"));

            BlueprintFunction fn;
            fn.Name = "MyFunction";
            fn.LocalVariables = { BlueprintVariable{ UUID(), "Score", BlueprintVariableType::Int, "100" } };
            fn.Graph = CompileGraph(fGraph);

            auto mainGraph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto startNode = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            startNode->nodeType = "event_begin_play";
            startNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto callFn = CreateRef<Engivix::UI::GraphNode>("call_fn", "MyFunction");
            callFn->nodeType = "function_call";
            callFn->addInputPin("Exec", Engivix::UI::PinType::Execution);
            callFn->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            mainGraph->addNode(startNode);
            mainGraph->addNode(callFn);
            mainGraph->addLink(startNode->findOutputPin("Exec"), callFn->findInputPin("Exec"));

            std::vector<BlueprintVariable> memberVars = {
                BlueprintVariable{ UUID(), "Score", BlueprintVariableType::Int, "0" },
                BlueprintVariable{ UUID(), "ObservedLocalScore", BlueprintVariableType::Int, "0" },
                BlueprintVariable{ UUID(), "ObservedMemberScore", BlueprintVariableType::Int, "0" }
            };
            auto rtMain = CompileGraph(mainGraph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtMain.get(), memberVars, { fn });
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");

            EXPECT_EQ(std::get<int>(BlueprintFiberVM::GetVariable(ctx, *ir, "Score", 0)), 500);
            EXPECT_EQ(std::get<int>(BlueprintFiberVM::GetVariable(ctx, *ir, "ObservedLocalScore", 0)), 250);
            EXPECT_EQ(std::get<int>(BlueprintFiberVM::GetVariable(ctx, *ir, "ObservedMemberScore", 0)), 500);
        }

        // 3. Canonicalize variable keys: Name/ID keys map to the same dense IR slot
        {
            UUID healthUuid(999999ULL);
            std::string healthIdStr = std::to_string(static_cast<uint64_t>(healthUuid));

            auto graph = Engivix::CreateRef<Engivix::UI::Graph>();
            auto start = CreateRef<Engivix::UI::GraphNode>("start", "Begin Play");
            start->nodeType = "event_begin_play";
            start->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setById = CreateRef<Engivix::UI::GraphNode>("set_by_id", "PlayerHealth");
            setById->nodeType = "set_var";
            setById->variableId = healthIdStr;
            setById->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setById->addInputPin("Value", Engivix::UI::PinType::Float)->defaultValue = "80.0";
            setById->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            auto setByName = CreateRef<Engivix::UI::GraphNode>("set_by_name", "PlayerHealth");
            setByName->nodeType = "set_var";
            setByName->addInputPin("Exec", Engivix::UI::PinType::Execution);
            setByName->addInputPin("Value", Engivix::UI::PinType::Float)->defaultValue = "60.0";
            setByName->addOutputPin("Exec", Engivix::UI::PinType::Execution);

            graph->addNode(start);
            graph->addNode(setById);
            graph->addNode(setByName);
            graph->addLink(start->findOutputPin("Exec"), setById->findInputPin("Exec"));

            std::vector<BlueprintVariable> vars = {
                BlueprintVariable{ healthUuid, "PlayerHealth", BlueprintVariableType::Float, "100.0" }
            };
            auto rtGraph = CompileGraph(graph);
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get(), vars);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            // Initial write by Name reads cleanly via ID
            BlueprintFiberVM::SetVariable(ctx, *ir, "PlayerHealth", 100.0f);
            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, healthIdStr, 0.0f)), 100.0f);

            // Execute set_by_id (sets 80.0f) -> both Name and ID slots read 80.0f
            BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, "PlayerHealth", 0.0f)), 80.0f);
            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, healthIdStr, 0.0f)), 80.0f);

            // Execute set_by_name node directly -> both Name and ID slots read 60.0f
            BlueprintFiberVM::ExecuteFiber(ctx, *ir, FindIRNode(*ir, "set_by_name")->NodeIdx, 0);
            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, "PlayerHealth", 0.0f)), 60.0f);
            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, healthIdStr, 0.0f)), 60.0f);
        }

        // 4. Safe pin/node evaluation bounds in GetVar and BreakVector
        {
            RuntimeGraph safeRt;
            RuntimeNode getVarNode;
            getVarNode.Id = "get_speed";
            getVarNode.NodeType = "get_var";
            getVarNode.Title = "Speed";
            safeRt.Nodes[getVarNode.Id] = getVarNode;

            RuntimeNode breakNode;
            breakNode.Id = "break_vec";
            breakNode.NodeType = "break_vector";
            RuntimePin inVec;
            inVec.Name = "Vector";
            inVec.Type = "Vector3";
            inVec.DefaultValue = "1.0, 2.0, 3.0";
            inVec.Direction = RuntimePinDirection::Input;
            breakNode.InputPins.push_back(inVec);
            RuntimePin outX;
            outX.Name = "X";
            outX.Type = "Float";
            outX.Direction = RuntimePinDirection::Output;
            breakNode.OutputPins.push_back(outX);
            safeRt.Nodes[breakNode.Id] = breakNode;

            std::vector<BlueprintVariable> vars = {
                BlueprintVariable{ UUID(), "Speed", BlueprintVariableType::Float, "45.0" }
            };
            auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(&safeRt, vars);
            ASSERT_NE(ir, nullptr);
            auto ctx = BlueprintFiberVM::CreateContext(*ir);

            EXPECT_FLOAT_EQ(std::get<float>(BlueprintFiberVM::GetVariable(ctx, *ir, "Speed", 0.0f)), 45.0f);

            // Null/invalid pin index must safely return default value without crashing
            std::vector<bool> visited(ir->Nodes.size(), false);
            BPVariant missingPinVal = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, FindIRNode(*ir, "break_vec"), 99, visited);
            EXPECT_FLOAT_EQ(std::get<float>(missingPinVal), 0.0f);
        }
    }

}

