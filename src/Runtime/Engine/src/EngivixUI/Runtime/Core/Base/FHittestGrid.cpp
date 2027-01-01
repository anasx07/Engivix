#include "EngivixUI/Runtime/Core/Base/FHittestGrid.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include <cmath>

namespace Engivix::UI {

FHittestGrid::FHittestGrid() {
    ReallocateCells();
}

void FHittestGrid::SetHittestArea(const glm::vec2& origin, const glm::vec2& size, const glm::vec2& cellSize) {
    if (!std::isfinite(origin.x) || !std::isfinite(origin.y) ||
        !std::isfinite(size.x) || !std::isfinite(size.y) ||
        !std::isfinite(cellSize.x) || !std::isfinite(cellSize.y)) {
        return;
    }
    m_gridOrigin = origin;
    m_gridSize = glm::max(size, glm::vec2(1.0f, 1.0f));
    m_cellSize = glm::max(cellSize, glm::vec2(1.0f, 1.0f));

    // Preserve existing widgets when resizing grid
    auto oldWidgets = std::move(m_widgetDatas);
    Clear();
    ReallocateCells();

    for (const auto& entry : oldWidgets) {
        if (entry.widget) {
            AddWidget(entry.widget, entry.bounds, entry.primarySort, entry.secondarySort, entry.bSelfHitTestInvisible);
        }
    }
}

void FHittestGrid::Clear() {
    m_widgetDatas.clear();
    for (auto& cell : m_cells) {
        cell.clear();
    }
}

void FHittestGrid::ReallocateCells() {
    constexpr int kMaxGridDim = 1024;
    m_numColumns = std::clamp(static_cast<int>(std::ceil(m_gridSize.x / m_cellSize.x)), 1, kMaxGridDim);
    m_numRows = std::clamp(static_cast<int>(std::ceil(m_gridSize.y / m_cellSize.y)), 1, kMaxGridDim);
    m_cells.assign(static_cast<size_t>(m_numColumns) * static_cast<size_t>(m_numRows), {});
}

glm::ivec2 FHittestGrid::GetCellCoordinate(const glm::vec2& point) const {
    if (!std::isfinite(point.x) || !std::isfinite(point.y)) {
        return { -1, -1 };
    }
    int col = static_cast<int>(std::floor((point.x - m_gridOrigin.x) / m_cellSize.x));
    int row = static_cast<int>(std::floor((point.y - m_gridOrigin.y) / m_cellSize.y));
    return { col, row };
}

bool FHittestGrid::IsValidCellCoord(int col, int row) const {
    return col >= 0 && col < m_numColumns && row >= 0 && row < m_numRows;
}

int32_t FHittestGrid::GetCellIndex(int col, int row) const {
    return row * m_numColumns + col;
}

void FHittestGrid::AddWidget(Ref<SWidget> widget, const FRect& bounds, int32_t primarySort, int32_t secondarySort, bool bSelfHitTestInvisible) {
    if (!widget || bounds.isEmpty()) {
        return;
    }

    uint32_t widgetIdx = static_cast<uint32_t>(m_widgetDatas.size());
    m_widgetDatas.push_back({ widget, bounds, primarySort, secondarySort, bSelfHitTestInvisible });

    glm::ivec2 minCoord = GetCellCoordinate(bounds.topLeft());
    // Use epsilon to prevent bleeding into adjacent right/bottom cell when on exact boundary
    glm::ivec2 maxCoord = GetCellCoordinate(glm::vec2(bounds.right() - 0.001f, bounds.bottom() - 0.001f));

    int minCol = std::clamp(minCoord.x, 0, m_numColumns - 1);
    int maxCol = std::clamp(maxCoord.x, 0, m_numColumns - 1);
    int minRow = std::clamp(minCoord.y, 0, m_numRows - 1);
    int maxRow = std::clamp(maxCoord.y, 0, m_numRows - 1);

    if (minCol > maxCol || minRow > maxRow) {
        return;
    }

    for (int r = minRow; r <= maxRow; ++r) {
        for (int c = minCol; c <= maxCol; ++c) {
            m_cells[GetCellIndex(c, r)].push_back(widgetIdx);
        }
    }
}

void FHittestGrid::RemoveWidget(const SWidget* widget) {
    if (!widget) return;

    auto it = std::find_if(m_widgetDatas.begin(), m_widgetDatas.end(), [widget](const FWidgetSortData& d) {
        return d.widget.get() == widget;
    });

    if (it != m_widgetDatas.end()) {
        auto oldWidgets = std::move(m_widgetDatas);
        Clear();
        for (const auto& entry : oldWidgets) {
            if (entry.widget.get() != widget) {
                AddWidget(entry.widget, entry.bounds, entry.primarySort, entry.secondarySort, entry.bSelfHitTestInvisible);
            }
        }
    }
}

bool FHittestGrid::ContainsWidget(const SWidget* widget) const {
    if (!widget) return false;
    return std::ranges::any_of(m_widgetDatas, [widget](const FWidgetSortData& d) {
        return d.widget.get() == widget;
    });
}

Ref<SWidget> FHittestGrid::FindChildUnderPosition(const glm::vec2& cursorPosition, bool bIncludeSelfHitTestInvisible) const {
    if (!std::isfinite(cursorPosition.x) || !std::isfinite(cursorPosition.y)) {
        return nullptr;
    }
    glm::ivec2 coord = GetCellCoordinate(cursorPosition);
    if (!IsValidCellCoord(coord.x, coord.y)) {
        return nullptr;
    }

    const auto& cell = m_cells[GetCellIndex(coord.x, coord.y)];
    if (cell.empty()) {
        return nullptr;
    }

    Ref<SWidget> bestWidget = nullptr;
    int32_t bestPrimary = std::numeric_limits<int32_t>::min();
    int32_t bestSecondary = std::numeric_limits<int32_t>::min();

    for (uint32_t idx : cell) {
        if (idx >= m_widgetDatas.size()) continue;

        const auto& data = m_widgetDatas[idx];
        if (!bIncludeSelfHitTestInvisible && data.bSelfHitTestInvisible) {
            continue;
        }

        if (data.bounds.contains(cursorPosition)) {
            // Priority ordering: Higher primarySort wins; if tied, higher secondarySort wins
            if (data.primarySort > bestPrimary || 
               (data.primarySort == bestPrimary && data.secondarySort > bestSecondary)) {
                bestPrimary = data.primarySort;
                bestSecondary = data.secondarySort;
                bestWidget = data.widget;
            }
        }
    }

    return bestWidget;
}

FWidgetPath FHittestGrid::GetBubblePath(const glm::vec2& cursorPosition, bool bIncludeSelfHitTestInvisible) const {
    Ref<SWidget> hitWidget = FindChildUnderPosition(cursorPosition, bIncludeSelfHitTestInvisible);
    if (!hitWidget) {
        return FWidgetPath{};
    }

    std::vector<Ref<SWidget>> path;
    Ref<SWidget> current = hitWidget;
    while (current) {
        path.push_back(current);
        current = current->getParent();
    }

    return FWidgetPath(std::move(path));
}

} // namespace Engivix::UI
