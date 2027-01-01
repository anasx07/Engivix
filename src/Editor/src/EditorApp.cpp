// ENG_EXCLUDE_ENTRY_POINT
#include "EditorApp.h"
#include "Editor/EditorUI.h"
#include "Editor/EditorCamera.h"
#include "Editor/WelcomeScreen.h"
#include "Editor/SplashScreen.h"
#include "Editor/ContentBrowser/SContentBrowser.h"

#include "Editor/Panels/ViewportPanel/ViewportPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Managers/LayoutManager.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Layout/SDivider.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SProgressBar.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/EditorSupport/AutoSaveManager.h"
#include "Engivix/Core/ScalabilityManager.h"
#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/EditorSupport/SmartBuildStripper.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/ShaderCache.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/Plugin.h"
#include "Editor/Plugins/SkyBuilderPlugin.h"
#include "Editor/NativeDialogs.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Editor/Panels/MaterialEditorPanel/MaterialEditorPanel.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Editor/Panels/UIEditorPanel/UIEditorPanel.h"
#include "Editor/Panels/BehaviorTreeEditorPanel/BehaviorTreeEditorPanel.h"
#include "Editor/Scripting/Python/PythonEngine.h"
#include "Editor/Panels/AnimGraphEditorPanel/AnimGraphEditorPanel.h"
#include "Editor/Panels/ScriptEditorPanel/ScriptEditorPanel.h"
#include "Editor/Panels/KimodoPanel/KimodoMotionPanel.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "Editor/Panels/InputConfigEditorPanel/InputConfigEditorPanel.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "EngivixUI/Runtime/Renderer/NVRHIUIRenderer.h"
#include "Editor/Viewport/LevelViewportClient.h"

#include <glm/gtc/type_ptr.hpp>
#include <cstdlib>

namespace Engivix {

    EditorApp::EditorApp(CommandLineArgs args) : Engivix::Application(Engivix::EngineMode::Mode3D, args, true)
    {
        SplashScreen::Update(0.58f, "Initializing Project Manager & Workspace Subsystems...");

        ENG_INFO("Editor Application Created!");
        m_ProjectManager = std::make_unique<Engivix::ProjectManager>();
        m_EditorUI = std::make_unique<EditorUI>();

        SplashScreen::Update(0.64f, "Loading Built-in Engine Plugins & Extensions...");
        PluginManager::Get().RegisterBuiltin(std::make_unique<SkyBuilderPlugin>());

        SplashScreen::Update(0.68f, "Initializing Embedded Python Engine Subsystem...");
        PythonEngine::Init();

        // Parse CLI arguments for Graphics RHI Backend (Default: Direct3D 12 on Windows)
        NVRHIBackend selectedRHI = NVRHIBackend::D3D12;
        for (int i = 1; i < args.Count; ++i) {
            std::string arg = args[i];
            if (arg == "--dx12" || arg == "--d3d12" || arg == "-dx12") {
                selectedRHI = NVRHIBackend::D3D12;
            } else if (arg == "--vulkan" || arg == "--vk" || arg == "-vulkan") {
                selectedRHI = NVRHIBackend::Vulkan;
            } else if (arg == "--dx11" || arg == "--d3d11" || arg == "-dx11") {
                selectedRHI = NVRHIBackend::D3D11;
            } else if (arg == "--opengl" || arg == "--gl" || arg == "-opengl") {
                selectedRHI = NVRHIBackend::None;
            }
        }

        SplashScreen::Update(0.72f, "Configuring Direct3D 12 Quality Scalability...");
        SwitchRHIBackend(selectedRHI);

        {
            FramebufferSpecification previewSpec;
            previewSpec.Width = 426;
            previewSpec.Height = 240;
            previewSpec.Attachments = { FramebufferTextureFormat::RGBA16F, FramebufferTextureFormat::RED_INTEGER, FramebufferTextureFormat::Depth };
            m_EditorUI->GetState().CameraPreviewFramebuffer = Framebuffer::Create(previewSpec);
        }

        // Initialize Quality Scalability & Apply Active Quality Preset
        ScalabilityManager::Get().Init("Saved/ScalabilityConfig.json");
        ScalabilityManager::Get().ApplyCurrentQuality(GetRenderPipeline());

        GetSceneManager().SetOnSceneMetadataChangedCallback([this]() {
            UpdateWindowTitle();
        });

        GetEventBus().Subscribe<CommandHistoryChangedEvent, &EditorApp::OnCommandHistoryChanged>(this);

        // Register Shader Hot-Reload Shortcut (Ctrl+Shift+.)
        RegisterShortcut(KeyCode::Period, InputMod::Control | InputMod::Shift, [this]() {
            Engivix::UI::UILogger::info("Manual Shader Reload triggered via Ctrl+Shift+.");
            GetRenderPipeline().ReloadShaders();
            NVRHIPipelineCache::Get().InvalidatePipeline();
            if (m_EditorUI && m_EditorUI->GetState().NvrhiSceneRenderer) {
                m_EditorUI->GetState().NvrhiSceneRenderer->InvalidatePipelines();
            }
        });

        // Initialize Asynchronous Shader File Watcher (OS-level non-blocking background notifications)
        auto shaderChangeCallback = [this](const std::string& path, const std::string& action) {
            if (!path.ends_with(".exsh") && !path.ends_with(".hlsl")) {
                return;
            }

            std::string filename = std::filesystem::path(path).filename().string();
            ENG_CORE_INFO("[ShaderWatcher] Detected change in shader file: '{}' (action: {})", filename, action);

            // Recompile modified .exsh / .hlsl files in worker threads via TaskScheduler
            if (Service<TaskScheduler>::IsRegistered()) {
                TaskScheduler::Get().Enqueue([path, filename, this]() {
                    std::ifstream file(path);
                    if (!file.is_open()) return;
                    std::stringstream buffer;
                    buffer << file.rdbuf();
                    std::string source = buffer.str();
                    if (source.empty()) return;

                    if (path.ends_with(".hlsl")) {
                        NVRHIBackend backend = NVRHIContext::GetBackend();
                        if (backend != NVRHIBackend::None) {
                            ShaderCompileOptions opt;
                            opt.source = source;
                            opt.targetBackend = backend;
                            opt.debugName = filename;

                            if (filename == "ParticleSimulate.hlsl") {
                                opt.stage = nvrhi::ShaderType::Compute;
                                opt.entryPoint = "ParticleSimulateCS";
                            } else if (filename == "RayTracing.hlsl") {
                                opt.stage = nvrhi::ShaderType::Compute;
                                opt.entryPoint = "RayTracedReflectionsCS";
                            } else if (filename.find("CS") != std::string::npos || filename.find("Cull") != std::string::npos || filename.find("HiZ") != std::string::npos || filename.find("Simulate") != std::string::npos) {
                                opt.stage = nvrhi::ShaderType::Compute;
                                opt.entryPoint = "main";
                            } else {
                                opt.stage = nvrhi::ShaderType::Pixel;
                                opt.entryPoint = "mainPS";
                                if (filename == "DeferredShading.hlsl") opt.entryPoint = "deferredLightingPS";
                                else if (filename == "ProceduralSky.hlsl") opt.entryPoint = "skyPS";
                                else if (filename == "PostProcess.hlsl") opt.entryPoint = "compositePS";
                                else if (filename == "DeferredDecal.hlsl") opt.entryPoint = "decalPS";
                                else if (filename == "DepthOfField.hlsl") opt.entryPoint = "dofPS";
                                else if (filename == "MotionBlur.hlsl") opt.entryPoint = "motionBlurPS";
                                else if (filename == "SSGI.hlsl") opt.entryPoint = "ssgiPS";
                                else if (filename == "SSR.hlsl") opt.entryPoint = "ssrPS";
                                else if (filename == "SubsurfaceScattering.hlsl") opt.entryPoint = "subsurfacePS";
                                else if (filename == "TAA.hlsl") opt.entryPoint = "taaPS";
                                else if (filename == "VolumetricClouds.hlsl") opt.entryPoint = "cloudsPS";
                                else if (filename == "VolumetricFog.hlsl") opt.entryPoint = "volumetricFogPS";
                                else if (filename == "ParticleRender.hlsl") opt.entryPoint = "particlePS";
                            }

                            auto res = NVRHIShaderCompiler::Compile(opt);
                            if (!res.success && !res.errorMessage.empty()) {
                                ENG_CORE_DEBUG("[ShaderHotReload] Worker verification diagnostic for '{}': {}", filename, res.errorMessage);
                            }
                        }
                    }

                    TaskScheduler::Get().EnqueueMainThread([path, filename, this]() {
                        Engivix::UI::UILogger::info("Shader modified on disk ({}). Hot-reloading and invalidating PSOs...", filename);

                        NVRHIPipelineCache::Get().InvalidatePipeline(filename);
                        if (m_EditorUI && m_EditorUI->GetState().NvrhiSceneRenderer) {
                            m_EditorUI->GetState().NvrhiSceneRenderer->InvalidatePipelines(filename);
                        }

                        if (path.ends_with(".exsh")) {
                            GetRenderPipeline().ReloadShaders();
                        }

                        Engivix::UI::UILogger::info("Shader hot-reloaded successfully: {}", filename);
                    });
                });
            } else {
                NVRHIPipelineCache::Get().InvalidatePipeline(filename);
                if (m_EditorUI && m_EditorUI->GetState().NvrhiSceneRenderer) {
                    m_EditorUI->GetState().NvrhiSceneRenderer->InvalidatePipelines(filename);
                }
                if (path.ends_with(".exsh")) {
                    GetRenderPipeline().ReloadShaders();
                }
            }
        };

        std::vector<std::string> shaderCandidateDirs = {
            "Shaders",
            "../../../Shaders",
            "../../Shaders",
            "../Shaders",
            "EngineContent/Shaders",
            "EngineContent/Shaders/NVRHI",
            "../../../EngineContent/Shaders",
            "../../../EngineContent/Shaders/NVRHI",
            "../../EngineContent/Shaders",
            "../EngineContent/Shaders",
            VFS::Resolve("EngineContent/Shaders"),
            VFS::Resolve("assets/shaders")
        };

        std::unordered_set<std::string> watchedCanonicalDirs;
        for (const auto& candidate : shaderCandidateDirs) {
            if (candidate.empty()) continue;
            std::error_code ec;
            if (std::filesystem::exists(candidate, ec) && std::filesystem::is_directory(candidate, ec)) {
                std::string canonical = std::filesystem::canonical(candidate, ec).string();
                if (ec) {
                    canonical = std::filesystem::absolute(candidate).lexically_normal().string();
                }
                if (watchedCanonicalDirs.insert(canonical).second) {
                    try {
                        auto watcher = std::make_unique<FileWatcher>(canonical, shaderChangeCallback);
                        watcher->Start();
                        m_ShaderWatchers.push_back(std::move(watcher));
                        ENG_CORE_INFO("[EditorApp] Asynchronous shader file watcher active on '{}'", canonical);
                    } catch (const std::exception& ex) {
                        ENG_CORE_WARN("[EditorApp] Failed to start shader file watcher on '{}': {}", canonical, ex.what());
                    }
                }
            }
        }

        std::string projectToOpen;
        for (int i = 1; i < args.Count; ++i) {
            std::string arg = args[i];
            if ((arg == "--project" || arg == "-p") && i + 1 < args.Count) {
                projectToOpen = args[++i];
                break;
            } else if (std::filesystem::path(arg).extension() == ".exproj") {
                projectToOpen = arg;
                break;
            }
        }
        if (!projectToOpen.empty()) {
            if (std::filesystem::exists(projectToOpen) && std::filesystem::path(projectToOpen).extension() == ".exproj") {
                ENG_INFO("Editor opening project from command line: {}", projectToOpen);
            } else {
                ENG_WARN("Command-line argument specified project path does not exist or has invalid extension: {}", projectToOpen);
                projectToOpen.clear();
            }
        }

        SplashScreen::Update(0.78f, "Loading Project Metadata & Smart Asset Cache...");

        if (!projectToOpen.empty()) {
            OpenProject(projectToOpen);
        } else {
            std::string lastProject = m_ProjectManager->GetRecentProjects().empty() ? "" : m_ProjectManager->GetRecentProjects().front();
            
            // Fallback: check Saved/EditorLayout.json for last_project
            if (lastProject.empty() && std::filesystem::exists("Saved/EditorLayout.json")) {
                try {
                    std::ifstream layoutFile("Saved/EditorLayout.json");
                    if (layoutFile.is_open()) {
                        nlohmann::json lj = nlohmann::json::parse(layoutFile);
                        if (lj.contains("last_project")) {
                            std::string candidate = lj["last_project"].get<std::string>();
                            if (!candidate.empty() && std::filesystem::exists(candidate)) {
                                lastProject = candidate;
                            }
                        }
                    }
                } catch (...) {}
            }



            if (!lastProject.empty() && std::filesystem::exists(lastProject)) {
                OpenProject(lastProject);
            } else {
                ShowWelcomeScreen();
                SplashScreen::Close();
            }
        }

        SplashScreen::Update(0.98f, "Finalizing Viewport Presentation...");
    }

    void EditorApp::SetAutoSaveEnabled(bool e) {
        m_AutoSaveEnabled = e;
        AutoSaveManager::Get().SetEnabled(e);
    }

    void EditorApp::SetAutoSaveInterval(float sec) {
        m_AutoSaveIntervalSec = sec;
        AutoSaveManager::Get().SetIntervalSeconds(sec);
    }

