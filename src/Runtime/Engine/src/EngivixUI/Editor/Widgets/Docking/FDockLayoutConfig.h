#pragma once

#include <string>
#include <vector>
#include <memory>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

    /**
     * @brief Strongly-typed data structure for serializing a Tab's state.
     */
    struct FTabConfig {
        std::string id;
        std::string title;
        std::string icon;
        bool pinned = false;
        bool active = false;

        // Compile-time reflection binding for precise JSON serialization
        NLOHMANN_DEFINE_TYPE_INTRUSIVE_WITH_DEFAULT(FTabConfig, id, title, icon, pinned, active)
    };

    /**
     * @brief Strongly-typed recursive data structure for serializing the DockTree layout.
     */
    struct FDockLayoutConfig {
        std::string splitType = "None"; // "None", "Left", "Right", "Top", "Bottom"
        float splitRatio = 0.5f;

        // Optional recursive children
        std::unique_ptr<FDockLayoutConfig> childA;
        std::unique_ptr<FDockLayoutConfig> childB;

        // Leaf items
        std::vector<FTabConfig> tabs;
    };

    // ADL Serialization bindings for recursive structural mapping
    inline void to_json(nlohmann::json& j, const FDockLayoutConfig& c) {
        j = nlohmann::json{
            {"splitType", c.splitType},
            {"splitRatio", c.splitRatio},
            {"tabs", c.tabs}
        };
        if (c.childA) j["childA"] = *c.childA;
        if (c.childB) j["childB"] = *c.childB;
    }

    inline void from_json(const nlohmann::json& j, FDockLayoutConfig& c) {
        c.splitType = j.value("splitType", "None");
        c.splitRatio = j.value("splitRatio", 0.5f);
        if (j.contains("tabs")) j.at("tabs").get_to(c.tabs);
        
        if (j.contains("childA") && !j["childA"].is_null()) {
            c.childA = std::make_unique<FDockLayoutConfig>(j.at("childA").get<FDockLayoutConfig>());
        }
        if (j.contains("childB") && !j["childB"].is_null()) {
            c.childB = std::make_unique<FDockLayoutConfig>(j.at("childB").get<FDockLayoutConfig>());
        }
    }

} // namespace Engivix::UI
