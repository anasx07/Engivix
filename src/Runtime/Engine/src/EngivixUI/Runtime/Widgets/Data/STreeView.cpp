#include "STreeView.h"
#include <algorithm>
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Renderer/FSlateWindowElementList.h"

namespace Engivix::UI {

// ============================================================================
// STreeContent - Internal widget for the tree area inside the scroll box
// ============================================================================
class STreeContent : public SWidget {
public:
    STreeContent(STreeView* owner) : m_owner(owner) {
        setFocusable(false); // Parent STreeView handles focus
    }

    void detach() {
        m_owner = nullptr;
    }

    virtual bool canBeCulledByPaint() const override {
        return false;
    }

    virtual glm::vec2 computeContentSize() const override {
        if (!m_owner) return {0, 0};
        float width = m_owner->m_width;
        if (m_owner->getGeometry().size().x > 0.0f) {
            width = m_owner->getGeometry().size().x;
        }
        float contentHeight = m_owner->getVisibleNodes().size() * m_owner->m_style.RowHeight;
        contentHeight += m_owner->m_style.Padding * 2;
        return {width, contentHeight};
    }

    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override {
        if (m_owner && m_owner->m_scrollBox) {
            return m_owner->m_scrollBox->onMouseScroll(myGeometry, scrollEvent);
        }
        return FReply::Unhandled();
    }

    virtual void onPaint(const PaintContext& context) const override {
        if (!m_owner) return;
        const auto& geo = getGeometry();
        
        float y = geo.absolutePosition().y + m_owner->m_style.Padding;
        for (auto& root : m_owner->m_roots) {
            y = m_owner->drawNode(context, root, geo.absolutePosition().x + m_owner->m_style.Padding, y);
        }
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        // STreeContent is a leaf widget with no children to arrange
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (!m_owner) return;
        m_owner->onMouseMove(myGeometry, mouseEvent);
    }

    virtual void onMouseLeave(const FMouseEvent& mouseEvent) override {
        if (!m_owner) return;
        m_owner->onMouseLeave(mouseEvent);
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (!m_owner) return FReply::Unhandled();
        return m_owner->onMouseButtonDown(myGeometry, mouseEvent);
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (!m_owner) return FReply::Unhandled();
        return m_owner->onMouseButtonUp(myGeometry, mouseEvent);
    }

    virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override {
        if (!m_owner) return nullptr;
        return m_owner->onDragDetected(event);
    }

    virtual bool canAcceptDrop(const FDragDropEvent& event) const override {
        if (!m_owner) return false;
        return m_owner->canAcceptDrop(event);
    }

    virtual void onDragEnter(const FDragDropEvent& event) override {
        if (m_owner) m_owner->onDragEnter(event);
    }

    virtual void onDragOver(const FDragDropEvent& event) override {
        if (m_owner) m_owner->onDragOver(event);
    }

    virtual void onDragLeave() override {
        if (m_owner) m_owner->onDragLeave();
    }

    virtual bool onDrop(const FDragDropEvent& event) override {
        if (!m_owner) return false;
        return m_owner->onDrop(event);
    }

private:
    STreeView* m_owner;
};

// ============================================================================
// FTreeNode
// ============================================================================

Ref<FTreeNode> FTreeNode::addChild(const std::string& label) {
    auto child = CreateRef<FTreeNode>();
    child->id = label;
    child->label = label;
    child->parent = weak_from_this();
    children.push_back(child);
    return child;
}

Ref<FTreeNode> FTreeNode::addChild(const std::string& id, const std::string& label) {
    auto child = CreateRef<FTreeNode>();
    child->id = id;
    child->label = label;
    child->parent = weak_from_this();
    children.push_back(child);
    return child;
}

void FTreeNode::addChild(Ref<FTreeNode> child) {
    child->parent = weak_from_this();
    children.push_back(child);
}

void FTreeNode::removeChild(const std::string& id) {
    children.erase(
        std::remove_if(children.begin(), children.end(),
            [&id](const auto& n) { return n->id == id; }),
        children.end());
}

int FTreeNode::getDepth() const {
    int depth = 0;
    auto p = parent.lock();
    while (p) {
        depth++;
        p = p->parent.lock();
    }
    return depth;
}

void FTreeNode::reveal() {
    auto p = parent.lock();
    while (p) {
        p->expanded = true;
        p = p->parent.lock();
    }
}

// ============================================================================
// STreeView
// ============================================================================

STreeView::STreeView() {
    m_scrollBox = CreateRef<SScrollBox>();
    m_treeContent = CreateRef<STreeContent>(this);
    m_scrollBox->setContent(m_treeContent);
    m_scrollBox->showScrollbar(true);
    
    // Set SScrollBox style if needed, or rely on defaults
    
    // SCompoundWidget::setContent sets the main child
    setContent(m_scrollBox);
}

STreeView::~STreeView() {
    if (m_treeContent) {
        m_treeContent->detach();
    }
}

STreeView& STreeView::setRoots(const std::vector<Ref<FTreeNode>>& roots) {
    m_roots = roots;
    invalidateVisibleNodesCache();
    // Scrollbox needs to know content size might have changed
    m_scrollBox->invalidateLayout();
    return *this;
}

STreeView& STreeView::addRoot(Ref<FTreeNode> node) {
    m_roots.push_back(node);
    invalidateVisibleNodesCache();
    m_scrollBox->invalidateLayout();
    return *this;
}

STreeView& STreeView::addRoot(const std::string& label) {
    m_roots.push_back(CreateRef<FTreeNode>(label));
    invalidateVisibleNodesCache();
    m_scrollBox->invalidateLayout();
    return *this;
}

void STreeView::clear() {
    m_roots.clear();
    m_selectedNode = nullptr;
    m_hoveredNode = nullptr;
    invalidateVisibleNodesCache();
    m_scrollBox->invalidateLayout();
}

void STreeView::selectNode(Ref<FTreeNode> node, bool bUpdateSelectedFlag) {
    if (bUpdateSelectedFlag) {
        forEachNode([](auto n) { n->selected = false; });
        m_selectedNode = node;
        m_selectionAnchorNode = node;
        if (node) node->selected = true;
        invalidate(EInvalidateReason::Paint);
    } else {
        m_selectedNode = node;
        if (node) {
            m_selectionAnchorNode = node;
        }
        invalidate(EInvalidateReason::Paint);
    }
}

std::vector<Ref<FTreeNode>> STreeView::getSelectedNodes() const {
    std::vector<Ref<FTreeNode>> result;
    std::function<void(Ref<FTreeNode>)> collect = [&](auto node) {
        if (node->selected) {
            result.push_back(node);
        }
        for (auto& child : node->children) {
            collect(child);
        }
    };
    for (auto& root : m_roots) {
        collect(root);
    }
    return result;
}

void STreeView::selectById(const std::string& id) {
    auto node = findNode(id);
    if (node) {
        selectNode(node);
        node->reveal();
        invalidateVisibleNodesCache();  // reveal() expands parent nodes
        m_scrollBox->invalidateLayout();
        invalidateLayout();
    }
}

void STreeView::selectAll() {
    auto visible = getVisibleNodes();
    for (auto& node : visible) {
        if (node->enabled) {
            node->selected = true;
        }
    }
    if (!visible.empty() && !m_selectedNode) {
        m_selectedNode = visible.front();
    }
    if (m_onMultiSelectionChanged) {
        m_onMultiSelectionChanged(getSelectedNodes(), EInputMods::None);
    }
    invalidate(EInvalidateReason::Paint);
}

void STreeView::clearSelection() {
    forEachNode([](auto n) { n->selected = false; });
    m_selectedNode = nullptr;
    m_selectionAnchorNode = nullptr;
    if (m_onSelectionChanged) {
        m_onSelectionChanged(nullptr, EInputMods::None);
    }
    if (m_onMultiSelectionChanged) {
        m_onMultiSelectionChanged({}, EInputMods::None);
    }
    invalidate(EInvalidateReason::Paint);
}

bool STreeView::isNodeSelected(Ref<FTreeNode> node) const {
    return node && node->selected;
}

std::vector<std::string> STreeView::getSelectedIds() const {
    std::vector<std::string> ids;
    auto selectedNodes = getSelectedNodes();
    ids.reserve(selectedNodes.size());
    for (const auto& node : selectedNodes) {
        ids.push_back(node->id);
    }
    return ids;
}

void STreeView::selectByIds(const std::vector<std::string>& ids) {
    forEachNode([](auto n) { n->selected = false; });
    m_selectedNode = nullptr;
    for (const auto& id : ids) {
        auto node = findNode(id);
        if (node && node->enabled) {
            node->selected = true;
            if (!m_selectedNode) m_selectedNode = node;
            node->reveal();
        }
    }
    invalidateVisibleNodesCache();
    if (m_onMultiSelectionChanged) {
        m_onMultiSelectionChanged(getSelectedNodes(), EInputMods::None);
    }
    invalidate(EInvalidateReason::Paint);
}

STreeView& STreeView::setFilterText(const std::string& filter) {
    if (m_filterText != filter) {
        m_filterText = filter;
        invalidateVisibleNodesCache();
        if (m_scrollBox) m_scrollBox->invalidateLayout();
        invalidateLayout();
    }
    return *this;
}

STreeView& STreeView::clearFilter() {
    return setFilterText("");
}

Ref<FTreeNode> STreeView::findNode(const std::string& id) const {
    for (auto& root : m_roots) {
        auto found = findNodeRecursive(root, id);
        if (found) return found;
    }
    return nullptr;
}

void STreeView::expandAll() {
    forEachNode([](auto n) { n->expanded = true; });
    invalidateVisibleNodesCache();
    invalidateLayout();
}

void STreeView::collapseAll() {
    forEachNode([](auto n) { n->expanded = false; });
    invalidateVisibleNodesCache();
    invalidateLayout();
}

void STreeView::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_lastMousePos = mouseEvent.position;
    glm::vec2 pos = mouseEvent.position;
    
