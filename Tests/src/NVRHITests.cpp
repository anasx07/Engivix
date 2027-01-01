#include <gtest/gtest.h>
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/FileWatcher.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Input.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "EngivixUI/Runtime/Renderer/DynamicUIAtlas.h"
#include "EngivixUI/Runtime/Renderer/NVRHIUIRenderer.h"
#include "EngivixUI/Runtime/Input/InputGlyphManager.h"
#include <glm/gtc/matrix_transform.hpp>
#include <spdlog/sinks/base_sink.h>
#include <fstream>
#include <mutex>

using namespace Engivix;

TEST(NVRHITests, DeviceManagerInitializationAndLifecycle) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::Auto;
    config.width = 800;
    config.height = 600;
    config.windowHandle = nullptr;
    config.enableValidation = true; // Headless offscreen mode
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);
    EXPECT_TRUE(manager.IsInitialized());

    nvrhi::IDevice* device = manager.GetDevice();
    ASSERT_NE(device, nullptr);

    nvrhi::GraphicsAPI api = manager.GetGraphicsAPI();
    EXPECT_TRUE(api == nvrhi::GraphicsAPI::D3D11 || api == nvrhi::GraphicsAPI::D3D12 || api == nvrhi::GraphicsAPI::VULKAN);

    EXPECT_NE(manager.GetCurrentBackBuffer(), nullptr);
    EXPECT_NE(manager.GetCurrentFramebuffer(), nullptr);

    // Frame lifecycle
    manager.BeginFrame();
    EXPECT_NE(manager.GetCurrentCommandList(), nullptr);
    manager.Present();


    manager.Shutdown();

    EXPECT_FALSE(manager.IsInitialized());
    EXPECT_EQ(manager.GetDevice(), nullptr);
}

TEST(NVRHITests, ReadTexturePixelsD3D12) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 128;
    config.height = 128;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(128, 128);
        vp.Begin(nvrhi::Color(1.0f, 0.0f, 0.0f, 1.0f));
        vp.End();

        auto colorTex = vp.GetColorTexture();
        EXPECT_NE(colorTex, nullptr);

        std::vector<uint8_t> pixels;
        uint32_t w = 0, h = 0;
        bool readSuccess = manager.ReadTexturePixels(colorTex, pixels, w, h);
        EXPECT_TRUE(readSuccess);
        EXPECT_EQ(w, 128u);
        EXPECT_EQ(h, 128u);
        EXPECT_EQ(pixels.size(), 128u * 128u * 4u);
    }

    manager.Shutdown();
}




TEST(NVRHITests, ReadTexturePixelsD3D11) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D11;
    config.width = 128;
    config.height = 128;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(128, 128);
        vp.Begin(nvrhi::Color(0.0f, 1.0f, 0.0f, 1.0f));
        vp.End();

        auto colorTex = vp.GetColorTexture();
        EXPECT_NE(colorTex, nullptr);

        std::vector<uint8_t> pixels;
        uint32_t w = 0, h = 0;
        bool readSuccess = manager.ReadTexturePixels(colorTex, pixels, w, h);
        EXPECT_TRUE(readSuccess);
        EXPECT_EQ(w, 128u);
        EXPECT_EQ(h, 128u);
        EXPECT_EQ(pixels.size(), 128u * 128u * 4u);
    }

    manager.Shutdown();
}




TEST(NVRHITests, ReadTexturePixelsVulkan) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::Vulkan;
    config.width = 128;
    config.height = 128;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(128, 128);
        vp.Begin(nvrhi::Color(0.0f, 0.0f, 1.0f, 1.0f));
        vp.End();

        auto colorTex = vp.GetColorTexture();
        EXPECT_NE(colorTex, nullptr);

        std::vector<uint8_t> pixels;
        uint32_t w = 0, h = 0;
        bool readSuccess = manager.ReadTexturePixels(colorTex, pixels, w, h);
        EXPECT_TRUE(readSuccess);
        EXPECT_EQ(w, 128u);
        EXPECT_EQ(h, 128u);
        EXPECT_EQ(pixels.size(), 128u * 128u * 4u);
    }

    manager.Shutdown();
}




