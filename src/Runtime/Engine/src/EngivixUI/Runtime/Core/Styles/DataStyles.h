#pragma once

#include "EngivixUI/Runtime/Core/Styles/StyleBase.h"

namespace Engivix::UI {

// ============================================================================
// FVirtualListStyle - Virtualized list
// ============================================================================
// ============================================================================
// FVirtualListStyle - Virtualized list
// ============================================================================
struct FVirtualListStyle {
    glm::vec4 BackgroundColor = {0.12f, 0.12f, 0.14f, 1.0f};
    glm::vec4 BorderColor = {0.3f, 0.3f, 0.32f, 1.0f};
    glm::vec4 RowEvenColor = {0.14f, 0.14f, 0.16f, 1.0f};
    glm::vec4 RowOddColor = {0.12f, 0.12f, 0.14f, 1.0f};
    glm::vec4 RowHoveredColor = {0.22f, 0.22f, 0.25f, 1.0f};
    glm::vec4 RowSelectedColor = {0.25f, 0.5f, 0.85f, 1.0f};
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 ScrollbarColor = {0.3f, 0.3f, 0.35f, 0.8f};
    glm::vec4 ScrollbarThumbColor = {0.5f, 0.5f, 0.55f, 1.0f};
    
    float RowHeight = 28.0f;
    float ScrollbarWidth = 8.0f;
    float Padding = 4.0f;
    float CornerRadius = 4.0f;
    
    FVirtualListStyle& backgroundColor(const glm::vec4& c) { BackgroundColor = c; return *this; }
    FVirtualListStyle& borderColor(const glm::vec4& c) { BorderColor = c; return *this; }
    FVirtualListStyle& rowEvenColor(const glm::vec4& c) { RowEvenColor = c; return *this; }
    FVirtualListStyle& rowOddColor(const glm::vec4& c) { RowOddColor = c; return *this; }
    FVirtualListStyle& rowHoveredColor(const glm::vec4& c) { RowHoveredColor = c; return *this; }
    FVirtualListStyle& rowSelectedColor(const glm::vec4& c) { RowSelectedColor = c; return *this; }
    FVirtualListStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FVirtualListStyle& scrollbarColor(const glm::vec4& c) { ScrollbarColor = c; return *this; }
    FVirtualListStyle& scrollbarThumbColor(const glm::vec4& c) { ScrollbarThumbColor = c; return *this; }
    FVirtualListStyle& rowHeight(float h) { RowHeight = h; return *this; }
    FVirtualListStyle& scrollbarWidth(float w) { ScrollbarWidth = w; return *this; }
    FVirtualListStyle& padding(float p) { Padding = p; return *this; }
    FVirtualListStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
};

// ============================================================================
// FTreeViewStyle - Tree view control
// ============================================================================
struct FTreeViewStyle {
    glm::vec4 BackgroundColor = {0.12f, 0.12f, 0.14f, 1.0f};
    glm::vec4 BorderColor = {0.3f, 0.3f, 0.32f, 1.0f};
    glm::vec4 TextColor = {1.0f, 1.0f, 1.0f, 1.0f};
    glm::vec4 DisabledColor = {0.5f, 0.5f, 0.5f, 1.0f};
    glm::vec4 SelectedColor = {0.25f, 0.5f, 0.85f, 1.0f};
    glm::vec4 HoveredColor = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 ExpandIconColor = {0.6f, 0.6f, 0.6f, 1.0f};
    glm::vec4 GuideLineColor = {0.25f, 0.25f, 0.28f, 1.0f};
    
    float RowHeight = 24.0f;
    float IndentSize = 20.0f;
    float IconSize = 16.0f;
    float ExpandIconSize = 10.0f;
    float Padding = 6.0f;
    float CornerRadius = 4.0f;
    bool ShowGuideLines = true;
    bool ShowOutlinerColumns = false;
    
    FTreeViewStyle& backgroundColor(const glm::vec4& c) { BackgroundColor = c; return *this; }
    FTreeViewStyle& borderColor(const glm::vec4& c) { BorderColor = c; return *this; }
    FTreeViewStyle& textColor(const glm::vec4& c) { TextColor = c; return *this; }
    FTreeViewStyle& disabledColor(const glm::vec4& c) { DisabledColor = c; return *this; }
    FTreeViewStyle& selectedColor(const glm::vec4& c) { SelectedColor = c; return *this; }
    FTreeViewStyle& hoveredColor(const glm::vec4& c) { HoveredColor = c; return *this; }
    FTreeViewStyle& showOutlinerColumns(bool s) { ShowOutlinerColumns = s; return *this; }
    FTreeViewStyle& expandIconColor(const glm::vec4& c) { ExpandIconColor = c; return *this; }
    FTreeViewStyle& guideLineColor(const glm::vec4& c) { GuideLineColor = c; return *this; }
    FTreeViewStyle& rowHeight(float h) { RowHeight = h; return *this; }
    FTreeViewStyle& indentSize(float s) { IndentSize = s; return *this; }
    FTreeViewStyle& iconSize(float s) { IconSize = s; return *this; }
    FTreeViewStyle& expandIconSize(float s) { ExpandIconSize = s; return *this; }
    FTreeViewStyle& padding(float p) { Padding = p; return *this; }
    FTreeViewStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FTreeViewStyle& showGuideLines(bool s) { ShowGuideLines = s; return *this; }
};

// ============================================================================
// FLineGraphStyle - Line chart styling
// ============================================================================
struct FLineGraphStyle {
    glm::vec4 BackgroundColor = {0.12f, 0.12f, 0.15f, 1.0f};
    glm::vec4 GridColor = {0.25f, 0.25f, 0.28f, 0.5f};
    glm::vec4 LineColor = {0.4f, 0.7f, 0.9f, 1.0f};
    glm::vec4 FillColor = {0.4f, 0.7f, 0.9f, 0.2f};
    glm::vec4 PointColor = {0.5f, 0.8f, 1.0f, 1.0f};
    float LineThickness = 2.0f;
    float PointRadius = 4.0f;
    float CornerRadius = 4.0f;
    bool ShowGrid = true;
    bool ShowPoints = true;
    bool ShowFill = true;
    int GridLinesH = 4;
    int GridLinesV = 6;
    
