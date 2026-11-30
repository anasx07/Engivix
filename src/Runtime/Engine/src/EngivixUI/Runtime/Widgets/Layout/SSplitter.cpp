#include "SSplitter.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "Input/CursorManager.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"

namespace Engivix::UI {

Ref<SWidget> SSplitter::hitTestChildren(const glm::vec2& point) {
    // CRITICAL: Check children FIRST before checking handles.
    // This ensures clicks inside the viewport or other child widgets are properly routed
    // to those children, not stolen by the splitter's expanded handle hit areas.

    for (size_t i = m_slots.size(); i > 0; --i) {
        const auto& slot = m_slots[i - 1];
        if (slot.widget && slot.widget->isVisible()) {
            // 1. Check descendants
            auto result = slot.widget->hitTestChildren(point);
            if (result) return result;

            // 2. Check child itself (Leaf case)
            const auto& geo = slot.widget->getGeometry();
            if (!geo.isRenderValid()) {
                // CONSERVATIVE: If geometry is invalid (during layout transition),
                // return the child to prevent handles from stealing clicks.
                return slot.widget;
            }
            const auto& render = geo.getRender();
            if (point.x >= render.absolutePosition.x &&
                point.x <= render.absolutePosition.x + render.size.x &&
                point.y >= render.absolutePosition.y &&
                point.y <= render.absolutePosition.y + render.size.y) {
                return slot.widget;
            }
        }
    }

    // Only check handles if no child claimed the hit.
    // This is correct because handles are drawn BETWEEN children, not over them.
    float scale = getGeometry().scale();
    float p = m_style.HitPadding * scale;
    for (const auto& rect : m_handleRects) {
        glm::vec4 hitRect = rect;
        hitRect.x -= p; hitRect.y -= p; hitRect.z += p * 2; hitRect.w += p * 2;
         
        if (point.x >= hitRect.x && point.x <= hitRect.x + hitRect.z &&
            point.y >= hitRect.y && point.y <= hitRect.y + hitRect.w) {
            return AsShared();
        }
    }
    
    return SPanel::hitTestChildren(point);
}


glm::vec2 SSplitter::computeDesiredSize() const {
    glm::vec2 size = {0, 0};
    bool isHoriz = (m_direction == ESplitDirection::Horizontal);
    int visibleCount = 0;
    
    for (const auto& slot : m_slots) {
        if (slot.widget && slot.widget->isVisible()) {
            glm::vec2 childSize = slot.widget->getDesiredSize();
            if (isHoriz) {
                size.x += childSize.x;
                size.y = std::max(size.y, childSize.y);
            } else {
                size.x = std::max(size.x, childSize.x);
                size.y += childSize.y;
            }
            visibleCount++;
        }
    }
    
    // Add splitters
    if (visibleCount > 1) {
        float splitterTotal = (visibleCount - 1) * m_style.SplitterSize;
        if (isHoriz) size.x += splitterTotal;
        else size.y += splitterTotal;
    }
    
    return size;
}

void SSplitter::onArrangeChildren(const Geometry& allottedGeometry) {
    m_geometry = allottedGeometry;
    m_AllottedGeometry = allottedGeometry;
    m_handleRects.clear();

    if (m_slots.empty()) return;

    bool isHoriz = (m_direction == ESplitDirection::Horizontal);
    float scale = allottedGeometry.scale();
    float splitterSize = m_style.SplitterSize * scale;

    // Identify visible slots
    std::vector<std::pair<const SplitterSlot*, Ref<SWidget>>> visibleSlots;
    for (const auto& slot : m_slots) {
        if (slot.widget && slot.widget->isVisible()) {
            visibleSlots.emplace_back(&slot, slot.widget);
        }
    }

    // --- Manual Child Arrangement (when not driven by Yoga) ---
    // SSplitter relies on Yoga for child arrangement in the normal frame loop.
    // However, during the initial layout pass (arrangeChildren() called directly,
    // not via YogaSolver), Yoga has not run yet. We must manually distribute space
    // here so children have valid geometry from the very first frame.
    if (!isArrangingFromYoga() && !visibleSlots.empty()) {
        float totalSpace = isHoriz ? allottedGeometry.size().x : allottedGeometry.size().y;
        float totalSplitterSpace = (visibleSlots.size() > 1)
            ? (visibleSlots.size() - 1) * splitterSize
            : 0.0f;
        float availableSpace = std::max(0.0f, totalSpace - totalSplitterSpace);

        // Sum flexGrow of visible slots only
        float totalGrow = 0.0f;
        for (const auto& [slot, widget] : visibleSlots) {
            totalGrow += slot->flexGrow;
        }
        if (totalGrow <= 0.0f) totalGrow = (float)visibleSlots.size(); // Fallback: equal distribution

        float absX = allottedGeometry.absolutePosition().x;
        float absY = allottedGeometry.absolutePosition().y;
        float crossSize = isHoriz ? allottedGeometry.size().y : allottedGeometry.size().x;
        float currentPos = 0.0f;

        for (size_t i = 0; i < visibleSlots.size(); ++i) {
            const auto& [slot, widget] = visibleSlots[i];
            float slotSize = availableSpace * (slot->flexGrow / totalGrow);

            Geometry childGeo;
            if (isHoriz) {
                childGeo.render.absolutePosition = { absX + currentPos, absY };
                childGeo.render.size = { slotSize, crossSize };
            } else {
                childGeo.render.absolutePosition = { absX, absY + currentPos };
                childGeo.render.size = { crossSize, slotSize };
            }
            childGeo.render.scale = scale;
            childGeo.render.isValid = true;
            childGeo.lifecycle = WidgetLifecycle::LayoutValid;

            widget->arrangeChildren(childGeo);
            currentPos += slotSize + splitterSize;
        }
    }

    // --- Compute Handle Rects (for painting and hit-testing) ---
    // With < 2 visible children there are no handles to compute,
    // but we must NOT return early — Yoga still needs to arrange the
    // single visible child to fill the available space via flexGrow.
    if (visibleSlots.size() < 2) {
        m_handleRects.clear();
        return;
    }

    for (size_t i = 0; i < visibleSlots.size() - 1; ++i) {
        glm::vec4 handleRect;
        
        if (isArrangingFromYoga()) {
            // When arranging from Yoga, child geometry is not yet updated in the SWidget.
            // We must retrieve the fresh layout results directly from the Yoga nodes.
            YGNodeRef leftNode = visibleSlots[i].second->getYogaNode();
            if (!leftNode) continue;

            float left = YGNodeLayoutGetLeft(leftNode);
            float width = YGNodeLayoutGetWidth(leftNode);
            float top = YGNodeLayoutGetTop(leftNode);
            float height = YGNodeLayoutGetHeight(leftNode);

            if (isHoriz) {
                float handleX = allottedGeometry.absolutePosition().x + (left + width) * scale;
                handleRect = {handleX, allottedGeometry.absolutePosition().y, splitterSize, allottedGeometry.size().y};
            } else {
                float handleY = allottedGeometry.absolutePosition().y + (top + height) * scale;
                handleRect = {allottedGeometry.absolutePosition().x, handleY, allottedGeometry.size().x, splitterSize};
            }
        } else {
            // Manual layout path (fallback): children were already arranged in the loop above
            const auto& leftGeo = visibleSlots[i].second->getGeometry().getRender();
            if (isHoriz) {
                float handleX = leftGeo.absolutePosition.x + leftGeo.size.x;
                handleRect = {handleX, allottedGeometry.absolutePosition().y, splitterSize, allottedGeometry.size().y};
            } else {
                float handleY = leftGeo.absolutePosition.y + leftGeo.size.y;
                handleRect = {allottedGeometry.absolutePosition().x, handleY, allottedGeometry.size().x, splitterSize};
            }
        }
        m_handleRects.push_back(handleRect);
    }
}

void SSplitter::onPaint(const PaintContext& context) const {
    // Paint children
    for (const auto& slot : m_slots) {
         if (slot.widget && slot.widget->isVisible()) {
             PaintContext childContext = context;
             childContext.parentGeometry = slot.widget->getGeometry();
             slot.widget->onPaint(childContext);
         }
    }
    
    // Paint handles
    for (size_t i = 0; i < m_handleRects.size(); ++i) {
        glm::vec4 color = m_style.SplitterColor;
        if (i == m_draggedHandleIndex) color = m_style.SplitterDragColor;
        else if (i == m_hoveredHandleIndex) color = m_style.SplitterHoverColor;
        
        context.renderer.drawRect(m_handleRects[i], color);
    }
}

void SSplitter::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_draggedHandleIndex != -1) return; // Managed by onDrag
    
    int oldHover = m_hoveredHandleIndex;
    m_hoveredHandleIndex = -1;
    
    // CRITICAL: Check if mouse is over a child widget FIRST.
    // If so, we should NOT consider any handle as hovered.
    // This matches the logic in hitTestChildren - children take priority.
    bool mouseOverChild = false;
    for (const auto& slot : m_slots) {
        if (slot.widget && slot.widget->isVisible()) {
            const auto& geo = slot.widget->getGeometry();
            if (!geo.isRenderValid()) {
                // CONSERVATIVE: If geometry is invalid (e.g., during layout transition),
                // assume we're over a child to prevent accidental handle hovering.
                // This will be corrected on the next frame when geometry is valid.
                mouseOverChild = true;
                break;
            }
            const auto& render = geo.getRender();
            if (mouseEvent.position.x >= render.absolutePosition.x &&
                mouseEvent.position.x <= render.absolutePosition.x + render.size.x &&
                mouseEvent.position.y >= render.absolutePosition.y &&
                mouseEvent.position.y <= render.absolutePosition.y + render.size.y) {
                mouseOverChild = true;
                break;
            }
        }
    }

    
    // Only check handles if mouse is NOT over a child widget
    if (!mouseOverChild) {
        float scale = getGeometry().scale();
        for (size_t i = 0; i < m_handleRects.size(); ++i) {
            glm::vec4 rect = m_handleRects[i];
            // Expand hit rect
            float p = m_style.HitPadding * scale;
            rect.x -= p; rect.y -= p; rect.z += p * 2; rect.w += p * 2;
            
            if (mouseEvent.position.x >= rect.x && mouseEvent.position.x <= rect.x + rect.z &&
                mouseEvent.position.y >= rect.y && mouseEvent.position.y <= rect.y + rect.w) {
                m_hoveredHandleIndex = (int)i;
                break;
            }
        }
    }

    if (oldHover != m_hoveredHandleIndex || m_hoveredHandleIndex != -1) {
        if (m_hoveredHandleIndex != -1 || m_draggedHandleIndex != -1) {
            ECursorType c = (m_direction == ESplitDirection::Horizontal)
                ? ECursorType::ResizeHorizontal
                : ECursorType::ResizeVertical;
            setCursor(c);
            CursorManager::get().requestCursor(c);
        } else {
            setCursor(ECursorType::None);
            CursorManager::get().resetCursor();
        }
    }
}


