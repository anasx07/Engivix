#include "SMenuItem.h"
#include "SMenu.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "Managers/PopupManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

glm::vec2 SMenuItem::computeDesiredSize() const {
    const FMenuItemStyle& s = m_style;
    float width = s.PaddingH * 2.0f;
    float height = 24.0f; // Minimum height
    
    if (m_isCheckable || !m_iconName.empty() || m_reserveIconGutter) {
        width += s.IconWidth;
    }
    
    // Label
    width += m_label.length() * 8.5f; // Rough estimate
    
    // Shortcut
    if (!m_shortcut.empty()) {
        width += 40.0f + m_shortcut.length() * 7.0f;
    }
    
    // Submenu arrow
    if (m_submenu) {
        width += 20.0f;
    }
    
    return {width, m_style.Height};
}

void SMenuItem::onPaint(const PaintContext& context) const {
    const FMenuItemStyle& s = m_style;
    const auto& geo = m_geometry;
    geo.assertRenderValid();
    const auto& render = geo.getRender();

    glm::vec4 rect = {
        render.absolutePosition.x,
        render.absolutePosition.y,
        render.size.x,
        render.size.y
    };
    
    // 1. Background
    if (m_bgAnim.current().a > 0.01f) {
        context.renderer.drawRoundedRect(rect, m_bgAnim.current(), s.CornerRadius);
        
        // Active Highlight Line
        if (s.ShowHighlightLine && isHovered()) {
            float lineW = 2.0f; // Narrower line
            float lineH = rect.w * 0.7f; // Slightly taller
            glm::vec4 lineRect = { rect.x, rect.y + (rect.w - lineH) * 0.5f, lineW, lineH };
            context.renderer.drawRoundedRect(lineRect, s.HighlightColor.TintColor, 1.0f);
        }
    }
    
    float currentX = rect.x + s.PaddingH;
    glm::vec4 textColor = m_itemEnabled ? s.TextColor.TintColor : s.DisabledColor.TintColor;
    
    // 2. Icon or Checkmark
    // 2. Icon or Checkmark
    if (m_isCheckable) {
        float iconSize = 14.0f;
        glm::vec4 iconRect = {currentX, rect.y + (rect.w - iconSize) * 0.5f, iconSize, iconSize};

        if (m_checkStyle == ECheckStyle::Radio) {
            // Radio Button Logic
            if (m_isChecked) {
                // Filled Circle
                // Draw filled circle (using rounded rect with radius = size/2)
                context.renderer.drawRoundedRect(iconRect, {1.0f, 1.0f, 1.0f, 1.0f}, iconSize * 0.5f);
            } else {
                // Empty Circle placeholder (faint)
                context.renderer.drawRoundedRectOutline(iconRect, {1.0f, 1.0f, 1.0f, 0.2f}, iconSize * 0.5f, 1.5f);
            }
        } else {
            // Checkbox Logic
            if (m_isChecked) {
                const auto& iconData = IconLibrary::get().getIcon("check");
                if (iconData.isValid) {
                    glm::vec4 uvRect = {iconData.uvMin.x, iconData.uvMin.y, iconData.uvMax.x - iconData.uvMin.x, iconData.uvMax.y - iconData.uvMin.y};
                    context.renderer.drawTexturedRect(iconRect, uvRect, IconLibrary::get().getAtlasTexture(), s.CheckmarkColor.TintColor);
                } else {
                    context.renderer.drawRect({currentX + 4, rect.y + rect.w * 0.5f - 4, 8, 8}, s.CheckmarkColor.TintColor);
                }
            }
        }
        currentX += s.IconWidth;

    } else if (!m_iconName.empty()) {
        glm::vec4 iconRect = {currentX, rect.y + (rect.w - 16.0f) * 0.5f, 16.0f, 16.0f};
        
        glm::vec2 uvMin = m_iconUVMin;
        glm::vec2 uvMax = m_iconUVMax;
        if (uvMin == uvMax) {
            const auto& iconData = IconLibrary::get().getIcon(m_iconName);
            if (iconData.isValid) {
                uvMin = iconData.uvMin;
                uvMax = iconData.uvMax;
            } else {
                uvMin = {0,0}; uvMax = {1,1};
            }
        }

        glm::vec4 uvRect = {uvMin.x, uvMin.y, uvMax.x - uvMin.x, uvMax.y - uvMin.y};
        context.renderer.drawTexturedRect(iconRect, uvRect, IconLibrary::get().getAtlasTexture(), m_itemEnabled ? s.IconColor.TintColor : s.DisabledColor.TintColor);
        currentX += s.IconWidth;
    } else if (m_reserveIconGutter || m_isCheckable) {
        currentX += s.IconWidth;
    }
    
    // 3. Label
    if (!m_label.empty()) {
        float ascent = TextUtils::getAscent(m_fontRenderer);
        float textY = rect.y + (rect.w + ascent) * 0.5f + 1.0f;
        
        float x = currentX;
        float maxX = rect.x + rect.z - s.PaddingH - (m_shortcut.empty() ? 0.0f : (TextUtils::measureTextWidth(m_fontRenderer, m_shortcut) + 8.0f)) - (m_submenu ? 16.0f : 0.0f);
        TextUtils::drawTextClipped(context.renderer, m_fontRenderer, m_label, x, textY, textColor, maxX);
    }
    
    // 4. Shortcut
    if (!m_shortcut.empty()) {
        float shortcutWidth = TextUtils::measureTextWidth(m_fontRenderer, m_shortcut);
        float x = rect.x + rect.z - s.PaddingH - shortcutWidth - (m_submenu ? 18.0f : 0.0f);
        
        float ascent = TextUtils::getAscent(m_fontRenderer);
        float textY = rect.y + (rect.w + ascent) * 0.5f + 1.0f;
        
        TextUtils::drawText(context.renderer, m_fontRenderer, m_shortcut, x, textY, s.ShortcutColor.TintColor);
    }
    
    // 5. Submenu Arrow
    if (m_submenu) {
        const auto& arrowData = IconLibrary::get().getIcon("chevron-right");
        float arrowSize = 12.0f;
        glm::vec4 arrowRect = {rect.x + rect.z - s.PaddingH - arrowSize, rect.y + (rect.w - arrowSize) * 0.5f, arrowSize, arrowSize};
        
        if (arrowData.isValid) {
            glm::vec4 uvRect = {arrowData.uvMin.x, arrowData.uvMin.y, arrowData.uvMax.x - arrowData.uvMin.x, arrowData.uvMax.y - arrowData.uvMin.y};
            context.renderer.drawTexturedRect(arrowRect, uvRect, IconLibrary::get().getAtlasTexture(), s.ArrowColor.TintColor);
        } else {
            context.renderer.drawRect(arrowRect, s.ArrowColor.TintColor);
        }
    }
}

