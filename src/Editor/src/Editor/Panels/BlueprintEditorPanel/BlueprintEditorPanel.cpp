// Force Recompile BlueprintEditorPanel.cpp
#include "BlueprintEditorPanel.h"
#include "BlueprintPinCommands.h"
#include "BlueprintRecipesPanel.h"
#include "EditorApp.h"
#include "Engivix/Application.h"
#include "SBlueprintPreview.h"
#include "Engivix/Core/BlueprintCodeGenerator.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Core/GraphSerialization.h"

#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/UUID.h"
#include "Engivix/Core/Log.h"
#include "Editor/EditorUI.h"

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/STabView.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"

#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Editor/GraphNodes/Commands/GraphCommands.h"
#include "EngivixUI/Runtime/Undo/UndoStack.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphActionMenu.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "Editor/Viewport/BlueprintViewportClient.h"

#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/UI/Widgets/SAudioAssetPathPicker.h"
#include "Engivix/Core/CommandHistory.h"

namespace Engivix {

using State = BlueprintEditorPanel::State;

std::unordered_map<std::string, std::shared_ptr<BlueprintEditorPanel::State>> BlueprintEditorPanel::s_ActiveEditors;

void BlueprintEditorPanel::State::MarkDirty() {
    IsDirty = true;
    if (auto tab = DockTab.lock()) {
        tab->setDirty(true);
    }
}

void BlueprintEditorPanel::SaveBlueprint(std::shared_ptr<State> state) {
    if (!state || state->CurrentFilePath.empty() || !state->CurrentBlueprint) return;

    nlohmann::json editorData;
    if (state->BlueprintGraph) editorData["main_graph"] = nlohmann::json::parse(BlueprintCompiler::SerializeEditorGraph(state->BlueprintGraph.get()));
    if (state->ConstructionGraph) editorData["construction_graph"] = nlohmann::json::parse(BlueprintCompiler::SerializeEditorGraph(state->ConstructionGraph.get()));
    editorData["functions"] = nlohmann::json::array();
    for (const auto& func : state->CurrentBlueprint->Functions) {
        auto it = state->FunctionGraphs.find(func.Name);
        if (it != state->FunctionGraphs.end() && it->second) {
            nlohmann::json funcData;
            funcData["name"] = func.Name;
            funcData["graph"] = nlohmann::json::parse(BlueprintCompiler::SerializeEditorGraph(it->second.get()));
            editorData["functions"].push_back(funcData);
        }
    }
    state->CurrentBlueprint->EditorData = editorData.dump();

    if (!state->CurrentBlueprint->GeneratedClass) {
        state->CurrentBlueprint->GeneratedClass = std::make_shared<BlueprintGeneratedClass>();
    }
    if (!state->CurrentBlueprint->GeneratedClass->MainGraph) {
        state->CurrentBlueprint->GeneratedClass->MainGraph = std::make_shared<RuntimeGraph>();
    }
    if (!state->CurrentBlueprint->GeneratedClass->ConstructionGraph) {
        state->CurrentBlueprint->GeneratedClass->ConstructionGraph = std::make_shared<RuntimeGraph>();
    }
    if (state->BlueprintGraph) {
        BlueprintCompiler::CompileGraph(state->BlueprintGraph.get(), state->CurrentBlueprint->GeneratedClass->MainGraph.get());
    }
    if (state->ConstructionGraph) {
        BlueprintCompiler::CompileGraph(state->ConstructionGraph.get(), state->CurrentBlueprint->GeneratedClass->ConstructionGraph.get());
    }
    for (auto& func : state->CurrentBlueprint->Functions) {
        if (!func.Graph) func.Graph = std::make_shared<RuntimeGraph>();
        auto it = state->FunctionGraphs.find(func.Name);
        if (it != state->FunctionGraphs.end() && it->second) {
            BlueprintCompiler::CompileGraph(it->second.get(), func.Graph.get());
        }
    }
    if (state->BlueprintGraph) {
        auto compiledIR = BlueprintIRBuilder::BuildFromRuntimeGraph(
            state->CurrentBlueprint->GeneratedClass->MainGraph.get(),
            state->CurrentBlueprint->Variables,
            state->CurrentBlueprint->Functions
        );
        if (compiledIR) {
            state->CurrentBlueprint->GeneratedClass->CompiledIR = compiledIR;
            state->DebugIR = compiledIR;
        }
    }

    BlueprintSerializer::Serialize(state->CurrentFilePath, state->CurrentBlueprint);
    
    AssetHandle bpHandle = state->CurrentBlueprint->Handle;
    if (!bpHandle) {
        bpHandle = AssetManager::ImportAsset(state->CurrentFilePath);
        state->CurrentBlueprint->Handle = bpHandle;
    }
    if (bpHandle) {
        AssetManager::ImportAsset(bpHandle, state->CurrentFilePath);
        AssetManager::AddAssetToCache(bpHandle, state->CurrentBlueprint);

        // Live-update all instances of this blueprint placed in the active scene!
        if (auto scene = Application::Get().GetActiveScene()) {
            scene->GetRegistry().view<BlueprintComponent>().each([scene, bpHandle](auto e, auto& bc) {
                if (bc.BlueprintAsset == bpHandle) {
                    bc.IsInstanced = false;
                    scene->RebuildBlueprintInstances(Entity(e, scene.get()));
                }
            });
        }
    }
    
    state->IsDirty = false;
    if (auto tab = state->DockTab.lock()) {
        tab->setDirty(false);
    }
    ENG_CORE_INFO("Blueprint saved: {}", state->CurrentFilePath);
}

// ============================================================================
// Node Properties Sidebar
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildNodePropertiesPanel(const std::shared_ptr<BlueprintEditorPanel::State>& state, Ref<Engivix::UI::GraphNode> node) {
    using namespace Engivix::UI;
    if (!node) {
        auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("Blueprint Properties").bold().fontSize(14).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))];
        if (state->CurrentBlueprint) {
            *container << vSlot().autoHeight()[
                SNew(STextBlock).text("Name: " + state->CurrentBlueprint->BlueprintName).color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f))];
            std::string comps = "Components: ";
            for (auto& c : state->CurrentBlueprint->ComponentTypes) comps += c + " ";
            *container << vSlot().autoHeight()[
                SNew(STextBlock).text(comps).color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f))];
        }
        return SNew(SScrollBox)[container];
    }

    auto container = SNew(SVerticalBox).spacing(8);
    auto header = Engivix::UI::Border()
        .color(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f)).p(10, 6)
        [SNew(STextBlock).text(node->title).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))];
    *container << vSlot().autoHeight()[header];

    auto propsBox = SNew(SVerticalBox).spacing(8).padding(8, 4);
    for (auto& pin : node->inputPins) {
        if (pin->isConnected()) continue;
        auto row = SNew(SHorizontalBox).spacing(8);
        *row << hSlot().basis(100).vCenter()[
            SNew(STextBlock).text(pin->name).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))];
        if (pin->type == Engivix::UI::PinType::Float || pin->type == Engivix::UI::PinType::String || pin->type == Engivix::UI::PinType::Integer) {
            auto edit = SNew(SEditableText).text(pin->defaultValue)
                .onTextCommitted([pin](const std::string& val) { pin->defaultValue = val; });
            edit->hFill();
            auto box = Engivix::UI::Border()
                .color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)[edit];
            box.widget->hFill(); box.widget->heightOverride(24.0f);
            *row << hSlot().fill().vCenter()[box];
        } else {
            *row << hSlot().fill().vCenter()[
                SNew(STextBlock).text(pin->defaultValue.empty() ? "..." : pin->defaultValue).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))];
        }
        *propsBox << vSlot().autoHeight()[row];
    }
    *container << vSlot().autoHeight()[propsBox];
    return SNew(SScrollBox)[container];
}

