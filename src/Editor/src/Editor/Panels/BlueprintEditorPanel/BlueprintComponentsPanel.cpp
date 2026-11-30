#include "BlueprintEditorPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/NativeDialogs.h"
#include "SBlueprintPreview.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Widgets/Visual/SShadowBox.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include <filesystem>
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "Engivix/Core/CommandHistory.h"
namespace Engivix {

class AddComponentCommand : public Engivix::ICommand {
public:
    AddComponentCommand(std::weak_ptr<BlueprintEditorPanel::State> state, const std::vector<BlueprintAsset::BlueprintComponentNode>& nodes)
        : m_state(state), m_nodes(nodes) {}
        
    void Execute() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (const auto& node : m_nodes) {
            state->CurrentBlueprint->Components.push_back(node);
            BlueprintVariable var;
            var.Name = node.Name;
            var.Type = BlueprintVariableType::Component;
            var.Category = "Components";
            state->CurrentBlueprint->Variables.push_back(var);
        }
        RefreshUI(state);
    }
    
    void Undo() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& comps = state->CurrentBlueprint->Components;
        auto& vars = state->CurrentBlueprint->Variables;
        for (const auto& node : m_nodes) {
            comps.erase(std::remove_if(comps.begin(), comps.end(), [&](const auto& c) { return c.Id == node.Id; }), comps.end());
            vars.erase(std::remove_if(vars.begin(), vars.end(), [&](const auto& v) { return v.Name == node.Name && v.Type == BlueprintVariableType::Component; }), vars.end());
        }
        RefreshUI(state);
    }
    
    std::string GetDescription() const override { return "Add Component(s)"; }
    
private:
    void RefreshUI(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
        if (!state) return;
        if (state->ComponentsContainer) state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        if (state->VariablesContainer) state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    std::vector<BlueprintAsset::BlueprintComponentNode> m_nodes;
};

class DeleteComponentCommand : public Engivix::ICommand {
public:
    DeleteComponentCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId)
        : m_state(state), m_compId(compId) {
        auto s = m_state.lock();
        if (s && s->CurrentBlueprint) {
            auto& comps = s->CurrentBlueprint->Components;
            auto it = std::find_if(comps.begin(), comps.end(), [&](const auto& c) { return (uint64_t)c.Id == m_compId; });
            if (it != comps.end()) {
                m_deletedComp = *it;
                m_index = std::distance(comps.begin(), it);
                for (auto& child : comps) {
                    if ((uint64_t)child.ParentId == m_compId) m_childrenIds.push_back(child.Id);
                }
            }
        }
    }
    
    void Execute() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& comps = state->CurrentBlueprint->Components;
        auto& vars = state->CurrentBlueprint->Variables;
        comps.erase(std::remove_if(comps.begin(), comps.end(), [&](const auto& c) { return (uint64_t)c.Id == m_compId; }), comps.end());
        vars.erase(std::remove_if(vars.begin(), vars.end(), [&](const auto& v) { return v.Name == m_deletedComp.Name && v.Type == BlueprintVariableType::Component; }), vars.end());
        for (auto& child : comps) {
            if (std::find(m_childrenIds.begin(), m_childrenIds.end(), child.Id) != m_childrenIds.end()) {
                child.ParentId = 0;
            }
        }
        state->SelectedComponentName.clear();
        RefreshUI(state);
    }
    
    void Undo() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        auto& comps = state->CurrentBlueprint->Components;
        auto& vars = state->CurrentBlueprint->Variables;
        if (m_index >= 0 && m_index <= (int)comps.size()) comps.insert(comps.begin() + m_index, m_deletedComp);
        else comps.push_back(m_deletedComp);
        
        BlueprintVariable var;
        var.Name = m_deletedComp.Name;
        var.Type = BlueprintVariableType::Component;
        var.Category = "Components";
        vars.push_back(var);
        
        for (auto& child : comps) {
            if (std::find(m_childrenIds.begin(), m_childrenIds.end(), child.Id) != m_childrenIds.end()) {
                child.ParentId = m_compId;
            }
        }
        RefreshUI(state);
    }
    
    std::string GetDescription() const override { return "Delete Component"; }
    
private:
    void RefreshUI(const std::shared_ptr<BlueprintEditorPanel::State>& state) {
        if (!state) return;
        if (state->ComponentsContainer) state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        if (state->VariablesContainer) state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    uint64_t m_compId = 0;
    BlueprintAsset::BlueprintComponentNode m_deletedComp;
    int m_index = -1;
    std::vector<uint64_t> m_childrenIds;
};

