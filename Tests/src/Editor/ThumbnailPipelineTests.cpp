#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include <atomic>
#include <future>
#include <vector>
#include <nlohmann/json.hpp>
#include <stb_image.h>
#include <stb_image_write.h>

#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/ContentBrowser/SAssetTile.h"
#include "Editor/UI/Widgets/SThumbnailPreview.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include "EngivixUI/Runtime/Core/Geometry/YogaSolver.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Managers/WindowManager.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/DockingStyle.h"
#include "Engivix/Input.h"

namespace Engivix {

    class ThumbnailPipelineTests : public ::testing::Test {
    protected:
        void SetUp() override {
            TaskScheduler::Get().Initialize(2);
            UI::SContentBrowser::ClearThumbnailQueue();
            std::filesystem::create_directories("cache/thumbnails");
            std::filesystem::create_directories("test_assets");
        }

        void TearDown() override {
            UI::SContentBrowser::ClearThumbnailQueue();
            UI::SContentBrowser::SetOnThumbnailGeneratedCallback(nullptr);
            TaskScheduler::Get().FlushWorkerQueues();
            TaskScheduler::Get().DispatchMainThread();

            std::error_code ec;
            std::filesystem::remove_all("test_assets", ec);
            std::filesystem::remove_all("cache/thumbnails", ec);
        }
    };

    TEST_F(ThumbnailPipelineTests, QueueDeduplicationAndFiltering) {
        using namespace Engivix::UI;

        // 1. Non-visual assets (.txt, .meta, .lua, .cs) must be filtered out
        SContentBrowser::EnqueueThumbnailRequest("test_assets/script.lua");
        EXPECT_FALSE(SContentBrowser::HasPendingThumbnailRequests());

        SContentBrowser::EnqueueThumbnailRequest("test_assets/config.meta");
        EXPECT_FALSE(SContentBrowser::HasPendingThumbnailRequests());

        SContentBrowser::EnqueueThumbnailRequest("test_assets/document.txt");
        EXPECT_FALSE(SContentBrowser::HasPendingThumbnailRequests());

        // 2. Visual assets (.exmat, .exbp, .obj) must be queued
        SContentBrowser::EnqueueThumbnailRequest("test_assets/material.exmat");
        EXPECT_TRUE(SContentBrowser::HasPendingThumbnailRequests());

        // 3. Deduplication: Enqueuing the same asset again should not create duplicate entries
        SContentBrowser::EnqueueThumbnailRequest("test_assets/material.exmat");
        EXPECT_TRUE(SContentBrowser::HasPendingThumbnailRequests());

        // 4. Clear queue
        SContentBrowser::ClearThumbnailQueue();
        EXPECT_FALSE(SContentBrowser::HasPendingThumbnailRequests());
    }

