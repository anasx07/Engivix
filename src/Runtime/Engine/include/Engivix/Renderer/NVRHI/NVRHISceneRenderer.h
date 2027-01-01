#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "Engivix/Renderer/NVRHI/NVRHIShadowSubsystem.h"
#include "Engivix/Renderer/Meshlet.h"
#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <array>
#include <memory>
#include <unordered_map>
#include <vector>
#include <functional>

namespace Engivix {

    class Scene;
    class Mesh;
    struct MeshRendererComponent;
    struct ParticleEmitterComponent;
    enum class DecalBlendMode : uint32_t;
    struct DecalComponent;
    class MaterialAsset;
    class VirtualShadowMap;
    class GPUOcclusionCulling;
    class DDGIVolume;
    struct DDGIVolumeDesc;
    class TemporalSuperResolution;
    struct TSRDesc;

    enum class NVRHIRenderPath {
        Forward,
        Deferred
    };

    enum class ToneMapperType : uint32_t {
        ACES = 0,
        Reinhard = 1,
        Uncharted2 = 2,
        Linear = 3
    };

    struct NVRHISceneRenderStats {
        uint32_t drawCalls = 0;
        uint32_t instances = 0;
        uint32_t triangles = 0;
        float frameTimeMs = 0.0f;
        float gpuTimeMs = 0.0f;
        uint32_t culledInstances = 0;
        uint32_t frustumCulled = 0;
        uint32_t hiZCulled = 0;
        uint32_t activeParticles = 0;
        uint32_t totalMeshlets = 0;
        uint32_t visibleMeshlets = 0;
        uint32_t coneCulledMeshlets = 0;
        uint32_t frustumCulledMeshlets = 0;
        uint32_t lodCulledMeshlets = 0;
        uint32_t hiZCulledMeshlets = 0;
        bool meshShaderSupported = false;
        bool meshShaderUsed = false;
        uint32_t meshShaderDispatches = 0;
        bool bindlessEnabled = false;
        // Shadow Pass Culling & Batching Stats
        uint32_t shadowDrawCalls = 0;
        uint32_t shadowCulledInstances = 0;
        uint32_t shadowTotalInstances = 0;
        uint32_t cachedShadowsUsed = 0;
        // Shared Dynamic 2D Shadow Atlas Stats
        uint32_t shadowAtlasUsedCells = 0;
        uint32_t shadowAtlasTotalCells = 0;
        uint32_t shadowAtlasPointLights = 0;
        uint32_t shadowAtlasSpotLights = 0;
        // Hardware Ray Tracing Stats
        bool rayTracingSupported = false;
        bool rayTracedShadowsPass = false;
        bool rayTracedReflectionsPass = false;
        bool tlasRefitted = false;
        uint32_t tlasRebuildCount = 0;
        uint32_t tlasRefitCount = 0;
        uint32_t blasCount = 0;
        uint32_t tlasInstanceCount = 0;
        // Subsurface Scattering Stats
        bool subsurfaceScatteringPass = false;
        uint32_t subsurfaceObjectCount = 0;
    };

    class ENG_RENDERER_API NVRHISceneRenderer {
    public:
        static constexpr uint32_t CASCADE_COUNT = 4;
        static constexpr uint32_t SHADOW_MAP_RESOLUTION = 2048;
        static constexpr uint32_t SPOT_SHADOW_MAP_RESOLUTION = 1024;
        static constexpr uint32_t POINT_SHADOW_MAP_RESOLUTION = 512;
        static constexpr uint32_t MAX_SHADOW_POINT_LIGHTS = 4;
        static constexpr uint32_t MAX_SHADOW_SPOT_LIGHTS = 4;

        NVRHISceneRenderer();
        ~NVRHISceneRenderer();

        bool Init();
        void Shutdown();
        static void ShutdownStaticResources();
        static void PreloadCameraVisualizerMesh();
        bool IsInitialized() const;
        void InvalidatePipelines(const std::string& shaderNameOrPath = "");
        void InvalidateGeometryCache();
        void InvalidateMeshGeometry(const Ref<Mesh>& mesh);
        void InvalidateMeshGeometry(uint64_t key);

        void RenderScene(
            std::shared_ptr<Scene> scene,
            const glm::mat4& view,
            const glm::mat4& proj,
            NVRHIViewport* viewport,
            float deltaTime = 0.016f
        );

        void SetActiveViewport(NVRHIViewport* viewport);
        NVRHIViewport* GetActiveViewport() const;
        ViewportTemporalContext& GetActiveTemporalContext();
        const ViewportTemporalContext& GetActiveTemporalContext() const;

        const NVRHISceneRenderStats& GetStats() const;
        
        NVRHIRenderPath GetRenderPath() const;
        void SetRenderPath(NVRHIRenderPath path) ;

        bool IsSSAOEnabled() const;
        void SetSSAOEnabled(bool enabled) ;
        void SetSSAORadius(float radius) ;
        void SetSSAOBias(float bias) ;
        void SetSSAOIntensity(float intensity) ;

        nvrhi::ITexture* GetGBufferAlbedo() const;
        nvrhi::ITexture* GetGBufferNormal() const;
        nvrhi::ITexture* GetGBufferMaterial() const;
        nvrhi::ITexture* GetGBufferEmissive() const;
        nvrhi::ITexture* GetGBufferDepth() const;
        nvrhi::IFramebuffer* GetGBufferFramebuffer() const;
        nvrhi::IGraphicsPipeline* GetGBufferPipeline() const;
        nvrhi::IGraphicsPipeline* GetFallbackGBufferPipeline() const;
        nvrhi::IGraphicsPipeline* GetOrCreateMaterialGBufferPipeline(const Ref<MaterialAsset>& mat, bool async = true);
        void PrewarmSceneMaterials(std::shared_ptr<Scene> scene, std::function<void(float progress, const std::string& status)> onProgress = nullptr);
        static void PopulateMaterialDynamicParams(
            const MaterialAsset& mat,
            float opacity,
            glm::vec4& outEffectParams,
            glm::vec4& outAnimParams,
            glm::vec4& outDistortionParams,
            glm::vec4& outHitFlashParams
        );
        nvrhi::IGraphicsPipeline* GetMainPipeline() const;
        nvrhi::ITexture* GetSSAOTexture() const;
        nvrhi::ITexture* GetSSAOBlurredTexture() const;

        nvrhi::ITexture* GetShadowDepthTexture() const;
        nvrhi::IFramebuffer* GetShadowFramebuffer() const;
        nvrhi::IFramebuffer* GetShadowCascadeFramebuffer(uint32_t cascade) const;
        const std::array<glm::mat4, 4>& GetCascadeLightSpaceMatrices() const;
        const glm::vec4& GetCascadeSplits() const;
        bool IsCSMDebugEnabled() const;
        void SetCSMDebugEnabled(bool debug) ;
        float GetCSMSplitLambda() const;
        void SetCSMSplitLambda(float lambda) ;
        float GetCSMBlendRange() const;
        void SetCSMBlendRange(float blend) ;
        float GetCSMMaxDistance() const;
        void SetCSMMaxDistance(float dist) ;

        glm::vec4 ComputeCascadeSplits(float nearPlane, float farPlane);
        glm::mat4 ComputeCascadeLightSpaceMatrix(
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& lightDir,
            float cascadeNear,
            float cascadeFar
        );
        nvrhi::ITexture* GetSpotShadowDepthTexture() const;
        nvrhi::IFramebuffer* GetSpotShadowFramebuffer() const;
        nvrhi::ITexture* GetSpotShadowArrayTexture() const;
        nvrhi::IFramebuffer* GetSpotShadowArrayFramebuffer(uint32_t slot) const;
        nvrhi::ITexture* GetPointShadowTexture() const;
        nvrhi::IFramebuffer* GetPointShadowFramebuffer(uint32_t face) const;
        nvrhi::ITexture* GetPointShadowArrayTexture() const;
        nvrhi::IFramebuffer* GetPointShadowArrayFramebuffer(uint32_t slot, uint32_t face) const;
        uint32_t GetCachedShadowsUsed() const;
        void InvalidateShadowCache();
        uint32_t GetShadowDrawCalls() const;
        uint32_t GetShadowCulledInstances() const;
        uint32_t GetShadowTotalInstances() const;
        nvrhi::IBuffer* GetShadowTransformsBuffer() const;
        nvrhi::ITexture* GetBRDFLutTexture() const;
        nvrhi::ITexture* GetIrradianceTexture() const;
        nvrhi::ITexture* GetPrefilterEnvTexture() const;
        bool IsIBLInitialized() const;
        void SetEnvironmentProbe(nvrhi::ITexture* irradiance, nvrhi::ITexture* prefilter);

        // Reversed-Z Depth Buffer Precision Accessors
        bool IsReversedZEnabled() const;
        void SetReversedZEnabled(bool enabled) ;

