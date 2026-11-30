#include "SBlueprintPreview.h"
#include "Editor/Viewport/BlueprintViewportClient.h"
#include "Engivix/Application.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include <filesystem>
#include <algorithm>

namespace Engivix {

    SBlueprintPreview::SBlueprintPreview()
        : SAssetPreview(std::make_shared<BlueprintViewportClient>())
    {
        // By default, disable animation (spinning) in blueprint viewport
        animate(false);
        drawGrid(true);
    }

    std::shared_ptr<BlueprintViewportClient> SBlueprintPreview::GetBlueprintClient() const {
        return std::dynamic_pointer_cast<BlueprintViewportClient>(m_AssetClient);
    }

    void SBlueprintPreview::onTick(float deltaTime) {
        auto state = m_State.lock();
        if (state) {
            // Give our interactive client access to the state for picking & gizmos
            if (auto bpClient = std::dynamic_pointer_cast<BlueprintViewportClient>(m_AssetClient)) {
                bpClient->SetBlueprintState(state);
            }

            // Give preference to the live unsaved blueprint in memory
            if (state->CurrentBlueprint) {
                liveBlueprint(state->CurrentBlueprint);
            } else if (!state->CurrentFilePath.empty()) {
                if (m_CachedFilePath != state->CurrentFilePath || !m_CachedAssetHandle) {
                    m_CachedFilePath = state->CurrentFilePath;
                    m_CachedAssetHandle = AssetManager::ImportAsset(state->CurrentFilePath);
                    if (m_CachedAssetHandle) {
                        blueprint(m_CachedAssetHandle);
                    }
                }
            } else {
                m_CachedFilePath.clear();
                m_CachedAssetHandle = 0;
            }
            
            highlightedComponentName(state->SelectedComponentName);
        }
        
        // Call base class tick to handle rendering and camera controls
        SViewportWidget::onTick(deltaTime);
    }

    bool SBlueprintPreview::canAcceptDrop(const Engivix::UI::FDragDropEvent& event) const {
        if (!event.operation) return false;

        if (event.operation->getTag() == "NativeFiles") {
            auto op = std::dynamic_pointer_cast<Engivix::UI::FNativeFileDragDropOp>(event.operation);
            if (op && !op->files.empty()) {
                auto ext = std::filesystem::path(op->files[0]).extension().string();
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                if (ext == ".obj" || ext == ".glb" || ext == ".gltf" || ext == ".fbx" || ext == ".exmesh") return true;
            }
        } else if (event.operation->isPayloadType<std::string>()) {
            std::string assetPath = event.operation->getPayload<std::string>();
            auto ext = std::filesystem::path(assetPath).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".obj" || ext == ".glb" || ext == ".gltf" || ext == ".fbx" || ext == ".exmesh") return true;
        }
        return false;
    }

    bool SBlueprintPreview::onDrop(const Engivix::UI::FDragDropEvent& event) {
        if (!canAcceptDrop(event)) return false;

        std::string assetPath;
        if (event.operation->getTag() == "NativeFiles") {
            auto op = std::dynamic_pointer_cast<Engivix::UI::FNativeFileDragDropOp>(event.operation);
            if (op && !op->files.empty()) assetPath = op->files[0];
        } else {
            assetPath = event.operation->getPayload<std::string>();
        }

        if (!assetPath.empty()) {
            auto state = m_State.lock();
            if (state && state->CurrentBlueprint) {
                BlueprintAsset::BlueprintComponentNode comp;
                comp.Id = UUID();
                std::string baseName = std::filesystem::path(assetPath).stem().string();
                std::string uniqueName = baseName;
                int counter = 1;
                bool exists = true;
                while (exists) {
                    exists = false;
                    for (const auto& c : state->CurrentBlueprint->Components) {
                        if (c.Name == uniqueName) {
                            exists = true;
                            uniqueName = baseName + "_" + std::to_string(counter++);
                            break;
                        }
                    }
                }

                comp.Name = uniqueName;
                comp.AssetPath = assetPath;
                comp.Position = glm::vec3(0.0f);
                comp.Rotation = glm::vec3(0.0f);
                comp.Scale = glm::vec3(1.0f);
                comp.Type = ComponentType::StaticMesh;
                state->CurrentBlueprint->Components.push_back(comp);

                BlueprintVariable var;
                var.Name = comp.Name;
                var.Type = BlueprintVariableType::Component;
                var.Category = "Components";
                state->CurrentBlueprint->Variables.push_back(var);

                state->SelectedComponentName = comp.Name;

                if (state->PropertiesContainer) {
                    state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
                }
                if (state->ComponentsContainer) {
                    state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
                }
                if (state->VariablesContainer) {
                    state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
                }

                invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                return true;
            }
        }
        
        return false;
    }

}
