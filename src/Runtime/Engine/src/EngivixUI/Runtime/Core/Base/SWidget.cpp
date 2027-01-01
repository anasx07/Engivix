#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include <iostream>
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
// #include "EngivixUI/Runtime/Renderer/VulkanUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Styles/StyleEngine.h"
#include "EngivixUI/Runtime/Animation/Animation.h"
#include "Managers/LayoutManager.h"


namespace Engivix::UI {

SWidget::SWidget() {
    m_clipToCorners = false;
    m_clipCornerSpec.uniform(0.0f);
    m_hAlign = HAlign::Fill;
    m_vAlign = VAlign::Fill;

    // Yoga Initialization with error handling
    m_yogaNode = YGNodeNew();
    if (!m_yogaNode) {
        UILogger::error("SWidget: Failed to allocate Yoga node - out of memory");
        throw std::bad_alloc();
    }
    YGNodeSetContext(m_yogaNode, this);
}


glm::vec2 SWidget::computeDesiredSize() const {
    // 1. Get content size from subclass
    glm::vec2 size = computeContentSize();

    // 2. Add Padding
    FMargin p = getPadding();
    size.x += p.horizontal();
    size.y += p.vertical();

    // 3. Apply Layout Constraints (Absolute Only)
    // This logic was moved from getDesiredSize() to here to be unified
    for (const auto& rule : m_constraints.rules) {
        if (rule.relativeToParent) continue;

        if (rule.targetAttr == EConstraintAttribute::Width) {
            if (rule.type == EConstraintType::EQ) size.x = rule.value;
            else if (rule.type == EConstraintType::GE) size.x = std::max(size.x, rule.value);
            else if (rule.type == EConstraintType::LE) size.x = std::min(size.x, rule.value);
        } else if (rule.targetAttr == EConstraintAttribute::Height) {
            if (rule.type == EConstraintType::EQ) size.y = rule.value;
            else if (rule.type == EConstraintType::GE) size.y = std::max(size.y, rule.value);
            else if (rule.type == EConstraintType::LE) size.y = std::min(size.y, rule.value);
        }
    }

    return size;
}

SWidget::~SWidget() {

    if (m_yogaNode) {
        // CRITICAL: Detach from parent AND detach all children before freeing
        // so neither parent nor surviving children hold dangling YGNodeRef pointers
        if (YGNodeRef parent = YGNodeGetParent(m_yogaNode)) {
            YGNodeRemoveChild(parent, m_yogaNode);
        }
        YGNodeRemoveAllChildren(m_yogaNode);
        YGNodeSetContext(m_yogaNode, nullptr);
        YGNodeFree(m_yogaNode);
        m_yogaNode = nullptr;
    }
}

std::atomic<bool> SWidget::s_isGlobalDirty = true;

void SWidget::invalidateStyle() {
    m_styleDirty = true;
    // Style changes may affect Yoga layout (padding, margin, etc.)
    bumpHierarchyGeneration();
}

const StyleSet& SWidget::getComputedStyle() const {
    const uint64_t rev = StyleEngine::get().revision();
    if (m_styleDirty || m_cachedStyleRevision != rev) {
        m_cachedComputedStyle = StyleEngine::get().resolve(*this);
        m_cachedStyleRevision = rev;
        m_styleDirty = false;
    }
    return m_cachedComputedStyle;
}

void SWidget::removeFromParent() {
    if (auto parent = getParent()) {
        parent->onRemoveChild(AsShared());
    }
}

    static thread_local bool s_AllowAsyncInvalidate = false;

    void SWidget::SetAllowAsyncInvalidate(bool allow) {
        s_AllowAsyncInvalidate = allow;
    }

