#include "EngivixUI/Runtime/Widgets/Visual/SInputGlyph.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <cmath>
#include <algorithm>

namespace Engivix::UI {

SInputGlyph::SInputGlyph() {
    m_ListenerId = FInputGlyphManager::Get().RegisterDeviceChangeListener([this](EInputDeviceType, EInputDeviceType) {
        if (m_bAnimateOnSwitch) {
            TriggerPopAnimation();
        } else {
            invalidate(EInvalidateReason::Paint, false);
        }
    });
}

SInputGlyph::~SInputGlyph() {
    if (m_ListenerId != -1) {
        FInputGlyphManager::Get().UnregisterDeviceChangeListener(m_ListenerId);
        m_ListenerId = -1;
    }
}

void SInputGlyph::Construct(const FArguments& InArgs) {
    if (InArgs._Action.IsSet()) Action(InArgs._Action.Get());
    if (InArgs._Key.IsSet()) RawKey(InArgs._Key.Get());
    if (InArgs._Button.IsSet()) RawButton(InArgs._Button.Get());
    if (InArgs._Size.IsSet()) GlyphSize(InArgs._Size.Get());
    if (InArgs._ShowLabel.IsSet()) m_bShowLabel = InArgs._ShowLabel.Get();
    if (InArgs._Label.IsSet()) m_LabelText = InArgs._Label.Get();
    if (InArgs._AnimateOnSwitch.IsSet()) m_bAnimateOnSwitch = InArgs._AnimateOnSwitch.Get();
}

SInputGlyph& SInputGlyph::Action(const std::string& actionName) {
    m_ActionName = actionName;
    invalidate(EInvalidateReason::Layout, true);
    invalidate(EInvalidateReason::Paint, false);
    return *this;
}

SInputGlyph& SInputGlyph::RawKey(KeyCode key) {
    m_RawKey = key;
    invalidate(EInvalidateReason::Layout, true);
    invalidate(EInvalidateReason::Paint, false);
    return *this;
}

SInputGlyph& SInputGlyph::RawButton(GamepadButton button) {
    m_RawButton = button;
    invalidate(EInvalidateReason::Layout, true);
    invalidate(EInvalidateReason::Paint, false);
    return *this;
}

SInputGlyph& SInputGlyph::GlyphSize(float size) {
    m_GlyphSize = std::max(12.0f, size);
    invalidate(EInvalidateReason::Layout, true);
    invalidate(EInvalidateReason::Paint, false);
    return *this;
}

SInputGlyph& SInputGlyph::ShowLabel(bool show, const std::string& label) {
    m_bShowLabel = show;
    if (!label.empty()) m_LabelText = label;
    invalidate(EInvalidateReason::Layout, true);
    invalidate(EInvalidateReason::Paint, false);
    return *this;
}

SInputGlyph& SInputGlyph::AnimateOnSwitch(bool animate) {
    m_bAnimateOnSwitch = animate;
    return *this;
}

SInputGlyph& SInputGlyph::OverrideDevice(std::optional<EInputDeviceType> dev) {
    m_DeviceOverride = dev;
    invalidate(EInvalidateReason::Layout, true);
    invalidate(EInvalidateReason::Paint, false);
    return *this;
}

FGlyphVisual SInputGlyph::GetCurrentVisual() const {
    EInputDeviceType dev = m_DeviceOverride.value_or(FInputGlyphManager::Get().GetActiveDevice());

    if (!m_ActionName.empty()) {
        return FInputGlyphManager::Get().GetGlyphForAction(m_ActionName, dev);
    }
    if (m_RawButton != GamepadButton::Count) {
        return FInputGlyphManager::Get().GetGlyphForButton(m_RawButton, dev);
    }
    if (m_RawKey != KeyCode::Unknown) {
        return FInputGlyphManager::Get().GetGlyphForKey(m_RawKey);
    }

    FGlyphVisual fallback;
    fallback.Label = "?";
    return fallback;
}

void SInputGlyph::TriggerPopAnimation() {
    m_PopScale = 1.35f;
    m_PopVelocity = 0.0f;
    m_GlowAlpha = 1.0f;
    invalidate(EInvalidateReason::Paint, false);
}

void SInputGlyph::onTick(float deltaTime) {
    SLeafWidget::onTick(deltaTime);

    bool bNeedsRepaint = false;

    // Spring physics back to 1.0f
    if (std::abs(m_PopScale - 1.0f) > 0.001f || std::abs(m_PopVelocity) > 0.01f) {
        float stiffness = 280.0f;
        float damping = 18.0f;
        float displacement = m_PopScale - 1.0f;
        float force = -stiffness * displacement - damping * m_PopVelocity;
        
        m_PopVelocity += force * deltaTime;
        m_PopScale += m_PopVelocity * deltaTime;

        if (std::abs(m_PopScale - 1.0f) < 0.002f && std::abs(m_PopVelocity) < 0.01f) {
            m_PopScale = 1.0f;
            m_PopVelocity = 0.0f;
        }
        bNeedsRepaint = true;
    }

    // Glow fadeout
    if (m_GlowAlpha > 0.0f) {
        m_GlowAlpha = std::max(0.0f, m_GlowAlpha - deltaTime * 3.0f);
        bNeedsRepaint = true;
    }

    if (bNeedsRepaint) {
        invalidate(EInvalidateReason::Paint, false);
    }
}

glm::vec2 SInputGlyph::computeContentSize() const {
    FGlyphVisual visual = GetCurrentVisual();
    auto fr = FontManager::get().getFont();
    float w = m_GlyphSize * visual.AspectRatio;
    if (visual.Shape != EGlyphShape::Mouse && !visual.Label.empty() &&
        visual.Label != "✕" && visual.Label != "○" && visual.Label != "□" && visual.Label != "△") {
        float textW = TextUtils::measureTextWidth(fr, visual.Label);
        w = std::max(w, textW + 16.0f);
    }
    float h = m_GlyphSize;

    if (m_bShowLabel) {
        std::string label = !m_LabelText.empty() ? m_LabelText : m_ActionName;
        float textW = TextUtils::measureTextWidth(fr, label);
        w += textW + 8.0f; // 8px spacing
    }

    return glm::vec2(w, h);
}

void SInputGlyph::onPaint(const PaintContext& context) const {
    IUIRenderer& renderer = context.renderer;
    Geometry geo = getAllottedGeometry();
    glm::vec2 pos = geo.render.absolutePosition;
    glm::vec2 totalSize = geo.render.size;

    FGlyphVisual visual = GetCurrentVisual();
    auto fr = FontManager::get().getFont();

    float baseW = m_GlyphSize * visual.AspectRatio;
    if (visual.Shape != EGlyphShape::Mouse && !visual.Label.empty() &&
        visual.Label != "✕" && visual.Label != "○" && visual.Label != "□" && visual.Label != "△") {
        float labelW = TextUtils::measureTextWidth(fr, visual.Label);
        baseW = std::max(baseW, labelW + 16.0f);
    }
    float baseH = m_GlyphSize;

    float drawW = baseW * m_PopScale;
    float drawH = baseH * m_PopScale;

    // Align horizontally from pos.x (keeping pop centered around box center) and center vertically
    float glyphX = pos.x + (baseW - drawW) * 0.5f;
    float glyphY = pos.y + (totalSize.y - drawH) * 0.5f;
    glm::vec4 glyphRect(glyphX, glyphY, drawW, drawH);

    // Optional glow during device-switch pop
    if (m_GlowAlpha > 0.01f) {
        glm::vec4 glowColor = visual.AccentColor;
        glowColor.a = m_GlowAlpha * 0.45f;
        renderer.drawRoundedRect(
            glm::vec4(glyphX - 4.0f, glyphY - 4.0f, drawW + 8.0f, drawH + 8.0f),
            glowColor,
            (drawH + 8.0f) * 0.5f
        );
    }

    // 1. Render Shape
    switch (visual.Shape) {
        case EGlyphShape::Circle: {
            float radius = drawH * 0.5f;
            // Drop shadow / outer rim
            renderer.drawRoundedRect(
                glm::vec4(glyphX, glyphY + 2.0f, drawW, drawH),
                glm::vec4(0.04f, 0.04f, 0.05f, 0.8f),
                radius
            );
            // Outer ring
            renderer.drawRoundedRect(
                glyphRect,
                visual.BackgroundColor,
                radius
            );
            // Subtle top highlight
            renderer.drawRoundedRect(
                glm::vec4(glyphX + 2.0f, glyphY + 1.0f, drawW - 4.0f, drawH * 0.45f),
                glm::vec4(1.0f, 1.0f, 1.0f, 0.12f),
                radius * 0.8f
            );
            break;
        }
        case EGlyphShape::RoundedKeycap: {
            float corner = 5.0f;
            // 3D bottom bevel / keycap depth
            renderer.drawRoundedRect(
                glm::vec4(glyphX, glyphY + 3.0f, drawW, drawH),
                glm::vec4(0.08f, 0.09f, 0.11f, 1.0f),
                corner
            );
            // Keycap body
            renderer.drawRoundedRect(
                glyphRect,
                visual.BackgroundColor,
                corner
            );
            // Outline border
            renderer.drawRoundedRectStroke(
                glyphRect,
                visual.BorderColor,
                corner,
                1.0f,
                16
            );
            // Subtle top bevel highlight
            renderer.drawRect(
                glm::vec4(glyphX + 2.0f, glyphY + 1.0f, drawW - 4.0f, 1.5f),
                glm::vec4(1.0f, 1.0f, 1.0f, 0.18f)
            );
            break;
        }
        case EGlyphShape::Bumper:
        case EGlyphShape::Trigger:
        case EGlyphShape::System: {
            float corner = drawH * 0.35f;
            renderer.drawRoundedRect(
                glm::vec4(glyphX, glyphY + 2.0f, drawW, drawH),
                glm::vec4(0.05f, 0.05f, 0.06f, 0.9f),
                corner
            );
            renderer.drawRoundedRect(
                glyphRect,
                visual.BackgroundColor,
                corner
            );
            renderer.drawRoundedRectStroke(
                glyphRect,
                visual.BorderColor,
                corner,
                1.0f,
                16
            );
            break;
        }
        case EGlyphShape::Mouse: {
            DrawMouseGlyph(renderer, glyphRect, visual.MouseButtonIndex, visual.AccentColor);
            break;
        }
        default:
            renderer.drawRoundedRect(glyphRect, visual.BackgroundColor, 4.0f);
            break;
    }

    // 2. Render Symbol or Label inside the glyph
    if (visual.Shape != EGlyphShape::Mouse) {
        if (visual.Label == "✕" || visual.Label == "○" || visual.Label == "□" || visual.Label == "△") {
            DrawPlayStationSymbol(renderer, glyphRect, visual.Label, visual.TextColor);
        } else {
            float textW = TextUtils::measureTextWidth(fr, visual.Label);
            float ascent = TextUtils::getAscent(fr);
            float textX = glyphX + (drawW - textW) * 0.5f;
            // TextUtils::drawText expects baseline Y; uppercase keycaps span ~0.72 * ascent above baseline
            float textY = glyphY + (drawH + ascent * 0.72f) * 0.5f;

            TextUtils::drawText(renderer, fr, visual.Label, textX, textY, visual.TextColor);
        }
    }

    // 3. Companion Action Label Text
    if (m_bShowLabel) {
        std::string label = !m_LabelText.empty() ? m_LabelText : m_ActionName;
        float labelX = pos.x + baseW + 10.0f;
        float ascent = TextUtils::getAscent(fr);
        float descent = TextUtils::getDescent(fr);
        float labelY = pos.y + (totalSize.y + ascent + descent) * 0.5f;

        TextUtils::drawText(renderer, fr, label, labelX, labelY, glm::vec4(0.92f, 0.92f, 0.94f, 1.0f));
    }
}

void SInputGlyph::DrawPlayStationSymbol(IUIRenderer& renderer, const glm::vec4& rect, const std::string& symbol, const glm::vec4& color) const {
    glm::vec2 center(rect.x + rect.z * 0.5f, rect.y + rect.w * 0.5f);
    float size = rect.w * 0.28f;

    if (symbol == "✕") { // Cross
        renderer.drawRotatedRect(center, glm::vec2(size * 2.2f, 2.5f), 0.785398f /* 45 deg */, color);
        renderer.drawRotatedRect(center, glm::vec2(size * 2.2f, 2.5f), -0.785398f /* -45 deg */, color);
    } else if (symbol == "○") { // Circle
        renderer.drawRoundedRectStroke(
            glm::vec4(center.x - size, center.y - size, size * 2.0f, size * 2.0f),
            color, size, 2.2f, 32
        );
    } else if (symbol == "□") { // Square
        renderer.drawRoundedRectStroke(
            glm::vec4(center.x - size, center.y - size, size * 2.0f, size * 2.0f),
            color, 1.5f, 2.2f, 4
        );
    } else if (symbol == "△") { // Triangle
        glm::vec2 p0(center.x, center.y - size * 1.15f);
        glm::vec2 p1(center.x - size * 1.1f, center.y + size * 0.9f);
        glm::vec2 p2(center.x + size * 1.1f, center.y + size * 0.9f);
        // Triangle outline via solid triangle with inner cutout
        renderer.drawTriangle(p0, p1, p2, color);
        glm::vec2 ip0(center.x, center.y - size * 0.65f);
        glm::vec2 ip1(center.x - size * 0.75f, center.y + size * 0.65f);
        glm::vec2 ip2(center.x + size * 0.75f, center.y + size * 0.65f);
        renderer.drawTriangle(ip0, ip1, ip2, glm::vec4(0.12f, 0.13f, 0.15f, 1.0f));
    }
}

void SInputGlyph::DrawMouseGlyph(IUIRenderer& renderer, const glm::vec4& rect, int buttonIndex, const glm::vec4& accentColor) const {
    float w = rect.w * 0.7f;
    float h = rect.w * 0.95f;
    float x = rect.x + (rect.z - w) * 0.5f;
    float y = rect.y + (rect.w - h) * 0.5f;
    float corner = w * 0.45f;

    // Mouse body
    renderer.drawRoundedRect(glm::vec4(x, y, w, h), glm::vec4(0.16f, 0.17f, 0.20f, 1.0f), corner);
    renderer.drawRoundedRectStroke(glm::vec4(x, y, w, h), glm::vec4(0.35f, 0.38f, 0.44f, 1.0f), corner, 1.0f, 16);

    // Center divider
    renderer.drawRect(glm::vec4(x + w * 0.5f - 0.5f, y + 2.0f, 1.0f, h * 0.4f), glm::vec4(0.3f, 0.3f, 0.35f, 1.0f));

    // Highlighted button
    if (buttonIndex == 0) { // Left Click
        renderer.drawRoundedRect(
            glm::vec4(x + 1.5f, y + 1.5f, w * 0.48f - 1.5f, h * 0.38f),
            accentColor,
            corner * 0.6f
        );
    } else if (buttonIndex == 1) { // Right Click
        renderer.drawRoundedRect(
            glm::vec4(x + w * 0.5f + 0.5f, y + 1.5f, w * 0.48f - 1.5f, h * 0.38f),
            accentColor,
            corner * 0.6f
        );
    } else if (buttonIndex == 2) { // Middle Click
        renderer.drawRoundedRect(
            glm::vec4(x + w * 0.5f - 1.5f, y + 4.0f, 3.0f, h * 0.25f),
            accentColor,
            1.5f
        );
    }
}

} // namespace Engivix::UI
