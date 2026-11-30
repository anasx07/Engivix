#pragma once

#include "EngivixUI/Runtime/Core/Base/TPanelBase.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"

namespace Engivix::UI {

// Using generic Slot as Overlay requires no special layout parameters
struct OverlaySlot : public Slot, public TSlotFluentAPI<OverlaySlot> {
    USING_SLOT_FLUENT_API(OverlaySlot)

    virtual void syncYoga(YGNodeRef parentNode, YGNodeRef childNode) override {
        if (!parentNode || !childNode) return;

        SWidget* parentWidget = static_cast<SWidget*>(YGNodeGetContext(parentNode));
        FMargin p = parentWidget ? parentWidget->getPadding() : FMargin(0);

        YGNodeStyleSetPositionType(childNode, YGPositionTypeAbsolute);
        
        // Clear existing absolute positions to prevent state leakage from previous layout passes
        YGNodeStyleSetPosition(childNode, YGEdgeLeft, YGUndefined);
        YGNodeStyleSetPosition(childNode, YGEdgeTop, YGUndefined);
        YGNodeStyleSetPosition(childNode, YGEdgeBottom, YGUndefined);
        YGNodeStyleSetPosition(childNode, YGEdgeRight, YGUndefined);

        // Horizontal mapping
        switch (horizontalAlignment) {
            case HAlign::Left:   YGNodeStyleSetPosition(childNode, YGEdgeLeft, p.Left + Padding.Left); break;
            case HAlign::Center: 
                // Clear explicit positions to let AlignSelf handle centering
                YGNodeStyleSetPosition(childNode, YGEdgeLeft, YGUndefined);
                YGNodeStyleSetPosition(childNode, YGEdgeRight, YGUndefined);
                break; 
            case HAlign::Right:  YGNodeStyleSetPosition(childNode, YGEdgeRight, p.Right + Padding.Right); break;
            case HAlign::Fill: 
                 YGNodeStyleSetPosition(childNode, YGEdgeLeft, p.Left + Padding.Left);
                 YGNodeStyleSetPosition(childNode, YGEdgeRight, p.Right + Padding.Right); 
                 break;
            default: break;
        }

        // Vertical mapping
        switch (verticalAlignment) {
            case VAlign::Top:    YGNodeStyleSetPosition(childNode, YGEdgeTop, p.Top + Padding.Top); break;
            case VAlign::Center: 
                // Clear explicit positions to let AlignSelf handle centering (if cross-axis)
                // Note: For absolute children, Yoga centering on the main axis is trickier.
                // But for most overlays, this is better than forcing it to the top.
                YGNodeStyleSetPosition(childNode, YGEdgeTop, YGUndefined);
                YGNodeStyleSetPosition(childNode, YGEdgeBottom, YGUndefined);
                break;
            case VAlign::Bottom: YGNodeStyleSetPosition(childNode, YGEdgeBottom, p.Bottom + Padding.Bottom); break;
            case VAlign::Fill:
                YGNodeStyleSetPosition(childNode, YGEdgeTop, p.Top + Padding.Top);
                YGNodeStyleSetPosition(childNode, YGEdgeBottom, p.Bottom + Padding.Bottom);
                break;
            default: break;
        }
    }
};

// SOverlay - Stacks children on top of each other with per-child alignment
class SOverlay : public TPanelBase<OverlaySlot> {
public:
    static OverlaySlot Slot() { return OverlaySlot(); }
    
    using TPanelBase::addSlot;

    SOverlay& operator+(const OverlaySlot& slot) {
        TPanelBase::operator<<(OverlaySlot(slot));
        return *this;
    }

    // Modern Operator << for shorthand additions
    template<typename TArg>
    SOverlay& operator<<(TArg&& arg) {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            addSlot(std::forward<TArg>(arg));
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, OverlaySlot>) {
            OverlaySlot slotCopy = std::forward<TArg>(arg);
            TPanelBase::operator<<(std::move(slotCopy));
        }
        return *this;
    }

    OverlaySlot& addSlot(Ref<SWidget> widget) {
        OverlaySlot& slot = TPanelBase::addSlot();
        slot.widget = widget;
        if (widget) {
            addChild(widget);
        }
        return slot;
    }
    
    OverlaySlot& addSlot(Ref<SWidget> widget, HAlign hAlign, VAlign vAlign) {
        OverlaySlot& slot = addSlot(widget);
        slot.horizontalAlignment = hAlign;
        slot.verticalAlignment = vAlign;
        return slot;
    }

