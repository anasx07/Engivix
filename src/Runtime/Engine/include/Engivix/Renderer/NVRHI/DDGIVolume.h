#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <vector>
#include <memory>
#include <cstdint>

namespace Engivix {

    class NVRHIRenderGraph;

    // -------------------------------------------------------------------------
    // DDGI Data Structures & Constant Buffer Layouts
    // -------------------------------------------------------------------------
    struct alignas(16) DDGIConstantBufferData {
        glm::vec4 GridOrigin = glm::vec4(-16.0f, 0.0f, -16.0f, 50.0f); // xyz: Origin min, w: MaxRayDistance
        glm::vec4 GridSpacing = glm::vec4(2.0f, 2.0f, 2.0f, 0.85f);    // xyz: Spacing between probes, w: EnergyPreservation
        glm::uvec4 ProbeCount = glm::uvec4(16, 8, 16, 2048);           // xyz: Count (X, Y, Z), w: TotalProbes
        glm::vec4 ProbeParams = glm::vec4(0.97f, 0.25f, 0.15f, 1.0f);  // x: Hysteresis, y: NormalBias, z: ViewBias, w: IndirectIntensity
        glm::uvec4 TextureDimensions = glm::uvec4(512, 256, 1024, 512); // x: IrradianceWidth, y: IrradianceHeight, z: DepthWidth, w: DepthHeight
        glm::uvec4 RayParams = glm::uvec4(64, 8, 16, 0);               // x: RaysPerProbe, y: IrradianceProbeSize (8), z: DepthProbeSize (16), w: FrameIndex
        glm::vec4 RandomRotation = glm::vec4(0.0f, 0.0f, 64.0f, 32.0f); // xy: Random rotation per frame, zw: ProbesPerRow, ProbesPerCol
    };

