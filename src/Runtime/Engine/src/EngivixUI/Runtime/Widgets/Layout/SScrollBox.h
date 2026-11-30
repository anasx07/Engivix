#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <algorithm>


namespace Engivix::UI {

class SScrollBox : public SCompoundWidget {
public:
    SScrollBox() {
        clipToBounds(true);
    }

    enum class EOrientation {
        Vertical,
        Horizontal
    };

    SScrollBox& orientation(EOrientation orient) { m_orientation = orient; return *this; }
    SScrollBox& showScrollbar(bool show) { m_showScrollbar = show; return *this; }
    
    // Style
    SScrollBox& style(const FScrollBoxStyle& style) { m_style = style; return *this; }
    SScrollBox& scrollBoxStyle(const FScrollBoxStyle& style) { m_style = style; return *this; }

    /**
     * @brief SScrollBox isolates its children from parent layout passes.
     * 
     * The scrollbox has a fixed viewport size - child content size changes
     * only affect scrolling, not the scrollbox's own size or its ancestors.
     * This prevents full-tree DFS traversal when content inside changes.
     */
    virtual bool isLayoutIsolated() const override { return true; }
    virtual bool canBeCulledByPaint() const override { return false; }
    
    /**
     * @brief ScrollBox arranges its content child manually with viewport clipping
     * and scroll offset translation. Yoga must NOT recurse into content to prevent
     * overwriting the unconstrained virtual content height with clamped viewport dimensions.
     */
    virtual bool shouldYogaRecurseChildren() const override { return false; }
    
    // Callback when user scrolls manually (e.g. for syncing)
    SScrollBox& onUserScrolled(std::function<void(float)> callback) { 
        m_onUserScrolled = callback; 
        return *this; 
    }

    void setScrollOffset(float offset) {
        if (!std::isfinite(offset)) offset = 0.0f; // Safety guard
        
        float maxScroll = std::max(0.0f, m_contentSize - m_viewportSize);
        if (!std::isfinite(maxScroll)) maxScroll = 0.0f;
        
        float newOffset = std::clamp(offset, 0.0f, maxScroll);
        
        if (std::abs(m_scrollOffset - newOffset) > 0.001f) {
            m_scrollOffset = newOffset;
            if (m_targetScrollOffset > maxScroll) m_targetScrollOffset = maxScroll;
            
            // Immediately update child geometry with new scroll translation
            const auto& g = (m_AllottedGeometry.isValid() || m_AllottedGeometry.size().y > 0.0f) ? m_AllottedGeometry : m_geometry;
            if (g.size().x > 0.0f && g.size().y > 0.0f) {
                onArrangeChildren(g);
            }
            invalidate(EInvalidateReason::Paint);
            
            // Stop kinetic scrolling if user manually sets pos (unless set by physics)
            if (!m_kinetic) m_scrollVelocity = 0.0f;
            
            if (m_onUserScrolled) m_onUserScrolled(m_scrollOffset);
        }
    }
    
    float getScrollOffset() const { return m_scrollOffset; }
    float getViewportSize() const { return m_viewportSize; }
    float getContentSize() const { return m_contentSize; }
    
    void smoothScrollTo(float target) {
        float maxOffset = std::max(0.0f, m_contentSize - m_viewportSize);
        if (std::isfinite(maxOffset)) {
            m_targetScrollOffset = std::clamp(target, 0.0f, maxOffset);
        }
        m_smoothScrolling = true;
        invalidate(EInvalidateReason::Paint, false);
    }

    void smoothScrollBy(float delta) {
        if (!m_smoothScrolling) {
            m_targetScrollOffset = m_scrollOffset;
        }
        m_targetScrollOffset += delta;
        float maxOffset = std::max(0.0f, m_contentSize - m_viewportSize);
        if (std::isfinite(maxOffset)) {
            m_targetScrollOffset = std::clamp(m_targetScrollOffset, 0.0f, maxOffset);
        }
        m_smoothScrolling = true;
        invalidate(EInvalidateReason::Paint, false);
    }

    void scrollToEnd() {
        setScrollOffset(m_contentSize);
    }

