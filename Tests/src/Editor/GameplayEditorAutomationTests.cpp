#include <gtest/gtest.h>
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Gameplay/CharacterMovementComponent.h"
#include "Engivix/Gameplay/Combat/CombatComponent.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/GAS/GAS.h"
#include "Engivix/Navigation/NavMesh.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Input.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/IGUISerializer.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scripting/LuaScript.h"
#include "Engivix/Renderer/Renderer3D.h"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <glm/glm.hpp>
#include "Editor/ProjectTemplates.h"
#include "Editor/ProjectManager.h"

namespace Engivix {

    TEST(GameplayPhysicsAutomations, ThirdPersonTemplate_DiscoverApplyAndRunLevel) {
        if (const char* exportDir = std::getenv("ENGIVIX_EXPORT_THIRDPERSON_TEMPLATE")) {
            ASSERT_TRUE(GameplayPhysicsAutomations::ExportThirdPersonTemplate(exportDir));
        }

        // Verify built-in ThirdPerson template exists on disk and is discovered by ProjectTemplates
        ProjectTemplates::Reload();
        const ProjectTemplate* tpTemplate = ProjectTemplates::Find("Third Person");
        ASSERT_NE(tpTemplate, nullptr);
        EXPECT_EQ(tpTemplate->DefaultMode, "3D");

        // Also verify ExportThirdPersonTemplate produces complete self-contained assets
        std::filesystem::path tempExportDir = std::filesystem::temp_directory_path() / "Engivix_ExportedTPTemplate";
        std::filesystem::remove_all(tempExportDir);
        ASSERT_TRUE(GameplayPhysicsAutomations::ExportThirdPersonTemplate(tempExportDir.string()));
        EXPECT_TRUE(std::filesystem::exists(tempExportDir / "template.json"));
        EXPECT_TRUE(std::filesystem::exists(tempExportDir / "Content" / "Blueprints" / "BP_ThirdPersonCharacter.exbp"));
        EXPECT_TRUE(std::filesystem::exists(tempExportDir / "Content" / "UI" / "PlayerHUD.exui"));
        EXPECT_TRUE(std::filesystem::exists(tempExportDir / "Content" / "Levels" / "Default.exlvl"));

        // Apply the built-in "Third Person" template into a fresh mock game project folder
        std::filesystem::path tempGameProj = std::filesystem::temp_directory_path() / "Engivix_ThirdPersonGameProj";
        std::filesystem::remove_all(tempGameProj);
        std::filesystem::create_directories(tempGameProj);
        ProjectTemplates::ApplyTemplate("Third Person", tempGameProj.string());

        std::filesystem::path projBp = tempGameProj / "Content" / "Blueprints" / "BP_ThirdPersonCharacter.exbp";
        std::filesystem::path projHud = tempGameProj / "Content" / "UI" / "PlayerHUD.exui";
        std::filesystem::path projLevel = tempGameProj / "Content" / "Levels" / "Default.exlvl";
        EXPECT_TRUE(std::filesystem::exists(projBp));
        EXPECT_TRUE(std::filesystem::exists(projHud));
        EXPECT_TRUE(std::filesystem::exists(projLevel));

        // Verify Default.exlvl uses portable project-relative paths (not absolute workspace/template paths)
        {
            std::ifstream lvlIn(projLevel);
            std::string lvlContents((std::istreambuf_iterator<char>(lvlIn)), std::istreambuf_iterator<char>());
            std::string lowerLvl = lvlContents;
            std::transform(lowerLvl.begin(), lowerLvl.end(), lowerLvl.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            EXPECT_NE(lowerLvl.find("bp_thirdpersoncharacter.exbp"), std::string::npos);
            EXPECT_EQ(lowerLvl.find("enginecontent/templates"), std::string::npos);
        }

        // Mount mock game project and load + play Default.exlvl cleanly
        struct ScopedRoot {
            std::string Prev;
            explicit ScopedRoot(const std::string& p) : Prev(VFS::GetActiveProjectRoot()) {
                VFS::SetActiveProjectRoot(p);
            }
            ~ScopedRoot() { VFS::SetActiveProjectRoot(Prev); }
        } guard(tempGameProj.string());

        auto loadedScene = std::make_shared<Scene>();
        SceneSerializer serializer(loadedScene);
        ASSERT_TRUE(serializer.Deserialize(projLevel.string()));

        EXPECT_TRUE((bool)loadedScene->FindEntityByTag("BP_ThirdPersonCharacter"));
        EXPECT_TRUE((bool)loadedScene->FindEntityByTag("Sun_DirectionalLight"));
        EXPECT_TRUE((bool)loadedScene->FindEntityByTag("InteractiveTargetDummy"));
        EXPECT_TRUE((bool)loadedScene->FindEntityByTag("CombatGuardAI"));
        EXPECT_TRUE((bool)loadedScene->FindEntityByTag("Elevator_Platform"));
        EXPECT_TRUE((bool)loadedScene->FindEntityByTag("Moving_Shuttle_Platform"));

        loadedScene->OnRuntimeStart();
        for (int i = 0; i < 10; ++i) {
            loadedScene->UpdateRuntime(1.0f / 60.0f);
        }
        loadedScene->OnRuntimeStop();

        std::filesystem::remove_all(tempExportDir);
        std::filesystem::remove_all(tempGameProj);
    }

    TEST(GameplayPhysicsAutomations, RollingSphere_TargetedRHIsAndUserSettingsPersistence) {
        const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path exprojPath = projRoot / "RollingCubeGame.exproj";
        const std::filesystem::path menuPath = projRoot / "Content" / "Levels" / "MainMenu.exlvl";
        if (!std::filesystem::exists(exprojPath) || !std::filesystem::exists(menuPath)) {
            GTEST_SKIP() << "RollingCubeGame project not present";
        }

        const std::filesystem::path gusPath = projRoot / "Saved" / "Config" / "GameUserSettings.json";
        struct ScopedCleanup {
            std::string PrevRoot;
            std::filesystem::path GusPath;
            bool ExistedBefore = false;
            std::string PrevContent;
            ScopedCleanup(const std::string& r, const std::filesystem::path& g)
                : PrevRoot(VFS::GetActiveProjectRoot()), GusPath(g) {
                VFS::SetActiveProjectRoot(r);
                Input::SetHeadlessMode(true);
                if (std::filesystem::exists(GusPath)) {
                    ExistedBefore = true;
                    std::ifstream in(GusPath);
                    PrevContent.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                    in.close();
                    std::error_code ec;
                    std::filesystem::remove(GusPath, ec);
                }
            }
            ~ScopedCleanup() {
                Input::SetHeadlessMode(false);
                VFS::SetActiveProjectRoot(PrevRoot);
                std::error_code ec;
                if (ExistedBefore) {
                    std::ofstream out(GusPath);
                    out << PrevContent;
                } else {
                    std::filesystem::remove(GusPath, ec);
                }
            }
        } cleanupGuard(projRoot.string(), gusPath);

        // Verify UE5 TargetedRHIs & ProjectManager persistence
        ProjectManager pm;
        pm.OpenProject(exprojPath.string());
        auto settings = pm.GetSettings();
        EXPECT_EQ(settings.RHIBackend, "Direct3D 12");
        ASSERT_GE(settings.TargetedRHIs.size(), 3u);

        // Verify MainMenu Lua Graphics API switcher writes GameUserSettings.json
        PhysicsWorld3D::Init();
        ScriptEngine::Init();
        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(menuPath.string()));
        sceneManager.OnScenePlay();
        auto menuScene = sceneManager.GetActiveScene();
        ASSERT_NE(menuScene, nullptr);

        Entity menuCtrl = menuScene->FindEntityByTag("MainMenuController");
        ASSERT_TRUE(menuCtrl);
        auto& nsc = menuCtrl.GetComponent<NativeScriptComponent>();
        ASSERT_NE(nsc.Instance, nullptr);

        std::string expectedNext = settings.TargetedRHIs.front();
        for (size_t i = 0; i < settings.TargetedRHIs.size(); ++i) {
            if (settings.TargetedRHIs[i] == settings.RHIBackend) {
                expectedNext = settings.TargetedRHIs[(i + 1) % settings.TargetedRHIs.size()];
                break;
            }
        }

        nsc.Instance->CallMethod("OnSwitchGraphicsClicked");
        menuScene->UpdateRuntime(1.0f / 60.0f);

        ASSERT_TRUE(std::filesystem::exists(gusPath));
        std::ifstream gusIn(gusPath);
        nlohmann::json gusJson;
        gusIn >> gusJson;
        std::string savedRhi = gusJson.value("RHIBackend", "");
        EXPECT_EQ(savedRhi, expectedNext);

        auto& menuUi = menuCtrl.GetComponent<UIComponent>();
        auto graphicsInfo = menuUi.IGUIRoot->FindChild<IGUIText>("GraphicsInfoText");
        ASSERT_NE(graphicsInfo, nullptr);
        EXPECT_NE(graphicsInfo->GetText().find(expectedNext), std::string::npos);

        sceneManager.OnSceneStop();
        PhysicsWorld3D::Shutdown();
    }


}
