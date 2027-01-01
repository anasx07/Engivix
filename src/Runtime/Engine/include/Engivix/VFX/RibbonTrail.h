#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace Engivix {

    enum class RibbonTrailPreset : int {
        SwordSlash = 0,
        Fire       = 1,
        Frost      = 2,
        Neon       = 3,
        Arcane     = 4,
        Blood      = 5
    };

    struct RibbonTrailStyle {
        glm::vec3 BaseColor = { 0.667f, 0.753f, 0.831f }; // #AAC0D4
        glm::vec3 MidColor  = { 0.894f, 0.925f, 0.957f }; // #E4ECF4
        glm::vec3 TipColor  = { 1.000f, 1.000f, 1.000f }; // #FFFFFF
        int Layers          = 2;
        float Reach         = 1.30f;
        float Width         = 0.95f;
        float Streak        = 1.00f;
        float RimGlow       = 0.30f;
        float NoiseScale    = 0.60f;
        float FlowSpeed     = 2.60f;
        float Erosion       = 0.75f;
        float Intensity     = 1.10f;
        float Lifetime      = 0.33f;
    };

    struct RibbonTrailSample {
        float Time = 0.0f;
        glm::vec3 Root{ 0.0f };
        glm::vec3 Tip{ 0.0f };
        float Distance = 0.0f;
    };

    struct RibbonTrailVertex {
        glm::vec3 Position{ 0.0f };
        glm::vec2 UV{ 0.0f };
        float Dist = 0.0f;
    };

    // Pure CPU smooth arc-interpolated ribbon builder (matches Rigmatik v1.3 3-degree max arc step).
    // Reusable for melee slashes, car taillight ribbons, football power-shot trails, and projectiles.
    class ENGIVIX_API RibbonTrailBuilder {
    public:
        static constexpr float kSweepMeters = 2.0f;
        static constexpr float kArcStepRad  = 0.05235988f; // 3 degrees
        static constexpr int   kArcMaxSub   = 16;

        static RibbonTrailStyle GetPresetStyle(RibbonTrailPreset preset);
        static bool LoadRigmatikTrailJson(const std::string& filePath, RibbonTrailStyle& outStyle);

        void Reset();
        void Update(float dt, bool emitting, const glm::vec3& rootPos, const glm::vec3& tipPos, float lifetime);

        bool IsVisible() const;
        float GetHeadU() const;
        float GetTailU() const;
        float GetFade() const { return m_Fade; }
        size_t GetSampleCount() const { return m_Samples.size(); }

        void BuildGeometry(float width, float reach, std::vector<RibbonTrailVertex>& outVerts, std::vector<uint32_t>& outIndices) const;

    private:
        void AddSample(float t, const glm::vec3& root, const glm::vec3& tip);
        void ArcFill(const RibbonTrailSample& prev, float t1, const glm::vec3& root1, const glm::vec3& tip1);
        float SampleUAt(float t) const;

        std::vector<RibbonTrailSample> m_Samples;
        float m_Now = 0.0f;
        float m_EndTime = 0.0f;
        float m_Fade = 0.0f;
        float m_Lifetime = 0.33f;
        float m_TotalDist = 0.0f;
        bool m_Emitting = false;
        bool m_Frozen = false;
    };

} // namespace Engivix