    // Scrollbar hover is now handled by SScrollBox
    
    if (true) { // Logic formerly inside "!m_isDraggingThumb"
        auto oldHover = m_hoveredNode;
        m_hoveredNode = getNodeAtPosition(pos);
        if (oldHover != m_hoveredNode) {
            invalidate(EInvalidateReason::Paint);
        }
        
        // Handle Box Selection
        if (m_potentialBackgroundClick && !m_isBoxSelecting) {
            float dist = glm::distance(m_boxSelectStart, pos);
            if (dist > 5.0f) {
                m_isBoxSelecting = true;
                m_potentialBackgroundClick = false; // It's a drag now
                // Engivix::UI::UILogger::trace("Box Selection Started");
            }
        }

        if (m_isBoxSelecting) {
            m_boxSelectEnd = pos;
            bool addTo = mouseEvent.hasShift() || mouseEvent.hasCtrl();
            updateBoxSelection(addTo);
            invalidate(EInvalidateReason::Paint);
        }

        // Handle node drag detection
        if (m_draggedNode && !m_isDraggingNode) {
            float dist = glm::distance(m_dragStartPos, pos);
            if (dist > 5.0f) { // Drag threshold
                m_isDraggingNode = true;
                Engivix::UI::UILogger::info("STreeView Started Dragging Node: {}", m_draggedNode->label);
            }
        }

        if (m_isDraggingNode) {
            // Calculate drop position
            const auto& geo = m_AllottedGeometry;
            // Scroll offset is now retrieved from m_scrollBox
            float scrollOffset = m_scrollBox->getScrollOffset();
            float y = geo.absolutePosition().y + m_style.Padding - scrollOffset;
            
            m_dropTarget = nullptr;
            m_dropPosition = EDropPosition::None;

            for (auto& root : m_roots) {
                auto result = getNodeAtPositionRecursive(root, pos, y);
                if (result.first) {
                    m_dropTarget = result.first;
                    float nodeTopY = result.second - m_style.RowHeight;
                    float relY = (pos.y - nodeTopY) / m_style.RowHeight;

                    if (m_dropTarget == m_draggedNode) {
                        m_dropPosition = EDropPosition::None;
                    } else {
                        if (relY < 0.25f) m_dropPosition = EDropPosition::Above;
                        else if (relY > 0.75f) m_dropPosition = EDropPosition::Below;
                        else m_dropPosition = EDropPosition::Onto;
                    }
                    break;
                }
                y = result.second;
            }
            invalidate(EInvalidateReason::Paint);
        }
    }
}

void STreeView::onMouseLeave(const FMouseEvent& mouseEvent) {
    bool changed = (m_hoveredNode != nullptr);
    m_hoveredNode = nullptr;
    if (changed) invalidate(EInvalidateReason::Paint);
}