        bool IsClusteredCullingEnabled() const;
        void SetClusteredCullingEnabled(bool enabled) ;
        nvrhi::IBuffer* GetClusterGridBuffer() const;
        nvrhi::IBuffer* GetClusterIndexListBuffer() const;
        nvrhi::IBuffer* GetClusteredPointLightsBuffer() const;
        nvrhi::IBuffer* GetClusteredSpotLightsBuffer() const;
        nvrhi::IComputePipeline* GetClusterCullingPipeline() const;

        // Post-Processing Settings & Accessors
        bool IsPostProcessingEnabled() const;
        void SetPostProcessingEnabled(bool enabled) ;

        bool IsBloomEnabled() const;
        void SetBloomEnabled(bool enabled) ;
        float GetBloomThreshold() const;
        void SetBloomThreshold(float threshold) ;
        float GetBloomIntensity() const;
        void SetBloomIntensity(float intensity) ;
        float GetBloomFilterRadius() const;
        void SetBloomFilterRadius(float radius) ;

        float GetExposure() const;
        void SetExposure(float exposure) ;
        float GetGamma() const;
        void SetGamma(float gamma) ;
        ToneMapperType GetToneMapper() const;
        void SetToneMapper(ToneMapperType type) ;

        float GetVignetteIntensity() const;
        float GetVignetteSmoothness() const;
        void SetVignette(float intensity, float smoothness = 0.5f);

        bool IsFXAAEnabled() const;
        void SetFXAAEnabled(bool enabled) ;
        bool IsUseComputeBloom() const;
        void SetUseComputeBloom(bool useCompute) ;

        nvrhi::ITexture* GetHDRSceneColorTexture() const;
        nvrhi::ITexture* GetHDRSceneDepthTexture() const;
        nvrhi::IFramebuffer* GetHDRSceneFramebuffer() const;
        nvrhi::ITexture* GetBloomDownTexture(uint32_t mip) const;
        nvrhi::ITexture* GetBloomUpTexture(uint32_t mip) const;
        nvrhi::ITexture* GetBloomTexture() const;
        nvrhi::IGraphicsPipeline* GetCompositePipeline() const;
        nvrhi::IGraphicsPipeline* GetBloomDownsamplePipeline() const;
        nvrhi::IGraphicsPipeline* GetBloomUpsamplePipeline() const;
        nvrhi::IComputePipeline* GetBloomDownsampleComputePipeline() const;
        nvrhi::IComputePipeline* GetBloomUpsampleComputePipeline() const;

        // TAA (Temporal Anti-Aliasing) Settings & Accessors
        bool IsTAAEnabled() const;
        void SetTAAEnabled(bool enabled);
        float GetTAAFeedbackFactor() const;
        void SetTAAFeedbackFactor(float feedback) ;
        float GetTAAVarianceGamma() const;
        void SetTAAVarianceGamma(float gamma) ;
        float GetTAASharpenStrength() const;
        void SetTAASharpenStrength(float strength) ;
        void ResetTAAHistory() { GetActiveTemporalContext().TAAResetHistory = true; }
        void ResetTemporalHistory() { GetActiveTemporalContext().ResetTemporalHistory(); }
        glm::vec2 GetCurrentCameraJitter() const { return GetActiveTemporalContext().CurrentCameraJitter; }
        glm::vec2 GetPrevCameraJitter() const { return GetActiveTemporalContext().PrevCameraJitter; }
        nvrhi::ITexture* GetGBufferVelocity() const;
        nvrhi::ITexture* GetTAAHistoryTexture(uint32_t idx = 0) const {
            return idx < ViewportTemporalContext::TAA_HISTORY_COUNT ? GetActiveTemporalContext().TAAHistoryTextures[idx].Get() : nullptr;
        }
        nvrhi::IGraphicsPipeline* GetTAAPipeline() const;

        // Depth of Field (DoF) Settings & Accessors
        bool IsDepthOfFieldEnabled() const;
        void SetDepthOfFieldEnabled(bool enabled) ;
        float GetDoFFocusDistance() const;
        void SetDoFFocusDistance(float dist) ;
        float GetDoFFocusRange() const;
        void SetDoFFocusRange(float range) ;
        float GetDoFBokehRadius() const;
        void SetDoFBokehRadius(float radius) ;
        float GetDoFAperture() const;
        void SetDoFAperture(float aperture) ;
        float GetDoFFocalLength() const;
        void SetDoFFocalLength(float focalLength) ;
        nvrhi::ITexture* GetDoFTexture() const;
        nvrhi::IGraphicsPipeline* GetDoFPipeline() const;

        // Motion Blur Settings & Accessors
        bool IsMotionBlurEnabled() const;
        void SetMotionBlurEnabled(bool enabled) ;
        float GetMotionBlurIntensity() const;
        void SetMotionBlurIntensity(float intensity) ;
        int GetMotionBlurSampleCount() const;
        void SetMotionBlurSampleCount(int samples) ;
        float GetMotionBlurMaxVelocity() const;
        void SetMotionBlurMaxVelocity(float maxVel) ;
        nvrhi::ITexture* GetMotionBlurTexture() const;
        nvrhi::IGraphicsPipeline* GetMotionBlurPipeline() const;

        // Deferred Decals Settings & Accessors
        bool IsDeferredDecalsEnabled() const;
        void SetDeferredDecalsEnabled(bool enabled) ;
        uint32_t GetActiveDecalCount() const;
        nvrhi::IFramebuffer* GetDecalFramebuffer() const;
        nvrhi::IGraphicsPipeline* GetDecalPipeline(DecalBlendMode mode) const;
        nvrhi::IGraphicsPipeline* GetDecalPipeline() const;

        // SSR (Screen-Space Reflections) Settings & Accessors
        bool IsSSREnabled() const;
        void SetSSREnabled(bool enabled) ;
        float GetSSRMaxDistance() const;
        void SetSSRMaxDistance(float dist) ;
        float GetSSRThickness() const;
        void SetSSRThickness(float thickness) ;
        float GetSSRMaxRoughness() const;
        void SetSSRMaxRoughness(float maxRoughness) ;
        float GetSSRIntensity() const;
        void SetSSRIntensity(float intensity) ;
        uint32_t GetSSRMaxSteps() const;
        void SetSSRMaxSteps(uint32_t steps) ;
        uint32_t GetSSRBinarySteps() const;
        void SetSSRBinarySteps(uint32_t steps) ;

        nvrhi::ITexture* GetDeferredLitTexture() const;
        nvrhi::ITexture* GetSSRTexture() const;
        nvrhi::ITexture* GetSSRBlurredTexture() const;
        nvrhi::IGraphicsPipeline* GetSSRPipeline() const;
        nvrhi::IGraphicsPipeline* GetSSRBlurPipeline() const;

        // SSGI (Screen-Space Global Illumination) Settings & Accessors
        bool IsSSGIEnabled() const;
        void SetSSGIEnabled(bool enabled) ;
        float GetSSGIRadius() const;
        void SetSSGIRadius(float radius) ;
        float GetSSGIBias() const;
        void SetSSGIBias(float bias) ;
        float GetSSGIIntensity() const;
        void SetSSGIIntensity(float intensity) ;
        uint32_t GetSSGISteps() const;
        void SetSSGISteps(uint32_t steps) ;
        uint32_t GetSSGIRays() const;
        void SetSSGIRays(uint32_t rays) ;

        nvrhi::ITexture* GetSSGITexture() const;
        nvrhi::ITexture* GetSSGIBlurredTexture() const;
        nvrhi::IGraphicsPipeline* GetSSGIPipeline() const;
        nvrhi::IGraphicsPipeline* GetSSGIBlurPipeline() const;
        nvrhi::IGraphicsPipeline* GetSSRCombinePipeline() const;

        // Procedural Sky & Atmospheric Scattering
        bool IsProceduralSkyEnabled() const;
        void SetProceduralSkyEnabled(bool enabled) ;
        nvrhi::IGraphicsPipeline* GetProceduralSkyPipeline() const;

        // Volumetric Fog & God Rays (Light Shafts)
        bool IsVolumetricFogEnabled() const;
        void SetVolumetricFogEnabled(bool enabled) ;
        float GetVolumetricFogDensity() const;
        void SetVolumetricFogDensity(float density) ;
        float GetVolumetricFogHeightFalloff() const;
        void SetVolumetricFogHeightFalloff(float falloff) ;
        float GetVolumetricFogGroundHeight() const;
        void SetVolumetricFogGroundHeight(float height) ;
        float GetVolumetricFogScattering() const;
        void SetVolumetricFogScattering(float scattering) ;
        float GetVolumetricFogAnisotropy() const;
        void SetVolumetricFogAnisotropy(float g) ;
        float GetVolumetricFogMaxDistance() const;
        void SetVolumetricFogMaxDistance(float dist) ;
        uint32_t GetVolumetricFogSteps() const;
        void SetVolumetricFogSteps(uint32_t steps) ;

