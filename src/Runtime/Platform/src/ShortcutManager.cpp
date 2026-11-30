#include "Engivix/Core/ShortcutManager.h"

namespace Engivix {

    void ShortcutManager::RegisterShortcut(KeyCode keyCode, InputMod mods, std::function<void()> callback) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        m_Shortcuts[{keyCode, mods}] = std::move(callback);
    }

    void ShortcutManager::UnregisterShortcut(KeyCode keyCode, InputMod mods) {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        m_Shortcuts.erase({keyCode, mods});
    }

    void ShortcutManager::ClearShortcuts() {
        std::lock_guard<std::recursive_mutex> lock(m_Mutex);
        m_Shortcuts.clear();
    }

    bool ShortcutManager::HandleShortcut(KeyCode keyCode, InputMod mods) {
        const auto lockMods = static_cast<uint8_t>(InputMod::CapsLock) |
                              static_cast<uint8_t>(InputMod::NumLock);
        mods = static_cast<InputMod>(static_cast<uint8_t>(mods) & static_cast<uint8_t>(~lockMods));
        std::function<void()> callback = nullptr;
        {
            std::lock_guard<std::recursive_mutex> lock(m_Mutex);
            ShortcutKey key = { keyCode, mods };
            auto it = m_Shortcuts.find(key);
            if (it != m_Shortcuts.end()) {
                callback = it->second;
            }
        }
        if (callback) {
            callback();
            return true;
        }
        return false;
    }

}
