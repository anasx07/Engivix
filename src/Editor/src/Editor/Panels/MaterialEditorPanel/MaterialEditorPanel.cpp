#include "MaterialEditorPanel.h"
#include "Engivix/Application.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/KeyCodes.h"

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Renderer3D.h"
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
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuItem.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "Engivix/Core/AssetRegistry.h"

#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphActionMenu.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphClipboard.h"


#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"

#include "Editor/EditorUI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/ContentBrowser/SAssetTile.h"
#include "Editor/UI/Widgets/SThumbnailPreview.h"
#include "SMaterialPreview.h"

#include <filesystem>
#include <functional>
#include <unordered_set>
#include <sstream>

namespace Engivix {

std::unordered_map<std::string, std::shared_ptr<MaterialEditorPanel::State>> MaterialEditorPanel::s_ActiveEditors;

void MaterialEditorPanel::State::MarkDirty() {
    NeedsRecompile = true;
    IsDirty = true;
    if (auto tab = DockTab.lock()) {
        tab->setDirty(true);
    }
}

static void SyncParameterToGraphNode(std::shared_ptr<MaterialEditorPanel::State> state, const std::string& paramName, const std::string& defaultValueStr) {
    if (!state || !state->MaterialGraph) return;
    for (auto& node : state->MaterialGraph->getNodes()) {
        if (!node) continue;
        if (node->title == paramName) {
            if (auto* pin = node->findInputPin("Default")) {
                pin->defaultValue = defaultValueStr;
            } else if (auto* pin = node->findOutputPin("Value")) {
                pin->defaultValue = defaultValueStr;
            }
            node->properties["DefaultValue"] = defaultValueStr;
            break;
        }
    }
}

static void UpdateMaterialOutputPins(std::shared_ptr<MaterialEditorPanel::State> state) {
    if (!state || !state->MaterialGraph || !state->CurrentMaterial) return;

    Engivix::UI::GraphNode* outputNode = nullptr;
    for (const auto& node : state->MaterialGraph->getNodes()) {
        if (node && node->nodeType == "MaterialOutput") {
            outputNode = node.get();
            break;
        }
    }
    if (!outputNode) return;

    const auto& props = state->CurrentMaterial->Properties;

    for (auto& pin : outputNode->inputPins) {
        if (!pin) continue;
        if (pin->name == "OpacityMask") {
            pin->isEnabled = (props.BlendMode == EBlendMode::Masked);
        } else if (pin->name == "Opacity") {
            pin->isEnabled = (props.BlendMode == EBlendMode::Translucent ||
                              props.BlendMode == EBlendMode::Additive ||
                              props.BlendMode == EBlendMode::Modulate);
        } else if (pin->name == "Metallic" || pin->name == "Roughness" ||
                   pin->name == "Specular" || pin->name == "Normal" ||
                   pin->name == "AmbientOcclusion") {
            pin->isEnabled = (props.ShadingModel != EShadingModel::Unlit);
        } else if (pin->name == "Subsurface Color") {
            pin->isEnabled = (props.ShadingModel == EShadingModel::Subsurface || props.ShadingModel == EShadingModel::TwoSidedFoliage);
        } else if (pin->name == "ClearCoat" || pin->name == "ClearCoatRoughness") {
            pin->isEnabled = (props.ShadingModel == EShadingModel::ClearCoat);
        } else if (pin->name == "Refraction") {
            pin->isEnabled = (props.BlendMode == EBlendMode::Translucent);
        }
    }
}

static Ref<Engivix::UI::SWidget> BuildGlobalPropertiesPanel(std::shared_ptr<MaterialEditorPanel::State> state);

void MaterialEditorPanel::CompileMaterial(std::shared_ptr<State> state) {
    if (!state || !state->CurrentMaterial) return;

    // Fast-path for Material Instances:
    // When ParentMaterial is assigned, the shader and base properties come from the parent material asset.
    // Parameter tweaks and property overrides update in real-time without re-compiling the GLSL shader,
    // UNLESS a StaticSwitchParameter is overridden, which requires a new permutation compilation!
    bool hasStaticSwitchOverride = false;
    if (state->CurrentMaterial->ParentMaterial != 0) {
        for (const auto& [name, param] : state->CurrentMaterial->Data.Parameters) {
            if (param.IsOverride && param.ParamType == MaterialParameter::Type::Bool) {
                hasStaticSwitchOverride = true;
                break;
            }
        }
    }

    if (state->CurrentMaterial->ParentMaterial != 0 && !hasStaticSwitchOverride) {
        auto parent = AssetManager::GetMaterial(state->CurrentMaterial->ParentMaterial);
        if (parent) {
            *state->CurrentMaterial = MergeMaterial(parent->GetEffectiveMaterial(), *state->CurrentMaterial);
        }

        if (state->CurrentMaterial && state->CurrentMaterial->ParentMaterial != 0) {
            auto parent = AssetManager::GetMaterial(state->CurrentMaterial->ParentMaterial);
            if (parent) {
                state->InstructionCount = parent->Data.InstructionCount > 0 ? parent->Data.InstructionCount : 120;
                state->TextureCount = parent->Data.TextureCount;
                state->SamplerCount = parent->Data.TextureCount;
            } else {
                state->InstructionCount = 120;
            }
            state->CurrentMaterial->Data.InstructionCount = state->InstructionCount;
            state->CurrentMaterial->Data.TextureCount = state->TextureCount;
        } else {
            state->InstructionCount = 120;
        }
        if (state->PreviewWidget) {
            state->PreviewWidget->material(ToRuntimeMaterial(*state->CurrentMaterial));
            if (state->PreviewWidget->getClient()) {
                state->PreviewWidget->getClient()->shaderHandle(state->CurrentMaterial->ShaderHandle);
            }
            state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }

        if (state->PropertiesContainer && !state->InPropertyEdit) {
            bool noNodeSelected = true;
            if (auto gp = state->GraphPanel.lock()) {
                noNodeSelected = gp->getSelectedNodes().empty();
            }
            if (noNodeSelected) {
                state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));
            }
        }

