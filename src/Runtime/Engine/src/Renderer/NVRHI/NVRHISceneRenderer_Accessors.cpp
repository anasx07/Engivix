#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"

namespace Engivix {
    bool NVRHISceneRenderer::IsInitialized() const { return m_Impl->Initialized; }
    NVRHIViewport* NVRHISceneRenderer::GetActiveViewport() const { return m_Impl->ActiveViewport; }
    const NVRHISceneRenderStats& NVRHISceneRenderer::GetStats() const { return m_Impl->Stats; }
    NVRHIRenderPath NVRHISceneRenderer::GetRenderPath() const { return m_Impl->RenderPath; }
    void NVRHISceneRenderer::SetRenderPath(NVRHIRenderPath path)  { m_Impl->RenderPath = path; }
    bool NVRHISceneRenderer::IsSSAOEnabled() const { return m_Impl->SSAOEnabled; }
    void NVRHISceneRenderer::SetSSAOEnabled(bool enabled)  { m_Impl->SSAOEnabled = enabled; }
    void NVRHISceneRenderer::SetSSAORadius(float radius)  { m_Impl->SSAORadius = radius; }
    void NVRHISceneRenderer::SetSSAOBias(float bias)  { m_Impl->SSAOBias = bias; }
    void NVRHISceneRenderer::SetSSAOIntensity(float intensity)  { m_Impl->SSAOIntensity = intensity; }
    nvrhi::ITexture* NVRHISceneRenderer::GetGBufferAlbedo() const { return m_Impl->GBufferAlbedo.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetGBufferNormal() const { return m_Impl->GBufferNormal.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetGBufferMaterial() const { return m_Impl->GBufferMaterial.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetGBufferEmissive() const { return m_Impl->GBufferEmissive.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetGBufferDepth() const { return m_Impl->GBufferDepth.Get(); }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetGBufferFramebuffer() const { return m_Impl->GBufferFramebuffer.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetGBufferPipeline() const { return m_Impl->GBufferPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetFallbackGBufferPipeline() const { return m_Impl->FallbackGBufferPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetMainPipeline() const { return m_Impl->Pipeline.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSAOTexture() const { return m_Impl->SSAOTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSAOBlurredTexture() const { return m_Impl->SSAOBlurredTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetShadowDepthTexture() const { return m_Impl->ShadowSubsystem.ShadowDepthTexture.Get(); }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetShadowFramebuffer() const { return m_Impl->ShadowSubsystem.ShadowFramebuffer.Get(); }
    const std::array<glm::mat4, 4>& NVRHISceneRenderer::GetCascadeLightSpaceMatrices() const { return m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices; }
    const glm::vec4& NVRHISceneRenderer::GetCascadeSplits() const { return m_Impl->ShadowSubsystem.CascadeSplits; }
    bool NVRHISceneRenderer::IsCSMDebugEnabled() const { return m_Impl->ShadowSubsystem.CSMDebugEnabled; }
    void NVRHISceneRenderer::SetCSMDebugEnabled(bool debug)  { m_Impl->ShadowSubsystem.CSMDebugEnabled = debug; }
    float NVRHISceneRenderer::GetCSMSplitLambda() const { return m_Impl->ShadowSubsystem.CSMSplitLambda; }
    void NVRHISceneRenderer::SetCSMSplitLambda(float lambda)  { m_Impl->ShadowSubsystem.CSMSplitLambda = lambda; }
    float NVRHISceneRenderer::GetCSMBlendRange() const { return m_Impl->ShadowSubsystem.CSMBlendRange; }
    void NVRHISceneRenderer::SetCSMBlendRange(float blend)  { m_Impl->ShadowSubsystem.CSMBlendRange = blend; }
    float NVRHISceneRenderer::GetCSMMaxDistance() const { return m_Impl->ShadowSubsystem.CSMMaxDistance; }
    void NVRHISceneRenderer::SetCSMMaxDistance(float dist)  { m_Impl->ShadowSubsystem.CSMMaxDistance = dist; }
    nvrhi::ITexture* NVRHISceneRenderer::GetSpotShadowDepthTexture() const { return nullptr; }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetSpotShadowFramebuffer() const { return nullptr; }
    nvrhi::ITexture* NVRHISceneRenderer::GetSpotShadowArrayTexture() const { return nullptr; }
    nvrhi::ITexture* NVRHISceneRenderer::GetPointShadowTexture() const { return nullptr; }
    nvrhi::ITexture* NVRHISceneRenderer::GetPointShadowArrayTexture() const { return nullptr; }
    uint32_t NVRHISceneRenderer::GetCachedShadowsUsed() const { return m_Impl->Stats.cachedShadowsUsed; }
    uint32_t NVRHISceneRenderer::GetShadowDrawCalls() const { return m_Impl->Stats.shadowDrawCalls; }
    uint32_t NVRHISceneRenderer::GetShadowCulledInstances() const { return m_Impl->Stats.shadowCulledInstances; }
    uint32_t NVRHISceneRenderer::GetShadowTotalInstances() const { return m_Impl->Stats.shadowTotalInstances; }
    nvrhi::IBuffer* NVRHISceneRenderer::GetShadowTransformsBuffer() const { return m_Impl->ShadowSubsystem.ShadowTransformsBuffer.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetBRDFLutTexture() const { return m_Impl->BRDFLutTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetIrradianceTexture() const { return m_Impl->IrradianceTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetPrefilterEnvTexture() const { return m_Impl->PrefilterEnvTexture.Get(); }
    bool NVRHISceneRenderer::IsIBLInitialized() const { return m_Impl->IBLTexturesInitialized; }
    bool NVRHISceneRenderer::IsReversedZEnabled() const { return m_Impl->ReversedZEnabled; }
    void NVRHISceneRenderer::SetReversedZEnabled(bool enabled)  { m_Impl->ReversedZEnabled = enabled; }
    bool NVRHISceneRenderer::IsClusteredCullingEnabled() const { return m_Impl->ClusteredCullingEnabled; }
    void NVRHISceneRenderer::SetClusteredCullingEnabled(bool enabled)  { m_Impl->ClusteredCullingEnabled = enabled; }
    nvrhi::IBuffer* NVRHISceneRenderer::GetClusterGridBuffer() const { return m_Impl->ClusterGridBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetClusterIndexListBuffer() const { return m_Impl->ClusterIndexListBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetClusteredPointLightsBuffer() const { return m_Impl->ClusteredPointLightsBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetClusteredSpotLightsBuffer() const { return m_Impl->ClusteredSpotLightsBuffer.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetClusterCullingPipeline() const { return m_Impl->ClusterCullingPipeline.Get(); }
    bool NVRHISceneRenderer::IsPostProcessingEnabled() const { return m_Impl->PostProcessingEnabled; }
    void NVRHISceneRenderer::SetPostProcessingEnabled(bool enabled)  { m_Impl->PostProcessingEnabled = enabled; }
    bool NVRHISceneRenderer::IsBloomEnabled() const { return m_Impl->BloomEnabled; }
    void NVRHISceneRenderer::SetBloomEnabled(bool enabled)  { m_Impl->BloomEnabled = enabled; }
    float NVRHISceneRenderer::GetBloomThreshold() const { return m_Impl->BloomThreshold; }
    void NVRHISceneRenderer::SetBloomThreshold(float threshold)  { m_Impl->BloomThreshold = threshold; }
    float NVRHISceneRenderer::GetBloomIntensity() const { return m_Impl->BloomIntensity; }
    void NVRHISceneRenderer::SetBloomIntensity(float intensity)  { m_Impl->BloomIntensity = intensity; }
    float NVRHISceneRenderer::GetBloomFilterRadius() const { return m_Impl->BloomFilterRadius; }
    void NVRHISceneRenderer::SetBloomFilterRadius(float radius)  { m_Impl->BloomFilterRadius = radius; }
    float NVRHISceneRenderer::GetExposure() const { return m_Impl->Exposure; }
    void NVRHISceneRenderer::SetExposure(float exposure)  { m_Impl->Exposure = exposure; }
    float NVRHISceneRenderer::GetGamma() const { return m_Impl->Gamma; }
    void NVRHISceneRenderer::SetGamma(float gamma)  { m_Impl->Gamma = gamma; }
    ToneMapperType NVRHISceneRenderer::GetToneMapper() const { return m_Impl->ToneMapper; }
    void NVRHISceneRenderer::SetToneMapper(ToneMapperType type)  { m_Impl->ToneMapper = type; }
    float NVRHISceneRenderer::GetVignetteIntensity() const { return m_Impl->VignetteIntensity; }
    float NVRHISceneRenderer::GetVignetteSmoothness() const { return m_Impl->VignetteSmoothness; }
    bool NVRHISceneRenderer::IsFXAAEnabled() const { return m_Impl->FXAAEnabled; }
    void NVRHISceneRenderer::SetFXAAEnabled(bool enabled)  { m_Impl->FXAAEnabled = enabled; }
    bool NVRHISceneRenderer::IsUseComputeBloom() const { return m_Impl->UseComputeBloom; }
    void NVRHISceneRenderer::SetUseComputeBloom(bool useCompute)  { m_Impl->UseComputeBloom = useCompute; }
    nvrhi::ITexture* NVRHISceneRenderer::GetHDRSceneColorTexture() const { return m_Impl->HDRSceneColorTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetHDRSceneDepthTexture() const { return m_Impl->HDRSceneDepthTexture.Get(); }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetHDRSceneFramebuffer() const { return m_Impl->HDRSceneFramebuffer.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetBloomTexture() const { return m_Impl->BloomUpTextures[0].Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetCompositePipeline() const { return m_Impl->CompositePipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetBloomDownsamplePipeline() const { return m_Impl->BloomDownsamplePipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetBloomUpsamplePipeline() const { return m_Impl->BloomUpsamplePipeline.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetBloomDownsampleComputePipeline() const { return m_Impl->BloomDownsampleComputePipeline.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetBloomUpsampleComputePipeline() const { return m_Impl->BloomUpsampleComputePipeline.Get(); }
    bool NVRHISceneRenderer::IsTAAEnabled() const { return m_Impl->TAAEnabled; }
    float NVRHISceneRenderer::GetTAAFeedbackFactor() const { return m_Impl->TAAFeedbackFactor; }
    void NVRHISceneRenderer::SetTAAFeedbackFactor(float feedback)  { m_Impl->TAAFeedbackFactor = feedback; }
    float NVRHISceneRenderer::GetTAAVarianceGamma() const { return m_Impl->TAAVarianceGamma; }
    void NVRHISceneRenderer::SetTAAVarianceGamma(float gamma)  { m_Impl->TAAVarianceGamma = gamma; }
    float NVRHISceneRenderer::GetTAASharpenStrength() const { return m_Impl->TAASharpenStrength; }
    void NVRHISceneRenderer::SetTAASharpenStrength(float strength)  { m_Impl->TAASharpenStrength = strength; }
    nvrhi::ITexture* NVRHISceneRenderer::GetGBufferVelocity() const { return m_Impl->GBufferVelocity.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetTAAPipeline() const { return m_Impl->TAAPipeline.Get(); }
    bool NVRHISceneRenderer::IsDepthOfFieldEnabled() const { return m_Impl->DepthOfFieldEnabled; }
    void NVRHISceneRenderer::SetDepthOfFieldEnabled(bool enabled)  { m_Impl->DepthOfFieldEnabled = enabled; }
    float NVRHISceneRenderer::GetDoFFocusDistance() const { return m_Impl->DoFFocusDistance; }
    void NVRHISceneRenderer::SetDoFFocusDistance(float dist)  { m_Impl->DoFFocusDistance = dist; }
    float NVRHISceneRenderer::GetDoFFocusRange() const { return m_Impl->DoFFocusRange; }
    void NVRHISceneRenderer::SetDoFFocusRange(float range)  { m_Impl->DoFFocusRange = range; }
    float NVRHISceneRenderer::GetDoFBokehRadius() const { return m_Impl->DoFBokehRadius; }
    void NVRHISceneRenderer::SetDoFBokehRadius(float radius)  { m_Impl->DoFBokehRadius = radius; }
    float NVRHISceneRenderer::GetDoFAperture() const { return m_Impl->DoFAperture; }
    void NVRHISceneRenderer::SetDoFAperture(float aperture)  { m_Impl->DoFAperture = aperture; }
    float NVRHISceneRenderer::GetDoFFocalLength() const { return m_Impl->DoFFocalLength; }
    void NVRHISceneRenderer::SetDoFFocalLength(float focalLength)  { m_Impl->DoFFocalLength = focalLength; }
    nvrhi::ITexture* NVRHISceneRenderer::GetDoFTexture() const { return m_Impl->DoFTexture.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetDoFPipeline() const { return m_Impl->DoFPipeline.Get(); }
    bool NVRHISceneRenderer::IsMotionBlurEnabled() const { return m_Impl->MotionBlurEnabled; }
    void NVRHISceneRenderer::SetMotionBlurEnabled(bool enabled)  { m_Impl->MotionBlurEnabled = enabled; }
    float NVRHISceneRenderer::GetMotionBlurIntensity() const { return m_Impl->MotionBlurIntensity; }
    void NVRHISceneRenderer::SetMotionBlurIntensity(float intensity)  { m_Impl->MotionBlurIntensity = intensity; }
    int NVRHISceneRenderer::GetMotionBlurSampleCount() const { return m_Impl->MotionBlurSampleCount; }
    void NVRHISceneRenderer::SetMotionBlurSampleCount(int samples)  { m_Impl->MotionBlurSampleCount = samples; }
    float NVRHISceneRenderer::GetMotionBlurMaxVelocity() const { return m_Impl->MotionBlurMaxVelocity; }
    void NVRHISceneRenderer::SetMotionBlurMaxVelocity(float maxVel)  { m_Impl->MotionBlurMaxVelocity = maxVel; }
    nvrhi::ITexture* NVRHISceneRenderer::GetMotionBlurTexture() const { return m_Impl->MotionBlurTexture.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetMotionBlurPipeline() const { return m_Impl->MotionBlurPipeline.Get(); }
    bool NVRHISceneRenderer::IsDeferredDecalsEnabled() const { return m_Impl->DeferredDecalsEnabled; }
    void NVRHISceneRenderer::SetDeferredDecalsEnabled(bool enabled)  { m_Impl->DeferredDecalsEnabled = enabled; }
    uint32_t NVRHISceneRenderer::GetActiveDecalCount() const { return m_Impl->ActiveDecalCount; }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetDecalFramebuffer() const { return m_Impl->DecalFramebuffer.Get(); }
    bool NVRHISceneRenderer::IsSSREnabled() const { return m_Impl->SSREnabled; }
    void NVRHISceneRenderer::SetSSREnabled(bool enabled)  { m_Impl->SSREnabled = enabled; }
    float NVRHISceneRenderer::GetSSRMaxDistance() const { return m_Impl->SSRMaxDistance; }
    void NVRHISceneRenderer::SetSSRMaxDistance(float dist)  { m_Impl->SSRMaxDistance = dist; }
    float NVRHISceneRenderer::GetSSRThickness() const { return m_Impl->SSRThickness; }
    void NVRHISceneRenderer::SetSSRThickness(float thickness)  { m_Impl->SSRThickness = thickness; }
    float NVRHISceneRenderer::GetSSRMaxRoughness() const { return m_Impl->SSRMaxRoughness; }
    void NVRHISceneRenderer::SetSSRMaxRoughness(float maxRoughness)  { m_Impl->SSRMaxRoughness = maxRoughness; }
    float NVRHISceneRenderer::GetSSRIntensity() const { return m_Impl->SSRIntensity; }
    void NVRHISceneRenderer::SetSSRIntensity(float intensity)  { m_Impl->SSRIntensity = intensity; }
    uint32_t NVRHISceneRenderer::GetSSRMaxSteps() const { return m_Impl->SSRMaxSteps; }
    void NVRHISceneRenderer::SetSSRMaxSteps(uint32_t steps)  { m_Impl->SSRMaxSteps = steps; }
    uint32_t NVRHISceneRenderer::GetSSRBinarySteps() const { return m_Impl->SSRBinarySteps; }
    void NVRHISceneRenderer::SetSSRBinarySteps(uint32_t steps)  { m_Impl->SSRBinarySteps = steps; }
    nvrhi::ITexture* NVRHISceneRenderer::GetDeferredLitTexture() const { return m_Impl->DeferredLitTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSRTexture() const { return m_Impl->SSRTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSRBlurredTexture() const { return m_Impl->SSRBlurredTexture.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetSSRPipeline() const { return m_Impl->SSRPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetSSRBlurPipeline() const { return m_Impl->SSRBlurPipeline.Get(); }
    bool NVRHISceneRenderer::IsSSGIEnabled() const { return m_Impl->SSGIEnabled; }
    void NVRHISceneRenderer::SetSSGIEnabled(bool enabled)  { m_Impl->SSGIEnabled = enabled; }
    float NVRHISceneRenderer::GetSSGIRadius() const { return m_Impl->SSGIRadius; }
    void NVRHISceneRenderer::SetSSGIRadius(float radius)  { m_Impl->SSGIRadius = radius; }
    float NVRHISceneRenderer::GetSSGIBias() const { return m_Impl->SSGIBias; }
    void NVRHISceneRenderer::SetSSGIBias(float bias)  { m_Impl->SSGIBias = bias; }
    float NVRHISceneRenderer::GetSSGIIntensity() const { return m_Impl->SSGIIntensity; }
    void NVRHISceneRenderer::SetSSGIIntensity(float intensity)  { m_Impl->SSGIIntensity = intensity; }
    uint32_t NVRHISceneRenderer::GetSSGISteps() const { return m_Impl->SSGISteps; }
    void NVRHISceneRenderer::SetSSGISteps(uint32_t steps)  { m_Impl->SSGISteps = steps; }
    uint32_t NVRHISceneRenderer::GetSSGIRays() const { return m_Impl->SSGIRays; }
    void NVRHISceneRenderer::SetSSGIRays(uint32_t rays)  { m_Impl->SSGIRays = rays; }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSGITexture() const { return m_Impl->SSGITexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSGIBlurredTexture() const { return m_Impl->SSGIBlurredTexture.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetSSGIPipeline() const { return m_Impl->SSGIPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetSSGIBlurPipeline() const { return m_Impl->SSGIBlurPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetSSRCombinePipeline() const { return m_Impl->SSRCombinePipeline.Get(); }
    bool NVRHISceneRenderer::IsProceduralSkyEnabled() const { return m_Impl->ProceduralSkyEnabled; }
    void NVRHISceneRenderer::SetProceduralSkyEnabled(bool enabled)  { m_Impl->ProceduralSkyEnabled = enabled; }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetProceduralSkyPipeline() const { return m_Impl->ProceduralSkyPipeline.Get(); }
    bool NVRHISceneRenderer::IsVolumetricFogEnabled() const { return m_Impl->VolumetricFogEnabled; }
    void NVRHISceneRenderer::SetVolumetricFogEnabled(bool enabled)  { m_Impl->VolumetricFogEnabled = enabled; }
    float NVRHISceneRenderer::GetVolumetricFogDensity() const { return m_Impl->VolumetricFogDensity; }
    void NVRHISceneRenderer::SetVolumetricFogDensity(float density)  { m_Impl->VolumetricFogDensity = density; }
    float NVRHISceneRenderer::GetVolumetricFogHeightFalloff() const { return m_Impl->VolumetricFogHeightFalloff; }
    void NVRHISceneRenderer::SetVolumetricFogHeightFalloff(float falloff)  { m_Impl->VolumetricFogHeightFalloff = falloff; }
    float NVRHISceneRenderer::GetVolumetricFogGroundHeight() const { return m_Impl->VolumetricFogGroundHeight; }
    void NVRHISceneRenderer::SetVolumetricFogGroundHeight(float height)  { m_Impl->VolumetricFogGroundHeight = height; }
    float NVRHISceneRenderer::GetVolumetricFogScattering() const { return m_Impl->VolumetricFogScattering; }
    void NVRHISceneRenderer::SetVolumetricFogScattering(float scattering)  { m_Impl->VolumetricFogScattering = scattering; }
    float NVRHISceneRenderer::GetVolumetricFogAnisotropy() const { return m_Impl->VolumetricFogAnisotropy; }
    void NVRHISceneRenderer::SetVolumetricFogAnisotropy(float g)  { m_Impl->VolumetricFogAnisotropy = g; }
    float NVRHISceneRenderer::GetVolumetricFogMaxDistance() const { return m_Impl->VolumetricFogMaxDistance; }
    void NVRHISceneRenderer::SetVolumetricFogMaxDistance(float dist)  { m_Impl->VolumetricFogMaxDistance = dist; }
    uint32_t NVRHISceneRenderer::GetVolumetricFogSteps() const { return m_Impl->VolumetricFogSteps; }
    void NVRHISceneRenderer::SetVolumetricFogSteps(uint32_t steps)  { m_Impl->VolumetricFogSteps = steps; }
    nvrhi::ITexture* NVRHISceneRenderer::GetVolumetricFogTexture() const { return m_Impl->VolumetricFogTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetVolumetricFogBlurredTexture() const { return m_Impl->VolumetricFogBlurredTexture.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetVolumetricFogPipeline() const { return m_Impl->VolumetricFogPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetVolumetricFogBlurPipeline() const { return m_Impl->VolumetricFogBlurPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetVolumetricFogCombinePipeline() const { return m_Impl->VolumetricFogCombinePipeline.Get(); }
    bool NVRHISceneRenderer::IsVolumetricCloudsEnabled() const { return m_Impl->VolumetricCloudsEnabled; }
    float NVRHISceneRenderer::GetCloudCoverage() const { return m_Impl->CloudCoverage; }
    void NVRHISceneRenderer::SetCloudCoverage(float coverage)  { m_Impl->CloudCoverage = coverage; }
    float NVRHISceneRenderer::GetCloudDensity() const { return m_Impl->CloudDensity; }
    void NVRHISceneRenderer::SetCloudDensity(float density)  { m_Impl->CloudDensity = density; }
    float NVRHISceneRenderer::GetCloudHeightMin() const { return m_Impl->CloudHeightMin; }
    void NVRHISceneRenderer::SetCloudHeightMin(float hMin)  { m_Impl->CloudHeightMin = hMin; }
    float NVRHISceneRenderer::GetCloudHeightMax() const { return m_Impl->CloudHeightMax; }
    void NVRHISceneRenderer::SetCloudHeightMax(float hMax)  { m_Impl->CloudHeightMax = hMax; }
    glm::vec3 NVRHISceneRenderer::GetCloudWind() const { return m_Impl->CloudWind; }
    void NVRHISceneRenderer::SetCloudWind(const glm::vec3& wind)  { m_Impl->CloudWind = wind; }
    float NVRHISceneRenderer::GetCloudWindSpeed() const { return m_Impl->CloudWindSpeed; }
    void NVRHISceneRenderer::SetCloudWindSpeed(float speed)  { m_Impl->CloudWindSpeed = speed; }
    uint32_t NVRHISceneRenderer::GetCloudRaySteps() const { return m_Impl->CloudRaySteps; }
    void NVRHISceneRenderer::SetCloudRaySteps(uint32_t steps)  { m_Impl->CloudRaySteps = steps; }
    float NVRHISceneRenderer::GetCloudSilverLining() const { return m_Impl->CloudSilverLining; }
    void NVRHISceneRenderer::SetCloudSilverLining(float val)  { m_Impl->CloudSilverLining = val; }
    float NVRHISceneRenderer::GetCloudMultiScattering() const { return m_Impl->CloudMultiScattering; }
    void NVRHISceneRenderer::SetCloudMultiScattering(float val)  { m_Impl->CloudMultiScattering = val; }
    glm::vec3 NVRHISceneRenderer::GetCloudBaseColor() const { return m_Impl->CloudBaseColor; }
    void NVRHISceneRenderer::SetCloudBaseColor(const glm::vec3& color)  { m_Impl->CloudBaseColor = color; }
    nvrhi::ITexture* NVRHISceneRenderer::GetVolumetricCloudsTexture() const { return m_Impl->VolumetricCloudsTexture.Get(); }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetVolumetricCloudsFramebuffer() const { return m_Impl->VolumetricCloudsFramebuffer.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetVolumetricCloudsPipeline() const { return m_Impl->VolumetricCloudsPipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetVolumetricCloudsCombinePipeline() const { return m_Impl->VolumetricCloudsCombinePipeline.Get(); }
    bool NVRHISceneRenderer::IsDayNightCycleEnabled() const { return m_Impl->DayNightCycleEnabled; }
    void NVRHISceneRenderer::SetDayNightCycleEnabled(bool enabled)  { m_Impl->DayNightCycleEnabled = enabled; }
    float NVRHISceneRenderer::GetTimeOfDay() const { return m_Impl->TimeOfDay; }
    void NVRHISceneRenderer::SetTimeOfDay(float time)  { m_Impl->TimeOfDay = time; }
    float NVRHISceneRenderer::GetDayDuration() const { return m_Impl->DayDuration; }
    void NVRHISceneRenderer::SetDayDuration(float duration)  { m_Impl->DayDuration = duration; }
    float NVRHISceneRenderer::GetDayNightStarsVisibility() const { return m_Impl->DayNightStarsVisibility; }
    bool NVRHISceneRenderer::IsGPUDrivenRenderingEnabled() const { return m_Impl->GPUDrivenRenderingEnabled; }
    void NVRHISceneRenderer::SetGPUDrivenRenderingEnabled(bool enabled)  { m_Impl->GPUDrivenRenderingEnabled = enabled; }
    bool NVRHISceneRenderer::IsFrustumCullingEnabled() const { return m_Impl->FrustumCullingEnabled; }
    void NVRHISceneRenderer::SetFrustumCullingEnabled(bool enabled)  { m_Impl->FrustumCullingEnabled = enabled; }
    bool NVRHISceneRenderer::IsHiZOcclusionCullingEnabled() const { return m_Impl->HiZOcclusionCullingEnabled; }
    void NVRHISceneRenderer::SetHiZOcclusionCullingEnabled(bool enabled)  { m_Impl->HiZOcclusionCullingEnabled = enabled; }
    nvrhi::IBuffer* NVRHISceneRenderer::GetInstanceBuffer() const { return m_Impl->InstanceBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetIndirectDrawArgsBuffer() const { return m_Impl->IndirectDrawArgsBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetIndirectDrawCountBuffer() const { return m_Impl->IndirectDrawCountBuffer.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetInstanceCullingPipeline() const { return m_Impl->InstanceCullingPipeline.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetHiZPipeline() const { return m_Impl->HiZPipeline.Get(); }
    bool NVRHISceneRenderer::IsGPUParticlesEnabled() const { return m_Impl->GPUParticlesEnabled; }
    void NVRHISceneRenderer::SetGPUParticlesEnabled(bool enabled)  { m_Impl->GPUParticlesEnabled = enabled; }
    bool NVRHISceneRenderer::IsParticleDepthCollisionEnabled() const { return m_Impl->ParticleDepthCollisionEnabled; }
    void NVRHISceneRenderer::SetParticleDepthCollisionEnabled(bool enabled)  { m_Impl->ParticleDepthCollisionEnabled = enabled; }
    uint32_t NVRHISceneRenderer::GetMaxGPUParticles() const { return m_Impl->MaxGPUParticles; }
    void NVRHISceneRenderer::SetMaxGPUParticles(uint32_t count)  { m_Impl->MaxGPUParticles = count; }
    float NVRHISceneRenderer::GetParticleSoftDistance() const { return m_Impl->ParticleSoftDistance; }
    void NVRHISceneRenderer::SetParticleSoftDistance(float dist)  { m_Impl->ParticleSoftDistance = dist; }
    nvrhi::IBuffer* NVRHISceneRenderer::GetGPUParticleBuffer() const { return m_Impl->ParticleBuffer.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetGPUParticleSimulatePipeline() const { return m_Impl->ParticleSimulatePipeline.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetGPUParticleRenderPipeline() const { return m_Impl->ParticleRenderPipeline.Get(); }
    bool NVRHISceneRenderer::IsMeshletRenderingEnabled() const { return m_Impl->MeshletRenderingEnabled; }
    void NVRHISceneRenderer::SetMeshletRenderingEnabled(bool enabled)  { m_Impl->MeshletRenderingEnabled = enabled; }
    bool NVRHISceneRenderer::IsMeshletConeCullingEnabled() const { return m_Impl->MeshletConeCullingEnabled; }
    void NVRHISceneRenderer::SetMeshletConeCullingEnabled(bool enabled)  { m_Impl->MeshletConeCullingEnabled = enabled; }
    bool NVRHISceneRenderer::IsMeshletDistanceLODEnabled() const { return m_Impl->MeshletDistanceLODEnabled; }
    void NVRHISceneRenderer::SetMeshletDistanceLODEnabled(bool enabled)  { m_Impl->MeshletDistanceLODEnabled = enabled; }
    bool NVRHISceneRenderer::IsMeshletHiZCullingEnabled() const { return m_Impl->MeshletHiZCullingEnabled; }
    void NVRHISceneRenderer::SetMeshletHiZCullingEnabled(bool enabled)  { m_Impl->MeshletHiZCullingEnabled = enabled; }
    float NVRHISceneRenderer::GetMeshletLODDistanceBias() const { return m_Impl->MeshletLODDistanceBias; }
    void NVRHISceneRenderer::SetMeshletLODDistanceBias(float bias)  { m_Impl->MeshletLODDistanceBias = bias; }
    float NVRHISceneRenderer::GetMeshletMaxDrawDistance() const { return m_Impl->MeshletMaxDrawDistance; }
    void NVRHISceneRenderer::SetMeshletMaxDrawDistance(float dist)  { m_Impl->MeshletMaxDrawDistance = dist; }
    uint32_t NVRHISceneRenderer::GetVisibleMeshletCount() const { return m_Impl->Stats.visibleMeshlets; }
    uint32_t NVRHISceneRenderer::GetConeCulledMeshletCount() const { return m_Impl->Stats.coneCulledMeshlets; }
    uint32_t NVRHISceneRenderer::GetFrustumCulledMeshletCount() const { return m_Impl->Stats.frustumCulledMeshlets; }
    uint32_t NVRHISceneRenderer::GetDistanceLODCulledMeshletCount() const { return m_Impl->Stats.lodCulledMeshlets; }
    uint32_t NVRHISceneRenderer::GetHiZCulledMeshletCount() const { return m_Impl->Stats.hiZCulledMeshlets; }
    nvrhi::IBuffer* NVRHISceneRenderer::GetMeshletBuffer() const { return m_Impl->MeshletBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetMeshletDrawArgsBuffer() const { return m_Impl->MeshletDrawArgsBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetMeshletCompactedBuffer() const { return m_Impl->MeshletCompactedBuffer.Get(); }
    nvrhi::IBuffer* NVRHISceneRenderer::GetMeshletStatsBuffer() const { return m_Impl->MeshletStatsBuffer.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetMeshletCullPipeline() const { return m_Impl->MeshletCullPipeline.Get(); }
    bool NVRHISceneRenderer::IsMeshShaderRenderingEnabled() const { return m_Impl->MeshShaderRenderingEnabled; }
    void NVRHISceneRenderer::SetMeshShaderRenderingEnabled(bool enabled)  { m_Impl->MeshShaderRenderingEnabled = enabled; }
    bool NVRHISceneRenderer::IsBindlessRenderingEnabled() const { return m_Impl->BindlessRenderingEnabled; }
    void NVRHISceneRenderer::SetBindlessRenderingEnabled(bool enabled)  { m_Impl->BindlessRenderingEnabled = enabled; }
    bool NVRHISceneRenderer::IsVSMEnabled() const { return m_Impl->ShadowSubsystem.VSMEnabled; }
    void NVRHISceneRenderer::SetVSMEnabled(bool enabled)  { m_Impl->ShadowSubsystem.VSMEnabled = enabled; }
    VirtualShadowMap* NVRHISceneRenderer::GetVirtualShadowMap() const { return m_Impl->ShadowSubsystem.VirtualShadowMapInstance.get(); }
    bool NVRHISceneRenderer::IsTwoPassOcclusionCullingEnabled() const { return m_Impl->TwoPassOcclusionCullingEnabled; }
    void NVRHISceneRenderer::SetTwoPassOcclusionCullingEnabled(bool enabled)  { m_Impl->TwoPassOcclusionCullingEnabled = enabled; }
    GPUOcclusionCulling* NVRHISceneRenderer::GetGPUOcclusionCulling() const { return m_Impl->GPUOcclusionCulling.get(); }
    bool NVRHISceneRenderer::IsDDGIEnabled() const { return m_Impl->DDGIEnabled; }
    void NVRHISceneRenderer::SetDDGIEnabled(bool enabled)  { m_Impl->DDGIEnabled = enabled; }
    DDGIVolume* NVRHISceneRenderer::GetDDGIVolume() const { return m_Impl->DDGIVolume.get(); }
    bool NVRHISceneRenderer::IsTSREnabled() const { return m_Impl->TSREnabled; }
    void NVRHISceneRenderer::SetTSREnabled(bool enabled)  { m_Impl->TSREnabled = enabled; }
    TemporalSuperResolution* NVRHISceneRenderer::GetTSR() const { return m_Impl->TSR.get(); }
    bool NVRHISceneRenderer::IsRayTracingEnabled() const { return m_Impl->RayTracingEnabled; }
    void NVRHISceneRenderer::SetRayTracingEnabled(bool enabled)  { m_Impl->RayTracingEnabled = enabled; }
    bool NVRHISceneRenderer::IsRayTracedShadowsEnabled() const { return m_Impl->RayTracedShadowsEnabled; }
    void NVRHISceneRenderer::SetRayTracedShadowsEnabled(bool enabled)  { m_Impl->RayTracedShadowsEnabled = enabled; }
    float NVRHISceneRenderer::GetRayTracedShadowPenumbraAngle() const { return m_Impl->RayTracedShadowPenumbraAngle; }
    void NVRHISceneRenderer::SetRayTracedShadowPenumbraAngle(float angle)  { m_Impl->RayTracedShadowPenumbraAngle = angle; }
    uint32_t NVRHISceneRenderer::GetRayTracedShadowSamples() const { return m_Impl->RayTracedShadowSamples; }
    void NVRHISceneRenderer::SetRayTracedShadowSamples(uint32_t samples)  { m_Impl->RayTracedShadowSamples = samples; }
    bool NVRHISceneRenderer::IsRayTracedReflectionsEnabled() const { return m_Impl->RayTracedReflectionsEnabled; }
    void NVRHISceneRenderer::SetRayTracedReflectionsEnabled(bool enabled)  { m_Impl->RayTracedReflectionsEnabled = enabled; }
    float NVRHISceneRenderer::GetRayTracedReflectionMaxDistance() const { return m_Impl->RayTracedReflectionMaxDistance; }
    void NVRHISceneRenderer::SetRayTracedReflectionMaxDistance(float dist)  { m_Impl->RayTracedReflectionMaxDistance = dist; }
    float NVRHISceneRenderer::GetRayTracedReflectionRoughnessCutoff() const { return m_Impl->RayTracedReflectionRoughnessCutoff; }
    void NVRHISceneRenderer::SetRayTracedReflectionRoughnessCutoff(float cutoff)  { m_Impl->RayTracedReflectionRoughnessCutoff = cutoff; }
    uint32_t NVRHISceneRenderer::GetRayTracedReflectionSamples() const { return m_Impl->RayTracedReflectionSamples; }
    void NVRHISceneRenderer::SetRayTracedReflectionSamples(uint32_t samples)  { m_Impl->RayTracedReflectionSamples = samples; }
    nvrhi::ITexture* NVRHISceneRenderer::GetRayTracedShadowMaskTexture() const { return m_Impl->RayTracedShadowMaskTexture.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetRayTracedReflectionsTexture() const { return m_Impl->RayTracedReflectionsTexture.Get(); }
    nvrhi::rt::IAccelStruct* NVRHISceneRenderer::GetTLAS() const { return m_Impl->TLAS.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetRayTracedShadowsPipeline() const { return m_Impl->RayTracedShadowsPipeline.Get(); }
    nvrhi::IComputePipeline* NVRHISceneRenderer::GetRayTracedReflectionsPipeline() const { return m_Impl->RayTracedReflectionsPipeline.Get(); }
    void NVRHISceneRenderer::ForceTLASRebuild()  { m_Impl->TLASForceRebuild = true; }
    void NVRHISceneRenderer::SetTLASRebuildInterval(uint32_t interval)  { m_Impl->TLASRebuildInterval = interval; }
    uint32_t NVRHISceneRenderer::GetTLASRebuildInterval() const { return m_Impl->TLASRebuildInterval; }
    bool NVRHISceneRenderer::WasTLASRefitted() const { return m_Impl->Stats.tlasRefitted; }
    bool NVRHISceneRenderer::IsSSSEnabled() const { return m_Impl->SSSEnabled; }
    void NVRHISceneRenderer::SetSSSEnabled(bool enabled)  { m_Impl->SSSEnabled = enabled; }
    float NVRHISceneRenderer::GetSSSRadius() const { return m_Impl->SSSRadius; }
    void NVRHISceneRenderer::SetSSSRadius(float radius)  { m_Impl->SSSRadius = radius; }
    float NVRHISceneRenderer::GetSSSDepthThreshold() const { return m_Impl->SSSDepthThreshold; }
    void NVRHISceneRenderer::SetSSSDepthThreshold(float threshold)  { m_Impl->SSSDepthThreshold = threshold; }
    uint32_t NVRHISceneRenderer::GetSSSSamples() const { return m_Impl->SSSSamples; }
    void NVRHISceneRenderer::SetSSSSamples(uint32_t samples)  { m_Impl->SSSSamples = samples; }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSSTextureX() const { return m_Impl->SSSTextureX.Get(); }
    nvrhi::ITexture* NVRHISceneRenderer::GetSSSTextureY() const { return m_Impl->SSSTextureY.Get(); }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetSSSFramebufferX() const { return m_Impl->SSSFramebufferX.Get(); }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetSSSFramebufferY() const { return m_Impl->SSSFramebufferY.Get(); }
    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetSSSPipeline() const { return m_Impl->SSSPipeline ? m_Impl->SSSPipeline.Get() : m_Impl->SSSPipelineX.Get(); }
    void NVRHISceneRenderer::SetSelectedEntities(const std::vector<entt::entity>& entities)  { m_Impl->SelectedEntities = entities; }
    void NVRHISceneRenderer::ClearSelectedEntities()  { m_Impl->SelectedEntities.clear(); }
    const std::vector<entt::entity>& NVRHISceneRenderer::GetSelectedEntities() const { return m_Impl->SelectedEntities; }
    void NVRHISceneRenderer::SetSelectionOutlineColor(const glm::vec4& color)  { m_Impl->SelectionOutlineColor = color; }
    const glm::vec4& NVRHISceneRenderer::GetSelectionOutlineColor() const { return m_Impl->SelectionOutlineColor; }
    void NVRHISceneRenderer::SetSelectionOutlineWidth(float width)  { m_Impl->SelectionOutlineWidth = width; }
    float NVRHISceneRenderer::GetSelectionOutlineWidth() const { return m_Impl->SelectionOutlineWidth; }
    void NVRHISceneRenderer::SetGizmoParams(const GizmoParams& params)  { m_Impl->GizmoParams = params; }
    const NVRHISceneRenderer::GizmoParams& NVRHISceneRenderer::GetGizmoParams() const { return m_Impl->GizmoParams; }
    void NVRHISceneRenderer::SetEditorLight(const EditorLightParams& light)  { m_Impl->EditorLight = light; }
    const NVRHISceneRenderer::EditorLightParams& NVRHISceneRenderer::GetEditorLight() const { return m_Impl->EditorLight; }
    void NVRHISceneRenderer::SetEnableEditorOverlays(bool enable)  { m_Impl->EnableEditorOverlays = enable; }
    bool NVRHISceneRenderer::GetEnableEditorOverlays() const { return m_Impl->EnableEditorOverlays; }
    void NVRHISceneRenderer::SetShowGrid(bool show)  { m_Impl->ShowGrid = show; }
    bool NVRHISceneRenderer::IsShowGrid() const { return m_Impl->ShowGrid; }
    void NVRHISceneRenderer::SetGridCellSize(float cellSize)  { m_Impl->GridCellSize = std::max(0.05f, cellSize); }
    float NVRHISceneRenderer::GetGridCellSize() const { return m_Impl->GridCellSize; }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetShadowCascadeFramebuffer(uint32_t cascade) const {
        return cascade < CASCADE_COUNT ? m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[cascade].Get() : nullptr;
    }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetSpotShadowArrayFramebuffer(uint32_t) const {
        return nullptr;
    }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetPointShadowFramebuffer(uint32_t) const {
        return nullptr;
    }
    nvrhi::IFramebuffer* NVRHISceneRenderer::GetPointShadowArrayFramebuffer(uint32_t, uint32_t) const {
        return nullptr;
    }
    void NVRHISceneRenderer::InvalidateShadowCache() {
        m_Impl->ShadowSubsystem.PointShadowAtlas.InvalidateCache();
        m_Impl->ShadowSubsystem.LastCasterSnapshots.clear();
        m_Impl->ShadowSubsystem.DynamicCasterKeys.clear();
        m_Impl->ShadowSubsystem.LastShadowGeometryHash = 0;
    }
    void NVRHISceneRenderer::SetEnvironmentProbe(nvrhi::ITexture* irradiance, nvrhi::ITexture* prefilter) {
        if (m_Impl->CurrentBoundIrradiance != irradiance || m_Impl->CurrentBoundPrefilter != prefilter) {
            m_Impl->CurrentBoundIrradiance = irradiance;
            m_Impl->CurrentBoundPrefilter = prefilter;
            m_Impl->DeferredLightingBindingSet = nullptr;
        }
    }
    void NVRHISceneRenderer::SetVignette(float intensity, float smoothness) {
        m_Impl->VignetteIntensity = intensity;
        m_Impl->VignetteSmoothness = smoothness;
    }
    nvrhi::ITexture* NVRHISceneRenderer::GetBloomDownTexture(uint32_t mip) const {
        return mip < BLOOM_MIP_COUNT ? m_Impl->BloomDownTextures[mip].Get() : nullptr;
    }
    nvrhi::ITexture* NVRHISceneRenderer::GetBloomUpTexture(uint32_t mip) const {
        return mip < BLOOM_MIP_COUNT ? m_Impl->BloomUpTextures[mip].Get() : nullptr;
    }
    void NVRHISceneRenderer::SetTAAEnabled(bool enabled) {
        if (m_Impl->TAAEnabled != enabled) {
            m_Impl->TAAEnabled = enabled;
            GetActiveTemporalContext().TAAResetHistory = true;
        }
    }
    void NVRHISceneRenderer::SetVolumetricCloudsEnabled(bool enabled) {
        m_Impl->VolumetricCloudsEnabled = enabled;
        m_Impl->HasActiveClouds = enabled;
    }

}