    void SWidget::invalidate(EInvalidateReason reason, bool propagateToParent) {
        if (!s_AllowAsyncInvalidate) {
            ENG_UI_ASSERT_MAIN_THREAD();
        }
        if (reason != EInvalidateReason::None) markDirty();
    uint16_t r = static_cast<uint16_t>(reason);
    
    // Every layout-affecting change must increment hierarchy generation.
    // TECHNICAL NOTE: YogaSolver uses an incremental sync optimization where it skips 
    // subtrees that haven't changed. We MUST bump the generation here to signal that 
    // this widget (and its path from the root) needs a fresh Yoga property sync.
    // Failing to do this causes stale layout values (e.g. hidden siblings not being 
    // reflected in the remaining children's size/flex).
    if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::ChildOrder | EInvalidateWidgetReason::Prepass)) {
        bumpHierarchyGeneration();
    }

    // Automatic Dirty Region Tracking
    if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Paint | EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::RenderTransform | EInvalidateWidgetReason::Visibility)) {
        if (m_geometry.isRenderValid() && UIApplication::isSet()) {
            if (auto* renderer = UIApplication::get().getUIRenderer()) {
                glm::vec2 pos = m_geometry.render.absolutePosition;
                glm::vec2 size = m_geometry.render.size * m_geometry.render.scale;
                if (size.x > 0.0f && size.y > 0.0f) {
                    renderer->InvalidateRegion({pos.x, pos.y, size.x, size.y});
                }
            }
        }
    }

    if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Layout | EInvalidateWidgetReason::ChildOrder | EInvalidateWidgetReason::Prepass)) {
        if (!m_layoutDirty) {
            m_layoutDirty = true;
            m_sizeDirty = true;
            m_geometry.invalidateLayout();
            
            // Register with LayoutManager for iterative solving
            if (auto self = AsShared()) {
                LayoutManager::get().invalidateLayout(self);
            }
        }
    }
    
    if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Paint | EInvalidateWidgetReason::Volatility | EInvalidateWidgetReason::RenderTransform | EInvalidateWidgetReason::Visibility)) {
        m_paintDirty = true;
    }
    
    // Propagate to parent if requested
    // OPTIMIZATION: Stop at layout-isolated containers (SScrollBox, SWindow, SInvalidationPanel, etc.)
    // These containers have fixed dimensions or cached subtrees, so child changes don't affect ancestors
    if (propagateToParent) {
        if (auto parent = getParent()) {
            // Subtree Isolation: Stop propagation at isolated containers for Layout changes
            if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Layout)) {
                // Don't propagate if parent is isolated - child size changes don't affect it
                if (parent->isLayoutIsolated()) {
                    parent->m_layoutDirty = true;
                    parent->m_sizeDirty = true;
                    parent->bumpHierarchyGeneration();
                    if (auto pShared = parent->AsShared()) {
                        LayoutManager::get().invalidateLayout(pShared);
                    }
                    return;
                }
                
                // CRITICAL: Parent hierarchy MUST also be bumped to ensure recursion reaches the dirty child
                parent->bumpHierarchyGeneration();

                // Skip if parent is already dirty (avoid redundant work)
                if (parent->m_layoutDirty) return;
            }
            if (EnumHasAnyFlags(reason, EInvalidateWidgetReason::Paint) && parent->m_paintDirty) return;

            parent->invalidate(reason, true);
        }
    }

}

void SWidget::invalidateLayout() {
    invalidate(EInvalidateReason::Layout, true);
}

void SWidget::invalidateLocalOnly(EInvalidateReason reason) {
    invalidate(reason, false);
}

void SWidget::invalidateCache() {
    m_sizeDirty = true;
    invalidate(EInvalidateReason::Layout, true);
}

void SWidget::arrangeChildren(const Geometry& allottedGeometry) {
    // Update our geometry with the allotted geometry
    bool changed = (m_geometry != allottedGeometry);
    
    m_geometry = allottedGeometry;
    m_geometry.lifecycle = WidgetLifecycle::LayoutValid;

    if (!m_layoutDirty && allottedGeometry == m_cacheGeometry) {
        return;
    }
    
    // If geometry changed, invalidate (records new dirty region)
    if (changed) {
        invalidate(EInvalidateReason::Paint, false);
    }

    m_cacheGeometry = allottedGeometry;
    onArrangeChildren(allottedGeometry);
    m_layoutDirty = false;
}

