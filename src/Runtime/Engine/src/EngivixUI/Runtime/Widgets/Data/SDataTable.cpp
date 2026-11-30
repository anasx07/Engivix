#include "SDataTable.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"

namespace Engivix::UI {

// ============================================================================
// SVirtualTableBody - Internal Helper
// ============================================================================
class SDataTable::SVirtualTableBody : public SLeafWidget {
    public:
        SVirtualTableBody(SDataTable* owner) : m_owner(owner) {}
        
        virtual glm::vec2 computeDesiredSize() const override {
            // Virtual height
            return {10.0f, m_owner->m_visibleRows.size() * m_owner->m_rowHeight};
        }
        
        virtual void onPaint(const PaintContext& context) const override {
            // Virtualization Logic
            if (m_owner->m_visibleRows.empty()) return;
            
            const auto& theme = UIApplication::currentTheme();
            const auto& geo = m_AllottedGeometry;
            
            float rowH = m_owner->m_rowHeight;
            // float scrollY = -geo.absolutePosition.y + context.parentGeometry.absolutePosition.y; 
            
            // Simple: ask owner for offset since we bound it.
            float offset = m_owner->m_viewOffset;
            
            float screenH = geo.size().y; // Use allotted geometry height for visibility calculation
            
            int firstIdx = (int)(offset / rowH);
            if (firstIdx < 0) firstIdx = 0;
            
            // Calculate visible row count dynamically based on viewport height
            // Use parent geometry height + buffer for smooth scrolling
            int visibleRowCount = static_cast<int>(std::ceil(screenH / rowH)) + 2; // +2 for partial rows at top/bottom
            int count = std::max(10, visibleRowCount); // Minimum 10 rows
            
            int lastIdx = std::min((int)m_owner->m_visibleRows.size(), firstIdx + count);
            
            float startX = geo.absolutePosition().x;
            // float startY = geo.absolutePosition.y + (firstIdx * rowH);
            
            // Draw rows
            for (int i = firstIdx; i < lastIdx; ++i) {
                const auto& rowData = m_owner->m_visibleRows[i];
                float y = geo.absolutePosition().y + (i * rowH);
                
                // Draw Row Background
                bool isSelected = (m_owner->m_selectedIndex == i);
                bool isHovered = (i == m_hoveredRowIndex);
                
                glm::vec4 bgCol = theme.getPalette().Surface;
                if (i % 2 == 1) bgCol = theme.getPalette().Background; // Zebra
                if (isHovered) bgCol = theme.getPalette().SurfaceVariant;
                if (isSelected) bgCol = theme.getPalette().Primary;
                
                context.renderer.drawRect({startX, y, startX + geo.size().x, y + rowH}, bgCol);
                
                // Draw Cells
                float currentX = startX;
                for (const auto& col : m_owner->m_columns) {
                    float w = col.Width;
                    
                    // Draw Text
                    std::string val = "";
                    if (rowData.count(col.Id)) val = rowData.at(col.Id);
                    
                    std::shared_ptr<IFontRenderer> fr_raw = m_owner->m_fontRenderer ? m_owner->m_fontRenderer : FontManager::get().getFont();
                    if (fr_raw) {
                        float tx = currentX + 5;
                        float ascent = TextUtils::getAscent(fr_raw);
                        float ty = y + 4 + ascent;
                        
                        // Use TextUtils to draw text with clipping logic
                        // Since TextUtils::drawText doesn't support width clipping directly,
                        // we manually Loop or use CD access via interface
                        for(char c : val) {
                            if(auto cd = fr_raw->getCharData(c)) {
                                if (tx + cd->xAdvance > currentX + w) break; // Clip text within cell
                                glm::vec4 chr = {tx+cd->x0, ty+cd->y0, cd->x1 - cd->x0, cd->y1 - cd->y0};
                                glm::vec4 uv = {cd->u0, cd->v0, cd->u1 - cd->u0, cd->v1 - cd->v0};
                                context.renderer.drawTexturedRect(chr, uv, (TextureHandle)fr_raw->getAtlasTexture(), theme.getPalette().OnSurface, fr_raw->isSDF());
                                tx += cd->xAdvance;
                            }
                        }
                    }
                    
                    currentX += w + 1; // separator
                }
                
                // Draw horizontal separator
                context.renderer.drawRect({startX, y + rowH - 1, startX + geo.size().x, y + rowH}, theme.getPalette().Outline);
            }
        }
        
        virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
            const auto& geo = m_AllottedGeometry;
            float localY = mouseEvent.position.y - geo.absolutePosition().y;
            int idx = (int)(localY / m_owner->m_rowHeight);
            if (idx >= 0 && idx < static_cast<int>(m_owner->m_visibleRows.size())) {
                m_hoveredRowIndex = idx;
            } else {
                m_hoveredRowIndex = -1;
            }
        }
        
        virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
            if (mouseEvent.button == EKeys::LeftMouseButton && m_hoveredRowIndex != -1) {
                m_owner->m_selectedIndex = m_hoveredRowIndex;
                if (m_owner->m_onSelectionChanged) {
                     m_owner->m_onSelectionChanged(m_owner->m_visibleRows[m_hoveredRowIndex]);
                }
                // Widget already repaints after input handling
                // We're inside Input, framework will redraw.
                return FReply::Handled();
            }
            return FReply::Unhandled();
        }

    private:
        SDataTable* m_owner;
        mutable int m_hoveredRowIndex = -1;
    };

// ============================================================================
// SDataTable
// ============================================================================

void SDataTable::construct() {
    if (m_constructed) return;
    m_constructed = true;
    rebuild();
}

SDataTable& SDataTable::addColumn(const std::string& id, const std::string& title, float width) {
    m_columns.push_back({id, title, width});
    return *this;
}

SDataTable& SDataTable::addRow(const FTableRow& row) {
    m_allRows.push_back(row);
    applyFilter(); // Update visible rows
    return *this;
}

SDataTable& SDataTable::setRows(const std::vector<FTableRow>& rows) {
    m_allRows = rows;
    applyFilter();
    return *this;
}

SDataTable& SDataTable::font(std::shared_ptr<IFontRenderer> fr) { m_fontRenderer = std::move(fr); return *this; }
SDataTable& SDataTable::enableSearch(bool enable) { m_enableSearch = enable; return *this; }

SDataTable& SDataTable::style(const FDataTableStyle& s) { 
    m_style = s; 
    m_rowHeight = s.RowHeight; // Sync row height
    rebuild(); 
    return *this; 
}

SDataTable& SDataTable::onSelectionChanged(std::function<void(const FTableRow&)> cb) {
    m_onSelectionChanged = cb;
    return *this;
}

glm::vec2 SDataTable::computeContentSize() const {
    const_cast<SDataTable*>(this)->construct();
    return SCompoundWidget::computeContentSize();
}

void SDataTable::onArrangeChildren(const Geometry& allottedGeometry) {
    const_cast<SDataTable*>(this)->construct();
    SCompoundWidget::onArrangeChildren(allottedGeometry);
}

void SDataTable::rebuild() {
    auto mainCol = Engivix::UI::VStack().spacing(m_style.Spacing);
    
    // 1. Toolbar (Search)
    if (m_enableSearch) {
        auto toolbar = Engivix::UI::HStack();
        
        auto searchBox = SNew(SEditableText)
            .placeholder("Search...");
        if (m_fontRenderer) searchBox->font(m_fontRenderer);
        searchBox->onChanged([this](const std::string& text) {
            m_filterText = text;
            applyFilter();
             invalidateLayout();
        });
        
        auto boxWrapper = Engivix::UI::Box()
            .w(m_style.ToolbarWrapperWidth)
            .content(searchBox);
        
        *toolbar << boxWrapper;
        *mainCol << toolbar;
    }
    
    // 2. Header
    auto headerRow = Engivix::UI::HStack().spacing(1.0f); // vertical lines simulation
    
    for (const auto& col : m_columns) {
        auto headerCell = createHeaderCell(col);
        *headerRow << headerCell;
    }
    *mainCol << headerRow;
    
    // 3. Body
    auto scrollBox = Engivix::UI::ScrollBox().widget;
    auto virtualBody = CreateRef<SVirtualTableBody>(this);
    
    scrollBox->setContent(virtualBody);
    
    // Listen to scroll
    scrollBox->onUserScrolled([this](float offset){
        m_viewOffset = offset;
    });
    
    // Fixed height for table view? or explicit
    auto tableBox = Engivix::UI::Box()
        .h(m_style.DefaultTableHeight) 
        .content(scrollBox);
    
    *mainCol << tableBox;
    
    setContent(mainCol);
}

