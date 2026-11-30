#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include <vector>
#include <memory>
#include <set>
#include <unordered_set>
#include <mutex>
#include <glm/glm.hpp>

namespace Engivix::UI {

using ::Engivix::Ref;
using ::Engivix::WeakRef;

class SWidget;

/**
 * @brief Manages iterative layout passes to avoid deep recursion and redundant calculations.
 */
class ENG_UI_CORE_API LayoutManager {
public:
    static LayoutManager& get();

    /**
     * @brief Mark a widget as needing layout.
     * @param widget The widget to invalidate.
     */
    void invalidateLayout(Ref<SWidget> widget);

    /**
     * @brief Executes the layout pass for all dirty widgets.
     * Usually called once per frame before painting.
     */
    void processLayout();

private:
    LayoutManager() = default;

    // Strict weak ordering on WeakRef control block address for stable set membership
    struct SWidgetWeakLess {
        bool operator()(const WeakRef<SWidget>& lhs, const WeakRef<SWidget>& rhs) const {
            return lhs.GetBlock() < rhs.GetBlock();
        }
    };

    // Set of widgets that need layout re-resolution. 
    // Using WeakRef with SWidgetWeakLess ensures stable, well-defined ordering
    // based on the control block, preventing hash mutation / bucket corruption upon widget expiry.
    std::set<WeakRef<SWidget>, SWidgetWeakLess> m_dirtySet;
    std::mutex m_dirtyMutex;
    std::mutex m_LayoutMutex;
    
    // Current layout version (incremented every pass)
    uint64_t m_currentVersion = 1;
};

} // namespace Engivix::UI
