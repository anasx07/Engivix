#include <gtest/gtest.h>
#include "Engivix/Core/ScalabilityManager.h"
#include "Engivix/Core/RenderPipeline.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/PostProcess.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include <filesystem>

using namespace Engivix;

TEST(ScalabilityTests, ScalabilityDefaultsAndProgression) {
    auto& sm = ScalabilityManager::Get();
    sm.SetDefaults();

    EXPECT_EQ(sm.GetActivePlatform(), "PC");
    EXPECT_EQ(sm.GetQualityLevel(), EQualityLevel::Epic);

    // PC Profile checks
    const auto& low = sm.GetSettings("PC", EQualityLevel::Low);
    const auto& med = sm.GetSettings("PC", EQualityLevel::Medium);
    const auto& high = sm.GetSettings("PC", EQualityLevel::High);
    const auto& epic = sm.GetSettings("PC", EQualityLevel::Epic);
    const auto& cine = sm.GetSettings("PC", EQualityLevel::Cinematic);

    // Shadow Map Resolution increases with quality
    EXPECT_LE(low.ShadowMapResolution, med.ShadowMapResolution);
    EXPECT_LE(med.ShadowMapResolution, high.ShadowMapResolution);
    EXPECT_LE(high.ShadowMapResolution, epic.ShadowMapResolution);
    EXPECT_LE(epic.ShadowMapResolution, cine.ShadowMapResolution);

    // Cascade Count increases with quality
    EXPECT_EQ(low.CascadeCount, 1);
    EXPECT_GE(med.CascadeCount, 2);
    EXPECT_GE(high.CascadeCount, 3);
    EXPECT_EQ(cine.CascadeCount, 4);

    // LOD Bias decreases with quality (lower bias = keeps high poly meshes farther)
    EXPECT_GT(low.LODBias, high.LODBias);
    EXPECT_GT(high.LODBias, cine.LODBias);

    // SSR Steps increase with quality
    EXPECT_LT(low.SSRSteps, med.SSRSteps);
    EXPECT_LT(med.SSRSteps, high.SSRSteps);
    EXPECT_LT(high.SSRSteps, cine.SSRSteps);
}

TEST(ScalabilityTests, ScalabilityConfigLoadSaveRoundTrip) {
    auto& sm = ScalabilityManager::Get();
    sm.SetDefaults();

    std::string testPath = "Saved/TestScalabilityConfig.json";
    if (std::filesystem::exists(testPath)) {
        std::filesystem::remove(testPath);
    }

    // Modify a setting
    ScalabilityQualitySettings custom = sm.GetSettings("PC", EQualityLevel::High);
    custom.ShadowMapResolution = 1024;
    custom.SSRSteps = 44;
    custom.LODBias = 0.95f;
    sm.SetSettings("PC", EQualityLevel::High, custom);

    // Save to test path
    EXPECT_TRUE(sm.SaveConfig(testPath));
    EXPECT_TRUE(std::filesystem::exists(testPath));

    // Reset and reload
    sm.SetDefaults();
    EXPECT_NE(sm.GetSettings("PC", EQualityLevel::High).SSRSteps, 44);

    EXPECT_TRUE(sm.LoadConfig(testPath));
    const auto& loaded = sm.GetSettings("PC", EQualityLevel::High);
    EXPECT_EQ(loaded.ShadowMapResolution, 1024u);
    EXPECT_EQ(loaded.SSRSteps, 44);
    EXPECT_FLOAT_EQ(loaded.LODBias, 0.95f);

    // Clean up
    std::filesystem::remove(testPath);
}

