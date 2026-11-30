#include "SConstraintCanvas.h"
#include "EngivixUI/Runtime/Managers/LayoutResolver.h"

namespace Engivix::UI {

void SConstraintCanvas::onArrangeChildren(const Geometry& allottedGeometry) {
    m_geometry = allottedGeometry;
    m_canvasGeometry = allottedGeometry; // Store for paint

    if (!allottedGeometry.isRenderValid()) {
        return;
    }

    const auto& parentRender = allottedGeometry.getRender();
    glm::vec2 parentSize = parentRender.size;
    
    for (auto& child : m_children) {
        if (!child || !child->isVisible()) continue;
        
        // Use LayoutResolver to calculate layout
        auto result = LayoutResolver::resolve(child->constraints(), parentSize, child->getDesiredSize());
        auto pivotIt = m_childPivots.find(child.get());
        if (pivotIt != m_childPivots.end()) {
            result.position.x -= pivotIt->second.x * result.size.x;
            result.position.y -= pivotIt->second.y * result.size.y;
        }
        
        // Arrange
        Geometry childGeo;
        // Phase 1: Local geometry
        childGeo.local.localPosition = result.position;
        childGeo.local.size = result.size;
        childGeo.local.scale = parentRender.scale;

        // Phase 2: Compute render geometry (absolute coordinates)
        childGeo.render.absolutePosition = parentRender.absolutePosition + result.position;
        childGeo.render.size = result.size;
        childGeo.render.scale = parentRender.scale;
        childGeo.render.isValid = true;
        childGeo.lifecycle = WidgetLifecycle::LayoutValid;

        child->arrangeChildren(childGeo);
    }
}

glm::vec2 SConstraintCanvas::computeContentSize() const {
    // Canvas doesn't enforce size from children typically, 
    // but useful to return max bounds?
    return {100, 100};
}

void SConstraintCanvas::onPaint(const PaintContext& context) const {
    const auto& geo = m_canvasGeometry;
    if (!geo.isRenderValid()) return;

    // Draw children
    for (const auto& child : m_children) {
        if (child && child->isVisible()) {
            PaintContext childContext = context;
            childContext.parentGeometry = child->getGeometry();
            child->paint(childContext);
        }
    }
}

} // namespace Engivix::UI
