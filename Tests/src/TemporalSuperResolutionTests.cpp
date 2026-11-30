#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/TemporalSuperResolution.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include <glm/glm.hpp>
#include <vector>
#include <cmath>
#include <algorithm>

using namespace Engivix;

// Algorithmic helpers mirroring TSR.hlsl for mathematical verification
namespace TSRMath {
    inline glm::vec3 RGBToYCoCg(glm::vec3 c) {
        float Y  =  0.25f * c.r + 0.50f * c.g + 0.25f * c.b;
        float Co =  0.50f * c.r               - 0.50f * c.b;
        float Cg = -0.25f * c.r + 0.50f * c.g - 0.25f * c.b;
        return glm::vec3(Y, Co, Cg);
    }

    inline glm::vec3 YCoCgToRGB(glm::vec3 c) {
        float Y  = c.x;
        float Co = c.y;
        float Cg = c.z;
        float R = Y + Co - Cg;
        float G = Y + Cg;
        float B = Y - Co - Cg;
        return glm::max(glm::vec3(0.0f), glm::vec3(R, G, B));
    }

    inline glm::vec3 ClipHistoryYCoCg(glm::vec3 history, glm::vec3 current, glm::vec3 boxMin, glm::vec3 boxMax) {
        glm::vec3 dir = history - current;
        glm::vec3 tSub;
        tSub.x = (dir.x < 0.0f) ? (boxMin.x - current.x) : (boxMax.x - current.x);
        tSub.y = (dir.y < 0.0f) ? (boxMin.y - current.y) : (boxMax.y - current.y);
        tSub.z = (dir.z < 0.0f) ? (boxMin.z - current.z) : (boxMax.z - current.z);

        glm::vec3 absDir = glm::max(glm::abs(dir), glm::vec3(1e-5f));
        glm::vec3 t = tSub / absDir;
        float tClamp = std::clamp(std::min({ t.x, t.y, t.z }), 0.0f, 1.0f);
        return current + dir * tClamp;
    }

    // 5-tap Catmull-Rom weights calculation for subpixel offset f in [0, 1]
    inline float ComputeCatmullRomTotalWeight(float f) {
        float w0 = f * (-0.5f + f * (1.0f - 0.5f * f));
        float w1 = 1.0f + f * f * (-2.5f + 1.5f * f);
        float w2 = f * (0.5f + f * (2.0f - 1.5f * f));
        float w3 = f * f * (-0.5f + 0.5f * f);

        // Cubic cardinal spline condition: sum of basis weights is 1.0
        return w0 + w1 + w2 + w3;
    }
}

