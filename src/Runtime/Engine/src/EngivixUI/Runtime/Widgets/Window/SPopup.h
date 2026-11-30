#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "Platform/WindowUtils.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Managers/PopupManager.h"
#include <functional>
#include <cmath>
#include <algorithm>

namespace Engivix::UI {

enum class EPopupSlideDirection {
    None,
    Up,
    Down,
    Left,
    Right
};

// A simple popup that appears at a position
class SPopup : public SCompoundWidget {
public:
    using FOnDismiss = std::function<void()>;
    
    // Style setter - unified fluent API (no more pointer overload)
    SPopup& style(const FPopupStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Standard API
    SPopup& font(std::shared_ptr<IFontRenderer> fr) {
         m_fontRenderer = std::move(fr);
         return *this;
    }
    
    SPopup& content(Ref<SWidget> c) {
        m_innerContent = c;
        SCompoundWidget::setContent(c);
        return *this;
    }
    
    // Alias for builder compatibility
    SPopup& setContent(Ref<SWidget> c) {
        return content(c);
    }
    
    SPopup& slideDirection(EPopupSlideDirection dir) {
        m_slideDirection = dir;
        if (dir != EPopupSlideDirection::None) {
            m_animationProgress = 0.0f;
            m_ProgressSpring.current = 0.0f;
            m_ProgressSpring.target = 1.0f;
            m_ProgressSpring.velocity = 0.0f;
            m_ProgressSpring.active = true;
        } else {
            m_animationProgress = 1.0f;
            m_ProgressSpring.active = false;
        }
        return *this;
    }

    SPopup& animationSpeed(float speed) {
        m_animationSpeed = speed;
        return *this;
    }

    SPopup& animated(bool enable) {
        m_animated = enable;
        return *this;
    }

    SPopup& spring(float stiffness, float dampingRatio) {
        m_springStiffness = stiffness;
        m_springDamping = dampingRatio;
        return *this;
    }

    bool isClosing() const { return m_isClosing; }

    void cancelClosing() {
        m_isClosing = false;
        invalidateLayout();
    }

    float easedProgress() const {
        return m_animationProgress;
    }

    void show(const glm::vec2& position) {
        m_position = position;
        setVisibility(EVisibility::Visible);
        m_isClosing = false;

        if (m_animated) {
            m_ProgressSpring.current = 0.0f;
            m_ProgressSpring.target = 1.0f;
            m_ProgressSpring.velocity = 0.0f;
            m_ProgressSpring.active = true;
            m_animationProgress = 0.0f;
        } else {
            m_ProgressSpring.current = 1.0f;
            m_ProgressSpring.target = 1.0f;
            m_ProgressSpring.velocity = 0.0f;
            m_ProgressSpring.active = false;
            m_animationProgress = 1.0f;
            if (m_innerContent) {
                m_innerContent->setOpacity(1.0f);
            }
        }
        invalidateLayout();
    }
    
    void performFinalHide() {
        auto keepAlive = AsShared();
        setVisibility(EVisibility::Hidden);
        if (keepAlive) {
            PopupManager::get().removePopup(keepAlive);
        }
        if (m_onDismiss) m_onDismiss();
    }

    void hide() {
        if (!m_animated) {
            performFinalHide();
            return;
        }
        if (!m_isClosing) {
            m_isClosing = true;
            m_ProgressSpring.target = 0.0f;
            m_ProgressSpring.active = true;
            invalidateLayout();
        }
    }
    
    SPopup& onDismiss(FOnDismiss handler) {
        m_onDismiss = handler;
        return *this;
    }
    
    SPopup& draggableHeaderHeight(float h) {
        m_draggableHeaderHeight = h;
        return *this;
    }
    
    SPopup& keepBackgroundInInitialPlace(bool b) {
        m_keepBackgroundInInitialPlace = b;
        return *this;
    }
    
    void construct() {
        setContent(m_innerContent);
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        glm::vec2 size = SWidget::computeDesiredSize();
        const FPopupStyle& s = m_style;
        size.x += s.Padding.Left + s.Padding.Right;
        size.y += s.Padding.Top + s.Padding.Bottom;
        return size;
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        const FPopupStyle& s = m_style;

        glm::vec2 finalSize = allottedGeometry.isValid() ? allottedGeometry.render.size : computeDesiredSize();
        glm::vec2 finalPos = allottedGeometry.isValid() ? allottedGeometry.render.absolutePosition : m_position;
        finalPos += m_dragOffset; // Add relative dragging offset

        // Apply slide animation offset
        if (m_slideDirection != EPopupSlideDirection::None) {
            float t = 1.0f - easedProgress();
            if (m_slideDirection == EPopupSlideDirection::Up) {
                finalPos.y += t * finalSize.y;
            } else if (m_slideDirection == EPopupSlideDirection::Down) {
                finalPos.y -= t * finalSize.y;
            } else if (m_slideDirection == EPopupSlideDirection::Left) {
                finalPos.x += t * finalSize.x;
            } else if (m_slideDirection == EPopupSlideDirection::Right) {
                finalPos.x -= t * finalSize.x;
            }
        }

        Geometry popupGeo;
        popupGeo.local.localPosition = finalPos;
        popupGeo.local.size = finalSize;
        popupGeo.local.scale = allottedGeometry.scale();

        popupGeo.render.absolutePosition = finalPos;
        popupGeo.render.size = finalSize;
        popupGeo.render.scale = allottedGeometry.scale();
        popupGeo.render.isValid = true;
        popupGeo.lifecycle = WidgetLifecycle::LayoutValid;

        m_geometry = popupGeo;

        if (m_content) {
            Geometry contentGeo;
            contentGeo.local.localPosition = {s.Padding.Left, s.Padding.Top};
            contentGeo.local.size = {
                finalSize.x - s.Padding.Left - s.Padding.Right,
                finalSize.y - s.Padding.Top - s.Padding.Bottom
            };
            contentGeo.local.scale = popupGeo.render.scale;

            contentGeo.render.absolutePosition = popupGeo.render.absolutePosition + glm::vec2(s.Padding.Left, s.Padding.Top);
            contentGeo.render.size = contentGeo.local.size;
            contentGeo.render.scale = popupGeo.render.scale;
            contentGeo.render.isValid = true;
            contentGeo.lifecycle = WidgetLifecycle::LayoutValid;

            m_content->arrangeChildren(contentGeo);
        }
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!isVisible()) return;

        const FPopupStyle& s = m_style;

        const auto& geo = m_geometry;
        geo.assertRenderValid();
        glm::vec4 rect = {
            geo.absolutePosition().x,
            geo.absolutePosition().y,
            geo.size().x,
            geo.size().y
        };
        
        float opacityMult = m_animationProgress;
        glm::vec4 shadowColor = s.ShadowColor;
        shadowColor.a *= opacityMult;

        glm::vec4 backgroundColor = s.Background;
        backgroundColor.a *= opacityMult;
        
        // Draw background in initial place if configured and dragged
        if (m_keepBackgroundInInitialPlace && glm::length(m_dragOffset) > 0.01f) {
            glm::vec2 initialPos = geo.absolutePosition() - m_dragOffset;
            glm::vec4 initialRect = {
                initialPos.x,
                initialPos.y,
                geo.size().x,
                geo.size().y
            };

            // Shadow for the placeholder background
            WindowUtils::drawShadow(context.renderer, initialRect, s.ShadowOffset, shadowColor * 0.4f);

            // Slightly dimmed background to represent the footprint
            glm::vec4 placeholderBg = backgroundColor;
            placeholderBg.a *= 0.5f;

            if (s.CornerRadius > 0) {
                context.renderer.drawRoundedRect(initialRect, placeholderBg, s.CornerRadius);
                if (s.BorderWidth > 0.0f) {
                    glm::vec4 borderColor = s.BorderColor * glm::vec4(1.0f, 1.0f, 1.0f, 0.4f);
                    borderColor.a *= opacityMult;
                    context.renderer.drawRoundedRectOutline(initialRect, borderColor, s.CornerRadius, s.BorderWidth);
                }
            } else {
                context.renderer.drawRect(initialRect, placeholderBg);
                if (s.BorderWidth > 0.0f) {
                    glm::vec4 borderColor = s.BorderColor * glm::vec4(1.0f, 1.0f, 1.0f, 0.4f);
                    borderColor.a *= opacityMult;
                    context.renderer.drawRoundedRectOutline(initialRect, borderColor, 0.0f, s.BorderWidth);
                }
            }
        }
        
        // Shadow
        WindowUtils::drawShadow(context.renderer, rect, s.ShadowOffset, shadowColor);
        
        // Background
        if (s.CornerRadius > 0) {
            context.renderer.drawRoundedRect(rect, backgroundColor, s.CornerRadius);
        } else {
            context.renderer.drawRect(rect, backgroundColor);
        }
        
        // Content
        SCompoundWidget::onPaint(context);
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (!isVisible()) return nullptr;
        if (m_isClosing) return nullptr;

        const auto& geo = m_geometry;
        if (!geo.isValid()) return nullptr;
        
        if (WindowUtils::isPointInBounds(point, geo)) {
            auto result = SCompoundWidget::hitTestChildren(point);
            return result ? result : AsShared();
        }
        return nullptr;
    }

