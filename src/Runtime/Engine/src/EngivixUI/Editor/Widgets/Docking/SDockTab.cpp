#include "SDockTab.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "FDockTabDragDropOp.h"
#include "SFloatingDockPanel.h"
#include "SDockNode.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"

namespace Engivix::UI {

    SDockTab::SDockTab() {
        static int s_NextTabID = 0;
        m_tabId = "Tab_" + std::to_string(++s_NextTabID);
    }

    SDockTab& SDockTab::tabId(const std::string& id) {
        m_tabId = id;
        return *this;
    }

    SDockTab& SDockTab::title(const std::string& t) {
        m_title = t;
        invalidateLayout();
        return *this;
    }

    SDockTab& SDockTab::isDirty(bool dirty) {
        if (m_isDirty != dirty) {
            m_isDirty = dirty;
            invalidate(EInvalidateReason::Layout | EInvalidateReason::Paint);
        }
        return *this;
    }

    void SDockTab::setDirty(bool dirty) {
        if (m_isDirty != dirty) {
            m_isDirty = dirty;
            invalidate(EInvalidateReason::Layout | EInvalidateReason::Paint);
        }
    }

    SDockTab& SDockTab::icon(const std::string& i) {
        m_iconName = i;
        invalidateLayout();
        return *this;
    }

    SDockTab& SDockTab::content(Ref<SWidget> c) {
        m_contentWidget = c;
        return *this;
    }

    SDockTab& SDockTab::onClose(FOnTabCallback cb) {
        m_onClose = cb;
        return *this;
    }

    SDockTab& SDockTab::onClosed(FOnTabCallback cb) {
        m_onClosed = cb;
        return *this;
    }

    void SDockTab::notifyClosed() {
        if (!m_isClosed) {
            m_isClosed = true;
            if (m_onClosed) {
                m_onClosed(AsShared<SDockTab>());
            }
        }
    }

    SDockTab& SDockTab::onActivate(FOnTabCallback cb) {
        m_onActivate = cb;
        return *this;
    }

    SDockTab& SDockTab::onContextMenu(FOnTabContextMenuCallback cb) {
        m_onContextMenu = cb;
        return *this;
    }

    SDockTab& SDockTab::pinned(bool pinned) {
        if (m_isPinned != pinned) {
            m_isPinned = pinned;
            invalidateLayout();
        }
        return *this;
    }

    SDockTab& SDockTab::majorTab(bool isMajor) {
        m_isMajorTab = isMajor;
        m_tabHeight = isMajor ? 36.0f : 26.0f;
        invalidateLayout();
        return *this;
    }

    SDockTab& SDockTab::tabHeight(float h) {
        m_tabHeight = h;
        invalidateLayout();
        return *this;
    }

    void SDockTab::construct() {
        // No sub-widgets
    }

    void SDockTab::setActive(bool active) {
        if (m_isActive != active) {
            m_isActive = active;
            invalidateLayout();
        }
    }

    void SDockTab::updateStyle() {
        invalidateLayout();
    }

    glm::vec2 SDockTab::computeContentSize() const {
        float hPad = m_isMajorTab ? 18.0f : 12.0f;
        float iconSize = m_isMajorTab ? 16.0f : 13.0f;
        float spacer = m_isMajorTab ? 8.0f : 6.0f;

        float width = hPad * 2.0f;
        if (!m_iconName.empty()) {
            width += iconSize + spacer;
        }
        std::string displayTitle = m_title;
        if (m_isDirty && (displayTitle.empty() || displayTitle.back() != '*')) {
            displayTitle += "*";
        }
        width += TextUtils::measureTextWidth(FontManager::get().getFont(), displayTitle);
        if (!m_isPinned) {
            width += spacer + (m_isMajorTab ? 18.0f : 14.0f);
        }

        float h = m_tabHeight > 0.0f ? m_tabHeight : (m_isMajorTab ? 36.0f : 26.0f);
        return { width, h };
    }

