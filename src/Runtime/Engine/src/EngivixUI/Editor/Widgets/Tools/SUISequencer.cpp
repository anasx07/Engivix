#include "EngivixUI/Editor/Widgets/Tools/SUISequencer.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Text/TextUtils.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include <iomanip>
#include <sstream>
#include <cmath>
#include <algorithm>

namespace Engivix::UI {

SUISequencer::SUISequencer() {
    // Create demo sequence if none assigned
    m_Sequencer = FUISequencer::Create("DemoUIAnimation", 3.0f);
    m_Sequencer->SetPlaybackMode(ESequencePlaybackMode::Loop);

    // Track 1: Translation (X, Y)
    auto trackTrans = m_Sequencer->AddTrack("Widget_Banner", EUISequencerProperty::Translation);
    trackTrans->AddKeyframe(FUIKeyframe(0.0f, glm::vec2(0.0f, -120.0f), EEasing::EaseOutBack));
    trackTrans->AddKeyframe(FUIKeyframe(0.8f, glm::vec2(0.0f, 0.0f), EEasing::EaseInOutQuad));
    trackTrans->AddKeyframe(FUIKeyframe(2.2f, glm::vec2(0.0f, 0.0f), EEasing::EaseInCubic));
    trackTrans->AddKeyframe(FUIKeyframe(3.0f, glm::vec2(0.0f, -120.0f), EEasing::Linear));

    // Track 2: Opacity
    auto trackOpac = m_Sequencer->AddTrack("Widget_Banner", EUISequencerProperty::Opacity);
    trackOpac->AddKeyframe(FUIKeyframe(0.0f, 0.0f, EEasing::EaseOutQuad));
    trackOpac->AddKeyframe(FUIKeyframe(0.5f, 1.0f, EEasing::Linear));
    trackOpac->AddKeyframe(FUIKeyframe(2.4f, 1.0f, EEasing::EaseInQuad));
    trackOpac->AddKeyframe(FUIKeyframe(3.0f, 0.0f, EEasing::Linear));

    // Track 3: Scale
    auto trackScale = m_Sequencer->AddTrack("Button_Start", EUISequencerProperty::Scale);
    trackScale->AddKeyframe(FUIKeyframe(0.0f, glm::vec2(0.0f), EEasing::EaseOutBack));
    trackScale->AddKeyframe(FUIKeyframe(0.9f, glm::vec2(1.0f), EEasing::EaseInOutQuad));
    trackScale->AddKeyframe(FUIKeyframe(1.5f, glm::vec2(1.1f), EEasing::EaseInOutQuad));
    trackScale->AddKeyframe(FUIKeyframe(2.1f, glm::vec2(1.0f), EEasing::Linear));
}

void SUISequencer::Construct(const FArguments& InArgs) {
    if (InArgs._Sequencer) {
        m_Sequencer = InArgs._Sequencer;
    }
}

void SUISequencer::SetSequencer(std::shared_ptr<FUISequencer> sequencer) {
    m_Sequencer = sequencer;
    m_SelectedTrackIndex = -1;
    m_SelectedKeyframeIndex = -1;
    invalidate(EInvalidateReason::Paint, false);
}

void SUISequencer::Play() {
    if (m_Sequencer) m_Sequencer->Play();
}

void SUISequencer::Pause() {
    if (m_Sequencer) m_Sequencer->Pause();
}

void SUISequencer::Stop() {
    if (m_Sequencer) m_Sequencer->Stop();
    invalidate(EInvalidateReason::Paint, false);
}

void SUISequencer::TogglePlayPause() {
    if (m_Sequencer) {
        m_Sequencer->TogglePlayPause();
    }
}

void SUISequencer::SetLoop(bool bLoop) {
    if (m_Sequencer) {
        m_Sequencer->SetPlaybackMode(bLoop ? ESequencePlaybackMode::Loop : ESequencePlaybackMode::Once);
    }
}

bool SUISequencer::IsLooping() const {
    return m_Sequencer && m_Sequencer->GetPlaybackMode() == ESequencePlaybackMode::Loop;
}

float SUISequencer::TimeToPixel(float time) const {
    return m_TrackListWidth + (time * m_PixelsPerSecond) - m_TimelineScrollX;
}

float SUISequencer::PixelToTime(float pixel) const {
    return (pixel - m_TrackListWidth + m_TimelineScrollX) / m_PixelsPerSecond;
}

void SUISequencer::onTick(float deltaTime) {
    SCompoundWidget::onTick(deltaTime);

    if (m_Sequencer && m_Sequencer->IsPlaying()) {
        m_Sequencer->Tick(deltaTime);
        invalidate(EInvalidateReason::Paint, false);
    }
}

glm::vec2 SUISequencer::computeDesiredSize() const {
    return glm::vec2(720.0f, 320.0f);
}

void SUISequencer::SelectKeyframe(int trackIndex, int keyframeIndex) {
    m_SelectedTrackIndex = trackIndex;
    m_SelectedKeyframeIndex = keyframeIndex;
    invalidate(EInvalidateReason::Paint, false);
}

void SUISequencer::DeleteSelectedKeyframe() {
    if (!m_Sequencer) return;
    auto& tracks = m_Sequencer->GetTracks();
    if (m_SelectedTrackIndex >= 0 && m_SelectedTrackIndex < static_cast<int>(tracks.size())) {
        tracks[m_SelectedTrackIndex]->RemoveKeyframe(m_SelectedKeyframeIndex);
        m_SelectedKeyframeIndex = -1;
        invalidate(EInvalidateReason::Paint, false);
    }
}

void SUISequencer::SetSelectedKeyframeEasing(EEasing easing) {
    if (!m_Sequencer) return;
    auto& tracks = m_Sequencer->GetTracks();
    if (m_SelectedTrackIndex >= 0 && m_SelectedTrackIndex < static_cast<int>(tracks.size())) {
        auto& kfs = tracks[m_SelectedTrackIndex]->GetKeyframes();
        if (m_SelectedKeyframeIndex >= 0 && m_SelectedKeyframeIndex < static_cast<int>(kfs.size())) {
            kfs[m_SelectedKeyframeIndex].EasingMode = easing;
            invalidate(EInvalidateReason::Paint, false);
        }
    }
}

void SUISequencer::AddKeyframeAtPlayhead(int trackIndex) {
    if (!m_Sequencer) return;
    auto& tracks = m_Sequencer->GetTracks();
    if (trackIndex >= 0 && trackIndex < static_cast<int>(tracks.size())) {
        float time = m_Sequencer->GetCurrentTime();
        auto track = tracks[trackIndex];
        switch (track->GetProperty()) {
            case EUISequencerProperty::Opacity:
            case EUISequencerProperty::Rotation:
                track->AddKeyframe(FUIKeyframe(time, 1.0f));
                break;
            case EUISequencerProperty::Translation:
            case EUISequencerProperty::Scale:
            case EUISequencerProperty::Size:
                track->AddKeyframe(FUIKeyframe(time, glm::vec2(1.0f)));
                break;
            case EUISequencerProperty::Color:
                track->AddKeyframe(FUIKeyframe(time, glm::vec4(1.0f)));
                break;
            case EUISequencerProperty::Event:
                track->AddKeyframe(FUIKeyframe(time, "TriggerEvent"));
                break;
        }
        invalidate(EInvalidateReason::Paint, false);
    }
}

// ============================================================================
// Painting
// ============================================================================

void SUISequencer::onPaint(const PaintContext& context) const {
    IUIRenderer& renderer = context.renderer;
    Geometry geo = getAllottedGeometry();
    glm::vec2 pos = geo.render.absolutePosition;
    glm::vec2 size = geo.render.size;

    // Overall Dark Editor Background
    renderer.drawRect(glm::vec4(pos.x, pos.y, size.x, size.y), glm::vec4(0.12f, 0.13f, 0.15f, 1.0f));

    // 1. Header Transport Bar
    glm::vec4 headerRect(pos.x, pos.y, size.x, m_HeaderHeight);
    DrawTransportBar(renderer, headerRect);

    // 2. Timeline Time Ruler
    glm::vec4 rulerRect(pos.x + m_TrackListWidth, pos.y + m_HeaderHeight, size.x - m_TrackListWidth, m_RulerHeight);
    DrawTimeRuler(renderer, rulerRect);

    // 3. Track List Panel (Left)
    float contentY = pos.y + m_HeaderHeight + m_RulerHeight;
    float contentH = size.y - m_HeaderHeight - m_RulerHeight - m_FooterHeight;
    glm::vec4 trackListRect(pos.x, contentY, m_TrackListWidth, contentH);
    DrawTrackList(renderer, trackListRect);

    // 4. Keyframe Canvas (Center/Right)
    glm::vec4 canvasRect(pos.x + m_TrackListWidth, contentY, size.x - m_TrackListWidth, contentH);
    DrawKeyframeCanvas(renderer, canvasRect);

    // 5. Playhead
    DrawPlayhead(renderer, canvasRect, pos.x + m_TrackListWidth);

    // 6. Footer Inspector
    glm::vec4 footerRect(pos.x, pos.y + size.y - m_FooterHeight, size.x, m_FooterHeight);
    DrawFooterInspector(renderer, footerRect);

    // Outer Border
    renderer.drawRectOutline(glm::vec4(pos.x, pos.y, size.x, size.y), glm::vec4(0.24f, 0.26f, 0.30f, 1.0f), 1.0f);
}

void SUISequencer::DrawTransportBar(IUIRenderer& renderer, const glm::vec4& r) const {
    // Header Bar Background
    renderer.drawRect(r, glm::vec4(0.15f, 0.16f, 0.19f, 1.0f));
    renderer.drawRect(glm::vec4(r.x, r.y + r.w - 1.0f, r.z, 1.0f), glm::vec4(0.22f, 0.24f, 0.28f, 1.0f));

    auto fr = FontManager::get().getFont();
    float ascent = TextUtils::getAscent(fr);

    // Transport buttons: [Reverse ◀] [Play/Pause ▶/⏸] [Stop ⏹] [Loop 🔁]
    float btnX = r.x + 10.0f;
    float btnY = r.y + 6.0f;
    float btnW = 28.0f;
    float btnH = 24.0f;
    float textY = btnY + (btnH + ascent) * 0.5f - 2.0f;

    // 1. Reverse Button (Bar + Left Triangle)
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, btnW, btnH), glm::vec4(0.22f, 0.24f, 0.28f, 1.0f), 4.0f);
    float cx = btnX + btnW * 0.5f;
    float cy = btnY + btnH * 0.5f;
    renderer.drawRect(glm::vec4(cx - 5.0f, cy - 5.0f, 2.0f, 10.0f), glm::vec4(0.85f, 0.85f, 0.90f, 1.0f));
    renderer.drawTriangle({cx + 5.0f, cy - 5.0f}, {cx + 5.0f, cy + 5.0f}, {cx - 2.0f, cy}, glm::vec4(0.85f, 0.85f, 0.90f, 1.0f));
    btnX += btnW + 6.0f;

    // 2. Play/Pause Button
    bool bPlaying = m_Sequencer && m_Sequencer->IsPlaying();
    glm::vec4 playColor = bPlaying ? glm::vec4(0.12f, 0.55f, 0.30f, 1.0f) : glm::vec4(0.22f, 0.24f, 0.28f, 1.0f);
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, btnW, btnH), playColor, 4.0f);
    cx = btnX + btnW * 0.5f;
    cy = btnY + btnH * 0.5f;
    if (bPlaying) {
        // Pause: two vertical bars
        renderer.drawRect(glm::vec4(cx - 4.0f, cy - 5.0f, 3.0f, 10.0f), glm::vec4(1.0f));
        renderer.drawRect(glm::vec4(cx + 1.0f, cy - 5.0f, 3.0f, 10.0f), glm::vec4(1.0f));
    } else {
        // Play: right-facing triangle
        renderer.drawTriangle({cx - 3.0f, cy - 5.0f}, {cx - 3.0f, cy + 5.0f}, {cx + 5.0f, cy}, glm::vec4(0.3f, 0.95f, 0.5f, 1.0f));
    }
    btnX += btnW + 6.0f;

    // 3. Stop Button (Filled Square)
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, btnW, btnH), glm::vec4(0.22f, 0.24f, 0.28f, 1.0f), 4.0f);
    cx = btnX + btnW * 0.5f;
    cy = btnY + btnH * 0.5f;
    renderer.drawRect(glm::vec4(cx - 4.0f, cy - 4.0f, 8.0f, 8.0f), glm::vec4(0.85f, 0.85f, 0.90f, 1.0f));
    btnX += btnW + 6.0f;

    // 4. Loop Button
    bool bLoop = IsLooping();
    float loopBtnW = 46.0f;
    glm::vec4 loopColor = bLoop ? glm::vec4(0.15f, 0.40f, 0.70f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f);
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, loopBtnW, btnH), loopColor, 4.0f);
    if (bLoop) {
        renderer.drawRoundedRectStroke(glm::vec4(btnX, btnY, loopBtnW, btnH), glm::vec4(0.3f, 0.7f, 1.0f, 1.0f), 4.0f, 1.0f, 16);
    }
    float loopW = TextUtils::measureTextWidth(fr, "LOOP");
    float loopX = btnX + (loopBtnW - loopW) * 0.5f;
    TextUtils::drawText(renderer, fr, "LOOP", loopX, textY, bLoop ? glm::vec4(1.0f) : glm::vec4(0.6f, 0.65f, 0.7f, 1.0f));
    btnX += loopBtnW + 14.0f;

    // Timecode Display: 00:01.45s / 03.00s
    float curTime = m_Sequencer ? m_Sequencer->GetCurrentTime() : 0.0f;
    float maxTime = m_Sequencer ? m_Sequencer->GetDuration() : 3.0f;
    int curFrame = static_cast<int>(curTime * 60.0f);

    std::ostringstream ss;
    ss << std::fixed << std::setprecision(2) << curTime << "s / " << maxTime << "s  (" << curFrame << " f)";
    std::string timeStr = ss.str();

    float timeBoxW = 150.0f;
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, timeBoxW, btnH), glm::vec4(0.10f, 0.11f, 0.13f, 1.0f), 4.0f);
    float timeW = TextUtils::measureTextWidth(fr, timeStr);
    float timeX = btnX + (timeBoxW - timeW) * 0.5f;
    TextUtils::drawText(renderer, fr, timeStr, timeX, textY, glm::vec4(0.35f, 0.85f, 0.55f, 1.0f));
    btnX += timeBoxW + 12.0f;

    // Fast Action Buttons: + Track & + Key
    float trackBtnW = 65.0f;
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, trackBtnW, btnH), glm::vec4(0.20f, 0.25f, 0.35f, 1.0f), 4.0f);
    float trackW = TextUtils::measureTextWidth(fr, "+ Track");
    float trackX = btnX + (trackBtnW - trackW) * 0.5f;
    TextUtils::drawText(renderer, fr, "+ Track", trackX, textY, glm::vec4(0.9f, 0.92f, 1.0f, 1.0f));
    btnX += trackBtnW + 8.0f;

    float keyBtnW = 55.0f;
    renderer.drawRoundedRect(glm::vec4(btnX, btnY, keyBtnW, btnH), glm::vec4(0.35f, 0.25f, 0.15f, 1.0f), 4.0f);
    float keyW = TextUtils::measureTextWidth(fr, "+ Key");
    float keyX = btnX + (keyBtnW - keyW) * 0.5f;
    TextUtils::drawText(renderer, fr, "+ Key", keyX, textY, glm::vec4(1.0f, 0.85f, 0.4f, 1.0f));
}

