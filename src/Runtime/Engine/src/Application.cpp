#include "Engivix/Application.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include "EngivixUI/Runtime/Input/CursorManager.h"
#include "Engivix/Scene/SceneSerializer.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Events.h"
#include "Engivix/Scene/SceneEvents.h"
#include <GLFW/glfw3.h> // Need GLFW for time
#include "Engivix/Input.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include <glm/gtc/matrix_transform.hpp>
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/CollaborativeSyncManager.h"
#include "Engivix/Core/GameplayHotReload.h"
#include "Engivix/Core/MessageQueue.h"
#include "Engivix/Core/Memory.h"
#include "Engivix/Core/Profiler.h"
#include <chrono>

#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/UI/UIEngine.h"
#include "Engivix/Core/CrashHandler.h"
#include "Engivix/Scene/PrefabSerializer.h"
#include "Engivix/Reflect/EngivixReflection.generated.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"

#ifdef CreateService
#undef CreateService
#endif

namespace Engivix {

    static Application::BootProgressFn s_BootProgressCallback = nullptr;

    void Application::SetBootProgressCallback(BootProgressFn fn) {
        s_BootProgressCallback = fn;
        Engivix::UI::IconLibrary::setProgressCallback(fn);
    }

    void Application::ReportBootProgress(float progress, const std::string& status) {
        if (s_BootProgressCallback) {
            s_BootProgressCallback(progress, status);
        }
    }

    Application* Application::s_Instance = nullptr;

    Application& Application::Get() {
        return *s_Instance;
    }

