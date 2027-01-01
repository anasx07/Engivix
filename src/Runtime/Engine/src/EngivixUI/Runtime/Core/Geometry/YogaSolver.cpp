#include "YogaSolver.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <cmath>

namespace Engivix::UI {

void YogaSolver::solve(Ref<SWidget> root, float availableWidth, float availableHeight) {
    if (!root || !root->getYogaNode()) return;
    if (!std::isfinite(availableWidth) || !std::isfinite(availableHeight) ||
        availableWidth <= 0.0f || availableHeight <= 0.0f) {
        return;
    }

    // 1. Build/Sync the Yoga Tree (Incremental - only sync changed subtrees)
    buildYogaTree(root);

    // 2. Calculate Layout
    // TECHNICAL NOTE: Current screen size is in physical pixels.
    // However, fonts and measurement work in logical units.
    // We convert everything to logical space for Yoga to calculate.
    float rawScale = root->getGeometry().scale();
    float scale = (std::isfinite(rawScale) && rawScale > 0.0f) ? rawScale : 1.0f;
    float logicalW = availableWidth / scale;
    float logicalH = availableHeight / scale;

    // Explicitly set the root node's size to match the available space if it is a true root without parent,
    // or if its parent does not participate in Yoga layout (e.g. SGraphPanel / SCanvas).
    bool isTrueRoot = (root->getParent() == nullptr) || 
                      (root->getParent() && !root->getParent()->shouldYogaRecurseChildren());
    if (isTrueRoot) {
        YGNodeStyleSetWidth(root->getYogaNode(), logicalW);
        YGNodeStyleSetHeight(root->getYogaNode(), logicalH);
    }
    
    YGNodeCalculateLayout(root->getYogaNode(), logicalW, logicalH, YGDirectionLTR);

    // 3. Validate layout results
    float layoutWidth = YGNodeLayoutGetWidth(root->getYogaNode());
    float layoutHeight = YGNodeLayoutGetHeight(root->getYogaNode());
    
    if (layoutWidth <= 0.0f || layoutHeight <= 0.0f) {
        UILogger::warn("YogaSolver: Layout returned zero-sized result ({}x{}) for root widget. "
                       "Logical requested: {}x{}", layoutWidth, layoutHeight, logicalW, logicalH);
    }

#ifdef ENG_UI_DEBUG_LAYOUT
    // Debug: Print tree if logging enabled
    if (s_debugLoggingEnabled) {
        debugPrintTree(root.get());
    }
#endif

    // 4. Apply Results back to SWidgets
    // Preserve the absolute position of the root node, in case this is an isolated subtree.
    float rootLeft = YGNodeLayoutGetLeft(root->getYogaNode()) * scale;
    float rootTop = YGNodeLayoutGetTop(root->getYogaNode()) * scale;
    float offsetX = root->getGeometry().absolutePosition().x - rootLeft;
    float offsetY = root->getGeometry().absolutePosition().y - rootTop;
    
    applyResults(root, offsetX, offsetY, scale);
}

void YogaSolver::buildYogaTree(Ref<SWidget> widget) {
    YGNodeRef node = widget->getYogaNode();
    if (!node) return;

    // Incremental Sync: Skip if hierarchy hasn't changed since last sync
    if (!widget->needsYogaSync()) {
        return;
    }

    // 1. Clear measure function and children before rebuilding
    // Yoga doesn't allow nodes with measure functions to have children
    YGNodeRemoveAllChildren(node);
    YGNodeSetMeasureFunc(node, nullptr);

    // 2. Build children first (Recursive)
    bool hasChildren = false;
    if (widget->shouldYogaRecurseChildren()) {
        widget->onVisitChildren([&](Ref<SWidget> child) {
            if (child && child->participatesInLayout()) {
                buildYogaTree(child);
                YGNodeRef childYG = child->getYogaNode();
                if (childYG) {
                    YGNodeRef currentParent = YGNodeGetParent(childYG);
                    if (currentParent == node) {
                        hasChildren = true;
                        return;
                    }
                    if (currentParent != nullptr) {
                        YGNodeRemoveChild(currentParent, childYG);
                    }
                    YGNodeInsertChild(node, childYG, (uint32_t)YGNodeGetChildCount(node));
                    hasChildren = true;
                }
            }
        });
    }

    // 3. If no children, this is a leaf node that needs to be measured
    // TECHNICAL NOTE: Yoga's measure function (measureWidget) expects and returns logical units.
    // The widget's computeContentSize() should also return logical units.
    // The YogaSolver handles scaling these logical units to physical pixels during applyResults.
    if (!hasChildren) {
        YGNodeSetMeasureFunc(node, &YogaSolver::measureWidget);
    }

    // 4. Sync widget properties (including syncYogaStyle which may override child properties)
    // Post-Order traversal ensures "Parent Wins" - we set our own properties AND our 
    // container/slots can set properties on OUR children after they've synced themselves.
    widget->syncYogaProperties();
    
    // 5. Mark as synced
    widget->setLastYogaSyncGeneration(widget->getHierarchyGeneration());
}

void YogaSolver::applyResults(Ref<SWidget> widget, float offsetX, float offsetY, float scale) {
    YGNodeRef node = widget->getYogaNode();
    if (!node) return;

    // Yoga operates in Logical Units. We MUST scale results back to Physical Pixels
    // for the final Geometry storage used by the renderer.
    float left = YGNodeLayoutGetLeft(node) * scale;
    float top = YGNodeLayoutGetTop(node) * scale;
    float width = YGNodeLayoutGetWidth(node) * scale;
    float height = YGNodeLayoutGetHeight(node) * scale;

    // Update Widget Geometry
    Geometry geo = widget->getGeometry();
    geo.local.localPosition = {left, top};
    geo.local.size = {width, height};
    geo.render.absolutePosition = {offsetX + left, offsetY + top};
    geo.render.size = {width, height};
    geo.render.scale = scale; // Maintain scale
    geo.render.isValid = true;
    geo.lifecycle = WidgetLifecycle::LayoutValid;

    // Use arrangeChildren to set geometry AND trigger onArrangeChildren lifecycle
    widget->setIsArrangingFromYoga(true);
    widget->arrangeChildren(geo);
    widget->setIsArrangingFromYoga(false);

    // Recurse ONLY to children that are part of this Yoga node's tree.
    // This prevents "Shadow Tree" corruption where Yoga overrides the geometry 
    // of manually-arranged widgets (like items in a virtualized Grid).
    widget->onVisitChildren([&](Ref<SWidget> child) {
        if (child && child->participatesInLayout()) {
            YGNodeRef childNode = child->getYogaNode();
            if (childNode && YGNodeGetParent(childNode) == node) {
                applyResults(child, geo.render.absolutePosition.x, geo.render.absolutePosition.y, scale);
            }
        }
    });
}

YGSize YogaSolver::measureWidget(YGNodeConstRef node, float width, YGMeasureMode widthMode, float height, YGMeasureMode heightMode) {
    SWidget* widget = static_cast<SWidget*>(YGNodeGetContext(node));
    if (!widget) return {0, 0};

    // Check cache - Yoga may call measure multiple times per layout pass
    auto& cache = widget->getMeasureCache();
    uint64_t contentGen = widget->getContentGeneration();
    
    if (cache.matches(width, widthMode, height, heightMode, contentGen)) {
        return cache.cachedSize;
    }

    // TECHNICAL NOTE: Yoga solver operates strictly in Logical Units (DPI-independent).
    // The measurement function returns logical content size, and Yoga distributes
    // space accordingly. We scale these values to Physical Pixels in applyResults().
    glm::vec2 content = widget->computeContentSize();
    if (content.x <= 0.0f && content.y <= 0.0f) {
        content = widget->getDesiredSize();
    }
    
    YGSize size;
    size.width = content.x;
    size.height = content.y;

    if (widthMode == YGMeasureModeExactly) size.width = width;
    else if (widthMode == YGMeasureModeAtMost) size.width = std::min(content.x, width);

    if (heightMode == YGMeasureModeExactly) size.height = height;
    else if (heightMode == YGMeasureModeAtMost) size.height = std::min(content.y, height);

    // Update cache
    cache.update(width, widthMode, height, heightMode, contentGen, size);

    return size;
}

#ifdef ENG_UI_DEBUG_LAYOUT
bool YogaSolver::s_debugLoggingEnabled = false;

void YogaSolver::debugPrintTree(SWidget* root, bool includeStyle, bool includeLayout, bool includeChildren) {
    if (!root || !root->getYogaNode()) {
        UILogger::info("YogaSolver::debugPrintTree: Invalid root or no Yoga node");
        return;
    }
    
    YGPrintOptions options = (YGPrintOptions)0;
    if (includeStyle) options = (YGPrintOptions)(options | YGPrintOptionsStyle);
    if (includeLayout) options = (YGPrintOptions)(options | YGPrintOptionsLayout);
    if (includeChildren) options = (YGPrintOptions)(options | YGPrintOptionsChildren);
    
    UILogger::info("=== Yoga Tree Debug Output ===");
    YGNodePrint(root->getYogaNode(), options);
    UILogger::info("=== End Yoga Tree ===");
}
#endif

} // namespace Engivix::UI
