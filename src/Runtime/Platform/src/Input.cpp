#include "Engivix/Input.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/InputManager.h"
#include "Engivix/Core/WindowManager.h"
#include "Engivix/Window.h"
#include "Engivix/Core/Log.h"
#include <GLFW/glfw3.h>
#include <cmath>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

namespace Engivix {

    static std::vector<ActionBinding> s_ActionBindings;
    static std::vector<AxisBinding> s_AxisBindings;
    static InputState s_HeadlessInputState;
    static bool s_HeadlessMode = false;

    void Input::SetHeadlessMode(bool enabled) {
        s_HeadlessMode = enabled;
        s_HeadlessInputState = InputState{};
    }

    bool Input::IsHeadlessMode() {
        return s_HeadlessMode;
    }

    void Input::BeginHeadlessFrame() {
        s_HeadlessInputState.BeginFrame();
    }

    void Input::InjectKeyState(KeyCode key, bool pressed) {
        s_HeadlessInputState.SetKeyState(key, pressed);
    }

    void Input::InjectMouseButtonState(KeyCode button, bool pressed) {
        s_HeadlessInputState.SetMouseButtonState(button, pressed);
    }

    void Input::InjectMousePosition(float x, float y) {
        s_HeadlessInputState.SetMousePosition(x, y);
    }

    void Input::InjectGamepadState(int gamepadId, const GamepadState& state) {
        if (gamepadId < 0 || gamepadId >= InputState::MAX_GAMEPADS) return;
        s_HeadlessInputState.Gamepads[gamepadId] = state;
    }

    bool Input::HasKeyboardMouseActivity() {
        const InputState* state = nullptr;
        if (s_HeadlessMode) {
            state = &s_HeadlessInputState;
        } else if (Service<InputManager>::IsRegistered()) {
            auto& im = Service<InputManager>::Get();
            if (im.IsInputBlocked()) return false;
            state = &im.GetState();
        }
        if (!state) return false;
        if (!state->JustPressedKeys.empty() || !state->JustPressedMouseButtons.empty()) return true;
        if (std::abs(state->ScrollDelta) > 0.01f) return true;
        if (glm::length(state->MouseDelta) > 3.0f) return true;
        return false;
    }

    bool Input::IsApplicationFocused() {
        if (s_HeadlessMode) return true;
        if (!Service<InputManager>::IsRegistered()) return true;
        auto& im = Service<InputManager>::Get();
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (!window) return false;
        if (!glfwGetWindowAttrib(window, GLFW_VISIBLE)) return false;
        if (glfwGetWindowAttrib(window, GLFW_FOCUSED)) return true;
        if (Service<WindowManager>::IsRegistered()) {
            for (const auto& sub : Service<WindowManager>::Get().GetSubWindows()) {
                if (sub) {
                    auto subWin = static_cast<GLFWwindow*>(sub->GetNativeWindow());
                    if (subWin && glfwGetWindowAttrib(subWin, GLFW_FOCUSED)) return true;
                }
            }
        }
        return false;
    }

    FActionBindingBuilder::FActionBindingBuilder(const std::string& actionName, ETriggerState triggerState)
        : m_ActionName(actionName), m_TriggerState(triggerState) {}

    FActionBindingBuilder& FActionBindingBuilder::Key(KeyCode key) {
        m_Keys.push_back(key);
        return *this;
    }

    FActionBindingBuilder& FActionBindingBuilder::Gamepad(GamepadButton button) {
        m_GamepadButtons.push_back(button);
        return *this;
    }

    FActionBindingBuilder& FActionBindingBuilder::Callback(std::function<void()> callback) {
        ActionBinding binding;
        binding.ActionName = m_ActionName;
        binding.TriggerState = m_TriggerState;
        binding.Keys = m_Keys;
        binding.GamepadButtons = m_GamepadButtons;
        binding.Callback = callback;
        binding.bWasPressed = false;
        s_ActionBindings.push_back(binding);
        return *this;
    }

    FAxisBindingBuilder::FAxisBindingBuilder(const std::string& axisName)
        : m_AxisName(axisName) {}

    FAxisBindingBuilder& FAxisBindingBuilder::Key(KeyCode key, float scale) {
        m_Keys.push_back({key, scale});
        return *this;
    }

    FAxisBindingBuilder& FAxisBindingBuilder::Gamepad(GamepadAxis axis, float scale) {
        m_GamepadAxes.push_back({axis, scale});
        return *this;
    }

