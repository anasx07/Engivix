#include "SGraphPanel.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/CursorManager.h"

#include "SGraphConnection.h"
#include "EngivixUI/Runtime/Core/Geometry/YogaSolver.h"
#include "Undo/UndoStack.h"
#include "GraphNodes/Commands/GraphCommands.h"
#include "GraphNodes/Core/GraphNode.h"
#include "GraphNodes/Core/GraphPin.h"
#include "GraphNodes/Core/GraphClipboard.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SColorPicker.h"
#include "Widgets/Input/SColorBlock.h"
#include "Widgets/Input/SCheckbox.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Input.h"
#include "Engivix/Core/GraphNodeRegistry.h"
#include <queue>
#include <limits>
#include <algorithm>
#include <unordered_set>

namespace Engivix::UI {

SGraphPanel::SGraphPanel() {
    m_dummySlot.Owner = this;
    m_zoom = 1.0f;
    m_panOffset = {0.0f, 0.0f};
    m_showGrid = true;
    m_gridSpacing = 25.0f;
    m_bSnapToGrid = true;
}

void SGraphPanel::setGraph(Ref<Graph> graph) {
    m_graph = graph;
    syncNodeWidgets();
}

void SGraphPanel::syncNodeWidgets() {
    if (!m_graph) {
        m_nodeWidgets.clear();
        m_pinWidgetMap.clear();
        clear();
        return;
    }

    const auto& nodes = m_graph->getNodes();
    bool bChanged = false;

    // 1. Remove widgets for nodes that no longer exist in the graph
    auto it = m_nodeWidgets.begin();
    while (it != m_nodeWidgets.end()) {
        auto& widget = *it;
        bool exists = false;
        for (const auto& node : nodes) {
            if (node == widget->getNode()) {
                exists = true;
                break;
            }
        }

        if (!exists) {
            // Remove from selection if it was selected
            auto selIt = std::find(m_selectedNodes.begin(), m_selectedNodes.end(), widget);
            if (selIt != m_selectedNodes.end()) m_selectedNodes.erase(selIt);

            removeChild(widget);
            it = m_nodeWidgets.erase(it);
            bChanged = true;
        } else {
            ++it;
        }
    }

    // 2. Add widgets for new nodes
    for (const auto& node : nodes) {
        bool hasWidget = false;
        for (auto& widget : m_nodeWidgets) {
            if (widget->getNode() == node) {
                hasWidget = true;
                break;
            }
        }

        if (!hasWidget) {
            auto nodeWidget = CreateRef<SGraphNode>(node);
            nodeWidget->setStringPinDefaultValueWidgetFactory(m_stringPinDefaultValueWidgetFactory);
            nodeWidget->onNodeChanged = [this]() { if (m_onGraphChanged) m_onGraphChanged(); };
            nodeWidget->positionAbsolute();
            m_nodeWidgets.push_back(nodeWidget);
            addChild(nodeWidget);
            bChanged = true;
        }
    }
    
    // 3. Update pin widget cache for fast rendering
    m_pinWidgetMap.clear();
    
    // Recursive helper to find SGraphPin inside nested containers (Box wrapping)
    std::function<Ref<SGraphPin>(Ref<SWidget>)> findPinInWidget;
    findPinInWidget = [&](Ref<SWidget> widget) -> Ref<SGraphPin> {
        if (!widget) return nullptr;
        auto pin = dynamic_pointer_cast<SGraphPin>(widget);
        if (pin) return pin;
        auto panel = dynamic_pointer_cast<SPanel>(widget);
        if (panel) {
            for (auto& c : panel->getChildren()) {
                auto found = findPinInWidget(c);
                if (found) return found;
            }
        }
        auto compound = dynamic_pointer_cast<SCompoundWidget>(widget);
        if (compound && compound->getContentWidget()) {
            return findPinInWidget(compound->getContentWidget());
        }
        return nullptr;
    };
    
    for (auto& nodeWidget : m_nodeWidgets) {
        if (nodeWidget->getNode() && nodeWidget->getNode()->isReroute) {
            std::function<void(Ref<SWidget>)> findAllPins;
            findAllPins = [&](Ref<SWidget> widget) {
                if (!widget) return;
                auto pin = dynamic_pointer_cast<SGraphPin>(widget);
                if (pin && pin->getPin()) {
                    m_pinWidgetMap[pin->getPin()->id] = pin;
                }
                auto panel = dynamic_pointer_cast<SPanel>(widget);
                if (panel) {
                    for (auto& c : panel->getChildren()) {
                        findAllPins(c);
                    }
                }
                auto compound = dynamic_pointer_cast<SCompoundWidget>(widget);
                if (compound && compound->getContentWidget()) {
                    findAllPins(compound->getContentWidget());
                }
            };
            findAllPins(nodeWidget);
        } else {
            auto populateMapFromBox = [&](Ref<SVerticalBox> box) {
                if (!box) return;
                for (auto& child : box->getChildren()) {
                    auto row = dynamic_pointer_cast<SPanel>(child);
                    if (row) {
                        for (auto& rowChild : row->getChildren()) {
                            auto pin = findPinInWidget(rowChild);
                            if (pin && pin->getPin()) {
                                m_pinWidgetMap[pin->getPin()->id] = pin;
                            }
                        }
                    }
                }
            };
            populateMapFromBox(nodeWidget->m_inputBox);
            populateMapFromBox(nodeWidget->m_outputBox);
        }
    }
    
    if (bChanged) {
        invalidateLayout();
    }
}

void SGraphPanel::onPaint(const PaintContext& context) const {
    auto& geo = getAllottedGeometry();
    const auto* render = geo.tryGetRender();
    if (!render) return;

    // 1. Draw Background
    context.renderer.drawRect(
        {render->absolutePosition.x, render->absolutePosition.y, render->size.x, render->size.y},
        {0.1f, 0.1f, 0.12f, 1.0f} // Dark gray background
    );

    // --- NEW: Push Clip Rect to prevent nodes/lines from leaking onto sidebars ---
    context.renderer.pushClipRect({render->absolutePosition.x, render->absolutePosition.y, render->size.x, render->size.y});

    if (m_isSimulating) {
        glm::vec4 simColor = {1.0f, 0.45f, 0.0f, 1.0f}; // UE5 Orange
        context.renderer.drawRect({render->absolutePosition.x, render->absolutePosition.y, render->size.x, 4.0f}, simColor);
        context.renderer.drawRect({render->absolutePosition.x, render->absolutePosition.y + render->size.y - 4.0f, render->size.x, 4.0f}, simColor);
        context.renderer.drawRect({render->absolutePosition.x, render->absolutePosition.y, 4.0f, render->size.y}, simColor);
        context.renderer.drawRect({render->absolutePosition.x + render->size.x - 4.0f, render->absolutePosition.y, 4.0f, render->size.y}, simColor);
    }
    
    // 2. Draw Grid
    if (m_showGrid) {
        paintGrid(context, geo);
    }

    // 2.5 Draw Watermark
    if (!m_watermarkText.empty()) {
        paintWatermark(context, geo);
    }

    // Panel visible bounds with margin for frustum culling
    float panelMinX = render->absolutePosition.x - 100.0f;
    float panelMaxX = render->absolutePosition.x + render->size.x + 100.0f;
    float panelMinY = render->absolutePosition.y - 100.0f;
    float panelMaxY = render->absolutePosition.y + render->size.y + 100.0f;

    // 3. Draw Comment Nodes FIRST (Background)
    for (const auto& child : m_nodeWidgets) {
        if (child && child->getNode() && child->getNode()->isComment && child->isVisible() && child->getAllottedGeometry().isRenderValid()) {
            const auto* childRender = child->getAllottedGeometry().tryGetRender();
            if (childRender) {
                if (childRender->absolutePosition.x + childRender->size.x < panelMinX ||
                    childRender->absolutePosition.x > panelMaxX ||
                    childRender->absolutePosition.y + childRender->size.y < panelMinY ||
                    childRender->absolutePosition.y > panelMaxY) {
                    continue;
                }
            }
            PaintContext childContext = context;
            childContext.parentGeometry = child->getAllottedGeometry();
            child->paint(childContext);
        }
    }
    
    // 4. Draw Connections
    paintConnections(context, geo);
    
    // 5. Draw Normal Nodes (Children)
    for (const auto& child : m_nodeWidgets) {
        if (child && child->getNode() && !child->getNode()->isComment && child->isVisible() && child->getAllottedGeometry().isRenderValid()) {
            const auto* childRender = child->getAllottedGeometry().tryGetRender();
            if (childRender) {
                if (childRender->absolutePosition.x + childRender->size.x < panelMinX ||
                    childRender->absolutePosition.x > panelMaxX ||
                    childRender->absolutePosition.y + childRender->size.y < panelMinY ||
                    childRender->absolutePosition.y > panelMaxY) {
                    continue;
                }
            }
            PaintContext childContext = context;
            childContext.parentGeometry = child->getAllottedGeometry();
            child->paint(childContext);
        }
    }

    // 6. Draw Selection Box (Marquee)
    if (m_isBoxSelecting) {
        glm::vec2 minPos = { std::min(m_boxSelectionStart.x, m_boxSelectionEnd.x), std::min(m_boxSelectionStart.y, m_boxSelectionEnd.y) };
        glm::vec2 maxPos = { std::max(m_boxSelectionStart.x, m_boxSelectionEnd.x), std::max(m_boxSelectionStart.y, m_boxSelectionEnd.y) };
        glm::vec2 size = maxPos - minPos;
        
        // Translucent fill
        context.renderer.drawRect({minPos.x, minPos.y, size.x, size.y}, {0.3f, 0.5f, 1.0f, 0.2f});
        // Outline
        glm::vec4 borderColor = {0.4f, 0.6f, 1.0f, 0.8f};
        context.renderer.drawRect({minPos.x, minPos.y, size.x, 1.0f}, borderColor); // Top
        context.renderer.drawRect({minPos.x, maxPos.y - 1, size.x, 1.0f}, borderColor); // Bottom
        context.renderer.drawRect({minPos.x, minPos.y, 1.0f, size.y}, borderColor); // Left
        context.renderer.drawRect({maxPos.x - 1, minPos.y, 1.0f, size.y}, borderColor); // Right
    }

    // 7. Draw Zoom Indicator (UE5-style bottom-right)
    if (m_showZoomIndicator) {
        paintZoomIndicator(context, geo);
    }

    // --- Pop Clip Rect after children and overlays are finished ---
    context.renderer.popClipRect();
}

void SGraphPanel::paintGrid(const PaintContext& context, const Geometry& allottedGeometry) const {
    // Use safe access pattern - skip if geometry not valid
    if (const auto* render = allottedGeometry.tryGetRender()) {
        // UE Blueprint-style grid with major and minor lines

        float minorGridSpacing = m_gridSpacing * m_zoom;
        float majorGridSpacing = minorGridSpacing * 4.0f; // Every 4th line is major

        // Culling grids that are too dense to avoid severe rendering lag when zoomed out
        bool drawMinorGrid = (minorGridSpacing >= 8.0f);
        bool drawMajorGrid = (majorGridSpacing >= 8.0f);

        // Colors - UE Blueprint style (dark gray background with subtle grid)
        glm::vec4 minorGridColor = {1.0f, 1.0f, 1.0f, 0.08f};  // Increased opacity
        glm::vec4 majorGridColor = {1.0f, 1.0f, 1.0f, 0.15f};  // Increased opacity
        glm::vec4 originColor = {0.4f, 0.4f, 0.5f, 0.5f};      // Origin axis lines

        glm::vec2 start = render->absolutePosition;
        glm::vec2 size = render->size;

        // Calculate offset phase for grid alignment
        glm::vec2 offset = m_panOffset * m_zoom;

        float lineWidth = std::max(1.0f, 1.0f * m_zoom);

        // Minor grid - vertical lines
        if (drawMinorGrid) {
            float phaseX = fmod(offset.x, minorGridSpacing);
            if (phaseX < 0) phaseX += minorGridSpacing;

            for (float x = phaseX; x < size.x; x += minorGridSpacing) {
                glm::vec4 rect = {start.x + x, start.y, lineWidth, size.y};
                context.renderer.drawRect(rect, minorGridColor);
            }
        }

        // Minor grid - horizontal lines
        if (drawMinorGrid) {
            float phaseY = fmod(offset.y, minorGridSpacing);
            if (phaseY < 0) phaseY += minorGridSpacing;

            for (float y = phaseY; y < size.y; y += minorGridSpacing) {
                glm::vec4 rect = {start.x, start.y + y, size.x, lineWidth};
                context.renderer.drawRect(rect, minorGridColor);
            }
        }

        // Major grid - vertical lines (every 4th)
        if (drawMajorGrid) {
            float majorPhaseX = fmod(offset.x, majorGridSpacing);
            if (majorPhaseX < 0) majorPhaseX += majorGridSpacing;

            for (float x = majorPhaseX; x < size.x; x += majorGridSpacing) {
                glm::vec4 rect = {start.x + x, start.y, lineWidth * 1.5f, size.y};
                context.renderer.drawRect(rect, majorGridColor);
            }
        }

        // Major grid - horizontal lines
        if (drawMajorGrid) {
            float majorPhaseY = fmod(offset.y, majorGridSpacing);
            if (majorPhaseY < 0) majorPhaseY += majorGridSpacing;

            for (float y = majorPhaseY; y < size.y; y += majorGridSpacing) {
                glm::vec4 rect = {start.x, start.y + y, size.x, lineWidth * 1.5f};
                context.renderer.drawRect(rect, majorGridColor);
            }
        }

        // Origin lines (0,0 axis)
        glm::vec2 originScreen = start + offset;

        // Vertical origin (Y axis)
        if (originScreen.x >= start.x && originScreen.x <= start.x + size.x) {
            glm::vec4 rect = {originScreen.x, start.y, 2.0f, size.y};
            context.renderer.drawRect(rect, originColor);
        }

        // Horizontal origin (X axis)
        if (originScreen.y >= start.y && originScreen.y <= start.y + size.y) {
            glm::vec4 rect = {start.x, originScreen.y, size.x, 2.0f};
            context.renderer.drawRect(rect, originColor);
        }
    }
}

void SGraphPanel::paintConnections(const PaintContext& context, const Geometry& allottedGeometry) const {
    ENG_UI_CHECK_RETURN(m_graph, "Graph is null in paintConnections");

    glm::vec4 panelBounds = { -1.0f, -1.0f, -1.0f, -1.0f };
    if (const auto* render = allottedGeometry.tryGetRender()) {
        panelBounds = { render->absolutePosition.x, render->absolutePosition.y, render->size.x, render->size.y };
    }

    auto pointToSegmentDistance = [](const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) -> float {
        glm::vec2 ab = b - a;
        glm::vec2 ap = p - a;
        float abLenSq = glm::dot(ab, ab);
        if (abLenSq < 1e-6f) return glm::length(ap);
        float t = glm::clamp(glm::dot(ap, ab) / abLenSq, 0.0f, 1.0f);
        glm::vec2 projection = a + t * ab;
        return glm::length(p - projection);
    };

    auto drawBezier = [&](const glm::vec2& p1, const glm::vec2& p2, const glm::vec4& color, bool isExecution, float timeSinceExecution) {
        // Spline configuration - STRICT horizontal tangents for UE look
        float dx = p2.x - p1.x;
        float dy = std::abs(p2.y - p1.y);
        float dist = std::abs(dx);
        
        glm::vec2 cp1;
        glm::vec2 cp2;
        
        if (dx < 0.0f) {
            // Reversing flow (output pin is to the right of input pin, meaning wire flows backwards)
            // Push start tangent (p1) to the right (positive X) and end tangent (p2) to the left (negative X)
            float revOffset = std::clamp(dy * 0.35f + 40.0f * m_zoom, 25.0f * m_zoom, 200.0f * m_zoom);
            cp1 = p1 + glm::vec2(revOffset, 0.0f);
            cp2 = p2 - glm::vec2(revOffset, 0.0f);
        } else {
            // Standard forward flow: Tangent scales smoothly with horizontal distance.
            // Never exceeds dist * 0.5f so control points never cross horizontally.
            float maxTangent = 180.0f * std::max(0.4f, m_zoom);
            float fwdOffset = std::min(dist * 0.5f, maxTangent);
            cp1 = p1 + glm::vec2(fwdOffset, 0.0f);
            cp2 = p2 - glm::vec2(fwdOffset, 0.0f);
        }
        
        // Adaptive segment count based on wire length: ~6 pixels per segment
        float wireDist = glm::distance(p1, p2);
        const int segments = std::clamp(static_cast<int>(wireDist / 6.0f), 16, 96);
        
        // 1. Hover check
        bool isHovered = false;
        {
            glm::vec2 prevPoint = p1;
            for (int i = 1; i <= segments; ++i) {
                float t = (float)i / segments;
                float invT = 1.0f - t;
                glm::vec2 currentPoint = 
                    invT * invT * invT * p1 +
                    3.0f * invT * invT * t * cp1 +
                    3.0f * invT * t * t * cp2 +
                    t * t * t * p2;
                
                if (pointToSegmentDistance(m_lastMousePos, prevPoint, currentPoint) < 8.0f) {
                    isHovered = true;
                    break;
                }
                prevPoint = currentPoint;
            }
        }

        float baseThickness = isExecution ? 3.2f : 2.0f;
        float thickness = baseThickness * std::clamp(m_zoom, 0.6f, 1.25f);

        // 2. Draw hover glow underneath if hovered
        if (isHovered) {
            glm::vec2 prevPoint = p1;
            float glowThickness = thickness + 5.0f;
            glm::vec4 glowColor = {color.r, color.g, color.b, 0.25f};

            for (int i = 1; i <= segments; ++i) {
                float t = (float)i / segments;
                float invT = 1.0f - t;
                glm::vec2 currentPoint = 
                    invT * invT * invT * p1 +
                    3.0f * invT * invT * t * cp1 +
                    3.0f * invT * t * t * cp2 +
                    t * t * t * p2;
                
                glm::vec2 diff = currentPoint - prevPoint;
                float length = glm::length(diff);
                if (length > 0.05f) {
                    glm::vec2 center = prevPoint + diff * 0.5f;
                    float angle = atan2(diff.y, diff.x);
                    context.renderer.drawRotatedRect(center, {length + 0.6f, glowThickness}, angle, glowColor, 0.0f);
                }
                prevPoint = currentPoint;
            }
        }

        // 3. Draw main bezier segments with seamless joints and terminal caps
        glm::vec2 prevPoint = p1;
        float radius = thickness * 0.5f;

        // Terminal cap at start
        context.renderer.drawRotatedRect(p1, {thickness, thickness}, 0.0f, color, radius);

        for (int i = 1; i <= segments; ++i) {
            float t = (float)i / segments;
            float invT = 1.0f - t;
            
            // Cubic Bezier formula
            glm::vec2 currentPoint = 
                invT * invT * invT * p1 +
                3.0f * invT * invT * t * cp1 +
                3.0f * invT * t * t * cp2 +
                t * t * t * p2;
            
            // Draw seamless ribbon segment (overlap just enough to prevent seam gaps without bead bulging)
            glm::vec2 diff = currentPoint - prevPoint;
            float length = glm::length(diff);
            if (length > 0.05f) {
                glm::vec2 center = prevPoint + diff * 0.5f;
                float angle = atan2(diff.y, diff.x);
                context.renderer.drawRotatedRect(center, {length + 0.6f, thickness}, angle, color, 0.0f);
            }
            prevPoint = currentPoint;
        }

        // Terminal cap at end
        context.renderer.drawRotatedRect(p2, {thickness, thickness}, 0.0f, color, radius);

        // 4. Draw Arrowhead in the middle
        {
            // Tangent & Midpoint formula
            float t = 0.5f;
            float invT = 1.0f - t;
            glm::vec2 midPoint = 
                invT * invT * invT * p1 +
                3.0f * invT * invT * t * cp1 +
                3.0f * invT * t * t * cp2 +
                t * t * t * p2;
            
            glm::vec2 tangent = 3.0f * invT * invT * (cp1 - p1) +
                                6.0f * invT * t * (cp2 - cp1) +
                                3.0f * t * t * (p2 - cp2);
            
            float tangentLen = glm::length(tangent);
            if (tangentLen > 0.01f) {
                glm::vec2 direction = tangent / tangentLen;
                glm::vec2 perp = {-direction.y, direction.x};
                
                float size = isExecution ? 6.5f : 5.0f;
                size = size * std::max(0.6f, m_zoom);

                glm::vec2 pTip = midPoint + direction * size;
                glm::vec2 pLeft = midPoint - direction * size + perp * (size * 0.8f);
                glm::vec2 pRight = midPoint - direction * size - perp * (size * 0.8f);
                
                context.renderer.drawTriangle(pTip, pLeft, pRight, color);
            }
        }

        // 5. Draw flowing execution pulses
        if (isExecution && m_isSimulating && timeSinceExecution >= 0.0f && timeSinceExecution < 2.0f) {
            float fadeOut = 1.0f - (timeSinceExecution / 2.0f);
            for (int p = 0; p < 3; ++p) {
                float pulseT = fmod(m_animationTime * 1.5f + (float)p / 3.0f, 1.0f);
                float invPT = 1.0f - pulseT;
                glm::vec2 pulsePos = 
                    invPT * invPT * invPT * p1 +
                    3.0f * invPT * invPT * pulseT * cp1 +
                    3.0f * invPT * pulseT * pulseT * cp2 +
                    pulseT * pulseT * pulseT * p2;
                
                float diameter = 7.0f * m_zoom; // scaled slightly with zoom
                diameter = std::max(4.0f, diameter);
                
                // Glow outer ring
                context.renderer.drawRoundedRect(
                    {pulsePos.x - (diameter + 4.0f) * 0.5f, pulsePos.y - (diameter + 4.0f) * 0.5f, diameter + 4.0f, diameter + 4.0f},
                    {color.r, color.g, color.b, 0.4f * fadeOut},
                    (diameter + 4.0f) * 0.5f
                );
                // Core
                context.renderer.drawRoundedRect(
                    {pulsePos.x - diameter * 0.5f, pulsePos.y - diameter * 0.5f, diameter, diameter},
                    {1.0f, 1.0f, 1.0f, fadeOut},
                    diameter * 0.5f
                );
            }
        }
    };

    // Iterate all links
    for (auto& link : m_graph->getLinks()) {
        if (!link->isValid()) continue;

        // Optimized lookup via pin widget map
        auto itStart = m_pinWidgetMap.find(link->startPin->id);
        auto itEnd = m_pinWidgetMap.find(link->endPin->id);

        if (itStart != m_pinWidgetMap.end() && itEnd != m_pinWidgetMap.end()) {
            glm::vec2 p1 = itStart->second->getConnectionPoint();
            glm::vec2 p2 = itEnd->second->getConnectionPoint();

            // CPU Cull: Skip generating segments if wire bounds (with tangent headroom) are completely outside panel
            if (panelBounds.z > 0.0f) {
                float tangentMargin = 200.0f * std::max(0.5f, m_zoom);
                float minX = std::min(p1.x, p2.x) - tangentMargin;
                float maxX = std::max(p1.x, p2.x) + tangentMargin;
                float minY = std::min(p1.y, p2.y) - 60.0f;
                float maxY = std::max(p1.y, p2.y) + 60.0f;
                if (maxX < panelBounds.x || minX > panelBounds.x + panelBounds.z ||
                    maxY < panelBounds.y || minY > panelBounds.y + panelBounds.w) {
                    continue;
                }
            }

            glm::vec4 color = GraphPin::getTypeColor(link->startPin->type);
            bool isExecution = (link->startPin->type == PinType::Execution);
            
            float timeSinceExec = 999.0f;
            if (isExecution) {
                auto linkTimeIt = m_linkExecutionTimes.find(link->id);
                if (linkTimeIt != m_linkExecutionTimes.end()) {
                    timeSinceExec = m_animationTime - linkTimeIt->second;
                } else if (link->startPin->node) {
                    auto timeIt = m_nodeExecutionTimes.find(link->startPin->node->id);
                    if (timeIt != m_nodeExecutionTimes.end()) {
                        timeSinceExec = m_animationTime - timeIt->second;
                    }
                }
            }
            drawBezier(p1, p2, color, isExecution, timeSinceExec);
        }
    }
    // Draw dragged connection
    if (m_isDraggingConnection && m_dragStartPin) {
        glm::vec2 startPos = m_dragStartPin->getConnectionPoint();
        glm::vec4 color = GraphPin::getTypeColor(m_dragStartPin->getPin()->type);
        color.a = 0.8f;
        bool isExecution = (m_dragStartPin->getPin()->type == PinType::Execution);
        
        // Ensure directionality for preview
        if (m_dragStartPin->getPin()->direction == PinDirection::Output) {
            drawBezier(startPos, m_dragCurrentPos, color, isExecution, 999.0f);
        } else {
            drawBezier(m_dragCurrentPos, startPos, color, isExecution, 999.0f);
        }
    }
}

void SGraphPanel::onArrangeChildren(const Geometry& allottedGeometry) {
    // Arrange nodes based on their Graph Position + Pan/Zoom
    m_geometry = allottedGeometry;
    m_geometry.markLayoutValid();

    // Use safe access pattern - skip arrangement if parent geometry not valid
    if (const auto* render = m_geometry.tryGetRender()) {
        for (const auto& nodeWidget : m_nodeWidgets) {
            if (!nodeWidget) continue;

            auto node = nodeWidget->getNode();
            if (node) {
                // Graph to Screen (Logical to Physical)
                glm::vec2 graphPos = node->position;
                glm::vec2 screenPos = render->absolutePosition + (graphPos + m_panOffset) * m_zoom;

                // Scale desired logical size to physical pixels for render geometry
                glm::vec2 logicalSize = nodeWidget->getDesiredSize();
                glm::vec2 physicalSize = logicalSize * m_zoom;

                Geometry childGeo;
                childGeo.render.absolutePosition = screenPos;
                childGeo.render.scale = m_zoom;
                childGeo.render.isValid = true;
                childGeo.lifecycle = WidgetLifecycle::LayoutValid;
                
                nodeWidget->setGeometry(childGeo);

                if (YGNodeRef childNode = nodeWidget->getYogaNode()) {
                    if (YGNodeGetParent(childNode)) {
                        YGNodeRemoveChild(YGNodeGetParent(childNode), childNode);
                    }
                    YGNodeStyleSetPositionType(childNode, YGPositionTypeRelative);
                    YGNodeStyleSetPosition(childNode, YGEdgeLeft, YGUndefined);
                    YGNodeStyleSetPosition(childNode, YGEdgeTop, YGUndefined);
                    YGNodeStyleSetWidth(childNode, logicalSize.x);
                    YGNodeStyleSetHeight(childNode, logicalSize.y);
                }

                if (physicalSize.x > 0.0f && physicalSize.y > 0.0f) {
                    Engivix::UI::YogaSolver::solve(nodeWidget, physicalSize.x, physicalSize.y);
                } else {
                    Engivix::UI::YogaSolver::solve(nodeWidget, YGUndefined, YGUndefined);
                }
            }
        }
    }
}

glm::vec2 SGraphPanel::computeDesiredSize() const {
    return {800, 600}; // Canvas preference
}

FReply SGraphPanel::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_lastMousePos = mouseEvent.position;
    
