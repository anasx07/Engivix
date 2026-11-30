#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SLeafWidget.h"
#include "EngivixUI/Runtime/Input/InputGlyphManager.h"
#include "EngivixUI/Runtime/Data/Attribute.h"
#include <string>
#include <optional>

namespace Engivix::UI {

// ============================================================================
// SInputGlyph - Dynamic Auto-Switching Input Icon & Action Prompt Widget
// ============================================================================
class ENG_UI_CORE_API SInputGlyph : public SLeafWidget {
public:
    SInputGlyph();
    virtual ~SInputGlyph() override;

    SLATE_BEGIN_ARGS(SInputGlyph)
        : _Action("")
        , _Key(KeyCode::Unknown)
        , _Button(GamepadButton::Count)
        , _Size(28.0f)
        , _ShowLabel(false)
        , _Label("")
        , _AnimateOnSwitch(true)
    {}
        SLATE_ATTRIBUTE(std::string, Action)
        SLATE_ATTRIBUTE(KeyCode, Key)
        SLATE_ATTRIBUTE(GamepadButton, Button)
        SLATE_ATTRIBUTE(float, Size)
        SLATE_ATTRIBUTE(bool, ShowLabel)
        SLATE_ATTRIBUTE(std::string, Label)
        SLATE_ATTRIBUTE(bool, AnimateOnSwitch)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);

    // Chaining methods
    SInputGlyph& Action(const std::string& actionName);
    SInputGlyph& RawKey(KeyCode key);
    SInputGlyph& RawButton(GamepadButton button);
    SInputGlyph& GlyphSize(float size);
    SInputGlyph& ShowLabel(bool show, const std::string& label = "");
    SInputGlyph& AnimateOnSwitch(bool animate);
    SInputGlyph& OverrideDevice(std::optional<EInputDeviceType> dev);

    // Layout & Painting
    virtual glm::vec2 computeContentSize() const override;
    virtual void onPaint(const PaintContext& context) const override;
    virtual void onTick(float deltaTime) override;

    // Trigger visual punch / pop feedback
    void TriggerPopAnimation();

    FGlyphVisual GetCurrentVisual() const;

private:
    std::string m_ActionName;
    KeyCode m_RawKey = KeyCode::Unknown;
    GamepadButton m_RawButton = GamepadButton::Count;
    float m_GlyphSize = 28.0f;
    bool m_bShowLabel = false;
    std::string m_LabelText;
    bool m_bAnimateOnSwitch = true;
    std::optional<EInputDeviceType> m_DeviceOverride;

    int m_ListenerId = -1;

    // Pop scale & glow animation
    float m_PopScale = 1.0f;
    float m_PopVelocity = 0.0f;
    float m_GlowAlpha = 0.0f;

    void DrawPlayStationSymbol(IUIRenderer& renderer, const glm::vec4& rect, const std::string& symbol, const glm::vec4& color) const;
    void DrawMouseGlyph(IUIRenderer& renderer, const glm::vec4& rect, int buttonIndex, const glm::vec4& color) const;
};

} // namespace Engivix::UI
