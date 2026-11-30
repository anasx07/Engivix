#include "SMenuBar.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"

namespace Engivix::UI {

glm::vec2 SMenuBar::computeContentSize() const {
    const FMenuBarStyle& s = m_style;
    float totalWidth = 0.0f;
    for (const auto& entry : m_entries) {
        float textWidth = TextUtils::measureTextWidth(m_fontRenderer, entry.title);
        float itemWidth = textWidth + s.ItemPadding * 2;
        if (entry.menu) {
            itemWidth += s.ChevronSize + s.ChevronPadding;
        }
        totalWidth += itemWidth;
    }
    return {std::max(totalWidth, 100.0f), s.Height};
}

void SMenuBar::syncYogaStyle() {
    if (!m_yogaNode) return;
    const FMenuBarStyle& s = m_style;
    YGNodeStyleSetHeight(m_yogaNode, s.Height);
    YGNodeStyleSetFlexGrow(m_yogaNode, 0.0f);
    YGNodeStyleSetFlexShrink(m_yogaNode, 0.0f);
    YGNodeStyleSetFlexBasis(m_yogaNode, s.Height);
}

void SMenuBar::onArrangeChildren(const Geometry& allottedGeometry) {
    m_geometry = allottedGeometry;
    m_geometry.lifecycle = WidgetLifecycle::LayoutValid;

    const FMenuBarStyle& s = m_style;
    
    float x = allottedGeometry.absolutePosition().x;
    float y = allottedGeometry.absolutePosition().y;
    
    for (auto& entry : m_entries) {
        float textWidth = TextUtils::measureTextWidth(m_fontRenderer, entry.title);
        float width = textWidth + s.ItemPadding * 2;
        if (entry.menu) {
            width += s.ChevronSize + s.ChevronPadding;
        }
        
        entry.bounds = {x, y, width, s.Height};
        x += width;
    }
}

void SMenuBar::onPaint(const PaintContext& context) const {
    const FMenuBarStyle& s = m_style;
    
    // Background
    glm::vec4 rect = {
        m_geometry.absolutePosition().x,
        m_geometry.absolutePosition().y,
        m_geometry.size().x,
        m_geometry.size().y
    };
    context.renderer.drawRect(rect, s.Background.TintColor);
    
    // Elevate layer for entries (hover backgrounds, text, and icons)
    if (context.elementList) {
        context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
    }

    // Draw each entry
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const auto& entry = m_entries[i];
        
        // Background for hovered/active
        if (m_activeIndex == (int)i) {
            context.renderer.drawRoundedRect(entry.bounds, s.ItemActive.TintColor, s.CornerRadius);
        } else if (m_hoveredIndex == (int)i) {
            context.renderer.drawRoundedRect(entry.bounds, s.ItemHovered.TintColor, s.CornerRadius);
        }
        
        // Text & Icons - elevate strictly above item background
        if (context.elementList) {
            context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
        }

        float ascent = TextUtils::getAscent(m_fontRenderer);
        float x = entry.bounds.x + s.ItemPadding;
        float y = entry.bounds.y + (s.Height + ascent) / 2.0f - 1.0f;
        
        TextUtils::drawText(context.renderer, m_fontRenderer, entry.title, x, y, s.TextColor.TintColor);
        
        // Chevron
        if (entry.menu) {
            float chevronX = x + TextUtils::measureTextWidth(m_fontRenderer, entry.title) + s.ChevronPadding;
            float chevronY = entry.bounds.y + (s.Height - s.ChevronSize) / 2.0f;
            glm::vec4 chevronRect = {chevronX, chevronY, s.ChevronSize, s.ChevronSize};
            
            const auto& iconData = IconLibrary::get().getIcon("chevron-down");
            if (iconData.isValid) {
                glm::vec4 uvRect = {iconData.uvMin.x, iconData.uvMin.y, iconData.uvMax.x - iconData.uvMin.x, iconData.uvMax.y - iconData.uvMin.y};
                context.renderer.drawTexturedRect(chevronRect, uvRect, IconLibrary::get().getAtlasTexture(), s.TextColor.TintColor);
            } else {
                context.renderer.drawRect(chevronRect, s.TextColor.TintColor);
            }
        }

        if (context.elementList) {
            context.elementList->PopLayer();
        }
    }

    if (context.elementList) {
        context.elementList->PopLayer();
    }
}

