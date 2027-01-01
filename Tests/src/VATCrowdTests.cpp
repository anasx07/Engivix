#include <gtest/gtest.h>
#include "Engivix/Crowd/VATAnimationData.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include <filesystem>
#include <fstream>
#include <sstream>

namespace Engivix {

    TEST(VATCrowdTests, BakeAndBilinearSampleMatchesKeyframes) {
        std::vector<glm::vec3> bindPose = {
            { 0.0f, 0.0f, 0.0f },
            { 0.0f, 1.0f, 0.0f }
        };
        std::vector<std::vector<glm::vec3>> frames = {
            { { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f } },
            { { 0.0f, 0.4f, 0.0f }, { 0.0f, 1.8f, 0.0f } }
        };

        VATClipTexture tex = VATBaker::BakeFromKeyframes(bindPose, frames, 1.0f);
        ASSERT_TRUE(tex.IsValid());
        EXPECT_EQ(tex.VertexCount, 2u);
        EXPECT_EQ(tex.FrameCount, 2u);

        // t=0.0 -> frame 0 (delta = 0)
        EXPECT_NEAR(VATBaker::SamplePositionDelta(tex, 1, 0.0f).y, 0.0f, 1e-4f);
        // t=0.5 -> frame 1 (delta = +0.8)
        EXPECT_NEAR(VATBaker::SamplePositionDelta(tex, 1, 0.5f).y, 0.8f, 1e-4f);
        // t=0.25 -> halfway between frame 0 & 1 (delta = +0.4)
        EXPECT_NEAR(VATBaker::SamplePositionDelta(tex, 1, 0.25f).y, 0.4f, 1e-4f);
    }

    TEST(VATCrowdTests, BuildFromSceneAndGenerate10KStadiumFans) {
        auto scene = std::make_shared<Scene>();
        for (int i = 0; i < 12; ++i) {
            Entity e = scene->CreateEntity("Fan_" + std::to_string(i));
            e.AddComponent<CrowdAgentComponent>();
            e.GetComponent<TransformComponent>().Translation = { static_cast<float>(i), 0.0f, 0.0f };
        }

        std::vector<VATInstanceData> sceneInstances;
        const uint32_t built = CrowdBatchBuilder::BuildFromScene(scene.get(), 0.5f, 30, sceneInstances);
        EXPECT_EQ(built, 12u);
        EXPECT_EQ(sceneInstances.size(), 12u);

        std::vector<VATInstanceData> stadiumInstances;
        CrowdBatchBuilder::GenerateStadiumCrowdGrid(
            10000, glm::vec3(0.0f), 32.0f, 1.2f, 0.6f, 20, 30, stadiumInstances
        );
        EXPECT_EQ(stadiumInstances.size(), 10000u);
        EXPECT_FLOAT_EQ(stadiumInstances[0].AnimParams.w, 30.0f);
    }

    TEST(VATCrowdTests, VATCrowdShaderCompilesCleanlyOnD3D12) {
        std::ifstream f("EngineContent/Shaders/NVRHI/VATCrowd.hlsl");
        if (!f.is_open()) {
            GTEST_SKIP() << "VATCrowd.hlsl not found relative to CWD";
        }
        std::ostringstream oss;
        oss << f.rdbuf();
        const std::string src = oss.str();

        ShaderCompileOptions vsOpt{};
        vsOpt.source = src;
        vsOpt.entryPoint = "VSMain";
        vsOpt.stage = nvrhi::ShaderType::Vertex;
        vsOpt.targetBackend = NVRHIBackend::D3D12;
        vsOpt.debugName = "VATCrowd_VS";
        const auto vsRes = NVRHIShaderCompiler::Compile(vsOpt);
        EXPECT_TRUE(vsRes.success) << vsRes.errorMessage;
        EXPECT_FALSE(vsRes.bytecode.empty());

        ShaderCompileOptions psOpt{};
        psOpt.source = src;
        psOpt.entryPoint = "PSMain";
        psOpt.stage = nvrhi::ShaderType::Pixel;
        psOpt.targetBackend = NVRHIBackend::D3D12;
        psOpt.debugName = "VATCrowd_PS";
        const auto psRes = NVRHIShaderCompiler::Compile(psOpt);
        EXPECT_TRUE(psRes.success) << psRes.errorMessage;
        EXPECT_FALSE(psRes.bytecode.empty());
    }

    TEST(VATCrowdTests, VATCrowdComponentRegisteredAndConfigured) {
        auto scene = std::make_shared<Scene>();
        Entity crowd = scene->CreateEntity("Stadium Crowd (VAT)");
        auto& vc = crowd.AddComponent<VATCrowdComponent>();
        EXPECT_TRUE(vc.Enabled);
        EXPECT_EQ(vc.InstanceCount, 2000);
        EXPECT_EQ(vc.Rows, 12);
        EXPECT_FLOAT_EQ(vc.InnerRadius, 24.0f);
        EXPECT_FALSE(vc.UseSceneCrowdAgents);
    }

    TEST(VATCrowdTests, SaveAndLoadExvatRoundTrip) {
        std::vector<glm::vec3> bindPose = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.5f, 0.0f } };
        std::vector<std::vector<glm::vec3>> frames = {
            { { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.5f, 0.0f } },
            { { 0.0f, 0.2f, 0.0f }, { 0.0f, 1.4f, 0.0f }, { 0.7f, 2.0f, 0.0f } },
            { { 0.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.5f, 1.5f, 0.0f } }
        };
        const VATClipTexture baked = VATBaker::BakeFromKeyframes(bindPose, frames, 1.5f);
        const std::string path = "test_cheer_vat.exvat";
        ASSERT_TRUE(VATBaker::SaveExvat(path, baked));

        VATClipTexture loaded{};
        ASSERT_TRUE(VATBaker::LoadExvat(path, loaded));
        EXPECT_TRUE(loaded.IsValid());
        EXPECT_EQ(loaded.VertexCount, 3u);
        EXPECT_EQ(loaded.FrameCount, 3u);
        EXPECT_FLOAT_EQ(loaded.Duration, 1.5f);
        EXPECT_NEAR(VATBaker::SamplePositionDelta(loaded, 2, 1.0f / 3.0f).y, 0.5f, 1e-4f);
        EXPECT_NEAR(VATBaker::SamplePositionDelta(loaded, 2, 1.0f / 3.0f).x, 0.2f, 1e-4f);

        std::error_code ec;
        std::filesystem::remove(path, ec);
    }

}
