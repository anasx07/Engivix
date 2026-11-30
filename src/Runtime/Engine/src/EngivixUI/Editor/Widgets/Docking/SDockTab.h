#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include <string>
#include <functional>
#include <memory>
#include <cassert>

#ifndef JSON_ASSERT
#define JSON_ASSERT(x) do {} while(0)
#endif

#include <nlohmann/json.hpp>
#include <optional>
#include <glm/glm.hpp>

namespace Engivix::UI {

    class SFloatingDockPanel;

    /**
     * @brief Represents a single tab in the docking system.
     * Renders as the tab header (button), but holds the content.
     */
    class ENG_UI_EDITOR_API SDockTab : public SLeafWidget {
    public:
        using FOnTabCallback = std::function<void(Ref<SDockTab>)>;
        using FOnTabContextMenuCallback = std::function<void(Ref<SDockTab>, const glm::vec2&)>;

        SDockTab();

        // --- Configuration ---
        SDockTab& tabId(const std::string& id);
        SDockTab& title(const std::string& t);
        SDockTab& icon(const std::string& i);
        SDockTab& content(Ref<SWidget> c);
        
        SDockTab& onClose(FOnTabCallback cb);
        SDockTab& onClosed(FOnTabCallback cb);
        void notifyClosed();
        bool isClosed() const { return m_isClosed; }
        SDockTab& onActivate(FOnTabCallback cb);
        SDockTab& onContextMenu(FOnTabContextMenuCallback cb);
        SDockTab& pinned(bool pinned);
        SDockTab& majorTab(bool isMajor);
        SDockTab& tabHeight(float h);
        bool isMajorTab() const { return m_isMajorTab; }
        float getTabHeight() const { return m_tabHeight; }

        void construct();

        // --- State ---
        void setActive(bool active);
        bool isActive() const { return m_isActive; }

        SDockTab& isDirty(bool dirty);
        bool isDirty() const { return m_isDirty; }
        void setDirty(bool dirty);

        std::string getTabId() const { return m_tabId; }
        std::string getTitle() const { return m_title; }
        std::string getIconName() const { return m_iconName; }
        Ref<SWidget> getContent() const { return m_contentWidget; }
        bool isPinned() const { return m_isPinned; }

        // --- Input Overrides (for Dragging) ---
        virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
        virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
        virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
        virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
        virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
        virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override;

        // Custom measurement
        virtual glm::vec2 computeContentSize() const override;
        virtual void onPaint(const PaintContext& context) const override;
        virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
        virtual bool needsTick() const override;
        virtual void onTick(float deltaTime) override;

        // --- Animation Support ---
        void prepareForMove();

        // Custom style for active/inactive state
        void updateStyle();
        
        // --- Tear-off Functionality ---
        Ref<SFloatingDockPanel> tearOff(); // Tear off this tab into a floating panel

        // --- Persistence ---
        nlohmann::json saveState() const;
        void loadState(const nlohmann::json& j);

    private:
        std::string m_tabId;
        std::string m_title = "Tab";
        std::string m_iconName = "folder";
        
        bool m_isActive = false;
        bool m_isPinned = false;
        bool m_isDirty = false;
        bool m_isMajorTab = false;
        float m_tabHeight = 0.0f;

        // The content this tab represents
        Ref<SWidget> m_contentWidget;

        // Interaction
        bool m_isHovered = false;
        bool m_isCloseHovered = false;
        bool m_isPressed = false;
        float m_hoverAlpha = 0.0f;
        float m_closeHoverAlpha = 0.0f;

        FOnTabCallback m_onClose;
        FOnTabCallback m_onClosed;
        bool m_isClosed = false;
        FOnTabCallback m_onActivate;
        FOnTabContextMenuCallback m_onContextMenu;
        
        // Helpers
        glm::vec4 getCloseButtonRect() const;

        // Animation State (FLIP technique)
        std::optional<glm::vec2> m_preAnimPos;
        glm::vec2 m_animOffset = { 0.0f, 0.0f };
    };

}




