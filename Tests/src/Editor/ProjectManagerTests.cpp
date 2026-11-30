#include <gtest/gtest.h>
#include <Engivix/Core/VFS.h>
#include <Engivix/Core/Service.h>
#include <Engivix/Core/InputManager.h>
#include <Engivix/Input.h>
#include <Engivix/Window.h>
#include "Editor/ProjectManager.h"
#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <string>

using namespace Engivix;

TEST(LuaGameplayAPITests, ProjectManager_CreateLuaProjectScaffoldsAgentsAndStartupLevel) {
    auto tempRoot = std::filesystem::temp_directory_path() / "engivix_new_lua_proj";
    std::error_code ec;
    std::filesystem::remove_all(tempRoot, ec);
    std::filesystem::create_directories(tempRoot);

    std::string oldRoot = VFS::GetActiveProjectRoot();

    ProjectManager pm;
    pm.CreateNewProject(tempRoot.string(), "AlienRunner", "Lua", "3D", "Empty");
    std::filesystem::path projDir = tempRoot / "AlienRunner";

    EXPECT_TRUE(std::filesystem::exists(projDir / "AlienRunner.exproj"));
    EXPECT_TRUE(std::filesystem::exists(projDir / "AGENTS.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / "Scripts" / "GameController.lua"));
    EXPECT_TRUE(std::filesystem::exists(projDir / "Content" / "Levels"));

    std::ifstream pf(projDir / "AlienRunner.exproj");
    nlohmann::json pj = nlohmann::json::parse(pf);
    EXPECT_EQ(pj.value("Language", ""), "Lua");
    EXPECT_EQ(pj.value("StartupLevel", ""), "Content/Levels/Default.exlvl");

    VFS::SetActiveProjectRoot(oldRoot);
    std::filesystem::remove_all(tempRoot, ec);
}


TEST(ProjectManagerTests, CreateCppProjectGeneratesOptimizedCMake) {
    using namespace Engivix;
    std::string testDir = (std::filesystem::temp_directory_path() / "EngivixTestProjectGen").string();
    std::filesystem::remove_all(testDir);
    std::filesystem::create_directories(testDir);

    ProjectManager pm;
    pm.CreateNewProject(testDir, "MyFastGame", "C++", "3D", "Empty");

    std::filesystem::path projFolder = std::filesystem::path(testDir) / "MyFastGame";
    EXPECT_TRUE(std::filesystem::exists(projFolder / "MyFastGame.exproj"));
    EXPECT_TRUE(std::filesystem::exists(projFolder / "CMakeLists.txt"));
    EXPECT_TRUE(std::filesystem::exists(projFolder / "build.bat"));
    EXPECT_TRUE(std::filesystem::exists(projFolder / "src" / "MyFastGameApp.cpp"));

    // Verify CMakeLists.txt content
    std::ifstream cmakeIn(projFolder / "CMakeLists.txt");
    ASSERT_TRUE(cmakeIn.is_open());
    std::string cmakeContent((std::istreambuf_iterator<char>(cmakeIn)), std::istreambuf_iterator<char>());
    cmakeIn.close();

    // Must NOT contain add_subdirectory (which recompiles the engine from scratch)
    EXPECT_EQ(cmakeContent.find("add_subdirectory"), std::string::npos);
    EXPECT_EQ(cmakeContent.find("EngivixBuild"), std::string::npos);

    // Must find Engivix prebuilt package
    EXPECT_NE(cmakeContent.find("find_package(Engivix CONFIG REQUIRED"), std::string::npos);
    EXPECT_NE(cmakeContent.find("target_link_libraries(MyFastGame PRIVATE Engivix::Engine)"), std::string::npos);
    EXPECT_NE(cmakeContent.find("engivix_copy_binaries(MyFastGame)"), std::string::npos);

    // Verify src/MyFastGameApp.cpp content
    std::ifstream appIn(projFolder / "src" / "MyFastGameApp.cpp");
    ASSERT_TRUE(appIn.is_open());
    std::string appContent((std::istreambuf_iterator<char>(appIn)), std::istreambuf_iterator<char>());
    appIn.close();

    EXPECT_NE(appContent.find("#include <Engivix.h>"), std::string::npos);
    EXPECT_NE(appContent.find("class MyFastGameApp : public Engivix::Application"), std::string::npos);
    EXPECT_NE(appContent.find("CreateApplication"), std::string::npos);

    // Clean up
    std::filesystem::remove_all(testDir);
}

TEST(ProjectManagerTests, DefaultInputProfileJsonAndIniGeneration) {
    using namespace Engivix;
    nlohmann::json j = ProjectManager::GetDefaultInputConfigJson();
    EXPECT_TRUE(j.contains("actions"));
    EXPECT_TRUE(j.contains("axes"));

    // Check actions
    std::unordered_set<std::string> actions;
    for (const auto& act : j["actions"]) {
        actions.insert(act["name"].get<std::string>());
    }
    EXPECT_TRUE(actions.count("Jump"));
    EXPECT_TRUE(actions.count("Sprint"));
    EXPECT_TRUE(actions.count("Crouch"));
    EXPECT_TRUE(actions.count("Interact"));
    EXPECT_TRUE(actions.count("Fire"));
    EXPECT_TRUE(actions.count("Pause"));

    // Check axes
    std::unordered_set<std::string> axes;
    for (const auto& ax : j["axes"]) {
        axes.insert(ax["name"].get<std::string>());
    }
    EXPECT_TRUE(axes.count("MoveForward"));
    EXPECT_TRUE(axes.count("MoveRight"));
    EXPECT_TRUE(axes.count("Turn"));
    EXPECT_TRUE(axes.count("LookUp"));

    // INI Generation
    std::string ini = ProjectManager::GetDefaultInputIniContent();
    EXPECT_NE(ini.find("[/Script/Engine.InputSettings]"), std::string::npos);
    EXPECT_NE(ini.find("+ActionMappings=(ActionName=\"Jump\""), std::string::npos);
    EXPECT_NE(ini.find("+ActionMappings=(ActionName=\"Sprint\""), std::string::npos);
    EXPECT_NE(ini.find("+AxisMappings=(AxisName=\"MoveForward\""), std::string::npos);
    EXPECT_NE(ini.find("+AxisMappings=(AxisName=\"MoveRight\""), std::string::npos);
    EXPECT_NE(ini.find("+AxisMappings=(AxisName=\"Turn\""), std::string::npos);
    EXPECT_NE(ini.find("+AxisMappings=(AxisName=\"LookUp\""), std::string::npos);

    // INI Parsing Round-Trip
    nlohmann::json parsed = ProjectManager::ParseInputIniToJson(ini);
    EXPECT_TRUE(parsed.contains("actions"));
    EXPECT_TRUE(parsed.contains("axes"));
    EXPECT_EQ(parsed["actions"].size(), j["actions"].size());
    EXPECT_EQ(parsed["axes"].size(), j["axes"].size());
}

TEST(ProjectManagerTests, CreateNewProjectGeneratesDefaultInputFiles) {
    using namespace Engivix;
    std::string testDir = (std::filesystem::temp_directory_path() / "EngivixTestProjectInputGen").string();
    std::filesystem::remove_all(testDir);
    std::filesystem::create_directories(testDir);

    ProjectManager pm;
    pm.CreateNewProject(testDir, "InputTestGame", "C++", "3D", "Empty");

    std::filesystem::path projFolder = std::filesystem::path(testDir) / "InputTestGame";
    EXPECT_TRUE(std::filesystem::exists(projFolder / "Config" / "DefaultInput.ini"));
    EXPECT_TRUE(std::filesystem::exists(projFolder / "Config" / "InputMappings.json"));
    EXPECT_TRUE(std::filesystem::exists(projFolder / "Content" / "ProjectInput.input"));

    // Verify DefaultInput.ini content
    std::ifstream iniIn(projFolder / "Config" / "DefaultInput.ini");
    ASSERT_TRUE(iniIn.is_open());
    std::string iniContent((std::istreambuf_iterator<char>(iniIn)), std::istreambuf_iterator<char>());
    iniIn.close();
    EXPECT_NE(iniContent.find("ActionName=\"Jump\""), std::string::npos);
    EXPECT_NE(iniContent.find("ActionName=\"Sprint\""), std::string::npos);
    EXPECT_NE(iniContent.find("AxisName=\"MoveForward\""), std::string::npos);

    // Verify InputMappings.json content
    std::ifstream jsonIn(projFolder / "Config" / "InputMappings.json");
    ASSERT_TRUE(jsonIn.is_open());
    nlohmann::json loadedJson;
    jsonIn >> loadedJson;
    jsonIn.close();
    EXPECT_TRUE(loadedJson.contains("actions"));
    EXPECT_TRUE(loadedJson.contains("axes"));

    class MockWindowForInput : public IPlatformWindow {
    public:
        void ProcessEvents() override {}
        void OnUpdate() override {}
        unsigned int GetWidth() const override { return 1280; }
        unsigned int GetHeight() const override { return 720; }
        void SetTitle(const std::string&) override {}
        void SetVSync(bool) override {}
        bool IsVSync() const override { return false; }
        void Close() override {}
        bool IsClosed() const override { return false; }
        void SetCursor(int) override {}
        void* GetNativeWindow() const override { return nullptr; }
        void MakeContextCurrent() override {}
        void SetEventCallback(const EventCallbackFn&) override {}
    };

    ServiceRegistry registry;
    MockWindowForInput window;
    InputManager inputManager(window);
    registry.SetInstance(inputManager);

    // Verify runtime LoadInputProfile loads mappings into Input
    ProjectManager::LoadInputProfile(projFolder.string());
    const auto& jumpKeys = Input::GetActionKeys("Jump");
    EXPECT_FALSE(jumpKeys.empty());
    const auto& sprintKeys = Input::GetActionKeys("Sprint");
    EXPECT_FALSE(sprintKeys.empty());

    std::string resolvedPath = ProjectManager::ResolveProjectInputConfigPath(projFolder.string());
    EXPECT_FALSE(resolvedPath.empty());
    EXPECT_TRUE(std::filesystem::exists(resolvedPath));

    // Clean up
    std::filesystem::remove_all(testDir);
}

TEST(ProjectManagerTests, BuildConfigurationPersistsInExproj) {
    using namespace Engivix;
    std::filesystem::path tempRoot = std::filesystem::temp_directory_path() / "EngivixBuildConfigPersistTest";
    std::filesystem::remove_all(tempRoot);
    std::filesystem::create_directories(tempRoot);

    {
        ProjectManager pm;
        pm.CreateNewProject(tempRoot.string(), "ShipTestGame", "Lua", "3D", "Empty");
        std::filesystem::path exprojPath = tempRoot / "ShipTestGame" / "ShipTestGame.exproj";
        ASSERT_TRUE(std::filesystem::exists(exprojPath));

        pm.OpenProject(exprojPath.string());
        ActiveProjectSettings s = pm.GetSettings();
        EXPECT_EQ(s.BuildConfiguration, "Development");

        s.BuildConfiguration = "Shipping";
        pm.SaveSettings(s);

        ProjectManager pmReloaded;
        pmReloaded.OpenProject(exprojPath.string());
        ActiveProjectSettings reloaded = pmReloaded.GetSettings();
        EXPECT_EQ(reloaded.BuildConfiguration, "Shipping");

        reloaded.BuildConfiguration = "Both";
        pmReloaded.SaveSettings(reloaded);
        ProjectManager pmReloadedBoth;
        pmReloadedBoth.OpenProject(exprojPath.string());
        EXPECT_EQ(pmReloadedBoth.GetSettings().BuildConfiguration, "Both");
    }

    std::filesystem::remove_all(tempRoot);
}







