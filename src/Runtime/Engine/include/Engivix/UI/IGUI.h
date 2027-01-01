#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <glm/glm.hpp>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Base/SPanel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SProgressBar.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SInputGlyph.h"

namespace Engivix::UI {
}

namespace Engivix {

    class ENGIVIX_API IGUIWidget : public RefCounted {
    public:
        virtual ~IGUIWidget() = default;

        Ref<IGUIWidget> shared_from_this() { return Ref<IGUIWidget>(this); }
        WeakRef<IGUIWidget> weak_from_this() { return WeakRef<IGUIWidget>(this); }

        // Core hierarchy
        void AddChild(Ref<IGUIWidget> child);
        void RemoveChild(Ref<IGUIWidget> child);
        [[nodiscard]] bool ContainsDescendant(const IGUIWidget* target) const;
        [[nodiscard]] const std::vector<Ref<IGUIWidget>>& GetChildren() const { return m_Children; }

        [[nodiscard]] Ref<IGUIWidget> FindChild(std::string_view name) const {
            for (const auto& child : m_Children) {
                if (child && child->GetName() == name) return child;
                if (child) {
                    auto sub = child->FindChild(name);
                    if (sub) return sub;
                }
            }
            return nullptr;
        }

        template<typename T>
        [[nodiscard]] Ref<T> FindChild(std::string_view name) const {
            auto w = FindChild(name);
            return w.As<T>();
        }

        // Builds the underlying EngivixUI widget tree
        virtual Ref<Engivix::UI::SWidget> Build() = 0;

        // Get the built EngivixUI widget (valid after Build() is called)
        Ref<Engivix::UI::SWidget> GetUIWidget() const { return m_UIWidget; }

        // Common properties
        void SetName(const std::string& name) { m_Name = name; }
        const std::string& GetName() const { return m_Name; }

        // Layout Properties
        void SetAnchor(const std::string& anchor) { m_Anchor = anchor; }
        const std::string& GetAnchor() const { return m_Anchor; }

        void SetOffset(const glm::vec2& offset) { m_Offset = offset; }
        const glm::vec2& GetOffset() const { return m_Offset; }

        void SetSize(const glm::vec2& size) { m_Size = size; m_HasExplicitSize = true; }
        const glm::vec2& GetSize() const { return m_Size; }
        bool HasExplicitSize() const { return m_HasExplicitSize; }

        void SetPivot(const glm::vec2& pivot) { m_Pivot = pivot; }
        const glm::vec2& GetPivot() const { return m_Pivot; }

        void SetHAlign(const std::string& hAlign) { m_HAlign = hAlign; }
        const std::string& GetHAlign() const { return m_HAlign; }

        void SetVAlign(const std::string& vAlign) { m_VAlign = vAlign; }
        const std::string& GetVAlign() const { return m_VAlign; }

        void SetVisibility(std::string_view visibility);
        const std::string& GetVisibility() const { return m_Visibility; }
        bool IsVisible() const { return m_Visibility == "Visible"; }

        void SetVisibilityBindPath(const std::string& path) { m_VisibilityBindPath = path; }
        const std::string& GetVisibilityBindPath() const { return m_VisibilityBindPath; }

        void SetAnimatePopup(bool animate) { m_AnimatePopup = animate; }
        bool GetAnimatePopup() const { return m_AnimatePopup; }
        bool IsPopupAnimating() const { return m_PopupAnimState != PopupAnimState::Idle; }

        virtual void Update(float deltaTime);

    protected:
        void ApplyCommonWidgetProperties();

        enum class PopupAnimState : uint8_t { Idle = 0, Opening = 1, Closing = 2 };

        std::string m_Name;
        std::string m_Anchor = "TopLeft";
        glm::vec2 m_Offset = glm::vec2(0.0f);
        glm::vec2 m_Size = glm::vec2(100.0f, 30.0f);
        glm::vec2 m_Pivot = glm::vec2(0.0f);
        bool m_HasExplicitSize = false;
        std::string m_HAlign;
        std::string m_VAlign;
        std::string m_Visibility = "Visible";
        std::string m_PendingHideVisibility = "Collapsed";
        std::string m_VisibilityBindPath;
        bool m_HasPrevBoundVisibility = false;
        bool m_PrevBoundVisibility = false;
        bool m_AnimatePopup = false;
        PopupAnimState m_PopupAnimState = PopupAnimState::Idle;
        float m_PopupAnimProgress = 1.0f;
        float m_PopupAnimDuration = 0.22f;
        std::vector<Ref<IGUIWidget>> m_Children;
        Ref<Engivix::UI::SWidget> m_UIWidget;
    };

