#include "SMultiLineEditableText.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <cmath>
#include <algorithm>

namespace Engivix::UI {

SMultiLineEditableText& SMultiLineEditableText::text(const std::string& t) {
    m_lines.clear();
    std::string line;
    for (char c : t) {
        if (c == '\n') {
            m_lines.push_back(line);
            line.clear();
        } else {
            line += c;
        }
    }
    m_lines.push_back(line);
    m_cursorLine = 0;
    m_cursorCol = 0;
    return *this;
}

std::string SMultiLineEditableText::getText() const {
    std::string result;
    for (size_t i = 0; i < m_lines.size(); ++i) {
        if (i > 0) result += '\n';
        result += m_lines[i];
    }
    return result;
}

FReply SMultiLineEditableText::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    return mouseEvent.button == EKeys::LeftMouseButton ? FReply::Handled().setFocus() : FReply::Unhandled();
}

FReply SMultiLineEditableText::onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) {
    m_scrollOffset -= scrollEvent.deltaY * 20.0f;
    float maxScroll = std::max(0.0f, (float)m_lines.size() * getLineHeight() - m_AllottedGeometry.size().y + 20.0f);
    m_scrollOffset = std::clamp(m_scrollOffset, 0.0f, maxScroll);
    return FReply::Handled();
}

FReply SMultiLineEditableText::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
    if (m_isReadOnly) return FReply::Unhandled();
    
    EKeys key = keyEvent.key;
    if (key == EKeys::Enter || key == EKeys::KpEnter) {
        insertText("\n");
        return FReply::Handled();
    }
    // Basic arrow keys and backspace should be here too in a real implementation
    return FReply::Unhandled();
}

FReply SMultiLineEditableText::onCharInput(const Geometry& myGeometry, const FCharEvent& event) {
    unsigned int codepoint = event.codepoint;
    if (codepoint >= 32) {
        std::string utf8 = codepointToUtf8(codepoint);
        if (m_cursorLine < (int)m_lines.size()) {
            m_lines[m_cursorLine].insert(m_cursorCol, utf8);
            m_cursorCol += static_cast<int>(utf8.length());
            notifyTextChanged();
        }
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

std::string SMultiLineEditableText::codepointToUtf8(unsigned int cp) {
    std::string result;
    if (cp < 0x80) {
        result += static_cast<char>(cp);
    } else if (cp < 0x800) {
        result += static_cast<char>(0xC0 | ((cp >> 6) & 0x1F));
        result += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        result += static_cast<char>(0xE0 | ((cp >> 12) & 0x0F));
        result += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        result += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x110000) {
        result += static_cast<char>(0xF0 | ((cp >> 18) & 0x07));
        result += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        result += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        result += static_cast<char>(0x80 | (cp & 0x3F));
    }
    return result;
}

glm::vec2 SMultiLineEditableText::computeDesiredSize() const {
    return {300.0f, 150.0f};
}

void SMultiLineEditableText::onPaint(const PaintContext& context) const {
    float cornerRadius = m_style.Corners.getRadius();
    float borderWidth = m_style.BorderWidth;
    FMargin padding = m_style.Padding;
    
    FBrush bg = isFocused() ? m_style.BackgroundFocused : m_style.Background;
    FBrush border = isFocused() ? m_style.BorderFocusedColor : m_style.BorderColor;
    
    glm::vec4 rect = {
        m_AllottedGeometry.absolutePosition().x,
        m_AllottedGeometry.absolutePosition().y,
        m_AllottedGeometry.size().x,
        m_AllottedGeometry.size().y
    };
    
    if (cornerRadius > 0) {
        context.renderer.drawRoundedRect(rect, border.TintColor, cornerRadius);
        
        glm::vec4 innerRect = {
            rect.x + borderWidth, rect.y + borderWidth,
            rect.z - borderWidth, rect.w - borderWidth
        };
        context.renderer.drawRoundedRect(innerRect, bg.TintColor, cornerRadius - borderWidth);
        
        context.renderer.pushClipRect(innerRect);
        
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        
        if (fr) {
            float lineHeight = getLineHeight();
            float textX = innerRect.x + padding.Left;
            float startY = innerRect.y + padding.Top - m_scrollOffset;
            
            glm::vec4 textColor = m_style.TextColor;
            glm::vec4 cursorColor = m_style.CursorColor.TintColor;
            
            float ascent = TextUtils::getAscent(fr);
            
            for (size_t lineIdx = 0; lineIdx < m_lines.size(); ++lineIdx) {
                float lineY = startY + lineIdx * lineHeight + ascent;
                
                if (lineY + lineHeight < innerRect.y || lineY - lineHeight > innerRect.w) continue;
                
                const std::string& line = m_lines[lineIdx];
                float x = textX;
                
                TextUtils::drawText(context.renderer, fr, line, x, lineY, textColor);
                
                if (isFocused() && (int)lineIdx == m_cursorLine) {
                    float cursorX = textX + TextUtils::measureTextWidth(fr, line.substr(0, m_cursorCol));
                    
                    glm::vec4 pulseColor = cursorColor;
                    float pulse = Theme::getCursorPulseAlpha(m_cursorBlinkTime);
                    pulseColor.a *= pulse;
                    context.renderer.drawRect({cursorX, lineY - ascent, 2.0f, ascent + 4.0f}, pulseColor);
                }
            }
        }
        
        context.renderer.popClipRect();
    } else {
         context.renderer.drawRect(rect, border.TintColor);
    }
}

void SMultiLineEditableText::insertText(const std::string& text) {
    if (m_isReadOnly || text.empty()) return;
    
    std::string remaining = text;
    size_t pos = 0;
    
    while ((pos = remaining.find('\n')) != std::string::npos) {
        std::string linePart = remaining.substr(0, pos);
        m_lines[m_cursorLine].insert(m_cursorCol, linePart);
        m_cursorCol += (int)linePart.length();
        
        std::string nextLineContent = m_lines[m_cursorLine].substr(m_cursorCol);
        m_lines[m_cursorLine] = m_lines[m_cursorLine].substr(0, m_cursorCol);
        
        m_lines.insert(m_lines.begin() + m_cursorLine + 1, nextLineContent);
        m_cursorLine++;
        m_cursorCol = 0;
        
        remaining = remaining.substr(pos + 1);
    }
    
    if (!remaining.empty()) {
        m_lines[m_cursorLine].insert(m_cursorCol, remaining);
        m_cursorCol += (int)remaining.length();
    }
    
    notifyTextChanged();
}

} // namespace Engivix::UI




