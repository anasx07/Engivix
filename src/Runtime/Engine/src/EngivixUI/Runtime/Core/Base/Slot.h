#pragma once

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Utilities/UIAssert.h"
#include <memory>
#include <vector>

namespace Engivix::UI {

class SPanel;

// ============================================================================
// Slot - Base Layout Unit with RAII Lifecycle Management
// ============================================================================
struct Slot {
    Ref<SWidget> widget;
    
    // Layout properties
    SPanel* Owner = nullptr;
    HAlign horizontalAlignment = HAlign::Fill;
    VAlign verticalAlignment = VAlign::Fill;
    FMargin Padding;
    
    // Legacy fill weight
    float fillWeight = 0.0f;
    
    // Enhanced Flexbox properties
    float flexGrow = 0.0f;
    float flexShrink = 1.0f;
    float flexBasis = -1.0f;
    
    // Size constraints
    glm::vec2 minSizeConstraint = {0.0f, 0.0f};
    glm::vec2 maxSizeConstraint = {FLT_MAX, FLT_MAX};

    Slot() = default;

    Slot(SPanel* owner) : Owner(owner) {}

    // RAII Destructor: Automatically detaches the widget when the slot is destroyed
    virtual ~Slot() {
        detach();
    }

    // Attach a widget to this slot and the owner panel
    void attach(Ref<SWidget> inWidget);

    // Detach the current widget from this slot and the owner panel
    void detach();

    // Apply slot layout properties to Yoga nodes
    virtual void syncYoga(YGNodeRef parentNode, YGNodeRef childNode) {}
};

// ============================================================================
// TSlotFluentAPI - CRTP Mixin for fluent slot setters
// ============================================================================
template <typename Derived>
struct TSlotFluentAPI {
    Derived& me() { return *static_cast<Derived*>(this); }

    // Declarative support
    Derived& operator[](Ref<SWidget> inWidget) {
        me().attach(inWidget);
        return me();
    }
    
    Derived& content(Ref<SWidget> inWidget) {
        return operator[](inWidget);
    }
    
    // Fluent setters
    Derived& hAlign(HAlign align) { me().horizontalAlignment = align; return me(); }
    Derived& vAlign(VAlign align) { me().verticalAlignment = align; return me(); }
    
    // Padding Setters
    Derived& setPadding(const FMargin& margin) { me().Padding = margin; return me(); }
    Derived& setPadding(float uniform) { me().Padding = FMargin(uniform); return me(); }
    Derived& setPadding(float h, float v) { me().Padding = FMargin(h, v); return me(); }
    Derived& setPadding(float l, float t, float r, float b) { me().Padding = FMargin(l, t, r, b); return me(); }
    // Alias to match other APIs (if not conflicting with member var)
    Derived& padding(const FMargin& m) { me().Padding = m; return me(); }
    Derived& padding(float val) { me().Padding = FMargin(val); return me(); }
    Derived& padding(float h, float v) { me().Padding = FMargin(h, v); return me(); }
    Derived& padding(float l, float t, float r, float b) { me().Padding = FMargin(l, t, r, b); return me(); }

    // Ultra-concise shorthands
    Derived& p(const FMargin& m) { return padding(m); }
    Derived& p(float val) { return padding(val); }
    Derived& p(float h, float v) { return padding(h, v); }
    Derived& p(float l, float t, float r, float b) { return padding(l, t, r, b); }

    // Side-specific padding
    Derived& pL(float val) { me().Padding.Left = val; return me(); }
    Derived& pT(float val) { me().Padding.Top = val; return me(); }
    Derived& pR(float val) { me().Padding.Right = val; return me(); }
    Derived& pB(float val) { me().Padding.Bottom = val; return me(); }
    Derived& pH(float val) { me().Padding.Left = me().Padding.Right = val; return me(); }
    Derived& pV(float val) { me().Padding.Top = me().Padding.Bottom = val; return me(); }

    // Parameterless shorthands (Default values)
    Derived& pL() { return pL(4.0f); }
    Derived& pT() { return pT(8.0f); }
    Derived& pR() { return pR(4.0f); }
    Derived& pB() { return pB(8.0f); }
    Derived& pH() { return pH(4.0f); }
    Derived& pV() { return pV(8.0f); }

