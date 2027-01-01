#include <gtest/gtest.h>
#include "Engivix/EditorSupport/SmartBuildStripper.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Archive.h"
#include "Engivix/Core/AssetRegistry.h"
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

using namespace Engivix;

class SmartBuildStripperTest : public ::testing::Test {
protected:
    std::filesystem::path m_TestDir;

    void SetUp() override {
        m_TestDir = std::filesystem::temp_directory_path() / ("Engivix_StripperTest_" + std::to_string(rand()));
        std::filesystem::create_directories(m_TestDir / "Content" / "Maps");
        std::filesystem::create_directories(m_TestDir / "Content" / "Materials");
        std::filesystem::create_directories(m_TestDir / "Content" / "Textures");
        std::filesystem::create_directories(m_TestDir / "Content" / "Meshes");
        std::filesystem::create_directories(m_TestDir / "Content" / "Scripts");
        std::filesystem::create_directories(m_TestDir / "Content" / "Orphans");
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(m_TestDir, ec);
    }

    void CreateDummyFile(const std::filesystem::path& path, const std::string& content = "dummy") {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream f(path, std::ios::binary);
        f << content;
    }
};

TEST_F(SmartBuildStripperTest, ExtractReferencesFromMaterial) {
    auto matPath = m_TestDir / "Content" / "Materials" / "TestMat.exmat";
    nlohmann::json j;
    j["Name"] = "TestMat";
    j["Parameters"] = {
        {"AlbedoMap", {{"type", "Texture"}, {"value", "Textures/Wood_Albedo.png"}}},
        {"NormalMap", {{"type", "Texture"}, {"value", "Textures/Wood_Normal.png"}}}
    };
    CreateDummyFile(matPath, j.dump());

    std::unordered_set<std::string> paths;
    std::unordered_set<uint64_t> handles;
    SmartBuildStripper::ExtractReferencesFromMaterial(matPath, paths, handles);

    EXPECT_EQ(paths.count("Textures/Wood_Albedo.png"), 1);
    EXPECT_EQ(paths.count("Textures/Wood_Normal.png"), 1);
}

TEST_F(SmartBuildStripperTest, ExtractReferencesFromLevel) {
    auto lvlPath = m_TestDir / "Content" / "Maps" / "TestLevel.exlvl";
    nlohmann::json j;
    j["type"] = "Level";
    j["entities"] = nlohmann::json::array();
    
    nlohmann::json entity1;
    entity1["MeshRendererComponent"] = {
        {"MeshPath", "Meshes/Crate.obj"},
        {"MaterialPath", "Materials/CrateMat.exmat"}
    };
    j["entities"].push_back(entity1);

    CreateDummyFile(lvlPath, j.dump());

    std::unordered_set<std::string> paths;
    std::unordered_set<uint64_t> handles;
    SmartBuildStripper::ExtractReferencesFromLevel(lvlPath, paths, handles);

    EXPECT_EQ(paths.count("Meshes/Crate.obj"), 1);
    EXPECT_EQ(paths.count("Materials/CrateMat.exmat"), 1);
}

