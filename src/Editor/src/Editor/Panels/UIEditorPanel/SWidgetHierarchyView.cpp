#include "SWidgetHierarchyView.h"
#include "Editor/EditorUI.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include <algorithm>

using namespace Engivix::UI;

namespace Engivix {

SWidgetHierarchyView::SWidgetHierarchyView(EditorUI* editor) : m_Editor(editor) {
    Construct(editor);
}

std::string SWidgetHierarchyView::GetIconForType(const std::string& typeId) {
    if (typeId == "SButton") return "smart-button";
    if (typeId == "STextBlock") return "text-fields";
    if (typeId == "SImage") return "image";
    if (typeId == "SProgressBar") return "view-linear";
    if (typeId == "SSlider") return "linear-scale";
    if (typeId == "SConstraintCanvas" || typeId == "CanvasRoot") return "aspect-ratio";
    if (typeId == "SVerticalBox") return "view-stream";
    if (typeId == "SHorizontalBox") return "view-column";
    if (typeId == "SBorder") return "crop-square";
    if (typeId == "SInputGlyph") return "sports-esports";
    if (typeId == "SEditableText") return "edit";
    if (typeId == "SComboBox") return "arrow-drop-down";
    return "widgets";
}

void SWidgetHierarchyView::SetupNodeVisuals(Ref<Engivix::UI::FTreeNode> node) {
    if (!node) return;
    node->icon = GetIconForType(node->id);
    node->iconColor = glm::vec4(0.0f, 0.65f, 1.0f, 1.0f);
    node->expanded = true;

    for (auto& child : node->children) {
        SetupNodeVisuals(child);
    }
}

void SWidgetHierarchyView::Construct(EditorUI* editor) {
    FArguments args;
    Construct(args, editor);
}

void SWidgetHierarchyView::Construct(const FArguments& InArgs, EditorUI* editor) {
    if (editor) m_Editor = editor;
    if (InArgs._OnSelectionChanged) m_OnSelectionChanged = InArgs._OnSelectionChanged;
    if (InArgs._OnHierarchyModified) m_OnHierarchyModified = InArgs._OnHierarchyModified;

    if (m_Constructed) {
        RefreshTree();
        return;
    }
    m_Constructed = true;

    m_TreeView = SNew(STreeView);

    // Synchronize with EditorUIState
    if (m_Editor) {
        auto& uiState = m_Editor->GetState();
        uiState.UIWidgetTree = m_TreeView;

        if (!uiState.UICanvasRoot) {
            uiState.UICanvasRoot = CreateRef<FTreeNode>("CanvasRoot", "Root Canvas");
        }
    }

    // Selection callback
    m_TreeView->onSelectionChanged([this](Ref<FTreeNode> node, EInputMods) {
        if (m_Editor) {
            m_Editor->GetState().UISelectedNode = node;
        }
        if (m_OnSelectionChanged) {
            m_OnSelectionChanged(node);
        }
    });

    // Context menu on right click
    m_TreeView->onContextMenu([this](Ref<FTreeNode> node, glm::vec2 screenPos) {
        if (node && m_Editor) {
            m_Editor->GetState().UISelectedNode = node;
            if (m_OnSelectionChanged) m_OnSelectionChanged(node);
        }
        ShowContextMenu(node, screenPos);
    });

    // Node drag & drop reparenting
    m_TreeView->onNodeDropped([this](Ref<FTreeNode> dragged, Ref<FTreeNode> target, EDropPosition pos) {
        if (!dragged || !target || dragged == target || dragged->id == "CanvasRoot") return;

        // Remove from current parent
        if (auto currentParent = dragged->parent.lock()) {
            auto& ch = currentParent->children;
            ch.erase(std::remove(ch.begin(), ch.end(), dragged), ch.end());
        }

        if (pos == EDropPosition::Onto) {
            target->addChild(dragged);
        } else {
            auto targetParent = target->parent.lock();
            if (targetParent) {
                auto& ch = targetParent->children;
                auto it = std::find(ch.begin(), ch.end(), target);
                if (pos == EDropPosition::Below && it != ch.end()) ++it;
                ch.insert(it, dragged);
                dragged->parent = targetParent;
            } else {
                target->addChild(dragged);
            }
        }

        RefreshTree();
        if (m_OnHierarchyModified) m_OnHierarchyModified();
    });

    // Search bar for hierarchy
    auto searchInput = SNew(SEditableText)
        .placeholder("Filter hierarchy...")
        .onTextChanged([this](const std::string& query) {
            if (m_TreeView) m_TreeView->setFilterText(query);
        });
    searchInput->hFill();

    auto searchBorder = SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 1.0f))
        .borderColor(glm::vec4(0.25f, 0.25f, 0.28f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        .padding(6, 4)
        [
            SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("filter-list").iconSize(14).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))]
            + hSlot().fill().vCenter()[searchInput.widget]
        ];

    // Quick toolbar
    auto quickBar = SNew(SHorizontalBox).spacing(4)
        + hSlot().autoWidth()[
            SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(6, 4)
            .tooltip("Duplicate Selected Widget")
            .onClicked([this]() { DuplicateSelectedNode(); })
            [ Engivix::UI::Icon("content-copy").iconSize(13) ]
        ]
        + hSlot().autoWidth()[
            SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(6, 4)
            .tooltip("Delete Selected Widget")
            .onClicked([this]() { DeleteSelectedNode(); })
            [ Engivix::UI::Icon("delete").iconSize(13).color(glm::vec4(1.0f, 0.4f, 0.4f, 1.0f)) ]
        ]
        + hSlot().autoWidth()[
            SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(6, 4)
            .tooltip("Move Up")
            .onClicked([this]() { MoveSelectedNode(true); })
            [ Engivix::UI::Icon("keyboard-arrow-up").iconSize(13) ]
        ]
        + hSlot().autoWidth()[
            SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(6, 4)
            .tooltip("Move Down")
            .onClicked([this]() { MoveSelectedNode(false); })
            [ Engivix::UI::Icon("keyboard-arrow-down").iconSize(13) ]
        ];

    setContent(
        SNew(SVerticalBox).spacing(6)
        + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[
                Engivix::UI::Icon("account-tree").iconSize(15).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))
            ]
            + hSlot().fill().vCenter()[
                SNew(STextBlock).text("HIERARCHY").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ]
            + hSlot().autoWidth().vCenter()[quickBar.widget]
        ]
        + vSlot().autoHeight()[searchBorder.widget]
        + vSlot().fill()[m_TreeView]
    );

    RefreshTree();
}

