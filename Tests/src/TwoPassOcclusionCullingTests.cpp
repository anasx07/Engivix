#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/GPUOcclusionCulling.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/GPUScene.h"
#include <glm/gtc/matrix_transform.hpp>
#include <vector>

using namespace Engivix;

// Helper to fill test instance data matching GPUDrivenInstance layout
struct TestGPUDrivenInstance {
    glm::mat4 Model = glm::mat4(1.0f);
    glm::mat4 InvModel = glm::mat4(1.0f);
    glm::mat4 PrevModel = glm::mat4(1.0f);
    glm::vec4 BoundingCenterRadius = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
    glm::vec4 BoundingBoxMin = glm::vec4(-1.0f, -1.0f, -1.0f, 0.0f);
    glm::vec4 BoundingBoxMax = glm::vec4( 1.0f,  1.0f,  1.0f, 0.0f);
    uint32_t IndexCount = 36;
    uint32_t StartIndexLocation = 0;
    int32_t BaseVertexLocation = 0;
    uint32_t MaterialID = 0;
    uint32_t BatchID = 0;
    uint32_t BatchStartOffset = 0;
    uint32_t Flags = 1;
    uint32_t Pad0 = 0;
};

TEST(TwoPassOcclusionCullingTests, LifecycleAndDoubleBufferedHiZAllocation) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    GPUOcclusionCulling culler;
    bool initOk = culler.Initialize(dev, 4096, 512, 512);
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(culler.IsInitialized());

    // 1. Verify double-buffered Hi-Z chains
    EXPECT_EQ(culler.GetCurrentHiZIndex(), 0u);
    EXPECT_EQ(culler.GetPreviousHiZIndex(), 1u);

    for (uint32_t m = 0; m < GPUOcclusionCulling::HIZ_MIP_COUNT; ++m) {
        EXPECT_NE(culler.GetCurrentHiZTexture(m), nullptr);
        EXPECT_NE(culler.GetPreviousHiZTexture(m), nullptr);
    }

    // 2. Verify Indirect Arguments Buffers and Count Buffers
    EXPECT_NE(culler.GetIndirectDrawArgsBuffer(CullPhase::Pass1_Early), nullptr);
    EXPECT_NE(culler.GetIndirectDrawArgsBuffer(CullPhase::Pass2_Late), nullptr);
    EXPECT_NE(culler.GetDrawCountBuffer(CullPhase::Pass1_Early), nullptr);
    EXPECT_NE(culler.GetDrawCountBuffer(CullPhase::Pass2_Late), nullptr);
    EXPECT_NE(culler.GetVisibilityMaskBuffer(), nullptr);

    // 3. Verify EndFrame swaps double buffers
    culler.EndFrame();
    EXPECT_EQ(culler.GetCurrentHiZIndex(), 1u);
    EXPECT_EQ(culler.GetPreviousHiZIndex(), 0u);

    culler.EndFrame();
    EXPECT_EQ(culler.GetCurrentHiZIndex(), 0u);
    EXPECT_EQ(culler.GetPreviousHiZIndex(), 1u);

    culler.Shutdown();
    EXPECT_FALSE(culler.IsInitialized());
}

TEST(TwoPassOcclusionCullingTests, Pass1EarlyVisibilitySimulation) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    GPUOcclusionCulling culler;
    ASSERT_TRUE(culler.Initialize(dev, 2048, 512, 512));

    // Create 100 test instances
    const uint32_t numInstances = 100;
    std::vector<TestGPUDrivenInstance> instances(numInstances);

    // 50 instances in front of camera (Z = -10 .. -60)
    for (uint32_t i = 0; i < 50; ++i) {
        instances[i].Model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -10.0f - i));
        instances[i].InvModel = glm::inverse(instances[i].Model);
        instances[i].PrevModel = instances[i].Model;
        instances[i].BoundingCenterRadius = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        instances[i].IndexCount = 36;
    }

    // 50 instances behind camera (Z = +10 .. +60)
    for (uint32_t i = 50; i < 100; ++i) {
        instances[i].Model = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, 10.0f + (i - 50)));
        instances[i].InvModel = glm::inverse(instances[i].Model);
        instances[i].PrevModel = instances[i].Model;
        instances[i].BoundingCenterRadius = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        instances[i].IndexCount = 36;
    }

    // Upload instance buffer
    nvrhi::BufferDesc bDesc;
    bDesc.byteSize = numInstances * sizeof(TestGPUDrivenInstance);
    bDesc.structStride = sizeof(TestGPUDrivenInstance);
    bDesc.canHaveUAVs = false;
    bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
    bDesc.keepInitialState = true;
    bDesc.debugName = "Test_Instances_Buffer";
    nvrhi::BufferHandle instanceBuffer = dev->createBuffer(bDesc);
    ASSERT_NE(instanceBuffer, nullptr);

    nvrhi::CommandListParameters clParams;
    clParams.enableImmediateExecution = true;
    nvrhi::CommandListHandle cl = dev->createCommandList(clParams);
    ASSERT_NE(cl, nullptr);

    cl->open();
    cl->writeBuffer(instanceBuffer.Get(), instances.data(), bDesc.byteSize);

    glm::vec3 camPos(0.0f, 0.0f, 0.0f);
    glm::mat4 view = glm::lookAt(camPos, glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 1000.0f);
    glm::mat4 viewProj = proj * view;

    culler.BeginFrame(viewProj, viewProj, camPos, 512, 512, false);
    culler.DispatchCullPass1(cl, instanceBuffer.Get(), numInstances);

    cl->close();
    dev->executeCommandList(cl);

    culler.Shutdown();
}