void SUISequencer::DrawTimeRuler(IUIRenderer& renderer, const glm::vec4& r) const {
    // Ruler background
    renderer.drawRect(r, glm::vec4(0.13f, 0.14f, 0.17f, 1.0f));
    renderer.drawRect(glm::vec4(r.x, r.y + r.w - 1.0f, r.z, 1.0f), glm::vec4(0.25f, 0.28f, 0.32f, 1.0f));

    auto fr = FontManager::get().getFont();
    float ascent = TextUtils::getAscent(fr);
    float maxTime = m_Sequencer ? m_Sequencer->GetDuration() : 3.0f;

    // Draw ticks
    float stepSeconds = 0.5f;
    if (m_PixelsPerSecond < 60.0f) stepSeconds = 1.0f;
    else if (m_PixelsPerSecond > 250.0f) stepSeconds = 0.25f;

    float textY = r.y + (r.w + ascent) * 0.5f - 4.0f;

    for (float t = 0.0f; t <= maxTime + 0.01f; t += stepSeconds) {
        float px = r.x + (t * m_PixelsPerSecond) - m_TimelineScrollX;
        if (px < r.x || px > r.x + r.z) continue;

        // Major tick mark
        renderer.drawRect(glm::vec4(px, r.y + r.w - 7.0f, 1.0f, 7.0f), glm::vec4(0.5f, 0.55f, 0.65f, 1.0f));

        // Time label
        std::ostringstream ss;
        ss << std::fixed << std::setprecision(1) << t << "s";
        TextUtils::drawText(renderer, fr, ss.str(), px + 3.0f, textY, glm::vec4(0.7f, 0.72f, 0.78f, 1.0f));
    }
}