        nvrhi::ITexture* GetVolumetricFogTexture() const;
        nvrhi::ITexture* GetVolumetricFogBlurredTexture() const;
        nvrhi::IGraphicsPipeline* GetVolumetricFogPipeline() const;
        nvrhi::IGraphicsPipeline* GetVolumetricFogBlurPipeline() const;
        nvrhi::IGraphicsPipeline* GetVolumetricFogCombinePipeline() const;

        // Volumetric 3D Clouds & Dynamic Day/Night Cycle
        bool IsVolumetricCloudsEnabled() const;
        void SetVolumetricCloudsEnabled(bool enabled);
        float GetCloudCoverage() const;
        void SetCloudCoverage(float coverage) ;
        float GetCloudDensity() const;
        void SetCloudDensity(float density) ;
        float GetCloudHeightMin() const;
        void SetCloudHeightMin(float hMin) ;
        float GetCloudHeightMax() const;
        void SetCloudHeightMax(float hMax) ;
        glm::vec3 GetCloudWind() const;
        void SetCloudWind(const glm::vec3& wind) ;
        float GetCloudWindSpeed() const;
        void SetCloudWindSpeed(float speed) ;
        uint32_t GetCloudRaySteps() const;
        void SetCloudRaySteps(uint32_t steps) ;
        float GetCloudSilverLining() const;
        void SetCloudSilverLining(float val) ;
        float GetCloudMultiScattering() const;
        void SetCloudMultiScattering(float val) ;
        glm::vec3 GetCloudBaseColor() const;
        void SetCloudBaseColor(const glm::vec3& color) ;

        nvrhi::ITexture* GetVolumetricCloudsTexture() const;
        nvrhi::IFramebuffer* GetVolumetricCloudsFramebuffer() const;
        nvrhi::IGraphicsPipeline* GetVolumetricCloudsPipeline() const;
        nvrhi::IGraphicsPipeline* GetVolumetricCloudsCombinePipeline() const;

        // Dynamic Day/Night Cycle
        bool IsDayNightCycleEnabled() const;
        void SetDayNightCycleEnabled(bool enabled) ;
        float GetTimeOfDay() const;
        void SetTimeOfDay(float time) ;
        float GetDayDuration() const;
        void SetDayDuration(float duration) ;
        float GetDayNightStarsVisibility() const;

        bool InitVolumetricCloudsPipelines();
        bool CreateVolumetricCloudsResources(uint32_t width, uint32_t height);
        void DestroyVolumetricCloudsResources();

        // GPU-Driven Rendering & Frustum / Hi-Z Occlusion Culling
        bool IsGPUDrivenRenderingEnabled() const;
        void SetGPUDrivenRenderingEnabled(bool enabled) ;
        bool IsFrustumCullingEnabled() const;
        void SetFrustumCullingEnabled(bool enabled) ;
        bool IsHiZOcclusionCullingEnabled() const;
        void SetHiZOcclusionCullingEnabled(bool enabled) ;

        nvrhi::IBuffer* GetInstanceBuffer() const;
        nvrhi::IBuffer* GetIndirectDrawArgsBuffer() const;
        nvrhi::IBuffer* GetIndirectDrawCountBuffer() const;
        nvrhi::IComputePipeline* GetInstanceCullingPipeline() const;
        nvrhi::IComputePipeline* GetHiZPipeline() const;
        nvrhi::ITexture* GetHiZTexture(uint32_t mipLevel = 0) const {
            if (mipLevel < HIZ_MIP_COUNT) return GetActiveTemporalContext().HiZMipTextures[mipLevel].Get();
            return nullptr;
        }

        // GPU Particle & VFX System Settings & Accessors
        bool IsGPUParticlesEnabled() const;
        void SetGPUParticlesEnabled(bool enabled) ;
        bool IsParticleDepthCollisionEnabled() const;
        void SetParticleDepthCollisionEnabled(bool enabled) ;
        uint32_t GetMaxGPUParticles() const;
        void SetMaxGPUParticles(uint32_t count) ;
        float GetParticleSoftDistance() const;
        void SetParticleSoftDistance(float dist) ;

        nvrhi::IBuffer* GetGPUParticleBuffer() const;
        nvrhi::IComputePipeline* GetGPUParticleSimulatePipeline() const;
        nvrhi::IGraphicsPipeline* GetGPUParticleRenderPipeline() const;

        void DispatchParticleSimulation(
            nvrhi::ICommandList* cl,
            nvrhi::ITexture* depthTexture,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& camPos,
            uint32_t screenWidth,
            uint32_t screenHeight,
            float deltaTime,
            const ParticleEmitterComponent& emitter,
            const glm::vec3& emitterPos,
            uint64_t emitterKey = 0
        );

        void RenderParticles(
            nvrhi::ICommandList* cl,
            nvrhi::IFramebuffer* targetFb,
            nvrhi::ITexture* depthTexture,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& camPos,
            uint32_t screenWidth,
            uint32_t screenHeight
        );

        // GPU Meshlet & Cluster LOD System Settings & Accessors
        bool IsMeshletRenderingEnabled() const;
        void SetMeshletRenderingEnabled(bool enabled) ;
        bool IsMeshletConeCullingEnabled() const;
        void SetMeshletConeCullingEnabled(bool enabled) ;
        bool IsMeshletDistanceLODEnabled() const;
        void SetMeshletDistanceLODEnabled(bool enabled) ;
        bool IsMeshletHiZCullingEnabled() const;
        void SetMeshletHiZCullingEnabled(bool enabled) ;
        float GetMeshletLODDistanceBias() const;
        void SetMeshletLODDistanceBias(float bias) ;
        float GetMeshletMaxDrawDistance() const;
        void SetMeshletMaxDrawDistance(float dist) ;

        uint32_t GetVisibleMeshletCount() const;
        uint32_t GetConeCulledMeshletCount() const;
        uint32_t GetFrustumCulledMeshletCount() const;
        uint32_t GetDistanceLODCulledMeshletCount() const;
        uint32_t GetHiZCulledMeshletCount() const;

        nvrhi::IBuffer* GetMeshletBuffer() const;
        nvrhi::IBuffer* GetMeshletDrawArgsBuffer() const;
        nvrhi::IBuffer* GetMeshletCompactedBuffer() const;
        nvrhi::IBuffer* GetMeshletStatsBuffer() const;
        nvrhi::IComputePipeline* GetMeshletCullPipeline() const;

        bool InitMeshletPipelines();
        bool CreateMeshletResources(uint32_t maxMeshlets = 65536);
        void DestroyMeshletResources();

        void DispatchMeshletCulling(
            nvrhi::ICommandList* cl,
            const std::vector<MeshletGPU>& meshlets,
            const glm::mat4& model,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& camPos,
            uint32_t screenWidth,
            uint32_t screenHeight,
            nvrhi::ITexture* hiZTexture = nullptr
        );

        // Hardware Mesh Shading (Task / Amplification & Mesh Shaders) & Bindless Descriptors
        bool IsMeshShaderSupported() const;
        bool IsMeshShaderRenderingEnabled() const;
        void SetMeshShaderRenderingEnabled(bool enabled) ;
        bool IsBindlessRenderingEnabled() const;
        void SetBindlessRenderingEnabled(bool enabled) ;

        // Virtual Shadow Maps (VSM) / Clipmaps
        bool IsVSMEnabled() const;
        void SetVSMEnabled(bool enabled) ;
        VirtualShadowMap* GetVirtualShadowMap() const;
        bool InitVirtualShadowMap();

        // GPU Two-Pass Occlusion Culling (Nanite-Style)
        bool IsTwoPassOcclusionCullingEnabled() const;
        void SetTwoPassOcclusionCullingEnabled(bool enabled) ;
        GPUOcclusionCulling* GetGPUOcclusionCulling() const;
        bool InitGPUOcclusionCulling();

        // Dynamic Diffuse Global Illumination (DDGI / Lumen-Lite Probes)
        bool IsDDGIEnabled() const;
        void SetDDGIEnabled(bool enabled) ;
        DDGIVolume* GetDDGIVolume() const;
        bool InitDDGIVolume();
        bool InitDDGIVolume(const DDGIVolumeDesc& desc);

        // Temporal Super Resolution (TSR) & Motion Vectors Pass
        bool IsTSREnabled() const;
        void SetTSREnabled(bool enabled) ;
        TemporalSuperResolution* GetTSR() const;
        bool InitTSR();
        bool InitTSR(const TSRDesc& desc);

        bool InitMeshShaderPipeline();
        void RenderSceneMeshShaderPass(
            nvrhi::ICommandList* cl,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& camPos,
            uint32_t screenWidth,
            uint32_t screenHeight,
            nvrhi::IFramebuffer* gbufferFramebuffer
        );

        // Hardware Ray Tracing (DXR 1.1 / Vulkan RT via NVRHI)
        bool IsRayTracingSupported() const;
        bool IsRayTracingEnabled() const;
        void SetRayTracingEnabled(bool enabled) ;

