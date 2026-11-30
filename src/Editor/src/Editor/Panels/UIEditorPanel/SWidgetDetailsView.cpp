#include "SWidgetDetailsView.h"
#include "Editor/EditorUI.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "SAnchorPresetPicker.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"

using namespace Engivix::UI;

namespace Engivix {

SWidgetDetailsView::SWidgetDetailsView(EditorUI* editor) : m_Editor(editor) {
    Construct(editor);
}

void SWidgetDetailsView::Construct(EditorUI* editor) {
    FArguments args;
    Construct(args, editor);
}

void SWidgetDetailsView::Construct(const FArguments& InArgs, EditorUI* editor) {
    if (editor) m_Editor = editor;
    if (InArgs._OnPropertyChanged) m_OnPropertyChanged = InArgs._OnPropertyChanged;

    if (m_Constructed) {
        RefreshProperties();
        return;
    }
    m_Constructed = true;

    auto containerBox = SNew(SVerticalBox).spacing(6);
    m_Container = containerBox.widget;

    auto scrollBox = SNew(SScrollBox)[m_Container];

    setContent(
        SNew(SVerticalBox).spacing(6)
        + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[
                Engivix::UI::Icon("tune").iconSize(15).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))
            ]
            + hSlot().fill().vCenter()[
                SNew(STextBlock).text("DETAILS").bold().fontSize(11).color(editor::EditorColors::TextSecondary)
            ]
        ]
        + vSlot().fill()[scrollBox.widget]
    );

    RefreshProperties();
}

void SWidgetDetailsView::SetSelectedNode(Ref<Engivix::UI::FTreeNode> node) {
    m_SelectedNode = node;
    RefreshProperties();
}

Ref<Engivix::UI::SWidget> SWidgetDetailsView::CreateSectionHeader(const std::string& title, const std::string& icon) {
    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.14f, 0.14f, 0.17f, 1.0f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.26f, 0.8f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 4)
        [
            SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[Engivix::UI::Icon(icon).iconSize(13).color(glm::vec4(0.0f, 0.65f, 1.0f, 1.0f))]
            + hSlot().fill().vCenter()[SNew(STextBlock).text(title).bold().fontSize(10).color(glm::vec4(0.85f, 0.85f, 0.90f, 1.0f))]
        ].widget;
}

Ref<Engivix::UI::SWidget> SWidgetDetailsView::CreatePropertyRow(const std::string& label, Ref<Engivix::UI::SWidget> controlWidget) {
    return SNew(SHorizontalBox).spacing(8)
        + hSlot().fill(0.35f).vCenter()[SNew(STextBlock).text(label).fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.75f, 1.0f))]
        + hSlot().fill(0.65f).vCenter()[controlWidget];
}

Ref<Engivix::UI::SWidget> SWidgetDetailsView::CreateTextInput(const std::string& attrKey, const std::string& defaultVal) {
    std::string currentVal = (m_SelectedNode && m_SelectedNode->attributes.contains(attrKey))
        ? m_SelectedNode->attributes[attrKey]
        : defaultVal;

    auto edit = SNew(SEditableText)
        .text(currentVal)
        .onTextCommitted([this, attrKey](const std::string& text) {
            if (m_SelectedNode) {
                m_SelectedNode->attributes[attrKey] = text;
                if (m_OnPropertyChanged) m_OnPropertyChanged();
            }
        });
    edit->hFill();

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.95f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.25f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 3)
        .heightOverride(24.0f)
        [edit].widget;
}

static std::string CleanFloatString(const std::string& str) {
    try {
        size_t idx = 0;
        float val = std::stof(str, &idx);
        if (idx == str.size() || (idx > 0 && str.find('.') != std::string::npos)) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%.2f", val);
            std::string s(buf);
            while (s.size() > 1 && s.find('.') != std::string::npos && (s.back() == '0' || s.back() == '.')) {
                bool wasDot = (s.back() == '.');
                s.pop_back();
                if (wasDot) break;
            }
            return s;
        }
    } catch (...) {}
    return str;
}