// ============================================================================
// Toolbar
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildToolbar(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
    using namespace Engivix::UI;
    return SNew(SBorder)
        .backgroundColor(editor::EditorColors::BackgroundLight).padding(8)
        [
            SNew(SHorizontalBox).spacing(8)
            + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Blueprint Editor").bold().fontSize(14).color(editor::EditorColors::TextPrimary)]
            + hSlot().autoWidth().vCenter()[SNew(SButton).text("Compile").primary().onClicked([state]() {
                BlueprintEditorPanel::RunCompilation(state);

                bool hasErrors = false;
                for (const auto& msg : state->CompileMessages) {
                    if (msg.Severity == CompileMessage::Level::Error) {
                        hasErrors = true;
                        break;
                    }
                }

                if (hasErrors) {
                    ENG_CORE_WARN("Blueprint compilation aborted due to errors: {}", state->CurrentFilePath);
                    if (state->CompilerResultsContainer) {
                        state->CompilerResultsContainer->setContent(BlueprintEditorPanel::BuildCompilerResultsPanel(state));
                    }
                    if (auto btv = state->BottomResultsTabView.lock()) {
                        btv->activeTab(0);
                    }
                    return;
                }

                if (state->BlueprintGraph) {
                    state->ActiveDebugNode.clear();
                    if (state->CurrentBlueprint) {
                        if (!state->CurrentBlueprint->GeneratedClass) {
                            state->CurrentBlueprint->GeneratedClass = std::make_shared<BlueprintGeneratedClass>();
                        }
                        if (!state->CurrentBlueprint->GeneratedClass->MainGraph) {
                            state->CurrentBlueprint->GeneratedClass->MainGraph = std::make_shared<RuntimeGraph>();
                        }
                        if (!state->CurrentBlueprint->GeneratedClass->ConstructionGraph) {
                            state->CurrentBlueprint->GeneratedClass->ConstructionGraph = std::make_shared<RuntimeGraph>();
                        }
                        if (state->BlueprintGraph) {
                            BlueprintCompiler::CompileGraph(state->BlueprintGraph.get(), state->CurrentBlueprint->GeneratedClass->MainGraph.get());
                        }
                        if (state->ConstructionGraph) {
                            BlueprintCompiler::CompileGraph(state->ConstructionGraph.get(), state->CurrentBlueprint->GeneratedClass->ConstructionGraph.get());
                        }
                        for (auto& func : state->CurrentBlueprint->Functions) {
                            if (!func.Graph) func.Graph = std::make_shared<RuntimeGraph>();
                            auto it = state->FunctionGraphs.find(func.Name);
                            if (it != state->FunctionGraphs.end() && it->second) {
                                BlueprintCompiler::CompileGraph(it->second.get(), func.Graph.get());
                            }
                        }
                        auto compiledIR = BlueprintIRBuilder::BuildFromRuntimeGraph(
                            state->CurrentBlueprint->GeneratedClass->MainGraph.get(),
                            state->CurrentBlueprint->Variables,
                            state->CurrentBlueprint->Functions
                        );
                        if (compiledIR) {
                            state->CurrentBlueprint->GeneratedClass->CompiledIR = compiledIR;
                            state->DebugIR = compiledIR;
                            state->FiberContext = std::make_shared<ExecutionContext>(BlueprintFiberVM::CreateContext(*compiledIR));
                            state->FiberContext->OnPrintLog = [](const std::string& msg) {
                                ENG_CORE_INFO("[Blueprint] {}", msg);
                            };
                            state->FiberContext->OnNodeTrace = [state](const std::string& nodeId, const std::string&) {
                                state->ActiveDebugNode = nodeId;
                                if (auto panel = state->EventGraphPanel.lock()) {
                                    panel->setActiveDebugNode(nodeId);
                                }
                                if (auto panel = state->GraphPanel.lock()) {
                                    panel->setActiveDebugNode(nodeId);
                                }
                                ENG_CORE_INFO("[Blueprint IR] Executing: {}", nodeId);
                            };
                            state->FiberContext->StepMode = false;
                        }
                    }

                    ENG_CORE_INFO("Blueprint compiled: {}", state->CurrentFilePath);

                    if (state->CompilerResultsContainer) {
                        state->CompilerResultsContainer->setContent(BlueprintEditorPanel::BuildCompilerResultsPanel(state));
                    }
                    if (auto btv = state->BottomResultsTabView.lock()) {
                        btv->activeTab(0);
                    }
                }
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Run").onClicked([state]() {
                if (state->CurrentBlueprint && state->CurrentBlueprint->GeneratedClass && state->CurrentBlueprint->GeneratedClass->MainGraph) {
                    if (!state->DebugIR) {
                        state->DebugIR = BlueprintIRBuilder::EnsureCompiledIR(
                            state->CurrentBlueprint->GeneratedClass,
                            state->CurrentBlueprint->Variables,
                            state->CurrentBlueprint->Functions
                        );
                    }
                    if (state->DebugIR) {
                        if (!state->FiberContext) {
                            state->FiberContext = std::make_shared<ExecutionContext>(BlueprintFiberVM::CreateContext(*state->DebugIR));
                        } else {
                            BlueprintFiberVM::ResetFlowStates(*state->FiberContext);
                        }
                        state->FiberContext->OnPrintLog = [](const std::string& msg) {
                            ENG_CORE_INFO("[Blueprint] {}", msg);
                        };
                        state->FiberContext->OnNodeTrace = [state](const std::string& nodeId, const std::string&) {
                            state->ActiveDebugNode = nodeId;
                            if (auto panel = state->EventGraphPanel.lock()) {
                                panel->setActiveDebugNode(nodeId);
                            }
                            if (auto panel = state->GraphPanel.lock()) {
                                panel->setActiveDebugNode(nodeId);
                            }
                            ENG_CORE_INFO("[Blueprint IR] Executing: {}", nodeId);
                        };
                        state->ActiveDebugNode.clear();
                        state->FiberContext->StepMode = false;
                        BlueprintFiberVM::ExecuteEvent(*state->FiberContext, *state->DebugIR, "event_begin_play");
                        ENG_CORE_INFO("Blueprint simulation started: {}", state->CurrentFilePath);
                    }
                }
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Save").onClicked([state]() {
                BlueprintEditorPanel::SaveBlueprint(state);
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Find").onClicked([state]() {
                if (auto btv = state->BottomResultsTabView.lock()) {
                    btv->activeTab(1);
                }
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Class Settings").onClicked([state]() {
                state->SelectedNode.reset();
                state->SelectedComponentName = "__SELF__";
                state->SelectedVariableName.clear();
                state->SelectedLocalVariableName.clear();
                state->SelectedFunctionName.clear();
                if (state->PropertiesContainer) {
                    state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
                }
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Class Defaults").onClicked([state]() {
                state->SelectedNode.reset();
                state->SelectedComponentName = "__SELF__";
                state->SelectedVariableName.clear();
                state->SelectedLocalVariableName.clear();
                state->SelectedFunctionName.clear();
                if (state->PropertiesContainer) {
                    state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
                }
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Step").onClicked([state]() {
                if (state->FiberContext && state->DebugIR) BlueprintFiberVM::StepNext(*state->FiberContext, *state->DebugIR);
            })]
            + hSlot().autoWidth()[SNew(SButton).text("Debug").onClicked([state]() {
                if (state->BlueprintGraph && state->FiberContext) {
                    state->FiberContext->StepMode = !state->FiberContext->StepMode;
                    ENG_CORE_INFO("Blueprint debug step mode: {}", state->FiberContext->StepMode ? "ON" : "OFF");
                }
            })]
            + hSlot().autoWidth()[
                SNew(SButton).text("Auto Arrange (Q)")
                .tooltip("Auto-Arrange Nodes in Left-to-Right Layered Layout (Q)")
                .onClicked([state]() {
                    if (auto panel = state->EventGraphPanel.lock()) {
                        panel->autoArrangeNodes();
                    } else if (auto panel = state->GraphPanel.lock()) {
                        panel->autoArrangeNodes();
                    }
                })
            ]
            + hSlot().autoWidth()[
                SNew(SButton).text("Recipes")
                .tooltip("Open Blueprint Recipes Shelf")
                .onClicked([state]() {
                    if (auto tabs = state->LeftBottomTabs.lock()) {
                        tabs->activeTab(1);
                    }
                })
            ]
        ];
}

