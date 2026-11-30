#pragma once

#include "EngivixUI/Runtime/Core/Base/TPanelBase.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
// WindowUtils removed to prevent circular dependency
#include "EngivixUI/Runtime/Theming/Style.h"
#include "Core/Geometry/LayoutUtils.h"
#include "SSpacer.h" 
#include <algorithm>
#include <vector>
#include <deque>
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"

namespace Engivix::UI {

// Forward declaration for SBoxPanel
class SBoxPanel;

// ============================================================================
// BoxSlot - Slot data for box panel positioning (defined outside class for template inheritance)
// ============================================================================
struct BoxSlot : public Slot, public TSlotFluentAPI<BoxSlot> {
    USING_SLOT_FLUENT_API(BoxSlot)
    BoxSlot() { horizontalAlignment = HAlign::Fill; verticalAlignment = VAlign::Fill; }
    BoxSlot& setPadding(float uniform) { Padding = FMargin(uniform); return *this; }
    BoxSlot& setPadding(float horizontal, float vertical) { Padding = FMargin(horizontal, vertical); return *this; }
    BoxSlot& setPadding(float left, float top, float right, float bottom) { Padding = FMargin(left, top, right, bottom); return *this; }

    virtual void syncYoga(YGNodeRef parentNode, YGNodeRef childNode) override {
        if (!parentNode || !childNode) return;

        YGNodeStyleSetMargin(childNode, YGEdgeLeft, Padding.Left);
        YGNodeStyleSetMargin(childNode, YGEdgeTop, Padding.Top);
        YGNodeStyleSetMargin(childNode, YGEdgeRight, Padding.Right);
        YGNodeStyleSetMargin(childNode, YGEdgeBottom, Padding.Bottom);

        // Standard BoxPanel slot behavior - flex is usually managed by the panel loop 
        // to handle normalization across siblings. 
        // We'll keep the flex logic in syncYogaStyle for now but move the margin here.
    }
};

class SBoxPanel : public TPanelBase<BoxSlot> {
public:
    enum class EOrientation { Horizontal, Vertical };

    SBoxPanel(EOrientation orientation) : m_orientation(orientation) {}
    
    SBoxPanel& spacing(float s) { 
        if (m_spacing != s) {
            m_spacing = s; 
            invalidateLayout();
        }
        return *this; 
    }

    SBoxPanel& gap(float s) { return spacing(s); }
    
    static BoxSlot Slot() { return BoxSlot(); }
    
    using TPanelBase::addSlot;

    // Override addSlot() to return BoxSlot&
    virtual BoxSlot& addSlot() override {
        return TPanelBase::addSlot();
    }

    // Convenience overload that takes a widget
    BoxSlot& addSlot(Ref<SWidget> widget) {
        BoxSlot& slot = addSlot();
        if (widget) {
            slot.widget = widget;
            if (widget->getFlexGrowHint() > 0.0f) {
                slot.fill(widget->getFlexGrowHint());
            }
            addChild(widget);
        }
        return slot;
    }

    const SBoxPanel& operator+(const BoxSlot& slot) const {
        const_cast<SBoxPanel*>(this)->operator<<(BoxSlot(slot));
        return *this;
    }
    
    template<typename TArg>
    const SBoxPanel& operator<<(TArg&& arg) const {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            const_cast<SBoxPanel*>(this)->addSlot(std::forward<TArg>(arg));
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, BoxSlot>) {
            BoxSlot slotCopy = arg;
            const_cast<SBoxPanel*>(this)->TPanelBase::operator<<(std::move(slotCopy));
        }
        return *this;
    }

    // Clear all slots
    void clearSlots() {
        clear();
    }