void SUISequencer::DrawTrackList(IUIRenderer& renderer, const glm::vec4& r) const {
    renderer.drawRect(r, glm::vec4(0.14f, 0.15f, 0.18f, 1.0f));
    renderer.drawRect(glm::vec4(r.x + r.z - 1.0f, r.y, 1.0f, r.w), glm::vec4(0.22f, 0.24f, 0.28f, 1.0f));

    if (!m_Sequencer) return;
    auto fr = FontManager::get().getFont();
    float ascent = TextUtils::getAscent(fr);

    const auto& tracks = m_Sequencer->GetTracks();
    float rowY = r.y;

    for (size_t i = 0; i < tracks.size(); ++i) {
        const auto& track = tracks[i];
        if (rowY + m_TrackHeight > r.y + r.w) break;

        bool bSelected = (static_cast<int>(i) == m_SelectedTrackIndex);
        glm::vec4 rowBg = bSelected ? glm::vec4(0.22f, 0.26f, 0.35f, 1.0f) : ((i % 2 == 0) ? glm::vec4(0.15f, 0.16f, 0.19f, 1.0f) : glm::vec4(0.17f, 0.18f, 0.22f, 1.0f));
        renderer.drawRect(glm::vec4(r.x, rowY, r.z - 1.0f, m_TrackHeight), rowBg);

        // Property Badge color
        glm::vec4 badgeColor{0.4f, 0.4f, 0.4f, 1.0f};
        std::string badgeText = "PROP";
        switch (track->GetProperty()) {
            case EUISequencerProperty::Translation: badgeColor = glm::vec4(0.18f, 0.52f, 0.95f, 1.0f); badgeText = "TRANS"; break;
            case EUISequencerProperty::Scale:       badgeColor = glm::vec4(0.12f, 0.82f, 0.48f, 1.0f); badgeText = "SCALE"; break;
            case EUISequencerProperty::Rotation:    badgeColor = glm::vec4(0.95f, 0.65f, 0.15f, 1.0f); badgeText = "ROT";   break;
            case EUISequencerProperty::Opacity:     badgeColor = glm::vec4(0.75f, 0.35f, 0.95f, 1.0f); badgeText = "OPAC";  break;
            case EUISequencerProperty::Color:       badgeColor = glm::vec4(0.15f, 0.85f, 0.80f, 1.0f); badgeText = "COLOR"; break;
            case EUISequencerProperty::Event:       badgeColor = glm::vec4(0.95f, 0.25f, 0.35f, 1.0f); badgeText = "EVENT"; break;
            default: break;
        }

        // Render Badge
        float badgeW = 42.0f;
        float badgeH = 18.0f;
        float badgeY = rowY + (m_TrackHeight - badgeH) * 0.5f;
        renderer.drawRoundedRect(glm::vec4(r.x + 8.0f, badgeY, badgeW, badgeH), badgeColor, 3.0f);
        float badgeTextW = TextUtils::measureTextWidth(fr, badgeText);
        float badgeTextX = r.x + 8.0f + (badgeW - badgeTextW) * 0.5f;
        float badgeTextY = badgeY + (badgeH + ascent) * 0.5f - 2.0f;
        TextUtils::drawText(renderer, fr, badgeText, badgeTextX, badgeTextY, glm::vec4(1.0f));

        // Widget Name
        std::string name = track->GetTargetWidgetName().empty() ? "Widget" : track->GetTargetWidgetName();
        float nameTextY = rowY + (m_TrackHeight + ascent) * 0.5f - 2.0f;
        TextUtils::drawText(renderer, fr, name, r.x + 56.0f, nameTextY, glm::vec4(0.92f, 0.92f, 0.95f, 1.0f));

        // Mute & Lock Icons
        glm::vec4 muteCol = track->IsMuted() ? glm::vec4(0.85f, 0.2f, 0.2f, 1.0f) : glm::vec4(0.45f, 0.48f, 0.55f, 1.0f);
        TextUtils::drawText(renderer, fr, "M", r.x + r.z - 36.0f, nameTextY, muteCol);

        glm::vec4 lockCol = track->IsLocked() ? glm::vec4(0.85f, 0.65f, 0.2f, 1.0f) : glm::vec4(0.45f, 0.48f, 0.55f, 1.0f);
        TextUtils::drawText(renderer, fr, "L", r.x + r.z - 18.0f, nameTextY, lockCol);

        rowY += m_TrackHeight;
    }
}

