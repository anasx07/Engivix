#pragma once

#include "Engivix/Core.h"

#include <iostream>
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "Input/CursorManager.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h" // Needed for Theme default (can be optional if styles passed)
#include "EngivixUI/Runtime/Theming/Theme.h"
#include <vector>
#include <deque>
#include <algorithm>
#include <numeric>

namespace Engivix::UI {

enum class ESplitDirection { Horizontal, Vertical };

class ENG_UI_CORE_API SSplitter : public SPanel {
public:
    // Derives from Slot to enable covariant return types in SSplitter::addSlot
    struct SplitterSlot : public Slot, public TSlotFluentAPI<SplitterSlot> {
        USING_SLOT_FLUENT_API(SplitterSlot)
        bool resizable = true;        // If false, adjacent splitter is disabled?

        SplitterSlot() {
            flexGrow = 1.0f; // Default weight
            minSizeConstraint = {20.0f, 20.0f}; // Default min size
        }
    };

    SSplitter() {
        // Defaults
        m_style.SplitterSize = 4.0f;
        m_style.SplitterColor = {0.2f, 0.2f, 0.2f, 1.0f};
        m_style.SplitterHoverColor = {0.3f, 0.3f, 0.3f, 1.0f};
        m_style.SplitterDragColor = {0.4f, 0.4f, 0.8f, 1.0f};
        m_style.HitPadding = 5.0f;
        
        // Try to load from theme if available
        if (auto* s = UIApplication::currentTheme().getStyle<FSplitterStyle>("Splitter")) {
            m_style = *s;
        }

        setFocusable(true);
    }

    // --- Configuration ---
    using FOnSplitterResized = std::function<void(float)>;
    SSplitter& onSplitterResized(FOnSplitterResized callback) { m_onSplitterResized = callback; return *this; }
    SSplitter& orientation(ESplitDirection dir) { m_direction = dir; return *this; }
    SSplitter& style(const FSplitterStyle& s) { m_style = s; return *this; }
    
    // Fill available space - sets flexGrow on the splitter itself
    SSplitter& fill() {
        if (m_yogaNode) {
            YGNodeStyleSetFlexGrow(m_yogaNode, 1.0f);
            YGNodeStyleSetFlexBasis(m_yogaNode, 0.0f);
            YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignStretch);
        }
        return *this;
    }

    // --- Slots ---
    static SplitterSlot Slot() { return SplitterSlot(); }
    static SplitterSlot sSlot() { return SplitterSlot(); }

    // Generic override
    virtual SplitterSlot& addSlot() override {
        m_slots.push_back(SplitterSlot());
        m_slots.back().Owner = this;
        return m_slots.back();
    }

    const std::deque<SplitterSlot>& getSlots() const { return m_slots; }
    
    // Non-const accessor by index
    SplitterSlot& getRefSlot(size_t index) {
        if (index < m_slots.size()) return m_slots[index];
        throw std::out_of_range("Splitter slot index out of range");
    }

    SplitterSlot& addSlot(Ref<SWidget> widget) {
        m_slots.push_back(SplitterSlot());
        SplitterSlot& slot = m_slots.back();
        slot.Owner = this;
        slot.widget = widget;
        if (widget) addChild(widget);
        return slot;
    }

    void addSlot(const SplitterSlot& slot) {
        m_slots.push_back(slot);
        if (slot.widget) addChild(slot.widget);
    }
    
    SSplitter& operator+(const SplitterSlot& slot) {
        m_slots.push_back(slot);
        if (slot.widget) addChild(slot.widget);
        return *this;
    }

    // Modern Operator << for shorthand additions
    template<typename TDerived>
    TDerived& addWidget(this TDerived& self, Ref<SWidget> widget) {
        self.addSlot(widget);
        return self;
    }