    virtual void onTick(float deltaTime) override {
        SCompoundWidget::onTick(deltaTime);
        
        // --- Spring-Based Smooth Scrolling (UE5 Slate Physics) ---
        if (m_smoothScrolling) {
            float displacement = m_targetScrollOffset - m_scrollOffset;
            
            if (std::abs(displacement) > 0.05f || std::abs(m_scrollVelocity) > 0.5f) {
                const float springStiffness = 240.0f;
                const float damping = 2.0f * std::sqrt(springStiffness);
                
                float springForce = displacement * springStiffness;
                float dampingForce = -m_scrollVelocity * damping;
                float acceleration = springForce + dampingForce;
                
                m_scrollVelocity += acceleration * deltaTime;
                float newOffset = m_scrollOffset + m_scrollVelocity * deltaTime;
                setScrollOffset(newOffset);
                
                if (std::abs(m_targetScrollOffset - m_scrollOffset) < 0.05f && std::abs(m_scrollVelocity) < 1.0f) {
                    setScrollOffset(m_targetScrollOffset);
                    m_scrollVelocity = 0.0f;
                    m_smoothScrolling = false;
                }
            } else {
                setScrollOffset(m_targetScrollOffset);
                m_smoothScrolling = false;
                m_scrollVelocity = 0.0f;
            }
        }
        
        // --- Kinetic Momentum Scrolling (viscous exponential decay) ---
        if (!m_smoothScrolling && std::abs(m_scrollVelocity) > 1.0f) {
            const float viscousDecay = 7.5f;
            m_scrollVelocity *= std::exp(-viscousDecay * deltaTime);
            
            float newOffset = m_scrollOffset + m_scrollVelocity * deltaTime;
            setScrollOffset(newOffset);
            
            if (std::abs(m_scrollVelocity) < 5.0f) {
                m_scrollVelocity = 0.0f;
            }
        }
    }

    virtual bool needsTick() const override {
        if (m_smoothScrolling || std::abs(m_scrollVelocity) > 1.0f) {
             // UILogger::info("SScrollBox: needsTick=true (animating)");
             return true;
        }
        return SCompoundWidget::needsTick();
    }

    // --- Interactive ---
    // --- Interactive ---
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        // m_lastMousePos is updated by hitTestChildren which runs before click
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            // Check scrollbar hit
            if (isPointInThumb(m_lastMousePos)) {
                m_isDraggingThumb = true;
                m_dragStartOffset = m_scrollOffset;
                m_dragStartMousePos = m_lastMousePos;
                return FReply::Handled().capture();
            }
            // Click on track - jump to position
            if (isPointInTrack(m_lastMousePos)) {
                jumpToPosition(m_lastMousePos);
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isDraggingThumb) {
            m_isDraggingThumb = false;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }
    
    virtual void onDrag(const glm::vec2& mousePos) override {
        m_lastMousePos = mousePos; // Track mouse during drag
        if (m_isDraggingThumb) {
            updateScrollFromDrag(mousePos);
        }
    }
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override { 
        // Base handles setHovered(true)
    }
    
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override { 
        // Base handles setHovered(false)
        m_isThumbHovered = false;
        m_isDraggingThumb = false;
    }

    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override {
        // Accumulate scroll: if already animating, add to current target
        if (!m_smoothScrolling) {
            m_targetScrollOffset = m_scrollOffset;
        }

        const float scrollStep = 48.0f; // Smooth, controllable 2-row scroll per notch
        float delta = scrollEvent.deltaY;
        
        // Safety: ignore non-finite deltas
        if (!std::isfinite(delta)) return FReply::Unhandled();
        
        m_targetScrollOffset -= delta * scrollStep;
        
        // Clamp immediately to prevent excessive targets
        float maxOffset = std::max(0.0f, m_contentSize - m_viewportSize);
        if (std::isfinite(maxOffset)) {
            m_targetScrollOffset = std::clamp(m_targetScrollOffset, 0.0f, maxOffset);
        }
        
        m_smoothScrolling = true;
        m_scrollVelocity = 0.0f; // Mouse wheel overrides current kinetic motion

        // Request immediate repaint/tick update
        invalidate(EInvalidateReason::Paint, false);
        
        return FReply::Handled();
    }
    
    // Override hit testing - prioritize content but return self for scrollbar OR background
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        const auto& g = m_AllottedGeometry;
        if (point.x < g.absolutePosition().x || point.x > g.absolutePosition().x + g.size().x ||
            point.y < g.absolutePosition().y || point.y > g.absolutePosition().y + g.size().y) {
            return nullptr;
        }

        m_lastMousePos = point; // Always track mouse position
        m_isThumbHovered = isPointInThumb(point);
        
