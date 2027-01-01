#include <gtest/gtest.h>
#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneSerializer.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace Engivix;

namespace {
    struct TempToolkitProject {
        std::filesystem::path Root;
        std::filesystem::path ExprojPath;

        explicit TempToolkitProject(const std::string& name) {
            Root = std::filesystem::temp_directory_path() / name;
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
            std::filesystem::create_directories(Root / "Content" / "Levels");
            std::filesystem::create_directories(Root / "Scripts");
            ExprojPath = Root / (name + ".exproj");

            std::ofstream pf(ExprojPath);
            pf << nlohmann::json({
                { "Name", name },
                { "EngineVersion", "0.1.0" },
                { "Language", "Lua" },
                { "Mode", "3D" },
                { "StartupLevel", "Content/Levels/Default.exlvl" }
            }).dump(2);
        }

        ~TempToolkitProject() {
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
        }
    };
}

TEST(AIProjectToolkitTests, DumpSchemaIncludesComponentsAndLuaAPI) {
    nlohmann::json schema = AIProjectToolkit::DumpSchemaJson();
    ASSERT_TRUE(schema.contains("components"));
    ASSERT_TRUE(schema["components"].is_array());
    ASSERT_TRUE(schema.contains("luaAPI"));

    bool foundTransform = false;
    bool foundPointLight = false;
    for (const auto& c : schema["components"]) {
        if (c.value("name", "") == "TransformComponent") foundTransform = true;
        if (c.value("name", "") == "PointLightComponent") foundPointLight = true;
    }
    EXPECT_TRUE(foundTransform);
    EXPECT_TRUE(foundPointLight);
}

TEST(AIProjectToolkitTests, ValidateProjectDetectsValidAndBrokenAssets) {
    TempToolkitProject proj("engivix_validate_test");

    {
        std::ofstream sf(proj.Root / "Scripts" / "ValidPlayer.lua");
        sf << "function OnCreate() Log('ok') end\n";
    }

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("Runner");
    player.AddComponent<CameraComponent>().Primary = true;
    player.AddComponent<NativeScriptComponent>().BindByName("Scripts/ValidPlayer.lua");
    SceneSerializer serializer(scene);
    serializer.Serialize((proj.Root / "Content" / "Levels" / "Default.exlvl").string());

    auto validReport = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_TRUE(validReport.Valid);
    EXPECT_TRUE(validReport.Errors.empty());

    // Introduce Lua syntax error & verify ValidateProject catches it cleanly
    {
        std::ofstream badSf(proj.Root / "Scripts" / "Broken.lua");
        badSf << "function OnUpdate(dt\n  broken syntax !!!\n";
    }
    auto brokenReport = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_FALSE(brokenReport.Valid);
    EXPECT_FALSE(brokenReport.Errors.empty());
}

TEST(AIProjectToolkitTests, HeadlessPlaytestInjectsKeyboardAndMouseInputsAndCapturesReport) {
    TempToolkitProject proj("engivix_playtest_test");

    {
        std::ofstream sf(proj.Root / "Scripts" / "RunnerSim.lua");
        sf << "local shots = 0\n"
           << "function OnUpdate(dt)\n"
           << "    if Input.IsKeyPressed(KeyCode.W) then\n"
           << "        local x, y, z = GetPosition()\n"
           << "        SetPosition(x, y, z - 10.0 * dt)\n"
           << "    end\n"
           << "    if Input.IsMouseButtonJustPressed(MouseButton.Left) then\n"
           << "        shots = shots + 1\n"
           << "        local p = CreateEntity('LaserBolt_' .. tostring(shots))\n"
           << "        SetPrimitiveMesh(p, 'Sphere')\n"
           << "        HUD.Message('Shot', 'Fired ' .. tostring(shots), 2.0, 1.0, 1.0, 0.0)\n"
           << "    end\n"
           << "end\n";
    }

    auto scene = std::make_shared<Scene>();
    Entity player = scene->CreateEntity("AlienRunner");
    player.AddComponent<CameraComponent>().Primary = true;
    player.AddComponent<NativeScriptComponent>().BindByName("Scripts/RunnerSim.lua");
    SceneSerializer serializer(scene);
    serializer.Serialize((proj.Root / "Content" / "Levels" / "Default.exlvl").string());

    HeadlessPlaytestRequest req;
    req.ProjectPath = proj.ExprojPath.string();
    req.Frames = 30;
    req.Inputs = AIProjectToolkit::ParseInputSpec("Key:W:0-29;MouseButton:Left:10-12");

    auto report = AIProjectToolkit::RunHeadlessPlaytest(req);
    EXPECT_TRUE(report.Success);
    EXPECT_EQ(report.SimulatedFrames, 30);
    EXPECT_TRUE(report.HasPrimaryCamera);
    EXPECT_GT(report.EntityCountEnd, report.EntityCountStart);

    bool foundMovedPlayer = false;
    bool foundBolt = false;
    for (const auto& snap : report.Entities) {
        if (snap.Tag == "AlienRunner") {
            foundMovedPlayer = true;
            EXPECT_LT(snap.Position.z, -4.0f);
        }
        if (snap.Tag == "LaserBolt_1") {
            foundBolt = true;
        }
    }
    EXPECT_TRUE(foundMovedPlayer);
    EXPECT_TRUE(foundBolt);
    EXPECT_FALSE(report.ScreenMessages.empty());
}

TEST(AIProjectToolkitTests, ValidateProjectDetectsBrokenExuiAndExprefab) {
    TempToolkitProject proj("engivix_validate_ui_prefab");
    std::filesystem::create_directories(proj.Root / "Content" / "UI");
    std::filesystem::create_directories(proj.Root / "Content" / "Prefabs");

    {
        std::ofstream sf(proj.Root / "Scripts" / "Main.lua");
        sf << "function OnCreate() end\n";
    }
    auto scene = std::make_shared<Scene>();
    Entity cam = scene->CreateEntity("MainCamera");
    cam.AddComponent<CameraComponent>().Primary = true;
    SceneSerializer serializer(scene);
    serializer.Serialize((proj.Root / "Content" / "Levels" / "Default.exlvl").string());

    {
        std::ofstream uf(proj.Root / "Content" / "UI" / "HUD.exui");
        uf << "{ \"root\": { \"type\": \"Panel\" } }\n";
    }
    {
        std::ofstream pff(proj.Root / "Content" / "Prefabs" / "Crate.exprefab");
        pff << nlohmann::json({ { "entities", { { { "TagComponent", { { "Tag", "Crate" } } } } } } }).dump();
    }
    auto okReport = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_TRUE(okReport.Valid);

    {
        std::ofstream badUf(proj.Root / "Content" / "UI" / "Broken.exui");
        badUf << "{ invalid json !!!";
    }
    {
        std::ofstream badPf(proj.Root / "Content" / "Prefabs" / "Broken.exprefab");
        badPf << nlohmann::json({ { "wrongKey", 123 } }).dump();
    }
    auto errReport = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_FALSE(errReport.Valid);
    EXPECT_GE(errReport.Errors.size(), 2u);
}