    // Clear all slots
    void clearSlots() {
        clear();
    }

    virtual glm::vec2 computeContentSize() const override {
        glm::vec2 maxSize(0, 0);

        for (const auto& slot : m_slots) {
            if (!slot.widget || !slot.widget->participatesInLayout()) continue;

            glm::vec2 childSize = slot.widget->getDesiredSize();
            childSize.x += slot.Padding.horizontal();
            childSize.y += slot.Padding.vertical();
            maxSize.x = std::max(maxSize.x, childSize.x);
            maxSize.y = std::max(maxSize.y, childSize.y);
        }

        return maxSize;
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        
        if (!isArrangingFromYoga()) {
            FMargin parentPadding = getPadding();
            float scale = allottedGeometry.scale();
            FMargin scaledParentPadding = parentPadding * scale;

            glm::vec2 availableSize = allottedGeometry.size() - scaledParentPadding.GetTotalSpace();
            float availableW = std::max(0.0f, availableSize.x);
            float availableH = std::max(0.0f, availableSize.y);

            for (auto& slot : m_slots) {
                if (slot.widget && slot.widget->isVisible()) {
                    FMargin scaledSlotPadding = slot.Padding * scale;
                    glm::vec2 childDesired = slot.widget->getDesiredSize() * scale;

                    glm::vec2 localPos = {
                        scaledParentPadding.Left + scaledSlotPadding.Left,
                        scaledParentPadding.Top + scaledSlotPadding.Top
                    };
                    glm::vec2 finalSize = {
                        availableW - scaledSlotPadding.horizontal(),
                        availableH - scaledSlotPadding.vertical()
                    };
                    finalSize.x = std::max(0.0f, finalSize.x);
                    finalSize.y = std::max(0.0f, finalSize.y);

                    // Horizontal Alignment
                    switch (slot.horizontalAlignment) {
                        case HAlign::Left:
                            finalSize.x = std::min(finalSize.x, childDesired.x);
                            break;
                        case HAlign::Center:
                            finalSize.x = std::min(finalSize.x, childDesired.x);
                            localPos.x += std::floor((availableW - scaledSlotPadding.horizontal() - finalSize.x) / 2.0f);
                            break;
                        case HAlign::Right:
                            finalSize.x = std::min(finalSize.x, childDesired.x);
                            localPos.x += availableW - scaledSlotPadding.Right - finalSize.x;
                            break;
                        case HAlign::Fill:
                            break;
                    }

                    // Vertical Alignment
                    switch (slot.verticalAlignment) {
                        case VAlign::Top:
                            finalSize.y = std::min(finalSize.y, childDesired.y);
                            break;
                        case VAlign::Center:
                            finalSize.y = std::min(finalSize.y, childDesired.y);
                            localPos.y += std::floor((availableH - scaledSlotPadding.vertical() - finalSize.y) / 2.0f);
                            break;
                        case VAlign::Bottom:
                            finalSize.y = std::min(finalSize.y, childDesired.y);
                            localPos.y += availableH - scaledSlotPadding.Bottom - finalSize.y;
                            break;
                        case VAlign::Fill:
                            break;
                    }

                    Geometry childGeo;
                    childGeo.local.localPosition = localPos;
                    childGeo.local.size = finalSize;
                    childGeo.local.scale = scale;

                    childGeo.render.absolutePosition = allottedGeometry.absolutePosition() + localPos;
                    childGeo.render.size = finalSize;
                    childGeo.render.scale = scale;
                    childGeo.render.isValid = true;
                    childGeo.lifecycle = WidgetLifecycle::LayoutValid;

                    slot.widget->arrangeChildren(childGeo);
                }
            }
        }
        
        updateSpatialIndex();
    }

    virtual void onPaint(const PaintContext& context) const override {
        uint32_t slotLayerOffset = 0;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->isVisible()) {
                PaintContext childContext = context;
                childContext.parentGeometry = slot.widget->getAllottedGeometry();
                
                if (context.elementList) {
                    context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + slotLayerOffset);
                }
                
                slot.widget->paint(childContext);
                
                if (context.elementList) {
                    context.elementList->PopLayer();
                }
                
                slotLayerOffset += 10;
            }
        }
    }
};


} // namespace Engivix::UI




