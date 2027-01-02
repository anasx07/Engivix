#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/KeyCodes.h"
#include <string>
#include <vector>

namespace Engivix::UI {

    // Standalone input-query interface decoupling EngivixUI_Core from Engivix::Input.
    // External apps can install their own GLFW/SDL/Win32 adapter via SetUIInputProvider().
    // Without a custom adapter, a safe NullUIInputProvider is used automatically.
    class ENG_UI_CORE_API IUIInputProvider {
    public:
        virtual ~IUIInputProvider() = default;

        virtual bool IsApplicationFocused() const = 0;
        virtual bool HasKeyboardMouseActivity() const = 0;
        virtual bool IsGamepadConnected(int slot) const = 0;
        virtual bool IsGamepadButtonPressed(int slot, int button) const = 0;
        virtual float GetGamepadAxis(int slot, int axis) const = 0;
        virtual std::string GetGamepadName(int slot) const = 0;
        virtual std::vector<KeyCode> GetActionKeys(const std::string& actionName) const = 0;
        virtual std::vector<int> GetActionGamepadButtons(const std::string& actionName) const = 0;

        // Clipboard helpers (optional; defaults to empty no-op for headless/minimal hosts).
        virtual std::string GetClipboardText() const { return {}; }
        virtual void SetClipboardText(const std::string&) {}
    };

    // Install a custom host input provider (nullptr restores the default NullUIInputProvider).
    // Caller retains ownership of the provider instance.
    ENG_UI_CORE_API void SetUIInputProvider(IUIInputProvider* provider);

    // Returns the active UI input provider (never null).
    ENG_UI_CORE_API IUIInputProvider& GetUIInputProvider();

}