TEST(NVRHITests, ContextResourceCreationAndCommandListExecution) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D11; // Explicit D3D11
    config.width = 640;
    config.height = 480;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    auto& ctx = NVRHIContext::Get();

    // 1. Texture creation
    auto tex = ctx.CreateTexture2D(256, 256, nvrhi::Format::RGBA8_UNORM, true, false, "TestTexture");
    EXPECT_NE(tex, nullptr);
    if (tex) {
        EXPECT_EQ(tex->getDesc().width, 256u);
        EXPECT_EQ(tex->getDesc().height, 256u);
    }

    // 2. Constant buffer creation
    auto cb = ctx.CreateConstantBuffer(256, "TestCB", true, 4);
    EXPECT_NE(cb, nullptr);
    if (cb) {
        EXPECT_EQ(cb->getDesc().byteSize, 256u);
    }

    // 3. Vertex and Index buffer creation with data
    float vertices[] = { -1.0f, -1.0f, 0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 1.0f, 0.0f };
    uint32_t indices[] = { 0, 1, 2 };

    auto vb = ctx.CreateVertexBuffer(sizeof(vertices), vertices, "TestVB");
    EXPECT_NE(vb, nullptr);

    auto ib = ctx.CreateIndexBuffer(sizeof(indices), indices, "TestIB");
    EXPECT_NE(ib, nullptr);

    // 4. Clear current framebuffer
    ctx.ClearCurrentFramebuffer(nvrhi::Color(0.2f, 0.4f, 0.6f, 1.0f));

    // 5. Renderer RHI accessor test
    EXPECT_EQ(Renderer::GetNVRHIDevice(), manager.GetDevice());


    manager.Shutdown();

}

TEST(NVRHITests, ViewportCreationResizeAndSync) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D11;
    config.width = 800;
    config.height = 600;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(800, 600);
        EXPECT_TRUE(vp.IsValid());
        EXPECT_EQ(vp.GetWidth(), 800u);
        EXPECT_EQ(vp.GetHeight(), 600u);
        EXPECT_NE(vp.GetColorTexture(), nullptr);
        EXPECT_NE(vp.GetDepthTexture(), nullptr);
        EXPECT_NE(vp.GetFramebuffer(), nullptr);

        vp.Begin(nvrhi::Color(0.2f, 0.3f, 0.4f, 1.0f));
        vp.End();

        vp.Resize(1024, 768);
        EXPECT_EQ(vp.GetWidth(), 1024u);
        EXPECT_EQ(vp.GetHeight(), 768u);
        EXPECT_TRUE(vp.IsValid());
    }


    manager.Shutdown();

}

TEST(NVRHITests, SceneRendererExecution) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D11;
    config.width = 640;
    config.height = 480;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(640, 480);
        EXPECT_TRUE(vp.IsValid());

        NVRHISceneRenderer renderer;

        EXPECT_TRUE(renderer.Init());

        EXPECT_TRUE(renderer.IsInitialized());

        auto scene = std::make_shared<Scene>();
        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 5.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 640.0f / 480.0f, 0.1f, 100.0f);


        renderer.RenderScene(scene, view, proj, &vp, 0.016f);

        EXPECT_EQ(renderer.GetStats().instances, 0u);
        EXPECT_EQ(renderer.GetStats().triangles, 0u);

        auto entity1 = scene->CreateEntity("TestMeshEntity1");
        entity1.AddComponent<MeshRendererComponent>();

        auto entity2 = scene->CreateEntity("TestMeshEntity2");
        entity2.AddComponent<MeshRendererComponent>();
        entity2.GetComponent<TransformComponent>().Translation = glm::vec3(2.0f, 0.0f, 0.0f);

        // Add lighting
        auto light = scene->CreateEntity("SunLight");
        auto& dirLight = light.AddComponent<DirectionalLightComponent>();
        dirLight.Intensity = 2.0f;
        dirLight.CastLightShafts = false;


        renderer.RenderScene(scene, view, proj, &vp, 0.016f);

        EXPECT_EQ(renderer.GetStats().instances, 2u);
        EXPECT_EQ(renderer.GetStats().drawCalls, 2u);
        EXPECT_EQ(renderer.GetStats().triangles, 24u);

        renderer.Shutdown();

        EXPECT_FALSE(renderer.IsInitialized());
    }


    manager.Shutdown();

}

TEST(NVRHITests, SceneRendererD3D12Execution) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 640;
    config.height = 480;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(640, 480);
        EXPECT_TRUE(vp.IsValid());

        NVRHISceneRenderer renderer;

        EXPECT_TRUE(renderer.Init());

        EXPECT_TRUE(renderer.IsInitialized());

        auto scene = std::make_shared<Scene>();
        auto entity = scene->CreateEntity("D3D12MeshEntity");
        entity.AddComponent<MeshRendererComponent>();

        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 2.0f, 5.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 640.0f / 480.0f, 0.1f, 100.0f);


        renderer.RenderScene(scene, view, proj, &vp, 0.016f);

        EXPECT_EQ(renderer.GetStats().instances, 1u);
        EXPECT_EQ(renderer.GetStats().drawCalls, 1u);

        EXPECT_EQ(renderer.GetStats().triangles, 12u);

        renderer.Shutdown();

    }


    manager.Shutdown();

}