        bool IsRayTracedShadowsEnabled() const;
        void SetRayTracedShadowsEnabled(bool enabled) ;
        float GetRayTracedShadowPenumbraAngle() const;
        void SetRayTracedShadowPenumbraAngle(float angle) ;
        uint32_t GetRayTracedShadowSamples() const;
        void SetRayTracedShadowSamples(uint32_t samples) ;

        bool IsRayTracedReflectionsEnabled() const;
        void SetRayTracedReflectionsEnabled(bool enabled) ;
        float GetRayTracedReflectionMaxDistance() const;
        void SetRayTracedReflectionMaxDistance(float dist) ;
        float GetRayTracedReflectionRoughnessCutoff() const;
        void SetRayTracedReflectionRoughnessCutoff(float cutoff) ;
        uint32_t GetRayTracedReflectionSamples() const;
        void SetRayTracedReflectionSamples(uint32_t samples) ;

        nvrhi::ITexture* GetRayTracedShadowMaskTexture() const;
        nvrhi::ITexture* GetRayTracedReflectionsTexture() const;
        nvrhi::rt::IAccelStruct* GetTLAS() const;
        nvrhi::IComputePipeline* GetRayTracedShadowsPipeline() const;
        nvrhi::IComputePipeline* GetRayTracedReflectionsPipeline() const;

        struct RTGlobalVertex {
            glm::vec3 Normal = glm::vec3(0.0f, 1.0f, 0.0f);
            glm::vec2 UV = glm::vec2(0.0f);
        };

