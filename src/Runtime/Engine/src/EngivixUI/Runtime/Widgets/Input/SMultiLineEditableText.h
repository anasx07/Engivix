#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <functional>
#include <string>
#include <vector>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// FMultiLineTextStyle now in Core/Styles/InputStyles.h

class ENG_UI_CORE_API SMultiLineEditableText : public SLeafWidget {
public:
    virtual bool isTextInputWidget() const override { return true; }
    using FOnTextChanged = std::function<void(const std::string&)>;
    
    SMultiLineEditableText& text(const std::string& t);
    
    SMultiLineEditableText& placeholder(const std::string& p) {
        m_placeholder = p;
        return *this;
    }
    
    SMultiLineEditableText& onTextChanged(FOnTextChanged handler) {
        m_onTextChanged = handler;
        return *this;
    }
    
    SMultiLineEditableText& style(const FMultiLineTextStyle& s) {
        m_style = s;
        return *this;
    }
    
    SMultiLineEditableText& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    SMultiLineEditableText& showLineNumbers(bool show) {
        m_showLineNumbers = show;
        return *this;
    }
    
    // Get text (returns by value - constructs string from multi-line storage)
    std::string getText() const;
    
    // --- Focus ---
    virtual bool isFocusable() const override { return true; }
    
    virtual void onFocusGained() override {
        setFocused(true);
        m_cursorBlinkTime = 0.0f;
    }
    
    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override {
        setFocused(false);
    }

    //=========================================================================
    // Custom Animation Needs - Cursor blinking animation
    //=========================================================================
    // This widget needs tick when focused for cursor blink animation.
    //=========================================================================
    virtual bool needsTick() const override {
        return isFocused();
    }

    virtual void onTick(float deltaTime) override {
        if (isFocused()) {
            m_cursorBlinkTime += deltaTime;
            invalidate(EInvalidateReason::Paint);
        }
    }
    
    // --- Mouse ---
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        UIApplication::get().requestCursor(ECursorType::IBeam);
    }
    
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override {
        UIApplication::get().resetCursor();
    }
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override;
    
    // --- Keyboard ---

    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    
    virtual FReply onCharInput(const Geometry& myGeometry, const FCharEvent& event) override;
    
private:
    // Convert a Unicode codepoint (UTF-32) to a UTF-8 encoded string
    static std::string codepointToUtf8(unsigned int cp);
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override;
    virtual glm::vec2 computeContentSize() const override { return computeDesiredSize(); }
    
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;

    // --- Editing Operations ---
    void insertText(const std::string& text);
    
    SMultiLineEditableText& setReadOnly(bool readOnly) { m_isReadOnly = readOnly; return *this; }
    SMultiLineEditableText& readOnly(bool r) { return setReadOnly(r); }
    bool isReadOnly() const { return m_isReadOnly; }

private:
    float getLineHeight() const {
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (fr) {
            return fr->getLineHeight();
        }
        return 18.0f;
    }
    
    void notifyTextChanged() {
        if (m_onTextChanged) {
            m_onTextChanged(getText());
        }
        invalidate(EInvalidateReason::Paint);
    }
    
    FMultiLineTextStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FOnTextChanged m_onTextChanged;
    
    std::vector<std::string> m_lines = {""};
    std::string m_placeholder = "Enter text...";
    int m_cursorLine = 0;
    int m_cursorCol = 0;
    mutable float m_scrollOffset = 0.0f;
    mutable float m_cursorBlinkTime = 0.0f;
    bool m_showLineNumbers = false;
    bool m_isReadOnly = false;
};

} // namespace Engivix::UI