void SSplitter::onMouseLeave(const FMouseEvent& mouseEvent) {
    m_hoveredHandleIndex = -1;
    setCursor(ECursorType::None);
    CursorManager::get().resetCursor();
}

FReply SSplitter::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton && m_hoveredHandleIndex != -1) {
        m_draggedHandleIndex = m_hoveredHandleIndex;
        
        // Store initial state for robust dragging
        bool isHoriz = (m_direction == ESplitDirection::Horizontal);
        m_dragStartMousePos = isHoriz ? mouseEvent.position.x : mouseEvent.position.y;
        m_dragStartLeftCoeff = m_slots[m_draggedHandleIndex].flexGrow;
        m_dragStartRightCoeff = m_slots[m_draggedHandleIndex + 1].flexGrow;
        
        return FReply::Handled().capture(); // Capture input
    }
    return FReply::Unhandled();
}

FReply SSplitter::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton && m_draggedHandleIndex != -1) {
        m_draggedHandleIndex = -1;
        m_hoveredHandleIndex = -1; // Reset hover state too
        setCursor(ECursorType::None);
        CursorManager::get().resetCursor(); // Explicitly reset cursor
        return FReply::Handled().release();
    }
    return FReply::Unhandled();
}

void SSplitter::onMouseCaptureLost() {
    m_draggedHandleIndex = -1;
    m_hoveredHandleIndex = -1;
    setCursor(ECursorType::None);
    CursorManager::get().resetCursor();
}


