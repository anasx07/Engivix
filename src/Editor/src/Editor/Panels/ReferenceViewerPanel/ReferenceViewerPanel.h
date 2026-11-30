#pragma once

#include "Engivix/Core.h"

#include "Editor/EditorUI.h"
#include "Engivix/Core/AssetManager.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include <string>
#include <memory>

namespace Engivix {

    class ENG_EDITOR_CORE_API ReferenceViewerPanel {
    public:
        struct State {
            std::string CurrentFilePath;
            AssetHandle CurrentAssetHandle = 0;
            EditorUI* Editor = nullptr;
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
    };

}
