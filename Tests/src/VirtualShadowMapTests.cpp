#include <gtest/gtest.h>
#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <cmath>

using namespace Engivix;

TEST(VirtualShadowMapTests, ClipmapExtentAndTexelSnapping) {
    VirtualShadowMap vsm;

    // Use default values: 2048 physical, 16384 virtual, 128 page size, 8 clipmap levels
    const uint32_t virtualRes = 16384;
    const uint32_t pageSize = 128;
    const uint32_t clipmapLevels = 8;
    const float baseExtent = 16.0f;
    const float extentMultiplier = 2.0f;

    glm::vec3 cameraPos(100.0f, 25.0f, -50.0f);
    glm::vec3 lightDir = glm::normalize(glm::vec3(0.5f, -1.0f, 0.3f));

    vsm.UpdateClipmaps(cameraPos, lightDir, baseExtent, extentMultiplier);

    float expectedExtent = baseExtent;
    for (uint32_t lvl = 0; lvl < clipmapLevels; ++lvl) {
        const auto& clipmap = vsm.GetClipmapLevel(lvl);
        EXPECT_NEAR(clipmap.Extent, expectedExtent, 1e-4f);

        // Virtual texel size in world space: (Extent * 2.0) / VirtualRes
        float expectedTexelSize = (expectedExtent * 2.0f) / static_cast<float>(virtualRes);
        EXPECT_NEAR(clipmap.TexelSize, expectedTexelSize, 1e-5f);

        expectedExtent *= extentMultiplier;
    }

    // Anti-swimming / texel snapping test:
    // When the camera moves by a sub-texel amount, the center in light-space should snap to texel boundaries
    const auto& level0Before = vsm.GetClipmapLevel(0);
    float texelSize0 = level0Before.TexelSize;

    // Move camera by less than half a texel
    glm::vec3 slightShift = cameraPos + glm::vec3(texelSize0 * 0.25f, 0.0f, texelSize0 * 0.25f);
    vsm.UpdateClipmaps(slightShift, lightDir, baseExtent, extentMultiplier);

    const auto& level0After = vsm.GetClipmapLevel(0);
    // SnappedMin should be integer multiples of texelSize
    float remX = std::fmod(level0After.SnappedMin.x, texelSize0);
    float remY = std::fmod(level0After.SnappedMin.y, texelSize0);
    EXPECT_NEAR(remX, 0.0f, 1e-4f);
    EXPECT_NEAR(remY, 0.0f, 1e-4f);
}

TEST(VirtualShadowMapTests, VirtualPageAllocationAndLRUEviction) {
    VirtualShadowMap vsm;

    // Initialize mock parameters: 512 physical res, 1024 virtual res, 128 page size -> 4x4 physical pages = 16 pages
    // Pages per axis = 1024 / 128 = 8 -> 64 virtual pages per level
    const uint32_t physicalRes = 512;
    const uint32_t virtualRes = 1024;
    const uint32_t pageSize = 128;
    const uint32_t clipmapLevels = 2;

    bool initOk = vsm.Initialize(nullptr, physicalRes, virtualRes, pageSize, clipmapLevels);
    EXPECT_TRUE(initOk);

    EXPECT_EQ(vsm.GetPagesPerAxis(), 8u);
    EXPECT_EQ(vsm.GetPhysicalPagesPerAxis(), 4u);
    EXPECT_EQ(vsm.GetTotalPhysicalPages(), 16u);

    // Request 5 pages in level 0
    std::vector<uint16_t> allocatedPhysIDs;
    for (uint32_t i = 0; i < 5; ++i) {
        uint16_t physID = vsm.RequestPage(0, i, 0);
        EXPECT_NE(physID, 0xFFFF);
        EXPECT_LT(physID, 16u);
        allocatedPhysIDs.push_back(physID);
    }

    EXPECT_EQ(vsm.GetStats().PhysicalPagesAllocated, 5u);

    // Re-requesting an already allocated page should return the same physical page ID (cache hit)
    uint16_t cachedID = vsm.RequestPage(0, 2, 0);
    EXPECT_EQ(cachedID, allocatedPhysIDs[2]);
    EXPECT_GE(vsm.GetStats().CachedPagesReused, 1u);

    // Age pages: call AgePagesAndEvict with maxAge = 2 frames
    vsm.AgePagesAndEvict(2); // Age becomes 1
    vsm.AgePagesAndEvict(2); // Age becomes 2
    vsm.AgePagesAndEvict(2); // Age reaches 3 -> evicted

    // All 5 unreferenced pages should now be evicted
    EXPECT_EQ(vsm.GetStats().PhysicalPagesAllocated, 0u);

    // New request should succeed using the recycled pool
    uint16_t recycledID = vsm.RequestPage(0, 0, 0);
    EXPECT_NE(recycledID, 0xFFFF);
    EXPECT_EQ(vsm.GetStats().PhysicalPagesAllocated, 1u);
}

