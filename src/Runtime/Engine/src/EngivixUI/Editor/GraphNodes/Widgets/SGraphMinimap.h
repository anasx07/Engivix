#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include <memory>

namespace Engivix::UI {

class SGraphPanel;

/**
 * @brief A minimap widget that provides a scaled-down overview of an SGraphPanel.
 */
class ENG_UI_EDITOR_API SGraphMinimap : public SLeafWidget {
public:
    SGraphMinimap();

    void setPanel(Ref<SGraphPanel> panel) { m_panel = panel; }

    // SWidget overrides
    virtual void onPaint(const PaintContext& context) const override;
    virtual void onTick(float deltaTime) override;
    virtual bool needsTick() const override { return true; }
    virtual glm::vec2 computeDesiredSize() const override;
    
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;

protected:
    glm::vec2 minimapToGraph(const glm::vec2& minimapPos, const RenderGeometry& minimapGeo) const;
    void updatePanning(const glm::vec2& mousePos, const RenderGeometry& minimapGeo);

    WeakRef<SGraphPanel> m_panel;
    float m_margin = 10.0f;
    bool m_isPanning = false;

    // State tracking for dirty check
    mutable glm::vec2 m_lastPanOffset = {0,0};
    mutable float m_lastZoom = 1.0f;
};

} // namespace Engivix::UI