// -----------------------------------------------------------------------------
// Test 1: TSR Initialization, Quality Presets & VRAM Scaling
// -----------------------------------------------------------------------------
TEST(TemporalSuperResolutionTests, TSRInitializationAndVRAMScaling) {
    TemporalSuperResolution tsr;

    // 1. Performance Mode: 4K Display (3840x2160) from 1080p Render (1920x1080)
    TSRDesc desc;
    desc.DisplayResolution = glm::uvec2(3840, 2160);
    desc.QualityMode = TSRQualityMode::Performance; // 2.0x
    desc.FeedbackFactor = 0.93f;
    desc.VarianceGamma = 1.25f;
    desc.SharpenStrength = 0.25f;

    bool initOk = tsr.Init(nullptr, desc); // Headless structure test
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(tsr.IsInitialized());

    const TSRStats& stats = tsr.GetStats();
    EXPECT_EQ(stats.DisplayResolution.x, 3840u);
    EXPECT_EQ(stats.DisplayResolution.y, 2160u);
    EXPECT_EQ(stats.RenderResolution.x, 1920u);
    EXPECT_EQ(stats.RenderResolution.y, 1080u);
    EXPECT_FLOAT_EQ(stats.ResolutionScaleRatio, 2.0f);

    // Pixel count reduction: 1.0 - (1920*1080 / 3840*2160) = 75.0%
    EXPECT_NEAR(stats.FPSGainEstimatePercentage, 75.0f, 0.1f);

    // Double-buffered 4K history @ RGBA16_FLOAT (8 bytes/texel):
    // 2 * (3840 * 2160 * 8) = 132,710,400 bytes (~126.56 MB)
    EXPECT_GE(stats.VRAMUsageBytes, 120u * 1024u * 1024u);
    EXPECT_LE(stats.VRAMUsageBytes, 140u * 1024u * 1024u);

    // 2. Quality Mode: 4K Display from 1440p (2560x1440) (1.5x)
    tsr.SetResolutions(3840, 2160, TSRQualityMode::Quality);
    const TSRStats& qualityStats = tsr.GetStats();
    EXPECT_EQ(qualityStats.RenderResolution.x, 2560u);
    EXPECT_EQ(qualityStats.RenderResolution.y, 1440u);
    EXPECT_FLOAT_EQ(qualityStats.ResolutionScaleRatio, 1.5f);
    // 1.0 - (2560*1440 / 3840*2160) = 1.0 - 0.4444 = 55.55%
    EXPECT_NEAR(qualityStats.FPSGainEstimatePercentage, 55.55f, 0.2f);

    // 3. UltraPerformance Mode: 4K Display from 720p (1280x720) (3.0x)
    tsr.SetResolutions(3840, 2160, TSRQualityMode::UltraPerformance);
    const TSRStats& ultraStats = tsr.GetStats();
    EXPECT_EQ(ultraStats.RenderResolution.x, 1280u);
    EXPECT_EQ(ultraStats.RenderResolution.y, 720u);
    EXPECT_FLOAT_EQ(ultraStats.ResolutionScaleRatio, 3.0f);
    // 1.0 - (1280*720 / 3840*2160) = 88.88%
    EXPECT_NEAR(ultraStats.FPSGainEstimatePercentage, 88.88f, 0.2f);

    tsr.Shutdown();
    EXPECT_FALSE(tsr.IsInitialized());
}

// -----------------------------------------------------------------------------
// Test 2: Halton Jitter Sequence & Subpixel Distribution
// -----------------------------------------------------------------------------
TEST(TemporalSuperResolutionTests, HaltonJitterSequenceAndSubpixelCoverage) {
    TemporalSuperResolution tsr;
    TSRDesc desc;
    desc.RenderResolution = glm::uvec2(1920, 1080);
    desc.DisplayResolution = glm::uvec2(3840, 2160);
    desc.JitterPhaseCount = 16;
    tsr.Init(nullptr, desc);

    std::vector<glm::vec2> jitters;
    for (uint32_t i = 0; i < 16; ++i) {
        glm::vec2 jUV = tsr.GetJitterUV(i);
        glm::vec2 jNDC = tsr.GetJitterNDC(i);

        // NDC jitter must exactly equal UV jitter * 2.0
        EXPECT_NEAR(jNDC.x, jUV.x * 2.0f, 1e-6f);
        EXPECT_NEAR(jNDC.y, jUV.y * 2.0f, 1e-6f);

        // UV jitter magnitude must be strictly within half a render texel: [-0.5 / Res, 0.5 / Res]
        float maxHalfTexelX = 0.5f / 1920.0f;
        float maxHalfTexelY = 0.5f / 1080.0f;
        EXPECT_LE(std::abs(jUV.x), maxHalfTexelX + 1e-7f);
        EXPECT_LE(std::abs(jUV.y), maxHalfTexelY + 1e-7f);

        jitters.push_back(jUV);
    }

    // Verify low-discrepancy (all 16 jitter phases are distinct)
    for (size_t a = 0; a < jitters.size(); ++a) {
        for (size_t b = a + 1; b < jitters.size(); ++b) {
            float dist = glm::length(jitters[a] - jitters[b]);
            EXPECT_GT(dist, 1e-7f);
        }
    }
}

