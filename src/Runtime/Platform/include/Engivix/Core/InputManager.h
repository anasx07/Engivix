#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/InputState.h"
#include "Engivix/Core/ShortcutManager.h"
#include <glm/glm.hpp>
#include <functional>

namespace Engivix {

    class IPlatformWindow;

    class ENG_PLATFORM_API InputManager {
    public:
        InputManager(IPlatformWindow& window);
        ~InputManager() = default;

        // --- Window access ---
        IPlatformWindow& GetWindow() { return m_Window; }
        const IPlatformWindow& GetWindow() const { return m_Window; }

        // --- Frame lifecycle ---
        void BeginFrame();
        void PollGamepads();

        // --- State access ---
        InputState& GetState() { return m_InputState; }
        const InputState& GetState() const { return m_InputState; }

        // --- Input blocking callback ---
        using InputBlockedCallbackFn = std::function<bool()>;
        void SetInputBlockedCallback(InputBlockedCallbackFn callback) { m_InputBlockedCallback = std::move(callback); }
        bool IsInputBlocked() const { return m_InputBlockedCallback ? m_InputBlockedCallback() : false; }

        // --- Shortcut management ---
        ShortcutManager& GetShortcuts() { return m_ShortcutManager; }
        void RegisterShortcut(KeyCode keyCode, InputMod mods, std::function<void()> callback);
        void ClearShortcuts();

        // --- Mouse coordinate scaling ---
        glm::vec2 GetScaledMousePosition(float rawX, float rawY) const;
        glm::vec2 GetCurrentScaledMousePosition() const;

    private:
        IPlatformWindow& m_Window;
        InputState m_InputState;
        ShortcutManager m_ShortcutManager;
        InputBlockedCallbackFn m_InputBlockedCallback;
    };

}