void SUISequencer::DrawKeyframeCanvas(IUIRenderer& renderer, const glm::vec4& r) const {
    if (!m_Sequencer) return;

    // Grid background
    renderer.drawRect(r, glm::vec4(0.11f, 0.12f, 0.14f, 1.0f));

    // Vertical time grid lines
    float maxTime = m_Sequencer->GetDuration();
    for (float t = 0.0f; t <= maxTime + 0.01f; t += 0.5f) {
        float px = r.x + (t * m_PixelsPerSecond) - m_TimelineScrollX;
        if (px >= r.x && px <= r.x + r.z) {
            renderer.drawRect(glm::vec4(px, r.y, 1.0f, r.w), glm::vec4(0.17f, 0.18f, 0.22f, 1.0f));
        }
    }

    const auto& tracks = m_Sequencer->GetTracks();
    float rowY = r.y;

    for (size_t trackIdx = 0; trackIdx < tracks.size(); ++trackIdx) {
        const auto& track = tracks[trackIdx];
        if (rowY + m_TrackHeight > r.y + r.w) break;

        // Lane divider
        renderer.drawRect(glm::vec4(r.x, rowY + m_TrackHeight - 1.0f, r.z, 1.0f), glm::vec4(0.18f, 0.20f, 0.24f, 1.0f));

        const auto& kfs = track->GetKeyframes();
        float centerY = rowY + m_TrackHeight * 0.5f;

        // Draw connecting curve line between keyframes
        for (size_t k = 0; k + 1 < kfs.size(); ++k) {
            float kfAx = r.x + (kfs[k].Time * m_PixelsPerSecond) - m_TimelineScrollX;
            float kfBx = r.x + (kfs[k + 1].Time * m_PixelsPerSecond) - m_TimelineScrollX;
            if (kfBx > r.x && kfAx < r.x + r.z) {
                float startX = std::max(r.x, kfAx);
                float endX = std::min(r.x + r.z, kfBx);
                renderer.drawRect(glm::vec4(startX, centerY - 1.0f, endX - startX, 2.0f), glm::vec4(0.35f, 0.40f, 0.50f, 0.8f));
            }
        }

        // Draw Diamond Keyframes (◆)
        for (size_t k = 0; k < kfs.size(); ++k) {
            float kfX = r.x + (kfs[k].Time * m_PixelsPerSecond) - m_TimelineScrollX;
            if (kfX < r.x - 10.0f || kfX > r.x + r.z + 10.0f) continue;

            bool bSelected = (static_cast<int>(trackIdx) == m_SelectedTrackIndex && static_cast<int>(k) == m_SelectedKeyframeIndex);
            float diamondSize = bSelected ? 12.0f : 9.0f;
            glm::vec4 diamondCol = bSelected ? glm::vec4(1.0f, 0.88f, 0.25f, 1.0f) : glm::vec4(0.85f, 0.65f, 0.20f, 1.0f);

            // Draw diamond by drawing a 45-degree rotated square
            renderer.drawRotatedRect(glm::vec2(kfX, centerY), glm::vec2(diamondSize, diamondSize), 0.785398f /* 45 deg */, diamondCol);

            if (bSelected) {
                // Golden glow halo
                renderer.drawRotatedRect(glm::vec2(kfX, centerY), glm::vec2(diamondSize + 4.0f, diamondSize + 4.0f), 0.785398f, glm::vec4(1.0f, 0.9f, 0.3f, 0.35f));
            }
        }

        rowY += m_TrackHeight;
    }
}

