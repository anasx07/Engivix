#include "ProfilerModel.h"

#include <Engivix/Renderer/GPUProfiler.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>

namespace Engivix::Tools {

    ProfilerModel::ProfilerModel() {
        SetProfile(TelemetryProfile::ArenaVanguard180);
    }

    void ProfilerModel::SetProfile(TelemetryProfile profile) {
        m_Profile = profile;
        m_FrameHistory.clear();
        m_GpuHistory.clear();
        m_PeakFrameMs = 0.0f;
        SeedPassesForProfile(profile);

        // Pre-seed history so charts look immediately alive on frame 1
        for (int i = 0; i < 64; ++i) {
            Sample(1.0f / 60.0f, 5.6f, 1.7f);
        }
    }

    const char* ProfilerModel::GetProfileName() const {
        switch (m_Profile) {
            case TelemetryProfile::ArenaVanguard180:   return "ArenaVanguard (180 FPS)";
            case TelemetryProfile::NightStreetRacer60: return "Night Street Racer (60 FPS)";
            case TelemetryProfile::HeavyOpenWorld4K:   return "Heavy Open-World 4K";
            case TelemetryProfile::LiveEngine:         return "Live Engine GPUProfiler";
            default:                                   return "Unknown";
        }
    }

    void ProfilerModel::SeedPassesForProfile(TelemetryProfile profile) {
        m_Passes.clear();
        switch (profile) {
            case TelemetryProfile::ArenaVanguard180:
                m_Passes = {
                    { "GPU Culling & Hi-Z",   0.15f, 0.15f, 0.18f,  2, { 0.30f, 0.72f, 1.00f, 1.0f } },
                    { "Shadow Pre-Pass",      0.07f, 0.07f, 0.11f,  6, { 0.96f, 0.68f, 0.25f, 1.0f } },
                    { "GBuffer Pass",         0.62f, 0.62f, 0.74f, 12, { 0.35f, 0.85f, 0.56f, 1.0f } },
                    { "Clustered Lighting",   0.34f, 0.34f, 0.42f,  3, { 0.95f, 0.45f, 0.42f, 1.0f } },
                    { "Atmosphere & Fog",     1.18f, 1.18f, 1.32f,  2, { 0.58f, 0.50f, 0.98f, 1.0f } },
                    { "GPU Particles & VFX",  0.73f, 0.73f, 0.96f,  6, { 1.00f, 0.55f, 0.22f, 1.0f } },
                    { "SSR & SSGI",           0.17f, 0.17f, 0.25f,  2, { 0.28f, 0.88f, 0.90f, 1.0f } },
                    { "PostProcess & UI",     0.12f, 0.12f, 0.18f,  3, { 0.82f, 0.84f, 0.92f, 1.0f } },
                };
                m_Memory = { 248.0f, 4096.0f, 799.0f, 8192.0f, 432, 1024, 0.35f, 128.0f };
                break;

            case TelemetryProfile::NightStreetRacer60:
                m_Passes = {
                    { "GPU Culling & Hi-Z",   0.42f, 0.42f, 0.55f,  8, { 0.30f, 0.72f, 1.00f, 1.0f } },
                    { "Shadow Atlas (4K)",    1.95f, 1.95f, 2.40f, 28, { 0.96f, 0.68f, 0.25f, 1.0f } },
                    { "GBuffer (Instanced)",  1.80f, 1.80f, 2.15f, 44, { 0.35f, 0.85f, 0.56f, 1.0f } },
                    { "Clustered Lights",     1.45f, 1.45f, 1.82f,  6, { 0.95f, 0.45f, 0.42f, 1.0f } },
                    { "Temporal Froxel Fog",  2.35f, 2.35f, 2.90f,  4, { 0.58f, 0.50f, 0.98f, 1.0f } },
                    { "GPU Particles & Sparks",0.88f,0.88f, 1.35f, 12, { 1.00f, 0.55f, 0.22f, 1.0f } },
                    { "SSR Wet Asphalt",      1.65f, 1.65f, 2.10f,  4, { 0.28f, 0.88f, 0.90f, 1.0f } },
                    { "Bloom / TAA / UI",     0.95f, 0.95f, 1.25f,  8, { 0.82f, 0.84f, 0.92f, 1.0f } },
                };
                m_Memory = { 1840.0f, 4096.0f, 2410.0f, 8192.0f, 768, 1024, 18.4f, 128.0f };
                break;

            case TelemetryProfile::HeavyOpenWorld4K:
                m_Passes = {
                    { "GPU Culling & Hi-Z",   0.85f, 0.85f, 1.15f, 16, { 0.30f, 0.72f, 1.00f, 1.0f } },
                    { "VSM / Shadow Atlas",   4.10f, 4.10f, 5.20f, 82, { 0.96f, 0.68f, 0.25f, 1.0f } },
                    { "GBuffer + Foliage",    3.90f, 3.90f, 4.65f,124, { 0.35f, 0.85f, 0.56f, 1.0f } },
                    { "Clustered Lighting",   2.25f, 2.25f, 2.90f, 10, { 0.95f, 0.45f, 0.42f, 1.0f } },
                    { "Volumetric Clouds/Fog",3.60f, 3.60f, 4.45f,  8, { 0.58f, 0.50f, 0.98f, 1.0f } },
                    { "VAT Crowd + Particles",2.40f, 2.40f, 3.15f, 36, { 1.00f, 0.55f, 0.22f, 1.0f } },
                    { "SSR & SSGI",           2.95f, 2.95f, 3.70f,  6, { 0.28f, 0.88f, 0.90f, 1.0f } },
                    { "HDR / TAA / UI",       1.55f, 1.55f, 2.05f, 10, { 0.82f, 0.84f, 0.92f, 1.0f } },
                };
                m_Memory = { 3620.0f, 4096.0f, 6120.0f, 8192.0f, 944, 1024, 96.5f, 128.0f };
                break;

            case TelemetryProfile::LiveEngine:
                m_Passes = {
                    { "Slate UI Batch Pass",  0.40f, 0.40f, 0.60f, 14, { 0.30f, 0.72f, 1.00f, 1.0f } },
                };
                m_Memory = { 128.0f, 4096.0f, 512.0f, 8192.0f, 0, 1024, 0.1f, 128.0f };
                break;
        }
    }

