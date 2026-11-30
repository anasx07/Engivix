#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Data/Event.h"
#include <memory>
#include <vector>
#include <functional>
#include <glm/glm.hpp>

namespace Engivix::UI {

class STooltip;

class ENG_UI_CORE_API FInputRouter {
public:
    FInputRouter() = default;
    
    // --- Main Input Processing ---
    
    bool onMouseMove(const glm::vec2& pos, Ref<SWidget> hoveredWidget);
    bool onMouseButtonDown(EKeys button, const glm::vec2& pos, Ref<SWidget> hoveredWidget, EInputMods mods = EInputMods::None);
    bool onMouseButtonDoubleClick(EKeys button, const glm::vec2& pos, Ref<SWidget> hoveredWidget);
    bool onMouseButtonUp(EKeys button, const glm::vec2& pos, EInputMods mods = EInputMods::None);
    bool onMouseScroll(float delta);

    bool onKeyDown(EKeys key, EInputMods mods);
    bool onKeyUp(EKeys key, EInputMods mods);
    bool onCharInput(unsigned int codepoint);
    
    void tick(float deltaTime);
    
    // --- State Access ---
    
    static FInputRouter* get();
    bool isConsumingTextInput() const;

    Ref<SWidget> getFocusedWidget() const { return m_focusedWidget.lock(); }
    Ref<SWidget> getHoveredWidget() const { return m_hoveredWidget.lock(); }
    Ref<SWidget> getPressedWidget() const { return m_pressedWidget.lock(); }
    Ref<SWidget> getCapturedWidget() const { return m_capturedWidget.lock(); }
    
    // Explicit focus control
    void setFocus(Ref<SWidget> widget, EFocusCause cause = EFocusCause::Other);
    void clearFocus();
    void clearHover();
    
    // Check if the focus ring should be visible (typically only for keyboard navigation)
    bool shouldShowFocusRing() const { return m_lastFocusCause == EFocusCause::Keyboard; }
    EFocusCause getLastFocusCause() const { return m_lastFocusCause; }

    // Focus Navigation
    void focusNext(Ref<SWidget> root);
    void focusPrevious(Ref<SWidget> root);
    
    // Spatial Navigation
    void navigateFocus(EFocusDirection direction, Ref<SWidget> root);

    // --- Drag & Drop ---
    bool isDragging() const { return m_activeDragOperation != nullptr; }
    std::shared_ptr<FDragDropOperation> getActiveDragOperation() const { return m_activeDragOperation; }
    
    // Cancel the current drag operation (e.g., via Escape key)
    void cancelDrag();
    
    // Handle native OS file drops
    bool handleFileDrop(const glm::vec2& pos, const std::vector<std::string>& files, Ref<SWidget> root);
    
    // Is the current target a valid drop zone?
    bool isValidDropTarget() const { return m_isValidDropTarget; }
    
    // --- Mouse Capture ---
    void releaseMouse();
    void forceCaptureMouse(Ref<SWidget> widget, const glm::vec2& pos);

    // --- Mouse State ---
    const glm::vec2& getLastMousePosition() const { return m_lastMousePos; }

    // --- Double Click Configuration ---
    // Set the time threshold for double-click detection (default: 0.5 seconds)
    void setDoubleClickTimeThreshold(float seconds) { m_doubleClickTimeThreshold = seconds; }
    float getDoubleClickTimeThreshold() const { return m_doubleClickTimeThreshold; }

    // Set the distance threshold for double-click detection (default: 5 pixels)
    void setDoubleClickDistanceThreshold(float pixels) { m_doubleClickDistanceThreshold = pixels; }
    float getDoubleClickDistanceThreshold() const { return m_doubleClickDistanceThreshold; }

    // Fallback key handler: called when focused widget doesn't handle a key.
    // Return true to signal the key was consumed.
    void setUnhandledKeyHandler(std::function<bool(EKeys, EInputMods)> handler) { m_unhandledKeyHandler = std::move(handler); }

    // Enable/disable click waiting for double-click detection
    // When enabled, the first click is delayed to see if it's part of a double-click
    // This prevents sending both a single-click AND double-click event for the same interaction
    void setWaitForDoubleClick(bool enable) { m_waitForDoubleClick = enable; }
    bool getWaitForDoubleClick() const { return m_waitForDoubleClick; }

private:
    // Focus Helpers
    void collectFocusableWidgets(Ref<SWidget> widget, std::vector<Ref<SWidget>>& out);

    // Pending Click Processing
    void processPendingClick();
    void clearPendingClick();

    // Input State
    WeakRef<SWidget> m_focusedWidget;
    WeakRef<SWidget> m_hoveredWidget;
    WeakRef<SWidget> m_lastInteractiveHover; // Track last interactive widget for stable hover
    std::vector<WeakRef<SWidget>> m_hoveredPath; // Slate widget path under cursor
    WeakRef<SWidget> m_pressedWidget;
    WeakRef<SWidget> m_capturedWidget;
    EFocusCause m_lastFocusCause = EFocusCause::Other;
    
    // Mouse tracking
    glm::vec2 m_lastMousePos{0, 0};
    EInputMods m_currentMods = EInputMods::None;
    
    // Drag & Drop State
    glm::vec2 m_dragStartPos{0, 0};
    bool m_dragDetectionAttempted = false;
    float m_dragThreshold = 5.0f;
    std::shared_ptr<FDragDropOperation> m_activeDragOperation;
    Ref<SWidget> m_dragDropTarget; // Current target under cursor during drag
    bool m_isValidDropTarget = false;

    // Double Click State
    double m_lastClickTime = 0.0;
    glm::vec2 m_lastClickPos{0, 0};
    EKeys m_lastClickButton = EKeys::Unknown;
    float m_doubleClickTimeThreshold = 0.5f;     // Seconds
    float m_doubleClickDistanceThreshold = 5.0f; // Pixels
    bool m_waitForDoubleClick = false;           // Delay first click to detect double-click

    // Pending click state (for delayed click processing)
    struct PendingClick {
        EKeys button = EKeys::Unknown;
        glm::vec2 pos{0, 0};
        Ref<SWidget> target;
        double timestamp = 0.0;
        bool valid = false;
    };
    PendingClick m_pendingClick;

    std::function<bool(EKeys, EInputMods)> m_unhandledKeyHandler;

    // Tooltip State
    double m_hoverStartTime = 0.0;
    Ref<SWidget> m_activeTooltip;
    std::string m_lastHoveredTooltipText;

    //=========================================================================
    // Event Throttling - Reduce CPU overhead from rapid-fire input events
    //=========================================================================
    // Mouse move throttling - only process if moved beyond threshold
    glm::vec2 m_lastProcessedMousePos{0, 0};
    float m_mouseMoveThreshold = 0.0f;  // Disabled - hover detection requires every frame

    // Scroll throttling - coalesce rapid scroll events
    double m_lastScrollTime = 0.0;
    float m_scrollThrottleMs = 16.0f;   // Minimum 16ms between scroll events
};

} // namespace Engivix::UI