    Application::Application(EngineMode mode, CommandLineArgs args, bool isEditor)
        : m_Mode(mode), m_CommandLineArgs(args), m_IsEditor(isEditor)
    {
        ReportBootProgress(0.06f, "Initializing Logging, CrashHandler & TaskScheduler...");

        // Register all standalone services with explicit init/shutdown order
        m_ServiceRegistry.Add("Log",            Log::Init,              Log::Shutdown);
        m_ServiceRegistry.Add("CrashHandler",   CrashHandler::Init,    CrashHandler::Shutdown);
        m_ServiceRegistry.Add("FrameAlloc",     [] { FrameAlloc::Init(64 * 1024 * 1024); },
                                                FrameAlloc::Shutdown);
        m_ServiceRegistry.Add("ScriptEngine",   ScriptEngine::Init,    ScriptEngine::Shutdown);
        m_ServiceRegistry.Add("Physics",        PhysicsWorld::Init,    PhysicsWorld::Shutdown);

        // Init all in registration order
        m_ServiceRegistry.InitAll();

        s_Instance = this;
        Engivix::RegisterAllReflectedTypes();

        // Create Application-owned subsystems via ServiceRegistry
        auto eventBus = m_ServiceRegistry.CreateService<EventBus>();
        auto taskScheduler = m_ServiceRegistry.CreateService<TaskScheduler>();
        taskScheduler->Initialize();
        FrameAlloc::SetPreNewFrameCallback([]() {
            if (Service<TaskScheduler>::IsRegistered()) {
                TaskScheduler::Get().WaitForFrameTasks();
            }
        });

        auto commandHistory = m_ServiceRegistry.CreateService<CommandHistory>();
        commandHistory->SetHistoryChangedCallback([eventBus]() {
            if (eventBus) {
                eventBus->Publish(CommandHistoryChangedEvent{});
            }
        });

        if (IsEditor()) {
            auto collaborativeSyncManager = m_ServiceRegistry.CreateService<CollaborativeSyncManager>();
            collaborativeSyncManager->Initialize();
        }

        auto windowManager = m_ServiceRegistry.CreateService<WindowManager>();
        WindowProps winProps;
        if (IsEditor()) {
            winProps.Visible = false;
        }
        windowManager->Init(winProps);

        // Initialize NVRHIDeviceManager immediately with native window handle before UI initialization
        NVRHIBackend selectedRHI = NVRHIBackend::D3D12;
        bool enableRHIValidation = false;
        bool disableVSync = false;
        for (int i = 1; i < m_CommandLineArgs.Count; ++i) {
            std::string_view arg = m_CommandLineArgs[i];
            if (arg == "--dx12" || arg == "--d3d12" || arg == "-dx12") {
                selectedRHI = NVRHIBackend::D3D12;
            } else if (arg == "--vulkan" || arg == "--vk" || arg == "-vulkan") {
                selectedRHI = NVRHIBackend::Vulkan;
            } else if (arg == "--dx11" || arg == "--d3d11" || arg == "-dx11") {
                selectedRHI = NVRHIBackend::D3D11;
            } else if (arg == "--opengl" || arg == "--gl" || arg == "-opengl") {
                selectedRHI = NVRHIBackend::None;
            } else if (arg == "--rhi-validation" || arg == "-rhi-validation") {
                enableRHIValidation = true;
            } else if (arg == "--novsync" || arg == "-novsync") {
                disableVSync = true;
            } else if (arg == "--vsync" || arg == "-vsync") {
                disableVSync = false;
            }
        }

        if (selectedRHI != NVRHIBackend::None) {
            auto& devMgr = NVRHIDeviceManager::Get();
            if (!devMgr.IsInitialized()) {
                NVRHIDeviceConfig config;
                config.backend = selectedRHI;
                config.vsync = !disableVSync;
                config.width = windowManager->GetWidth() > 0 ? windowManager->GetWidth() : 1280;
                config.height = windowManager->GetHeight() > 0 ? windowManager->GetHeight() : 720;
                config.windowHandle = windowManager->GetNativeHandle();
                if (!config.windowHandle) {
                    config.windowHandle = windowManager->GetNativeWindow();
                }
                config.enableValidation = enableRHIValidation;
                config.enableDebugRuntime = enableRHIValidation;
                if (enableRHIValidation) {
                    ENG_CORE_INFO("[Application] RHI validation and debug runtime enabled (--rhi-validation).");
                }
                if (!devMgr.Init(config)) {
                    ENG_CORE_WARN("[Application] Requested RHI backend ({}) failed to initialize. Attempting Auto fallback...", (int)selectedRHI);
                    config.backend = NVRHIBackend::Auto;
                    if (!devMgr.Init(config)) {
                        ENG_CORE_WARN("[Application] All NVRHI backends failed to initialize.");
                    }
                }
                ReportBootProgress(0.10f, "Direct3D 12 Device & SwapChain Created...");
            }
        }
        auto inputManager = m_ServiceRegistry.CreateService<InputManager>(windowManager->GetWindow());
        inputManager->SetInputBlockedCallback([this]() {
            // 1. Check if Slate UI has a focused widget that consumes text input (SEditableText, SSpinBox, Search bars, etc.)
            if (auto* router = Engivix::UI::FInputRouter::get()) {
                if (router->isConsumingTextInput()) {
                    return true;
                }
            } else if (m_UIBackend) {
                if (auto* router = m_UIBackend->getInputRouter()) {
                    if (router->isConsumingTextInput()) {
                        return true;
                    }
                }
            }

            // 2. Check if a modal dialog is active
            if (Engivix::UI::PopupManager::get().hasModalPopup()) {
                return true;
            }

            // 3. Check if scene stack blocks input
            if (Service<SceneManager>::IsRegistered()) {
                return Service<SceneManager>::Get().IsInputBlockedForCurrentlyTickingScene();
            }
            return false;
        });

        auto renderPipeline = m_ServiceRegistry.CreateService<RenderPipeline>();
        renderPipeline->Init();
        ReportBootProgress(0.14f, "Initializing Direct3D 12 Render Pipeline...");

        FramebufferSpecification fbSpec;
        fbSpec.Width = 1280; fbSpec.Height = 720;
        fbSpec.Attachments = { FramebufferTextureFormat::RGBA16F, FramebufferTextureFormat::RED_INTEGER, FramebufferTextureFormat::Depth };
        m_MainFramebuffer = std::make_shared<Framebuffer>(fbSpec);
        
        auto sceneManager = m_ServiceRegistry.CreateService<SceneManager>();

        Input::Init();

        windowManager->SetEventCallback([this, eventBus](Event& e) {
            eventBus->Dispatch(e);
        });

        sceneManager->SetOnEntityCreatedCallback([eventBus](Entity entity) {
            eventBus->GetDispatcher().enqueue(EntityCreatedEvent{ (entt::entity)entity, entity.GetScene() });
        });
        sceneManager->SetOnEntityDestroyedCallback([eventBus](Entity entity) {
            eventBus->GetDispatcher().enqueue(EntityDestroyedEvent{ (entt::entity)entity, entity.GetScene() });
        });
        
        auto& dispatcher = eventBus->GetDispatcher();
        dispatcher.sink<WindowCloseEvent>().connect<&Application::OnWindowClose>(this);
        dispatcher.sink<WindowDropEvent>().connect<&Application::OnWindowDrop>(this);
        dispatcher.sink<MouseMovedEvent>().connect<&Application::OnMouseMoved>(this);
        dispatcher.sink<MouseButtonPressedEvent>().connect<&Application::OnMouseButtonPressed>(this);
        dispatcher.sink<MouseButtonReleasedEvent>().connect<&Application::OnMouseButtonReleased>(this);
        dispatcher.sink<MouseScrolledEvent>().connect<&Application::OnMouseScrolled>(this);
        dispatcher.sink<KeyPressedEvent>().connect<&Application::OnKeyPressed>(this);
        dispatcher.sink<KeyReleasedEvent>().connect<&Application::OnKeyReleased>(this);
        dispatcher.sink<KeyTypedEvent>().connect<&Application::OnKeyTyped>(this);

        ReportBootProgress(0.18f, "Initializing Slate UI Framework & MSDF Fonts...");
        m_UIBackend = std::make_unique<Engivix::UI::UIBackend>();
        m_UIBackend->setWindowManager(windowManager.get());
        m_UIBackend->init();

        windowManager->GetWindow().SetDPIScaleCallback([this](float scale) {
            if (m_UIBackend) {
                m_UIBackend->updateDPIScaleFactor(scale);
            }
        });

        // Initialize UI with initial display DPI scale factor (handles 2K/4K high-DPI screens at launch)
        float initialDpi = windowManager->GetWindow().GetDPIScaleFactor();
        if (initialDpi > 0.0f && std::abs(initialDpi - 1.0f) > 0.001f) {
            m_UIBackend->updateDPIScaleFactor(initialDpi);
        }

        // Instantiate the event pool safely before the update loop to avoid iterator invalidation
        // if this event is triggered/enqueued for the first time during a dispatcher update.
        (void)eventBus->GetDispatcher().sink<Engivix::UISelectionChangedEvent>();
        (void)eventBus->GetDispatcher().sink<Engivix::UIWidgetEvent>();
        (void)eventBus->GetDispatcher().sink<Engivix::UIValueChangedEvent>();
        (void)eventBus->GetDispatcher().sink<Engivix::SceneLoadedEvent>();
        (void)eventBus->GetDispatcher().sink<Engivix::EntityCreatedEvent>();
        (void)eventBus->GetDispatcher().sink<Engivix::EntityDestroyedEvent>();


    }


