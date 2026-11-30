#pragma once

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "Core/Declarative/Declarative.h"
#include <vector>
#include <set>
#include <functional>
#include <unordered_map>

namespace Engivix::UI {

// ============================================================================
// SGridView<T> - Virtualized 2D Grid for large datasets
// ============================================================================
// Only renders cells visible in the viewport, enabling efficient display
// of thousands of items in a grid layout.
// ============================================================================
template <typename T>
class SGridView : public SCompoundWidget {
public:
    using CellGenerator = std::function<Ref<SWidget>(int row, int col, const T&)>;
    
    // --- Public API ---
    SGridView& setItems(const std::vector<T>& items) {
        m_items = items;
        m_cellCache.clear();  // Clear cache when items change
        m_cacheVersion++;
        
        // Reset scroll position for new content
        if (m_scrollBox) {
            m_scrollBox->setScrollOffset(0.0f);
            m_scrollBox->invalidateLayout(); // Force invalidation even if offset didn't change
        }
        
        if (m_virtualBody) m_virtualBody->invalidateLayout();
        
        invalidateLayout(); // Invalidate self to ensure size recalculation propagates
        return *this;
    }
    SGridView& items(const std::vector<T>& i) { return setItems(i); }
    
    SGridView& onGenerateCell(CellGenerator gen) {
        m_cellGenerator = gen;
        return *this;
    }
    SGridView& onGenerate(CellGenerator gen) { return onGenerateCell(gen); }
    
    // Cell dimensions
    SGridView& cellSize(float w, float h) {
        m_cellWidth = w;
        m_cellHeight = h;
        return *this;
    }
    SGridView& cellSize(const glm::vec2& s) { return cellSize(s.x, s.y); }
    SGridView& w(float val) { m_cellWidth = val; return *this; }
    SGridView& h(float val) { m_cellHeight = val; return *this; }
    
    SGridView& cellWidth(float w) { m_cellWidth = w; return *this; }
    SGridView& cellHeight(float h) { m_cellHeight = h; return *this; }
    
    // Fixed number of columns (items wrap to next row)
    SGridView& columns(int cols) {
        m_cols = std::max(1, cols);
        return *this;
    }
    
    // Gap between cells
    SGridView& gap(float g) { m_rowGap = m_colGap = g; return *this; }
    SGridView& rowGap(float g) { m_rowGap = g; return *this; }
    SGridView& colGap(float g) { m_colGap = g; return *this; }
    
    // Force refresh of the virtual view (updates layout/visibility)
    void invalidateView() {
        if (m_virtualBody) m_virtualBody->invalidateLayout();
    }

    // --- Lifecycle ---
    void construct() {
        if (m_constructed) return;
        m_constructed = true;
        
        m_scrollBox = SNew(SScrollBox).widget;
        m_virtualBody = SNew(SGridViewBody, this).widget;
        
        m_scrollBox->setContent(m_virtualBody);
        
        
        setContent(m_scrollBox);
    }
    
    virtual glm::vec2 computeContentSize() const override {
        const_cast<SGridView*>(this)->construct();
        if (m_scrollBox) {
            return m_scrollBox->getDesiredSize();
        }
        return {100.0f, 100.0f};
    }
    
    // Auto-calculate columns based on available width
    SGridView& autoColumns(bool enable) {
        m_autoAdjustColumns = enable;
        return *this;
    }

    virtual void onArrangeChildren(const Geometry& geo) override {
        construct();
        
        if (m_autoAdjustColumns && m_cellWidth > 0) {
            float width = geo.size().x;
             // Ensure at least 1 column and avoid div by zero
            m_cols = std::max(1, static_cast<int>((width + m_colGap) / (m_cellWidth + m_colGap)));
        } else {
            m_cols = std::max(1, m_cols);
        }

        SCompoundWidget::onArrangeChildren(geo);
    }
    
    // --- Signals ---
    SGridView& onItemDoubleClicked(std::function<void(const T&)> cb) { m_onItemDoubleClicked = cb; return *this; }
    SGridView& onSelectionChanged(std::function<void(const T&)> cb) { m_onSelectionChanged = cb; return *this; }
    SGridView& onContextMenuRequested(std::function<void(const T&)> cb) { m_onContextMenuRequested = cb; return *this; }
    SGridView& onBackgroundContextMenuRequested(std::function<void()> cb) { m_onBackgroundContextMenuRequested = cb; return *this; }
    SGridView& onBackgroundClicked(std::function<void()> cb) { m_onBackgroundClicked = cb; return *this; }
    
    // Get item index from row/col
    int getItemIndex(int row, int col) const {
        return row * m_cols + col;
    }

