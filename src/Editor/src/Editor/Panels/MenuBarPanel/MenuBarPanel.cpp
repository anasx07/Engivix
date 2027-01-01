#include "EditorApp.h"
#include "MenuBarPanel.h"
#include "Editor/EditorUI.h"
#include "Editor/ProjectManager.h"
#include "Editor/Panels/UIEditorPanel/UIEditorPanel.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Editor/Panels/MaterialEditorPanel/MaterialEditorPanel.h"
#include "Editor/Panels/AssetGarbageCollectorPanel/AssetGarbageCollectorPanel.h"
#include "Editor/Panels/SceneDoctorPanel/SceneDoctorPanel.h"
#include "Editor/Panels/ProjectSettingsPanel/ProjectSettingsPanel.h"
#include "Editor/Panels/InputConfigEditorPanel/InputConfigEditorPanel.h"
#include "Editor/Panels/ContentBrowserPanel/ContentBrowserPanel.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/Panels/SkyBuilderPanel/SkyBuilderPanel.h"
#include "Editor/Panels/KimodoPanel/KimodoMotionPanel.h"
#include "Editor/Panels/AnimSequenceEditorPanel/AnimSequenceEditorPanel.h"
#include "Editor/Panels/DetailsPanel/DetailsPanel.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Editor/AssetImportWizard.h"
#include "Editor/NativeDialogs.h"
#include "Engivix/Application.h"
#include "Engivix/EditorSupport/AutoSaveManager.h"
#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuBar.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Editor/Widgets/Docking/FTabManager.h"
#include "Editor/Scripting/Python/PythonEngine.h"

