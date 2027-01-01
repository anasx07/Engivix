#include "EditorApp.h"
#include "OutlinerPanel.h"
#include "EntityDragDropOp.h"
#include "Editor/Panels/DetailsPanel/DetailsPanel.h"
#include "Engivix/Gameplay/VehicleRigScript.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Scene/StaticMeshMerger.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"

#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SIconButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/Viewport/LevelViewportClient.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Core/VFS.h"
#include <nlohmann/json.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unordered_set>

namespace Engivix {

    // Push entity creation to undo stack
    static void PushEntityUndo(std::shared_ptr<Scene> scene, entt::entity entity, EditorUI* editor) {
        if (scene && entity != entt::null) {
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, entity));
        }
        OutlinerPanel::Refresh(editor);
    }

    static std::unordered_map<std::string, bool>& GetOutlinerFolderExpandedState() {
        static std::unordered_map<std::string, bool> s_State;
        return s_State;
    }

    void OutlinerPanel::Refresh(EditorUI* editor) {
        auto outliner = editor->GetState().OutlinerTree.lock();
        if (!outliner) return;

        // Preserve expanded state of all nodes (including Outliner folders!) BEFORE outliner->clear()
        std::unordered_set<std::string> expandedIds;
        auto& folderExpandedState = GetOutlinerFolderExpandedState();
        outliner->forEachNode([&](Ref<Engivix::UI::FTreeNode> n) {
            if (!n) return;
            if (n->expanded) {
                expandedIds.insert(n->id);
            }
            if (n->attributes.count("is_folder") && n->attributes.count("folder_path")) {
                folderExpandedState[n->attributes["folder_path"]] = n->expanded;
            }
        });

        outliner->clear();
        
        if (auto scene = Application::Get().GetActiveScene()) {
            auto& registry = scene->GetRegistry();
            std::unordered_map<entt::entity, Ref<Engivix::UI::FTreeNode>> entityToNode;
            auto view = registry.view<TagComponent>();

            std::string rawFilter = editor->GetState().OutlinerFilter;
            std::string lowerFilter = rawFilter;
            std::transform(lowerFilter.begin(), lowerFilter.end(), lowerFilter.begin(), [](unsigned char c){ return std::tolower(c); });

            for (auto entityHandle : view) {
                Entity entity{ entityHandle, scene.get() };
                std::string name = entity.GetComponent<TagComponent>().Tag;
                std::string lowerName = name;
                std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), [](unsigned char c){ return std::tolower(c); });

                auto node = CreateRef<Engivix::UI::FTreeNode>(std::to_string((uint32_t)entityHandle), name);
                node->userData = (void*)(uintptr_t)entityHandle;

                // Restore expanded state
                if (expandedIds.count(node->id)) {
                    node->expanded = true;
                }
                
                // Set default icon and type
                node->icon = "empty_axis";
                node->iconColor = glm::vec4(0.80f, 0.80f, 0.85f, 1.0f);
                node->attributes["type"] = "Actor";
                
                // Determine primary actor type and icon using identity-first priority
                // (so secondary attached components like AudioSource or PointLight never hijack a Character/Blueprint/VFX icon).
                if (entity.HasComponent<PlayerStartComponent>()) {
                    node->icon = "flag";
                    node->attributes["type"] = "PlayerStart";
                } else if (entity.HasComponent<VehicleComponent>()) {
                    node->icon = "truck";
                    node->attributes["type"] = "Vehicle";
                } else if (entity.HasComponent<CharacterControllerComponent>()) {
                    node->icon = "armature_data";
                    node->attributes["type"] = "Character";
                } else if (entity.HasComponent<SkeletalMeshComponent>()) {
                    node->icon = "outliner_ob_armature";
                    node->attributes["type"] = "SkeletalMeshActor";
                } else if (entity.HasComponent<BlueprintComponent>()) {
                    node->icon = "nodetree";
                    node->attributes["type"] = "BlueprintActor";
                } else if (entity.HasComponent<CameraComponent>()) {
                    node->icon = "outliner_ob_camera";
                    node->attributes["type"] = "CameraActor";
                } else if (entity.HasComponent<ParticleEmitterComponent>()) {
                    node->icon = "particles";
                    node->attributes["type"] = "ParticleEmitter";
                } else if (entity.HasComponent<DirectionalLightComponent>()) {
                    node->icon = "light_sun";
                    node->attributes["type"] = "DirectionalLight";
                } else if (entity.HasComponent<PointLightComponent>()) {
                    node->icon = "light_point";
                    node->attributes["type"] = "PointLight";
                } else if (entity.HasComponent<SpotLightComponent>()) {
                    node->icon = "light_spot";
                    node->attributes["type"] = "SpotLight";
                } else if (entity.HasComponent<SkySphereComponent>()) {
                    node->icon = "mat_sphere_sky";
                    node->attributes["type"] = "SkySphere";
                } else if (entity.HasComponent<PostProcessVolumeComponent>()) {
                    node->icon = "volume_data";
                    node->attributes["type"] = "PostProcessVolume";
                } else if (entity.HasComponent<ReflectionProbeComponent>()) {
                    node->icon = "lightprobe_cubemap";
                    node->attributes["type"] = "ReflectionProbe";
                } else if (entity.HasComponent<MeshRendererComponent>()) {
                    node->icon = "outliner_ob_mesh";
                    node->attributes["type"] = "StaticMeshActor";
                } else if (entity.HasComponent<InstancedStaticMeshComponent>()) {
                    node->icon = "outliner_ob_mesh";
                    node->attributes["type"] = "InstancedMeshActor";
                } else if (entity.HasComponent<DecalComponent>()) {
                    node->icon = "texture";
                    node->attributes["type"] = "DecalActor";
                } else if (entity.HasComponent<NavMeshBoundsComponent>()) {
                    node->icon = "snap_grid";
                    node->attributes["type"] = "NavMeshBounds";
                } else if (entity.HasComponent<UIComponent>()) {
                    node->icon = "layout";
                    node->attributes["type"] = "UIActor";
                } else if (entity.HasComponent<AudioSourceComponent>()) {
                    node->icon = "outliner_ob_speaker";
                    node->attributes["type"] = "AudioSource";
                } else if (entity.HasComponent<AudioListenerComponent>()) {
                    node->icon = "speaker";
                    node->attributes["type"] = "AudioListener";
                } else if (entity.HasComponent<SpriteRendererComponent>()) {
                    node->icon = "image";
                    node->attributes["type"] = "SpriteActor";
                } else if (name.find("Blueprint") != std::string::npos) {
                    node->icon = "nodetree";
                    node->attributes["type"] = "BlueprintActor";
                } else if (name.find("Character") != std::string::npos) {
                    node->icon = "armature_data";
                    node->attributes["type"] = "Character";
                } else if (name.find("Vehicle") != std::string::npos) {
                    node->icon = "truck";
                    node->attributes["type"] = "Vehicle";
                } else if (name.find("FirstPerson") != std::string::npos) {
                    node->icon = "eye";
                    node->attributes["type"] = "FirstPersonRig";
                } else if (name == "PlayerStart" || name == "Player Start") {
                    node->icon = "flag";
                    node->attributes["type"] = "PlayerStart";
                }

                // Component type & search filtering
                if (!lowerFilter.empty()) {
                    bool matches = false;
                    if (lowerFilter.rfind("t:", 0) == 0 || lowerFilter.rfind("type:", 0) == 0) {
                        std::string typeQuery = lowerFilter.substr(lowerFilter.find(':') + 1);
                        if (typeQuery == "light") {
                            matches = entity.HasComponent<DirectionalLightComponent>() || entity.HasComponent<PointLightComponent>();
                        } else if (typeQuery == "mesh") {
                            matches = entity.HasComponent<MeshRendererComponent>();
                        } else if (typeQuery == "camera") {
                            matches = entity.HasComponent<CameraComponent>();
                        } else if (typeQuery == "sprite") {
                            matches = entity.HasComponent<SpriteRendererComponent>();
                        } else {
                            std::string lowerType = node->attributes["type"];
                            std::transform(lowerType.begin(), lowerType.end(), lowerType.begin(), [](unsigned char c){ return std::tolower(c); });
                            matches = (lowerType.find(typeQuery) != std::string::npos);
                        }
                    } else {
                        std::string lowerType = node->attributes["type"];
                        std::transform(lowerType.begin(), lowerType.end(), lowerType.begin(), [](unsigned char c){ return std::tolower(c); });
                        matches = (lowerName.find(lowerFilter) != std::string::npos || lowerType.find(lowerFilter) != std::string::npos);
                    }
                    if (!matches) continue;
                }

                // Sync visibility from Entity to Node
                node->attributes["visibility"] = entity.GetComponent<TagComponent>().IsVisible ? "visible" : "hidden";
                // Sync locked state from Entity to Node
                node->attributes["locked"] = entity.GetComponent<TagComponent>().IsLocked ? "true" : "false";
                
                // Sync selection from SelectionState to Node
                if (editor->GetState().Selection) {
                    const auto& selected = editor->GetState().Selection->SelectedEntities;
                    node->selected = (std::find(selected.begin(), selected.end(), entityHandle) != selected.end());
                }
                
                entityToNode[entityHandle] = node;
            }

            Ref<Engivix::UI::FTreeNode> primaryNode = nullptr;
            auto primaryEntity = editor->GetState().Selection ? editor->GetState().Selection->GetPrimary() : entt::null;
            if (primaryEntity != entt::null && entityToNode.count(primaryEntity)) {
                primaryNode = entityToNode[primaryEntity];
            }

            // Track & persist collapsible Outliner folder nodes per project (<ProjectRoot>/Saved/Config/OutlinerState.json)
            auto& s_FolderExpandedState = GetOutlinerFolderExpandedState();
            static std::string s_LoadedProjectRoot;
            static bool s_ExitHookRegistered = false;
            static WeakRef<Engivix::UI::STreeView> s_LastOutlinerTree;
            s_LastOutlinerTree = editor->GetState().OutlinerTree;

            auto getStateFilePath = [](const std::string& root) -> std::filesystem::path {
                if (!root.empty()) return std::filesystem::path(root) / "Saved" / "Config" / "OutlinerState.json";
                return std::filesystem::path("Saved") / "Config" / "OutlinerState.json";
            };
            auto saveFolderStateToDisk = [&]() {
                if (s_FolderExpandedState.empty()) return;
                const std::filesystem::path statePath = getStateFilePath(s_LoadedProjectRoot);
                try {
                    std::filesystem::create_directories(statePath.parent_path());
                    nlohmann::json j = nlohmann::json::object();
                    for (const auto& [k, v] : s_FolderExpandedState) j[k] = v;
                    std::ofstream out(statePath);
                    if (out.is_open()) out << j.dump(2);
                } catch (...) {}
            };

            const std::string activeRoot = VFS::GetActiveProjectRoot();
            if (s_LoadedProjectRoot != activeRoot || !s_ExitHookRegistered) {
                s_LoadedProjectRoot = activeRoot;
                // Only load from disk on first load / project switch (preserve in-memory captures made before clear())
                std::unordered_map<std::string, bool> diskState;
                try {
                    const std::filesystem::path statePath = getStateFilePath(activeRoot);
                    if (std::filesystem::exists(statePath)) {
                        std::ifstream in(statePath);
                        if (in.is_open()) {
                            nlohmann::json j;
                            in >> j;
                            if (j.is_object()) {
                                for (auto it = j.begin(); it != j.end(); ++it) {
                                    if (it.value().is_boolean()) {
                                        diskState[it.key()] = it.value().get<bool>();
                                    }
                                }
                            }
                        }
                    }
                } catch (...) {}
                if (!diskState.empty()) {
                    for (const auto& [k, v] : diskState) {
                        s_FolderExpandedState.try_emplace(k, v);
                    }
                }

                if (!s_ExitHookRegistered) {
                    s_ExitHookRegistered = true;
                    std::atexit([]() {
                        auto& stateMap = GetOutlinerFolderExpandedState();
                        if (auto tree = s_LastOutlinerTree.lock()) {
                            tree->forEachNode([&](Ref<Engivix::UI::FTreeNode> n) {
                                if (n && n->attributes.count("is_folder") && n->attributes.count("folder_path")) {
                                    stateMap[n->attributes["folder_path"]] = n->expanded;
                                }
                            });
                        }
                        if (stateMap.empty()) return;
                        try {
                            std::filesystem::path p = !s_LoadedProjectRoot.empty()
                                ? (std::filesystem::path(s_LoadedProjectRoot) / "Saved" / "Config" / "OutlinerState.json")
                                : (std::filesystem::path("Saved") / "Config" / "OutlinerState.json");
                            std::filesystem::create_directories(p.parent_path());
                            nlohmann::json j = nlohmann::json::object();
                            for (const auto& [k, v] : stateMap) j[k] = v;
                            std::ofstream out(p);
                            if (out.is_open()) out << j.dump(2);
                        } catch (...) {}
                    });
                }
            }

            // Persist any captured folder state changes to disk
            saveFolderStateToDisk();
            std::unordered_map<std::string, Ref<Engivix::UI::FTreeNode>> folderNodes;
            auto getOrCreateFolder = [&](const std::string& folderPath) -> Ref<Engivix::UI::FTreeNode> {
                if (folderPath.empty()) return nullptr;
                std::string current;
                Ref<Engivix::UI::FTreeNode> parent = nullptr;
                size_t start = 0;
                while (start < folderPath.size()) {
                    size_t slash = folderPath.find('/', start);
                    std::string segment = (slash == std::string::npos)
                        ? folderPath.substr(start)
                        : folderPath.substr(start, slash - start);
                    start = (slash == std::string::npos) ? folderPath.size() : (slash + 1);
                    if (segment.empty()) continue;
                    current = current.empty() ? segment : (current + "/" + segment);

                    auto it = folderNodes.find(current);
                    if (it != folderNodes.end()) {
                        parent = it->second;
                        continue;
                    }

                    auto fNode = Engivix::CreateRef<Engivix::UI::FTreeNode>();
                    fNode->label = segment;
                    fNode->icon = "folder";
                    fNode->userData = (void*)(uintptr_t)entt::null;
                    fNode->attributes["is_folder"] = "true";
                    fNode->attributes["folder_path"] = current;
                    fNode->attributes["type"] = "Folder";
                    fNode->attributes["visibility"] = "visible";
                    fNode->attributes["locked"] = "false";
                    auto expIt = s_FolderExpandedState.find(current);
                    fNode->expanded = (expIt != s_FolderExpandedState.end()) ? expIt->second : true;

                    if (parent) parent->addChild(fNode);
                    else outliner->addRoot(fNode);
                    folderNodes[current] = fNode;
                    parent = fNode;
                }
                return parent;
            };

            for (auto entityHandle : view) {
                if (!entityToNode.count(entityHandle)) continue;
                auto node = entityToNode[entityHandle];
                if (!node) continue;
                if (registry.all_of<RelationshipComponent>(entityHandle)) {
                    auto& rc = registry.get<RelationshipComponent>(entityHandle);
                    if (rc.Parent != entt::null && entityToNode.count(rc.Parent)) {
                        entityToNode[rc.Parent]->addChild(node);
                        continue;
                    }
                }
                std::string fPath;
                if (registry.all_of<TagComponent>(entityHandle)) {
                    fPath = registry.get<TagComponent>(entityHandle).FolderPath;
                }
                if (auto fNode = getOrCreateFolder(fPath)) {
                    fNode->addChild(node);
                } else {
                    outliner->addRoot(node);
                }
            }

            if (primaryNode) {
                primaryNode->reveal();
                outliner->selectNode(primaryNode, false);
                outliner->scrollToNode(primaryNode);
            }

            outliner->invalidateVisibleNodesCache();
            outliner->invalidateLayout();
        }
    }

    void OutlinerPanel::SyncSelection(EditorUI* editor) {
        auto outliner = editor->GetState().OutlinerTree.lock();
        if (!outliner || !editor->GetState().Selection) return;

        const auto& selectedEntities = editor->GetState().Selection->SelectedEntities;
        std::unordered_set<uint32_t> selSet;
        for (auto e : selectedEntities) {
            if (e != entt::null) selSet.insert((uint32_t)e);
        }

        bool selectionMatches = true;
        Ref<Engivix::UI::FTreeNode> primaryNode = nullptr;

        outliner->forEachNode([&](Ref<Engivix::UI::FTreeNode> node) {
            if (!node || node->attributes.count("is_folder")) return;
            uint32_t id = (uint32_t)(uintptr_t)node->userData;
            bool shouldBeSelected = (selSet.count(id) > 0);
            if (node->selected != shouldBeSelected) {
                node->selected = shouldBeSelected;
                selectionMatches = false;
            }
            if (shouldBeSelected && !primaryNode) {
                primaryNode = node;
            }
        });

        // If selection already matches (e.g. click originated directly in STreeView), do nothing
        if (selectionMatches) {
            return;
        }

        // External selection change (e.g. 3D Viewport picking or Undo/Redo)
        if (primaryNode) {
            primaryNode->reveal();
            outliner->selectNode(primaryNode, false);
            outliner->scrollToNode(primaryNode);
        }

        outliner->invalidateVisibleNodesCache();
        outliner->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    Ref<Engivix::UI::SWidget> OutlinerPanel::Build(EditorUI* editor) {
        using namespace Engivix::UI;
        auto outliner = SNew(STreeView);
        outliner->style(editor::EditorStyles::OutlinerStyle());
        outliner->onMultiSelectionChanged([editor](const std::vector<Ref<Engivix::UI::FTreeNode>>& nodes, EInputMods mods) {
            if (editor->GetState().Selection) {
                std::vector<entt::entity> entities;
                entities.reserve(nodes.size());
                for (const auto& node : nodes) {
                    if (node && !node->attributes.count("is_folder")) {
                        entities.push_back((entt::entity)(uintptr_t)node->userData);
                    }
                }
                editor->GetState().Selection->SetSelection(entities);
            }
        });
        outliner->onNodeVisibilityChanged([editor](Ref<FTreeNode> node) {
            if (!node) return;
            if (auto scene = Application::Get().GetActiveScene()) {
                bool visible = (node->attributes["visibility"] != "hidden");
                std::function<void(Ref<FTreeNode>, bool)> cascadeVis = [&](Ref<FTreeNode> n, bool v) {
                    if (!n) return;
                    n->attributes["visibility"] = v ? "visible" : "hidden";
                    entt::entity ent = (entt::entity)(uintptr_t)n->userData;
                    if (!n->attributes.count("is_folder") && scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<TagComponent>(ent)) {
                        scene->GetRegistry().get<TagComponent>(ent).IsVisible = v;
                    }
                    for (auto& child : n->children) {
                        cascadeVis(child, v);
                    }
                };
                cascadeVis(node, visible);
                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        });
        outliner->onNodeLockChanged([editor](Ref<FTreeNode> node) {
            if (!node) return;
            if (auto scene = Application::Get().GetActiveScene()) {
                bool locked = (node->attributes["locked"] == "true");
                std::function<void(Ref<FTreeNode>, bool)> cascadeLock = [&](Ref<FTreeNode> n, bool l) {
                    if (!n) return;
                    n->attributes["locked"] = l ? "true" : "false";
                    entt::entity ent = (entt::entity)(uintptr_t)n->userData;
                    if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<TagComponent>(ent)) {
                        scene->GetRegistry().get<TagComponent>(ent).IsLocked = l;
                    }
                    for (auto& child : n->children) {
                        cascadeLock(child, l);
                    }
                };
                cascadeLock(node, locked);
                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        });
        // Slate Drag & Drop for Actor Parenting
        outliner->onNodeDragDetected([editor](Ref<FTreeNode> node, const FDragDropEvent& event) -> std::shared_ptr<FDragDropOperation> {
            if (!node) return nullptr;
            entt::entity ent = (entt::entity)(uintptr_t)node->userData;
            if (ent == entt::null) return nullptr;

            std::vector<entt::entity> draggedEntities;
            if (editor->GetState().Selection && !editor->GetState().Selection->SelectedEntities.empty()) {
                const auto& selected = editor->GetState().Selection->SelectedEntities;
                if (std::find(selected.begin(), selected.end(), ent) != selected.end()) {
                    draggedEntities = selected;
                } else {
                    draggedEntities = { ent };
                }
            } else {
                draggedEntities = { ent };
            }

            return FEntityDragDropOp::Create(draggedEntities, node->label, node->icon);
        });

        outliner->onCanAcceptDrop([editor, outliner](const FDragDropEvent& event) -> bool {
            if (!FEntityDragDropOp::IsEntityDrag(event.operation)) return false;
            auto op = std::dynamic_pointer_cast<FEntityDragDropOp>(event.operation);
            if (!op) return false;

            auto scene = Application::Get().GetActiveScene();
            if (!scene) return false;

            auto targetNode = outliner->getNodeAtPosition(event.mousePosition);
            entt::entity targetEnt = targetNode ? (entt::entity)(uintptr_t)targetNode->userData : entt::null;
            bool canParent = op->CanParentTo(targetEnt, scene.get());

            if (targetNode) {
                if (canParent) {
                    op->SetFeedback("Attach to '" + targetNode->label + "'", true);
                } else {
                    op->SetFeedback("Cannot attach to '" + targetNode->label + "'", false);
                }
            } else {
                op->SetFeedback("Detach to Scene Root", true);
            }

            return canParent;
        });

        outliner->onDrop([editor, outliner](const FDragDropEvent& event) -> bool {
            if (!FEntityDragDropOp::IsEntityDrag(event.operation)) return false;
            auto op = std::dynamic_pointer_cast<FEntityDragDropOp>(event.operation);
            if (!op) return false;

            auto scene = Application::Get().GetActiveScene();
            if (!scene) return false;

            auto targetNode = outliner->getNodeAtPosition(event.mousePosition);
            entt::entity targetEnt = targetNode ? (entt::entity)(uintptr_t)targetNode->userData : entt::null;

            if (!op->CanParentTo(targetEnt, scene.get())) {
                return false;
            }

            const auto& dragged = op->GetEntities();
            if (dragged.empty()) return false;

            std::vector<std::shared_ptr<ICommand>> commands;
            for (auto childEnt : dragged) {
                if (!scene->GetRegistry().valid(childEnt)) continue;
                commands.push_back(std::make_shared<EntityReparentCommand>(scene, childEnt, targetEnt));
            }

            if (!commands.empty()) {
                std::string desc;
                if (targetEnt != entt::null) {
                    std::string parentName = targetNode ? targetNode->label : "Parent";
                    desc = "Attach " + std::to_string(commands.size()) + " Entities to " + parentName;
                    editor->ShowNotification("Attached " + std::to_string(commands.size()) + " Actor(s) to " + parentName, 1);
                } else {
                    desc = "Detach " + std::to_string(commands.size()) + " Entities to Root";
                    editor->ShowNotification("Detached " + std::to_string(commands.size()) + " Actor(s) to Scene Root", 1);
                }

                auto composite = std::make_shared<CompositeCommand>(commands, desc);
                CommandHistory::ExecuteCommand(composite);

                ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                Refresh(editor);
                return true;
            }
            return false;
        });

        // Legacy / Fallback Drag & Drop
        outliner->onNodeDropped([editor](Ref<FTreeNode> dragged, Ref<FTreeNode> target, EDropPosition pos) {
            if (!dragged) return;
            if (auto scene = Application::Get().GetActiveScene()) {
                Entity child{ (entt::entity)(uintptr_t)dragged->userData, scene.get() };
                if (!child.IsValid()) return;
                if (target && dragged != target && pos == EDropPosition::Onto) {
                    Entity parent{ (entt::entity)(uintptr_t)target->userData, scene.get() };
                    if (parent.IsValid()) {
                        CommandHistory::ExecuteCommand(std::make_shared<EntityReparentCommand>(scene, child.GetHandle(), parent.GetHandle()));
                    }
                } else {
                    CommandHistory::ExecuteCommand(std::make_shared<EntityReparentCommand>(scene, child.GetHandle(), entt::null));
                }
                ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                Refresh(editor);
            }
        });
        outliner->onBackgroundClick([editor]() { if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entt::null); });
        outliner->onContextMenu([editor](Ref<FTreeNode> node, glm::vec2 pos) {
            if (node && editor->GetState().Selection) {
                entt::entity rightClickedEntity = (entt::entity)(uintptr_t)node->userData;
                const auto& selected = editor->GetState().Selection->SelectedEntities;
                if (std::find(selected.begin(), selected.end(), rightClickedEntity) == selected.end()) {
                    editor->GetState().Selection->SetSelection(rightClickedEntity);
                }
            }
            auto ctxMenu = BuildMenu([editor, node](FMenuBuilder& menu) {
                if (Application::Get().GetSceneState() == SceneState::Play) {
                    menu.Item("Keep Simulation Changes (Ctrl+K)", []() {
                        static_cast<EditorApp&>(Application::Get()).KeepSelectedSimulationChanges();
                    }, "save", "Ctrl+K");
                    menu.Separator();
                }
                // 1. Navigation & Entity Actions (Always at the top)
                menu.Item("Focus", [editor]() {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene) {
                        LevelViewportClient::FocusEntities(scene, editor->GetState().Selection, editor->GetState().Camera);
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    }
                }, "", "F")
                .Item("Snap to Floor", [editor]() {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && editor->GetState().Selection && editor->GetState().Selection->GetPrimary() != entt::null) {
                        LevelViewportClient::SnapEntitiesToFloor(scene, editor->GetState().Selection);
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    } else {
                        editor->ShowNotification("Select an actor first to snap to floor.", 2);
                    }
                }, "", "End")
                .Item("Snap & Align to Surface", [editor]() {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && editor->GetState().Selection && editor->GetState().Selection->GetPrimary() != entt::null) {
                        LevelViewportClient::SnapEntitiesToSurface(scene, editor->GetState().Selection);
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    } else {
                        editor->ShowNotification("Select an actor first to snap to surface.", 2);
                    }
                }, "", "Shift+End")
                .Item("Physics Drop", [editor]() {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && editor->GetState().Selection && editor->GetState().Selection->GetPrimary() != entt::null) {
                        LevelViewportClient::PhysicsDropEntities(scene, editor->GetState().Selection);
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    } else {
                        editor->ShowNotification("Select actors first to physics drop.", 2);
                    }
                }, "", "P")
                .Item("Convert to Physics Prop", [editor]() {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && editor->GetState().Selection && editor->GetState().Selection->GetPrimary() != entt::null) {
                        auto converted = GameplayPhysicsAutomations::ConvertEntitiesToPhysicsProps(scene, editor->GetState().Selection->SelectedEntities);
                        if (!converted.empty()) {
                            std::string name = scene->GetRegistry().get<TagComponent>(converted.front()).Tag;
                            editor->ShowNotification("Converted '" + name + "' to Physics Prop (Dynamic, Auto-Collider, Mass & Impact Sound)", 1);
                            ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                            Refresh(editor);
                            if (auto vp = editor->GetState().Viewport.lock()) {
                                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                            }
                        }
                    } else {
                        editor->ShowNotification("Select an actor first to convert to physics prop.", 2);
                    }
                }, "box")
                .Separator()
                .Item("Duplicate", [editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        if (!editor->GetState().Selection || editor->GetState().Selection->SelectedEntities.empty()) {
                            editor->ShowNotification("Select an actor first to duplicate.", 2);
                            return;
                        }
                        const auto& selected = editor->GetState().Selection->SelectedEntities;
                        std::vector<std::shared_ptr<ICommand>> commands;
                        for (auto entID : selected) {
                            commands.push_back(std::make_shared<EntityDuplicateCommand>(scene, entID));
                        }

                        auto composite = std::make_shared<CompositeCommand>(commands, "Duplicate " + std::to_string(selected.size()) + " Entities");
                        CommandHistory::ExecuteCommand(composite);

                        std::vector<entt::entity> duplicatedEntities;
                        for (const auto& cmd : commands) {
                            auto dupCmd = std::static_pointer_cast<EntityDuplicateCommand>(cmd);
                            duplicatedEntities.push_back(dupCmd->GetNewEntity());
                        }
                        editor->GetState().Selection->SetSelection(duplicatedEntities);
                        Refresh(editor);
                    }
                }, "", "Ctrl+D")
                .Item("Rename", [editor, node]() {
                    Ref<FTreeNode> targetNode = node;
                    if (!targetNode && editor->GetState().Selection && editor->GetState().Selection->GetPrimary() != entt::null) {
                        if (auto outliner = editor->GetState().OutlinerTree.lock()) {
                            uint32_t selId = (uint32_t)editor->GetState().Selection->GetPrimary();
                            outliner->forEachNode([&](Ref<FTreeNode> n) {
                                if (n && (uint32_t)(uintptr_t)n->userData == selId) targetNode = n;
                            });
                        }
                    }
                    if (!targetNode) {
                        editor->ShowNotification("Select an actor to rename.", 2);
                        return;
                    }
                    auto dialog = SNew(SFormDialog); dialog->construct(); dialog->title("Rename Entity"); dialog->size({300, 150});
                    auto nameInput = SNew(SEditableText).text(targetNode->label); dialog->addInputSection("New Name:", nameInput);
                    dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
                    dialog->addAction("Rename", [editor, dialog, nameInput, targetNode]() mutable {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            entt::entity entID = (entt::entity)(uintptr_t)targetNode->userData;
                            if (scene->GetRegistry().valid(entID)) {
                                Entity entity{ entID, scene.get() };
                                scene->SetEntityTag(entity, nameInput->getText());
                                Refresh(editor);
                            }
                        }
                        dialog->close(true);
                    });
                    dialog->show();
                }, "", "F2")
                .Item("Delete", [editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        if (!editor->GetState().Selection || editor->GetState().Selection->SelectedEntities.empty()) {
                            editor->ShowNotification("Select an actor to delete.", 2);
                            return;
                        }
                        const auto& selected = editor->GetState().Selection->SelectedEntities;
                        std::vector<std::shared_ptr<ICommand>> commands;
                        for (auto entID : selected) {
                            commands.push_back(std::make_shared<EntityDeleteCommand>(scene, entID));
                        }

                        auto composite = std::make_shared<CompositeCommand>(commands, "Delete " + std::to_string(selected.size()) + " Entities");
                        CommandHistory::ExecuteCommand(composite);

                        editor->GetState().Selection->SetSelection(std::vector<entt::entity>{});
                        Refresh(editor);
                    }
                }, "", "Del");

                if (editor->GetState().Selection && editor->GetState().Selection->GetPrimary() != entt::null) {
                    menu.Item("Convert to Drivable Vehicle", [editor]() {
                        auto scene = Application::Get().GetActiveScene();
                        if (!scene || !editor->GetState().Selection) return;
                        entt::entity entID = editor->GetState().Selection->GetPrimary();
                        if (entID == entt::null || !scene->GetRegistry().valid(entID)) return;

                        auto& reg = scene->GetRegistry();
                        Entity entity{ entID, scene.get() };
                        const std::string carTag = entity.HasComponent<TagComponent>() ? entity.GetComponent<TagComponent>().Tag : "Vehicle";

                        if (!entity.HasComponent<RigidbodyComponent>()) {
                            auto& rb = entity.AddComponent<RigidbodyComponent>();
                            rb.Type = RigidbodyComponent::BodyType::Dynamic;
                            rb.Mass = 1200.0f;
                            rb.LinearDamping = 0.05f;
                            rb.AngularDamping = 0.05f;
                            rb.UseCCD = true;
                        }
                        if (!entity.HasComponent<BoxColliderComponent>()) {
                            auto& bc = entity.AddComponent<BoxColliderComponent>();
                            bc.Offset = { 0.0f, 0.55f, 0.0f };
                            bc.Size = { 0.95f, 0.45f, 2.1f };
                            bc.Friction = 0.6f;
                            bc.Restitution = 0.1f;
                        }
                        if (!entity.HasComponent<VehicleComponent>()) {
                            auto& vc = entity.AddComponent<VehicleComponent>();
                            vc.PhysicsMode = static_cast<int>(VehiclePhysicsMode::Simulation);
                            vc.ApplyPreset(VehiclePreset::ArcadeRacer);
                            vc.CenterOfMassHeight = -0.35f;
                            vc.UseSphereCastWheels = true;
                            vc.AllowFlipRecovery = true;
                        }

                        // Auto-detect & link Wheel_FL/FR/RL/RR + WheelDisc_* across descendants
                        auto& vc = entity.GetComponent<VehicleComponent>();
                        const glm::mat4 invCarWorld = glm::inverse(scene->GetWorldTransform(entID));
                        bool hasCameraChild = false;
                        bool hasHeadlightL = false;
                        bool hasHeadlightR = false;
                        auto walk = [&](auto&& selfFn, entt::entity node, int depth) -> void {
                            if (depth > 6 || node == entt::null || !reg.valid(node) || !reg.all_of<RelationshipComponent>(node)) return;
                            entt::entity cur = reg.get<RelationshipComponent>(node).FirstChild;
                            while (cur != entt::null && reg.valid(cur)) {
                                if (reg.all_of<CameraComponent>(cur)) hasCameraChild = true;
                                if (reg.all_of<TagComponent>(cur)) {
                                    const std::string& t = reg.get<TagComponent>(cur).Tag;
                                    if (t == "Headlight_L") {
                                        hasHeadlightL = true;
                                        if (!reg.all_of<SpotLightComponent>(cur)) {
                                            auto& sl = reg.emplace<SpotLightComponent>(cur);
                                            sl.Color = { 1.0f, 0.96f, 0.86f }; sl.Intensity = 18.0f; sl.Range = 45.0f;
                                            sl.Falloff = 2.0f; sl.InnerAngle = 18.0f; sl.OuterAngle = 36.0f; sl.CastShadows = false;
                                        }
                                    } else if (t == "Headlight_R") {
                                        hasHeadlightR = true;
                                        if (!reg.all_of<SpotLightComponent>(cur)) {
                                            auto& sl = reg.emplace<SpotLightComponent>(cur);
                                            sl.Color = { 1.0f, 0.96f, 0.86f }; sl.Intensity = 18.0f; sl.Range = 45.0f;
                                            sl.Falloff = 2.0f; sl.InnerAngle = 18.0f; sl.OuterAngle = 36.0f; sl.CastShadows = false;
                                        }
                                    }
                                }
                                if (reg.all_of<TagComponent>(cur) && reg.all_of<MeshRendererComponent>(cur)) {
                                    std::string tag = reg.get<TagComponent>(cur).Tag;
                                    std::string low = tag;
                                    for (char& ch : low) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
                                    const bool excluded = low.find("steering") != std::string::npos ||
                                                          low.find("spare") != std::string::npos ||
                                                          low.find("arch") != std::string::npos ||
                                                          low.find("well") != std::string::npos ||
                                                          low.find("liner") != std::string::npos ||
                                                          low.find("mud") != std::string::npos ||
                                                          low.find("bolt") != std::string::npos;
                                    const bool isWheel = low.find("wheel") != std::string::npos || low.find("tyre") != std::string::npos || low.find("tire") != std::string::npos || low.find("rim") != std::string::npos;
                                    const bool isDisc = low.find("disc") != std::string::npos || low.find("rotor") != std::string::npos || low.find("caliper") != std::string::npos;
                                    if (!excluded && (isWheel || isDisc)) {
                                        int corner = -1;
                                        if (low.find("_fl") != std::string::npos || low.find("front_l") != std::string::npos || low.find("av_g") != std::string::npos) corner = 0;
                                        else if (low.find("_fr") != std::string::npos || low.find("front_r") != std::string::npos || low.find("av_d") != std::string::npos) corner = 1;
                                        else if (low.find("_rl") != std::string::npos || low.find("_bl") != std::string::npos || low.find("rear_l") != std::string::npos || low.find("back_l") != std::string::npos || low.find("ar_g") != std::string::npos) corner = 2;
                                        else if (low.find("_rr") != std::string::npos || low.find("_br") != std::string::npos || low.find("rear_r") != std::string::npos || low.find("back_r") != std::string::npos || low.find("ar_d") != std::string::npos) corner = 3;
                                        else {
                                            glm::vec3 lp = glm::vec3(invCarWorld * scene->GetWorldTransform(cur)[3]);
                                            if (lp.z >= 0.0f) corner = (lp.x >= 0.0f) ? 0 : 1;
                                            else corner = (lp.x >= 0.0f) ? 2 : 3;
                                        }
                                        if (isWheel) {
                                            if (corner == 0 && vc.WheelFL.empty()) vc.WheelFL = tag;
                                            else if (corner == 1 && vc.WheelFR.empty()) vc.WheelFR = tag;
                                            else if (corner == 2 && vc.WheelRL.empty()) vc.WheelRL = tag;
                                            else if (corner == 3 && vc.WheelRR.empty()) vc.WheelRR = tag;
                                        } else {
                                            if (corner == 0 && vc.WheelDiscFL.empty()) vc.WheelDiscFL = tag;
                                            else if (corner == 1 && vc.WheelDiscFR.empty()) vc.WheelDiscFR = tag;
                                            else if (corner == 2 && vc.WheelDiscRL.empty()) vc.WheelDiscRL = tag;
                                            else if (corner == 3 && vc.WheelDiscRR.empty()) vc.WheelDiscRR = tag;
                                        }
                                    }
                                }
                                selfFn(selfFn, cur, depth + 1);
                                cur = reg.all_of<RelationshipComponent>(cur) ? reg.get<RelationshipComponent>(cur).NextSibling : entt::null;
                            }
                        };
                        walk(walk, entID, 0);

                        if (!entity.HasComponent<CameraSpringArmComponent>()) {
                            auto& arm = entity.AddComponent<CameraSpringArmComponent>();
                            arm.TargetArmLength = 6.5f;
                            arm.SocketOffset = { 0.0f, 2.2f, 0.0f };
                            arm.EnableCameraLag = true;
                            arm.CameraLagSpeed = 6.0f;
                            arm.Pitch = 15.0f;
                        }
                        if (!entity.HasComponent<NativeScriptComponent>()) {
                            auto& nsc = entity.AddComponent<NativeScriptComponent>();
                            nsc.Bind<VehicleRigScript>();
                            nsc.ScriptName = "VehicleRigScript";
                            nsc.Enabled = true;
                        }
                        if (!hasCameraChild) {
                            Entity camEnt = scene->CreateEntity("Vehicle_ChaseCamera");
                            auto& cc = camEnt.AddComponent<CameraComponent>();
                            cc.ProjectionType = CameraProjectionType::Perspective;
                            cc.PerspFOV = glm::radians(60.0f);
                            cc.Primary = true;
                            auto& ct = camEnt.GetComponent<TransformComponent>();
                            ct.Translation = { 0.0f, 2.2f, -6.5f };
                            scene->ParentEntity(camEnt, entity);
                        }
                        auto spawnHeadlight = [&](const char* name, float xOffset) {
                            Entity hl = scene->CreateEntity(name);
                            auto& ht = hl.GetComponent<TransformComponent>();
                            ht.Translation = { xOffset, 0.62f, 2.05f };
                            ht.Rotation = { -0.10f, glm::pi<float>(), 0.0f };
                            auto& sl = hl.AddComponent<SpotLightComponent>();
                            sl.Color = { 1.0f, 0.96f, 0.86f };
                            sl.Intensity = 18.0f;
                            sl.Range = 45.0f;
                            sl.Falloff = 2.0f;
                            sl.InnerAngle = 18.0f;
                            sl.OuterAngle = 36.0f;
                            sl.CastShadows = false;
                            scene->ParentEntity(hl, entity);
                        };
                        if (!hasHeadlightL) spawnHeadlight("Headlight_L", -0.65f);
                        if (!hasHeadlightR) spawnHeadlight("Headlight_R",  0.65f);

                        const int linked = (!vc.WheelFL.empty() ? 1 : 0) + (!vc.WheelFR.empty() ? 1 : 0) +
                                           (!vc.WheelRL.empty() ? 1 : 0) + (!vc.WheelRR.empty() ? 1 : 0);
                        Refresh(editor);
                        DetailsPanel::Refresh(editor);
                        editor->ShowNotification(
                            "Converted '" + carTag + "' to Drivable Vehicle (" + std::to_string(linked) + "/4 wheels linked)! Press Play (W/A/S/D/Space/R).",
                            1
                        );
                    });
                    menu.Item("Save as Prefab", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            entt::entity entID = editor->GetState().Selection->GetPrimary();
                            Entity entity{ entID, scene.get() };
                            std::string defaultName = entity.GetComponent<TagComponent>().Tag;
                            
                            std::string projectDir = std::filesystem::path(((Engivix::EditorApp&)Engivix::Application::Get()).GetProjectManager().GetActiveProjectPath()).parent_path().string();
                            std::string prefabDir = projectDir + "/Prefabs";
                            std::filesystem::create_directories(prefabDir);

                            auto namePtr = std::make_shared<std::string>(defaultName);
                            Ref<Engivix::UI::SFormDialog> dialog;
                            SAssignNew(dialog, Engivix::UI::SFormDialog);
                            dialog->construct();
                            dialog->title("Save Prefab");
                            dialog->size({350, 150});
                            auto nameInput = SNew(Engivix::UI::SEditableText).text(defaultName)
                                .onTextChanged([namePtr](const std::string& v) { *namePtr = v; });
                            dialog->addInputSection("Prefab Name:", nameInput);
                            dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
                            dialog->addAction("Save", [dialog, namePtr, scene, entity, prefabDir, editor]() mutable {
                                std::string finalName = namePtr->empty() ? "Prefab" : *namePtr;
                                std::string filepath = prefabDir + "/" + finalName + ".exprefab";
                                PrefabSerializer::Serialize(entity, filepath);
                                editor->ShowNotification("Saved Prefab: " + finalName, 1);
                                dialog->close(true);
                            });
                            dialog->show();
                        }
                    });
                }

                if (editor->GetState().Selection && editor->GetState().Selection->SelectedEntities.size() >= 2) {
                    menu.Separator()
                        .Item("Merge Selected Static Meshes...", [editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                std::vector<Entity> selectedEntities;
                                for (auto entID : editor->GetState().Selection->SelectedEntities) {
                                    Entity entity{ entID, scene.get() };
                                    if (entity && entity.HasComponent<MeshRendererComponent>()) {
                                        selectedEntities.push_back(entity);
                                    }
                                }

                                if (selectedEntities.size() < 2) {
                                    editor->ShowNotification("Select at least 2 actors with static meshes.", 2); // 2 = Warning
                                    return;
                                }

                                std::string defaultName = selectedEntities.front().GetComponent<TagComponent>().Tag + "_Merged";
                                auto namePtr = std::make_shared<std::string>(defaultName);

                                auto dialog = SNew(SFormDialog);
                                dialog->construct();
                                dialog->title("Merge Static Meshes");
                                dialog->size({400, 160});

                                auto nameInput = SNew(SEditableText).text(defaultName)
                                    .onTextChanged([namePtr](const std::string& v) { *namePtr = v; });
                                dialog->addInputSection("Merged Asset Name:", nameInput);
                                
                                dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
                                dialog->addAction("Merge", [dialog, namePtr, scene, selectedEntities, editor]() mutable {
                                    std::string finalName = namePtr->empty() ? "MergedMesh" : *namePtr;
                                    std::string outputVFSPath = "assets/meshes/" + finalName + ".obj";

                                    Entity mergedEntity = StaticMeshMerger::MergeStaticMeshes(scene, selectedEntities, outputVFSPath);
                                    if (mergedEntity) {
                                        CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, mergedEntity.GetHandle()));
                                        editor->GetState().Selection->SetSelection(mergedEntity.GetHandle());
                                        editor->ShowNotification("Successfully merged static meshes!", 1); // 1 = Success
                                        ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                                        Refresh(editor);
                                    } else {
                                        editor->ShowNotification("Failed to merge static meshes.", 3); // 3 = Error
                                    }
                                    dialog->close(true);
                                });
                                dialog->show();
                            }
                        });
                }

                // 2. Creation Section
                menu.Separator()
                    .Item("Add Empty Entity", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Empty Entity");
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Empty Entity", 1);
                        }
                    })
                    .Item("Add Camera", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Camera");
                            auto& t = entity.GetComponent<TransformComponent>();
                            t.Translation = glm::vec3{0, 0, 10};
                            entity.AddComponent<CameraComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Camera", 1);
                        }
                    })
                    .Separator()
                    .Item("Add Directional Light", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Directional Light");
                            auto& t = entity.GetComponent<TransformComponent>();
                            t.Translation = glm::vec3{0, 10, 0};
                            t.Rotation = { glm::radians(-45.0f), glm::radians(45.0f), 0.0f };
                            entity.AddComponent<DirectionalLightComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Directional Light", 1);
                        }
                    })
                    .Item("Add Point Light", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Point Light");
                            auto& t = entity.GetComponent<TransformComponent>();
                            t.Translation = glm::vec3{0, 2, 0};
                            entity.AddComponent<PointLightComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Point Light", 1);
                        }
                    })
                    .Separator()
                    .Item("Add PostProcess Volume", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("PostProcess Volume");
                            auto& pp = entity.AddComponent<PostProcessVolumeComponent>();
                            pp.Unbound = true;
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created PostProcess Volume", 1);
                        }
                    })
                    .Item("Add Sky Atmosphere", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Sky Atmosphere");
                            entity.AddComponent<SkySphereComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Sky Atmosphere", 1);
                        }
                    })
                    .Item("Add Reflection Probe", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Reflection Probe");
                            auto& t = entity.GetComponent<TransformComponent>();
                            t.Translation = glm::vec3{0, 2, 0};
                            entity.AddComponent<ReflectionProbeComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Reflection Probe", 1);
                        }
                    })
                    .Item("Add Audio Source", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Audio Source");
                            auto& t = entity.GetComponent<TransformComponent>();
                            t.Translation = glm::vec3{0, 1, 0};
                            entity.AddComponent<AudioSourceComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Audio Source", 1);
                        }
                    })
                    .Separator()
                    .Item("Add Physics Entity", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Physics Entity");
                            entity.AddComponent<RigidbodyComponent>();
                            entity.AddComponent<CapsuleColliderComponent>();
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Physics Entity", 1);
                        }
                    })
                    .Submenu("Gameplay Presets", [editor](FMenuBuilder& sub) {
                        sub.Item("Third-Person Character (AAA Rig)", [editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto camPos = editor->GetState().Camera.GetPosition();
                                auto camFwd = editor->GetState().Camera.GetForwardDirection();
                                glm::vec3 spawnPos = camPos + camFwd * 5.0f;
                                spawnPos.y = std::max(spawnPos.y, 1.0f);

                                CharacterSetupSettings charSettings;
                                charSettings.SpawnPosition = spawnPos;
                                auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                                std::string projPath = app.GetProjectManager().GetActiveProjectPath();
                                if (!projPath.empty()) {
                                    charSettings.BlueprintAssetPath = (std::filesystem::path(projPath).parent_path() / "Content" / "Blueprints").string();
                                }
                                Entity player = GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, charSettings);
                                if (player) {
                                    if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(player.GetHandle());
                                    editor->ShowNotification("Created Third-Person Character Blueprint (Asset saved to Content/Blueprints)", 1);
                                    app.SetSceneDirty(true);
                                    Refresh(editor);
                                    if (auto cb = editor->GetContentBrowser()) {
                                        cb->refresh();
                                    }
                                    if (auto vp = editor->GetState().Viewport.lock()) {
                                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                                    }
                                }
                            }
                        }, "user")
                        .Item("First-Person Rig (AAA Shooter/Explorer)", [editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto camPos = editor->GetState().Camera.GetPosition();
                                auto camFwd = editor->GetState().Camera.GetForwardDirection();
                                glm::vec3 spawnPos = camPos + camFwd * 5.0f;
                                spawnPos.y = std::max(spawnPos.y, 1.0f);

                                FirstPersonSetupSettings settings;
                                settings.SpawnPosition = spawnPos;
                                Entity player = GameplayPhysicsAutomations::SetupFirstPersonRig(scene, settings);
                                if (player) {
                                    if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(player.GetHandle());
                                    editor->ShowNotification("Created First-Person Rig (Head-Bob, FOV Kick, GAS & Footsteps)", 1);
                                    ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                                    Refresh(editor);
                                    if (auto vp = editor->GetState().Viewport.lock()) {
                                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                                    }
                                }
                            }
                        }, "eye")
                        .Item("Vehicle Rig (4-Wheel Physics & Engine Sound)", [editor]() {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                auto camPos = editor->GetState().Camera.GetPosition();
                                auto camFwd = editor->GetState().Camera.GetForwardDirection();
                                glm::vec3 spawnPos = camPos + camFwd * 6.0f;
                                spawnPos.y = std::max(spawnPos.y, 1.0f);

                                VehicleSetupSettings settings;
                                settings.SpawnPosition = spawnPos;
                                Entity vehicle = GameplayPhysicsAutomations::SetupVehicleRig(scene, settings);
                                if (vehicle) {
                                    if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(vehicle.GetHandle());
                                    editor->ShowNotification("Created Vehicle Rig (4-Wheel Physics, Engine Audio, GAS & Chase Camera)", 1);
                                    ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                                    Refresh(editor);
                                    if (auto vp = editor->GetState().Viewport.lock()) {
                                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                                    }
                                }
                            }
                        }, "truck");
                    })
                    .Item("Add Sprite", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto entity = scene->CreateEntity("Sprite");
                            entity.AddComponent<SpriteRendererComponent>(glm::vec4{1,1,1,1});
                            if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                            PushEntityUndo(scene, entity.GetHandle(), editor);
                            editor->ShowNotification("Created Sprite", 1);
                        }
                    })
                    .Separator()
                    .Item("Auto-Navmesh: Toggle Auto-Bake", [editor]() {
                        bool current = NavMeshManager::Get().IsAutoGenerateEnabled();
                        NavMeshManager::Get().SetAutoGenerate(!current);
                        editor->ShowNotification(std::string("Auto-Navmesh Background Generator: ") + (!current ? "ENABLED" : "DISABLED"), 1);
                    }, "navigation")
                    .Item("Bake Navmesh Now", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            NavMeshManager::Get().BakeSync(scene);
                            editor->ShowNotification("Navmesh Baked (" + std::to_string(NavMeshManager::Get().GetNavMesh()->GetWalkableNodeCount()) + " walkable nodes)", 1);
                            if (auto vp = editor->GetState().Viewport.lock()) {
                                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                            }
                        }
                    }, "refresh-cw")
                    .Item("Toggle NavMesh Overlay (Visualizer)", [editor]() {
                        NavMeshManager::Get().ToggleVisualization();
                        editor->ShowNotification(std::string("Navmesh Visualizer: ") + (NavMeshManager::Get().IsVisualizationEnabled() ? "ON (Green Walkable Tiles)" : "OFF"), 1);
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    }, "eye")
                    .Separator()
                    .Item("Create Environment Atmosphere...", [editor]() {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            EnvironmentAtmosphereManager::CreateEnvironment(scene, EnvironmentPreset::ExteriorDaylight);
                            Refresh(editor);
                            if (auto vp = editor->GetState().Viewport.lock()) {
                                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                            }
                            editor->ShowNotification("Created Exterior Daylight Atmosphere", 1);
                        }
                    });
            });
            ctxMenu->show(pos);
        });
        editor->GetState().OutlinerTree = outliner;

        auto headerIconStyle = Engivix::UI::FIconButtonStyle()
            .iconColor(editor::EditorColors::TextSecondary)
            .iconColorHovered(editor::EditorColors::TextPrimary)
            .iconColorPressed(editor::EditorColors::TextPrimary)
            .normal(Engivix::UI::FBrush::Color({0, 0, 0, 0}))
            .hovered(Engivix::UI::FBrush::Color({1, 1, 1, 0.1f}))
            .pressed(Engivix::UI::FBrush::Color({1, 1, 1, 0.2f}))
            .size(24.0f)
            .iconSize(14.0f)
            .cornerRadius(4.0f);

        auto searchBox = SNew(SSearchBox).placeholder("Search Outliner...").style(Engivix::UI::Theme::searchBoxStyle());
        searchBox->onSearch([editor](const std::string& query) {
            editor->GetState().OutlinerFilter = query;
            OutlinerPanel::Refresh(editor);
        });

        auto folderBtn = SNew(SIconButton).icon("folder-plus").style(headerIconStyle).tooltip("Outliner Folders (Group Selected / Auto-Organize)");
        folderBtn->onClicked([editor, folderBtn]() {
            auto scene = Application::Get().GetActiveScene();
            if (!scene) return;
            auto menu = SNew(SMenu);
            auto& sel = editor->GetState().Selection;
            if (sel && !sel->SelectedEntities.empty()) {
                menu->addItem("Group Selected into Folder", [editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !editor->GetState().Selection) return;
                    std::string baseName = "Group";
                    auto prim = editor->GetState().Selection->GetPrimary();
                    if (prim != entt::null && s->GetRegistry().valid(prim) && s->GetRegistry().all_of<TagComponent>(prim)) {
                        std::string tag = s->GetRegistry().get<TagComponent>(prim).Tag;
                        size_t us = tag.find('_');
                        if (us != std::string::npos && us > 1) baseName = tag.substr(0, us);
                    }
                    for (auto e : editor->GetState().Selection->SelectedEntities) {
                        if (s->GetRegistry().valid(e) && s->GetRegistry().all_of<TagComponent>(e)) {
                            s->GetRegistry().get<TagComponent>(e).FolderPath = baseName;
                        }
                    }
                    Refresh(editor);
                    editor->ShowNotification("Grouped selected into folder '" + baseName + "'", 1);
                }, "folder-plus");
                menu->addItem("Move Selected to Root", [editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !editor->GetState().Selection) return;
                    for (auto e : editor->GetState().Selection->SelectedEntities) {
                        if (s->GetRegistry().valid(e) && s->GetRegistry().all_of<TagComponent>(e)) {
                            s->GetRegistry().get<TagComponent>(e).FolderPath.clear();
                        }
                    }
                    Refresh(editor);
                }, "folder");
            }
            menu->addItem("Auto-Organize by Prefix", [editor]() {
                auto s = Application::Get().GetActiveScene();
                if (!s) return;
                auto& reg = s->GetRegistry();
                int count = 0;
                for (auto e : reg.view<TagComponent>()) {
                    auto& tc = reg.get<TagComponent>(e);
                    const std::string& t = tc.Tag;
                    if (t.find("Wall") != std::string::npos) tc.FolderPath = "Environment/Walls";
                    else if (t.find("Pillar") != std::string::npos) tc.FolderPath = "Environment/Pillars";
                    else if (t.find("Torch") != std::string::npos) tc.FolderPath = "Environment/Torches";
                    else if (t.find("Floor") != std::string::npos || t.find("CenterRing") != std::string::npos) tc.FolderPath = "Environment/Ground";
                    else if (t.find("Hero") != std::string::npos || t.find("PlayerStart") != std::string::npos) tc.FolderPath = "Characters/Hero";
                    else if (t.find("Enemy") != std::string::npos) tc.FolderPath = "Characters/Enemies";
                    else if (t.find("Camera") != std::string::npos) tc.FolderPath = "Cameras";
                    else if (t.find("PostProcess") != std::string::npos || t.find("NavMesh") != std::string::npos) tc.FolderPath = "Volumes";
                    else if (size_t us = t.find('_'); us != std::string::npos && us > 1) tc.FolderPath = t.substr(0, us);
                    else continue;
                    count++;
                }
                Refresh(editor);
                editor->ShowNotification("Organized " + std::to_string(count) + " entities into Outliner folders", 1);
            }, "folder");
            menu->addItem("Clear All Folders", [editor]() {
                auto s = Application::Get().GetActiveScene();
                if (!s) return;
                auto& reg = s->GetRegistry();
                for (auto e : reg.view<TagComponent>()) {
                    reg.get<TagComponent>(e).FolderPath.clear();
                }
                Refresh(editor);
                editor->ShowNotification("Cleared all Outliner folders", 1);
            }, "trash");
            menu->show(folderBtn);
        });

        auto topBar = SNew(SHorizontalBox)
            + hSlot().autoWidth().vCenter().padding(FMargin{8, 4, 4, 4})[SNew(SIcon).iconName("list-filter").size(16.0f).color(editor::EditorColors::TextSecondary)]
            + hSlot().fill().vCenter().padding(FMargin{4, 4})[searchBox]
            + hSlot().autoWidth().vCenter().padding(FMargin{4, 4})[folderBtn]
            + hSlot().autoWidth().vCenter().padding(FMargin{4, 4})[SNew(SIconButton).icon("settings").style(headerIconStyle)];

        auto headerRow = SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(FMargin{0, 4, 0, 4})
            [
                SNew(SHorizontalBox)
                + hSlot().autoWidth().vCenter().padding(FMargin{8, 0, 6, 0})[SNew(SIcon).iconName("eye").size(14.0f).color(editor::EditorColors::TextSecondary)]
                + hSlot().fill().vCenter().padding(FMargin{4, 0})[SNew(STextBlock).text("Item Label").fontSize(11).color(editor::EditorColors::TextSecondary)]
                + hSlot().autoWidth().vCenter().padding(FMargin{4, 0, 16, 0})[SNew(STextBlock).text("Type").fontSize(11).color(editor::EditorColors::TextSecondary)]
            ];

        auto rootPanel = SNew(SVerticalBox)
            + vSlot().autoHeight()[topBar]
            + vSlot().autoHeight()[headerRow]
            + vSlot().fill()[outliner];

        rootPanel->onCanAcceptDrop([](const FDragDropEvent& event) -> bool {
            if (!FEntityDragDropOp::IsEntityDrag(event.operation)) return false;
            auto op = std::dynamic_pointer_cast<FEntityDragDropOp>(event.operation);
            if (op) {
                op->SetFeedback("Detach to Scene Root", true);
            }
            return true;
        });

        rootPanel->onDrop([editor](const FDragDropEvent& event) -> bool {
            if (!FEntityDragDropOp::IsEntityDrag(event.operation)) return false;
            auto op = std::dynamic_pointer_cast<FEntityDragDropOp>(event.operation);
            if (!op) return false;

            auto scene = Application::Get().GetActiveScene();
            if (!scene) return false;

            const auto& dragged = op->GetEntities();
            std::vector<std::shared_ptr<ICommand>> commands;
            for (auto childEnt : dragged) {
                if (scene->GetRegistry().valid(childEnt)) {
                    commands.push_back(std::make_shared<EntityReparentCommand>(scene, childEnt, entt::null));
                }
            }

            if (!commands.empty()) {
                auto composite = std::make_shared<CompositeCommand>(commands, "Detach to Root");
                CommandHistory::ExecuteCommand(composite);
                ((Engivix::EditorApp&)Engivix::Application::Get()).SetSceneDirty(true);
                Refresh(editor);
                editor->ShowNotification("Detached " + std::to_string(commands.size()) + " Actor(s) to Scene Root", 1);
                return true;
            }
            return false;
        });

        return rootPanel;
    }
}
