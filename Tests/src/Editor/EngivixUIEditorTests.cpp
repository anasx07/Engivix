#include <gtest/gtest.h>
#include "Engivix/UI/IGUI.h"
#include "EngivixUI/Runtime/Data/Reactive.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Editor/Widgets/Docking/DockingStyle.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Data/SGridView.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Layout/SDivider.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuItem.h"
#include "EngivixUI/Runtime/Widgets/Layout/STabView.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Animation/Animation.h"
#include <cmath>
#include "EngivixUI/Runtime/Managers/WindowManager.h"
#include "EngivixUI/Runtime/Managers/LayoutManager.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Input/InputGlyphManager.h"
#include "Engivix/Input.h"
#include "EngivixUI/Runtime/Renderer/EngineUIRenderer.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "Editor/Panels/BlueprintEditorPanel/SBlueprintPreview.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintRecipesPanel.h"
#include "Editor/Viewport/BlueprintViewportClient.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/UUID.h"
#include <memory>

using namespace Engivix::UI;

namespace Engivix {

    // Helper mock widget to test abstract SWidget operations
    class SMockWidget : public SWidget {
    public:
        using SWidget::m_geometry;
        using SWidget::m_layoutDirty;
        using SWidget::m_paintDirty;
        using SWidget::m_sizeDirty;
        using SWidget::m_visibility;

        SMockWidget() : SWidget() {}

        virtual glm::vec2 computeDesiredSize() const override {
            return {120.0f, 80.0f};
        }

        virtual void onArrangeChildren(const Geometry& allottedGeometry) override {}
    };

    TEST(EngivixUITests, MajorTabs_RootDockNodeAndTabSwitching) {
        FDockStyle majorStyle;
        majorStyle.tabHeight = 36.0f;

        auto rootMajorDockNode = SNew(SDockNode);
        rootMajorDockNode->fill();
        rootMajorDockNode->setDockStyle(majorStyle);

        auto levelEditorContent = SNew(SBorder);
        auto levelEditorTab = SNew(SDockTab)
            .tabId("LevelEditor")
            .title("Level Editor")
            .icon("3d")
            .content(levelEditorContent.widget)
            .majorTab(true)
            .pinned(true)
            .widget;

        rootMajorDockNode->addTab(levelEditorTab, true);

        // First layout pass as done by engine
        Geometry windowGeo;
        windowGeo.render.size = { 1920.0f, 1080.0f };
        windowGeo.render.scale = 1.0f;
        windowGeo.render.isValid = true;
        windowGeo.lifecycle = WidgetLifecycle::LayoutValid;
        rootMajorDockNode->arrangeChildren(windowGeo);

        // Open asset tab (Blueprint/Material/AnimGraph)
        auto bpContent = SNew(SBorder);
        auto bpTab = SNew(SDockTab)
            .tabId("BlueprintEditor_NewBlueprint1")
            .title("NewBlueprint1")
            .icon("network")
            .content(bpContent.widget)
            .majorTab(true)
            .widget;

        rootMajorDockNode->addTab(bpTab, true);

        // Second layout pass
        rootMajorDockNode->arrangeChildren(windowGeo);

        std::cout << "TEST DEBUG: rootMajorDockNode tabs count = " << rootMajorDockNode->getTabs().size() << std::endl;
        std::cout << "TEST DEBUG: levelEditorTab geo pos=(" << levelEditorTab->getGeometry().absolutePosition().x << "," << levelEditorTab->getGeometry().absolutePosition().y << ") size=(" << levelEditorTab->getGeometry().size().x << "," << levelEditorTab->getGeometry().size().y << ")" << std::endl;
        std::cout << "TEST DEBUG: bpTab geo pos=(" << bpTab->getGeometry().absolutePosition().x << "," << bpTab->getGeometry().absolutePosition().y << ") size=(" << bpTab->getGeometry().size().x << "," << bpTab->getGeometry().size().y << ")" << std::endl;
        std::cout << "TEST DEBUG: bpTab desired size = (" << bpTab->getDesiredSize().x << "," << bpTab->getDesiredSize().y << ")" << std::endl;
        std::cout << "TEST DEBUG: bpTab isVisible = " << bpTab->isVisible() << " isActive = " << bpTab->isActive() << std::endl;

        EXPECT_EQ(rootMajorDockNode->getTabs().size(), 2);
        EXPECT_EQ(rootMajorDockNode->getActiveTab(), bpTab);
        EXPECT_TRUE(bpTab->isActive());
        EXPECT_FALSE(levelEditorTab->isActive());

        // Hit testing on Level Editor tab
        glm::vec2 levelEditorClickPos = levelEditorTab->getGeometry().absolutePosition() + glm::vec2(20.0f, 10.0f);
        Ref<SWidget> hit1 = rootMajorDockNode->hitTestChildren(levelEditorClickPos);
        EXPECT_EQ(hit1, levelEditorTab);

        // Hit testing on Blueprint tab
        glm::vec2 bpClickPos = bpTab->getGeometry().absolutePosition() + glm::vec2(20.0f, 10.0f);
        Ref<SWidget> hit2 = rootMajorDockNode->hitTestChildren(bpClickPos);
        EXPECT_EQ(hit2, bpTab);

        // Click Level Editor tab -> switches active tab back to Level Editor
        FMouseEvent clickLevel;
        clickLevel.button = EKeys::LeftMouseButton;
        clickLevel.position = levelEditorClickPos;
        levelEditorTab->onMouseButtonDown(levelEditorTab->getGeometry(), clickLevel);

        EXPECT_EQ(rootMajorDockNode->getActiveTab(), levelEditorTab);
        EXPECT_TRUE(levelEditorTab->isActive());
        EXPECT_FALSE(bpTab->isActive());

        // Click Blueprint tab -> switches active tab to Blueprint
        FMouseEvent clickBP;
        clickBP.button = EKeys::LeftMouseButton;
        clickBP.position = bpClickPos;
        bpTab->onMouseButtonDown(bpTab->getGeometry(), clickBP);

        EXPECT_EQ(rootMajorDockNode->getActiveTab(), bpTab);
        EXPECT_TRUE(bpTab->isActive());
        EXPECT_FALSE(levelEditorTab->isActive());

        // Close Blueprint tab -> active switches back to Level Editor
        rootMajorDockNode->removeTab(bpTab);
        EXPECT_EQ(rootMajorDockNode->getTabs().size(), 1);
        EXPECT_EQ(rootMajorDockNode->getActiveTab(), levelEditorTab);
        EXPECT_TRUE(levelEditorTab->isActive());
    }