TEST_F(SmartBuildStripperTest, DependencyAnalysisAndAutoPrune) {
    // 1. Startup Level referencing Material and Mesh
    auto startupLevel = m_TestDir / "Content" / "Maps" / "MainLevel.exlvl";
    nlohmann::json lvlJson;
    lvlJson["entities"] = nlohmann::json::array({
        {
            {"MeshRendererComponent", {
                {"MeshPath", "Meshes/PlayerMesh.glb"},
                {"MaterialPath", "Materials/PlayerMat.exmat"}
            }}
        }
    });
    CreateDummyFile(startupLevel, lvlJson.dump());

    // 2. Referenced Material referencing a Texture
    auto matFile = m_TestDir / "Content" / "Materials" / "PlayerMat.exmat";
    nlohmann::json matJson;
    matJson["Parameters"] = {
        {"AlbedoMap", {{"type", "Texture"}, {"value", "Textures/Player_Albedo.png"}}}
    };
    CreateDummyFile(matFile, matJson.dump());

    // 3. Referenced Mesh and Texture dummy files
    CreateDummyFile(m_TestDir / "Content" / "Meshes" / "PlayerMesh.glb", "glb_data_here");
    CreateDummyFile(m_TestDir / "Content" / "Textures" / "Player_Albedo.png", "png_data_here");

    // 4. Gameplay Lua script (always retained)
    CreateDummyFile(m_TestDir / "Content" / "Scripts" / "GameMode.lua", "-- game mode logic");

    // 5. Orphan assets (should be pruned!)
    CreateDummyFile(m_TestDir / "Content" / "Orphans" / "HeavyTestAsset.fbx", "large_unused_asset_data");
    CreateDummyFile(m_TestDir / "Content" / "Orphans" / "OldTexture.png", "unused_texture_data");
    CreateDummyFile(m_TestDir / "Content" / "Maps" / "UnusedOldMap.exlvl", "{}");

    // Total assets in Content = 8
    // Retained = MainLevel.exlvl, PlayerMat.exmat, PlayerMesh.glb, Player_Albedo.png, GameMode.lua (5)
    // Pruned = HeavyTestAsset.fbx, OldTexture.png, UnusedOldMap.exlvl (3)

    auto stats = SmartBuildStripper::AnalyzeDependencies(m_TestDir, "Maps/MainLevel.exlvl");

    EXPECT_EQ(stats.TotalAssets, 8);
    EXPECT_EQ(stats.RetainedAssets, 5);
    EXPECT_EQ(stats.PrunedAssets, 3);

    // Now test StripAndStageContent
    auto targetStagedDir = m_TestDir / "Staged" / "Content";
    auto stageStats = SmartBuildStripper::StripAndStageContent(
        m_TestDir,
        targetStagedDir,
        "Maps/MainLevel.exlvl"
    );

    EXPECT_EQ(stageStats.RetainedAssets, 5);
    EXPECT_EQ(stageStats.PrunedAssets, 3);

    // Verify reachable files exist in staged directory
    EXPECT_TRUE(std::filesystem::exists(targetStagedDir / "Maps" / "MainLevel.exlvl"));
    EXPECT_TRUE(std::filesystem::exists(targetStagedDir / "Materials" / "PlayerMat.exmat"));
    EXPECT_TRUE(std::filesystem::exists(targetStagedDir / "Meshes" / "PlayerMesh.glb"));
    EXPECT_TRUE(std::filesystem::exists(targetStagedDir / "Textures" / "Player_Albedo.png"));
    EXPECT_TRUE(std::filesystem::exists(targetStagedDir / "Scripts" / "GameMode.lua"));

    // Verify orphan files were PRUNED from staged directory
    EXPECT_FALSE(std::filesystem::exists(targetStagedDir / "Orphans" / "HeavyTestAsset.fbx"));
    EXPECT_FALSE(std::filesystem::exists(targetStagedDir / "Orphans" / "OldTexture.png"));
    EXPECT_FALSE(std::filesystem::exists(targetStagedDir / "Maps" / "UnusedOldMap.exlvl"));

    // Verify BuildManifest.json was written
    auto manifestPath = m_TestDir / "Staged" / "BuildManifest.json";
    EXPECT_TRUE(std::filesystem::exists(manifestPath));

    std::ifstream mFile(manifestPath);
    ASSERT_TRUE(mFile.is_open());
    nlohmann::json mJson;
    mFile >> mJson;
    EXPECT_EQ(mJson["RetainedAssets"].get<int>(), 5);
    EXPECT_EQ(mJson["PrunedAssets"].get<int>(), 3);
}

