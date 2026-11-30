#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include <memory>
#include <string>
#include <unordered_map>

namespace Engivix::UI {
    class SWidget;
    class Graph;
    class SGraphPanel;
    class SDockTab;
}

namespace Engivix {
    class EditorUI;

    class ENG_BEHAVIOR_TREE_EDITOR_API BehaviorTreeEditorPanel {
    public:
        struct State {
            std::string CurrentFilePath;
            Ref<Engivix::UI::Graph> BTGraph;
            class EditorUI* Editor = nullptr;
            WeakRef<Engivix::UI::SGraphPanel> GraphPanel;
            bool IsDirty = false;
            WeakRef<Engivix::UI::SDockTab> DockTab;
            void MarkDirty();
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void SaveBehaviorTree(std::shared_ptr<State> state);
        static void CloseAsset(const std::string& filePath);
        static void ClearActiveEditors();

        static std::unordered_map<std::string, std::shared_ptr<State>> s_ActiveEditors;
    };
}