void SUISequencer::DrawPlayhead(IUIRenderer& renderer, const glm::vec4& canvasRect, float timelineStartX) const {
    if (!m_Sequencer) return;

    float curTime = m_Sequencer->GetCurrentTime();
    float playheadX = timelineStartX + (curTime * m_PixelsPerSecond) - m_TimelineScrollX;

    if (playheadX < canvasRect.x || playheadX > canvasRect.x + canvasRect.z) return;

    // Vertical Red Line
    renderer.drawRect(glm::vec4(playheadX - 1.0f, canvasRect.y - m_RulerHeight, 2.0f, canvasRect.w + m_RulerHeight), glm::vec4(0.92f, 0.18f, 0.22f, 1.0f));

    // Top Playhead Diamond Badge on the Ruler
    float topY = canvasRect.y - m_RulerHeight + 2.0f;
    renderer.drawRotatedRect(glm::vec2(playheadX, topY + 6.0f), glm::vec2(10.0f, 10.0f), 0.785398f, glm::vec4(0.95f, 0.22f, 0.26f, 1.0f));
}

void SUISequencer::DrawFooterInspector(IUIRenderer& renderer, const glm::vec4& r) const {
    // Footer Background
    renderer.drawRect(r, glm::vec4(0.13f, 0.14f, 0.16f, 1.0f));
    renderer.drawRect(glm::vec4(r.x, r.y, r.z, 1.0f), glm::vec4(0.22f, 0.24f, 0.28f, 1.0f));

    auto fr = FontManager::get().getFont();
    float ascent = TextUtils::getAscent(fr);
    float textY = r.y + (r.w + ascent) * 0.5f - 2.0f;

    if (!m_Sequencer) return;
    const auto& tracks = m_Sequencer->GetTracks();

    if (m_SelectedTrackIndex >= 0 && m_SelectedTrackIndex < static_cast<int>(tracks.size())) {
        const auto& track = tracks[m_SelectedTrackIndex];
        const auto& kfs = track->GetKeyframes();

        if (m_SelectedKeyframeIndex >= 0 && m_SelectedKeyframeIndex < static_cast<int>(kfs.size())) {
            const auto& kf = kfs[m_SelectedKeyframeIndex];

            std::ostringstream ss;
            ss << "Selected Key: " << track->GetTargetWidgetName() << " (" << ToString(track->GetProperty()) << ") | Time: "
               << std::fixed << std::setprecision(2) << kf.Time << "s | Easing: " << static_cast<int>(kf.EasingMode);
            TextUtils::drawText(renderer, fr, ss.str(), r.x + 12.0f, textY, glm::vec4(1.0f, 0.88f, 0.4f, 1.0f));

            // Delete Keyframe hint
            TextUtils::drawText(renderer, fr, "[Press Delete to Remove Keyframe]", r.x + r.z - 240.0f, textY, glm::vec4(0.6f, 0.62f, 0.68f, 1.0f));
            return;
        }
    }

    TextUtils::drawText(renderer, fr, "Click on the Time Ruler to Scrub | Click a Diamond Keyframe to Inspect / Edit Curves", r.x + 12.0f, textY, glm::vec4(0.60f, 0.64f, 0.70f, 1.0f));
}

