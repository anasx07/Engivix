#pragma once

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include <regex>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// Text style for rich text spans
// Text style is now defined in Core/Styles/TextStyles.h

// Text run - a span of text with consistent styling
struct FTextRun {
    std::string Text;
    FTextStyle Style;
    
    FTextRun() = default;
    FTextRun(const std::string& text, const FTextStyle& style = FTextStyle{})
        : Text(text), Style(style) {}
};

// SRichTextBlock - Text block with inline styling support
// Supports simple markup: <b>bold</b>, <i>italic</i>, <color=#RRGGBB>colored</color>
class SRichTextBlock : public SWidget {
public:
    // Set raw text without parsing
    SRichTextBlock& runs(const std::vector<FTextRun>& r) {
        m_runs = r;
        return *this;
    }
    
    // Add a single run
    SRichTextBlock& addRun(const std::string& text, const FTextStyle& style = FTextStyle{}) {
        m_runs.push_back({text, style});
        return *this;
    }
    
    // Set text with simple markup parsing
    SRichTextBlock& text(const std::string& markup) {
        parseMarkup(markup);
        return *this;
    }
    
    SRichTextBlock& defaultColor(const glm::vec4& c) {
        m_defaultColor = c;
        return *this;
    }
    
    SRichTextBlock& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_fontRenderer || m_runs.empty()) return {0, 16.0f};
        
        float totalWidth = 0;
        for (const auto& run : m_runs) {
            for (char c : run.Text) {
                const auto* cd = m_fontRenderer->getCharData(c);
                if (cd) totalWidth += cd->xAdvance * run.Style.Scale;
            }
        }
        return {totalWidth, m_fontRenderer->getLineHeight()};
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_fontRenderer || m_runs.empty()) return;
        
        float x = context.parentGeometry.absolutePosition().x;
        float baselineY = context.parentGeometry.absolutePosition().y + m_fontRenderer->getAscent();
        
        for (const auto& run : m_runs) {
            glm::vec4 color = run.Style.Color;
            
            // Use TextUtils::drawText for consistent text rendering
            float newX = TextUtils::drawText(context.renderer, m_fontRenderer, 
                                              run.Text, x, baselineY, color);
            
            // Draw underline if needed
            if (run.Style.Underline) {
                float lineY = baselineY + 2;
                glm::vec4 lineRect = {x, lineY, newX - x, 1};
                context.renderer.drawRect(lineRect, color);
            }
            
            // Draw strikethrough if needed
            if (run.Style.Strikethrough) {
                float lineY = baselineY - m_fontRenderer->getAscent() / 3;
                glm::vec4 lineRect = {x, lineY, newX - x, 1};
                context.renderer.drawRect(lineRect, color);
            }
            
            x = newX;
        }
    }

private:
    void parseMarkup(const std::string& markup) {
        m_runs.clear();
        
        // Very simple parser: accumulate text, detect <tag> and </tag>
        std::string currentText;
        FTextStyle currentStyle;
        currentStyle.Color = m_defaultColor;
        
        size_t i = 0;
        while (i < markup.length()) {
            if (markup[i] == '<') {
                // Save current text if any
                if (!currentText.empty()) {
                    m_runs.push_back({currentText, currentStyle});
                    currentText.clear();
                }
                
                // Find closing >
                size_t end = markup.find('>', i);
                if (end == std::string::npos) {
                    currentText += markup[i++];
                    continue;
                }
                
                std::string tag = markup.substr(i + 1, end - i - 1);
                i = end + 1;
                
                // Parse tag
                if (tag == "b") { currentStyle.Bold = true; }
                else if (tag == "/b") { currentStyle.Bold = false; }
                else if (tag == "i") { currentStyle.Italic = true; }
                else if (tag == "/i") { currentStyle.Italic = false; }
                else if (tag == "u") { currentStyle.Underline = true; }
                else if (tag == "/u") { currentStyle.Underline = false; }
                else if (tag == "s") { currentStyle.Strikethrough = true; }
                else if (tag == "/s") { currentStyle.Strikethrough = false; }
                else if (tag.substr(0, 6) == "color=") {
                    std::string colorStr = tag.substr(6);
                    currentStyle.Color = parseColor(colorStr);
                }
                else if (tag == "/color") { currentStyle.Color = m_defaultColor; }
            } else {
                currentText += markup[i++];
            }
        }
        
        // Add remaining text
        if (!currentText.empty()) {
            m_runs.push_back({currentText, currentStyle});
        }
    }
    
    glm::vec4 parseColor(const std::string& colorStr) const {
        // Parse hex color like "#FF0000" or "FF0000"
        std::string hex = colorStr;
        if (hex[0] == '#') hex = hex.substr(1);
        
        if (hex.length() >= 6) {
            int r = std::stoi(hex.substr(0, 2), nullptr, 16);
            int g = std::stoi(hex.substr(2, 2), nullptr, 16);
            int b = std::stoi(hex.substr(4, 2), nullptr, 16);
            return {r / 255.0f, g / 255.0f, b / 255.0f, 1.0f};
        }
        return m_defaultColor;
    }

    std::vector<FTextRun> m_runs;
    glm::vec4 m_defaultColor = {0.9f, 0.9f, 0.92f, 1.0f};
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
};

} // namespace Engivix::UI




