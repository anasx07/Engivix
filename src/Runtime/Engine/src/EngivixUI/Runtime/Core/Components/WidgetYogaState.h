#pragma once

#include <yoga/Yoga.h>
#include <optional>
#include <memory>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"

namespace Engivix::UI {

/**
 * @brief Encapsulates Yoga layout state and properties for a widget.
 */
struct WidgetYogaState {
    YGNodeRef node = nullptr;
    bool isArrangingFromYoga = false;

    // Explicit flex properties (take priority over hints)
    std::optional<float> explicitFlexGrow;
    std::optional<float> explicitFlexShrink;
    std::optional<float> explicitFlexBasis;

    // Yoga Position Properties (v4.1)
    YGPositionType positionType = YGPositionTypeRelative;
    std::optional<float> positionLeft;
    std::optional<float> positionTop;
    std::optional<float> positionRight;
    std::optional<float> positionBottom;

    // Yoga Border Properties (v4.1) - affects layout, not visual
    float layoutBorderLeft = 0.0f;
    float layoutBorderTop = 0.0f;
    float layoutBorderRight = 0.0f;
    float layoutBorderBottom = 0.0f;

    // Yoga Gap Properties (v4.1) - for flex containers
    float gap = YGUndefined;
    float rowGap = YGUndefined;
    float columnGap = YGUndefined;

    // Container Layout Properties
    std::optional<YGFlexDirection> flexDirection;
    std::optional<YGWrap> flexWrap;
    std::optional<YGJustify> justifyContent;
    std::optional<YGAlign> alignItems;
    std::optional<YGAlign> alignContent;

    // Yoga Direction (v4.1) - RTL support
    YGDirection direction = YGDirectionInherit;

    // Incremental Tree Sync: Generation counter for detecting hierarchy changes
    uint64_t hierarchyGeneration = 0;
    uint64_t lastYogaSyncGeneration = 0;

    // Measure Function Cache
    struct MeasureCache {
        float lastWidth = 0;
        YGMeasureMode lastWidthMode = YGMeasureModeUndefined;
        float lastHeight = 0;
        YGMeasureMode lastHeightMode = YGMeasureModeUndefined;
        YGSize cachedSize = {0, 0};
        uint64_t contentGeneration = 0;
        bool valid = false;

        bool matches(float w, YGMeasureMode wMode, float h, YGMeasureMode hMode, uint64_t gen) const {
            return valid &&
                   contentGeneration == gen &&
                   lastWidth == w && lastWidthMode == wMode &&
                   lastHeight == h && lastHeightMode == hMode;
        }

        void update(float w, YGMeasureMode wMode, float h, YGMeasureMode hMode, uint64_t gen, YGSize size) {
            lastWidth = w;
            lastWidthMode = wMode;
            lastHeight = h;
            lastHeightMode = hMode;
            contentGeneration = gen;
            cachedSize = size;
            valid = true;
        }

        void invalidate() { valid = false; }
    };
    mutable MeasureCache measureCache;

    WidgetYogaState() {
        node = YGNodeNew();
        if (!node) {
            throw std::bad_alloc();
        }
    }

    ~WidgetYogaState() {
        if (node) {
            if (YGNodeRef parent = YGNodeGetParent(node)) {
                YGNodeRemoveChild(parent, node);
            }
            YGNodeFree(node);
            node = nullptr;
        }
    }

    void bumpGeneration() { ++hierarchyGeneration; }
    bool needsSync() const { return hierarchyGeneration != lastYogaSyncGeneration; }
};

} // namespace Engivix::UI
