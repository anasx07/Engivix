#include "EngivixUI/Runtime/Animation/UISequencer.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Styles/StyleProperties.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <fstream>
#include <cmath>

namespace Engivix::UI {

// Helper: Cubic bezier solve for custom curve handles
static float SampleCubicBezier(float p0, float p1, float p2, float p3, float t) {
    float u = 1.0f - t;
    float tt = t * t;
    float uu = u * u;
    float uuu = uu * u;
    float ttt = tt * t;

    return uuu * p0 + 3.0f * uu * t * p1 + 3.0f * u * tt * p2 + ttt * p3;
}

static float InterpolateFactor(float t, const FUIKeyframe& kfA, const FUIKeyframe& kfB) {
    if (kfA.bUseCustomCurve) {
        // Evaluate bezier with tangents
        return SampleCubicBezier(0.0f, kfA.OutTangent.y, kfB.InTangent.y, 1.0f, t);
    }
    return Easing::apply(kfA.EasingMode, t);
}

// ============================================================================
// FUISequenceTrack
// ============================================================================

FUISequenceTrack::FUISequenceTrack(const std::string& targetWidgetName, EUISequencerProperty property, Ref<SWidget> target)
    : m_TargetWidgetName(targetWidgetName), m_Property(property), m_TargetWidget(target) {}

int FUISequenceTrack::AddKeyframe(const FUIKeyframe& keyframe) {
    m_Keyframes.push_back(keyframe);
    SortKeyframes();
    
    // Find index of newly inserted keyframe
    for (size_t i = 0; i < m_Keyframes.size(); ++i) {
        if (std::abs(m_Keyframes[i].Time - keyframe.Time) < 0.0001f) {
            return static_cast<int>(i);
        }
    }
    return static_cast<int>(m_Keyframes.size() - 1);
}

bool FUISequenceTrack::RemoveKeyframe(int index) {
    if (index >= 0 && index < static_cast<int>(m_Keyframes.size())) {
        m_Keyframes.erase(m_Keyframes.begin() + index);
        return true;
    }
    return false;
}

void FUISequenceTrack::SortKeyframes() {
    std::sort(m_Keyframes.begin(), m_Keyframes.end(), [](const FUIKeyframe& a, const FUIKeyframe& b) {
        return a.Time < b.Time;
    });
}

float FUISequenceTrack::EvaluateFloat(float time) const {
    if (m_Keyframes.empty()) return 0.0f;
    if (time <= m_Keyframes.front().Time) return m_Keyframes.front().GetFloat();
    if (time >= m_Keyframes.back().Time) return m_Keyframes.back().GetFloat();

    for (size_t i = 0; i < m_Keyframes.size() - 1; ++i) {
        const auto& kfA = m_Keyframes[i];
        const auto& kfB = m_Keyframes[i + 1];

        if (time >= kfA.Time && time <= kfB.Time) {
            float duration = kfB.Time - kfA.Time;
            if (duration <= 0.00001f) return kfA.GetFloat();

            float t = (time - kfA.Time) / duration;
            float factor = InterpolateFactor(t, kfA, kfB);

            return kfA.GetFloat() + (kfB.GetFloat() - kfA.GetFloat()) * factor;
        }
    }

    return m_Keyframes.back().GetFloat();
}

glm::vec2 FUISequenceTrack::EvaluateVec2(float time) const {
    if (m_Keyframes.empty()) return glm::vec2(0.0f);
    if (time <= m_Keyframes.front().Time) return m_Keyframes.front().GetVec2();
    if (time >= m_Keyframes.back().Time) return m_Keyframes.back().GetVec2();

    for (size_t i = 0; i < m_Keyframes.size() - 1; ++i) {
        const auto& kfA = m_Keyframes[i];
        const auto& kfB = m_Keyframes[i + 1];

        if (time >= kfA.Time && time <= kfB.Time) {
            float duration = kfB.Time - kfA.Time;
            if (duration <= 0.00001f) return kfA.GetVec2();

            float t = (time - kfA.Time) / duration;
            float factor = InterpolateFactor(t, kfA, kfB);

            return kfA.GetVec2() + (kfB.GetVec2() - kfA.GetVec2()) * factor;
        }
    }

    return m_Keyframes.back().GetVec2();
}

glm::vec4 FUISequenceTrack::EvaluateVec4(float time) const {
    if (m_Keyframes.empty()) return glm::vec4(1.0f);
    if (time <= m_Keyframes.front().Time) return m_Keyframes.front().GetVec4();
    if (time >= m_Keyframes.back().Time) return m_Keyframes.back().GetVec4();

    for (size_t i = 0; i < m_Keyframes.size() - 1; ++i) {
        const auto& kfA = m_Keyframes[i];
        const auto& kfB = m_Keyframes[i + 1];

        if (time >= kfA.Time && time <= kfB.Time) {
            float duration = kfB.Time - kfA.Time;
            if (duration <= 0.00001f) return kfA.GetVec4();

            float t = (time - kfA.Time) / duration;
            float factor = InterpolateFactor(t, kfA, kfB);

            return kfA.GetVec4() + (kfB.GetVec4() - kfA.GetVec4()) * factor;
        }
    }

    return m_Keyframes.back().GetVec4();
}

void FUISequenceTrack::CheckEvents(float currentTime, float prevTime, std::function<void(const std::string&)> onEventTriggered) const {
    if (!onEventTriggered || m_Keyframes.empty()) return;

    float minT = std::min(prevTime, currentTime);
    float maxT = std::max(prevTime, currentTime);

    for (const auto& kf : m_Keyframes) {
        if (kf.Time >= minT && kf.Time <= maxT) {
            std::string evt = kf.GetEvent();
            if (!evt.empty()) {
                onEventTriggered(evt);
            }
        }
    }
}

void FUISequenceTrack::EvaluateAndApply(float currentTime, float prevTime, std::function<void(const std::string&)> onEventTriggered) {
    if (m_bMuted) return;

    if (m_Property == EUISequencerProperty::Event) {
        CheckEvents(currentTime, prevTime, onEventTriggered);
        return;
    }

    auto target = m_TargetWidget.lock();
    if (!target) return;

    switch (m_Property) {
        case EUISequencerProperty::Translation: {
            glm::vec2 trans = EvaluateVec2(currentTime);
            target->style(StylePropertyIds::Transform_Translate, trans);
            break;
        }
        case EUISequencerProperty::Scale: {
            glm::vec2 sc = EvaluateVec2(currentTime);
            target->setScale(sc);
            break;
        }
        case EUISequencerProperty::Rotation: {
            float rotDeg = EvaluateFloat(currentTime);
            float rotRad = glm::radians(rotDeg);
            target->style(StylePropertyIds::Transform_Rotate, rotRad);
            break;
        }
        case EUISequencerProperty::Opacity: {
            float op = EvaluateFloat(currentTime);
            target->setOpacity(std::clamp(op, 0.0f, 1.0f));
            break;
        }
        case EUISequencerProperty::Color: {
            glm::vec4 col = EvaluateVec4(currentTime);
            target->style(StylePropertyIds::Background_Color, col);
            break;
        }
        case EUISequencerProperty::Size: {
            glm::vec2 sz = EvaluateVec2(currentTime);
            target->constraints().rules.clear();
            target->constraints().width(Layout::Absolute(sz.x));
            target->constraints().height(Layout::Absolute(sz.y));
            target->invalidateLayout();
            break;
        }
        default:
            break;
    }
}

nlohmann::json FUISequenceTrack::ToJson() const {
    nlohmann::json j;
    j["target"] = m_TargetWidgetName;
    j["property"] = static_cast<int>(m_Property);
    j["muted"] = m_bMuted;
    j["locked"] = m_bLocked;

    nlohmann::json kfArray = nlohmann::json::array();
    for (const auto& kf : m_Keyframes) {
        nlohmann::json kfj;
        kfj["time"] = kf.Time;
        kfj["easing"] = static_cast<int>(kf.EasingMode);
        kfj["custom_curve"] = kf.bUseCustomCurve;
        kfj["in_tan"] = {kf.InTangent.x, kf.InTangent.y};
        kfj["out_tan"] = {kf.OutTangent.x, kf.OutTangent.y};

        switch (m_Property) {
            case EUISequencerProperty::Rotation:
            case EUISequencerProperty::Opacity:
                kfj["value"] = kf.GetFloat();
                break;
            case EUISequencerProperty::Translation:
            case EUISequencerProperty::Scale:
            case EUISequencerProperty::Size: {
                glm::vec2 v = kf.GetVec2();
                kfj["value"] = {v.x, v.y};
                break;
            }
            case EUISequencerProperty::Color: {
                glm::vec4 c = kf.GetVec4();
                kfj["value"] = {c.r, c.g, c.b, c.a};
                break;
            }
            case EUISequencerProperty::Event:
                kfj["value"] = kf.GetEvent();
                break;
        }
        kfArray.push_back(kfj);
    }
    j["keyframes"] = kfArray;
    return j;
}

void FUISequenceTrack::FromJson(const nlohmann::json& j) {
    if (j.contains("target")) m_TargetWidgetName = j["target"].get<std::string>();
    if (j.contains("property")) m_Property = static_cast<EUISequencerProperty>(j["property"].get<int>());
    if (j.contains("muted")) m_bMuted = j["muted"].get<bool>();
    if (j.contains("locked")) m_bLocked = j["locked"].get<bool>();

    m_Keyframes.clear();
    if (j.contains("keyframes") && j["keyframes"].is_array()) {
        for (const auto& kfj : j["keyframes"]) {
            FUIKeyframe kf;
            kf.Time = kfj.value("time", 0.0f);
            kf.EasingMode = static_cast<EEasing>(kfj.value("easing", static_cast<int>(EEasing::EaseInOutQuad)));
            kf.bUseCustomCurve = kfj.value("custom_curve", false);
            
            if (kfj.contains("in_tan") && kfj["in_tan"].is_array() && kfj["in_tan"].size() >= 2) {
                kf.InTangent = {kfj["in_tan"][0].get<float>(), kfj["in_tan"][1].get<float>()};
            }
            if (kfj.contains("out_tan") && kfj["out_tan"].is_array() && kfj["out_tan"].size() >= 2) {
                kf.OutTangent = {kfj["out_tan"][0].get<float>(), kfj["out_tan"][1].get<float>()};
            }

            if (kfj.contains("value")) {
                switch (m_Property) {
                    case EUISequencerProperty::Rotation:
                    case EUISequencerProperty::Opacity:
                        kf.Value = kfj["value"].get<float>();
                        break;
                    case EUISequencerProperty::Translation:
                    case EUISequencerProperty::Scale:
                    case EUISequencerProperty::Size:
                        if (kfj["value"].is_array() && kfj["value"].size() >= 2) {
                            kf.Value = glm::vec2(kfj["value"][0].get<float>(), kfj["value"][1].get<float>());
                        }
                        break;
                    case EUISequencerProperty::Color:
                        if (kfj["value"].is_array() && kfj["value"].size() >= 4) {
                            kf.Value = glm::vec4(
                                kfj["value"][0].get<float>(),
                                kfj["value"][1].get<float>(),
                                kfj["value"][2].get<float>(),
                                kfj["value"][3].get<float>()
                            );
                        }
                        break;
                    case EUISequencerProperty::Event:
                        kf.Value = kfj["value"].get<std::string>();
                        break;
                }
            }
            m_Keyframes.push_back(kf);
        }
        SortKeyframes();
    }
}

// ============================================================================
// FUISequencer
// ============================================================================

std::shared_ptr<FUISequencer> FUISequencer::Create(const std::string& name, float duration) {
    return std::make_shared<FUISequencer>(name, duration);
}

FUISequencer::FUISequencer(const std::string& name, float duration)
    : m_Name(name), m_Duration(std::max(0.01f, duration)) {}

void FUISequencer::Play() {
    m_bReverse = false;
    m_PlaybackState = ESequencePlaybackState::Playing;
}

void FUISequencer::PlayReverse() {
    m_bReverse = true;
    m_PlaybackState = ESequencePlaybackState::Playing;
}

void FUISequencer::Pause() {
    m_PlaybackState = ESequencePlaybackState::Paused;
}

void FUISequencer::Stop() {
    m_PlaybackState = ESequencePlaybackState::Stopped;
    Seek(0.0f);
}

void FUISequencer::Seek(float time) {
    m_PrevTime = m_CurrentTime;
    m_CurrentTime = std::clamp(time, 0.0f, m_Duration);
    ApplyCurrentTime();
    if (m_OnTimeChanged) {
        m_OnTimeChanged(m_CurrentTime);
    }
}

void FUISequencer::TogglePlayPause() {
    if (m_PlaybackState == ESequencePlaybackState::Playing) {
        Pause();
    } else {
        Play();
    }
}

std::shared_ptr<FUISequenceTrack> FUISequencer::AddTrack(const std::string& widgetName, EUISequencerProperty prop, Ref<SWidget> target) {
    auto track = std::make_shared<FUISequenceTrack>(widgetName, prop, target);
    m_Tracks.push_back(track);
    return track;
}

void FUISequencer::RemoveTrack(int index) {
    if (index >= 0 && index < static_cast<int>(m_Tracks.size())) {
        m_Tracks.erase(m_Tracks.begin() + index);
    }
}

void FUISequencer::BindWidget(const std::string& name, Ref<SWidget> widget) {
    for (auto& track : m_Tracks) {
        if (track && track->GetTargetWidgetName() == name) {
            track->SetTargetWidget(widget);
        }
    }
}

void FUISequencer::BindWidgets(const std::unordered_map<std::string, Ref<SWidget>>& widgetMap) {
    for (const auto& [name, widget] : widgetMap) {
        BindWidget(name, widget);
    }
}

void FUISequencer::Tick(float deltaTime) {
    if (m_PlaybackState != ESequencePlaybackState::Playing) return;
    if (!std::isfinite(deltaTime) || deltaTime < 0.0f) return;

    m_PrevTime = m_CurrentTime;
    float dt = deltaTime * m_PlayRate;

    if (m_bReverse) {
        m_CurrentTime -= dt;
        if (m_CurrentTime <= 0.0f) {
            if (m_PlaybackMode == ESequencePlaybackMode::Loop) {
                m_CurrentTime = m_Duration;
            } else if (m_PlaybackMode == ESequencePlaybackMode::PingPong) {
                m_CurrentTime = 0.0f;
                m_bReverse = false;
            } else {
                m_CurrentTime = 0.0f;
                m_PlaybackState = ESequencePlaybackState::Stopped;
                if (m_OnCompleted) m_OnCompleted();
            }
        }
    } else {
        m_CurrentTime += dt;
        if (m_CurrentTime >= m_Duration) {
            if (m_PlaybackMode == ESequencePlaybackMode::Loop) {
                m_CurrentTime = 0.0f;
            } else if (m_PlaybackMode == ESequencePlaybackMode::PingPong) {
                m_CurrentTime = m_Duration;
                m_bReverse = true;
            } else {
                m_CurrentTime = m_Duration;
                m_PlaybackState = ESequencePlaybackState::Stopped;
                if (m_OnCompleted) m_OnCompleted();
            }
        }
    }

    ApplyCurrentTime();
    if (m_OnTimeChanged) {
        m_OnTimeChanged(m_CurrentTime);
    }
}

void FUISequencer::ApplyCurrentTime() {
    auto tracksSnapshot = m_Tracks;
    for (auto& track : tracksSnapshot) {
        if (track) {
            track->EvaluateAndApply(m_CurrentTime, m_PrevTime, m_OnEvent);
        }
    }
}

nlohmann::json FUISequencer::ToJson() const {
    nlohmann::json j;
    j["name"] = m_Name;
    j["duration"] = m_Duration;
    j["play_rate"] = m_PlayRate;
    j["playback_mode"] = static_cast<int>(m_PlaybackMode);

    nlohmann::json trackArray = nlohmann::json::array();
    for (const auto& track : m_Tracks) {
        if (track) {
            trackArray.push_back(track->ToJson());
        }
    }
    j["tracks"] = trackArray;
    return j;
}

bool FUISequencer::FromJson(const nlohmann::json& j) {
    try {
        if (j.contains("name") && j["name"].is_string()) m_Name = j["name"].get<std::string>();
        if (j.contains("duration") && j["duration"].is_number()) {
            float d = j["duration"].get<float>();
            m_Duration = std::isfinite(d) ? std::max(0.01f, d) : 1.0f;
        }
        if (j.contains("play_rate") && j["play_rate"].is_number()) {
            float r = j["play_rate"].get<float>();
            m_PlayRate = std::isfinite(r) ? std::clamp(r, 0.01f, 100.0f) : 1.0f;
        }
        if (j.contains("playback_mode") && j["playback_mode"].is_number_integer()) {
            m_PlaybackMode = static_cast<ESequencePlaybackMode>(j["playback_mode"].get<int>());
        }

        m_Tracks.clear();
        if (j.contains("tracks") && j["tracks"].is_array()) {
            for (const auto& tj : j["tracks"]) {
                if (!tj.is_object()) continue;
                auto track = std::make_shared<FUISequenceTrack>("", EUISequencerProperty::Opacity);
                track->FromJson(tj);
                m_Tracks.push_back(track);
            }
        }
        return true;
    } catch (const std::exception& e) {
        UILogger::error("FUISequencer::FromJson failed: {}", e.what());
        return false;
    }
}

bool FUISequencer::SaveToFile(const std::string& filePath) const {
    std::ofstream file(filePath);
    if (!file.is_open()) return false;
    file << ToJson().dump(4);
    return file.good();
}

bool FUISequencer::LoadFromFile(const std::string& filePath) {
    std::ifstream file(filePath);
    if (!file.is_open()) return false;
    try {
        nlohmann::json j;
        file >> j;
        return FromJson(j);
    } catch (const std::exception& e) {
        UILogger::error("FUISequencer::LoadFromFile('{}') failed: {}", filePath, e.what());
        return false;
    }
}

} // namespace Engivix::UI
