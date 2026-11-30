#pragma once

#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Interfaces/IPropertyObject.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "Input/CursorManager.h" // For resize cursor

namespace Engivix::UI {

// Shared state for the entire grid
struct PropertyGridState {
    float LabelColumnWidth = 120.0f;
    std::function<void()> OnWidthChanged;
    
    // Zebra striping counter (reset each frame/layout usually, but simpler to pass index)
    // For now, we'll assign indices at construction time or manage via grid
};

// ============================================================================
// SPropertySplitter - Draggable handle for resizing columns
// ============================================================================
class SPropertySplitter : public SWidget {
public:
    void construct(std::shared_ptr<PropertyGridState> state = nullptr) {
        m_state = state;
        setCursor(Engivix::UI::ECursorType::ResizeHorizontal);
        if (!m_state) {
            visibility(EVisibility::Collapsed); // Hide if no state
        }
    }

    virtual glm::vec2 computeDesiredSize() const override {
        return {4.0f, 0.0f}; // 4px wide handle
    }

    virtual void onArrangeChildren(const Geometry& allottedGeometry) override {
        // No children to arrange
    }

    virtual void onPaint(const PaintContext& context) const override {
        // Optional: Draw a subtle line or highlight on hover
        if (isHovered() || m_isDragging) {
             context.renderer.drawRect(
                {0, 0, context.parentGeometry.size().x, context.parentGeometry.size().y},
                m_isDragging ? glm::vec4(0.2f, 0.6f, 1.0f, 1.0f) : glm::vec4(1.0f, 1.0f, 1.0f, 0.1f)
            );
        }
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            m_isDragging = true;
            m_lastMousePos = mouseEvent.position;
            return FReply::Handled().capture();
        }
        return FReply::Unhandled();
    }

    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (mouseEvent.button == EKeys::LeftMouseButton && m_isDragging) {
            m_isDragging = false;
            return FReply::Handled().release();
        }
        return FReply::Unhandled();
    }

    virtual void onDrag(const glm::vec2& mousePos) override {
        if (m_isDragging && m_state) {
            // Calculate delta (simplified, ideally needs relative movement)
            // But onDrag gives absolute or relative? SWidget::onDrag isn't standard, usually onMouseMove
            // Assuming we check mouse move manually if captured
        }
    }

    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        if (m_isDragging && m_state) {
            float deltaX = mouseEvent.position.x - m_lastMousePos.x;
            m_state->LabelColumnWidth += deltaX;
            if (m_state->LabelColumnWidth < 20.0f) m_state->LabelColumnWidth = 20.0f;
            
            if (m_state->OnWidthChanged) m_state->OnWidthChanged();
            m_lastMousePos = mouseEvent.position;
        }
    }

private:
    std::shared_ptr<PropertyGridState> m_state;
    bool m_isDragging = false;
    glm::vec2 m_lastMousePos{0.0f};
};

// ============================================================================
// SPropertyRow - Standardized property row (Label | Widget)
// ============================================================================
class SPropertyRow : public SCompoundWidget {
public:
    void construct(const std::string& labelText, Ref<SWidget> valueWidget, std::shared_ptr<PropertyGridState> state = nullptr, int index = 0) {
        m_state = state;
        m_rowIndex = index;

        auto& palette = Theme::get().getPalette();
        
        m_labelBox = Box()
             .vCenter()
             .p(0, 0, 8, 0)[
                Label(labelText)
                    .color(palette.OnSurfaceVariant)
                    .font("Medium")
                    // Truncate text if too small? SLabel needs clipping support or SScrollBox
             ];

        auto splitter = CreateRef<SPropertySplitter>();
        splitter->construct(state);

        setContent(
            Box()
                .addClass("property-row") // For CSS selectors if implemented
                .p(0) // Zero padding for row, internal cells have padding
                .vCenter()[
                    HStack()
                    .Children(
                        // Dynamic Width Label Box
                        m_labelBox,
                        
                        // Splitter
                        splitter,
                        
                        // Value
                        Box().grow(1.0f).vCenter()[
                            valueWidget
                        ].pL(8).pR(4)
                    )
                ]
        );
    }
    
    // Override tick to sync width? Or use a nicer layout approach?
    // simplest: Update m_labelBox width every frame or on callback.
    // callback is better.
    
    virtual void onTick(float deltaTime) override {
        if (m_state && m_labelBox) {
            // Sync width property
            // This is "immediate mode" style syncing, which is robust
            m_labelBox->widthOverride(m_state->LabelColumnWidth);
        } else if (m_labelBox) {
            m_labelBox->widthOverride(120.0f); // Fallback default
        }
        SCompoundWidget::onTick(deltaTime);
    }

    virtual void onPaint(const PaintContext& context) const override {
        // Zebra Striping
        if (m_rowIndex % 2 == 1) { // Odd rows get background
            auto& palette = Theme::get().getPalette();
            // Subtle darken
            context.renderer.drawRect(
                {0, 0, context.parentGeometry.size().x, context.parentGeometry.size().y},
                glm::vec4(0.0f, 0.0f, 0.0f, 0.03f) // 3% black overlay
            );
        }
        SCompoundWidget::onPaint(context);
    }

private:
    std::shared_ptr<PropertyGridState> m_state;
    Ref<SBox> m_labelBox;
    int m_rowIndex = 0;
};

