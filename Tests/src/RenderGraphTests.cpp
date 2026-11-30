#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Core/Log.h"

using namespace Engivix;

TEST(RenderGraphTests, TopologicalOrderAndHazardResolution) {
    NVRHIRenderGraph graph;

    auto descDepth = RGTextureDesc::Create2D(1920, 1080, nvrhi::Format::D32, true, false);
    auto descAlbedo = RGTextureDesc::Create2D(1920, 1080, nvrhi::Format::RGBA8_UNORM, true, false);
    auto descSSAO = RGTextureDesc::Create2D(960, 540, nvrhi::Format::R8_UNORM, true, false);
    auto descHDR = RGTextureDesc::Create2D(1920, 1080, nvrhi::Format::RGBA16_FLOAT, true, false);

    RGTextureHandle texDepth = graph.CreateTransientTexture("SceneDepth", descDepth);
    RGTextureHandle texAlbedo = graph.CreateTransientTexture("GBufferAlbedo", descAlbedo);
    RGTextureHandle texSSAO = graph.CreateTransientTexture("SSAOTex", descSSAO);
    RGTextureHandle texHDR = graph.CreateTransientTexture("SceneColorHDR", descHDR);

    // Dummy imported backbuffer so final pass is not culled
    RGTextureHandle texBackBuffer = graph.ImportTexture("BackBuffer", nullptr, nvrhi::ResourceStates::Present);

    std::vector<std::string> passExecutionRecord;

    // Passes added intentionally OUT OF CHRONOLOGICAL ORDER:
    // 0: PostProcess (depends on texHDR, writes backbuffer)
    graph.AddPass(
        "PostProcess",
        [&](RGPassBuilder& b) {
            b.Read(texHDR, nvrhi::ResourceStates::ShaderResource);
            b.Write(texBackBuffer, nvrhi::ResourceStates::RenderTarget);
        },
        [&](RGPassContext&) {
            passExecutionRecord.push_back("PostProcess");
        }
    );

    // 1: DeferredLighting (depends on texAlbedo, texDepth, texSSAO, writes texHDR)
    graph.AddPass(
        "DeferredLighting",
        [&](RGPassBuilder& b) {
            b.Read(texAlbedo, nvrhi::ResourceStates::ShaderResource);
            b.Read(texDepth, nvrhi::ResourceStates::ShaderResource);
            b.Read(texSSAO, nvrhi::ResourceStates::ShaderResource);
            b.Write(texHDR, nvrhi::ResourceStates::RenderTarget);
        },
        [&](RGPassContext&) {
            passExecutionRecord.push_back("DeferredLighting");
        }
    );

    // 2: SSAOPass (depends on texDepth, writes texSSAO)
    graph.AddPass(
        "SSAOPass",
        [&](RGPassBuilder& b) {
            b.Read(texDepth, nvrhi::ResourceStates::ShaderResource);
            b.Write(texSSAO, nvrhi::ResourceStates::RenderTarget);
        },
        [&](RGPassContext&) {
            passExecutionRecord.push_back("SSAOPass");
        }
    );

    // 3: GBufferPass (depends on texDepth, writes texAlbedo)
    graph.AddPass(
        "GBufferPass",
        [&](RGPassBuilder& b) {
            b.Read(texDepth, nvrhi::ResourceStates::DepthWrite);
            b.Write(texAlbedo, nvrhi::ResourceStates::RenderTarget);
        },
        [&](RGPassContext&) {
            passExecutionRecord.push_back("GBufferPass");
        }
    );

    // 4: DepthPrePass (writes texDepth)
    graph.AddPass(
        "DepthPrePass",
        [&](RGPassBuilder& b) {
            b.Write(texDepth, nvrhi::ResourceStates::DepthWrite);
        },
        [&](RGPassContext&) {
            passExecutionRecord.push_back("DepthPrePass");
        }
    );

    bool compiled = graph.Compile();
    EXPECT_TRUE(compiled);

    const auto& order = graph.GetExecutionOrder();
    EXPECT_EQ(order.size(), 5u);

    // DepthPrePass (index 4) MUST execute first
    EXPECT_EQ(order[0], 4u);

    // PostProcess (index 0) MUST execute last
    EXPECT_EQ(order[4], 0u);

    // DeferredLighting (index 1) MUST execute just before PostProcess
    EXPECT_EQ(order[3], 1u);

    // Execute passes to record execution order
    graph.Execute(nullptr, nullptr, 0);

    ASSERT_EQ(passExecutionRecord.size(), 5u);
    EXPECT_EQ(passExecutionRecord[0], "DepthPrePass");
    EXPECT_EQ(passExecutionRecord[3], "DeferredLighting");
    EXPECT_EQ(passExecutionRecord[4], "PostProcess");
}

