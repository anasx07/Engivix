#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Core/Styles/DataStyles.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include <functional>
#include <memory>
#include <unordered_set>
#include "EngivixUI/Runtime/Text/TextUtils.h"

#include "Engivix/Core/RefCounted.h"
#include "Engivix/Core/Ref.h"

namespace Engivix::UI {

// Forward declaration
class SScrollBox;

// ============================================================================
// FTreeNode - Single node in tree hierarchy
// ============================================================================
struct ENG_UI_CORE_API FTreeNode : public RefCounted {
    std::string id;
    std::string label;
    std::string icon;                              // Optional icon identifier
    glm::vec4 iconColor = {-1, -1, -1, -1};        // Optional specific tint color. If negative alpha, use default.
    bool expanded = false;
    bool selected = false;
    bool enabled = true;
    
    std::vector<Ref<FTreeNode>> children;
    WeakRef<FTreeNode> parent;
    
    // Arbitrary string-based attributes for designer extensions (e.g. anchors, size, layout)
    std::map<std::string, std::string> attributes;
    
    // User data (for associating with domain objects)
    void* userData = nullptr;
    
    Ref<FTreeNode> shared_from_this() { return Ref<FTreeNode>(this); }
    WeakRef<FTreeNode> weak_from_this() { return WeakRef<FTreeNode>(this); }
    FTreeNode() = default;
    FTreeNode(const std::string& l) : id(l), label(l) {}
    FTreeNode(const std::string& i, const std::string& l) : id(i), label(l) {}
    
    // Add child
    Ref<FTreeNode> addChild(const std::string& label);
    Ref<FTreeNode> addChild(const std::string& id, const std::string& label);
    void addChild(Ref<FTreeNode> child);
    
    // Remove child
    void removeChild(const std::string& id);
    
    // Helpers
    bool hasChildren() const { return !children.empty(); }
    int getDepth() const;
    
    // Toggle expand
    void toggle() { expanded = !expanded; }
    void expand() { expanded = true; }
    void collapse() { expanded = false; }
    
    // Expand all parents (to make this node visible)
    void reveal();
};

// ============================================================================
// STreeView - Hierarchical expandable tree widget
// ============================================================================
enum class EDropPosition {
    None,
    Above,
    Below,
    Onto
};

class ENG_UI_CORE_API STreeView : public SCompoundWidget {
    friend class STreeContent; // Internal content helper needs access
public:
    STreeView();
    virtual ~STreeView();
    
    // Set root nodes
    STreeView& setRoots(const std::vector<Ref<FTreeNode>>& roots);
    STreeView& roots(const std::vector<Ref<FTreeNode>>& r) { return setRoots(r); }
    STreeView& addRoot(Ref<FTreeNode> node);
    STreeView& addRoot(const std::string& label);
    
    // Clear all
    void clear();
    
    // Get roots
    std::vector<Ref<FTreeNode>>& getRoots() { return m_roots; }
    
    // Selection
    Ref<FTreeNode> getSelectedNode() const { return m_selectedNode; }
    std::vector<Ref<FTreeNode>> getSelectedNodes() const;
    
    void selectNode(Ref<FTreeNode> node, bool bUpdateSelectedFlag = true);
    void selectById(const std::string& id);
    void selectAll();
    void clearSelection();
    bool isNodeSelected(Ref<FTreeNode> node) const;
    std::vector<std::string> getSelectedIds() const;
    void selectByIds(const std::vector<std::string>& ids);

    // Filtering & Search
    STreeView& setFilterText(const std::string& filter);
    const std::string& getFilterText() const { return m_filterText; }
    STreeView& clearFilter();
    bool isFiltered() const { return !m_filterText.empty(); }
    
    // Find node by ID
    Ref<FTreeNode> findNode(const std::string& id) const;
    
    // Style setter - unified fluent API (no more pointer overload)
    STreeView& style(const FTreeViewStyle& s) { m_style = s; return *this; }
    
    // Size
    STreeView& size(float w, float h) { m_width = w; m_height = h; return *this; }
    