// ============================================================================
// SPropertySection - Section header within a property grid (Collapsible)
// ============================================================================
class SPropertySection : public SCompoundWidget {
public:
    void construct(const std::string& sectionTitle, std::shared_ptr<PropertyGridState> state = nullptr) {
        m_title = sectionTitle;
        m_isExpanded = true;
        m_state = state;
        
        m_body = VStack();
        m_headerContainer = Box().vCenter();
        
        rebuildHeader();
        
        // Apply layout hints before passing to Children which expects shared_ptr
        m_headerContainer->autoHeight();
        m_body->autoHeight();

        setContent(
            VStack().Children(
                m_headerContainer,
                m_body
            )
        );
    }

    
    // Fallback for generic widgets, wrapped in a row? 
    // Or simpler: We force SPropertyRow usage for now or manually construct one.
    // Ideally addSectionSlot calls should pass pre-constructed rows.
    
    void setExpanded(bool expanded) {
        if (m_isExpanded != expanded) {
            m_isExpanded = expanded;
            if (m_body) {
                m_body->visibility(m_isExpanded ? EVisibility::Visible : EVisibility::Collapsed);
            }
            rebuildHeader();
        }
    }
    bool isExpanded() const { return m_isExpanded; }
    const std::string& getTitle() const { return m_title; }

    // Keep generic overload for backward compat but it won't be a SPropertyRow
    void addSectionSlot(Ref<SWidget> widget) {
         m_body->addSlot().autoHeight()[widget];
    }

    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override {
        // Toggles on header click
        if (mouseEvent.button == EKeys::LeftMouseButton) {
            float headerHeight = 28.0f; // Standardized header height
            if (mouseEvent.position.y - myGeometry.absolutePosition().y < headerHeight) {
                m_isExpanded = !m_isExpanded;
                m_body->visibility(m_isExpanded ? EVisibility::Visible : EVisibility::Collapsed);
                rebuildHeader();
                return FReply::Handled();
            }
        }
        return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
    }

    void rebuildHeader() {
        auto& palette = Theme::get().getPalette();
        
        m_headerContainer->setContent(
            Border()
                .color(palette.SurfaceVariant * 0.7f) // Darker UE-style header
                .p(0)[
                    HStack().spacing(8).vCenter().p(6, 4).Children(
                        // Disclosure Arrow
                        SNew(SIcon)
                            .iconName(m_isExpanded ? "arrow_down" : "arrow_right")
                            .color(palette.OnSurfaceVariant)
                            .size(12.0f),
                        
                        // Accent Strip
                        Box().widthOverride(2.0f).heightOverride(16.0f).grow(0).color(palette.Primary).p(0),
                        
                        // Title
                        Label(m_title)
                            .uppercase()
                            .bold()
                            .color(palette.OnSurface)
                            .autoHeight()
                    )
                ]
        );
    }

private:
    std::string m_title;
    bool m_isExpanded = true;
    Ref<SBox> m_headerContainer;
    Ref<SVerticalBox> m_body;
    std::shared_ptr<PropertyGridState> m_state;
};

// ============================================================================
// SPropertyGrid - Helper to build lists of properties
// ============================================================================
class SPropertyGrid : public SCompoundWidget {
public:
    void construct() {
        m_mainCol = VStack();
        setContent(m_mainCol);
        
        m_state = std::make_shared<PropertyGridState>();
        // Simple callback to invalidate layout if needed, though tick handles visuals
        m_state->OnWidthChanged = [this]() {
            // Force layout pass? Usually automatic if size changes.
            // onTick in rows handles the visual width override.
        };
    }

    Ref<SPropertySection> addCategory(const std::string& categoryName) {
        auto section = CreateRef<SPropertySection>();
        section->construct(categoryName, m_state);
        m_mainCol->addSlot().autoHeight().p(0, 2)[section];
        m_currentSection = section;
        m_categories.push_back(section);
        return section;
    }

    const std::vector<Ref<SPropertySection>>& getCategories() const { return m_categories; }

    Ref<SPropertySection> findCategory(const std::string& categoryName) const {
        for (const auto& cat : m_categories) {
            if (cat && cat->getTitle() == categoryName) {
                return cat;
            }
        }
        return nullptr;
    }

    void expandAllCategories() {
        for (const auto& cat : m_categories) {
            if (cat) cat->setExpanded(true);
        }
    }

    void collapseAllCategories() {
        for (const auto& cat : m_categories) {
            if (cat) cat->setExpanded(false);
        }
    }

    // Creates and adds a row automatically
    SPropertyGrid& addProperty(const std::string& name, Ref<SWidget> valueWidget) {
        auto row = CreateRef<SPropertyRow>();
        row->construct(name, valueWidget, m_state, m_globalRowIndex++);
        
        if (m_currentSection) {
            m_currentSection->addSectionSlot(row);
        } else {
            m_mainCol->addSlot().autoHeight().p(0, 0)[row]; // Less padding for density
        }
        return *this;
    }
    
    // Supports adding a manually created row locally (if consumer wants specific control)
    // But SPropertyRow needs state construct.
    // Ideally we discourage manual SPropertyRow construction outside the grid logic.

    void clear() {
        if (m_mainCol) {
            m_mainCol->clearSlots();
        }
        m_categories.clear();
        m_currentSection = nullptr;
        m_globalRowIndex = 0;
    }

private:
    Ref<SVerticalBox> m_mainCol;
    Ref<SPropertySection> m_currentSection;
    std::vector<Ref<SPropertySection>> m_categories;
    std::shared_ptr<PropertyGridState> m_state;
    int m_globalRowIndex = 0;
};

} // namespace Engivix::UI