// ============================================================================
// Build Graph Canvas (used by Event Graph tab)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildGraphCanvas(
    const std::shared_ptr<BlueprintEditorPanel::State>& state,
    Ref<Engivix::UI::Graph> targetGraph,
    const std::string& watermarkText = "BLUEPRINT",
    bool isEventGraph = true)
{
    using namespace Engivix::UI;

    if (!targetGraph) targetGraph = CreateRef<Graph>();
    auto graphPanel = SNew(SGraphPanel);
    graphPanel->setGraph(targetGraph);
    graphPanel->onGraphChanged([weakState = std::weak_ptr<State>(state)]() {
        if (auto current = weakState.lock()) current->MarkDirty();
    });
    graphPanel->stringPinDefaultValueWidgetFactory(
        [weakState = std::weak_ptr<State>(state)](
            Ref<GraphNode> node,
            std::shared_ptr<GraphPin> pin,
            std::function<void()> notifyGraphChanged) -> Ref<SWidget> {
            if (!node || !pin || pin->name != "SoundPath") return nullptr;
            if (node->nodeType != "audio_play_2d" && node->nodeType != "audio_play_at" &&
                node->nodeType != "audio_play_music" && node->nodeType != "audio_crossfade_music") return nullptr;

            auto current = weakState.lock();
            if (!current || !current->Editor) return nullptr;
            auto picker = CreateRef<SAudioAssetPathPicker>();
            picker->editor(current->Editor).path(pin->defaultValue);
            WeakRef<SAudioAssetPathPicker> weakPicker(picker);
            picker->onPathChanged([weakState, weakPicker, pin, notifyGraphChanged](const std::string& value) {
                    if (!pin || pin->defaultValue == value) return;
                    auto onChanged = [weakState, weakPicker, pin, notifyGraphChanged]() {
                        if (auto currentPicker = weakPicker.lock()) currentPicker->path(pin->defaultValue);
                        if (notifyGraphChanged) notifyGraphChanged();
                        if (auto state = weakState.lock()) state->MarkDirty();
                    };
                    CommandHistory::ExecuteCommand(std::make_shared<ChangePinDefaultValueCommand>(
                        pin, pin->defaultValue, value, std::move(onChanged)));
                });
            picker->widthOverride(150.0f).heightOverride(24.0f);
            return picker;
        });

    graphPanel->watermarkText(watermarkText);
    graphPanel->watermarkColor({1.0f, 1.0f, 1.0f, 0.04f});
    graphPanel->showZoomIndicator(true);

    auto pGraphPanel = graphPanel.widget;

    // Node Paste Factory
    graphPanel->nodePasteFactory([](const std::string& type, const glm::vec2& pos) -> Ref<GraphNode> {
        auto node = NodeRegistry<BlueprintDomain>::Get().CreateNode(type);
        if (node) node->position = pos;
        return node;
    });

    // Quick Node Spawn Hotkeys (Hold key + Click)
    graphPanel->onQuickSpawn([targetGraph, pGraphPanel](EKeys key, const glm::vec2& pos) -> bool {
        std::string type;
        if (key == EKeys::B) type = "branch";
        else if (key == EKeys::S) type = "sequence";
        else if (key == EKeys::D) type = "timer_delay";
        else if (key == EKeys::P) type = "print_string";
        else if (key == EKeys::G) type = "gate";
        else if (key == EKeys::O) type = "do_once";

        if (!type.empty()) {
            auto node = NodeRegistry<BlueprintDomain>::Get().CreateNode(type);
            if (node) {
                node->position = pos;
                targetGraph->addNode(node);
                pGraphPanel->syncNodeWidgets();
                return true;
            }
        }
        return false;
    });

    // Drop variable onto canvas (Drag & Drop from My Blueprint)
    graphPanel->onDrop([weakState = std::weak_ptr<State>(state), pGraphPanel, targetGraph](const FDragDropEvent& event, const glm::vec2& graphPos) {
        auto state = weakState.lock();
        if (!state || !state->CurrentBlueprint) return false;

        if (event.operation && event.operation->getTag() == "BlueprintVariable") {
            std::string varIdStr = event.operation->getPayload<std::string>();
            
            BlueprintVariable* foundVar = nullptr;
            for (auto& v : state->CurrentBlueprint->Variables) {
                if (std::to_string((uint64_t)v.Id) == varIdStr || v.Name == varIdStr) {
                    foundVar = &v;
                    break;
                }
            }
            if (!foundVar) return false;

            auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);
            auto popup = SNew(SPopup)[
                SNew(SBorder)
                .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(4)
                [menuBox]
            ];

            std::shared_ptr<BlueprintVariable> pVar = std::make_shared<BlueprintVariable>(*foundVar);

            PinType varPinType = PinType::Float;
            if (pVar->Type == BlueprintVariableType::Float) varPinType = PinType::Float;
            else if (pVar->Type == BlueprintVariableType::Int) varPinType = PinType::Integer;
            else if (pVar->Type == BlueprintVariableType::Bool) varPinType = PinType::Boolean;
            else if (pVar->Type == BlueprintVariableType::String) varPinType = PinType::String;
            else if (pVar->Type == BlueprintVariableType::Vector3) varPinType = PinType::Vector3;

            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Get " + foundVar->Name).onClicked([weakState, pGraphPanel, targetGraph, pVar, graphPos, varPinType]() {
                    auto state = weakState.lock();
                    if (!state) return;
                    auto node = CreateRef<Engivix::UI::GraphNode>("get_var_" + std::to_string((uint64_t)UUID()), pVar->Name);
                    node->nodeType = "get_var";
                    node->variableId = std::to_string((uint64_t)pVar->Id);
                    node->properties["VarName"] = pVar->Name;
                    node->color = { 0.7f, 0.5f, 0.1f, 1.0f };
                    node->position = graphPos;
                    node->addOutputPin("Value", varPinType);

                    targetGraph->addNode(node);
                    pGraphPanel->syncNodeWidgets();
                    PopupManager::get().dismissOpenPopups();
                })
            ];

            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Set " + foundVar->Name).onClicked([weakState, pGraphPanel, targetGraph, pVar, graphPos, varPinType]() {
                    auto state = weakState.lock();
                    if (!state) return;
                    auto node = CreateRef<Engivix::UI::GraphNode>("set_var_" + std::to_string((uint64_t)UUID()), pVar->Name);
                    node->nodeType = "set_var";
                    node->variableId = std::to_string((uint64_t)pVar->Id);
                    node->properties["VarName"] = pVar->Name;
                    node->color = { 0.7f, 0.5f, 0.1f, 1.0f };
                    node->position = graphPos;
                    node->addInputPin("Exec", PinType::Execution);
                    node->addInputPin("Value", varPinType);
                    node->addOutputPin("Exec", PinType::Execution);

                    targetGraph->addNode(node);
                    pGraphPanel->syncNodeWidgets();
                    PopupManager::get().dismissOpenPopups();
                })
            ];

            glm::vec2 screenPos = UIApplication::get().getInputRouter()->getLastMousePosition();
            popup->show(screenPos);
            PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(EPopupOrientation::Below).autoFlip(true);
            return true;
        }
        else if (event.operation && event.operation->getTag() == "BlueprintRecipe") {
            std::string recipeId = event.operation->getPayload<std::string>();
            const BlueprintRecipe* recipe = BlueprintRecipesManager::Get().FindRecipe(recipeId);
            if (recipe) {
                BlueprintRecipesManager::ShowRecipeSetupAssistant(state, *recipe, graphPos);
                return true;
            }
        }
        return false;
    });

    if (isEventGraph) {
        state->EventGraphPanel = graphPanel.widget;
        state->GraphPanel = graphPanel.widget;
    }

    graphPanel->onSelectionChanged([weakState = std::weak_ptr<State>(state)](const std::vector<Ref<Engivix::UI::SGraphNode>>& nodes) {
        auto s = weakState.lock();
        if (!s) return;
        s->SelectedVariableName.clear();
        s->SelectedLocalVariableName.clear();
        s->SelectedFunctionName.clear();

        if (nodes.empty()) {
            s->SelectedNode.reset();
            s->SelectedComponentName = "__SELF__";
        } else if (nodes.size() == 1) {
            s->SelectedNode = nodes[0]->getNode();
            s->SelectedComponentName.clear();
        } else {
            s->SelectedNode.reset();
            s->SelectedComponentName.clear();
        }

        if (s->PropertiesContainer) {
            s->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(s));
        }
    });

    // Helper: spawn node for an action at a specific graph position and optional auto-connect
    auto spawnAction = [weakState = std::weak_ptr<State>(state), pGraphPanel, targetGraph](const FGraphAction& action, const glm::vec2& spawnPos, WeakRef<GraphNode> pendingWeakNode = nullptr, const std::string& pendingPinId = "") {
        auto state = weakState.lock();
        if (!state) return;

        Ref<GraphNode> pendingNode = pendingWeakNode.lock();
        GraphPin* pendingPin = (pendingNode && !pendingPinId.empty()) ? pendingNode->findPin(pendingPinId) : nullptr;

        Ref<GraphNode> newNode;
        if (action.id == "action_paste") {
            pGraphPanel->pasteNodes(spawnPos);
            return;
        }
        else if (action.id.rfind("action_var_get_", 0) == 0) {
            std::string varId = action.id.substr(15);
            std::string varName = "Var";
            PinType varPinType = PinType::Float;
            for (auto& v : state->CurrentBlueprint->Variables) {
                if (std::to_string((uint64_t)v.Id) == varId || v.Name == varId) {
                    varName = v.Name;
                    if (v.Type == BlueprintVariableType::Float) varPinType = PinType::Float;
                    else if (v.Type == BlueprintVariableType::Int) varPinType = PinType::Integer;
                    else if (v.Type == BlueprintVariableType::Bool) varPinType = PinType::Boolean;
                    else if (v.Type == BlueprintVariableType::String) varPinType = PinType::String;
                    else if (v.Type == BlueprintVariableType::Vector3) varPinType = PinType::Vector3;
                    break;
                }
            }
            newNode = CreateRef<GraphNode>("get_var_" + std::to_string((uint64_t)UUID()), varName);
            newNode->nodeType = "get_var";
            newNode->variableId = varId;
            newNode->properties["VarName"] = varName;
            newNode->color = {0.7f, 0.5f, 0.1f, 1.0f};
            newNode->position = spawnPos;
            newNode->addOutputPin("Value", varPinType);
        }
        else if (action.id.rfind("action_var_set_", 0) == 0) {
            std::string varId = action.id.substr(15);
            std::string varName = "Var";
            PinType varPinType = PinType::Float;
            for (auto& v : state->CurrentBlueprint->Variables) {
                if (std::to_string((uint64_t)v.Id) == varId || v.Name == varId) {
                    varName = v.Name;
                    if (v.Type == BlueprintVariableType::Float) varPinType = PinType::Float;
                    else if (v.Type == BlueprintVariableType::Int) varPinType = PinType::Integer;
                    else if (v.Type == BlueprintVariableType::Bool) varPinType = PinType::Boolean;
                    else if (v.Type == BlueprintVariableType::String) varPinType = PinType::String;
                    else if (v.Type == BlueprintVariableType::Vector3) varPinType = PinType::Vector3;
                    break;
                }
            }
            newNode = CreateRef<GraphNode>("set_var_" + std::to_string((uint64_t)UUID()), varName);
            newNode->nodeType = "set_var";
            newNode->variableId = varId;
            newNode->properties["VarName"] = varName;
            newNode->color = {0.7f, 0.5f, 0.1f, 1.0f};
            newNode->position = spawnPos;
            newNode->addInputPin("Exec", PinType::Execution);
            newNode->addInputPin("Value", varPinType);
            newNode->addOutputPin("Exec", PinType::Execution);
        }
        else if (action.id.rfind("action_comp_get_", 0) == 0) {
            std::string compName = action.id.substr(16);
            newNode = CreateRef<GraphNode>("get_comp_" + std::to_string((uint64_t)UUID()), compName);
            newNode->nodeType = "get_comp";
            newNode->color = {0.2f, 0.65f, 0.95f, 1.0f};
            newNode->position = spawnPos;
            newNode->addOutputPin("Component", PinType::Object);
        }
        else if (action.id.rfind("action_func_call_", 0) == 0) {
            std::string funcName = action.id.substr(17);
            newNode = CreateRef<GraphNode>("call_func_" + std::to_string((uint64_t)UUID()), "Call " + funcName);
            newNode->nodeType = "function_call";
            newNode->properties["FunctionName"] = funcName;
            newNode->color = {0.2f, 0.4f, 0.8f, 1.0f};
            newNode->position = spawnPos;
            newNode->addInputPin("Exec", PinType::Execution);
            newNode->addOutputPin("Exec", PinType::Execution);
        }
        else if (action.id == "action_comment") {
            std::string commentId = "node_Comment_" + std::to_string((uint64_t)UUID());
            newNode = CreateRef<GraphNode>(commentId, "Comment");
            newNode->isComment = true;
            newNode->position = spawnPos;
            newNode->size = glm::vec2(350.0f, 200.0f);
        }
        else if (action.id == "action_reroute") {
            std::string rerouteId = "node_Reroute_" + std::to_string((uint64_t)UUID());
            newNode = CreateRef<GraphNode>(rerouteId, "Reroute");
            newNode->isReroute = true;
            newNode->position = spawnPos;
            PinType pinType = pendingPin ? pendingPin->type : PinType::Wildcard;
            newNode->addInputPin("In", pinType);
            newNode->addOutputPin("Out", pinType);
        }
        else {
            newNode = NodeRegistry<BlueprintDomain>::Get().CreateNode(action.id);
            if (newNode) newNode->position = spawnPos;
        }

        if (newNode) {
            targetGraph->addNode(newNode);

            // Auto connect if pendingPin was specified (from drag wire)
            if (pendingPin) {
                if (pendingPin->direction == PinDirection::Output) {
                    GraphPin* matchedInPin = nullptr;
                    for (auto& inPin : newNode->inputPins) {
                        if (GraphPin::arePinsCompatible(pendingPin, inPin.get())) {
                            matchedInPin = inPin.get();
                            break;
                        }
                    }
                    if (matchedInPin) {
                        if (newNode->isReroute) {
                            matchedInPin->type = pendingPin->type;
                            for (auto& op : newNode->outputPins) op->type = pendingPin->type;
                        }
                        auto connectCmd = std::make_shared<ConnectPinsCommand>(targetGraph.get(), pendingPin, matchedInPin, true);
                        Engivix::CommandHistory::ExecuteCommand(connectCmd);
                    } else {
                        // Check auto-cast
                        for (auto& inPin : newNode->inputPins) {
                            std::string castType = GraphPin::getAutoCastNodeType(pendingPin->type, inPin->type);
                            if (!castType.empty()) {
                                glm::vec2 midwayPos = (pendingPin->node->position + newNode->position) * 0.5f;
                                auto castNode = NodeRegistry<BlueprintDomain>::Get().CreateNode(castType);
                                if (castNode) {
                                    castNode->position = midwayPos;
                                    GraphPin* castInput = castNode->findPin("Value");
                                    if (!castInput) castInput = castNode->findPin("Target");
                                    if (!castInput) castInput = castNode->findPin("Vector");
                                    if (!castInput && !castNode->inputPins.empty()) castInput = castNode->inputPins[0].get();

                                    GraphPin* castOutput = castNode->findPin("Return");
                                    if (!castOutput) castOutput = castNode->findPin("Location");
                                    if (!castOutput) castOutput = castNode->findPin("Result");
                                    if (!castOutput && !castNode->outputPins.empty()) castOutput = castNode->outputPins[0].get();

                                    if (castInput && castOutput) {
                                        auto compoundCmd = std::make_shared<CompoundEditCommand>("Autocast Wire Drop Connection");
                                        compoundCmd->AddCommand(std::make_shared<CreateNodeCommand>(targetGraph.get(), castNode));
                                        compoundCmd->AddCommand(std::make_shared<ConnectPinsCommand>(targetGraph.get(), pendingPin, castInput, true));
                                        compoundCmd->AddCommand(std::make_shared<ConnectPinsCommand>(targetGraph.get(), castOutput, inPin.get(), true));
                                        Engivix::CommandHistory::ExecuteCommand(compoundCmd);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                } else {
                    GraphPin* matchedOutPin = nullptr;
                    for (auto& outPin : newNode->outputPins) {
                        if (GraphPin::arePinsCompatible(outPin.get(), pendingPin)) {
                            matchedOutPin = outPin.get();
                            break;
                        }
                    }
                    if (matchedOutPin) {
                        if (newNode->isReroute) {
                            matchedOutPin->type = pendingPin->type;
                            for (auto& ip : newNode->inputPins) ip->type = pendingPin->type;
                        }
                        auto connectCmd = std::make_shared<ConnectPinsCommand>(targetGraph.get(), matchedOutPin, pendingPin, true);
                        Engivix::CommandHistory::ExecuteCommand(connectCmd);
                    } else {
                        // Check auto-cast
                        for (auto& outPin : newNode->outputPins) {
                            std::string castType = GraphPin::getAutoCastNodeType(outPin->type, pendingPin->type);
                            if (!castType.empty()) {
                                glm::vec2 midwayPos = (newNode->position + pendingPin->node->position) * 0.5f;
                                auto castNode = NodeRegistry<BlueprintDomain>::Get().CreateNode(castType);
                                if (castNode) {
                                    castNode->position = midwayPos;
                                    GraphPin* castInput = castNode->findPin("Value");
                                    if (!castInput) castInput = castNode->findPin("Target");
                                    if (!castInput) castInput = castNode->findPin("Vector");
                                    if (!castInput && !castNode->inputPins.empty()) castInput = castNode->inputPins[0].get();

                                    GraphPin* castOutput = castNode->findPin("Return");
                                    if (!castOutput) castOutput = castNode->findPin("Location");
                                    if (!castOutput) castOutput = castNode->findPin("Result");
                                    if (!castOutput && !castNode->outputPins.empty()) castOutput = castNode->outputPins[0].get();

                                    if (castInput && castOutput) {
                                        auto compoundCmd = std::make_shared<CompoundEditCommand>("Autocast Wire Drop Connection");
                                        compoundCmd->AddCommand(std::make_shared<CreateNodeCommand>(targetGraph.get(), castNode));
                                        compoundCmd->AddCommand(std::make_shared<ConnectPinsCommand>(targetGraph.get(), outPin.get(), castInput, true));
                                        compoundCmd->AddCommand(std::make_shared<ConnectPinsCommand>(targetGraph.get(), castOutput, pendingPin, true));
                                        Engivix::CommandHistory::ExecuteCommand(compoundCmd);
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
            }

            pGraphPanel->syncNodeWidgets();
        }
    };

    auto actionMenu = SNew(SGraphActionMenu);
    Ref<SGraphActionMenu> pActionMenu = actionMenu;

    // Right Click on Graph
    graphPanel->onContextMenu([weakState = std::weak_ptr<State>(state), pGraphPanel, targetGraph, pActionMenu, spawnAction](const glm::vec2& graphPos) {
        auto state = weakState.lock();
        if (!state) return;

        auto selectedNodes = pGraphPanel->getSelectedNodes();
        if (!selectedNodes.empty()) {
            glm::vec2 screenPos = UIApplication::get().getInputRouter()->getLastMousePosition();
            auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);

            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Cut (Ctrl+X)").onClicked([pGraphPanel]() {
                    pGraphPanel->cutSelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Copy (Ctrl+C)").onClicked([pGraphPanel]() {
                    pGraphPanel->copySelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Duplicate (Ctrl+D)").onClicked([pGraphPanel]() {
                    pGraphPanel->duplicateSelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Delete (Del)").onClicked([pGraphPanel]() {
                    pGraphPanel->deleteSelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Auto Arrange (Q)").onClicked([pGraphPanel]() {
                    pGraphPanel->autoArrangeNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Break Node Links").onClicked([pGraphPanel, targetGraph, selectedNodes]() {
                    for (auto& nodeWidget : selectedNodes) {
                        if (auto node = nodeWidget->getNode()) {
                            for (auto& pin : node->inputPins) {
                                for (auto& link : std::vector<Ref<GraphLink>>(pin->links)) {
                                    targetGraph->removeLink(link.get());
                                }
                            }
                            for (auto& pin : node->outputPins) {
                                for (auto& link : std::vector<Ref<GraphLink>>(pin->links)) {
                                    targetGraph->removeLink(link.get());
                                }
                            }
                        }
                    }
                    pGraphPanel->syncNodeWidgets();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Create Comment from Selection (C)").onClicked([pGraphPanel, targetGraph, selectedNodes]() {
                    float minX = std::numeric_limits<float>::max();
                    float maxX = -std::numeric_limits<float>::max();
                    float minY = std::numeric_limits<float>::max();
                    float maxY = -std::numeric_limits<float>::max();
                    bool hasNodes = false;
                    for (auto& nodeW : selectedNodes) {
                        auto node = nodeW->getNode();
                        if (!node || node->isComment) continue;
                        glm::vec2 pos = node->position;
                        glm::vec2 size = nodeW->getGeometry().size();
                        minX = std::min(minX, pos.x);
                        maxX = std::max(maxX, pos.x + size.x);
                        minY = std::min(minY, pos.y);
                        maxY = std::max(maxY, pos.y + size.y);
                        hasNodes = true;
                    }
                    if (hasNodes && minX < maxX && minY < maxY) {
                        std::string commentId = "node_Comment_" + std::to_string((uint64_t)UUID());
                        auto comment = CreateRef<GraphNode>(commentId, "Comment");
                        comment->isComment = true;
                        comment->position = { minX - 25.0f, minY - 45.0f };
                        comment->size = { (maxX - minX) + 50.0f, (maxY - minY) + 70.0f };
                        targetGraph->addNode(comment);
                        pGraphPanel->syncNodeWidgets();
                    }
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Align Horizontally (Q)").onClicked([pGraphPanel]() {
                    pGraphPanel->alignSelectedNodes(true);
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Zoom to Fit (F)").onClicked([pGraphPanel]() {
                    pGraphPanel->zoomToFit();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Save Selection as Blueprint Recipe...").onClicked([weakState, selectedNodes]() {
                    PopupManager::get().dismissOpenPopups();
                    if (auto state = weakState.lock()) {
                        BlueprintRecipesManager::ShowSaveSelectionDialog(state, selectedNodes);
                    }
                })
            ];

            auto popup = SNew(SPopup)[
                SNew(SBorder)
                .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(4)
                [menuBox]
            ];
            popup->show(screenPos);
            PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(EPopupOrientation::Below).autoFlip(true);
            return;
        }

        // Canvas context menu: All Actions for this Blueprint
        auto screenPos = UIApplication::get().getInputRouter()->getLastMousePosition();
        std::vector<FGraphAction> actions;
        actions.push_back({"action_paste", "Edit", "Paste Nodes", "Paste Nodes (Ctrl+V)", "clipboard", "Ctrl+V"});
        actions.push_back({"action_comment", "Organization", "Add Comment...", "Create a resizable comment box (C)", "chat-bubble", "C"});
        actions.push_back({"action_reroute", "Organization", "Add Reroute Node", "Add a reroute pin to organize wires", "dot", ""});
        for (const auto& def : NodeRegistry<BlueprintDomain>::Get().GetDefinitions()) {
            actions.push_back({def.TypeName, def.Category, def.DisplayName, def.DisplayName, def.Icon, ""});
        }
        if (state->CurrentBlueprint) {
            for (const auto& v : state->CurrentBlueprint->Variables) {
                std::string cat = "Variables|" + (v.Category.empty() ? "Default" : v.Category);
                actions.push_back({"action_var_get_" + std::to_string((uint64_t)v.Id), cat, "Get " + v.Name, "Get " + v.Name, "circle-filled", ""});
                actions.push_back({"action_var_set_" + std::to_string((uint64_t)v.Id), cat, "Set " + v.Name, "Set " + v.Name, "circle-filled", ""});
            }
            for (const auto& c : state->CurrentBlueprint->Components) {
                actions.push_back({"action_comp_get_" + c.Name, "Components", "Get " + c.Name, "Get " + c.Name, "box", ""});
            }
            for (const auto& f : state->CurrentBlueprint->Functions) {
                actions.push_back({"action_func_call_" + f.Name, "Functions", "Call " + f.Name, "Call " + f.Name, "git-commit", ""});
            }
        }

        pActionMenu->setTitle("All Actions for this Blueprint");
        pActionMenu->setActions(actions, [spawnAction, graphPos](const FGraphAction& action) {
            spawnAction(action, graphPos, nullptr, "");
        });
        pActionMenu->show(screenPos);
    });

    // Right Click on Pin (Break Links, Promote to Variable)
    graphPanel->onPinContextMenu([weakState = std::weak_ptr<State>(state), pGraphPanel, targetGraph](Ref<SGraphPin> pinWidget, const glm::vec2& screenPos) {
        if (!pinWidget || !pinWidget->getPin()) return;
        GraphPin* pin = pinWidget->getPin();
        WeakRef<GraphNode> weakNode = pin->node;
        std::string pinId = pin->id;
        auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);

        if (pin->isConnected()) {
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Break Link(s)").onClicked([weakNode, pinId, pGraphPanel, targetGraph]() {
                    auto node = weakNode.lock();
                    if (!node) {
                        PopupManager::get().dismissOpenPopups();
                        return;
                    }
                    GraphPin* pin = node->findPin(pinId);
                    if (!pin) {
                        PopupManager::get().dismissOpenPopups();
                        return;
                    }
                    for (auto& link : std::vector<Ref<GraphLink>>(pin->links)) {
                        targetGraph->removeLink(link.get());
                    }
                    pGraphPanel->syncNodeWidgets();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
        }

        if (pin->type != PinType::Execution && pin->type != PinType::Delegate) {
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Promote to Variable").onClicked([weakState, weakNode, pinId, pGraphPanel, targetGraph]() {
                    auto state = weakState.lock();
                    auto node = weakNode.lock();
                    if (!state || !node || !state->CurrentBlueprint) {
                        PopupManager::get().dismissOpenPopups();
                        return;
                    }
                    GraphPin* pin = node->findPin(pinId);
                    if (!pin) {
                        PopupManager::get().dismissOpenPopups();
                        return;
                    }

                    std::string varName = pin->name;
                    int counter = 1;
                    auto& vars = state->CurrentBlueprint->Variables;
                    auto exists = [&](const std::string& n) {
                        for (auto& v : vars) if (v.Name == n) return true;
                        return false;
                    };
                    while (exists(varName)) {
                        varName = pin->name + "_" + std::to_string(counter++);
                    }

                    BlueprintVariable newVar;
                    newVar.Name = varName;
                    if (pin->type == PinType::Float) newVar.Type = BlueprintVariableType::Float;
                    else if (pin->type == PinType::Integer) newVar.Type = BlueprintVariableType::Int;
                    else if (pin->type == PinType::Boolean) newVar.Type = BlueprintVariableType::Bool;
                    else if (pin->type == PinType::String) newVar.Type = BlueprintVariableType::String;
                    else if (pin->type == PinType::Vector3) newVar.Type = BlueprintVariableType::Vector3;
                    else newVar.Type = BlueprintVariableType::Float;
                    newVar.DefaultValue = pin->defaultValue;

                    vars.push_back(newVar);

                    if (pin->direction == PinDirection::Input) {
                        auto varNode = CreateRef<GraphNode>("get_var_" + std::to_string((uint64_t)UUID()), newVar.Name);
                        varNode->nodeType = "get_var";
                        varNode->variableId = std::to_string((uint64_t)newVar.Id);
                        varNode->properties["VarName"] = newVar.Name;
                        varNode->color = {0.7f, 0.5f, 0.1f, 1.0f};
                        varNode->position = node->position - glm::vec2(220.0f, 0.0f);
                        varNode->addOutputPin("Value", pin->type);

                        targetGraph->addNode(varNode);
                        auto outPin = varNode->findOutputPin("Value");
                        if (outPin) targetGraph->addLink(outPin, pin);
                    } else {
                        auto varNode = CreateRef<GraphNode>("set_var_" + std::to_string((uint64_t)UUID()), newVar.Name);
                        varNode->nodeType = "set_var";
                        varNode->variableId = std::to_string((uint64_t)newVar.Id);
                        varNode->properties["VarName"] = newVar.Name;
                        varNode->color = {0.7f, 0.5f, 0.1f, 1.0f};
                        varNode->position = node->position + glm::vec2(240.0f, 0.0f);
                        varNode->addInputPin("Exec", PinType::Execution);
                        varNode->addInputPin("Value", pin->type);
                        varNode->addOutputPin("Exec", PinType::Execution);

                        targetGraph->addNode(varNode);
                        auto inValPin = varNode->findInputPin("Value");
                        if (inValPin) targetGraph->addLink(pin, inValPin);
                    }

                    if (state->VariablesContainer) {
                        state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
                    }
                    pGraphPanel->syncNodeWidgets();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
        }

        auto popup = SNew(SPopup)[
            SNew(SBorder)
            .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
            .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(4.0f)
            .padding(4)
            [menuBox]
        ];
        popup->show(screenPos);
        PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(EPopupOrientation::Below).autoFlip(true);
    });

    // Wire dropped on empty canvas -> Context-Sensitive Drag to Spawn
    graphPanel->onConnectionDroppedOnCanvas([weakState = std::weak_ptr<State>(state), pActionMenu, spawnAction](Ref<SGraphPin> pinWidget, const glm::vec2& screenPos, const glm::vec2& graphPos) {
        if (!pinWidget || !pinWidget->getPin()) return;
        GraphPin* pin = pinWidget->getPin();
        WeakRef<GraphNode> weakNode = pin->node;
        std::string pinId = pin->id;

        bool isOutput = (pin->direction == PinDirection::Output);
        std::vector<FGraphAction> actions;
        actions.push_back({"action_reroute", "Organization", "Add Reroute Node", "Add a reroute pin to organize wires", "dot", ""});

        for (const auto& def : NodeRegistry<BlueprintDomain>::Get().GetDefinitions()) {
            bool isCompatible = false;
            if (isOutput) {
                // Dragging from Output pin: need an Input pin on def
                for (const auto& p : def.Pins) {
                    if (!p.IsInput) continue;
                    if (pin->type == PinType::Execution) {
                        if (p.Type == PinType::Execution) { isCompatible = true; break; }
                    } else {
                        if (p.Type != PinType::Execution && 
                            (GraphPin::areTypesCompatible(pin->type, p.Type) || p.Type == PinType::Wildcard || GraphPin::canAutoCast(pin->type, p.Type))) {
                            isCompatible = true; break;
                        }
                    }
                }
            } else {
                // Dragging from Input pin: need an Output pin on def
                for (const auto& p : def.Pins) {
                    if (p.IsInput) continue;
                    if (pin->type == PinType::Execution) {
                        if (p.Type == PinType::Execution) { isCompatible = true; break; }
                    } else {
                        if (p.Type != PinType::Execution && 
                            (GraphPin::areTypesCompatible(p.Type, pin->type) || p.Type == PinType::Wildcard || GraphPin::canAutoCast(p.Type, pin->type))) {
                            isCompatible = true; break;
                        }
                    }
                }
            }

            if (isCompatible) {
                actions.push_back({def.TypeName, def.Category, def.DisplayName, def.DisplayName, def.Icon, ""});
            }
        }

        if (auto state = weakState.lock()) {
            if (state->CurrentBlueprint) {
                for (const auto& v : state->CurrentBlueprint->Variables) {
                    PinType varPinType = PinType::Float;
                    if (v.Type == BlueprintVariableType::Float) varPinType = PinType::Float;
                    else if (v.Type == BlueprintVariableType::Int) varPinType = PinType::Integer;
                    else if (v.Type == BlueprintVariableType::Bool) varPinType = PinType::Boolean;
                    else if (v.Type == BlueprintVariableType::String) varPinType = PinType::String;
                    else if (v.Type == BlueprintVariableType::Vector3) varPinType = PinType::Vector3;

                    std::string cat = "Variables|" + (v.Category.empty() ? "Default" : v.Category);

                    if (isOutput) {
                        // Set variable is compatible if varPinType can take pin->type
                        if (pin->type != PinType::Execution && 
                            (GraphPin::areTypesCompatible(pin->type, varPinType) || GraphPin::canAutoCast(pin->type, varPinType))) {
                            actions.push_back({"action_var_set_" + std::to_string((uint64_t)v.Id), cat, "Set " + v.Name, "Set " + v.Name, "circle-filled", ""});
                        }
                    } else {
                        // Get variable is compatible if pin->type can take varPinType
                        if (pin->type != PinType::Execution && 
                            (GraphPin::areTypesCompatible(varPinType, pin->type) || GraphPin::canAutoCast(varPinType, pin->type))) {
                            actions.push_back({"action_var_get_" + std::to_string((uint64_t)v.Id), cat, "Get " + v.Name, "Get " + v.Name, "circle-filled", ""});
                        }
                    }
                }

                if (!isOutput && (pin->type == PinType::Object || pin->type == PinType::Wildcard)) {
                    for (const auto& c : state->CurrentBlueprint->Components) {
                        actions.push_back({"action_comp_get_" + c.Name, "Components", "Get " + c.Name, "Get " + c.Name, "box", ""});
                    }
                }

                if (pin->type == PinType::Execution) {
                    for (const auto& f : state->CurrentBlueprint->Functions) {
                        actions.push_back({"action_func_call_" + f.Name, "Functions", "Call " + f.Name, "Call " + f.Name, "git-commit", ""});
                    }
                }
            }
        }

        std::string dirStr = isOutput ? "from " : "for ";
        pActionMenu->setTitle("Actions " + dirStr + pin->name + " (" + (pin->type == PinType::Execution ? "Exec" : GraphPin::getTypeName(pin->type)) + ")");
        pActionMenu->setActions(actions, [spawnAction, graphPos, weakNode, pinId](const FGraphAction& action) {
            spawnAction(action, graphPos, weakNode, pinId);
        });
        pActionMenu->show(screenPos);
    });

    return graphPanel.widget;
}

// ============================================================================
// Build Viewport (used by Viewport tab)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildViewport(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
    using namespace Engivix::UI;

    if (!state->PreviewWidget) {
        state->PreviewWidget = CreateRef<SBlueprintPreview>();
        state->PreviewWidget->m_State = state; // Connect state so preview doesn't default to a sphere
    }
    state->PreviewWidget->hFill().vFill();

    auto bpClient = state->PreviewWidget->GetBlueprintClient();

    // 1. View Mode Button (Lit / Unlit / Wireframe)
    auto viewModeBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    viewModeBtn->setContent(
        SNew(SHorizontalBox).spacing(4).vCenter()
        + hSlot().autoWidth().vCenter()[
            Engivix::UI::Icon("eye").iconSize(14).color(editor::EditorColors::TextSecondary)
        ]
        + hSlot().autoWidth().vCenter()[
            SNew(STextBlock).text(TAttribute<std::string>([bpClient]() {
                if (!bpClient) return std::string("Lit");
                switch (bpClient->GetViewMode()) {
                    case AssetViewportClient::EViewportViewMode::Unlit: return std::string("Unlit");
                    case AssetViewportClient::EViewportViewMode::Wireframe: return std::string("Wireframe");
                    default: return std::string("Lit");
                }
            })).fontSize(10).bold().color(editor::EditorColors::TextPrimary)
        ]
    );
    viewModeBtn->onClicked([bpClient]() {
        if (!bpClient) return;
        auto app = &Engivix::UI::UIApplication::get();
        auto mousePos = app->getInputRouter()->getLastMousePosition();

        auto menu = BuildMenu([bpClient](FMenuBuilder& m) {
            m.Item("Lit", [bpClient]() { bpClient->SetViewMode(AssetViewportClient::EViewportViewMode::Lit); }, "sun")
             .Item("Unlit", [bpClient]() { bpClient->SetViewMode(AssetViewportClient::EViewportViewMode::Unlit); }, "moon")
             .Item("Wireframe", [bpClient]() { bpClient->SetViewMode(AssetViewportClient::EViewportViewMode::Wireframe); }, "box");
        });
        menu->show(mousePos);
    });

    // 2. Translate Button (W)
    auto translateBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    translateBtn->setContent(
        Engivix::UI::Icon("move").iconSize(14).color(TAttribute<glm::vec4>([bpClient]() {
            if (bpClient && bpClient->GetGizmoMode() == GizmoMode::Translate) {
                return glm::vec4(1.0f, 0.65f, 0.15f, 1.0f); // UE5 orange
            }
            return editor::EditorColors::TextDisabled;
        }))
    );
    translateBtn->tooltip("Translate Mode (W)");
    translateBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->SetGizmoMode(GizmoMode::Translate);
    });

    // 3. Rotate Button (E)
    auto rotateBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    rotateBtn->setContent(
        Engivix::UI::Icon("rotate-cw").iconSize(14).color(TAttribute<glm::vec4>([bpClient]() {
            if (bpClient && bpClient->GetGizmoMode() == GizmoMode::Rotate) {
                return glm::vec4(1.0f, 0.65f, 0.15f, 1.0f);
            }
            return editor::EditorColors::TextDisabled;
        }))
    );
    rotateBtn->tooltip("Rotate Mode (E)");
    rotateBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->SetGizmoMode(GizmoMode::Rotate);
    });

    // 4. Scale Button (R)
    auto scaleBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    scaleBtn->setContent(
        Engivix::UI::Icon("maximize-2").iconSize(14).color(TAttribute<glm::vec4>([bpClient]() {
            if (bpClient && bpClient->GetGizmoMode() == GizmoMode::Scale) {
                return glm::vec4(1.0f, 0.65f, 0.15f, 1.0f);
            }
            return editor::EditorColors::TextDisabled;
        }))
    );
    scaleBtn->tooltip("Scale Mode (R)");
    scaleBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->SetGizmoMode(GizmoMode::Scale);
    });

    // 5. Space Toggle (World / Local)
    auto spaceToggle = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    spaceToggle->setContent(
        SNew(STextBlock).text(TAttribute<std::string>([bpClient]() {
            return (bpClient && bpClient->IsWorldSpace()) ? std::string("World") : std::string("Local");
        })).fontSize(10).bold().color(editor::EditorColors::TextSecondary)
    );
    spaceToggle->tooltip("Toggle World / Local Space");
    spaceToggle->onClicked([bpClient]() {
        if (bpClient) bpClient->SetWorldSpace(!bpClient->IsWorldSpace());
    });

    // 6. Grid Snapping Toggle
    auto snapToggle = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    snapToggle->setContent(
        Engivix::UI::Icon("grid-on").iconSize(14).color(TAttribute<glm::vec4>([bpClient]() {
            return (bpClient && bpClient->IsGridSnapping()) ? glm::vec4(0.2f, 0.85f, 0.35f, 1.0f) : editor::EditorColors::TextDisabled;
        }))
    );
    snapToggle->tooltip("Toggle Grid Snapping");
    snapToggle->onClicked([bpClient]() {
        if (bpClient) bpClient->SetGridSnapping(!bpClient->IsGridSnapping());
    });

    // 7. Snap Size Cycle Button
    auto snapValBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    snapValBtn->setContent(
        SNew(STextBlock).text(TAttribute<std::string>([bpClient]() {
            if (!bpClient) return std::string("10");
            float sz = bpClient->GetGridSnapSize();
            if (sz == std::round(sz)) return std::to_string((int)sz);
            return std::to_string(sz);
        })).fontSize(10).color(editor::EditorColors::TextSecondary)
    );
    snapValBtn->tooltip("Grid Snap Interval (Click to Cycle: 1, 5, 10, 50, 100)");
    snapValBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->CycleGridSnapSize();
    });

    // 8. Focus Button [F]
    auto focusBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    focusBtn->setContent(
        Engivix::UI::Icon("crosshair").iconSize(14).color(editor::EditorColors::TextSecondary)
    );
    focusBtn->tooltip("Focus on Selected Component (F)");
    focusBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->FocusOnSelected();
    });

    // 9. Reset Camera View Button
    auto resetCamBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    resetCamBtn->setContent(
        Engivix::UI::Icon("home").iconSize(14).color(editor::EditorColors::TextSecondary)
    );
    resetCamBtn->tooltip("Reset Camera View");
    resetCamBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->ResetCamera();
    });

    // 10. Camera Flight Speed Button
    auto camSpeedBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(6, 4);
    camSpeedBtn->setContent(
        SNew(SHorizontalBox).spacing(3).vCenter()
        + hSlot().autoWidth().vCenter()[
            Engivix::UI::Icon("video").iconSize(13).color(editor::EditorColors::TextSecondary)
        ]
        + hSlot().autoWidth().vCenter()[
            SNew(STextBlock).text(TAttribute<std::string>([bpClient]() {
                if (!bpClient) return std::string("4");
                float spd = bpClient->GetCameraSpeed();
                int val = std::max(1, (int)std::round(spd / 2.5f));
                return std::to_string(val);
            })).fontSize(10).bold().color(editor::EditorColors::TextSecondary)
        ]
    );
    camSpeedBtn->tooltip("Camera Flight Speed (Click to Cycle: 1 to 8)");
    camSpeedBtn->onClicked([bpClient]() {
        if (bpClient) bpClient->CycleCameraSpeed();
    });

    // Helper for subtle vertical separator line
    auto makeSeparator = []() -> Ref<Engivix::UI::SWidget> {
        return SNew(SBox)
            .w(1.0f)
            .h(14.0f)[
                SNew(SBorder)
                    .backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 0.8f))
                    .padding(0.0f)
            ];
    };

    // Assemble top toolbar bar
    auto topToolbar = SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.88f))
        .borderColor(glm::vec4(0.18f, 0.18f, 0.22f, 0.85f))
        .borderThickness(1.0f)
        .cornerRadius(6.0f)
        .padding(4.0f, 2.0f)[
            SNew(SHorizontalBox).spacing(4).vCenter()
            + hSlot().autoWidth().vCenter()[viewModeBtn]
            + hSlot().autoWidth().vCenter()[makeSeparator()]
            + hSlot().autoWidth().vCenter()[translateBtn]
            + hSlot().autoWidth().vCenter()[rotateBtn]
            + hSlot().autoWidth().vCenter()[scaleBtn]
            + hSlot().autoWidth().vCenter()[makeSeparator()]
            + hSlot().autoWidth().vCenter()[spaceToggle]
            + hSlot().autoWidth().vCenter()[makeSeparator()]
            + hSlot().autoWidth().vCenter()[snapToggle]
            + hSlot().autoWidth().vCenter()[snapValBtn]
            + hSlot().autoWidth().vCenter()[makeSeparator()]
            + hSlot().autoWidth().vCenter()[camSpeedBtn]
            + hSlot().autoWidth().vCenter()[makeSeparator()]
            + hSlot().autoWidth().vCenter()[focusBtn]
            + hSlot().autoWidth().vCenter()[resetCamBtn]
        ];

    // Assemble bottom status info bar
    auto bottomStatus = SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.75f))
        .borderColor(glm::vec4(0.16f, 0.16f, 0.18f, 0.6f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        .padding(8.0f, 4.0f)[
            SNew(SHorizontalBox).spacing(12).vCenter()
            + hSlot().autoWidth().vCenter()[
                SNew(STextBlock).text(TAttribute<std::string>([state, bpClient]() {
                    if (!state || state->SelectedComponentName.empty()) {
                        return std::string("Perspective | No Component Selected");
                    }
                    if (bpClient && bpClient->IsDraggingGizmo() && state->CurrentBlueprint) {
                        for (const auto& c : state->CurrentBlueprint->Components) {
                            if (c.Name == state->SelectedComponentName) {
                                char buf[128];
                                snprintf(buf, sizeof(buf), "Perspective | [%s] Pos: (%.1f, %.1f, %.1f) Rot: (%.0f, %.0f, %.0f)",
                                         c.Name.c_str(), c.Position.x, c.Position.y, c.Position.z,
                                         c.Rotation.x, c.Rotation.y, c.Rotation.z);
                                return std::string(buf);
                            }
                        }
                    }
                    return "Perspective | Selected: " + state->SelectedComponentName;
                })).fontSize(10).bold().color(editor::EditorColors::TextPrimary)
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(STextBlock)
                    .text("[W] Move  [E] Rotate  [R] Scale  [F] Focus  [Del] Delete  [RMB] Fly/Orbit")
                    .fontSize(9)
                    .color(editor::EditorColors::TextDisabled)
            ]
        ];

    return SNew(SOverlay)
        + oSlot()[state->PreviewWidget]
        + oSlot().hLeft().vTop().p(8)[topToolbar]
        + oSlot().hLeft().vBottom().p(8)[bottomStatus];
}

// ============================================================================
// Build Variables Panel (sidebar)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildVariablesPanel(std::shared_ptr<BlueprintEditorPanel::State> state) {
    using namespace Engivix::UI;
    auto panel = SNew(SVerticalBox).spacing(4).p(4);

    *panel << SNew(SHorizontalBox).spacing(4)
        + hSlot().fill()[SNew(STextBlock).text("VARIABLES").bold().fontSize(10).color(glm::vec4(0.5f,0.5f,0.6f,1.0f))]
        + hSlot().autoWidth()[SNew(SButton).text("+").padding(4,2).onClicked([weakState = std::weak_ptr<BlueprintEditorPanel::State>(state)]() {
            auto state = weakState.lock();
            if (!state) return;
            auto namePtr = std::make_shared<std::string>("NewVar");
            auto typePtr = std::make_shared<std::string>("Float");
            Ref<SFormDialog> dialog;
            SAssignNew(dialog, SFormDialog);
            dialog->construct();
            dialog->title("Add Variable").size({340, 230});
            auto name = SNew(SEditableText).text("NewVar").onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
            auto type = SNew(SComboBox);
            type->addItem("Float"); type->addItem("Int"); type->addItem("Bool"); type->addItem("String"); type->addItem("Vector3");
            type->selectIndex(0);
            type->onSelectionChanged([typePtr](int, const FComboBoxItem& i){ *typePtr = i.label; });
            dialog->addInputSection("Name:", name);
            dialog->addInputSection("Type:", type);
            WeakRef<SFormDialog> weakDialog = dialog;
            dialog->addAction("Cancel", [weakDialog]() mutable {
                if (auto d = weakDialog.lock()) d->close(false);
            });
            dialog->addAction("Add", [weakDialog, weakState, namePtr, typePtr]() mutable {
                if (auto s = weakState.lock()) {
                    if (s->CurrentBlueprint) {
                        BlueprintVariable v;
                        v.Name = namePtr->empty() ? "NewVar" : *namePtr;
                        if (*typePtr == "Float") v.Type = BlueprintVariableType::Float;
                        else if (*typePtr == "Int") v.Type = BlueprintVariableType::Int;
                        else if (*typePtr == "Bool") v.Type = BlueprintVariableType::Bool;
                        else if (*typePtr == "String") v.Type = BlueprintVariableType::String;
                        else v.Type = BlueprintVariableType::Vector3;
                        s->CurrentBlueprint->Variables.push_back(v);
                    }
                }
                if (auto d = weakDialog.lock()) d->close(true);
            });
            dialog->show();
        })]
    ;

    if (state->CurrentBlueprint) {
        for (auto& v : state->CurrentBlueprint->Variables) {
            std::string typeStr;
            switch (v.Type) {
                case BlueprintVariableType::Float: typeStr = "F"; break;
                case BlueprintVariableType::Int: typeStr = "I"; break;
                case BlueprintVariableType::Bool: typeStr = "B"; break;
                case BlueprintVariableType::String: typeStr = "S"; break;
                case BlueprintVariableType::Vector3: typeStr = "V3"; break;
            }
            *panel << SNew(SHorizontalBox).spacing(4)
                + hSlot().autoWidth()[SNew(STextBlock).text(typeStr).fontSize(9).color(glm::vec4(0.3f,0.7f,0.3f,1.0f))]
                + hSlot().fill()[SNew(STextBlock).text(v.Name).fontSize(11).color(glm::vec4(0.8f,0.8f,0.9f,1.0f))]
            ;
        }
    }

    return SNew(SBorder).backgroundColor(glm::vec4(0.12f,0.12f,0.14f,1.0f)).padding(4).cornerRadius(4)[panel];
}

