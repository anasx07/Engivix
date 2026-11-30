#pragma once

#include "GraphLink.h"
#include <string>
#include <vector>
#include <memory>
#include <glm/glm.hpp>
#include <sstream>
#include <iomanip>
#include <functional>

#include "Types/GraphTypes.h"
#include <nlohmann/json.hpp>

namespace Engivix::UI {

// Forward declarations
class GraphNode;
struct GraphLink;

/**
 * @brief Represents a connection point on a graph node
 */
struct GraphPin {
    std::string id;
    std::string name;
    PinDirection direction;
    PinType type;
    
    // Advanced Data
    PinContainerType containerType = PinContainerType::None;
    bool isSplit = false;
    bool isAdvanced = false;
    bool isEnabled = true;
    std::string subType; // Class or Struct name (e.g. "StaticMeshComponent")
    GraphPin* parentPin = nullptr;
    bool isSubPin = false;
    std::string m_parentPinId; // Temporary for loading phase

    // Owning Node
    GraphNode* node = nullptr;
    
    // Connections (Links)
    std::vector<Ref<GraphLink>> links;
    
    // Default value (if not connected)
    // Could use a variant or string representation
    std::string defaultValue;
    
    /**
     * @brief Gets the standardized color for a specific pin type
     */
    [[nodiscard]] static glm::vec4 getTypeColor(PinType t) {
        switch(t) {
            case PinType::Execution: return {1.0f, 1.0f, 1.0f, 1.0f}; // White
            case PinType::Boolean:   return {0.9f, 0.1f, 0.1f, 1.0f}; // Bright Red
            case PinType::Integer:   return {0.1f, 0.8f, 0.6f, 1.0f}; // Teal/Cyan
            case PinType::Float:     return {0.65f, 0.9f, 0.2f, 1.0f}; // Lime Green
            case PinType::String:    return {1.0f, 0.0f, 1.0f, 1.0f}; // Pink/Magenta
            case PinType::Vector2:   return {0.8f, 0.6f, 1.0f, 1.0f}; // Light Purple
            case PinType::Vector3:   return {1.0f, 0.8f, 0.1f, 1.0f}; // Yellow/Gold
            case PinType::Vector4:   return {1.0f, 0.6f, 0.0f, 1.0f}; // Orange
            case PinType::Color:     return {1.0f, 1.0f, 1.0f, 1.0f}; // White/Color
            case PinType::Object:    return {0.1f, 0.4f, 0.9f, 1.0f}; // Bright Blue
            case PinType::SoftObjectReference: return {0.2f, 0.2f, 0.8f, 1.0f}; // Dark Blue
            case PinType::Struct:    return {0.0f, 0.4f, 0.4f, 1.0f}; // Navy/Teal
            case PinType::Enum:      return {0.0f, 0.3f, 0.1f, 1.0f}; // Dark Green
            case PinType::Wildcard:  return {0.5f, 0.5f, 0.5f, 1.0f}; // Gray
            case PinType::Byte:      return {0.0f, 0.4f, 0.3f, 1.0f}; // Dark Teal
            case PinType::Double:    return {0.4f, 0.7f, 0.2f, 1.0f}; // Dark Lime Green
            case PinType::Name:      return {0.8f, 0.3f, 0.8f, 1.0f}; // Light Pink
            case PinType::Text:      return {0.9f, 0.4f, 0.6f, 1.0f}; // Salmon Pink
            case PinType::Rotator:   return {0.4f, 0.4f, 0.9f, 1.0f}; // Periwinkle Blue
            case PinType::Transform: return {0.9f, 0.3f, 0.0f, 1.0f}; // Dark Orange
            case PinType::Delegate:  return {1.0f, 0.2f, 0.2f, 1.0f}; // Red
            default: return {0.5f, 0.5f, 0.5f, 1.0f};
        }
    }