TEST(NVRHITests, DeferredNonGPUDrivenDirectDrawFallback) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 640;
    config.height = 480;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(640, 480);
        EXPECT_TRUE(vp.IsValid());

        NVRHISceneRenderer renderer;
        EXPECT_TRUE(renderer.Init());
        EXPECT_TRUE(renderer.IsInitialized());

        // Configure Deferred rendering with GPU-Driven disabled
        renderer.SetRenderPath(NVRHIRenderPath::Deferred);
        renderer.SetGPUDrivenRenderingEnabled(false);
        renderer.SetFrustumCullingEnabled(true);

        auto scene = std::make_shared<Scene>();

        // Entity 1: Inside camera frustum at origin
        auto entity1 = scene->CreateEntity("VisibleEntity1");
        entity1.AddComponent<MeshRendererComponent>();

        // Entity 2: Inside camera frustum at (2, 0, 0)
        auto entity2 = scene->CreateEntity("VisibleEntity2");
        entity2.AddComponent<MeshRendererComponent>();
        entity2.GetComponent<TransformComponent>().Translation = glm::vec3(2.0f, 0.0f, 0.0f);

        // Entity 3: Far outside camera frustum (behind camera)
        auto entity3 = scene->CreateEntity("CulledEntity");
        entity3.AddComponent<MeshRendererComponent>();
        entity3.GetComponent<TransformComponent>().Translation = glm::vec3(0.0f, 0.0f, 500.0f);

        glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 0.0f, 5.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 640.0f / 480.0f, 0.1f, 100.0f);

        renderer.RenderScene(scene, view, proj, &vp, 0.016f);

        // Verify total instances gathered in scene
        EXPECT_EQ(renderer.GetStats().instances, 3u);

        // Verify CPU Frustum culling culled the entity behind camera
        EXPECT_GE(renderer.GetStats().culledInstances, 1u);
        EXPECT_GE(renderer.GetStats().frustumCulled, 1u);

        // Verify direct draw calls occurred for G-Buffer fallback (2 visible instances = 2 draw calls)
        EXPECT_GE(renderer.GetStats().drawCalls, 2u);

        // Verify triangles were rasterized for the visible cubes (2 cubes * 12 tris = 24 tris)
        EXPECT_GE(renderer.GetStats().triangles, 24u);

        renderer.Shutdown();
        EXPECT_FALSE(renderer.IsInitialized());
    }

    manager.Shutdown();
}

TEST(NVRHITests, PipelineCacheFailedShadersSuppression) {
    auto& cache = NVRHIPipelineCache::Get();
    cache.Init();
    cache.ClearFailedShaders();

    ShaderCompileOptions invalidOpt;
    invalidOpt.source = "this is completely invalid hlsl syntax that must fail!";
    invalidOpt.entryPoint = "main";
    invalidOpt.stage = nvrhi::ShaderType::Pixel;
    invalidOpt.targetBackend = NVRHIBackend::D3D12;
    invalidOpt.debugName = "InvalidTestShader";

    EXPECT_FALSE(cache.IsShaderFailed(invalidOpt));

    std::atomic<bool> completed{false};
    std::atomic<bool> compileSuccess{true};

    cache.EnqueueShaderCompileAsync(invalidOpt, [&](bool success) {
        compileSuccess = success;
        completed = true;
    });

    // Wait for worker compilation to fail
    int timeout = 0;
    while (!completed && timeout < 200) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        timeout++;
    }

    EXPECT_TRUE(completed);
    EXPECT_FALSE(compileSuccess);
    EXPECT_TRUE(cache.IsShaderFailed(invalidOpt));

    // Now test that subsequent Enqueue calls immediately early-return and don't re-dispatch
    bool immediateCalled = false;
    bool immediateSuccess = true;
    cache.EnqueueShaderCompileAsync(invalidOpt, [&](bool success) {
        immediateCalled = true;
        immediateSuccess = success;
    });

    EXPECT_TRUE(immediateCalled);
    EXPECT_FALSE(immediateSuccess);

    // Invalidation / Clear should reset the failure status
    cache.ClearFailedShaders();
    EXPECT_FALSE(cache.IsShaderFailed(invalidOpt));
}

