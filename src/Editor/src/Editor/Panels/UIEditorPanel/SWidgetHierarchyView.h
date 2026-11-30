#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include <functional>
#include <string>

namespace Engivix {

class EditorUI;

// ============================================================================
// SWidgetHierarchyView - Unreal-style widget tree hierarchy with context actions
// ============================================================================
class ENG_EDITOR_CORE_API SWidgetHierarchyView : public Engivix::UI::SCompoundWidget {
public:
    using FOnSelectionChanged = std::function<void(Ref<Engivix::UI::FTreeNode> node)>;
    using FOnHierarchyModified = std::function<void()>;

    SWidgetHierarchyView(EditorUI* editor = nullptr);
    virtual ~SWidgetHierarchyView() override = default;

    SLATE_BEGIN_ARGS(SWidgetHierarchyView) {}
        SLATE_EVENT(FOnSelectionChanged, OnSelectionChanged)
        SLATE_EVENT(FOnHierarchyModified, OnHierarchyModified)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs, EditorUI* editor = nullptr);
    void Construct(EditorUI* editor = nullptr);
    void construct(EditorUI* editor = nullptr) { Construct(editor); }

    virtual glm::vec2 computeDesiredSize() const override { return glm::vec2(240.0f, 300.0f); }

    void SetOnSelectionChanged(FOnSelectionChanged cb) { m_OnSelectionChanged = std::move(cb); }
    void SetOnHierarchyModified(FOnHierarchyModified cb) { m_OnHierarchyModified = std::move(cb); }

    void RefreshTree();
    void SelectNode(Ref<Engivix::UI::FTreeNode> node);

    // Operations
    void DeleteSelectedNode();
    void DuplicateSelectedNode();
    void WrapSelectedNode(const std::string& wrapperTypeId);
    void MoveSelectedNode(bool bUp);

private:
    EditorUI* m_Editor = nullptr;
    bool m_Constructed = false;
    FOnSelectionChanged m_OnSelectionChanged;
    FOnHierarchyModified m_OnHierarchyModified;

    Ref<Engivix::UI::STreeView> m_TreeView;

    void ShowContextMenu(Ref<Engivix::UI::FTreeNode> node, const glm::vec2& screenPos);
    void SetupNodeVisuals(Ref<Engivix::UI::FTreeNode> node);
    static std::string GetIconForType(const std::string& typeId);
};

} // namespace Engivix
