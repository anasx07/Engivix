#include "LayoutResolver.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include <algorithm>

namespace Engivix::UI {

FResolvedLayout LayoutResolver::resolve(const FLayoutConstraints& constraints, const glm::vec2& parentSize, const glm::vec2& desiredSize) {
    FResolvedLayout result;
    result.size = desiredSize;
    result.position = {0, 0};
    result.isValid = true;

    if (constraints.rules.empty()) return result;

    float left = 0, top = 0, right = 0, bottom = 0;
    float width = desiredSize.x, height = desiredSize.y;
    float centerX = 0, centerY = 0;
    float aspectRatio = 0;

    bool hasLeft = false, hasTop = false, hasRight = false, hasBottom = false;
    bool hasWidth = false, hasHeight = false;
    bool hasCenterX = false, hasCenterY = false;

    // 1. Gather Values
    for (const auto& rule : constraints.rules) {
        float parentDim = (rule.targetAttr == EConstraintAttribute::Width || 
                           rule.targetAttr == EConstraintAttribute::Left || 
                           rule.targetAttr == EConstraintAttribute::Right || 
                           rule.targetAttr == EConstraintAttribute::CenterX) ? parentSize.x : parentSize.y;
        
        float val = (rule.relativeToParent ? rule.value * parentDim : rule.value) + rule.constant;

        switch (rule.targetAttr) {
            case EConstraintAttribute::Left: left = val; hasLeft = true; break;
            case EConstraintAttribute::Top: top = val; hasTop = true; break;
            case EConstraintAttribute::Right: right = val; hasRight = true; break;
            case EConstraintAttribute::Bottom: bottom = val; hasBottom = true; break;
            case EConstraintAttribute::Width: width = val; hasWidth = true; break;
            case EConstraintAttribute::Height: height = val; hasHeight = true; break;
            case EConstraintAttribute::CenterX: centerX = val; hasCenterX = true; break;
            case EConstraintAttribute::CenterY: centerY = val; hasCenterY = true; break;
            case EConstraintAttribute::AspectRatio: aspectRatio = rule.value; break;
            default: break;
        }
    }

    // 2. Resolve Size
    // Width
    if (hasWidth) result.size.x = width;
    else if (hasLeft && hasRight) result.size.x = std::max(0.0f, parentSize.x - left - right);
    else result.size.x = desiredSize.x;

    // Height
    if (hasHeight) result.size.y = height;
    else if (hasTop && hasBottom) result.size.y = std::max(0.0f, parentSize.y - top - bottom);
    else result.size.y = desiredSize.y;

    // Aspect Ratio override
    if (aspectRatio > 0.0f) {
        if (hasWidth && !hasHeight) result.size.y = result.size.x / aspectRatio;
        else if (hasHeight && !hasWidth) result.size.x = result.size.y * aspectRatio;
        else if (!hasWidth && !hasHeight) result.size.y = result.size.x / aspectRatio; // Default to width driving height
    }

    // 3. Resolve Position
    // X
    if (hasCenterX) result.position.x = centerX - (result.size.x * 0.5f);
    else if (hasRight) result.position.x = parentSize.x - right - result.size.x;
    else result.position.x = left; // Default to left/0

    // Y
    if (hasCenterY) result.position.y = centerY - (result.size.y * 0.5f);
    else if (hasBottom) result.position.y = parentSize.y - bottom - result.size.y;
    else result.position.y = top; // Default to top/0

    return result;
}

void LayoutResolver::ResolveTree(Ref<SWidget> root, const glm::vec2& availableSize, float scale) {
    if (!root) return;

    // 1. Root Geometry (Fullscreen/Window bounds)
    Geometry rootGeo;
    rootGeo.render.absolutePosition = {0, 0};
    rootGeo.render.size = availableSize;
    rootGeo.render.scale = scale;
    rootGeo.render.isValid = true;
    rootGeo.lifecycle = WidgetLifecycle::LayoutValid;

    // 2. Recursive Arrange
    // This triggers computeDesiredSize internally as needed
    root->arrangeChildren(rootGeo);
}

} // namespace Engivix::UI