FReply STreeView::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        glm::vec2 pos = mouseEvent.position;
        m_lastMousePos = pos;
        
        // Reset states
        m_potentialBackgroundClick = false;
        m_isBoxSelecting = false;

        // Scrollbar interaction is handled by SScrollBox

        auto node = getNodeAtPosition(pos);
        if (node) {
            Engivix::UI::UILogger::info("STreeView Clicked Node: {}", node->label);

            // Check if clicking the Eye (Visibility) icon
            // Need nodeY to accurately calculate hit box.
            // A quick re-find or we can just estimate based on mouse pos since node is under mouse
            float scrollOffset = m_scrollBox->getScrollOffset();
            float estimatedNodeY = m_AllottedGeometry.absolutePosition().y + m_style.Padding - scrollOffset;
            std::pair<Ref<FTreeNode>, float> result;
            for (auto& root : m_roots) {
                result = getNodeAtPositionRecursive(root, pos, estimatedNodeY);
                if (result.first == node) {
                    estimatedNodeY = result.second - m_style.RowHeight;
                    break;
                }
                estimatedNodeY = result.second;
            }

            if (m_style.ShowOutlinerColumns && isInEyeIcon(pos, node, estimatedNodeY)) {
                if (node->attributes["visibility"] == "hidden") {
                    node->attributes["visibility"] = "visible";
                } else {
                    node->attributes["visibility"] = "hidden";
                }
                
                if (m_onNodeVisibilityChanged) {
                    m_onNodeVisibilityChanged(node);
                }
                
                invalidate(EInvalidateReason::Paint);
                return FReply::Handled();
            }

            if (m_style.ShowOutlinerColumns && isInLockIcon(pos, node, estimatedNodeY)) {
                if (node->attributes["locked"] == "true") {
                    node->attributes["locked"] = "false";
                } else {
                    node->attributes["locked"] = "true";
                }
                
                if (m_onNodeLockChanged) {
                    m_onNodeLockChanged(node);
                }
                
                invalidate(EInvalidateReason::Paint);
                return FReply::Handled();
            }

            // Check if clicking expand icon
            if (node->hasChildren() && isInExpandIcon(pos, node)) {
                node->toggle();
                invalidateVisibleNodesCache();
                m_scrollBox->invalidateLayout(); // Size might change
                if (node->expanded && m_onNodeExpanded) {
                    m_onNodeExpanded(node);
                } else if (!node->expanded && m_onNodeCollapsed) {
                    m_onNodeCollapsed(node);
                }
                invalidateLayout();
                return FReply::Handled();
            } else {
                bool bCtrl = mouseEvent.hasCtrl();
                bool bShift = mouseEvent.hasShift();

                if (bShift) {
                    auto anchor = m_selectionAnchorNode ? m_selectionAnchorNode : m_selectedNode;
                    auto visibleNodes = getVisibleNodes();
                    if (!anchor && !visibleNodes.empty()) {
                        anchor = visibleNodes[0];
                    }

                    if (anchor && anchor != node) {
                        auto itAnchor = std::find(visibleNodes.begin(), visibleNodes.end(), anchor);
                        auto itNode = std::find(visibleNodes.begin(), visibleNodes.end(), node);

                        if (itAnchor != visibleNodes.end() && itNode != visibleNodes.end()) {
                            size_t idxAnchor = std::distance(visibleNodes.begin(), itAnchor);
                            size_t idxNode = std::distance(visibleNodes.begin(), itNode);

                            size_t startIdx = std::min(idxAnchor, idxNode);
                            size_t endIdx = std::max(idxAnchor, idxNode);

                            forEachNode([](auto n) { n->selected = false; });

                            for (size_t i = startIdx; i <= endIdx; ++i) {
                                visibleNodes[i]->selected = true;
                            }

                            selectNode(node, false);
                            m_selectionAnchorNode = anchor;
                        }
                    } else {
                        selectNode(node);
                    }

                    if (m_onMultiSelectionChanged) {
                        m_onMultiSelectionChanged(getSelectedNodes(), mouseEvent.mods);
                    } else if (m_onSelectionChanged) {
                        m_onSelectionChanged(node, mouseEvent.mods);
                    }
                }
                else if (bCtrl) {
                    node->selected = !node->selected;
                    m_selectedNode = node;
                    m_selectionAnchorNode = node;
                    invalidate(EInvalidateReason::Paint);

                    if (m_onMultiSelectionChanged) {
                        m_onMultiSelectionChanged(getSelectedNodes(), mouseEvent.mods);
                    } else if (m_onSelectionChanged) {
                        m_onSelectionChanged(node, mouseEvent.mods);
                    }
                }
                else {
                    selectNode(node);
                    if (m_onMultiSelectionChanged) {
                        m_onMultiSelectionChanged({node}, mouseEvent.mods);
                    } else if (m_onSelectionChanged) {
                        m_onSelectionChanged(node, mouseEvent.mods);
                    }
                }
                
                // Prepare for potential dragging
                m_draggedNode = node;
                m_dragStartPos = pos;
                m_isDraggingNode = false;

                return FReply::Handled().capture().setFocus();
            }
        } 
        // Handle background click (potential Drag or Click)
        else {
             m_potentialBackgroundClick = true;
             m_boxSelectStart = pos;
             // Capture mouse to track drag outside widget
             return FReply::Handled().capture().setFocus();
        }
    }
    return FReply::Unhandled();
}

FReply STreeView::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    auto self = AsShared();
    if (mouseEvent.button == EKeys::LeftMouseButton) {
        if (m_isBoxSelecting) {
            m_isBoxSelecting = false;
            m_potentialBackgroundClick = false;
            invalidate(EInvalidateReason::Paint);

            if (m_onMultiSelectionChanged) {
                m_onMultiSelectionChanged(getSelectedNodes(), mouseEvent.mods);
            } else if (m_onSelectionChanged) {
                auto selected = getSelectedNodes();
                if (!selected.empty()) {
                    m_onSelectionChanged(selected.back(), mouseEvent.mods);
                }
            }
            return FReply::Handled().release();
        }
        
        if (m_potentialBackgroundClick) {
             // It was just a click, not a drag
             if (m_onBackgroundClick) {
                m_onBackgroundClick();
            }
            m_potentialBackgroundClick = false;
             return FReply::Handled().release();
        }

        if (!m_isDraggingNode && m_draggedNode) {
            auto node = getNodeAtPosition(mouseEvent.position);
            if (node == m_draggedNode) {
                if (m_onNodeClicked) {
                    m_onNodeClicked(node);
                }
            }
        }

        if (m_isDraggingNode) {
            // Allow dropping on empty space (null target)
            if (m_onNodeDropped) {
                m_onNodeDropped(m_draggedNode, m_dropTarget, m_dropPosition);
            }
        }

        // ALWAYS RESET DRAG STATE
        m_isDraggingNode = false;
        m_draggedNode = nullptr;
        m_dropTarget = nullptr;
        m_dropPosition = EDropPosition::None;
        invalidate(EInvalidateReason::Paint);
        
        return FReply::Handled().release();
    }
    // Right Click - Context Menu
    else if (mouseEvent.button == EKeys::RightMouseButton) {
        if (m_onContextMenu) {
            // Identify node under cursor
            auto node = getNodeAtPosition(mouseEvent.position);
            if (node) {
                // If not already selected, select this node
                auto selectedNodes = getSelectedNodes();
                if (std::find(selectedNodes.begin(), selectedNodes.end(), node) == selectedNodes.end()) {
                    selectNode(node);
                    if (m_onMultiSelectionChanged) {
                        m_onMultiSelectionChanged({node}, mouseEvent.mods);
                    } else if (m_onSelectionChanged) {
                        m_onSelectionChanged(node, mouseEvent.mods);
                    }
                }
            }
            m_onContextMenu(node, mouseEvent.position);
            return FReply::Handled();
        }
    }
    return FReply::Unhandled();
}

