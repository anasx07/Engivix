#include "SCodeEditor.h"
#include "Input/CursorManager.h"
#include "Engivix/Input.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include <algorithm>

namespace Engivix::UI {

// FCodeEditorSnapshotCommand implementation
void FCodeEditorSnapshotCommand::Execute() {
    m_editor->m_lines = m_newLines;
    m_editor->m_cursor.line = m_newLine;
    m_editor->m_cursor.col = m_newCol;
    m_editor->updateTokens();
    m_editor->scrollToCursor();
}

void FCodeEditorSnapshotCommand::Undo() {
    m_editor->m_lines = m_oldLines;
    m_editor->m_cursor.line = m_oldLine;
    m_editor->m_cursor.col = m_oldCol;
    m_editor->updateTokens();
    m_editor->scrollToCursor();
}

// Undo helpers
void SCodeEditor::saveUndoSnapshot() {
    m_undoSnapshot = m_lines;
    m_undoSnapshotLine = m_cursor.line;
    m_undoSnapshotCol = m_cursor.col;
}

void SCodeEditor::pushUndoCommand(const std::string& desc) {
    // Create command that stores both old and new state
    // We manually push without executing since changes are already done
    auto cmd = std::shared_ptr<FCodeEditorSnapshotCommand>(new FCodeEditorSnapshotCommand(
        this,
        m_undoSnapshot, m_undoSnapshotLine, m_undoSnapshotCol,
        m_lines, m_cursor.line, m_cursor.col,
        desc
    ));
    Engivix::CommandHistory::ExecuteCommand(cmd);
}

void SCodeEditor::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    setCursor(ECursorType::IBeam);
}

void SCodeEditor::onMouseLeave(const FMouseEvent& mouseEvent) {
    CursorManager::get().resetCursor();
}

// --- Input Handling ---

FReply SCodeEditor::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) { // Left click
        screenToCursor(mouseEvent.position);
        
        m_selectionStart = m_cursor;
        m_hasSelection = false;
        m_isSelecting = true;
        m_blinkTime = 0.0f;
        return FReply::Handled().setFocus();
    }
    return FReply::Unhandled();
}

FReply SCodeEditor::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton && m_isSelecting) {
        m_isSelecting = false;
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

// --- Input Handling ---
void SCodeEditor::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_lastMousePos = mouseEvent.position;
    if (isFocused() && m_isSelecting) {
        screenToCursor(mouseEvent.position);
        m_hasSelection = true;
        m_blinkTime = 0.0f;
        scrollToCursor();
    }
}

FReply SCodeEditor::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
    if (m_readOnly) return FReply::Unhandled();
    
    EKeys key = keyEvent.key;
    EInputMods mods = keyEvent.mods;
    bool ctrl = keyEvent.hasCtrl();
    bool shift = keyEvent.hasShift();

    // Auto-complete navigation
    if (m_showAutoComplete) {
        if (key == EKeys::Up) {
            m_autoCompleteIndex = std::max(0, m_autoCompleteIndex - 1);
            return FReply::Handled();
        }
        if (key == EKeys::Down) {
            m_autoCompleteIndex = std::min((int)m_autoCompleteCandidates.size() - 1, m_autoCompleteIndex + 1);
            return FReply::Handled();
        }
        if (key == EKeys::Enter || key == EKeys::KpEnter || key == EKeys::Tab) {
            acceptAutoComplete();
            return FReply::Handled();
        }
        if (key == EKeys::Escape) {
            m_showAutoComplete = false;
            return FReply::Handled();
        }
    }

    if (key == EKeys::Space && ctrl) {
        updateAutoComplete();
        return FReply::Handled();
    }

    // Navigation
    if (key == EKeys::Left) {
        moveCursor(-1, 0, shift);
        return FReply::Handled();
    }
    if (key == EKeys::Right) {
        moveCursor(1, 0, shift);
        return FReply::Handled();
    }
    if (key == EKeys::Up) {
        moveCursor(0, -1, shift);
        return FReply::Handled();
    }
    if (key == EKeys::Down) {
        moveCursor(0, 1, shift);
        return FReply::Handled();
    }

    // Editing
    if (key == EKeys::Backspace) {
        saveUndoSnapshot();
        if (m_hasSelection) deleteSelection();
        else backspace();
        pushUndoCommand("Backspace");
        return FReply::Handled();
    }
    if (key == EKeys::Delete) {
        // ... (see previous note, effectively handled or ignored)
        return FReply::Handled();
    }
    if (key == EKeys::Enter || key == EKeys::KpEnter) {
        saveUndoSnapshot();
        if (m_hasSelection) deleteSelection();
        insertNewLine();
        pushUndoCommand("New Line");
        return FReply::Handled();
    }
    if (key == EKeys::Tab) {
        saveUndoSnapshot();
        insertText("    ");
        pushUndoCommand("Tab");
        return FReply::Handled();
    }
    
    return FReply::Unhandled();
}