        // If clicking on scrollbar area, return self
        if (m_showScrollbar && m_contentSize > m_viewportSize && isPointInTrack(point)) {
            return AsShared();
        }
        
        // Try content
        auto childHit = SCompoundWidget::hitTestChildren(point);
        if (childHit) {
            return childHit;
        }

        // If content missed, but we are within the scrollbox details, return self to capture scrolling
        // (This detects hits on padding/spacing/empty areas within the scrollbox)
        if (m_viewportSize > 0) { // Only if valid
            return AsShared();
        }
        
        return nullptr;
    }

    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override {
        if (!m_content) return {0.0f, 0.0f};

        glm::vec2 contentDesired = m_content->getDesiredSize();
        float sbThick = m_showScrollbar ? m_style.Thickness : 0.0f;

        glm::vec2 result;
        if (m_orientation == EOrientation::Vertical) {
            // Width follows content, Height is flexible (using small minimum to allow parent to shrink it)
            result = { contentDesired.x + sbThick, 10.0f };
        } else {
            result = { 10.0f, contentDesired.y + sbThick };
        }
        return result;
    }

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        // Content inside SScrollBox is arranged manually by onArrangeChildren (shouldYogaRecurseChildren == false).
        // Account for scrollbar thickness in padding for Yoga layout so external sizing respects scrollbar space.
        bool bHasScrollbar = m_showScrollbar && (m_contentSize > m_viewportSize);
        FMargin p = getPadding();
        if (m_orientation == EOrientation::Vertical) {
            float rightPadding = p.Right + (bHasScrollbar ? m_style.Thickness : 0.0f);
            YGNodeStyleSetPadding(m_yogaNode, YGEdgeRight, rightPadding);
        } else {
            float bottomPadding = p.Bottom + (bHasScrollbar ? m_style.Thickness : 0.0f);
            YGNodeStyleSetPadding(m_yogaNode, YGEdgeBottom, bottomPadding);
        }
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        m_AllottedGeometry.lifecycle = WidgetLifecycle::LayoutValid;
        m_geometry = allottedGeometry;
        m_geometry.lifecycle = WidgetLifecycle::LayoutValid;
        
        if (!m_content) return;

        const auto& cs = getComputedStyle();
        FMargin padding = cs.tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));
        float scale = allottedGeometry.scale();
        FMargin scaledPadding = padding * scale;
        
        glm::vec2 contentDesired = m_content->getDesiredSize() * scale;
        Geometry contentGeo;
        
        float viewW = allottedGeometry.size().x - scaledPadding.horizontal();
        float viewH = allottedGeometry.size().y - scaledPadding.vertical();
        
        float scaledThickness = m_style.Thickness * scale;

        if (m_orientation == EOrientation::Vertical) {
            m_contentSize = std::max(contentDesired.y, viewH);
            m_viewportSize = std::max(0.0f, viewH);
            bool bHasScrollbar = m_showScrollbar && (contentDesired.y > viewH);
            contentGeo.render.size.x = std::max(0.0f, viewW - (bHasScrollbar ? scaledThickness : 0));
            contentGeo.render.size.y = m_contentSize;
        } else {
            m_contentSize = std::max(contentDesired.x, viewW);
            m_viewportSize = std::max(0.0f, viewW);
            bool bHasScrollbar = m_showScrollbar && (contentDesired.x > viewW);
            contentGeo.render.size.x = m_contentSize;
            contentGeo.render.size.y = std::max(0.0f, viewH - (bHasScrollbar ? scaledThickness : 0));
        }
        
        contentGeo.local.size = contentGeo.render.size; // FIX: Ensure layout size matches render size so hit testing works!
        
        clampScrollOffset();
        
        contentGeo.render.absolutePosition = allottedGeometry.absolutePosition();
        contentGeo.render.absolutePosition.x += scaledPadding.Left;
        contentGeo.render.absolutePosition.y += scaledPadding.Top;

        if (m_orientation == EOrientation::Vertical) {
            contentGeo.render.absolutePosition.y -= m_scrollOffset;
        } else {
            contentGeo.render.absolutePosition.x -= m_scrollOffset;
        }
        contentGeo.render.scale = allottedGeometry.scale();
        contentGeo.render.isValid = true;
        contentGeo.lifecycle = WidgetLifecycle::LayoutValid;
        
        m_content->arrangeChildren(contentGeo);
    }

    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        const auto& cs = getComputedStyle();
        FMargin padding = cs.tryGetAs<FMargin>(StylePropertyIds::Padding).value_or(FMargin(0));
        float scale = m_AllottedGeometry.scale();
        FMargin scaledPadding = padding * scale;

        bool bHasScrollbar = m_showScrollbar && (m_contentSize > m_viewportSize + 0.5f);
        float scaledThickness = m_style.Thickness * scale;

        glm::vec4 clipRect = {
            m_AllottedGeometry.absolutePosition().x + scaledPadding.Left,
            m_AllottedGeometry.absolutePosition().y + scaledPadding.Top,
            std::max(0.0f, m_AllottedGeometry.size().x - scaledPadding.horizontal() - (bHasScrollbar && m_orientation == EOrientation::Vertical ? scaledThickness : 0)),
            std::max(0.0f, m_AllottedGeometry.size().y - scaledPadding.vertical() - (bHasScrollbar && m_orientation == EOrientation::Horizontal ? scaledThickness : 0))
        };
        
        if (clipRect.z > 0.001f && clipRect.w > 0.001f) {
            context.renderer.pushClipRect(clipRect);
            SCompoundWidget::onPaint(context);
            context.renderer.popClipRect();
        } else {
            // Fallback: still paint children even if clipRect calculation had an anomaly
            SCompoundWidget::onPaint(context);
        }
        
        // Draw scrollbar on top
        if (bHasScrollbar) {
            drawScrollbar(context);
        }
    }