void STreeView::onDrag(const glm::vec2& mousePos) {
    // Scrollbar dragging is handled by SScrollBox
}

std::shared_ptr<FDragDropOperation> STreeView::onDragDetected(const FDragDropEvent& event) {
    auto targetNode = m_draggedNode;
    if (!targetNode) {
        targetNode = getNodeAtPosition(event.dragStartPosition);
    }
    if (!targetNode) {
        targetNode = m_selectedNode;
    }

    if (m_onNodeDragDetected && targetNode) {
        auto op = m_onNodeDragDetected(targetNode, event);
        if (op) {
            m_isDraggingNode = false;
            return op;
        }
    }
    if (m_onDragDetected) {
        return m_onDragDetected(event);
    }
    return nullptr;
}

bool STreeView::canAcceptDrop(const FDragDropEvent& event) const {
    if (m_canAcceptDropHandler) {
        return m_canAcceptDropHandler(event);
    }
    return m_onDropHandler != nullptr;
}

void STreeView::onDragEnter(const FDragDropEvent& event) {
    if (m_onDragEnterHandler) {
        m_onDragEnterHandler(event);
    }
    m_dropTarget = getNodeAtPosition(event.mousePosition);
    invalidate(EInvalidateReason::Paint);
}

void STreeView::onDragOver(const FDragDropEvent& event) {
    auto oldTarget = m_dropTarget;
    m_dropTarget = getNodeAtPosition(event.mousePosition);
    if (oldTarget != m_dropTarget) {
        invalidate(EInvalidateReason::Paint);
    }
}

void STreeView::onDragLeave() {
    if (m_onDragLeaveHandler) {
        m_onDragLeaveHandler();
    }
    m_dropTarget = nullptr;
    invalidate(EInvalidateReason::Paint);
}

bool STreeView::onDrop(const FDragDropEvent& event) {
    m_dropTarget = getNodeAtPosition(event.mousePosition);
    bool handled = false;
    if (m_onDropHandler) {
        handled = m_onDropHandler(event);
    }
    m_dropTarget = nullptr;
    invalidate(EInvalidateReason::Paint);
    return handled;
}

FReply STreeView::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
    EKeys key = keyEvent.key;
    if (m_roots.empty()) return FReply::Unhandled();

    auto visibleNodes = getVisibleNodes();

    auto it = std::find(visibleNodes.begin(), visibleNodes.end(), m_selectedNode);
    int idx = (it != visibleNodes.end()) ? std::distance(visibleNodes.begin(), it) : -1;

    if (key == EKeys::Down) { // Down - next visible node
        if (idx < (int)visibleNodes.size() - 1) {
            auto nextNode = visibleNodes[idx + 1];
            bool bShift = keyEvent.mods == EInputMods::Shift;

            if (bShift) {
                auto anchor = m_selectionAnchorNode ? m_selectionAnchorNode : m_selectedNode;
                if (!anchor) anchor = m_selectedNode;

                m_selectedNode = nextNode;
                invalidate(EInvalidateReason::Paint);

                if (anchor) {
                    auto itAnchor = std::find(visibleNodes.begin(), visibleNodes.end(), anchor);
                    auto itSelected = std::find(visibleNodes.begin(), visibleNodes.end(), m_selectedNode);
                    if (itAnchor != visibleNodes.end() && itSelected != visibleNodes.end()) {
                        size_t idxAnchor = std::distance(visibleNodes.begin(), itAnchor);
                        size_t idxSelected = std::distance(visibleNodes.begin(), itSelected);

                        size_t startIdx = std::min(idxAnchor, idxSelected);
                        size_t endIdx = std::max(idxAnchor, idxSelected);

                        forEachNode([](auto n) { n->selected = false; });
                        for (size_t i = startIdx; i <= endIdx; ++i) {
                            visibleNodes[i]->selected = true;
                        }
                    }
                } else {
                    selectNode(nextNode);
                }

                if (m_onMultiSelectionChanged) {
                    m_onMultiSelectionChanged(getSelectedNodes(), keyEvent.mods);
                } else if (m_onSelectionChanged) {
                    m_onSelectionChanged(m_selectedNode, keyEvent.mods);
                }
            } else {
                selectNode(nextNode);
                if (m_onMultiSelectionChanged) {
                    m_onMultiSelectionChanged({nextNode}, keyEvent.mods);
                } else if (m_onSelectionChanged) {
                    m_onSelectionChanged(m_selectedNode, keyEvent.mods);
                }
            }
            scrollToNode(m_selectedNode);
        }
        return FReply::Handled();
    }

    if (key == EKeys::Up) { // Up - previous visible node
        if (idx > 0) {
            auto prevNode = visibleNodes[idx - 1];
            bool bShift = keyEvent.mods == EInputMods::Shift;

            if (bShift) {
                auto anchor = m_selectionAnchorNode ? m_selectionAnchorNode : m_selectedNode;
                if (!anchor) anchor = m_selectedNode;

                m_selectedNode = prevNode;
                invalidate(EInvalidateReason::Paint);

                if (anchor) {
                    auto itAnchor = std::find(visibleNodes.begin(), visibleNodes.end(), anchor);
                    auto itSelected = std::find(visibleNodes.begin(), visibleNodes.end(), m_selectedNode);
                    if (itAnchor != visibleNodes.end() && itSelected != visibleNodes.end()) {
                        size_t idxAnchor = std::distance(visibleNodes.begin(), itAnchor);
                        size_t idxSelected = std::distance(visibleNodes.begin(), itSelected);

                        size_t startIdx = std::min(idxAnchor, idxSelected);
                        size_t endIdx = std::max(idxAnchor, idxSelected);

                        forEachNode([](auto n) { n->selected = false; });
                        for (size_t i = startIdx; i <= endIdx; ++i) {
                            visibleNodes[i]->selected = true;
                        }
                    }
                } else {
                    selectNode(prevNode);
                }

                if (m_onMultiSelectionChanged) {
                    m_onMultiSelectionChanged(getSelectedNodes(), keyEvent.mods);
                } else if (m_onSelectionChanged) {
                    m_onSelectionChanged(m_selectedNode, keyEvent.mods);
                }
            } else {
                selectNode(prevNode);
                if (m_onMultiSelectionChanged) {
                    m_onMultiSelectionChanged({prevNode}, keyEvent.mods);
                } else if (m_onSelectionChanged) {
                    m_onSelectionChanged(m_selectedNode, keyEvent.mods);
                }
            }
            scrollToNode(m_selectedNode);
        }
        return FReply::Handled();
    }

    if (key == EKeys::Right) { // Right - expand or go to first child
        if (m_selectedNode) {
            if (!m_selectedNode->expanded && m_selectedNode->hasChildren()) {
                m_selectedNode->expand();
                invalidateVisibleNodesCache();
                m_scrollBox->invalidateLayout();
                if (m_onNodeExpanded) m_onNodeExpanded(m_selectedNode);
            } else if (!m_selectedNode->children.empty()) {
                selectNode(m_selectedNode->children[0]);
                if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNode, keyEvent.mods);
            }
        }
        return FReply::Handled();
    }

    if (key == EKeys::Left) { // Left - collapse or go to parent
        if (m_selectedNode) {
            if (m_selectedNode->expanded && m_selectedNode->hasChildren()) {
                m_selectedNode->collapse();
                invalidateVisibleNodesCache();
                m_scrollBox->invalidateLayout();
                if (m_onNodeCollapsed) m_onNodeCollapsed(m_selectedNode);
            } else {
                auto parent = m_selectedNode->parent.lock();
                if (parent) {
                    selectNode(parent);
                    if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNode, keyEvent.mods);
                }
            }
        }
        return FReply::Handled();
    }

    if (key == EKeys::Enter || key == EKeys::KpEnter) { // Enter - toggle expand
        if (m_selectedNode && m_selectedNode->hasChildren()) {
            m_selectedNode->toggle();
            invalidateVisibleNodesCache();
            m_scrollBox->invalidateLayout();
        }
        return FReply::Handled();
    }

    return FReply::Unhandled();
}

