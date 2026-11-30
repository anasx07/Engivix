#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include <string>

namespace Engivix::UI {

// A horizontal or vertical separator line in menus
class SMenuSeparator : public SLeafWidget {
public:
    SMenuSeparator& label(const std::string& l) {
        m_label = l;
        return *this;
    }

    SMenuSeparator& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }
    
    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_label.empty()) {
            return {120.0f, 24.0f}; // Header height
        }
        return {100.0f, 8.0f};
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
    }

    virtual void onPaint(const PaintContext& context) const override {
        const auto& geo = m_geometry;
        geo.assertRenderValid();
        const auto& render = geo.getRender();
        const auto& parentRender = context.parentGeometry.getRender();

        if (!m_label.empty()) {
            // Section Header Style
            // Text on left, line on right
            float startX = parentRender.absolutePosition.x + 12.0f;
            float y = render.absolutePosition.y + render.size.y / 2.0f;
            
            std::string upperLabel = m_label;
            for (auto& c : upperLabel) c = (char)std::toupper(static_cast<unsigned char>(c));
            
            float textWidth = TextUtils::measureTextWidth(nullptr, upperLabel);
            float textY = render.absolutePosition.y + 18.0f; // Adjusted for 24px height
            
            TextUtils::drawText(context.renderer, nullptr, upperLabel, startX, textY, {0.55f, 0.55f, 0.58f, 1.0f}); // Dimmed UE5 Grey
            
            // Line after text
            float lineX = startX + textWidth + 8.0f;
            float lineEnd = parentRender.absolutePosition.x + render.size.x - 12.0f;
            
            if (lineX < lineEnd) {
                 context.renderer.drawRect({lineX, y, lineEnd - lineX, 1.0f}, m_color);
            }
        } else {
            // Standard Separator
            float y = parentRender.absolutePosition.y + render.size.y / 2.0f;
            FRect line = FRect::fromLTRB(
                parentRender.absolutePosition.x + 8.0f,
                y,
                parentRender.absolutePosition.x + render.size.x - 8.0f,
                y + 1.0f
            );
            context.renderer.drawRect(line.toXYWH(), m_color);
        }
    }

private:
    std::string m_label;
    glm::vec4 m_color = {1.0f, 1.0f, 1.0f, 0.12f};
};

} // namespace Engivix::UI