FReply SCodeEditor::onCharInput(const Geometry& myGeometry, const FCharEvent& event) {
    if (m_readOnly) return FReply::Unhandled();
    unsigned int codepoint = event.codepoint;
    if (codepoint < 32 || codepoint > 126) return FReply::Unhandled();
    
    saveUndoSnapshot();
    std::string s(1, (char)codepoint);
    if (m_hasSelection) deleteSelection();
    insertText(s);
    pushUndoCommand("Type");
    return FReply::Handled();
}

FReply SCodeEditor::onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) {
    float lineHeight = getLineHeight();
    float viewHeight = m_AllottedGeometry.size().y;
    float totalHeight = m_lines.size() * lineHeight;

    bool shiftPressed = scrollEvent.hasShift();
    if (shiftPressed) {
        float scrollAmount = scrollEvent.deltaY * lineHeight * 3;
        m_scrollOffset.x = std::max(0.0f, m_scrollOffset.x - scrollAmount);
        return FReply::Handled();
    }
    
    float scrollAmount = scrollEvent.deltaY * lineHeight * 3;
    m_scrollOffset.y = std::max(0.0f, m_scrollOffset.y - scrollAmount);
    
    if (totalHeight > viewHeight) {
        m_scrollOffset.y = std::min(m_scrollOffset.y, totalHeight - viewHeight + viewHeight/2);
    } else {
        m_scrollOffset.y = 0;
    }
    return FReply::Handled();
}

// --- Cursor and Editing ---

void SCodeEditor::scrollToCursor() {
    float lineHeight = getLineHeight();
    float viewHeight = m_AllottedGeometry.size().y;
    if (viewHeight <= 0) return;
    
    float cursorY = m_cursor.line * lineHeight;
    if (cursorY < m_scrollOffset.y) {
        m_scrollOffset.y = cursorY;
    } else if (cursorY + lineHeight > m_scrollOffset.y + viewHeight) {
        m_scrollOffset.y = cursorY + lineHeight - viewHeight;
    }
    
    float viewWidth = m_AllottedGeometry.size().x - (m_showLineNumbers ? 40.0f : 0.0f);
    float cursorX = getColumnX(m_cursor.line, m_cursor.col);
    
    if (cursorX < m_scrollOffset.x) {
        m_scrollOffset.x = cursorX;
    } else if (cursorX > m_scrollOffset.x + viewWidth - 20) {
        m_scrollOffset.x = cursorX - viewWidth + 20;
    }
}

void SCodeEditor::moveCursor(int dx, int dy, bool select) {
    if (select && !m_hasSelection) {
        m_selectionStart = m_cursor;
        m_hasSelection = true;
    }
    if (!select) m_hasSelection = false;
    
    m_cursor.line += dy;
    m_cursor.col += dx;
    
    if (m_cursor.line < 0) {
        m_cursor.line = 0;
        m_cursor.col = 0;
    } else if (m_cursor.line >= static_cast<int>(m_lines.size())) {
        m_cursor.line = (int)m_lines.size() - 1;
        m_cursor.col = (int)m_lines.back().length();
    }
    
    int len = (int)m_lines[m_cursor.line].length();
    if (m_cursor.col < 0) {
        if (m_cursor.line > 0) {
            m_cursor.line--;
            m_cursor.col = (int)m_lines[m_cursor.line].length();
        } else {
            m_cursor.col = 0;
        }
    } else if (m_cursor.col > len) {
        if (m_cursor.line < static_cast<int>(m_lines.size()) - 1) {
            m_cursor.line++;
            m_cursor.col = 0;
        } else {
            m_cursor.col = len;
        }
    }
    
    m_blinkTime = 0.0f;
    scrollToCursor();
}

void SCodeEditor::insertText(const std::string& str) {
    std::string& line = m_lines[m_cursor.line];
    line.insert(m_cursor.col, str);
    m_cursor.col += (int)str.length();
    updateTokens();
    scrollToCursor();
    updateAutoComplete();
}

