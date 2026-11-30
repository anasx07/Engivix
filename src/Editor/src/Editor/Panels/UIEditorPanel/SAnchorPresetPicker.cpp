#include "SAnchorPresetPicker.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Core/Geometry/Geometry.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Interfaces/IFontRenderer.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"

namespace Engivix {

SAnchorPresetPicker::SAnchorPresetPicker() {
    m_TileSize = 54.0f;
    m_TileSpacing = 4.0f;
    m_Padding = 10.0f;
}

void SAnchorPresetPicker::Construct(const FArguments& InArgs) {
    m_OnPresetSelected = InArgs._OnPresetSelected;
}

Engivix::UI::FAnchor SAnchorPresetPicker::GetAnchorForPreset(EAnchorPreset preset) {
    switch (preset) {
        case EAnchorPreset::TopLeft:       return Engivix::UI::FAnchor(0.0f, 0.0f, 0.0f, 0.0f);
        case EAnchorPreset::TopCenter:     return Engivix::UI::FAnchor(0.5f, 0.0f, 0.5f, 0.0f);
        case EAnchorPreset::TopRight:      return Engivix::UI::FAnchor(1.0f, 0.0f, 1.0f, 0.0f);
        case EAnchorPreset::TopStretch:    return Engivix::UI::FAnchor(0.0f, 0.0f, 1.0f, 0.0f);

        case EAnchorPreset::CenterLeft:    return Engivix::UI::FAnchor(0.0f, 0.5f, 0.0f, 0.5f);
        case EAnchorPreset::Center:        return Engivix::UI::FAnchor(0.5f, 0.5f, 0.5f, 0.5f);
        case EAnchorPreset::CenterRight:   return Engivix::UI::FAnchor(1.0f, 0.5f, 1.0f, 0.5f);
        case EAnchorPreset::CenterStretch: return Engivix::UI::FAnchor(0.0f, 0.5f, 1.0f, 0.5f);

        case EAnchorPreset::BottomLeft:    return Engivix::UI::FAnchor(0.0f, 1.0f, 0.0f, 1.0f);
        case EAnchorPreset::BottomCenter:  return Engivix::UI::FAnchor(0.5f, 1.0f, 0.5f, 1.0f);
        case EAnchorPreset::BottomRight:   return Engivix::UI::FAnchor(1.0f, 1.0f, 1.0f, 1.0f);
        case EAnchorPreset::BottomStretch: return Engivix::UI::FAnchor(0.0f, 1.0f, 1.0f, 1.0f);

        case EAnchorPreset::StretchLeft:   return Engivix::UI::FAnchor(0.0f, 0.0f, 0.0f, 1.0f);
        case EAnchorPreset::StretchCenter: return Engivix::UI::FAnchor(0.5f, 0.0f, 0.5f, 1.0f);
        case EAnchorPreset::StretchRight:  return Engivix::UI::FAnchor(1.0f, 0.0f, 1.0f, 1.0f);
        case EAnchorPreset::FullStretch:   return Engivix::UI::FAnchor(0.0f, 0.0f, 1.0f, 1.0f);
    }
    return Engivix::UI::FAnchor(0.0f, 0.0f, 0.0f, 0.0f);
}

glm::vec2 SAnchorPresetPicker::GetDefaultAlignmentForPreset(EAnchorPreset preset) {
    switch (preset) {
        case EAnchorPreset::TopLeft:       return glm::vec2(0.0f, 0.0f);
        case EAnchorPreset::TopCenter:     return glm::vec2(0.5f, 0.0f);
        case EAnchorPreset::TopRight:      return glm::vec2(1.0f, 0.0f);
        case EAnchorPreset::TopStretch:    return glm::vec2(0.5f, 0.0f);

        case EAnchorPreset::CenterLeft:    return glm::vec2(0.0f, 0.5f);
        case EAnchorPreset::Center:        return glm::vec2(0.5f, 0.5f);
        case EAnchorPreset::CenterRight:   return glm::vec2(1.0f, 0.5f);
        case EAnchorPreset::CenterStretch: return glm::vec2(0.5f, 0.5f);

        case EAnchorPreset::BottomLeft:    return glm::vec2(0.0f, 1.0f);
        case EAnchorPreset::BottomCenter:  return glm::vec2(0.5f, 1.0f);
        case EAnchorPreset::BottomRight:   return glm::vec2(1.0f, 1.0f);
        case EAnchorPreset::BottomStretch: return glm::vec2(0.5f, 1.0f);

        case EAnchorPreset::StretchLeft:   return glm::vec2(0.0f, 0.5f);
        case EAnchorPreset::StretchCenter: return glm::vec2(0.5f, 0.5f);
        case EAnchorPreset::StretchRight:  return glm::vec2(1.0f, 0.5f);
        case EAnchorPreset::FullStretch:   return glm::vec2(0.5f, 0.5f);
    }
    return glm::vec2(0.0f, 0.0f);
}

const char* SAnchorPresetPicker::GetPresetName(EAnchorPreset preset) {
    switch (preset) {
        case EAnchorPreset::TopLeft:       return "Top Left";
        case EAnchorPreset::TopCenter:     return "Top Center";
        case EAnchorPreset::TopRight:      return "Top Right";
        case EAnchorPreset::TopStretch:    return "Top Stretch (Horizontal)";

        case EAnchorPreset::CenterLeft:    return "Center Left";
        case EAnchorPreset::Center:        return "Center";
        case EAnchorPreset::CenterRight:   return "Center Right";
        case EAnchorPreset::CenterStretch: return "Center Stretch (Horizontal)";

        case EAnchorPreset::BottomLeft:    return "Bottom Left";
        case EAnchorPreset::BottomCenter:  return "Bottom Center";
        case EAnchorPreset::BottomRight:   return "Bottom Right";
        case EAnchorPreset::BottomStretch: return "Bottom Stretch (Horizontal)";

        case EAnchorPreset::StretchLeft:   return "Stretch Left (Vertical)";
        case EAnchorPreset::StretchCenter: return "Stretch Center (Vertical)";
        case EAnchorPreset::StretchRight:  return "Stretch Right (Vertical)";
        case EAnchorPreset::FullStretch:   return "Full Stretch (Fill Parent)";
    }
    return "Unknown";
}

glm::vec2 SAnchorPresetPicker::computeDesiredSize() const {
    float width = 4 * m_TileSize + 3 * m_TileSpacing + 2 * m_Padding;
    float height = 4 * m_TileSize + 3 * m_TileSpacing + 2 * m_Padding + 46.0f; // Extra space for header/footer
    return glm::vec2(width, height);
}

void SAnchorPresetPicker::DrawPresetTile(Engivix::UI::IUIRenderer& renderer, const glm::vec4& tileRect, EAnchorPreset preset, bool bHovered) const {
    // 1. Tile Background & Border
    glm::vec4 bgColor = bHovered ? glm::vec4(0.20f, 0.25f, 0.32f, 1.0f) : glm::vec4(0.12f, 0.12f, 0.14f, 1.0f);
    glm::vec4 borderColor = bHovered ? glm::vec4(0.0f, 0.65f, 1.0f, 1.0f) : glm::vec4(0.22f, 0.22f, 0.25f, 1.0f);
    
    renderer.drawRoundedRect(tileRect, bgColor, 4.0f, 16);
    renderer.drawRoundedRectStroke(tileRect, borderColor, 4.0f, bHovered ? 1.5f : 1.0f, 16);

    // 2. Parent simulation container (grey dashed / inset box)
    float pad = 6.0f;
    glm::vec4 canvasSim = {
        tileRect.x + pad,
        tileRect.y + pad,
        tileRect.z - pad * 2.0f,
        tileRect.w - pad * 2.0f
    };
    renderer.drawRectOutline(canvasSim, glm::vec4(0.35f, 0.35f, 0.38f, 0.6f), 1.0f);

    // 3. Child widget simulation (blue box)
    Engivix::UI::FAnchor anchor = GetAnchorForPreset(preset);
    glm::vec2 align = GetDefaultAlignmentForPreset(preset);

    glm::vec4 childRect;
    float childW = 14.0f;
    float childH = 10.0f;

    if (anchor.isStretchingX()) {
        childRect.x = canvasSim.x + 3.0f;
        childRect.z = canvasSim.z - 6.0f;
    } else {
        float cx = canvasSim.x + anchor.min.x * canvasSim.z;
        childRect.x = cx - align.x * childW;
        childRect.z = childW;
    }

    if (anchor.isStretchingY()) {
        childRect.y = canvasSim.y + 3.0f;
        childRect.w = canvasSim.w - 6.0f;
    } else {
        float cy = canvasSim.y + anchor.min.y * canvasSim.w;
        childRect.y = cy - align.y * childH;
        childRect.w = childH;
    }

    // Draw child widget rectangle
    glm::vec4 childColor = bHovered ? glm::vec4(0.15f, 0.68f, 1.0f, 0.95f) : glm::vec4(0.22f, 0.52f, 0.85f, 0.8f);
    renderer.drawRoundedRect(childRect, childColor, 2.0f, 8);
    renderer.drawRoundedRectStroke(childRect, glm::vec4(1.0f, 1.0f, 1.0f, 0.8f), 2.0f, 1.0f, 8);

    // 4. Anchor representation (yellow/orange crosses or cloverleaf points)
    glm::vec4 anchorColor = glm::vec4(1.0f, 0.85f, 0.1f, 1.0f);
    auto drawAnchorDot = [&](const glm::vec2& pt) {
        renderer.drawRect({pt.x - 2.0f, pt.y - 2.0f, 4.0f, 4.0f}, anchorColor);
        renderer.drawRect({pt.x - 1.0f, pt.y - 4.0f, 2.0f, 8.0f}, anchorColor);
        renderer.drawRect({pt.x - 4.0f, pt.y - 1.0f, 8.0f, 2.0f}, anchorColor);
    };

    glm::vec2 pMin = { canvasSim.x + anchor.min.x * canvasSim.z, canvasSim.y + anchor.min.y * canvasSim.w };
    glm::vec2 pMax = { canvasSim.x + anchor.max.x * canvasSim.z, canvasSim.y + anchor.max.y * canvasSim.w };

    if (anchor.min == anchor.max) {
        drawAnchorDot(pMin);
    } else {
        drawAnchorDot(pMin);
        drawAnchorDot(pMax);
        if (anchor.isStretchingX() && anchor.isStretchingY()) {
            drawAnchorDot({pMax.x, pMin.y});
            drawAnchorDot({pMin.x, pMax.y});
        }
    }
}

void SAnchorPresetPicker::onPaint(const Engivix::UI::PaintContext& context) const {
    glm::vec2 basePos = context.parentGeometry.absolutePosition();
    glm::vec2 size = computeDesiredSize();

    // Main popup panel background
    glm::vec4 panelRect = {basePos.x, basePos.y, size.x, size.y};
    context.renderer.drawRoundedRect(panelRect, glm::vec4(0.10f, 0.10f, 0.12f, 0.98f), 6.0f, 16);
    context.renderer.drawRoundedRectStroke(panelRect, glm::vec4(0.28f, 0.28f, 0.32f, 1.0f), 6.0f, 1.0f, 16);

    // Draw header instructions bar
    glm::vec4 headerRect = {basePos.x + m_Padding, basePos.y + 6.0f, size.x - m_Padding * 2.0f, 18.0f};
    context.renderer.drawRoundedRect(headerRect, glm::vec4(0.15f, 0.15f, 0.18f, 1.0f), 3.0f, 8);

    // Draw 4x4 matrix of tiles
    float gridStartY = basePos.y + 28.0f;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            int index = row * 4 + col;
            EAnchorPreset preset = static_cast<EAnchorPreset>(index);

            glm::vec4 tileRect = {
                basePos.x + m_Padding + col * (m_TileSize + m_TileSpacing),
                gridStartY + row * (m_TileSize + m_TileSpacing),
                m_TileSize,
                m_TileSize
            };

            bool bHovered = (m_HoveredTile == index);
            DrawPresetTile(context.renderer, tileRect, preset, bHovered);
        }
    }

    // Bottom tooltip / feedback status bar
    float footerY = gridStartY + 4 * (m_TileSize + m_TileSpacing) + 2.0f;
    glm::vec4 footerRect = {basePos.x + m_Padding, footerY, size.x - m_Padding * 2.0f, 16.0f};
    context.renderer.drawRoundedRect(footerRect, glm::vec4(0.08f, 0.08f, 0.10f, 1.0f), 3.0f, 8);

    if (m_HoveredTile >= 0 && m_HoveredTile < 16) {
        // Highlighting active preset name
        // (Visualized with a subtle colored active pip)
        context.renderer.drawRect({footerRect.x + 4.0f, footerRect.y + 4.0f, 8.0f, 8.0f}, glm::vec4(0.0f, 0.75f, 1.0f, 1.0f));
    }
}

