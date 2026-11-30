#pragma once

#include "Engivix/Core.h"

#include "Editor/EditorUI.h"
#include "Engivix/Core/AssetManager.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include <string>
#include <memory>
#include <vector>

namespace Engivix {

    class ENG_EDITOR_CORE_API AssetGarbageCollectorPanel {
    public:
        struct State {
            EditorUI* Editor = nullptr;
            std::vector<std::string> OrphanAssets;
            std::vector<std::pair<std::string, std::string>> BrokenReferences; // <AssetPath, MissingPath>
            bool IsScanning = false;
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(EditorUI* editor);
        static void RunScan(std::shared_ptr<State> state);
    };

}
