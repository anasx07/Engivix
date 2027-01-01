#include <gtest/gtest.h>
#include "Engivix/EditorSupport/AIProjectToolkit.h"
#include "Engivix/Core/VFS.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace Engivix;

namespace {
    struct TempSandboxDir {
        std::filesystem::path Root;

        explicit TempSandboxDir(const std::string& name) {
            Root = std::filesystem::temp_directory_path() / name;
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
            std::filesystem::create_directories(Root, ec);
        }

        ~TempSandboxDir() {
            std::error_code ec;
            std::filesystem::remove_all(Root, ec);
        }
    };
}

TEST(Phase4PackageAndMCPTests, CreateBlankProjectAuthorAlienRunnerValidatePlaytestAndPackage) {
    TempSandboxDir sandbox("engivix_phase4_alien_runner");

    CreateProjectRequest createReq;
    createReq.ParentDir = sandbox.Root.string();
    createReq.ProjectName = "AlienSubway";
    createReq.TemplateName = "Empty";
    auto created = AIProjectToolkit::CreateProject(createReq);
    ASSERT_TRUE(created.Success);
    ASSERT_TRUE(std::filesystem::exists(created.ProjectPath));

    std::filesystem::path projDir(created.ProjectDir);

    // Author a complete Alien Lane Runner strictly using Lua + .exlvl (Zero C++ edits)
    {
        std::ofstream sf(projDir / "Scripts" / "AlienRunner.lua");
        sf << R"(
local LANES = { -3.0, 0.0, 3.0 }
local lane = 2
local posX, posY, posZ = 0.0, 1.0, 0.0
local velY = 0.0
local grounded = true
local orbId = nil
local collected = 0

function OnCreate()
    SetMaterialColor(Entity.id, 0.2, 1.0, 0.45, 1.0, 0.1, 0.3)
    orbId = CreateEntity("EnergyOrb")
    SetPrimitiveMesh(orbId, "Sphere")
    SetMaterialColor(orbId, 0.1, 0.8, 1.0, 1.0, 0.5, 0.2)
    SetEntityPosition(orbId, 3.0, 1.2, -5.0)
    HUD.Message("AlienHUD", "Alien Runner Started", 2.0, 0.2, 1.0, 0.5)
end

function OnUpdate(dt)
    if Input.IsKeyJustPressed(KeyCode.D) and lane < 3 then
        lane = lane + 1
    elseif Input.IsKeyJustPressed(KeyCode.A) and lane > 1 then
        lane = lane - 1
    end

    if Input.IsKeyJustPressed(KeyCode.Space) and grounded then
        velY = 10.5
        grounded = false
        Audio.Play("EngineContent/Sounds/Jump.wav", 0.5, false)
    end

    local targetX = LANES[lane]
    local dx = targetX - posX
    local step = 15.0 * dt
    if math.abs(dx) <= step then posX = targetX
    elseif dx > 0 then posX = posX + step
    else posX = posX - step end

    velY = velY - 26.0 * dt
    posY = posY + velY * dt
    if posY <= 1.0 then
        posY = 1.0
        velY = 0.0
        grounded = true
    end

    posZ = posZ - 14.0 * dt
    SetPosition(posX, posY, posZ)

    if orbId then
        local ox, oy, oz = GetEntityPosition(orbId)
        if math.abs(ox - posX) < 1.5 and math.abs(oz - posZ) < 1.5 then
            collected = collected + 1
            DestroyEntity(orbId)
            orbId = nil
        end
    end

    UI.SetBinding("Alien.Energy", tostring(collected))
    HUD.Message("AlienScore", "Dist=" .. tostring(math.floor(-posZ)) .. " Energy=" .. tostring(collected), 0.2, 0.3, 1.0, 0.5)
end
)";
    }

    {
        std::ofstream lf(projDir / "Content" / "Levels" / "Default.exlvl");
        lf << nlohmann::json({
            { "type", "Level" },
            { "Version", 2 },
            { "entities", {
                { { "entity", 1 }, { "TagComponent", { { "Tag", "MainCamera" } } }, { "TransformComponent", { { "Translation", { 0, 4.0, 7.5 } }, { "Rotation", { -0.3, 0, 0 } } } }, { "CameraComponent", { { "Primary", true }, { "ProjectionType", 0 }, { "PerspFOV", 1.15 }, { "PerspNear", 0.1 }, { "PerspFar", 1000.0 }, { "AspectRatio", 1.7778 } } } },
                { { "entity", 2 }, { "TagComponent", { { "Tag", "AlienTrack" } } }, { "TransformComponent", { { "Translation", { 0, -0.5, -50 } }, { "Scale", { 12, 1, 140 } } } }, { "MeshRendererComponent", { { "MeshData", 0 } } }, { "BoxColliderComponent", { { "Size", { 1, 1, 1 } } } } },
                { { "entity", 3 }, { "TagComponent", { { "Tag", "AlienRunner" } } }, { "TransformComponent", { { "Translation", { 0, 1.0, 0 } }, { "Scale", { 0.8, 1.8, 0.8 } } } }, { "MeshRendererComponent", { { "MeshData", 0 } } }, { "NativeScriptComponent", { { "ScriptName", "Scripts/AlienRunner.lua" } } } },
                { { "entity", 4 }, { "TagComponent", { { "Tag", "Sun" } } }, { "TransformComponent", { { "Translation", { 0, 12, 0 } }, { "Rotation", { -0.6, 0.7, 0 } } } }, { "DirectionalLightComponent", { { "Intensity", 1.3 } } } }
            } }
        }).dump(2);
    }

    auto valReport = AIProjectToolkit::ValidateProject(created.ProjectPath);
    EXPECT_TRUE(valReport.Valid);
    EXPECT_TRUE(valReport.Errors.empty());

    HeadlessPlaytestRequest playReq;
    playReq.ProjectPath = created.ProjectPath;
    playReq.Frames = 45;
    playReq.Inputs = AIProjectToolkit::ParseInputSpec("Key:D:4-9;Key:Space:14-17");
    auto playReport = AIProjectToolkit::RunHeadlessPlaytest(playReq);
    EXPECT_TRUE(playReport.Success);
    EXPECT_TRUE(playReport.HasPrimaryCamera);
    EXPECT_TRUE(playReport.Errors.empty());
    EXPECT_FALSE(playReport.ScreenMessages.empty());

    bool foundAlien = false;
    for (const auto& e : playReport.Entities) {
        if (e.Tag == "AlienRunner") {
            foundAlien = true;
            EXPECT_LT(e.Position.z, -5.0f);
            EXPECT_GT(e.Position.x, 2.0f);
            EXPECT_FALSE(e.ScriptError);
        }
    }
    EXPECT_TRUE(foundAlien);

    PackageProjectRequest pkgReq;
    pkgReq.ProjectPath = created.ProjectPath;
    pkgReq.OutputDir = (sandbox.Root / "Dist_AlienSubway").string();
    auto pkgReport = AIProjectToolkit::PackageProject(pkgReq);
    ASSERT_TRUE(pkgReport.Success);
    EXPECT_TRUE(pkgReport.Errors.empty());
    EXPECT_GT(pkgReport.CopiedFiles, 10u);

    std::filesystem::path distDir(pkgReport.OutputDir);
    EXPECT_TRUE(std::filesystem::exists(distDir / "AlienSubway.exe"));
    EXPECT_TRUE(std::filesystem::exists(distDir / "AlienSubway.exproj"));
    EXPECT_TRUE(std::filesystem::exists(distDir / "game.exproj"));
    EXPECT_TRUE(std::filesystem::exists(distDir / "Scripts" / "AlienRunner.lua"));
    EXPECT_TRUE(std::filesystem::exists(distDir / "Content" / "Levels" / "Default.exlvl"));
    EXPECT_TRUE(std::filesystem::exists(distDir / "EngineContent" / "Sounds" / "Jump.wav"));

    // Verify modular project-level AI skills were generated on creation and NOT leaked into packaged output
    EXPECT_TRUE(std::filesystem::exists(projDir / "AGENTS.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-project-workflow" / "SKILL.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-lua-gameplay" / "SKILL.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-blueprint-graph" / "SKILL.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-material-shaders" / "SKILL.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-level-ecs" / "SKILL.md"));
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-ui-hud" / "SKILL.md"));
    EXPECT_FALSE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-cpp-gameplay" / "SKILL.md"));
    EXPECT_FALSE(std::filesystem::exists(distDir / ".agents"));

    // C++ projects also receive engivix-cpp-gameplay
    size_t cppInstalled = AIProjectToolkit::InstallProjectAISkills(projDir, "AlienSubway", "C++", true);
    EXPECT_EQ(cppInstalled, 7u);
    EXPECT_TRUE(std::filesystem::exists(projDir / ".agents" / "skills" / "engivix-cpp-gameplay" / "SKILL.md"));
}

