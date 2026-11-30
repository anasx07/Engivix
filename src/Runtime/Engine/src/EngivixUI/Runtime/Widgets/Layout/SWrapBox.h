#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/TPanelBase.h"

namespace Engivix::UI {

enum class EGridJustification {
    Start, Center, End, SpaceBetween, SpaceAround
};

// ============================================================================
// WrapSlot - Slot data for wrap box positioning (defined outside class for template inheritance)
// ============================================================================
struct WrapSlot : public Slot, public TSlotFluentAPI<WrapSlot> {
    USING_SLOT_FLUENT_API(WrapSlot)
    WrapSlot() { horizontalAlignment = HAlign::Fill; verticalAlignment = VAlign::Fill; }
    WrapSlot& setPadding(float p) { Padding = FMargin(p); return *this; }
    WrapSlot& setPadding(const FMargin& m) { Padding = m; return *this; }
    WrapSlot& fillWidth(float w) { flexGrow = w; return *this; }
};

class ENG_UI_CORE_API SWrapBox : public TPanelBase<WrapSlot> {
public:
    SWrapBox() = default;
    static WrapSlot Slot() { return WrapSlot(); }

    virtual WrapSlot& addSlot() override {
        return TPanelBase::addSlot();
    }

    WrapSlot& addSlot(Ref<SWidget> widget) {
        WrapSlot& slot = addSlot();
        slot.widget = widget;
        if (widget && widget->getFlexGrowHint() > 0.0f) {
            slot.flexGrow = widget->getFlexGrowHint();
        }
        if (widget) addChild(widget);
        return slot;
    }

    SWrapBox& operator+(const WrapSlot& slot) {
        TPanelBase::operator<<(WrapSlot(slot));
        return *this;
    }

    template<typename TArg>
    SWrapBox& operator<<(TArg&& arg) {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            addSlot(std::forward<TArg>(arg));
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, WrapSlot>) {
            WrapSlot slotCopy = std::forward<TArg>(arg);
            TPanelBase::operator<<(std::move(slotCopy));
        }
        return *this;
    }
    
    SWrapBox& spacing(glm::vec2 s) { m_spacing = s; return *this; }
    SWrapBox& spacing(float s) { m_spacing = {s, s}; return *this; }
    SWrapBox& spacing(float x, float y) { m_spacing = {x, y}; return *this; }
    SWrapBox& preferredWidth(float w) { m_preferredWidth = w; return *this; }
    SWrapBox& justification(EGridJustification j) { m_justification = j; return *this; }

    virtual glm::vec2 computeContentSize() const override;
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    virtual void syncYogaStyle() override;
    virtual bool needsTick() const override;

private:
    glm::vec2 m_spacing = {0, 0};
    float m_preferredWidth = 0.0f;
    float m_lastAllottedWidth = 0.0f;
    EGridJustification m_justification = EGridJustification::Start;
};


} // namespace Engivix::UI




