#include "SButton.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include <optional>

namespace Engivix::UI {

void SButton::onFocusLost(Ref<SWidget> newFocus) {
    SCompoundWidget::onFocusLost(newFocus);
    SWidget::setPressed(false);
    updateColorState();
}

bool SButton::needsTick() const {
    if (SWidget::needsTick()) return true;
    if (!m_initialized) return true;
    if (m_colorAttr.IsBound()) return true;
    if (m_colorAnim.isAnimating() || m_borderColorAnim.isAnimating()) return true;
    if (m_scaleAnim.isAnimating() || m_shadowAnim.isAnimating() || m_paddingVecAnim.isAnimating()) return true;
    if (m_ripple.isVisible()) return true;
    return false;
}

void SButton::onTick(float deltaTime) {
    const auto& cs = getComputedStyle();

    auto tryGetBgColor = [&]() -> std::optional<glm::vec4> {
        if (auto fill = cs.tryGetAs<FBackgroundFill>(StylePropertyIds::Background_Fill)) {
            if (const auto* brush = std::get_if<FBrush>(&(*fill))) {
                if (brush->Type != EBrushType::None) return brush->TintColor;
            }
        }
        if (auto c = cs.tryGetAs<glm::vec4>(StylePropertyIds::Background_Color)) return *c;
        return std::nullopt;
    };

    auto tryGetBorderColor = [&]() -> std::optional<glm::vec4> {
        if (auto c = cs.tryGetAs<glm::vec4>(StylePropertyIds::Border_Color)) return *c;
        return std::nullopt;
    };

    if (!m_initialized) {
        if (auto bg = tryGetBgColor()) {
            m_colorAnim.setCurrent(*bg);
            m_colorAnim.setTarget(*bg);
        } else {
            m_colorAnim.setCurrent(m_style.Normal.TintColor);
            m_colorAnim.setTarget(m_style.Normal.TintColor);
        }

        if (auto bc = tryGetBorderColor()) {
            m_borderColorAnim.setCurrent(*bc);
            m_borderColorAnim.setTarget(*bc);
        } else {
            m_borderColorAnim.setCurrent(m_style.Border.TintColor);
        }

        // Init new animations
        m_scaleAnim.setCurrent(m_style.NormalScale);
        m_scaleAnim.setTarget(m_style.NormalScale);
        
        m_shadowAnim.setCurrent(m_style.NormalShadow);
        m_shadowAnim.setTarget(m_style.NormalShadow);
        
        // Init padding anim from current or normal
        FMargin p = m_style.NormalPadding;
        m_paddingVecAnim.setCurrent({p.Left, p.Top, p.Right, p.Bottom});
        m_paddingVecAnim.setTarget({p.Left, p.Top, p.Right, p.Bottom});
        
        m_initialized = true;
    }

    updateColorState();
    
    if (auto bg = tryGetBgColor()) {
        m_colorAnim.setTarget(*bg);
    }
    
    if (auto bc = tryGetBorderColor()) {
        m_borderColorAnim.setTarget(*bc);
    }

    // Reactive Polling
    if (m_colorAttr.IsBound()) {
        glm::vec4 val = m_colorAttr.Get();
        m_style.Normal.TintColor = val;
        m_style.Hovered.TintColor = val;
        m_colorAnim.setTarget(val);
    }

    m_colorAnim.springTick(120.0f, 14.0f, deltaTime);
    m_borderColorAnim.lerpTick(8.0f, deltaTime);
    
    m_scaleAnim.springTick(150.0f, 12.0f, deltaTime);
    m_shadowAnim.lerpTick(10.0f, deltaTime);
    
    if (m_style.IsPaddingAnimated) {
        m_paddingVecAnim.springTick(140.0f, 15.0f, deltaTime);
        if (m_paddingVecAnim.isAnimating()) {
            invalidate(EInvalidateReason::Layout);
        }
    }
    
    m_ripple.tick(deltaTime);

    SCompoundWidget::onTick(deltaTime);
}

FReply SButton::onKeyDown(const Geometry& myGeometry, const FKeyEvent& event) {
    if (!m_enabled.Get()) return FReply::Unhandled();
    
    EKeys key = event.key;
    if (key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) { 
        SWidget::setPressed(true);
        updateColorState();
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

FReply SButton::onKeyUp(const Geometry& myGeometry, const FKeyEvent& event) {
    if (!m_enabled.Get()) return FReply::Unhandled();

    EKeys key = event.key;
    if (key == EKeys::Space || key == EKeys::Enter || key == EKeys::KpEnter) { 
        if (isPressed()) {
            SWidget::setPressed(false);
            updateColorState();
            invokeOnClicked();
            return FReply::Handled();
        }
    }
    return FReply::Unhandled();
}

FReply SButton::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& event) {
    if (myGeometry.scale() < 0.85f) return FReply::Unhandled();
    if (!m_enabled.Get()) return FReply::Unhandled();
    
    if (event.button == EKeys::LeftMouseButton) {
        SWidget::setPressed(true);
        SWidget::setHovered(true);
        
        if (m_style.EnableRipple) {
            glm::vec2 localPos = event.position - myGeometry.absolutePosition();
            m_ripple.rippleColor(m_style.RippleColor);
            m_ripple.start(localPos, myGeometry.size());
        }
        
        updateColorState();
        return FReply::Handled().capture();
    }
    else if (event.button == EKeys::RightMouseButton) {
        if (m_onRightClicked) {
            return FReply::Handled().capture();
        }
    }
    return FReply::Unhandled();
}

FReply SButton::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& event) {
    if (myGeometry.scale() < 0.85f) return FReply::Unhandled();
    if (!m_enabled.Get()) return FReply::Unhandled();
    
    if (event.button == EKeys::LeftMouseButton && isPressed()) {
        bool wasHovered = isHovered();
        SWidget::setPressed(false);
        bool stillHovered = myGeometry.isValid() && myGeometry.contains(event.position);
        SWidget::setHovered(stillHovered);
        updateColorState();
        if (wasHovered) {
            invokeOnClicked();
        }
        return FReply::Handled().release();
    }
    else if (event.button == EKeys::RightMouseButton) {
        if (m_onRightClicked) {
            m_onRightClicked();
            return FReply::Handled().release();
        }
    }
    return FReply::Unhandled();
}

std::shared_ptr<FDragDropOperation> SButton::onDragDetected(const FDragDropEvent& event) {
    if (m_onDragDetected) {
        return m_onDragDetected(event);
    }
    return SCompoundWidget::onDragDetected(event);
}

void SButton::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& event) {
    SWidget::onMouseEnter(myGeometry, event);
    if (myGeometry.scale() < 0.85f) return;
    if (m_enabled.Get()) {
        SWidget::setHovered(true);
        updateColorState();
        if (m_onHovered) m_onHovered();
    }
}