class DuplicateComponentCommand : public Engivix::ICommand {
public:
    DuplicateComponentCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId)
        : m_state(state), m_compId(compId) {}

    void Execute() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (const auto& c : state->CurrentBlueprint->Components) {
            if ((uint64_t)c.Id == m_compId) {
                BlueprintAsset::BlueprintComponentNode copy = c;
                copy.Id = UUID();
                copy.Name = c.Name + "_Copy";
                copy.Position += glm::vec3(0.5f, 0.0f, 0.5f);
                state->CurrentBlueprint->Components.push_back(copy);
                m_addedId = (uint64_t)copy.Id;
                state->SelectedComponentName = copy.Name;
                break;
            }
        }
        if (state->ComponentsContainer) state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    void Undo() override {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint || m_addedId == 0) return;
        auto& comps = state->CurrentBlueprint->Components;
        comps.erase(std::remove_if(comps.begin(), comps.end(), [this](const auto& c) { return (uint64_t)c.Id == m_addedId; }), comps.end());
        if (state->SelectedComponentName.ends_with("_Copy")) state->SelectedComponentName.clear();
        if (state->ComponentsContainer) state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }

    std::string GetDescription() const override { return "Duplicate Component"; }

private:
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    uint64_t m_compId;
    uint64_t m_addedId = 0;
};

class RenameComponentCommand : public Engivix::ICommand {
public:
    RenameComponentCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId, const std::string& oldName, const std::string& newName)
        : m_state(state), m_compId(compId), m_oldName(oldName), m_newName(newName) {}
        
    void Execute() override { Rename(m_oldName, m_newName); }
    void Undo() override { Rename(m_newName, m_oldName); }
    std::string GetDescription() const override { return "Rename Component"; }
    
private:
    void Rename(const std::string& from, const std::string& to) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (auto& c : state->CurrentBlueprint->Components) {
            if ((uint64_t)c.Id == m_compId) {
                c.Name = to;
                if (state->SelectedComponentName == from) state->SelectedComponentName = to;
                break;
            }
        }
        for (auto& v : state->CurrentBlueprint->Variables) {
            if (v.Name == from && v.Type == BlueprintVariableType::Component) {
                v.Name = to;
                break;
            }
        }
        if (state->ComponentsContainer) state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        if (state->VariablesContainer) state->VariablesContainer->setContent(BlueprintEditorPanel::BuildMyBlueprintPanel(state));
        if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
    }
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    uint64_t m_compId;
    std::string m_oldName, m_newName;
};

class ReparentComponentCommand : public Engivix::ICommand {
public:
    ReparentComponentCommand(std::weak_ptr<BlueprintEditorPanel::State> state, uint64_t compId, uint64_t oldParent, uint64_t newParent)
        : m_state(state), m_compId(compId), m_oldParent(oldParent), m_newParent(newParent) {}
        
    void Execute() override { Reparent(m_newParent); }
    void Undo() override { Reparent(m_oldParent); }
    std::string GetDescription() const override { return "Reparent Component"; }
    
private:
    void Reparent(uint64_t target) {
        auto state = m_state.lock();
        if (!state || !state->CurrentBlueprint) return;
        for (auto& c : state->CurrentBlueprint->Components) {
            if ((uint64_t)c.Id == m_compId) {
                c.ParentId = target;
                break;
            }
        }
        if (state->ComponentsContainer) state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
        if (state->PreviewWidget) state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
    }
    std::weak_ptr<BlueprintEditorPanel::State> m_state;
    uint64_t m_compId, m_oldParent, m_newParent;
};


