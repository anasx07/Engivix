#pragma once

#include "EngivixUI/Runtime/Input/InputTypes.h"

namespace Engivix::UI {

/**
 * @brief Encapsulates input and focus state for a widget.
 */
struct WidgetInputState {
    bool isFocusable = false;
    bool isFocused = false;
    bool isHovered = false;
    bool isPressed = false;
    ECursorType cursor = ECursorType::None;
    
    // Future: move enabled/visible state here if possible
};

} // namespace Engivix::UI