    // Check for double click
    bool isDoubleClick = false;
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        if (m_animationTime - m_lastClickTime < 0.3f) {
            isDoubleClick = true;
        }
        m_lastClickTime = m_animationTime;
    }
    
    // Aggressively request focus on any click
    FReply reply = FReply::Handled().setFocus();

    // Middle click OR (Space + Left Click) = Pan
    bool shouldStartPan = (mouseEvent.button == EKeys::MiddleMouseButton) || (m_isSpacePressed && mouseEvent.button == EKeys::LeftMouseButton);

    if (shouldStartPan) {
        m_isPanning = true;
        invalidateLocalOnly(EInvalidateReason::Paint);
        return reply.capture();
    }
    
    if (mouseEvent.button == EKeys::RightMouseButton) { // Right Click
        // Check if we right-clicked on a pin
        Ref<SGraphPin> hitPin = nullptr;
        for (auto& nodeWidget : m_nodeWidgets) {
            hitPin = nodeWidget->getPinAt(m_lastMousePos);
            if (hitPin) break;
        }

        if (hitPin && m_onPinContextMenu) {
            m_onPinContextMenu(hitPin, mouseEvent.position);
            return reply;
        }

        // Find if we right-clicked on a node
        Ref<SGraphNode> hitNode = nullptr;
        for (auto& nodeWidget : m_nodeWidgets) {
            if (nodeWidget->containsPoint(m_lastMousePos)) {
                hitNode = nodeWidget;
                break;
            }
        }

        // If we hit a node that wasn't selected, select only it
        if (hitNode && !hitNode->isSelected()) {
            selectNode(hitNode, false);
        }

        if (m_onContextMenu) {
            glm::vec2 absPos = myGeometry.absolutePosition();
            glm::vec2 graphPos = (m_lastMousePos - absPos) / m_zoom - m_panOffset; 
            m_onContextMenu(graphPos);
            return reply;
        }
    }
    
    if (mouseEvent.button == EKeys::LeftMouseButton) { // Left Click
        // 0. Double-click on Wire -> Reroute Node Creation
        if (isDoubleClick) {
            auto pointToSegmentDistance = [](const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) -> float {
                glm::vec2 ab = b - a;
                glm::vec2 ap = p - a;
                float abLenSq = glm::dot(ab, ab);
                if (abLenSq < 1e-6f) return glm::length(ap);
                float t = glm::clamp(glm::dot(ap, ab) / abLenSq, 0.0f, 1.0f);
                glm::vec2 projection = a + t * ab;
                return glm::length(p - projection);
            };

            for (auto& link : m_graph->getLinks()) {
                if (!link->isValid()) continue;

                auto itStart = m_pinWidgetMap.find(link->startPin->id);
                auto itEnd = m_pinWidgetMap.find(link->endPin->id);

                if (itStart != m_pinWidgetMap.end() && itEnd != m_pinWidgetMap.end()) {
                    glm::vec2 p1 = itStart->second->getConnectionPoint();
                    glm::vec2 p2 = itEnd->second->getConnectionPoint();

                    float dist = std::abs(p2.x - p1.x);
                    float tangentOffset = std::max(dist * 0.5f, 40.0f);
                    glm::vec2 cp1 = p1 + glm::vec2(tangentOffset, 0);
                    glm::vec2 cp2 = p2 - glm::vec2(tangentOffset, 0);

                    const int segments = 24;
                    glm::vec2 prevPoint = p1;
                    bool wireHit = false;
                    for (int i = 1; i <= segments; ++i) {
                        float t = (float)i / segments;
                        float invT = 1.0f - t;
                        glm::vec2 currentPoint = 
                            invT * invT * invT * p1 +
                            3.0f * invT * invT * t * cp1 +
                            3.0f * invT * t * t * cp2 +
                            t * t * t * p2;

                        if (pointToSegmentDistance(m_lastMousePos, prevPoint, currentPoint) < 6.0f) {
                            wireHit = true;
                            break;
                        }
                        prevPoint = currentPoint;
                    }

                    if (wireHit) {
                        std::string newNodeId = "node_Reroute_" + std::to_string(rand());
                        
                        glm::vec2 screenPos = m_lastMousePos;
                        if (const auto* panelRender = getAllottedGeometry().tryGetRender()) {
                            screenPos = m_lastMousePos - panelRender->absolutePosition;
                        }
                        glm::vec2 graphPos = screenPos / m_zoom - m_panOffset;
                        if (m_bSnapToGrid) {
                            graphPos = snapPosition(graphPos);
                        }

                        if (true) {
                            auto cmd = std::make_shared<CreateRerouteNodeCommand>(
                                m_graph.get(), newNodeId, graphPos, link->startPin->type, link->startPin->id, link->endPin->id
                            );
                            Engivix::CommandHistory::ExecuteCommand(cmd);
                        } else {
                            auto node = CreateRef<GraphNode>(newNodeId, "Reroute");
                            node->isReroute = true;
                            node->position = graphPos;
                            auto* inPin = node->addInputPin("In", link->startPin->type);
                            auto* outPin = node->addOutputPin("Out", link->startPin->type);
                            m_graph->addNode(node);
                            m_graph->removeLink(link.get());
                            m_graph->addLink(link->startPin, inPin);
                            m_graph->addLink(outPin, link->endPin);
                        }

                        syncNodeWidgets();
                        if (m_onGraphChanged) m_onGraphChanged();
                        return reply;
                    }
                }
            }
        }

        // 0.5. Check for Quick Node Spawn (B+click, S+click, D+click, P+click, etc.)
        if (m_heldQuickKey != EKeys::Unknown && !m_isDraggingConnection) {
            glm::vec2 graphPos = screenToGraph(m_lastMousePos);
            if (m_bSnapToGrid) graphPos = snapPosition(graphPos);

            bool spawned = false;
            if (m_onQuickSpawn) {
                spawned = m_onQuickSpawn(m_heldQuickKey, graphPos);
            }
            if (!spawned && m_nodePasteFactory) {
                std::string type;
                if (m_heldQuickKey == EKeys::B) type = "branch";
                else if (m_heldQuickKey == EKeys::S) type = "sequence";
                else if (m_heldQuickKey == EKeys::D) type = "timer_delay";
                else if (m_heldQuickKey == EKeys::P) type = "print_string";
                else if (m_heldQuickKey == EKeys::G) type = "gate";
                else if (m_heldQuickKey == EKeys::O) type = "do_once";

                if (!type.empty()) {
                    auto node = m_nodePasteFactory(type, graphPos);
                    if (node && m_graph) {
                        m_graph->addNode(node);
                        syncNodeWidgets();
                        spawned = true;
                    }
                }
            }
            if (spawned) {
                m_heldQuickKey = EKeys::Unknown;
                if (m_onGraphChanged) m_onGraphChanged();
                return reply.setFocus();
            }
        }

        // 1. Check for Pin Hit first
        for (auto& nodeWidget : m_nodeWidgets) {
             auto pin = nodeWidget->getPinAt(m_lastMousePos);
             if (pin) {
                 // Disconnect Pin on Alt + Click
                 if (mouseEvent.hasAlt()) {
                     if (m_graph && pin->getPin()) {
                         if (true) {
                             auto cmd = std::make_shared<DisconnectPinCommand>(m_graph.get(), pin->getPin());
                             Engivix::CommandHistory::ExecuteCommand(cmd);
                         } else {
                             m_graph->disconnectPin(pin->getPin());
                         }
                         if (m_onGraphChanged) m_onGraphChanged();
                     }
                     return reply;
                 }
                 
                 // Start Dragging Connection
                 m_isDraggingConnection = true;
                 m_dragStartPin = pin;
                 m_dragCurrentPos = m_lastMousePos;
                 return reply.capture();
             }
        }

        // 2. Check for Node Hit
        Ref<SGraphNode> hitNode = nullptr;
        for (auto& nodeWidget : m_nodeWidgets) {
            if (nodeWidget->containsPoint(m_lastMousePos)) {
                hitNode = nodeWidget;
                break;
            }
        }

        if (hitNode) {
            if (hitNode->isHeaderHit(m_lastMousePos)) {
                m_draggedNode = hitNode;
                m_dragStartMousePos = m_lastMousePos;

                // Calculate drag offset
                if (const auto* panelRender = getAllottedGeometry().tryGetRender()) {
                    m_dragOffset = m_lastMousePos - hitNode->getNode()->position * m_zoom -
                                   panelRender->absolutePosition - m_panOffset * m_zoom;
                }
            }

            // Selection logic
            if (mouseEvent.hasCtrl()) {
                if (hitNode->isSelected()) deselectNode(hitNode);
                else selectNode(hitNode, true);
            } else {
                if (!hitNode->isSelected()) {
                    selectNode(hitNode, false);
                }
            }

            if (m_draggedNode) {
                // --- UX Enhance: Record initial positions for Undo ---
                m_initialNodePositions.clear();
                for (auto& nodeW : m_selectedNodes) {
                    if (auto n = nodeW->getNode()) {
                        m_initialNodePositions[n.get()] = n->position;
                    }
                }
                if (auto n = hitNode->getNode()) {
                    m_initialNodePositions[n.get()] = n->position;
                }

                // If dragging a Comment Node, detect completely enclosed nodes to move them together
                if (m_draggedNode->getNode() && m_draggedNode->getNode()->isComment) {
                    auto commentNode = m_draggedNode->getNode();
                    glm::vec2 commentMin = commentNode->position;
                    glm::vec2 commentMax = commentMin + commentNode->size;

                    for (auto& nodeW : m_nodeWidgets) {
                        if (nodeW == m_draggedNode) continue;
                        auto n = nodeW->getNode();
                        if (!n || n->isComment) continue;

                        glm::vec2 nMin = n->position;
                        glm::vec2 nSize = nodeW->getGeometry().size() / m_zoom;
                        glm::vec2 nMax = nMin + nSize;

                        if (nMin.x >= commentMin.x && nMax.x <= commentMax.x &&
                            nMin.y >= commentMin.y && nMax.y <= commentMax.y) {
                            
                            if (m_initialNodePositions.find(n.get()) == m_initialNodePositions.end()) {
                                m_initialNodePositions[n.get()] = n->position;
                            }
                        }
                    }
                }
            }

            return reply.capture();
        }
        // 3. Background Click - Start Box Selection or Clear
        if (!mouseEvent.hasCtrl()) {
            bool hadSelection = !m_selectedNodes.empty();
            clearSelection();
            if (!hadSelection && m_onSelectionChanged) {
                m_onSelectionChanged(m_selectedNodes);
            }
        }
        
        m_isBoxSelecting = true;
        m_boxSelectionStart = m_lastMousePos;
        m_boxSelectionEnd = m_lastMousePos;
        return reply.capture();
    }

    return reply;
}

