#include "WindowsWindow.h"
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>
#include "Engivix/Events.h"

#include "Engivix/Core/Log.h"
#include "Engivix/Core/KeyCodes.h"
#include <algorithm>
#include <array>
#include <string_view>
#include <vector>

#include <filesystem>
#include <stb_image.h>

namespace Engivix {

    static std::array<GLFWcursor*, 9> s_Cursors{};

    static void SetWindowIcon(GLFWwindow* window)
    {
        static constexpr std::array<std::string_view, 7> paths = {
            "assets/Textures/logo-512x512.png",
            "assets/Textures/logo-256x256.png",
            "assets/Textures/logo.png",
            "Resources/Branding/logo-512x512.png",
            "Resources/Branding/logo-256x256.png",
            "Resources/Branding/logo.png",
            "../Resources/Branding/logo-256x256.png"
        };

        std::string foundPath;
        std::error_code ec;
        for (const std::string_view path : paths)
        {
            if (std::filesystem::exists(path, ec) && !ec)
            {
                foundPath = std::string(path);
                break;
            }
            ec.clear();
        }

        if (foundPath.empty())
        {
            ENG_CORE_WARN("Could not find window icon logo image in standard search paths.");
            return;
        }

        int width = 0, height = 0, channels = 0;
        stbi_uc* pixels = stbi_load(foundPath.c_str(), &width, &height, &channels, 4); // load RGBA
        if (pixels)
        {
            GLFWimage images[1];
            images[0].width = width;
            images[0].height = height;
            images[0].pixels = pixels;
            glfwSetWindowIcon(window, 1, images);
            stbi_image_free(pixels);
            ENG_CORE_INFO("Window icon set from: {0} ({1}x{2})", foundPath, width, height);
        }
        else
        {
            ENG_CORE_ERROR("Failed to load window icon from: {0}", foundPath);
        }
    }

    static InputMod GetInputMod(int mods)
    {
        InputMod result = InputMod::None;
        if (mods & GLFW_MOD_SHIFT) result = result | InputMod::Shift;
        if (mods & GLFW_MOD_CONTROL) result = result | InputMod::Control;
        if (mods & GLFW_MOD_ALT) result = result | InputMod::Alt;
        if (mods & GLFW_MOD_SUPER) result = result | InputMod::Super;
        if (mods & GLFW_MOD_CAPS_LOCK) result = result | InputMod::CapsLock;
        if (mods & GLFW_MOD_NUM_LOCK) result = result | InputMod::NumLock;
        return result;
    }

    static void GLFWErrorCallback(int error, const char* description)
    {
        ENG_CORE_ERROR("GLFW Error ({0}): {1}", error, description);
    }

    static bool s_GLFWInitialized = false;
    static GLFWwindow* s_MainWindowHandle = nullptr;
    static int s_ActiveWindowCount = 0;

    std::unique_ptr<IPlatformWindow> IPlatformWindow::Create(const WindowProps& props)
    {
        return std::make_unique<WindowsWindow>(props);
    }

    WindowsWindow::WindowsWindow(const WindowProps& props)
    {
        Init(props);
    }

    WindowsWindow::~WindowsWindow()
    {
        Shutdown();
    }

