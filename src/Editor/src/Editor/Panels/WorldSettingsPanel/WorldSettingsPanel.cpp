#include "WorldSettingsPanel.h"
#include "Editor/EditorUI.h"
#include "EditorApp.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Core/CommandHistory.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SExpandableSection.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include <filesystem>
#include <algorithm>

namespace Engivix {

    static std::string s_WorldSettingsFilter = "";
    static bool s_RefreshQueued = false;

    // Persistent Level Settings state for current world
    static int s_SelectedGameMode = 0;       // 0: ThirdPerson, 1: FirstPerson, 2: Vehicle, 3: None/Custom
    static int s_SelectedPawnClass = 0;      // 0: ThirdPersonCharacter, 1: FirstPersonRig, 2: VehicleRig
    static glm::vec3 s_PlayerStartPosition = { 0.0f, 1.0f, 0.0f };
    static glm::vec3 s_WorldGravity = { 0.0f, -9.81f, 0.0f };
    static float s_KillZ = -50.0f;
    static bool s_ContinuousCollision = true;

    const std::string& WorldSettingsPanel::GetFilter() {
        return s_WorldSettingsFilter;
    }

    void WorldSettingsPanel::SetFilter(const std::string& filter) {
        s_WorldSettingsFilter = filter;
    }

    void WorldSettingsPanel::Refresh(EditorUI* editor) {
        if (s_RefreshQueued) return;
        s_RefreshQueued = true;

        Application::Get().SubmitPostFrameTask([editor]() {
            s_RefreshQueued = false;
            RefreshInternal(editor);
        });
    }

    Ref<Engivix::UI::SWidget> WorldSettingsPanel::Build(EditorUI* editor) {
        using namespace Engivix::UI;

        auto rootWrapper = SNew(SVerticalBox);

        // 1. UE5 World Settings Header Banner
        auto bannerIcon = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
            .cornerRadius(4.0f)
            .padding(6.0f)
            [ SNew(SIcon).iconName("globe").size(18.0f).color(glm::vec4(0.20f, 0.65f, 0.95f, 1.0f)) ];

        auto levelPathGetter = [editor]() -> std::string {
            auto& app = static_cast<EditorApp&>(Application::Get());
            std::string path = app.GetSceneManager().GetActiveLevelPath();
            if (path.empty()) return "New Level (Unsaved)";
            return std::filesystem::path(path).filename().string();
        };

        auto header = SNew(SBorder)
            .backgroundColor(glm::vec4(0.12f, 0.12f, 0.13f, 1.0f))
            .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
            .borderThickness(1.0f)
            .padding(10, 8)
            [
                SNew(SHorizontalBox).spacing(10).vCenter()
                + hSlot().autoWidth().vCenter()[ bannerIcon ]
                + hSlot().fill().vCenter()[
                    SNew(SVerticalBox).spacing(3)
                    + vSlot().autoHeight()[ SNew(STextBlock).text("World Settings").bold().fontSize(12).color(editor::EditorColors::TextPrimary) ]
                    + vSlot().autoHeight()[ SNew(STextBlock).text(TAttribute<std::string>(levelPathGetter)).fontSize(10).color(editor::EditorColors::TextSecondary) ]
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton).padding(8, 4)
                        .color(glm::vec4(0.15f, 0.15f, 0.18f, 1.0f))
                        .tooltip("Refresh World Settings")
                        .onClicked([editor]() { Refresh(editor); })
                        .content(SNew(SIcon).iconName("rotate").size(12.0f).color(editor::EditorColors::TextPrimary))
                ]
            ];

        // 2. Search & Filter Bar
        auto searchBox = SNew(SSearchBox)
            .placeholder("Search World Settings...")
            .text(s_WorldSettingsFilter)
            .onTextChanged([editor](const std::string& text) {
                s_WorldSettingsFilter = text;
                Refresh(editor);
            });