        ENG_CORE_INFO("Material Instance parameters updated instantly without recompiling shader (Parent: {})", (uint64_t)state->CurrentMaterial->ParentMaterial);
        return;
    }

    if (state->CurrentMaterial->ParentMaterial != 0) {
        auto parent = AssetManager::GetMaterial(state->CurrentMaterial->ParentMaterial);
        if (parent) {
            *state->CurrentMaterial = MergeMaterial(parent->GetEffectiveMaterial(), *state->CurrentMaterial);
            if (!state->MaterialGraph) {
                state->MaterialGraph = CreateRef<Engivix::UI::Graph>();
                std::string parentPath = AssetManager::GetPath(state->CurrentMaterial->ParentMaterial);
                if (!parentPath.empty()) {
                    auto dummyMat = CreateRef<MaterialAsset>();
                    MaterialSerializer::Deserialize(parentPath, dummyMat, state->MaterialGraph.get());
                }
            }
            if (!state->Compiler) {
                state->Compiler = std::make_shared<MaterialGraphCompiler>(state->CurrentMaterial);
            }
        }
    }

    if (!state->Compiler || !state->MaterialGraph) return;

    if (state->CurrentMaterial) {
        state->CurrentMaterial->Data.BlendMode = state->CurrentMaterial->Properties.BlendMode;
        state->CurrentMaterial->Data.ShadingModel = state->CurrentMaterial->Properties.ShadingModel;
        state->CurrentMaterial->Data.TwoSided = state->CurrentMaterial->Properties.TwoSided;
    }

    state->LastCompiledGLSL = state->Compiler->CompileToGLSL(state->MaterialGraph);
    CompileResult hlslRes = state->Compiler->CompileHLSL(state->MaterialGraph);
    if (hlslRes.Success && state->CurrentMaterial) {
        state->CurrentMaterial->ParameterLayout = hlslRes.ParameterLayout;
        state->CurrentMaterial->StaticKey = hlslRes.StaticKey;
        state->CurrentMaterial->CompiledHLSL = hlslRes.Source;
    }
    
    // Update stats from real compiled graph complexity
    int texCount = 0;
    int sampCount = 0;
    state->InstructionCount = state->Compiler->EstimateInstructionCount(state->MaterialGraph, &texCount, &sampCount);
    state->TextureCount = texCount;
    state->SamplerCount = sampCount;

    if (state->CurrentMaterial) {
        state->CurrentMaterial->Data.InstructionCount = state->InstructionCount;
        state->CurrentMaterial->Data.TextureCount = state->TextureCount;
    }
    
    // Extract properties for 3D preview
    Engivix::UI::GraphNode* outputNode = nullptr;
    for (auto& node : state->MaterialGraph->getNodes()) {
        if (node->nodeType == "MaterialOutput") {
            outputNode = node.get();
            break;
        }
    }

    if (state->CurrentMaterial) {
        // Ensure standard defaults exist if missing
        if (!state->CurrentMaterial->HasParameter("AlbedoColor"))
            state->CurrentMaterial->SetColor("AlbedoColor", {1.0f, 1.0f, 1.0f, 1.0f});
        if (!state->CurrentMaterial->HasParameter("EmissiveColor"))
            state->CurrentMaterial->SetVector3("EmissiveColor", {0.0f, 0.0f, 0.0f});
        if (!state->CurrentMaterial->HasParameter("Opacity"))
            state->CurrentMaterial->SetScalar("Opacity", 1.0f);
        if (!state->CurrentMaterial->HasParameter("Metallic"))
            state->CurrentMaterial->SetScalar("Metallic", 0.0f);
        if (!state->CurrentMaterial->HasParameter("Roughness"))
            state->CurrentMaterial->SetScalar("Roughness", 0.5f);
        if (!state->CurrentMaterial->HasParameter("Specular"))
            state->CurrentMaterial->SetScalar("Specular", 0.5f);
        if (!state->CurrentMaterial->HasParameter("AlbedoMap"))
            state->CurrentMaterial->SetTexture("AlbedoMap", 0);
        if (!state->CurrentMaterial->HasParameter("NormalMap"))
            state->CurrentMaterial->SetTexture("NormalMap", 0);
        if (!state->CurrentMaterial->HasParameter("MetallicMap"))
            state->CurrentMaterial->SetTexture("MetallicMap", 0);
        if (!state->CurrentMaterial->HasParameter("RoughnessMap"))
            state->CurrentMaterial->SetTexture("RoughnessMap", 0);
        if (!state->CurrentMaterial->HasParameter("AOMap"))
            state->CurrentMaterial->SetTexture("AOMap", 0);

        for (auto& node : state->MaterialGraph->getNodes()) {
            if (node->nodeType == "ScalarParameter" && !node->title.empty()) {
                bool isOverridden = false;
                auto it = state->CurrentMaterial->Data.Parameters.find(node->title);
                if (it != state->CurrentMaterial->Data.Parameters.end()) {
                    isOverridden = it->second.IsOverride;
                }
                if (!isOverridden) {
                    auto* defPin = node->findInputPin("Default");
                    if (!defPin || defPin->links.empty()) {
                        float val = 0.0f;
                        if (defPin && !defPin->defaultValue.empty()) {
                            try { val = std::stof(defPin->defaultValue); } catch (...) {}
                        }
                        state->CurrentMaterial->SetScalar(node->title, val);
                    }
                }
            } else if (node->nodeType == "VectorParameter" && !node->title.empty()) {
                bool isOverridden = false;
                auto it = state->CurrentMaterial->Data.Parameters.find(node->title);
                if (it != state->CurrentMaterial->Data.Parameters.end()) {
                    isOverridden = it->second.IsOverride;
                }
                if (!isOverridden) {
                    auto* defPin = node->findInputPin("Default");
                    if (!defPin || defPin->links.empty()) {
                        glm::vec3 val = {0.0f, 0.0f, 0.0f};
                        if (defPin && !defPin->defaultValue.empty()) {
                            std::stringstream ss(defPin->defaultValue);
                            std::string part;
                            if (std::getline(ss, part, ',')) try { val.x = std::stof(part); } catch (...) {}
                            if (std::getline(ss, part, ',')) try { val.y = std::stof(part); } catch (...) {}
                            if (std::getline(ss, part, ',')) try { val.z = std::stof(part); } catch (...) {}
                        }
                        state->CurrentMaterial->SetVector3(node->title, val);
                    }
                }
            } else if (node->nodeType == "Texture2DParameter" && !node->title.empty()) {
                bool isOverridden = false;
                auto it = state->CurrentMaterial->Data.Parameters.find(node->title);
                if (it != state->CurrentMaterial->Data.Parameters.end()) {
                    isOverridden = it->second.IsOverride;
                }
                if (!isOverridden) {
                    AssetHandle texHandle = 0;
                    if (auto* defaultPin = node->findInputPin("Default")) {
                        std::string texPath = defaultPin->defaultValue;
                        if (!texPath.empty()) {
                            texHandle = AssetManager::ImportAsset(texPath);
                        }
                    }
                    state->CurrentMaterial->SetTexture(node->title, texHandle);
                }
            } else if (node->nodeType == "TextureObject") {
                AssetHandle texHandle = 0;
                if (auto* defaultPin = node->findInputPin("Default")) {
                    std::string texPath = defaultPin->defaultValue;
                    if (!texPath.empty()) {
                        texHandle = AssetManager::ImportAsset(texPath);
                    }
                }
                state->CurrentMaterial->SetTexture("mat_" + node->id + "_Texture", texHandle);
            } else if (node->nodeType == "TextureSample" || node->nodeType == "NormalMapSample") {
                auto* texPin = node->findInputPin("Texture");
                if (texPin && texPin->links.empty() && !texPin->defaultValue.empty()) {
                    AssetHandle texHandle = AssetManager::ImportAsset(texPin->defaultValue);
                    state->CurrentMaterial->SetTexture("mat_" + node->id + "_Tex", texHandle);
                }
            } else if (node->nodeType == "StaticSwitchParameter" && !node->title.empty()) {
                bool isOverridden = false;
                auto it = state->CurrentMaterial->Data.Parameters.find(node->title);
                if (it != state->CurrentMaterial->Data.Parameters.end()) {
                    isOverridden = it->second.IsOverride;
                }
                if (!isOverridden) {
                    bool val = false;
                    auto* defPin = node->findInputPin("Default");
                    if (defPin && !defPin->defaultValue.empty()) {
                        const std::string& dv = defPin->defaultValue;
                        val = (dv == "1" || dv == "true" || dv == "True");
                    } else if (node->properties.count("DefaultValue")) {
                        const std::string& pv = node->properties.at("DefaultValue");
                        val = (pv == "1" || pv == "true" || pv == "True");
                    }
                    state->CurrentMaterial->SetBool(node->title, val);
                }
            }
        }
    }
    
    if (outputNode && state->PreviewWidget) {
        auto parseFloat = [](const std::string& str, float def) -> float {
            try { return str.empty() ? def : std::stof(str); } catch (...) { return def; }
        };
        auto parseVec3 = [](const std::string& str, glm::vec3 def) -> glm::vec3 {
            if (str.empty()) return def;
            std::stringstream ss(str);
            std::string part;
            glm::vec3 result = def;
            if (std::getline(ss, part, ',')) result.x = std::stof(part);
            if (std::getline(ss, part, ',')) result.y = std::stof(part);
            if (std::getline(ss, part, ',')) result.z = std::stof(part);
            return result;
        };
        
        auto getPinValue = [state](Engivix::UI::GraphPin* pin) -> std::string {
            if (!pin) return "";
            if (!pin->links.empty() && pin->links[0]->startPin) {
                auto* srcPin = pin->links[0]->startPin;
                if (!srcPin->defaultValue.empty()) return srcPin->defaultValue;
                if (srcPin->node) {
                    if (srcPin->node->nodeType == "VectorParameter") {
                        if (state->CurrentMaterial && state->CurrentMaterial->HasParameter(srcPin->node->title)) {
                            auto v = state->CurrentMaterial->GetVector3(srcPin->node->title);
                            return std::to_string(v.x) + "," + std::to_string(v.y) + "," + std::to_string(v.z);
                        }
                        if (auto* defPin = srcPin->node->findInputPin("Default")) {
                            return defPin->defaultValue;
                        }
                    } else if (srcPin->node->nodeType == "ScalarParameter") {
                        if (state->CurrentMaterial && state->CurrentMaterial->HasParameter(srcPin->node->title)) {
                            return std::to_string(state->CurrentMaterial->GetScalar(srcPin->node->title));
                        }
                        if (auto* defPin = srcPin->node->findInputPin("Default")) {
                            return defPin->defaultValue;
                        }
                    }
                }
                return srcPin->defaultValue;
            }
            return pin->defaultValue;
        };

        auto getTextureHandle = [state](Engivix::UI::GraphPin* pin) -> Engivix::AssetHandle {
            std::function<Engivix::AssetHandle(Engivix::UI::GraphPin*, std::unordered_set<std::string>&)> findTex;
            findTex = [&](Engivix::UI::GraphPin* p, std::unordered_set<std::string>& visited) -> Engivix::AssetHandle {
                if (!p || p->links.empty()) return 0;
                for (auto& link : p->links) {
                    if (!link || !link->startPin || !link->startPin->node) continue;
                    auto* srcPin = link->startPin;
                    if (!visited.insert(srcPin->node->id).second) continue;

                    const auto& type = srcPin->node->nodeType;
                    if (type == "TextureSample" || type == "NormalMapSample") {
                        if (state->CurrentMaterial && state->CurrentMaterial->HasParameter("mat_" + srcPin->node->id + "_Tex")) {
                            AssetHandle h = state->CurrentMaterial->GetTexture("mat_" + srcPin->node->id + "_Tex");
                            if (h != 0) return h;
                        }
                        if (auto* texPin = srcPin->node->findInputPin("Texture")) {
                            std::string texPath = texPin->defaultValue;
                            if (!texPath.empty()) {
                                try {
                                    uint64_t rawH = std::stoull(texPath);
                                    AssetMetadata m;
                                    if (rawH != 0 && (AssetManager::IsAssetLoaded(rawH) || AssetRegistry::GetAssetData(AssetHandle(rawH), m))) {
                                        return AssetHandle(rawH);
                                    }
                                } catch (...) {}
                                AssetHandle h = Engivix::AssetManager::ImportAsset(texPath);
                                if (h != 0) return h;
                            }
                            if (!texPin->links.empty()) {
                                AssetHandle h = findTex(texPin, visited);
                                if (h != 0) return h;
                            }
                        }
                    }
                    if (type == "TextureObject" || type == "Texture2DParameter") {
                        if (state->CurrentMaterial && !srcPin->node->title.empty() && state->CurrentMaterial->HasParameter(srcPin->node->title)) {
                            AssetHandle h = state->CurrentMaterial->GetTexture(srcPin->node->title);
                            if (h != 0) return h;
                        }
                        if (state->CurrentMaterial && state->CurrentMaterial->HasParameter("mat_" + srcPin->node->id + "_Texture")) {
                            AssetHandle h = state->CurrentMaterial->GetTexture("mat_" + srcPin->node->id + "_Texture");
                            if (h != 0) return h;
                        }
                        if (auto* defPin = srcPin->node->findInputPin("Default")) {
                            std::string texPath = defPin->defaultValue;
                            if (!texPath.empty()) {
                                try {
                                    uint64_t rawH = std::stoull(texPath);
                                    AssetMetadata m;
                                    if (rawH != 0 && (AssetManager::IsAssetLoaded(rawH) || AssetRegistry::GetAssetData(AssetHandle(rawH), m))) {
                                        return AssetHandle(rawH);
                                    }
                                } catch (...) {}
                                AssetHandle h = Engivix::AssetManager::ImportAsset(texPath);
                                if (h != 0) return h;
                            }
                        }
                    }
                    if (state->CurrentMaterial && !srcPin->node->title.empty() && state->CurrentMaterial->HasParameter(srcPin->node->title)) {
                        AssetHandle h = state->CurrentMaterial->GetTexture(srcPin->node->title);
                        if (h != 0) return h;
                    }
                    // Traverse through intermediate nodes to find upstream texture
                    for (auto& inPin : srcPin->node->inputPins) {
                        auto h = findTex(inPin.get(), visited);
                        if (h != 0) return h;
                    }
                }
                return 0;
            };
            std::unordered_set<std::string> visited;
            return findTex(pin, visited);
        };

        AssetHandle baseColorTex = 0;
        if (auto pin = outputNode->findInputPin("BaseColor")) {
            glm::vec3 color = parseVec3(getPinValue(pin), glm::vec3(1.0f));
            state->PreviewWidget->setAlbedo(glm::vec4(color, 1.0f));
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("AlbedoColor") &&
                              state->CurrentMaterial->Data.Parameters["AlbedoColor"].IsOverride;
                if (!isOver) {
                    state->CurrentMaterial->SetColor("AlbedoColor", glm::vec4(color, 1.0f));
                }
                baseColorTex = getTextureHandle(pin);
            }
        }
        if (auto pin = outputNode->findInputPin("Metallic")) {
            float val = parseFloat(getPinValue(pin), 0.0f);
            state->PreviewWidget->setMetallic(val);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("Metallic") &&
                              state->CurrentMaterial->Data.Parameters["Metallic"].IsOverride;
                if (!isOver) {
                    state->CurrentMaterial->SetScalar("Metallic", val);
                }
                state->CurrentMaterial->SetTexture("MetallicMap", getTextureHandle(pin));
            }
        }
        if (auto pin = outputNode->findInputPin("Specular")) {
            float val = parseFloat(getPinValue(pin), 0.5f);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("Specular") &&
                              state->CurrentMaterial->Data.Parameters["Specular"].IsOverride;
                if (!isOver) {
                    state->CurrentMaterial->SetScalar("Specular", val);
                }
            }
        }
        if (auto pin = outputNode->findInputPin("Roughness")) {
            float val = parseFloat(getPinValue(pin), 0.5f);
            state->PreviewWidget->setRoughness(val);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("Roughness") &&
                              state->CurrentMaterial->Data.Parameters["Roughness"].IsOverride;
                if (!isOver) {
                    state->CurrentMaterial->SetScalar("Roughness", val);
                }
                state->CurrentMaterial->SetTexture("RoughnessMap", getTextureHandle(pin));
            }
        }
        if (auto pin = outputNode->findInputPin("ClearCoat")) {
            float val = parseFloat(getPinValue(pin), 0.0f);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("ClearCoat") &&
                              state->CurrentMaterial->Data.Parameters["ClearCoat"].IsOverride;
                if (!isOver) state->CurrentMaterial->SetScalar("ClearCoat", val);
            }
        }
        if (auto pin = outputNode->findInputPin("ClearCoatRoughness")) {
            float val = parseFloat(getPinValue(pin), 0.0f);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("ClearCoatRoughness") &&
                              state->CurrentMaterial->Data.Parameters["ClearCoatRoughness"].IsOverride;
                if (!isOver) state->CurrentMaterial->SetScalar("ClearCoatRoughness", val);
            }
        }
        if (auto pin = outputNode->findInputPin("Refraction")) {
            float val = parseFloat(getPinValue(pin), 1.0f);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("Refraction") &&
                              state->CurrentMaterial->Data.Parameters["Refraction"].IsOverride;
                if (!isOver) state->CurrentMaterial->SetScalar("Refraction", val);
            }
        }
        if (auto pin = outputNode->findInputPin("Emissive Color")) {
            glm::vec3 color = parseVec3(getPinValue(pin), glm::vec3(0.0f));
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("EmissiveColor") &&
                              state->CurrentMaterial->Data.Parameters["EmissiveColor"].IsOverride;
                if (!isOver) state->CurrentMaterial->SetVector3("EmissiveColor", color);
            }
        }
        if (auto pin = outputNode->findInputPin("Opacity")) {
            float val = parseFloat(getPinValue(pin), 1.0f);
            if (state->CurrentMaterial) {
                bool isOver = state->CurrentMaterial->Data.Parameters.contains("Opacity") &&
                              state->CurrentMaterial->Data.Parameters["Opacity"].IsOverride;
                if (!isOver) state->CurrentMaterial->SetScalar("Opacity", val);
            }
        }
        if (auto pin = outputNode->findInputPin("Normal")) {
            if (state->CurrentMaterial) {
                state->CurrentMaterial->SetTexture("NormalMap", getTextureHandle(pin));
            }
        }
        if (auto pin = outputNode->findInputPin("AmbientOcclusion")) {
            if (state->CurrentMaterial) {
                state->CurrentMaterial->SetTexture("AOMap", getTextureHandle(pin));
            }
        }

        AssetHandle opacityMaskTex = 0;
        if (auto pin = outputNode->findInputPin("OpacityMask")) {
            opacityMaskTex = getTextureHandle(pin);
        }

        if (state->CurrentMaterial) {
            AssetHandle defaultGridHandle = Renderer3D::GetDefaultGridTextureHandle();
            AssetHandle albedoTex = baseColorTex;
            if ((!albedoTex || albedoTex == defaultGridHandle) && opacityMaskTex && opacityMaskTex != defaultGridHandle) {
                albedoTex = opacityMaskTex;
            }

            // Fallback for Masked materials: ensure shadow passes always have the mask/foliage texture
            if (state->CurrentMaterial->Properties.BlendMode == EBlendMode::Masked) {
                if ((!albedoTex || albedoTex == defaultGridHandle) && state->CurrentMaterial->HasParameter("OpacityMaskMap")) {
                    AssetHandle h = state->CurrentMaterial->GetTexture("OpacityMaskMap");
                    if (h && h != defaultGridHandle) albedoTex = h;
                }
                if ((!albedoTex || albedoTex == defaultGridHandle) && state->CurrentMaterial->HasParameter("AlbedoMap")) {
                    AssetHandle h = state->CurrentMaterial->GetTexture("AlbedoMap");
                    if (h && h != defaultGridHandle) albedoTex = h;
                }
                if ((!albedoTex || albedoTex == defaultGridHandle) && state->CurrentMaterial->HasParameter("BaseColorMap")) {
                    AssetHandle h = state->CurrentMaterial->GetTexture("BaseColorMap");
                    if (h && h != defaultGridHandle) albedoTex = h;
                }
                if ((!albedoTex || albedoTex == defaultGridHandle) && state->MaterialGraph) {
                    for (auto& node : state->MaterialGraph->getNodes()) {
                        if (node->nodeType == "TextureSample") {
                            if (state->CurrentMaterial->HasParameter("mat_" + node->id + "_Tex")) {
                                AssetHandle h = state->CurrentMaterial->GetTexture("mat_" + node->id + "_Tex");
                                if (h != 0 && h != defaultGridHandle) { albedoTex = h; break; }
                            }
                            if (auto* tp = node->findInputPin("Texture")) {
                                if (!tp->defaultValue.empty()) {
                                    AssetHandle h = AssetManager::ImportAsset(tp->defaultValue);
                                    if (h != 0 && h != defaultGridHandle) { albedoTex = h; break; }
                                }
                            }
                        } else if (node->nodeType == "Texture2DParameter") {
                            if (!node->title.empty() && state->CurrentMaterial->HasParameter(node->title)) {
                                AssetHandle h = state->CurrentMaterial->GetTexture(node->title);
                                if (h != 0 && h != defaultGridHandle) { albedoTex = h; break; }
                            }
                        }
                    }
                }
            }

            if (albedoTex && albedoTex != defaultGridHandle) {
                state->CurrentMaterial->SetTexture("AlbedoMap", albedoTex);
            } else if (baseColorTex) {
                state->CurrentMaterial->SetTexture("AlbedoMap", baseColorTex);
            }
            if (opacityMaskTex) {
                state->CurrentMaterial->SetTexture("OpacityMaskMap", opacityMaskTex);
            } else if (albedoTex && albedoTex != defaultGridHandle && state->CurrentMaterial->Properties.BlendMode == EBlendMode::Masked) {
                state->CurrentMaterial->SetTexture("OpacityMaskMap", albedoTex);
            }
            state->CurrentMaterial->SetScalar("OpacityMaskClipValue", state->CurrentMaterial->Properties.OpacityMaskClipValue);

            state->PreviewWidget->material(ToRuntimeMaterial(*state->CurrentMaterial));
        }
    }

    UpdateMaterialOutputPins(state);

    // Compile the Graph to an EXSH shader so all live nodes (Fresnel, Noise, Panner, Math, etc.) render in the 3D preview
    std::string exsh = state->Compiler->CompileToEXSH(state->MaterialGraph);
    if (!exsh.empty()) {
        std::filesystem::path exshPath;
        if (!state->CurrentFilePath.empty()) {
            std::filesystem::path matPath(state->CurrentFilePath);
            exshPath = matPath;
            exshPath.replace_extension(".exsh");
        } else {
            std::filesystem::path cacheDir = "cache";
            std::error_code ec;
            std::filesystem::create_directories(cacheDir, ec);
            uint64_t handleVal = state->CurrentMaterial ? (uint64_t)state->CurrentMaterial->Handle : 0;
            if (handleVal == 0) handleVal = (uint64_t)state.get();
            exshPath = cacheDir / ("preview_temp_" + std::to_string(handleVal) + ".exsh");
        }

        std::string exshStr = exshPath.generic_string();
        std::string canonicalExsh = AssetRegistry::CanonicalizePath(exshStr);
        AssetHandle previewShaderHandle = state->CurrentMaterial ? state->CurrentMaterial->ShaderHandle : AssetHandle(0);

        bool shaderNeedsReload = (exsh != state->LastCompiledEXSH) || !std::filesystem::exists(exshPath);
        if (shaderNeedsReload) {
            std::error_code ec;
            if (exshPath.has_parent_path()) {
                std::filesystem::create_directories(exshPath.parent_path(), ec);
            }

            std::ofstream outExsh(exshPath);
            if (outExsh.is_open()) {
                outExsh << exsh;
                outExsh.close();
            }
            state->LastCompiledEXSH = exsh;
        }

        if (previewShaderHandle == 0 || AssetManager::GetPath(previewShaderHandle) != canonicalExsh) {
            previewShaderHandle = AssetManager::ImportAsset(exshStr);
            if (state->CurrentMaterial) {
                state->CurrentMaterial->ShaderHandle = previewShaderHandle;
            }
        }

        if (previewShaderHandle != 0) {
            bool alreadyLoaded = AssetManager::IsAssetLoaded(previewShaderHandle);
            auto shader = AssetManager::GetShader(previewShaderHandle);
            if (shader && alreadyLoaded && shaderNeedsReload) {
                shader->Reload();
            }
        }

        if (state->PreviewWidget && state->PreviewWidget->getClient() && previewShaderHandle != 0) {
            state->PreviewWidget->getClient()->shaderHandle(previewShaderHandle);
        }
    }

    if (state->CurrentMaterial) {
        state->CurrentMaterial->Revision++;

        // Propagate to any open Material Instances in the editor
        if (state->CurrentMaterial->Handle != 0) {
            AssetHandle parentHandle = state->CurrentMaterial->Handle;
            for (auto& [path, otherState] : s_ActiveEditors) {
                if (otherState && otherState != state && otherState->CurrentMaterial &&
                    otherState->CurrentMaterial->ParentMaterial == parentHandle) {
                    otherState->CurrentMaterial->ShaderHandle = state->CurrentMaterial->ShaderHandle;
                    otherState->CurrentMaterial->Revision++;
                    if (otherState->PreviewWidget) {
                        otherState->PreviewWidget->material(ToRuntimeMaterial(*otherState->CurrentMaterial));
                        if (otherState->PreviewWidget->getClient()) {
                            otherState->PreviewWidget->getClient()->shaderHandle(state->CurrentMaterial->ShaderHandle);
                        }
                        otherState->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                    AssetRegistry::InvalidateThumbnail(path);
                }
            }
        }
    }

    if (state->CurrentMaterial && state->PreviewWidget) {
        state->PreviewWidget->material(ToRuntimeMaterial(*state->CurrentMaterial));
        state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    if (auto panel = state->GraphPanel.lock()) {
        panel->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    if (state->PropertiesContainer && !state->InPropertyEdit) {
        bool noNodeSelected = true;
        if (auto gp = state->GraphPanel.lock()) {
            noNodeSelected = gp->getSelectedNodes().empty();
        }
        if (noNodeSelected) {
            state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));
        }
    }
    
    ENG_CORE_INFO("Material compiled ({} bytes, ~{} instructions)", state->LastCompiledGLSL.size(), state->InstructionCount);
}

