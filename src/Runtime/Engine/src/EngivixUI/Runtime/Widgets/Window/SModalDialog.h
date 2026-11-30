#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "Platform/WindowUtils.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <functional>
#include <string>
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"

namespace Engivix::UI {

// FModalDialogStyle now in Core/Styles/WindowStyles.h

// Modal dialog that blocks interaction with background
class ENG_UI_CORE_API SModalDialog : public SCompoundWidget {
public:
    using FOnResult = std::function<void(bool accepted)>;
    
    SModalDialog& title(const std::string& t) {
        m_title = t;
        return *this;
    }
    
    SModalDialog& content(Ref<SWidget> c) {
        m_innerContent = c;
        SCompoundWidget::setContent(c);
        return *this;
    }
    
    // Alias for builder compatibility
    virtual SWidget& setContent(Ref<SWidget> c) override {
        return content(c);
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SModalDialog& style(const FModalDialogStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Standard API
    SModalDialog& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    SModalDialog& onResult(FOnResult handler) {
        m_onResult = handler;
        return *this;
    }
    
    SModalDialog& size(const glm::vec2& s) {
        m_size = s;
        invalidate(EInvalidateReason::Layout, false);
        return *this;
    }

    SModalDialog& minSize(const glm::vec2& s) {
        m_minSize = s;
        invalidate(EInvalidateReason::Layout, false);
        return *this;
    }

    SModalDialog& minWidth(float w) {
        m_minSize.x = w;
        invalidate(EInvalidateReason::Layout, false);
        return *this;
    }

    SModalDialog& minHeight(float h) {
        m_minSize.y = h;
        invalidate(EInvalidateReason::Layout, false);
        return *this;
    }
    
    SModalDialog& position(const glm::vec2& pos) {
        m_position = pos;
        m_useCustomPosition = true;
        return *this;
    }
    
    SModalDialog();
    
    void show();
    
    void close(bool accepted = false);
    
    void construct();
    
    const Geometry& getBoxGeometry() const { return m_boxGeometry; }
    
    virtual glm::vec2 computeDesiredSize() const override;
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    
    virtual void onPaint(const PaintContext& context) const override;
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual void onDrag(const glm::vec2& mousePos) override;
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;

    /**
     * @brief SModalDialog isolates its children from parent layout passes.
     * 
     * Modal dialogs have fixed dimensions. Child content size changes
     * don't affect the dialog's own size or ancestors.
     */
    virtual bool isLayoutIsolated() const override { return true; }
    
    virtual bool shouldYogaRecurseChildren() const override { return false; }

    virtual bool needsTick() const override;
    virtual void onTick(float deltaTime) override;

protected:
    std::string m_title;
    glm::vec2 m_size = {400, 250};
    glm::vec2 m_minSize = {200, 100};
    glm::vec2 m_screenSize{800, 600};
    Ref<SWidget> m_innerContent;
    FModalDialogStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FOnResult m_onResult;
    
    // Layout tracking
    Geometry m_boxGeometry;
    
    // Drag state
    glm::vec2 m_position{0, 0};
    bool m_useCustomPosition = false;
    bool m_isDragging = false;
    glm::vec2 m_dragStart{0, 0};
    glm::vec2 m_startPos{0, 0};

    // Animation state
    FSpring1D m_AnimationSpring;
    float m_animationProgress = 1.0f;
    bool m_isClosing = false;
    bool m_isPendingCloseResult = false;
    
    // static inline FModalDialogStyle s_defaultStyle;
};

} // namespace Engivix::UI