        struct RTInstanceMaterialData {
            glm::vec4 AlbedoRoughness = glm::vec4(0.8f, 0.8f, 0.8f, 0.5f);  // rgb: Albedo, a: Roughness
            glm::vec4 EmissiveMetallic = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f); // rgb: HDR Emissive, a: Metallic
            glm::vec4 TexInfo = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);          // x: AlbedoTexID, y: EmissiveTexID, z: UseAlbedoMap, w: UseEmissionMap
            glm::uvec4 GeomInfo = glm::uvec4(0u, 0u, 0u, 0u);               // x: VertexOffset, y: IndexOffset, z: ValidFlag, w: 0
        };

        nvrhi::rt::IAccelStruct* GetOrCreateBLAS(const Ref<Mesh>& mesh, nvrhi::ICommandList* cl);
        bool GetBLASGeomOffsets(const Ref<Mesh>& mesh, uint32_t& outVertexOffset, uint32_t& outIndexOffset) const;
        bool BuildSceneTLAS(nvrhi::ICommandList* cl, const std::vector<nvrhi::rt::InstanceDesc>& instances);
        void UploadRTInstanceMaterials(nvrhi::ICommandList* cl, const std::vector<RTInstanceMaterialData>& materials);
        void UploadRTGlobalGeometryIfDirty(nvrhi::ICommandList* cl);
        void ForceTLASRebuild() ;
        void SetTLASRebuildInterval(uint32_t interval) ;
        uint32_t GetTLASRebuildInterval() const;
        bool WasTLASRefitted() const;
        void DispatchRayTracedShadows(
            nvrhi::ICommandList* cl,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& lightDir,
            float penumbraAngle,
            uint32_t samples,
            uint32_t width,
            uint32_t height
        );
        void DispatchRayTracedReflections(
            nvrhi::ICommandList* cl,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& camPos,
            float maxDistance,
            float roughnessCutoff,
            uint32_t samples,
            uint32_t width,
            uint32_t height
        );

        // Subsurface Scattering (SSS)
        bool IsSSSEnabled() const;
        void SetSSSEnabled(bool enabled) ;
        float GetSSSRadius() const;
        void SetSSSRadius(float radius) ;
        float GetSSSDepthThreshold() const;
        void SetSSSDepthThreshold(float threshold) ;
        uint32_t GetSSSSamples() const;
        void SetSSSSamples(uint32_t samples) ;

        nvrhi::ITexture* GetSSSTextureX() const;
        nvrhi::ITexture* GetSSSTextureY() const;
        nvrhi::IFramebuffer* GetSSSFramebufferX() const;
        nvrhi::IFramebuffer* GetSSSFramebufferY() const;
        nvrhi::IGraphicsPipeline* GetSSSPipeline() const;

        // Selection Highlight & 3D Transform Gizmo Overlays
        void SetSelectedEntities(const std::vector<entt::entity>& entities) ;
        void ClearSelectedEntities() ;
        const std::vector<entt::entity>& GetSelectedEntities() const;
        void SetSelectionOutlineColor(const glm::vec4& color) ;
        const glm::vec4& GetSelectionOutlineColor() const;
        void SetSelectionOutlineWidth(float width) ;
        float GetSelectionOutlineWidth() const;

        struct GizmoParams {
            bool Enabled = false;
            glm::vec3 Translation = glm::vec3(0.0f);
            glm::vec3 Rotation = glm::vec3(0.0f);
            uint32_t Mode = 0; // 0: Translate, 1: Rotate, 2: Scale
            uint32_t HoveredType = 0; // GizmoType
            bool IsWorldSpace = true;
        };
        void SetGizmoParams(const GizmoParams& params) ;
        const GizmoParams& GetGizmoParams() const;

        struct EditorLightParams {
            bool Enabled = true;
            glm::vec3 Direction = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
            glm::vec3 Color = glm::vec3(1.0f, 1.0f, 1.0f);
            float Intensity = 1.2f;
        };
        void SetEditorLight(const EditorLightParams& light) ;
        const EditorLightParams& GetEditorLight() const;

        bool InitOverlayPipelines();
        bool CreateOverlayResources(uint32_t width, uint32_t height);
        void DestroyOverlayResources();
        bool EnsureOverlayColorDepthFramebuffer(nvrhi::IDevice* dev, NVRHIViewport* viewport, nvrhi::ITexture* depthTex);
        void RenderEditorGridPass(
            nvrhi::ICommandList* cl,
            const glm::mat4& view,
            const glm::mat4& proj,
            NVRHIViewport* viewport
        );
        void RenderSelectionOutlinePass(
            nvrhi::ICommandList* cl,
            std::shared_ptr<Scene> scene,
            const glm::mat4& view,
            const glm::mat4& proj,
            NVRHIViewport* viewport
        );
        void RenderGizmoPass(
            nvrhi::ICommandList* cl,
            const glm::mat4& view,
            const glm::mat4& proj,
            NVRHIViewport* viewport
        );
        Ref<Mesh> GetOrCreateCameraVisualizerMesh();
        void RenderCameraVisualizerPass(
            nvrhi::ICommandList* cl,
            std::shared_ptr<Scene> scene,
            const glm::mat4& view,
            const glm::mat4& proj,
            NVRHIViewport* viewport
        );
        std::string LoadOverlaySource();

        void SetEnableEditorOverlays(bool enable) ;
        bool GetEnableEditorOverlays() const;

        void SetShowGrid(bool show) ;
        bool IsShowGrid() const;
        void SetGridCellSize(float cellSize) ;
        float GetGridCellSize() const;

        bool InitSSSPipelines();
        bool CreateSSSResources(uint32_t width, uint32_t height);
        void DestroySSSResources();
        void DispatchSubsurfaceScattering(
            nvrhi::ICommandList* cl,
            nvrhi::ITexture* inputLitTex,
            nvrhi::IFramebuffer* targetFb,
            const glm::mat4& proj,
            float radius,
            float depthThreshold,
            uint32_t width,
            uint32_t height
        );
        std::string LoadSSSSource();

    public:
        // =====================================================================
        // GPU Constant Buffer Structures & Data Layouts
        // =====================================================================
        struct alignas(16) SubsurfaceScatteringConstantBufferData {
            glm::mat4 InvProj;
            glm::vec4 ScreenParams; // x: width, y: height, z: 1/w, w: 1/h
            glm::vec4 SSSParams;    // x: SSSRadius, y: DepthThreshold, z: SampleCount, w: FollowSurface
            glm::vec4 Direction;    // xy: Direction (1,0) or (0,1), zw: unused
        };
        static constexpr uint32_t MAX_CLUSTERED_POINT_LIGHTS = 2048;
        static constexpr uint32_t MAX_CLUSTERED_SPOT_LIGHTS = 512;
        static constexpr uint32_t CLUSTER_GRID_X = 16;
        static constexpr uint32_t CLUSTER_GRID_Y = 9;
        static constexpr uint32_t CLUSTER_GRID_Z = 24;
        static constexpr uint32_t TOTAL_CLUSTERS = CLUSTER_GRID_X * CLUSTER_GRID_Y * CLUSTER_GRID_Z;
        static constexpr uint32_t MAX_GLOBAL_LIGHT_INDICES = 131072;
        static constexpr uint32_t BLOOM_MIP_COUNT = 5;

        static constexpr uint32_t MAX_GPU_INSTANCES = 65536;
        static constexpr uint32_t HIZ_MIP_COUNT = ViewportTemporalContext::HIZ_MIP_COUNT;
        static constexpr uint32_t HIZ_BASE_WIDTH = 512;
        static constexpr uint32_t HIZ_BASE_HEIGHT = 256;

        struct alignas(16) GPUDrivenInstanceData {
            glm::mat4 Model;
            glm::mat4 InvModel;
            glm::mat4 PrevModel;            // Motion Vectors calculation in G-Buffer without ObjectCB
            glm::vec4 BoundingCenterRadius; // xyz = center, w = radius
            glm::vec4 BoundingBoxMin;       // xyz = min, w = padding
            glm::vec4 BoundingBoxMax;       // xyz = max, w = padding
            uint32_t IndexCount = 0;
            uint32_t StartIndexLocation = 0;
            int32_t  BaseVertexLocation = 0;
            uint32_t MaterialID = 0;        // Index in m_GPUMaterialBuffer
            uint32_t BatchID = 0;           // Index in m_IndirectDrawArgsBuffer
            uint32_t BatchStartOffset = 0;  // Offset in m_CompactedDrawArgsBuffer
            uint32_t Flags = 1;
            uint32_t Pad0 = 0;
        };

        struct alignas(16) GPUMaterialData {
            glm::vec4 BaseColor = glm::vec4(1.0f);
            float Metallic = 0.0f;
            float Roughness = 0.5f;
            float Specular = 0.5f;
            float UseAlbedoMap = 0.0f;
            float UseNormalMap = 0.0f;
            float UseRoughnessMap = 0.0f;
            float UseMetallicMap = 0.0f;
            float UseEmissionMap = 0.0f;
            glm::vec3 EmissionColor = glm::vec3(0.0f);
            float ShadingModel = 0.0f;
            glm::vec4 SubsurfaceColor = glm::vec4(1.0f);
            glm::vec4 SubsurfaceParams = glm::vec4(0.0f);
            glm::vec4 EffectParams = glm::vec4(0.0f);    // x: UVScrollU, y: UVScrollV, z: FresnelPower, w: FresnelIntensity
            glm::vec4 AnimationParams = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f); // x: PulseSpeed, y: WaveStrength, z: RadialSpinSpeed, w: Opacity
            glm::vec4 DistortionParams = glm::vec4(0.0f, 2.0f, 6.0f, 0.0f); // x: DistortionStrength, y: DistortionSpeed, z: DistortionScale, w: SwirlStrength
            glm::vec4 HitFlashParams = glm::vec4(1.0f, 1.0f, 1.0f, 0.0f); // rgb: HitFlashColor, w: HitFlashAmount
            glm::vec4 AlphaParams = glm::vec4(0.0f, 0.5f, 0.0f, 0.0f); // x: MaskedEnabled, y: AlphaCutoff, z: TwoSided, w: Reserved
            uint32_t AlbedoTexID = 0;
            uint32_t NormalTexID = 1;
            uint32_t RoughnessTexID = 0;
            uint32_t MetallicTexID = 0;
            uint32_t EmissionTexID = 3;
            uint32_t PadTex0 = 0;
            uint32_t PadTex1 = 0;
            uint32_t PadTex2 = 0;
        };
        static_assert(sizeof(GPUMaterialData) % 16 == 0, "GPUMaterialData must remain 16-byte aligned");

        struct alignas(16) CullingConstantBufferData {
            glm::vec4 FrustumPlanes[6]; // ax + by + cz + d = 0, normalized
            glm::mat4 ViewProj;
            glm::mat4 PrevViewProj;
            glm::vec4 ViewportSize;     // xy = width, height; zw = 1/width, 1/height
            uint32_t TotalInstances = 0;
            uint32_t HiZEnabled = 0;
            uint32_t HiZMipLevels = 0;
            uint32_t FrustumCullingEnabled = 1;
        };

        struct alignas(16) MeshletCullConstantBufferData {
            glm::vec4 FrustumPlanes[6];
            glm::mat4 ViewProj;
            glm::mat4 PrevViewProj;
            glm::mat4 ModelMatrix;
            glm::vec4 CameraPosition;
            glm::vec4 ViewportSize;
            uint32_t TotalMeshlets = 0;
            uint32_t FrustumCullingEnabled = 1;
            uint32_t ConeCullingEnabled = 1;
            uint32_t HiZCullingEnabled = 1;
            uint32_t DistanceLODEnabled = 1;
            uint32_t HiZMipLevels = 0;
            float MaxDrawDistance = 1000.0f;
            float IsReversedZ = 0.0f;
        };

        struct alignas(16) HiZConstantBufferData {
            glm::vec4 SourceSize; // xy = width, height; zw = 1/width, 1/height
            glm::vec4 DestSize;   // xy = width, height; zw = 1/width, 1/height
            uint32_t IsFirstMip = 0;
            uint32_t MipLevel = 0;
            uint32_t IsReversedZ = 0;
            uint32_t Pad1 = 0;
        };

        struct alignas(16) BloomDownsampleConstantBufferData {
            glm::vec4 TexelSizeAndThreshold; // x: 1/w, y: 1/h, z: threshold, w: mipLevel
        };

        struct alignas(16) BloomUpsampleConstantBufferData {
            glm::vec4 TexelSizeAndRadius;    // x: 1/w, y: 1/h, z: filterRadius, w: unused
        };

        struct alignas(16) CompositeConstantBufferData {
            glm::vec4 ScreenParams;          // x: width, y: height, z: 1/w, w: 1/h
            glm::vec4 PostProcessParams0;    // x: bloomIntensity, y: exposure, z: gamma, w: tonemapper
            glm::vec4 PostProcessParams1;    // x: vignetteIntensity, y: vignetteSmoothness, z: fxaaEnabled, w: ditherEnabled
        };

        struct alignas(16) TAAConstantBufferData {
            glm::mat4 CurrentInvViewProj;    // 64 bytes
            glm::mat4 PrevViewProj;          // 64 bytes
            glm::vec4 ScreenParams;          // 16 bytes: x: width, y: height, z: 1/w, w: 1/h
            glm::vec4 CameraJitter;          // 16 bytes: xy: curr, zw: prev
            float FeedbackFactor;            // 4 bytes
            float VarianceGamma;             // 4 bytes
            float SharpenStrength;           // 4 bytes
            float ResetHistory;              // 4 bytes
        };

        struct alignas(16) DepthOfFieldConstantBufferData {
            glm::mat4 InvViewProj;        // 64 bytes
            glm::vec4 CameraPos;          // 16 bytes: xyz: position, w: unused
            glm::vec4 ScreenParams;       // 16 bytes: x: width, y: height, z: 1/w, w: 1/h
            glm::vec4 DoFParams;          // 16 bytes: x: FocusDistance, y: FocusRange, z: BokehRadius, w: MaxCoC
            glm::vec4 CameraParams;       // 16 bytes: x: Near, y: Far, z: FStop, w: FocalLength
        };

        struct alignas(16) MotionBlurConstantBufferData {
            glm::mat4 CurrentInvViewProj; // 64 bytes
            glm::mat4 PrevViewProj;       // 64 bytes
            glm::vec4 ScreenParams;       // 16 bytes: x: width, y: height, z: 1/w, w: 1/h
            glm::vec4 MotionBlurParams;   // 16 bytes: x: VelocityScale, y: MaxBlurRadius, z: MinVelocity, w: SampleCount
            glm::vec4 CameraJitter;       // 16 bytes: xy: curr, zw: prev
            glm::vec4 CameraParams;       // 16 bytes: x: Near, y: Far, zw: unused
        };

        struct alignas(16) DecalConstantBufferData {
            glm::mat4 DecalWorld;          // 64 bytes
            glm::mat4 DecalInvWorld;       // 64 bytes
            glm::mat4 ViewProj;            // 64 bytes
            glm::mat4 InvViewProj;         // 64 bytes
            glm::vec4 DecalColor;          // 16 bytes: rgba
            glm::vec4 DecalParams0;        // 16 bytes: x: Opacity, y: BlendMode, z: AngleCutoff, w: InvAngleFadeRange
            glm::vec4 DecalParams1;        // 16 bytes: x: NormalStrength, y: Roughness, z: Metallic, w: EmissiveIntensity
            glm::vec4 DecalEmissiveColor;  // 16 bytes: rgb: EmissiveColor, w: Unused
            glm::vec4 ScreenParams;        // 16 bytes: x: Width, y: Height, z: 1/Width, w: 1/Height
            glm::vec4 CameraPos;           // 16 bytes: xyz: CamPos, w: Unused
            glm::vec4 DecalForward;        // 16 bytes: xyz: Forward, w: Unused
            glm::vec4 DecalTangent;        // 16 bytes: xyz: Tangent, w: Unused
            glm::vec4 DecalBitangent;      // 16 bytes: xyz: Bitangent, w: Unused
        };

        struct alignas(16) SSRConstantBufferData {
            glm::mat4 ViewProj;              // 64 bytes
            glm::mat4 InvViewProj;           // 64 bytes
            glm::mat4 View;                  // 64 bytes
            glm::mat4 InvProj;               // 64 bytes
            glm::vec4 CameraPosAndMaxDist;   // 16 bytes: xyz: CameraPos, w: MaxDistance
            glm::vec4 ScreenSizeAndParams;   // 16 bytes: x: Width, y: Height, z: 1/Width, w: 1/Height
            glm::vec4 SSRParams;             // 16 bytes: x: MaxSteps, y: BinarySteps, z: Thickness, w: MaxRoughness
            glm::vec4 SSRIntensityAndJitter; // 16 bytes: x: Intensity, y: Jitter, zw: padding
        };

        struct alignas(16) SSGIConstantBufferData {
            glm::mat4 Proj;                  // 64 bytes
            glm::mat4 InvProj;               // 64 bytes
            glm::mat4 View;                  // 64 bytes
            glm::mat4 InvViewProj;           // 64 bytes
            glm::vec4 ScreenSizeAndRadius;   // 16 bytes: x: Width, y: Height, z: 1/Width, w: Radius
            glm::vec4 SSGIParams;            // 16 bytes: x: Steps, y: Rays, z: Bias, w: Intensity
        };

        struct alignas(16) SSRSSGICombineConstantBufferData {
            glm::vec4 CombineParams;         // 16 bytes: x: SSREnabled, y: SSGIEnabled, z: SSRIntensity, w: SSGIIntensity
            glm::vec4 RTReflectionParams;   // 16 bytes: x: RTReflectionsEnabled, y: RTReflectionIntensity, zw: pad
        };

        struct alignas(16) ProceduralSkyConstantBufferData {
            glm::mat4 InvViewProj;               // 64 bytes
            glm::vec4 CameraPos;                 // 16 bytes: xyz: camPos, w: SunIntensity
            glm::vec4 SunDir;                    // 16 bytes: xyz: normalized sunDir, w: SunDiskSize
            glm::vec4 SunColor;                  // 16 bytes: rgb: SunColor, w: Time
            glm::vec4 RayleighParams;            // 16 bytes: xyz: RayleighScattering, w: RayleighScaleHeight
            glm::vec4 MieParams;                 // 16 bytes: xyz: MieScattering, w: MieScaleHeight
            glm::vec4 AtmosphereParams;          // 16 bytes: x: PlanetRadius, y: AtmosphereRadius, z: MieDirectionalG, w: padding
            glm::vec4 SkyAndHorizonTint;         // 16 bytes: rgb: SkyTint, w: CloudsDensity
            glm::vec4 HorizonTintAndClouds;      // 16 bytes: rgb: HorizonTint, w: CloudsHeight
        };

        struct alignas(16) VolumetricFogConstantBufferData {
            glm::mat4 InvViewProj;               // 64 bytes
            glm::mat4 LightSpaceMatrix;          // 64 bytes
            glm::vec4 CameraPos;                 // 16 bytes: xyz: camPos, w: MaxDistance
            glm::vec4 SunDir;                    // 16 bytes: xyz: light forward dir, w: SunIntensity
            glm::vec4 SunColor;                  // 16 bytes: rgb: SunColor, w: AnisotropyG
            glm::vec4 FogParams;                 // 16 bytes: x: Density, y: HeightFalloff, z: GroundHeight, w: ScatteringCoeff
            glm::vec4 ScreenAndStepParams;       // 16 bytes: x: width, y: height, z: RaySteps, w: JitterAmount
            glm::mat4 CascadeLightSpaceMatrices[4]; // 256 bytes
            glm::vec4 CascadeSplits;             // 16 bytes: x: c0, y: c1, z: c2, w: c3
            glm::mat4 PrevViewProj;              // 64 bytes: for temporal froxel reprojection
            glm::vec4 FroxelParams;              // 16 bytes: x: NearPlane, y: TemporalBlend, z: PointLightCount, w: SpotLightCount
            glm::vec4 FroxelGridSize;            // 16 bytes: xyz: 160, 90, 64, w: FrameIndex
        };

        struct alignas(16) VolumetricCloudsConstantBufferData {
            glm::mat4 InvViewProj;               // 64 bytes
            glm::vec4 CameraPos;                 // 16 bytes: xyz: camPos, w: TotalTime
            glm::vec4 SunDir;                    // 16 bytes: xyz: SunDir, w: SunIntensity
            glm::vec4 SunColor;                  // 16 bytes: rgb: SunColor, w: AnisotropyG
            glm::vec4 CloudParams;               // 16 bytes: x: Coverage, y: Density, z: HeightMin, w: HeightMax
            glm::vec4 WindParams;                // 16 bytes: xyz: WindDir, w: WindSpeed
            glm::vec4 ExtinctionAndScattering;   // 16 bytes: x: Absorption, y: Scattering, z: DetailStrength, w: DetailScale
            glm::vec4 StepAndScreenParams;       // 16 bytes: x: Width, y: Height, z: RaySteps, w: LightSteps
            glm::vec4 AmbientAndBaseColor;       // 16 bytes: rgb: BaseColor, w: SilverLiningIntensity
            glm::vec4 MultiScatteringParams;     // 16 bytes: x: MultiScattering, y: SilverLiningSpread, z: WeatherScale, w: StarsVisibility
        };

        struct alignas(16) GPUParticleData {
            glm::vec3 Position = glm::vec3(0.0f);
            float Lifetime = 0.0f;
            glm::vec3 Velocity = glm::vec3(0.0f);
            float Age = 0.0f;
            glm::vec4 Color = glm::vec4(1.0f);
            float Size = 0.1f;
            float Rotation = 0.0f;
            uint32_t Type = 0;
            float Pad = 0.0f;
        };

        struct alignas(16) ParticleSimulationConstantBufferData {
            glm::mat4 View;
            glm::mat4 Proj;
            glm::mat4 ViewProj;
            glm::mat4 InvViewProj;
            glm::vec4 CameraPos;          // xyz: CameraPos, w: DeltaTime
            glm::vec4 ScreenParams;       // x: Width, y: Height, z: 1/Width, w: 1/Height
            glm::vec4 EmitterPos;         // xyz: EmitterPos, w: TotalTime
            glm::vec4 EmitterParams0;     // x: ParticleType, y: SpawnRate, z: InitialSpeed, w: Spread
            glm::vec4 EmitterParams1;     // x: Gravity, y: BounceFactor, z: CollisionDamping, w: CollisionThickness
            glm::vec4 ParticleParams;     // x: BaseLifetime, y: BaseSize, z: DepthCollisionEnabled, w: MaxParticles
            glm::vec4 ColorStart;         // rgba
            glm::vec4 ColorEnd;           // rgba
        };

        struct alignas(16) ParticleRenderConstantBufferData {
            glm::mat4 View;
            glm::mat4 Proj;
            glm::mat4 ViewProj;
            glm::mat4 InvViewProj;
            glm::vec4 CameraPos;          // xyz: CameraPos, w: SoftParticlesDistance
            glm::vec4 ScreenParams;       // x: Width, y: Height, z: 1/Width, w: 1/Height
            glm::vec4 FlipbookParams;     // x: UseTexture (0/1), y: Cols, z: Rows, w: BlendFrames (0/1)
        };

        struct SceneConstantBufferData {
            glm::mat4 View;
            glm::mat4 Proj;
            glm::mat4 ViewProj;
            glm::mat4 InvViewProj;
            glm::mat4 LightSpaceMatrix;
            glm::mat4 SpotLightSpaceMatrix;
            glm::mat4 PrevViewProj;
            glm::vec4 CameraJitter; // xy: Current Jitter (UV), zw: Previous Jitter (UV)
            glm::vec4 CameraPos;
            glm::vec4 SunDirection;
            glm::vec4 SunColor;
            glm::vec4 AmbientColor;
            glm::vec4 ShadowParams; // x: DepthBias, y: NormalBias, z: ShadowIntensity, w: 1.0 / ShadowMapResolution
            glm::vec4 SpotLightPos; // xyz: Position, w: Range
            glm::vec4 SpotLightDir; // xyz: Direction, w: Intensity
            glm::vec4 SpotLightColor; // rgb: Color, w: Falloff
            glm::vec4 SpotLightParams; // x: cos(Inner), y: cos(Outer), z: CastShadows, w: NormalBias
            glm::vec4 PointLightPos; // xyz: Position, w: Radius/Range
            glm::vec4 PointLightColor; // rgb: Color, w: Intensity
            glm::vec4 PointLightParams; // x: Falloff, y: CastShadows, z: DepthBias, w: NormalBias
            glm::vec4 ScreenParams; // x: Width, y: Height, z: 1/Width, w: 1/Height
            glm::vec4 SSAOParams;   // x: Radius, y: Bias, z: Intensity, w: SampleCount
            float Time;
            float DeltaTime;
            float Padding[2]; // [0]: RawHDR, [1]: ShadowUseStructuredBuffer
            // Cascaded Shadow Maps (CSM) - 4 Cascades
            glm::mat4 CascadeLightSpaceMatrices[4];
            glm::vec4 CascadeSplits;          // x: c0, y: c1, z: c2, w: c3
            glm::vec4 CascadeParams;          // x: CascadeCount (4), y: BlendRange, z: DebugCascades (0 or 1), w: 1.0 / Resolution
            glm::mat4 SpotLightSpaceMatrices[MAX_SHADOW_SPOT_LIGHTS];
            glm::vec4 RayTracingParams; // x: RTShadowEnabled, y: RTReflectionsEnabled, z: MaxDist, w: Samples
        };

        struct GPUPointLight {
            glm::vec4 Position;   // xyz: Position, w: Radius
            glm::vec4 Color;      // rgb: Color, w: Intensity
            glm::vec4 Params;     // x: Falloff, y: CastShadows, z: DepthBias, w: NormalBias
        };

        struct GPUSpotLight {
            glm::vec4 Position;   // xyz: Position, w: Range
            glm::vec4 Direction;  // xyz: Direction, w: Intensity
            glm::vec4 Color;      // rgb: Color, w: Falloff
            glm::vec4 Params;     // x: cos(Inner), y: cos(Outer), z: CastShadows, w: NormalBias
        };

        struct LightArrayConstantBufferData {
            uint32_t PointLightCount = 0;
            uint32_t SpotLightCount = 0;
            float Padding[2] = { 0.0f, 0.0f };
            GPUPointLight PointLights[128];
            GPUSpotLight SpotLights[64];
        };

        struct ClusterConstantBufferData {
            glm::mat4 View;
            glm::mat4 InvProj;
            glm::vec4 ScreenDim;       // x: width, y: height, z: 1/w, w: 1/h
            glm::vec4 DepthParams;     // x: zNear, y: zFar, z: log(zFar/zNear), w: 1.0f / log(zFar/zNear)
            uint32_t PointLightCount = 0;
            uint32_t SpotLightCount = 0;
            uint32_t GridX = CLUSTER_GRID_X;
            uint32_t GridY = CLUSTER_GRID_Y;
            uint32_t GridZ = CLUSTER_GRID_Z;
            uint32_t MaxLightsPerCluster = 64;
            uint32_t UseClusteredCulling = 1;
            uint32_t Pad = 0;
        };

        struct ObjectConstantBufferData {
            glm::mat4 Model;
            glm::mat4 InvModel;
            glm::mat4 PrevModel;
            uint32_t  BatchStartOffset = 0;
            uint32_t  UseGPUInstancing = 0;
            uint32_t  PadObj0 = 0;
            uint32_t  PadObj1 = 0;
        };

        struct MaterialConstantBufferData {
            glm::vec4 BaseColor;
            float Metallic = 0.0f;
            float Roughness = 0.5f;
            float Specular = 0.5f;
            float UseAlbedoMap = 0.0f;
            float UseNormalMap = 0.0f;
            float UseRoughnessMap = 0.0f;
            float UseMetallicMap = 0.0f;
            float UseEmissionMap = 0.0f;
            glm::vec3 EmissionColor = glm::vec3(0.0f);
            float ShadingModel = 0.0f;                                      // 0: DefaultLit, 1: Unlit, 2: Subsurface, 3: ClearCoat, 4: TwoSidedFoliage
            glm::vec4 SubsurfaceColor = glm::vec4(1.0f, 0.8f, 0.6f, 1.0f);  // rgb: color, a: radius
            glm::vec4 SubsurfaceParams = glm::vec4(0.5f, 1.0f, 1.0f, 0.0f); // x: thickness, y: curvature, z: transmission, w: distortion
            glm::vec4 EffectParams = glm::vec4(0.0f);                       // x: UVScrollU, y: UVScrollV, z: FresnelPower, w: FresnelIntensity
            glm::vec4 AnimationParams = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);  // x: PulseSpeed, y: WaveStrength, z: RadialSpinSpeed, w: Opacity
            glm::vec4 DistortionParams = glm::vec4(0.0f, 2.0f, 6.0f, 0.0f); // x: DistortionStrength, y: DistortionSpeed, z: DistortionScale, w: SwirlStrength
            glm::vec4 HitFlashParams = glm::vec4(1.0f, 1.0f, 1.0f, 0.0f);   // rgb: HitFlashColor, w: HitFlashAmount
            glm::vec4 AlphaParams = glm::vec4(0.0f, 0.5f, 0.0f, 0.0f);      // x: MaskedEnabled, y: AlphaCutoff, z: TwoSided, w: Reserved
        };

        struct MeshGeometryGPU {
            nvrhi::BufferHandle vertexBuffer;
            nvrhi::BufferHandle indexBuffer;
            uint32_t indexCount = 0;
            uint32_t vertexCount = 0;
        };

        struct GBufferInstanceItem {
            GPUDrivenInstanceData inst;
            GPUMaterialData mat;
        };

        struct GBufferIndirectBatch {
            MeshGeometryGPU geom;
            uint32_t startIndexLocation = 0;
            uint32_t indexCount = 0;
            nvrhi::IGraphicsPipeline* pipeline = nullptr;
            nvrhi::BindingSetHandle bindingSet;
            MaterialAsset* customGraphMat = nullptr;
            uint32_t batchIndex = 0;
            uint32_t batchStartOffset = 0;
            uint32_t maxInstances = 0;
            std::vector<GBufferInstanceItem> instances;
        };

        struct MeshDrawSlice {
            uint32_t startIndex = 0;
            uint32_t indexCount = 0;
            uint32_t materialIndex = 0;
        };

        static Ref<MaterialAsset> ResolveSubmeshMaterial(const MeshRendererComponent& mrc, uint32_t materialSlot);
        static std::vector<MeshDrawSlice> CollectMeshDrawSlices(const Ref<Mesh>& mesh, uint32_t totalIndexCount);

        struct MaterialBindingKey {
            nvrhi::ITexture* albedo = nullptr;
            nvrhi::ITexture* normal = nullptr;
            nvrhi::ITexture* rough = nullptr;
            nvrhi::ITexture* metal = nullptr;
            nvrhi::ITexture* emissive = nullptr;

            bool operator==(const MaterialBindingKey& o) const {
                return albedo == o.albedo && normal == o.normal &&
                       rough == o.rough && metal == o.metal && emissive == o.emissive;
            }
        };

        struct MaterialBindingKeyHash {
            size_t operator()(const MaterialBindingKey& k) const {
                size_t h = std::hash<void*>()(k.albedo);
                h ^= std::hash<void*>()(k.normal) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<void*>()(k.rough) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<void*>()(k.metal) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<void*>()(k.emissive) + 0x9e3779b9 + (h << 6) + (h >> 2);
                return h;
            }
        };

        struct DecalBindingKey {
            nvrhi::ITexture* depth = nullptr;
            nvrhi::ITexture* albedo = nullptr;
            nvrhi::ITexture* normal = nullptr;
            nvrhi::ITexture* material = nullptr;

            bool operator==(const DecalBindingKey& o) const {
                return depth == o.depth && albedo == o.albedo &&
                       normal == o.normal && material == o.material;
            }
        };

        struct DecalBindingKeyHash {
            size_t operator()(const DecalBindingKey& k) const {
                size_t h = std::hash<void*>()(k.depth);
                h ^= std::hash<void*>()(k.albedo) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<void*>()(k.normal) + 0x9e3779b9 + (h << 6) + (h >> 2);
                h ^= std::hash<void*>()(k.material) + 0x9e3779b9 + (h << 6) + (h >> 2);
                return h;
            }
        };

    private:
        struct ShadowSpotLightInfo {
            uint32_t entityID = 0;
            glm::vec3 position{ 0.0f };
            glm::vec3 direction{ 0.0f };
            glm::vec3 color{ 1.0f };
            float intensity = 1.0f;
            float range = 15.0f;
            float innerAngle = 20.0f;
            float outerAngle = 40.0f;
            float falloff = 1.0f;
            glm::mat4 lightSpaceMatrix{ 1.0f };
            int32_t shadowSlot = -1;
            int32_t atlasSpotIndex = -1;
            uint32_t atlasTileX = 0;
            uint32_t atlasTileY = 0;
            uint32_t atlasTileSize = 0;
        };

        struct ShadowPointLightInfo {
            uint32_t entityID = 0;
            glm::vec3 position{ 0.0f };
            glm::vec3 color{ 1.0f };
            float intensity = 1.0f;
            float radius = 10.0f;
            float falloff = 1.0f;
            glm::mat4 faceMatrices[6];
            int32_t shadowSlot = -1;
            int32_t atlasFaceBase = -1;
            uint32_t atlasTileX[6]{};
            uint32_t atlasTileY[6]{};
            uint32_t atlasTileSize = 0;
        };

        void RenderShadowPass(
            std::shared_ptr<Scene> scene,
            nvrhi::ICommandList* cl,
            nvrhi::IDevice* dev,
            const glm::vec3& camPos,
            const glm::vec3& sunDir,
            SceneConstantBufferData& cbData,
            const std::vector<ShadowSpotLightInfo>& shadowSpotLights,
            const std::vector<ShadowPointLightInfo>& shadowPointLights
        );
        bool InitPipelines(NVRHIViewport* viewport);
        bool InitDeferredPipelines();
        bool InitDefaultResources(nvrhi::ICommandList* cl);
        bool CreateGBufferResources(uint32_t width, uint32_t height);
        void DestroyGBufferResources();
        bool InitPostProcessPipelines();
        bool CreatePostProcessResources(uint32_t width, uint32_t height);
        void DestroyPostProcessResources();

        MeshGeometryGPU GetOrCreateMeshGeometry(const Ref<Mesh>& mesh, nvrhi::ICommandList* cl);
        nvrhi::TextureHandle GetOrCreateTexture(AssetHandle handle, nvrhi::ICommandList* cl, bool sRGB = false);
        nvrhi::BindingSetHandle GetOrCreateBindingSet(
            nvrhi::ITexture* albedo,
            nvrhi::ITexture* normal,
            nvrhi::ITexture* rough,
            nvrhi::ITexture* metal,
            nvrhi::ITexture* emissive
        );
        nvrhi::BindingSetHandle GetOrCreateGBufferBindingSet(
            nvrhi::ITexture* albedo,
            nvrhi::ITexture* normal,
            nvrhi::ITexture* rough,
            nvrhi::ITexture* metal,
            nvrhi::ITexture* emissive
        );
        nvrhi::BindingLayoutHandle CreateBindingLayout(nvrhi::IDevice* dev, const nvrhi::BindingLayoutDesc& desc);





        // Image-Based Lighting (Split-Sum IBL)

        void InitIBLResources(nvrhi::ICommandList* cl);
        void UpdateDefaultIBLTextures(nvrhi::ICommandList* cl, const glm::vec3& sunDir, const glm::vec3& sunColor, const glm::vec3& ambientColor, const glm::vec3& skyTint, const glm::vec3& horizonTint);


        // Forward Rendering Pipeline

        // Shadow Pipeline
        // Shadow-specific shader/pipeline state is owned by m_ShadowSubsystem.
        nvrhi::BindingSetHandle GetOrCreateShadowMaskedBindingSet(nvrhi::ITexture* albedoTex);

        // G-Buffer Resources & Pipeline
        uint32_t GetOrRegisterBindlessTexture(nvrhi::ITexture* texture, uint32_t fallbackSlot = 0);

        // Fullscreen & SSAO Resources & Pipelines



        // Deferred Lighting Pipeline

        // Clustered Light Culling Resources & Pipeline


        // Post-Processing Pipeline Resources









        // Active Viewport & Temporal Context Tracking

        // TAA Pipeline Resources


        bool InitTAAPipelines();
        bool CreateTAAResources(uint32_t width, uint32_t height);
        void DestroyTAAResources();
        std::string LoadTAASource();
        static float Halton(uint32_t index, uint32_t base);

        // Depth of Field (DoF) Pipeline Resources


        bool InitDepthOfFieldPipelines();
        bool CreateDepthOfFieldResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor);
        void DestroyDepthOfFieldResources();
        std::string LoadDepthOfFieldSource();

        // Motion Blur Pipeline Resources


        bool InitMotionBlurPipelines();
        bool CreateMotionBlurResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor);
        void DestroyMotionBlurResources();
        std::string LoadMotionBlurSource();

        // SSR & SSGI Pipeline Resources






        bool InitSSRPipelines();
        bool CreateSSRResources(uint32_t width, uint32_t height);
        void DestroySSRResources();
        std::string LoadSSRSource();

        bool InitSSGIPipelines();
        bool CreateSSGIResources(uint32_t width, uint32_t height);
        void DestroySSGIResources();
        std::string LoadSSGISource();

        bool InitSSRCombinePipelines();
        bool CreateSSRCombineResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFb = nullptr);
        void DestroySSRCombineResources();

        // Procedural Sky Resources

        bool InitProceduralSkyPipelines();
        void EnsureSkyLUTs(nvrhi::ICommandList* cl, const ProceduralSkyConstantBufferData& skyData);
        void DestroySkyLUTResources();
        std::string LoadProceduralSkySource();

        // Volumetric Fog & God Rays Resources





        // Temporal Froxel Grid (160x90x64) with local point/spot lights
        static constexpr uint32_t kFroxelWidth  = 160;
        static constexpr uint32_t kFroxelHeight = 90;
        static constexpr uint32_t kFroxelDepth  = 64;

        bool InitFroxelPipelines();
        bool CreateFroxelResources();
        void DestroyFroxelResources();
        bool RenderFroxelVolumetricFog(
            nvrhi::ICommandList* cl,
            nvrhi::IFramebuffer* targetFb,
            nvrhi::ITexture* depthTex,
            const VolumetricFogConstantBufferData& fogData,
            uint32_t viewportWidth,
            uint32_t viewportHeight,
            uint32_t pointLightCount,
            uint32_t spotLightCount,
            const void* viewportKey,
            bool hasPrevViewProj,
            const glm::vec3& cameraForward
        );

        bool InitVolumetricFogPipelines();
        bool CreateVolumetricFogResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFb = nullptr);
        void DestroyVolumetricFogResources();
        std::string LoadVolumetricFogSource();

        // GPU-Driven Rendering & Frustum / Hi-Z Occlusion Culling Resources




        bool InitHiZPipelines();
        bool InitInstanceCullingPipelines();
        bool CreateHiZResources(uint32_t baseWidth, uint32_t baseHeight);
        void DestroyHiZResources();
        bool CreateGPUDrivenResources();
        void DestroyGPUDrivenResources();
        void GenerateHiZPyramid(nvrhi::ICommandList* cl, nvrhi::ITexture* depthTexture);
        std::string LoadHiZSource();
        std::string LoadInstanceCullingSource();

        // GPU Meshlet & Cluster LOD Resources



        std::string LoadMeshletCullSource();

        // Hardware Mesh Shading Pipeline & Bindless Resources

        // Virtual Shadow Maps (VSM) / Clipmaps

        // GPU Two-Pass Occlusion Culling (Nanite-Style)

        // Dynamic Diffuse Global Illumination (DDGI / Lumen-Lite Probes)

        // Temporal Super Resolution (TSR) & Motion Vectors Pass

        // GPU Particle & VFX System Resources





        bool InitParticlePipelines();
        bool CreateParticleResources();
        void DestroyParticleResources();
        std::string LoadParticleSimulateSource();
        std::string LoadParticleRenderSource();


        // Deferred Decal Resources & Pipelines


        bool InitDecalPipelines();
        bool CreateDecalResources(uint32_t width, uint32_t height);
        void DestroyDecalResources();
        std::string LoadDecalSource();
        void RenderDeferredDecals(nvrhi::ICommandList* cl, const std::shared_ptr<Scene>& scene, const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos);

        // Forward Emissive & Translucent Pass (Pass 4.5 - Additive/Alpha-Blended HDR overlays & portals)
        void RenderForwardEmissivePass(nvrhi::ICommandList* cl, const std::shared_ptr<Scene>& scene, nvrhi::IFramebuffer* lightingFb, const glm::mat4& view, const glm::mat4& proj, uint32_t width, uint32_t height);

        // Volumetric Clouds & Day/Night Cycle Resources & State





        std::string LoadVolumetricCloudsSource();
        void RenderVolumetricClouds(
            nvrhi::ICommandList* cl,
            nvrhi::IFramebuffer* targetFb,
            nvrhi::ITexture* depthTex,
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& camPos,
            uint32_t width,
            uint32_t height,
            const glm::vec3& sunDir,
            const glm::vec3& sunColor,
            float sunIntensity
        );


        // Hardware Ray Tracing Acceleration Structures, Resources & Pipelines

        struct TLASInstanceRecord {
            nvrhi::rt::IAccelStruct* blas = nullptr;
            uint32_t instanceID = 0;
            uint32_t instanceMask = 0;
            nvrhi::rt::InstanceFlags flags = nvrhi::rt::InstanceFlags::None;
        };







        bool InitRayTracingPipelines();
        bool CreateRayTracingResources(uint32_t width, uint32_t height);
        void DestroyRayTracingResources();
        std::string LoadRayTracingSource();

        // Screen-Space Subsurface Scattering (SSSS) Resources


        // Selection Highlight & 3D Transform Gizmo GPU Resources


        // PIMPL storage for internal GPU resources & implementation-only subsystems
        // (keeps ABI stable across engine/editor/player DLL boundaries)
        struct Impl;
        std::unique_ptr<Impl> m_Impl;

        void UpdateClothSimulations(nvrhi::ICommandList* cl, Scene* scene, float deltaTime);
    public:
        [[nodiscard]] nvrhi::BufferHandle GetClothPositionsBuffer(uint64_t entityID) const noexcept;
        void ClearSceneCaches();
    };

}
