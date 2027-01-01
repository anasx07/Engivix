#include "DetailCustomizations_Internal.h"
#include "Editor/Viewport/LevelViewportClient.h"
#include "Engivix/Scene/WorldStreamingSystem.h"
#include "Engivix/AI/BehaviorTree.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Core/VFS.h"
#include "Editor/NativeDialogs.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include <algorithm>
#include <cctype>
#include <limits>

namespace Engivix {
    void MeshRendererCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<MeshRendererComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void SpriteRendererCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<SpriteRendererComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void DirectionalLightCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<DirectionalLightComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void PointLightCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<PointLightComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void CameraCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<CameraComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void Rigidbody2DCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<Rigidbody2DComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void CapsuleColliderCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<CapsuleColliderComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void BoxColliderCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<BoxColliderComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void SphereColliderCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<SphereColliderComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void RigidbodyCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<RigidbodyComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void NativeScriptCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<NativeScriptComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void SkySphereCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<SkySphereComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void PostProcessVolumeCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<PostProcessVolumeComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void ReflectionProbeCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<ReflectionProbeComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void UICustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        GenericReflectionCustomization<UIComponent>().CustomizeDetailsMulti(entities, scene, editor, detailsContent);
    }

    void Rigidbody2DCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<Rigidbody2DComponent>()) {
                    auto& rb2d = entity.GetComponent<Rigidbody2DComponent>();
                    auto bodyTypeCombo = SNew(SComboBox);
                    bodyTypeCombo->addItem("Static"); bodyTypeCombo->addItem("Kinematic"); bodyTypeCombo->addItem("Dynamic");
                    bodyTypeCombo->selectIndex((int)rb2d.Type);
                    bodyTypeCombo->onSelectionChanged([entID](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<Rigidbody2DComponent>(entID);
                            comp.Type = (Rigidbody2DComponent::BodyType)index;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Rigidbody2DComponent>>(scene, entID, comp));
                        }
                    });
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Rigidbody 2D").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Body Type") ] + hSlot().fill()[bodyTypeCombo] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Fixed Rotation") ] + hSlot().fill()[
                                SNew(SCheckbox).isChecked(rb2d.FixedRotation).onChanged([entID](bool b) {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        auto comp = scene->GetRegistry().get<Rigidbody2DComponent>(entID);
                                        comp.FixedRotation = b;
                                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<Rigidbody2DComponent>>(scene, entID, comp));
                                    }
                                })
                            ]]
                        ]
                    ;
                }
    }

    void RigidbodyCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        entt::entity entID = entity.GetHandle();
        if (entity.HasComponent<RigidbodyComponent>()) {
                    auto& rb = entity.GetComponent<RigidbodyComponent>();
                    auto bodyTypeCombo = SNew(SComboBox);
                    bodyTypeCombo->addItem("Static"); bodyTypeCombo->addItem("Kinematic"); bodyTypeCombo->addItem("Dynamic");
                    bodyTypeCombo->selectIndex((int)rb.Type);
                    bodyTypeCombo->onSelectionChanged([entID](int index, const Engivix::UI::FComboBoxItem&) {
                        if (auto scene = Application::Get().GetActiveScene()) {
                            auto comp = scene->GetRegistry().get<RigidbodyComponent>(entID);
                            comp.Type = (RigidbodyComponent::BodyType)index;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RigidbodyComponent>>(scene, entID, comp));
                        }
                    });
                    *detailsContent << 
                        SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                        [
                            SNew(SVerticalBox).spacing(8)
                            + vSlot().autoHeight()[ SNew(STextBlock).text("Rigidbody").bold().fontSize(13) ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Body Type") ] + hSlot().fill()[bodyTypeCombo] ]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(70).vCenter()[ SNew(SLabel).text("Mass") ] + hSlot().fill()[
                                BindProperty<RigidbodyComponent>(SNew(SNumberField), Application::Get().GetActiveScene(), entID, &RigidbodyComponent::Mass)
                            ]]
                            + vSlot().autoHeight()[ SNew(SHorizontalBox) + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Continuous CD") ] + hSlot().fill()[
                                BindProperty<RigidbodyComponent>(SNew(SCheckbox), Application::Get().GetActiveScene(), entID, &RigidbodyComponent::UseCCD, [entID]() {
                                    if (auto scene = Application::Get().GetActiveScene()) {
                                        if (auto pw = scene->GetPhysicsWorld()) {
                                            const auto& rbComp = scene->GetRegistry().get<RigidbodyComponent>(entID);
                                            pw->SetUseCCD((uint32_t)entID, rbComp.UseCCD);
                                        }
                                    }
                                })
                            ]]
                        ]
                    ;
                }
    }

    void AddComponentCustomization::ShowMenu(Entity entity, EditorUI* editor, Ref<Engivix::UI::SWidget> anchor) {
        using namespace Engivix::UI;
        if (!entity) return;
        entt::entity entID = entity.GetHandle();
        if (auto scene = Application::Get().GetActiveScene()) {
            auto menu = SNew(SMenu);
            if (!entity.HasComponent<MeshRendererComponent>()) menu->addItem("Mesh Renderer", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<MeshRendererComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_mesh");
            if (!entity.HasComponent<SpriteRendererComponent>()) menu->addItem("Sprite Renderer", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SpriteRendererComponent>(glm::vec4{1,1,1,1}); DetailsPanel::Refresh(editor); } }, "image");
            if (!entity.HasComponent<CameraComponent>()) menu->addItem("Camera", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<CameraComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_camera");
            if (!entity.HasComponent<DirectionalLightComponent>()) menu->addItem("Directional Light", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<DirectionalLightComponent>(); DetailsPanel::Refresh(editor); } }, "light_sun");
            if (!entity.HasComponent<PointLightComponent>()) menu->addItem("Point Light", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<PointLightComponent>(); DetailsPanel::Refresh(editor); } }, "light_point");
            if (!entity.HasComponent<PostProcessVolumeComponent>()) menu->addItem("PostProcess Volume", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { auto& comp = Entity{entID, s.get()}.AddComponent<PostProcessVolumeComponent>(); comp.Unbound = true; DetailsPanel::Refresh(editor); } }, "volume_data");
            if (!entity.HasComponent<SkySphereComponent>()) menu->addItem("Sky Atmosphere", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SkySphereComponent>(); DetailsPanel::Refresh(editor); } }, "mat_sphere_sky");
            if (!entity.HasComponent<ReflectionProbeComponent>()) menu->addItem("Reflection Probe", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<ReflectionProbeComponent>(); DetailsPanel::Refresh(editor); } }, "lightprobe_cubemap");
            if (!entity.HasComponent<NativeScriptComponent>()) menu->addItem("Script", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<NativeScriptComponent>(); DetailsPanel::Refresh(editor); } }, "file-code");
            if (!entity.HasComponent<UIComponent>()) menu->addItem("UI Component", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<UIComponent>(); DetailsPanel::Refresh(editor); } }, "layout");
            if (!entity.HasComponent<BlueprintComponent>()) menu->addItem("Blueprint", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<BlueprintComponent>(); DetailsPanel::Refresh(editor); } }, "nodetree");
            if (!entity.HasComponent<AttributeSetComponent>()) menu->addItem("Attribute Set", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AttributeSetComponent>(); DetailsPanel::Refresh(editor); } }, "sliders");
            if (!entity.HasComponent<BehaviorTreeComponent>()) menu->addItem("Behavior Tree", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<BehaviorTreeComponent>(); DetailsPanel::Refresh(editor); } }, "workflow");
            if (!entity.HasComponent<AudioSourceComponent>()) menu->addItem("Audio Source", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AudioSourceComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_speaker");
            if (!entity.HasComponent<AudioListenerComponent>()) menu->addItem("Audio Listener", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AudioListenerComponent>(); DetailsPanel::Refresh(editor); } }, "speaker");
            if (!entity.HasComponent<VehicleAudioComponent>()) menu->addItem("Vehicle Audio", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<VehicleAudioComponent>(); DetailsPanel::Refresh(editor); } }, "speaker");
            if (!entity.HasComponent<AudioReverbZoneComponent>()) menu->addItem("Audio Reverb Zone", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<AudioReverbZoneComponent>(); DetailsPanel::Refresh(editor); } }, "volume_data");
            if (!entity.HasComponent<RibbonTrailComponent>()) menu->addItem("Ribbon Trail", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<RibbonTrailComponent>(); DetailsPanel::Refresh(editor); } }, "sparkles");
            if (!entity.HasComponent<ParticleEmitterComponent>()) menu->addItem("Particle Emitter", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<ParticleEmitterComponent>(); DetailsPanel::Refresh(editor); } }, "flame");
            if (!entity.HasComponent<VATCrowdComponent>()) menu->addItem("VAT Crowd", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<VATCrowdComponent>(); DetailsPanel::Refresh(editor); } }, "users");
            if (!entity.HasComponent<SocketAttachmentComponent>()) menu->addItem("Socket Attachment", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SocketAttachmentComponent>(); DetailsPanel::Refresh(editor); } }, "link");

            Ref<Engivix::UI::SMenu> physicsMenu = SNew(SMenu);
            if (!entity.HasComponent<RigidbodyComponent>()) physicsMenu->addItem("Rigidbody 3D", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<RigidbodyComponent>(); DetailsPanel::Refresh(editor); } }, "rigidbody");
            if (!entity.HasComponent<CapsuleColliderComponent>()) physicsMenu->addItem("Capsule Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<CapsuleColliderComponent>(); DetailsPanel::Refresh(editor); } }, "mesh_capsule");
            if (!entity.HasComponent<BoxColliderComponent>()) physicsMenu->addItem("Box Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<BoxColliderComponent>(); DetailsPanel::Refresh(editor); } }, "mesh_cube");
            if (!entity.HasComponent<SphereColliderComponent>()) physicsMenu->addItem("Sphere Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<SphereColliderComponent>(); DetailsPanel::Refresh(editor); } }, "mesh_uvsphere");
            if (!entity.HasComponent<MeshColliderComponent>()) physicsMenu->addItem("Mesh Collider", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<MeshColliderComponent>(); DetailsPanel::Refresh(editor); } }, "outliner_ob_mesh");
            if (!entity.HasComponent<CharacterMovementComponent>()) physicsMenu->addItem("Character Movement", [entID, editor]() { if (auto s = Application::Get().GetActiveScene()) { Entity{entID, s.get()}.AddComponent<CharacterMovementComponent>(); DetailsPanel::Refresh(editor); } }, "armature_data");

            auto physicsItem = Engivix::CreateRef<Engivix::UI::SMenuItem>();
            physicsItem->label("Physics");
            physicsItem->icon("physics");
            physicsItem->submenu(physicsMenu);
            menu->addItem(physicsItem);

            if (anchor) { menu->show(anchor); } else { menu->show(Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition()); }
        }
    }

    void VehicleCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (!entity.HasComponent<VehicleComponent>()) return;

        entt::entity entID = entity.GetHandle();
        auto& vc = entity.GetComponent<VehicleComponent>();
        const bool isExpert = DetailsPanel::IsExpertMode("VehicleComponent");

        auto box = SNew(SVerticalBox).spacing(6);

        auto addSectionTitle = [&](const std::string& title) {
            *box << vSlot().autoHeight().padding(0, 4, 0, 1)[
                SNew(STextBlock).text(title).bold().fontSize(11).color(glm::vec4(0.55f, 0.72f, 0.95f, 1.0f))
            ];
        };

        auto addFloatRow = [&](const std::string& label, const std::string& tooltip, float value, float minVal, float maxVal, auto setter) {
            auto spin = SNew(SNumberField).value(value).min(minVal).max(maxVal);
            spin->onValueChanged([entID, setter](float v) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                        auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                        setter(comp, v);
                        comp.Preset = static_cast<int>(VehiclePreset::Custom);
                        comp.LastAppliedPreset = comp.Preset;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                    }
                }
            });
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(125).vCenter()[ SNew(SLabel).text(label).tooltip(tooltip) ]
                + hSlot().fill()[ spin ]
            ];
        };

        auto addIntRow = [&](const std::string& label, const std::string& tooltip, int value, int minVal, int maxVal, auto setter) {
            auto spin = SNew(SNumberField).value(static_cast<float>(value)).min(static_cast<float>(minVal)).max(static_cast<float>(maxVal));
            spin->type(SNumberField::EType::Integer);
            spin->onValueChanged([entID, setter](float v) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                        auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                        setter(comp, static_cast<int>(std::round(v)));
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                    }
                }
            });
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(125).vCenter()[ SNew(SLabel).text(label).tooltip(tooltip) ]
                + hSlot().fill()[ spin ]
            ];
        };

        // ── Basic: Physics Mode (Simulation vs Arcade) ───────────────────────
        auto makePhysModeBtn = [&](const std::string& label, const std::string& tip, int mode) {
            const bool active = (vc.PhysicsMode == mode);
            return SNew(SButton)
                .text(label)
                .padding(6, 4)
                .color(active ? glm::vec4(0.18f, 0.48f, 0.85f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.23f, 1.0f))
                .tooltip(tip)
                .onClicked([entID, editor, mode]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                            comp.PhysicsMode = mode;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    }
                });
        };
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(125).vCenter()[ SNew(SLabel).text("Physics Mode").tooltip("Simulation: true rigid-body per-wheel suspension & tipping (default). Arcade: stabilized casual handling.") ]
            + hSlot().fill()[
                SNew(SHorizontalBox).spacing(3)
                + hSlot().fill()[ makePhysModeBtn("Simulation", "Full rigid-body Jolt physics: real per-wheel suspension forces, weight transfer, ledge tipping, and rollovers.", static_cast<int>(VehiclePhysicsMode::Simulation)) ]
                + hSlot().fill()[ makePhysModeBtn("Arcade", "Stabilized arcade driving: never flips or tips over ledges.", static_cast<int>(VehiclePhysicsMode::Arcade)) ]
            ]
        ];

        // ── Basic: Reusable .exveh Config Asset (Save / Load across cars) ───
        addSectionTitle("CONFIG ASSET (.EXVEH)");
        {
            const std::string cfgLabel = vc.ConfigAssetPath.empty()
                ? "(Inline — no .exveh linked)"
                : std::filesystem::path(vc.ConfigAssetPath).filename().string();
            auto saveBtn = SNew(SButton)
                .text("Save .exveh")
                .padding(6, 4)
                .color(glm::vec4(0.18f, 0.42f, 0.28f, 1.0f))
                .tooltip("Export all handling, suspension, drivetrain, and physics settings to a reusable .exveh asset.")
                .onClicked([entID, editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleComponent>(entID)) return;
                    auto picked = NativeDialogs::SaveFile(L"Engivix Vehicle Config (*.exveh)", L"*.exveh", L"exveh");
                    if (!picked || picked->empty()) return;
                    auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                    if (comp.SaveToAsset(*picked)) {
                        comp.ConfigAssetPath = VFS::ToVirtualPath(*picked);
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });
            auto loadBtn = SNew(SButton)
                .text("Load .exveh")
                .padding(6, 4)
                .color(glm::vec4(0.18f, 0.48f, 0.85f, 1.0f))
                .tooltip("Load a shared .exveh vehicle config onto this car (preserves this car's wheel slots).")
                .onClicked([entID, editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleComponent>(entID)) return;
                    auto picked = NativeDialogs::OpenFile(L"Engivix Vehicle Config (*.exveh)", L"*.exveh");
                    if (!picked || picked->empty()) return;
                    auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                    if (comp.LoadFromAsset(*picked)) {
                        comp.ConfigAssetPath = VFS::ToVirtualPath(*picked);
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                        DetailsPanel::Refresh(editor);
                    }
                });
            auto clearBtn = SNew(SButton)
                .text("Clear")
                .padding(6, 4)
                .color(glm::vec4(0.24f, 0.24f, 0.28f, 1.0f))
                .tooltip("Unlink .exveh asset and keep current values inline.")
                .onClicked([entID, editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleComponent>(entID)) return;
                    auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                    comp.ConfigAssetPath.clear();
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                });

            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(125).vCenter()[ SNew(SLabel).text("Config File").tooltip(vc.ConfigAssetPath.empty() ? "No .exveh config linked." : vc.ConfigAssetPath) ]
                + hSlot().fill().vCenter()[ SNew(STextBlock).text(cfgLabel).color(vc.ConfigAssetPath.empty() ? glm::vec4(0.65f, 0.68f, 0.72f, 1.0f) : glm::vec4(0.45f, 0.85f, 0.55f, 1.0f)).fontSize(11) ]
            ];
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(4)
                + hSlot().fill()[ saveBtn ]
                + hSlot().fill()[ loadBtn ]
                + hSlot().autoWidth()[ clearBtn ]
            ];
        }

        // ── Basic: 1-Click Preset Dropdown ───────────────────────────────────
        auto presetCombo = SNew(SComboBox);
        presetCombo->addItem("Custom");
        presetCombo->addItem("Arcade Racer");
        presetCombo->addItem("Drift Car");
        presetCombo->addItem("Sports Coupe");
        presetCombo->addItem("Off-Road SUV");
        presetCombo->addItem("Hypercar");
        presetCombo->selectIndex(std::clamp(vc.Preset, 0, 5));
        presetCombo->onSelectionChanged([entID, editor](int index, const Engivix::UI::FComboBoxItem&) {
            if (auto s = Application::Get().GetActiveScene()) {
                if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                    auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                    comp.ApplyPreset(static_cast<VehiclePreset>(std::clamp(index, 0, 5)));
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                }
            }
        });
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(125).vCenter()[ SNew(SLabel).text("Preset").tooltip("1-click vehicle handling & drivetrain preset.") ]
            + hSlot().fill()[ presetCombo ]
        ];

        // ── Basic: Segmented Drive Type (RWD / FWD / AWD) ────────────────────
        auto makeDriveBtn = [&](const std::string& label, const std::string& tip, int mode) {
            const bool active = (vc.DriveType == mode);
            return SNew(SButton)
                .text(label)
                .padding(6, 4)
                .color(active ? glm::vec4(0.18f, 0.48f, 0.85f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.23f, 1.0f))
                .tooltip(tip)
                .onClicked([entID, editor, mode]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                            comp.DriveType = mode;
                            comp.Preset = static_cast<int>(VehiclePreset::Custom);
                            comp.LastAppliedPreset = comp.Preset;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    }
                });
        };
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(125).vCenter()[ SNew(SLabel).text("Drive Type").tooltip("Which wheels receive engine torque: Rear (RWD), Front (FWD), or All (AWD).") ]
            + hSlot().fill()[
                SNew(SHorizontalBox).spacing(3)
                + hSlot().fill()[ makeDriveBtn("RWD", "Rear-Wheel Drive: best for drifting & muscle cars (power oversteer).", 0) ]
                + hSlot().fill()[ makeDriveBtn("FWD", "Front-Wheel Drive: compact/hatchback feel (slight understeer).", 1) ]
                + hSlot().fill()[ makeDriveBtn("AWD", "All-Wheel Drive: maximum launch grip & stability.", 2) ]
            ]
        ];

        // ── Basic: Wheels (1-Click Auto-Detect + Picker Slots + Pivot Center) ─
        addSectionTitle("WHEELS");
        {
            auto toLowerStr = [](std::string s) {
                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };

            // Gather all descendant mesh entities under this vehicle
            std::vector<std::string> descendantTags;
            std::vector<entt::entity> descendantHandles;
            auto activeScene = Application::Get().GetActiveScene();
            if (activeScene && activeScene->GetRegistry().valid(entID)) {
                auto& reg = activeScene->GetRegistry();
                auto walk = [&](auto&& selfFn, entt::entity node, int depth) -> void {
                    if (depth > 6 || node == entt::null || !reg.valid(node) || !reg.all_of<RelationshipComponent>(node)) return;
                    entt::entity cur = reg.get<RelationshipComponent>(node).FirstChild;
                    while (cur != entt::null && reg.valid(cur)) {
                        if (reg.all_of<TagComponent>(cur) && reg.all_of<MeshRendererComponent>(cur)) {
                            descendantTags.push_back(reg.get<TagComponent>(cur).Tag);
                            descendantHandles.push_back(cur);
                        }
                        selfFn(selfFn, cur, depth + 1);
                        if (reg.all_of<RelationshipComponent>(cur)) {
                            cur = reg.get<RelationshipComponent>(cur).NextSibling;
                        } else {
                            break;
                        }
                    }
                };
                walk(walk, entID, 0);
            }

            // Status badge
            const int linkedCount =
                (!vc.WheelFL.empty() ? 1 : 0) +
                (!vc.WheelFR.empty() ? 1 : 0) +
                (!vc.WheelRL.empty() ? 1 : 0) +
                (!vc.WheelRR.empty() ? 1 : 0);
            std::string statusText = (linkedCount == 4)
                ? "4/4 Wheels Linked"
                : (linkedCount == 0 ? "Auto-Detect Active (0/4 Explicit)" : (std::to_string(linkedCount) + "/4 Wheels Linked"));
            glm::vec4 statusColor = (linkedCount == 4)
                ? glm::vec4(0.35f, 0.85f, 0.45f, 1.0f)
                : glm::vec4(0.90f, 0.72f, 0.30f, 1.0f);

            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(125).vCenter()[ SNew(SLabel).text("Status").tooltip("Shows how many wheel slots are explicitly assigned.") ]
                + hSlot().fill().vCenter()[ SNew(STextBlock).text(statusText).color(statusColor).fontSize(11) ]
            ];

            // 1-Click Auto-Detect Wheels & Center Wheel Pivots buttons
            auto autoDetectBtn = SNew(SButton)
                .text("Auto-Detect Wheels")
                .padding(6, 4)
                .color(glm::vec4(0.18f, 0.48f, 0.85f, 1.0f))
                .tooltip("Automatically scan all child meshes and link Front/Rear Left/Right wheels (and brake discs).")
                .onClicked([entID, editor, toLowerStr]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleComponent>(entID)) return;
                    auto& reg = s->GetRegistry();
                    auto comp = reg.get<VehicleComponent>(entID);
                    comp.WheelFL.clear(); comp.WheelFR.clear(); comp.WheelRL.clear(); comp.WheelRR.clear();
                    comp.WheelDiscFL.clear(); comp.WheelDiscFR.clear(); comp.WheelDiscRL.clear(); comp.WheelDiscRR.clear();

                    const glm::mat4 invCarWorld = glm::inverse(s->GetWorldTransform(entID));
                    auto walk = [&](auto&& selfFn, entt::entity node, int depth) -> void {
                        if (depth > 6 || node == entt::null || !reg.valid(node) || !reg.all_of<RelationshipComponent>(node)) return;
                        entt::entity cur = reg.get<RelationshipComponent>(node).FirstChild;
                        while (cur != entt::null && reg.valid(cur)) {
                            if (reg.all_of<TagComponent>(cur) && reg.all_of<MeshRendererComponent>(cur)) {
                                const std::string& tag = reg.get<TagComponent>(cur).Tag;
                                const std::string low = toLowerStr(tag);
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
                                        glm::vec3 lp = glm::vec3(invCarWorld * s->GetWorldTransform(cur)[3]);
                                        if (lp.z >= 0.0f) corner = (lp.x >= 0.0f) ? 0 : 1;
                                        else corner = (lp.x >= 0.0f) ? 2 : 3;
                                    }
                                    if (isWheel) {
                                        if (corner == 0 && comp.WheelFL.empty()) comp.WheelFL = tag;
                                        else if (corner == 1 && comp.WheelFR.empty()) comp.WheelFR = tag;
                                        else if (corner == 2 && comp.WheelRL.empty()) comp.WheelRL = tag;
                                        else if (corner == 3 && comp.WheelRR.empty()) comp.WheelRR = tag;
                                    } else {
                                        if (corner == 0 && comp.WheelDiscFL.empty()) comp.WheelDiscFL = tag;
                                        else if (corner == 1 && comp.WheelDiscFR.empty()) comp.WheelDiscFR = tag;
                                        else if (corner == 2 && comp.WheelDiscRL.empty()) comp.WheelDiscRL = tag;
                                        else if (corner == 3 && comp.WheelDiscRR.empty()) comp.WheelDiscRR = tag;
                                    }
                                }
                            }
                            selfFn(selfFn, cur, depth + 1);
                            if (reg.all_of<RelationshipComponent>(cur)) cur = reg.get<RelationshipComponent>(cur).NextSibling;
                            else break;
                        }
                    };
                    walk(walk, entID, 0);
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                    DetailsPanel::Refresh(editor);
                });

            auto centerPivotsBtn = SNew(SButton)
                .text("Center Pivots")
                .padding(6, 4)
                .color(glm::vec4(0.22f, 0.25f, 0.30f, 1.0f))
                .tooltip("Re-center each linked wheel mesh pivot to its exact geometric hub center without moving it visually.")
                .onClicked([entID, editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleComponent>(entID)) return;
                    auto& reg = s->GetRegistry();
                    const auto& comp = reg.get<VehicleComponent>(entID);
                    const std::string wheelTags[4] = { comp.WheelFL, comp.WheelFR, comp.WheelRL, comp.WheelRR };
                    const std::string discTags[4]  = { comp.WheelDiscFL, comp.WheelDiscFR, comp.WheelDiscRL, comp.WheelDiscRR };

                    auto findByTag = [&](const std::string& target) -> entt::entity {
                        if (target.empty()) return entt::null;
                        entt::entity found = entt::null;
                        auto walk = [&](auto&& selfFn, entt::entity node, int depth) -> void {
                            if (found != entt::null || depth > 6 || node == entt::null || !reg.valid(node) || !reg.all_of<RelationshipComponent>(node)) return;
                            entt::entity cur = reg.get<RelationshipComponent>(node).FirstChild;
                            while (cur != entt::null && reg.valid(cur)) {
                                if (reg.all_of<TagComponent>(cur) && reg.get<TagComponent>(cur).Tag == target) { found = cur; return; }
                                selfFn(selfFn, cur, depth + 1);
                                if (found != entt::null) return;
                                if (reg.all_of<RelationshipComponent>(cur)) cur = reg.get<RelationshipComponent>(cur).NextSibling;
                                else break;
                            }
                        };
                        walk(walk, entID, 0);
                        return found;
                    };

                    auto shiftExMeshBy = [](entt::entity e, entt::registry& r, const glm::vec3& c) {
                        if (e == entt::null || !r.all_of<MeshRendererComponent, TransformComponent>(e)) return;
                        auto& mrc = r.get<MeshRendererComponent>(e);
                        auto& tc = r.get<TransformComponent>(e);
                        std::string path = AssetManager::GetPath(mrc.MeshData);
                        if (path.empty()) return;
                        std::vector<Vertex> verts;
                        std::vector<uint32_t> inds;
                        std::vector<Submesh> subs;
                        if (!Mesh::LoadFromFile(path, verts, inds, &subs) || verts.empty()) return;
                        for (auto& v : verts) v.Position -= c;
                        for (auto& sm : subs) {
                            sm.Bounds.Center -= c;
                            sm.Bounds.Min -= c;
                            sm.Bounds.Max -= c;
                        }
                        if (Mesh::SaveToExMesh(path, verts, inds, subs)) {
                            tc.Translation += c;
                            AssetManager::ReloadAsset(mrc.MeshData);
                        }
                    };

                    for (int i = 0; i < 4; ++i) {
                        entt::entity we = findByTag(wheelTags[i]);
                        if (we == entt::null || !reg.all_of<MeshRendererComponent>(we)) continue;
                        std::string wpath = AssetManager::GetPath(reg.get<MeshRendererComponent>(we).MeshData);
                        if (wpath.empty()) continue;
                        std::vector<Vertex> verts;
                        std::vector<uint32_t> inds;
                        std::vector<Submesh> subs;
                        if (!Mesh::LoadFromFile(wpath, verts, inds, &subs) || verts.empty()) continue;
                        glm::vec3 mn(std::numeric_limits<float>::max());
                        glm::vec3 mx(std::numeric_limits<float>::lowest());
                        for (const auto& v : verts) { mn = glm::min(mn, v.Position); mx = glm::max(mx, v.Position); }
                        glm::vec3 c = 0.5f * (mn + mx);
                        if (glm::length(c) < 1e-4f) continue;
                        shiftExMeshBy(we, reg, c);
                        entt::entity de = findByTag(discTags[i]);
                        if (de != entt::null) shiftExMeshBy(de, reg, c);
                    }
                    DetailsPanel::Refresh(editor);
                });

            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(4)
                + hSlot().fill()[ autoDetectBtn ]
                + hSlot().autoWidth()[ centerPivotsBtn ]
            ];

            // 1-Click Merge Static Body Parts (keeps moving wheels & discs separate; cuts draw calls ~5x!)
            auto mergeBodyBtn = SNew(SButton)
                .text("Merge Static Body (Optimize Draw Calls)")
                .padding(6, 4)
                .color(glm::vec4(0.18f, 0.36f, 0.28f, 1.0f))
                .tooltip("Merge all non-wheel child static meshes into one material-deduplicated .exmesh for massive draw-call reduction & GPU instancing across AI cars.")
                .onClicked([entID, editor]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<VehicleComponent>(entID)) return;
                    auto& reg = s->GetRegistry();
                    const auto& comp = reg.get<VehicleComponent>(entID);
                    const std::string keepTags[8] = {
                        comp.WheelFL, comp.WheelFR, comp.WheelRL, comp.WheelRR,
                        comp.WheelDiscFL, comp.WheelDiscFR, comp.WheelDiscRL, comp.WheelDiscRR
                    };
                    auto isKeptMovingPart = [&](const std::string& tag) {
                        for (const auto& k : keepTags) { if (!k.empty() && tag == k) return true; }
                        return tag.rfind("Wheel_", 0) == 0 || tag.rfind("WheelDisc_", 0) == 0;
                    };

                    std::vector<entt::entity> staticParts;
                    auto walk = [&](auto&& selfFn, entt::entity node, int depth) -> void {
                        if (depth > 6 || node == entt::null || !reg.valid(node) || !reg.all_of<RelationshipComponent>(node)) return;
                        entt::entity cur = reg.get<RelationshipComponent>(node).FirstChild;
                        while (cur != entt::null && reg.valid(cur)) {
                            entt::entity next = reg.all_of<RelationshipComponent>(cur) ? reg.get<RelationshipComponent>(cur).NextSibling : entt::null;
                            if (reg.all_of<TagComponent, MeshRendererComponent, TransformComponent>(cur)) {
                                if (!isKeptMovingPart(reg.get<TagComponent>(cur).Tag)) {
                                    staticParts.push_back(cur);
                                }
                            }
                            selfFn(selfFn, cur, depth + 1);
                            cur = next;
                        }
                    };
                    walk(walk, entID, 0);
                    if (staticParts.size() < 2) return;

                    // Deduplicate geometry into material buckets in car-local space
                    const glm::mat4 invCarWorld = glm::inverse(s->GetWorldTransform(entID));
                    struct MatBucket {
                        AssetHandle handle = 0;
                        std::string name;
                        std::vector<Vertex> verts;
                        std::vector<uint32_t> inds;
                    };
                    std::unordered_map<std::string, size_t> bucketMap;
                    std::vector<MatBucket> buckets;

                    for (entt::entity pe : staticParts) {
                        const auto& mrc = reg.get<MeshRendererComponent>(pe);
                        std::string meshPath = AssetManager::GetPath(mrc.MeshData);
                        if (meshPath.empty()) continue;
                        std::vector<Vertex> srcVerts;
                        std::vector<uint32_t> srcInds;
                        std::vector<Submesh> srcSubs;
                        if (!Mesh::LoadFromFile(meshPath, srcVerts, srcInds, &srcSubs) || srcVerts.empty()) continue;

                        const glm::mat4 relMat = invCarWorld * s->GetWorldTransform(pe);
                        const glm::mat3 normMat = glm::transpose(glm::inverse(glm::mat3(relMat)));

                        if (srcSubs.empty()) {
                            Submesh fallback;
                            fallback.BaseVertex = 0;
                            fallback.BaseIndex = 0;
                            fallback.IndexCount = static_cast<uint32_t>(srcInds.size());
                            fallback.MaterialIndex = 0;
                            srcSubs.push_back(fallback);
                        }

                        for (const auto& sm : srcSubs) {
                            AssetHandle mh = mrc.GetMaterial(sm.MaterialIndex);
                            std::string mpath = AssetManager::GetPath(mh);
                            std::string key = !mpath.empty() ? mpath : std::to_string(mh);
                            size_t bIdx = 0;
                            if (auto it = bucketMap.find(key); it != bucketMap.end()) {
                                bIdx = it->second;
                            } else {
                                bIdx = buckets.size();
                                bucketMap[key] = bIdx;
                                buckets.push_back({ mh, std::filesystem::path(key).stem().string(), {}, {} });
                            }
                            auto& b = buckets[bIdx];
                            std::unordered_map<uint32_t, uint32_t> remap;
                            const uint32_t endIdx = std::min<uint32_t>(sm.BaseIndex + sm.IndexCount, static_cast<uint32_t>(srcInds.size()));
                            for (uint32_t k = sm.BaseIndex; k < endIdx; ++k) {
                                const uint32_t oldV = srcInds[k] + sm.BaseVertex;
                                if (oldV >= srcVerts.size()) continue;
                                auto rit = remap.find(oldV);
                                if (rit == remap.end()) {
                                    Vertex v = srcVerts[oldV];
                                    v.Position = glm::vec3(relMat * glm::vec4(v.Position, 1.0f));
                                    v.Normal = glm::normalize(normMat * v.Normal);
                                    uint32_t newV = static_cast<uint32_t>(b.verts.size());
                                    b.verts.push_back(v);
                                    remap[oldV] = newV;
                                    b.inds.push_back(newV);
                                } else {
                                    b.inds.push_back(rit->second);
                                }
                            }
                        }
                    }

                    std::vector<Vertex> mergedVerts;
                    std::vector<uint32_t> mergedInds;
                    std::vector<Submesh> mergedSubs;
                    std::vector<AssetHandle> mergedMats;
                    for (size_t i = 0; i < buckets.size(); ++i) {
                        const auto& b = buckets[i];
                        if (b.inds.empty()) continue;
                        Submesh sm;
                        sm.BaseVertex = 0;
                        sm.BaseIndex = static_cast<uint32_t>(mergedInds.size());
                        sm.IndexCount = static_cast<uint32_t>(b.inds.size());
                        sm.MaterialIndex = static_cast<uint32_t>(mergedMats.size());
                        sm.Name = b.name;
                        const uint32_t vBase = static_cast<uint32_t>(mergedVerts.size());
                        glm::vec3 mn(std::numeric_limits<float>::max()), mx(std::numeric_limits<float>::lowest());
                        for (const auto& v : b.verts) {
                            mergedVerts.push_back(v);
                            mn = glm::min(mn, v.Position);
                            mx = glm::max(mx, v.Position);
                        }
                        for (uint32_t idx : b.inds) mergedInds.push_back(vBase + idx);
                        sm.Bounds.Min = mn;
                        sm.Bounds.Max = mx;
                        sm.Bounds.Center = 0.5f * (mn + mx);
                        sm.Bounds.Radius = 0.5f * glm::length(mx - mn);
                        mergedSubs.push_back(sm);
                        mergedMats.push_back(b.handle);
                    }
                    if (mergedVerts.empty()) return;

                    std::string rootDir = VFS::GetActiveProjectRoot();
                    std::string carTag = reg.all_of<TagComponent>(entID) ? reg.get<TagComponent>(entID).Tag : "Vehicle";
                    std::string outPath = rootDir.empty()
                        ? ("Content/Vehicles/SM_" + carTag + "_Body_Merged.exmesh")
                        : (std::filesystem::path(rootDir) / "Content" / "Vehicles" / ("SM_" + carTag + "_Body_Merged.exmesh")).generic_string();
                    std::error_code ec;
                    std::filesystem::create_directories(std::filesystem::path(outPath).parent_path(), ec);
                    if (!Mesh::SaveToExMesh(outPath, mergedVerts, mergedInds, mergedSubs)) return;

                    AssetHandle newHandle = AssetManager::ImportAsset(outPath);
                    struct SavedPartSnapshot {
                        UUID id;
                        UUID parentId;
                        std::string tag;
                        bool isVisible = true;
                        TransformComponent transform;
                        MeshRendererComponent mesh;
                    };
                    auto savedParts = std::make_shared<std::vector<SavedPartSnapshot>>();
                    savedParts->reserve(staticParts.size());
                    for (entt::entity pe : staticParts) {
                        if (!reg.valid(pe)) continue;
                        SavedPartSnapshot snap;
                        snap.id = reg.all_of<IDComponent>(pe) ? reg.get<IDComponent>(pe).ID : UUID();
                        if (reg.all_of<RelationshipComponent>(pe)) {
                            entt::entity p = reg.get<RelationshipComponent>(pe).Parent;
                            if (p != entt::null && reg.valid(p) && reg.all_of<IDComponent>(p)) {
                                snap.parentId = reg.get<IDComponent>(p).ID;
                            }
                        }
                        if (reg.all_of<TagComponent>(pe)) {
                            snap.tag = reg.get<TagComponent>(pe).Tag;
                            snap.isVisible = reg.get<TagComponent>(pe).IsVisible;
                        }
                        if (reg.all_of<TransformComponent>(pe)) snap.transform = reg.get<TransformComponent>(pe);
                        if (reg.all_of<MeshRendererComponent>(pe)) snap.mesh = reg.get<MeshRendererComponent>(pe);
                        savedParts->push_back(std::move(snap));
                    }

                    const UUID carUUID = reg.all_of<IDComponent>(entID) ? reg.get<IDComponent>(entID).ID : UUID();
                    auto mergedUUID = std::make_shared<UUID>(UUID());
                    const std::string mergedTag = carTag + "_Body_Merged";

                    auto doMerge = [s, editor, carUUID, mergedUUID, mergedTag, newHandle, mergedMats, savedParts]() {
                        Entity carEnt = s->FindEntityByUUID(carUUID);
                        if (!carEnt) return;
                        if (!s->FindEntityByUUID(*mergedUUID)) {
                            Entity mergedEnt = s->CreateEntityWithUUID(*mergedUUID, mergedTag);
                            auto& newMrc = mergedEnt.AddComponent<MeshRendererComponent>();
                            newMrc.MeshData = newHandle;
                            for (size_t slot = 0; slot < mergedMats.size(); ++slot) {
                                if (mergedMats[slot] != 0) newMrc.SetMaterial(slot, mergedMats[slot]);
                            }
                            s->ParentEntity(mergedEnt, carEnt);
                        }
                        for (const auto& snap : *savedParts) {
                            if (Entity pe = s->FindEntityByUUID(snap.id)) {
                                s->DestroyEntity(pe);
                            }
                        }
                        DetailsPanel::Refresh(editor);
                    };

                    auto undoMerge = [s, editor, carUUID, mergedUUID, savedParts]() {
                        if (Entity mergedEnt = s->FindEntityByUUID(*mergedUUID)) {
                            s->DestroyEntity(mergedEnt);
                        }
                        Entity carEnt = s->FindEntityByUUID(carUUID);
                        for (const auto& snap : *savedParts) {
                            if (!s->FindEntityByUUID(snap.id)) {
                                Entity restored = s->CreateEntityWithUUID(snap.id, snap.tag);
                                restored.GetComponent<TagComponent>().IsVisible = snap.isVisible;
                                restored.GetComponent<TransformComponent>() = snap.transform;
                                restored.AddComponent<MeshRendererComponent>() = snap.mesh;
                                Entity parentEnt = (static_cast<uint64_t>(snap.parentId) != 0) ? s->FindEntityByUUID(snap.parentId) : carEnt;
                                if (parentEnt) s->ParentEntity(restored, parentEnt);
                            }
                        }
                        DetailsPanel::Refresh(editor);
                    };

                    CommandHistory::ExecuteCommand(std::make_shared<LambdaCommand>(doMerge, undoMerge));
                    ENG_CORE_INFO("[VehicleOptimization] Merged {} static parts -> 1 mesh ({} unique material submeshes) at '{}' (Undo/Redo supported)",
                        staticParts.size(), mergedSubs.size(), outPath);
                });
            *box << vSlot().autoHeight()[ mergeBodyBtn ];

            // 4 Wheel Picker Dropdowns (FL / FR / RL / RR)
            auto addWheelSlot = [&](const std::string& label, const std::string& currentVal, auto setter) {
                auto combo = SNew(SComboBox);
                combo->addItem("(Auto)");
                int selectedIdx = 0;
                for (size_t i = 0; i < descendantTags.size(); ++i) {
                    combo->addItem(descendantTags[i]);
                    if (!currentVal.empty() && descendantTags[i] == currentVal) {
                        selectedIdx = static_cast<int>(i + 1);
                    }
                }
                combo->selectIndex(selectedIdx);
                combo->onSelectionChanged([entID, editor, descendantTags, setter](int idx, const Engivix::UI::FComboBoxItem&) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                            std::string val = (idx > 0 && idx - 1 < static_cast<int>(descendantTags.size())) ? descendantTags[idx - 1] : "";
                            setter(comp, val);
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    }
                });
                *box << vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6)
                    + hSlot().basis(125).vCenter()[ SNew(SLabel).text(label).tooltip("Pick the child mesh entity for this wheel corner, or leave (Auto).") ]
                    + hSlot().fill()[ combo ]
                ];
            };

            addWheelSlot("Front Left (FL)",  vc.WheelFL, [](VehicleComponent& c, const std::string& v) { c.WheelFL = v; });
            addWheelSlot("Front Right (FR)", vc.WheelFR, [](VehicleComponent& c, const std::string& v) { c.WheelFR = v; });
            addWheelSlot("Rear Left (RL)",   vc.WheelRL, [](VehicleComponent& c, const std::string& v) { c.WheelRL = v; });
            addWheelSlot("Rear Right (RR)",  vc.WheelRR, [](VehicleComponent& c, const std::string& v) { c.WheelRR = v; });
        }

        // ── Basic: Performance & Handling ────────────────────────────────────
        addSectionTitle("PERFORMANCE");
        addFloatRow("Max Speed (m/s)", "Top speed in meters/sec (multiply by 3.6 for km/h).", vc.MaxSpeed, 5.0f, 150.0f, [](VehicleComponent& c, float v) { c.MaxSpeed = v; });
        addFloatRow("Acceleration", "Engine launch acceleration.", vc.Acceleration, 1.0f, 60.0f, [](VehicleComponent& c, float v) { c.Acceleration = v; });
        addFloatRow("Brake Force", "Deceleration when braking.", vc.BrakeForce, 2.0f, 80.0f, [](VehicleComponent& c, float v) { c.BrakeForce = v; });
        addFloatRow("Reverse Speed", "Maximum reverse speed (m/s).", vc.ReverseSpeed, 2.0f, 40.0f, [](VehicleComponent& c, float v) { c.ReverseSpeed = v; });

        addSectionTitle("HANDLING");
        addFloatRow("Lateral Grip", "Normal cornering tire grip (higher = sharper turns).", vc.LateralGrip, 1.0f, 25.0f, [](VehicleComponent& c, float v) { c.LateralGrip = v; });
        addFloatRow("Drift Grip", "Rear tire grip while holding Space/Handbrake.", vc.DriftLateralGrip, 0.4f, 12.0f, [](VehicleComponent& c, float v) { c.DriftLateralGrip = v; });

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(125).vCenter()[ SNew(SLabel).text("Flip Recovery (R)").tooltip("Allow pressing R to flip the car back upright if it rolls upside down.") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(vc.AllowFlipRecovery).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                            comp.AllowFlipRecovery = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(125).vCenter()[ SNew(SLabel).text("AI / External Input").tooltip("Disable keyboard input so AI or Lua (Vehicle.SetInput) drives this car.") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(vc.UseExternalInput).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                            comp.UseExternalInput = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        // ── Advanced / Expert Settings (Forza / AAA Studio tuning) ───────────
        if (isExpert) {
            addSectionTitle("SUSPENSION (EXPERT)");
            addFloatRow("Wheel Radius", "Physical wheel radius in meters (matches mesh diameter / 2).", vc.WheelRadius, 0.1f, 2.0f, [](VehicleComponent& c, float v) { c.WheelRadius = v; });
            addFloatRow("Rest Length", "Uncompressed suspension travel length (m).", vc.SuspensionRestLength, 0.1f, 2.0f, [](VehicleComponent& c, float v) { c.SuspensionRestLength = v; });
            addFloatRow("Spring Stiffness", "Suspension spring force.", vc.SuspensionStiffness, 5.0f, 150.0f, [](VehicleComponent& c, float v) { c.SuspensionStiffness = v; });
            addFloatRow("Damper", "Shock absorber damping.", vc.SuspensionDamper, 0.5f, 30.0f, [](VehicleComponent& c, float v) { c.SuspensionDamper = v; });

            addSectionTitle("STEERING (EXPERT)");
            addFloatRow("Max Steer Angle", "Maximum front wheel steering angle (degrees).", vc.MaxSteerAngle, 10.0f, 60.0f, [](VehicleComponent& c, float v) { c.MaxSteerAngle = v; });
            addFloatRow("Steer Speed", "Steering response speed.", vc.SteerSpeed, 1.0f, 25.0f, [](VehicleComponent& c, float v) { c.SteerSpeed = v; });
            addFloatRow("High-Speed Scale", "Steering angle multiplier at top speed (prevents spinning out).", vc.HighSpeedSteerScale, 0.1f, 1.0f, [](VehicleComponent& c, float v) { c.HighSpeedSteerScale = v; });

            addSectionTitle("AERO & PHYSICS (EXPERT)");
            addFloatRow("Aero Drag", "Air resistance coefficient.", vc.AerodynamicDrag, 0.0f, 1.0f, [](VehicleComponent& c, float v) { c.AerodynamicDrag = v; });
            addFloatRow("Air Gravity", "Downward gravity while airborne (m/s^2).", vc.AirGravity, 5.0f, 50.0f, [](VehicleComponent& c, float v) { c.AirGravity = v; });
            addFloatRow("Downforce", "High-speed aerodynamic downforce.", vc.Downforce, 0.0f, 20.0f, [](VehicleComponent& c, float v) { c.Downforce = v; });
            addFloatRow("Ramp Launch Cap", "Max upward velocity off a ramp (m/s).", vc.MaxRampLaunchSpeed, 1.0f, 25.0f, [](VehicleComponent& c, float v) { c.MaxRampLaunchSpeed = v; });
            addFloatRow("Rolling Resistance", "Natural coasting deceleration.", vc.RollingResistance, 0.0f, 15.0f, [](VehicleComponent& c, float v) { c.RollingResistance = v; });

            addSectionTitle("DRIVETRAIN & GEARS (EXPERT)");
            addIntRow("Num Gears", "Number of forward gears (2–8).", vc.NumGears, 2, 8, [](VehicleComponent& c, int v) { c.NumGears = v; });
            addFloatRow("Idle RPM", "Engine idle RPM.", vc.IdleRPM, 400.0f, 2500.0f, [](VehicleComponent& c, float v) { c.IdleRPM = v; });
            addFloatRow("Redline RPM", "Engine redline RPM.", vc.RedlineRPM, 3000.0f, 18000.0f, [](VehicleComponent& c, float v) { c.RedlineRPM = v; });
            addFloatRow("Final Drive Ratio", "Differential final drive gear ratio.", vc.FinalDriveRatio, 1.5f, 6.0f, [](VehicleComponent& c, float v) { c.FinalDriveRatio = v; });
            addFloatRow("AWD Diff Bias", "0.0 = 100% Rear, 0.5 = 50/50, 1.0 = 100% Front.", vc.DifferentialBias, 0.0f, 1.0f, [](VehicleComponent& c, float v) { c.DifferentialBias = v; });

            addSectionTitle("HANDLING FEEL (EXPERT)");
            addFloatRow("Drift Yaw Boost", "Extra turn rate while handbraking.", vc.DriftYawBoost, 1.0f, 3.0f, [](VehicleComponent& c, float v) { c.DriftYawBoost = v; });
            addFloatRow("Max Body Roll", "Cornering chassis roll in degrees.", vc.MaxBodyRollDeg, 0.0f, 12.0f, [](VehicleComponent& c, float v) { c.MaxBodyRollDeg = v; });
            addFloatRow("Squat/Dive Scale", "Pitch weight transfer on accel/brake.", vc.SquatDiveScale, 0.0f, 0.02f, [](VehicleComponent& c, float v) { c.SquatDiveScale = v; });
            addFloatRow("Anti-Roll Bar", "Simulation mode anti-roll bar stiffness (prevents flipping on flat turns while keeping ledge tipping real).", vc.AntiRollStiffness, 0.0f, 60.0f, [](VehicleComponent& c, float v) { c.AntiRollStiffness = v; });
            addFloatRow("Wheel Inertia", "Per-wheel rotational inertia (kg*m^2). Lower = snappier wheelspin & burnouts.", vc.WheelInertia, 0.3f, 8.0f, [](VehicleComponent& c, float v) { c.WheelInertia = v; });
            addFloatRow("CoM Height Offset", "Local Y Center of Mass offset (low = planted sports car, high = SUV).", vc.CenterOfMassHeight, -1.5f, 1.5f, [](VehicleComponent& c, float v) { c.CenterOfMassHeight = v; });
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(125).vCenter()[ SNew(SLabel).text("SphereCast Wheels").tooltip("Use 3D SphereCast wheels for realistic curb/side contact instead of 0-thickness raycasts.") ]
                + hSlot().fill()[
                    SNew(SCheckbox).isChecked(vc.UseSphereCastWheels).onChanged([entID](bool b) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleComponent>(entID)) {
                                auto comp = s->GetRegistry().get<VehicleComponent>(entID);
                                comp.UseSphereCastWheels = b;
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleComponent>>(s, entID, comp));
                            }
                        }
                    })
                ]
            ];
            addFloatRow("Auto-Flip Delay", "Seconds upside-down before auto-flipping upright (0 = manual R key only).", vc.AutoFlipDelay, 0.0f, 10.0f, [](VehicleComponent& c, float v) { c.AutoFlipDelay = v; });
        }

        // ── Local Expert Toggle Button ───────────────────────────────────────
        *box << vSlot().autoHeight().padding(0, 6, 0, 0)[
            SNew(SButton)
                .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                .padding(6, 4)
                .color(isExpert ? glm::vec4(0.18f, 0.42f, 0.26f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
                .onClicked([editor, isExpert]() {
                    DetailsPanel::SetExpertMode("VehicleComponent", !isExpert);
                    DetailsPanel::Refresh(editor);
                })
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[
            SNew(SVerticalBox).spacing(6)
            + vSlot().autoHeight()[ SNew(STextBlock).text("Vehicle").bold().fontSize(13) ]
            + vSlot().autoHeight()[ box ]
        ];
    }

    int RoadSplineCustomization::s_SelectedPointIndex = -1;
    entt::entity RoadSplineCustomization::s_SelectedSplineEntity = entt::null;

    // =========================================================================
    // VehicleAIControllerComponent — Progressive Basic / Show Expert Settings
    // =========================================================================
    void VehicleAICustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (!entity.HasComponent<VehicleAIControllerComponent>()) return;

        entt::entity entID = entity.GetHandle();
        auto& ai = entity.GetComponent<VehicleAIControllerComponent>();
        const bool isExpert = DetailsPanel::IsExpertMode("VehicleAIControllerComponent");
        auto box = SNew(SVerticalBox).spacing(6);

        auto addFloatRow = [&](const std::string& label, const std::string& tip, float val, float minV, float maxV, auto setter) {
            auto spin = SNew(SNumberField).value(val).min(minV).max(maxV);
            spin->onValueChanged([entID, setter](float v) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleAIControllerComponent>(entID)) {
                        auto comp = s->GetRegistry().get<VehicleAIControllerComponent>(entID);
                        setter(comp, v);
                        comp.SkillPreset = static_cast<int>(VehicleAISkillPreset::Custom);
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleAIControllerComponent>>(s, entID, comp));
                    }
                }
            });
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text(label).tooltip(tip) ]
                + hSlot().fill()[ spin ]
            ];
        };

        // Enabled checkbox
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("AI Enabled").tooltip("Enable native C++ spline-following, braking, obstacle-avoidance & recovery AI.") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(ai.Enabled).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleAIControllerComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleAIControllerComponent>(entID);
                            comp.Enabled = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleAIControllerComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        // Skill Preset 1-click segmented buttons (Rookie / Pro / Alien / Custom)
        auto makePresetBtn = [&](const std::string& label, int presetVal) {
            const bool active = (ai.SkillPreset == presetVal);
            return SNew(SButton)
                .text(label)
                .padding(5, 3)
                .color(active ? glm::vec4(0.18f, 0.48f, 0.85f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.23f, 1.0f))
                .onClicked([entID, editor, presetVal]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleAIControllerComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleAIControllerComponent>(entID);
                            comp.ApplyPreset(static_cast<VehicleAISkillPreset>(presetVal));
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleAIControllerComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    }
                });
        };
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(4)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Skill Preset").tooltip("1-click difficulty profile (sets cruise speed, cornering grip, lookahead & avoidance).") ]
            + hSlot().fill()[ makePresetBtn("Rookie", 0) ]
            + hSlot().fill()[ makePresetBtn("Pro", 1) ]
            + hSlot().fill()[ makePresetBtn("Alien", 2) ]
            + hSlot().fill()[ makePresetBtn("Custom", 3) ]
        ];

        // Target Spline Tag
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Target Spline").tooltip("RoadSplineComponent TrackTag to follow (empty = auto-pick first road spline).") ]
            + hSlot().fill()[
                SNew(SEditableText).text(ai.TargetSplineTag).onTextCommitted([entID](const std::string& txt) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleAIControllerComponent>(entID)) {
                            auto comp = s->GetRegistry().get<VehicleAIControllerComponent>(entID);
                            comp.TargetSplineTag = txt;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleAIControllerComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        addFloatRow("Lane Offset (m)", "Lateral racing line offset from road centerline (-left / +right).", ai.PreferredLaneOffset, -8.0f, 8.0f,
            [](VehicleAIControllerComponent& c, float v) { c.PreferredLaneOffset = v; });

        if (isExpert) {
            *box << vSlot().autoHeight().padding(0, 4, 0, 1)[
                SNew(STextBlock).text("Expert AI Tuning").bold().fontSize(11).color(glm::vec4(0.55f, 0.72f, 0.95f, 1.0f))
            ];
            addFloatRow("Max Cruise (m/s)", "Straight-line cruise target speed.", ai.MaxCruiseSpeed, 5.0f, 90.0f, [](VehicleAIControllerComponent& c, float v) { c.MaxCruiseSpeed = v; });
            addFloatRow("Corner Grip (m/s2)", "Centripetal cornering budget for curvature braking.", ai.CorneringGripG, 3.0f, 30.0f, [](VehicleAIControllerComponent& c, float v) { c.CorneringGripG = v; });
            addFloatRow("Lookahead Base", "Minimum Pure Pursuit lookahead distance (meters).", ai.LookaheadBase, 3.0f, 30.0f, [](VehicleAIControllerComponent& c, float v) { c.LookaheadBase = v; });
            addFloatRow("Lookahead Gain", "Extra lookahead seconds multiplied by speed.", ai.LookaheadSpeedGain, 0.1f, 1.5f, [](VehicleAIControllerComponent& c, float v) { c.LookaheadSpeedGain = v; });
            addFloatRow("Sensor Range (m)", "5-ray physics whisker length for walls & traffic.", ai.SensorRange, 4.0f, 40.0f, [](VehicleAIControllerComponent& c, float v) { c.SensorRange = v; });
            addFloatRow("Avoidance Gain", "Steering avoidance blend weight.", ai.AvoidanceStrength, 0.0f, 3.0f, [](VehicleAIControllerComponent& c, float v) { c.AvoidanceStrength = v; });
            addFloatRow("Brake Gain", "Corner overspeed braking aggression.", ai.BrakeGain, 0.1f, 3.0f, [](VehicleAIControllerComponent& c, float v) { c.BrakeGain = v; });
            addFloatRow("Stuck Delay (s)", "Seconds stalled before triggering reverse recovery.", ai.StuckTimeThreshold, 0.3f, 5.0f, [](VehicleAIControllerComponent& c, float v) { c.StuckTimeThreshold = v; });
            addFloatRow("Reverse Time (s)", "Reverse-out duration when stuck against a barrier.", ai.ReverseDuration, 0.3f, 4.0f, [](VehicleAIControllerComponent& c, float v) { c.ReverseDuration = v; });
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text("High-Center Reset").tooltip("Reset AI car cleanly onto road spline if wedged or overturned.") ]
                + hSlot().fill()[
                    SNew(SCheckbox).isChecked(ai.ResetToSplineIfHighCentered).onChanged([entID](bool b) {
                        if (auto s = Application::Get().GetActiveScene()) {
                            if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<VehicleAIControllerComponent>(entID)) {
                                auto comp = s->GetRegistry().get<VehicleAIControllerComponent>(entID);
                                comp.ResetToSplineIfHighCentered = b;
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<VehicleAIControllerComponent>>(s, entID, comp));
                            }
                        }
                    })
                ]
            ];
        }

        *box << vSlot().autoHeight().padding(0, 6, 0, 0)[
            SNew(SButton)
                .text(isExpert ? "Hide Expert Settings" : "Show Expert Settings")
                .padding(6, 4)
                .color(isExpert ? glm::vec4(0.18f, 0.42f, 0.26f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
                .onClicked([editor, isExpert]() {
                    DetailsPanel::SetExpertMode("VehicleAIControllerComponent", !isExpert);
                    DetailsPanel::Refresh(editor);
                })
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[
            SNew(SVerticalBox).spacing(6)
            + vSlot().autoHeight()[ SNew(STextBlock).text("Vehicle AI Controller").bold().fontSize(13) ]
            + vSlot().autoHeight()[ box ]
        ];
    }

    // =========================================================================
    // PlayerStartComponent — UE5-Style Spawn Slot & 1-Click Ground Snap
    // =========================================================================
    void PlayerStartCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (!entity.HasComponent<PlayerStartComponent>()) return;

        entt::entity entID = entity.GetHandle();
        auto& ps = entity.GetComponent<PlayerStartComponent>();
        auto box = SNew(SVerticalBox).spacing(6);

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Enabled") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(ps.Enabled).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<PlayerStartComponent>(entID)) {
                            auto comp = s->GetRegistry().get<PlayerStartComponent>(entID);
                            comp.Enabled = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PlayerStartComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        auto idxSpin = SNew(SNumberField).value(static_cast<float>(ps.PlayerIndex)).min(0.0f).max(15.0f);
        idxSpin->type(SNumberField::EType::Integer);
        idxSpin->onValueChanged([entID](float v) {
            if (auto s = Application::Get().GetActiveScene()) {
                if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<PlayerStartComponent>(entID)) {
                    auto comp = s->GetRegistry().get<PlayerStartComponent>(entID);
                    comp.PlayerIndex = std::max(0, static_cast<int>(std::round(v)));
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PlayerStartComponent>>(s, entID, comp));
                }
            }
        });
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Grid / Player Slot").tooltip("0 = Player 1 (Pole Position), 1+ = AI / Multiplayer Grid Slots.") ]
            + hSlot().fill()[ idxSpin ]
        ];

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Start Tag") ]
            + hSlot().fill()[
                SNew(SEditableText).text(ps.StartTag).onTextCommitted([entID](const std::string& txt) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<PlayerStartComponent>(entID)) {
                            auto comp = s->GetRegistry().get<PlayerStartComponent>(entID);
                            comp.StartTag = txt;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PlayerStartComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Auto-Snap Ground") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(ps.AutoSnapToGround).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<PlayerStartComponent>(entID)) {
                            auto comp = s->GetRegistry().get<PlayerStartComponent>(entID);
                            comp.AutoSnapToGround = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PlayerStartComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        auto hSpin = SNew(SNumberField).value(ps.SpawnOffset.y).min(0.0f).max(5.0f);
        hSpin->onValueChanged([entID](float v) {
            if (auto s = Application::Get().GetActiveScene()) {
                if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<PlayerStartComponent>(entID)) {
                    auto comp = s->GetRegistry().get<PlayerStartComponent>(entID);
                    comp.SpawnOffset.y = v;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<PlayerStartComponent>>(s, entID, comp));
                }
            }
        });
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Height Offset (m)") ]
            + hSlot().fill()[ hSpin ]
        ];

        *box << vSlot().autoHeight().padding(0, 4, 0, 0)[
            SNew(SButton)
                .text("Snap Start Point To Floor")
                .padding(6, 4)
                .color(glm::vec4(0.16f, 0.46f, 0.30f, 1.0f))
                .onClicked([entID, editor]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<TransformComponent, PlayerStartComponent>(entID)) {
                            auto sel = std::make_shared<SelectionState>();
                            sel->SetSelection({ entID });
                            LevelViewportClient::SnapEntitiesToFloor(s, sel);
                            DetailsPanel::Refresh(editor);
                        }
                    }
                })
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[
            SNew(SVerticalBox).spacing(6)
            + vSlot().autoHeight()[ SNew(STextBlock).text("Player Start").bold().fontSize(13) ]
            + vSlot().autoHeight()[ box ]
        ];
    }

    // =========================================================================
    // RoadSplineComponent — Interactive 3D Spline Authoring + 1-Click Mesh Rebuild
    // =========================================================================
    void RoadSplineCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (!entity.HasComponent<RoadSplineComponent>()) return;

        entt::entity entID = entity.GetHandle();
        auto& rs = entity.GetComponent<RoadSplineComponent>();
        if (s_SelectedSplineEntity != entID) {
            s_SelectedSplineEntity = entID;
            s_SelectedPointIndex = rs.ControlPoints.empty() ? -1 : 0;
        }
        if (s_SelectedPointIndex >= static_cast<int>(rs.ControlPoints.size())) {
            s_SelectedPointIndex = static_cast<int>(rs.ControlPoints.size()) - 1;
        }

        auto box = SNew(SVerticalBox).spacing(6);

        *box << vSlot().autoHeight()[
            SNew(STextBlock)
                .text("Click & drag yellow/green spline points directly in 3D Viewport (hold Shift for vertical Y).")
                .fontSize(11)
                .color(glm::vec4(0.65f, 0.78f, 0.90f, 1.0f))
        ];

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Closed Loop") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(rs.ClosedLoop).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RoadSplineComponent>(entID)) {
                            auto comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                            comp.ClosedLoop = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RoadSplineComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        auto wSpin = SNew(SNumberField).value(rs.RoadWidth).min(4.0f).max(60.0f);
        wSpin->onValueChanged([entID](float v) {
            if (auto s = Application::Get().GetActiveScene()) {
                if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RoadSplineComponent>(entID)) {
                    auto comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                    comp.RoadWidth = v;
                    CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RoadSplineComponent>>(s, entID, comp));
                }
            }
        });
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Road Width (m)") ]
            + hSlot().fill()[ wSpin ]
        ];

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(120).vCenter()[ SNew(SLabel).text("Enabled") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(rs.Enabled).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RoadSplineComponent>(entID)) {
                            auto comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                            comp.Enabled = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RoadSplineComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        // Control Point Selector & X/Y/Z Editor
        const int ptCount = static_cast<int>(rs.ControlPoints.size());
        *box << vSlot().autoHeight().padding(0, 4, 0, 0)[
            SNew(STextBlock)
                .text("Control Points (" + std::to_string(ptCount) + ") — Selected: #" + std::to_string(s_SelectedPointIndex))
                .bold().fontSize(11).color(glm::vec4(0.55f, 0.85f, 0.65f, 1.0f))
        ];

        if (s_SelectedPointIndex >= 0 && s_SelectedPointIndex < ptCount) {
            const int idx = s_SelectedPointIndex;
            const glm::vec3 pt = rs.ControlPoints[idx];
            auto makeAxisField = [&](const char* axisLabel, float axisVal, int axisIdx) {
                auto nf = SNew(SNumberField).value(axisVal).min(-10000.0f).max(10000.0f);
                nf->onValueChanged([entID, idx, axisIdx](float v) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RoadSplineComponent>(entID)) {
                            auto comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                            if (idx >= 0 && idx < static_cast<int>(comp.ControlPoints.size())) {
                                comp.ControlPoints[idx][axisIdx] = v;
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RoadSplineComponent>>(s, entID, comp));
                            }
                        }
                    }
                });
                return SNew(SHorizontalBox).spacing(2)
                    + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text(axisLabel).fontSize(11) ]
                    + hSlot().fill()[ nf ];
            };
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(4)
                + hSlot().fill()[ makeAxisField("X", pt.x, 0) ]
                + hSlot().fill()[ makeAxisField("Y", pt.y, 1) ]
                + hSlot().fill()[ makeAxisField("Z", pt.z, 2) ]
            ];
        }

        // Point Authoring Toolbar: Prev / Next / Insert / Delete
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(4)
            + hSlot().fill()[
                SNew(SButton).text("< Prev").padding(4, 3).onClicked([editor, ptCount]() {
                    if (ptCount > 0) {
                        s_SelectedPointIndex = (s_SelectedPointIndex <= 0) ? (ptCount - 1) : (s_SelectedPointIndex - 1);
                        DetailsPanel::Refresh(editor);
                    }
                })
            ]
            + hSlot().fill()[
                SNew(SButton).text("Next >").padding(4, 3).onClicked([editor, ptCount]() {
                    if (ptCount > 0) {
                        s_SelectedPointIndex = (s_SelectedPointIndex + 1) % ptCount;
                        DetailsPanel::Refresh(editor);
                    }
                })
            ]
            + hSlot().fill()[
                SNew(SButton).text("+ Insert").padding(4, 3).color(glm::vec4(0.18f, 0.45f, 0.72f, 1.0f)).onClicked([entID, editor]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RoadSplineComponent>(entID)) {
                            auto comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                            glm::vec3 newPt(0.0f, 0.0f, 15.0f);
                            int insertIdx = static_cast<int>(comp.ControlPoints.size());
                            if (comp.ControlPoints.size() >= 2 && s_SelectedPointIndex >= 0 && s_SelectedPointIndex < static_cast<int>(comp.ControlPoints.size())) {
                                const int a = s_SelectedPointIndex;
                                const int b = (a + 1) % static_cast<int>(comp.ControlPoints.size());
                                newPt = 0.5f * (comp.ControlPoints[a] + comp.ControlPoints[b]);
                                insertIdx = a + 1;
                            } else if (!comp.ControlPoints.empty()) {
                                newPt = comp.ControlPoints.back() + glm::vec3(0.0f, 0.0f, 20.0f);
                            }
                            comp.ControlPoints.insert(comp.ControlPoints.begin() + insertIdx, newPt);
                            s_SelectedPointIndex = insertIdx;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RoadSplineComponent>>(s, entID, comp));
                            DetailsPanel::Refresh(editor);
                        }
                    }
                })
            ]
            + hSlot().fill()[
                SNew(SButton).text("- Delete").padding(4, 3).color(glm::vec4(0.55f, 0.20f, 0.20f, 1.0f)).onClicked([entID, editor]() {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<RoadSplineComponent>(entID)) {
                            auto comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                            if (comp.ControlPoints.size() > 3 && s_SelectedPointIndex >= 0 && s_SelectedPointIndex < static_cast<int>(comp.ControlPoints.size())) {
                                comp.ControlPoints.erase(comp.ControlPoints.begin() + s_SelectedPointIndex);
                                s_SelectedPointIndex = std::min(s_SelectedPointIndex, static_cast<int>(comp.ControlPoints.size()) - 1);
                                CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<RoadSplineComponent>>(s, entID, comp));
                                DetailsPanel::Refresh(editor);
                            }
                        }
                    }
                })
            ]
        ];

        // 1-Click Rebuild Road Mesh (Extruded Catmull-Rom Asphalt + Curbs)
        *box << vSlot().autoHeight().padding(0, 4, 0, 0)[
            SNew(SButton)
                .text("Rebuild Road Mesh From Spline")
                .padding(6, 5)
                .color(glm::vec4(0.16f, 0.52f, 0.34f, 1.0f))
                .tooltip("Extrudes a smooth Catmull-Rom asphalt ribbon mesh from ControlPoints and updates MeshRendererComponent live.")
                .onClicked([entID]() {
                    auto s = Application::Get().GetActiveScene();
                    if (!s || !s->GetRegistry().valid(entID) || !s->GetRegistry().all_of<RoadSplineComponent>(entID)) return;
                    const auto& comp = s->GetRegistry().get<RoadSplineComponent>(entID);
                    const auto& pts = comp.ControlPoints;
                    if (pts.size() < 2) return;

                    const int n = static_cast<int>(pts.size());
                    const int segs = comp.ClosedLoop ? n : (n - 1);
                    constexpr int kSubSteps = 12;
                    std::vector<glm::vec3> spine;
                    spine.reserve(static_cast<size_t>(segs * kSubSteps + 1));

                    auto getPt = [&](int idx) -> glm::vec3 {
                        int w = comp.ClosedLoop ? ((idx % n) + n) % n : std::clamp(idx, 0, n - 1);
                        return pts[w];
                    };
                    for (int i = 0; i < segs; ++i) {
                        const glm::vec3 p0 = getPt(i - 1), p1 = getPt(i), p2 = getPt(i + 1), p3 = getPt(i + 2);
                        for (int k = 0; k < kSubSteps; ++k) {
                            const float t = static_cast<float>(k) / static_cast<float>(kSubSteps);
                            const float t2 = t * t, t3 = t2 * t;
                            spine.push_back(0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3));
                        }
                    }
                    if (!comp.ClosedLoop) spine.push_back(pts.back());
                    else spine.push_back(spine.front());

                    std::vector<Vertex> verts;
                    std::vector<uint32_t> indices;
                    const float halfW = comp.RoadWidth * 0.5f;
                    float distAccum = 0.0f;
                    for (size_t i = 0; i < spine.size(); ++i) {
                        const glm::vec3& cur = spine[i];
                        const glm::vec3& prev = (i > 0) ? spine[i - 1] : (comp.ClosedLoop ? spine[spine.size() - 2] : cur);
                        const glm::vec3& next = (i + 1 < spine.size()) ? spine[i + 1] : (comp.ClosedLoop ? spine[1] : cur);
                        if (i > 0) distAccum += glm::length(cur - prev);
                        glm::vec3 tang = next - prev;
                        tang.y = 0.0f;
                        if (glm::length(tang) < 1e-4f) tang = { 0.0f, 0.0f, 1.0f };
                        else tang = glm::normalize(tang);
                        const glm::vec3 right = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), tang));
                        const float vCoord = distAccum * 0.125f;

                        Vertex vL{}, vR{};
                        vL.Position = cur - right * halfW; vL.Normal = { 0.0f, 1.0f, 0.0f }; vL.TexCoord = { 0.0f, vCoord }; vL.Tangent = right; vL.Bitangent = tang;
                        vR.Position = cur + right * halfW; vR.Normal = { 0.0f, 1.0f, 0.0f }; vR.TexCoord = { 1.0f, vCoord }; vR.Tangent = right; vR.Bitangent = tang;
                        verts.push_back(vL);
                        verts.push_back(vR);

                        if (i > 0) {
                            const uint32_t base = static_cast<uint32_t>((i - 1) * 2);
                            indices.push_back(base + 0); indices.push_back(base + 2); indices.push_back(base + 1);
                            indices.push_back(base + 1); indices.push_back(base + 2); indices.push_back(base + 3);
                        }
                    }

                    auto& reg = s->GetRegistry();
                    if (!reg.all_of<MeshRendererComponent>(entID)) {
                        reg.emplace<MeshRendererComponent>(entID);
                    }
                    auto& mrc = reg.get<MeshRendererComponent>(entID);
                    Ref<Mesh> mesh = (mrc.MeshData != 0) ? AssetManager::GetMesh(mrc.MeshData) : nullptr;
                    if (!mesh) {
                        mesh = CreateRef<Mesh>(verts, indices);
                        mesh->Handle = AssetHandle();
                        AssetManager::AddAssetToCache(mesh->Handle, mesh);
                        mrc.MeshData = mesh->Handle;
                    } else {
                        mesh->SetData(verts, indices);
                        AssetManager::MarkHandleDirty(mesh->Handle);
                    }
                    ENG_CORE_INFO("[RoadSpline] Rebuilt procedural road mesh ({} verts, {} tris).", verts.size(), indices.size() / 3);
                })
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[
            SNew(SVerticalBox).spacing(6)
            + vSlot().autoHeight()[ SNew(STextBlock).text("Road Spline").bold().fontSize(13) ]
            + vSlot().autoHeight()[ box ]
        ];
    }

    // =========================================================================
    // WorldStreamingVolumeComponent — Open-World Cell Streaming & 1-Click HLOD
    // =========================================================================
    void WorldStreamingCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (!entity.HasComponent<WorldStreamingVolumeComponent>()) return;

        entt::entity entID = entity.GetHandle();
        auto& ws = entity.GetComponent<WorldStreamingVolumeComponent>();
        auto box = SNew(SVerticalBox).spacing(6);

        auto addFloatRow = [&](const std::string& label, const std::string& tip, float val, float minV, float maxV, auto setter) {
            auto spin = SNew(SNumberField).value(val).min(minV).max(maxV);
            spin->onValueChanged([entID, setter](float v) {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<WorldStreamingVolumeComponent>(entID)) {
                        auto comp = s->GetRegistry().get<WorldStreamingVolumeComponent>(entID);
                        setter(comp, v);
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<WorldStreamingVolumeComponent>>(s, entID, comp));
                    }
                }
            });
            *box << vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().basis(130).vCenter()[ SNew(SLabel).text(label).tooltip(tip) ]
                + hSlot().fill()[ spin ]
            ];
        };

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Streaming Enabled") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(ws.Enabled).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<WorldStreamingVolumeComponent>(entID)) {
                            auto comp = s->GetRegistry().get<WorldStreamingVolumeComponent>(entID);
                            comp.Enabled = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<WorldStreamingVolumeComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        addFloatRow("Cell Size (m)", "2D XZ World Partition grid cell size.", ws.CellSize, 16.0f, 512.0f, [](WorldStreamingVolumeComponent& c, float v) { c.CellSize = v; });
        addFloatRow("Load Radius (m)", "Full-detail static mesh streaming radius around active camera.", ws.LoadRadius, 32.0f, 2000.0f, [](WorldStreamingVolumeComponent& c, float v) { c.LoadRadius = v; });
        addFloatRow("HLOD Radius (m)", "Distant HLOD proxy visibility radius beyond Load Radius.", ws.HLODRadius, 64.0f, 4000.0f, [](WorldStreamingVolumeComponent& c, float v) { c.HLODRadius = v; });
        addFloatRow("Unload Radius (m)", "Full cull/hibernate radius beyond HLOD Radius.", ws.UnloadRadius, 64.0f, 8000.0f, [](WorldStreamingVolumeComponent& c, float v) { c.UnloadRadius = v; });

        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(130).vCenter()[ SNew(SLabel).text("Show Cell Grid") ]
            + hSlot().fill()[
                SNew(SCheckbox).isChecked(ws.ShowCellGridInEditor).onChanged([entID](bool b) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<WorldStreamingVolumeComponent>(entID)) {
                            auto comp = s->GetRegistry().get<WorldStreamingVolumeComponent>(entID);
                            comp.ShowCellGridInEditor = b;
                            CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<WorldStreamingVolumeComponent>>(s, entID, comp));
                        }
                    }
                })
            ]
        ];

        // Live Runtime Telemetry Badge
        *box << vSlot().autoHeight().padding(0, 3, 0, 2)[
            SNew(STextBlock)
                .text("Active Cells: " + std::to_string(ws.ActiveCells) + " | HLOD Cells: " + std::to_string(ws.HLODCells) + " | Culled: " + std::to_string(ws.StreamedOutEntities))
                .fontSize(11)
                .color(glm::vec4(0.55f, 0.85f, 0.72f, 1.0f))
        ];

        // 1-Click Build / Clear HLOD Proxies
        *box << vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().fill()[
                SNew(SButton)
                    .text("Build HLOD Proxies")
                    .padding(6, 5)
                    .color(glm::vec4(0.16f, 0.50f, 0.34f, 1.0f))
                    .tooltip("Clusters static props per grid cell into 1-draw-call HLOD proxy actors.")
                    .onClicked([entID, editor]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            float cellSz = 128.0f;
                            if (s->GetRegistry().valid(entID) && s->GetRegistry().all_of<WorldStreamingVolumeComponent>(entID)) {
                                cellSz = s->GetRegistry().get<WorldStreamingVolumeComponent>(entID).CellSize;
                            }
                            WorldStreamingSystem::BuildHLODs(s.get(), cellSz, 2);
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
            + hSlot().fill()[
                SNew(SButton)
                    .text("Clear HLODs")
                    .padding(6, 5)
                    .color(glm::vec4(0.52f, 0.22f, 0.22f, 1.0f))
                    .onClicked([editor]() {
                        if (auto s = Application::Get().GetActiveScene()) {
                            WorldStreamingSystem::ClearHLODs(s.get());
                            DetailsPanel::Refresh(editor);
                        }
                    })
            ]
        ];

        *detailsContent << SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)[
            SNew(SVerticalBox).spacing(6)
            + vSlot().autoHeight()[ SNew(STextBlock).text("World Streaming Volume").bold().fontSize(13) ]
            + vSlot().autoHeight()[ box ]
        ];
    }

    void AddComponentCustomization::Draw(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        // Handled at top in UE5 Actor Header banner
    }


}