TEST(NVRHITests, EditorGridOverlayRendersWithoutErrors) {
    auto& manager = NVRHIDeviceManager::Get();

    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 640;
    config.height = 480;
    config.windowHandle = nullptr;
    config.enableValidation = true;

    bool initSuccess = manager.Init(config);
    EXPECT_TRUE(initSuccess);

    {
        NVRHIViewport vp(640, 480);
        NVRHISceneRenderer renderer;
        EXPECT_TRUE(renderer.Init());
        renderer.SetRenderPath(NVRHIRenderPath::Deferred);
        renderer.SetEnableEditorOverlays(true);
        renderer.SetShowGrid(true);
        EXPECT_TRUE(renderer.IsShowGrid());
        EXPECT_TRUE(renderer.InitOverlayPipelines());

        auto scene = std::make_shared<Scene>();
        glm::mat4 view = glm::lookAt(glm::vec3(5.0f, 5.0f, 5.0f), glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(45.0f), 640.0f / 480.0f, 0.1f, 1000.0f);

        renderer.RenderScene(scene, view, proj, &vp, 0.016f);
        EXPECT_GE(renderer.GetStats().drawCalls, 1u);

        renderer.SetShowGrid(false);
        EXPECT_FALSE(renderer.IsShowGrid());
        renderer.RenderScene(scene, view, proj, &vp, 0.016f);

        renderer.Shutdown();
    }

    manager.Shutdown();
}

TEST(NVRHITests, DeferredRollingSphere_MultiplePlayStopPlayCycles) {
    const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
    const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
    if (!std::filesystem::exists(levelPath)) {
        GTEST_SKIP() << "RollingCubeGame project not present";
    }

    struct ScopedEnv {
        std::string PrevRoot;
        bool HadTaskScheduler = false;
        explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
            VFS::SetActiveProjectRoot(p);
            Input::SetHeadlessMode(true);
            HadTaskScheduler = TaskScheduler::Get().IsRunning();
            if (!HadTaskScheduler) {
                TaskScheduler::Get().Initialize(4);
            }
        }
        ~ScopedEnv() {
            Input::SetHeadlessMode(false);
            if (!HadTaskScheduler && TaskScheduler::Get().IsRunning()) {
                TaskScheduler::Get().Shutdown();
            }
            VFS::SetActiveProjectRoot(PrevRoot);
        }
    } envGuard(projRoot.string());

    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 640;
    config.height = 480;
    config.windowHandle = nullptr;
    config.enableValidation = true;
    ASSERT_TRUE(manager.Init(config));

    PhysicsWorld3D::Init();
    ScriptEngine::Init();

    {
        NVRHIViewport vp(640, 480);
        NVRHISceneRenderer renderer;
        ASSERT_TRUE(renderer.Init());
        renderer.SetRenderPath(NVRHIRenderPath::Deferred);
        renderer.SetEnableEditorOverlays(true);
        renderer.SetShowGrid(true);

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));

        glm::mat4 editView = glm::lookAt(glm::vec3(0.0f, 4.0f, 11.5f), glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 editProj = glm::perspective(glm::radians(60.0f), 640.0f / 480.0f, 0.1f, 1000.0f);

        for (int cycle = 0; cycle < 3; ++cycle) {
            // Render Edit frames
            renderer.SetEnableEditorOverlays(true);
            renderer.SetShowGrid(true);
            for (int f = 0; f < 5; ++f) {
                TaskScheduler::Get().FlushWorkerQueues();
                renderer.RenderScene(sceneManager.GetActiveScene(), editView, editProj, &vp, 0.016f);
                TaskScheduler::Get().DispatchMainThread();
            }

            // Enter Play Mode
            sceneManager.OnScenePlay();
            renderer.ResetTemporalHistory();
            renderer.SetEnableEditorOverlays(false);
            renderer.SetShowGrid(false);

            auto playScene = sceneManager.GetActiveScene();
            ASSERT_NE(playScene, nullptr);
            playScene->OnViewportResize(640, 480);

            for (int f = 0; f < 30; ++f) {
                Input::BeginHeadlessFrame();
                Input::InjectKeyState(KeyCode::W, f >= 10);
                TaskScheduler::Get().FlushWorkerQueues();
                playScene->UpdateRuntime(1.0f / 60.0f);
                playScene->UpdateCameras();
                TaskScheduler::Get().DispatchMainThread();
                renderer.RenderScene(playScene, playScene->GetViewMatrix(), playScene->GetProjectionMatrix(), &vp, 1.0f / 60.0f);
            }

            // Stop Play Mode
            sceneManager.OnSceneStop();
            renderer.ResetTemporalHistory();
        }

        renderer.Shutdown();
    }

    PhysicsWorld3D::Shutdown();
    manager.Shutdown();
}

