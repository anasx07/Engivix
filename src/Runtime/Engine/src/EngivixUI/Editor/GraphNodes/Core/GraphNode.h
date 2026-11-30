#pragma once
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <glm/glm.hpp>
#include <concepts>
#include <nlohmann/json.hpp>
#include "GraphPin.h"

namespace Engivix::UI {

class GraphNode : public RefCounted {
public:
    using Ptr = Ref<GraphNode>;

    GraphNode() = default;
    GraphNode(const std::string& nodeId, const std::string& nodeTitle) 
        : id(nodeId), title(nodeTitle) {}

    GraphNode(const GraphNode& other)
        : id(other.id), title(other.title), nodeType(other.nodeType), position(other.position),
          size(other.size), color(other.color), isComment(other.isComment), isReroute(other.isReroute),
          isPure(other.isPure), isDevelopmentOnly(other.isDevelopmentOnly), isExpanded(other.isExpanded),
          hasBreakpoint(other.hasBreakpoint), isActiveDebug(other.isActiveDebug), icon(other.icon),
          variableId(other.variableId), properties(other.properties), hasError(other.hasError),
          hasWarning(other.hasWarning), errorMessage(other.errorMessage), inputPins(other.inputPins),
          outputPins(other.outputPins) {}

    GraphNode(GraphNode&& other) noexcept
        : id(std::move(other.id)), title(std::move(other.title)), nodeType(std::move(other.nodeType)),
          position(other.position), size(other.size), color(other.color), isComment(other.isComment),
          isReroute(other.isReroute), isPure(other.isPure), isDevelopmentOnly(other.isDevelopmentOnly),
          isExpanded(other.isExpanded), hasBreakpoint(other.hasBreakpoint), isActiveDebug(other.isActiveDebug),
          icon(std::move(other.icon)), variableId(std::move(other.variableId)),
          properties(std::move(other.properties)), hasError(other.hasError),
          hasWarning(other.hasWarning), errorMessage(std::move(other.errorMessage)),
          inputPins(std::move(other.inputPins)), outputPins(std::move(other.outputPins)) {}

    GraphNode& operator=(const GraphNode& other) {
        if (this != &other) {
            id = other.id;
            title = other.title;
            nodeType = other.nodeType;
            position = other.position;
            size = other.size;
            color = other.color;
            isComment = other.isComment;
            isReroute = other.isReroute;
            isPure = other.isPure;
            isDevelopmentOnly = other.isDevelopmentOnly;
            isExpanded = other.isExpanded;
            hasBreakpoint = other.hasBreakpoint;
            isActiveDebug = other.isActiveDebug;
            icon = other.icon;
            variableId = other.variableId;
            properties = other.properties;
            hasError = other.hasError;
            hasWarning = other.hasWarning;
            errorMessage = other.errorMessage;
            inputPins = other.inputPins;
            outputPins = other.outputPins;
        }
        return *this;
    }

    GraphNode& operator=(GraphNode&& other) noexcept {
        if (this != &other) {
            id = std::move(other.id);
            title = std::move(other.title);
            nodeType = std::move(other.nodeType);
            position = other.position;
            size = other.size;
            color = other.color;
            isComment = other.isComment;
            isReroute = other.isReroute;
            isPure = other.isPure;
            isDevelopmentOnly = other.isDevelopmentOnly;
            isExpanded = other.isExpanded;
            hasBreakpoint = other.hasBreakpoint;
            isActiveDebug = other.isActiveDebug;
            icon = std::move(other.icon);
            variableId = std::move(other.variableId);
            properties = std::move(other.properties);
            hasError = other.hasError;
            hasWarning = other.hasWarning;
            errorMessage = std::move(other.errorMessage);
            inputPins = std::move(other.inputPins);
            outputPins = std::move(other.outputPins);
        }
        return *this;
    }
        
    virtual ~GraphNode() = default;

    // Fluent Builder Pattern
    GraphNode& withPosition(const glm::vec2& pos) { position = pos; return *this; }
    GraphNode& withColor(const glm::vec4& col) { color = col; return *this; }
    GraphNode& withNodeType(std::string_view type) { nodeType = std::string(type); return *this; }
    GraphNode& asComment(bool val = true) { isComment = val; return *this; }
    GraphNode& asReroute(bool val = true) { isReroute = val; return *this; }
    GraphNode& withIcon(std::string_view ico) { icon = std::string(ico); return *this; }
    
