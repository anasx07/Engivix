#include "PrimitivesPanel.h"
#include "Editor/ActorSpawner.h"
#include "Editor/EditorUI.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "Editor/Panels/DetailsPanel/DetailsPanel.h"
#include "Editor/Panels/DetailsPanel/ParticleVFXPresets.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"

namespace Engivix {

    void PrimitivesPanel::SpawnActorAt(const std::string& actorId, const glm::vec3& spawnPos, EditorUI* editor) {
        auto scene = Application::Get().GetActiveScene();
        if (!scene) return;

        entt::entity spawnedEntity = ActorSpawner::SpawnAt(scene, actorId, spawnPos);
        if (spawnedEntity != entt::null) {
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, spawnedEntity));
            if (editor && editor->GetState().Selection) {
                editor->GetState().Selection->SetSelection(spawnedEntity);
            }
            OutlinerPanel::Refresh(editor);
            DetailsPanel::Refresh(editor);
            if (editor && editor->GetState().Viewport.lock()) {
                editor->GetState().Viewport.lock()->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            if (editor) {
                editor->ShowNotification("Spawned " + actorId, 1);
            }
        }
    }

    static void SpawnActorFromPanel(const std::string& actorId, EditorUI* editor) {
        glm::vec3 spawnPos(0.0f);
        if (editor) {
            auto& cam = editor->GetState().Camera;
            spawnPos = cam.GetPosition() + cam.GetForwardDirection() * 5.0f;
        }
        PrimitivesPanel::SpawnActorAt(actorId, spawnPos, editor);
    }

    Ref<Engivix::UI::SWidget> PrimitivesPanel::Build(EditorUI* editor) {
        using namespace Engivix::UI;

        struct ActorItemDef {
            std::string id;
            std::string label;
            std::string icon;
            glm::vec4 color;
        };

        struct ActorCategoryDef {
            std::string name;
            std::vector<ActorItemDef> items;
        };

        std::vector<ActorCategoryDef> categories = {
            {
                "BASIC",
                {
                    { "EmptyActor",        "Empty Actor",        "empty_axis",         {0.60f, 0.60f, 0.65f, 1.0f} },
                    { "PlayerStart",       "Player Start",       "flag",               {0.18f, 0.90f, 0.65f, 1.0f} },
                    { "Camera",            "Camera",            "outliner_ob_camera",  {0.35f, 0.70f, 0.95f, 1.0f} }
                }
            },
            {
                "GAMEPLAY RIGS (DROP-IN)",
                {
                    { "ThirdPersonCharacter", "Third-Person Character", "armature_data", {0.20f, 0.70f, 0.95f, 1.0f} },
                    { "FirstPersonRig",        "First-Person Rig",        "eye",           {0.95f, 0.60f, 0.20f, 1.0f} },
                    { "VehicleRig",            "Vehicle Rig (Car)",       "truck",         {0.30f, 0.85f, 0.45f, 1.0f} }
                }
            },
            {
                "LIGHTS",
                {
                    { "DirectionalLight",  "Directional Light",  "light_sun",   {0.98f, 0.85f, 0.25f, 1.0f} },
                    { "PointLight",        "Point Light",        "light_point", {0.98f, 0.60f, 0.20f, 1.0f} }
                }
            },
            {
                "VISUALS & VOLUMES",
                {
                    { "PostProcessVolume", "PostProcess Volume", "volume_data",        {0.82f, 0.45f, 0.95f, 1.0f} },
                    { "SkyAtmosphere",     "Sky Atmosphere",     "mat_sphere_sky",     {0.30f, 0.80f, 0.95f, 1.0f} },
                    { "ReflectionProbe",   "Reflection Probe",   "lightprobe_cubemap", {0.25f, 0.90f, 0.80f, 1.0f} },
                    { "WaterPlane",        "Water / Planar Refl", "volume_data",       {0.18f, 0.68f, 0.96f, 1.0f} },
                    { "VATCrowd",          "Stadium Crowd (VAT)", "users",             {0.95f, 0.56f, 0.22f, 1.0f} }
                }
            },
            {
                "VFX & PARTICLES",
                {
                    { "VFX_TorchFire",   "Torch Fire",       "light_point",        {1.0f, 0.55f, 0.15f, 1.0f} },
                    { "VFX_Campfire",    "Campfire",         "light_point",        {1.0f, 0.38f, 0.10f, 1.0f} },
                    { "VFX_BlueFlame",   "Blue Plasma Fire", "light_point",        {0.20f, 0.78f, 1.0f, 1.0f} },
                    { "VFX_Sparks",      "Sparks Burst",     "light_sun",          {1.0f, 0.85f, 0.25f, 1.0f} },
                    { "VFX_Smoke",       "Thick Smoke",      "volume_data",        {0.65f, 0.68f, 0.72f, 1.0f} },
                    { "VFX_Rain",        "Rain",             "mat_sphere_sky",     {0.35f, 0.75f, 0.98f, 1.0f} },
                    { "VFX_MagicEmbers", "Magic Embers",     "lightprobe_cubemap", {0.82f, 0.38f, 1.0f, 1.0f} }
                }
            },
            {
                "AUDIO",
                {
                    { "AudioSource",       "Audio Source",       "outliner_ob_speaker", {0.30f, 0.85f, 0.50f, 1.0f} }
                }
            },
            {
                "SHAPES & PRIMITIVES",
                {
                    { "Cube",              "Cube",              "mesh_cube",     {0.30f, 0.65f, 0.95f, 1.0f} },
                    { "Sphere",            "Sphere",            "mesh_uvsphere", {0.95f, 0.45f, 0.20f, 1.0f} },
                    { "Capsule",           "Capsule",           "mesh_capsule",  {0.20f, 0.80f, 0.50f, 1.0f} },
                    { "Cylinder",          "Cylinder",          "mesh_cylinder", {0.75f, 0.35f, 0.80f, 1.0f} },
                    { "Plane",             "Plane",             "mesh_plane",    {0.55f, 0.55f, 0.55f, 1.0f} },
                    { "Cone",              "Cone",              "mesh_cone",     {0.90f, 0.75f, 0.20f, 1.0f} },
                    { "Torus",             "Torus",             "mesh_torus",    {0.85f, 0.25f, 0.45f, 1.0f} }
                }
            }
        };

        auto container = SNew(SVerticalBox).spacing(4).padding(6);

        for (const auto& cat : categories) {
            // Category header banner
            *container << vSlot().autoHeight().padding(0, 8, 0, 3)[
                SNew(SBorder)
                    .backgroundColor(glm::vec4(0.10f, 0.10f, 0.12f, 0.85f))
                    .padding(FMargin{8, 4, 8, 4})
                    .cornerRadius(3)
                    .hLeft()
                    .vCenter()
                [
                    SNew(STextBlock).text(cat.name).fontSize(10).bold().color(editor::EditorColors::TextSecondary)
                ]
            ];

            for (const auto& item : cat.items) {
                auto shapeId = item.id;
                auto shapeLabel = item.label;
                auto shapeIcon = item.icon;
                auto shapeColor = item.color;

                auto btn = SNew(SButton)
                    .hLeft()
                    .vCenter()
                    .padding(8, 3)
                    .cornerRadius(4)
                    .normal(glm::vec4(0.13f, 0.13f, 0.15f, 1.0f))
                    .hovered(glm::vec4(0.19f, 0.19f, 0.22f, 1.0f))
                    .clicked(glm::vec4(0.10f, 0.10f, 0.12f, 1.0f));

                btn->setContent(
                    SNew(SHorizontalBox)
                    + hSlot().autoWidth().vCenter()[
                        SNew(SBorder)
                            .w(28.0f)
                            .h(28.0f)
                            .backgroundColor(glm::vec4(shapeColor.r, shapeColor.g, shapeColor.b, 0.16f))
                            .borderColor(glm::vec4(shapeColor.r, shapeColor.g, shapeColor.b, 0.38f))
                            .borderThickness(1.0f)
                            .padding(FMargin{4, 4, 4, 4})
                            .cornerRadius(4)
                            .hCenter()
                            .vCenter()
                        [
                            SNew(SIcon).iconName(shapeIcon).size(20.0f).color(shapeColor)
                        ]
                    ]
                    + hSlot().autoWidth().vCenter().p(10, 0, 0, 0)[
                        SNew(STextBlock).text(shapeLabel).fontSize(12).bold().color(editor::EditorColors::TextPrimary)
                    ]
                );

                // Click to spawn in front of camera
                btn->onClicked([shapeId, editor]() {
                    SpawnActorFromPanel(shapeId, editor);
                });

                // Drag to viewport
                btn->onDragDetected([shapeId, shapeLabel, shapeIcon, shapeColor](const Engivix::UI::FDragDropEvent& event) -> std::shared_ptr<Engivix::UI::FDragDropOperation> {
                    auto op = std::make_shared<Engivix::UI::FDragDropOperation>();
                    op->setTag("Primitive");
                    op->setPayload<std::string>(shapeId);
                    Ref<Engivix::UI::SWidget> previewWidget = SNew(SBorder)
                        .padding(8, 6)
                        .backgroundColor(glm::vec4(0.14f, 0.14f, 0.16f, 0.94f))
                        .cornerRadius(6)
                        .hLeft()
                        .vCenter()
                        [
                            SNew(SHorizontalBox)
                            + hSlot().autoWidth().vCenter()[
                                SNew(SBorder)
                                    .w(28.0f)
                                    .h(28.0f)
                                    .backgroundColor(glm::vec4(shapeColor.r, shapeColor.g, shapeColor.b, 0.20f))
                                    .borderColor(glm::vec4(shapeColor.r, shapeColor.g, shapeColor.b, 0.45f))
                                    .borderThickness(1.0f)
                                    .padding(FMargin{4, 4, 4, 4})
                                    .cornerRadius(4)
                                    .hCenter()
                                    .vCenter()
                                [
                                    SNew(SIcon).iconName(shapeIcon).size(20.0f).color(shapeColor)
                                ]
                            ]
                            + hSlot().autoWidth().vCenter().p(10, 0, 0, 0)[
                                SNew(STextBlock).text(shapeLabel).fontSize(12).bold().color(editor::EditorColors::TextPrimary)
                            ]
                        ];
                    op->setVisualPreview(previewWidget);
                    return op;
                });

                *container << vSlot().autoHeight()[btn];
            }
        }

        auto scrollBox = SNew(SScrollBox).showScrollbar(true);
        scrollBox->setContent(container.widget);

        // Docked tab already provides the "Place Actors" title; return the scrollable list directly to reclaim vertical space.
        return scrollBox.widget;
    }
}
