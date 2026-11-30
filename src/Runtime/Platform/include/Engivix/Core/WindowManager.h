#pragma once
#include "Engivix/Core.h"
#include "Engivix/Window.h"
#include <memory>
#include <vector>
#include <algorithm>

namespace Engivix {

    class ENG_PLATFORM_API WindowManager {
    public:
        WindowManager();
        ~WindowManager();

        void Init(const WindowProps& props = WindowProps());
        void SetMainWindow(std::unique_ptr<IPlatformWindow> window) {
            m_Window = std::move(window);
            if (m_Window && m_EventCallback) {
                m_Window->SetEventCallback(m_EventCallback);
            }
        }
        void Shutdown();

        void OnUpdate();
        bool IsClosed() const { return m_Window ? m_Window->IsClosed() : true; }
        
        IPlatformWindow& GetWindow() { return *m_Window; }
        void* GetNativeWindow() const { return m_Window ? m_Window->GetNativeWindow() : nullptr; }
        void* GetNativeHandle() const { return m_Window ? m_Window->GetNativeHandle() : nullptr; }
        
        unsigned int GetWidth() const { return m_Window ? m_Window->GetWidth() : 0; }
        unsigned int GetHeight() const { return m_Window ? m_Window->GetHeight() : 0; }

        void SetTitle(const std::string& title) {
            if (m_Window) m_Window->SetTitle(title);
        }

        void SetEventCallback(const IPlatformWindow::EventCallbackFn& callback) {
            m_EventCallback = callback;
            if (m_Window) {
                m_Window->SetEventCallback(callback);
            }
            for (auto& sub : m_SubWindows) {
                if (sub) sub->SetEventCallback(callback);
            }
        }

        // Sub-window registry (for UI docking, popups, etc.)
        std::shared_ptr<IPlatformWindow> CreateSubWindow(const WindowProps& props = WindowProps());
        void RegisterSubWindow(std::shared_ptr<IPlatformWindow> window);
        void UnregisterSubWindow(IPlatformWindow* window);
        const std::vector<std::shared_ptr<IPlatformWindow>>& GetSubWindows() const { return m_SubWindows; }
        size_t GetTotalWindowCount() const { return m_Window ? 1 + m_SubWindows.size() : m_SubWindows.size(); }

        void ProcessAllEvents();

    private:
        std::unique_ptr<IPlatformWindow> m_Window;
        std::vector<std::shared_ptr<IPlatformWindow>> m_SubWindows;
        IPlatformWindow::EventCallbackFn m_EventCallback = nullptr;
    };

}