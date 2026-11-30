#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include <yoga/Yoga.h>
#include <memory>

namespace Engivix::UI {

class ENG_UI_CORE_API YogaSolver {
public:
    /**
     * @brief Recursively synchronizes the UI hierarchy with Yoga nodes and calculates the layout.
     * @param root The root widget to start layout from.
     * @param availableWidth Available width for the layout.
     * @param availableHeight Available height for the layout.
     */
    static void solve(Ref<SWidget> root, float availableWidth, float availableHeight);

#ifdef ENG_UI_DEBUG_LAYOUT
    /**
     * @brief Debug: Print Yoga node tree to stdout.
     * @param root The root widget to print from.
     * @param includeStyle Include style properties in output.
     * @param includeLayout Include layout results in output.
     * @param includeChildren Recursively print children.
     */
    static void debugPrintTree(SWidget* root, bool includeStyle = true, 
                               bool includeLayout = true, bool includeChildren = true);
    
    /**
     * @brief Debug: Enable/disable Yoga tree logging.
     * @param enabled Whether to print tree on each layout pass.
     */
    static void setDebugLoggingEnabled(bool enabled) { s_debugLoggingEnabled = enabled; }
    static bool isDebugLoggingEnabled() { return s_debugLoggingEnabled; }
#endif

private:
    /**
     * @brief Recursively builds/updates the Yoga node tree.
     */
    static void buildYogaTree(Ref<SWidget> widget);

    /**
     * @brief Recursively applies Yoga results back to SWidget geometry.
     */
    static void applyResults(Ref<SWidget> widget, float offsetX, float offsetY, float scale);

    /**
     * @brief Yoga measure function for leaf widgets (Text, Images, etc.)
     */
    static YGSize measureWidget(YGNodeConstRef node, float width, YGMeasureMode widthMode, float height, YGMeasureMode heightMode);

#ifdef ENG_UI_DEBUG_LAYOUT
    static bool s_debugLoggingEnabled;
#endif
};

} // namespace Engivix::UI
