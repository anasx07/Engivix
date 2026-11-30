#pragma once

#include "Engivix/Core.h"
#include <memory>
#include <string>
#include <functional>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {
    class EditorUI;
    class ENG_EDITOR_CORE_API MenuBarPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor, const std::string& projectPath, std::function<void()> onBackToWelcome);
    };
}