void SButton::onMouseLeave(const FMouseEvent& event) {
    SWidget::onMouseLeave(event);
    if (m_geometry.scale() < 0.85f) return;
    if (isHovered() && m_onUnhovered) m_onUnhovered();
    SWidget::setHovered(false);
    updateColorState();
}

bool SButton::containsPoint(const glm::vec2& point) const {
    bool isValid = m_geometry.isRenderValid() || (m_geometry.render.size.x > 0.0f && m_geometry.render.size.y > 0.0f);
    return isValid && m_geometry.contains(point);
}

Ref<SWidget> SButton::hitTestChildren(const glm::vec2& point) {
    if (containsPoint(point)) {
        return Ref<SWidget>(const_cast<SButton*>(this));
    }
    return nullptr;
}

glm::vec2 SButton::computeContentSize() const {
    if (m_content) {
        return m_content->getDesiredSize();
    }
    return {0, 0};
}


void SButton::onArrangeChildren(const Geometry& allottedGeometry) {
    // SButton is naturally a CompoundWidget. We can leverage its arrangement logic
    // which correctly handles horizontal/vertical alignment and padding.
    SCompoundWidget::onArrangeChildren(allottedGeometry);
    
    // Cache the allotted geometry for paint use
    m_AllottedGeometry = allottedGeometry;
}