TEST_F(SmartBuildStripperTest, EngineContentStrippingPrunesAIModelsAndUnusedAssets) {
    // Project references only Mannequin.glb and a Lua script references Gold.exmat
    auto lvlPath = m_TestDir / "Content" / "Maps" / "MainLevel.exlvl";
    nlohmann::json lvlJson;
    lvlJson["entities"] = nlohmann::json::array({
        {
            {"SkeletalMeshComponent", {
                {"MeshPath", "EngineContent/models/Characters/Mannequin/EngivixMannequin.glb"}
            }}
        }
    });
    CreateDummyFile(lvlPath, lvlJson.dump());
    CreateDummyFile(m_TestDir / "Scripts" / "Player.lua", R"(AssetManager.Import("EngineContent/materials/Gold.exmat"))");

    // Populate a mock EngineContent directory
    std::filesystem::path mockEngineContent = m_TestDir / "EngineContent";
    // Mandatory runtime assets
    CreateDummyFile(mockEngineContent / "Shaders" / "NVRHI" / "StandardPBR.hlsl", "hlsl");
    CreateDummyFile(mockEngineContent / "Sounds" / "Jump.wav", "wav");
    CreateDummyFile(mockEngineContent / "Textures" / "DefaultGrid.png", "grid");
    CreateDummyFile(mockEngineContent / "textures" / "defaultgrid.png.meta", "meta");
    CreateDummyFile(mockEngineContent / "materials" / "Default.exmat", "{}");
    CreateDummyFile(mockEngineContent / "models" / "Cube.glb", "cube");
    CreateDummyFile(mockEngineContent / "models" / "cube.glb.meta", "meta");
    CreateDummyFile(mockEngineContent / "UI" / "PlayerHUD.exui", "{}");

    // Referenced optional EngineContent assets
    CreateDummyFile(mockEngineContent / "models" / "Characters" / "Mannequin" / "EngivixMannequin.glb", "glb");
    CreateDummyFile(mockEngineContent / "models" / "Characters" / "Mannequin" / "EngivixMannequin.glb.meta", "meta");
    CreateDummyFile(mockEngineContent / "materials" / "Gold.exmat", "{}");

    // Unreferenced & Editor-only assets that MUST be pruned
    CreateDummyFile(mockEngineContent / "models" / "AI" / "Kimodo" / "Kimodo-G1-RP-v1.safetensors", "1gb_weights");
    CreateDummyFile(mockEngineContent / "Scripts" / "Kimodo" / "kimodo_bridge.py", "py");
    CreateDummyFile(mockEngineContent / "Templates" / "Empty" / "template.json", "{}");
    CreateDummyFile(mockEngineContent / "models" / "Camera.glb", "cam_gizmo");
    CreateDummyFile(mockEngineContent / "models" / "camera.glb.meta", "cam_meta");
    CreateDummyFile(mockEngineContent / "models" / "Characters" / "Mannequin" / "EngivixMannequin_Hero.png", "hero");
    CreateDummyFile(mockEngineContent / "materials" / "UnusedPreset.exmat", "{}");

    // Pre-populate stale AI weight file inside target Staged EngineContent to verify cleanup
    std::filesystem::path stagedEngineContent = m_TestDir / "Staged" / "EngineContent";
    CreateDummyFile(stagedEngineContent / "models" / "AI" / "Kimodo" / "Kimodo-G1-RP-v1.safetensors", "old_stale");

    auto stats = SmartBuildStripper::StripAndStageEngineContent(
        m_TestDir,
        mockEngineContent,
        stagedEngineContent,
        "Maps/MainLevel.exlvl"
    );

    EXPECT_EQ(stats.TotalAssets, 18);
    EXPECT_EQ(stats.RetainedAssets, 11);
    EXPECT_EQ(stats.PrunedAssets, 7);

    // Retained core + referenced assets
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "Shaders" / "NVRHI" / "StandardPBR.hlsl"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "Sounds" / "Jump.wav"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "Textures" / "DefaultGrid.png"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "materials" / "Default.exmat"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "models" / "Cube.glb"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "models" / "cube.glb.meta"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "UI" / "PlayerHUD.exui"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "models" / "Characters" / "Mannequin" / "EngivixMannequin.glb"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "models" / "Characters" / "Mannequin" / "EngivixMannequin.glb.meta"));
    EXPECT_TRUE(std::filesystem::exists(stagedEngineContent / "materials" / "Gold.exmat"));

    // Pruned editor/unused assets (including stale file removal)
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "models" / "AI" / "Kimodo" / "Kimodo-G1-RP-v1.safetensors"));
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "Scripts" / "Kimodo" / "kimodo_bridge.py"));
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "Templates" / "Empty" / "template.json"));
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "models" / "Camera.glb"));
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "models" / "camera.glb.meta"));
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "models" / "Characters" / "Mannequin" / "EngivixMannequin_Hero.png"));
    EXPECT_FALSE(std::filesystem::exists(stagedEngineContent / "materials" / "UnusedPreset.exmat"));

    EXPECT_TRUE(std::filesystem::exists(m_TestDir / "Staged" / "EngineBuildManifest.json"));
}

