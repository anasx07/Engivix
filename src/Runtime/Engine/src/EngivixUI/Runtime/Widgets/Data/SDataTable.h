#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "Core/Interfaces/IFontRenderer.h"
#include <string>
#include <vector>
#include <map>
#include <algorithm>
#include <functional>
#include "EngivixUI/Runtime/Text/TextUtils.h"

namespace Engivix::UI {

// ============================================================================
// FTableColumn - Column definition
// ============================================================================
struct FTableColumn {
    std::string Id;
    std::string Title;
    float Width; // If 0, fill? We'll assume fixed width for simplicity or weight
    bool Sortable = true;
};

// ============================================================================
// FTableRow - Row data
// ============================================================================
using FTableRow = std::map<std::string, std::string>; // ColumnId -> Value

// ============================================================================
// SDataTable - Simple Data Table
// ============================================================================
class ENG_UI_CORE_API SDataTable : public SCompoundWidget {
public:
    using FOnSelectionChanged = std::function<void(const std::string& rowId)>; // Uses ID column or index? 

    void construct();
    
    // Setup
    SDataTable& addColumn(const std::string& id, const std::string& title, float width = 100.0f);
    
    // Data
    SDataTable& addRow(const FTableRow& row);
    SDataTable& setRows(const std::vector<FTableRow>& rows);
    SDataTable& rows(const std::vector<FTableRow>& r) { return setRows(r); }
    
    // Config
    SDataTable& font(std::shared_ptr<IFontRenderer> fr);
    SDataTable& enableSearch(bool enable);
    
    // Styling
    SDataTable& style(const FDataTableStyle& s);
    
    SDataTable& onSelectionChanged(std::function<void(const FTableRow&)> cb);
    SDataTable& onChanged(std::function<void(const FTableRow&)> cb) { return onSelectionChanged(cb); }

    // --- Lifecycle ---
    virtual glm::vec2 computeContentSize() const override;
    
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;

private:
    void rebuild();
    
    Ref<SWidget> createHeaderCell(const FTableColumn& col);
    
    Ref<SWidget> createCell(const std::string& text, float width, bool selected);
    
    void applyFilter();
    
    void applySort();

    // ============================================================================
    // SVirtualTableBody - Handles lightweight rendering of visible rows only
    // ============================================================================
    class SVirtualTableBody; // Forward declare nested class

    std::vector<FTableColumn> m_columns;
    std::vector<FTableRow> m_allRows;
    std::vector<FTableRow> m_visibleRows;
    
    std::string m_sortColId;
    bool m_sortAsc = true;
    
    std::string m_filterText;
    bool m_enableSearch = true;
    
    int m_selectedIndex = -1;
    float m_rowHeight = 30.0f;
    float m_viewOffset = 0.0f; // Tracked from scrollbox
    
    FDataTableStyle m_style;
    std::shared_ptr<IFontRenderer> m_fontRenderer = nullptr;
    std::function<void(const FTableRow&)> m_onSelectionChanged;
    
    // Ref<SVerticalBox> m_bodyContainer; // REMOVED
    bool m_constructed = false;
    
    friend class SVirtualTableBody;
};

} // namespace Engivix::UI





