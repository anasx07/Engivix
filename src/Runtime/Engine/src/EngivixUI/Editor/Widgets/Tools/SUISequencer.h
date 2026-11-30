#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Animation/UISequencer.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include <memory>
#include <string>

namespace Engivix::UI {

// ============================================================================
// SUISequencer - Visual Slate Timeline & Curve Animation Editor Widget
// ============================================================================
class ENG_UI_EDITOR_API SUISequencer : public SCompoundWidget {
public:
    SUISequencer();
    virtual ~SUISequencer() override = default;

    SLATE_BEGIN_ARGS(SUISequencer)
        : _Sequencer(nullptr)
    {}
        SLATE_ARGUMENT(std::shared_ptr<FUISequencer>, Sequencer)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);

    // Target Sequence
    void SetSequencer(std::shared_ptr<FUISequencer> sequencer);
    SUISequencer& Sequencer(std::shared_ptr<FUISequencer> sequencer) {
        SetSequencer(sequencer);
        return *this;
    }
    std::shared_ptr<FUISequencer> GetSequencer() const { return m_Sequencer; }

    // Playback Controls
    void Play();
    void Pause();
    void Stop();
    void TogglePlayPause();
    void SetLoop(bool bLoop);
    bool IsLooping() const;

    // Timeline Zoom & Pan
    float GetPixelsPerSecond() const { return m_PixelsPerSecond; }
    void SetPixelsPerSecond(float pps) { m_PixelsPerSecond = std::clamp(pps, 20.0f, 1000.0f); }

    // Widget Lifecycle
    virtual void onTick(float deltaTime) override;
    virtual void onPaint(const PaintContext& context) const override;
    virtual glm::vec2 computeDesiredSize() const override;

    // Input Handling
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) override;

    // Selected Track & Keyframe
    int GetSelectedTrackIndex() const { return m_SelectedTrackIndex; }
    int GetSelectedKeyframeIndex() const { return m_SelectedKeyframeIndex; }
    void SelectKeyframe(int trackIndex, int keyframeIndex);
    void DeleteSelectedKeyframe();
    void SetSelectedKeyframeEasing(EEasing easing);

    // Quick Add
    void AddKeyframeAtPlayhead(int trackIndex);

    // Target Widget Synchronization
    void SetSelectedWidgetName(const std::string& name) { m_SelectedWidgetName = name; }
    const std::string& GetSelectedWidgetName() const { return m_SelectedWidgetName; }

private:
    std::shared_ptr<FUISequencer> m_Sequencer;
    std::string m_SelectedWidgetName;

    // Layout configuration
    float m_HeaderHeight = 36.0f;
    float m_RulerHeight = 24.0f;
    float m_TrackListWidth = 220.0f;
    float m_TrackHeight = 32.0f;
    float m_FooterHeight = 30.0f;

    // Timeline view settings
    float m_PixelsPerSecond = 140.0f;
    float m_TimelineScrollX = 0.0f;

    // Interaction state
    bool m_bScrubbing = false;
    bool m_bDraggingKeyframe = false;
    int m_SelectedTrackIndex = -1;
    int m_SelectedKeyframeIndex = -1;

    // Helper coordinate conversion
    float TimeToPixel(float time) const;
    float PixelToTime(float pixel) const;

    // Painting helpers
    void DrawTransportBar(IUIRenderer& renderer, const glm::vec4& barRect) const;
    void DrawTimeRuler(IUIRenderer& renderer, const glm::vec4& rulerRect) const;
    void DrawTrackList(IUIRenderer& renderer, const glm::vec4& listRect) const;
    void DrawKeyframeCanvas(IUIRenderer& renderer, const glm::vec4& canvasRect) const;
    void DrawPlayhead(IUIRenderer& renderer, const glm::vec4& canvasRect, float timelineStartX) const;
    void DrawFooterInspector(IUIRenderer& renderer, const glm::vec4& footerRect) const;
};

} // namespace Engivix::UI