Ref<SWidget> SDataTable::createHeaderCell(const FTableColumn& col) {
    auto box = Engivix::UI::Box()
        .w(col.Width)
        .h(m_style.HeaderHeight);
    
    auto border = Engivix::UI::Border()
        .color(0.2f, 0.2f, 0.22f, 1.0f);
    
    // Wrapper for click (Sorting)
    auto wrapper = Engivix::UI::Button().widget;
    
    auto label = Engivix::UI::Label("").widget;
    std::string title = col.Title;
    if (m_sortColId == col.Id) {
            title += (m_sortAsc ? " ^" : " v");
    }
    label->text(title);
    label->color(0.8f, 0.8f, 0.8f, 1.0f);
    if (m_fontRenderer) label->font(m_fontRenderer);
    
    border->setContent(label);
    wrapper->setContent(border);
    wrapper->onClicked([this, col](){
        if (!col.Sortable) return;
        if (m_sortColId == col.Id) m_sortAsc = !m_sortAsc;
        else { m_sortColId = col.Id; m_sortAsc = true; }
        applySort();
        rebuild();
    });
    
    box->setContent(wrapper);
    return box;
}

Ref<SWidget> SDataTable::createCell(const std::string& text, float width, bool selected) {
    auto box = Engivix::UI::Box()
        .w(width)
        .h(m_style.RowHeight);
    
    auto border = Engivix::UI::Border()
        .color(selected ? glm::vec4(0.3f, 0.5f, 0.8f, 1.0f) : glm::vec4(0.15f, 0.15f, 0.17f, 1.0f));
    
    auto label = Engivix::UI::Label(text).widget;
    if (selected) label->color(1,1,1,1);
    else label->color(0.7f, 0.7f, 0.7f, 1.0f);
    if (m_fontRenderer) label->font(m_fontRenderer);
    
    border->setContent(label);
    box->setContent(border);
    return box;
}

void SDataTable::applyFilter() {
    m_visibleRows.clear();
    if (m_filterText.empty()) {
        m_visibleRows = m_allRows;
    } else {
        std::string nText = m_filterText; // normalize? simple substr search
        for (const auto& row : m_allRows) {
            bool match = false;
            for (const auto& kv : row) {
                if (kv.second.find(nText) != std::string::npos) {
                    match = true;
                    break;
                }
            }
            if (match) m_visibleRows.push_back(row);
        }
    }
    applySort();
}

void SDataTable::applySort() {
    if (m_sortColId.empty()) return;
    
    std::sort(m_visibleRows.begin(), m_visibleRows.end(), [this](const FTableRow& a, const FTableRow& b) {
        std::string va = a.count(m_sortColId) ? a.at(m_sortColId) : "";
        std::string vb = b.count(m_sortColId) ? b.at(m_sortColId) : "";
        
        // Try numeric sort
        try {
            float fa = std::stof(va);
            float fb = std::stof(vb);
            return m_sortAsc ? fa < fb : fa > fb;
        } catch (const std::invalid_argument&) {
            // String sort
            return m_sortAsc ? va < vb : va > vb;
        } catch (const std::out_of_range&) {
            // String sort
            return m_sortAsc ? va < vb : va > vb;
        }
    });
}

} // namespace Engivix::UI