TEST(ScalabilityTests, ApplyQualityLevelToPipelineAndScene) {
    auto& sm = ScalabilityManager::Get();
    sm.SetDefaults();
    sm.SetActivePlatform("PC");

    RenderPipeline pipeline;
    auto scene = std::make_shared<Scene>();
    auto ppEntity = scene->CreateEntity("PostProcessVolume");
    auto& ppComp = ppEntity.AddComponent<PostProcessVolumeComponent>();
    ppComp.Enabled = true;
    ppComp.Unbound = true;
    ppComp.OverrideSSR = true;
    ppComp.SSRSteps = 60;
    ppComp.BloomEnabled = true;
    ppComp.SSAOEnabled = true;

    // Apply Low Quality
    sm.ApplyQualityLevel(EQualityLevel::Low, pipeline, scene.get());
    EXPECT_EQ(pipeline.GetShadowMapResolution(), 512u);
    EXPECT_EQ(pipeline.GetCascadeCount(), 1);
    EXPECT_FLOAT_EQ(pipeline.GetLODBias(), 1.6f);
    EXPECT_FLOAT_EQ(Renderer3D::GetLODBias(), 1.6f);
    EXPECT_FALSE(ppComp.BloomEnabled);
    EXPECT_FALSE(ppComp.SSAOEnabled);
    EXPECT_FALSE(ppComp.SSREnabled);

    // Apply Cinematic Quality
    sm.ApplyQualityLevel(EQualityLevel::Cinematic, pipeline, scene.get());
    EXPECT_EQ(pipeline.GetShadowMapResolution(), 4096u);
    EXPECT_EQ(pipeline.GetCascadeCount(), 4);
    EXPECT_FLOAT_EQ(pipeline.GetLODBias(), 0.5f);
    EXPECT_FLOAT_EQ(Renderer3D::GetLODBias(), 0.5f);
    EXPECT_LE(ppComp.SSRSteps, 64);
}

TEST(ScalabilityTests, PlatformProfilesSwitching) {
    auto& sm = ScalabilityManager::Get();
    sm.SetDefaults();

    // Switch to SteamDeck
    sm.SetActivePlatform("SteamDeck");
    EXPECT_EQ(sm.GetActivePlatform(), "SteamDeck");
    const auto& deckHigh = sm.GetSettings("SteamDeck", EQualityLevel::High);
    EXPECT_EQ(deckHigh.ShadowMapResolution, 1024u);
    EXPECT_EQ(deckHigh.CascadeCount, 2);

    // Switch to Console
    sm.SetActivePlatform("Console");
    EXPECT_EQ(sm.GetActivePlatform(), "Console");
    const auto& consoleHigh = sm.GetSettings("Console", EQualityLevel::High);
    EXPECT_EQ(consoleHigh.ShadowMapResolution, 2048u);
    EXPECT_EQ(consoleHigh.CascadeCount, 3);
}

TEST(ScalabilityTests, ApplyQualityLevelWithoutPostProcessVolume) {
    auto& sm = ScalabilityManager::Get();
    sm.SetDefaults();
    sm.SetActivePlatform("PC");

    RenderPipeline pipeline;
    auto pp = pipeline.GetPostProcess();
    ASSERT_NE(pp, nullptr);

    // 1. Test with nullptr scene (e.g. no scene active)
    sm.ApplyQualityLevel(EQualityLevel::Low, pipeline, nullptr);
    EXPECT_FALSE(pp->IsBloomEnabled());
    EXPECT_FALSE(pp->IsSSAOEnabled());
    EXPECT_FALSE(pp->IsSSREnabled());
    EXPECT_FALSE(pp->IsSSGIEnabled());
    EXPECT_FALSE(pp->IsTAAEnabled());
    EXPECT_EQ(pp->GetSSRSteps(), 12);

    // Switch to Cinematic
    sm.ApplyQualityLevel(EQualityLevel::Cinematic, pipeline, nullptr);
    EXPECT_TRUE(pp->IsBloomEnabled());
    EXPECT_TRUE(pp->IsSSAOEnabled());
    EXPECT_TRUE(pp->IsSSREnabled());
    EXPECT_TRUE(pp->IsSSGIEnabled());
    EXPECT_TRUE(pp->IsTAAEnabled());
    EXPECT_EQ(pp->GetSSRSteps(), 64);
    EXPECT_EQ(pp->GetSSGIRays(), 16);
    EXPECT_EQ(pp->GetSSGISteps(), 16);

    // 2. Test with empty scene (scene exists but has zero PostProcessVolumeComponents)
    auto emptyScene = std::make_shared<Scene>();
    sm.ApplyQualityLevel(EQualityLevel::Low, pipeline, emptyScene.get());
    EXPECT_FALSE(pp->IsBloomEnabled());
    EXPECT_FALSE(pp->IsSSAOEnabled());
    EXPECT_FALSE(pp->IsSSREnabled());
    EXPECT_FALSE(pp->IsSSGIEnabled());
    EXPECT_FALSE(pp->IsTAAEnabled());
    EXPECT_EQ(pp->GetSSRSteps(), 12);

    // Switch to High
    sm.ApplyQualityLevel(EQualityLevel::High, pipeline, emptyScene.get());
    EXPECT_TRUE(pp->IsBloomEnabled());
    EXPECT_TRUE(pp->IsSSAOEnabled());
    EXPECT_TRUE(pp->IsSSREnabled());
    EXPECT_TRUE(pp->IsSSGIEnabled());
    EXPECT_TRUE(pp->IsTAAEnabled());
    EXPECT_EQ(pp->GetSSRSteps(), 32);
    EXPECT_EQ(pp->GetSSGIRays(), 4);
    EXPECT_EQ(pp->GetSSGISteps(), 8);
}