// ============================================================================
// Input Handling
// ============================================================================

FReply SUISequencer::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    glm::vec2 pos = mouseEvent.position;
    glm::vec2 absPos = myGeometry.render.absolutePosition;
    glm::vec2 localPos = pos - absPos;
    glm::vec2 size = myGeometry.render.size;

    // 1. Header transport clicks
    if (localPos.y <= m_HeaderHeight) {
        float btnX = 10.0f;
        float btnW = 28.0f;
        float btnH = 24.0f;

        // Reverse
        if (localPos.x >= btnX && localPos.x <= btnX + btnW) {
            if (m_Sequencer) m_Sequencer->PlayReverse();
            return FReply::Handled();
        }
        btnX += btnW + 6.0f;

        // Play/Pause
        if (localPos.x >= btnX && localPos.x <= btnX + btnW) {
            TogglePlayPause();
            return FReply::Handled();
        }
        btnX += btnW + 6.0f;

        // Stop
        if (localPos.x >= btnX && localPos.x <= btnX + btnW) {
            Stop();
            return FReply::Handled();
        }
        btnX += btnW + 6.0f;

        // Loop
        float loopBtnW = 46.0f;
        if (localPos.x >= btnX && localPos.x <= btnX + loopBtnW) {
            SetLoop(!IsLooping());
            invalidate(EInvalidateReason::Paint, false);
            return FReply::Handled();
        }
        btnX += loopBtnW + 14.0f + 150.0f + 12.0f;

        // + Track
        float trackBtnW = 65.0f;
        if (localPos.x >= btnX && localPos.x <= btnX + trackBtnW) {
            if (m_Sequencer) {
                std::string target = m_SelectedWidgetName.empty() ? "Widget" : m_SelectedWidgetName;
                m_Sequencer->AddTrack(target, EUISequencerProperty::Translation);
                invalidate(EInvalidateReason::Paint, false);
            }
            return FReply::Handled();
        }
        btnX += trackBtnW + 8.0f;

        // + Key
        float keyBtnW = 55.0f;
        if (localPos.x >= btnX && localPos.x <= btnX + keyBtnW) {
            if (m_SelectedTrackIndex >= 0) {
                AddKeyframeAtPlayhead(m_SelectedTrackIndex);
            } else if (m_Sequencer && !m_Sequencer->GetTracks().empty()) {
                AddKeyframeAtPlayhead(0);
            }
            return FReply::Handled();
        }
    }

    // 2. Time Ruler Click / Scrub
    if (localPos.y > m_HeaderHeight && localPos.y <= m_HeaderHeight + m_RulerHeight && localPos.x >= m_TrackListWidth) {
        m_bScrubbing = true;
        float clickedTime = PixelToTime(localPos.x);
        if (m_Sequencer) {
            m_Sequencer->Seek(clickedTime);
        }
        invalidate(EInvalidateReason::Paint, false);
        return FReply::Handled().capture();
    }

    // 3. Track List selection
    float contentY = m_HeaderHeight + m_RulerHeight;
    float contentH = size.y - contentY - m_FooterHeight;

    if (localPos.x < m_TrackListWidth && localPos.y >= contentY && localPos.y <= contentY + contentH) {
        int trackIdx = static_cast<int>((localPos.y - contentY) / m_TrackHeight);
        if (m_Sequencer && trackIdx >= 0 && trackIdx < static_cast<int>(m_Sequencer->GetTracks().size())) {
            m_SelectedTrackIndex = trackIdx;
            invalidate(EInvalidateReason::Paint, false);
            return FReply::Handled();
        }
    }

    // 4. Keyframe Canvas Click / Keyframe Selection
    if (localPos.x >= m_TrackListWidth && localPos.y >= contentY && localPos.y <= contentY + contentH) {
        int trackIdx = static_cast<int>((localPos.y - contentY) / m_TrackHeight);
        if (m_Sequencer && trackIdx >= 0 && trackIdx < static_cast<int>(m_Sequencer->GetTracks().size())) {
            m_SelectedTrackIndex = trackIdx;
            const auto& kfs = m_Sequencer->GetTracks()[trackIdx]->GetKeyframes();
            float rowCenterY = contentY + (trackIdx + 0.5f) * m_TrackHeight;

            // Check if user clicked on any diamond
            for (size_t k = 0; k < kfs.size(); ++k) {
                float kfX = TimeToPixel(kfs[k].Time);
                float dist = glm::length(glm::vec2(localPos.x - kfX, localPos.y - rowCenterY));
                if (dist <= 10.0f) {
                    m_SelectedKeyframeIndex = static_cast<int>(k);
                    m_bDraggingKeyframe = true;
                    invalidate(EInvalidateReason::Paint, false);
                    return FReply::Handled().capture();
                }
            }

            // Clicked empty space in canvas -> scrub to time
            m_bScrubbing = true;
            m_SelectedKeyframeIndex = -1;
            float clickedTime = PixelToTime(localPos.x);
            m_Sequencer->Seek(clickedTime);
            invalidate(EInvalidateReason::Paint, false);
            return FReply::Handled().capture();
        }
    }

    return SCompoundWidget::onMouseButtonDown(myGeometry, mouseEvent);
}

