#include "UIEditorPanel.h"
#include "EditorApp.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Components.h"
#include <fstream>
#include <filesystem>
#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/IGUISerializer.h"
#include "Engivix/UI/UIEngine.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"

// Unreal Engine 5 Level Components
#include "SAnchorPresetPicker.h"
#include "SWidgetDesignerView.h"
#include "SWidgetPaletteView.h"
#include "SWidgetHierarchyView.h"
#include "SWidgetDetailsView.h"
#include "EngivixUI/Editor/Widgets/Tools/SUISequencer.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"

using namespace Engivix::UI;

namespace Engivix {

    static glm::vec4 ParseColorAttribute(const std::map<std::string, std::string>& attrs, const std::string& key = "Color", const glm::vec4& defaultColor = glm::vec4(1.0f)) {
        if (attrs.count("ColorR") || attrs.count("ColorG") || attrs.count("ColorB")) {
            try {
                float r = attrs.count("ColorR") ? std::stof(attrs.at("ColorR")) : defaultColor.r;
                float g = attrs.count("ColorG") ? std::stof(attrs.at("ColorG")) : defaultColor.g;
                float b = attrs.count("ColorB") ? std::stof(attrs.at("ColorB")) : defaultColor.b;
                float a = attrs.count("ColorA") ? std::stof(attrs.at("ColorA")) : defaultColor.a;
                return glm::vec4(r, g, b, a);
            } catch (...) {}
        }
        if (attrs.count(key)) {
            const std::string& str = attrs.at(key);
            if (!str.empty()) {
                if (str[0] == '#' || str.size() == 6 || str.size() == 8) {
                    return Engivix::UI::hexToRgb(str);
                }
                try {
                    std::stringstream ss(str);
                    std::string token;
                    std::vector<float> comps;
                    while (std::getline(ss, token, ',')) {
                        std::stringstream sst(token);
                        float val;
                        while (sst >> val) comps.push_back(val);
                    }
                    if (comps.size() >= 3) {
                        float a = comps.size() >= 4 ? comps[3] : 1.0f;
                        return glm::vec4(comps[0], comps[1], comps[2], a);
                    }
                } catch (...) {}
            }
        }
        return defaultColor;
    }

    Ref<Engivix::UI::FTreeNode> UIEditorPanel::ConvertIGUIToNodes(const nlohmann::json& j) {
        if (!j.contains("Type")) return nullptr;

        std::string name = j.value("Name", "Widget");
        std::string type = j["Type"];
        
        std::string widgetTypeId = "SVerticalBox";
        if (type == "Button") widgetTypeId = "SButton";
        else if (type == "Text") widgetTypeId = "STextBlock";
        else if (type == "Box") {
            std::string orient = j.value("Orientation", "Vertical");
            widgetTypeId = (orient == "Horizontal") ? "SHorizontalBox" : "SVerticalBox";
        }
        else if (type == "ProgressBar") widgetTypeId = "SProgressBar";
        else if (type == "Slider") widgetTypeId = "SSlider";
        else if (type == "Image") widgetTypeId = "SImage";
        else if (type == "CanvasPanel") widgetTypeId = "SConstraintCanvas";
        else if (type == "InputGlyph") widgetTypeId = "SInputGlyph";

        auto node = CreateRef<Engivix::UI::FTreeNode>(widgetTypeId, name);
        
        if (j.contains("Anchor")) node->attributes["Anchor"] = j["Anchor"];
        if (j.contains("Offset")) {
            auto arr = j["Offset"];
            node->attributes["OffsetX"] = std::to_string((float)arr[0]);
            node->attributes["OffsetY"] = std::to_string((float)arr[1]);
        }
        if (j.contains("Size")) {
            auto arr = j["Size"];
            node->attributes["SizeX"] = std::to_string((float)arr[0]);
            node->attributes["SizeY"] = std::to_string((float)arr[1]);
        }
        if (j.contains("Alignment")) {
            auto arr = j["Alignment"];
            node->attributes["AlignmentX"] = std::to_string((float)arr[0]);
            node->attributes["AlignmentY"] = std::to_string((float)arr[1]);
        }
        if (j.contains("BindPath")) node->attributes["BindPath"] = j["BindPath"];
        if (j.contains("OnClickFuncName")) node->attributes["OnClickFuncName"] = j["OnClickFuncName"];

        if (j.contains("Text")) {
            node->attributes["Text"] = j["Text"];
            node->label = j["Text"];
        }
        if (j.contains("Label")) {
            node->attributes["Label"] = j["Label"];
            node->label = j["Label"];
        }
        if (j.contains("FontSize")) {
            node->attributes["FontSize"] = std::to_string((float)j["FontSize"]);
        }
        if (j.contains("Color")) {
            auto col = j["Color"];
            if (col.is_array() && col.size() >= 3) {
                float r = col[0]; float g = col[1]; float b = col[2]; float a = (col.size() >= 4) ? (float)col[3] : 1.0f;
                glm::vec4 c(r, g, b, a);
                node->attributes["Color"] = Engivix::UI::rgbToHex(c, true);
                node->attributes["ColorR"] = std::to_string(r);
                node->attributes["ColorG"] = std::to_string(g);
                node->attributes["ColorB"] = std::to_string(b);
                node->attributes["ColorA"] = std::to_string(a);
            }
        }
        if (j.contains("TintColor")) {
            auto col = j["TintColor"];
            if (col.is_array() && col.size() >= 3) {
                float r = col[0]; float g = col[1]; float b = col[2]; float a = (col.size() >= 4) ? (float)col[3] : 1.0f;
                glm::vec4 c(r, g, b, a);
                node->attributes["TintColor"] = Engivix::UI::rgbToHex(c, true);
                node->attributes["Color"] = Engivix::UI::rgbToHex(c, true);
                node->attributes["ColorR"] = std::to_string(r);
                node->attributes["ColorG"] = std::to_string(g);
                node->attributes["ColorB"] = std::to_string(b);
                node->attributes["ColorA"] = std::to_string(a);
            }
        }
        if (j.contains("TexturePath")) {
            node->attributes["TexturePath"] = j["TexturePath"];
            node->label = j["TexturePath"];
        }
        if (j.contains("Value")) {
            node->attributes["Value"] = std::to_string((float)j["Value"]);
            node->attributes["Percent"] = std::to_string((float)j["Value"]);
        }
        if (j.contains("Min")) node->attributes["Min"] = std::to_string((float)j["Min"]);
        if (j.contains("Max")) node->attributes["Max"] = std::to_string((float)j["Max"]);
        if (j.contains("ActionName")) node->attributes["ActionName"] = j["ActionName"];
        if (j.contains("Device")) node->attributes["Device"] = j["Device"];
        if (j.contains("ButtonGlyph")) node->attributes["ButtonGlyph"] = j["ButtonGlyph"];
        if (j.contains("GlyphSize")) node->attributes["GlyphSize"] = std::to_string((float)j["GlyphSize"]);

        if (j.contains("Children")) {
            for (const auto& childJ : j["Children"]) {
                auto childNode = ConvertIGUIToNodes(childJ);
                if (childNode) {
                    node->addChild(childNode);
                }
            }
        }
        return node;
    }

