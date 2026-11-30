#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Data/Attribute.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include <functional>
#include <glm/glm.hpp>

namespace Engivix::UI {

/**
 * @brief UE5 Slate SColorBlock-inspired Color Swatch Widget.
 *
 * Renders a color swatch with optional alpha checkerboard background, rounded corners,
 * and click interaction for launching the Color Picker.
 */
class SColorBlock : public SLeafWidget {
public:
    SColorBlock() {
        m_size = { 32.0f, 18.0f };
    }

    SColorBlock& color(const glm::vec4& c) {
        m_color = c;
        m_colorAttr = c;
        invalidate(EInvalidateWidgetReason::Paint);
        return *this;
    }

    SColorBlock& color(const TAttribute<glm::vec4>& attr) {
        m_colorAttr = attr;
        invalidate(EInvalidateWidgetReason::Paint);
        return *this;
    }

    SColorBlock& size(const glm::vec2& s) {
        m_size = s;
        invalidateLayout();
        return *this;
    }

    SColorBlock& size(float w, float h) {
        return size({ w, h });
    }

    SColorBlock& cornerRadius(float r) {
        m_cornerRadius = r;
        invalidate(EInvalidateWidgetReason::Paint);
        return *this;
    }

    SColorBlock& showAlpha(bool show) {
        m_showAlpha = show;
        return *this;
    }

    SColorBlock& onClicked(std::function<void()> callback) {
        m_onClicked = std::move(callback);
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        return m_size;
    }

    virtual glm::vec2 computeContentSize() const override {
        return m_size;
    }

    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_geometry;
        if (!geo.isRenderValid()) return;

        glm::vec2 pos = geo.absolutePosition();
        glm::vec2 sz = geo.size();
        glm::vec4 rect = { pos.x, pos.y, sz.x, sz.y };

        glm::vec4 curColor = m_colorAttr.IsBound() ? m_colorAttr.Get() : m_color;

        // Draw alpha checkerboard if color has transparency
        if (m_showAlpha && curColor.a < 0.999f) {
            float checkSize = 4.0f;
            int numX = static_cast<int>(std::ceil(rect.z / checkSize));
            int numY = static_cast<int>(std::ceil(rect.w / checkSize));
            glm::vec4 checkLight = { 0.70f, 0.70f, 0.70f, 1.0f };
            glm::vec4 checkDark  = { 0.40f, 0.40f, 0.40f, 1.0f };

            context.renderer.drawRoundedRect(rect, checkLight, m_cornerRadius);
            for (int y = 0; y < numY; ++y) {
                for (int x = 0; x < numX; ++x) {
                    if ((x + y) % 2 == 1) {
                        float cx = rect.x + x * checkSize;
                        float cy = rect.y + y * checkSize;
                        float cw = std::min(checkSize, rect.x + rect.z - cx);
                        float ch = std::min(checkSize, rect.y + rect.w - cy);
                        if (cw > 0 && ch > 0) {
                            context.renderer.drawRect({ cx, cy, cw, ch }, checkDark);
                        }
                    }
                }
            }
        }

        // Draw actual color swatch with opacity
        if (m_cornerRadius > 0.0f) {
            context.renderer.drawRoundedRect(rect, curColor, m_cornerRadius);
        } else {
            context.renderer.drawRect(rect, curColor);
        }

        // 1px Slate border outline (UE5 highlight on hover)
        glm::vec4 borderColor = m_isHovered ? glm::vec4(0.0f, 0.44f, 0.88f, 1.0f) : glm::vec4(0.22f, 0.22f, 0.24f, 1.0f);
        if (m_cornerRadius > 0.0f) {
            context.renderer.drawRoundedRectOutline(rect, borderColor, m_cornerRadius, 1.0f);
        } else {
            context.renderer.drawRectOutline(rect, borderColor, 1.0f);
        }
    }

    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        m_isHovered = true;
        invalidate(EInvalidateWidgetReason::Paint);
    }

    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override {
        m_isHovered = false;
        invalidate(EInvalidateWidgetReason::Paint);
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            if (m_onClicked) {
                m_onClicked();
            }
            return FReply::Handled();
        }
        return FReply::Unhandled();
    }

    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (containsPoint(point)) {
            return Ref<SWidget>(const_cast<SColorBlock*>(this));
        }
        return nullptr;
    }

private:
    glm::vec4 m_color = { 1.0f, 1.0f, 1.0f, 1.0f };
    TAttribute<glm::vec4> m_colorAttr;
    glm::vec2 m_size = { 32.0f, 18.0f };
    float m_cornerRadius = 3.0f;
    bool m_showAlpha = true;
    bool m_isHovered = false;
    std::function<void()> m_onClicked;
};

} // namespace Engivix::UI