    void SDockTab::onPaint(const PaintContext& context) const {
        const auto& palette = Theme::get().getPalette();
        const auto& geo = getGeometry();
        auto& renderer = context.renderer;

        // 1. Draw Background with smooth hover fade
        glm::vec4 color;
        glm::vec4 borderColor = glm::vec4(0.0f);
        if (m_isMajorTab) {
            // UE5 Slate Major Tab Theme
            if (m_isActive) {
                color = glm::vec4(0.18f, 0.19f, 0.22f, 1.0f);
                borderColor = glm::vec4(0.26f, 0.27f, 0.31f, 1.0f);
            } else {
                glm::vec4 normalColor = glm::vec4(0.11f, 0.115f, 0.135f, 1.0f);
                glm::vec4 normalBorder = glm::vec4(0.19f, 0.195f, 0.22f, 0.8f);
                glm::vec4 hoverColor = glm::vec4(0.15f, 0.155f, 0.18f, 1.0f);
                glm::vec4 hoverBorder = glm::vec4(0.24f, 0.25f, 0.28f, 0.9f);
                color = glm::mix(normalColor, hoverColor, m_hoverAlpha);
                borderColor = glm::mix(normalBorder, hoverBorder, m_hoverAlpha);
            }
        } else {
            if (m_isActive) {
                color = palette.SurfaceVariant;
            } else {
                glm::vec4 normalColor = palette.Surface;
                glm::vec4 hoverColor = palette.SurfaceVariant * 0.8f;
                hoverColor.a = 1.0f;
                color = glm::mix(normalColor, hoverColor, m_hoverAlpha);
            }
        }
        
        float drawX = geo.absolutePosition().x + m_animOffset.x;
        float drawY = geo.absolutePosition().y + m_animOffset.y;
        float cornerRadius = m_isMajorTab ? 5.0f : 3.0f;

        renderer.drawShape(
            { drawX, drawY, geo.size().x, geo.size().y },
            CornerSpec().setRadii(cornerRadius, cornerRadius, 0.0f, 0.0f),
            color
        );

        if (m_isMajorTab && borderColor.a > 0.0f) {
            renderer.drawRoundedRectOutline(
                { drawX, drawY, geo.size().x, geo.size().y },
                borderColor,
                cornerRadius,
                1.0f
            );
        }

        // UE-Style: Top accent bar for active tab (UE5 Electric Blue / Cyan)
        if (m_isActive) {
            glm::vec4 barColor = m_isMajorTab ? glm::vec4(0.06f, 0.53f, 0.98f, 1.0f) : palette.Primary;
            float barThickness = m_isMajorTab ? 3.0f : 2.0f;

            renderer.drawShape(
                { drawX, drawY, geo.size().x, barThickness },
                CornerSpec().setRadii(cornerRadius, cornerRadius, 0.0f, 0.0f),
                barColor
            );
        }

        // Elevate layer for foreground: Icon, Text, Close Button
        if (context.elementList) {
            context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
        }

        // 2. Draw Icon
        float hPad = m_isMajorTab ? 16.0f : 10.0f;
        float iconSize = m_isMajorTab ? 16.0f : 13.0f;
        float spacer = m_isMajorTab ? 8.0f : 6.0f;
        float x = drawX + hPad;

        if (!m_iconName.empty()) {
            float iconY = drawY + (geo.size().y - iconSize) / 2.0f;
            glm::vec4 contentColor;
            if (m_isMajorTab) {
                if (m_isActive) {
                    contentColor = glm::vec4(0.35f, 0.75f, 1.0f, 1.0f);
                } else {
                    glm::vec4 normalIcon = glm::vec4(0.60f, 0.65f, 0.72f, 1.0f);
                    glm::vec4 hoverIcon = glm::vec4(0.75f, 0.80f, 0.85f, 1.0f);
                    contentColor = glm::mix(normalIcon, hoverIcon, m_hoverAlpha);
                }
            } else {
                contentColor = m_isActive ? palette.Primary : glm::mix(palette.OnSurfaceVariant, palette.Primary * 0.9f, m_hoverAlpha);
            }
            renderer.drawIcon({ x, iconY, iconSize, iconSize }, m_iconName, contentColor);
            x += iconSize + spacer;
        }

        // 3. Draw Text
        float textY = drawY + (geo.size().y + TextUtils::getAscent(FontManager::get().getFont())) / 2.0f - 2;
        glm::vec4 textColor;
        if (m_isMajorTab) {
            if (m_isActive) {
                textColor = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
            } else {
                glm::vec4 normalText = glm::vec4(0.78f, 0.80f, 0.84f, 1.0f);
                glm::vec4 hoverText = glm::vec4(0.92f, 0.93f, 0.95f, 1.0f);
                textColor = glm::mix(normalText, hoverText, m_hoverAlpha);
            }
        } else {
            glm::vec4 normalText = glm::vec4(0.65f, 0.65f, 0.7f, 1.0f);
            glm::vec4 hoverText = glm::vec4(0.95f, 0.95f, 0.95f, 1.0f);
            textColor = m_isActive ? hoverText : glm::mix(normalText, hoverText, m_hoverAlpha);
        }
        std::string displayTitle = m_title;
        if (m_isDirty && (displayTitle.empty() || displayTitle.back() != '*')) {
            displayTitle += "*";
        }
        TextUtils::drawText(renderer, FontManager::get().getFont(), displayTitle, x, textY, textColor);
        
        // 4. Draw Close Button
        if (!m_isPinned) {
            glm::vec4 closeRect = getCloseButtonRect();
            if (m_closeHoverAlpha > 0.01f) {
                glm::vec4 closeBg = palette.Error * 0.45f;
                closeBg.a *= m_closeHoverAlpha;
                renderer.drawRoundedRect(closeRect, closeBg, 3.0f);
            }
            
            float closeIconSize = m_isMajorTab ? 10.0f : 8.0f;
            glm::vec4 closeColor;
            if (m_isCloseHovered) {
                closeColor = palette.OnPrimary;
            } else if (m_isMajorTab) {
                closeColor = m_isActive ? glm::vec4(0.7f, 0.75f, 0.8f, 0.9f) : glm::vec4(0.5f, 0.55f, 0.6f, 0.7f);
            } else {
                closeColor = palette.OnSurfaceVariant;
            }

            renderer.drawIcon(
                { closeRect.x + (closeRect.z - closeIconSize) / 2.0f, closeRect.y + (closeRect.w - closeIconSize) / 2.0f, closeIconSize, closeIconSize },
                "x", 
                closeColor
            );
        }

        if (context.elementList) {
            context.elementList->PopLayer();
        }
    }

