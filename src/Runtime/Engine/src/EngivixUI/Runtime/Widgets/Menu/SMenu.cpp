#include "SMenu.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"

namespace Engivix::UI {

void SMenu::onPaint(const PaintContext& context) const {
    if (!isVisible()) return;
    
    // Engivix::UI::UILogger::info("SMenu: Painting '{}' at ({}, {})", m_title, m_geometry.getRender().absolutePosition.x, m_geometry.getRender().absolutePosition.y);
    
    // Draw menu content directly (PopupManager::drawAll calls this)
    drawMenuContent(context);
}

void SMenu::onTick(float deltaTime) {
    if (!isVisible()) return;

    // Fix: Reactive Font Initialization
    bool isInit = FontManager::get().isInitialized();
    if (isInit && !m_fontInitialized) {
        m_fontInitialized = true;
        invalidateCache();
    }

    // Check hover states of items to drive submenus
    Ref<SMenuItem> hoveredItem = nullptr;
    for (auto& child : m_children) {
        auto item = dynamic_pointer_cast<SMenuItem>(child);
        if (item && item->isHovered() && item->hasSubmenu()) {
            hoveredItem = item;
            break;
        }
    }

    // Reset suppression if mouse moved away from the suppressed item
    if (m_suppressedHoverItem && hoveredItem != m_suppressedHoverItem) {
        m_suppressedHoverItem = nullptr;
    }

    if (hoveredItem) {
        if (hoveredItem == m_suppressedHoverItem) {
            // User explicitly closed this submenu by clicking it; do not reopen on hover while still hovering it
            m_pendingSubmenuItem = nullptr;
            m_submenuOpenTimer = 0.0f;
        } else if (hoveredItem == m_activeSubmenuItem) {
            m_pendingSubmenuItem = nullptr;
            m_submenuOpenTimer = 0.0f;
        } else if (hoveredItem == m_pendingSubmenuItem) {
            m_submenuOpenTimer += deltaTime;
            
            // Intelligent Cascade: If a submenu is ALREADY open, switch to the new one much faster
            float effectiveDelay = m_activeSubmenuItem ? SUBMENU_CASCADE_DELAY : SUBMENU_OPEN_DELAY;
            
            if (m_submenuOpenTimer >= effectiveDelay) {
                openSubmenu(hoveredItem);
            }
        } else {
            // New pending item
            m_pendingSubmenuItem = hoveredItem;
            m_submenuOpenTimer = 0.0f;
        }
    } else {
        // No submenu item hovered
        // Logic: Keep active submenu open as long as it or its items are hovered (handled by hit test/popup manager)
        // But reset pending
        m_pendingSubmenuItem = nullptr;
        m_submenuOpenTimer = 0.0f;
    }

    // Tick children
    SCompoundWidget::onTick(deltaTime);
    
    // Opening animation no longer needed (now instant)
}

void SMenu::openSubmenu(Ref<SMenuItem> item) {
    if (!item || !item->hasSubmenu()) return;

    auto sub = item->getSubmenu();
    if (!sub) return;

    // If another submenu is active, close it first
    if (m_activeSubmenuItem && m_activeSubmenuItem != item) {
        if (auto oldSub = m_activeSubmenuItem->getSubmenu()) {
            oldSub->hide();
        }
    }

    m_activeSubmenuItem = item;
    m_pendingSubmenuItem = nullptr;
    m_submenuOpenTimer = 0.0f;
    m_suppressedHoverItem = nullptr;

    // Anchor submenu to the menu item on the right
    if (sub->isOpen()) {
        sub->hide();
    }
    sub->show(item, EPopupOrientation::Right);
}

void SMenu::closeSubmenu(Ref<SMenuItem> item) {
    if (!item) return;

    if (auto sub = item->getSubmenu()) {
        sub->hide();
    }
    if (m_activeSubmenuItem == item) {
        m_activeSubmenuItem = nullptr;
    }
    if (m_pendingSubmenuItem == item) {
        m_pendingSubmenuItem = nullptr;
    }
    m_submenuOpenTimer = 0.0f;
}

void SMenu::toggleSubmenu(Ref<SMenuItem> item) {
    if (!item || !item->hasSubmenu()) return;

    auto sub = item->getSubmenu();
    if (!sub) return;

    bool isOpen = sub->isOpen() || (m_activeSubmenuItem == item);
    if (isOpen) {
        closeSubmenu(item);
        m_suppressedHoverItem = item;
    } else {
        openSubmenu(item);
    }
}

void SMenu::drawMenuContent(const PaintContext& context) const {
    const FMenuStyle* s = m_style ? m_style : &s_defaultStyle;

    const auto& geo = m_geometry;
    if (!geo.isRenderValid()) return;
    const auto& render = geo.getRender();

    float progress = m_openAnim.current;
    float scale = 0.96f + 0.04f * progress;
    float alpha = progress;

    glm::vec2 size = render.size;
    glm::vec2 pos = render.absolutePosition;
    
    // Slight offset animation (slide down)
    pos.y += (1.0f - progress) * -4.0f;

    glm::vec4 rect = { pos.x, pos.y, size.x, size.y };
    
    // 1. Diffused Modern Shadow
    for (int i = 1; i <= 3; ++i) {
        float shadowSpread = (float)i * 2.0f;
        context.renderer.drawRoundedRect({rect.x - shadowSpread * 0.5f, rect.y + shadowSpread, rect.z + shadowSpread, rect.w}, 
            {0, 0, 0, 0.15f / (float)i * alpha}, s->CornerRadius + shadowSpread);
    }
    
    // 2. Background (Glass effect or solid) with alpha animation
    glm::vec4 bgColor = s->Background.TintColor;
    bgColor.a *= alpha;
    
    if (s->EnableBlur && alpha > 0.5f) {
        context.renderer.drawBlurredRect(rect, bgColor, s->BlurStrength * alpha, s->CornerRadius);
    } else if (s->CornerRadius > 0) {
        context.renderer.drawRoundedRect(rect, bgColor, s->CornerRadius);
    } else {
        context.renderer.drawRect(rect, bgColor);
    }
    
    // 3. Border with subtle glow and alpha animation
    if (s->BorderWidth > 0) {
        glm::vec4 borderColor = s->BorderColor.TintColor;
        borderColor.a *= alpha;
        context.renderer.drawRoundedRectOutline(rect, borderColor, s->CornerRadius, s->BorderWidth);
    }
    
    // 4. Content (menu items) - We'll need to pass the alpha down or just let him paint
    // For now, let's just let it paint naturally
    SCompoundWidget::onPaint(context);
}

} // namespace Engivix::UI