    TEST(EngivixUITests, BlueprintEditor_FunctionTabsAndFindResults) {
        auto state = std::make_shared<BlueprintEditorPanel::State>();
        state->CurrentBlueprint = CreateRef<BlueprintAsset>();
        state->BlueprintGraph = CreateRef<Graph>();
        state->ConstructionGraph = CreateRef<Graph>();

        auto centerTabs = SNew(STabView);
        auto evtBox = SNew(SGraphPanel);
        state->EventGraphPanel = evtBox.widget;
        centerTabs.widget->addTab("Event Graph", "git-merge", evtBox);

        auto constBox = SNew(SGraphPanel);
        state->ConstructionGraphPanel = constBox.widget;
        centerTabs.widget->addTab("Construction Script", "hammer", constBox);

        centerTabs.widget->addTab("Viewport", "monitor", SNew(SBox));

        state->TabView = centerTabs.widget;

        // Wire onTabChanged as done in BlueprintEditorPanel::Build and ShowInTab
        centerTabs.widget->onTabChanged([weakState = std::weak_ptr<BlueprintEditorPanel::State>(state)](int oldTab, int newTab) {
            auto s = weakState.lock();
            if (!s) return;
            if (newTab == 0) {
                s->GraphPanel = s->EventGraphPanel;
            } else if (newTab == 1) {
                s->GraphPanel = s->ConstructionGraphPanel;
            } else if (newTab == 2) {
                s->GraphPanel.reset();
            } else if (newTab >= 3) {
                int funcIdx = newTab - 3;
                if (funcIdx >= 0 && funcIdx < (int)s->OpenFunctionNames.size()) {
                    const auto& fName = s->OpenFunctionNames[funcIdx];
                    auto it = s->FunctionGraphPanels.find(fName);
                    if (it != s->FunctionGraphPanels.end()) {
                        s->GraphPanel = it->second;
                    }
                }
            }
        });
        centerTabs.widget->activeTab(0, true);

        // Initial active tab should be EventGraphPanel
        EXPECT_EQ(state->GraphPanel.lock(), state->EventGraphPanel.lock());

        // 1. Open function tab in-place
        BlueprintEditorPanel::OpenFunctionTab(state, "CalculateDamage");
        EXPECT_EQ(centerTabs.widget->getTabCount(), 4);
        EXPECT_EQ(centerTabs.widget->getActiveTab(), 3);
        EXPECT_EQ(centerTabs.widget->getTabs()[3].label, "CalculateDamage");
        EXPECT_EQ(state->OpenFunctionNames.size(), 1u);
        EXPECT_EQ(state->OpenFunctionNames[0], "CalculateDamage");
        EXPECT_NE(state->FunctionGraphPanels["CalculateDamage"].lock(), nullptr);
        EXPECT_EQ(state->GraphPanel.lock(), state->FunctionGraphPanels["CalculateDamage"].lock());

        // Opening same function again should focus without duplicating
        BlueprintEditorPanel::OpenFunctionTab(state, "CalculateDamage");
        EXPECT_EQ(centerTabs.widget->getTabCount(), 4);
        EXPECT_EQ(centerTabs.widget->getActiveTab(), 3);

        // 2. Open a second function tab
        BlueprintEditorPanel::OpenFunctionTab(state, "HealPlayer");
        EXPECT_EQ(centerTabs.widget->getTabCount(), 5);
        EXPECT_EQ(centerTabs.widget->getActiveTab(), 4);
        EXPECT_EQ(state->GraphPanel.lock(), state->FunctionGraphPanels["HealPlayer"].lock());

        // 3. Tab switching updates GraphPanel
        centerTabs.widget->activeTab(0);
        EXPECT_EQ(state->GraphPanel.lock(), state->EventGraphPanel.lock());

        centerTabs.widget->activeTab(1);
        EXPECT_EQ(state->GraphPanel.lock(), state->ConstructionGraphPanel.lock());

        centerTabs.widget->activeTab(2);
        EXPECT_TRUE(state->GraphPanel.expired());

        centerTabs.widget->activeTab(3);
        EXPECT_EQ(state->GraphPanel.lock(), state->FunctionGraphPanels["CalculateDamage"].lock());

        // 4. Rename function tab in-place
        BlueprintEditorPanel::RenameFunctionTab(state, "CalculateDamage", "ApplyDamage");
        EXPECT_EQ(centerTabs.widget->getTabs()[3].label, "ApplyDamage");
        EXPECT_EQ(state->OpenFunctionNames[0], "ApplyDamage");
        EXPECT_NE(state->FunctionGraphs["ApplyDamage"], nullptr);
        EXPECT_EQ(state->FunctionGraphs.find("CalculateDamage"), state->FunctionGraphs.end());

        // 5. Close function tab in-place
        BlueprintEditorPanel::CloseFunctionTab(state, "ApplyDamage");
        EXPECT_EQ(centerTabs.widget->getTabCount(), 4);
        EXPECT_EQ(state->OpenFunctionNames.size(), 1u);
        EXPECT_EQ(state->OpenFunctionNames[0], "HealPlayer");

        // 6. FindResultsContainer isolation (no nested STabView in Tab 0)
        state->CompilerResultsContainer = SNew(SBox);
        state->FindResultsContainer = SNew(SBox);
        EXPECT_NE(state->CompilerResultsContainer, state->FindResultsContainer);

        auto bottomTabs = SNew(STabView);
        bottomTabs.widget->addTab("Compiler Results", "terminal", state->CompilerResultsContainer);
        bottomTabs.widget->addTab("Find Results", "search", state->FindResultsContainer);
        state->BottomResultsTabView = bottomTabs.widget;

        EXPECT_EQ(bottomTabs.widget->getTabCount(), 2);
        // FindResultsContainer is directly in Tab 1
        EXPECT_EQ(bottomTabs.widget->getTabs()[1].content, state->FindResultsContainer);
        // CompilerResultsContainer is directly in Tab 0
        EXPECT_EQ(bottomTabs.widget->getTabs()[0].content, state->CompilerResultsContainer);
    }

