#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// TextBlock with word wrapping
class SWrappedText : public SLeafWidget {
public:
    SWrappedText& text(const std::string& t) {
        m_text = t;
        m_linesNeedRecalc = true;
        return *this;
    }
    
    SWrappedText& color(const glm::vec4& c) {
        m_color = c;
        return *this;
    }
    
    SWrappedText& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        m_linesNeedRecalc = true;
        return *this;
    }

    SWrappedText& maxWidth(float w) {
        m_maxWidth = w;
        m_linesNeedRecalc = true;
        return *this;
    }
    
    SWrappedText& lineSpacing(float s) {
        m_lineSpacing = s;
        return *this;
    }
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override {
        if (!m_fontRenderer || m_text.empty()) {
            return {0, 16.0f};
        }
        
        recalcLines();
        return m_cachedMeasuredSize;
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        SLeafWidget::onArrangeChildren(allottedGeometry);
        // Recalc if width changed
        if (m_lastWidth != allottedGeometry.size().x) {
            m_lastWidth = allottedGeometry.size().x;
            m_linesNeedRecalc = true;
        }
    }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override {
        if (!m_fontRenderer || m_text.empty()) return;
        
        recalcLines();
        
        float lineHeight = m_fontRenderer->getLineHeight() + m_lineSpacing;
        float y = context.parentGeometry.absolutePosition().y;
        
        for (const auto& line : m_lines) {
            float x = context.parentGeometry.absolutePosition().x;
            float baseY = y + m_fontRenderer->getAscent();
            
            for (char c : line) {
                const auto* cd = m_fontRenderer->getCharData(c);
                if (!cd) continue;
                
                glm::vec4 charRect = {x + cd->x0, baseY + cd->y0, cd->x1 - cd->x0, cd->y1 - cd->y0};
                glm::vec4 uvRect = {cd->u0, cd->v0, cd->u1 - cd->u0, cd->v1 - cd->v0};
                context.renderer.drawTexturedRect(charRect, uvRect, m_fontRenderer->getAtlasTexture(), m_color, true);
                
                x += cd->xAdvance;
            }
            
            y += lineHeight;
        }
    }

private:
    void recalcLines() const {
        if (!m_linesNeedRecalc || !m_fontRenderer) return;
        
        m_lines.clear();
        
        float wrapWidth = m_maxWidth > 0 ? m_maxWidth : m_AllottedGeometry.size().x;
        if (wrapWidth <= 0) wrapWidth = 1000.0f; // Default if no width set
        
        std::string currentLine;
        std::string currentWord;
        float currentWidth = 0;
        float wordWidth = 0;
        
        for (size_t i = 0; i <= m_text.length(); ++i) {
            char c = (i < m_text.length()) ? m_text[i] : ' ';
            
            if (c == ' ' || c == '\n' || i == m_text.length()) {
                // End of word
                if (currentWidth + wordWidth > wrapWidth && !currentLine.empty()) {
                    // Wrap to new line
                    m_lines.push_back(currentLine);
                    currentLine = currentWord;
                    currentWidth = wordWidth;
                } else {
                    if (!currentLine.empty() && !currentWord.empty()) {
                        currentLine += ' ';
                        currentWidth += 4.0f; // Approximate space width
                    }
                    currentLine += currentWord;
                    currentWidth += wordWidth;
                }
                currentWord.clear();
                wordWidth = 0;
                
                if (c == '\n') {
                    m_lines.push_back(currentLine);
                    currentLine.clear();
                    currentWidth = 0;
                }
            } else {
                currentWord += c;
                const auto* cd = m_fontRenderer->getCharData(c);
                if (cd) wordWidth += cd->xAdvance;
            }
        }
        
        if (!currentLine.empty()) {
            m_lines.push_back(currentLine);
        }
        
        // Calculate Metrics Once
        float maxLineWidth = 0;
        for (const auto& line : m_lines) {
            float lineWidth = 0;
            for (char c : line) {
                const auto* cd = m_fontRenderer->getCharData(c);
                if (cd) lineWidth += cd->xAdvance;
            }
            maxLineWidth = std::max(maxLineWidth, lineWidth);
        }
        
        float height = m_lines.size() * (m_fontRenderer->getLineHeight() + m_lineSpacing);
        m_cachedMeasuredSize = {maxLineWidth, height};
        
        m_linesNeedRecalc = false;
    }

    std::string m_text;
    glm::vec4 m_color = {1.0f, 1.0f, 1.0f, 1.0f};
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    float m_maxWidth = 0.0f;
    float m_lineSpacing = 2.0f;
    mutable std::vector<std::string> m_lines;
    mutable bool m_linesNeedRecalc = true;
    mutable float m_lastWidth = 0.0f;
    mutable glm::vec2 m_cachedMeasuredSize{0, 0};
};

} // namespace Engivix::UI




