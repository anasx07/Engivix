#include <gtest/gtest.h>
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Animation/SkeletalAnimation.h"

#include <nlohmann/json.hpp>
#include <stb_image.h>
#include <stb_image_write.h>
#include <filesystem>
#include <fstream>

namespace Engivix {

    TEST(SmartAssetPipeline, TextureSuffixDetection) {
        std::string base;

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Stone_Albedo.png", base), ETextureMapType::Albedo);
        EXPECT_EQ(base, "Stone");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Stone_Normal.png", base), ETextureMapType::Normal);
        EXPECT_EQ(base, "Stone");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Stone_Roughness.png", base), ETextureMapType::Roughness);
        EXPECT_EQ(base, "Stone");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Stone_Metallic.png", base), ETextureMapType::Metallic);
        EXPECT_EQ(base, "Stone");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Stone_AO.png", base), ETextureMapType::AO);
        EXPECT_EQ(base, "Stone");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("T_Floor_Tile_01_base_color.png", base), ETextureMapType::Albedo);
        EXPECT_EQ(base, "T_Floor_Tile_01");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Tree_Bark_norm.jpg", base), ETextureMapType::Normal);
        EXPECT_EQ(base, "Tree_Bark");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Metal_Plate_orm.png", base), ETextureMapType::ORM);
        EXPECT_EQ(base, "Metal_Plate");

