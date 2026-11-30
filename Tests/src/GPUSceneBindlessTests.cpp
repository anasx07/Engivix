#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/GPUScene.h"
#include "Engivix/Renderer/NVRHI/NVRHIBindlessHeap.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/Meshlet.h"
#include "EmbeddedShaders.h"
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <cmath>

using namespace Engivix;

TEST(GPUSceneBindlessTests, GPUSceneInstanceAllocationAndDirtyStreaming) {
    auto& gpuScene = GPUScene::Get();

    // Headless / Mock Initialization
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    bool initOk = gpuScene.Initialize(dev, 4096, 512, 8192);
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(gpuScene.IsInitialized());

    // 1. Allocate 100 instances
    std::vector<uint32_t> instanceIDs;
    for (uint32_t i = 0; i < 100; ++i) {
        uint32_t id = gpuScene.AllocateInstance(1000 + i);
        instanceIDs.push_back(id);

        GPUSceneInstance inst{};
        inst.Model = glm::translate(glm::mat4(1.0f), glm::vec3(i * 2.0f, 0.0f, 0.0f));
        inst.InvModel = glm::inverse(inst.Model);
        inst.PrevModel = inst.Model;
        inst.MaterialIndex = i % 10;
        inst.EntityID = 1000 + i;
        inst.BoundingCenterRadius = glm::vec4(i * 2.0f, 0.0f, 0.0f, 1.5f);
        gpuScene.SetInstanceData(id, inst);
    }

    EXPECT_EQ(gpuScene.GetActiveInstanceCount(), 100u);

    // 2. Free 20 instances and verify recycling
    for (int i = 0; i < 20; ++i) {
        gpuScene.FreeInstance(instanceIDs[i]);
    }
    EXPECT_EQ(gpuScene.GetActiveInstanceCount(), 80u);

    // 3. Allocate 20 instances again and verify recycled slots
    for (int i = 0; i < 20; ++i) {
        uint32_t newId = gpuScene.AllocateInstance(2000 + i);
        EXPECT_LT(newId, 100u); // recycled from free slots
    }
    EXPECT_EQ(gpuScene.GetActiveInstanceCount(), 100u);

    // 4. Update GPU buffers via command list
    nvrhi::CommandListHandle cl = dev->createCommandList();
    ASSERT_NE(cl, nullptr);
    cl->open();
    gpuScene.UpdateGPUBuffers(cl.Get());
    cl->close();
    dev->executeCommandList(cl.Get());

    EXPECT_NE(gpuScene.GetInstancesBuffer(), nullptr);
    EXPECT_NE(gpuScene.GetMaterialsBuffer(), nullptr);
    EXPECT_NE(gpuScene.GetSceneBindingSet(), nullptr);

    gpuScene.Shutdown();
    EXPECT_FALSE(gpuScene.IsInitialized());
}

TEST(GPUSceneBindlessTests, BindlessHeapRegistrationAndRecycling) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    auto& heap = NVRHIBindlessHeap::Get();
    bool initOk = heap.Initialize(dev, 2048);
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(heap.IsInitialized());

    // Verify 4 reserved default slots
    EXPECT_EQ(heap.GetWhiteTextureID(), 0u);
    EXPECT_EQ(heap.GetNormalTextureID(), 1u);
    EXPECT_EQ(heap.GetRoughnessMetalTextureID(), 2u);
    EXPECT_EQ(heap.GetBlackTextureID(), 3u);
    EXPECT_EQ(heap.GetActiveTextureCount(), 4u);

    // Create 64 small test textures
    std::vector<nvrhi::TextureHandle> textures;
    std::vector<uint32_t> bindlessIDs;
    for (uint32_t i = 0; i < 64; ++i) {
        nvrhi::TextureDesc desc;
        desc.width = 4;
        desc.height = 4;
        desc.format = nvrhi::Format::RGBA8_UNORM;
        desc.dimension = nvrhi::TextureDimension::Texture2D;
        desc.debugName = "TestBindlessTex";
        nvrhi::TextureHandle tex = dev->createTexture(desc);
        ASSERT_NE(tex, nullptr);

        uint32_t slot = heap.RegisterTexture(tex.Get());
        EXPECT_GE(slot, NVRHIBindlessHeap::RESERVED_SLOTS);
        bindlessIDs.push_back(slot);
        textures.push_back(tex);
    }

    EXPECT_EQ(heap.GetActiveTextureCount(), 4u + 64u);

    // Unregister 16 textures
    for (int i = 0; i < 16; ++i) {
        heap.UnregisterTexture(bindlessIDs[i]);
    }
    EXPECT_EQ(heap.GetActiveTextureCount(), 4u + 48u);

    // Register 16 new textures to test recycling
    for (int i = 0; i < 16; ++i) {
        uint32_t recycledSlot = heap.RegisterTexture(textures[i].Get());
        EXPECT_GE(recycledSlot, NVRHIBindlessHeap::RESERVED_SLOTS);
    }
    EXPECT_EQ(heap.GetActiveTextureCount(), 4u + 64u);

    EXPECT_NE(heap.GetBindingLayout(), nullptr);
    EXPECT_NE(heap.GetDescriptorTable(), nullptr);

    heap.Shutdown();
    EXPECT_FALSE(heap.IsInitialized());
}

