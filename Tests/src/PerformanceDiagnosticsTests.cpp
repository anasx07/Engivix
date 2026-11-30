#include <gtest/gtest.h>
#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/SceneManager.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>

namespace Engivix {

    class PerformanceDiagnosticsTests : public ::testing::Test {
    protected:
        void SetUp() override {
            AssetManager::Clear();
            PerformanceDiagnosticsManager::Get().ClearAlerts();
            PerformanceDiagnosticsManager::Get().SetEnabled(true);
            PerformanceDiagnosticsManager::Get().SetMeshHighPolyThreshold(50000);
            PerformanceDiagnosticsManager::Get().SetTextureNoMipmapVramThresholdMB(32);
            PerformanceDiagnosticsManager::Get().SetBlueprintTickHeavyNodeThreshold(8);
        }

        void TearDown() override {
            AssetManager::Clear();
            PerformanceDiagnosticsManager::Get().ClearAlerts();
        }
    };

    TEST_F(PerformanceDiagnosticsTests, TextureMissingMipmapsDetection) {
        // 1. Create a large 8K x 4K texture consuming 128MB VRAM with no mipmaps
        auto tex = CreateRef<Texture2D>(8192, 4096);
        tex->SetPath("assets/textures/Ground_8k.png");
        tex->SetMipLevels(1); // Explicitly 1 mip level (no mipmaps)

        AssetHandle handle = 10001;
        AssetManager::AddAssetToCache(handle, tex);

        auto alerts = PerformanceDiagnosticsManager::Get().ScanTextures();
        ASSERT_GE(alerts.size(), 1);

        bool found = false;
        for (const auto& alert : alerts) {
            if (alert.Category == DiagnosticCategory::Texture) {
                EXPECT_EQ(alert.Severity, DiagnosticSeverity::Critical);
                EXPECT_EQ(alert.Title, "Texture Missing Mipmaps");
                // Exact message requested by the user
                EXPECT_EQ(alert.Message, "Warning: Texture 'Ground_8k.png' has no mipmaps and consumes 128MB.");
                EXPECT_FALSE(alert.SuggestedFix.empty());
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found);
    }


    TEST_F(PerformanceDiagnosticsTests, TextureEnableMipmapsAutoFixAndMetaPersistence) {
        std::string texPath = "assets/textures/Ground_8k_Test.png";
        std::string metaPath = texPath + ".meta";
        std::error_code ec;
        std::filesystem::remove(metaPath, ec);

        auto tex = CreateRef<Texture2D>(8192, 4096);
        tex->SetPath(texPath);
        tex->SetMipLevels(1); // No mipmaps

        AssetHandle handle = 10099;
        AssetManager::AddAssetToCache(handle, tex);

        auto alerts = PerformanceDiagnosticsManager::Get().ScanTextures();
        ASSERT_GE(alerts.size(), 1);

        std::string mipAlertId;
        for (const auto& alert : alerts) {
            if (alert.FixActionLabel == "Enable Mipmaps" && alert.AssetPath == texPath) {
                mipAlertId = alert.Id;
                break;
            }
        }
        ASSERT_FALSE(mipAlertId.empty());

        SceneManager sm;
        bool fixed = PerformanceDiagnosticsManager::Get().ExecuteFix(mipAlertId, sm);
        EXPECT_TRUE(fixed);

        // Verify mip levels were computed (> 1)
        EXPECT_GT(tex->GetMipLevels(), 1u);

        // Verify .meta file was generated with GenerateMipmaps: true
        EXPECT_TRUE(std::filesystem::exists(metaPath, ec));
        std::ifstream inFile(metaPath);
        ASSERT_TRUE(inFile.is_open());
        nlohmann::json metaJson;
        inFile >> metaJson;
        EXPECT_TRUE(metaJson.contains("GenerateMipmaps"));
        EXPECT_TRUE(metaJson["GenerateMipmaps"].get<bool>());

        inFile.close();
        std::filesystem::remove(metaPath, ec);
    }

    TEST_F(PerformanceDiagnosticsTests, HighPolyMeshMissingLODsDetection) {
        auto scene = std::make_shared<Scene>();
        Entity entity = scene->CreateEntity("Tree_HighPoly");

        // Create 150,000 vertices with no LODs
        std::vector<Vertex> verts(150000);
        std::vector<uint32_t> indices(300);
        auto mesh = CreateRef<Mesh>("assets/models/Tree_HighPoly.obj", verts, indices);

        EXPECT_EQ(mesh->GetVertexCount(), 150000);

        auto& mrc = entity.AddComponent<MeshRendererComponent>();
        mrc.MeshCached = mesh;
        mrc.MeshData = 10002;
        mrc.LODMeshes.clear(); // No LODs

        auto alerts = PerformanceDiagnosticsManager::Get().ScanMeshes(scene.get());
        ASSERT_EQ(alerts.size(), 1);

        const auto& alert = alerts[0];
        EXPECT_EQ(alert.Category, DiagnosticCategory::Mesh);
        EXPECT_EQ(alert.Severity, DiagnosticSeverity::Critical); // >= 100,000 vertices
        EXPECT_EQ(alert.Title, "High-Poly Mesh Missing LODs");
        // Exact message requested by the user
        EXPECT_EQ(alert.Message, "Warning: Mesh 'Tree_HighPoly' has 150,000 vertices and no LODs.");
        EXPECT_TRUE(alert.HasFixAction);
        EXPECT_EQ(alert.FixActionLabel, "Auto-Generate LODs");
    }

    TEST_F(PerformanceDiagnosticsTests, BlueprintHeavyLogicOnTickDetection) {
        auto bp = CreateRef<BlueprintAsset>();
        bp->BlueprintName = "Player";

        // Create an event_tick node linked to a loop node
        RuntimeNode tickNode;
        tickNode.Id = "event_tick";
        tickNode.NodeType = "event_tick";
        tickNode.Title = "Event Tick";

        RuntimeNode loopNode;
        loopNode.Id = "while_loop";
        loopNode.NodeType = "while_loop";
        loopNode.Title = "While Loop";

        RuntimePin execOut;
        execOut.Name = Pins::Exec;
        execOut.Type = Pins::Exec;
        execOut.Links.push_back({ "while_loop", Pins::Exec });
        tickNode.OutputPins.push_back(execOut);

        bp->GeneratedClass->MainGraph->Nodes["event_tick"] = tickNode;
        bp->GeneratedClass->MainGraph->Nodes["while_loop"] = loopNode;

        AssetHandle handle = 10003;
        AssetManager::AddAssetToCache(handle, bp);

        auto alerts = PerformanceDiagnosticsManager::Get().ScanBlueprints(nullptr);
        ASSERT_GE(alerts.size(), 1);

        bool found = false;
        for (const auto& alert : alerts) {
            if (alert.Category == DiagnosticCategory::Blueprint) {
                EXPECT_EQ(alert.Severity, DiagnosticSeverity::Warning);
                EXPECT_EQ(alert.Title, "Heavy Logic on Tick");
                // Exact message requested by the user
                EXPECT_EQ(alert.Message, "Warning: Blueprint 'Player' is running heavy logic on Tick.");
                EXPECT_FALSE(alert.SuggestedFix.empty());
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found);
    }


    TEST_F(PerformanceDiagnosticsTests, BlueprintDeepGraphOnTickDetection) {
        auto bp = CreateRef<BlueprintAsset>();
        bp->BlueprintName = "Player";

        // Create a chain of 10 nodes linked via execution flow from Tick
        RuntimeNode tickNode;
        tickNode.Id = "node_0";
        tickNode.NodeType = "event_tick";
        tickNode.Title = "Event Tick";

        RuntimePin tickExec;
        tickExec.Name = Pins::Exec;
        tickExec.Links.push_back({ "node_1", Pins::Exec });
        tickNode.OutputPins.push_back(tickExec);
        bp->GeneratedClass->MainGraph->Nodes["node_0"] = tickNode;

        for (int i = 1; i <= 9; ++i) {
            RuntimeNode n;
            n.Id = "node_" + std::to_string(i);
            n.NodeType = "math_add";
            if (i < 9) {
                RuntimePin outPin;
                outPin.Name = Pins::Exec;
                outPin.Links.push_back({ "node_" + std::to_string(i + 1), Pins::Exec });
                n.OutputPins.push_back(outPin);
            }
            bp->GeneratedClass->MainGraph->Nodes[n.Id] = n;
        }

        AssetHandle handle = 10004;
        AssetManager::AddAssetToCache(handle, bp);

        auto alerts = PerformanceDiagnosticsManager::Get().ScanBlueprints(nullptr);
        ASSERT_GE(alerts.size(), 1);
        EXPECT_EQ(alerts[0].Message, "Warning: Blueprint 'Player' is running heavy logic on Tick.");
    }

    TEST_F(PerformanceDiagnosticsTests, CleanStateNoAlerts) {
        auto scene = std::make_shared<Scene>();
        Entity entity = scene->CreateEntity("LowPolyBox");

        // Small 24-vertex box
        std::vector<Vertex> verts(24);
        std::vector<uint32_t> indices(36);
        auto mesh = CreateRef<Mesh>("assets/models/Box.obj", verts, indices);

        auto& mrc = entity.AddComponent<MeshRendererComponent>();
        mrc.MeshCached = mesh;
        mrc.MeshData = 10005;

        // Texture with full mipmap chain
        auto tex = CreateRef<Texture2D>(512, 512);
        tex->SetPath("assets/textures/Box_Albedo.png");
        tex->SetMipLevels(10);
        AssetManager::AddAssetToCache(10006, tex);

        // Simple Blueprint without tick
        auto bp = CreateRef<BlueprintAsset>();
        bp->BlueprintName = "SimpleBP";
        RuntimeNode beginPlay;
        beginPlay.Id = "begin_play";
        beginPlay.NodeType = "event_begin_play";
        bp->GeneratedClass->MainGraph->Nodes["begin_play"] = beginPlay;
        AssetManager::AddAssetToCache(10007, bp);

        SceneManager sceneMgr;
        sceneMgr.SetActiveScene(scene);

        PerformanceDiagnosticsManager::Get().RunDiagnostics(sceneMgr);

        EXPECT_FALSE(PerformanceDiagnosticsManager::Get().HasAlerts());
        EXPECT_EQ(PerformanceDiagnosticsManager::Get().GetTotalAlertCount(), 0);
        EXPECT_EQ(PerformanceDiagnosticsManager::Get().GetWarningCount(), 0);
        EXPECT_EQ(PerformanceDiagnosticsManager::Get().GetCriticalCount(), 0);
    }

    TEST_F(PerformanceDiagnosticsTests, DenseMeshClusterDetectionAndAutoMerge) {
        auto scene = std::make_shared<Scene>();

        // Create 12 small static meshes in close proximity
        for (int i = 0; i < 12; ++i) {
            Entity e = scene->CreateEntity("SmallProp_" + std::to_string(i));
            auto& tf = e.GetComponent<TransformComponent>();
            tf.Translation = glm::vec3(i * 0.5f, 0.0f, 0.0f);

            std::vector<Vertex> verts(8);
            std::vector<uint32_t> indices = { 0, 1, 2, 2, 3, 0 };
            auto mesh = CreateRef<Mesh>("prop_" + std::to_string(i) + ".obj", verts, indices);

            auto& mrc = e.AddComponent<MeshRendererComponent>();
            mrc.MeshCached = mesh;
        }

        PerformanceDiagnosticsManager::Get().SetDenseMeshClusterThreshold(10);
        auto alerts = PerformanceDiagnosticsManager::Get().ScanDenseMeshClusters(scene.get());
        ASSERT_EQ(alerts.size(), 1);

        const auto& alert = alerts[0];
        EXPECT_EQ(alert.Category, DiagnosticCategory::Mesh);
        EXPECT_EQ(alert.Title, "Dense Static Mesh Cluster");
        EXPECT_TRUE(alert.HasFixAction);
        EXPECT_EQ(alert.FixActionLabel, "Merge Meshes");

        // Execute Fix on the cluster
        SceneManager sm;
        sm.SetActiveScene(scene);
        bool fixed = PerformanceDiagnosticsManager::Get().ExecuteFix(alert.Id, sm);
        EXPECT_TRUE(fixed);

        // After merge, individual props are combined into a single merged mesh actor
        auto afterAlerts = PerformanceDiagnosticsManager::Get().ScanDenseMeshClusters(scene.get());
        EXPECT_EQ(afterAlerts.size(), 0);
    }

    TEST_F(PerformanceDiagnosticsTests, ExcessiveShadowLightsDetectionAndOptimization) {
        auto scene = std::make_shared<Scene>();

        // Create 8 point lights casting shadows
        for (int i = 0; i < 8; ++i) {
            Entity e = scene->CreateEntity("PointLight_" + std::to_string(i));
            auto& pl = e.AddComponent<PointLightComponent>();
            pl.Intensity = 5.0f + (float)i;
            pl.Radius = 10.0f;
            pl.CastShadows = true;
        }

        auto alerts = PerformanceDiagnosticsManager::Get().ScanSceneLighting(scene.get());
        ASSERT_EQ(alerts.size(), 1);

        const auto& alert = alerts[0];
        EXPECT_EQ(alert.Category, DiagnosticCategory::Lighting);
        EXPECT_EQ(alert.Title, "Excessive Shadow-Casting Point Lights");
        EXPECT_TRUE(alert.HasFixAction);
        EXPECT_EQ(alert.FixActionLabel, "Optimize Shadow Lights");

        // Optimize shadows
        SceneManager sm;
        sm.SetActiveScene(scene);
        bool fixed = PerformanceDiagnosticsManager::Get().ExecuteFix(alert.Id, sm);
        EXPECT_TRUE(fixed);

        // Verify only top 2 key lights retain shadows
        uint32_t remainingShadowLights = 0;
        auto view = scene->GetRegistry().view<PointLightComponent>();
        for (auto entityID : view) {
            if (view.get<PointLightComponent>(entityID).CastShadows) remainingShadowLights++;
        }
        EXPECT_EQ(remainingShadowLights, 2);

        // Re-scanning should show no shadow alerts
        auto afterAlerts = PerformanceDiagnosticsManager::Get().ScanSceneLighting(scene.get());
        EXPECT_EQ(afterAlerts.size(), 0);
    }

    TEST_F(PerformanceDiagnosticsTests, OversizedTextureDetectionAndCompression) {
        // Create 4K texture (4096 x 4096)
        auto tex4k = CreateRef<Texture2D>(4096, 4096);
        tex4k->SetPath("assets/textures/Albedo_4K.png");
        tex4k->SetMipLevels(12);

        AssetHandle handle = 20001;
        AssetManager::AddAssetToCache(handle, tex4k);

        auto alerts = PerformanceDiagnosticsManager::Get().ScanTextures();
        ASSERT_GE(alerts.size(), 1);

        bool found = false;
        std::string alertId;
        for (const auto& a : alerts) {
            if (a.Id.find("tex_oversized_") != std::string::npos) {
                EXPECT_EQ(a.Severity, DiagnosticSeverity::Critical);
                EXPECT_TRUE(a.HasFixAction);
                EXPECT_EQ(a.FixActionLabel, "Compress to 1K");
                alertId = a.Id;
                found = true;
                break;
            }
        }
        EXPECT_TRUE(found);

        // Execute Fix: downscale to 1K
        SceneManager sm;
        bool fixed = PerformanceDiagnosticsManager::Get().ExecuteFix(alertId, sm);
        EXPECT_TRUE(fixed);

        EXPECT_EQ(tex4k->GetWidth(), 1024);
        EXPECT_EQ(tex4k->GetHeight(), 1024);

        std::string metaPath = "assets/textures/Albedo_4K.png.meta";
        std::error_code ec;
        EXPECT_TRUE(std::filesystem::exists(metaPath, ec));
        std::ifstream inFile(metaPath);
        ASSERT_TRUE(inFile.is_open());
        nlohmann::json metaJson;
        inFile >> metaJson;
        EXPECT_TRUE(metaJson.contains("MaxResolution"));
        EXPECT_EQ(metaJson["MaxResolution"].get<int>(), 1024);
        EXPECT_TRUE(metaJson.contains("Compress"));
        EXPECT_TRUE(metaJson["Compress"].get<bool>());
        inFile.close();
        std::filesystem::remove(metaPath, ec);
    }

    TEST_F(PerformanceDiagnosticsTests, FixAllFPSIssuesMasterOneClick) {
        auto scene = std::make_shared<Scene>();

        // 1. Add 6 shadow casting lights
        for (int i = 0; i < 6; ++i) {
            Entity e = scene->CreateEntity("Light_" + std::to_string(i));
            auto& pl = e.AddComponent<PointLightComponent>();
            pl.Intensity = 10.0f;
            pl.Radius = 10.0f;
            pl.CastShadows = true;
        }

        // 2. Add 4K texture
        auto tex4k = CreateRef<Texture2D>(4096, 4096);
        tex4k->SetPath("assets/textures/Wood_4K.png");
        tex4k->SetMipLevels(12);
        AssetManager::AddAssetToCache(20002, tex4k);

        SceneManager sm;
        sm.SetActiveScene(scene);

        PerformanceDiagnosticsManager::Get().RunDiagnostics(sm);
        EXPECT_GE(PerformanceDiagnosticsManager::Get().GetTotalAlertCount(), 2);

        // Click master [Fix My FPS]
        uint32_t fixedCount = PerformanceDiagnosticsManager::Get().FixAllFPSIssues(sm);
        EXPECT_GE(fixedCount, 2);

        // Verify texture was downscaled to 1K
        EXPECT_EQ(tex4k->GetWidth(), 1024);
        EXPECT_EQ(tex4k->GetHeight(), 1024);

        // Verify point lights were optimized to 2
        uint32_t activeShadows = 0;
        auto view = scene->GetRegistry().view<PointLightComponent>();
        for (auto entityID : view) {
            if (view.get<PointLightComponent>(entityID).CastShadows) activeShadows++;
        }
        EXPECT_EQ(activeShadows, 2);
    }

    TEST_F(PerformanceDiagnosticsTests, GPUProfilerPassesAndVRAMBreakdown) {
        auto& profiler = GPUProfiler::Get();
        profiler.Initialize();
        profiler.BeginFrame();

        profiler.BeginPass("ShadowCSM");
        profiler.EndPass("ShadowCSM");

        profiler.BeginPass("GeometryPass");
        profiler.EndPass("GeometryPass");

        profiler.BeginPass("DeferredLighting");
        profiler.EndPass("DeferredLighting");

        profiler.EndFrame();

        auto passes = profiler.GetPasses();
        EXPECT_GE(passes.size(), 3);

        float totalGpuMs = profiler.GetTotalGPUTimeMs();
        EXPECT_GT(totalGpuMs, 0.0f);

        auto vram = profiler.GetVRAMBreakdown();
        EXPECT_GT(vram.DedicatedVRAMBytes, 0);
        EXPECT_GT(vram.RenderTargetsBytes, 0);
    }

    TEST_F(PerformanceDiagnosticsTests, GPUProfilerChromeTracingExport) {
        auto& profiler = GPUProfiler::Get();
        profiler.Initialize();
        profiler.BeginFrame();
        profiler.BeginPass("ShadowCSM");
        profiler.EndPass("ShadowCSM");
        profiler.BeginPass("SSGI");
        profiler.EndPass("SSGI");
        profiler.EndFrame();

        std::string tracePath = "Saved/Profiling/test_chrome_trace.json";
        bool ok = profiler.ExportChromeTracing(tracePath);
        EXPECT_TRUE(ok);
        EXPECT_TRUE(std::filesystem::exists(tracePath));

        // Validate JSON structure
        std::ifstream f(tracePath);
        nlohmann::json j;
        f >> j;
        f.close();

        EXPECT_TRUE(j.contains("traceEvents"));
        EXPECT_TRUE(j["traceEvents"].is_array());
        EXPECT_GT(j["traceEvents"].size(), 0);

        bool foundShadowCSM = false;
        for (const auto& ev : j["traceEvents"]) {
            if (ev.contains("name") && ev["name"] == "ShadowCSM") {
                foundShadowCSM = true;
                EXPECT_EQ(ev["ph"], "X"); // Complete event duration
                EXPECT_TRUE(ev.contains("ts"));
                EXPECT_TRUE(ev.contains("dur"));
            }
        }
        EXPECT_TRUE(foundShadowCSM);

        std::filesystem::remove(tracePath);
    }

    TEST_F(PerformanceDiagnosticsTests, MeshPrimitives_CpuGeometryRetained) {
        auto cube = Mesh::CreateCube();
        ASSERT_NE(cube, nullptr);
        EXPECT_EQ(cube->GetVertices().size(), 24u);
        EXPECT_EQ(cube->GetIndices().size(), 36u);
        EXPECT_EQ(cube->GetVertexCount(), 24u);
        EXPECT_EQ(cube->GetIndexCount(), 36u);

        // Check front face first vertex
        EXPECT_FLOAT_EQ(cube->GetVertices()[0].Position.x, -0.5f);
        EXPECT_FLOAT_EQ(cube->GetVertices()[0].Position.y, -0.5f);
        EXPECT_FLOAT_EQ(cube->GetVertices()[0].Position.z, 0.5f);

        auto sphere = Mesh::CreateSphere(0.5f, 16, 16);
        ASSERT_NE(sphere, nullptr);
        EXPECT_GT(sphere->GetVertices().size(), 0u);
        EXPECT_GT(sphere->GetIndices().size(), 0u);

        auto cylinder = Mesh::CreateCylinder(16, 0.5f, 1.0f);
        ASSERT_NE(cylinder, nullptr);
        EXPECT_GT(cylinder->GetVertices().size(), 0u);
        EXPECT_GT(cylinder->GetIndices().size(), 0u);
    }

    TEST_F(PerformanceDiagnosticsTests, MergeMeshes_ProtectsChildEntitiesAndPrimitivesAndRespectsMaterials) {
        auto scene = std::make_shared<Scene>();

        // 1. Player hierarchy: Parent with Rigidbody, children with MeshRenderer (head, body, wheels)
        Entity player = scene->CreateEntity("PlayerVehicle");
        player.AddComponent<RigidbodyComponent>();

        Entity head = scene->CreateEntity("Mesh_Head");
        head.SetParent(player);
        auto& headMrc = head.AddComponent<MeshRendererComponent>();
        std::vector<Vertex> headVerts(8);
        std::vector<uint32_t> headInds = { 0, 1, 2, 2, 3, 0 };
        headMrc.MeshCached = CreateRef<Mesh>("head.obj", headVerts, headInds);

        Entity wheel = scene->CreateEntity("Wheel_FL");
        wheel.SetParent(player);
        auto& wheelMrc = wheel.AddComponent<MeshRendererComponent>();
        wheelMrc.MeshCached = CreateRef<Mesh>("wheel.obj", headVerts, headInds);

        // 2. Loose Primitive (Cube) without a file on disk
        Entity primitiveCube = scene->CreateEntity("PrimitiveCube");
        auto& cubeMrc = primitiveCube.AddComponent<MeshRendererComponent>();
        cubeMrc.MeshData = 0;
        cubeMrc.MeshCached = Mesh::CreateCube();

        // 3. Static Props with Material A (AssetHandle 5001) - 4 props
        AssetHandle matA = 5001;
        std::vector<Entity> propsA;
        for (int i = 0; i < 4; ++i) {
            Entity e = scene->CreateEntity("WallA_" + std::to_string(i));
            auto& mrc = e.AddComponent<MeshRendererComponent>();
            mrc.Material = matA;
            mrc.MeshCached = CreateRef<Mesh>("wallA_" + std::to_string(i) + ".obj", headVerts, headInds);
            propsA.push_back(e);
        }

        // 4. Static Props with Material B (AssetHandle 5002) - 4 props
        AssetHandle matB = 5002;
        std::vector<Entity> propsB;
        for (int i = 0; i < 4; ++i) {
            Entity e = scene->CreateEntity("WallB_" + std::to_string(i));
            auto& mrc = e.AddComponent<MeshRendererComponent>();
            mrc.Material = matB;
            mrc.MeshCached = CreateRef<Mesh>("wallB_" + std::to_string(i) + ".obj", headVerts, headInds);
            propsB.push_back(e);
        }

        // Total static mergeable props = 8 (4 of MatA, 4 of MatB)
        PerformanceDiagnosticsManager::Get().SetDenseMeshClusterThreshold(6);
        auto alerts = PerformanceDiagnosticsManager::Get().ScanDenseMeshClusters(scene.get());
        ASSERT_EQ(alerts.size(), 1);

        // Execute Fix ("Merge Meshes")
        SceneManager sm;
        sm.SetActiveScene(scene);
        bool fixed = PerformanceDiagnosticsManager::Get().ExecuteFix(alerts[0].Id, sm);
        EXPECT_TRUE(fixed);

        // Verify Player and its child entities are completely intact!
        EXPECT_TRUE(scene->GetRegistry().valid((entt::entity)player));
        EXPECT_TRUE(scene->GetRegistry().valid((entt::entity)head));
        EXPECT_TRUE(scene->GetRegistry().valid((entt::entity)wheel));

        // Verify Loose Primitive is completely intact!
        EXPECT_TRUE(scene->GetRegistry().valid((entt::entity)primitiveCube));

        // Verify individual Wall props were replaced by merged actors
        for (auto& pa : propsA) {
            EXPECT_FALSE(scene->GetRegistry().valid((entt::entity)pa));
        }
        for (auto& pb : propsB) {
            EXPECT_FALSE(scene->GetRegistry().valid((entt::entity)pb));
        }

        // Verify that separate merged actors exist for MatA and MatB
        bool foundMergedA = false;
        bool foundMergedB = false;
        auto view = scene->GetRegistry().view<MeshRendererComponent>();
        for (auto entityID : view) {
            const auto& mrc = view.get<MeshRendererComponent>(entityID);
            if (mrc.Material == matA) foundMergedA = true;
            if (mrc.Material == matB) foundMergedB = true;
        }
        EXPECT_TRUE(foundMergedA);
        EXPECT_TRUE(foundMergedB);
    }

}
