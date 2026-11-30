#pragma once
#include "Engivix/Core.h"
#include <memory>

namespace Engivix::UI { class SWidget; }

namespace Engivix {
    class EditorUI;
    class HistoryPanel {
    public:
        static void ShowInTab(EditorUI* editor);
    };
}