TEST_F(SmartBuildStripperTest, EpakV2ZlibCompressionObfuscationAndVfsLoading) {
    // Prepare sample Content/ and Scripts/ files
    std::filesystem::path srcContent = m_TestDir / "PakSrc" / "Content";
    std::filesystem::path srcScripts = m_TestDir / "PakSrc" / "Scripts";

    nlohmann::json levelJson = {
        {"Version", 2},
        {"entities", {
            {{"TagComponent", {{"Tag", "SecretHeroEntity"}}}}
        }}
    };
    std::string levelText = levelJson.dump(4);
    // Repeat harmless metadata comments/padding so zlib compression ratio is unmistakable
    nlohmann::json paddedMat = {
        {"Version", 1},
        {"SecretMaterialTag", "CONFIDENTIAL_SHIPPING_SHADER_GRAPH"},
        {"Parameters", {
            {"Metallic", {{"type", "Scalar"}, {"value", 0.75f}}},
            {"ColorTint", {{"type", "Vector3"}, {"value", {0.2f, 0.4f, 0.9f}}}}
        }}
    };
    std::string luaSource;
    for (int i = 0; i < 40; ++i) {
        luaSource += "local secret_game_state_" + std::to_string(i) + " = 'CONFIDENTIAL_LUA_LOGIC'\n";
    }

    CreateDummyFile(srcContent / "Levels" / "MainMenu.exlvl", levelText);
    CreateDummyFile(srcContent / "Materials" / "M_Test.exmat", paddedMat.dump(4));
    CreateDummyFile(srcContent / "Textures" / "Sprite.png.meta", R"({"Handle": 9876543210, "Name": "Sprite", "Type": "Texture2D"})");
    CreateDummyFile(srcScripts / "HeroController.lua", luaSource);

    std::filesystem::path contentPak = m_TestDir / "ShippingOut" / "Content.pak";
    std::filesystem::path scriptsPak = m_TestDir / "ShippingOut" / "Scripts.pak";

    ASSERT_TRUE(VFS::BuildPak(srcContent.string(), contentPak.string(), true, true));
    ASSERT_TRUE(VFS::BuildPak(srcScripts.string(), scriptsPak.string(), true, true));

    // Delete loose source files so only .pak archives remain
    std::filesystem::remove_all(m_TestDir / "PakSrc");

    // 1. Verify raw .pak bytes do NOT expose plaintext asset paths, Lua code, or JSON secrets
    {
        std::ifstream pakIn(scriptsPak, std::ios::binary);
        ASSERT_TRUE(pakIn.is_open());
        std::string rawPakBytes((std::istreambuf_iterator<char>(pakIn)), std::istreambuf_iterator<char>());
        EXPECT_EQ(rawPakBytes.find("CONFIDENTIAL_LUA_LOGIC"), std::string::npos);
        EXPECT_EQ(rawPakBytes.find("HeroController.lua"), std::string::npos);
        // Compressed + obfuscated scripts pak must be significantly smaller than raw Lua text
        EXPECT_LT(rawPakBytes.size(), luaSource.size() / 2);
    }

    // 2. Mount Shipping archives and verify VFS + Loaders (case-insensitive + project root stripping)
    VFS::SetActiveProjectRoot((m_TestDir / "ShippingOut").string());
    VFS::MountPak("PackTestContent", contentPak.string());
    VFS::MountPak("PackTestScripts", scriptsPak.string());

    EXPECT_TRUE(VFS::IsPakMounted("PackTestContent"));
    EXPECT_TRUE(VFS::Exists("packtestcontent/levels/mainmenu.exlvl"));
    EXPECT_TRUE(VFS::Exists("PackTestContent/Levels/MainMenu.exlvl"));
    EXPECT_TRUE(VFS::Exists("PackTestScripts/HeroController.lua"));

    auto readLua = VFS::ReadFile("PackTestScripts/HeroController.lua");
    std::string readLuaStr(readLua.begin(), readLua.end());
    EXPECT_EQ(readLuaStr, luaSource);

    // 3. Verify Scene/Archive & AssetRegistry metadata read seamlessly from compressed+obfuscated EPAK v2
    auto ar = Archive::OpenRead("PackTestContent/Levels/MainMenu.exlvl");
    ASSERT_NE(ar, nullptr);
    EXPECT_TRUE(ar->IsValid());
    EXPECT_EQ(ar->Raw()["entities"][0]["TagComponent"]["Tag"].get<std::string>(), "SecretHeroEntity");

    AssetMetadata meta;
    EXPECT_TRUE(AssetRegistry::ReadMetadataFromFile("PackTestContent/Textures/Sprite.png", meta));
    EXPECT_EQ((uint64_t)meta.Handle, 9876543210ULL);

    auto listed = VFS::ListFiles("PackTestContent", ".exlvl");
    ASSERT_EQ(listed.size(), 1u);
    EXPECT_EQ(listed[0], "PackTestContent/Levels/MainMenu.exlvl");

    VFS::Unmount("PackTestContent");
    VFS::Unmount("PackTestScripts");
    VFS::SetActiveProjectRoot("");
}

