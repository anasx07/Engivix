#include "Engivix/Core/GraphProcessor.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphLink.h"
#include "EngivixUI/Editor/GraphNodes/Core/Types/GraphTypes.h"

namespace Engivix {

    // ═══════════════════════════════════════════════════════════════
    //  IGraphProcessor default Validate
    // ═══════════════════════════════════════════════════════════════

    bool IGraphProcessor::Validate(Ref<Engivix::UI::Graph> graph, std::string& outError) {
        if (!graph) {
            outError = "Null graph";
            return false;
        }
        for (auto& node : graph->getNodes()) {
            if (!node) continue;
            if (node->nodeType.starts_with("event_")) {
                if (GraphTraversal::HasCycle(node.get())) {
                    outError = "Cycle detected from event node '" + node->title + "'";
                    return false;
                }
            }
        }
        return true;
    }

    // ═══════════════════════════════════════════════════════════════
    //  GraphTraversal
    // ═══════════════════════════════════════════════════════════════

    Engivix::UI::GraphNode* GraphTraversal::FindNextExecNode(Engivix::UI::GraphNode* from, const std::string& execPinName) {
        if (!from) return nullptr;
        auto* pin = from->findOutputPin(execPinName);
        if (!pin || pin->links.empty()) return nullptr;

        for (auto& link : pin->links) {
            if (link && link->endPin && link->endPin->node) {
                return link->endPin->node;
            }
        }
        return nullptr;
    }

    void GraphTraversal::TraverseExecutionInternal(Engivix::UI::GraphNode* node,
            std::unordered_set<std::string>& visited,
            std::vector<Engivix::UI::GraphNode*>& order) {
        constexpr size_t kMaxVisitedNodes = 4096;
        if (!node || visited.size() >= kMaxVisitedNodes) return;
        if (!visited.insert(node->id).second) return;
        order.push_back(node);

        for (auto& pin : node->outputPins) {
            if (pin && pin->type == Engivix::UI::PinType::Execution) {
                for (auto& link : pin->links) {
                    if (link && link->endPin && link->endPin->node) {
                        TraverseExecutionInternal(link->endPin->node, visited, order);
                    }
                }
            }
        }
    }

    void GraphTraversal::TraverseExecution(Engivix::UI::GraphNode* root, NodeVisitor visitor) {
        if (!root) return;
        std::unordered_set<std::string> visited;
        std::vector<Engivix::UI::GraphNode*> order;
        TraverseExecutionInternal(root, visited, order);

        for (auto* node : order) {
            if (!visitor(node)) break;
        }
    }

    Engivix::UI::GraphPin* GraphTraversal::ResolveInputSource(Engivix::UI::GraphPin* inputPin) {
        if (!inputPin) return nullptr;
        if (!inputPin->links.empty()) {
            auto& link = inputPin->links[0];
            if (link && link->startPin) return link->startPin;
        }
        return nullptr;
    }

    bool GraphTraversal::HasCycle(Engivix::UI::GraphNode* entryNode) {
        enum State { White, Gray, Black };
        std::unordered_map<std::string, State> states;

        constexpr int kMaxDfsDepth = 256;
        std::function<bool(Engivix::UI::GraphNode*, int)> dfs = [&](Engivix::UI::GraphNode* node, int depth) -> bool {
            if (!node || depth > kMaxDfsDepth) return false;
            auto& s = states[node->id];
            if (s == Gray) return true;
            if (s == Black) return false;
            s = Gray;

            for (auto& pin : node->outputPins) {
                if (pin && pin->type == Engivix::UI::PinType::Execution) {
                    for (auto& link : pin->links) {
                        if (link && link->endPin && link->endPin->node) {
                            if (dfs(link->endPin->node, depth + 1)) return true;
                        }
                    }
                }
            }

            s = Black;
            return false;
        };

        return dfs(entryNode, 0);
    }

    std::vector<Engivix::UI::GraphNode*> GraphTraversal::CollectReachableNodes(Engivix::UI::GraphNode* entryNode) {
        if (!entryNode) return {};
        std::unordered_set<std::string> visited;
        std::vector<Engivix::UI::GraphNode*> order;
        TraverseExecutionInternal(entryNode, visited, order);
        return order;
    }

}
