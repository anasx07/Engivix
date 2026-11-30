#include "SWindow.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Platform/WindowUtils.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "STitleBar.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Theming/Theme.h"

namespace Engivix::UI {

SWindow::SWindow() 
    : SCompoundWidget()
    , m_position(0.0f)
    , m_size(0.0f)
    , m_style(Theme::windowStyle())
{
    // Apply style defaults
    m_position = m_style.DefaultPosition;
    m_size = m_style.DefaultSize;
    
    auto mainLayout = Engivix::UI::VStack().widget;
    
    // Title Bar
    m_titleBar = SNew(STitleBar).widget;
    m_titleBar->title(m_title);
    m_titleBar->onClose([this]() { close(); });
    m_titleBar->onMinimize([this]() { toggleMinimize(); });
    m_titleBar->onMaximize([this]() { toggleMaximize(); });
    
    // Handle drag from title bar
    m_titleBar->setOnDragStart([this](const glm::vec2& mousePos) {
        m_isMoving = true;
        m_dragStartPos = mousePos;
        m_startPos = m_position;
    });

    m_titleBar->setOnDrag([this](const glm::vec2& mousePos) {
         if (m_isMoving) {
             glm::vec2 delta = mousePos - m_dragStartPos;
             m_position = m_startPos + delta;
             invalidateLayout();
             if (m_onDragHandler) {
                 m_onDragHandler(mousePos);
             }
         }
    });
    
    m_titleBar->setOnDragEnd([this]() {
        m_isMoving = false;
        if (m_onDragEndHandler) {
            m_onDragEndHandler();
        }
    });
    
    m_titleBar->construct();
    
    *mainLayout << m_titleBar;
    
    // Content Area (with border)
    m_contentArea = Engivix::UI::Border().widget;
    m_contentArea->color(m_style.ContentBackground);
    m_contentArea->padding(m_style.ContentPadding);
    if (m_innerContent) m_contentArea->setContent(m_innerContent);
    
    
    *mainLayout << m_contentArea;
    
    SCompoundWidget::setContent(mainLayout);
}

void SWindow::close() {
    if (m_onCloseRequested) {
        if (!m_onCloseRequested()) {
            return; // Closing cancelled
        }
    }

    setVisibility(EVisibility::Collapsed);
    if (m_windowHost) {
        // Safe AsShared() usage: returns nullptr if we are in destructor or not managed by shared_ptr
        if (auto self = AsShared()) {
            m_windowHost->removeWindow(self);
        }
    }
}

void SWindow::requestClose() {
    close();
}

FReply SWindow::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
    if (keyEvent.key == EKeys::Escape) {
        requestClose();
        return FReply::Handled();
    }
    return SCompoundWidget::onKeyDown(myGeometry, keyEvent);
}

FReply SWindow::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_isMoving = false;
    
    if (isPointInResizeGrip(mouseEvent.position)) {
        m_isResizing = true;
        m_dragStartPos = mouseEvent.position;
        m_startSize = m_size;
        return FReply::Handled().setFocus().capture();
    }
    
    return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
}

void SWindow::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_isResizing) {
        UIApplication::get().requestCursor(ECursorType::ResizeNWSE);
    } else {
        glm::vec2 absPos = m_AllottedGeometry.absolutePosition();
        glm::vec2 size = m_AllottedGeometry.size();
        glm::vec2 localPos = mouseEvent.position - absPos;
        
        float hitSize = m_style.ResizeGripHitSize;
        if (localPos.x > size.x - hitSize && localPos.y > size.y - hitSize) {
            UIApplication::get().requestCursor(ECursorType::ResizeNWSE);
        } else {
            UIApplication::get().requestCursor(ECursorType::Arrow);
        }
    }
}

void SWindow::onMouseLeave(const FMouseEvent& mouseEvent) {
    if (!m_isMoving && !m_isResizing) {
        UIApplication::get().resetCursor();
    }
}

void SWindow::onMouseCaptureLost() {
    m_isMoving = false;
    m_isResizing = false;
    UIApplication::get().resetCursor();
}

ECursorType SWindow::onCursorQuery() const {
    if (m_isResizing) return ECursorType::ResizeNWSE;
    if (m_isMoving) return ECursorType::Hand;
    return ECursorType::None;
}

