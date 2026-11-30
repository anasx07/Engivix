#include "SModalDialog.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Platform/WindowUtils.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Theming/Theme.h"

namespace Engivix::UI {

void SModalDialog::show() {
    setVisibility(EVisibility::Visible);
    m_isClosing = false;

    m_AnimationSpring.current = 0.0f;
    m_AnimationSpring.target = 1.0f;
    m_AnimationSpring.velocity = 0.0f;
    m_AnimationSpring.active = true;
    m_animationProgress = 0.0f;

    // Register with application to keep alive and receive events
    if (UIApplication::isSet()) {
        if (auto self = AsShared()) {
             UIApplication::get().addWindow(self);
        }
    }
}

SModalDialog::SModalDialog()
    : SCompoundWidget()
    , m_style(Theme::modalStyle())
{
    // Fill screen by default to block background input
    constraints()
        .left(Layout::Absolute(0))
        .top(Layout::Absolute(0))
        .width(Layout::Relative(1.0f))
        .height(Layout::Relative(1.0f));
    
    setFocusable(true);
}

void SModalDialog::close(bool accepted) {
    if (!m_isClosing) {
        m_isClosing = true;
        m_isPendingCloseResult = accepted;
        
        m_AnimationSpring.target = 0.0f;
        m_AnimationSpring.active = true;
    }
}

bool SModalDialog::needsTick() const {
    if (m_AnimationSpring.active) {
        return true;
    }
    return SCompoundWidget::needsTick();
}

void SModalDialog::onTick(float deltaTime) {
    if (m_AnimationSpring.active) {
        float dt = std::min(deltaTime, 0.05f);
        m_AnimationSpring.update(dt, 650.0f, 0.88f); // Fast, snappy, responsive (~80-100ms)
        m_animationProgress = std::clamp(m_AnimationSpring.current, 0.0f, 1.05f);

        if (m_isClosing && (!m_AnimationSpring.active || m_animationProgress <= 0.05f)) {
            m_AnimationSpring.active = false;
            m_animationProgress = 0.0f;
            setVisibility(EVisibility::Collapsed);
            if (m_onResult) m_onResult(m_isPendingCloseResult);
            if (UIApplication::isSet()) {
                if (auto self = AsShared()) {
                    UIApplication::get().removeWindow(self);
                }
            }
            SCompoundWidget::onTick(deltaTime);
            return;
        }
        
        if (m_content) {
            m_content->setOpacity(std::clamp(m_animationProgress, 0.0f, 1.0f));
        }
        invalidateLayout();
    }
    SCompoundWidget::onTick(deltaTime);
}

void SModalDialog::construct() {
    // Layout is built dynamically in paint
    setContent(m_innerContent);
}

glm::vec2 SModalDialog::computeDesiredSize() const {
    const FModalDialogStyle& s = m_style;
    glm::vec2 desired = m_size;
    if (m_content) {
        glm::vec2 cSize = m_content->getDesiredSize();
        desired.x = std::max(desired.x, cSize.x + s.Padding.Left + s.Padding.Right);
        desired.y = std::max(desired.y, cSize.y + s.TitleBarHeight + s.Padding.Top + s.Padding.Bottom);
    }
    return glm::max(desired, m_minSize);
}

void SModalDialog::onArrangeChildren(const Geometry& allottedGeometry) {
    m_screenSize = allottedGeometry.size();
    const FModalDialogStyle& s = m_style;
    
    // Scale size with spring progress, ensuring the dialog is never smaller than its content requirement
    glm::vec2 baseSize = computeDesiredSize();
    glm::vec2 actualSize = baseSize * (0.8f + 0.2f * m_animationProgress);

    // Center the dialog based on its current size
    glm::vec2 dialogPos;
    if (m_useCustomPosition) {
        dialogPos = m_position;
    } else {
        dialogPos = allottedGeometry.absolutePosition() + glm::vec2{
            (allottedGeometry.size().x - actualSize.x) / 2.0f,
            (allottedGeometry.size().y - actualSize.y) / 2.0f
        };
        m_position = dialogPos;
    }
    
    // Create box geometry
    m_boxGeometry = WindowUtils::makeWindowGeometry(dialogPos, actualSize, allottedGeometry.scale());
    
    // Arrange content area (relative to the dialog box)
    if (m_content) {
        Geometry contentGeo = m_boxGeometry;
        contentGeo.render.absolutePosition.y += s.TitleBarHeight * m_animationProgress;
        contentGeo.render.absolutePosition.x += s.Padding.Left * m_animationProgress;
        contentGeo.render.absolutePosition.y += s.Padding.Top * m_animationProgress;
        contentGeo.render.size.x -= (s.Padding.Left + s.Padding.Right) * m_animationProgress;
        contentGeo.render.size.y -= (s.TitleBarHeight + s.Padding.Top + s.Padding.Bottom) * m_animationProgress;
        
        m_content->arrangeChildren(contentGeo);
    }
}

void SModalDialog::onPaint(const PaintContext& context) const {
    if (!isVisible()) return;
    
    const FModalDialogStyle& s = m_style;
    
    // Ensure box geometry is valid before using (might not have had a layout pass yet)
    if (!m_boxGeometry.isRenderValid()) return;

    const float animAlpha = std::clamp(m_animationProgress, 0.0f, 1.0f);
    const float animScale = std::clamp(m_animationProgress, 0.0f, 1.05f);

    // Overlay (blocks background) - Always uses full screen geometry
    glm::vec4 overlayRect = m_AllottedGeometry.toRect();
    glm::vec4 overlayColor = s.OverlayColor;
    overlayColor.a *= animAlpha;
    
    if (s.EnableBlur) {
        context.renderer.drawBlurredRect(overlayRect, overlayColor, s.BlurStrength * animAlpha, 0.0f);
    } else {
        context.renderer.drawRect(overlayRect, overlayColor);
    }
    
    // Dialog Box Position & Rect
    glm::vec2 pos = m_boxGeometry.absolutePosition();
    glm::vec4 rect = m_boxGeometry.toRect();
    
    // Shadow (using box rect)
    glm::vec4 shadowRect = rect;
    shadowRect.x += s.ShadowOffset;
    shadowRect.y += s.ShadowOffset;
    
    glm::vec4 shadowColor = {0, 0, 0, 0.4f * animAlpha};
    if (s.CornerRadius > 0) {
        context.renderer.drawRoundedRect(shadowRect, shadowColor, s.CornerRadius);
    } else {
        context.renderer.drawRect(shadowRect, shadowColor);
    }
    
    // Background
    glm::vec4 bgColor = s.Background;
    bgColor.a *= animAlpha;
    if (s.CornerRadius > 0) {
        context.renderer.drawRoundedRect(rect, bgColor, s.CornerRadius);
    } else {
        context.renderer.drawRect(rect, bgColor);
    }
    
    // Title bar
    glm::vec4 titleBarColor = s.TitleBarColor;
    titleBarColor.a *= animAlpha;
    glm::vec4 titleRect = {rect.x, rect.y, rect.z, s.TitleBarHeight * animScale};
    context.renderer.drawRect(titleRect, titleBarColor);
    
    // Title text
    std::shared_ptr<IFontRenderer> activeFont = m_fontRenderer;
    if (TextUtils::hasFontRenderer(activeFont) && !m_title.empty()) {
        float x = rect.x + s.TextOffsetX;
        float y = rect.y + s.TextOffsetY;
        glm::vec4 titleTextColor = s.TitleTextColor;
        titleTextColor.a *= animAlpha;
        TextUtils::drawText(context.renderer, activeFont, m_title, x, y, titleTextColor);
    }
    
    // Close X button
    float btnSize = (s.TitleBarHeight - s.CloseButtonPadding * 2) * animScale;
    glm::vec4 closeRect = {rect.x + rect.z - btnSize - s.CloseButtonPadding * animScale, rect.y + s.CloseButtonPadding * animScale, btnSize, btnSize};
    glm::vec4 closeColor = s.CloseButtonColor;
    closeColor.a *= animAlpha;
    WindowUtils::drawCloseButton(
         context.renderer, m_fontRenderer,
         closeRect, closeColor, glm::vec4(1.0f, 1.0f, 1.0f, animAlpha)
    );
    
    // Content (Use standard child painting)
    SCompoundWidget::onPaint(context);
}

FReply SModalDialog::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        const FModalDialogStyle& s = m_style;
        