TEST(Phase4PackageAndMCPTests, CreateBlankProjectAuthorCODFPSValidatePlaytestAndPackage) {
    TempSandboxDir sandbox("engivix_phase4_cod_fps");

    CreateProjectRequest createReq;
    createReq.ParentDir = sandbox.Root.string();
    createReq.ProjectName = "CODRange";
    createReq.TemplateName = "Empty";
    auto created = AIProjectToolkit::CreateProject(createReq);
    ASSERT_TRUE(created.Success);

    std::filesystem::path projDir(created.ProjectDir);
    {
        std::ofstream sf(projDir / "Scripts" / "CODSoldier.lua");
        sf << R"(
local ammo = 30
local hits = 0

function OnCreate()
    HUD.Message("FPSReady", "COD Range Ready", 2.0, 0.9, 0.9, 1.0)
end

function OnUpdate(dt)
    local px, py, pz = GetPosition()
    if Input.IsKeyPressed(KeyCode.W) then
        pz = pz - 7.0 * dt
        SetPosition(px, py, pz)
    end
    if Input.IsMouseButtonJustPressed(MouseButton.Left) and ammo > 0 then
        ammo = ammo - 1
        local fx, fy, fz = Camera.GetForward(Entity.id)
        local hit = Physics.RaycastIgnoring(px, py, pz, fx, fy, fz, 100.0, Entity.id)
        if hit and hit.hit then
            hits = hits + 1
            local m = CreateEntity("HitMarker_" .. tostring(hits))
            SetPrimitiveMesh(m, "Sphere")
            SetEntityPosition(m, hit.position.x, hit.position.y, hit.position.z)
            HUD.Message("HitConfirm", "TARGET HIT! Remaining=" .. tostring(ammo), 1.0, 0.2, 1.0, 0.4)
        end
    end
end
)";
    }

    {
        std::ofstream lf(projDir / "Content" / "Levels" / "Default.exlvl");
        lf << nlohmann::json({
            { "type", "Level" },
            { "Version", 2 },
            { "entities", {
                { { "entity", 1 }, { "TagComponent", { { "Tag", "PlayerShooter" } } }, { "TransformComponent", { { "Translation", { 0, 1.7, 6 } } } }, { "CameraComponent", { { "Primary", true }, { "ProjectionType", 0 }, { "PerspFOV", 1.2 }, { "PerspNear", 0.1 }, { "PerspFar", 1000.0 }, { "AspectRatio", 1.7778 } } }, { "NativeScriptComponent", { { "ScriptName", "Scripts/CODSoldier.lua" } } } },
                { { "entity", 2 }, { "TagComponent", { { "Tag", "Drone_1" } } }, { "TransformComponent", { { "Translation", { 0, 1.7, -6 } }, { "Scale", { 2.0, 2.5, 1.0 } } } }, { "MeshRendererComponent", { { "MeshData", 0 } } }, { "BoxColliderComponent", { { "Size", { 1, 1, 1 } } } } },
                { { "entity", 3 }, { "TagComponent", { { "Tag", "Floor" } } }, { "TransformComponent", { { "Translation", { 0, -0.5, 0 } }, { "Scale", { 30, 1, 30 } } } }, { "MeshRendererComponent", { { "MeshData", 0 } } }, { "BoxColliderComponent", { { "Size", { 1, 1, 1 } } } } },
                { { "entity", 4 }, { "TagComponent", { { "Tag", "Light" } } }, { "TransformComponent", { { "Translation", { 0, 12, 0 } }, { "Rotation", { -0.6, 0.6, 0 } } } }, { "DirectionalLightComponent", { { "Intensity", 1.2 } } } }
            } }
        }).dump(2);
    }

    auto valReport = AIProjectToolkit::ValidateProject(created.ProjectPath);
    EXPECT_TRUE(valReport.Valid);

    HeadlessPlaytestRequest playReq;
    playReq.ProjectPath = created.ProjectPath;
    playReq.Frames = 25;
    playReq.Inputs = AIProjectToolkit::ParseInputSpec("Key:W:0-15;MouseButton:Left:18-20");
    auto playReport = AIProjectToolkit::RunHeadlessPlaytest(playReq);
    EXPECT_TRUE(playReport.Success);
    EXPECT_TRUE(playReport.HasPrimaryCamera);
    EXPECT_GT(playReport.EntityCountEnd, playReport.EntityCountStart);

    bool foundShooter = false;
    bool foundHitMarker = false;
    for (const auto& e : playReport.Entities) {
        if (e.Tag == "PlayerShooter") {
            foundShooter = true;
            EXPECT_LT(e.Position.z, 5.0f);
            EXPECT_FALSE(e.ScriptError);
        }
        if (e.Tag == "HitMarker_1") {
            foundHitMarker = true;
        }
    }
    EXPECT_TRUE(foundShooter);
    EXPECT_TRUE(foundHitMarker);

    PackageProjectRequest pkgReq;
    pkgReq.ProjectPath = created.ProjectPath;
    pkgReq.OutputDir = (sandbox.Root / "Dist_CODRange").string();
    auto pkgReport = AIProjectToolkit::PackageProject(pkgReq);
    ASSERT_TRUE(pkgReport.Success);
    EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(pkgReport.OutputDir) / "CODRange.exe"));
    EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(pkgReport.OutputDir) / "Scripts" / "CODSoldier.lua"));
}

