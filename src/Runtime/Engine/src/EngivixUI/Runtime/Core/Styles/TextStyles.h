#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FTextStyle - Rich text styling
// ============================================================================
struct FTextStyle {
    glm::vec4 Color = {0.9f, 0.9f, 0.92f, 1.0f};
    bool Bold = false;
    bool Italic = false;
    bool Underline = false;
    bool Strikethrough = false;
    float FontSize = 14.0f;
    float Scale = 1.0f;
    
    static FTextStyle Default() { return FTextStyle{}; }
    static FTextStyle Highlight(const glm::vec4& color) { 
        FTextStyle s; s.Color = color; return s; 
    }
    static FTextStyle BoldStyle() { 
        FTextStyle s; s.Bold = true; return s; 
    }
};

// ============================================================================
// FTooltipStyle - Tooltip popup styling
// ============================================================================
struct FTooltipStyle {
    FBrush Background = FBrush::Color({0.15f, 0.15f, 0.15f, 0.95f});
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 BorderColor = {0.3f, 0.3f, 0.35f, 1.0f};
    FMargin Padding = FMargin(8, 4);
    float CornerRadius = 4.0f;
    float OffsetY = 20.0f;
    float ArrowSize = 8.0f;
    float ArrowRotation = 45.0f; // Degrees
    float ShowDelay = 0.5f; // Seconds before showing
};

} // namespace Engivix::UI

