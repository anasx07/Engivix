#pragma once

#include "Engivix/Core.h"
#include <memory>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {
    class EditorUI;

    class ENG_EDITOR_CORE_API OutlinerPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void Refresh(EditorUI* editor);
        static void SyncSelection(EditorUI* editor);
    };
}
