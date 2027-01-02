#pragma once

#include <glm/glm.hpp>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

namespace Engivix::Tools {

    enum class TelemetryProfile {
        ArenaVanguard180,
        NightStreetRacer60,
        HeavyOpenWorld4K,
        LiveEngine
    };

    struct PassTelemetry {
        std::string Name;
        float CurrentMs = 0.0f;
        float SmoothMs = 0.0f;
        float PeakMs = 0.0f;
        int DrawCalls = 0;
        glm::vec4 Color{ 0.35f, 0.72f, 1.0f, 1.0f };
    };

    struct MemoryTelemetry {
        float VramUsedMB = 248.0f;
        float VramBudgetMB = 4096.0f;
        float RamUsedMB = 799.0f;
        float RamBudgetMB = 8192.0f;
        int ShadowAtlasUsedCells = 432;
        int ShadowAtlasTotalCells = 1024;
        float RingUsedMB = 0.2f;
        float RingTotalMB = 128.0f;
    };

    class ProfilerModel {
    public:
        static constexpr size_t kHistoryCapacity = 120;

        ProfilerModel();

        void SetProfile(TelemetryProfile profile);
        TelemetryProfile GetProfile() const { return m_Profile; }
        const char* GetProfileName() const;

        void Sample(float dt, float wallFrameMs, float gpuMs);
        void ResetPeaks();

        // Tuning (Expert Settings)
        float BudgetTargetMs = 16.67f;
        float SmoothingAlpha = 0.14f;
        float ChartYMaxMs = 24.0f;
        bool AutoScaleY = true;

        // Read-only telemetry accessors
        float GetCurrentFPS() const { return m_CurrentFPS; }
        float GetCurrentFrameMs() const { return m_CurrentFrameMs; }
        float GetCurrentGpuMs() const { return m_CurrentGpuMs; }
        float GetPeakFrameMs() const { return m_PeakFrameMs; }
        float GetAvgFrameMs() const;
        int GetTotalDrawCalls() const { return m_TotalDrawCalls; }
        uint64_t GetFrameCounter() const { return m_FrameCounter; }

        const std::deque<float>& GetFrameHistory() const { return m_FrameHistory; }
        const std::deque<float>& GetGpuHistory() const { return m_GpuHistory; }
        const std::vector<PassTelemetry>& GetPasses() const { return m_Passes; }
        const MemoryTelemetry& GetMemory() const { return m_Memory; }

        bool ExportCSV(const std::string& path) const;
        bool ExportJSON(const std::string& path) const;

    private:
        void SeedPassesForProfile(TelemetryProfile profile);

        TelemetryProfile m_Profile = TelemetryProfile::ArenaVanguard180;
        std::vector<PassTelemetry> m_Passes;
        std::deque<float> m_FrameHistory;
        std::deque<float> m_GpuHistory;
        MemoryTelemetry m_Memory;

        float m_CurrentFPS = 180.0f;
        float m_CurrentFrameMs = 5.55f;
        float m_CurrentGpuMs = 1.66f;
        float m_PeakFrameMs = 5.55f;
        int m_TotalDrawCalls = 36;
        uint64_t m_FrameCounter = 0;
        double m_Elapsed = 0.0;
    };

} // namespace Engivix::Tools
