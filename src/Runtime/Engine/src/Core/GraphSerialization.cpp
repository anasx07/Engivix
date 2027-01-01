#include "Engivix/Core/GraphSerialization.h"
#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphNode.h"
#include "EngivixUI/Editor/GraphNodes/Core/GraphPin.h"

namespace Engivix {
namespace GraphSerialization {

    void SerializeGraph(nlohmann::json& j, const Engivix::UI::Graph* graph) {
        if (graph) j["Graph"] = graph->toJson();
    }

    bool DeserializeGraph(const nlohmann::json& j, Engivix::UI::Graph* graph,
                          const std::function<Ref<Engivix::UI::GraphNode>(const std::string&)>& nodeFactory) {
        if (!graph) return false;

        const nlohmann::json* graphJsonPtr = nullptr;
        if (j.contains("Graph") && j["Graph"].is_object()) {
            graphJsonPtr = &j["Graph"];
        } else if (j.is_object() && (j.contains("nodes") || j.contains("links"))) {
            graphJsonPtr = &j;
        } else {
            return false;
        }

        const auto& graphJson = *graphJsonPtr;
        graph->m_nodes.clear();
        graph->m_links.clear();

        try {
            if (graphJson.contains("nodes") && graphJson["nodes"].is_array()) {
                for (const auto& nodeJson : graphJson["nodes"]) {
                    if (!nodeJson.is_object()) continue;
                    std::string nodeType = nodeJson.value("type", "");
                    Ref<Engivix::UI::GraphNode> node = nullptr;
                    if (nodeFactory) {
                        node = nodeFactory(nodeType);
                    }
                    if (!node) {
                        node = CreateRef<Engivix::UI::GraphNode>(nodeJson.value("id", ""), nodeJson.value("title", ""));
                    }
                    if (node) {
                        node->fromJson(nodeJson);
                        graph->addNode(node);
                    }
                }
            }

            if (graphJson.contains("links") && graphJson["links"].is_array()) {
                for (const auto& linkJson : graphJson["links"]) {
                    if (!linkJson.is_object()) continue;
                    std::string startPinId = linkJson.value("startPin", "");
                    std::string endPinId = linkJson.value("endPin", "");
                    auto* startPin = graph->findPinById(startPinId);
                    auto* endPin = graph->findPinById(endPinId);
                    if (startPin && endPin) {
                        auto* link = graph->addLink(startPin, endPin);
                        if (link && linkJson.contains("id") && linkJson["id"].is_string()) {
                            std::string linkId = linkJson["id"].get<std::string>();
                            if (!linkId.empty()) link->id = linkId;
                        }
                    }
                }
            }
        } catch (const nlohmann::json::exception&) {
            return false;
        }

        return true;
    }

}

namespace UI {

    PinType GraphLink::getPinType() const noexcept {
        return startPin ? startPin->type : PinType::Execution;
    }

    nlohmann::json GraphLink::toJson() const {
        nlohmann::json j;
        j["id"] = id;
        if (startPin) j["startPin"] = startPin->id;
        if (endPin)   j["endPin"]   = endPin->id;
        j["color"] = { {"r", color.r}, {"g", color.g}, {"b", color.b}, {"a", color.a} };
        return j;
    }

}

}
