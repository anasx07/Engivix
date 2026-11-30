#pragma once

#include "EngivixUI/Runtime/Core/Base/TPanelBase.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include <algorithm>
#include <vector>

namespace Engivix::UI {

// ============================================================================
// FGridTrack - CSS Grid-like track sizing (grid-template-columns/rows)
// ============================================================================
struct FGridTrack {
    enum class SizeMode { 
        Auto,       // Size to content
        Fixed,      // Fixed pixel size
        Fraction,   // fr units (proportional)
        MinMax      // minmax(min, max)
    };
    
    SizeMode mode = SizeMode::Fraction;
    float value = 1.0f;         // Pixels for Fixed, fr units for Fraction
    float minValue = 0.0f;      // For MinMax: minimum size
    float maxValue = 1e6f;      // For MinMax: maximum size (default = very large)
    
    // Factory functions for common patterns
    static FGridTrack Auto() { return {SizeMode::Auto, 0, 0, 1e6f}; }
    static FGridTrack Px(float px) { return {SizeMode::Fixed, px, px, px}; }
    static FGridTrack Fr(float fr) { return {SizeMode::Fraction, fr, 0, 1e6f}; }
    static FGridTrack MinMax(float min, float max) { return {SizeMode::MinMax, 0, min, max}; }
};

// ============================================================================
// GridSlot - Slot data for grid positioning (defined outside class for template inheritance)
// ============================================================================
struct GridSlot : public Slot, public TSlotFluentAPI<GridSlot> {
    USING_SLOT_FLUENT_API(GridSlot)

    int row = 0;              // Grid row (0-indexed)
    int col = 0;              // Grid column (0-indexed)
    int rowSpan = 1;          // Number of rows to span
    int colSpan = 1;          // Number of columns to span
    
    // Fluent setters
    GridSlot& setRow(int r) { row = r; return *this; }
    GridSlot& setCol(int c) { col = c; return *this; }
    GridSlot& setRowSpan(int s) { rowSpan = s; return *this; }
    GridSlot& setColSpan(int s) { colSpan = s; return *this; }
    
    // Alias common names
    GridSlot& r(int r) { row = r; return *this; }
    GridSlot& c(int c) { col = c; return *this; }
    GridSlot& span(int r, int c) { rowSpan = r; colSpan = c; return *this; }
};

// ============================================================================
// SGridPanel - CSS Grid-like layout panel
// ============================================================================
class SGridPanel : public TPanelBase<GridSlot> {
public:
    static constexpr int AutoSpan = 0;

    // Set grid template (number of rows and columns)
    SGridPanel& gridTemplate(int rows, int cols) {
        m_rows = std::max(1, rows);
        m_cols = std::max(1, cols);
        invalidateLayout();
        return *this;
    }
    
    // Set row heights (fr units like CSS)
    SGridPanel& rowTemplate(const std::vector<float>& fractions) {
        m_rowFractions = fractions;
        invalidateLayout();
        return *this;
    }
    
    // Set column widths (fr units like CSS)
    SGridPanel& colTemplate(const std::vector<float>& fractions) {
        m_colFractions = fractions;
        invalidateLayout();
        return *this;
    }
    
    // Set gap between cells
    SGridPanel& gap(float g) { m_rowGap = m_colGap = g; invalidateLayout(); return *this; }
    SGridPanel& rowGap(float g) { m_rowGap = g; invalidateLayout(); return *this; }
    SGridPanel& colGap(float g) { m_colGap = g; invalidateLayout(); return *this; }
    
    // Enhanced CSS Grid-like templates with FGridTrack
    SGridPanel& columnDefs(const std::vector<FGridTrack>& tracks) {
        m_colTracks = tracks;
        m_cols = static_cast<int>(tracks.size());
        invalidateLayout();
        return *this;
    }
    
    SGridPanel& rowDefs(const std::vector<FGridTrack>& tracks) {
        m_rowTracks = tracks;
        m_rows = static_cast<int>(tracks.size());
        invalidateLayout();
        return *this;
    }
    
    // Shorthand for common grid patterns
    SGridPanel& columns(int count, float frPerColumn = 1.0f) {
        m_colTracks.clear();
        for (int i = 0; i < count; ++i) {
            m_colTracks.push_back(FGridTrack::Fr(frPerColumn));
        }
        m_cols = count;
        invalidateLayout();
        return *this;
    }
    
