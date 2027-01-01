#include <gtest/gtest.h>
#include "Editor/ProjectTemplates.h"
#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace Engivix;

namespace {
    struct TempTemplateProject {
        std::filesystem::path Root;
        std::filesystem::path ExprojPath;

        explicit TempTemplateProject(const std::string& folderName, const std::string& templateName) {
            Root = std::filesystem::temp_directory_path() / folderName;
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
            std::filesystem::create_directories(Root / "Content" / "Levels");
            std::filesystem::create_directories(Root / "Scripts");
            ExprojPath = Root / (folderName + ".exproj");

            {
                std::ofstream pf(ExprojPath);
                pf << nlohmann::json({
                    { "Name", folderName },
                    { "EngineVersion", "0.1.0" },
                    { "Language", "Lua" },
                    { "Mode", "3D" },
                    { "StartupLevel", "Content/Levels/Default.exlvl" }
                }).dump(2);
            }

            ProjectTemplates::ApplyTemplate(templateName, Root.string());
        }

        ~TempTemplateProject() {
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
        }
    };
}

TEST(Phase3GenreTemplatesTests, DumpSchemaIncludesTemplatesAndBuiltInAssets) {
    nlohmann::json schema = AIProjectToolkit::DumpSchemaJson();
    ASSERT_TRUE(schema.contains("templates"));
    ASSERT_TRUE(schema["templates"].is_array());
    ASSERT_TRUE(schema.contains("builtInAssets"));

    bool hasEmpty = false;
    bool hasRunner = false;
    bool hasFPS = false;
    for (const auto& t : schema["templates"]) {
        std::string n = t.value("name", "");
        if (n == "Empty") hasEmpty = true;
        if (n == "Endless Runner") hasRunner = true;
        if (n == "First Person") hasFPS = true;
    }
    EXPECT_TRUE(hasEmpty);
    EXPECT_TRUE(hasRunner);
    EXPECT_TRUE(hasFPS);

    const auto& assets = schema["builtInAssets"];
    ASSERT_TRUE(assets.contains("primitives"));
    ASSERT_TRUE(assets.contains("sounds"));
    ASSERT_TRUE(assets.contains("materials"));

    const auto& sounds = assets["sounds"];
    EXPECT_TRUE(std::any_of(sounds.begin(), sounds.end(), [](const nlohmann::json& s) {
        return s.get<std::string>().find("Jump.wav") != std::string::npos;
    }));
    EXPECT_FALSE(assets["materials"].empty());
}

TEST(Phase3GenreTemplatesTests, ProjectTemplatesManifestListsEndlessRunnerAndFirstPerson) {
    ProjectTemplates::Reload();
    const auto& templates = ProjectTemplates::GetAll();

    bool foundRunner = false;
    bool foundFPS = false;
    bool foundEmpty = false;
    for (const auto& tpl : templates) {
        if (tpl.Name == "Endless Runner") foundRunner = true;
        if (tpl.Name == "First Person") foundFPS = true;
        if (tpl.Name == "Empty") foundEmpty = true;
    }
    EXPECT_TRUE(foundEmpty);
    EXPECT_TRUE(foundRunner);
    EXPECT_TRUE(foundFPS);
}

TEST(Phase3GenreTemplatesTests, EmptyTemplateValidatesAndPlaytestsCleanly) {
    TempTemplateProject proj("engivix_phase3_empty", "Empty");

    auto report = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_TRUE(report.Valid);
    EXPECT_TRUE(report.Errors.empty());

    HeadlessPlaytestRequest req;
    req.ProjectPath = proj.ExprojPath.string();
    req.Frames = 10;
    auto sim = AIProjectToolkit::RunHeadlessPlaytest(req);
    EXPECT_TRUE(sim.Success);
    EXPECT_TRUE(sim.HasPrimaryCamera);
    EXPECT_TRUE(sim.Errors.empty());
}

TEST(Phase3GenreTemplatesTests, EndlessRunnerTemplateValidatesAndRunsGameplayLoop) {
    TempTemplateProject proj("engivix_phase3_runner", "Endless Runner");

    auto report = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_TRUE(report.Valid);
    EXPECT_TRUE(report.Errors.empty());

    HeadlessPlaytestRequest req;
    req.ProjectPath = proj.ExprojPath.string();
    req.Frames = 45;
    req.Inputs = AIProjectToolkit::ParseInputSpec("Key:D:5-10;Key:Space:15-18");

    auto sim = AIProjectToolkit::RunHeadlessPlaytest(req);
    EXPECT_TRUE(sim.Success);
    EXPECT_TRUE(sim.HasPrimaryCamera);
    EXPECT_TRUE(sim.Errors.empty());
    EXPECT_GT(sim.EntityCountEnd, sim.EntityCountStart);
    EXPECT_FALSE(sim.ScreenMessages.empty());

    bool foundRunner = false;
    for (const auto& e : sim.Entities) {
        if (e.Tag == "RunnerPlayer") {
            foundRunner = true;
            EXPECT_LT(e.Position.z, -3.0f);
            EXPECT_GT(e.Position.x, 1.5f);
            EXPECT_FALSE(e.ScriptError);
        }
    }
    EXPECT_TRUE(foundRunner);
}

TEST(Phase3GenreTemplatesTests, FirstPersonTemplateValidatesAndFiresHitscanWeapon) {
    TempTemplateProject proj("engivix_phase3_fps", "First Person");

    auto report = AIProjectToolkit::ValidateProject(proj.ExprojPath.string());
    EXPECT_TRUE(report.Valid);
    EXPECT_TRUE(report.Errors.empty());

    HeadlessPlaytestRequest req;
    req.ProjectPath = proj.ExprojPath.string();
    req.Frames = 30;
    req.Inputs = AIProjectToolkit::ParseInputSpec("Key:W:0-24;MouseMove:30,0:4-7;MouseButton:Left:25-27");

    auto sim = AIProjectToolkit::RunHeadlessPlaytest(req);
    EXPECT_TRUE(sim.Success);
    EXPECT_TRUE(sim.HasPrimaryCamera);
    EXPECT_TRUE(sim.Errors.empty());
    EXPECT_FALSE(sim.ScreenMessages.empty());

    bool foundPlayer = false;
    bool foundTracer = false;
    for (const auto& e : sim.Entities) {
        if (e.Tag == "FPSPlayer") {
            foundPlayer = true;
            EXPECT_LT(e.Position.z, 5.0f);
            EXPECT_FALSE(e.ScriptError);
        }
        if (e.Tag == "ShotTracer") {
            foundTracer = true;
        }
    }
    EXPECT_TRUE(foundPlayer);
    EXPECT_TRUE(foundTracer);
}