    FReply SDockTab::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (mouseEvent.button == EKeys::MiddleMouseButton) {
            if (!m_isPinned && m_onClose) {
                m_onClose(AsShared<SDockTab>());
                return FReply::Handled();
            }
        }
        if (mouseEvent.button == EKeys::RightMouseButton) {
            if (m_onContextMenu) {
                m_onContextMenu(AsShared<SDockTab>(), mouseEvent.position);
                return FReply::Handled();
            }
        }
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            m_isPressed = true;
            
            glm::vec4 closeRect = getCloseButtonRect();
            bool overClose = !m_isPinned && (mouseEvent.position.x >= closeRect.x && mouseEvent.position.x <= closeRect.x + closeRect.z &&
                              mouseEvent.position.y >= closeRect.y && mouseEvent.position.y <= closeRect.y + closeRect.w);
            
            if (!overClose) {
                if (m_onActivate) m_onActivate(AsShared<SDockTab>());
                
                // Set Focus
                auto* inputRouter = UIApplication::isSet() ? UIApplication::get().getInputRouter() : nullptr;
                if (inputRouter) {
                    // Try to focus content first, otherwise focus self (if we accepted input, which we probably don't)
                    if (m_contentWidget) {
                        // We can't easily find a focusable descendant without helper, 
                        // but setting focus to content root might work if it handles focus.
                        // Ideally we want to focus the specific interactive widget inside.
                        // For now, let's just ensure the window is active and maybe focus the content.
                        inputRouter->setFocus(m_contentWidget);
                    }
                }
            }
            
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }

    FReply SDockTab::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isPressed) {
            m_isPressed = false;
            
            glm::vec4 closeRect = getCloseButtonRect();
            bool overClose = (mouseEvent.position.x >= closeRect.x && mouseEvent.position.x <= closeRect.x + closeRect.z &&
                              mouseEvent.position.y >= closeRect.y && mouseEvent.position.y <= closeRect.y + closeRect.w);
            
            if (overClose && !m_isPinned) {
                if (m_onClose) m_onClose(AsShared<SDockTab>());
            }
            
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    void SDockTab::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        if (m_isPinned) return;

        glm::vec4 closeRect = getCloseButtonRect();
        bool overClose = (mouseEvent.position.x >= closeRect.x && mouseEvent.position.x <= closeRect.x + closeRect.z &&
                          mouseEvent.position.y >= closeRect.y && mouseEvent.position.y <= closeRect.y + closeRect.w);
        
        if (m_isCloseHovered != overClose) {
            m_isCloseHovered = overClose;
            invalidateLayout();
        }
    }

    void SDockTab::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
        m_isHovered = true;
        invalidateLayout();
    }

    void SDockTab::onMouseLeave(const FMouseEvent& mouseEvent) {
        m_isHovered = false;
        m_isCloseHovered = false;
        invalidateLayout();
    }

    std::shared_ptr<FDragDropOperation> SDockTab::onDragDetected(const FDragDropEvent& event) {
        if (m_isPinned) return nullptr; // Drag disabled for pinned tabs

        Ref<SDockNode> parentNode;
        Ref<SWidget> current = getParent();
        while (current) {
            parentNode = dynamic_pointer_cast<SDockNode>(current);
            if (parentNode) {
                if (parentNode->isLocked()) return nullptr; // Drag disabled
                break;
            }
            current = current->getParent();
        }

        if (!parentNode) return nullptr;

        auto dragOp = FDockTabDragDropOp::Create(AsShared<SDockTab>(), parentNode);
        dragOp->setOnCancelled([this, parentNode]() {
            auto* inputRouter = UIApplication::isSet() ? UIApplication::get().getInputRouter() : nullptr;
            if (inputRouter) {
                glm::vec2 mousePos = inputRouter->getLastMousePosition();
                
                auto nodeGeometry = parentNode->getGeometry();
                float dpiScale = parentNode->getDockHost() ? parentNode->getDockHost()->getDPIScaleFactor() : 1.0f;
                float tabHeight = 32.0f * dpiScale;
                
                float verticalDistance = mousePos.y - nodeGeometry.absolutePosition().y;
                
                if (verticalDistance < tabHeight + 25.0f) {
                    parentNode->addTab(AsShared<SDockTab>());
                } else {
                    tearOff();
                }
            } else {
                tearOff();
            }
        });
        return dragOp;
    }

    Ref<SFloatingDockPanel> SDockTab::tearOff() {
        Ref<SWidget> current = getParent();
        Ref<SDockNode> parentNode;
        while (current) {
            parentNode = dynamic_pointer_cast<SDockNode>(current);
            if (parentNode) break;
            current = current->getParent();
        }

        if (!parentNode) return nullptr;

        auto thisTab = AsShared<SDockTab>();
        
        // Delegate to SDockNode to spawn a Native Window
        parentNode->tearOffTab(thisTab);
        
        return nullptr; // Native windows don't use SFloatingDockPanel wrappers
    }

    glm::vec4 SDockTab::getCloseButtonRect() const {
        const auto& geo = getGeometry();
        float btnSize = m_isMajorTab ? 16.0f : 14.0f;
        float margin = m_isMajorTab ? 10.0f : 6.0f;
        return {
            geo.absolutePosition().x + geo.size().x - btnSize - margin,
            geo.absolutePosition().y + (geo.size().y - btnSize) / 2.0f,
            btnSize,
            btnSize
        };
    }

    nlohmann::json SDockTab::saveState() const {
        nlohmann::json j;
        j["id"] = m_tabId;
        j["title"] = m_title;
        j["icon"] = m_iconName;
        j["pinned"] = m_isPinned;
        return j;
    }

    void SDockTab::loadState(const nlohmann::json& j) {
        if (j.contains("id")) m_tabId = j["id"];
        if (j.contains("title")) title(j["title"]);
        if (j.contains("icon")) icon(j["icon"]);
        if (j.contains("pinned")) pinned(j["pinned"]);
    }


    // --- Animation Support ---
    void SDockTab::prepareForMove() {
        if (isAttached() && isVisible()) {
            m_preAnimPos = getGeometry().absolutePosition();
        } else {
            m_preAnimPos = std::nullopt;
        }
    }

    void SDockTab::onArrangeChildren(const Geometry& allottedGeometry) {
        // Calculate offset if we have a previous position
        if (m_preAnimPos.has_value()) {
            glm::vec2 newPos = allottedGeometry.absolutePosition();
            m_animOffset = *m_preAnimPos - newPos;
            m_preAnimPos = std::nullopt;
        }

        SLeafWidget::onArrangeChildren(allottedGeometry);
    }

    bool SDockTab::needsTick() const {
        float targetHover = (m_isHovered || isHovered()) ? 1.0f : 0.0f;
        float targetCloseHover = m_isCloseHovered ? 1.0f : 0.0f;
        return (std::abs(m_hoverAlpha - targetHover) > 0.005f) ||
               (std::abs(m_closeHoverAlpha - targetCloseHover) > 0.005f) ||
               (glm::length(m_animOffset) > 0.5f) ||
               SLeafWidget::needsTick();
    }

    void SDockTab::onTick(float deltaTime) {
        float targetHover = (m_isHovered || isHovered()) ? 1.0f : 0.0f;
        if (std::abs(m_hoverAlpha - targetHover) > 0.005f) {
            m_hoverAlpha = std::lerp(m_hoverAlpha, targetHover, std::min(1.0f, deltaTime * 16.0f));
            invalidate(EInvalidateReason::Paint, false);
        } else {
            m_hoverAlpha = targetHover;
        }

        float targetCloseHover = m_isCloseHovered ? 1.0f : 0.0f;
        if (std::abs(m_closeHoverAlpha - targetCloseHover) > 0.005f) {
            m_closeHoverAlpha = std::lerp(m_closeHoverAlpha, targetCloseHover, std::min(1.0f, deltaTime * 16.0f));
            invalidate(EInvalidateReason::Paint, false);
        } else {
            m_closeHoverAlpha = targetCloseHover;
        }

        // Smoothly interpolate offset to zero
        if (glm::length(m_animOffset) > 0.5f) {
            float speed = 15.0f; 
            m_animOffset += (glm::vec2(0.0f) - m_animOffset) * std::min(1.0f, deltaTime * speed);
            invalidate(EInvalidateReason::Paint, false);
        } else {
            m_animOffset = glm::vec2(0.0f, 0.0f);
        }

        SLeafWidget::onTick(deltaTime);
    }

} // namespace Engivix::UI