TEST(NVRHITests, DeferredRollingSphere_LongPlaySession10Seconds) {
    const std::filesystem::path projRoot = "c:/Users/anasr/Documents/Engivix/Projects/RollingCubeGame";
    const std::filesystem::path levelPath = projRoot / "Content" / "Levels" / "Default.exlvl";
    if (!std::filesystem::exists(levelPath)) {
        GTEST_SKIP() << "RollingCubeGame project not present";
    }

    struct ScopedEnv {
        std::string PrevRoot;
        bool HadTaskScheduler = false;
        explicit ScopedEnv(const std::string& p) : PrevRoot(VFS::GetActiveProjectRoot()) {
            VFS::SetActiveProjectRoot(p);
            Input::SetHeadlessMode(true);
            HadTaskScheduler = TaskScheduler::Get().IsRunning();
            if (!HadTaskScheduler) {
                TaskScheduler::Get().Initialize(4);
            }
        }
        ~ScopedEnv() {
            Input::SetHeadlessMode(false);
            if (!HadTaskScheduler && TaskScheduler::Get().IsRunning()) {
                TaskScheduler::Get().Shutdown();
            }
            VFS::SetActiveProjectRoot(PrevRoot);
        }
    } envGuard(projRoot.string());

    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 1280;
    config.height = 720;
    config.windowHandle = nullptr;
    config.enableValidation = true;
    ASSERT_TRUE(manager.Init(config));

    PhysicsWorld3D::Init();
    ScriptEngine::Init();
    PerformanceDiagnosticsManager::Get().Initialize();

    {
        NVRHIViewport vp(1280, 720);
        NVRHISceneRenderer renderer;
        ASSERT_TRUE(renderer.Init());
        renderer.SetRenderPath(NVRHIRenderPath::Deferred);

        SceneManager sceneManager;
        ASSERT_TRUE(sceneManager.LoadScene(levelPath.string()));
        sceneManager.OnScenePlay();
        renderer.ResetTemporalHistory();
        renderer.SetEnableEditorOverlays(false);
        renderer.SetShowGrid(false);

        auto playScene = sceneManager.GetActiveScene();
        ASSERT_NE(playScene, nullptr);
        playScene->OnViewportResize(1280, 720);

        constexpr float dt = 1.0f / 60.0f;
        // Simulate 10 full seconds (600 frames) of active Play Mode gameplay (past 3s/5s marks).
        for (int f = 0; f < 600; ++f) {
            Input::BeginHeadlessFrame();
            Input::InjectKeyState(KeyCode::W, (f % 180) < 140);
            Input::InjectKeyState(KeyCode::D, (f >= 120 && f < 220));
            Input::InjectKeyState(KeyCode::Space, (f % 90) == 15);
            Input::InjectKeyState(KeyCode::Q, (f >= 240 && f < 300));
            Input::InjectKeyState(KeyCode::R, f == 450);

            TaskScheduler::Get().FlushWorkerQueues();
            manager.BeginFrame();
            PerformanceDiagnosticsManager::Get().Update(dt, sceneManager);
            Engivix::UI::FInputGlyphManager::Get().Tick(dt);
            playScene->UpdateRuntime(dt);
            playScene->UpdateCameras();
            TaskScheduler::Get().DispatchMainThread();

            renderer.RenderScene(playScene, playScene->GetViewMatrix(), playScene->GetProjectionMatrix(), &vp, dt);
            manager.Present();
        }

        auto sphere = playScene->FindEntityByTag("RollingSphere");
        EXPECT_TRUE(static_cast<bool>(sphere));
        sceneManager.OnSceneStop();
        renderer.Shutdown();
    }

    PerformanceDiagnosticsManager::Get().Shutdown();
    PhysicsWorld3D::Shutdown();
    manager.Shutdown();
}