    void EditorApp::SwitchRHIBackend(NVRHIBackend backend) {
        if (!m_EditorUI) return;
        auto& state = m_EditorUI->GetState();

        if (backend == NVRHIBackend::None) {
            state.UseNVRHIViewport = false;
            state.ActiveRHIBackend = NVRHIBackend::None;
            if (auto vp = state.Viewport.lock()) {
                vp->ClearCustomTexture();
                if (state.Framebuffer) {
                    vp->GetImage()->texture(state.Framebuffer->GetColorAttachmentRendererID());
                }
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            if (auto vp = state.TopViewport.lock()) {
                vp->ClearCustomTexture();
                if (state.TopFramebuffer) {
                    vp->GetImage()->texture(state.TopFramebuffer->GetColorAttachmentRendererID());
                }
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            if (auto vp = state.FrontViewport.lock()) {
                vp->ClearCustomTexture();
                if (state.FrontFramebuffer) {
                    vp->GetImage()->texture(state.FrontFramebuffer->GetColorAttachmentRendererID());
                }
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            if (auto vp = state.SideViewport.lock()) {
                vp->ClearCustomTexture();
                if (state.SideFramebuffer) {
                    vp->GetImage()->texture(state.SideFramebuffer->GetColorAttachmentRendererID());
                }
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            m_EditorUI->ShowNotification("Active RHI: OpenGL (Legacy)", 1);
            ENG_INFO("[EditorApp] Switched RHI Backend to OpenGL (Legacy)");
            return;
        }

        auto& devMgr = NVRHIDeviceManager::Get();
        if (!devMgr.IsInitialized() || devMgr.GetCurrentBackend() != backend) {
            if (devMgr.IsInitialized()) {
                state.NvrhiViewport.reset();
                state.NvrhiTopViewport.reset();
                state.NvrhiFrontViewport.reset();
                state.NvrhiSideViewport.reset();
                state.NvrhiCameraPreviewViewport.reset();
                state.NvrhiCameraPreviewRenderer.reset();
                state.NvrhiAuxSceneRenderer.reset();
                state.NvrhiSceneRenderer.reset();
                NVRHISceneRenderer::ShutdownStaticResources();
                devMgr.Shutdown();
            }
            NVRHIDeviceConfig config;
            config.backend = backend;
            uint32_t winW = Application::Get().GetWindowManager().GetWidth();
            uint32_t winH = Application::Get().GetWindowManager().GetHeight();
            config.width = winW > 0 ? winW : 1920;
            config.height = winH > 0 ? winH : 1080;
            config.windowHandle = Application::Get().GetWindowManager().GetNativeHandle();
            if (!config.windowHandle) {
                config.windowHandle = Application::Get().GetWindowManager().GetNativeWindow();
            }
#if defined(ENG_BUILD_DEBUG) || defined(_DEBUG)
            config.enableValidation = true;
            config.enableDebugRuntime = true;
#else
            config.enableValidation = false;
            config.enableDebugRuntime = false;
#endif
            if (!devMgr.Init(config)) {
                ENG_WARN("[EditorApp] Requested backend ({}) failed to initialize. Attempting Auto fallback...", (int)backend);
                config.backend = NVRHIBackend::Auto;
                if (!devMgr.Init(config)) {
                    ENG_ERROR("[EditorApp] All NVRHI backends failed to initialize. Falling back to OpenGL.");
                    state.UseNVRHIViewport = false;
                    state.ActiveRHIBackend = NVRHIBackend::None;
                    m_EditorUI->ShowNotification("Failed to initialize NVRHI Backend, using OpenGL", 3);
                    return;
                }
            }

            // Industry standard: Switch UI framework to run natively on NVRHI (D3D11/D3D12/Vulkan)
            if (m_UIBackend) {
                m_UIBackend->switchToNVRHIRenderer();
            }
        }

        auto mainFB = GetMainFramebuffer();
        uint32_t vpW = (mainFB && mainFB->GetSpecification().Width > 1) 
            ? mainFB->GetSpecification().Width 
            : static_cast<uint32_t>(state.ViewportRect.z > 1.0f ? state.ViewportRect.z : 1280);
        uint32_t vpH = (mainFB && mainFB->GetSpecification().Height > 1) 
            ? mainFB->GetSpecification().Height 
            : static_cast<uint32_t>(state.ViewportRect.w > 1.0f ? state.ViewportRect.w : 720);
        if (state.ViewportRect.z > 1.0f && state.ViewportRect.w > 1.0f) {
            vpW = static_cast<uint32_t>(state.ViewportRect.z);
            vpH = static_cast<uint32_t>(state.ViewportRect.w);
        }
        if (vpW < 1) vpW = 1280;
        if (vpH < 1) vpH = 720;

        if (!state.NvrhiViewport) {
            state.NvrhiViewport = std::make_shared<NVRHIViewport>(vpW, vpH);
        } else {
            state.NvrhiViewport->Resize(vpW, vpH);
        }

        if (!state.NvrhiSceneRenderer) {
            state.NvrhiSceneRenderer = std::make_shared<NVRHISceneRenderer>();
            state.NvrhiSceneRenderer->Init();
            state.NvrhiSceneRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
            // Enable ACES Filmic tone mapping + calibrated HDR bloom by default so high-emissive
            // objects (e.g. Portal_Orange_1) glow smoothly instead of hard-clipping.
            state.NvrhiSceneRenderer->SetPostProcessingEnabled(true);
            state.NvrhiSceneRenderer->SetBloomEnabled(true);
            state.NvrhiSceneRenderer->SetBloomThreshold(1.0f);
            state.NvrhiSceneRenderer->SetBloomIntensity(0.25f);
        }

        // Pre-warm camera preview renderer and visualizer mesh to eliminate first-time spawn freeze
        if (!state.NvrhiCameraPreviewRenderer) {
            state.NvrhiCameraPreviewRenderer = std::make_shared<NVRHISceneRenderer>();
            state.NvrhiCameraPreviewRenderer->Init();
            state.NvrhiCameraPreviewRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
            state.NvrhiCameraPreviewRenderer->SetEnableEditorOverlays(false);
        }
        if (!state.NvrhiAuxSceneRenderer) {
            state.NvrhiAuxSceneRenderer = std::make_shared<NVRHISceneRenderer>();
            state.NvrhiAuxSceneRenderer->Init();
            state.NvrhiAuxSceneRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
            state.NvrhiAuxSceneRenderer->SetEnableEditorOverlays(false);
        }
        if (!state.NvrhiCameraPreviewViewport) {
            state.NvrhiCameraPreviewViewport = std::make_shared<NVRHIViewport>(384, 216);
        }
        NVRHISceneRenderer::PreloadCameraVisualizerMesh();

        state.UseNVRHIViewport = true;
        state.ActiveRHIBackend = devMgr.GetCurrentBackend();

        if (auto vp = state.Viewport.lock()) {
            if (std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                vp->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        }

        std::string name = "OpenGL";
        if (state.ActiveRHIBackend == NVRHIBackend::D3D12) name = "NVRHI (Direct3D 12 - Default)";
        else if (state.ActiveRHIBackend == NVRHIBackend::D3D11) name = "NVRHI (Direct3D 11)";
        else if (state.ActiveRHIBackend == NVRHIBackend::Vulkan) name = "NVRHI (Vulkan)";

        m_EditorUI->ShowNotification("Active RHI: " + name, 1);
        ENG_INFO("[EditorApp] RHI Backend active: {} ({})", name, devMgr.GetAdapterName());
    }

    EditorApp::~EditorApp()
    {
        if (m_ShaderWatcher) {
            m_ShaderWatcher->Stop();
            m_ShaderWatcher.reset();
        }
        for (auto& watcher : m_ShaderWatchers) {
            if (watcher) {
                watcher->Stop();
            }
        }
        m_ShaderWatchers.clear();

        SplashScreen::Close();
        if (m_EditorUI) {
            m_EditorUI->SaveUserSettings();
            m_EditorUI->GetState().NvrhiViewport.reset();
            m_EditorUI->GetState().NvrhiTopViewport.reset();
            m_EditorUI->GetState().NvrhiFrontViewport.reset();
            m_EditorUI->GetState().NvrhiSideViewport.reset();
            m_EditorUI->GetState().NvrhiCameraPreviewViewport.reset();
            m_EditorUI->GetState().NvrhiCameraPreviewRenderer.reset();
            m_EditorUI->GetState().NvrhiAuxSceneRenderer.reset();
            m_EditorUI->GetState().NvrhiSceneRenderer.reset();
        }
        NVRHISceneRenderer::ShutdownStaticResources();

        MaterialEditorPanel::ClearActiveEditors();
        BlueprintEditorPanel::ClearActiveEditors();
        AnimGraphEditorPanel::ClearActiveEditors();
        BehaviorTreeEditorPanel::ClearActiveEditors();
        ScriptEditorPanel::ClearActiveEditors();
        KimodoMotionPanel::Shutdown();
        PythonEngine::Shutdown();
        NVRHIDeviceManager::Get().Shutdown();
        AutoSaveManager::Get().Shutdown();
        if (m_PackagingTask && m_PackagingTask->IsActive.load()) {
            m_PackagingTask->CancelRequested.store(true);
        }
        if (m_PackagingThread && m_PackagingThread->joinable()) {
            m_PackagingThread->join();
        }
    }

    void EditorApp::CleanupProjectSession()
    {
        AutoSaveManager::Get().Shutdown();

        // Clear all active asset editors from previous project
        MaterialEditorPanel::ClearActiveEditors();
        BlueprintEditorPanel::ClearActiveEditors();
        AnimGraphEditorPanel::ClearActiveEditors();
        BehaviorTreeEditorPanel::ClearActiveEditors();
        ScriptEditorPanel::ClearActiveEditors();

        if (m_EditorUI) {
            if (auto cb = m_EditorUI->GetContentBrowser()) {
                cb->clearRoots();
            }
            if (auto sel = m_EditorUI->GetSelectionState()) {
                sel->SetSelection(std::vector<entt::entity>{});
            }
            if (auto renderer = m_EditorUI->GetState().NvrhiSceneRenderer) {
                renderer->ClearSelectedEntities();
            }
            m_EditorUI->SetViewportHovered(false);
            m_EditorUI->GetState().ViewportRect = glm::vec4(0.0f);
        }
        Input::SetCursorMode(CursorMode::Normal);

        const std::string previousProjectRoot = VFS::GetActiveProjectRoot();
        VFS::Unmount("Content");
        VFS::Unmount("project_content");
        VFS::Unmount("Project");
        VFS::Unmount("project");
        VFS::SetActiveProjectRoot("");

        AssetManager::ClearProjectAssets(previousProjectRoot);
        AssetRegistry::ClearProjectAssets(previousProjectRoot);
        CommandHistory::Clear();
    }

    void EditorApp::ShowWelcomeScreen()
    {
        CleanupProjectSession();

        auto welcome = Engivix::WelcomeScreen::Build([this](const std::string& path) {
            OpenProject(path);
        }, [this](const std::string& folder, const std::string& name, const std::string& lang, const std::string& mode, const std::string& tmpl) {
                m_ProjectManager->CreateNewProject(folder, name, lang, mode, tmpl);
                std::string projFilePath = (std::filesystem::path(folder) / name / (name + ".exproj")).string();
                OpenProject(projFilePath);
        }, m_ProjectManager->GetRecentProjects(), "");

        if (m_UIBackend.get() != nullptr) {
            m_UIBackend->setRootWidget(welcome);
        }
    }

    void EditorApp::OpenProject(const std::string& path)
    {
        if (m_EditorUI) {
            m_EditorUI->SaveUserSettings();
        }

        CleanupProjectSession();

        m_ProjectManager->OpenProject(path);
        ENG_CORE_INFO("Opened Project: {}", path);

        // Create default Content folder structure if missing
        std::string projectDir = std::filesystem::path(path).parent_path().string();
        std::filesystem::create_directories(projectDir + "/Content/Levels");
        std::filesystem::create_directories(projectDir + "/Content/Models");
        std::filesystem::create_directories(projectDir + "/Content/Materials");
        std::filesystem::create_directories(projectDir + "/Content/Textures");
        std::filesystem::create_directories(projectDir + "/Content/Blueprints");
        std::filesystem::create_directories(projectDir + "/Content/Prefabs");
        std::filesystem::create_directories(projectDir + "/Content/Animations");
        std::filesystem::create_directories(projectDir + "/Content/Scripts");
        std::filesystem::create_directories(projectDir + "/Content/UI");

        // Ensure default input profile exists in Config/ and Content/ and load into runtime Input
        ProjectManager::SetupDefaultInputProfile(projectDir);
        ProjectManager::LoadInputProfile(projectDir);

        // VFS project mounts & active project root
        VFS::Mount("Content", projectDir + "/Content");
        VFS::Mount("project_content", projectDir + "/Content");
        VFS::Mount("Project", projectDir);
        VFS::Mount("project", projectDir);
        VFS::SetActiveProjectRoot(projectDir);

        std::string mode = m_ProjectManager->GetProjectMode();
        m_Mode = (mode == "3D") ? Engivix::EngineMode::Mode3D : Engivix::EngineMode::Mode2D;

        std::string lastLevel = m_ProjectManager->GetLastLevel();
        std::string levelToLoad = lastLevel;
        std::filesystem::path contentRoot = std::filesystem::path(projectDir) / "Content";

        auto settings = m_ProjectManager->GetSettings();
        if (settings.StartupLevel.empty() || settings.StartupLevel == "None") {
            std::vector<std::string> levels;
            try {
                if (std::filesystem::exists(contentRoot)) {
                    for (const auto& entry : std::filesystem::recursive_directory_iterator(contentRoot)) {
                        if (entry.is_regular_file() && entry.path().extension() == ".exlvl") {
                            levels.push_back(entry.path().filename().string());
                        }
                    }
                }
            } catch (...) {}

            if (levels.size() == 1) {
                settings.StartupLevel = levels[0];
                m_ProjectManager->SaveSettings(settings);
                ENG_CORE_INFO("Automatically set startup level to only available level: {}", levels[0]);
                Engivix::UI::UILogger::info("Auto-assigned default Startup Level: {}", levels[0]);
            }
        }

        if (levelToLoad.empty() || !std::filesystem::exists(levelToLoad)) {
            std::string startupLevelName = m_ProjectManager->GetSettings().StartupLevel;
            if (!startupLevelName.empty() && startupLevelName != "None") {
                // Industry-standard resolution: strictly inside <ProjectDir>/Content/ (never build/, Saved/, Dist/, etc.)
                std::vector<std::filesystem::path> directCandidates = {
                    contentRoot / "Levels" / startupLevelName,
                    contentRoot / startupLevelName,
                    std::filesystem::path(projectDir) / startupLevelName
                };
                for (const auto& cand : directCandidates) {
                    if (std::filesystem::is_regular_file(cand)) {
                        levelToLoad = cand.lexically_normal().string();
                        break;
                    }
                }
                if (levelToLoad.empty() && std::filesystem::exists(contentRoot)) {
                    try {
                        for (auto const& dir_entry : std::filesystem::recursive_directory_iterator(contentRoot)) {
                            if (dir_entry.is_regular_file() && dir_entry.path().filename().string() == startupLevelName) {
                                levelToLoad = dir_entry.path().lexically_normal().string();
                                break;
                            }
                        }
                    } catch (...) {}
                }
            }
        }

        SplashScreen::Update(0.84f, "Loading Active Scene & ECS Entities...");
        ENG_INFO("[TRACE] Loading scene...");
        if (!levelToLoad.empty() && std::filesystem::exists(levelToLoad)) {
            LoadScene(levelToLoad);
        } else {
            NewSceneOptions options;
            options.Name = "Default";
            options.Is2D = (m_Mode == Engivix::EngineMode::Mode2D);
            NewScene(options);
        }

        // --- Suggestion 1: Prewarm Scene Materials, Textures & Shaders during Splash Screen ---
        if (auto scene = GetSceneManager().GetActiveScene()) {
            if (m_EditorUI && m_EditorUI->GetState().NvrhiSceneRenderer) {
                m_EditorUI->GetState().NvrhiSceneRenderer->PrewarmSceneMaterials(scene, [](float progress, const std::string& status) {
                    SplashScreen::Update(progress, status);
                });
            }
        }

        // Initialize AutoSave & Safety Crash Recovery
        AutoSaveManager::Get().Initialize(projectDir, GetSceneManager().GetActiveLevelPath(), &GetSceneManager());
        AutoSaveManager::Get().SetEnabled(m_AutoSaveEnabled);
        AutoSaveManager::Get().SetIntervalSeconds(m_AutoSaveIntervalSec);
        
        SplashScreen::Update(0.92f, "Building Slate Editor Docking Layout...");
        ENG_INFO("[TRACE] Scene loaded, building Editor UI...");

        auto editorRoot = m_EditorUI->Build(path, GetSceneManager().GetActiveLevelPath(), [this]() {
            ShowWelcomeScreen();
        });
        ENG_INFO("[TRACE] Editor UI Built, loading user settings...");
        
        SplashScreen::Update(0.96f, "Restoring User Settings & Panels...");
        m_EditorUI->LoadUserSettings();
        SetViewportGridVisible(m_ProjectManager->GetViewportGridForLevel(GetSceneManager().GetActiveLevelPath()), false);

        // Immediately set the root widget so Frame 1 renders the complete editor UI
        if (m_UIBackend.get() != nullptr) {
            m_UIBackend->setRootWidget(editorRoot);
        }
        if (editorRoot) {
            editorRoot->invalidateLayout();
        }
        Engivix::UI::LayoutManager::get().processLayout();

        SubmitPostFrameTask([this]() {
            // Check for Crash Recovery
            if (AutoSaveManager::Get().HasRecoverySession()) {
                auto recoveryInfo = AutoSaveManager::Get().GetRecoveryInfo();
                SubmitPostFrameTask([this, recoveryInfo]() {
                    using namespace Engivix::UI;

                    Ref<SModalDialog> modal;
                    SAssignNew(modal, SModalDialog)
                        .title("Crash Recovery — Session Preserved")
                        .size(glm::vec2(540.0f, 255.0f));

                    // 1. Reassuring Shield Banner
                    auto shieldBanner = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.08f, 0.14f, 0.20f, 0.95f))
                        .borderColor(glm::vec4(0.25f, 0.65f, 0.95f, 0.85f))
                        .borderThickness(1.0f)
                        .cornerSpec(CornerSpec().setRadii(4.0f, 4.0f, 4.0f, 4.0f))
                        .padding(12, 10)
                        .content(HStack().spacing(12).Children(
                            Icon("shield-alert").iconSize(28).color(glm::vec4(0.35f, 0.80f, 1.0f, 1.0f)).vCenter(),
                            VStack().spacing(4).Children(
                                Text("Autosaved Session Detected!")
                                    .bold().fontSize(13.0f).color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f)),
                                Text("Engivix detected an unexpected shutdown or crash during your previous session.")
                                    .fontSize(11.5f).color(glm::vec4(0.85f, 0.90f, 0.95f, 1.0f)),
                                Text("A safe snapshot of your work was preserved automatically.")
                                    .fontSize(11.0f).color(glm::vec4(0.40f, 0.85f, 0.65f, 1.0f))
                            )
                        ).widget);

                    // 2. Affected level and timestamp details
                    std::string displayLevelName = recoveryInfo.OriginalLevelPath.empty()
                        ? "Untitled Level"
                        : std::filesystem::path(recoveryInfo.OriginalLevelPath).filename().string();

                    std::string timeString = !recoveryInfo.FullDateTime.empty()
                        ? recoveryInfo.FullDateTime
                        : (!recoveryInfo.FormattedTime.empty() ? recoveryInfo.FormattedTime : "Recent Session");

                    auto detailsBox = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.04f, 0.04f, 0.05f, 0.9f))
                        .borderColor(glm::vec4(0.22f, 0.22f, 0.26f, 0.6f))
                        .borderThickness(1.0f)
                        .cornerSpec(CornerSpec().setRadii(4.0f, 4.0f, 4.0f, 4.0f))
                        .padding(10, 8)
                        .content(VStack().spacing(4).Children(
                            HStack().spacing(6).Children(
                                Icon("file-text").iconSize(14).color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f)).vCenter(),
                                Text("Affected Level:").bold().color(editor::EditorColors::TextSecondary).fontSize(11.5f),
                                Text(displayLevelName).bold().color(glm::vec4(0.95f, 0.95f, 1.0f, 1.0f)).fontSize(11.5f)
                            ),
                            HStack().spacing(6).Children(
                                Icon("clock").iconSize(14).color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f)).vCenter(),
                                Text("Autosaved on:").bold().color(editor::EditorColors::TextSecondary).fontSize(11.5f),
                                Text(timeString).color(glm::vec4(0.95f, 0.85f, 0.45f, 1.0f)).fontSize(11.5f)
                            )
                        ).widget);

                    // 3. Action Buttons
                    auto keepOriginalBtn = SNew(SButton)
                        .style(editor::EditorStyles::SecondaryButton())
                        .content(HStack().spacing(6).Children(
                            Icon("x").iconSize(14).color(editor::EditorColors::TextSecondary).vCenter(),
                            Text("Keep Original File").color(editor::EditorColors::TextPrimary).bold().fontSize(12.0f).vCenter()
                        ).widget)
                        .onClicked([modal]() {
                            AutoSaveManager::Get().DiscardRecovery();
                            EditorUI::ShowNotification("Recovery backup discarded. Original level retained.", 0);
                            Engivix::UI::UILogger::info("Crash recovery discarded by user.");
                            modal->close();
                        })
                        .h(32.0f);

                    auto restoreBtn = SNew(SButton)
                        .style(editor::EditorStyles::PrimaryButton())
                        .content(HStack().spacing(6).Children(
                            Icon("rotate-ccw").iconSize(14).color(glm::vec4(1.0f)).vCenter(),
                            Text("Restore Autosaved Level").color(glm::vec4(1.0f)).bold().fontSize(12.0f).vCenter()
                        ).widget)
                        .onClicked([this, modal, timeString]() {
                            if (AutoSaveManager::Get().RestoreSession(GetSceneManager())) {
                                SetSceneDirty(true);
                                std::string restoredPath = GetSceneManager().GetActiveLevelPath();
                                if (!restoredPath.empty() && m_ProjectManager) {
                                    m_ProjectManager->AddRecentLevel(restoredPath);
                                }
                                OutlinerPanel::Refresh(m_EditorUI.get());
                                if (auto vp = m_EditorUI->GetState().Viewport.lock()) {
                                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                                }
                                EditorUI::ShowNotification("Successfully restored autosaved session from [" + timeString + "]!", 1);
                                Engivix::UI::UILogger::info("Restored autosaved session from [{}].", timeString);
                            } else {
                                EditorUI::ShowNotification("Failed to restore autosaved session file.", 3);
                            }
                            modal->close();
                        })
                        .h(32.0f);

                    auto buttonRow = HStack().spacing(10).Children(
                        Box().Children(keepOriginalBtn).grow(1.0f),
                        Box().Children(restoreBtn).grow(1.3f)
                    );

                    auto dialogContent = VStack().spacing(10).p(12).Children(
                        Box().autoHeight().Children(shieldBanner),
                        Box().autoHeight().Children(detailsBox),
                        Box().h(2.0f),
                        Box().autoHeight().Children(buttonRow)
                    );

                    modal->setContent(dialogContent.widget);
                    modal->show();
                });
            }
        });
        ENG_INFO("[TRACE] OpenProject finished.");
    }

    void EditorApp::SaveScene()
    {
        const std::string& path = GetSceneManager().GetActiveLevelPath();
        if (path.empty() || (path.find(".exlvl") == std::string::npos && path.find(".escene") == std::string::npos && path.find(".scene") == std::string::npos)) {
            m_EditorUI->ShowSaveAsModal(m_ProjectManager->GetActiveProjectPath());
            return;
        }

        ENG_CORE_INFO("Saving Scene to: {}", path);
        Engivix::UI::UILogger::info("Saving Scene: {}", path);

        GetSceneManager().SaveScene();
        m_ProjectManager->AddRecentLevel(path);
        AutoSaveManager::Get().NotifyLevelChanged(path);

        if (m_EditorUI && m_EditorUI->GetState().LevelEditorTab) {
            m_EditorUI->GetState().LevelEditorTab->setDirty(false);
        }
        UpdateWindowTitle();

        // Auto-assign as default Startup Level if none is currently set
        auto settings = m_ProjectManager->GetSettings();
        if (settings.StartupLevel.empty() || settings.StartupLevel == "None") {
            std::filesystem::path p(path);
            settings.StartupLevel = p.filename().string();
            m_ProjectManager->SaveSettings(settings);
            ENG_CORE_INFO("First level saved. Automatically set as startup level: {}", settings.StartupLevel);
            Engivix::UI::UILogger::info("Auto-assigned Startup Level: {}", settings.StartupLevel);
        }
    }
    
    void EditorApp::SaveSceneAs(const std::string& path)
    {
        ENG_CORE_INFO("Saving Scene As to: {}", path);
        Engivix::UI::UILogger::info("Saving Scene As: " + path);
        
        GetSceneManager().SaveSceneAs(path);
        m_ProjectManager->AddRecentLevel(path);
        if (m_EditorUI) {
            m_ProjectManager->SetViewportGridForLevel(path, m_EditorUI->GetState().ShowViewportGrid);
        }
        AutoSaveManager::Get().NotifyLevelChanged(path);

        // Auto-assign as default Startup Level if none is currently set
        auto settings = m_ProjectManager->GetSettings();
        if (settings.StartupLevel.empty() || settings.StartupLevel == "None") {
            std::filesystem::path p(path);
            settings.StartupLevel = p.filename().string();
            m_ProjectManager->SaveSettings(settings);
            ENG_CORE_INFO("First level saved. Automatically set as startup level: {}", settings.StartupLevel);
            Engivix::UI::UILogger::info("Auto-assigned Startup Level: {}", settings.StartupLevel);
        }
    }

    void EditorApp::LoadScene(const std::string& path)
    {
        Application::LoadScene(path);
        m_ProjectManager->AddRecentLevel(path);
        SetViewportGridVisible(m_ProjectManager->GetViewportGridForLevel(path), false);
    }

    void EditorApp::NewScene(const NewSceneOptions& options)
    {
        Application::NewScene(options);
        m_ProjectManager->SetLastLevel(GetSceneManager().GetActiveLevelPath());
        SetViewportGridVisible(true, false);
    }

    void EditorApp::SetViewportGridVisible(bool visible, bool persist)
    {
        if (m_EditorUI) {
            auto& state = m_EditorUI->GetState();
            state.ShowViewportGrid = visible;
            if (state.NvrhiSceneRenderer) {
                state.NvrhiSceneRenderer->SetShowGrid(visible);
            }
            if (auto vp = state.Viewport.lock()) {
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        }
        if (persist && m_ProjectManager) {
            std::string activeLevel = GetSceneManager().GetActiveLevelPath();
            if (!activeLevel.empty()) {
                m_ProjectManager->SetViewportGridForLevel(activeLevel, visible);
            }
        }
    }

    void EditorApp::DuplicateSelected()
    {
        auto state = m_EditorUI->GetSelectionState();
        auto activeScene = GetSceneManager().GetActiveScene();
        if (state && state->GetPrimary() != entt::null && activeScene) {
            Engivix::CommandHistory::ExecuteCommand(std::make_shared<Engivix::EntityDuplicateCommand>(activeScene, state->GetPrimary()));
        }
    }
    
    void EditorApp::CopySelected()
    {
        auto state = m_EditorUI->GetSelectionState();
        auto activeScene = GetSceneManager().GetActiveScene();
        if (state && state->GetPrimary() != entt::null && activeScene) {
            Engivix::Entity entity{ state->GetPrimary(), activeScene.get() };
            m_EntityClipboard = Engivix::PrefabSerializer::SerializeToString(entity);
            Engivix::UI::UILogger::info("Copied entity to clipboard.");
        }
    }
    
    void EditorApp::PasteSelected()
    {
        if (m_EntityClipboard.empty()) return;
        
        auto activeScene = GetSceneManager().GetActiveScene();
        if (!activeScene) return;

        try {
            Engivix::Entity newEntity = Engivix::PrefabSerializer::DeserializeFromString(activeScene.get(), m_EntityClipboard);
            if (newEntity) {
                if (newEntity.HasComponent<Engivix::TagComponent>()) {
                    newEntity.GetComponent<Engivix::TagComponent>().Tag += " (Pasted)";
                }

                auto state = m_EditorUI->GetSelectionState();
                if (state) state->SetSelection(newEntity.GetHandle());

                Engivix::UI::UILogger::info("Pasted entity from clipboard.");
            }
        } catch (...) {
            Engivix::UI::UILogger::error("Failed to paste entity: Invalid clipboard data.");
        }
    }

    void EditorApp::DeleteSelected()
    {
        auto activeScene = GetSceneManager().GetActiveScene();
        if (!activeScene || !m_EditorUI) return;
        auto selection = m_EditorUI->GetSelectionState();
        if (!selection || selection->SelectedEntities.empty()) return;

        const auto& selected = selection->SelectedEntities;
        std::vector<std::shared_ptr<Engivix::ICommand>> commands;
        for (auto entID : selected) {
            commands.push_back(std::make_shared<Engivix::EntityDeleteCommand>(activeScene, entID));
        }

        auto composite = std::make_shared<Engivix::CompositeCommand>(commands, "Delete " + std::to_string(selected.size()) + " Entities");
        Engivix::CommandHistory::ExecuteCommand(composite);

        selection->SetSelection(std::vector<entt::entity>{});
        OutlinerPanel::Refresh(m_EditorUI.get());
    }

    void EditorApp::CutSelected()
    {
        CopySelected();
        DeleteSelected();
    }

    void EditorApp::OnUpdate(float deltaTime)
    {
        ViewportPanel::UpdateVisibility();

        // Auto-save & crash protection
        AutoSaveManager::Get().Update(deltaTime, GetSceneManager());

        // Performance diagnostics update & status bar badge sync
        PerformanceDiagnosticsManager::Get().Update(deltaTime, GetSceneManager());
        if (m_EditorUI) {
            m_EditorUI->UpdateDiagnosticsStatusBar(deltaTime);
        }

        // Auto-Navmesh dynamic background generator update
        NavMeshManager::Get().Update(GetSceneManager().GetActiveScene(), deltaTime);

        if (GetSceneManager().GetActiveScene()) {
            auto activeScene = GetSceneManager().GetActiveScene();
            bool isPlaying = (GetSceneManager().GetState() == Engivix::SceneState::Play);

            static bool s_WasPlaying = false;
            if (isPlaying != s_WasPlaying) {
                if (m_EditorUI && m_EditorUI->GetState().NvrhiSceneRenderer) {
                    m_EditorUI->GetState().NvrhiSceneRenderer->ResetTemporalHistory();
                }
                if (auto* router = Engivix::UI::FInputRouter::get()) {
                    router->cancelDrag();
                    router->releaseMouse();
                    router->clearFocus();
                }
                s_WasPlaying = isPlaying;
            }

            if (isPlaying) {
                // 1. Tick the runtime simulation (physics, scripts, skeletal animation, timers, camera updates)
                activeScene->UpdateRuntime(deltaTime);
            } else {
                bool isHovered = m_EditorUI->IsViewportHovered();
                bool isGizmoDragging = false;
                if (auto vp = m_EditorUI->GetState().Viewport.lock()) {
                    if (auto client = vp->GetClient()) {
                        isGizmoDragging = client->IsDraggingGizmo();
                    }
                }
                m_EditorUI->GetEditorCamera().OnUpdate(deltaTime, isHovered, isGizmoDragging);

                {
                    auto previewFB = m_EditorUI->GetState().CameraPreviewFramebuffer;
                    bool hasPreview = false;
                    if (m_EditorUI->GetState().Selection) {
                        auto selID = m_EditorUI->GetState().Selection->GetPrimary();
                        if (selID != entt::null && activeScene) {
                            Entity selEntity{ selID, activeScene.get() };
                            if (selEntity.HasComponent<CameraComponent>() && selEntity.HasComponent<TransformComponent>()) {
                                auto& cam = selEntity.GetComponent<CameraComponent>();
                                if (cam.ShowMiniPreview) {
                                    auto& tc = selEntity.GetComponent<TransformComponent>();
                                    glm::mat4 camView = glm::inverse(tc.GetTransformWithoutScale());
                                    glm::mat4 camProj = cam.GetProjection();
                                    GetRenderPipeline().RenderFrame(activeScene, nullptr, deltaTime, previewFB, &camView, &camProj);
                                    hasPreview = true;
                                }
                            }
                        }
                    }
                    if (!hasPreview && previewFB != nullptr) {
                        previewFB->Bind();
                        previewFB->Unbind();
                    }
                }
            }

            // Render Scene using the full pipeline
            auto& rp = GetRenderPipeline();
            auto& state = m_EditorUI->GetState();
            if (state.UseNVRHIViewport && state.NvrhiViewport && state.NvrhiSceneRenderer) {
                auto mainFB = GetMainFramebuffer();
                if (mainFB) {
                    mainFB->CheckAndApplyResize();
                }

                uint32_t vpW = (mainFB && mainFB->GetSpecification().Width > 1) 
                    ? mainFB->GetSpecification().Width 
                    : static_cast<uint32_t>(state.ViewportRect.z > 1.0f ? state.ViewportRect.z : 1280);
                uint32_t vpH = (mainFB && mainFB->GetSpecification().Height > 1) 
                    ? mainFB->GetSpecification().Height 
                    : static_cast<uint32_t>(state.ViewportRect.w > 1.0f ? state.ViewportRect.w : 720);
                if (vpW < 1) vpW = 1280;
                if (vpH < 1) vpH = 720;

                if (state.NvrhiViewport->GetWidth() != vpW || state.NvrhiViewport->GetHeight() != vpH) {
                    state.NvrhiViewport->Resize(vpW, vpH);
                    if (m_UIBackend && m_UIBackend->getUIRenderer()) {
                        m_UIBackend->getUIRenderer()->clearTextureCache();
                    }
                }

                // Notify scene of viewport size so camera aspect ratios & projections match
                if (activeScene->GetViewportWidth() != vpW || activeScene->GetViewportHeight() != vpH) {
                    activeScene->OnViewportResize(vpW, vpH);
                }
                activeScene->UpdateCameras();

                glm::mat4 view(1.0f);
                glm::mat4 proj(1.0f);

                if (isPlaying) {
                    // In Play Mode: disable editor overlays, gizmos, and editor lighting
                    state.NvrhiSceneRenderer->SetEnableEditorOverlays(false);
                    state.NvrhiSceneRenderer->SetShowGrid(false);
                    state.NvrhiSceneRenderer->ClearSelectedEntities();
                    state.NvrhiSceneRenderer->SetGizmoParams({});

                    NVRHISceneRenderer::EditorLightParams elp;
                    elp.Enabled = false;
                    state.NvrhiSceneRenderer->SetEditorLight(elp);

                    // Use the scene's active primary camera view and projection
                    if (activeScene->HasPrimaryCamera()) {
                        view = activeScene->GetViewMatrix();
                        proj = activeScene->GetProjectionMatrix();
                    } else {
                        m_EditorUI->GetEditorCamera().SetViewportSize(static_cast<float>(vpW), static_cast<float>(vpH));
                        view = m_EditorUI->GetEditorCamera().GetViewMatrix();
                        proj = m_EditorUI->GetEditorCamera().GetProjection();
                    }
                } else {
                    state.NvrhiSceneRenderer->SetEnableEditorOverlays(true);
                    state.NvrhiSceneRenderer->SetShowGrid(state.ShowViewportGrid);

                    // Keep camera projection aspect ratio strictly matching the render target dimensions
                    m_EditorUI->GetEditorCamera().SetViewportSize(static_cast<float>(vpW), static_cast<float>(vpH));
                    state.ViewportRect.z = static_cast<float>(vpW);
                    state.ViewportRect.w = static_cast<float>(vpH);

                    // Synchronize selection highlight and 3D transform gizmo to NVRHI
                    if (state.Selection && state.Selection->HasSelection()) {
                        state.NvrhiSceneRenderer->SetSelectedEntities(state.Selection->SelectedEntities);

                        entt::entity primary = state.Selection->GetPrimary();
                        if (primary != entt::null && activeScene->GetRegistry().valid(primary) && activeScene->GetRegistry().all_of<TransformComponent>(primary)) {
                            auto& tc = activeScene->GetRegistry().get<TransformComponent>(primary);
                            glm::mat4 worldMat = activeScene->GetWorldTransform(primary);

                            bool isWorldSpace = false;
                            Engivix::UI::GizmoType activeGizmo = Engivix::UI::GizmoType::None;
                            if (auto vp = state.Viewport.lock()) {
                                if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                                    isWorldSpace = client->isWorldSpace();
                                    activeGizmo = client->getActiveGizmo();
                                }
                            }

                            NVRHISceneRenderer::GizmoParams gp;
                            gp.Enabled = true;
                            gp.Translation = glm::vec3(worldMat[3]);
                            gp.Rotation = tc.Rotation;
                            gp.Mode = static_cast<uint32_t>(state.ActiveGizmoMode);
                            gp.HoveredType = static_cast<uint32_t>(activeGizmo);
                            gp.IsWorldSpace = isWorldSpace;
                            state.NvrhiSceneRenderer->SetGizmoParams(gp);
                        } else {
                            state.NvrhiSceneRenderer->SetGizmoParams({});
                        }
                    } else {
                        state.NvrhiSceneRenderer->ClearSelectedEntities();
                        state.NvrhiSceneRenderer->SetGizmoParams({});
                    }

                    // Synchronize Editor Viewport Lighting settings to NVRHI
                    NVRHISceneRenderer::EditorLightParams elp;
                    elp.Enabled = state.EditorLight.Enabled;
                    elp.Direction = state.EditorLight.Direction;
                    elp.Color = state.EditorLight.Color;
                    elp.Intensity = state.EditorLight.Intensity;
                    state.NvrhiSceneRenderer->SetEditorLight(elp);

                    view = m_EditorUI->GetEditorCamera().GetViewMatrix();
                    proj = m_EditorUI->GetEditorCamera().GetProjection();
                }

                // Keep bone/socket attachments (weapons, shields, VFX) synced live in Edit Mode too (UE5/Unity parity)
                if (activeScene) {
                    activeScene->UpdateSocketAttachments();
                }

                state.NvrhiSceneRenderer->RenderScene(activeScene, view, proj, state.NvrhiViewport.get(), deltaTime);

                if (auto vp = state.Viewport.lock()) {
                    if (std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                        vp->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                    }
                }

                // ── Camera Picture-in-Picture (PiP) Real-time Preview ──
                bool hasCameraPreview = false;
                if (!isPlaying && state.Selection && state.Selection->HasSelection()) {
                    entt::entity selEntity = state.Selection->GetPrimary();
                    if (selEntity != state.LastSelectedCameraEntity) {
                        state.LastSelectedCameraEntity = selEntity;
                        state.CameraPreviewDismissed = false;
                    }

                    if (!state.CameraPreviewDismissed && selEntity != entt::null && activeScene->GetRegistry().valid(selEntity) && activeScene->GetRegistry().all_of<CameraComponent, TransformComponent>(selEntity)) {
                        auto& camComp = activeScene->GetRegistry().get<CameraComponent>(selEntity);
                        if (camComp.ShowMiniPreview) {
                            glm::mat4 camWorld = activeScene->GetWorldTransform(selEntity);
                            glm::vec3 camPos = glm::vec3(camWorld[3]);
                            glm::quat camRot = glm::quat_cast(camWorld);
                            glm::mat4 camView = glm::inverse(glm::translate(glm::mat4(1.0f), camPos) * glm::toMat4(camRot));

                            uint32_t prevW = 384;
                            uint32_t prevH = 216;
                            float aspect = camComp.AutoAspectRatio ? ((float)prevW / (float)prevH) : camComp.GetFilmbackAspectRatio();

                            glm::mat4 camProj;
                            if (camComp.ProjectionType == CameraProjectionType::Perspective) {
                                camProj = glm::perspective(camComp.PerspFOV, aspect, camComp.PerspNear, camComp.PerspFar);
                            } else {
                                float halfW = camComp.OrthoSize * aspect * 0.5f;
                                float halfH = camComp.OrthoSize * 0.5f;
                                camProj = glm::ortho(-halfW, halfW, -halfH, halfH, camComp.OrthoNear, camComp.OrthoFar);
                            }

                            if (!state.NvrhiCameraPreviewViewport) {
                                state.NvrhiCameraPreviewViewport = std::make_shared<NVRHIViewport>(prevW, prevH);
                            } else if (state.NvrhiCameraPreviewViewport->GetWidth() != prevW || state.NvrhiCameraPreviewViewport->GetHeight() != prevH) {
                                state.NvrhiCameraPreviewViewport->Resize(prevW, prevH);
                            }

                            if (!state.NvrhiCameraPreviewRenderer) {
                                state.NvrhiCameraPreviewRenderer = std::make_shared<NVRHISceneRenderer>();
                                state.NvrhiCameraPreviewRenderer->Init();
                                state.NvrhiCameraPreviewRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
                                state.NvrhiCameraPreviewRenderer->SetEnableEditorOverlays(false);
                            }

                            NVRHISceneRenderer::EditorLightParams prevLight;
                            prevLight.Enabled = state.EditorLight.Enabled;
                            prevLight.Direction = state.EditorLight.Direction;
                            prevLight.Color = state.EditorLight.Color;
                            prevLight.Intensity = state.EditorLight.Intensity;
                            state.NvrhiCameraPreviewRenderer->SetEditorLight(prevLight);
                            state.NvrhiCameraPreviewRenderer->ResetTemporalHistory();
                            state.NvrhiCameraPreviewRenderer->RenderScene(activeScene, camView, camProj, state.NvrhiCameraPreviewViewport.get(), deltaTime);

                            std::string camName = "Camera Preview";
                            if (activeScene->GetRegistry().all_of<TagComponent>(selEntity)) {
                                camName = activeScene->GetRegistry().get<TagComponent>(selEntity).Tag;
                            }

                            std::string aspectLabel = "16:9 Standard";
                            switch (camComp.FilmbackPreset) {
                                case 1: aspectLabel = "2.39:1 Scope"; break;
                                case 2: aspectLabel = "4:3 Academy"; break;
                                case 3: aspectLabel = "1:1 Square"; break;
                                case 4: aspectLabel = "9:16 Mobile"; break;
                                case 0:
                                default: aspectLabel = "16:9 Standard"; break;
                            }

                            ViewportPanel::UpdateCameraPreview(true, state.NvrhiCameraPreviewViewport->GetColorTexture(), camName, aspectLabel);
                            hasCameraPreview = true;
                        }
                    }
                }

                if (!hasCameraPreview) {
                    ViewportPanel::UpdateCameraPreview(false, nullptr, "", "");
                }

                if (!isPlaying && state.SplitLayout) {
                    auto focalPoint = m_EditorUI->GetEditorCamera().GetFocalPoint();
                    auto distance = m_EditorUI->GetEditorCamera().GetDistance();

                    auto getAuxiliarySize = [&](WeakRef<SViewportWidget> weakVp, std::shared_ptr<Framebuffer> fb, uint32_t fallbackW, uint32_t fallbackH) -> std::pair<uint32_t, uint32_t> {
                        uint32_t w = fallbackW;
                        uint32_t h = fallbackH;
                        if (auto vp = weakVp.lock()) {
                            if (auto client = vp->GetClient()) {
                                const auto& r = client->GetViewportRect();
                                if (r.z > 16.0f && r.w > 16.0f) {
                                    w = static_cast<uint32_t>(r.z);
                                    h = static_cast<uint32_t>(r.w);
                                }
                            }
                        }
                        if (fb && fb->GetSpecification().Width > 16 && fb->GetSpecification().Height > 16) {
                            w = fb->GetSpecification().Width;
                            h = fb->GetSpecification().Height;
                        }
                        return { std::max(w, 16u), std::max(h, 16u) };
                    };

                    auto [topW, topH] = getAuxiliarySize(state.TopViewport, state.TopFramebuffer, vpW, vpH);
                    auto [frontW, frontH] = getAuxiliarySize(state.FrontViewport, state.FrontFramebuffer, vpW, vpH);
                    auto [sideW, sideH] = getAuxiliarySize(state.SideViewport, state.SideFramebuffer, vpW, vpH);

                    // Ensure auxiliary NVRHI viewports exist and match dimensions
                    bool auxResized = false;
                    if (!state.NvrhiTopViewport) {
                        state.NvrhiTopViewport = std::make_shared<NVRHIViewport>(topW, topH);
                        auxResized = true;
                    } else if (state.NvrhiTopViewport->GetWidth() != topW || state.NvrhiTopViewport->GetHeight() != topH) {
                        state.NvrhiTopViewport->Resize(topW, topH);
                        auxResized = true;
                    }

                    if (!state.NvrhiFrontViewport) {
                        state.NvrhiFrontViewport = std::make_shared<NVRHIViewport>(frontW, frontH);
                        auxResized = true;
                    } else if (state.NvrhiFrontViewport->GetWidth() != frontW || state.NvrhiFrontViewport->GetHeight() != frontH) {
                        state.NvrhiFrontViewport->Resize(frontW, frontH);
                        auxResized = true;
                    }

                    if (!state.NvrhiSideViewport) {
                        state.NvrhiSideViewport = std::make_shared<NVRHIViewport>(sideW, sideH);
                        auxResized = true;
                    } else if (state.NvrhiSideViewport->GetWidth() != sideW || state.NvrhiSideViewport->GetHeight() != sideH) {
                        state.NvrhiSideViewport->Resize(sideW, sideH);
                        auxResized = true;
                    }

                    if (auxResized && m_UIBackend && m_UIBackend->getUIRenderer()) {
                        m_UIBackend->getUIRenderer()->clearTextureCache();
                    }

                    // ── Top Viewport (Top CAD Orthographic View) ──
                    glm::mat4 topView;
                    glm::mat4 topProj;
                    std::shared_ptr<LevelViewportClient> topClient;
                    if (auto vp = state.TopViewport.lock()) {
                        topClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
                    }
                    if (topClient) {
                        topView = topClient->GetViewMatrix();
                        topProj = topClient->GetProjectionMatrix();
                    } else {
                        float topAspect = (float)topW / (float)topH;
                        topView = glm::lookAt(focalPoint + glm::vec3(0.0f, distance, 0.0f), focalPoint, glm::vec3(0.0f, 0.0f, -1.0f));
                        float topOrthoH = distance * 2.0f;
                        float topOrthoW = topOrthoH * topAspect;
                        topProj = glm::ortho(-topOrthoW * 0.5f, topOrthoW * 0.5f, -topOrthoH * 0.5f, topOrthoH * 0.5f, -1000.0f, 1000.0f);
                    }
                    if (!state.NvrhiAuxSceneRenderer) {
                        state.NvrhiAuxSceneRenderer = std::make_shared<NVRHISceneRenderer>();
                        state.NvrhiAuxSceneRenderer->Init();
                        state.NvrhiAuxSceneRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
                        state.NvrhiAuxSceneRenderer->SetEnableEditorOverlays(false);
                    }
                    state.NvrhiAuxSceneRenderer->RenderScene(activeScene, topView, topProj, state.NvrhiTopViewport.get(), deltaTime);

                    // ── Front Viewport (Front CAD Orthographic View) ──
                    glm::mat4 frontView;
                    glm::mat4 frontProj;
                    std::shared_ptr<LevelViewportClient> frontClient;
                    if (auto vp = state.FrontViewport.lock()) {
                        frontClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
                    }
                    if (frontClient) {
                        frontView = frontClient->GetViewMatrix();
                        frontProj = frontClient->GetProjectionMatrix();
                    } else {
                        float frontAspect = (float)frontW / (float)frontH;
                        frontView = glm::lookAt(focalPoint + glm::vec3(0.0f, 0.0f, distance), focalPoint, glm::vec3(0.0f, 1.0f, 0.0f));
                        float frontOrthoH = distance * 2.0f;
                        float frontOrthoW = frontOrthoH * frontAspect;
                        frontProj = glm::ortho(-frontOrthoW * 0.5f, frontOrthoW * 0.5f, -frontOrthoH * 0.5f, frontOrthoH * 0.5f, -1000.0f, 1000.0f);
                    }
                    state.NvrhiAuxSceneRenderer->RenderScene(activeScene, frontView, frontProj, state.NvrhiFrontViewport.get(), deltaTime);

                    // ── Side Viewport (Side CAD Orthographic View) ──
                    glm::mat4 sideView;
                    glm::mat4 sideProj;
                    std::shared_ptr<LevelViewportClient> sideClient;
                    if (auto vp = state.SideViewport.lock()) {
                        sideClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
                    }
                    if (sideClient) {
                        sideView = sideClient->GetViewMatrix();
                        sideProj = sideClient->GetProjectionMatrix();
                    } else {
                        float sideAspect = (float)sideW / (float)sideH;
                        sideView = glm::lookAt(focalPoint + glm::vec3(distance, 0.0f, 0.0f), focalPoint, glm::vec3(0.0f, 1.0f, 0.0f));
                        float sideOrthoH = distance * 2.0f;
                        float sideOrthoW = sideOrthoH * sideAspect;
                        sideProj = glm::ortho(-sideOrthoW * 0.5f, sideOrthoW * 0.5f, -sideOrthoH * 0.5f, sideOrthoH * 0.5f, -1000.0f, 1000.0f);
                    }
                    state.NvrhiAuxSceneRenderer->RenderScene(activeScene, sideView, sideProj, state.NvrhiSideViewport.get(), deltaTime);

                    // ── Connect Rendered NVRHI Textures to UI Viewport Widgets ──
                    if (auto vp = state.TopViewport.lock()) {
                        vp->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiTopViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                    }
                    if (auto vp = state.FrontViewport.lock()) {
                        vp->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiFrontViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                    }
                    if (auto vp = state.SideViewport.lock()) {
                        vp->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiSideViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                    }
                }
            } else if (!isPlaying && state.SplitLayout) {
                // 1. Perspective View
                auto view = m_EditorUI->GetEditorCamera().GetViewMatrix();
                auto proj = m_EditorUI->GetEditorCamera().GetProjection();
                rp.RenderFrame(activeScene, nullptr, deltaTime, GetMainFramebuffer(), &view, &proj);

                // Ensure other framebuffers exist
                if (!state.TopFramebuffer) {
                    FramebufferSpecification spec = GetMainFramebuffer()->GetSpecification();
                    state.TopFramebuffer = Framebuffer::Create(spec);
                    state.FrontFramebuffer = Framebuffer::Create(spec);
                    state.SideFramebuffer = Framebuffer::Create(spec);
                }

                auto focalPoint = m_EditorUI->GetEditorCamera().GetFocalPoint();
                auto distance = m_EditorUI->GetEditorCamera().GetDistance();
                
                // Top View (looking down from Y axis)
                float topAspect = (state.TopFramebuffer->GetSpecification().Width > 0 && state.TopFramebuffer->GetSpecification().Height > 0)
                    ? ((float)state.TopFramebuffer->GetSpecification().Width / (float)state.TopFramebuffer->GetSpecification().Height) : 1.778f;
                glm::mat4 topView = glm::lookAt(focalPoint + glm::vec3(0.0f, distance, 0.0f), focalPoint, glm::vec3(0.0f, 0.0f, -1.0f));
                float topOrthoH = distance * 2.0f;
                float topOrthoW = topOrthoH * topAspect;
                glm::mat4 topProj = glm::ortho(-topOrthoW * 0.5f, topOrthoW * 0.5f, -topOrthoH * 0.5f, topOrthoH * 0.5f, -1000.0f, 1000.0f);
                rp.RenderFrame(activeScene, nullptr, deltaTime, state.TopFramebuffer, &topView, &topProj);

                // Front View (looking along Z axis)
                float frontAspect = (state.FrontFramebuffer->GetSpecification().Width > 0 && state.FrontFramebuffer->GetSpecification().Height > 0)
                    ? ((float)state.FrontFramebuffer->GetSpecification().Width / (float)state.FrontFramebuffer->GetSpecification().Height) : 1.778f;
                glm::mat4 frontView = glm::lookAt(focalPoint + glm::vec3(0.0f, 0.0f, distance), focalPoint, glm::vec3(0.0f, 1.0f, 0.0f));
                float frontOrthoH = distance * 2.0f;
                float frontOrthoW = frontOrthoH * frontAspect;
                glm::mat4 frontProj = glm::ortho(-frontOrthoW * 0.5f, frontOrthoW * 0.5f, -frontOrthoH * 0.5f, frontOrthoH * 0.5f, -1000.0f, 1000.0f);
                rp.RenderFrame(activeScene, nullptr, deltaTime, state.FrontFramebuffer, &frontView, &frontProj);

                // Side View (looking along X axis)
                float sideAspect = (state.SideFramebuffer->GetSpecification().Width > 0 && state.SideFramebuffer->GetSpecification().Height > 0)
                    ? ((float)state.SideFramebuffer->GetSpecification().Width / (float)state.SideFramebuffer->GetSpecification().Height) : 1.778f;
                glm::mat4 sideView = glm::lookAt(focalPoint + glm::vec3(distance, 0.0f, 0.0f), focalPoint, glm::vec3(0.0f, 1.0f, 0.0f));
                float sideOrthoH = distance * 2.0f;
                float sideOrthoW = sideOrthoH * sideAspect;
                glm::mat4 sideProj = glm::ortho(-sideOrthoW * 0.5f, sideOrthoW * 0.5f, -sideOrthoH * 0.5f, sideOrthoH * 0.5f, -1000.0f, 1000.0f);
                rp.RenderFrame(activeScene, nullptr, deltaTime, state.SideFramebuffer, &sideView, &sideProj);
            } else if (!isPlaying) {
                auto view = m_EditorUI->GetEditorCamera().GetViewMatrix();
                auto proj = m_EditorUI->GetEditorCamera().GetProjection();
                rp.RenderFrame(activeScene, nullptr, deltaTime, GetMainFramebuffer(), &view, &proj);
            }

            if (!m_EditorUI->GetState().UseNVRHIViewport) {
                m_EditorUI->OnRenderEditor(activeScene);
            }
        }

        // ── Non-blocking background packaging progress pump ──
        if (m_PackagingTask) {
            if (m_PackagingTask->IsActive.load()) {
                if (m_PackagingProgressBar) {
                    m_PackagingProgressBar->value(m_PackagingTask->Progress.load());
                }
                if (m_PackagingStageLabel) {
                    std::string stage;
                    {
                        std::lock_guard<std::mutex> lock(m_PackagingTask->Mutex);
                        stage = m_PackagingTask->StageName;
                    }
                    m_PackagingStageLabel->text(stage);
                }
                if (m_PackagingDetailLabel) {
                    std::string detail;
                    {
                        std::lock_guard<std::mutex> lock(m_PackagingTask->Mutex);
                        detail = m_PackagingTask->DetailText;
                    }
                    m_PackagingDetailLabel->text(detail);
                }
            } else if (m_PackagingTask->Finished.load()) {
                if (m_PackagingPopup) {
                    Engivix::UI::PopupManager::get().removePopup(m_PackagingPopup);
                    m_PackagingPopup.reset();
                    m_PackagingProgressBar.reset();
                    m_PackagingStageLabel.reset();
                    m_PackagingDetailLabel.reset();
                }

                bool succeeded = m_PackagingTask->Succeeded.load();
                bool cancelled = m_PackagingTask->WasCancelled.load();
                bool isPackaging = m_PackagingTask->IsPackaging;
                std::string outputFolder = m_PackagingTask->OutputFolder;
                std::string deliveryFolder = m_PackagingTask->FinalDeliveryFolder;
                auto onComplete = m_PackagingTask->OnComplete;

                if (cancelled) {
                    EditorUI::ShowNotification(isPackaging ? "Packaging cancelled by user." : "Staging cancelled by user.", 2);
                    Engivix::UI::UILogger::warn(isPackaging ? "Packaging cancelled by user." : "Staging cancelled by user.");
                } else if (succeeded) {
                    if (isPackaging && !deliveryFolder.empty()) {
                        EditorUI::ShowNotification("Packaging complete! Saved to: " + deliveryFolder, 1);
                        Engivix::UI::UILogger::info("Packaging complete at: " + deliveryFolder);
#ifdef _WIN32
                        std::string openCmd = "explorer \"" + deliveryFolder + "\"";
                        std::system(openCmd.c_str());
#endif
                    } else {
                        EditorUI::ShowNotification("Staging complete! Staged at: " + outputFolder, 1);
                        Engivix::UI::UILogger::info("Staging complete at: " + outputFolder);
                    }
                } else {
                    std::string err;
                    {
                        std::lock_guard<std::mutex> lock(m_PackagingTask->Mutex);
                        err = m_PackagingTask->ErrorMessage;
                    }
                    EditorUI::ShowNotification((isPackaging ? "Packaging failed: " : "Staging failed: ") + err, 3);
                    Engivix::UI::UILogger::error((isPackaging ? "Packaging failed: " : "Staging failed: ") + err);
                }

                if (m_PackagingThread && m_PackagingThread->joinable()) {
                    m_PackagingThread->join();
                    m_PackagingThread.reset();
                }
                m_PackagingTask.reset();

                if (onComplete) {
                    onComplete(succeeded && !cancelled, (isPackaging && !deliveryFolder.empty()) ? deliveryFolder : outputFolder);
                }
            }
        }

        // --- Suggestion 2: First-Frame Gate ---
        // Ensure SplashScreen is only closed after the first 2 complete frames have been rendered and presented
        static int s_EditorStartupFrames = 0;
        if (s_EditorStartupFrames < 2) {
            if (++s_EditorStartupFrames >= 2) {
                SplashScreen::Close();
            }
        }
    }

    void EditorApp::OnWindowDrop(const Engivix::WindowDropEvent& e)
    {
        // Force recompile to use the updated GetContentBrowser return type
        if (auto cb = m_EditorUI->GetContentBrowser()) {
            cb->ImportFiles(e.Paths);
        }
    }

    void EditorApp::OnKeyPressed(const Engivix::KeyPressedEvent& e)
    {
        bool control = Engivix::HasMod(e.Mods, Engivix::InputMod::Control);
        bool shift = Engivix::HasMod(e.Mods, Engivix::InputMod::Shift);
        bool alt = Engivix::HasMod(e.Mods, Engivix::InputMod::Alt);

        if (alt && e.Code == Engivix::KeyCode::F4) {
            PromptSaveDirtyContent([this]() {
                AutoSaveManager::Get().Shutdown();
                if (m_EditorUI) m_EditorUI->SaveUserSettings();
                Application::Close();
            });
            return;
        }

        if (e.Code == Engivix::KeyCode::Escape) {
            if (GetSceneManager().IsPlaying()) {
                StopPlayModeWithConfirmation();
                return;
            }
        }

        if (shift && !control && !alt && e.Code == Engivix::KeyCode::F1) {
            if (GetSceneManager().IsPlaying() && !GetInput().GetState().IsKeyPressed(Engivix::KeyCode::F1)) {
                auto curMode = Engivix::Input::GetCursorMode();
                Engivix::Input::SetCursorMode(curMode == Engivix::CursorMode::Locked
                    ? Engivix::CursorMode::Normal
                    : Engivix::CursorMode::Locked);
            }
            GetInput().GetState().SetKeyState(e.Code, true);
            return;
        }

        // F8: Eject / Possess during Play-In-Editor (toggle free cursor & simulation pause)
        if (!control && !alt && !shift && e.Code == Engivix::KeyCode::F8 && GetSceneManager().IsPlaying()) {
            if (auto scene = GetSceneManager().GetActiveScene()) {
                const bool nextPaused = !scene->IsPaused();
                scene->SetPaused(nextPaused);
                Engivix::Input::SetCursorMode(nextPaused ? Engivix::CursorMode::Normal : Engivix::CursorMode::Locked);
                if (m_EditorUI) {
                    m_EditorUI->ShowNotification(nextPaused ? "PIE Ejected (Paused - press F8 to Possess)" : "PIE Possessed (Resumed)", 0);
                }
            }
            return;
        }

        if (control) {
            if (e.Code == Engivix::KeyCode::K) {
                if (GetSceneManager().IsPlaying()) {
                    KeepSelectedSimulationChanges();
                    return;
                }
            }
            if (shift && e.Code == Engivix::KeyCode::S) {
                SaveAll();
                return;
            }
            switch (e.Code) {
                case Engivix::KeyCode::S:
                    SaveScene();
                    return;
                case Engivix::KeyCode::O: {
                    auto pathOpt = NativeDialogs::OpenFile(L"Engivix Scene (*.escene)", L"*.escene");
                    if (pathOpt) {
                        std::string path = *pathOpt;
                        PromptSaveDirtyContent([this, path]() {
                            LoadScene(path);
                        });
                    }
                    return;
                }
                case Engivix::KeyCode::X:
                    CutSelected();
                    return;
                case Engivix::KeyCode::C:
                    CopySelected();
                    return;
                case Engivix::KeyCode::V:
                    PasteSelected();
                    return;
                case Engivix::KeyCode::D:
                    DuplicateSelected();
                    return;
            }
        }

        if (!control && !alt && !shift && e.Code == Engivix::KeyCode::Delete) {
            DeleteSelected();
            return;
        }
        
        Engivix::Application::OnKeyPressed(e);
    }
    
    void EditorApp::UpdateWindowTitle() {
        std::string title = "Engivix Engine - " + m_ProjectManager->GetProjectName();
        const std::string& path = GetSceneManager().GetActiveLevelPath();
        if (!path.empty()) {
            title += " - " + std::filesystem::path(path).stem().string();
            if (GetSceneManager().IsDirty()) title += "*";
        }
#if defined(ENG_BUILD_DEBUG) || defined(_DEBUG) || !defined(NDEBUG)
        title += " [DEBUG BUILD]";
#endif
        GetWindowManager().SetTitle(title);
        if (m_EditorUI && m_EditorUI->GetState().LevelEditorTab) {
            m_EditorUI->GetState().LevelEditorTab->setDirty(GetSceneManager().IsDirty());
        }
    }
    
    void EditorApp::OnCommandHistoryChanged(const Engivix::CommandHistoryChangedEvent& e) {
        SetSceneDirty(true);
    }

    std::vector<DirtyContentItem> EditorApp::GetDirtyContentItems() {
        std::vector<DirtyContentItem> items;

        // 1. Active Scene / Level
        if (GetSceneManager().IsDirty()) {
            DirtyContentItem item;
            std::string levelPath = GetSceneManager().GetActiveLevelPath();
            if (levelPath.empty() && m_ProjectManager) {
                levelPath = m_ProjectManager->GetLastLevel();
            }
            item.FilePath = levelPath;
            if (!levelPath.empty()) {
                item.Name = std::filesystem::path(levelPath).filename().string();
            } else {
                item.Name = "Untitled.escene";
            }
            item.TypeName = "Level";
            item.Icon = "map";
            item.IsChecked = true;
            item.SaveAction = [this]() {
                SaveScene();
            };
            items.push_back(std::move(item));
        }

        // 2. Material Graphs
        for (auto& [path, state] : MaterialEditorPanel::s_ActiveEditors) {
            if (state && (state->IsDirty || state->NeedsRecompile)) {
                DirtyContentItem item;
                item.FilePath = state->CurrentFilePath;
                item.Name = std::filesystem::path(state->CurrentFilePath).filename().string();
                item.TypeName = "Material Graph";
                item.Icon = "palette";
                item.IsChecked = true;
                item.SaveAction = [s = state]() {
                    MaterialEditorPanel::SaveMaterial(s);
                };
                items.push_back(std::move(item));
            }
        }

        // 3. Blueprints
        for (auto& [path, state] : BlueprintEditorPanel::s_ActiveEditors) {
            if (state && state->IsDirty) {
                DirtyContentItem item;
                item.FilePath = state->CurrentFilePath;
                item.Name = std::filesystem::path(state->CurrentFilePath).filename().string();
                item.TypeName = "Blueprint";
                item.Icon = "cpu";
                item.IsChecked = true;
                item.SaveAction = [s = state]() {
                    BlueprintEditorPanel::SaveBlueprint(s);
                };
                items.push_back(std::move(item));
            }
        }

        // 4. UMG UI
        if (m_EditorUI && m_EditorUI->GetState().UIIsDirty && !m_EditorUI->GetState().UIActiveFilePath.empty()) {
            DirtyContentItem item;
            item.FilePath = m_EditorUI->GetState().UIActiveFilePath;
            item.Name = std::filesystem::path(m_EditorUI->GetState().UIActiveFilePath).filename().string();
            item.TypeName = "UMG UI";
            item.Icon = "layout";
            item.IsChecked = true;
            item.SaveAction = [this]() {
                UIEditorPanel::SaveAsset(m_EditorUI.get());
            };
            items.push_back(std::move(item));
        }

        // 5. Behavior Trees
        for (auto& [path, state] : BehaviorTreeEditorPanel::s_ActiveEditors) {
            if (state && state->IsDirty) {
                DirtyContentItem item;
                item.FilePath = state->CurrentFilePath;
                item.Name = std::filesystem::path(state->CurrentFilePath).filename().string();
                item.TypeName = "Behavior Tree";
                item.Icon = "git-branch";
                item.IsChecked = true;
                item.SaveAction = [s = state]() {
                    BehaviorTreeEditorPanel::SaveBehaviorTree(s);
                };
                items.push_back(std::move(item));
            }
        }

        // 6. Anim Graphs
        for (auto& [path, state] : AnimGraphEditorPanel::s_ActiveEditors) {
            if (state && state->IsDirty) {
                DirtyContentItem item;
                item.FilePath = state->CurrentFilePath;
                item.Name = std::filesystem::path(state->CurrentFilePath).filename().string();
                item.TypeName = "Anim Graph";
                item.Icon = "activity";
                item.IsChecked = true;
                item.SaveAction = [s = state]() {
                    AnimGraphEditorPanel::SaveAnimGraph(s);
                };
                items.push_back(std::move(item));
            }
        }

        return items;
    }

    bool EditorApp::HasDirtyContent() {
        return !GetDirtyContentItems().empty();
    }

    void EditorApp::SaveAll() {
        auto items = GetDirtyContentItems();
        if (items.empty()) {
            EditorUI::ShowNotification("All content is already saved.", 0);
            return;
        }
        int count = 0;
        for (auto& item : items) {
            if (item.SaveAction) {
                item.SaveAction();
                count++;
            }
        }
        EditorUI::ShowNotification("Saved " + std::to_string(count) + " asset(s) successfully.", 1);
    }

    void EditorApp::PromptSaveDirtyContent(std::function<void()> onProceed) {
        auto items = GetDirtyContentItems();
        if (items.empty()) {
            if (onProceed) onProceed();
            return;
        }

        using namespace Engivix::UI;

        auto dialog = CreateRef<SModalDialog>();
        dialog->construct();
        dialog->title("Save Content");
        dialog->size({ 540.0f, 400.0f });

        struct DialogState {
            std::vector<DirtyContentItem> Items;
            Ref<SButton> SaveSelectedBtn;
            std::function<void()> OnProceed;
            Ref<SModalDialog> Dialog;
        };
        auto dlgState = std::make_shared<DialogState>();
        dlgState->Items = std::move(items);
        dlgState->OnProceed = std::move(onProceed);
        dlgState->Dialog = dialog;

        auto updateButtonLabel = [dlgState]() {
            int count = 0;
            for (const auto& it : dlgState->Items) {
                if (it.IsChecked) count++;
            }
            if (dlgState->SaveSelectedBtn) {
                dlgState->SaveSelectedBtn->text("Save Selected (" + std::to_string(count) + ")");
                dlgState->SaveSelectedBtn->enabled(count > 0);
            }
        };

        auto contentBox = SNew(SVerticalBox).spacing(12);

        auto headerLabel = SNew(STextBlock)
            .text("The following assets have unsaved changes. Choose which assets to save:")
            .fontSize(12)
            .color(glm::vec4(0.82f, 0.82f, 0.86f, 1.0f));
        contentBox->addSlot(vSlot().autoHeight()[headerLabel]);

        auto listItemsBox = SNew(SVerticalBox).spacing(6);

        for (size_t i = 0; i < dlgState->Items.size(); ++i) {
            size_t idx = i;
            auto& it = dlgState->Items[idx];

            auto chk = CreateRef<SCheckbox>();
            chk->isChecked(it.IsChecked);
            chk->onCheckStateChanged([dlgState, idx, updateButtonLabel](bool checked) {
                dlgState->Items[idx].IsChecked = checked;
                updateButtonLabel();
            });

            auto icon = SNew(SIcon)
                .iconName(it.Icon, 24)
                .iconSize(16)
                .color(glm::vec4(0.40f, 0.70f, 1.0f, 1.0f));

            auto nameText = SNew(STextBlock)
                .text(it.Name)
                .fontSize(12)
                .bold()
                .color(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));

            auto typeText = SNew(STextBlock)
                .text(" (" + it.TypeName + " - Modified)")
                .fontSize(11)
                .color(glm::vec4(0.65f, 0.65f, 0.72f, 1.0f));

            auto row = SNew(SHorizontalBox).spacing(8)
                + hSlot().autoWidth().vCenter()[chk]
                + hSlot().autoWidth().vCenter()[icon]
                + hSlot().autoWidth().vCenter()[nameText]
                + hSlot().autoWidth().vCenter()[typeText]
                + hSlot().fill()[SNew(SSpacer)];

            auto rowBorder = SNew(SBorder)
                .color(glm::vec4(0.18f, 0.18f, 0.22f, 0.6f))
                .padding(8.0f, 6.0f)
                .cornerRadius(4.0f)
                [row];

            listItemsBox->addSlot(vSlot().autoHeight()[rowBorder]);
        }

        auto scrollBox = SNew(SScrollBox).orientation(SScrollBox::EOrientation::Vertical);
        scrollBox->setContent(listItemsBox);

        auto listContainer = SNew(SBorder)
            .color(glm::vec4(0.12f, 0.12f, 0.15f, 0.95f))
            .BorderColor(glm::vec4(0.25f, 0.25f, 0.30f, 0.6f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(8.0f)
            [scrollBox];

        contentBox->addSlot(vSlot().fill(1.0f)[listContainer]);

        // Bottom Action Buttons
        auto bottomBar = SNew(SHorizontalBox).spacing(10);
        bottomBar->addSlot(hSlot().fill(1.0f)[SNew(SSpacer)]);

        auto cancelBtn = CreateRef<SButton>();
        cancelBtn->text("Cancel");
        cancelBtn->secondary();
        cancelBtn->padding(16.0f, 6.0f);
        cancelBtn->onClicked([dialog]() {
            dialog->close(false);
        });

        auto dontSaveBtn = CreateRef<SButton>();
        dontSaveBtn->text("Don't Save");
        dontSaveBtn->padding(16.0f, 6.0f);
        dontSaveBtn->color(glm::vec4(0.68f, 0.20f, 0.20f, 1.0f));
        dontSaveBtn->onClicked([dlgState, dialog]() {
            dialog->close(false);
            if (dlgState->OnProceed) dlgState->OnProceed();
        });

        int initialCount = (int)dlgState->Items.size();
        auto saveSelectedBtn = CreateRef<SButton>();
        saveSelectedBtn->text("Save Selected (" + std::to_string(initialCount) + ")");
        saveSelectedBtn->primary();
        saveSelectedBtn->padding(16.0f, 6.0f);
        saveSelectedBtn->onClicked([dlgState, dialog]() {
            for (auto& item : dlgState->Items) {
                if (item.IsChecked && item.SaveAction) {
                    item.SaveAction();
                }
            }
            dialog->close(true);
            if (dlgState->OnProceed) dlgState->OnProceed();
        });

        dlgState->SaveSelectedBtn = saveSelectedBtn;

        bottomBar->addSlot(hSlot().autoWidth().vCenter()[cancelBtn]);
        bottomBar->addSlot(hSlot().autoWidth().vCenter()[dontSaveBtn]);
        bottomBar->addSlot(hSlot().autoWidth().vCenter()[saveSelectedBtn]);

        contentBox->addSlot(vSlot().autoHeight()[bottomBar]);

        dialog->content(contentBox);
        dialog->show();
    }

    void EditorApp::OnWindowClose(const Engivix::WindowCloseEvent& e) {
        if (e.Window != &GetWindow()) {
            return;
        }
        if (m_PackagingTask && m_PackagingTask->IsActive.load()) {
            m_PackagingTask->CancelRequested.store(true);
            if (m_PackagingThread && m_PackagingThread->joinable()) {
                m_PackagingThread->join();
            }
        }
        PromptSaveDirtyContent([this]() {
            AutoSaveManager::Get().Shutdown();
            if (m_EditorUI) m_EditorUI->SaveUserSettings();
            Application::Close();
        });
    }
    
    void EditorApp::KeepSelectedSimulationChanges() {
        auto& sceneMgr = GetSceneManager();
        if (!sceneMgr.IsPlaying()) return;

        if (!m_EditorUI || !m_EditorUI->GetState().Selection) return;

        auto activeScene = sceneMgr.GetActiveScene();
        if (!activeScene) return;

        const auto& selected = m_EditorUI->GetState().Selection->SelectedEntities;
        if (selected.empty()) {
            ENG_WARN("Keep Simulation Changes: No entity selected!");
            return;
        }

        size_t keptCount = 0;
        std::string lastEntityName;
        for (auto entID : selected) {
            if (activeScene->GetRegistry().valid(entID)) {
                Entity runtimeEntity{ entID, activeScene.get() };
                lastEntityName = runtimeEntity.HasComponent<TagComponent>() ? runtimeEntity.GetComponent<TagComponent>().Tag : "Entity";
                if (sceneMgr.KeepSimulationChanges(runtimeEntity)) {
                    keptCount++;
                }
            }
        }

        if (keptCount == 1) {
            ENG_INFO("Keep Simulation Changes: Successfully saved changes for '{}' to Editor Scene!", lastEntityName);
        } else if (keptCount > 1) {
            ENG_INFO("Keep Simulation Changes: Successfully saved changes for {} entities to Editor Scene!", keptCount);
        }
        UpdateWindowTitle();
    }

    void EditorApp::StopPlayModeWithConfirmation() {
        Input::SetCursorMode(CursorMode::Normal);
        auto& sceneMgr = GetSceneManager();
        if (!sceneMgr.IsPlaying()) return;

        size_t modifiedCount = sceneMgr.GetSimulationModifiedEntities().size();
        if (modifiedCount == 0) {
            Application::Get().OnSceneStop();
            if (m_EditorUI && m_EditorUI->GetState().Selection) {
                m_EditorUI->GetState().Selection->ClearSelectionAndHistory();
            }
            if (m_EditorUI) {
                OutlinerPanel::Refresh(m_EditorUI.get());
            }
            UpdateWindowTitle();
            return;
        }

        using namespace Engivix::UI;
        auto dialog = CreateRef<SFormDialog>();
        dialog->construct();
        dialog->title("Simulation Changes Detected");
        dialog->size({ 480.0f, 210.0f });

        std::string countStr = std::to_string(modifiedCount);
        std::string msg = "Notice: You modified " + countStr + " element" + (modifiedCount > 1 ? "s" : "") + " during Play Mode.\n\n"
                          "Do you want to keep these changes in your level, or discard them and revert to the pre-simulation state?";

        auto textWidget = SNew(STextBlock)
            .text(msg)
            .color(glm::vec4(0.92f, 0.92f, 0.95f, 1.0f));

        dialog->addWidgetSection(
            SNew(SBorder)
                .backgroundColor(glm::vec4(0.10f, 0.10f, 0.12f, 0.75f))
                .borderColor(glm::vec4(0.96f, 0.52f, 0.12f, 0.60f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .padding(12.0f)
                [
                    SNew(SHorizontalBox).spacing(10).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        Engivix::UI::Icon("alert-triangle").iconSize(24).color(glm::vec4(0.98f, 0.65f, 0.15f, 1.0f))
                    ]
                    + hSlot().fill().vCenter()[
                        textWidget
                    ]
                ]
        );

        WeakRef<SFormDialog> weakDialog = dialog;
        dialog->addAction("Cancel", [weakDialog]() {
            if (auto d = weakDialog.lock()) {
                d->close(false);
            }
        });

        dialog->addAction("Discard", [this, weakDialog]() {
            if (auto d = weakDialog.lock()) {
                d->close(true);
            }
            GetSceneManager().ClearSimulationChanges();
            Application::Get().OnSceneStop();
            if (m_EditorUI && m_EditorUI->GetState().Selection) {
                m_EditorUI->GetState().Selection->ClearSelectionAndHistory();
            }
            if (m_EditorUI) {
                OutlinerPanel::Refresh(m_EditorUI.get());
            }
            UpdateWindowTitle();
        });

        dialog->addAction("Keep Changes", [this, weakDialog]() {
            if (auto d = weakDialog.lock()) {
                d->close(true);
            }
            size_t kept = GetSceneManager().KeepAllSimulationChanges();
            ENG_INFO("Simulation changes: Kept {} modified elements in Editor scene.", kept);
            Application::Get().OnSceneStop();
            if (m_EditorUI && m_EditorUI->GetState().Selection) {
                m_EditorUI->GetState().Selection->ClearSelectionAndHistory();
            }
            if (m_EditorUI) {
                OutlinerPanel::Refresh(m_EditorUI.get());
            }
            UpdateWindowTitle();
        }, true);

        dialog->show();
    }

    std::string EditorApp::GetStagedBuildPath() const {
        if (!m_ProjectManager) return "";
        std::string projectPath = m_ProjectManager->GetActiveProjectPath();
        if (projectPath.empty()) return "";
        std::filesystem::path projectDir = std::filesystem::path(projectPath).parent_path();
        return (projectDir / "Saved" / "StagedBuilds" / "Windows").string();
    }

    bool EditorApp::HasStagedBuild() const {
        std::string stagedDir = GetStagedBuildPath();
        if (stagedDir.empty()) return false;
        std::string projName = m_ProjectManager ? m_ProjectManager->GetProjectName() : "";
        if (projName.empty()) projName = "EngivixGame";
        return std::filesystem::exists(std::filesystem::path(stagedDir) / (projName + ".exe"));
    }

    void EditorApp::BuildScripts() {
        std::string lang = m_ProjectManager->GetProjectLanguage();
        if (lang != "C++") {
            // For Blueprint / Lua projects, 'Build' stages the project
            StageProjectWindows();
            return;
        }

        std::string projectPath = m_ProjectManager->GetActiveProjectPath();
        if (!projectPath.empty()) {
            std::filesystem::path projectDir = std::filesystem::path(projectPath).parent_path();
            std::filesystem::path buildBat = projectDir / "build.bat";
            if (std::filesystem::exists(buildBat)) {
                Engivix::UI::UILogger::info("Building C++ project via build.bat...");
                std::string cmd = "cd /d \"" + projectDir.string() + "\" && call build.bat Debug";
                std::system(cmd.c_str());
                Engivix::UI::UILogger::info("Build finished for " + m_ProjectManager->GetProjectName());
                return;
            }
        }
        StageProjectWindows();
    }

    void EditorApp::StageProjectWindows(std::function<void(bool success, const std::string& stagedPath)> onComplete) {
        std::string projectPath = m_ProjectManager->GetActiveProjectPath();
        if (projectPath.empty()) {
            EditorUI::ShowNotification("Cannot Stage: No project is currently loaded.", 2);
            Engivix::UI::UILogger::warn("Cannot Stage Project: No project is currently loaded.");
            if (onComplete) onComplete(false, "");
            return;
        }

        if (m_PackagingTask && m_PackagingTask->IsActive.load()) {
            EditorUI::ShowNotification("A build or staging task is already in progress!", 2);
            Engivix::UI::UILogger::warn("Staging task is already in progress.");
            if (onComplete) onComplete(false, "");
            return;
        }

        StartStagingWorker("", false /* isPackaging */, "Development", onComplete);
    }

    void EditorApp::PackageProjectWindows(const std::string& destinationFolder, const std::string& buildConfig) {
        std::string projectPath = m_ProjectManager->GetActiveProjectPath();
        Engivix::UI::UILogger::info("PackageProjectWindows called (destination='{}', config='{}', projectPath='{}')", destinationFolder, buildConfig, projectPath);
        if (projectPath.empty()) {
            EditorUI::ShowNotification("Cannot Package: No project is currently loaded.", 2);
            Engivix::UI::UILogger::warn("Cannot Package Project: No project is currently loaded.");
            return;
        }

        if (m_PackagingTask && m_PackagingTask->IsActive.load()) {
            EditorUI::ShowNotification("A build or staging task is already in progress!", 2);
            Engivix::UI::UILogger::warn("Packaging is already in progress.");
            return;
        }

        if (destinationFolder.empty()) {
            using namespace Engivix::UI;
            ActiveProjectSettings settings = m_ProjectManager->GetSettings();
            std::string projectDir = std::filesystem::path(projectPath).parent_path().string();
            std::filesystem::path projRootPath(projectDir);
            std::string projName = m_ProjectManager->GetProjectName();
            if (projName.empty()) projName = "EngivixGame";
            std::string defaultOutputDir = (projRootPath / "build").lexically_normal().string();

            auto dialog = CreateRef<SFormDialog>();
            dialog->construct();
            dialog->title("Package Project - Windows (x64)");
            dialog->size({ 580.0f, 520.0f });

            std::vector<std::string> configLabels = { "Development", "Shipping", "Both" };
            int defaultCfgIdx = 0;
            if (settings.BuildConfiguration == "Shipping") defaultCfgIdx = 1;
            else if (settings.BuildConfiguration == "Both") defaultCfgIdx = 2;
            auto selectedConfig = std::make_shared<std::string>(configLabels[defaultCfgIdx]);

            auto getConfigHintText = [](const std::string& cfg) -> std::string {
                if (cfg == "Shipping") {
                    return "Release binaries -> build/Shipping: fast, no validation, no console.";
                }
                if (cfg == "Both") {
                    return "Packages BOTH Debug (build/Development) & Release (build/Shipping).";
                }
                return "Debug binaries -> build/Development: console & GPU validation enabled.";
            };

            auto configHint = CreateRef<STextBlock>();
            configHint->text(getConfigHintText(*selectedConfig))
                .fontSize(11)
                .color(glm::vec4(0.62f, 0.66f, 0.74f, 1.0f));

            auto configCombo = SNew(SComboBox);
            configCombo->heightOverride(26.0f);
            configCombo->addItem("Development (Debug, Console & Validation)");
            configCombo->addItem("Shipping (Release, Fast, No Console)");
            configCombo->addItem("Both (Development + Shipping)");
            configCombo->selectIndex(defaultCfgIdx);

            std::vector<std::string> rhiLabels = {
                "Direct3D 12",
                "Vulkan",
                "Direct3D 11",
                "OpenGL"
            };
            auto rhiCombo = SNew(SComboBox);
            rhiCombo->heightOverride(26.0f);
            rhiCombo->addItem("Direct3D 12 (Recommended)");
            rhiCombo->addItem("Vulkan (Cross-Platform)");
            rhiCombo->addItem("Direct3D 11 (Legacy)");
            rhiCombo->addItem("OpenGL");
            int defaultRhiIdx = 0;
            for (size_t i = 0; i < rhiLabels.size(); ++i) {
                if (settings.RHIBackend == rhiLabels[i]) {
                    defaultRhiIdx = static_cast<int>(i);
                    break;
                }
            }
            rhiCombo->selectIndex(defaultRhiIdx);
            auto selectedRHI = std::make_shared<std::string>(rhiLabels[defaultRhiIdx]);

            auto hasTargeted = [&](const std::string& name) {
                return std::find(settings.TargetedRHIs.begin(), settings.TargetedRHIs.end(), name) != settings.TargetedRHIs.end();
            };
            auto chkDx12 = SNew(SCheckbox).isChecked(hasTargeted("Direct3D 12") || *selectedRHI == "Direct3D 12").label("Direct3D 12 (SM6 / DXR)");
            auto chkVulkan = SNew(SCheckbox).isChecked(hasTargeted("Vulkan") || *selectedRHI == "Vulkan").label("Vulkan");
            auto chkDx11 = SNew(SCheckbox).isChecked(hasTargeted("Direct3D 11") || *selectedRHI == "Direct3D 11").label("Direct3D 11");
            auto chkDx12W = chkDx12.widget;
            auto chkVulkanW = chkVulkan.widget;
            auto chkDx11W = chkDx11.widget;

            rhiCombo->onSelectionChanged([selectedRHI, rhiLabels, chkDx12W, chkVulkanW, chkDx11W](int idx, const FComboBoxItem&) {
                if (idx >= 0 && idx < static_cast<int>(rhiLabels.size())) {
                    *selectedRHI = rhiLabels[idx];
                    if (*selectedRHI == "Direct3D 12") chkDx12W->isChecked(true);
                    else if (*selectedRHI == "Vulkan") chkVulkanW->isChecked(true);
                    else if (*selectedRHI == "Direct3D 11") chkDx11W->isChecked(true);
                }
            });

            std::vector<std::string> levels;
            if (std::filesystem::exists(projectDir)) {
                try {
                    for (const auto& entry : std::filesystem::recursive_directory_iterator(projectDir)) {
                        if (entry.is_regular_file() && entry.path().extension() == ".exlvl") {
                            auto relPath = entry.path().lexically_relative(projectDir).generic_string();
                            if (relPath.find("Saved/") == 0 || relPath.find("build/") == 0 || relPath.find("bin/") == 0) {
                                continue;
                            }
                            levels.push_back(entry.path().filename().string());
                        }
                    }
                } catch (...) {}
            }
            auto levelCombo = SNew(SComboBox);
            levelCombo->heightOverride(26.0f);
            int levelIdx = 0;
            for (size_t i = 0; i < levels.size(); ++i) {
                levelCombo->addItem(levels[i]);
                if (levels[i] == settings.StartupLevel || levels[i] == std::filesystem::path(settings.StartupLevel).filename().string()) {
                    levelIdx = static_cast<int>(i);
                }
            }
            if (!levels.empty()) levelCombo->selectIndex(levelIdx);
            auto selectedLevel = std::make_shared<std::string>(levels.empty() ? settings.StartupLevel : levels[levelIdx]);
            levelCombo->onSelectionChanged([selectedLevel](int, const FComboBoxItem& item) {
                *selectedLevel = item.label;
            });

            auto outputDir = std::make_shared<std::string>(defaultOutputDir);
            auto resolveDeliverySubdir = [](const std::string& baseDir, const std::string& cfg) -> std::filesystem::path {
                std::filesystem::path base = baseDir.empty() ? std::filesystem::path("build") : std::filesystem::path(baseDir);
                std::string leaf = base.filename().string();
                if (leaf == "Development" || leaf == "Shipping") {
                    base = base.parent_path();
                }
                return (base / cfg).lexically_normal();
            };
            auto makePreviewText = [projName, resolveDeliverySubdir](const std::string& dir, const std::string& cfg) {
                if (cfg == "Both") {
                    std::filesystem::path devExe = resolveDeliverySubdir(dir, "Development") / (projName + ".exe");
                    std::filesystem::path shipExe = resolveDeliverySubdir(dir, "Shipping") / (projName + ".exe");
                    return std::string("Output: .../Development/") + devExe.filename().string() + "  &  .../Shipping/" + shipExe.filename().string();
                }
                std::filesystem::path targetExe = resolveDeliverySubdir(dir, cfg) / (projName + ".exe");
                return std::string("Executable: ") + targetExe.string();
            };

            auto outputPreview = CreateRef<STextBlock>();
            outputPreview->text(makePreviewText(*outputDir, *selectedConfig))
                .fontSize(11)
                .color(glm::vec4(0.55f, 0.78f, 0.96f, 0.95f));

            configCombo->onSelectionChanged([selectedConfig, configLabels, configHint, getConfigHintText, outputDir, outputPreview, makePreviewText](int idx, const FComboBoxItem&) {
                if (idx >= 0 && idx < static_cast<int>(configLabels.size())) {
                    *selectedConfig = configLabels[idx];
                    configHint->text(getConfigHintText(*selectedConfig));
                    outputPreview->text(makePreviewText(*outputDir, *selectedConfig));
                }
            });

            auto outputInput = CreateRef<SEditableText>();
            outputInput->text(*outputDir)
                .placeholder("Project/build")
                .onTextChanged([outputDir, selectedConfig, outputPreview, makePreviewText](const std::string& val) {
                    *outputDir = val;
                    outputPreview->text(makePreviewText(val, *selectedConfig));
                });

            auto browseBtn = CreateRef<SButton>();
            browseBtn->text("Browse...")
                .secondary()
                .onClicked([outputDir, outputInput, outputPreview, makePreviewText, selectedConfig, projName]() {
                    auto picked = NativeDialogs::PickFolder();
                    if (picked.has_value() && !picked->empty()) {
                        std::filesystem::path chosen(*picked);
                        std::string leaf = chosen.filename().string();
                        if (leaf != "build" && leaf != projName) {
                            chosen /= projName;
                        }
                        *outputDir = chosen.lexically_normal().string();
                        outputInput->text(*outputDir);
                        outputPreview->text(makePreviewText(*outputDir, *selectedConfig));
                    }
                });
            browseBtn->heightOverride(26.0f);
            browseBtn->padding(12.0f, 4.0f);

            auto resetBtn = CreateRef<SButton>();
            resetBtn->text("Default")
                .secondary()
                .onClicked([outputDir, outputInput, outputPreview, makePreviewText, selectedConfig, defaultOutputDir]() {
                    *outputDir = defaultOutputDir;
                    outputInput->text(defaultOutputDir);
                    outputPreview->text(makePreviewText(defaultOutputDir, *selectedConfig));
                });
            resetBtn->heightOverride(26.0f);
            resetBtn->padding(10.0f, 4.0f);

            auto outputInputFrame = CreateRef<SBorder>();
            outputInputFrame->color(glm::vec4(0.06f, 0.065f, 0.08f, 1.0f))
                .borderColor(glm::vec4(0.24f, 0.27f, 0.34f, 0.9f))
                .borderThickness(1.0f)
                .cornerRadius(4.0f)
                .p(6.0f, 3.0f);
            outputInputFrame->heightOverride(26.0f);
            outputInputFrame->setContent(outputInput);

            auto makeSectionCard = [](const std::string& sectionTitle, Ref<SWidget> body) -> Ref<SWidget> {
                auto card = CreateRef<SBorder>();
                card->color(glm::vec4(0.11f, 0.12f, 0.15f, 0.95f))
                    .borderColor(glm::vec4(0.22f, 0.25f, 0.31f, 0.85f))
                    .borderThickness(1.0f)
                    .cornerRadius(6.0f)
                    .p(12.0f);

                auto titleLbl = SNew(STextBlock)
                    .text(sectionTitle)
                    .bold()
                    .fontSize(11)
                    .color(glm::vec4(0.58f, 0.74f, 0.96f, 1.0f));
                auto sep = CreateRef<SDivider>();
                sep->thickness(1.0f).color(glm::vec4(0.22f, 0.25f, 0.31f, 0.6f));

                auto cardBox = SNew(SVerticalBox).spacing(9)
                    + vSlot().autoHeight()[ titleLbl ]
                    + vSlot().autoHeight()[ sep ]
                    + vSlot().autoHeight()[ body ];
                card->setContent(cardBox.widget);
                return card;
            };

            std::string metaSummary = projName + "  |  v" + (settings.Version.empty() ? "1.0.0" : settings.Version) +
                "  |  " + (settings.Language.empty() ? "Lua" : settings.Language) +
                " (" + (settings.Mode.empty() ? "3D" : settings.Mode) + ")";

            auto headerBanner = CreateRef<SBorder>();
            headerBanner->color(glm::vec4(0.09f, 0.13f, 0.19f, 0.95f))
                .borderColor(glm::vec4(0.20f, 0.42f, 0.68f, 0.65f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .p(12.0f, 9.0f);
            {
                auto bannerBox = SNew(SVerticalBox).spacing(3)
                    + vSlot().autoHeight()[
                        SNew(STextBlock)
                            .text("Windows Standalone Package Settings")
                            .bold()
                            .fontSize(13)
                            .color(glm::vec4(0.95f, 0.97f, 1.0f, 1.0f))
                    ]
                    + vSlot().autoHeight()[
                        SNew(STextBlock)
                            .text(metaSummary)
                            .fontSize(11)
                            .color(glm::vec4(0.70f, 0.76f, 0.86f, 0.95f))
                    ];
                headerBanner->setContent(bannerBox.widget);
            }

            auto rhiBody = SNew(SVerticalBox).spacing(8)
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(10).vCenter()
                    + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Default RHI:").bold().fontSize(12) ]
                    + hSlot().fill()[ rhiCombo ]
                ]
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(10).vCenter()
                    + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Targeted RHIs:").bold().fontSize(12) ]
                    + hSlot().fill()[
                        SNew(SHorizontalBox).spacing(12)
                        + hSlot().autoWidth()[ chkDx12 ]
                        + hSlot().autoWidth()[ chkVulkan ]
                        + hSlot().autoWidth()[ chkDx11 ]
                    ]
                ]
                + vSlot().autoHeight()[
                    SNew(STextBlock)
                        .text("Players can switch between enabled Targeted RHIs at runtime.")
                        .fontSize(11)
                        .color(glm::vec4(0.62f, 0.66f, 0.74f, 1.0f))
                ];

            auto outputBody = SNew(SVerticalBox).spacing(8)
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(10).vCenter()
                    + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Build Config:").bold().fontSize(12) ]
                    + hSlot().fill()[ configCombo ]
                ]
                + vSlot().autoHeight()[
                    configHint
                ]
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(10).vCenter()
                    + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Startup Level:").bold().fontSize(12) ]
                    + hSlot().fill()[ levelCombo ]
                ]
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(10).vCenter()
                    + hSlot().basis(125.0f).vCenter()[ SNew(STextBlock).text("Output Folder:").bold().fontSize(12) ]
                    + hSlot().fill()[ outputInputFrame ]
                    + hSlot().autoWidth()[ browseBtn ]
                    + hSlot().autoWidth()[ resetBtn ]
                ]
                + vSlot().autoHeight()[
                    outputPreview
                ];

            auto formBox = SNew(SVerticalBox).spacing(10)
                + vSlot().autoHeight()[ headerBanner ]
                + vSlot().autoHeight()[ makeSectionCard("GRAPHICS & RHI TARGET", rhiBody.widget) ]
                + vSlot().autoHeight()[ makeSectionCard("BUILD CONFIGURATION & OUTPUT", outputBody.widget) ];

            WeakRef<SFormDialog> weakDialog = dialog;
            dialog->addWidgetSection(formBox.widget);
            dialog->addAction("Cancel", [weakDialog]() {
                if (auto dlg = weakDialog.Lock()) {
                    dlg->close(false);
                }
                Engivix::UI::UILogger::info("Packaging cancelled by user.");
            });
            dialog->addAction("Package Project", [this, weakDialog, selectedRHI, chkDx12, chkVulkan, chkDx11, selectedLevel, selectedConfig, outputDir, defaultOutputDir]() {
                std::string chosenDir = *outputDir;
                if (chosenDir.empty()) {
                    chosenDir = defaultOutputDir;
                }
                if (auto dlg = weakDialog.Lock()) {
                    dlg->close(true);
                }
                ActiveProjectSettings updated = m_ProjectManager->GetSettings();
                updated.RHIBackend = *selectedRHI;
                updated.TargetedRHIs.clear();
                if (chkDx12->isChecked()) updated.TargetedRHIs.push_back("Direct3D 12");
                if (chkVulkan->isChecked()) updated.TargetedRHIs.push_back("Vulkan");
                if (chkDx11->isChecked()) updated.TargetedRHIs.push_back("Direct3D 11");
                if (std::find(updated.TargetedRHIs.begin(), updated.TargetedRHIs.end(), updated.RHIBackend) == updated.TargetedRHIs.end() &&
                    updated.RHIBackend != "OpenGL") {
                    updated.TargetedRHIs.push_back(updated.RHIBackend);
                }
                if (updated.TargetedRHIs.empty()) updated.TargetedRHIs.push_back(updated.RHIBackend);
                updated.BuildConfiguration = *selectedConfig;
                if (!selectedLevel->empty()) updated.StartupLevel = *selectedLevel;
                m_ProjectManager->SaveSettings(updated);

                PackageProjectWindows(chosenDir, *selectedConfig);
            }, true);
            dialog->show();
            Engivix::UI::UILogger::info("Package Project modal shown (UIApplication={}, windows={}, levels={}, config='{}', defaultOutput='{}').",
                Engivix::UI::UIApplication::isSet(),
                Engivix::UI::UIApplication::isSet() ? Engivix::UI::UIApplication::get().getWindows().size() : 0,
                levels.size(),
                *selectedConfig,
                defaultOutputDir);
            return;
        }

        std::string targetDir = destinationFolder;
        std::string effectiveConfig = buildConfig;
        if (effectiveConfig.empty()) {
            effectiveConfig = m_ProjectManager->GetSettings().BuildConfiguration;
        }
        if (effectiveConfig != "Shipping" && effectiveConfig != "Development" && effectiveConfig != "Both") {
            effectiveConfig = "Development";
        }

        std::string projName = m_ProjectManager->GetProjectName();
        if (projName.empty()) projName = "EngivixGame";

        auto resolveSubfolder = [](const std::string& baseDir, const std::string& cfg) -> std::filesystem::path {
            std::filesystem::path p = std::filesystem::path(baseDir).lexically_normal();
            std::string leaf = p.filename().string();
            if (leaf == "Development" || leaf == "Shipping") {
                p = p.parent_path();
            }
            return (p / cfg).lexically_normal();
        };

        if (effectiveConfig == "Both") {
            std::filesystem::path devFolder = resolveSubfolder(targetDir, "Development");
            std::filesystem::path shipFolder = resolveSubfolder(targetDir, "Shipping");
            Engivix::UI::UILogger::info("Packaging project '" + projName + "' [Both: Development & Shipping] under: " + std::filesystem::path(targetDir).lexically_normal().string());
            StartStagingWorker(devFolder.string(), true /* isPackaging */, "Development", [this, shipFolder](bool devOk, const std::string&) {
                if (devOk) {
                    StartStagingWorker(shipFolder.string(), true /* isPackaging */, "Shipping", nullptr);
                }
            });
            return;
        }

        std::filesystem::path finalDeliveryFolder = resolveSubfolder(targetDir, effectiveConfig);
        Engivix::UI::UILogger::info("Packaging project '" + projName + "' [" + effectiveConfig + "] to: " + finalDeliveryFolder.string());

        StartStagingWorker(finalDeliveryFolder.string(), true /* isPackaging */, effectiveConfig, nullptr);
    }

    void EditorApp::LaunchStagedBuild() {
        std::string projectPath = m_ProjectManager->GetActiveProjectPath();
        if (projectPath.empty()) {
            EditorUI::ShowNotification("Cannot Test: No project is currently loaded.", 2);
            Engivix::UI::UILogger::warn("Cannot test staged build: No project loaded.");
            return;
        }

        std::string stagedDir = GetStagedBuildPath();
        std::string projName = m_ProjectManager->GetProjectName();
        if (projName.empty()) projName = "EngivixGame";

        std::filesystem::path stagedExe = std::filesystem::path(stagedDir) / (projName + ".exe");

        if (!std::filesystem::exists(stagedExe)) {
            EditorUI::ShowNotification("No staged build found. Staging project first...", 2);
            Engivix::UI::UILogger::info("No staged build found. Initiating stage build...");
            StageProjectWindows([this](bool success, const std::string& stagedPath) {
                if (success) {
                    LaunchStagedBuild();
                } else {
                    EditorUI::ShowNotification("Failed to launch: Staging failed.", 3);
                }
            });
            return;
        }

        if (GetSceneManager().IsDirty()) {
            SaveScene();
        }

        Engivix::UI::UILogger::info("Launching Staged Build: " + stagedExe.string());

#ifdef _WIN32
        STARTUPINFOA si;
        PROCESS_INFORMATION pi;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        ZeroMemory(&pi, sizeof(pi));

        std::string cmd = "\"" + stagedExe.string() + "\"";
        std::vector<char> cmdBuffer(cmd.begin(), cmd.end());
        cmdBuffer.push_back('\0');

        BOOL success = CreateProcessA(
            stagedExe.string().c_str(),
            cmdBuffer.data(),
            NULL,
            NULL,
            FALSE,
            0,
            NULL,
            stagedDir.c_str(),
            &si,
            &pi
        );

        if (success) {
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            EditorUI::ShowNotification("Launched Staged Build: " + projName, 1);
            Engivix::UI::UILogger::info("Staged build launched successfully.");
        } else {
            DWORD errCode = GetLastError();
            EditorUI::ShowNotification("Failed to launch staged build. Error: " + std::to_string(errCode), 3);
            Engivix::UI::UILogger::error("Failed to launch staged build. Error code: " + std::to_string(errCode));
        }
#else
        std::string cmd = "cd \"" + stagedDir + "\" && ./" + projName + " &";
        int res = std::system(cmd.c_str());
        (void)res;
#endif
    }

    void EditorApp::StartStagingWorker(const std::string& finalDeliveryFolder, bool isPackaging, const std::string& buildConfig, std::function<void(bool success, const std::string& stagedPath)> onComplete) {
        if (GetSceneManager().IsDirty()) {
            SaveScene();
        }

        const std::string effectiveConfig = (buildConfig == "Shipping" || buildConfig == "Release") ? "Shipping" : "Development";
        const bool useRelease = (effectiveConfig == "Shipping");

        std::string projectPath = m_ProjectManager->GetActiveProjectPath();
        std::string projName = m_ProjectManager->GetProjectName();
        if (projName.empty()) projName = "EngivixGame";

        std::string startupLevel = m_ProjectManager ? m_ProjectManager->GetSettings().StartupLevel : "";
        if (startupLevel.empty() && m_ProjectManager) {
            startupLevel = m_ProjectManager->GetLastLevel();
        }

        std::filesystem::path stagedFolder(GetStagedBuildPath());
        Engivix::UI::UILogger::info((isPackaging ? "Packaging project '" : "Staging project '") + projName + "' [" + effectiveConfig + "] to: " + stagedFolder.string());

        // Initialize background task state
        m_PackagingTask = std::make_shared<PackagingTaskState>();
        m_PackagingTask->IsActive = true;
        m_PackagingTask->CancelRequested = false;
        m_PackagingTask->Progress = 0.0f;
        m_PackagingTask->StageName = isPackaging ? ("Initializing " + effectiveConfig + " package...") : "Initializing staging...";
        m_PackagingTask->DetailText = "";
        m_PackagingTask->OutputFolder = stagedFolder.string();
        m_PackagingTask->FinalDeliveryFolder = finalDeliveryFolder;
        m_PackagingTask->IsPackaging = isPackaging;
        m_PackagingTask->OnComplete = onComplete;

        // Create and show non-blocking progress popup in bottom-right corner
        float winWidth = (float)Application::Get().GetWindow().GetWidth();
        float winHeight = (float)Application::Get().GetWindow().GetHeight();
        float cardW = 380.0f;
        float cardH = 100.0f;

        Ref<Engivix::UI::SButton> cancelBtn;
        Ref<Engivix::UI::SProgressBar> progBar;
        Ref<Engivix::UI::SLabel> stageLabel;
        Ref<Engivix::UI::SLabel> detailLabel;

        auto card = SNew(Engivix::UI::SBorder)
            .backgroundColor(glm::vec4(0.12f, 0.13f, 0.16f, 0.96f))
            .borderColor(glm::vec4(0.25f, 0.28f, 0.35f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .p(12.0f);

        auto contentLayout = SNew(Engivix::UI::SVerticalBox);
        contentLayout->spacing(6.0f);

        auto topRow = SNew(Engivix::UI::SHorizontalBox);
        topRow->spacing(8.0f);

        *topRow << Engivix::UI::hSlot().autoWidth().vCenter()[
            SNew(Engivix::UI::SIcon).iconName(isPackaging ? "package" : "layers").size(16.0f).color(glm::vec4(0.4f, 0.8f, 1.0f, 1.0f))
        ];
        *topRow << Engivix::UI::hSlot().autoWidth().vCenter()[
            SNew(Engivix::UI::SLabel).text((isPackaging ? "Packaging " : "Staging ") + projName + " [Windows - " + effectiveConfig + "]").color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
        ];
        *topRow << Engivix::UI::hSlot().fill()[ SNew(Engivix::UI::SSpacer) ];
        *topRow << Engivix::UI::hSlot().autoWidth().vCenter()[
            SAssignNew(cancelBtn, Engivix::UI::SButton)
                .text("Cancel")
                .padding(8.0f, 3.0f)
                .glass()
                .onClicked([task = m_PackagingTask]() {
                    if (task) {
                        task->CancelRequested.store(true);
                        std::lock_guard<std::mutex> lock(task->Mutex);
                        task->StageName = "Cancelling build...";
                    }
                })
        ];

        *contentLayout << Engivix::UI::vSlot().autoHeight()[topRow];

        *contentLayout << Engivix::UI::vSlot().autoHeight()[
            SAssignNew(stageLabel, Engivix::UI::SLabel)
                .text("Preparing files...")
                .color(glm::vec4(0.75f, 0.75f, 0.78f, 1.0f))
        ];

        *contentLayout << Engivix::UI::vSlot().autoHeight()[
            SAssignNew(progBar, Engivix::UI::SProgressBar)
                .value(0.0f)
                .thickness(6.0f)
                .color(glm::vec4(0.18f, 0.65f, 1.0f, 1.0f))
        ];

        *contentLayout << Engivix::UI::vSlot().autoHeight()[
            SAssignNew(detailLabel, Engivix::UI::SLabel)
                .text("")
                .color(glm::vec4(0.55f, 0.55f, 0.58f, 1.0f))
        ];

        card->setContent(contentLayout);

        card->widthOverride(cardW).heightOverride(cardH);
        m_PackagingPopup = card;
        m_PackagingProgressBar = progBar;
        m_PackagingStageLabel = stageLabel;
        m_PackagingDetailLabel = detailLabel;

        Engivix::UI::PopupManager::get().addPopup(card)
            .anchorPoint({ winWidth - cardW - 20.0f, winHeight - 35.0f })
            .orientation(Engivix::UI::EPopupOrientation::Above)
            .autoFlip(false);

        // Precompile all engine shaders on Main Thread (active OpenGL context) so bytecode binaries are ready
#ifdef _WIN32
        char curModulePath[MAX_PATH] = { 0 };
        if (GetModuleFileNameA(NULL, curModulePath, MAX_PATH) != 0) {
            std::filesystem::path currentBinDir = std::filesystem::path(curModulePath).parent_path();
            ShaderCache::PrecompileShaders(currentBinDir / "assets" / "shaders");
        }
#endif

        // Clean up previous thread if finished
        if (m_PackagingThread && m_PackagingThread->joinable()) {
            m_PackagingThread->join();
        }

        // Launch background worker thread
        auto task = m_PackagingTask;
        m_PackagingThread = std::make_unique<std::thread>([task, projectPath, projName, stagedFolder, finalDeliveryFolder, isPackaging, startupLevel, effectiveConfig, useRelease]() {
            try {
                std::filesystem::path projectDir = std::filesystem::path(projectPath).parent_path();

                auto setStatus = [&](const std::string& stage, const std::string& detail = "") {
                    std::lock_guard<std::mutex> lock(task->Mutex);
                    task->StageName = stage;
                    task->DetailText = detail;
                };

                auto checkCancelled = [&]() -> bool {
                    if (task->CancelRequested.load()) {
                        setStatus("Cancelling...", "Cleaning up partial build files...");
                        task->WasCancelled = true;
                        task->Finished = true;
                        task->IsActive = false;
                        return true;
                    }
                    return false;
                };

                setStatus(isPackaging ? ("Preparing " + effectiveConfig + " package...") : "Preparing staging...", "Creating staging directory...");
                std::filesystem::create_directories(stagedFolder);

                if (checkCancelled()) return;

                // 1. Locate player runtime executable for requested Build Configuration
                std::filesystem::path editorBinDir;
                std::filesystem::path playerExe;
                const std::string cfgFolder = useRelease ? "Release" : "Debug";
#ifdef _WIN32
                char currentExePath[MAX_PATH] = { 0 };
                if (GetModuleFileNameA(NULL, currentExePath, MAX_PATH) != 0) {
                    editorBinDir = std::filesystem::path(currentExePath).parent_path();
                    auto siblingCfgPlayer = editorBinDir.parent_path() / cfgFolder / "EngivixPlayer.exe";
                    if (std::filesystem::exists(siblingCfgPlayer)) {
                        playerExe = siblingCfgPlayer;
                    } else if (!useRelease && std::filesystem::exists(editorBinDir / "EngivixPlayer.exe")) {
                        playerExe = editorBinDir / "EngivixPlayer.exe";
                    }
                }
#endif
                if (playerExe.empty()) {
                    std::vector<std::string> searchPaths = {
                        "build/bin/" + cfgFolder + "/EngivixPlayer.exe",
                        "bin/" + cfgFolder + "/EngivixPlayer.exe"
                    };
                    if (!useRelease) {
                        searchPaths.push_back("EngivixPlayer.exe");
                    }
                    for (const auto& p : searchPaths) {
                        if (std::filesystem::exists(p)) {
                            playerExe = std::filesystem::absolute(p);
                            break;
                        }
                    }
                }

                // Auto-compile Release (Shipping) runtime binaries on demand if not yet built
                const std::string requiredCoreDll = useRelease ? "Engine.dll" : "Engined.dll";
                if (useRelease && (playerExe.empty() || !std::filesystem::exists(playerExe.parent_path() / requiredCoreDll))) {
                    std::filesystem::path cmakeBuildDir;
                    std::filesystem::path probe = !editorBinDir.empty() ? editorBinDir : std::filesystem::current_path();
                    for (int depth = 0; depth < 6 && !probe.empty(); ++depth) {
                        if (std::filesystem::exists(probe / "CMakeCache.txt")) {
                            cmakeBuildDir = probe;
                            break;
                        }
                        if (std::filesystem::exists(probe / "build" / "CMakeCache.txt")) {
                            cmakeBuildDir = probe / "build";
                            break;
                        }
                        probe = probe.parent_path();
                    }
                    if (!cmakeBuildDir.empty()) {
                        setStatus("Building Shipping (Release) Engine...", "Compiling Engine & EngivixPlayer...");
                        std::string buildCmd = "cmake --build \"" + cmakeBuildDir.string() +
                            "\" --config Release --target Engine Engivix.Renderer Engivix.Physics2D Engivix.Physics3D EngivixPlayer -j 1";
                        int rc = std::system(buildCmd.c_str());
                        if (rc == 0) {
                            auto builtPlayer = cmakeBuildDir / "bin" / "Release" / "EngivixPlayer.exe";
                            if (std::filesystem::exists(builtPlayer)) {
                                playerExe = builtPlayer;
                            }
                        }
                    }
                }

                if (playerExe.empty()) {
                    std::lock_guard<std::mutex> lock(task->Mutex);
                    task->ErrorMessage = "Standalone Player executable (EngivixPlayer.exe) for '" + cfgFolder + "' was not found!";
                    task->Finished = true;
                    task->IsActive = false;
                    return;
                }

                std::filesystem::path binDir = playerExe.parent_path();
                if (editorBinDir.empty()) editorBinDir = binDir;

                // Read project language
                std::string lang = "Blueprint";
                try {
                    std::ifstream pf(projectPath);
                    if (pf.is_open()) {
                        nlohmann::json pj;
                        pf >> pj;
                        lang = pj.value("Language", "Blueprint");
                    }
                } catch (...) {}

                // If C++, compile project first using build.bat if available
                if (lang == "C++") {
                    if (checkCancelled()) return;
                    std::filesystem::path buildBat = projectDir / "build.bat";
                    if (std::filesystem::exists(buildBat)) {
                        setStatus("Compiling C++ project binaries...", "Running build.bat " + cfgFolder + "...");
                        std::string cmd = "cd /d \"" + projectDir.string() + "\" && call build.bat " + cfgFolder;
                        std::system(cmd.c_str());
                    }
                    std::filesystem::path gameExe = projectDir / "bin" / cfgFolder / (projName + ".exe");
                    if (!std::filesystem::exists(gameExe)) {
                        gameExe = projectDir / "bin" / (projName + ".exe");
                    }
                    if (std::filesystem::exists(gameExe)) {
                        playerExe = gameExe;
                    }
                }

                if (checkCancelled()) return;

                // Gather config-matched DLLs (strict separation between Debug and Shipping Release)
                const std::vector<std::string> debugDlls = {
                    "Engined.dll",
                    "Engivix.Rendererd.dll",
                    "Engivix.Foundationd.dll",
                    "Engivix.Platformd.dll",
                    "Engivix.VFSd.dll",
                    "EngivixUI_Cored.dll",
                    "Engivix.Physics2Dd.dll",
                    "Engivix.Physics3Dd.dll"
                };
                const std::vector<std::string> releaseDlls = {
                    "Engine.dll",
                    "Engivix.Renderer.dll",
                    "Engivix.Foundation.dll",
                    "Engivix.Platform.dll",
                    "Engivix.VFS.dll",
                    "EngivixUI_Core.dll",
                    "Engivix.Physics2D.dll",
                    "Engivix.Physics3D.dll"
                };
                const auto& dlls = useRelease ? releaseDlls : debugDlls;
                const auto& oppositeDlls = useRelease ? debugDlls : releaseDlls;

                auto cleanStaleConfigArtifacts = [&](const std::filesystem::path& folder) {
                    if (!std::filesystem::exists(folder)) return;
                    std::error_code ec;
                    for (const auto& staleDll : oppositeDlls) {
                        std::filesystem::remove(folder / staleDll, ec);
                    }
                    if (useRelease) {
                        for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
                            if (entry.is_regular_file(ec) && entry.path().extension() == ".pdb") {
                                std::filesystem::remove(entry.path(), ec);
                            }
                        }
                    }
                };
                cleanStaleConfigArtifacts(stagedFolder);

                auto resolveBinSubdir = [&](const std::filesystem::path& relSub) -> std::filesystem::path {
                    if (std::filesystem::exists(binDir / relSub)) return binDir / relSub;
                    if (std::filesystem::exists(editorBinDir / relSub)) return editorBinDir / relSub;
                    return binDir / relSub;
                };

                size_t totalFiles = 2; // game exe + exproj
                for (const auto& dll : dlls) {
                    if (std::filesystem::exists(binDir / dll)) totalFiles++;
                }

                auto countDirFiles = [](const std::filesystem::path& dir) -> size_t {
                    size_t c = 0;
                    if (!std::filesystem::exists(dir)) return 0;
                    try {
                        for (const auto& e : std::filesystem::recursive_directory_iterator(dir)) {
                            if (e.is_regular_file()) c++;
                        }
                    } catch (...) {}
                    return c;
                };

                std::filesystem::path srcAssetsTextures = resolveBinSubdir(std::filesystem::path("assets") / "Textures");
                std::filesystem::path srcShadersDir = resolveBinSubdir(std::filesystem::path("assets") / "shaders");
                std::filesystem::path srcEngineContent = resolveBinSubdir("EngineContent");
                std::filesystem::path srcFonts = resolveBinSubdir("Fonts");

                totalFiles += countDirFiles(srcAssetsTextures);
                totalFiles += countDirFiles(srcShadersDir);
                totalFiles += countDirFiles(srcEngineContent);
                // Note: UIIcons are intentionally excluded from packaged game (Editor-only)
                totalFiles += countDirFiles(srcFonts);
                totalFiles += countDirFiles(projectDir / "Content");
                totalFiles += countDirFiles(projectDir / "Scripts");

                size_t copiedFiles = 0;
                auto copyFileTracked = [&](const std::filesystem::path& src, const std::filesystem::path& dst, const std::string& stage) -> bool {
                    if (checkCancelled()) return false;
                    try {
                        std::filesystem::create_directories(dst.parent_path());
                        bool needCopy = true;
                        if (std::filesystem::exists(dst)) {
                            std::error_code ec1, ec2;
                            auto tSrc = std::filesystem::last_write_time(src, ec1);
                            auto tDst = std::filesystem::last_write_time(dst, ec2);
                            auto sSrc = std::filesystem::file_size(src, ec1);
                            auto sDst = std::filesystem::file_size(dst, ec2);
                            if (!ec1 && !ec2 && tSrc <= tDst && sSrc == sDst) {
                                needCopy = false;
                            }
                        }
                        if (needCopy) {
                            std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing);
                        }
                        copiedFiles++;
                        if (totalFiles > 0) {
                            task->Progress.store(std::min(0.99f, (float)copiedFiles / (float)totalFiles));
                        }
                        setStatus(stage, src.filename().string());
                    } catch (...) {}
                    return true;
                };

                auto copyDirTracked = [&](const std::filesystem::path& srcDir, const std::filesystem::path& dstDir, const std::string& stage, const std::string& excludeSubstring = "") -> bool {
                    if (!std::filesystem::exists(srcDir)) return true;
                    try {
                        for (const auto& entry : std::filesystem::recursive_directory_iterator(srcDir)) {
                            if (checkCancelled()) return false;
                            if (entry.is_regular_file()) {
                                auto rel = std::filesystem::relative(entry.path(), srcDir);
                                if (!excludeSubstring.empty() && rel.generic_string().find(excludeSubstring) != std::string::npos) {
                                    continue;
                                }
                                auto targetPath = dstDir / rel;
                                copyFileTracked(entry.path(), targetPath, stage);
                            }
                        }
                    } catch (...) {}
                    return true;
                };

                // 1. Copy executable
                setStatus("Staging Game Executable...", projName + ".exe (" + effectiveConfig + ")");
                if (!copyFileTracked(playerExe, stagedFolder / (projName + ".exe"), "Staging Game Executable...")) return;

                // 2. Copy Engine DLLs
                for (const auto& dll : dlls) {
                    if (std::filesystem::exists(binDir / dll)) {
                        if (!copyFileTracked(binDir / dll, stagedFolder / dll, "Staging Engine DLLs...")) return;
                    }
                }

                // 3. Package Shaders into shaders.pak (EPAK archive with bytecode binary cache)
                setStatus("Packaging Shaders Bytecode...", "Building assets/shaders.pak...");
                std::filesystem::path outputShadersPak = stagedFolder / "assets" / "shaders.pak";
                if (std::filesystem::exists(srcShadersDir)) {
                    ShaderCache::BuildShadersPak(srcShadersDir, outputShadersPak);
                }
                // Copy Textures and remaining asset directories
                if (std::filesystem::exists(srcAssetsTextures)) {
                    if (!copyDirTracked(srcAssetsTextures, stagedFolder / "assets" / "Textures", "Staging Textures...")) return;
                }
                // Also copy loose shaders as fallback for unsupported drivers
                if (std::filesystem::exists(srcShadersDir)) {
                    if (!copyDirTracked(srcShadersDir, stagedFolder / "assets" / "shaders", "Staging Shaders fallback...")) return;
                }
                // Copy Engine Content (Smart-Pruned for Packaging, Editor-AI excluded for Staging)
                if (std::filesystem::exists(srcEngineContent)) {
                    if (isPackaging) {
                        setStatus("Stripping & Staging Engine Content...", "Analyzing EngineContent usage...");
                        auto engineStripStats = SmartBuildStripper::StripAndStageEngineContent(
                            projectDir,
                            srcEngineContent,
                            stagedFolder / "EngineContent",
                            startupLevel,
                            [&](float progress, const std::string& stage, const std::string& asset) {
                                if (checkCancelled()) return;
                                setStatus(stage, asset);
                            }
                        );
                        double savedEngineMB = (double)engineStripStats.PrunedBytes / (1024.0 * 1024.0);
                        Engivix::UI::UILogger::info(
                            "SmartBuildStripper (EngineContent): Staged " + std::to_string(engineStripStats.RetainedAssets) +
                            " files (" + std::to_string((double)engineStripStats.RetainedBytes / (1024.0 * 1024.0)) + " MB), pruned " +
                            std::to_string(engineStripStats.PrunedAssets) + " unused/editor files (" + std::to_string(savedEngineMB) + " MB saved)"
                        );
                    } else {
                        for (const auto& entry : std::filesystem::recursive_directory_iterator(srcEngineContent)) {
                            if (checkCancelled()) return;
                            if (entry.is_regular_file()) {
                                auto rel = std::filesystem::relative(entry.path(), srcEngineContent);
                                if (SmartBuildStripper::IsEditorOnlyEngineContentPath(rel.generic_string())) {
                                    continue;
                                }
                                if (!copyFileTracked(entry.path(), stagedFolder / "EngineContent" / rel, "Staging Engine Content...")) return;
                            }
                        }
                    }
                }

                // Copy Fonts (Note: UIIcons are strictly excluded from shipping/staged builds to eliminate launch hitching)
                if (!copyDirTracked(srcFonts, stagedFolder / "Fonts", "Staging Fonts...")) return;

                // 4. Copy Project Content & .exproj (with Smart Auto-Pruning for Packaging)
                if (isPackaging) {
                    setStatus("Stripping & Staging Content...", "Analyzing asset dependencies...");
                    auto stripStats = SmartBuildStripper::StripAndStageContent(
                        projectDir, 
                        stagedFolder / "Content", 
                        startupLevel,
                        [&](float progress, const std::string& stage, const std::string& asset) {
                            if (checkCancelled()) return;
                            setStatus(stage, asset);
                        }
                    );
                    double savedMB = (double)stripStats.PrunedBytes / (1024.0 * 1024.0);
                    Engivix::UI::UILogger::info("SmartBuildStripper: Staged " + std::to_string(stripStats.RetainedAssets) + 
                                              " assets, auto-pruned " + std::to_string(stripStats.PrunedAssets) + 
                                              " unreachable assets (" + std::to_string(savedMB) + " MB saved)");
                } else {
                    if (!copyDirTracked(projectDir / "Content", stagedFolder / "Content", "Staging Project Content...")) return;
                }

                if (!copyDirTracked(projectDir / "Scripts", stagedFolder / "Scripts", "Staging Lua Scripts...")) return;
                if (!copyFileTracked(projectPath, stagedFolder / std::filesystem::path(projectPath).filename(), "Finalizing Staging...")) return;
                if (!copyFileTracked(projectPath, stagedFolder / "game.exproj", "Finalizing Staging...")) return;

                // 4.5. Shipping-only: Pack Content/, Scripts/, and EngineContent/ into zlib-compressed & protected .pak archives
                if (isPackaging && useRelease) {
                    auto packAndStripDir = [&](const std::string& dirName, const std::string& pakName) -> bool {
                        if (checkCancelled()) return false;
                        std::filesystem::path srcDir = stagedFolder / dirName;
                        std::filesystem::path dstPak = stagedFolder / pakName;
                        if (!std::filesystem::exists(srcDir)) return true;

                        bool hasFiles = false;
                        std::error_code ec;
                        for (const auto& entry : std::filesystem::recursive_directory_iterator(srcDir, ec)) {
                            if (entry.is_regular_file(ec)) {
                                hasFiles = true;
                                break;
                            }
                        }
                        if (!hasFiles) {
                            std::filesystem::remove_all(srcDir, ec);
                            return true;
                        }

                        setStatus("Packing Shipping Archive...", pakName + " (zlib + protection)");
                        if (VFS::BuildPak(srcDir.string(), dstPak.string(), true, true)) {
                            std::filesystem::remove_all(srcDir, ec);
                            Engivix::UI::UILogger::info("Packaged Shipping archive: " + pakName);
                        } else {
                            Engivix::UI::UILogger::warn("Failed building " + pakName + ", keeping loose " + dirName + "/");
                        }
                        return true;
                    };

                    if (!packAndStripDir("EngineContent", "EngineContent.pak")) return;
                    if (!packAndStripDir("Content", "Content.pak")) return;
                    if (!packAndStripDir("Scripts", "Scripts.pak")) return;
                } else {
                    std::error_code ec;
                    std::filesystem::remove(stagedFolder / "EngineContent.pak", ec);
                    std::filesystem::remove(stagedFolder / "Content.pak", ec);
                    std::filesystem::remove(stagedFolder / "Scripts.pak", ec);
                }

                // 5. If packaging mode, deliver staged output to final destination (syncing Content & EngineContent)
                if (isPackaging && !finalDeliveryFolder.empty()) {
                    setStatus("Delivering Package...", finalDeliveryFolder);
                    std::filesystem::path deliveryPath(finalDeliveryFolder);
                    std::filesystem::create_directories(deliveryPath);
                    cleanStaleConfigArtifacts(deliveryPath);

                    auto syncPrunedSubdir = [&](const std::string& subName) {
                        std::filesystem::path dstSub = deliveryPath / subName;
                        std::filesystem::path srcSub = stagedFolder / subName;
                        if (!std::filesystem::exists(dstSub)) return;
                        std::error_code ec;
                        if (!std::filesystem::exists(srcSub, ec)) {
                            std::filesystem::remove_all(dstSub, ec);
                            return;
                        }
                        std::vector<std::filesystem::path> staleFiles;
                        std::vector<std::filesystem::path> dirs;
                        for (const auto& entry : std::filesystem::recursive_directory_iterator(dstSub, ec)) {
                            if (ec) break;
                            if (entry.is_regular_file(ec)) {
                                auto rel = std::filesystem::relative(entry.path(), dstSub, ec);
                                if (!ec && !std::filesystem::exists(srcSub / rel, ec)) {
                                    staleFiles.push_back(entry.path());
                                }
                            } else if (entry.is_directory(ec)) {
                                dirs.push_back(entry.path());
                            }
                        }
                        for (const auto& f : staleFiles) std::filesystem::remove(f, ec);
                        std::sort(dirs.begin(), dirs.end(), [](const auto& a, const auto& b) {
                            return a.generic_string().size() > b.generic_string().size();
                        });
                        for (const auto& d : dirs) {
                            if (std::filesystem::is_empty(d, ec) && !ec) std::filesystem::remove(d, ec);
                        }
                    };
                    syncPrunedSubdir("EngineContent");
                    syncPrunedSubdir("Content");
                    syncPrunedSubdir("Scripts");

                    if (!useRelease) {
                        std::error_code ec;
                        std::filesystem::remove(deliveryPath / "EngineContent.pak", ec);
                        std::filesystem::remove(deliveryPath / "Content.pak", ec);
                        std::filesystem::remove(deliveryPath / "Scripts.pak", ec);
                    }

                    for (const auto& entry : std::filesystem::recursive_directory_iterator(stagedFolder)) {
                        if (checkCancelled()) return;
                        if (entry.is_regular_file()) {
                            auto rel = std::filesystem::relative(entry.path(), stagedFolder);
                            auto target = deliveryPath / rel;
                            std::filesystem::create_directories(target.parent_path());
                            std::filesystem::copy_file(entry.path(), target, std::filesystem::copy_options::overwrite_existing);
                        }
                    }
                }

                task->Progress.store(1.0f);
                setStatus(isPackaging ? "Packaging Complete!" : "Staging Complete!", isPackaging ? finalDeliveryFolder : stagedFolder.string());
                task->Succeeded = true;
                task->Finished = true;
                task->IsActive = false;

            } catch (const std::exception& ex) {
                std::lock_guard<std::mutex> lock(task->Mutex);
                task->ErrorMessage = ex.what();
                task->Finished = true;
                task->IsActive = false;
            }
        });
    }

} // namespace Engivix

#ifndef ENG_EXCLUDE_ENTRY_POINT
Engivix::Application* Engivix::CreateApplication(CommandLineArgs args)
{
    return new Engivix::EditorApp(args);
}
#endif
