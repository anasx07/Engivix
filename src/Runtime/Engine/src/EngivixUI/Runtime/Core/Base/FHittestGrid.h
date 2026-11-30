#pragma once

#include "Engivix/Core.h"

#include <vector>
#include <memory>
#include <functional>
#include <algorithm>
#include <cmath>
#include <glm/glm.hpp>
#include "Engivix/Core/Ref.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"

namespace Engivix::UI {

class SWidget;

/**
 * @brief Represents an ordered hierarchy path of widgets from leaf to root.
 * Directly reverse-engineered from Unreal Engine 5.8 Slate FWidgetPath.
 */
class FWidgetPath {
public:
    FWidgetPath() = default;
    explicit FWidgetPath(std::vector<Ref<SWidget>> inWidgets) : m_widgets(std::move(inWidgets)) {}

    bool IsEmpty() const { return m_widgets.empty(); }
    size_t Num() const { return m_widgets.size(); }
    const std::vector<Ref<SWidget>>& GetWidgets() const { return m_widgets; }

    Ref<SWidget> GetTopWidget() const {
        return m_widgets.empty() ? nullptr : m_widgets.front();
    }

    Ref<SWidget> GetRootWidget() const {
        return m_widgets.empty() ? nullptr : m_widgets.back();
    }

    bool Contains(const SWidget* widget) const {
        if (!widget) return false;
        return std::ranges::any_of(m_widgets, [widget](const Ref<SWidget>& w) {
            return w.get() == widget;
        });
    }

    /**
     * @brief Routes an input event bubbling from leaf to root window.
     * Stops and returns immediately once any widget handles the event (isHandled == true).
     */
    FReply RoutePointerEvent(const std::function<FReply(Ref<SWidget>)>& handler) const {
        for (const auto& widget : m_widgets) {
            if (widget) {
                FReply reply = handler(widget);
                if (reply.isHandled) {
                    return reply;
                }
            }
        }
        return FReply::Unhandled();
    }

    /**
     * @brief Routes an input event tunneling from root window down to leaf.
     */
    FReply RouteTunnelEvent(const std::function<FReply(Ref<SWidget>)>& handler) const {
        for (auto it = m_widgets.rbegin(); it != m_widgets.rend(); ++it) {
            if (*it) {
                FReply reply = handler(*it);
                if (reply.isHandled) {
                    return reply;
                }
            }
        }
        return FReply::Unhandled();
    }

private:
    std::vector<Ref<SWidget>> m_widgets;
};

/**
 * @brief High-performance 2D spatial acceleration grid for widget hit testing.
 * Directly reverse-engineered from Unreal Engine 5.8 Slate FHittestGrid (UnrealEditor-SlateCore.dll).
 * 
 * Replaces $O(N)$ recursive tree traversals with $O(1)$ cell coordinate hashing,
 * sorting candidates by composite layer and Z-order.
 */
class ENG_UI_CORE_API FHittestGrid {
public:
    struct FWidgetSortData {
        Ref<SWidget> widget;
        FRect bounds;
        int32_t primarySort = 0;   // Layer index / tree hierarchy depth
        int32_t secondarySort = 0; // Insertion sequence or explicit Z-order
        bool bSelfHitTestInvisible = false;
    };

    FHittestGrid();
    ~FHittestGrid() = default;

    /**
     * @brief Configures grid origin, bounds, and cell dimensions.
     */
    void SetHittestArea(const glm::vec2& origin, const glm::vec2& size, const glm::vec2& cellSize = glm::vec2(64.0f, 64.0f));

    /**
     * @brief Clears all widgets and cell buckets in the grid.
     */
    void Clear();

    /**
     * @brief Adds a widget into the spatial grid cells it overlaps.
     */
    void AddWidget(Ref<SWidget> widget, const FRect& bounds, int32_t primarySort = 0, int32_t secondarySort = 0, bool bSelfHitTestInvisible = false);

    /**
     * @brief Removes a widget from the grid.
     */
    void RemoveWidget(const SWidget* widget);

    /**
     * @brief Checks if a widget is currently registered in the grid.
     */
    bool ContainsWidget(const SWidget* widget) const;

    /**
     * @brief Finds the topmost widget under the given cursor position in screen space in O(1).
     */
    Ref<SWidget> FindChildUnderPosition(const glm::vec2& cursorPosition, bool bIncludeSelfHitTestInvisible = false) const;

    /**
     * @brief Builds the Slate event bubble path from the hit widget up to the root window.
     */
    FWidgetPath GetBubblePath(const glm::vec2& cursorPosition, bool bIncludeSelfHitTestInvisible = false) const;

    /**
     * @brief Computes 2D cell coordinate (column, row) for a given point.
     */
    glm::ivec2 GetCellCoordinate(const glm::vec2& point) const;

    /**
     * @brief Checks if cell coordinates are within the grid bounds.
     */
    bool IsValidCellCoord(int col, int row) const;

    /**
     * @brief Computes linear index for cell coordinates.
     */
    int32_t GetCellIndex(int col, int row) const;

    // Grid properties accessors
    const glm::vec2& GetGridOrigin() const { return m_gridOrigin; }
    const glm::vec2& GetGridSize() const { return m_gridSize; }
    const glm::vec2& GetCellSize() const { return m_cellSize; }
    int GetNumColumns() const { return m_numColumns; }
    int GetNumRows() const { return m_numRows; }
    size_t GetTotalWidgets() const { return m_widgetDatas.size(); }

private:
    glm::vec2 m_gridOrigin{0.0f, 0.0f};
    glm::vec2 m_gridSize{1920.0f, 1080.0f};
    glm::vec2 m_cellSize{64.0f, 64.0f};
    int m_numColumns = 30;
    int m_numRows = 17;

    std::vector<FWidgetSortData> m_widgetDatas;
    std::vector<std::vector<uint32_t>> m_cells;

    void ReallocateCells();
};

} // namespace Engivix::UI
