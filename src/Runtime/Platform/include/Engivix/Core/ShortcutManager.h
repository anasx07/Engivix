#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/KeyCodes.h"
#include <map>
#include <functional>
#include <string>
#include <mutex>

namespace Engivix {

    struct ShortcutKey {
        KeyCode Code;
        InputMod Mods;

        bool operator<(const ShortcutKey& other) const {
            if (Code != other.Code) return Code < other.Code;
            return Mods < other.Mods;
        }

        bool operator==(const ShortcutKey& other) const {
            return Code == other.Code && Mods == other.Mods;
        }
    };

    class ENG_PLATFORM_API ShortcutManager {
    public:
        ShortcutManager() = default;
        ~ShortcutManager() = default;

        void RegisterShortcut(KeyCode keyCode, InputMod mods, std::function<void()> callback);
        void UnregisterShortcut(KeyCode keyCode, InputMod mods);
        void ClearShortcuts();

        bool HandleShortcut(KeyCode keyCode, InputMod mods);

    private:
        std::map<ShortcutKey, std::function<void()>> m_Shortcuts;
        mutable std::recursive_mutex m_Mutex;
    };

}