        // Use dialog box geometry for hit-testing
        glm::vec2 pos = m_boxGeometry.absolutePosition();
        glm::vec2 size = m_boxGeometry.size();
        if (!std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(size.x) || !std::isfinite(size.y)) {
            if (s.CloseOnOverlayClick) {
                close(false);
                return FReply::Handled();
            }
            return FReply::Unhandled();
        }
        
        // Check close button
        float btnSize = s.TitleBarHeight - s.CloseButtonPadding * 2;
        float closeX = pos.x + size.x - btnSize - s.CloseButtonPadding;
        float closeY = pos.y + s.CloseButtonPadding;
        
        if (mouseEvent.position.x >= closeX && mouseEvent.position.x <= closeX + btnSize &&
            mouseEvent.position.y >= closeY && mouseEvent.position.y <= closeY + btnSize) {
            close(false);
            return FReply::Handled();
        }
        
        // Check title bar for drag
        float titleBottom = pos.y + s.TitleBarHeight;
        if (mouseEvent.position.y >= pos.y && mouseEvent.position.y <= titleBottom &&
            mouseEvent.position.x >= pos.x && mouseEvent.position.x <= pos.x + size.x) {
            m_isDragging = true;
            m_dragStart = mouseEvent.position;
            m_startPos = m_position; // m_position is now synchronized in onArrangeChildren
            m_useCustomPosition = true;
            return FReply::Handled().capture();
        }
        