    class ENGIVIX_API IGUIBorder : public IGUIWidget {
    public:
        void SetBackgroundColor(const glm::vec4& color);
        const glm::vec4& GetBackgroundColor() const { return m_BackgroundColor; }

        void SetBorderColor(const glm::vec4& color);
        const glm::vec4& GetBorderColor() const { return m_BorderColor; }

        void SetBorderThickness(float thickness) { m_BorderThickness = thickness; }
        float GetBorderThickness() const { return m_BorderThickness; }

        void SetCornerRadius(float radius) { m_CornerRadius = radius; }
        float GetCornerRadius() const { return m_CornerRadius; }

        void SetPadding(float padding) { m_Padding = padding; }
        float GetPadding() const { return m_Padding; }

        virtual Ref<Engivix::UI::SWidget> Build() override;

    private:
        glm::vec4 m_BackgroundColor = glm::vec4(0.06f, 0.08f, 0.12f, 0.90f);
        glm::vec4 m_BorderColor = glm::vec4(0.25f, 0.85f, 0.55f, 0.95f);
        float m_BorderThickness = 2.0f;
        float m_CornerRadius = 12.0f;
        float m_Padding = 0.0f;
    };

    class ENGIVIX_API IGUICanvasPanel : public IGUIWidget {
    public:
        virtual Ref<Engivix::UI::SWidget> Build() override;

    private:
        Ref<Engivix::UI::SPanel> m_UIPanel;
    };

    class ENGIVIX_API IGUIText : public IGUIWidget {
    public:
        IGUIText(const std::string& text = "") : m_Text(text) {}

        void SetText(const std::string& text);
        const std::string& GetText() const { return m_Text; }

        void SetFontSize(float size);
        float GetFontSize() const { return m_FontSize; }

        void SetColor(const glm::vec4& color);
        const glm::vec4& GetColor() const { return m_Color; }

        void SetBindPath(const std::string& path) { m_BindPath = path; }
        const std::string& GetBindPath() const { return m_BindPath; }

        virtual Ref<Engivix::UI::SWidget> Build() override;
        virtual void Update(float deltaTime) override;

    private:
        std::string m_Text;
        std::string m_BindPath = "";
        float m_FontSize = 14.0f;
        glm::vec4 m_Color = glm::vec4(1.0f);
        
        Ref<Engivix::UI::STextBlock> m_UIText;
    };

    class ENGIVIX_API IGUIButton : public IGUIWidget {
    public:
        IGUIButton(const std::string& label = "") : m_Label(label) {}

        void SetLabel(const std::string& label);
        const std::string& GetLabel() const { return m_Label; }

        void SetOnClickFuncName(const std::string& funcName) { m_OnClickFuncName = funcName; }
        const std::string& GetOnClickFuncName() const { return m_OnClickFuncName; }

        void SetFontSize(float size);
        float GetFontSize() const { return m_FontSize; }

        void SetColor(const glm::vec4& color);
        const glm::vec4& GetColor() const { return m_Color; }

        void SetHoverColor(const glm::vec4& color);
        const glm::vec4& GetHoverColor() const { return m_HoverColor; }
        bool HasExplicitHoverColor() const { return m_HasExplicitHoverColor; }

        void SetPressColor(const glm::vec4& color);
        const glm::vec4& GetPressColor() const { return m_PressColor; }
        bool HasExplicitPressColor() const { return m_HasExplicitPressColor; }

        void SetHoverScale(const glm::vec2& scale);
        const glm::vec2& GetHoverScale() const { return m_HoverScale; }

        void SetPressScale(const glm::vec2& scale);
        const glm::vec2& GetPressScale() const { return m_PressScale; }

        void SetOnClicked(std::function<void()> onClicked) { m_OnClicked = onClicked; }

        virtual Ref<Engivix::UI::SWidget> Build() override;
        virtual void Update(float deltaTime) override;

    private:
        std::string m_Label;
        std::string m_OnClickFuncName = "";
        float m_FontSize = 14.0f;
        glm::vec4 m_Color = glm::vec4(1.0f);
        glm::vec4 m_HoverColor = glm::vec4(1.0f);
        glm::vec4 m_PressColor = glm::vec4(0.82f, 0.82f, 0.82f, 1.0f);
        bool m_HasExplicitHoverColor = false;
        bool m_HasExplicitPressColor = false;
        glm::vec2 m_HoverScale = glm::vec2(1.04f, 1.04f);
        glm::vec2 m_PressScale = glm::vec2(0.95f, 0.95f);
        std::function<void()> m_OnClicked;
        Ref<Engivix::UI::SButton> m_UIButton;
    };

    class ENGIVIX_API IGUIBox : public IGUIWidget {
    public:
        enum class Orientation { Horizontal, Vertical };

