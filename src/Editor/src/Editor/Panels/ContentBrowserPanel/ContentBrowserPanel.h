#pragma once

#include "Engivix/Core.h"
#include <memory>
#include <string>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix {
    class EditorUI;
    class ENG_EDITOR_CORE_API ContentBrowserPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor, const std::string& projectPath);
        static void ShowInTab(EditorUI* editor);
        static void GenerateBlueprintThumbnail(const std::string& bpPath, const std::string& pngPath);
    };
}