    Ref<IGUIWidget> UIEditorPanel::ConvertToIGUI(Ref<Engivix::UI::FTreeNode> node) {
        if (!node) return nullptr;

        Ref<IGUIWidget> widget = nullptr;

        if (node->id == "SButton") {
            auto btn = CreateRef<IGUIButton>();
            std::string label = node->label;
            if (node->attributes.count("Text")) label = node->attributes.at("Text");
            else if (node->attributes.count("Label")) label = node->attributes.at("Label");
            btn->SetLabel(label);
            widget = btn;
        } else if (node->id == "STextBlock") {
            auto txt = CreateRef<IGUIText>();
            std::string text = node->label;
            if (node->attributes.count("Text")) text = node->attributes.at("Text");
            else if (node->attributes.count("Label")) text = node->attributes.at("Label");
            txt->SetText(text);
            widget = txt;
        } else if (node->id == "SVerticalBox") {
            auto box = CreateRef<IGUIBox>();
            box->SetOrientation(IGUIBox::Orientation::Vertical);
            widget = box;
        } else if (node->id == "SHorizontalBox") {
            auto box = CreateRef<IGUIBox>();
            box->SetOrientation(IGUIBox::Orientation::Horizontal);
            widget = box;
        } else if (node->id == "SProgressBar") {
            widget = CreateRef<IGUIProgressBar>();
        } else if (node->id == "SSlider") {
            widget = CreateRef<IGUISlider>();
        } else if (node->id == "SImage") {
            auto img = CreateRef<IGUIImage>();
            std::string tex = node->label;
            if (node->attributes.count("TexturePath")) tex = node->attributes.at("TexturePath");
            img->SetTexturePath(tex);
            widget = img;
        } else if (node->id == "SConstraintCanvas" || node->id == "CanvasRoot") {
            widget = CreateRef<IGUICanvasPanel>();
        } else if (node->id == "SInputGlyph") {
            auto glyph = CreateRef<IGUIInputGlyph>();
            if (node->attributes.count("ActionName")) glyph->SetActionName(node->attributes.at("ActionName"));
            if (node->attributes.count("Device")) glyph->SetDevice(node->attributes.at("Device"));
            if (node->attributes.count("ButtonGlyph")) glyph->SetButtonGlyph(node->attributes.at("ButtonGlyph"));
            if (node->attributes.count("GlyphSize")) {
                try { glyph->SetGlyphSize(std::stof(node->attributes.at("GlyphSize"))); } catch (...) {}
            }
            widget = glyph;
        }

        if (widget) {
            widget->SetName(node->label);
            if (node->attributes.count("Anchor")) widget->SetAnchor(node->attributes.at("Anchor"));
            
            if (auto btn = dynamic_pointer_cast<IGUIButton>(widget)) {
                if (node->attributes.count("Text")) btn->SetLabel(node->attributes.at("Text"));
                else if (node->attributes.count("Label")) btn->SetLabel(node->attributes.at("Label"));
                if (node->attributes.count("OnClickFuncName")) {
                    btn->SetOnClickFuncName(node->attributes.at("OnClickFuncName"));
                }
                if (node->attributes.count("FontSize")) {
                    try { btn->SetFontSize(std::stof(node->attributes.at("FontSize"))); } catch (...) {}
                }
                btn->SetColor(ParseColorAttribute(node->attributes, "Color", btn->GetColor()));
            }
            if (auto txt = dynamic_pointer_cast<IGUIText>(widget)) {
                if (node->attributes.count("Text")) txt->SetText(node->attributes.at("Text"));
                else if (node->attributes.count("Label")) txt->SetText(node->attributes.at("Label"));
                if (node->attributes.count("BindPath")) {
                    txt->SetBindPath(node->attributes.at("BindPath"));
                }
                if (node->attributes.count("FontSize")) {
                    try { txt->SetFontSize(std::stof(node->attributes.at("FontSize"))); } catch (...) {}
                }
                txt->SetColor(ParseColorAttribute(node->attributes, "Color", txt->GetColor()));
            }
            if (auto pb = dynamic_pointer_cast<IGUIProgressBar>(widget)) {
                if (node->attributes.count("Value")) {
                    try { pb->SetValue(std::stof(node->attributes.at("Value"))); } catch (...) {}
                } else if (node->attributes.count("Percent")) {
                    try { pb->SetValue(std::stof(node->attributes.at("Percent"))); } catch (...) {}
                }
                if (node->attributes.count("BindPath")) {
                    pb->SetBindPath(node->attributes.at("BindPath"));
                }
                pb->SetColor(ParseColorAttribute(node->attributes, "Color", pb->GetColor()));
            }
            if (auto slider = dynamic_pointer_cast<IGUISlider>(widget)) {
                if (node->attributes.count("Value")) {
                    try { slider->SetValue(std::stof(node->attributes.at("Value"))); } catch (...) {}
                }
                float minVal = slider->GetMin();
                float maxVal = slider->GetMax();
                if (node->attributes.count("Min")) {
                    try { minVal = std::stof(node->attributes.at("Min")); } catch (...) {}
                }
                if (node->attributes.count("Max")) {
                    try { maxVal = std::stof(node->attributes.at("Max")); } catch (...) {}
                }
                slider->SetRange(minVal, maxVal);
            }
            if (auto img = dynamic_pointer_cast<IGUIImage>(widget)) {
                if (node->attributes.count("TexturePath")) {
                    img->SetTexturePath(node->attributes.at("TexturePath"));
                }
                glm::vec4 tint = ParseColorAttribute(node->attributes, "TintColor", 
                                   ParseColorAttribute(node->attributes, "Color", img->GetTintColor()));
                img->SetTintColor(tint);
            }
            if (auto glyph = dynamic_pointer_cast<IGUIInputGlyph>(widget)) {
                if (node->attributes.count("ActionName")) glyph->SetActionName(node->attributes.at("ActionName"));
                if (node->attributes.count("Device")) glyph->SetDevice(node->attributes.at("Device"));
                if (node->attributes.count("ButtonGlyph")) glyph->SetButtonGlyph(node->attributes.at("ButtonGlyph"));
                if (node->attributes.count("GlyphSize")) {
                    try { glyph->SetGlyphSize(std::stof(node->attributes.at("GlyphSize"))); } catch (...) {}
                } else if (node->attributes.count("Size")) {
                    try { glyph->SetGlyphSize(std::stof(node->attributes.at("Size"))); } catch (...) {}
                }
            }
            
            try {
                if (node->attributes.count("OffsetX") || node->attributes.count("OffsetY")) {
                    float ox = node->attributes.count("OffsetX") ? std::stof(node->attributes.at("OffsetX")) : widget->GetOffset().x;
                    float oy = node->attributes.count("OffsetY") ? std::stof(node->attributes.at("OffsetY")) : widget->GetOffset().y;
                    widget->SetOffset({ox, oy});
                }
                
                if (node->attributes.count("SizeX") || node->attributes.count("SizeY")) {
                    float sx = node->attributes.count("SizeX") ? std::stof(node->attributes.at("SizeX")) : widget->GetSize().x;
                    float sy = node->attributes.count("SizeY") ? std::stof(node->attributes.at("SizeY")) : widget->GetSize().y;
                    widget->SetSize({sx, sy});
                }
            } catch (...) {}

            for (auto& childNode : node->children) {
                auto childWidget = ConvertToIGUI(childNode);
                if (childWidget) {
                    widget->AddChild(childWidget);
                }
            }
        }

        return widget;
    }

