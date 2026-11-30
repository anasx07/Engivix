#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SWidget.h"

namespace Engivix::UI {

class ENG_UI_CORE_API SLeafWidget : public SWidget {
public:
    // Leaf widgets have no children to arrange
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        m_geometry.lifecycle = WidgetLifecycle::LayoutValid;
        // No children
    }
    
    // Leaf widgets must implement computeContentSize and onPaint
    virtual glm::vec2 computeContentSize() const override { return {0,0}; }

};

} // namespace Engivix::UI