void MaterialEditorPanel::SaveMaterial(std::shared_ptr<State> state) {
    if (!state->CurrentFilePath.empty() && state->CurrentMaterial) {
        // Ensure material has a valid Handle
        if (state->CurrentMaterial->Handle == 0) {
            AssetMetadata meta;
            if (AssetRegistry::GetAssetData(state->CurrentFilePath, meta) && meta.Handle != 0) {
                state->CurrentMaterial->Handle = meta.Handle;
            } else {
                state->CurrentMaterial->Handle = AssetManager::ImportAsset(state->CurrentFilePath);
            }
        }

        // Fast-path for Material Instances:
        // Keep ShaderHandle linked to parent's shader and do NOT compile or overwrite EXSH
        if (state->CurrentMaterial->ParentMaterial != 0) {
            auto parent = AssetManager::GetMaterial(state->CurrentMaterial->ParentMaterial);
            if (parent && parent->ShaderHandle != 0) {
                state->CurrentMaterial->ShaderHandle = parent->ShaderHandle;
            }
            state->CurrentMaterial->Revision++;

            MaterialSerializer::Serialize(state->CurrentFilePath, state->CurrentMaterial, nullptr);
            AssetManager::AddAssetToCache(state->CurrentMaterial->Handle, state->CurrentMaterial);

            if (state->PreviewWidget && state->PreviewWidget->getClient()) {
                state->PreviewWidget->getClient()->shaderHandle(state->CurrentMaterial->ShaderHandle);
            }

            bool thumbnailCaptured = false;
            if (state->PreviewWidget && state->PreviewWidget->getClient() && state->CurrentMaterial->Handle != 0) {
                std::string cachePath = AssetRegistry::GetThumbnailCachePath(state->CurrentMaterial->Handle);
                if (state->PreviewWidget->getClient()->CaptureFrameToPNG(cachePath)) {
                    std::error_code ec;
                    std::string fallbackCache = "cache/thumbnails/" + std::to_string((uint64_t)state->CurrentMaterial->Handle) + ".png";
                    if (cachePath != fallbackCache) {
                        std::filesystem::create_directories("cache/thumbnails", ec);
                        std::filesystem::copy_file(cachePath, fallbackCache, std::filesystem::copy_options::overwrite_existing, ec);
                    }
                    AssetMetadata meta;
                    if (!AssetRegistry::GetAssetData(state->CurrentFilePath, meta)) {
                        meta.Handle = state->CurrentMaterial->Handle;
                        meta.FilePath = state->CurrentFilePath;
                        meta.Name = std::filesystem::path(state->CurrentFilePath).stem().string();
                        meta.Type = AssetType::Material;
                    }
                    meta.ThumbnailPath = cachePath;
                    AssetRegistry::RegisterAsset(meta);
                    AssetRegistry::WriteMetadataToFile(state->CurrentFilePath, meta);
                    Engivix::UI::SAssetTile::UpdateTileThumbnail(state->CurrentFilePath, cachePath);
                    SThumbnailPreview::OnThumbnailReady(state->CurrentFilePath, cachePath);
                    thumbnailCaptured = true;
                    ENG_CORE_INFO("[MaterialEditorPanel] Captured and saved live thumbnail: {}", cachePath);
                }
            }
            if (!thumbnailCaptured) {
                AssetRegistry::InvalidateThumbnail(state->CurrentFilePath);
            }
            state->IsDirty = false;
            if (auto tab = state->DockTab.lock()) {
                tab->setDirty(false);
            }
            ENG_CORE_INFO("Material Instance saved: {}", state->CurrentFilePath);
            return;
        }

        // Save the EXSH shader (wrapped with vertex/fragment blocks)
        std::filesystem::path matPath(state->CurrentFilePath);
        std::filesystem::path exshPath = matPath;
        exshPath.replace_extension(".exsh");
        
        std::ofstream outExsh(exshPath);
        outExsh << state->Compiler->CompileToEXSH(state->MaterialGraph);
        outExsh.close();

        std::filesystem::path glslPath = matPath;
        glslPath.replace_extension(".glsl");
        std::ofstream outGlsl(glslPath);
        outGlsl << state->LastCompiledGLSL;
        outGlsl.close();
        
        // Import the newly written EXSH shader to associate it with the material
        state->CurrentMaterial->ShaderHandle = AssetManager::ImportAsset(exshPath.generic_string());
        if (state->CurrentMaterial->ShaderHandle != 0) {
            bool alreadyLoaded = AssetManager::IsAssetLoaded(state->CurrentMaterial->ShaderHandle);
            if (auto sh = AssetManager::GetShader(state->CurrentMaterial->ShaderHandle)) {
                if (alreadyLoaded) {
                    sh->Reload();
                }
            }
        }
        state->CurrentMaterial->Revision++;

        // Propagate to any open Material Instances in the editor
        if (state->CurrentMaterial->Handle != 0) {
            AssetHandle parentHandle = state->CurrentMaterial->Handle;
            for (auto& [path, otherState] : s_ActiveEditors) {
                if (otherState && otherState != state && otherState->CurrentMaterial &&
                    otherState->CurrentMaterial->ParentMaterial == parentHandle) {
                    otherState->CurrentMaterial->ShaderHandle = state->CurrentMaterial->ShaderHandle;
                    otherState->CurrentMaterial->Revision++;
                    if (otherState->PreviewWidget) {
                        otherState->PreviewWidget->material(ToRuntimeMaterial(*otherState->CurrentMaterial));
                        if (otherState->PreviewWidget->getClient()) {
                            otherState->PreviewWidget->getClient()->shaderHandle(state->CurrentMaterial->ShaderHandle);
                        }
                        otherState->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                    AssetRegistry::InvalidateThumbnail(path);
                }
            }
        }

        // EXSH saved for inspection; runtime uses the compiled shader if available
        MaterialSerializer::Serialize(state->CurrentFilePath, state->CurrentMaterial, state->MaterialGraph.get());

        // Update live in-memory asset cache in AssetManager
        AssetManager::AddAssetToCache(state->CurrentMaterial->Handle, state->CurrentMaterial);

        if (state->PreviewWidget && state->PreviewWidget->getClient()) {
            state->PreviewWidget->getClient()->shaderHandle(state->CurrentMaterial->ShaderHandle);
        }
        state->LastCompiledEXSH = state->Compiler->CompileToEXSH(state->MaterialGraph);

        // Immediately capture and save thumbnail from preview widget if available
        bool thumbnailCaptured = false;
        if (state->PreviewWidget && state->PreviewWidget->getClient() && state->CurrentMaterial->Handle != 0) {
            std::string cachePath = AssetRegistry::GetThumbnailCachePath(state->CurrentMaterial->Handle);
            if (state->PreviewWidget->getClient()->CaptureFrameToPNG(cachePath)) {
                std::error_code ec;
                std::string fallbackCache = "cache/thumbnails/" + std::to_string((uint64_t)state->CurrentMaterial->Handle) + ".png";
                if (cachePath != fallbackCache) {
                    std::filesystem::create_directories("cache/thumbnails", ec);
                    std::filesystem::copy_file(cachePath, fallbackCache, std::filesystem::copy_options::overwrite_existing, ec);
                }
                AssetMetadata meta;
                if (!AssetRegistry::GetAssetData(state->CurrentFilePath, meta)) {
                    meta.Handle = state->CurrentMaterial->Handle;
                    meta.FilePath = state->CurrentFilePath;
                    meta.Name = std::filesystem::path(state->CurrentFilePath).stem().string();
                    meta.Type = AssetType::Material;
                }
                meta.ThumbnailPath = cachePath;
                AssetRegistry::RegisterAsset(meta);
                AssetRegistry::WriteMetadataToFile(state->CurrentFilePath, meta);
                Engivix::UI::SAssetTile::UpdateTileThumbnail(state->CurrentFilePath, cachePath);
                SThumbnailPreview::OnThumbnailReady(state->CurrentFilePath, cachePath);
                thumbnailCaptured = true;
                ENG_CORE_INFO("[MaterialEditorPanel] Captured and saved live thumbnail: {}", cachePath);
            }
        }
        if (!thumbnailCaptured) {
            AssetRegistry::InvalidateThumbnail(state->CurrentFilePath);
        }
        state->IsDirty = false;
        if (auto tab = state->DockTab.lock()) {
            tab->setDirty(false);
        }
        ENG_CORE_INFO("Material saved: {}", state->CurrentFilePath);
    }
}

// ============================================================================
// UE5-Style Material Properties Panel (Left Sidebar)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildGlobalPropertiesPanel(std::shared_ptr<MaterialEditorPanel::State> state) {
    using namespace Engivix::UI;

    auto s = state;

    // --- Search Box Header ---
    auto searchBox = SNew(SSearchBox);
    searchBox->placeholder("Search Material Settings...");
    searchBox->hFill();

    auto searchBorder = Engivix::UI::Border()
        .color(glm::vec4(0.10f, 0.10f, 0.12f, 1.0f))
        .p(8, 6)
        [searchBox];

    struct PropertyRowItem {
        std::string label;
        std::string section;
        Ref<SWidget> widget;
    };
    auto allRows = std::make_shared<std::vector<PropertyRowItem>>();

    bool isInstance = (state->CurrentMaterial && state->CurrentMaterial->ParentMaterial != 0);
    Ref<MaterialAsset> parentAsset = isInstance ? AssetManager::GetMaterial(state->CurrentMaterial->ParentMaterial) : nullptr;
    MaterialProperties effectiveParentProps = parentAsset ? parentAsset->GetEffectiveMaterial().Properties : MaterialProperties();

    auto makePropRow = [allRows, state, isInstance](
        const std::string& label,
        const std::string& section,
        Ref<Engivix::UI::SWidget> widget,
        bool isOverridden = false,
        std::function<void(bool)> onOverrideToggled = nullptr) -> Ref<SWidget>
    {
        auto row = SNew(SHorizontalBox).spacing(8);
        if (isInstance && onOverrideToggled) {
            Ref<SCheckbox> overrideCb = SNew(SCheckbox).isChecked(isOverridden);
            Ref<STextBlock> nameLabel = SNew(STextBlock).text(label).color(isOverridden ? glm::vec4(0.95f, 0.95f, 0.95f, 1.0f) : glm::vec4(0.55f, 0.55f, 0.55f, 1.0f));
            widget->setEnabled(isOverridden);

            overrideCb->onCheckStateChanged([state, onOverrideToggled, nameLabel, widget](bool checked) {
                onOverrideToggled(checked);
                nameLabel->color(checked ? glm::vec4(0.95f, 0.95f, 0.95f, 1.0f) : glm::vec4(0.55f, 0.55f, 0.55f, 1.0f));
                widget->setEnabled(checked);
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
            });

            *row << hSlot().autoWidth().vCenter()[overrideCb];
            *row << hSlot().basis(115).vCenter()[nameLabel];
        } else {
            *row << hSlot().basis(135).vCenter()[Engivix::UI::Label(label).color(glm::vec4(0.72f, 0.72f, 0.72f, 1.0f))];
        }
        *row << hSlot().fill().vCenter()[widget];
        allRows->push_back({label, section, row.widget});
        return row.widget;
    };

    // Category Header
    auto makeCategoryHeader = [](const std::string& title) {
        return Engivix::UI::Border()
            .color(glm::vec4(0.12f, 0.12f, 0.15f, 1.0f))
            .p(8, 5)
            [
                Engivix::UI::HStack().spacing(6).vCenter()
                .Children(
                    Engivix::UI::Box().widthOverride(3.0f).heightOverride(14.0f).color(glm::vec4(0.0f, 0.65f, 1.0f, 1.0f)),
                    Engivix::UI::Label(title).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f)).bold()
                )
            ];
    };

    // --- Parent Material Picker ---
    std::string parentPath = state->CurrentMaterial && state->CurrentMaterial->ParentMaterial
        ? AssetManager::GetPath(state->CurrentMaterial->ParentMaterial)
        : "";
    std::string displayName = parentPath.empty() ? "None" : std::filesystem::path(parentPath).stem().string();

    auto parentLabel = SNew(STextBlock)
        .text(displayName)
        .color(parentPath.empty() ? glm::vec4(0.45f, 0.45f, 0.45f, 1.0f) : glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));

    FButtonStyle toolBtnStyle;
    toolBtnStyle.Normal = FBrush::Color(0.15f, 0.15f, 0.18f, 0.8f);
    toolBtnStyle.Hovered = FBrush::Color(0.25f, 0.25f, 0.30f, 1.0f);
    toolBtnStyle.Pressed = FBrush::Color(0.10f, 0.10f, 0.12f, 1.0f);
    toolBtnStyle.ContentPadding = FMargin(4, 2);
    toolBtnStyle.BorderWidth = 0.0f;
    toolBtnStyle.CornerConfig.uniform(2.0f);

    auto browseBtn = SNew(SButton).style(toolBtnStyle)
        [SNew(SIcon).iconName("folder").size(11.0f).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))];

    auto clearBtn = SNew(SButton).style(toolBtnStyle)
        [SNew(SIcon).iconName("close").size(10.0f).color(glm::vec4(0.75f, 0.35f, 0.35f, 1.0f))];

    browseBtn->onClicked([state, parentLabel, browseBtn]() {
        auto menu = SNew(SMenu);
        auto matAssets = AssetRegistry::GetAssetsOfType(AssetType::Material);

        auto noneItem = SNew(SMenuItem).label("None");
        noneItem->onClicked([state, parentLabel]() mutable {
            if (state->CurrentMaterial) {
                state->CurrentMaterial->ParentMaterial = 0;
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
                parentLabel->text("None");
                parentLabel->color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
                if (state->PropertiesContainer) {
                    state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));
                }
            }
        });
        menu->addItem(noneItem);

        for (const auto& meta : matAssets) {
            if (meta.FilePath == state->CurrentFilePath) continue;
            std::string name = std::filesystem::path(meta.FilePath).stem().string();
            auto item = SNew(SMenuItem).label(name);
            item->onClicked([state, meta, parentLabel, name]() mutable {
                if (state->CurrentMaterial) {
                    state->CurrentMaterial->ParentMaterial = meta.Handle;
                    auto parent = AssetManager::GetMaterial(meta.Handle);
                    if (parent) {
                        *state->CurrentMaterial = MergeMaterial(parent->GetEffectiveMaterial(), *state->CurrentMaterial);
                    }
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                    parentLabel->text(name);
                    parentLabel->color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));
                    if (state->PropertiesContainer) {
                        state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));
                    }
                }
            });
            menu->addItem(item);
        }

        menu->show(browseBtn);
    });

    clearBtn->onClicked([state, parentLabel]() mutable {
        if (state->CurrentMaterial && state->CurrentMaterial->ParentMaterial != 0) {
            state->CurrentMaterial->ParentMaterial = 0;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
            parentLabel->text("None");
            parentLabel->color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
            if (state->PropertiesContainer) {
                state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));
            }
        }
    });

    auto parentEditBorder = SNew(SBorder)
        .backgroundColor(glm::vec4(0.05f, 0.05f, 0.06f, 0.9f))
        .borderColor(glm::vec4(0.25f, 0.25f, 0.28f, 0.6f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 3)
        .heightOverride(26.0f)
        [
            Engivix::UI::HStack().spacing(6).vCenter()
            .Children(
                SNew(SIcon).iconName("file-text").size(12.0f).color(glm::vec4(0.3f, 0.7f, 1.0f, 1.0f)),
                Engivix::UI::Box().grow(1.0f).vCenter().Children(parentLabel),
                browseBtn,
                clearBtn
            )
        ];

    // --- Material Domain ---
    Ref<SComboBox> domainCombo = SNew(SComboBox);
    domainCombo->addItem("Surface");
    domainCombo->addItem("Deferred Decal");
    domainCombo->addItem("Light Function");
    domainCombo->addItem("Post Process");
    domainCombo->addItem("User Interface");
    domainCombo->selectIndex((int)(isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_Domain ? effectiveParentProps.Domain : (state->CurrentMaterial ? state->CurrentMaterial->Properties.Domain : EMaterialDomain::Surface)));
    domainCombo->onSelectionChanged([state, isInstance](int idx, const FComboBoxItem&) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.Domain = (EMaterialDomain)idx;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_Domain = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    // --- Blend Mode ---
    Ref<SComboBox> blendCombo = SNew(SComboBox);
    blendCombo->addItem("Opaque");
    blendCombo->addItem("Masked");
    blendCombo->addItem("Translucent");
    blendCombo->addItem("Additive");
    blendCombo->addItem("Modulate");
    blendCombo->selectIndex((int)(isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_BlendMode ? effectiveParentProps.BlendMode : (state->CurrentMaterial ? state->CurrentMaterial->Properties.BlendMode : EBlendMode::Opaque)));
    blendCombo->onSelectionChanged([state, isInstance](int idx, const FComboBoxItem&) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.BlendMode = (EBlendMode)idx;
            state->CurrentMaterial->Data.BlendMode = (EBlendMode)idx;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_BlendMode = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    // --- Shading Model ---
    Ref<SComboBox> shadingCombo = SNew(SComboBox);
    shadingCombo->addItem("Default Lit");
    shadingCombo->addItem("Unlit");
    shadingCombo->addItem("Subsurface");
    shadingCombo->addItem("Clear Coat");
    shadingCombo->addItem("Two Sided Foliage");
    shadingCombo->selectIndex((int)(isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_ShadingModel ? effectiveParentProps.ShadingModel : (state->CurrentMaterial ? state->CurrentMaterial->Properties.ShadingModel : EShadingModel::DefaultLit)));
    shadingCombo->onSelectionChanged([state, isInstance](int idx, const FComboBoxItem&) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.ShadingModel = (EShadingModel)idx;
            state->CurrentMaterial->Data.ShadingModel = (EShadingModel)idx;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_ShadingModel = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    // --- Checkboxes ---
    bool isTwoSided = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_TwoSided
        ? effectiveParentProps.TwoSided
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.TwoSided : false);
    Ref<SCheckbox> twoSidedCb = SNew(SCheckbox).isChecked(isTwoSided);
    twoSidedCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.TwoSided = val;
            state->CurrentMaterial->Data.TwoSided = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_TwoSided = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool isThin = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_IsThinSurface
        ? effectiveParentProps.IsThinSurface
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.IsThinSurface : false);
    Ref<SCheckbox> thinSurfaceCb = SNew(SCheckbox).isChecked(isThin);
    thinSurfaceCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.IsThinSurface = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_IsThinSurface = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool useAttr = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_UseMaterialAttributes
        ? effectiveParentProps.UseMaterialAttributes
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.UseMaterialAttributes : false);
    Ref<SCheckbox> matAttrCb = SNew(SCheckbox).isChecked(useAttr);
    matAttrCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.UseMaterialAttributes = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_UseMaterialAttributes = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool gpWire = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_EnableGPWire
        ? effectiveParentProps.EnableGPWire
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.EnableGPWire : false);
    Ref<SCheckbox> gpWireCb = SNew(SCheckbox).isChecked(gpWire);
    gpWireCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.EnableGPWire = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_EnableGPWire = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool rayTrace = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_CastRayTracedShadows
        ? effectiveParentProps.CastRayTracedShadows
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.CastRayTracedShadows : true);
    Ref<SCheckbox> rayTraceCb = SNew(SCheckbox).isChecked(rayTrace);
    rayTraceCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.CastRayTracedShadows = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_CastRayTracedShadows = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    // Build the primary properties section
    auto propertiesSection = Engivix::UI::VStack().spacing(6).p(FMargin(10, 8)).Children(
        makePropRow("Parent Material", "Material", parentEditBorder),
        makePropRow("Material Domain", "Material", domainCombo,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_Domain : false,
            [state, domainCombo, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_Domain = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.Domain = effectiveParentProps.Domain;
                    domainCombo->selectIndex((int)effectiveParentProps.Domain);
                }
            }),
        makePropRow("Blend Mode", "Material", blendCombo,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_BlendMode : false,
            [state, blendCombo, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_BlendMode = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.BlendMode = effectiveParentProps.BlendMode;
                    state->CurrentMaterial->Data.BlendMode = effectiveParentProps.BlendMode;
                    blendCombo->selectIndex((int)effectiveParentProps.BlendMode);
                }
            }),
        makePropRow("Shading Model", "Material", shadingCombo,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_ShadingModel : false,
            [state, shadingCombo, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_ShadingModel = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.ShadingModel = effectiveParentProps.ShadingModel;
                    state->CurrentMaterial->Data.ShadingModel = effectiveParentProps.ShadingModel;
                    shadingCombo->selectIndex((int)effectiveParentProps.ShadingModel);
                }
            }),
        Engivix::UI::Spacer().h(4.0f),
        makePropRow("Two Sided", "Material", twoSidedCb,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_TwoSided : false,
            [state, twoSidedCb, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_TwoSided = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.TwoSided = effectiveParentProps.TwoSided;
                    state->CurrentMaterial->Data.TwoSided = effectiveParentProps.TwoSided;
                    twoSidedCb->isChecked(effectiveParentProps.TwoSided);
                }
            }),
        makePropRow("Is Thin Surface", "Material", thinSurfaceCb,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_IsThinSurface : false,
            [state, thinSurfaceCb, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_IsThinSurface = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.IsThinSurface = effectiveParentProps.IsThinSurface;
                    thinSurfaceCb->isChecked(effectiveParentProps.IsThinSurface);
                }
            }),
        makePropRow("Use Material Attributes", "Material", matAttrCb,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_UseMaterialAttributes : false,
            [state, matAttrCb, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_UseMaterialAttributes = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.UseMaterialAttributes = effectiveParentProps.UseMaterialAttributes;
                    matAttrCb->isChecked(effectiveParentProps.UseMaterialAttributes);
                }
            }),
        makePropRow("Enable GP Wire", "Material", gpWireCb,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_EnableGPWire : false,
            [state, gpWireCb, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_EnableGPWire = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.EnableGPWire = effectiveParentProps.EnableGPWire;
                    gpWireCb->isChecked(effectiveParentProps.EnableGPWire);
                }
            }),
        makePropRow("Cast Ray Traced Shadows", "Material", rayTraceCb,
            state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_CastRayTracedShadows : false,
            [state, rayTraceCb, effectiveParentProps](bool checked) {
                state->CurrentMaterial->PropertyOverrides.bOverride_CastRayTracedShadows = checked;
                if (!checked) {
                    state->CurrentMaterial->Properties.CastRayTracedShadows = effectiveParentProps.CastRayTracedShadows;
                    rayTraceCb->isChecked(effectiveParentProps.CastRayTracedShadows);
                }
            })
    );

    // ========================================================================
    // --- Advanced Collapsible Section ---
    // ========================================================================
    auto advancedExpanded = std::make_shared<bool>(false);
    auto advancedContent = SNew(SVerticalBox).spacing(6).padding(10, 8);
    advancedContent->setVisibility(EVisibility::Collapsed);

    float currentClip = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_OpacityMaskClipValue
        ? effectiveParentProps.OpacityMaskClipValue
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.OpacityMaskClipValue : 0.5f);
    Ref<SNumberField> clipValField = SNew(SNumberField)
        .value(currentClip)
        .min(0.0f).max(1.0f);
    clipValField->type(SNumberField::EType::Float);
    clipValField->onValueChanged([state, isInstance](float val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.OpacityMaskClipValue = std::clamp(val, 0.0f, 1.0f);
            state->CurrentMaterial->Data.SetScalar("OpacityMaskClipValue", state->CurrentMaterial->Properties.OpacityMaskClipValue);
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_OpacityMaskClipValue = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool twoSidedSeparate = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_TwoSidedSeparatePass
        ? effectiveParentProps.TwoSidedSeparatePass
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.TwoSidedSeparatePass : false);
    Ref<SCheckbox> twoSidedSepCb = SNew(SCheckbox).isChecked(twoSidedSeparate);
    twoSidedSepCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.TwoSidedSeparatePass = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_TwoSidedSeparatePass = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool contactShadows = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_CastContactShadows
        ? effectiveParentProps.CastContactShadows
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.CastContactShadows : false);
    Ref<SCheckbox> contactShadowsCb = SNew(SCheckbox).isChecked(contactShadows);
    contactShadowsCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.CastContactShadows = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_CastContactShadows = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool ditheredLod = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_DitheredLOD
        ? effectiveParentProps.DitheredLOD
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.DitheredLOD : false);
    Ref<SCheckbox> ditheredLodCb = SNew(SCheckbox).isChecked(ditheredLod);
    ditheredLodCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.DitheredLOD = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_DitheredLOD = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool ditherMask = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_DitherOpacityMask
        ? effectiveParentProps.DitherOpacityMask
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.DitherOpacityMask : false);
    Ref<SCheckbox> ditherMaskCb = SNew(SCheckbox).isChecked(ditherMask);
    ditherMaskCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.DitherOpacityMask = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_DitherOpacityMask = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    *advancedContent << vSlot().autoHeight()[makePropRow("Opacity Mask Clip Value", "Advanced", clipValField,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_OpacityMaskClipValue : false,
        [state, clipValField, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_OpacityMaskClipValue = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.OpacityMaskClipValue = effectiveParentProps.OpacityMaskClipValue;
                state->CurrentMaterial->Data.SetScalar("OpacityMaskClipValue", effectiveParentProps.OpacityMaskClipValue);
                clipValField->value(effectiveParentProps.OpacityMaskClipValue);
            }
        })];
    *advancedContent << vSlot().autoHeight()[makePropRow("Two Sided Separate Pass", "Advanced", twoSidedSepCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_TwoSidedSeparatePass : false,
        [state, twoSidedSepCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_TwoSidedSeparatePass = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.TwoSidedSeparatePass = effectiveParentProps.TwoSidedSeparatePass;
                twoSidedSepCb->isChecked(effectiveParentProps.TwoSidedSeparatePass);
            }
        })];
    *advancedContent << vSlot().autoHeight()[makePropRow("Cast Contact Shadows", "Advanced", contactShadowsCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_CastContactShadows : false,
        [state, contactShadowsCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_CastContactShadows = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.CastContactShadows = effectiveParentProps.CastContactShadows;
                contactShadowsCb->isChecked(effectiveParentProps.CastContactShadows);
            }
        })];
    *advancedContent << vSlot().autoHeight()[makePropRow("Dithered LOD Transition", "Advanced", ditheredLodCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_DitheredLOD : false,
        [state, ditheredLodCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_DitheredLOD = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.DitheredLOD = effectiveParentProps.DitheredLOD;
                ditheredLodCb->isChecked(effectiveParentProps.DitheredLOD);
            }
        })];
    *advancedContent << vSlot().autoHeight()[makePropRow("Dither Opacity Mask", "Advanced", ditherMaskCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_DitherOpacityMask : false,
        [state, ditherMaskCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_DitherOpacityMask = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.DitherOpacityMask = effectiveParentProps.DitherOpacityMask;
                ditherMaskCb->isChecked(effectiveParentProps.DitherOpacityMask);
            }
        })];

    auto advancedChevron = SNew(SIcon)
        .iconName("chevron-right")
        .size(10.0f)
        .color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));

    FButtonStyle accordionBtnStyle;
    accordionBtnStyle.Normal = FBrush::Color(0.10f, 0.10f, 0.12f, 1.0f);
    accordionBtnStyle.Hovered = FBrush::Color(0.16f, 0.16f, 0.20f, 1.0f);
    accordionBtnStyle.Pressed = FBrush::Color(0.08f, 0.08f, 0.10f, 1.0f);
    accordionBtnStyle.ContentPadding = FMargin(10, 6);
    accordionBtnStyle.BorderWidth = 0.0f;
    accordionBtnStyle.CornerConfig.uniform(0.0f);

    auto advancedToggleBtn = SNew(SButton).style(accordionBtnStyle).hFill()
        [
            Engivix::UI::HStack().spacing(8).vCenter()
            .Children(
                advancedChevron,
                Engivix::UI::Label("Advanced").color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f)).bold()
            )
        ];

    advancedToggleBtn->onClicked([advancedExpanded, advancedContent, advancedChevron]() mutable {
        *advancedExpanded = !(*advancedExpanded);
        advancedContent->setVisibility(*advancedExpanded ? EVisibility::Visible : EVisibility::Collapsed);
        advancedChevron->iconName(*advancedExpanded ? "chevron-down" : "chevron-right");
    });

    // ========================================================================
    // --- Transparency Collapsible Section ---
    // ========================================================================
    auto transparencyExpanded = std::make_shared<bool>(false);
    auto transparencyContent = SNew(SVerticalBox).spacing(6).padding(10, 8);
    transparencyContent->setVisibility(EVisibility::Collapsed);

    int currentTransMode = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_TranslucencyLightingMode
        ? effectiveParentProps.TranslucencyLightingMode
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.TranslucencyLightingMode : 0);
    Ref<SComboBox> transLightingCombo = SNew(SComboBox);
    transLightingCombo->addItem("Volumetric NonDirectional");
    transLightingCombo->addItem("Volumetric Directional");
    transLightingCombo->addItem("Surface TranslucencyVolume");
    transLightingCombo->addItem("Surface ForwardShading");
    transLightingCombo->selectIndex(currentTransMode);
    transLightingCombo->onSelectionChanged([state, isInstance](int idx, const FComboBoxItem&) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.TranslucencyLightingMode = idx;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_TranslucencyLightingMode = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    float currentRefract = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_RefractionDepthBias
        ? effectiveParentProps.RefractionDepthBias
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.RefractionDepthBias : 0.0f);
    Ref<SNumberField> refractionField = SNew(SNumberField)
        .value(currentRefract);
    refractionField->type(SNumberField::EType::Float);
    refractionField->onValueChanged([state, isInstance](float val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.RefractionDepthBias = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_RefractionDepthBias = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool sepTrans = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_SeparateTranslucency
        ? effectiveParentProps.SeparateTranslucency
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.SeparateTranslucency : true);
    Ref<SCheckbox> sepTransCb = SNew(SCheckbox).isChecked(sepTrans);
    sepTransCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.SeparateTranslucency = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_SeparateTranslucency = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool disableDepth = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_DisableDepthTest
        ? effectiveParentProps.DisableDepthTest
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.DisableDepthTest : false);
    Ref<SCheckbox> disableDepthCb = SNew(SCheckbox).isChecked(disableDepth);
    disableDepthCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.DisableDepthTest = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_DisableDepthTest = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    bool writeDepth = isInstance && !state->CurrentMaterial->PropertyOverrides.bOverride_WriteDepthPass
        ? effectiveParentProps.WriteDepthPass
        : (state->CurrentMaterial ? state->CurrentMaterial->Properties.WriteDepthPass : false);
    Ref<SCheckbox> writeDepthCb = SNew(SCheckbox).isChecked(writeDepth);
    writeDepthCb->onCheckStateChanged([state, isInstance](bool val) {
        if (state->CurrentMaterial) {
            state->CurrentMaterial->Properties.WriteDepthPass = val;
            if (isInstance) state->CurrentMaterial->PropertyOverrides.bOverride_WriteDepthPass = true;
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });

    *transparencyContent << vSlot().autoHeight()[makePropRow("Translucency Lighting Mode", "Transparency", transLightingCombo,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_TranslucencyLightingMode : false,
        [state, transLightingCombo, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_TranslucencyLightingMode = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.TranslucencyLightingMode = effectiveParentProps.TranslucencyLightingMode;
                transLightingCombo->selectIndex(effectiveParentProps.TranslucencyLightingMode);
            }
        })];
    *transparencyContent << vSlot().autoHeight()[makePropRow("Refraction Depth Bias", "Transparency", refractionField,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_RefractionDepthBias : false,
        [state, refractionField, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_RefractionDepthBias = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.RefractionDepthBias = effectiveParentProps.RefractionDepthBias;
                refractionField->value(effectiveParentProps.RefractionDepthBias);
            }
        })];
    *transparencyContent << vSlot().autoHeight()[makePropRow("Separate Translucency", "Transparency", sepTransCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_SeparateTranslucency : false,
        [state, sepTransCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_SeparateTranslucency = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.SeparateTranslucency = effectiveParentProps.SeparateTranslucency;
                sepTransCb->isChecked(effectiveParentProps.SeparateTranslucency);
            }
        })];
    *transparencyContent << vSlot().autoHeight()[makePropRow("Disable Depth Test", "Transparency", disableDepthCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_DisableDepthTest : false,
        [state, disableDepthCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_DisableDepthTest = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.DisableDepthTest = effectiveParentProps.DisableDepthTest;
                disableDepthCb->isChecked(effectiveParentProps.DisableDepthTest);
            }
        })];
    *transparencyContent << vSlot().autoHeight()[makePropRow("Write Depth Pass", "Transparency", writeDepthCb,
        state->CurrentMaterial ? state->CurrentMaterial->PropertyOverrides.bOverride_WriteDepthPass : false,
        [state, writeDepthCb, effectiveParentProps](bool checked) {
            state->CurrentMaterial->PropertyOverrides.bOverride_WriteDepthPass = checked;
            if (!checked) {
                state->CurrentMaterial->Properties.WriteDepthPass = effectiveParentProps.WriteDepthPass;
                writeDepthCb->isChecked(effectiveParentProps.WriteDepthPass);
            }
        })];

    auto transparencyChevron = SNew(SIcon)
        .iconName("chevron-right")
        .size(10.0f)
        .color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));

    auto transparencyToggleBtn = SNew(SButton).style(accordionBtnStyle).hFill()
        [
            Engivix::UI::HStack().spacing(8).vCenter()
            .Children(
                transparencyChevron,
                Engivix::UI::Label("Transparency").color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f)).bold()
            )
        ];

    transparencyToggleBtn->onClicked([transparencyExpanded, transparencyContent, transparencyChevron]() mutable {
        *transparencyExpanded = !(*transparencyExpanded);
        transparencyContent->setVisibility(*transparencyExpanded ? EVisibility::Visible : EVisibility::Collapsed);
        transparencyChevron->iconName(*transparencyExpanded ? "chevron-down" : "chevron-right");
    });

    // --- Search filter listener ---
    searchBox->onTextChanged([allRows, advancedContent, advancedExpanded, advancedChevron,
                              transparencyContent, transparencyExpanded, transparencyChevron](const std::string& query) mutable {
        std::string q = query;
        std::transform(q.begin(), q.end(), q.begin(), [](unsigned char c){ return (char)::tolower(c); });
        bool anyAdvanced = false;
        bool anyTrans = false;

        for (const auto& item : *allRows) {
            if (q.empty()) {
                item.widget->setVisibility(EVisibility::Visible);
            } else {
                std::string l = item.label;
                std::transform(l.begin(), l.end(), l.begin(), [](unsigned char c){ return (char)::tolower(c); });
                bool match = (l.find(q) != std::string::npos);
                item.widget->setVisibility(match ? EVisibility::Visible : EVisibility::Collapsed);
                if (match) {
                    if (item.section == "Advanced") anyAdvanced = true;
                    if (item.section == "Transparency") anyTrans = true;
                }
            }
        }

        if (!q.empty()) {
            if (anyAdvanced) {
                *advancedExpanded = true;
                advancedContent->setVisibility(EVisibility::Visible);
                advancedChevron->iconName("chevron-down");
            }
            if (anyTrans) {
                *transparencyExpanded = true;
                transparencyContent->setVisibility(EVisibility::Visible);
                transparencyChevron->iconName("chevron-down");
            }
        }
    });

    // ========================================================================
    // --- Parameter Groups (Material Parameters & Instance Overrides) ---
    // ========================================================================
    auto paramsExpanded = std::make_shared<bool>(true);
    auto paramsContent = SNew(SVerticalBox).spacing(6).padding(10, 8);

    if (!parentAsset && state->CurrentMaterial && state->CurrentMaterial->ParentMaterial) {
        parentAsset = AssetManager::GetMaterial(state->CurrentMaterial->ParentMaterial);
    }

    std::map<std::string, MaterialParameter> displayParams;
    std::unordered_set<std::string> graphParamNames;
    if (state->MaterialGraph) {
        for (const auto& n : state->MaterialGraph->getNodes()) {
            if (n && (n->nodeType == "ScalarParameter" || n->nodeType == "VectorParameter" || n->nodeType == "Texture2DParameter" || n->nodeType == "StaticSwitchParameter") && !n->title.empty()) {
                graphParamNames.insert(n->title);
            }
        }
    }
    if (parentAsset) {
        for (const auto& [name, param] : parentAsset->Data.Parameters) {
            if (!name.starts_with("mat_")) displayParams[name] = param;
        }
    }
    if (state->CurrentMaterial) {
        for (const auto& [name, param] : state->CurrentMaterial->Data.Parameters) {
            if (name.starts_with("mat_")) continue;
            if (state->CurrentMaterial->ParentMaterial != 0 || graphParamNames.contains(name)) {
                displayParams[name] = param;
            }
        }
    }

    if (displayParams.empty()) {
        auto noParamsLbl = SNew(STextBlock)
            .text("No parameters exposed in graph")
            .color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
        *paramsContent << vSlot().autoHeight()[noParamsLbl];
    } else {
        for (auto& [paramName, param] : displayParams) {
            auto paramRow = SNew(SHorizontalBox).spacing(8);

            bool isOverridden = false;
            if (state->CurrentMaterial) {
                auto it = state->CurrentMaterial->Data.Parameters.find(paramName);
                if (it != state->CurrentMaterial->Data.Parameters.end()) {
                    isOverridden = it->second.IsOverride;
                }
            }

            Ref<SCheckbox> overrideCb = SNew(SCheckbox).isChecked(isOverridden);
            *paramRow << hSlot().autoWidth().vCenter()[overrideCb];

            Ref<STextBlock> nameLabel = SNew(STextBlock).text(paramName).color(isOverridden ? glm::vec4(0.95f, 0.95f, 0.95f, 1.0f) : glm::vec4(0.55f, 0.55f, 0.55f, 1.0f));
            *paramRow << hSlot().basis(120).vCenter()[nameLabel];

            if (param.ParamType == MaterialParameter::Type::Scalar) {
                float curVal = state->CurrentMaterial ? state->CurrentMaterial->GetScalar(paramName, param.Scalar) : param.Scalar;
                auto numField = SNew(SNumberField).value(curVal);
                numField->type(SNumberField::EType::Float);
                numField->onValueChanged([state, paramName, overrideCb, nameLabel](float val) {
                    if (state->CurrentMaterial) {
                        state->InPropertyEdit = true;
                        state->CurrentMaterial->SetScalar(paramName, val);
                        state->CurrentMaterial->Data.Parameters[paramName].IsOverride = true;
                        overrideCb->isChecked(true);
                        nameLabel->color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
                        SyncParameterToGraphNode(state, paramName, std::to_string(val));
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                        state->InPropertyEdit = false;
                    }
                });
                *paramRow << hSlot().fill().vCenter()[numField];
            } else if (param.ParamType == MaterialParameter::Type::Color || param.ParamType == MaterialParameter::Type::Vector3 || param.ParamType == MaterialParameter::Type::Vector4) {
                glm::vec4 curCol = state->CurrentMaterial ? state->CurrentMaterial->GetColor(paramName, param.Vector) : param.Vector;
                auto swatch = SNew(SBorder)
                    .backgroundColor(curCol)
                    .borderColor(glm::vec4(0, 0, 0, 0.5f))
                    .borderThickness(1.0f).widget;
                swatch->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, 22.0f));
                swatch->hFill();
                auto swatchBtn = SNew(SButton)[swatch];
                swatchBtn->hFill();
                swatchBtn->onClicked([state, paramName, swatch, curCol, overrideCb, nameLabel]() {
                    auto picker = SNew(SColorPicker)
                        .color(curCol)
                        .onColorChanged([state, paramName, swatch, overrideCb, nameLabel](const glm::vec4& col) {
                            if (state->CurrentMaterial) {
                                state->InPropertyEdit = true;
                                state->CurrentMaterial->SetColor(paramName, col);
                                state->CurrentMaterial->Data.Parameters[paramName].IsOverride = true;
                                overrideCb->isChecked(true);
                                nameLabel->color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
                                swatch->backgroundColor(col);
                                std::stringstream ss;
                                ss << col.r << "," << col.g << "," << col.b << "," << col.a;
                                SyncParameterToGraphNode(state, paramName, ss.str());
                                state->MarkDirty();
                                MaterialEditorPanel::CompileMaterial(state);
                                state->InPropertyEdit = false;
                            }
                        });
                    auto popup = SNew(SPopup)[picker];
                    glm::vec2 pos = UIApplication::get().getInputRouter()->getLastMousePosition();
                    popup->show(pos);
                    PopupManager::get().addPopup(popup).anchorPoint(pos);
                });
                *paramRow << hSlot().fill().vCenter()[swatchBtn];
            } else if (param.ParamType == MaterialParameter::Type::Texture) {
                std::string texPath = "";
                if (param.Texture) texPath = AssetManager::GetPath(param.Texture);
                std::string dName = texPath.empty() ? "None" : std::filesystem::path(texPath).stem().string();
                auto texLabel = SNew(STextBlock).text(dName)
                    .color(texPath.empty() ? glm::vec4(0.45f, 0.45f, 0.45f, 1.0f) : glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));

                auto browseBtn = SNew(SButton).style(toolBtnStyle)
                    [SNew(SIcon).iconName("folder").size(11.0f).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))];
                auto clearBtn = SNew(SButton).style(toolBtnStyle)
                    [SNew(SIcon).iconName("close").size(10.0f).color(glm::vec4(0.75f, 0.35f, 0.35f, 1.0f))];

                browseBtn->onClicked([state, paramName, texLabel, overrideCb, nameLabel, browseBtn]() {
                    auto menu = SNew(SMenu);
                    auto noneItem = SNew(SMenuItem).label("None");
                    noneItem->onClicked([state, paramName, texLabel, overrideCb, nameLabel]() mutable {
                        if (state->CurrentMaterial) {
                            state->InPropertyEdit = true;
                            state->CurrentMaterial->SetTexture(paramName, 0);
                            state->CurrentMaterial->Data.Parameters[paramName].IsOverride = true;
                            overrideCb->isChecked(true);
                            nameLabel->color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
                            texLabel->text("None");
                            texLabel->color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
                            SyncParameterToGraphNode(state, paramName, "");
                            state->MarkDirty();
                            MaterialEditorPanel::CompileMaterial(state);
                            state->InPropertyEdit = false;
                        }
                    });
                    menu->addItem(noneItem);

                    auto texAssets = AssetRegistry::GetAssetsOfType(AssetType::Texture2D);
                    for (const auto& meta : texAssets) {
                        std::string name = std::filesystem::path(meta.FilePath).stem().string();
                        auto item = SNew(SMenuItem).label(name);
                        item->onClicked([state, paramName, meta, texLabel, overrideCb, nameLabel, name]() mutable {
                            if (state->CurrentMaterial) {
                                state->InPropertyEdit = true;
                                AssetHandle handle = AssetManager::ImportAsset(meta.FilePath);
                                state->CurrentMaterial->SetTexture(paramName, handle);
                                state->CurrentMaterial->Data.Parameters[paramName].IsOverride = true;
                                overrideCb->isChecked(true);
                                nameLabel->color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
                                texLabel->text(name);
                                texLabel->color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));
                                SyncParameterToGraphNode(state, paramName, meta.FilePath);
                                state->MarkDirty();
                                MaterialEditorPanel::CompileMaterial(state);
                                state->InPropertyEdit = false;
                            }
                        });
                        menu->addItem(item);
                    }
                    menu->show(browseBtn);
                });

                clearBtn->onClicked([state, paramName, texLabel, overrideCb, nameLabel]() mutable {
                    if (state->CurrentMaterial) {
                        state->InPropertyEdit = true;
                        state->CurrentMaterial->SetTexture(paramName, 0);
                        state->CurrentMaterial->Data.Parameters[paramName].IsOverride = true;
                        overrideCb->isChecked(true);
                        nameLabel->color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
                        texLabel->text("None");
                        texLabel->color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
                        SyncParameterToGraphNode(state, paramName, "");
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                        state->InPropertyEdit = false;
                    }
                });

                auto texBorder = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.05f, 0.05f, 0.06f, 0.9f))
                    .borderColor(glm::vec4(0.2f, 0.4f, 0.7f, 0.5f))
                    .borderThickness(1.0f)
                    .cornerRadius(3.0f)
                    .padding(6, 3)
                    .heightOverride(26.0f)
                    [
                        Engivix::UI::HStack().spacing(6).vCenter()
                        .Children(
                            SNew(SIcon).iconName("image").size(12.0f).color(glm::vec4(0.4f, 0.75f, 1.0f, 1.0f)),
                            Engivix::UI::Box().grow(1.0f).vCenter().Children(texLabel),
                            browseBtn,
                            clearBtn
                        )
                    ];

                *paramRow << hSlot().fill().vCenter()[texBorder];
            } else if (param.ParamType == MaterialParameter::Type::Bool) {
                bool curVal = state->CurrentMaterial ? state->CurrentMaterial->GetBool(paramName, param.Bool) : param.Bool;
                auto cb = SNew(SCheckbox).isChecked(curVal);
                cb->onCheckStateChanged([state, paramName, overrideCb, nameLabel](bool checked) {
                    if (state->CurrentMaterial) {
                        state->InPropertyEdit = true;
                        state->CurrentMaterial->SetBool(paramName, checked);
                        state->CurrentMaterial->Data.Parameters[paramName].IsOverride = true;
                        overrideCb->isChecked(true);
                        nameLabel->color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f));
                        SyncParameterToGraphNode(state, paramName, checked ? "1" : "0");
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                        state->InPropertyEdit = false;
                    }
                });
                *paramRow << hSlot().fill().vCenter()[cb];
            }

            overrideCb->onCheckStateChanged([state, paramName, nameLabel](bool checked) {
                if (state->CurrentMaterial) {
                    state->CurrentMaterial->Data.Parameters[paramName].IsOverride = checked;
                    nameLabel->color(checked ? glm::vec4(0.95f, 0.95f, 0.95f, 1.0f) : glm::vec4(0.55f, 0.55f, 0.55f, 1.0f));
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                }
            });

            *paramsContent << vSlot().autoHeight()[paramRow];
        }
    }

    auto paramsChevron = SNew(SIcon)
        .iconName("chevron-down")
        .size(10.0f)
        .color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f));

    auto paramsToggleBtn = SNew(SButton).style(accordionBtnStyle).hFill()
        [
            Engivix::UI::HStack().spacing(8).vCenter()
            .Children(
                paramsChevron,
                Engivix::UI::Label("Parameter Groups").color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f)).bold()
            )
        ];

    paramsToggleBtn->onClicked([paramsExpanded, paramsContent, paramsChevron]() mutable {
        *paramsExpanded = !(*paramsExpanded);
        paramsContent->setVisibility(*paramsExpanded ? EVisibility::Visible : EVisibility::Collapsed);
        paramsChevron->iconName(*paramsExpanded ? "chevron-down" : "chevron-right");
    });

    return SNew(SScrollBox)
        [
            SNew(SVerticalBox)
            + vSlot().autoHeight()[searchBorder]
            + vSlot().autoHeight()[makeCategoryHeader(isInstance ? "Material Property Overrides" : "Material")]
            + vSlot().autoHeight()[propertiesSection]
            + vSlot().autoHeight()[paramsToggleBtn]
            + vSlot().autoHeight()[paramsContent]
            + vSlot().autoHeight()[advancedToggleBtn]
            + vSlot().autoHeight()[advancedContent]
            + vSlot().autoHeight()[transparencyToggleBtn]
            + vSlot().autoHeight()[transparencyContent]
        ];
}

