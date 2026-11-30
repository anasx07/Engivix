#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintIR.h"
#include "Engivix/Core/BlueprintFiber.h"
#include "BlueprintCompiler.h"
#include "EngivixUI/Runtime/Undo/UndoStack.h"
#include <memory>
#include <string>
#include <unordered_map>
#include <filesystem>

namespace Engivix::UI {
    class SWidget;
    class Graph;
    struct GraphPin;
    class SGraphPanel;
    class SBox;
    class STextBlock;
    class STabView;
    class SDockTab;
    class SVectorInput;
}

namespace Engivix {
    class EditorUI;
    class Application;
    class SBlueprintPreview;

    class ENG_BLUEPRINT_EDITOR_API BlueprintEditorPanel {
    public:
        struct State {
            std::string CurrentFilePath;
            Ref<BlueprintAsset> CurrentBlueprint;
            Ref<Engivix::UI::Graph> BlueprintGraph;
            std::shared_ptr<CompiledBlueprintIR> DebugIR;
            std::shared_ptr<ExecutionContext> FiberContext;
            class EditorUI* Editor = nullptr;
            Ref<Engivix::UI::SBox> PropertiesContainer;
            Ref<Engivix::UI::SBox> VariablesContainer;
            Ref<SBlueprintPreview> PreviewWidget;

            // Reactive transform input handles for active component details
            WeakRef<Engivix::UI::SVectorInput> ActivePositionInput;
            WeakRef<Engivix::UI::SVectorInput> ActiveRotationInput;
            WeakRef<Engivix::UI::SVectorInput> ActiveScaleInput;

            // Per-editor-instance graph undo (not static — avoids cross-editor corruption)

            WeakRef<Engivix::UI::SGraphPanel> GraphPanel;

            // Debug state
            std::string ActiveDebugNode; // Currently executing node ID (highlighted in graph)
            WeakRef<Engivix::UI::GraphNode> SelectedNode;

            // UE5 Layout Extensions
            Ref<Engivix::UI::Graph> ConstructionGraph;
            Ref<Engivix::UI::SBox> ComponentsContainer;
            WeakRef<Engivix::UI::SGraphPanel> EventGraphPanel;
            WeakRef<Engivix::UI::SGraphPanel> ConstructionGraphPanel;

            // Variables & Functions extensions
            std::string SelectedVariableName;
            std::string SelectedLocalVariableName;
            std::string SelectedFunctionName;
            std::string SelectedComponentName;
            std::string MyBlueprintSearchQuery;
            std::vector<std::string> OpenFunctionNames;
            std::unordered_map<std::string, WeakRef<Engivix::UI::SGraphPanel>> FunctionGraphPanels;
            std::unordered_map<std::string, Ref<Engivix::UI::Graph>> FunctionGraphs;
            WeakRef<Engivix::UI::STabView> TabView;

            // Compile State & Console
            std::vector<CompileMessage> CompileMessages;
            Ref<Engivix::UI::SBox> CompilerResultsContainer;
            Ref<Engivix::UI::SBox> CompilerResultsTabContentWrapper;
            bool ShowCompilerErrors = true;
            bool ShowCompilerWarnings = true;
            bool ShowCompilerInfos = true;

            // Find Results extensions
            struct FindResult {
                std::string GraphName;
                std::string NodeId;
                std::string NodeTitle;
                std::string MatchType; // e.g. "Variable Read (Get)", "Variable Write (Set)", "Function Call"
            };
            std::vector<FindResult> FindResults;
            std::string LastSearchQuery;
            Ref<Engivix::UI::SBox> FindResultsContainer;
            WeakRef<Engivix::UI::STabView> BottomResultsTabView;

            // Drag-to-spawn temporary pin connection storage
            Engivix::UI::GraphPin* PendingConnectionPin = nullptr;

            // Blueprint Recipes extensions
            Ref<Engivix::UI::SBox> RecipesContainer;
            std::string RecipeSearchQuery;
            std::string SelectedRecipeCategory = "All";
            WeakRef<Engivix::UI::STabView> LeftBottomTabs;
            bool IsDirty = false;
            WeakRef<Engivix::UI::SDockTab> DockTab;
            void MarkDirty();
        };

        static Ref<Engivix::UI::SWidget> Build(EditorUI* editor);
        static void ShowInTab(EditorUI* editor);
        static void ShowInTab(std::shared_ptr<State> state, EditorUI* editor);
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void SaveBlueprint(std::shared_ptr<State> state);
        static void CloseAsset(const std::string& filePath);
        static void ClearActiveEditors();

        static Ref<Engivix::UI::SWidget> BuildComponentsPanel(const std::shared_ptr<State>& state);
        static Ref<Engivix::UI::SWidget> BuildMyBlueprintPanel(const std::shared_ptr<State>& state);
        static Ref<Engivix::UI::SWidget> BuildRecipesPanel(const std::shared_ptr<State>& state);
        static Ref<Engivix::UI::SWidget> BuildDetailsPanel(const std::shared_ptr<State>& state);
        static Ref<Engivix::UI::SWidget> BuildCompilerResultsPanel(const std::shared_ptr<State>& state);
        static Ref<Engivix::UI::SWidget> BuildBottomResultsPanel(const std::shared_ptr<State>& state);
        static Ref<Engivix::UI::SWidget> BuildFindResultsPanel(const std::shared_ptr<State>& state);
        static void OpenFunctionTab(const std::shared_ptr<State>& state, const std::string& funcName);
        static void CloseFunctionTab(const std::shared_ptr<State>& state, const std::string& funcName);
        static void RenameFunctionTab(const std::shared_ptr<State>& state, const std::string& oldName, const std::string& newName);
        static void RebuildFunctionTabsInPlace(const std::shared_ptr<State>& state);
        static void RunCompilation(const std::shared_ptr<State>& state);
        static void PropagateWildcards(Engivix::UI::Graph* graph);

        static void ExecuteRenameVariable(std::shared_ptr<State> state, const std::string& oldName, const std::string& newName);
        static void ExecuteDeleteVariable(std::shared_ptr<State> state, const BlueprintVariable& var);
        static void ExecuteRenameLocalVariable(std::shared_ptr<State> state, const std::string& funcName, const std::string& oldName, const std::string& newName);
        static void ExecuteDeleteLocalVariable(std::shared_ptr<State> state, const std::string& funcName, const BlueprintVariable& var);
        static void ExecuteRenameFunction(std::shared_ptr<State> state, const std::string& oldName, const std::string& newName);
        static void ExecuteDeleteFunction(std::shared_ptr<State> state, const BlueprintFunction& func);

        static State& GetState();

        static std::unordered_map<std::string, std::shared_ptr<State>> s_ActiveEditors;
    };

}
