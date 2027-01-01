#include "Engivix/UI/IGUI.h"
#include "Engivix/UI/UIEngine.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SProgressBar.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SInputGlyph.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBoxPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SConstraintCanvas.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    static Engivix::UI::EVisibility ParseVisibilityMode(std::string_view vis) {
        if (vis == "Hidden") return Engivix::UI::EVisibility::Hidden;
        if (vis == "Collapsed") return Engivix::UI::EVisibility::Collapsed;
        return Engivix::UI::EVisibility::Visible;
    }

    static Engivix::UI::FAnchor ToSlateAnchor(std::string_view anchorStr) {
        if (anchorStr == "TopRight")     return Engivix::UI::FAnchor::TopRight();
        if (anchorStr == "TopCenter")    return Engivix::UI::FAnchor(0.5f, 0.0f, 0.5f, 0.0f);
        if (anchorStr == "BottomLeft")   return Engivix::UI::FAnchor::BottomLeft();
        if (anchorStr == "BottomRight")  return Engivix::UI::FAnchor::BottomRight();
        if (anchorStr == "BottomCenter") return Engivix::UI::FAnchor(0.5f, 1.0f, 0.5f, 1.0f);
        if (anchorStr == "CenterLeft")   return Engivix::UI::FAnchor(0.0f, 0.5f, 0.0f, 0.5f);
        if (anchorStr == "CenterRight")  return Engivix::UI::FAnchor(1.0f, 0.5f, 1.0f, 0.5f);
        if (anchorStr == "Center")       return Engivix::UI::FAnchor::Center();
        if (anchorStr == "Fill")         return Engivix::UI::FAnchor::Fill();
        return Engivix::UI::FAnchor::TopLeft();
    }

    void IGUIWidget::SetVisibility(std::string_view visibility) {
        const std::string_view nextVis = (visibility == "Hidden" || visibility == "Collapsed") ? visibility : std::string_view("Visible");
        const bool wasVisible = (m_Visibility == "Visible");
        const bool isNextVisible = (nextVis == "Visible");
        const bool becomingVisible = (isNextVisible && !wasVisible);
        const bool becomingHidden = (!isNextVisible && wasVisible);
        m_Visibility.assign(nextVis.data(), nextVis.size());

        if (!m_UIWidget) {
            return;
        }

        if (!m_AnimatePopup) {
            m_PopupAnimState = PopupAnimState::Idle;
            m_PopupAnimProgress = (m_Visibility == "Visible") ? 1.0f : 0.0f;
            m_UIWidget->setVisibility(ParseVisibilityMode(m_Visibility));
            m_UIWidget->setOpacity(1.0f);
            m_UIWidget->setScale({ 1.0f, 1.0f });
            return;
        }

        if (becomingVisible) {
            // Preserve current progress when reopening mid-close so opening never pops abruptly
            if (m_PopupAnimState != PopupAnimState::Closing || m_PopupAnimProgress <= 0.0f) {
                m_PopupAnimProgress = 0.0f;
                m_UIWidget->setOpacity(0.0f);
                m_UIWidget->setScale({ 0.85f, 0.85f });
            }
            m_UIWidget->setVisibility(Engivix::UI::EVisibility::Visible);
            m_PopupAnimState = PopupAnimState::Opening;
        } else if (becomingHidden) {
            m_PendingHideVisibility = m_Visibility;
            // Keep painted (HitTestInvisible) while fading out & scaling down, then apply Collapsed/Hidden
            if (m_PopupAnimState == PopupAnimState::Idle) {
                m_PopupAnimProgress = 1.0f;
                m_UIWidget->setOpacity(1.0f);
                m_UIWidget->setScale({ 1.0f, 1.0f });
            }
            m_UIWidget->setVisibility(Engivix::UI::EVisibility::HitTestInvisible);
            m_PopupAnimState = PopupAnimState::Closing;
        } else if (m_Visibility != "Visible") {
            m_PendingHideVisibility = m_Visibility;
            if (m_PopupAnimState == PopupAnimState::Idle) {
                m_PopupAnimProgress = 0.0f;
                m_UIWidget->setVisibility(ParseVisibilityMode(m_Visibility));
                m_UIWidget->setOpacity(0.0f);
                m_UIWidget->setScale({ 0.85f, 0.85f });
            }
        }
    }

    void IGUIWidget::ApplyCommonWidgetProperties() {
        if (!m_UIWidget) return;
        m_PopupAnimState = PopupAnimState::Idle;
        m_PendingHideVisibility = (m_Visibility == "Hidden") ? "Hidden" : "Collapsed";
        m_UIWidget->setVisibility(ParseVisibilityMode(m_Visibility));
        if (m_Visibility == "Visible") {
            m_PopupAnimProgress = 1.0f;
            m_UIWidget->setOpacity(1.0f);
            m_UIWidget->setScale({ 1.0f, 1.0f });
        } else if (m_AnimatePopup) {
            m_PopupAnimProgress = 0.0f;
            m_UIWidget->setOpacity(0.0f);
            m_UIWidget->setScale({ 0.85f, 0.85f });
        } else {
            m_PopupAnimProgress = 0.0f;
        }
    }

    void IGUIWidget::Update(float deltaTime) {
        // Edge-triggered sync: VisibilityBindPath only drives SetVisibility when the bound boolean changes,
        // so explicit UI.SetVisible(...) calls are never overwritten every frame by a static binding.
        if (!m_VisibilityBindPath.empty()) {
            bool hasBinding = false;
            bool shouldShow = UIEngine::EvaluateBoolBinding(m_VisibilityBindPath, hasBinding);
            if (hasBinding) {
                if (!m_HasPrevBoundVisibility || shouldShow != m_PrevBoundVisibility) {
                    m_HasPrevBoundVisibility = true;
                    m_PrevBoundVisibility = shouldShow;
                    const std::string_view targetVis = shouldShow ? "Visible" : "Collapsed";
                    if (targetVis != m_Visibility) {
                        SetVisibility(targetVis);
                    }
                }
            } else {
                m_HasPrevBoundVisibility = false;
            }
        }

        if (m_AnimatePopup && m_UIWidget && m_PopupAnimState != PopupAnimState::Idle) {
            const float openDur = std::max(m_PopupAnimDuration, 0.01f);
            const float closeDur = std::max(m_PopupAnimDuration * 0.82f, 0.01f);
            const float dt = (std::isfinite(deltaTime) && deltaTime > 0.0f) ? deltaTime : 0.0f;

            if (m_PopupAnimState == PopupAnimState::Opening) {
                m_PopupAnimProgress = std::clamp(m_PopupAnimProgress + dt / openDur, 0.0f, 1.0f);
                float t = m_PopupAnimProgress;
                float inv = 1.0f - t;
                float fade = 1.0f - inv * inv * inv;
                const float c1 = 1.70158f;
                const float c3 = c1 + 1.0f;
                float tm1 = t - 1.0f;
                float back = 1.0f + c3 * (tm1 * tm1 * tm1) + c1 * (tm1 * tm1);
                float sc = 0.85f + (1.0f - 0.85f) * back;
                m_UIWidget->setOpacity(fade);
                m_UIWidget->setScale({ sc, sc });
                if (t >= 1.0f) {
                    m_PopupAnimState = PopupAnimState::Idle;
                    m_UIWidget->setOpacity(1.0f);
                    m_UIWidget->setScale({ 1.0f, 1.0f });
                }
            } else if (m_PopupAnimState == PopupAnimState::Closing) {
                m_PopupAnimProgress = std::clamp(m_PopupAnimProgress - dt / closeDur, 0.0f, 1.0f);
                float t = m_PopupAnimProgress;
                // Smooth ease-in-out fade-out + scale-down from 1.0 -> 0.85
                float smooth = t * t * (3.0f - 2.0f * t);
                float sc = 0.85f + (1.0f - 0.85f) * smooth;
                m_UIWidget->setOpacity(smooth);
                m_UIWidget->setScale({ sc, sc });
                if (t <= 0.0f) {
                    m_PopupAnimState = PopupAnimState::Idle;
                    m_UIWidget->setVisibility(ParseVisibilityMode(m_PendingHideVisibility));
                    m_UIWidget->setOpacity(0.0f);
                    m_UIWidget->setScale({ 0.85f, 0.85f });
                }
            }
        }

        const auto childrenSnapshot = m_Children;
        for (const auto& child : childrenSnapshot) {
            if (child) child->Update(deltaTime);
        }
    }

    bool IGUIWidget::ContainsDescendant(const IGUIWidget* target) const {
        if (!target) return false;
        for (const auto& child : m_Children) {
            if (!child) continue;
            if (child.get() == target || child->ContainsDescendant(target)) {
                return true;
            }
        }
        return false;
    }

    void IGUIWidget::AddChild(Ref<IGUIWidget> child) {
        if (!child || child.get() == this) return;
        if (std::find(m_Children.begin(), m_Children.end(), child) != m_Children.end()) return;
        if (child->ContainsDescendant(this)) return;
        m_Children.push_back(std::move(child));
    }

    void IGUIWidget::RemoveChild(Ref<IGUIWidget> child) {
        auto it = std::find(m_Children.begin(), m_Children.end(), child);
        if (it != m_Children.end()) {
            m_Children.erase(it);
        }
    }

    // --- IGUIBorder ---
    void IGUIBorder::SetBackgroundColor(const glm::vec4& color) {
        m_BackgroundColor = color;
        if (auto border = dynamic_pointer_cast<Engivix::UI::SBorder>(m_UIWidget)) {
            border->backgroundColor(color);
        }
    }

    void IGUIBorder::SetBorderColor(const glm::vec4& color) {
        m_BorderColor = color;
        if (auto border = dynamic_pointer_cast<Engivix::UI::SBorder>(m_UIWidget)) {
            border->borderColor(color);
        }
    }

    Ref<Engivix::UI::SWidget> IGUIBorder::Build() {
        using namespace Engivix::UI;
        auto canvasBuilder = SNew(SConstraintCanvas).hFill().vFill();
        auto canvas = dynamic_pointer_cast<SConstraintCanvas>(canvasBuilder.widget);

        if (canvas) {
            for (auto& child : m_Children) {
                if (!child) continue;
                auto childWidget = child->Build();
                if (!childWidget) continue;
                const glm::vec2 slotSize = child->HasExplicitSize() ? child->GetSize() : glm::vec2(0.0f);
                canvas->addSlot(childWidget, ToSlateAnchor(child->GetAnchor()), child->GetOffset(), slotSize, child->GetPivot());
            }
        }

        auto border = SNew(SBorder)
            .backgroundColor(m_BackgroundColor)
            .borderColor(m_BorderColor)
            .borderThickness(m_BorderThickness)
            .cornerRadius(m_CornerRadius)
            .padding(m_Padding)[
                canvasBuilder
            ].widget;

        m_UIWidget = border;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    // --- IGUICanvasPanel ---
    Ref<Engivix::UI::SWidget> IGUICanvasPanel::Build() {
        using namespace Engivix::UI;
        auto canvasBuilder = SNew(SConstraintCanvas).hFill().vFill();
        auto canvas = dynamic_pointer_cast<SConstraintCanvas>(canvasBuilder.widget);
        
        if (canvas) {
            for (auto& child : m_Children) {
                if (!child) continue;
                auto childWidget = child->Build();
                if (!childWidget) continue;
                const glm::vec2 slotSize = child->HasExplicitSize() ? child->GetSize() : glm::vec2(0.0f);
                canvas->addSlot(childWidget, ToSlateAnchor(child->GetAnchor()), child->GetOffset(), slotSize, child->GetPivot());
            }
        }
        
        m_UIPanel = canvas;
        m_UIWidget = m_UIPanel;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    // --- IGUIText ---
    void IGUIText::SetText(const std::string& text) {
        m_Text = text;
        if (m_UIText) {
            m_UIText->text(text);
        }
    }

    void IGUIText::SetFontSize(float size) {
        m_FontSize = size;
        if (m_UIText) {
            m_UIText->fontSize(size);
        }
    }

    void IGUIText::SetColor(const glm::vec4& color) {
        m_Color = color;
        if (m_UIText) {
            m_UIText->color(color);
        }
    }

    Ref<Engivix::UI::SWidget> IGUIText::Build() {
        using namespace Engivix::UI;
        m_UIText = SNew(STextBlock).text(m_Text).fontSize(m_FontSize).color(m_Color).widget;
        m_UIWidget = m_UIText;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    void IGUIText::Update(float deltaTime) {
        IGUIWidget::Update(deltaTime);
        if (!m_BindPath.empty()) {
            std::string val = UIEngine::EvaluateStringBinding(m_BindPath);
            if (val != m_Text) {
                SetText(val);
            }
        }
    }

    // --- IGUIButton ---
    void IGUIButton::SetLabel(const std::string& label) {
        m_Label = label;
        if (m_UIButton) {
            m_UIButton->text(label);
        }
    }

    void IGUIButton::SetFontSize(float size) {
        m_FontSize = size;
        if (m_UIButton) {
            m_UIButton->fontSize(size);
        }
    }

    void IGUIButton::SetColor(const glm::vec4& color) {
        m_Color = color;
        if (m_UIButton) {
            m_UIButton->color(color);
            if (m_HasExplicitHoverColor) m_UIButton->hoverColor(m_HoverColor);
            if (m_HasExplicitPressColor) m_UIButton->pressColor(m_PressColor);
        }
    }

    void IGUIButton::SetHoverColor(const glm::vec4& color) {
        m_HoverColor = color;
        m_HasExplicitHoverColor = true;
        if (m_UIButton) m_UIButton->hoverColor(color);
    }

    void IGUIButton::SetPressColor(const glm::vec4& color) {
        m_PressColor = color;
        m_HasExplicitPressColor = true;
        if (m_UIButton) m_UIButton->pressColor(color);
    }

    void IGUIButton::SetHoverScale(const glm::vec2& scale) {
        m_HoverScale = scale;
        if (m_UIButton) m_UIButton->hoverScale(scale);
    }

    void IGUIButton::SetPressScale(const glm::vec2& scale) {
        m_PressScale = scale;
        if (m_UIButton) m_UIButton->pressScale(scale);
    }

    Ref<Engivix::UI::SWidget> IGUIButton::Build() {
        using namespace Engivix::UI;

        auto builder = SNew(SButton)
            .text(m_Label)
            .fontSize(m_FontSize)
            .color(m_Color);

        WeakRef<IGUIButton> weakSelf(this);
        builder.onClicked([weakSelf]() {
            if (auto self = weakSelf.lock()) {
                if (self->m_OnClicked) self->m_OnClicked();
                if (!self->m_OnClickFuncName.empty()) {
                    UIEngine::TriggerEvent(self->m_OnClickFuncName);
                }
            }
        });

        m_UIButton = builder.widget;
        if (m_UIButton) {
            m_UIButton->hoverScale(m_HoverScale).pressScale(m_PressScale);
            if (m_HasExplicitHoverColor) m_UIButton->hoverColor(m_HoverColor);
            if (m_HasExplicitPressColor) m_UIButton->pressColor(m_PressColor);
        }
        m_UIWidget = m_UIButton;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    void IGUIButton::Update(float deltaTime) {
        IGUIWidget::Update(deltaTime);
        // Advance SButton spring animations in headless/manual UIEngine loops (windowed apps tick via UIBackend).
        if (m_UIButton && !Engivix::UI::UIApplication::isSet()) {
            const float dt = (std::isfinite(deltaTime) && deltaTime > 0.0f) ? deltaTime : 0.0f;
            m_UIButton->tick(dt);
        }
    }

    // --- IGUIBox ---
    static Engivix::UI::HAlign ParseHAlign(std::string_view align, Engivix::UI::HAlign fallback) {
        if (align == "Left")   return Engivix::UI::HAlign::Left;
        if (align == "Center") return Engivix::UI::HAlign::Center;
        if (align == "Right")  return Engivix::UI::HAlign::Right;
        if (align == "Fill")   return Engivix::UI::HAlign::Fill;
        return fallback;
    }

    static Engivix::UI::VAlign ParseVAlign(std::string_view align, Engivix::UI::VAlign fallback) {
        if (align == "Top")    return Engivix::UI::VAlign::Top;
        if (align == "Center") return Engivix::UI::VAlign::Center;
        if (align == "Bottom") return Engivix::UI::VAlign::Bottom;
        if (align == "Fill")   return Engivix::UI::VAlign::Fill;
        return fallback;
    }

    Ref<Engivix::UI::SWidget> IGUIBox::Build() {
        using namespace Engivix::UI;
        const FMargin pad(m_Padding.x, m_Padding.y, m_Padding.z, m_Padding.w);

        auto applyExplicitChildSize = [](const Ref<IGUIWidget>& child, const Ref<SWidget>& childWidget) {
            if (child->HasExplicitSize()) {
                const glm::vec2& s = child->GetSize();
                if (s.x > 0.0f) childWidget->w(s.x);
                if (s.y > 0.0f) childWidget->h(s.y);
            }
        };

        if (m_Orientation == Orientation::Vertical) {
            auto vBox = SNew(SVerticalBox).spacing(m_Spacing).padding(pad);
            for (auto& child : m_Children) {
                if (!child) continue;
                auto childWidget = child->Build();
                if (!childWidget) continue;
                applyExplicitChildSize(child, childWidget);
                auto slot = vSlot().autoHeight().content(childWidget);
                HAlign ha = ParseHAlign(child->GetHAlign(), HAlign::Center);
                if (ha == HAlign::Left) slot.hLeft();
                else if (ha == HAlign::Right) slot.hRight();
                else if (ha == HAlign::Fill) slot.hFill();
                else slot.hCenter();
                vBox + slot;
            }
            m_UIPanel = vBox.widget;
        } else {
            auto hBox = SNew(SHorizontalBox).spacing(m_Spacing).padding(pad);
            for (auto& child : m_Children) {
                if (!child) continue;
                auto childWidget = child->Build();
                if (!childWidget) continue;
                applyExplicitChildSize(child, childWidget);
                auto slot = hSlot().autoWidth().content(childWidget);
                VAlign va = ParseVAlign(child->GetVAlign(), VAlign::Center);
                if (va == VAlign::Top) slot.vTop();
                else if (va == VAlign::Bottom) slot.vBottom();
                else if (va == VAlign::Fill) slot.vFill();
                else slot.vCenter();
                hBox + slot;
            }
            m_UIPanel = hBox.widget;
        }
        
        m_UIWidget = m_UIPanel;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    // --- IGUIProgressBar ---
    void IGUIProgressBar::SetValue(float value) {
        if (!std::isfinite(value)) return;
        m_Value = std::clamp(value, 0.0f, 1.0f);
        if (m_UIProgress) m_UIProgress->value(m_Value);
    }

    void IGUIProgressBar::SetColor(const glm::vec4& color) {
        m_Color = color;
        if (m_UIProgress) m_UIProgress->color(m_Color);
    }

    Ref<Engivix::UI::SWidget> IGUIProgressBar::Build() {
        using namespace Engivix::UI;
        m_UIProgress = SNew(SProgressBar).value(m_Value).color(m_Color).widget;
        m_UIWidget = m_UIProgress;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    void IGUIProgressBar::Update(float deltaTime) {
        IGUIWidget::Update(deltaTime);
        if (!m_BindPath.empty()) {
            float val = UIEngine::EvaluateFloatBinding(m_BindPath);
            if (std::abs(val - m_Value) > 0.001f) {
                SetValue(val);
            }
        }
    }

    // --- IGUISlider ---
    void IGUISlider::SetValue(float value) {
        if (!std::isfinite(value)) return;
        const float lo = std::min(m_Min, m_Max);
        const float hi = std::max(m_Min, m_Max);
        m_Value = std::clamp(value, lo, hi);
        if (m_UISlider) m_UISlider->value(m_Value);
    }

    void IGUISlider::SetRange(float min, float max) {
        if (!std::isfinite(min)) min = 0.0f;
        if (!std::isfinite(max)) max = 1.0f;
        if (min > max) std::swap(min, max);
        m_Min = min;
        m_Max = max;
        m_Value = std::clamp(m_Value, m_Min, m_Max);
        if (m_UISlider) m_UISlider->minValue(m_Min).maxValue(m_Max).value(m_Value);
    }

    Ref<Engivix::UI::SWidget> IGUISlider::Build() {
        using namespace Engivix::UI;
        auto builder = SNew(SSlider).value(m_Value).minValue(m_Min).maxValue(m_Max);
        WeakRef<IGUISlider> weakSelf(this);
        builder.onValueChanged([weakSelf](float val) {
            if (auto self = weakSelf.lock()) {
                self->m_Value = val;
                if (self->m_OnValueChanged) self->m_OnValueChanged(val);
                if (!self->m_OnValueChangedFuncName.empty()) {
                    UIEngine::TriggerEvent(self->m_OnValueChangedFuncName);
                }
            }
        });
        m_UISlider = builder.widget;
        m_UIWidget = m_UISlider;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    void IGUISlider::Update(float deltaTime) {
        IGUIWidget::Update(deltaTime);
        if (!m_BindPath.empty() && m_UISlider && !m_UISlider->isDragging()) {
            float boundVal = UIEngine::EvaluateFloatBinding(m_BindPath);
            float clamped = std::clamp(boundVal, m_Min, m_Max);
            if (std::abs(clamped - m_Value) > 0.0005f) {
                SetValue(clamped);
            }
        }
    }

    // --- IGUIImage ---
    void IGUIImage::SetTexturePath(const std::string& path) {
        m_TexturePath = path;
        if (m_UIImage) m_UIImage->iconName(path);
    }

    void IGUIImage::SetTintColor(const glm::vec4& color) {
        m_TintColor = color;
        if (m_UIImage) m_UIImage->tint(m_TintColor);
    }

    Ref<Engivix::UI::SWidget> IGUIImage::Build() {
        using namespace Engivix::UI;
        // For now treat texturePath as iconName for simplicity
        m_UIImage = SNew(SImage).iconName(m_TexturePath).tint(m_TintColor).widget;
        m_UIWidget = m_UIImage;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

    // --- IGUIInputGlyph ---
    void IGUIInputGlyph::SetActionName(const std::string& action) {
        m_ActionName = action;
        if (m_UIGlyph) {
            m_UIGlyph->Action(action);
        }
    }

    void IGUIInputGlyph::SetDevice(const std::string& device) {
        m_Device = device;
        if (m_UIGlyph) {
            if (device == "Keyboard" || device == "PC" || device == "KeyboardMouse") {
                m_UIGlyph->OverrideDevice(Engivix::UI::EInputDeviceType::KeyboardMouse);
            } else if (device == "PlayStation" || device == "PS5" || device == "PS4") {
                m_UIGlyph->OverrideDevice(Engivix::UI::EInputDeviceType::PlayStation);
            } else if (device == "Xbox") {
                m_UIGlyph->OverrideDevice(Engivix::UI::EInputDeviceType::Xbox);
            } else if (device == "Nintendo" || device == "Switch") {
                m_UIGlyph->OverrideDevice(Engivix::UI::EInputDeviceType::Nintendo);
            } else {
                m_UIGlyph->OverrideDevice(std::nullopt);
            }
        }
    }

    void IGUIInputGlyph::SetButtonGlyph(const std::string& glyph) {
        m_ButtonGlyph = glyph;
        if (m_UIGlyph) {
            if (glyph == "A") m_UIGlyph->RawButton(Engivix::GamepadButton::A);
            else if (glyph == "B") m_UIGlyph->RawButton(Engivix::GamepadButton::B);
            else if (glyph == "X") m_UIGlyph->RawButton(Engivix::GamepadButton::X);
            else if (glyph == "Y") m_UIGlyph->RawButton(Engivix::GamepadButton::Y);
        }
    }

    void IGUIInputGlyph::SetGlyphSize(float size) {
        m_GlyphSize = size;
        if (m_UIGlyph) {
            m_UIGlyph->GlyphSize(size);
        }
    }

    Ref<Engivix::UI::SWidget> IGUIInputGlyph::Build() {
        using namespace Engivix::UI;
        auto glyph = CreateRef<SInputGlyph>();
        glyph->Action(m_ActionName);
        glyph->GlyphSize(m_GlyphSize);
        if (m_Device == "Keyboard" || m_Device == "PC" || m_Device == "KeyboardMouse") {
            glyph->OverrideDevice(EInputDeviceType::KeyboardMouse);
        } else if (m_Device == "PlayStation" || m_Device == "PS5" || m_Device == "PS4") {
            glyph->OverrideDevice(EInputDeviceType::PlayStation);
        } else if (m_Device == "Xbox") {
            glyph->OverrideDevice(EInputDeviceType::Xbox);
        } else if (m_Device == "Nintendo" || m_Device == "Switch") {
            glyph->OverrideDevice(EInputDeviceType::Nintendo);
        }
        if (!m_ButtonGlyph.empty()) {
            if (m_ButtonGlyph == "A") glyph->RawButton(Engivix::GamepadButton::A);
            else if (m_ButtonGlyph == "B") glyph->RawButton(Engivix::GamepadButton::B);
            else if (m_ButtonGlyph == "X") glyph->RawButton(Engivix::GamepadButton::X);
            else if (m_ButtonGlyph == "Y") glyph->RawButton(Engivix::GamepadButton::Y);
        }
        m_UIGlyph = glyph;
        m_UIWidget = m_UIGlyph;
        ApplyCommonWidgetProperties();
        return m_UIWidget;
    }

}