TEST(GPUSceneBindlessTests, MeshletClusteringAndLocalPacking) {
    // Generate procedural icosphere / grid mesh
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    constexpr uint32_t kGridDim = 32;
    for (uint32_t y = 0; y <= kGridDim; ++y) {
        for (uint32_t x = 0; x <= kGridDim; ++x) {
            Vertex v{};
            v.Position = glm::vec3(static_cast<float>(x) - 16.0f, std::sin(static_cast<float>(x + y) * 0.5f), static_cast<float>(y) - 16.0f);
            v.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
            v.Tangent = glm::vec3(1.0f, 0.0f, 0.0f);
            v.TexCoord = glm::vec2(static_cast<float>(x) / kGridDim, static_cast<float>(y) / kGridDim);
            vertices.push_back(v);
        }
    }

    for (uint32_t y = 0; y < kGridDim; ++y) {
        for (uint32_t x = 0; x < kGridDim; ++x) {
            uint32_t i0 = y * (kGridDim + 1) + x;
            uint32_t i1 = i0 + 1;
            uint32_t i2 = (y + 1) * (kGridDim + 1) + x;
            uint32_t i3 = i2 + 1;

            indices.push_back(i0);
            indices.push_back(i2);
            indices.push_back(i1);

            indices.push_back(i1);
            indices.push_back(i2);
            indices.push_back(i3);
        }
    }

    // Partition into meshlets (max 64 vertices, max 128 triangles)
    std::vector<uint32_t> meshletVertices;
    std::vector<uint8_t> meshletTriangles;
    std::vector<Meshlet> meshlets = MeshletBuilder::BuildMeshlets(
        vertices,
        indices,
        meshletVertices,
        meshletTriangles,
        MeshletBuilder::MAX_VERTICES,
        MeshletBuilder::MAX_TRIANGLES
    );

    EXPECT_GT(meshlets.size(), 0u);

    // Verify all meshlets satisfy hardware constraints
    for (const auto& m : meshlets) {
        EXPECT_LE(m.VertexCount, 64u);
        EXPECT_LE(m.TriangleCount, 128u);
        EXPECT_GT(m.BoundingRadius, 0.0f);
        EXPECT_LE(m.ConeCutoff, 1.0f);
    }

    // Register meshlets into GPUScene
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    auto dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    auto& gpuScene = GPUScene::Get();
    gpuScene.Initialize(dev);

    MeshletAllocation alloc = gpuScene.RegisterMeshGeometry(
        0x12345678ULL,
        meshlets,
        vertices,
        meshletVertices,
        meshletTriangles
    );

    EXPECT_EQ(alloc.MeshletCount, static_cast<uint32_t>(meshlets.size()));
    EXPECT_EQ(gpuScene.GetTotalMeshletsCount(), static_cast<uint32_t>(meshlets.size()));

    nvrhi::CommandListHandle cl = dev->createCommandList();
    cl->open();
    gpuScene.UpdateGPUBuffers(cl.Get());
    cl->close();
    dev->executeCommandList(cl.Get());

    gpuScene.Shutdown();
}

TEST(GPUSceneBindlessTests, HardwareMeshletFeatureAndDXCCompilationD3D12) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    // Hardware capability check
    bool supportsMeshlets = dev->queryFeatureSupport(nvrhi::Feature::Meshlets);
    if (!supportsMeshlets) {
        GTEST_SKIP() << "Current GPU/driver does not support hardware meshlets (D3D12_FEATURE_OPTIONS7). Skipping hardware shader execution.";
    }

    EXPECT_TRUE(supportsMeshlets);

    // Compile Task / Amplification Shader (as_6_5) via DXC
    auto& cache = NVRHIPipelineCache::Get();
    std::string hlslSource = std::string(EmbeddedShaders::SceneMeshShader);

    ShaderCompileOptions asOpt;
    asOpt.source = hlslSource;
    asOpt.entryPoint = "ASMain";
    asOpt.stage = nvrhi::ShaderType::Amplification;
    asOpt.targetBackend = NVRHIBackend::D3D12;
    asOpt.debugName = "Test_SceneMeshShader_AS";
    nvrhi::ShaderHandle asShader = cache.GetOrCreateShader(dev, asOpt);
    ASSERT_NE(asShader, nullptr);

    // Compile Mesh Shader (ms_6_5) via DXC
    ShaderCompileOptions msOpt;
    msOpt.source = hlslSource;
    msOpt.entryPoint = "MSMain";
    msOpt.stage = nvrhi::ShaderType::Mesh;
    msOpt.targetBackend = NVRHIBackend::D3D12;
    msOpt.debugName = "Test_SceneMeshShader_MS";
    nvrhi::ShaderHandle msShader = cache.GetOrCreateShader(dev, msOpt);
    ASSERT_NE(msShader, nullptr);

    // Compile Pixel Shader (ps_6_0) via DXC
    ShaderCompileOptions psOpt;
    psOpt.source = hlslSource;
    psOpt.entryPoint = "PSMain";
    psOpt.stage = nvrhi::ShaderType::Pixel;
    psOpt.targetBackend = NVRHIBackend::D3D12;
    psOpt.debugName = "Test_SceneMeshShader_PS";
    nvrhi::ShaderHandle psShader = cache.GetOrCreateShader(dev, psOpt);
    ASSERT_NE(psShader, nullptr);
}