    // Callbacks
    STreeView& onSelectionChanged(std::function<void(Ref<FTreeNode>, EInputMods)> callback) {
        m_onSelectionChanged = callback;
        return *this;
    }
    STreeView& onMultiSelectionChanged(std::function<void(const std::vector<Ref<FTreeNode>>&, EInputMods)> callback) {
        m_onMultiSelectionChanged = callback;
        return *this;
    }
    STreeView& onChanged(std::function<void(Ref<FTreeNode>, EInputMods)> callback) { return onSelectionChanged(callback); }
    STreeView& onChanged(std::function<void(Ref<FTreeNode>)> callback) {
        m_onSelectionChanged = [callback](Ref<FTreeNode> node, EInputMods) { callback(node); };
        return *this;
    }
    
    STreeView& onNodeExpanded(std::function<void(Ref<FTreeNode>)> callback) {
        m_onNodeExpanded = callback;
        return *this;
    }
    
    STreeView& onNodeCollapsed(std::function<void(Ref<FTreeNode>)> callback) {
        m_onNodeCollapsed = callback;
        return *this;
    }
    
    STreeView& onNodeDoubleClick(std::function<void(Ref<FTreeNode>)> callback) {
        m_onNodeDoubleClick = callback;
        return *this;
    }

    STreeView& onContextMenu(std::function<void(Ref<FTreeNode>, glm::vec2)> callback) {
        m_onContextMenu = std::move(callback);
        return *this;
    }

    STreeView& onNodeClicked(std::function<void(Ref<FTreeNode>)> callback) {
        m_onNodeClicked = std::move(callback);
        return *this;
    }

    STreeView& onNodeDropped(std::function<void(Ref<FTreeNode>, Ref<FTreeNode>, EDropPosition)> callback) {
        m_onNodeDropped = callback;
        return *this;
    }

    using FOnNodeDragDetected = std::function<std::shared_ptr<FDragDropOperation>(Ref<FTreeNode>, const FDragDropEvent&)>;
    STreeView& onNodeDragDetected(FOnNodeDragDetected callback) {
        m_onNodeDragDetected = std::move(callback);
        return *this;
    }

    STreeView& onBackgroundClick(std::function<void()> callback) {
        m_onBackgroundClick = callback;
        return *this;
    }
    
    STreeView& onNodeVisibilityChanged(std::function<void(Ref<FTreeNode>)> callback) {
        m_onNodeVisibilityChanged = callback;
        return *this;
    }

    STreeView& onNodeLockChanged(std::function<void(Ref<FTreeNode>)> callback) {
        m_onNodeLockChanged = callback;
        return *this;
    }
    
    // Font
    STreeView& font(std::shared_ptr<IFontRenderer> fr) {
        m_fontRenderer = std::move(fr);
        return *this;
    }
    
    // Expand/collapse all
    void expandAll();
    void collapseAll();
    void forEachNode(std::function<void(Ref<FTreeNode>)> fn);
    
    // Performance Optimization - Cached Visible Nodes
    std::vector<Ref<FTreeNode>> getVisibleNodes() const;

    // Navigation & Scrolling
    void selectNextNode();
    void selectPrevNode();
    Ref<SScrollBox> getScrollBox() const { return m_scrollBox; }
    float getScrollOffset() const;
    void setScrollOffset(float offset);
    void scrollToNode(Ref<FTreeNode> node);
    
    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override;
    
    // --- Mouse Input ---
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual void onDrag(const glm::vec2& mousePos) override;
    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override;

    // --- Slate Drag & Drop ---
    using SCompoundWidget::onDrop;
    using SCompoundWidget::onCanAcceptDrop;
    using SCompoundWidget::onDragDetected;
    using SCompoundWidget::onDragEnter;
    using SCompoundWidget::onDragLeave;
    virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override;
    virtual bool canAcceptDrop(const FDragDropEvent& event) const override;
    virtual void onDragEnter(const FDragDropEvent& event) override;
    virtual void onDragOver(const FDragDropEvent& event) override;
    virtual void onDragLeave() override;
    virtual bool onDrop(const FDragDropEvent& event) override;

    
    // --- Keyboard ---
    virtual bool isLayoutIsolated() const override { return false; }
    virtual bool canBeCulledByPaint() const override { return false; }
    virtual bool isFocusable() const override { return true; }
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    
    // --- Painting ---
    // --- Painting ---
    virtual void onPaint(const PaintContext& context) const override;
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    
    // Explicit override to ensure correct hit testing behavior
    virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override;