TEST_F(SmartBuildStripperTest, VfsToVirtualPathNormalizesMountedAndStalePaths) {
    std::filesystem::path contentDir = m_TestDir / "VfsNormProj" / "Content";
    std::filesystem::create_directories(contentDir / "Textures");
    VFS::SetActiveProjectRoot((m_TestDir / "VfsNormProj").string());
    VFS::Mount("Content", contentDir.string());

    std::string absTex = (contentDir / "Textures" / "Bark.dds").string();
    EXPECT_EQ(VFS::ToVirtualPath(absTex), "content/textures/bark.dds");

    // Stale cross-config debug path should rebase cleanly to virtual path
    EXPECT_EQ(
        VFS::ToVirtualPath("D:/dev/games/cpp/engivix/build/bin/debug/enginecontent/models/torus.glb"),
        "enginecontent/models/torus.glb"
    );

    VFS::Unmount("Content");
    VFS::SetActiveProjectRoot("");
}

TEST_F(SmartBuildStripperTest, RetainsCookedDDSAndReportsMissingMaterialHandles) {
    std::filesystem::path contentDir = m_TestDir / "Content";
    CreateDummyFile(contentDir / "Levels" / "Main.exlvl",
        R"({"entities":[{"MeshRendererComponent":{"MaterialPath":"Materials/Tree.exmat"}}]})");
    CreateDummyFile(contentDir / "Materials" / "Tree.exmat",
        R"({"Version":1,"Parameters":{"AlbedoMap":{"type":"Texture","value":111222333444},"MissingTex":{"type":"Texture","value":999888777666}}})");
    CreateDummyFile(contentDir / "Textures" / "Bark.png", "png_bytes");
    CreateDummyFile(contentDir / "Textures" / "Bark.png.meta", R"({"Handle":111222333444})");
    CreateDummyFile(contentDir / "Textures" / "Bark.dds", "dds_bytes");
    CreateDummyFile(contentDir / "Textures" / "Bark.dds.meta", R"({"Handle":555666777888})");

    auto stats = SmartBuildStripper::AnalyzeDependencies(m_TestDir, "Levels/Main.exlvl");

    auto hasRetained = [&](const std::string& p) {
        return std::find(stats.RetainedAssetPaths.begin(), stats.RetainedAssetPaths.end(), p) != stats.RetainedAssetPaths.end();
    };
    EXPECT_TRUE(hasRetained("Textures/Bark.png"));
    EXPECT_TRUE(hasRetained("Textures/Bark.dds"));
    EXPECT_TRUE(hasRetained("Textures/Bark.dds.meta"));

    ASSERT_EQ(stats.MissingReferences.size(), 1u);
    EXPECT_NE(stats.MissingReferences[0].find("999888777666"), std::string::npos);
}