void SWidget::setParent(SWidget* parent) {
    auto oldParent = m_parent.lock();
    if (oldParent == parent) return; // No change

    // 1. Detach from old
    if (oldParent) {
        m_attached = false;
        invalidate(EInvalidateReason::Paint, false); // Invalidate old position on screen
        onDetached(); // Always fire
        // Bump old parent's hierarchy generation - child removed
        oldParent->bumpHierarchyGeneration();
    }

    m_parent = parent;

    // 2. Attach to new
    if (parent) {
        m_attached = true;
        // Verify lifecycle (Attached implies Created?)
        if (m_geometry.lifecycle == WidgetLifecycle::None) {
             m_geometry.lifecycle = WidgetLifecycle::Created;
        }
        onAttached(); // Always fire
        invalidate(EInvalidateReason::Paint, false); // Invalidate new position on screen
        // Bump new parent's hierarchy generation - child added
        parent->bumpHierarchyGeneration();
    } else {
        // Detached completely
         m_geometry.lifecycle = WidgetLifecycle::Created; 
    }
}

bool SWidget::canBeCulledByPaint() const {
    if (auto parent = getParent()) {
        if (parent->isLayoutIsolated()) {
            return false;
        }
    }
    return true;
}

void SWidget::paint(const PaintContext& context) const {
    ENG_UI_ASSERT_MAIN_THREAD();
    if (m_visibility == EVisibility::Collapsed || m_visibility == EVisibility::Hidden) return;

    // =====================================================================
    // PAINT CULLING: Skip widgets completely outside the visible clip rect
    // =====================================================================
    // This optimization prevents vertex generation and onPaint logic for
    // widgets that are entirely outside the visible area (e.g., scrolled out).
    // AABB check: widget bounds vs current clip rect
    // =====================================================================
    if (m_geometry.isRenderValid() && canBeCulledByPaint()) {
        glm::vec4 clipRect = context.renderer.getCurrentClipRect();
        
        // Only cull if there's an active clip rect (non-zero)
        if (clipRect.z > 0.001f && clipRect.w > 0.001f) {
            // Widget AABB in absolute coordinates
            glm::vec2 widgetMin = m_geometry.render.absolutePosition;
            glm::vec2 widgetMax = widgetMin + m_geometry.render.size * m_geometry.render.scale;
            
            // Clip rect: {x, y, width, height}
            glm::vec2 clipMin(clipRect.x, clipRect.y);
            glm::vec2 clipMax(clipMin + glm::vec2(clipRect.z, clipRect.w));
            
            // AABB intersection test: if widget is completely outside clip, skip
            if (widgetMax.x < clipMin.x || widgetMin.x > clipMax.x ||
                widgetMax.y < clipMin.y || widgetMin.y > clipMax.y) {
                // Widget is entirely outside visible area - skip painting
                return;
            }
        }
    }

    // 1. Immediate Mode (No caching for now in Engivix)
    onPaint(context);
    return;
}

void* SWidget::getNativeWindowContext() {
    if (m_windowContextOverride) return m_windowContextOverride;
    
    if (auto parent = getParent()) {
        return parent->getNativeWindowContext();
    }
    return UIApplication::isSet() ? &UIApplication::get() : nullptr;
}

// --- Yoga Flexbox Properties ---

