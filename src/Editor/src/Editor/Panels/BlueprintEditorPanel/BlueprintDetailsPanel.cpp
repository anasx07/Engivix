// Force Recompile BlueprintDetailsPanel.cpp
#include "BlueprintEditorPanel.h"
#include <algorithm>
#include <filesystem>
#include "Editor/NativeDialogs.h"
#include "Engivix/Core/CommandHistory.h"
#include "BlueprintPinCommands.h"
#include "Editor/UI/Widgets/SAudioAssetPathPicker.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"

#include "SBlueprintPreview.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"

namespace Engivix {

static BlueprintAsset::BlueprintComponentNode* FindComponentById(const std::shared_ptr<BlueprintEditorPanel::State>& state, uint64_t compId) {
    if (!state || !state->CurrentBlueprint) return nullptr;
    for (auto& c : state->CurrentBlueprint->Components) {
        if ((uint64_t)c.Id == compId) return &c;
    }
    return nullptr;
}

static BlueprintVariable* FindVariableById(const std::shared_ptr<BlueprintEditorPanel::State>& state, UUID varId) {
    if (!state || !state->CurrentBlueprint) return nullptr;
    for (auto& v : state->CurrentBlueprint->Variables) {
        if (v.Id == varId) return &v;
    }
    return nullptr;
}

static BlueprintFunction* FindFunctionByName(const std::shared_ptr<BlueprintEditorPanel::State>& state, const std::string& funcName) {
    if (!state || !state->CurrentBlueprint) return nullptr;
    for (auto& f : state->CurrentBlueprint->Functions) {
        if (f.Name == funcName) return &f;
    }
    return nullptr;
}

static BlueprintVariable* FindLocalVariableById(const std::shared_ptr<BlueprintEditorPanel::State>& state, const std::string& funcName, UUID varId) {
    auto func = FindFunctionByName(state, funcName);
    if (!func) return nullptr;
    for (auto& v : func->LocalVariables) {
        if (v.Id == varId) return &v;
    }
    return nullptr;
}

static bool IsAudioPathNode(const Engivix::UI::GraphNode& node) {
    return node.nodeType == "audio_play_2d" || node.nodeType == "audio_play_at" ||
        node.nodeType == "audio_play_music" || node.nodeType == "audio_crossfade_music";
}

class ChangeComponentPropertyCommand : public Engivix::ICommand {
public:
    enum class PropType { Name, AssetPath, MaterialPath, PosX, PosY, PosZ, RotX, RotY, RotZ, ScaleX, ScaleY, ScaleZ };
    ChangeComponentPropertyCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId, PropType type, const std::string& oldVal, const std::string& newVal)
        : m_state(state), m_compId(compId), m_type(type), m_oldStr(oldVal), m_newStr(newVal) {}
    ChangeComponentPropertyCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId, PropType type, float oldVal, float newVal)
        : m_state(state), m_compId(compId), m_type(type), m_oldFloat(oldVal), m_newFloat(newVal) {}
        
    void Execute() override { Apply(true); }
    void Undo() override { Apply(false); }
    std::string GetDescription() const override { return "Change Component Property"; }
    
private:
    void Apply(bool isRedo) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (auto& c : state->CurrentBlueprint->Components) {
            if ((uint64_t)c.Id == m_compId) {
                if (m_type == PropType::Name) c.Name = isRedo ? m_newStr : m_oldStr;
                else if (m_type == PropType::AssetPath) c.AssetPath = isRedo ? m_newStr : m_oldStr;
                else if (m_type == PropType::MaterialPath) c.MaterialPath = isRedo ? m_newStr : m_oldStr;
                else {
                    float val = isRedo ? m_newFloat : m_oldFloat;
                    switch (m_type) {
                        case PropType::PosX: c.Position.x = val; break;
                        case PropType::PosY: c.Position.y = val; break;
                        case PropType::PosZ: c.Position.z = val; break;
                        case PropType::RotX: c.Rotation.x = val; break;
                        case PropType::RotY: c.Rotation.y = val; break;
                        case PropType::RotZ: c.Rotation.z = val; break;
                        case PropType::ScaleX: c.Scale.x = val; break;
                        case PropType::ScaleY: c.Scale.y = val; break;
                        case PropType::ScaleZ: c.Scale.z = val; break;
                        default: break;
                    }
                }
                break;
            }
        }
        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        if (m_type == PropType::Name && state->ComponentsContainer) {
            state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        }
    }
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    uint64_t m_compId;
    PropType m_type;
    std::string m_oldStr, m_newStr;
    float m_oldFloat = 0, m_newFloat = 0;
};

class ChangeComponentTransformFullCommand : public Engivix::ICommand {
public:
    enum class TransformType { Location, Rotation, Scale };
    ChangeComponentTransformFullCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId,
                                        TransformType type, const glm::vec3& oldVal, const glm::vec3& newVal)
        : m_state(state), m_compId(compId), m_type(type), m_oldVal(oldVal), m_newVal(newVal) {}

    void Execute() override { Apply(m_newVal); }
    void Undo() override { Apply(m_oldVal); }
    std::string GetDescription() const override { return "Transform Blueprint Component"; }

private:
    void Apply(const glm::vec3& val) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (auto& c : state->CurrentBlueprint->Components) {
            if ((uint64_t)c.Id == m_compId) {
                if (m_type == TransformType::Location) c.Position = val;
                else if (m_type == TransformType::Rotation) c.Rotation = val;
                else if (m_type == TransformType::Scale) c.Scale = val;
                break;
            }
        }
        if (state->PropertiesContainer) {
            state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        }
        if (state->PreviewWidget) {
            state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    uint64_t m_compId;
    TransformType m_type;
    glm::vec3 m_oldVal, m_newVal;
};

static glm::vec3* GetTransformVec(BlueprintAsset::BlueprintComponentNode* comp, ChangeComponentTransformFullCommand::TransformType tType) {
    if (!comp) return nullptr;
    switch (tType) {
        case ChangeComponentTransformFullCommand::TransformType::Location: return &comp->Position;
        case ChangeComponentTransformFullCommand::TransformType::Rotation: return &comp->Rotation;
        case ChangeComponentTransformFullCommand::TransformType::Scale: return &comp->Scale;
        default: return nullptr;
    }
}