void SWidgetHierarchyView::RefreshTree() {
    if (!m_TreeView) return;
    if (m_Editor) {
        auto& uiState = m_Editor->GetState();
        uiState.UIWidgetTree = m_TreeView;

        if (!uiState.UICanvasRoot) {
            uiState.UICanvasRoot = CreateRef<FTreeNode>("CanvasRoot", "Root Canvas");
        }
        SetupNodeVisuals(uiState.UICanvasRoot);
        m_TreeView->clear();
        m_TreeView->addRoot(uiState.UICanvasRoot);
        m_TreeView->expandAll();
        m_TreeView->invalidateVisibleNodesCache();
    }
}

void SWidgetHierarchyView::SelectNode(Ref<Engivix::UI::FTreeNode> node) {
    if (m_TreeView) {
        m_TreeView->selectNode(node);
    }
}

void SWidgetHierarchyView::DeleteSelectedNode() {
    if (!m_Editor) return;
    auto selected = m_Editor->GetState().UISelectedNode;
    if (!selected || selected->id == "CanvasRoot") return;

    if (auto parent = selected->parent.lock()) {
        auto& children = parent->children;
        children.erase(std::remove(children.begin(), children.end(), selected), children.end());
        m_Editor->GetState().UISelectedNode = nullptr;
        RefreshTree();
        if (m_OnSelectionChanged) m_OnSelectionChanged(nullptr);
        if (m_OnHierarchyModified) m_OnHierarchyModified();
    }
}

void SWidgetHierarchyView::DuplicateSelectedNode() {
    if (!m_Editor) return;
    auto selected = m_Editor->GetState().UISelectedNode;
    if (!selected || selected->id == "CanvasRoot") return;

    if (auto parent = selected->parent.lock()) {
        auto copyNode = CreateRef<FTreeNode>(selected->id, selected->label + "_Copy");
        copyNode->attributes = selected->attributes;

        // Offset position slightly
        try {
            float ox = selected->attributes.contains("OffsetX") ? std::stof(selected->attributes["OffsetX"]) : 0.0f;
            float oy = selected->attributes.contains("OffsetY") ? std::stof(selected->attributes["OffsetY"]) : 0.0f;
            copyNode->attributes["OffsetX"] = std::to_string(ox + 20.0f);
            copyNode->attributes["OffsetY"] = std::to_string(oy + 20.0f);
        } catch (...) {}

        copyNode->parent = parent;
        parent->children.push_back(copyNode);

        m_Editor->GetState().UISelectedNode = copyNode;
        RefreshTree();
        if (m_OnSelectionChanged) m_OnSelectionChanged(copyNode);
        if (m_OnHierarchyModified) m_OnHierarchyModified();
    }
}