glm::vec2 STreeView::computeContentSize() const {
    return {m_width, m_height};
}

float STreeView::getScrollOffset() const {
    return m_scrollBox ? m_scrollBox->getScrollOffset() : 0.0f;
}

void STreeView::setScrollOffset(float offset) {
    if (m_scrollBox) {
        m_scrollBox->setScrollOffset(offset);
    }
}

void STreeView::scrollToNode(Ref<FTreeNode> node) {
    if (!node || !m_scrollBox) return;
    node->reveal();
    invalidateVisibleNodesCache();
    
    auto visibleNodes = getVisibleNodes();
    auto it = std::find(visibleNodes.begin(), visibleNodes.end(), node);
    if (it != visibleNodes.end()) {
        size_t index = std::distance(visibleNodes.begin(), it);
        float nodeTop = index * m_style.RowHeight;
        float nodeBottom = nodeTop + m_style.RowHeight;
        float currentScroll = m_scrollBox->getScrollOffset();
        float viewH = m_scrollBox->getViewportSize();
        
        if (viewH > 0.0f) {
            if (nodeTop < currentScroll) {
                m_scrollBox->setScrollOffset(nodeTop);
            } else if (nodeBottom > currentScroll + viewH) {
                m_scrollBox->setScrollOffset(nodeBottom - viewH);
            }
        }
    }
}

FReply STreeView::onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) {
    if (m_scrollBox) {
        return m_scrollBox->onMouseScroll(myGeometry, scrollEvent);
    }
    return SCompoundWidget::onMouseScroll(myGeometry, scrollEvent);
}

void STreeView::onPaint(const PaintContext& context) const {
    const auto& geo = m_AllottedGeometry;
    
    // Background
    glm::vec4 bgRect = {geo.absolutePosition().x, geo.absolutePosition().y,
                       geo.size().x, geo.size().y};
    context.renderer.drawRoundedRect(bgRect, m_style.BackgroundColor, m_style.CornerRadius);
    context.renderer.drawRoundedRectOutline(bgRect, m_style.BorderColor, m_style.CornerRadius, 1.0f);
    
    // Elevate layer for tree content (scrollbox, rows, icons, text) above the background box
    if (context.elementList) {
        context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
    }

    // SCompoundWidget paints the scrollbox and its content
    SCompoundWidget::onPaint(context);

    if (context.elementList) {
        context.elementList->PopLayer();
    }
    
    // Draw Box Selection
    if (m_isBoxSelecting) {
        glm::vec2 minBox = { std::min(m_boxSelectStart.x, m_boxSelectEnd.x), std::min(m_boxSelectStart.y, m_boxSelectEnd.y) };
        glm::vec2 maxBox = { std::max(m_boxSelectStart.x, m_boxSelectEnd.x), std::max(m_boxSelectStart.y, m_boxSelectEnd.y) };
        glm::vec4 boxRect = { minBox.x, minBox.y, maxBox.x - minBox.x, maxBox.y - minBox.y };
        
        glm::vec4 fillColor = m_style.SelectedColor;
        fillColor.a = 0.2f; // Translucent
        context.renderer.drawRect(boxRect, fillColor);
        
        glm::vec4 borderColor = m_style.SelectedColor;
        borderColor.a = 0.8f;
        context.renderer.drawRoundedRectOutline(boxRect, borderColor, 0.0f, 1.0f);
    }

    // Draw dragged node ghost (high-level overlay)
    if (m_isDraggingNode && m_draggedNode) {
        // Use Cursor layer to ensure it's drawn on top of everything without clipping
        RenderLayer oldLayer = context.renderer.getRenderLayer();
        context.renderer.setRenderLayer(RenderLayer::Cursor);

        float x = m_lastMousePos.x + 10;
        float y = m_lastMousePos.y + 10;
        glm::vec4 ghostRect = {x, y, 150.0f, m_style.RowHeight};
        glm::vec4 ghostColor = m_style.TextColor;
        ghostColor.a = 0.5f;

        context.renderer.drawRect(ghostRect, m_style.HoveredColor * 0.5f);
        
        // Simpler text drawing for ghost
        std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();
        if (fr) {
            float textY = y + (m_style.RowHeight + TextUtils::getAscent(fr)) / 2 - 2;
            float textX = x + 5;
            TextUtils::drawText(context.renderer, fr, m_draggedNode->label, textX, textY, ghostColor);
        }

        context.renderer.setRenderLayer(oldLayer);
    }
}

// ... scrollbar and event handlers ...