        IGUIBox(Orientation orientation = Orientation::Vertical) : m_Orientation(orientation) {}

        void SetOrientation(Orientation orientation) { m_Orientation = orientation; }
        Orientation GetOrientation() const { return m_Orientation; }

        void SetSpacing(float spacing) { m_Spacing = spacing; }
        float GetSpacing() const { return m_Spacing; }

        void SetPadding(float uniformPadding) { m_Padding = glm::vec4(uniformPadding); }
        void SetPadding(const glm::vec4& padding) { m_Padding = padding; }
        const glm::vec4& GetPadding() const { return m_Padding; }

        virtual Ref<Engivix::UI::SWidget> Build() override;

    private:
        Orientation m_Orientation;
        float m_Spacing = 0.0f;
        glm::vec4 m_Padding = glm::vec4(0.0f);
        Ref<Engivix::UI::SPanel> m_UIPanel;
    };

    class ENGIVIX_API IGUIProgressBar : public IGUIWidget {
    public:
        IGUIProgressBar(float value = 0.5f) : m_Value(value) {}

        void SetValue(float value);
        float GetValue() const { return m_Value; }

        void SetColor(const glm::vec4& color);
        const glm::vec4& GetColor() const { return m_Color; }

        void SetBindPath(const std::string& path) { m_BindPath = path; }
        const std::string& GetBindPath() const { return m_BindPath; }

        virtual Ref<Engivix::UI::SWidget> Build() override;
        virtual void Update(float deltaTime) override;

    private:
        float m_Value = 0.5f;
        std::string m_BindPath = "";
        glm::vec4 m_Color = glm::vec4(0.2f, 0.6f, 1.0f, 1.0f);
        Ref<Engivix::UI::SProgressBar> m_UIProgress;
    };

    class ENGIVIX_API IGUISlider : public IGUIWidget {
    public:
        IGUISlider(float value = 0.0f) : m_Value(value) {}

        void SetValue(float value);
        float GetValue() const { return m_Value; }

        void SetRange(float min, float max);
        float GetMin() const { return m_Min; }
        float GetMax() const { return m_Max; }

        void SetBindPath(const std::string& path) { m_BindPath = path; }
        const std::string& GetBindPath() const { return m_BindPath; }

        void SetOnValueChangedFuncName(const std::string& funcName) { m_OnValueChangedFuncName = funcName; }
        const std::string& GetOnValueChangedFuncName() const { return m_OnValueChangedFuncName; }

        void SetOnValueChanged(std::function<void(float)> callback) { m_OnValueChanged = callback; }

        virtual Ref<Engivix::UI::SWidget> Build() override;
        virtual void Update(float deltaTime) override;

    private:
        float m_Value = 0.0f;
        float m_Min = 0.0f;
        float m_Max = 1.0f;
        std::string m_BindPath = "";
        std::string m_OnValueChangedFuncName = "";
        std::function<void(float)> m_OnValueChanged;
        Ref<Engivix::UI::SSlider> m_UISlider;
    };

    class ENGIVIX_API IGUIImage : public IGUIWidget {
    public:
        IGUIImage(const std::string& texturePath = "") : m_TexturePath(texturePath) {}

        void SetTexturePath(const std::string& path);
        const std::string& GetTexturePath() const { return m_TexturePath; }

        void SetTintColor(const glm::vec4& color);
        const glm::vec4& GetTintColor() const { return m_TintColor; }

        virtual Ref<Engivix::UI::SWidget> Build() override;

    private:
        std::string m_TexturePath;
        glm::vec4 m_TintColor = glm::vec4(1.0f);
        Ref<Engivix::UI::SImage> m_UIImage;
    };

    class ENGIVIX_API IGUIInputGlyph : public IGUIWidget {
    public:
        IGUIInputGlyph(const std::string& actionName = "Interact") : m_ActionName(actionName) {}

        void SetActionName(const std::string& action);
        const std::string& GetActionName() const { return m_ActionName; }

        void SetDevice(const std::string& device);
        const std::string& GetDevice() const { return m_Device; }

        void SetButtonGlyph(const std::string& glyph);
        const std::string& GetButtonGlyph() const { return m_ButtonGlyph; }

        void SetGlyphSize(float size);
        float GetGlyphSize() const { return m_GlyphSize; }

        virtual Ref<Engivix::UI::SWidget> Build() override;

    private:
        std::string m_ActionName = "Interact";
        std::string m_Device = "Xbox";
        std::string m_ButtonGlyph = "A";
        float m_GlyphSize = 28.0f;
        Ref<Engivix::UI::SInputGlyph> m_UIGlyph;
    };

}
