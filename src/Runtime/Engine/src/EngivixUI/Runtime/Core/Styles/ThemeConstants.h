#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FCWGStyle - Semantic Layout Constants
// ============================================================================
struct FCWGStyle {
    // Spacing / Margins
    struct Spacing {
        static constexpr float Small = 4.0f;
        static constexpr float Medium = 10.0f;
        static constexpr float Large = 20.0f;
        
        static constexpr float Pad_XS = 2.0f;
        static constexpr float Pad_SM = 6.0f; // often used for smaller vertical padding
        static constexpr float Pad_MD = 12.0f; // common for internal content
    };
    
    // Corner Radius
    struct Radius {
        static constexpr float Small = 4.0f;
        static constexpr float Medium = 8.0f;
        static constexpr float Large = 12.0f;
        
        static constexpr float Notification = 6.0f;
        static constexpr float CarouselDot = 5.0f;
    };
    
    // Layout
    struct Layout {
        static constexpr float TitleBarHeight = 30.0f;
        static constexpr float ToolBarHeight = 40.0f;
    };

    // Colors
    struct Colors {
        static constexpr glm::vec4 Overlay = {0.2f, 0.2f, 0.2f, 0.5f};
        static constexpr glm::vec4 Background = {0.15f, 0.15f, 0.15f, 1.0f};
        static constexpr glm::vec4 Foreground = {0.8f, 0.8f, 0.8f, 1.0f};
        static constexpr glm::vec4 Accent = {0.3f, 0.5f, 0.8f, 1.0f};
    };
};

} // namespace Engivix::UI