// ============================================================================
// Build Full Blueprint Editor (returns graph + toolbar layout for dock tab)
// ============================================================================
Ref<Engivix::UI::SWidget> BlueprintEditorPanel::Build(EditorUI* editor) {
    using namespace Engivix::UI;

    std::shared_ptr<State> bpState;
    if (!s_ActiveEditors.empty()) {
        bpState = s_ActiveEditors.begin()->second;
    } else {
        bpState = std::make_shared<State>();
        bpState->Editor = editor;
    }

    // Ensure graph exists
    if (!bpState->BlueprintGraph) bpState->BlueprintGraph = CreateRef<Graph>();

    if (!bpState->PropertiesContainer) bpState->PropertiesContainer = SNew(SBox);
    if (!bpState->VariablesContainer) bpState->VariablesContainer = SNew(SBox);
    if (!bpState->ComponentsContainer) bpState->ComponentsContainer = SNew(SBox);
    if (!bpState->RecipesContainer) bpState->RecipesContainer = SNew(SBox);
    if (!bpState->CompilerResultsContainer) bpState->CompilerResultsContainer = SNew(SBox);

    bpState->PropertiesContainer->setContent(BuildDetailsPanel(bpState));
    bpState->VariablesContainer->setContent(BuildMyBlueprintPanel(bpState));
    if (!bpState->CompilerResultsContainer) bpState->CompilerResultsContainer = SNew(SBox);
    if (!bpState->FindResultsContainer) bpState->FindResultsContainer = SNew(SBox);

    bpState->PropertiesContainer->setContent(BuildDetailsPanel(bpState));
    bpState->VariablesContainer->setContent(BuildMyBlueprintPanel(bpState));
    bpState->RecipesContainer->setContent(BuildRecipesPanel(bpState));
    bpState->ComponentsContainer->setContent(BuildComponentsPanel(bpState));
    bpState->CompilerResultsContainer->setContent(BuildCompilerResultsPanel(bpState));
    bpState->FindResultsContainer->setContent(BuildFindResultsPanel(bpState));

    auto graphCanvas = BuildGraphCanvas(bpState, bpState->BlueprintGraph, "EVENT GRAPH", true);

    auto centerTabs = SNew(STabView);
    centerTabs.widget->addTab("Event Graph", "git-merge", graphCanvas);

    if (!bpState->ConstructionGraph) bpState->ConstructionGraph = CreateRef<Graph>();
    auto constCanvas = BuildGraphCanvas(bpState, bpState->ConstructionGraph, "CONSTRUCTION SCRIPT", false);
    bpState->ConstructionGraphPanel = dynamic_pointer_cast<SGraphPanel>(constCanvas);
    centerTabs.widget->addTab("Construction Script", "hammer", constCanvas);

    centerTabs.widget->addTab("Viewport", "monitor", BuildViewport(bpState));

    for (const auto& funcName : bpState->OpenFunctionNames) {
        if (!bpState->FunctionGraphs[funcName]) bpState->FunctionGraphs[funcName] = CreateRef<Graph>();
        auto funcCanvas = BuildGraphCanvas(bpState, bpState->FunctionGraphs[funcName], funcName, false);
        bpState->FunctionGraphPanels[funcName] = dynamic_pointer_cast<SGraphPanel>(funcCanvas);
        centerTabs.widget->addTab(funcName, "git-commit", funcCanvas);
    }

    bpState->TabView = centerTabs.widget;
    centerTabs.widget->onTabChanged([weakState = std::weak_ptr<State>(bpState)](int oldTab, int newTab) {
        auto state = weakState.lock();
        if (!state) return;
        if (newTab == 0) {
            state->GraphPanel = state->EventGraphPanel;
        } else if (newTab == 1) {
            state->GraphPanel = state->ConstructionGraphPanel;
        } else if (newTab == 2) {
            state->GraphPanel.reset();
        } else if (newTab >= 3) {
            int funcIdx = newTab - 3;
            if (funcIdx >= 0 && funcIdx < (int)state->OpenFunctionNames.size()) {
                const auto& fName = state->OpenFunctionNames[funcIdx];
                auto it = state->FunctionGraphPanels.find(fName);
                if (it != state->FunctionGraphPanels.end()) {
                    state->GraphPanel = it->second;
                }
            }
        }
    });
    centerTabs.widget->activeTab(0, true);

    auto bottomTabs = SNew(STabView);
    bottomTabs.widget->addTab("Compiler Results", "terminal", bpState->CompilerResultsContainer);
    bottomTabs.widget->addTab("Find Results", "search", bpState->FindResultsContainer);
    bpState->BottomResultsTabView = bottomTabs.widget;

    auto centerSplit = SNew(SSplitter).orientation(ESplitDirection::Vertical)
        + sSlot().fill(0.75f)[centerTabs.widget]
        + sSlot().fill(0.25f)[bottomTabs.widget];

    auto leftBottomTabs = SNew(STabView);
    leftBottomTabs.widget->addTab("My Blueprint", "list", bpState->VariablesContainer);
    leftBottomTabs.widget->addTab("Recipes", "book-open", bpState->RecipesContainer);
    bpState->LeftBottomTabs = leftBottomTabs.widget;

    auto leftSplit = SNew(SSplitter).orientation(ESplitDirection::Vertical)
        + sSlot().fill(0.25f)[bpState->ComponentsContainer]
        + sSlot().fill(0.75f)[leftBottomTabs.widget];

    auto mainSplitter = SNew(SSplitter).orientation(ESplitDirection::Horizontal)
        + sSlot().fill(0.28f)[leftSplit.widget]
        + sSlot().fill(0.48f)[centerSplit.widget]
        + sSlot().fill(0.24f)[bpState->PropertiesContainer];

    return SNew(SVerticalBox)
        + vSlot().autoHeight()[BuildToolbar(bpState)]
        + vSlot().fill()[mainSplitter.widget];
}

