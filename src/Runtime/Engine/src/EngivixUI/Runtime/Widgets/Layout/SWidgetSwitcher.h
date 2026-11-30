#pragma once

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <vector>
#include <functional>

namespace Engivix::UI {

// SWidgetSwitcher - Shows only one child at a time, switching between them
// Similar to Unreal's SWidgetSwitcher
class SWidgetSwitcher : public SPanel {
public:
    // Generic addSlot (Stub for SPanel interface)
    SWidgetSwitcher() {
        UILogger::info("SWidgetSwitcher::SWidgetSwitcher() - START");
        m_dummySlot.Owner = this;
        UILogger::info("SWidgetSwitcher::SWidgetSwitcher() - END");
    }

    // Generic addSlot (Stub for SPanel interface)
    virtual Slot& addSlot() override {
        return m_dummySlot;
    }

    virtual void addChild(Ref<SWidget> widget) override {
        SPanel::addChild(widget);
        if (m_activeIndex < 0) m_activeIndex = 0;
    }

    template<typename TDerived>
    TDerived& addWidget(this TDerived& self, Ref<SWidget> widget) {
        self.addChild(widget);
        return self;
    }

    template<typename TDerived>
    TDerived& operator<<(this TDerived& self, Ref<SWidget> widget) {
        self.addChild(widget);
        return self;
    }

    void removeAt(int index) {
        if (index >= 0 && index < (int)m_children.size()) {
            m_children.erase(m_children.begin() + index);
            if (m_activeIndex >= (int)m_children.size()) {
                m_activeIndex = (int)m_children.size() - 1;
            }
            invalidateLayout();
        }
    }
    
    // C++23 "deducing this" - enables fluent chaining from base class references
    template<typename TDerived>
    TDerived& activeIndex(this TDerived& self, int index) {
        if (index >= 0 && index < (int)self.m_children.size()) {
            if (self.m_activeIndex != index) {
                self.m_activeIndex = index;
                self.invalidateLayout(); // CRITICAL: Force valid/repaint on switch
                if (self.m_onActiveIndexChanged) {
                    self.m_onActiveIndexChanged(self.m_activeIndex);
                }
            }
        }
        return self;
    }
    
    template<typename TDerived>
    TDerived& onActiveIndexChanged(this TDerived& self, std::function<void(int)> callback) {
        self.m_onActiveIndexChanged = callback;
        return self;
    }
    
    int getActiveIndex() const { return m_activeIndex; }
    int getNumChildren() const { return (int)m_children.size(); }
    
    void setActiveChild(Ref<SWidget> widget) {
        for (size_t i = 0; i < m_children.size(); ++i) {
            if (m_children[i] == widget) {
                activeIndex((int)i);
                return;
            }
        }
    }
    
    void next() {
        if (!m_children.empty()) {
            activeIndex((m_activeIndex + 1) % (int)m_children.size());
        }
    }
    
    void previous() {
        if (!m_children.empty()) {
            activeIndex((m_activeIndex - 1 + (int)m_children.size()) % (int)m_children.size());
        }
    }
    
    Ref<SWidget> getActiveWidget() const {
        if (m_activeIndex >= 0 && m_activeIndex < (int)m_children.size()) {
            return m_children[m_activeIndex];
        }
        return nullptr;
    }

    virtual glm::vec2 computeDesiredSize() const override {
        // Return the max size of all children to avoid layout changes
        glm::vec2 maxSize = {0, 0};
        for (const auto& child : m_children) {
            if (!child) continue;
            glm::vec2 childSize = child->computeDesiredSize();
            maxSize.x = std::max(maxSize.x, childSize.x);
            maxSize.y = std::max(maxSize.y, childSize.y);
        }
        return maxSize;
    }

// ... namespace Engivix::UI ...

    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        // The switcher itself should try to fill its container
        YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignStretch);
        YGNodeStyleSetFlexGrow(m_yogaNode, 1.0f);

        // Only the active child should participate and fill the switcher
        auto activeWidget = getActiveWidget();
        for (const auto& child : m_children) {
            if (child) {
                YGNodeRef childNode = child->getYogaNode();
                if (childNode) {
                    if (child == activeWidget) {
                        YGNodeStyleSetDisplay(childNode, YGDisplayFlex);
                        YGNodeStyleSetFlexGrow(childNode, 1.0f);
                        YGNodeStyleSetFlexShrink(childNode, 1.0f);
                        YGNodeStyleSetFlexBasisAuto(childNode); // Prevent collapse
                        YGNodeStyleSetAlignSelf(childNode, YGAlignStretch);
                    } else {
                        YGNodeStyleSetDisplay(childNode, YGDisplayNone);
                    }
                }
            }
        }
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        fixChildParenting();
        m_AllottedGeometry = allottedGeometry;
        
        // Only arrange the active child
        auto activeWidget = getActiveWidget();
        if (activeWidget) {
            activeWidget->arrangeChildren(allottedGeometry);
        }
    }

    virtual void onPaint(const PaintContext& context) const override {
        // Only paint the active child
        auto activeWidget = getActiveWidget();
        if (activeWidget) {
            PaintContext childContext = context;
            childContext.parentGeometry = activeWidget->getGeometry();
            activeWidget->paint(childContext);
        }
    }
    
    virtual void onTick(float deltaTime) override {
        // Only tick the active child
        auto activeWidget = getActiveWidget();
        if (activeWidget) {
            activeWidget->onTick(deltaTime);
        }
    }
    
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        // Only hit test the active child
        auto activeWidget = getActiveWidget();
        if (activeWidget) {
            return activeWidget->hitTestChildren(point);
        }
        return SPanel::hitTestChildren(point);
    }

private:
    // Uses SPanel::m_children
    Slot m_dummySlot;
    int m_activeIndex = -1;
    std::function<void(int)> m_onActiveIndexChanged;
};

} // namespace Engivix::UI




