#pragma once
#include <glm/glm.hpp>

namespace Engivix::UI {

enum class EGraphLOD {
    High,    // Zoom >= 0.85
    Medium,  // 0.45 <= Zoom < 0.85
    Low      // Zoom < 0.45
};

inline EGraphLOD GetLODFromZoom(float zoom) {
    if (zoom >= 0.85f) return EGraphLOD::High;
    if (zoom >= 0.45f) return EGraphLOD::Medium;
    return EGraphLOD::Low;
}


/**
 * FGraphPanelStyle - Constants for the Graph Viewport
 */
struct FGraphPanelStyle {
    float GridSpacing = 25.0f;
    float MinZoom = 0.1f;
    float MaxZoom = 2.0f;
    float ConnectionThickness = 2.0f;
    glm::vec4 GridColor = {0.2f, 0.2f, 0.2f, 0.5f};
    glm::vec4 ConnectionColor = {1.0f, 1.0f, 1.0f, 0.8f};
};

/**
 * FGraphNodeStyle - Constants for Graph Nodes and Pins
 */
struct FGraphNodeStyle {
    float HeaderHeight = 28.0f;
    float CornerRadius = 6.0f;
    float ShadowBlur = 14.0f;
    float ShadowOffset = 5.0f;
    float SelectionThickness = 2.5f;
    glm::vec4 SelectionColor = {1.0f, 0.65f, 0.0f, 0.9f};  // UE5's warm orange selection
    glm::vec4 BodyColor = {0.12f, 0.12f, 0.12f, 0.97f};     // Slightly darker like UE5
};

/**
 * FGraphStyles - Registry of graph-specific styling
 */
class FGraphStyles {
public:
    static const FGraphPanelStyle& GetPanelStyle() {
        static FGraphPanelStyle style;
        return style;
    }

    static const FGraphNodeStyle& GetNodeStyle() {
        static FGraphNodeStyle style;
        return style;
    }
};

} // namespace Engivix::UI