Ref<Engivix::UI::SWidget> BlueprintEditorPanel::BuildComponentsPanel(const std::shared_ptr<State>& state) {
    using namespace Engivix::UI;
    auto panel = SNew(SVerticalBox).spacing(4).p(6);

    // Header with Add Button
    auto header = SNew(SHorizontalBox).spacing(8);
    *header << hSlot().fill().vCenter()[
        SNew(STextBlock).text("COMPONENTS").bold().fontSize(11).color(glm::vec4(0.5f, 0.5f, 0.55f, 1.0f))
    ];
    
    auto addBtn = SNew(SButton)
        .text("+ Add")
        .color(glm::vec4(0.08f, 0.42f, 0.2f, 0.85f))
        .hovered(Set::Color(glm::vec4(0.1f, 0.52f, 0.25f, 1.0f)))
        .clicked(Set::Color(glm::vec4(0.06f, 0.35f, 0.16f, 1.0f)))
        .cornerRadius(6.0f)
        .padding(FMargin(10, 4))
        .dropShadow(glm::vec4(0.08f, 0.42f, 0.2f, 0.2f), 8.0f, glm::vec2(0.0f, 2.0f))
        .onClicked([state]() {
            if (!state || !state->CurrentBlueprint) return;
            
            glm::vec2 screenPos = Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition();
            
            struct ComponentMenuItem {
                std::string DisplayName;
                std::string Subtitle;
                std::string FilePath;
                ComponentType Type;
                std::string IconName;
                glm::vec4 IconColor;
                bool IsCustom = false;
            };

            std::vector<ComponentMenuItem> items = {
                { "Cube", "3D Solid Box", "EngineContent/models/Cube.glb", ComponentType::StaticMesh, "box", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Sphere", "3D Solid Ball", "EngineContent/models/Sphere.glb", ComponentType::StaticMesh, "sphere", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Plane", "2D Flat Surface", "EngineContent/models/Plane.glb", ComponentType::StaticMesh, "square", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Cylinder", "3D Tube Shape", "EngineContent/models/Cylinder.glb", ComponentType::StaticMesh, "cylinder", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Cone", "3D Pointed Cone", "EngineContent/models/Cone.glb", ComponentType::StaticMesh, "cone", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Capsule", "3D Pill Collider", "EngineContent/models/Capsule.glb", ComponentType::StaticMesh, "pill", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Torus", "3D Donut Shape", "EngineContent/models/Torus.glb", ComponentType::StaticMesh, "torus", glm::vec4(0.2f, 0.65f, 0.95f, 1.0f) },
                { "Camera", "Perspective Camera", "", ComponentType::Camera, "video", glm::vec4(0.9f, 0.9f, 0.9f, 1.0f) },
                { "Directional Light", "Sun Light", "", ComponentType::LightDirectional, "sun", glm::vec4(0.95f, 0.85f, 0.2f, 1.0f) },
                { "Point Light", "Omni Light", "", ComponentType::LightPoint, "sun", glm::vec4(0.95f, 0.85f, 0.2f, 1.0f) },
                { "Spot Light", "Cone Light", "", ComponentType::LightSpot, "sun", glm::vec4(0.95f, 0.85f, 0.2f, 1.0f) },
                { "Audio", "Sound Emitter", "", ComponentType::Audio, "volume-2", glm::vec4(0.95f, 0.4f, 0.4f, 1.0f) },
                { "Box Collision", "Box Trigger", "", ComponentType::CollisionBox, "square", glm::vec4(0.4f, 0.95f, 0.4f, 1.0f) },
                { "Sphere Collision", "Sphere Trigger", "", ComponentType::CollisionSphere, "circle", glm::vec4(0.4f, 0.95f, 0.4f, 1.0f) },
                { "Capsule Collision", "Capsule Trigger", "", ComponentType::CollisionCapsule, "pill", glm::vec4(0.4f, 0.95f, 0.4f, 1.0f) },
                { "Particle System", "VFX Emitter", "", ComponentType::ParticleSystem, "wind", glm::vec4(0.8f, 0.4f, 0.95f, 1.0f) },
                { "Custom Mesh...", "Import OBJ, FBX, GLTF, GLB", "", ComponentType::StaticMesh, "upload-cloud", glm::vec4(0.4f, 0.8f, 0.5f, 1.0f), true }
            };

            auto popupContentWrapper = SNew(SVerticalBox).spacing(8).padding(6).widget;
            
            FSearchBoxStyle sbStyle;
            sbStyle.background(FBrush::Color({0.06f, 0.06f, 0.08f, 0.5f}));
            sbStyle.backgroundFocused(FBrush::Color({0.08f, 0.08f, 0.10f, 0.7f}));
            sbStyle.border(FBrush::Color({1.0f, 1.0f, 1.0f, 0.1f}));
            sbStyle.borderFocused(FBrush::Color({0.12f, 0.53f, 0.9f, 0.8f}));
            sbStyle.text(FBrush::Color({0.95f, 0.95f, 0.95f, 1.0f}));
            sbStyle.placeholder(FBrush::Color({0.5f, 0.5f, 0.55f, 0.8f}));
            sbStyle.icon(FBrush::Color({0.6f, 0.6f, 0.65f, 0.9f}));
            sbStyle.cornerRadius(8.0f);
            sbStyle.borderWidth(1.0f);
            sbStyle.padding(FMargin(8, 6));

            auto searchBox = SNew(SSearchBox)
                .placeholder("Search Components...")
                .style(sbStyle)
                .widget;
                
            auto listContainer = SNew(SVerticalBox).spacing(4).widget;
            auto listScrollBox = SNew(SScrollBox)[listContainer].widget;

            *popupContentWrapper << searchBox;
            *popupContentWrapper << vSlot().fill(1.0f)[listScrollBox];

            auto rebuildList = [state, listContainer, items](const std::string& filterText) mutable {
                listContainer->clearSlots();
                
                std::string filterLower = filterText;
                std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(), ::tolower);
                
                bool hasBasicShapes = false;
                bool hasCustom = false;
                
                for (const auto& item : items) {
                    std::string nameLower = item.DisplayName;
                    std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                    if (filterText.empty() || nameLower.find(filterLower) != std::string::npos) {
                        if (!item.IsCustom) hasBasicShapes = true;
                        else hasCustom = true;
                    }
                }
                
                if (hasBasicShapes) {
                    *listContainer << 
                        SNew(SBorder)
                            .backgroundColor(glm::vec4(1.0f, 1.0f, 1.0f, 0.03f))
                            .padding(FMargin(8, 4))
                            .cornerRadius(4.0f)
                            [
                                SNew(STextBlock)
                                    .text("STANDARD COMPONENTS")
                                    .bold()
                                    .fontSize(8.5f)
                                    .color(glm::vec4(0.5f, 0.6f, 0.75f, 0.8f))
                            ]
                    ;
                    for (const auto& item : items) {
                        if (item.IsCustom) continue;
                        
                        std::string nameLower = item.DisplayName;
                        std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                        if (!filterText.empty() && nameLower.find(filterLower) == std::string::npos) continue;
                        
                        auto textContainer = SNew(SVerticalBox).spacing(1);
                        *textContainer << vSlot().autoHeight()[
                            SNew(STextBlock).text(item.DisplayName).fontSize(11).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
                        ];
                        *textContainer << vSlot().autoHeight()[
                            SNew(STextBlock).text(item.Subtitle).fontSize(8.5f).color(glm::vec4(0.55f, 0.55f, 0.6f, 1.0f))
                        ];

                        auto itemRow = SNew(SHorizontalBox).spacing(10).padding(8, 6);
                        *itemRow << hSlot().autoWidth().vCenter()[
                            SNew(SIcon).iconName(item.IconName).size(16.0f).color(item.IconColor)
                        ];
                        *itemRow << hSlot().fill().vCenter()[textContainer];
                        
                        auto btn = SNew(SButton)
                            [itemRow]
                            .normal(Set::Color(glm::vec4(0, 0, 0, 0)))
                            .cornerRadius(6.0f)
                            .hovered(Set::Color(glm::vec4(1.0f, 1.0f, 1.0f, 0.08f)))
                            .clicked(Set::Color(glm::vec4(1.0f, 1.0f, 1.0f, 0.04f)))
                            .padding(FMargin(0))
                            .onClicked([state, item]() {
                                if (state && state->CurrentBlueprint) {
                                    BlueprintAsset::BlueprintComponentNode node;
                                    node.AssetPath = item.FilePath;
                                    node.Type = item.Type;
                                    node.Name = item.DisplayName;
                                    // Generate unique name
                                    int counter = 1;
                                    bool unique = false;
                                    while(!unique) {
                                        unique = true;
                                        for(auto& c : state->CurrentBlueprint->Components) {
                                            if(c.Name == node.Name) { unique = false; break; }
                                        }
                                        if(!unique) node.Name = item.DisplayName + "_" + std::to_string(counter++);
                                    }
                                    auto cmd = std::make_shared<AddComponentCommand>(state, std::vector<BlueprintAsset::BlueprintComponentNode>{node});
                                    Engivix::CommandHistory::ExecuteCommand(cmd);
                                }
                                PopupManager::get().dismissOpenPopups();
                            });
                        *listContainer << btn;
                    }
                }
                
                if (hasCustom) {
                    if (hasBasicShapes) {
                        *listContainer << SNew(SSpacer).height(8);
                    }
                    *listContainer << 
                        SNew(SBorder)
                            .backgroundColor(glm::vec4(1.0f, 1.0f, 1.0f, 0.03f))
                            .padding(FMargin(8, 4))
                            .cornerRadius(4.0f)
                            [
                                SNew(STextBlock)
                                    .text("CUSTOM")
                                    .bold()
                                    .fontSize(8.5f)
                                    .color(glm::vec4(0.5f, 0.6f, 0.75f, 0.8f))
                            ]
                    ;
                    for (const auto& item : items) {
                        if (!item.IsCustom) continue;
                        
                        std::string nameLower = item.DisplayName;
                        std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
                        if (!filterText.empty() && nameLower.find(filterLower) == std::string::npos) continue;
                        
                        auto textContainer = SNew(SVerticalBox).spacing(1);
                        *textContainer << vSlot().autoHeight()[
                            SNew(STextBlock).text(item.DisplayName).fontSize(11).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
                        ];
                        *textContainer << vSlot().autoHeight()[
                            SNew(STextBlock).text(item.Subtitle).fontSize(8.5f).color(glm::vec4(0.55f, 0.55f, 0.6f, 1.0f))
                        ];

                        auto itemRow = SNew(SHorizontalBox).spacing(10).padding(8, 6);
                        *itemRow << hSlot().autoWidth().vCenter()[
                            SNew(SIcon).iconName(item.IconName).size(16.0f).color(item.IconColor)
                        ];
                        *itemRow << hSlot().fill().vCenter()[textContainer];
                        
                        auto btn = SNew(SButton)
                            [itemRow]
                            .normal(Set::Color(glm::vec4(0, 0, 0, 0)))
                            .cornerRadius(6.0f)
                            .hovered(Set::Color(glm::vec4(1.0f, 1.0f, 1.0f, 0.08f)))
                            .clicked(Set::Color(glm::vec4(1.0f, 1.0f, 1.0f, 0.04f)))
                            .padding(FMargin(0))
                            .onClicked([state]() {
                                auto files = NativeDialogs::PickFiles();
                                std::vector<BlueprintAsset::BlueprintComponentNode> nodes_to_add;
                                for (const auto& file : files) {
                                    std::string ext = std::filesystem::path(file).extension().string();
                                    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                                    if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".exmesh") {
                                        BlueprintAsset::BlueprintComponentNode node;
                                        node.AssetPath = file;
                                        node.Name = std::filesystem::path(file).stem().string();
                                        int counter = 1;
                                        bool unique = false;
                                        while(!unique) {
                                            unique = true;
                                            for(auto& c : state->CurrentBlueprint->Components) {
                                                if(c.Name == node.Name) { unique = false; break; }
                                            }
                                            if(!unique) node.Name = std::filesystem::path(file).stem().string() + "_" + std::to_string(counter++);
                                        }
                                        nodes_to_add.push_back(node);
                                    }
                                }
                                if (!nodes_to_add.empty()) {
                                    auto cmd = std::make_shared<AddComponentCommand>(state, nodes_to_add);
                                    Engivix::CommandHistory::ExecuteCommand(cmd);
                                }
                                PopupManager::get().dismissOpenPopups();
                            });
                        *listContainer << btn;
                    }
                }
            };

            rebuildList("");
            searchBox->onTextChanged([rebuildList](const std::string& text) mutable {
                rebuildList(text);
            });

            auto popupBorder = SNew(SBorder)
                .glass()
                .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.85f))
                .borderColor(glm::vec4(1.0f, 1.0f, 1.0f, 0.12f))
                .borderThickness(1.0f)
                .cornerRadius(12.0f)
                .padding(6)
                [
                    SNew(SBox)
                        .widthOverride(280.0f)
                        .heightOverride(380.0f)
                        [popupContentWrapper]
                ];

            auto popupShadow = SNew(SShadowBox)
                .cornerRadius(12.0f)
                .backgroundColor(glm::vec4(0.0f, 0.0f, 0.0f, 0.0f));

            popupShadow->shadowColor(glm::vec4(0.0f, 0.0f, 0.0f, 0.65f));
            popupShadow->shadowBlur(16.0f);
            popupShadow->shadowOffset(glm::vec2(0.0f, 6.0f));
            popupShadow->setContent(popupBorder);

            auto popup = SNew(SPopup)[popupShadow];
            popup->show(screenPos);
            PopupManager::get().addPopup(popup).anchorPoint(screenPos).orientation(Engivix::UI::EPopupOrientation::Below).autoFlip(true);
        });
    *header << hSlot().autoWidth().vCenter()[addBtn];
    
    *panel << vSlot().autoHeight()[header];

    // Separator
    *panel << vSlot().autoHeight()[
        SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.17f, 1.0f)).heightOverride(1.0f)[SNew(SSpacer).height(1)]
    ];

    // Component Tree list
    std::string bpName = "BP_Asset";
    if (state && state->CurrentBlueprint && !state->CurrentBlueprint->BlueprintName.empty()) {
        bpName = state->CurrentBlueprint->BlueprintName;
    } else if (state && !state->CurrentFilePath.empty()) {
        bpName = std::filesystem::path(state->CurrentFilePath).stem().string();
    }

    auto outliner = SNew(STreeView);
    outliner->style(editor::EditorStyles::OutlinerStyle());
    
    // Self Node
    auto selfNode = CreateRef<FTreeNode>("-1", bpName + " (Self)");
    selfNode->userData = (void*)(uintptr_t)-1;
    selfNode->icon = "box";
    selfNode->iconColor = glm::vec4(0.3f, 0.6f, 0.9f, 1.0f);
    selfNode->expanded = true;
    outliner->addRoot(selfNode);
    
    // DefaultSceneRoot Node
    auto rootNode = CreateRef<FTreeNode>("0", "DefaultSceneRoot");
    rootNode->userData = (void*)(uintptr_t)0;
    rootNode->icon = "circle";
    rootNode->iconColor = glm::vec4(0.7f, 0.7f, 0.7f, 1.0f);
    rootNode->expanded = true;
    selfNode->addChild(rootNode);

    std::unordered_map<uint64_t, Ref<FTreeNode>> nodeMap;
    nodeMap[0] = rootNode;
    
    Ref<FTreeNode> selectedNodeToFocus = state->SelectedComponentName.empty() ? selfNode : nullptr;
    
    if (state && state->CurrentBlueprint) {
        for (auto& comp : state->CurrentBlueprint->Components) {
            auto node = CreateRef<FTreeNode>(std::to_string((uint64_t)comp.Id), comp.Name);
            node->userData = (void*)(uintptr_t)comp.Id;
            node->icon = "box";
            node->iconColor = glm::vec4(0.2f, 0.7f, 0.9f, 1.0f);
            node->expanded = true;
            nodeMap[(uint64_t)comp.Id] = node;
            
            if (state->SelectedComponentName == comp.Name) {
                selectedNodeToFocus = node;
            }
        }
        
        for (auto& comp : state->CurrentBlueprint->Components) {
            auto node = nodeMap[(uint64_t)comp.Id];
            uint64_t parentId = (uint64_t)comp.ParentId;
            if (nodeMap.find(parentId) != nodeMap.end()) {
                nodeMap[parentId]->addChild(node);
            } else {
                rootNode->addChild(node);
            }
        }
    }
    
    if (selectedNodeToFocus) {
        outliner->selectNode(selectedNodeToFocus, false);
    }
    
    outliner->onMultiSelectionChanged([state](const std::vector<Ref<Engivix::UI::FTreeNode>>& nodes, EInputMods mods) {
        if (!state) return;
        if (nodes.empty()) return; // Don't clear selection on empty to prevent flicker
        auto node = nodes.front();
        uint64_t id = (uint64_t)(uintptr_t)node->userData;
        
        state->SelectedVariableName.clear();
        state->SelectedLocalVariableName.clear();
        state->SelectedFunctionName.clear();
        state->SelectedNode.reset();
        
        if (id == (uint64_t)-1) {
            state->SelectedComponentName = "__SELF__";
        } else if (id == 0) {
            state->SelectedComponentName = "DefaultSceneRoot";
        } else if (state->CurrentBlueprint) {
            for (auto& comp : state->CurrentBlueprint->Components) {
                if ((uint64_t)comp.Id == id) {
                    state->SelectedComponentName = comp.Name;
                    break;
                }
            }
        }
        
        if (state->PropertiesContainer) {
            state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
        }
    });
    
    outliner->onNodeDropped([state](Ref<FTreeNode> dragged, Ref<FTreeNode> target, EDropPosition pos) {
        if (!dragged || !target || dragged == target || !state || !state->CurrentBlueprint) return;
        
        uint64_t childId = (uint64_t)(uintptr_t)dragged->userData;
        uint64_t targetId = (uint64_t)(uintptr_t)target->userData;
        
        if (childId == (uint64_t)-1 || childId == 0) return; // Cannot drag self or root
        
        // If dropping on Self, redirect to Root
        if (targetId == (uint64_t)-1) targetId = 0;
        
        // Check for cyclic dependency
        bool cyclic = false;
        uint64_t currentParent = targetId;
        while (currentParent != 0 && currentParent != (uint64_t)-1) {
            if (currentParent == childId) { cyclic = true; break; }
            bool found = false;
            for (const auto& c : state->CurrentBlueprint->Components) {
                if ((uint64_t)c.Id == currentParent) {
                    currentParent = (uint64_t)c.ParentId;
                    found = true;
                    break;
                }
            }
            if (!found) break;
        }
        
        if (cyclic) return;

        for (auto& c : state->CurrentBlueprint->Components) {
            if ((uint64_t)c.Id == childId) {
                uint64_t newParent = pos == EDropPosition::Onto ? targetId : 0;
                if ((uint64_t)c.ParentId != newParent) {
                    auto cmd = std::make_shared<ReparentComponentCommand>(state, childId, (uint64_t)c.ParentId, newParent);
                    Engivix::CommandHistory::ExecuteCommand(cmd);
                }
                break;
            }
        }
    });
    
    outliner->onContextMenu([state](Ref<FTreeNode> node, glm::vec2 pos) {
        if (!node || !state || !state->CurrentBlueprint) return;
        uint64_t id = (uint64_t)(uintptr_t)node->userData;
        
        auto ctxMenu = SNew(SMenu);
        if (id == (uint64_t)-1) {
            ctxMenu->addItem("Class Settings", [state]() {
                state->SelectedComponentName = "__SELF__";
                if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
            }, "sliders");
            ctxMenu->addItem("Class Defaults", [state]() {
                state->SelectedComponentName = "__SELF__";
                if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
            }, "settings");
            ctxMenu->show(pos);
            return;
        }

        if (id == 0) {
            ctxMenu->addItem("DefaultSceneRoot Details", [state]() {
                state->SelectedComponentName = "DefaultSceneRoot";
                if (state->PropertiesContainer) state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
            }, "info");
            ctxMenu->show(pos);
            return;
        }

        ctxMenu->addItem("Rename", [weakState = std::weak_ptr<BlueprintEditorPanel::State>(state), node, id]() {
            auto dialog = SNew(SFormDialog); dialog->construct(); dialog->title("Rename Component"); dialog->size({300, 150});
            auto nameInput = SNew(SEditableText).text(node->label); dialog->addInputSection("New Name:", nameInput);
            WeakRef<SFormDialog> weakDialog = dialog;
            WeakRef<SEditableText> weakNameInput = nameInput.widget;
            dialog->addAction("Cancel", [weakDialog]() {
                if (auto d = weakDialog.lock()) d->close(false);
            });
            dialog->addAction("Rename", [weakState, weakDialog, weakNameInput, id]() {
                auto state = weakState.lock();
                auto nameInputWidget = weakNameInput.lock();
                if (state && state->CurrentBlueprint && nameInputWidget) {
                    std::string newName = nameInputWidget->getText();
                    for (auto& c : state->CurrentBlueprint->Components) {
                        if ((uint64_t)c.Id == id) {
                            if (c.Name != newName) {
                                auto cmd = std::make_shared<RenameComponentCommand>(state, id, c.Name, newName);
                                Engivix::CommandHistory::ExecuteCommand(cmd);
                            }
                            break;
                        }
                    }
                }
                if (auto d = weakDialog.lock()) d->close(true);
            });
            dialog->show();
        }, "edit", "F2");

        ctxMenu->addItem("Duplicate", [state, id]() {
            auto cmd = std::make_shared<DuplicateComponentCommand>(state, id);
            Engivix::CommandHistory::ExecuteCommand(cmd);
        }, "copy", "Ctrl+D");

        ctxMenu->addSeparator();

        ctxMenu->addItem("Delete", [state, id]() {
            auto cmd = std::make_shared<DeleteComponentCommand>(state, id);
            Engivix::CommandHistory::ExecuteCommand(cmd);
        }, "trash", "Del");

        ctxMenu->show(pos);
    });

    *panel << vSlot().fill()[outliner];

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
        .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        [panel];
}

}
