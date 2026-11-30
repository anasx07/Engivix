#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "Core/Interfaces/IWindowHost.h"
#include <functional>
#include <string>
#include <memory>
#include "STitleBar.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "Platform/WindowUtils.h"
#include "Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Core/Base/FHittestGrid.h"

namespace Engivix::UI {

// Movable, resizable window
class ENG_UI_CORE_API SWindow : public SCompoundWidget {
public:
    
    SWindow& title(const std::string& t) {
        if (m_titleBar) m_titleBar->title(t);
        return *this;
    }
    
    SWindow& position(const glm::vec2& pos) {
        m_position = pos;
        return *this;
    }
    
    glm::vec2 getPosition() const { return m_position; }
    
    SWindow& size(const glm::vec2& s) {
        m_size = s;
        return *this;
    }

    SWindow& minSize(const glm::vec2& s) {
        m_minSize = s;
        return *this;
    }

    SWindow& minWidth(float w) {
        m_minSize.x = w;
        return *this;
    }

    SWindow& minHeight(float h) {
        m_minSize.y = h;
        return *this;
    }
    
    SWindow& content(Ref<SWidget> content) {
        m_innerContent = content;
        if (m_contentArea) m_contentArea->setContent(content);
        return *this;
    }

    Ref<SWidget> getContent() const { return m_innerContent; }
    
    // Alias for builder compatibility
    virtual SWidget& setContent(Ref<SWidget> c) override {
        return content(c);
    }
    
    // Standard API
    SWindow& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        if (m_titleBar) m_titleBar->font(m_fontRenderer);
        return *this;
    }

    void setHost(IWindowHost* host) {
        m_windowHost = host;
    }

    SWindow& setOnDragEnd(std::function<void()> handler) {
        m_onDragEndHandler = handler;
        return *this;
    }

    SWindow& setOnDrag(std::function<void(const glm::vec2&)> handler) {
        m_onDragHandler = handler;
        return *this;
    }

    using FCanCloseCallback = std::function<bool()>;
    SWindow& onCloseRequested(FCanCloseCallback callback) {
        m_onCloseRequested = callback;
        return *this;
    }
    
    void startDragging(const glm::vec2& mousePos) {
        m_isMoving = true;
        m_dragStartPos = mousePos;
        m_startPos = m_position;
        if (m_titleBar) {
            m_titleBar->startDragging(mousePos);
        }
    }
    
    Ref<STitleBar> getTitleBar() const { return m_titleBar; }
    
    SWindow();
    
    void close();

    void requestClose();

    virtual bool isFocusable() const override { return true; }

    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual void onMouseCaptureLost() override;
    virtual ECursorType onCursorQuery() const override;
    virtual void onDrag(const glm::vec2& mousePos) override;
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;
    
    virtual glm::vec2 computeDesiredSize() const override { return m_size; }

    /**
     * @brief SWindow isolates its children from parent layout passes.
     * 
     * Windows have fixed dimensions set by the user. Child content size changes
     * don't affect the window's own size or its ancestors in the window hierarchy.
     * This prevents full-tree DFS traversal when content inside the window changes.
     */
    virtual bool isLayoutIsolated() const override { return true; }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    
    // Hit-test helpers
    bool isPointInResizeGrip(const glm::vec2& p) const;
    
    // UE 5.8 Slate Hittest Grid Accessor
    FHittestGrid& GetHittestGrid() { return m_hittestGrid; }
    const FHittestGrid& GetHittestGrid() const { return m_hittestGrid; }
    
    virtual void onPaint(const PaintContext& context) const override;

private:
    glm::vec2 m_position;
    glm::vec2 m_size;
    glm::vec2 m_minSize{100, 50}; // Default min size
    std::string m_title;
    Ref<STitleBar> m_titleBar;
    Ref<SBorder> m_contentArea;
    Ref<SWidget> m_innerContent;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    IWindowHost* m_windowHost = nullptr;
    FWindowStyle m_style;
    std::function<void()> m_onDragEndHandler;
    std::function<void(const glm::vec2&)> m_onDragHandler;
    FCanCloseCallback m_onCloseRequested = nullptr;
    mutable FHittestGrid m_hittestGrid;
    
    // Interaction
    bool m_isMoving = false;
    bool m_isResizing = false;
    glm::vec2 m_dragStartPos{0, 0};
    glm::vec2 m_startPos{0, 0};
    glm::vec2 m_startSize{0, 0};
    
    // Window State
    bool m_isMaximized = false;
    bool m_isMinimized = false;
    glm::vec2 m_restoredPos{0, 0};
    glm::vec2 m_restoredSize{0, 0};
    
    void toggleMaximize() {
        m_isMaximized = !m_isMaximized;
        if (m_isMaximized) {
            // Save state
            m_restoredPos = m_position;
            m_restoredSize = m_size;
            
            // Get actual host size if available
            glm::vec2 targetSize = {1280.0f, 800.0f}; // Fallback
            if (m_windowHost) {
                targetSize = m_windowHost->getHostWindowSize();
            }
            
            m_position = {0, 0}; 
            m_size = targetSize;
        } else {
            // Restore
            m_position = m_restoredPos;
            m_size = m_restoredSize;
        }
        
        if (m_titleBar) m_titleBar->setMaximized(m_isMaximized);
        invalidateCache();
    }
    
    void toggleMinimize() {
       m_isMinimized = !m_isMinimized;
       if (m_isMinimized) {
           // Collapse content
           if (m_contentArea) m_contentArea->setVisibility(EVisibility::Collapsed);
           // Resize window to just titlebar height
           m_restoredSize = m_size; // reusing stored size for minimize too? 
           // Need separate storage if we want to support Max -> Min -> Max
           // For simple usage, just shrink height.
           m_size.y = 30.0f; // Approx title bar height
       } else {
           if (m_contentArea) m_contentArea->setVisibility(EVisibility::Visible);
           
           if (m_isMaximized) {
               // If maximized, we should stay maximized size-wise? 
               // Or restore to maximized size.
               if (m_windowHost) m_size = m_windowHost->getHostWindowSize();
               else m_size = {1280, 800}; 
           } else {
               m_size = m_restoredSize; 
               if (m_size.y < 50) m_size.y = 200; 
           }
       }
       invalidateCache();
    }

};

} // namespace Engivix::UI






