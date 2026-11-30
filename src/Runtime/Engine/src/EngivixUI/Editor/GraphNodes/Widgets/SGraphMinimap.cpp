#include "SGraphMinimap.h"
#include "SGraphPanel.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include <algorithm>

namespace Engivix::UI {

SGraphMinimap::SGraphMinimap() {
    setTabIndex(-1); // Not focusable usually
}

void SGraphMinimap::onTick(float deltaTime) {
    SLeafWidget::onTick(deltaTime);
    
    auto panel = m_panel.lock();
    if (!panel) return;

    glm::vec2 currentPan = panel->getPanOffset();
    float currentZoom = panel->getZoom();

    if (glm::distance(currentPan, m_lastPanOffset) > 0.001f || std::abs(currentZoom - m_lastZoom) > 0.0001f) {
        m_lastPanOffset = currentPan;
        m_lastZoom = currentZoom;
        invalidateLocalOnly(EInvalidateReason::Paint);
    }
}

void SGraphMinimap::onPaint(const PaintContext& context) const {
    auto panel = m_panel.lock();
    if (!panel) return;

    const auto& geo = getGeometry();
    const auto* render = geo.tryGetRender();
    if (!render) return;

    // 1. Draw Background
    context.renderer.drawRoundedRect(
        {render->absolutePosition.x, render->absolutePosition.y, render->size.x, render->size.y},
        {0.05f, 0.05f, 0.07f, 0.85f},
        4.0f
    );
    context.renderer.drawRoundedRectOutline(
        {render->absolutePosition.x, render->absolutePosition.y, render->size.x, render->size.y},
        {1, 1, 1, 0.15f},
        4.0f, 1.0f
    );

    // 2. Calculate Graph Bounds for scaling
    const auto& nodes = panel->getNodeWidgets();
    if (nodes.empty()) return;

    glm::vec2 min(FLT_MAX), max(-FLT_MAX);
    for (const auto& nodeWidget : nodes) {
        auto node = nodeWidget->getNode();
        if (!node) continue;
        
        glm::vec2 pos = node->position;
        glm::vec2 size = nodeWidget->getDesiredSize();
        
        min = glm::min(min, pos);
        max = glm::max(max, pos + size);
    }

    // Add some padding to bounds
    float boundsPadding = 500.0f;
    min -= boundsPadding;
    max += boundsPadding;

    glm::vec2 graphSize = max - min;
    if (graphSize.x <= 0 || graphSize.y <= 0) return;

    // Scaling factor from Graph Space to Minimap Local Space
    glm::vec2 availableSpace = render->size - m_margin * 2.0f;
    float scale = std::min(availableSpace.x / graphSize.x, availableSpace.y / graphSize.y);
    
    // Offset to center in minimap if it doesn't fill
    glm::vec2 centeringOffset = (availableSpace - graphSize * scale) * 0.5f;
    glm::vec2 minimapOrigin = render->absolutePosition + glm::vec2(m_margin) + centeringOffset;

    auto toMinimap = [&](const glm::vec2& graphPos) -> glm::vec2 {
        return minimapOrigin + (graphPos - min) * scale;
    };

    // 3. Draw Nodes
    for (const auto& nodeWidget : nodes) {
        auto node = nodeWidget->getNode();
        if (!node) continue;

        glm::vec2 mPos = toMinimap(node->position);
        glm::vec2 mSize = nodeWidget->getDesiredSize() * scale;
        
        // Ensure minimum visibility for dots
        mSize = glm::max(mSize, glm::vec2(2.0f));

        glm::vec4 color = {0.4f, 0.4f, 0.45f, 0.6f};
        if (nodeWidget->isSelected()) color = {1.0f, 0.6f, 0.0f, 0.9f};
        
        context.renderer.drawRect({mPos.x, mPos.y, mSize.x, mSize.y}, color);
    }

    // 4. Draw Viewport Rect
    // We need to know what area of graph is visible.
    // Graph Panel's absolute position in screen maps to graph coords:
    const auto& panelGeo = panel->getGeometry();
    const auto* panelRender = panelGeo.tryGetRender();
    if (panelRender) {
        glm::vec2 viewportTopLeft = panel->screenToGraphPos(panelRender->absolutePosition);
        glm::vec2 viewportBottomRight = panel->screenToGraphPos(panelRender->absolutePosition + panelRender->size);
        
        glm::vec2 vMin = toMinimap(viewportTopLeft);
        glm::vec2 vMax = toMinimap(viewportBottomRight);
        
        // Clip viewport rect to minimap bounds
        vMin = glm::max(vMin, render->absolutePosition);
        vMax = glm::min(vMax, render->absolutePosition + render->size);

        if (vMax.x > vMin.x && vMax.y > vMin.y) {
            context.renderer.drawRoundedRectOutline(
                {vMin.x, vMin.y, vMax.x - vMin.x, vMax.y - vMin.y},
                {1.0f, 0.8f, 0.2f, 0.6f},
                0.0f, 1.5f
            );
        }
    }
}

glm::vec2 SGraphMinimap::computeDesiredSize() const {
    return {200, 150};
}

FReply SGraphMinimap::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        m_isPanning = true;
        updatePanning(mouseEvent.position, myGeometry.getRender());
        return FReply::Handled().capture();
    }
    return FReply::Unhandled();
}

void SGraphMinimap::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_isPanning) {
        updatePanning(mouseEvent.position, myGeometry.getRender());
    }
}

FReply SGraphMinimap::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton && m_isPanning) {
        m_isPanning = false;
        return FReply::Handled().release();
    }
    return FReply::Unhandled();
}

void SGraphMinimap::updatePanning(const glm::vec2& mousePos, const RenderGeometry& minimapGeo) {
    auto panel = m_panel.lock();
    if (!panel) return;

    const auto& nodes = panel->getNodeWidgets();
    if (nodes.empty()) return;

    // Recalculate bounds (should ideally be cached)
    glm::vec2 min(FLT_MAX), max(-FLT_MAX);
    for (const auto& nodeWidget : nodes) {
        auto node = nodeWidget->getNode();
        if (node) {
            min = glm::min(min, node->position);
            max = glm::max(max, node->position + nodeWidget->getDesiredSize());
        }
    }
    float boundsPadding = 500.0f;
    min -= boundsPadding;
    max += boundsPadding;
    glm::vec2 graphSize = max - min;

    glm::vec2 availableSpace = minimapGeo.size - m_margin * 2.0f;
    float scale = std::min(availableSpace.x / graphSize.x, availableSpace.y / graphSize.y);
    glm::vec2 centeringOffset = (availableSpace - graphSize * scale) * 0.5f;
    glm::vec2 minimapOrigin = minimapGeo.absolutePosition + glm::vec2(m_margin) + centeringOffset;

    // Relative pos in minimap to graph
    glm::vec2 localPos = (mousePos - minimapOrigin) / scale;
    glm::vec2 targetGraphCenter = min + localPos;

    // we want targetGraphCenter to be at the center of the viewport
    const auto& panelRender = panel->getGeometry().getRender();
    glm::vec2 viewportHalfSize = (panelRender.size / panel->getZoom()) * 0.5f;

    panel->setPanOffset(-(targetGraphCenter - viewportHalfSize));
}

} // namespace Engivix::UI