Ref<Engivix::UI::SWidget> SWidgetDetailsView::CreateNumberInput(const std::string& attrKey, const std::string& defaultVal, float step) {
    std::string currentVal = (m_SelectedNode && m_SelectedNode->attributes.contains(attrKey))
        ? CleanFloatString(m_SelectedNode->attributes[attrKey])
        : CleanFloatString(defaultVal);

    auto edit = SNew(SEditableText)
        .text(currentVal)
        .onTextCommitted([this, attrKey](const std::string& text) {
            if (m_SelectedNode) {
                m_SelectedNode->attributes[attrKey] = CleanFloatString(text);
                if (m_OnPropertyChanged) m_OnPropertyChanged();
            }
        });
    edit->hFill();

    return SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.95f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.25f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 3)
        .heightOverride(24.0f)
        [edit].widget;
}

void SWidgetDetailsView::BuildIdentitySection() {
    if (!m_SelectedNode) return;

    // Name & Type badge
    auto nameEdit = SNew(SEditableText)
        .text(m_SelectedNode->label)
        .onTextCommitted([this](const std::string& text) {
            if (m_SelectedNode) {
                m_SelectedNode->label = text;
                if (m_Editor && m_Editor->GetState().UIWidgetTree) {
                    m_Editor->GetState().UIWidgetTree->invalidateVisibleNodesCache();
                }
                if (m_OnPropertyChanged) m_OnPropertyChanged();
            }
        });
    nameEdit->hFill();

    auto nameBox = SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.95f))
        .borderColor(glm::vec4(0.0f, 0.65f, 1.0f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 3)
        .heightOverride(26.0f)
        [nameEdit.widget];

    auto typeBadge = SNew(SBorder)
        .backgroundColor(glm::vec4(0.12f, 0.22f, 0.35f, 1.0f))
        .cornerRadius(3.0f)
        .padding(6, 2)
        [
            SNew(STextBlock).text(m_SelectedNode->id).bold().fontSize(10).color(glm::vec4(0.0f, 0.75f, 1.0f, 1.0f)).widget
        ];

    *m_Container << vSlot().autoHeight()[
        SNew(SHorizontalBox).spacing(6)
        + hSlot().fill().vCenter()[nameBox.widget]
        + hSlot().autoWidth().vCenter()[typeBadge.widget]
    ];
    *m_Container << vSlot().autoHeight().padding(0, 4)[SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f)).widget];
}

