#include <gtest/gtest.h>
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/TaskScheduler.h"
#include <chrono>
#include <thread>
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/MaterialGraph.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/DrawCommand.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/ShaderPreprocessor.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include <memory>
#include <vector>
#include <fstream>
#include <filesystem>

#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Scene/StaticMeshMerger.h"

#ifdef _WIN32
#include <crtdbg.h>
struct DisableCrtAssertDialog {
    DisableCrtAssertDialog() {
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
        _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    }
};
static DisableCrtAssertDialog s_DisableAssertDialog;
#endif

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

    TEST(MaterialSystemTests, BlueprintVMConstantAddCycle) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto node1 = CreateRef<Engivix::UI::GraphNode>("node1", "Math Add");
        node1->nodeType = "math_add";
        node1->isPure = true;
        node1->addInputPin("A", Engivix::UI::PinType::Float);
        node1->addInputPin("B", Engivix::UI::PinType::Float);
        node1->addOutputPin("Result", Engivix::UI::PinType::Float);

        auto node2 = CreateRef<Engivix::UI::GraphNode>("node2", "Math Add 2");
        node2->nodeType = "math_add";
        node2->isPure = true;
        node2->addInputPin("A", Engivix::UI::PinType::Float);
        node2->addInputPin("B", Engivix::UI::PinType::Float);
        node2->addOutputPin("Result", Engivix::UI::PinType::Float);

        graph->addNode(node1);
        graph->addNode(node2);

        // Connect node1's output Result to node2's input A
        graph->addLink(node1->findOutputPin("Result"), node2->findInputPin("A"));

        // Connect node2's output Result to node1's input B (Creates Cycle)
        graph->addLink(node2->findOutputPin("Result"), node1->findInputPin("B"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);
        std::vector<bool> visited(ir->Nodes.size(), false);
        const IRNode* n1 = nullptr;
        for (const auto& candidate : ir->Nodes) {
            if (candidate.OriginalNodeId == node1->id) { n1 = &candidate; break; }
        }
        ASSERT_NE(n1, nullptr);
        // Evaluate input should detect cycle and terminate cleanly returning 0.0f
        BPVariant result = BlueprintFiberVM::EvaluateInputPin(ctx, *ir, n1, "A", visited);
        EXPECT_FLOAT_EQ(std::get<float>(result), 0.0f);
    }

    TEST(MaterialSystemTests, BlueprintVMInfiniteLoopBranch) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("eventNode", "BeginPlay");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto branchNode = CreateRef<Engivix::UI::GraphNode>("branchNode", "Branch");
        branchNode->nodeType = "branch";
        branchNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* condPin = branchNode->addInputPin("Condition", Engivix::UI::PinType::Boolean);
        condPin->defaultValue = "true";
        branchNode->addOutputPin("True", Engivix::UI::PinType::Execution);
        branchNode->addOutputPin("False", Engivix::UI::PinType::Execution);

        auto branchNode2 = CreateRef<Engivix::UI::GraphNode>("branchNode2", "Branch 2");
        branchNode2->nodeType = "branch";
        branchNode2->addInputPin("Exec", Engivix::UI::PinType::Execution);
        branchNode2->addInputPin("Condition", Engivix::UI::PinType::Boolean)->defaultValue = "true";
        branchNode2->addOutputPin("True", Engivix::UI::PinType::Execution);
        branchNode2->addOutputPin("False", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(branchNode);
        graph->addNode(branchNode2);

        // Connect Event -> Branch1 -> Branch2 -> Branch1 (Infinite Loop)
        graph->addLink(eventNode->findOutputPin("Exec"), branchNode->findInputPin("Exec"));
        graph->addLink(branchNode->findOutputPin("True"), branchNode2->findInputPin("Exec"));
        graph->addLink(branchNode2->findOutputPin("True"), branchNode->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);
        // Verify that executing the event does not crash or loop infinitely (faults at instruction limit)
        EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
        EXPECT_EQ(status, EFiberStatus::Faulted);
    }

    TEST(MaterialSystemTests, BlueprintVMInfiniteWhileLoop) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto eventNode = CreateRef<Engivix::UI::GraphNode>("eventNode", "BeginPlay");
        eventNode->nodeType = "event_begin_play";
        eventNode->addOutputPin("Exec", Engivix::UI::PinType::Execution);

        auto whileNode = CreateRef<Engivix::UI::GraphNode>("whileNode", "While Loop");
        whileNode->nodeType = "while_loop";
        whileNode->addInputPin("Exec", Engivix::UI::PinType::Execution);
        auto* condPin = whileNode->addInputPin("Condition", Engivix::UI::PinType::Boolean);
        condPin->defaultValue = "true";
        whileNode->addOutputPin("LoopBody", Engivix::UI::PinType::Execution);
        whileNode->addOutputPin("Completed", Engivix::UI::PinType::Execution);

        graph->addNode(eventNode);
        graph->addNode(whileNode);

        // Connect Event -> While
        graph->addLink(eventNode->findOutputPin("Exec"), whileNode->findInputPin("Exec"));

        auto rtGraph = CompileGraph(graph);
        auto ir = BlueprintIRBuilder::BuildFromRuntimeGraph(rtGraph.get());
        ASSERT_NE(ir, nullptr);
        auto ctx = BlueprintFiberVM::CreateContext(*ir);
        // Verify that executing the event does not freeze the main thread
        EFiberStatus status = BlueprintFiberVM::ExecuteEvent(ctx, *ir, "event_begin_play");
        EXPECT_EQ(status, EFiberStatus::Faulted);
    }

    TEST(MaterialSystemTests, MaterialGraphTypeResolutionCycle) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        // Let's create an output node and two AppendVector nodes in a 2-node cycle
        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto appendNode = CreateRef<Engivix::UI::GraphNode>("appendNode", "Append Vector");
        appendNode->nodeType = "AppendVector";
        appendNode->addInputPin("A", Engivix::UI::PinType::Float);
        appendNode->addInputPin("B", Engivix::UI::PinType::Float);
        appendNode->addOutputPin("Result", Engivix::UI::PinType::Float);

        auto appendNode2 = CreateRef<Engivix::UI::GraphNode>("appendNode2", "Append Vector 2");
        appendNode2->nodeType = "AppendVector";
        appendNode2->addInputPin("A", Engivix::UI::PinType::Float);
        appendNode2->addInputPin("B", Engivix::UI::PinType::Float);
        appendNode2->addOutputPin("Result", Engivix::UI::PinType::Float);

        graph->addNode(outNode);
        graph->addNode(appendNode);
        graph->addNode(appendNode2);

        // Connect append output to input A of appendNode2
        graph->addLink(appendNode->findOutputPin("Result"), appendNode2->findInputPin("A"));
        
        // Connect appendNode2 output to input A of appendNode (Creates 2-node cycle)
        graph->addLink(appendNode2->findOutputPin("Result"), appendNode->findInputPin("A"));
        
        // Connect append output to material output BaseColor
        graph->addLink(appendNode->findOutputPin("Result"), outNode->findInputPin("BaseColor"));

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);
        
        // Validate / Compile should catch cycle and not crash
        std::string outErr;
        bool success = compiler.Validate(graph, outErr);
        EXPECT_FALSE(success);
        EXPECT_NE(outErr.find("cycle"), std::string::npos);

        std::string glsl = compiler.CompileToGLSL(graph);
        EXPECT_NE(glsl.find("cycle"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphTypeMismatchValidation) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto paramNode = CreateRef<Engivix::UI::GraphNode>("paramNode", "Texture Parameter");
        paramNode->nodeType = "Texture2DParameter";
        auto* startPin = paramNode->addOutputPin("Value", Engivix::UI::PinType::Object);

        graph->addNode(outNode);
        graph->addNode(paramNode);

        auto* endPin = outNode->findInputPin("BaseColor");
        
        // Bypass addLink type restriction to set up a type mismatch
        startPin->type = Engivix::UI::PinType::Vector3;
        auto* link = graph->addLink(startPin, endPin);
        EXPECT_NE(link, nullptr);
        startPin->type = Engivix::UI::PinType::Object;

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);

        std::string outErr;
        bool success = compiler.Validate(graph, outErr);
        EXPECT_FALSE(success);
        EXPECT_NE(outErr.find("Type mismatch"), std::string::npos);

        std::string glsl = compiler.CompileToGLSL(graph);
        EXPECT_NE(glsl.find("Type mismatch"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialNodeLibraryDataDrivenRegistration) {
        auto& lib = MaterialNodeLibrary::Get();
        EXPECT_TRUE(lib.Has("ConstantFloat"));
        EXPECT_TRUE(lib.Has("Add"));
        EXPECT_TRUE(lib.Has("Multiply"));
        EXPECT_TRUE(lib.Has("Fresnel"));
        EXPECT_TRUE(lib.Has("CustomRotator"));
        EXPECT_TRUE(lib.Has("Desaturation"));
        EXPECT_TRUE(lib.Has("MapRange"));
        EXPECT_TRUE(lib.Has("Panner"));
        EXPECT_TRUE(lib.Has("BlackBody"));

        // Test registering a new custom data-driven node
        bool customEmitted = false;
        lib.Register("CustomPluginTestNode", [&](Engivix::UI::GraphNode* node, MaterialGraphCompiler* compiler, std::stringstream& ss) {
            customEmitted = true;
            ss << "  // CustomPluginTestNode emitted\n";
        });

        EXPECT_TRUE(lib.Has("CustomPluginTestNode"));

        auto dummyNode = CreateRef<Engivix::UI::GraphNode>("testNode", "Custom Plugin Test");
        dummyNode->nodeType = "CustomPluginTestNode";

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);
        std::stringstream ss;
        compiler.EmitNodeHLSL(dummyNode.get(), ss);

        EXPECT_TRUE(customEmitted);
        EXPECT_NE(ss.str().find("// CustomPluginTestNode emitted"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphCompilerCaching) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("Metallic", Engivix::UI::PinType::Float);

        auto constNode = CreateRef<Engivix::UI::GraphNode>("constNode", "Constant Float");
        constNode->nodeType = "ConstantFloat";
        auto* valPin = constNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        valPin->defaultValue = "0.5";

        graph->addNode(outNode);
        graph->addNode(constNode);

        graph->addLink(valPin, outNode->findInputPin("Metallic"));

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);

        // First compile
        std::string glsl1 = compiler.CompileToGLSL(graph);
        EXPECT_NE(glsl1.find("mat_constNode_Value = 0.5"), std::string::npos);

        // Compile again (should hit cache)
        std::string glsl2 = compiler.CompileToGLSL(graph);
        EXPECT_EQ(glsl1, glsl2);

        // Modify pin default value to invalidate cache
        valPin->defaultValue = "0.9";

        // Compile again (should recompile and reflect the change)
        std::string glsl3 = compiler.CompileToGLSL(graph);
        EXPECT_NE(glsl3, glsl2);
        EXPECT_NE(glsl3.find("mat_constNode_Value = 0.9"), std::string::npos);
        EXPECT_EQ(glsl3.find("mat_constNode_Value = 0.5"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialSerializerValidation) {
        VFS::Init();
        std::filesystem::path tempDir = "./test_material_serializer_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::string materialPath = (tempDir / "Test.exmat").string();

        auto material = CreateRef<MaterialAsset>();
        auto graph = CreateRef<Engivix::UI::Graph>();

        // 1. Serialize basic material and verify Version: 1
        MaterialSerializer::Serialize(materialPath, material, graph.get());

        std::ifstream in(materialPath);
        nlohmann::json j;
        in >> j;
        EXPECT_EQ(j.value("Version", 0), 1);

        // 2. Reject deserializing unsupported version
        j["Version"] = 999;
        {
            std::ofstream out(materialPath);
            out << j;
        }
        std::shared_ptr<MaterialAsset> desMaterial;
        auto desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_FALSE(MaterialSerializer::Deserialize(materialPath, desMaterial, desGraph.get()));

        // 3. Reject duplicate node IDs
        j["Version"] = 1;
        j["Graph"] = nlohmann::json::object();
        j["Graph"]["nodes"] = nlohmann::json::array({
            { {"id", "node_1"}, {"title", "Node 1"}, {"type", "Math.Add"} },
            { {"id", "node_1"}, {"title", "Node 1 Duplicate"}, {"type", "Math.Add"} }
        });
        {
            std::ofstream out(materialPath);
            out << j;
        }
        desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_FALSE(MaterialSerializer::Deserialize(materialPath, desMaterial, desGraph.get()));

        // 4. Reject empty node ID
        j["Graph"]["nodes"] = nlohmann::json::array({
            { {"id", ""}, {"title", "Empty Node"}, {"type", "Math.Add"} }
        });
        {
            std::ofstream out(materialPath);
            out << j;
        }
        desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_FALSE(MaterialSerializer::Deserialize(materialPath, desMaterial, desGraph.get()));

        // 5. Reject dangling link pins
        j["Graph"]["nodes"] = nlohmann::json::array({
            { {"id", "node_1"}, {"title", "Node 1"}, {"type", "Math.Add"} }
        });
        j["Graph"]["links"] = nlohmann::json::array({
            { {"startPin", "node_1_out_0"}, {"endPin", "non_existent_pin"} }
        });
        {
            std::ofstream out(materialPath);
            out << j;
        }
        desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_FALSE(MaterialSerializer::Deserialize(materialPath, desMaterial, desGraph.get()));
    }

    TEST(MaterialSystemTests, MaterialGraphFallbackCompilation) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        // An empty graph is invalid because it has no Output node.
        // CompileToEXSH should catch this and compile the magenta fallback.
        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);

        std::string exsh = compiler.CompileToEXSH(graph);
        EXPECT_FALSE(exsh.empty());

        // Verify it contains the fallback magenta color
        EXPECT_NE(exsh.find("vec3(1.0, 0.0, 1.0)"), std::string::npos);
        EXPECT_NE(exsh.find("ComputeMaterial"), std::string::npos);
        EXPECT_NE(exsh.find("FragColor"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialShaderHandleSerialization) {
        VFS::Init();
        std::filesystem::path tempDir = "./test_material_shader_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::string materialPath = (tempDir / "TestShader.exmat").string();
        std::string shaderPath = "assets/shaders/TestShader.exsh";

        auto material = CreateRef<MaterialAsset>();
        auto graph = CreateRef<Engivix::UI::Graph>();

        // Import a dummy shader asset
        AssetHandle expectedHandle = AssetManager::ImportAsset(shaderPath);
        material->ShaderHandle = expectedHandle;

        // Serialize the material
        MaterialSerializer::Serialize(materialPath, material, graph.get());

        // Deserialize the material
        std::shared_ptr<MaterialAsset> desMaterial;
        auto desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_TRUE(MaterialSerializer::Deserialize(materialPath, desMaterial, desGraph.get()));

        // Assert that the ShaderHandle is successfully recovered
        EXPECT_EQ(desMaterial->ShaderHandle, expectedHandle);
    }

    TEST(MaterialSystemTests, MaterialSerializerVector4VsColorPreservation) {
        VFS::Init();
        std::string materialPath = "./test_material_vector4.mat";
        auto material = CreateRef<MaterialAsset>();
        auto graph = CreateRef<Engivix::UI::Graph>();

        material->SetVector4("TestVec4", {1.0f, 2.0f, 3.0f, 4.0f});
        material->SetColor("TestCol", {0.1f, 0.2f, 0.3f, 0.4f});

        MaterialSerializer::Serialize(materialPath, material, graph.get());

        std::shared_ptr<MaterialAsset> desMaterial;
        auto desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_TRUE(MaterialSerializer::Deserialize(materialPath, desMaterial, desGraph.get()));

        ASSERT_NE(desMaterial, nullptr);
        ASSERT_TRUE(desMaterial->Data.Parameters.count("TestVec4") > 0);
        ASSERT_TRUE(desMaterial->Data.Parameters.count("TestCol") > 0);
        EXPECT_EQ(desMaterial->Data.Parameters["TestVec4"].ParamType, MaterialParameter::Type::Vector4);
        EXPECT_EQ(desMaterial->Data.Parameters["TestCol"].ParamType, MaterialParameter::Type::Color);
        EXPECT_EQ(desMaterial->GetVector4("TestVec4"), glm::vec4(1.0f, 2.0f, 3.0f, 4.0f));
        EXPECT_EQ(desMaterial->GetColor("TestCol"), glm::vec4(0.1f, 0.2f, 0.3f, 0.4f));

        if (std::filesystem::exists(materialPath)) {
            std::filesystem::remove(materialPath);
        }
    }

    TEST(MaterialSystemTests, OutdatedMaterialShaderCacheAutoRecompile) {
        VFS::Init();
        std::filesystem::path tempDir = "./test_material_recompile_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::filesystem::path materialPath = tempDir / "OutdatedMat.emat";
        std::filesystem::path exshPath = tempDir / "OutdatedMat.exsh";

        // 1. Write an intentionally outdated .exsh shader that is missing modern UBO fields
        {
            std::ofstream outExsh(exshPath);
            outExsh << "// Old Shader without CascadeRadiiBlock\n";
            outExsh << "layout(std140) uniform LightBlock {\n";
            outExsh << "    vec4 CascadeSplitsBlock;\n";
            outExsh << "};\n";
            outExsh.close();
        }

        // 2. Create and serialize a minimal material with a Graph, but with CompilerVersion = 1 (or 0)
        auto material = CreateRef<MaterialAsset>();
        auto graph = CreateRef<Engivix::UI::Graph>();
        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);
        graph->addNode(outNode);

        // Serialize material
        MaterialSerializer::Serialize(materialPath.string(), material, graph.get());

        // Intentionally tamper with JSON to simulate an older compiler version (< CURRENT_MATERIAL_COMPILER_VERSION)
        {
            nlohmann::json j;
            std::ifstream in(materialPath);
            in >> j;
            in.close();

            j["CompilerVersion"] = 1; // Outdated version
            std::ofstream out(materialPath);
            out << j.dump(4);
            out.close();
        }

        // 3. Deserialize material - should trigger auto-recompilation!
        Ref<MaterialAsset> desMaterial;
        auto desGraph = CreateRef<Engivix::UI::Graph>();
        EXPECT_TRUE(MaterialSerializer::Deserialize(materialPath.string(), desMaterial, desGraph.get()));
        ASSERT_NE(desMaterial, nullptr);

        // 4. Verify in-memory modular compilation without polluting disk with .exsh (Fix Bug #11)
        EXPECT_FALSE(desMaterial->CompiledHLSL.empty());
        EXPECT_NE(desMaterial->StaticKey, 0ULL);
        EXPECT_NE(desMaterial->CompiledHLSL.find("ComputeMaterial"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialInstancingDynamicOverrides) {
        VFS::Init();
        AssetManager::Clear();

        std::filesystem::path tempDir = "./test_material_instancing_temp";
        std::filesystem::create_directories(tempDir / "assets/materials");

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    AssetManager::Clear();
                    VFS::Unmount("test_inst");
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        VFS::Mount("test_inst", std::filesystem::absolute(tempDir).string());

        std::string parentPath = "test_inst/assets/materials/Parent.exmat";
        std::string childPath = "test_inst/assets/materials/Child.exmat";
        std::string grandchildPath = "test_inst/assets/materials/Grandchild.exmat";

        auto graph = CreateRef<Engivix::UI::Graph>();

        // 1. Create and serialize Parent Material
        auto parentAsset = CreateRef<MaterialAsset>();
        parentAsset->SetColor("AlbedoColor", { 0.5f, 0.5f, 0.5f, 1.0f });
        parentAsset->SetScalar("Metallic", 0.7f);
        MaterialSerializer::Serialize(VFS::Resolve(parentPath), parentAsset, graph.get());
        AssetHandle parentHandle = AssetManager::ImportAsset(parentPath);

        // 2. Create and serialize Child Material (parented to Parent)
        auto childAsset = CreateRef<MaterialAsset>();
        childAsset->ParentMaterial = parentHandle;
        childAsset->SetScalar("Metallic", 0.9f); // Override Metallic
        childAsset->Data.Parameters["Metallic"].IsOverride = true;
        MaterialSerializer::Serialize(VFS::Resolve(childPath), childAsset, graph.get());
        AssetHandle childHandle = AssetManager::ImportAsset(childPath);

        // 3. Create and serialize Grandchild Material (parented to Child)
        auto grandchildAsset = CreateRef<MaterialAsset>();
        grandchildAsset->ParentMaterial = childHandle;
        MaterialSerializer::Serialize(VFS::Resolve(grandchildPath), grandchildAsset, graph.get());
        AssetHandle grandchildHandle = AssetManager::ImportAsset(grandchildPath);

        // 4. Load assets from AssetManager
        auto parentLoaded = AssetManager::GetMaterial(parentHandle);
        auto childLoaded = AssetManager::GetMaterial(childHandle);
        auto grandchildLoaded = AssetManager::GetMaterial(grandchildHandle);

        ASSERT_NE(parentLoaded, nullptr);
        ASSERT_NE(childLoaded, nullptr);
        ASSERT_NE(grandchildLoaded, nullptr);

        // Verify loaded properties before dynamic modifications
        // Child: AlbedoColor should inherit 0.5 from parent, Metallic should be overridden to 0.9
        MaterialData childData = ToRuntimeMaterial(*childLoaded);
        EXPECT_EQ(childData.GetColor("AlbedoColor"), glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
        EXPECT_FLOAT_EQ(childData.GetScalar("Metallic"), 0.9f);

        // Grandchild: should inherit AlbedoColor (0.5) from Parent, and Metallic (0.9) from Child
        MaterialData grandchildData = ToRuntimeMaterial(*grandchildLoaded);
        EXPECT_EQ(grandchildData.GetColor("AlbedoColor"), glm::vec4(0.5f, 0.5f, 0.5f, 1.0f));
        EXPECT_FLOAT_EQ(grandchildData.GetScalar("Metallic"), 0.9f);

        // 5. Verify DYNAMIC propagation: update parent parameter in-memory
        parentLoaded->SetColor("AlbedoColor", { 1.0f, 0.0f, 0.0f, 1.0f });

        // Querying child and grandchild should instantly reflect the dynamic propagation!
        childData = ToRuntimeMaterial(*childLoaded);
        EXPECT_EQ(childData.GetColor("AlbedoColor"), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));

        grandchildData = ToRuntimeMaterial(*grandchildLoaded);
        EXPECT_EQ(grandchildData.GetColor("AlbedoColor"), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f));
    }

    TEST(MaterialSystemTests, MaterialInstance_PropertyOverridesSerializationRoundTrip) {
        std::filesystem::path tempDir = "./test_material_overrides_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::string materialPath = (tempDir / "TestOverride.exmat").string();
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto mat = CreateRef<MaterialAsset>();
        mat->ParentMaterial = 12345;
        mat->Properties.TwoSided = true;
        mat->Properties.OpacityMaskClipValue = 0.65f;
        mat->PropertyOverrides.bOverride_TwoSided = true;
        mat->PropertyOverrides.bOverride_OpacityMaskClipValue = true;
        mat->PropertyOverrides.bOverride_BlendMode = true;
        mat->Properties.BlendMode = EBlendMode::Additive;

        MaterialSerializer::Serialize(materialPath, mat, graph.get());

        auto desMat = CreateRef<MaterialAsset>();
        auto desGraph = CreateRef<Engivix::UI::Graph>();
        bool desOk = MaterialSerializer::Deserialize(materialPath, desMat, desGraph.get());
        EXPECT_TRUE(desOk);

        EXPECT_EQ(desMat->ParentMaterial, 12345u);
        EXPECT_TRUE(desMat->PropertyOverrides.bOverride_TwoSided);
        EXPECT_TRUE(desMat->PropertyOverrides.bOverride_OpacityMaskClipValue);
        EXPECT_TRUE(desMat->PropertyOverrides.bOverride_BlendMode);
        EXPECT_FALSE(desMat->PropertyOverrides.bOverride_ShadingModel);
        EXPECT_FALSE(desMat->PropertyOverrides.bOverride_IsThinSurface);
        EXPECT_FLOAT_EQ(desMat->Properties.OpacityMaskClipValue, 0.65f);
        EXPECT_TRUE(desMat->Properties.TwoSided);
        EXPECT_EQ(desMat->Properties.BlendMode, EBlendMode::Additive);
    }

    TEST(MaterialSystemTests, StaticSwitch_TrueBranchElimination_DoesNotEmitFalseBranchOrSamplers) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        // Switch node
        auto switchNode = CreateRef<Engivix::UI::GraphNode>("switchNode", "FeatureSwitch");
        switchNode->nodeType = "StaticSwitch";
        switchNode->addInputPin("Value", Engivix::UI::PinType::Boolean);
        switchNode->addInputPin("True", Engivix::UI::PinType::Vector3);
        switchNode->addInputPin("False", Engivix::UI::PinType::Vector3);
        switchNode->addOutputPin("Result", Engivix::UI::PinType::Vector3);
        switchNode->findInputPin("Value")->defaultValue = "true";

        // True branch: Constant3Vector
        auto trueColor = CreateRef<Engivix::UI::GraphNode>("trueColor", "TrueColor");
        trueColor->nodeType = "Constant3Vector";
        trueColor->addOutputPin("Value", Engivix::UI::PinType::Vector3);
        trueColor->findOutputPin("Value")->defaultValue = "1, 0, 0";

        // False branch: TextureSample with texture uniform FalseTex
        auto falseTex = CreateRef<Engivix::UI::GraphNode>("falseTex", "FalseTexNode");
        falseTex->nodeType = "TextureSample";
        falseTex->addInputPin("Texture", Engivix::UI::PinType::Object);
        falseTex->findInputPin("Texture")->defaultValue = "FalseBranchTexturePath";
        falseTex->addOutputPin("RGB", Engivix::UI::PinType::Vector3);

        graph->addNode(outNode);
        graph->addNode(switchNode);
        graph->addNode(trueColor);
        graph->addNode(falseTex);

        graph->addLink(switchNode->findOutputPin("Result"), outNode->findInputPin("BaseColor"));
        graph->addLink(trueColor->findOutputPin("Value"), switchNode->findInputPin("True"));
        graph->addLink(falseTex->findOutputPin("RGB"), switchNode->findInputPin("False"));

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);

        std::string glsl = compiler.CompileToGLSL(graph);

        // The true branch is active:
        // 1. Inactive falseTex node must NOT emit texture declaration
        EXPECT_EQ(glsl.find("u_mat_falseTex_Tex"), std::string::npos);
        EXPECT_EQ(glsl.find("FalseTexNode"), std::string::npos);

        // 2. Active trueColor node MUST be emitted
        EXPECT_NE(glsl.find("TrueColor"), std::string::npos);
        EXPECT_NE(glsl.find("vec3(1.0, 0.0, 0.0)"), std::string::npos);

        // 3. No runtime ternary operator for the switch
        EXPECT_EQ(glsl.find("?"), std::string::npos);
    }

    TEST(MaterialSystemTests, StaticSwitchParameter_BranchEliminationAndPermutationDefines) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto switchParam = CreateRef<Engivix::UI::GraphNode>("switchParam", "UseNormalMap");
        switchParam->nodeType = "StaticSwitchParameter";
        switchParam->title = "UseNormalMap";
        switchParam->addInputPin("Default", Engivix::UI::PinType::Boolean);
        switchParam->addInputPin("True", Engivix::UI::PinType::Vector3);
        switchParam->addInputPin("False", Engivix::UI::PinType::Vector3);
        switchParam->addOutputPin("Result", Engivix::UI::PinType::Vector3);
        switchParam->findInputPin("Default")->defaultValue = "false";

        // True branch: complex math node (Add)
        auto addNode = CreateRef<Engivix::UI::GraphNode>("addNode", "ComplexAdd");
        addNode->nodeType = "Add";
        addNode->addInputPin("A", Engivix::UI::PinType::Vector3);
        addNode->addInputPin("B", Engivix::UI::PinType::Vector3);
        addNode->addOutputPin("Result", Engivix::UI::PinType::Vector3);

        // False branch: Constant3Vector
        auto falseColor = CreateRef<Engivix::UI::GraphNode>("falseColor", "SimpleColor");
        falseColor->nodeType = "Constant3Vector";
        falseColor->addOutputPin("Value", Engivix::UI::PinType::Vector3);
        falseColor->findOutputPin("Value")->defaultValue = "0.2, 0.4, 0.8";

        graph->addNode(outNode);
        graph->addNode(switchParam);
        graph->addNode(addNode);
        graph->addNode(falseColor);

        graph->addLink(switchParam->findOutputPin("Result"), outNode->findInputPin("BaseColor"));
        graph->addLink(addNode->findOutputPin("Result"), switchParam->findInputPin("True"));
        graph->addLink(falseColor->findOutputPin("Value"), switchParam->findInputPin("False"));

        auto mat = CreateRef<MaterialAsset>();
        mat->SetBool("UseNormalMap", false);

        MaterialGraphCompiler compiler(mat);
        std::string glsl = compiler.CompileToGLSL(graph);

        // Permutation define emitted
        EXPECT_NE(glsl.find("#define STATIC_SWITCH_USENORMALMAP 0"), std::string::npos);

        // False branch active -> True branch pruned
        EXPECT_EQ(glsl.find("ComplexAdd"), std::string::npos);
        EXPECT_NE(glsl.find("SimpleColor"), std::string::npos);

        // Now toggle the parameter to true!
        mat->SetBool("UseNormalMap", true);
        std::string glslTrue = compiler.CompileToGLSL(graph);

        EXPECT_NE(glslTrue.find("#define STATIC_SWITCH_USENORMALMAP 1"), std::string::npos);
        EXPECT_NE(glslTrue.find("ComplexAdd"), std::string::npos);
        EXPECT_EQ(glslTrue.find("SimpleColor"), std::string::npos);
    }

    TEST(MaterialSystemTests, StaticSwitch_MaterialInstanceOverridePruningAndInstructionCount) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto switchParam = CreateRef<Engivix::UI::GraphNode>("switchNode", "EnableDetail");
        switchParam->nodeType = "StaticSwitchParameter";
        switchParam->title = "EnableDetail";
        switchParam->addInputPin("Default", Engivix::UI::PinType::Boolean);
        switchParam->addInputPin("True", Engivix::UI::PinType::Vector3);
        switchParam->addInputPin("False", Engivix::UI::PinType::Vector3);
        switchParam->addOutputPin("Result", Engivix::UI::PinType::Vector3);
        switchParam->findInputPin("Default")->defaultValue = "true";

        // True branch has a TextureSample (adds 1 texture, 1 sampler, 16 instructions)
        auto texSample = CreateRef<Engivix::UI::GraphNode>("texNode", "DetailTexSample");
        texSample->nodeType = "TextureSample";
        texSample->addInputPin("Texture", Engivix::UI::PinType::Object);
        texSample->findInputPin("Texture")->defaultValue = "DetailTexPath";
        texSample->addOutputPin("RGB", Engivix::UI::PinType::Vector3);

        // False branch has a simple Constant3Vector
        auto constCol = CreateRef<Engivix::UI::GraphNode>("constNode", "FlatColor");
        constCol->nodeType = "Constant3Vector";
        constCol->addOutputPin("Value", Engivix::UI::PinType::Vector3);
        constCol->findOutputPin("Value")->defaultValue = "0.5, 0.5, 0.5";

        graph->addNode(outNode);
        graph->addNode(switchParam);
        graph->addNode(texSample);
        graph->addNode(constCol);

        graph->addLink(switchParam->findOutputPin("Result"), outNode->findInputPin("BaseColor"));
        graph->addLink(texSample->findOutputPin("RGB"), switchParam->findInputPin("True"));
        graph->addLink(constCol->findOutputPin("Value"), switchParam->findInputPin("False"));

        // Parent material: EnableDetail = true
        auto parentMat = CreateRef<MaterialAsset>();
        parentMat->Handle = 1001;
        parentMat->SetBool("EnableDetail", true);
        AssetManager::AddAssetToCache(parentMat->Handle, parentMat);

        int texCountTrue = 0, sampCountTrue = 0;
        MaterialGraphCompiler compilerParent(parentMat);
        int costTrue = compilerParent.EstimateInstructionCount(graph, &texCountTrue, &sampCountTrue);
        EXPECT_EQ(texCountTrue, 1);
        EXPECT_EQ(sampCountTrue, 1);

        // Child material instance: overrides EnableDetail = false
        auto childMat = CreateRef<MaterialAsset>();
        childMat->Handle = 1002;
        childMat->ParentMaterial = parentMat->Handle;
        childMat->SetBool("EnableDetail", false);
        childMat->Data.Parameters["EnableDetail"].IsOverride = true;

        MaterialGraphCompiler compilerChild(childMat);
        int texCountFalse = 0, sampCountFalse = 0;
        int costFalse = compilerChild.EstimateInstructionCount(graph, &texCountFalse, &sampCountFalse);
        EXPECT_EQ(texCountFalse, 0);
        EXPECT_EQ(sampCountFalse, 0);
        EXPECT_LT(costFalse, costTrue);

        // Verify child compiler GLSL prunes the texture uniform completely
        std::string childGLSL = compilerChild.CompileToGLSL(graph);
        EXPECT_EQ(childGLSL.find("u_mat_texNode_Tex"), std::string::npos);
        EXPECT_NE(childGLSL.find("FlatColor"), std::string::npos);

        AssetManager::Clear();
    }

    TEST(MaterialSystemTests, WPOMotionVectors_MaterialGraphCompiler_EmitsPrevTimeAndPrevOffset) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);
        outNode->addInputPin("World Position Offset", Engivix::UI::PinType::Vector3);

        auto timeNode = CreateRef<Engivix::UI::GraphNode>("timeNode", "Time");
        timeNode->nodeType = "Time";
        timeNode->addOutputPin("Time", Engivix::UI::PinType::Float);

        auto sinNode = CreateRef<Engivix::UI::GraphNode>("sinNode", "Sine");
        sinNode->nodeType = "Sine";
        sinNode->addInputPin("Input", Engivix::UI::PinType::Float);
        sinNode->addOutputPin("Result", Engivix::UI::PinType::Float);

        graph->addNode(outNode);
        graph->addNode(timeNode);
        graph->addNode(sinNode);

        graph->addLink(timeNode->findOutputPin("Time"), sinNode->findInputPin("Input"));
        graph->addLink(sinNode->findOutputPin("Result"), outNode->findInputPin("World Position Offset"));

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);

        std::string exsh = compiler.CompileToEXSH(graph);
        EXPECT_FALSE(exsh.empty());

        // Verify uniform declarations for current and previous time
        EXPECT_NE(exsh.find("uniform float u_Time;"), std::string::npos);
        EXPECT_NE(exsh.find("uniform float u_PrevTime;"), std::string::npos);

        // Verify vertex offset generation with parameterized time
        EXPECT_NE(exsh.find("vec3 ComputeVertexOffsetWithTime(float curTime)"), std::string::npos);
        EXPECT_NE(exsh.find("vec3 ComputeVertexOffset()"), std::string::npos);
        EXPECT_NE(exsh.find("vec3 ComputePrevVertexOffset()"), std::string::npos);
        EXPECT_NE(exsh.find("return ComputeVertexOffsetWithTime(u_Time);"), std::string::npos);
        EXPECT_NE(exsh.find("return ComputeVertexOffsetWithTime(u_PrevTime);"), std::string::npos);

        // Verify time node in WPO uses curTime parameter
        EXPECT_NE(exsh.find("curTime"), std::string::npos);

        // Verify vertex shader computes both current and previous offsets
        EXPECT_NE(exsh.find("vec3 mat_WorldPositionOffset = ComputeVertexOffset();"), std::string::npos);
        EXPECT_NE(exsh.find("vec3 mat_PrevWorldPositionOffset = ComputePrevVertexOffset();"), std::string::npos);
        EXPECT_NE(exsh.find("worldPos.xyz += mat_WorldPositionOffset;"), std::string::npos);
        EXPECT_NE(exsh.find("prevWorldPos.xyz += mat_PrevWorldPositionOffset;"), std::string::npos);

        // Verify velocity clip positions are properly driven
        EXPECT_NE(exsh.find("v_CurrentClipPos = u_UnjitteredViewProjection * vec4(v_WorldPos, 1.0);"), std::string::npos);
        EXPECT_NE(exsh.find("v_PrevClipPos = u_PrevUnjitteredViewProjection * vec4(prevWorldPos.xyz, 1.0);"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_CompileHLSL_SuccessAndComputeMaterialBody) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);
        outNode->addInputPin("Metallic", Engivix::UI::PinType::Float);
        outNode->addInputPin("Roughness", Engivix::UI::PinType::Float);

        auto constColor = CreateRef<Engivix::UI::GraphNode>("constColor", "Constant 3Vector");
        constColor->nodeType = "Constant3Vector";
        auto* colorValPin = constColor->addOutputPin("Value", Engivix::UI::PinType::Vector3);
        colorValPin->defaultValue = "0.8, 0.2, 0.1";

        auto roughnessParam = CreateRef<Engivix::UI::GraphNode>("roughParam", "RoughnessParam");
        roughnessParam->nodeType = "ScalarParameter";
        roughnessParam->title = "MyRoughness";
        auto* roughDefPin = roughnessParam->addInputPin("Default", Engivix::UI::PinType::Float);
        roughDefPin->defaultValue = "0.35";
        auto* roughOutPin = roughnessParam->addOutputPin("Value", Engivix::UI::PinType::Float);

        graph->addNode(outNode);
        graph->addNode(constColor);
        graph->addNode(roughnessParam);

        // Link BaseColor
        auto linkColor = CreateRef<Engivix::UI::GraphLink>("link_color", colorValPin, outNode->findInputPin("BaseColor"));
        colorValPin->links.push_back(linkColor);
        outNode->findInputPin("BaseColor")->links.push_back(linkColor);
        graph->addLink(linkColor);

        // Link Roughness
        auto linkRough = CreateRef<Engivix::UI::GraphLink>("link_rough", roughOutPin, outNode->findInputPin("Roughness"));
        roughOutPin->links.push_back(linkRough);
        outNode->findInputPin("Roughness")->links.push_back(linkRough);
        graph->addLink(linkRough);

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);

        CompileResult result = compiler.Compile(graph);

        EXPECT_TRUE(result.Success);
        EXPECT_TRUE(result.Diagnostics.empty());
        EXPECT_NE(result.Source.find("#define CUSTOM_MATERIAL_COMPUTE 1"), std::string::npos);
        EXPECT_NE(result.Source.find("MaterialInputs ComputeMaterial(PSInput input)"), std::string::npos);
        EXPECT_NE(result.Source.find("mat.BaseColor = "), std::string::npos);
        EXPECT_NE(result.Source.find("mat.Roughness = "), std::string::npos);
        EXPECT_NE(result.Source.find("return mat;"), std::string::npos);

        // ParameterLayout validation
        auto* uniform = result.ParameterLayout.FindUniform("u_MyRoughness");
        ASSERT_NE(uniform, nullptr);
        EXPECT_EQ(uniform->Type, "float");
        EXPECT_EQ(uniform->Size, 4u);
        EXPECT_FLOAT_EQ(uniform->DefaultValue.x, 0.35f);
        EXPECT_EQ(result.ParameterLayout.TotalSize % 16, 0u);

        // StaticKey permutation hash
        EXPECT_NE(result.StaticKey, 0u);
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_DiagnosticsPerNode_CycleAndTypeMismatch) {
        // --- 1. Cycle Detection attribution (Bug #2) ---
        {
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
            outNode->nodeType = "MaterialOutput";
            auto* outPin = outNode->addInputPin("Metallic", Engivix::UI::PinType::Float);

            auto nodeA = CreateRef<Engivix::UI::GraphNode>("nodeA", "Add A");
            nodeA->nodeType = "Add";
            auto* inA1 = nodeA->addInputPin("A", Engivix::UI::PinType::Float);
            auto* inA2 = nodeA->addInputPin("B", Engivix::UI::PinType::Float);
            auto* outA = nodeA->addOutputPin("Result", Engivix::UI::PinType::Float);

            auto nodeB = CreateRef<Engivix::UI::GraphNode>("nodeB", "Add B");
            nodeB->nodeType = "Add";
            auto* inB1 = nodeB->addInputPin("A", Engivix::UI::PinType::Float);
            auto* inB2 = nodeB->addInputPin("B", Engivix::UI::PinType::Float);
            auto* outB = nodeB->addOutputPin("Result", Engivix::UI::PinType::Float);

            graph->addNode(outNode);
            graph->addNode(nodeA);
            graph->addNode(nodeB);

            // Connect outNode <- nodeA <- nodeB <- nodeA (Cycle!)
            auto l0 = CreateRef<Engivix::UI::GraphLink>("l0", outA, outPin);
            outA->links.push_back(l0); outPin->links.push_back(l0); graph->addLink(l0);

            auto l1 = CreateRef<Engivix::UI::GraphLink>("l1", outB, inA1);
            outB->links.push_back(l1); inA1->links.push_back(l1); graph->addLink(l1);

            auto l2 = CreateRef<Engivix::UI::GraphLink>("l2", outA, inB1);
            outA->links.push_back(l2); inB1->links.push_back(l2); graph->addLink(l2);

            auto mat = CreateRef<MaterialAsset>();
            MaterialGraphCompiler compiler(mat);
            CompileResult result = compiler.Compile(graph);

            EXPECT_FALSE(result.Success);
            EXPECT_FALSE(result.Diagnostics.empty());
            // Bug #2 requires Diagnostics[nodeId] attribution!
            bool foundCycleInNodeA = result.Diagnostics.find("nodeA") != result.Diagnostics.end() &&
                                     result.Diagnostics["nodeA"].find("Cycle detected") != std::string::npos;
            bool foundCycleInNodeB = result.Diagnostics.find("nodeB") != result.Diagnostics.end() &&
                                     result.Diagnostics["nodeB"].find("Cycle detected") != std::string::npos;
            EXPECT_TRUE(foundCycleInNodeA || foundCycleInNodeB);
        }

        // --- 2. Type Mismatch attribution (Bug #2) ---
        {
            auto graph = CreateRef<Engivix::UI::Graph>();

            auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
            outNode->nodeType = "MaterialOutput";
            auto* bcPin = outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

            auto boolNode = CreateRef<Engivix::UI::GraphNode>("boolNode", "Constant Bool");
            boolNode->nodeType = "ConstantBool";
            auto* boolValPin = boolNode->addOutputPin("Value", Engivix::UI::PinType::Boolean);

            graph->addNode(outNode);
            graph->addNode(boolNode);

            // Incompatible link: Boolean connected to Vector3
            auto badLink = CreateRef<Engivix::UI::GraphLink>("badLink", boolValPin, bcPin);
            boolValPin->links.push_back(badLink);
            bcPin->links.push_back(badLink);
            graph->addLink(badLink);

            auto mat = CreateRef<MaterialAsset>();
            MaterialGraphCompiler compiler(mat);
            CompileResult result = compiler.Compile(graph);

            EXPECT_FALSE(result.Success);
            EXPECT_FALSE(result.Diagnostics.empty());
            // Diagnostics indexed directly by node ID: Diagnostics[nodeId]
            EXPECT_NE(result.Diagnostics.find("outNode"), result.Diagnostics.end());
            EXPECT_NE(result.Diagnostics["outNode"].find("Type mismatch"), std::string::npos);
        }
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_ParameterLayoutAndTextureBindings) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);
        outNode->addInputPin("Roughness", Engivix::UI::PinType::Float);
        outNode->addInputPin("Normal", Engivix::UI::PinType::Vector3);

        auto vecParam = CreateRef<Engivix::UI::GraphNode>("tintParam", "Tint Parameter");
        vecParam->nodeType = "VectorParameter";
        vecParam->title = "AlbedoTint";
        auto* vecDefPin = vecParam->addInputPin("Default", Engivix::UI::PinType::Vector4);
        vecDefPin->defaultValue = "0.5, 0.6, 0.7, 1.0";
        auto* vecOut = vecParam->addOutputPin("Value", Engivix::UI::PinType::Vector4);

        auto scalarParam = CreateRef<Engivix::UI::GraphNode>("specParam", "Specular Parameter");
        scalarParam->nodeType = "ScalarParameter";
        scalarParam->title = "SpecularScale";
        auto* scDefPin = scalarParam->addInputPin("Default", Engivix::UI::PinType::Float);
        scDefPin->defaultValue = "0.8";
        auto* scOut = scalarParam->addOutputPin("Value", Engivix::UI::PinType::Float);

        auto texSample = CreateRef<Engivix::UI::GraphNode>("normSample", "Normal Map Sample");
        texSample->nodeType = "NormalMapSample";
        texSample->title = "T_Brick_N";
        auto* texDefPin = texSample->addInputPin("Default", Engivix::UI::PinType::String);
        texDefPin->defaultValue = "Textures/Brick_N.png";
        auto* normOut = texSample->addOutputPin("Normal", Engivix::UI::PinType::Vector3);

        graph->addNode(outNode);
        graph->addNode(vecParam);
        graph->addNode(scalarParam);
        graph->addNode(texSample);

        auto l1 = CreateRef<Engivix::UI::GraphLink>("l1", vecOut, outNode->findInputPin("BaseColor"));
        vecOut->links.push_back(l1); outNode->findInputPin("BaseColor")->links.push_back(l1); graph->addLink(l1);

        auto l2 = CreateRef<Engivix::UI::GraphLink>("l2", scOut, outNode->findInputPin("Roughness"));
        scOut->links.push_back(l2); outNode->findInputPin("Roughness")->links.push_back(l2); graph->addLink(l2);

        auto l3 = CreateRef<Engivix::UI::GraphLink>("l3", normOut, outNode->findInputPin("Normal"));
        normOut->links.push_back(l3); outNode->findInputPin("Normal")->links.push_back(l3); graph->addLink(l3);

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);
        CompileResult result = compiler.Compile(graph);

        EXPECT_TRUE(result.Success);
        EXPECT_TRUE(result.Diagnostics.empty());

        // Parameter Layout: Vector4 (16 bytes) + Float (4 bytes) -> Total 32 bytes aligned to 16
        EXPECT_EQ(result.ParameterLayout.Uniforms.size(), 2u);
        const auto* uVec = result.ParameterLayout.FindUniform("u_AlbedoTint");
        ASSERT_NE(uVec, nullptr);
        EXPECT_EQ(uVec->Type, "float4");
        EXPECT_EQ(uVec->Size, 16u);

        const auto* uScalar = result.ParameterLayout.FindUniform("u_SpecularScale");
        ASSERT_NE(uScalar, nullptr);
        EXPECT_EQ(uScalar->Type, "float");
        EXPECT_EQ(uScalar->Size, 4u);

        EXPECT_EQ(result.ParameterLayout.TotalSize % 16, 0u);

        // Texture Bindings
        ASSERT_EQ(result.TextureBindings.size(), 1u);
        EXPECT_EQ(result.TextureBindings[0].Name, "t_T_Brick_N");
        EXPECT_EQ(result.TextureBindings[0].Slot, 0u);
        EXPECT_EQ(result.TextureBindings[0].SamplerSlot, 0u);
        EXPECT_TRUE(result.TextureBindings[0].IsNormalMap);
        EXPECT_EQ(result.TextureBindings[0].DefaultPath, "Textures/Brick_N.png");

        // Verified HLSL contains TBN normal mapping code
        EXPECT_NE(result.Source.find("float3x3 TBN = float3x3(T, B, N);"), std::string::npos);
        EXPECT_NE(result.Source.find("mat.Normal = normalize(mul(nTS, TBN));"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_StaticKeyPermutations) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto swNode = CreateRef<Engivix::UI::GraphNode>("swNode", "Static Switch");
        swNode->nodeType = "StaticSwitchParameter";
        swNode->title = "UseSpecular";
        auto* swDef = swNode->addInputPin("Default", Engivix::UI::PinType::Boolean);
        swDef->defaultValue = "1";
        auto* truePin = swNode->addInputPin("True", Engivix::UI::PinType::Vector3);
        truePin->defaultValue = "1, 1, 1";
        auto* falsePin = swNode->addInputPin("False", Engivix::UI::PinType::Vector3);
        falsePin->defaultValue = "0, 0, 0";
        auto* outResult = swNode->addOutputPin("Result", Engivix::UI::PinType::Vector3);

        graph->addNode(outNode);
        graph->addNode(swNode);

        auto l = CreateRef<Engivix::UI::GraphLink>("l", outResult, outNode->findInputPin("BaseColor"));
        outResult->links.push_back(l); outNode->findInputPin("BaseColor")->links.push_back(l); graph->addLink(l);

        auto matA = CreateRef<MaterialAsset>();
        matA->SetBool("UseSpecular", true);
        MaterialGraphCompiler compilerA(matA);
        CompileResult resA = compilerA.Compile(graph);

        auto matB = CreateRef<MaterialAsset>();
        matB->SetBool("UseSpecular", false);
        MaterialGraphCompiler compilerB(matB);
        CompileResult resB = compilerB.Compile(graph);

        EXPECT_TRUE(resA.Success);
        EXPECT_TRUE(resB.Success);
        EXPECT_NE(resA.StaticKey, resB.StaticKey);
        EXPECT_NE(resA.Source.find("#define STATIC_SWITCH_USESPECULAR 1"), std::string::npos);
        EXPECT_NE(resB.Source.find("#define STATIC_SWITCH_USESPECULAR 0"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_TypeInference_ScalarPromotion) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto constFloatNode = CreateRef<Engivix::UI::GraphNode>("cfNode", "Constant Float");
        constFloatNode->nodeType = "ConstantFloat";
        auto* cfVal = constFloatNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        cfVal->defaultValue = "2.0";

        auto constVec3Node = CreateRef<Engivix::UI::GraphNode>("c3vNode", "Constant 3Vector");
        constVec3Node->nodeType = "Constant3Vector";
        auto* c3vVal = constVec3Node->addOutputPin("Value", Engivix::UI::PinType::Vector3);
        c3vVal->defaultValue = "1.0, 0.0, 0.5";

        auto addNode = CreateRef<Engivix::UI::GraphNode>("addNode", "Add");
        addNode->nodeType = "Add";
        auto* addInA = addNode->addInputPin("A", Engivix::UI::PinType::Float);
        auto* addInB = addNode->addInputPin("B", Engivix::UI::PinType::Float);
        auto* addOut = addNode->addOutputPin("Result", Engivix::UI::PinType::Float);

        auto mulNode = CreateRef<Engivix::UI::GraphNode>("mulNode", "Multiply");
        mulNode->nodeType = "Multiply";
        auto* mulInA = mulNode->addInputPin("A", Engivix::UI::PinType::Float);
        auto* mulInB = mulNode->addInputPin("B", Engivix::UI::PinType::Float);
        auto* mulOut = mulNode->addOutputPin("Result", Engivix::UI::PinType::Float);

        graph->addNode(outNode);
        graph->addNode(constFloatNode);
        graph->addNode(constVec3Node);
        graph->addNode(addNode);
        graph->addNode(mulNode);

        // Link: addNode.A <- cfVal (Float)
        auto l1 = CreateRef<Engivix::UI::GraphLink>("l1", cfVal, addInA);
        cfVal->links.push_back(l1); addInA->links.push_back(l1); graph->addLink(l1);

        // Link: addNode.B <- c3vVal (Vector3)
        auto l2 = CreateRef<Engivix::UI::GraphLink>("l2", c3vVal, addInB);
        c3vVal->links.push_back(l2); addInB->links.push_back(l2); graph->addLink(l2);

        // Link: mulNode.A <- addOut (inferred as Float3 through promotion!)
        auto l3 = CreateRef<Engivix::UI::GraphLink>("l3", addOut, mulInA);
        addOut->links.push_back(l3); mulInA->links.push_back(l3); graph->addLink(l3);

        // Link: mulNode.B <- cfVal (Float)
        auto l4 = CreateRef<Engivix::UI::GraphLink>("l4", cfVal, mulInB);
        cfVal->links.push_back(l4); mulInB->links.push_back(l4); graph->addLink(l4);

        // Link: outNode.BaseColor <- mulOut (Float3)
        auto l5 = CreateRef<Engivix::UI::GraphLink>("l5", mulOut, outNode->findInputPin("BaseColor"));
        mulOut->links.push_back(l5); outNode->findInputPin("BaseColor")->links.push_back(l5); graph->addLink(l5);

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);
        CompileResult result = compiler.Compile(graph);

        EXPECT_TRUE(result.Success);
        EXPECT_TRUE(result.Diagnostics.empty());

        EXPECT_EQ(compiler.GetPinInferredType(addOut), MaterialValueType::Float3);
        EXPECT_EQ(compiler.GetPinInferredType(mulOut), MaterialValueType::Float3);

        EXPECT_NE(result.Source.find("float3 mat_addNode_Result"), std::string::npos);
        EXPECT_NE(result.Source.find("float3 mat_mulNode_Result"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_TypeInference_TextureMismatchAttribution) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto texParamNode = CreateRef<Engivix::UI::GraphNode>("texNode", "AlbedoTex");
        texParamNode->nodeType = "Texture2DParameter";
        auto* texOut = texParamNode->addOutputPin("Texture", Engivix::UI::PinType::Object);

        auto addNode = CreateRef<Engivix::UI::GraphNode>("addNode", "Add");
        addNode->nodeType = "Add";
        auto* addInA = addNode->addInputPin("A", Engivix::UI::PinType::Float);
        auto* addInB = addNode->addInputPin("B", Engivix::UI::PinType::Float);
        auto* addOut = addNode->addOutputPin("Result", Engivix::UI::PinType::Float);

        graph->addNode(outNode);
        graph->addNode(texParamNode);
        graph->addNode(addNode);

        // Invalid link: Texture plugged directly into arithmetic Add pin A!
        auto badLink = CreateRef<Engivix::UI::GraphLink>("badLink", texOut, addInA);
        texOut->links.push_back(badLink); addInA->links.push_back(badLink); graph->addLink(badLink);

        auto l2 = CreateRef<Engivix::UI::GraphLink>("l2", addOut, outNode->findInputPin("BaseColor"));
        addOut->links.push_back(l2); outNode->findInputPin("BaseColor")->links.push_back(l2); graph->addLink(l2);

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);
        CompileResult result = compiler.Compile(graph);

        EXPECT_FALSE(result.Success);
        EXPECT_FALSE(result.Diagnostics.empty());
        EXPECT_NE(result.Diagnostics.find("addNode"), result.Diagnostics.end());
        EXPECT_NE(result.Diagnostics["addNode"].find("cannot accept"), std::string::npos);
    }

    TEST(MaterialSystemTests, MaterialGraphCompiler_TypeInference_ComponentMaskAndAppendVector) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        auto outNode = CreateRef<Engivix::UI::GraphNode>("outNode", "Material Output");
        outNode->nodeType = "MaterialOutput";
        outNode->addInputPin("BaseColor", Engivix::UI::PinType::Vector3);

        auto c4vNode = CreateRef<Engivix::UI::GraphNode>("c4vNode", "Constant 4Vector");
        c4vNode->nodeType = "Constant4Vector";
        auto* c4vVal = c4vNode->addOutputPin("Value", Engivix::UI::PinType::Vector4);
        c4vVal->defaultValue = "1.0, 0.5, 0.2, 1.0";

        auto maskNode = CreateRef<Engivix::UI::GraphNode>("maskNode", "ComponentMask");
        maskNode->nodeType = "ComponentMask";
        auto* maskIn = maskNode->addInputPin("Input", Engivix::UI::PinType::Vector4);
        auto* maskR = maskNode->addInputPin("R", Engivix::UI::PinType::Boolean); maskR->defaultValue = "1";
        auto* maskG = maskNode->addInputPin("G", Engivix::UI::PinType::Boolean); maskG->defaultValue = "1";
        auto* maskB = maskNode->addInputPin("B", Engivix::UI::PinType::Boolean); maskB->defaultValue = "0";
        auto* maskA = maskNode->addInputPin("A", Engivix::UI::PinType::Boolean); maskA->defaultValue = "0";
        auto* maskOut = maskNode->addOutputPin("Result", Engivix::UI::PinType::Vector2);

        auto cfNode = CreateRef<Engivix::UI::GraphNode>("cfNode", "Constant Float");
        cfNode->nodeType = "ConstantFloat";
        auto* cfVal = cfNode->addOutputPin("Value", Engivix::UI::PinType::Float);
        cfVal->defaultValue = "0.75";

        auto appendNode = CreateRef<Engivix::UI::GraphNode>("appendNode", "AppendVector");
        appendNode->nodeType = "AppendVector";
        auto* appA = appendNode->addInputPin("A", Engivix::UI::PinType::Vector2);
        auto* appB = appendNode->addInputPin("B", Engivix::UI::PinType::Float);
        auto* appOut = appendNode->addOutputPin("Result", Engivix::UI::PinType::Vector3);

        graph->addNode(outNode);
        graph->addNode(c4vNode);
        graph->addNode(maskNode);
        graph->addNode(cfNode);
        graph->addNode(appendNode);

        // c4vVal -> maskIn
        auto l1 = CreateRef<Engivix::UI::GraphLink>("l1", c4vVal, maskIn);
        c4vVal->links.push_back(l1); maskIn->links.push_back(l1); graph->addLink(l1);

        // maskOut (Float2) -> appA
        auto l2 = CreateRef<Engivix::UI::GraphLink>("l2", maskOut, appA);
        maskOut->links.push_back(l2); appA->links.push_back(l2); graph->addLink(l2);

        // cfVal (Float) -> appB
        auto l3 = CreateRef<Engivix::UI::GraphLink>("l3", cfVal, appB);
        cfVal->links.push_back(l3); appB->links.push_back(l3); graph->addLink(l3);

        // appOut (Float3) -> outNode.BaseColor
        auto l4 = CreateRef<Engivix::UI::GraphLink>("l4", appOut, outNode->findInputPin("BaseColor"));
        appOut->links.push_back(l4); outNode->findInputPin("BaseColor")->links.push_back(l4); graph->addLink(l4);

        auto mat = CreateRef<MaterialAsset>();
        MaterialGraphCompiler compiler(mat);
        CompileResult result = compiler.Compile(graph);

        EXPECT_TRUE(result.Success);
        EXPECT_TRUE(result.Diagnostics.empty());

        EXPECT_EQ(compiler.GetPinInferredType(maskOut), MaterialValueType::Float2);
        EXPECT_EQ(compiler.GetPinInferredType(appOut), MaterialValueType::Float3);

        EXPECT_NE(result.Source.find("float2 mat_maskNode_Result"), std::string::npos);
        EXPECT_NE(result.Source.find("float3 mat_appendNode_Result"), std::string::npos);
    }

}
