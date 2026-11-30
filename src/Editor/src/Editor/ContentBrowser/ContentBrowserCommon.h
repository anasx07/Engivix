#pragma once

#include <string>
#include <glm/vec4.hpp>

namespace Engivix::UI::ContentBrowser {

namespace Extensions {
    inline const std::string Blueprint = ".exbp";
    inline const std::string Material  = ".exmat";
    inline const std::string Script    = ".cs";
    inline const std::string Level     = ".exlvl";
    inline const std::string Input     = ".input";
    inline const std::string Meta      = ".meta";
}

namespace Icons {
    inline const std::string Folder           = "folder";
    inline const std::string FolderClosedEmpty = "folder-closed";
    inline const std::string FolderClosedFilled = "folder-closed";
    inline const std::string FolderOpenEmpty   = "folder-open";
    inline const std::string FolderOpenFilled  = "folder-open";
    inline const std::string Home      = "home";
    inline const std::string Text      = "file";
    inline const std::string Image     = "image";
    inline const std::string Mesh      = "box";
    inline const std::string Audio     = "volume-2";
    inline const std::string Code      = "file-code";
    inline const std::string Blueprint = "workflow";
    inline const std::string NavBack   = "arrow-left";
    inline const std::string NavForward = "arrow-right";
    inline const std::string NavUp     = "arrow-up";
    inline const std::string Refresh   = "rotate-ccw";
    inline const std::string Menu      = "menu";
    inline const std::string ChevronRight = "chevron-right";
    inline const std::string Add       = "plus";
    inline const std::string Import    = "import";
    inline const std::string Save      = "save";
}

    inline std::string GetFolderIcon(bool isExpanded, bool isEmpty) {
        if (isExpanded) {
            return isEmpty ? Icons::FolderOpenEmpty : Icons::FolderOpenFilled;
        } else {
            return isEmpty ? Icons::FolderClosedEmpty : Icons::FolderClosedFilled;
        }
    }

namespace Colors {
    inline constexpr glm::vec4 Directory  = {0.85f, 0.65f, 0.20f, 1.0f}; // UE5 Gold/Mustard folder
    inline constexpr glm::vec4 Texture    = {0.88f, 0.22f, 0.22f, 1.0f}; // UE5 Red for Textures
    inline constexpr glm::vec4 Mesh       = {0.00f, 0.70f, 0.88f, 1.0f}; // UE5 Cyan for Static Meshes
    inline constexpr glm::vec4 Audio      = {0.92f, 0.72f, 0.15f, 1.0f}; // UE5 Amber for Audio
    inline constexpr glm::vec4 Script     = {0.60f, 0.35f, 0.90f, 1.0f}; // UE5 Purple for Scripts/Code
    inline constexpr glm::vec4 Blueprint  = {0.00f, 0.44f, 0.88f, 1.0f}; // UE5 Signature Blue for Blueprints
    inline constexpr glm::vec4 Material   = {0.00f, 0.75f, 0.35f, 1.0f}; // UE5 Emerald Green for Materials
    inline constexpr glm::vec4 Default    = {0.45f, 0.45f, 0.48f, 1.0f};
}

} // namespace Engivix::UI::ContentBrowser
