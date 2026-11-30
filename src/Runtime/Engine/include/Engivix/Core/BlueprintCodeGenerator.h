#pragma once

#include "Engivix/Core.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include <string>
#include <unordered_set>

namespace Engivix {

    class ENGIVIX_API BlueprintCodeGenerator {
    public:
        // Programmatically generate a clean Lua script template from the active visual graph
        static std::string GenerateLua(Engivix::UI::Graph* graph, const std::string& className);

        // Programmatically generate a clean C++ script template/header from the active visual graph
        static std::string GenerateCpp(Engivix::UI::Graph* graph, const std::string& className);

    private:
        static std::string SanitizeIdentifier(const std::string& name);
        static std::string ResolveInputPinValue(Engivix::UI::GraphPin* pin, const std::string& lang);
        static std::string ResolveInputPinValue(Engivix::UI::GraphPin* pin, const std::string& lang, std::unordered_set<const Engivix::UI::GraphNode*>& visitedNodes, int depth = 0);
        static void GenerateExecutionChain(Engivix::UI::GraphNode* startNode, std::string& outCode, int indent, const std::string& lang);
        static void GenerateExecutionChain(Engivix::UI::GraphNode* startNode, std::string& outCode, int indent, const std::string& lang, std::unordered_set<const Engivix::UI::GraphNode*>& visitedExecNodes, int depth = 0);
    };

}
