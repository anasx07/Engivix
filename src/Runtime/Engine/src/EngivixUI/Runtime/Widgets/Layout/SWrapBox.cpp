#include "SWrapBox.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"

namespace Engivix::UI {

glm::vec2 SWrapBox::computeContentSize() const {
    if (m_slots.empty()) return {0, 0};
    
    FMargin padding = getPadding();
    float limitX = 100000.0f;
    if (m_preferredWidth > 0.0f) limitX = m_preferredWidth;
    else if (m_lastAllottedWidth > 0.0f) limitX = m_lastAllottedWidth - padding.horizontal();
    else limitX = 1200.0f - padding.horizontal(); // Sensible default
    
    glm::vec2 totalSize = {0, 0};
    float currentLineH = 0.0f;
    float currentLineW = 0.0f;
    int itemsInLine = 0;
    
    for (const auto& slot : m_slots) {
        if (!slot.widget || !slot.widget->participatesInLayout()) continue;
        
        glm::vec2 childSize = slot.widget->getDesiredSize();
        childSize.x += slot.Padding.horizontal();
        childSize.y += slot.Padding.vertical();
        
        if (currentLineW + childSize.x > limitX && itemsInLine > 0) {
            totalSize.x = std::max(totalSize.x, currentLineW - m_spacing.x);
            totalSize.y += currentLineH + m_spacing.y;
            currentLineW = 0;
            currentLineH = 0;
            itemsInLine = 0;
        }
        
        currentLineW += childSize.x + m_spacing.x;
        currentLineH = std::max(currentLineH, childSize.y);
        itemsInLine++;
    }
    
    if (itemsInLine > 0) {
        totalSize.x = std::max(totalSize.x, currentLineW - m_spacing.x);
        totalSize.y += currentLineH;
    }
    
    return totalSize;
}

void SWrapBox::onArrangeChildren(const Geometry& allottedGeometry) {
    m_geometry = allottedGeometry;
    updateSpatialIndex();
    
    // Note: Traditional arrangement is still needed if Yoga is not used.
    // However, most panels now rely on Yoga sync. 
    // We'll keep the traditional logic for fallback but simplified.
    m_lastAllottedWidth = allottedGeometry.size().x;
}

bool SWrapBox::needsTick() const {
    if (TPanelBase::needsTick()) return true;
    return false;
}

void SWrapBox::syncYogaStyle() {
    if (!m_yogaNode) return;

    YGNodeStyleSetFlexDirection(m_yogaNode, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(m_yogaNode, YGWrapWrap);
    
    // Map justification
    switch (m_justification) {
        case EGridJustification::Start:        YGNodeStyleSetJustifyContent(m_yogaNode, YGJustifyFlexStart); break;
        case EGridJustification::Center:       YGNodeStyleSetJustifyContent(m_yogaNode, YGJustifyCenter); break;
        case EGridJustification::End:          YGNodeStyleSetJustifyContent(m_yogaNode, YGJustifyFlexEnd); break;
        case EGridJustification::SpaceBetween: YGNodeStyleSetJustifyContent(m_yogaNode, YGJustifySpaceBetween); break;
        case EGridJustification::SpaceAround:  YGNodeStyleSetJustifyContent(m_yogaNode, YGJustifySpaceAround); break;
    }

    FMargin p = getPadding();

    // Sync slots
    for (const auto& slot : m_slots) {
        if (!slot.widget) continue;
        YGNodeRef childNode = slot.widget->getYogaNode();
        if (childNode) {
            // Apply slot padding as margin on child to achieve slot-based spacing
            YGNodeStyleSetMargin(childNode, YGEdgeLeft, slot.Padding.Left);
            YGNodeStyleSetMargin(childNode, YGEdgeTop, slot.Padding.Top);
            YGNodeStyleSetMargin(childNode, YGEdgeRight, m_spacing.x + slot.Padding.Right);
            YGNodeStyleSetMargin(childNode, YGEdgeBottom, m_spacing.y + slot.Padding.Bottom);

            YGNodeStyleSetFlexGrow(childNode, slot.flexGrow);
        }
    }

    YGNodeStyleSetPadding(m_yogaNode, YGEdgeLeft, p.Left);
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeTop, p.Top);
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeRight, p.Right);
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeBottom, p.Bottom);
}

} // namespace Engivix::UI
