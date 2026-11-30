#include "SContextMenu.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "SMenuItem.h"
#include "SMenuSeparator.h"
#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

// specialized inner class to handle callbacks independently of SContextMenu lifetime
class SInternalMenu : public SMenu {
public:
    void setDismissCallback(std::function<void()> cb) {
        m_onDismiss = std::move(cb);
    }

    virtual void onPopupDismissed() override {
        // Call parent to handle submenu closing and hiding
        SMenu::onPopupDismissed();
        
        // Call user callback
        if (m_onDismiss) {
            m_onDismiss();
        }
    }

private:
    std::function<void()> m_onDismiss;
};

void SContextMenu::construct() {
    // Initialize the internal SMenu
    auto menu = SNew(SInternalMenu).widget;
    
    // Propagate callback if already set
    if (m_onDismiss) menu->setDismissCallback(m_onDismiss);

    m_menu = menu;
    
    // Default style
    if (m_fontRenderer) m_menu->font(m_fontRenderer);
    
    // Set the content of this widget to the menu
    // SContextMenu acts as a proxy wrapper now
    setContent(m_menu);
}

SContextMenu& SContextMenu::items(const std::vector<FContextMenuItem>& itemList) {
    if (!m_menu) construct();
    
    // Clear existing by recreating (cleanest way to ensure state is reset)
    auto menu = SNew(SInternalMenu).widget; 
    if (m_onDismiss) menu->setDismissCallback(m_onDismiss);
    if (m_fontRenderer) menu->font(m_fontRenderer);
    
    m_menu = menu;
    setContent(m_menu);
    
    // Add new items
    for (const auto& item : itemList) {
        addRecursive(item, m_menu);
    }
    
    return *this;
}

SContextMenu& SContextMenu::clearItems() {
    if (!m_menu) construct();
    
    auto menu = SNew(SInternalMenu).widget;
    if (m_onDismiss) menu->setDismissCallback(m_onDismiss);
    if (m_fontRenderer) menu->font(m_fontRenderer);
    
    m_menu = menu;
    setContent(m_menu);
    return *this;
}

SContextMenu& SContextMenu::addItem(const FContextMenuItem& item) {
    if (!m_menu) construct();
    addRecursive(item, m_menu);
    return *this;
}

SContextMenu& SContextMenu::addItem(const std::string& label, std::function<void()> action, const std::string& shortcut) {
    if (!m_menu) construct();
    m_menu->addItem(label, action, "", shortcut);
    return *this;
}

SContextMenu& SContextMenu::addItemWithIcon(const std::string& label, std::function<void()> action,
                      const std::string& icon, const std::string& shortcut) {
    if (!m_menu) construct();
    m_menu->addItem(label, action, icon, shortcut);
    return *this;
}

SContextMenu& SContextMenu::addSeparator() {
    if (!m_menu) construct();
    m_menu->addSeparator();
    return *this;
}

SContextMenu& SContextMenu::style(const FContextMenuStyle& s) {
    m_styleCache = s;
    if (m_menu) {
        // Map ContextMenuStyle to MenuStyle where possible
        // Ideally, we should update SMenu to accept FContextMenuStyle or unify styles
        // For now, we apply basic mapping
        FMenuStyle ms;
        ms.Background = s.BackgroundColor;
        ms.BorderColor = s.BorderColor;
        ms.CornerRadius = s.CornerRadius;
        ms.MinWidth = s.MinWidth;
        m_menu->style(ms);
    }
    return *this;
}

SContextMenu& SContextMenu::font(std::shared_ptr<IFontRenderer> fr) {
    m_fontRenderer = std::move(fr);
    if (m_menu) m_menu->font(m_fontRenderer);
    return *this;
}

SContextMenu& SContextMenu::onDismiss(std::function<void()> cb) {
    m_onDismiss = std::move(cb);
    if (m_menu) {
        // Safe cast because we know we created an SInternalMenu
        static_pointer_cast<SInternalMenu>(m_menu)->setDismissCallback(m_onDismiss);
    }
    return *this;
}

void SContextMenu::show(const glm::vec2& screenPos, Ref<SWidget> anchor) {
    if (!m_menu) construct();
    
    // Ensure this widget is visible
    setVisibility(EVisibility::Visible);
    
    // Forward show call to SMenu
    // SMenu handles PopupManager registration internally
    m_menu->show(screenPos, anchor);
    
    ::Engivix::UI::UILogger::info("SContextMenu (Wrapper)::show called at ({}, {})", screenPos.x, screenPos.y);
}

void SContextMenu::hide() {
    if (m_menu) {
        m_menu->hide();
    }
    setVisibility(EVisibility::Collapsed);
    // Explicit hide call on SContextMenu also triggers callback if set
    if (m_onDismiss) m_onDismiss();
}

void SContextMenu::onPopupDismissed() {
    // This might be called if WE (SContextMenu) were registered
    if (m_menu) m_menu->onPopupDismissed();
    hide();
}

bool SContextMenu::isOpen() const {
    return m_menu ? m_menu->isOpen() : false;
}

void SContextMenu::onPaint(const PaintContext& context) const {
    // SCompoundWidget::onPaint will paint the content (m_menu)
    if (isVisible()) {
        SCompoundWidget::onPaint(context);
    }
}

void SContextMenu::addRecursive(const FContextMenuItem& item, Ref<SMenu> targetMenu) {
    if (!targetMenu) return;

    if (item.separator) {
        targetMenu->addSeparator();
        return;
    }
    
    // Create widget item
    auto widgetItem = SNew(SMenuItem)
        .label(item.label)
        .shortcut(item.shortcut)
        .icon(item.icon)
        .checked(item.checked)
        .enabled(item.enabled).widget;
        
    // Handle action
    if (item.action) {
        widgetItem->onClicked(item.action);
    }
    
    // Handle Submenu
    if (!item.submenu.empty()) {
        auto subMenu = SNew(SMenu).widget;
        if (m_fontRenderer) subMenu->font(m_fontRenderer);
        
        // Apply style to submenu too
        // subMenu->style(...); 
        
        for (const auto& subItem : item.submenu) {
            addRecursive(subItem, subMenu);
        }
        
        widgetItem->submenu(subMenu);
    }
    
    targetMenu->addItem(widgetItem);
}

} // namespace Engivix::UI