float STreeView::drawNode(const PaintContext& context, Ref<FTreeNode> node, float x, float y) const {
    if (!node) return y;
    if (isFiltered() && m_cachedFilteredSet.find(node.get()) == m_cachedFilteredSet.end()) {
        return y;
    }
    const auto& geo = m_scrollBox ? m_scrollBox->getAllottedGeometry() : m_AllottedGeometry;
    int depth = node->getDepth();
    float indent = depth * m_style.IndentSize;
    float rowY = y;
    
    // Skip if outside visible area (Culling with safety buffer)
    float viewTop = geo.absolutePosition().y;
    float viewHeight = (m_scrollBox && m_scrollBox->getViewportSize() > 0.0f) ? m_scrollBox->getViewportSize() : geo.size().y;
    float viewBottom = viewTop + viewHeight;
    if (viewHeight > 10.0f && (rowY + m_style.RowHeight < viewTop - 50.0f || rowY > viewBottom + 50.0f)) {
        if (node->expanded) {
            float childY = y + m_style.RowHeight;
            for (auto& child : node->children) {
                childY = drawNode(context, child, x, childY);
            }
            return childY;
        }
        return y + m_style.RowHeight;
    }
    
    float rowX = x + indent;
    glm::vec4 rowRect = {geo.absolutePosition().x, rowY, geo.size().x, m_style.RowHeight};
    
    // Selection/hover/drop background
    if (node == m_dropTarget && node != m_draggedNode) {
        glm::vec4 dropColor = m_style.SelectedColor;
        dropColor.a = 0.35f;
        context.renderer.drawRect(rowRect, dropColor);
        context.renderer.drawRoundedRectOutline(rowRect, glm::vec4(0.35f, 0.75f, 1.0f, 1.0f), 0, 2.0f);
    } else if (node->selected) {
        context.renderer.drawRect(rowRect, m_style.SelectedColor);
    } else if (node == m_hoveredNode) {
        if (m_isDraggingNode && node != m_draggedNode) {
            // Only highlight if Onto
            if (m_dropPosition == EDropPosition::Onto) {
                glm::vec4 dropColor = m_style.SelectedColor;
                dropColor.a = 0.3f;
                context.renderer.drawRect(rowRect, dropColor);
                context.renderer.drawRoundedRectOutline(rowRect, m_style.SelectedColor, 0, 2.0f);
            } else {
                context.renderer.drawRect(rowRect, m_style.HoveredColor);
            }
        } else {
            context.renderer.drawRect(rowRect, m_style.HoveredColor);
        }
    }
    
    // Draw Drop Indicators (Above/Below)
    if (m_isDraggingNode && node == m_dropTarget) {
        float lineThickness = 2.0f;
        glm::vec4 lineColor = m_style.SelectedColor;
        
        if (m_dropPosition == EDropPosition::Above) {
            glm::vec4 lineRect = {rowRect.x, rowRect.y - lineThickness/2, rowRect.z, lineThickness};
            context.renderer.drawRect(lineRect, lineColor);
        } else if (m_dropPosition == EDropPosition::Below) {
            glm::vec4 lineRect = {rowRect.x, rowRect.y + rowRect.w - lineThickness/2, rowRect.z, lineThickness};
            context.renderer.drawRect(lineRect, lineColor);
        }
    }
    
    // Elevate layer for row content (outliner icons, expand arrow, node icon, text labels) strictly above row background
    if (context.elementList) {
        context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
    }
    
    if (m_style.ShowOutlinerColumns) {
        float colX = geo.absolutePosition().x;

        // 1. Eye Icon (Hide / Show)
        glm::vec4 eyeRect = {colX + 6, rowY + (m_style.RowHeight - 14) / 2, 14, 14};
        bool isHidden = node->attributes["visibility"] == "hidden";
        const auto& eyeIcon = IconLibrary::get().getIcon(isHidden ? "eye-slash" : "eye");
        if (eyeIcon.isValid) {
            glm::vec4 uvRect = {eyeIcon.uvMin.x, eyeIcon.uvMin.y, eyeIcon.uvMax.x - eyeIcon.uvMin.x, eyeIcon.uvMax.y - eyeIcon.uvMin.y};
            glm::vec4 colColor = isHidden ? m_style.DisabledColor : (node->selected ? m_style.TextColor : m_style.ExpandIconColor);
            context.renderer.drawTexturedRect(eyeRect, uvRect, IconLibrary::get().getAtlasTexture(), colColor);
        }

        // 2. Lock Icon (Lock / Unlock Selection)
        glm::vec4 lockRect = {colX + 24, rowY + (m_style.RowHeight - 14) / 2, 14, 14};
        bool isLocked = node->attributes["locked"] == "true";
        const auto& lockIcon = IconLibrary::get().getIcon(isLocked ? "lock" : "lock-open");
        if (lockIcon.isValid) {
            glm::vec4 uvRect = {lockIcon.uvMin.x, lockIcon.uvMin.y, lockIcon.uvMax.x - lockIcon.uvMin.x, lockIcon.uvMax.y - lockIcon.uvMin.y};
            glm::vec4 colColor = isLocked ? glm::vec4(0.95f, 0.65f, 0.20f, 1.0f) : (isHidden ? m_style.DisabledColor : (node->selected ? m_style.TextColor : m_style.ExpandIconColor));
            context.renderer.drawTexturedRect(lockRect, uvRect, IconLibrary::get().getAtlasTexture(), colColor);
        }

        // Space for outliner columns (ends at colX + 38, + 6px gap = 44px)
        rowX += 44.0f;
    }

    float iconX = rowX;
    
    // Expand icon
    if (node->hasChildren()) {
        float iconY = rowY + (m_style.RowHeight - m_style.ExpandIconSize) / 2;
        glm::vec4 arrowRect = {iconX, iconY, m_style.ExpandIconSize, m_style.ExpandIconSize};
        // Draw Expand Icon (SVG)
        std::string iconName = node->expanded ? "caret-down" : "caret-right";
        const auto& iconData = IconLibrary::get().getIcon(iconName);
        
        if (iconData.isValid) {
            glm::vec4 uvRect = {iconData.uvMin.x, iconData.uvMin.y, 
                               iconData.uvMax.x - iconData.uvMin.x, 
                               iconData.uvMax.y - iconData.uvMin.y};
            context.renderer.drawTexturedRect(arrowRect, uvRect, IconLibrary::get().getAtlasTexture(), m_style.ExpandIconColor);
        } else {
            // Fallback for missing icons
            context.renderer.drawRect(arrowRect, m_style.ExpandIconColor);
        }
    }
    
    iconX += m_style.ExpandIconSize + 4;
    
    // Draw Node Icon
    if (!node->icon.empty()) {
        const auto& iconData = IconLibrary::get().getIcon(node->icon);
        float iconSize = m_style.RowHeight * 0.7f;
        if (iconData.isValid) {
            float iconY = rowY + (m_style.RowHeight - iconSize) / 2;
            glm::vec4 iconRect = {iconX, iconY, iconSize, iconSize};
            glm::vec4 uvRect = {iconData.uvMin.x, iconData.uvMin.y, 
                               iconData.uvMax.x - iconData.uvMin.x, 
                               iconData.uvMax.y - iconData.uvMin.y};
            
            glm::vec4 drawColor = (node->iconColor.a >= 0.0f) ? node->iconColor : m_style.TextColor;
            context.renderer.drawTexturedRect(iconRect, uvRect, IconLibrary::get().getAtlasTexture(), drawColor);
        }
        iconX += iconSize + 6;
    }
    
    // Guide lines
    if (m_style.ShowGuideLines && depth > 0) {
        float outlinerOffset = m_style.ShowOutlinerColumns ? 44.0f : 0.0f;
        float lineX = x + outlinerOffset + (depth - 1) * m_style.IndentSize + m_style.ExpandIconSize / 2;
        glm::vec4 vLine = {lineX, rowY, 1, m_style.RowHeight};
        context.renderer.drawRect(vLine, m_style.GuideLineColor);

        // Branch tick line to the child node
        float tickY = rowY + m_style.RowHeight * 0.5f;
        float tickWidth = m_style.IndentSize * 0.45f;
        glm::vec4 hLine = {lineX, tickY, tickWidth, 1};
        context.renderer.drawRect(hLine, m_style.GuideLineColor);
    }
    
    // Label text
    std::shared_ptr<IFontRenderer> fr = m_fontRenderer ? m_fontRenderer : FontManager::get().getFont();

    if (fr) {
        float textY = rowY + (m_style.RowHeight + TextUtils::getAscent(fr)) / 2 - 2;
        glm::vec4 textColor = node->enabled ? m_style.TextColor : m_style.DisabledColor;

        float maxTextX = geo.absolutePosition().x + geo.size().x - 8.0f;
        
        if (node->attributes.count("type") && geo.size().x >= 240.0f) {
            std::string typeStr = node->attributes.at("type");
            float typeWidth = TextUtils::measureTextWidth(fr, typeStr);
            // Right align it with some padding (14px) from the right edge
            float typeX = geo.absolutePosition().x + geo.size().x - typeWidth - 14.0f;
            if (typeX >= iconX + 70.0f) {
                // Draw type string slightly dimmed
                glm::vec4 typeColor = textColor;
                typeColor.a *= 0.5f;
                TextUtils::drawText(context.renderer, fr, typeStr, typeX, textY, typeColor);
                maxTextX = typeX - 8.0f;
            }
        }
        
        if (maxTextX > iconX) {
            TextUtils::drawTextClipped(context.renderer, fr, node->label, iconX, textY, textColor, maxTextX);
        }
    }
    
    // Pop row content layer elevation before drawing children
    if (context.elementList) {
        context.elementList->PopLayer();
    }
    
    // Draw children if expanded
    float childY = y + m_style.RowHeight;
    if (node->expanded) {
        for (auto& child : node->children) {
            childY = drawNode(context, child, x, childY);
        }
    }
    
    return childY;
}

