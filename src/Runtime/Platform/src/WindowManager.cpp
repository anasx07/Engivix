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
        m_SubWindows.erase(
            std::remove_if(m_SubWindows.begin(), m_SubWindows.end(),
                [](const std::shared_ptr<IPlatformWindow>& w) {
                    return !w || w->IsClosed();
                }),
            m_SubWindows.end()
        );
        auto subWindows = m_SubWindows;
        for (auto& sub : subWindows) {
            if (sub && !sub->IsClosed()) {
                sub->ProcessEvents();
            }
        }
    }

    std::shared_ptr<IPlatformWindow> WindowManager::CreateSubWindow(const WindowProps& props) {
        auto sub = std::shared_ptr<IPlatformWindow>(IPlatformWindow::Create(props).release());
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
        auto it = std::remove_if(m_SubWindows.begin(), m_SubWindows.end(),
            [window](const std::shared_ptr<IPlatformWindow>& w) { return w.get() == window; });
        m_SubWindows.erase(it, m_SubWindows.end());
    }

}