    FAxisBindingBuilder& FAxisBindingBuilder::Callback(std::function<void(float)> callback) {
        AxisBinding binding;
        binding.AxisName = m_AxisName;
        binding.Keys = m_Keys;
        binding.GamepadAxes = m_GamepadAxes;
        binding.Callback = callback;
        s_AxisBindings.push_back(binding);
        return *this;
    }

    FActionBindingBuilder Input::BindAction(const std::string& actionName, ETriggerState triggerState) {
        return FActionBindingBuilder(actionName, triggerState);
    }

    FAxisBindingBuilder Input::BindAxis(const std::string& axisName) {
        return FAxisBindingBuilder(axisName);
    }

    void Input::ClearActionBindings() {
        s_ActionBindings.clear();
    }

    void Input::ClearAxisBindings() {
        s_AxisBindings.clear();
    }

    void Input::ClearAllBindings() {
        s_ActionBindings.clear();
        s_AxisBindings.clear();
    }

    void Input::UpdateBindings() {
        std::vector<ActionBinding> actionSnapshot = s_ActionBindings;
        std::vector<std::function<void()>> actionCallbacks;
        actionCallbacks.reserve(actionSnapshot.size());
        for (size_t bindingIndex = 0; bindingIndex < actionSnapshot.size(); ++bindingIndex) {
            auto& binding = actionSnapshot[bindingIndex];
            bool isCurrentlyPressed = false;
            for (auto key : binding.Keys) {
                if (Input::IsKeyPressed(key)) {
                    isCurrentlyPressed = true;
                    break;
                }
            }
            if (!isCurrentlyPressed) {
                for (auto btn : binding.GamepadButtons) {
                    for (int gp = 0; gp < 4; gp++) {
                        if (Input::IsGamepadConnected(gp) && Input::IsGamepadButtonPressed(gp, static_cast<int>(btn))) {
                            isCurrentlyPressed = true;
                            break;
                        }
                    }
                    if (isCurrentlyPressed) break;
                }
            }

            bool trigger = false;
            switch (binding.TriggerState) {
                case ETriggerState::Started:
                    if (isCurrentlyPressed && !binding.bWasPressed) trigger = true;
                    break;
                case ETriggerState::Ongoing:
                    if (isCurrentlyPressed) trigger = true;
                    break;
                case ETriggerState::Completed:
                    if (!isCurrentlyPressed && binding.bWasPressed) trigger = true;
                    break;
                default:
                    break;
            }

            if (bindingIndex < s_ActionBindings.size())
                s_ActionBindings[bindingIndex].bWasPressed = isCurrentlyPressed;
            if (trigger) actionCallbacks.push_back(binding.Callback);
        }
        for (auto& callback : actionCallbacks) {
            if (callback) callback();
        }

        std::vector<AxisBinding> axisSnapshot = s_AxisBindings;
        std::vector<std::function<void(float)>> axisCallbacks;
        std::vector<float> axisValues;
        axisCallbacks.reserve(axisSnapshot.size());
        axisValues.reserve(axisSnapshot.size());
        for (const auto& binding : axisSnapshot) {
            float totalValue = 0.0f;
            for (const auto& [key, scale] : binding.Keys) {
                if (Input::IsKeyPressed(key)) {
                    totalValue += scale;
                }
            }
            for (const auto& [axis, scale] : binding.GamepadAxes) {
                for (int gp = 0; gp < 4; gp++) {
                    if (Input::IsGamepadConnected(gp)) {
                        totalValue += Input::GetGamepadAxis(gp, static_cast<int>(axis)) * scale;
                    }
                }
            }
            axisCallbacks.push_back(binding.Callback);
            axisValues.push_back(totalValue);
        }
        for (size_t i = 0; i < axisCallbacks.size(); ++i) {
            if (axisCallbacks[i]) axisCallbacks[i](axisValues[i]);
        }
    }

    void Input::Init() {
    }

    static bool s_FirstMouseFrame = true;

    void Input::Update() {
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (!window) return;

        double x, y;
        glfwGetCursorPos(window, &x, &y);
        if (s_FirstMouseFrame) {
            im.GetState().MousePos = { static_cast<float>(x), static_cast<float>(y) };
            im.GetState().LastMousePos = im.GetState().MousePos;
            im.GetState().MouseDelta = { 0.0f, 0.0f };
            im.GetState().FirstMouse = false;
            s_FirstMouseFrame = false;
        } else {
            im.GetState().SetMousePosition(static_cast<float>(x), static_cast<float>(y));
        }

        UpdateBindings();
    }

