#pragma once

#include <glm/glm.hpp>
#include <string_view>
#include <charconv>
#include <cstdint>

namespace Engivix::UI {

/**
 * @brief Parse a hex color string to glm::vec4.
 * 
 * Supports formats:
 *   "#RGB"     -> 4-bit per channel, alpha = 1
 *   "#RGBA"    -> 4-bit per channel with alpha
 *   "#RRGGBB"  -> 8-bit per channel, alpha = 1
 *   "#RRGGBBAA"-> 8-bit per channel with alpha
 * 
 * Usage: hex("#00FFD7"), hex("#FFF"), hex("#FF000080")
 */
inline glm::vec4 hex(std::string_view color) {
    // Skip leading '#'
    if (!color.empty() && color[0] == '#') {
        color = color.substr(1);
    }
    
    auto parseHex = [](std::string_view s) -> uint32_t {
        uint32_t value = 0;
        std::from_chars(s.data(), s.data() + s.size(), value, 16);
        return value;
    };
    
    float r = 0, g = 0, b = 0, a = 1.0f;
    
    if (color.length() == 3) {
        // #RGB -> expand to RRGGBB
        r = static_cast<float>(parseHex(color.substr(0, 1)) * 17) / 255.0f;
        g = static_cast<float>(parseHex(color.substr(1, 1)) * 17) / 255.0f;
        b = static_cast<float>(parseHex(color.substr(2, 1)) * 17) / 255.0f;
    } else if (color.length() == 4) {
        // #RGBA
        r = static_cast<float>(parseHex(color.substr(0, 1)) * 17) / 255.0f;
        g = static_cast<float>(parseHex(color.substr(1, 1)) * 17) / 255.0f;
        b = static_cast<float>(parseHex(color.substr(2, 1)) * 17) / 255.0f;
        a = static_cast<float>(parseHex(color.substr(3, 1)) * 17) / 255.0f;
    } else if (color.length() == 6) {
        // #RRGGBB
        r = static_cast<float>(parseHex(color.substr(0, 2))) / 255.0f;
        g = static_cast<float>(parseHex(color.substr(2, 2))) / 255.0f;
        b = static_cast<float>(parseHex(color.substr(4, 2))) / 255.0f;
    } else if (color.length() == 8) {
        // #RRGGBBAA
        r = static_cast<float>(parseHex(color.substr(0, 2))) / 255.0f;
        g = static_cast<float>(parseHex(color.substr(2, 2))) / 255.0f;
        b = static_cast<float>(parseHex(color.substr(4, 2))) / 255.0f;
        a = static_cast<float>(parseHex(color.substr(6, 2))) / 255.0f;
    }
    
    return {r, g, b, a};
}

/**
 * @brief Create color from RGB bytes (0-255).
 */
inline glm::vec4 rgb(uint8_t r, uint8_t g, uint8_t b) {
    return {r / 255.0f, g / 255.0f, b / 255.0f, 1.0f};
}

/**
 * @brief Create color from RGBA bytes (0-255).
 */
inline glm::vec4 rgba(uint8_t r, uint8_t g, uint8_t b, uint8_t a) {
    return {r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f};
}

/**
 * @brief Create color from RGBA floats (0-1) with alpha.
 */
inline glm::vec4 rgba(float r, float g, float b, float a = 1.0f) {
    return {r, g, b, a};
}

} // namespace Engivix::UI

// String literal operator for easy hex color creation: "#ff0000"_hex
inline glm::vec4 operator ""_hex(const char* str, size_t) {
    return Engivix::UI::hex(str);
}