Engivix::UI::FReply SAnchorPresetPicker::onMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
    glm::vec2 basePos = myGeometry.absolutePosition();
    float gridStartY = basePos.y + 28.0f;

    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            glm::vec4 tileRect = {
                basePos.x + m_Padding + col * (m_TileSize + m_TileSpacing),
                gridStartY + row * (m_TileSize + m_TileSpacing),
                m_TileSize,
                m_TileSize
            };

            if (mouseEvent.position.x >= tileRect.x && mouseEvent.position.x <= tileRect.x + tileRect.z &&
                mouseEvent.position.y >= tileRect.y && mouseEvent.position.y <= tileRect.y + tileRect.w) {
                
                int index = row * 4 + col;
                EAnchorPreset preset = static_cast<EAnchorPreset>(index);
                auto anchor = GetAnchorForPreset(preset);

                bool bSetAlignment = mouseEvent.hasShift();
                bool bZeroOffsets = mouseEvent.hasCtrl();

                if (m_OnPresetSelected) {
                    m_OnPresetSelected(preset, anchor, bSetAlignment, bZeroOffsets);
                }
                return Engivix::UI::FReply::Handled();
            }
        }
    }

    return Engivix::UI::FReply::Unhandled();
}

void SAnchorPresetPicker::onMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
    glm::vec2 basePos = myGeometry.absolutePosition();
    float gridStartY = basePos.y + 28.0f;

    int newHover = -1;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            glm::vec4 tileRect = {
                basePos.x + m_Padding + col * (m_TileSize + m_TileSpacing),
                gridStartY + row * (m_TileSize + m_TileSpacing),
                m_TileSize,
                m_TileSize
            };

            if (mouseEvent.position.x >= tileRect.x && mouseEvent.position.x <= tileRect.x + tileRect.z &&
                mouseEvent.position.y >= tileRect.y && mouseEvent.position.y <= tileRect.y + tileRect.w) {
                newHover = row * 4 + col;
                break;
            }
        }
        if (newHover != -1) break;
    }

    if (newHover != m_HoveredTile) {
        m_HoveredTile = newHover;
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
    }
}

void SAnchorPresetPicker::onMouseLeave(const Engivix::UI::FMouseEvent& mouseEvent) {
    if (m_HoveredTile != -1) {
        m_HoveredTile = -1;
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
    }
}

} // namespace Engivix