// ============================================================================
// Node Properties Panel (Dynamic based on selection)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildNodePropertiesPanel(std::shared_ptr<MaterialEditorPanel::State> state, Ref<Engivix::UI::GraphNode> node) {
    using namespace Engivix::UI;
    if (!node || node->nodeType == "MaterialOutput") return BuildGlobalPropertiesPanel(state);

    auto container = SNew(SVerticalBox).spacing(8);

    // --- Header ---
    auto header = Engivix::UI::Border()
        .color(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f))
        .p(10, 6)
        [
            Engivix::UI::HStack().spacing(6)
            .Children(
                Engivix::UI::Icon("settings").WithStyle(Style().Size(12).Color(glm::vec4(0.5f,0.5f,0.5f,1))).vCenter(),
                Engivix::UI::Label(node->title).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f)).vCenter()
            )
        ];
    *container << vSlot().autoHeight()[header];

    // Node Properties
    auto propsBox = SNew(SVerticalBox).spacing(8).padding(8, 4);

    // If it's a Parameter node, allow renaming its Parameter Name (title)
    if (node->nodeType.find("Parameter") != std::string::npos) {
        auto paramNameRow = SNew(SHorizontalBox).spacing(8);
        *paramNameRow << hSlot().basis(120).vCenter()[SNew(STextBlock).text("Parameter Name").color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))];
        auto nameEdit = SNew(SEditableText)
            .text(node->title)
            .onTextCommitted([state, node](const std::string& val) {
                if (!val.empty() && val != node->title) {
                    if (state->CurrentMaterial) {
                        state->CurrentMaterial->Data.Parameters.erase(node->title);
                    }
                    node->title = val;
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                    if (state->PropertiesContainer) {
                        state->PropertiesContainer->setContent(BuildNodePropertiesPanel(state, node));
                    }
                }
            });
        nameEdit->hFill();
        auto nameBox = Engivix::UI::Border()
            .color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
            .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f))
            .borderThickness(1.0f)
            .cornerSpec(CornerSpec(3.0f))
            .p(6, 4)[nameEdit];
        nameBox.widget->hFill();
        nameBox.widget->heightOverride(24.0f);
        *paramNameRow << hSlot().fill().vCenter()[nameBox];
        *propsBox << vSlot().autoHeight()[paramNameRow];
    }

    // If it's a TextureSample, NormalMapSample, or Texture2DParameter, add Sampler Type & Is Normal Map controls
    if (node->nodeType == "TextureSample" || node->nodeType == "NormalMapSample" || node->nodeType == "Texture2DParameter") {
        bool isNormal = (node->nodeType == "NormalMapSample");
        auto itNorm = node->properties.find("IsNormalMap");
        if (itNorm != node->properties.end()) {
            isNormal = (itNorm->second == "true" || itNorm->second == "1");
        } else {
            auto itSt = node->properties.find("SamplerType");
            if (itSt != node->properties.end() && (itSt->second == "Normal" || itSt->second == "NormalMap")) {
                isNormal = true;
            }
        }

        // --- Is Normal Map Checkbox ---
        auto normRow = SNew(SHorizontalBox).spacing(8);
        *normRow << hSlot().basis(120).vCenter()[SNew(STextBlock).text("Is Normal Map").color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))];
        auto normCb = SNew(SCheckbox).isChecked(isNormal);
        normCb->onCheckStateChanged([state, node](bool val) {
            node->properties["IsNormalMap"] = val ? "true" : "false";
            node->properties["SamplerType"] = val ? "Normal" : "Color";
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
            if (state->PropertiesContainer) {
                state->PropertiesContainer->setContent(BuildNodePropertiesPanel(state, node));
            }
        });
        *normRow << hSlot().fill().vCenter()[normCb];
        *propsBox << vSlot().autoHeight()[normRow];

        // --- Sampler Type Dropdown ---
        auto samplerRow = SNew(SHorizontalBox).spacing(8);
        *samplerRow << hSlot().basis(120).vCenter()[SNew(STextBlock).text("Sampler Type").color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))];

        auto samplerCombo = SNew(SComboBox);
        samplerCombo->addItem("Color (sRGB)");
        samplerCombo->addItem("Linear / Data (Masks, Roughness)");
        samplerCombo->addItem("Normal Map (Tangent Space)");

        int selIdx = 0;
        if (isNormal) {
            selIdx = 2;
        } else {
            auto itSt = node->properties.find("SamplerType");
            if (itSt != node->properties.end()) {
                if (itSt->second == "Data" || itSt->second == "LinearColor" || itSt->second == "Mask" || itSt->second == "Linear") {
                    selIdx = 1;
                }
            }
        }
        samplerCombo->selectIndex(selIdx);
        samplerCombo->onSelectionChanged([state, node](int idx, const FComboBoxItem&) {
            if (idx == 2) {
                node->properties["SamplerType"] = "Normal";
                node->properties["IsNormalMap"] = "true";
            } else if (idx == 1) {
                node->properties["SamplerType"] = "Data";
                node->properties["IsNormalMap"] = "false";
            } else {
                node->properties["SamplerType"] = "Color";
                node->properties["IsNormalMap"] = "false";
            }
            state->MarkDirty();
            MaterialEditorPanel::CompileMaterial(state);
            if (state->PropertiesContainer) {
                state->PropertiesContainer->setContent(BuildNodePropertiesPanel(state, node));
            }
        });
        *samplerRow << hSlot().fill().vCenter()[samplerCombo];
        *propsBox << vSlot().autoHeight()[samplerRow];
    }

    auto addPropertyRow = [&](Engivix::UI::GraphPin* pin) {
        if (!pin) return;
        
        if (pin->name == "Code" || ((node->nodeType == "Custom" || node->nodeType == "CustomGLSL") && pin->name == "Code")) {
            auto codeCol = SNew(SVerticalBox).spacing(4);
            auto codeTitle = SNew(STextBlock).text("GLSL Expression / Function Code").fontSize(11).bold().color(glm::vec4(0.35f, 0.72f, 1.0f, 1.0f));
            *codeCol << vSlot().autoHeight()[codeTitle];

            auto edit = SNew(SEditableText)
                .text(pin->defaultValue)
                .placeholder("e.g. sin(A * 3.14159) * B")
                .onTextCommitted([state, pin, node](const std::string& val) {
                    pin->defaultValue = val;
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                });
            edit->hFill();

            auto codeBox = Engivix::UI::Border()
                .color(glm::vec4(0.04f, 0.05f, 0.07f, 0.95f))
                .borderColor(glm::vec4(0.20f, 0.45f, 0.80f, 0.75f))
                .borderThickness(1.0f)
                .cornerSpec(CornerSpec(4.0f))
                .p(8, 6)
                [edit];
            codeBox.widget->hFill();
            codeBox.widget->heightOverride(42.0f);

            auto tipLbl = SNew(STextBlock).text("Inputs available: A, B | Output: Result").fontSize(9).color(glm::vec4(0.5f, 0.5f, 0.5f, 0.8f));
            *codeCol << vSlot().autoHeight()[codeBox];
            *codeCol << vSlot().autoHeight()[tipLbl];

            *propsBox << vSlot().autoHeight()[codeCol];
            return;
        }

        auto row = SNew(SHorizontalBox).spacing(8);
        auto nameLbl = SNew(STextBlock).text(pin->name).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f));
        *row << hSlot().basis(120).vCenter()[nameLbl];
        
        if (pin->type == PinType::Float || pin->type == PinType::String || pin->type == PinType::Integer) {
            auto edit = SNew(SEditableText)
                .text(pin->defaultValue)
                .onTextCommitted([state, pin, node](const std::string& val) {
                    pin->defaultValue = val;
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                });
            edit->hFill();
            
            auto inputBox = Engivix::UI::Border()
                .color(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
                .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f))
                .borderThickness(1.0f)
                .cornerSpec(CornerSpec(3.0f))
                .p(6, 4)
                [edit];
            inputBox.widget->hFill();
            inputBox.widget->heightOverride(24.0f);
            
            *row << hSlot().fill().vCenter()[inputBox];
        } else if (pin->type == PinType::Boolean) {
            bool isChecked = (pin->defaultValue == "1" || pin->defaultValue == "true" || pin->defaultValue == "True");
            auto cb = SNew(SCheckbox).isChecked(isChecked);
            cb->onCheckStateChanged([state, pin](bool val) {
                pin->defaultValue = val ? "true" : "false";
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
            });
            *row << hSlot().fill().vCenter()[cb];
        } else if (pin->type == PinType::Vector2) {
            float vx = 0.0f, vy = 0.0f;
            if (!pin->defaultValue.empty()) {
                std::stringstream ss(pin->defaultValue);
                std::string part;
                if (std::getline(ss, part, ',')) { try { vx = std::stof(part); } catch (...) {} }
                if (std::getline(ss, part, ',')) { try { vy = std::stof(part); } catch (...) {} }
            }
            Ref<SNumberField> xField = SNew(SNumberField);
            xField->type(SNumberField::EType::Float);
            xField->value(vx);
            Ref<SNumberField> yField = SNew(SNumberField);
            yField->type(SNumberField::EType::Float);
            yField->value(vy);

            auto updateVec2 = [state, pin, xField, yField]() {
                pin->defaultValue = std::to_string(xField->getValue()) + "," + std::to_string(yField->getValue());
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
            };
            xField->onValueChanged([updateVec2](float) { updateVec2(); });
            yField->onValueChanged([updateVec2](float) { updateVec2(); });

            auto vec2Box = Engivix::UI::HStack().spacing(4)
                .Children(
                    Engivix::UI::Label("X:").color(glm::vec4(0.9f, 0.3f, 0.3f, 1.0f)).vCenter(),
                    Engivix::UI::Box().grow(1.0f).vCenter().Children(xField),
                    Engivix::UI::Label("Y:").color(glm::vec4(0.3f, 0.9f, 0.3f, 1.0f)).vCenter(),
                    Engivix::UI::Box().grow(1.0f).vCenter().Children(yField)
                );
            *row << hSlot().fill().vCenter()[vec2Box];
        } else if (pin->type == PinType::Vector3 || pin->type == PinType::Vector4 || pin->type == PinType::Color) {
            bool isVec4 = (pin->type == PinType::Vector4 || pin->type == PinType::Color);
            glm::vec4 curCol = pin->getDefaultAsColor();

            Ref<SBorder> swatchBorder = SNew(SBorder);
            swatchBorder->backgroundColor(curCol);
            swatchBorder->borderColor(glm::vec4(0, 0, 0, 0.5f));
            swatchBorder->borderThickness(1.0f);
            swatchBorder->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, 24.0f));
            swatchBorder->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Width, EConstraintType::EQ, 32.0f));

            Ref<SNumberField> xField = SNew(SNumberField);
            xField->type(SNumberField::EType::Float);
            xField->value(curCol.r);

            Ref<SNumberField> yField = SNew(SNumberField);
            yField->type(SNumberField::EType::Float);
            yField->value(curCol.g);

            Ref<SNumberField> zField = SNew(SNumberField);
            zField->type(SNumberField::EType::Float);
            zField->value(curCol.b);

            Ref<SNumberField> wField = nullptr;
            if (isVec4) {
                wField = SNew(SNumberField);
                wField->type(SNumberField::EType::Float);
                wField->value(curCol.a);
            }

            auto updateColor = [state, pin, swatchBorder, xField, yField, zField, wField, isVec4]() {
                float a = (isVec4 && wField) ? wField->getValue() : 1.0f;
                glm::vec4 newCol(xField->getValue(), yField->getValue(), zField->getValue(), a);
                pin->setDefaultFromColor(newCol);
                swatchBorder->backgroundColor(newCol);
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
            };

            xField->onValueChanged([updateColor](float) { updateColor(); });
            yField->onValueChanged([updateColor](float) { updateColor(); });
            zField->onValueChanged([updateColor](float) { updateColor(); });
            if (wField) {
                wField->onValueChanged([updateColor](float) { updateColor(); });
            }

            auto swatchBtn = SNew(SButton)[swatchBorder];
            swatchBtn->onClicked([state, pin, swatchBorder, xField, yField, zField, wField, isVec4]() {
                auto picker = SNew(SColorPicker)
                    .color(pin->getDefaultAsColor())
                    .onColorChanged([state, pin, swatchBorder, xField, yField, zField, wField, isVec4](const glm::vec4& color) {
                        pin->setDefaultFromColor(color);
                        swatchBorder->backgroundColor(color);
                        xField->value(color.r);
                        yField->value(color.g);
                        zField->value(color.b);
                        if (wField) wField->value(color.a);
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                    });
                auto popup = SNew(SPopup)[picker];
                glm::vec2 pos = UIApplication::get().getInputRouter()->getLastMousePosition();
                popup->show(pos);
                PopupManager::get().addPopup(popup).anchorPoint(pos);
            });

            auto fieldsStack = Engivix::UI::HStack().spacing(3)
                .Children(
                    Engivix::UI::Label("R:").color(glm::vec4(0.9f, 0.3f, 0.3f, 1.0f)).vCenter(),
                    Engivix::UI::Box().grow(1.0f).vCenter().Children(xField),
                    Engivix::UI::Label("G:").color(glm::vec4(0.3f, 0.9f, 0.3f, 1.0f)).vCenter(),
                    Engivix::UI::Box().grow(1.0f).vCenter().Children(yField),
                    Engivix::UI::Label("B:").color(glm::vec4(0.3f, 0.5f, 0.9f, 1.0f)).vCenter(),
                    Engivix::UI::Box().grow(1.0f).vCenter().Children(zField)
                );
            if (isVec4 && wField) {
                *fieldsStack << Engivix::UI::hSlot().autoWidth().vCenter()[Engivix::UI::Label("A:").color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))];
                *fieldsStack << Engivix::UI::hSlot().fill(1.0f).vCenter()[wField];
            }
            *fieldsStack << Engivix::UI::hSlot().autoWidth().vCenter()[swatchBtn];

            *row << hSlot().fill().vCenter()[fieldsStack];
        } else if (pin->type == PinType::Object) {
            std::string texPath = pin->defaultValue;
            std::string dName = texPath.empty() ? "None" : std::filesystem::path(texPath).stem().string();
            Ref<STextBlock> texLabel = SNew(STextBlock);
            texLabel->text(dName);
            texLabel->color(texPath.empty() ? glm::vec4(0.45f, 0.45f, 0.45f, 1.0f) : glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));

            FButtonStyle toolBtnStyle;
            toolBtnStyle.Normal = FBrush::Color(0.15f, 0.15f, 0.18f, 0.8f);
            toolBtnStyle.Hovered = FBrush::Color(0.25f, 0.25f, 0.30f, 1.0f);
            toolBtnStyle.Pressed = FBrush::Color(0.10f, 0.10f, 0.12f, 1.0f);
            toolBtnStyle.ContentPadding = FMargin(4, 2);
            toolBtnStyle.BorderWidth = 0.0f;
            toolBtnStyle.CornerConfig.uniform(2.0f);

            auto browseBtn = SNew(SButton).style(toolBtnStyle)
                [SNew(SIcon).iconName("folder").size(11.0f).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))];
            auto clearBtn = SNew(SButton).style(toolBtnStyle)
                [SNew(SIcon).iconName("close").size(10.0f).color(glm::vec4(0.75f, 0.35f, 0.35f, 1.0f))];

            browseBtn->onClicked([state, pin, texLabel, browseBtn]() {
                auto menu = SNew(SMenu);
                auto noneItem = SNew(SMenuItem).label("None");
                noneItem->onClicked([state, pin, texLabel]() mutable {
                    pin->defaultValue = "";
                    texLabel->text("None");
                    texLabel->color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                });
                menu->addItem(noneItem);

                auto texAssets = AssetRegistry::GetAssetsOfType(AssetType::Texture2D);
                for (const auto& meta : texAssets) {
                    std::string name = std::filesystem::path(meta.FilePath).stem().string();
                    auto item = SNew(SMenuItem).label(name);
                    item->onClicked([state, pin, texLabel, path = meta.FilePath, name]() mutable {
                        pin->defaultValue = path;
                        texLabel->text(name);
                        texLabel->color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                    });
                    menu->addItem(item);
                }
                menu->show(browseBtn);
            });

            clearBtn->onClicked([state, pin, texLabel]() mutable {
                pin->defaultValue = "";
                texLabel->text("None");
                texLabel->color(glm::vec4(0.45f, 0.45f, 0.45f, 1.0f));
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
            });

            auto texBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.05f, 0.05f, 0.06f, 0.9f))
                .borderColor(glm::vec4(0.2f, 0.4f, 0.7f, 0.5f))
                .borderThickness(1.0f)
                .cornerRadius(3.0f)
                .padding(6, 3)
                .heightOverride(26.0f)
                [
                    Engivix::UI::HStack().spacing(6).vCenter()
                    .Children(
                        SNew(SIcon).iconName("image").size(12.0f).color(glm::vec4(0.4f, 0.75f, 1.0f, 1.0f)),
                        Engivix::UI::Box().grow(1.0f).vCenter().Children(texLabel),
                        browseBtn,
                        clearBtn
                    )
                ];

            texBorder->onDrop([state, pin, texLabel](const FDragDropEvent& event) {
                if (event.operation && event.operation->getTag() == "Asset") {
                    std::string assetPath = event.operation->getPayload<std::string>();
                    pin->defaultValue = assetPath;
                    texLabel->text(std::filesystem::path(assetPath).stem().string());
                    texLabel->color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f));
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                    return true;
                }
                return false;
            });

            *row << hSlot().fill().vCenter()[texBorder];
        } else {
            *row << hSlot().fill().vCenter()[Engivix::UI::Label("...").color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))];
        }
        *propsBox << vSlot().autoHeight()[row];
    };

    if (node->nodeType.find("Constant") != std::string::npos || node->nodeType.find("Parameter") != std::string::npos) {
        if (auto p = node->findOutputPin("Value")) addPropertyRow(p);
        if (auto p = node->findOutputPin("Texture")) addPropertyRow(p);
        if (auto p = node->findInputPin("Default")) addPropertyRow(p);
    } else {
        for (auto& pin : node->inputPins) {
            if (!pin->isConnected()) addPropertyRow(pin.get());
        }
    }

    *container << vSlot().autoHeight()[propsBox];

    return SNew(SScrollBox)[container];
}