    Application::~Application()
    {
        if (s_Instance == this) {
            s_Instance = nullptr;
        }
        AssetManager::Shutdown();
        GameplayHotReload::Shutdown();
        // Clear all scenes and stack before shutting down rendering pipeline or window manager (OpenGL context)
        if (Service<SceneManager>::IsRegistered()) {
            auto& sceneManager = Service<SceneManager>::Get();
            if (sceneManager.IsPlaying()) {
                sceneManager.OnSceneStop();
            }
            sceneManager.SetActiveScene(nullptr);
            sceneManager.ClearSceneStack();
        }



        if (Service<EventBus>::IsRegistered()) {
            auto& dispatcher = Service<EventBus>::Get().GetDispatcher();
            dispatcher.sink<WindowCloseEvent>().disconnect(this);
            dispatcher.sink<WindowDropEvent>().disconnect(this);
            dispatcher.sink<MouseMovedEvent>().disconnect(this);
            dispatcher.sink<MouseButtonPressedEvent>().disconnect(this);
            dispatcher.sink<MouseButtonReleasedEvent>().disconnect(this);
            dispatcher.sink<MouseScrolledEvent>().disconnect(this);
            dispatcher.sink<KeyPressedEvent>().disconnect(this);
            dispatcher.sink<KeyReleasedEvent>().disconnect(this);
            dispatcher.sink<KeyTypedEvent>().disconnect(this);
        }

        m_MainFramebuffer.reset();
        m_UIBackend.reset();

        if (Service<RenderPipeline>::IsRegistered()) {
            Service<RenderPipeline>::Get().Shutdown();
        }
        if (Service<WindowManager>::IsRegistered()) {
            Service<WindowManager>::Get().Shutdown();
        }

        // Shutdown all registered services and clear static pointers
        m_ServiceRegistry.ShutdownAll();
    }

    void Application::DrawQuad(float x, float y, float w, float h, float r, float g, float b, float a)
    {
        Renderer::DrawQuad(x, y, w, h, r, g, b, a);
    }

    void Application::Close()
    {
        if (Service<SceneManager>::IsRegistered()) {
            auto& sceneManager = Service<SceneManager>::Get();
            if (sceneManager.IsPlaying()) {
                sceneManager.OnSceneStop();
            }
            sceneManager.ClearSceneStack();
        }
        m_Running = false;
    }

    void Application::OnWindowClose(const WindowCloseEvent& e)
    {
        if (e.Window == &GetWindow())
        {
            Close();
        }
    }