    void selectItem(int index, bool clearOthers = true) {
        if (clearOthers) {
            m_selectedIndices.clear();
        }
        if (index >= 0 && index < (int)m_items.size()) {
            m_selectedIndex = index;
            m_selectedIndices.insert(index);
            if (m_onSelectionChanged) m_onSelectionChanged(m_items[index]);
            if (m_onMultiSelectionChanged) m_onMultiSelectionChanged(getSelectedItems());
            invalidateView();
        } else if (index == -1) {
             m_selectedIndex = -1;
             m_selectedIndices.clear();
             if (m_onMultiSelectionChanged) m_onMultiSelectionChanged({});
             invalidateView();
        }
    }
    SGridView& onMultiSelectionChanged(std::function<void(const std::vector<T>&)> cb) { m_onMultiSelectionChanged = cb; return *this; }

    bool isItemSelected(int index) const {
        return m_selectedIndices.contains(index) || m_selectedIndex == index;
    }

    const std::set<int>& getSelectedIndices() const { return m_selectedIndices; }

    std::vector<T> getSelectedItems() const {
        std::vector<T> result;
        for (int idx : m_selectedIndices) {
            if (idx >= 0 && idx < (int)m_items.size()) {
                result.push_back(m_items[idx]);
            }
        }
        return result;
    }

    void setSelectedIndices(const std::set<int>& indices) {
        m_selectedIndices = indices;
        m_selectedIndex = indices.empty() ? -1 : *indices.begin();
        if (m_onMultiSelectionChanged) m_onMultiSelectionChanged(getSelectedItems());
        invalidateView();
    }

    int getSelectedIndex() const { return m_selectedIndex; }

private:
    // Inner class for the virtual scroll area
    class SGridViewBody : public SPanel {
    public:
        SGridViewBody(SGridView* owner) : m_owner(owner) {
             m_dummySlot.Owner = this;
        }
        
        virtual Slot& addSlot() override { return m_dummySlot; }

        bool m_potentialMarquee = false;
        bool m_isMarqueeSelecting = false;
        glm::vec2 m_marqueeStart{0.0f, 0.0f};
        glm::vec2 m_marqueeEnd{0.0f, 0.0f};
        std::set<int> m_preMarqueeSelectedIndices;

        void updateMarqueeSelection(bool isAdditive) {
            glm::vec2 minBox = { std::min(m_marqueeStart.x, m_marqueeEnd.x), std::min(m_marqueeStart.y, m_marqueeEnd.y) };
            glm::vec2 maxBox = { std::max(m_marqueeStart.x, m_marqueeEnd.x), std::max(m_marqueeStart.y, m_marqueeEnd.y) };

            std::set<int> currentSelection = isAdditive ? m_preMarqueeSelectedIndices : std::set<int>{};
            
            const auto& render = m_geometry.getRender();
            float cellW = m_owner->m_cellWidth;
            float cellH = m_owner->m_cellHeight;
            float rowGap = m_owner->m_rowGap;
            float colGap = m_owner->m_colGap;
            int cols = std::max(1, m_owner->m_cols);
            int itemCount = static_cast<int>(m_owner->m_items.size());

            for (int i = 0; i < itemCount; ++i) {
                int col = i % cols;
                int row = i / cols;
                float cellX = render.absolutePosition.x + col * (cellW + colGap);
                float cellY = render.absolutePosition.y + row * (cellH + rowGap);

                if (cellX + cellW >= minBox.x && cellX <= maxBox.x &&
                    cellY + cellH >= minBox.y && cellY <= maxBox.y) {
                    currentSelection.insert(i);
                }
            }

            m_owner->m_selectedIndices = currentSelection;
            m_owner->m_selectedIndex = currentSelection.empty() ? -1 : *currentSelection.begin();
            if (m_owner->m_onMultiSelectionChanged) {
                m_owner->m_onMultiSelectionChanged(m_owner->getSelectedItems());
            }
        }

        virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
            if (this->isPressed() && m_potentialMarquee) {
                float dist = glm::distance(m_marqueeStart, mouseEvent.position);
                if (dist > 4.0f) {
                    m_potentialMarquee = false;
                    m_isMarqueeSelecting = true;
                }
            }

            if (m_isMarqueeSelecting) {
                m_marqueeEnd = mouseEvent.position;
                updateMarqueeSelection(mouseEvent.hasCtrl() || mouseEvent.hasShift());
                this->invalidate(EInvalidateReason::Paint);
            }
        }

        virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& event) override {
            if (event.button == EKeys::LeftMouseButton) {
                this->setPressed(true); 
                m_potentialMarquee = true;
                m_isMarqueeSelecting = false;
                m_marqueeStart = event.position;
                m_marqueeEnd = event.position;
                m_preMarqueeSelectedIndices = event.hasCtrl() ? m_owner->m_selectedIndices : std::set<int>{};
                return FReply::Handled().capture();
            } else if (event.button == EKeys::RightMouseButton) {
                this->setPressed(true);
                return FReply::Handled().capture();
            }
            return FReply::Unhandled();
        }

        virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& event) override {
            if (this->isPressed()) {
                this->setPressed(false);
                
                if (m_isMarqueeSelecting) {
                    m_isMarqueeSelecting = false;
                    m_potentialMarquee = false;
                    this->invalidate(EInvalidateReason::Paint);
                    return FReply::Handled().release();
                }

                if (m_potentialMarquee) {
                    m_potentialMarquee = false;
                    if (m_owner->getGeometry().contains(event.position)) {
                        if (!event.hasCtrl() && !event.hasShift()) {
                            m_owner->m_selectedIndices.clear();
                            m_owner->m_selectedIndex = -1;
                            if (m_owner->m_onMultiSelectionChanged) {
                                m_owner->m_onMultiSelectionChanged({});
                            }
                        }
                        if (m_owner->m_onBackgroundClicked) m_owner->m_onBackgroundClicked();
                    }
                }

                if (event.button == EKeys::RightMouseButton) {
                    if (m_owner->getGeometry().contains(event.position)) {
                        if (m_owner->m_onBackgroundContextMenuRequested) m_owner->m_onBackgroundContextMenuRequested();
                    }
                }
                return FReply::Handled().release();
            }
            return FReply::Unhandled();
        }

        virtual void onMouseCaptureLost() override {
            this->setPressed(false);
            m_isMarqueeSelecting = false;
            m_potentialMarquee = false;
        }

        virtual std::shared_ptr<FDragDropOperation> onDragDetected(const FDragDropEvent& event) override {
             // Bubble up drag to ScrollBox
             return nullptr; 
        }
        
        
        virtual glm::vec2 computeContentSize() const override {
            int itemCount = static_cast<int>(m_owner->m_items.size());
            int rows = (itemCount + m_owner->m_cols - 1) / m_owner->m_cols;
            
            float totalW = m_owner->m_cols * m_owner->m_cellWidth + 
                          (m_owner->m_cols - 1) * m_owner->m_colGap;
            float totalH = rows * m_owner->m_cellHeight + 
                          std::max(0, rows - 1) * m_owner->m_rowGap;
            
            return {totalW, totalH};
        }
        
        virtual void onArrangeChildren(const Geometry& geo) override {
            m_geometry = geo;

            int itemCount = static_cast<int>(m_owner->m_items.size());
            if (itemCount == 0 || !m_owner->m_cellGenerator) {
                m_children.clear();
                return;
            }

            geo.assertRenderValid();
            const auto& render = geo.getRender();

            float cellW = m_owner->m_cellWidth;
            float cellH = m_owner->m_cellHeight;
            float rowGap = m_owner->m_rowGap;
            float colGap = m_owner->m_colGap;
            int cols = m_owner->m_cols;

            // Calculate total rows
            // Calculate total rows
            int totalRows = (itemCount + cols - 1) / cols;

            // Calculate visible row range based on scroll offset
            // Use ViewportSize from ScrollBox for strict virtualization (visible area only)
            // fallback to render.size.y if ScrollBox not ready
            float viewportH = (m_owner->m_scrollBox && m_owner->m_scrollBox->getViewportSize() > 0) 
                              ? m_owner->m_scrollBox->getViewportSize() 
                              : render.size.y;
             
            // Calculate row height with gap, ensure non-zero
            float rowTotalHeight = std::max(1.0f, cellH + rowGap);
            
            // Synchronization Fix: Read offset directly from ScrollBox to ensure we match the layout transform exactly.
            float offset = (m_owner->m_scrollBox) ? m_owner->m_scrollBox->getScrollOffset() : 0.0f;
            if (!std::isfinite(offset)) offset = 0.0f;

            int firstRow = static_cast<int>(offset / rowTotalHeight);
            int visibleRows = static_cast<int>(viewportH / rowTotalHeight) + 2;
            
            firstRow = std::max(0, firstRow);
            int lastRow = std::min(totalRows, firstRow + visibleRows);
            
            // Collect visible cells from cache
            m_children.clear();

            for (int row = firstRow; row < lastRow; ++row) {
                for (int col = 0; col < cols; ++col) {
                    int itemIdx = row * cols + col;
                    if (itemIdx >= itemCount) break;

                    // Get or create cached cell
                    auto cellWidget = m_owner->getCachedCell(itemIdx, row, col);
                    if (!cellWidget) continue;

                    // Position cell
                    float x = render.absolutePosition.x + col * (cellW + colGap);
                    float y = render.absolutePosition.y + row * (cellH + rowGap);

                    Geometry cellGeo;
                    // Phase 1: Local geometry
                    cellGeo.local.localPosition = {x - render.absolutePosition.x, y - render.absolutePosition.y};
                    cellGeo.local.size = {cellW, cellH};
                    cellGeo.local.scale = render.scale;

                    // Phase 2: Compute render geometry (absolute coordinates)
                    cellGeo.render.absolutePosition = {x, y};
                    cellGeo.render.size = {cellW, cellH};
                    cellGeo.render.scale = render.scale;
                    cellGeo.render.isValid = true;
                    cellGeo.lifecycle = WidgetLifecycle::LayoutValid;

                    cellWidget->arrangeChildren(cellGeo);
                    m_children.push_back(cellWidget);
                    cellWidget->setParent(this);
                }
            }
        }

        virtual bool shouldYogaRecurseChildren() const override { return false; }
        
    private:
        SGridView* m_owner;
        Slot m_dummySlot;
    public:
        virtual Ref<SWidget> hitTestChildren(const glm::vec2& point) override {
            for (auto it = m_children.rbegin(); it != m_children.rend(); ++it) {
                auto child = *it;
                if (child && child->isVisible()) {
                    auto result = child->hitTestChildren(point);
                    if (result) return result;
                }
            }
            
            // If no child was hit, check if the point is within our scroll box bounds
            // to allow background clicks to be captured even if we have few items.
            if (this->getVisibility() == EVisibility::Visible) {
                if (m_owner->m_scrollBox && m_owner->m_scrollBox->getGeometry().contains(point)) {
                    return this->AsShared();
                } else if (this->containsPoint(point)) {
                    return this->AsShared();
                }
            }
            
            return nullptr;
        }

        virtual void onPaint(const PaintContext& context) const override {
            if (context.elementList) {
                context.elementList->PushLayer(context.elementList->GetCurrentLayerId() + 1);
            }
            for (const auto& child : m_children) {
                if (child->isVisible()) {
                    PaintContext childContext = context;
                    // Use the child's allotted geometry which was set during onArrangeChildren.
                    // This is safe because onArrangeChildren runs before onPaint.
                    childContext.parentGeometry = child->getGeometry(); 
                    
                    // Safety check: if geometry is invalid (e.g. zero size or not laid out), skip or clamp?
                    // Usually SWidget::onPaint handles this, but let's be safe about the context we pass.
                    if (childContext.parentGeometry.isValid()) {
                         child->paint(childContext);
                    }
                }
            }
            if (context.elementList) {
                context.elementList->PopLayer();
            }
        }
    };
    
    public:
    bool isMarqueeSelecting() const {
        return m_virtualBody ? m_virtualBody->m_isMarqueeSelecting : false;
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& event) override {
        if (m_virtualBody) {
            return m_virtualBody->onMouseButtonDown(m_virtualBody->getGeometry(), event);
        }
        return SCompoundWidget::onMouseButtonDown(myGeometry, event);
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_virtualBody) {
            m_virtualBody->onMouseMove(m_virtualBody->getGeometry(), mouseEvent);
        }
        SCompoundWidget::onMouseMove(myGeometry, mouseEvent);
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& event) override {
        if (m_virtualBody) {
            return m_virtualBody->onMouseButtonUp(m_virtualBody->getGeometry(), event);
        }
        return SCompoundWidget::onMouseButtonUp(myGeometry, event);
    }
