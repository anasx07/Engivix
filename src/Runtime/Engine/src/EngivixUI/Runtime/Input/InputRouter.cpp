#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <algorithm>
#include <chrono>
#include <cfloat>
#include "Managers/PopupManager.h"
#include "Widgets/Window/STooltip.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h" // Interface in Core directory
#include "CursorManager.h" // For centralized cursor cleanup
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Input/InputGlyphManager.h"
namespace Engivix::UI {

static void InvalidateTargetWidget(Ref<SWidget> widget, const glm::vec2& pos) {
    if (!UIApplication::isSet()) return;
    if (auto renderer = UIApplication::get().getUIRenderer()) {
        if (widget) {
            auto geo = widget->getAllottedGeometry();
            if (geo.isRenderValid()) {
                glm::vec2 p = geo.render.absolutePosition;
                glm::vec2 size = geo.render.size * geo.render.scale;
                renderer->InvalidateRegion({ p.x, p.y, size.x, size.y });
                return;
            }
        }
        renderer->InvalidateRegion({ pos.x - 32.0f, pos.y - 32.0f, 64.0f, 64.0f });
    }
}

// ============================================================================
// Mouse Move & Hover
// ============================================================================
bool FInputRouter::onMouseMove(const glm::vec2& pos, Ref<SWidget> newHovered) {
    glm::vec2 prevPos = m_lastMousePos;
    m_lastMousePos = pos;

    // Debug Hover Logic
    // if (newHovered) {
    //    Engivix::UI::UILogger::info("InputRouter Hit: {}", typeid(*newHovered).name());
    // } else {
    //    Engivix::UI::UILogger::trace("InputRouter Hit: nullptr");
    // }

    //=========================================================================
    // Event Throttling - Skip processing if mouse hasn't moved enough
    //=========================================================================
    auto currentHovered = m_hoveredWidget.lock();

    // Only process if moved beyond threshold (reduces CPU by 90%+ during hover)
    glm::vec2 deltaMovement = pos - m_lastProcessedMousePos;
    float deltaLen = glm::length(deltaMovement);

    // BYPASS throttling if we have an active drag or mouse capture/press
    bool bIsInteracting = m_activeDragOperation != nullptr || !m_pressedWidget.IsExpired();
    
    // ALWAYS process if hovered widget changed (even with small movement)
    bool bHoverChanged = (newHovered != currentHovered);
    
    if (!bIsInteracting && !bHoverChanged && deltaLen < m_mouseMoveThreshold) {
        // No significant movement, no hover change - skip processing
        return newHovered != nullptr || !m_pressedWidget.IsExpired();
    }
    m_lastProcessedMousePos = pos;
    FInputGlyphManager::Get().NotifyKeyboardMouseInput();

    // --- Clear pending click if mouse moved too far (indicating drag, not click) ---
    if (m_pendingClick.valid) {
        float distance = glm::distance(pos, m_pendingClick.pos);
        if (distance > m_doubleClickDistanceThreshold) {
            // Mouse moved beyond double-click threshold, cancel pending click
            clearPendingClick();
        }
    }

    // --- Modal Interception ---
    if (auto modal = PopupManager::get().getTopModalPopup()) {
        // If hovered is not inside the modal tree, we block it (effectively hovering nothing)
        bool isInsideModal = false;
        Ref<SWidget> current = newHovered;
        while (current) {
            if (current == modal) {
                isInsideModal = true;
                break;
            }
            current = current->getParent();
        }
        
        if (!isInsideModal) {
            newHovered = nullptr;
        }
    }

    // --- Handle Active Drag Operation ---
    if (m_activeDragOperation) {
        // Let the drag operation process custom move logic (e.g. real-time tear-off)
        if (m_activeDragOperation->onDragMoved(pos, m_dragStartPos)) {
            return true;
        }

        // Find drop target (already hit-tested externally passed as newHovered)
        Ref<SWidget> target = newHovered;
        
        // Search up for a target that can potentially accept the drop
        Ref<SWidget> potentialTarget = target;
        target = nullptr; // Reset to find best acceptor
        while (potentialTarget) {
            FDragDropEvent checkEvent;
            checkEvent.mousePosition = pos;
            checkEvent.operation = m_activeDragOperation;
            if (potentialTarget->canAcceptDrop(checkEvent)) {
                target = potentialTarget;
                break;
            }
            potentialTarget = potentialTarget->getParent();
        }

        // Update drag-over state
        if (target != m_dragDropTarget) {
            if (m_dragDropTarget) {
                m_dragDropTarget->onDragLeave();
            }
            m_dragDropTarget = target;
            m_isValidDropTarget = false;
            if (m_dragDropTarget) {
                FDragDropEvent enterEvent;
                enterEvent.mousePosition = pos;
                enterEvent.operation = m_activeDragOperation;
                m_isValidDropTarget = m_dragDropTarget->canAcceptDrop(enterEvent);
                m_dragDropTarget->onDragEnter(enterEvent);
            }
        }

        if (m_dragDropTarget) {
            FDragDropEvent event;
            event.mousePosition = pos;
            event.operation = m_activeDragOperation;
            m_dragDropTarget->onDragOver(event);
        }
        
        // Force repaint during drag for preview positioning
        InvalidateTargetWidget(m_dragDropTarget, pos);
        return true; 
    }

    // --- Handle Drag Detection (if pressed) ---
    if (auto pressed = m_pressedWidget.lock()) {
        glm::vec2 delta = pos - m_dragStartPos;
        float distFromStart = glm::length(delta);
        
        if (!m_dragDetectionAttempted && distFromStart > m_dragThreshold) {
            m_dragDetectionAttempted = true;
            
            // Try to start drag - bubble up through parents
            FDragDropEvent event;
            event.mousePosition = pos;
            event.dragStartPosition = m_dragStartPos;
            event.dragDelta = delta;

            Ref<SWidget> current = pressed;
            while (current && !event.isPropagationStopped) {
                auto dragOp = current->onDragDetected(event);
                if (dragOp) {
                    m_activeDragOperation = dragOp;
                    m_activeDragOperation->setSourceWidget(current);
                    
                    // Release capture if we started a drag (drag handles its own "capture")
                    releaseMouse();
                    
                    // Trigger first enter/over for the starting widget (or its parents that accept it)
                    Ref<SWidget> initialTarget = newHovered;
                    Ref<SWidget> potentialTarget = initialTarget;
                    while (potentialTarget) {
                        FDragDropEvent checkEvent;
                        checkEvent.mousePosition = pos;
                        checkEvent.operation = m_activeDragOperation;
                        if (potentialTarget->canAcceptDrop(checkEvent)) {
                            initialTarget = potentialTarget;
                            break;
                        }
                        potentialTarget = potentialTarget->getParent();
                    }

                    m_dragDropTarget = initialTarget;
                    m_isValidDropTarget = false;
                    if (m_dragDropTarget) {
                        FDragDropEvent enterEvent;
                        enterEvent.mousePosition = pos;
                        enterEvent.operation = m_activeDragOperation;
                        m_isValidDropTarget = m_dragDropTarget->canAcceptDrop(enterEvent);
                        m_dragDropTarget->onDragEnter(enterEvent);
                    }
                    
                    return true;
                }
                current = current->getParent();
            }
        }
    }

    // --- Mouse Capture Routing ---
    if (auto captured = m_capturedWidget.lock()) {
        FMouseEvent mouseEvent(EKeys::LeftMouseButton, pos, m_currentMods);
        mouseEvent.delta = deltaMovement;
        captured->onMouseMove(captured->getGeometry(), mouseEvent);
        
        // Ensure standard dragging works for captured widgets (scrollbars, floating panels, etc.)
        if (auto pressed = m_pressedWidget.lock()) {
            if (pressed == captured && !m_activeDragOperation) {
                captured->onDrag(pos);
            }
        }
        
        return true;
    }
    
    // --- Slate Path-Based Hover Handling (Ref: SlateCore/Input/SlateApplication.cpp) ---
    // 1. Build the new widget path under cursor from leaf to root
    std::vector<Ref<SWidget>> newHoveredPath;
    Ref<SWidget> currPathNode = newHovered;
    while (currPathNode) {
        newHoveredPath.push_back(currPathNode);
        currPathNode = currPathNode->getParent();
    }

    FMouseEvent mouseEvent(EKeys::LeftMouseButton, pos, m_currentMods);
    mouseEvent.delta = deltaMovement;

    // 2. Unhover widgets that were in m_hoveredPath but are no longer in newHoveredPath
    for (auto& oldWeak : m_hoveredPath) {
        if (auto oldWidget = oldWeak.lock()) {
            bool stillHovered = false;
            for (const auto& newWidget : newHoveredPath) {
                if (newWidget == oldWidget) {
                    stillHovered = true;
                    break;
                }
            }
            if (!stillHovered) {
                oldWidget->setHovered(false);
                oldWidget->onMouseLeave(mouseEvent);
            }
        }
    }

    // 3. Hover widgets that are in newHoveredPath but were not in m_hoveredPath
    for (const auto& newWidget : newHoveredPath) {
        if (newWidget) {
            bool wasHovered = false;
            for (const auto& oldWeak : m_hoveredPath) {
                if (oldWeak.lock() == newWidget) {
                    wasHovered = true;
                    break;
                }
            }
            if (!wasHovered) {
                newWidget->setHovered(true);
                newWidget->onMouseEnter(newWidget->getGeometry(), mouseEvent);
            }
        }
    }

    // 4. Update stored hovered path
    m_hoveredPath.clear();
    m_hoveredPath.reserve(newHoveredPath.size());
    for (const auto& w : newHoveredPath) {
        m_hoveredPath.push_back(w);
    }

    // 5. Update backward compatibility m_lastInteractiveHover
    m_lastInteractiveHover.reset();
    for (const auto& w : newHoveredPath) {
        if (w && (w->isFocusable() || w->isEnabled())) {
            m_lastInteractiveHover = w;
            break;
        }
    }

    // Always update the raw hovered widget for internal tracking
    m_hoveredWidget = newHovered;
    
    // Find tooltip text by bubbling up widget hierarchy (Slate SWidget::GetToolTip pattern)
    std::string currentTooltipText;
    {
        Ref<SWidget> curr = newHovered;
        while (curr) {
            if (curr->hasTooltip()) {
                currentTooltipText = curr->getTooltip();
                break;
            }
            curr = curr->getParent();
        }
    }
    
    // Reset tooltip timer on any hover change or tooltip text change
    if (newHovered != currentHovered || currentTooltipText != m_lastHoveredTooltipText) {
        auto now = std::chrono::steady_clock::now();
        m_hoverStartTime = std::chrono::duration<double>(now.time_since_epoch()).count();
        m_lastHoveredTooltipText = currentTooltipText;
        
        if (m_activeTooltip.IsValid()) {
            PopupManager::get().removePopup(m_activeTooltip);
            m_activeTooltip = nullptr;
            InvalidateTargetWidget(nullptr, pos);
        }
    }
    
    // Always dispatch onMouseMove to the hovered widget (with bubbling)
    if (newHovered) {
        FMouseEvent mouseEvent(EKeys::LeftMouseButton, pos, m_currentMods);
        mouseEvent.delta = deltaMovement;

        Ref<SWidget> current = newHovered;
        while (current && !mouseEvent.isPropagationStopped) {
            current->onMouseMove(current->getGeometry(), mouseEvent);
            current = current->getParent();
        }
    }
    
    return newHovered != nullptr || !m_pressedWidget.IsExpired();
}

void FInputRouter::cancelDrag() {
    if (!m_activeDragOperation) return;

    // Notify source widget
    if (auto source = m_activeDragOperation->getSourceWidget()) {
        source->onDragCancelled();
    }
    m_activeDragOperation->notifyCancelled();

    // Cleanup
    if (m_dragDropTarget) {
        m_dragDropTarget->onDragLeave();
        m_dragDropTarget.reset();
    }
    m_activeDragOperation.reset();
    m_isValidDropTarget = false;
    if (auto pressed = m_pressedWidget.lock()) {
        pressed->setPressed(false);
    }
    m_pressedWidget.reset();
}

// ============================================================================
// Mouse Clicks
// ============================================================================

bool FInputRouter::onMouseButtonDown(EKeys button, const glm::vec2& pos, Ref<SWidget> hovered, EInputMods mods) {
    m_currentMods = mods;
    FInputGlyphManager::Get().NotifyKeyboardMouseInput();
    // --- Modal Interception ---
    if (auto modal = PopupManager::get().getTopModalPopup()) {
        bool isInsideModal = false;
        
        if (hovered) {
            Ref<SWidget> current = hovered;
            while (current) {
                if (current == modal) {
                    isInsideModal = true;
                    break;
                }
                current = current->getParent();
            }
        }
        
        if (!isInsideModal) {
            // Clicked outside modal
            // std::cout << "Input Blocked by Modal" << std::endl;
            return true; 
        }
    }
    
    // Debug Hit
    // if (hovered) {
    //    // ...
    // }

    auto target = hovered;
    m_pressedWidget = target;
    m_dragStartPos = pos;
    m_dragDetectionAttempted = false;

    // CRITICAL: Hold a strong reference to the target to prevent it from being
    // destroyed during event dispatch (e.g. if clearFocus triggers side effects
    // that destroy popup/menu hierarchies containing the target widget).
    auto strongTarget = target;

    if (target) {
        target->setPressed(true);
    }

    // --- Double Click Detection (Improved) ---
    auto now = std::chrono::steady_clock::now();
    double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();

    // Check if this is a double-click
    bool isDoubleClick = false;
    double doubleClickDist = glm::distance(pos, m_lastClickPos);
    if (button == m_lastClickButton &&
        (currentTime - m_lastClickTime) < (double)m_doubleClickTimeThreshold &&
        doubleClickDist < (double)m_doubleClickDistanceThreshold)
    {
        isDoubleClick = true;
    }

    if (isDoubleClick) {
        // Clear pending click and double-click state
        clearPendingClick();
        m_lastClickTime = 0.0;

        // Try to handle as double-click
        if (onMouseButtonDoubleClick(button, pos, target)) {
            return true;
        }
        // If unhandled, fall through to normal Down processing
    } else {
        // Not a double-click (yet)
        if (m_waitForDoubleClick) {
            // Cancel any pending click and store this one as pending
            clearPendingClick();

            m_pendingClick.button = button;
            m_pendingClick.pos = pos;
            m_pendingClick.target = target;
            m_pendingClick.timestamp = currentTime;
            m_pendingClick.valid = true;

            // Update double-click history for next click comparison
            m_lastClickTime = currentTime;
            m_lastClickPos = pos;
            m_lastClickButton = button;

            // Do NOT auto-focus on click. Widgets requesting focus should use FReply::setFocus().
            // This allows buttons to NOT grab focus on mouse click (focus is for keyboard nav).
            return true; // Consume the event for now
        } else {
            // Legacy behavior: process immediately
            m_lastClickTime = currentTime;
            m_lastClickPos = pos;
            m_lastClickButton = button;
        }
    }

    // Do NOT auto-focus on click. Widgets requesting focus should use FReply::setFocus().
    // auto currentFocused = m_focusedWidget.lock();
    // if (target && target != currentFocused) {
    //     setFocus(target, EFocusCause::Mouse);
    // }

    // Dispatch
    if (target) {
        FMouseEvent mouseEvent(button, pos, m_currentMods);
        
        // 1. Build Widget Path (Root -> Target)
        std::vector<Ref<SWidget>> widgetPath;
        Ref<SWidget> current = target;
        while (current) {
            widgetPath.push_back(current);
            current = current->getParent();
        }
        std::reverse(widgetPath.begin(), widgetPath.end()); // Now Root -> Target

        bool eventHandled = false;
        bool focusRequested = false;
        bool mouseWasCaptured = false;

        // 2. PHASE 1: TUNNELING (Preview) - Root -> Target
        // Allow parents to intercept events before children (Capture Phase)
        for (auto& widget : widgetPath) {
            FReply reply = widget->onPreviewMouseButtonDown(widget->getGeometry(), mouseEvent);
            if (reply.isHandled) {
                eventHandled = true;
                
                // Handle reply actions (Focus, Capture, etc.)
                if (reply.requestFocus) {
                    focusRequested = true;
                    auto target = reply.focusTarget ? reply.focusTarget : widget;
                    setFocus(target, EFocusCause::Mouse);
                }
                
                if (reply.captureMouse) {
                    m_pressedWidget = widget;
                    auto oldCaptured = m_capturedWidget.lock();
                    if (oldCaptured && oldCaptured != widget) {
                        oldCaptured->onMouseCaptureLost();
                    }
                    m_capturedWidget = widget;
                    m_dragStartPos = pos;
                    mouseWasCaptured = true;
                }

                if (reply.releaseMouse) releaseMouse();

                InvalidateTargetWidget(widget, pos);
                return true; // Stop propagation completely
            }
        }

        // 3. PHASE 2: BUBBLING - Target -> Root
        // Standard event handling
        current = target; // Start from target again
        while (current && !mouseEvent.isPropagationStopped) {
            FReply reply = current->onMouseButtonDown(current->getGeometry(), mouseEvent);
            if (reply.isHandled) {
                eventHandled = true;
                
                // Handle focus request
                if (reply.requestFocus) {
                    focusRequested = true;
                    auto target = reply.focusTarget ? reply.focusTarget : current;
                    setFocus(target, EFocusCause::Mouse);
                }
                
                // Handle mouse capture request
                if (reply.captureMouse) {
                    m_pressedWidget = current;
                    
                    // Handle actual capture change
                    auto oldCaptured = m_capturedWidget.lock();
                    if (oldCaptured && oldCaptured != current) {
                        oldCaptured->onMouseCaptureLost();
                    }
                    m_capturedWidget = current;
                    
                    m_dragStartPos = pos;
                    m_dragDetectionAttempted = false;
                    mouseWasCaptured = true;
                }
                
                // Handle release mouse request
                if (reply.releaseMouse) {
                    releaseMouse();
                }
                
                // Force repaint on handled input
                InvalidateTargetWidget(current, pos);

                break; // Event handled, stop bubbling
            }
            current = current->getParent();
        }
        
        // Clear focus if no widget requested focus AND no widget captured the mouse.
        // When a widget captures the mouse, it implies an ongoing interaction
        // (e.g. menu item click) — clearing focus could destroy the widget tree
        // (popup menus) before mouseUp arrives.
        if (!focusRequested && !mouseWasCaptured) {
            clearFocus();
        }
        
        return eventHandled;
    } else {
        // Clicked on nothing -> Clear focus
        clearFocus();
    }

    return false;
}

bool FInputRouter::onMouseButtonDoubleClick(EKeys button, const glm::vec2& pos, Ref<SWidget> hovered) {
    if (!hovered) return false;

    FMouseEvent mouseEvent(button, pos);
    Ref<SWidget> current = hovered;
    while (current && !mouseEvent.isPropagationStopped) {
        FReply reply = current->onMouseButtonDoubleClick(current->getGeometry(), mouseEvent);
        if (reply.isHandled) {
            return true;
        }
        current = current->getParent();
    }
    return false;
}


bool FInputRouter::onMouseButtonUp(EKeys button, const glm::vec2& pos, EInputMods mods) {
    m_currentMods = mods;
    bool handled = false;

    // Clear pending click if button is released (user released before double-click timeout)
    if (m_pendingClick.valid && m_pendingClick.button == button) {
        // Process the pending click immediately on release
        processPendingClick();
    }

    // --- Mouse Capture Routing ---
    if (auto captured = m_capturedWidget.lock()) {
        FMouseEvent mouseEvent(button, pos);
        FReply reply = captured->onMouseButtonUp(captured->getGeometry(), mouseEvent);
        
        if (reply.releaseMouse) {
            releaseMouse();
        }
        
        // Check if button wants to release focus after click
        if (reply.releaseFocus) {
            clearFocus();
        }
        
        // Ensure pressed widget state is cleared upon mouse button release
        if (auto pressed = m_pressedWidget.lock()) {
            pressed->setPressed(false);
            m_pressedWidget.reset();
        }
        
        return true;
    }

    // --- Handle Drop ---
    if (m_activeDragOperation) {
        FDragDropEvent event;
        event.mousePosition = pos;
        event.operation = m_activeDragOperation;

        Ref<SWidget> dropTarget = m_dragDropTarget;
        bool dropHandled = false;

        if (dropTarget && m_isValidDropTarget) {
            dropHandled = dropTarget->onDrop(event);
        }
        
        if (!dropHandled) {
            // If drop failed or was on invalid target, notify source of cancellation
            if (auto source = m_activeDragOperation->getSourceWidget()) {
                source->onDragCancelled();
            }
            m_activeDragOperation->notifyCancelled();
        }

        // Cleanup drag state
        if (m_dragDropTarget) {
            m_dragDropTarget->onDragLeave();
            m_dragDropTarget.reset();
        }
        m_activeDragOperation.reset();
        if (auto pressed = m_pressedWidget.lock()) {
            pressed->setPressed(false);
        }
        m_pressedWidget.reset();
        m_isValidDropTarget = false;
        
        return dropHandled;
    }
    
    // --- Standard Click Release ---
    if (auto pressed = m_pressedWidget.lock()) {
        FMouseEvent mouseEvent(button, pos);
        FReply reply = pressed->onMouseButtonUp(pressed->getGeometry(), mouseEvent);
        handled = reply.isHandled;
        if (reply.requestFocus) setFocus(pressed);
        if (reply.releaseFocus) clearFocus();

        pressed->setPressed(false);
        
        m_pressedWidget.reset();
    } else if (auto target = m_hoveredWidget.lock()) {
        Ref<SWidget> current = target;
        FMouseEvent mouseEvent(button, pos);
        while (current && !mouseEvent.isPropagationStopped) {
            FReply reply = current->onMouseButtonUp(current->getGeometry(), mouseEvent);
            if (reply.isHandled) {
                handled = true;
                if (reply.requestFocus) setFocus(current);
                if (reply.releaseFocus) clearFocus();
                break;
            }
            current = current->getParent();
        }
    }
    
    m_dragDetectionAttempted = false;

    if (handled) {
         InvalidateTargetWidget(nullptr, pos);
    }

    return handled;
}

bool FInputRouter::onMouseScroll(float delta) {
    //=========================================================================
    // Event Throttling - Coalesce rapid scroll events
    //=========================================================================
    // Only process scroll events if enough time has passed since the last one
    auto now = std::chrono::steady_clock::now();
    double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();

    if (currentTime - m_lastScrollTime < (m_scrollThrottleMs / 1000.0)) {
        // Too soon - skip this scroll event
        // Note: We could accumulate delta for later, but for simplicity we skip
        return true;  // Return true to indicate we "handled" it (by throttling)
    }
    m_lastScrollTime = currentTime;

    // --- Modal Interception ---
    if (auto modal = PopupManager::get().getTopModalPopup()) {
        // Only allow scroll if hovered widget is inside modal
        bool isInsideModal = false;
        Ref<SWidget> current = m_hoveredWidget.lock();
        while (current) {
            if (current == modal) {
                isInsideModal = true;
                break;
            }
            current = current->getParent();
        }
        if (!isInsideModal) return true; // Block scroll
    }

    // Scroll goes to hovered widget
    auto target = m_hoveredWidget.lock();
    while (target) {
        FScrollEvent scrollEvent(0, delta, m_currentMods); // Horizontal 0
        scrollEvent.position = m_lastMousePos;
        FReply reply = target->onMouseScroll(target->getGeometry(), scrollEvent);
        
        if (reply.isHandled) {
            InvalidateTargetWidget(target, m_lastMousePos);
            return true;
        }
        if (scrollEvent.isPropagationStopped) {
            InvalidateTargetWidget(target, m_lastMousePos);
            return true;
        }
        target = target->getParent();
    }
    return false;
}

// ============================================================================
// Keyboard
// ============================================================================
bool FInputRouter::onKeyDown(EKeys key, EInputMods mods) {
    m_currentMods = mods;
    FInputGlyphManager::Get().NotifyKeyboardMouseInput();
    // --- Modal Interception ---
    if (auto modal = PopupManager::get().getTopModalPopup()) {
        // Only allow keyboard if focused widget is inside modal
        bool isInsideModal = false;
        Ref<SWidget> current = m_focusedWidget.lock();
        while (current) {
            if (current == modal) {
                isInsideModal = true;
                break;
            }
            current = current->getParent();
        }
        if (!isInsideModal) {
             // If we have a modal but focus is outside, we could try to force focus to modal
             // setFocus(modal); 
             // For now, just block it.
             return true; 
        }
    }

    // --- Drag Cancellation ---
    if (key == EKeys::Escape && isDragging()) {
        cancelDrag();
        return true;
    }

    auto focused = m_focusedWidget.lock();
    if (focused) {
        FKeyEvent keyEvent(key, mods);
        FReply reply = focused->onKeyDown(focused->getGeometry(), keyEvent);
        if (reply.requestFocus) setFocus(focused); 
        if (reply.releaseFocus) clearFocus();
        
        if (reply.isHandled) {
             InvalidateTargetWidget(focused, m_lastMousePos);
             return true;
        }
    }

    // Fallback handler (e.g., editor-level undo/redo)
    if (m_unhandledKeyHandler && m_unhandledKeyHandler(key, mods)) {
        return true;
    }
    
    // Tab navigation
    if (key == EKeys::Tab) {
        Ref<SWidget> root = nullptr;
        if (auto current = m_focusedWidget.lock()) {
             root = current;
             while (auto p = root->getParent()) root = p;
        } else if (UIApplication::isSet()) {
             root = UIApplication::get().getRootWidget();
        }

        if (root) {
             if ((mods & EInputMods::Shift) != EInputMods::None) focusPrevious(root);
             else focusNext(root);
             return true;
        }
    }
    
    // Arrow Navigation
    if (key == EKeys::Up || key == EKeys::Down || key == EKeys::Left || key == EKeys::Right) {
        Ref<SWidget> root = nullptr;
        if (auto current = m_focusedWidget.lock()) {
            if (current->isVisible() && current->isEnabled()) {
                root = current;
                while (auto p = root->getParent()) root = p;
            }
        }
        if (!root && UIApplication::isSet()) {
            root = UIApplication::get().getRootWidget();
        }
        if (root) {
            EFocusDirection dir = EFocusDirection::Down;
            if (key == EKeys::Up) dir = EFocusDirection::Up;
            else if (key == EKeys::Left) dir = EFocusDirection::Left;
            else if (key == EKeys::Right) dir = EFocusDirection::Right;

            navigateFocus(dir, root);
            return true;
        }
    }
    
    return false;
}

bool FInputRouter::onKeyUp(EKeys key, EInputMods mods) {
    m_currentMods = mods;
    if (auto focused = m_focusedWidget.lock()) {
        FKeyEvent keyEvent(key, mods);
        FReply reply = focused->onKeyUp(focused->getGeometry(), keyEvent);
        return reply.isHandled;
    }
    return false;
}

bool FInputRouter::onCharInput(unsigned int codepoint) {
    if (auto focused = m_focusedWidget.lock()) {
        FCharEvent charEvent(codepoint);
        FReply reply = focused->onCharInput(focused->getGeometry(), charEvent);
        
        if (reply.isHandled) {
             InvalidateTargetWidget(focused, m_lastMousePos);
        }

        return reply.isHandled;
    }
    return false;
}

void FInputRouter::tick(float deltaTime) {
    FInputGlyphManager::Get().Tick(deltaTime);

    // Process tooltip display
    if (m_activeTooltip.IsValid()) return;

    auto hovered = m_hoveredWidget.lock();
    Ref<SWidget> targetWithTooltip = nullptr;
    Ref<SWidget> curr = hovered;
    while (curr) {
        if (curr->isVisible() && curr->hasTooltip()) {
            targetWithTooltip = curr;
            break;
        }
        curr = curr->getParent();
    }

    if (targetWithTooltip) {
        auto now = std::chrono::steady_clock::now();
        double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();

        if (currentTime - m_hoverStartTime > 0.6) { // 600ms hover delay
            auto tooltip = CreateRef<STooltip>();
            tooltip->text(targetWithTooltip->getTooltip())
                   .style(Theme::tooltipStyle())
                   .font(FontManager::get().getFont());
            
            // Set position before show() to avoid layout jump
            tooltip->show(m_lastMousePos);

            m_activeTooltip = tooltip;

            PopupManager::get().addPopup(m_activeTooltip)
                .anchorPoint(m_lastMousePos)
                .orientation(EPopupOrientation::Below)
                .offset({0, 15}) // 15px offset so it's clearly below the cursor
                .autoFlip(true)
                .layer(RenderLayer::Tooltip);
                
            // Invalidate a local region around the tooltip anchor instead of the entire 10000x10000 screen
            if (UIApplication::isSet() && UIApplication::get().getUIRenderer()) {
                const float x = std::max(0.0f, m_lastMousePos.x - 420.0f);
                const float y = std::max(0.0f, m_lastMousePos.y - 200.0f);
                UIApplication::get().getUIRenderer()->InvalidateRegion({ x, y, 840.0f, 440.0f });
            }
        }
    }

    // Process pending click (if waiting for double-click timeout)
    if (m_pendingClick.valid) {
        auto now = std::chrono::steady_clock::now();
        double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();

        // If enough time has passed without a second click, process the pending click
        if ((currentTime - m_pendingClick.timestamp) >= m_doubleClickTimeThreshold) {
            processPendingClick();
        }
    }

    // Tick active drag preview so widgets like SThumbnailPreview can initialize and render
    if (m_activeDragOperation) {
        if (auto preview = m_activeDragOperation->getVisualPreview()) {
            if (preview->needsTick()) {
                preview->tick(deltaTime);
            }
        }
    }
}

// ============================================================================
// Pending Click Processing
// ============================================================================
void FInputRouter::processPendingClick() {
    if (!m_pendingClick.valid) return;

    // Restore the pressed widget state for processing
    m_pressedWidget = m_pendingClick.target;
    m_dragStartPos = m_pendingClick.pos;
    m_dragDetectionAttempted = false;

    auto target = m_pendingClick.target;

    // Dispatch the pending click
    if (target) {
        FMouseEvent mouseEvent(m_pendingClick.button, m_pendingClick.pos);
        Ref<SWidget> current = target;
        while (current && !mouseEvent.isPropagationStopped) {
            FReply reply = current->onMouseButtonDown(current->getGeometry(), mouseEvent);
            if (reply.isHandled) {
                // Handle focus request (match fix in onMouseButtonDown)
                if (reply.requestFocus) {
                    auto focusTarget = reply.focusTarget ? reply.focusTarget : current;
                    setFocus(focusTarget, EFocusCause::Mouse);
                }
                if (reply.captureMouse) {
                    m_pressedWidget = current;
                    m_dragStartPos = m_pendingClick.pos;
                    m_dragDetectionAttempted = false;
                }
                break;
            }
            current = current->getParent();
        }
    }

    clearPendingClick();
}

void FInputRouter::clearPendingClick() {
    m_pendingClick.valid = false;
    m_pendingClick.button = EKeys::Unknown;
    m_pendingClick.target = nullptr;
    m_pendingClick.pos = {0, 0};
    m_pendingClick.timestamp = 0.0;
}

// ============================================================================
// Focus Management
// ============================================================================
void FInputRouter::setFocus(Ref<SWidget> widget, EFocusCause cause) {
    auto current = m_focusedWidget.lock();
    if (current == widget) {
        // Even if same widget, update the cause (e.g. if we navigated back to it via keyboard)
        m_lastFocusCause = cause;
        return;
    }
    
    // Release old focus
    if (current) {
        current->onFocusLost(widget);
    }
    
    m_focusedWidget = widget;
    m_lastFocusCause = cause;
    
    // Gain new focus
    if (widget) {
        widget->onFocusGained();
    }
}

void FInputRouter::clearFocus() {
    setFocus(nullptr, EFocusCause::Cleared);
}

void FInputRouter::clearHover() {
    if (m_hoveredPath.empty() && m_hoveredWidget.IsExpired()) return;

    FMouseEvent leaveEvent(EKeys::LeftMouseButton, m_lastMousePos, m_currentMods);
    for (auto& oldWeak : m_hoveredPath) {
        if (auto oldWidget = oldWeak.lock()) {
            if (oldWidget->isHovered()) {
                oldWidget->setHovered(false);
                oldWidget->onMouseLeave(leaveEvent);
            }
        }
    }
    if (auto hovered = m_hoveredWidget.lock()) {
        if (hovered->isHovered()) {
            hovered->setHovered(false);
            hovered->onMouseLeave(leaveEvent);
        }
    }
    m_hoveredPath.clear();
    m_hoveredWidget.reset();
    m_lastInteractiveHover.reset();
}

FInputRouter* FInputRouter::get() {
    return UIApplication::isSet() ? UIApplication::get().getInputRouter() : nullptr;
}

bool FInputRouter::isConsumingTextInput() const {
    auto focused = m_focusedWidget.lock();
    if (!focused) return false;
    if (focused->isTextInputWidget()) return true;
    for (auto parent = focused->getParent(); parent; parent = parent->getParent()) {
        if (parent->isTextInputWidget()) return true;
    }
    return false;
}

void FInputRouter::focusNext(Ref<SWidget> root) {
    if (!root) return;
    clearHover();
    
    std::vector<Ref<SWidget>> focusable;
    collectFocusableWidgets(root, focusable);
    
    if (focusable.empty()) return;
    
    auto current = m_focusedWidget.lock();
    if (!current) {
        setFocus(focusable[0], EFocusCause::Keyboard);
        return;
    }
    
    auto it = std::find(focusable.begin(), focusable.end(), current);
    if (it != focusable.end()) {
        size_t index = std::distance(focusable.begin(), it);
        size_t nextIndex = (index + 1) % focusable.size();
        setFocus(focusable[nextIndex], EFocusCause::Keyboard);
    } else {
        setFocus(focusable[0], EFocusCause::Keyboard);
    }
}

void FInputRouter::focusPrevious(Ref<SWidget> root) {
    if (!root) return;
    clearHover();
    
    std::vector<Ref<SWidget>> focusable;
    collectFocusableWidgets(root, focusable);
    
    if (focusable.empty()) return;
    
    auto current = m_focusedWidget.lock();
    if (!current) {
        setFocus(focusable.back(), EFocusCause::Keyboard);
        return;
    }
    
    auto it = std::find(focusable.begin(), focusable.end(), current);
    if (it != focusable.end()) {
        size_t index = std::distance(focusable.begin(), it);
        size_t prevIndex = (index == 0) ? focusable.size() - 1 : index - 1;
        setFocus(focusable[prevIndex], EFocusCause::Keyboard);
    } else {
        setFocus(focusable.back(), EFocusCause::Keyboard);
    }
}

void FInputRouter::navigateFocus(EFocusDirection direction, Ref<SWidget> root) {
    if (!root) return;
    clearHover();

    std::vector<Ref<SWidget>> focusable;
    collectFocusableWidgets(root, focusable);
    if (focusable.empty()) return;

    auto current = m_focusedWidget.lock();
    auto currentIt = current ? std::find(focusable.begin(), focusable.end(), current) : focusable.end();

    // If nothing currently focused (or focused widget is outside active focusable tree), focus first/last item
    if (!current || currentIt == focusable.end()) {
        if (direction == EFocusDirection::Up || direction == EFocusDirection::Left) {
            setFocus(focusable.back(), EFocusCause::Keyboard);
        } else {
            setFocus(focusable.front(), EFocusCause::Keyboard);
        }
        return;
    }

    // 1. Explicit directional navigation override on widget
    Ref<SWidget> explicitTarget = nullptr;
    switch (direction) {
        case EFocusDirection::Up:    explicitTarget = current->getNextFocusUp(); break;
        case EFocusDirection::Down:  explicitTarget = current->getNextFocusDown(); break;
        case EFocusDirection::Left:  explicitTarget = current->getNextFocusLeft(); break;
        case EFocusDirection::Right: explicitTarget = current->getNextFocusRight(); break;
    }

    if (explicitTarget && explicitTarget->isVisible() && explicitTarget->isEnabled()) {
        setFocus(explicitTarget, EFocusCause::Keyboard);
        return;
    }

    // 2. Auto-spatial navigation (when valid render geometry is present)
    Ref<SWidget> bestCandidate = nullptr;
    if (const auto* currentRender = current->tryGetRenderGeometry()) {
        glm::vec2 currentCenter = currentRender->absolutePosition + currentRender->size * 0.5f;
        float bestScore = FLT_MAX;

        for (auto& candidate : focusable) {
            if (candidate == current) continue;

            const auto* candRender = candidate->tryGetRenderGeometry();
            if (!candRender) {
                continue;
            }
            glm::vec2 candCenter = candRender->absolutePosition + candRender->size * 0.5f;
            glm::vec2 diff = candCenter - currentCenter;

            bool isValid = false;
            // EngivixUI uses Top-Left origin convention: Y=0 at Top, Y increases Down.
            switch (direction) {
                case EFocusDirection::Up:    isValid = diff.y < -0.1f; break;
                case EFocusDirection::Down:  isValid = diff.y > 0.1f;  break;
                case EFocusDirection::Left:  isValid = diff.x < -0.1f; break;
                case EFocusDirection::Right: isValid = diff.x > 0.1f;  break;
            }

            if (isValid) {
                float primaryDist = (direction == EFocusDirection::Up || direction == EFocusDirection::Down) ? std::abs(diff.y) : std::abs(diff.x);
                float orthoDist = (direction == EFocusDirection::Up || direction == EFocusDirection::Down) ? std::abs(diff.x) : std::abs(diff.y);
                float score = primaryDist + orthoDist * 2.0f;
                if (score < bestScore) {
                    bestScore = score;
                    bestCandidate = candidate;
                }
            }
        }
    }

    if (bestCandidate) {
        setFocus(bestCandidate, EFocusCause::Keyboard);
        return;
    }

    // 3. Linear order fallback + wrap-around (also supports headless scenes without rendered geometry)
    size_t index = static_cast<size_t>(std::distance(focusable.begin(), currentIt));
    size_t nextIndex = index;
    if (direction == EFocusDirection::Up || direction == EFocusDirection::Left) {
        nextIndex = (index == 0) ? (focusable.size() - 1) : (index - 1);
    } else {
        nextIndex = (index + 1) % focusable.size();
    }
    setFocus(focusable[nextIndex], EFocusCause::Keyboard);
}

void FInputRouter::collectFocusableWidgets(Ref<SWidget> widget, std::vector<Ref<SWidget>>& out) {
    if (!widget || !widget->isVisible() || !widget->isEnabled()) return;
    if (widget->getVisibility() == EVisibility::HitTestInvisible) return;

    if (widget->isFocusable() && widget->isInteractive()) {
        out.push_back(widget);
    }

    // Recurse children
    widget->onVisitChildren([&](Ref<SWidget> child) {
        collectFocusableWidgets(child, out);
    });
}
    



bool FInputRouter::handleFileDrop(const glm::vec2& pos, const std::vector<std::string>& files, Ref<SWidget> root) {
    if (!root) return false;
    
    // 1. Locate the widget under the mouse position
    Ref<SWidget> target = root->hitTestChildren(pos);
    if (!target) target = root; // Fallback to root
    
    // 2. Search up the hierarchy for a widget that can accept the drop
    auto op = std::make_shared<FNativeFileDragDropOp>(files);
    FDragDropEvent event;
    event.mousePosition = pos;
    event.operation = op;
    
    Ref<SWidget> potentialTarget = target;
    while (potentialTarget) {
        if (potentialTarget->canAcceptDrop(event)) {
            // Found a target that accepts it! Trigger the drop event!
            potentialTarget->onDragEnter(event); // Ensure enter is called first
            bool handled = potentialTarget->onDrop(event);
            potentialTarget->onDragLeave(); // Clean up leave
            return handled;
        }
        potentialTarget = potentialTarget->getParent();
    }
    
    return false;
}

void FInputRouter::releaseMouse() {
    auto captured = m_capturedWidget.lock();
    if (captured) {
        captured->onMouseCaptureLost();
        m_capturedWidget.reset();
        
        // FRAMEWORK FIX: Centralized cursor cleanup.
        // When mouse capture is released, reset cursor to default.
        // This ensures cursor state is always cleaned up even if the widget forgets.
        CursorManager::get().resetCursor();
    }
    if (auto pressed = m_pressedWidget.lock()) {
        if (!captured || pressed == captured) {
            pressed->setPressed(false);
            m_pressedWidget.reset();
        }
    }
}

void FInputRouter::forceCaptureMouse(Ref<SWidget> widget, const glm::vec2& pos) {
    if (!widget) return;
    widget->setPressed(true);
    m_pressedWidget = widget;
    auto oldCaptured = m_capturedWidget.lock();
    if (oldCaptured && oldCaptured != widget) {
        oldCaptured->onMouseCaptureLost();
    }
    m_capturedWidget = widget;
    m_dragStartPos = pos;
    m_dragDetectionAttempted = false;
}

} // namespace Engivix::UI