    void Application::OnWindowDrop(const WindowDropEvent& e)
    {
        if (m_UIBackend) {
            auto* router = m_UIBackend->getInputRouter();
            auto root = m_UIBackend->getRootWidget();
            if (router && root) {
                glm::vec2 mousePos = GetInput().GetCurrentScaledMousePosition();
                router->handleFileDrop(mousePos, e.Paths, root);
            }
        }
    }

    void Application::OnMouseMoved(const MouseMovedEvent& e) {
        GetInput().GetState().SetMousePosition(e.X, e.Y);
    }

    void Application::OnMouseButtonPressed(const MouseButtonPressedEvent& e)
    {
        GetInput().GetState().SetMouseButtonState(e.Button, true);
    }

    void Application::OnMouseButtonReleased(const MouseButtonReleasedEvent& e)
    {
        GetInput().GetState().SetMouseButtonState(e.Button, false);
    }

    void Application::OnMouseScrolled(const MouseScrolledEvent& e)
    {
        GetInput().GetState().SetScrollDelta(e.YOffset);
    }

    void Application::OnKeyPressed(const KeyPressedEvent& e)
    {
        GetInput().GetState().SetKeyState(e.Code, true);

        if (e.Handled) return;

        bool alt = HasMod(e.Mods, InputMod::Alt);

        if (alt && e.Code == KeyCode::F4) {
            Close();
            return;
        }

        if (GetInput().GetShortcuts().HandleShortcut(e.Code, e.Mods)) {
            return;
        }
    }

    void Application::OnKeyReleased(const KeyReleasedEvent& e)
    {
        GetInput().GetState().SetKeyState(e.Code, false);

        if (e.Handled) return;
    }

    void Application::OnKeyTyped(const KeyTypedEvent& e)
    {
        if (e.Handled) return;
    }