    // Properties
    std::string id;
    std::string title;
    std::string nodeType; // Type identifier for factory creation (e.g. "Math.Add")
    glm::vec2 position = {0.0f, 0.0f};
    glm::vec2 size = {0.0f, 0.0f}; // Optional: for resizable nodes (Comments)
    glm::vec4 color = {0.2f, 0.2f, 0.2f, 1.0f}; // Header color
    bool isComment = false;
    bool isReroute = false;
    bool isPure = false;
    bool isDevelopmentOnly = false;
    bool isExpanded = false;
    bool hasBreakpoint = false;
    bool isActiveDebug = false;
    std::string icon; // Optional icon in header (e.g. "f" for functions)
    std::string variableId; // Reference to unique variable ID
    std::unordered_map<std::string, std::string> properties; // Key-value node properties (e.g. "VarName")
    std::unordered_map<std::string, std::string>& Properties = properties;
    
    bool hasError = false;
    bool hasWarning = false;
    std::string errorMessage;
    
    // Pins
    std::vector<std::shared_ptr<GraphPin>> inputPins;
    std::vector<std::shared_ptr<GraphPin>> outputPins;
    
    // Helpers
    GraphPin* addInputPin(const std::string& name, PinType type) {
        auto pin = std::make_shared<GraphPin>();
        pin->id = id + "_in_" + std::to_string(inputPins.size());
        pin->name = name;
        pin->direction = PinDirection::Input;
        pin->type = type;
        pin->node = this;
        inputPins.push_back(pin);
        return pin.get();
    }
    
    GraphPin* addOutputPin(const std::string& name, PinType type) {
        auto pin = std::make_shared<GraphPin>();
        pin->id = id + "_out_" + std::to_string(outputPins.size());
        pin->name = name;
        pin->direction = PinDirection::Output;
        pin->type = type;
        pin->node = this;
        outputPins.push_back(pin);
        return pin.get();
    }
    
    virtual GraphPin* findPin(const std::string& pinId) {
        for (auto& p : inputPins) if (p->id == pinId) return p.get();
        for (auto& p : outputPins) if (p->id == pinId) return p.get();
        return nullptr;
    }

    [[nodiscard]] GraphPin* findInputPin(const std::string& name) {
        for (auto& p : inputPins) if (p->name == name) return p.get();
        return nullptr;
    }

    [[nodiscard]] GraphPin* findOutputPin(const std::string& name) {
        for (auto& p : outputPins) if (p->name == name) return p.get();
        return nullptr;
    }

    // Accessors
    [[nodiscard]] std::size_t getInputPinCount() const noexcept { return inputPins.size(); }
    [[nodiscard]] std::size_t getOutputPinCount() const noexcept { return outputPins.size(); }
    [[nodiscard]] std::size_t getTotalPinCount() const noexcept { return inputPins.size() + outputPins.size(); }

    // Pin iteration utilities
    template<std::invocable<const GraphPin&> Fn>
    void forEachInputPin(Fn&& fn) const { for (const auto& p : inputPins) fn(*p); }
    
    template<std::invocable<const GraphPin&> Fn>
    void forEachOutputPin(Fn&& fn) const { for (const auto& p : outputPins) fn(*p); }

    template<std::invocable<const GraphPin&> Fn>
    void forEachPin(Fn&& fn) const { 
        for (const auto& p : inputPins) fn(*p); 
        for (const auto& p : outputPins) fn(*p); 
    }

    // Advanced: Color Preview for nodes like Vectors/Colors in Unreal
    [[nodiscard]] virtual bool hasColorPreview() const { return false; }
    [[nodiscard]] virtual glm::vec4 getColorPreview() const { return {0, 0, 0, 1}; }
    virtual void onColorPreviewChanged(const glm::vec4& /*newColor*/) {}

    // Serialization
    virtual nlohmann::json toJson() const {
        nlohmann::json j;
        j["id"] = id;
        j["title"] = title;
        j["type"] = nodeType;
        j["pos"] = { {"x", position.x}, {"y", position.y} };
        j["color"] = { {"r", color.r}, {"g", color.g}, {"b", color.b}, {"a", color.a} };
        j["flags"] = {
            {"isComment", isComment},
            {"isReroute", isReroute},
            {"isPure", isPure},
            {"isDev", isDevelopmentOnly},
            {"isExpanded", isExpanded},
            {"hasBreakpoint", hasBreakpoint}
        };
        
        if (isComment) j["size"] = { {"x", size.x}, {"y", size.y} };
        if (!icon.empty()) j["icon"] = icon;
        if (!variableId.empty()) j["variableId"] = variableId;
        if (!properties.empty()) j["properties"] = properties;

        // Serialize pins (primarily for their default values)
        j["inputPins"] = nlohmann::json::array();
        for (const auto& pin : inputPins) j["inputPins"].push_back(pin->toJson());
        
        j["outputPins"] = nlohmann::json::array();
        for (const auto& pin : outputPins) j["outputPins"].push_back(pin->toJson());

        return j;
    }