FReply SGraphPanel::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    auto reply = FReply::Handled().setFocus();
    if (m_isPanning) {
        m_isPanning = false;
        invalidateLocalOnly(EInvalidateReason::Paint);
        return reply.release();
    }
    
    EKeys button = mouseEvent.button;
    if (button == EKeys::LeftMouseButton) {
        if (m_isDraggingConnection) {
            // Check for drop on target pin
            Ref<SGraphPin> targetPin = nullptr;
            for (auto& nodeWidget : m_nodeWidgets) {
                 targetPin = nodeWidget->getPinAt(m_lastMousePos);
                 if (targetPin) break;
            }
            
            if (targetPin && targetPin != m_dragStartPin) {
                // Validate connection?
                // Different nodes, different directions input/output
                auto startP = m_dragStartPin->getPin();
                auto endP = targetPin->getPin();
                
                if (startP && endP && startP->node != endP->node && startP->direction != endP->direction) {
                     // Create connection
                     if (m_graph) {
                         // Determine input/output order
                         auto src = (startP->direction == Engivix::UI::PinDirection::Output) ? startP : endP;
                         auto dst = (startP->direction == Engivix::UI::PinDirection::Input) ? startP : endP;
                         
                         std::string castNodeType = Engivix::UI::GraphPin::getAutoCastNodeType(src->type, dst->type);
                         if (!castNodeType.empty()) {
                             glm::vec2 srcNodePos = src->node->position;
                             glm::vec2 dstNodePos = dst->node->position;
                             glm::vec2 midwayPos = (srcNodePos + dstNodePos) * 0.5f;

                             Ref<GraphNode> castNode = nullptr;
                             if (m_nodePasteFactory) {
                                 castNode = m_nodePasteFactory(castNodeType, midwayPos);
                             }
                             if (!castNode) {
                                 castNode = NodeRegistry<BlueprintDomain>::Get().CreateNode(castNodeType);
                                 if (castNode) castNode->position = midwayPos;
                             }

                             if (castNode) {
                                 GraphPin* castInput = castNode->findPin("Value");
                                 if (!castInput) castInput = castNode->findPin("Target");
                                 if (!castInput) castInput = castNode->findPin("Vector");
                                 if (!castInput) castInput = castNode->findPin("In");
                                 if (!castInput) {
                                     for (auto& pin : castNode->inputPins) {
                                         if (pin->type != PinType::Execution && (GraphPin::areTypesCompatible(src->type, pin->type) || pin->type == PinType::Wildcard)) {
                                             castInput = pin.get();
                                             break;
                                         }
                                     }
                                 }

                                 GraphPin* castOutput = castNode->findPin("Return");
                                 if (!castOutput) castOutput = castNode->findPin("Location");
                                 if (!castOutput) castOutput = castNode->findPin("Result");
                                 if (!castOutput) castOutput = castNode->findPin("Out");
                                 if (!castOutput) {
                                     for (auto& pin : castNode->outputPins) {
                                         if (pin->type != PinType::Execution && (GraphPin::areTypesCompatible(pin->type, dst->type) || dst->type == PinType::Wildcard)) {
                                             castOutput = pin.get();
                                             break;
                                         }
                                     }
                                 }

                                 if (castInput && castOutput) {
                                     auto compoundCmd = std::make_shared<CompoundEditCommand>("Autocast Connection");
                                     compoundCmd->AddCommand(std::make_shared<CreateNodeCommand>(m_graph.get(), castNode));
                                     compoundCmd->AddCommand(std::make_shared<ConnectPinsCommand>(m_graph.get(), src, castInput, true));
                                     compoundCmd->AddCommand(std::make_shared<ConnectPinsCommand>(m_graph.get(), castOutput, dst, true));
                                     Engivix::CommandHistory::ExecuteCommand(compoundCmd);

                                     ENG_CORE_INFO("[SGraphPanel] Autocasted Pin {} to {} using {}", src->id, dst->id, castNodeType);
                                     syncNodeWidgets();
                                     if (m_onGraphChanged) m_onGraphChanged();
                                 }
                             }
                         } else if (Engivix::UI::GraphPin::areTypesCompatible(src->type, dst->type)) {
                             auto cmd = std::make_shared<ConnectPinsCommand>(m_graph.get(), src, dst, true);
                             Engivix::CommandHistory::ExecuteCommand(cmd);

                             ENG_CORE_INFO("[SGraphPanel] Connected Pin {} to {}", src->id, dst->id);
                             if (m_onGraphChanged) m_onGraphChanged();
                         }
                     }
                }
            } else {
                // Drag-to-spawn on empty canvas (no target pin or target is self)
                if (m_onConnectionDroppedOnCanvas && m_dragStartPin) {
                    glm::vec2 graphPos = screenToGraph(m_lastMousePos);
                    m_onConnectionDroppedOnCanvas(m_dragStartPin, m_lastMousePos, graphPos);
                }
            }
            
            m_isDraggingConnection = false;
            m_dragStartPin = nullptr;
            return reply.release();
        }

        if (m_isBoxSelecting) {
            m_isBoxSelecting = false;
            invalidateLocalOnly(EInvalidateReason::Paint);
            return reply.release();
        }

        if (m_draggedNode) {
            // --- UX Enhance: Push Move Command if distance threshold met ---
            if (!m_initialNodePositions.empty()) {
                std::vector<Engivix::UI::MoveNodesCommand::NodeMove> moves;
                bool moved = false;
                for (auto& pair : m_initialNodePositions) {
                    if (glm::distance(pair.first->position, pair.second) > 0.01f) {
                        moves.push_back({pair.first->id, pair.second, pair.first->position});
                        moved = true;
                    }
                }
                if (moved) {
                    auto cmd = std::make_shared<Engivix::UI::MoveNodesCommand>(m_graph.get(), moves);
                    Engivix::CommandHistory::ExecuteCommand(cmd);
                }
            }
            m_initialNodePositions.clear();
            m_draggedNode = nullptr;
            return reply.release();
        }
    }
    
    return SPanel::onMouseButtonUp(myGeometry, mouseEvent);
}