    template<typename TDerived, typename TArg>
    TDerived& operator<<(this TDerived& self, TArg&& arg) {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            self.addSlot(std::forward<TArg>(arg));
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, SplitterSlot>) {
            // Capture widget pointer BEFORE moving the slot
            auto widget = arg.widget;
            self.m_slots.push_back(std::forward<TArg>(arg));
            if (widget) self.addChild(widget);
        }
        return self;
    }

    // --- Cursor Decoupling ---
    virtual ECursorType onCursorQuery() const override {
        if (m_hoveredHandleIndex != -1 || m_draggedHandleIndex != -1) {
            return (m_direction == ESplitDirection::Horizontal)
                ? ECursorType::ResizeHorizontal
                : ECursorType::ResizeVertical;
        }
        return ECursorType::None;
    }

    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;
    virtual glm::vec2 computeDesiredSize() const override;
    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        // Splitters always fill their parent container.
        // This is the correct default: a splitter placed inside any layout
        // (VBox, HBox, another Splitter) should always grow to fill the
        // available space, just like a fill() slot would.
        YGNodeStyleSetFlexGrow(m_yogaNode, 1.0f);
        YGNodeStyleSetFlexBasis(m_yogaNode, 0.0f);
        YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignStretch);

        YGNodeStyleSetFlexDirection(m_yogaNode, m_direction == ESplitDirection::Horizontal ? YGFlexDirectionRow : YGFlexDirectionColumn);
        
        // Industry Standard: Splitters always stretch children in the cross-axis
        YGNodeStyleSetAlignItems(m_yogaNode, YGAlignStretch);

        // Splitter handle spacing
        YGNodeStyleSetGap(m_yogaNode, YGGutterAll, m_style.SplitterSize);

        // Flex-Grow Normalization Phase
        // TECHNICAL NOTE: Yoga (and standard Flexbox) behavior is that if the sum of 
        // flexGrow values in a container is less than 1.0, Yoga only allocates that 
        // specific fraction of the available free space, leaving the rest empty.
        // In a splitter, we usually want the visible segments to always occupy 100% 
        // of the container even if some siblings are Collapsed. We normalize here 
        // to ensure the visible 'segment ratios' are preserved while filling the gap.
        float totalVisibleGrow = 0.0f;
        for (const auto& slot : m_slots) {
            if (slot.widget && slot.widget->participatesInLayout()) {
                totalVisibleGrow += slot.flexGrow;
            }
        }

        // If total grow is positive but less than 1.0 (due to hidden siblings),
        // we normalize them so they always sum to at least 1.0.
        float normalizationFactor = (totalVisibleGrow > 0.0f && totalVisibleGrow < 1.0f) ? (1.0f / totalVisibleGrow) : 1.0f;

        for (const auto& slot : m_slots) {
            if (slot.widget) {
                YGNodeRef childNode = slot.widget->getYogaNode();
                if (childNode) {
                    bool isVisible = slot.widget->participatesInLayout();
                    float normalizedGrow = isVisible ? (slot.flexGrow * normalizationFactor) : 0.0f;

                    YGNodeStyleSetFlexGrow(childNode, normalizedGrow);
                    
                    if (slot.flexBasis >= 0.0f) {
                        YGNodeStyleSetFlexBasis(childNode, slot.flexBasis);
                    } else if (normalizedGrow > 0.0f) {
                        YGNodeStyleSetFlexBasis(childNode, 0.0f);
                    } else {
                        YGNodeStyleSetFlexBasisAuto(childNode);
                    }

                    YGNodeStyleSetFlexShrink(childNode, 0.0f);
                    
                    if (m_direction == ESplitDirection::Horizontal) {
                        YGNodeStyleSetMinWidth(childNode, slot.minSizeConstraint.x);
                    } else {
                        YGNodeStyleSetMinHeight(childNode, slot.minSizeConstraint.y);
                    }
                }
            }
        }
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    virtual void onPaint(const PaintContext& context) const override;
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseCaptureLost() override;
    virtual void onDrag(const glm::vec2& mousePos) override;
    
    float getTotalCoefficient() const;

private:
    ESplitDirection m_direction = ESplitDirection::Horizontal;
    // Use deque instead of vector for slot reference stability
    std::deque<SplitterSlot> m_slots;
    FSplitterStyle m_style;

    // Layout State
    std::vector<glm::vec4> m_handleRects;
    int m_hoveredHandleIndex = -1;
    int m_draggedHandleIndex = -1;
    
    // Drag State
    float m_dragStartMousePos = 0.0f;
    float m_dragStartLeftCoeff = 0.0f;
    float m_dragStartRightCoeff = 0.0f;
    FOnSplitterResized m_onSplitterResized = nullptr;
};

} // namespace Engivix::UI
