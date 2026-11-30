#include "SWidgetPaletteView.h"
#include "Editor/EditorUI.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Input/DragDrop.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include <algorithm>

using namespace Engivix::UI;

namespace Engivix {

SWidgetPaletteView::SWidgetPaletteView(EditorUI* editor) : m_Editor(editor) {
    BuildPaletteEntries();
    Construct(editor);
}

void SWidgetPaletteView::BuildPaletteEntries() {
    m_PaletteEntries = {
        // Common
        { "SButton",          "Button",         "smart-button",   "Common",   "Clickable button trigger" },
        { "STextBlock",       "Text",           "text-fields",    "Common",   "Displays formatted text" },
        { "SImage",           "Image",          "image",          "Common",   "Renders a texture or image" },
        { "SProgressBar",     "Progress Bar",   "view-linear",    "Common",   "Displays progress percentage" },
        { "SSlider",          "Slider",         "linear-scale",   "Common",   "Interactive numeric slider" },

        // Panels
        { "SConstraintCanvas","Canvas Panel",   "aspect-ratio",   "Panels",   "Freeform 2D layout with anchors" },
        { "SVerticalBox",     "Vertical Box",   "view-stream",    "Panels",   "Arranges widgets vertically" },
        { "SHorizontalBox",   "Horizontal Box", "view-column",    "Panels",   "Arranges widgets horizontally" },
        { "SBorder",          "Border",         "crop-square",    "Panels",   "Container with outline & background" },

        // Input
        { "SEditableText",    "Editable Text",  "edit",           "Input",    "Text input field" },
        { "SComboBox",        "Combo Box",      "arrow-drop-down","Input",    "Dropdown selector" },

        // Special & Next-Gen
        { "SInputGlyph",      "Input Glyph",    "sports-esports", "Special",  "Controller Auto-Glyph (Xbox/PS/PC)" },
        { "SSpacer",          "Spacer",         "space-bar",      "Special",  "Blank space placeholder" }
    };
}

void SWidgetPaletteView::Construct(EditorUI* editor) {
    FArguments args;
    Construct(args, editor);
}

void SWidgetPaletteView::Construct(const FArguments& InArgs, EditorUI* editor) {
    if (m_Constructed) return;
    m_Constructed = true;
    if (editor) m_Editor = editor;
    if (InArgs._OnWidgetCreated) m_OnWidgetCreated = InArgs._OnWidgetCreated;

    auto itemsBox = SNew(SVerticalBox).spacing(4);
    m_ItemsContainer = itemsBox.widget;

    // Search bar
    auto searchInput = SNew(SEditableText)
        .placeholder("Search Palette...")
        .onTextChanged([this](const std::string& query) {
            Filter(query);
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
            + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("search").iconSize(14).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))]
            + hSlot().fill().vCenter()[searchInput.widget]
        ];

    auto scrollBox = SNew(SScrollBox)[m_ItemsContainer];

    setContent(
        SNew(SVerticalBox).spacing(6)
        + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[
                Engivix::UI::Icon("view-quilt").iconSize(15).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))
            ]
            + hSlot().fill().vCenter()[
                SNew(STextBlock).text("PALETTE").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ]
        ]
        + vSlot().autoHeight()[searchBorder.widget]
        + vSlot().fill()[scrollBox.widget]
    );

    RefreshList();
}

void SWidgetPaletteView::Filter(const std::string& query) {
    m_SearchFilter = query;
    std::transform(m_SearchFilter.begin(), m_SearchFilter.end(), m_SearchFilter.begin(), ::tolower);
    RefreshList();
}

void SWidgetPaletteView::RefreshList() {
    if (!m_ItemsContainer) return;
    m_ItemsContainer->clearSlots();

    std::vector<std::string> categories = {"Common", "Panels", "Input", "Special"};

    for (const auto& cat : categories) {
        std::vector<FPaletteWidgetEntry> matched;
        for (const auto& entry : m_PaletteEntries) {
            if (entry.category != cat) continue;

            if (m_SearchFilter.empty()) {
                matched.push_back(entry);
            } else {
                std::string lowerName = entry.displayName;
                std::transform(lowerName.begin(), lowerName.end(), lowerName.begin(), ::tolower);
                std::string lowerType = entry.typeId;
                std::transform(lowerType.begin(), lowerType.end(), lowerType.begin(), ::tolower);

                if (lowerName.find(m_SearchFilter) != std::string::npos ||
                    lowerType.find(m_SearchFilter) != std::string::npos) {
                    matched.push_back(entry);
                }
            }
        }

        if (!matched.empty()) {
            *(m_ItemsContainer) << vSlot().autoHeight()[CreateCategorySection(cat, matched)];
        }
    }
}

