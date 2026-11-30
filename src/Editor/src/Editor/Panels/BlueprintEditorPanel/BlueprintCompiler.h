#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintIR.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"

#include <memory>
#include <vector>
#include <string>
namespace Engivix {

    struct CompileMessage {
        enum class Level {
            Info,
            Warning,
            Error
        };

        Level Severity = Level::Info;
        std::string NodeId;
        std::string Message;
    };

    class ENG_BLUEPRINT_EDITOR_API BlueprintCompiler {
    public:
        // Analyzes the graph, sets error/warning flags on nodes, and returns a list of messages.
        static std::vector<CompileMessage> Compile(Ref<Engivix::UI::Graph> graph);
        static std::vector<CompileMessage> Compile(const Engivix::UI::Graph* graph);

        // Compiles an Editor UI Graph into an Engine RuntimeGraph AST.
        static void CompileGraph(const Engivix::UI::Graph* uiGraph, RuntimeGraph* outRuntimeGraph);

        // Multi-Pass compilation from Editor UI Graph to Flat Indexed IR (Immutable IR swap on OK)
        static std::shared_ptr<CompiledBlueprintIR> CompileToIR(
            const Engivix::UI::Graph* uiGraph,
            const std::vector<BlueprintVariable>& variables,
            std::vector<CompileMessage>& outMessages
        );
        
        // Translates UI Pin data to RuntimePin data
        static void CompilePin(const Engivix::UI::GraphPin* uiPin, RuntimePin& outPin);

        // Utility to serialize the editor-only UI graph into JSON string for saving in Asset
        static std::string SerializeEditorGraph(const Engivix::UI::Graph* uiGraph);
    };

}