public:
    bool isPointInThumb(const glm::vec2& p) const {
        if (!m_showScrollbar || m_contentSize <= m_viewportSize) return false;
        glm::vec4 thumb = getThumbRect();
        return p.x >= thumb.x && p.x <= thumb.x + thumb.z &&
               p.y >= thumb.y && p.y <= thumb.y + thumb.w;
    }
    
    bool isPointInTrack(const glm::vec2& p) const {
        // Simplified check: is it in the scrollbar lane?
        if (!m_showScrollbar || m_contentSize <= m_viewportSize) return false;
        const auto& g = m_AllottedGeometry;
        float scale = g.scale();
        float scaledThickness = m_style.Thickness * scale;

        if (m_orientation == EOrientation::Vertical) {
            float trackX = g.absolutePosition().x + g.size().x - scaledThickness;
            return p.x >= trackX && p.x <= trackX + scaledThickness &&
                   p.y >= g.absolutePosition().y && p.y <= g.absolutePosition().y + g.size().y;
        }
        return false; 
    }

private:
    void clampScrollOffset() {
        float maxScroll = std::max(0.0f, m_contentSize - m_viewportSize);
        m_scrollOffset = std::clamp(m_scrollOffset, 0.0f, maxScroll);
    }
    
    void jumpToPosition(const glm::vec2& p) {
        // Calculate scroll percentage based on click position relative to track
        // Simple implementation: Center thumb on click? Or Page Jump?
        // Let's do simple ratio jump for now
        float ratio = 0.0f;
        const auto& g = m_AllottedGeometry;
        if (m_orientation == EOrientation::Vertical) {
            ratio = (p.y - g.absolutePosition().y) / g.size().y;
        } else {
            ratio = (p.x - g.absolutePosition().x) / g.size().x;
        }
        float maxScroll = std::max(0.0f, m_contentSize - m_viewportSize);
        setScrollOffset(ratio * maxScroll);
    }
    
    void updateScrollFromDrag(const glm::vec2& p) {
        float delta = 0.0f;
        const auto& g = m_AllottedGeometry;
        float trackSize = (m_orientation == EOrientation::Vertical) ? g.size().y : g.size().x;
        float thumbSize = (m_viewportSize / m_contentSize) * trackSize;
        float trackScrollable = trackSize - thumbSize;
        
        if (trackScrollable <= 0.001f || m_contentSize <= 0.001f) return;
        
        if (m_orientation == EOrientation::Vertical) {
            delta = p.y - m_dragStartMousePos.y;
        } else {
            delta = p.x - m_dragStartMousePos.x;
        }
        
        float scrollPerPixel = (m_contentSize - m_viewportSize) / trackScrollable;
        setScrollOffset(m_dragStartOffset + delta * scrollPerPixel);
    }

    glm::vec4 getThumbRect() const {
        const auto& g = m_AllottedGeometry;
        float scale = g.scale();
        float scaledThickness = m_style.Thickness * scale;
        float trackSize = (m_orientation == EOrientation::Vertical) ? g.size().y : g.size().x;
        
        // Thumb size ratio
        float ratio = (m_contentSize > 0.001f) ? std::min(1.0f, m_viewportSize / m_contentSize) : 1.0f;
        float thumbSize = trackSize * ratio;
        thumbSize = std::max(m_style.ThumbMinSize * scale, thumbSize); // Min size
        
        float maxScroll = std::max(0.0f, m_contentSize - m_viewportSize);
        float scrollRatio = (maxScroll > 0) ? m_scrollOffset / maxScroll : 0.0f;
        float thumbPos = scrollRatio * (trackSize - thumbSize);
        
        if (m_orientation == EOrientation::Vertical) {
            return {
                g.absolutePosition().x + g.size().x - scaledThickness,
                g.absolutePosition().y + thumbPos,
                scaledThickness,
                thumbSize
            };
        } else {
            return {
                g.absolutePosition().x + thumbPos,
                g.absolutePosition().y + g.size().y - scaledThickness,
                thumbSize,
                scaledThickness
            };
        }
    }

    void drawScrollbar(const PaintContext& context) const {
        const auto& g = m_AllottedGeometry;
        float scale = g.scale();
        float scaledThickness = m_style.Thickness * scale;
        
        // Track
        glm::vec4 trackRect;
        if (m_orientation == EOrientation::Vertical) {
            trackRect = {
                g.absolutePosition().x + g.size().x - scaledThickness,
                g.absolutePosition().y,
                scaledThickness,
                g.size().y
            };
        } else {
            trackRect = {
                g.absolutePosition().x,
                g.absolutePosition().y + g.size().y - scaledThickness,
                g.size().x,
                scaledThickness
            };
        }
        
        // Draw Track
        if (m_style.TrackBrush.Type == EBrushType::Color) {
             context.renderer.drawRect(trackRect, m_style.TrackBrush.TintColor);
        }
        
        // Thumb logic
        float trackSize = (m_orientation == EOrientation::Vertical) ? g.size().y : g.size().x;
        float ratio = (m_contentSize > 0.001f) ? std::min(1.0f, m_viewportSize / m_contentSize) : 1.0f;
        float thumbSize = std::max(m_style.ThumbMinSize * scale, trackSize * ratio);
        thumbSize = std::min(thumbSize, trackSize); // Never larger than track
        float maxScroll = std::max(0.001f, m_contentSize - m_viewportSize);
        float scrollRatio = std::clamp(m_scrollOffset / maxScroll, 0.0f, 1.0f);
        float thumbPos = scrollRatio * std::max(0.0f, trackSize - thumbSize);
        
        glm::vec4 thumbRect;
        if (m_orientation == EOrientation::Vertical) {
             thumbRect = {
                g.absolutePosition().x + g.size().x - scaledThickness,
                g.absolutePosition().y + thumbPos,
                scaledThickness,
                thumbSize
            };
        } else {
             thumbRect = {
                g.absolutePosition().x + thumbPos,
                g.absolutePosition().y + g.size().y - scaledThickness,
                thumbSize,
                scaledThickness
            };
        }
        
        // Select Brush
        const FBrush* brush = &m_style.ThumbBrush;
        if (m_isDraggingThumb) brush = &m_style.ThumbDraggingBrush;
        else if (m_isThumbHovered) brush = &m_style.ThumbHoveredBrush;
        
        if (brush->Type == EBrushType::Color) {
             context.renderer.drawRoundedRect(thumbRect, brush->TintColor, m_style.ThumbRoundness);
        }
    }

    EOrientation m_orientation = EOrientation::Vertical;
    bool m_showScrollbar = true;
    FScrollBoxStyle m_style; // Default constructed with defaults
    // float m_scrollbarWidth = 10.0f; // REMOVED (Use m_style.Thickness)
    float m_scrollOffset = 0.0f;
    float m_scrollVelocity = 0.0f;
    bool m_kinetic = false;
    
    // Layout cache
    float m_contentSize = 0.0f;
    float m_viewportSize = 0.0f;
    
    // Interaction
    std::function<void(float)> m_onUserScrolled;
    bool m_isThumbHovered = false;
    bool m_isDraggingThumb = false;
    float m_dragStartOffset = 0.0f;
    glm::vec2 m_dragStartMousePos = {0,0};
    glm::vec2 m_lastMousePos = {0,0};
    
    // Smooth scrolling
    float m_targetScrollOffset = 0.0f;
    bool m_smoothScrolling = false;
};

} // namespace Engivix::UI