TEST(RenderGraphTests, DeadPassCullingAndSideEffects) {
    NVRHIRenderGraph graph;

    auto desc = RGTextureDesc::Create2D(256, 256, nvrhi::Format::RGBA8_UNORM);

    RGTextureHandle texUnused1 = graph.CreateTransientTexture("Unused1", desc);
    RGTextureHandle texUnused2 = graph.CreateTransientTexture("Unused2", desc);
    RGTextureHandle texUnused3 = graph.CreateTransientTexture("Unused3", desc);
    RGTextureHandle texSideEffect = graph.CreateTransientTexture("SideEffectTex", desc);
    RGTextureHandle texBackBuffer = graph.ImportTexture("BackBuffer", nullptr, nvrhi::ResourceStates::Present);

    // Pass 1: Writes Unused1 (no one reads it -> should be culled)
    graph.AddPass("DeadPass1", [&](RGPassBuilder& b) {
        b.Write(texUnused1);
    }, [](RGPassContext&) {});

    // Pass 2: Writes Unused2 (only read by DeadPass3 -> transitive dead pass culling)
    graph.AddPass("DeadPass2", [&](RGPassBuilder& b) {
        b.Write(texUnused2);
    }, [](RGPassContext&) {});

    // Pass 3: Reads Unused2, writes Unused3 (no one reads Unused3 -> culled, cascading to Pass 2)
    graph.AddPass("DeadPass3", [&](RGPassBuilder& b) {
        b.Read(texUnused2);
        b.Write(texUnused3);
    }, [](RGPassContext&) {});

    // Pass 4: Writes SideEffectTex, but has SetHasSideEffects(true) -> KEPT
    graph.AddPass("SideEffectPass", [&](RGPassBuilder& b) {
        b.Write(texSideEffect);
        b.SetHasSideEffects(true);
    }, [](RGPassContext&) {});

    // Pass 5: Writes to imported BackBuffer -> KEPT
    graph.AddPass("UsefulOutputPass", [&](RGPassBuilder& b) {
        b.Write(texBackBuffer);
    }, [](RGPassContext&) {});

    bool compiled = graph.Compile();
    EXPECT_TRUE(compiled);

    const auto& stats = graph.GetStats();
    EXPECT_EQ(stats.totalPasses, 5u);
    EXPECT_EQ(stats.culledPasses, 3u);
    EXPECT_EQ(stats.executedPasses, 2u);

    const auto& order = graph.GetExecutionOrder();
    EXPECT_EQ(order.size(), 2u);
}

TEST(RenderGraphTests, VRAMMemoryAliasingAndReuse) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::Auto;
    config.width = 128;
    config.height = 128;
    config.windowHandle = nullptr;
    config.enableValidation = false;

    bool initSuccess = manager.Init(config);
    ASSERT_TRUE(initSuccess);
    nvrhi::IDevice* device = manager.GetDevice();
    ASSERT_NE(device, nullptr);

    // Clear pool before test
    auto& pool = NVRHIRenderGraphPool::Get();
    pool.Clear();

    NVRHIRenderGraph graph;

    // Allocate 3 large transient textures with identical specifications (1024x1024 RGBA16_FLOAT = ~8 MB each)
    auto desc = RGTextureDesc::Create2D(1024, 1024, nvrhi::Format::RGBA16_FLOAT);
    RGTextureHandle texA = graph.CreateTransientTexture("TexA", desc);
    RGTextureHandle texB = graph.CreateTransientTexture("TexB", desc);
    RGTextureHandle texC = graph.CreateTransientTexture("TexC", desc);
    RGTextureHandle texFinal = graph.ImportTexture("BackBuffer", nullptr, nvrhi::ResourceStates::Present);

    // Pass 1: Writes TexA
    graph.AddPass("Pass1", [&](RGPassBuilder& b) {
        b.Write(texA);
    }, [](RGPassContext&) {});

    // Pass 2: Reads TexA, Writes TexB (TexA's lifetime ENDS here!)
    graph.AddPass("Pass2", [&](RGPassBuilder& b) {
        b.Read(texA);
        b.Write(texB);
    }, [](RGPassContext&) {});

    // Pass 3: Reads TexB, Writes TexC (TexB's lifetime ENDS here!)
    graph.AddPass("Pass3", [&](RGPassBuilder& b) {
        b.Read(texB);
        b.Write(texC);
    }, [](RGPassContext&) {});

    // Pass 4: Reads TexC, Writes texFinal
    graph.AddPass("Pass4", [&](RGPassBuilder& b) {
        b.Read(texC);
        b.Write(texFinal);
    }, [](RGPassContext&) {});

    manager.BeginFrame();
    nvrhi::ICommandList* cl = manager.GetCurrentCommandList();

    graph.Execute(cl, device, 1);

    const auto& stats = graph.GetStats();
    EXPECT_EQ(stats.totalPasses, 4u);
    EXPECT_EQ(stats.executedPasses, 4u);
    EXPECT_EQ(stats.totalTransientTextures, 3u);

    // Theoretical VRAM should be 3 * 8MB = ~24 MB
    size_t singleTexSize = desc.GetEstimatedByteSize();
    EXPECT_EQ(stats.theoreticalVRAMBytes, singleTexSize * 3);

    // Because TexA is released before TexC is leased, TexC aliases TexA's physical VRAM!
    // Therefore, actual allocated textures in the pool is strictly LESS than 3!
    EXPECT_LT(pool.GetPoolTextureCount(), 3u);
    EXPECT_GE(stats.physicalTexturesReused, 1u);
    EXPECT_GT(stats.savedVRAMBytes, 0u);
    EXPECT_GT(stats.vramSavingsPercent, 0.0f);

    ENG_CORE_INFO("[RenderGraph Test] Theoretical VRAM: {} KB, Actual VRAM: {} KB, Saved: {}% (Pool textures: {})",
        stats.theoreticalVRAMBytes / 1024,
        stats.actualVRAMBytes / 1024,
        stats.vramSavingsPercent,
        pool.GetPoolTextureCount());

    manager.Shutdown();
}

