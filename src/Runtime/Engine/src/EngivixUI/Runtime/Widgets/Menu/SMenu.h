#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "SMenuItem.h"
#include "SMenuSeparator.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Context/WidgetContext.h"
#include <vector>
#include "Animation/Animation.h"

namespace Engivix::UI {

// FMenuStyle now in Core/Styles/MenuStyles.h

// A dropdown menu containing menu items
class ENG_UI_CORE_API SMenu : public SCompoundWidget {
public:
    SMenu() {
        setVisibility(EVisibility::Collapsed);
    }

    SMenu& title(const std::string& t) {
        m_title = t;
        return *this;
    }

    SMenu& font(std::shared_ptr<IFontRenderer> fr) {
        provideContext(FontContext{ std::move(fr) });
        return *this;
    }
    
    // Style setter - unified fluent API (no more pointer overload)
    SMenu& style(const FMenuStyle& s) {
        m_styleCache = s;
        m_style = &m_styleCache;
        return *this;
    }

    SMenu& maxHeight(float h) {
        m_maxHeight = h;
        return *this;
    }

    SMenu& matchAnchorWidth(bool match) {
        m_matchAnchorWidth = match;
        return *this;
    }

    SMenu& onDismissed(std::function<void()> cb) {
        m_onDismissed = std::move(cb);
        return *this;
    }
    
    SMenu& addItem(Ref<SMenuItem> item) {
        if (item) {
            item->setOwnerMenu(AsShared<SMenu>());
            if (!item->hasIcon() && !item->isCheckable()) {
                for (auto& child : m_children) {
                    if (auto sib = dynamic_pointer_cast<SMenuItem>(child)) {
                        if (sib->hasIcon() || sib->isCheckable()) {
                            item->setReserveIconGutter(true);
                            break;
                        }
                    }
                }
            } else {
                for (auto& child : m_children) {
                    if (auto sib = dynamic_pointer_cast<SMenuItem>(child)) {
                        sib->setReserveIconGutter(true);
                    }
                }
            }
        }
        m_children.push_back(static_pointer_cast<SWidget>(item));
        if (m_layout) {
            *m_layout << item;
            invalidateCache();
        }
        return *this;
    }

    SMenu& addItem(const std::string& label, SMenuItem::FOnClicked onClicked, const std::string& icon = "", const std::string& shortcut = "") {
        auto item = CreateRef<SMenuItem>();
        item->label(label).onClicked(onClicked);
        if (!icon.empty()) item->icon(icon);
        if (!shortcut.empty()) item->shortcut(shortcut);
        return addItem(item);
    }
    
    SMenu& addSeparator() {
        auto sep = CreateRef<SMenuSeparator>();
        m_children.push_back(sep);
        if (m_layout) {
            *m_layout << sep;
            invalidateCache();
        }
        return *this;
    }

    SMenu& addSection(const std::string& title) {
        auto sep = CreateRef<SMenuSeparator>();
        sep->label(title);
        m_children.push_back(sep);
        if (m_layout) {
            *m_layout << sep;
            invalidateCache();
        }
        return *this;
    }
    
    void construct() {
        if (m_layout) return;
        setFocusable(true);
        m_layout = CreateRef<::Engivix::UI::SVerticalBox>();
        m_layout->spacing(0);
        
        bool anyHasIcon = false;
        for (auto& child : m_children) {
            if (auto item = dynamic_pointer_cast<SMenuItem>(child)) {
                if (item->hasIcon() || item->isCheckable()) {
                    anyHasIcon = true;
                    break;
                }
            }
        }
        if (anyHasIcon) {
            for (auto& child : m_children) {
                if (auto item = dynamic_pointer_cast<SMenuItem>(child)) {
                    item->setReserveIconGutter(true);
                }
            }
        }

        // Ensure all items are in layout (in case addItem was called before construct)
        for (auto& child : m_children) {
            *m_layout << child;
            if (auto item = dynamic_pointer_cast<SMenuItem>(child)) {
                item->setOwnerMenu(AsShared<SMenu>());
            }
        }
        
        m_scrollBox = CreateRef<SScrollBox>();
        m_scrollBox->showScrollbar(true);
        m_scrollBox->setContent(m_layout);
        setContent(m_scrollBox);
    }
    
    void show(const glm::vec2& position, Ref<SWidget> anchor = nullptr) {
        if (anchor) {
            show(anchor, EPopupOrientation::Below);
            return;
        }
        if (!m_layout) construct();
        setVisibility(EVisibility::Visible);
        
        m_anchorPoint = position;
        m_openAnim.setCurrent(1.0f);
        m_openAnim.setTarget(1.0f);
        m_isOpening = false;

        // Register with PopupManager (it will drive position/clamping/layout)
        if (auto self = AsShared()) {
            PopupManager::get().addPopup(self)
                .anchorPoint(position)
                .orientation(EPopupOrientation::Below)
                .matchAnchorWidth(m_matchAnchorWidth)
                .autoFlip(true);
        }
    }