// ============================================================================
// Node Properties Sidebar
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildNodePropertiesPanel(const std::shared_ptr<BlueprintEditorPanel::State>& state, Ref<Engivix::UI::GraphNode> node) {
    using namespace Engivix::UI;
    if (!state || !state->CurrentBlueprint) return SNew(SBox);
    if (!node) {
        state->SelectedComponentName = "__SELF__";
        return BlueprintEditorPanel::BuildDetailsPanel(state);
    }

    auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
    {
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
            if (pin->name == "SoundPath" && IsAudioPathNode(*node)) {
                std::weak_ptr<BlueprintEditorPanel::State> weakState = state;
                auto picker = CreateRef<SAudioAssetPathPicker>();
                picker->editor(state->Editor).path(pin->defaultValue);
                WeakRef<SAudioAssetPathPicker> weakPicker(picker);
                picker->onPathChanged([weakState, weakPicker, pin](const std::string& value) {
                        if (value == pin->defaultValue) return;
                        const std::string oldValue = pin->defaultValue;
                        auto onChanged = [weakState, weakPicker, pin]() {
                            if (auto currentPicker = weakPicker.lock()) currentPicker->path(pin->defaultValue);
                            if (auto current = weakState.lock()) {
                                current->MarkDirty();
                                if (auto graphPanel = current->GraphPanel.lock()) {
                                    if (auto graph = graphPanel->getGraph()) graph->notifyStructureChanged();
                                }
                            }
                        };
                        auto command = std::make_shared<ChangePinDefaultValueCommand>(pin, oldValue, value, std::move(onChanged));
                        Engivix::CommandHistory::ExecuteCommand(command);
                    });
                picker->hFill();
                picker->heightOverride(25.0f);
                *row << hSlot().fill().vCenter()[picker];
            } else if (pin->type == Engivix::UI::PinType::Float || pin->type == Engivix::UI::PinType::String || pin->type == Engivix::UI::PinType::Integer) {
                auto edit = SNew(SEditableText).text(pin->defaultValue)
                    .onTextCommitted([pin](const std::string& val) {
                        if (val != pin->defaultValue) {
                            auto cmd = std::make_shared<ChangePinDefaultValueCommand>(pin, pin->defaultValue, val);
                            Engivix::CommandHistory::ExecuteCommand(cmd);
                        }
                    });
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

        if (state->FiberContext && state->DebugIR) {
            auto separator = Engivix::UI::Border()
                .color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f))
                .p(1)
                [SNew(SSpacer).height(2)];
            separator.widget->heightOverride(2.0f);

            auto liveTitle = SNew(STextBlock)
                .text("LIVE PIN VALUES")
                .bold()
                .fontSize(11)
                .color(glm::vec4(0.08f, 0.90f, 0.08f, 1.00f)); // Premium neon-green

            auto liveBox = SNew(SVerticalBox).spacing(6).padding(8, 4);
            *liveBox << vSlot().autoHeight()[liveTitle];

            for (auto& pin : node->inputPins) {
                std::string valStr = "N/A";
                const IRNode* irNode = nullptr;
                for (const auto& candidate : state->DebugIR->Nodes) {
                    if (candidate.OriginalNodeId == node->id) {
                        irNode = &candidate;
                        break;
                    }
                }
                if (irNode) {
                    BPVariant val = BlueprintFiberVM::EvaluateInputPin(*state->FiberContext, *state->DebugIR, irNode, pin->name);
                    valStr = BPVariantToDisplayString(val);
                }

                auto liveRow = SNew(SHorizontalBox).spacing(8);
                *liveRow << hSlot().basis(100).vCenter()[
                    SNew(STextBlock).text(pin->name).fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))];
                *liveRow << hSlot().fill().vCenter()[
                    SNew(STextBlock).text(valStr).fontSize(11).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

                *liveBox << vSlot().autoHeight()[liveRow];
            }

            *container << vSlot().autoHeight()[separator];
            *container << vSlot().autoHeight()[liveBox];
        }
    }

    // DEBUGGER VISUALIZATIONS
    if (state->FiberContext && state->DebugIR) {
        auto separator = Engivix::UI::Border()
            .color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f)).p(1)[SNew(SSpacer).height(2)];
        separator.widget->heightOverride(2.0f);
        *container << vSlot().autoHeight()[separator];

        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("DEBUGGER STATE").bold().fontSize(12).color(glm::vec4(0.95f, 0.45f, 0.15f, 1.0f))
        ];

        // 1. Call Stack
        auto callStackBox = SNew(SVerticalBox).spacing(4).padding(4, 2);
        *callStackBox << vSlot().autoHeight()[SNew(STextBlock).text("Call Stack").bold().fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))];
        const auto& callStack = state->FiberContext->CallStack;
        if (callStack.empty()) {
            *callStackBox << vSlot().autoHeight()[SNew(STextBlock).text("  (Empty)").fontSize(10).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))];
        } else {
            for (size_t i = 0; i < callStack.size(); ++i) {
                const auto& frame = callStack[callStack.size() - 1 - i]; // Show top of stack first
                std::string frameStr = std::to_string(callStack.size() - i - 1) + ": " + (frame.FunctionName.empty() ? "Event Graph" : frame.FunctionName);
                if (const auto* retNode = state->DebugIR->GetNode(frame.ReturnNodeIdx)) {
                    frameStr += " (Return: " + retNode->OriginalNodeId + ")";
                }
                *callStackBox << vSlot().autoHeight()[SNew(STextBlock).text("  " + frameStr).fontSize(10).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))];
            }
        }
        *container << vSlot().autoHeight()[callStackBox];

        // 2. Loop Inspector
        auto loopBox = SNew(SVerticalBox).spacing(4).padding(4, 2);
        *loopBox << vSlot().autoHeight()[SNew(STextBlock).text("Active Loops").bold().fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))];
        const auto& loopStack = state->FiberContext->LoopStack;
        if (loopStack.empty()) {
            *loopBox << vSlot().autoHeight()[SNew(STextBlock).text("  (None)").fontSize(10).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))];
        } else {
            for (size_t i = 0; i < loopStack.size(); ++i) {
                const auto& loop = loopStack[i];
                std::string loopStr = "Loop Depth " + std::to_string(i) + " | Index: " + std::to_string(loop.CurrentIndex);
                if (loop.Kind == IRLoopKind::For) loopStr += " / " + std::to_string(loop.LastIndex);
                else if (loop.Kind == IRLoopKind::ForEach) {
                    size_t curSize = loop.Array ? loop.Array->elements.size() : 0;
                    loopStr += " / " + std::to_string(curSize > 0 ? curSize - 1 : 0);
                }
                *loopBox << vSlot().autoHeight()[SNew(STextBlock).text("  " + loopStr).fontSize(10).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))];
            }
        }
        *container << vSlot().autoHeight()[loopBox];

        // 3. Variable Watch Window
        {
            // A. Member Variables Watch Window (Live PIE Values)
            auto memberVarBox = SNew(SVerticalBox).spacing(4).padding(4, 2);
            *memberVarBox << vSlot().autoHeight()[SNew(STextBlock).text("Live Member Variables").bold().fontSize(11).color(glm::vec4(0.2f, 0.8f, 0.8f, 1.0f))];

            const auto& slotNames = state->DebugIR->VariableSlotNames;
            const auto& slots = state->FiberContext->InstanceVarSlots;
            if (slotNames.empty()) {
                *memberVarBox << vSlot().autoHeight()[SNew(STextBlock).text("  (No active member variables)").fontSize(10).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))];
            } else {
                std::vector<std::pair<std::string, BPVariant>> sortedVars;
                for (size_t idx = 0; idx < slotNames.size() && idx < slots.size(); ++idx) {
                    sortedVars.emplace_back(slotNames[idx], slots[idx]);
                }
                std::sort(sortedVars.begin(), sortedVars.end(),
                    [](const auto& a, const auto& b) { return a.first < b.first; });

                for (const auto& [name, val] : sortedVars) {
                    std::string valStr = BPVariantToDisplayString(val);
                    auto row = SNew(SHorizontalBox).spacing(8);
                    *row << hSlot().basis(120).vCenter()[SNew(STextBlock).text(name).fontSize(10).color(glm::vec4(0.6f, 0.8f, 0.9f, 1.0f))];
                    *row << hSlot().fill().vCenter()[SNew(STextBlock).text(valStr).fontSize(10).bold().color(glm::vec4(1.0f, 0.75f, 0.05f, 1.0f))];
                    *memberVarBox << vSlot().autoHeight()[row];
                }
            }
            *container << vSlot().autoHeight().padding(0, 10, 0, 0)[memberVarBox];

            // B. Node Outputs Watch Window
            auto watchBox = SNew(SVerticalBox).spacing(4).padding(4, 2);
            *watchBox << vSlot().autoHeight()[SNew(STextBlock).text("Node Execution Outputs").bold().fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))];
            const auto& returnVals = state->FiberContext->LastReturnValues;
            if (returnVals.empty()) {
                *watchBox << vSlot().autoHeight()[SNew(STextBlock).text("  (No recorded outputs)").fontSize(10).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))];
            } else {
                std::vector<std::string> keys;
                for (const auto& kv : returnVals) keys.push_back(kv.first);
                std::sort(keys.begin(), keys.end());

                for (const auto& key : keys) {
                    std::string valStr = BPVariantToDisplayString(returnVals.at(key));
                    auto row = SNew(SHorizontalBox).spacing(8);
                    *row << hSlot().basis(120).vCenter()[SNew(STextBlock).text(key).fontSize(10).color(glm::vec4(0.6f, 0.8f, 0.9f, 1.0f))];
                    *row << hSlot().fill().vCenter()[SNew(STextBlock).text(valStr).fontSize(10).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];
                    *watchBox << vSlot().autoHeight()[row];
                }
            }
            *container << vSlot().autoHeight().padding(0, 10, 0, 0)[watchBox];
        }
    }

    return SNew(SScrollBox)[container];
}

