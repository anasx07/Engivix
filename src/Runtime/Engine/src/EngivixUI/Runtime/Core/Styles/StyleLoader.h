#pragma once

#include "Engivix/Core.h"

#include <string>
#include <vector>
#include <memory>
#include <optional>
#include <nlohmann/json.hpp>

#include "EngivixUI/Runtime/Core/Styles/StyleSheet.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"

namespace Engivix::UI {

/**
 * @brief StyleLoader - Parses .cwgstyle (JSON) files into Engivix::UI::StyleSheet objects.
 * 
 * This enables CSS-like declarative styling for the EngivixUI framework.
 */
class ENG_UI_CORE_API StyleLoader {
public:
    /**
     * @brief Loads a stylesheet from a JSON file.
     * @param path Path to the .cwgstyle file.
     * @return A unique_ptr to the loaded StyleSheet, or nullopt on error.
     */
    static std::optional<StyleSheet> loadFromFile(const std::string& path);

    /**
     * @brief Loads a stylesheet from a JSON string.
     * @param jsonContent The JSON content string.
     * @return A loaded StyleSheet.
     */
    static StyleSheet loadFromString(const std::string& jsonContent);

private:
    /**
     * @brief Parses a single style rule from a JSON object.
     */
    static std::optional<StyleRule> parseRule(const nlohmann::json& jRule);

    /**
     * @brief Parses a selector string (e.g., ".my-class:hover") into a StyleSelector.
     */
    static StyleSelector parseSelector(const std::string& selectorStr);

    /**
     * @brief Parses a style value from JSON based on property type.
     */
    static StyleValue parseValue(const std::string& propName, const nlohmann::json& jValue);

    // Helpers for specific types
    static glm::vec4 parseColor(const nlohmann::json& j);
    static FMargin parseMargin(const nlohmann::json& j);
    static CornerSpec parseCornerSpec(const nlohmann::json& j);
};

} // namespace Engivix::UI