    void WindowsWindow::Init(const WindowProps& props)
    {
        m_Data.Title = props.Title;
        m_Data.Width = props.Width;
        m_Data.Height = props.Height;
        m_Data.Window = this;

        ENG_CORE_INFO("Creating window {} ({}, {})", props.Title, props.Width, props.Height);

        if (!s_GLFWInitialized)
        {
            glfwSetErrorCallback(GLFWErrorCallback);
            if (glfwInit() != GLFW_TRUE) {
                ENG_CORE_ERROR("Could not initialize GLFW!");
                return;
            }
            s_GLFWInitialized = true;
        }

        glfwWindowHint(GLFW_VISIBLE, props.Visible ? GLFW_TRUE : GLFW_FALSE);
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        m_Window = glfwCreateWindow(static_cast<int>(props.Width), static_cast<int>(props.Height), m_Data.Title.c_str(), nullptr, s_MainWindowHandle);
        if (!m_Window) {
            ENG_CORE_ERROR("Failed to create GLFW window!");
        } else {
            ++s_ActiveWindowCount;
            m_HWND = glfwGetWin32Window(m_Window);
            ENG_CORE_INFO("GLFW window created successfully: {} (HWND: {})", (void*)m_Window, (void*)m_HWND);
            if (!s_MainWindowHandle) {
                s_MainWindowHandle = m_Window;
            }
            SetWindowIcon(m_Window);
        }
        
        if (m_Window) {
            glfwSetWindowUserPointer(m_Window, &m_Data);
            SetVSync(true);

            // Set initial viewport to match window size
            int fbWidth = 0, fbHeight = 0;
            glfwGetFramebufferSize(m_Window, &fbWidth, &fbHeight);
            m_Data.Width = fbWidth;
            m_Data.Height = fbHeight;

            // Track framebuffer resize (handles window resize, fullscreen, DPI changes)
            glfwSetFramebufferSizeCallback(m_Window, [](GLFWwindow* window, int width, int height)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data) return;
                const uint32_t safeW = static_cast<uint32_t>(width > 0 ? width : 0);
                const uint32_t safeH = static_cast<uint32_t>(height > 0 ? height : 0);
                data->Width = safeW;
                data->Height = safeH;

                if (data->EventCallback) {
                    Engivix::WindowResizeEvent event{ safeW, safeH };
                    event.Timestamp = glfwGetTime();
                    event.Window = data->Window;
                    data->EventCallback(event);
                }
            });

