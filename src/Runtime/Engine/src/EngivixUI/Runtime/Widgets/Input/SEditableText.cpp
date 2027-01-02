#include "SEditableText.h"
#include <algorithm>
#include <cmath>
#include "EngivixUI/Runtime/Core/Interfaces/IUIInputProvider.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "Input/CursorManager.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"

namespace Engivix::UI {

class FEditableTextSnapshotCommand : public Engivix::ICommand {
public:
    FEditableTextSnapshotCommand(SEditableText* editor, const std::string& oldText, int oldCursor, const std::string& newText, int newCursor)
        : m_editor(editor), m_oldText(oldText), m_oldCursor(oldCursor), m_newText(newText), m_newCursor(newCursor) {}
        
    void Execute() override {
        m_editor->text(m_newText);
    }
    
    void Undo() override {
        m_editor->text(m_oldText);
    }
    
    std::string GetDescription() const override {
        return "Edit Text";
    }

private:
    SEditableText* m_editor;
    std::string m_oldText;
    int m_oldCursor;
    std::string m_newText;
    int m_newCursor;
};

// Helper for unicode conversion
static std::string codepointToUtf8(unsigned int codepoint) {
    std::string out;
    if (codepoint <= 0x7f) out.append(1, static_cast<char>(codepoint));
    else if (codepoint <= 0x7ff) {
        out.append(1, static_cast<char>(0xc0 | ((codepoint >> 6) & 0x1f)));
        out.append(1, static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
    else if (codepoint <= 0xffff) {
        out.append(1, static_cast<char>(0xe0 | ((codepoint >> 12) & 0x0f)));
        out.append(1, static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        out.append(1, static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
    else if (codepoint <= 0x10ffff) {
        out.append(1, static_cast<char>(0xf0 | ((codepoint >> 18) & 0x07)));
        out.append(1, static_cast<char>(0x80 | ((codepoint >> 12) & 0x3f)));
        out.append(1, static_cast<char>(0x80 | ((codepoint >> 6) & 0x3f)));
        out.append(1, static_cast<char>(0x80 | (codepoint & 0x3f)));
    }
    return out;
}

SEditableText& SEditableText::text(const std::string& t) {
    m_text.Set(t);
    m_cursorPos = (int)t.length();
    clearSelection();
    invalidate(EInvalidateReason::Layout);
    return *this;
}

SEditableText& SEditableText::bindText(TProperty<std::string>& property) {
    // Property -> Widget (subscribe to property changes)
    m_bindingHandle = property.SubscribeAndCall([this](const std::string& value) {
        if (m_text.Get() != value) {
            m_text.Set(value);
            m_cursorPos = static_cast<int>(value.length());
            clearSelection();
        }
    });
    
    // Widget -> Property (on text committed)
    m_boundPropertyState = property.GetState();
    return *this;
}

void SEditableText::selectAll() {
    std::string val = m_text.Get();
    if (!val.empty()) {
        m_selectionStart = 0;
        m_selectionEnd = (int)val.length();
        m_cursorPos = m_selectionEnd;
    }
}

void SEditableText::clearSelection() {
    m_selectionStart = -1;
    m_selectionEnd = -1;
}

void SEditableText::deleteSelection() {
    if (hasSelection()) {
        int minPos = getSelectionMin();
        int maxPos = getSelectionMax();
        captureUndoSnapshot();
        
        std::string val = m_text.Get();
        if (minPos < val.length()) {
             val.erase(minPos, std::min((size_t)(maxPos - minPos), val.length() - minPos));
             m_text.Set(val);
        }
        
        m_cursorPos = minPos;
        clearSelection();
        pushUndoSnapshot(m_undoSnapshotText, m_undoSnapshotCursor, m_text.Get(), m_cursorPos);
        notifyTextChanged();
    }
}

void SEditableText::captureUndoSnapshot() {
    m_undoSnapshotText = m_text.Get();
    m_undoSnapshotCursor = m_cursorPos;
}

void SEditableText::pushUndoSnapshot(const std::string& oldText, int oldCursor, const std::string& newText, int newCursor) {
    if (oldText == newText) return;
    auto cmd = std::make_shared<FEditableTextSnapshotCommand>(this, oldText, oldCursor, newText, newCursor);
    Engivix::CommandHistory::ExecuteCommand(cmd);
}

void SEditableText::onFocusGained() {
    setFocused(true);
    m_cursorBlinkTime = 0.0f;
}

void SEditableText::onFocusLost(Ref<SWidget> newFocus) {
    setFocused(false);
    m_isSelecting = false;
    clearSelection();
    if (m_onTextCommitted) {
        m_onTextCommitted(m_text.Get());
    }
}

//=========================================================================
// Custom Animation Needs - Cursor blinking animation
//=========================================================================
// This widget needs tick when focused for cursor blink animation.
//=========================================================================
bool SEditableText::needsTick() const {
    return isFocused();
}

void SEditableText::onTick(float deltaTime) {
    if (isFocused()) {
        m_cursorBlinkTime += deltaTime;
        invalidate(EInvalidateReason::Paint);
    }
}

void SEditableText::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    //=========================================================================
    // Cursor Management - Using abstraction instead of VulkanApplication
    //=========================================================================
    // This decouples the widget from the application singleton, making it:
    // - Easier to test (can mock cursor manager)
    // - Platform independent (can swap implementations)
    // - Better separation of concerns
    //=========================================================================
    setCursor(ECursorType::IBeam);
}

void SEditableText::onMouseLeave(const FMouseEvent& mouseEvent) {
    CursorManager::get().resetCursor();
}

int SEditableText::getCharacterIndexAt(float absoluteX) const {
    std::string val = m_text.Get();
    if (val.empty()) return 0;

    std::shared_ptr<IFontRenderer> fr = TextUtils::getActiveFont(m_fontRenderer);
    float scale = fr ? TextUtils::getFontScale(fr) : 1.0f;
    float startX = m_AllottedGeometry.absolutePosition().x + m_style.Padding.Left;

    if (absoluteX <= startX) return 0;

    float currentX = startX;
    for (size_t i = 0; i < val.length(); ++i) {
        float advance = 8.0f; // Robust fallback character width
        if (fr) {
            const auto* cd = fr->getCharData(val[i]);
            if (cd && cd->xAdvance > 0.0f) {
                advance = cd->xAdvance * scale;
            }
        }

        // If mouse is before the middle of this character, cursor is at index i
        if (absoluteX < currentX + advance * 0.5f) {
            return static_cast<int>(i);
        }
        currentX += advance;
    }

    return static_cast<int>(val.length());
}

FReply SEditableText::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (myGeometry.scale() < 0.85f) {
        return FReply::Unhandled();
    }
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        int charIdx = getCharacterIndexAt(mouseEvent.position.x);
        m_cursorPos = charIdx;
        m_selectionStart = charIdx;
        m_selectionEnd = charIdx;
        m_isSelecting = true;
        m_cursorBlinkTime = 0.0f;
        invalidate(EInvalidateReason::Paint);
        return FReply::Handled().setFocus().capture();
    }
    return FReply::Unhandled();
}

FReply SEditableText::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton && m_isSelecting) {
        m_isSelecting = false;
        if (m_selectionStart == m_selectionEnd) {
            clearSelection();
        }
        invalidate(EInvalidateReason::Paint);
        return FReply::Handled().release();
    }
    return FReply::Unhandled();
}

void SEditableText::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_isSelecting) {
        int charIdx = getCharacterIndexAt(mouseEvent.position.x);
        m_cursorPos = charIdx;
        m_selectionEnd = charIdx;
        m_cursorBlinkTime = 0.0f;
        invalidate(EInvalidateReason::Paint);
    }
}