// ============================================================================
// UE5-Style Toolbar
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildToolbar(std::shared_ptr<MaterialEditorPanel::State> state) {
    using namespace Engivix::UI;

    // Get material name from file path
    std::string materialName = "NewMaterial";
    if (!state->CurrentFilePath.empty()) {
        materialName = std::filesystem::path(state->CurrentFilePath).stem().string();
    }

    auto toolbarBg = glm::vec4(0.12f, 0.12f, 0.14f, 1.0f);

    // UE5-style toolbar buttons with icons
    auto saveBtn = Engivix::UI::Button().text("Save").onClicked([state]() { MaterialEditorPanel::SaveMaterial(state); });
    auto applyBtn = Engivix::UI::Button().text("Apply").onClicked([state]() { MaterialEditorPanel::CompileMaterial(state); });
    auto undoBtn = Engivix::UI::Button().text("Undo").onClicked([state]() {
        if (auto pGraph = state->GraphPanel.lock()) {
            Engivix::CommandHistory::Undo();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });
    auto redoBtn = Engivix::UI::Button().text("Redo").onClicked([state]() {
        if (auto pGraph = state->GraphPanel.lock()) {
            Engivix::CommandHistory::Redo();
            MaterialEditorPanel::CompileMaterial(state);
        }
    });
    auto searchBtn = Engivix::UI::Button().text("Search").onClicked([state]() {
        auto panel = state->GraphPanel.lock();
        if (!panel) return;
        if (!state->ActionMenu) {
            state->ActionMenu = SNew(Engivix::UI::SGraphActionMenu);
        }
        auto actionMenu = state->ActionMenu;
        const auto& defs = NodeRegistry<MaterialDomain>::Get().GetDefinitions();
        std::vector<Engivix::UI::FGraphAction> actions;
        for (const auto& def : defs)
            actions.push_back({def.TypeName, def.Category, def.DisplayName, def.DisplayName, def.Icon, ""});
        actionMenu->setTitle("All Actions");
        actionMenu->setActions(actions, [panel, state](const Engivix::UI::FGraphAction& action) {
            auto node = NodeRegistry<MaterialDomain>::Get().CreateNode(action.id);
            if (node.get() != nullptr) {
                auto graph = state->MaterialGraph;
                if (graph) {
                    graph->addNode(node);
                    panel->syncNodeWidgets();
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                }
            }
        });
        auto pos = Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition();
        actionMenu->show(pos);
    });
    
    // Compile button (orange like UE5)
    auto compileBtn = SNew(SButton).text("Compile").onClicked([state]() { 
        MaterialEditorPanel::CompileMaterial(state); 
    });

    return Engivix::UI::Border()
        .color(toolbarBg)
        .p(4, 4)
        [
            Engivix::UI::HStack().spacing(4)
            .Children(
                // Left side - Save, Apply buttons
                Engivix::UI::Box().autoWidth().vCenter().Children(saveBtn),
                Engivix::UI::Box().autoWidth().vCenter().Children(applyBtn),

                // Separator
                Engivix::UI::Border().color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f)).w(1.0f).h(20.0f),

                // Undo/Redo buttons
                Engivix::UI::Box().autoWidth().vCenter().Children(undoBtn),
                Engivix::UI::Box().autoWidth().vCenter().Children(redoBtn),

                // Separator
                Engivix::UI::Border().color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f)).w(1.0f).h(20.0f),

                // Search
                Engivix::UI::Box().autoWidth().vCenter().Children(searchBtn),

                // Separator
                Engivix::UI::Border().color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f)).w(1.0f).h(20.0f),

                // Graph navigation breadcrumb
                Engivix::UI::Label(materialName + " > Material Graph").color(glm::vec4(0.75f, 0.75f, 0.8f, 1.0f)).vCenter(),

                // Spacer to push compile to right
                Engivix::UI::Spacer().fill(1.0f),

                // Compile (right side, prominent)
                Engivix::UI::Box().autoWidth().vCenter().Children(compileBtn)
            )
        ];
}

