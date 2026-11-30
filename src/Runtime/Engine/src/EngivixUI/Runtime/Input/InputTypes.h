#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/KeyCodes.h"
#include "Engivix/Core/Ref.h"

namespace Engivix::UI {

// Standard cursor types for the UI framework
enum class ECursorType {
    Arrow,
    IBeam,
    Hand,
    ResizeHorizontal,
    ResizeVertical,
    Crosshair,
    NotAllowed,
    Wait,
    Help,
    
    // Resize Cursors
    ResizeNWSE,
    ResizeNESW,
    None,
    ResizeLeftRight = ResizeHorizontal,
    ResizeUpDown = ResizeVertical
};

// Focus navigation direction
enum class EFocusDirection {
    Up,
    Down,
    Left,
    Right
};

// Reason for focus change
enum class EFocusCause {
    Mouse,    // Gained focus via click/interaction
    Keyboard, // Gained focus via tab/navigation
    Cleared,  // Focus was cleared
    Other     // Set by code
};

// Event Reply - Controls event bubbling

struct ENG_UI_CORE_API FReply {
    FReply() = default;
    FReply(const FReply&);
    FReply(FReply&&) noexcept;
    FReply& operator=(const FReply&);
    FReply& operator=(FReply&&) noexcept;
    ~FReply();

    bool isHandled = false;
    bool requestFocus = false;
    bool releaseFocus = false;
    bool captureMouse = false;
    bool releaseMouse = false;
    Ref<class SWidget> focusTarget{};
    
    // Factory methods
    static FReply Handled();
    static FReply Unhandled();
    
    // Chaining methods (Builder pattern)
    FReply& setFocus() { requestFocus = true; return *this; }
    FReply& setFocus(Ref<class SWidget> widget);
    FReply& clearFocus() { releaseFocus = true; return *this; }
    FReply& capture() { captureMouse = true; return *this; }
    FReply& release() { releaseMouse = true; return *this; }
};

} // namespace Engivix::UI
