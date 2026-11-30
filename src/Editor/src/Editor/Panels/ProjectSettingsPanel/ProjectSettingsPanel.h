#pragma once
#include "Engivix/Core.h"
#include <memory>

namespace Engivix::UI { class SWidget; }

namespace Engivix {
    class EditorUI;
    class ENG_EDITOR_CORE_API ProjectSettingsPanel {
    public:
        static void Show(EditorUI* editor); // Legacy dialog
        static void ShowInTab(EditorUI* editor); // Open as dock tab
    };

    class ENG_EDITOR_CORE_API EditorSettingsPanel {
    public:
        static void ShowInTab(EditorUI* editor);
    };
}
