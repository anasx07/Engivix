#pragma once
#include <vector>
#include <string>
#include <memory>
#include <algorithm>

#include "Engivix/Core/BlueprintRuntime.h"

namespace Engivix {

    struct TimelineKeyframe {
        float Time;
        float Value;

        bool operator<(const TimelineKeyframe& other) const {
            return Time < other.Time;
        }
    };

    struct TimelineCurve {
        std::string Name;
        std::vector<TimelineKeyframe> Keyframes;

        void SortKeyframes() {
            std::sort(Keyframes.begin(), Keyframes.end());
        }

        void AddKeyframe(float time, float value) {
            Keyframes.push_back({time, value});
            SortKeyframes();
        }

        float Evaluate(float time) const {
            if (Keyframes.empty()) return 0.0f;
            if (Keyframes.size() == 1) return Keyframes[0].Value;

            const std::vector<TimelineKeyframe>* sortedKeys = &Keyframes;
            std::vector<TimelineKeyframe> localSorted;
            if (!std::is_sorted(Keyframes.begin(), Keyframes.end())) {
                localSorted = Keyframes;
                std::sort(localSorted.begin(), localSorted.end());
                sortedKeys = &localSorted;
            }

            if (time <= sortedKeys->front().Time) return sortedKeys->front().Value;
            if (time >= sortedKeys->back().Time) return sortedKeys->back().Value;

            for (size_t i = 0; i < sortedKeys->size() - 1; ++i) {
                if (time >= (*sortedKeys)[i].Time && time <= (*sortedKeys)[i + 1].Time) {
                    float t0 = (*sortedKeys)[i].Time;
                    float t1 = (*sortedKeys)[i + 1].Time;
                    float v0 = (*sortedKeys)[i].Value;
                    float v1 = (*sortedKeys)[i + 1].Value;
                    if (t1 - t0 == 0.0f) return v0;
                    float alpha = (time - t0) / (t1 - t0);
                    return v0 + alpha * (v1 - v0);
                }
            }
            return sortedKeys->back().Value;
        }
    };

    class BlueprintTimeline {
    public:
        BlueprintTimeline() = default;
        BlueprintTimeline(const std::string& name, float length = 5.0f, bool loop = false)
            : m_Name(name), m_Length(length), m_Loop(loop) {}

        void AddCurve(const TimelineCurve& curve) {
            m_Curves.push_back(curve);
        }

        const std::vector<TimelineCurve>& GetCurves() const { return m_Curves; }
        std::vector<TimelineCurve>& GetCurves() { return m_Curves; }

        float GetLength() const { return m_Length; }
        void SetLength(float length) { m_Length = length; }

        bool IsLooping() const { return m_Loop; }
        void SetLooping(bool loop) { m_Loop = loop; }

        const std::string& GetName() const { return m_Name; }

    private:
        std::string m_Name;
        float m_Length = 5.0f;
        bool m_Loop = false;
        std::vector<TimelineCurve> m_Curves;
    };

    struct TimelineRuntimeState {
        std::string NodeId;
        const Engivix::RuntimeNode* Node = nullptr;
        std::shared_ptr<Engivix::RuntimeGraph> Graph;
        
        float CurrentTime = 0.0f;
        float Length = 5.0f;
        bool IsPlaying = false;
        bool IsReversing = false;
        bool IsLooping = false;
        
        TimelineCurve FloatCurve;

        void Play() {
            IsPlaying = true;
            IsReversing = false;
        }

        void PlayFromStart() {
            CurrentTime = 0.0f;
            IsPlaying = true;
            IsReversing = false;
        }

        void Stop() {
            IsPlaying = false;
        }

        void Reverse() {
            IsPlaying = true;
            IsReversing = true;
        }

        void ReverseFromStart() {
            CurrentTime = Length;
            IsPlaying = true;
            IsReversing = true;
        }

        void SetNewTime(float time) {
            CurrentTime = std::max(0.0f, std::min(Length, time));
        }
    };

}