void SUISequencer::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    SCompoundWidget::onMouseMove(myGeometry, mouseEvent);

    glm::vec2 pos = mouseEvent.position;
    glm::vec2 absPos = myGeometry.render.absolutePosition;
    glm::vec2 localPos = pos - absPos;

    if (m_bScrubbing && m_Sequencer) {
        float time = PixelToTime(localPos.x);
        m_Sequencer->Seek(time);
        invalidate(EInvalidateReason::Paint, false);
    } else if (m_bDraggingKeyframe && m_Sequencer) {
        auto& tracks = m_Sequencer->GetTracks();
        if (m_SelectedTrackIndex >= 0 && m_SelectedTrackIndex < static_cast<int>(tracks.size())) {
            auto& kfs = tracks[m_SelectedTrackIndex]->GetKeyframes();
            if (m_SelectedKeyframeIndex >= 0 && m_SelectedKeyframeIndex < static_cast<int>(kfs.size())) {
                float newTime = std::clamp(PixelToTime(localPos.x), 0.0f, m_Sequencer->GetDuration());
                kfs[m_SelectedKeyframeIndex].Time = newTime;
                tracks[m_SelectedTrackIndex]->SortKeyframes();
                // Update selected keyframe index after sorting
                for (size_t i = 0; i < kfs.size(); ++i) {
                    if (std::abs(kfs[i].Time - newTime) < 0.001f) {
                        m_SelectedKeyframeIndex = static_cast<int>(i);
                        break;
                    }
                }
                m_Sequencer->Seek(newTime);
                invalidate(EInvalidateReason::Paint, false);
            }
        }
    }
}

FReply SUISequencer::onMouseButtonUp(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (m_bScrubbing || m_bDraggingKeyframe) {
        m_bScrubbing = false;
        m_bDraggingKeyframe = false;
        return FReply::Handled().release();
    }
    return SCompoundWidget::onMouseButtonUp(myGeometry, mouseEvent);
}

FReply SUISequencer::onMouseScroll(const Geometry& myGeometry, const FScrollEvent& scrollEvent) {
    // Zoom in/out on timeline
    float zoomDelta = scrollEvent.deltaY * 18.0f;
    SetPixelsPerSecond(m_PixelsPerSecond + zoomDelta);
    invalidate(EInvalidateReason::Paint, false);
    return FReply::Handled();
}

} // namespace Engivix::UI