    void ProfilerModel::Sample(float dt, float wallFrameMs, float gpuMs) {
        m_Elapsed += static_cast<double>(dt);
        ++m_FrameCounter;

        const float alpha = std::clamp(SmoothingAlpha, 0.02f, 1.0f);
        float totalGpu = 0.0f;
        int totalDraws = 0;

        if (m_Profile == TelemetryProfile::LiveEngine) {
            auto livePasses = Engivix::GPUProfiler::Get().GetPasses();
            if (!livePasses.empty()) {
                m_Passes.clear();
                static const glm::vec4 kPalette[] = {
                    { 0.30f, 0.72f, 1.00f, 1.0f }, { 0.96f, 0.68f, 0.25f, 1.0f },
                    { 0.35f, 0.85f, 0.56f, 1.0f }, { 0.95f, 0.45f, 0.42f, 1.0f },
                    { 0.58f, 0.50f, 0.98f, 1.0f }, { 1.00f, 0.55f, 0.22f, 1.0f },
                };
                for (size_t i = 0; i < livePasses.size(); ++i) {
                    const auto& lp = livePasses[i];
                    PassTelemetry pt;
                    pt.Name = lp.Name;
                    pt.CurrentMs = std::max(0.01f, lp.TimeMs);
                    pt.SmoothMs = std::max(0.01f, lp.SmoothTimeMs);
                    pt.PeakMs = std::max(pt.CurrentMs, pt.SmoothMs);
                    pt.DrawCalls = 4;
                    pt.Color = kPalette[i % 6];
                    totalGpu += pt.SmoothMs;
                    totalDraws += pt.DrawCalls;
                    m_Passes.push_back(std::move(pt));
                }
            } else {
                totalGpu = std::max(0.15f, gpuMs);
                totalDraws = 14;
                if (!m_Passes.empty()) {
                    m_Passes[0].CurrentMs = totalGpu;
                    m_Passes[0].SmoothMs = m_Passes[0].SmoothMs * (1.0f - alpha) + totalGpu * alpha;
                    m_Passes[0].PeakMs = std::max(m_Passes[0].PeakMs, totalGpu);
                }
            }

            const auto vram = Engivix::GPUProfiler::Get().GetVRAMBreakdown();
            if (vram.DedicatedVRAMBytes > 0) {
                m_Memory.VramBudgetMB = static_cast<float>(vram.DedicatedVRAMBytes) / (1024.0f * 1024.0f);
            }
            if (vram.TotalVRAMBytes > 0) {
                m_Memory.VramUsedMB = static_cast<float>(vram.TotalVRAMBytes) / (1024.0f * 1024.0f);
            }

            m_CurrentFrameMs = std::max(0.1f, wallFrameMs);
            m_CurrentGpuMs = totalGpu;
            m_CurrentFPS = 1000.0f / std::max(0.1f, m_CurrentFrameMs);
            m_TotalDrawCalls = totalDraws;
        } else {
            // Smooth synthetic telemetry wave + occasional realistic micro-spike for visual chart testing
            const float t = static_cast<float>(m_Elapsed);
            const bool microSpike = (m_FrameCounter % 47 == 0);
            for (size_t i = 0; i < m_Passes.size(); ++i) {
                auto& p = m_Passes[i];
                const float wave = 1.0f + 0.08f * std::sin(t * 2.1f + static_cast<float>(i) * 1.13f)
                                        + 0.04f * std::sin(t * 5.7f + static_cast<float>(i) * 0.7f);
                const float spike = (microSpike && (i == 1 || i == 4)) ? 1.28f : 1.0f;
                const float raw = std::max(0.02f, p.SmoothMs * wave * spike);
                p.CurrentMs = raw;
                p.SmoothMs = p.SmoothMs * (1.0f - alpha) + p.CurrentMs * alpha;
                p.PeakMs = std::max(p.PeakMs, p.CurrentMs);
                totalGpu += p.CurrentMs;
                totalDraws += p.DrawCalls;
            }

            const float cpuOverhead = (m_Profile == TelemetryProfile::ArenaVanguard180) ? 2.15f :
                                      (m_Profile == TelemetryProfile::NightStreetRacer60) ? 3.8f : 4.2f;
            m_CurrentGpuMs = totalGpu;
            m_CurrentFrameMs = std::max(totalGpu + 0.4f, totalGpu * 0.85f + cpuOverhead);
            m_CurrentFPS = 1000.0f / std::max(0.1f, m_CurrentFrameMs);
            m_TotalDrawCalls = totalDraws;

            // Gentle realistic wobble on ring allocator
            m_Memory.RingUsedMB = std::max(0.1f, m_Memory.RingUsedMB * (0.985f + 0.015f * (1.0f + 0.15f * std::sin(t * 3.0f))));
        }

        m_PeakFrameMs = std::max(m_PeakFrameMs, m_CurrentFrameMs);

        m_FrameHistory.push_back(m_CurrentFrameMs);
        while (m_FrameHistory.size() > kHistoryCapacity) m_FrameHistory.pop_front();

        m_GpuHistory.push_back(m_CurrentGpuMs);
        while (m_GpuHistory.size() > kHistoryCapacity) m_GpuHistory.pop_front();
    }