FReply SMenuBar::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    Engivix::UI::UILogger::info("SMenuBar::onMouseButtonDown - Mouse Click at ({}, {})", mouseEvent.position.x, mouseEvent.position.y);
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        for (size_t i = 0; i < m_entries.size(); ++i) {
            const auto& entry = m_entries[i];
            if (mouseEvent.position.x >= entry.bounds.x && mouseEvent.position.x <= entry.bounds.x + entry.bounds.z &&
                mouseEvent.position.y >= entry.bounds.y && mouseEvent.position.y <= entry.bounds.y + entry.bounds.w) {
                
                // [BOUNCE PROTECTION] Avoid rapid toggle if processed twice 
                auto now = std::chrono::steady_clock::now();
                double currentTime = std::chrono::duration<double>(now.time_since_epoch()).count();
                if (currentTime - m_lastMouseButtonDownTime < 0.2) {
                     return FReply::Handled();
                }
                m_lastMouseButtonDownTime = currentTime;

                if (m_activeIndex == (int)i) {
                    if (entry.menu) entry.menu->hide();
                    m_activeIndex = -1;
                    return FReply::Handled(); // Don't steal focus when closing
                } else {
                    if (m_activeIndex >= 0 && m_activeIndex < (int)m_entries.size()) {
                        m_entries[m_activeIndex].menu->hide();
                    }
                    m_activeIndex = (int)i;
                    if (entry.menu) {
                        entry.menu->show({entry.bounds.x, entry.bounds.y + entry.bounds.w});
                        
                        // [FIX] Give focus to the MENU, not the bar. 
                        // This prevents PopupManager from dismissing it due to focus loss.
                        return FReply::Handled().setFocus(entry.menu);
                    }
                }
                return FReply::Handled();
            }
        }
    }
    return FReply::Unhandled();
}

void SMenuBar::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    
    int prevHovered = m_hoveredIndex;
    m_hoveredIndex = -1;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const auto& entry = m_entries[i];
        if (mouseEvent.position.x >= entry.bounds.x && mouseEvent.position.x <= entry.bounds.x + entry.bounds.z &&
            mouseEvent.position.y >= entry.bounds.y && mouseEvent.position.y <= entry.bounds.y + entry.bounds.w) {
            m_hoveredIndex = (int)i;
            
            if (m_activeIndex != -1 && m_activeIndex != (int)i) {
                 if (m_activeIndex >= 0 && m_entries[m_activeIndex].menu) {
                     m_entries[m_activeIndex].menu->hide();
                 }
                 
                  m_activeIndex = (int)i;
                  if (entry.menu) {
                      entry.menu->show({entry.bounds.x, entry.bounds.y + entry.bounds.w});
                  }
            }
            break;
        }
    }
    
    if (m_hoveredIndex != prevHovered) {
        invalidate(EInvalidateReason::Paint);
    }
    
    SCompoundWidget::onMouseMove(myGeometry, mouseEvent);
}

void SMenuBar::onFocusLost(Ref<SWidget> newFocus) {
    // [FIX] Don't close if focus moved to the active menu
    if (m_activeIndex >= 0 && m_activeIndex < (int)m_entries.size()) {
        auto menu = m_entries[m_activeIndex].menu;
        if (menu && newFocus) {
            if (newFocus == menu || newFocus->hasAncestor(menu.get())) {
                return; // SAFE
            }
        }
        // Focus lost to something else -> Close
        menu->hide();
        m_activeIndex = -1;
    }
}

bool SMenuBar::needsTick() const { return true; }

void SMenuBar::onTick(float deltaTime) {
    if (FontManager::get().isInitialized() && !m_fontInitialized) {
        m_fontInitialized = true;
        invalidateCache();
    }
    
    // Robust state sync: Reset active index if the menu closed for any reason (Click outside, Esc, focus loss)
    if (m_activeIndex >= 0 && m_activeIndex < (int)m_entries.size()) {
        auto menu = m_entries[m_activeIndex].menu;
        if (menu && !menu->isVisible()) {
             m_activeIndex = -1;
             invalidate(EInvalidateReason::Paint);
        }
    }

    SCompoundWidget::onTick(deltaTime);
}

Ref<SWidget> SMenuBar::hitTestChildren(const glm::vec2& point) {
    m_hoveredIndex = -1;
    for (size_t i = 0; i < m_entries.size(); ++i) {
        const auto& entry = m_entries[i];
        if (point.x >= entry.bounds.x && point.x <= entry.bounds.x + entry.bounds.z &&
            point.y >= entry.bounds.y && point.y <= entry.bounds.y + entry.bounds.w) {
            m_hoveredIndex = (int)i;
            break;
        }
    }
    
    if (m_geometry.contains(point)) {
        return AsShared();
    }
    
    return nullptr;
}

} // namespace Engivix::UI





