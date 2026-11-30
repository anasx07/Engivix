#pragma once
#include "Engivix/Window.h"
#include <GLFW/glfw3.h>

namespace Engivix {

    class WindowsWindow : public IPlatformWindow
    {
    public:
        WindowsWindow(const WindowProps& props);
        virtual ~WindowsWindow();

        void ProcessEvents() override;
        void OnUpdate() override;

        inline unsigned int GetWidth() const override { return m_Data.Width; }
        inline unsigned int GetHeight() const override { return m_Data.Height; }

        void SetTitle(const std::string& title) override;

        void SetVSync(bool enabled) override;
        bool IsVSync() const override;

        void Close() override;
        bool IsClosed() const override;

        void SetVisible(bool visible) override;
        bool IsVisible() const override;

        virtual void SetCursor(int cursorType) override;
        virtual glm::vec2 GetCursorPosition() const override;
        virtual void SetCursorPosition(const glm::vec2& pos) override;
        virtual glm::vec2 GetScaledMousePosition(float rawX, float rawY) const override;
        virtual glm::vec2 GetCurrentScaledMousePosition() const override;

        inline void* GetNativeWindow() const override { return m_Window; }
        inline void* GetNativeHandle() const override { return m_HWND; }
        void MakeContextCurrent() override;
        inline void SetEventCallback(const EventCallbackFn& callback) override { m_Data.EventCallback = callback; }

        float GetDPIScaleFactor() const override;
        void OnDPIScaleChanged(float scale) override;

    private:
        virtual void Init(const WindowProps& props);
        virtual void Shutdown();

    private:
        GLFWwindow* m_Window;
        void* m_HWND = nullptr;
        void* m_SystemCursor = nullptr;

        struct WindowData
        {
            std::string Title;
            unsigned int Width, Height;
            bool VSync;
            EventCallbackFn EventCallback;
            IPlatformWindow* Window = nullptr;
        };

        WindowData m_Data;
    };
}