// -----------------------------------------------------------------------------
// Test 3: YCoCg Color Roundtrip & Variance Clamping
// -----------------------------------------------------------------------------
TEST(TemporalSuperResolutionTests, YCoCgRoundtripAndVarianceClipping) {
    std::vector<glm::vec3> testColors = {
        glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(1.0f, 1.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, 0.0f),
        glm::vec3(0.25f, 0.65f, 0.85f),
        glm::vec3(0.92f, 0.15f, 0.44f)
    };

    // 1. Reversible Roundtrip Test
    for (const auto& originalRGB : testColors) {
        glm::vec3 ycocg = TSRMath::RGBToYCoCg(originalRGB);
        glm::vec3 reconstructedRGB = TSRMath::YCoCgToRGB(ycocg);

        EXPECT_NEAR(originalRGB.r, reconstructedRGB.r, 1e-5f);
        EXPECT_NEAR(originalRGB.g, reconstructedRGB.g, 1e-5f);
        EXPECT_NEAR(originalRGB.b, reconstructedRGB.b, 1e-5f);
    }

    // 2. Variance Clamping Test (Ghosting Elimination)
    // Local neighborhood has average luminance ~0.5 and small variance
    glm::vec3 currentRGB = glm::vec3(0.5f, 0.5f, 0.5f);
    glm::vec3 currentYCoCg = TSRMath::RGBToYCoCg(currentRGB);

    glm::vec3 boxMin = currentYCoCg - glm::vec3(0.05f);
    glm::vec3 boxMax = currentYCoCg + glm::vec3(0.05f);

    // History sample is an extreme outlier (e.g. ghosting from bright light or previous object)
    glm::vec3 ghostHistoryRGB = glm::vec3(5.0f, 5.0f, 5.0f);
    glm::vec3 ghostHistoryYCoCg = TSRMath::RGBToYCoCg(ghostHistoryRGB);

    // Clip history towards current in YCoCg space
    glm::vec3 clippedYCoCg = TSRMath::ClipHistoryYCoCg(ghostHistoryYCoCg, currentYCoCg, boxMin, boxMax);

    // Verify clipped sample lies strictly within [boxMin, boxMax]
    EXPECT_GE(clippedYCoCg.x, boxMin.x - 1e-5f);
    EXPECT_LE(clippedYCoCg.x, boxMax.x + 1e-5f);
    EXPECT_GE(clippedYCoCg.y, boxMin.y - 1e-5f);
    EXPECT_LE(clippedYCoCg.y, boxMax.y + 1e-5f);
    EXPECT_GE(clippedYCoCg.z, boxMin.z - 1e-5f);
    EXPECT_LE(clippedYCoCg.z, boxMax.z + 1e-5f);
}

// -----------------------------------------------------------------------------
// Test 4: Catmull-Rom Bicubic Filter Weight Conservation
// -----------------------------------------------------------------------------
TEST(TemporalSuperResolutionTests, CatmullRomBicubicFilterWeights) {
    // Test across continuous subpixel fractional offsets f in [0, 1]
    for (float f = 0.0f; f <= 1.0f; f += 0.05f) {
        float totalWeight = TSRMath::ComputeCatmullRomTotalWeight(f);
        // Cardinal spline identity: basis weights must strictly sum to 1.0
        EXPECT_NEAR(totalWeight, 1.0f, 1e-5f);
    }

    // At f = 0.5 (exact center), Catmull-Rom basis has negative outer lobes for sharpness
    float f = 0.5f;
    float w0 = f * (-0.5f + f * (1.0f - 0.5f * f)); // -0.0625
    float w3 = f * f * (-0.5f + 0.5f * f);          // -0.0625
    EXPECT_LT(w0, 0.0f); // Negative lobe produces sharp reconstruction without blur
    EXPECT_LT(w3, 0.0f);
}