void SGraphPanel::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_isPanning) {
        glm::vec2 delta = mouseEvent.position - m_lastMousePos;
        m_panOffset += delta / m_zoom;
        m_lastMousePos = mouseEvent.position;
        invalidateLayout(); // Ensure nodes move with the canvas
        return;
    }

    if (m_isDraggingConnection) {
        m_dragCurrentPos = mouseEvent.position;
        // Don't update lastMousePos yet if we want smooth drag? 
        // Actually we need to repaint. SPanel probably repaints on invalidation or tick.
        // Assuming continuous repaint for now.
    }
    
    if (m_isBoxSelecting) {
        m_boxSelectionEnd = mouseEvent.position;
        
        // --- UX Enhance: Real-time selection toggle ---
        glm::vec2 minPos = { std::min(m_boxSelectionStart.x, m_boxSelectionEnd.x), std::min(m_boxSelectionStart.y, m_boxSelectionEnd.y) };
        glm::vec2 maxPos = { std::max(m_boxSelectionStart.x, m_boxSelectionEnd.x), std::max(m_boxSelectionStart.y, m_boxSelectionEnd.y) };

        for (auto& nodeWidget : m_nodeWidgets) {
            auto& nodeGeo = nodeWidget->getAllottedGeometry();
            if (const auto* render = nodeGeo.tryGetRender()) {
                glm::vec2 nodePos = render->absolutePosition;
                glm::vec2 nodeSize = render->size;

                bool overlap = !(nodePos.x > maxPos.x || nodePos.x + nodeSize.x < minPos.x ||
                                 nodePos.y > maxPos.y || nodePos.y + nodeSize.y < minPos.y);
                
                if (overlap) {
                    if (!nodeWidget->isSelected()) selectNode(nodeWidget, true);
                } else {
                    if (!mouseEvent.hasCtrl()) { // Don't deselect if ctrl is held (additive mode)
                         if (nodeWidget->isSelected()) deselectNode(nodeWidget);
                    }
                }
            }
        }

        invalidateLocalOnly(EInvalidateReason::Paint);
        m_lastMousePos = mouseEvent.position;
        return;
    }
    
    if (m_draggedNode) {
        glm::vec2 totalDelta = mouseEvent.position - m_dragStartMousePos;
        glm::vec2 totalGraphDelta = totalDelta / m_zoom;

        // If dragging a selected node, move ALL selected nodes
        if (m_draggedNode->isSelected()) {
            // Anchor-based snapping: 
            // We use the absolute displacement from the start to avoid 
            // losing fractional movement during slow drags.
            
            if (auto primaryNode = m_draggedNode->getNode()) {
                auto it = m_initialNodePositions.find(primaryNode.get());
                if (it != m_initialNodePositions.end()) {
                    glm::vec2 initialPos = it->second;
                    glm::vec2 targetPos = initialPos + totalGraphDelta;
                    
                    glm::vec2 snappedPos = m_bSnapToGrid ? snapPosition(targetPos) : targetPos;
                    glm::vec2 finalDelta = snappedPos - initialPos;

                    // 1. Move all selected nodes
                    for (auto& nodeW : m_selectedNodes) {
                        if (auto n = nodeW->getNode()) {
                            auto itMove = m_initialNodePositions.find(n.get());
                            if (itMove != m_initialNodePositions.end()) {
                                n->position = itMove->second + finalDelta;
                            }
                        }
                    }

                    // 2. Also move any enclosed nodes (non-selected) if the dragged node is a Comment Node
                    if (primaryNode->isComment) {
                        for (auto& pair : m_initialNodePositions) {
                            auto* n = pair.first;
                            if (n != primaryNode.get() && !n->isComment) {
                                // Check if not in selected nodes to avoid double movement
                                bool isSelected = false;
                                for (auto& sNode : m_selectedNodes) {
                                    if (sNode->getNode().get() == n) {
                                        isSelected = true;
                                        break;
                                    }
                                }
                                if (!isSelected) {
                                    n->position = pair.second + finalDelta;
                                }
                            }
                        }
                    }
                }
            }
        } else {
            // Dragging an unselected node
            if (auto n = m_draggedNode->getNode()) {
                auto it = m_initialNodePositions.find(n.get());
                if (it != m_initialNodePositions.end()) {
                    glm::vec2 targetPos = it->second + totalGraphDelta;
                    glm::vec2 snappedPos = m_bSnapToGrid ? snapPosition(targetPos) : targetPos;
                    glm::vec2 finalDelta = snappedPos - it->second;
                    n->position = snappedPos;

                    // If dragging an unselected Comment Node, move its completely enclosed nodes
                    if (n->isComment) {
                        for (auto& pair : m_initialNodePositions) {
                            auto* encNode = pair.first;
                            if (encNode != n.get() && !encNode->isComment) {
                                encNode->position = pair.second + finalDelta;
                            }
                        }
                    }
                }
            }
        }

        m_lastMousePos = mouseEvent.position;
        invalidateLayout();
        return;
    }
    
    m_lastMousePos = mouseEvent.position;
    
    // Unified cursor management — Crosshair for pins, Hand for headers, Arrow for background
    Ref<SGraphPin> newHoveredPin = nullptr;
    Ref<SGraphNode> newHoveredNode = nullptr;
    bool overHeader = false;
    
    if (!m_isPanning && !m_isDraggingConnection && !m_draggedNode && !m_isBoxSelecting) {
        for (auto& nodeWidget : m_nodeWidgets) {
            newHoveredPin = nodeWidget->getPinAt(mouseEvent.position);
            if (newHoveredPin) break;
        }
        if (!newHoveredPin) {
            for (auto& nodeWidget : m_nodeWidgets) {
                if (nodeWidget->isHeaderHit(mouseEvent.position)) {
                    overHeader = true;
                    newHoveredNode = nodeWidget;
                    break;
                }
                if (nodeWidget->containsPoint(mouseEvent.position)) {
                    newHoveredNode = nodeWidget;
                    break;
                }
            }
        }
    }
    
    if (newHoveredPin != m_hoveredPin) {
        if (m_hoveredPin) {
            m_hoveredPin->onMouseLeave(mouseEvent);
        }
        if (newHoveredPin) {
            Engivix::UI::Geometry dummyGeo;
            newHoveredPin->onMouseEnter(dummyGeo, mouseEvent);
        }
        m_hoveredPin = newHoveredPin;
        invalidateLocalOnly(EInvalidateReason::Paint);
    }
    
    // Dynamically update the Panel's tooltip so the InputRouter spawns it
    if (newHoveredPin) {
        setTooltip(newHoveredPin->getTooltip());
    } else if (newHoveredNode) {
        setTooltip(newHoveredNode->getTooltip());
    } else {
        setTooltip("");
    }
    
    // Set cursor on the panel widget itself. UIBackend::onMouseMove reads cursor
    // from the hovered widget (which is this panel, via hitTestChildren).
    ECursorType desiredCursor = ECursorType::Arrow;
    if (newHoveredPin) {
        desiredCursor = ECursorType::Crosshair;
    } else if (overHeader) {
        desiredCursor = ECursorType::Hand;
    }
    SWidget::setCursor(desiredCursor);
    UIApplication::get().requestCursor(desiredCursor);
    
    // Bubble to children
    SPanel::onMouseMove(myGeometry, mouseEvent);

    // Force repaint so hover-glow effects on wires update dynamically
    invalidateLocalOnly(EInvalidateReason::Paint);
}

