#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/KeyCodes.h"
#include <glm/glm.hpp>
#include <array>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <string>
#include <cstring>

namespace Engivix {

struct GamepadState {
    static constexpr size_t MAX_BUTTONS = 15;
    static constexpr size_t MAX_AXES = 6;

    glm::vec2 LeftStick{0.0f};
    glm::vec2 RightStick{0.0f};
    float LeftTrigger = 0.0f;
    float RightTrigger = 0.0f;
    std::array<bool, MAX_BUTTONS> Buttons{};
    std::array<bool, MAX_BUTTONS> PrevButtons{};
    std::array<float, MAX_AXES> Axes{};
    bool Connected = false;
    std::string Name;

    bool IsButtonPressed(int button) const {
        if (button < 0 || static_cast<size_t>(button) >= MAX_BUTTONS) return false;
        return Buttons[static_cast<size_t>(button)];
    }

    bool IsButtonJustPressed(int button) const {
        if (button < 0 || static_cast<size_t>(button) >= MAX_BUTTONS) return false;
        return Buttons[static_cast<size_t>(button)] && !PrevButtons[static_cast<size_t>(button)];
    }

    bool IsButtonJustReleased(int button) const {
        if (button < 0 || static_cast<size_t>(button) >= MAX_BUTTONS) return false;
        return !Buttons[static_cast<size_t>(button)] && PrevButtons[static_cast<size_t>(button)];
    }

    float GetAxis(int axis) const {
        if (axis < 0 || static_cast<size_t>(axis) >= MAX_AXES) return 0.0f;
        return Axes[static_cast<size_t>(axis)];
    }
};

struct InputState {
    std::unordered_map<KeyCode, bool> Keys;
    std::unordered_map<KeyCode, bool> PrevKeys;
    std::unordered_map<KeyCode, bool> MouseButtons;
    std::unordered_map<KeyCode, bool> PrevMouseButtons;
    glm::vec2 MousePos{0.0f};
    glm::vec2 LastMousePos{0.0f};
    glm::vec2 MouseDelta{0.0f};
    bool FirstMouse = true;
    float ScrollDelta = 0.0f;

    std::unordered_set<KeyCode> JustPressedKeys;
    std::unordered_set<KeyCode> JustReleasedKeys;
    std::unordered_set<KeyCode> JustPressedMouseButtons;
    std::unordered_set<KeyCode> JustReleasedMouseButtons;

    static constexpr int MAX_GAMEPADS = 4;
    std::array<GamepadState, MAX_GAMEPADS> Gamepads{};

    struct ActionMapping {
        std::string Name;
        std::vector<KeyCode> Keys;
        std::vector<int> GamepadButtons;
    };

    struct AxisMapping {
        KeyCode Positive;
        KeyCode Negative;
        int GamepadAxis;
        float GamepadScale;
    };

    std::unordered_map<std::string, ActionMapping> ActionMappings;
    std::unordered_map<std::string, std::vector<AxisMapping>> AxisMappings;

    void BeginFrame() {
        JustPressedKeys.clear();
        JustReleasedKeys.clear();
        JustPressedMouseButtons.clear();
        JustReleasedMouseButtons.clear();

        PrevKeys = Keys;
        PrevMouseButtons = MouseButtons;
        LastMousePos = MousePos;
        MouseDelta = {0.0f, 0.0f};
        ScrollDelta = 0.0f;
        for (auto& gp : Gamepads) {
            gp.PrevButtons = gp.Buttons;
        }
    }

    void SetKeyState(KeyCode key, bool pressed) {
        bool wasPressed = (Keys.find(key) != Keys.end() && Keys.at(key));
        Keys[key] = pressed;
        if (pressed && !wasPressed) {
            JustPressedKeys.insert(key);
        } else if (!pressed && wasPressed) {
            JustReleasedKeys.insert(key);
        }
    }

    void SetMouseButtonState(KeyCode button, bool pressed) {
        bool wasPressed = (MouseButtons.find(button) != MouseButtons.end() && MouseButtons.at(button));
        MouseButtons[button] = pressed;
        if (pressed && !wasPressed) {
            JustPressedMouseButtons.insert(button);
        } else if (!pressed && wasPressed) {
            JustReleasedMouseButtons.insert(button);
        }
    }

    void SetMousePosition(float x, float y) {
        MousePos = {x, y};
        if (FirstMouse) {
            LastMousePos = MousePos;
            FirstMouse = false;
        }
        MouseDelta = MousePos - LastMousePos;
    }

    void SetScrollDelta(float delta) {
        ScrollDelta = delta;
    }

    bool IsKeyPressed(KeyCode key) const {
        auto it = Keys.find(key);
        return it != Keys.end() && it->second;
    }

    bool IsKeyJustPressed(KeyCode key) const {
        return JustPressedKeys.count(key) > 0;
    }

    bool IsKeyReleased(KeyCode key) const {
        return JustReleasedKeys.count(key) > 0;
    }

    bool IsMouseButtonPressed(KeyCode button) const {
        auto it = MouseButtons.find(button);
        return it != MouseButtons.end() && it->second;
    }

    bool IsMouseButtonJustPressed(KeyCode button) const {
        return JustPressedMouseButtons.count(button) > 0;
    }

    bool IsMouseButtonReleased(KeyCode button) const {
        return JustReleasedMouseButtons.count(button) > 0;
    }

    bool IsActionPressed(const std::string& actionName) const {
        auto it = ActionMappings.find(actionName);
        if (it == ActionMappings.end()) return false;
        for (auto key : it->second.Keys) {
            if (IsKeyPressed(key)) return true;
        }
        for (auto btn : it->second.GamepadButtons) {
            for (int gp = 0; gp < MAX_GAMEPADS; gp++) {
                if (Gamepads[gp].Connected && Gamepads[gp].IsButtonPressed(btn)) return true;
            }
        }
        return false;
    }

    float GetAxisValue(const std::string& axisName) const {
        auto it = AxisMappings.find(axisName);
        if (it == AxisMappings.end()) return 0.0f;
        float value = 0.0f;
        for (auto& mapping : it->second) {
            if (mapping.Positive != KeyCode::Unknown && IsKeyPressed(mapping.Positive)) value += 1.0f;
            if (mapping.Negative != KeyCode::Unknown && IsKeyPressed(mapping.Negative)) value -= 1.0f;
            if (mapping.GamepadAxis != -1) {
                for (int gp = 0; gp < MAX_GAMEPADS; gp++) {
                    if (Gamepads[gp].Connected) {
                        value += Gamepads[gp].GetAxis(mapping.GamepadAxis) * mapping.GamepadScale;
                    }
                }
            }
        }
        return value;
    }
};

}