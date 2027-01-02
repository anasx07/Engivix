#pragma once

#include "EngivixUI/Editor/GraphNodes/Core/Graph.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphActionMenu.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>

namespace Engivix::Tools {

    enum class GraphMode {
        Blueprint = 0,
        Shader    = 1,
        AudioFlow = 2
    };

    struct GraphTemplateBuilder {
        static const char* GetModeName(GraphMode mode);
        static const char* GetWatermarkText(GraphMode mode);
        static glm::vec4   GetWatermarkColor(GraphMode mode);

        static Engivix::Ref<Engivix::UI::Graph> BuildTemplate(GraphMode mode);
        static void AppendStressGrid(Engivix::Ref<Engivix::UI::Graph> graph, int cols = 8, int rows = 8);

        static std::vector<Engivix::UI::FGraphAction> GetAvailableActions(GraphMode mode);
        static Engivix::Ref<Engivix::UI::GraphNode> CreateNodeByType(const std::string& typeId, const glm::vec2& pos);
    };

} // namespace Engivix::Tools