FReply SGraphPanel::onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) {
    // 1. Vertical Panning (Shift + Scroll)
    if (scrollEvent.hasShift()) {
        float speed = 25.0f;
        m_panOffset.y += scrollEvent.deltaY * speed;
        invalidateLayout();
        return FReply::Handled().setFocus();
    }

    // 2. Horizontal Panning (Alt + Scroll)
    if (scrollEvent.hasAlt()) {
        float speed = 25.0f;
        m_panOffset.x += scrollEvent.deltaY * speed; // Using Y delta for X movement
        invalidateLayout();
        return FReply::Handled().setFocus();
    }

    // 3. Zooming (Centered on Mouse)
    glm::vec2 mousePos = scrollEvent.position;
    glm::vec2 graphMousePos = screenToGraph(mousePos);

    float zoomFactor = 1.1f;
    float oldZoom = m_zoom;
    if (scrollEvent.deltaY > 0) m_zoom *= zoomFactor;
    else m_zoom /= zoomFactor;
    
    m_zoom = std::clamp(m_zoom, FGraphStyles::GetPanelStyle().MinZoom, FGraphStyles::GetPanelStyle().MaxZoom);
    
    // Adjust pan to keep graphMousePos under the mouse cursor
    if (const auto* render = getAllottedGeometry().tryGetRender()) {
        glm::vec2 absPos = render->absolutePosition;
        m_panOffset = (mousePos - absPos) / m_zoom - graphMousePos;
    }
    
    invalidateLayout();
    return FReply::Handled().setFocus();
}

glm::vec2 SGraphPanel::screenToGraph(const glm::vec2& screenPos) const {
    // inverse of: screen = absPos + (graph + pan) * zoom
    // screen - absPos = (graph + pan) * zoom
    // (screen - absPos)/zoom = graph + pan
    // graph = (screen - absPos)/zoom - pan
    
    glm::vec2 absPos(0, 0);
    if (const auto* render = getAllottedGeometry().tryGetRender()) {
        absPos = render->absolutePosition;
    }
    
    return (screenPos - absPos) / m_zoom - m_panOffset; 
}

glm::vec2 SGraphPanel::graphToScreen(const glm::vec2& graphPos) const {
    return (graphPos + m_panOffset) * m_zoom;
}

glm::vec2 SGraphPanel::snapPosition(const glm::vec2& pos) const {
    if (m_gridSpacing <= 0.0f) return pos;
    return glm::round(pos / m_gridSpacing) * m_gridSpacing;
}

void SGraphPanel::onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    // Nothing special needed, but good to have for debugging
}

void SGraphPanel::onMouseLeave(const FMouseEvent& mouseEvent) {
    // Cancel any ongoing operations when mouse leaves
    m_isPanning = false;
    if (m_hoveredPin) {
        m_hoveredPin->onMouseLeave(mouseEvent);
        m_hoveredPin = nullptr;
    }
    SWidget::setCursor(ECursorType::Arrow);
    UIApplication::get().requestCursor(ECursorType::Arrow);
    if (m_draggedNode) {
        m_draggedNode->setSelected(false);
        m_draggedNode = nullptr;
    }
}

Ref<SWidget> SGraphPanel::hitTestChildren(const glm::vec2& point) {
    // The graph panel handles ALL mouse input itself (pin connections, node dragging,
    // panning, zooming, selection). Always return this panel so the framework:
    // 1. Routes all mouse events to this panel
    // 2. Reads cursor from this panel's setCursor() state
    if (!containsPoint(point)) {
        return nullptr;
    }
    
    // Still need to let input widgets (editable text fields in nodes) handle clicks
    // Check if the point is over an interactive input widget inside a node
    for (size_t i = m_nodeWidgets.size(); i > 0; --i) {
        auto& nodeWidget = m_nodeWidgets[i - 1];
        if (nodeWidget && nodeWidget->isVisible() && nodeWidget->containsPoint(point)) {
            auto hit = nodeWidget->hitTestChildren(point);
            if (hit) {
                // Only delegate to actual interactive input widgets, not layout containers
                if (dynamic_pointer_cast<SEditableText>(hit)) return hit;
                if (dynamic_pointer_cast<SColorBlock>(hit)) return hit;
                if (dynamic_pointer_cast<SCheckbox>(hit)) return hit;
                if (dynamic_pointer_cast<SColorPicker>(hit)) return hit;
            }
        }
    }
    
    // For everything else (pins, headers, background), this panel handles input
    return shared_from_this();
}