private:
    // Get cached cell widget, creating if needed
    Ref<SWidget> getCachedCell(int itemIdx, int row, int col) {
        auto it = m_cellCache.find(itemIdx);
        if (it != m_cellCache.end()) {
            return it->second;
        }
        
        // Generate and cache new cell
        auto cellWidget = m_cellGenerator(row, col, m_items[itemIdx]);
        if (cellWidget) {
            m_cellCache[itemIdx] = cellWidget;
        }
        return cellWidget;
    }
    
    std::vector<T> m_items;
    CellGenerator m_cellGenerator;
    std::unordered_map<int, Ref<SWidget>> m_cellCache;  // Item index -> widget
    int m_cacheVersion = 0;  // Incremented when items change
    int m_selectedIndex = -1;
    std::set<int> m_selectedIndices;
    std::function<void(const std::vector<T>&)> m_onMultiSelectionChanged;

    // Signals
    std::function<void(const T&)> m_onItemDoubleClicked;
    std::function<void(const T&)> m_onSelectionChanged;
    std::function<void(const T&)> m_onContextMenuRequested;
    std::function<void()> m_onBackgroundContextMenuRequested;
    std::function<void()> m_onBackgroundClicked;
    
    float m_cellWidth = 100.0f;
    float m_cellHeight = 100.0f;
    int m_cols = 4;
    float m_rowGap = 8.0f;
    float m_colGap = 8.0f;
    bool m_autoAdjustColumns = false; // New flag

    
    Ref<SGridViewBody> m_virtualBody;
    Ref<SScrollBox> m_scrollBox;
    bool m_constructed = false;
    
    friend class SGridViewBody;
};

} // namespace Engivix::UI