void SWidgetDetailsView::BuildSlotSection() {
    if (!m_SelectedNode || m_SelectedNode->id == "CanvasRoot") return;

    auto parent = m_SelectedNode->parent.lock();
    bool isCanvasChild = (!parent || parent->id == "CanvasRoot" || parent->id == "SConstraintCanvas");
    bool isVBoxChild = (parent && parent->id == "SVerticalBox");
    bool isHBoxChild = (parent && parent->id == "SHorizontalBox");

    if (isCanvasChild) {
        *m_Container << vSlot().autoHeight()[CreateSectionHeader("Slot (Canvas Panel Slot)", "aspect-ratio")];

        // Anchors button
        std::string currentPreset = m_SelectedNode->attributes.contains("Anchor") ? m_SelectedNode->attributes["Anchor"] : "TopLeft";
        auto anchorBtn = SNew(SButton)
            .style(editor::EditorStyles::FlatButton())
            .padding(8, 4);

        auto anchorBtnContent = SNew(SHorizontalBox).spacing(6)
            + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("filter-center-focus").iconSize(13).color(glm::vec4(1.0f, 0.85f, 0.15f, 1.0f))]
            + hSlot().fill().vCenter()[SNew(STextBlock).text("Preset: " + currentPreset).fontSize(11)]
            + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("arrow-drop-down").iconSize(14)];
        anchorBtn[anchorBtnContent.widget];

        auto anchorBtnPtr = anchorBtn.widget;
        anchorBtn->onClicked([this, anchorBtnPtr]() {
            glm::vec2 pos = anchorBtnPtr->getGeometry().absolutePosition();
            pos.y += anchorBtnPtr->getGeometry().size().y + 4.0f;

            auto picker = SNew(SAnchorPresetPicker).widget;
            picker->SetOnPresetSelected([this](EAnchorPreset preset, const Engivix::UI::FAnchor& anchor, bool bSetAlignment, bool bZeroOffsets) {
                if (m_SelectedNode) {
                    m_SelectedNode->attributes["Anchor"] = SAnchorPresetPicker::GetPresetName(preset);
                    m_SelectedNode->attributes["AnchorMinX"] = std::to_string(anchor.min.x);
                    m_SelectedNode->attributes["AnchorMinY"] = std::to_string(anchor.min.y);
                    m_SelectedNode->attributes["AnchorMaxX"] = std::to_string(anchor.max.x);
                    m_SelectedNode->attributes["AnchorMaxY"] = std::to_string(anchor.max.y);

                    if (bSetAlignment) {
                        auto align = SAnchorPresetPicker::GetDefaultAlignmentForPreset(preset);
                        m_SelectedNode->attributes["AlignmentX"] = std::to_string(align.x);
                        m_SelectedNode->attributes["AlignmentY"] = std::to_string(align.y);
                    }
                    if (bZeroOffsets) {
                        m_SelectedNode->attributes["OffsetX"] = "0";
                        m_SelectedNode->attributes["OffsetY"] = "0";
                    }

                    PopupManager::get().dismissOpenPopups();
                    RefreshProperties();
                    if (m_OnPropertyChanged) m_OnPropertyChanged();
                }
            });

            PopupManager::get().addPopup(picker).anchorPoint(pos);
        });

        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Anchors", anchorBtn.widget)];

        // Offsets & Size
        auto posX = CreateNumberInput("OffsetX", "0");
        auto posY = CreateNumberInput("OffsetY", "0");
        auto posRow = SNew(SHorizontalBox).spacing(4)
            + hSlot().fill()[posX]
            + hSlot().fill()[posY];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Position (X, Y)", posRow.widget)];

        auto sizeX = CreateNumberInput("SizeX", "100");
        auto sizeY = CreateNumberInput("SizeY", "30");
        auto sizeRow = SNew(SHorizontalBox).spacing(4)
            + hSlot().fill()[sizeX]
            + hSlot().fill()[sizeY];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Size (X, Y)", sizeRow.widget)];

        // Alignment
        auto alignX = CreateNumberInput("AlignmentX", "0");
        auto alignY = CreateNumberInput("AlignmentY", "0");
        auto alignRow = SNew(SHorizontalBox).spacing(4)
            + hSlot().fill()[alignX]
            + hSlot().fill()[alignY];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Alignment (X, Y)", alignRow.widget)];

        // Z-Order
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Z-Order", CreateNumberInput("ZOrder", "0"))];
        *m_Container << vSlot().autoHeight().padding(0, 4)[SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f))];
    }
    else if (isVBoxChild || isHBoxChild) {
        std::string slotTitle = isVBoxChild ? "Slot (Vertical Box Slot)" : "Slot (Horizontal Box Slot)";
        std::string iconName = isVBoxChild ? "view-headline" : "view-column";
        *m_Container << vSlot().autoHeight()[CreateSectionHeader(slotTitle, iconName)];

        // 1. Padding
        auto padL = CreateNumberInput("PaddingL", "4");
        auto padT = CreateNumberInput("PaddingT", "2");
        auto padR = CreateNumberInput("PaddingR", "4");
        auto padB = CreateNumberInput("PaddingB", "2");
        auto padRow = SNew(SHorizontalBox).spacing(4)
            + hSlot().fill()[padL]
            + hSlot().fill()[padT]
            + hSlot().fill()[padR]
            + hSlot().fill()[padB];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Padding (L,T,R,B)", padRow.widget)];

        // 2. Size Rule: Auto vs Fill
        std::string sizeRule = m_SelectedNode->attributes.contains("SizeRule") ? m_SelectedNode->attributes["SizeRule"] : "Auto";
        auto sizeRuleBox = SNew(SHorizontalBox).spacing(4);
        
        auto btnAuto = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(8, 4);
        btnAuto[SNew(STextBlock).text("Auto").fontSize(10).color(sizeRule == "Auto" ? glm::vec4(0.0f, 0.75f, 1.0f, 1.0f) : glm::vec4(0.8f))];
        btnAuto->onClicked([this]() {
            if (m_SelectedNode) {
                m_SelectedNode->attributes["SizeRule"] = "Auto";
                RefreshProperties();
                if (m_OnPropertyChanged) m_OnPropertyChanged();
            }
        });

        auto btnFill = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(8, 4);
        btnFill[SNew(STextBlock).text("Fill").fontSize(10).color(sizeRule == "Fill" ? glm::vec4(0.0f, 0.75f, 1.0f, 1.0f) : glm::vec4(0.8f))];
        btnFill->onClicked([this]() {
            if (m_SelectedNode) {
                m_SelectedNode->attributes["SizeRule"] = "Fill";
                RefreshProperties();
                if (m_OnPropertyChanged) m_OnPropertyChanged();
            }
        });

        sizeRuleBox + hSlot().fill()[btnAuto.widget] + hSlot().fill()[btnFill.widget];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Size", sizeRuleBox.widget)];

        // 3. Horizontal Alignment: Left, Center, Right, Fill
        std::string hAlign = m_SelectedNode->attributes.contains("HAlign") ? m_SelectedNode->attributes["HAlign"] : "Fill";
        auto hAlignBox = SNew(SHorizontalBox).spacing(2);
        const char* hNames[] = { "Left", "Center", "Right", "Fill" };
        const char* hIcons[] = { "format-align-left", "format-align-center", "format-align-right", "format-align-justify" };
        for (int i = 0; i < 4; ++i) {
            std::string name = hNames[i];
            bool active = (hAlign == name);
            auto btn = SNew(SButton)
                .style(editor::EditorStyles::FlatButton())
                .padding(4, 4)
                .tooltip(name);
            btn[Engivix::UI::Icon(hIcons[i]).iconSize(14).color(active ? glm::vec4(0.0f, 0.75f, 1.0f, 1.0f) : glm::vec4(0.6f, 0.6f, 0.65f, 0.8f))];
            btn->onClicked([this, name]() {
                if (m_SelectedNode) {
                    m_SelectedNode->attributes["HAlign"] = name;
                    RefreshProperties();
                    if (m_OnPropertyChanged) m_OnPropertyChanged();
                }
            });
            hAlignBox + hSlot().fill()[btn.widget];
        }
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Horizontal Alignment", hAlignBox.widget)];

        // 4. Vertical Alignment: Top, Center, Bottom, Fill
        std::string vAlign = m_SelectedNode->attributes.contains("VAlign") ? m_SelectedNode->attributes["VAlign"] : (isVBoxChild ? "Top" : "Fill");
        auto vAlignBox = SNew(SHorizontalBox).spacing(2);
        const char* vNames[] = { "Top", "Center", "Bottom", "Fill" };
        const char* vIcons[] = { "vertical-align-top", "vertical-align-center", "vertical-align-bottom", "format-line-spacing" };
        for (int i = 0; i < 4; ++i) {
            std::string name = vNames[i];
            bool active = (vAlign == name);
            auto btn = SNew(SButton)
                .style(editor::EditorStyles::FlatButton())
                .padding(4, 4)
                .tooltip(name);
            btn[Engivix::UI::Icon(vIcons[i]).iconSize(14).color(active ? glm::vec4(0.0f, 0.75f, 1.0f, 1.0f) : glm::vec4(0.6f, 0.6f, 0.65f, 0.8f))];
            btn->onClicked([this, name]() {
                if (m_SelectedNode) {
                    m_SelectedNode->attributes["VAlign"] = name;
                    RefreshProperties();
                    if (m_OnPropertyChanged) m_OnPropertyChanged();
                }
            });
            vAlignBox + hSlot().fill()[btn.widget];
        }
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Vertical Alignment", vAlignBox.widget)];

        // 5. Dimension
        if (isVBoxChild) {
            auto sizeY = CreateNumberInput("SizeY", "36");
            *m_Container << vSlot().autoHeight()[CreatePropertyRow("Height", sizeY)];
        } else {
            auto sizeX = CreateNumberInput("SizeX", "100");
            *m_Container << vSlot().autoHeight()[CreatePropertyRow("Width", sizeX)];
        }

        *m_Container << vSlot().autoHeight().padding(0, 4)[SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f))];
    }
}