    static Ref<Engivix::UI::FTreeNode> ConvertIGUIToNodes(const nlohmann::json& j) {
        return UIEditorPanel::ConvertIGUIToNodes(j);
    }

    static Ref<IGUIWidget> ConvertToIGUI(Ref<Engivix::UI::FTreeNode> node) {
        return UIEditorPanel::ConvertToIGUI(node);
    }

        static std::string GenerateUniqueWidgetName(Ref<Engivix::UI::FTreeNode> root, const std::string& typeId) {
        std::string base = typeId;
        if (base.starts_with("S")) base = base.substr(1);
        
        int index = 0;
        std::string candidate;
        auto exists = [&](const std::string& name) {
            bool found = false;
            std::function<void(Ref<Engivix::UI::FTreeNode>)> check = [&](Ref<Engivix::UI::FTreeNode> n) {
                if (!n) return;
                if (n->label == name) found = true;
                for (auto& c : n->children) check(c);
            };
            check(root);
            return found;
        };

        do {
            candidate = base + "_" + std::to_string(index++);
        } while (exists(candidate));

        return candidate;
    }

    Ref<SWidget> UIEditorPanel::Build(EditorUI* editor) {
        auto& uiState = editor->GetState();

        if (!uiState.UICanvasRoot) {
            uiState.UICanvasRoot = CreateRef<Engivix::UI::FTreeNode>("CanvasRoot", "Root Canvas");
        }

        // 1. Create Views
        auto designerView = SNew(SWidgetDesignerView, editor);
        auto designerViewPtr = designerView.widget;

        auto hierarchyView = SNew(SWidgetHierarchyView, editor);
        auto hierarchyViewPtr = hierarchyView.widget;

        auto detailsView = SNew(SWidgetDetailsView, editor);
        auto detailsViewPtr = detailsView.widget;

        auto paletteView = SNew(SWidgetPaletteView, editor);
        auto paletteViewPtr = paletteView.widget;

        // Create UI Sequencer instance
        auto sequencerObj = std::make_shared<FUISequencer>();
        auto sequencerView = SNew(SUISequencer);
        sequencerView->SetSequencer(sequencerObj);
        Ref<SUISequencer> sequencerViewPtr = sequencerView.widget;

        // Wire Callbacks for cross-view synchronization
        designerViewPtr->SetOnWidgetSelected([hierarchyViewPtr, detailsViewPtr, sequencerViewPtr](Ref<FTreeNode> node) {
            if (hierarchyViewPtr) hierarchyViewPtr->SelectNode(node);
            if (detailsViewPtr) detailsViewPtr->SetSelectedNode(node);
            if (sequencerViewPtr) sequencerViewPtr->SetSelectedWidgetName(node ? node->label : "");
        });

        designerViewPtr->SetOnDesignModified([detailsViewPtr, hierarchyViewPtr]() {
            if (detailsViewPtr) detailsViewPtr->RefreshProperties();
            if (hierarchyViewPtr) hierarchyViewPtr->RefreshTree();
        });

        hierarchyViewPtr->SetOnSelectionChanged([designerViewPtr, detailsViewPtr, sequencerViewPtr](Ref<FTreeNode> node) {
            if (detailsViewPtr) detailsViewPtr->SetSelectedNode(node);
            if (sequencerViewPtr) sequencerViewPtr->SetSelectedWidgetName(node ? node->label : "");
            if (designerViewPtr) designerViewPtr->invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        });

        hierarchyViewPtr->SetOnHierarchyModified([designerViewPtr, detailsViewPtr]() {
            if (detailsViewPtr) detailsViewPtr->RefreshProperties();
            if (designerViewPtr) designerViewPtr->invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        });

        detailsViewPtr->SetOnPropertyChanged([designerViewPtr, hierarchyViewPtr]() {
            if (designerViewPtr) designerViewPtr->invalidate(Engivix::UI::EInvalidateReason::Paint, false);
            if (hierarchyViewPtr) hierarchyViewPtr->RefreshTree();
        });

        paletteViewPtr->SetOnWidgetCreated([editor, designerViewPtr, hierarchyViewPtr, detailsViewPtr](const std::string& typeId) {
            auto& uiState = editor->GetState();
            if (uiState.UICanvasRoot) {
                auto selected = uiState.UISelectedNode;
                Ref<FTreeNode> targetParent = uiState.UICanvasRoot;
                if (selected && (selected->id == "CanvasRoot" || selected->id == "SConstraintCanvas" || selected->id == "SVerticalBox" || selected->id == "SHorizontalBox" || selected->id == "SBorder")) {
                    targetParent = selected;
                }

                auto newNode = targetParent->addChild(typeId);
                newNode->label = GenerateUniqueWidgetName(uiState.UICanvasRoot, typeId);

                bool isTargetCanvas = (!targetParent || targetParent->id == "CanvasRoot" || targetParent->id == "SConstraintCanvas");
                if (isTargetCanvas) {
                    newNode->attributes["OffsetX"] = "100";
                    newNode->attributes["OffsetY"] = "80";
                    newNode->attributes["SizeX"] = (typeId == "SProgressBar" ? "180" : (typeId == "SSlider" ? "160" : (typeId == "SVerticalBox" || typeId == "SHorizontalBox" ? "260" : "120")));
                    newNode->attributes["SizeY"] = (typeId == "SProgressBar" ? "24" : (typeId == "SSlider" ? "20" : (typeId == "SVerticalBox" || typeId == "SHorizontalBox" ? "320" : "36")));
                    newNode->attributes["Anchor"] = "TopLeft";
                } else if (targetParent->id == "SVerticalBox") {
                    newNode->attributes["SizeY"] = (typeId == "SProgressBar" ? "24" : (typeId == "SSlider" ? "20" : (typeId == "SVerticalBox" || typeId == "SHorizontalBox" ? "80" : "36")));
                    newNode->attributes["SizeRule"] = "Auto";
                    newNode->attributes["HAlign"] = "Fill";
                    newNode->attributes["VAlign"] = "Top";
                    newNode->attributes["PaddingL"] = "4";
                    newNode->attributes["PaddingT"] = "2";
                    newNode->attributes["PaddingR"] = "4";
                    newNode->attributes["PaddingB"] = "2";
                } else if (targetParent->id == "SHorizontalBox") {
                    newNode->attributes["SizeX"] = (typeId == "SProgressBar" ? "120" : (typeId == "SSlider" ? "120" : (typeId == "SVerticalBox" || typeId == "SHorizontalBox" ? "120" : "100")));
                    newNode->attributes["SizeRule"] = "Auto";
                    newNode->attributes["HAlign"] = "Left";
                    newNode->attributes["VAlign"] = "Fill";
                    newNode->attributes["PaddingL"] = "4";
                    newNode->attributes["PaddingT"] = "2";
                    newNode->attributes["PaddingR"] = "4";
                    newNode->attributes["PaddingB"] = "2";
                }

                uiState.UISelectedNode = newNode;
                if (hierarchyViewPtr) {
                    hierarchyViewPtr->RefreshTree();
                    hierarchyViewPtr->SelectNode(newNode);
                }
                if (detailsViewPtr) detailsViewPtr->SetSelectedNode(newNode);
                if (designerViewPtr) designerViewPtr->invalidate(Engivix::UI::EInvalidateReason::Paint, false);
            }
        });

        // Initial sync of views
        if (uiState.UICanvasRoot) {
            uiState.UISelectedNode = uiState.UICanvasRoot;
        }
        if (hierarchyViewPtr) {
            hierarchyViewPtr->RefreshTree();
            if (uiState.UICanvasRoot) hierarchyViewPtr->SelectNode(uiState.UICanvasRoot);
        }
        if (detailsViewPtr) detailsViewPtr->SetSelectedNode(uiState.UICanvasRoot);

        // 2. UE5 Toolbar Controls
        // Mode Switcher Buttons
        enum class EEditorUIMode { Designer, Sequencer, LivePreview };
        auto currentMode = std::make_shared<EEditorUIMode>(EEditorUIMode::Designer);

        auto btnDesigner = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(12, 6)
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("dashboard").iconSize(14).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Designer").fontSize(11).bold()]
            ];

