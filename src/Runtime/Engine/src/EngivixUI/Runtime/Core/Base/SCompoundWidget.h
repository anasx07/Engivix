#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Base/Slot.h"

namespace Engivix::UI {


class ENG_UI_CORE_API SCompoundWidget : public SWidget {
public:
    // ============================================================================
    // CompoundSlot - Specialized Slot for Single-Child Widgets
    // ============================================================================
    struct CompoundSlot : public Slot {
        SWidget* OwnerWidget = nullptr;
        
        CompoundSlot(SWidget* owner) : OwnerWidget(owner) {
            Owner = nullptr; 
        }

        // RAII Lifecycle Management
        virtual ~CompoundSlot() {
            if (widget) {
                // Determine if we are being destroyed or just clearing
                // If SCompoundWidget is destroyed, we must direct-detach.
                widget->onDetached();
                widget->clearParentDirectly();
            }
        }

        void attach(Ref<SWidget> content) {
            if (widget == content) return;
            
            // Detach existing
            if (widget) {
                widget->onDetached();
                widget->clearParentDirectly(); 
            }
            
            widget = content;
            
            // Attach new
            if (widget && OwnerWidget) {
                widget->setParent(OwnerWidget);
            }
        }

        void operator[](Ref<SWidget> content) {
             attach(content);
        }

        virtual void syncYoga(YGNodeRef parentNode, YGNodeRef childNode) override {
            if (!parentNode || !childNode) return;

            // CompoundWidget should wrap its child and apply alignment/padding
            YGNodeStyleSetPadding(parentNode, YGEdgeLeft, Padding.Left);
            YGNodeStyleSetPadding(parentNode, YGEdgeTop, Padding.Top);
            YGNodeStyleSetPadding(parentNode, YGEdgeRight, Padding.Right);
            YGNodeStyleSetPadding(parentNode, YGEdgeBottom, Padding.Bottom);

            // CompoundWidget uses Column layout for single child
            YGNodeStyleSetFlexDirection(parentNode, YGFlexDirectionColumn);

            // Horizontal (Cross-Axis in Column layout) - Use alignItems on parent
            switch (horizontalAlignment) {
                case HAlign::Left:   YGNodeStyleSetAlignItems(parentNode, YGAlignFlexStart); break;
                case HAlign::Center: YGNodeStyleSetAlignItems(parentNode, YGAlignCenter); break;
                case HAlign::Right:  YGNodeStyleSetAlignItems(parentNode, YGAlignFlexEnd); break;
                case HAlign::Fill:   YGNodeStyleSetAlignItems(parentNode, YGAlignStretch); break;
            }

            // Vertical (Main-Axis in Column layout) - Use justifyContent for positioning, flexGrow for fill
            switch (verticalAlignment) {
                case VAlign::Top:    YGNodeStyleSetJustifyContent(parentNode, YGJustifyFlexStart); break;
                case VAlign::Center: YGNodeStyleSetJustifyContent(parentNode, YGJustifyCenter); break;
                case VAlign::Bottom: YGNodeStyleSetJustifyContent(parentNode, YGJustifyFlexEnd); break;
                case VAlign::Fill:
                    YGNodeStyleSetJustifyContent(parentNode, YGJustifyFlexStart);
                    if (widget) {
                        YGNodeStyleSetFlexGrow(childNode, 1.0f);
                        YGNodeStyleSetFlexBasisAuto(childNode);
                        YGNodeStyleSetFlexShrink(childNode, 0.0f);
                    }
                    break;
            }

            if (verticalAlignment != VAlign::Fill && widget) {
                if (widget->getFlexGrowHint() > 0.0f) {
                     YGNodeStyleSetFlexGrow(childNode, widget->getFlexGrowHint());
                     YGNodeStyleSetFlexBasisAuto(childNode);
                } else {
                     YGNodeStyleSetFlexGrow(childNode, 0.0f);
                     YGNodeStyleSetFlexBasisAuto(childNode);
                }
                YGNodeStyleSetFlexShrink(childNode, 0.0f);
            }

            // Cross-axis alignment override on child (for horizontal)
            switch (horizontalAlignment) {
                case HAlign::Fill:
                    YGNodeStyleSetAlignSelf(childNode, YGAlignStretch);
                    break;
                case HAlign::Left:
                case HAlign::Center:
                case HAlign::Right:
                    YGNodeStyleSetAlignSelf(childNode, YGAlignAuto);
                    break;
            }
        }
    };

    SCompoundWidget() 
        : m_slot(this)
        , m_content(m_slot.widget)
        , m_hAlign(m_slot.horizontalAlignment)
        , m_vAlign(m_slot.verticalAlignment) 
    {}

    //=========================================================================
    // Destructor - Managed by CompoundSlot RAII
    //=========================================================================
    virtual ~SCompoundWidget() = default;

