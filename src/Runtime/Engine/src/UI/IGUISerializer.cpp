#include "Engivix/UI/IGUISerializer.h"
#include <cmath>
#include <nlohmann/json.hpp>
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Archive.h"

namespace Engivix {

    using json = nlohmann::json;

    constexpr int kMaxWidgetDepth = 64;

    static json SerializeWidget(const Ref<IGUIWidget>& widget, int depth) {
        json j;
        if (!widget || depth > kMaxWidgetDepth) return j;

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
        if (depth < kMaxWidgetDepth) {
            for (const auto& child : widget->GetChildren()) {
                if (child) {
                    childrenJson.push_back(SerializeWidget(child, depth + 1));
                }
            }
        }
        j["Children"] = childrenJson;

        return j;
    }

    std::string IGUISerializer::Serialize(const Ref<IGUIWidget>& root) {
        if (!root) return "{}";
        json j = SerializeWidget(root, 0);
        return j.dump(4);
    }

    static bool TryGetString(const json& obj, const char* key, std::string& out) {
        auto it = obj.find(key);
        if (it != obj.end() && it->is_string()) {
            out = it->get<std::string>();
            return true;
        }
        return false;
    }

    static bool TryGetFloat(const json& obj, const char* key, float& out) {
        auto it = obj.find(key);
        if (it != obj.end() && it->is_number()) {
            const float v = it->get<float>();
            if (std::isfinite(v)) {
                out = v;
                return true;
            }
        }
        return false;
    }

    static bool TryGetBool(const json& obj, const char* key, bool& out) {
        auto it = obj.find(key);
        if (it != obj.end() && it->is_boolean()) {
            out = it->get<bool>();
            return true;
        }
        return false;
    }

