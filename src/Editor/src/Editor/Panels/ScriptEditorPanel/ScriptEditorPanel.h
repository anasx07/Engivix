#pragma once
#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Widgets/Input/SCodeEditor.h"

#include <memory>
#include <string>
#include <unordered_map>

namespace Engivix {
    class EditorUI;

    class ENG_EDITOR_CORE_API ScriptEditorPanel {
    public:
        struct State {
            std::string CurrentFilePath;
            Ref<Engivix::UI::SCodeEditor> CodeEditor;
            class EditorUI* Editor = nullptr;
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void SaveScript(std::shared_ptr<State> state);
        static void CloseAsset(const std::string& filePath);
        static void ClearActiveEditors();

        static std::unordered_map<std::string, std::shared_ptr<State>> s_ActiveEditors;
    };
}
