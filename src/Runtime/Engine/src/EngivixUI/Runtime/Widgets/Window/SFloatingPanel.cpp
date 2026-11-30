#include "SFloatingPanel.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Platform/WindowUtils.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Theming/Theme.h"

namespace Engivix::UI {

void SFloatingPanel::show() { setVisibility(EVisibility::Visible); }
void SFloatingPanel::hide() { setVisibility(EVisibility::Collapsed); }

SFloatingPanel::SFloatingPanel()
    : SCompoundWidget()
    , m_style(Theme::floatingPanelStyle())
{
}

void SFloatingPanel::construct() {
    setFocusable(true);
    setContent(m_innerContent);
}

glm::vec2 SFloatingPanel::computeDesiredSize() const {
    return m_size;
}

void SFloatingPanel::onArrangeChildren(const Geometry& allottedGeometry) {
    const FFloatingPanelStyle& s = m_style;
    
    // Respect manager-provided geometry if valid constraint-based layout happened
    if (allottedGeometry.size().x > 0 && allottedGeometry.size().y > 0) {
        bool hasConstraints = !m_constraints.rules.empty();
        if (hasConstraints && !m_isDragging && !m_isResizing) {
            m_position = allottedGeometry.absolutePosition();
            m_size = allottedGeometry.size();
        }
    }
    
    Geometry panelGeo = WindowUtils::makeWindowGeometry(m_position, m_size, allottedGeometry.scale());
    m_AllottedGeometry = panelGeo;
    
    if (m_content) {
        Geometry contentGeo = panelGeo;
        contentGeo.render.absolutePosition.y += s.HeaderHeight;
        contentGeo.render.size.y -= s.HeaderHeight;
        
        // Padding
        FMargin padding = s.ContentPadding;
        contentGeo.render.absolutePosition.x += padding.Left;
        contentGeo.render.absolutePosition.y += padding.Top;
        contentGeo.render.size.x -= padding.horizontal();
        contentGeo.render.size.y -= padding.vertical();
        m_content->arrangeChildren(contentGeo);
    }
}

void SFloatingPanel::onPaint(const PaintContext& context) const {
    if (!isVisible() || !m_AllottedGeometry.isRenderValid()) return;
    
    const FFloatingPanelStyle& s = m_style;
    
    glm::vec4 rect = {
        m_AllottedGeometry.absolutePosition().x,
        m_AllottedGeometry.absolutePosition().y,
        m_AllottedGeometry.size().x,
        m_AllottedGeometry.size().y
    };
    
    // Shadow (Multi-pass for "soft" look)
    WindowUtils::drawSoftShadow(context.renderer, rect, s.ShadowOffset1, s.ShadowOffset2, s.ShadowColor1, s.ShadowColor2);
    
    // Background
    if (s.CornerRadius > 0) {
        context.renderer.drawRoundedRect(rect, s.Background, s.CornerRadius);
    } else {
        context.renderer.drawRect(rect, s.Background);
    }
    
    // Header
    glm::vec4 headerRect = {rect.x, rect.y, rect.z, s.HeaderHeight};
    context.renderer.drawRect(headerRect, s.HeaderBackground);

    // Header Separator Line
    FRect sepLine = {rect.x, rect.y + s.HeaderHeight - s.SeparatorHeight, rect.z, s.SeparatorHeight};
    context.renderer.drawRect(sepLine.toXYWH(), s.SeparatorColor);
    
    // Title
    if (!m_title.empty()) {
        float x = headerRect.x + s.TextOffsetX;
        float y = headerRect.y + s.HeaderHeight * 0.5f + s.TextCenterY;
        float maxX = headerRect.x + headerRect.z - s.CloseButtonRightPadding;
        
        TextUtils::drawTextClipped(
            const_cast<IUIRenderer&>(context.renderer),
            m_fontRenderer,
            m_title,
            x, y,
            s.HeaderText,
            maxX
        );
    }
    
    // Close button
    float btnSize = s.HeaderHeight - s.CloseButtonPadding * 2; 
    float btnX = rect.x + rect.z - btnSize - s.CloseButtonPadding;
    float btnY = rect.y + s.CloseButtonPadding;
    glm::vec4 closeRect = {btnX, btnY, btnSize, btnSize};
    
    WindowUtils::drawCloseButton(
        context.renderer, m_fontRenderer,
        closeRect, s.CloseButtonColor, {1,1,1,1}, s.CloseButtonCornerRadius
    );
    
    // Border
    context.renderer.drawRoundedRectOutline(rect, s.BorderColor, s.CornerRadius, s.BorderWidth);
    
    // Content
    SCompoundWidget::onPaint(context);
    
    // Draw Resize Grip (Bottom Right)
    float gripSize = s.ResizeGripHitSize;
    float dotSize = s.HandleDotSize;
    float dotSpacing = s.HandleDotSpacing;
    glm::vec4 gripRect = {
        rect.x + rect.z - gripSize,
        rect.y + rect.w - gripSize,
        gripSize, gripSize
    };
    context.renderer.drawRect({gripRect.x + dotSpacing * 3, gripRect.y + dotSpacing * 3, dotSize, dotSize}, {0.6f,0.6f,0.6f,0.8f});
    context.renderer.drawRect({gripRect.x + dotSpacing * 4 + dotSize, gripRect.y + dotSpacing * 3, dotSize, dotSize}, {0.6f,0.6f,0.6f,0.8f});
    context.renderer.drawRect({gripRect.x + dotSpacing * 4 + dotSize, gripRect.y + dotSpacing * 4 + dotSize, dotSize, dotSize}, {0.6f,0.6f,0.6f,0.8f});
}

FReply SFloatingPanel::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        const FFloatingPanelStyle& s = m_style;
        