SWidget& SWidget::flexGrow(float grow) {
    m_explicitFlexGrow = grow;  // Store explicit value (takes priority over hint)
    if (m_yogaNode) {
        YGNodeStyleSetFlexGrow(m_yogaNode, grow);
        bumpHierarchyGeneration(); // Style affects Yoga layout
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::flexShrink(float shrink) {
    m_explicitFlexShrink = shrink;  // Store explicit value
    if (m_yogaNode) {
        YGNodeStyleSetFlexShrink(m_yogaNode, shrink);
        bumpHierarchyGeneration(); // Style affects Yoga layout
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::flexBasis(float basis) {
    m_explicitFlexBasis = basis;  // Store explicit value
    if (m_yogaNode) {
        YGNodeStyleSetFlexBasis(m_yogaNode, basis);
        bumpHierarchyGeneration(); // Style affects Yoga layout
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::flexBasisPercent(float percent) {
    m_explicitFlexBasis = percent;  // Store explicit value (percent stored as negative)
    if (m_yogaNode) {
        YGNodeStyleSetFlexBasisPercent(m_yogaNode, percent);
        bumpHierarchyGeneration(); // Style affects Yoga layout
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::aspectRatio(float ratio) {
    if (m_yogaNode) {
        YGNodeStyleSetAspectRatio(m_yogaNode, ratio);
        bumpHierarchyGeneration(); // Style affects Yoga layout
        invalidateLayout();
    }
    return *this;
}

// =========================================================================
// Yoga Position Properties (v4.1)
// =========================================================================

SWidget& SWidget::positionAbsolute() {
    m_positionType = YGPositionTypeAbsolute;
    if (m_yogaNode) {
        YGNodeStyleSetPositionType(m_yogaNode, YGPositionTypeAbsolute);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::positionRelative() {
    m_positionType = YGPositionTypeRelative;
    if (m_yogaNode) {
        YGNodeStyleSetPositionType(m_yogaNode, YGPositionTypeRelative);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::setPosition(float left, float top, float right, float bottom) {
    m_positionLeft = left;
    m_positionTop = top;
    m_positionRight = (right == YGUndefined) ? std::nullopt : std::optional<float>(right);
    m_positionBottom = (bottom == YGUndefined) ? std::nullopt : std::optional<float>(bottom);
    
    if (m_yogaNode) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeLeft, left);
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeTop, top);
        if (right != YGUndefined) YGNodeStyleSetPosition(m_yogaNode, YGEdgeRight, right);
        if (bottom != YGUndefined) YGNodeStyleSetPosition(m_yogaNode, YGEdgeBottom, bottom);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::setPositionLeft(float value) {
    m_positionLeft = value;
    if (m_yogaNode) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeLeft, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::setPositionTop(float value) {
    m_positionTop = value;
    if (m_yogaNode) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeTop, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::setPositionRight(float value) {
    m_positionRight = value;
    if (m_yogaNode) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeRight, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::setPositionBottom(float value) {
    m_positionBottom = value;
    if (m_yogaNode) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeBottom, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

// =========================================================================
// Yoga Border Properties (v4.1)
// =========================================================================

SWidget& SWidget::layoutBorder(float uniform) {
    m_layoutBorderLeft = m_layoutBorderTop = m_layoutBorderRight = m_layoutBorderBottom = uniform;
    if (m_yogaNode) {
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeAll, uniform);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::layoutBorder(float left, float top, float right, float bottom) {
    m_layoutBorderLeft = left;
    m_layoutBorderTop = top;
    m_layoutBorderRight = right;
    m_layoutBorderBottom = bottom;
    if (m_yogaNode) {
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeLeft, left);
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeTop, top);
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeRight, right);
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeBottom, bottom);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

// =========================================================================
// Yoga Gap Properties (v4.1)
// =========================================================================

SWidget& SWidget::gap(float value) {
    m_gap = value;
    if (m_yogaNode) {
        YGNodeStyleSetGap(m_yogaNode, YGGutterAll, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::rowGap(float value) {
    m_rowGap = value;
    if (m_yogaNode) {
        YGNodeStyleSetGap(m_yogaNode, YGGutterRow, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::columnGap(float value) {
    m_columnGap = value;
    if (m_yogaNode) {
        YGNodeStyleSetGap(m_yogaNode, YGGutterColumn, value);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

// =========================================================================
// Yoga Direction (v4.1) - RTL Support
// =========================================================================

SWidget& SWidget::directionLTR() {
    m_direction = YGDirectionLTR;
    if (m_yogaNode) {
        YGNodeStyleSetDirection(m_yogaNode, YGDirectionLTR);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::directionRTL() {
    m_direction = YGDirectionRTL;
    if (m_yogaNode) {
        YGNodeStyleSetDirection(m_yogaNode, YGDirectionRTL);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

SWidget& SWidget::directionInherit() {
    m_direction = YGDirectionInherit;
    if (m_yogaNode) {
        YGNodeStyleSetDirection(m_yogaNode, YGDirectionInherit);
        bumpHierarchyGeneration();
        invalidateLayout();
    }
    return *this;
}

void SWidget::syncYogaProperties() {
    if (!m_yogaNode) return;

    // 1. Mandatory State Reset (Recovery for Persistent Nodes)
    // Yoga nodes are persistent. We MUST reset these to engine defaults 
    // every sync to prevent legacy layout states from "bleeding" across frames.
    // CRITICAL: We set FlexShrink to 0.0 by default to protect leaf content (Text/Icons)
    // from being squashed by Yoga. Parent containers (BoxPanel) can override this.
    YGNodeStyleSetFlexGrow(m_yogaNode, 0.0f);
    YGNodeStyleSetFlexShrink(m_yogaNode, 0.0f);
    YGNodeStyleSetFlexBasisAuto(m_yogaNode);
    YGNodeStyleSetPositionType(m_yogaNode, YGPositionTypeRelative);
    YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignAuto);

    // 2. Style-System Constraints (Padding / Margin)
    const FMargin p = getPadding();
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeLeft, p.Left);
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeTop, p.Top);
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeRight, p.Right);
    YGNodeStyleSetPadding(m_yogaNode, YGEdgeBottom, p.Bottom);

    const FMargin m = getMargin();
    YGNodeStyleSetMargin(m_yogaNode, YGEdgeLeft, m.Left);
    YGNodeStyleSetMargin(m_yogaNode, YGEdgeTop, m.Top);
    YGNodeStyleSetMargin(m_yogaNode, YGEdgeRight, m.Right);
    YGNodeStyleSetMargin(m_yogaNode, YGEdgeBottom, m.Bottom);

    // 3. Apply Logical Constraints (Size, AspectRatio)
    YGNodeStyleSetWidthAuto(m_yogaNode);
    YGNodeStyleSetHeightAuto(m_yogaNode);
    YGNodeStyleSetMinWidth(m_yogaNode, YGUndefined);
    YGNodeStyleSetMinHeight(m_yogaNode, YGUndefined);
    YGNodeStyleSetMaxWidth(m_yogaNode, YGUndefined);
    YGNodeStyleSetMaxHeight(m_yogaNode, YGUndefined);
    YGNodeStyleSetAspectRatio(m_yogaNode, YGUndefined);

    bool hasWidthConstraint = false;
    bool hasHeightConstraint = false;
    const auto& constraints = getConstraints();
    for (const auto& rule : constraints.rules) {
        if (rule.relativeToParent) continue; 

        if (rule.targetAttr == EConstraintAttribute::Width) {
            hasWidthConstraint = true;
            if (rule.type == EConstraintType::EQ) YGNodeStyleSetWidth(m_yogaNode, rule.value);
            else if (rule.type == EConstraintType::GE) YGNodeStyleSetMinWidth(m_yogaNode, rule.value);
            else if (rule.type == EConstraintType::LE) YGNodeStyleSetMaxWidth(m_yogaNode, rule.value);
        } else if (rule.targetAttr == EConstraintAttribute::Height) {
            hasHeightConstraint = true;
            if (rule.type == EConstraintType::EQ) YGNodeStyleSetHeight(m_yogaNode, rule.value);
            else if (rule.type == EConstraintType::GE) YGNodeStyleSetMinHeight(m_yogaNode, rule.value);
            else if (rule.type == EConstraintType::LE) YGNodeStyleSetMaxHeight(m_yogaNode, rule.value);
        } else if (rule.targetAttr == EConstraintAttribute::AspectRatio) {
            YGNodeStyleSetAspectRatio(m_yogaNode, rule.value);
        }
    }

    // 4. Map Alignment to Align-Self (Cross-Axis)
    if (!hasWidthConstraint) {
        if (m_hAlign == HAlign::Fill) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignStretch);
        else if (m_hAlign == HAlign::Center) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignCenter);
        else if (m_hAlign == HAlign::Left) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignFlexStart);
        else if (m_hAlign == HAlign::Right) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignFlexEnd);
    }
    
    if (!hasHeightConstraint) {
        if (m_vAlign == VAlign::Fill) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignStretch);
        else if (m_vAlign == VAlign::Center) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignCenter);
        else if (m_vAlign == VAlign::Top) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignFlexStart);
        else if (m_vAlign == VAlign::Bottom) YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignFlexEnd);
    }

    // 5. Apply Flex Properties (Explicit takes priority over hints)
    // This resolves the FlexGrowHint vs Direct FlexGrow conflict
    float grow = m_explicitFlexGrow.value_or(m_flexGrowHint);
    if (grow > 0.0f) {
        YGNodeStyleSetFlexGrow(m_yogaNode, grow);
        YGNodeStyleSetFlexBasis(m_yogaNode, 0.0f);
    }
    
    // Apply explicit flex shrink if set
    if (m_explicitFlexShrink.has_value()) {
        YGNodeStyleSetFlexShrink(m_yogaNode, m_explicitFlexShrink.value());
    }
    
    // Apply explicit flex basis if set (overrides the 0.0f from above)
    if (m_explicitFlexBasis.has_value()) {
        YGNodeStyleSetFlexBasis(m_yogaNode, m_explicitFlexBasis.value());
    }

    // 6. Apply Position Type (Absolute/Relative)
    YGNodeStyleSetPositionType(m_yogaNode, m_positionType);
    
    // Apply absolute position values if set
    if (m_positionLeft.has_value()) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeLeft, m_positionLeft.value());
    }
    if (m_positionTop.has_value()) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeTop, m_positionTop.value());
    }
    if (m_positionRight.has_value()) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeRight, m_positionRight.value());
    }
    if (m_positionBottom.has_value()) {
        YGNodeStyleSetPosition(m_yogaNode, YGEdgeBottom, m_positionBottom.value());
    }

    // 7. Apply Layout Border (affects layout, not visual)
    if (m_layoutBorderLeft > 0.0f) {
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeLeft, m_layoutBorderLeft);
    }
    if (m_layoutBorderTop > 0.0f) {
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeTop, m_layoutBorderTop);
    }
    if (m_layoutBorderRight > 0.0f) {
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeRight, m_layoutBorderRight);
    }
    if (m_layoutBorderBottom > 0.0f) {
        YGNodeStyleSetBorder(m_yogaNode, YGEdgeBottom, m_layoutBorderBottom);
    }

    // 8. Apply Gap (for flex containers)
    if (m_gap != YGUndefined) {
        YGNodeStyleSetGap(m_yogaNode, YGGutterAll, m_gap);
    }
    if (m_rowGap != YGUndefined) {
        YGNodeStyleSetGap(m_yogaNode, YGGutterRow, m_rowGap);
    }
    if (m_columnGap != YGUndefined) {
        YGNodeStyleSetGap(m_yogaNode, YGGutterColumn, m_columnGap);
    }

    // 9. Apply Direction (RTL support)
    YGNodeStyleSetDirection(m_yogaNode, m_direction);

    // 10. Map Visibility to Yoga Display
    if (m_visibility == EVisibility::Collapsed) {
        YGNodeStyleSetDisplay(m_yogaNode, YGDisplayNone);
    } else {
        YGNodeStyleSetDisplay(m_yogaNode, YGDisplayFlex);
    }

    // 11. Specialized Lifecycle Hooks
    syncYogaStyle();
}

// =========================================================================
// Unified Animation API Implementation
// =========================================================================

std::shared_ptr<FAnimation> SWidget::animateOpacity(float targetOpacity, float duration, EEasing easing) {
    float currentOpacity = getOpacity();
    WeakRef<SWidget> weakSelf = AsShared();
    
    return AnimationManager::get().animate(currentOpacity, targetOpacity, duration,
        [weakSelf](float value) {
            if (auto widget = weakSelf.lock()) {
                widget->style(StylePropertyIds::Opacity, value);
                widget->invalidate(EInvalidateReason::Paint, false);
            }
        }, easing);
}

std::shared_ptr<FAnimation> SWidget::animatePadding(const FMargin& targetPadding, float duration, EEasing easing) {
    FMargin currentPadding = getPadding();
    WeakRef<SWidget> weakSelf = AsShared();
    
    // Animate each component separately using a single animation with custom interpolation
    return AnimationManager::get().animate(0.0f, 1.0f, duration,
        [weakSelf, currentPadding, targetPadding](float t) {
            if (auto widget = weakSelf.lock()) {
                FMargin interpolated;
                interpolated.Left = currentPadding.Left + (targetPadding.Left - currentPadding.Left) * t;
                interpolated.Top = currentPadding.Top + (targetPadding.Top - currentPadding.Top) * t;
                interpolated.Right = currentPadding.Right + (targetPadding.Right - currentPadding.Right) * t;
                interpolated.Bottom = currentPadding.Bottom + (targetPadding.Bottom - currentPadding.Bottom) * t;
                widget->style(StylePropertyIds::Padding, interpolated);
            }
        }, easing);
}

std::shared_ptr<FAnimation> SWidget::animateScale(const glm::vec2& targetScale, float duration, EEasing easing) {
    glm::vec2 currentScale = getScale();
    WeakRef<SWidget> weakSelf = AsShared();
    
    return AnimationManager::get().animate(0.0f, 1.0f, duration,
        [weakSelf, currentScale, targetScale](float t) {
            if (auto widget = weakSelf.lock()) {
                glm::vec2 interpolated;
                interpolated.x = currentScale.x + (targetScale.x - currentScale.x) * t;
                interpolated.y = currentScale.y + (targetScale.y - currentScale.y) * t;
                widget->style(StylePropertyIds::Transform_Scale, interpolated);
                widget->invalidate(EInvalidateReason::Paint, false);
            }
        }, easing);
}

std::shared_ptr<FAnimation> SWidget::animateProperty(FPropertyId propertyId, float from, float to, float duration, EEasing easing) {
    WeakRef<SWidget> weakSelf = AsShared();
    
    return AnimationManager::get().animate(from, to, duration,
        [weakSelf, propertyId](float value) {
            if (auto widget = weakSelf.lock()) {
                widget->style(propertyId, value);
            }
        }, easing);
}

std::shared_ptr<FAnimation> SWidget::fadeIn(float duration, EEasing easing) {
    return animateOpacity(1.0f, duration, easing);
}

std::shared_ptr<FAnimation> SWidget::fadeOut(float duration, EEasing easing) {
    return animateOpacity(0.0f, duration, easing);
}

std::shared_ptr<FAnimation> SWidget::animatePop(float scale, float duration) {
    glm::vec2 currentScale = getScale();
    glm::vec2 popScale = currentScale * scale;
    WeakRef<SWidget> weakSelf = AsShared();
    
    // Create pop-up animation
    auto popUp = AnimationManager::get().animate(0.0f, 1.0f, duration * 0.5f,
        [weakSelf, currentScale, popScale](float t) {
            if (auto widget = weakSelf.lock()) {
                glm::vec2 s;
                s.x = currentScale.x + (popScale.x - currentScale.x) * t;
                s.y = currentScale.y + (popScale.y - currentScale.y) * t;
                widget->style(StylePropertyIds::Transform_Scale, s);
                widget->invalidate(EInvalidateReason::Paint, false);
            }
        }, EEasing::EaseOutQuad);
    
    // Create pop-down animation
    auto popDown = AnimationManager::get().animate(0.0f, 1.0f, duration * 0.5f,
        [weakSelf, popScale, currentScale](float t) {
            if (auto widget = weakSelf.lock()) {
                glm::vec2 s;
                s.x = popScale.x + (currentScale.x - popScale.x) * t;
                s.y = popScale.y + (currentScale.y - popScale.y) * t;
                widget->style(StylePropertyIds::Transform_Scale, s);
                widget->invalidate(EInvalidateReason::Paint, false);
            }
        }, EEasing::EaseInQuad);
    
    // Chain animations
    popUp->onComplete([popDown]() {
        popDown->start();
    });
    
    popUp->start();
    return popUp;
}

Ref<SWindow> SWidget::getWindow() {
    if (auto parent = getParent()) {
      return parent->getWindow();
    }
    return nullptr;
}

} // namespace Engivix::UI