void SButton::onPaint(const PaintContext& context) const {
    const auto& cs = getComputedStyle();
    float opacity = cs.tryGetAs<float>(StylePropertyIds::Opacity).value_or(1.0f);

    CornerSpec corners = m_style.CornerConfig;
    if (auto spec = cs.tryGetAs<CornerSpec>(StylePropertyIds::Border_CornerSpec)) {
        corners = *spec;
    } else if (auto radius = cs.tryGetAs<float>(StylePropertyIds::Border_Radius)) {
        corners.uniform(*radius);
    }

    glm::vec4 rect = {
        m_geometry.absolutePosition().x,
        m_geometry.absolutePosition().y,
        m_geometry.size().x,
        m_geometry.size().y
    };

    float zoom = m_geometry.scale();
    if (zoom < 0.85f) {
        glm::vec4 drawColor = m_style.Normal.TintColor;
        if (!isEnabled()) {
            drawColor = m_style.Disabled.TintColor;
        }
        drawColor.a *= opacity;
        
        float radius = corners.isSharp() ? 0.0f : corners.topLeft.radius;
        context.renderer.drawRoundedRect(rect, drawColor, radius);
        
        SCompoundWidget::onPaint(context);
        return;
    }

    // Apply Animated Scale (modifies rect for background/border only)
    glm::vec2 scale = m_scaleAnim.current();
    if (scale != glm::vec2(1.0f)) {
        glm::vec2 center = {rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f};
        glm::vec2 size = {rect.z, rect.w};
        glm::vec2 scaledSize = size * scale;
        rect.x = center.x - scaledSize.x * 0.5f;
        rect.y = center.y - scaledSize.y * 0.5f;
        rect.z = scaledSize.x;
        rect.w = scaledSize.y;
    }

    FAdvancedRectEffects effects;
    effects.corners = corners;
    
    // Unified Shadow (Integration with style system)
    glm::vec4 shadowColor = {0, 0, 0, 0.5f};
    glm::vec2 shadowOffset = {0, 4};
    bool hasShadowStyle = false;

    if (auto shadowVal = cs.tryGetAs<FShadow>(StylePropertyIds::ShadowID)) {
        if (!shadowVal->empty()) {
            const auto& stop = shadowVal->front();
            shadowColor = stop.color;
            shadowOffset = stop.offset;
            hasShadowStyle = true;
        }
    }

    // Apply Animated Shadow
    float shadowBlur = m_shadowAnim.current;
    if (shadowBlur > 0.0f || hasShadowStyle) {
        effects.shadowEnabled = 1;
        effects.shadowBlur = shadowBlur;
        effects.shadowColor = shadowColor;
        effects.shadowOffset = shadowOffset;
    }
    
    bool paintedBg = false;
    if (auto fill = cs.tryGetAs<FBackgroundFill>(StylePropertyIds::Background_Fill)) {
        if (const auto* blur = std::get_if<FBlurFill>(&(*fill))) {
            glm::vec4 c = blur->color;
            c.a *= opacity;
            float radius = corners.isSharp() ? 0.0f : corners.topLeft.radius;
            context.renderer.drawBlurredRect(rect, c, blur->strength, radius);
            paintedBg = true;
        } else if (const auto* grad = std::get_if<FLinearGradient>(&(*fill))) {
            if (!grad->stops.empty()) {
                glm::vec4 a = grad->stops.front().color;
                glm::vec4 b = grad->stops.back().color;
                a.a *= opacity;
                b.a *= opacity;
                IUIRenderer::EGradientType gt = IUIRenderer::EGradientType::Horizontal;
                glm::vec2 d = grad->end - grad->start;
                if (std::abs(d.x) < std::abs(d.y)) gt = IUIRenderer::EGradientType::Vertical;
                else if (std::abs(d.x) > 0.0001f && std::abs(d.y) > 0.0001f) gt = IUIRenderer::EGradientType::Diagonal;
                float radius = corners.isSharp() ? 0.0f : corners.topLeft.radius;
                context.renderer.drawGradientRect(rect, a, b, gt, glm::vec4(radius));
                paintedBg = true;
            }
        }
    }

    if (!paintedBg) {
        glm::vec4 drawColor = m_colorAnim.current();
        drawColor.a *= opacity;
        effects.color = drawColor;
    } else {
        effects.color = {0,0,0,0}; // Background already painted
    }

    float borderWidth = cs.tryGetAs<float>(StylePropertyIds::Border_Width).value_or(m_style.BorderWidth);
    if (borderWidth > 0.0f) {
        glm::vec4 borderColor = m_borderColorAnim.current();
        borderColor.a *= opacity;
        effects.borderWidth = borderWidth;
        effects.borderColor = borderColor;
    }

    // Use Advanced Rect for background and border (shadow is disabled for SButton by default)
    context.renderer.drawAdvancedRect(rect, effects);

    if (m_clipToCorners) { // Enabled by default for buttons
        context.pushClipShape(rect, corners);
    }

    if (m_ripple.isVisible()) {
        context.drawRipple(glm::vec2(rect.x, rect.y) + m_ripple.origin, m_ripple.radius, m_ripple.getCurrentColor(), rect);
    }

    if (isFocused()) {
        auto* router = UIApplication::isSet() ? UIApplication::get().getInputRouter() : nullptr;
        if (!router || router->shouldShowFocusRing()) {
            float radius = corners.isSharp() ? 0 : corners.topLeft.radius;
            context.drawFocusRingDefault(rect, radius);
        }
    }
    
    if (context.elementList) {
        context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
    }

    SCompoundWidget::onPaint(context);

    if (context.elementList) {
        context.elementList->PopLayer();
    }

    if (m_clipToCorners) {
        context.popClipShape();
    }
}