void BlueprintEditorPanel::ShowInTab(EditorUI* editor) {
    if (!s_ActiveEditors.empty()) {
        ShowInTab(s_ActiveEditors.begin()->second, editor);
    } else {
        auto state = std::make_shared<State>();
        state->Editor = editor;
        ShowInTab(state, editor);
    }
}

void BlueprintEditorPanel::ShowInTab(std::shared_ptr<State> state, EditorUI* editor) {
    using namespace Engivix::UI;
    auto mainNode = editor->GetState().MainDockNode.lock();
    if (!mainNode) return;

    std::string bpName;
    if (!state->CurrentFilePath.empty())
        bpName = std::filesystem::path(state->CurrentFilePath).stem().string();

    std::string bpTabId = "BlueprintEditor_" + bpName;

    // Check for existing tab
    if (auto existing = mainNode->findTabById(bpTabId)) {
        mainNode->setActiveTab(existing);
        RebuildFunctionTabsInPlace(state);
        return;
    }

    if (!state->BlueprintGraph) state->BlueprintGraph = CreateRef<Graph>();

    if (!state->PropertiesContainer) state->PropertiesContainer = SNew(SBox);
    if (!state->VariablesContainer) state->VariablesContainer = SNew(SBox);
    if (!state->ComponentsContainer) state->ComponentsContainer = SNew(SBox);
    if (!state->RecipesContainer) state->RecipesContainer = SNew(SBox);
    if (!state->CompilerResultsContainer) state->CompilerResultsContainer = SNew(SBox);
    if (!state->FindResultsContainer) state->FindResultsContainer = SNew(SBox);

    state->PropertiesContainer->setContent(BuildDetailsPanel(state));
    state->VariablesContainer->setContent(BuildMyBlueprintPanel(state));
    state->RecipesContainer->setContent(BuildRecipesPanel(state));
    state->ComponentsContainer->setContent(BuildComponentsPanel(state));
    state->CompilerResultsContainer->setContent(BuildCompilerResultsPanel(state));
    state->FindResultsContainer->setContent(BuildFindResultsPanel(state));

    auto graphCanvas = BuildGraphCanvas(state, state->BlueprintGraph, "EVENT GRAPH", true);

    auto centerTabs = SNew(STabView);
    centerTabs.widget->addTab("Event Graph", "git-merge", graphCanvas);

    if (!state->ConstructionGraph) state->ConstructionGraph = CreateRef<Graph>();
    auto constCanvas = BuildGraphCanvas(state, state->ConstructionGraph, "CONSTRUCTION SCRIPT", false);
    state->ConstructionGraphPanel = dynamic_pointer_cast<SGraphPanel>(constCanvas);
    centerTabs.widget->addTab("Construction Script", "hammer", constCanvas);

    centerTabs.widget->addTab("Viewport", "monitor", BuildViewport(state));

    for (const auto& funcName : state->OpenFunctionNames) {
        if (!state->FunctionGraphs[funcName]) state->FunctionGraphs[funcName] = CreateRef<Graph>();
        auto funcCanvas = BuildGraphCanvas(state, state->FunctionGraphs[funcName], funcName, false);
        state->FunctionGraphPanels[funcName] = dynamic_pointer_cast<SGraphPanel>(funcCanvas);
        centerTabs.widget->addTab(funcName, "git-commit", funcCanvas);
    }

    state->TabView = centerTabs.widget;
    centerTabs.widget->onTabChanged([weakState = std::weak_ptr<State>(state)](int oldTab, int newTab) {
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

    auto bottomTabs = SNew(STabView);
    bottomTabs.widget->addTab("Compiler Results", "terminal", state->CompilerResultsContainer);
    bottomTabs.widget->addTab("Find Results", "search", state->FindResultsContainer);
    state->BottomResultsTabView = bottomTabs.widget;

    auto centerSplit = SNew(SSplitter).orientation(ESplitDirection::Vertical)
        + sSlot().fill(0.75f)[centerTabs.widget]
        + sSlot().fill(0.25f)[bottomTabs.widget];

    auto leftBottomTabs = SNew(STabView);
    leftBottomTabs.widget->addTab("My Blueprint", "list", state->VariablesContainer);
    leftBottomTabs.widget->addTab("Recipes", "book-open", state->RecipesContainer);
    state->LeftBottomTabs = leftBottomTabs.widget;

    auto leftSplit = SNew(SSplitter).orientation(ESplitDirection::Vertical)
        + sSlot().fill(0.25f)[state->ComponentsContainer]
        + sSlot().fill(0.75f)[leftBottomTabs.widget];

    auto mainSplitter = SNew(SSplitter).orientation(ESplitDirection::Horizontal)
        + sSlot().fill(0.28f)[leftSplit.widget]
        + sSlot().fill(0.48f)[centerSplit.widget]
        + sSlot().fill(0.24f)[state->PropertiesContainer];

    auto bpContent = SNew(SVerticalBox)
        + vSlot().autoHeight()[BuildToolbar(state)]
        + vSlot().fill()[mainSplitter.widget];

    if (state->BlueprintGraph) {
        state->BlueprintGraph->setOnStructureChanged([weakState = std::weak_ptr<State>(state)]() {
            if (auto s = weakState.lock()) s->MarkDirty();
        });
    }
    if (state->ConstructionGraph) {
        state->ConstructionGraph->setOnStructureChanged([weakState = std::weak_ptr<State>(state)]() {
            if (auto s = weakState.lock()) s->MarkDirty();
        });
    }

    std::string tabTitle = bpName.empty() ? "Blueprint Editor" : bpName;
    auto tab = SNew(SDockTab).tabId(bpTabId).title(tabTitle).icon("network").content(bpContent.widget).majorTab(true).widget;
    tab->setDirty(state->IsDirty);
    state->DockTab = tab;
    tab->onClosed([filePath = state->CurrentFilePath](Ref<Engivix::UI::SDockTab>) {
        BlueprintEditorPanel::CloseAsset(filePath);
    });
    mainNode->addTab(tab, true);
}

void BlueprintEditorPanel::CloseAsset(const std::string& filePath) {
    auto it = s_ActiveEditors.find(filePath);
    if (it != s_ActiveEditors.end()) {
        if (auto& state = it->second) {
            if (state->BlueprintGraph) state->BlueprintGraph->setOnStructureChanged(nullptr);
            if (state->ConstructionGraph) state->ConstructionGraph->setOnStructureChanged(nullptr);
            for (auto& [name, fg] : state->FunctionGraphs) {
                if (fg) fg->setOnStructureChanged(nullptr);
            }
            state->Editor = nullptr;
            state->CurrentBlueprint = nullptr;
            state->BlueprintGraph = nullptr;
            state->DebugIR = nullptr;
            state->FiberContext = nullptr;
            state->ConstructionGraph = nullptr;
            state->FunctionGraphs.clear();
            state->FunctionGraphPanels.clear();
            state->PropertiesContainer = nullptr;
            state->VariablesContainer = nullptr;
            state->ComponentsContainer = nullptr;
            state->CompilerResultsContainer = nullptr;
            state->FindResultsContainer = nullptr;
            state->BottomResultsTabView = nullptr;
            state->TabView = nullptr;
            state->RecipesContainer = nullptr;
            state->PreviewWidget = nullptr;
            state->PendingConnectionPin = nullptr;
            state->GraphPanel = nullptr;
            state->EventGraphPanel = nullptr;
            state->DockTab = nullptr;
        }
        s_ActiveEditors.erase(it);
        ENG_CORE_INFO("[BlueprintEditorPanel] Closed editor and released state for: {}", filePath);
    }
}

void BlueprintEditorPanel::ClearActiveEditors() {
    for (auto& [path, state] : s_ActiveEditors) {
        if (state) {
            if (state->BlueprintGraph) state->BlueprintGraph->setOnStructureChanged(nullptr);
            if (state->ConstructionGraph) state->ConstructionGraph->setOnStructureChanged(nullptr);
            for (auto& [name, fg] : state->FunctionGraphs) {
                if (fg) fg->setOnStructureChanged(nullptr);
            }
            state->Editor = nullptr;
            state->CurrentBlueprint = nullptr;
            state->BlueprintGraph = nullptr;
            state->DebugIR = nullptr;
            state->FiberContext = nullptr;
            state->ConstructionGraph = nullptr;
            state->FunctionGraphs.clear();
            state->FunctionGraphPanels.clear();
            state->PropertiesContainer = nullptr;
            state->VariablesContainer = nullptr;
            state->ComponentsContainer = nullptr;
            state->CompilerResultsContainer = nullptr;
            state->FindResultsContainer = nullptr;
            state->BottomResultsTabView = nullptr;
            state->TabView = nullptr;
            state->RecipesContainer = nullptr;
            state->PreviewWidget = nullptr;
            state->PendingConnectionPin = nullptr;
            state->GraphPanel = nullptr;
            state->EventGraphPanel = nullptr;
            state->DockTab = nullptr;
        }
    }
    s_ActiveEditors.clear();
    ENG_CORE_INFO("[BlueprintEditorPanel] Cleared all active editors");
}

void BlueprintEditorPanel::OpenFunctionTab(const std::shared_ptr<State>& state, const std::string& funcName) {
    using namespace Engivix::UI;
    if (!state || funcName.empty()) return;

    // Check if already open
    auto it = std::find(state->OpenFunctionNames.begin(), state->OpenFunctionNames.end(), funcName);
    if (it != state->OpenFunctionNames.end()) {
        int tabIdx = 3 + (int)std::distance(state->OpenFunctionNames.begin(), it);
        if (auto tv = state->TabView.lock()) {
            tv->activeTab(tabIdx);
        }
        auto panelIt = state->FunctionGraphPanels.find(funcName);
        if (panelIt != state->FunctionGraphPanels.end()) {
            state->GraphPanel = panelIt->second;
        }
        state->SelectedFunctionName = funcName;
        state->SelectedVariableName.clear();
        state->SelectedLocalVariableName.clear();
        state->SelectedNode.reset();
        return;
    }

    state->OpenFunctionNames.push_back(funcName);
    if (!state->FunctionGraphs[funcName]) {
        state->FunctionGraphs[funcName] = CreateRef<Engivix::UI::Graph>();
        state->FunctionGraphs[funcName]->setOnStructureChanged([weakState = std::weak_ptr<State>(state)]() {
            if (auto s = weakState.lock()) s->MarkDirty();
        });
    }

    auto funcCanvas = BuildGraphCanvas(state, state->FunctionGraphs[funcName], funcName, false);
    state->FunctionGraphPanels[funcName] = dynamic_pointer_cast<SGraphPanel>(funcCanvas);

    if (auto tv = state->TabView.lock()) {
        tv->addTab(funcName, "git-commit", funcCanvas);
        int tabIdx = 3 + (int)state->OpenFunctionNames.size() - 1;
        tv->activeTab(tabIdx);
    }
    state->GraphPanel = state->FunctionGraphPanels[funcName];
    state->SelectedFunctionName = funcName;
    state->SelectedVariableName.clear();
    state->SelectedLocalVariableName.clear();
    state->SelectedNode.reset();
}

void BlueprintEditorPanel::CloseFunctionTab(const std::shared_ptr<State>& state, const std::string& funcName) {
    if (!state || funcName.empty()) return;

    auto it = std::find(state->OpenFunctionNames.begin(), state->OpenFunctionNames.end(), funcName);
    if (it == state->OpenFunctionNames.end()) return;

    int funcIdx = (int)std::distance(state->OpenFunctionNames.begin(), it);
    int tabIdx = 3 + funcIdx;

    state->OpenFunctionNames.erase(it);
    state->FunctionGraphPanels.erase(funcName);

    if (auto tv = state->TabView.lock()) {
        tv->removeTab(tabIdx);
        int activeIdx = tv->getActiveTab();
        if (activeIdx == 0) state->GraphPanel = state->EventGraphPanel;
        else if (activeIdx == 1) state->GraphPanel = state->ConstructionGraphPanel;
        else if (activeIdx == 2) state->GraphPanel.reset();
        else if (activeIdx >= 3) {
            int fIdx = activeIdx - 3;
            if (fIdx >= 0 && fIdx < (int)state->OpenFunctionNames.size()) {
                const auto& fName = state->OpenFunctionNames[fIdx];
                auto pIt = state->FunctionGraphPanels.find(fName);
                if (pIt != state->FunctionGraphPanels.end()) {
                    state->GraphPanel = pIt->second;
                }
            }
        }
    }

    if (state->SelectedFunctionName == funcName) {
        state->SelectedFunctionName.clear();
    }
}

void BlueprintEditorPanel::RenameFunctionTab(const std::shared_ptr<State>& state, const std::string& oldName, const std::string& newName) {
    if (!state || oldName.empty() || newName.empty() || oldName == newName) return;

    auto it = std::find(state->OpenFunctionNames.begin(), state->OpenFunctionNames.end(), oldName);
    if (it != state->OpenFunctionNames.end()) {
        int funcIdx = (int)std::distance(state->OpenFunctionNames.begin(), it);
        *it = newName;
        int tabIdx = 3 + funcIdx;
        if (auto tv = state->TabView.lock()) {
            tv->setTabLabel(tabIdx, newName);
        }
    }

    if (state->FunctionGraphs.find(oldName) != state->FunctionGraphs.end()) {
        state->FunctionGraphs[newName] = state->FunctionGraphs[oldName];
        state->FunctionGraphs.erase(oldName);
    }
    if (state->FunctionGraphPanels.find(oldName) != state->FunctionGraphPanels.end()) {
        state->FunctionGraphPanels[newName] = state->FunctionGraphPanels[oldName];
        state->FunctionGraphPanels.erase(oldName);
    }

    if (state->SelectedFunctionName == oldName) {
        state->SelectedFunctionName = newName;
    }
}

void BlueprintEditorPanel::RebuildFunctionTabsInPlace(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    if (!state) return;
    auto tv = state->TabView.lock();
    if (!tv) return;

    while (tv->getTabCount() > 3) {
        tv->removeTab(tv->getTabCount() - 1);
    }

    state->FunctionGraphPanels.clear();

    for (const auto& funcName : state->OpenFunctionNames) {
        if (!state->FunctionGraphs[funcName]) {
            state->FunctionGraphs[funcName] = CreateRef<Engivix::UI::Graph>();
            state->FunctionGraphs[funcName]->setOnStructureChanged([weakState = std::weak_ptr<State>(state)]() {
                if (auto s = weakState.lock()) s->MarkDirty();
            });
        }
        auto funcCanvas = BuildGraphCanvas(state, state->FunctionGraphs[funcName], funcName, false);
        state->FunctionGraphPanels[funcName] = dynamic_pointer_cast<SGraphPanel>(funcCanvas);
        tv->addTab(funcName, "git-commit", funcCanvas);
    }

    int activeIdx = tv->getActiveTab();
    if (activeIdx == 0) state->GraphPanel = state->EventGraphPanel;
    else if (activeIdx == 1) state->GraphPanel = state->ConstructionGraphPanel;
    else if (activeIdx == 2) state->GraphPanel.reset();
    else if (activeIdx >= 3) {
        int fIdx = activeIdx - 3;
        if (fIdx >= 0 && fIdx < (int)state->OpenFunctionNames.size()) {
            const auto& fName = state->OpenFunctionNames[fIdx];
            auto pIt = state->FunctionGraphPanels.find(fName);
            if (pIt != state->FunctionGraphPanels.end()) {
                state->GraphPanel = pIt->second;
            }
        }
    }
}

void BlueprintEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
    if (s_ActiveEditors.find(filePath) != s_ActiveEditors.end()) {
        ShowInTab(s_ActiveEditors[filePath], editor);
        return;
    }

    auto state = std::make_shared<State>();
    state->CurrentFilePath = filePath;
    state->CurrentBlueprint = CreateRef<BlueprintAsset>();
    state->BlueprintGraph = CreateRef<Engivix::UI::Graph>();
    BlueprintSerializer::Deserialize(filePath, state->CurrentBlueprint);
    if (!state->CurrentBlueprint->Handle) {
        state->CurrentBlueprint->Handle = AssetManager::ImportAsset(filePath);
    }
    if (state->CurrentBlueprint->BlueprintName.empty()) {
        state->CurrentBlueprint->BlueprintName = std::filesystem::path(filePath).stem().string();
    }
    AssetManager::AddAssetToCache(state->CurrentBlueprint->Handle, state->CurrentBlueprint);
    if (!state->CurrentBlueprint->EditorData.empty()) {
        try {
            nlohmann::json editorData = nlohmann::json::parse(state->CurrentBlueprint->EditorData);
            auto nodeFactory = [](const std::string& type) { return Engivix::NodeRegistry<Engivix::BlueprintDomain>::Get().CreateNode(type); };
            if (editorData.contains("main_graph")) {
                Engivix::GraphSerialization::DeserializeGraph(editorData["main_graph"], state->BlueprintGraph.get(), nodeFactory);
            }
            if (editorData.contains("construction_graph")) {
                state->ConstructionGraph = CreateRef<Engivix::UI::Graph>();
                Engivix::GraphSerialization::DeserializeGraph(editorData["construction_graph"], state->ConstructionGraph.get(), nodeFactory);
            }
            if (editorData.contains("functions")) {
                for (const auto& funcData : editorData["functions"]) {
                    std::string name = funcData["name"];
                    auto g = CreateRef<Engivix::UI::Graph>();
                    if (funcData.contains("graph")) {
                        Engivix::GraphSerialization::DeserializeGraph(funcData["graph"], g.get(), nodeFactory);
                    }
                    state->FunctionGraphs[name] = g;
                }
            }
        } catch (...) {}
    }
    state->Editor = editor;

    // Spawn starter nodes if graph is newly created or empty
    if (state->BlueprintGraph->getNodes().empty()) {
        auto beginPlay = Engivix::NodeRegistry<Engivix::BlueprintDomain>::Get().CreateNode("event_begin_play");
        if (beginPlay) {
            beginPlay->position = glm::vec2(80.0f, 120.0f);
            state->BlueprintGraph->addNode(beginPlay);
        }
        auto tick = Engivix::NodeRegistry<Engivix::BlueprintDomain>::Get().CreateNode("event_tick");
        if (tick) {
            tick->position = glm::vec2(80.0f, 280.0f);
            state->BlueprintGraph->addNode(tick);
        }
    }
    if (!state->ConstructionGraph) {
        state->ConstructionGraph = CreateRef<Engivix::UI::Graph>();
        auto entry = Engivix::NodeRegistry<Engivix::BlueprintDomain>::Get().CreateNode("function_entry");
        if (entry) {
            entry->title = "ConstructionScript";
            entry->position = glm::vec2(80.0f, 120.0f);
            state->ConstructionGraph->addNode(entry);
        }
    }

    s_ActiveEditors[filePath] = state;
    ShowInTab(state, editor);
}

Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildRecipesPanel(const std::shared_ptr<State>& state) {
    return BlueprintRecipesManager::BuildRecipesPanel(state);
}

}
