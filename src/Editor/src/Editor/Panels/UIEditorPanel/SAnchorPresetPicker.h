#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Layout/SConstraintCanvas.h"
#include <functional>
#include <vector>

namespace Engivix {

// ============================================================================
// EAnchorPreset - The 16 industry-standard Anchor presets from Unreal Engine
// ============================================================================
enum class EAnchorPreset : uint8_t {
    TopLeft,
    TopCenter,
    TopRight,
    TopStretch,

    CenterLeft,
    Center,
    CenterRight,
    CenterStretch,

    BottomLeft,
    BottomCenter,
    BottomRight,
    BottomStretch,

    StretchLeft,
    StretchCenter,
    StretchRight,
    FullStretch
};

// ============================================================================
// SAnchorPresetPicker - Visual 4x4 matrix anchor preset selector
// ============================================================================
class ENG_EDITOR_CORE_API SAnchorPresetPicker : public Engivix::UI::SCompoundWidget {
public:
    using FOnPresetSelected = std::function<void(EAnchorPreset preset, const Engivix::UI::FAnchor& anchor, bool bSetAlignment, bool bZeroOffsets)>;

    SAnchorPresetPicker();
    virtual ~SAnchorPresetPicker() override = default;

    SLATE_BEGIN_ARGS(SAnchorPresetPicker) {}
        SLATE_EVENT(FOnPresetSelected, OnPresetSelected)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);

    void SetOnPresetSelected(FOnPresetSelected callback) {
        m_OnPresetSelected = std::move(callback);
    }

    SAnchorPresetPicker& OnPresetSelected(FOnPresetSelected callback) {
        m_OnPresetSelected = std::move(callback);
        return *this;
    }

    static Engivix::UI::FAnchor GetAnchorForPreset(EAnchorPreset preset);
    static glm::vec2 GetDefaultAlignmentForPreset(EAnchorPreset preset);
    static const char* GetPresetName(EAnchorPreset preset);

    virtual void onPaint(const Engivix::UI::PaintContext& context) const override;
    virtual glm::vec2 computeDesiredSize() const override;

    virtual Engivix::UI::FReply onMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
    virtual void onMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
    virtual void onMouseLeave(const Engivix::UI::FMouseEvent& mouseEvent) override;

private:
    FOnPresetSelected m_OnPresetSelected;
    int m_HoveredTile = -1;

    // Tile grid sizing
    float m_TileSize = 54.0f;
    float m_TileSpacing = 4.0f;
    float m_Padding = 8.0f;

    void DrawPresetTile(Engivix::UI::IUIRenderer& renderer, const glm::vec4& tileRect, EAnchorPreset preset, bool bHovered) const;
};

} // namespace Engivix
