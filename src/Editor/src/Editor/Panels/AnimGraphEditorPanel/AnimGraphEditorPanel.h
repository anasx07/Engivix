#pragma once
#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Animation/AnimGraph.h"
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

    class ENG_ANIM_GRAPH_EDITOR_API AnimGraphEditorPanel {
    public:
        struct State {
            std::string CurrentFilePath;
            Ref<Engivix::UI::Graph> AnimGraph;
            class EditorUI* Editor = nullptr;
            WeakRef<Engivix::UI::SGraphPanel> GraphPanel;
            Engivix::UI::AnimStateMachine StateMachine;
            Engivix::UI::Anim3DStateMachine StateMachine3D;
            bool IsDirty = false;
            WeakRef<Engivix::UI::SDockTab> DockTab;
            void MarkDirty();
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void SaveAnimGraph(std::shared_ptr<State> state);
        static void CloseAsset(const std::string& filePath);
        static void ClearActiveEditors();

        static std::unordered_map<std::string, std::shared_ptr<State>> s_ActiveEditors;
    };
}