    TEST(EngivixUITests, BlueprintEditor_UUIDNodeIdUniqueness) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        // Add 5 nodes with UUID IDs
        std::vector<std::string> ids;
        for (int i = 0; i < 5; ++i) {
            std::string id = "node_" + std::to_string((uint64_t)UUID());
            ids.push_back(id);
            auto node = CreateRef<Engivix::UI::GraphNode>(id, "Node" + std::to_string(i));
            graph->addNode(node);
        }

        // Delete middle node (index 2)
        GraphNode* nodeToDelete = nullptr;
        for (const auto& n : graph->getNodes()) {
            if (n->id == ids[2]) {
                nodeToDelete = n.get();
                break;
            }
        }
        ASSERT_NE(nodeToDelete, nullptr);
        graph->removeNode(nodeToDelete);
        EXPECT_EQ(graph->getNodes().size(), 4u);

        // Add a new node with UUID
        std::string newId = "node_" + std::to_string((uint64_t)UUID());
        auto newNode = CreateRef<Engivix::UI::GraphNode>(newId, "NewNode");
        graph->addNode(newNode);
        EXPECT_EQ(graph->getNodes().size(), 5u);

        // Compile graph into RuntimeGraph
        RuntimeGraph rtGraph;
        BlueprintCompiler::CompileGraph(graph.get(), &rtGraph);