void SWidgetDetailsView::BuildAppearanceSection() {
    if (!m_SelectedNode) return;

    *m_Container << vSlot().autoHeight()[CreateSectionHeader("Appearance", "palette")];

    // Label / Text for applicable widgets
    if (m_SelectedNode->id == "STextBlock" || m_SelectedNode->id == "SButton") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Text / Content", CreateTextInput("Text", m_SelectedNode->label))];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Font Size", CreateNumberInput("FontSize", "14"))];
    }

    if (m_SelectedNode->id == "SImage") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Image Texture", CreateTextInput("TexturePath", "Textures/UI/Icon.png"))];
    }

    // Color preview swatch + hex input
    auto colorSwatch = SNew(SBorder)
        .backgroundColor(glm::vec4(1.0f, 1.0f, 1.0f, 1.0f))
        .borderColor(glm::vec4(0.3f, 0.3f, 0.3f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .widthOverride(24.0f)
        .heightOverride(22.0f);

    auto colorInput = CreateTextInput("Color", "#FFFFFFFF");
    auto colorRow = SNew(SHorizontalBox).spacing(6)
        + hSlot().autoWidth().vCenter()[colorSwatch.widget]
        + hSlot().fill().vCenter()[colorInput];
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Color & Opacity", colorRow.widget)];

    // Visibility Dropdown
    auto visCombo = SNew(SComboBox);
    visCombo->addItem("Visible");
    visCombo->addItem("Collapsed");
    visCombo->addItem("Hidden");
    visCombo->addItem("HitTestInvisible");
    visCombo->selectIndex(0);
    visCombo->onSelectionChanged([this](int idx, const FComboBoxItem& item) {
        if (m_SelectedNode) {
            m_SelectedNode->attributes["Visibility"] = item.label;
            if (m_OnPropertyChanged) m_OnPropertyChanged();
        }
    });
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Visibility", visCombo.widget)];

    *m_Container << vSlot().autoHeight().padding(0, 4)[SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f))];
}

