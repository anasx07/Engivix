#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <string>
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Core/Styles/WindowStyles.h"
#include "Platform/WindowUtils.h"

namespace Engivix::UI {

class STitleBar : public SCompoundWidget {
public:
    using FOnClose = std::function<void()>;
    
    STitleBar& title(const std::string& t) {
        m_title = t;
        return *this;
    }
    
    STitleBar& onClose(FOnClose handler) {
        m_onClose = handler;
        return *this;
    }
    
    STitleBar& setOnDrag(std::function<void(const glm::vec2&)> handler) {
        m_onDragHandler = handler;
        return *this;
    }
    // Note: onDrag(handler) alias removed to avoid conflict with virtual onDrag(vec2)

    STitleBar& onMinimize(std::function<void()> handler) {
        m_onMinimize = handler;
        return *this;
    }
    
    STitleBar& onMaximize(std::function<void()> handler) {
        m_onMaximize = handler;
        return *this;
    }
    
    STitleBar& setMaximized(bool maximized) {
        m_isMaximized = maximized;
        return *this;
    }
    
    STitleBar& setOnDragEnd(std::function<void()> handler) {
        m_onDragEndHandler = handler;
        return *this;
    }
    
    STitleBar& setOnDragStart(std::function<void(const glm::vec2&)> handler) {
        m_onDragStartHandler = handler;
        return *this;
    }
    
    void startDragging(const glm::vec2& mousePos) {
        m_isDragging = true;
        if (m_onDragStartHandler) {
            m_onDragStartHandler(mousePos);
        }
    }
    
    // Standard API
    STitleBar& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    void construct() {
        setFocusable(true);
        // No children needed - custom paint
    }

    virtual bool isFocusable() const override { return true; }

    virtual glm::vec2 computeDesiredSize() const override {
        return {m_style.DefaultWidth, m_style.Height};
    }
    
    virtual void onPaint(const PaintContext& context) const override {
        if (!m_geometry.isRenderValid()) return;

        const auto& geo = m_geometry;

        glm::vec4 rect = {
            geo.absolutePosition().x,
            geo.absolutePosition().y,
            geo.size().x,
            geo.size().y
        };

        // Background
        context.renderer.drawRect(rect, m_style.Background);

        // Title text - use TextUtils to handle font fallback
        if (!m_title.empty()) {
            float x = context.parentGeometry.absolutePosition().x + m_style.TextOffsetX;
            float y = context.parentGeometry.absolutePosition().y + m_style.TextOffsetY; // Baseline
            // Use TextUtils::drawText which handles font fallback internally
            TextUtils::drawText(context.renderer, m_fontRenderer, m_title, x, y, m_style.TextColor);
        }

        float btnSize = geo.size().y;
        float currentX = rect.x + rect.z - btnSize;

        // 1. Close Button (Rightmost)
        glm::vec4 closeRect = {
            currentX, rect.y,
            btnSize, rect.w
        };
        // Draw Red Background for Close
        context.renderer.drawRect(closeRect, m_style.CloseButtonColor);
        context.renderer.drawIcon(closeRect, "close", m_style.CloseButtonTextColor);
        
        currentX -= btnSize;
        
        // 2. Maximize/Restore Button
        glm::vec4 maxRect = {
            currentX, rect.y,
            btnSize, rect.w
        };
        std::string maxIcon = m_isMaximized ? "restore" : "maximize";
        // Maybe hover background? For now just icon.
        context.renderer.drawIcon(maxRect, maxIcon, m_style.TextColor); // Reuse text color
        
        currentX -= btnSize;

        // 3. Minimize Button
        glm::vec4 minRect = {
            currentX, rect.y,
            btnSize, rect.w
        };
        context.renderer.drawIcon(minRect, "minimize", m_style.TextColor);
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            const auto& geo = m_geometry;
            geo.assertRenderValid();

            float btnSize = geo.size().y;
            float absX = geo.absolutePosition().x;
            float absW = geo.size().x;
            
            // Close Button [W-btn, W]
            if (mouseEvent.position.x > absX + absW - btnSize) {
                if (m_onClose) m_onClose();
                return FReply::Handled();
            }
            // Maximize Button [W-2*btn, W-btn]
            else if (mouseEvent.position.x > absX + absW - 2 * btnSize) {
                if (m_onMaximize) m_onMaximize();
                return FReply::Handled();
            }
            // Minimize Button [W-3*btn, W-2*btn]
            else if (mouseEvent.position.x > absX + absW - 3 * btnSize) {
                if (m_onMinimize) m_onMinimize();
                return FReply::Handled();
            }

             // Drag
             m_isDragging = true;
             if (m_onDragStartHandler) {
                 m_onDragStartHandler(mouseEvent.position);
             }
             return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
             if (m_isDragging && m_onDragEndHandler) {
                 m_onDragEndHandler();
             }
            m_isDragging = false;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }
    
    virtual FReply onMouseButtonDoubleClick(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            if (m_onMaximize) {
                m_onMaximize();
                return FReply::Handled();
            }
        }
        return FReply::Unhandled();
    }

    virtual void onDrag(const glm::vec2& mousePos) override {
        if (m_isDragging && m_onDragHandler) {
            m_onDragHandler(mousePos);
        }
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        // Use containsPoint which is robust against invalid geometry
        if (containsPoint(point)) {
             return AsShared();
        }
        return nullptr;
    }

private:
    std::string m_title;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FTitleBarStyle m_style;
    FOnClose m_onClose;
    std::function<void()> m_onMinimize;
    std::function<void()> m_onMaximize;
    std::function<void(const glm::vec2&)> m_onDragHandler;
    std::function<void(const glm::vec2&)> m_onDragStartHandler;
    std::function<void()> m_onDragEndHandler;
    bool m_isDragging = false;
    bool m_isMaximized = false;
};

} // namespace Engivix::UI





