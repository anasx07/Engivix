#pragma once

#include "Engivix/Core.h"

#include "Engivix/Core/Ref.h"
#include <vector>
#include <memory>
#include <algorithm>
#include <unordered_map>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"

namespace Engivix::UI {

// Forward declarations
class SWidget;
struct PaintContext;
struct Geometry;

/**
 * Hash functor for weak_ptr to enable use in unordered_map
 */
struct WeakPtrHash {
    size_t operator()(const WeakRef<SWidget>& wp) const noexcept {
        auto sp = wp.lock();
        return sp ? std::hash<SWidget*>{}(sp.get()) : 0;
    }
};

/**
 * Equality functor for weak_ptr to enable use in unordered_map
 */
struct WeakPtrEqual {
    bool operator()(const WeakRef<SWidget>& a, const WeakRef<SWidget>& b) const noexcept {
        auto sa = a.lock();
        auto sb = b.lock();
        if (!sa || !sb) return false;
        return sa.get() == sb.get();
    }
};

/**
 * Orientation for popup relative to its anchor
 */
enum class EPopupOrientation {
    Below,
    Above,
    Right,
    Left,
    Center
};

/**
 * Configuration for a single managed popup
 */
class PopupSlot {
public:
    PopupSlot(Ref<SWidget> widget) : m_widget(widget) {}

    PopupSlot& anchorWidget(Ref<SWidget> anchor) { m_anchorWidget = anchor; return *this; }
    PopupSlot& anchorPoint(const glm::vec2& p) { m_anchorPoint = p; return *this; }
    PopupSlot& offset(const glm::vec2& o) { m_offset = o; return *this; }
    PopupSlot& orientation(EPopupOrientation orient) { m_orientation = orient; return *this; }
    PopupSlot& autoFlip(bool flip) { m_bAutoFlip = flip; return *this; }
    PopupSlot& matchAnchorWidth(bool match) { m_bMatchAnchorWidth = match; return *this; }
    PopupSlot& modal(bool bModal) { m_bIsModal = bModal; return *this; }
    PopupSlot& layer(RenderLayer l) { m_layer = l; return *this; }
    PopupSlot& windowContext(void* context) { m_windowContext = context; return *this; }

    Ref<SWidget> getWidget() const { return m_widget; }
    Ref<SWidget> getAnchorWidget() const { return m_anchorWidget; }
    glm::vec2 getAnchorPoint() const { return m_anchorPoint; }
    glm::vec2 getOffset() const { return m_offset; }
    EPopupOrientation getOrientation() const { return m_orientation; }
    bool shouldAutoFlip() const { return m_bAutoFlip; }
    bool shouldMatchAnchorWidth() const { return m_bMatchAnchorWidth; }
    bool isModal() const { return m_bIsModal; }
    RenderLayer getLayer() const { return m_layer; }
    void* getWindowContext() const { return m_windowContext; }

private:
    Ref<SWidget> m_widget;
    Ref<SWidget> m_anchorWidget;
    glm::vec2 m_anchorPoint{0, 0};
    glm::vec2 m_offset{0, 0};
    EPopupOrientation m_orientation = EPopupOrientation::Below;
    bool m_bAutoFlip = true;
    bool m_bMatchAnchorWidth = false;
    bool m_bIsModal = false;
    RenderLayer m_layer = RenderLayer::Popup;
    void* m_windowContext = nullptr;
};

/**
 * PopupManager - Singleton for managing popup widget lifecycle
 * 
 * Popups (dropdowns, tooltips, context menus) need to:
 * 1. Receive layout updates (since they are detached from main tree)
 * 2. Render on top of all other widgets
 * 3. Handle hit-testing before normal widgets
 */
class ENG_UI_CORE_API PopupManager {
public:
    // Get singleton instance
    static PopupManager& get();
    
    //-------------------------------------------------------------------------
    // Slot-Based API
    //-------------------------------------------------------------------------
    
    /// Add a popup widget to be managed. Returns a reference to the slot for configuration.
    PopupSlot& addPopup(Ref<SWidget> popup);
    
    /// Remove a popup widget
    void removePopup(Ref<SWidget> popup);
    
    /// Check if a widget is currently registered as a popup
    bool hasPopup(Ref<SWidget> popup) const;

    /// Check if an anchor widget currently has an open/active popup
    bool hasPopupForAnchor(Ref<SWidget> anchor) const;

    /// Dismiss any popup anchored to the specified widget
    bool dismissPopupForAnchor(Ref<SWidget> anchor);
    
    /// Get current popup count
    size_t popupCount() const { return m_slots.size(); }
    
    /// Clear all popups
    void clearPopups() { m_slots.clear(); m_widgetToIndex.clear(); }
    
    /// Dismiss all open popups (e.g. on outside click)
    void dismissOpenPopups(Ref<SWidget> clickedWidget = nullptr);
    
    /// Get the top-most modal popup if any
    Ref<SWidget> getTopModalPopup() const;
    
    /// Check if any modal popup is active
    bool hasModalPopup() const { return getTopModalPopup() != nullptr; }
    
    //-------------------------------------------------------------------------
    // Layout, Rendering, Hit Testing (implemented in .cpp)
    //-------------------------------------------------------------------------
    
    void layout(const glm::vec2& screenSize, void* windowFilter = nullptr);
    void tick(float deltaTime);
    void drawAll(const PaintContext& context, void* windowFilter = nullptr) const;
    Ref<SWidget> hitTest(const glm::vec2& point, void* windowFilter = nullptr) const;
    
private:
    PopupManager() = default;
    ~PopupManager() = default;

    PopupManager(const PopupManager&) = delete;
    PopupManager& operator=(const PopupManager&) = delete;
    PopupManager(PopupManager&&) = delete;
    PopupManager& operator=(PopupManager&&) = delete;

    // Vector for iteration (layout, draw, hit test)
    std::vector<PopupSlot> m_slots;

    // Map for O(1) lookup by widget pointer (add, remove, has)
    // Uses weak_ptr to avoid dangling pointers if widget is destroyed externally
    std::unordered_map<WeakRef<SWidget>, size_t, WeakPtrHash, WeakPtrEqual> m_widgetToIndex;

    // Cleanup expired weak_ptr entries (call periodically or before lookups)
    void cleanupExpiredEntries();
};

} // namespace Engivix::UI