FReply SWindow::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_isMoving = false;
    if (m_isResizing) {
        m_isResizing = false;
        UIApplication::get().requestCursor(ECursorType::Arrow);
        return FReply::Handled().release();
    }
    return SCompoundWidget::onMouseButtonUp(myGeometry, mouseEvent);
}

void SWindow::onDrag(const glm::vec2& mousePos) {
    if (m_isResizing) {
        glm::vec2 delta = mousePos - m_dragStartPos;
        glm::vec2 newSize = m_startSize + delta;
        
        // Respect both style minSize and instance minSize
        newSize = glm::max(newSize, m_style.MinSize); 
        newSize = glm::max(newSize, m_minSize);
        
        m_size = newSize;
        invalidateCache(); // Notify manager of size change
        UIApplication::get().requestCursor(ECursorType::ResizeNWSE);
        return;
    }
    
    SCompoundWidget::onDrag(mousePos);
}

Ref<SWidget> SWindow::hitTestChildren(const glm::vec2& point) {
    if (!WindowUtils::isPointInBounds(point, m_AllottedGeometry)) {
         return nullptr;
    }
    
    // Prioritize resize grip over content to ensure it's always interactable
    if (isPointInResizeGrip(point)) {
        return AsShared();
    }
    
    // UE 5.8 Slate Fast-Path: Query FHittestGrid if populated
    if (m_hittestGrid.GetTotalWidgets() > 0) {
        if (auto gridHit = m_hittestGrid.FindChildUnderPosition(point)) {
            return gridHit;
        }
    }
    
    auto result = SCompoundWidget::hitTestChildren(point);
    if (result) return result;
    
    return AsShared();
}

void SWindow::onArrangeChildren(const Geometry& allottedGeometry) {
    if (allottedGeometry.size().x > 0 && allottedGeometry.size().y > 0) {
        bool hasConstraints = !m_constraints.rules.empty();
        
        // Only respect manager geometry if NOT actively interacting
        if (hasConstraints && !m_isMoving && !m_isResizing) {
            m_position = allottedGeometry.absolutePosition();
            m_size = allottedGeometry.size();
        }
    }
    
    Geometry windowGeo = WindowUtils::makeWindowGeometry(m_position, m_size, allottedGeometry.scale());
    m_AllottedGeometry = windowGeo;
    
    if (m_content) {
        m_content->arrangeChildren(windowGeo);
    }
}

void SWindow::onPaint(const PaintContext& context) const {
    if (!m_AllottedGeometry.isRenderValid()) return;

    glm::vec4 winRect = {
        m_AllottedGeometry.absolutePosition().x,
        m_AllottedGeometry.absolutePosition().y,
        m_AllottedGeometry.size().x,
        m_AllottedGeometry.size().y
    };
    
    WindowUtils::drawShadow(context.renderer, winRect, m_style.ShadowOffset, m_style.ShadowColor);
    context.renderer.drawRect(winRect, m_style.Background);
    
    SCompoundWidget::onPaint(context);
    
    float gripSize = m_style.ResizeGripHitSize;
    float dotSize = m_style.HandleDotSize;
    float dotSpacing = m_style.HandleDotSpacing;
    FRect handle = {
        winRect.x + winRect.z - gripSize, winRect.y + winRect.w - gripSize,
        gripSize - dotSpacing, gripSize - dotSpacing
    };
    context.renderer.drawRect({handle.x + dotSpacing, handle.y + dotSpacing, dotSize, dotSize}, m_style.ResizeGripColor);
    context.renderer.drawRect({handle.x + dotSpacing * 2 + dotSize, handle.y + dotSpacing, dotSize, dotSize}, m_style.ResizeGripColor);
    context.renderer.drawRect({handle.x + dotSpacing * 2 + dotSize, handle.y + dotSpacing * 2 + dotSize, dotSize, dotSize}, m_style.ResizeGripColor);
}

bool SWindow::isPointInResizeGrip(const glm::vec2& p) const {
    glm::vec2 pos = m_AllottedGeometry.absolutePosition();
    glm::vec2 size = m_AllottedGeometry.size();
    float hitSize = m_style.ResizeGripHitSize;
    return p.x >= pos.x + size.x - hitSize && p.x <= pos.x + size.x &&
           p.y >= pos.y + size.y - hitSize && p.y <= pos.y + size.y;
}

} // namespace Engivix::UI