    // Margins (Aliases for Padding in this context)
    Derived& m(float val) { return padding(val); }
    Derived& m(float h, float v) { return padding(h, v); }
    Derived& m(float l, float t, float r, float b) { return padding(l, t, r, b); }

    // Side-specific margin aliases
    Derived& mL(float val) { return pL(val); }
    Derived& mT(float val) { return pT(val); }
    Derived& mR(float val) { return pR(val); }
    Derived& mB(float val) { return pB(val); }
    Derived& mH(float val) { return pH(val); }
    Derived& mV(float val) { return pV(val); }
    
    // Legacy fill (maps to flexGrow)
    Derived& fill(float weight = 1.0f) { me().fillWeight = weight; me().flexGrow = weight; return me(); }
    Derived& size(float weight) { return fill(weight); }
    Derived& autoSize() { me().fillWeight = 0.0f; me().flexGrow = 0.0f; me().flexBasis = -1.0f; return me(); }
    Derived& fit() { return autoSize(); }
    
    // Layout Shorthands (Unified Alignment API)
    Derived& center() { me().horizontalAlignment = HAlign::Center; me().verticalAlignment = VAlign::Center; return me(); }
    Derived& fillAll() { me().horizontalAlignment = HAlign::Fill; me().verticalAlignment = VAlign::Fill; return me(); }
    
    // Vertical Shorthands
    Derived& vTop()    { me().verticalAlignment = VAlign::Top; return me(); }
    Derived& vCenter() { me().verticalAlignment = VAlign::Center; return me(); }
    Derived& vBottom() { me().verticalAlignment = VAlign::Bottom; return me(); }
    Derived& vFill()   { me().verticalAlignment = VAlign::Fill; return me(); }
    
    // Horizontal Shorthands
    Derived& hLeft()   { me().horizontalAlignment = HAlign::Left; return me(); }
    Derived& hCenter() { me().horizontalAlignment = HAlign::Center; return me(); }
    Derived& hRight()  { me().horizontalAlignment = HAlign::Right; return me(); }
    Derived& hFill()   { me().horizontalAlignment = HAlign::Fill; return me(); }

    // Legacy/Aliased methods
    Derived& left()   { return hLeft(); }
    Derived& right()  { return hRight(); }
    Derived& top()    { return vTop(); }
    Derived& bottom() { return vBottom(); }
    
    // Width/Height shorthands
    Derived& autoWidth() { me().flexGrow = 0.0f; me().flexShrink = 0.0f; return me(); }
    Derived& autoHeight() { me().flexGrow = 0.0f; me().flexShrink = 0.0f; return me(); }
    Derived& fillWidth() { me().flexGrow = 1.0f; return me(); }
    Derived& fillHeight() { me().flexGrow = 1.0f; return me(); }
    // Derived& fill() { me().flexGrow = 1.0f; me().fillWeight = 1.0f; return me(); } // Already defined above
    
    // Enhanced flex setters
    Derived& flex(float grow, float shrink = 1.0f, float basis = -1.0f) {
        me().flexGrow = grow;
        me().flexShrink = shrink;
        me().flexBasis = basis;
        me().fillWeight = grow; // Keep legacy compatibility
        return me();
    }
    Derived& grow(float g) { me().flexGrow = g; me().fillWeight = g; return me(); }
    Derived& shrink(float s) { me().flexShrink = s; return me(); }
    Derived& basis(float b) { me().flexBasis = b; return me(); }
    
    // Size constraint setters
    Derived& minSize(float w, float h) { me().minSizeConstraint = {w, h}; return me(); }
    Derived& minSize(const glm::vec2& size) { me().minSizeConstraint = size; return me(); }
    Derived& minWidth(float w) { me().minSizeConstraint.x = w; return me(); }
    Derived& minHeight(float h) { me().minSizeConstraint.y = h; return me(); }
    Derived& min(float w, float h) { return minSize(w, h); }
    Derived& min(float uniform) { return minSize(uniform, uniform); }
    
