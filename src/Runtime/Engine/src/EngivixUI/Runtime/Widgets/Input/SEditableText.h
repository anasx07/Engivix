#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/InputStyles.h"
#include "Data/Property.h"
#include "Data/Observable.h"
#include "EngivixUI/Runtime/Core/Utilities/AssetTracker.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include <functional>
#include <string>
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include <deque>

namespace Engivix::UI {

// FEditableTextStyle now in Core/Styles/InputStyles.h

class ENG_UI_CORE_API SEditableText : public SLeafWidget {
public:
    SEditableText() {
        setFocusable(true);
    }

    virtual bool isTextInputWidget() const override { return true; }

    using FOnTextChanged = std::function<void(const std::string&)>;
    using FOnTextCommitted = std::function<void(const std::string&)>;
    
    SEditableText& text(const std::string& t);
    
    // Pointer binding
    SEditableText& text(std::string* ptr) {
        m_text = ptr;
        return *this;
    }

    // Delegate binding
    SEditableText& text(std::function<std::string()> getter, std::function<void(const std::string&)> setter) {
        m_text = TObservable<std::string>(std::move(getter), std::move(setter));
        return *this;
    }

    SEditableText& placeholder(const std::string& p) {
        m_placeholder = p;
        return *this;
    }
    
    SEditableText& onTextChanged(FOnTextChanged handler) {
        m_onTextChanged = handler;
        return *this;
    }
    SEditableText& onChanged(FOnTextChanged handler) { return onTextChanged(handler); }
    
    SEditableText& onTextCommitted(FOnTextCommitted handler) {
        m_onTextCommitted = handler;
        return *this;
    }
    
    // Predicate to allow/deny char input
    using FInputFilter = std::function<bool(unsigned int)>;
    SEditableText& setInputFilter(FInputFilter filter) {
        m_inputFilter = filter;
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SEditableText& style(const FEditableTextStyle& s) {
        m_style = s;
        return *this;
    }
    const FEditableTextStyle& getStyle() const { return m_style; }
    
    // Primary fluent API
    SEditableText& font(std::shared_ptr<IFontRenderer> fr) {
        if (!fr) {
             FAssetTracker::Get().ReportInvalid(EAssetType::Font, "SEditableText::font(nullptr)");
        }
        m_fontRenderer = std::move(fr);
        return *this;
    }

    // Two-way binding to TProperty<std::string>
    SEditableText& bindText(TProperty<std::string>& property);
    
    std::string getText() const { return m_text.Get(); }
    
    // --- Selection ---
    void selectAll();
    void clearSelection();
    
    bool hasSelection() const {
        return m_selectionStart >= 0 && m_selectionEnd >= 0 && m_selectionStart != m_selectionEnd;
    }
    
    int getSelectionMin() const { return std::min(m_selectionStart, m_selectionEnd); }
    int getSelectionMax() const { return std::max(m_selectionStart, m_selectionEnd); }
    
    void deleteSelection();
    
    // --- Undo / Redo ---
    void pushUndoSnapshot(const std::string& oldText, int oldCursor, const std::string& newText, int newCursor);
    
    // --- Focus ---
    // isFocusable via base setFocusable()
    
    virtual void onFocusGained() override;
    virtual void onFocusLost(Ref<SWidget> newFocus = nullptr) override;

    //=========================================================================
    // Custom Animation Needs - Cursor blinking animation
    //=========================================================================
    // This widget needs tick when focused for cursor blink animation.
    //=========================================================================
    virtual bool needsTick() const override;

    virtual void onTick(float deltaTime) override;
    
    // --- Mouse & Selection ---
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseCaptureLost() override;

    // Calculate nearest character index from absolute X coordinate
    int getCharacterIndexAt(float absoluteX) const;
    
    // --- Keyboard ---
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    virtual FReply onCharInput(const Geometry& myGeometry, const FCharEvent& charEvent) override;
    
    // --- Layout ---
    virtual glm::vec2 computeDesiredSize() const override;
    virtual glm::vec2 computeContentSize() const override { return computeDesiredSize(); }

    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;

private:
    void notifyTextChanged();
    
    FEditableTextStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FOnTextChanged m_onTextChanged;
    FOnTextCommitted m_onTextCommitted;
    FInputFilter m_inputFilter;
    mutable TObservable<std::string> m_text; // Logic needs to invoke Get(), but it might look like a string externally
    std::string m_placeholder = "Enter text...";
    int m_cursorPos = 0;
    mutable float m_cursorBlinkTime = 0.0f;
    
    // Selection state
    int m_selectionStart = -1;
    int m_selectionEnd = -1;
    bool m_isSelecting = false;
    
    // Undo/Redo tracking state
    std::string m_undoSnapshotText;
    int m_undoSnapshotCursor = 0;
    void captureUndoSnapshot();
    
    // Data binding
    FPropertyHandle m_bindingHandle;
    std::weak_ptr<typename TProperty<std::string>::State> m_boundPropertyState;
};

} // namespace Engivix::UI