TEST(NVRHITests, MaskedMaterialGBufferShadowAndForwardExecuteWithoutErrors) {
    // Create a temporary 2x2 RGBA TGA inside the workspace root so VFS permits reading it.
    const std::filesystem::path tempTex =
        std::filesystem::current_path() / "engivix_masked_cutout_test.tga";
    {
        uint8_t tgaHeader[18] = {};
        tgaHeader[2] = 2;    // Uncompressed true-color
        tgaHeader[12] = 2;   // Width = 2
        tgaHeader[14] = 2;   // Height = 2
        tgaHeader[16] = 32;  // 32 bpp (BGRA)
        tgaHeader[17] = 8;   // 8 alpha bits
        const uint8_t bgra[16] = {
            0, 200, 0, 255,   0, 200, 0, 255,
            0,   0, 0,   0,   0,   0, 0,   0
        };
        std::ofstream out(tempTex, std::ios::binary | std::ios::trunc);
        ASSERT_TRUE(out.is_open());
        out.write(reinterpret_cast<const char*>(tgaHeader), sizeof(tgaHeader));
        out.write(reinterpret_cast<const char*>(bgra), sizeof(bgra));
    }

    const AssetHandle texHandle = AssetManager::ImportAsset(tempTex.string());
    ASSERT_NE(static_cast<uint64_t>(texHandle), 0u);

    auto defaultMaskedMat = CreateRef<MaterialAsset>();
    defaultMaskedMat->Properties.BlendMode = EBlendMode::Masked;
    defaultMaskedMat->Properties.TwoSided = true;
    defaultMaskedMat->Properties.OpacityMaskClipValue = 0.5f;
    defaultMaskedMat->Data.SetTexture("AlbedoMap", texHandle);
    defaultMaskedMat->Data.SetColor("BaseColor", glm::vec4(0.2f, 0.8f, 0.2f, 1.0f));
    const AssetHandle defaultMatHandle = AssetHandle();
    AssetManager::AddAssetToCache(defaultMatHandle, defaultMaskedMat);

    auto customMaskedMat = CreateRef<MaterialAsset>();
    customMaskedMat->Properties.BlendMode = EBlendMode::Masked;
    customMaskedMat->Properties.TwoSided = true;
    customMaskedMat->Properties.OpacityMaskClipValue = 0.4f;
    customMaskedMat->StaticKey = 0xCAFEBEEF12345678ULL;
    customMaskedMat->Data.SetTexture("AlbedoMap", texHandle);
    customMaskedMat->CompiledHLSL = R"(
MaterialInputs ComputeMaterial(PSInput input) {
    MaterialInputs mat = MakeDefaultMaterialInputs();
    mat.BaseColor = float3(0.2, 0.8, 0.2);
    mat.Opacity = input.uv.x;
    return mat;
}
)";
    const AssetHandle customMatHandle = AssetHandle();
    AssetManager::AddAssetToCache(customMatHandle, customMaskedMat);

    auto runBackend = [&](NVRHIBackend backend) {
        auto& manager = NVRHIDeviceManager::Get();
        NVRHIDeviceConfig config;
        config.backend = backend;
        config.width = 320;
        config.height = 240;
        config.windowHandle = nullptr;
        config.enableValidation = true;
        ASSERT_TRUE(manager.Init(config));

        {
            NVRHIViewport vp(320, 240);
            NVRHISceneRenderer renderer;
            ASSERT_TRUE(renderer.Init());
            renderer.SetEnableEditorOverlays(false);
            renderer.SetShowGrid(false);

            auto scene = std::make_shared<Scene>();

            auto defaultFoliage = scene->CreateEntity("MaskedDefaultFoliage");
            auto& mr1 = defaultFoliage.AddComponent<MeshRendererComponent>();
            mr1.Material = defaultMatHandle;

            auto customFoliage = scene->CreateEntity("MaskedCustomFoliage");
            customFoliage.GetComponent<TransformComponent>().Translation = glm::vec3(2.0f, 0.0f, 0.0f);
            auto& mr2 = customFoliage.AddComponent<MeshRendererComponent>();
            mr2.Material = customMatHandle;

            auto sun = scene->CreateEntity("SunLight");
            auto& dl = sun.AddComponent<DirectionalLightComponent>();
            dl.Intensity = 3.0f;
            dl.CastLightShafts = false;

            const glm::mat4 view = glm::lookAt(glm::vec3(1.0f, 2.0f, 6.0f), glm::vec3(1.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::mat4 proj = glm::perspective(glm::radians(45.0f), 320.0f / 240.0f, 0.1f, 100.0f);

            // 1. Deferred (Default PBR GBuffer + Custom Graph GBuffer + Shadow Pre-Pass Masked)
            renderer.SetRenderPath(NVRHIRenderPath::Deferred);
            renderer.RenderScene(scene, view, proj, &vp, 0.016f);
            EXPECT_GE(renderer.GetStats().instances, 2u);
            EXPECT_GE(renderer.GetStats().shadowDrawCalls, 2u);

            // 2. Forward (StandardPBR Masked + Shadow Pre-Pass Masked)
            renderer.SetRenderPath(NVRHIRenderPath::Forward);
            renderer.RenderScene(scene, view, proj, &vp, 0.016f);
            EXPECT_GE(renderer.GetStats().instances, 2u);
            EXPECT_GE(renderer.GetStats().shadowDrawCalls, 2u);

            renderer.Shutdown();
        }

        manager.Shutdown();
    };

    runBackend(NVRHIBackend::D3D12);
    runBackend(NVRHIBackend::D3D11);

    AssetManager::RemoveAsset(defaultMatHandle);
    AssetManager::RemoveAsset(customMatHandle);
    AssetManager::RemoveAsset(texHandle);
    std::error_code ec;
    std::filesystem::remove(tempTex, ec);
}

TEST(NVRHITests, UploadCompressedBC7AndBC5TexturesOnD3D12AndD3D11) {
    std::error_code ec;
    std::filesystem::path dir = "cache/nvrhi_dds_test";
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);

    constexpr uint32_t W = 32, H = 32;
    std::vector<uint8_t> albedoPx(W * H * 4);
    std::vector<uint8_t> normalPx(W * H * 4);
    std::vector<uint8_t> roughPx(W * H * 4);
    for (uint32_t i = 0; i < W * H; ++i) {
        albedoPx[i * 4 + 0] = 200; albedoPx[i * 4 + 1] = 120; albedoPx[i * 4 + 2] = 60; albedoPx[i * 4 + 3] = 255;
        normalPx[i * 4 + 0] = 140; normalPx[i * 4 + 1] = 128; normalPx[i * 4 + 2] = 250; normalPx[i * 4 + 3] = 255;
        roughPx[i * 4 + 0] = 90;   roughPx[i * 4 + 1] = 90;   roughPx[i * 4 + 2] = 90;   roughPx[i * 4 + 3] = 255;
    }

    auto writeDDS = [](const std::string& path, const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, ETextureCompressFormat fmt) {
        std::vector<uint8_t> bytes;
        if (!TextureCompression::CompressRGBAToDDSMemory(rgba.data(), w, h, fmt, true, bytes)) return false;
        std::ofstream out(path, std::ios::binary);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        return out.good();
    };

    std::string albDDS = (dir / "Alb_BC7.dds").generic_string();
    std::string nrmDDS = (dir / "Nrm_BC5.dds").generic_string();
    std::string rghDDS = (dir / "Rgh_BC4.dds").generic_string();
    ASSERT_TRUE(writeDDS(albDDS, albedoPx, W, H, ETextureCompressFormat::BC7_UNORM_SRGB));
    ASSERT_TRUE(writeDDS(nrmDDS, normalPx, W, H, ETextureCompressFormat::BC5_UNORM));
    ASSERT_TRUE(writeDDS(rghDDS, roughPx,  W, H, ETextureCompressFormat::BC4_UNORM));

    AssetHandle hAlb = AssetManager::ImportAsset(albDDS);
    AssetHandle hNrm = AssetManager::ImportAsset(nrmDDS);
    AssetHandle hRgh = AssetManager::ImportAsset(rghDDS);
    ASSERT_NE(static_cast<uint64_t>(hAlb), 0u);
    ASSERT_NE(static_cast<uint64_t>(hNrm), 0u);
    ASSERT_NE(static_cast<uint64_t>(hRgh), 0u);

    auto mat = CreateRef<MaterialAsset>();
    AssetHandle hMat;
    mat->Handle = hMat;
    mat->Properties.BlendMode = EBlendMode::Opaque;
    mat->SetColor("AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f });
    mat->SetTexture("AlbedoMap", hAlb);
    mat->SetTexture("NormalMap", hNrm);
    mat->SetTexture("RoughnessMap", hRgh);
    AssetManager::AddAssetToCache(hMat, mat);

    auto runBackend = [&](NVRHIBackend backend) {
        auto& manager = NVRHIDeviceManager::Get();
        NVRHIDeviceConfig config;
        config.backend = backend;
        config.width = 256;
        config.height = 256;
        config.windowHandle = nullptr;
        config.enableValidation = true;
        ASSERT_TRUE(manager.Init(config));

        {
            NVRHIViewport vp(256, 256);
            NVRHISceneRenderer renderer;
            ASSERT_TRUE(renderer.Init());
            renderer.SetEnableEditorOverlays(false);
            renderer.SetShowGrid(false);

            auto scene = std::make_shared<Scene>();
            auto ent = scene->CreateEntity("DDSTestMesh");
            ent.AddComponent<MeshRendererComponent>().Material = hMat;

            auto sun = scene->CreateEntity("SunLight");
            sun.AddComponent<DirectionalLightComponent>().Intensity = 2.5f;

            const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 1.5f, 4.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
            const glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 100.0f);

            renderer.SetRenderPath(NVRHIRenderPath::Deferred);
            renderer.RenderScene(scene, view, proj, &vp, 0.016f);
            EXPECT_GE(renderer.GetStats().instances, 1u);

            renderer.SetRenderPath(NVRHIRenderPath::Forward);
            renderer.RenderScene(scene, view, proj, &vp, 0.016f);
            EXPECT_GE(renderer.GetStats().instances, 1u);

            renderer.Shutdown();
        }
        manager.Shutdown();
    };

    runBackend(NVRHIBackend::D3D12);
    runBackend(NVRHIBackend::D3D11);

    AssetManager::RemoveAsset(hMat);
    AssetManager::RemoveAsset(hAlb);
    AssetManager::RemoveAsset(hNrm);
    AssetManager::RemoveAsset(hRgh);
    std::filesystem::remove_all(dir, ec);
}