    //=========================================================================
    // Check Content - C++23 "deducing this" for fluent chaining in derived classes
    //=========================================================================
    template<typename TDerived>
    TDerived& setContentImpl(this TDerived& self, Ref<SWidget> content) {
        // Direct self-assignment check
        if (self.m_slot.widget == content) return self;

        //=====================================================================
        // Cycle Detection
        //=====================================================================
        if (content && self.hasAncestor(content.get())) {
            UILogger::error("CRITICAL: Widget hierarchy cycle detected during SCompoundWidget::setContent! Rejecting widget to prevent stack overflow.");
            return self;
        }

        self.m_slot.attach(content);

        // Immediately arrange if we are already valid
        if (self.m_geometry.isRenderValid() && self.m_geometry.size().x > 0.0f && self.m_geometry.size().y > 0.0f && self.m_slot.widget) {
            self.arrangeChild(self.m_slot.widget);
        }
        
        self.invalidateLayout();
        return self;
    }

    //=========================================================================
    // Virtual override so calls through base pointers/shared_ptrs dispatch correctly.
    // The C++23 deducing-this template above does NOT override virtual functions.
    //=========================================================================
    virtual SWidget& setContent(Ref<SWidget> content) override {
        return setContentImpl(content);
    }

    // Proxy Alignment to mixin - C++23 "deducing this" for fluent chaining in derived classes
    template<typename TDerived>
    TDerived& hAlign(this TDerived& self, HAlign align) { 
        self.m_slot.horizontalAlignment = align; 
        self.invalidateLayout(); 
        return self; 
    }
    
    template<typename TDerived>
    TDerived& vAlign(this TDerived& self, VAlign align) { 
        self.m_slot.verticalAlignment = align; 
        self.invalidateLayout(); 
        return self; 
    }
    
    template<typename TDerived>
    TDerived& padding(this TDerived& self, const FMargin& m) { 
        self.m_slot.Padding = m; 
        self.SWidget::padding(m); // Sync with base style system
        self.invalidateLayout(); 
        return self; 
    }
    
    template<typename TDerived>
    TDerived& padding(this TDerived& self, float uniform) { return self.padding(FMargin(uniform)); }
    
    template<typename TDerived>
    TDerived& padding(this TDerived& self, float h, float v) { return self.padding(FMargin(h, v)); }
    
    template<typename TDerived>
    TDerived& padding(this TDerived& self, float l, float t, float r, float b) { return self.padding(FMargin(l, t, r, b)); }


    // Shorthands
    SCompoundWidget& hCenter() { return hAlign(HAlign::Center); }
    SCompoundWidget& hLeft()   { return hAlign(HAlign::Left); }
    SCompoundWidget& hRight()  { return hAlign(HAlign::Right); }
    SCompoundWidget& hFill()   { return hAlign(HAlign::Fill); }

    SCompoundWidget& vCenter() { return vAlign(VAlign::Center); }
    SCompoundWidget& vTop()    { return vAlign(VAlign::Top); }
    SCompoundWidget& vBottom() { return vAlign(VAlign::Bottom); }
    SCompoundWidget& vFill()   { return vAlign(VAlign::Fill); }

    SCompoundWidget& center() { return hCenter().vCenter(); }
    SCompoundWidget& fill()   { return hFill().vFill(); }
    void setHAlign(HAlign align) { m_slot.horizontalAlignment = align; invalidateLayout(); }
    void setVAlign(VAlign align) { m_slot.verticalAlignment = align; invalidateLayout(); }
    void setPadding(const FMargin& m) { 
        m_slot.Padding = m; 
        SWidget::padding(m);
        invalidateLayout(); 
    }
    



    // Declarative support - C++23 "deducing this" for fluent chaining in derived classes
    template<typename TDerived>
    TDerived& operator[](this TDerived& self, Ref<SWidget> content) {
        self.setContent(content);
        return self;
    }

    // Default content size is the child's desired size
    virtual glm::vec2 computeContentSize() const override {
        if (m_slot.widget && m_slot.widget->isVisible()) {
            return m_slot.widget->getDesiredSize();
        }
        return {0, 0}; 
    }


    // Ensure content is parented correctly when we are attached to the tree
    virtual void onAttached() override {
        SWidget::onAttached();
        if (m_slot.widget) {
            if (m_slot.widget->getParent().get() != this) {
                m_slot.widget->setParent(this);
            }
        }
    }

    virtual void onTick(float deltaTime) override {
        if (m_slot.widget && m_slot.widget->isVisible()) {
            m_slot.widget->tick(deltaTime);
        }
    }

    //=========================================================================
    // Subtree Tick Propagation
    //=========================================================================
    virtual bool needsTick() const override {
        if (SWidget::needsTick()) return true;
        if (m_slot.widget && m_slot.widget->isVisible() && m_slot.widget->needsTick()) {
            return true;
        }
        return false;
    }