void SCodeEditor::insertNewLine() {
    std::string& line = m_lines[m_cursor.line];
    std::string nextLine = line.substr(m_cursor.col);
    line = line.substr(0, m_cursor.col);
    
    m_lines.insert(m_lines.begin() + m_cursor.line + 1, nextLine);
    m_cursor.line++;
    m_cursor.col = 0;
    updateTokens();
    scrollToCursor();
    m_showAutoComplete = false;
}

void SCodeEditor::backspace() {
    if (m_cursor.col > 0) {
        std::string& line = m_lines[m_cursor.line];
        line.erase(m_cursor.col - 1, 1);
        m_cursor.col--;
        updateTokens();
        scrollToCursor();
        updateAutoComplete();
    } else if (m_cursor.line > 0) {
        std::string current = m_lines[m_cursor.line];
        int prevLen = (int)m_lines[m_cursor.line - 1].length();
        m_lines[m_cursor.line - 1] += current;
        m_lines.erase(m_lines.begin() + m_cursor.line);
        m_cursor.line--;
        m_cursor.col = prevLen;
        updateTokens();
        scrollToCursor();
        m_showAutoComplete = false;
    }
}

void SCodeEditor::deleteSelection() {
    m_hasSelection = false;
}

// --- Painting ---

void SCodeEditor::onPaint(const PaintContext& context) const {
    std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
    if (!fr) return;
    
    const auto& geo = m_AllottedGeometry;
    float x = context.parentGeometry.absolutePosition().x;
    float y = context.parentGeometry.absolutePosition().y;
    float w = geo.size().x;
    float h = geo.size().y;
    
    context.renderer.pushClipRect({x, y, w, h});
    
    float lineHeight = getLineHeight();
    float gutterWidth = m_showLineNumbers ? 40.0f : 0.0f;
    
    context.renderer.drawRect({x, y, w, h}, m_theme.Background);
    
    if (m_showLineNumbers) {
        context.renderer.drawRect({x, y, gutterWidth, h}, m_theme.LineNumberBg);
    }
    
    int startLine = std::max(0, (int)(m_scrollOffset.y / lineHeight));
    int endLine = std::min((int)m_lines.size(), startLine + (int)(geo.size().y / lineHeight) + 2);
    
    float contentX = x + gutterWidth + 4;
    float ascent = TextUtils::getAscent(fr);
    
    for (int i = startLine; i < endLine; ++i) {
        float lineY = y + (i * lineHeight) - m_scrollOffset.y;
        
        if (i == m_cursor.line && isFocused()) {
            context.renderer.drawRect({x + gutterWidth, lineY, w - gutterWidth, lineHeight}, m_theme.CurrentLine);
        }
        
        if (m_showLineNumbers) {
            std::string numStr = std::to_string(i + 1);
            float numWidth = TextUtils::measureTextWidth(fr, numStr);
            
            float numX = x + gutterWidth - numWidth - 4;
            float numY = lineY + (lineHeight + ascent) / 2 - 2;
            drawSimpleText(context, numStr, numX, numY, m_theme.LineNumberFg);
        }
        
        if (i < static_cast<int>(m_tokens.size())) {
            float textX = contentX - m_scrollOffset.x;
            float textY = lineY + (lineHeight + ascent) / 2 - 2;
            
            for (const auto& token : m_tokens[i]) {
                drawSimpleText(context, token.text, textX, textY, token.color);
                textX += getTokenWidth(token.text);
            }
        }
    }
    
    if (isFocused()) {
        if (m_cursor.line >= startLine && m_cursor.line < endLine) {
            float cursorY = y + (m_cursor.line * lineHeight) - m_scrollOffset.y;
            float cursorX = contentX + getColumnX(m_cursor.line, m_cursor.col) - m_scrollOffset.x;
            
            glm::vec4 cursorColor = m_theme.Cursor;
            float pulse = 0.65f + 0.35f * std::sin(m_blinkTime * 1.0f);
            cursorColor.a *= pulse;
            context.renderer.drawRect({cursorX, cursorY, 2.0f, lineHeight}, cursorColor);

            drawAutoCompletePopup(context, cursorX, cursorY, lineHeight);
        }
    }
    
    float totalHeight = m_lines.size() * lineHeight;
    if (totalHeight > h) {
        float scrollbarWidth = 10.0f;
        float trackX = x + w - scrollbarWidth;
        
        context.renderer.drawRect({trackX, y, scrollbarWidth, h}, {0.1f, 0.1f, 0.15f, 1.0f});
        
        float viewRatio = h / totalHeight;
        float thumbHeight = std::max(20.0f, h * viewRatio);
        float maxScroll = totalHeight - h;
        float scrollRatio = (maxScroll > 0) ? m_scrollOffset.y / maxScroll : 0.0f;
        float thumbY = y + scrollRatio * (h - thumbHeight);
        
        glm::vec4 thumbColor = isFocused() ? glm::vec4(0.5f, 0.5f, 0.5f, 1.0f) : glm::vec4(0.35f, 0.35f, 0.35f, 1.0f);
        context.renderer.drawRoundedRect({trackX + 2, thumbY, scrollbarWidth - 4, thumbHeight}, thumbColor, 3.0f);
    }
    
    context.renderer.popClipRect();
}