namespace Engivix {
    Ref<Engivix::UI::SWidget> MenuBarPanel::Build(EditorUI* editor, const std::string& projectPath, std::function<void()> onBackToWelcome) {
        using namespace Engivix::UI;

        return SNew(SMenuBar)
            .Menu("File", [editor, projectPath, onBackToWelcome](FMenuBuilder& menu) {
                menu.Item("Create New Level...", [editor, projectPath](){
                    auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                    app.PromptSaveDirtyContent([editor, projectPath]() {
                        editor->ShowCreateLevelModal(projectPath);
                    });
                }, "file-plus", "Ctrl+N")
                    .Item("Open Scene...", [](){
                        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                        auto pathOpt = NativeDialogs::OpenFile(L"Engivix Scene (*.escene)", L"*.escene");
                        if (pathOpt) {
                            std::string path = *pathOpt;
                            app.PromptSaveDirtyContent([&app, path]() {
                                app.LoadScene(path);
                            });
                        }
                    }, "folder-open", "Ctrl+O")
                    .Submenu("Open Recent Level", [](FMenuBuilder& sub) {
                        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                        const auto& recent = app.GetProjectManager().GetRecentLevels();
                        if (recent.empty()) {
                            auto emptyItem = CreateRef<SMenuItem>();
                            emptyItem->label("(No Recent Levels)").enabled(false);
                            sub.Item(emptyItem);
                        } else {
                            for (const auto& levelPath : recent) {
                                std::filesystem::path p(levelPath);
                                std::string displayName = p.filename().string();
                                sub.Item(displayName, [&app, levelPath]() {
                                    app.PromptSaveDirtyContent([&app, levelPath]() {
                                        app.LoadScene(levelPath);
                                    });
                                }, "map-pin");
                            }
                        }
                    }, "clock")
                    .Separator()
                    .Item("Import Asset...", [](){ AssetImportWizard::ImportWithPicker(); }, "download")
                    .Item("Import Into Level...", [](){ AssetImportWizard::ImportIntoLevelWithPicker(); }, "layers")
                    .Separator()
                    .Item("Save", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).SaveScene(); }, "save", "Ctrl+S")
                    .Item("Save All", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).SaveAll(); }, "layers", "Ctrl+Shift+S")
                    .Item("Save As...", [editor, projectPath](){ editor->ShowSaveAsModal(projectPath); }, "save")
                    .Separator()
                    .Submenu("Package Project", [](FMenuBuilder& sub) {
                        sub.Item("Stage Project (Windows)", []() {
                            static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).StageProjectWindows();
                        }, "layers")
                        .Item("Package Project (Windows)...", []() {
                            static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).PackageProjectWindows();
                        }, "monitor")
                        .Separator()
                        .Item("Test Staged Build", []() {
                            static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).LaunchStagedBuild();
                        }, "rocket");
                    }, "package")
                    .Separator();
                
                if (onBackToWelcome) {
                    menu.Item("Back to Projects...", [onBackToWelcome]() {
                        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                        app.PromptSaveDirtyContent([onBackToWelcome]() {
                            onBackToWelcome();
                        });
                    }, "arrow-left")
                        .Separator();
                }
                
                menu.Item("Exit", [](){
                    auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                    app.PromptSaveDirtyContent([&app]() {
                        AutoSaveManager::Get().Shutdown();
                        if (app.GetEditorUI_Ptr()) app.GetEditorUI_Ptr()->SaveUserSettings();
                        app.Close();
                    });
                }, "log-out", "Alt+F4");
            })
            .Menu("Edit", [editor, projectPath](FMenuBuilder& menu) {
                menu.Item("Undo", [editor](){ CommandHistory::Undo(); DetailsPanel::Refresh(editor); }, "rotate-ccw", "Ctrl+Z")
                    .Item("Redo", [editor](){ CommandHistory::Redo(); DetailsPanel::Refresh(editor); }, "rotate-cw", "Ctrl+Y")
                    .Submenu("Undo History", [editor](FMenuBuilder& histMenu) {
                        const auto& undoStack = CommandHistory::GetUndoStack();
                        const auto& redoStack = CommandHistory::GetRedoStack();
                        if (undoStack.empty() && redoStack.empty()) {
                            histMenu.Item("(Empty)", []() {}, "clock");
                            return;
                        }
                        if (!undoStack.empty()) {
                            const size_t maxUndo = std::min<size_t>(undoStack.size(), 12);
                            for (size_t i = 0; i < maxUndo; ++i) {
                                const size_t idx = undoStack.size() - 1 - i;
                                std::string desc = undoStack[idx] ? undoStack[idx]->GetDescription() : "";
                                if (desc.empty()) desc = "Action #" + std::to_string(idx + 1);
                                const size_t steps = i + 1;
                                histMenu.Item("Undo: " + desc, [editor, steps]() {
                                    for (size_t s = 0; s < steps; ++s) CommandHistory::Undo();
                                    DetailsPanel::Refresh(editor);
                                }, "rotate-ccw");
                            }
                        }
                        if (!redoStack.empty()) {
                            histMenu.Separator();
                            const size_t maxRedo = std::min<size_t>(redoStack.size(), 8);
                            for (size_t i = 0; i < maxRedo; ++i) {
                                const size_t idx = redoStack.size() - 1 - i;
                                std::string desc = redoStack[idx] ? redoStack[idx]->GetDescription() : "";
                                if (desc.empty()) desc = "Action #" + std::to_string(idx + 1);
                                const size_t steps = i + 1;
                                histMenu.Item("Redo: " + desc, [editor, steps]() {
                                    for (size_t s = 0; s < steps; ++s) CommandHistory::Redo();
                                    DetailsPanel::Refresh(editor);
                                }, "rotate-cw");
                            }
                        }
                        histMenu.Separator()
                            .Item("Clear History", [editor]() {
                                CommandHistory::Clear();
                                if (editor) editor->ShowNotification("Undo/Redo history cleared.", 0);
                            }, "trash-2");
                    }, "clock")
                    .Separator()
                    .Item("Project Settings...", [editor](){ ProjectSettingsPanel::Show(editor); }, "settings")
                    .Item("Input Settings...", [editor, projectPath](){
                        std::string projectDir = std::filesystem::path(projectPath).parent_path().string();
                        std::string inputConfigPath = ProjectManager::ResolveProjectInputConfigPath(projectDir);
                        InputConfigEditorPanel::OpenAsset(editor, inputConfigPath);
                    }, "sliders")
                    .Item("Editor Settings...",  [editor](){ EditorSettingsPanel::ShowInTab(editor); }, "tool")
                    .Separator()
                    .Item("Create New Level...", [editor, projectPath](){
                        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                        app.PromptSaveDirtyContent([editor, projectPath]() {
                            editor->ShowCreateLevelModal(projectPath);
                        });
                    }, "file-plus", "Ctrl+N")
                    .Separator()
                    .Item("Cut", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).CutSelected(); }, "scissors", "Ctrl+X")
                    .Item("Copy", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).CopySelected(); }, "copy", "Ctrl+C")
                    .Item("Paste", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).PasteSelected(); }, "clipboard", "Ctrl+V")
                    .Item("Duplicate", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).DuplicateSelected(); }, "layers", "Ctrl+D")
                    .Item("Delete", [](){ static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).DeleteSelected(); }, "trash-2", "Del");
            })
            .Menu("Create", [editor](FMenuBuilder& menu) {
                menu.Submenu("Gameplay Presets", [editor](FMenuBuilder& sub) {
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
                                OutlinerPanel::Refresh(editor);
                                if (auto cb = editor->GetContentBrowser()) {
                                    cb->refresh();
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
                                ((Engivix::EditorApp&)Application::Get()).SetSceneDirty(true);
                                OutlinerPanel::Refresh(editor);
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
                                ((Engivix::EditorApp&)Application::Get()).SetSceneDirty(true);
                                OutlinerPanel::Refresh(editor);
                            }
                        }
                    }, "truck");
                })
                .Separator()
                .Item("Empty Actor", [editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto camPos = editor->GetState().Camera.GetPosition();
                        auto camFwd = editor->GetState().Camera.GetForwardDirection();
                        auto entity = scene->CreateEntity("Empty Actor");
                        entity.GetComponent<TransformComponent>().Translation = camPos + camFwd * 5.0f;
                        if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                        ((Engivix::EditorApp&)Application::Get()).SetSceneDirty(true);
                        OutlinerPanel::Refresh(editor);
                    }
                }, "empty_axis")
                .Item("Directional Light", [editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto entity = scene->CreateEntity("Directional Light");
                        entity.AddComponent<DirectionalLightComponent>();
                        if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                        ((Engivix::EditorApp&)Application::Get()).SetSceneDirty(true);
                        OutlinerPanel::Refresh(editor);
                    }
                }, "light_sun")
                .Item("Point Light", [editor]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        auto camPos = editor->GetState().Camera.GetPosition();
                        auto camFwd = editor->GetState().Camera.GetForwardDirection();
                        auto entity = scene->CreateEntity("Point Light");
                        entity.GetComponent<TransformComponent>().Translation = camPos + camFwd * 4.0f;
                        entity.AddComponent<PointLightComponent>();
                        if (editor->GetState().Selection) editor->GetState().Selection->SetSelection(entity.GetHandle());
                        ((Engivix::EditorApp&)Application::Get()).SetSceneDirty(true);
                        OutlinerPanel::Refresh(editor);
                    }
                }, "light_point");
            })
            .Menu("Window", [editor, projectPath](FMenuBuilder& menu) {
                menu.Item("Viewport", [editor](){ editor->TryInvokePanel("LevelViewport"); }, "eye")
                    .Item("Outliner", [editor](){ editor->TryInvokePanel("Outliner"); }, "list")
                    .Item("Place Actors", [editor](){ editor->TryInvokePanel("Primitives"); }, "mesh_cube")
                    .Item("Details", [editor](){ editor->TryInvokePanel("Details"); }, "sliders")
                    .Item("World Settings", [editor](){ editor->TryInvokePanel("WorldSettings"); }, "globe")
                    .Item("Content Browser", [editor](){ editor->TryInvokePanel("ContentBrowser"); }, "folder")
                    .Separator()
                    .Item("Asset Browser", [editor](){ ContentBrowserPanel::ShowInTab(editor); }, "archive")
                    .Item("UI Editor", [editor](){ UIEditorPanel::ShowInTab(editor); }, "layout")
                    .Item("Blueprint Editor", [editor](){ BlueprintEditorPanel::ShowInTab(editor); }, "nodetree")
                    .Item("Material Editor", [editor](){ MaterialEditorPanel::OpenAsset(editor, ""); }, "material")
                    .Item("Input Editor", [editor, projectPath](){
                        std::string projectDir = std::filesystem::path(projectPath).parent_path().string();
                        std::string inputConfigPath = ProjectManager::ResolveProjectInputConfigPath(projectDir);
                        InputConfigEditorPanel::OpenAsset(editor, inputConfigPath);
                    }, "sliders")
                    .Item("Asset Garbage Collector", [editor](){ AssetGarbageCollectorPanel::ShowInTab(editor); }, "trash")
                    .Item("Scene Doctor & GPU Profiler", [editor](){ SceneDoctorPanel::ShowInTab(editor); }, "activity")
                    .Item("Kimodo Motion Generator", [editor](){ KimodoMotionPanel::ShowInTab(editor); }, "play")
                    .Item("Animation Sequence Studio", [editor](){ AnimSequenceEditorPanel::OpenAsset(editor, ""); }, "play")
                    .Separator()
                    .Item("Reset Layout", [editor](){ editor->ResetLayout(); }, "rotate-ccw");
            })
            .Menu("Tools", [editor](FMenuBuilder& menu) {
                menu.Item("AI Motion Generator (NVIDIA Kimodo)...", [editor](){ KimodoMotionPanel::ShowInTab(editor); }, "film")
                    .Separator()
                    .Item("Run Python Script (*.py)...", [editor]() {
                    auto pathOpt = NativeDialogs::OpenFile(L"Python Script (*.py)", L"*.py");
                    if (pathOpt) {
                        std::string path = *pathOpt;
                        if (PythonEngine::ExecuteFile(path)) {
                            editor->ShowNotification("Python script executed successfully: " + std::filesystem::path(path).filename().string(), 1);
                        } else {
                            editor->ShowNotification("Python script execution failed! Check output log.", 2);
                        }
                    }
                }, "terminal")
                .Separator()
                .Item("Python Documentation & API...", []() {
                    Engivix::UI::UILogger::info("Engivix Python API: import engivix; scene = engivix.get_active_scene(); e = scene.create_entity('Hero')");
                }, "help-circle");
            })
            .Menu("Plugins", [editor](FMenuBuilder& menu) {
                menu.Submenu("Added Plugins", [editor](FMenuBuilder& sub) {
                    sub.Item("Sky Builder", [editor](){ SkyBuilderPanel::ShowInTab(editor); }, "mat_sphere_sky");
                }, "puzzle")
                .Item("Plugins Library", [](){
                    Engivix::UI::UILogger::info("Plugins Library feature is coming soon!");
                }, "package");
            })
            .Menu("Help", [](FMenuBuilder& menu) {
                menu.Item("About Engivix...", [](){}, "info");
            })
            .widget;
    }
}
