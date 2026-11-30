#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Core/Styles/MenuStyles.h"
#include "Animation/Animation.h"
#include "Managers/PopupManager.h"
#include "Core/Interfaces/IFontRenderer.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"

namespace Engivix::UI {

class SMenu;

// A single menu item (clickable)
class ENG_UI_CORE_API SMenuItem : public SLeafWidget {
public:
    using SWidget::onDragDetected;

    SMenuItem() {
        setFocusable(true);
    }
    
    using FOnClicked = std::function<void()>;
    using FOnCheckChanged = std::function<void(bool)>;
    
    SMenuItem& label(const std::string& text) {
        m_label = text;
        return *this;
    }
    
    SMenuItem& icon(const std::string& name) {
        m_iconName = name;
        const auto& iconData = IconLibrary::get().getIcon(name);
        if (iconData.isValid) {
            m_iconUVMin = iconData.uvMin;
            m_iconUVMax = iconData.uvMax;
        }
        return *this;
    }
    
    SMenuItem& shortcut(const std::string& text) {
        m_shortcut = text;
        return *this;
    }
    
    SMenuItem& onClicked(FOnClicked handler) {
        m_onClicked = handler;
        return *this;
    }
    
    enum class ECheckStyle { Checkbox, Radio };

    SMenuItem& checkable(bool c) {
        m_isCheckable = c;
        return *this;
    }
    
    SMenuItem& checkStyle(ECheckStyle style) {
        m_checkStyle = style;
        return *this;
    }
    
    SMenuItem& checked(bool c) {
        m_isChecked = c;
        return *this;
    }
    
    SMenuItem& onCheckChanged(FOnCheckChanged handler) {
        m_onCheckChanged = handler;
        return *this;
    }
    
    SMenuItem& submenu(Ref<SMenu> s);
    
    SMenuItem& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }

    // Style setter
    SMenuItem& style(const FMenuItemStyle& s) {
        m_style = s;
        m_bgAnim.setCurrent(isHovered() ? s.HoveredBackground.TintColor : s.Background.TintColor);
        m_bgAnim.setTarget(isHovered() ? s.HoveredBackground.TintColor : s.Background.TintColor);
        return *this;
    }
    
    SMenuItem& enabled(bool e) {
        m_itemEnabled = e;
        return *this;
    }
    
    virtual glm::vec2 computeDesiredSize() const override;
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
    }

    virtual void onPaint(const PaintContext& context) const override;
    
    virtual void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;

    virtual bool needsTick() const override {
        return SWidget::needsTick() || m_bgAnim.isAnimating();
    }
    
    virtual void onTick(float deltaTime) override;
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;

    bool hasSubmenu() const { return m_submenu != nullptr; }
    Ref<SMenu> getSubmenu();

    bool hasIcon() const { return !m_iconName.empty(); }
    bool isCheckable() const { return m_isCheckable; }
    void setReserveIconGutter(bool reserve) { m_reserveIconGutter = reserve; }
    bool getReserveIconGutter() const { return m_reserveIconGutter; }

    void setOwnerMenu(WeakRef<SMenu> owner) { m_ownerMenu = owner; }
    Ref<SMenu> getOwnerMenu() const;

private:
    std::string m_label;
    std::string m_iconName;
    glm::vec2 m_iconUVMin{0, 0};
    glm::vec2 m_iconUVMax{1, 1};
    std::string m_shortcut;
    FOnClicked m_onClicked;
    FOnCheckChanged m_onCheckChanged;
    
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    FMenuItemStyle m_style;
    
    bool m_isCheckable = false;
    ECheckStyle m_checkStyle = ECheckStyle::Checkbox;
    bool m_isChecked = false;
    bool m_itemEnabled = true;
    bool m_reserveIconGutter = false;
    
    Ref<SWidget> m_submenu;
    WeakRef<SMenu> m_ownerMenu;
    
    // Animated background color
    mutable FAnimatedColor m_bgAnim;
    
    // Drag support
    bool m_isDraggable = false;
    
public:
    SMenuItem& draggable(bool d) {
        m_isDraggable = d;
        return *this;
    }
    
    SMenuItem& setDragHandler(SWidget::FOnDragDetected handler) {
        onDragDetected(std::move(handler));
        return *this;
    }
    
    // Override to support drag detection
    virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override;
};

} // namespace Engivix::UI





