#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "Managers/PopupManager.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include <functional>
#include <vector>
#include <string>
#include <memory>

namespace Engivix::UI {

// ============================================================================
// Context Menu Item
// ============================================================================
// Kept for backward compatibility, but internal logic will convert these to SMenuItem widgets
struct FContextMenuItem {
    std::string label;
    std::string shortcut;           // e.g., "Ctrl+C"
    std::string icon;               // Icon character (optional)
    std::function<void()> action;
    bool enabled = true;
    bool checked = false;           // For checkable items
    bool separator = false;         // Is this a separator line?
    std::vector<FContextMenuItem> submenu;  // Nested submenu items
    
    // Convenience constructors
    static FContextMenuItem Item(const std::string& label, std::function<void()> action, 
                                  const std::string& shortcut = "") {
        FContextMenuItem item;
        item.label = label;
        item.action = action;
        item.shortcut = shortcut;
        return item;
    }
    
    static FContextMenuItem Separator() {
        FContextMenuItem item;
        item.separator = true;
        return item;
    }
    
    static FContextMenuItem Submenu(const std::string& label, std::vector<FContextMenuItem> items) {
        FContextMenuItem item;
        item.label = label;
        item.submenu = std::move(items);
        return item;
    }
};

// ============================================================================
// SContextMenu - Popup context menu widget
// ============================================================================
// Refactored to wrapper around SMenu for consistent styling and behavior
class ENG_UI_CORE_API SContextMenu : public SCompoundWidget {
public:
    SContextMenu() = default;
    
    void construct();

    // Batch add items
    SContextMenu& items(const std::vector<FContextMenuItem>& itemList);

    SContextMenu& clearItems();
    
    SContextMenu& addItem(const FContextMenuItem& item);
    
    SContextMenu& addItem(const std::string& label, std::function<void()> action,
                          const std::string& shortcut = "");

    SContextMenu& addItemWithIcon(const std::string& label, std::function<void()> action,
                          const std::string& icon, const std::string& shortcut);
    
    SContextMenu& addSeparator();
    
    // Style setter 
    SContextMenu& style(const FContextMenuStyle& s);
    
    SContextMenu& font(std::shared_ptr<IFontRenderer> fr);
    
    // Callbacks
    SContextMenu& onDismiss(std::function<void()> cb);
    
    // Show/hide
    void show(const glm::vec2& screenPos, Ref<SWidget> anchor = nullptr);
    
    void hide();
    
    virtual void onPopupDismissed() override;
    
    bool isOpen() const;
    
    virtual void onPaint(const PaintContext& context) const override;

    // Access to internal menu if needed for advanced customization
    Ref<SMenu> getInternalMenu() const { return m_menu; }

private:
    Ref<SMenu> m_menu;
    std::function<void()> m_onDismiss;
    std::shared_ptr<IFontRenderer> m_fontRenderer;
    FContextMenuStyle m_styleCache; // Kept to attempt mapping if user sets it
    
    // Helper to recursively add items from struct
    void addRecursive(const FContextMenuItem& item, Ref<SMenu> targetMenu);
};

} // namespace Engivix::UI





