#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "Managers/PopupManager.h"
#include <functional>
#include <string>
#include <vector>

namespace Engivix::UI {

    /**
     * FGraphAction - Data representing a single spawnable node or action in a graph.
     */
    struct FGraphAction {
        std::string id;
        std::string category;
        std::string label;
        std::string displayName; // Added for consistency with NodeMetadata
        std::string icon = "f";
        std::string tooltip;
        void* userData = nullptr;
    };

    /**
     * SGraphActionMenu - A searchable pop-up menu for graph actions.
     * Used globally for Blueprints, Materials, etc.
     */
    class ENG_UI_EDITOR_API SGraphActionMenu : public SCompoundWidget {
    public:
        SGraphActionMenu();

        void construct();

        /** Sets the available actions and the selection callback */
        void setActions(const std::vector<FGraphAction>& actions, 
                        const std::function<void(const FGraphAction&)>& onActionSelected);

        /** Sets the title shown at the top of the menu */
        void setTitle(const std::string& title);

        /** Display the menu at a specific screen position */
        void show(const glm::vec2& screenPos);
        
        /** Hide the menu */
        void hide();

        virtual void onPaint(const PaintContext& context) const override;
        virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
        virtual void onPopupDismissed() override;

    private:
        void buildTree();
        void filterActions(const std::string& query);
        Ref<FTreeNode> getOrCreateCategory(const std::string& path, std::vector<Ref<FTreeNode>>& roots);

        Ref<SVerticalBox> m_root;
        Ref<SLabel> m_titleLabel;
        Ref<SSearchBox> m_searchBox;
        Ref<STreeView> m_treeView;
        
        std::vector<FGraphAction> m_actionsSource;
        std::vector<Ref<FTreeNode>> m_allRoots; 
        std::function<void(const FGraphAction&)> m_onActionSelected;
        
        bool m_isOpen = false;
    };

} // namespace Engivix::UI