Ref<Engivix::UI::SWidget> SWidgetPaletteView::CreateCategorySection(const std::string& categoryName, const std::vector<FPaletteWidgetEntry>& entries) {
    auto sectionBox = SNew(SVerticalBox).spacing(2);

    // Category Header
    auto header = SNew(SBorder)
        .backgroundColor(glm::vec4(0.12f, 0.12f, 0.15f, 1.0f))
        .cornerRadius(3.0f)
        .padding(6, 3)
        [
            SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[
                Engivix::UI::Icon("expand-more").iconSize(12).color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f))
            ]
            + hSlot().fill().vCenter()[
                SNew(STextBlock).text(categoryName).bold().fontSize(10).color(glm::vec4(0.7f, 0.7f, 0.75f, 1.0f))
            ]
        ];

    *sectionBox << vSlot().autoHeight().padding(0, 4, 0, 2)[header];

    for (const auto& entry : entries) {
        *sectionBox << vSlot().autoHeight()[CreatePaletteItem(entry)];
    }

    return sectionBox.widget;
}

Ref<Engivix::UI::SWidget> SWidgetPaletteView::CreatePaletteItem(const FPaletteWidgetEntry& entry) {
    std::string typeId = entry.typeId;

    Engivix::UI::FButtonStyle itemStyle;
    itemStyle.Normal = Engivix::UI::FBrush::Color(0.12f, 0.13f, 0.16f, 0.85f);
    itemStyle.Hovered = Engivix::UI::FBrush::Color(0.18f, 0.22f, 0.30f, 1.0f);
    itemStyle.Pressed = Engivix::UI::FBrush::Color(0.10f, 0.15f, 0.22f, 1.0f);
    itemStyle.Disabled = Engivix::UI::FBrush::Color(0.08f, 0.08f, 0.10f, 0.4f);
    itemStyle.Border = Engivix::UI::FBrush::Color(0.20f, 0.22f, 0.26f, 0.5f);
    itemStyle.BorderHovered = Engivix::UI::FBrush::Color(0.0f, 0.65f, 1.0f, 0.7f);
    itemStyle.BorderPressed = Engivix::UI::FBrush::Color(0.0f, 0.50f, 0.85f, 1.0f);
    itemStyle.BorderWidth = 1.0f;
    itemStyle.CornerConfig.uniform(3.0f);
    itemStyle.ContentPadding = Engivix::UI::FMargin(8.0f, 6.0f);

    auto btn = SNew(SButton)
        .style(itemStyle)
        .padding(8, 6);
    btn->hFill();

    auto content = SNew(SHorizontalBox).spacing(8)
        + hSlot().autoWidth().vCenter()[
            Engivix::UI::Icon(entry.icon).iconSize(14).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))
        ]
        + hSlot().fill().vCenter()[
            SNew(STextBlock).text(entry.displayName).bold().fontSize(11).color(glm::vec4(0.92f, 0.94f, 0.98f, 1.0f))
        ]
        + hSlot().autoWidth().vCenter()[
            SNew(STextBlock).text(entry.typeId).fontSize(9).color(glm::vec4(0.45f, 0.48f, 0.55f, 0.8f))
        ];

    btn[content];

    // Drag & Drop
    btn->onDragDetected([typeId](const FDragDropEvent&) -> std::shared_ptr<FDragDropOperation> {
        auto op = std::make_shared<FDragDropOperation>();
        op->setTag("Widget");
        op->setPayload<std::string>(typeId);
        return op;
    });

    // Double-click or single-click add
    btn->onClicked([this, typeId]() {
        if (m_OnWidgetCreated) {
            m_OnWidgetCreated(typeId);
        } else if (m_Editor) {
            auto& uiState = m_Editor->GetState();
            if (uiState.UICanvasRoot) {
                auto targetParent = uiState.UISelectedNode ? uiState.UISelectedNode : uiState.UICanvasRoot;
                auto newNode = targetParent->addChild(typeId);
                newNode->attributes["OffsetX"] = "40";
                newNode->attributes["OffsetY"] = "40";
                newNode->attributes["SizeX"] = "120";
                newNode->attributes["SizeY"] = "36";
                newNode->attributes["Anchor"] = "TopLeft";
                uiState.UISelectedNode = newNode;
                if (uiState.UIWidgetTree) uiState.UIWidgetTree->invalidateVisibleNodesCache();
            }
        }
    });

    return btn.widget;
}

} // namespace Engivix
