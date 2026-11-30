#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <glm/glm.hpp>

namespace Engivix::UI {

// SBox - A container that applies padding, size overrides, and content alignment
// Similar to Unreal's SBox
class SBox : public SCompoundWidget {
public:
    SBox() {
        m_visibility = EVisibility::SelfHitTestInvisible;
    }
public:
    SBox& padding(const FMargin& m) { SCompoundWidget::padding(m); return *this; }
    SBox& padding(float uniform) { return padding(FMargin(uniform)); }
    SBox& padding(float h, float v) { return padding(FMargin(h, v)); }
    SBox& padding(float l, float t, float r, float b) { return padding(FMargin(l, t, r, b)); }

    SBox& p(const FMargin& m) { return padding(m); }
    SBox& p(float val) { return padding(val); }
    SBox& p(float h, float v) { return padding(h, v); }
    SBox& p(float l, float t, float r, float b) { return padding(l, t, r, b); }

    // Builder pattern for properties (Legacy setters)
    SBox& setPadding(const FMargin& p) { return padding(p); }
    SBox& setPadding(float p) { return padding(p); }
    
    SBox& widthOverride(float w) { m_widthOverride = w; invalidateLayout(); return *this; }
    SBox& w(float val) { return widthOverride(val); }
    SBox& heightOverride(float h) { m_heightOverride = h; invalidateLayout(); return *this; }
    SBox& h(float val) { return heightOverride(val); }
    SBox& minWidth(float w) { m_minWidth = w; invalidateLayout(); return *this; }
    SBox& minW(float val) { return minWidth(val); }
    SBox& minHeight(float h) { m_minHeight = h; invalidateLayout(); return *this; }
    SBox& minH(float val) { return minHeight(val); }
    SBox& maxWidth(float w) { m_maxWidth = w; invalidateLayout(); return *this; }
    SBox& maxW(float val) { return maxWidth(val); }
    SBox& maxHeight(float h) { m_maxHeight = h; invalidateLayout(); return *this; }
    SBox& maxH(float val) { return maxHeight(val); }
    
    virtual SWidget& autoWidth() override { m_widthOverride = -1.0f; invalidateLayout(); return *this; }
    virtual SWidget& autoHeight() override { m_heightOverride = -1.0f; invalidateLayout(); return *this; }

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        // Base handles Padding and Alignment
        SCompoundWidget::syncYogaStyle();

        // Apply SBox Overrides
        if (m_widthOverride >= 0.0f) {
            YGNodeStyleSetWidth(m_yogaNode, m_widthOverride);
            YGNodeStyleSetFlexGrow(m_yogaNode, 0.0f);
            YGNodeStyleSetFlexBasis(m_yogaNode, m_widthOverride);
        } else {
            YGNodeStyleSetWidthAuto(m_yogaNode);
        }

        if (m_heightOverride >= 0.0f) {
            YGNodeStyleSetHeight(m_yogaNode, m_heightOverride);
            YGNodeStyleSetFlexGrow(m_yogaNode, 0.0f);
            YGNodeStyleSetFlexBasis(m_yogaNode, m_heightOverride);
        } else {
            YGNodeStyleSetHeightAuto(m_yogaNode);
        }

        if (m_minWidth >= 0.0f) YGNodeStyleSetMinWidth(m_yogaNode, m_minWidth);
        if (m_minHeight >= 0.0f) YGNodeStyleSetMinHeight(m_yogaNode, m_minHeight);
        if (m_maxWidth >= 0.0f) YGNodeStyleSetMaxWidth(m_yogaNode, m_maxWidth);
        if (m_maxHeight >= 0.0f) YGNodeStyleSetMaxHeight(m_yogaNode, m_maxHeight);
    }

    // Sets content and returns this for chaining
    SBox& operator[](Ref<SWidget> content) {
        setContent(content);
        return *this;
    }

    virtual glm::vec2 computeContentSize() const override {
        glm::vec2 childSize = SCompoundWidget::computeContentSize();
        
        float w = (m_widthOverride > 0) ? m_widthOverride : childSize.x;
        float h = (m_heightOverride > 0) ? m_heightOverride : childSize.y;
        
        // Apply min constraints
        if (m_minWidth > 0 && w < m_minWidth) w = m_minWidth;
        if (m_minHeight > 0 && h < m_minHeight) h = m_minHeight;
        
        // Apply max constraints
        if (m_maxWidth > 0 && w > m_maxWidth) w = m_maxWidth;
        if (m_maxHeight > 0 && h > m_maxHeight) h = m_maxHeight;
        
        return {w, h};
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;

        if (!m_content || !m_content->isVisible()) return;

        FMargin padding = getPadding();

        float scaleVal = allottedGeometry.scale();
        padding = padding * scaleVal;

        // Inner area after padding
        float innerX = allottedGeometry.absolutePosition().x + padding.Left;
        float innerY = allottedGeometry.absolutePosition().y + padding.Top;
        float innerW = allottedGeometry.size().x - padding.Left - padding.Right;
        float innerH = allottedGeometry.size().y - padding.Top - padding.Bottom;
        
        // Apply max constraints to inner area (scaled)
        if (m_maxWidth > 0 && innerW > m_maxWidth * scaleVal) {
            innerW = m_maxWidth * scaleVal;
        }
        if (m_maxHeight > 0 && innerH > m_maxHeight * scaleVal) {
            innerH = m_maxHeight * scaleVal;
        }
        
        if (innerW < 0) innerW = 0;
        if (innerH < 0) innerH = 0;
        
        // Get child's desired size for alignment (Scaled to physical pixels)
        glm::vec2 childDesired = m_content->getDesiredSize() * scaleVal;
        
        // Calculate final child size based on alignment
        float childW = innerW;
        float childH = innerH;
        
        if (m_hAlign != HAlign::Fill) {
            childW = std::min(childDesired.x, innerW);
        }
        if (m_vAlign != VAlign::Fill) {
            childH = std::min(childDesired.y, innerH);
        }
        
        // Calculate position based on alignment
        float childX = innerX;
        float childY = innerY;
        
        switch (m_hAlign) {
            case HAlign::Center:
                childX = innerX + std::floor((innerW - childW) / 2.0f);
                break;
            case HAlign::Right:
                childX = innerX + (innerW - childW);
                break;
            default: break;
        }
        
        switch (m_vAlign) {
            case VAlign::Center:
                childY = innerY + std::floor((innerH - childH) / 2.0f);
                break;
            case VAlign::Bottom:
                childY = innerY + (innerH - childH);
                break;
            default: break;
        }
        
        Geometry childGeo;
        childGeo.render.absolutePosition = {childX, childY};
        childGeo.render.size = {childW, childH};
        childGeo.render.scale = scaleVal;
        childGeo.render.isValid = true;
        childGeo.lifecycle = WidgetLifecycle::LayoutValid;
        
        m_content->arrangeChildren(childGeo);
    }

    // Hit Testing: SBox is transparent - only returns child hits, never itself.
    // This prevents hover interruptions when moving through padding areas.
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (m_content && m_content->isVisible()) {
            auto result = m_content->hitTestChildren(point);
            if (result) return result;
        }
        // Return nullptr instead of self - SBox doesn't consume hits
        return nullptr;
    }

private:
    float m_widthOverride = -1.0f;
    float m_heightOverride = -1.0f;
    float m_minWidth = -1.0f;
    float m_minHeight = -1.0f;
    float m_maxWidth = -1.0f;
    float m_maxHeight = -1.0f;
};

} // namespace Engivix::UI




