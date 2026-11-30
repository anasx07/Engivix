#include "SEditorLayout.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Styles/ThemeConstants.h"

namespace Engivix::UI {

    void SEditorLayout::construct() {
        m_rootLayout = Engivix::UI::VStack();
        
        // 1. Menu Area
        m_menuArea = Engivix::UI::VStack();
        *m_rootLayout << Engivix::UI::vSlot().autoHeight()[m_menuArea];

        // NOTE: Toolbar area is intentionally NOT added here.
        // The actual toolbar is placed inside centerSlot content by consumers
        // (e.g., EditorLayout.cpp) to support per-tab toolbars (UE5-style).

        // 2. Main Splitter Area
        m_contentSplitter = SNew(SSplitter).orientation(ESplitDirection::Horizontal);
        
        // Center Area (could be another splitter for bottom panel)
        auto centerSplitter = SNew(SSplitter).orientation(ESplitDirection::Vertical);
        centerSplitter->fill(); // Ensure it fills the outer contentSplitter slot
        m_centerSlot = Engivix::UI::Box().hFill().vFill();
        m_bottomSlot = Engivix::UI::Box().hFill().vFill();
        
        *centerSplitter << SSplitter::sSlot().size(0.7f)[m_centerSlot];
        *centerSplitter << SSplitter::sSlot().size(0.3f)[m_bottomSlot];
        
        *m_contentSplitter << SSplitter::sSlot().size(1.0f)[centerSplitter]; // Now takes full 100%

        *m_rootLayout << Engivix::UI::vSlot().fill(1.0f)[m_contentSplitter];

        // 4. Status Bar
        m_statusBarArea = Engivix::UI::VStack();
        *m_rootLayout << Engivix::UI::vSlot().autoHeight()[m_statusBarArea];

        setContent(m_rootLayout);
    }

    Ref<SVerticalBox> SEditorLayout::getMenuArea() const { return m_menuArea; }
    
    Ref<SBox> SEditorLayout::getLeftSidebarSlot() const { return nullptr; }
    Ref<SBox> SEditorLayout::getCenterSlot() const { return m_centerSlot; }
    Ref<SBox> SEditorLayout::getRightSidebarSlot() const { return nullptr; }
    Ref<SBox> SEditorLayout::getBottomPanelSlot() const { return m_bottomSlot; }
    
    Ref<SVerticalBox> SEditorLayout::getStatusBarArea() const { return m_statusBarArea; }

    void SEditorLayout::setLeftSidebarVisible(bool visible) {
        // Removed
    }
    
    void SEditorLayout::setRightSidebarVisible(bool visible) {
        // Removed
    }
    
    void SEditorLayout::setBottomPanelVisible(bool visible) {
        m_bottomSlot->setVisibility(visible ? EVisibility::Visible : EVisibility::Collapsed);
    }

}