void SWidgetDetailsView::BuildRenderTransformSection() {
    if (!m_SelectedNode) return;

    *m_Container << vSlot().autoHeight()[CreateSectionHeader("Render Transform", "transform")];

    auto transX = CreateNumberInput("TransX", "0");
    auto transY = CreateNumberInput("TransY", "0");
    auto transRow = SNew(SHorizontalBox).spacing(4)
        + hSlot().fill()[transX]
        + hSlot().fill()[transY];
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Translation", transRow.widget)];

    auto scaleX = CreateNumberInput("ScaleX", "1");
    auto scaleY = CreateNumberInput("ScaleY", "1");
    auto scaleRow = SNew(SHorizontalBox).spacing(4)
        + hSlot().fill()[scaleX]
        + hSlot().fill()[scaleY];
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Scale", scaleRow.widget)];

    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Angle (Deg)", CreateNumberInput("Angle", "0"))];
    *m_Container << vSlot().autoHeight().padding(0, 4)[SNew(SBorder).heightOverride(1.0f).backgroundColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f))];
}

void SWidgetDetailsView::BuildEventsSection() {
    if (!m_SelectedNode) return;

    *m_Container << vSlot().autoHeight()[CreateSectionHeader("Events & Specifics", "flash-on")];

    if (m_SelectedNode->id == "SButton") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Button Text", CreateTextInput("Label", m_SelectedNode->label))];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("On Click Function", CreateTextInput("OnClickFuncName", ""))];
    }
    else if (m_SelectedNode->id == "STextBlock") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Text Content", CreateTextInput("Label", m_SelectedNode->label))];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Bind Data Path", CreateTextInput("BindPath", ""))];
    }
    else if (m_SelectedNode->id == "SProgressBar") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Percent (0..1)", CreateNumberInput("Percent", "0.55", 0.05f))];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Bind Data Path", CreateTextInput("BindPath", ""))];
    }
    else if (m_SelectedNode->id == "SImage") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Texture Asset", CreateTextInput("TexturePath", ""))];
    }
    else if (m_SelectedNode->id == "SInputGlyph") {
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Action Name", CreateTextInput("ActionName", "Interact"))];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Controller Type", CreateTextInput("Device", "Xbox"))];
        *m_Container << vSlot().autoHeight()[CreatePropertyRow("Button Glyph", CreateTextInput("ButtonGlyph", "A"))];
    }
}