// --- Tokenization ---

void SCodeEditor::updateTokens() {
    m_tokens.clear();
    m_tokens.resize(m_lines.size());
    
    for (size_t i = 0; i < m_lines.size(); ++i) {
        tokenizeLine(m_lines[i], m_tokens[i]);
    }
}

void SCodeEditor::tokenizeLine(const std::string& line, std::vector<Token>& outTokens) {
    std::string current;
    
    for (size_t i = 0; i < line.size(); ++i) {
        char c = line[i];
        
        // String literal
        if (c == '"') {
            if (!current.empty()) flushToken(current, outTokens);
            current += c;
            i++;
            while (i < line.size() && line[i] != '"') {
                if (line[i] == '\\' && i+1 < line.size()) { current += line[i++]; }
                current += line[i++];
            }
            if (i < line.size()) current += line[i];
            outTokens.push_back({current, m_theme.String});
            current.clear();
            continue;
        }
        
        // Comment
        if (c == '/' && i+1 < line.size() && line[i+1] == '/') {
            if (!current.empty()) flushToken(current, outTokens);
            current = line.substr(i);
            outTokens.push_back({current, m_theme.Comment});
            return;
        }
        
        // Number
        if (isdigit(c)) {
            if (!current.empty() && !isdigit(current.back()) && !isalpha(current.back())) flushToken(current, outTokens);
            if (!current.empty() && isalpha(current.back())) {
                current += c;
                continue;
            }
            current += c;
            continue;
        }
        
        // Delimiter
        if (!isalnum(c) && c != '_') {
            if (!current.empty()) flushToken(current, outTokens);
            outTokens.push_back({std::string(1, c), m_theme.Foreground});
            continue;
        }
        
        current += c;
    }
    if (!current.empty()) flushToken(current, outTokens);
}

void SCodeEditor::flushToken(std::string& text, std::vector<Token>& outTokens) {
    if (text.empty()) return;
    
    glm::vec4 color = m_theme.Foreground;
    
    if (m_keywords.count(text)) color = m_theme.Keyword;
    else if (m_types.count(text)) color = m_theme.Type;
    else if (text.size() > 1 && text[0] == '#') color = m_theme.Preprocessor;
    else if (isdigit(text[0])) color = m_theme.Number;
    
    outTokens.push_back({text, color});
    text.clear();
}

void SCodeEditor::updateAutoComplete() {
    m_autoCompleteCandidates.clear();
    m_autoCompleteIndex = 0;
    m_showAutoComplete = false;
    m_currentPrefix.clear();

    if (m_cursor.line < 0 || m_cursor.line >= (int)m_lines.size()) return;
    const std::string& line = m_lines[m_cursor.line];
    if (m_cursor.col <= 0 || m_cursor.col > (int)line.size()) return;

    // Find current word prefix behind cursor
    int start = m_cursor.col - 1;
    while (start >= 0 && (isalnum((unsigned char)line[start]) || line[start] == '_')) {
        start--;
    }
    start++;

    m_currentPrefix = line.substr(start, m_cursor.col - start);
    if (m_currentPrefix.size() < 2) return; // Only trigger for 2+ chars

    // Search keywords and types for matching prefix
    std::set<std::string> matches;
    for (const auto& kw : m_keywords) {
        if (kw.find(m_currentPrefix) == 0 && kw != m_currentPrefix) {
            matches.insert(kw);
        }
    }
    for (const auto& tp : m_types) {
        if (tp.find(m_currentPrefix) == 0 && tp != m_currentPrefix) {
            matches.insert(tp);
        }
    }

    if (!matches.empty()) {
        for (const auto& m : matches) {
            m_autoCompleteCandidates.push_back(m);
            if (m_autoCompleteCandidates.size() >= 8) break; // Limit to top 8 suggestions
        }
        m_showAutoComplete = true;
    }
}