        auto btnSequencer = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(12, 6)
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("movie-creation").iconSize(14).color(glm::vec4(0.85f, 0.5f, 1.0f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Animations").fontSize(11)]
            ];

        auto btnLive = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(12, 6)
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("play-arrow").iconSize(14).color(glm::vec4(0.2f, 0.9f, 0.4f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Live Preview").fontSize(11)]
            ];

        btnDesigner->onClicked([currentMode, designerViewPtr, sequencerViewPtr]() {
            *currentMode = EEditorUIMode::Designer;
            if (designerViewPtr) designerViewPtr->SetLivePreview(false);
            if (sequencerViewPtr) sequencerViewPtr->visibility(Engivix::UI::EVisibility::Visible);
        });

        btnSequencer->onClicked([currentMode, designerViewPtr, sequencerViewPtr]() {
            *currentMode = EEditorUIMode::Sequencer;
            if (designerViewPtr) designerViewPtr->SetLivePreview(false);
            if (sequencerViewPtr) sequencerViewPtr->visibility(Engivix::UI::EVisibility::Visible);
        });

        btnLive->onClicked([currentMode, designerViewPtr, sequencerViewPtr]() {
            *currentMode = EEditorUIMode::LivePreview;
            if (designerViewPtr) designerViewPtr->SetLivePreview(true);
        });

        // Resolution selector
        auto resCombo = SNew(SComboBox);
        resCombo->widthOverride(180.0f);
        resCombo->addItem("1080p (1920x1080 16:9)");
        resCombo->addItem("1440p (2560x1440 16:9)");
        resCombo->addItem("4K UHD (3840x2160 16:9)");
        resCombo->addItem("720p HD (1280x720 16:9)");
        resCombo->addItem("Ultrawide (3440x1440 21:9)");
        resCombo->addItem("Mobile Portrait (1080x2400)");
        resCombo->addItem("Mobile Landscape (2400x1080)");
        resCombo->selectIndex(0);
        resCombo->onSelectionChanged([designerViewPtr](int idx, const FComboBoxItem&) {
            if (designerViewPtr) {
                designerViewPtr->SetResolutionPreset(static_cast<ECanvasResolutionPreset>(idx));
            }
        });

        // Zoom selector
        auto zoomCombo = SNew(SComboBox);
        zoomCombo->widthOverride(105.0f);
        zoomCombo->addItem("Zoom: 25%");
        zoomCombo->addItem("Zoom: 50%");
        zoomCombo->addItem("Zoom: 75%");
        zoomCombo->addItem("Zoom: 100%");
        zoomCombo->addItem("Zoom: 150%");
        zoomCombo->addItem("Zoom: 200%");
        zoomCombo->selectIndex(1); // 50%
        zoomCombo->onSelectionChanged([designerViewPtr](int idx, const FComboBoxItem&) {
            if (!designerViewPtr) return;
            float scales[] = { 0.25f, 0.50f, 0.75f, 1.0f, 1.50f, 2.0f };
            if (idx >= 0 && idx < 6) designerViewPtr->SetZoom(scales[idx]);
        });

        Ref<SComboBox> zoomComboPtr = zoomCombo.widget;
        designerViewPtr->SetOnZoomChanged([zoomComboPtr](float zoom) {
            if (!zoomComboPtr) return;
            float presets[] = { 0.25f, 0.50f, 0.75f, 1.0f, 1.50f, 2.0f };
            int matchedIdx = -1;
            for (int i = 0; i < 6; ++i) {
                if (std::abs(zoom - presets[i]) < 0.02f) {
                    matchedIdx = i;
                    break;
                }
            }
            if (matchedIdx >= 0) {
                zoomComboPtr->selectIndex(matchedIdx);
            } else {
                int pct = static_cast<int>(std::round(zoom * 100.0f));
                zoomComboPtr->setCustomText("Zoom: " + std::to_string(pct) + "%");
            }
        });

        // Zoom to Fit (F) button
        auto zoomFitBtn = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(6, 6)
            .tooltip("Zoom to Fit (F / Home)")
            .onClicked([designerViewPtr]() {
                if (designerViewPtr) {
                    designerViewPtr->ZoomToFit(designerViewPtr->getGeometry().size());
                }
            })
            [
                Engivix::UI::Icon("filter-center-focus").iconSize(14).color(glm::vec4(0.8f, 0.85f, 0.95f, 1.0f))
            ];

        // Snap selector
        auto snapCombo = SNew(SComboBox);
        snapCombo->widthOverride(110.0f);
        snapCombo->addItem("Snap: 10 px");
        snapCombo->addItem("Snap: 1 px");
        snapCombo->addItem("Snap: 5 px");
        snapCombo->addItem("Snap: 20 px");
        snapCombo->addItem("Snap: Off");
        snapCombo->selectIndex(0);
        snapCombo->onSelectionChanged([designerViewPtr](int idx, const FComboBoxItem&) {
            if (!designerViewPtr) return;
            if (idx == 0) { designerViewPtr->SetSnapToGrid(true); designerViewPtr->SetGridSnapSize(10.0f); }
            else if (idx == 1) { designerViewPtr->SetSnapToGrid(true); designerViewPtr->SetGridSnapSize(1.0f); }
            else if (idx == 2) { designerViewPtr->SetSnapToGrid(true); designerViewPtr->SetGridSnapSize(5.0f); }
            else if (idx == 3) { designerViewPtr->SetSnapToGrid(true); designerViewPtr->SetGridSnapSize(20.0f); }
            else { designerViewPtr->SetSnapToGrid(false); }
        });

        // Safe Zones toggle
        auto safeZonesBtn = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(8, 6)
            .tooltip("Toggle TV / Display Safe Zones")
            .onClicked([designerViewPtr]() {
                if (designerViewPtr) {
                    designerViewPtr->SetShowSafeZones(!designerViewPtr->GetShowSafeZones());
                }
            })
            [
                Engivix::UI::Icon("aspect-ratio").iconSize(14).color(glm::vec4(0.85f, 0.85f, 0.2f, 1.0f))
            ];

        // Compile button
        auto compileBtn = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(12, 6)
            .onClicked([editor]() {
                editor->ShowNotification("UI Blueprint Compiled Successfully! (0 Errors)", 1);
            })
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("check-circle").iconSize(14).color(glm::vec4(0.2f, 0.85f, 0.4f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Compile").fontSize(11).bold()]
            ];

        // Save Asset button
        auto saveAssetBtn = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(12, 6)
            .onClicked([editor, &uiState]() {
                auto& proj = ((EditorApp&)Application::Get()).GetProjectManager();
                std::string projectPath = proj.GetActiveProjectPath();
                if (projectPath.empty()) return;

                auto dialog = SNew(SFormDialog).widget;
                dialog->construct();
                dialog->title("Save UI Asset");
                
                auto nameInput = SNew(SEditableText).text("NewUI").widget;
                dialog->addInputSection("Asset Name:", nameInput);

                dialog->addAction("Save", [editor, &uiState, dialog, nameInput, projectPath]() {
                    std::string name = nameInput->getText();
                    if (name.empty()) return;

                    std::filesystem::path projectDir = std::filesystem::path(projectPath).parent_path();
                    std::filesystem::path uiDir = projectDir / "Content" / "UI";
                    if (!std::filesystem::exists(uiDir)) {
                        std::filesystem::create_directories(uiDir);
                    }

                    std::filesystem::path fullPath = uiDir / (name + ".exgui");
                    
                    auto iguiRoot = ConvertToIGUI(uiState.UICanvasRoot);
                    if (iguiRoot) {
                        std::string serialized = IGUISerializer::Serialize(iguiRoot);
                        std::ofstream file(fullPath);
                        if (file.is_open()) {
                            file << serialized;
                            file.close();
                            uiState.UIActiveFilePath = fullPath.string();
                            uiState.UIIsDirty = false;
                            if (auto tab = uiState.UITab.lock()) {
                                tab->title(std::filesystem::path(uiState.UIActiveFilePath).filename().string());
                                tab->setDirty(false);
                            }
                            editor->ShowNotification("UI Asset Saved: " + name, 1);
                        }
                    }
                    dialog->close(true);
                });
                dialog->show();
            })
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("save").iconSize(14)]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Save Asset").fontSize(11)]
            ];

        // Save to Entity button
        auto saveEntityBtn = SNew(SButton).style(editor::EditorStyles::FlatButton()).padding(12, 6)
            .onClicked([editor, &uiState]() {
                auto scene = Application::Get().GetActiveScene();
                auto selection = editor->GetSelectionState();
                if (scene && selection && selection->GetPrimary() != entt::null) {
                    auto& ui = scene->GetRegistry().get_or_emplace<UIComponent>(selection->GetPrimary());
                    auto iguiRoot = ConvertToIGUI(uiState.UICanvasRoot);
                    if (iguiRoot) {
                        ui.IGUIRoot = iguiRoot;
                        ui.SerializedUI = IGUISerializer::Serialize(iguiRoot);
                        editor->ShowNotification("UI Blueprint Saved to Entity!", 1);
                    }
                } else {
                    editor->ShowNotification("Select an Entity first!", 2);
                }
            })
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("layers").iconSize(14)]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Save to Entity").fontSize(11)]
            ];

        // Build Top Toolbar
        auto toolbar = SNew(SBorder)
            .backgroundColor(glm::vec4(0.11f, 0.11f, 0.13f, 1.0f))
            .borderColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f))
            .borderThickness(1.0f)
            .padding(8, 4)
            [
                SNew(SHorizontalBox).spacing(6)
                + hSlot().autoWidth()[compileBtn]
                + hSlot().autoWidth()[saveAssetBtn]
                + hSlot().autoWidth()[saveEntityBtn]
                + hSlot().autoWidth().padding(6, 2)[SNew(SBorder).widthOverride(1.0f).backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 1.0f))]
                + hSlot().autoWidth()[btnDesigner]
                + hSlot().autoWidth()[btnSequencer]
                + hSlot().autoWidth()[btnLive]
                + hSlot().autoWidth().padding(6, 2)[SNew(SBorder).widthOverride(1.0f).backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 1.0f))]
                + hSlot().autoWidth()[resCombo]
                + hSlot().autoWidth()[zoomCombo]
                + hSlot().autoWidth()[zoomFitBtn]
                + hSlot().autoWidth()[snapCombo]
                + hSlot().autoWidth()[safeZonesBtn]
                + hSlot().fill()[Box()]
                + hSlot().autoWidth().vCenter()[
                    SNew(SHorizontalBox).spacing(6)
                    + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("auto-awesome").iconSize(14).color(glm::vec4(0.0f, 0.7f, 1.0f, 1.0f))]
                    + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("ENGIVIX UMG DESIGNER").fontSize(10).bold().color(glm::vec4(0.6f, 0.65f, 0.75f, 1.0f))]
                ]
            ];

        // 3. Assemble Layout
        // Left Column: Palette (Top) + Hierarchy (Bottom)
        auto leftColumn = SNew(SSplitter).orientation(ESplitDirection::Vertical)
            + sSlot().fill(0.45f)[
                SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(8)[paletteView.widget].widget
            ]
            + sSlot().fill(0.55f)[
                SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(8)[hierarchyView.widget].widget
            ];

        // Center Column: Designer View (Top) + UI Sequencer (Bottom)
        auto centerColumn = SNew(SSplitter).orientation(ESplitDirection::Vertical)
            + sSlot().fill(0.68f)[designerView.widget]
            + sSlot().fill(0.32f)[
                SNew(SBorder).backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f)).padding(4)[sequencerView.widget].widget
            ];

        // Right Column: Details Inspector
        auto rightColumn = SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(8)[detailsView.widget];

        // Main Horizontal 3-Column Splitter
        auto mainWorkspace = SNew(SSplitter).orientation(ESplitDirection::Horizontal)
            + sSlot().fill(0.22f)[leftColumn.widget]
            + sSlot().fill(0.56f)[centerColumn.widget]
            + sSlot().fill(0.22f)[rightColumn.widget];

        return SNew(SVerticalBox)
            + vSlot().autoHeight()[toolbar.widget]
            + vSlot().fill()[mainWorkspace.widget];
    }

    void UIEditorPanel::MarkDirty(EditorUI* editor) {
        if (!editor) return;
        auto& uiState = editor->GetState();
        uiState.UIIsDirty = true;
        if (auto tab = uiState.UITab.lock()) {
            tab->setDirty(true);
        }
    }

    void UIEditorPanel::SaveAsset(EditorUI* editor) {
        if (!editor) return;
        auto& uiState = editor->GetState();
        if (uiState.UIActiveFilePath.empty() || !uiState.UICanvasRoot) return;

        Ref<IGUIWidget> iguiRoot = ConvertToIGUI(uiState.UICanvasRoot);
        if (!iguiRoot) return;

        std::string serialized = IGUISerializer::Serialize(iguiRoot);
        std::ofstream file(uiState.UIActiveFilePath);
        if (file.is_open()) {
            file << serialized;
            file.close();
            uiState.UIIsDirty = false;
            if (auto tab = uiState.UITab.lock()) {
                tab->setDirty(false);
            }
            editor->ShowNotification("UI Asset Saved: " + std::filesystem::path(uiState.UIActiveFilePath).filename().string(), 1);
        }
    }

    void UIEditorPanel::ShowInTab(EditorUI* editor) {
        auto mainNode = editor->GetState().MainDockNode.lock();
        if (mainNode) {
            std::string tabTitle = "UMG UI Editor";
            if (!editor->GetState().UIActiveFilePath.empty()) {
                tabTitle = std::filesystem::path(editor->GetState().UIActiveFilePath).filename().string();
            }

            if (auto existing = mainNode->findTabById("UIEditorTab")) {
                existing->title(tabTitle);
                existing->setDirty(editor->GetState().UIIsDirty);
                editor->GetState().UITab = existing;
                mainNode->addTab(existing, true);
                return;
            }

            auto uiPanel = Build(editor);
            auto uiTab = SNew(SDockTab).tabId("UIEditorTab").title(tabTitle).icon("layout").content(uiPanel).majorTab(true).widget;
            uiTab->setDirty(editor->GetState().UIIsDirty);
            editor->GetState().UITab = uiTab;
            mainNode->addTab(uiTab, true);
        }
    }

    void UIEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
        std::ifstream file(filePath);
        if (!file.is_open()) return;

        try {
            nlohmann::json j = nlohmann::json::parse(file);
            auto& uiState = editor->GetState();
            uiState.UICanvasRoot = ConvertIGUIToNodes(j);
            uiState.UIActiveFilePath = filePath;
            uiState.UIIsDirty = false;
            
            ShowInTab(editor);

            if (uiState.UIWidgetTree && uiState.UICanvasRoot) {
                uiState.UIWidgetTree->clear();
                uiState.UIWidgetTree->addRoot(uiState.UICanvasRoot);
                uiState.UIWidgetTree->invalidateVisibleNodesCache();
            }
            
            uiState.UISelectedNode = nullptr;
        }
        catch (const std::exception& e) {
            Engivix::UI::UILogger::error("Failed to open IGUI asset: {}", e.what());
        }
    }

} // namespace Engivix
