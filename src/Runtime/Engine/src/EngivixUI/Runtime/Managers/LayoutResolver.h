#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "EngivixUI/Runtime/Core/Geometry/LayoutConstraints.h"
#include <glm/glm.hpp>
#include <memory>

namespace Engivix::UI {

class SWidget;

struct FResolvedLayout {
    glm::vec2 position;
    glm::vec2 size;
    bool isValid = false;
};

class ENG_UI_CORE_API LayoutResolver {
public:
    /**
     * Resolves layout constraints into a final position and size relative to parent.
     * @param constraints The constraints to apply.
     * @param parentSize The size of the parent container.
     * @param desiredSize The desired size of the child widget (used as fallback).
     * @return Resolved position and size.
     */
    static FResolvedLayout resolve(const FLayoutConstraints& constraints, const glm::vec2& parentSize, const glm::vec2& desiredSize);

    /**
     * @brief Resolves the layout for an entire widget tree.
     * Starts the recursive arrange pass from the root.
     * @param root The root widget of the tree.
     * @param availableSize The available space for the root.
     * @param scale The DPI scale factor.
     */
    static void ResolveTree(Ref<SWidget> root, const glm::vec2& availableSize, float scale);
};

} // namespace Engivix::UI


