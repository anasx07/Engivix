#pragma once

#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Input/InputTypes.h"



namespace Engivix::UI {

class SWidget;

// ============================================================================
// Event Reply - Result of event handling
// ============================================================================
enum class EEventReply {
    Unhandled,  // Event was not processed, continue bubbling
    Handled,    // Event was processed, but continue bubbling if needed
    Stop        // Event was processed, stop all propagation
};

// ============================================================================
// FEvent - Base event class with propagation control
// ============================================================================
struct FEvent {
    bool isHandled = false;
    bool isPropagationStopped = false;
    
    // Mark event as handled
    void handle() { isHandled = true; }
    
    // Stop propagation to parent widgets
    void stopPropagation() { isPropagationStopped = true; }
    
    // Convenience: handle and stop
    void handleAndStop() { 
        isHandled = true; 
        isPropagationStopped = true; 
    }
    
    // Check if should continue bubbling
    bool shouldBubble() const { return !isPropagationStopped; }
};

// ============================================================================
// FMouseEvent - Mouse button and position events
// ============================================================================
struct FMouseEvent : public FEvent {
    EKeys button = EKeys::Unknown;   // Mouse button
    glm::vec2 position{0, 0};    // Mouse position
    glm::vec2 delta{0, 0};       // Mouse movement delta
    EInputMods mods = EInputMods::None; // Modifier keys
    
    FMouseEvent() = default;
    FMouseEvent(EKeys btn, const glm::vec2& pos) : button(btn), position(pos) {}
    FMouseEvent(EKeys btn, const glm::vec2& pos, EInputMods m) : button(btn), position(pos), mods(m) {}

    // Modifier checks
    bool hasShift() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Shift)) != 0; }
    bool hasCtrl() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Control)) != 0; }
    bool hasAlt() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Alt)) != 0; }
};

// ============================================================================
// FScrollEvent - Mouse scroll events
// ============================================================================
struct FScrollEvent : public FEvent {
    float deltaX = 0.0f;         // Horizontal scroll
    float deltaY = 0.0f;         // Vertical scroll
    glm::vec2 position{0, 0};    // Mouse position when scrolling
    EInputMods mods = EInputMods::None; // Modifier keys
    
    FScrollEvent() = default;
    FScrollEvent(float dx, float dy) : deltaX(dx), deltaY(dy) {}
    FScrollEvent(float dx, float dy, EInputMods m) : deltaX(dx), deltaY(dy), mods(m) {}

    // Modifier checks
    bool hasShift() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Shift)) != 0; }
    bool hasCtrl() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Control)) != 0; }
    bool hasAlt() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Alt)) != 0; }
};

// ============================================================================
// FKeyEvent - Keyboard events
// ============================================================================
struct FKeyEvent : public FEvent {
    EKeys key = EKeys::Unknown;  // Key code
    int scancode = 0;            // Platform-specific scancode
    EInputMods mods = EInputMods::None; // Modifier keys
    bool isRepeat = false;       // True if this is a key repeat
    
    FKeyEvent() = default;
    FKeyEvent(EKeys k, EInputMods m) : key(k), mods(m) {}
    
    // Modifier checks
    bool hasShift() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Shift)) != 0; }
    bool hasCtrl() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Control)) != 0; }
    bool hasAlt() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Alt)) != 0; }
    bool hasSuper() const { return (static_cast<int>(mods) & static_cast<int>(EInputMods::Super)) != 0; }
};

// ============================================================================
// FCharEvent - Character input events
// ============================================================================
struct FCharEvent : public FEvent {
    unsigned int codepoint = 0;  // Unicode codepoint
    
    FCharEvent() = default;
    FCharEvent(unsigned int cp) : codepoint(cp) {}
    
    // Get as char (for ASCII range)
    char asChar() const { return (codepoint < 128) ? static_cast<char>(codepoint) : '?'; }
};

// ============================================================================
// FFocusEvent - Focus change events
// ============================================================================
struct FFocusEvent : public FEvent {
    bool gained = false;         // True if focus gained, false if lost
    
    FFocusEvent() = default;
    FFocusEvent(bool g) : gained(g) {}
};
// Logic Events
// ============================================================================
struct SelectionChangedEvent {
    SWidget* sender = nullptr;
    int index = -1;
    std::string value; // optional convenience
    
    SelectionChangedEvent(SWidget* s, int i, const std::string& v) : sender(s), index(i), value(v) {}
};

} // namespace Engivix::UI