        auto searchBarBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.10f, 0.10f, 0.11f, 1.0f))
            .padding(8, 6)
            [ searchBox ];

        // 3. Scrollable Settings Content
        auto contentBox = SNew(SVerticalBox).spacing(4).padding(4, 4, 8, 4);
        editor->GetState().WorldSettingsContent = contentBox.widget;

        auto scrollBox = SNew(SScrollBox)
            .content(contentBox);

        *rootWrapper
            + vSlot().autoHeight()[ header ]
            + vSlot().autoHeight()[ searchBarBorder ]
            + vSlot().fill()[ scrollBox ];

        Refresh(editor);
        return rootWrapper.widget;
    }

    void WorldSettingsPanel::RefreshInternal(EditorUI* editor) {
        using namespace Engivix::UI;
        if (!editor) return;

        auto contentBox = editor->GetState().WorldSettingsContent.lock();
        if (!contentBox) return;

        contentBox->clearSlots();

        auto scene = Application::Get().GetActiveScene();
        if (!scene) {
            *contentBox << vSlot().autoHeight()[
                SNew(SBox).padding(16)[
                    SNew(STextBlock).text("No active level is currently loaded.").color(editor::EditorColors::TextSecondary)
                ]
            ];
            return;
        }

        std::string filterLower = s_WorldSettingsFilter;
        std::transform(filterLower.begin(), filterLower.end(), filterLower.begin(), ::tolower);
        auto matchesFilter = [&](const std::string& sectionName, const std::string& propertyName = "") -> bool {
            if (filterLower.empty()) return true;
            std::string s = sectionName + " " + propertyName;
            std::transform(s.begin(), s.end(), s.begin(), ::tolower);
            return s.find(filterLower) != std::string::npos;
        };

        constexpr float LabelWidth = 140.0f;

        auto makeRow = [&](const std::string& label, Ref<SWidget> widget, const std::string& tooltip = "") -> Ref<SWidget> {
            return SNew(SHorizontalBox).spacing(8).padding(0, 3)
                + hSlot().basis(LabelWidth).vCenter()[
                    SNew(STextBlock).text(label).color(editor::EditorColors::TextSecondary).fontSize(10).tooltip(tooltip)
                ]
                + hSlot().fill().vCenter()[ widget ];
        };

        // =========================================================================
        // Section 1: GameMode Override
        // =========================================================================
        if (matchesFilter("GameMode", "Override Pawn Player Start")) {
            auto gmBox = SNew(SVerticalBox).spacing(6);

            // GameMode Override dropdown
            auto gmCombo = SNew(SComboBox);
            gmCombo->addItem("ThirdPersonGameMode");
            gmCombo->addItem("FirstPersonGameMode");
            gmCombo->addItem("VehicleGameMode");
            gmCombo->addItem("None (FreeCam / Custom)");
            gmCombo->selectIndex(s_SelectedGameMode);
            gmCombo->heightOverride(24);
            gmCombo->onSelectionChanged([](int idx, const Engivix::UI::FComboBoxItem&) {
                s_SelectedGameMode = idx;
                if (idx == 0) s_SelectedPawnClass = 0;
                else if (idx == 1) s_SelectedPawnClass = 1;
                else if (idx == 2) s_SelectedPawnClass = 2;
            });
            *gmBox + vSlot().autoHeight()[ makeRow("GameMode Override", gmCombo, "Defines game rules and default player classes for this level.") ];

            // Default Pawn Class dropdown
            auto pawnCombo = SNew(SComboBox);
            pawnCombo->addItem("ThirdPersonCharacter");
            pawnCombo->addItem("FirstPersonRig");
            pawnCombo->addItem("VehicleRig");
            pawnCombo->selectIndex(s_SelectedPawnClass);
            pawnCombo->heightOverride(24);
            pawnCombo->onSelectionChanged([](int idx, const Engivix::UI::FComboBoxItem&) {
                s_SelectedPawnClass = idx;
            });
            *gmBox + vSlot().autoHeight()[ makeRow("Default Pawn Class", pawnCombo, "The character or vehicle pawn possessed when the game begins.") ];

            // Sync live with PlayerStartComponent in the active scene (fallback to s_PlayerStartPosition if none exists)
            Entity livePlayerStart = scene ? scene->FindPlayerStart() : Entity{};
            glm::vec3 activeStartPos = (livePlayerStart && livePlayerStart.HasComponent<TransformComponent>())
                ? livePlayerStart.GetComponent<TransformComponent>().Translation
                : s_PlayerStartPosition;
            if (livePlayerStart) {
                s_PlayerStartPosition = activeStartPos;
            }

            auto startPosInput = SNew(SVectorInput)
                .components(SVectorInput::EComponents::XYZ)
                .value({ activeStartPos.x, activeStartPos.y, activeStartPos.z });
            startPosInput.widget->onValueChanged([scene](const std::vector<float>& v) {
                if (v.size() >= 3) {
                    s_PlayerStartPosition = { v[0], v[1], v[2] };
                    if (scene) {
                        Entity ps = scene->FindPlayerStart();
                        if (ps && ps.HasComponent<TransformComponent>()) {
                            auto& tc = ps.GetComponent<TransformComponent>();
                            tc.Translation = s_PlayerStartPosition;
                            tc.LastCheckedTranslation = s_PlayerStartPosition;
                            scene->MarkSceneTransformDirty();
                        }
                    }
                }
            });
            *gmBox + vSlot().autoHeight()[ makeRow(livePlayerStart ? "PlayerStart Position (Live)" : "Player Start Position", startPosInput, "Spawn origin synced with the scene's PlayerStartComponent.") ];

            // Select or Create PlayerStart entity button
            auto psBtn = SNew(SButton)
                .padding(10, 5)
                .cornerRadius(4.0f)
                .color(livePlayerStart ? glm::vec4(0.14f, 0.42f, 0.56f, 1.0f) : glm::vec4(0.28f, 0.32f, 0.40f, 1.0f))
                .tooltip(livePlayerStart ? "Select the active PlayerStart actor in the Outliner & Viewport" : "Create a UE5-style PlayerStart actor in this level")
                .onClicked([scene, editor]() {
                    if (!scene) return;
                    Entity ps = scene->FindPlayerStart();
                    if (!ps) {
                        ps = scene->CreateEntity("PlayerStart");
                        ps.GetComponent<TransformComponent>().Translation = s_PlayerStartPosition;
                        ps.AddComponent<PlayerStartComponent>();
                        editor->ShowNotification("Created PlayerStart in Level!", 1);
                    }
                    if (editor && editor->GetState().Selection) {
                        editor->GetState().Selection->SetSelection(ps.GetHandle());
                    }
                    OutlinerPanel::Refresh(editor);
                    WorldSettingsPanel::Refresh(editor);
                })
                .content(
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().autoWidth().vCenter()[ SNew(SIcon).iconName("flag").size(12.0f).color(glm::vec4(1.0f)) ]
                    + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text(livePlayerStart ? "Select PlayerStart In Level" : "Create PlayerStart In Level").bold().fontSize(10.0f).color(glm::vec4(1.0f)) ]
                );
            *gmBox + vSlot().autoHeight()[ SNew(SBox).padding(0, 2)[ psBtn ] ];

            // Quick Pawn Spawner Button
            auto spawnPawnBtn = SNew(SButton)
                .padding(10, 6)
                .cornerRadius(4.0f)
                .color(glm::vec4(0.08f, 0.45f, 0.22f, 1.0f))
                .tooltip("Spawn and setup player character at the designated start position in this level")
                .onClicked([scene, editor]() {
                    if (!scene) return;
                    if (s_SelectedPawnClass == 0) {
                        CharacterSetupSettings settings;
                        settings.SpawnPosition = s_PlayerStartPosition;
                        GameplayPhysicsAutomations::SetupThirdPersonCharacter(scene, settings);
                        editor->ShowNotification("Spawned ThirdPersonCharacter in Level!", 1);
                    } else if (s_SelectedPawnClass == 1) {
                        FirstPersonSetupSettings settings;
                        settings.SpawnPosition = s_PlayerStartPosition;
                        GameplayPhysicsAutomations::SetupFirstPersonRig(scene, settings);
                        editor->ShowNotification("Spawned FirstPersonRig in Level!", 1);
                    } else if (s_SelectedPawnClass == 2) {
                        VehicleSetupSettings settings;
                        settings.SpawnPosition = s_PlayerStartPosition;
                        GameplayPhysicsAutomations::SetupVehicleRig(scene, settings);
                        editor->ShowNotification("Spawned VehicleRig in Level!", 1);
                    }
                    OutlinerPanel::Refresh(editor);
                    WorldSettingsPanel::Refresh(editor);
                })
                .content(
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().autoWidth().vCenter()[ SNew(SIcon).iconName("plus").size(12.0f).color(glm::vec4(1.0f)) ]
                    + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Spawn Player Pawn In Level").bold().fontSize(10.5f).color(glm::vec4(1.0f)) ]
                );

            *gmBox + vSlot().autoHeight()[ SNew(SBox).padding(0, 4)[ spawnPawnBtn ] ];

            auto gmSection = SNew(SExpandableSection);
            gmSection->title("GameMode")
                .expanded(true)
                .headerColor(glm::vec4{ 0.145f, 0.145f, 0.155f, 1.0f })
                .contentWidget(SNew(SBox).padding(6, 4, 4, 4)[ gmBox ]);
            *contentBox << vSlot().autoHeight()[ gmSection ];
        }

        // =========================================================================
        // Section 2: World Physics & Gravity
        // =========================================================================
        if (matchesFilter("Physics", "Gravity Kill Z Fall Collision")) {
            auto physBox = SNew(SVerticalBox).spacing(6);

            auto gravInput = SNew(SVectorInput)
                .components(SVectorInput::EComponents::XYZ)
                .value({ s_WorldGravity.x, s_WorldGravity.y, s_WorldGravity.z });
            gravInput.widget->onValueChanged([](const std::vector<float>& v) {
                if (v.size() >= 3) {
                    s_WorldGravity = { v[0], v[1], v[2] };
                }
            });
            *physBox + vSlot().autoHeight()[ makeRow("Global Gravity", gravInput, "World gravity acceleration in m/s².") ];

            auto killZInput = SNew(SNumberField);
            killZInput->value(s_KillZ);
            killZInput->onValueChanged([](float val) {
                s_KillZ = val;
            });
            *physBox + vSlot().autoHeight()[ makeRow("Kill Z (Fall Threshold)", killZInput, "Z or Y coordinate below which actors fall out of world.") ];

            auto ccdCheckbox = SNew(SCheckbox);
            ccdCheckbox->isChecked(s_ContinuousCollision);
            ccdCheckbox->onChanged([](bool val) {
                s_ContinuousCollision = val;
            });
            *physBox + vSlot().autoHeight()[ makeRow("Continuous Collision (CCD)", ccdCheckbox, "Enables continuous collision detection to prevent tunneling.") ];

            auto physSection = SNew(SExpandableSection);
            physSection->title("Physics")
                .expanded(true)
                .headerColor(glm::vec4{ 0.145f, 0.145f, 0.155f, 1.0f })
                .contentWidget(SNew(SBox).padding(6, 4, 4, 4)[ physBox ]);
            *contentBox << vSlot().autoHeight()[ physSection ];
        }

        // =========================================================================
        // Section 3: Atmosphere & Lighting Environment
        // =========================================================================
        if (matchesFilter("Atmosphere", "Lighting Sun Sky Clouds Rayleigh")) {
            auto atmoBox = SNew(SVerticalBox).spacing(6);

            // Check if Directional Light exists
            entt::entity dirLightEnt = entt::null;
            auto dirView = scene->GetRegistry().view<DirectionalLightComponent>();
            for (auto e : dirView) { dirLightEnt = e; break; }

            // Check if SkySphereComponent exists
            entt::entity skyEnt = entt::null;
            auto skyView = scene->GetRegistry().view<SkySphereComponent>();
            for (auto e : skyView) { skyEnt = e; break; }

            if (dirLightEnt != entt::null) {
                auto& dlc = scene->GetRegistry().get<DirectionalLightComponent>(dirLightEnt);
                auto sunIntensity = SNew(SNumberField);
                sunIntensity->value(dlc.Intensity);
                sunIntensity->onValueChanged([scene, dirLightEnt](float val) {
                    if (scene && scene->GetRegistry().valid(dirLightEnt)) {
                        scene->GetRegistry().get<DirectionalLightComponent>(dirLightEnt).Intensity = val;
                    }
                });
                *atmoBox + vSlot().autoHeight()[ makeRow("Sun Intensity", sunIntensity, "Direct illumination intensity of the directional sun.") ];

                auto lightShaftsBox = SNew(SCheckbox);
                lightShaftsBox->isChecked(dlc.CastLightShafts);
                lightShaftsBox->onChanged([scene, dirLightEnt](bool checked) {
                    if (scene && scene->GetRegistry().valid(dirLightEnt)) {
                        scene->GetRegistry().get<DirectionalLightComponent>(dirLightEnt).CastLightShafts = checked;
                    }
                });
                *atmoBox + vSlot().autoHeight()[ makeRow("Cast Light Shafts", lightShaftsBox, "Enable God-rays / atmospheric light shafts.") ];
            }

            if (skyEnt != entt::null) {
                auto& ssc = scene->GetRegistry().get<SkySphereComponent>(skyEnt);
                auto cloudsDensity = SNew(SNumberField);
                cloudsDensity->value(ssc.CloudsDensity);
                cloudsDensity->onValueChanged([scene, skyEnt](float val) {
                    if (scene && scene->GetRegistry().valid(skyEnt)) {
                        scene->GetRegistry().get<SkySphereComponent>(skyEnt).CloudsDensity = glm::clamp(val, 0.0f, 1.0f);
                    }
                });
                *atmoBox + vSlot().autoHeight()[ makeRow("Clouds Density", cloudsDensity, "Volumetric clouds coverage density (0.0 to 1.0).") ];

                auto cloudsSpeed = SNew(SNumberField);
                cloudsSpeed->value(ssc.CloudsSpeed);
                cloudsSpeed->onValueChanged([scene, skyEnt](float val) {
                    if (scene && scene->GetRegistry().valid(skyEnt)) {
                        scene->GetRegistry().get<SkySphereComponent>(skyEnt).CloudsSpeed = val;
                    }
                });
                *atmoBox + vSlot().autoHeight()[ makeRow("Clouds Wind Speed", cloudsSpeed, "Speed of procedural cloud drift.") ];
            }

            if (dirLightEnt == entt::null && skyEnt == entt::null) {
                auto addAtmoBtn = SNew(SButton)
                    .padding(10, 6)
                    .cornerRadius(4.0f)
                    .color(glm::vec4(0.12f, 0.45f, 0.75f, 1.0f))
                    .tooltip("Add Directional Light and Sky Atmosphere to this level")
                    .onClicked([scene, editor]() {
                        if (!scene) return;
                        auto sun = scene->CreateEntity("Directional Light");
                        auto& dlc = sun.AddComponent<DirectionalLightComponent>();
                        dlc.Intensity = 2.5f;
                        dlc.Color = { 1.0f, 0.98f, 0.92f };
                        auto& sunTc = sun.GetComponent<TransformComponent>();
                        sunTc.Rotation = glm::radians(glm::vec3(45.0f, -30.0f, 0.0f));

                        auto sky = scene->CreateEntity("Sky Atmosphere");
                        auto& ssc = sky.AddComponent<SkySphereComponent>();
                        ssc.SunIntensity = 20.0f;
                        ssc.CloudsDensity = 0.25f;

                        editor->ShowNotification("Created Sun & Sky Atmosphere!", 1);
                        OutlinerPanel::Refresh(editor);
                        WorldSettingsPanel::Refresh(editor);
                    })
                    .content(
                        SNew(SHorizontalBox).spacing(6).vCenter()
                        + hSlot().autoWidth().vCenter()[ SNew(SIcon).iconName("light_sun").size(14.0f).color(glm::vec4(1.0f)) ]
                        + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Add Sun & Sky Atmosphere").bold().fontSize(10.5f).color(glm::vec4(1.0f)) ]
                    );

                *atmoBox + vSlot().autoHeight()[ SNew(SBox).padding(0, 4)[ addAtmoBtn ] ];
            }

            auto atmoSection = SNew(SExpandableSection);
            atmoSection->title("Atmosphere & Environment")
                .expanded(true)
                .headerColor(glm::vec4{ 0.145f, 0.145f, 0.155f, 1.0f })
                .contentWidget(SNew(SBox).padding(6, 4, 4, 4)[ atmoBox ]);
            *contentBox << vSlot().autoHeight()[ atmoSection ];
        }

        // =========================================================================
        // Section 4: Navigation & AI
        // =========================================================================
        if (matchesFilter("Navigation", "NavMesh AI Pathfinding Bake")) {
            auto navBox = SNew(SVerticalBox).spacing(6);

            auto& nm = NavMeshManager::Get();

            auto autoBakeBox = SNew(SCheckbox);
            autoBakeBox->isChecked(nm.IsAutoGenerateEnabled());
            autoBakeBox->onChanged([](bool checked) {
                NavMeshManager::Get().SetAutoGenerate(checked);
            });
            *navBox + vSlot().autoHeight()[ makeRow("Auto Generate NavMesh", autoBakeBox, "Continuously bakes NavMesh when level geometry changes.") ];

            auto debugDrawBox = SNew(SCheckbox);
            debugDrawBox->isChecked(nm.IsVisualizationEnabled());
            debugDrawBox->onChanged([](bool checked) {
                NavMeshManager::Get().SetVisualizationEnabled(checked);
            });
            *navBox + vSlot().autoHeight()[ makeRow("Draw Walkable Mesh", debugDrawBox, "Draws green navigation polygons in viewport.") ];

            auto rebuildNavBtn = SNew(SButton)
                .padding(10, 6)
                .cornerRadius(4.0f)
                .color(glm::vec4(0.20f, 0.20f, 0.25f, 1.0f))
                .tooltip("Bake navigation mesh immediately for this level")
                .onClicked([scene, editor]() {
                    if (scene) {
                        NavMeshManager::Get().BakeAsync(scene);
                        editor->ShowNotification("Building NavMesh for Level...", 1);
                    }
                })
                .content(
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().autoWidth().vCenter()[ SNew(SIcon).iconName("play").size(12.0f).color(editor::EditorColors::TextPrimary) ]
                    + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Rebuild NavMesh Now").bold().fontSize(10.5f).color(editor::EditorColors::TextPrimary) ]
                );

            *navBox + vSlot().autoHeight()[ SNew(SBox).padding(0, 4)[ rebuildNavBtn ] ];

            auto navSection = SNew(SExpandableSection);
            navSection->title("Navigation")
                .expanded(true)
                .headerColor(glm::vec4{ 0.145f, 0.145f, 0.155f, 1.0f })
                .contentWidget(SNew(SBox).padding(6, 4, 4, 4)[ navBox ]);
            *contentBox << vSlot().autoHeight()[ navSection ];
        }

        // =========================================================================
        // Section 5: World Information & Level Statistics
        // =========================================================================
        if (matchesFilter("Information", "Stats Entities Actors Count Level")) {
            auto statsBox = SNew(SVerticalBox).spacing(4);

            size_t totalEntities = scene->GetRegistry().storage<entt::entity>().size();
            size_t meshCount = scene->GetRegistry().view<MeshRendererComponent>().size();
            size_t lightCount = scene->GetRegistry().view<DirectionalLightComponent>().size()
                              + scene->GetRegistry().view<PointLightComponent>().size()
                              + scene->GetRegistry().view<SpotLightComponent>().size();
            size_t cameraCount = scene->GetRegistry().view<CameraComponent>().size();
            size_t rigidBodyCount = scene->GetRegistry().view<RigidbodyComponent>().size();
            size_t scriptCount = scene->GetRegistry().view<NativeScriptComponent>().size();

            auto makeStatRow = [&](const std::string& label, size_t count) -> Ref<SWidget> {
                return SNew(SHorizontalBox).spacing(8).padding(0, 2)
                    + hSlot().basis(LabelWidth).vCenter()[ SNew(STextBlock).text(label).fontSize(10).color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[ SNew(STextBlock).text(std::to_string(count)).bold().fontSize(10).color(editor::EditorColors::TextPrimary) ];
            };

            *statsBox + vSlot().autoHeight()[ makeStatRow("Total Entities", totalEntities) ];
            *statsBox + vSlot().autoHeight()[ makeStatRow("Static Mesh Actors", meshCount) ];
            *statsBox + vSlot().autoHeight()[ makeStatRow("Light Sources", lightCount) ];
            *statsBox + vSlot().autoHeight()[ makeStatRow("Cameras", cameraCount) ];
            *statsBox + vSlot().autoHeight()[ makeStatRow("Physics Rigidbodies", rigidBodyCount) ];
            *statsBox + vSlot().autoHeight()[ makeStatRow("Script Components", scriptCount) ];

            auto statsSection = SNew(SExpandableSection);
            statsSection->title("Level Statistics")
                .expanded(true)
                .headerColor(glm::vec4{ 0.145f, 0.145f, 0.155f, 1.0f })
                .contentWidget(SNew(SBox).padding(6, 4, 4, 4)[ statsBox ]);
            *contentBox << vSlot().autoHeight()[ statsSection ];
        }
    }

}