    virtual FReply onPreviewMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_draggableHeaderHeight > 0.0f) {
            const auto& geo = m_geometry;
            glm::vec2 pos = geo.absolutePosition();
            glm::vec2 size = geo.size();
            if (mouseEvent.position.x >= pos.x && mouseEvent.position.x <= pos.x + size.x &&
                mouseEvent.position.y >= pos.y && mouseEvent.position.y <= pos.y + m_draggableHeaderHeight) {
                m_isDragging = true;
                m_dragStart = mouseEvent.position;
                m_dragStartOffset = m_dragOffset;
                return FReply::Handled().setFocus().capture();
            }
        }
        return SCompoundWidget::onPreviewMouseButtonDown(myGeometry, mouseEvent);
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_draggableHeaderHeight > 0.0f) {
            const auto& geo = m_geometry;
            glm::vec2 pos = geo.absolutePosition();
            glm::vec2 size = geo.size();
            if (mouseEvent.position.x >= pos.x && mouseEvent.position.x <= pos.x + size.x &&
                mouseEvent.position.y >= pos.y && mouseEvent.position.y <= pos.y + m_draggableHeaderHeight) {
                m_isDragging = true;
                m_dragStart = mouseEvent.position;
                m_dragStartOffset = m_dragOffset;
                return FReply::Handled().setFocus().capture();
            }
        }
        return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isDragging) {
            m_isDragging = false;
            setCursor(ECursorType::Arrow);
            UIApplication::get().requestCursor(ECursorType::Arrow);
            return FReply::Handled().release();
        }
        return SCompoundWidget::onMouseButtonUp(myGeometry, mouseEvent);
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_isDragging) {
            setCursor(ECursorType::Hand);
            UIApplication::get().requestCursor(ECursorType::Hand);
        } else if (m_draggableHeaderHeight > 0.0f) {
            const auto& geo = m_geometry;
            glm::vec2 pos = geo.absolutePosition();
            glm::vec2 size = geo.size();
            if (mouseEvent.position.x >= pos.x && mouseEvent.position.x <= pos.x + size.x &&
                mouseEvent.position.y >= pos.y && mouseEvent.position.y <= pos.y + m_draggableHeaderHeight) {
                setCursor(ECursorType::Hand);
                UIApplication::get().requestCursor(ECursorType::Hand);
            } else {
                setCursor(ECursorType::Arrow);
                UIApplication::get().requestCursor(ECursorType::Arrow);
            }
        }
        SCompoundWidget::onMouseMove(myGeometry, mouseEvent);
    }

    virtual void onDrag(const glm::vec2& mousePos) override {
        if (m_isDragging) {
            m_dragOffset = m_dragStartOffset + (mousePos - m_dragStart);
            invalidateLayout();
            setCursor(ECursorType::Hand);
            UIApplication::get().requestCursor(ECursorType::Hand);
        }
    }

    virtual void onPopupDismissed() override {
        if (m_isDragging) return; // Prevent closing popup while actively dragging it
        hide();
    }

    virtual bool needsTick() const override {
        if (m_ProgressSpring.active) {
            return true;
        }
        return SCompoundWidget::needsTick();
    }

    virtual void onTick(float deltaTime) override {
        if (m_ProgressSpring.active) {
            float dt = std::min(deltaTime, 0.05f);
            float speedScale = std::max(0.1f, m_animationSpeed / 4.0f);
            m_ProgressSpring.update(dt * speedScale, m_springStiffness, m_springDamping);
            m_animationProgress = m_ProgressSpring.current;

            if (m_isClosing && (!m_ProgressSpring.active || m_animationProgress <= 0.05f)) {
                performFinalHide();
            }
            
            if (m_innerContent) {
                m_innerContent->setOpacity(std::clamp(m_animationProgress, 0.0f, 1.0f));
            }
            invalidateLayout();
        }
        SCompoundWidget::onTick(deltaTime);
    }

private:
    glm::vec2 m_position{0, 0};
    Ref<SWidget> m_innerContent;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr; 
    FPopupStyle m_style;
    FOnDismiss m_onDismiss;
    
    float m_draggableHeaderHeight = 0.0f;
    bool m_isDragging = false;
    bool m_keepBackgroundInInitialPlace = false;
    glm::vec2 m_dragStart{0, 0};
    glm::vec2 m_dragOffset{0, 0};
    glm::vec2 m_dragStartOffset{0, 0};
    
    EPopupSlideDirection m_slideDirection = EPopupSlideDirection::None;
    FSpring1D m_ProgressSpring;
    float m_animationProgress = 1.0f;
    bool m_isClosing = false;
    float m_animationSpeed = 4.0f;
    bool m_animated = true;
    float m_springStiffness = 650.0f; // Fast, snappy, responsive (~80-100ms)
    float m_springDamping = 0.88f;    // Near-critical damping: smooth settle without sluggish wobble
    
    // static inline FPopupStyle s_defaultStyle;
};

} // namespace Engivix::UI





