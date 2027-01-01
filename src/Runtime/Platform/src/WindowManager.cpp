#include "Engivix/Core/WindowManager.h"

namespace Engivix {

    WindowManager::WindowManager() {}
    WindowManager::~WindowManager() { Shutdown(); }

    void WindowManager::Init(const WindowProps& props) {
        m_Window = IPlatformWindow::Create(props);
    }

    void WindowManager::Shutdown() {
        auto subWindows = std::move(m_SubWindows);
        m_SubWindows.clear();
        for (auto& sub : subWindows) {
            if (sub && !sub->IsClosed()) {
                sub->Close();
            }
        }
        subWindows.clear();

        if (m_Window) {
            m_Window.reset();
        }
    }

    void WindowManager::OnUpdate() {
        if (m_Window) {
            m_Window->OnUpdate();
        }
        auto subWindows = m_SubWindows;
        for (auto& sub : subWindows) {
            if (sub && !sub->IsClosed()) {
                sub->OnUpdate();
            }
        }
    }

    void WindowManager::ProcessAllEvents() {
        if (m_Window) {
            m_Window->ProcessEvents();
        }
        std::erase_if(m_SubWindows, [](const std::shared_ptr<IPlatformWindow>& w) {
            return !w || w->IsClosed();
        });
        auto subWindows = m_SubWindows;
        for (auto& sub : subWindows) {
            if (sub && !sub->IsClosed()) {
                sub->ProcessEvents();
            }
        }
    }

    std::shared_ptr<IPlatformWindow> WindowManager::CreateSubWindow(const WindowProps& props) {
        std::shared_ptr<IPlatformWindow> sub = IPlatformWindow::Create(props);
        if (sub && m_EventCallback) {
            sub->SetEventCallback(m_EventCallback);
        }
        m_SubWindows.push_back(sub);
        if (m_Window) {
            m_Window->MakeContextCurrent();
        }
        return sub;
    }

    void WindowManager::RegisterSubWindow(std::shared_ptr<IPlatformWindow> window) {
        if (window) {
            if (m_EventCallback) {
                window->SetEventCallback(m_EventCallback);
            }
            m_SubWindows.push_back(std::move(window));
        }
    }

    void WindowManager::UnregisterSubWindow(IPlatformWindow* window) {
        std::erase_if(m_SubWindows, [window](const std::shared_ptr<IPlatformWindow>& w) {
            return w.get() == window;
        });
    }

}