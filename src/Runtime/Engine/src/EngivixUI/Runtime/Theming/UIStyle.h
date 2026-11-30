#pragma once

#include <glm/glm.hpp>
#include <optional>
#include <string>
#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"
#include "EngivixUI/Runtime/Core/Utilities/ColorUtils.h"

namespace Engivix::UI {

/**
 * @brief Reusable Style object for EngivixUI widgets.
 * Allows defining a set of visual properties once and applying them to multiple widgets.
 * Supports fluent API for easy construction.
 */
class UIStyle {
public:
    UIStyle() = default;

    // --- Fluent Setters ---

    UIStyle& Size(float s) { m_size = s; return *this; }
    UIStyle& Size(float x, float y) { m_sizeVec = {x, y}; return *this; }
    UIStyle& Size(const glm::vec2& s) { m_sizeVec = s; return *this; }
    
    UIStyle& Color(const glm::vec4& c) { m_color = c; return *this; }
    UIStyle& Color(float r, float g, float b, float a = 1.0f) { m_color = glm::vec4(r, g, b, a); return *this; }
    
    /** Support dynamic hex strings. For literals, prefer using "#FFFFFF"_hex */
    UIStyle& Color(const std::string& hexStr) { m_color = hex(hexStr); return *this; }
    
    UIStyle& Padding(const FMargin& p) { m_padding = p; return *this; }
    UIStyle& Padding(float p) { m_padding = FMargin(p); return *this; }
    UIStyle& Padding(float h, float v) { m_padding = FMargin(h, v); return *this; }
    
    UIStyle& Alpha(float a) { m_alpha = a; return *this; }
    
    UIStyle& Visibility(bool v) { m_visible = v; return *this; }
    
    UIStyle& BorderRadius(float r) { m_borderRadius = r; return *this; }
    
    UIStyle& Width(float w) { m_width = w; return *this; }
    UIStyle& Height(float h) { m_height = h; return *this; }

    // --- Property Accessors ---

    const std::optional<float>& getSize() const { return m_size; }
    const std::optional<glm::vec2>& getSizeVec() const { return m_sizeVec; }
    const std::optional<glm::vec4>& getColor() const { return m_color; }
    const std::optional<FMargin>& getPadding() const { return m_padding; }
    const std::optional<float>& getAlpha() const { return m_alpha; }
    const std::optional<bool>& getVisible() const { return m_visible; }
    const std::optional<float>& getBorderRadius() const { return m_borderRadius; }
    const std::optional<float>& getWidth() const { return m_width; }
    const std::optional<float>& getHeight() const { return m_height; }

private:
    std::optional<float> m_size;
    std::optional<glm::vec2> m_sizeVec;
    std::optional<glm::vec4> m_color;
    std::optional<FMargin> m_padding;
    std::optional<float> m_alpha;
    std::optional<bool> m_visible;
    std::optional<float> m_borderRadius;
    std::optional<float> m_width;
    std::optional<float> m_height;
};

// Alias for convenience as requested
using Style = UIStyle;

} // namespace Engivix::UI
