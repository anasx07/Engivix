
#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "Platform/WindowUtils.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <functional>
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"



namespace Engivix::UI {

// FFloatingPanelStyle now in Core/Styles/WindowStyles.h

// A floating panel that can be dragged around
class ENG_UI_CORE_API SFloatingPanel : public SCompoundWidget {
public:
    using FOnClose = std::function<void()>;
    
    SFloatingPanel& title(const std::string& t) {
        m_title = t;
        return *this;
    }
    
    SFloatingPanel& content(Ref<SWidget> c) {
        m_innerContent = c;
        SCompoundWidget::setContent(c);
        return *this;
    }
    
    // Alias for builder compatibility
    SFloatingPanel& setContent(Ref<SWidget> c) {
        return content(c);
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SFloatingPanel& style(const FFloatingPanelStyle& s) {
        m_style = s;
        return *this;
    }
    
    // Standard API
    SFloatingPanel& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    SFloatingPanel& position(const glm::vec2& pos) {
        m_position = pos;
        return *this;
    }
    
    glm::vec2 getPosition() const { return m_position; }
    
    SFloatingPanel& size(const glm::vec2& s) {
        m_size = s;
        return *this;
    }

    SFloatingPanel& minSize(const glm::vec2& s) {
        m_minSize = s;
        return *this;
    }

    SFloatingPanel& minWidth(float w) {
        m_minSize.x = w;
        return *this;
    }

    SFloatingPanel& minHeight(float h) {
        m_minSize.y = h;
        return *this;
    }
    
    glm::vec2 getSize() const { return m_size; }
    
    SFloatingPanel& onClose(FOnClose handler) {
        m_onClose = handler;
        return *this;
    }
    
    SFloatingPanel();
    
    void show();
    void hide();
    
    void construct();
    
    virtual glm::vec2 computeDesiredSize() const override;
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    
    virtual void onPaint(const PaintContext& context) const override;
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual void onMouseCaptureLost() override;
    virtual ECursorType onCursorQuery() const override;
    virtual void onDrag(const glm::vec2& mousePos) override;

    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;

    /**
     * @brief SFloatingPanel isolates its children from parent layout passes.
     * 
     * Floating panels have fixed dimensions. Child content size changes
     * don't affect the panel's own size or ancestors.
     */
    virtual bool isLayoutIsolated() const override { return true; }

private:
    std::string m_title;
    glm::vec2 m_position{100, 100};
    glm::vec2 m_size{250, 200};
    glm::vec2 m_minSize{100, 50}; // Default min size
    Ref<SWidget> m_innerContent;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FFloatingPanelStyle m_style;
    FOnClose m_onClose;
    
    bool m_isDragging = false;
    bool m_isResizing = false;
    
    glm::vec2 m_dragStart{0, 0};
    glm::vec2 m_startPos{0, 0};
    glm::vec2 m_startSize{0, 0};
    
    // Hit-test helpers (ensure live position usage)
    bool isPointInHeader(const glm::vec2& p) const;
    bool isPointInCloseButton(const glm::vec2& p) const;
    bool isPointInResizeGrip(const glm::vec2& p) const;
    
    // static inline FFloatingPanelStyle s_defaultStyle;
};

} // namespace Engivix::UI





