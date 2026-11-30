#include "EngivixUI/Runtime/Widgets/Layout/SInvalidationPanel.h"

namespace Engivix::UI {

SInvalidationPanel::SInvalidationPanel() {
    m_needsSlowPathLayout = true;
    m_needsSlowPathPaint = true;
}

void SInvalidationPanel::SetCanCache(bool canCache) {
    if (m_canCache != canCache) {
        m_canCache = canCache;
        InvalidateSlowPath();
    }
}

bool SInvalidationPanel::CanCacheThisFrame() const {
    return m_canCache && s_globalInvalidationPanelsEnabled;
}

void SInvalidationPanel::InvalidateSlowPath() {
    m_needsSlowPathLayout = true;
    m_needsSlowPathPaint = true;
    m_cachedElementList.Clear();
    invalidate(EInvalidateWidgetReason::All, true);
}

void SInvalidationPanel::invalidate(EInvalidateWidgetReason reason, bool propagateToParent) {
    if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::ChildOrder | EInvalidateWidgetReason::Prepass)) {
        m_needsSlowPathLayout = true;
    }
    if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Paint | EInvalidateWidgetReason::RenderTransform | EInvalidateWidgetReason::Visibility | EInvalidateWidgetReason::All)) {
        m_needsSlowPathPaint = true;
        m_cachedElementList.Clear();
    }
    SCompoundWidget::invalidate(reason, propagateToParent);
}

void SInvalidationPanel::onArrangeChildren(const Geometry& allottedGeometry) {
    bool canCache = CanCacheThisFrame();
    bool geometrySame = (m_cachedAllottedGeometry == allottedGeometry);

    if (canCache && !m_needsSlowPathLayout && !m_layoutDirty && geometrySame) {
        // Fast-path: Skip recursive DFS layout calculation for children
        m_fastPathLayoutCount++;
        return;
    }

    // Slow-path: Full layout computation and cache update
    m_slowPathLayoutCount++;
    m_cachedAllottedGeometry = allottedGeometry;
    SCompoundWidget::onArrangeChildren(allottedGeometry);
    m_needsSlowPathLayout = false;
    m_layoutDirty = false;
}

void SInvalidationPanel::onPaint(const PaintContext& context) const {
    bool canCache = CanCacheThisFrame();

    if (canCache && !m_needsSlowPathPaint) {
        // Fast-path: Skip regenerating paint primitives and DFS traversal
        m_fastPathPaintCount++;
        if (context.elementList) {
            context.elementList->Append(m_cachedElementList);
        } else {
            SCompoundWidget::onPaint(context);
        }
        return;
    }

    // Slow-path: Re-record drawing elements into cached list
    m_slowPathPaintCount++;
    m_cachedElementList.Clear();

    PaintContext recordContext = context;
    recordContext.elementList = &m_cachedElementList;

    FSlateWindowElementList* prevList = context.renderer.GetActiveElementList();
    context.renderer.SetActiveElementList(&m_cachedElementList);

    SCompoundWidget::onPaint(recordContext);

    context.renderer.SetActiveElementList(prevList);

    if (context.elementList) {
        context.elementList->Append(m_cachedElementList);
    }
    m_needsSlowPathPaint = false;
}

} // namespace Engivix::UI