// ============================================================================
// UE5-Style Stats Panel (Bottom Bar)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildStatsPanel(std::shared_ptr<MaterialEditorPanel::State> state) {
    using namespace Engivix::UI;

    auto statsColor = glm::vec4(0.6f, 0.6f, 0.6f, 1.0f);
    auto statsBg = glm::vec4(0.1f, 0.1f, 0.12f, 1.0f);

    return Engivix::UI::Border()
        .color(statsBg)
        .p(6, 4)
        [
            Engivix::UI::HStack().spacing(16)
            .Children(
                // Tab bar (Stats | Substrate)
                Engivix::UI::Label("Stats").color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f)).vCenter(),
                Engivix::UI::Border().color(glm::vec4(0.2f, 0.2f, 0.22f, 1.0f)).w(1.0f).h(16.0f),
                Engivix::UI::Label("Substrate").color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)).vCenter(),

                // Spacer
                Engivix::UI::Spacer().grow(1.0f),

                // Stats info
                Engivix::UI::Label("Instructions: " + std::to_string(state->InstructionCount)).color(statsColor).vCenter(),
                Engivix::UI::Label("Textures: " + std::to_string(state->TextureCount)).color(statsColor).vCenter(),
                Engivix::UI::Label("Samplers: " + std::to_string(state->SamplerCount)).color(statsColor).vCenter()
            )
        ];
}

