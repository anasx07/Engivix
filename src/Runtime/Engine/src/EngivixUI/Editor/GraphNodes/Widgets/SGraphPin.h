#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "GraphNodes/Core/GraphPin.h"

namespace Engivix::UI {

class ENG_UI_EDITOR_API SGraphPin : public SLeafWidget {
public:
    using Ptr = Ref<SGraphPin>;
    
    SGraphPin(GraphPin* pin);
    
    // SWidget overrides
    void onPaint(const PaintContext& context) const override;
    glm::vec2 computeContentSize() const override;
    
    // Interaction
    FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    void onMouseLeave(const FMouseEvent& mouseEvent) override;
    
    // Logic
    GraphPin* getPin() const { return m_pin; }
    glm::vec2 getConnectionPoint() const; // Screen space center
    
protected:
    GraphPin* m_pin = nullptr;
    bool m_isHovered = false;
    float m_pinSize = 12.0f;
};

} // namespace Engivix::UI