void STreeView::onArrangeChildren(const Geometry& allottedGeometry) {
    m_AllottedGeometry = allottedGeometry;
    m_width = allottedGeometry.size().x;
    m_height = allottedGeometry.size().y;
    
    // SCompoundWidget will arrange the scrollbox
    SCompoundWidget::onArrangeChildren(allottedGeometry);
}

// hitTestChildren is now handled by SCompoundWidget (which finds the scrollbox)
Ref<SWidget> STreeView::hitTestChildren(const glm::vec2& point) {
    auto hit = SCompoundWidget::hitTestChildren(point);
    if (hit) return hit;
    
    // If we hit our own background area, return self
    if (getGeometry().contains(point)) {
        return AsShared();
    }
    return nullptr;
}

// Duplicate drawNode removed.

Ref<FTreeNode> STreeView::getNodeAtPosition(const glm::vec2& pos) const {
    const auto& geo = m_AllottedGeometry;
    if (pos.y < geo.absolutePosition().y || pos.y > geo.absolutePosition().y + geo.size().y ||
        pos.x < geo.absolutePosition().x || pos.x > geo.absolutePosition().x + geo.size().x) {
        return nullptr;
    }
    if (m_scrollBox && m_scrollBox->isPointInTrack(pos)) {
        return nullptr;
    }
    float scrollOffset = m_scrollBox ? m_scrollBox->getScrollOffset() : 0.0f;
    float y = geo.absolutePosition().y + m_style.Padding - scrollOffset;
    
    for (auto& root : m_roots) {
        auto result = getNodeAtPositionRecursive(root, pos, y);
        if (result.first) return result.first;
        y = result.second;
    }
    return nullptr;
}

std::pair<Ref<FTreeNode>, float> STreeView::getNodeAtPositionRecursive(
    Ref<FTreeNode> node, const glm::vec2& pos, float y) const {
    if (!node) return {nullptr, y};
    if (isFiltered() && m_cachedFilteredSet.find(node.get()) == m_cachedFilteredSet.end()) {
        return {nullptr, y};
    }
    
    const auto& geo = m_AllottedGeometry;
    float actualWidth = geo.size().x > 0.0f ? geo.size().x : m_width;

    // Check this node
    if (pos.y >= y && pos.y < y + m_style.RowHeight &&
        pos.x >= geo.absolutePosition().x && pos.x < geo.absolutePosition().x + actualWidth) {
        return {node, y + m_style.RowHeight};
    }
    
    y += m_style.RowHeight;
    
    // Check children if expanded
    if (node->expanded) {
        for (auto& child : node->children) {
            auto result = getNodeAtPositionRecursive(child, pos, y);
            if (result.first) return result;
            y = result.second;
        }
    }
    
    return {nullptr, y};
}

bool STreeView::isInExpandIcon(const glm::vec2& pos, Ref<FTreeNode> node) const {
    const auto& geo = m_AllottedGeometry;
    int depth = node->getDepth();
    float indent = depth * m_style.IndentSize;
    float iconX = geo.absolutePosition().x + m_style.Padding + indent;
    if (m_style.ShowOutlinerColumns) {
        iconX += 44.0f;
    }
    
    return pos.x >= iconX && pos.x < iconX + m_style.ExpandIconSize + 4;
}

bool STreeView::isInEyeIcon(const glm::vec2& pos, Ref<FTreeNode> node, float nodeY) const {
    const auto& geo = m_AllottedGeometry;
    float colX = geo.absolutePosition().x;
    float eyeIconStartX = colX + 4.0f;
    float eyeIconEndX = colX + 22.0f;
    
    return pos.x >= eyeIconStartX && pos.x <= eyeIconEndX && 
           pos.y >= nodeY && pos.y <= nodeY + m_style.RowHeight;
}