void SWidgetHierarchyView::WrapSelectedNode(const std::string& wrapperTypeId) {
    if (!m_Editor) return;
    auto selected = m_Editor->GetState().UISelectedNode;
    if (!selected || selected->id == "CanvasRoot") return;

    auto parent = selected->parent.lock();
    if (!parent) return;

    auto wrapperNode = CreateRef<FTreeNode>(wrapperTypeId, "Wrapped_" + selected->label);
    wrapperNode->attributes["OffsetX"] = selected->attributes.contains("OffsetX") ? selected->attributes["OffsetX"] : "0";
    wrapperNode->attributes["OffsetY"] = selected->attributes.contains("OffsetY") ? selected->attributes["OffsetY"] : "0";
    wrapperNode->attributes["SizeX"] = selected->attributes.contains("SizeX") ? selected->attributes["SizeX"] : "120";
    wrapperNode->attributes["SizeY"] = selected->attributes.contains("SizeY") ? selected->attributes["SizeY"] : "40";
    wrapperNode->attributes["Anchor"] = selected->attributes.contains("Anchor") ? selected->attributes["Anchor"] : "TopLeft";

    // Selected node now resets local offsets inside wrapper
    selected->attributes["OffsetX"] = "0";
    selected->attributes["OffsetY"] = "0";

    // Replace selected in parent
    auto& children = parent->children;
    auto it = std::find(children.begin(), children.end(), selected);
    if (it != children.end()) {
        *it = wrapperNode;
        wrapperNode->parent = parent;

        // Add selected as child of wrapper
        wrapperNode->children.push_back(selected);
        selected->parent = wrapperNode;

        m_Editor->GetState().UISelectedNode = wrapperNode;
        RefreshTree();
        if (m_OnSelectionChanged) m_OnSelectionChanged(wrapperNode);
        if (m_OnHierarchyModified) m_OnHierarchyModified();
    }
}

void SWidgetHierarchyView::MoveSelectedNode(bool bUp) {
    if (!m_Editor) return;
    auto selected = m_Editor->GetState().UISelectedNode;
    if (!selected || selected->id == "CanvasRoot") return;

    auto parent = selected->parent.lock();
    if (!parent) return;

    auto& children = parent->children;
    auto it = std::find(children.begin(), children.end(), selected);
    if (it != children.end()) {
        size_t idx = std::distance(children.begin(), it);
        if (bUp && idx > 0) {
            std::swap(children[idx], children[idx - 1]);
            RefreshTree();
            if (m_OnHierarchyModified) m_OnHierarchyModified();
        } else if (!bUp && idx + 1 < children.size()) {
            std::swap(children[idx], children[idx + 1]);
            RefreshTree();
            if (m_OnHierarchyModified) m_OnHierarchyModified();
        }
    }
}

void SWidgetHierarchyView::ShowContextMenu(Ref<Engivix::UI::FTreeNode> node, const glm::vec2& screenPos) {
    if (!node) return;

    auto menuBox = SNew(SVerticalBox).spacing(2);

    auto addMenuItem = [menuBox](const std::string& label, const std::string& icon, std::function<void()> onClick) {
        auto btn = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(10, 6)
            .onClicked([onClick]() {
                PopupManager::get().dismissOpenPopups();
                if (onClick) onClick();
            })
            [
                SNew(SHorizontalBox).spacing(8)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon(icon).iconSize(14)]
                + hSlot().fill().vCenter()[SNew(STextBlock).text(label).fontSize(11)]
            ];
        *menuBox << vSlot().autoHeight()[btn.widget];
    };

    if (node->id != "CanvasRoot") {
        addMenuItem("Wrap with Border", "crop-square", [this]() { WrapSelectedNode("SBorder"); });
        addMenuItem("Wrap with Canvas Panel", "aspect-ratio", [this]() { WrapSelectedNode("SConstraintCanvas"); });
        addMenuItem("Wrap with Horizontal Box", "view-column", [this]() { WrapSelectedNode("SHorizontalBox"); });
        addMenuItem("Wrap with Vertical Box", "view-stream", [this]() { WrapSelectedNode("SVerticalBox"); });
        *menuBox << vSlot().autoHeight().padding(0, 4)[SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 1.0f)).widget];
        addMenuItem("Duplicate", "content-copy", [this]() { DuplicateSelectedNode(); });
        addMenuItem("Delete", "delete", [this]() { DeleteSelectedNode(); });
    }

    auto popupContent = SNew(SBorder)
        .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 0.98f))
        .borderColor(glm::vec4(0.28f, 0.28f, 0.32f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        .padding(4)
        [menuBox.widget];

    PopupManager::get().addPopup(popupContent.widget).anchorPoint(screenPos);
}

} // namespace Engivix
