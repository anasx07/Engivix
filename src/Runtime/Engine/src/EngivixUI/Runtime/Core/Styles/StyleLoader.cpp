#include "EngivixUI/Runtime/Core/Styles/StyleLoader.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include "Core/Utilities/ColorUtils.h"
#include "EngivixUI/Runtime/Animation/Transition.h" // For _prop and FPropertyId
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

using json = nlohmann::json;

std::optional<StyleSheet> StyleLoader::loadFromFile(const std::string& path) {
    std::ifstream file(path); // Open in text mode as JSON is text
    if (!file.is_open()) {
        UILogger::error("StyleLoader: Failed to open file: {}", path);
        return std::nullopt;
    }

    std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    return loadFromString(content);
}

StyleSheet StyleLoader::loadFromString(const std::string& jsonContent) {
    StyleSheet sheet;
    try {
        json j = json::parse(jsonContent);
        if (!j.is_array()) {
            UILogger::error("StyleLoader: JSON root must be an array of rules.");
            return sheet;
        }

        for (const auto& jRule : j) {
            auto rule = parseRule(jRule);
            if (rule) {
                sheet.addRule(std::move(*rule));
            }
        }
    } catch (const std::exception& e) {
        UILogger::error("StyleLoader: JSON parse error: {}", e.what());
    }
    return sheet;
}

std::optional<StyleRule> StyleLoader::parseRule(const json& jRule) {
    if (!jRule.contains("selector") || !jRule.contains("declarations")) {
        return std::nullopt;
    }

    StyleRule rule;
    rule.selector = parseSelector(jRule["selector"].get<std::string>());

    const auto& decls = jRule["declarations"];
    for (auto& [propName, propValue] : decls.items()) {
        StyleValue val = parseValue(propName, propValue);
        if (!std::holds_alternative<std::monostate>(val)) {
            // Map CSS-like name to internal property ID
            // We use the same HashString logic as _prop
            rule.declarations.set(FPropertyId(FPropertyId::HashString(propName.c_str())), std::move(val));
        }
    }

    return rule;
}

StyleSelector StyleLoader::parseSelector(const std::string& selectorStr) {
    StyleSelector selector;
    std::string_view sv(selectorStr);

    // Split by spaces using C++20 ranges if available, or manual finding
    // For now, simpler std::string_view manual split to avoid heavy <ranges> dependency complexity if not fully supported
    std::vector<std::string_view> parts;
    size_t start = 0;
    size_t end = sv.find(' ');
    while (end != std::string_view::npos) {
        if (end > start) parts.push_back(sv.substr(start, end - start));
        start = end + 1;
        while (start < sv.size() && sv[start] == ' ') start++; // Skip multiple spaces
        end = sv.find(' ', start);
    }
    if (start < sv.size()) parts.push_back(sv.substr(start));

    auto parseSingle = [](std::string_view s) {
        StyleSelector sel;
        std::string current;
        char mode = 't'; // type (ignored for now), . class, # id, : pseudo

        auto flush = [&]() {
            if (current.empty()) return;
            if (mode == 't') { /* type selection not yet supported */ }
            else if (mode == '.') sel.classes.push_back(current);
            else if (mode == '#') sel.id = current;
            else if (mode == ':') {
                if (current == "hover") sel.pseudo = sel.pseudo | EStylePseudoClass::Hover;
                else if (current == "pressed") sel.pseudo = sel.pseudo | EStylePseudoClass::Pressed;
                else if (current == "focus") sel.pseudo = sel.pseudo | EStylePseudoClass::Focus;
                else if (current == "disabled") sel.pseudo = sel.pseudo | EStylePseudoClass::Disabled;
                else if (current == "visible") sel.pseudo = sel.pseudo | EStylePseudoClass::Visible;
            }
            current.clear();
        };

        for (char c : s) {
            if (c == '.' || c == '#' || c == ':') {
                flush();
                mode = c;
            } else {
                current += c;
            }
        }
        flush();
        return sel;
    };

    if (parts.empty()) return selector;

    if (parts.size() == 1) {
        return parseSingle(parts[0]);
    }

    // First part is root, subsequent are descendants
    // Note: Our StyleSelector structure currently expects the *last* part to be the match target
    // and predecessors to be parents? 
    // Wait, the existing code: 
    // for (const auto& p : parts) selector.descendants.push_back(parseSingle(p);
    // This seems to imply `selector` contains a list of selectors? 
    // Actually `StyleSelector` struct definition isn't fully visible but let's assume it supports holding a chain.
    
    // Existing logic was:
    // for (const auto& p : parts) selector.descendants.push_back(parseSingle(p));
    // Implementation:
    for (const auto& p : parts) {
        selector.descendants.push_back(parseSingle(p));
    }
    return selector;
}

StyleValue StyleLoader::parseValue(const std::string& propName, const json& j) {
    // Determine type based on property name or JSON type
    if (j.is_number()) {
        return j.get<float>();
    }
    
    if (j.is_string()) {
        std::string s = j.get<std::string>();
        if (s.empty()) return std::monostate{};
        
        // Color?
        if (s[0] == '#') {
            return hex(s);
        }
        
        return s;
    }

    if (j.is_boolean()) {
        return j.get<bool>();
    }

    if (j.is_array()) {
        // vec2, vec4, or FMargin
        if (j.size() == 2) {
            return glm::vec2(j[0].get<float>(), j[1].get<float>());
        }
        if (j.size() == 4) {
            // Could be vec4 (color) or Margin (l, t, r, b)
            // We'll treat as vec4 for now, or check prop name
            if (propName.find("padding") != std::string::npos || propName.find("margin") != std::string::npos) {
                return FMargin(j[3].get<float>(), j[0].get<float>(), j[1].get<float>(), j[2].get<float>()); // Unreal order? No, FMargin(l,t,r,b)
            }
            return glm::vec4(j[0].get<float>(), j[1].get<float>(), j[2].get<float>(), j[3].get<float>());
        }
    }

    if (j.is_object()) {
        // CornerSpec or Complex Fill?
        // For now, only CornerSpec
        if (j.contains("radius")) {
            return parseCornerSpec(j);
        }
    }

    return std::monostate{};
}

FMargin StyleLoader::parseMargin(const json& j) {
    if (j.is_number()) return FMargin(j.get<float>());
    if (j.is_array()) {
        if (j.size() == 2) return FMargin(j[0].get<float>(), j[1].get<float>());
        if (j.size() == 4) return FMargin(j[3].get<float>(), j[0].get<float>(), j[1].get<float>(), j[2].get<float>());
    }
    return FMargin(0);
}

CornerSpec StyleLoader::parseCornerSpec(const json& j) {
    CornerSpec spec;
    if (j.is_number()) {
        spec.uniform(j.get<float>());
    } else if (j.is_object()) {
        float r = j.value("radius", 0.0f);
        spec.uniform(r);
        // Specialized corners could be added here
    }
    return spec;
}

} // namespace Engivix::UI