// -----------------------------------------------------------------------------
// Test 5: Full RenderGraph Integration & D3D12 GPU Dispatch
// -----------------------------------------------------------------------------
TEST(TemporalSuperResolutionTests, RenderGraphTSRPassRegistrationAndExecutionD3D12) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    // Render: 960x540 -> Display: 1920x1080 (2.0x TSR Upscaling)
    TemporalSuperResolution tsr;
    TSRDesc desc;
    desc.RenderResolution = glm::uvec2(960, 540);
    desc.DisplayResolution = glm::uvec2(1920, 1080);
    desc.QualityMode = TSRQualityMode::Performance;

    bool initOk = tsr.Init(dev, desc);
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(tsr.IsInitialized());

    // 1. Create simulated low-res G-Buffer inputs
    nvrhi::TextureDesc colorDesc;
    colorDesc.debugName = "Test_RenderRes_Color";
    colorDesc.width = 960;
    colorDesc.height = 540;
    colorDesc.format = nvrhi::Format::RGBA16_FLOAT;
    colorDesc.isShaderResource = true;
    colorDesc.initialState = nvrhi::ResourceStates::ShaderResource;
    colorDesc.keepInitialState = true;
    nvrhi::TextureHandle inColor = dev->createTexture(colorDesc);
    ASSERT_NE(inColor, nullptr);

    nvrhi::TextureDesc depthDesc;
    depthDesc.debugName = "Test_RenderRes_Depth";
    depthDesc.width = 960;
    depthDesc.height = 540;
    depthDesc.format = nvrhi::Format::R32_FLOAT;
    depthDesc.isShaderResource = true;
    depthDesc.initialState = nvrhi::ResourceStates::ShaderResource;
    depthDesc.keepInitialState = true;
    nvrhi::TextureHandle inDepth = dev->createTexture(depthDesc);
    ASSERT_NE(inDepth, nullptr);

    nvrhi::TextureDesc velDesc;
    velDesc.debugName = "Test_RenderRes_Velocity";
    velDesc.width = 960;
    velDesc.height = 540;
    velDesc.format = nvrhi::Format::RG16_FLOAT;
    velDesc.isShaderResource = true;
    velDesc.initialState = nvrhi::ResourceStates::ShaderResource;
    velDesc.keepInitialState = true;
    nvrhi::TextureHandle inVel = dev->createTexture(velDesc);
    ASSERT_NE(inVel, nullptr);

    // 2. Register TSR in RenderGraph DAG
    NVRHIRenderGraph graph;
    RGTextureHandle hColor = graph.ImportTexture("RenderRes_Color", inColor.Get(), nvrhi::ResourceStates::ShaderResource);
    RGTextureHandle hDepth = graph.ImportTexture("RenderRes_Depth", inDepth.Get(), nvrhi::ResourceStates::ShaderResource);
    RGTextureHandle hVel = graph.ImportTexture("RenderRes_Velocity", inVel.Get(), nvrhi::ResourceStates::ShaderResource);

    RGTextureHandle hOutput = tsr.RegisterPasses(graph, hColor, hDepth, hVel);
    EXPECT_TRUE(hOutput.IsValid());

    bool compileOk = graph.Compile();
    EXPECT_TRUE(compileOk);

    // Verify pass is registered
    const auto& stats = graph.GetStats();
    EXPECT_GE(stats.totalPasses, 1u);
    EXPECT_EQ(stats.culledPasses, 0u);

    // 3. Execute Graph on D3D12 CommandList
    nvrhi::CommandListHandle cl = dev->createCommandList();
    ASSERT_NE(cl, nullptr);

    cl->open();
    graph.Execute(cl.Get(), dev, 1);
    cl->close();
    dev->executeCommandList(cl.Get());

    // 4. Verify Double-Buffering History Ping-Pong
    nvrhi::ITexture* prevHistory = tsr.GetActiveHistoryTexture();
    tsr.EndFrame();
    nvrhi::ITexture* newHistory = tsr.GetActiveHistoryTexture();
    EXPECT_NE(prevHistory, newHistory);

    tsr.Shutdown();
    EXPECT_FALSE(tsr.IsInitialized());
}