    Derived& maxSize(float w, float h) { me().maxSizeConstraint = {w, h}; return me(); }
    Derived& maxSize(const glm::vec2& size) { me().maxSizeConstraint = size; return me(); }
    Derived& maxWidth(float w) { me().maxSizeConstraint.x = w; return me(); }
    Derived& maxHeight(float h) { me().maxSizeConstraint.y = h; return me(); }
    Derived& max(float w, float h) { return maxSize(w, h); }
    Derived& max(float uniform) { return maxSize(uniform, uniform); }

    // Shorthands for fixed size
    Derived& w(float val) { me().minSizeConstraint.x = val; me().maxSizeConstraint.x = val; me().flexBasis = val; return me(); }
    Derived& h(float val) { me().minSizeConstraint.y = val; me().maxSizeConstraint.y = val; me().flexBasis = val; return me(); }
};

#define USING_SLOT_FLUENT_API(Derived) \
    using TSlotFluentAPI<Derived>::operator[]; \
    using TSlotFluentAPI<Derived>::hAlign; \
    using TSlotFluentAPI<Derived>::vAlign; \
    using TSlotFluentAPI<Derived>::setPadding; \
    using TSlotFluentAPI<Derived>::padding; \
    using TSlotFluentAPI<Derived>::fill; \
    using TSlotFluentAPI<Derived>::autoSize; \
    using TSlotFluentAPI<Derived>::center; \
    using TSlotFluentAPI<Derived>::fillAll; \
    using TSlotFluentAPI<Derived>::vTop; \
    using TSlotFluentAPI<Derived>::vCenter; \
    using TSlotFluentAPI<Derived>::vBottom; \
    using TSlotFluentAPI<Derived>::vFill; \
    using TSlotFluentAPI<Derived>::hLeft; \
    using TSlotFluentAPI<Derived>::hCenter; \
    using TSlotFluentAPI<Derived>::hRight; \
    using TSlotFluentAPI<Derived>::hFill; \
    using TSlotFluentAPI<Derived>::left; \
    using TSlotFluentAPI<Derived>::right; \
    using TSlotFluentAPI<Derived>::top; \
    using TSlotFluentAPI<Derived>::bottom; \
    using TSlotFluentAPI<Derived>::autoWidth; \
    using TSlotFluentAPI<Derived>::autoHeight; \
    using TSlotFluentAPI<Derived>::fit; \
    using TSlotFluentAPI<Derived>::p; \
    using TSlotFluentAPI<Derived>::pL; \
    using TSlotFluentAPI<Derived>::pT; \
    using TSlotFluentAPI<Derived>::pR; \
    using TSlotFluentAPI<Derived>::pB; \
    using TSlotFluentAPI<Derived>::pH; \
    using TSlotFluentAPI<Derived>::pV; \
    using TSlotFluentAPI<Derived>::m; \
    using TSlotFluentAPI<Derived>::mL; \
    using TSlotFluentAPI<Derived>::mT; \
    using TSlotFluentAPI<Derived>::mR; \
    using TSlotFluentAPI<Derived>::mB; \
    using TSlotFluentAPI<Derived>::mH; \
    using TSlotFluentAPI<Derived>::mV; \
    using TSlotFluentAPI<Derived>::fillWidth; \
    using TSlotFluentAPI<Derived>::fillHeight; \
    using TSlotFluentAPI<Derived>::flex; \
    using TSlotFluentAPI<Derived>::grow; \
    using TSlotFluentAPI<Derived>::shrink; \
    using TSlotFluentAPI<Derived>::basis; \
    using TSlotFluentAPI<Derived>::minSize; \
    using TSlotFluentAPI<Derived>::minWidth; \
    using TSlotFluentAPI<Derived>::minHeight; \
    using TSlotFluentAPI<Derived>::maxSize; \
    using TSlotFluentAPI<Derived>::maxWidth; \
    using TSlotFluentAPI<Derived>::maxHeight; \
    using TSlotFluentAPI<Derived>::w; \
    using TSlotFluentAPI<Derived>::h;

} // namespace Engivix::UI