void SSplitter::onDrag(const glm::vec2& mousePos) {
    if (m_draggedHandleIndex == -1) return;
    
    bool isHoriz = (m_direction == ESplitDirection::Horizontal);
    float scale = m_AllottedGeometry.scale();
    float physicalSplitterSize = m_style.SplitterSize * scale;
    
    float totalSpace = isHoriz ? m_AllottedGeometry.size().x : m_AllottedGeometry.size().y;
    float totalSplitterSpace = (m_slots.size() - 1) * physicalSplitterSize;
    float availableSpace = totalSpace - totalSplitterSpace;
    
    if (availableSpace <= 1.0f) {
        return;
    }
    
    float currentMouseVal = isHoriz ? mousePos.x : mousePos.y;
    float totalDeltaPx = currentMouseVal - m_dragStartMousePos;
    
    // Convert pixel delta to coefficient delta
    float totalCoeff = getTotalCoefficient();
    float totalDeltaCoeff = (totalDeltaPx / availableSpace) * totalCoeff;
    
    // Apply delta to INITIAL coefficients
    auto& left = m_slots[m_draggedHandleIndex];
    auto& right = m_slots[m_draggedHandleIndex + 1];
    
    float combined = m_dragStartLeftCoeff + m_dragStartRightCoeff;
    
    // TECHNICAL NOTE: minSizeConstraint is in Logical Units. 
    // Must be scaled to Physical Pixels to match availableSpace for coefficient calculation.
    float leftMinPx = (isHoriz ? left.minSizeConstraint.x : left.minSizeConstraint.y) * scale;
    float rightMinPx = (isHoriz ? right.minSizeConstraint.x : right.minSizeConstraint.y) * scale;
    
    float leftMinCoeff = (leftMinPx / availableSpace) * totalCoeff;
    float rightMinCoeff = (rightMinPx / availableSpace) * totalCoeff;
    
    // Calculate new left coeff
    float newLeft = m_dragStartLeftCoeff + totalDeltaCoeff;
    
    newLeft = std::max(newLeft, leftMinCoeff);
    newLeft = std::min(newLeft, combined - rightMinCoeff);
    
    // Apply
    if (std::abs(newLeft - left.flexGrow) > 0.0001f) {
        left.flexGrow = newLeft;
        right.flexGrow = combined - newLeft; // Ensure sum stays constant
        invalidateLayout();
        if (m_onSplitterResized) {
            m_onSplitterResized(newLeft / combined);
        }
    }
}

float SSplitter::getTotalCoefficient() const {
    float sum = 0.0f;
    for (const auto& s : m_slots) sum += s.flexGrow;
    return sum;
}

} // namespace Engivix::UI