    /**
     * @brief Gets the human-readable display name for a specific pin type
     */
    [[nodiscard]] static std::string getTypeName(PinType t) {
        switch(t) {
            case PinType::Execution: return "Exec";
            case PinType::Boolean:   return "Boolean";
            case PinType::Integer:   return "Integer";
            case PinType::Float:     return "Float";
            case PinType::String:    return "String";
            case PinType::Vector2:   return "Vector2";
            case PinType::Vector3:   return "Vector3";
            case PinType::Vector4:   return "Vector4";
            case PinType::Color:     return "Color";
            case PinType::Object:    return "Object";
            case PinType::SoftObjectReference: return "Soft Object";
            case PinType::Struct:    return "Struct";
            case PinType::Enum:      return "Enum";
            case PinType::Wildcard:  return "Wildcard";
            case PinType::Byte:      return "Byte";
            case PinType::Double:    return "Double";
            case PinType::Name:      return "Name";
            case PinType::Text:      return "Text";
            case PinType::Rotator:   return "Rotator";
            case PinType::Transform: return "Transform";
            case PinType::Delegate:  return "Delegate";
            default: return "Unknown";
        }
    }

    /**
     * @brief Gets the auto-cast node type name between two types, or empty if no auto-cast is available
     */
    [[nodiscard]] static std::string getAutoCastNodeType(PinType src, PinType dst) {
        if (src == dst || src == PinType::Wildcard || dst == PinType::Wildcard) return "";

        auto isStringLike = [](PinType t) {
            return t == PinType::String || t == PinType::Name || t == PinType::Text;
        };

        if (isStringLike(dst)) {
            if (src == PinType::Integer || src == PinType::Float || src == PinType::Boolean || 
                src == PinType::Object || src == PinType::Vector2 || src == PinType::Vector3 || 
                src == PinType::Vector4 || src == PinType::Byte || src == PinType::Double) {
                return "cast_to_string";
            }
        } else if (dst == PinType::Float || dst == PinType::Double) {
            if (src == PinType::Integer || src == PinType::Byte || src == PinType::Boolean) {
                return "cast_to_float";
            }
        } else if (dst == PinType::Integer || dst == PinType::Byte) {
            if (src == PinType::Float || src == PinType::Double || src == PinType::Boolean) {
                return "cast_to_int";
            }
        } else if (dst == PinType::Boolean) {
            if (src == PinType::Integer || src == PinType::Float || src == PinType::Byte || src == PinType::Double || isStringLike(src)) {
                return "cast_to_bool";
            }
        } else if (dst == PinType::Vector3) {
            if (src == PinType::Object) {
                return "entity_get_location";
            } else if (src == PinType::Vector2) {
                return "vector2_to_vector3";
            }
        } else if (dst == PinType::Vector2) {
            if (src == PinType::Vector3) {
                return "vector3_to_vector2";
            }
        }
        return "";
    }

    [[nodiscard]] static bool canAutoCast(PinType src, PinType dst) {
        return !getAutoCastNodeType(src, dst).empty();
    }

    /**
     * @brief Checks if two pin types are compatible for a connection (from source a to destination b)
     */
    [[nodiscard]] static bool areTypesCompatible(
        PinType a, 
        PinType b, 
        PinContainerType containerA = PinContainerType::None, 
        PinContainerType containerB = PinContainerType::None) 
    {
        // 1. Execution pins can ONLY connect to Execution pins (never Wildcard, never data)
        if (a == PinType::Execution || b == PinType::Execution) {
            return (a == PinType::Execution && b == PinType::Execution &&
                    containerA == PinContainerType::None && containerB == PinContainerType::None);
        }

        // 2. Normalize and check container types (e.g. Array<Float> cannot connect to scalar Float)
        PinContainerType effContainerA = containerA;
        if (effContainerA == PinContainerType::None && a == PinType::Array) effContainerA = PinContainerType::Array;
        if (effContainerA == PinContainerType::None && a == PinType::Map) effContainerA = PinContainerType::Map;

        PinContainerType effContainerB = containerB;
        if (effContainerB == PinContainerType::None && b == PinType::Array) effContainerB = PinContainerType::Array;
        if (effContainerB == PinContainerType::None && b == PinType::Map) effContainerB = PinContainerType::Map;

        if (effContainerA != effContainerB) {
            return false;
        }

        // If both are containers (e.g. both Array or both Map)
        if (effContainerA != PinContainerType::None) {
            if (a == PinType::Wildcard || b == PinType::Wildcard || 
                a == PinType::Array || b == PinType::Array ||
                a == PinType::Map || b == PinType::Map) {
                return true;
            }
            return a == b;
        }

        // 3. Scalar types check
        if (a == b) return true;
        if (a == PinType::Wildcard || b == PinType::Wildcard) return true;
        
        // Allow implicit conversions between numeric/vector types (standard in material editors)
        auto isNumeric = [](PinType t) {
            return t == PinType::Float || t == PinType::Integer || t == PinType::Byte || t == PinType::Double ||
                   t == PinType::Vector2 || t == PinType::Vector3 || 
                   t == PinType::Vector4 || t == PinType::Color;
        };
        if (isNumeric(a) && isNumeric(b)) return true;
        
        // Allow string/name/text compatibility
        auto isStringLike = [](PinType t) {
            return t == PinType::String || t == PinType::Name || t == PinType::Text;
        };
        if (isStringLike(a) && isStringLike(b)) return true;

        // Allow directional implicit casting: scalar source (a) -> string destination (b)
        // (Do NOT allow String source -> Float/Object/numeric destination!)
        auto isCastableToString = [](PinType t) {
            return t == PinType::Float || t == PinType::Integer || t == PinType::Boolean ||
                   t == PinType::Byte || t == PinType::Double ||
                   t == PinType::Vector2 || t == PinType::Vector3 || t == PinType::Vector4 ||
                   t == PinType::Color || t == PinType::Object;
        };
        if (isCastableToString(a) && isStringLike(b)) {
            return true;
        }

        return false;
    }