    void Application::Run()
    {
        auto lastTime = std::chrono::high_resolution_clock::now();

        while (m_Running)
        {
            ENG_PROFILE_FRAME("MainThread");

            auto currentTime = std::chrono::high_resolution_clock::now();
            float deltaTime = std::chrono::duration<float, std::chrono::seconds::period>(currentTime - lastTime).count();
            lastTime = currentTime;

            // Clamp delta time to [0, 0.25s] to prevent physics "explosions" or "spiral of death"
            if (!std::isfinite(deltaTime) || deltaTime < 0.0f) deltaTime = 0.0f;
            if (deltaTime > 0.25f) deltaTime = 0.25f;

            // ── Phase 1: PreTick ──
            {
                ENG_PROFILE_SCOPE("Phase1_PreTick");
                if (Service<TaskScheduler>::IsRegistered()) {
                    TaskScheduler::Get().WaitForFrameTasks();
                }
                FrameAlloc::NewFrame();

                GetInput().BeginFrame();

                GetWindowManager().ProcessAllEvents();
                GameplayHotReload::Update();
                GetEventBus().Update();
                MessageQueue::Get().Flush();
                Input::Update();
                GetInput().PollGamepads();

                AssetManager::OnUpdate(deltaTime);
            }

            // ── Phase 2: Tick ──
            const auto gameStart = std::chrono::steady_clock::now();
            {
                ENG_PROFILE_SCOPE("Phase2_Tick");
                if (NVRHIDeviceManager::Get().IsInitialized()) {
                    uint32_t winWidth = GetWindowManager().GetWidth();
                    uint32_t winHeight = GetWindowManager().GetHeight();
                    if (winWidth > 0 && winHeight > 0) {
                        if (NVRHIDeviceManager::Get().GetWidth() != winWidth || NVRHIDeviceManager::Get().GetHeight() != winHeight) {
                            NVRHIDeviceManager::Get().Resize(winWidth, winHeight);
                        }
                    }
                    NVRHIDeviceManager::Get().BeginFrame();
                }
                OnUpdate(deltaTime);
            }
            const auto renderUIStart = std::chrono::steady_clock::now();

            // ── Phase 3: PostTick & PreRender ──
            {
                ENG_PROFILE_SCOPE("Phase3_PostTick");
                // 1. Dispatch pending main-thread tasks (FileWatcher callbacks, async IO, background thumbnail completion)
                TaskScheduler::Get().DispatchMainThread();

                // 2. Tick UIBackend: updates UI animations, layout resolution pass (LayoutManager), and widget states with latest callback data
                if (m_UIBackend) {
                    m_UIBackend->tick(deltaTime);
                }

                // 3. Secondary dispatch for any main-thread tasks enqueued during UI layout
                TaskScheduler::Get().DispatchMainThread();

                GetRenderPipeline().BeginFrame();
            }

            // ── Phase 4: RenderUI & Scene Render ──
            {
                ENG_PROFILE_SCOPE("Phase4_Render");

                if (!IsEditor() && m_MainFramebuffer) {
                    uint32_t winWidth = GetWindowManager().GetWidth();
                    uint32_t winHeight = GetWindowManager().GetHeight();
                    if (winWidth > 0 && winHeight > 0) {
                        const auto& spec = m_MainFramebuffer->GetSpecification();
                        if (spec.Width != winWidth || spec.Height != winHeight) {
                            m_MainFramebuffer->Resize(winWidth, winHeight);
                            if (auto scene = GetSceneManager().GetActiveScene()) {
                                scene->OnViewportResize(winWidth, winHeight);
                            }
                        }
                    }
                }

                if (GetSceneManager().GetState() == SceneState::Play || !GetSceneManager().GetActiveScene()) {
                    GetRenderPipeline().RenderFrame(GetSceneManager().GetActiveScene(), m_UIBackend.get(), deltaTime, m_MainFramebuffer);
                }

                GetRenderPipeline().RenderUI(m_UIBackend.get(), deltaTime, {(float)GetWindowManager().GetWidth(), (float)GetWindowManager().GetHeight()});
            }

            // ── Phase 5: PostRender ──
            const auto presentStart = std::chrono::steady_clock::now();
            {
                ENG_PROFILE_SCOPE("Phase5_PostRender");
                GetRenderPipeline().EndFrame();
                if (NVRHIDeviceManager::Get().IsInitialized()) {
                    NVRHIDeviceManager::Get().Present();
                } else {
                    GetWindowManager().OnUpdate();
                }

                // Reveal main window smoothly once the first frame with valid UI is fully rendered and presented
                if (!GetWindowManager().GetWindow().IsVisible()) {
                    static int s_RenderedFrames = 0;
                    if (++s_RenderedFrames >= 2) {
                        GetWindowManager().GetWindow().SetVisible(true);
                    }
                }
            }
            const auto presentEnd = std::chrono::steady_clock::now();
            {
                FrameStats fs{};
                fs.GameMs = std::chrono::duration<float, std::milli>(renderUIStart - gameStart).count();
                fs.RenderUIMs = std::chrono::duration<float, std::milli>(presentStart - renderUIStart).count();
                fs.PresentMs = std::chrono::duration<float, std::milli>(presentEnd - presentStart).count();
                fs.FrameMs = std::max(0.01f, deltaTime * 1000.0f);
                fs.FPS = 1000.0f / fs.FrameMs;
                fs.GPUMs = GPUProfiler::Get().GetTotalGPUTimeMs();
                GPUProfiler::Get().SetFrameStats(fs);
            }

            if (m_UIBackend) {
                auto requestedCursor = Engivix::UI::CursorManager::get().getRequestedCursor();
                if (requestedCursor != m_LastCursorType) {
                    GetWindowManager().GetWindow().SetCursor(static_cast<int>(requestedCursor));
                    m_LastCursorType = requestedCursor;
                }
            }

            std::vector<std::function<void()>> postFrameTasks;
            {
                std::lock_guard<std::mutex> lock(m_PostFrameMutex);
                postFrameTasks.swap(m_PostFrameTasks);
            }
            for (auto& task : postFrameTasks) {
                if (task) task();
            }
        }
    }


    void Application::LoadScene(const std::string& path)
    {
        if (GetSceneManager().GetActiveLevelPath() == path) {
            ENG_CORE_INFO("Level '{}' is already open.", path);
            return;
        }

        if (GetSceneManager().LoadScene(path)) {
            auto fb = m_MainFramebuffer;
            if (fb) {
                auto scene = GetSceneManager().GetActiveScene();
                if (scene) scene->OnViewportResize(fb->GetSpecification().Width, fb->GetSpecification().Height);
            }

            GetEventBus().Enqueue(SceneLoadedEvent{ GetSceneManager().GetActiveScene(), path });
        }
    }

    void Application::NewScene(const NewSceneOptions& options)
    {
        NewSceneOptions actualOptions = options;
        if (!actualOptions.Is2D.has_value()) {
            actualOptions.Is2D = (m_Mode == EngineMode::Mode2D);
        }

        bool is2D = actualOptions.Is2D.value();
        ENG_CORE_INFO("Creating New Scene: {} ({})", actualOptions.Name, (is2D ? "2D" : "3D"));

        GetSceneManager().NewScene(actualOptions);
        
        m_Mode = is2D ? EngineMode::Mode2D : EngineMode::Mode3D;

        GetEventBus().Enqueue(SceneLoadedEvent{ GetSceneManager().GetActiveScene(), GetSceneManager().GetActiveLevelPath() });
    }
}