            // Track content scale changes (DPI changes)
            glfwSetWindowContentScaleCallback(m_Window, [](GLFWwindow* window, float xscale, float /*yscale*/)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->Window) return;
                data->Window->OnDPIScaleChanged(xscale);
            });

            // Setup GLFW callbacks
            glfwSetWindowCloseCallback(m_Window, [](GLFWwindow* window)
            {
                // Prevent immediate close so application / editor can prompt to save unsaved content
                glfwSetWindowShouldClose(window, GLFW_FALSE);

                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data) return;
                Engivix::WindowCloseEvent event;
                event.Timestamp = glfwGetTime();
                event.Window = data->Window;
                if (data->EventCallback) data->EventCallback(event);
            });

            glfwSetKeyCallback(m_Window, [](GLFWwindow* window, int key, int /*scancode*/, int action, int mods)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->EventCallback) return;
                KeyCode code = static_cast<KeyCode>(key);
                InputMod inputMods = GetInputMod(mods);

                switch (action)
                {
                    case GLFW_PRESS:
                    {
                        Engivix::KeyPressedEvent event{ code, inputMods };
                        event.Timestamp = glfwGetTime();
                        event.Window = data->Window;
                        data->EventCallback(event);
                        break;
                    }
                    case GLFW_RELEASE:
                    {
                        Engivix::KeyReleasedEvent event{ code, inputMods };
                        event.Timestamp = glfwGetTime();
                        event.Window = data->Window;
                        data->EventCallback(event);
                        break;
                    }
                    case GLFW_REPEAT:
                    {
                        Engivix::KeyPressedEvent event{ code, inputMods };
                        event.Timestamp = glfwGetTime();
                        event.Window = data->Window;
                        data->EventCallback(event);
                        break;
                    }
                }
            });

            glfwSetMouseButtonCallback(m_Window, [](GLFWwindow* window, int button, int action, int mods)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->EventCallback) return;
                KeyCode code = static_cast<KeyCode>(button);
                InputMod inputMods = GetInputMod(mods);

                if (action == GLFW_PRESS)
                {
                    Engivix::MouseButtonPressedEvent event{ code, inputMods };
                    event.Timestamp = glfwGetTime();
                    event.Window = data->Window;
                    data->EventCallback(event);
                }
                else if (action == GLFW_RELEASE)
                {
                    Engivix::MouseButtonReleasedEvent event{ code, inputMods };
                    event.Timestamp = glfwGetTime();
                    event.Window = data->Window;
                    data->EventCallback(event);
                }
            });

            glfwSetCursorPosCallback(m_Window, [](GLFWwindow* window, double xpos, double ypos)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->EventCallback) return;
                Engivix::MouseMovedEvent event{ static_cast<float>(xpos), static_cast<float>(ypos) };
                event.Timestamp = glfwGetTime();
                event.Window = data->Window;
                data->EventCallback(event);
            });

            glfwSetScrollCallback(m_Window, [](GLFWwindow* window, double xoffset, double yoffset)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->EventCallback) return;
                Engivix::MouseScrolledEvent event{ static_cast<float>(xoffset), static_cast<float>(yoffset) };
                event.Timestamp = glfwGetTime();
                event.Window = data->Window;
                data->EventCallback(event);
            });

            glfwSetCharCallback(m_Window, [](GLFWwindow* window, unsigned int character)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->EventCallback) return;
                Engivix::KeyTypedEvent event{ character };
                event.Timestamp = glfwGetTime();
                event.Window = data->Window;
                data->EventCallback(event);
            });

            glfwSetDropCallback(m_Window, [](GLFWwindow* window, int count, const char** paths)
            {
                auto* data = static_cast<WindowData*>(glfwGetWindowUserPointer(window));
                if (!data || !data->EventCallback || count <= 0 || !paths) return;
                std::vector<std::string> pathList;
                pathList.reserve(static_cast<size_t>(count));
                for (int i = 0; i < count; i++) {
                    if (paths[i]) pathList.emplace_back(paths[i]);
                }

                Engivix::WindowDropEvent event{ pathList };
                event.Timestamp = glfwGetTime();
                event.Window = data->Window;
                data->EventCallback(event);
            });
        } else {
            ENG_CORE_ERROR("m_Window is null, skipping callback setup to avoid crash");
        }
    }

    void WindowsWindow::Shutdown()
    {
        m_Data.EventCallback = nullptr;
        m_DPIScaleCallback = nullptr;

        if (m_Window) {
            glfwSetWindowUserPointer(m_Window, nullptr);
            if (m_Window == s_MainWindowHandle) {
                s_MainWindowHandle = nullptr;
            }
            glfwDestroyWindow(m_Window);
            m_Window = nullptr;
            m_HWND = nullptr;
            if (s_ActiveWindowCount > 0) {
                --s_ActiveWindowCount;
            }
        }

        // Destroy cached cursors and terminate GLFW only when ALL windows are closed
        if (s_ActiveWindowCount == 0 && s_GLFWInitialized) {
            for (auto& cursor : s_Cursors) {
                if (cursor) {
                    glfwDestroyCursor(cursor);
                    cursor = nullptr;
                }
            }
            glfwTerminate();
            s_GLFWInitialized = false;
        }
    }

    void WindowsWindow::Close()
    {
        if (m_Window) {
            glfwSetWindowShouldClose(m_Window, GLFW_TRUE);
        }
    }

    bool WindowsWindow::IsClosed() const
    {
        if (!m_Window) return true;
        return glfwWindowShouldClose(m_Window);
    }

    void WindowsWindow::SetCursor(int cursorType)
    {
        if (!m_Window) return;
        // Never overwrite GLFW_CURSOR_DISABLED (locked viewport / FPS camera look) with a visible cursor.
        if (glfwGetInputMode(m_Window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED) {
            m_SystemCursor = nullptr;
            return;
        }
        CursorType type = static_cast<CursorType>(cursorType);
        if (type == CursorType::None) {
            glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
            m_SystemCursor = nullptr;
            return;
        }
        glfwSetInputMode(m_Window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
        if (type == CursorType::Wait || type == CursorType::Help) {
            const LPCWSTR cursorResource = type == CursorType::Wait
                ? MAKEINTRESOURCEW(32514)
                : MAKEINTRESOURCEW(32651);
            m_SystemCursor = LoadCursorW(nullptr, cursorResource);
            return;
        }
        m_SystemCursor = nullptr;
        int glfwType = GLFW_ARROW_CURSOR;
        int cacheIndex = 0;

        switch (type) {
            case CursorType::IBeam: glfwType = GLFW_IBEAM_CURSOR; cacheIndex = 1; break;
            case CursorType::Hand: glfwType = GLFW_HAND_CURSOR; cacheIndex = 2; break;
            case CursorType::Crosshair: glfwType = GLFW_CROSSHAIR_CURSOR; cacheIndex = 3; break;
            case CursorType::ResizeHorizontal: glfwType = GLFW_HRESIZE_CURSOR; cacheIndex = 4; break;
            case CursorType::ResizeVertical: glfwType = GLFW_VRESIZE_CURSOR; cacheIndex = 5; break;
            case CursorType::ResizeNESW: glfwType = GLFW_RESIZE_NESW_CURSOR; cacheIndex = 6; break;
            case CursorType::ResizeNWSE: glfwType = GLFW_RESIZE_NWSE_CURSOR; cacheIndex = 7; break;
            case CursorType::NotAllowed: glfwType = GLFW_NOT_ALLOWED_CURSOR; cacheIndex = 8; break;
            default: glfwType = GLFW_ARROW_CURSOR; cacheIndex = 0; break;
        }

        if (!s_Cursors[cacheIndex]) {
            s_Cursors[cacheIndex] = glfwCreateStandardCursor(glfwType);
            if (!s_Cursors[cacheIndex]) s_Cursors[cacheIndex] = glfwCreateStandardCursor(GLFW_ARROW_CURSOR);
        }
        glfwSetCursor(m_Window, s_Cursors[cacheIndex]);
    }

    glm::vec2 WindowsWindow::GetCursorPosition() const
    {
        if (!m_Window) return { 0.0f, 0.0f };
        double x = 0.0, y = 0.0;
        glfwGetCursorPos(m_Window, &x, &y);
        return { static_cast<float>(x), static_cast<float>(y) };
    }

    void WindowsWindow::SetCursorPosition(const glm::vec2& pos)
    {
        if (m_Window) {
            glfwSetCursorPos(m_Window, static_cast<double>(pos.x), static_cast<double>(pos.y));
        }
    }

    glm::vec2 WindowsWindow::GetScaledMousePosition(float rawX, float rawY) const
    {
        if (!m_Window) return { rawX, rawY };
        int winW = 0, winH = 0;
        glfwGetWindowSize(m_Window, &winW, &winH);
        if (winW <= 0) winW = static_cast<int>(m_Data.Width);
        if (winH <= 0) winH = static_cast<int>(m_Data.Height);
        if (winW <= 0 || winH <= 0) return { rawX, rawY };

        const float scaleX = static_cast<float>(m_Data.Width) / static_cast<float>(winW);
        const float scaleY = static_cast<float>(m_Data.Height) / static_cast<float>(winH);
        return { rawX * scaleX, rawY * scaleY };
    }

    glm::vec2 WindowsWindow::GetCurrentScaledMousePosition() const
    {
        const glm::vec2 raw = GetCursorPosition();
        return GetScaledMousePosition(raw.x, raw.y);
    }

    void WindowsWindow::ProcessEvents()
    {
        glfwPollEvents();
        if (m_Window && m_SystemCursor && glfwGetWindowAttrib(m_Window, GLFW_HOVERED)) {
            ::SetCursor(static_cast<HCURSOR>(m_SystemCursor));
        }
    }

    void WindowsWindow::MakeContextCurrent()
    {
        if (m_Window && glfwGetWindowAttrib(m_Window, GLFW_CLIENT_API) != GLFW_NO_API) {
            glfwMakeContextCurrent(m_Window);
        }
    }

    void WindowsWindow::OnUpdate()
    {
        if (m_Window && glfwGetWindowAttrib(m_Window, GLFW_CLIENT_API) != GLFW_NO_API) {
            glfwSwapBuffers(m_Window);
        }
    }

    void WindowsWindow::SetVSync(bool enabled)
    {
        if (m_Window && glfwGetWindowAttrib(m_Window, GLFW_CLIENT_API) != GLFW_NO_API) {
            if (enabled)
                glfwSwapInterval(1);
            else
                glfwSwapInterval(0);
        }

        m_Data.VSync = enabled;
    }

    void WindowsWindow::SetTitle(const std::string& title)
    {
        m_Data.Title = title;
        if (m_Window) {
            glfwSetWindowTitle(m_Window, m_Data.Title.c_str());
        }
    }

    bool WindowsWindow::IsVSync() const
    {
        return m_Data.VSync;
    }

    void WindowsWindow::SetVisible(bool visible)
    {
        if (m_Window) {
            if (visible) {
                glfwShowWindow(m_Window);
                glfwFocusWindow(m_Window);
            } else {
                glfwHideWindow(m_Window);
            }
        }
    }

    bool WindowsWindow::IsVisible() const
    {
        if (m_Window) {
            return glfwGetWindowAttrib(m_Window, GLFW_VISIBLE) == GLFW_TRUE;
        }
        return false;
    }

    float WindowsWindow::GetDPIScaleFactor() const
    {
        float xscale = 1.0f, yscale = 1.0f;
        if (m_Window) {
            glfwGetWindowContentScale(m_Window, &xscale, &yscale);
        }
        return xscale;
    }

    void WindowsWindow::OnDPIScaleChanged(float scale)
    {
        if (m_DPIScaleCallback) {
            m_DPIScaleCallback(scale);
        }
    }

}