TEST(VirtualShadowMapTests, StaticDepthCachingAndDirtyInvalidation) {
    VirtualShadowMap vsm;
    vsm.Initialize(nullptr, 1024, 2048, 128, 4);

    glm::vec3 cameraPos(0.0f, 0.0f, 0.0f);
    glm::vec3 lightDir(0.0f, -1.0f, 0.0f);
    vsm.UpdateClipmaps(cameraPos, lightDir, 32.0f, 2.0f);

    // Request pages in level 0
    uint16_t p0 = vsm.RequestPage(0, 8, 8);
    uint16_t p1 = vsm.RequestPage(0, 9, 8);
    uint16_t p2 = vsm.RequestPage(0, 10, 8);
    EXPECT_NE(p0, 0xFFFF);
    EXPECT_NE(p1, 0xFFFF);
    EXPECT_NE(p2, 0xFFFF);

    // When requested, pages start dirty
    EXPECT_GE(vsm.GetDirtyPages().size(), 3u);

    // Manually mark a specific page dirty
    vsm.MarkPageDirty(0, 8, 8);
    bool foundDirty = false;
    for (const auto& dirty : vsm.GetDirtyPages()) {
        if (dirty.Level == 0 && dirty.PageX == 8 && dirty.PageY == 8) {
            foundDirty = true;
            break;
        }
    }
    EXPECT_TRUE(foundDirty);

    // Test Bounding Box Invalidation
    // Invalidate a small box in the center of level 0
    glm::vec3 boxMin(-2.0f, -1.0f, -2.0f);
    glm::vec3 boxMax(2.0f, 1.0f, 2.0f);
    vsm.InvalidateBoundingBox(0, boxMin, boxMax);

    // Verify dirty pages list is valid
    EXPECT_FALSE(vsm.GetDirtyPages().empty());
}

TEST(VirtualShadowMapTests, VRAMSavingsCalculation) {
    VirtualShadowMap vsm;

    // Production settings: 2048 Physical Atlas, 16384 Virtual Res, 8 Clipmap levels, 128 Page size
    vsm.Initialize(nullptr, 2048, 16384, 128, 8);

    const auto& stats = vsm.GetStats();
    EXPECT_EQ(stats.PhysicalResolution, 2048u);
    EXPECT_EQ(stats.VirtualResolution, 16384u);
    EXPECT_EQ(stats.ClipmapLevels, 8u);

    // 8 cascades of 16384 x 16384 x 4 bytes (D32_FLOAT) = 8 * 1GB = 8GB
    // Physical atlas: 2048 x 2048 x 4 bytes = 16MB
    // Savings = (8192MB - 16MB) / 8192MB > 99%
    EXPECT_GT(stats.VRAMSavingsPercentage, 99.0f);
}

TEST(VirtualShadowMapTests, VSMInitializationD3D12) {
    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.windowHandle = nullptr;
    config.enableValidation = false;
    manager.Init(config);

    nvrhi::IDevice* dev = manager.GetDevice();
    ASSERT_NE(dev, nullptr);

    VirtualShadowMap vsm;
    bool initOk = vsm.Initialize(dev, 2048, 16384, 128, 8);
    EXPECT_TRUE(initOk);
    EXPECT_TRUE(vsm.IsInitialized());

    // Verify GPU Resources
    EXPECT_NE(vsm.GetPhysicalDepthTexture(), nullptr);
    EXPECT_NE(vsm.GetPageTableBuffer(), nullptr);
    EXPECT_NE(vsm.GetConstantBuffer(), nullptr);
    EXPECT_NE(vsm.GetBindingLayout(), nullptr);
    EXPECT_NE(vsm.GetBindingSet(), nullptr);

    // Test GPU Buffer Updates via CommandList
    nvrhi::CommandListParameters clParams;
    clParams.enableImmediateExecution = true;
    nvrhi::CommandListHandle cl = dev->createCommandList(clParams);
    ASSERT_NE(cl, nullptr);

    cl->open();
    vsm.UpdateClipmaps(glm::vec3(0.0f, 10.0f, 0.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    vsm.RequestPage(0, 64, 64);
    vsm.UpdateGPUBuffers(cl);
    cl->close();
    dev->executeCommandList(cl);

    EXPECT_GE(vsm.GetStats().DirtyPagesRendered, 1u);

    vsm.Shutdown();
    EXPECT_FALSE(vsm.IsInitialized());
}