FReply SGraphPanel::onKeyDown(const Geometry& /*myGeometry*/, const FKeyEvent& keyEvent) {
    if (keyEvent.key == EKeys::Space) {
        m_isSpacePressed = true;
        setCursor(ECursorType::Hand);
        return FReply::Handled();
    }

    if (keyEvent.key == EKeys::LeftControl || keyEvent.key == EKeys::RightControl) {
        m_isCtrlPressed = true;
        return FReply::Handled();
    }

    

    

    // --- Straighten/Alignment Hotkeys ---
    // Q: Align pins of selected nodes horizontally
    if (!keyEvent.hasCtrl() && !keyEvent.hasShift() && !keyEvent.hasAlt() && keyEvent.key == EKeys::Q) {
        if (!m_selectedNodes.empty() && m_graph) {
            std::vector<Engivix::UI::MoveNodesCommand::NodeMove> moves;
            for (auto& nodeW : m_selectedNodes) {
                auto node = nodeW->getNode();
                if (!node || node->isComment || node->isReroute) continue;

                // Find connected pins, prioritizing Execution pins
                GraphPin* targetPin = nullptr;
                GraphPin* sourcePin = nullptr;
                
                // Prioritize finding an execution connection
                for (auto& pin : node->inputPins) {
                    if (pin->type == PinType::Execution && !pin->links.empty()) {
                        sourcePin = pin.get();
                        auto link = pin->links[0];
                        targetPin = (link->startPin == pin.get()) ? link->endPin : link->startPin;
                        break;
                    }
                }
                if (!sourcePin) {
                    for (auto& pin : node->outputPins) {
                        if (pin->type == PinType::Execution && !pin->links.empty()) {
                            sourcePin = pin.get();
                            auto link = pin->links[0];
                            targetPin = (link->startPin == pin.get()) ? link->endPin : link->startPin;
                            break;
                        }
                    }
                }
                // Fallback to data pins if no execution connections
                if (!sourcePin) {
                    for (auto& pin : node->inputPins) {
                        if (!pin->links.empty()) {
                            sourcePin = pin.get();
                            auto link = pin->links[0];
                            targetPin = (link->startPin == pin.get()) ? link->endPin : link->startPin;
                            break;
                        }
                    }
                }
                if (!sourcePin) {
                    for (auto& pin : node->outputPins) {
                        if (!pin->links.empty()) {
                            sourcePin = pin.get();
                            auto link = pin->links[0];
                            targetPin = (link->startPin == pin.get()) ? link->endPin : link->startPin;
                            break;
                        }
                    }
                }

                if (sourcePin && targetPin) {
                    // Match the Y of the connected pin
                    // We need the relative logical Y offsets of the pins in their respective nodes.
                    // Let's compute them using the widgets if available, or fall back to reasonable defaults.
                    float srcRelY = 0.0f;
                    float tgtRelY = 0.0f;

                    auto srcPinWidgetIt = m_pinWidgetMap.find(sourcePin->id);
                    auto tgtPinWidgetIt = m_pinWidgetMap.find(targetPin->id);
                    if (srcPinWidgetIt != m_pinWidgetMap.end() && tgtPinWidgetIt != m_pinWidgetMap.end()) {
                        // Position relative to node position in graph coordinates
                        glm::vec2 srcScreen = srcPinWidgetIt->second->getConnectionPoint();
                        glm::vec2 tgtScreen = tgtPinWidgetIt->second->getConnectionPoint();
                        
                        glm::vec2 srcGraph = screenToGraph(srcScreen);
                        glm::vec2 tgtGraph = screenToGraph(tgtScreen);
                        
                        srcRelY = srcGraph.y - node->position.y;
                        tgtRelY = tgtGraph.y - targetPin->node->position.y;
                    } else {
                        // Fallback relative Y estimation based on pin index
                        srcRelY = 40.0f + 20.0f; 
                        tgtRelY = 40.0f + 20.0f;
                    }

                    float targetNodeY = targetPin->node->position.y + tgtRelY - srcRelY;
                    glm::vec2 targetPos = { node->position.x, targetNodeY };
                    if (m_bSnapToGrid) {
                        targetPos = snapPosition(targetPos);
                    }

                    if (glm::distance(node->position, targetPos) > 0.01f) {
                        moves.push_back({ node->id, node->position, targetPos });
                    }
                }
            }

            if (!moves.empty()) {
                if (true) {
                    auto cmd = std::make_shared<Engivix::UI::MoveNodesCommand>(m_graph.get(), moves);
                    Engivix::CommandHistory::ExecuteCommand(cmd);
                } else {
                    for (const auto& move : moves) {
                        if (auto* n = m_graph->findNodeById(move.nodeId)) {
                            n->position = move.newPos;
                        }
                    }
                }
                invalidateLayout();
                if (m_onGraphChanged) m_onGraphChanged();
            }
        }
        return FReply::Handled();
    }

    // Shift + W/S/A/D: Align selected nodes' positions (Top, Bottom, Left, Right)
    if (keyEvent.hasShift() && !keyEvent.hasCtrl() && !keyEvent.hasAlt() &&
        (keyEvent.key == EKeys::W || keyEvent.key == EKeys::S || keyEvent.key == EKeys::A || keyEvent.key == EKeys::D)) {
        
        if (m_selectedNodes.size() > 1 && m_graph) {
            std::vector<Engivix::UI::MoveNodesCommand::NodeMove> moves;
            
            // First determine bounds of the selected nodes
            float minX = std::numeric_limits<float>::max();
            float maxX = -std::numeric_limits<float>::max();
            float minY = std::numeric_limits<float>::max();
            float maxY = -std::numeric_limits<float>::max();
            
            for (auto& nodeW : m_selectedNodes) {
                auto node = nodeW->getNode();
                if (!node || node->isComment) continue;
                
                glm::vec2 pos = node->position;
                glm::vec2 size = nodeW->getGeometry().size() / m_zoom;
                
                minX = std::min(minX, pos.x);
                maxX = std::max(maxX, pos.x + size.x);
                minY = std::min(minY, pos.y);
                maxY = std::max(maxY, pos.y + size.y);
            }
            
            if (minX < maxX && minY < maxY) {
                for (auto& nodeW : m_selectedNodes) {
                    auto node = nodeW->getNode();
                    if (!node || node->isComment) continue;
                    
                    glm::vec2 currentPos = node->position;
                    glm::vec2 size = nodeW->getGeometry().size() / m_zoom;
                    glm::vec2 targetPos = currentPos;
                    
                    if (keyEvent.key == EKeys::W) { // Top align
                        targetPos.y = minY;
                    } else if (keyEvent.key == EKeys::S) { // Bottom align
                        targetPos.y = maxY - size.y;
                    } else if (keyEvent.key == EKeys::A) { // Left align
                        targetPos.x = minX;
                    } else if (keyEvent.key == EKeys::D) { // Right align
                        targetPos.x = maxX - size.x;
                    }
                    
                    if (m_bSnapToGrid) {
                        targetPos = snapPosition(targetPos);
                    }
                    
                    if (glm::distance(currentPos, targetPos) > 0.01f) {
                        moves.push_back({ node->id, currentPos, targetPos });
                    }
                }
                
                if (!moves.empty()) {
                    if (true) {
                        auto cmd = std::make_shared<Engivix::UI::MoveNodesCommand>(m_graph.get(), moves);
                        Engivix::CommandHistory::ExecuteCommand(cmd);
                    } else {
                        for (const auto& move : moves) {
                            if (auto* n = m_graph->findNodeById(move.nodeId)) {
                                n->position = move.newPos;
                            }
                        }
                    }
                    invalidateLayout();
                    if (m_onGraphChanged) m_onGraphChanged();
                }
            }
        }
        return FReply::Handled();
    }

    // Shift + H and Shift + V: Advanced Node Distribution
    if (keyEvent.hasShift() && !keyEvent.hasCtrl() && !keyEvent.hasAlt() &&
        (keyEvent.key == EKeys::H || keyEvent.key == EKeys::V)) {
        
        // Filter out comment nodes and invalid nodes
        std::vector<Ref<SGraphNode>> validSelectedNodes;
        for (auto& nodeW : m_selectedNodes) {
            auto node = nodeW->getNode();
            if (node && !node->isComment) {
                validSelectedNodes.push_back(nodeW);
            }
        }

        if (validSelectedNodes.size() > 2 && m_graph) {
            std::vector<Engivix::UI::MoveNodesCommand::NodeMove> moves;
            
            if (keyEvent.key == EKeys::H) {
                // Sort by current X position
                std::sort(validSelectedNodes.begin(), validSelectedNodes.end(), 
                    [](const auto& a, const auto& b) {
                        return a->getNode()->position.x < b->getNode()->position.x;
                    });
                
                float leftX = validSelectedNodes.front()->getNode()->position.x;
                float rightX = validSelectedNodes.back()->getNode()->position.x;
                
                size_t numSpaces = validSelectedNodes.size() - 1;
                float step = (rightX - leftX) / static_cast<float>(numSpaces);
                
                for (size_t i = 0; i < validSelectedNodes.size(); ++i) {
                    auto node = validSelectedNodes[i]->getNode();
                    float targetX = leftX + static_cast<float>(i) * step;
                    glm::vec2 currentPos = node->position;
                    glm::vec2 targetPos = { targetX, currentPos.y };
                    
                    if (m_bSnapToGrid) {
                        targetPos = snapPosition(targetPos);
                    }
                    
                    if (glm::distance(currentPos, targetPos) > 0.01f) {
                        moves.push_back({ node->id, currentPos, targetPos });
                    }
                }
            } else if (keyEvent.key == EKeys::V) {
                // Sort by current Y position
                std::sort(validSelectedNodes.begin(), validSelectedNodes.end(), 
                    [](const auto& a, const auto& b) {
                        return a->getNode()->position.y < b->getNode()->position.y;
                    });
                
                float topY = validSelectedNodes.front()->getNode()->position.y;
                float bottomY = validSelectedNodes.back()->getNode()->position.y;
                
                size_t numSpaces = validSelectedNodes.size() - 1;
                float step = (bottomY - topY) / static_cast<float>(numSpaces);
                
                for (size_t i = 0; i < validSelectedNodes.size(); ++i) {
                    auto node = validSelectedNodes[i]->getNode();
                    float targetY = topY + static_cast<float>(i) * step;
                    glm::vec2 currentPos = node->position;
                    glm::vec2 targetPos = { currentPos.x, targetY };
                    
                    if (m_bSnapToGrid) {
                        targetPos = snapPosition(targetPos);
                    }
                    
                    if (glm::distance(currentPos, targetPos) > 0.01f) {
                        moves.push_back({ node->id, currentPos, targetPos });
                    }
                }
            }
            
            if (!moves.empty()) {
                if (true) {
                    auto cmd = std::make_shared<Engivix::UI::MoveNodesCommand>(m_graph.get(), moves);
                    Engivix::CommandHistory::ExecuteCommand(cmd);
                } else {
                    for (const auto& move : moves) {
                        if (auto* n = m_graph->findNodeById(move.nodeId)) {
                            n->position = move.newPos;
                        }
                    }
                }
                invalidateLayout();
                if (m_onGraphChanged) m_onGraphChanged();
            }
        }
        return FReply::Handled();
    }

    // C: Create Comment Node enclosing selected nodes
    if (!keyEvent.hasCtrl() && !keyEvent.hasShift() && !keyEvent.hasAlt() && keyEvent.key == EKeys::C) {
        if (m_graph) {
            // Determine bounds of selected nodes (if any)
            float minX = std::numeric_limits<float>::max();
            float maxX = -std::numeric_limits<float>::max();
            float minY = std::numeric_limits<float>::max();
            float maxY = -std::numeric_limits<float>::max();
            
            bool hasNodes = false;
            for (auto& nodeW : m_selectedNodes) {
                auto node = nodeW->getNode();
                if (!node || node->isComment) continue;
                
                glm::vec2 pos = node->position;
                glm::vec2 size = nodeW->getGeometry().size() / m_zoom;
                
                minX = std::min(minX, pos.x);
                maxX = std::max(maxX, pos.x + size.x);
                minY = std::min(minY, pos.y);
                maxY = std::max(maxY, pos.y + size.y);
                hasNodes = true;
            }
            
            glm::vec2 commentPos;
            glm::vec2 commentSize;
            
            if (hasNodes && minX < maxX && minY < maxY) {
                // Wrap selected nodes with a nice margin
                commentPos = { minX - 25.0f, minY - 45.0f };
                commentSize = { (maxX - minX) + 50.0f, (maxY - minY) + 70.0f };
            } else {
                // No nodes selected, create a default-sized comment at mouse cursor
                glm::vec2 screenPos = m_lastMousePos;
                if (const auto* panelRender = getAllottedGeometry().tryGetRender()) {
                    screenPos = m_lastMousePos - panelRender->absolutePosition;
                }
                commentPos = screenPos / m_zoom - m_panOffset;
                commentSize = { 350.0f, 200.0f };
            }
            
            if (m_bSnapToGrid) {
                commentPos = snapPosition(commentPos);
                commentSize = snapPosition(commentSize);
            }
            
            std::string newNodeId = "node_Comment_" + std::to_string(rand());
            auto commentNode = CreateRef<GraphNode>(newNodeId, "Comment");
            commentNode->isComment = true;
            commentNode->position = commentPos;
            commentNode->size = commentSize;
            
            auto cmd = std::make_shared<CreateNodeCommand>(m_graph.get(), commentNode);
            Engivix::CommandHistory::ExecuteCommand(cmd);
            
            syncNodeWidgets();
            
            // Focus and select the new comment node
            for (auto& nodeW : m_nodeWidgets) {
                if (nodeW->getNode() && nodeW->getNode()->id == newNodeId) {
                    selectNode(nodeW, false);
                    break;
                }
            }
            
            invalidateLayout();
            if (m_onGraphChanged) m_onGraphChanged();
        }
        return FReply::Handled();
    }

    if (keyEvent.hasCtrl() && keyEvent.key == EKeys::C) {
        copySelectedNodes();
        return FReply::Handled();
    }

    if (keyEvent.hasCtrl() && keyEvent.key == EKeys::V) {
        pasteNodes(screenToGraph(m_lastMousePos));
        return FReply::Handled();
    }

    if (keyEvent.hasCtrl() && keyEvent.key == EKeys::X) {
        cutSelectedNodes();
        return FReply::Handled();
    }

    if (keyEvent.hasCtrl() && keyEvent.key == EKeys::D) {
        duplicateSelectedNodes();
        return FReply::Handled();
    }

    if (keyEvent.key == EKeys::F && !keyEvent.hasCtrl()) {
        zoomToFit();
        return FReply::Handled();
    }

    if (keyEvent.key == EKeys::Q && !keyEvent.hasCtrl()) {
        autoArrangeNodes();
        return FReply::Handled();
    }

    if (keyEvent.hasCtrl() && keyEvent.key == EKeys::A) {
        selectAll();
        return FReply::Handled();
    }

    if (keyEvent.key == EKeys::Delete || keyEvent.key == EKeys::Backspace) {
        deleteSelectedNodes();
        return FReply::Handled();
    }

    // Quick node spawn keys (B for Branch, S for Sequence, D for Delay, P for Print, etc. + 1-4, M, A, T, L, V, U, N for Materials)
    if (!keyEvent.hasCtrl() && !keyEvent.hasAlt() && !keyEvent.hasShift()) {
        if (keyEvent.key == EKeys::B || keyEvent.key == EKeys::S || keyEvent.key == EKeys::D ||
            keyEvent.key == EKeys::P || keyEvent.key == EKeys::G || keyEvent.key == EKeys::O ||
            keyEvent.key == EKeys::D1 || keyEvent.key == EKeys::D2 || keyEvent.key == EKeys::D3 || keyEvent.key == EKeys::D4 ||
            keyEvent.key == EKeys::M || keyEvent.key == EKeys::A || keyEvent.key == EKeys::T || keyEvent.key == EKeys::L ||
            keyEvent.key == EKeys::V || keyEvent.key == EKeys::U || keyEvent.key == EKeys::N) {
            m_heldQuickKey = keyEvent.key;
        }
    }

    return FReply::Unhandled();
}

