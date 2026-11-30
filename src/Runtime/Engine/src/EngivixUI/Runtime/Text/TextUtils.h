#pragma once

#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <string>
#include <glm/glm.hpp>
#include <cmath>

namespace Engivix::UI {

/**
 * Shared text rendering utilities.
 * Consolidates text UV calculations to ensure consistency across all widgets.
 * Uses FontManager for unified font access.
 */
namespace TextUtils {

// Forward declaration for fallback resolution
inline std::shared_ptr<IFontRenderer> getActiveFont(std::shared_ptr<IFontRenderer> fontRenderer = nullptr);

/**
 * Get the scaling factor to normalize font size to 14px base.
 */
inline float getFontScale(std::shared_ptr<IFontRenderer> fontRenderer) {
    if (fontRenderer) {
        float size = fontRenderer->getFontSize();
        return (size > 0.0f) ? (14.0f / size) : 1.0f;
    }
    return 1.0f;
}

/**
 * Draw text at specified position using the appropriate font renderer.
 * Automatically handles UV coordinate calculation and SDF vs bitmap detection.
 * 
 * @param renderer The UI renderer to draw with
 * @param fontRenderer Optional custom font renderer (uses fallback chain if nullptr)
 * @param text The text string to render
 * @param x Starting X position (will be modified as characters are drawn)
 * @param y Baseline Y position
 * @param color Text color
 * @return The final X position after drawing (useful for cursor positioning)
 */
/**
 * Helper to decode next UTF-8 codepoint from string.
 */
inline uint32_t decodeNextUtf8(const std::string& text, size_t& i) {
    if (i >= text.size()) return 0;
    unsigned char c1 = static_cast<unsigned char>(text[i]);
    if (c1 < 0x80) {
        ++i;
        return c1;
    } else if ((c1 & 0xE0) == 0xC0 && (i + 1 < text.size())) {
        uint32_t cp = (c1 & 0x1F) << 6;
        cp |= (static_cast<unsigned char>(text[i + 1]) & 0x3F);
        i += 2;
        return cp;
    } else if ((c1 & 0xF0) == 0xE0 && (i + 2 < text.size())) {
        uint32_t cp = (c1 & 0x0F) << 12;
        cp |= (static_cast<unsigned char>(text[i + 1]) & 0x3F) << 6;
        cp |= (static_cast<unsigned char>(text[i + 2]) & 0x3F);
        i += 3;
        return cp;
    } else if ((c1 & 0xF8) == 0xF0 && (i + 3 < text.size())) {
        uint32_t cp = (c1 & 0x07) << 18;
        cp |= (static_cast<unsigned char>(text[i + 1]) & 0x3F) << 12;
        cp |= (static_cast<unsigned char>(text[i + 2]) & 0x3F) << 6;
        cp |= (static_cast<unsigned char>(text[i + 3]) & 0x3F);
        i += 4;
        return cp;
    } else {
        ++i;
        return c1;
    }
}

inline float drawText(IUIRenderer& renderer, std::shared_ptr<IFontRenderer> fontRenderer,
                      const std::string& text, float x, float y, const glm::vec4& color) {
    
    // Use getActiveFont for proper fallback (VulkanFontRenderer -> VulkanFontRenderer)
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (!activeFont) return x;  // No font available
    
    float scale = getFontScale(activeFont);

    size_t i = 0;
    uint32_t prevCp = 0;
    while (i < text.size()) {
        uint32_t cp = decodeNextUtf8(text, i);
        if (prevCp != 0) {
            x += activeFont->getKerning(prevCp, cp) * scale;
        }
        prevCp = cp;

        const CharData* cd = activeFont->getCharData(cp);
        if (!cd) continue;
        
        // charRect: {x, y, width, height}
        glm::vec4 charRect = {
            x + cd->x0 * scale,
            y + cd->y0 * scale,
            (cd->x1 - cd->x0) * scale,  // width
            (cd->y1 - cd->y0) * scale   // height
        };
        
        // uvRect: {u, v, u_width, v_height}
        glm::vec4 uvRect = {
            cd->u0,
            cd->v0,
            cd->u1 - cd->u0,
            cd->v1 - cd->v0
        };
        
        renderer.drawTexturedRect(charRect, uvRect,
            activeFont->getAtlasTexture(), color, activeFont->isSDF());
        
        x += cd->xAdvance * scale;
    }
    
    return x;
}

/**
 * Draw text with clipping - stops rendering when X exceeds maxX.
 */
inline float drawTextClipped(IUIRenderer& renderer, std::shared_ptr<IFontRenderer> fontRenderer,
                             const std::string& text, float x, float y, 
                             const glm::vec4& color, float maxX) {
    
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (!activeFont) return x;
    
    float scale = getFontScale(activeFont);
    
    size_t i = 0;
    uint32_t prevCp = 0;
    while (i < text.size()) {
        uint32_t cp = decodeNextUtf8(text, i);
        if (prevCp != 0) {
            x += activeFont->getKerning(prevCp, cp) * scale;
        }
        prevCp = cp;

        const CharData* cd = activeFont->getCharData(cp);
        if (!cd) continue;
        
        float advance = cd->xAdvance * scale;

        // Stop if next character would exceed clip boundary
        if (x + advance > maxX) break;
        
        glm::vec4 charRect = {
            x + cd->x0 * scale,
            y + cd->y0 * scale,
            (cd->x1 - cd->x0) * scale,
            (cd->y1 - cd->y0) * scale
        };
        
        glm::vec4 uvRect = {
            cd->u0,
            cd->v0,
            cd->u1 - cd->u0,
            cd->v1 - cd->v0
        };
        
        renderer.drawTexturedRect(charRect, uvRect,
            activeFont->getAtlasTexture(), color, activeFont->isSDF());
        
        x += advance;
    }
    
    return x;
}

/**
 * Calculate text width without rendering.
 */
inline float measureTextWidth(std::shared_ptr<IFontRenderer> fontRenderer, const std::string& text) {
    // Use getActiveFont for proper fallback (VulkanFontRenderer -> VulkanFontRenderer)
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (!activeFont) return 0.0f;
    
    float scale = getFontScale(activeFont);
    float width = 0.0f;
    size_t i = 0;
    uint32_t prevCp = 0;
    while (i < text.size()) {
        uint32_t cp = decodeNextUtf8(text, i);
        if (prevCp != 0) {
            width += activeFont->getKerning(prevCp, cp) * scale;
        }
        prevCp = cp;

        const CharData* cd = activeFont->getCharData(cp);
        if (cd) {
            width += cd->xAdvance * scale;
        }
    }
    return width;
}

/**
 * Measure width of a substring.
 */
inline float measureTextWidth(std::shared_ptr<IFontRenderer> fontRenderer, const std::string& text, size_t length) {
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (!activeFont || length == 0) return 0.0f;
    
    float scale = getFontScale(activeFont);
    float width = 0.0f;
    size_t i = 0;
    uint32_t prevCp = 0;
    size_t charCount = 0;
    while (i < text.size() && charCount < length) {
        uint32_t cp = decodeNextUtf8(text, i);
        if (prevCp != 0) {
            width += activeFont->getKerning(prevCp, cp) * scale;
        }
        prevCp = cp;

        if (const CharData* cd = activeFont->getCharData(cp)) {
            width += cd->xAdvance * scale;
        }
        ++charCount;
    }
    return width;
}

/**
 * Get the line height from the appropriate font renderer.
 */
inline float getLineHeight(std::shared_ptr<IFontRenderer> fontRenderer) {
    // Use getActiveFont for proper fallback (VulkanFontRenderer -> VulkanFontRenderer)
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (activeFont) {
        return activeFont->getLineHeight() * getFontScale(activeFont);
    }
    return 16.0f; // Fallback
}

/**
 * Get the ascent from the appropriate font renderer.
 */
inline float getAscent(std::shared_ptr<IFontRenderer> fontRenderer) {
    // Use getActiveFont for proper fallback (VulkanFontRenderer -> VulkanFontRenderer)
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (activeFont) {
        return activeFont->getAscent() * getFontScale(activeFont);
    }
    return 12.0f; // Fallback
}

/**
 * Get the descent from the appropriate font renderer (typically negative, e.g. -4.0f).
 */
inline float getDescent(std::shared_ptr<IFontRenderer> fontRenderer) {
    std::shared_ptr<IFontRenderer> activeFont = getActiveFont(fontRenderer);
    if (activeFont) {
        return activeFont->getDescent() * getFontScale(activeFont);
    }
    return -4.0f; // Fallback
}

/**
 * Get the active font renderer.
 * Priority: 1) Custom font renderer (if valid), 2) FontManager singleton
 */
inline std::shared_ptr<IFontRenderer> getActiveFont(std::shared_ptr<IFontRenderer> fontRenderer) {
    if (fontRenderer && fontRenderer->isInitialized()) {
        return fontRenderer;
    }
    return FontManager::get().getFont();
}

/**
 * Check if any font renderer is available.
 */
inline bool hasFontRenderer(std::shared_ptr<IFontRenderer> fontRenderer = nullptr) {
    return getActiveFont(fontRenderer) != nullptr;
}

/**
 * Perform simple word-wrapping logic.
 * Returns a list of lines.
 */
inline std::vector<std::string> wrapText(std::shared_ptr<IFontRenderer> fontRenderer, const std::string& text, float maxWidth) {
    std::vector<std::string> lines;
    if (text.empty()) return lines;

    std::string currentLine;
    std::string currentWord;
    float currentWidth = 0.0f;
    float spaceWidth = measureTextWidth(fontRenderer, " ");

    for (char c : text) {
        if (c == '\n') {
            currentLine += currentWord;
            lines.push_back(currentLine);
            currentLine.clear();
            currentWord.clear();
            currentWidth = 0.0f;
            continue;
        }

        if (c == ' ') {
            if (!currentWord.empty()) {
                float wordWidth = measureTextWidth(fontRenderer, currentWord);
                if (currentWidth + wordWidth > maxWidth && !currentLine.empty()) {
                    lines.push_back(currentLine);
                    currentLine = currentWord + " ";
                    currentWidth = wordWidth + spaceWidth;
                } else {
                    currentLine += currentWord + " ";
                    currentWidth += wordWidth + spaceWidth;
                }
                currentWord.clear();
            } else {
                 if (currentWidth + spaceWidth > maxWidth && !currentLine.empty()) {
                    lines.push_back(currentLine);
                    currentLine.clear();
                    currentWidth = 0.0f;
                 }
                 currentLine += " ";
                 currentWidth += spaceWidth;
            }
        } else {
            currentWord += c;
        }
    }

    if (!currentWord.empty()) {
        float wordWidth = measureTextWidth(fontRenderer, currentWord);
        if (currentWidth + wordWidth > maxWidth && !currentLine.empty()) {
            lines.push_back(currentLine);
            currentLine = currentWord;
        } else {
            currentLine += currentWord;
        }
    }

    if (!currentLine.empty()) {
        lines.push_back(currentLine);
    }

    return lines;
}

/**
 * Measure height of wrapped text at 14px normalized base size.
 * Use the fontSize overload for accurate measurements at other font sizes.
 */
inline glm::vec2 measureWrappedTextSize(std::shared_ptr<IFontRenderer> fontRenderer, const std::string& text, float maxWidth) {
    if (text.empty()) return {0, 0};
    
    auto lines = wrapText(fontRenderer, text, maxWidth);
    
    float height = lines.size() * getLineHeight(fontRenderer);
    float maxLineWidth = 0.0f;
    for (const auto& line : lines) {
        float w = measureTextWidth(fontRenderer, line);
        if (w > maxLineWidth) maxLineWidth = w;
    }
    
    return {maxLineWidth, height};
}

/**
 * Measure wrapped text size at a specific target font size.
 * This is the robust version that properly accounts for font scaling.
 * 
 * All TextUtils functions (measureTextWidth, getLineHeight, wrapText) work in
 * "14px normalized space" - they normalize the base font to 14px for consistent
 * measurements. This function scales the result to the target font size.
 * 
 * @param fontRenderer The font renderer to use
 * @param text The text to measure
 * @param maxWidth Maximum width for wrapping (in screen pixels at target font size)
 * @param targetFontSize The font size the text will be rendered at
 * @return Size in screen pixels that the wrapped text will occupy
 */
inline glm::vec2 measureWrappedTextSizeAtFontSize(std::shared_ptr<IFontRenderer> fontRenderer, const std::string& text, 
                                                   float maxWidth, float targetFontSize) {
    if (text.empty()) return {0, 0};
    
    // TextUtils works in "14px normalized space"
    // Scale factor to convert from target font size to 14px normalized space
    float scaleToNormalized = 14.0f / targetFontSize;
    // Scale factor to convert from 14px normalized space to target font size  
    float scaleToTarget = targetFontSize / 14.0f;
    
    // Convert maxWidth from target pixels to 14px normalized space
    float wrapWidthNormalized = maxWidth * scaleToNormalized;
    
    // Wrap the text in 14px normalized space
    auto lines = wrapText(fontRenderer, text, wrapWidthNormalized);
    
    // Get line height in 14px normalized space
    float normalizedLineHeight = getLineHeight(fontRenderer);
    
    // Calculate total height and scale to target
    float height = static_cast<float>(lines.size()) * normalizedLineHeight * scaleToTarget;
    
    // Calculate max width in 14px normalized space, then scale to target
    float maxLineWidth = 0.0f;
    for (const auto& line : lines) {
        float w = measureTextWidth(fontRenderer, line);
        if (w > maxLineWidth) maxLineWidth = w;
    }
    maxLineWidth *= scaleToTarget;
    
    return {maxLineWidth, height};
}

/**
 * Draw text with wrapping at 14px normalized base size.
 */
inline float drawTextWrapped(IUIRenderer& renderer, std::shared_ptr<IFontRenderer> fontRenderer,
                             const std::string& text, float x, float y, 
                             const glm::vec4& color, float maxWidth) {
    auto lines = wrapText(fontRenderer, text, maxWidth);
    float lineHeight = getLineHeight(fontRenderer);
    
    float startX = x;
    for (const auto& line : lines) {
        drawText(renderer, fontRenderer, line, startX, y, color);
        y += lineHeight;
    }
    
    return x;
}

/**
 * Draw wrapped text at a specific target font size.
 * This is the robust version that properly accounts for font scaling,
 * matching measureWrappedTextSizeAtFontSize for consistent layout.
 * 
 * All TextUtils functions work in "14px normalized space" - this function
 * wraps the text in normalized space and scales the line height to target.
 * 
 * @param renderer The UI renderer to draw with
 * @param fontRenderer The font renderer to use
 * @param text The text to render
 * @param x Starting X position
 * @param y Starting Y position (top of text, not baseline)
 * @param color Text color
 * @param maxWidth Maximum width for wrapping (in screen pixels at target font size)
 * @param targetFontSize The font size to render at
 * @return The final X position
 */
inline float drawTextWrappedAtFontSize(IUIRenderer& renderer, std::shared_ptr<IFontRenderer> fontRenderer,
                                        const std::string& text, float x, float y,
                                        const glm::vec4& color, float maxWidth, float targetFontSize) {
    // TextUtils works in "14px normalized space"
    // Scale factor to convert from target font size to 14px normalized space
    float scaleToNormalized = 14.0f / targetFontSize;
    // Scale factor to convert from 14px normalized space to target font size  
    float scaleToTarget = targetFontSize / 14.0f;
    
    // Convert maxWidth from target pixels to 14px normalized space
    float wrapWidthNormalized = maxWidth * scaleToNormalized;
    
    // Wrap the text in 14px normalized space
    auto lines = wrapText(fontRenderer, text, wrapWidthNormalized);
    
    // Get line height in 14px normalized space, then scale to target
    float normalizedLineHeight = getLineHeight(fontRenderer);
    float targetLineHeight = normalizedLineHeight * scaleToTarget;
    
    // Draw each line
    for (const auto& line : lines) {
        // drawText handles its own internal scaling
        drawText(renderer, fontRenderer, line, x, y, color);
        y += targetLineHeight;
    }
    
    return x;
}

// --- Rich Text Support ---

/**
 * Represents a single styled run of text.
 */
struct RichTextRun {
    std::string text;
    glm::vec4 color = {1,1,1,1};
    bool bold = false;
    bool italic = false;
    bool lineBreak = false; // If true, start a new line after this run
};

/**
 * Parse a hex color string (e.g., "#FF0000" or "#F00") into a glm::vec4.
 */
inline glm::vec4 parseHexColor(const std::string& hex) {
    if (hex.empty()) return {1,1,1,1};
    
    std::string s = hex;
    if (s[0] == '#') s = s.substr(1);
    
    if (s.length() == 3) {
        // Shorthand #RGB
        float r = (float)std::stoi(s.substr(0, 1) + s.substr(0, 1), nullptr, 16) / 255.0f;
        float g = (float)std::stoi(s.substr(1, 1) + s.substr(1, 1), nullptr, 16) / 255.0f;
        float b = (float)std::stoi(s.substr(2, 1) + s.substr(2, 1), nullptr, 16) / 255.0f;
        return {r, g, b, 1.0f};
    } else if (s.length() == 6) {
        // Full #RRGGBB
        float r = (float)std::stoi(s.substr(0, 2), nullptr, 16) / 255.0f;
        float g = (float)std::stoi(s.substr(2, 2), nullptr, 16) / 255.0f;
        float b = (float)std::stoi(s.substr(4, 2), nullptr, 16) / 255.0f;
        return {r, g, b, 1.0f};
    } else if (s.length() == 8) {
        // #RRGGBBAA
        float r = (float)std::stoi(s.substr(0, 2), nullptr, 16) / 255.0f;
        float g = (float)std::stoi(s.substr(2, 2), nullptr, 16) / 255.0f;
        float b = (float)std::stoi(s.substr(4, 2), nullptr, 16) / 255.0f;
        float a = (float)std::stoi(s.substr(6, 2), nullptr, 16) / 255.0f;
        return {r, g, b, a};
    }
    
    return {1,1,1,1}; // Fallback to white
}

} // namespace TextUtils
} // namespace Engivix::UI




