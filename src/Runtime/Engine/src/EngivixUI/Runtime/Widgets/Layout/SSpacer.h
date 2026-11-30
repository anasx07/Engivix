#pragma once

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"

namespace Engivix::UI {

// Invisible widget that consumes space in layouts
// By default, SSpacer has flexGrow = 1 when added to a slot,
// meaning it will expand to fill available space
class SSpacer : public SLeafWidget {
public:
    SSpacer& size(const glm::vec2& s) {
        m_size = s;
        return *this;
    }
    
    SSpacer& width(float w) {
        m_size.x = w;
        return *this;
    }
    
    SSpacer& height(float h) {
        m_size.y = h;
        return *this;
    }
    
    // If spacer has explicit size, use it; otherwise return small size
    // (flex layouts will expand this based on slot's flexGrow)
    virtual glm::vec2 computeContentSize() const override {
        // Return explicit size if set, otherwise minimal size
        // The actual size will be determined by flex layout
        if (m_size.x > 0 || m_size.y > 0) {
            return m_size;
        }
        return {0.0f, 0.0f};  // Minimal size, but will grow via flexGrow
    }

    virtual void onPaint(const PaintContext& /*context*/) const override {
        // Invisible - no painting
    }

    // SSpacer should not capture mouse events
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
        return nullptr;
    }

private:
    glm::vec2 m_size = {0.0f, 0.0f};
};

} // namespace Engivix::UI




