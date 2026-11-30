#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/KeyCodes.h"
#include "Engivix/Core/InputState.h"
#include <glm/glm.hpp>
#include <string>

namespace Engivix {

    enum class CursorMode {
        Normal = 0,
        Hidden = 1,
        Locked = 2
    };

    enum class ETriggerState {
        None = 0,
        Started = 1,
        Ongoing = 2,
        Completed = 3
    };

    struct ENG_PLATFORM_API ActionBinding {
        std::string ActionName;
        ETriggerState TriggerState;
        std::vector<KeyCode> Keys;
        std::vector<GamepadButton> GamepadButtons;
        std::function<void()> Callback;
        bool bWasPressed = false;
    };

    struct ENG_PLATFORM_API AxisBinding {
        std::string AxisName;
        std::vector<std::pair<KeyCode, float>> Keys;
        std::vector<std::pair<GamepadAxis, float>> GamepadAxes;
        std::function<void(float)> Callback;
    };

    class ENG_PLATFORM_API FActionBindingBuilder {
    public:
        FActionBindingBuilder(const std::string& actionName, ETriggerState triggerState);
        FActionBindingBuilder& Key(KeyCode key);
        FActionBindingBuilder& Gamepad(GamepadButton button);
        FActionBindingBuilder& Callback(std::function<void()> callback);
    private:
        std::string m_ActionName;
        ETriggerState m_TriggerState;
        std::vector<KeyCode> m_Keys;
        std::vector<GamepadButton> m_GamepadButtons;
    };

    class ENG_PLATFORM_API FAxisBindingBuilder {
    public:
        FAxisBindingBuilder(const std::string& axisName);
        FAxisBindingBuilder& Key(KeyCode key, float scale = 1.0f);
        FAxisBindingBuilder& Gamepad(GamepadAxis axis, float scale = 1.0f);
        FAxisBindingBuilder& Callback(std::function<void(float)> callback);
    private:
        std::string m_AxisName;
        std::vector<std::pair<KeyCode, float>> m_Keys;
        std::vector<std::pair<GamepadAxis, float>> m_GamepadAxes;
    };

    class ENG_PLATFORM_API Input
    {
    public:
        static void Init();
        static void Update();

        // Declarative Binding API
        static FActionBindingBuilder BindAction(const std::string& actionName, ETriggerState triggerState);
        static FAxisBindingBuilder BindAxis(const std::string& axisName);
        static void ClearActionBindings();
        static void ClearAxisBindings();
        static void ClearAllBindings();
        static void UpdateBindings();

        static void SetCursorMode(CursorMode mode);
        static CursorMode GetCursorMode();
        static bool IsCursorLocked();

        // Polling API
        static bool IsKeyPressed(KeyCode keycode);
        static bool IsKeyJustPressed(KeyCode keycode);
        static bool IsKeyReleased(KeyCode keycode);

        static bool IsMouseButtonPressed(KeyCode button);
        static bool IsMouseButtonJustPressed(KeyCode button);
        static bool IsMouseButtonReleased(KeyCode button);

        static glm::vec2 GetMousePosition();
        static float GetMouseX();
        static float GetMouseY();
        static glm::vec2 GetMouseDelta();

        // Gamepad API
        static bool IsGamepadButtonPressed(int gamepadId, int button);
        static float GetGamepadAxis(int gamepadId, int axis);
        static bool IsGamepadConnected(int gamepadId);
        static std::string GetGamepadName(int gamepadId);

        // Action Mapping API
        static void AddActionMapping(const std::string& actionName, KeyCode key);
        static bool IsActionPressed(const std::string& actionName);
        static void AddGamepadActionMapping(const std::string& actionName, GamepadButton button);
        static void ClearActionMapping(const std::string& actionName);
        static const std::vector<KeyCode>& GetActionKeys(const std::string& actionName);
        static const std::vector<int>& GetActionGamepadButtons(const std::string& actionName);
        
        static void AddAxisMapping(const std::string& axisName, KeyCode positiveKey, KeyCode negativeKey);
        static float GetAxisValue(const std::string& axisName);
        static void AddGamepadAxisMapping(const std::string& axisName, GamepadAxis axis, float scale = 1.0f);
        static void ClearAxisMapping(const std::string& axisName);
        static const std::vector<InputState::AxisMapping>& GetAxisMappings(const std::string& axisName);

        // Clipboard API
        static std::string GetClipboardText();
        static void SetClipboardText(const std::string& text);

        // Headless Playtest & Automation Input Injection
        static void SetHeadlessMode(bool enabled);
        static bool IsHeadlessMode();
        static void BeginHeadlessFrame();
        static void InjectKeyState(KeyCode key, bool pressed);
        static void InjectMouseButtonState(KeyCode button, bool pressed);
        static void InjectMousePosition(float x, float y);
        static void InjectGamepadState(int gamepadId, const GamepadState& state);
        static bool HasKeyboardMouseActivity();
        static bool IsApplicationFocused();
    };

}
