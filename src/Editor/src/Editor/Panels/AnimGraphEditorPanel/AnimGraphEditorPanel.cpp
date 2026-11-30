#include "AnimGraphEditorPanel.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Runtime/Animation/AnimGraph.h"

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
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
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
#include "Engivix/Core/GraphSerialization.h"

#include <filesystem>
#include <functional>
#include <algorithm>
#include <fstream>
#include <nlohmann/json.hpp>

namespace Engivix {

    std::unordered_map<std::string, std::shared_ptr<AnimGraphEditorPanel::State>> AnimGraphEditorPanel::s_ActiveEditors;

    void AnimGraphEditorPanel::State::MarkDirty() {
        IsDirty = true;
        if (auto tab = DockTab.lock()) {
            tab->setDirty(true);
        }
    }

    void AnimGraphEditorPanel::SaveAnimGraph(std::shared_ptr<State> state) {
        if (state->CurrentFilePath.empty() || !state->AnimGraph) return;

        nlohmann::json rootJ;
        GraphSerialization::SerializeGraph(rootJ, state->AnimGraph.get());

        std::ofstream file(state->CurrentFilePath);
        if (file.is_open()) {
            file << rootJ.dump(4);
            state->IsDirty = false;
            if (auto tab = state->DockTab.lock()) {
                tab->setDirty(false);
            }
            ENG_CORE_INFO("AnimGraph Editor: Saved anim graph file: {}", state->CurrentFilePath);
        } else {
            ENG_CORE_ERROR("AnimGraph Editor: Failed to save anim graph file!");
        }
    }

    Ref<Engivix::UI::SWidget> AnimGraphEditorPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;

        auto propertiesContainer = SNew(SBox);

