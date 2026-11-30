#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "GraphNodes/Core/Graph.h"
#include "SGraphNode.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "GraphNodes/Core/GraphStyles.h"
#include <map>
#include <unordered_map>
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "Engivix/Core/CommandHistory.h"

namespace Engivix::UI {

class ENG_UI_EDITOR_API SGraphPanel : public SPanel {
public:
    using Ptr = Ref<SGraphPanel>;
    
    SGraphPanel();
    
    // Set the graph data model
    void setGraph(Ref<Graph> graph);

    using FStringPinDefaultValueWidgetFactory = SGraphNode::FStringPinDefaultValueWidgetFactory;
    SGraphPanel& stringPinDefaultValueWidgetFactory(FStringPinDefaultValueWidgetFactory factory) {
        m_stringPinDefaultValueWidgetFactory = std::move(factory);
        for (auto& nodeWidget : m_nodeWidgets) {
            nodeWidget->setStringPinDefaultValueWidgetFactory(m_stringPinDefaultValueWidgetFactory);
        }
        return *this;
    }
    
    // Sync node widgets with graph model
    void syncNodeWidgets();

    // SWidget Overrides
    virtual Slot& addSlot() override {
         return m_dummySlot;
    }

    void onPaint(const PaintContext& context) const override;
    void onArrangeChildren(const Geometry& allottedGeometry) override;
    glm::vec2 computeDesiredSize() const override;
    void onTick(float deltaTime) override;
    bool needsTick() const override;
    