        // Check Resize Grip
        if (isPointInResizeGrip(mouseEvent.position)) {
            m_isResizing = true;
            m_dragStart = mouseEvent.position;
            m_startSize = m_size;
            return FReply::Handled().capture();
        }

        // Check close button
        if (isPointInCloseButton(mouseEvent.position)) {
            if (m_onClose) m_onClose();
            else if (auto self = AsShared()) UIApplication::get().removeWindow(self);
            return FReply::Handled();
        }

        // Check header for drag
        if (isPointInHeader(mouseEvent.position)) {
            m_isDragging = true;
            m_dragStart = mouseEvent.position;
            m_startPos = m_position;
            return FReply::Handled().setFocus().capture();
        }
    }
    return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
}

void SFloatingPanel::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_isResizing) {
        UIApplication::get().requestCursor(ECursorType::ResizeNWSE);
    } else if (m_isDragging) {
        UIApplication::get().requestCursor(ECursorType::Hand);
    } else {
        if (isPointInResizeGrip(mouseEvent.position)) {
            UIApplication::get().requestCursor(ECursorType::ResizeNWSE);
        } else if (isPointInHeader(mouseEvent.position)) {
             UIApplication::get().requestCursor(ECursorType::Hand);
        } else {
             UIApplication::get().requestCursor(ECursorType::Arrow);
        }
    }
}

void SFloatingPanel::onMouseLeave(const FMouseEvent& mouseEvent) {
    if (!m_isDragging && !m_isResizing) {
        UIApplication::get().resetCursor();
    }
}

void SFloatingPanel::onMouseCaptureLost() {
    m_isDragging = false;
    m_isResizing = false;
    UIApplication::get().resetCursor();
}

ECursorType SFloatingPanel::onCursorQuery() const {
    if (m_isResizing) return ECursorType::ResizeNWSE;
    if (m_isDragging) return ECursorType::Hand;
    return ECursorType::None;
}

FReply SFloatingPanel::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        if (m_isDragging || m_isResizing) {
            m_isDragging = false;
            m_isResizing = false;
            UIApplication::get().requestCursor(ECursorType::Arrow);
             return FReply::Handled().release();
        }
    }
    return SCompoundWidget::onMouseButtonUp(myGeometry, mouseEvent);
}

void SFloatingPanel::onDrag(const glm::vec2& mousePos) {
    const auto& s = m_style;
    glm::vec2 delta = mousePos - m_dragStart;
    
    if (m_isResizing) {
        glm::vec2 newSize = m_startSize + delta;
        newSize = glm::max(newSize, s.MinSize);
        newSize = glm::max(newSize, m_minSize);
        m_size = newSize;
        invalidateCache(); // Ensure manager sees new size
        UIApplication::get().requestCursor(ECursorType::ResizeNWSE); 
    } else if (m_isDragging) {
        m_position = m_startPos + delta;
        invalidateLayout();
        UIApplication::get().requestCursor(ECursorType::Hand);
    }
}

Ref<SWidget> SFloatingPanel::hitTestChildren(const glm::vec2& point) {
    // Check if point is inside our bounds (using layout geometry)
    if (!WindowUtils::isPointInBounds(point, m_AllottedGeometry)) {
        return nullptr;
    }
    
    // Prioritize resize grip over content
    if (isPointInResizeGrip(point)) {
        return AsShared();
    }
    
    // Check children (content area)
    auto result = SCompoundWidget::hitTestChildren(point);
    if (result) return result;
    
    // If no child hit, return self (for header drag, etc.)
    return AsShared();
}

bool SFloatingPanel::isPointInHeader(const glm::vec2& p) const {
    const auto& s = m_style;
    glm::vec2 pos = m_AllottedGeometry.absolutePosition();
    glm::vec2 size = m_AllottedGeometry.size();
    return p.x >= pos.x && p.x <= pos.x + size.x &&
           p.y >= pos.y && p.y <= pos.y + s.HeaderHeight;
}

bool SFloatingPanel::isPointInCloseButton(const glm::vec2& p) const {
    const auto& s = m_style;
    glm::vec2 pos = m_AllottedGeometry.absolutePosition();
    glm::vec2 size = m_AllottedGeometry.size();
    float btnSize = s.HeaderHeight - s.CloseButtonPadding * 2;
    float btnX = pos.x + size.x - btnSize - s.CloseButtonPadding;
    float btnY = pos.y + s.CloseButtonPadding;
    return p.x >= btnX && p.x <= btnX + btnSize &&
           p.y >= btnY && p.y <= btnY + btnSize;
}

bool SFloatingPanel::isPointInResizeGrip(const glm::vec2& p) const {
    const auto& s = m_style;
    glm::vec2 pos = m_AllottedGeometry.absolutePosition();
    glm::vec2 size = m_AllottedGeometry.size();
    float gripSize = s.ResizeGripHitSize;
    return p.x >= pos.x + size.x - gripSize && p.x <= pos.x + size.x &&
           p.y >= pos.y + size.y - gripSize && p.y <= pos.y + size.y;
}

} // namespace Engivix::UI