    // Check if currently box selecting
    bool isBoxSelecting() const { return m_isBoxSelecting; }

    // Hit-testing helper
    Ref<FTreeNode> getNodeAtPosition(const glm::vec2& pos) const;
    
private:
    float drawNode(const PaintContext& context, Ref<FTreeNode> node, float x, float y) const;
    std::pair<Ref<FTreeNode>, float> getNodeAtPositionRecursive(
        Ref<FTreeNode> node, const glm::vec2& pos, float y) const;
    bool isInExpandIcon(const glm::vec2& pos, Ref<FTreeNode> node) const;
    bool isInEyeIcon(const glm::vec2& pos, Ref<FTreeNode> node, float nodeY) const;
    bool isInLockIcon(const glm::vec2& pos, Ref<FTreeNode> node, float nodeY) const;
    Ref<FTreeNode> findNodeRecursive(Ref<FTreeNode> node, const std::string& id) const;
    
    //=========================================================================
    // Performance Optimization - Cached Visible Nodes
    //=========================================================================
    void updateVisibleNodesCache() const;

    std::vector<Ref<FTreeNode>> m_roots;
    std::string m_filterText;
    Ref<FTreeNode> m_selectedNode;
    Ref<FTreeNode> m_selectionAnchorNode;
    Ref<FTreeNode> m_hoveredNode;

    // Visible nodes cache - mutable to allow lazy updates in const methods
    mutable std::vector<Ref<FTreeNode>> m_cachedVisibleNodes;
    mutable std::unordered_set<const FTreeNode*> m_cachedFilteredSet;
    mutable bool m_visibleNodesCacheDirty = true;
    
    FTreeViewStyle m_style;
    
    float m_width = 250.0f;
    float m_height = 300.0f;
    
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    mutable glm::vec2 m_lastMousePos{0, 0};
    
    std::function<void(Ref<FTreeNode>, EInputMods)> m_onSelectionChanged;
    std::function<void(const std::vector<Ref<FTreeNode>>&, EInputMods)> m_onMultiSelectionChanged;
    std::function<void(Ref<FTreeNode>)> m_onNodeExpanded;
    std::function<void(Ref<FTreeNode>)> m_onNodeCollapsed;
    std::function<void(Ref<FTreeNode>)> m_onNodeDoubleClick;
    std::function<void(Ref<FTreeNode>, glm::vec2)> m_onContextMenu; // (node, screenPos)
    std::function<void(Ref<FTreeNode>)> m_onNodeClicked;
    std::function<void(Ref<FTreeNode>, Ref<FTreeNode>, EDropPosition)> m_onNodeDropped; // (dragged, target, position)
    FOnNodeDragDetected m_onNodeDragDetected;
    std::function<void()> m_onBackgroundClick;
    std::function<void(Ref<FTreeNode>)> m_onNodeVisibilityChanged;
    std::function<void(Ref<FTreeNode>)> m_onNodeLockChanged;
    
    // Drag and Drop
    Ref<FTreeNode> m_draggedNode;
    glm::vec2 m_dragStartPos{0, 0};
    bool m_isDraggingNode = false;
    Ref<FTreeNode> m_dropTarget;
    EDropPosition m_dropPosition = EDropPosition::None;

    // Standardized Scrollbox Internal
    Ref<SScrollBox> m_scrollBox;
    Ref<STreeContent> m_treeContent;

    // Marquee Selection
    bool m_isBoxSelecting = false;
    glm::vec2 m_boxSelectStart{0, 0};
    glm::vec2 m_boxSelectEnd{0, 0};
    bool m_potentialBackgroundClick = false; // Track if we pressed down on background

    void updateBoxSelection(bool addToSelection);
public:
    // Performance Optimization - Force cache refresh if nodes changed externally
    void invalidateVisibleNodesCache() const;
};

} // namespace Engivix::UI