    void ProfilerModel::ResetPeaks() {
        m_PeakFrameMs = m_CurrentFrameMs;
        for (auto& p : m_Passes) {
            p.PeakMs = p.CurrentMs;
        }
    }

    float ProfilerModel::GetAvgFrameMs() const {
        if (m_FrameHistory.empty()) return m_CurrentFrameMs;
        float sum = 0.0f;
        for (float v : m_FrameHistory) sum += v;
        return sum / static_cast<float>(m_FrameHistory.size());
    }

    bool ProfilerModel::ExportCSV(const std::string& path) const {
        std::ofstream out(path, std::ios::trunc);
        if (!out.is_open()) return false;
        out << "Pass,AvgMs,PeakMs,PercentOfGpu,DrawCalls\n";
        const float denom = std::max(0.001f, m_CurrentGpuMs);
        for (const auto& p : m_Passes) {
            out << "\"" << p.Name << "\","
                << std::fixed << std::setprecision(3) << p.SmoothMs << ","
                << p.PeakMs << ","
                << (p.SmoothMs / denom * 100.0f) << ","
                << p.DrawCalls << "\n";
        }
        return out.good();
    }

    bool ProfilerModel::ExportJSON(const std::string& path) const {
        nlohmann::json j;
        j["profile"] = GetProfileName();
        j["fps"] = m_CurrentFPS;
        j["frameMs"] = m_CurrentFrameMs;
        j["gpuMs"] = m_CurrentGpuMs;
        j["peakFrameMs"] = m_PeakFrameMs;
        j["drawCalls"] = m_TotalDrawCalls;
        j["memory"] = {
            { "vramUsedMB", m_Memory.VramUsedMB },
            { "vramBudgetMB", m_Memory.VramBudgetMB },
            { "ramUsedMB", m_Memory.RamUsedMB },
            { "ramBudgetMB", m_Memory.RamBudgetMB },
            { "shadowAtlasUsedCells", m_Memory.ShadowAtlasUsedCells },
            { "shadowAtlasTotalCells", m_Memory.ShadowAtlasTotalCells },
            { "ringUsedMB", m_Memory.RingUsedMB },
            { "ringTotalMB", m_Memory.RingTotalMB }
        };
        j["passes"] = nlohmann::json::array();
        for (const auto& p : m_Passes) {
            j["passes"].push_back({
                { "name", p.Name },
                { "avgMs", p.SmoothMs },
                { "peakMs", p.PeakMs },
                { "drawCalls", p.DrawCalls }
            });
        }
        std::ofstream out(path, std::ios::trunc);
        if (!out.is_open()) return false;
        out << j.dump(2);
        return out.good();
    }

} // namespace Engivix::Tools
