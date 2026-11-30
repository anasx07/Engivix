#pragma once
#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include <memory>
#include <string>

namespace Engivix {
    class EditorUI;

    class ENG_EDITOR_CORE_API SkyBuilderPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void ShowInTab(EditorUI* editor);
    };
}