FReply SEditableText::onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        std::string val = m_text.Get();
        if (!val.empty()) {
            int clickedIdx = getCharacterIndexAt(mouseEvent.position.x);
            clickedIdx = std::clamp(clickedIdx, 0, (int)val.length());

            int start = clickedIdx;
            while (start > 0 && (isalnum((unsigned char)val[start - 1]) || val[start - 1] == '_')) {
                start--;
            }

            int end = clickedIdx;
            while (end < (int)val.length() && (isalnum((unsigned char)val[end]) || val[end] == '_')) {
                end++;
            }

            if (start == end && clickedIdx < (int)val.length()) {
                end = clickedIdx + 1;
            }

            m_selectionStart = start;
            m_selectionEnd = end;
            m_cursorPos = end;
            m_isSelecting = false;
            invalidate(EInvalidateReason::Paint);
            return FReply::Handled().setFocus();
        }
    }
    return FReply::Unhandled();
}

void SEditableText::onMouseCaptureLost() {
    m_isSelecting = false;
}

FReply SEditableText::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
    if (myGeometry.scale() < 0.85f) {
        return FReply::Unhandled();
    }
    EKeys key = keyEvent.key;
    EInputMods mods = keyEvent.mods;
    bool shift = keyEvent.hasShift();
    
    // Navigation
    if (key == EKeys::Left) {
        if (shift) {
            if (!hasSelection()) {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            if (m_cursorPos > 0) {
                m_cursorPos--;
                m_selectionEnd = m_cursorPos;
            }
        } else {
            if (hasSelection()) {
                m_cursorPos = getSelectionMin();
                clearSelection();
            } else if (m_cursorPos > 0) {
                m_cursorPos--;
            }
        }
        invalidate(EInvalidateReason::Paint);
        return FReply::Handled();
    }
    
    if (key == EKeys::Right) {
        if (shift) {
            if (!hasSelection()) {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            if (m_cursorPos < (int)m_text.Get().length()) {
                m_cursorPos++;
                m_selectionEnd = m_cursorPos;
            }
        } else {
            if (hasSelection()) {
                m_cursorPos = getSelectionMax();
                clearSelection();
            } else if (m_cursorPos < (int)m_text.Get().length()) {
                m_cursorPos++;
            }
        }
        invalidate(EInvalidateReason::Paint);
        return FReply::Handled();
    }

    if (key == EKeys::Home) {
        if (shift) {
            if (!hasSelection()) {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            m_cursorPos = 0;
            m_selectionEnd = 0;
        } else {
            m_cursorPos = 0;
            clearSelection();
        }
        invalidate(EInvalidateReason::Paint);
        return FReply::Handled();
    }

    if (key == EKeys::End) {
        if (shift) {
            if (!hasSelection()) {
                m_selectionStart = m_cursorPos;
                m_selectionEnd = m_cursorPos;
            }
            m_cursorPos = (int)m_text.Get().length();
            m_selectionEnd = m_cursorPos;
        } else {
            m_cursorPos = (int)m_text.Get().length();
            clearSelection();
        }
        invalidate(EInvalidateReason::Paint);
        return FReply::Handled();
    }
    
    // Deletion
    if (key == EKeys::Backspace) {
        if (hasSelection()) {
            deleteSelection();
        } else if (m_cursorPos > 0) {
            captureUndoSnapshot();
            std::string val = m_text.Get();
            if (m_cursorPos - 1 < val.length()) {
                val.erase(m_cursorPos - 1, 1);
                m_text.Set(val);
                m_cursorPos--;
                pushUndoSnapshot(m_undoSnapshotText, m_undoSnapshotCursor, m_text.Get(), m_cursorPos);
                notifyTextChanged();
            }
        }
        return FReply::Handled();
    }
    
    if (key == EKeys::Delete) {
        if (hasSelection()) {
            deleteSelection();
        } else if (m_cursorPos < (int)m_text.Get().length()) {
            captureUndoSnapshot();
            std::string val = m_text.Get();
            if (m_cursorPos < val.length()) {
                val.erase(m_cursorPos, 1);
                m_text.Set(val);
                pushUndoSnapshot(m_undoSnapshotText, m_undoSnapshotCursor, m_text.Get(), m_cursorPos);
                notifyTextChanged();
            }
        }
        return FReply::Handled();
    }

    // Confirmation
    if (key == EKeys::Enter || key == EKeys::KpEnter) {
        if (m_onTextCommitted) {
            m_onTextCommitted(m_text.Get());
        }
        return FReply::Handled(); // Or Unhandled if we want to bubble cancel? Usually handled.
    }

    // Select All (Ctrl+A)
    if (key == EKeys::A && HasMod(mods, EInputMods::Control)) {
        selectAll();
        return FReply::Handled();
    }
    

    // Cut (Ctrl+X)
    if (key == EKeys::X && HasMod(mods, EInputMods::Control)) {
        if (hasSelection()) {
            int minSel = getSelectionMin();
            int maxSel = getSelectionMax();
            std::string val = m_text.Get();
            if (minSel >= 0 && maxSel <= (int)val.length()) {
                std::string selectedText = val.substr(minSel, maxSel - minSel);
                GetUIInputProvider().SetClipboardText(selectedText);
                deleteSelection();
            }
        }
        return FReply::Handled();
    }

    // Copy (Ctrl+C)
    if (key == EKeys::C && HasMod(mods, EInputMods::Control)) {
        if (hasSelection()) {
            int minSel = getSelectionMin();
            int maxSel = getSelectionMax();
            std::string val = m_text.Get();
            if (minSel >= 0 && maxSel <= (int)val.length()) {
                std::string selectedText = val.substr(minSel, maxSel - minSel);
                GetUIInputProvider().SetClipboardText(selectedText);
            }
        }
        return FReply::Handled();
    }

    // Paste (Ctrl+V)
    if (key == EKeys::V && HasMod(mods, EInputMods::Control)) {
        std::string clipboardText = GetUIInputProvider().GetClipboardText();
        if (!clipboardText.empty()) {
            if (hasSelection()) {
                deleteSelection();
            }
            captureUndoSnapshot();

            std::string val = m_text.Get();
            if (m_cursorPos <= (int)val.length()) {
                val.insert(m_cursorPos, clipboardText);
                m_text.Set(val);
                m_cursorPos += (int)clipboardText.length();
                pushUndoSnapshot(m_undoSnapshotText, m_undoSnapshotCursor, m_text.Get(), m_cursorPos);
                notifyTextChanged();
            }
        }
        return FReply::Handled();
    }

    return FReply::Unhandled();
}

// ... codepointToUtf8 ...

FReply SEditableText::onCharInput(const Geometry& myGeometry, const FCharEvent& event) {
    if (myGeometry.scale() < 0.85f) {
        return FReply::Unhandled();
    }
    unsigned int codepoint = event.codepoint;
    if (codepoint >= 32) {
        // Check filter if set
        if (m_inputFilter && !m_inputFilter(codepoint)) {
            return FReply::Unhandled();
        }
        
        // Delete selection first if exists
        if (hasSelection()) {
            deleteSelection();
        }
        captureUndoSnapshot();
        
        std::string utf8 = codepointToUtf8(codepoint);
        std::string val = m_text.Get();
        if (m_cursorPos <= val.length()) {
             val.insert(m_cursorPos, utf8);
             m_text.Set(val);
             m_cursorPos += static_cast<int>(utf8.length());
             pushUndoSnapshot(m_undoSnapshotText, m_undoSnapshotCursor, m_text.Get(), m_cursorPos);
             notifyTextChanged();
        }
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

glm::vec2 SEditableText::computeDesiredSize() const {
    std::string val = m_text.Get();
    std::string textToMeasure = val.empty() ? m_placeholder : val;
    if (textToMeasure.empty()) textToMeasure = "A"; // Min height for empty text
    
    // Use TextUtils for consistent measurement and fallback to global font
    float textWidth = TextUtils::measureTextWidth(m_fontRenderer, textToMeasure);
    float textHeight = TextUtils::getLineHeight(m_fontRenderer);
    
    return {
        m_style.Padding.Left + textWidth + m_style.Padding.Right + 4.0f, // +4 for cursor/caret
        m_style.Padding.Top + textHeight + m_style.Padding.Bottom
    };
}

void SEditableText::onPaint(const PaintContext& context) const {
    // Background
    FBrush bg = isFocused() ? m_style.BackgroundFocused : m_style.Background;
    FBrush border = isFocused() ? m_style.BorderFocusedColor : m_style.BorderColor;
    
    glm::vec4 rect = {
        m_AllottedGeometry.absolutePosition().x,
        m_AllottedGeometry.absolutePosition().y,
        m_AllottedGeometry.size().x,
        m_AllottedGeometry.size().y
    };
    
    float zoom = m_AllottedGeometry.scale();
    if (zoom < 0.85f) {
        // Render static text only, no background, border, focus rings, or cursor
        std::shared_ptr<IFontRenderer> fr = TextUtils::getActiveFont(m_fontRenderer);
        if (fr) {
            float ascent = TextUtils::getAscent(fr);
            float descent = TextUtils::getDescent(fr);
            float textLineHeight = TextUtils::getLineHeight(fr);
                
            float contentTop = rect.y + m_style.Padding.Top;
            float contentBottom = rect.y + rect.w - m_style.Padding.Bottom;
            float centerY = (contentTop + contentBottom) * 0.5f;
            float x = rect.x + m_style.Padding.Left;
            float capHeight = ascent * 0.77f;
            float y = std::round(centerY + capHeight * 0.5f);
            
            std::string val = m_text.Get();
            glm::vec4 textColor = m_style.TextBrush.TintColor;
            if (!isEnabled()) textColor = {0.5f, 0.5f, 0.5f, 1.0f};

            if (context.elementList) {
                context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
            }

            if (val.empty()) {
                if (!m_placeholder.empty()) {
                    glm::vec4 placeholderColor = m_style.PlaceholderBrush.TintColor;
                    placeholderColor.a *= 0.7f;
                    TextUtils::drawText(context.renderer, fr, m_placeholder, x, y, placeholderColor);
                }
            } else {
                TextUtils::drawText(context.renderer, fr, val, x, y, textColor);
            }

            if (context.elementList) {
                context.elementList->PopLayer();
            }
        }
        return;
    }
    
    // Draw BG
    if (m_style.Corners.getRadius() > 0) {
        context.renderer.drawRoundedRect(rect, bg.TintColor, m_style.Corners.getRadius());
        
        // Draw Border
        if (m_style.BorderWidth > 0 && border.TintColor.a > 0.0f) {
             context.renderer.drawRoundedRectOutline(rect, border.TintColor, m_style.Corners.getRadius(), m_style.BorderWidth);
        }
    } else {
        context.renderer.drawRect(rect, bg.TintColor);
    }
    
    // Draw Focus Ring
    if (isFocused()) {
        context.drawFocusRingDefault(rect, m_style.Corners.getRadius());
    }

    // Elevate layer for foreground: Selection, Text, and Cursor strictly above background and outline
    if (context.elementList) {
        context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
    }
    
    // Draw Content
    std::shared_ptr<IFontRenderer> fr = TextUtils::getActiveFont(m_fontRenderer);
    if (fr) {
        float scale = TextUtils::getFontScale(fr);

        float ascent = TextUtils::getAscent(fr);
        float descent = TextUtils::getDescent(fr);
        float textLineHeight = TextUtils::getLineHeight(fr);
            
        // Optical & geometric vertical centering within widget bounds
        float contentTop = rect.y + m_style.Padding.Top;
        float contentBottom = rect.y + rect.w - m_style.Padding.Bottom;
        float centerY = (contentTop + contentBottom) * 0.5f;
        float x = rect.x + m_style.Padding.Left;
        float capHeight = ascent * 0.77f;
        float y = std::round(centerY + capHeight * 0.5f);
        
        // Cursor and selection geometry
        float cursorHeight = std::min(std::max(rect.w - 4.0f, 10.0f), textLineHeight);
        float cursorY = std::round(centerY - cursorHeight * 0.5f);
        
        // Calculate character positions for selection rendering
        std::vector<float> charPositions;
        charPositions.push_back(x);
        float currentX = x;
        
        std::string val = m_text.Get();
        const std::string& textToRender = val.empty() ? m_placeholder : val;
        
        for (size_t i = 0; i < textToRender.length(); ++i) {
            float advance = 8.0f;
            if (fr) {
                const auto* cd = fr->getCharData(textToRender[i]);
                if (cd && cd->xAdvance > 0.0f) advance = cd->xAdvance * scale;
            }
            currentX += advance;
            charPositions.push_back(currentX);
        }

        // Draw selection highlight
        if (hasSelection() && isFocused() && !val.empty() && charPositions.size() > 1) {
            int minSel = std::clamp(getSelectionMin(), 0, (int)charPositions.size() - 1);
            int maxSel = std::clamp(getSelectionMax(), 0, (int)charPositions.size() - 1);
            
            if (minSel < maxSel) {
                float selStartX = charPositions[minSel];
                float selEndX = charPositions[maxSel];
                
                glm::vec4 selColor = m_style.SelectionColor.TintColor;
                if (selColor.a <= 0.05f) {
                    selColor = glm::vec4(0.12f, 0.45f, 0.90f, 0.55f);
                }
                context.renderer.drawRect({selStartX, cursorY, selEndX - selStartX, cursorHeight}, selColor);
            }
        }
        
        // Draw text
        glm::vec4 textColor = m_style.TextBrush.TintColor;
        if (!isEnabled()) textColor = {0.5f, 0.5f, 0.5f, 1.0f}; // Disabled state

        if (val.empty()) {
            if (!m_placeholder.empty()) {
                glm::vec4 placeholderColor = m_style.PlaceholderBrush.TintColor;
                placeholderColor.a *= 0.7f;
                TextUtils::drawText(context.renderer, fr, m_placeholder, x, y, placeholderColor);
            }
        } else {
            TextUtils::drawText(context.renderer, fr, val, x, y, textColor);
        }
        
        // Draw cursor with smooth pulse animation
        if (isFocused() && !hasSelection()) {
            float cursorX = charPositions[std::min(m_cursorPos, (int)charPositions.size()-1)];
            glm::vec4 cursorColor = m_style.CursorColor.TintColor;
            // Smooth pulse: oscillate alpha between 0.3 and 1.0 using sine wave
            float pulse = Theme::getCursorPulseAlpha(m_cursorBlinkTime);
            cursorColor.a *= pulse;
            context.renderer.drawRect(glm::vec4{cursorX, cursorY, 2.0f, cursorHeight}, cursorColor);
        }
    } else if (!m_text.Get().empty()) {
          ENG_UI_ASSET_INVALID(EAssetType::Font, "SEditableText::onPaint");
    }

    if (context.elementList) {
        context.elementList->PopLayer();
    }
}

void SEditableText::notifyTextChanged() {
    // Push to bound property (Widget -> Property)
    std::string val = m_text.Get();
    if (auto state = m_boundPropertyState.lock()) {
        if (state->value != val) {
            state->value = val;
            state->Notify();
        }
    }
    if (m_onTextChanged) {
        m_onTextChanged(val);
    }
    // Size might have changed, trigger parent re-layout
    invalidate(EInvalidateReason::Layout);
}

} // namespace Engivix::UI



