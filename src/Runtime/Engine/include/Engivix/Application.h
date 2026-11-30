#pragma once
#include "Engivix/Core.h"
#include "Engivix/Window.h"
#include "Engivix/Events.h"
#include <memory>
#include <string>
#include <functional>
#include <entt/entt.hpp>
#include <optional>
#include <mutex>

// Subsystems
#include "Engivix/Core/Service.h"
#include "Engivix/Core/EventBus.h"
#include "Engivix/Core/WindowManager.h"
#include "Engivix/Core/InputManager.h" // owns InputState + ShortcutManager
#include "Engivix/Core/SceneManager.h"

#include "Engivix/Core/RenderPipeline.h"

namespace Engivix::UI {
    class UIBackend;
    enum class ECursorType;
}

namespace Engivix {

    enum class EngineMode {
        Mode2D,
        Mode3D
    };

    struct CommandLineArgs
    {
        int Count = 0;
        char** Args = nullptr;

        const char* operator[](int index) const
        {
            return Args[index];
        }
    };

    class ENGIVIX_API Application
    {
    public:
        Application(EngineMode mode = EngineMode::Mode3D, CommandLineArgs args = CommandLineArgs(), bool isEditor = false);
        virtual ~Application();

        void Run();
        void Close();
        virtual void OnUpdate(float deltaTime) {} // Client override

        void DrawQuad(float x, float y, float w, float h, float r, float g, float b, float a = 1.0f);

        using BootProgressFn = std::function<void(float progress, const std::string& status)>;
        static void SetBootProgressCallback(BootProgressFn fn);
        static void ReportBootProgress(float progress, const std::string& status);

        // --- Subsystem Accessors ---
        EngineMode GetEngineMode() const { return m_Mode; }
        
        static Application& Get();
        static bool HasInstance() { return s_Instance != nullptr; }
        
        WindowManager& GetWindowManager() const { return Service<WindowManager>::Get(); }
        EventBus& GetEventBus() const { return Service<EventBus>::Get(); }
        InputManager& GetInput() const { return Service<InputManager>::Get(); }
        SceneManager& GetSceneManager() const { return Service<SceneManager>::Get(); }
        RenderPipeline& GetRenderPipeline() const { return Service<RenderPipeline>::Get(); }

        // --- Backward Compatibility Wrappers ---
        IPlatformWindow& GetWindow() { return Service<WindowManager>::Get().GetWindow(); }
        entt::dispatcher& GetEventDispatcher() { return Service<EventBus>::Get().GetDispatcher(); }
        std::shared_ptr<Scene> GetActiveScene() { return Service<SceneManager>::Get().GetActiveScene(); }
        SceneState GetSceneState() const { return Service<SceneManager>::Get().GetState(); }
        std::shared_ptr<class Framebuffer> GetMainFramebuffer() { return m_MainFramebuffer; }
        virtual bool IsEditor() const { return m_IsEditor; }

        void OnScenePlay() { Service<SceneManager>::Get().OnScenePlay(); }
        void OnSceneStop() { Service<SceneManager>::Get().OnSceneStop(); }
        
        void SetSceneDirty(bool dirty) { Service<SceneManager>::Get().SetDirty(dirty); }
        bool IsSceneDirty() const { return Service<SceneManager>::Get().IsDirty(); }
        
        virtual void LoadScene(const std::string& path);
        virtual void NewScene(const NewSceneOptions& options = NewSceneOptions());

        void RegisterShortcut(KeyCode keyCode, InputMod mods, std::function<void()> callback) {
            GetInput().RegisterShortcut(keyCode, mods, std::move(callback));
        }
        void ClearShortcuts() { GetInput().ClearShortcuts(); }

        void SubmitPostFrameTask(std::function<void()> task) {
            std::lock_guard<std::mutex> lock(m_PostFrameMutex);
            m_PostFrameTasks.push_back(std::move(task));
        }

        // Backward-compat: delegates through InputManager
        InputState& GetInputState() { return GetInput().GetState(); }
        const InputState& GetInputState() const { return GetInput().GetState(); }

        CommandLineArgs GetCommandLineArgs() const { return m_CommandLineArgs; }

        Engivix::UI::UIBackend* GetUIBackend() const { return m_UIBackend.get(); }

    protected:
        virtual void OnWindowClose(const WindowCloseEvent& e);
        virtual void OnWindowDrop(const WindowDropEvent& e);
        virtual void OnMouseMoved(const MouseMovedEvent& e);
        virtual void OnMouseButtonPressed(const MouseButtonPressedEvent& e);
        virtual void OnMouseButtonReleased(const MouseButtonReleasedEvent& e);
        virtual void OnMouseScrolled(const MouseScrolledEvent& e);
        virtual void OnKeyPressed(const KeyPressedEvent& e);
        virtual void OnKeyReleased(const KeyReleasedEvent& e);
        virtual void OnKeyTyped(const KeyTypedEvent& e);

        // ServiceRegistry (destroyed last — runs standalone service shutdowns)
        ServiceRegistry m_ServiceRegistry;

        // Subsystems are allocated and owned by m_ServiceRegistry for decoupled lifecycle management.

        bool m_Running = true;
        bool m_IsEditor = false;
        EngineMode m_Mode;
        CommandLineArgs m_CommandLineArgs;
        std::unique_ptr<Engivix::UI::UIBackend> m_UIBackend;
        Engivix::UI::ECursorType m_LastCursorType = static_cast<Engivix::UI::ECursorType>(-1);
        std::shared_ptr<class Framebuffer> m_MainFramebuffer;

        std::vector<std::function<void()>> m_PostFrameTasks;
        std::mutex m_PostFrameMutex;

        static Application* s_Instance;
    };

    // To be defined in CLIENT
    Application* CreateApplication(CommandLineArgs args);
}