TEST(ScalabilityTests, EditorLayoutSaveLoadJsonRoundTrip) {
    std::string testSavedDir = "Saved";
    std::string testLayoutPath = "Saved/EditorLayout.json";
    std::filesystem::create_directories(testSavedDir);

    nlohmann::json saveJ;
    saveJ["last_project"] = "D:/TestGame/MyProject.exproj";
    saveJ["dock_layout"] = {
        {"type", "split"},
        {"orientation", "horizontal"},
        {"ratio", 0.75f}
    };
    saveJ["major_dock_layout"] = {
        {"tabs", {"LevelEditor", "SceneDoctor", "UIEditorTab", "MaterialEditorTab_assets/mats/Test.mat"}}
    };
    saveJ["camera"] = {
        {"focal_x", 1.0f},
        {"focal_y", 2.0f},
        {"focal_z", 3.0f},
        {"distance", 10.0f},
        {"pitch", 0.25f},
        {"yaw", 1.5f}
    };
    saveJ["ui_active_file"] = "assets/ui/HUD.exui";

    // Write to disk
    {
        std::ofstream out(testLayoutPath);
        ASSERT_TRUE(out.is_open());
        out << saveJ.dump(4);
    }

    // Verify reading from disk
    ASSERT_TRUE(std::filesystem::exists(testLayoutPath));
    std::ifstream in(testLayoutPath);
    ASSERT_TRUE(in.is_open());
    nlohmann::json loadJ = nlohmann::json::parse(in);

    EXPECT_EQ(loadJ["last_project"].get<std::string>(), "D:/TestGame/MyProject.exproj");
    EXPECT_EQ(loadJ["ui_active_file"].get<std::string>(), "assets/ui/HUD.exui");
    EXPECT_TRUE(loadJ.contains("dock_layout"));
    EXPECT_TRUE(loadJ.contains("major_dock_layout"));
    EXPECT_TRUE(loadJ.contains("camera"));
    EXPECT_FLOAT_EQ(loadJ["camera"]["focal_x"].get<float>(), 1.0f);
    EXPECT_FLOAT_EQ(loadJ["camera"]["focal_y"].get<float>(), 2.0f);
    EXPECT_FLOAT_EQ(loadJ["camera"]["focal_z"].get<float>(), 3.0f);
    EXPECT_FLOAT_EQ(loadJ["camera"]["distance"].get<float>(), 10.0f);

    auto majorTabs = loadJ["major_dock_layout"]["tabs"].get<std::vector<std::string>>();
    ASSERT_EQ(majorTabs.size(), 4);
    EXPECT_EQ(majorTabs[0], "LevelEditor");
    EXPECT_EQ(majorTabs[1], "SceneDoctor");
    EXPECT_EQ(majorTabs[2], "UIEditorTab");
    EXPECT_EQ(majorTabs[3], "MaterialEditorTab_assets/mats/Test.mat");
}