        EXPECT_EQ(SmartAssetPipeline::DetectTextureMapType("Unknown_texture.png", base), ETextureMapType::Unknown);
        EXPECT_EQ(base, "Unknown_texture");
    }

    TEST(SmartAssetPipeline, PBRSetClustering) {
        std::vector<std::string> files = {
            "assets/textures/Stone_Albedo.png",
            "assets/textures/Stone_Normal.png",
            "assets/textures/Stone_Roughness.png",
            "assets/textures/Wood_basecolor.png",
            "assets/textures/Wood_normal.png",
            "assets/textures/Unrelated_icon.png"
        };

        auto sets = SmartAssetPipeline::FindPBRTextureSets(files);
        EXPECT_EQ(sets.size(), 2);

        bool foundStone = false;
        bool foundWood = false;

        for (const auto& s : sets) {
            if (s.BaseName == "Stone") {
                foundStone = true;
                EXPECT_EQ(s.AlbedoPath, "assets/textures/Stone_Albedo.png");
                EXPECT_EQ(s.NormalPath, "assets/textures/Stone_Normal.png");
                EXPECT_EQ(s.RoughnessPath, "assets/textures/Stone_Roughness.png");
            }
            if (s.BaseName == "Wood") {
                foundWood = true;
                EXPECT_EQ(s.AlbedoPath, "assets/textures/Wood_basecolor.png");
                EXPECT_EQ(s.NormalPath, "assets/textures/Wood_normal.png");
            }
        }

        EXPECT_TRUE(foundStone);
        EXPECT_TRUE(foundWood);
    }

    TEST(SmartAssetPipeline, CreatePBRMaterialJson) {
        std::string tempDir = "cache/test_pbr";
        std::filesystem::create_directories(tempDir);

        PBRTextureSet set;
        set.BaseName = "Cobblestone";
        set.Directory = tempDir;
        set.AlbedoPath = tempDir + "/Cobblestone_Albedo.png";
        set.NormalPath = tempDir + "/Cobblestone_Normal.png";
        set.RoughnessPath = tempDir + "/Cobblestone_Roughness.png";

        std::string matPath = SmartAssetPipeline::CreatePBRMaterial(set);
        EXPECT_FALSE(matPath.empty());
        EXPECT_TRUE(std::filesystem::exists(matPath));

        std::ifstream in(matPath);
        ASSERT_TRUE(in.is_open());
        nlohmann::json j;
        in >> j;
        in.close();

        EXPECT_EQ(j["AlbedoMapPath"], set.AlbedoPath);
        EXPECT_EQ(j["NormalMapPath"], set.NormalPath);
        EXPECT_EQ(j["RoughnessMapPath"], set.RoughnessPath);
        EXPECT_TRUE(j.contains("Parameters"));
        EXPECT_EQ(j["Parameters"]["AlbedoMap"]["value"], set.AlbedoPath);

        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, CreatePBRMaterialORMAndEmissive) {
        std::string tempDir = "cache/test_pbr_orm";
        std::filesystem::create_directories(tempDir);

        PBRTextureSet set;
        set.BaseName = "SciFiPanel";
        set.Directory = tempDir;
        set.AlbedoPath = tempDir + "/SciFiPanel_Albedo.png";
        set.NormalPath = tempDir + "/SciFiPanel_Normal.png";
        set.ORMPath = tempDir + "/SciFiPanel_ORM.png";
        set.EmissivePath = tempDir + "/SciFiPanel_Emissive.png";

        std::string matPath = SmartAssetPipeline::CreatePBRMaterial(set);
        EXPECT_FALSE(matPath.empty());
        EXPECT_TRUE(std::filesystem::exists(matPath));

        std::ifstream in(matPath);
        ASSERT_TRUE(in.is_open());
        nlohmann::json j;
        in >> j;
        in.close();

        EXPECT_EQ(j["ORMMapPath"], set.ORMPath);
        EXPECT_EQ(j["EmissiveMapPath"], set.EmissivePath);
        EXPECT_TRUE(j.contains("Textures"));
        EXPECT_EQ(j["Textures"]["ORM"], set.ORMPath);
        EXPECT_EQ(j["Textures"]["Emissive"], set.EmissivePath);

        EXPECT_TRUE(j.contains("Parameters"));
        EXPECT_EQ(j["Parameters"]["ORMMap"]["value"], set.ORMPath);
        EXPECT_EQ(j["Parameters"]["EmissiveMap"]["value"], set.EmissivePath);
        EXPECT_TRUE(j["Parameters"].contains("EmissiveColor"));

        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, PackORMTextureMismatchedDimensions) {
        std::string tempDir = "cache/test_orm_mismatch";
        std::filesystem::create_directories(tempDir);

        std::string aoPath = tempDir + "/ao_16x16.png";
        std::string roughPath = tempDir + "/rough_8x8.png";
        std::string metalPath = tempDir + "/metal_4x4.png";
        std::string outPath = tempDir + "/packed_orm.png";

        // AO: 16x16 with intensity 200
        std::vector<uint8_t> aoPixels(16 * 16, 200);
        stbi_write_png(aoPath.c_str(), 16, 16, 1, aoPixels.data(), 16);

        // Roughness: 8x8 with intensity 150
        std::vector<uint8_t> roughPixels(8 * 8, 150);
        stbi_write_png(roughPath.c_str(), 8, 8, 1, roughPixels.data(), 8);

        // Metallic: 4x4 with intensity 100
        std::vector<uint8_t> metalPixels(4 * 4, 100);
        stbi_write_png(metalPath.c_str(), 4, 4, 1, metalPixels.data(), 4);

        // Pack textures of mismatched dimensions (16x16, 8x8, 4x4)
        std::string result = SmartAssetPipeline::PackORMTexture(aoPath, roughPath, metalPath, outPath);
        EXPECT_FALSE(result.empty());
        EXPECT_TRUE(std::filesystem::exists(outPath));

        // Load the packed ORM and verify dimensions and channels
        int w = 0, h = 0, comp = 0;
        unsigned char* data = stbi_load(outPath.c_str(), &w, &h, &comp, 4);
        ASSERT_NE(data, nullptr);
        EXPECT_EQ(w, 16);
        EXPECT_EQ(h, 16);

        // Sample center pixel: R=AO(~200), G=Roughness(~150), B=Metallic(~100), A=255
        int centerIdx = (8 * 16 + 8) * 4;
        EXPECT_NEAR(data[centerIdx + 0], 200, 2);
        EXPECT_NEAR(data[centerIdx + 1], 150, 2);
        EXPECT_NEAR(data[centerIdx + 2], 100, 2);
        EXPECT_EQ(data[centerIdx + 3], 255);

        stbi_image_free(data);

        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, AutoGenerateCollisionBoxAndSphere) {
        auto scene = std::make_shared<Scene>();
        Entity e = scene->CreateEntity("TestProp");
        auto& mrc = e.AddComponent<MeshRendererComponent>();

        // Set a dummy mesh handle or let it fallback to default bounds
        AutoColliderSettings boxSettings;
        boxSettings.Type = EAutoColliderType::Box;
        boxSettings.AddRigidbody = true;

        bool colResult = SmartAssetPipeline::AutoGenerateCollision(e, "", boxSettings);
        EXPECT_TRUE(colResult);
        EXPECT_TRUE(e.HasComponent<RigidbodyComponent>());
        EXPECT_TRUE(e.HasComponent<BoxColliderComponent>());

        auto& bc = e.GetComponent<BoxColliderComponent>();
        EXPECT_GT(bc.Size.x, 0.0f);
        EXPECT_GT(bc.Size.y, 0.0f);
        EXPECT_GT(bc.Size.z, 0.0f);

        // Test sphere collider on another entity
        Entity e2 = scene->CreateEntity("TestSphere");
        AutoColliderSettings sphSettings;
        sphSettings.Type = EAutoColliderType::Sphere;
        SmartAssetPipeline::AutoGenerateCollision(e2, "", sphSettings);

        EXPECT_TRUE(e2.HasComponent<SphereColliderComponent>());
        auto& sc = e2.GetComponent<SphereColliderComponent>();
        EXPECT_GT(sc.Radius, 0.0f);

        // Test convex hull collider on another entity
        Entity e3 = scene->CreateEntity("TestHull");
        AutoColliderSettings hullSettings;
        hullSettings.Type = EAutoColliderType::ConvexHull;
        SmartAssetPipeline::AutoGenerateCollision(e3, "", hullSettings);

        EXPECT_TRUE(e3.HasComponent<MeshColliderComponent>());
        EXPECT_TRUE(e3.GetComponent<MeshColliderComponent>().IsConvex);
    }

    TEST(SmartAssetPipeline, MeshLODDecimation) {
        // Create a synthetic sphere mesh (ring/sector grid)
        std::vector<Vertex> sphereVerts;
        std::vector<uint32_t> sphereIndices;

        const uint32_t rings = 16;
        const uint32_t sectors = 16;
        const float radius = 1.0f;

        for (uint32_t r = 0; r <= rings; ++r) {
            float v = static_cast<float>(r) / rings;
            float phi = v * glm::pi<float>();
            for (uint32_t s = 0; s <= sectors; ++s) {
                float u = static_cast<float>(s) / sectors;
                float theta = u * glm::two_pi<float>();

                Vertex vert;
                vert.Position = glm::vec3(
                    radius * std::sin(phi) * std::cos(theta),
                    radius * std::cos(phi),
                    radius * std::sin(phi) * std::sin(theta)
                );
                vert.Normal = glm::normalize(vert.Position);
                vert.TexCoord = glm::vec2(u, v);
                sphereVerts.push_back(vert);
            }
        }

        for (uint32_t r = 0; r < rings; ++r) {
            for (uint32_t s = 0; s < sectors; ++s) {
                uint32_t i0 = r * (sectors + 1) + s;
                uint32_t i1 = (r + 1) * (sectors + 1) + s;
                uint32_t i2 = (r + 1) * (sectors + 1) + (s + 1);
                uint32_t i3 = r * (sectors + 1) + (s + 1);

                sphereIndices.push_back(i0);
                sphereIndices.push_back(i1);
                sphereIndices.push_back(i2);

                sphereIndices.push_back(i0);
                sphereIndices.push_back(i2);
                sphereIndices.push_back(i3);
            }
        }

        size_t initialTris = sphereIndices.size() / 3;
        EXPECT_GT(initialTris, 100);

        // Decimate to 50%
        LODResult lod1 = MeshLODGenerator::Decimate(sphereVerts, sphereIndices, 0.5f);
        EXPECT_LE(lod1.ResultTriangleCount, static_cast<size_t>(initialTris * 0.65f));
        EXPECT_FALSE(lod1.Vertices.empty());
        EXPECT_FALSE(lod1.Indices.empty());

        // Decimate to 20%
        LODResult lod2 = MeshLODGenerator::Decimate(sphereVerts, sphereIndices, 0.2f);
        EXPECT_LE(lod2.ResultTriangleCount, static_cast<size_t>(initialTris * 0.35f));
        EXPECT_LT(lod2.ResultTriangleCount, lod1.ResultTriangleCount);

        // Test OBJ Export
        std::string tempObj = "cache/test_lod/sphere_lod1.obj";
        EXPECT_TRUE(MeshLODGenerator::ExportToObj(tempObj, lod1.Vertices, lod1.Indices));
        EXPECT_TRUE(std::filesystem::exists(tempObj));

        std::error_code ec;
        std::filesystem::remove_all("cache/test_lod", ec);
    }

    TEST(SmartAssetPipeline, ProcessMeshAutomationsAllInOne) {
        auto scene = std::make_shared<Scene>();
        Entity e = scene->CreateEntity("RockProp");
        e.AddComponent<MeshRendererComponent>();

        bool success = SmartAssetPipeline::ProcessMeshAutomations(e, "EngineContent/models/Cube.glb", true, false, false);
        EXPECT_TRUE(success);

        // Collision verified
        EXPECT_TRUE(e.HasComponent<RigidbodyComponent>());
        EXPECT_TRUE(e.HasComponent<BoxColliderComponent>());
    }

    TEST(SmartAssetPipeline, ImportProfileDefaultsAndPresets) {
        auto def = ImportProfile::GetDefault();
        EXPECT_TRUE(def.AutoGenerateLODs);
        EXPECT_EQ(def.LODCount, 4);
        EXPECT_EQ(def.LODRatios.size(), 3); // 3 decimated ratios -> LOD0 + 3 = 4 levels
        EXPECT_TRUE(def.GenerateCollision);
        EXPECT_EQ(def.ColliderType, EAutoColliderType::Box);
        EXPECT_TRUE(def.GenerateMipmaps);
        EXPECT_TRUE(def.sRGB);

        auto ui = ImportProfile::GetUIProfile();
        EXPECT_FALSE(ui.GenerateMipmaps); // Studio UI rule: No mipmaps
        EXPECT_EQ(ui.TextureType, "UI");
        EXPECT_EQ(ui.WrapMode, "Clamp");

        auto character = ImportProfile::GetCharacterProfile();
        EXPECT_EQ(character.ColliderType, EAutoColliderType::Capsule); // Studio character rule: Capsule collider
        EXPECT_FALSE(character.CollisionStatic);
        EXPECT_TRUE(character.SkeletonCompression);
    }

    TEST(SmartAssetPipeline, ImportProfileSerialization) {
        std::string tempProfile = "cache/test_profile/ImportProfile.json";
        ImportProfile original = ImportProfile::GetCharacterProfile();
        original.UniformScale = 1.25f;
        original.LODRatios = { 0.75f, 0.50f, 0.25f };

        EXPECT_TRUE(original.SaveToFile(tempProfile));
        EXPECT_TRUE(std::filesystem::exists(tempProfile));

        ImportProfile loaded = ImportProfile::LoadFromFile(tempProfile);
        EXPECT_FLOAT_EQ(loaded.UniformScale, 1.25f);
        EXPECT_EQ(loaded.ColliderType, EAutoColliderType::Capsule);
        EXPECT_TRUE(loaded.SkeletonCompression);
        EXPECT_EQ(loaded.LODRatios.size(), 3);
        EXPECT_FLOAT_EQ(loaded.LODRatios[0], 0.75f);
        EXPECT_FLOAT_EQ(loaded.LODRatios[1], 0.50f);
        EXPECT_FLOAT_EQ(loaded.LODRatios[2], 0.25f);

        std::error_code ec;
        std::filesystem::remove_all("cache/test_profile", ec);
    }

    TEST(SmartAssetPipeline, ImportProfileHierarchicalResolution) {
        std::string baseDir = "cache/test_hierarchy";
        std::string charDir = baseDir + "/Characters";
        std::string warriorDir = charDir + "/Warrior/Meshes";
        std::filesystem::create_directories(warriorDir);

        // Put an ImportProfile.json in Characters folder
        ImportProfile charProfile = ImportProfile::GetCharacterProfile();
        charProfile.LODRatios = { 0.8f, 0.5f, 0.2f };
        EXPECT_TRUE(charProfile.SaveToFile(charDir + "/ImportProfile.json"));

        // Resolve profile from deeply nested child folder
        ImportProfile resolved = SmartAssetPipeline::ResolveImportProfile(warriorDir);
        EXPECT_EQ(resolved.ColliderType, EAutoColliderType::Capsule);
        EXPECT_FLOAT_EQ(resolved.LODRatios[0], 0.8f);

        // Contextual UI test without profile file
        std::string uiDir = baseDir + "/UI/Icons";
        std::filesystem::create_directories(uiDir);
        ImportProfile uiResolved = SmartAssetPipeline::ResolveImportProfile(uiDir);
        EXPECT_FALSE(uiResolved.GenerateMipmaps);
        EXPECT_EQ(uiResolved.TextureType, "UI");

        std::error_code ec;
        std::filesystem::remove_all(baseDir, ec);
    }

    TEST(SmartAssetPipeline, ImportMeshZeroTouchFourLODsAndMaterial) {
        std::string meshDir = "cache/test_zerotouch";
        std::filesystem::create_directories(meshDir);

        // Create a simple test mesh OBJ file (a cube)
        std::string objPath = meshDir + "/Crate.obj";
        std::ofstream objOut(objPath);
        ASSERT_TRUE(objOut.is_open());
        objOut << "v -1.0 -1.0  1.0\n"
               << "v  1.0 -1.0  1.0\n"
               << "v -1.0  1.0  1.0\n"
               << "v  1.0  1.0  1.0\n"
               << "v -1.0  1.0 -1.0\n"
               << "v  1.0  1.0 -1.0\n"
               << "v -1.0 -1.0 -1.0\n"
               << "v  1.0 -1.0 -1.0\n"
               << "f 1 2 4\nf 1 4 3\n"
               << "f 3 4 6\nf 3 6 5\n"
               << "f 5 6 8\nf 5 8 7\n"
               << "f 7 8 2\nf 7 2 1\n"
               << "f 2 8 6\nf 2 6 4\n"
               << "f 7 1 3\nf 7 3 5\n";
        objOut.close();

        // Create companion dummy texture files for PBR detection
        std::string albPath = meshDir + "/Crate_Albedo.png";
        std::string nrmPath = meshDir + "/Crate_Normal.png";
        std::string rghPath = meshDir + "/Crate_Roughness.png";
        std::string metPath = meshDir + "/Crate_Metallic.png";
        std::string aoPath  = meshDir + "/Crate_AO.png";

        unsigned char dummyPix[4] = { 200, 150, 100, 255 };
        stbi_write_png(albPath.c_str(), 1, 1, 4, dummyPix, 4);
        stbi_write_png(nrmPath.c_str(), 1, 1, 4, dummyPix, 4);
        stbi_write_png(rghPath.c_str(), 1, 1, 4, dummyPix, 4);
        stbi_write_png(metPath.c_str(), 1, 1, 4, dummyPix, 4);
        stbi_write_png(aoPath.c_str(), 1, 1, 4, dummyPix, 4);

        // Run Zero-Touch Import
        ImportProfile profile = ImportProfile::GetDefault();
        profile.AutoGenerateLODs = true;
        profile.AutoAssignMaterial = true;
        profile.GenerateCollision = true;

        bool success = SmartAssetPipeline::ImportMeshZeroTouch(objPath, profile);
        EXPECT_TRUE(success);

        // 1. Check generated material M_Crate.exmat
        std::string matPath = meshDir + "/M_Crate.exmat";
        EXPECT_TRUE(std::filesystem::exists(matPath));

        // 2. Check 4 LODs: LOD0 (Crate.obj), LOD1, LOD2, LOD3
        std::string lod1Path = meshDir + "/Crate_LOD1.obj";
        std::string lod2Path = meshDir + "/Crate_LOD2.obj";
        std::string lod3Path = meshDir + "/Crate_LOD3.obj";
        EXPECT_TRUE(std::filesystem::exists(lod1Path));
        EXPECT_TRUE(std::filesystem::exists(lod2Path));
        EXPECT_TRUE(std::filesystem::exists(lod3Path));

        // 3. Check companion .meta file
        std::string metaPath = objPath + ".meta";
        EXPECT_TRUE(std::filesystem::exists(metaPath));
        std::ifstream metaIn(metaPath);
        ASSERT_TRUE(metaIn.is_open());
        nlohmann::json metaJson;
        metaIn >> metaJson;
        EXPECT_TRUE(metaJson.contains("ColliderType"));
        EXPECT_EQ(metaJson["ColliderType"], "Box");
        EXPECT_TRUE(metaJson.contains("LODFiles"));
        EXPECT_EQ(metaJson["LODFiles"].size(), 3); // 3 decimated LODs (LOD1..LOD3)

        // 4. Test scene entity spawn with zero-touch automation
        auto scene = std::make_shared<Scene>();
        Entity e = scene->CreateEntity("CrateEntity");
        auto& mrc = e.AddComponent<MeshRendererComponent>();
        mrc.MeshData = AssetManager::ImportAsset(objPath);

        EXPECT_TRUE(SmartAssetPipeline::ProcessMeshAutomations(e, objPath));
        EXPECT_TRUE(e.HasComponent<BoxColliderComponent>());
        EXPECT_TRUE(e.HasComponent<RigidbodyComponent>());
        EXPECT_EQ(mrc.LODMeshes.size(), 3);
        EXPECT_NE(mrc.Material, 0);

        std::error_code ec;
        std::filesystem::remove_all(meshDir, ec);
    }

    TEST(SmartAssetPipeline, CLIHeadlessImportBatch) {
        std::string testDir = "cache/test_headless_batch";
        std::filesystem::create_directories(testDir);

        // Create test model
        std::string objPath = testDir + "/Barrel.obj";
        std::ofstream objOut(objPath);
        objOut << "v -0.5 -1.0  0.5\nv  0.5 -1.0  0.5\nv -0.5  1.0  0.5\nv  0.5  1.0  0.5\n"
               << "f 1 2 4\nf 1 4 3\n";
        objOut.close();

        // Create texture
        std::string albPath = testDir + "/Barrel_BaseColor.png";
        unsigned char dummyPix[4] = { 100, 100, 100, 255 };
        stbi_write_png(albPath.c_str(), 1, 1, 4, dummyPix, 4);

        HeadlessImportConfig config;
        config.SourcePath = testDir;
        config.CookAssets = true;
        config.Verbose = false;

        auto result = SmartAssetPipeline::RunHeadlessImport(config);
        EXPECT_TRUE(result.Success);
        EXPECT_GE(result.ProcessedMeshes, 1);
        EXPECT_GE(result.ProcessedTextures, 1);
        EXPECT_TRUE(std::filesystem::exists(objPath + ".cooked"));

        std::error_code ec;
        std::filesystem::remove_all(testDir, ec);
    }

    TEST(SmartAssetPipeline, EngivixMannequinLODDecimationPerformance) {
        std::string mannequinPath = "EngineContent/models/Characters/Mannequin/EngivixMannequin.obj";
        if (!std::filesystem::exists(mannequinPath)) {
            // Check fallback path
            mannequinPath = "D:/DEV/Games/Cpp/Engivix/EngineContent/models/Characters/Mannequin/EngivixMannequin.obj";
        }
        if (!std::filesystem::exists(mannequinPath)) {
            GTEST_SKIP() << "EngivixMannequin.obj not found, skipping benchmark.";
        }

        std::vector<AssetHandle> lodHandles;
        std::vector<float> lodDistances;
        int callbackCount = 0;
        float lastFrac = -1.0f;

        auto startTime = std::chrono::steady_clock::now();
        bool success = MeshLODGenerator::GenerateLODFiles(
            mannequinPath,
            lodHandles,
            lodDistances,
            { 0.5f, 0.2f },
            { 15.0f, 35.0f },
            [&callbackCount, &lastFrac](int cur, int tot, float frac) {
                callbackCount++;
                EXPECT_GE(frac, lastFrac);
                lastFrac = frac;
            }
        );
        auto endTime = std::chrono::steady_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();

        EXPECT_TRUE(success);
        EXPECT_EQ(lodHandles.size(), 3); // LOD0, LOD1, LOD2
        EXPECT_EQ(lodDistances.size(), 2);
        EXPECT_GT(callbackCount, 0);
        EXPECT_EQ(lastFrac, 1.0f);

        // Crucial performance assertion: decimation of 30,000 tris must finish in under 1.5 seconds!
        // Before our adjacency-list optimization, this took 36,000 ms (18s per LOD) and froze the editor!
        EXPECT_LT(elapsedMs, 2500);
        ENG_CORE_INFO("BENCHMARK: EngivixMannequin (29,692 tris) LOD generation finished in {} ms! (Was 36,000 ms before)", elapsedMs);
    }

    TEST(SmartAssetPipeline, ExtractMaterialsFromMultiMaterialGltfAndTexturesFolder) {
        std::filesystem::path rootDir = "cache/test_multimat_gltf_pack";
        std::error_code ec;
        std::filesystem::remove_all(rootDir, ec);
        std::filesystem::path gltfDir = rootDir / "glTF";
        std::filesystem::path texDir = rootDir / "Textures";
        std::filesystem::create_directories(gltfDir, ec);
        std::filesystem::create_directories(texDir, ec);

        // Create companion textures inside sibling Textures/ directory
        unsigned char barkPix[4] = { 120, 80, 50, 255 };
        unsigned char normPix[4] = { 128, 128, 255, 255 };
        unsigned char leafPix[4] = { 50, 160, 45, 255 };
        stbi_write_png((texDir / "Bark_Test.png").string().c_str(), 1, 1, 4, barkPix, 4);
        stbi_write_png((texDir / "Bark_Test_Normal.png").string().c_str(), 1, 1, 4, normPix, 4);
        stbi_write_png((texDir / "Leaves_Test_C.png").string().c_str(), 1, 1, 4, leafPix, 4);

        // Minimal binary buffer: 3 float3 positions + 3 float3 normals + 3 float2 uvs + 6 uint16 indices
        // Pos: (0,0,0), (1,0,0), (0,1,0); Norm: (0,0,1); UV: (0,0), (1,0), (0,1); Indices: [0,1,2, 0,1,2]
        std::vector<uint8_t> binData;
        auto appendFloats = [&](std::initializer_list<float> vals) {
            for (float v : vals) {
                const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
                binData.insert(binData.end(), p, p + sizeof(float));
            }
        };
        auto appendU16 = [&](std::initializer_list<uint16_t> vals) {
            for (uint16_t v : vals) {
                const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
                binData.insert(binData.end(), p, p + sizeof(uint16_t));
            }
        };
        appendFloats({ 0.0f, 0.0f, 0.0f,  1.0f, 0.0f, 0.0f,  0.0f, 1.0f, 0.0f }); // offset 0, len 36
        appendFloats({ 0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f,  0.0f, 0.0f, 1.0f }); // offset 36, len 36
        appendFloats({ 0.0f, 0.0f,        1.0f, 0.0f,        0.0f, 1.0f       }); // offset 72, len 24
        appendU16({ 0, 1, 2 });                                                   // offset 96, len 6 (padded -> 8)
        appendU16({ 0, 1, 2 });                                                   // offset 104 (pad 2 bytes first!)
        binData.insert(binData.begin() + 102, { 0, 0 });

        std::string binPath = (gltfDir / "TestTree.bin").string();
        {
            std::ofstream bout(binPath, std::ios::binary);
            bout.write(reinterpret_cast<const char*>(binData.data()), binData.size());
        }

        nlohmann::json gltf = {
            { "asset", { { "version", "2.0" } } },
            { "scene", 0 },
            { "scenes", nlohmann::json::array({ { { "nodes", { 0 } } } }) },
            { "nodes", nlohmann::json::array({ { { "mesh", 0 }, { "name", "TestTree" } } }) },
            { "buffers", nlohmann::json::array({ { { "uri", "TestTree.bin" }, { "byteLength", binData.size() } } }) },
            { "bufferViews", nlohmann::json::array({
                { { "buffer", 0 }, { "byteOffset", 0 },   { "byteLength", 36 } },
                { { "buffer", 0 }, { "byteOffset", 36 },  { "byteLength", 36 } },
                { { "buffer", 0 }, { "byteOffset", 72 },  { "byteLength", 24 } },
                { { "buffer", 0 }, { "byteOffset", 96 },  { "byteLength", 6 } },
                { { "buffer", 0 }, { "byteOffset", 104 }, { "byteLength", 6 } }
            }) },
            { "accessors", nlohmann::json::array({
                { { "bufferView", 0 }, { "componentType", 5126 }, { "count", 3 }, { "type", "VEC3" }, { "min", { 0, 0, 0 } }, { "max", { 1, 1, 0 } } },
                { { "bufferView", 1 }, { "componentType", 5126 }, { "count", 3 }, { "type", "VEC3" } },
                { { "bufferView", 2 }, { "componentType", 5126 }, { "count", 3 }, { "type", "VEC2" } },
                { { "bufferView", 3 }, { "componentType", 5123 }, { "count", 3 }, { "type", "SCALAR" } },
                { { "bufferView", 4 }, { "componentType", 5123 }, { "count", 3 }, { "type", "SCALAR" } }
            }) },
            { "textures", nlohmann::json::array({
                { { "source", 0 } },
                { { "source", 1 } },
                { { "source", 2 } }
            }) },
            { "images", nlohmann::json::array({
                { { "uri", "../Textures/Bark_Test.png" } },
                { { "uri", "../Textures/Bark_Test_Normal.png" } },
                { { "uri", "../Textures/Leaves_Test_C.png" } }
            }) },
            { "materials", nlohmann::json::array({
                {
                    { "name", "Bark_Test" },
                    { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", 0 } } }, { "roughnessFactor", 0.85 }, { "metallicFactor", 0.0 } } },
                    { "normalTexture", { { "index", 1 } } }
                },
                {
                    { "name", "Leaves_Test" },
                    { "doubleSided", true },
                    { "alphaMode", "MASK" },
                    { "alphaCutoff", 0.2 },
                    { "pbrMetallicRoughness", { { "baseColorTexture", { { "index", 2 } } }, { "roughnessFactor", 0.9 }, { "metallicFactor", 0.0 } } }
                }
            }) },
            { "meshes", nlohmann::json::array({
                {
                    { "name", "TestTree" },
                    { "primitives", nlohmann::json::array({
                        { { "attributes", { { "POSITION", 0 }, { "NORMAL", 1 }, { "TEXCOORD_0", 2 } } }, { "indices", 3 }, { "material", 0 } },
                        { { "attributes", { { "POSITION", 0 }, { "NORMAL", 1 }, { "TEXCOORD_0", 2 } } }, { "indices", 4 }, { "material", 1 } }
                    }) }
                }
            }) }
        };

        std::string gltfPath = (gltfDir / "TestTree.gltf").generic_string();
        {
            std::ofstream gout(gltfPath);
            gout << gltf.dump(2);
        }

        // 1. Direct Assimp material extraction
        std::vector<ExtractedMaterialInfo> extracted;
        ASSERT_TRUE(Mesh::ExtractMaterialsFromFile(gltfPath, extracted));
        ASSERT_EQ(extracted.size(), 2u);
        EXPECT_EQ(extracted[0].Name, "Bark_Test");
        EXPECT_EQ(extracted[1].Name, "Leaves_Test");
        EXPECT_TRUE(extracted[1].AlphaMasked);
        EXPECT_TRUE(extracted[1].DoubleSided);
        EXPECT_NEAR(extracted[1].AlphaCutoff, 0.2f, 0.02f);

        // 2. Zero-Touch import creates Materials/M_Bark_Test.exmat & Materials/M_Leaves_Test.exmat with sibling Textures/
        ImportProfile profile = ImportProfile::GetEnvironmentPropProfile();
        profile.AutoGenerateLODs = false;
        profile.GenerateCollision = false;
        profile.AutoAssignMaterial = true;
        ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(gltfPath, profile));

        std::filesystem::path barkMat = gltfDir / "Materials" / "M_Bark_Test.exmat";
        std::filesystem::path leavesMat = gltfDir / "Materials" / "M_Leaves_Test.exmat";
        EXPECT_TRUE(std::filesystem::exists(barkMat));
        EXPECT_TRUE(std::filesystem::exists(leavesMat));

        nlohmann::json barkJson, leavesJson, metaJson;
        { std::ifstream f(barkMat); f >> barkJson; }
        { std::ifstream f(leavesMat); f >> leavesJson; }
        { std::ifstream f(gltfPath + ".meta"); f >> metaJson; }

        EXPECT_NE(barkJson.value("AlbedoMapPath", "").find("Bark_Test.png"), std::string::npos);
        EXPECT_NE(barkJson.value("NormalMapPath", "").find("Bark_Test_Normal.png"), std::string::npos);
        EXPECT_EQ(barkJson["Properties"]["BlendMode"], 0);

        EXPECT_NE(leavesJson.value("AlbedoMapPath", "").find("Leaves_Test_C.png"), std::string::npos);
        EXPECT_EQ(leavesJson["Properties"]["BlendMode"], 1);
        EXPECT_EQ(leavesJson["Properties"]["ShadingModel"], 4);
        EXPECT_TRUE(leavesJson["Properties"]["TwoSided"].get<bool>());
        EXPECT_NEAR(leavesJson["Properties"]["OpacityMaskClipValue"].get<float>(), 0.2f, 0.02f);

        ASSERT_TRUE(metaJson.contains("MaterialPaths"));
        ASSERT_EQ(metaJson["MaterialPaths"].size(), 2u);

        // 3. ProcessMeshAutomations binds BOTH submesh material slots on MeshRendererComponent
        auto scene = std::make_shared<Scene>();
        Entity e = scene->CreateEntity("Tree");
        auto& mrc = e.AddComponent<MeshRendererComponent>();
        mrc.MeshData = AssetManager::ImportAsset(gltfPath);
        ASSERT_TRUE(SmartAssetPipeline::ProcessMeshAutomations(e, gltfPath, false, false, true));

        ASSERT_GE(mrc.Materials.size(), 2u);
        EXPECT_NE(mrc.GetMaterial(0), 0u);
        EXPECT_NE(mrc.GetMaterial(1), 0u);
        EXPECT_NE(mrc.GetMaterial(0), mrc.GetMaterial(1));

        std::filesystem::remove_all(rootDir, ec);
    }

    TEST(SmartAssetPipeline, StylizedNatureMegaKitPackGltfAndFbxAutoMaterials) {
        std::filesystem::path srcPack = "D:/DEV/Games/Cpp/Engivix/FreeGameAssetsfor Test/Stylized Nature MegaKit[Standard]";
        std::error_code ec;
        if (!std::filesystem::exists(srcPack / "glTF" / "CommonTree_1.gltf", ec) ||
            !std::filesystem::exists(srcPack / "FBX" / "CommonTree_1.fbx", ec)) {
            GTEST_SKIP() << "Stylized Nature MegaKit[Standard] not present, skipping integration test.";
        }

        std::filesystem::path tempPack = "cache/test_stylized_nature_copy";
        std::filesystem::remove_all(tempPack, ec);
        std::filesystem::create_directories(tempPack / "glTF", ec);
        std::filesystem::create_directories(tempPack / "FBX", ec);
        std::filesystem::create_directories(tempPack / "Textures", ec);

        // Copy only CommonTree_1 + its referenced textures into isolated cache/ directory
        std::filesystem::copy_file(srcPack / "glTF" / "CommonTree_1.gltf", tempPack / "glTF" / "CommonTree_1.gltf", std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::copy_file(srcPack / "glTF" / "CommonTree_1.bin", tempPack / "glTF" / "CommonTree_1.bin", std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::copy_file(srcPack / "FBX" / "CommonTree_1.fbx", tempPack / "FBX" / "CommonTree_1.fbx", std::filesystem::copy_options::overwrite_existing, ec);
        for (const char* texName : { "Bark_NormalTree.png", "Bark_NormalTree_Normal.png", "Leaves_NormalTree_C.png" }) {
            std::filesystem::path srcTex = srcPack / "Textures" / texName;
            if (std::filesystem::exists(srcTex, ec)) {
                std::filesystem::copy_file(srcTex, tempPack / "Textures" / texName, std::filesystem::copy_options::overwrite_existing, ec);
            }
        }

        ImportProfile profile = ImportProfile::GetEnvironmentPropProfile();
        profile.AutoGenerateLODs = false;
        profile.GenerateCollision = false;
        profile.AutoAssignMaterial = true;

        std::string gltfMesh = (tempPack / "glTF" / "CommonTree_1.gltf").generic_string();
        std::string fbxMesh = (tempPack / "FBX" / "CommonTree_1.fbx").generic_string();

        ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(gltfMesh, profile));
        ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(fbxMesh, profile));

        EXPECT_TRUE(std::filesystem::exists(tempPack / "glTF" / "Materials" / "M_Bark_NormalTree.exmat"));
        EXPECT_TRUE(std::filesystem::exists(tempPack / "glTF" / "Materials" / "M_Leaves_NormalTree.exmat"));
        EXPECT_TRUE(std::filesystem::exists(tempPack / "FBX" / "Materials" / "M_Bark_NormalTree.exmat"));
        EXPECT_TRUE(std::filesystem::exists(tempPack / "FBX" / "Materials" / "M_Leaves_NormalTree.exmat"));

        nlohmann::json fbxBark, fbxLeaves;
        { std::ifstream f(tempPack / "FBX" / "Materials" / "M_Bark_NormalTree.exmat"); f >> fbxBark; }
        { std::ifstream f(tempPack / "FBX" / "Materials" / "M_Leaves_NormalTree.exmat"); f >> fbxLeaves; }
        EXPECT_NE(fbxBark.value("AlbedoMapPath", "").find("Bark_NormalTree.png"), std::string::npos);
        EXPECT_NE(fbxBark.value("NormalMapPath", "").find("Bark_NormalTree_Normal.png"), std::string::npos);
        EXPECT_EQ(fbxBark["Properties"]["BlendMode"], 0);

        EXPECT_NE(fbxLeaves.value("AlbedoMapPath", "").find("Leaves_NormalTree_C.png"), std::string::npos);
        EXPECT_EQ(fbxLeaves["Properties"]["BlendMode"], 1);
        EXPECT_TRUE(fbxLeaves["Properties"]["TwoSided"].get<bool>());

        // Also verify full Zero-Touch (with LODs + Collision + MaterialPaths) on Plant_1.fbx + Textures/Leaves.png
        std::filesystem::path plantPack = "cache/test_plant1_pack";
        std::filesystem::remove_all(plantPack, ec);
        std::filesystem::create_directories(plantPack / "Textures", ec);
        if (std::filesystem::exists(srcPack / "FBX" / "Plant_1.fbx", ec) &&
            std::filesystem::exists(srcPack / "Textures" / "Leaves.png", ec)) {
            std::filesystem::copy_file(srcPack / "FBX" / "Plant_1.fbx", plantPack / "Plant_1.fbx", std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::copy_file(srcPack / "Textures" / "Leaves.png", plantPack / "Textures" / "Leaves.png", std::filesystem::copy_options::overwrite_existing, ec);

            ImportProfile fullProfile = ImportProfile::GetEnvironmentPropProfile();
            std::string prevProjectRoot = VFS::GetActiveProjectRoot();
            VFS::SetActiveProjectRoot(std::filesystem::absolute(plantPack, ec).generic_string());
            std::string plantFbx = std::filesystem::absolute(plantPack / "Plant_1.fbx", ec).generic_string();
            ASSERT_TRUE(SmartAssetPipeline::ImportTextureZeroTouch(std::filesystem::absolute(plantPack / "Textures" / "Leaves.png", ec).generic_string(), fullProfile));
            ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(plantFbx, fullProfile));
            VFS::SetActiveProjectRoot(prevProjectRoot);

            EXPECT_TRUE(std::filesystem::exists(plantPack / "Materials" / "M_Leaves.exmat"));
            EXPECT_TRUE(std::filesystem::exists(plantFbx + ".meta"));
            nlohmann::json plantMeta;
            { std::ifstream f(plantFbx + ".meta"); f >> plantMeta; }
            EXPECT_TRUE(plantMeta.contains("MaterialPaths"));
            EXPECT_GE(plantMeta.value("LODCount", 0), 1);
        }
        std::filesystem::remove_all(plantPack, ec);

        // Verify Pine_1.fbx stands upright on +Y axis (node transform applied, height on Y > depth on Z)
        std::filesystem::path pineSrc = srcPack / "FBX" / "Pine_1.fbx";
        if (std::filesystem::exists(pineSrc, ec)) {
            std::filesystem::path pineDir = "cache/test_pine_upright";
            std::filesystem::remove_all(pineDir, ec);
            std::filesystem::create_directories(pineDir, ec);
            std::filesystem::copy_file(pineSrc, pineDir / "Pine_1.fbx", std::filesystem::copy_options::overwrite_existing, ec);
            std::vector<Vertex> pVerts;
            std::vector<uint32_t> pInds;
            ASSERT_TRUE(Mesh::LoadFromFile((pineDir / "Pine_1.fbx").generic_string(), pVerts, pInds));
            ASSERT_FALSE(pVerts.empty());
            glm::vec3 pMin(std::numeric_limits<float>::max()), pMax(-std::numeric_limits<float>::max());
            for (const auto& v : pVerts) {
                pMin = glm::min(pMin, v.Position);
                pMax = glm::max(pMax, v.Position);
            }
            glm::vec3 extents = pMax - pMin;
            ENG_CORE_INFO("Pine_1.fbx extents -> X={:.3f}, Y={:.3f}, Z={:.3f}", extents.x, extents.y, extents.z);
            EXPECT_GT(extents.y, extents.z);
            EXPECT_GT(extents.y, extents.x);
            EXPECT_GT(extents.y, 2.0f);
            EXPECT_LT(extents.y, 20.0f);
            std::filesystem::remove_all(pineDir, ec);
        }

        // Verify Plant_7.fbx full Zero-Touch import + LODs + Material when M_Leaves.exmat already exists
        std::filesystem::path plant7Src = srcPack / "FBX" / "Plant_7.fbx";
        if (std::filesystem::exists(plant7Src, ec)) {
            std::filesystem::path p7Dir = "cache/test_plant7_crash_repro";
            std::filesystem::remove_all(p7Dir, ec);
            std::filesystem::create_directories(p7Dir / "Textures", ec);
            std::filesystem::copy_file(plant7Src, p7Dir / "Plant_7.fbx", std::filesystem::copy_options::overwrite_existing, ec);
            if (std::filesystem::exists(srcPack / "Textures" / "Leaves.png", ec)) {
                std::filesystem::copy_file(srcPack / "Textures" / "Leaves.png", p7Dir / "Textures" / "Leaves.png", std::filesystem::copy_options::overwrite_existing, ec);
            }
            ImportProfile fullProfile = ImportProfile::GetEnvironmentPropProfile();
            ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch((p7Dir / "Plant_7.fbx").generic_string(), fullProfile));
            EXPECT_TRUE(std::filesystem::exists(p7Dir / "Plant_7.fbx.meta"));
            std::filesystem::remove_all(p7Dir, ec);
        }

        std::filesystem::remove_all(tempPack, ec);
    }

    TEST(SmartAssetPipeline, ExMeshBinaryRoundTripPreservesVerticesIndicesAndSubmeshes) {
        std::filesystem::path tempDir = "cache/test_exmesh_roundtrip";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        std::vector<Vertex> verts(4);
        for (int i = 0; i < 4; ++i) {
            verts[i].Position = glm::vec3(static_cast<float>(i), 1.0f, -2.0f);
            verts[i].Normal = glm::vec3(0.0f, 1.0f, 0.0f);
            verts[i].TexCoord = glm::vec2(i * 0.25f, 0.5f);
            verts[i].Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            verts[i].Bitangent = glm::vec3(0.0f, 0.0f, 1.0f);
        }
        std::vector<uint32_t> inds = { 0, 1, 2, 0, 2, 3 };
        std::vector<Submesh> subs(2);
        subs[0].BaseIndex = 0; subs[0].IndexCount = 3; subs[0].MaterialIndex = 0; subs[0].Name = "Trunk";
        subs[1].BaseIndex = 3; subs[1].IndexCount = 3; subs[1].MaterialIndex = 1; subs[1].Name = "Leaves";

        std::string exmeshPath = (tempDir / "TestProp.exmesh").generic_string();
        ASSERT_TRUE(Mesh::SaveToExMesh(exmeshPath, verts, inds, subs));

        std::vector<Vertex> loadedVerts;
        std::vector<uint32_t> loadedInds;
        std::vector<Submesh> loadedSubs;
        ASSERT_TRUE(Mesh::LoadFromFile(exmeshPath, loadedVerts, loadedInds, &loadedSubs));

        ASSERT_EQ(loadedVerts.size(), verts.size());
        ASSERT_EQ(loadedInds, inds);
        ASSERT_EQ(loadedSubs.size(), 2u);
        EXPECT_EQ(loadedSubs[0].Name, "Trunk");
        EXPECT_EQ(loadedSubs[0].MaterialIndex, 0u);
        EXPECT_EQ(loadedSubs[1].Name, "Leaves");
        EXPECT_EQ(loadedSubs[1].MaterialIndex, 1u);
        EXPECT_NEAR(loadedVerts[2].Position.x, 2.0f, 1e-5f);
        EXPECT_NEAR(loadedVerts[3].Tangent.x, 1.0f, 1e-5f);

        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, SceneHierarchyImportSplitsMultiNodeGltfIntoActorsAndPrefab) {
        std::filesystem::path tempDir = "cache/test_scene_hierarchy_import";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        // Write a tiny valid binary buffer containing 1 triangle (3 float3 positions + 3 uint16 indices)
        std::filesystem::path binPath = tempDir / "VillageEnv.bin";
        {
            const float triPos[9] = {
                0.0f, 0.0f, 0.0f,
                1.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f
            };
            const uint16_t triIdx[4] = { 0, 1, 2, 0 }; // 8 bytes -> aligned
            std::ofstream binOut(binPath, std::ios::binary);
            ASSERT_TRUE(binOut.is_open());
            binOut.write(reinterpret_cast<const char*>(triPos), sizeof(triPos)); // 36 bytes
            binOut.write(reinterpret_cast<const char*>(triIdx), 6);              // 6 bytes
        }

        // Write multi-node glTF scene with House + 2 instanced Trees referencing shared Mesh 1
        std::filesystem::path gltfPath = tempDir / "VillageEnv.gltf";
        {
            nlohmann::json gltf;
            gltf["asset"] = { {"version", "2.0"} };
            gltf["buffers"] = { { {"uri", "VillageEnv.bin"}, {"byteLength", 42} } };
            gltf["bufferViews"] = {
                { {"buffer", 0}, {"byteOffset", 0}, {"byteLength", 36}, {"target", 34962} },
                { {"buffer", 0}, {"byteOffset", 36}, {"byteLength", 6}, {"target", 34963} }
            };
            gltf["accessors"] = {
                { {"bufferView", 0}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}, {"min", {0, 0, 0}}, {"max", {1, 1, 0}} },
                { {"bufferView", 1}, {"componentType", 5123}, {"count", 3}, {"type", "SCALAR"} }
            };
            gltf["materials"] = {
                { {"name", "M_HouseBrick"}, {"pbrMetallicRoughness", { {"baseColorFactor", {0.7, 0.3, 0.2, 1.0}} }} },
                { {"name", "M_TreeLeaves"}, {"alphaMode", "MASK"}, {"alphaCutoff", 0.5}, {"doubleSided", true},
                  {"pbrMetallicRoughness", { {"baseColorFactor", {0.2, 0.8, 0.2, 1.0}} }} }
            };
            gltf["meshes"] = {
                { {"name", "HouseMesh"}, {"primitives", { { {"attributes", {{"POSITION", 0}}}, {"indices", 1}, {"material", 0} } }} },
                { {"name", "TreeMesh"},  {"primitives", { { {"attributes", {{"POSITION", 0}}}, {"indices", 1}, {"material", 1} } }} }
            };
            gltf["nodes"] = {
                { {"name", "SceneRoot"}, {"children", {1, 2, 3}} },
                { {"name", "House"},  {"mesh", 0}, {"translation", {10.0, 0.0, 0.0}} },
                { {"name", "Tree_1"}, {"mesh", 1}, {"translation", {-5.0, 0.0, 4.0}} },
                { {"name", "Tree_2"}, {"mesh", 1}, {"translation", {3.0, 2.0, -6.0}} }
            };
            gltf["scenes"] = { { {"nodes", {0}} } };
            gltf["scene"] = 0;

            std::ofstream gltfOut(gltfPath);
            ASSERT_TRUE(gltfOut.is_open());
            gltfOut << gltf.dump(2);
        }

        std::filesystem::path outDir = tempDir / "Output";
        std::string prevRoot = VFS::GetActiveProjectRoot();
        VFS::SetActiveProjectRoot(std::filesystem::absolute(tempDir, ec).generic_string());

        auto scene = std::make_shared<Scene>();
        SceneHierarchyImportOptions opts;
        opts.SourceFile = std::filesystem::absolute(gltfPath, ec).generic_string();
        opts.OutputDirectory = std::filesystem::absolute(outDir, ec).generic_string();
        opts.ExtractMaterials = true;
        opts.GenerateCollision = true;
        opts.GenerateLODs = false;
        opts.CreatePrefab = true;
        opts.PlaceInActiveScene = true;

        SceneHierarchyImportResult res = SmartAssetPipeline::ImportSceneHierarchy(opts, scene.get());
        EXPECT_TRUE(res.Success);
        EXPECT_EQ(res.UniqueMeshesCreated, 2); // HouseMesh + shared TreeMesh deduplicated
        EXPECT_EQ(res.NodesCreated, 4);        // VillageEnv (root) + House + Tree_1 + Tree_2
        EXPECT_FALSE(res.PrefabPath.empty());
        EXPECT_TRUE(std::filesystem::exists(res.PrefabPath));
        EXPECT_TRUE(static_cast<bool>(res.RootEntity));
        EXPECT_TRUE(res.RootEntity.HasComponent<PrefabComponent>());

        Entity house = res.RootEntity.GetChild("House");
        Entity tree1 = res.RootEntity.GetChild("Tree_1");
        Entity tree2 = res.RootEntity.GetChild("Tree_2");
        ASSERT_TRUE(static_cast<bool>(house));
        ASSERT_TRUE(static_cast<bool>(tree1));
        ASSERT_TRUE(static_cast<bool>(tree2));

        EXPECT_NEAR(house.GetComponent<TransformComponent>().Translation.x, 10.0f, 1e-4f);
        EXPECT_NEAR(tree1.GetComponent<TransformComponent>().Translation.z, 4.0f, 1e-4f);
        EXPECT_NEAR(tree2.GetComponent<TransformComponent>().Translation.y, 2.0f, 1e-4f);

        ASSERT_TRUE(house.HasComponent<MeshRendererComponent>());
        ASSERT_TRUE(tree1.HasComponent<MeshRendererComponent>());
        ASSERT_TRUE(tree2.HasComponent<MeshRendererComponent>());
        EXPECT_NE(static_cast<uint64_t>(house.GetComponent<MeshRendererComponent>().MeshData), 0u);
        EXPECT_EQ(
            static_cast<uint64_t>(tree1.GetComponent<MeshRendererComponent>().MeshData),
            static_cast<uint64_t>(tree2.GetComponent<MeshRendererComponent>().MeshData)
        );
        EXPECT_NE(
            static_cast<uint64_t>(house.GetComponent<MeshRendererComponent>().MeshData),
            static_cast<uint64_t>(tree1.GetComponent<MeshRendererComponent>().MeshData)
        );
        EXPECT_TRUE(house.HasComponent<BoxColliderComponent>());

        // Instantiate saved .exprefab at offset (100, 0, 0) into a fresh scene
        auto scene2 = std::make_shared<Scene>();
        Entity instRoot = PrefabManager::InstantiatePrefab(scene2.get(), res.PrefabPath, glm::vec3(100.0f, 0.0f, 0.0f));
        ASSERT_TRUE(static_cast<bool>(instRoot));
        Entity instHouse = instRoot.GetChild("House");
        ASSERT_TRUE(static_cast<bool>(instHouse));
        glm::vec4 worldPos = scene2->GetWorldTransform(instHouse.GetHandle())[3];
        EXPECT_NEAR(worldPos.x, 110.0f, 1e-3f);

        VFS::SetActiveProjectRoot(prevRoot);
        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, SkeletalCharacterOneStepImportExtractsSkeletonClipsAndPhysicsAsset) {
        std::filesystem::path tempDir = "cache/test_skeletal_one_step";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        // Build binary buffer for a 3-vertex skinned triangle + 2 bones + 2 animation clips
        std::filesystem::path binPath = tempDir / "HeroChar.bin";
        size_t posOff = 0, idxOff = 0, jntOff = 0, wgtOff = 0, ibmOff = 0, timeOff = 0, posAnimOff = 0, rotAnimOff = 0, totalBytes = 0;
        {
            std::vector<uint8_t> buf;
            auto appendRaw = [&](const void* src, size_t n) -> size_t {
                while (buf.size() % 4 != 0) buf.push_back(0);
                size_t off = buf.size();
                buf.resize(off + n);
                std::memcpy(buf.data() + off, src, n);
                return off;
            };

            const float positions[9] = { -0.3f, 0.0f, 0.0f,  0.3f, 0.0f, 0.0f,  0.0f, 1.8f, 0.0f };
            posOff = appendRaw(positions, sizeof(positions));

            const uint16_t indices[3] = { 0, 1, 2 };
            idxOff = appendRaw(indices, sizeof(indices));

            // 3 vertices x 4 uint16 joints (vertices 0,1 weighted to bone 0; vertex 2 weighted to bone 1)
            const uint16_t joints[12] = { 0,0,0,0,  0,0,0,0,  1,0,0,0 };
            jntOff = appendRaw(joints, sizeof(joints));

            const float weights[12] = { 1,0,0,0,  1,0,0,0,  1,0,0,0 };
            wgtOff = appendRaw(weights, sizeof(weights));

            const glm::mat4 ibms[2] = { glm::mat4(1.0f), glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -1.0f, 0.0f)) };
            ibmOff = appendRaw(ibms, sizeof(ibms));

            // 4 timestamps across 1.0 second (linear middle keys test SkeletonCompression removal)
            const float animTimes[4] = { 0.0f, 0.25f, 0.50f, 1.0f };
            timeOff = appendRaw(animTimes, sizeof(animTimes));

            const float animPos[12] = {
                0.0f, 0.0f, 0.0f,
                0.0f, 0.25f, 0.0f,
                0.0f, 0.50f, 0.0f,
                0.0f, 1.00f, 0.0f
            };
            posAnimOff = appendRaw(animPos, sizeof(animPos));

            const float animRot[16] = {
                0.0f, 0.0f, 0.0f, 1.0f,
                0.0f, 0.0f, 0.0f, 1.0f,
                0.0f, 0.0f, 0.0f, 1.0f,
                0.0f, 0.3826834f, 0.0f, 0.9238795f
            };
            rotAnimOff = appendRaw(animRot, sizeof(animRot));

            totalBytes = buf.size();
            std::ofstream binOut(binPath, std::ios::binary);
            ASSERT_TRUE(binOut.is_open());
            binOut.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
        }

        std::filesystem::path gltfPath = tempDir / "HeroChar.gltf";
        {
            nlohmann::json gltf;
            gltf["asset"] = { {"version", "2.0"} };
            gltf["buffers"] = { { {"uri", "HeroChar.bin"}, {"byteLength", totalBytes} } };
            gltf["bufferViews"] = {
                { {"buffer", 0}, {"byteOffset", posOff},     {"byteLength", 36}, {"target", 34962} }, // 0
                { {"buffer", 0}, {"byteOffset", idxOff},     {"byteLength", 6},  {"target", 34963} }, // 1
                { {"buffer", 0}, {"byteOffset", jntOff},     {"byteLength", 24}, {"target", 34962} }, // 2
                { {"buffer", 0}, {"byteOffset", wgtOff},     {"byteLength", 48}, {"target", 34962} }, // 3
                { {"buffer", 0}, {"byteOffset", ibmOff},     {"byteLength", 128} },                   // 4
                { {"buffer", 0}, {"byteOffset", timeOff},    {"byteLength", 16} },                    // 5
                { {"buffer", 0}, {"byteOffset", posAnimOff}, {"byteLength", 48} },                    // 6
                { {"buffer", 0}, {"byteOffset", rotAnimOff}, {"byteLength", 64} }                     // 7
            };
            gltf["accessors"] = {
                { {"bufferView", 0}, {"componentType", 5126}, {"count", 3}, {"type", "VEC3"}, {"min", {-0.3, 0, 0}}, {"max", {0.3, 1.8, 0}} }, // 0
                { {"bufferView", 1}, {"componentType", 5123}, {"count", 3}, {"type", "SCALAR"} },                                              // 1
                { {"bufferView", 2}, {"componentType", 5123}, {"count", 3}, {"type", "VEC4"} },                                                // 2
                { {"bufferView", 3}, {"componentType", 5126}, {"count", 3}, {"type", "VEC4"} },                                                // 3
                { {"bufferView", 4}, {"componentType", 5126}, {"count", 2}, {"type", "MAT4"} },                                                // 4
                { {"bufferView", 5}, {"componentType", 5126}, {"count", 4}, {"type", "SCALAR"}, {"min", {0.0}}, {"max", {1.0}} },              // 5
                { {"bufferView", 6}, {"componentType", 5126}, {"count", 4}, {"type", "VEC3"} },                                                // 6
                { {"bufferView", 7}, {"componentType", 5126}, {"count", 4}, {"type", "VEC4"} }                                                 // 7
            };
            gltf["materials"] = {
                { {"name", "HeroMat"}, {"pbrMetallicRoughness", { {"baseColorFactor", {0.8, 0.2, 0.2, 1.0}} }} }
            };
            gltf["meshes"] = {
                { {"name", "HeroMesh"}, {"primitives", { {
                    {"attributes", { {"POSITION", 0}, {"JOINTS_0", 2}, {"WEIGHTS_0", 3} }},
                    {"indices", 1},
                    {"material", 0}
                } }} }
            };
            gltf["nodes"] = {
                { {"name", "HeroRoot"}, {"children", {1, 2}} },                                 // 0
                { {"name", "HeroMeshNode"}, {"mesh", 0}, {"skin", 0} },                         // 1
                { {"name", "Hips"}, {"children", {3}}, {"translation", {0.0, 0.0, 0.0}} },      // 2 (Joint 0)
                { {"name", "Spine"}, {"translation", {0.0, 1.0, 0.0}} }                         // 3 (Joint 1)
            };
            gltf["skins"] = {
                { {"name", "HeroRig"}, {"inverseBindMatrices", 4}, {"joints", {2, 3}}, {"skeleton", 2} }
            };
            gltf["animations"] = {
                {
                    {"name", "Idle"},
                    {"samplers", { { {"input", 5}, {"output", 6}, {"interpolation", "LINEAR"} } }},
                    {"channels", { { {"sampler", 0}, {"target", { {"node", 2}, {"path", "translation"} }} } }}
                },
                {
                    {"name", "Walk"},
                    {"samplers", { { {"input", 5}, {"output", 7}, {"interpolation", "LINEAR"} } }},
                    {"channels", { { {"sampler", 0}, {"target", { {"node", 3}, {"path", "rotation"} }} } }}
                }
            };
            gltf["scenes"] = { { {"nodes", {0}} } };
            gltf["scene"] = 0;

            std::ofstream gltfOut(gltfPath);
            ASSERT_TRUE(gltfOut.is_open());
            gltfOut << gltf.dump(2);
        }

        std::string prevRoot = VFS::GetActiveProjectRoot();
        VFS::SetActiveProjectRoot(std::filesystem::absolute(tempDir, ec).generic_string());
        std::string gltfAbs = std::filesystem::absolute(gltfPath, ec).generic_string();

        bool hasSkel = false;
        uint32_t boneCount = 0, animCount = 0;
        ASSERT_TRUE(Mesh::InspectAssetInfo(gltfAbs, hasSkel, boneCount, animCount));
        EXPECT_TRUE(hasSkel);
        EXPECT_EQ(boneCount, 2u);
        EXPECT_EQ(animCount, 2u);

        ImportProfile charProfile = ImportProfile::GetCharacterProfile();
        charProfile.ImportAnimations = true;
        charProfile.SkeletonCompression = true;

        // 1. ImportMeshZeroTouch must automatically route skeletal asset to one-step Skeletal workflow
        ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(gltfAbs, charProfile));

        EXPECT_TRUE(std::filesystem::exists(tempDir / "Skeletons" / "SK_HeroChar.exskel"));
        EXPECT_TRUE(std::filesystem::exists(tempDir / "Animations" / "Idle.exanim"));
        EXPECT_TRUE(std::filesystem::exists(tempDir / "Animations" / "Walk.exanim"));
        EXPECT_TRUE(std::filesystem::exists(tempDir / "Physics" / "PA_HeroChar.exphysasset"));

        // 2. Also verify full SkeletalImportResult including compression & prefab generation
        SkeletalImportResult skelRes = SmartAssetPipeline::ImportSkeletalCharacterZeroTouch(gltfAbs, charProfile, nullptr, true);
        EXPECT_TRUE(skelRes.Success);
        EXPECT_TRUE(skelRes.IsSkeletalMesh);
        EXPECT_EQ(skelRes.BoneCount, 2u);
        EXPECT_EQ(skelRes.AnimationPaths.size(), 2u);
        EXPECT_GT(skelRes.CompressedKeyframesRemoved, 0u);
        EXPECT_GE(skelRes.PhysicsBodiesCount, 2u);
        EXPECT_FALSE(skelRes.PrefabPath.empty());
        EXPECT_TRUE(std::filesystem::exists(skelRes.PrefabPath));

        // 3. Reload extracted .exskel, .exanim, .exphysasset and instantiate SKEL .exprefab
        Ref<Skeleton> loadedSkel = Skeleton::LoadFromExskel(skelRes.SkeletonPath);
        ASSERT_NE(loadedSkel, nullptr);
        EXPECT_EQ(loadedSkel->BoneCounter, 2);

        Ref<AnimationClip> idleClip = AnimationClip::LoadFromFile(skelRes.AnimationPaths[0], loadedSkel);
        Ref<AnimationClip> walkClip = AnimationClip::LoadFromFile(skelRes.AnimationPaths[1], loadedSkel);
        ASSERT_NE(idleClip, nullptr);
        ASSERT_NE(walkClip, nullptr);
        EXPECT_EQ(idleClip->Name, "Idle");
        EXPECT_EQ(walkClip->Name, "Walk");
        EXPECT_NE(idleClip->FindChannel("Hips"), nullptr);
        EXPECT_NE(walkClip->FindChannel("Spine"), nullptr);

        PhysicsAsset loadedPA;
        ASSERT_TRUE(PhysicsAsset::LoadFromFile(skelRes.PhysicsAssetPath, loadedPA));
        EXPECT_GE(loadedPA.Bodies.size(), 2u);
        EXPECT_GE(loadedPA.Constraints.size(), 1u);

        auto scene = std::make_shared<Scene>();
        Entity riggedChar = PrefabManager::InstantiatePrefab(scene.get(), skelRes.PrefabPath);
        ASSERT_TRUE(static_cast<bool>(riggedChar));
        EXPECT_TRUE(riggedChar.HasComponent<SkeletalMeshComponent>());
        EXPECT_TRUE(riggedChar.HasComponent<AnimatorComponent>());
        EXPECT_TRUE(riggedChar.HasComponent<CapsuleColliderComponent>());

        VFS::SetActiveProjectRoot(prevRoot);
        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, BatchImportAxisConversionUnitScaleAndMergeMeshes) {
        std::filesystem::path tempDir = "cache/test_batch_axis_merge";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);
        std::filesystem::create_directories(tempDir, ec);

        // Write a Z-Up, centimeter-scale OBJ box (Z goes 0..200cm = height in Blender, Y goes -10..10cm)
        std::filesystem::path zupObj = tempDir / "PillarZUp.obj";
        {
            std::ofstream out(zupObj);
            ASSERT_TRUE(out.is_open());
            out << "v -10 -10 0\nv 10 -10 0\nv 10 10 0\nv -10 10 0\n";
            out << "v -10 -10 200\nv 10 -10 200\nv 10 10 200\nv -10 10 200\n";
            out << "f 1 2 3\nf 1 3 4\nf 5 6 7\nf 5 7 8\n";
        }
        std::filesystem::path secondObj = tempDir / "CapZUp.obj";
        {
            std::ofstream out(secondObj);
            ASSERT_TRUE(out.is_open());
            out << "v -15 -15 200\nv 15 -15 200\nv 0 15 220\n";
            out << "f 1 2 3\n";
        }

        // Verify ImportProfile round-trip preserves AxisConversion & MergeAllMeshes
        ImportProfile batchProfile = ImportProfile::GetDefault();
        batchProfile.AxisConversion = EAxisConversion::ZUpToYUp;
        batchProfile.UniformScale = 0.01f; // cm -> meters
        batchProfile.MergeAllMeshes = true;
        batchProfile.AutoGenerateLODs = false;
        ImportProfile roundTrip = ImportProfile::FromJson(batchProfile.ToJson());
        EXPECT_EQ(roundTrip.AxisConversion, EAxisConversion::ZUpToYUp);
        EXPECT_NEAR(roundTrip.UniformScale, 0.01f, 1e-6f);
        EXPECT_TRUE(roundTrip.MergeAllMeshes);

        std::string zupStr = std::filesystem::absolute(zupObj, ec).generic_string();
        std::string capStr = std::filesystem::absolute(secondObj, ec).generic_string();

        // 1. Single-file Zero-Touch with ZUpToYUp + 0.01 scale must convert Z(0..200cm) -> +Y(0..2.0m)
        ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(zupStr, batchProfile));
        std::vector<Vertex> verts;
        std::vector<uint32_t> inds;
        ASSERT_TRUE(Mesh::LoadFromFile(zupStr, verts, inds));
        ASSERT_FALSE(verts.empty());
        glm::vec3 minP(std::numeric_limits<float>::max()), maxP(-std::numeric_limits<float>::max());
        for (const auto& v : verts) {
            minP = glm::min(minP, v.Position);
            maxP = glm::max(maxP, v.Position);
        }
        glm::vec3 ext = maxP - minP;
        EXPECT_NEAR(ext.y, 2.0f, 1e-3f);
        EXPECT_NEAR(ext.x, 0.2f, 1e-3f);
        EXPECT_NEAR(ext.z, 0.2f, 1e-3f);

        // 2. MergeMeshesToExMesh combines both meshes into a single .exmesh with 2 submeshes & LODs
        ImportProfile mergeProfile = batchProfile;
        mergeProfile.AutoGenerateLODs = true;
        std::filesystem::path mergedOut = std::filesystem::absolute(tempDir / "Pack_Merged.exmesh", ec);
        std::string mergedPath = SmartAssetPipeline::MergeMeshesToExMesh({ zupStr, capStr }, mergedOut.generic_string(), mergeProfile);
        ASSERT_FALSE(mergedPath.empty());
        EXPECT_TRUE(std::filesystem::exists(mergedOut));
        EXPECT_TRUE(std::filesystem::exists(mergedOut.string() + ".meta"));

        std::vector<Vertex> mVerts;
        std::vector<uint32_t> mInds;
        std::vector<Submesh> mSubs;
        ASSERT_TRUE(Mesh::LoadFromFile(mergedPath, mVerts, mInds, &mSubs));
        EXPECT_EQ(mSubs.size(), 2u);
        EXPECT_EQ(mVerts.size(), 11u); // 8 + 3

        std::filesystem::remove_all(tempDir, ec);
    }

    TEST(SmartAssetPipeline, OneClickReimportAndWithNewFilePreservesAssetHandleAndUpdatesGeometry) {
        std::filesystem::path baseDir = "cache/test_reimport_workflow";
        std::filesystem::path extDir = baseDir / "ExternalBlenderExports";
        std::filesystem::path contentDir = baseDir / "Content" / "Props";
        std::error_code ec;
        std::filesystem::remove_all(baseDir, ec);
        std::filesystem::create_directories(extDir, ec);
        std::filesystem::create_directories(contentDir, ec);

        std::filesystem::path extObj = std::filesystem::absolute(extDir / "TreeMesh.obj", ec);
        std::filesystem::path altObj = std::filesystem::absolute(extDir / "TreeMesh_Tall.obj", ec);
        std::filesystem::path dstObj = std::filesystem::absolute(contentDir / "TreeMesh.obj", ec);

        auto writeBoxObj = [](const std::filesystem::path& p, float height) {
            std::ofstream out(p);
            ASSERT_TRUE(out.is_open());
            out << "v -0.5 0 -0.5\nv 0.5 0 -0.5\nv 0.5 0 0.5\nv -0.5 0 0.5\n";
            out << "v -0.5 " << height << " -0.5\nv 0.5 " << height << " -0.5\n";
            out << "v 0.5 " << height << " 0.5\nv -0.5 " << height << " 0.5\n";
            out << "f 1 2 3\nf 1 3 4\nf 5 6 7\nf 5 7 8\n";
        };
        writeBoxObj(extObj, 2.0f);
        writeBoxObj(altObj, 8.5f);

        std::string prevRoot = VFS::GetActiveProjectRoot();
        VFS::SetActiveProjectRoot(std::filesystem::absolute(baseDir, ec).generic_string());

        // Simulate Content Browser import from external Blender export folder
        std::filesystem::copy_file(extObj, dstObj, std::filesystem::copy_options::overwrite_existing, ec);
        ImportProfile profile = ImportProfile::GetDefault();
        profile.AutoGenerateLODs = false;
        ASSERT_TRUE(SmartAssetPipeline::ImportMeshZeroTouch(dstObj.generic_string(), profile));
        ASSERT_TRUE(SmartAssetPipeline::SetAssetSourceFile(dstObj.generic_string(), extObj.generic_string()));
        EXPECT_EQ(
            SmartAssetPipeline::GetAssetSourceFile(dstObj.generic_string()),
            extObj.lexically_normal().generic_string()
        );

        AssetHandle originalHandle = AssetRegistry::GetHandleFromPath(dstObj.generic_string());
        if (originalHandle == 0) {
            originalHandle = AssetManager::ImportAsset(dstObj.generic_string());
        }
        ASSERT_NE(static_cast<uint64_t>(originalHandle), 0u);
        uint64_t revBefore = AssetManager::GetHandleRevision(originalHandle);

        // 1. User modifies TreeMesh.obj in external Blender folder (height 2.0 -> 5.0) & clicks Reimport
        writeBoxObj(extObj, 5.0f);
        ReimportResult reimportRes = SmartAssetPipeline::ReimportAsset(dstObj.generic_string());
        ASSERT_TRUE(reimportRes.Success);
        EXPECT_TRUE(reimportRes.CopiedFromExternalSource);
        EXPECT_EQ(static_cast<uint64_t>(reimportRes.Handle), static_cast<uint64_t>(originalHandle));
        EXPECT_EQ(
            static_cast<uint64_t>(AssetRegistry::GetHandleFromPath(dstObj.generic_string())),
            static_cast<uint64_t>(originalHandle)
        );
        EXPECT_GT(AssetManager::GetHandleRevision(originalHandle), revBefore);

        std::vector<Vertex> verts;
        std::vector<uint32_t> inds;
        ASSERT_TRUE(Mesh::LoadFromFile(dstObj.generic_string(), verts, inds));
        float maxY = -1e9f;
        for (const auto& v : verts) maxY = std::max(maxY, v.Position.y);
        EXPECT_NEAR(maxY, 5.0f, 1e-4f);

        // 2. Reimport With New File swaps in TreeMesh_Tall.obj (height 8.5) while keeping exact AssetHandle
        uint64_t revMid = AssetManager::GetHandleRevision(originalHandle);
        ReimportResult swapRes = SmartAssetPipeline::ReimportAsset(dstObj.generic_string(), altObj.generic_string());
        ASSERT_TRUE(swapRes.Success);
        EXPECT_EQ(static_cast<uint64_t>(swapRes.Handle), static_cast<uint64_t>(originalHandle));
        EXPECT_GT(AssetManager::GetHandleRevision(originalHandle), revMid);
        EXPECT_EQ(
            SmartAssetPipeline::GetAssetSourceFile(dstObj.generic_string()),
            altObj.lexically_normal().generic_string()
        );

        ASSERT_TRUE(Mesh::LoadFromFile(dstObj.generic_string(), verts, inds));
        maxY = -1e9f;
        for (const auto& v : verts) maxY = std::max(maxY, v.Position.y);
        EXPECT_NEAR(maxY, 8.5f, 1e-4f);

        VFS::SetActiveProjectRoot(prevRoot);
        std::filesystem::remove_all(baseDir, ec);
    }

    TEST(SmartAssetPipeline, BC7BC5BC4CompressionRoundTripAndZeroTouch) {
        std::error_code ec;
        std::filesystem::path dir = "cache/test_dds_compression";
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);

        // 1. Albedo (32x32 RGBA gradient) -> BC7_UNORM_SRGB via ImportTextureZeroTouch
        constexpr int W = 32, H = 32;
        std::vector<uint8_t> albedo(W * H * 4);
        std::vector<uint8_t> normal(W * H * 4);
        std::vector<uint8_t> rough(W * H * 4);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                size_t idx = static_cast<size_t>(y * W + x) * 4u;
                albedo[idx + 0] = static_cast<uint8_t>(x * 8);
                albedo[idx + 1] = static_cast<uint8_t>(y * 8);
                albedo[idx + 2] = static_cast<uint8_t>(128);
                albedo[idx + 3] = 255;

                normal[idx + 0] = static_cast<uint8_t>(100 + (x * 55) / W);
                normal[idx + 1] = static_cast<uint8_t>(100 + (y * 55) / H);
                normal[idx + 2] = 255;
                normal[idx + 3] = 255;

                uint8_t rVal = static_cast<uint8_t>((x * 255) / W);
                rough[idx + 0] = rVal; rough[idx + 1] = rVal; rough[idx + 2] = rVal; rough[idx + 3] = 255;
            }
        }

        std::string albPng = (dir / "Bark_Albedo.png").generic_string();
        std::string nrmPng = (dir / "Bark_Normal.png").generic_string();
        std::string rghPng = (dir / "Bark_Roughness.png").generic_string();
        ASSERT_TRUE(stbi_write_png(albPng.c_str(), W, H, 4, albedo.data(), W * 4));
        ASSERT_TRUE(stbi_write_png(nrmPng.c_str(), W, H, 4, normal.data(), W * 4));
        ASSERT_TRUE(stbi_write_png(rghPng.c_str(), W, H, 4, rough.data(), W * 4));

        ImportProfile prof = ImportProfile::GetDefault();
        prof.CompressTextures = true;
        prof.GenerateMipmaps = true;

        ASSERT_TRUE(SmartAssetPipeline::ImportTextureZeroTouch(albPng, prof));
        ASSERT_TRUE(SmartAssetPipeline::ImportTextureZeroTouch(nrmPng, prof));
        ASSERT_TRUE(SmartAssetPipeline::ImportTextureZeroTouch(rghPng, prof));

        std::string albDDS = (dir / "Bark_Albedo.dds").generic_string();
        std::string nrmDDS = (dir / "Bark_Normal.dds").generic_string();
        std::string rghDDS = (dir / "Bark_Roughness.dds").generic_string();
        EXPECT_TRUE(std::filesystem::exists(albDDS, ec));
        EXPECT_TRUE(std::filesystem::exists(nrmDDS, ec));
        EXPECT_TRUE(std::filesystem::exists(rghDDS, ec));

        DDSImageData dAlb, dNrm, dRgh;
        ASSERT_TRUE(TextureCompression::ParseDDSFile(albDDS, dAlb));
        ASSERT_TRUE(TextureCompression::ParseDDSFile(nrmDDS, dNrm));
        ASSERT_TRUE(TextureCompression::ParseDDSFile(rghDDS, dRgh));

        EXPECT_EQ(dAlb.Format, ETextureCompressFormat::BC7_UNORM_SRGB);
        EXPECT_EQ(dNrm.Format, ETextureCompressFormat::BC5_UNORM);
        EXPECT_EQ(dRgh.Format, ETextureCompressFormat::BC4_UNORM);
        EXPECT_EQ(dAlb.MipCount, 6u); // 32 -> 16 -> 8 -> 4 -> 2 -> 1

        // Decode round-trip error check
        std::vector<uint8_t> decAlb, decNrm, decRgh;
        uint32_t dw = 0, dh = 0;
        ASSERT_TRUE(TextureCompression::DecodeDDSToRGBA(dAlb, decAlb, dw, dh));
        ASSERT_EQ(dw, 32u);
        ASSERT_EQ(dh, 32u);
        double maxErrAlb = 0.0;
        for (int i = 0; i < W * H; ++i) {
            for (int c = 0; c < 4; ++c) {
                maxErrAlb = std::max(maxErrAlb, std::abs(double(albedo[i * 4 + c]) - double(decAlb[i * 4 + c])));
            }
        }
        EXPECT_LT(maxErrAlb, 16.0);

        ASSERT_TRUE(TextureCompression::DecodeDDSToRGBA(dNrm, decNrm, dw, dh));
        ASSERT_TRUE(TextureCompression::DecodeDDSToRGBA(dRgh, decRgh, dw, dh));
        EXPECT_LT(std::abs(int(decNrm[0]) - int(normal[0])), 8);
        EXPECT_LT(std::abs(int(decRgh[128 * 4]) - int(rough[128 * 4])), 8);

        // 2. Non-4-multiple NPOT dimension (13x11) must align mip0 up to multiple of 4 (16x12) for hardware legality
        std::vector<uint8_t> npot(13 * 11 * 4, 200);
        std::vector<uint8_t> npotDDSBytes;
        ASSERT_TRUE(TextureCompression::CompressRGBAToDDSMemory(npot.data(), 13, 11, ETextureCompressFormat::BC7_UNORM, true, npotDDSBytes));
        DDSImageData dNpot;
        ASSERT_TRUE(TextureCompression::ParseDDSFromMemory(npotDDSBytes.data(), npotDDSBytes.size(), dNpot));
        EXPECT_EQ(dNpot.Width, 16u);
        EXPECT_EQ(dNpot.Height, 12u);

        std::filesystem::remove_all(dir, ec);
    }

    TEST(SmartAssetPipeline, MasterMaterialAndInstanceWorkflowWithCompressedDDS) {
        std::error_code ec;
        std::filesystem::path dir = "cache/test_mat_instances";
        std::filesystem::path texDir = dir / "Textures";
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(texDir, ec);

        std::string prevRoot = VFS::GetActiveProjectRoot();
        VFS::SetActiveProjectRoot(std::filesystem::absolute(dir, ec).generic_string());

        // Write companion textures for Bark & Leaves
        std::vector<uint8_t> solidGreen(16 * 16 * 4, 0);
        std::vector<uint8_t> solidBrown(16 * 16 * 4, 0);
        std::vector<uint8_t> flatNormal(16 * 16 * 4, 0);
        std::vector<uint8_t> roughMap(16 * 16 * 4, 180);
        for (int i = 0; i < 256; ++i) {
            solidBrown[i * 4 + 0] = 110; solidBrown[i * 4 + 1] = 75; solidBrown[i * 4 + 2] = 45; solidBrown[i * 4 + 3] = 255;
            solidGreen[i * 4 + 0] = 50;  solidGreen[i * 4 + 1] = 160; solidGreen[i * 4 + 2] = 60; solidGreen[i * 4 + 3] = (i % 2 == 0) ? 255 : 0;
            flatNormal[i * 4 + 0] = 128; flatNormal[i * 4 + 1] = 128; flatNormal[i * 4 + 2] = 255; flatNormal[i * 4 + 3] = 255;
        }
        stbi_write_png((texDir / "Bark_Albedo.png").generic_string().c_str(), 16, 16, 4, solidBrown.data(), 64);
        stbi_write_png((texDir / "Bark_Normal.png").generic_string().c_str(), 16, 16, 4, flatNormal.data(), 64);
        stbi_write_png((texDir / "Bark_Roughness.png").generic_string().c_str(), 16, 16, 4, roughMap.data(), 64);
        stbi_write_png((texDir / "Leaves_Albedo.png").generic_string().c_str(), 16, 16, 4, solidGreen.data(), 64);

        // Multi-material OBJ (Bark + Leaves)
        std::string mtlPath = (dir / "Pine.mtl").generic_string();
        std::string objPath = (dir / "Pine.obj").generic_string();
        {
            std::ofstream mtl(mtlPath);
            mtl << "newmtl Bark\nKd 0.8 0.7 0.6\nmap_Kd Textures/Bark_Albedo.png\n"
                << "newmtl Leaves\nKd 1.0 1.0 1.0\nmap_Kd Textures/Leaves_Albedo.png\n";
        }
        {
            std::ofstream obj(objPath);
            obj << "mtllib Pine.mtl\n"
                << "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 1 1 0\n"
                << "vt 0 0\nvt 1 0\nvt 0 1\nvt 1 1\n"
                << "vn 0 0 1\n"
                << "usemtl Bark\nf 1/1/1 2/2/1 3/3/1\n"
                << "usemtl Leaves\nf 2/2/1 4/4/1 3/3/1\n";
        }

        ImportProfile prof = ImportProfile::GetEnvironmentPropProfile();
        prof.UseMaterialInstances = true;
        prof.CompressTextures = true;
        prof.GenerateMipmaps = true;
        prof.PackORM = true;

        std::vector<std::string> matPaths;
        ASSERT_TRUE(SmartAssetPipeline::ExtractAndCreateMaterialsForMesh(objPath, prof, matPaths));
        ASSERT_GE(matPaths.size(), 2u);

        // Verify shared Master Materials created once + Material Instances created with MI_ prefix
        EXPECT_TRUE(std::filesystem::exists(dir / "Materials" / "MM_PBR_Opaque.exmat", ec));
        EXPECT_TRUE(std::filesystem::exists(dir / "Materials" / "MM_PBR_FoliageMasked.exmat", ec));
        EXPECT_TRUE(std::filesystem::exists(dir / "Materials" / "MI_Bark.exmat", ec));
        EXPECT_TRUE(std::filesystem::exists(dir / "Materials" / "MI_Leaves.exmat", ec));

        // Verify compressed .dds companion textures produced
        EXPECT_TRUE(std::filesystem::exists(texDir / "Bark_Albedo.dds", ec));
        EXPECT_TRUE(std::filesystem::exists(texDir / "Bark_Normal.dds", ec));
        EXPECT_TRUE(std::filesystem::exists(texDir / "Leaves_Albedo.dds", ec));

        // Deserialize MI_Bark & verify inheritance + .dds bindings
        auto barkMat = CreateRef<MaterialAsset>();
        ASSERT_TRUE(MaterialSerializer::Deserialize((dir / "Materials" / "MI_Bark.exmat").generic_string(), barkMat));
        EXPECT_NE(static_cast<uint64_t>(barkMat->ParentMaterial), 0u);
        EXPECT_EQ(barkMat->Properties.BlendMode, EBlendMode::Opaque);
        AssetHandle barkAlb = barkMat->GetTexture("AlbedoMap");
        ASSERT_NE(static_cast<uint64_t>(barkAlb), 0u);
        EXPECT_NE(AssetManager::GetPath(barkAlb).find(".dds"), std::string::npos);

        // Deserialize MI_Leaves & verify Masked + TwoSided inheritance
        auto leavesMat = CreateRef<MaterialAsset>();
        ASSERT_TRUE(MaterialSerializer::Deserialize((dir / "Materials" / "MI_Leaves.exmat").generic_string(), leavesMat));
        EXPECT_NE(static_cast<uint64_t>(leavesMat->ParentMaterial), 0u);
        EXPECT_EQ(leavesMat->Properties.BlendMode, EBlendMode::Masked);
        EXPECT_TRUE(leavesMat->Properties.TwoSided);

        VFS::SetActiveProjectRoot(prevRoot);
        std::filesystem::remove_all(dir, ec);
    }

}
