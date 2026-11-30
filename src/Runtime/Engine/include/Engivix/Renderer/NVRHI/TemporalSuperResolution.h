#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <vector>
#include <memory>
#include <cstdint>

namespace Engivix {

    class NVRHIRenderGraph;
    struct RGTextureHandle;

    // -------------------------------------------------------------------------
    // TSR Quality Presets
    // -------------------------------------------------------------------------
    enum class TSRQualityMode : uint32_t {
        Native = 0,             // 1.0x (Standard 1:1 TAA)
        Quality = 1,            // 1.5x (66% render res per axis, e.g. 1440p -> 4K)
        Balanced = 2,           // 1.7x (59% render res per axis)
        Performance = 3,        // 2.0x (50% render res per axis, e.g. 1080p -> 4K)
        UltraPerformance = 4,   // 3.0x (33% render res per axis, e.g. 720p -> 4K)
        Custom = 5              // Arbitrary user-specified resolution
    };

    // -------------------------------------------------------------------------
    // Constant Buffer Structure (Matches TSRCB in TSR.hlsl)
    // -------------------------------------------------------------------------
    struct alignas(16) TSRConstantBufferData {
        glm::vec4 RenderResolution = glm::vec4(1920.0f, 1080.0f, 1.0f / 1920.0f, 1.0f / 1080.0f);
        glm::vec4 DisplayResolution = glm::vec4(3840.0f, 2160.0f, 1.0f / 3840.0f, 1.0f / 2160.0f);
        glm::vec4 CameraJitter = glm::vec4(0.0f); // xy: Current UV jitter, zw: Prev UV jitter
        glm::vec4 TSRScaleParams = glm::vec4(2.0f, 0.93f, 1.25f, 0.25f); // x: UpscaleRatio, y: Feedback, z: Gamma, w: Sharpen
        glm::vec4 TSRParams = glm::vec4(0.0f, 0.0f, 1.0f, 0.0f); // x: ResetHistory, y: FrameIndex, z: AntiGhostSensitivity, w: Reserved
        glm::mat4 CurrentInvViewProj = glm::mat4(1.0f);
        glm::mat4 PrevViewProj = glm::mat4(1.0f);
    };

    // -------------------------------------------------------------------------
    // TSR Configuration Descriptor
    // -------------------------------------------------------------------------
    struct TSRDesc {
        glm::uvec2 DisplayResolution = glm::uvec2(3840, 2160);
        glm::uvec2 RenderResolution = glm::uvec2(1920, 1080);
        TSRQualityMode QualityMode = TSRQualityMode::Performance;
        float FeedbackFactor = 0.93f;
        float VarianceGamma = 1.25f;
        float SharpenStrength = 0.25f;
        uint32_t JitterPhaseCount = 16;
    };

    // -------------------------------------------------------------------------
    // Runtime Performance & Diagnostics
    // -------------------------------------------------------------------------
    struct TSRStats {
        glm::uvec2 RenderResolution = glm::uvec2(1920, 1080);
        glm::uvec2 DisplayResolution = glm::uvec2(3840, 2160);
        float ResolutionScaleRatio = 2.0f;
        float FPSGainEstimatePercentage = 75.0f; // Theoretical raster pixel reduction
        size_t VRAMUsageBytes = 0;
        uint32_t CurrentFrameIndex = 0;
    };

    // -------------------------------------------------------------------------
    // Temporal Super Resolution (TSR) & Motion Vectors Subsystem
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API TemporalSuperResolution {
    public:
        TemporalSuperResolution();
        ~TemporalSuperResolution();

        TemporalSuperResolution(const TemporalSuperResolution&) = delete;
        TemporalSuperResolution& operator=(const TemporalSuperResolution&) = delete;

        bool Init(nvrhi::IDevice* device, const TSRDesc& desc = {});
        void Shutdown();

        // Frame update & camera jitter generation
        void Update(float deltaTime);
        [[nodiscard]] glm::vec2 GetJitterUV(uint32_t frameIndex) const;
        [[nodiscard]] glm::vec2 GetJitterNDC(uint32_t frameIndex) const;

        // Resolution and mode adjustment
        void SetResolutions(uint32_t displayW, uint32_t displayH, TSRQualityMode mode = TSRQualityMode::Performance);
        void SetCustomRenderResolution(uint32_t renderW, uint32_t renderH);

        // Core Compute Dispatch
        void Dispatch(
            nvrhi::ICommandList* cl,
            nvrhi::ITexture* inputColor,
            nvrhi::ITexture* inputDepth,
            nvrhi::ITexture* inputVelocity,
            const glm::mat4& currentInvViewProj,
            const glm::mat4& prevViewProj
        );

        // Advances history buffer index (Ping-Pong)
        void EndFrame();
        void ResetHistory() noexcept { m_ResetHistory = true; }

        // RenderGraph (RDG) Integration
        RGTextureHandle RegisterPasses(
            NVRHIRenderGraph& graph,
            RGTextureHandle inputColor,
            RGTextureHandle inputDepth,
            RGTextureHandle inputVelocity
        );

        // Halton low-discrepancy sequence utility
        static float Halton(uint32_t index, uint32_t base);

        // Accessors
        [[nodiscard]] bool IsInitialized() const noexcept { return m_Initialized; }
        [[nodiscard]] nvrhi::ITexture* GetActiveHistoryTexture() const noexcept { return m_HistoryTextures[m_ActiveHistoryIndex]; }
        [[nodiscard]] nvrhi::ITexture* GetPreviousHistoryTexture() const noexcept { return m_HistoryTextures[1 - m_ActiveHistoryIndex]; }
        [[nodiscard]] nvrhi::ITexture* GetOutputTexture() const noexcept { return m_HistoryTextures[m_ActiveHistoryIndex]; }
        [[nodiscard]] nvrhi::IBuffer* GetConstantBuffer() const noexcept { return m_ConstantBuffer; }
        [[nodiscard]] const TSRStats& GetStats() const noexcept { return m_Stats; }
        [[nodiscard]] const TSRDesc& GetDesc() const noexcept { return m_Desc; }

    private:
        bool CreateResources();
        bool CreatePipelines();
        void UpdateStatsAndConstants();

        nvrhi::IDevice* m_Device = nullptr;
        bool m_Initialized = false;

        TSRDesc m_Desc;
        TSRStats m_Stats;
        TSRConstantBufferData m_CBData;

        uint32_t m_ActiveHistoryIndex = 0;
        uint32_t m_FrameCounter = 0;
        bool m_ResetHistory = true;

        glm::vec2 m_CurrentJitterUV = glm::vec2(0.0f);
        glm::vec2 m_PrevJitterUV = glm::vec2(0.0f);

        // Double-buffered display-res textures
        nvrhi::TextureHandle m_HistoryTextures[2];
        nvrhi::BufferHandle m_ConstantBuffer;

        nvrhi::SamplerHandle m_PointSampler;
        nvrhi::SamplerHandle m_LinearSampler;

        // Compute Pipeline & Bindings
        nvrhi::ShaderHandle m_TSRShader;
        nvrhi::BindingLayoutHandle m_BindingLayout;
        nvrhi::ComputePipelineHandle m_ComputePipeline;
        nvrhi::BindingSetHandle m_BindingSets[2];

        // Cached inputs for descriptor recreation
        nvrhi::ITexture* m_CachedInputColor = nullptr;
        nvrhi::ITexture* m_CachedInputDepth = nullptr;
        nvrhi::ITexture* m_CachedInputVelocity = nullptr;
    };

} // namespace Engivix