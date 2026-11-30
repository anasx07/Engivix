#pragma once
#include "Engivix/Core.h"
#include <string>
#include <memory>

#include <functional>
#include <glm/glm.hpp>
#include "Engivix/Events.h"

namespace Engivix {

    struct WindowProps
    {
        std::string Title;
        unsigned int Width;
        unsigned int Height;
        bool Visible;

        WindowProps(const std::string& title = "Engivix Engine",
                    unsigned int width = 1280,
                    unsigned int height = 720,
                    bool visible = true)
            : Title(title), Width(width), Height(height), Visible(visible) {}
    };

    enum class CursorType {
        Arrow = 0,
        IBeam = 1,
        Hand = 2,
        ResizeHorizontal = 3,
        ResizeVertical = 4,
        Crosshair = 5,
        NotAllowed = 6,
        Wait = 7,
        Help = 8,
        ResizeNWSE = 9,
        ResizeNESW = 10,
        None = 11
    };

    // Unified interface for a native Operating System window
    class ENG_PLATFORM_API IPlatformWindow
    {
    public:
        virtual ~IPlatformWindow() = default;

        virtual void ProcessEvents() = 0;
        virtual void OnUpdate() = 0; // This will handle buffer swapping

        virtual unsigned int GetWidth() const = 0;
        virtual unsigned int GetHeight() const = 0;

        virtual void SetTitle(const std::string& title) = 0;

        // Window attributes
        virtual void SetVSync(bool enabled) = 0;
        virtual bool IsVSync() const = 0;
        
        virtual void Close() = 0;
        virtual bool IsClosed() const = 0;
        
        virtual void SetVisible(bool visible) {}
        virtual bool IsVisible() const { return true; }
        
        virtual void SetCursor(int cursorType) = 0;
        virtual glm::vec2 GetCursorPosition() const { return { 0.0f, 0.0f }; }
        virtual void SetCursorPosition(const glm::vec2& pos) { (void)pos; }
        virtual glm::vec2 GetScaledMousePosition(float rawX, float rawY) const { return { rawX, rawY }; }
        virtual glm::vec2 GetCurrentScaledMousePosition() const { return GetCursorPosition(); }
        
        virtual void* GetNativeWindow() const = 0;
        virtual void* GetNativeHandle() const { return nullptr; }
        virtual void MakeContextCurrent() = 0;

        using EventCallbackFn = std::function<void(Event&)>;
        virtual void SetEventCallback(const EventCallbackFn& callback) = 0;

        using DPIScaleCallbackFn = std::function<void(float)>;
        virtual void SetDPIScaleCallback(const DPIScaleCallbackFn& callback) { m_DPIScaleCallback = callback; }
        virtual const DPIScaleCallbackFn& GetDPIScaleCallback() const { return m_DPIScaleCallback; }

        virtual float GetDPIScaleFactor() const { return 1.0f; }
        virtual void OnDPIScaleChanged(float scale) {}

        // Factory method
        static std::unique_ptr<IPlatformWindow> Create(const WindowProps& props = WindowProps());

    protected:
        DPIScaleCallbackFn m_DPIScaleCallback;
    };

    // Alias for backward compatibility if needed, but we should prefer IPlatformWindow
    using Window = IPlatformWindow;
}
