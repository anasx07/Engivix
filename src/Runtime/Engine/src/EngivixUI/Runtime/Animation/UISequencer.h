#pragma once

#include "Engivix/Core.h"

#include "Engivix/Core/Ref.h"
#include "EngivixUI/Runtime/Animation/Animation.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include <glm/glm.hpp>
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <variant>
#include <algorithm>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

// ============================================================================
// EUISequencerProperty - Properties animatable by the UI Sequencer
// ============================================================================
enum class EUISequencerProperty : uint8_t {
    Translation,    // glm::vec2 (X, Y)
    Scale,          // glm::vec2 (X, Y)
    Rotation,       // float (degrees)
    Opacity,        // float (0.0 - 1.0)
    Color,          // glm::vec4 (RGBA)
    Size,           // glm::vec2 (Width, Height)
    Event           // Trigger named event at timestamp
};

inline const char* ToString(EUISequencerProperty prop) {
    switch (prop) {
        case EUISequencerProperty::Translation: return "Translation";
        case EUISequencerProperty::Scale:       return "Scale";
        case EUISequencerProperty::Rotation:    return "Rotation";
        case EUISequencerProperty::Opacity:     return "Opacity";
        case EUISequencerProperty::Color:       return "Color";
        case EUISequencerProperty::Size:        return "Size";
        case EUISequencerProperty::Event:       return "Event";
        default: return "Unknown";
    }
}

// ============================================================================
// EPlaybackMode - Sequence loop / ping-pong modes
// ============================================================================
enum class ESequencePlaybackMode : uint8_t {
    Once,
    Loop,
    PingPong
};

enum class ESequencePlaybackState : uint8_t {
    Stopped,
    Playing,
    Paused,
    Scrubbing
};

// ============================================================================
// FUIKeyframe - Generic Keyframe for UI Properties
// ============================================================================
struct FUIKeyframe {
    float Time = 0.0f; // In seconds
    
    // Value variant depending on property type
    std::variant<float, glm::vec2, glm::vec4, std::string> Value = 0.0f;
    
    // Easing curve used from THIS keyframe to the next
    EEasing EasingMode = EEasing::EaseInOutQuad;

    // Optional cubic-bezier custom tangent handles (normalized 0..1 in time/value space)
    glm::vec2 InTangent{0.0f, 0.0f};
    glm::vec2 OutTangent{1.0f, 1.0f};
    bool bUseCustomCurve = false;

    // Constructors
    FUIKeyframe() = default;
    FUIKeyframe(float time, float val, EEasing easing = EEasing::EaseInOutQuad)
        : Time(time), Value(val), EasingMode(easing) {}
    FUIKeyframe(float time, const glm::vec2& val, EEasing easing = EEasing::EaseInOutQuad)
        : Time(time), Value(val), EasingMode(easing) {}
    FUIKeyframe(float time, const glm::vec4& val, EEasing easing = EEasing::EaseInOutQuad)
        : Time(time), Value(val), EasingMode(easing) {}
    FUIKeyframe(float time, const std::string& evt)
        : Time(time), Value(evt), EasingMode(EEasing::Linear) {}

    // Helper getters
    float GetFloat() const {
        if (const auto* v = std::get_if<float>(&Value)) return *v;
        return 0.0f;
    }
    glm::vec2 GetVec2() const {
        if (const auto* v = std::get_if<glm::vec2>(&Value)) return *v;
        return glm::vec2(0.0f);
    }
    glm::vec4 GetVec4() const {
        if (const auto* v = std::get_if<glm::vec4>(&Value)) return *v;
        return glm::vec4(1.0f);
    }
    std::string GetEvent() const {
        if (const auto* v = std::get_if<std::string>(&Value)) return *v;
        return "";
    }
};

// ============================================================================
// FUISequenceTrack - Individual animation channel targeting a widget property
// ============================================================================
class ENG_UI_CORE_API FUISequenceTrack {
public:
    FUISequenceTrack(const std::string& targetWidgetName, EUISequencerProperty property, Ref<SWidget> target = nullptr);

    // Target configuration
    const std::string& GetTargetWidgetName() const { return m_TargetWidgetName; }
    void SetTargetWidgetName(const std::string& name) { m_TargetWidgetName = name; }
    
    Ref<SWidget> GetTargetWidget() const { return m_TargetWidget.lock(); }
    void SetTargetWidget(Ref<SWidget> widget) { m_TargetWidget = widget; }

    EUISequencerProperty GetProperty() const { return m_Property; }
    void SetProperty(EUISequencerProperty prop) { m_Property = prop; }

    // Keyframe Management
    int AddKeyframe(const FUIKeyframe& keyframe);
    bool RemoveKeyframe(int index);
    void ClearKeyframes() { m_Keyframes.clear(); }
    const std::vector<FUIKeyframe>& GetKeyframes() const { return m_Keyframes; }
    std::vector<FUIKeyframe>& GetKeyframes() { return m_Keyframes; }
    size_t GetKeyframeCount() const { return m_Keyframes.size(); }

    void SortKeyframes();

