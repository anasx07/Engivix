#pragma once

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <vector>
#include <algorithm>

namespace Engivix::UI {

// Stack panel - children are layered on top of each other (z-order stacking)
class SStackPanel : public SPanel {
public:
    SStackPanel() {
        m_dummySlot.Owner = this;
    }

    // Fluent interface
    SStackPanel& addWidget(Ref<SWidget> widget) {
        addChild(widget);
        return *this;
    }

    SStackPanel& operator<<(Ref<SWidget> widget) {
        addChild(widget);
        return *this;
    }
    
    // SPanel Interface
    virtual Slot& addSlot() override {
        return m_dummySlot;
    }
    
    // Override calculate size
    virtual glm::vec2 computeDesiredSize() const override {
        // Stack panel takes the max size of all children
        glm::vec2 maxSize = {0, 0};
        for (const auto& child : m_children) {
            if (!child) continue;
            glm::vec2 childSize = child->computeDesiredSize();
            maxSize.x = std::max(maxSize.x, childSize.x);
            maxSize.y = std::max(maxSize.y, childSize.y);
        }
        return maxSize;
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_AllottedGeometry = allottedGeometry;
        
        // All children get the full geometry
        for (auto& child : m_children) {
            if (child) {
                child->arrangeChildren(allottedGeometry);
            }
        }
    }
    
    // Inherit onPaint and onTick from SPanel
private:
    Slot m_dummySlot;
};

} // namespace Engivix::UI