    void show(Ref<SWidget> anchor, EPopupOrientation orient = EPopupOrientation::Below) {
        if (anchor) {
            if (PopupManager::get().hasPopupForAnchor(anchor)) {
                PopupManager::get().dismissPopupForAnchor(anchor);
                return;
            }
        } else if (isOpen()) {
            hide();
            return;
        }
        if (!m_layout) construct();
        setVisibility(EVisibility::Visible);
        
        if (anchor) m_anchorPoint = anchor->getGeometry().absolutePosition();
        m_openAnim.setCurrent(1.0f);
        m_openAnim.setTarget(1.0f);
        m_isOpening = false;

        glm::vec2 popupOffset = (orient == EPopupOrientation::Below) ? glm::vec2(0.0f, 3.0f)
                              : (orient == EPopupOrientation::Above) ? glm::vec2(0.0f, -3.0f)
                              : (orient == EPopupOrientation::Right) ? glm::vec2(-4.0f, -2.0f)
                              : glm::vec2(0.0f);

        if (auto self = AsShared()) {
            PopupManager::get().addPopup(self)
                .anchorWidget(anchor)
                .offset(popupOffset)
                .orientation(orient)
                .matchAnchorWidth(m_matchAnchorWidth)
                .autoFlip(true);
        }
    }
    
    void hide() {
        if (m_activeSubmenuItem) {
            if (auto sub = m_activeSubmenuItem->getSubmenu()) {
                sub->hide();
            }
            m_activeSubmenuItem = nullptr;
        }
        m_suppressedHoverItem = nullptr;
        setVisibility(EVisibility::Collapsed);
        // Unregister from PopupManager
        if (auto self = AsShared()) {
            PopupManager::get().removePopup(self);
        }
    }
    
    bool isOpen() const {
        if (!isVisible()) return false;
        if (auto self = const_cast<SMenu*>(this)->AsShared()) {
            return PopupManager::get().hasPopup(self);
        }
        return false;
    }
    const std::string& getTitle() const { return m_title; }
    
    virtual void onPopupDismissed() override {
        // UILogger::info("SMenu::onPopupDismissed - Popup Manager dismissed menu '{}'", m_title);
        if (m_activeSubmenuItem) {
            if (auto sub = m_activeSubmenuItem->getSubmenu()) {
                sub->hide();
            }
        }
        m_suppressedHoverItem = nullptr;
        if (m_onDismissed) m_onDismissed();
        hide();
    }

    void toggleSubmenu(Ref<SMenuItem> item);
    void openSubmenu(Ref<SMenuItem> item);
    void closeSubmenu(Ref<SMenuItem> item);
    Ref<SMenuItem> getActiveSubmenuItem() const { return m_activeSubmenuItem; }
    
    // virtual void onFocusLost() override { ... } - REMOVED
    
    virtual glm::vec2 computeDesiredSize() const override {
        glm::vec2 contentSize = {0.0f, 0.0f};
        for (const auto& child : m_children) {
            if (child && child->isVisible()) {
                glm::vec2 childSize = child->getDesiredSize();
                contentSize.x = std::max(contentSize.x, childSize.x);
                contentSize.y += childSize.y;
            }
        }
        const FMenuStyle* s = m_style ? m_style : &s_defaultStyle;
        float finalWidth = std::max(contentSize.x, s->MinWidth);
        float finalHeight = contentSize.y + 8.0f; // Add visual padding
        if (m_maxHeight > 0.0f && finalHeight > m_maxHeight) {
            finalHeight = m_maxHeight;
        }
        return {finalWidth, std::max(finalHeight, 10.0f)};
    }
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        if (m_content) {
            Geometry contentGeo = allottedGeometry;
            contentGeo.render.absolutePosition.y += 4.0f;
            contentGeo.render.size.y = std::max(0.0f, contentGeo.render.size.y - 8.0f);
            m_content->arrangeChildren(contentGeo);
        }
    }
    
    virtual void onPaint(const PaintContext& context) const override;
    void drawMenuContent(const PaintContext& context) const;

    virtual bool needsTick() const override { return true; }
    virtual void onTick(float deltaTime) override;
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        if (!isVisible()) return nullptr;

        // Check if point is inside our geometry (including shadow/border)
        if (containsPoint(point)) {
            // Check active submenu first (highest priority)
            if (m_activeSubmenuItem && m_activeSubmenuItem->getSubmenu()) {
                if (m_activeSubmenuItem->getSubmenu()->isOpen()) {
                    auto result = m_activeSubmenuItem->getSubmenu()->hitTestChildren(point);
                    if (result) return result;
                }
            }

            // Check our own children (menu items) via the layout box
            auto result = SCompoundWidget::hitTestChildren(point);
            
            // If no child hit, return the menu itself since the point is inside our bounds
            return result ? result : AsShared();
        }

        return nullptr;
    }

private:
    std::string m_title;
    Ref<SVerticalBox> m_layout;
    Ref<SScrollBox> m_scrollBox;
    std::vector<Ref<SWidget>> m_children;
    FMenuStyle m_styleCache;
    const FMenuStyle* m_style = nullptr;
    float m_maxHeight = -1.0f;
    bool m_matchAnchorWidth = false;
    std::function<void()> m_onDismissed;
    
    // Submenu management
    Ref<SMenuItem> m_activeSubmenuItem;
    Ref<SMenuItem> m_pendingSubmenuItem;
    Ref<SMenuItem> m_suppressedHoverItem;
    bool m_fontInitialized = false;
    float m_submenuOpenTimer = 0.0f;
    const float SUBMENU_OPEN_DELAY = 0.25f; // Initial opening delay (protective)
    const float SUBMENU_CASCADE_DELAY = 0.05f; // Fast switching once "in" menus
    
    // Animation
    mutable FAnimatedFloat m_openAnim{0.0f};
    bool m_isOpening = false;
    glm::vec2 m_anchorPoint{0,0};

    static inline FMenuStyle s_defaultStyle;
};

} // namespace Engivix::UI