void SWidgetDetailsView::BuildCanvasRootSection() {
    *m_Container << vSlot().autoHeight()[CreateSectionHeader("Canvas Panel (Root)", "aspect-ratio")];

    // Info Card
    auto infoCard = SNew(SBorder)
        .backgroundColor(glm::vec4(0.10f, 0.12f, 0.15f, 0.95f))
        .borderColor(glm::vec4(0.18f, 0.35f, 0.55f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(4.0f)
        .padding(8, 6)
        [
            SNew(SVerticalBox).spacing(4)
            + vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("info").iconSize(14).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))]
                + hSlot().fill().vCenter()[SNew(STextBlock).text("Root Viewport Canvas").bold().fontSize(11).color(glm::vec4(0.9f, 0.95f, 1.0f, 1.0f))]
            ]
            + vSlot().autoHeight()[
                SNew(STextBlock).text("Freeform 2D layout area with resolution-independent anchoring, 8-handle gizmos, and safe zones.")
                    .fontSize(10).color(glm::vec4(0.6f, 0.65f, 0.75f, 1.0f)).autoWrap(true)
            ]
        ];
    *m_Container << vSlot().autoHeight().padding(0, 4)[infoCard.widget];

    // Canvas Properties
    *m_Container << vSlot().autoHeight()[CreateSectionHeader("Canvas Settings", "tune")];

    auto resDisplay = SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.95f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.25f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 4)
        [
            SNew(STextBlock).text("1920 x 1080 (16:9 Full HD)").fontSize(11).color(glm::vec4(0.0f, 0.75f, 1.0f, 1.0f))
        ];
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Resolution", resDisplay.widget)];

    auto zOrderInfo = SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.95f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.25f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 4)
        [
            SNew(STextBlock).text("Hierarchy Order (Top-Down)").fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.75f, 1.0f))
        ];
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Z-Order Sorting", zOrderInfo.widget)];

    auto safeZoneInfo = SNew(SBorder)
        .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.95f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.25f, 0.7f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f)
        .padding(6, 4)
        [
            SNew(STextBlock).text("Action 90% | Title 80% (SMPTE)").fontSize(11).color(glm::vec4(0.85f, 0.75f, 0.2f, 1.0f))
        ];
    *m_Container << vSlot().autoHeight()[CreatePropertyRow("Safe Zones", safeZoneInfo.widget)];
}

void SWidgetDetailsView::RefreshProperties() {
    if (!m_Container) return;
    m_Container->clearSlots();

    if (!m_SelectedNode) {
        auto emptyPrompt = SNew(SVerticalBox).spacing(8)
            + vSlot().autoHeight().hCenter()[Engivix::UI::Icon("touch-app").iconSize(32).color(glm::vec4(0.35f, 0.35f, 0.40f, 1.0f))]
            + vSlot().autoHeight().hCenter()[SNew(STextBlock).text("Select a widget in Designer or Hierarchy").color(glm::vec4(0.45f, 0.45f, 0.50f, 1.0f)).fontSize(11)];
        *m_Container << vSlot().autoHeight().padding(0, 20)[emptyPrompt.widget];
        return;
    }

    if (m_SelectedNode->id == "CanvasRoot") {
        BuildCanvasRootSection();
        return;
    }

    BuildIdentitySection();
    BuildSlotSection();
    BuildAppearanceSection();
    BuildRenderTransformSection();
    BuildEventsSection();
}

} // namespace Engivix