    [[nodiscard]] static bool arePinsCompatible(const GraphPin* start, const GraphPin* end) {
        if (!start || !end) return false;
        return areTypesCompatible(start->type, end->type, start->containerType, end->containerType);
    }
    
    [[nodiscard]] bool isConnected() const { return !links.empty(); }
    [[nodiscard]] constexpr bool isInput() const noexcept { return direction == PinDirection::Input; }
    [[nodiscard]] constexpr bool isOutput() const noexcept { return direction == PinDirection::Output; }

    // --- Helpers for default values ---
    [[nodiscard]] float getDefaultAsFloat() const {
        try { return std::stof(defaultValue); } catch(...) { return 0.0f; }
    }

    [[nodiscard]] glm::vec4 getDefaultAsColor() const {
        std::string str = defaultValue;
        std::replace(str.begin(), str.end(), ',', ' ');
        std::stringstream ss(str);
        glm::vec4 color(0, 0, 0, 1);
        ss >> color.r >> color.g >> color.b >> color.a;
        return color;
    }

    void setDefaultFromFloat(float v) {
        defaultValue = std::to_string(v);
    }

    void setDefaultFromColor(const glm::vec4& c) {
        std::stringstream ss;
        ss << std::fixed << std::setprecision(4) << c.r << "," << c.g << "," << c.b << "," << c.a;
        defaultValue = ss.str();
    }

    [[nodiscard]] float getComponentDefault(size_t index) const {
        std::string str = defaultValue;
        std::replace(str.begin(), str.end(), ',', ' ');
        std::stringstream ss(str);
        std::vector<float> values;
        float val;
        while (ss >> val) {
            values.push_back(val);
        }
        if (index < values.size()) {
            return values[index];
        }
        if (type == PinType::Color && index == 3) {
            return 1.0f; // Alpha defaults to 1.0f
        }
        return 0.0f;
    }

    void syncParentDefaultFromSubPins();

    void syncSplitPins();

    virtual nlohmann::json toJson() const {
        nlohmann::json j;
        j["id"] = id;
        j["name"] = name;
        j["defaultValue"] = defaultValue;
        j["isAdvanced"] = isAdvanced;
        j["subType"] = subType;
        j["isSplit"] = isSplit;
        j["isSubPin"] = isSubPin;
        j["type"] = static_cast<int>(type);
        j["direction"] = static_cast<int>(direction);
        if (parentPin) j["parentPinId"] = parentPin->id;
        else if (!m_parentPinId.empty()) j["parentPinId"] = m_parentPinId;
        return j;
    }

    virtual void fromJson(const nlohmann::json& j) {
        id = j.value("id", id);
        name = j.value("name", name);
        defaultValue = j.value("defaultValue", defaultValue);
        isAdvanced = j.value("isAdvanced", isAdvanced);
        subType = j.value("subType", "");
        isSplit = j.value("isSplit", false);
        isSubPin = j.value("isSubPin", false);
        m_parentPinId = j.value("parentPinId", "");
        if (j.contains("type")) type = static_cast<PinType>(j["type"].get<int>());
        if (j.contains("direction")) direction = static_cast<PinDirection>(j["direction"].get<int>());
    }
};

} // namespace Engivix::UI