bool STreeView::isInLockIcon(const glm::vec2& pos, Ref<FTreeNode> node, float nodeY) const {
    const auto& geo = m_AllottedGeometry;
    float colX = geo.absolutePosition().x;
    float lockIconStartX = colX + 22.0f;
    float lockIconEndX = colX + 40.0f;
    
    return pos.x >= lockIconStartX && pos.x <= lockIconEndX && 
           pos.y >= nodeY && pos.y <= nodeY + m_style.RowHeight;
}

Ref<FTreeNode> STreeView::findNodeRecursive(Ref<FTreeNode> node, const std::string& id) const {
    if (node->id == id) return node;
    for (auto& child : node->children) {
        auto found = findNodeRecursive(child, id);
        if (found) return found;
    }
    return nullptr;
}

void STreeView::forEachNode(std::function<void(Ref<FTreeNode>)> fn) {
    std::function<void(Ref<FTreeNode>)> visit = [&](auto node) {
        fn(node);
        for (auto& child : node->children) visit(child);
    };
    for (auto& root : m_roots) visit(root);
}

void STreeView::selectNextNode() {
    auto visible = getVisibleNodes();
    for (size_t i = 0; i < visible.size(); ++i) {
        if (visible[i] == m_selectedNode && i + 1 < visible.size()) {
            selectNode(visible[i + 1]);
            if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNode, EInputMods::None);
            break;
        }
    }
}

void STreeView::selectPrevNode() {
    auto visible = getVisibleNodes();
    for (size_t i = 1; i < visible.size(); ++i) {
        if (visible[i] == m_selectedNode) {
            selectNode(visible[i - 1]);
            if (m_onSelectionChanged) m_onSelectionChanged(m_selectedNode, EInputMods::None);
            break;
        }
    }
}

//=============================================================================
// Performance Optimization - Cached Visible Nodes
//=============================================================================

void STreeView::updateVisibleNodesCache() const {
    m_cachedVisibleNodes.clear();
    m_cachedFilteredSet.clear();
    m_cachedVisibleNodes.reserve(m_roots.size() * 4); // Pre-allocate for typical tree

    if (m_filterText.empty()) {
        std::function<void(Ref<FTreeNode>)> collect = [&](auto node) {
            m_cachedVisibleNodes.push_back(node);
            if (node->expanded) {
                for (auto& child : node->children) collect(child);
            }
        };
        for (auto& root : m_roots) collect(root);
    } else {
        std::string query = m_filterText;
        std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) { return std::tolower(c); });

        auto matches = [&](const Ref<FTreeNode>& node) -> bool {
            std::string label = node->label;
            std::transform(label.begin(), label.end(), label.begin(), [](unsigned char c) { return std::tolower(c); });
            std::string id = node->id;
            std::transform(id.begin(), id.end(), id.begin(), [](unsigned char c) { return std::tolower(c); });
            return label.find(query) != std::string::npos || id.find(query) != std::string::npos;
        };

        std::function<bool(const Ref<FTreeNode>&)> filterCollect = [&](const Ref<FTreeNode>& node) -> bool {
            bool selfMatches = matches(node);
            bool childMatches = false;

            for (auto& child : node->children) {
                if (filterCollect(child)) {
                    childMatches = true;
                }
            }

            if (selfMatches || childMatches) {
                m_cachedVisibleNodes.push_back(node);
                m_cachedFilteredSet.insert(node.get());
                if (childMatches) {
                    node->expanded = true;
                }
                return true;
            }
            return false;
        };

        for (auto& root : m_roots) {
            filterCollect(root);
        }
    }

    m_visibleNodesCacheDirty = false;
}

void STreeView::invalidateVisibleNodesCache() const {
    m_visibleNodesCacheDirty = true;
    if (m_treeContent) {
        m_treeContent->invalidateCache();
    }
    if (m_scrollBox) {
        m_scrollBox->invalidateLayout();
    }
}

std::vector<Ref<FTreeNode>> STreeView::getVisibleNodes() const {
    // Lazy cache update - only rebuild when dirty
    if (m_visibleNodesCacheDirty) {
        updateVisibleNodesCache();
    }
    return m_cachedVisibleNodes;
}

void STreeView::updateBoxSelection(bool addToSelection) {
    if (!m_isBoxSelecting) return;

    // Calculate box bounds
    glm::vec2 minBox = { std::min(m_boxSelectStart.x, m_boxSelectEnd.x), std::min(m_boxSelectStart.y, m_boxSelectEnd.y) };
    glm::vec2 maxBox = { std::max(m_boxSelectStart.x, m_boxSelectEnd.x), std::max(m_boxSelectStart.y, m_boxSelectEnd.y) };

    const auto& geo = m_AllottedGeometry;
    float scrollOffset = m_scrollBox->getScrollOffset();
    float y = geo.absolutePosition().y + m_style.Padding - scrollOffset;

    bool anythingChanged = false;

    // Helper to check intersection
    auto checkNode = [&](Ref<FTreeNode> node, float nodeY) {
        float nodeH = m_style.RowHeight;
        // Node Bounds
        // Note: Full width for easy selection
        float nodeX = geo.absolutePosition().x;
        float nodeW = geo.size().x; // or widget width

        if (nodeY + nodeH > minBox.y && nodeY < maxBox.y) {
             // Vertical Overlap detected.
             if (nodeX + nodeW > minBox.x && nodeX < maxBox.x) {
                if (!node->selected) {
                    node->selected = true;
                    anythingChanged = true;
                }
             } else {
                 if (!addToSelection && node->selected) {
                     node->selected = false;
                     anythingChanged = true;
                 }
             }
        } else {
            // Outside vertical range
             if (!addToSelection && node->selected) {
                 node->selected = false;
                 anythingChanged = true;
             }
        }
    };

    // Iterate visible nodes to check intersection
    // Using simple recursive iteration similar to drawNode/getNodeAtPosition
    for (auto& root : m_roots) {
        std::function<float(Ref<FTreeNode>, float)> recurse = 
            [&](Ref<FTreeNode> node, float currentY) -> float {
            
            checkNode(node, currentY);
            float nextY = currentY + m_style.RowHeight;
            
            if (node->expanded) {
                for (auto& child : node->children) {
                    nextY = recurse(child, nextY);
                }
            }
            return nextY;
        };
        y = recurse(root, y);
    }

    if (anythingChanged) {
        invalidate(EInvalidateReason::Paint);
    }
}

} // namespace Engivix::UI