    static Ref<IGUIWidget> DeserializeWidget(const json& j, int depth, bool& hitDepthLimit) {
        if (depth > kMaxWidgetDepth) {
            hitDepthLimit = true;
            return nullptr;
        }
        if (!j.is_object()) return nullptr;

        std::string type;
        if (!TryGetString(j, "Type", type)) return nullptr;

        Ref<IGUIWidget> widget = nullptr;
        std::string strVal;
        float floatVal = 0.0f;
        bool boolVal = false;

        if (type == "Text") {
            auto textWidget = CreateRef<IGUIText>();
            if (TryGetString(j, "Text", strVal)) textWidget->SetText(strVal);
            if (TryGetFloat(j, "FontSize", floatVal)) textWidget->SetFontSize(floatVal);
            if (TryGetString(j, "BindPath", strVal)) textWidget->SetBindPath(strVal);
            if (j.contains("Color")) {
                glm::vec4 color{1.0f};
                Archive::ReadNode(j["Color"], color);
                textWidget->SetColor(color);
            }
            widget = textWidget;
        }
        else if (type == "Button") {
            auto buttonWidget = CreateRef<IGUIButton>();
            if (TryGetString(j, "Label", strVal)) buttonWidget->SetLabel(strVal);
            if (TryGetString(j, "OnClickFuncName", strVal)) buttonWidget->SetOnClickFuncName(strVal);
            if (TryGetFloat(j, "FontSize", floatVal)) buttonWidget->SetFontSize(floatVal);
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
                    if (std::isfinite(s)) buttonWidget->SetHoverScale(glm::vec2(s));
                } else {
                    glm::vec2 hs{1.04f, 1.04f};
                    Archive::ReadNode(j["HoverScale"], hs);
                    buttonWidget->SetHoverScale(hs);
                }
            }
            if (j.contains("PressScale")) {
                if (j["PressScale"].is_number()) {
                    float s = j["PressScale"].get<float>();
                    if (std::isfinite(s)) buttonWidget->SetPressScale(glm::vec2(s));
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
            if (TryGetFloat(j, "Value", floatVal)) progressWidget->SetValue(floatVal);
            if (TryGetString(j, "BindPath", strVal)) progressWidget->SetBindPath(strVal);
            if (j.contains("Color")) {
                glm::vec4 color{0.2f, 0.6f, 1.0f, 1.0f};
                Archive::ReadNode(j["Color"], color);
                progressWidget->SetColor(color);
            }
            widget = progressWidget;
        }
        else if (type == "Slider") {
            auto sliderWidget = CreateRef<IGUISlider>();
            float minVal = 0.0f, maxVal = 1.0f;
            if (TryGetFloat(j, "Min", minVal) && TryGetFloat(j, "Max", maxVal)) {
                sliderWidget->SetRange(minVal, maxVal);
            }
            if (TryGetFloat(j, "Value", floatVal)) sliderWidget->SetValue(floatVal);
            if (TryGetString(j, "BindPath", strVal)) sliderWidget->SetBindPath(strVal);
            if (TryGetString(j, "OnValueChangedFuncName", strVal)) sliderWidget->SetOnValueChangedFuncName(strVal);
            widget = sliderWidget;
        }
        else if (type == "Image") {
            auto imageWidget = CreateRef<IGUIImage>();
            if (TryGetString(j, "TexturePath", strVal)) imageWidget->SetTexturePath(strVal);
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
            if (TryGetString(j, "Orientation", strVal)) {
                boxWidget->SetOrientation(strVal == "Horizontal" ? IGUIBox::Orientation::Horizontal : IGUIBox::Orientation::Vertical);
            }
            if (TryGetFloat(j, "Spacing", floatVal)) {
                boxWidget->SetSpacing(floatVal);
            }
            if (j.contains("Padding")) {
                if (j["Padding"].is_number()) {
                    const float p = j["Padding"].get<float>();
                    if (std::isfinite(p)) boxWidget->SetPadding(p);
                } else if (j["Padding"].is_array()) {
                    const auto& arr = j["Padding"];
                    if (arr.size() == 2 && arr[0].is_number() && arr[1].is_number()) {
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
            if (TryGetFloat(j, "BorderThickness", floatVal)) borderWidget->SetBorderThickness(floatVal);
            if (TryGetFloat(j, "CornerRadius", floatVal)) borderWidget->SetCornerRadius(floatVal);
            if (TryGetFloat(j, "Padding", floatVal)) borderWidget->SetPadding(floatVal);
            widget = borderWidget;
        }
        else if (type == "InputGlyph") {
            auto glyphWidget = CreateRef<IGUIInputGlyph>();
            if (TryGetString(j, "ActionName", strVal)) glyphWidget->SetActionName(strVal);
            if (TryGetString(j, "Device", strVal)) glyphWidget->SetDevice(strVal);
            if (TryGetString(j, "ButtonGlyph", strVal)) glyphWidget->SetButtonGlyph(strVal);
            if (TryGetFloat(j, "GlyphSize", floatVal)) glyphWidget->SetGlyphSize(floatVal);
            widget = glyphWidget;
        }

        if (widget) {
            if (TryGetString(j, "Name", strVal)) widget->SetName(strVal);
            if (TryGetString(j, "Anchor", strVal)) widget->SetAnchor(strVal);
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
            if (TryGetString(j, "HAlign", strVal)) widget->SetHAlign(strVal);
            if (TryGetString(j, "VAlign", strVal)) widget->SetVAlign(strVal);
            if (TryGetBool(j, "AnimatePopup", boolVal)) widget->SetAnimatePopup(boolVal);
            if (TryGetString(j, "Visibility", strVal)) widget->SetVisibility(strVal);
            if (TryGetString(j, "VisibilityBindPath", strVal)) widget->SetVisibilityBindPath(strVal);
            else if (TryGetString(j, "VisibleBindPath", strVal)) widget->SetVisibilityBindPath(strVal);

            auto childrenIt = j.find("Children");
            if (childrenIt != j.end() && childrenIt->is_array()) {
                for (const auto& childJson : *childrenIt) {
                    auto childWidget = DeserializeWidget(childJson, depth + 1, hitDepthLimit);
                    if (childWidget) {
                        widget->AddChild(std::move(childWidget));
                    }
                }
            }
        }

        return widget;
    }

    std::expected<Ref<IGUIWidget>, UIError> IGUISerializer::TryDeserialize(std::string_view jsonStr) {
        if (jsonStr.empty()) {
            return std::unexpected(UIError::EmptyInput);
        }

        try {
            json j = json::parse(jsonStr.begin(), jsonStr.end());
            bool hitDepthLimit = false;
            auto root = DeserializeWidget(j, 0, hitDepthLimit);
            if (!root) {
                return std::unexpected(hitDepthLimit ? UIError::MaxDepthExceeded : UIError::InvalidSchema);
            }
            return root;
        }
        catch (const json::parse_error& e) {
            ENG_ERROR("IGUISerializer::TryDeserialize - JSON parse error: {0}", e.what());
            return std::unexpected(UIError::ParseError);
        }
        catch (const json::exception& e) {
            ENG_ERROR("IGUISerializer::TryDeserialize - JSON schema error: {0}", e.what());
            return std::unexpected(UIError::InvalidSchema);
        }
    }

    Ref<IGUIWidget> IGUISerializer::Deserialize(const std::string& jsonStr) {
        auto result = TryDeserialize(jsonStr);
        return result ? *result : nullptr;
    }

}
