#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <chrono>
#include <mutex>
#include <cstdint>

namespace Engivix {

    struct ENGIVIX_API GPUProfilePass {
        std::string Name;
        float TimeMs = 0.0f;
        float SmoothTimeMs = 0.0f;
        uint64_t Nanoseconds = 0;
        uint32_t QueryIDs[2] = { 0, 0 };
        bool QueryActive = false;
        bool QueryInFlight = false;
        std::chrono::high_resolution_clock::time_point CpuStart{};
    };

    struct ENGIVIX_API VRAMBreakdown {
        uint64_t TexturesBytes = 0;
        uint64_t MeshesBytes = 0;
        uint64_t RenderTargetsBytes = 0;
        uint64_t TotalVRAMBytes = 0;
        uint64_t DedicatedVRAMBytes = 0; // Total GPU physical VRAM (e.g. 8GB)
    };

    class ENGIVIX_API GPUProfiler {
    public:
        static GPUProfiler& Get();

        void Initialize();
        void Shutdown();

        void BeginFrame();
        void EndFrame();

        void BeginPass(const std::string& name);
        void EndPass(const std::string& name);

        std::vector<GPUProfilePass> GetPasses() const;
        float GetPassTimeMs(const std::string& name) const;
        float GetTotalGPUTimeMs() const;

        VRAMBreakdown GetVRAMBreakdown() const;

        bool ExportChromeTracing(const std::string& filePath) const;

        void SetSimulatedFallback(bool enabled) { m_SimulatedFallback = enabled; }
        bool IsSimulatedFallback() const { return m_SimulatedFallback; }

    private:
        GPUProfiler() = default;
        ~GPUProfiler() = default;

        void InitializeInternal();

        mutable std::recursive_mutex m_Mutex;
        std::unordered_map<std::string, GPUProfilePass> m_Passes;
        std::vector<std::string> m_PassOrder;
        uint32_t m_FrameIndex = 0;
        float m_TotalGPUTimeMs = 0.0f;
        bool m_SimulatedFallback = true;
        bool m_Initialized = false;
        bool m_QueryInFlight = false;

        struct TraceSample {
            std::string Name;
            uint64_t StartMicroseconds = 0;
            uint64_t DurationMicroseconds = 0;
        };
        mutable std::vector<TraceSample> m_RecentTraceSamples;
    };

    class ENGIVIX_API GPUProfileScope {
    public:
        explicit GPUProfileScope(const std::string& name) : m_Name(name) {
            GPUProfiler::Get().BeginPass(m_Name);
        }
        ~GPUProfileScope() {
            GPUProfiler::Get().EndPass(m_Name);
        }
        GPUProfileScope(const GPUProfileScope&) = delete;
        GPUProfileScope& operator=(const GPUProfileScope&) = delete;
    private:
        std::string m_Name;
    };

}
