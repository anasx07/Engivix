#pragma once

#include <vector>
#include <memory>
#include <functional>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Base/FHittestGrid.h"

namespace Engivix::UI {

class SWidget;

/**
 * @brief High-performance spatial index for UI widgets.
 * Backed by FHittestGrid spatial acceleration grid (UE 5.8 Slate architecture).
 */
class FSpatialIndex {
public:
    struct Entry {
        WeakRef<SWidget> widget;
        FRect bounds;
    };

    FSpatialIndex() {
        m_grid.SetHittestArea(glm::vec2(0.0f), glm::vec2(4096.0f, 4096.0f), glm::vec2(64.0f, 64.0f));
    }

    void clear() {
        m_entries.clear();
        m_grid.Clear();
    }

    void insert(Ref<SWidget> widget, const FRect& bounds, int32_t zOrder = 0) {
        if (!widget) return;
        m_entries.push_back({ widget, bounds });
        m_grid.AddWidget(widget, bounds, 0, zOrder);
    }

    /**
     * @brief Queries widgets at a specific point.
     * @param point The absolute point to test.
     * @param callback Function called for each potential hit. Return false to stop search.
     */
    void queryPoint(const glm::vec2& point, std::function<bool(Ref<SWidget>)> callback) const {
        Ref<SWidget> hit = m_grid.FindChildUnderPosition(point);
        if (hit) {
            callback(hit);
            return;
        }

        // Fallback linear check if outside grid area
        for (auto it = m_entries.rbegin(); it != m_entries.rend(); ++it) {
            if (it->bounds.contains(point)) {
                if (auto sp = it->widget.lock()) {
                    if (!callback(sp)) return;
                }
            }
        }
    }

    const FHittestGrid& getGrid() const { return m_grid; }
    FHittestGrid& getGrid() { return m_grid; }

private:
    std::vector<Entry> m_entries;
    FHittestGrid m_grid;
};

} // namespace Engivix::UI