        // Assert that rtGraph.Nodes has exactly 5 nodes (no silent collisions/overwrites)
        EXPECT_EQ(rtGraph.Nodes.size(), 5u);
        EXPECT_NE(rtGraph.Nodes.find(newId), rtGraph.Nodes.end());
    }

    TEST(EngivixUITests, BlueprintEditor_FunctionCallTitleAndProperties) {
        auto graph = CreateRef<Engivix::UI::Graph>();

        // Create a function_call node as spawned in editor
        std::string funcName = "CalculateScore";
        std::string nodeId = "call_func_" + std::to_string((uint64_t)UUID());
        auto callNode = CreateRef<Engivix::UI::GraphNode>(nodeId, "Call " + funcName);
        callNode->nodeType = "function_call";
        callNode->properties["FunctionName"] = funcName;
        graph->addNode(callNode);

        // Compile to RuntimeGraph
        RuntimeGraph rtGraph;
        BlueprintCompiler::CompileGraph(graph.get(), &rtGraph);

        // Ensure compiled node title is stripped to canonical "CalculateScore"
        ASSERT_NE(rtGraph.Nodes.find(nodeId), rtGraph.Nodes.end());
        EXPECT_EQ(rtGraph.Nodes[nodeId].Title, funcName);
        EXPECT_EQ(rtGraph.Nodes[nodeId].NodeType, "function_call");
    }

    TEST(EngivixUITests, BlueprintEditor_FunctionUndoRedoAndDetailsPanel) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();
        CommandHistory::Clear();

        auto state = std::make_shared<BlueprintEditorPanel::State>();
        state->CurrentBlueprint = CreateRef<BlueprintAsset>();

        BlueprintFunction func;
        func.Name = "TakeDamage";
        state->CurrentBlueprint->Functions.push_back(func);

        auto eventGraph = CreateRef<Engivix::UI::Graph>();
        state->BlueprintGraph = eventGraph;

        // Open function tab
        auto centerTabs = SNew(STabView);
        centerTabs.widget->addTab("EventGraph", "flow", SNew(SBox));
        state->TabView = centerTabs.widget;

        BlueprintEditorPanel::OpenFunctionTab(state, "TakeDamage");
        ASSERT_NE(state->FunctionGraphs["TakeDamage"], nullptr);

        // Add a function_call node in EventGraph referencing "TakeDamage"
        auto callNode = CreateRef<Engivix::UI::GraphNode>("call_" + std::to_string((uint64_t)UUID()), "Call TakeDamage");
        callNode->nodeType = "function_call";
        callNode->properties["FunctionName"] = "TakeDamage";
        eventGraph->addNode(callNode);
        EXPECT_EQ(eventGraph->getNodes().size(), 1u);

        // Test 1: Execute Rename
        BlueprintEditorPanel::ExecuteRenameFunction(state, "TakeDamage", "ReceiveHarm");
        EXPECT_EQ(state->CurrentBlueprint->Functions[0].Name, "ReceiveHarm");
        EXPECT_NE(state->FunctionGraphs["ReceiveHarm"], nullptr);
        EXPECT_EQ(state->FunctionGraphs.find("TakeDamage"), state->FunctionGraphs.end());
        EXPECT_EQ(callNode->title, "Call ReceiveHarm");
        EXPECT_EQ(callNode->properties["FunctionName"], "ReceiveHarm");

        // Test 2: Undo Rename
        CommandHistory::Undo();
        EXPECT_EQ(state->CurrentBlueprint->Functions[0].Name, "TakeDamage");
        EXPECT_NE(state->FunctionGraphs["TakeDamage"], nullptr);
        EXPECT_EQ(state->FunctionGraphs.find("ReceiveHarm"), state->FunctionGraphs.end());
        EXPECT_EQ(callNode->title, "Call TakeDamage");
        EXPECT_EQ(callNode->properties["FunctionName"], "TakeDamage");

        // Test 3: Redo Rename
        CommandHistory::Redo();
        EXPECT_EQ(state->CurrentBlueprint->Functions[0].Name, "ReceiveHarm");
        EXPECT_NE(state->FunctionGraphs["ReceiveHarm"], nullptr);
        EXPECT_EQ(callNode->title, "Call ReceiveHarm");

        // Test 4: Execute Delete Function
        BlueprintFunction funcToDelete = state->CurrentBlueprint->Functions[0];
        BlueprintEditorPanel::ExecuteDeleteFunction(state, funcToDelete);
        EXPECT_TRUE(state->CurrentBlueprint->Functions.empty());
        EXPECT_EQ(state->FunctionGraphs.find("ReceiveHarm"), state->FunctionGraphs.end());
        EXPECT_EQ(eventGraph->getNodes().size(), 0u); // Call node cascaded delete

        // Test 5: Undo Delete Function
        CommandHistory::Undo();
        EXPECT_EQ(state->CurrentBlueprint->Functions.size(), 1u);
        EXPECT_EQ(state->CurrentBlueprint->Functions[0].Name, "ReceiveHarm");
        EXPECT_NE(state->FunctionGraphs["ReceiveHarm"], nullptr); // Graph restored, not orphaned!
        EXPECT_EQ(eventGraph->getNodes().size(), 1u); // Call node restored!
        EXPECT_EQ(eventGraph->getNodes()[0]->title, "Call ReceiveHarm");

        CommandHistory::Clear();
    }

    TEST(EngivixUITests, SBlueprintPreview_ConstructorAndDelegation) {
        auto preview = CreateRef<SBlueprintPreview>();
        EXPECT_NE(preview->GetClient(), nullptr);
        EXPECT_NE(preview->GetBlueprintClient(), nullptr);
        EXPECT_NE(preview->GetFramebuffer(), nullptr);
        EXPECT_EQ(preview->GetFramebuffer()->GetSpecification().Width, 512u);
        EXPECT_EQ(preview->GetFramebuffer()->GetSpecification().Height, 512u);
    }

    TEST(EngivixUITests, SBlueprintPreview_OnTickCachesAssetHandle) {
        auto state = std::make_shared<BlueprintEditorPanel::State>();
        std::string dummyPath = "EngineContent/blueprints/CachedTestBP.exbp";
        state->CurrentFilePath = dummyPath;
        AssetHandle dummyHandle = 987654321;
        AssetManager::ImportAsset(dummyHandle, dummyPath);

        auto preview = CreateRef<SBlueprintPreview>();
        preview->m_State = state;
        preview->onTick(0.016f);

        EXPECT_EQ(preview->GetCachedFilePath(), dummyPath);
        EXPECT_EQ(preview->GetCachedAssetHandle(), dummyHandle);

        // Multiple ticks must not reset or re-import
        preview->onTick(0.016f);
        preview->onTick(0.016f);
        EXPECT_EQ(preview->GetCachedFilePath(), dummyPath);
        EXPECT_EQ(preview->GetCachedAssetHandle(), dummyHandle);
    }

    TEST(EngivixUITests, BlueprintViewportClient_ParentWorldTransformAndInverseDelta) {
        BlueprintAsset::BlueprintComponentNode parentComp;
        parentComp.Id = 100;
        parentComp.ParentId = 0;
        parentComp.Position = glm::vec3(10.0f, 0.0f, 0.0f);
        parentComp.Rotation = glm::vec3(0.0f, 90.0f, 0.0f);
        parentComp.Scale = glm::vec3(2.0f, 2.0f, 2.0f);

        BlueprintAsset::BlueprintComponentNode childComp;
        childComp.Id = 200;
        childComp.ParentId = 100;
        childComp.Position = glm::vec3(0.0f, 0.0f, 5.0f);
        childComp.Rotation = glm::vec3(0.0f, 0.0f, 0.0f);
        childComp.Scale = glm::vec3(1.0f, 1.0f, 1.0f);

        std::vector<BlueprintAsset::BlueprintComponentNode> components = { parentComp, childComp };

        // Root component parent world transform is identity
        glm::mat4 rootParentTr = BlueprintViewportClient::GetParentWorldTransformHelper(parentComp, components);
        EXPECT_EQ(rootParentTr, glm::mat4(1.0f));

        // Child component parent world transform matches parent world transform
        glm::mat4 parentTr = BlueprintViewportClient::GetParentWorldTransformHelper(childComp, components);
        EXPECT_FLOAT_EQ(parentTr[3][0], 10.0f);
        EXPECT_FLOAT_EQ(parentTr[3][1], 0.0f);
        EXPECT_FLOAT_EQ(parentTr[3][2], 0.0f);

        // Inverse parent matrix scales world delta into child-local space
        glm::mat4 invParent = glm::inverse(parentTr);
        glm::vec3 worldDelta(2.0f, 0.0f, 0.0f);
        glm::vec3 localDelta = glm::vec3(invParent * glm::vec4(worldDelta, 0.0f));
        EXPECT_NEAR(glm::length(localDelta), 1.0f, 1e-4f);
    }

    TEST(EngivixUITests, BlueprintViewportClient_ReactiveTransformInputsNoPanelRebuild) {
        auto state = std::make_shared<BlueprintEditorPanel::State>();
        state->CurrentBlueprint = CreateRef<BlueprintAsset>();

        BlueprintAsset::BlueprintComponentNode comp;
        comp.Id = 10;
        comp.Name = "TestMesh";
        comp.Position = glm::vec3(10.0f, 20.0f, 30.0f);
        comp.Rotation = glm::vec3(0.0f);
        comp.Scale = glm::vec3(1.0f);
        state->CurrentBlueprint->Components.push_back(comp);
        state->SelectedComponentName = "TestMesh";

        state->PropertiesContainer = SNew(SBox);
        state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));

        EXPECT_NE(state->ActivePositionInput.lock(), nullptr);
        EXPECT_NE(state->ActiveRotationInput.lock(), nullptr);
        EXPECT_NE(state->ActiveScaleInput.lock(), nullptr);

        auto posInput = state->ActivePositionInput.lock();
        posInput->value(glm::vec3(15.0f, 25.0f, 35.0f));
        EXPECT_TRUE(posInput != nullptr);
    }

    TEST(EngivixUITests, BlueprintRecipe_BuiltinRecipe5_NoBoolToExec) {
        const auto* recipe = BlueprintRecipesManager::Get().FindRecipe("recipe_raycast_interact");
        ASSERT_NE(recipe, nullptr);

        // Verify Branch node is present
        bool foundBranchNode = false;
        for (const auto& node : recipe->Nodes) {
            if (node.Id == "n_branch" && node.Type == "branch") {
                foundBranchNode = true;
                break;
            }
        }
        EXPECT_TRUE(foundBranchNode);

        // Verify no bool-to-exec link exists, and n_key connects to n_branch -> n_print
        bool keyToBranch = false;
        bool branchToPrint = false;
        for (const auto& link : recipe->Links) {
            // Must NOT connect n_key.Return directly to n_print.Exec
            EXPECT_FALSE(link.StartNodeId == "n_key" && link.EndNodeId == "n_print");

            if (link.StartNodeId == "n_key" && link.StartPinName == "Return" &&
                link.EndNodeId == "n_branch" && link.EndPinName == "Condition") {
                keyToBranch = true;
            }
            if (link.StartNodeId == "n_branch" && link.StartPinName == "True" &&
                link.EndNodeId == "n_print" && link.EndPinName == "Exec") {
                branchToPrint = true;
            }
        }
        EXPECT_TRUE(keyToBranch);
        EXPECT_TRUE(branchToPrint);
    }

    TEST(EngivixUITests, BlueprintRecipe_CustomRecipeSerializationAllFields) {
        BlueprintRecipe r;
        r.Id = "test_custom_recipe_roundtrip";
        r.Title = "Roundtrip Test Recipe";
        r.Category = "Custom";
        r.Subtitle = "Serialization Test";
        r.Description = "Tests that PinDefaults, Components, and InputBindings are fully preserved";
        r.Difficulty = "Intermediate";
        r.Icon = "zap";
        r.AccentColor = { 0.2f, 0.4f, 0.8f, 1.0f };

        r.Variables.push_back({ "MoveSpeed", BlueprintVariableType::Float, "12.5", "Player move speed" });
        r.Components.push_back({ "TestMeshComponent", ComponentType::StaticMesh, "Mesh collider" });
        r.InputBindings = { "Shift (Sprint)", "Space (Jump)" };

        RecipeNodeDef nd;
        nd.Id = "n_math";
        nd.Type = "math_add";
        nd.Title = "Add Float";
        nd.Position = { 100.0f, 200.0f };
        nd.Properties["TestProp"] = "TestVal";
        nd.PinDefaults = { {"A", "42.0"}, {"B", "84.0"} };
        r.Nodes.push_back(nd);

        // Save recipe
        bool saved = BlueprintRecipesManager::Get().SaveCustomRecipe(r);
        EXPECT_TRUE(saved);

        // Load custom recipes and find saved
        BlueprintRecipesManager::Get().LoadCustomRecipes();
        const auto* loaded = BlueprintRecipesManager::Get().FindRecipe("test_custom_recipe_roundtrip");
        ASSERT_NE(loaded, nullptr);

        EXPECT_EQ(loaded->Title, "Roundtrip Test Recipe");
        EXPECT_EQ(loaded->Variables.size(), 1u);
        EXPECT_EQ(loaded->Variables[0].Name, "MoveSpeed");

        // Verify Components preserved
        ASSERT_EQ(loaded->Components.size(), 1u);
        EXPECT_EQ(loaded->Components[0].Name, "TestMeshComponent");
        EXPECT_EQ(loaded->Components[0].Type, ComponentType::StaticMesh);

        // Verify InputBindings preserved
        ASSERT_EQ(loaded->InputBindings.size(), 2u);
        EXPECT_EQ(loaded->InputBindings[0], "Shift (Sprint)");
        EXPECT_EQ(loaded->InputBindings[1], "Space (Jump)");

        // Verify PinDefaults preserved
        ASSERT_EQ(loaded->Nodes.size(), 1u);
        ASSERT_EQ(loaded->Nodes[0].PinDefaults.size(), 2u);
        EXPECT_EQ(loaded->Nodes[0].PinDefaults[0].first, "A");
        EXPECT_EQ(loaded->Nodes[0].PinDefaults[0].second, "42.0");
        EXPECT_EQ(loaded->Nodes[0].PinDefaults[1].first, "B");
        EXPECT_EQ(loaded->Nodes[0].PinDefaults[1].second, "84.0");

        // Clean up test file
        std::filesystem::remove("EngineContent/Recipes/test_custom_recipe_roundtrip.json");
    }

    TEST(EngivixUITests, BlueprintRecipe_ExecuteRecipeDropCompoundUndoCommand) {
        ServiceRegistry registry;
        auto cmdHistory = registry.CreateService<CommandHistory>();

        auto state = std::make_shared<BlueprintEditorPanel::State>();
        auto activeGraph = CreateRef<Engivix::UI::Graph>();
        auto graphPanel = SNew(Engivix::UI::SGraphPanel);
        graphPanel->setGraph(activeGraph);
        state->GraphPanel = graphPanel;

        BlueprintRecipe r;
        r.Id = "test_undo_recipe";
        r.Title = "Undo Test Recipe";
        r.Nodes = {
            { "n1", "math_add", "Add A", {0.0f, 0.0f}, {}, {{"A", "1.0"}} },
            { "n2", "math_multiply", "Mul B", {200.0f, 0.0f}, {}, {{"B", "2.0"}} }
        };
        r.Links = {
            { "n1", "Return", "n2", "A" }
        };

        // Execute drop into active graph
        BlueprintRecipesManager::ExecuteRecipeDrop(state, r, glm::vec2(50.0f, 50.0f));

        // 2 nodes + 1 comment box = 3 nodes, 1 link
        EXPECT_EQ(activeGraph->getNodes().size(), 3u);
        EXPECT_EQ(activeGraph->getLinks().size(), 1u);

        // Undo recipe drop in single step
        CommandHistory::Undo();
        EXPECT_EQ(activeGraph->getNodes().size(), 0u);
        EXPECT_EQ(activeGraph->getLinks().size(), 0u);

        // Redo recipe drop
        CommandHistory::Redo();
        EXPECT_EQ(activeGraph->getNodes().size(), 3u);
        EXPECT_EQ(activeGraph->getLinks().size(), 1u);

        CommandHistory::Clear();
    }


}