    static GLFWwindow* GetFocusedWindow(GLFWwindow* mainWindow) {
        if (mainWindow && glfwGetWindowAttrib(mainWindow, GLFW_FOCUSED)) {
            return mainWindow;
        }
        if (Service<WindowManager>::IsRegistered()) {
            for (const auto& sub : Service<WindowManager>::Get().GetSubWindows()) {
                if (sub) {
                    auto subWin = static_cast<GLFWwindow*>(sub->GetNativeWindow());
                    if (subWin && glfwGetWindowAttrib(subWin, GLFW_FOCUSED)) {
                        return subWin;
                    }
                }
            }
        }
        return nullptr;
    }

    static bool IsApplicationWindowFocused(GLFWwindow* window) {
        return GetFocusedWindow(window) != nullptr;
    }

    bool Input::IsKeyPressed(KeyCode keycode) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsKeyPressed(keycode);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;

        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (window && !IsApplicationWindowFocused(window)) return false;

#ifdef _WIN32
        int vk = 0;
        int key = static_cast<int>(keycode);
        if (key >= 'A' && key <= 'Z') {
            vk = key;
        } else if (key >= '0' && key <= '9') {
            vk = key;
        } else {
            switch (keycode) {
                case KeyCode::LeftShift:    vk = VK_SHIFT; break;
                case KeyCode::RightShift:   vk = VK_SHIFT; break;
                case KeyCode::LeftControl:  vk = VK_CONTROL; break;
                case KeyCode::RightControl: vk = VK_CONTROL; break;
                case KeyCode::LeftAlt:      vk = VK_MENU; break;
                case KeyCode::RightAlt:     vk = VK_MENU; break;
                case KeyCode::Space:        vk = VK_SPACE; break;
                case KeyCode::Escape:       vk = VK_ESCAPE; break;
                case KeyCode::Enter:        vk = VK_RETURN; break;
                case KeyCode::Backspace:    vk = VK_BACK; break;
                case KeyCode::Tab:          vk = VK_TAB; break;
                case KeyCode::Left:         vk = VK_LEFT; break;
                case KeyCode::Right:        vk = VK_RIGHT; break;
                case KeyCode::Up:           vk = VK_UP; break;
                case KeyCode::Down:         vk = VK_DOWN; break;
                case KeyCode::Delete:       vk = VK_DELETE; break;
                default: break;
            }
        }

        if (vk != 0) {
            if (window) {
                if (!IsApplicationWindowFocused(window)) return false;
                bool pressed = (GetAsyncKeyState(vk) & 0x8000) != 0;
                return pressed;
            }
        }
#endif