    SGridPanel& rows(int count, float frPerRow = 1.0f) {
        m_rowTracks.clear();
        for (int i = 0; i < count; ++i) {
            m_rowTracks.push_back(FGridTrack::Fr(frPerRow));
        }
        m_rows = count;
        invalidateLayout();
        return *this;
    }
    
    static GridSlot gSlot(int row, int col) { return GridSlot().r(row).c(col); }

    using TPanelBase::addSlot;

    virtual GridSlot& addSlot() override {
        return TPanelBase::addSlot();
    }

    // Add widget to specific grid area
    GridSlot& addSlot(Ref<SWidget> widget, int row, int col, int rowSpan = 1, int colSpan = 1) {
        GridSlot& slot = addSlot();
        slot.widget = widget;
        slot.row = row;
        slot.col = col;
        slot.rowSpan = std::max(1, rowSpan);
        slot.colSpan = std::max(1, colSpan);
        
        if (widget) addChild(widget);
        return slot;
    }
    
    // Shorthand: place at row, col using stateless proxy
    struct GridSlotProxy {
        SGridPanel& panel;
        int row;
        int col;
        
        GridSlot& operator<<(Ref<SWidget> widget) {
            return panel.addSlot(widget, row, col);
        }
    };
    
    GridSlotProxy operator()(int row, int col) {
        return GridSlotProxy{*this, row, col};
    }

    // Modern Operator << for shorthand additions
    template<typename TArg>
    SGridPanel& operator<<(TArg&& arg) {
        if constexpr (std::is_convertible_v<TArg, Ref<SWidget>>) {
            addSlot(std::forward<TArg>(arg), m_autoRow, m_autoCol);
            m_autoCol++;
            if (m_cols > 0 && m_autoCol >= m_cols) {
                m_autoCol = 0;
                m_autoRow++;
            }
        } else if constexpr (std::is_same_v<std::decay_t<TArg>, GridSlot>) {
            GridSlot slotCopy = std::forward<TArg>(arg);
            TPanelBase::operator<<(std::move(slotCopy));
        }
        return *this;
    }
    
    virtual void clear() override {
        TPanelBase::clear();
        m_autoRow = 0;
        m_autoCol = 0;
    }

    virtual glm::vec2 computeContentSize() const override {
        auto [effRows, effCols] = getEffectiveGridDimensions();
        float w = calculateTrackSizes(m_colTracks, effCols, m_colGap, false, 0, 1.0f).totalSize;
        float h = calculateTrackSizes(m_rowTracks, effRows, m_rowGap, true, 0, 1.0f).totalSize;
        return {w, h};
    }
    
    virtual void syncYogaStyle() override {
        if (!m_yogaNode) return;

        float scale = 1.0f; 
        auto [effRows, effCols] = getEffectiveGridDimensions();

        TrackResult rowRes = calculateTrackSizes(m_rowTracks, effRows, m_rowGap, true, 0.0f, scale);
        TrackResult colRes = calculateTrackSizes(m_colTracks, effCols, m_colGap, false, 0.0f, scale);

        const auto& rowPos = rowRes.positions;
        const auto& colPos = colRes.positions;
        const auto& rowSizes = rowRes.sizes;
        const auto& colSizes = colRes.sizes;

        for (auto& slot : m_slots) {
            if (!slot.widget) continue;
            YGNodeRef childNode = slot.widget->getYogaNode();
            if (!childNode) continue;

            YGNodeStyleSetPositionType(childNode, YGPositionTypeAbsolute);

            int r = std::clamp(slot.row, 0, (int)rowPos.size() - 2);
            int c = std::clamp(slot.col, 0, (int)colPos.size() - 2);
            
            YGNodeStyleSetPosition(childNode, YGEdgeLeft, colPos[c] + slot.Padding.Left);
            YGNodeStyleSetPosition(childNode, YGEdgeTop, rowPos[r] + slot.Padding.Top);

            float w = 0;
            int effectiveColSpan = (slot.colSpan <= 0) ? ((int)colPos.size() - 1 - slot.col) : slot.colSpan;
            for (int i = 0; i < effectiveColSpan && (c + i) < colSizes.size(); ++i) {
                w += colSizes[c + i];
                if (i < effectiveColSpan - 1) w += m_colGap;
            }
            w -= slot.Padding.horizontal();

            float h = 0;
            int effectiveRowSpan = (slot.rowSpan <= 0) ? ((int)rowPos.size() - 1 - slot.row) : slot.rowSpan;
            for (int i = 0; i < effectiveRowSpan && (r + i) < rowSizes.size(); ++i) {
                h += rowSizes[r + i];
                if (i < effectiveRowSpan - 1) h += m_rowGap;
            }
            h -= slot.Padding.vertical();

            YGNodeStyleSetWidth(childNode, std::max(0.0f, w));
            YGNodeStyleSetHeight(childNode, std::max(0.0f, h));
        }

        // Apply Panel Padding to Yoga Node
        FMargin p = getPadding();
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeLeft, p.Left);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeTop, p.Top);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeRight, p.Right);
        YGNodeStyleSetPadding(m_yogaNode, YGEdgeBottom, p.Bottom);
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        m_geometry = allottedGeometry;
        updateSpatialIndex();
    }
    