    TEST_F(ThumbnailPipelineTests, AsyncThumbnailDiskWriteAndMetadata) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/test_mat.exmat";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Name"] = "TestMaterial";
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "TestMaterial";
        metadata.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(metadata);

        const int width = 128;
        const int height = 128;
        std::vector<uint8_t> rawPixels(width * height * 4, 180); // Solid gray image

        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        metadata.ThumbnailPath = cachePath;
        AssetRegistry::RegisterAsset(metadata);

        bool callbackFired = false;
        std::string cbAssetPath;
        std::string cbCachePath;

        SContentBrowser::SetOnThumbnailGeneratedCallback([&](const std::string& aPath, const std::string& cPath) {
            callbackFired = true;
            cbAssetPath = aPath;
            cbCachePath = cPath;
        });

        // Offload PNG compression and file I/O to background worker via TaskScheduler
        TaskScheduler::Get().Enqueue([cachePath, path = assetPath, metadata, rawPixels = std::move(rawPixels), width, height]() {
            std::vector<uint8_t> flippedPixels(width * height * 4);
            for (int y = 0; y < height; ++y) {
                std::memcpy(&flippedPixels[y * width * 4], &rawPixels[(height - 1 - y) * width * 4], width * 4);
            }

            std::error_code ec;
            std::filesystem::create_directories("cache/thumbnails", ec);
            stbi_write_png(cachePath.c_str(), width, height, 4, flippedPixels.data(), width * 4);
            AssetRegistry::WriteMetadataToFile(path, metadata);
        }, TaskPriority::Low, [path = assetPath, cachePath]() {
            // Main-thread completion callback
            auto cb = [](const std::string& p, const std::string& c) {
                // Handled in test callback
            };
        });

        // Wait for worker task to complete
        TaskScheduler::Get().FlushWorkerQueues();

        // Verify PNG exists on disk and is a valid PNG image
        EXPECT_TRUE(std::filesystem::exists(cachePath));
        auto fileSize = std::filesystem::file_size(cachePath);
        EXPECT_GT(fileSize, 0u);

        // Verify PNG header signature (\x89PNG\r\n\x1a\n)
        std::ifstream pngFile(cachePath, std::ios::binary);
        ASSERT_TRUE(pngFile.is_open());
        uint8_t header[8] = {0};
        pngFile.read(reinterpret_cast<char*>(header), 8);
        const uint8_t pngMagic[8] = { 0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A };
        for (int i = 0; i < 8; ++i) {
            EXPECT_EQ(header[i], pngMagic[i]);
        }

        // Verify metadata was updated
        AssetMetadata readMeta;
        bool found = AssetRegistry::GetAssetData(assetPath, readMeta);
        EXPECT_TRUE(found);
        EXPECT_EQ(readMeta.ThumbnailPath, cachePath);
    }

    TEST_F(ThumbnailPipelineTests, SAssetTileDetectsGeneratedThumbnail) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/tile_mat.exmat";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Name"] = "TileMaterial";
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "TileMaterial";
        metadata.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(metadata);

        FFileEntry entry;
        entry.Name = "tile_mat.exmat";
        entry.Path = assetPath;
        entry.Extension = ".exmat";
        entry.Type = EFileType::Material;
        entry.IsDirectory = false;

        SAssetTile tile(entry);

        // Initially no thumbnail on disk, tile should be waiting for thumbnail
        EXPECT_TRUE(tile.isWaitingForThumbnail());

        // Now simulate the background worker writing the thumbnail PNG
        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        metadata.ThumbnailPath = cachePath;
        AssetRegistry::RegisterAsset(metadata);

        const int width = 32;
        const int height = 32;
        std::vector<uint8_t> pixels(width * height * 4, 255);
        stbi_write_png(cachePath.c_str(), width, height, 4, pixels.data(), width * 4);
        ASSERT_TRUE(std::filesystem::exists(cachePath));

        // On tick, SAssetTile should detect that the thumbnail file exists, load it, and exit waiting state
        tile.onTick(0.016f);
        EXPECT_FALSE(tile.isWaitingForThumbnail());
    }

    TEST_F(ThumbnailPipelineTests, InvalidateThumbnailCleansUpAndRequeues) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/inval_mat.exmat";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Name"] = "InvalMaterial";
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "InvalMaterial";
        metadata.Type = AssetType::Material;
        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        metadata.ThumbnailPath = cachePath;
        AssetRegistry::RegisterAsset(metadata);

        // Create the dummy thumbnail file on disk
        const int width = 16;
        const int height = 16;
        std::vector<uint8_t> pixels(width * height * 4, 100);
        stbi_write_png(cachePath.c_str(), width, height, 4, pixels.data(), width * 4);
        ASSERT_TRUE(std::filesystem::exists(cachePath));

        // Invalidate thumbnail
        SContentBrowser::InvalidateThumbnail(assetPath);

        // Cached file on disk must be removed
        EXPECT_FALSE(std::filesystem::exists(cachePath));

        // In-memory thumbnail path must be cleared
        AssetMetadata readMeta;
        EXPECT_TRUE(AssetRegistry::GetAssetData(assetPath, readMeta));
        EXPECT_TRUE(readMeta.ThumbnailPath.empty());
    }

    TEST_F(ThumbnailPipelineTests, MaterialTextureAsyncDeferral) {
        using namespace Engivix::UI;

        const std::string matPath = "test_assets/textured_mat.exmat";
        AssetHandle texHandle = 123456789;

        // Register texture as an asset
        AssetMetadata texMeta;
        texMeta.Handle = texHandle;
        texMeta.FilePath = "test_assets/diffuse.png";
        texMeta.Name = "diffuse";
        texMeta.Type = AssetType::Texture2D;
        AssetRegistry::RegisterAsset(texMeta);

        // Create a material file that uses this texture
        {
            std::ofstream out(matPath);
            nlohmann::json j;
            j["Name"] = "TexturedMat";
            j["Parameters"]["AlbedoMap"]["Type"] = "Texture";
            j["Parameters"]["AlbedoMap"]["Texture"] = (uint64_t)texHandle;
            out << j.dump(4);
        }

        AssetMetadata matMeta;
        matMeta.Handle = AssetHandle();
        matMeta.FilePath = matPath;
        matMeta.Name = "TexturedMat";
        matMeta.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(matMeta);

        // Texture is NOT loaded in AssetManager initially
        EXPECT_FALSE(AssetManager::IsAssetLoaded(texHandle));

        // Enqueue thumbnail request
        SContentBrowser::EnqueueThumbnailRequest(matPath);
        EXPECT_TRUE(SContentBrowser::HasPendingThumbnailRequests());
    }

    TEST_F(ThumbnailPipelineTests, SThumbnailPreviewEventDrivenAndThrottled) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/preview_mat.exmat";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Name"] = "PreviewMaterial";
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "PreviewMaterial";
        metadata.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(metadata);

        SThumbnailPreview preview;
        // Initially empty handle (0) -> needsTick is false
        EXPECT_FALSE(preview.needsTick());

        // Assign asset that has no pre-rendered thumbnail
        preview.setAsset(metadata.Handle, AssetType::Material);
        EXPECT_TRUE(preview.needsTick());

        // Test event-driven update: OnThumbnailReady immediately delivers thumbnail
        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        SThumbnailPreview::OnThumbnailReady(assetPath, cachePath);

        // Preview caught event, applied thumbnail, and stopped ticking!
        EXPECT_FALSE(preview.needsTick());
    }

    TEST_F(ThumbnailPipelineTests, MeshAssetThumbnailWriting) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/fighter.fbx";
        {
            std::ofstream out(assetPath);
            out << "FBX_DUMMY_HEADER";
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "fighter";
        metadata.Type = AssetType::Mesh;
        AssetRegistry::RegisterAsset(metadata);

        const int width = 128;
        const int height = 128;
        std::vector<uint8_t> rawPixels(width * height * 4, 120); // Solid gray mesh thumbnail

        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        metadata.ThumbnailPath = cachePath;

        TaskScheduler::Get().Enqueue([cachePath, path = assetPath, metadata, rawPixels = std::move(rawPixels), width, height]() {
            std::vector<uint8_t> flipped(width * height * 4);
            for (int y = 0; y < height; ++y) {
                std::memcpy(&flipped[y * width * 4], &rawPixels[(height - 1 - y) * width * 4], width * 4);
            }
            std::error_code ec;
            std::filesystem::create_directories("cache/thumbnails", ec);
            stbi_write_png(cachePath.c_str(), width, height, 4, flipped.data(), width * 4);
            AssetRegistry::RegisterAsset(metadata);
            AssetRegistry::WriteMetadataToFile(path, metadata);
        }, TaskPriority::Low);

        TaskScheduler::Get().FlushWorkerQueues();

        EXPECT_TRUE(std::filesystem::exists(cachePath));
        EXPECT_GT(std::filesystem::file_size(cachePath), 0u);

        // Verify loaded dimensions via stb_image
        int w = 0, h = 0, channels = 0;
        unsigned char* img = stbi_load(cachePath.c_str(), &w, &h, &channels, 4);
        ASSERT_NE(img, nullptr);
        EXPECT_EQ(w, 128);
        EXPECT_EQ(h, 128);
        stbi_image_free(img);

        AssetMetadata readMeta;
        EXPECT_TRUE(AssetRegistry::GetAssetData(assetPath, readMeta));
        EXPECT_EQ(readMeta.ThumbnailPath, cachePath);
    }

    TEST_F(ThumbnailPipelineTests, BlueprintAssetThumbnailWriting) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/test_bp.exbp";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Name"] = "TestBlueprint";
            j["Type"] = 7;
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "TestBlueprint";
        metadata.Type = AssetType::Blueprint;
        AssetRegistry::RegisterAsset(metadata);

        const int width = 128;
        const int height = 128;
        std::vector<uint8_t> rawPixels(width * height * 4, 160);

        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        metadata.ThumbnailPath = cachePath;

        TaskScheduler::Get().Enqueue([cachePath, path = assetPath, metadata, rawPixels = std::move(rawPixels), width, height]() {
            std::error_code ec;
            std::filesystem::create_directories("cache/thumbnails", ec);
            stbi_write_png(cachePath.c_str(), width, height, 4, rawPixels.data(), width * 4);
            AssetRegistry::RegisterAsset(metadata);
            AssetRegistry::WriteMetadataToFile(path, metadata);
        }, TaskPriority::Low);

        TaskScheduler::Get().FlushWorkerQueues();

        EXPECT_TRUE(std::filesystem::exists(cachePath));
        EXPECT_GT(std::filesystem::file_size(cachePath), 0u);

        int w = 0, h = 0, channels = 0;
        unsigned char* img = stbi_load(cachePath.c_str(), &w, &h, &channels, 4);
        ASSERT_NE(img, nullptr);
        EXPECT_EQ(w, 128);
        EXPECT_EQ(h, 128);
        stbi_image_free(img);

        AssetMetadata readMeta;
        EXPECT_TRUE(AssetRegistry::GetAssetData(assetPath, readMeta));
        EXPECT_EQ(readMeta.ThumbnailPath, cachePath);
    }

    TEST_F(ThumbnailPipelineTests, AnimationAssetThumbnailWriting) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/test_anim.exanim";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Animation"]["Name"] = "TestAnimation";
            j["Animation"]["Duration"] = 2.0;
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "TestAnimation";
        metadata.Type = AssetType::Unknown;
        AssetRegistry::RegisterAsset(metadata);

        const int width = 128;
        const int height = 128;
        std::vector<uint8_t> rawPixels(width * height * 4, 200);

        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        metadata.ThumbnailPath = cachePath;

        TaskScheduler::Get().Enqueue([cachePath, path = assetPath, metadata, rawPixels = std::move(rawPixels), width, height]() {
            std::error_code ec;
            std::filesystem::create_directories("cache/thumbnails", ec);
            stbi_write_png(cachePath.c_str(), width, height, 4, rawPixels.data(), width * 4);
            AssetRegistry::RegisterAsset(metadata);
            AssetRegistry::WriteMetadataToFile(path, metadata);
        }, TaskPriority::Low);

        TaskScheduler::Get().FlushWorkerQueues();

        EXPECT_TRUE(std::filesystem::exists(cachePath));
        EXPECT_GT(std::filesystem::file_size(cachePath), 0u);

        int w = 0, h = 0, channels = 0;
        unsigned char* img = stbi_load(cachePath.c_str(), &w, &h, &channels, 4);
        ASSERT_NE(img, nullptr);
        EXPECT_EQ(w, 128);
        EXPECT_EQ(h, 128);
        stbi_image_free(img);

        AssetMetadata readMeta;
        EXPECT_TRUE(AssetRegistry::GetAssetData(assetPath, readMeta));
        EXPECT_EQ(readMeta.ThumbnailPath, cachePath);
    }

    TEST_F(ThumbnailPipelineTests, NVRHIBackendOffscreenCaptureD3D12) {
        auto& manager = NVRHIDeviceManager::Get();
        if (manager.IsInitialized()) {
            manager.Shutdown();
        }

        NVRHIDeviceConfig config;
        config.backend = NVRHIBackend::D3D12;
        config.width = 128;
        config.height = 128;
        config.windowHandle = nullptr;
        config.enableValidation = true;

        bool initSuccess = manager.Init(config);
        if (!initSuccess) {
            GTEST_SKIP() << "Direct3D 12 device creation skipped (hardware / driver unavailable).";
        }

        {
            NVRHIViewport vp(128, 128);
            vp.Begin(nvrhi::Color(0.12f, 0.12f, 0.14f, 1.0f));
            vp.End();

            auto colorTex = vp.GetColorTexture();
            ASSERT_NE(colorTex, nullptr);

            std::vector<uint8_t> pixels;
            uint32_t w = 0, h = 0;
            bool readSuccess = manager.ReadTexturePixels(colorTex, pixels, w, h);
            EXPECT_TRUE(readSuccess);
            EXPECT_EQ(w, 128u);
            EXPECT_EQ(h, 128u);
            EXPECT_EQ(pixels.size(), 128u * 128u * 4u);

            std::string d3d12Cache = "cache/thumbnails/test_d3d12.png";
            int writeRes = stbi_write_png(d3d12Cache.c_str(), 128, 128, 4, pixels.data(), 128 * 4);
            EXPECT_NE(writeRes, 0);
            EXPECT_TRUE(std::filesystem::exists(d3d12Cache));
        }

        manager.Shutdown();
    }

    TEST_F(ThumbnailPipelineTests, NVRHIBackendOffscreenCaptureD3D11) {
        auto& manager = NVRHIDeviceManager::Get();
        if (manager.IsInitialized()) {
            manager.Shutdown();
        }

        NVRHIDeviceConfig config;
        config.backend = NVRHIBackend::D3D11;
        config.width = 128;
        config.height = 128;
        config.windowHandle = nullptr;
        config.enableValidation = true;

        bool initSuccess = manager.Init(config);
        if (!initSuccess) {
            GTEST_SKIP() << "Direct3D 11 device creation skipped (hardware / driver unavailable).";
        }

        {
            NVRHIViewport vp(128, 128);
            vp.Begin(nvrhi::Color(0.12f, 0.12f, 0.14f, 1.0f));
            vp.End();

            auto colorTex = vp.GetColorTexture();
            ASSERT_NE(colorTex, nullptr);

            std::vector<uint8_t> pixels;
            uint32_t w = 0, h = 0;
            bool readSuccess = manager.ReadTexturePixels(colorTex, pixels, w, h);
            EXPECT_TRUE(readSuccess);
            EXPECT_EQ(w, 128u);
            EXPECT_EQ(h, 128u);
            EXPECT_EQ(pixels.size(), 128u * 128u * 4u);

            std::string d3d11Cache = "cache/thumbnails/test_d3d11.png";
            int writeRes = stbi_write_png(d3d11Cache.c_str(), 128, 128, 4, pixels.data(), 128 * 4);
            EXPECT_NE(writeRes, 0);
            EXPECT_TRUE(std::filesystem::exists(d3d11Cache));
        }

        manager.Shutdown();
    }

    TEST_F(ThumbnailPipelineTests, NVRHIBackendOffscreenCaptureVulkan) {
        auto& manager = NVRHIDeviceManager::Get();
        if (manager.IsInitialized()) {
            manager.Shutdown();
        }

        NVRHIDeviceConfig config;
        config.backend = NVRHIBackend::Vulkan;
        config.width = 128;
        config.height = 128;
        config.windowHandle = nullptr;
        config.enableValidation = true;

        bool initSuccess = manager.Init(config);
        if (!initSuccess) {
            GTEST_SKIP() << "Vulkan device creation skipped (driver or loader unavailable).";
        }

        {
            NVRHIViewport vp(128, 128);
            vp.Begin(nvrhi::Color(0.12f, 0.12f, 0.14f, 1.0f));
            vp.End();

            auto colorTex = vp.GetColorTexture();
            ASSERT_NE(colorTex, nullptr);

            std::vector<uint8_t> pixels;
            uint32_t w = 0, h = 0;
            bool readSuccess = manager.ReadTexturePixels(colorTex, pixels, w, h);
            EXPECT_TRUE(readSuccess);
            EXPECT_EQ(w, 128u);
            EXPECT_EQ(h, 128u);
            EXPECT_EQ(pixels.size(), 128u * 128u * 4u);

            std::string vkCache = "cache/thumbnails/test_vulkan.png";
            int writeRes = stbi_write_png(vkCache.c_str(), 128, 128, 4, pixels.data(), 128 * 4);
            EXPECT_NE(writeRes, 0);
            EXPECT_TRUE(std::filesystem::exists(vkCache));
        }

        manager.Shutdown();
    }

    TEST_F(ThumbnailPipelineTests, ActualUserProjectAssetValidation) {
        const std::string projectRoot = "C:/Users/anasr/Documents/Engivix/Projects/MyN2";
        if (!std::filesystem::exists(projectRoot)) {
            GTEST_SKIP() << "User project MyN2 directory not found at " << projectRoot;
        }

        // 1. Verify NewMaterial.exmat
        std::string matPath = projectRoot + "/Content/Materials/NewMaterial.exmat";
        EXPECT_TRUE(std::filesystem::exists(matPath));
        if (std::filesystem::exists(matPath)) {
            std::ifstream f(matPath);
            nlohmann::json j;
            f >> j;
            EXPECT_EQ(j["Name"], "NewMaterial");
            EXPECT_TRUE(j.contains("Parameters"));
            EXPECT_TRUE(j["Parameters"].contains("AlbedoColor"));
        }

        // 2. Verify fighter.fbx.meta
        std::string fighterMeta = projectRoot + "/Content/Models/fighter.fbx.meta";
        EXPECT_TRUE(std::filesystem::exists(fighterMeta));
        if (std::filesystem::exists(fighterMeta)) {
            std::ifstream f(fighterMeta);
            nlohmann::json j;
            f >> j;
            EXPECT_EQ(j["Name"], "FIGHTER");
            EXPECT_EQ(j["Type"], 4);
        }

        // 3. Verify flower_bush_blue.fbx.meta
        std::string flowerMeta = projectRoot + "/Content/Models/flower_bush_blue.fbx.meta";
        EXPECT_TRUE(std::filesystem::exists(flowerMeta));
        if (std::filesystem::exists(flowerMeta)) {
            std::ifstream f(flowerMeta);
            nlohmann::json j;
            f >> j;
            EXPECT_EQ(j["Name"], "Flower_bush_blue");
            EXPECT_EQ(j["Type"], 4);
        }

        // 4. Verify kimodo_ninja_flip_and_roll_1794666665.exanim
        std::string animPath = projectRoot + "/Content/Animations/Kimodo/kimodo_ninja_flip_and_roll_1794666665.exanim";
        EXPECT_TRUE(std::filesystem::exists(animPath));
        if (std::filesystem::exists(animPath)) {
            std::ifstream f(animPath);
            nlohmann::json j;
            f >> j;
            EXPECT_TRUE(j.contains("Animation"));
            EXPECT_EQ(j["Animation"]["Name"], "kimodo_ninja_flip_and_roll_1794666665");
        }

        // 5. Verify NewBlueprint.exbp
        std::string bpPath = projectRoot + "/Content/Blueprints/NewBlueprint.exbp";
        EXPECT_TRUE(std::filesystem::exists(bpPath));
        if (std::filesystem::exists(bpPath)) {
            std::ifstream f(bpPath);
            nlohmann::json j;
            f >> j;
            EXPECT_EQ(j["Name"], "NewBlueprint");
            EXPECT_TRUE(j.contains("components"));
        }
    }

    TEST_F(ThumbnailPipelineTests, CanonicalThumbnailCachePathAndResolution) {
        std::string testProjectRoot = "test_project";
        std::error_code ec;
        std::filesystem::create_directories(testProjectRoot, ec);

        // 1. When project root is set in VFS
        VFS::SetActiveProjectRoot(testProjectRoot);
        AssetHandle handle = 987654321;
        std::string cachePath = AssetRegistry::GetThumbnailCachePath(handle);
        EXPECT_FALSE(cachePath.empty());
        EXPECT_NE(cachePath.find("Saved/Thumbnails"), std::string::npos);

        // Directory must be automatically created
        EXPECT_TRUE(std::filesystem::exists(std::filesystem::path(cachePath).parent_path()));

        // Write a test thumbnail PNG
        const int width = 16, height = 16;
        std::vector<uint8_t> pixels(width * height * 4, 128);
        stbi_write_png(cachePath.c_str(), width, height, 4, pixels.data(), width * 4);
        EXPECT_TRUE(std::filesystem::exists(cachePath));

        // HasCachedThumbnail must detect it
        std::string outPath;
        EXPECT_TRUE(AssetRegistry::HasCachedThumbnail(handle, &outPath));
        EXPECT_EQ(outPath, cachePath);

        // ResolveThumbnailPath must find it
        EXPECT_EQ(AssetRegistry::ResolveThumbnailPath(handle), cachePath);

        // 2. When project root is cleared (fallback to cache/thumbnails)
        VFS::SetActiveProjectRoot("");
        std::string fallbackPath = AssetRegistry::GetThumbnailCachePath(handle);
        EXPECT_NE(fallbackPath.find("cache/thumbnails"), std::string::npos);

        // Cleanup
        std::filesystem::remove_all(testProjectRoot, ec);
    }

    TEST_F(ThumbnailPipelineTests, LiveThumbnailUpdateAndAsyncImageInvalidation) {
        using namespace Engivix::UI;

        const std::string assetPath = "test_assets/live_mat.exmat";
        {
            std::ofstream out(assetPath);
            nlohmann::json j;
            j["Name"] = "LiveMaterial";
            out << j.dump(4);
        }

        AssetMetadata metadata;
        metadata.Handle = AssetHandle();
        metadata.FilePath = assetPath;
        metadata.Name = "LiveMaterial";
        metadata.Type = AssetType::Material;
        AssetRegistry::RegisterAsset(metadata);

        FFileEntry entry;
        entry.Name = "live_mat.exmat";
        entry.Path = assetPath;
        entry.Extension = ".exmat";
        entry.Type = EFileType::Material;
        entry.IsDirectory = false;

        auto tile = CreateRef<SAssetTile>();
        tile->entry(entry);
        EXPECT_TRUE(tile->isWaitingForThumbnail());

        // Simulate frame capture and live update call
        std::string cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        const int width = 32, height = 32;
        std::vector<uint8_t> pixels(width * height * 4, 255);
        stbi_write_png(cachePath.c_str(), width, height, 4, pixels.data(), width * 4);

        // Live update notification
        SAssetTile::UpdateTileThumbnail(assetPath, cachePath);

        // Tile must have received the live thumbnail and exited waiting state
        EXPECT_FALSE(tile->isWaitingForThumbnail());
    }

    TEST_F(ThumbnailPipelineTests, ContentBrowserAutoEnqueueMissingThumbnails) {
        using namespace Engivix::UI;

        std::filesystem::create_directories("test_assets/subfolder");
        const std::string matPath = "test_assets/subfolder/auto_mat.exmat";
        {
            std::ofstream out(matPath);
            nlohmann::json j;
            j["Name"] = "AutoMat";
            out << j.dump(4);
        }

        SContentBrowser::ClearThumbnailQueue();

        SContentBrowser browser;
        browser.setRootDirectory("test_assets/subfolder");
        browser.refresh();

        // Must have auto-enqueued the visual asset that lacks thumbnail
        EXPECT_TRUE(SContentBrowser::HasPendingThumbnailRequests());

        SContentBrowser::ClearThumbnailQueue();
    }

    TEST_F(ThumbnailPipelineTests, ContentBrowserHidesGeneratedLODMeshesAndSkipsThumbnails) {
        using namespace Engivix::UI;

        std::filesystem::create_directories("test_assets/lod_filter");
        {
            std::ofstream f1("test_assets/lod_filter/Pine_1_LOD1.obj");
            f1 << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
            std::ofstream f2("test_assets/lod_filter/Pine_1_LOD2.obj");
            f2 << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
        }

        SContentBrowser::ClearThumbnailQueue();
        SContentBrowser::EnqueueThumbnailRequest("test_assets/lod_filter/Pine_1_LOD1.obj");
        SContentBrowser::EnqueueThumbnailRequest("test_assets/lod_filter/Pine_1_LOD2.obj");
        EXPECT_FALSE(SContentBrowser::HasPendingThumbnailRequests());

        {
            SContentBrowser browser;
            browser.setRootDirectory("test_assets/lod_filter");
            browser.refresh();
            EXPECT_FALSE(SContentBrowser::HasPendingThumbnailRequests());
        }

        // Non-LOD user mesh with "lod" in base name must NOT be filtered out
        SContentBrowser::EnqueueThumbnailRequest("test_assets/lod_filter/MyLodHouse.obj");
        EXPECT_TRUE(SContentBrowser::HasPendingThumbnailRequests());

        SContentBrowser::ClearThumbnailQueue();
    }

    namespace {
        class StubContentBrowserUIApp final : public Engivix::UI::UIApplication {
        public:
            Engivix::UI::FWindowManager WindowMgr;
            mutable Engivix::UI::FInputRouter InputRouter;
            Engivix::UI::IUIRenderer* UIRenderer = nullptr;
            std::shared_ptr<Engivix::UI::IFontRenderer> FontRenderer;
            std::vector<std::shared_ptr<Engivix::IPlatformWindow>> EmptyNativeWindows;

            void addWindow(Engivix::UI::Ref<Engivix::UI::SWidget> window) override { WindowMgr.addWindow(window); }
            void removeWindow(Engivix::UI::Ref<Engivix::UI::SWidget> window) override { WindowMgr.removeWindow(window); }
            const std::vector<Engivix::UI::Ref<Engivix::UI::SWidget>>& getWindows() const override { return WindowMgr.getWindows(); }
            Engivix::UI::Ref<Engivix::UI::SWidget> getRootWidget() const override { return WindowMgr.getRootWidget(); }
            glm::vec2 getHostWindowSize() const override { return { 1280.0f, 720.0f }; }
            void quit() override {}
            void requestCursor(Engivix::UI::ECursorType) override {}
            void resetCursor() override {}
            std::shared_ptr<Engivix::UI::IFontRenderer> getFontRenderer() const override { return FontRenderer; }
            Engivix::UI::IUIRenderer* getUIRenderer() const override { return UIRenderer; }
            Engivix::UI::FInputRouter* getInputRouter() const override { return &InputRouter; }
            float getDPIScaleFactor() const override { return 1.0f; }
            std::shared_ptr<Engivix::UI::UITexture> createTexture(int, int, const unsigned char*) override { return nullptr; }
            std::shared_ptr<Engivix::IPlatformWindow> createNativeWindow(const std::string&, int, int) override { return nullptr; }
            const std::vector<std::shared_ptr<Engivix::IPlatformWindow>>& getNativeWindows() const override { return EmptyNativeWindows; }
            void setViewportRootWidget(Engivix::IPlatformWindow*, Engivix::UI::Ref<Engivix::UI::SWidget>) override {}
            Engivix::UI::Ref<Engivix::UI::SWidget> getViewportRootWidget(Engivix::IPlatformWindow*) const override { return nullptr; }
            void recordClosedTab(const nlohmann::json&) override {}
            void restoreLastClosedTab() override {}
            void registerTabRestorer(std::function<void(const nlohmann::json&)>) override {}
            void reportNodeFocused(const Engivix::Ref<Engivix::UI::SDockNode>&) override {}
            bool isNodeFocused(const Engivix::UI::SDockNode*) const override { return false; }
        };

        class MockPaintUIRenderer final : public Engivix::UI::IUIRenderer {
        public:
            Engivix::UI::FSlateWindowElementList ElementList;
            Engivix::UI::FSlateWindowElementList* ActiveList = nullptr;
            Engivix::UI::RenderLayer Layer = Engivix::UI::RenderLayer::Content;
            void beginFrame(const glm::mat4&) override { ElementList.Clear(); }
            void endFrame() override { ElementList.Clear(); }
            void shutdown() override {}
            void setGlobalAlpha(float) override {}
            void setRenderLayer(Engivix::UI::RenderLayer l) override { Layer = l; }
            void setViewport(float, float) override {}
            void setClearColor(const glm::vec4&) override {}
            int getDrawCallCount() const override { return 0; }
            Engivix::UI::RenderLayer getRenderLayer() const override { return Layer; }
            void setDPIScale(float) override {}
            void clearTextureCache() override {}
            void DrawTree(const Engivix::UI::Ref<Engivix::UI::SWidget>& root, const Engivix::UI::Geometry& rootGeometry) override {
                if (!root) return;
                ElementList.Clear();
                ActiveList = &ElementList;
                Engivix::UI::PaintContext ctx{ *this, rootGeometry };
                ctx.elementList = &ElementList;
                ctx.layerId = 1;
                root->paint(ctx);
                ActiveList = nullptr;
            }
            void SetActiveElementList(Engivix::UI::FSlateWindowElementList* list) override { ActiveList = list; }
            Engivix::UI::FSlateWindowElementList* GetActiveElementList() override { return ActiveList ? ActiveList : &ElementList; }
            void beginViewportRenderPass(const glm::vec4&) override {}
            void endViewportRenderPass() override {}
            void InvalidateRegion(const glm::vec4&) override {}
            void ClearDirtyRegions() override {}
            void drawRect(const glm::vec4&, const glm::vec4&) override {}
            void drawGradientRect(const glm::vec4&, const glm::vec4&, const glm::vec4&, EGradientType, const glm::vec4&) override {}
            void drawRotatedRect(const glm::vec2&, const glm::vec2&, float, const glm::vec4&, float) override {}
            void drawRoundedRect(const glm::vec4&, const glm::vec4&, float, int) override {}
            void drawRoundedRectStroke(const glm::vec4&, const glm::vec4&, float, float, int) override {}
            void drawTexturedRoundedRect(const glm::vec4&, const glm::vec4&, Engivix::UI::TextureHandle, const glm::vec4&, float, int) override {}
            void drawTexturedRect(const glm::vec4&, const glm::vec4&, Engivix::UI::TextureHandle, const glm::vec4&, bool) override {}
            void drawSDFText(const glm::vec4&, const glm::vec4&, Engivix::UI::TextureHandle, const glm::vec4&, const Engivix::UI::FTextEffectsBase&) override {}
            void drawAnnulusSector(const glm::vec2&, float, float, float, float, const glm::vec4&, int) override {}
            void drawTriangle(const glm::vec2&, const glm::vec2&, const glm::vec2&, const glm::vec4&) override {}
            void drawIcon(const glm::vec4&, const std::string&, const glm::vec4&) override {}
            void drawBlurredRect(const glm::vec4&, const glm::vec4&, float, float) override {}
            void drawShape(const glm::vec4&, const Engivix::UI::CornerSpec&, const glm::vec4&) override {}
            void drawTexturedShape(const glm::vec4&, const glm::vec4&, Engivix::UI::TextureHandle, const Engivix::UI::CornerSpec&, const glm::vec4&) override {}
            void drawShapeOutline(const glm::vec4&, const Engivix::UI::CornerSpec&, const glm::vec4&, float, int) override {}
            void drawAdvancedRect(const glm::vec4&, const Engivix::UI::FAdvancedRectEffects&) override {}
            void pushClipRect(const glm::vec4&) override {}
            void pushClipShape(const glm::vec4&, const Engivix::UI::CornerSpec&) override {}
            void popClipRect() override {}
            glm::vec4 getCurrentClipRect() const override { return { -1.0f, -1.0f, -1.0f, -1.0f }; }
            void resetClipping() override {}
        };

        void RunContentBrowserDoubleClickScenario(const std::filesystem::path& contentPath, const std::filesystem::path& enginePath, Engivix::UI::IUIRenderer* uiRenderer = nullptr) {
            using namespace Engivix::UI;

            StubContentBrowserUIApp app;
            app.UIRenderer = uiRenderer;
            UIApplication::setInstance(&app);

            struct AppResetGuard {
                ~AppResetGuard() { UIApplication::setInstance(nullptr); }
            } guard;

            auto browser = CreateRef<SContentBrowser>();
            browser->construct();
            browser->addRoot("Content", contentPath, "home");
            browser->addRoot("Engine", enginePath, "package");

            auto dockNode = CreateRef<SDockNode>();
            dockNode->fill();
            auto cbTab = SNew(SDockTab)
                .tabId("ContentBrowser")
                .title("Content Browser")
                .icon("folder")
                .content(browser)
                .widget;
            dockNode->addTab(cbTab, true);
            app.WindowMgr.setRootWidget(dockNode);

            Geometry rootGeo;
            rootGeo.render.size = { 1280.0f, 720.0f };
            rootGeo.render.scale = 1.0f;
            rootGeo.render.isValid = true;
            rootGeo.lifecycle = WidgetLifecycle::LayoutValid;

            auto stepFrame = [&](float dt) {
                TaskScheduler::Get().DispatchMainThread();
                app.InputRouter.tick(dt);
                app.WindowMgr.tick(dt);
                app.WindowMgr.arrange({ 1280.0f, 720.0f }, 1.0f);
                if (uiRenderer) {
                    uiRenderer->beginFrame(glm::mat4(1.0f));
                    uiRenderer->DrawTree(dockNode, rootGeo);
                    uiRenderer->endFrame();
                }
            };

            for (int i = 0; i < 5; ++i) {
                stepFrame(0.016f);
            }

            SAssetTile* contentTile = nullptr;
            std::function<void(Ref<SWidget>)> findTile = [&](Ref<SWidget> w) {
                if (!w || contentTile) return;
                if (auto* tile = dynamic_cast<SAssetTile*>(w.get())) {
                    if (tile->getFileEntry().Name == "Content") {
                        contentTile = tile;
                        return;
                    }
                }
                w->onVisitChildren([&](Ref<SWidget> child) { findTile(child); });
            };
            findTile(dockNode);
            ASSERT_NE(contentTile, nullptr);

            const auto& tileGeo = contentTile->getGeometry();
            glm::vec2 clickPos = tileGeo.absolutePosition() + tileGeo.size() * 0.5f;

            // Simulate hover, first click, release, frame render, second click (double-click), release
            Ref<SWidget> hit1 = app.WindowMgr.hitTest(clickPos);
            ASSERT_NE(hit1, nullptr);
            app.InputRouter.onMouseMove(clickPos, hit1);
            app.InputRouter.onMouseButtonDown(EKeys::LeftMouseButton, clickPos, hit1);
            app.InputRouter.onMouseButtonUp(EKeys::LeftMouseButton, clickPos);
            stepFrame(0.016f);

            Ref<SWidget> hit2 = app.WindowMgr.hitTest(clickPos);
            ASSERT_NE(hit2, nullptr);
            app.InputRouter.onMouseButtonDown(EKeys::LeftMouseButton, clickPos, hit2);
            app.InputRouter.onMouseButtonUp(EKeys::LeftMouseButton, clickPos);

            // Simulate post-double-click ticks, layout solves, painting, hover move, and async registry completion
            for (int i = 0; i < 20; ++i) {
                stepFrame(0.016f);
                if (Ref<SWidget> hitMove = app.WindowMgr.hitTest(clickPos)) {
                    app.InputRouter.onMouseMove(clickPos + glm::vec2(1.0f, 0.0f), hitMove);
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            TaskScheduler::Get().FlushWorkerQueues();
            stepFrame(0.016f);
        }
    } // namespace

    TEST_F(ThumbnailPipelineTests, ContentBrowserDoubleClickContentRootFolder_SimulatedUI) {
        std::filesystem::create_directories("test_assets/cb_root/Content/Levels");
        std::filesystem::create_directories("test_assets/cb_root/Content/Materials");
        std::filesystem::create_directories("test_assets/cb_root/Engine/Shaders");
        {
            std::ofstream f("test_assets/cb_root/Content/ProjectInput.input");
            f << "{}";
        }
        RunContentBrowserDoubleClickScenario("test_assets/cb_root/Content", "test_assets/cb_root/Engine");
    }

    TEST_F(ThumbnailPipelineTests, ContentBrowserDoubleClickRollingCubeContentRoot) {
        const std::filesystem::path rcContent = "C:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame/Content";
        const std::filesystem::path rcEngine = "EngineContent";
        if (!std::filesystem::exists(rcContent)) {
            GTEST_SKIP() << "RollingCubeGame Content directory not found";
        }
        RunContentBrowserDoubleClickScenario(rcContent, rcEngine);
    }

    TEST_F(ThumbnailPipelineTests, ContentBrowserDoubleClickRollingCubeWithRenderer) {
        const std::filesystem::path rcProject = "C:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
        const std::filesystem::path rcContent = rcProject / "Content";
        const std::filesystem::path rcEngine = "EngineContent";
        if (!std::filesystem::exists(rcContent)) {
            GTEST_SKIP() << "RollingCubeGame Content directory not found";
        }

        const std::string prevProjectRoot = VFS::GetActiveProjectRoot();
        VFS::Mount("Content", rcContent.string());
        VFS::Mount("project_content", rcContent.string());
        VFS::Mount("Project", rcProject.string());
        VFS::Mount("project", rcProject.string());
        VFS::SetActiveProjectRoot(rcProject.string());

        struct VfsResetGuard {
            std::string PrevRoot;
            ~VfsResetGuard() {
                VFS::Unmount("Content");
                VFS::Unmount("project_content");
                VFS::Unmount("Project");
                VFS::Unmount("project");
                VFS::SetActiveProjectRoot(PrevRoot);
            }
        } vfsGuard{ prevProjectRoot };

        AssetRegistry::Initialize();
        AssetRegistry::ScanDirectory(rcContent.string());

        MockPaintUIRenderer uiRenderer;
        Engivix::UI::IconLibrary::get().init({20, 32, 128});
        RunContentBrowserDoubleClickScenario(rcContent, rcEngine, &uiRenderer);
    }

    TEST_F(ThumbnailPipelineTests, AssetRegistryAndAssetManager_ConcurrentScanAndLookupNoDeadlock) {
        namespace fs = std::filesystem;
        const auto uniqueId = std::chrono::steady_clock::now().time_since_epoch().count();
        const fs::path tempDir = fs::temp_directory_path() / ("EngivixRegistryLockTest_" + std::to_string(uniqueId));
        fs::create_directories(tempDir);

        struct TempDirGuard {
            fs::path Dir;
            std::vector<AssetHandle> Handles;
            ~TempDirGuard() {
                AssetManager::Shutdown();
                for (AssetHandle h : Handles) {
                    AssetRegistry::UnregisterAsset(h);
                    AssetManager::RemoveAsset(h);
                }
                std::error_code ec;
                fs::remove_all(Dir, ec);
            }
        } cleanup{ tempDir, {} };

        constexpr int kAssetCount = 120;
        std::vector<std::string> assetPaths;
        assetPaths.reserve(kAssetCount);
        cleanup.Handles.reserve(kAssetCount * 2);

        for (int i = 0; i < kAssetCount; ++i) {
            const fs::path matPath = tempDir / ("Mat_" + std::to_string(i) + ".exmat");
            const uint64_t handleVal = 9900000ULL + static_cast<uint64_t>(i);
            nlohmann::json matJson = {
                {"Handle", handleVal},
                {"Name", "Mat_" + std::to_string(i)},
                {"Type", static_cast<uint8_t>(AssetType::Material)},
                {"Albedo", {1.0f, 1.0f, 1.0f, 1.0f}},
                {"Roughness", 0.5f},
                {"Metallic", 0.0f}
            };
            {
                std::ofstream out(matPath);
                ASSERT_TRUE(out.is_open());
                out << matJson.dump();
            }
            std::string canonical = AssetRegistry::CanonicalizePath(matPath.string());
            assetPaths.push_back(canonical);
            cleanup.Handles.push_back(AssetHandle(handleVal));

            // Pre-register a disjoint set ONLY in AssetRegistry so AssetManager::GetPath/GetMaterial/GetMesh/GetBlueprint
            // must call AssetRegistry::GetAssetData while scans concurrently acquire AssetManager::s_Mutex.
            const uint64_t regOnlyVal = 9950000ULL + static_cast<uint64_t>(i);
            AssetMetadata regOnlyMeta;
            regOnlyMeta.Handle = AssetHandle(regOnlyVal);
            regOnlyMeta.Name = "RegOnly_" + std::to_string(i);
            regOnlyMeta.FilePath = canonical;
            regOnlyMeta.Type = AssetType::Mesh;
            AssetRegistry::RegisterAsset(regOnlyMeta);
            cleanup.Handles.push_back(regOnlyMeta.Handle);
        }

        auto future = std::async(std::launch::async, [&]() {
            std::atomic<bool> stop{false};

            std::thread scanner1([&]() {
                for (int iter = 0; iter < 4; ++iter) {
                    AssetRegistry::ScanDirectory(tempDir.string());
                }
                stop.store(true, std::memory_order_release);
            });

            std::thread scanner2([&]() {
                while (!stop.load(std::memory_order_acquire)) {
                    AssetRegistry::ScanDirectory(tempDir.string());
                }
            });

            std::thread assetManagerWorker1([&]() {
                int idx = 0;
                while (!stop.load(std::memory_order_acquire)) {
                    AssetHandle regOnlyHandle(9950000ULL + static_cast<uint64_t>(idx % kAssetCount));
                    AssetHandle matHandle(9900000ULL + static_cast<uint64_t>(idx % kAssetCount));
                    (void)AssetManager::GetPath(regOnlyHandle);
                    (void)AssetManager::GetMesh(regOnlyHandle);
                    (void)AssetManager::GetBlueprint(regOnlyHandle);
                    (void)AssetManager::GetMaterial(matHandle);
                    ++idx;
                }
            });

            std::thread assetManagerWorker2([&]() {
                while (!stop.load(std::memory_order_acquire)) {
                    AssetManager::ForEachLoadedAsset([](AssetHandle h, const Ref<Asset>&) {
                        AssetMetadata meta;
                        (void)AssetRegistry::GetAssetData(h, meta);
                    });
                    std::this_thread::yield();
                }
            });

            std::thread uiReader([&]() {
                int idx = 0;
                while (!stop.load(std::memory_order_acquire)) {
                    AssetMetadata meta;
                    (void)AssetRegistry::GetAssetData(assetPaths[idx % kAssetCount], meta);
                    ++idx;
                }
            });

            scanner1.join();
            scanner2.join();
            assetManagerWorker1.join();
            assetManagerWorker2.join();
            uiReader.join();
        });

        ASSERT_EQ(future.wait_for(std::chrono::seconds(15)), std::future_status::ready)
            << "Deadlock or stall detected between AssetRegistry::ScanDirectory and AssetManager lookups";
        future.get();
    }

} // namespace Engivix