    // Default arrangement passes full geometry to child, respecting alignment and padding
    virtual void syncYogaStyle() override {
        if (!m_yogaNode || !m_slot.widget) return;

        YGNodeRef childNode = m_slot.widget->getYogaNode();
        if (!childNode) return;

        m_slot.syncYoga(m_yogaNode, childNode);
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        m_geometry.lifecycle = WidgetLifecycle::LayoutValid;
        
        // Hybrid Layout: If not arranged by Yoga (e.g. manual grid/splitter), 
        // we MUST recurse manually to propagate geometry to children.
        // CRITICAL: If we ARE in Yoga mode, we skip this to prevent overwriting results!
        if (!isArrangingFromYoga()) {
            arrangeChild(m_slot.widget);
        }
    }

    // Default paint paints child
    virtual void onPaint(const PaintContext& context) const override {
        if (m_slot.widget && m_slot.widget->isVisible()) {
            PaintContext childContext = context;
            childContext.parentGeometry = m_slot.widget->getGeometry();
            m_slot.widget->paint(childContext);
        }
    }

    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override {
        if (m_slot.widget && m_slot.widget->isVisible()) {
            FReply contentReply = m_slot.widget->onMouseScroll(m_slot.widget->getGeometry(), scrollEvent);
            if (contentReply.isHandled) {
                return contentReply;
            }
        }
        return FReply::Unhandled();
    }

    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        EVisibility v = getVisibility();
        if (v == EVisibility::Collapsed || v == EVisibility::Hidden || v == EVisibility::HitTestInvisible) return nullptr;
        
        if (isClippedToBounds() && !containsPoint(point)) {
            return nullptr;
        }

        if (m_slot.widget) {
            auto result = m_slot.widget->hitTestChildren(point);
            if (result) return result;
        }

        if (v == EVisibility::SelfHitTestInvisible) return nullptr;

        return SWidget::hitTestChildren(point);
    }

    virtual void onVisitChildren(std::function<void(Ref<SWidget>)> visitor) override {
        if (m_slot.widget) visitor(m_slot.widget);
    }

    // Slot Access
    CompoundSlot& getSlot() { return m_slot; }
    const CompoundSlot& getSlot() const { return m_slot; }

protected:
    CompoundSlot m_slot;

    // Legacy Compatibility References 
    // (These allow legacy subclasses like SBox/SBorder to work without refactoring)
    Ref<SWidget>& m_content;
    HAlign& m_hAlign;
    VAlign& m_vAlign;

    // Helper to arrange a single child widget with proper two-phase geometry and padding
    void arrangeChild(Ref<SWidget> child) {
        if (!child) return;

        // Calculate area inside padding
        glm::vec2 paddedInfo = m_geometry.size() - m_slot.Padding.GetTotalSpace();
        float availableW = std::max(0.0f, paddedInfo.x);
        float availableH = std::max(0.0f, paddedInfo.y);

        // Phase 1: Compute local geometry (relative to parent)
        float scaleVal = m_geometry.scale();
        glm::vec2 childDesired = child->getDesiredSize() * scaleVal;
        
        glm::vec2 localPos = {m_slot.Padding.Left, m_slot.Padding.Top}; // Start at padding offset
        glm::vec2 finalSize = {availableW, availableH};
        
        // Horizontal Alignment
        switch (m_slot.horizontalAlignment) {
            case HAlign::Left:
                finalSize.x = childDesired.x;
                break;
            case HAlign::Center:
                localPos.x += std::floor((availableW - childDesired.x) / 2.0f);
                finalSize.x = childDesired.x;
                break;
            case HAlign::Right:
                localPos.x += availableW - childDesired.x;
                finalSize.x = childDesired.x;
                break;
            case HAlign::Fill:
                // Already full size
                break;
        }

        // Vertical Alignment
        switch (m_slot.verticalAlignment) {
            case VAlign::Top:
                finalSize.y = childDesired.y;
                break;
            case VAlign::Center:
                localPos.y += std::floor((availableH - childDesired.y) / 2.0f);
                finalSize.y = childDesired.y;
                break;
            case VAlign::Bottom:
                localPos.y += availableH - childDesired.y;
                finalSize.y = childDesired.y;
                break;
            case VAlign::Fill:
                // Already full size
                break;
        }

        // Create child's combined geometry
        Geometry childGeo;
        childGeo.local.localPosition = localPos;
        childGeo.local.size = finalSize;
        childGeo.local.scale = m_geometry.scale();

        // Phase 2: Compute render geometry (absolute coordinates)
        childGeo.render.absolutePosition = m_geometry.absolutePosition() + localPos;
        childGeo.render.size = finalSize;
        childGeo.render.scale = m_geometry.scale(); 
        childGeo.render.isValid = true;
        childGeo.lifecycle = WidgetLifecycle::LayoutValid;

        // Arrange the child with its new geometry
        child->arrangeChildren(childGeo);
    }

public:
    virtual void replaceChild(Ref<SWidget> oldChild, Ref<SWidget> newChild) {
        if (m_slot.widget == oldChild) {
            setContent(newChild);
        }
    }

    Ref<SWidget> getContentWidget() const { return m_slot.widget; }

    virtual void onRemoveChild(Ref<SWidget> child) override {
        if (m_slot.widget == child) {
            setContent(nullptr);
        }
    }
};

} // namespace Engivix::UI




