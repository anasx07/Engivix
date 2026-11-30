#pragma once

#include "Engivix/Core.h"
#include <memory>
#include <string>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {
    class EditorUI;

    class ENG_EDITOR_CORE_API WorldSettingsPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void Refresh(EditorUI* editor);
        static void RefreshInternal(EditorUI* editor);

        static const std::string& GetFilter();
        static void SetFilter(const std::string& filter);
    };
}