TEST_F(SmartBuildStripperTest, ExcludesRawSourceWithCookedCompanionInShipping) {
    std::filesystem::path contentDir = m_TestDir / "Content";
    CreateDummyFile(contentDir / "Levels" / "Main.exlvl",
        R"({"entities":[
            {"MeshRendererComponent":{"MeshPath":"Characters/Hero.fbx"}},
            {"MeshRendererComponent":{"MeshPath":"Props/Crate.obj"}},
            {"MeshRendererComponent":{"MeshPath":"Props/RawOnly.fbx"}},
            {"VATCrowdComponent":{"VatPath":"Crowd/Fans.exvat"}}
        ]})");
    // Raw FBX with cooked .exmesh + .exskel companions -> raw excluded, cooked retained
    CreateDummyFile(contentDir / "Characters" / "Hero.fbx", "raw_fbx");
    CreateDummyFile(contentDir / "Characters" / "Hero.exmesh", "cooked_mesh");
    CreateDummyFile(contentDir / "Characters" / "Hero.exskel", "cooked_skel");
    // Raw OBJ with cooked .exmesh -> raw excluded, cooked retained
    CreateDummyFile(contentDir / "Props" / "Crate.obj", "raw_obj");
    CreateDummyFile(contentDir / "Props" / "Crate.exmesh", "cooked_crate");
    // Animation FBX inside Animations/ -> excluded even if referenced
    CreateDummyFile(contentDir / "Characters" / "Animations" / "Run.fbx", "raw_anim_fbx");
    // Raw FBX with NO cooked companion -> kept so un-imported assets still load
    CreateDummyFile(contentDir / "Props" / "RawOnly.fbx", "raw_only_fbx");
    // Baked .exvat asset -> recognized and retained
    CreateDummyFile(contentDir / "Crowd" / "Fans.exvat", "vat_bytes");

    auto stats = SmartBuildStripper::AnalyzeDependencies(m_TestDir, "Levels/Main.exlvl");

    auto hasRetained = [&](const std::string& p) {
        return std::find(stats.RetainedAssetPaths.begin(), stats.RetainedAssetPaths.end(), p) != stats.RetainedAssetPaths.end();
    };
    auto hasPruned = [&](const std::string& p) {
        return std::find(stats.PrunedAssetPaths.begin(), stats.PrunedAssetPaths.end(), p) != stats.PrunedAssetPaths.end();
    };

    EXPECT_TRUE(hasPruned("Characters/Hero.fbx"));
    EXPECT_TRUE(hasRetained("Characters/Hero.exmesh"));
    EXPECT_TRUE(hasRetained("Characters/Hero.exskel"));

    EXPECT_TRUE(hasPruned("Props/Crate.obj"));
    EXPECT_TRUE(hasRetained("Props/Crate.exmesh"));

    EXPECT_TRUE(hasPruned("Characters/Animations/Run.fbx"));
    EXPECT_TRUE(hasRetained("Props/RawOnly.fbx"));
    EXPECT_TRUE(hasRetained("Crowd/Fans.exvat"));
}