        return im.GetState().IsKeyPressed(keycode);
    }

    bool Input::IsKeyJustPressed(KeyCode keycode) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsKeyJustPressed(keycode);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (window && !IsApplicationWindowFocused(window)) return false;
        return im.GetState().IsKeyJustPressed(keycode);
    }

    bool Input::IsKeyReleased(KeyCode keycode) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsKeyReleased(keycode);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (window && !IsApplicationWindowFocused(window)) return false;
        return im.GetState().IsKeyReleased(keycode);
    }

    bool Input::IsMouseButtonPressed(KeyCode button) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsMouseButtonPressed(button);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;

        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        GLFWwindow* focusedWin = GetFocusedWindow(window);
        if (focusedWin) {
            int glfwBtn = -1;
            switch (button) {
                case KeyCode::LeftMouseButton:   glfwBtn = GLFW_MOUSE_BUTTON_LEFT; break;
                case KeyCode::RightMouseButton:  glfwBtn = GLFW_MOUSE_BUTTON_RIGHT; break;
                case KeyCode::MiddleMouseButton: glfwBtn = GLFW_MOUSE_BUTTON_MIDDLE; break;
                default: break;
            }
            if (glfwBtn != -1) {
                return glfwGetMouseButton(focusedWin, glfwBtn) == GLFW_PRESS;
            }
        } else if (window && !IsApplicationWindowFocused(window)) {
            return false;
        }

        return im.GetState().IsMouseButtonPressed(button);
    }

    bool Input::IsMouseButtonJustPressed(KeyCode button) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsMouseButtonJustPressed(button);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (window && !IsApplicationWindowFocused(window)) return false;
        return im.GetState().IsMouseButtonJustPressed(button);
    }

    bool Input::IsMouseButtonReleased(KeyCode button) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsMouseButtonReleased(button);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (window && !IsApplicationWindowFocused(window)) return false;
        return im.GetState().IsMouseButtonReleased(button);
    }

    glm::vec2 Input::GetMousePosition() {
        if (s_HeadlessMode) return s_HeadlessInputState.MousePos;
        if (!Service<InputManager>::IsRegistered()) return {0.0f, 0.0f};
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return {0.0f, 0.0f};
        return im.GetState().MousePos;
    }

    float Input::GetMouseX() {
        return GetMousePosition().x;
    }

    float Input::GetMouseY() {
        return GetMousePosition().y;
    }

    glm::vec2 Input::GetMouseDelta() {
        if (s_HeadlessMode) return s_HeadlessInputState.MouseDelta;
        if (!Service<InputManager>::IsRegistered()) return {0.0f, 0.0f};
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return {0.0f, 0.0f};
        return im.GetState().MouseDelta;
    }

    bool Input::IsGamepadButtonPressed(int gamepadId, int button) {
        if (gamepadId < 0 || gamepadId >= InputState::MAX_GAMEPADS) return false;
        if (s_HeadlessMode) return s_HeadlessInputState.Gamepads[gamepadId].IsButtonPressed(button);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;
        return im.GetState().Gamepads[gamepadId].IsButtonPressed(button);
    }

    float Input::GetGamepadAxis(int gamepadId, int axis) {
        if (gamepadId < 0 || gamepadId >= InputState::MAX_GAMEPADS) return 0.0f;
        if (s_HeadlessMode) return s_HeadlessInputState.Gamepads[gamepadId].GetAxis(axis);
        if (!Service<InputManager>::IsRegistered()) return 0.0f;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return 0.0f;
        return im.GetState().Gamepads[gamepadId].GetAxis(axis);
    }

    bool Input::IsGamepadConnected(int gamepadId) {
        if (gamepadId < 0 || gamepadId >= InputState::MAX_GAMEPADS) return false;
        if (s_HeadlessMode) return s_HeadlessInputState.Gamepads[gamepadId].Connected;
        if (!Service<InputManager>::IsRegistered()) return false;
        return Service<InputManager>::Get().GetState().Gamepads[gamepadId].Connected;
    }

    std::string Input::GetGamepadName(int gamepadId) {
        if (gamepadId < 0 || gamepadId >= InputState::MAX_GAMEPADS) return "";
        if (s_HeadlessMode) return s_HeadlessInputState.Gamepads[gamepadId].Name;
        if (!Service<InputManager>::IsRegistered()) return "";
        return Service<InputManager>::Get().GetState().Gamepads[gamepadId].Name;
    }

    void Input::AddActionMapping(const std::string& actionName, KeyCode key) {
        if (s_HeadlessMode) {
            auto& mapping = s_HeadlessInputState.ActionMappings[actionName];
            mapping.Name = actionName;
            mapping.Keys.push_back(key);
            return;
        }
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        auto& mapping = state.ActionMappings[actionName];
        mapping.Name = actionName;
        mapping.Keys.push_back(key);
    }

    bool Input::IsActionPressed(const std::string& actionName) {
        if (s_HeadlessMode) return s_HeadlessInputState.IsActionPressed(actionName);
        if (!Service<InputManager>::IsRegistered()) return false;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return false;
        return im.GetState().IsActionPressed(actionName);
    }

    void Input::AddGamepadActionMapping(const std::string& actionName, GamepadButton button) {
        if (s_HeadlessMode) {
            auto& mapping = s_HeadlessInputState.ActionMappings[actionName];
            mapping.Name = actionName;
            mapping.GamepadButtons.push_back(static_cast<int>(button));
            return;
        }
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        auto& mapping = state.ActionMappings[actionName];
        mapping.Name = actionName;
        mapping.GamepadButtons.push_back(static_cast<int>(button));
    }

    void Input::AddAxisMapping(const std::string& axisName, KeyCode positiveKey, KeyCode negativeKey) {
        if (s_HeadlessMode) {
            s_HeadlessInputState.AxisMappings[axisName].push_back({positiveKey, negativeKey, -1, 0.0f});
            return;
        }
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        state.AxisMappings[axisName].push_back({positiveKey, negativeKey, -1, 0.0f});
    }

    float Input::GetAxisValue(const std::string& axisName) {
        if (s_HeadlessMode) return s_HeadlessInputState.GetAxisValue(axisName);
        if (!Service<InputManager>::IsRegistered()) return 0.0f;
        auto& im = Service<InputManager>::Get();
        if (im.IsInputBlocked()) return 0.0f;
        return im.GetState().GetAxisValue(axisName);
    }

    void Input::AddGamepadAxisMapping(const std::string& axisName, GamepadAxis axis, float scale) {
        if (s_HeadlessMode) {
            s_HeadlessInputState.AxisMappings[axisName].push_back({KeyCode::Unknown, KeyCode::Unknown, static_cast<int>(axis), scale});
            return;
        }
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        state.AxisMappings[axisName].push_back({KeyCode::Unknown, KeyCode::Unknown, static_cast<int>(axis), scale});
    }

    void Input::ClearActionMapping(const std::string& actionName) {
        if (s_HeadlessMode) {
            s_HeadlessInputState.ActionMappings.erase(actionName);
            return;
        }
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        state.ActionMappings.erase(actionName);
    }

    const std::vector<KeyCode>& Input::GetActionKeys(const std::string& actionName) {
        if (s_HeadlessMode) {
            auto it = s_HeadlessInputState.ActionMappings.find(actionName);
            if (it != s_HeadlessInputState.ActionMappings.end()) {
                return it->second.Keys;
            }
            static std::vector<KeyCode> empty;
            return empty;
        }
        if (!Service<InputManager>::IsRegistered()) {
            static std::vector<KeyCode> empty;
            return empty;
        }
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        auto it = state.ActionMappings.find(actionName);
        if (it != state.ActionMappings.end()) {
            return it->second.Keys;
        }
        static std::vector<KeyCode> empty;
        return empty;
    }

    const std::vector<int>& Input::GetActionGamepadButtons(const std::string& actionName) {
        if (s_HeadlessMode) {
            auto it = s_HeadlessInputState.ActionMappings.find(actionName);
            if (it != s_HeadlessInputState.ActionMappings.end()) {
                return it->second.GamepadButtons;
            }
            static std::vector<int> empty;
            return empty;
        }
        if (!Service<InputManager>::IsRegistered()) {
            static std::vector<int> empty;
            return empty;
        }
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        auto it = state.ActionMappings.find(actionName);
        if (it != state.ActionMappings.end()) {
            return it->second.GamepadButtons;
        }
        static std::vector<int> empty;
        return empty;
    }

    void Input::ClearAxisMapping(const std::string& axisName) {
        if (s_HeadlessMode) {
            s_HeadlessInputState.AxisMappings.erase(axisName);
            return;
        }
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        state.AxisMappings.erase(axisName);
    }

    const std::vector<InputState::AxisMapping>& Input::GetAxisMappings(const std::string& axisName) {
        if (s_HeadlessMode) {
            auto it = s_HeadlessInputState.AxisMappings.find(axisName);
            if (it != s_HeadlessInputState.AxisMappings.end()) {
                return it->second;
            }
            static std::vector<InputState::AxisMapping> empty;
            return empty;
        }
        if (!Service<InputManager>::IsRegistered()) {
            static std::vector<InputState::AxisMapping> empty;
            return empty;
        }
        auto& im = Service<InputManager>::Get();
        auto& state = im.GetState();
        auto it = state.AxisMappings.find(axisName);
        if (it != state.AxisMappings.end()) {
            return it->second;
        }
        static std::vector<InputState::AxisMapping> empty;
        return empty;
    }

    std::string Input::GetClipboardText() {
        if (!Service<InputManager>::IsRegistered()) return "";
        auto& im = Service<InputManager>::Get();
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (!window) return "";
        const char* text = glfwGetClipboardString(window);
        return text ? std::string(text) : "";
    }

    void Input::SetClipboardText(const std::string& text) {
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (!window) return;
        glfwSetClipboardString(window, text.c_str());
    }

    static CursorMode s_CurrentCursorMode = CursorMode::Normal;

    void Input::SetCursorMode(CursorMode mode) {
        s_CurrentCursorMode = mode;
        if (!Service<InputManager>::IsRegistered()) return;
        auto& im = Service<InputManager>::Get();
        auto window = static_cast<GLFWwindow*>(im.GetWindow().GetNativeWindow());
        if (!window) return;
        switch (mode) {
            case CursorMode::Normal:
                glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
                if (glfwRawMouseMotionSupported()) {
                    glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_FALSE);
                }
                break;
            case CursorMode::Hidden:
                glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_HIDDEN);
                break;
            case CursorMode::Locked:
                glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
                if (glfwRawMouseMotionSupported()) {
                    glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
                }
                break;
        }

        double x, y;
        glfwGetCursorPos(window, &x, &y);
        im.GetState().MousePos = { static_cast<float>(x), static_cast<float>(y) };
        im.GetState().LastMousePos = im.GetState().MousePos;
        im.GetState().MouseDelta = { 0.0f, 0.0f };
        im.GetState().FirstMouse = false;
    }

    CursorMode Input::GetCursorMode() {
        return s_CurrentCursorMode;
    }

    bool Input::IsCursorLocked() {
        return s_CurrentCursorMode == CursorMode::Locked;
    }

}
