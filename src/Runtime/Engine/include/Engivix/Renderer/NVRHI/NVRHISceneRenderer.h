#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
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

        struct CachedPointShadowState {
            glm::vec3 Position = glm::vec3(0.0f);
            float Radius = 0.0f;
            uint32_t EntityID = 0;
            bool Valid = false;
        };

        struct CachedSpotShadowState {
            glm::vec3 Position = glm::vec3(0.0f);
            glm::vec3 Direction = glm::vec3(0.0f);
            float Range = 0.0f;
            float InnerAngle = 0.0f;
            float OuterAngle = 0.0f;
            uint32_t EntityID = 0;
            bool Valid = false;
        };

        NVRHISceneRenderer();
        ~NVRHISceneRenderer();

        bool Init();
        void Shutdown();
        static void ShutdownStaticResources();
        static void PreloadCameraVisualizerMesh();
        bool IsInitialized() const { return m_Initialized; }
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
        NVRHIViewport* GetActiveViewport() const { return m_ActiveViewport; }
        ViewportTemporalContext& GetActiveTemporalContext();
        const ViewportTemporalContext& GetActiveTemporalContext() const;

        const NVRHISceneRenderStats& GetStats() const { return m_Stats; }
        
        NVRHIRenderPath GetRenderPath() const { return m_RenderPath; }
        void SetRenderPath(NVRHIRenderPath path) { m_RenderPath = path; }

        bool IsSSAOEnabled() const { return m_SSAOEnabled; }
        void SetSSAOEnabled(bool enabled) { m_SSAOEnabled = enabled; }
        void SetSSAORadius(float radius) { m_SSAORadius = radius; }
        void SetSSAOBias(float bias) { m_SSAOBias = bias; }
        void SetSSAOIntensity(float intensity) { m_SSAOIntensity = intensity; }

        nvrhi::ITexture* GetGBufferAlbedo() const { return m_GBufferAlbedo.Get(); }
        nvrhi::ITexture* GetGBufferNormal() const { return m_GBufferNormal.Get(); }
        nvrhi::ITexture* GetGBufferMaterial() const { return m_GBufferMaterial.Get(); }
        nvrhi::ITexture* GetGBufferEmissive() const { return m_GBufferEmissive.Get(); }
        nvrhi::ITexture* GetGBufferDepth() const { return m_GBufferDepth.Get(); }
        nvrhi::IFramebuffer* GetGBufferFramebuffer() const { return m_GBufferFramebuffer.Get(); }
        nvrhi::IGraphicsPipeline* GetGBufferPipeline() const { return m_GBufferPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetFallbackGBufferPipeline() const { return m_FallbackGBufferPipeline.Get(); }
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
        nvrhi::IGraphicsPipeline* GetMainPipeline() const { return m_Pipeline.Get(); }
        nvrhi::ITexture* GetSSAOTexture() const { return m_SSAOTexture.Get(); }
        nvrhi::ITexture* GetSSAOBlurredTexture() const { return m_SSAOBlurredTexture.Get(); }

        nvrhi::ITexture* GetShadowDepthTexture() const { return m_ShadowDepthTexture.Get(); }
        nvrhi::IFramebuffer* GetShadowFramebuffer() const { return m_ShadowFramebuffer.Get(); }
        nvrhi::IFramebuffer* GetShadowCascadeFramebuffer(uint32_t cascade) const {
            return cascade < CASCADE_COUNT ? m_ShadowCascadeFramebuffers[cascade].Get() : nullptr;
        }
        const std::array<glm::mat4, 4>& GetCascadeLightSpaceMatrices() const { return m_CascadeLightSpaceMatrices; }
        const glm::vec4& GetCascadeSplits() const { return m_CascadeSplits; }
        bool IsCSMDebugEnabled() const { return m_CSMDebugEnabled; }
        void SetCSMDebugEnabled(bool debug) { m_CSMDebugEnabled = debug; }
        float GetCSMSplitLambda() const { return m_CSMSplitLambda; }
        void SetCSMSplitLambda(float lambda) { m_CSMSplitLambda = lambda; }
        float GetCSMBlendRange() const { return m_CSMBlendRange; }
        void SetCSMBlendRange(float blend) { m_CSMBlendRange = blend; }
        float GetCSMMaxDistance() const { return m_CSMMaxDistance; }
        void SetCSMMaxDistance(float dist) { m_CSMMaxDistance = dist; }

        glm::vec4 ComputeCascadeSplits(float nearPlane, float farPlane);
        glm::mat4 ComputeCascadeLightSpaceMatrix(
            const glm::mat4& view,
            const glm::mat4& proj,
            const glm::vec3& lightDir,
            float cascadeNear,
            float cascadeFar
        );
        nvrhi::ITexture* GetSpotShadowDepthTexture() const { return m_SpotShadowDepthTexture.Get(); }
        nvrhi::IFramebuffer* GetSpotShadowFramebuffer() const { return m_SpotShadowFramebuffer.Get(); }
        nvrhi::ITexture* GetSpotShadowArrayTexture() const { return m_SpotShadowArrayTexture.Get(); }
        nvrhi::IFramebuffer* GetSpotShadowArrayFramebuffer(uint32_t slot) const {
            return slot < MAX_SHADOW_SPOT_LIGHTS ? m_SpotShadowArrayFramebuffers[slot].Get() : nullptr;
        }
        nvrhi::ITexture* GetPointShadowTexture() const { return m_PointShadowTexture.Get(); }
        nvrhi::IFramebuffer* GetPointShadowFramebuffer(uint32_t face) const {
            return face < 6 ? m_PointShadowFaceFramebuffers[face].Get() : nullptr;
        }
        nvrhi::ITexture* GetPointShadowArrayTexture() const { return m_PointShadowArrayTexture.Get(); }
        nvrhi::IFramebuffer* GetPointShadowArrayFramebuffer(uint32_t slot, uint32_t face) const {
            return (slot < MAX_SHADOW_POINT_LIGHTS && face < 6) ? m_PointShadowArrayFaceFramebuffers[slot][face].Get() : nullptr;
        }
        uint32_t GetCachedShadowsUsed() const { return m_Stats.cachedShadowsUsed; }
        void InvalidateShadowCache() {
            for (auto& s : m_PointShadowCache) s.Valid = false;
            for (auto& s : m_SpotShadowCache) s.Valid = false;
            m_LastShadowGeometryHash = 0;
        }
        uint32_t GetShadowDrawCalls() const { return m_Stats.shadowDrawCalls; }
        uint32_t GetShadowCulledInstances() const { return m_Stats.shadowCulledInstances; }
        uint32_t GetShadowTotalInstances() const { return m_Stats.shadowTotalInstances; }
        nvrhi::IBuffer* GetShadowTransformsBuffer() const { return m_ShadowTransformsBuffer.Get(); }
        nvrhi::ITexture* GetBRDFLutTexture() const { return m_BRDFLutTexture.Get(); }
        nvrhi::ITexture* GetIrradianceTexture() const { return m_IrradianceTexture.Get(); }
        nvrhi::ITexture* GetPrefilterEnvTexture() const { return m_PrefilterEnvTexture.Get(); }
        bool IsIBLInitialized() const { return m_IBLTexturesInitialized; }
        void SetEnvironmentProbe(nvrhi::ITexture* irradiance, nvrhi::ITexture* prefilter) {
            if (m_CurrentBoundIrradiance != irradiance || m_CurrentBoundPrefilter != prefilter) {
                m_CurrentBoundIrradiance = irradiance;
                m_CurrentBoundPrefilter = prefilter;
                m_DeferredLightingBindingSet = nullptr;
            }
        }

        // Reversed-Z Depth Buffer Precision Accessors
        bool IsReversedZEnabled() const { return m_ReversedZEnabled; }
        void SetReversedZEnabled(bool enabled) { m_ReversedZEnabled = enabled; }

        bool IsClusteredCullingEnabled() const { return m_ClusteredCullingEnabled; }
        void SetClusteredCullingEnabled(bool enabled) { m_ClusteredCullingEnabled = enabled; }
        nvrhi::IBuffer* GetClusterGridBuffer() const { return m_ClusterGridBuffer.Get(); }
        nvrhi::IBuffer* GetClusterIndexListBuffer() const { return m_ClusterIndexListBuffer.Get(); }
        nvrhi::IBuffer* GetClusteredPointLightsBuffer() const { return m_ClusteredPointLightsBuffer.Get(); }
        nvrhi::IBuffer* GetClusteredSpotLightsBuffer() const { return m_ClusteredSpotLightsBuffer.Get(); }
        nvrhi::IComputePipeline* GetClusterCullingPipeline() const { return m_ClusterCullingPipeline.Get(); }

        // Post-Processing Settings & Accessors
        bool IsPostProcessingEnabled() const { return m_PostProcessingEnabled; }
        void SetPostProcessingEnabled(bool enabled) { m_PostProcessingEnabled = enabled; }

        bool IsBloomEnabled() const { return m_BloomEnabled; }
        void SetBloomEnabled(bool enabled) { m_BloomEnabled = enabled; }
        float GetBloomThreshold() const { return m_BloomThreshold; }
        void SetBloomThreshold(float threshold) { m_BloomThreshold = threshold; }
        float GetBloomIntensity() const { return m_BloomIntensity; }
        void SetBloomIntensity(float intensity) { m_BloomIntensity = intensity; }
        float GetBloomFilterRadius() const { return m_BloomFilterRadius; }
        void SetBloomFilterRadius(float radius) { m_BloomFilterRadius = radius; }

        float GetExposure() const { return m_Exposure; }
        void SetExposure(float exposure) { m_Exposure = exposure; }
        float GetGamma() const { return m_Gamma; }
        void SetGamma(float gamma) { m_Gamma = gamma; }
        ToneMapperType GetToneMapper() const { return m_ToneMapper; }
        void SetToneMapper(ToneMapperType type) { m_ToneMapper = type; }

        float GetVignetteIntensity() const { return m_VignetteIntensity; }
        float GetVignetteSmoothness() const { return m_VignetteSmoothness; }
        void SetVignette(float intensity, float smoothness = 0.5f) {
            m_VignetteIntensity = intensity;
            m_VignetteSmoothness = smoothness;
        }

        bool IsFXAAEnabled() const { return m_FXAAEnabled; }
        void SetFXAAEnabled(bool enabled) { m_FXAAEnabled = enabled; }
        bool IsUseComputeBloom() const { return m_UseComputeBloom; }
        void SetUseComputeBloom(bool useCompute) { m_UseComputeBloom = useCompute; }

        nvrhi::ITexture* GetHDRSceneColorTexture() const { return m_HDRSceneColorTexture.Get(); }
        nvrhi::ITexture* GetHDRSceneDepthTexture() const { return m_HDRSceneDepthTexture.Get(); }
        nvrhi::IFramebuffer* GetHDRSceneFramebuffer() const { return m_HDRSceneFramebuffer.Get(); }
        nvrhi::ITexture* GetBloomDownTexture(uint32_t mip) const {
            return mip < BLOOM_MIP_COUNT ? m_BloomDownTextures[mip].Get() : nullptr;
        }
        nvrhi::ITexture* GetBloomUpTexture(uint32_t mip) const {
            return mip < BLOOM_MIP_COUNT ? m_BloomUpTextures[mip].Get() : nullptr;
        }
        nvrhi::ITexture* GetBloomTexture() const { return m_BloomUpTextures[0].Get(); }
        nvrhi::IGraphicsPipeline* GetCompositePipeline() const { return m_CompositePipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetBloomDownsamplePipeline() const { return m_BloomDownsamplePipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetBloomUpsamplePipeline() const { return m_BloomUpsamplePipeline.Get(); }
        nvrhi::IComputePipeline* GetBloomDownsampleComputePipeline() const { return m_BloomDownsampleComputePipeline.Get(); }
        nvrhi::IComputePipeline* GetBloomUpsampleComputePipeline() const { return m_BloomUpsampleComputePipeline.Get(); }

        // TAA (Temporal Anti-Aliasing) Settings & Accessors
        bool IsTAAEnabled() const { return m_TAAEnabled; }
        void SetTAAEnabled(bool enabled) {
            if (m_TAAEnabled != enabled) {
                m_TAAEnabled = enabled;
                GetActiveTemporalContext().TAAResetHistory = true;
            }
        }
        float GetTAAFeedbackFactor() const { return m_TAAFeedbackFactor; }
        void SetTAAFeedbackFactor(float feedback) { m_TAAFeedbackFactor = feedback; }
        float GetTAAVarianceGamma() const { return m_TAAVarianceGamma; }
        void SetTAAVarianceGamma(float gamma) { m_TAAVarianceGamma = gamma; }
        float GetTAASharpenStrength() const { return m_TAASharpenStrength; }
        void SetTAASharpenStrength(float strength) { m_TAASharpenStrength = strength; }
        void ResetTAAHistory() { GetActiveTemporalContext().TAAResetHistory = true; }
        void ResetTemporalHistory() { GetActiveTemporalContext().ResetTemporalHistory(); }
        glm::vec2 GetCurrentCameraJitter() const { return GetActiveTemporalContext().CurrentCameraJitter; }
        glm::vec2 GetPrevCameraJitter() const { return GetActiveTemporalContext().PrevCameraJitter; }
        nvrhi::ITexture* GetGBufferVelocity() const { return m_GBufferVelocity.Get(); }
        nvrhi::ITexture* GetTAAHistoryTexture(uint32_t idx = 0) const {
            return idx < ViewportTemporalContext::TAA_HISTORY_COUNT ? GetActiveTemporalContext().TAAHistoryTextures[idx].Get() : nullptr;
        }
        nvrhi::IGraphicsPipeline* GetTAAPipeline() const { return m_TAAPipeline.Get(); }

        // Depth of Field (DoF) Settings & Accessors
        bool IsDepthOfFieldEnabled() const { return m_DepthOfFieldEnabled; }
        void SetDepthOfFieldEnabled(bool enabled) { m_DepthOfFieldEnabled = enabled; }
        float GetDoFFocusDistance() const { return m_DoFFocusDistance; }
        void SetDoFFocusDistance(float dist) { m_DoFFocusDistance = dist; }
        float GetDoFFocusRange() const { return m_DoFFocusRange; }
        void SetDoFFocusRange(float range) { m_DoFFocusRange = range; }
        float GetDoFBokehRadius() const { return m_DoFBokehRadius; }
        void SetDoFBokehRadius(float radius) { m_DoFBokehRadius = radius; }
        float GetDoFAperture() const { return m_DoFAperture; }
        void SetDoFAperture(float aperture) { m_DoFAperture = aperture; }
        float GetDoFFocalLength() const { return m_DoFFocalLength; }
        void SetDoFFocalLength(float focalLength) { m_DoFFocalLength = focalLength; }
        nvrhi::ITexture* GetDoFTexture() const { return m_DoFTexture.Get(); }
        nvrhi::IGraphicsPipeline* GetDoFPipeline() const { return m_DoFPipeline.Get(); }

        // Motion Blur Settings & Accessors
        bool IsMotionBlurEnabled() const { return m_MotionBlurEnabled; }
        void SetMotionBlurEnabled(bool enabled) { m_MotionBlurEnabled = enabled; }
        float GetMotionBlurIntensity() const { return m_MotionBlurIntensity; }
        void SetMotionBlurIntensity(float intensity) { m_MotionBlurIntensity = intensity; }
        int GetMotionBlurSampleCount() const { return m_MotionBlurSampleCount; }
        void SetMotionBlurSampleCount(int samples) { m_MotionBlurSampleCount = samples; }
        float GetMotionBlurMaxVelocity() const { return m_MotionBlurMaxVelocity; }
        void SetMotionBlurMaxVelocity(float maxVel) { m_MotionBlurMaxVelocity = maxVel; }
        nvrhi::ITexture* GetMotionBlurTexture() const { return m_MotionBlurTexture.Get(); }
        nvrhi::IGraphicsPipeline* GetMotionBlurPipeline() const { return m_MotionBlurPipeline.Get(); }

        // Deferred Decals Settings & Accessors
        bool IsDeferredDecalsEnabled() const { return m_DeferredDecalsEnabled; }
        void SetDeferredDecalsEnabled(bool enabled) { m_DeferredDecalsEnabled = enabled; }
        uint32_t GetActiveDecalCount() const { return m_ActiveDecalCount; }
        nvrhi::IFramebuffer* GetDecalFramebuffer() const { return m_DecalFramebuffer.Get(); }
        nvrhi::IGraphicsPipeline* GetDecalPipeline(DecalBlendMode mode) const;
        nvrhi::IGraphicsPipeline* GetDecalPipeline() const;

        // SSR (Screen-Space Reflections) Settings & Accessors
        bool IsSSREnabled() const { return m_SSREnabled; }
        void SetSSREnabled(bool enabled) { m_SSREnabled = enabled; }
        float GetSSRMaxDistance() const { return m_SSRMaxDistance; }
        void SetSSRMaxDistance(float dist) { m_SSRMaxDistance = dist; }
        float GetSSRThickness() const { return m_SSRThickness; }
        void SetSSRThickness(float thickness) { m_SSRThickness = thickness; }
        float GetSSRMaxRoughness() const { return m_SSRMaxRoughness; }
        void SetSSRMaxRoughness(float maxRoughness) { m_SSRMaxRoughness = maxRoughness; }
        float GetSSRIntensity() const { return m_SSRIntensity; }
        void SetSSRIntensity(float intensity) { m_SSRIntensity = intensity; }
        uint32_t GetSSRMaxSteps() const { return m_SSRMaxSteps; }
        void SetSSRMaxSteps(uint32_t steps) { m_SSRMaxSteps = steps; }
        uint32_t GetSSRBinarySteps() const { return m_SSRBinarySteps; }
        void SetSSRBinarySteps(uint32_t steps) { m_SSRBinarySteps = steps; }

        nvrhi::ITexture* GetDeferredLitTexture() const { return m_DeferredLitTexture.Get(); }
        nvrhi::ITexture* GetSSRTexture() const { return m_SSRTexture.Get(); }
        nvrhi::ITexture* GetSSRBlurredTexture() const { return m_SSRBlurredTexture.Get(); }
        nvrhi::IGraphicsPipeline* GetSSRPipeline() const { return m_SSRPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetSSRBlurPipeline() const { return m_SSRBlurPipeline.Get(); }

        // SSGI (Screen-Space Global Illumination) Settings & Accessors
        bool IsSSGIEnabled() const { return m_SSGIEnabled; }
        void SetSSGIEnabled(bool enabled) { m_SSGIEnabled = enabled; }
        float GetSSGIRadius() const { return m_SSGIRadius; }
        void SetSSGIRadius(float radius) { m_SSGIRadius = radius; }
        float GetSSGIBias() const { return m_SSGIBias; }
        void SetSSGIBias(float bias) { m_SSGIBias = bias; }
        float GetSSGIIntensity() const { return m_SSGIIntensity; }
        void SetSSGIIntensity(float intensity) { m_SSGIIntensity = intensity; }
        uint32_t GetSSGISteps() const { return m_SSGISteps; }
        void SetSSGISteps(uint32_t steps) { m_SSGISteps = steps; }
        uint32_t GetSSGIRays() const { return m_SSGIRays; }
        void SetSSGIRays(uint32_t rays) { m_SSGIRays = rays; }

        nvrhi::ITexture* GetSSGITexture() const { return m_SSGITexture.Get(); }
        nvrhi::ITexture* GetSSGIBlurredTexture() const { return m_SSGIBlurredTexture.Get(); }
        nvrhi::IGraphicsPipeline* GetSSGIPipeline() const { return m_SSGIPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetSSGIBlurPipeline() const { return m_SSGIBlurPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetSSRCombinePipeline() const { return m_SSRCombinePipeline.Get(); }

        // Procedural Sky & Atmospheric Scattering
        bool IsProceduralSkyEnabled() const { return m_ProceduralSkyEnabled; }
        void SetProceduralSkyEnabled(bool enabled) { m_ProceduralSkyEnabled = enabled; }
        nvrhi::IGraphicsPipeline* GetProceduralSkyPipeline() const { return m_ProceduralSkyPipeline.Get(); }

        // Volumetric Fog & God Rays (Light Shafts)
        bool IsVolumetricFogEnabled() const { return m_VolumetricFogEnabled; }
        void SetVolumetricFogEnabled(bool enabled) { m_VolumetricFogEnabled = enabled; }
        float GetVolumetricFogDensity() const { return m_VolumetricFogDensity; }
        void SetVolumetricFogDensity(float density) { m_VolumetricFogDensity = density; }
        float GetVolumetricFogHeightFalloff() const { return m_VolumetricFogHeightFalloff; }
        void SetVolumetricFogHeightFalloff(float falloff) { m_VolumetricFogHeightFalloff = falloff; }
        float GetVolumetricFogGroundHeight() const { return m_VolumetricFogGroundHeight; }
        void SetVolumetricFogGroundHeight(float height) { m_VolumetricFogGroundHeight = height; }
        float GetVolumetricFogScattering() const { return m_VolumetricFogScattering; }
        void SetVolumetricFogScattering(float scattering) { m_VolumetricFogScattering = scattering; }
        float GetVolumetricFogAnisotropy() const { return m_VolumetricFogAnisotropy; }
        void SetVolumetricFogAnisotropy(float g) { m_VolumetricFogAnisotropy = g; }
        float GetVolumetricFogMaxDistance() const { return m_VolumetricFogMaxDistance; }
        void SetVolumetricFogMaxDistance(float dist) { m_VolumetricFogMaxDistance = dist; }
        uint32_t GetVolumetricFogSteps() const { return m_VolumetricFogSteps; }
        void SetVolumetricFogSteps(uint32_t steps) { m_VolumetricFogSteps = steps; }

        nvrhi::ITexture* GetVolumetricFogTexture() const { return m_VolumetricFogTexture.Get(); }
        nvrhi::ITexture* GetVolumetricFogBlurredTexture() const { return m_VolumetricFogBlurredTexture.Get(); }
        nvrhi::IGraphicsPipeline* GetVolumetricFogPipeline() const { return m_VolumetricFogPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetVolumetricFogBlurPipeline() const { return m_VolumetricFogBlurPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetVolumetricFogCombinePipeline() const { return m_VolumetricFogCombinePipeline.Get(); }

        // Volumetric 3D Clouds & Dynamic Day/Night Cycle
        bool IsVolumetricCloudsEnabled() const { return m_VolumetricCloudsEnabled; }
        void SetVolumetricCloudsEnabled(bool enabled) {
            m_VolumetricCloudsEnabled = enabled;
            m_HasActiveClouds = enabled;
        }
        float GetCloudCoverage() const { return m_CloudCoverage; }
        void SetCloudCoverage(float coverage) { m_CloudCoverage = coverage; }
        float GetCloudDensity() const { return m_CloudDensity; }
        void SetCloudDensity(float density) { m_CloudDensity = density; }
        float GetCloudHeightMin() const { return m_CloudHeightMin; }
        void SetCloudHeightMin(float hMin) { m_CloudHeightMin = hMin; }
        float GetCloudHeightMax() const { return m_CloudHeightMax; }
        void SetCloudHeightMax(float hMax) { m_CloudHeightMax = hMax; }
        glm::vec3 GetCloudWind() const { return m_CloudWind; }
        void SetCloudWind(const glm::vec3& wind) { m_CloudWind = wind; }
        float GetCloudWindSpeed() const { return m_CloudWindSpeed; }
        void SetCloudWindSpeed(float speed) { m_CloudWindSpeed = speed; }
        uint32_t GetCloudRaySteps() const { return m_CloudRaySteps; }
        void SetCloudRaySteps(uint32_t steps) { m_CloudRaySteps = steps; }
        float GetCloudSilverLining() const { return m_CloudSilverLining; }
        void SetCloudSilverLining(float val) { m_CloudSilverLining = val; }
        float GetCloudMultiScattering() const { return m_CloudMultiScattering; }
        void SetCloudMultiScattering(float val) { m_CloudMultiScattering = val; }
        glm::vec3 GetCloudBaseColor() const { return m_CloudBaseColor; }
        void SetCloudBaseColor(const glm::vec3& color) { m_CloudBaseColor = color; }

        nvrhi::ITexture* GetVolumetricCloudsTexture() const { return m_VolumetricCloudsTexture.Get(); }
        nvrhi::IFramebuffer* GetVolumetricCloudsFramebuffer() const { return m_VolumetricCloudsFramebuffer.Get(); }
        nvrhi::IGraphicsPipeline* GetVolumetricCloudsPipeline() const { return m_VolumetricCloudsPipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetVolumetricCloudsCombinePipeline() const { return m_VolumetricCloudsCombinePipeline.Get(); }

        // Dynamic Day/Night Cycle
        bool IsDayNightCycleEnabled() const { return m_DayNightCycleEnabled; }
        void SetDayNightCycleEnabled(bool enabled) { m_DayNightCycleEnabled = enabled; }
        float GetTimeOfDay() const { return m_TimeOfDay; }
        void SetTimeOfDay(float time) { m_TimeOfDay = time; }
        float GetDayDuration() const { return m_DayDuration; }
        void SetDayDuration(float duration) { m_DayDuration = duration; }
        float GetDayNightStarsVisibility() const { return m_DayNightStarsVisibility; }

        bool InitVolumetricCloudsPipelines();
        bool CreateVolumetricCloudsResources(uint32_t width, uint32_t height);
        void DestroyVolumetricCloudsResources();

        // GPU-Driven Rendering & Frustum / Hi-Z Occlusion Culling
        bool IsGPUDrivenRenderingEnabled() const { return m_GPUDrivenRenderingEnabled; }
        void SetGPUDrivenRenderingEnabled(bool enabled) { m_GPUDrivenRenderingEnabled = enabled; }
        bool IsFrustumCullingEnabled() const { return m_FrustumCullingEnabled; }
        void SetFrustumCullingEnabled(bool enabled) { m_FrustumCullingEnabled = enabled; }
        bool IsHiZOcclusionCullingEnabled() const { return m_HiZOcclusionCullingEnabled; }
        void SetHiZOcclusionCullingEnabled(bool enabled) { m_HiZOcclusionCullingEnabled = enabled; }

        nvrhi::IBuffer* GetInstanceBuffer() const { return m_InstanceBuffer.Get(); }
        nvrhi::IBuffer* GetIndirectDrawArgsBuffer() const { return m_IndirectDrawArgsBuffer.Get(); }
        nvrhi::IBuffer* GetIndirectDrawCountBuffer() const { return m_IndirectDrawCountBuffer.Get(); }
        nvrhi::IComputePipeline* GetInstanceCullingPipeline() const { return m_InstanceCullingPipeline.Get(); }
        nvrhi::IComputePipeline* GetHiZPipeline() const { return m_HiZPipeline.Get(); }
        nvrhi::ITexture* GetHiZTexture(uint32_t mipLevel = 0) const {
            if (mipLevel < HIZ_MIP_COUNT) return GetActiveTemporalContext().HiZMipTextures[mipLevel].Get();
            return nullptr;
        }

        // GPU Particle & VFX System Settings & Accessors
        bool IsGPUParticlesEnabled() const { return m_GPUParticlesEnabled; }
        void SetGPUParticlesEnabled(bool enabled) { m_GPUParticlesEnabled = enabled; }
        bool IsParticleDepthCollisionEnabled() const { return m_ParticleDepthCollisionEnabled; }
        void SetParticleDepthCollisionEnabled(bool enabled) { m_ParticleDepthCollisionEnabled = enabled; }
        uint32_t GetMaxGPUParticles() const { return m_MaxGPUParticles; }
        void SetMaxGPUParticles(uint32_t count) { m_MaxGPUParticles = count; }
        float GetParticleSoftDistance() const { return m_ParticleSoftDistance; }
        void SetParticleSoftDistance(float dist) { m_ParticleSoftDistance = dist; }

        nvrhi::IBuffer* GetGPUParticleBuffer() const { return m_ParticleBuffer.Get(); }
        nvrhi::IComputePipeline* GetGPUParticleSimulatePipeline() const { return m_ParticleSimulatePipeline.Get(); }
        nvrhi::IGraphicsPipeline* GetGPUParticleRenderPipeline() const { return m_ParticleRenderPipeline.Get(); }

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
            const glm::vec3& emitterPos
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
        bool IsMeshletRenderingEnabled() const { return m_MeshletRenderingEnabled; }
        void SetMeshletRenderingEnabled(bool enabled) { m_MeshletRenderingEnabled = enabled; }
        bool IsMeshletConeCullingEnabled() const { return m_MeshletConeCullingEnabled; }
        void SetMeshletConeCullingEnabled(bool enabled) { m_MeshletConeCullingEnabled = enabled; }
        bool IsMeshletDistanceLODEnabled() const { return m_MeshletDistanceLODEnabled; }
        void SetMeshletDistanceLODEnabled(bool enabled) { m_MeshletDistanceLODEnabled = enabled; }
        bool IsMeshletHiZCullingEnabled() const { return m_MeshletHiZCullingEnabled; }
        void SetMeshletHiZCullingEnabled(bool enabled) { m_MeshletHiZCullingEnabled = enabled; }
        float GetMeshletLODDistanceBias() const { return m_MeshletLODDistanceBias; }
        void SetMeshletLODDistanceBias(float bias) { m_MeshletLODDistanceBias = bias; }
        float GetMeshletMaxDrawDistance() const { return m_MeshletMaxDrawDistance; }
        void SetMeshletMaxDrawDistance(float dist) { m_MeshletMaxDrawDistance = dist; }

        uint32_t GetVisibleMeshletCount() const { return m_Stats.visibleMeshlets; }
        uint32_t GetConeCulledMeshletCount() const { return m_Stats.coneCulledMeshlets; }
        uint32_t GetFrustumCulledMeshletCount() const { return m_Stats.frustumCulledMeshlets; }
        uint32_t GetDistanceLODCulledMeshletCount() const { return m_Stats.lodCulledMeshlets; }
        uint32_t GetHiZCulledMeshletCount() const { return m_Stats.hiZCulledMeshlets; }

        nvrhi::IBuffer* GetMeshletBuffer() const { return m_MeshletBuffer.Get(); }
        nvrhi::IBuffer* GetMeshletDrawArgsBuffer() const { return m_MeshletDrawArgsBuffer.Get(); }
        nvrhi::IBuffer* GetMeshletCompactedBuffer() const { return m_MeshletCompactedBuffer.Get(); }
        nvrhi::IBuffer* GetMeshletStatsBuffer() const { return m_MeshletStatsBuffer.Get(); }
        nvrhi::IComputePipeline* GetMeshletCullPipeline() const { return m_MeshletCullPipeline.Get(); }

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
        bool IsMeshShaderRenderingEnabled() const { return m_MeshShaderRenderingEnabled; }
        void SetMeshShaderRenderingEnabled(bool enabled) { m_MeshShaderRenderingEnabled = enabled; }
        bool IsBindlessRenderingEnabled() const { return m_BindlessRenderingEnabled; }
        void SetBindlessRenderingEnabled(bool enabled) { m_BindlessRenderingEnabled = enabled; }

        // Virtual Shadow Maps (VSM) / Clipmaps
        bool IsVSMEnabled() const { return m_VSMEnabled; }
        void SetVSMEnabled(bool enabled) { m_VSMEnabled = enabled; }
        VirtualShadowMap* GetVirtualShadowMap() const { return m_VirtualShadowMap.get(); }
        bool InitVirtualShadowMap();

        // GPU Two-Pass Occlusion Culling (Nanite-Style)
        bool IsTwoPassOcclusionCullingEnabled() const { return m_TwoPassOcclusionCullingEnabled; }
        void SetTwoPassOcclusionCullingEnabled(bool enabled) { m_TwoPassOcclusionCullingEnabled = enabled; }
        GPUOcclusionCulling* GetGPUOcclusionCulling() const { return m_GPUOcclusionCulling.get(); }
        bool InitGPUOcclusionCulling();

        // Dynamic Diffuse Global Illumination (DDGI / Lumen-Lite Probes)
        bool IsDDGIEnabled() const { return m_DDGIEnabled; }
        void SetDDGIEnabled(bool enabled) { m_DDGIEnabled = enabled; }
        DDGIVolume* GetDDGIVolume() const { return m_DDGIVolume.get(); }
        bool InitDDGIVolume();
        bool InitDDGIVolume(const DDGIVolumeDesc& desc);

        // Temporal Super Resolution (TSR) & Motion Vectors Pass
        bool IsTSREnabled() const { return m_TSREnabled; }
        void SetTSREnabled(bool enabled) { m_TSREnabled = enabled; }
        TemporalSuperResolution* GetTSR() const { return m_TSR.get(); }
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
        bool IsRayTracingEnabled() const { return m_RayTracingEnabled; }
        void SetRayTracingEnabled(bool enabled) { m_RayTracingEnabled = enabled; }

        bool IsRayTracedShadowsEnabled() const { return m_RayTracedShadowsEnabled; }
        void SetRayTracedShadowsEnabled(bool enabled) { m_RayTracedShadowsEnabled = enabled; }
        float GetRayTracedShadowPenumbraAngle() const { return m_RayTracedShadowPenumbraAngle; }
        void SetRayTracedShadowPenumbraAngle(float angle) { m_RayTracedShadowPenumbraAngle = angle; }
        uint32_t GetRayTracedShadowSamples() const { return m_RayTracedShadowSamples; }
        void SetRayTracedShadowSamples(uint32_t samples) { m_RayTracedShadowSamples = samples; }

        bool IsRayTracedReflectionsEnabled() const { return m_RayTracedReflectionsEnabled; }
        void SetRayTracedReflectionsEnabled(bool enabled) { m_RayTracedReflectionsEnabled = enabled; }
        float GetRayTracedReflectionMaxDistance() const { return m_RayTracedReflectionMaxDistance; }
        void SetRayTracedReflectionMaxDistance(float dist) { m_RayTracedReflectionMaxDistance = dist; }
        float GetRayTracedReflectionRoughnessCutoff() const { return m_RayTracedReflectionRoughnessCutoff; }
        void SetRayTracedReflectionRoughnessCutoff(float cutoff) { m_RayTracedReflectionRoughnessCutoff = cutoff; }
        uint32_t GetRayTracedReflectionSamples() const { return m_RayTracedReflectionSamples; }
        void SetRayTracedReflectionSamples(uint32_t samples) { m_RayTracedReflectionSamples = samples; }

        nvrhi::ITexture* GetRayTracedShadowMaskTexture() const { return m_RayTracedShadowMaskTexture.Get(); }
        nvrhi::ITexture* GetRayTracedReflectionsTexture() const { return m_RayTracedReflectionsTexture.Get(); }
        nvrhi::rt::IAccelStruct* GetTLAS() const { return m_TLAS.Get(); }
        nvrhi::IComputePipeline* GetRayTracedShadowsPipeline() const { return m_RayTracedShadowsPipeline.Get(); }
        nvrhi::IComputePipeline* GetRayTracedReflectionsPipeline() const { return m_RayTracedReflectionsPipeline.Get(); }

        nvrhi::rt::IAccelStruct* GetOrCreateBLAS(const Ref<Mesh>& mesh, nvrhi::ICommandList* cl);
        bool BuildSceneTLAS(nvrhi::ICommandList* cl, const std::vector<nvrhi::rt::InstanceDesc>& instances);
        void ForceTLASRebuild() { m_TLASForceRebuild = true; }
        void SetTLASRebuildInterval(uint32_t interval) { m_TLASRebuildInterval = interval; }
        uint32_t GetTLASRebuildInterval() const { return m_TLASRebuildInterval; }
        bool WasTLASRefitted() const { return m_Stats.tlasRefitted; }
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
        bool IsSSSEnabled() const { return m_SSSEnabled; }
        void SetSSSEnabled(bool enabled) { m_SSSEnabled = enabled; }
        float GetSSSRadius() const { return m_SSSRadius; }
        void SetSSSRadius(float radius) { m_SSSRadius = radius; }
        float GetSSSDepthThreshold() const { return m_SSSDepthThreshold; }
        void SetSSSDepthThreshold(float threshold) { m_SSSDepthThreshold = threshold; }
        uint32_t GetSSSSamples() const { return m_SSSSamples; }
        void SetSSSSamples(uint32_t samples) { m_SSSSamples = samples; }

        nvrhi::ITexture* GetSSSTextureX() const { return m_SSSTextureX.Get(); }
        nvrhi::ITexture* GetSSSTextureY() const { return m_SSSTextureY.Get(); }
        nvrhi::IFramebuffer* GetSSSFramebufferX() const { return m_SSSFramebufferX.Get(); }
        nvrhi::IFramebuffer* GetSSSFramebufferY() const { return m_SSSFramebufferY.Get(); }
        nvrhi::IGraphicsPipeline* GetSSSPipeline() const { return m_SSSPipeline ? m_SSSPipeline.Get() : m_SSSPipelineX.Get(); }

        // Selection Highlight & 3D Transform Gizmo Overlays
        void SetSelectedEntities(const std::vector<entt::entity>& entities) { m_SelectedEntities = entities; }
        void ClearSelectedEntities() { m_SelectedEntities.clear(); }
        const std::vector<entt::entity>& GetSelectedEntities() const { return m_SelectedEntities; }
        void SetSelectionOutlineColor(const glm::vec4& color) { m_SelectionOutlineColor = color; }
        const glm::vec4& GetSelectionOutlineColor() const { return m_SelectionOutlineColor; }
        void SetSelectionOutlineWidth(float width) { m_SelectionOutlineWidth = width; }
        float GetSelectionOutlineWidth() const { return m_SelectionOutlineWidth; }

        struct GizmoParams {
            bool Enabled = false;
            glm::vec3 Translation = glm::vec3(0.0f);
            glm::vec3 Rotation = glm::vec3(0.0f);
            uint32_t Mode = 0; // 0: Translate, 1: Rotate, 2: Scale
            uint32_t HoveredType = 0; // GizmoType
            bool IsWorldSpace = true;
        };
        void SetGizmoParams(const GizmoParams& params) { m_GizmoParams = params; }
        const GizmoParams& GetGizmoParams() const { return m_GizmoParams; }

        struct EditorLightParams {
            bool Enabled = true;
            glm::vec3 Direction = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
            glm::vec3 Color = glm::vec3(1.0f, 1.0f, 1.0f);
            float Intensity = 1.2f;
        };
        void SetEditorLight(const EditorLightParams& light) { m_EditorLight = light; }
        const EditorLightParams& GetEditorLight() const { return m_EditorLight; }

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

        void SetEnableEditorOverlays(bool enable) { m_EnableEditorOverlays = enable; }
        bool GetEnableEditorOverlays() const { return m_EnableEditorOverlays; }

        void SetShowGrid(bool show) { m_ShowGrid = show; }
        bool IsShowGrid() const { return m_ShowGrid; }
        void SetGridCellSize(float cellSize) { m_GridCellSize = std::max(0.05f, cellSize); }
        float GetGridCellSize() const { return m_GridCellSize; }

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
        };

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
            glm::vec4 PointLightShadowParams[MAX_SHADOW_POINT_LIGHTS]; // xyz: LightPos, w: Radius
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

        bool m_Initialized = false;
        nvrhi::IDevice* m_Device = nullptr;
        NVRHISceneRenderStats m_Stats;

        NVRHIRenderPath m_RenderPath = NVRHIRenderPath::Forward;
        bool m_ReversedZEnabled = true;
        bool m_SSAOEnabled = true;
        float m_SSAORadius = 0.5f;
        float m_SSAOBias = 0.025f;
        float m_SSAOIntensity = 1.5f;

        nvrhi::BufferHandle m_SceneCB;
        nvrhi::BufferHandle m_ObjectCB;
        nvrhi::BufferHandle m_MaterialCB;
        nvrhi::BufferHandle m_LightArrayCB;

        nvrhi::TextureHandle m_DefaultWhiteTexture;
        nvrhi::TextureHandle m_DefaultFlatNormalTexture;
        nvrhi::TextureHandle m_DefaultBlackTexture;
        nvrhi::SamplerHandle m_DefaultSampler;

        // Image-Based Lighting (Split-Sum IBL)
        nvrhi::TextureHandle m_BRDFLutTexture;
        nvrhi::TextureHandle m_IrradianceTexture;
        nvrhi::TextureHandle m_PrefilterEnvTexture;
        nvrhi::ITexture* m_CurrentBoundIrradiance = nullptr;
        nvrhi::ITexture* m_CurrentBoundPrefilter = nullptr;
        glm::vec3 m_LastIBLSunDir = glm::vec3(0.0f);
        glm::vec3 m_LastIBLSunColor = glm::vec3(0.0f);
        glm::vec3 m_LastIBLAmbient = glm::vec3(0.0f);
        bool m_IBLTexturesInitialized = false;

        void InitIBLResources(nvrhi::ICommandList* cl);
        void UpdateDefaultIBLTextures(nvrhi::ICommandList* cl, const glm::vec3& sunDir, const glm::vec3& sunColor, const glm::vec3& ambientColor, const glm::vec3& skyTint, const glm::vec3& horizonTint);

        nvrhi::TextureHandle m_ShadowDepthTexture;
        nvrhi::FramebufferHandle m_ShadowFramebuffer;
        std::array<nvrhi::FramebufferHandle, CASCADE_COUNT> m_ShadowCascadeFramebuffers;
        nvrhi::TextureHandle m_DefaultShadowTextureArray;
        std::array<glm::mat4, CASCADE_COUNT> m_CascadeLightSpaceMatrices;
        glm::vec4 m_CascadeSplits = { 9.86f, 21.67f, 46.21f, 150.0f };
        bool m_CSMDebugEnabled = false;
        float m_CSMSplitLambda = 0.75f;
        float m_CSMBlendRange = 0.15f;
        float m_CSMMaxDistance = 150.0f;
        nvrhi::TextureHandle m_SpotShadowDepthTexture;
        nvrhi::FramebufferHandle m_SpotShadowFramebuffer;
        nvrhi::TextureHandle m_PointShadowTexture;
        std::array<nvrhi::FramebufferHandle, 6> m_PointShadowFaceFramebuffers;
        nvrhi::SamplerHandle m_ShadowComparisonSampler;

        // Spot Light Shadow Array (Texture2DArray, MAX_SHADOW_SPOT_LIGHTS)
        nvrhi::TextureHandle m_SpotShadowArrayTexture;
        std::array<nvrhi::FramebufferHandle, MAX_SHADOW_SPOT_LIGHTS> m_SpotShadowArrayFramebuffers;

        // Point Light Cubemap Array (TextureCubeArray, MAX_SHADOW_POINT_LIGHTS * 6)
        nvrhi::TextureHandle m_PointShadowArrayTexture;
        std::array<std::array<nvrhi::FramebufferHandle, 6>, MAX_SHADOW_POINT_LIGHTS> m_PointShadowArrayFaceFramebuffers;

        // Dynamic Shadow Map Caching
        std::array<CachedPointShadowState, MAX_SHADOW_POINT_LIGHTS> m_PointShadowCache{};
        std::array<CachedSpotShadowState, MAX_SHADOW_SPOT_LIGHTS> m_SpotShadowCache{};
        size_t m_LastShadowGeometryHash = 0;

        // Forward Rendering Pipeline
        nvrhi::ShaderHandle m_VertexShader;
        nvrhi::ShaderHandle m_PixelShader;
        nvrhi::InputLayoutHandle m_InputLayout;
        nvrhi::BindingLayoutHandle m_BindingLayout;
        nvrhi::GraphicsPipelineDesc m_PipelineDesc;
        nvrhi::GraphicsPipelineHandle m_Pipeline;
        nvrhi::FramebufferInfo m_CurrentFramebufferInfo;

        // Shadow Pipeline
        nvrhi::ShaderHandle m_ShadowVertexShader;
        nvrhi::ShaderHandle m_ShadowMaskedVertexShader;
        nvrhi::ShaderHandle m_ShadowMaskedPixelShader;
        nvrhi::BindingLayoutHandle m_ShadowBindingLayout;
        nvrhi::BindingLayoutHandle m_ShadowMaskedBindingLayout;
        nvrhi::BindingSetHandle m_ShadowBindingSet;
        nvrhi::GraphicsPipelineHandle m_ShadowPipeline;
        nvrhi::GraphicsPipelineHandle m_ShadowMaskedPipeline;
        nvrhi::BufferHandle m_ShadowTransformsBuffer;
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> m_ShadowMaskedBindingSetCache;
        nvrhi::BindingSetHandle GetOrCreateShadowMaskedBindingSet(nvrhi::ITexture* albedoTex);

        // G-Buffer Resources & Pipeline
        uint32_t m_GBufferWidth = 0;
        uint32_t m_GBufferHeight = 0;
        nvrhi::TextureHandle m_GBufferAlbedo;
        nvrhi::TextureHandle m_GBufferNormal;
        nvrhi::TextureHandle m_GBufferMaterial;
        nvrhi::TextureHandle m_GBufferEmissive;
        nvrhi::TextureHandle m_GBufferVelocity;
        nvrhi::TextureHandle m_GBufferDepth;
        nvrhi::FramebufferHandle m_GBufferFramebuffer;
        nvrhi::ShaderHandle m_GBufferVS;
        nvrhi::ShaderHandle m_GBufferPS;
        nvrhi::ShaderHandle m_GBufferFallbackPS;
        nvrhi::BindingLayoutHandle m_GBufferBindingLayout;
        nvrhi::GraphicsPipelineHandle m_GBufferPipeline;
        nvrhi::GraphicsPipelineHandle m_FallbackGBufferPipeline;
        std::unordered_map<MaterialBindingKey, nvrhi::BindingSetHandle, MaterialBindingKeyHash> m_GBufferBindingSetCache;

        // Fullscreen & SSAO Resources & Pipelines
        nvrhi::ShaderHandle m_FullscreenVS;
        nvrhi::TextureHandle m_SSAOTexture;
        nvrhi::FramebufferHandle m_SSAOFramebuffer;
        nvrhi::TextureHandle m_SSAOBlurredTexture;
        nvrhi::FramebufferHandle m_SSAOBlurredFramebuffer;

        nvrhi::ShaderHandle m_SSAO_PS;
        nvrhi::BindingLayoutHandle m_SSAOBindingLayout;
        nvrhi::BindingSetHandle m_SSAOBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSAOPipeline;

        nvrhi::ShaderHandle m_SSAOBlur_PS;
        nvrhi::BindingLayoutHandle m_SSAOBlurBindingLayout;
        nvrhi::BindingSetHandle m_SSAOBlurBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSAOBlurPipeline;
        nvrhi::ITexture* m_CurrentSSAODepthTex = nullptr;
        nvrhi::ITexture* m_CurrentSSAONormalTex = nullptr;

        // Deferred Lighting Pipeline
        nvrhi::ShaderHandle m_DeferredLighting_PS;
        nvrhi::BindingLayoutHandle m_DeferredLightingBindingLayout;
        nvrhi::BindingSetHandle m_DeferredLightingBindingSet;
        nvrhi::GraphicsPipelineHandle m_DeferredLightingPipeline;
        nvrhi::FramebufferInfo m_CurrentDeferredFbInfo;
        nvrhi::ITexture* m_CurrentDeferredLightingDepthTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingAlbedoTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingNormalTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingMatTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingSSAOTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingShadowTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingSpotShadowTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingPointShadowTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingIrradianceTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingPrefilterTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingBRDFLutTex = nullptr;
        nvrhi::ITexture* m_CurrentDeferredLightingRTShadowTex = nullptr;

        // Clustered Light Culling Resources & Pipeline
        bool m_ClusteredCullingEnabled = true;
        nvrhi::BufferHandle m_ClusterCB;
        nvrhi::BufferHandle m_ClusteredPointLightsBuffer;
        nvrhi::BufferHandle m_ClusteredSpotLightsBuffer;
        nvrhi::BufferHandle m_ClusterGridBuffer;
        nvrhi::BufferHandle m_ClusterIndexListBuffer;
        nvrhi::BufferHandle m_ClusterIndexAtomicBuffer;

        nvrhi::ShaderHandle m_ClusterCullingCS;
        nvrhi::BindingLayoutHandle m_ClusterCullingBindingLayout;
        nvrhi::BindingSetHandle m_ClusterCullingBindingSet;
        nvrhi::ComputePipelineHandle m_ClusterCullingPipeline;

        // Post-Processing Pipeline Resources
        bool m_PostProcessingEnabled = false;
        bool m_BloomEnabled = true;
        float m_BloomThreshold = 0.8f;
        float m_BloomIntensity = 0.3f;
        float m_BloomFilterRadius = 1.0f;
        float m_Exposure = 1.0f;
        float m_Gamma = 2.2f;
        ToneMapperType m_ToneMapper = ToneMapperType::ACES;
        float m_VignetteIntensity = 0.0f;
        float m_VignetteSmoothness = 0.5f;
        bool m_FXAAEnabled = true;
        bool m_UseComputeBloom = false;

        uint32_t m_HDRSceneWidth = 0;
        uint32_t m_HDRSceneHeight = 0;
        nvrhi::TextureHandle m_HDRSceneColorTexture;
        nvrhi::TextureHandle m_HDRSceneDepthTexture;
        nvrhi::FramebufferHandle m_HDRSceneFramebuffer;

        std::array<nvrhi::TextureHandle, BLOOM_MIP_COUNT> m_BloomDownTextures;
        std::array<nvrhi::FramebufferHandle, BLOOM_MIP_COUNT> m_BloomDownFramebuffers;
        std::array<nvrhi::TextureHandle, BLOOM_MIP_COUNT> m_BloomUpTextures;
        std::array<nvrhi::FramebufferHandle, BLOOM_MIP_COUNT> m_BloomUpFramebuffers;

        std::array<nvrhi::BindingSetHandle, BLOOM_MIP_COUNT> m_BloomDownBindingSets;
        std::array<nvrhi::BindingSetHandle, BLOOM_MIP_COUNT> m_BloomUpBindingSets;
        nvrhi::BindingSetHandle m_CompositeBindingSet;
        nvrhi::ITexture* m_CachedCompositeResolvedHDR = nullptr;
        nvrhi::ITexture* m_CachedCompositeBloomTex = nullptr;
        nvrhi::ITexture* m_CachedCompositeDepthTex = nullptr;
        nvrhi::ITexture* m_CachedBloomResolvedColor = nullptr;
        nvrhi::BindingSetHandle m_BloomDownComputeBindingSet0Dynamic;
        nvrhi::BindingSetHandle m_BloomDownBindingSet0Dynamic;
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> m_CompositeBindingSetCache;
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> m_BloomDownComputeBindingSet0Cache;
        std::unordered_map<nvrhi::ITexture*, nvrhi::BindingSetHandle> m_BloomDownBindingSet0Cache;

        std::array<nvrhi::BindingSetHandle, BLOOM_MIP_COUNT> m_BloomDownComputeBindingSets;
        std::array<nvrhi::BindingSetHandle, BLOOM_MIP_COUNT> m_BloomUpComputeBindingSets;

        nvrhi::BufferHandle m_BloomDownsampleCB;
        nvrhi::BufferHandle m_BloomUpsampleCB;
        nvrhi::BufferHandle m_CompositeCB;

        nvrhi::ShaderHandle m_PostProcessVS;
        nvrhi::ShaderHandle m_BloomDownsamplePS;
        nvrhi::ShaderHandle m_BloomUpsamplePS;
        nvrhi::ShaderHandle m_CompositePS;
        nvrhi::ShaderHandle m_BloomDownsampleCS;
        nvrhi::ShaderHandle m_BloomUpsampleCS;

        nvrhi::BindingLayoutHandle m_BloomDownsampleBindingLayout;
        nvrhi::BindingLayoutHandle m_BloomUpsampleBindingLayout;
        nvrhi::BindingLayoutHandle m_CompositeBindingLayout;
        nvrhi::GraphicsPipelineHandle m_BloomDownsamplePipeline;
        nvrhi::GraphicsPipelineHandle m_BloomUpsamplePipeline;
        nvrhi::GraphicsPipelineHandle m_CompositePipeline;

        nvrhi::BindingLayoutHandle m_BloomDownsampleComputeBindingLayout;
        nvrhi::BindingLayoutHandle m_BloomUpsampleComputeBindingLayout;
        nvrhi::ComputePipelineHandle m_BloomDownsampleComputePipeline;
        nvrhi::ComputePipelineHandle m_BloomUpsampleComputePipeline;

        // Active Viewport & Temporal Context Tracking
        NVRHIViewport* m_ActiveViewport = nullptr;
        mutable ViewportTemporalContext m_DefaultTemporalContext;

        // TAA Pipeline Resources
        bool m_TAAEnabled = false;
        float m_TAAFeedbackFactor = 0.92f;
        float m_TAAVarianceGamma = 1.25f;
        float m_TAASharpenStrength = 0.20f;

        nvrhi::BufferHandle m_TAACB;
        nvrhi::ShaderHandle m_TAAVS;
        nvrhi::ShaderHandle m_TAAPS;
        nvrhi::BindingLayoutHandle m_TAABindingLayout;
        nvrhi::GraphicsPipelineHandle m_TAAPipeline;
        nvrhi::SamplerHandle m_PointClampSampler;

        bool InitTAAPipelines();
        bool CreateTAAResources(uint32_t width, uint32_t height);
        void DestroyTAAResources();
        std::string LoadTAASource();
        static float Halton(uint32_t index, uint32_t base);

        // Depth of Field (DoF) Pipeline Resources
        bool m_DepthOfFieldEnabled = false;
        float m_DoFFocusDistance = 10.0f;
        float m_DoFFocusRange = 5.0f;
        float m_DoFBokehRadius = 6.0f;
        float m_DoFAperture = 2.8f;
        float m_DoFFocalLength = 50.0f;

        nvrhi::BufferHandle m_DoFCB;
        nvrhi::ShaderHandle m_DoF_VS;
        nvrhi::ShaderHandle m_DoF_PS;
        nvrhi::BindingLayoutHandle m_DoFBindingLayout;
        nvrhi::BindingSetHandle m_DoFBindingSet;
        nvrhi::GraphicsPipelineHandle m_DoFPipeline;
        nvrhi::TextureHandle m_DoFTexture;
        nvrhi::FramebufferHandle m_DoFFramebuffer;
        nvrhi::ITexture* m_DoFCachedInput = nullptr;

        bool InitDepthOfFieldPipelines();
        bool CreateDepthOfFieldResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor);
        void DestroyDepthOfFieldResources();
        std::string LoadDepthOfFieldSource();

        // Motion Blur Pipeline Resources
        bool m_MotionBlurEnabled = false;
        float m_MotionBlurIntensity = 1.0f;
        int m_MotionBlurSampleCount = 8;
        float m_MotionBlurMaxVelocity = 40.0f;

        nvrhi::BufferHandle m_MotionBlurCB;
        nvrhi::ShaderHandle m_MotionBlur_VS;
        nvrhi::ShaderHandle m_MotionBlur_PS;
        nvrhi::BindingLayoutHandle m_MotionBlurBindingLayout;
        nvrhi::BindingSetHandle m_MotionBlurBindingSet;
        nvrhi::GraphicsPipelineHandle m_MotionBlurPipeline;
        nvrhi::TextureHandle m_MotionBlurTexture;
        nvrhi::FramebufferHandle m_MotionBlurFramebuffer;
        nvrhi::ITexture* m_MotionBlurCachedInput = nullptr;

        bool InitMotionBlurPipelines();
        bool CreateMotionBlurResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor);
        void DestroyMotionBlurResources();
        std::string LoadMotionBlurSource();

        // SSR & SSGI Pipeline Resources
        bool m_SSREnabled = false;
        float m_SSRMaxDistance = 30.0f;
        float m_SSRThickness = 0.5f;
        float m_SSRMaxRoughness = 0.8f;
        float m_SSRIntensity = 1.0f;
        uint32_t m_SSRMaxSteps = 40;
        uint32_t m_SSRBinarySteps = 6;

        bool m_SSGIEnabled = false;
        float m_SSGIRadius = 2.0f;
        float m_SSGIBias = 0.05f;
        float m_SSGIIntensity = 1.0f;
        uint32_t m_SSGISteps = 8;
        uint32_t m_SSGIRays = 8;

        nvrhi::TextureHandle m_DeferredLitTexture;
        nvrhi::FramebufferHandle m_DeferredLitFramebuffer;

        nvrhi::BufferHandle m_SSRCB;
        nvrhi::TextureHandle m_SSRTexture;
        nvrhi::FramebufferHandle m_SSRFramebuffer;
        nvrhi::TextureHandle m_SSRBlurredTexture;
        nvrhi::FramebufferHandle m_SSRBlurredFramebuffer;
        nvrhi::ShaderHandle m_SSR_VS;
        nvrhi::ShaderHandle m_SSR_PS;
        nvrhi::BindingLayoutHandle m_SSRBindingLayout;
        nvrhi::BindingSetHandle m_SSRBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSRPipeline;
        nvrhi::ShaderHandle m_SSRBlur_PS;
        nvrhi::BindingLayoutHandle m_SSRBlurBindingLayout;
        nvrhi::BindingSetHandle m_SSRBlurBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSRBlurPipeline;
        nvrhi::ITexture* m_CurrentSSRDepthTex = nullptr;
        nvrhi::ITexture* m_CurrentSSRNormalTex = nullptr;
        nvrhi::ITexture* m_CurrentSSRMaterialTex = nullptr;
        nvrhi::ITexture* m_CurrentSSRLitTex = nullptr;
        nvrhi::ITexture* m_CurrentSSRRTReflTex = nullptr;

        nvrhi::BufferHandle m_SSGICB;
        nvrhi::TextureHandle m_SSGITexture;
        nvrhi::FramebufferHandle m_SSGIFramebuffer;
        nvrhi::TextureHandle m_SSGIBlurredTexture;
        nvrhi::FramebufferHandle m_SSGIBlurredFramebuffer;
        nvrhi::ShaderHandle m_SSGI_VS;
        nvrhi::ShaderHandle m_SSGI_PS;
        nvrhi::BindingLayoutHandle m_SSGIBindingLayout;
        nvrhi::BindingSetHandle m_SSGIBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSGIPipeline;
        nvrhi::ShaderHandle m_SSGIBlur_PS;
        nvrhi::BindingLayoutHandle m_SSGIBlurBindingLayout;
        nvrhi::BindingSetHandle m_SSGIBlurBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSGIBlurPipeline;
        nvrhi::ITexture* m_CurrentSSGIDepthTex = nullptr;
        nvrhi::ITexture* m_CurrentSSGINormalTex = nullptr;
        nvrhi::ITexture* m_CurrentSSGILitTex = nullptr;

        nvrhi::BufferHandle m_SSRCombineCB;
        nvrhi::ShaderHandle m_SSRCombine_PS;
        nvrhi::BindingLayoutHandle m_SSRCombineBindingLayout;
        nvrhi::BindingSetHandle m_SSRCombineBindingSet;
        nvrhi::GraphicsPipelineHandle m_SSRCombinePipeline;
        nvrhi::ITexture* m_CachedSSRCombineDeferredLitTex = nullptr;
        nvrhi::ITexture* m_CachedSSRCombineSSRTex = nullptr;
        nvrhi::ITexture* m_CachedSSRCombineSSGITex = nullptr;
        nvrhi::ITexture* m_CachedSSRCombineAlbedoTex = nullptr;
        nvrhi::ITexture* m_CachedSSRCombineRTReflectionsTex = nullptr;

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
        bool m_ProceduralSkyEnabled = true;
        nvrhi::BufferHandle m_ProceduralSkyCB;
        nvrhi::ShaderHandle m_ProceduralSky_VS;
        nvrhi::ShaderHandle m_ProceduralSky_PS;
        nvrhi::BindingLayoutHandle m_ProceduralSkyBindingLayout;
        nvrhi::BindingSetHandle m_ProceduralSkyBindingSet;
        nvrhi::BindingSetHandle m_ForwardProceduralSkyBindingSet;
        nvrhi::GraphicsPipelineHandle m_ProceduralSkyPipeline;
        nvrhi::FramebufferInfo m_CurrentProceduralSkyFbInfo;
        nvrhi::ITexture* m_CurrentSkyDepthTex = nullptr;
        nvrhi::ITexture* m_CurrentForwardSkyDepthTex = nullptr;

        bool InitProceduralSkyPipelines();
        std::string LoadProceduralSkySource();

        // Volumetric Fog & God Rays Resources
        bool m_VolumetricFogEnabled = false;
        float m_VolumetricFogDensity = 0.04f;
        float m_VolumetricFogHeightFalloff = 0.05f;
        float m_VolumetricFogGroundHeight = 0.0f;
        float m_VolumetricFogScattering = 0.65f;
        float m_VolumetricFogAnisotropy = 0.72f;
        float m_VolumetricFogMaxDistance = 120.0f;
        uint32_t m_VolumetricFogSteps = 32;

        nvrhi::BufferHandle m_VolumetricFogCB;
        nvrhi::TextureHandle m_VolumetricFogTexture;
        nvrhi::FramebufferHandle m_VolumetricFogFramebuffer;
        nvrhi::TextureHandle m_VolumetricFogBlurredTexture;
        nvrhi::FramebufferHandle m_VolumetricFogBlurredFramebuffer;
        nvrhi::ShaderHandle m_VolumetricFog_VS;
        nvrhi::ShaderHandle m_VolumetricFog_PS;
        nvrhi::ShaderHandle m_VolumetricFogBlur_PS;
        nvrhi::ShaderHandle m_VolumetricFogCombine_PS;

        nvrhi::BindingLayoutHandle m_VolumetricFogBindingLayout;
        nvrhi::BindingSetHandle m_VolumetricFogBindingSet;
        nvrhi::GraphicsPipelineHandle m_VolumetricFogPipeline;
        nvrhi::FramebufferInfo m_CurrentVolumetricFogFbInfo;

        nvrhi::BindingLayoutHandle m_VolumetricFogBlurBindingLayout;
        nvrhi::BindingSetHandle m_VolumetricFogBlurBindingSet;
        nvrhi::GraphicsPipelineHandle m_VolumetricFogBlurPipeline;
        nvrhi::FramebufferInfo m_CurrentVolumetricFogBlurFbInfo;

        nvrhi::BindingLayoutHandle m_VolumetricFogCombineBindingLayout;
        nvrhi::BindingSetHandle m_VolumetricFogCombineBindingSet;
        nvrhi::GraphicsPipelineHandle m_VolumetricFogCombinePipeline;
        nvrhi::FramebufferInfo m_CurrentVolumetricFogCombineFbInfo;
        nvrhi::ITexture* m_CurrentFogDepthTex = nullptr;
        nvrhi::ITexture* m_CurrentFogShadowTex = nullptr;

        bool InitVolumetricFogPipelines();
        bool CreateVolumetricFogResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFb = nullptr);
        void DestroyVolumetricFogResources();
        std::string LoadVolumetricFogSource();

        // GPU-Driven Rendering & Frustum / Hi-Z Occlusion Culling Resources
        bool m_GPUDrivenRenderingEnabled = true;
        bool m_FrustumCullingEnabled = true;
        bool m_HiZOcclusionCullingEnabled = true;

        nvrhi::BufferHandle m_CullingCB;
        nvrhi::BufferHandle m_HiZCB;
        nvrhi::BufferHandle m_InstanceBuffer;
        nvrhi::BufferHandle m_GPUMaterialBuffer;
        nvrhi::BufferHandle m_CulledDrawArgsUAVBuffer;
        nvrhi::BufferHandle m_IndirectDrawArgsBuffer;
        nvrhi::BufferHandle m_CompactedDrawArgsBuffer;
        nvrhi::BufferHandle m_IndirectDrawCountBuffer;
        std::vector<GBufferIndirectBatch> m_GBufferBatches;
        nvrhi::TimerQueryHandle m_GpuFrameTimerQueries[2];
        uint32_t m_CurrentTimerIdx = 0;

        nvrhi::ShaderHandle m_HiZDownsampleCS;
        nvrhi::ShaderHandle m_InstanceCullingCS;

        nvrhi::BindingLayoutHandle m_HiZBindingLayout;
        nvrhi::BindingLayoutHandle m_InstanceCullingBindingLayout;
        nvrhi::ComputePipelineHandle m_HiZPipeline;
        nvrhi::ComputePipelineHandle m_InstanceCullingPipeline;
        nvrhi::SamplerHandle m_HiZPointSampler;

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
        bool m_MeshletRenderingEnabled = true;
        bool m_MeshletConeCullingEnabled = true;
        bool m_MeshletDistanceLODEnabled = true;
        bool m_MeshletHiZCullingEnabled = true;
        float m_MeshletLODDistanceBias = 1.0f;
        float m_MeshletMaxDrawDistance = 1000.0f;
        uint32_t m_AllocatedMeshletCapacity = 0;

        nvrhi::BufferHandle m_MeshletCullCB;
        nvrhi::BufferHandle m_MeshletBuffer;
        nvrhi::BufferHandle m_MeshletDrawArgsBuffer;
        nvrhi::BufferHandle m_MeshletCompactedBuffer;
        nvrhi::BufferHandle m_MeshletStatsBuffer;

        nvrhi::ShaderHandle m_MeshletCullCS;
        nvrhi::BindingLayoutHandle m_MeshletCullBindingLayout;
        nvrhi::ComputePipelineHandle m_MeshletCullPipeline;

        std::string LoadMeshletCullSource();

        // Hardware Mesh Shading Pipeline & Bindless Resources
        bool m_MeshShaderRenderingEnabled = true;
        bool m_BindlessRenderingEnabled = true;
        nvrhi::MeshletPipelineHandle m_MeshletDeferredPipeline;
        nvrhi::BindingLayoutHandle m_MeshShaderConstantsBindingLayout;
        nvrhi::BindingSetHandle m_MeshShaderConstantsBindingSet;
        nvrhi::BufferHandle m_MeshShaderCB;

        // Virtual Shadow Maps (VSM) / Clipmaps
        bool m_VSMEnabled = true;
        std::unique_ptr<VirtualShadowMap> m_VirtualShadowMap;

        // GPU Two-Pass Occlusion Culling (Nanite-Style)
        bool m_TwoPassOcclusionCullingEnabled = true;
        std::unique_ptr<GPUOcclusionCulling> m_GPUOcclusionCulling;

        // Dynamic Diffuse Global Illumination (DDGI / Lumen-Lite Probes)
        bool m_DDGIEnabled = true;
        std::unique_ptr<DDGIVolume> m_DDGIVolume;

        // Temporal Super Resolution (TSR) & Motion Vectors Pass
        bool m_TSREnabled = false;
        std::unique_ptr<TemporalSuperResolution> m_TSR;

        // GPU Particle & VFX System Resources
        bool m_GPUParticlesEnabled = true;
        bool m_ParticleDepthCollisionEnabled = true;
        uint32_t m_MaxGPUParticles = 100000;
        float m_ParticleSoftDistance = 0.35f;
        bool m_ParticlesInitialized = false;

        nvrhi::BufferHandle m_ParticleBuffer;
        nvrhi::BufferHandle m_ParticleSimulationCB;
        nvrhi::BufferHandle m_ParticleRenderCB;

        nvrhi::ShaderHandle m_ParticleSimulateCS;
        nvrhi::ShaderHandle m_ParticleRenderVS;
        nvrhi::ShaderHandle m_ParticleRenderPS;

        nvrhi::BindingLayoutHandle m_ParticleSimulateBindingLayout;
        nvrhi::BindingSetHandle m_ParticleSimulateBindingSet;
        nvrhi::ComputePipelineHandle m_ParticleSimulatePipeline;

        nvrhi::BindingLayoutHandle m_ParticleRenderBindingLayout;
        nvrhi::BindingSetHandle m_ParticleRenderBindingSet;
        nvrhi::ITexture* m_ParticleCachedSimDepth = nullptr;
        nvrhi::ITexture* m_ParticleCachedRenderDepth = nullptr;
        nvrhi::GraphicsPipelineHandle m_ParticleRenderPipeline;
        nvrhi::FramebufferInfo m_CurrentParticleRenderFbInfo;

        bool InitParticlePipelines();
        bool CreateParticleResources();
        void DestroyParticleResources();
        std::string LoadParticleSimulateSource();
        std::string LoadParticleRenderSource();

        std::unordered_map<uint64_t, MeshGeometryGPU> m_GeometryCache;
        std::unordered_map<uint64_t, uint64_t> m_GeometryRevisions;
        std::unordered_map<uint64_t, nvrhi::TextureHandle> m_TextureCache;
        std::unordered_map<uint64_t, uint64_t> m_TextureRevisions;
        std::unordered_map<MaterialBindingKey, nvrhi::BindingSetHandle, MaterialBindingKeyHash> m_BindingSetCache;
        Ref<Mesh> m_DefaultCubeMesh;

        // Deferred Decal Resources & Pipelines
        bool m_DeferredDecalsEnabled = true;
        uint32_t m_ActiveDecalCount = 0;

        nvrhi::FramebufferHandle m_DecalFramebuffer;
        nvrhi::BufferHandle m_DecalCB;
        nvrhi::ShaderHandle m_DecalVS;
        nvrhi::ShaderHandle m_DecalPS;
        nvrhi::BindingLayoutHandle m_DecalBindingLayout;
        std::array<nvrhi::GraphicsPipelineHandle, 5> m_DecalPipelines;
        std::unordered_map<DecalBindingKey, nvrhi::BindingSetHandle, DecalBindingKeyHash> m_DecalBindingSetCache;

        bool InitDecalPipelines();
        bool CreateDecalResources(uint32_t width, uint32_t height);
        void DestroyDecalResources();
        std::string LoadDecalSource();
        void RenderDeferredDecals(nvrhi::ICommandList* cl, const std::shared_ptr<Scene>& scene, const glm::mat4& view, const glm::mat4& proj, const glm::vec3& camPos);

        // Forward Emissive & Translucent Pass (Pass 4.5 - Additive/Alpha-Blended HDR overlays & portals)
        nvrhi::ShaderHandle m_EmissiveForwardPS;
        nvrhi::ShaderHandle m_TranslucentForwardPS;
        nvrhi::GraphicsPipelineHandle m_EmissiveForwardPipeline;
        nvrhi::GraphicsPipelineHandle m_TranslucentForwardPipeline;
        nvrhi::GraphicsPipelineHandle m_AdditiveForwardPipeline;
        nvrhi::FramebufferInfo m_CurrentEmissiveForwardFbInfo;
        nvrhi::FramebufferHandle m_EmissiveForwardFramebuffer;
        void RenderForwardEmissivePass(nvrhi::ICommandList* cl, const std::shared_ptr<Scene>& scene, nvrhi::IFramebuffer* lightingFb, const glm::mat4& view, const glm::mat4& proj, uint32_t width, uint32_t height);

        // Volumetric Clouds & Day/Night Cycle Resources & State
        bool m_VolumetricCloudsEnabled = true;
        bool m_HasActiveClouds = false;
        float m_CloudCoverage = 0.45f;
        float m_CloudDensity = 0.02f;
        float m_CloudHeightMin = 1500.0f;
        float m_CloudHeightMax = 4000.0f;
        glm::vec3 m_CloudWind = { 1.0f, 0.0f, 0.5f };
        float m_CloudWindSpeed = 25.0f;
        float m_CloudAbsorption = 0.0035f;
        float m_CloudScattering = 0.005f;
        float m_CloudAnisotropy = 0.7f;
        float m_CloudDetailStrength = 0.35f;
        float m_CloudDetailScale = 0.0005f;
        uint32_t m_CloudRaySteps = 48;
        uint32_t m_CloudLightSteps = 6;
        float m_CloudSilverLining = 0.8f;
        float m_CloudMultiScattering = 0.5f;
        glm::vec3 m_CloudBaseColor = { 1.0f, 1.0f, 1.0f };

        bool m_DayNightCycleEnabled = true;
        float m_TimeOfDay = 12.0f;
        float m_DayDuration = 120.0f;
        float m_DayNightStarsVisibility = 0.0f;

        nvrhi::TextureHandle m_VolumetricCloudsTexture;
        nvrhi::FramebufferHandle m_VolumetricCloudsFramebuffer;
        nvrhi::BufferHandle m_VolumetricCloudsCB;
        nvrhi::ShaderHandle m_VolumetricClouds_VS;
        nvrhi::ShaderHandle m_VolumetricClouds_PS;
        nvrhi::ShaderHandle m_VolumetricCloudsCombine_PS;

        nvrhi::BindingLayoutHandle m_VolumetricCloudsBindingLayout;
        nvrhi::BindingSetHandle m_VolumetricCloudsBindingSet;
        nvrhi::GraphicsPipelineHandle m_VolumetricCloudsPipeline;
        nvrhi::FramebufferInfo m_CurrentVolumetricCloudsFbInfo;

        nvrhi::BindingLayoutHandle m_VolumetricCloudsCombineBindingLayout;
        nvrhi::BindingSetHandle m_VolumetricCloudsCombineBindingSet;
        nvrhi::GraphicsPipelineHandle m_VolumetricCloudsCombinePipeline;
        nvrhi::FramebufferInfo m_CurrentVolumetricCloudsCombineFbInfo;
        nvrhi::ITexture* m_CurrentCloudsDepthTex = nullptr;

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

        float m_TotalTime = 0.0f;

        // Hardware Ray Tracing Acceleration Structures, Resources & Pipelines
        bool m_RayTracingEnabled = true;
        bool m_RayTracedShadowsEnabled = true;
        bool m_RayTracedReflectionsEnabled = true;
        float m_RayTracedShadowPenumbraAngle = 1.5f;
        uint32_t m_RayTracedShadowSamples = 4;
        float m_RayTracedReflectionMaxDistance = 100.0f;
        float m_RayTracedReflectionRoughnessCutoff = 0.6f;
        uint32_t m_RayTracedReflectionSamples = 1;

        struct TLASInstanceRecord {
            nvrhi::rt::IAccelStruct* blas = nullptr;
            uint32_t instanceID = 0;
            uint32_t instanceMask = 0;
            nvrhi::rt::InstanceFlags flags = nvrhi::rt::InstanceFlags::None;
        };

        std::unordered_map<uint64_t, nvrhi::rt::AccelStructHandle> m_BLASCache;
        nvrhi::rt::AccelStructHandle m_TLAS;
        size_t m_TLASAllocatedCapacity = 0;
        bool m_TLASBuilt = false;
        bool m_TLASForceRebuild = false;
        uint32_t m_TLASFramesSinceRebuild = 0;
        uint32_t m_TLASRebuildInterval = 64;
        std::vector<TLASInstanceRecord> m_PrevTLASInstances;

        nvrhi::TextureHandle m_RayTracedShadowMaskTexture;
        nvrhi::TextureHandle m_RayTracedReflectionsTexture;

        nvrhi::BufferHandle m_RayTracingShadowCB;
        nvrhi::BufferHandle m_RayTracingReflectionCB;

        nvrhi::ShaderHandle m_RayTracedShadowsCS;
        nvrhi::ShaderHandle m_RayTracedReflectionsCS;

        nvrhi::BindingLayoutHandle m_RayTracedShadowsBindingLayout;
        nvrhi::BindingSetHandle m_RayTracedShadowsBindingSet;
        nvrhi::ComputePipelineHandle m_RayTracedShadowsPipeline;

        nvrhi::BindingLayoutHandle m_RayTracedReflectionsBindingLayout;
        nvrhi::BindingSetHandle m_RayTracedReflectionsBindingSet;
        nvrhi::ComputePipelineHandle m_RayTracedReflectionsPipeline;
        nvrhi::ITexture* m_CurrentRayTracedReflectionsLitTex = nullptr;
        nvrhi::ITexture* m_CurrentRayTracedReflectionsSkyboxTex = nullptr;

        bool InitRayTracingPipelines();
        bool CreateRayTracingResources(uint32_t width, uint32_t height);
        void DestroyRayTracingResources();
        std::string LoadRayTracingSource();

        // Screen-Space Subsurface Scattering (SSSS) Resources
        bool m_SSSEnabled = true;
        float m_SSSRadius = 1.2f;
        float m_SSSDepthThreshold = 5.0f;
        uint32_t m_SSSSamples = 11;

        nvrhi::ShaderHandle m_SSS_VS;
        nvrhi::ShaderHandle m_SSS_PS;
        nvrhi::BindingLayoutHandle m_SSSBindingLayout;
        nvrhi::GraphicsPipelineHandle m_SSSPipeline;
        nvrhi::GraphicsPipelineHandle m_SSSPipelineX;
        nvrhi::BufferHandle m_SSSCB;
        nvrhi::TextureHandle m_SSSTextureX;
        nvrhi::TextureHandle m_SSSTextureY;
        nvrhi::FramebufferHandle m_SSSFramebufferX;
        nvrhi::FramebufferHandle m_SSSFramebufferY;
        nvrhi::BindingSetHandle m_SSSBindingSetX;
        nvrhi::BindingSetHandle m_SSSBindingSetY;
        nvrhi::ITexture* m_SSSCachedLitTex = nullptr;
        nvrhi::ITexture* m_SSSCachedEmissiveTex = nullptr;
        nvrhi::FramebufferInfo m_CurrentSSSFbInfo;

        // Selection Highlight & 3D Transform Gizmo GPU Resources
        std::vector<entt::entity> m_SelectedEntities;
        glm::vec4 m_SelectionOutlineColor = glm::vec4(1.0f, 0.58f, 0.05f, 1.0f);
        float m_SelectionOutlineWidth = 2.5f;
        bool m_EnableEditorOverlays = true;
        bool m_ShowGrid = false;
        float m_GridCellSize = 1.0f;
        GizmoParams m_GizmoParams;
        EditorLightParams m_EditorLight;

        Ref<Mesh> m_GizmoCylinderMesh;
        Ref<Mesh> m_GizmoConeMesh;
        Ref<Mesh> m_GizmoCubeMesh;
        Ref<Mesh> m_GizmoTorusMesh;
        Ref<Mesh> m_CameraVisualizerMesh;
        bool m_CameraVisualizerFromGLB = false;

        nvrhi::TextureHandle m_SelectionMaskTexture;
        nvrhi::TextureHandle m_SelectionMaskDepth;
        nvrhi::FramebufferHandle m_SelectionMaskFramebuffer;

        nvrhi::BufferHandle m_SelectionSilhouetteCB;
        nvrhi::BufferHandle m_SelectionOutlineCB;
        nvrhi::BufferHandle m_GizmoCB;
        nvrhi::BufferHandle m_EditorGridCB;

        nvrhi::ShaderHandle m_SelectionSilhouette_VS;
        nvrhi::ShaderHandle m_SelectionSilhouette_PS;
        nvrhi::ShaderHandle m_SelectionOutline_VS;
        nvrhi::ShaderHandle m_SelectionOutline_PS;
        nvrhi::ShaderHandle m_Gizmo_VS;
        nvrhi::ShaderHandle m_Gizmo_PS;
        nvrhi::ShaderHandle m_EditorGrid_PS;

        nvrhi::BindingLayoutHandle m_SelectionSilhouetteBindingLayout;
        nvrhi::BindingSetHandle m_SelectionSilhouetteBindingSet;
        nvrhi::GraphicsPipelineHandle m_SelectionSilhouettePipeline;

        nvrhi::BindingLayoutHandle m_SelectionOutlineBindingLayout;
        nvrhi::BindingSetHandle m_SelectionOutlineBindingSet;
        nvrhi::GraphicsPipelineHandle m_SelectionOutlinePipeline;

        nvrhi::BindingLayoutHandle m_GizmoBindingLayout;
        nvrhi::BindingSetHandle m_GizmoBindingSet;
        nvrhi::GraphicsPipelineHandle m_GizmoSolidPipeline;
        nvrhi::GraphicsPipelineHandle m_GizmoXRayPipeline;

        nvrhi::BindingLayoutHandle m_EditorGridBindingLayout;
        nvrhi::BindingSetHandle m_EditorGridBindingSet;
        nvrhi::GraphicsPipelineHandle m_EditorGridPipeline;

        nvrhi::FramebufferHandle m_GizmoFramebuffer;
        nvrhi::FramebufferInfo m_CurrentOverlayFbInfo;
        nvrhi::FramebufferInfo m_CurrentGizmoFbInfo;
    };

}
