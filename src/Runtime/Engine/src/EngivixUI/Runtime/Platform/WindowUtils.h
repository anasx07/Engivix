#pragma once

#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include <glm/glm.hpp>
#include <string>

namespace Engivix::UI {
namespace WindowUtils {

// Create a standardized window geometry (valid layout, render valid)
inline Geometry makeWindowGeometry(const glm::vec2& position, const glm::vec2& size, float scale) {
    Geometry geo;
    geo.render.absolutePosition = position;
    geo.render.size = size;
    geo.render.scale = scale;
    geo.render.isValid = true;
    geo.lifecycle = WidgetLifecycle::LayoutValid;
    return geo;
}

// Draw a single pass shadow
inline void drawShadow(IUIRenderer& renderer, const glm::vec4& rect, float offset, const glm::vec4& color) {
    renderer.drawRect({rect.x + offset, rect.y + offset, rect.z, rect.w}, color);
}

// Draw a multi-pass soft shadow
inline void drawSoftShadow(IUIRenderer& renderer, const glm::vec4& rect, 
                          float offset1, float offset2, 
                          const glm::vec4& color1, const glm::vec4& color2) {
    // Pass 1: Broad, faint (offset further, maybe slightly larger for bloom effect, but keep it centered or consistent)
    renderer.drawRect({rect.x + offset2, rect.y + offset2, rect.z, rect.w}, color2);
    // Pass 2: Closer, darker
    renderer.drawRect({rect.x + offset1, rect.y + offset1, rect.z, rect.w}, color1);
}

// Check if a point is within the allotted geometry (Templated to avoid circular dependency on Geometry/SWidget.h)
template<typename GeometryType>
inline bool isPointInBounds(const glm::vec2& point, const GeometryType& geom) {
    // Use safe access pattern - return false if geometry not valid
    if (const auto* render = geom.tryGetRender()) {
        return point.x >= render->absolutePosition.x &&
               point.x <= render->absolutePosition.x + render->size.x &&
               point.y >= render->absolutePosition.y &&
               point.y <= render->absolutePosition.y + render->size.y;
    }
    return false;  // No valid render geometry - point is out of bounds
}

// Draw a unified close button with an 'X' glyph
inline void drawCloseButton(IUIRenderer& renderer, std::shared_ptr<IFontRenderer> fontRenderer,
                           const glm::vec4& rect, const glm::vec4& bgColor,
                           const glm::vec4& textColor, float cornerRadius = 0.0f) {
    
    // Background
    if (cornerRadius > 0) {
        renderer.drawRoundedRect(rect, bgColor, cornerRadius);
    } else {
        renderer.drawRect(rect, bgColor);
    }
    
    // Draw Icon (Modern SVG path)
    float padding = std::min(rect.z, rect.w) * 0.2f; // 20% padding of smallest dimension
    glm::vec4 iconRect = {
        rect.x + padding,
        rect.y + padding,
        rect.z - padding * 2,
        rect.w - padding * 2
    };
    
    renderer.drawIcon(iconRect, "close", textColor);
}

} // namespace WindowUtils
} // namespace Engivix::UI