private:
    struct TrackResult {
        std::vector<float> sizes;
        std::vector<float> positions;
        float totalSize;
    };

    TrackResult calculateTrackSizes(const std::vector<FGridTrack>& explicitTracks, int count, float gap, bool isRow, float availableSpace, float scale) const {
        TrackResult result;
        result.sizes.resize(count, 0.0f);
        result.positions.resize(count + 1, 0.0f);
        
        std::vector<FGridTrack> tracks = explicitTracks;
        while (tracks.size() < count) {
            tracks.push_back(FGridTrack::Fr(1.0f));
        }

        std::vector<float> trackContentSizes(count, 0.0f);

        for (const auto& slot : m_slots) {
            if (!slot.widget) continue;
            int trackIdx = isRow ? slot.row : slot.col;
            if (trackIdx >= 0 && trackIdx < count) {
                glm::vec2 sz = slot.widget->getDesiredSize();
                float dim = isRow ? (sz.y + slot.Padding.vertical()) : (sz.x + slot.Padding.horizontal());
                trackContentSizes[trackIdx] = std::max(trackContentSizes[trackIdx], dim * scale);
            }
        }
        
        float usedSpace = 0.0f;
        float totalFr = 0.0f;
        
        for (int i = 0; i < count; ++i) {
            const auto& t = tracks[i];
            float size = 0.0f;
            if (t.mode == FGridTrack::SizeMode::Fixed) {
                size = t.value * scale;
            } else if (t.mode == FGridTrack::SizeMode::Auto || t.mode == FGridTrack::SizeMode::MinMax) {
                float maxC = trackContentSizes[i];
                if (t.mode == FGridTrack::SizeMode::MinMax) {
                    size = std::max(t.minValue * scale, std::min(maxC, t.maxValue * scale));
                } else {
                    size = maxC; 
                }
            } else if (t.mode == FGridTrack::SizeMode::Fraction) {
                totalFr += t.value;
            }
            result.sizes[i] = size;
            usedSpace += size;
        }
        
        float totalGap = (count > 1) ? (count - 1) * gap : 0.0f;
        usedSpace += totalGap;
        
        float remaining = std::max(0.0f, availableSpace - usedSpace);
        if (totalFr > 0) {
            for (int i = 0; i < count; ++i) {
                if (tracks[i].mode == FGridTrack::SizeMode::Fraction) {
                    result.sizes[i] = (tracks[i].value / totalFr) * remaining;
                }
            }
        }
        
        FMargin padding = getPadding() * scale;
        float currentPos = isRow ? padding.Top : padding.Left;
        
        result.positions[0] = currentPos;
        for (int i = 0; i < count; ++i) {
            result.positions[i + 1] = result.positions[i] + result.sizes[i] + gap;
        }
        
        result.totalSize = result.positions.back() - result.positions.front();
        return result;
    }

    int m_rows = 1;
    int m_cols = 1;
    int m_autoRow = 0;
    int m_autoCol = 0;
    
    std::vector<float> m_rowFractions; // Deprecated
    std::vector<float> m_colFractions; // Deprecated
    std::vector<FGridTrack> m_rowTracks; 
    std::vector<FGridTrack> m_colTracks;
    float m_rowGap = 0.0f;
    float m_colGap = 0.0f;

    std::pair<int, int> getEffectiveGridDimensions() const {
        int r = m_rows;
        int c = m_cols;
        for (const auto& slot : m_slots) {
            r = std::max(r, slot.row + slot.rowSpan);
            c = std::max(c, slot.col + slot.colSpan);
        }
        return {r, c};
    }
};

} // namespace Engivix::UI