FReply SGraphPanel::onKeyUp(const Geometry& /*myGeometry*/, const FKeyEvent& keyEvent) {
    if (keyEvent.key == EKeys::Space) {
        m_isSpacePressed = false;
        setCursor(ECursorType::Arrow);
        return FReply::Handled();
    }

    if (keyEvent.key == EKeys::LeftControl || keyEvent.key == EKeys::RightControl) {
        m_isCtrlPressed = false;
        return FReply::Handled();
    }

    if (keyEvent.key == m_heldQuickKey) {
        m_heldQuickKey = EKeys::Unknown;
    }

    return FReply::Unhandled();
}

void SGraphPanel::onFocusGained() {
}

void SGraphPanel::onFocusLost(Ref<SWidget> newFocus) {
    m_isSpacePressed = false;
    m_isCtrlPressed = false;
    m_heldQuickKey = EKeys::Unknown;
    setCursor(ECursorType::Arrow);
}

// --- Selection Helpers ---

void SGraphPanel::selectNode(Ref<SGraphNode> node, bool bAppend) {
    if (!node) return;

    if (!bAppend) {
        clearSelection();
    }

    auto it = std::find(m_selectedNodes.begin(), m_selectedNodes.end(), node);
    if (it == m_selectedNodes.end()) {
        m_selectedNodes.push_back(node);
        node->setSelected(true);
        invalidateLocalOnly(EInvalidateReason::Paint);
        
        if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNodes);
    }
}

void SGraphPanel::deselectNode(Ref<SGraphNode> node) {
    if (!node) return;

    auto it = std::find(m_selectedNodes.begin(), m_selectedNodes.end(), node);
    if (it != m_selectedNodes.end()) {
        m_selectedNodes.erase(it);
        node->setSelected(false);
        invalidateLocalOnly(EInvalidateReason::Paint);
        
        if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNodes);
    }
}
void SGraphPanel::clearSelection() {
    bool bHadSelection = !m_selectedNodes.empty();
    for (auto& node : m_selectedNodes) {
        node->setSelected(false);
    }
    m_selectedNodes.clear();
    invalidateLocalOnly(EInvalidateReason::Paint);
    
    if (bHadSelection && m_onSelectionChanged) m_onSelectionChanged(m_selectedNodes);
}

void SGraphPanel::selectAll() {
    m_selectedNodes.clear();
    for (auto& nodeWidget : m_nodeWidgets) {
        nodeWidget->setSelected(true);
        m_selectedNodes.push_back(nodeWidget);
    }
    invalidateLocalOnly(EInvalidateReason::Paint);
    
    if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNodes);
}

// --- Drag & Drop ---

bool SGraphPanel::canAcceptDrop(const FDragDropEvent& event) const {
    if (event.operation && event.operation->getTag() == "BlueprintVariable") {
        return true;
    }
    return false;
}

void SGraphPanel::onDragEnter(const FDragDropEvent& event) {
}

void SGraphPanel::onDragOver(const FDragDropEvent& event) {
}

void SGraphPanel::onDragLeave() {
}

bool SGraphPanel::onDrop(const FDragDropEvent& event) {
    if (m_onDrop) {
        glm::vec2 graphPos = screenToGraph(event.mousePosition);
        return m_onDrop(event, graphPos);
    }
    return false;
}

void SGraphPanel::copySelectedNodes() {
    if (m_selectedNodes.empty()) return;

    auto& clipboard = GraphClipboard::get();
    clipboard.clear();

    // 1. Copy Nodes
    std::vector<std::string> selectedNodeIds;
    for (auto& nodeW : m_selectedNodes) {
        auto n = nodeW->getNode();
        if (!n) continue;

        selectedNodeIds.push_back(n->id);

        ClipboardNode cn;
        cn.id = n->id;
        cn.type = n->nodeType;
        cn.title = n->title;
        cn.position = n->position;
        cn.color = n->color;
        cn.icon = n->icon;
        cn.isComment = n->isComment;
        cn.isReroute = n->isReroute;
        
        // Copy Pin Default Values
        for (auto& p : n->inputPins) {
            cn.inputs.push_back({p->id, p->name, p->defaultValue});
        }
        for (auto& p : n->outputPins) {
            cn.outputs.push_back({p->id, p->name, p->defaultValue});
        }

        clipboard.nodes.push_back(cn);
    }

    // 2. Identify and Copy Internal Links
    if (m_graph) {
        for (auto& link : m_graph->getLinks()) {
            bool startSelected = std::find(selectedNodeIds.begin(), selectedNodeIds.end(), link->startPin->node->id) != selectedNodeIds.end();
            bool endSelected = std::find(selectedNodeIds.begin(), selectedNodeIds.end(), link->endPin->node->id) != selectedNodeIds.end();
            
            if (startSelected && endSelected) {
                clipboard.links.push_back({
                    link->startPin->node->id, link->startPin->id,
                    link->endPin->node->id, link->endPin->id
                });
            }
        }
    }

    // Write to standard system clipboard with prefix "EngivixBlueprintClipboard:"
    std::string jsonStr = clipboard.serialize();
    Engivix::Input::SetClipboardText("EngivixBlueprintClipboard:" + jsonStr);
}

void SGraphPanel::cutSelectedNodes() {
    copySelectedNodes();
    
    std::vector<GraphNode*> nodesToDelete;
    for (auto& nodeW : m_selectedNodes) {
        if (auto n = nodeW->getNode()) nodesToDelete.push_back(n.get());
    }
    
    if (true) {
        auto cmd = std::make_shared<Engivix::UI::DeleteNodesCommand>(m_graph.get(), nodesToDelete);
        Engivix::CommandHistory::ExecuteCommand(cmd);
    } else {
        for (auto* n : nodesToDelete) m_graph->removeNode(n);
    }
    
    clearSelection();
    syncNodeWidgets();
    if (m_onGraphChanged) m_onGraphChanged();
}

void SGraphPanel::pasteNodes(const glm::vec2& targetGraphPos) {
    auto& clipboard = GraphClipboard::get();

    // Check system clipboard for standard tag and deserialize if present
    std::string sysClipboardText = Engivix::Input::GetClipboardText();
    const std::string prefix = "EngivixBlueprintClipboard:";
    if (sysClipboardText.rfind(prefix, 0) == 0) {
        std::string jsonStr = sysClipboardText.substr(prefix.length());
        clipboard.deserialize(jsonStr);
    }

    if (clipboard.isEmpty() || !m_nodePasteFactory) return;

    // 1. Calculate offset
    // Target position is where the mouse was, we want to snap it if enabled
    glm::vec2 snappedTarget = m_bSnapToGrid ? snapPosition(targetGraphPos) : targetGraphPos;
    
    // Calculate min bound of copied nodes
    glm::vec2 minPos = clipboard.nodes[0].position;
    for (const auto& cn : clipboard.nodes) {
        minPos.x = std::min(minPos.x, cn.position.x);
        minPos.y = std::min(minPos.y, cn.position.y);
    }
    
    glm::vec2 offset = targetGraphPos - minPos;

    // 2. Instantiate new nodes and track ID mapping
    std::vector<Ref<GraphNode>> pastedNodes;
    std::map<std::string, std::string> nodeIdMap; // oldId -> newId
    std::map<std::string, std::string> pinIdMap;  // oldId -> newId

    for (const auto& cn : clipboard.nodes) {
        auto newNode = m_nodePasteFactory(cn.type, cn.position + offset);
        if (newNode) {
            newNode->title = cn.title;
            nodeIdMap[cn.id] = newNode->id;
            
            // Map pins by sequence/name to restore state
            auto mapPins = [&](const std::vector<ClipboardNode::PinData>& oldPins, auto& newPins) {
                for (size_t i = 0; i < oldPins.size() && i < newPins.size(); ++i) {
                     pinIdMap[oldPins[i].id] = newPins[i]->id;
                     newPins[i]->defaultValue = oldPins[i].defaultValue;
                }
            };
            mapPins(cn.inputs, newNode->inputPins);
            mapPins(cn.outputs, newNode->outputPins);
            
            pastedNodes.push_back(newNode);
        }
    }

    // 3. Reconstruct internal links
    std::vector<PasteNodesCommand::LinkData> pastedLinks;
    for (const auto& cl : clipboard.links) {
        if (nodeIdMap.count(cl.startNodeId) && nodeIdMap.count(cl.endNodeId)) {
            pastedLinks.push_back({
                nodeIdMap[cl.startNodeId], pinIdMap[cl.startPinId],
                nodeIdMap[cl.endNodeId], pinIdMap[cl.endPinId]
            });
        }
    }

    // 4. Push Command or Apply
    if (true) {
        auto cmd = std::make_shared<Engivix::UI::PasteNodesCommand>(m_graph.get(), pastedNodes, pastedLinks);
        Engivix::CommandHistory::ExecuteCommand(cmd);
    } else {
        for (auto& n : pastedNodes) m_graph->addNode(n);
        for (const auto& l : pastedLinks) {
             auto* startNode = m_graph->findNodeById(l.startNodeId);
             auto* endNode = m_graph->findNodeById(l.endNodeId);
             if (startNode && endNode) {
                 auto* startP = startNode->findPin(l.startPinId);
                 auto* endP = endNode->findPin(l.endPinId);
                 if (startP && endP) m_graph->addLink(startP, endP);
             }
        }
    }

    syncNodeWidgets();
    if (m_onGraphChanged) m_onGraphChanged();
    
    // Select newly pasted nodes
    clearSelection();
    for (auto& n : pastedNodes) {
        for (auto& w : m_nodeWidgets) {
            if (w->getNode().get() == n.get()) {
                selectNode(w, true);
                break;
            }
        }
    }
}

void SGraphPanel::duplicateSelectedNodes() {
    copySelectedNodes();
    glm::vec2 dropPos = {0.0f, 0.0f};
    if (!m_selectedNodes.empty()) {
        dropPos = m_selectedNodes[0]->getNode()->position + glm::vec2(20.0f, 20.0f);
    }
    pasteNodes(dropPos);
}

void SGraphPanel::deleteSelectedNodes() {
    if (m_selectedNodes.empty()) return;

    if (true) {
        std::vector<GraphNode*> nodesToDelete;
        for (auto& w : m_selectedNodes) {
            if (auto n = w->getNode()) {
                if (n->nodeType == "MaterialOutput") continue; // Never delete Master Material Output
                nodesToDelete.push_back(n.get());
            }
        }
        if (nodesToDelete.empty()) return;
        auto cmd = std::make_shared<Engivix::UI::DeleteNodesCommand>(m_graph.get(), nodesToDelete);
        Engivix::CommandHistory::ExecuteCommand(cmd);
        clearSelection();
        syncNodeWidgets();
        if (m_onGraphChanged) m_onGraphChanged();
    } else if (m_onDeleteRequested) {
        m_onDeleteRequested(m_selectedNodes);
    }
}

