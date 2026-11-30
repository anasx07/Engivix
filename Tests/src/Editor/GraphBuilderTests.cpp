#include <gtest/gtest.h>
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphBuilder.h"
#include "Engivix/Core/BlueprintCodeGenerator.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include <nlohmann/json.hpp>

using namespace Engivix::UI;

namespace Engivix {

    TEST(GraphBuilderTests, FluentNodeGraphGeneration) {
        Graph myGraph;

        // Build a node graph fluently
        auto addBuilder = BuildNodeGraph(myGraph)
            .SpawnNode("AddNode", {100, 100})
                .Input("A", PinType::Float).Value(5.0f)
                .Input("B", PinType::Float).Value(10.0f)
                .Output("Result", PinType::Float);

        auto printBuilder = BuildNodeGraph(myGraph)
            .SpawnNode("PrintNode", {300, 100})
                .Input("Message", PinType::Float)
                .ConnectFrom(addBuilder, "Result")
                .ConnectExecFrom(addBuilder);

        // Verify structure
        EXPECT_EQ(myGraph.getNodes().size(), 2);
        EXPECT_EQ(myGraph.getLinks().size(), 2); // 1 float data link + 1 exec flow link

        GraphNode* addNode = addBuilder.getNode();
        GraphNode* printNode = printBuilder.getNode();

        EXPECT_EQ(addNode->title, "AddNode");
        EXPECT_EQ(printNode->title, "PrintNode");

        GraphPin* pinA = addNode->findInputPin("A");
        EXPECT_NE(pinA, nullptr);
        EXPECT_EQ(pinA->defaultValue, "5.000000");

        GraphPin* pinB = addNode->findInputPin("B");
        EXPECT_NE(pinB, nullptr);
        EXPECT_EQ(pinB->defaultValue, "10.000000");

        // Verify executive link
        GraphPin* addThen = addNode->findOutputPin("Then");
        EXPECT_NE(addThen, nullptr);
        EXPECT_EQ(addThen->type, PinType::Execution);

        GraphPin* printExec = printNode->findInputPin("Execute");
        EXPECT_NE(printExec, nullptr);
        EXPECT_EQ(printExec->type, PinType::Execution);

        EXPECT_EQ(addThen->links.size(), 1);
        EXPECT_EQ(printExec->links.size(), 1);
    }

    TEST(GraphBuilderTests, ProceduralBlueprintCodeGeneration) {
        Graph bpGraph;

        // Build a graph programmatically using BuildNodeGraph DSL
        auto beginPlayBuilder = BuildNodeGraph(bpGraph)
            .SpawnNode("Begin Play", {100, 100});

        auto branchBuilder = BuildNodeGraph(bpGraph)
            .SpawnNode("Branch", {300, 100})
                .Input("Condition", PinType::Boolean).Value(true)
                .Output("True", PinType::Execution)
                .Output("False", PinType::Execution);

        auto setVarBuilder = BuildNodeGraph(bpGraph)
            .SpawnNode("Set Variable", {500, 100})
                .Input("Value", PinType::Float).Value(100.0f)
                .Output("Then", PinType::Execution);
        setVarBuilder.getNode()->variableId = "Health";

        // Connect them!
        beginPlayBuilder.ConnectExecTo(branchBuilder);
        branchBuilder.ConnectExecTo(setVarBuilder, "True", "Execute");

        // Generate Lua code
        std::string luaCode = BlueprintCodeGenerator::GenerateLua(&bpGraph, "PlayerEntity");
        
        // Generate C++ code
        std::string cppCode = BlueprintCodeGenerator::GenerateCpp(&bpGraph, "PlayerEntity");

        // Verify Lua code structure and contents
        EXPECT_TRUE(luaCode.find("function OnCreate()") != std::string::npos);
        EXPECT_TRUE(luaCode.find("Health = 100.000000") != std::string::npos);
        EXPECT_TRUE(luaCode.find("if true then") != std::string::npos);
        EXPECT_TRUE(luaCode.find("end") != std::string::npos);

        // Verify C++ code structure and contents
        EXPECT_TRUE(cppCode.find("class PlayerEntity : public Engivix::ScriptableEntity") != std::string::npos);
        EXPECT_TRUE(cppCode.find("void OnCreate() override") != std::string::npos);
        EXPECT_TRUE(cppCode.find("if (true) {") != std::string::npos);
        EXPECT_TRUE(cppCode.find("m_Health = 100.000000;") != std::string::npos);
        EXPECT_TRUE(cppCode.find("float m_Health = 0.0f;") != std::string::npos);
    }

