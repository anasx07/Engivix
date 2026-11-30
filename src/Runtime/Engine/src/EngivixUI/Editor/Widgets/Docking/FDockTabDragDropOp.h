#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "SDockTab.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"

namespace Engivix::UI {
    class SDockNode;

/**
 * @brief Drag and drop operation for dock tabs.
 * Carries information about the dock tab being dragged and provides
 * methods for handling the drag and drop process.
 */
class ENG_UI_EDITOR_API FDockTabDragDropOp : public FDragDropOperation {
public:
    FDockTabDragDropOp() {
        setTag("DockTabDragDrop");
    }

    static std::shared_ptr<FDockTabDragDropOp> Create(Ref<SDockTab> tab, Ref<SDockNode> sourceNode);

    virtual bool onDragMoved(const glm::vec2& mousePos, const glm::vec2& startPos) override;

    Ref<SDockTab> getDraggedTab() const {
        return m_draggedTab.lock();
    }

    Ref<SDockNode> getSourceNode() const {
        return m_sourceNode.lock();
    }

    // Helper to check if drag operation is a dock tab drag
    static bool IsDockTabDrag(const std::shared_ptr<FDragDropOperation>& operation) {
        return operation && operation->getTag() == "DockTabDragDrop";
    }

private:
    WeakRef<SDockTab> m_draggedTab;
    WeakRef<SDockNode> m_sourceNode;
};

} // namespace Engivix::UI