void SButton::updateColorState() {
    if (!isEnabled()) {
        m_colorAnim.setTarget(m_style.Disabled.TintColor);
        m_borderColorAnim.setTarget(m_style.BorderDisabled.TintColor);
        m_scaleAnim.setTarget(m_style.NormalScale); 
        m_shadowAnim.setTarget(m_style.NormalShadow);
    } else if (isPressed() && (isHovered() || isFocused())) {
        m_colorAnim.setTarget(m_style.Pressed.TintColor);
        m_borderColorAnim.setTarget(m_style.BorderPressed.TintColor);
        m_scaleAnim.setTarget(m_style.PressedScale);
        m_shadowAnim.setTarget(m_style.PressedShadow);
        if(m_style.IsPaddingAnimated) {
             FMargin p = m_style.PressedPadding;
             m_paddingVecAnim.setTarget({p.Left, p.Top, p.Right, p.Bottom});
        }
    } else if (isHovered() || isFocused()) {
        m_colorAnim.setTarget(m_style.Hovered.TintColor);
        m_borderColorAnim.setTarget(m_style.BorderHovered.TintColor);
        m_scaleAnim.setTarget(m_style.HoveredScale);
        m_shadowAnim.setTarget(m_style.HoveredShadow);
        if(m_style.IsPaddingAnimated) {
             FMargin p = m_style.HoveredPadding;
             m_paddingVecAnim.setTarget({p.Left, p.Top, p.Right, p.Bottom});
        }
    } else {
        m_colorAnim.setTarget(m_style.Normal.TintColor);
        m_borderColorAnim.setTarget(m_style.Border.TintColor);
        m_scaleAnim.setTarget(m_style.NormalScale);
        m_shadowAnim.setTarget(m_style.NormalShadow);
        if(m_style.IsPaddingAnimated) {
             FMargin p = m_style.NormalPadding;
             m_paddingVecAnim.setTarget({p.Left, p.Top, p.Right, p.Bottom});
        }
    }
}

void SButton::invokeOnClicked() {
    for (auto& handler : m_onClickedHandlers) {
        if (handler) handler();
    }
}

} // namespace Engivix::UI




