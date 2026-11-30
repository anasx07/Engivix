#pragma once

#include <vector>
#include <string>
#include <memory>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include "GraphNode.h"

namespace Engivix::UI {

/**
 * @brief Data for a single pasted node
 */
struct ClipboardNode {
    std::string id;
    std::string type;
    std::string title;
    glm::vec2 position;
    glm::vec4 color;
    std::string icon;
    bool isComment;
    bool isReroute;
    
    // Pin default values (optional, for stateful nodes)
    struct PinData {
        std::string id;
        std::string name;
        std::string defaultValue;
    };
    std::vector<PinData> inputs;
    std::vector<PinData> outputs;
};

/**
 * @brief Data for a connection between nodes in the clipboard
 */
struct ClipboardLink {
    std::string startNodeId;
    std::string startPinId;
    std::string endNodeId;
    std::string endPinId;
};

// Safe inline helper functions for JSON conversion to avoid ADL clashes
inline nlohmann::json Vec2ToJson(const glm::vec2& v) {
    return nlohmann::json{v.x, v.y};
}
inline glm::vec2 JsonToVec2(const nlohmann::json& j) {
    if (j.is_array() && j.size() >= 2) {
        return glm::vec2(j[0].get<float>(), j[1].get<float>());
    }
    return glm::vec2(0.0f);
}
inline nlohmann::json Vec4ToJson(const glm::vec4& v) {
    return nlohmann::json{v.x, v.y, v.z, v.w};
}
inline glm::vec4 JsonToVec4(const nlohmann::json& j) {
    if (j.is_array() && j.size() >= 4) {
        return glm::vec4(j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j[3].get<float>());
    }
    return glm::vec4(0.0f);
}

inline nlohmann::json ClipboardNodePinDataToJson(const ClipboardNode::PinData& p) {
    nlohmann::json j;
    j["id"] = p.id;
    j["name"] = p.name;
    j["defaultValue"] = p.defaultValue;
    return j;
}

inline ClipboardNode::PinData JsonToClipboardNodePinData(const nlohmann::json& j) {
    ClipboardNode::PinData p;
    p.id = j.value("id", "");
    p.name = j.value("name", "");
    p.defaultValue = j.value("defaultValue", "");
    return p;
}

inline nlohmann::json ClipboardNodeToJson(const ClipboardNode& n) {
    nlohmann::json j;
    j["id"] = n.id;
    j["type"] = n.type;
    j["title"] = n.title;
    j["position"] = Vec2ToJson(n.position);
    j["color"] = Vec4ToJson(n.color);
    j["icon"] = n.icon;
    j["isComment"] = n.isComment;
    j["isReroute"] = n.isReroute;
    
    nlohmann::json inputsArray = nlohmann::json::array();
    for (auto& inp : n.inputs) {
        inputsArray.push_back(ClipboardNodePinDataToJson(inp));
    }
    j["inputs"] = inputsArray;

    nlohmann::json outputsArray = nlohmann::json::array();
    for (auto& out : n.outputs) {
        outputsArray.push_back(ClipboardNodePinDataToJson(out));
    }
    j["outputs"] = outputsArray;
    
    return j;
}

inline ClipboardNode JsonToClipboardNode(const nlohmann::json& j) {
    ClipboardNode n;
    n.id = j.value("id", "");
    n.type = j.value("type", "");
    n.title = j.value("title", "");
    if (j.contains("position")) n.position = JsonToVec2(j["position"]);
    if (j.contains("color")) n.color = JsonToVec4(j["color"]);
    n.icon = j.value("icon", "");
    n.isComment = j.value("isComment", false);
    n.isReroute = j.value("isReroute", false);
    
    if (j.contains("inputs") && j["inputs"].is_array()) {
        for (auto& item : j["inputs"]) {
            n.inputs.push_back(JsonToClipboardNodePinData(item));
        }
    }
    if (j.contains("outputs") && j["outputs"].is_array()) {
        for (auto& item : j["outputs"]) {
            n.outputs.push_back(JsonToClipboardNodePinData(item));
        }
    }
    return n;
}

inline nlohmann::json ClipboardLinkToJson(const ClipboardLink& l) {
    nlohmann::json j;
    j["startNodeId"] = l.startNodeId;
    j["startPinId"] = l.startPinId;
    j["endNodeId"] = l.endNodeId;
    j["endPinId"] = l.endPinId;
    return j;
}

inline ClipboardLink JsonToClipboardLink(const nlohmann::json& j) {
    ClipboardLink l;
    l.startNodeId = j.value("startNodeId", "");
    l.startPinId = j.value("startPinId", "");
    l.endNodeId = j.value("endNodeId", "");
    l.endPinId = j.value("endPinId", "");
    return l;
}

/**
 * @brief GraphClipboard - Singleton to handle copy/paste data across editors
 */
class GraphClipboard {
public:
    static GraphClipboard& get() {
        static GraphClipboard instance;
        return instance;
    }

    void clear() {
        nodes.clear();
        links.clear();
    }

    bool isEmpty() const { return nodes.empty(); }

    std::string serialize() const {
        nlohmann::json j;
        nlohmann::json nodesArray = nlohmann::json::array();
        for (const auto& n : nodes) {
            nodesArray.push_back(ClipboardNodeToJson(n));
        }
        j["nodes"] = nodesArray;

        nlohmann::json linksArray = nlohmann::json::array();
        for (const auto& l : links) {
            linksArray.push_back(ClipboardLinkToJson(l));
        }
        j["links"] = linksArray;
        
        return j.dump();
    }

    bool deserialize(const std::string& jsonStr) {
        try {
            auto j = nlohmann::json::parse(jsonStr);
            clear();
            if (j.contains("nodes") && j["nodes"].is_array()) {
                for (const auto& item : j["nodes"]) {
                    nodes.push_back(JsonToClipboardNode(item));
                }
            }
            if (j.contains("links") && j["links"].is_array()) {
                for (const auto& item : j["links"]) {
                    links.push_back(JsonToClipboardLink(item));
                }
            }
            return true;
        } catch (...) {
            return false;
        }
    }

    std::vector<ClipboardNode> nodes;
    std::vector<ClipboardLink> links;

private:
    GraphClipboard() = default;
};

} // namespace Engivix::UI