TEST(Phase4PackageAndMCPTests, ValidateResolvesShortStartupLevelAndPackagesShippingPak) {
    TempSandboxDir sandbox("engivix_phase4_shipping_pak");

    CreateProjectRequest createReq;
    createReq.ParentDir = sandbox.Root.string();
    createReq.ProjectName = "PakArcade";
    createReq.TemplateName = "Empty";
    auto created = AIProjectToolkit::CreateProject(createReq);
    ASSERT_TRUE(created.Success);

    std::filesystem::path projDir(created.ProjectDir);

    // Put a short filename in StartupLevel ("MainMenu.exlvl") while file lives in Content/Levels/MainMenu.exlvl
    {
        std::ofstream pf(created.ProjectPath);
        pf << nlohmann::json({
            { "Name", "PakArcade" },
            { "EngineVersion", "0.1.0" },
            { "Language", "Lua" },
            { "Mode", "3D" },
            { "StartupLevel", "MainMenu.exlvl" },
            { "BuildConfiguration", "Shipping" }
        }).dump(2);
    }
    {
        std::ofstream sf(projDir / "Scripts" / "MenuCtrl.lua");
        sf << "function OnCreate()\n    Log('MenuCtrl Ready')\nend\n";
    }
    {
        std::ofstream lf(projDir / "Content" / "Levels" / "MainMenu.exlvl");
        lf << nlohmann::json({
            { "type", "Level" },
            { "Version", 2 },
            { "entities", {
                { { "entity", 1 }, { "TagComponent", { { "Tag", "Cam" } } }, { "TransformComponent", { { "Translation", { 0, 2, 5 } } } }, { "CameraComponent", { { "Primary", true } } } },
                { { "entity", 2 }, { "TagComponent", { { "Tag", "Ctrl" } } }, { "TransformComponent", { { "Translation", { 0, 0, 0 } } } }, { "NativeScriptComponent", { { "ScriptName", "Scripts/MenuCtrl.lua" } } } }
            } }
        }).dump(2);
    }

    auto valReport = AIProjectToolkit::ValidateProject(created.ProjectPath);
    EXPECT_TRUE(valReport.Valid);
    EXPECT_TRUE(valReport.Errors.empty());

    // Packaging with default empty OutputDir uses build/Shipping when BuildConfiguration == "Shipping"
    PackageProjectRequest pkgReq;
    pkgReq.ProjectPath = created.ProjectPath;
    auto pkgReport = AIProjectToolkit::PackageProject(pkgReq);
    ASSERT_TRUE(pkgReport.Success);
    EXPECT_TRUE(pkgReport.Errors.empty());
    EXPECT_EQ(pkgReport.Configuration, "Shipping");

    std::filesystem::path shipDir(pkgReport.OutputDir);
    EXPECT_EQ(shipDir.filename().string(), "Shipping");
    EXPECT_TRUE(std::filesystem::exists(shipDir / "PakArcade.exe"));
    EXPECT_TRUE(std::filesystem::exists(shipDir / "Content.pak"));
    EXPECT_TRUE(std::filesystem::exists(shipDir / "Scripts.pak"));
    EXPECT_FALSE(std::filesystem::exists(shipDir / "Content"));
    EXPECT_FALSE(std::filesystem::exists(shipDir / "Scripts"));
    EXPECT_FALSE(std::filesystem::exists(shipDir / "EngineContent"));
    ASSERT_GE(pkgReport.PakArchives.size(), 2u);

    auto j = pkgReport.ToJson();
    EXPECT_EQ(j["configuration"].get<std::string>(), "Shipping");
    EXPECT_GE(j["pakArchives"].size(), 2u);

    // Mount generated Content.pak and Scripts.pak via VFS and confirm EPAK v2 assets load cleanly
    VFS::Init();
    VFS::SetActiveProjectRoot(shipDir.string());
    VFS::MountPak("TestShipContent", (shipDir / "Content.pak").string());
    VFS::MountPak("TestShipScripts", (shipDir / "Scripts.pak").string());
    EXPECT_TRUE(VFS::Exists("TestShipContent/Levels/MainMenu.exlvl"));
    EXPECT_TRUE(VFS::Exists("TestShipScripts/MenuCtrl.lua"));
    VFS::Unmount("TestShipContent");
    VFS::Unmount("TestShipScripts");
    VFS::SetActiveProjectRoot("");
}