    // Input Handling
    FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override;
    void onMouseEnter(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    void onMouseLeave(const FMouseEvent& mouseEvent) override;
    
    // Key Handling
    FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    FReply onKeyUp(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    
    // Focus
    bool isFocusable() const override { return true; }
    void onFocusGained() override;
    void onFocusLost(Ref<SWidget> newFocus = nullptr) override;
    
    // Hit testing - always return this panel if point is inside to capture all input
    Ref<SWidget> hitTestChildren(const glm::vec2& point) override;
    
    // Canvas manages children and solves them manually; do not let global Yoga recurse or manage node widgets
    virtual bool shouldYogaRecurseChildren() const override { return false; }
    virtual bool isLayoutIsolated() const override { return true; }

    // Prevent Yoga from managing graph nodes (we manually solve them)
    void onVisitChildren(std::function<void(Ref<SWidget>)> visitor) override {
        // Iterate m_children but skip nodes
        for (auto& child : getChildren()) {
            bool isNode = false;
            for (auto& node : m_nodeWidgets) {
                if (node == child) { isNode = true; break; }
            }
            if (!isNode) visitor(child);
        }
    }

    // Drag & Drop
    bool canAcceptDrop(const FDragDropEvent& event) const override;
    void onDragEnter(const FDragDropEvent& event) override;
    void onDragOver(const FDragDropEvent& event) override;
    void onDragLeave() override;
    bool onDrop(const FDragDropEvent& event) override;
    
    // Viewport control
    void setZoom(float zoom) { 
        m_zoom = std::clamp(zoom, FGraphStyles::GetPanelStyle().MinZoom, FGraphStyles::GetPanelStyle().MaxZoom); 
        invalidateLayout(); 
    }
    float getZoom() const { return m_zoom; }
    void setPanOffset(const glm::vec2& offset) { m_panOffset = offset; invalidateLayout(); }
    glm::vec2 getPanOffset() const { return m_panOffset; }
    
    // Grid settings
    void setShowGrid(bool show) { m_showGrid = show; }
    SGraphPanel& showGrid(bool show) { m_showGrid = show; return *this; }
    SGraphPanel& gridSpacing(float spacing) { m_gridSpacing = spacing; return *this; }
    SGraphPanel& snapToGrid(bool snap) { m_bSnapToGrid = snap; return *this; }
    
    // Watermark (UE5-style background label like "MATERIAL")
    SGraphPanel& watermarkText(const std::string& text) { m_watermarkText = text; return *this; }
    SGraphPanel& watermarkColor(const glm::vec4& color) { m_watermarkColor = color; return *this; }
    
    // Zoom indicator
    SGraphPanel& showZoomIndicator(bool show) { m_showZoomIndicator = show; return *this; }
    
    // Play mode simulating visual state
    SGraphPanel& setSimulating(bool simulating) { m_isSimulating = simulating; invalidateLayout(); return *this; }
    bool isSimulating() const { return m_isSimulating; }

    // Debugger visual state
    void setActiveDebugNode(const std::string& nodeId);
    
    // Node widget management
    Ref<Graph> getGraph() const { return m_graph; }
    const std::vector<Ref<SGraphNode>>& getNodeWidgets() const { return m_nodeWidgets; }
    
    void addNodeWidget(Ref<SGraphNode> widget) {
        widget->positionAbsolute();
        m_nodeWidgets.push_back(widget);
        addChild(widget);
    }
    
    // Selection management
    const std::vector<Ref<SGraphNode>>& getSelectedNodes() const { return m_selectedNodes; }
    void selectNode(Ref<SGraphNode> node, bool bAppend = false);
    void deselectNode(Ref<SGraphNode> node);
    void clearSelection();
    void selectAll();
    
    // Context menu callback (right-click at graph position)
    using FOnContextMenu = std::function<void(const glm::vec2& graphPos)>;
    SGraphPanel& onContextMenu(FOnContextMenu callback) {
        m_onContextMenu = std::move(callback);
        return *this;
    }

    // Pin context menu callback (right-click on a pin)
    using FOnPinContextMenu = std::function<void(Ref<SGraphPin> pin, const glm::vec2& screenPos)>;
    SGraphPanel& onPinContextMenu(FOnPinContextMenu callback) {
        m_onPinContextMenu = std::move(callback);
        return *this;
    }

    // Tick callback
    using FOnTick = std::function<void(float deltaTime)>;
    SGraphPanel& onTick(FOnTick callback) {
        m_onTickCallback = std::move(callback);
        return *this;
    }
 
    // Deletion callback
    using FOnDeleteRequested = std::function<void(const std::vector<Ref<SGraphNode>>& nodes)>;
    SGraphPanel& onDeleteRequested(FOnDeleteRequested callback) {
        m_onDeleteRequested = std::move(callback);
        return *this;
    }
 
    // Drop callback
    using FOnDrop = std::function<bool(const FDragDropEvent& event, const glm::vec2& graphPos)>;
    SGraphPanel& onDrop(FOnDrop callback) {
        m_onDrop = std::move(callback);
        return *this;
    }
    
    // Connection dropped on canvas callback (Drag-to-Spawn)
    using FOnConnectionDroppedOnCanvas = std::function<void(Ref<SGraphPin> pin, const glm::vec2& screenPos, const glm::vec2& graphPos)>;
    SGraphPanel& onConnectionDroppedOnCanvas(FOnConnectionDroppedOnCanvas callback) {
        m_onConnectionDroppedOnCanvas = std::move(callback);
        return *this;
    }
    // Graph changed callback
    using FOnGraphChanged = std::function<void()>;
    SGraphPanel& onGraphChanged(FOnGraphChanged callback) {
        m_onGraphChanged = std::move(callback);
        return *this;
    }
    
    // Selection changed callback
    using FOnSelectionChanged = std::function<void(const std::vector<Ref<SGraphNode>>& nodes)>;
    SGraphPanel& onSelectionChanged(FOnSelectionChanged callback) {
        m_onSelectionChanged = std::move(callback);
        return *this;
    }
    
    // Expose screenToGraph for external use
    glm::vec2 screenToGraphPos(const glm::vec2& screenPos) const { return screenToGraph(screenPos); }

    // Copy/Paste
    void copySelectedNodes();
    void cutSelectedNodes();
    void pasteNodes(const glm::vec2& targetGraphPos);
    void duplicateSelectedNodes();
    void deleteSelectedNodes();
    glm::vec2 snapPosition(const glm::vec2& pos) const;

    // Node Factory for pasting (allows host to create concrete node types)
    using FNodePasteFactory = std::function<Ref<GraphNode>(const std::string& type, const glm::vec2& pos)>;
    SGraphPanel& nodePasteFactory(FNodePasteFactory factory) {
        m_nodePasteFactory = std::move(factory);
        return *this;
    }

    // UE5 Canvas Navigation & Alignment
    void zoomToFit();
    void alignSelectedNodes(bool horizontally = true);
    void autoArrangeNodes();

    // Quick node spawn callback (B+click for Branch, S+click for Sequence, etc.)
    using FOnQuickSpawnNode = std::function<bool(EKeys key, const glm::vec2& graphPos)>;
    SGraphPanel& onQuickSpawn(FOnQuickSpawnNode callback) {
        m_onQuickSpawn = std::move(callback);
        return *this;
    }

protected:
    void paintGrid(const PaintContext& context, const Geometry& allottedGeometry) const;
    void paintConnections(const PaintContext& context, const Geometry& allottedGeometry) const;
    void paintWatermark(const PaintContext& context, const Geometry& allottedGeometry) const;
    void paintZoomIndicator(const PaintContext& context, const Geometry& allottedGeometry) const;
    
    // Coordinate conversion
    glm::vec2 screenToGraph(const glm::vec2& screenPos) const;
    glm::vec2 graphToScreen(const glm::vec2& graphPos) const;
    
    Ref<Graph> m_graph;
    
    // View state
    float m_zoom = 1.0f;
    glm::vec2 m_panOffset = {0.0f, 0.0f};
    bool m_showGrid = true;
    float m_gridSpacing = FGraphStyles::GetPanelStyle().GridSpacing;
    float m_animationTime = 0.0f;
    bool m_bSnapToGrid = true;
    
    // Watermark
    std::string m_watermarkText;
    glm::vec4 m_watermarkColor = {1.0f, 1.0f, 1.0f, 0.04f};
    
    // Zoom indicator
    bool m_showZoomIndicator = false;
    
    bool m_isSimulating = false;
    std::string m_activeDebugNode;
    std::unordered_map<std::string, float> m_nodeExecutionTimes;
    std::unordered_map<std::string, float> m_linkExecutionTimes;
    
    // Input state
    bool m_isPanning = false;
    bool m_isSpacePressed = false;
    bool m_isCtrlPressed = false;
    glm::vec2 m_lastMousePos = {0.0f, 0.0f};
    float m_lastClickTime = -10.0f;
    
    // Node dragging state
    Ref<SGraphNode> m_draggedNode = nullptr;
    glm::vec2 m_dragOffset = {0.0f, 0.0f};
    glm::vec2 m_dragStartMousePos = {0.0f, 0.0f};
 
    // Connection dragging state
    bool m_isDraggingConnection = false;
    Ref<SGraphPin> m_dragStartPin = nullptr;
    glm::vec2 m_dragCurrentPos = {0.0f, 0.0f};
    
    // Node widget cache/map
    // We need to keep SGraphNode widgets in sync with Graph::Nodes
    // For simplicity in this first pass, we might rebuild children on setGraph
    // or dirty check.
    std::vector<Ref<SGraphNode>> m_nodeWidgets;
    
    // Pin widget cache for O(1) lookup during rendering
    std::unordered_map<std::string, Ref<SGraphPin>> m_pinWidgetMap;
    
    // Currently hovered pin (for cursor feedback)
    Ref<SGraphPin> m_hoveredPin = nullptr;
    
    // Selection state
    std::vector<Ref<SGraphNode>> m_selectedNodes;
    bool m_isBoxSelecting = false;
    glm::vec2 m_boxSelectionStart = {0.0f, 0.0f};
    glm::vec2 m_boxSelectionEnd = {0.0f, 0.0f};
    
    // Callbacks
    FOnContextMenu m_onContextMenu;
    FOnPinContextMenu m_onPinContextMenu;
    FOnDeleteRequested m_onDeleteRequested;
    FOnDrop m_onDrop;
    FOnGraphChanged m_onGraphChanged;
    FStringPinDefaultValueWidgetFactory m_stringPinDefaultValueWidgetFactory;
    FOnSelectionChanged m_onSelectionChanged;
    FOnTick m_onTickCallback;
    FOnConnectionDroppedOnCanvas m_onConnectionDroppedOnCanvas;
    
    std::map<Engivix::UI::GraphNode*, glm::vec2> m_initialNodePositions;
    FNodePasteFactory m_nodePasteFactory;
    EKeys m_heldQuickKey = EKeys::Unknown;
    FOnQuickSpawnNode m_onQuickSpawn;

    Slot m_dummySlot;
};

} // namespace Engivix::UI




