#include "Engivix/UI/IGUISerializer.h"
#include <nlohmann/json.hpp>
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Archive.h"

namespace Engivix {

    using json = nlohmann::json;

    static json SerializeWidget(Ref<IGUIWidget> widget) {
        json j;
        if (!widget) return j;

        j["Name"] = widget->GetName();
        j["Anchor"] = widget->GetAnchor();
        
        auto offset = widget->GetOffset();
        Archive::WriteNode(j["Offset"], offset);
        
        auto size = widget->GetSize();
        if (widget->HasExplicitSize()) {
            Archive::WriteNode(j["Size"], size);
        }

        const auto& pivot = widget->GetPivot();
        if (pivot.x != 0.0f || pivot.y != 0.0f) {
            Archive::WriteNode(j["Pivot"], pivot);
        }
        if (!widget->GetHAlign().empty()) {
            j["HAlign"] = widget->GetHAlign();
        }
        if (!widget->GetVAlign().empty()) {
            j["VAlign"] = widget->GetVAlign();
        }

        if (auto textWidget = dynamic_pointer_cast<IGUIText>(widget)) {
            j["Type"] = "Text";
            j["Text"] = textWidget->GetText();
            j["FontSize"] = textWidget->GetFontSize();
            j["BindPath"] = textWidget->GetBindPath();
            auto color = textWidget->GetColor();
            Archive::WriteNode(j["Color"], color);
        }
        else if (auto buttonWidget = dynamic_pointer_cast<IGUIButton>(widget)) {
            j["Type"] = "Button";
            j["Label"] = buttonWidget->GetLabel();
            j["OnClickFuncName"] = buttonWidget->GetOnClickFuncName();
            j["FontSize"] = buttonWidget->GetFontSize();
            auto color = buttonWidget->GetColor();
            Archive::WriteNode(j["Color"], color);
            if (buttonWidget->HasExplicitHoverColor()) {
                auto hc = buttonWidget->GetHoverColor();
                Archive::WriteNode(j["HoverColor"], hc);
            }
            if (buttonWidget->HasExplicitPressColor()) {
                auto pc = buttonWidget->GetPressColor();
                Archive::WriteNode(j["PressColor"], pc);
            }
            const auto& hs = buttonWidget->GetHoverScale();
            if (hs != glm::vec2(1.04f, 1.04f)) {
                Archive::WriteNode(j["HoverScale"], hs);
            }
            const auto& ps = buttonWidget->GetPressScale();
            if (ps != glm::vec2(0.95f, 0.95f)) {
                Archive::WriteNode(j["PressScale"], ps);
            }
        }
        else if (auto progressWidget = dynamic_pointer_cast<IGUIProgressBar>(widget)) {
            j["Type"] = "ProgressBar";
            j["Value"] = progressWidget->GetValue();
            j["BindPath"] = progressWidget->GetBindPath();
            auto color = progressWidget->GetColor();
            Archive::WriteNode(j["Color"], color);
        }
        else if (auto sliderWidget = dynamic_pointer_cast<IGUISlider>(widget)) {
            j["Type"] = "Slider";
            j["Value"] = sliderWidget->GetValue();
            j["Min"] = sliderWidget->GetMin();
            j["Max"] = sliderWidget->GetMax();
            if (!sliderWidget->GetBindPath().empty()) j["BindPath"] = sliderWidget->GetBindPath();
            if (!sliderWidget->GetOnValueChangedFuncName().empty()) j["OnValueChangedFuncName"] = sliderWidget->GetOnValueChangedFuncName();
        }
        else if (auto imageWidget = dynamic_pointer_cast<IGUIImage>(widget)) {
            j["Type"] = "Image";
            j["TexturePath"] = imageWidget->GetTexturePath();
            auto color = imageWidget->GetTintColor();
            Archive::WriteNode(j["TintColor"], color);
        }
        else if (auto boxWidget = dynamic_pointer_cast<IGUIBox>(widget)) {
            j["Type"] = (boxWidget->GetOrientation() == IGUIBox::Orientation::Horizontal) ? "HorizontalBox" : "VerticalBox";
            j["Orientation"] = boxWidget->GetOrientation() == IGUIBox::Orientation::Horizontal ? "Horizontal" : "Vertical";
            if (boxWidget->GetSpacing() != 0.0f) {
                j["Spacing"] = boxWidget->GetSpacing();
            }
            const auto& pad = boxWidget->GetPadding();
            if (pad != glm::vec4(0.0f)) {
                Archive::WriteNode(j["Padding"], pad);
            }
        }
        else if (auto canvasWidget = dynamic_pointer_cast<IGUICanvasPanel>(widget)) {
            j["Type"] = "CanvasPanel";
        }
        else if (auto borderWidget = dynamic_pointer_cast<IGUIBorder>(widget)) {
            j["Type"] = "Border";
            auto bg = borderWidget->GetBackgroundColor();
            auto bc = borderWidget->GetBorderColor();
            Archive::WriteNode(j["BackgroundColor"], bg);
            Archive::WriteNode(j["BorderColor"], bc);
            j["BorderThickness"] = borderWidget->GetBorderThickness();
            j["CornerRadius"] = borderWidget->GetCornerRadius();
            j["Padding"] = borderWidget->GetPadding();
        }
        else if (auto glyphWidget = dynamic_pointer_cast<IGUIInputGlyph>(widget)) {
            j["Type"] = "InputGlyph";
            j["ActionName"] = glyphWidget->GetActionName();
            j["Device"] = glyphWidget->GetDevice();
            j["ButtonGlyph"] = glyphWidget->GetButtonGlyph();
            j["GlyphSize"] = glyphWidget->GetGlyphSize();
        }
        else {
            j["Type"] = "Unknown";
        }

        if (widget->GetVisibility() != "Visible") {
            j["Visibility"] = widget->GetVisibility();
        }
        if (!widget->GetVisibilityBindPath().empty()) {
            j["VisibilityBindPath"] = widget->GetVisibilityBindPath();
        }
        if (widget->GetAnimatePopup()) {
            j["AnimatePopup"] = true;
        }

        json childrenJson = json::array();
        for (auto& child : widget->GetChildren()) {
            childrenJson.push_back(SerializeWidget(child));
        }
        j["Children"] = childrenJson;

        return j;
    }