void SGraphPanel::paintWatermark(const PaintContext& context, const Geometry& allottedGeometry) const {
    if (m_watermarkText.empty()) return;

    const auto* render = allottedGeometry.tryGetRender();
    if (!render) return;

    // UE5-style: Large faded text anchored to the bottom-right of the viewport
    auto font = TextUtils::getActiveFont(nullptr);
    if (!font) return;

    // Measure text width at default size, then position from bottom-right
    float textWidth = TextUtils::measureTextWidth(nullptr, m_watermarkText);
    float lineHeight = TextUtils::getLineHeight(nullptr);

    // Scale the text to be about 5x larger for the watermark effect
    float scale = 5.0f;
    float scaledWidth = textWidth * scale;
    float scaledHeight = lineHeight * scale;

    float x = render->absolutePosition.x + render->size.x - scaledWidth - 40.0f;
    float y = render->absolutePosition.y + render->size.y - scaledHeight - 30.0f;

    // Clamp so it doesn't go off the left side
    if (x < render->absolutePosition.x + 20.0f) x = render->absolutePosition.x + 20.0f;

    // Draw each character scaled up to create a large watermark
    float fontScale = TextUtils::getFontScale(font);
    float cursorX = x;
    for (char c : m_watermarkText) {
        const CharData* cd = font->getCharData(c);
        if (!cd) continue;

        glm::vec4 charRect = {
            cursorX + cd->x0 * fontScale * scale,
            y + cd->y0 * fontScale * scale,
            (cd->x1 - cd->x0) * fontScale * scale,
            (cd->y1 - cd->y0) * fontScale * scale
        };

        glm::vec4 uvRect = {
            cd->u0,
            cd->v0,
            cd->u1 - cd->u0,
            cd->v1 - cd->v0
        };

        context.renderer.drawTexturedRect(charRect, uvRect,
            font->getAtlasTexture(), m_watermarkColor, font->isSDF());

        cursorX += cd->xAdvance * fontScale * scale;
    }
}

void SGraphPanel::paintZoomIndicator(const PaintContext& context, const Geometry& allottedGeometry) const {
    const auto* render = allottedGeometry.tryGetRender();
    if (!render) return;

    // Format zoom as percentage
    int zoomPercent = static_cast<int>(m_zoom * 100.0f);
    std::string zoomText = std::to_string(zoomPercent) + "%";

    // Measure text
    float textWidth = TextUtils::measureTextWidth(nullptr, zoomText);
    float lineHeight = TextUtils::getLineHeight(nullptr);

    float padding = 8.0f;
    float bgWidth = textWidth + padding * 2;
    float bgHeight = lineHeight + padding * 2;
    float x = render->absolutePosition.x + render->size.x - bgWidth - 10.0f;
    float y = render->absolutePosition.y + render->size.y - bgHeight - 10.0f;

    // Semi-transparent background pill
    context.renderer.drawRoundedRect({x, y, bgWidth, bgHeight}, {0.0f, 0.0f, 0.0f, 0.5f}, 4.0f);
    // Draw text
    TextUtils::drawText(context.renderer, nullptr, zoomText,
        x + padding, y + padding, {1.0f, 1.0f, 1.0f, 0.6f});
}

void SGraphPanel::setActiveDebugNode(const std::string& nodeId) {
    if (m_graph && !m_activeDebugNode.empty() && m_activeDebugNode != nodeId) {
        for (const auto& link : m_graph->getLinks()) {
            if (link->startPin && link->endPin && link->startPin->node && link->endPin->node) {
                if (link->startPin->node->id == m_activeDebugNode && link->endPin->node->id == nodeId) {
                    m_linkExecutionTimes[link->id] = m_animationTime;
                }
            }
        }
    }

    m_activeDebugNode = nodeId;
    m_nodeExecutionTimes[nodeId] = m_animationTime;
    invalidateLocalOnly(EInvalidateReason::Paint);
}

void SGraphPanel::onTick(float deltaTime) {
    SPanel::onTick(deltaTime);
    m_animationTime += deltaTime;
    invalidateLocalOnly(EInvalidateReason::Paint);
    if (m_onTickCallback) {
        m_onTickCallback(deltaTime);
    }
}

bool SGraphPanel::needsTick() const {
    return true; // Always tick to animate wire connections smoothly
}

void SGraphPanel::zoomToFit() {
    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    const auto& nodesToFit = m_selectedNodes.empty() ? m_nodeWidgets : m_selectedNodes;
    if (nodesToFit.empty()) return;

    for (auto& nw : nodesToFit) {
        if (auto n = nw->getNode()) {
            minX = std::min(minX, n->position.x);
            maxX = std::max(maxX, n->position.x + (n->isComment ? n->size.x : 200.0f));
            minY = std::min(minY, n->position.y);
            maxY = std::max(maxY, n->position.y + (n->isComment ? n->size.y : 100.0f));
        }
    }
    if (minX < maxX && minY < maxY) {
        glm::vec2 size = getAllottedGeometry().size();
        if (size.x > 50.0f && size.y > 50.0f) {
            float graphW = (maxX - minX) + 160.0f;
            float graphH = (maxY - minY) + 160.0f;
            float targetZoom = std::clamp(std::min(size.x / graphW, size.y / graphH), 0.25f, 1.25f);
            m_zoom = targetZoom;
            glm::vec2 centerGraph = glm::vec2(minX + maxX, minY + maxY) * 0.5f;
            m_panOffset = (size * 0.5f) / m_zoom - centerGraph;
            invalidateLayout();
        }
    }
}

void SGraphPanel::alignSelectedNodes(bool horizontally) {
    if (m_selectedNodes.size() < 2) return;
    auto firstNode = m_selectedNodes[0]->getNode();
    if (!firstNode) return;

    float targetCoord = horizontally ? firstNode->position.y : firstNode->position.x;
    for (size_t i = 1; i < m_selectedNodes.size(); ++i) {
        if (auto n = m_selectedNodes[i]->getNode()) {
            if (horizontally) n->position.y = targetCoord;
            else n->position.x = targetCoord;
        }
    }
    syncNodeWidgets();
    if (m_onGraphChanged) m_onGraphChanged();
}


void SGraphPanel::autoArrangeNodes() {
    if (!m_graph) return;

    // 1. Determine which nodes to arrange
    std::vector<Ref<GraphNode>> targetNodes;
    if (m_selectedNodes.size() > 1) {
        for (auto& sn : m_selectedNodes) {
            if (auto n = sn->getNode()) {
                if (!n->isComment) targetNodes.push_back(n);
            }
        }
    }

    // If no multi-selection, format all non-comment nodes in the graph
    if (targetNodes.empty()) {
        for (auto& n : m_graph->getNodes()) {
            if (!n->isComment) targetNodes.push_back(n);
        }
    }

    if (targetNodes.size() < 2) return;

    // Fast lookup set of target node pointers
    std::unordered_set<GraphNode*> targetSet;
    for (auto& n : targetNodes) targetSet.insert(n.get());

    // 2. Build adjacency (DAG) from links within target nodes
    std::unordered_map<GraphNode*, std::vector<GraphNode*>> adj;
    std::unordered_map<GraphNode*, std::vector<GraphNode*>> revAdj;
    std::unordered_map<GraphNode*, int> inDegree;
    for (auto* n : targetSet) inDegree[n] = 0;

    for (const auto& link : m_graph->getLinks()) {
        if (!link || !link->startPin || !link->endPin) continue;
        auto* srcNode = link->startPin->node;
        auto* dstNode = link->endPin->node;
        if (!srcNode || !dstNode || srcNode == dstNode) continue;
        if (targetSet.count(srcNode) && targetSet.count(dstNode)) {
            adj[srcNode].push_back(dstNode);
            revAdj[dstNode].push_back(srcNode);
            inDegree[dstNode]++;
        }
    }

    // 3. Layer Assignment (Longest Path with Cycle Detection)
    std::unordered_map<GraphNode*, int> layerMap;
    for (auto* n : targetSet) layerMap[n] = 0;

    std::unordered_set<GraphNode*> visited;
    std::unordered_set<GraphNode*> inStack;
    std::vector<std::pair<GraphNode*, GraphNode*>> backEdges;

    std::function<void(GraphNode*)> dfsCycleDetect = [&](GraphNode* u) {
        visited.insert(u);
        inStack.insert(u);
        for (auto* v : adj[u]) {
            if (inStack.count(v)) {
                backEdges.push_back({u, v});
            } else if (!visited.count(v)) {
                dfsCycleDetect(v);
            }
        }
        inStack.erase(u);
    };

    for (auto* n : targetSet) {
        if (!visited.count(n)) dfsCycleDetect(n);
    }

    for (auto& edge : backEdges) {
        auto& neighbours = adj[edge.first];
        neighbours.erase(std::remove(neighbours.begin(), neighbours.end(), edge.second), neighbours.end());
        inDegree[edge.second]--;
    }

    std::queue<GraphNode*> q;
    for (auto* n : targetSet) {
        if (inDegree[n] <= 0) {
            q.push(n);
            layerMap[n] = 0;
        }
    }

    if (q.empty()) {
        for (auto* n : targetSet) q.push(n);
    }

    while (!q.empty()) {
        auto* u = q.front();
        q.pop();
        int currentLayer = layerMap[u];

        for (auto* v : adj[u]) {
            if (currentLayer + 1 > layerMap[v]) {
                layerMap[v] = currentLayer + 1;
            }
            inDegree[v]--;
            if (inDegree[v] == 0) {
                q.push(v);
            }
        }
    }

    std::map<int, std::vector<GraphNode*>> layers;
    int maxLayer = 0;
    for (auto* n : targetSet) {
        int l = layerMap[n];
        layers[l].push_back(n);
        if (l > maxLayer) maxLayer = l;
    }

    // 4. In-layer ordering (Barycentric heuristic)
    for (int l = 1; l <= maxLayer; ++l) {
        auto& layerNodes = layers[l];
        std::sort(layerNodes.begin(), layerNodes.end(), [&](GraphNode* a, GraphNode* b) {
            float sumYa = 0.0f;
            int countA = 0;
            for (auto* p : revAdj[a]) {
                sumYa += p->position.y;
                countA++;
            }
            float avgYa = countA > 0 ? (sumYa / countA) : a->position.y;

            float sumYb = 0.0f;
            int countB = 0;
            for (auto* p : revAdj[b]) {
                sumYb += p->position.y;
                countB++;
            }
            float avgYb = countB > 0 ? (sumYb / countB) : b->position.y;

            return avgYa < avgYb;
        });
    }

    // 5. Position Assignment
    float minX = std::numeric_limits<float>::max();
    float minY = std::numeric_limits<float>::max();
    for (auto* n : targetSet) {
        minX = std::min(minX, n->position.x);
        minY = std::min(minY, n->position.y);
    }
    if (minX > 100000.0f) { minX = 100.0f; minY = 100.0f; }

    const float kNodeWidth = 240.0f;
    const float kColumnSpacing = 80.0f;
    const float kRowSpacing = 40.0f;

    std::vector<Engivix::UI::MoveNodesCommand::NodeMove> moves;

    float currentX = minX;
    for (int l = 0; l <= maxLayer; ++l) {
        auto& layerNodes = layers[l];
        float maxColWidth = kNodeWidth;
        for (auto* n : layerNodes) {
            if (n->size.x > maxColWidth) maxColWidth = n->size.x;
        }

        float currentY = minY;
        for (auto* n : layerNodes) {
            glm::vec2 oldPos = n->position;
            glm::vec2 newPos = glm::vec2(currentX, currentY);
            if (m_bSnapToGrid) newPos = snapPosition(newPos);

            if (glm::distance(oldPos, newPos) > 1.0f) {
                moves.push_back({n->id, oldPos, newPos});
                n->position = newPos;
            }

            float nodeH = n->size.y > 50.0f ? n->size.y : 120.0f;
            currentY += nodeH + kRowSpacing;
        }

        currentX += maxColWidth + kColumnSpacing;
    }

    if (!moves.empty()) {
        auto cmd = std::make_shared<Engivix::UI::MoveNodesCommand>(m_graph.get(), moves);
        Engivix::CommandHistory::ExecuteCommand(cmd);
    }

    syncNodeWidgets();
    if (m_onGraphChanged) m_onGraphChanged();
}

} // namespace Engivix::UI
