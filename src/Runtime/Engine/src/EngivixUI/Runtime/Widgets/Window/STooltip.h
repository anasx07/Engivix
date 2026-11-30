#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/TextStyles.h"
#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include <string>

#include <chrono>

namespace Engivix::UI {

// Unified tooltip widget - displays text on hover
// Located in WindowWidgets as it's rendered as an overlay
class STooltip : public SLeafWidget {
public:
    STooltip& text(const std::string& t) {
        m_text = t;
        invalidateLayout();
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    STooltip& style(const FTooltipStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Standard API
    STooltip& font(std::shared_ptr<IFontRenderer> fr) {
        if (!fr) {
             ENG_UI_ASSET_INVALID(EAssetType::Font, "STooltip::font(nullptr)");
        }
        m_fontRenderer = std::move(fr);
        return *this;
    }

    // Safety construct
    void construct() {}
    
    void show(const glm::vec2& position) {
        m_targetPos = position;
        m_openTime = std::chrono::steady_clock::now();
        m_visible = true;
    }
    
    void hide() {
        m_visible = false;
    }
    
    STooltip& setVisible(bool v) { 
        if (v && !m_visible) {
             m_openTime = std::chrono::steady_clock::now();
        }
        m_visible = v;
        return *this;
    }
    STooltip& visible(bool v) { return setVisible(v); }
    bool isVisible() const { return m_visible; }
    // Deprecated
    bool isTooltipVisible() const { return m_visible; }
    
    virtual glm::vec2 computeDesiredSize() const override {
        float textWidth = TextUtils::measureTextWidth(m_fontRenderer, m_text);
        float lineHeight = TextUtils::getLineHeight(m_fontRenderer);
        
        return {
            textWidth + m_style.Padding.horizontal(),
            lineHeight + m_style.Padding.vertical()
        };
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        glm::vec2 size = computeDesiredSize();
        Geometry geo;

        // If allotted geometry is valid (provided by PopupManager)
        if (allottedGeometry.render.isValid) {
            geo.local.localPosition = allottedGeometry.local.localPosition;
            geo.local.size = size;
            geo.local.scale = allottedGeometry.scale();

            geo.render.absolutePosition = allottedGeometry.absolutePosition();
            geo.render.size = size;
            geo.render.scale = allottedGeometry.scale();
        } else {
            // Fallback
            geo.local.localPosition = {m_targetPos.x - size.x / 2.0f, m_targetPos.y + m_style.OffsetY};
            geo.local.size = size;
            geo.local.scale = allottedGeometry.scale();

            geo.render.absolutePosition = geo.local.localPosition;
            geo.render.size = size;
            geo.render.scale = allottedGeometry.scale();
        }
        
        geo.render.isValid = true;
        geo.lifecycle = WidgetLifecycle::LayoutValid;
        m_geometry = geo;
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_visible || m_text.empty()) return;

        // Note: Delay check is removed because InputRouter already handles the 600ms hover delay
        // before creating the tooltip. Waiting again here without invalidating causes the UI 
        // to sleep and never render the tooltip.

        const auto& geo = m_geometry;
        geo.assertRenderValid();
        glm::vec4 rect = {
            geo.absolutePosition().x,
            geo.absolutePosition().y,
            geo.size().x,
            geo.size().y
        };
        
        // Draw Arrow (Rotated square)
        if (m_style.ArrowSize > 0) {
            float arrowY = rect.y; // Top of tooltip
            // Center arrow X on the tooltip (which is centered on target)
            float arrowX = rect.x + rect.z / 2.0f;
            
            // Draw diamond centered at top edge
            // Half sticking out, half pointing in
            context.renderer.drawRotatedRect(
                {arrowX, arrowY}, 
                {m_style.ArrowSize, m_style.ArrowSize}, 
                m_style.ArrowRotation, // Rotation from style
                m_style.Background.TintColor
            );
        }
        
        // Background
        if (m_style.CornerRadius > 0) {
            context.renderer.drawRoundedRect(rect, m_style.Background.TintColor, m_style.CornerRadius);
        } else {
            context.renderer.drawRect(rect, m_style.Background.TintColor);
        }
        
        // Border (if specified)
        if (m_style.BorderColor.a > 0) {
            context.renderer.drawRoundedRectOutline(rect, m_style.BorderColor, m_style.CornerRadius, 1.0f);
        }
        
        // Text using TextUtils
        float x = rect.x + m_style.Padding.Left;
        float y = rect.y + m_style.Padding.Top + TextUtils::getAscent(m_fontRenderer);
        TextUtils::drawText(context.renderer, m_fontRenderer, m_text, x, y, m_style.TextColor);
    }
    
    // Tooltips don't intercept input
    // INTENTIONAL: Return nullptr to allow input to PASS THROUGH
    // This ensures that hovering a tooltip doesn't block interaction with elements underneath.
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        return nullptr;
    }

private:
    std::string m_text;
    glm::vec2 m_targetPos{0, 0};
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FTooltipStyle m_style;
    bool m_visible = false;
    std::chrono::time_point<std::chrono::steady_clock> m_openTime;
};

} // namespace Engivix::UI





