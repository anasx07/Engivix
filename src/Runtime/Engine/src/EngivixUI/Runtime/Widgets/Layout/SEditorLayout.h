#pragma once

#include "Engivix/Core.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"

namespace Engivix::UI {
    class SVerticalBox;
    class SHorizontalBox;
    class SSplitter;
    class SBox;

    /**
     * @brief Generic Workbench Layout (Menu, Toolbar, Sidebars, Status)
     * Provides a standard 3-pane layout with menu and toolbar.
     */
    class ENG_UI_CORE_API SEditorLayout : public SCompoundWidget {
    public:
        void construct();

        // Slot Accessors for consumers
        Ref<SVerticalBox> getMenuArea() const;
        // NOTE: Toolbar is placed inside centerSlot by consumers for per-tab toolbar support
        
        // Central Splitter Areas
        Ref<SBox> getLeftSidebarSlot() const;
        Ref<SBox> getCenterSlot() const;
        Ref<SBox> getRightSidebarSlot() const;
        Ref<SBox> getBottomPanelSlot() const;

        Ref<SVerticalBox> getStatusBarArea() const;

        // Configuration
        void setLeftSidebarVisible(bool visible);
        void setRightSidebarVisible(bool visible);
        void setBottomPanelVisible(bool visible);

    private:
        Ref<SVerticalBox> m_rootLayout;
        
        Ref<SVerticalBox> m_menuArea;
        Ref<SVerticalBox> m_statusBarArea;

        Ref<SSplitter> m_mainSplitter;     // Horizontal (Left | Center/Right)
        Ref<SSplitter> m_centerSplitter;   // Horizontal (Center | Right) or just Center/Right area logic?
        
        // Actually simpler structure:
        // [Menu]
        // [Toolbar]
        // [Splitter: Left | [Splitter: Center/Bottom] | Right] 
        // Or specific to Editor: Left | Center | Right (3 pane)
        
        // Let's implement the standard 3-column split
        Ref<SSplitter> m_contentSplitter; 
        
        Ref<SBox> m_centerSlot;
        Ref<SBox> m_bottomSlot;
    };
}