TEST(GPUSceneBindlessTests, MeshletPipelineAndBindlessDescriptorTableCreationD3D12) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = true;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    bool supportsMeshlets = dev->queryFeatureSupport(nvrhi::Feature::Meshlets);
    if (!supportsMeshlets) {
        GTEST_SKIP() << "Meshlets not supported on this device.";
    }

    auto& gpuScene = GPUScene::Get();
    gpuScene.Initialize(dev);

    auto& heap = NVRHIBindlessHeap::Get();
    heap.Initialize(dev, 4096);

    // Setup Scene Renderer with mesh shader pipeline
    NVRHISceneRenderer renderer;
    bool initRenderer = renderer.Init();
    EXPECT_TRUE(initRenderer);

    EXPECT_TRUE(renderer.IsMeshShaderSupported());
    bool initPipeline = renderer.InitMeshShaderPipeline();
    EXPECT_TRUE(initPipeline);

    // Create offscreen G-Buffer Framebuffer to test pipeline binding and dispatch
    nvrhi::TextureDesc gbufferDesc;
    gbufferDesc.width = 640;
    gbufferDesc.height = 480;
    gbufferDesc.format = nvrhi::Format::RGBA16_FLOAT;
    gbufferDesc.dimension = nvrhi::TextureDimension::Texture2D;
    gbufferDesc.isRenderTarget = true;
    gbufferDesc.initialState = nvrhi::ResourceStates::RenderTarget;
    gbufferDesc.keepInitialState = true;

    nvrhi::TextureHandle gbufferA = dev->createTexture(gbufferDesc);
    nvrhi::TextureHandle gbufferB = dev->createTexture(gbufferDesc);
    nvrhi::TextureHandle gbufferC = dev->createTexture(gbufferDesc);
    nvrhi::TextureHandle gbufferD = dev->createTexture(gbufferDesc);

    nvrhi::TextureDesc depthDesc;
    depthDesc.width = 640;
    depthDesc.height = 480;
    depthDesc.format = nvrhi::Format::D32;
    depthDesc.dimension = nvrhi::TextureDimension::Texture2D;
    depthDesc.isRenderTarget = true;
    depthDesc.initialState = nvrhi::ResourceStates::DepthWrite;
    depthDesc.keepInitialState = true;
    nvrhi::TextureHandle depthTex = dev->createTexture(depthDesc);

    nvrhi::FramebufferDesc fbDesc;
    fbDesc.addColorAttachment(gbufferA.Get());
    fbDesc.addColorAttachment(gbufferB.Get());
    fbDesc.addColorAttachment(gbufferC.Get());
    fbDesc.addColorAttachment(gbufferD.Get());
    fbDesc.setDepthAttachment(depthTex.Get());
    nvrhi::FramebufferHandle fb = dev->createFramebuffer(fbDesc);
    ASSERT_NE(fb, nullptr);

    // Dispatch Mesh Shader pass with 0 meshlets (boundary check)
    nvrhi::CommandListHandle cl = dev->createCommandList();
    cl->open();

    glm::mat4 view = glm::lookAt(glm::vec3(0, 5, 10), glm::vec3(0, 0, 0), glm::vec3(0, 1, 0));
    glm::mat4 proj = glm::perspective(glm::radians(60.0f), 640.0f / 480.0f, 0.1f, 1000.0f);

    renderer.RenderSceneMeshShaderPass(
        cl.Get(),
        view,
        proj,
        glm::vec3(0, 5, 10),
        640,
        480,
        fb.Get()
    );

    cl->close();
    dev->executeCommandList(cl.Get());

    gpuScene.Shutdown();
    heap.Shutdown();
    renderer.Shutdown();
}