    virtual void fromJson(const nlohmann::json& j) {
        std::string oldId = id;
        id = j.value("id", id);
        title = j.value("title", title);
        nodeType = j.value("type", nodeType);
        variableId = j.value("variableId", "");
        if (j.contains("properties") && j["properties"].is_object()) {
            properties = j["properties"].get<std::unordered_map<std::string, std::string>>();
        } else if (j.contains("Properties") && j["Properties"].is_object()) {
            properties = j["Properties"].get<std::unordered_map<std::string, std::string>>();
        }
        
        // If the node ID changed and we have pre-existing pins (e.g. from nodeFactory),
        // update their ID prefixes to match the new node ID.
        if (!oldId.empty() && oldId != id) {
            for (auto& p : inputPins) {
                if (p->id.starts_with(oldId)) {
                    p->id = id + p->id.substr(oldId.length());
                }
            }
            for (auto& p : outputPins) {
                if (p->id.starts_with(oldId)) {
                    p->id = id + p->id.substr(oldId.length());
                }
            }
        }

        if (j.contains("pos")) {
            position.x = j["pos"].value("x", position.x);
            position.y = j["pos"].value("y", position.y);
        } else {
            if (j.contains("pos_x")) position.x = j["pos_x"].get<float>();
            if (j.contains("pos_y")) position.y = j["pos_y"].get<float>();
        }

        if (j.contains("color")) {
            color.r = j["color"].value("r", color.r);
            color.g = j["color"].value("g", color.g);
            color.b = j["color"].value("b", color.b);
            color.a = j["color"].value("a", color.a);
        }

        if (j.contains("flags")) {
            const auto& f = j["flags"];
            isComment = f.value("isComment", isComment);
            isReroute = f.value("isReroute", isReroute);
            isPure = f.value("isPure", isPure);
            isDevelopmentOnly = f.value("isDev", isDevelopmentOnly);
            isExpanded = f.value("isExpanded", isExpanded);
            hasBreakpoint = f.value("hasBreakpoint", hasBreakpoint);
        }

        if (isComment && j.contains("size")) {
            size.x = j["size"].value("x", size.x);
            size.y = j["size"].value("y", size.y);
        }

        icon = j.value("icon", icon);

        // Helper lambda to match and deserialize pin arrays (inputs or outputs)
        auto deserializePinArray = [&](const std::string& key, std::vector<std::shared_ptr<GraphPin>>& pins, PinDirection dir) {
            if (!j.contains(key) || !j[key].is_array()) return;
            const auto& pinArray = j[key];

            std::unordered_set<GraphPin*> matchedPins;

            // Pass 1: Match and deserialize main pins (isSubPin == false)
            for (const auto& pinJson : pinArray) {
                if (pinJson.value("isSubPin", false)) continue;

                std::string savedPinId = pinJson.value("id", "");
                std::string savedPinName = pinJson.value("name", "");

                std::shared_ptr<GraphPin> targetPin = nullptr;

                // 1a. Try to match by saved pin ID
                if (!savedPinId.empty()) {
                    for (const auto& p : pins) {
                        if (!p->isSubPin && matchedPins.count(p.get()) == 0 && p->id == savedPinId) {
                            targetPin = p;
                            break;
                        }
                    }
                }

                // 1b. Try to match by pin name
                if (!targetPin && !savedPinName.empty()) {
                    for (const auto& p : pins) {
                        if (!p->isSubPin && matchedPins.count(p.get()) == 0 && p->name == savedPinName) {
                            targetPin = p;
                            break;
                        }
                    }
                }

                // 1c. Try to match by position among unmatched main pins
                if (!targetPin) {
                    for (const auto& p : pins) {
                        if (!p->isSubPin && matchedPins.count(p.get()) == 0) {
                            targetPin = p;
                            break;
                        }
                    }
                }

                // 1d. If not found, dynamically create the pin
                if (!targetPin) {
                    PinType pType = pinJson.contains("type") ? static_cast<PinType>(pinJson["type"].get<int>()) : PinType::Wildcard;
                    targetPin = std::make_shared<GraphPin>();
                    targetPin->node = this;
                    targetPin->direction = dir;
                    targetPin->type = pType;
                    pins.push_back(targetPin);
                }

                matchedPins.insert(targetPin.get());

                if (!savedPinId.empty()) {
                    targetPin->id = savedPinId;
                }
                targetPin->fromJson(pinJson);

                // If this pin is split, populate its sub-pins
                if (targetPin->isSplit) {
                    targetPin->syncSplitPins();
                }
            }

            // Pass 2: Match and deserialize sub-pins (isSubPin == true)
            for (const auto& pinJson : pinArray) {
                if (!pinJson.value("isSubPin", false)) continue;

                std::string savedPinId = pinJson.value("id", "");
                std::string savedPinName = pinJson.value("name", "");
                std::string parentPinId = pinJson.value("parentPinId", "");

                std::shared_ptr<GraphPin> targetSubPin = nullptr;

                // 2a. Match by exact ID
                if (!savedPinId.empty()) {
                    for (const auto& p : pins) {
                        if (p->isSubPin && matchedPins.count(p.get()) == 0 && p->id == savedPinId) {
                            targetSubPin = p;
                            break;
                        }
                    }
                }

                // 2b. Match by parent + name
                if (!targetSubPin) {
                    for (const auto& p : pins) {
                        if (p->isSubPin && matchedPins.count(p.get()) == 0 && p->name == savedPinName) {
                            if ((p->parentPin && p->parentPin->id == parentPinId) || p->m_parentPinId == parentPinId) {
                                targetSubPin = p;
                                break;
                            }
                        }
                    }
                }

                // 2c. Fallback: create dynamically if missing
                if (!targetSubPin) {
                    targetSubPin = std::make_shared<GraphPin>();
                    targetSubPin->node = this;
                    targetSubPin->direction = dir;
                    targetSubPin->type = PinType::Float;
                    targetSubPin->isSubPin = true;
                    pins.push_back(targetSubPin);
                }

                matchedPins.insert(targetSubPin.get());

                if (!savedPinId.empty()) {
                    targetSubPin->id = savedPinId;
                }
                targetSubPin->fromJson(pinJson);
            }
        };

        deserializePinArray("inputPins", inputPins, PinDirection::Input);
        if (!j.contains("inputPins") && j.contains("inputs")) {
            deserializePinArray("inputs", inputPins, PinDirection::Input);
        }
        deserializePinArray("outputPins", outputPins, PinDirection::Output);
        if (!j.contains("outputPins") && j.contains("outputs")) {
            deserializePinArray("outputs", outputPins, PinDirection::Output);
        }

        // Third pass: link parentPin pointers
        auto linkParentPins = [&](auto& pins) {
            for (auto& p : pins) {
                if (!p->m_parentPinId.empty()) {
                    p->parentPin = findPin(p->m_parentPinId);
                }
            }
        };
        linkParentPins(inputPins);
        linkParentPins(outputPins);
    }
};

inline void GraphPin::syncSplitPins() {
    if (!node) return;
    auto& pins = direction == PinDirection::Input ? node->inputPins : node->outputPins;
    
    if (isSplit) {
        auto it = std::find_if(pins.begin(), pins.end(), [this](const auto& p) { return p.get() == this; });
        if (it != pins.end()) {
            std::vector<std::string> comps;
            if (type == PinType::Vector2) comps = {"X", "Y"};
            else if (type == PinType::Vector3) comps = {"X", "Y", "Z"};
            else if (type == PinType::Vector4) comps = {"X", "Y", "Z", "W"};
            else if (type == PinType::Color) comps = {"R", "G", "B", "A"};

            size_t index = std::distance(pins.begin(), it);
            bool alreadyCreated = false;
            if (index + comps.size() < pins.size()) {
                alreadyCreated = true;
                for (size_t i = 0; i < comps.size(); ++i) {
                    if (pins[index + 1 + i]->parentPin != this) {
                        alreadyCreated = false;
                        break;
                    }
                }
            }
            
            if (!alreadyCreated) {
                for (size_t i = 0; i < comps.size(); ++i) {
                    auto sub = std::make_shared<GraphPin>();
                    sub->id = id + "_" + comps[i];
                    sub->name = comps[i];
                    sub->direction = direction;
                    sub->type = PinType::Float;
                    sub->parentPin = this;
                    sub->isSubPin = true;
                    sub->node = node;
                    sub->defaultValue = std::to_string(getComponentDefault(i));
                    pins.insert(pins.begin() + index + 1 + i, sub);
                }
            }
        }
    } else {
        auto newEnd = std::remove_if(pins.begin(), pins.end(), [this](const auto& p) {
            return p->parentPin == this;
        });
        pins.erase(newEnd, pins.end());
    }
}

inline void GraphPin::syncParentDefaultFromSubPins() {
    if (!isSplit || !node) return;
    auto& pins = direction == PinDirection::Input ? node->inputPins : node->outputPins;
    std::vector<std::string> subValues;
    for (auto& p : pins) {
        if (p->parentPin == this) {
            subValues.push_back(p->defaultValue.empty() ? "0" : p->defaultValue);
        }
    }
    if (!subValues.empty()) {
        std::stringstream ss;
        for (size_t i = 0; i < subValues.size(); ++i) {
            if (i > 0) ss << ",";
            ss << subValues[i];
        }
        defaultValue = ss.str();
    }
}

} // namespace Engivix::UI