TEST(RenderGraphTests, CyclicDependencySafeFallback) {
    NVRHIRenderGraph graph;
    auto desc = RGTextureDesc::Create2D(128, 128, nvrhi::Format::RGBA8_UNORM);

    RGTextureHandle texA = graph.CreateTransientTexture("TexA", desc);
    RGTextureHandle texB = graph.CreateTransientTexture("TexB", desc);
    RGTextureHandle texBackBuffer = graph.ImportTexture("BackBuffer", nullptr, nvrhi::ResourceStates::Present);

    // Pass 1: Writes A, Reads B
    graph.AddPass("PassA", [&](RGPassBuilder& b) {
        b.Read(texB);
        b.Write(texA);
        b.SetHasSideEffects(true);
    }, [](RGPassContext&) {});

    // Pass 2: Writes B, Reads A (Cycle!)
    graph.AddPass("PassB", [&](RGPassBuilder& b) {
        b.Read(texA);
        b.Write(texB);
        b.SetHasSideEffects(true);
    }, [](RGPassContext&) {});

    // Compile should not crash or loop infinitely; it detects cycle and salvages passes
    bool compiled = graph.Compile();
    EXPECT_TRUE(compiled);

    const auto& order = graph.GetExecutionOrder();
    EXPECT_EQ(order.size(), 2u);
}

TEST(RenderGraphTests, GraphVizAndTextExport) {
    NVRHIRenderGraph graph;
    auto desc = RGTextureDesc::Create2D(128, 128, nvrhi::Format::RGBA8_UNORM);

    RGTextureHandle texA = graph.CreateTransientTexture("ColorTex", desc);
    RGTextureHandle backBuffer = graph.ImportTexture("BackBuffer", nullptr, nvrhi::ResourceStates::Present);

    graph.AddPass("PassDraw", [&](RGPassBuilder& b) {
        b.Write(texA);
    }, [](RGPassContext&) {});

    graph.AddPass("PassPresent", [&](RGPassBuilder& b) {
        b.Read(texA);
        b.Write(backBuffer);
    }, [](RGPassContext&) {});

    graph.Compile();

    std::string textPlan = graph.DumpGraphText();
    EXPECT_FALSE(textPlan.empty());
    EXPECT_NE(textPlan.find("PassDraw"), std::string::npos);
    EXPECT_NE(textPlan.find("PassPresent"), std::string::npos);
    EXPECT_NE(textPlan.find("ColorTex"), std::string::npos);

    std::string dotGraph = graph.DumpGraphViz();
    EXPECT_FALSE(dotGraph.empty());
    EXPECT_NE(dotGraph.find("digraph NVRHIRenderGraph"), std::string::npos);
    EXPECT_NE(dotGraph.find("PassDraw"), std::string::npos);
    EXPECT_NE(dotGraph.find("PassPresent"), std::string::npos);
}