void SCodeEditor::acceptAutoComplete() {
    if (!m_showAutoComplete || m_autoCompleteCandidates.empty()) return;
    if (m_autoCompleteIndex < 0 || m_autoCompleteIndex >= (int)m_autoCompleteCandidates.size()) return;

    std::string choice = m_autoCompleteCandidates[m_autoCompleteIndex];
    std::string remaining = choice.substr(m_currentPrefix.size());

    insertText(remaining);

    m_showAutoComplete = false;
    m_autoCompleteCandidates.clear();
}

void SCodeEditor::drawAutoCompletePopup(const PaintContext& context, float cursorX, float cursorY, float lineHeight) const {
    if (!m_showAutoComplete || m_autoCompleteCandidates.empty()) return;

    std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
    if (!fr) return;

    float popupW = 160.0f;
    float itemH = lineHeight;
    float popupH = m_autoCompleteCandidates.size() * itemH + 6.0f;
    float popupX = cursorX;
    float popupY = cursorY + lineHeight + 2.0f;

    // Outer popup card & shadow
    context.renderer.drawRect({popupX - 2, popupY - 2, popupW + 4, popupH + 4}, {0.0f, 0.0f, 0.0f, 0.4f});
    context.renderer.drawRoundedRect({popupX, popupY, popupW, popupH}, {0.18f, 0.18f, 0.22f, 0.98f}, 6.0f);
    context.renderer.drawRoundedRectOutline({popupX, popupY, popupW, popupH}, {0.35f, 0.35f, 0.45f, 1.0f}, 6.0f, 1.0f);

    float ascent = TextUtils::getAscent(fr);

    for (size_t i = 0; i < m_autoCompleteCandidates.size(); ++i) {
        float itemY = popupY + 3.0f + i * itemH;
        bool isSelected = ((int)i == m_autoCompleteIndex);

        if (isSelected) {
            context.renderer.drawRoundedRect({popupX + 3.0f, itemY, popupW - 6.0f, itemH}, {0.25f, 0.45f, 0.75f, 0.9f}, 4.0f);
        }

        const auto& candidate = m_autoCompleteCandidates[i];
        glm::vec4 textColor = isSelected ? glm::vec4(1.0f) : glm::vec4(0.85f, 0.85f, 0.85f, 1.0f);

        float textY = itemY + (itemH + ascent) / 2.0f - 2.0f;
        drawSimpleText(context, candidate, popupX + 8.0f, textY, textColor);
    }
}

// --- Helper Methods ---

void SCodeEditor::drawSimpleText(const PaintContext& context, const std::string& text, float x, float y, const glm::vec4& color) const {
    std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
    if (!fr) return;
    
    TextUtils::drawText(context.renderer, fr, text, x, y, color);
}

float SCodeEditor::getTokenWidth(const std::string& text) const {
    std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
    return TextUtils::measureTextWidth(fr, text);
}

float SCodeEditor::getLineHeight() const {
    std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
    float baseHeight = TextUtils::getLineHeight(fr);
    return baseHeight * m_lineHeightMult;
}

float SCodeEditor::getColumnX(int line, int col) const {
    if (line >= static_cast<int>(m_lines.size())) return 0;
    const std::string& text = m_lines[line];
    int safeCol = std::min(col, (int)text.length());
    return getTokenWidth(text.substr(0, safeCol));
}

void SCodeEditor::screenToCursor(const glm::vec2& pos) {
    float x = pos.x - (m_AllottedGeometry.absolutePosition().x + (m_showLineNumbers ? 40.0f : 0.0f)) + m_scrollOffset.x;
    float y = pos.y - m_AllottedGeometry.absolutePosition().y + m_scrollOffset.y;
    
    float lineHeight = getLineHeight();
    m_cursor.line = std::clamp((int)(y / lineHeight), 0, (int)m_lines.size() - 1);
    
    const std::string& line = m_lines[m_cursor.line];
    float curX = 0;
    int col = 0;
    for (char c : line) {
        float cw = getTokenWidth(std::string(1, c));
        if (curX + cw/2 > x) break;
        curX += cw;
        col++;
    }
    m_cursor.col = col;
}

} // namespace Engivix::UI



