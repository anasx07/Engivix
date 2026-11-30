#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include <memory>
#include <string>
#include <nlohmann/json.hpp>

namespace Engivix::UI {
    class SWidget;
    struct FTreeNode;
}

namespace Engivix {
    class EditorUI;
    class IGUIWidget;

    class ENG_EDITOR_CORE_API UIEditorPanel {
    public:
        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void ShowInTab(EditorUI* editor); 
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void SaveAsset(EditorUI* editor);
        static void MarkDirty(EditorUI* editor);

        static Ref<IGUIWidget> ConvertToIGUI(Ref<Engivix::UI::FTreeNode> node);
        static Ref<Engivix::UI::FTreeNode> ConvertIGUIToNodes(const nlohmann::json& j);
    };

}