void SMenuItem::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) { 
    SWidget::onMouseEnter(myGeometry, mouseEvent);
    m_bgAnim.setCurrent(m_style.HoveredBackground.TintColor);
    m_bgAnim.setTarget(m_style.HoveredBackground.TintColor);
    
    if (m_isDraggable) {
        setCursor(ECursorType::Hand);
    }
}

void SMenuItem::onMouseLeave(const FMouseEvent& mouseEvent) { 
    SWidget::onMouseLeave(mouseEvent);
    m_bgAnim.setCurrent(m_style.Background.TintColor);
    m_bgAnim.setTarget(m_style.Background.TintColor);
    
    if (m_isDraggable) {
        setCursor(ECursorType::Arrow);
    }
}

void SMenuItem::onTick(float deltaTime) {
    m_bgAnim.springTick(50.0f, 0.6f, deltaTime);
}

FReply SMenuItem::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton && m_itemEnabled) {
        GetInputState().isPressed = true;
        setHovered(true);
        return FReply::Handled().capture();
    }
    return FReply::Unhandled();
}

FReply SMenuItem::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    Engivix::UI::UILogger::info("SMenuItem::onMouseButtonUp - button={} isPressed={} isHovered={} enabled={} hasCallback={} label={}",
        static_cast<int>(mouseEvent.button), isPressed(), isHovered(), m_itemEnabled, (m_onClicked ? true : false), m_label);
    if (mouseEvent.button == EKeys::LeftMouseButton && isPressed()) {
        GetInputState().isPressed = false;
        bool isInside = isHovered() || myGeometry.contains(mouseEvent.position);
        if (m_itemEnabled && isInside) {
             if (m_isCheckable) {
                m_isChecked = !m_isChecked;
                if (m_onCheckChanged) m_onCheckChanged(m_isChecked);
            }
            
            if (m_onClicked) {
                Engivix::UI::UILogger::info("SMenuItem: Firing onClicked for '{}'", m_label);
                m_onClicked();
            } 
            
            if (m_submenu) {
                if (auto owner = getOwnerMenu()) {
                    owner->toggleSubmenu(dynamic_pointer_cast<SMenuItem>(AsShared()));
                } else {
                    auto sub = getSubmenu();
                    if (sub) {
                        if (sub->isOpen()) {
                            sub->hide();
                        } else {
                            sub->show(AsShared(), EPopupOrientation::Right);
                        }
                    }
                }
            } else {
                PopupManager::get().dismissOpenPopups();
            }
        } 
        return FReply::Handled().release();
    }
    return FReply::Unhandled();
}

std::shared_ptr<FDragDropOperation> SMenuItem::onDragDetected(const FDragDropEvent& event) {
    if (m_isDraggable) {
        return SWidget::onDragDetected(event);
    }
    return nullptr;
}

Ref<SMenu> SMenuItem::getOwnerMenu() const {
    if (auto owner = m_ownerMenu.lock()) {
        return owner;
    }
    Ref<SWidget> curr = getParent();
    while (curr) {
        if (auto menu = dynamic_pointer_cast<SMenu>(curr)) {
            return menu;
        }
        curr = curr->getParent();
    }
    return nullptr;
}

Ref<SMenu> SMenuItem::getSubmenu() {
    return static_pointer_cast<SMenu>(m_submenu);
}

SMenuItem& SMenuItem::submenu(Ref<SMenu> s) {
    m_submenu = static_pointer_cast<SWidget>(s);
    return *this;
}

} // namespace Engivix::UI