    // Insert a slot at a specific index
    BoxSlot& insertSlot(size_t index, Ref<SWidget> widget) {
        auto it = m_slots.emplace(m_slots.begin() + index);
        BoxSlot& slot = *it;
        slot.Owner = this;
        if (widget) {
            slot.widget = widget;
            if (widget->getFlexGrowHint() > 0.0f) {
                slot.fill(widget->getFlexGrowHint());
            }
            addChild(widget);
        }
        return slot;
    }

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        YGNodeStyleSetFlexDirection(m_yogaNode, (m_orientation == EOrientation::Horizontal) ? YGFlexDirectionRow : YGFlexDirectionColumn);
        YGNodeStyleSetGap(m_yogaNode, YGGutterAll, m_spacing);
        YGNodeStyleSetAlignItems(m_yogaNode, YGAlignStretch);

        // Flex-Grow Normalization Phase
        float totalVisibleGrow = 0.0f;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->participatesInLayout()) {
                totalVisibleGrow += slot.flexGrow;
            }
        }

        float normalizationFactor = (totalVisibleGrow > 0.0f && totalVisibleGrow < 1.0f) ? (1.0f / totalVisibleGrow) : 1.0f;

        for (auto& slot : m_slots) {
            if (slot.widget && slot.widget->participatesInLayout()) {
                YGNodeRef childNode = slot.widget->getYogaNode();
                if (!childNode) continue;

                // Call slot sync for shared properties (Margin)
                slot.syncYoga(m_yogaNode, childNode);

                // Parent-Controlled Flex Properties (Normalization logic remains here for context)
                float normalizedGrow = slot.flexGrow * normalizationFactor;
                if (normalizedGrow > 0.0f) {
                    YGNodeStyleSetFlexGrow(childNode, normalizedGrow);
                    YGNodeStyleSetFlexBasis(childNode, 0.0f);
                    YGNodeStyleSetFlexShrink(childNode, 1.0f);
                } else {
                    YGNodeStyleSetFlexGrow(childNode, 0.0f);
                    YGNodeStyleSetFlexShrink(childNode, 0.0f);
                    if (slot.flexBasis >= 0.0f) {
                        YGNodeStyleSetFlexBasis(childNode, slot.flexBasis);
                    } else {
                        YGNodeStyleSetFlexBasisAuto(childNode);
                    }
                }

                if (m_orientation == EOrientation::Horizontal) {
                    switch (slot.verticalAlignment) {
                        case VAlign::Top:    YGNodeStyleSetAlignSelf(childNode, YGAlignFlexStart); break;
                        case VAlign::Center: YGNodeStyleSetAlignSelf(childNode, YGAlignCenter); break;
                        case VAlign::Bottom: YGNodeStyleSetAlignSelf(childNode, YGAlignFlexEnd); break;
                        case VAlign::Fill:   YGNodeStyleSetAlignSelf(childNode, YGAlignStretch); break;
                    }
                } else {
                    switch (slot.horizontalAlignment) {
                        case HAlign::Left:   YGNodeStyleSetAlignSelf(childNode, YGAlignFlexStart); break;
                        case HAlign::Center: YGNodeStyleSetAlignSelf(childNode, YGAlignCenter); break;
                        case HAlign::Right:  YGNodeStyleSetAlignSelf(childNode, YGAlignFlexEnd); break;
                        case HAlign::Fill:   YGNodeStyleSetAlignSelf(childNode, YGAlignStretch); break;
                    }
                }
            }
        }

        FMargin p = getPadding();
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeLeft, p.Left);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeTop, p.Top);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeRight, p.Right);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeBottom, p.Bottom);
    }

    virtual glm::vec2 computeContentSize() const override {
        glm::vec2 size = {0, 0};
        bool isHoriz = (m_orientation == EOrientation::Horizontal);
        
        int visibleCount = 0;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->participatesInLayout()) {
                glm::vec2 childSize = slot.widget->getDesiredSize();
                childSize.x += slot.Padding.horizontal();
                childSize.y += slot.Padding.vertical();

                if (slot.flexBasis >= 0.0f) {
                    if (isHoriz) childSize.x = std::max(childSize.x, slot.flexBasis);
                    else childSize.y = std::max(childSize.y, slot.flexBasis);
                }
                if (slot.minSizeConstraint.x > 0.0f) childSize.x = std::max(childSize.x, slot.minSizeConstraint.x);
                if (slot.minSizeConstraint.y > 0.0f) childSize.y = std::max(childSize.y, slot.minSizeConstraint.y);
                
                if (isHoriz) {
                    size.x += childSize.x;
                    size.y = std::max(size.y, childSize.y);
                    if (visibleCount > 0) size.x += m_spacing;
                } else {
                    size.x = std::max(size.x, childSize.x);
                    size.y += childSize.y;
                    if (visibleCount > 0) size.y += m_spacing;
                }
                visibleCount++;
            }
        }
        const FMargin pad = getPadding();
        size.x += pad.horizontal();
        size.y += pad.vertical();
        return size;
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        
        // Hybrid Layout: If not arranged by Yoga, perform manual box layout
        if (!isArrangingFromYoga()) {
            std::vector<LayoutUtils::FLayoutItemInput> inputs;
            inputs.reserve(m_slots.size());

            float scale = m_geometry.scale();
            float scaledSpacing = m_spacing * scale;
            bool isHoriz = (m_orientation == EOrientation::Horizontal);

            for (size_t i = 0; i < m_slots.size(); ++i) {
                const auto& slot = m_slots[i];
                if (slot.widget && slot.widget->isVisible()) {
                    LayoutUtils::FLayoutItemInput in;
                    in.Index = (int)i;
                    in.FlexGrow = slot.flexGrow;
                    in.FlexShrink = (slot.flexGrow > 0.0f) ? 1.0f : 0.0f;
                    
                    // TECHNICAL NOTE: computeDesiredSize() returns logical units (DPI-independent).
                    // Manual layout (non-Yoga) path operates directly in Physical Pixels
                    // relative to the parent's allotted geometry. We MUST scale the
                    // logical inputs to physical space to avoid squashing on high-DPI.
                    glm::vec2 des = slot.widget->getDesiredSize() * scale;
                    
                    // TECHNICAL NOTE: slot.flexBasis is defined in Logical Units.
                    // If set (>=0), it must be scaled to Physical Pixels for the manual solver.
                    // If flexGrow > 0 and no explicit basis is set, basis is 0 (pure flex distribution like Slate / CSS / Yoga).
                    float usedBasis = 0.0f;
                    if (slot.flexBasis >= 0.0f) {
                        usedBasis = slot.flexBasis * scale;
                    } else if (slot.flexGrow == 0.0f) {
                        usedBasis = isHoriz ? des.x : des.y;
                    }

                    in.Basis = usedBasis;
                    in.DesiredSize = des;
                    in.Padding = slot.Padding * scale;
                    
                    if (isHoriz) {
                        in.AlignMain = (int)slot.horizontalAlignment;
                        in.AlignCross = (int)slot.verticalAlignment;
                    } else {
                        in.AlignMain = (int)slot.verticalAlignment;
                        in.AlignCross = (int)slot.horizontalAlignment;
                    }
                    
                    inputs.push_back(in);
                }
            }

            const FMargin pad = getPadding();
            Geometry contentGeo = m_geometry;
            contentGeo.render.absolutePosition.x += pad.Left * scale;
            contentGeo.render.absolutePosition.y += pad.Top * scale;
            contentGeo.render.size.x = std::max(0.0f, m_geometry.size().x - pad.horizontal() * scale);
            contentGeo.render.size.y = std::max(0.0f, m_geometry.size().y - pad.vertical() * scale);

            auto results = LayoutUtils::solveStackLayout(inputs, contentGeo, scaledSpacing, isHoriz);
            
            for (const auto& res : results) {
                auto child = m_slots[res.Index].widget;
                Geometry childGeo;
                childGeo.render.absolutePosition = { res.Frame.x, res.Frame.y };
                childGeo.render.size = { res.Frame.width, res.Frame.height };
                childGeo.render.scale = scale;
                childGeo.render.isValid = true;
                childGeo.lifecycle = WidgetLifecycle::LayoutValid;
                
                child->arrangeChildren(childGeo);
            }
        }

        updateSpatialIndex();
    }

protected:
    EOrientation m_orientation;
    float m_spacing = 0.0f;
};

} // namespace Engivix::UI
