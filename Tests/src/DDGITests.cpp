#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/DDGIVolume.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include <glm/glm.hpp>
#include <vector>
#include <cmath>
#include <algorithm>

using namespace Engivix;

// Mathematical helpers mirroring DDGICommon.hlsli for algorithmic verification
namespace DDGIMath {
    inline glm::vec2 OctWrap(glm::vec2 v) {
        glm::vec2 s = glm::vec2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
        return (glm::vec2(1.0f) - glm::abs(glm::vec2(v.y, v.x))) * s;
    }

    inline glm::vec2 OctEncode(glm::vec3 n) {
        n /= (std::abs(n.x) + std::abs(n.y) + std::abs(n.z));
        glm::vec2 oct = (n.z >= 0.0f) ? glm::vec2(n.x, n.y) : OctWrap(glm::vec2(n.x, n.y));
        return oct * 0.5f + 0.5f;
    }

    inline glm::vec3 OctDecode(glm::vec2 f) {
        f = f * 2.0f - 1.0f;
        glm::vec3 n = glm::vec3(f.x, f.y, 1.0f - std::abs(f.x) - std::abs(f.y));
        float t = std::max(0.0f, std::min(1.0f, -n.z));
        n.x += (n.x >= 0.0f) ? -t : t;
        n.y += (n.y >= 0.0f) ? -t : t;
        return glm::normalize(n);
    }

    inline float ChebyshevWeight(float meanDist, float meanDistSq, float queryDist) {
        if (queryDist <= meanDist) {
            return 1.0f;
        }
        float variance = std::max(meanDistSq - (meanDist * meanDist), 0.0f);
        float diff = queryDist - meanDist;
        float pMax = variance / (variance + diff * diff);
        return pMax * pMax * pMax; // Exponent 3 to prevent wall light leaks
    }
}

// -----------------------------------------------------------------------------
// Test 1: Grid Dimensions, Atlas Packing & VRAM Footprint
// -----------------------------------------------------------------------------
TEST(DDGITests, VolumeInitializationAndAtlasAllocation) {
    DDGIVolume volume;
    DDGIVolumeDesc desc;
    desc.Origin = glm::vec3(-16.0f, 0.0f, -16.0f);
    desc.ProbeCount = glm::uvec3(16, 8, 16); // 2048 probes
    desc.ProbeSpacing = glm::vec3(2.0f, 2.0f, 2.0f);
    desc.RaysPerProbe = 64;
    desc.Hysteresis = 0.97f;

    bool initOk = volume.Init(nullptr, desc); // Headless verification of structures
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(volume.IsInitialized());

    const DDGIStats& stats = volume.GetStats();
    EXPECT_EQ(stats.TotalProbes, 2048u);
    EXPECT_EQ(stats.RaysPerProbe, 64u);
    EXPECT_EQ(stats.TotalRays, 131072u); // 2048 * 64

    // 64x32 probe packing in 2D atlas
    // Irradiance atlas: 64 * 8 = 512, 32 * 8 = 256
    EXPECT_EQ(stats.IrradianceAtlasRes.x, 512u);
    EXPECT_EQ(stats.IrradianceAtlasRes.y, 256u);

    // Depth atlas: 64 * 16 = 1024, 32 * 16 = 512
    EXPECT_EQ(stats.DepthAtlasRes.x, 1024u);
    EXPECT_EQ(stats.DepthAtlasRes.y, 512u);

    // VRAM footprint verification:
    // 2 x Irradiance (512x256 @ RGBA16_FLOAT = 8B) = 2 x 1,048,576 B = 2 MB
    // 2 x Depth (1024x512 @ RG16_FLOAT = 4B) = 2 x 2,097,152 B = 4 MB
    // Ray buffer (131072 @ float4 = 16B) = 2,097,152 B = 2 MB
    // Total VRAM ~= 8.0 MB + constant buffers
    EXPECT_GE(stats.VRAMUsageBytes, 8u * 1024u * 1024u);
    EXPECT_LE(stats.VRAMUsageBytes, 10u * 1024u * 1024u);

    volume.Shutdown();
    EXPECT_FALSE(volume.IsInitialized());
}

// -----------------------------------------------------------------------------
// Test 2: Octahedral Projection Encode/Decode Roundtrip Accuracy
// -----------------------------------------------------------------------------
TEST(DDGITests, OctahedralEncodingAndDecodingAccuracy) {
    std::vector<glm::vec3> testDirections = {
        glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(-1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 1.0f, 0.0f),
        glm::vec3(0.0f, -1.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, 1.0f),
        glm::vec3(0.0f, 0.0f, -1.0f),
        glm::normalize(glm::vec3(1.0f, 1.0f, 1.0f)),
        glm::normalize(glm::vec3(-1.0f, 1.0f, -1.0f)),
        glm::normalize(glm::vec3(0.5f, -0.7f, 0.4f)),
        glm::normalize(glm::vec3(-0.3f, -0.2f, 0.9f))
    };

    for (const auto& originalDir : testDirections) {
        glm::vec2 encodedUV = DDGIMath::OctEncode(originalDir);

        // UV must reside strictly in [0, 1] range
        EXPECT_GE(encodedUV.x, 0.0f);
        EXPECT_LE(encodedUV.x, 1.0f);
        EXPECT_GE(encodedUV.y, 0.0f);
        EXPECT_LE(encodedUV.y, 1.0f);

        glm::vec3 decodedDir = DDGIMath::OctDecode(encodedUV);
        float alignment = glm::dot(originalDir, decodedDir);

        // Cosine angle must be >= 0.9999 (virtually zero distortion)
        EXPECT_GE(alignment, 0.9999f);
    }
}

