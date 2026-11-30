#pragma once

#include "DeclarativeCommon.h"

namespace Engivix::UI {
namespace Set {

    // ------------------------------------------------------------------------
    // Shadow Property
    // ------------------------------------------------------------------------
    struct Shadow {
        float Blur;
        glm::vec4 Color;
        glm::vec2 Offset;

        // Simple usage: Set::Shadow(10.0f) -> Black shadow, 10px blur
        Shadow(float blur) 
            : Blur(blur), Color(0, 0, 0, 0.5f), Offset(0, 4) {}

        // Detailed usage
        Shadow(float blur, const glm::vec4& color, glm::vec2 offset = {0, 4})
            : Blur(blur), Color(color), Offset(offset) {}

        // Declarative apply (needs SWidget definition, so we define it inline or move to .cpp)
        // For now, keep it simple
    };

}
} // namespace Engivix::UI