// ============================================================================
// Main Graph Canvas (with watermark + zoom indicator)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildGraphCanvas(std::shared_ptr<MaterialEditorPanel::State> state) {
    using namespace Engivix::UI;
    auto s = state;

    if (!state->CurrentMaterial) state->CurrentMaterial = CreateRef<MaterialAsset>();

    // For Material Instances: do NOT add MaterialOutput and show instance info banner
    if (state->CurrentMaterial && state->CurrentMaterial->ParentMaterial != 0) {
        std::string pPath = AssetManager::GetPath(state->CurrentMaterial->ParentMaterial);
        std::string pName = pPath.empty() ? "None" : std::filesystem::path(pPath).stem().string();

        FButtonStyle instanceBtnStyle;
        instanceBtnStyle.Normal = FBrush::Color(0.18f, 0.35f, 0.65f, 0.9f);
        instanceBtnStyle.Hovered = FBrush::Color(0.25f, 0.45f, 0.80f, 1.0f);
        instanceBtnStyle.Pressed = FBrush::Color(0.14f, 0.28f, 0.52f, 1.0f);
        instanceBtnStyle.ContentPadding = FMargin(14, 8);
        instanceBtnStyle.CornerConfig.uniform(4.0f);

        auto openParentBtn = SNew(SButton).style(instanceBtnStyle)
            [
                Engivix::UI::HStack().spacing(8).vCenter()
                .Children(
                    SNew(SIcon).iconName("layers").size(14.0f).color(glm::vec4(1.0f)),
                    Engivix::UI::Label("Open Parent Material (" + pName + ")").bold().color(glm::vec4(1.0f))
                )
            ];
        openParentBtn->onClicked([state, pPath]() {
            if (!pPath.empty() && state->Editor) {
                MaterialEditorPanel::OpenAsset(state->Editor, pPath);
            }
        });

        auto card = SNew(SVerticalBox).spacing(12)
            + vSlot().autoHeight().hCenter()[
                SNew(SIcon).iconName("layers").size(52.0f).color(glm::vec4(0.35f, 0.65f, 1.0f, 0.8f))
            ]
            + vSlot().autoHeight().hCenter()[
                SNew(STextBlock).text("Material Instance").fontSize(18).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
            ]
            + vSlot().autoHeight().hCenter()[
                SNew(STextBlock).text("This material instance inherits its shader and nodes from its parent:").fontSize(12).color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f))
            ]
            + vSlot().autoHeight().hCenter()[
                openParentBtn
            ]
            + vSlot().autoHeight().hCenter()[
                SNew(STextBlock).text("To override parameters, check the boxes in the 'Parameter Groups' panel on the left.").fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.5f, 0.85f))
            ];

        auto centerBg = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
            .hFill().vFill()
            [
                SNew(SBox).hCenter().vCenter().setContent(card)
            ];

        return centerBg;
    }

    if (!state->MaterialGraph) state->MaterialGraph = CreateRef<Graph>();
    if (!state->Compiler) state->Compiler = std::make_shared<MaterialGraphCompiler>(state->CurrentMaterial);
    if (!state->ActionMenu) state->ActionMenu = SNew(SGraphActionMenu);

    bool hasOutput = false;
    for (auto& n : state->MaterialGraph->getNodes()) {
        if (n->nodeType == "MaterialOutput") { hasOutput = true; break; }
    }
    if (!hasOutput) {
        try {
            auto node = NodeRegistry<MaterialDomain>::Get().CreateNode("MaterialOutput");
            if (node.get() != nullptr) {
                node->position = {200, 100};
                state->MaterialGraph->addNode(node);
                
                // Reconstruct TextureSample if AlbedoMap exists (from "Convert to Material" etc)
                AssetHandle albedoMap = (state->CurrentMaterial && state->CurrentMaterial->HasParameter("AlbedoMap"))
                    ? state->CurrentMaterial->GetTexture("AlbedoMap") : AssetHandle(0);
                if (albedoMap) {
                    auto texNode = NodeRegistry<MaterialDomain>::Get().CreateNode("TextureSample");
                    if (texNode) {
                        texNode->position = {-100, 100};
                        state->MaterialGraph->addNode(texNode);
                        if (auto texPin = texNode->findInputPin("Texture")) {
                            texPin->defaultValue = AssetManager::GetPath(albedoMap);
                        }
                        if (auto outPin = texNode->findOutputPin("RGBA")) {
                            if (auto inPin = node->findInputPin("BaseColor")) {
                                state->MaterialGraph->addLink(outPin, inPin);
                            }
                        }
                    }
                }
            }
        } catch (...) {
            ENG_CORE_ERROR("Failed to create MaterialOutput node");
        }
    }

    auto graphPanel = SNew(SGraphPanel);
    graphPanel->setGraph(state->MaterialGraph);
    graphPanel->nodePasteFactory([](const std::string& type, const glm::vec2& pos) {
        auto node = NodeRegistry<MaterialDomain>::Get().CreateNode(type);
        if (node) node->position = pos;
        return node;
    });

    // Per-editor-instance graph undo (stored in State)
        
    // UE5-style watermark and zoom indicator
    graphPanel->watermarkText("MATERIAL");
    graphPanel->watermarkColor({1.0f, 1.0f, 1.0f, 0.04f});
    graphPanel->showZoomIndicator(true);

    auto graphPtr = state->MaterialGraph;
    Ref<SGraphPanel> pGraphPanel = graphPanel;

    // Store reference for toolbar Search button
    state->GraphPanel = pGraphPanel;

    // Live update: Recompile automatically when the graph changes (nodes added, linked, properties edited)
    pGraphPanel->onGraphChanged([state]() {
        MaterialEditorPanel::CompileMaterial(state);
    });

    pGraphPanel->onContextMenu([pGraphPanel, state](const glm::vec2& graphPos) {
        auto screenPos = UIApplication::get().getInputRouter()->getLastMousePosition();
        auto selected = pGraphPanel->getSelectedNodes();
        if (!selected.empty()) {
            // Spawn Context Menu Popup for selection
            auto menuBox = SNew(SVerticalBox).spacing(4).padding(4);
            
            // Cut
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Cut").onClicked([pGraphPanel]() {
                    pGraphPanel->cutSelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            // Copy
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Copy").onClicked([pGraphPanel]() {
                    pGraphPanel->copySelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            // Duplicate
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Duplicate").onClicked([pGraphPanel]() {
                    pGraphPanel->duplicateSelectedNodes();
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            // Delete
            *menuBox << vSlot().autoHeight()[
                SNew(SButton).text("Delete").onClicked([pGraphPanel, state]() {
                    pGraphPanel->deleteSelectedNodes();
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                    PopupManager::get().dismissOpenPopups();
                })
            ];
            
            auto popupBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f))
                .borderColor(glm::vec4(0.3f, 0.3f, 0.33f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(4)
                [menuBox];

            auto popup = SNew(SPopup)[popupBorder];
            popup->show(screenPos);
            PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
        } else {
            // Spawn Background Action Menu directly
            if (!state->ActionMenu) {
                state->ActionMenu = SNew(SGraphActionMenu);
            }
            auto actionMenu = state->ActionMenu;
            const auto& defs = NodeRegistry<MaterialDomain>::Get().GetDefinitions();
            std::vector<FGraphAction> actions;
            for (const auto& def : defs) {
                actions.push_back({def.TypeName, def.Category, def.DisplayName, def.DisplayName, def.Icon, ""});
            }
            actionMenu->setTitle("All Actions");
            actionMenu->setActions(actions, [pGraphPanel, state](const FGraphAction& action) {
                auto node = NodeRegistry<MaterialDomain>::Get().CreateNode(action.id);
                if (node.get() != nullptr) {
                    node->position = pGraphPanel->screenToGraphPos(
                        UIApplication::get().getInputRouter()->getLastMousePosition());
                    auto g = pGraphPanel->getGraph();
                    if (g) {
                        if (node->nodeType.find("Parameter") != std::string::npos) {
                            std::string baseTitle = node->title.empty() ? node->nodeType : node->title;
                            std::unordered_set<std::string> existingTitles;
                            for (const auto& existing : g->getNodes()) {
                                if (existing) existingTitles.insert(existing->title);
                            }
                            if (existingTitles.contains(baseTitle)) {
                                int idx = 1;
                                while (existingTitles.contains(baseTitle + "_" + std::to_string(idx))) {
                                    idx++;
                                }
                                node->title = baseTitle + "_" + std::to_string(idx);
                            }
                        }
                        g->addNode(node);
                        pGraphPanel->syncNodeWidgets();
                        for (auto& w : pGraphPanel->getNodeWidgets()) {
                            if (w && w->getNode().get() == node.get()) {
                                pGraphPanel->selectNode(w, false);
                                break;
                            }
                        }
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                    }
                }
            });
            actionMenu->show(screenPos);
        }
    });

    // Content Browser Drag & Drop -> spawn TextureSample node
    graphPanel->onDrop([state, pGraphPanel](const FDragDropEvent& event, const glm::vec2& graphPos) -> bool {
        if (event.operation && event.operation->getTag() == "Asset") {
            std::string assetPath = event.operation->getPayload<std::string>();
            auto ext = std::filesystem::path(assetPath).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return (char)::tolower(c); });
            AssetMetadata meta;
            bool isTexture = (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".hdr" || ext == ".exr") ||
                             (AssetRegistry::GetAssetData(assetPath, meta) && meta.Type == AssetType::Texture2D);
            if (isTexture) {
                std::string pathLower = assetPath;
                std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), [](unsigned char c) { return (char)::tolower(c); });
                bool isNormalMap = (pathLower.find("normal") != std::string::npos ||
                                    pathLower.find("_norm") != std::string::npos ||
                                    pathLower.find("_n.") != std::string::npos ||
                                    pathLower.find("_nrm") != std::string::npos);

                auto node = NodeRegistry<MaterialDomain>::Get().CreateNode(isNormalMap ? "NormalMapSample" : "TextureSample");
                if (node) {
                    node->position = graphPos;
                    if (isNormalMap) {
                        node->properties["IsNormalMap"] = "true";
                        node->properties["SamplerType"] = "Normal";
                    }
                    if (auto* texPin = node->findInputPin("Texture")) {
                        texPin->defaultValue = assetPath;
                    }
                    auto g = pGraphPanel->getGraph();
                    if (g) {
                        g->addNode(node);
                        pGraphPanel->syncNodeWidgets();
                        for (auto& w : pGraphPanel->getNodeWidgets()) {
                            if (w && w->getNode().get() == node.get()) {
                                pGraphPanel->selectNode(w, false);
                                break;
                            }
                        }
                        state->MarkDirty();
                        MaterialEditorPanel::CompileMaterial(state);
                        return true;
                    }
                }
            }
        }
        return false;
    });

    // Quick node spawn keys (1-4 for Constants, M for Multiply, A for Add, T for TextureSample, L for Lerp, etc.)
    graphPanel->onQuickSpawn([state, pGraphPanel](EKeys key, const glm::vec2& graphPos) -> bool {
        std::string nodeType;
        if (key == EKeys::D1) nodeType = "ConstantFloat";
        else if (key == EKeys::D2) nodeType = "Constant2Vector";
        else if (key == EKeys::D3) nodeType = "Constant3Vector";
        else if (key == EKeys::D4) nodeType = "Constant4Vector";
        else if (key == EKeys::M) nodeType = "Multiply";
        else if (key == EKeys::A) nodeType = "Add";
        else if (key == EKeys::D) nodeType = "Divide";
        else if (key == EKeys::S) nodeType = "ScalarParameter";
        else if (key == EKeys::T) nodeType = "TextureSample";
        else if (key == EKeys::L) nodeType = "Lerp";
        else if (key == EKeys::V) nodeType = "VectorParameter";
        else if (key == EKeys::U) nodeType = "TextureCoordinate";
        else if (key == EKeys::N) nodeType = "Normalize";
        else if (key == EKeys::P) nodeType = "Panner";
        else if (key == EKeys::O) nodeType = "OneMinus";
        else if (key == EKeys::F) nodeType = "Fresnel";
        else if (key == EKeys::C) nodeType = "ComponentMask";

        if (nodeType.empty()) return false;
        auto node = NodeRegistry<MaterialDomain>::Get().CreateNode(nodeType);
        if (node) {
            node->position = graphPos;
            auto g = pGraphPanel->getGraph();
            if (g) {
                if (node->nodeType.find("Parameter") != std::string::npos) {
                    std::string baseTitle = node->title.empty() ? node->nodeType : node->title;
                    std::unordered_set<std::string> existingTitles;
                    for (const auto& existing : g->getNodes()) {
                        if (existing) existingTitles.insert(existing->title);
                    }
                    if (existingTitles.contains(baseTitle)) {
                        int idx = 1;
                        while (existingTitles.contains(baseTitle + "_" + std::to_string(idx))) {
                            idx++;
                        }
                        node->title = baseTitle + "_" + std::to_string(idx);
                    }
                }
                g->addNode(node);
                pGraphPanel->syncNodeWidgets();
                for (auto& w : pGraphPanel->getNodeWidgets()) {
                    if (w && w->getNode().get() == node.get()) {
                        pGraphPanel->selectNode(w, false);
                        break;
                    }
                }
                state->MarkDirty();
                MaterialEditorPanel::CompileMaterial(state);
                return true;
            }
        }
        return false;
    });

    // Wire dropped on empty canvas -> Drag to Spawn
    graphPanel->onConnectionDroppedOnCanvas([state, pGraphPanel](Ref<SGraphPin> pinWidget, const glm::vec2& screenPos, const glm::vec2& graphPos) {
        if (!pinWidget || !pinWidget->getPin()) return;
        GraphPin* pin = pinWidget->getPin();

        if (!state->ActionMenu) {
            state->ActionMenu = SNew(SGraphActionMenu);
        }
        auto actionMenu = state->ActionMenu;
        const auto& defs = NodeRegistry<MaterialDomain>::Get().GetDefinitions();
        std::vector<FGraphAction> actions;
        for (const auto& def : defs) {
            actions.push_back({def.TypeName, def.Category, def.DisplayName, def.DisplayName, def.Icon, ""});
        }

        actionMenu->setTitle("Actions for " + pin->name);
        actionMenu->setActions(actions, [state, pGraphPanel, graphPos, pin](const FGraphAction& action) {
            auto node = NodeRegistry<MaterialDomain>::Get().CreateNode(action.id);
            if (node) {
                node->position = graphPos;
                auto g = pGraphPanel->getGraph();
                if (g) {
                    g->addNode(node);
                    if (pin->direction == PinDirection::Output) {
                        for (auto& inPin : node->inputPins) {
                            if (GraphPin::areTypesCompatible(pin->type, inPin->type)) {
                                g->addLink(pin, inPin.get());
                                break;
                            }
                        }
                    } else {
                        for (auto& outPin : node->outputPins) {
                            if (GraphPin::areTypesCompatible(outPin->type, pin->type)) {
                                g->addLink(outPin.get(), pin);
                                break;
                            }
                        }
                    }
                    pGraphPanel->syncNodeWidgets();
                    for (auto& w : pGraphPanel->getNodeWidgets()) {
                        if (w && w->getNode().get() == node.get()) {
                            pGraphPanel->selectNode(w, false);
                            break;
                        }
                    }
                    state->MarkDirty();
                    MaterialEditorPanel::CompileMaterial(state);
                }
            }
        });
        actionMenu->show(screenPos);
    });

    return graphPanel;
}