TEST(TwoPassOcclusionCullingTests, HiZPyramidDownsampleAndGeneration) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    GPUOcclusionCulling culler;
    ASSERT_TRUE(culler.Initialize(dev, 1024, 512, 512));

    // Create a mock depth texture (512x512 D32)
    nvrhi::TextureDesc dDesc;
    dDesc.width = 512;
    dDesc.height = 512;
    dDesc.format = nvrhi::Format::D32;
    dDesc.dimension = nvrhi::TextureDimension::Texture2D;
    dDesc.isRenderTarget = true;
    dDesc.isShaderResource = true;
    dDesc.initialState = nvrhi::ResourceStates::DepthWrite;
    dDesc.keepInitialState = true;
    dDesc.debugName = "Test_DepthTexture";
    nvrhi::TextureHandle depthTexture = dev->createTexture(dDesc);
    ASSERT_NE(depthTexture, nullptr);

    nvrhi::CommandListParameters clParams;
    clParams.enableImmediateExecution = true;
    nvrhi::CommandListHandle cl = dev->createCommandList(clParams);
    ASSERT_NE(cl, nullptr);

    cl->open();
    // Build Hi-Z from depth texture
    culler.BuildCurrentHiZ(cl, depthTexture.Get());
    cl->close();
    dev->executeCommandList(cl);

    // Verify all 8 mip levels are valid textures
    for (uint32_t m = 0; m < GPUOcclusionCulling::HIZ_MIP_COUNT; ++m) {
        auto mipTex = culler.GetCurrentHiZTexture(m);
        EXPECT_NE(mipTex, nullptr);
        uint32_t expectedW = std::max(1u, 512u >> m);
        uint32_t expectedH = std::max(1u, 512u >> m);
        EXPECT_EQ(mipTex->getDesc().width, expectedW);
        EXPECT_EQ(mipTex->getDesc().height, expectedH);
    }

    culler.Shutdown();
}

TEST(TwoPassOcclusionCullingTests, CompleteTwoPassExecutionPipelineD3D12) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    GPUOcclusionCulling culler;
    ASSERT_TRUE(culler.Initialize(dev, 2048, 512, 512));

    const uint32_t numInstances = 64;
    std::vector<TestGPUDrivenInstance> instances(numInstances);
    for (uint32_t i = 0; i < numInstances; ++i) {
        instances[i].Model = glm::translate(glm::mat4(1.0f), glm::vec3((i % 8) * 2.0f - 8.0f, 0.0f, -5.0f - (i / 8) * 3.0f));
        instances[i].InvModel = glm::inverse(instances[i].Model);
        instances[i].PrevModel = instances[i].Model;
        instances[i].BoundingCenterRadius = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
        instances[i].IndexCount = 36;
    }

    nvrhi::BufferDesc bDesc;
    bDesc.byteSize = numInstances * sizeof(TestGPUDrivenInstance);
    bDesc.structStride = sizeof(TestGPUDrivenInstance);
    bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
    bDesc.keepInitialState = true;
    bDesc.debugName = "Test_Instances_Buffer_Complete";
    nvrhi::BufferHandle instanceBuffer = dev->createBuffer(bDesc);
    ASSERT_NE(instanceBuffer, nullptr);

    nvrhi::TextureDesc dDesc;
    dDesc.width = 512;
    dDesc.height = 512;
    dDesc.format = nvrhi::Format::D32;
    dDesc.dimension = nvrhi::TextureDimension::Texture2D;
    dDesc.isRenderTarget = true;
    dDesc.isShaderResource = true;
    dDesc.initialState = nvrhi::ResourceStates::DepthWrite;
    dDesc.keepInitialState = true;
    dDesc.debugName = "Test_DepthTexture_Complete";
    nvrhi::TextureHandle depthTexture = dev->createTexture(dDesc);
    ASSERT_NE(depthTexture, nullptr);

    nvrhi::CommandListParameters clParams;
    clParams.enableImmediateExecution = true;
    nvrhi::CommandListHandle cl = dev->createCommandList(clParams);
    ASSERT_NE(cl, nullptr);

    cl->open();
    cl->writeBuffer(instanceBuffer.Get(), instances.data(), bDesc.byteSize);

    glm::vec3 camPos(0.0f, 0.0f, 0.0f);
    glm::mat4 view = glm::lookAt(camPos, glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1.0f, 0.1f, 1000.0f);
    glm::mat4 viewProj = proj * view;

    // --- Frame 1 ---
    culler.BeginFrame(viewProj, viewProj, camPos, 512, 512, false);
    // 1. Pass 1 Early
    culler.DispatchCullPass1(cl, instanceBuffer.Get(), numInstances);
    // 2. Build HiZ from early depth
    culler.BuildCurrentHiZ(cl, depthTexture.Get());
    // 3. Pass 2 Late
    culler.DispatchCullPass2(cl, instanceBuffer.Get(), numInstances);
    // 4. End Frame
    culler.EndFrame();

    // --- Frame 2 (Camera moves slightly forward) ---
    glm::vec3 camPos2(0.0f, 0.0f, -1.0f);
    glm::mat4 view2 = glm::lookAt(camPos2, glm::vec3(0.0f, 0.0f, -2.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    glm::mat4 viewProj2 = proj * view2;

    culler.BeginFrame(viewProj2, viewProj, camPos2, 512, 512, false);
    culler.DispatchCullPass1(cl, instanceBuffer.Get(), numInstances);
    culler.BuildCurrentHiZ(cl, depthTexture.Get());
    culler.DispatchCullPass2(cl, instanceBuffer.Get(), numInstances);
    culler.EndFrame();

    cl->close();
    dev->executeCommandList(cl);

    culler.Shutdown();
}