// ============================================================================
// Build Details Panel (replaces original properties panel logic)
// ============================================================================
Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildDetailsPanel(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    if (!state || !state->CurrentBlueprint) return SNew(SBox);
    
    state->ActivePositionInput.reset();
    state->ActiveRotationInput.reset();
    state->ActiveScaleInput.reset();
    
    // 0.0 DefaultSceneRoot Details
    if (state->SelectedComponentName == "DefaultSceneRoot" && state->CurrentBlueprint) {
        auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
        
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("DEFAULT SCENE ROOT").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
        ];
        
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("TRANSFORM").bold().fontSize(10).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
        ];

        auto buildVec3Row = [&](const std::string& label, const glm::vec3& vec) {
            auto row = SNew(SHorizontalBox).spacing(8);
            *row << hSlot().basis(80).vCenter()[SNew(STextBlock).text(label).color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            
            auto makeField = [&](float val, const std::string& axis, const glm::vec4& color) {
                auto hBox = SNew(SHorizontalBox).spacing(2);
                *hBox << hSlot().autoWidth().vCenter()[SNew(STextBlock).text(axis).fontSize(10).bold().color(color)];
                auto edit = SNew(SEditableText).text(std::to_string(val));
                edit->hFill();
                *hBox << hSlot().fill().vCenter()[edit];
                return Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(2, 4)
                    .heightOverride(24.0f)[hBox];
            };
            
            *row << hSlot().fill().vCenter()[makeField(vec.x, "X", {0.9f, 0.2f, 0.2f, 1.0f})];
            *row << hSlot().fill().vCenter()[makeField(vec.y, "Y", {0.2f, 0.8f, 0.2f, 1.0f})];
            *row << hSlot().fill().vCenter()[makeField(vec.z, "Z", {0.2f, 0.4f, 0.9f, 1.0f})];
            return row;
        };

        *container << vSlot().autoHeight()[buildVec3Row("Location", glm::vec3(0.0f))];
        *container << vSlot().autoHeight()[buildVec3Row("Rotation", glm::vec3(0.0f))];
        *container << vSlot().autoHeight()[buildVec3Row("Scale", glm::vec3(1.0f))];

        auto mobRow = SNew(SHorizontalBox).spacing(8);
        *mobRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Mobility").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        auto mobCombo = SNew(SComboBox);
        mobCombo->addItem("Static"); mobCombo->addItem("Stationary"); mobCombo->addItem("Movable");
        mobCombo->selectIndex(2);
        mobCombo->heightOverride(24.0f);
        *mobRow << hSlot().fill().vCenter()[mobCombo];
        *container << vSlot().autoHeight()[mobRow];

        auto visRow = SNew(SHorizontalBox).spacing(8);
        *visRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Visible").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        auto visCheck = SNew(SCheckbox).isChecked(true);
        *visRow << hSlot().fill().vCenter()[visCheck];
        *container << vSlot().autoHeight()[visRow];

        return SNew(SScrollBox)[container];
    }

    // 0.1 Self (Class Defaults / Class Settings) Details
    if (state->SelectedComponentName == "__SELF__" && state->CurrentBlueprint) {
        auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
        
        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("CLASS DEFAULTS (" + state->CurrentBlueprint->BlueprintName + ")").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
        ];

        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("CLASS SETTINGS").bold().fontSize(10).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
        ];
        auto parentClassRow = SNew(SHorizontalBox).spacing(8);
        *parentClassRow << hSlot().basis(90).vCenter()[SNew(STextBlock).text("Parent Class").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        *parentClassRow << hSlot().fill().vCenter()[
            Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
            .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
            .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(4, 4).heightOverride(24.0f)
            [SNew(STextBlock).text("Actor (Engivix AActor)").color(glm::vec4(0.3f, 0.8f, 0.9f, 1.0f)).fontSize(11)]
        ];
        *container << vSlot().autoHeight()[parentClassRow];

        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("ACTOR TICK").bold().fontSize(10).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
        ];
        auto tickEnabledRow = SNew(SHorizontalBox).spacing(8);
        *tickEnabledRow << hSlot().basis(90).vCenter()[SNew(STextBlock).text("Start with Tick").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        *tickEnabledRow << hSlot().fill().vCenter()[SNew(SCheckbox).isChecked(true)];
        *container << vSlot().autoHeight()[tickEnabledRow];

        auto tickIntervalRow = SNew(SHorizontalBox).spacing(8);
        *tickIntervalRow << hSlot().basis(90).vCenter()[SNew(STextBlock).text("Tick Interval").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        auto intervalEdit = SNew(SEditableText).text("0.0");
        intervalEdit->hFill();
        *tickIntervalRow << hSlot().fill().vCenter()[
            Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
            .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
            .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(4, 4).heightOverride(24.0f)[intervalEdit]
        ];
        *container << vSlot().autoHeight()[tickIntervalRow];

        *container << vSlot().autoHeight()[
            SNew(STextBlock).text("INPUT").bold().fontSize(10).color(glm::vec4(0.4f, 0.4f, 0.45f, 1.0f))
        ];
        auto inputRow = SNew(SHorizontalBox).spacing(8);
        *inputRow << hSlot().basis(90).vCenter()[SNew(STextBlock).text("Auto Receive Input").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        auto inputCombo = SNew(SComboBox);
        inputCombo->addItem("Disabled"); inputCombo->addItem("Player 0"); inputCombo->addItem("Player 1");
        inputCombo->selectIndex(0);
        inputCombo->heightOverride(24.0f);
        *inputRow << hSlot().fill().vCenter()[inputCombo];
        *container << vSlot().autoHeight()[inputRow];

        auto replRow = SNew(SHorizontalBox).spacing(8);
        *replRow << hSlot().basis(90).vCenter()[SNew(STextBlock).text("Replicates").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
        *replRow << hSlot().fill().vCenter()[SNew(SCheckbox).isChecked(false)];
        *container << vSlot().autoHeight()[replRow];

        return SNew(SScrollBox)[container];
    }
    
    // 0.2 Component Details
    if (!state->SelectedComponentName.empty() && state->CurrentBlueprint) {
        auto compIt = std::find_if(state->CurrentBlueprint->Components.begin(), state->CurrentBlueprint->Components.end(),
            [&](const BlueprintAsset::BlueprintComponentNode& c) { return c.Name == state->SelectedComponentName; });
        if (compIt != state->CurrentBlueprint->Components.end()) {
            auto& comp = *compIt;
            auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
            
            *container << vSlot().autoHeight()[
                SNew(STextBlock).text("COMPONENT DETAILS").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
            ];
            
            std::filesystem::path p(comp.AssetPath);
            std::string displayName = comp.Name;

            // Name Row (Editable)
            auto nameRow = SNew(SHorizontalBox).spacing(8);
            *nameRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Name").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto nameEdit = SNew(SEditableText).text(comp.Name)
                .onTextCommitted([state, compId = (uint64_t)comp.Id, oldName = comp.Name](const std::string& val) {
                    if (!val.empty() && val != oldName) {
                        state->SelectedComponentName = val;
                        auto cmd = std::make_shared<ChangeComponentPropertyCommand>(state, compId, ChangeComponentPropertyCommand::PropType::Name, oldName, val);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    }
                });
            nameEdit->hFill();
            *nameRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[nameEdit]
            ];
            *container << vSlot().autoHeight()[nameRow];

            // Source Path Row (Editable/Browse)
            auto pathRow = SNew(SHorizontalBox).spacing(8);
            *pathRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Source Model").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            
            auto pathEdit = SNew(SEditableText).text(comp.AssetPath)
                .onTextCommitted([state, compId = (uint64_t)comp.Id, oldVal = comp.AssetPath](const std::string& val) {
                    if (!val.empty() && val != oldVal) {
                        auto cmd = std::make_shared<ChangeComponentPropertyCommand>(state, compId, ChangeComponentPropertyCommand::PropType::AssetPath, oldVal, val);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    }
                });
            pathEdit->hFill();
            
            *pathRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[pathEdit]
            ];
            
            // Browse button
            auto browseBtn = SNew(SButton).text("Browse...")
                .color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f))
                .hovered(Set::Color(glm::vec4(0.25f, 0.25f, 0.27f, 1.0f)))
                .padding(FMargin(6, 2))
                .onClicked([state, compId = (uint64_t)comp.Id]() {
                    auto compPtr = FindComponentById(state, compId);
                    if (!compPtr) return;
                    auto files = NativeDialogs::PickFiles();
                    if (!files.empty()) {
                        auto cmd = std::make_shared<ChangeComponentPropertyCommand>(state, compId, ChangeComponentPropertyCommand::PropType::AssetPath, compPtr->AssetPath, files[0]);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    }
                });
            *pathRow << hSlot().autoWidth().vCenter()[browseBtn];
            *container << vSlot().autoHeight()[pathRow];

            // Material Path Row (Editable/Browse)
            auto matRow = SNew(SHorizontalBox).spacing(8);
            *matRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Material").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            
            auto matEdit = SNew(SEditableText).text(comp.MaterialPath)
                .onTextCommitted([state, compId = (uint64_t)comp.Id, oldVal = comp.MaterialPath](const std::string& val) {
                    if (!val.empty() && val != oldVal) {
                        auto cmd = std::make_shared<ChangeComponentPropertyCommand>(state, compId, ChangeComponentPropertyCommand::PropType::MaterialPath, oldVal, val);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    }
                });
            matEdit->hFill();
            
            *matRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[matEdit]
            ];
            
            // Browse button for Material
            auto matBrowseBtn = SNew(SButton).text("Browse...")
                .color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f))
                .hovered(Set::Color(glm::vec4(0.25f, 0.25f, 0.27f, 1.0f)))
                .padding(FMargin(6, 2))
                .onClicked([state, compId = (uint64_t)comp.Id]() {
                    auto compPtr = FindComponentById(state, compId);
                    if (!compPtr) return;
                    auto files = NativeDialogs::PickFiles();
                    if (!files.empty()) {
                        auto cmd = std::make_shared<ChangeComponentPropertyCommand>(state, compId, ChangeComponentPropertyCommand::PropType::MaterialPath, compPtr->MaterialPath, files[0]);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    }
                });
            *matRow << hSlot().autoWidth().vCenter()[matBrowseBtn];
            *container << vSlot().autoHeight()[matRow];

            // TRANSFORM Section Header
            *container << vSlot().autoHeight()[
                SNew(SBorder)
                .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 0.95f))
                .borderColor(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(6, 4)[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        Engivix::UI::Icon("move").iconSize(13).color(editor::EditorColors::TextSecondary)
                    ]
                    + hSlot().fill().vCenter()[
                        SNew(STextBlock).text("TRANSFORM").bold().fontSize(10).color(glm::vec4(0.85f, 0.85f, 0.9f, 1.0f))
                    ]
                ]
            ];

            // Helper for Transform Vector Row with SVectorInput and Reset Button
            auto buildTransformRow = [&](const std::string& label, const glm::vec3& initialVec, ChangeComponentTransformFullCommand::TransformType tType, const glm::vec3& defaultVal) {
                auto row = SNew(SHorizontalBox).spacing(6).vCenter();
                *row << hSlot().basis(75).vCenter()[
                    SNew(STextBlock).text(label).color(editor::EditorColors::TextSecondary).fontSize(11)
                ];

                auto vecInput = SNew(SVectorInput)
                    .components(SVectorInput::EComponents::XYZ)
                    .value(initialVec)
                    .onValueChanged([state, compId = (uint64_t)comp.Id, tType](const glm::vec3& v) {
                        auto compPtr = FindComponentById(state, compId);
                        if (!compPtr) return;
                        auto vecPtr = GetTransformVec(compPtr, tType);
                        if (!vecPtr) return;
                        glm::vec3 oldVal = *vecPtr;
                        *vecPtr = v;
                        if (oldVal != v) {
                            auto cmd = std::make_shared<ChangeComponentTransformFullCommand>(state, compId, tType, oldVal, v);
                            Engivix::CommandHistory::ExecuteCommand(cmd);
                        }
                        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    });

                if (tType == ChangeComponentTransformFullCommand::TransformType::Location) {
                    state->ActivePositionInput = vecInput.widget;
                } else if (tType == ChangeComponentTransformFullCommand::TransformType::Rotation) {
                    state->ActiveRotationInput = vecInput.widget;
                } else if (tType == ChangeComponentTransformFullCommand::TransformType::Scale) {
                    state->ActiveScaleInput = vecInput.widget;
                }

                *row << hSlot().fill().vCenter()[vecInput];

                // Reset to Default Button
                auto resetBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).padding(4, 2);
                resetBtn->setContent(
                    Engivix::UI::Icon("rotate-ccw").iconSize(12).color(editor::EditorColors::TextDisabled)
                );
                resetBtn->tooltip("Reset to default");
                resetBtn->onClicked([state, compId = (uint64_t)comp.Id, tType, defaultVal]() {
                    auto compPtr = FindComponentById(state, compId);
                    if (!compPtr) return;
                    auto vecPtr = GetTransformVec(compPtr, tType);
                    if (!vecPtr) return;
                    if (*vecPtr != defaultVal) {
                        auto cmd = std::make_shared<ChangeComponentTransformFullCommand>(state, compId, tType, *vecPtr, defaultVal);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    }
                });
                *row << hSlot().autoWidth().vCenter()[resetBtn];

                return row;
            };

            *container << vSlot().autoHeight()[buildTransformRow("Location", comp.Position, ChangeComponentTransformFullCommand::TransformType::Location, glm::vec3(0.0f))];
            *container << vSlot().autoHeight()[buildTransformRow("Rotation", comp.Rotation, ChangeComponentTransformFullCommand::TransformType::Rotation, glm::vec3(0.0f))];
            *container << vSlot().autoHeight()[buildTransformRow("Scale", comp.Scale, ChangeComponentTransformFullCommand::TransformType::Scale, glm::vec3(1.0f))];

            // Mobility Row (UE5 style)
            auto mobilityRow = SNew(SHorizontalBox).spacing(4).vCenter();
            *mobilityRow << hSlot().basis(75).vCenter()[
                SNew(STextBlock).text("Mobility").color(editor::EditorColors::TextSecondary).fontSize(11)
            ];
            auto staticBtn = SNew(SButton).text("Static").padding(6, 2).color(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f));
            auto stationBtn = SNew(SButton).text("Stationary").padding(6, 2).color(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f));
            auto movableBtn = SNew(SButton).text("Movable").padding(6, 2).color(glm::vec4(0.14f, 0.42f, 0.72f, 1.0f));
            *mobilityRow << hSlot().fill().vCenter()[staticBtn];
            *mobilityRow << hSlot().fill().vCenter()[stationBtn];
            *mobilityRow << hSlot().fill().vCenter()[movableBtn];
            *container << vSlot().autoHeight()[mobilityRow];

            // RENDERING Section Header
            *container << vSlot().autoHeight()[
                SNew(SBorder)
                .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 0.95f))
                .borderColor(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(6, 4)[
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        Engivix::UI::Icon("eye").iconSize(13).color(editor::EditorColors::TextSecondary)
                    ]
                    + hSlot().fill().vCenter()[
                        SNew(STextBlock).text("RENDERING").bold().fontSize(10).color(glm::vec4(0.85f, 0.85f, 0.9f, 1.0f))
                    ]
                ]
            ];

            auto visibleRow = SNew(SHorizontalBox).spacing(8).vCenter();
            *visibleRow << hSlot().basis(100).vCenter()[SNew(STextBlock).text("Visible").color(editor::EditorColors::TextSecondary).fontSize(11)];
            *visibleRow << hSlot().fill().vCenter()[SNew(SCheckbox).isChecked(true)];
            *container << vSlot().autoHeight()[visibleRow];

            auto shadowRow = SNew(SHorizontalBox).spacing(8).vCenter();
            *shadowRow << hSlot().basis(100).vCenter()[SNew(STextBlock).text("Cast Shadow").color(editor::EditorColors::TextSecondary).fontSize(11)];
            *shadowRow << hSlot().fill().vCenter()[SNew(SCheckbox).isChecked(true)];
            *container << vSlot().autoHeight()[shadowRow];

            // Separator
            *container << vSlot().autoHeight()[
                Border().color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f)).p(1)[SNew(SSpacer).height(2)]
            ];

            // Delete Button
            auto deleteBtn = SNew(SButton).text("Delete Component")
                .color(glm::vec4(0.55f, 0.12f, 0.12f, 1.0f))
                .hovered(Set::Color(glm::vec4(0.65f, 0.15f, 0.15f, 1.0f)))
                .padding(FMargin(8, 4))
                .onClicked([state, compId = (uint64_t)comp.Id]() {
                    if (!state || !state->CurrentBlueprint) return;
                    auto& comps = state->CurrentBlueprint->Components;
                    comps.erase(std::remove_if(comps.begin(), comps.end(), [&](const auto& c) { return (uint64_t)c.Id == compId; }), comps.end());
                    state->SelectedComponentName.clear();
                    if (state->ComponentsContainer) state->ComponentsContainer->setContent(BuildComponentsPanel(state));
                    if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                });
            *container << vSlot().autoHeight()[deleteBtn];
            
            return SNew(SScrollBox)[container];
        }
    }

    // 1. Variable Details
    if (!state->SelectedVariableName.empty() && state->CurrentBlueprint) {
        auto varIt = std::find_if(state->CurrentBlueprint->Variables.begin(), state->CurrentBlueprint->Variables.end(),
            [&](const BlueprintVariable& v) {
                return std::to_string((uint64_t)v.Id) == state->SelectedVariableName || v.Name == state->SelectedVariableName;
            });
        if (varIt != state->CurrentBlueprint->Variables.end()) {
            auto& variable = *varIt;
            auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
            
            *container << vSlot().autoHeight()[
                SNew(STextBlock).text("VARIABLE DETAILS").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
            ];
            
            // Name Row
            auto nameRow = SNew(SHorizontalBox).spacing(8);
            *nameRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Name").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto nameEdit = SNew(SEditableText).text(variable.Name)
                .onTextCommitted([state, varId = variable.Id](const std::string& val) {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    if (!val.empty() && val != varPtr->Name) {
                        std::string oldName = varPtr->Name;
                        ExecuteRenameVariable(state, oldName, val);
                        if (state->SelectedVariableName == oldName) {
                            state->SelectedVariableName = val;
                        }
                        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    }
                });
            nameEdit->hFill();
            *nameRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[nameEdit]
            ];
            *container << vSlot().autoHeight()[nameRow];
            
            // Type Row
            auto typeRow = SNew(SHorizontalBox).spacing(8);
            *typeRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Type").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            
            if (variable.Type == BlueprintVariableType::Component) {
                *typeRow << hSlot().fill().vCenter()[SNew(STextBlock).text("Component (Bound)").color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)).fontSize(11)];
            } else {
                auto typeCombo = SNew(SComboBox);
                typeCombo->heightOverride(24.0f);
                typeCombo->addItem("Float"); typeCombo->addItem("Int"); typeCombo->addItem("Bool"); typeCombo->addItem("String"); typeCombo->addItem("Vector3"); typeCombo->addItem("Actor"); typeCombo->addItem("Asset");
                int typeIdx = 0;
                if (variable.Type == BlueprintVariableType::Float) typeIdx = 0;
                else if (variable.Type == BlueprintVariableType::Int) typeIdx = 1;
                else if (variable.Type == BlueprintVariableType::Bool) typeIdx = 2;
                else if (variable.Type == BlueprintVariableType::String) typeIdx = 3;
                else if (variable.Type == BlueprintVariableType::Vector3) typeIdx = 4;
                else if (variable.Type == BlueprintVariableType::Actor) typeIdx = 5;
                else typeIdx = 6;
                typeCombo->selectIndex(typeIdx);
                typeCombo->onSelectionChanged([state, varId = variable.Id](int, const FComboBoxItem& item) {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    if (item.label == "Float") varPtr->Type = BlueprintVariableType::Float;
                    else if (item.label == "Int") varPtr->Type = BlueprintVariableType::Int;
                    else if (item.label == "Bool") varPtr->Type = BlueprintVariableType::Bool;
                    else if (item.label == "String") varPtr->Type = BlueprintVariableType::String;
                    else if (item.label == "Vector3") varPtr->Type = BlueprintVariableType::Vector3;
                    else if (item.label == "Actor") varPtr->Type = BlueprintVariableType::Actor;
                    else varPtr->Type = BlueprintVariableType::Asset;
                    
                    if (state->VariablesContainer) state->VariablesContainer->setContent(BuildMyBlueprintPanel(state));
                    if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                });
                *typeRow << hSlot().fill().vCenter()[typeCombo];
            }
            *container << vSlot().autoHeight()[typeRow];

            // Instance Editable Row
            auto editableRow = SNew(SHorizontalBox).spacing(8);
            *editableRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Instance Editable").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto editableCheck = SNew(SCheckbox).isChecked(variable.IsInstanceEditable)
                .onChanged([state, varId = variable.Id](bool checked) {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    varPtr->IsInstanceEditable = checked;
                });
            *editableRow << hSlot().fill().vCenter()[editableCheck];
            *container << vSlot().autoHeight()[editableRow];
            
            // Default Value Row
            auto valRow = SNew(SHorizontalBox).spacing(8);
            *valRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Default").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto valEdit = SNew(SEditableText).text(variable.DefaultValue)
                .onTextCommitted([state, varId = variable.Id](const std::string& val) {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    varPtr->DefaultValue = val;
                    if (state->VariablesContainer) state->VariablesContainer->setContent(BuildMyBlueprintPanel(state));
                });
            valEdit->hFill();
            *valRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[valEdit]
            ];
            *container << vSlot().autoHeight()[valRow];

            // Category Row
            auto catRow = SNew(SHorizontalBox).spacing(8);
            *catRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Category").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto catEdit = SNew(SEditableText).text(variable.Category)
                .onTextCommitted([state, varId = variable.Id](const std::string& val) {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    varPtr->Category = val;
                });
            catEdit->hFill();
            *catRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[catEdit]
            ];
            *container << vSlot().autoHeight()[catRow];

            // Tooltip Row
            auto tooltipRow = SNew(SHorizontalBox).spacing(8);
            *tooltipRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Tooltip").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto tooltipEdit = SNew(SEditableText).text(variable.Tooltip)
                .onTextCommitted([state, varId = variable.Id](const std::string& val) {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    varPtr->Tooltip = val;
                });
            tooltipEdit->hFill();
            *tooltipRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[tooltipEdit]
            ];
            *container << vSlot().autoHeight()[tooltipRow];
            
            // Delete Button
            auto deleteBtn = SNew(SButton).text("Delete Variable")
                .color(glm::vec4(0.55f, 0.12f, 0.12f, 1.0f))
                .hovered(Set::Color(glm::vec4(0.65f, 0.15f, 0.15f, 1.0f)))
                .padding(FMargin(8, 4))
                .onClicked([state, varId = variable.Id]() {
                    auto varPtr = FindVariableById(state, varId);
                    if (!varPtr) return;
                    BlueprintVariable varCopy = *varPtr;
                    ExecuteDeleteVariable(state, varCopy);
                    state->SelectedVariableName.clear();
                    if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                });
            *container << vSlot().autoHeight()[deleteBtn];
            
            return SNew(SScrollBox)[container];
        }
    }
    
    // 1.5 Local Variable Details
    if (!state->SelectedLocalVariableName.empty() && state->CurrentBlueprint && !state->SelectedFunctionName.empty()) {
        auto funcIt = std::find_if(state->CurrentBlueprint->Functions.begin(), state->CurrentBlueprint->Functions.end(),
            [&](const BlueprintFunction& f) { return f.Name == state->SelectedFunctionName; });
        if (funcIt != state->CurrentBlueprint->Functions.end()) {
            auto& function = *funcIt;
            auto varIt = std::find_if(function.LocalVariables.begin(), function.LocalVariables.end(),
                [&](const BlueprintVariable& v) {
                    return std::to_string((uint64_t)v.Id) == state->SelectedLocalVariableName || v.Name == state->SelectedLocalVariableName;
                });
            if (varIt != function.LocalVariables.end()) {
                auto& variable = *varIt;
                auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
                
                *container << vSlot().autoHeight()[
                    SNew(STextBlock).text("LOCAL VARIABLE DETAILS").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
                ];
                
                // Name Row
                auto nameRow = SNew(SHorizontalBox).spacing(8);
                *nameRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Name").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
                auto nameEdit = SNew(SEditableText).text(variable.Name)
                    .onTextCommitted([state, funcName = function.Name, varId = variable.Id](const std::string& val) {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        if (!val.empty() && val != varPtr->Name) {
                            std::string oldName = varPtr->Name;
                            ExecuteRenameLocalVariable(state, funcName, oldName, val);
                            if (state->SelectedLocalVariableName == oldName) {
                                state->SelectedLocalVariableName = val;
                            }
                            if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                        }
                    });
                nameEdit->hFill();
                *nameRow << hSlot().fill().vCenter()[
                    Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                    .heightOverride(24.0f)[nameEdit]
                ];
                *container << vSlot().autoHeight()[nameRow];
                
                // Type Row
                auto typeRow = SNew(SHorizontalBox).spacing(8);
                *typeRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Type").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
                
                if (variable.Type == BlueprintVariableType::Component) {
                    *typeRow << hSlot().fill().vCenter()[SNew(STextBlock).text("Component (Bound)").color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)).fontSize(11)];
                } else {
                    auto typeCombo = SNew(SComboBox);
                    typeCombo->heightOverride(24.0f);
                    typeCombo->addItem("Float"); typeCombo->addItem("Int"); typeCombo->addItem("Bool"); typeCombo->addItem("String"); typeCombo->addItem("Vector3"); typeCombo->addItem("Actor"); typeCombo->addItem("Asset");
                    int typeIdx = 0;
                    if (variable.Type == BlueprintVariableType::Float) typeIdx = 0;
                    else if (variable.Type == BlueprintVariableType::Int) typeIdx = 1;
                    else if (variable.Type == BlueprintVariableType::Bool) typeIdx = 2;
                    else if (variable.Type == BlueprintVariableType::String) typeIdx = 3;
                    else if (variable.Type == BlueprintVariableType::Vector3) typeIdx = 4;
                    else if (variable.Type == BlueprintVariableType::Actor) typeIdx = 5;
                    else typeIdx = 6;
                    typeCombo->selectIndex(typeIdx);
                    typeCombo->onSelectionChanged([state, funcName = function.Name, varId = variable.Id](int, const FComboBoxItem& item) {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        if (item.label == "Float") varPtr->Type = BlueprintVariableType::Float;
                        else if (item.label == "Int") varPtr->Type = BlueprintVariableType::Int;
                        else if (item.label == "Bool") varPtr->Type = BlueprintVariableType::Bool;
                        else if (item.label == "String") varPtr->Type = BlueprintVariableType::String;
                        else if (item.label == "Vector3") varPtr->Type = BlueprintVariableType::Vector3;
                        else if (item.label == "Actor") varPtr->Type = BlueprintVariableType::Actor;
                        else varPtr->Type = BlueprintVariableType::Asset;
                        
                        if (state->VariablesContainer) state->VariablesContainer->setContent(BuildMyBlueprintPanel(state));
                        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    });
                    *typeRow << hSlot().fill().vCenter()[typeCombo];
                }
                *container << vSlot().autoHeight()[typeRow];

                // Instance Editable Row (Local variables are generally not instance-editable, but let's keep consistency or omit)
                auto editableRow = SNew(SHorizontalBox).spacing(8);
                *editableRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Instance Editable").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
                auto editableCheck = SNew(SCheckbox).isChecked(variable.IsInstanceEditable)
                    .onChanged([state, funcName = function.Name, varId = variable.Id](bool checked) {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        varPtr->IsInstanceEditable = checked;
                    });
                *editableRow << hSlot().fill().vCenter()[editableCheck];
                *container << vSlot().autoHeight()[editableRow];
                
                // Default Value Row
                auto valRow = SNew(SHorizontalBox).spacing(8);
                *valRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Default").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
                auto valEdit = SNew(SEditableText).text(variable.DefaultValue)
                    .onTextCommitted([state, funcName = function.Name, varId = variable.Id](const std::string& val) {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        varPtr->DefaultValue = val;
                        if (state->VariablesContainer) state->VariablesContainer->setContent(BuildMyBlueprintPanel(state));
                    });
                valEdit->hFill();
                *valRow << hSlot().fill().vCenter()[
                    Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                    .heightOverride(24.0f)[valEdit]
                ];
                *container << vSlot().autoHeight()[valRow];

                // Category Row
                auto catRow = SNew(SHorizontalBox).spacing(8);
                *catRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Category").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
                auto catEdit = SNew(SEditableText).text(variable.Category)
                    .onTextCommitted([state, funcName = function.Name, varId = variable.Id](const std::string& val) {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        varPtr->Category = val;
                    });
                catEdit->hFill();
                *catRow << hSlot().fill().vCenter()[
                    Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                    .heightOverride(24.0f)[catEdit]
                ];
                *container << vSlot().autoHeight()[catRow];

                // Tooltip Row
                auto tooltipRow = SNew(SHorizontalBox).spacing(8);
                *tooltipRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Tooltip").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
                auto tooltipEdit = SNew(SEditableText).text(variable.Tooltip)
                    .onTextCommitted([state, funcName = function.Name, varId = variable.Id](const std::string& val) {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        varPtr->Tooltip = val;
                    });
                tooltipEdit->hFill();
                *tooltipRow << hSlot().fill().vCenter()[
                    Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                    .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                    .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                    .heightOverride(24.0f)[tooltipEdit]
                ];
                *tooltipRow << hSlot().fill().vCenter()[tooltipEdit];
                *container << vSlot().autoHeight()[tooltipRow];
                
                // Delete Button
                auto deleteBtn = SNew(SButton).text("Delete Local Variable")
                    .color(glm::vec4(0.55f, 0.12f, 0.12f, 1.0f))
                    .hovered(Set::Color(glm::vec4(0.65f, 0.15f, 0.15f, 1.0f)))
                    .padding(FMargin(8, 4))
                    .onClicked([state, funcName = function.Name, varId = variable.Id]() {
                        auto varPtr = FindLocalVariableById(state, funcName, varId);
                        if (!varPtr) return;
                        BlueprintVariable varCopy = *varPtr;
                        ExecuteDeleteLocalVariable(state, funcName, varCopy);
                        state->SelectedLocalVariableName.clear();
                        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    });
                *container << vSlot().autoHeight()[deleteBtn];
                
                return SNew(SScrollBox)[container];
            }
        }
    }
    
    // 2. Function Details
    if (!state->SelectedFunctionName.empty() && state->CurrentBlueprint) {
        auto funcIt = std::find_if(state->CurrentBlueprint->Functions.begin(), state->CurrentBlueprint->Functions.end(),
            [&](const BlueprintFunction& f) { return f.Name == state->SelectedFunctionName; });
        if (funcIt != state->CurrentBlueprint->Functions.end()) {
            auto& function = *funcIt;
            auto container = SNew(SVerticalBox).spacing(8).padding(8, 4);
            
            *container << vSlot().autoHeight()[
                SNew(STextBlock).text("FUNCTION DETAILS").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
            ];
            
            // Name Row
            auto nameRow = SNew(SHorizontalBox).spacing(8);
            *nameRow << hSlot().basis(80).vCenter()[SNew(STextBlock).text("Name").color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f)).fontSize(11)];
            auto nameEdit = SNew(SEditableText).text(function.Name)
                .onTextCommitted([state, funcName = function.Name](const std::string& val) {
                    auto funcPtr = FindFunctionByName(state, funcName);
                    if (!funcPtr) return;
                    if (!val.empty() && val != funcPtr->Name) {
                        std::string oldName = funcPtr->Name;
                        BlueprintEditorPanel::ExecuteRenameFunction(state, oldName, val);
                        if (state->SelectedFunctionName == oldName) {
                            state->SelectedFunctionName = val;
                        }
                        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                    }
                });
            nameEdit->hFill();
            *nameRow << hSlot().fill().vCenter()[
                Border().color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
                .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).p(6, 4)
                .heightOverride(24.0f)[nameEdit]
            ];
            *container << vSlot().autoHeight()[nameRow];
            
            // Delete Button
            auto deleteBtn = SNew(SButton).text("Delete Function")
                .color(glm::vec4(0.55f, 0.12f, 0.12f, 1.0f))
                .hovered(Set::Color(glm::vec4(0.65f, 0.15f, 0.15f, 1.0f)))
                .padding(FMargin(8, 4))
                .onClicked([state, funcName = function.Name]() {
                    auto funcPtr = FindFunctionByName(state, funcName);
                    if (!funcPtr) return;
                    BlueprintFunction funcCopy = *funcPtr;
                    BlueprintEditorPanel::ExecuteDeleteFunction(state, funcCopy);
                    state->SelectedFunctionName.clear();
                    if (state->PropertiesContainer) state->PropertiesContainer->setContent(BuildDetailsPanel(state));
                });
            *container << vSlot().autoHeight()[deleteBtn];
            
            return SNew(SScrollBox)[container];
        }
    }
    
    // 3. Fallback: Graph Node Details
    if (!state->CurrentBlueprint) return SNew(SBox);
    Ref<GraphNode> node = state->SelectedNode.lock();
    return BuildNodePropertiesPanel(state, node);
}

}
