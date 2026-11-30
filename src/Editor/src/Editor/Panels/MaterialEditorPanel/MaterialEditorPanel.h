#pragma once
#include "Engivix/Core.h"
#include "Engivix/Renderer/MaterialGraph.h"

#include <memory>
#include <string>
#include <functional>

namespace Engivix::UI {
    class SWidget;
    class Graph;
    class SGraphPanel;
    class STextBlock;
    class SLabel;
    class SGraphActionMenu;
    class SDockTab;
}

namespace Engivix {
    class EditorUI;
    class Application;
    class SMaterialPreview;

    class ENG_MATERIAL_EDITOR_API MaterialEditorPanel {
    public:


        struct State {
            std::string CurrentFilePath;
            Ref<MaterialAsset> CurrentMaterial;
            Ref<Engivix::UI::Graph> MaterialGraph;
            std::shared_ptr<MaterialGraphCompiler> Compiler;
            class EditorUI* Editor = nullptr;
            bool NeedsRecompile = false;
            std::string LastCompiledGLSL;
            std::string LastCompiledEXSH;
            
            // Stats
            int InstructionCount = 0;
            int TextureCount = 0;
            int SamplerCount = 0;

            Ref<Engivix::UI::SWidget> PropertiesContainer;
            Ref<SMaterialPreview> PreviewWidget;
            Ref<Engivix::UI::SWidget> PreviewToolbarContainer;

            // Graph panel reference for toolbar actions (Search button, etc.)
            WeakRef<Engivix::UI::SGraphPanel> GraphPanel;

            // Persistent Action Menu
            Ref<Engivix::UI::SGraphActionMenu> ActionMenu;

            bool IsDirty = false;
            bool InPropertyEdit = false;
            WeakRef<Engivix::UI::SDockTab> DockTab;

            void MarkDirty();

            // Per-editor-instance graph undo (not static — avoids cross-editor corruption)
            
        };

        static Ref<Engivix::UI::SWidget> Build(std::shared_ptr<State> state, EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void CompileMaterial(std::shared_ptr<State> state);
        static void SaveMaterial(std::shared_ptr<State> state);
        static void CloseAsset(const std::string& filePath);
        static void ClearActiveEditors();

        static std::unordered_map<std::string, std::shared_ptr<State>> s_ActiveEditors;
    };
}