    TEST(GraphBuilderTests, InputConfigSerializationVerification) {
        std::error_code ec;
        auto tempDir = std::filesystem::temp_directory_path() / "EngivixInputConfigTest";
        std::filesystem::create_directories(tempDir, ec);

        std::string configPath = (tempDir / "ProjectInput.input").string();
        std::replace(configPath.begin(), configPath.end(), '\\', '/');

        // 1. Serialize mapping structures to JSON
        nlohmann::json saveJson;
        saveJson["actions"] = nlohmann::json::array();
        
        nlohmann::json actJson;
        actJson["name"] = "Jump";
        actJson["keys"] = {"Space", "GamepadButtonA"};
        saveJson["actions"].push_back(actJson);

        saveJson["axes"] = nlohmann::json::array();
        nlohmann::json axisJson;
        axisJson["name"] = "MoveForward";
        axisJson["positive"] = "W";
        axisJson["negative"] = "S";
        axisJson["gamepad_axis"] = "LeftY";
        axisJson["scale"] = 1.0f;
        saveJson["axes"].push_back(axisJson);

        std::ofstream out(configPath);
        ASSERT_TRUE(out.is_open());
        out << saveJson.dump(4);
        out.close();

        // 2. Deserialize / Parse the mapping back
        std::ifstream in(configPath);
        ASSERT_TRUE(in.is_open());
        nlohmann::json loadJson;
        in >> loadJson;
        in.close();

        // Verify structures
        ASSERT_TRUE(loadJson.contains("actions"));
        ASSERT_EQ(loadJson["actions"].size(), 1);
        EXPECT_EQ(loadJson["actions"][0]["name"], "Jump");
        ASSERT_EQ(loadJson["actions"][0]["keys"].size(), 2);
        EXPECT_EQ(loadJson["actions"][0]["keys"][0], "Space");

        ASSERT_TRUE(loadJson.contains("axes"));
        ASSERT_EQ(loadJson["axes"].size(), 1);
        EXPECT_EQ(loadJson["axes"][0]["name"], "MoveForward");
        EXPECT_EQ(loadJson["axes"][0]["positive"], "W");
        EXPECT_EQ(loadJson["axes"][0]["scale"], 1.0f);

        // Cleanup
        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(GraphBuilderTests, BlueprintSerializer_GhostNodesCleared) {
        RuntimeGraph rtGraph;
        // Pre-populate with 3 nodes
        rtGraph.Nodes["old_node_1"] = RuntimeNode{"old_node_1", "add", "Add"};
        rtGraph.Nodes["old_node_2"] = RuntimeNode{"old_node_2", "sub", "Subtract"};
        rtGraph.Nodes["old_node_3"] = RuntimeNode{"old_node_3", "mul", "Multiply"};
        EXPECT_EQ(rtGraph.Nodes.size(), 3u);

        // Deserializing a JSON with only 1 node must clear existing nodes (no ghost nodes!)
        nlohmann::json j;
        j["nodes"] = nlohmann::json::array({
            {{"id", "new_node_1"}, {"type", "print"}, {"title", "Print String"}}
        });

        BlueprintSerializer::DeserializeRuntimeGraph(j, &rtGraph);
        EXPECT_EQ(rtGraph.Nodes.size(), 1u);
        EXPECT_NE(rtGraph.Nodes.find("new_node_1"), rtGraph.Nodes.end());
        EXPECT_EQ(rtGraph.Nodes.find("old_node_1"), rtGraph.Nodes.end());
        EXPECT_EQ(rtGraph.Nodes.find("old_node_2"), rtGraph.Nodes.end());
        EXPECT_EQ(rtGraph.Nodes.find("old_node_3"), rtGraph.Nodes.end());
    }

    TEST(GraphBuilderTests, BlueprintSerializer_CorruptJSON_TryCatchHandling) {
        RuntimeGraph rtGraph;
        // Malformed nodes field (not an array, or malformed object)
        nlohmann::json badJson1 = {{"nodes", 12345}};
        EXPECT_NO_THROW(BlueprintSerializer::DeserializeRuntimeGraph(badJson1, &rtGraph));
        EXPECT_TRUE(rtGraph.Nodes.empty());

        nlohmann::json badJson2 = {{"nodes", nlohmann::json::array({"not_an_object", 42})}};
        EXPECT_NO_THROW(BlueprintSerializer::DeserializeRuntimeGraph(badJson2, &rtGraph));
        EXPECT_TRUE(rtGraph.Nodes.empty());

        // Corrupted file deserialization with bad types
        auto tempFile = std::filesystem::temp_directory_path() / "bad_bp.exbp";
        std::ofstream out(tempFile);
        out << "{ \"Handle\": \"not_a_number_and_broken\", \"name\": 99999, \"components\": [123], \"variables\": \"not_array\" }";
        out.close();

        Ref<BlueprintAsset> bp;
        bool result = false;
        EXPECT_NO_THROW({ result = BlueprintSerializer::Deserialize(tempFile.string(), bp); });
        EXPECT_TRUE(result); // Safe parsing recovers cleanly without crashing
        std::filesystem::remove(tempFile);
    }

    TEST(GraphBuilderTests, BlueprintCodeGenerator_CycleGuardsAndNullChecks) {
        Graph graph;

        // 1. Pure Math Cycle: Node A (Add) -> Node B (Add) -> Node A (Add)
        auto nodeA = CreateRef<GraphNode>("node_A", "Add");
        nodeA->nodeType = "add";
        auto aInA = nodeA->addInputPin("A", PinType::Float);
        auto aInB = nodeA->addInputPin("B", PinType::Float);
        auto aOut = nodeA->addOutputPin("Result", PinType::Float);

        auto nodeB = CreateRef<GraphNode>("node_B", "Add");
        nodeB->nodeType = "add";
        auto bInA = nodeB->addInputPin("A", PinType::Float);
        auto bInB = nodeB->addInputPin("B", PinType::Float);
        auto bOut = nodeB->addOutputPin("Result", PinType::Float);

        graph.addNode(nodeA);
        graph.addNode(nodeB);

        // Connect A's Result to B's A, and B's Result to A's A
        graph.addLink(aOut, bInA);
        graph.addLink(bOut, aInA);

        // Connect B's Result to a Set Variable node
        auto setNode = CreateRef<GraphNode>("node_Set", "Set Variable");
        setNode->nodeType = "set_var";
        setNode->properties["VarName"] = "CycleVar";
        auto setVal = setNode->addInputPin("Value", PinType::Float);
        graph.addNode(setNode);
        graph.addLink(bOut, setVal);

        // 2. Execution Cycle: BeginPlay -> SeqA -> SeqB -> SeqA
        auto beginPlay = CreateRef<GraphNode>("node_BP", "Begin Play");
        beginPlay->nodeType = "event_begin_play";
        auto bpThen = beginPlay->addOutputPin("Then", PinType::Execution);
        graph.addNode(beginPlay);

        auto seqA = CreateRef<GraphNode>("node_SeqA", "Sequence");
        seqA->nodeType = "sequence";
        auto seqAIn = seqA->addInputPin("Exec", PinType::Execution);
        auto seqAThen0 = seqA->addOutputPin("Then 0", PinType::Execution);
        graph.addNode(seqA);

        auto seqB = CreateRef<GraphNode>("node_SeqB", "Sequence");
        seqB->nodeType = "sequence";
        auto seqBIn = seqB->addInputPin("Exec", PinType::Execution);
        auto seqBThen0 = seqB->addOutputPin("Then 0", PinType::Execution);
        graph.addNode(seqB);

        graph.addLink(bpThen, seqAIn);
        graph.addLink(seqAThen0, seqBIn);
        graph.addLink(seqBThen0, seqAIn); // Infinite execution loop!

        // 3. Null / Malformed link: Pin connected with null link
        auto brokenNode = CreateRef<GraphNode>("node_Broken", "Broken");
        auto brokenPin = brokenNode->addOutputPin("Exec", PinType::Execution);
        brokenPin->links.push_back(nullptr); // Broken link pointer!
        graph.addNode(brokenNode);

        // Both Lua and C++ code generation MUST terminate safely without crashing or hanging
        std::string luaCode;
        std::string cppCode;
        EXPECT_NO_THROW({ luaCode = BlueprintCodeGenerator::GenerateLua(&graph, "CycleEntity"); });
        EXPECT_NO_THROW({ cppCode = BlueprintCodeGenerator::GenerateCpp(&graph, "CycleEntity"); });

        EXPECT_FALSE(luaCode.empty());
        EXPECT_FALSE(cppCode.empty());
    }

    TEST(GraphBuilderTests, BlueprintCodeGenerator_RealVariableTypesAndGLMInclude) {
        Graph graph;

        // Add variables of different types and with special characters in names
        auto addVarNode = [&](const std::string& rawName, PinType type) {
            auto node = CreateRef<GraphNode>("get_" + rawName, "Get");
            node->nodeType = "get_var";
            node->properties["VarName"] = rawName;
            node->addOutputPin("Value", type);
            graph.addNode(node);
        };

        addVarNode("Player Health", PinType::Float);
        addVarNode("Score Count", PinType::Integer);
        addVarNode("Is Alive", PinType::Boolean);
        addVarNode("Player Name", PinType::String);
        addVarNode("World Velocity", PinType::Vector3);
        addVarNode("Screen Position", PinType::Vector2);
        addVarNode("1stWeapon", PinType::Integer); // starts with a digit

        std::string cppCode = BlueprintCodeGenerator::GenerateCpp(&graph, "Hero Character");

        // Verify #include <glm/glm.hpp> and <string>
        EXPECT_TRUE(cppCode.find("#include <glm/glm.hpp>") != std::string::npos);
        EXPECT_TRUE(cppCode.find("#include <string>") != std::string::npos);

        // Verify class name sanitized
        EXPECT_TRUE(cppCode.find("class Hero_Character : public Engivix::ScriptableEntity") != std::string::npos);

        // Verify real types used (NOT hardcoded float)
        EXPECT_TRUE(cppCode.find("float m_Player_Health = 0.0f;") != std::string::npos);
        EXPECT_TRUE(cppCode.find("int m_Score_Count = 0;") != std::string::npos);
        EXPECT_TRUE(cppCode.find("bool m_Is_Alive = false;") != std::string::npos);
        EXPECT_TRUE(cppCode.find("std::string m_Player_Name = \"\";") != std::string::npos);
        EXPECT_TRUE(cppCode.find("glm::vec3 m_World_Velocity = glm::vec3(0.0f);") != std::string::npos);
        EXPECT_TRUE(cppCode.find("glm::vec2 m_Screen_Position = glm::vec2(0.0f);") != std::string::npos);
        EXPECT_TRUE(cppCode.find("int m__1stWeapon = 0;") != std::string::npos);

        // Also verify Lua generation uses sanitized identifiers
        std::string luaCode = BlueprintCodeGenerator::GenerateLua(&graph, "Hero Character");
        EXPECT_TRUE(luaCode.find("-- Player_Health = 0") != std::string::npos);
        EXPECT_TRUE(luaCode.find("-- Score_Count = 0") != std::string::npos);
        EXPECT_TRUE(luaCode.find("-- Is_Alive = false") != std::string::npos);
        EXPECT_TRUE(luaCode.find("-- Player_Name = \"\"") != std::string::npos);
    }

}