    std::string IGUISerializer::Serialize(Ref<IGUIWidget> root) {
        if (!root) return "{}";
        json j = SerializeWidget(root);
        return j.dump(4);
    }

    static Ref<IGUIWidget> DeserializeWidget(const json& j) {
        if (!j.contains("Type")) return nullptr;

        std::string type = j["Type"];
        Ref<IGUIWidget> widget = nullptr;

        if (type == "Text") {
            auto textWidget = CreateRef<IGUIText>();
            if (j.contains("Text")) textWidget->SetText(j["Text"]);
            if (j.contains("FontSize")) textWidget->SetFontSize(j["FontSize"]);
            if (j.contains("BindPath")) textWidget->SetBindPath(j["BindPath"]);
            if (j.contains("Color")) {
                glm::vec4 color{1.0f};
                Archive::ReadNode(j["Color"], color);
                textWidget->SetColor(color);
            }
            widget = textWidget;
        }
        else if (type == "Button") {
            auto buttonWidget = CreateRef<IGUIButton>();
            if (j.contains("Label")) buttonWidget->SetLabel(j["Label"]);
            if (j.contains("OnClickFuncName")) buttonWidget->SetOnClickFuncName(j["OnClickFuncName"]);
            if (j.contains("FontSize")) buttonWidget->SetFontSize(j["FontSize"]);
            if (j.contains("Color")) {
                glm::vec4 color{1.0f};
                Archive::ReadNode(j["Color"], color);
                buttonWidget->SetColor(color);
            }
            if (j.contains("HoverColor")) {
                glm::vec4 hc{1.0f};
                Archive::ReadNode(j["HoverColor"], hc);
                buttonWidget->SetHoverColor(hc);
            }
            if (j.contains("PressColor")) {
                glm::vec4 pc{0.82f, 0.82f, 0.82f, 1.0f};
                Archive::ReadNode(j["PressColor"], pc);
                buttonWidget->SetPressColor(pc);
            }
            if (j.contains("HoverScale")) {
                if (j["HoverScale"].is_number()) {
                    float s = j["HoverScale"].get<float>();
                    buttonWidget->SetHoverScale(glm::vec2(s));
                } else {
                    glm::vec2 hs{1.04f, 1.04f};
                    Archive::ReadNode(j["HoverScale"], hs);
                    buttonWidget->SetHoverScale(hs);
                }
            }
            if (j.contains("PressScale")) {
                if (j["PressScale"].is_number()) {
                    float s = j["PressScale"].get<float>();
                    buttonWidget->SetPressScale(glm::vec2(s));
                } else {
                    glm::vec2 ps{0.95f, 0.95f};
                    Archive::ReadNode(j["PressScale"], ps);
                    buttonWidget->SetPressScale(ps);
                }
            }
            widget = buttonWidget;
        }
        else if (type == "ProgressBar") {
            auto progressWidget = CreateRef<IGUIProgressBar>();
            if (j.contains("Value")) progressWidget->SetValue(j["Value"]);
            if (j.contains("BindPath")) progressWidget->SetBindPath(j["BindPath"]);
            if (j.contains("Color")) {
                glm::vec4 color{0.2f, 0.6f, 1.0f, 1.0f};
                Archive::ReadNode(j["Color"], color);
                progressWidget->SetColor(color);
            }
            widget = progressWidget;
        }
        else if (type == "Slider") {
            auto sliderWidget = CreateRef<IGUISlider>();
            if (j.contains("Min") && j.contains("Max")) sliderWidget->SetRange(j["Min"], j["Max"]);
            if (j.contains("Value")) sliderWidget->SetValue(j["Value"]);
            if (j.contains("BindPath")) sliderWidget->SetBindPath(j["BindPath"]);
            if (j.contains("OnValueChangedFuncName")) sliderWidget->SetOnValueChangedFuncName(j["OnValueChangedFuncName"]);
            widget = sliderWidget;
        }
        else if (type == "Image") {
            auto imageWidget = CreateRef<IGUIImage>();
            if (j.contains("TexturePath")) imageWidget->SetTexturePath(j["TexturePath"]);
            if (j.contains("TintColor")) {
                glm::vec4 tint{1.0f};
                Archive::ReadNode(j["TintColor"], tint);
                imageWidget->SetTintColor(tint);
            } else if (j.contains("Color")) {
                glm::vec4 tint{1.0f};
                Archive::ReadNode(j["Color"], tint);
                imageWidget->SetTintColor(tint);
            }
            widget = imageWidget;
        }
        else if (type == "Box" || type == "StackPanel" || type == "VerticalBox" || type == "HorizontalBox") {
            auto defaultOrient = (type == "HorizontalBox") ? IGUIBox::Orientation::Horizontal : IGUIBox::Orientation::Vertical;
            auto boxWidget = CreateRef<IGUIBox>(defaultOrient);
            if (j.contains("Orientation")) {
                std::string orientation = j["Orientation"];
                boxWidget->SetOrientation(orientation == "Horizontal" ? IGUIBox::Orientation::Horizontal : IGUIBox::Orientation::Vertical);
            }
            if (j.contains("Spacing")) {
                boxWidget->SetSpacing(j["Spacing"].get<float>());
            }
            if (j.contains("Padding")) {
                if (j["Padding"].is_number()) {
                    boxWidget->SetPadding(j["Padding"].get<float>());
                } else if (j["Padding"].is_array()) {
                    const auto& arr = j["Padding"];
                    if (arr.size() == 2) {
                        boxWidget->SetPadding(glm::vec4(arr[0].get<float>(), arr[1].get<float>(), arr[0].get<float>(), arr[1].get<float>()));
                    } else if (arr.size() >= 4) {
                        glm::vec4 pad{0.0f};
                        Archive::ReadNode(j["Padding"], pad);
                        boxWidget->SetPadding(pad);
                    }
                }
            }
            widget = boxWidget;
        }
        else if (type == "CanvasPanel") {
            widget = CreateRef<IGUICanvasPanel>();
        }
        else if (type == "Border" || type == "Panel" || type == "Modal") {
            auto borderWidget = CreateRef<IGUIBorder>();
            if (j.contains("BackgroundColor")) {
                glm::vec4 bg{0.06f, 0.08f, 0.12f, 0.90f};
                Archive::ReadNode(j["BackgroundColor"], bg);
                borderWidget->SetBackgroundColor(bg);
            } else if (j.contains("Color")) {
                glm::vec4 bg{0.06f, 0.08f, 0.12f, 0.90f};
                Archive::ReadNode(j["Color"], bg);
                borderWidget->SetBackgroundColor(bg);
            }
            if (j.contains("BorderColor")) {
                glm::vec4 bc{0.25f, 0.85f, 0.55f, 0.95f};
                Archive::ReadNode(j["BorderColor"], bc);
                borderWidget->SetBorderColor(bc);
            }
            if (j.contains("BorderThickness")) borderWidget->SetBorderThickness(j["BorderThickness"]);
            if (j.contains("CornerRadius")) borderWidget->SetCornerRadius(j["CornerRadius"]);
            if (j.contains("Padding")) borderWidget->SetPadding(j["Padding"]);
            widget = borderWidget;
        }
        else if (type == "InputGlyph") {
            auto glyphWidget = CreateRef<IGUIInputGlyph>();
            if (j.contains("ActionName")) glyphWidget->SetActionName(j["ActionName"]);
            if (j.contains("Device")) glyphWidget->SetDevice(j["Device"]);
            if (j.contains("ButtonGlyph")) glyphWidget->SetButtonGlyph(j["ButtonGlyph"]);
            if (j.contains("GlyphSize")) glyphWidget->SetGlyphSize(j["GlyphSize"]);
            widget = glyphWidget;
        }

        if (widget) {
            if (j.contains("Name")) widget->SetName(j["Name"]);
            if (j.contains("Anchor")) widget->SetAnchor(j["Anchor"]);
            if (j.contains("Offset")) {
                glm::vec2 offset{0.0f};
                Archive::ReadNode(j["Offset"], offset);
                widget->SetOffset(offset);
            }
            if (j.contains("Size")) {
                glm::vec2 size{0.0f};
                Archive::ReadNode(j["Size"], size);
                widget->SetSize(size);
            }
            if (j.contains("Pivot")) {
                glm::vec2 pivot{0.0f};
                Archive::ReadNode(j["Pivot"], pivot);
                widget->SetPivot(pivot);
            }
            if (j.contains("HAlign")) widget->SetHAlign(j["HAlign"].get<std::string>());
            if (j.contains("VAlign")) widget->SetVAlign(j["VAlign"].get<std::string>());
            if (j.contains("AnimatePopup")) widget->SetAnimatePopup(j["AnimatePopup"].get<bool>());
            if (j.contains("Visibility")) widget->SetVisibility(j["Visibility"].get<std::string>());
            if (j.contains("VisibilityBindPath")) widget->SetVisibilityBindPath(j["VisibilityBindPath"].get<std::string>());
            else if (j.contains("VisibleBindPath")) widget->SetVisibilityBindPath(j["VisibleBindPath"].get<std::string>());

            if (j.contains("Children")) {
                for (const auto& childJson : j["Children"]) {
                    auto childWidget = DeserializeWidget(childJson);
                    if (childWidget) {
                        widget->AddChild(childWidget);
                    }
                }
            }
        }

        return widget;
    }

    Ref<IGUIWidget> IGUISerializer::Deserialize(const std::string& jsonStr) {
        if (jsonStr.empty()) return nullptr;

        try {
            json j = json::parse(jsonStr);
            return DeserializeWidget(j);
        }
        catch (json::parse_error& e) {
            ENG_ERROR("IGUISerializer::Deserialize - JSON parse error: {0}", e.what());
            return nullptr;
        }
    }

}