namespace {
    class PsoErrorCaptureSink : public spdlog::sinks::base_sink<std::mutex> {
    public:
        std::vector<std::string> Errors;
    protected:
        void sink_it_(const spdlog::details::log_msg& msg) override {
            if (msg.level < spdlog::level::err) return;
            std::string text(msg.payload.data(), msg.payload.size());
            if (text.find("Failed to create graphics pipeline") != std::string::npos ||
                text.find("Failed to create a graphics pipeline") != std::string::npos ||
                text.find("Failed to create binding layout") != std::string::npos ||
                text.find("duplicate bindings") != std::string::npos ||
                text.find("0x80070057") != std::string::npos) {
                Errors.push_back(std::move(text));
            }
        }
        void flush_() override {}
    };
}

TEST(NVRHITests, HeadlessD3D12CorePSOSmokeTest) {
    auto captureSink = std::make_shared<PsoErrorCaptureSink>();
    auto coreLogger = Log::GetCoreLogger();
    ASSERT_NE(coreLogger, nullptr);
    coreLogger->sinks().push_back(captureSink);

    auto removeSink = [&]() {
        auto& sinks = coreLogger->sinks();
        sinks.erase(std::remove(sinks.begin(), sinks.end(), captureSink), sinks.end());
    };

    auto& manager = NVRHIDeviceManager::Get();
    NVRHIDeviceConfig config;
    config.backend = NVRHIBackend::D3D12;
    config.width = 256;
    config.height = 256;
    config.windowHandle = nullptr;
    config.enableValidation = true;
    ASSERT_TRUE(manager.Init(config)) << (removeSink(), "D3D12 headless init failed");

    {
        NVRHIViewport vp(256, 256);
        NVRHISceneRenderer renderer;
        ASSERT_TRUE(renderer.Init()) << (removeSink(), "NVRHISceneRenderer::Init failed");
        renderer.SetEnableEditorOverlays(false);
        renderer.SetShowGrid(false);

        auto scene = std::make_shared<Scene>();

        // 1. Directional sun light (drives Shadow & ShadowMasked PSOs)
        auto sun = scene->CreateEntity("SmokeSun");
        sun.AddComponent<DirectionalLightComponent>().Intensity = 3.0f;

        // 2. Opaque static mesh (drives GBuffer + Shadow PSOs)
        auto opaqueEnt = scene->CreateEntity("SmokeOpaque");
        opaqueEnt.AddComponent<MeshRendererComponent>();

        // 3. Alpha-masked mesh (drives ShadowMasked PSO with g_BoneMatrices t9 binding)
        auto maskedMat = CreateRef<MaterialAsset>();
        maskedMat->Properties.BlendMode = EBlendMode::Masked;
        maskedMat->Properties.OpacityMaskClipValue = 0.5f;
        maskedMat->Properties.TwoSided = true;
        AssetHandle hMasked = 98765432101ULL;
        AssetManager::AddAssetToCache(hMasked, maskedMat);

        auto maskedEnt = scene->CreateEntity("SmokeMasked");
        maskedEnt.GetComponent<TransformComponent>().Translation = glm::vec3(2.0f, 0.5f, 0.0f);
        maskedEnt.AddComponent<MeshRendererComponent>().Material = hMasked;

        // 4. RibbonTrail VFX (drives RibbonTrail PSO)
        auto trailEnt = scene->CreateEntity("SmokeTrail");
        auto& trail = trailEnt.AddComponent<RibbonTrailComponent>();
        trail.Enabled = true;
        trail.Emitting = true;
        trail.PreviewSwing = true;

        // 5. VAT Instanced Crowd (drives VATCrowd PSO)
        auto crowdEnt = scene->CreateEntity("SmokeCrowd");
        crowdEnt.AddComponent<VATCrowdComponent>();

        const glm::mat4 view = glm::lookAt(glm::vec3(0.0f, 3.0f, 8.0f), glm::vec3(0.0f, 0.5f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::mat4 proj = glm::perspective(glm::radians(45.0f), 1.0f, 0.1f, 100.0f);

        renderer.SetRenderPath(NVRHIRenderPath::Deferred);
        renderer.RenderScene(scene, view, proj, &vp, 0.016f);
        renderer.RenderScene(scene, view, proj, &vp, 0.016f);

        renderer.Shutdown();
        AssetManager::RemoveAsset(hMasked);
    }

    manager.Shutdown();
    removeSink();

    if (!captureSink->Errors.empty()) {
        std::string joined;
        for (const auto& e : captureSink->Errors) {
            joined += "\n  - " + e;
        }
        FAIL() << "Headless D3D12 PSO smoke test captured " << captureSink->Errors.size() << " PSO error(s):" << joined;
    }
}