        auto rebuildPropertiesPanel = [state, propertiesContainer, editor](Ref<GraphNode> selectedNode) mutable {
            if (!selectedNode) {
                propertiesContainer->setContent(SNew(STextBlock).text("Select an animation node to inspect properties").color(editor::EditorColors::TextDisabled));
                return;
            }

            auto container = SNew(SVerticalBox).spacing(10);

            // ================================================================
            // 1. 3D Character Animation State Node
            // ================================================================
            if (auto state3D = selectedNode.As<Anim3DStateNode>()) {
                *container << SNew(STextBlock).text("3D ANIMATION STATE PROPERTIES").bold().color(editor::EditorColors::PrimaryBlue);

                // State Name
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("State Name:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(state3D->title).onTextChanged([state3D, state](const std::string& text) {
                        state3D->title = text;
                        if (auto panel = state->GraphPanel.lock()) panel->syncNodeWidgets();
                    })]);

                // Animation Clip Path
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Clip Path:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(state3D->animationClipPath).placeholder("e.g. assets/animations/Idle.fbx").onTextChanged([state3D](const std::string& text) {
                        state3D->animationClipPath = text;
                    })]);

                // Looping Checkbox
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Looping:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().autoWidth().vCenter()[SNew(SCheckbox).isChecked(state3D->isLooping).onChanged([state3D](bool checked) {
                        state3D->isLooping = checked;
                    })]);

                // Playback Speed
                auto speedField = SNew(SNumberField).value(state3D->playbackSpeed);
                speedField->type(SNumberField::EType::Float).heightOverride(24.0f);
                speedField->onValueChanged([state3D](float val) { state3D->playbackSpeed = val; });
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Speed:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[speedField]);
            }
            // ================================================================
            // 2. 1D Locomotion BlendSpace Node
            // ================================================================
            else if (auto bsNode = selectedNode.As<Anim3DBlendSpaceNode>()) {
                *container << SNew(STextBlock).text("1D LOCOMOTION BLENDSPACE").bold().color(glm::vec4(0.2f, 0.85f, 0.45f, 1.0f));

                // BlendSpace Name
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Name:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(bsNode->title).onTextChanged([bsNode, state](const std::string& text) {
                        bsNode->title = text;
                        if (auto panel = state->GraphPanel.lock()) panel->syncNodeWidgets();
                    })]);

                // Parameter Name (e.g. Speed)
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Parameter:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(bsNode->parameterName).placeholder("Speed").onTextChanged([bsNode](const std::string& text) {
                        bsNode->parameterName = text;
                    })]);

                // Min Value
                auto minField = SNew(SNumberField).value(bsNode->minValue);
                minField->type(SNumberField::EType::Float).heightOverride(24.0f);
                minField->onValueChanged([bsNode](float val) { bsNode->minValue = val; });
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Min Value:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[minField]);

                // Max Value
                auto maxField = SNew(SNumberField).value(bsNode->maxValue);
                maxField->type(SNumberField::EType::Float).heightOverride(24.0f);
                maxField->onValueChanged([bsNode](float val) { bsNode->maxValue = val; });
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Max Value:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[maxField]);

                // Clip A (Min - e.g. Walk.fbx)
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Clip A (Min):").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(bsNode->clipAPath).placeholder("e.g. assets/animations/Walk.fbx").onTextChanged([bsNode](const std::string& text) {
                        bsNode->clipAPath = text;
                    })]);

                // Clip B (Max - e.g. Run.fbx)
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Clip B (Max):").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(bsNode->clipBPath).placeholder("e.g. assets/animations/Run.fbx").onTextChanged([bsNode](const std::string& text) {
                        bsNode->clipBPath = text;
                    })]);
            }
            // ================================================================
            // 3. TPS Aim Offset Node
            // ================================================================
            else if (auto aoNode = selectedNode.As<Anim3DAimOffsetNode>()) {
                *container << SNew(STextBlock).text("TPS AIM OFFSET PROPERTIES").bold().color(glm::vec4(0.95f, 0.70f, 0.15f, 1.0f));

                // Aim Pitch Param
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Pitch Param:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(aoNode->pitchParam).placeholder("AimPitch").onTextChanged([aoNode](const std::string& text) {
                        aoNode->pitchParam = text;
                    })]);

                // Aim Yaw Param
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Yaw Param:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(aoNode->yawParam).placeholder("AimYaw").onTextChanged([aoNode](const std::string& text) {
                        aoNode->yawParam = text;
                    })]);

                // Spine Bone Name
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Spine Bone:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(aoNode->spineBoneName).placeholder("Spine").onTextChanged([aoNode](const std::string& text) {
                        aoNode->spineBoneName = text;
                    })]);
            }
            // ================================================================
            // 3.5. Jump / Fall / Land State Machine Node
            // ================================================================
            else if (auto jsmNode = selectedNode.As<Anim3DJumpStateMachineNode>()) {
                *container << SNew(STextBlock).text("JUMP / FALL / LAND STATE MACHINE").bold().color(glm::vec4(0.90f, 0.35f, 0.75f, 1.0f));

                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Name:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(jsmNode->title).onTextChanged([jsmNode, state](const std::string& text) {
                        jsmNode->title = text;
                        if (auto panel = state->GraphPanel.lock()) panel->syncNodeWidgets();
                    })]);

                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Jump_Start Clip:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(jsmNode->jumpStartClipPath).placeholder("assets/animations/Jump_Start.fbx").onTextChanged([jsmNode](const std::string& text) {
                        jsmNode->jumpStartClipPath = text;
                    })]);

                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("In_Air_Loop Clip:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(jsmNode->inAirClipPath).placeholder("assets/animations/In_Air_Loop.fbx").onTextChanged([jsmNode](const std::string& text) {
                        jsmNode->inAirClipPath = text;
                    })]);

                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Land_Recovery Clip:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(jsmNode->landRecoveryClipPath).placeholder("assets/animations/Land_Recovery.fbx").onTextChanged([jsmNode](const std::string& text) {
                        jsmNode->landRecoveryClipPath = text;
                    })]);

                auto addFloatRow = [&](const std::string& label, float initialVal, std::function<void(float)> onChange) {
                    auto field = SNew(SNumberField).value(initialVal);
                    field->type(SNumberField::EType::Float).heightOverride(24.0f);
                    field->onValueChanged(std::move(onChange));
                    *container << (SNew(SHorizontalBox)
                        + hSlot().basis(120)[SNew(STextBlock).text(label).color(editor::EditorColors::TextPrimary)]
                        + hSlot().fill()[field]);
                };

                addFloatRow("JumpStart Dur (s):", jsmNode->jumpStartDuration, [jsmNode](float v) { jsmNode->jumpStartDuration = v; });
                addFloatRow("LandRecov Dur (s):", jsmNode->landRecoveryDuration, [jsmNode](float v) { jsmNode->landRecoveryDuration = v; });
                addFloatRow("Land Cancel Spd:", jsmNode->landCancelSpeedThreshold, [jsmNode](float v) { jsmNode->landCancelSpeedThreshold = v; });
                addFloatRow("Jump Blend (s):", jsmNode->jumpStartBlendTime, [jsmNode](float v) { jsmNode->jumpStartBlendTime = v; });
                addFloatRow("InAir Blend (s):", jsmNode->inAirBlendTime, [jsmNode](float v) { jsmNode->inAirBlendTime = v; });
                addFloatRow("Land Blend (s):", jsmNode->landRecoveryBlendTime, [jsmNode](float v) { jsmNode->landRecoveryBlendTime = v; });
            }
            // ================================================================
            // 4. Output Pose Node
            // ================================================================
            else if (selectedNode.As<Anim3DOutputPoseNode>()) {
                *container << SNew(STextBlock).text("FINAL OUTPUT POSE").bold().color(glm::vec4(0.95f, 0.25f, 0.30f, 1.0f));
                *container << SNew(STextBlock).text("Root destination pose. Connect the output of your Locomotion State Machine, BlendSpace, or Aim Offset into this node to evaluate and drive character bone matrices.").color(editor::EditorColors::TextSecondary);
            }
            // ================================================================
            // 5. Legacy 2D UI Animation Spring Node
            // ================================================================
            else if (auto animNode = selectedNode.As<AnimStateNode>()) {
                *container << SNew(STextBlock).text("UI SPRING-DAMPER PROPERTIES").bold().color(editor::EditorColors::TextSecondary);

                // Node Title
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("State Name:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[SNew(SEditableText).text(selectedNode->title).onTextChanged([selectedNode, state](const std::string& text) {
                        selectedNode->title = text;
                        if (auto panel = state->GraphPanel.lock()) panel->syncNodeWidgets();
                    })]);

                // Stiffness
                auto stiffnessField = SNew(SNumberField).value(animNode->stiffness);
                stiffnessField->type(SNumberField::EType::Float).heightOverride(24.0f);
                stiffnessField->onValueChanged([animNode](float val) { animNode->stiffness = val; });
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Stiffness:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[stiffnessField]);

                // Damping
                auto dampingField = SNew(SNumberField).value(animNode->damping);
                dampingField->type(SNumberField::EType::Float).heightOverride(24.0f);
                dampingField->onValueChanged([animNode](float val) { animNode->damping = val; });
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Damping:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[dampingField]);

                // Target Opacity
                auto opacityField = SNew(SNumberField).value(animNode->targetOpacity);
                opacityField->type(SNumberField::EType::Float).heightOverride(24.0f);
                opacityField->onValueChanged([animNode](float val) { animNode->targetOpacity = val; });
                *container << (SNew(SHorizontalBox)
                    + hSlot().basis(120)[SNew(STextBlock).text("Target Opacity:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[opacityField]);
            }

            propertiesContainer->setContent(container);
        };

        auto graphPanel = SNew(SGraphPanel);
        graphPanel->showGrid(true);
        graphPanel->watermarkText("3D ANIM GRAPH");
        graphPanel->watermarkColor(glm::vec4(0.2f, 0.6f, 1.0f, 0.08f));
        graphPanel->setSimulating(true);

        auto pGraphPanel = graphPanel;
        state->GraphPanel = graphPanel;

        pGraphPanel->setGraph(state->AnimGraph);

        // Load visual state machine representation immediately
        state->StateMachine.LoadFromGraph(state->AnimGraph);
        state->StateMachine3D.LoadFromGraph(state->AnimGraph);

        pGraphPanel->onSelectionChanged([pGraphPanel, rebuildPropertiesPanel, state](const std::vector<Ref<SGraphNode>>& selected) mutable {
            if (!selected.empty() && selected[0]) {
                rebuildPropertiesPanel(selected[0]->getNode());
                
                state->StateMachine.LoadFromGraph(state->AnimGraph);
                state->StateMachine.SetState(selected[0]->getNode()->title);
                state->StateMachine3D.LoadFromGraph(state->AnimGraph);
                state->StateMachine3D.SetState(selected[0]->getNode()->title);
            } else {
                rebuildPropertiesPanel(nullptr);
            }
        });

        pGraphPanel->onTick([state, pGraphPanel](float deltaTime) mutable {
            state->StateMachine.LoadFromGraph(state->AnimGraph);
            state->StateMachine.Tick(deltaTime);

            auto activeNodeName = state->StateMachine3D.GetCurrentStateName();
            if (activeNodeName.empty()) activeNodeName = state->StateMachine.GetCurrentStateName();
            for (const auto& node : state->AnimGraph->getNodes()) {
                if (node->title == activeNodeName) {
                    pGraphPanel->setActiveDebugNode(node->id);
                    break;
                }
            }
        });

        pGraphPanel->onContextMenu([pGraphPanel, state](const glm::vec2& graphPos) mutable {
            std::vector<FGraphAction> actions = {
                { "Anim3DState", "3D Animation", "Anim3DState", "Add 3D Animation State", "3D State", "Adds a 3D character animation clip state (Idle, Walk, Run, Jump, Shoot)", nullptr },
                { "Anim3DBlendSpace", "3D Animation", "Anim3DBlendSpace", "Add 1D Locomotion BlendSpace", "1D Blend", "Adds a 1D BlendSpace node to blend between Walk and Run based on Speed", nullptr },
                { "Anim3DBlendSpace2D", "3D Animation", "Anim3DBlendSpace2D", "Add 2D Locomotion BlendSpace", "2D Blend", "Adds a 2D BlendSpace node for Directional Strafing & Speed", nullptr },
                { "Anim3DJumpStateMachine", "3D Animation", "Anim3DJumpStateMachine", "Add Jump / Fall / Land State Machine", "Jump Cycle", "Adds a Jump_Start -> In_Air_Loop -> Land_Recovery state machine", nullptr },
                { "Anim3DAimOffset", "3D Animation", "Anim3DAimOffset", "Add TPS Aim Offset", "TPS Aim", "Adds an Aim Offset node to adjust upper-body aiming pitch and yaw", nullptr },
                { "Anim3DOutputPose", "3D Animation", "Anim3DOutputPose", "Add Final Output Pose", "Final Pose", "Adds the final root pose output destination", nullptr },
                { "AnimState", "UI Animation (Legacy)", "AnimState", "Add UI Spring State", "UI Spring", "Adds a 2D spring-damper UI state node", nullptr }
            };

            auto actionMenu = SNew(SGraphActionMenu);
            actionMenu->setActions(actions, [pGraphPanel, state, graphPos](const FGraphAction& action) mutable {
                auto nodeIndex = state->AnimGraph->getNodes().size() + 1;
                Ref<GraphNode> node = nullptr;

                if (action.id == "Anim3DState") {
                    node = CreateRef<Anim3DStateNode>("anim3d_state_" + std::to_string(nodeIndex), "State_" + std::to_string(nodeIndex));
                } else if (action.id == "Anim3DBlendSpace") {
                    node = CreateRef<Anim3DBlendSpaceNode>("blendspace_" + std::to_string(nodeIndex), "Locomotion_1D");
                } else if (action.id == "Anim3DBlendSpace2D") {
                    node = CreateRef<Anim3DBlendSpace2DNode>("blendspace2d_" + std::to_string(nodeIndex), "Locomotion_2D");
                } else if (action.id == "Anim3DJumpStateMachine") {
                    node = CreateRef<Anim3DJumpStateMachineNode>("jump_sm_" + std::to_string(nodeIndex), "Jump_Fall_Land");
                } else if (action.id == "Anim3DAimOffset") {
                    node = CreateRef<Anim3DAimOffsetNode>("aimoffset_" + std::to_string(nodeIndex), "Aim_Offset");
                } else if (action.id == "Anim3DOutputPose") {
                    node = CreateRef<Anim3DOutputPoseNode>("output_pose_" + std::to_string(nodeIndex), "Output Pose");
                } else {
                    node = CreateRef<AnimStateNode>("anim_node_" + std::to_string(nodeIndex), "UI State");
                }

                if (node) {
                    node->position = graphPos;
                    state->AnimGraph->addNode(node);
                    pGraphPanel->syncNodeWidgets();
                }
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

        // Initialize properties panel to empty state
        rebuildPropertiesPanel(nullptr);

        auto toolbar = SNew(SHorizontalBox).spacing(10)
            + hSlot().autoWidth()[
                SNew(SButton).text("Save Anim Graph").onClicked([state]() {
                    SaveAnimGraph(state);
                })
            ]
            + hSlot().fill().vCenter()[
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

    void AnimGraphEditorPanel::ShowInTab(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) { ENG_CORE_ERROR("ShowInTab: MainDockNode is null"); return; }

        std::string fileName = std::filesystem::path(state->CurrentFilePath).filename().string();
        std::string tabTitle = "AnimGraph: " + fileName;
        std::string tabId = "Anim_" + state->CurrentFilePath;

        if (auto existing = mainNode->findTabById(tabId)) {
            mainNode->setActiveTab(existing);
            return;
        }

        auto content = Build(state, editor);
        auto tab = SNew(SDockTab).tabId(tabId).title(tabTitle).icon("activity").content(content).majorTab(true).widget;
        tab->setDirty(state->IsDirty);
        state->DockTab = tab;
        tab->onClosed([filePath = state->CurrentFilePath](Ref<Engivix::UI::SDockTab>) {
            AnimGraphEditorPanel::CloseAsset(filePath);
        });
        if (state->AnimGraph) {
            state->AnimGraph->setOnStructureChanged([state]() {
                state->MarkDirty();
            });
        }
        mainNode->addTab(tab, true);
    }

    void AnimGraphEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
        std::string absolutePath = std::filesystem::absolute(filePath).string();

        auto it = s_ActiveEditors.find(absolutePath);
        if (it != s_ActiveEditors.end()) {
            ShowInTab(it->second, editor);
            return;
        }

        auto state = std::make_shared<State>();
        state->CurrentFilePath = absolutePath;
        state->Editor = editor;
        state->AnimGraph = CreateRef<Engivix::UI::Graph>();

        if (std::filesystem::exists(filePath)) {
            try {
                std::ifstream file(filePath);
                if (file.is_open()) {
                    nlohmann::json j;
                    file >> j;
                    auto nodeFactory = [](const std::string& type) -> Ref<Engivix::UI::GraphNode> {
                        if (type == "Anim3DStateNode") return CreateRef<Engivix::UI::Anim3DStateNode>("", "");
                        if (type == "Anim3DBlendSpaceNode") return CreateRef<Engivix::UI::Anim3DBlendSpaceNode>("", "");
                        if (type == "Anim3DBlendSpace2DNode") return CreateRef<Engivix::UI::Anim3DBlendSpace2DNode>("", "");
                        if (type == "Anim3DJumpStateMachineNode") return CreateRef<Engivix::UI::Anim3DJumpStateMachineNode>("", "");
                        if (type == "Anim3DAimOffsetNode") return CreateRef<Engivix::UI::Anim3DAimOffsetNode>("", "");
                        if (type == "Anim3DOutputPoseNode") return CreateRef<Engivix::UI::Anim3DOutputPoseNode>("", "");
                        if (type == "AnimStateNode") return CreateRef<Engivix::UI::AnimStateNode>("", "");
                        return nullptr;
                    };
                    GraphSerialization::DeserializeGraph(j, state->AnimGraph.get(), nodeFactory);
                }
            } catch (...) {
                ENG_CORE_ERROR("AnimGraph Editor: Failed to load anim graph file!");
            }
        }

        // Auto-template for new/empty 3D AnimGraph assets
        if (state->AnimGraph->getNodes().empty()) {
            auto idleNode = CreateRef<Engivix::UI::Anim3DStateNode>("anim_idle", "Idle");
            idleNode->position = { 80.0f, 220.0f };
            idleNode->animationClipPath = "assets/animations/Idle.fbx";
            idleNode->isLooping = true;
            idleNode->playbackSpeed = 1.0f;
            state->AnimGraph->addNode(idleNode);

            auto locomotionNode = CreateRef<Engivix::UI::Anim3DBlendSpaceNode>("anim_loco", "Locomotion_1D");
            locomotionNode->position = { 380.0f, 220.0f };
            locomotionNode->parameterName = "Speed";
            locomotionNode->minValue = 0.0f;
            locomotionNode->maxValue = 500.0f;
            locomotionNode->clipAPath = "assets/animations/Walk.fbx";
            locomotionNode->clipBPath = "assets/animations/Run.fbx";
            state->AnimGraph->addNode(locomotionNode);

            auto jumpSMNode = CreateRef<Engivix::UI::Anim3DJumpStateMachineNode>("anim_jump_sm", "Jump_Fall_Land");
            jumpSMNode->position = { 700.0f, 220.0f };
            jumpSMNode->jumpStartClipPath = "assets/animations/Jump_Start.fbx";
            jumpSMNode->inAirClipPath = "assets/animations/In_Air_Loop.fbx";
            jumpSMNode->landRecoveryClipPath = "assets/animations/Land_Recovery.fbx";
            jumpSMNode->jumpStartDuration = 0.25f;
            jumpSMNode->landRecoveryDuration = 0.22f;
            jumpSMNode->landCancelSpeedThreshold = 1.5f;
            state->AnimGraph->addNode(jumpSMNode);

            auto aimNode = CreateRef<Engivix::UI::Anim3DAimOffsetNode>("anim_aim", "AimOffset_TPS");
            aimNode->position = { 1040.0f, 220.0f };
            aimNode->pitchParam = "AimPitch";
            aimNode->yawParam = "AimYaw";
            aimNode->spineBoneName = "Spine";
            state->AnimGraph->addNode(aimNode);

            auto outputPose = CreateRef<Engivix::UI::Anim3DOutputPoseNode>("anim_out", "Output Pose");
            outputPose->position = { 1360.0f, 220.0f };
            state->AnimGraph->addNode(outputPose);

            // Connect Locomotion -> Jump/Fall/Land State Machine -> Aim Offset -> Output Pose
            Engivix::UI::GraphPin* locoOut = locomotionNode->findOutputPin("Out Pose");
            Engivix::UI::GraphPin* jumpLocoIn = jumpSMNode->findInputPin("Locomotion Pose");
            Engivix::UI::GraphPin* jumpOut = jumpSMNode->findOutputPin("Out Pose");
            Engivix::UI::GraphPin* aimBaseIn = aimNode->findInputPin("Base Pose");
            Engivix::UI::GraphPin* aimOut = aimNode->findOutputPin("Out Pose");
            Engivix::UI::GraphPin* resultIn = outputPose->findInputPin("Result Pose");

            if (locoOut && jumpLocoIn) state->AnimGraph->addLink(locoOut, jumpLocoIn);
            if (jumpOut && aimBaseIn) state->AnimGraph->addLink(jumpOut, aimBaseIn);
            if (aimOut && resultIn) state->AnimGraph->addLink(aimOut, resultIn);
        }

        if (auto pGraphPanel = state->GraphPanel.lock()) {
            pGraphPanel->setGraph(state->AnimGraph);
        }

        s_ActiveEditors[absolutePath] = state;
        ShowInTab(state, editor);
    }

    void AnimGraphEditorPanel::CloseAsset(const std::string& filePath) {
        std::string absolutePath = std::filesystem::absolute(filePath).string();
        auto it = s_ActiveEditors.find(absolutePath);
        if (it == s_ActiveEditors.end()) {
            it = s_ActiveEditors.find(filePath);
        }
        if (it != s_ActiveEditors.end()) {
            if (auto& state = it->second) {
                state->Editor = nullptr;
                state->AnimGraph = nullptr;
            }
            s_ActiveEditors.erase(it);
            ENG_CORE_INFO("[AnimGraphEditorPanel] Closed editor and released state for: {}", filePath);
        }
    }

    void AnimGraphEditorPanel::ClearActiveEditors() {
        for (auto& [path, state] : s_ActiveEditors) {
            if (state) {
                state->Editor = nullptr;
                state->AnimGraph = nullptr;
            }
        }
        s_ActiveEditors.clear();
        ENG_CORE_INFO("[AnimGraphEditorPanel] Cleared all active editors");
    }

} // namespace Engivix