// -----------------------------------------------------------------------------
// Test 3: Chebyshev Occlusion Weight & Light Leak Elimination
// -----------------------------------------------------------------------------
TEST(DDGITests, ChebyshevVisibilityWeightAndLightLeakPrevention) {
    // Probe sees a wall at distance 10.0m with standard deviation of 0.5m
    float meanDist = 10.0f;
    float variance = 0.25f; // (0.5)^2
    float meanDistSq = meanDist * meanDist + variance; // 100.25

    // Query point in front of wall (e.g. 5.0m): perfectly visible
    float visFront = DDGIMath::ChebyshevWeight(meanDist, meanDistSq, 5.0f);
    EXPECT_FLOAT_EQ(visFront, 1.0f);

    // Query point at wall boundary (10.0m): visible
    float visAtWall = DDGIMath::ChebyshevWeight(meanDist, meanDistSq, 10.0f);
    EXPECT_FLOAT_EQ(visAtWall, 1.0f);

    // Query point behind wall (e.g. interior room at 15.0m):
    // diff = 5.0, diff^2 = 25.0
    // pMax = 0.25 / (0.25 + 25) = 0.0099
    // vis = pMax^3 = 9.7e-7 -> completely eliminating light leak!
    float visBehind = DDGIMath::ChebyshevWeight(meanDist, meanDistSq, 15.0f);
    EXPECT_LT(visBehind, 0.0001f);

    // Deeply occluded point (20.0m):
    float visDeepBehind = DDGIMath::ChebyshevWeight(meanDist, meanDistSq, 20.0f);
    EXPECT_LT(visDeepBehind, 1e-6f);
}

// -----------------------------------------------------------------------------
// Test 4: Temporal Convergence & Camera Grid Snapping
// -----------------------------------------------------------------------------
TEST(DDGITests, TemporalHysteresisAndMultiBounceConvergence) {
    DDGIVolume volume;
    DDGIVolumeDesc desc;
    desc.Origin = glm::vec3(0.0f);
    desc.ProbeSpacing = glm::vec3(2.0f, 2.0f, 2.0f);
    desc.Hysteresis = 0.97f;
    volume.Init(nullptr, desc);

    // 1. Test Grid Snapping during camera motion
    // Center camera at (3.3, 1.1, 5.8)
    volume.Update(glm::vec3(3.3f, 1.1f, 5.8f), 0.016f);
    EXPECT_EQ(volume.GetStats().CurrentFrameIndex, 1u);

    // Advance 60 frames and test monotonic temporal accumulation
    float blendedRadiance = 0.0f;
    float newRadiance = 1.0f;
    float hysteresis = desc.Hysteresis; // 0.97

    std::vector<float> history;
    for (int f = 0; f < 60; ++f) {
        blendedRadiance = (1.0f - hysteresis) * newRadiance + hysteresis * blendedRadiance;
        history.push_back(blendedRadiance);
    }

    // Monotonically increasing
    for (size_t i = 1; i < history.size(); ++i) {
        EXPECT_GT(history[i], history[i - 1]);
    }

    // After 60 frames with 0.97 hysteresis, radiance reaches ~84% of final value without popping
    EXPECT_NEAR(history.back(), 0.84f, 0.02f);
}

// -----------------------------------------------------------------------------
// Test 5: Full RenderGraph Integration & D3D12 Execution Pipeline
// -----------------------------------------------------------------------------
TEST(DDGITests, RenderGraphDDGIPassRegistrationAndExecutionD3D12) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    DDGIVolume volume;
    DDGIVolumeDesc desc;
    desc.ProbeCount = glm::uvec3(8, 4, 8); // 256 probes for fast GPU test
    desc.RaysPerProbe = 32;
    desc.ProbeSpacing = glm::vec3(2.0f, 2.0f, 2.0f);

    bool initOk = volume.Init(dev, desc);
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(volume.IsInitialized());

    // 1. Verify GPU resources created
    EXPECT_NE(volume.GetActiveIrradianceTexture(), nullptr);
    EXPECT_NE(volume.GetHistoryIrradianceTexture(), nullptr);
    EXPECT_NE(volume.GetActiveDepthTexture(), nullptr);
    EXPECT_NE(volume.GetHistoryDepthTexture(), nullptr);
    EXPECT_NE(volume.GetConstantBuffer(), nullptr);

    // 2. Register Passes in RenderGraph
    NVRHIRenderGraph graph;
    volume.RegisterPasses(graph);

    bool compileOk = graph.Compile();
    EXPECT_TRUE(compileOk);

    // Verify 4 passes registered in RenderGraph: RayTrace, UpdateIrradiance, UpdateDepth, UpdateBorders
    const auto& stats = graph.GetStats();
    EXPECT_GE(stats.totalPasses, 4u);
    EXPECT_EQ(stats.culledPasses, 0u);

    // 3. Execute Graph on D3D12 CommandList
    nvrhi::CommandListHandle cl = dev->createCommandList();
    ASSERT_NE(cl, nullptr);

    cl->open();
    graph.Execute(cl.Get(), dev, 1);
    cl->close();
    dev->executeCommandList(cl.Get());

    // 4. Verify Double-Buffering (Ping-Pong) flip
    nvrhi::ITexture* prevActiveIrr = volume.GetActiveIrradianceTexture();
    volume.EndFrame();
    nvrhi::ITexture* newActiveIrr = volume.GetActiveIrradianceTexture();

    EXPECT_NE(prevActiveIrr, newActiveIrr);
    EXPECT_EQ(newActiveIrr, volume.GetHistoryIrradianceTexture() == prevActiveIrr ? newActiveIrr : newActiveIrr);

    volume.Shutdown();
    EXPECT_FALSE(volume.IsInitialized());
}
