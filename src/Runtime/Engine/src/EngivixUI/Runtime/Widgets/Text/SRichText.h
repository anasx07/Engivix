#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include <vector>
#include <stack>
#include <sstream>
#include <algorithm>
#include <cmath>
#include <string>

namespace Engivix::UI {

/**
 * SRichText - Renders text with basic markup support.
 * Tags: <color value="#RRGGBB">, <b>, <i>, <br/>
 */
class SRichText : public SLeafWidget {
public:
    SRichText& text(const std::string& t) {
        if (m_rawText != t) {
            m_rawText = t;
            m_dirty = true;
            invalidateLayout();
        }
        return *this;
    }

    SRichText& color(const glm::vec4& c) {
        m_baseColor = c;
        m_dirty = true;
        return *this;
    }

    SRichText& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        m_dirty = true;
        invalidateLayout();
        return *this;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        ensureParsed();
        
        std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
        float lineHeight = TextUtils::getLineHeight(fr);
        
        float maxWidth = 0.0f;
        float currentLineWidth = 0.0f;
        int lines = 1;

        for (const auto& run : m_runs) {
            if (run.lineBreak) {
                maxWidth = std::max(maxWidth, currentLineWidth);
                currentLineWidth = 0.0f;
                lines++;
                continue;
            }
            currentLineWidth += TextUtils::measureTextWidth(fr, run.text);
        }
        maxWidth = std::max(maxWidth, currentLineWidth);

        return {maxWidth, (float)lines * lineHeight};
    }

    virtual void onPaint(const PaintContext& context) const override {
        ensureParsed();
        
        std::shared_ptr<IFontRenderer> fr = getActiveFontRenderer();
        float x = std::round(context.parentGeometry.absolutePosition().x);
        float startY = std::round(context.parentGeometry.absolutePosition().y + TextUtils::getAscent(fr));
        float currentY = startY;
        float currentX = x;
        float lineHeight = TextUtils::getLineHeight(fr);

        for (const auto& run : m_runs) {
            if (run.lineBreak) {
                currentX = x;
                currentY += lineHeight;
                continue;
            }

            if (!run.text.empty()) {
                currentX = TextUtils::drawText(context.renderer, fr, run.text, currentX, currentY, run.color);
            }
        }
    }

private:
    std::shared_ptr<IFontRenderer> getActiveFontRenderer() const {
        if (m_fontRenderer) return m_fontRenderer;
        return FontManager::get().getFont();
    }

    void ensureParsed() const {
        if (m_dirty) {
            parse();
            m_dirty = false;
        }
    }

    void parse() const {
        m_runs.clear();
        
        std::stack<glm::vec4> colorStack;
        colorStack.push(m_baseColor);
        
        std::string currentText;
        size_t i = 0;
        
        auto flush = [&]() {
            if (!currentText.empty()) {
                TextUtils::RichTextRun run;
                run.text = currentText;
                run.color = colorStack.top();
                m_runs.push_back(run);
                currentText.clear();
            }
        };

        while (i < m_rawText.length()) {
            if (m_rawText[i] == '<') {
                size_t end = m_rawText.find('>', i);
                if (end != std::string::npos) {
                    flush();
                    
                    std::string tag = m_rawText.substr(i + 1, end - i - 1);
                    i = end + 1;

                    if (tag == "br/" || tag == "br") {
                        TextUtils::RichTextRun run;
                        run.lineBreak = true;
                        m_runs.push_back(run);
                    } else if (tag.find("color") == 0) {
                        // Extract color value
                        size_t valPos = tag.find("value=\"");
                        if (valPos != std::string::npos) {
                            size_t start = valPos + 7;
                            size_t closing = tag.find("\"", start);
                            if (closing != std::string::npos) {
                                std::string hex = tag.substr(start, closing - start);
                                colorStack.push(TextUtils::parseHexColor(hex));
                            }
                        }
                    } else if (tag == "/color") {
                        if (colorStack.size() > 1) colorStack.pop();
                    }
                    // Handle <b> and <i> as placeholders for now
                    continue;
                }
            }
            
            currentText += m_rawText[i];
            i++;
        }
        
        flush();
    }

    std::string m_rawText;
    glm::vec4 m_baseColor = {1, 1, 1, 1};
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    
    mutable std::vector<TextUtils::RichTextRun> m_runs;
    mutable bool m_dirty = true;
};

} // namespace Engivix::UI




