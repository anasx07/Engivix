#include "BehaviorTreeEditorPanel.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/AI/BehaviorTree.h"

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"

#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"

#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphBuilder.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphActionMenu.h"

#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"

#include "Editor/EditorUI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"

#include <filesystem>
#include <functional>
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace Engivix {

    class BTGraphNode : public Engivix::UI::GraphNode {
    public:
        BTGraphNode(const std::string& id, const std::string& title) 
            : Engivix::UI::GraphNode(id, title) {}

        float CooldownTime = 2.0f;
        float WaitTime = 1.0f;
        std::string BlackboardKey = "Target";
        std::string BlackboardValue = "None";
        std::string ValueType = "String"; // Int, Float, Bool, String
    };

    std::unordered_map<std::string, std::shared_ptr<BehaviorTreeEditorPanel::State>> BehaviorTreeEditorPanel::s_ActiveEditors;

    void BehaviorTreeEditorPanel::State::MarkDirty() {
        IsDirty = true;
        if (auto tab = DockTab.lock()) {
            tab->setDirty(true);
        }
    }

    static std::vector<Engivix::UI::GraphNode*> GetChildNodesSorted(Engivix::UI::GraphNode* parent) {
        std::vector<Engivix::UI::GraphNode*> children;
        for (auto& pin : parent->outputPins) {
            for (auto& link : pin->links) {
                if (link && link->endPin && link->endPin->node) {
                    children.push_back(link->endPin->node);
                }
            }
        }
        std::sort(children.begin(), children.end(), [](Engivix::UI::GraphNode* a, Engivix::UI::GraphNode* b) {
            return a->position.x < b->position.x;
        });
        return children;
    }

    static nlohmann::json SerializeNodeRecursive(Engivix::UI::GraphNode* node) {
        if (!node) return nlohmann::json::object();

        nlohmann::json j;
        j["Type"] = node->nodeType;
        j["Name"] = node->title;
        j["Position"] = { node->position.x, node->position.y };

        auto btNode = dynamic_cast<BTGraphNode*>(node);
        if (btNode) {
            if (node->nodeType == "Cooldown") {
                j["CooldownTime"] = btNode->CooldownTime;
            } else if (node->nodeType == "Wait") {
                j["WaitTime"] = btNode->WaitTime;
            } else if (node->nodeType == "SetBlackboard") {
                j["Key"] = btNode->BlackboardKey;
                j["ValueType"] = btNode->ValueType;
                if (btNode->ValueType == "Int") {
                    try { j["Value"] = std::stoi(btNode->BlackboardValue); } catch (...) { j["Value"] = 0; }
                    j["Type"] = "SetBlackboardInt";
                } else if (btNode->ValueType == "Float") {
                    try { j["Value"] = std::stof(btNode->BlackboardValue); } catch (...) { j["Value"] = 0.0f; }
                    j["Type"] = "SetBlackboardFloat";
                } else if (btNode->ValueType == "Bool") {
                    j["Value"] = (btNode->BlackboardValue == "true" || btNode->BlackboardValue == "1");
                    j["Type"] = "SetBlackboardBool";
                } else {
                    j["Value"] = btNode->BlackboardValue;
                    j["Type"] = "SetBlackboardString";
                }
            }
        }

        std::vector<Engivix::UI::GraphNode*> children = GetChildNodesSorted(node);
        if (node->nodeType == "Sequence" || node->nodeType == "Selector") {
            nlohmann::json childrenArray = nlohmann::json::array();
            for (auto* child : children) {
                childrenArray.push_back(SerializeNodeRecursive(child));
            }
            j["Children"] = childrenArray;
        } else if (node->nodeType == "Cooldown" || node->nodeType == "ForceSuccess" || node->nodeType == "Root") {
            if (!children.empty()) {
                j["Child"] = SerializeNodeRecursive(children[0]);
            }
        }

        return j;
    }

    static Ref<BTGraphNode> DeserializeVisualNodeRecursive(const nlohmann::json& j, Ref<Engivix::UI::Graph> graph, glm::vec2& posOffset) {
        if (!j.contains("Type")) return nullptr;

        std::string type = j["Type"];
        std::string name = j.value("Name", type);

        glm::vec2 pos = { 100.0f, 100.0f };
        if (j.contains("Position") && j["Position"].is_array() && j["Position"].size() == 2) {
            pos.x = j["Position"][0];
            pos.y = j["Position"][1];
        } else {
            pos += posOffset;
            posOffset += glm::vec2(60.0f, 60.0f);
        }

        auto id = "bt_node_" + std::to_string(graph->getNodes().size());
        auto node = CreateRef<BTGraphNode>(id, name);
        node->nodeType = type;
        node->position = pos;

        if (type == "Cooldown") {
            node->CooldownTime = j.value("CooldownTime", 2.0f);
            node->color = { 0.45f, 0.15f, 0.45f, 1.0f }; // Purple
        } else if (type == "Wait") {
            node->WaitTime = j.value("WaitTime", 1.0f);
            node->color = { 0.15f, 0.45f, 0.15f, 1.0f }; // Green
        } else if (type == "SetBlackboard" || type == "SetBlackboardInt" || type == "SetBlackboardFloat" || type == "SetBlackboardBool" || type == "SetBlackboardString") {
            node->nodeType = "SetBlackboard";
            node->BlackboardKey = j.value("Key", "");
            node->ValueType = j.value("ValueType", "String");
            if (j.contains("Value")) {
                if (j["Value"].is_string()) node->BlackboardValue = j["Value"];
                else if (j["Value"].is_boolean()) node->BlackboardValue = j["Value"] ? "true" : "false";
                else node->BlackboardValue = j["Value"].dump();
            }
            node->color = { 0.15f, 0.15f, 0.45f, 1.0f }; // Blue
        } else if (type == "Sequence") {
            node->color = { 0.3f, 0.3f, 0.3f, 1.0f }; // Dark Grey
        } else if (type == "Selector") {
            node->color = { 0.4f, 0.25f, 0.15f, 1.0f }; // Orange-brown
        }

        if (type != "Root") {
            node->addInputPin("In", Engivix::UI::PinType::Execution);
        }
        if (type == "Sequence" || type == "Selector" || type == "Cooldown" || type == "ForceSuccess" || type == "Root") {
            node->addOutputPin("Out", Engivix::UI::PinType::Execution);
        }

        graph->addNode(node);

        if (j.contains("Children") && j["Children"].is_array()) {
            for (const auto& childJ : j["Children"]) {
                if (auto childNode = DeserializeVisualNodeRecursive(childJ, graph, posOffset)) {
                    graph->addLink(node->outputPins[0].get(), childNode->inputPins[0].get());
                }
            }
        } else if (j.contains("Child")) {
            if (auto childNode = DeserializeVisualNodeRecursive(j["Child"], graph, posOffset)) {
                graph->addLink(node->outputPins[0].get(), childNode->inputPins[0].get());
            }
        }

        return node;
    }

    static void LoadVisualGraph(Ref<Engivix::UI::Graph> graph, const std::string& filePath) {
        // Clear nodes and links from graph
        while (!graph->getNodes().empty()) {
            graph->removeNode(graph->getNodes()[0].get());
        }

        auto rootNodeBuilder = BuildNodeGraph(*graph)
            .SpawnNode<BTGraphNode>("Root", { 150.0f, 50.0f });
        rootNodeBuilder.getNode()->nodeType = "Root";
        rootNodeBuilder.getNode()->color = { 0.5f, 0.1f, 0.1f, 1.0f }; // Red
        rootNodeBuilder.Output("Out", Engivix::UI::PinType::Execution);
        auto rootNode = rootNodeBuilder.getNode();

        try {
            std::ifstream file(filePath);
            if (!file.is_open()) return;
            nlohmann::json j;
            file >> j;

            glm::vec2 posOffset = { 0.0f, 0.0f };
            if (auto firstChildNode = DeserializeVisualNodeRecursive(j, graph, posOffset)) {
                graph->addLink(rootNode->outputPins[0].get(), firstChildNode->inputPins[0].get());
            }
        } catch (...) {
            ENG_CORE_ERROR("BT Editor: Failed to load visual behavior tree file!");
        }
    }

    void BehaviorTreeEditorPanel::SaveBehaviorTree(std::shared_ptr<BehaviorTreeEditorPanel::State> state) {
        if (state->CurrentFilePath.empty() || !state->BTGraph) return;

        nlohmann::json rootJ;
        Engivix::UI::GraphNode* rootNode = nullptr;
        for (auto& node : state->BTGraph->getNodes()) {
            if (node->nodeType == "Root") {
                rootNode = node.get();
                break;
            }
        }

        if (rootNode) {
            std::vector<Engivix::UI::GraphNode*> children = GetChildNodesSorted(rootNode);
            if (!children.empty()) {
                rootJ = SerializeNodeRecursive(children[0]);
            } else {
                rootJ = nlohmann::json::object();
            }
        }

        std::ofstream file(state->CurrentFilePath);
        if (file.is_open()) {
            file << rootJ.dump(4);
            state->IsDirty = false;
            if (auto tab = state->DockTab.lock()) {
                tab->setDirty(false);
            }
            ENG_CORE_INFO("BT Editor: Saved behavior tree file: {}", state->CurrentFilePath);
        } else {
            ENG_CORE_ERROR("BT Editor: Failed to save behavior tree file!");
        }
    }

    Ref<Engivix::UI::SWidget> BehaviorTreeEditorPanel::Build(std::shared_ptr<BehaviorTreeEditorPanel::State> state, EditorUI* editor) {
        using namespace Engivix::UI;

        auto propertiesContainer = SNew(SBox);

        auto rebuildPropertiesPanel = [state, propertiesContainer, editor](Ref<GraphNode> selectedNode) mutable {
            if (!selectedNode) {
                propertiesContainer->setContent(SNew(STextBlock).text("Select a node to inspect properties").color(editor::EditorColors::TextDisabled));
                return;
            }

            auto container = SNew(SVerticalBox).spacing(10);
            *container << SNew(STextBlock).text("NODE PROPERTIES").bold().color(editor::EditorColors::TextSecondary);
            *container << SNew(SHorizontalBox)
                + hSlot().basis(100)[SNew(SLabel).text("Node Title:").color(editor::EditorColors::TextPrimary)]
                + hSlot().fill()[SNew(SEditableText).text(selectedNode->title).onTextChanged([selectedNode](const std::string& text) {
                    selectedNode->title = text;
                })];

            auto btNode = dynamic_cast<BTGraphNode*>(selectedNode.get());
            if (btNode) {
                if (selectedNode->nodeType == "Cooldown") {
                    *container << SNew(SHorizontalBox)
                        + hSlot().basis(100)[SNew(SLabel).text("Cooldown (s):").color(editor::EditorColors::TextPrimary)]
                        + hSlot().fill()[SNew(SEditableText).text(std::to_string(btNode->CooldownTime)).onTextChanged([btNode](const std::string& text) {
                            try { btNode->CooldownTime = std::stof(text); } catch (...) {}
                        })];
                } else if (selectedNode->nodeType == "Wait") {
                    *container << SNew(SHorizontalBox)
                        + hSlot().basis(100)[SNew(SLabel).text("Wait Time (s):").color(editor::EditorColors::TextPrimary)]
                        + hSlot().fill()[SNew(SEditableText).text(std::to_string(btNode->WaitTime)).onTextChanged([btNode](const std::string& text) {
                            try { btNode->WaitTime = std::stof(text); } catch (...) {}
                        })];
                } else if (selectedNode->nodeType == "SetBlackboard") {
                    *container << SNew(SHorizontalBox)
                        + hSlot().basis(100)[SNew(SLabel).text("BB Key:").color(editor::EditorColors::TextPrimary)]
                        + hSlot().fill()[SNew(SEditableText).text(btNode->BlackboardKey).onTextChanged([btNode](const std::string& text) {
                            btNode->BlackboardKey = text;
                        })];

                    auto typeCombo = SNew(SComboBox);
                    typeCombo->addItem("Int");
                    typeCombo->addItem("Float");
                    typeCombo->addItem("Bool");
                    typeCombo->addItem("String");
                    typeCombo->selectIndex(btNode->ValueType == "Int" ? 0 : (btNode->ValueType == "Float" ? 1 : (btNode->ValueType == "Bool" ? 2 : 3)));
                    typeCombo->onSelectionChanged([btNode](int idx, const FComboBoxItem&) {
                        btNode->ValueType = (idx == 0 ? "Int" : (idx == 1 ? "Float" : (idx == 2 ? "Bool" : "String")));
                    });

                    *container << SNew(SHorizontalBox)
                        + hSlot().basis(100)[SNew(SLabel).text("Value Type:").color(editor::EditorColors::TextPrimary)]
                        + hSlot().fill()[typeCombo].autoHeight();

                    *container << SNew(SHorizontalBox)
                        + hSlot().basis(100)[SNew(SLabel).text("Value:").color(editor::EditorColors::TextPrimary)]
                        + hSlot().fill()[SNew(SEditableText).text(btNode->BlackboardValue).onTextChanged([btNode](const std::string& text) {
                            btNode->BlackboardValue = text;
                        })];
                }
            }
            propertiesContainer->setContent(container);
        };

        auto graphPanel = SNew(SGraphPanel);
        graphPanel->setGraph(state->BTGraph);
        graphPanel->showGrid(true);
        graphPanel->gridSpacing(16.0f);
        graphPanel->snapToGrid(true);
        graphPanel->watermarkText("BEHAVIOR TREE");
        graphPanel->watermarkColor({ 1.0f, 1.0f, 1.0f, 0.04f });
        graphPanel->showZoomIndicator(true);

        auto pGraphPanel = graphPanel;
        state->GraphPanel = pGraphPanel;

        pGraphPanel->onSelectionChanged([rebuildPropertiesPanel](const std::vector<Ref<SGraphNode>>& selected) mutable {
            if (!selected.empty() && selected[0]) {
                rebuildPropertiesPanel(selected[0]->getNode());
            } else {
                rebuildPropertiesPanel(nullptr);
            }
        });

        pGraphPanel->onContextMenu([pGraphPanel, state](const glm::vec2& graphPos) mutable {
            std::vector<FGraphAction> actions = {
                { "Selector", "Composites", "Selector", "Selector", "f", "Adds a selector node", nullptr },
                { "Sequence", "Composites", "Sequence", "Sequence", "f", "Adds a sequence node", nullptr },
                { "Cooldown", "Decorators", "Cooldown", "Cooldown", "f", "Decorates a node with a custom cooldown period", nullptr },
                { "Wait", "Tasks", "Wait", "Wait", "f", "Leaf action that waits for a specific duration", nullptr },
                { "SetBlackboard", "Tasks", "SetBlackboard", "SetBlackboard", "f", "Leaf action that writes value to Blackboard", nullptr }
            };

            auto actionMenu = SNew(SGraphActionMenu);
            actionMenu->setActions(actions, [pGraphPanel, state, graphPos](const FGraphAction& action) mutable {
                auto id = "bt_node_" + std::to_string(state->BTGraph->getNodes().size());
                auto node = CreateRef<BTGraphNode>(id, action.label);
                node->nodeType = action.id;
                node->position = graphPos;

                if (node->nodeType == "Cooldown") {
                    node->color = { 0.45f, 0.15f, 0.45f, 1.0f };
                } else if (node->nodeType == "Wait") {
                    node->color = { 0.15f, 0.45f, 0.15f, 1.0f };
                } else if (node->nodeType == "SetBlackboard") {
                    node->color = { 0.15f, 0.15f, 0.45f, 1.0f };
                } else if (node->nodeType == "Sequence") {
                    node->color = { 0.3f, 0.3f, 0.3f, 1.0f };
                } else if (node->nodeType == "Selector") {
                    node->color = { 0.4f, 0.25f, 0.15f, 1.0f };
                }

                node->addInputPin("In", PinType::Execution);
                if (node->nodeType != "Wait" && node->nodeType != "SetBlackboard") {
                    node->addOutputPin("Out", PinType::Execution);
                }

                state->BTGraph->addNode(node);
                pGraphPanel->syncNodeWidgets();
                PopupManager::get().dismissOpenPopups();
            });

            auto popupBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(4)
                [actionMenu];

            auto popup = SNew(SPopup)[popupBorder];
            glm::vec2 screenPos = UIApplication::get().getInputRouter()->getLastMousePosition();
            popup->show(screenPos);
            PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
        });

        // Live Play-In-Editor (PIE) Debugging of Active Nodes
        pGraphPanel->onTick([pGraphPanel, state, editor](float) mutable {
            auto scene = Application::Get().GetActiveScene();
            auto sel = editor->GetState().Selection;
            if (!scene || !sel || !sel->HasSelection() || !state->BTGraph) return;

            Entity activeEntity(sel->GetPrimary(), scene.get());
            if (activeEntity && activeEntity.HasComponent<BehaviorTreeComponent>()) {
                auto& btc = activeEntity.GetComponent<BehaviorTreeComponent>();
                bool anyChanged = false;

                for (auto& node : state->BTGraph->getNodes()) {
                    glm::vec4 defaultColor = { 0.2f, 0.2f, 0.2f, 1.0f };
                    if (node->nodeType == "Root") defaultColor = { 0.5f, 0.1f, 0.1f, 1.0f };
                    else if (node->nodeType == "Cooldown") defaultColor = { 0.45f, 0.15f, 0.45f, 1.0f };
                    else if (node->nodeType == "Wait") defaultColor = { 0.15f, 0.45f, 0.15f, 1.0f };
                    else if (node->nodeType == "SetBlackboard") defaultColor = { 0.15f, 0.15f, 0.45f, 1.0f };
                    else if (node->nodeType == "Sequence") defaultColor = { 0.3f, 0.3f, 0.3f, 1.0f };
                    else if (node->nodeType == "Selector") defaultColor = { 0.4f, 0.25f, 0.15f, 1.0f };

                    glm::vec4 targetColor = defaultColor;
                    auto it = btc.ActiveNodesThisFrame.find(node->title); // check by title / Name
                    if (it != btc.ActiveNodesThisFrame.end()) {
                        EBTStatus nodeStatus = it->second;
                        if (nodeStatus == EBTStatus::Running) {
                            targetColor = { 0.95f, 0.75f, 0.05f, 1.0f }; // Glow Yellow / Gold
                        } else if (nodeStatus == EBTStatus::Success) {
                            targetColor = { 0.05f, 0.85f, 0.05f, 1.0f }; // Glow neon green
                        } else if (nodeStatus == EBTStatus::Failure) {
                            targetColor = { 0.85f, 0.05f, 0.05f, 1.0f }; // Glow red
                        }
                    }

                    if (node->color != targetColor) {
                        node->color = targetColor;
                        anyChanged = true;
                    }
                }

                if (anyChanged) {
                    pGraphPanel->syncNodeWidgets(); // Repaint instantly with gorgeous neon glow!
                }
            }
        });

        // Initialize properties panel to empty state
        rebuildPropertiesPanel(nullptr);

        auto toolbar = SNew(SHorizontalBox).spacing(10)
            + hSlot().autoWidth()[
                SNew(SButton).text("Save Tree").onClicked([state]() {
                    SaveBehaviorTree(state);
                })
            ]
            + hSlot().fill()[
                SNew(STextBlock).text("Asset: " + state->CurrentFilePath).color(editor::EditorColors::TextDisabled)
            ];

        auto mainContent = SNew(SVerticalBox).spacing(4)
            + vSlot().autoHeight().padding(4)[toolbar]
            + vSlot().fill()[
                SNew(SSplitter).orientation(ESplitDirection::Horizontal)
                    + sSlot().fill(0.75f)[graphPanel]
                    + sSlot().fill(0.25f)[
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(10)[
                            SNew(SScrollBox)[propertiesContainer]
                        ]
                    ]
            ];

        return mainContent;
    }

    void BehaviorTreeEditorPanel::ShowInTab(std::shared_ptr<BehaviorTreeEditorPanel::State> state, EditorUI* editor) {
        using namespace Engivix::UI;

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) { ENG_CORE_ERROR("ShowInTab: MainDockNode is null"); return; }

        std::string fileName = std::filesystem::path(state->CurrentFilePath).filename().string();
        std::string tabTitle = "Behavior Tree: " + fileName;
        std::string tabId = "BT_" + state->CurrentFilePath;

        auto content = Build(state, editor);
        auto tab = SNew(SDockTab).tabId(tabId).title(tabTitle).icon("git-branch").content(content).majorTab(true).widget;
        tab->setDirty(state->IsDirty);
        state->DockTab = tab;
        tab->onClosed([filePath = state->CurrentFilePath](Ref<Engivix::UI::SDockTab>) {
            BehaviorTreeEditorPanel::CloseAsset(filePath);
        });
        if (state->BTGraph) {
            state->BTGraph->setOnStructureChanged([state]() {
                state->MarkDirty();
            });
        }
        mainNode->addTab(tab, true);
    }

    void BehaviorTreeEditorPanel::CloseAsset(const std::string& filePath) {
        std::string absolutePath = std::filesystem::absolute(filePath).string();
        auto it = s_ActiveEditors.find(absolutePath);
        if (it == s_ActiveEditors.end()) {
            it = s_ActiveEditors.find(filePath);
        }
        if (it != s_ActiveEditors.end()) {
            if (auto& state = it->second) {
                state->Editor = nullptr;
                state->BTGraph = nullptr;
            }
            s_ActiveEditors.erase(it);
            ENG_CORE_INFO("[BehaviorTreeEditorPanel] Closed editor and released state for: {}", filePath);
        }
    }

    void BehaviorTreeEditorPanel::ClearActiveEditors() {
        for (auto& [path, state] : s_ActiveEditors) {
            if (state) {
                state->Editor = nullptr;
                state->BTGraph = nullptr;
            }
        }
        s_ActiveEditors.clear();
        ENG_CORE_INFO("[BehaviorTreeEditorPanel] Cleared all active editors");
    }

    void BehaviorTreeEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
        std::string absolutePath = std::filesystem::absolute(filePath).string();

        auto it = s_ActiveEditors.find(absolutePath);
        if (it != s_ActiveEditors.end()) {
            ShowInTab(it->second, editor);
            return;
        }

        auto state = std::make_shared<BehaviorTreeEditorPanel::State>();
        state->CurrentFilePath = absolutePath;
        state->Editor = editor;
        state->BTGraph = CreateRef<Engivix::UI::Graph>();

        LoadVisualGraph(state->BTGraph, absolutePath);

        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->setGraph(state->BTGraph);
        }

        s_ActiveEditors[absolutePath] = state;
        ShowInTab(state, editor);
    }



}