        // Check Overlay Click (Click outside rect)
        if (s.CloseOnOverlayClick) {
            if (mouseEvent.position.x < pos.x || mouseEvent.position.x > pos.x + size.x ||
                mouseEvent.position.y < pos.y || mouseEvent.position.y > pos.y + size.y) {
                close(false); // Close with "Cancelled" result
                return FReply::Handled();
            }
        }
    }
    return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
}

FReply SModalDialog::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        if (m_isDragging) {
            m_isDragging = false;
            return FReply::Handled().release();
        }
    }
    return SCompoundWidget::onMouseButtonUp(myGeometry, mouseEvent);
}

void SModalDialog::onDrag(const glm::vec2& mousePos) {
    if (m_isDragging) {
        glm::vec2 delta = mousePos - m_dragStart;
        m_position = m_startPos + delta;
        invalidateLayout();
    } else {
        SCompoundWidget::onDrag(mousePos);
    }
}

Ref<SWidget> SModalDialog::hitTestChildren(const glm::vec2& point) {
    if (!isVisible()) return nullptr;
    
    // Use dialog box geometry
    glm::vec2 pos = m_boxGeometry.absolutePosition();
    glm::vec2 size = m_boxGeometry.size();
    
    // Modal always captures all input if within its bounds
    if (point.x >= pos.x && point.x <= pos.x + size.x &&
        point.y >= pos.y && point.y <= pos.y + size.y) {
        auto result = SCompoundWidget::hitTestChildren(point);
        return result ? result : AsShared();
    }
    
    // INTENTIONAL: Return self for overlay clicks to BLOCK input
    // This blocks clicks from falling through to widgets behind the modal.
    return AsShared();
}

} // namespace Engivix::UI




