#include "Engivix/Core/InputManager.h"
#include "Engivix/Window.h"
#include <GLFW/glfw3.h>

namespace Engivix {

    InputManager::InputManager(IPlatformWindow& window)
        : m_Window(window) {}

    void InputManager::BeginFrame() {
        m_InputState.BeginFrame();
    }

    void InputManager::PollGamepads() {
        for (int gp = 0; gp < InputState::MAX_GAMEPADS; gp++) {
            GLFWgamepadstate glfwState{};
            auto& gpState = m_InputState.Gamepads[gp];
            if (glfwGetGamepadState(gp, &glfwState)) {
                gpState.Connected = true;
                gpState.LeftStick = {glfwState.axes[GLFW_GAMEPAD_AXIS_LEFT_X], glfwState.axes[GLFW_GAMEPAD_AXIS_LEFT_Y]};
                gpState.RightStick = {glfwState.axes[GLFW_GAMEPAD_AXIS_RIGHT_X], glfwState.axes[GLFW_GAMEPAD_AXIS_RIGHT_Y]};
                gpState.LeftTrigger = glfwState.axes[GLFW_GAMEPAD_AXIS_LEFT_TRIGGER];
                gpState.RightTrigger = glfwState.axes[GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER];
                for (int btn = 0; btn < GamepadState::MAX_BUTTONS && btn < 15; btn++) {
                    gpState.Buttons[btn] = (glfwState.buttons[btn] == GLFW_PRESS);
                }
                for (int axis = 0; axis < GamepadState::MAX_AXES && axis < 6; axis++) {
                    gpState.Axes[axis] = glfwState.axes[axis];
                }
                const char* name = glfwGetGamepadName(gp);
                const char* safeName = name ? name : "";
                if (gpState.Name != safeName) {
                    gpState.Name = safeName;
                }
            } else if (gpState.Connected) {
                gpState = GamepadState{};
            }
        }
    }

    void InputManager::RegisterShortcut(KeyCode keyCode, InputMod mods, std::function<void()> callback) {
        m_ShortcutManager.RegisterShortcut(keyCode, mods, std::move(callback));
    }

    void InputManager::ClearShortcuts() {
        m_ShortcutManager.ClearShortcuts();
    }

    glm::vec2 InputManager::GetScaledMousePosition(float rawX, float rawY) const {
        return m_Window.GetScaledMousePosition(rawX, rawY);
    }

    glm::vec2 InputManager::GetCurrentScaledMousePosition() const {
        return m_Window.GetCurrentScaledMousePosition();
    }

}
