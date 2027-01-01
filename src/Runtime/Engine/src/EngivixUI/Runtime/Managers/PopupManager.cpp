#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"

using namespace Engivix;

namespace Engivix::UI {

PopupManager& PopupManager::get() {
    static PopupManager instance;
    return instance;
}

PopupSlot& PopupManager::addPopup(Ref<SWidget> popup) {
    if (!popup) {
        static PopupSlot empty(nullptr);
        return empty;
    }

    // O(1) lookup using unordered_map with weak_ptr key
    WeakRef<SWidget> weakKey = popup;
    auto it = m_widgetToIndex.find(weakKey);
    if (it != m_widgetToIndex.end()) {
        // Check if the entry is still valid
        if (it->second < m_slots.size() && m_slots[it->second].getWidget() == popup) {
            // Already exists, return existing slot
            return m_slots[it->second];
        }
        // Entry is stale, remove it
        m_widgetToIndex.erase(it);
    }

    // Add new popup
    size_t index = m_slots.size();
    m_slots.emplace_back(popup);
    
    // Auto-discover window context from widget if available
    m_slots.back().windowContext(popup->getNativeWindowContext());
    
    m_widgetToIndex[weakKey] = index;
    return m_slots.back();
}

void PopupManager::removePopup(Ref<SWidget> popup) {
    if (!popup) return;

    if (UIApplication::isSet() && UIApplication::get().getInputRouter()) {
        auto captured = UIApplication::get().getInputRouter()->getCapturedWidget();
        if (captured) {
            Ref<SWidget> curr = captured;
            while (curr) {
                if (curr == popup) {
                    UIApplication::get().getInputRouter()->releaseMouse();
                    break;
                }
                curr = curr->getParent();
            }
        }
    }

    WeakRef<SWidget> weakKey = popup;
    auto it = m_widgetToIndex.find(weakKey);
    if (it == m_widgetToIndex.end()) {
        return;  // Not found
    }

    // Remove from vector (swap with last for efficiency)
    size_t index = it->second;
    // Erase iterator BEFORE mutating m_widgetToIndex so a rehash cannot invalidate `it`
    m_widgetToIndex.erase(it);
    if (index >= m_slots.size()) {
        return;
    }
    size_t lastIndex = m_slots.size() - 1;

    // Update the index of the element we're swapping in
    if (index != lastIndex) {
        m_slots[index] = std::move(m_slots[lastIndex]);
        // Update map entry for the swapped widget
        if (auto swappedWidget = m_slots[index].getWidget()) {
            m_widgetToIndex[swappedWidget] = index;
        }
    }

    m_slots.pop_back();
}

bool PopupManager::hasPopup(Ref<SWidget> popup) const {
    if (!popup) return false;
    // O(1) lookup using weak_ptr
    WeakRef<SWidget> weakKey = popup;
    auto it = m_widgetToIndex.find(weakKey);
    if (it == m_widgetToIndex.end()) {
        return false;
    }
    // Verify the widget at the index still matches
    return it->second < m_slots.size() && m_slots[it->second].getWidget() == popup;
}

bool PopupManager::hasPopupForAnchor(Ref<SWidget> anchor) const {
    if (!anchor) return false;
    for (const auto& slot : m_slots) {
        auto slotAnchor = slot.getAnchorWidget();
        if (slotAnchor && (slotAnchor == anchor || slotAnchor->hasAncestor(anchor.get()) || anchor->hasAncestor(slotAnchor.get()))) {
            auto w = slot.getWidget();
            if (w && w->isVisible()) return true;
        }
    }
    return false;
}

bool PopupManager::dismissPopupForAnchor(Ref<SWidget> anchor) {
    if (!anchor) return false;
    bool dismissedAny = false;
    auto slotsCopy = m_slots;
    for (const auto& slot : slotsCopy) {
        auto slotAnchor = slot.getAnchorWidget();
        if (slotAnchor && (slotAnchor == anchor || slotAnchor->hasAncestor(anchor.get()) || anchor->hasAncestor(slotAnchor.get()))) {
            if (auto w = slot.getWidget()) {
                w->onPopupDismissed();
                dismissedAny = true;
            }
        }
    }
    return dismissedAny;
}

static void resolveAnchorGeometry(const Ref<SWidget>& anchor, glm::vec2& outPos, glm::vec2& outSize) {
    if (!anchor) return;

    const auto& anchorGeo = anchor->getGeometry();

    // 1. If anchor has valid render geometry with non-zero size, that's our primary source of truth
    if (anchorGeo.isRenderValid() && anchorGeo.render.size.x > 0.0f && anchorGeo.render.size.y > 0.0f) {
        outPos = anchorGeo.render.absolutePosition;
        outSize = anchorGeo.render.size;
        return;
    }

    // 2. If anchor has render geometry from a previous pass (even if marked LayoutDirty by hover/click)
    if (anchorGeo.render.size.x > 0.0f && anchorGeo.render.size.y > 0.0f) {
        outPos = anchorGeo.render.absolutePosition;
        outSize = anchorGeo.render.size;
        return;
    }

    // 3. Fallback: Walk up parent hierarchy to resolve true screen coordinates
    glm::vec2 accumulatedLocalPos{0.0f, 0.0f};
    Ref<SWidget> curr = anchor;
    bool foundValidAncestor = false;

    while (curr) {
        const auto& geo = curr->getGeometry();
        if (curr != anchor && (geo.isRenderValid() || (geo.render.size.x > 0.0f && geo.render.size.y > 0.0f))) {
            outPos = geo.render.absolutePosition + accumulatedLocalPos;
            foundValidAncestor = true;
            break;
        }
        accumulatedLocalPos += geo.getLocal().localPosition;
        curr = curr->getParent();
    }

    if (!foundValidAncestor) {
        outPos = accumulatedLocalPos;
    }

    // Determine size
    if (anchorGeo.render.size.x > 0.0f && anchorGeo.render.size.y > 0.0f) {
        outSize = anchorGeo.render.size;
    } else if (anchorGeo.getLocal().size.x > 0.0f && anchorGeo.getLocal().size.y > 0.0f) {
        outSize = anchorGeo.getLocal().size;
    } else {
        outSize = anchor->getDesiredSize();
    }
}

void PopupManager::layout(const glm::vec2& screenSize, void* windowFilter) {
    for (auto& slot : m_slots) {
        if (windowFilter && slot.getWindowContext() != windowFilter) continue;
        
        auto popup = slot.getWidget();
        if (!popup) continue;
        
        glm::vec2 desiredSize = popup->getDesiredSize();
        
        // 1. Determine anchor basis
        glm::vec2 anchorPos = slot.getAnchorPoint();
        glm::vec2 anchorSize{0, 0};

        if (auto anchorWidget = slot.getAnchorWidget()) {
            resolveAnchorGeometry(anchorWidget, anchorPos, anchorSize);
        }
        
        // Match width if requested (do this before placement math so desiredSize is correct)
        if (slot.shouldMatchAnchorWidth() && anchorSize.x > 0) {
            desiredSize.x = std::max(desiredSize.x, anchorSize.x);
        }
        
        // 2. Initial placement based on orientation
        glm::vec2 finalPos = anchorPos + slot.getOffset();
        
        switch (slot.getOrientation()) {
            case EPopupOrientation::Below:
                finalPos.y += anchorSize.y;
                break;
            case EPopupOrientation::Above:
                finalPos.y -= desiredSize.y;
                break;
            case EPopupOrientation::Right:
                finalPos.x += anchorSize.x;
                break;
            case EPopupOrientation::Left:
                finalPos.x -= desiredSize.x;
                break;
            case EPopupOrientation::Center:
                finalPos += (anchorSize - desiredSize) * 0.5f;
                break;
        }
        
        // 3. Auto-Flipping logic
        if (slot.shouldAutoFlip()) {
            float spaceBelow = screenSize.y - (anchorPos.y + anchorSize.y + slot.getOffset().y);
            float spaceAbove = anchorPos.y - slot.getOffset().y;

            // Flip Y if below screen and orientation is Below
            if (slot.getOrientation() == EPopupOrientation::Below && finalPos.y + desiredSize.y > screenSize.y) {
                if (spaceAbove > spaceBelow && spaceAbove >= desiredSize.y) {
                    finalPos.y = anchorPos.y - desiredSize.y - slot.getOffset().y;
                } else if (spaceAbove > spaceBelow) {
                    desiredSize.y = std::max(50.0f, spaceAbove - 4.0f);
                    finalPos.y = anchorPos.y - desiredSize.y - slot.getOffset().y;
                } else {
                    desiredSize.y = std::max(50.0f, spaceBelow - 4.0f);
                    finalPos.y = anchorPos.y + anchorSize.y + slot.getOffset().y;
                }
            }
            // Flip Y if above screen and orientation is Above
            else if (slot.getOrientation() == EPopupOrientation::Above && finalPos.y < 0) {
                if (spaceBelow > spaceAbove && spaceBelow >= desiredSize.y) {
                    finalPos.y = anchorPos.y + anchorSize.y + slot.getOffset().y;
                } else if (spaceBelow > spaceAbove) {
                    desiredSize.y = std::max(50.0f, spaceBelow - 4.0f);
                    finalPos.y = anchorPos.y + anchorSize.y + slot.getOffset().y;
                } else {
                    desiredSize.y = std::max(50.0f, spaceAbove - 4.0f);
                    finalPos.y = anchorPos.y - desiredSize.y - slot.getOffset().y;
                }
            }
            
            // Flip X if off right edge and orientation is Right
            if (slot.getOrientation() == EPopupOrientation::Right && finalPos.x + desiredSize.x > screenSize.x) {
                 finalPos.x = anchorPos.x - desiredSize.x - slot.getOffset().x;
            }
            // Flip X if off left edge and orientation is Left
            else if (slot.getOrientation() == EPopupOrientation::Left && finalPos.x < 0) {
                 finalPos.x = anchorPos.x + anchorSize.x + slot.getOffset().x;
            }

            // Submenu vertical boundary: For Right/Left orientation, if it overflows the bottom edge,
            // align its bottom edge with the anchor item or shift up so all items stay within screen bounds
            if ((slot.getOrientation() == EPopupOrientation::Right || slot.getOrientation() == EPopupOrientation::Left)) {
                if (finalPos.y + desiredSize.y > screenSize.y) {
                    float bottomAlignedY = anchorPos.y + anchorSize.y - desiredSize.y;
                    if (bottomAlignedY >= 0.0f) {
                        finalPos.y = bottomAlignedY;
                    } else {
                        finalPos.y = std::max(0.0f, screenSize.y - desiredSize.y);
                    }
                }
            }

            // Align right edges if a Below/Above popup overflows the right screen edge
            if ((slot.getOrientation() == EPopupOrientation::Below || slot.getOrientation() == EPopupOrientation::Above)) {
                if (finalPos.x + desiredSize.x > screenSize.x && anchorSize.x > 0.0f) {
                    float rightAlignedX = anchorPos.x + anchorSize.x - desiredSize.x;
                    if (rightAlignedX >= 0.0f) {
                        finalPos.x = rightAlignedX;
                    }
                }
            }
        }
        
        // 4. Final screen clamp (ensure it fits, even if flipped)
        finalPos.x = glm::clamp(finalPos.x, 0.0f, std::max(0.0f, screenSize.x - desiredSize.x));
        finalPos.y = glm::clamp(finalPos.y, 0.0f, std::max(0.0f, screenSize.y - desiredSize.y));
        
        // Apply
        Geometry geom;
        geom.render.absolutePosition = finalPos;
        geom.render.size = desiredSize;
        geom.render.isValid = true;
        geom.lifecycle = WidgetLifecycle::LayoutValid;
        popup->arrangeChildren(geom);
    }
}

void PopupManager::tick(float deltaTime) {
    // Snapshot because a popup may close itself via removePopup() inside tick()
    auto slotsSnapshot = m_slots;
    for (const auto& slot : slotsSnapshot) {
        if (auto popup = slot.getWidget()) {
            if (popup->needsTick()) {
                 popup->tick(deltaTime);
            }
        }
    }
}

void PopupManager::drawAll(const PaintContext& context, void* windowFilter) const {
    for (const auto& slot : m_slots) {
        if (windowFilter && slot.getWindowContext() != windowFilter) continue;

        auto popup = slot.getWidget();
        if (popup && popup->isVisible()) {
            context.renderer.setRenderLayer(slot.getLayer());
            popup->onPaint(context);
        }
    }
    context.renderer.setRenderLayer(RenderLayer::Content);
}

Ref<SWidget> PopupManager::hitTest(const glm::vec2& point, void* windowFilter) const {
    if (m_slots.empty()) return nullptr;

    // Check popups in reverse order (last added = highest z-order)
    for (size_t i = m_slots.size(); i > 0; --i) {
        const auto& slot = m_slots[i - 1];
        if (windowFilter && slot.getWindowContext() != windowFilter) continue;

        const auto& popup = slot.getWidget();
        if (popup && popup->isVisible()) {
            auto hit = popup->hitTestChildren(point);
            if (hit) return hit;
        }
    }
    return nullptr;
}


static bool isPopupActiveRecursive(const Ref<SWidget>& popup,
                                   const Ref<SWidget>& clickedWidget,
                                   const std::vector<PopupSlot>& slots,
                                   int depth = 0) {
    constexpr int kMaxPopupDepth = 32;
    if (!popup || !clickedWidget || depth >= kMaxPopupDepth) return false;

    // 1. If clicked widget is the popup itself, or a child of it, it's active
    if (clickedWidget == popup || clickedWidget->hasAncestor(popup.get())) {
        return true;
    }

    // 2. Is there another active popup Q whose anchor widget is inside (or is) the current popup?
    for (const auto& slot : slots) {
        auto otherPopup = slot.getWidget();
        if (otherPopup && otherPopup != popup) {
            auto otherAnchor = slot.getAnchorWidget();
            if (otherAnchor && (otherAnchor == popup || otherAnchor->hasAncestor(popup.get()))) {
                if (isPopupActiveRecursive(otherPopup, clickedWidget, slots, depth + 1)) {
                    return true;
                }
            }
        }
    }

    // 3. Special case for toggle buttons/anchors:
    // If we clicked the anchor widget of the popup, and the anchor widget itself is NOT a popup,
    // we keep the popup open so the anchor's click handler can toggle it.
    for (const auto& slot : slots) {
        if (slot.getWidget() == popup) {
            auto anchor = slot.getAnchorWidget();
            if (anchor && (clickedWidget == anchor || clickedWidget->hasAncestor(anchor.get()) || anchor->hasAncestor(clickedWidget.get()))) {
                bool anchorIsPopup = false;
                for (const auto& s : slots) {
                    auto p = s.getWidget();
                    if (p && anchor == p) {
                        anchorIsPopup = true;
                        break;
                    }
                }
                if (!anchorIsPopup) {
                    return true;
                }
            }
            break;
        }
    }

    return false;
}

void PopupManager::dismissOpenPopups(Ref<SWidget> clickedWidget) {
    // Create a copy because calling onPopupDismissed might modify m_slots (via removePopup)
    auto slotsCopy = m_slots;
    for (auto& slot : slotsCopy) {
        auto popup = slot.getWidget();
        if (popup) {
            if (clickedWidget && isPopupActiveRecursive(popup, clickedWidget, slotsCopy)) {
                continue; // Skip dismissing active popups
            }
            popup->onPopupDismissed();
        }
    }
}

Ref<SWidget> PopupManager::getTopModalPopup() const {
    for (int i = static_cast<int>(m_slots.size()) - 1; i >= 0; --i) {
        if (m_slots[i].isModal()) {
            return m_slots[i].getWidget();
        }
    }
    return nullptr;
}

void PopupManager::cleanupExpiredEntries() {
    // Remove expired weak_ptr entries from the map
    for (auto it = m_widgetToIndex.begin(); it != m_widgetToIndex.end(); ) {
        if (it->first.IsExpired()) {
            it = m_widgetToIndex.erase(it);
        } else {
            ++it;
        }
    }
}

} // namespace Engivix::UI




