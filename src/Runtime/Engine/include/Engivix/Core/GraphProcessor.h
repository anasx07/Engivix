#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include <functional>
#include <string>
#include <vector>
#include <unordered_set>
#include <algorithm>

// Forward declarations from EngivixUI graph library
namespace Engivix::UI {
    class Graph;
    class GraphNode;
    struct GraphPin;
    struct GraphLink;
}

namespace Engivix {

    // ────────────────────────────────────────────────────────────
    //  GraphTraversal — shared engine for walking node graphs.
    //  Used by both MaterialCompiler and BlueprintIR.
    // ────────────────────────────────────────────────────────────

    class ENGIVIX_API GraphTraversal {
    public:
        // Visitor callback: return true to continue, false to stop traversal
        using NodeVisitor = std::function<bool(Engivix::UI::GraphNode*)>;

        // Follow a specific output execution pin to find the next node.
        static Engivix::UI::GraphNode* FindNextExecNode(Engivix::UI::GraphNode* from, const std::string& execPinName);

        // Walk the graph starting from a root node, following execution pins
        // in topological order. Calls visitor for each visited node.
        static void TraverseExecution(Engivix::UI::GraphNode* root, NodeVisitor visitor);

        // Walk backward from a data pin to resolve its source (connected pin or default).
        // Returns nullptr if unresolvable.
        static Engivix::UI::GraphPin* ResolveInputSource(Engivix::UI::GraphPin* inputPin);

        // Detect cycles in execution flow. Returns true if a cycle is found.
        static bool HasCycle(Engivix::UI::GraphNode* entryNode);

        // Collect all nodes reachable from an entry node via execution pins.
        static std::vector<Engivix::UI::GraphNode*> CollectReachableNodes(Engivix::UI::GraphNode* entryNode);

    private:
        static void TraverseExecutionInternal(Engivix::UI::GraphNode* node,
            std::unordered_set<std::string>& visited,
            std::vector<Engivix::UI::GraphNode*>& order);
    };

    // ────────────────────────────────────────────────────────────
    //  IGraphProcessor — interface for graph processing backends.
    //  Both MaterialCompiler and BlueprintIRBuilder implement this.
    // ────────────────────────────────────────────────────────────

    class IGraphProcessor {
    public:
        virtual ~IGraphProcessor() = default;

        // Process a full graph. Returns true on success.
        virtual bool Process(Ref<Engivix::UI::Graph> graph) = 0;

        // Validate the graph. Returns true if valid, sets error message on failure.
        // Override in derived classes for domain-specific validation.
        virtual bool Validate(Ref<Engivix::UI::Graph> graph, std::string& outError);

        virtual const char* GetProcessorName() const = 0;
    };

}