// ============================================================================
// UE5-Style Material Preview Viewport Toolbar (Primitives, Grid, Realtime, Reset)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildPreviewToolbar(std::shared_ptr<MaterialEditorPanel::State> state) {
    using namespace Engivix::UI;
    if (!state->PreviewWidget) return SNew(SBox);

    auto makeBtn = [state](const std::string& iconName, const std::string& tooltip, bool isActive, std::function<void()> onClick) {
        auto icon = SNew(SIcon).iconName(iconName, 16);
        icon->setWidthOverride(14.0f);
        icon->setHeightOverride(14.0f);
        icon->color(isActive ? glm::vec4(1.0f, 1.0f, 1.0f, 1.0f) : glm::vec4(0.65f, 0.65f, 0.70f, 0.85f));

        auto btn = SNew(SButton)
            .padding(FMargin(4.0f, 3.0f))
            .tooltip(tooltip)
            .color(isActive ? glm::vec4(0.18f, 0.42f, 0.78f, 0.9f) : glm::vec4(0.12f, 0.12f, 0.15f, 0.6f))
            .onClicked([state, onClick]() {
                onClick();
                if (state->PreviewToolbarContainer) {
                    state->PreviewToolbarContainer->setContent(BuildPreviewToolbar(state));
                }
                if (state->PreviewWidget) {
                    state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            })
            [ icon.widget ];
        return btn.widget;
    };

    auto prim = state->PreviewWidget->getPreviewPrimitive();

    auto sphereBtn = makeBtn("circle", "Sphere", prim == EPreviewPrimitiveType::Sphere, [state]() {
        state->PreviewWidget->setPreviewPrimitive(EPreviewPrimitiveType::Sphere);
    });
    auto cubeBtn = makeBtn("box", "Cube", prim == EPreviewPrimitiveType::Cube, [state]() {
        state->PreviewWidget->setPreviewPrimitive(EPreviewPrimitiveType::Cube);
    });
    auto cylinderBtn = makeBtn("cylinder", "Cylinder", prim == EPreviewPrimitiveType::Cylinder, [state]() {
        state->PreviewWidget->setPreviewPrimitive(EPreviewPrimitiveType::Cylinder);
    });
    auto planeBtn = makeBtn("square", "Plane", prim == EPreviewPrimitiveType::Plane, [state]() {
        state->PreviewWidget->setPreviewPrimitive(EPreviewPrimitiveType::Plane);
    });
    auto torusBtn = makeBtn("donut", "Torus", prim == EPreviewPrimitiveType::Torus, [state]() {
        state->PreviewWidget->setPreviewPrimitive(EPreviewPrimitiveType::Torus);
    });

    auto client = state->PreviewWidget->getClient();
    auto curViewMode = client ? client->GetViewMode() : AssetViewportClient::EViewportViewMode::Lit;
    std::string vmIcon = (curViewMode == AssetViewportClient::EViewportViewMode::Lit) ? "sun" :
                         (curViewMode == AssetViewportClient::EViewportViewMode::Unlit) ? "eye" :
                         (curViewMode == AssetViewportClient::EViewportViewMode::Wireframe) ? "layers" : "zap";
    std::string vmTooltip = (curViewMode == AssetViewportClient::EViewportViewMode::Lit) ? "View Mode: Lit (Click to cycle)" :
                            (curViewMode == AssetViewportClient::EViewportViewMode::Unlit) ? "View Mode: Unlit (Click to cycle)" :
                            (curViewMode == AssetViewportClient::EViewportViewMode::Wireframe) ? "View Mode: Wireframe (Click to cycle)" :
                            "View Mode: Shader Complexity (Click to cycle)";

    auto viewModeBtn = makeBtn(vmIcon, vmTooltip, curViewMode != AssetViewportClient::EViewportViewMode::Lit, [state, client, curViewMode]() {
        if (!client) return;
        if (curViewMode == AssetViewportClient::EViewportViewMode::Lit)
            client->SetViewMode(AssetViewportClient::EViewportViewMode::Unlit);
        else if (curViewMode == AssetViewportClient::EViewportViewMode::Unlit)
            client->SetViewMode(AssetViewportClient::EViewportViewMode::Wireframe);
        else if (curViewMode == AssetViewportClient::EViewportViewMode::Wireframe)
            client->SetViewMode(AssetViewportClient::EViewportViewMode::Complexity);
        else
            client->SetViewMode(AssetViewportClient::EViewportViewMode::Lit);
    });

    auto gridBtn = makeBtn("grid", "Toggle Floor Grid", state->PreviewWidget->isGridEnabled(), [state]() {
        state->PreviewWidget->toggleGrid();
    });

    auto animBtn = makeBtn("rotate-cw", "Toggle Turntable Realtime", state->PreviewWidget->isAnimateEnabled(), [state]() {
        state->PreviewWidget->toggleAnimate();
    });

    auto resetBtn = makeBtn("rotate-ccw", "Reset Camera View", false, [state]() {
        state->PreviewWidget->resetCamera();
    });

    auto sep1 = SNew(SBox).w(1.0f).h(14.0f).backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 0.7f));
    auto sep2 = SNew(SBox).w(1.0f).h(14.0f).backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 0.7f));

    auto toolbarBox = SNew(SHorizontalBox).spacing(2)
        + hSlot().autoWidth().vCenter()[sphereBtn]
        + hSlot().autoWidth().vCenter()[cubeBtn]
        + hSlot().autoWidth().vCenter()[cylinderBtn]
        + hSlot().autoWidth().vCenter()[planeBtn]
        + hSlot().autoWidth().vCenter()[torusBtn]
        + hSlot().autoWidth().vCenter()[sep1]
        + hSlot().autoWidth().vCenter()[viewModeBtn]
        + hSlot().autoWidth().vCenter()[gridBtn]
        + hSlot().autoWidth().vCenter()[animBtn]
        + hSlot().autoWidth().vCenter()[sep2]
        + hSlot().autoWidth().vCenter()[resetBtn];

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 0.85f))
        .padding(FMargin(3.0f, 2.0f))
        [ toolbarBox.widget ];
}

// ============================================================================
// Build Full Material Editor (UE5-style layout)
// ============================================================================
static Ref<Engivix::UI::SWidget> BuildEditorContent(std::shared_ptr<MaterialEditorPanel::State> state) {
    using namespace Engivix::UI;

    auto toolbar = BuildToolbar(state);
    auto graphCanvas = BuildGraphCanvas(state);
    
    if (!state->PreviewWidget) {
        state->PreviewWidget = CreateRef<SMaterialPreview>();
        state->PreviewWidget->previewSize(512); // Higher internal render resolution
        state->PreviewWidget->setPreviewPrimitive(EPreviewPrimitiveType::Sphere);
    }
    state->PreviewWidget->hFill().vFill();

    if (state->CurrentMaterial) {
        state->PreviewWidget->material(ToRuntimeMaterial(*state->CurrentMaterial));
        if (state->PreviewWidget->getClient() && state->CurrentMaterial->ShaderHandle != 0) {
            state->PreviewWidget->getClient()->shaderHandle(state->CurrentMaterial->ShaderHandle);
        }
    }

    if (!state->PreviewToolbarContainer) {
        state->PreviewToolbarContainer = SNew(SBox);
    }
    state->PreviewToolbarContainer->setContent(BuildPreviewToolbar(state));

    auto previewOverlay = SNew(SOverlay)
        + oSlot().content(state->PreviewWidget)
        + oSlot().hAlign(HAlign::Right).vAlign(VAlign::Top).padding(6.0f)[state->PreviewToolbarContainer];

    auto previewBox = SNew(SBox).hFill().heightOverride(220);
    previewBox->backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 1.0f));
    previewBox->padding(0);
    previewBox->setContent(previewOverlay);

    auto previewSeparator = SNew(SBox).hFill().heightOverride(1);
    previewSeparator->backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f));

    auto previewPanel = SNew(SVerticalBox)
        + vSlot().autoHeight()[previewBox]
        + vSlot().autoHeight()[previewSeparator];

    if (!state->PropertiesContainer) {
        state->PropertiesContainer = SNew(SBox);
    }
    state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));

    auto statsPanel = BuildStatsPanel(state);

    // Hook up selection change
    if (auto panel = dynamic_pointer_cast<SGraphPanel>(graphCanvas)) {
        panel->onSelectionChanged([state](const std::vector<Ref<Engivix::UI::SGraphNode>>& nodes) {
            if (nodes.empty()) {
                state->PropertiesContainer->setContent(BuildGlobalPropertiesPanel(state));
            } else if (nodes.size() == 1) {
                state->PropertiesContainer->setContent(BuildNodePropertiesPanel(state, nodes[0]->getNode()));
            } else {
                state->PropertiesContainer->setContent(SNew(STextBlock).text("Multiple Nodes Selected").color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)));
            }
        });
    }

    auto leftSidebar = SNew(SVerticalBox)
        + vSlot().autoHeight()[previewPanel]
        + vSlot().fill()[state->PropertiesContainer];

    // Main layout: Toolbar on top, then splitter (Properties | Graph Canvas), stats at bottom
    auto mainContent = SNew(SVerticalBox)
        + vSlot().autoHeight()[toolbar]
        + vSlot().fill()[
            SNew(SSplitter).orientation(ESplitDirection::Horizontal)
            + sSlot().fill(0.22f)[
                SNew(SBorder)
                    .backgroundColor(glm::vec4(0.1f, 0.1f, 0.12f, 1.0f))
                    .padding(0)
                    [leftSidebar]
            ]
            + sSlot().fill(0.78f)[graphCanvas]
        ]
        + vSlot().autoHeight()[statsPanel];

    MaterialEditorPanel::CompileMaterial(state);

    return mainContent;
}

Ref<Engivix::UI::SWidget> MaterialEditorPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
    state->Editor = editor;
    return BuildEditorContent(state);
}

void MaterialEditorPanel::ShowInTab(std::shared_ptr<State> state, EditorUI* editor) {
    using namespace Engivix::UI;
    if (!editor) { ENG_CORE_ERROR("ShowInTab: editor is null"); return; }

    auto mainNode = editor->GetState().MainDockNode.lock();
    if (!mainNode) { ENG_CORE_ERROR("ShowInTab: MainDockNode is null"); return; }

    std::string tabId = "MaterialEditorTab_" + state->CurrentFilePath;
    if (auto existing = mainNode->findTabById(tabId)) {
        ENG_CORE_INFO("ShowInTab: Found existing tab, re-adding");
        mainNode->addTab(existing, true);
        return;
    }

    ENG_CORE_INFO("ShowInTab: Building editor content...");
    auto content = Build(state, editor);
    
    // Get material name for tab title
    std::string tabTitle = "Material Editor";
    if (!state->CurrentFilePath.empty()) {
        tabTitle = std::filesystem::path(state->CurrentFilePath).stem().string();
    }
    
    ENG_CORE_INFO("ShowInTab: Creating dock tab...");
    auto tab = SNew(SDockTab).tabId(tabId).title(tabTitle).icon("palette").content(content).majorTab(true).widget;
    tab->setDirty(state->IsDirty);
    state->DockTab = tab;
    tab->onClosed([filePath = state->CurrentFilePath](Ref<Engivix::UI::SDockTab>) {
        MaterialEditorPanel::CloseAsset(filePath);
    });
    ENG_CORE_INFO("ShowInTab: Adding tab to dock...");
    mainNode->addTab(tab, true);
    ENG_CORE_INFO("ShowInTab: Done");
}

void MaterialEditorPanel::CloseAsset(const std::string& filePath) {
    auto it = s_ActiveEditors.find(filePath);
    if (it != s_ActiveEditors.end()) {
        if (auto& state = it->second) {
            state->Editor = nullptr;
            state->MaterialGraph = nullptr;
            state->CurrentMaterial = nullptr;
            state->Compiler = nullptr;
            state->PropertiesContainer = nullptr;
            state->PreviewWidget = nullptr;
            state->PreviewToolbarContainer = nullptr;
            state->ActionMenu = nullptr;
        }
        s_ActiveEditors.erase(it);
        ENG_CORE_INFO("[MaterialEditorPanel] Closed editor and released state for: {}", filePath);
    }
}

void MaterialEditorPanel::ClearActiveEditors() {
    for (auto& [path, state] : s_ActiveEditors) {
        if (state) {
            state->Editor = nullptr;
            state->MaterialGraph = nullptr;
            state->CurrentMaterial = nullptr;
            state->Compiler = nullptr;
            state->PropertiesContainer = nullptr;
            state->PreviewWidget = nullptr;
            state->PreviewToolbarContainer = nullptr;
            state->ActionMenu = nullptr;
        }
    }
    s_ActiveEditors.clear();
    ENG_CORE_INFO("[MaterialEditorPanel] Cleared all active editors");
}

void MaterialEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
    if (s_ActiveEditors.find(filePath) != s_ActiveEditors.end()) {
        ShowInTab(s_ActiveEditors[filePath], editor);
        return;
    }

    auto state = std::make_shared<State>();
    state->CurrentFilePath = filePath;
    AssetHandle handle = AssetManager::ImportAsset(filePath);
    state->CurrentMaterial = AssetManager::GetAsset<AssetType::Material>(handle);
    if (state->CurrentMaterial) {
        state->CurrentMaterial->Handle = handle;
    }
    if (!state->CurrentMaterial) {
        state->CurrentMaterial = CreateRef<MaterialAsset>();
    }
    state->MaterialGraph = CreateRef<Engivix::UI::Graph>();
    MaterialSerializer::Deserialize(filePath, state->CurrentMaterial, state->MaterialGraph.get());
    state->Compiler = std::make_shared<MaterialGraphCompiler>(state->CurrentMaterial);
    
    s_ActiveEditors[filePath] = state;
    ShowInTab(state, editor);
}

} // namespace Engivix