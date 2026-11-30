#pragma once
#include "Engivix/Core.h"
#include <string>
#include <memory>
#include <nlohmann/json.hpp>

namespace Engivix {
    class EditorUI;
    class ENG_INPUT_CONFIG_EDITOR_API InputConfigEditorPanel {
    public:
        static void OpenAsset(EditorUI* editor, const std::string& filePath);
        static void LoadConfigIntoInput(const std::string& filePath);
        static nlohmann::json GetDefaultConfigJson();
    };
}