    FLineGraphStyle& backgroundColor(const glm::vec4& c) { BackgroundColor = c; return *this; }
    FLineGraphStyle& gridColor(const glm::vec4& c) { GridColor = c; return *this; }
    FLineGraphStyle& lineColor(const glm::vec4& c) { LineColor = c; return *this; }
    FLineGraphStyle& fillColor(const glm::vec4& c) { FillColor = c; return *this; }
    FLineGraphStyle& pointColor(const glm::vec4& c) { PointColor = c; return *this; }
    FLineGraphStyle& lineThickness(float t) { LineThickness = t; return *this; }
    FLineGraphStyle& pointRadius(float r) { PointRadius = r; return *this; }
    FLineGraphStyle& cornerRadius(float r) { CornerRadius = r; return *this; }
    FLineGraphStyle& showGrid(bool s) { ShowGrid = s; return *this; }
    FLineGraphStyle& showPoints(bool s) { ShowPoints = s; return *this; }
    FLineGraphStyle& showFill(bool s) { ShowFill = s; return *this; }
    FLineGraphStyle& gridLinesH(int n) { GridLinesH = n; return *this; }
    FLineGraphStyle& gridLinesV(int n) { GridLinesV = n; return *this; }
};


// ============================================================================
// FCalendarStyle
// ============================================================================
struct FCalendarStyle {
    float CellWidth = 30.0f;
    float CellHeight = 30.0f;
    float NavButtonSize = 24.0f;
    float TitleBoxWidth = 120.0f;
    float Spacing = 10.0f;
    
    FCalendarStyle& cellWidth(float w) { CellWidth = w; return *this; }
    FCalendarStyle& cellHeight(float h) { CellHeight = h; return *this; }
    FCalendarStyle& navButtonSize(float s) { NavButtonSize = s; return *this; }
};

// ============================================================================
// FDataTableStyle
// ============================================================================
struct FDataTableStyle {
    float HeaderHeight = 26.0f;
    float RowHeight = 24.0f;
    float DefaultTableHeight = 300.0f;
    float ToolbarWrapperWidth = 200.0f;
    float Spacing = 5.0f;
    
    FDataTableStyle& headerHeight(float h) { HeaderHeight = h; return *this; }
    FDataTableStyle& rowHeight(float h) { RowHeight = h; return *this; }
    FDataTableStyle& defaultTableHeight(float h) { DefaultTableHeight = h; return *this; }
};

// ============================================================================
// FKanbanBoardStyle
// ============================================================================
struct FKanbanBoardStyle {
    // Layout
    float ColumnWidth = 280.0f;
    float PreviewWidth = 250.0f;
    float CardSpacing = 10.0f;
    float ColorStripHeight = 4.0f;
    float ColumnSpacing = 15.0f;
    FMargin CardPadding = FMargin(10);
    
    // Card Colors
    glm::vec4 CardBackground = {0.25f, 0.25f, 0.28f, 1.0f};
    glm::vec4 CardHovered = {0.3f, 0.3f, 0.35f, 1.0f};
    glm::vec4 CardPreviewBackground = {0.25f, 0.25f, 0.28f, 0.8f};
    glm::vec4 DescriptionText = {0.7f, 0.7f, 0.7f, 1.0f};
    
    // Column Colors
    glm::vec4 ColumnBackground = {0.15f, 0.15f, 0.17f, 1.0f};
    glm::vec4 ColumnDragOver = {0.2f, 0.2f, 0.22f, 1.0f};
    glm::vec4 DragHighlightBorder = {0.4f, 0.6f, 0.9f, 1.0f};
    
    // Layout Fluent
    FKanbanBoardStyle& columnWidth(float w) { ColumnWidth = w; return *this; }
    FKanbanBoardStyle& previewWidth(float w) { PreviewWidth = w; return *this; }
    FKanbanBoardStyle& cardSpacing(float s) { CardSpacing = s; return *this; }
    
    // Color Fluent
    FKanbanBoardStyle& cardBackground(const glm::vec4& c) { CardBackground = c; return *this; }
    FKanbanBoardStyle& cardHovered(const glm::vec4& c) { CardHovered = c; return *this; }
    FKanbanBoardStyle& columnBackground(const glm::vec4& c) { ColumnBackground = c; return *this; }
    FKanbanBoardStyle& columnDragOver(const glm::vec4& c) { ColumnDragOver = c; return *this; }
    FKanbanBoardStyle& dragHighlightBorder(const glm::vec4& c) { DragHighlightBorder = c; return *this; }
    FKanbanBoardStyle& descriptionText(const glm::vec4& c) { DescriptionText = c; return *this; }
};

} // namespace Engivix::UI