    // Mute / Solo / Lock
    bool IsMuted() const { return m_bMuted; }
    void SetMuted(bool muted) { m_bMuted = muted; }
    bool IsLocked() const { return m_bLocked; }
    void SetLocked(bool locked) { m_bLocked = locked; }

    // Evaluation & Application
    void EvaluateAndApply(float currentTime, float prevTime, std::function<void(const std::string&)> onEventTriggered = nullptr);

    // JSON Serialization
    nlohmann::json ToJson() const;
    void FromJson(const nlohmann::json& j);

private:
    std::string m_TargetWidgetName;
    EUISequencerProperty m_Property = EUISequencerProperty::Opacity;
    WeakRef<SWidget> m_TargetWidget;
    std::vector<FUIKeyframe> m_Keyframes;
    bool m_bMuted = false;
    bool m_bLocked = false;

    // Internal interpolation routines
    float EvaluateFloat(float time) const;
    glm::vec2 EvaluateVec2(float time) const;
    glm::vec4 EvaluateVec4(float time) const;
    void CheckEvents(float currentTime, float prevTime, std::function<void(const std::string&)> onEventTriggered) const;
};

// ============================================================================
// FUISequencer - Timeline Animation Controller & Player
// ============================================================================
class ENG_UI_CORE_API FUISequencer : public std::enable_shared_from_this<FUISequencer> {
public:
    using FOnSequenceEvent = std::function<void(const std::string&)>;
    using FOnSequenceCompleted = std::function<void()>;
    using FOnTimeChanged = std::function<void(float)>;

    static std::shared_ptr<FUISequencer> Create(const std::string& name = "UISequence", float duration = 2.0f);

    FUISequencer(const std::string& name = "UISequence", float duration = 2.0f);
    ~FUISequencer() = default;

    // Sequence properties
    const std::string& GetName() const { return m_Name; }
    void SetName(const std::string& name) { m_Name = name; }
    float GetDuration() const { return m_Duration; }
    void SetDuration(float duration) { m_Duration = std::max(0.01f, duration); }

    // Playback Controls
    void Play();
    void PlayReverse();
    void Pause();
    void Stop();
    void Seek(float time);
    void TogglePlayPause();

    // Playback State
    ESequencePlaybackState GetPlaybackState() const { return m_PlaybackState; }
    bool IsPlaying() const { return m_PlaybackState == ESequencePlaybackState::Playing; }
    bool IsPaused() const { return m_PlaybackState == ESequencePlaybackState::Paused; }
    bool IsStopped() const { return m_PlaybackState == ESequencePlaybackState::Stopped; }

    float GetCurrentTime() const { return m_CurrentTime; }
    float GetNormalizedProgress() const { return m_Duration > 0.0f ? m_CurrentTime / m_Duration : 0.0f; }

    ESequencePlaybackMode GetPlaybackMode() const { return m_PlaybackMode; }
    void SetPlaybackMode(ESequencePlaybackMode mode) { m_PlaybackMode = mode; }

    float GetPlayRate() const { return m_PlayRate; }
    void SetPlayRate(float rate) { m_PlayRate = rate; }

    // Track Management
    std::shared_ptr<FUISequenceTrack> AddTrack(const std::string& widgetName, EUISequencerProperty prop, Ref<SWidget> target = nullptr);
    void RemoveTrack(int index);
    const std::vector<std::shared_ptr<FUISequenceTrack>>& GetTracks() const { return m_Tracks; }
    std::vector<std::shared_ptr<FUISequenceTrack>>& GetTracks() { return m_Tracks; }
    void ClearTracks() { m_Tracks.clear(); }

    // Rebind tracks to widgets by name
    void BindWidget(const std::string& name, Ref<SWidget> widget);
    void BindWidgets(const std::unordered_map<std::string, Ref<SWidget>>& widgetMap);

    // Frame Tick (Updates animation playback)
    void Tick(float deltaTime);

    // Callbacks
    void SetOnEvent(FOnSequenceEvent callback) { m_OnEvent = std::move(callback); }
    void SetOnCompleted(FOnSequenceCompleted callback) { m_OnCompleted = std::move(callback); }
    void SetOnTimeChanged(FOnTimeChanged callback) { m_OnTimeChanged = std::move(callback); }

    // Serialization
    nlohmann::json ToJson() const;
    bool FromJson(const nlohmann::json& j);
    bool SaveToFile(const std::string& filePath) const;
    bool LoadFromFile(const std::string& filePath);

private:
    std::string m_Name;
    float m_Duration = 2.0f;
    float m_CurrentTime = 0.0f;
    float m_PrevTime = 0.0f;
    float m_PlayRate = 1.0f;
    bool m_bReverse = false;

    ESequencePlaybackState m_PlaybackState = ESequencePlaybackState::Stopped;
    ESequencePlaybackMode m_PlaybackMode = ESequencePlaybackMode::Once;

    std::vector<std::shared_ptr<FUISequenceTrack>> m_Tracks;

    FOnSequenceEvent m_OnEvent;
    FOnSequenceCompleted m_OnCompleted;
    FOnTimeChanged m_OnTimeChanged;

    void ApplyCurrentTime();
};

} // namespace Engivix::UI