    struct alignas(16) DDGISceneLightingData {
        glm::vec4 SunDirection = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f); // xyz: Sun dir, w: intensity
        glm::vec4 SunColor = glm::vec4(1.0f, 0.95f, 0.85f, 1.0f);     // rgb: Sun color, w: shadowEnabled
        glm::vec4 SkyColor = glm::vec4(0.2f, 0.4f, 0.8f, 1.0f);       // rgb: Sky color, w: sky intensity
        glm::vec4 GroundColor = glm::vec4(0.15f, 0.12f, 0.10f, 0.2f); // rgb: Ground albedo, w: ambient floor
    };

    struct DDGIVolumeDesc {
        glm::vec3 Origin = glm::vec3(-16.0f, 0.0f, -16.0f);
        glm::uvec3 ProbeCount = glm::uvec3(16, 8, 16);
        glm::vec3 ProbeSpacing = glm::vec3(2.0f, 2.0f, 2.0f);
        uint32_t RaysPerProbe = 64;
        float Hysteresis = 0.97f;
        float NormalBias = 0.25f;
        float ViewBias = 0.15f;
        float IndirectIntensity = 1.0f;
        float EnergyPreservation = 0.85f;
        float MaxRayDistance = 50.0f;
    };

    struct DDGIStats {
        uint32_t TotalProbes = 2048;
        uint32_t RaysPerProbe = 64;
        uint32_t TotalRays = 131072;
        glm::uvec2 IrradianceAtlasRes = glm::uvec2(512, 256);
        glm::uvec2 DepthAtlasRes = glm::uvec2(1024, 512);
        size_t VRAMUsageBytes = 0;
        uint32_t CurrentFrameIndex = 0;
    };

    // -------------------------------------------------------------------------
    // DDGIVolume: Real-time Multi-Bounce Irradiance Probe Field (Lumen-Lite Model)
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API DDGIVolume {
    public:
        static constexpr uint32_t IRRADIANCE_PROBE_SIZE = 8;  // 6x6 interior + 2 border
        static constexpr uint32_t DEPTH_PROBE_SIZE = 16;      // 14x14 interior + 2 border

        DDGIVolume();
        ~DDGIVolume();

        DDGIVolume(const DDGIVolume&) = delete;
        DDGIVolume& operator=(const DDGIVolume&) = delete;

        bool Init(nvrhi::IDevice* device, const DDGIVolumeDesc& desc = {});
        void Shutdown();

        // Updates grid origin and frame parameters
        void Update(const glm::vec3& centerPosition, float deltaTime);
        void SetLighting(const glm::vec3& sunDir, const glm::vec3& sunColor, float sunIntensity, const glm::vec3& skyColor);
        bool SetTLAS(nvrhi::rt::IAccelStruct* tlas);

        // Core Compute Passes
        void DispatchRays(nvrhi::ICommandList* cl);
        void DispatchIrradiance(nvrhi::ICommandList* cl);
        void DispatchDepth(nvrhi::ICommandList* cl);
        void DispatchBorders(nvrhi::ICommandList* cl);
        void ExecuteAll(nvrhi::ICommandList* cl);

        // Advances temporal buffer index
        void EndFrame();

        // RenderGraph (RDG) Integration
        void RegisterPasses(NVRHIRenderGraph& graph);

        // Accessors
        [[nodiscard]] bool IsInitialized() const noexcept { return m_Initialized; }
        [[nodiscard]] nvrhi::ITexture* GetActiveIrradianceTexture() const noexcept { return m_IrradianceTextures[m_ActiveIndex]; }
        [[nodiscard]] nvrhi::ITexture* GetHistoryIrradianceTexture() const noexcept { return m_IrradianceTextures[1 - m_ActiveIndex]; }
        [[nodiscard]] nvrhi::ITexture* GetActiveDepthTexture() const noexcept { return m_DepthTextures[m_ActiveIndex]; }
        [[nodiscard]] nvrhi::ITexture* GetHistoryDepthTexture() const noexcept { return m_DepthTextures[1 - m_ActiveIndex]; }
        [[nodiscard]] nvrhi::IBuffer* GetConstantBuffer() const noexcept { return m_ConstantBuffer; }
        [[nodiscard]] const DDGIStats& GetStats() const noexcept { return m_Stats; }
        [[nodiscard]] const DDGIVolumeDesc& GetDesc() const noexcept { return m_Desc; }

    private:
        bool CreateResources();
        bool CreatePipelines();
        bool CreateRayTraceBindingSets();

        nvrhi::IDevice* m_Device = nullptr;
        bool m_Initialized = false;

        DDGIVolumeDesc m_Desc;
        DDGIStats m_Stats;
        DDGIConstantBufferData m_CBData;
        DDGISceneLightingData m_LightingData;

        uint32_t m_ActiveIndex = 0;
        uint32_t m_FrameCounter = 0;

        // Double-buffered Atlases for temporal hysteresis
        nvrhi::TextureHandle m_IrradianceTextures[2];
        nvrhi::TextureHandle m_DepthTextures[2];
        nvrhi::BufferHandle m_RayDataBuffer;
        nvrhi::BufferHandle m_ConstantBuffer;
        nvrhi::BufferHandle m_SceneLightingCB;

        nvrhi::SamplerHandle m_LinearClampSampler;
        nvrhi::SamplerHandle m_PointClampSampler;
        nvrhi::rt::IAccelStruct* m_TLAS = nullptr;

        // Compute Pipelines & Bindings
        nvrhi::BindingLayoutHandle m_RayTraceBindingLayout;
        nvrhi::ShaderHandle m_RayTraceShader;
        nvrhi::ComputePipelineHandle m_RayTracePipeline;
        nvrhi::BindingSetHandle m_RayTraceBindingSet[2];

        nvrhi::BindingLayoutHandle m_UpdateBindingLayout;
        nvrhi::ShaderHandle m_UpdateIrradianceShader;
        nvrhi::ComputePipelineHandle m_UpdateIrradiancePipeline;
        nvrhi::BindingSetHandle m_UpdateIrradianceBindingSet[2];

        nvrhi::ShaderHandle m_UpdateDepthShader;
        nvrhi::ComputePipelineHandle m_UpdateDepthPipeline;
        nvrhi::BindingSetHandle m_UpdateDepthBindingSet[2];

        nvrhi::ShaderHandle m_UpdateBordersShader;
        nvrhi::ComputePipelineHandle m_UpdateBordersPipeline;
        nvrhi::BindingSetHandle m_UpdateBordersBindingSet[2];
    };

} // namespace Engivix
