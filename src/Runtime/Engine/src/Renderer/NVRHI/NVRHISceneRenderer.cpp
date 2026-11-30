#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Renderer/NVRHI/GPUOcclusionCulling.h"
#include "Engivix/Renderer/NVRHI/DDGIVolume.h"
#include "Engivix/Renderer/NVRHI/TemporalSuperResolution.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include <chrono>
#include <stb_image.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <filesystem>
#include <nlohmann/json.hpp>

#include "NVRHIShaderSources.h"
#include "Engivix/Renderer/NVRHI/NVRHIConstantBufferLayouts.h"
namespace Engivix {

    Ref<MaterialAsset> NVRHISceneRenderer::ResolveSubmeshMaterial(const MeshRendererComponent& mrc, uint32_t materialSlot) {
        AssetHandle currentMatHandle = mrc.GetMaterial(materialSlot);
        if (materialSlot == 0) {
            bool matNeedsUpdate = !mrc.MaterialCached ||
                                  mrc.CachedMaterialHandle != currentMatHandle ||
                                  !mrc.MaterialCachedLoaded ||
                                  (mrc.MaterialCached && mrc.CachedMaterialRevision != mrc.MaterialCached->GetEffectiveRevision());
            if (matNeedsUpdate && currentMatHandle != 0) {
                mrc.MaterialCached = AssetManager::GetMaterial(currentMatHandle);
                mrc.CachedMaterialHandle = currentMatHandle;
                mrc.MaterialCachedLoaded = AssetManager::IsAssetLoaded(currentMatHandle);
                if (mrc.MaterialCached) {
                    mrc.CachedMaterialRevision = mrc.MaterialCached->GetEffectiveRevision();
                }
            } else if (currentMatHandle == 0 && mrc.CachedMaterialHandle != 0) {
                mrc.MaterialCached = nullptr;
                mrc.CachedMaterialHandle = 0;
                mrc.MaterialCachedLoaded = false;
                mrc.CachedMaterialRevision = 0;
            }
            return mrc.MaterialCached;
        }

        if (materialSlot >= mrc.SubmeshMaterialsCached.size()) {
            mrc.SubmeshMaterialsCached.resize(materialSlot + 1);
        }
        auto& slotCache = mrc.SubmeshMaterialsCached[materialSlot];
        bool needsUpdate = !slotCache.Asset ||
                           slotCache.Handle != currentMatHandle ||
                           !slotCache.Loaded ||
                           (slotCache.Asset && slotCache.Revision != slotCache.Asset->GetEffectiveRevision());
        if (needsUpdate && currentMatHandle != 0) {
            slotCache.Asset = AssetManager::GetMaterial(currentMatHandle);
            slotCache.Handle = currentMatHandle;
            slotCache.Loaded = AssetManager::IsAssetLoaded(currentMatHandle);
            slotCache.Revision = slotCache.Asset ? slotCache.Asset->GetEffectiveRevision() : 0;
        } else if (currentMatHandle == 0 && slotCache.Handle != 0) {
            slotCache.Asset = nullptr;
            slotCache.Handle = 0;
            slotCache.Loaded = false;
            slotCache.Revision = 0;
        }
        return slotCache.Asset;
    }

    std::vector<NVRHISceneRenderer::MeshDrawSlice> NVRHISceneRenderer::CollectMeshDrawSlices(const Ref<Mesh>& mesh, uint32_t totalIndexCount) {
        std::vector<MeshDrawSlice> slices;
        if (!mesh || totalIndexCount == 0) return slices;

        const auto& submeshes = mesh->GetSubmeshes();
        if (submeshes.size() > 1) {
            slices.reserve(submeshes.size());
            for (const auto& sub : submeshes) {
                if (sub.IndexCount > 0) {
                    slices.push_back({ sub.BaseIndex, sub.IndexCount, sub.MaterialIndex });
                }
            }
        }
        if (slices.empty()) {
            uint32_t matIdx = !submeshes.empty() ? submeshes[0].MaterialIndex : 0u;
            slices.push_back({ 0u, totalIndexCount, matIdx });
        }
        return slices;
    }

    void NVRHISceneRenderer::PopulateMaterialDynamicParams(
        const MaterialAsset& mat,
        float opacity,
        glm::vec4& outEffectParams,
        glm::vec4& outAnimParams,
        glm::vec4& outDistortionParams,
        glm::vec4& outHitFlashParams
    ) {
        glm::vec2 uvScroll = mat.GetVector2("UVScroll", glm::vec2(0.0f));
        float scrollU = mat.GetScalar("UVScrollU", uvScroll.x);
        float scrollV = mat.GetScalar("UVScrollV", uvScroll.y);
        outEffectParams = glm::vec4(
            scrollU,
            scrollV,
            mat.GetScalar("FresnelPower", 0.0f),
            mat.GetScalar("FresnelIntensity", 0.0f)
        );
        outAnimParams = glm::vec4(
            mat.GetScalar("PulseSpeed", 0.0f),
            mat.GetScalar("WaveStrength", 0.0f),
            mat.GetScalar("RadialSpinSpeed", 0.0f),
            opacity
        );
        outDistortionParams = glm::vec4(
            mat.GetScalar("DistortionStrength", 0.0f),
            mat.GetScalar("DistortionSpeed", 2.0f),
            mat.GetScalar("DistortionScale", 6.0f),
            mat.GetScalar("SwirlStrength", 0.0f)
        );
        glm::vec3 flashColor = mat.GetVector3("HitFlashColor", glm::vec3(1.0f, 1.0f, 1.0f));
        float flashAmount = mat.GetScalar("HitFlashAmount", 0.0f);
        if (flashAmount <= 0.0f && mat.HasParameter("HitFlash")) {
            flashAmount = mat.GetScalar("HitFlash", 0.0f);
        }
        if (flashAmount <= 0.0f && mat.HasParameter("HitFlashIntensity")) {
            flashAmount = mat.GetScalar("HitFlashIntensity", 0.0f);
        }
        outHitFlashParams = glm::vec4(flashColor, std::max(0.0f, flashAmount));
    }

    NVRHISceneRenderer::NVRHISceneRenderer() = default;

    NVRHISceneRenderer::~NVRHISceneRenderer() {
        if (m_ActiveViewport) {
            m_ActiveViewport->RemoveDestroyCallback(this);
            m_ActiveViewport = nullptr;
        }
        Shutdown();
    }

    void NVRHISceneRenderer::SetActiveViewport(NVRHIViewport* viewport) {
        if (m_ActiveViewport == viewport) return;
        if (m_ActiveViewport) {
            m_ActiveViewport->RemoveDestroyCallback(this);
        }
        m_ActiveViewport = viewport;
        if (m_ActiveViewport) {
            m_ActiveViewport->AddDestroyCallback(this, [this]() {
                m_ActiveViewport = nullptr;
            });
        }
    }

    ViewportTemporalContext& NVRHISceneRenderer::GetActiveTemporalContext() {
        return m_ActiveViewport ? m_ActiveViewport->GetTemporalContext() : m_DefaultTemporalContext;
    }

    const ViewportTemporalContext& NVRHISceneRenderer::GetActiveTemporalContext() const {
        return m_ActiveViewport ? m_ActiveViewport->GetTemporalContext() : m_DefaultTemporalContext;
    }

    bool NVRHISceneRenderer::Init() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) {
            return false;
        }

        if (!m_SceneCB) {
            m_SceneCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SceneConstantBufferData),
                "NVRHIScene_SceneCB",
                true,
                128
            );
        }

        if (!m_ObjectCB) {
            m_ObjectCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ObjectConstantBufferData),
                "NVRHIScene_ObjectCB",
                true,
                512
            );
        }

        if (!m_MaterialCB) {
            uint32_t matCBSize = std::max((uint32_t)sizeof(MaterialConstantBufferData), 4096u);
            m_MaterialCB = NVRHIContext::Get().CreateConstantBuffer(
                matCBSize,
                "NVRHIScene_MaterialCB",
                true,
                512
            );
        }

        if (!m_LightArrayCB) {
            m_LightArrayCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(LightArrayConstantBufferData),
                "NVRHIScene_LightArrayCB",
                true
            );
        }

        if (!m_ClusterCB) {
            m_ClusterCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ClusterConstantBufferData),
                "NVRHIScene_ClusterCB",
                true
            );
        }

        if (!m_BloomDownsampleCB) {
            m_BloomDownsampleCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(BloomDownsampleConstantBufferData),
                "NVRHIScene_BloomDownsampleCB",
                true
            );
        }

        if (!m_BloomUpsampleCB) {
            m_BloomUpsampleCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(BloomUpsampleConstantBufferData),
                "NVRHIScene_BloomUpsampleCB",
                true
            );
        }

        if (!m_CompositeCB) {
            m_CompositeCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(CompositeConstantBufferData),
                "NVRHIScene_CompositeCB",
                true
            );
        }

        if (!m_TAACB) {
            m_TAACB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(TAAConstantBufferData),
                "NVRHIScene_TAACB",
                true
            );
        }

        if (!m_DoFCB) {
            m_DoFCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(DepthOfFieldConstantBufferData),
                "NVRHIScene_DoFCB",
                true
            );
        }

        if (!m_MotionBlurCB) {
            m_MotionBlurCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(MotionBlurConstantBufferData),
                "NVRHIScene_MotionBlurCB",
                true
            );
        }

        if (!m_SSRCB) {
            m_SSRCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SSRConstantBufferData),
                "NVRHIScene_SSRCB",
                true
            );
        }

        if (!m_SSGICB) {
            m_SSGICB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SSGIConstantBufferData),
                "NVRHIScene_SSGICB",
                true
            );
        }

        if (!m_SSRCombineCB) {
            m_SSRCombineCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SSRSSGICombineConstantBufferData),
                "NVRHIScene_SSRCombineCB",
                true
            );
        }

        if (!m_ProceduralSkyCB) {
            m_ProceduralSkyCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ProceduralSkyConstantBufferData),
                "NVRHIScene_ProceduralSkyCB",
                true
            );
        }

        if (!m_VolumetricFogCB) {
            m_VolumetricFogCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(VolumetricFogConstantBufferData),
                "NVRHIScene_VolumetricFogCB",
                true
            );
        }

        if (!m_CullingCB) {
            m_CullingCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(CullingConstantBufferData),
                "NVRHIScene_CullingCB",
                true
            );
        }

        if (!m_HiZCB) {
            m_HiZCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(HiZConstantBufferData),
                "NVRHIScene_HiZCB",
                true,
                128
            );
        }

        if (!m_VolumetricCloudsCB) {
            m_VolumetricCloudsCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(VolumetricCloudsConstantBufferData),
                "NVRHIScene_VolumetricCloudsCB",
                true
            );
        }

        if (!m_DefaultCubeMesh) {
            m_DefaultCubeMesh = Mesh::CreateCube();
        }

        m_Device = dev;
        m_Initialized = true;
        std::string listenerId = "NVRHISceneRenderer_" + std::to_string(reinterpret_cast<uintptr_t>(this));
        NVRHIPipelineCache::Get().RegisterInvalidationCallback(listenerId, [this](const std::string& name) {
            InvalidatePipelines(name);
        });
        return true;
    }

    void NVRHISceneRenderer::Shutdown() {
        if (NVRHIDeviceManager::Get().IsCommandListOpen()) {
            auto cl = NVRHIContext::GetCommandList();
            if (cl) {
                cl->close();
                NVRHIDeviceManager::Get().ExecuteCommandList(cl);
            }
        }
        auto dev = NVRHIContext::GetDevice();
        if (dev) {
            dev->waitForIdle();
        }

        DestroyPostProcessResources();
        std::string listenerId = "NVRHISceneRenderer_" + std::to_string(reinterpret_cast<uintptr_t>(this));
        NVRHIPipelineCache::Get().UnregisterInvalidationCallback(listenerId);

        m_PostProcessVS = nullptr;
        m_BloomDownsamplePS = nullptr;
        m_BloomUpsamplePS = nullptr;
        m_CompositePS = nullptr;
        m_BloomDownsampleCS = nullptr;
        m_BloomUpsampleCS = nullptr;

        m_BloomDownsampleBindingLayout = nullptr;
        m_BloomUpsampleBindingLayout = nullptr;
        m_CompositeBindingLayout = nullptr;
        m_BloomDownsamplePipeline = nullptr;
        m_BloomUpsamplePipeline = nullptr;
        m_CompositePipeline = nullptr;

        m_BloomDownsampleComputeBindingLayout = nullptr;
        m_BloomUpsampleComputeBindingLayout = nullptr;
        m_BloomDownsampleComputePipeline = nullptr;
        m_BloomUpsampleComputePipeline = nullptr;

        m_BloomDownsampleCB = nullptr;
        m_BloomUpsampleCB = nullptr;
        m_CompositeCB = nullptr;
        DestroyGBufferResources();

        m_DecalCB = nullptr;
        m_DecalVS = nullptr;
        m_DecalPS = nullptr;
        m_DecalBindingLayout = nullptr;
        for (auto& p : m_DecalPipelines) p = nullptr;

        m_GBufferPipeline = nullptr;
        m_FallbackGBufferPipeline = nullptr;
        m_GBufferFallbackPS = nullptr;
        m_GBufferBindingSetCache.clear();
        m_GBufferBindingLayout = nullptr;
        m_GBufferVS = nullptr;
        m_GBufferPS = nullptr;
        m_EmissiveForwardPS = nullptr;
        m_TranslucentForwardPS = nullptr;
        m_TranslucentForwardPipeline = nullptr;
        m_AdditiveForwardPipeline = nullptr;
        m_EmissiveForwardPipeline = nullptr;
        m_EmissiveForwardFramebuffer = nullptr;

        m_SSAOPipeline = nullptr;
        m_SSAOBindingSet = nullptr;
        m_SSAOBindingLayout = nullptr;
        m_SSAO_PS = nullptr;

        m_SSAOBlurPipeline = nullptr;
        m_SSAOBlurBindingSet = nullptr;
        m_SSAOBlurBindingLayout = nullptr;
        m_SSAOBlur_PS = nullptr;

        m_DeferredLightingPipeline = nullptr;
        m_DeferredLightingBindingSet = nullptr;
        m_DeferredLightingBindingLayout = nullptr;
        m_DeferredLighting_PS = nullptr;
        m_FullscreenVS = nullptr;

        m_ClusterCullingPipeline = nullptr;
        m_ClusterCullingBindingSet = nullptr;
        m_ClusterCullingBindingLayout = nullptr;
        m_ClusterCullingCS = nullptr;
        m_ClusterCB = nullptr;
        m_ClusteredPointLightsBuffer = nullptr;
        m_ClusteredSpotLightsBuffer = nullptr;
        m_ClusterGridBuffer = nullptr;
        m_ClusterIndexListBuffer = nullptr;
        m_ClusterIndexAtomicBuffer = nullptr;

        m_Pipeline = nullptr;
        m_ShadowPipeline = nullptr;
        m_ShadowMaskedPipeline = nullptr;
        m_ShadowBindingSet = nullptr;
        m_ShadowBindingLayout = nullptr;
        m_ShadowMaskedBindingLayout = nullptr;
        m_ShadowMaskedBindingSetCache.clear();
        m_ShadowVertexShader = nullptr;
        m_ShadowMaskedVertexShader = nullptr;
        m_ShadowMaskedPixelShader = nullptr;
        m_ShadowTransformsBuffer = nullptr;
        for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
            m_ShadowCascadeFramebuffers[c] = nullptr;
        }
        m_ShadowFramebuffer = nullptr;
        m_ShadowDepthTexture = nullptr;
        m_DefaultShadowTextureArray = nullptr;
        m_SpotShadowFramebuffer = nullptr;
        m_SpotShadowDepthTexture = nullptr;
        for (uint32_t face = 0; face < 6; ++face) {
            m_PointShadowFaceFramebuffers[face] = nullptr;
        }
        m_PointShadowTexture = nullptr;
        for (uint32_t i = 0; i < MAX_SHADOW_SPOT_LIGHTS; ++i) {
            m_SpotShadowArrayFramebuffers[i] = nullptr;
        }
        m_SpotShadowArrayTexture = nullptr;
        for (uint32_t i = 0; i < MAX_SHADOW_POINT_LIGHTS; ++i) {
            for (uint32_t f = 0; f < 6; ++f) {
                m_PointShadowArrayFaceFramebuffers[i][f] = nullptr;
            }
        }
        m_PointShadowArrayTexture = nullptr;
        m_CurrentDeferredLightingSpotShadowTex = nullptr;
        m_CurrentDeferredLightingPointShadowTex = nullptr;
        InvalidateShadowCache();
        m_ShadowComparisonSampler = nullptr;
        m_BindingSetCache.clear();
        m_BindingLayout = nullptr;
        m_InputLayout = nullptr;
        m_VertexShader = nullptr;
        m_PixelShader = nullptr;
        m_SceneCB = nullptr;
        m_ObjectCB = nullptr;
        m_MaterialCB = nullptr;
        m_LightArrayCB = nullptr;
        m_DefaultWhiteTexture = nullptr;
        m_DefaultFlatNormalTexture = nullptr;
        m_DefaultBlackTexture = nullptr;
        m_BRDFLutTexture = nullptr;
        m_IrradianceTexture = nullptr;
        m_PrefilterEnvTexture = nullptr;
        m_CurrentBoundIrradiance = nullptr;
        m_CurrentBoundPrefilter = nullptr;
        m_IBLTexturesInitialized = false;
        m_DefaultSampler = nullptr;
        m_PointClampSampler = nullptr;

        DestroyTAAResources();
        m_TAAVS = nullptr;
        m_TAAPS = nullptr;
        m_TAABindingLayout = nullptr;
        m_TAACB = nullptr;

        DestroyDepthOfFieldResources();
        m_DoF_VS = nullptr;
        m_DoF_PS = nullptr;
        m_DoFBindingLayout = nullptr;
        m_DoFCB = nullptr;

        DestroyMotionBlurResources();
        m_MotionBlur_VS = nullptr;
        m_MotionBlur_PS = nullptr;
        m_MotionBlurBindingLayout = nullptr;
        m_MotionBlurCB = nullptr;

        DestroySSRCombineResources();
        m_SSRCombine_PS = nullptr;
        m_SSRCombineBindingLayout = nullptr;
        m_SSRCombineCB = nullptr;

        DestroySSRResources();
        m_SSR_VS = nullptr;
        m_SSR_PS = nullptr;
        m_SSRBlur_PS = nullptr;
        m_SSRBindingLayout = nullptr;
        m_SSRBlurBindingLayout = nullptr;
        m_SSRCB = nullptr;

        DestroySSGIResources();
        m_SSGI_VS = nullptr;
        m_SSGI_PS = nullptr;
        m_SSGIBlur_PS = nullptr;
        m_SSGIBindingLayout = nullptr;
        m_SSGIBlurBindingLayout = nullptr;
        m_SSGICB = nullptr;

        m_ProceduralSky_VS = nullptr;
        m_ProceduralSky_PS = nullptr;
        m_ProceduralSkyBindingLayout = nullptr;
        m_ProceduralSkyBindingSet = nullptr;
        m_ForwardProceduralSkyBindingSet = nullptr;
        m_CurrentSkyDepthTex = nullptr;
        m_CurrentForwardSkyDepthTex = nullptr;
        m_ProceduralSkyPipeline = nullptr;
        m_ProceduralSkyCB = nullptr;

        DestroyVolumetricFogResources();
        m_VolumetricFog_VS = nullptr;
        m_VolumetricFog_PS = nullptr;
        m_VolumetricFogBlur_PS = nullptr;
        m_VolumetricFogCombine_PS = nullptr;
        m_VolumetricFogBindingLayout = nullptr;
        m_VolumetricFogBlurBindingLayout = nullptr;
        m_VolumetricFogCombineBindingLayout = nullptr;
        m_VolumetricFogPipeline = nullptr;
        m_VolumetricFogBlurPipeline = nullptr;
        m_VolumetricFogCombinePipeline = nullptr;
        m_VolumetricFogCB = nullptr;

        DestroyVolumetricCloudsResources();
        m_VolumetricClouds_VS = nullptr;
        m_VolumetricClouds_PS = nullptr;
        m_VolumetricCloudsCombine_PS = nullptr;
        m_VolumetricCloudsBindingLayout = nullptr;
        m_VolumetricCloudsCombineBindingLayout = nullptr;
        m_VolumetricCloudsPipeline = nullptr;
        m_VolumetricCloudsCombinePipeline = nullptr;
        m_VolumetricCloudsCB = nullptr;

        DestroyGPUDrivenResources();
        DestroyHiZResources();
        m_CullingCB = nullptr;
        m_HiZCB = nullptr;
        m_InstanceCullingPipeline = nullptr;
        m_InstanceCullingBindingLayout = nullptr;
        m_InstanceCullingCS = nullptr;
        m_HiZPipeline = nullptr;
        m_HiZBindingLayout = nullptr;
        m_HiZDownsampleCS = nullptr;
        m_HiZPointSampler = nullptr;

        DestroyMeshletResources();
        m_MeshletCullCB = nullptr;
        m_MeshletCullPipeline = nullptr;
        m_MeshletCullBindingLayout = nullptr;
        m_MeshletCullCS = nullptr;
        m_MeshletDeferredPipeline = nullptr;
        m_MeshShaderConstantsBindingLayout = nullptr;
        m_MeshShaderConstantsBindingSet = nullptr;
        m_MeshShaderCB = nullptr;

        if (m_VirtualShadowMap) {
            m_VirtualShadowMap->Shutdown();
            m_VirtualShadowMap = nullptr;
        }

        m_DefaultTemporalContext.DestroyResources();
        if (m_ActiveViewport) {
            m_ActiveViewport->RemoveDestroyCallback(this);
            m_ActiveViewport = nullptr;
        }

        DestroyParticleResources();
        m_ParticleSimulateCS = nullptr;
        m_ParticleRenderVS = nullptr;
        m_ParticleRenderPS = nullptr;
        m_ParticleSimulateBindingLayout = nullptr;
        m_ParticleSimulatePipeline = nullptr;
        m_ParticleRenderBindingLayout = nullptr;
        m_ParticleRenderPipeline = nullptr;
        m_ParticlesInitialized = false;

        DestroyRayTracingResources();
        DestroySSSResources();
        DestroyOverlayResources();

        m_TextureCache.clear();
        InvalidateGeometryCache();
        m_DefaultCubeMesh = nullptr;
        m_Device = nullptr;
        m_Initialized = false;
    }

    void NVRHISceneRenderer::InvalidatePipelines(const std::string& shaderNameOrPath) {
        bool invalidateAll = shaderNameOrPath.empty() || shaderNameOrPath == "*";

        auto matches = [&](const std::string& pattern) {
            if (invalidateAll) return true;
            std::string lowerPath = shaderNameOrPath;
            std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::tolower);
            std::string lowerPat = pattern;
            std::transform(lowerPat.begin(), lowerPat.end(), lowerPat.begin(), ::tolower);
            return lowerPath.find(lowerPat) != std::string::npos;
        };

        if (matches("standardpbr") || matches("renderer3d") || matches("shadow")) {
            m_Pipeline = nullptr;
            m_VertexShader = nullptr;
            m_PixelShader = nullptr;
            m_ShadowPipeline = nullptr;
            m_ShadowMaskedPipeline = nullptr;
            m_ShadowMaskedBindingSetCache.clear();
            m_ShadowVertexShader = nullptr;
            m_ShadowMaskedVertexShader = nullptr;
            m_ShadowMaskedPixelShader = nullptr;
        }

        if (matches("deferred") || matches("gbuffer") || matches("lighting") || matches("cluster")) {
            m_DeferredLightingPipeline = nullptr;
            m_DeferredLighting_PS = nullptr;
            m_DeferredLightingBindingSet = nullptr;
            m_GBufferPipeline = nullptr;
            m_FallbackGBufferPipeline = nullptr;
            m_GBufferFallbackPS = nullptr;
            m_GBufferVS = nullptr;
            m_GBufferPS = nullptr;
            m_GBufferBindingSetCache.clear();
            m_ClusterCullingPipeline = nullptr;
            m_ClusterCullingCS = nullptr;
            m_ClusterCullingBindingSet = nullptr;
            m_EmissiveForwardPipeline = nullptr;
            m_EmissiveForwardPS = nullptr;
        m_TranslucentForwardPS = nullptr;
        m_TranslucentForwardPipeline = nullptr;
        m_AdditiveForwardPipeline = nullptr;
            m_FullscreenVS = nullptr;
        }

        if (matches("sky") || matches("procedural") || matches("atmosphere") || matches("cloud") || matches("fog")) {
            m_ProceduralSkyPipeline = nullptr;
            m_ProceduralSky_VS = nullptr;
            m_ProceduralSky_PS = nullptr;
            m_VolumetricCloudsPipeline = nullptr;
            m_VolumetricClouds_VS = nullptr;
            m_VolumetricClouds_PS = nullptr;
            m_VolumetricCloudsCombinePipeline = nullptr;
            m_VolumetricCloudsCombine_PS = nullptr;
            m_VolumetricFogPipeline = nullptr;
            m_VolumetricFog_VS = nullptr;
            m_VolumetricFog_PS = nullptr;
            m_VolumetricFogBlurPipeline = nullptr;
            m_VolumetricFogBlur_PS = nullptr;
            m_VolumetricFogCombinePipeline = nullptr;
            m_VolumetricFogCombine_PS = nullptr;
        }

        if (matches("postprocess") || matches("composite") || matches("bloom") || matches("taa") || matches("dof") || matches("motionblur")) {
            m_CompositePipeline = nullptr;
            m_CompositePS = nullptr;
            m_PostProcessVS = nullptr;
            m_BloomDownsamplePipeline = nullptr;
            m_BloomUpsamplePipeline = nullptr;
            m_BloomDownsampleComputePipeline = nullptr;
            m_BloomUpsampleComputePipeline = nullptr;
            m_BloomDownsamplePS = nullptr;
            m_BloomUpsamplePS = nullptr;
            m_BloomDownsampleCS = nullptr;
            m_BloomUpsampleCS = nullptr;
            m_TAAPipeline = nullptr;
            m_TAAPS = nullptr;
            m_TAAVS = nullptr;
            m_DoFPipeline = nullptr;
            m_DoF_PS = nullptr;
            m_MotionBlurPipeline = nullptr;
            m_MotionBlur_PS = nullptr;
        }

        if (matches("ssao")) {
            m_SSAOPipeline = nullptr;
            m_SSAOBlurPipeline = nullptr;
            m_SSAO_PS = nullptr;
            m_SSAOBlur_PS = nullptr;
            m_SSAOBindingSet = nullptr;
            m_SSAOBlurBindingSet = nullptr;
        }

        if (matches("ssr") || matches("ssgi")) {
            m_SSRPipeline = nullptr;
            m_SSRBlurPipeline = nullptr;
            m_SSRCombinePipeline = nullptr;
            m_SSR_VS = nullptr;
            m_SSR_PS = nullptr;
            m_SSRBlur_PS = nullptr;
            m_SSRCombine_PS = nullptr;
            m_SSGIPipeline = nullptr;
            m_SSGIBlurPipeline = nullptr;
            m_SSGI_VS = nullptr;
            m_SSGI_PS = nullptr;
            m_SSGIBlur_PS = nullptr;
        }

        if (matches("overlay") || matches("selection") || matches("gizmo") || matches("grid")) {
            m_SelectionSilhouettePipeline = nullptr;
            m_SelectionOutlinePipeline = nullptr;
            m_GizmoSolidPipeline = nullptr;
            m_GizmoXRayPipeline = nullptr;
            m_EditorGridPipeline = nullptr;
            m_SelectionSilhouette_PS = nullptr;
            m_SelectionSilhouette_VS = nullptr;
            m_SelectionOutline_PS = nullptr;
            m_SelectionOutline_VS = nullptr;
            m_EditorGrid_PS = nullptr;
        }

        if (matches("decal")) {
            for (auto& p : m_DecalPipelines) p = nullptr;
            m_DecalVS = nullptr;
            m_DecalPS = nullptr;
        }

        if (matches("subsurface") || matches("sss")) {
            m_SSSPipeline = nullptr;
            m_SSSPipelineX = nullptr;
            m_SSS_PS = nullptr;
        }

        if (matches("hiz") || matches("cull") || matches("meshlet") || matches("particle")) {
            m_HiZPipeline = nullptr;
            m_InstanceCullingPipeline = nullptr;
            m_MeshletCullPipeline = nullptr;
            m_ParticleSimulatePipeline = nullptr;
            m_ParticleRenderPipeline = nullptr;
        }

        if (matches("raytracing") || matches("rt")) {
            m_RayTracedShadowsPipeline = nullptr;
            m_RayTracedReflectionsPipeline = nullptr;
        }

        ResetTemporalHistory();
        ENG_CORE_INFO("[NVRHISceneRenderer] Stale PSOs invalidated for '{}'", shaderNameOrPath.empty() ? "all" : shaderNameOrPath);
    }

    void NVRHISceneRenderer::InvalidateGeometryCache() {
        m_GeometryCache.clear();
        m_GeometryRevisions.clear();
        m_BLASCache.clear();
        m_TLASAllocatedCapacity = 0;
        m_TLASBuilt = false;
        m_TLASForceRebuild = true;
        m_PrevTLASInstances.clear();
        m_RayTracedShadowsBindingSet = nullptr;
        m_RayTracedReflectionsBindingSet = nullptr;
        m_Stats.blasCount = 0;
        m_GBufferBindingSetCache.clear();
        m_BindingSetCache.clear();
    }

    void NVRHISceneRenderer::InvalidateMeshGeometry(const Ref<Mesh>& mesh) {
        if (!mesh) return;
        uint64_t key = (mesh->Handle != 0) ? static_cast<uint64_t>(mesh->Handle) : reinterpret_cast<uint64_t>(mesh.get());
        InvalidateMeshGeometry(key);
    }

    void NVRHISceneRenderer::InvalidateMeshGeometry(uint64_t key) {
        m_GeometryCache.erase(key);
        m_BLASCache.erase(key);
        m_Stats.blasCount = static_cast<uint32_t>(m_BLASCache.size());
    }

    glm::vec4 NVRHISceneRenderer::ComputeCascadeSplits(float nearPlane, float farPlane) {
        float maxDist = std::min(farPlane, m_CSMMaxDistance);
        if (maxDist <= nearPlane + 1.0f) {
            maxDist = nearPlane + 100.0f;
        }

        float lambda = glm::clamp(m_CSMSplitLambda, 0.0f, 1.0f);
        float ratio = maxDist / std::max(nearPlane, 0.001f);

        glm::vec4 splits(0.0f);
        for (uint32_t i = 1; i <= CASCADE_COUNT; ++i) {
            float p = static_cast<float>(i) / static_cast<float>(CASCADE_COUNT);
            float logSplit = nearPlane * std::pow(ratio, p);
            float uniformSplit = nearPlane + (maxDist - nearPlane) * p;
            float splitVal = lambda * logSplit + (1.0f - lambda) * uniformSplit;
            splits[i - 1] = splitVal;
        }
        return splits;
    }

    glm::mat4 NVRHISceneRenderer::ComputeCascadeLightSpaceMatrix(
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& lightDir,
        float cascadeNear,
        float cascadeFar
    ) {
        float tanHalfFovX = 1.0f;
        float tanHalfFovY = 1.0f;
        if (std::abs(proj[0][0]) > 0.0001f && std::abs(proj[1][1]) > 0.0001f) {
            tanHalfFovX = 1.0f / std::abs(proj[0][0]);
            tanHalfFovY = 1.0f / std::abs(proj[1][1]);
        }

        float xNear = cascadeNear * tanHalfFovX;
        float yNear = cascadeNear * tanHalfFovY;
        float zNear = -cascadeNear;

        float xFar = cascadeFar * tanHalfFovX;
        float yFar = cascadeFar * tanHalfFovY;
        float zFar = -cascadeFar;

        glm::vec4 frustumCornersVS[8] = {
            glm::vec4(-xNear, -yNear, zNear, 1.0f),
            glm::vec4( xNear, -yNear, zNear, 1.0f),
            glm::vec4(-xNear,  yNear, zNear, 1.0f),
            glm::vec4( xNear,  yNear, zNear, 1.0f),
            glm::vec4(-xFar,  -yFar,  zFar,  1.0f),
            glm::vec4( xFar,  -yFar,  zFar,  1.0f),
            glm::vec4(-xFar,   yFar,  zFar,  1.0f),
            glm::vec4( xFar,   yFar,  zFar,  1.0f)
        };

        glm::mat4 invView = glm::inverse(view);
        glm::vec3 frustumCornersWS[8];
        glm::vec3 center(0.0f);
        for (int i = 0; i < 8; ++i) {
            glm::vec4 pt = invView * frustumCornersVS[i];
            frustumCornersWS[i] = glm::vec3(pt);
            center += frustumCornersWS[i];
        }
        center /= 8.0f;

        float radius = 0.0f;
        for (int i = 0; i < 8; ++i) {
            radius = std::max(radius, glm::length(frustumCornersWS[i] - center));
        }
        radius = std::ceil(radius * 16.0f) / 16.0f;
        radius = std::max(radius, 1.0f);

        glm::vec3 normLightDir = glm::length(lightDir) > 0.001f ? glm::normalize(lightDir) : glm::vec3(0.0f, -1.0f, 0.0f);
        glm::vec3 lightUp = glm::vec3(0.0f, 1.0f, 0.0f);
        if (std::abs(glm::dot(normLightDir, lightUp)) > 0.99f) {
            lightUp = glm::vec3(0.0f, 0.0f, 1.0f);
        }

        // Pull the directional light frustum sufficiently far back so tall casters (trees, towers)
        // up-sun from Cascade 0 are not clipped by the shadow near plane while keeping XY texels tight.
        const float lightPullback = std::max(radius * 2.5f, 40.0f);
        glm::mat4 lightView = glm::lookAt(center - normLightDir * lightPullback, center, lightUp);

        // Texel Snapping in Light Space to eliminate edge crawling/swimming
        glm::vec4 centerLS = lightView * glm::vec4(center, 1.0f);
        float worldUnitsPerTexel = (2.0f * radius) / static_cast<float>(SHADOW_MAP_RESOLUTION);
        centerLS.x = std::floor(centerLS.x / worldUnitsPerTexel) * worldUnitsPerTexel;
        centerLS.y = std::floor(centerLS.y / worldUnitsPerTexel) * worldUnitsPerTexel;

        glm::vec3 snappedCenter = glm::vec3(glm::inverse(lightView) * centerLS);
        lightView = glm::lookAt(snappedCenter - normLightDir * lightPullback, snappedCenter, lightUp);

        glm::mat4 lightProj = glm::orthoRH_ZO(
            -radius, radius,
            -radius, radius,
            0.0f, lightPullback + std::max(radius * 2.0f, 30.0f)
        );

        return lightProj * lightView;
    }

    bool NVRHISceneRenderer::InitDefaultResources(nvrhi::ICommandList* cl) {
        auto dev = NVRHIContext::GetDevice();
        if (!dev || !cl) return false;

        if (!m_DefaultWhiteTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultWhiteTexture";
            m_DefaultWhiteTexture = dev->createTexture(desc);
            if (m_DefaultWhiteTexture) {
                uint32_t whitePixel = 0xFFFFFFFF;
                cl->writeTexture(m_DefaultWhiteTexture.Get(), 0, 0, &whitePixel, sizeof(uint32_t), 0);
            }
        }

        if (!m_DefaultFlatNormalTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultFlatNormalTexture";
            m_DefaultFlatNormalTexture = dev->createTexture(desc);
            if (m_DefaultFlatNormalTexture) {
                // (128, 128, 255, 255) -> tangent space normal (0, 0, 1)
                uint8_t normalPixel[4] = { 128, 128, 255, 255 };
                cl->writeTexture(m_DefaultFlatNormalTexture.Get(), 0, 0, normalPixel, sizeof(normalPixel), 0);
            }
        }

        if (!m_DefaultBlackTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultBlackTexture";
            m_DefaultBlackTexture = dev->createTexture(desc);
            if (m_DefaultBlackTexture) {
                uint32_t blackPixel = 0xFF000000;
                cl->writeTexture(m_DefaultBlackTexture.Get(), 0, 0, &blackPixel, sizeof(uint32_t), 0);
            }
        }

        if (!m_DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.addressU = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressV = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressW = nvrhi::SamplerAddressMode::Repeat;
            sDesc.maxAnisotropy = 4.0f;
            m_DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_PointClampSampler) {
            nvrhi::SamplerDesc pDesc;
            pDesc.setAllFilters(false);
            pDesc.addressU = nvrhi::SamplerAddressMode::Clamp;
            pDesc.addressV = nvrhi::SamplerAddressMode::Clamp;
            pDesc.addressW = nvrhi::SamplerAddressMode::Clamp;
            m_PointClampSampler = dev->createSampler(pDesc);
        }

        if (!m_ShadowDepthTexture) {
            nvrhi::TextureDesc shadowDesc;
            shadowDesc.width = SHADOW_MAP_RESOLUTION;
            shadowDesc.height = SHADOW_MAP_RESOLUTION;
            shadowDesc.arraySize = CASCADE_COUNT;
            shadowDesc.format = nvrhi::Format::D32;
            shadowDesc.dimension = nvrhi::TextureDimension::Texture2DArray;
            shadowDesc.isRenderTarget = true;
            shadowDesc.isShaderResource = true;
            shadowDesc.isTypeless = true;
            shadowDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            shadowDesc.keepInitialState = true;
            shadowDesc.debugName = "NVRHI_ShadowCascadeDepthArray";
            m_ShadowDepthTexture = dev->createTexture(shadowDesc);
            if (m_ShadowDepthTexture) {
                cl->clearDepthStencilTexture(m_ShadowDepthTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_ShadowDepthTexture) {
            for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
                if (!m_ShadowCascadeFramebuffers[c]) {
                    nvrhi::FramebufferDesc fbDesc;
                    fbDesc.setDepthAttachment(
                        m_ShadowDepthTexture.Get(),
                        nvrhi::TextureSubresourceSet().setArraySlices(c, 1)
                    );
                    m_ShadowCascadeFramebuffers[c] = dev->createFramebuffer(fbDesc);
                }
            }
            m_ShadowFramebuffer = m_ShadowCascadeFramebuffers[0];
        }

        if (!m_DefaultShadowTextureArray) {
            nvrhi::TextureDesc dummyDesc;
            dummyDesc.width = 1;
            dummyDesc.height = 1;
            dummyDesc.arraySize = CASCADE_COUNT;
            dummyDesc.format = nvrhi::Format::D32;
            dummyDesc.dimension = nvrhi::TextureDimension::Texture2DArray;
            dummyDesc.isRenderTarget = true;
            dummyDesc.isShaderResource = true;
            dummyDesc.isTypeless = true;
            dummyDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            dummyDesc.keepInitialState = true;
            dummyDesc.debugName = "NVRHI_DefaultShadowCascadeArray";
            m_DefaultShadowTextureArray = dev->createTexture(dummyDesc);
            if (m_DefaultShadowTextureArray) {
                cl->clearDepthStencilTexture(m_DefaultShadowTextureArray.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (!m_SpotShadowDepthTexture) {
            nvrhi::TextureDesc spotDesc;
            spotDesc.width = SPOT_SHADOW_MAP_RESOLUTION;
            spotDesc.height = SPOT_SHADOW_MAP_RESOLUTION;
            spotDesc.format = nvrhi::Format::D32;
            spotDesc.dimension = nvrhi::TextureDimension::Texture2D;
            spotDesc.isRenderTarget = true;
            spotDesc.isShaderResource = true;
            spotDesc.isTypeless = true;
            spotDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            spotDesc.keepInitialState = true;
            spotDesc.debugName = "NVRHI_SpotShadowDepthTexture";
            m_SpotShadowDepthTexture = dev->createTexture(spotDesc);
            if (m_SpotShadowDepthTexture) {
                cl->clearDepthStencilTexture(m_SpotShadowDepthTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_SpotShadowDepthTexture && !m_SpotShadowFramebuffer) {
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.setDepthAttachment(m_SpotShadowDepthTexture.Get());
            m_SpotShadowFramebuffer = dev->createFramebuffer(fbDesc);
        }

        if (!m_PointShadowTexture) {
            nvrhi::TextureDesc pointDesc;
            pointDesc.width = POINT_SHADOW_MAP_RESOLUTION;
            pointDesc.height = POINT_SHADOW_MAP_RESOLUTION;
            pointDesc.arraySize = 6;
            pointDesc.dimension = nvrhi::TextureDimension::TextureCube;
            pointDesc.format = nvrhi::Format::D32;
            pointDesc.isRenderTarget = true;
            pointDesc.isShaderResource = true;
            pointDesc.isTypeless = true;
            pointDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            pointDesc.keepInitialState = true;
            pointDesc.debugName = "NVRHI_PointShadowCubeTexture";
            m_PointShadowTexture = dev->createTexture(pointDesc);
            if (m_PointShadowTexture) {
                cl->clearDepthStencilTexture(m_PointShadowTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_PointShadowTexture && !m_PointShadowFaceFramebuffers[0]) {
            for (uint32_t face = 0; face < 6; ++face) {
                nvrhi::FramebufferDesc fbDesc;
                fbDesc.setDepthAttachment(
                    m_PointShadowTexture.Get(),
                    nvrhi::TextureSubresourceSet().setArraySlices(face, 1)
                );
                m_PointShadowFaceFramebuffers[face] = dev->createFramebuffer(fbDesc);
            }
        }

        if (!m_SpotShadowArrayTexture) {
            nvrhi::TextureDesc spotArrDesc;
            spotArrDesc.width = SPOT_SHADOW_MAP_RESOLUTION;
            spotArrDesc.height = SPOT_SHADOW_MAP_RESOLUTION;
            spotArrDesc.arraySize = MAX_SHADOW_SPOT_LIGHTS;
            spotArrDesc.dimension = nvrhi::TextureDimension::Texture2DArray;
            spotArrDesc.format = nvrhi::Format::D32;
            spotArrDesc.isRenderTarget = true;
            spotArrDesc.isShaderResource = true;
            spotArrDesc.isTypeless = true;
            spotArrDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            spotArrDesc.keepInitialState = true;
            spotArrDesc.debugName = "NVRHI_SpotShadowTextureArray";
            m_SpotShadowArrayTexture = dev->createTexture(spotArrDesc);
            if (m_SpotShadowArrayTexture) {
                cl->clearDepthStencilTexture(m_SpotShadowArrayTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_SpotShadowArrayTexture && !m_SpotShadowArrayFramebuffers[0]) {
            for (uint32_t i = 0; i < MAX_SHADOW_SPOT_LIGHTS; ++i) {
                nvrhi::FramebufferDesc fbDesc;
                fbDesc.setDepthAttachment(
                    m_SpotShadowArrayTexture.Get(),
                    nvrhi::TextureSubresourceSet().setArraySlices(i, 1)
                );
                m_SpotShadowArrayFramebuffers[i] = dev->createFramebuffer(fbDesc);
            }
        }

        if (!m_PointShadowArrayTexture) {
            nvrhi::TextureDesc pointArrDesc;
            pointArrDesc.width = POINT_SHADOW_MAP_RESOLUTION;
            pointArrDesc.height = POINT_SHADOW_MAP_RESOLUTION;
            pointArrDesc.arraySize = MAX_SHADOW_POINT_LIGHTS * 6;
            pointArrDesc.dimension = nvrhi::TextureDimension::TextureCubeArray;
            pointArrDesc.format = nvrhi::Format::D32;
            pointArrDesc.isRenderTarget = true;
            pointArrDesc.isShaderResource = true;
            pointArrDesc.isTypeless = true;
            pointArrDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            pointArrDesc.keepInitialState = true;
            pointArrDesc.debugName = "NVRHI_PointShadowCubeArrayTexture";
            m_PointShadowArrayTexture = dev->createTexture(pointArrDesc);
            if (m_PointShadowArrayTexture) {
                cl->clearDepthStencilTexture(m_PointShadowArrayTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_PointShadowArrayTexture && !m_PointShadowArrayFaceFramebuffers[0][0]) {
            for (uint32_t i = 0; i < MAX_SHADOW_POINT_LIGHTS; ++i) {
                for (uint32_t face = 0; face < 6; ++face) {
                    nvrhi::FramebufferDesc fbDesc;
                    fbDesc.setDepthAttachment(
                        m_PointShadowArrayTexture.Get(),
                        nvrhi::TextureSubresourceSet().setArraySlices(i * 6 + face, 1)
                    );
                    m_PointShadowArrayFaceFramebuffers[i][face] = dev->createFramebuffer(fbDesc);
                }
            }
        }

        if (!m_ShadowComparisonSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Border);
            sDesc.setBorderColor(nvrhi::Color(1.0f, 1.0f, 1.0f, 1.0f));
            sDesc.setReductionType(nvrhi::SamplerReductionType::Comparison);
            m_ShadowComparisonSampler = dev->createSampler(sDesc);
        }

        InitIBLResources(cl);

        return m_DefaultWhiteTexture && m_DefaultFlatNormalTexture && m_DefaultBlackTexture &&
               m_DefaultSampler && m_ShadowDepthTexture && m_ShadowFramebuffer &&
               m_SpotShadowDepthTexture && m_SpotShadowFramebuffer &&
               m_SpotShadowArrayTexture && m_SpotShadowArrayFramebuffers[0] &&
               m_PointShadowTexture && m_PointShadowFaceFramebuffers[0] &&
               m_PointShadowArrayTexture && m_PointShadowArrayFaceFramebuffers[0][0] &&
               m_ShadowComparisonSampler &&
               m_BRDFLutTexture && m_IrradianceTexture && m_PrefilterEnvTexture;
    }

    namespace {
        static float RadicalInverse_VdC(uint32_t bits) {
            bits = (bits << 16u) | (bits >> 16u);
            bits = ((bits & 0x55555555u) << 1u) | ((bits & 0xAAAAAAAAu) >> 1u);
            bits = ((bits & 0x33333333u) << 2u) | ((bits & 0xCCCCCCCCu) >> 2u);
            bits = ((bits & 0x0F0F0F0Fu) << 4u) | ((bits & 0xF0F0F0F0u) >> 4u);
            bits = ((bits & 0x00FF00FFu) << 8u) | ((bits & 0xFF00FF00u) >> 8u);
            return float(bits) * 2.3283064365386963e-10f;
        }

        static glm::vec2 Hammersley(uint32_t i, uint32_t N) {
            return glm::vec2(float(i) / float(N), RadicalInverse_VdC(i));
        }

        static glm::vec3 ImportanceSampleGGX(glm::vec2 Xi, glm::vec3 N, float roughness) {
            float a = roughness * roughness;
            float phi = 2.0f * 3.14159265359f * Xi.x;
            float cosTheta = sqrt((1.0f - Xi.y) / (1.0f + (a * a - 1.0f) * Xi.y));
            float sinTheta = sqrt(std::max(0.0f, 1.0f - cosTheta * cosTheta));
            glm::vec3 H(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
            glm::vec3 up = abs(N.z) < 0.999f ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(1.0f, 0.0f, 0.0f);
            glm::vec3 tangent = glm::normalize(glm::cross(up, N));
            glm::vec3 bitangent = glm::cross(N, tangent);
            return tangent * H.x + bitangent * H.y + N * H.z;
        }

        static float GeometrySchlickGGX_IBL(float NdotV, float roughness) {
            float a = roughness;
            float k = (a * a) / 2.0f;
            return NdotV / (NdotV * (1.0f - k) + k);
        }

        static float GeometrySmith_IBL(glm::vec3 N, glm::vec3 V, glm::vec3 L, float roughness) {
            float NdotV = std::max(dot(N, V), 0.0f);
            float NdotL = std::max(dot(N, L), 0.0f);
            return GeometrySchlickGGX_IBL(NdotV, roughness) * GeometrySchlickGGX_IBL(NdotL, roughness);
        }

        static glm::vec2 IntegrateBRDF(float NdotV, float roughness) {
            glm::vec3 V(sqrt(std::max(0.0f, 1.0f - NdotV * NdotV)), 0.0f, NdotV);
            float A = 0.0f;
            float B = 0.0f;
            glm::vec3 N(0.0f, 0.0f, 1.0f);
            const uint32_t SAMPLE_COUNT = 256u;
            for (uint32_t i = 0u; i < SAMPLE_COUNT; ++i) {
                glm::vec2 Xi = Hammersley(i, SAMPLE_COUNT);
                glm::vec3 H = ImportanceSampleGGX(Xi, N, roughness);
                glm::vec3 L = glm::normalize(2.0f * dot(V, H) * H - V);
                float NdotL = std::max(L.z, 0.0f);
                float NdotH = std::max(H.z, 0.0f);
                float VdotH = std::max(dot(V, H), 0.0f);
                if (NdotL > 0.0f) {
                    float G = GeometrySmith_IBL(N, V, L, roughness);
                    float G_Vis = (G * VdotH) / (NdotH * NdotV + 1e-5f);
                    float Fc = pow(1.0f - VdotH, 5.0f);
                    A += (1.0f - Fc) * G_Vis;
                    B += Fc * G_Vis;
                }
            }
            return glm::vec2(A / float(SAMPLE_COUNT), B / float(SAMPLE_COUNT));
        }

        static glm::vec3 GetCubeDirection(uint32_t face, float u, float v) {
            glm::vec3 dir(0.0f);
            switch (face) {
                case 0: dir = glm::vec3( 1.0f,   -v,   -u); break; // +X
                case 1: dir = glm::vec3(-1.0f,   -v,    u); break; // -X
                case 2: dir = glm::vec3(    u, 1.0f,    v); break; // +Y
                case 3: dir = glm::vec3(    u,-1.0f,   -v); break; // -Y
                case 4: dir = glm::vec3(    u,   -v, 1.0f); break; // +Z
                case 5: dir = glm::vec3(   -u,   -v,-1.0f); break; // -Z
            }
            return glm::normalize(dir);
        }
    }

    namespace {
        static nvrhi::TextureHandle s_SharedBRDFLutTexture = nullptr;
        static nvrhi::IDevice* s_SharedBRDFLutDevice = nullptr;
    }

    void NVRHISceneRenderer::ShutdownStaticResources() {
        s_SharedBRDFLutTexture = nullptr;
        s_SharedBRDFLutDevice = nullptr;
    }

    namespace {
        struct NVRHISceneRendererShutdownRegistrar {
            NVRHISceneRendererShutdownRegistrar() {
                NVRHIDeviceManager::RegisterSceneRendererShutdownCallback(&NVRHISceneRenderer::ShutdownStaticResources);
            }
            ~NVRHISceneRendererShutdownRegistrar() {
                NVRHIDeviceManager::RegisterSceneRendererShutdownCallback(nullptr);
            }
        };
        static NVRHISceneRendererShutdownRegistrar s_SceneRendererShutdownRegistrar;
    }

    void NVRHISceneRenderer::InitIBLResources(nvrhi::ICommandList* cl) {
        auto dev = NVRHIContext::GetDevice();
        if (!dev || !cl) return;

        // 1. 2D BRDF LUT Texture (128 x 128 RGBA8_UNORM)
        if (!m_BRDFLutTexture) {
            if (s_SharedBRDFLutTexture && s_SharedBRDFLutDevice == dev) {
                m_BRDFLutTexture = s_SharedBRDFLutTexture;
            } else {
                s_SharedBRDFLutTexture = nullptr;
                s_SharedBRDFLutDevice = nullptr;

                const uint32_t LUT_SIZE = 128;
                nvrhi::TextureDesc desc;
                desc.width = LUT_SIZE;
                desc.height = LUT_SIZE;
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "NVRHI_IBL_BRDF_LUT";
                m_BRDFLutTexture = dev->createTexture(desc);

                if (m_BRDFLutTexture) {
                    std::vector<uint8_t> lutData(LUT_SIZE * LUT_SIZE * 4);
                    for (uint32_t y = 0; y < LUT_SIZE; ++y) {
                        float roughness = std::max((float(y) + 0.5f) / float(LUT_SIZE), 0.001f);
                        for (uint32_t x = 0; x < LUT_SIZE; ++x) {
                            float NoV = std::max((float(x) + 0.5f) / float(LUT_SIZE), 0.001f);
                            glm::vec2 res = IntegrateBRDF(NoV, roughness);
                            uint32_t idx = (y * LUT_SIZE + x) * 4;
                            lutData[idx + 0] = static_cast<uint8_t>(std::clamp(res.x * 255.0f, 0.0f, 255.0f));
                            lutData[idx + 1] = static_cast<uint8_t>(std::clamp(res.y * 255.0f, 0.0f, 255.0f));
                            lutData[idx + 2] = 0;
                            lutData[idx + 3] = 255;
                        }
                    }
                    cl->writeTexture(m_BRDFLutTexture.Get(), 0, 0, lutData.data(), LUT_SIZE * 4, 0);
                    s_SharedBRDFLutTexture = m_BRDFLutTexture;
                    s_SharedBRDFLutDevice = dev;
                }
            }
        }

        // 2. Irradiance Cubemap (32 x 32, 6 faces, 1 mip)
        if (!m_IrradianceTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 32;
            desc.height = 32;
            desc.arraySize = 6;
            desc.mipLevels = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::TextureCube;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_IBL_IrradianceCube";
            m_IrradianceTexture = dev->createTexture(desc);
        }

        // 3. Prefiltered Radiance Cubemap (64 x 64, 6 faces, 5 mips)
        if (!m_PrefilterEnvTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 64;
            desc.height = 64;
            desc.arraySize = 6;
            desc.mipLevels = 5;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::TextureCube;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_IBL_PrefilterCube";
            m_PrefilterEnvTexture = dev->createTexture(desc);
        }

        if (!m_CurrentBoundIrradiance) m_CurrentBoundIrradiance = m_IrradianceTexture.Get();
        if (!m_CurrentBoundPrefilter) m_CurrentBoundPrefilter = m_PrefilterEnvTexture.Get();
    }

    void NVRHISceneRenderer::UpdateDefaultIBLTextures(
        nvrhi::ICommandList* cl,
        const glm::vec3& sunDir,
        const glm::vec3& sunColor,
        const glm::vec3& ambientColor,
        const glm::vec3& skyTint,
        const glm::vec3& horizonTint
    ) {
        if (!cl || !m_IrradianceTexture || !m_PrefilterEnvTexture) return;

        auto EvaluateSkyRadiance = [&](const glm::vec3& dir, float roughness) -> glm::vec3 {
            float elevation = dir.y;
            glm::vec3 sky;
            if (elevation >= 0.0f) {
                float t = std::pow(std::clamp(elevation, 0.0f, 1.0f), 0.5f);
                sky = glm::mix(horizonTint * 0.75f, skyTint * 1.15f, t);
            } else {
                float t = std::clamp(-elevation, 0.0f, 1.0f);
                sky = glm::mix(horizonTint * 0.75f, ambientColor * 0.45f, t);
            }

            // Directional sun contribution
            glm::vec3 toSun = glm::normalize(-sunDir);
            float sunDot = std::max(glm::dot(dir, toSun), 0.0f);
            if (sunDot > 0.0f) {
                float sunPower = glm::mix(256.0f, 2.0f, roughness);
                float sunIntensity = glm::mix(2.5f, 0.35f, roughness);
                sky += sunColor * std::pow(sunDot, sunPower) * sunIntensity;
            }
            sky += ambientColor * 0.55f;
            return glm::clamp(sky, glm::vec3(0.0f), glm::vec3(1.0f));
        };

        // Populate Irradiance Map (32 x 32)
        const uint32_t IRRAD_SIZE = 32;
        for (uint32_t face = 0; face < 6; ++face) {
            std::vector<uint8_t> facePixels(IRRAD_SIZE * IRRAD_SIZE * 4);
            for (uint32_t y = 0; y < IRRAD_SIZE; ++y) {
                float v = (float(y) + 0.5f) / float(IRRAD_SIZE) * 2.0f - 1.0f;
                for (uint32_t x = 0; x < IRRAD_SIZE; ++x) {
                    float u = (float(x) + 0.5f) / float(IRRAD_SIZE) * 2.0f - 1.0f;
                    glm::vec3 N = GetCubeDirection(face, u, v);
                    float hemi = std::clamp(N.y * 0.5f + 0.5f, 0.0f, 1.0f);
                    glm::vec3 diff = glm::mix(ambientColor * 0.5f, skyTint * 0.85f + ambientColor * 0.5f, hemi);
                    float sunNdotL = std::max(glm::dot(N, glm::normalize(-sunDir)), 0.0f);
                    diff += sunColor * (sunNdotL * 0.25f);
                    diff = glm::clamp(diff, glm::vec3(0.0f), glm::vec3(1.0f));

                    uint32_t idx = (y * IRRAD_SIZE + x) * 4;
                    facePixels[idx + 0] = static_cast<uint8_t>(diff.r * 255.0f);
                    facePixels[idx + 1] = static_cast<uint8_t>(diff.g * 255.0f);
                    facePixels[idx + 2] = static_cast<uint8_t>(diff.b * 255.0f);
                    facePixels[idx + 3] = 255;
                }
            }
            cl->writeTexture(m_IrradianceTexture.Get(), face, 0, facePixels.data(), IRRAD_SIZE * 4, 0);
        }

        // Populate Prefilter Radiance Map (64 x 64 across 5 mips)
        for (uint32_t mip = 0; mip < 5; ++mip) {
            uint32_t mipDim = 64 >> mip;
            float roughness = float(mip) / 4.0f;
            for (uint32_t face = 0; face < 6; ++face) {
                std::vector<uint8_t> facePixels(mipDim * mipDim * 4);
                for (uint32_t y = 0; y < mipDim; ++y) {
                    float v = (float(y) + 0.5f) / float(mipDim) * 2.0f - 1.0f;
                    for (uint32_t x = 0; x < mipDim; ++x) {
                        float u = (float(x) + 0.5f) / float(mipDim) * 2.0f - 1.0f;
                        glm::vec3 R = GetCubeDirection(face, u, v);
                        glm::vec3 rad = EvaluateSkyRadiance(R, roughness);

                        uint32_t idx = (y * mipDim + x) * 4;
                        facePixels[idx + 0] = static_cast<uint8_t>(rad.r * 255.0f);
                        facePixels[idx + 1] = static_cast<uint8_t>(rad.g * 255.0f);
                        facePixels[idx + 2] = static_cast<uint8_t>(rad.b * 255.0f);
                        facePixels[idx + 3] = 255;
                    }
                }
                cl->writeTexture(m_PrefilterEnvTexture.Get(), face, mip, facePixels.data(), mipDim * 4, 0);
            }
        }

        m_LastIBLSunDir = sunDir;
        m_LastIBLSunColor = sunColor;
        m_LastIBLAmbient = ambientColor;
        m_IBLTexturesInitialized = true;
    }

    nvrhi::TextureHandle NVRHISceneRenderer::GetOrCreateTexture(
        AssetHandle handle,
        nvrhi::ICommandList* cl,
        bool sRGB
    ) {
        if (!handle || !cl) return nullptr;

        uint64_t key = handle;
        const uint64_t currentRev = AssetManager::GetHandleRevision(handle);
        auto it = m_TextureCache.find(key);
        if (it != m_TextureCache.end()) {
            auto revIt = m_TextureRevisions.find(key);
            if (revIt != m_TextureRevisions.end() && revIt->second == currentRev) {
                return it->second;
            }
            // Texture handle reloaded: evict stale GPU texture + any cached binding sets referencing it
            m_TextureCache.erase(it);
            m_TextureRevisions.erase(key);
            m_BindingSetCache.clear();
            m_ShadowMaskedBindingSetCache.clear();
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        std::string rawPath = AssetManager::GetPath(handle);
        if (rawPath.empty()) return nullptr;

        // Unified Source -> Cooked DDS resolution: if a source texture (.png/.jpg/.tga) has a
        // cooked .dds companion (via .meta CompressedDDSPath or sibling .dds), upload it directly.
        if (!TextureCompression::IsDDSFile(rawPath)) {
            std::string cookedDDS;
            auto metaBytes = VFS::ReadFile(rawPath + ".meta");
            if (!metaBytes.empty()) {
                try {
                    auto j = nlohmann::json::parse(metaBytes.begin(), metaBytes.end());
                    if (j.contains("CompressedDDSPath") && j["CompressedDDSPath"].is_string()) {
                        std::string candidate = VFS::ToVirtualPath(j["CompressedDDSPath"].get<std::string>());
                        if (VFS::Exists(candidate)) cookedDDS = std::move(candidate);
                    }
                } catch (...) {}
            }
            if (cookedDDS.empty()) {
                std::string sibling = std::filesystem::path(rawPath).replace_extension(".dds").generic_string();
                if (VFS::Exists(sibling)) cookedDDS = std::move(sibling);
            }
            if (!cookedDDS.empty()) {
                rawPath = std::move(cookedDDS);
            }
        }

        // Native GPU block-compressed .dds path (BC7/BC5/BC4/BC3/BC1 with mipmaps, zero CPU decompression in VRAM)
        if (TextureCompression::IsDDSFile(rawPath)) {
            DDSImageData dds;
            if (TextureCompression::ParseDDSFile(rawPath, dds) && dds.IsValid()) {
                nvrhi::Format ddsFormat = sRGB ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
                switch (dds.Format) {
                    case ETextureCompressFormat::BC1_UNORM:
                    case ETextureCompressFormat::BC1_UNORM_SRGB:
                        ddsFormat = (sRGB || dds.IsSRGB) ? nvrhi::Format::BC1_UNORM_SRGB : nvrhi::Format::BC1_UNORM;
                        break;
                    case ETextureCompressFormat::BC3_UNORM:
                    case ETextureCompressFormat::BC3_UNORM_SRGB:
                        ddsFormat = (sRGB || dds.IsSRGB) ? nvrhi::Format::BC3_UNORM_SRGB : nvrhi::Format::BC3_UNORM;
                        break;
                    case ETextureCompressFormat::BC4_UNORM:
                        ddsFormat = nvrhi::Format::BC4_UNORM;
                        break;
                    case ETextureCompressFormat::BC5_UNORM:
                        ddsFormat = nvrhi::Format::BC5_UNORM;
                        break;
                    case ETextureCompressFormat::BC7_UNORM:
                    case ETextureCompressFormat::BC7_UNORM_SRGB:
                        ddsFormat = (sRGB || dds.IsSRGB) ? nvrhi::Format::BC7_UNORM_SRGB : nvrhi::Format::BC7_UNORM;
                        break;
                    case ETextureCompressFormat::RGBA8_UNORM:
                    case ETextureCompressFormat::RGBA8_UNORM_SRGB:
                        ddsFormat = (sRGB || dds.IsSRGB) ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
                        break;
                    default:
                        break;
                }

                nvrhi::TextureDesc ddsDesc;
                ddsDesc.width = dds.Width;
                ddsDesc.height = dds.Height;
                ddsDesc.mipLevels = dds.MipCount;
                ddsDesc.format = ddsFormat;
                ddsDesc.dimension = nvrhi::TextureDimension::Texture2D;
                ddsDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                ddsDesc.keepInitialState = true;
                ddsDesc.debugName = "NVRHI_DDS_" + std::to_string(handle);

                auto ddsTex = dev->createTexture(ddsDesc);
                if (ddsTex) {
                    for (uint32_t mip = 0; mip < dds.MipCount; ++mip) {
                        const auto& level = dds.Mips[mip];
                        cl->writeTexture(ddsTex.Get(), 0, mip, dds.Payload.data() + level.DataOffset, level.RowPitch, 0);
                    }
                    m_TextureCache[key] = ddsTex;
                    m_TextureRevisions[key] = currentRev;
                    return ddsTex;
                }
            }
        }

        int width = 0, height = 0;
        stbi_uc* data = LoadNVRHITextureRGBA(rawPath, width, height);

        if (!data || width <= 0 || height <= 0) {
            if (data) stbi_image_free(data);
            return nullptr;
        }

        nvrhi::TextureDesc desc;
        desc.width = static_cast<uint32_t>(width);
        desc.height = static_cast<uint32_t>(height);
        desc.format = sRGB ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
        desc.dimension = nvrhi::TextureDimension::Texture2D;
        desc.initialState = nvrhi::ResourceStates::ShaderResource;
        desc.keepInitialState = true;
        desc.debugName = "NVRHI_Tex_" + std::to_string(handle);

        auto nvrhiTex = dev->createTexture(desc);
        if (nvrhiTex) {
            cl->writeTexture(nvrhiTex.Get(), 0, 0, data, static_cast<size_t>(width * 4), 0);
            m_TextureCache[key] = nvrhiTex;
            m_TextureRevisions[key] = currentRev;
        }

        stbi_image_free(data);
        return nvrhiTex;
    }

    nvrhi::BindingSetHandle NVRHISceneRenderer::GetOrCreateBindingSet(
        nvrhi::ITexture* albedo,
        nvrhi::ITexture* normal,
        nvrhi::ITexture* rough,
        nvrhi::ITexture* metal,
        nvrhi::ITexture* emissive
    ) {
        if (!m_BindingLayout) return nullptr;

        MaterialBindingKey key{ albedo, normal, rough, metal, emissive };
        auto it = m_BindingSetCache.find(key);
        if (it != m_BindingSetCache.end()) {
            return it->second;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_ObjectCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_MaterialCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, albedo));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, normal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, rough));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, metal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissive));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, m_ShadowDepthTexture ? m_ShadowDepthTexture.Get() : (m_DefaultShadowTextureArray ? m_DefaultShadowTextureArray.Get() : m_DefaultWhiteTexture.Get())));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(6, m_SpotShadowDepthTexture ? m_SpotShadowDepthTexture.Get() : m_DefaultWhiteTexture.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(7, m_PointShadowTexture ? m_PointShadowTexture.Get() : m_DefaultWhiteTexture.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_ShadowComparisonSampler ? m_ShadowComparisonSampler.Get() : m_DefaultSampler.Get()));

        auto set = dev->createBindingSet(setDesc, m_BindingLayout.Get());
        if (set) {
            m_BindingSetCache[key] = set;
        }
        return set;
    }

    nvrhi::BindingLayoutHandle NVRHISceneRenderer::CreateBindingLayout(nvrhi::IDevice* dev, const nvrhi::BindingLayoutDesc& desc) {
        if (!dev) dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        return NVRHIPipelineCache::Get().GetOrCreateBindingLayout(dev, desc);
    }

    bool NVRHISceneRenderer::InitPipelines(NVRHIViewport* viewport) {
        if (!viewport || !viewport->GetFramebuffer()) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadStandardPBRSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        ShaderCompileOptions vsOpt;
        vsOpt.source = hlslSource;
        vsOpt.entryPoint = "mainVS";
        vsOpt.stage = nvrhi::ShaderType::Vertex;
        vsOpt.targetBackend = backend;
        vsOpt.debugName = "StandardPBR_VS";

        ShaderCompileOptions psOpt;
        psOpt.source = hlslSource;
        psOpt.entryPoint = "mainPS";
        psOpt.stage = nvrhi::ShaderType::Pixel;
        psOpt.targetBackend = backend;
        psOpt.debugName = "StandardPBR_PS";

        m_VertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, vsOpt);
        m_PixelShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, psOpt);

        if (!m_VertexShader || !m_PixelShader) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile StandardPBR shaders.");
            return false;
        }

        nvrhi::VertexAttributeDesc attributes[] = {
            nvrhi::VertexAttributeDesc()
                .setName("POSITION")
                .setFormat(nvrhi::Format::RGB32_FLOAT)
                .setOffset(static_cast<uint32_t>(offsetof(Vertex, Position)))
                .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
            nvrhi::VertexAttributeDesc()
                .setName("NORMAL")
                .setFormat(nvrhi::Format::RGB32_FLOAT)
                .setOffset(static_cast<uint32_t>(offsetof(Vertex, Normal)))
                .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
            nvrhi::VertexAttributeDesc()
                .setName("TEXCOORD")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setOffset(static_cast<uint32_t>(offsetof(Vertex, TexCoord)))
                .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
            nvrhi::VertexAttributeDesc()
                .setName("TANGENT")
                .setFormat(nvrhi::Format::RGB32_FLOAT)
                .setOffset(static_cast<uint32_t>(offsetof(Vertex, Tangent)))
                .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
            nvrhi::VertexAttributeDesc()
                .setName("BINORMAL")
                .setFormat(nvrhi::Format::RGB32_FLOAT)
                .setOffset(static_cast<uint32_t>(offsetof(Vertex, Bitangent)))
                .setElementStride(static_cast<uint32_t>(sizeof(Vertex)))
        };

        if (!m_InputLayout) {
            m_InputLayout = dev->createInputLayout(attributes, 5, m_VertexShader.Get());
            if (!m_InputLayout) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create InputLayout.");
                return false;
            }
        }

        if (!m_BindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(6));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(7));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));
            m_BindingLayout = CreateBindingLayout(dev, layoutDesc);

            if (!m_BindingLayout) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create BindingLayout.");
                return false;
            }
        }

        m_PipelineDesc = nvrhi::GraphicsPipelineDesc();
        m_PipelineDesc.setInputLayout(m_InputLayout.Get());
        m_PipelineDesc.setVertexShader(m_VertexShader.Get());
        m_PipelineDesc.setPixelShader(m_PixelShader.Get());
        m_PipelineDesc.addBindingLayout(m_BindingLayout.Get());
        m_PipelineDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

        nvrhi::RenderState renderState;
        renderState.rasterState.setCullNone();
        renderState.depthStencilState.setDepthTestEnable(true);
        renderState.depthStencilState.setDepthWriteEnable(true);
        renderState.depthStencilState.setDepthFunc(m_ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
        m_PipelineDesc.setRenderState(renderState);

        m_CurrentFramebufferInfo = viewport->GetFramebuffer()->getFramebufferInfo();
        m_Pipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
            dev,
            m_PipelineDesc,
            m_CurrentFramebufferInfo
        );

        if (!m_Pipeline) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create main GraphicsPipeline.");
            return false;
        }

        // Initialize Directional Light Shadow Pipeline
        ShaderCompileOptions shadowVsOpt;
        shadowVsOpt.source = hlslSource;
        shadowVsOpt.entryPoint = "shadowVS";
        shadowVsOpt.stage = nvrhi::ShaderType::Vertex;
        shadowVsOpt.targetBackend = backend;
        shadowVsOpt.debugName = "StandardPBR_ShadowVS";

        m_ShadowVertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, shadowVsOpt);
        if (!m_ShadowVertexShader) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile shadow vertex shader.");
            return false;
        }

        if (!m_ShadowTransformsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(glm::mat4);
            bDesc.structStride = sizeof(glm::mat4);
            bDesc.debugName = "NVRHI_ShadowTransformsBuffer";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            bDesc.keepInitialState = true;
            m_ShadowTransformsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_ShadowBindingLayout) {
            nvrhi::BindingLayoutDesc shadowLayoutDesc;
            shadowLayoutDesc.visibility = nvrhi::ShaderType::Vertex;
            shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
            if (m_ShadowTransformsBuffer) {
                shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));
            }
            m_ShadowBindingLayout = CreateBindingLayout(dev, shadowLayoutDesc);
            if (!m_ShadowBindingLayout) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create shadow BindingLayout.");
                return false;
            }
        }

        if (!m_ShadowBindingSet) {
            nvrhi::BindingSetDesc shadowSetDesc;
            shadowSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
            shadowSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_ObjectCB.Get()));
            if (m_ShadowTransformsBuffer) {
                shadowSetDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_ShadowTransformsBuffer.Get()));
            }
            m_ShadowBindingSet = dev->createBindingSet(shadowSetDesc, m_ShadowBindingLayout.Get());
            if (!m_ShadowBindingSet) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create shadow BindingSet.");
                return false;
            }
        }

        if (m_ShadowFramebuffer) {
            nvrhi::GraphicsPipelineDesc shadowPipeDesc;
            shadowPipeDesc.setInputLayout(m_InputLayout.Get());
            shadowPipeDesc.setVertexShader(m_ShadowVertexShader.Get());
            shadowPipeDesc.setPixelShader(nullptr);
            shadowPipeDesc.addBindingLayout(m_ShadowBindingLayout.Get());
            shadowPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState shadowRenderState;
            shadowRenderState.rasterState.setCullNone();
            shadowRenderState.rasterState.depthBias = 100;
            shadowRenderState.rasterState.slopeScaledDepthBias = 2.0f;
            shadowRenderState.depthStencilState.setDepthTestEnable(true);
            shadowRenderState.depthStencilState.setDepthWriteEnable(true);
            shadowRenderState.depthStencilState.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
            shadowPipeDesc.setRenderState(shadowRenderState);

            m_ShadowPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                shadowPipeDesc,
                m_ShadowFramebuffer->getFramebufferInfo(),
                0x534841444F57ULL
            );

            // Masked Alpha-Cutout Shadow Pipeline (for foliage leaves, grass, fences, etc.)
            ShaderCompileOptions maskedVsOpt;
            maskedVsOpt.source = hlslSource;
            maskedVsOpt.entryPoint = "shadowMaskedVS";
            maskedVsOpt.stage = nvrhi::ShaderType::Vertex;
            maskedVsOpt.targetBackend = backend;
            maskedVsOpt.debugName = "StandardPBR_ShadowMaskedVS";
            m_ShadowMaskedVertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, maskedVsOpt);

            ShaderCompileOptions maskedPsOpt;
            maskedPsOpt.source = hlslSource;
            maskedPsOpt.entryPoint = "shadowMaskedPS";
            maskedPsOpt.stage = nvrhi::ShaderType::Pixel;
            maskedPsOpt.targetBackend = backend;
            maskedPsOpt.debugName = "StandardPBR_ShadowMaskedPS";
            m_ShadowMaskedPixelShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, maskedPsOpt);

            if (!m_ShadowMaskedBindingLayout) {
                nvrhi::BindingLayoutDesc maskedLayoutDesc;
                maskedLayoutDesc.visibility = nvrhi::ShaderType::All;
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
                m_ShadowMaskedBindingLayout = CreateBindingLayout(dev, maskedLayoutDesc);
            }

            if (m_ShadowMaskedVertexShader && m_ShadowMaskedPixelShader && m_ShadowMaskedBindingLayout) {
                nvrhi::GraphicsPipelineDesc maskedShadowDesc;
                maskedShadowDesc.setInputLayout(m_InputLayout.Get());
                maskedShadowDesc.setVertexShader(m_ShadowMaskedVertexShader.Get());
                maskedShadowDesc.setPixelShader(m_ShadowMaskedPixelShader.Get());
                maskedShadowDesc.addBindingLayout(m_ShadowMaskedBindingLayout.Get());
                maskedShadowDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                maskedShadowDesc.setRenderState(shadowRenderState);

                m_ShadowMaskedPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    maskedShadowDesc,
                    m_ShadowFramebuffer->getFramebufferInfo(),
                    0x53484D41534BULL
                );
            }
        }

        return m_Pipeline != nullptr;
    }

    nvrhi::BindingSetHandle NVRHISceneRenderer::GetOrCreateShadowMaskedBindingSet(nvrhi::ITexture* albedoTex) {
        nvrhi::ITexture* effectiveAlbedo = albedoTex ? albedoTex : m_DefaultWhiteTexture.Get();
        if (!effectiveAlbedo || !m_ShadowMaskedBindingLayout || !m_DefaultSampler) return nullptr;

        if (auto it = m_ShadowMaskedBindingSetCache.find(effectiveAlbedo); it != m_ShadowMaskedBindingSetCache.end()) {
            return it->second;
        }

        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_ObjectCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_MaterialCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, effectiveAlbedo));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));

        auto bindingSet = dev->createBindingSet(setDesc, m_ShadowMaskedBindingLayout.Get());
        if (bindingSet) {
            if (m_ShadowMaskedBindingSetCache.size() > 512) m_ShadowMaskedBindingSetCache.clear();
            m_ShadowMaskedBindingSetCache[effectiveAlbedo] = bindingSet;
        }
        return bindingSet;
    }

    NVRHISceneRenderer::MeshGeometryGPU NVRHISceneRenderer::GetOrCreateMeshGeometry(
        const Ref<Mesh>& mesh,
        nvrhi::ICommandList* cl
    ) {
        if (!mesh) return {};

        if (mesh->Handle == 0) {
            mesh->Handle = AssetHandle();
        }
        uint64_t key = static_cast<uint64_t>(mesh->Handle);
        const uint64_t currentRev = AssetManager::GetHandleRevision(mesh->Handle);
        auto it = m_GeometryCache.find(key);
        if (it != m_GeometryCache.end()) {
            auto revIt = m_GeometryRevisions.find(key);
            if (revIt != m_GeometryRevisions.end() && revIt->second == currentRev) {
                return it->second;
            }
            m_GeometryCache.erase(it);
            m_GeometryRevisions.erase(key);
            m_BLASCache.erase(key);
        }

        const auto& vertices = mesh->GetVertices();
        const auto& indices = mesh->GetIndices();
        if (vertices.empty() || indices.empty()) {
            return {};
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !cl) return {};

        bool rtSupported = dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct);

        nvrhi::BufferDesc vbDesc;
        vbDesc.byteSize = vertices.size() * sizeof(Vertex);
        vbDesc.isVertexBuffer = true;
        vbDesc.isAccelStructBuildInput = rtSupported;
        vbDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
        vbDesc.keepInitialState = true;
        vbDesc.debugName = "NVRHI_Mesh_VB_" + std::to_string(key);
        auto vb = dev->createBuffer(vbDesc);
        if (!vb) return {};
        cl->writeBuffer(vb.Get(), vertices.data(), vbDesc.byteSize);

        nvrhi::BufferDesc ibDesc;
        ibDesc.byteSize = indices.size() * sizeof(uint32_t);
        ibDesc.isIndexBuffer = true;
        ibDesc.isAccelStructBuildInput = rtSupported;
        ibDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
        ibDesc.keepInitialState = true;
        ibDesc.debugName = "NVRHI_Mesh_IB_" + std::to_string(key);
        auto ib = dev->createBuffer(ibDesc);
        if (!ib) return {};
        cl->writeBuffer(ib.Get(), indices.data(), ibDesc.byteSize);

        MeshGeometryGPU geom;
        geom.vertexBuffer = vb;
        geom.indexBuffer = ib;
        geom.indexCount = static_cast<uint32_t>(indices.size());
        geom.vertexCount = static_cast<uint32_t>(vertices.size());

        m_GeometryCache[key] = geom;
        m_GeometryRevisions[key] = currentRev;
        return geom;
    }

    static void ConvertMat4ToAffineTransform(const glm::mat4& m, nvrhi::rt::AffineTransform& outTransform) {
        // glm column-major m[col][row] -> 3x4 row-major AffineTransform
        outTransform[0]  = m[0][0]; outTransform[1]  = m[1][0]; outTransform[2]  = m[2][0]; outTransform[3]  = m[3][0];
        outTransform[4]  = m[0][1]; outTransform[5]  = m[1][1]; outTransform[6]  = m[2][1]; outTransform[7]  = m[3][1];
        outTransform[8]  = m[0][2]; outTransform[9]  = m[1][2]; outTransform[10] = m[2][2]; outTransform[11] = m[3][2];
    }

    void NVRHISceneRenderer::RenderScene(
        std::shared_ptr<Scene> scene,
        const glm::mat4& view,
        const glm::mat4& inProj,
        NVRHIViewport* viewport,
        float deltaTime
    ) {
        if (!viewport) return;
        SetActiveViewport(viewport);
        auto& tempCtx = GetActiveTemporalContext();

        // Convert incoming OpenGL [-1, 1] NDC projection to Direct3D / Vulkan [0, 1] Zero-to-One clip space
        // In Reversed-Z mode: near plane maps to 1.0f and far plane maps to 0.0f
        static const glm::mat4 s_GLToD3DClipStandard = glm::mat4(
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 0.5f, 0.0f,
            0.0f, 0.0f, 0.5f, 1.0f
        );
        static const glm::mat4 s_GLToD3DClipReversed = glm::mat4(
            1.0f,  0.0f,  0.0f, 0.0f,
            0.0f,  1.0f,  0.0f, 0.0f,
            0.0f,  0.0f, -0.5f, 0.0f,
            0.0f,  0.0f,  0.5f, 1.0f
        );
        glm::mat4 proj = (m_ReversedZEnabled ? s_GLToD3DClipReversed : s_GLToD3DClipStandard) * inProj;
        viewport->SetClearDepth(m_ReversedZEnabled ? 0.0f : 1.0f);

        auto currentDev = NVRHIContext::GetDevice();
        if (m_Device != currentDev) {
            Shutdown();
            m_Device = currentDev;
            if (!Init()) return;
        }

        if (!m_Initialized) {
            if (!Init()) return;
        }

        if (!viewport || !viewport->IsValid()) {
            if (viewport) viewport->Init(viewport->GetWidth(), viewport->GetHeight());
            if (!viewport || !viewport->IsValid()) return;
        }

        auto renderStartTime = std::chrono::high_resolution_clock::now();
        GPUProfiler::Get().BeginFrame();

        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (dev) {
            uint32_t prevIdx = 1 - m_CurrentTimerIdx;
            if (m_GpuFrameTimerQueries[prevIdx] && dev->pollTimerQuery(m_GpuFrameTimerQueries[prevIdx].Get())) {
                float seconds = dev->getTimerQueryTime(m_GpuFrameTimerQueries[prevIdx].Get());
                m_Stats.gpuTimeMs = seconds * 1000.0f;
            }
        }

        m_TotalTime += deltaTime;
        m_Stats.drawCalls = 0;
        m_Stats.instances = 0;
        m_Stats.triangles = 0;
        m_Stats.shadowDrawCalls = 0;
        m_Stats.shadowCulledInstances = 0;
        m_Stats.shadowTotalInstances = 0;
        m_Stats.subsurfaceScatteringPass = false;
        m_Stats.subsurfaceObjectCount = 0;

        glm::mat4 invView = glm::inverse(view);
        glm::vec3 camPos = glm::vec3(invView[3]);

        // Sun (Directional Light) defaults - initialized from editor light settings
        glm::vec3 sunDir = (glm::length(m_EditorLight.Direction) > 0.001f)
            ? glm::normalize(m_EditorLight.Direction)
            : glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
        glm::vec3 sunColor = m_EditorLight.Color;
        float sunIntensity = m_EditorLight.Enabled ? m_EditorLight.Intensity : 0.0f;
        glm::vec3 ambientColor = glm::vec3(0.40f, 0.42f, 0.48f);
        nvrhi::Color clearColor(0.10f, 0.12f, 0.16f, 1.0f);

        // Procedural Sky parameters
        glm::vec3 rayleighScattering = { 5.5e-6f, 13.0e-6f, 22.4e-6f };
        float rayleighScaleHeight = 8000.0f;
        glm::vec3 mieScattering = { 21.0e-6f, 21.0e-6f, 21.0e-6f };
        float mieScaleHeight = 1200.0f;
        float mieDirectionalG = 0.758f;
        float planetRadius = 6360000.0f;
        float atmosphereRadius = 6420000.0f;
        glm::vec3 skyTint = { 1.0f, 1.0f, 1.0f };
        glm::vec3 horizonTint = { 1.0f, 1.0f, 1.0f };
        float cloudsDensity = 0.0f;
        float cloudsHeight = 1000.0f;

        // Spot Light defaults
        glm::vec3 spotPos = glm::vec3(0.0f);
        glm::vec3 spotDir = glm::vec3(0.0f, -1.0f, 0.0f);
        glm::vec3 spotColor = glm::vec3(1.0f);
        float spotIntensity = 0.0f;
        float spotRange = 15.0f;
        float spotInnerAngle = 20.0f;
        float spotOuterAngle = 35.0f;
        float spotFalloff = 1.0f;
        bool spotCastShadows = false;
        bool hasSpotLight = false;

        // Point Light defaults
        glm::vec3 pointPos = glm::vec3(0.0f);
        glm::vec3 pointColor = glm::vec3(1.0f);
        float pointIntensity = 0.0f;
        float pointRadius = 10.0f;
        float pointFalloff = 1.0f;
        bool pointCastShadows = false;
        bool hasPointLight = false;
        m_Stats.cachedShadowsUsed = 0;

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
        };

        std::vector<ShadowSpotLightInfo> shadowSpotLights;
        std::vector<ShadowPointLightInfo> shadowPointLights;

        if (scene) {
            scene->PrecomputeRenderTransforms(scene->GetInterpolationAlpha());
            auto& reg = scene->GetRegistry();

            m_VolumetricFogEnabled = false;
            auto lightView = reg.view<DirectionalLightComponent, TransformComponent>();
            for (auto e : lightView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                auto [dl, tc] = lightView.get<DirectionalLightComponent, TransformComponent>(e);
                glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::mat4 rotation = worldMat;
                rotation[3] = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
                sunDir = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
                sunColor = dl.Color;
                sunIntensity = dl.Intensity;
                m_VolumetricFogEnabled = dl.CastLightShafts;
                if (dl.CastLightShafts) {
                    m_VolumetricFogDensity = dl.LightShaftDensity * 0.015f * std::clamp(dl.LightShaftExposure, 0.05f, 2.0f);
                    m_VolumetricFogScattering = dl.VolumetricFogScattering;
                }
                break;
            }

            auto spotView = reg.view<SpotLightComponent, TransformComponent>();
            for (auto e : spotView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                auto [slc, tc] = spotView.get<SpotLightComponent, TransformComponent>(e);
                glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::vec3 pos = glm::vec3(worldMat[3]);
                glm::vec3 dir = glm::normalize(glm::vec3(worldMat * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
                if (glm::length(dir) < 0.001f) dir = glm::vec3(0.0f, -1.0f, 0.0f);
                float rng = slc.Range > 0.1f ? slc.Range : 15.0f;
                float inAng = slc.InnerAngle;
                float outAng = std::max(slc.OuterAngle, slc.InnerAngle + 0.1f);

                if (!hasSpotLight) {
                    spotPos = pos;
                    spotDir = dir;
                    spotColor = slc.Color;
                    spotIntensity = slc.Intensity;
                    spotRange = rng;
                    spotInnerAngle = inAng;
                    spotOuterAngle = outAng;
                    spotFalloff = slc.Falloff;
                    spotCastShadows = slc.CastShadows;
                    hasSpotLight = true;
                }

                if (slc.CastShadows && shadowSpotLights.size() < MAX_SHADOW_SPOT_LIGHTS) {
                    ShadowSpotLightInfo info;
                    info.entityID = static_cast<uint32_t>(e);
                    info.position = pos;
                    info.direction = dir;
                    info.color = slc.Color;
                    info.intensity = slc.Intensity;
                    info.range = rng;
                    info.innerAngle = inAng;
                    info.outerAngle = outAng;
                    info.falloff = slc.Falloff;
                    info.shadowSlot = static_cast<int32_t>(shadowSpotLights.size());

                    glm::vec3 spotUp = glm::vec3(0.0f, 1.0f, 0.0f);
                    if (glm::abs(glm::dot(dir, spotUp)) > 0.99f) {
                        spotUp = glm::vec3(0.0f, 0.0f, 1.0f);
                    }
                    glm::mat4 spotViewMat = glm::lookAt(pos, pos + dir, spotUp);
                    glm::mat4 spotProjMat = glm::perspectiveRH_ZO(
                        glm::radians(outAng * 2.0f),
                        1.0f,
                        0.1f,
                        rng
                    );
                    info.lightSpaceMatrix = spotProjMat * spotViewMat;
                    shadowSpotLights.push_back(info);
                }
            }

            auto pointView = reg.view<PointLightComponent, TransformComponent>();
            for (auto e : pointView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                auto [plc, tc] = pointView.get<PointLightComponent, TransformComponent>(e);
                glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::vec3 pos = glm::vec3(worldMat[3]);
                float rad = plc.Radius > 0.1f ? plc.Radius : 10.0f;

                if (!hasPointLight) {
                    pointPos = pos;
                    pointColor = plc.Color;
                    pointIntensity = plc.Intensity;
                    pointRadius = rad;
                    pointFalloff = plc.Falloff;
                    pointCastShadows = plc.CastShadows;
                    hasPointLight = true;
                }

                if (plc.CastShadows && shadowPointLights.size() < MAX_SHADOW_POINT_LIGHTS) {
                    ShadowPointLightInfo info;
                    info.entityID = static_cast<uint32_t>(e);
                    info.position = pos;
                    info.color = plc.Color;
                    info.intensity = plc.Intensity;
                    info.radius = rad;
                    info.falloff = plc.Falloff;
                    info.shadowSlot = static_cast<int32_t>(shadowPointLights.size());

                    glm::mat4 pointLightProj = glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.1f, rad);
                    glm::mat4 pointFaceViews[6] = {
                        glm::lookAt(pos, pos + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)), // +X
                        glm::lookAt(pos, pos + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)), // -X
                        glm::lookAt(pos, pos + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)), // +Y
                        glm::lookAt(pos, pos + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)), // -Y
                        glm::lookAt(pos, pos + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)), // +Z
                        glm::lookAt(pos, pos + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f))  // -Z
                    };
                    for (int f = 0; f < 6; ++f) {
                        info.faceMatrices[f] = pointLightProj * pointFaceViews[f];
                    }
                    shadowPointLights.push_back(info);
                }
            }

            auto skyView = reg.view<SkySphereComponent>();
            for (auto e : skyView) {
                auto& sky = skyView.get<SkySphereComponent>(e);
                rayleighScattering = sky.RayleighScattering;
                rayleighScaleHeight = sky.RayleighScaleHeight;
                mieScattering = glm::vec3(sky.MieScattering);
                mieScaleHeight = sky.MieScaleHeight;
                mieDirectionalG = sky.MieDirectionalG;
                planetRadius = sky.PlanetRadius;
                atmosphereRadius = sky.AtmosphereRadius;
                skyTint = sky.SkyTint;
                horizonTint = sky.HorizonTint;
                cloudsDensity = sky.CloudsDensity;
                cloudsHeight = sky.CloudsHeight;

                clearColor = nvrhi::Color(
                    std::clamp(sky.SkyTint.r * 0.15f, 0.0f, 1.0f),
                    std::clamp(sky.SkyTint.g * 0.15f, 0.0f, 1.0f),
                    std::clamp(sky.SkyTint.b * 0.18f, 0.0f, 1.0f),
                    1.0f
                );
                ambientColor = sky.SkyTint * 0.45f;
                break;
            }

            auto dayNightView = reg.view<DayNightCycleComponent>();
            for (auto e : dayNightView) {
                auto& dnc = dayNightView.get<DayNightCycleComponent>(e);
                if (dnc.Enabled) {
                    dnc.Update(deltaTime);
                    sunDir = dnc.CurrentLightDirection;
                    sunColor = dnc.CurrentLightColor;
                    sunIntensity = dnc.CurrentLightIntensity;
                    ambientColor = dnc.CurrentAmbientColor;
                    skyTint = dnc.CurrentSkyTint;
                    horizonTint = dnc.CurrentHorizonTint;
                    m_DayNightStarsVisibility = dnc.StarsVisibility;
                    m_TimeOfDay = dnc.TimeOfDay;
                    clearColor = nvrhi::Color(
                        std::clamp(skyTint.r * 0.15f, 0.0f, 1.0f),
                        std::clamp(skyTint.g * 0.15f, 0.0f, 1.0f),
                        std::clamp(skyTint.b * 0.18f, 0.0f, 1.0f),
                        1.0f
                    );
                }
                break;
            }

            auto cloudsView = reg.view<VolumetricCloudsComponent>();
            if (!cloudsView.empty()) {
                m_HasActiveClouds = false;
                for (auto e : cloudsView) {
                    const auto& vcc = cloudsView.get<VolumetricCloudsComponent>(e);
                    if (vcc.Enabled) {
                        m_HasActiveClouds = true;
                        m_VolumetricCloudsEnabled = true;
                        m_CloudCoverage = vcc.CloudCoverage;
                        m_CloudDensity = vcc.CloudDensity;
                        m_CloudHeightMin = vcc.CloudHeightMin;
                        m_CloudHeightMax = vcc.CloudHeightMax;
                        m_CloudWind = vcc.WindDirection;
                        m_CloudWindSpeed = vcc.WindSpeed;
                        m_CloudAbsorption = vcc.Absorption;
                        m_CloudScattering = vcc.Scattering;
                        m_CloudAnisotropy = vcc.ScatteringAnisotropy;
                        m_CloudDetailScale = vcc.DetailScale;
                        m_CloudDetailStrength = vcc.DetailStrength;
                        m_CloudRaySteps = vcc.RaySteps;
                        m_CloudLightSteps = vcc.LightSteps;
                        m_CloudSilverLining = vcc.SilverLiningIntensity;
                        m_CloudMultiScattering = vcc.MultiScattering;
                        m_CloudBaseColor = vcc.BaseColor;
                    }
                    break;
                }
            }

            auto meshletView = reg.view<MeshletComponent>();
            if (!meshletView.empty()) {
                for (auto e : meshletView) {
                    const auto& mc = meshletView.get<MeshletComponent>(e);
                    if (mc.Enabled) {
                        m_MeshletRenderingEnabled = true;
                        m_MeshletConeCullingEnabled = mc.EnableConeCulling;
                        m_MeshletDistanceLODEnabled = mc.EnableDistanceLOD;
                        m_MeshletHiZCullingEnabled = mc.EnableHiZCulling;
                        m_MeshletLODDistanceBias = mc.LODDistanceBias;
                        m_MeshletMaxDrawDistance = mc.MaxDrawDistance;
                    }
                    break;
                }
            }

            auto rtView = reg.view<RayTracingComponent>();
            if (!rtView.empty()) {
                for (auto e : rtView) {
                    const auto& rtc = rtView.get<RayTracingComponent>(e);
                    m_RayTracingEnabled = rtc.Enabled;
                    m_RayTracedShadowsEnabled = rtc.EnableShadows;
                    m_RayTracedReflectionsEnabled = rtc.EnableReflections;
                    m_RayTracedShadowPenumbraAngle = rtc.ShadowPenumbraAngle;
                    m_RayTracedShadowSamples = rtc.ShadowSamples;
                    m_RayTracedReflectionMaxDistance = rtc.ReflectionMaxDistance;
                    m_RayTracedReflectionRoughnessCutoff = rtc.ReflectionRoughnessCutoff;
                    m_RayTracedReflectionSamples = rtc.ReflectionSamples;
                    break;
                }
            }
        }

        bool sceneSkyEnabled = scene ? scene->IsSkyEnabled() : true;
        bool hasSkySphere = false;
        if (scene) {
            hasSkySphere = !scene->GetRegistry().view<SkySphereComponent>().empty();
        }
        bool effectiveSkyEnabled = sceneSkyEnabled || hasSkySphere;

        if (!effectiveSkyEnabled) {
            clearColor = nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f);
            ambientColor = glm::vec3(0.0f);
        }

        m_Stats.rayTracingSupported = IsRayTracingSupported();
        m_Stats.rayTracedShadowsPass = false;
        m_Stats.rayTracedReflectionsPass = false;
        m_Stats.blasCount = static_cast<uint32_t>(m_BLASCache.size());
        m_Stats.tlasInstanceCount = 0;
        m_Stats.tlasRefitted = false;

        viewport->Begin(clearColor);

        auto cl = NVRHIContext::GetCommandList();
        if (!cl) {
            viewport->End();
            return;
        }

        InitDefaultResources(cl);

        float sunDiff = glm::distance(sunDir, m_LastIBLSunDir);
        float colDiff = glm::distance(sunColor, m_LastIBLSunColor);
        float ambDiff = glm::distance(ambientColor, m_LastIBLAmbient);
        if (!m_IBLTexturesInitialized || sunDiff > 0.01f || colDiff > 0.01f || ambDiff > 0.01f) {
            UpdateDefaultIBLTextures(cl, sunDir, sunColor, ambientColor, skyTint, horizonTint);
        }

        if (!viewport->GetFramebuffer()) {
            viewport->End();
            return;
        }

        if (!m_Pipeline || !(m_CurrentFramebufferInfo == viewport->GetFramebuffer()->getFramebufferInfo())) {
            if (!InitPipelines(viewport)) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Pipeline initialization failed, skipping draw.");
                viewport->End();
                return;
            }
        }

        // Directional Light Cascaded Shadow Maps (CSM - 4 Cascades)
        float cameraNear = 0.1f;
        m_CascadeSplits = ComputeCascadeSplits(cameraNear, m_CSMMaxDistance);

        float prevSplit = cameraNear;
        for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
            float splitNear = prevSplit;
            float splitFar = m_CascadeSplits[c];
            m_CascadeLightSpaceMatrices[c] = ComputeCascadeLightSpaceMatrix(view, proj, sunDir, splitNear, splitFar);
            prevSplit = splitFar;
        }
        glm::mat4 lightSpaceMatrix = m_CascadeLightSpaceMatrices[0];

        // Spot Light Perspective Shadow Matrix
        glm::mat4 spotLightSpaceMatrix = glm::mat4(1.0f);
        if (hasSpotLight) {
            glm::vec3 spotUp = glm::vec3(0.0f, 1.0f, 0.0f);
            if (glm::abs(glm::dot(spotDir, spotUp)) > 0.99f) {
                spotUp = glm::vec3(0.0f, 0.0f, 1.0f);
            }
            glm::mat4 spotView = glm::lookAt(spotPos, spotPos + spotDir, spotUp);
            glm::mat4 spotProj = glm::perspectiveRH_ZO(
                glm::radians(spotOuterAngle * 2.0f),
                1.0f,
                0.1f,
                spotRange
            );
            spotLightSpaceMatrix = spotProj * spotView;
        }

        // Point Light Perspective Cubemap Matrices (6 Faces)
        glm::mat4 pointLightProj = glm::perspectiveRH_ZO(glm::radians(90.0f), 1.0f, 0.1f, pointRadius);
        glm::mat4 pointFaceViews[6] = {
            glm::lookAt(pointPos, pointPos + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)), // +X
            glm::lookAt(pointPos, pointPos + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)), // -X
            glm::lookAt(pointPos, pointPos + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)), // +Y
            glm::lookAt(pointPos, pointPos + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)), // -Y
            glm::lookAt(pointPos, pointPos + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)), // +Z
            glm::lookAt(pointPos, pointPos + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f))  // -Z
        };

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        SceneConstantBufferData cbData{};
        cbData.View = view;
        cbData.Proj = proj;
        cbData.ViewProj = viewProj;
        cbData.InvViewProj = invViewProj;
        cbData.LightSpaceMatrix = lightSpaceMatrix;
        cbData.SpotLightSpaceMatrix = spotLightSpaceMatrix;
        cbData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : viewProj;
        cbData.CameraJitter = glm::vec4(0.0f);
        cbData.CameraPos = glm::vec4(camPos, 1.0f);
        cbData.SunDirection = glm::vec4(sunDir, 0.0f);
        cbData.SunColor = glm::vec4(sunColor * sunIntensity, 1.0f);
        cbData.AmbientColor = glm::vec4(ambientColor, 1.0f);
        cbData.ShadowParams = glm::vec4(0.0015f, 0.02f, 0.85f, 1.0f / float(SHADOW_MAP_RESOLUTION));
        for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
            cbData.CascadeLightSpaceMatrices[c] = m_CascadeLightSpaceMatrices[c];
        }
        cbData.CascadeSplits = m_CascadeSplits;
        cbData.CascadeParams = glm::vec4(
            float(CASCADE_COUNT),
            m_CSMBlendRange,
            m_CSMDebugEnabled ? 1.0f : 0.0f,
            1.0f / float(SHADOW_MAP_RESOLUTION)
        );
        for (uint32_t slot = 0; slot < MAX_SHADOW_SPOT_LIGHTS; ++slot) {
            cbData.SpotLightSpaceMatrices[slot] = (slot < shadowSpotLights.size()) ? shadowSpotLights[slot].lightSpaceMatrix : glm::mat4(1.0f);
        }
        for (uint32_t slot = 0; slot < MAX_SHADOW_POINT_LIGHTS; ++slot) {
            cbData.PointLightShadowParams[slot] = (slot < shadowPointLights.size()) ? glm::vec4(shadowPointLights[slot].position, shadowPointLights[slot].radius) : glm::vec4(0.0f);
        }

        bool rtShadowsActive = m_RayTracingEnabled && m_RayTracedShadowsEnabled && m_TLAS && m_Stats.rayTracingSupported;
        bool rtReflectionsActive = m_RayTracingEnabled && m_RayTracedReflectionsEnabled && m_TLAS && m_Stats.rayTracingSupported;
        cbData.RayTracingParams = glm::vec4(
            rtShadowsActive ? 1.0f : 0.0f,
            rtReflectionsActive ? 1.0f : 0.0f,
            m_RayTracedReflectionMaxDistance,
            float(m_RayTracedShadowSamples)
        );

        float cosInner = glm::cos(glm::radians(spotInnerAngle));
        float cosOuter = glm::cos(glm::radians(spotOuterAngle));
        cbData.SpotLightPos = glm::vec4(spotPos, spotRange);
        cbData.SpotLightDir = glm::vec4(spotDir, spotIntensity);
        cbData.SpotLightColor = glm::vec4(spotColor, spotFalloff);
        cbData.SpotLightParams = glm::vec4(cosInner, cosOuter, spotCastShadows ? 1.0f : 0.0f, 0.02f);

        cbData.PointLightPos = glm::vec4(pointPos, pointRadius);
        cbData.PointLightColor = glm::vec4(pointColor, pointIntensity);
        cbData.PointLightParams = glm::vec4(pointFalloff, pointCastShadows ? 1.0f : 0.0f, 0.0015f, 0.02f);

        cbData.ScreenParams = glm::vec4(
            float(viewport->GetWidth()),
            float(viewport->GetHeight()),
            1.0f / float(viewport->GetWidth()),
            1.0f / float(viewport->GetHeight())
        );
        cbData.SSAOParams = glm::vec4(m_SSAORadius, m_SSAOBias, m_SSAOIntensity, m_SSAOEnabled ? 16.0f : 0.0f);

        cbData.Time = m_TotalTime;
        cbData.DeltaTime = deltaTime;

        if (m_RenderPath == NVRHIRenderPath::Deferred) {
            bool gbufferOk = CreateGBufferResources(viewport->GetWidth(), viewport->GetHeight());
            bool pipeOk = gbufferOk && InitDeferredPipelines();
            if (!gbufferOk || !pipeOk) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Deferred Shading setup failed, fallback to Forward.");
                m_RenderPath = NVRHIRenderPath::Forward;
            }
        }

        // =========================================================================
        // GPU-Driven Rendering: Instance Gathering & Compute Frustum / Hi-Z Culling
        // =========================================================================
        struct GBufferBatchAccumulator {
            MeshGeometryGPU geom;
            uint32_t startIndexLocation = 0;
            uint32_t indexCount = 0;
            nvrhi::IGraphicsPipeline* pipeline = nullptr;
            nvrhi::BindingSetHandle bindingSet;
            Ref<MaterialAsset> customGraphMat;
            std::vector<GBufferInstanceItem> instances;
        };

        std::vector<GBufferBatchAccumulator> batchAccumulators;
        std::vector<nvrhi::rt::InstanceDesc> rtInstances;
        rtInstances.reserve(256);

        if (scene) {
            auto& reg = scene->GetRegistry();
            auto meshView = reg.view<MeshRendererComponent, TransformComponent>();
            MaterialBindingKey lastGBufferKey{};
            nvrhi::BindingSetHandle cachedGBufferSet;

            for (auto e : meshView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;

                auto& mrc = meshView.get<MeshRendererComponent>(e);
                auto& tc = meshView.get<TransformComponent>(e);

                bool meshNeedsUpdate = !mrc.MeshCached ||
                                       mrc.CachedMeshHandle != mrc.MeshData ||
                                       !mrc.MeshCachedLoaded;
                if (meshNeedsUpdate && mrc.MeshData != 0) {
                    mrc.MeshCached = AssetManager::GetMesh(mrc.MeshData);
                    mrc.CachedMeshHandle = mrc.MeshData;
                    mrc.MeshCachedLoaded = AssetManager::IsAssetLoaded(mrc.MeshData);
                }
                Ref<Mesh> mesh = mrc.MeshCached ? mrc.MeshCached : m_DefaultCubeMesh;
                if (!mesh) continue;

                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) {
                    continue;
                }

                const auto& bounds = mesh->GetBounds();
                glm::mat4 modelMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::mat4 invModelMat = glm::inverse(modelMat);
                uint64_t entityKey = (scene && reg.valid(e) && reg.all_of<IDComponent>(e))
                    ? (uint64_t)reg.get<IDComponent>(e).ID
                    : (uint64_t)e;
                auto prevIt = tempCtx.PrevModelMatrices.find(entityKey);
                glm::mat4 prevModelMat = (prevIt != tempCtx.PrevModelMatrices.end() && tempCtx.HasPrevViewProj) ? prevIt->second : modelMat;
                tempCtx.CurrentModelMatrices[entityKey] = modelMat;

                bool addedRtInstance = false;
                auto slices = CollectMeshDrawSlices(mesh, geom.indexCount);
                for (const auto& slice : slices) {
                    Ref<MaterialAsset> mat = ResolveSubmeshMaterial(mrc, slice.materialIndex);
                    if (mat && (mat->Properties.BlendMode == EBlendMode::Translucent || mat->Properties.BlendMode == EBlendMode::Additive)) {
                        // Rendered after Deferred Lighting in sorted Forward Translucent/Additive pass
                        continue;
                    }

                    GPUMaterialData matData{};
                    nvrhi::ITexture* albedoTex = m_DefaultWhiteTexture.Get();
                    nvrhi::ITexture* normalTex = m_DefaultFlatNormalTexture.Get();
                    nvrhi::ITexture* roughTex = m_DefaultWhiteTexture.Get();
                    nvrhi::ITexture* metalTex = m_DefaultWhiteTexture.Get();
                    nvrhi::ITexture* emissiveTex = m_DefaultBlackTexture.Get();

                    if (mat) {
                        glm::vec4 baseColor = mat->Data.GetColor("BaseColor", glm::vec4(0.0f));
                        if (baseColor == glm::vec4(0.0f)) {
                            baseColor = mat->Data.GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
                        }
                        float opacity = mat->Data.GetScalar("Opacity", 1.0f);
                        baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
                        matData.BaseColor = baseColor;
                        matData.Roughness = mat->Data.GetScalar("Roughness", 0.5f);
                        matData.Metallic = mat->Data.GetScalar("Metallic", 0.0f);
                        matData.Specular = mat->Data.GetScalar("Specular", 0.5f);
                        matData.EmissionColor = mat->Data.GetVector3("EmissiveColor", glm::vec3(0.0f)) * mat->Data.GetScalar("EmissiveIntensity", 1.0f);
                        matData.ShadingModel = static_cast<float>(mat->Properties.ShadingModel);
                        matData.SubsurfaceColor = mat->Data.GetColor("SubsurfaceColor", glm::vec4(1.0f, 0.2f, 0.1f, 1.0f));
                        matData.SubsurfaceParams = glm::vec4(
                            mat->Data.GetScalar("SubsurfaceThickness", 0.5f),
                            mat->Data.GetScalar("SubsurfaceRadius", 1.0f),
                            mat->Data.GetScalar("TransmissionIntensity", 0.8f),
                            0.0f
                        );
                        PopulateMaterialDynamicParams(
                            *mat,
                            opacity,
                            matData.EffectParams,
                            matData.AnimationParams,
                            matData.DistortionParams,
                            matData.HitFlashParams
                        );

                    if (mat->Data.HasParameter("AlbedoMap") && mat->Data.GetTexture("AlbedoMap")) {
                        auto texHandle = GetOrCreateTexture(mat->Data.GetTexture("AlbedoMap"), cl, true);
                        albedoTex = texHandle ? texHandle.Get() : m_DefaultWhiteTexture.Get();
                        matData.UseAlbedoMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (mat->Data.HasParameter("NormalMap") && mat->Data.GetTexture("NormalMap")) {
                        auto texHandle = GetOrCreateTexture(mat->Data.GetTexture("NormalMap"), cl, false);
                        normalTex = texHandle ? texHandle.Get() : m_DefaultFlatNormalTexture.Get();
                        matData.UseNormalMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (mat->Data.HasParameter("RoughnessMap") && mat->Data.GetTexture("RoughnessMap")) {
                        auto texHandle = GetOrCreateTexture(mat->Data.GetTexture("RoughnessMap"), cl, false);
                        roughTex = texHandle ? texHandle.Get() : m_DefaultWhiteTexture.Get();
                        matData.UseRoughnessMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (mat->Data.HasParameter("MetallicMap") && mat->Data.GetTexture("MetallicMap")) {
                        auto texHandle = GetOrCreateTexture(mat->Data.GetTexture("MetallicMap"), cl, false);
                        metalTex = texHandle ? texHandle.Get() : m_DefaultWhiteTexture.Get();
                        matData.UseMetallicMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (mat->Data.HasParameter("EmissiveMap") && mat->Data.GetTexture("EmissiveMap")) {
                        auto texHandle = GetOrCreateTexture(mat->Data.GetTexture("EmissiveMap"), cl, false);
                        emissiveTex = texHandle ? texHandle.Get() : m_DefaultBlackTexture.Get();
                        matData.UseEmissionMap = texHandle ? 1.0f : 0.0f;
                    }
                    matData.AlphaParams = glm::vec4(
                        (mat->Properties.BlendMode == EBlendMode::Masked) ? 1.0f : 0.0f,
                        mat->Properties.OpacityMaskClipValue,
                        mat->Properties.TwoSided ? 1.0f : 0.0f,
                        0.0f
                    );
                } else {
                    matData.BaseColor = glm::vec4(0.8f, 0.82f, 0.85f, 1.0f);
                    matData.Roughness = 0.5f;
                    matData.Metallic = 0.0f;
                    matData.Specular = 0.5f;
                }

                if (reg.valid(e) && reg.all_of<SubsurfaceScatteringComponent>(e)) {
                    const auto& sssComp = reg.get<SubsurfaceScatteringComponent>(e);
                    if (sssComp.Enabled) {
                        matData.ShadingModel = (sssComp.Profile == SSSProfileType::Foliage) ? 4.0f : 2.0f;
                        matData.SubsurfaceColor = glm::vec4(sssComp.SubsurfaceColor, sssComp.ScatteringRadius);
                        matData.SubsurfaceParams = glm::vec4(sssComp.Thickness, sssComp.CurvatureScale, sssComp.TransmissionIntensity, sssComp.Distortion);
                        m_Stats.subsurfaceObjectCount++;
                    }
                } else if (mat) {
                    if (mat->Properties.ShadingModel == EShadingModel::Subsurface) {
                        matData.ShadingModel = 2.0f;
                        m_Stats.subsurfaceObjectCount++;
                    } else if (mat->Properties.ShadingModel == EShadingModel::TwoSidedFoliage) {
                        matData.ShadingModel = 4.0f;
                        m_Stats.subsurfaceObjectCount++;
                    }
                }

                nvrhi::BindingSetHandle gbufferBindingSet;
                if (cachedGBufferSet &&
                    lastGBufferKey.albedo == albedoTex &&
                    lastGBufferKey.normal == normalTex &&
                    lastGBufferKey.rough == roughTex &&
                    lastGBufferKey.metal == metalTex &&
                    lastGBufferKey.emissive == emissiveTex)
                {
                    gbufferBindingSet = cachedGBufferSet;
                } else {
                    gbufferBindingSet = GetOrCreateGBufferBindingSet(albedoTex, normalTex, roughTex, metalTex, emissiveTex);
                    if (gbufferBindingSet) {
                        lastGBufferKey = { albedoTex, normalTex, roughTex, metalTex, emissiveTex };
                        cachedGBufferSet = gbufferBindingSet;
                    }
                }
                if (!gbufferBindingSet) continue;

                auto* gbufferPipe = GetOrCreateMaterialGBufferPipeline(mat);

                GPUDrivenInstanceData inst{};
                inst.Model = modelMat;
                inst.InvModel = invModelMat;
                inst.PrevModel = prevModelMat;

                inst.BoundingCenterRadius = glm::vec4(bounds.Center, bounds.Radius > 0.001f ? bounds.Radius : 1.0f);
                inst.BoundingBoxMin = glm::vec4(bounds.Min, 0.0f);
                inst.BoundingBoxMax = glm::vec4(bounds.Max, 0.0f);
                inst.IndexCount = slice.indexCount;
                inst.StartIndexLocation = slice.startIndex;
                inst.BaseVertexLocation = 0;
                inst.Flags = 1;

                int targetBatchIdx = -1;
                for (size_t b = 0; b < batchAccumulators.size(); ++b) {
                    if (batchAccumulators[b].geom.vertexBuffer == geom.vertexBuffer &&
                        batchAccumulators[b].geom.indexBuffer == geom.indexBuffer &&
                        batchAccumulators[b].startIndexLocation == slice.startIndex &&
                        batchAccumulators[b].indexCount == slice.indexCount &&
                        batchAccumulators[b].bindingSet == gbufferBindingSet &&
                        batchAccumulators[b].pipeline == gbufferPipe)
                    {
                        targetBatchIdx = static_cast<int>(b);
                        break;
                    }
                }

                if (targetBatchIdx < 0) {
                    GBufferBatchAccumulator newBatch;
                    newBatch.geom = geom;
                    newBatch.startIndexLocation = slice.startIndex;
                    newBatch.indexCount = slice.indexCount;
                    newBatch.pipeline = gbufferPipe;
                    newBatch.bindingSet = gbufferBindingSet;
                    newBatch.customGraphMat = mat;
                    targetBatchIdx = static_cast<int>(batchAccumulators.size());
                    batchAccumulators.push_back(newBatch);
                }

                batchAccumulators[targetBatchIdx].instances.push_back({ inst, matData });

                if (!addedRtInstance && m_Stats.rayTracingSupported && m_RayTracingEnabled) {
                    auto blas = GetOrCreateBLAS(mesh, cl);
                    if (blas) {
                        nvrhi::rt::InstanceDesc rtDesc;
                        rtDesc.setBLAS(blas);
                        nvrhi::rt::AffineTransform affine{};
                        ConvertMat4ToAffineTransform(inst.Model, affine);
                        rtDesc.setTransform(affine);
                        rtDesc.setInstanceID(static_cast<uint32_t>(rtInstances.size()));
                        rtDesc.setInstanceMask(0xFF);
                        rtInstances.push_back(rtDesc);
                        addedRtInstance = true;
                    }
                }
                }
            }
        }

        if (!rtInstances.empty()) {
            BuildSceneTLAS(cl, rtInstances);
        }

        m_GBufferBatches.clear();
        std::vector<GPUDrivenInstanceData> gpuInstances;
        std::vector<GPUMaterialData> gpuMaterials;
        std::vector<nvrhi::DrawIndexedIndirectArguments> initialIndirectArgs;

        for (const auto& acc : batchAccumulators) {
            if (acc.instances.empty()) continue;
            GBufferIndirectBatch batch;
            batch.geom = acc.geom;
            batch.startIndexLocation = acc.startIndexLocation;
            batch.indexCount = acc.indexCount;
            batch.pipeline = acc.pipeline;
            batch.bindingSet = acc.bindingSet;
            batch.customGraphMat = acc.customGraphMat.get();
            batch.batchIndex = static_cast<uint32_t>(m_GBufferBatches.size());
            batch.batchStartOffset = static_cast<uint32_t>(gpuInstances.size());
            batch.maxInstances = static_cast<uint32_t>(acc.instances.size());
            batch.instances = acc.instances;
            m_GBufferBatches.push_back(batch);

            nvrhi::DrawIndexedIndirectArguments initCmd{};
            initCmd.indexCount = batch.indexCount > 0 ? batch.indexCount : batch.geom.indexCount;
            initCmd.instanceCount = 0;
            initCmd.startIndexLocation = batch.startIndexLocation;
            initCmd.baseVertexLocation = 0;
            initCmd.startInstanceLocation = 0;
            initialIndirectArgs.push_back(initCmd);

            for (auto item : acc.instances) {
                if (gpuInstances.size() >= MAX_GPU_INSTANCES) break;
                item.inst.BatchID = batch.batchIndex;
                item.inst.BatchStartOffset = batch.batchStartOffset;
                item.inst.MaterialID = static_cast<uint32_t>(gpuMaterials.size());
                gpuInstances.push_back(item.inst);
                gpuMaterials.push_back(item.mat);
            }
        }

        uint32_t totalInstances = static_cast<uint32_t>(gpuInstances.size());
        m_Stats.instances = totalInstances;
        m_Stats.culledInstances = 0;
        m_Stats.frustumCulled = 0;
        m_Stats.hiZCulled = 0;

        glm::mat4 vp = proj * view;
        glm::vec4 planes[6] = {
            glm::vec4(vp[0][3] + vp[0][0], vp[1][3] + vp[1][0], vp[2][3] + vp[2][0], vp[3][3] + vp[3][0]), // Left
            glm::vec4(vp[0][3] - vp[0][0], vp[1][3] - vp[1][0], vp[2][3] - vp[2][0], vp[3][3] - vp[3][0]), // Right
            glm::vec4(vp[0][3] + vp[0][1], vp[1][3] + vp[1][1], vp[2][3] + vp[2][1], vp[3][3] + vp[3][1]), // Bottom
            glm::vec4(vp[0][3] - vp[0][1], vp[1][3] - vp[1][1], vp[2][3] - vp[2][1], vp[3][3] - vp[3][1]), // Top
            glm::vec4(vp[0][2],            vp[1][2],            vp[2][2],            vp[3][2]),            // Near
            glm::vec4(vp[0][3] - vp[0][2], vp[1][3] - vp[1][2], vp[2][3] - vp[2][2], vp[3][3] - vp[3][2])  // Far
        };
        for (int p = 0; p < 6; ++p) {
            float len = glm::length(glm::vec3(planes[p]));
            if (len > 1e-6f) planes[p] /= len;
        }

        if (m_GPUDrivenRenderingEnabled && totalInstances > 0) {
            GPUProfileScope scopeCull("GPU Culling & Hi-Z");
            CreateGPUDrivenResources();
            InitInstanceCullingPipelines();
            CreateHiZResources(HIZ_BASE_WIDTH, HIZ_BASE_HEIGHT);

            if (m_InstanceCullingPipeline && m_InstanceBuffer && m_CulledDrawArgsUAVBuffer && m_IndirectDrawArgsBuffer && m_IndirectDrawCountBuffer && m_CullingCB) {
                cl->writeBuffer(m_InstanceBuffer.Get(), gpuInstances.data(), totalInstances * sizeof(GPUDrivenInstanceData));
                if (!gpuMaterials.empty() && m_GPUMaterialBuffer) {
                    cl->writeBuffer(m_GPUMaterialBuffer.Get(), gpuMaterials.data(), gpuMaterials.size() * sizeof(GPUMaterialData));
                }
                if (!initialIndirectArgs.empty()) {
                    cl->writeBuffer(m_CulledDrawArgsUAVBuffer.Get(), initialIndirectArgs.data(), initialIndirectArgs.size() * sizeof(nvrhi::DrawIndexedIndirectArguments));
                }

                uint32_t zeroCounts[4] = { 0, 0, 0, 0 };
                cl->writeBuffer(m_IndirectDrawCountBuffer.Get(), zeroCounts, sizeof(zeroCounts));

                // CPU frustum tracking for zero-stall profiler stats
                uint32_t cpuFrustumCulled = 0;
                if (m_FrustumCullingEnabled) {
                    for (const auto& inst : gpuInstances) {
                        glm::vec3 worldC = glm::vec3(inst.Model * glm::vec4(glm::vec3(inst.BoundingCenterRadius), 1.0f));
                        float sX = glm::length(glm::vec3(inst.Model[0]));
                        float sY = glm::length(glm::vec3(inst.Model[1]));
                        float sZ = glm::length(glm::vec3(inst.Model[2]));
                        float worldR = inst.BoundingCenterRadius.w * std::max(sX, std::max(sY, sZ)) * 1.15f;
                        bool outside = false;
                        for (int p = 0; p < 6; ++p) {
                            if (glm::dot(glm::vec3(planes[p]), worldC) + planes[p].w < -worldR) {
                                outside = true;
                                break;
                            }
                        }
                        if (outside) {
                            cpuFrustumCulled++;
                        }
                    }
                }
                m_Stats.frustumCulled = cpuFrustumCulled;
                m_Stats.hiZCulled = 0;
                m_Stats.culledInstances = cpuFrustumCulled;

                CullingConstantBufferData cullingData{};
                for (int p = 0; p < 6; ++p) cullingData.FrustumPlanes[p] = planes[p];
                cullingData.ViewProj = vp;
                cullingData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : vp;
                cullingData.ViewportSize = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                cullingData.TotalInstances = totalInstances;
                cullingData.HiZEnabled = (m_HiZOcclusionCullingEnabled && tempCtx.HiZInitialized) ? 1 : 0;
                cullingData.HiZMipLevels = HIZ_MIP_COUNT;
                cullingData.FrustumCullingEnabled = (m_FrustumCullingEnabled ? 1 : 0) | (m_ReversedZEnabled ? 2 : 0);
                cl->writeBuffer(m_CullingCB.Get(), &cullingData, sizeof(cullingData));

                auto dev = NVRHIContext::GetDevice();
                if (!tempCtx.InstanceCullingBindingSet || tempCtx.CachedInstanceBuffer != m_InstanceBuffer.Get()) {
                    tempCtx.CachedInstanceBuffer = m_InstanceBuffer.Get();
                    nvrhi::BindingSetDesc setDesc;
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_CullingCB.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_InstanceBuffer.Get()));
                    for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
                        nvrhi::ITexture* mipTex = tempCtx.HiZMipTextures[i] ? tempCtx.HiZMipTextures[i].Get() : m_DefaultBlackTexture.Get();
                        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1 + i, mipTex));
                    }
                    setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler ? m_HiZPointSampler.Get() : m_DefaultSampler.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_CulledDrawArgsUAVBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_CompactedDrawArgsBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_IndirectDrawCountBuffer.Get()));
                    tempCtx.InstanceCullingBindingSet = dev->createBindingSet(setDesc, m_InstanceCullingBindingLayout.Get());
                }

                if (tempCtx.InstanceCullingBindingSet) {
                    nvrhi::ComputeState cState;
                    cState.setPipeline(m_InstanceCullingPipeline.Get());
                    cState.addBindingSet(tempCtx.InstanceCullingBindingSet.Get());
                    cl->setComputeState(cState);
                    cl->dispatch((totalInstances + 63) / 64, 1, 1);

                    // Copy culled indirect arguments from UAV buffer into indirect args buffer
                    if (!m_GBufferBatches.empty()) {
                        cl->copyBuffer(
                            m_IndirectDrawArgsBuffer.Get(),
                            0,
                            m_CulledDrawArgsUAVBuffer.Get(),
                            0,
                            m_GBufferBatches.size() * sizeof(nvrhi::DrawIndexedIndirectArguments)
                        );
                        cl->setBufferState(m_IndirectDrawArgsBuffer.Get(), nvrhi::ResourceStates::IndirectArgument);
                    }
                }
            }
        }

        // =========================================================================
        // Pass 1a-c: Shadow Pre-Pass (Directional, Spot, Point) with Light Frustum Culling & Structured Buffer Batching
        // =========================================================================
        struct ShadowCasterItem {
            Ref<Mesh> mesh;
            MeshGeometryGPU geom;
            uint32_t startIndex = 0;
            uint32_t indexCount = 0;
            glm::mat4 model;
            glm::mat4 invModel;
            glm::vec3 worldCenter;
            float worldRadius = 1.0f;
            bool isMasked = false;
            nvrhi::ITexture* albedoTex = nullptr;
            glm::vec4 baseColor{ 1.0f };
            float useAlbedoMap = 0.0f;
            float alphaCutoff = 0.5f;
        };

        std::vector<ShadowCasterItem> shadowCasters;
        shadowCasters.reserve(256);

        if (scene) {
            auto& reg = scene->GetRegistry();
            auto meshView = reg.view<MeshRendererComponent, TransformComponent>();
            for (auto e : meshView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;

                auto& mrc = meshView.get<MeshRendererComponent>(e);
                auto& tc = meshView.get<TransformComponent>(e);

                bool meshNeedsUpdate = !mrc.MeshCached ||
                                       mrc.CachedMeshHandle != mrc.MeshData ||
                                       !mrc.MeshCachedLoaded;
                if (meshNeedsUpdate && mrc.MeshData != 0) {
                    mrc.MeshCached = AssetManager::GetMesh(mrc.MeshData);
                    mrc.CachedMeshHandle = mrc.MeshData;
                    mrc.MeshCachedLoaded = AssetManager::IsAssetLoaded(mrc.MeshData);
                }
                Ref<Mesh> mesh = mrc.MeshCached;
                if (!mesh) {
                    mesh = m_DefaultCubeMesh;
                }

                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) {
                    continue;
                }

                glm::mat4 model = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::mat4 invModel = glm::inverse(model);

                const auto& bounds = mesh->GetBounds();
                glm::vec3 worldCenter = glm::vec3(model * glm::vec4(bounds.Center, 1.0f));
                float sX = glm::length(glm::vec3(model[0]));
                float sY = glm::length(glm::vec3(model[1]));
                float sZ = glm::length(glm::vec3(model[2]));
                float maxScale = std::max(sX, std::max(sY, sZ));
                float worldRadius = (bounds.Radius > 0.001f ? bounds.Radius : 1.0f) * maxScale * 1.15f;

                auto slices = CollectMeshDrawSlices(mesh, geom.indexCount);
                bool anyMasked = false;
                for (const auto& s : slices) {
                    Ref<MaterialAsset> m = ResolveSubmeshMaterial(mrc, s.materialIndex);
                    if (m && m->Properties.BlendMode == EBlendMode::Masked) { anyMasked = true; break; }
                }

                if (!anyMasked) {
                    shadowCasters.push_back({ mesh, geom, 0u, geom.indexCount, model, invModel, worldCenter, worldRadius });
                } else {
                    for (const auto& slice : slices) {
                        Ref<MaterialAsset> mat = ResolveSubmeshMaterial(mrc, slice.materialIndex);
                        ShadowCasterItem scItem;
                        scItem.mesh = mesh;
                        scItem.geom = geom;
                        scItem.startIndex = slice.startIndex;
                        scItem.indexCount = slice.indexCount;
                        scItem.model = model;
                        scItem.invModel = invModel;
                        scItem.worldCenter = worldCenter;
                        scItem.worldRadius = worldRadius;
                        if (mat && mat->Properties.BlendMode == EBlendMode::Masked) {
                            scItem.isMasked = true;
                            glm::vec4 baseColor = mat->Data.GetColor("BaseColor", glm::vec4(0.0f));
                            if (baseColor == glm::vec4(0.0f)) {
                                baseColor = mat->Data.GetColor("AlbedoColor", glm::vec4(1.0f));
                            }
                            float opacity = mat->Data.GetScalar("Opacity", 1.0f);
                            baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
                            scItem.baseColor = baseColor;
                            scItem.alphaCutoff = mat->Properties.OpacityMaskClipValue;
                            scItem.albedoTex = m_DefaultWhiteTexture.Get();
                            AssetHandle hAlb = mat->Data.GetTexture("AlbedoMap");
                            if (!hAlb) hAlb = mat->Data.GetTexture("BaseColorMap");
                            if (hAlb != 0) {
                                if (auto t = GetOrCreateTexture(hAlb, cl, true)) {
                                    scItem.albedoTex = t.Get();
                                    scItem.useAlbedoMap = 1.0f;
                                }
                            }
                        }
                        shadowCasters.push_back(std::move(scItem));
                    }
                }
            }
        }

        uint32_t totalShadowPasses = CASCADE_COUNT + static_cast<uint32_t>(shadowSpotLights.size()) + static_cast<uint32_t>(shadowPointLights.size()) * 6;
        m_Stats.shadowTotalInstances = static_cast<uint32_t>(shadowCasters.size()) * totalShadowPasses;

        struct ShadowFrustumPlanes {
            glm::vec4 planes[6];

            static ShadowFrustumPlanes FromMatrix(const glm::mat4& m) {
                ShadowFrustumPlanes f;
                // [0, 1] clip space:
                f.planes[0] = glm::vec4(m[0][3] + m[0][0], m[1][3] + m[1][0], m[2][3] + m[2][0], m[3][3] + m[3][0]); // Left
                f.planes[1] = glm::vec4(m[0][3] - m[0][0], m[1][3] - m[1][0], m[2][3] - m[2][0], m[3][3] - m[3][0]); // Right
                f.planes[2] = glm::vec4(m[0][3] + m[0][1], m[1][3] + m[1][1], m[2][3] + m[2][1], m[3][3] + m[3][1]); // Bottom
                f.planes[3] = glm::vec4(m[0][3] - m[0][1], m[1][3] - m[1][1], m[2][3] - m[2][1], m[3][3] - m[3][1]); // Top
                f.planes[4] = glm::vec4(m[0][2],            m[1][2],            m[2][2],            m[3][2]);            // Near
                f.planes[5] = glm::vec4(m[0][3] - m[0][2], m[1][3] - m[1][2], m[2][3] - m[2][2], m[3][3] - m[3][2]); // Far

                for (int p = 0; p < 6; ++p) {
                    float len = glm::length(glm::vec3(f.planes[p]));
                    if (len > 1e-6f) f.planes[p] /= len;
                }
                return f;
            }

            bool IntersectsSphere(const glm::vec3& center, float radius) const {
                for (int p = 0; p < 6; ++p) {
                    float dist = glm::dot(glm::vec3(planes[p]), center) + planes[p].w;
                    if (dist < -radius) return false;
                }
                return true;
            }
        };

        // Shadow Mesh Draw Helper Lambda with Light-oriented Frustum Culling and Instanced Transform Batching
        auto renderShadowMeshes = [&](nvrhi::IFramebuffer* fb, uint32_t resolution, const glm::mat4& lightSpaceMatrix, float maxRange = 1000.0f, const glm::vec3& lightPos = glm::vec3(0.0f), bool isPointLight = false, bool isSpotLight = false) {
            if (!fb || !m_ShadowPipeline || !m_ShadowBindingSet || shadowCasters.empty()) return;

            ShadowFrustumPlanes frustum = ShadowFrustumPlanes::FromMatrix(lightSpaceMatrix);

            struct MeshBatch {
                MeshGeometryGPU geom;
                uint32_t startIndex = 0;
                uint32_t indexCount = 0;
                std::vector<glm::mat4> transforms;
            };
            struct BatchKey {
                void* vb = nullptr;
                uint32_t startIndex = 0;
                uint32_t indexCount = 0;
                bool operator==(const BatchKey& o) const {
                    return vb == o.vb && startIndex == o.startIndex && indexCount == o.indexCount;
                }
            };
            std::vector<BatchKey> batchKeys;
            std::vector<MeshBatch> batches;
            std::vector<const ShadowCasterItem*> maskedItems;

            for (const auto& item : shadowCasters) {
                // Distance / range culling for localized lights
                if (isPointLight || isSpotLight) {
                    float d = glm::distance(item.worldCenter, lightPos);
                    if (d - item.worldRadius > maxRange) {
                        m_Stats.shadowCulledInstances++;
                        continue;
                    }
                    if (!frustum.IntersectsSphere(item.worldCenter, item.worldRadius)) {
                        m_Stats.shadowCulledInstances++;
                        continue;
                    }
                } else {
                    // For directional light cascades, avoid aggressive frustum culling that can eliminate
                    // casters between the sun and the camera frustum slices unless scene has many casters.
                    if (shadowCasters.size() > 64) {
                        if (!frustum.IntersectsSphere(item.worldCenter, item.worldRadius * 2.5f)) {
                            m_Stats.shadowCulledInstances++;
                            continue;
                        }
                    }
                }

                if (item.isMasked && m_ShadowMaskedPipeline) {
                    maskedItems.push_back(&item);
                    continue;
                }

                BatchKey bk{ item.geom.vertexBuffer.Get(), item.startIndex, item.indexCount };
                int foundIdx = -1;
                for (size_t i = 0; i < batchKeys.size(); ++i) {
                    if (batchKeys[i] == bk) { foundIdx = static_cast<int>(i); break; }
                }
                if (foundIdx < 0) {
                    batchKeys.push_back(bk);
                    batches.push_back({ item.geom, item.startIndex, item.indexCount, { item.model } });
                } else {
                    batches[foundIdx].transforms.push_back(item.model);
                }
            }

            if (batches.empty() && maskedItems.empty()) return;

            // 1. Opaque shadow casters (fast depth-only instanced batching)
            if (!batches.empty()) {
                if (m_ShadowTransformsBuffer) {
                    for (const auto& b : batches) {
                        if (b.transforms.empty()) continue;

                        cl->writeBuffer(m_ShadowTransformsBuffer.Get(), b.transforms.data(), b.transforms.size() * sizeof(glm::mat4));

                        if (m_ObjectCB) {
                            ObjectConstantBufferData objData{};
                            objData.Model = b.transforms[0];
                            objData.InvModel = glm::inverse(b.transforms[0]);
                            objData.PrevModel = b.transforms[0];
                            cl->writeBuffer(m_ObjectCB.Get(), &objData, sizeof(objData));
                        }

                        nvrhi::GraphicsState shadowState;
                        shadowState.setPipeline(m_ShadowPipeline.Get());
                        shadowState.setFramebuffer(fb);
                        shadowState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(resolution), float(resolution))
                        ));
                        shadowState.addBindingSet(m_ShadowBindingSet.Get());
                        shadowState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(b.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                        shadowState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(b.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                        cl->setGraphicsState(shadowState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(b.indexCount > 0 ? b.indexCount : b.geom.indexCount);
                        args.setStartIndexLocation(b.startIndex);
                        args.setInstanceCount(static_cast<uint32_t>(b.transforms.size()));
                        args.setStartInstanceLocation(0);
                        cl->drawIndexed(args);
                        m_Stats.shadowDrawCalls++;
                    }
                } else {
                    for (const auto& b : batches) {
                        for (const auto& model : b.transforms) {
                            ObjectConstantBufferData objData{};
                            objData.Model = model;
                            objData.InvModel = glm::inverse(model);
                            objData.PrevModel = model;
                            if (m_ObjectCB) {
                                cl->writeBuffer(m_ObjectCB.Get(), &objData, sizeof(objData));
                            }

                            nvrhi::GraphicsState shadowState;
                            shadowState.setPipeline(m_ShadowPipeline.Get());
                            shadowState.setFramebuffer(fb);
                            shadowState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                                nvrhi::Viewport(float(resolution), float(resolution))
                            ));
                            shadowState.addBindingSet(m_ShadowBindingSet.Get());
                            shadowState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(b.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                            shadowState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(b.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                            cl->setGraphicsState(shadowState);

                            nvrhi::DrawArguments args;
                            args.setVertexCount(b.indexCount > 0 ? b.indexCount : b.geom.indexCount);
                            args.setStartIndexLocation(b.startIndex);
                            args.setInstanceCount(1);
                            cl->drawIndexed(args);
                            m_Stats.shadowDrawCalls++;
                        }
                    }
                }
            }

            // 2. Alpha-Masked shadow casters (leaves/grass/cutouts via clip(alpha - clipValue))
            if (!maskedItems.empty() && m_ShadowMaskedPipeline && m_ObjectCB && m_MaterialCB) {
                for (const ShadowCasterItem* item : maskedItems) {
                    auto maskedSet = GetOrCreateShadowMaskedBindingSet(item->albedoTex);
                    if (!maskedSet) continue;

                    ObjectConstantBufferData objData{};
                    objData.Model = item->model;
                    objData.InvModel = item->invModel;
                    objData.PrevModel = item->model;
                    cl->writeBuffer(m_ObjectCB.Get(), &objData, sizeof(objData));

                    MaterialConstantBufferData matCB{};
                    matCB.BaseColor = item->baseColor;
                    matCB.UseAlbedoMap = item->useAlbedoMap;
                    matCB.AnimationParams.w = 1.0f;
                    matCB.AlphaParams = glm::vec4(1.0f, item->alphaCutoff, 1.0f, 0.0f);
                    cl->writeBuffer(m_MaterialCB.Get(), &matCB, sizeof(matCB));

                    nvrhi::GraphicsState maskedState;
                    maskedState.setPipeline(m_ShadowMaskedPipeline.Get());
                    maskedState.setFramebuffer(fb);
                    maskedState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(resolution), float(resolution))
                    ));
                    maskedState.addBindingSet(maskedSet.Get());
                    maskedState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(item->geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                    maskedState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(item->geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                    cl->setGraphicsState(maskedState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(item->indexCount > 0 ? item->indexCount : item->geom.indexCount);
                    args.setStartIndexLocation(item->startIndex);
                    args.setInstanceCount(1);
                    cl->drawIndexed(args);
                    m_Stats.shadowDrawCalls++;
                }
            }
        };

        // =========================================================================
        // Pass 1a-c: Shadow Pre-Pass (Directional, Spot, Point)
        // =========================================================================
        {
            GPUProfileScope scopeShadow("Shadow Pre-Pass");
            cbData.Padding[1] = (m_ShadowTransformsBuffer != nullptr) ? 1.0f : 0.0f;
            if (m_ObjectCB) {
                ObjectConstantBufferData dummyObj{};
                dummyObj.Model = glm::mat4(1.0f);
                dummyObj.InvModel = glm::mat4(1.0f);
                dummyObj.PrevModel = glm::mat4(1.0f);
                cl->writeBuffer(m_ObjectCB.Get(), &dummyObj, sizeof(dummyObj));
            }

            if (m_ShadowDepthTexture && m_ShadowPipeline && m_ShadowBindingSet) {
                cl->setTextureState(m_ShadowDepthTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                cl->commitBarriers();

                cl->clearDepthStencilTexture(m_ShadowDepthTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
                for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
                    if (m_ShadowCascadeFramebuffers[c]) {
                        cbData.LightSpaceMatrix = m_CascadeLightSpaceMatrices[c];
                        if (m_SceneCB) {
                            cl->writeBuffer(m_SceneCB.Get(), &cbData, sizeof(cbData));
                        }
                        renderShadowMeshes(m_ShadowCascadeFramebuffers[c].Get(), SHADOW_MAP_RESOLUTION, m_CascadeLightSpaceMatrices[c]);
                    }
                }
                cbData.LightSpaceMatrix = m_CascadeLightSpaceMatrices[0];

                cl->setTextureState(m_ShadowDepthTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            // Dynamic Shadow Map Caching: Verify if static geometry has moved/changed
            size_t geomHash = 0;
            for (const auto& item : shadowCasters) {
                geomHash ^= std::hash<void*>()(item.mesh.get()) + 0x9e3779b9 + (geomHash << 6) + (geomHash >> 2);
                geomHash ^= std::hash<float>()(item.model[3][0]) + 0x9e3779b9 + (geomHash << 6) + (geomHash >> 2);
                geomHash ^= std::hash<float>()(item.model[3][1]) + 0x9e3779b9 + (geomHash << 6) + (geomHash >> 2);
                geomHash ^= std::hash<float>()(item.model[3][2]) + 0x9e3779b9 + (geomHash << 6) + (geomHash >> 2);
            }
            bool geometryDirty = (geomHash != m_LastShadowGeometryHash);
            if (geometryDirty) {
                m_LastShadowGeometryHash = geomHash;
                for (auto& c : m_SpotShadowCache) c.Valid = false;
                for (auto& c : m_PointShadowCache) c.Valid = false;
            }

            // =========================================================================
            // Pass 1b: Spot Light Shadow Depth Passes (Texture2DArray with Static Caching)
            // =========================================================================
            for (size_t sIdx = 0; sIdx < shadowSpotLights.size(); ++sIdx) {
                const auto& spot = shadowSpotLights[sIdx];
                auto& cache = m_SpotShadowCache[sIdx];

                bool canReuse = !geometryDirty &&
                                cache.Valid &&
                                cache.EntityID == spot.entityID &&
                                glm::distance(cache.Position, spot.position) < 0.001f &&
                                glm::distance(cache.Direction, spot.direction) < 0.001f &&
                                std::abs(cache.Range - spot.range) < 0.001f &&
                                std::abs(cache.InnerAngle - spot.innerAngle) < 0.001f &&
                                std::abs(cache.OuterAngle - spot.outerAngle) < 0.001f;

                if (canReuse) {
                    m_Stats.cachedShadowsUsed++;
                    continue;
                }

                if (m_SpotShadowArrayTexture && m_SpotShadowArrayFramebuffers[sIdx] && m_ShadowPipeline && m_ShadowBindingSet) {
                    cl->setTextureState(m_SpotShadowArrayTexture.Get(), nvrhi::TextureSubresourceSet().setArraySlices(static_cast<uint32_t>(sIdx), 1), nvrhi::ResourceStates::DepthWrite);
                    cl->commitBarriers();

                    cl->clearDepthStencilTexture(
                        m_SpotShadowArrayTexture.Get(),
                        nvrhi::TextureSubresourceSet().setArraySlices(static_cast<uint32_t>(sIdx), 1),
                        true, 1.0f, false, 0
                    );
                    cbData.LightSpaceMatrix = spot.lightSpaceMatrix;
                    if (m_SceneCB) {
                        cl->writeBuffer(m_SceneCB.Get(), &cbData, sizeof(cbData));
                    }
                    renderShadowMeshes(m_SpotShadowArrayFramebuffers[sIdx].Get(), SPOT_SHADOW_MAP_RESOLUTION, spot.lightSpaceMatrix, spot.range, spot.position, false, true);

                    // Backward compatibility for slot 0:
                    if (sIdx == 0 && m_SpotShadowDepthTexture && m_SpotShadowFramebuffer) {
                        cl->setTextureState(m_SpotShadowDepthTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                        cl->commitBarriers();
                        cl->clearDepthStencilTexture(m_SpotShadowDepthTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
                        renderShadowMeshes(m_SpotShadowFramebuffer.Get(), SPOT_SHADOW_MAP_RESOLUTION, spot.lightSpaceMatrix, spot.range, spot.position, false, true);
                        cl->setTextureState(m_SpotShadowDepthTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                        cl->commitBarriers();
                    }

                    cl->setTextureState(m_SpotShadowArrayTexture.Get(), nvrhi::TextureSubresourceSet().setArraySlices(static_cast<uint32_t>(sIdx), 1), nvrhi::ResourceStates::ShaderResource);
                    cl->commitBarriers();

                    cache.EntityID = spot.entityID;
                    cache.Position = spot.position;
                    cache.Direction = spot.direction;
                    cache.Range = spot.range;
                    cache.InnerAngle = spot.innerAngle;
                    cache.OuterAngle = spot.outerAngle;
                    cache.Valid = true;
                }
            }
            for (size_t sIdx = shadowSpotLights.size(); sIdx < MAX_SHADOW_SPOT_LIGHTS; ++sIdx) {
                m_SpotShadowCache[sIdx].Valid = false;
            }

            // =========================================================================
            // Pass 1c: Point Light Cubemap Shadow Depth Passes (TextureCubeArray with Static Caching)
            // =========================================================================
            for (size_t pIdx = 0; pIdx < shadowPointLights.size(); ++pIdx) {
                const auto& pt = shadowPointLights[pIdx];
                auto& cache = m_PointShadowCache[pIdx];

                bool canReuse = !geometryDirty &&
                                cache.Valid &&
                                cache.EntityID == pt.entityID &&
                                glm::distance(cache.Position, pt.position) < 0.001f &&
                                std::abs(cache.Radius - pt.radius) < 0.001f;

                if (canReuse) {
                    m_Stats.cachedShadowsUsed++;
                    continue;
                }

                if (m_PointShadowArrayTexture && m_PointShadowArrayFaceFramebuffers[pIdx][0] && m_ShadowPipeline && m_ShadowBindingSet) {
                    cl->setTextureState(m_PointShadowArrayTexture.Get(), nvrhi::TextureSubresourceSet().setArraySlices(static_cast<uint32_t>(pIdx * 6), 6), nvrhi::ResourceStates::DepthWrite);
                    cl->commitBarriers();

                    cl->clearDepthStencilTexture(
                        m_PointShadowArrayTexture.Get(),
                        nvrhi::TextureSubresourceSet().setArraySlices(static_cast<uint32_t>(pIdx * 6), 6),
                        true, 1.0f, false, 0
                    );
                    for (uint32_t face = 0; face < 6; ++face) {
                        if (m_PointShadowArrayFaceFramebuffers[pIdx][face]) {
                            glm::mat4 faceMatrix = pt.faceMatrices[face];
                            cbData.LightSpaceMatrix = faceMatrix;
                            if (m_SceneCB) {
                                cl->writeBuffer(m_SceneCB.Get(), &cbData, sizeof(cbData));
                            }
                            renderShadowMeshes(m_PointShadowArrayFaceFramebuffers[pIdx][face].Get(), POINT_SHADOW_MAP_RESOLUTION, faceMatrix, pt.radius, pt.position, true, false);

                            // Backward compatibility for slot 0:
                            if (pIdx == 0 && m_PointShadowTexture && m_PointShadowFaceFramebuffers[face]) {
                                if (face == 0) {
                                    cl->setTextureState(m_PointShadowTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
                                    cl->commitBarriers();
                                    cl->clearDepthStencilTexture(m_PointShadowTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
                                }
                                renderShadowMeshes(m_PointShadowFaceFramebuffers[face].Get(), POINT_SHADOW_MAP_RESOLUTION, faceMatrix, pt.radius, pt.position, true, false);
                                if (face == 5) {
                                    cl->setTextureState(m_PointShadowTexture.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                                    cl->commitBarriers();
                                }
                            }
                        }
                    }

                    cl->setTextureState(m_PointShadowArrayTexture.Get(), nvrhi::TextureSubresourceSet().setArraySlices(static_cast<uint32_t>(pIdx * 6), 6), nvrhi::ResourceStates::ShaderResource);
                    cl->commitBarriers();

                    cache.EntityID = pt.entityID;
                    cache.Position = pt.position;
                    cache.Radius = pt.radius;
                    cache.Valid = true;
                }
            }
            for (size_t pIdx = shadowPointLights.size(); pIdx < MAX_SHADOW_POINT_LIGHTS; ++pIdx) {
                m_PointShadowCache[pIdx].Valid = false;
            }

            cbData.Padding[1] = 0.0f;
        }

        // Jitter camera projection if TAA is enabled
        glm::vec2 currentJitter = glm::vec2(0.0f);
        glm::mat4 activeProj = proj;
        if (m_TAAEnabled) {
            m_PostProcessingEnabled = true;
            float jx = Halton(tempCtx.TAAFrameIndex + 1, 2) - 0.5f;
            float jy = Halton(tempCtx.TAAFrameIndex + 1, 3) - 0.5f;
            float vpW = float(viewport->GetWidth() > 0 ? viewport->GetWidth() : 1280);
            float vpH = float(viewport->GetHeight() > 0 ? viewport->GetHeight() : 720);
            currentJitter = glm::vec2(jx / vpW, jy / vpH);
            tempCtx.CurrentCameraJitter = currentJitter;
            glm::vec2 jitterNDC = currentJitter * 2.0f;
            activeProj[2][0] += jitterNDC.x;
            activeProj[2][1] += jitterNDC.y;
        } else {
            tempCtx.CurrentCameraJitter = glm::vec2(0.0f);
        }

        glm::mat4 activeViewProj = activeProj * view;

        // Restore SceneCB for Main Passes
        cbData.Proj = activeProj;
        cbData.ViewProj = activeViewProj;
        cbData.InvViewProj = glm::inverse(activeViewProj);
        cbData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : (proj * view);
        cbData.CameraJitter = glm::vec4(currentJitter.x, currentJitter.y, tempCtx.PrevCameraJitter.x, tempCtx.PrevCameraJitter.y);
        cbData.LightSpaceMatrix = lightSpaceMatrix;
        cbData.SpotLightSpaceMatrix = spotLightSpaceMatrix;

        if (m_RenderPath == NVRHIRenderPath::Deferred) {
            bool gbufferOk = CreateGBufferResources(viewport->GetWidth(), viewport->GetHeight());
            bool pipeOk = gbufferOk && InitDeferredPipelines();

            if (!gbufferOk || !pipeOk) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Deferred Shading setup failed, fallback to Forward.");
                m_RenderPath = NVRHIRenderPath::Forward;
            }
        }

        if (scene) {
            auto ppView = scene->GetRegistry().view<PostProcessVolumeComponent>();
            for (auto e : ppView) {
                const auto& pp = ppView.get<PostProcessVolumeComponent>(e);
                if (pp.Enabled) {
                    m_PostProcessingEnabled = true;
                    m_BloomEnabled = pp.BloomEnabled;
                    m_BloomIntensity = pp.BloomIntensity;
                    m_BloomThreshold = pp.BloomThreshold;
                    if (pp.OverrideSSR) {
                        m_SSREnabled = pp.SSREnabled;
                        m_SSRMaxRoughness = pp.SSRMaxRoughness;
                        m_SSRIntensity = pp.SSRIntensity;
                        m_SSRMaxSteps = uint32_t(std::max(1, pp.SSRSteps));
                    }
                    break;
                }
            }
        }

        if (m_PostProcessingEnabled) {
            bool ppPipeOk = InitPostProcessPipelines();
            bool ppResOk = ppPipeOk && CreatePostProcessResources(viewport->GetWidth(), viewport->GetHeight());
            if (!ppPipeOk || !ppResOk) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Post-Processing setup failed, fallback to direct rendering.");
                m_PostProcessingEnabled = false;
            }
        }

        // Set RawHDR flag and ReversedZ flag in SceneCB padding:
        // [0]: RawHDR (1.0f when post-processing is enabled, 0.0f otherwise)
        // [1]: ReversedZ (1.0f when Reversed-Z depth is active, 0.0f otherwise)
        cbData.Padding[0] = m_PostProcessingEnabled ? 1.0f : 0.0f;
        cbData.Padding[1] = m_ReversedZEnabled ? 1.0f : 0.0f;
        if (m_SceneCB) {
            cl->writeBuffer(m_SceneCB.Get(), &cbData, sizeof(cbData));
        }

        nvrhi::IFramebuffer* targetFb = (m_PostProcessingEnabled && m_HDRSceneFramebuffer) ? m_HDRSceneFramebuffer.Get() : viewport->GetFramebuffer();
        if (m_PostProcessingEnabled && m_HDRSceneColorTexture) {
            cl->clearTextureFloat(m_HDRSceneColorTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            if (m_HDRSceneDepthTexture && m_RenderPath == NVRHIRenderPath::Forward) {
                cl->clearDepthStencilTexture(m_HDRSceneDepthTexture.Get(), nvrhi::AllSubresources, true, m_ReversedZEnabled ? 0.0f : 1.0f, false, 0);
            }
        }

        if (m_RenderPath == NVRHIRenderPath::Deferred) {
            auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();

            // =========================================================================
            // Deferred Pass 2: G-Buffer MRT Geometry Pass
            // =========================================================================
            GPUProfileScope scopeGBuffer("GBuffer Pass");

            // Explicitly transition G-Buffer render targets and depth to write states
            if (m_GBufferAlbedo) cl->setTextureState(m_GBufferAlbedo.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_GBufferNormal) cl->setTextureState(m_GBufferNormal.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_GBufferMaterial) cl->setTextureState(m_GBufferMaterial.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_GBufferVelocity) cl->setTextureState(m_GBufferVelocity.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_GBufferDepth) cl->setTextureState(m_GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
            cl->commitBarriers();

            cl->clearTextureFloat(m_GBufferAlbedo.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            cl->clearTextureFloat(m_GBufferNormal.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            cl->clearTextureFloat(m_GBufferMaterial.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            if (m_GBufferVelocity) {
                cl->clearTextureFloat(m_GBufferVelocity.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            }
            cl->clearDepthStencilTexture(m_GBufferDepth.Get(), nvrhi::AllSubresources, true, m_ReversedZEnabled ? 0.0f : 1.0f, false, 0);

            if (m_GPUDrivenRenderingEnabled && !m_GBufferBatches.empty()) {
                for (const auto& batch : m_GBufferBatches) {
                    ObjectConstantBufferData batchObjCB{};
                    batchObjCB.BatchStartOffset = batch.batchStartOffset;
                    batchObjCB.UseGPUInstancing = 1;
                    cl->writeBuffer(m_ObjectCB.Get(), &batchObjCB, sizeof(batchObjCB));

                    if (batch.customGraphMat && batch.customGraphMat->ParameterLayout.TotalSize > 0) {
                        auto paramBuf = batch.customGraphMat->BuildParameterBuffer();
                        if (!paramBuf.empty()) {
                            cl->writeBuffer(m_MaterialCB.Get(), paramBuf.data(), std::min((uint32_t)paramBuf.size(), 4096u));
                        } else {
                            MaterialConstantBufferData dummyMatCB{};
                            cl->writeBuffer(m_MaterialCB.Get(), &dummyMatCB, sizeof(dummyMatCB));
                        }
                    } else {
                        MaterialConstantBufferData dummyMatCB{};
                        cl->writeBuffer(m_MaterialCB.Get(), &dummyMatCB, sizeof(dummyMatCB));
                    }

                    nvrhi::GraphicsState state;
                    state.setPipeline(batch.pipeline ? batch.pipeline : m_GBufferPipeline.Get());
                    state.setFramebuffer(m_GBufferFramebuffer.Get());
                    state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(m_GBufferWidth), float(m_GBufferHeight))
                    ));
                    state.addBindingSet(batch.bindingSet);
                    state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(batch.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                    state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(batch.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                    state.setIndirectParams(m_IndirectDrawArgsBuffer.Get());
                    cl->setGraphicsState(state);
                    cl->drawIndexedIndirect(batch.batchIndex * sizeof(nvrhi::DrawIndexedIndirectArguments), 1);

                    m_Stats.drawCalls++;
                    uint32_t batchIndexCount = batch.indexCount > 0 ? batch.indexCount : batch.geom.indexCount;
                    m_Stats.triangles += (batchIndexCount / 3) * batch.maxInstances;
                }
            } else if (!m_GBufferBatches.empty()) {
                // Non-GPU-Driven Direct CPU Draw Loop (UseGPUInstancing = 0)
                for (const auto& batch : m_GBufferBatches) {
                    for (const auto& instItem : batch.instances) {
                        // CPU Frustum Culling when GPU culling is disabled
                        if (m_FrustumCullingEnabled) {
                            glm::vec3 worldC = glm::vec3(instItem.inst.Model * glm::vec4(glm::vec3(instItem.inst.BoundingCenterRadius), 1.0f));
                            float sX = glm::length(glm::vec3(instItem.inst.Model[0]));
                            float sY = glm::length(glm::vec3(instItem.inst.Model[1]));
                            float sZ = glm::length(glm::vec3(instItem.inst.Model[2]));
                            float worldR = instItem.inst.BoundingCenterRadius.w * std::max(sX, std::max(sY, sZ)) * 1.15f;
                            bool outside = false;
                            for (int p = 0; p < 6; ++p) {
                                if (glm::dot(glm::vec3(planes[p]), worldC) + planes[p].w < -worldR) {
                                    outside = true;
                                    break;
                                }
                            }
                            if (outside) {
                                m_Stats.culledInstances++;
                                m_Stats.frustumCulled++;
                                continue;
                            }
                        }

                        ObjectConstantBufferData objCB{};
                        objCB.Model = instItem.inst.Model;
                        objCB.InvModel = instItem.inst.InvModel;
                        objCB.PrevModel = instItem.inst.PrevModel;
                        objCB.BatchStartOffset = 0;
                        objCB.UseGPUInstancing = 0;
                        cl->writeBuffer(m_ObjectCB.Get(), &objCB, sizeof(objCB));

                        if (batch.customGraphMat && batch.customGraphMat->ParameterLayout.TotalSize > 0) {
                            auto paramBuf = batch.customGraphMat->BuildParameterBuffer();
                            if (!paramBuf.empty()) {
                                cl->writeBuffer(m_MaterialCB.Get(), paramBuf.data(), std::min((uint32_t)paramBuf.size(), 4096u));
                            } else {
                                MaterialConstantBufferData dummyMatCB{};
                                cl->writeBuffer(m_MaterialCB.Get(), &dummyMatCB, sizeof(dummyMatCB));
                            }
                        } else {
                            MaterialConstantBufferData matCB{};
                            matCB.BaseColor = instItem.mat.BaseColor;
                            matCB.Metallic = instItem.mat.Metallic;
                            matCB.Roughness = instItem.mat.Roughness;
                            matCB.Specular = instItem.mat.Specular;
                            matCB.UseAlbedoMap = instItem.mat.UseAlbedoMap;
                            matCB.UseNormalMap = instItem.mat.UseNormalMap;
                            matCB.UseRoughnessMap = instItem.mat.UseRoughnessMap;
                            matCB.UseMetallicMap = instItem.mat.UseMetallicMap;
                            matCB.UseEmissionMap = instItem.mat.UseEmissionMap;
                            matCB.EmissionColor = glm::vec3(instItem.mat.EmissionColor);
                            matCB.ShadingModel = instItem.mat.ShadingModel;
                            matCB.SubsurfaceColor = instItem.mat.SubsurfaceColor;
                            matCB.SubsurfaceParams = instItem.mat.SubsurfaceParams;
                            matCB.EffectParams = instItem.mat.EffectParams;
                            matCB.AnimationParams = instItem.mat.AnimationParams;
                            matCB.DistortionParams = instItem.mat.DistortionParams;
                            matCB.HitFlashParams = instItem.mat.HitFlashParams;
                            matCB.AlphaParams = instItem.mat.AlphaParams;
                            cl->writeBuffer(m_MaterialCB.Get(), &matCB, sizeof(matCB));
                        }

                        nvrhi::GraphicsState state;
                        state.setPipeline(batch.pipeline ? batch.pipeline : m_GBufferPipeline.Get());
                        state.setFramebuffer(m_GBufferFramebuffer.Get());
                        state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(m_GBufferWidth), float(m_GBufferHeight))
                        ));
                        state.addBindingSet(batch.bindingSet);
                        state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(batch.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                        state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(batch.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                        cl->setGraphicsState(state);

                        nvrhi::DrawArguments args;
                        uint32_t drawIndexCount = batch.indexCount > 0 ? batch.indexCount : batch.geom.indexCount;
                        args.setVertexCount(drawIndexCount);
                        args.setStartIndexLocation(batch.startIndexLocation);
                        args.setInstanceCount(1);
                        cl->drawIndexed(args);

                        m_Stats.drawCalls++;
                        m_Stats.triangles += drawIndexCount / 3;
                    }
                }
            }

            // Transition depth to ShaderResource for reading in Decals, Hi-Z, SSAO, SSR, Lighting
            if (m_GBufferDepth) {
                cl->setTextureState(m_GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            // =========================================================================
            // Deferred Pass 2.5: Deferred Decals Pass (Screen-Space Projected Box Decals)
            // =========================================================================
            if (m_DeferredDecalsEnabled) {
                GPUProfileScope scopeDecals("Deferred Decals");
                RenderDeferredDecals(cl, scene, view, proj, camPos);
            }

            // Batch transition GBuffer color attachments to ShaderResource for read passes
            if (m_GBufferAlbedo) cl->setTextureState(m_GBufferAlbedo.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            if (m_GBufferNormal) cl->setTextureState(m_GBufferNormal.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            if (m_GBufferMaterial) cl->setTextureState(m_GBufferMaterial.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            if (m_GBufferVelocity) cl->setTextureState(m_GBufferVelocity.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->commitBarriers();

            // Update Hi-Z Depth Pyramid from G-Buffer Depth
            if (m_HiZOcclusionCullingEnabled && m_GBufferDepth) {
                GenerateHiZPyramid(cl, m_GBufferDepth.Get());
            }

            // =========================================================================
            // Deferred Pass 2.8: Hardware Ray Traced Shadows (DXR 1.1 / Vulkan RT)
            // =========================================================================
            if (m_RayTracingEnabled && m_RayTracedShadowsEnabled && m_TLAS && m_Stats.rayTracingSupported) {
                GPUProfileScope scopeRTShadows("Ray Traced Shadows");
                DispatchRayTracedShadows(
                    cl, view, proj, -sunDir,
                    m_RayTracedShadowPenumbraAngle,
                    m_RayTracedShadowSamples,
                    viewport->GetWidth(),
                    viewport->GetHeight()
                );
            }

            // =========================================================================
            // Deferred Pass 3: SSAO & SSAO Blur Passes
            // =========================================================================
            if (m_SSAOEnabled && m_SSAOPipeline && m_SSAOBlurPipeline) {
                nvrhi::ITexture* curSSAODepth = m_GBufferDepth.Get();
                nvrhi::ITexture* curSSAONormal = m_GBufferNormal.Get();
                const bool ssaoDepthChanged = (m_CurrentSSAODepthTex != curSSAODepth);
                const bool ssaoNormalChanged = (m_CurrentSSAONormalTex != curSSAONormal);

                if (!m_SSAOBindingSet || ssaoDepthChanged || ssaoNormalChanged) {
                    m_CurrentSSAODepthTex = curSSAODepth;
                    m_CurrentSSAONormalTex = curSSAONormal;
                    nvrhi::BindingSetDesc ssaoSetDesc;
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, curSSAODepth ? curSSAODepth : m_DefaultWhiteTexture.Get()));
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, curSSAONormal ? curSSAONormal : m_DefaultWhiteTexture.Get()));
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                    m_SSAOBindingSet = dev->createBindingSet(ssaoSetDesc, m_SSAOBindingLayout.Get());
                }

                if (m_SSAOBindingSet && m_SSAOFramebuffer) {
                    nvrhi::GraphicsState ssaoState;
                    ssaoState.setPipeline(m_SSAOPipeline.Get());
                    ssaoState.setFramebuffer(m_SSAOFramebuffer.Get());
                    ssaoState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(m_GBufferWidth), float(m_GBufferHeight))
                    ));
                    ssaoState.addBindingSet(m_SSAOBindingSet.Get());
                    cl->setGraphicsState(ssaoState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;
                }

                if (!m_SSAOBlurBindingSet || ssaoDepthChanged) {
                    nvrhi::BindingSetDesc blurSetDesc;
                    blurSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
                    blurSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_SSAOTexture.Get()));
                    blurSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, curSSAODepth ? curSSAODepth : m_DefaultWhiteTexture.Get()));
                    blurSetDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                    m_SSAOBlurBindingSet = dev->createBindingSet(blurSetDesc, m_SSAOBlurBindingLayout.Get());
                }

                if (m_SSAOBlurBindingSet && m_SSAOBlurredFramebuffer) {
                    nvrhi::GraphicsState blurState;
                    blurState.setPipeline(m_SSAOBlurPipeline.Get());
                    blurState.setFramebuffer(m_SSAOBlurredFramebuffer.Get());
                    blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(m_GBufferWidth), float(m_GBufferHeight))
                    ));
                    blurState.addBindingSet(m_SSAOBlurBindingSet.Get());
                    cl->setGraphicsState(blurState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;
                }
            } else if (m_SSAOBlurredTexture) {
                cl->clearTextureFloat(m_SSAOBlurredTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(1.0f, 1.0f, 1.0f, 1.0f));
            }

            // =========================================================================
            // Deferred Pass 4: Clustered Light Culling (Compute Shader) & Lighting Pass
            // =========================================================================
            GPUProfileScope scopeLight("Clustered Lighting");
            LightArrayConstantBufferData lightArrayData{};
            lightArrayData.PointLightCount = 0;
            lightArrayData.SpotLightCount = 0;

            std::vector<GPUPointLight> allPointLights;
            allPointLights.reserve(128);
            std::vector<GPUSpotLight> allSpotLights;
            allSpotLights.reserve(64);

            if (scene) {
                auto& reg = scene->GetRegistry();

                auto pointView = reg.view<PointLightComponent, TransformComponent>();
                for (auto e : pointView) {
                    if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                    if (allPointLights.size() >= MAX_CLUSTERED_POINT_LIGHTS) break;

                    auto [plc, tc] = pointView.get<PointLightComponent, TransformComponent>(e);
                    glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                    GPUPointLight pl{};
                    pl.Position = glm::vec4(glm::vec3(worldMat[3]), plc.Radius > 0.1f ? plc.Radius : 10.0f);
                    pl.Color = glm::vec4(plc.Color, plc.Intensity);
                    float shadowSlotIdx = -1.0f;
                    if (plc.CastShadows) {
                        for (size_t s = 0; s < shadowPointLights.size(); ++s) {
                            if (shadowPointLights[s].entityID == static_cast<uint32_t>(e)) {
                                shadowSlotIdx = float(s);
                                break;
                            }
                        }
                    }
                    pl.Params = glm::vec4(plc.Falloff, plc.CastShadows ? 1.0f : 0.0f, shadowSlotIdx, 0.02f);
                    allPointLights.push_back(pl);

                    if (lightArrayData.PointLightCount < 128) {
                        lightArrayData.PointLights[lightArrayData.PointLightCount++] = pl;
                    }
                }

                auto spotView = reg.view<SpotLightComponent, TransformComponent>();
                for (auto e : spotView) {
                    if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                    if (allSpotLights.size() >= MAX_CLUSTERED_SPOT_LIGHTS) break;

                    auto [slc, tc] = spotView.get<SpotLightComponent, TransformComponent>(e);
                    glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                    GPUSpotLight sl{};
                    sl.Position = glm::vec4(glm::vec3(worldMat[3]), slc.Range > 0.1f ? slc.Range : 15.0f);
                    glm::vec3 dir = glm::normalize(glm::vec3(worldMat * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
                    if (glm::length(dir) < 0.001f) dir = glm::vec3(0.0f, -1.0f, 0.0f);
                    sl.Direction = glm::vec4(dir, slc.Intensity);
                    sl.Color = glm::vec4(slc.Color, slc.Falloff);
                    float inner = glm::cos(glm::radians(slc.InnerAngle));
                    float outer = glm::cos(glm::radians(std::max(slc.OuterAngle, slc.InnerAngle + 0.1f)));
                    float shadowSlotIdx = -1.0f;
                    if (slc.CastShadows) {
                        for (size_t s = 0; s < shadowSpotLights.size(); ++s) {
                            if (shadowSpotLights[s].entityID == static_cast<uint32_t>(e)) {
                                shadowSlotIdx = float(s);
                                break;
                            }
                        }
                    }
                    sl.Params = glm::vec4(inner, outer, slc.CastShadows ? 1.0f : 0.0f, shadowSlotIdx);
                    allSpotLights.push_back(sl);

                    if (lightArrayData.SpotLightCount < 64) {
                        lightArrayData.SpotLights[lightArrayData.SpotLightCount++] = sl;
                    }
                }
            }

            if (m_LightArrayCB) {
                cl->writeBuffer(m_LightArrayCB.Get(), &lightArrayData, sizeof(lightArrayData));
            }

            // Upload to clustered buffers
            if (m_ClusteredPointLightsBuffer && !allPointLights.empty()) {
                cl->writeBuffer(m_ClusteredPointLightsBuffer.Get(), allPointLights.data(), allPointLights.size() * sizeof(GPUPointLight));
            }
            if (m_ClusteredSpotLightsBuffer && !allSpotLights.empty()) {
                cl->writeBuffer(m_ClusteredSpotLightsBuffer.Get(), allSpotLights.data(), allSpotLights.size() * sizeof(GPUSpotLight));
            }
            if (m_ClusterIndexAtomicBuffer) {
                uint32_t zeroAtomics[4] = { 0, 0, 0, 0 };
                cl->writeBuffer(m_ClusterIndexAtomicBuffer.Get(), zeroAtomics, sizeof(zeroAtomics));
            }

            if (m_ClusterCB) {
                ClusterConstantBufferData clusterCBData{};
                clusterCBData.View = view;
                clusterCBData.InvProj = glm::inverse(proj);
                clusterCBData.ScreenDim = glm::vec4(float(m_GBufferWidth), float(m_GBufferHeight), 1.0f / float(m_GBufferWidth), 1.0f / float(m_GBufferHeight));
                float zNear = 0.1f;
                float zFar = 1000.0f;
                clusterCBData.DepthParams = glm::vec4(zNear, zFar, std::log(zFar / zNear), 1.0f / std::log(zFar / zNear));
                clusterCBData.PointLightCount = static_cast<uint32_t>(allPointLights.size());
                clusterCBData.SpotLightCount = static_cast<uint32_t>(allSpotLights.size());
                clusterCBData.GridX = CLUSTER_GRID_X;
                clusterCBData.GridY = CLUSTER_GRID_Y;
                clusterCBData.GridZ = CLUSTER_GRID_Z;
                clusterCBData.MaxLightsPerCluster = 64;
                clusterCBData.UseClusteredCulling = m_ClusteredCullingEnabled ? 1 : 0;
                cl->writeBuffer(m_ClusterCB.Get(), &clusterCBData, sizeof(clusterCBData));
            }

            // Dispatch Clustered Light Culling Compute Shader
            if (m_ClusteredCullingEnabled && m_ClusterCullingPipeline && m_ClusterCullingBindingSet) {
                nvrhi::ComputeState cState;
                cState.setPipeline(m_ClusterCullingPipeline.Get());
                cState.addBindingSet(m_ClusterCullingBindingSet.Get());
                cl->setComputeState(cState);
                cl->dispatch(1, 1, CLUSTER_GRID_Z);
            }

            nvrhi::IFramebuffer* lightingFb = targetFb;
            bool rtReflectionsActive = m_RayTracingEnabled && m_RayTracedReflectionsEnabled && m_TLAS && m_Stats.rayTracingSupported;
            bool useScreenSpaceEffects = (m_SSREnabled || m_SSGIEnabled || rtReflectionsActive);
            if (useScreenSpaceEffects) {
                bool combPipeOk = InitSSRCombinePipelines();
                bool combResOk = combPipeOk && CreateSSRCombineResources(viewport->GetWidth(), viewport->GetHeight(), targetFb);
                if (combResOk && m_DeferredLitFramebuffer) {
                    lightingFb = m_DeferredLitFramebuffer.Get();
                    cl->clearTextureFloat(m_DeferredLitTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
                } else {
                    useScreenSpaceEffects = false;
                }
            }

            if (!m_DeferredLightingPipeline || !(m_CurrentDeferredFbInfo == lightingFb->getFramebufferInfo())) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(nullptr);
                pipeDesc.setVertexShader(m_FullscreenVS.Get());
                pipeDesc.setPixelShader(m_DeferredLighting_PS.Get());
                pipeDesc.addBindingLayout(m_DeferredLightingBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullNone();
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);
                pipeDesc.setRenderState(rs);

                m_CurrentDeferredFbInfo = lightingFb->getFramebufferInfo();
                m_DeferredLightingPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    pipeDesc,
                    m_CurrentDeferredFbInfo,
                    0x4445464DULL
                );
            }

            nvrhi::ITexture* irradianceTex = m_CurrentBoundIrradiance ? m_CurrentBoundIrradiance : m_IrradianceTexture.Get();
            nvrhi::ITexture* prefilterTex = m_CurrentBoundPrefilter ? m_CurrentBoundPrefilter : m_PrefilterEnvTexture.Get();
            nvrhi::ITexture* brdfLutTex = m_BRDFLutTexture.Get();

            nvrhi::ITexture* curGBAlbedo = m_GBufferAlbedo.Get();
            nvrhi::ITexture* curGBNormal = m_GBufferNormal.Get();
            nvrhi::ITexture* curGBMat = m_GBufferMaterial.Get();
            nvrhi::ITexture* curGBDepth = m_GBufferDepth.Get();
            nvrhi::ITexture* curSSAO = m_SSAOBlurredTexture ? m_SSAOBlurredTexture.Get() : m_DefaultWhiteTexture.Get();
            nvrhi::ITexture* curShadow = m_ShadowDepthTexture ? m_ShadowDepthTexture.Get() : (m_DefaultShadowTextureArray ? m_DefaultShadowTextureArray.Get() : m_DefaultWhiteTexture.Get());
            nvrhi::ITexture* curSpotShadow = m_SpotShadowArrayTexture ? m_SpotShadowArrayTexture.Get() : (m_SpotShadowDepthTexture ? m_SpotShadowDepthTexture.Get() : m_DefaultWhiteTexture.Get());
            nvrhi::ITexture* curPointShadow = m_PointShadowArrayTexture ? m_PointShadowArrayTexture.Get() : (m_PointShadowTexture ? m_PointShadowTexture.Get() : m_DefaultWhiteTexture.Get());
            nvrhi::ITexture* curRTShadow = (rtShadowsActive && m_RayTracedShadowMaskTexture) ? m_RayTracedShadowMaskTexture.Get() : m_DefaultWhiteTexture.Get();

            if (!m_DeferredLightingBindingSet ||
                m_CurrentDeferredLightingDepthTex != curGBDepth ||
                m_CurrentDeferredLightingAlbedoTex != curGBAlbedo ||
                m_CurrentDeferredLightingNormalTex != curGBNormal ||
                m_CurrentDeferredLightingMatTex != curGBMat ||
                m_CurrentDeferredLightingSSAOTex != curSSAO ||
                m_CurrentDeferredLightingShadowTex != curShadow ||
                m_CurrentDeferredLightingSpotShadowTex != curSpotShadow ||
                m_CurrentDeferredLightingPointShadowTex != curPointShadow ||
                m_CurrentDeferredLightingRTShadowTex != curRTShadow ||
                m_CurrentDeferredLightingIrradianceTex != irradianceTex ||
                m_CurrentDeferredLightingPrefilterTex != prefilterTex ||
                m_CurrentDeferredLightingBRDFLutTex != brdfLutTex)
            {
                m_CurrentDeferredLightingDepthTex = curGBDepth;
                m_CurrentDeferredLightingAlbedoTex = curGBAlbedo;
                m_CurrentDeferredLightingNormalTex = curGBNormal;
                m_CurrentDeferredLightingMatTex = curGBMat;
                m_CurrentDeferredLightingSSAOTex = curSSAO;
                m_CurrentDeferredLightingShadowTex = curShadow;
                m_CurrentDeferredLightingSpotShadowTex = curSpotShadow;
                m_CurrentDeferredLightingPointShadowTex = curPointShadow;
                m_CurrentDeferredLightingRTShadowTex = curRTShadow;
                m_CurrentDeferredLightingIrradianceTex = irradianceTex;
                m_CurrentDeferredLightingPrefilterTex = prefilterTex;
                m_CurrentDeferredLightingBRDFLutTex = brdfLutTex;

                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_LightArrayCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_ClusterCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, curGBAlbedo ? curGBAlbedo : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, curGBNormal ? curGBNormal : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, curGBMat ? curGBMat : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_GBufferEmissive ? m_GBufferEmissive.Get() : m_DefaultBlackTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, curGBDepth ? curGBDepth : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, curSSAO));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(6, curShadow));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(7, curSpotShadow));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(8, curPointShadow));
                setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_ClusteredPointLightsBuffer.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(10, m_ClusteredSpotLightsBuffer.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(11, m_ClusterGridBuffer.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(12, m_ClusterIndexListBuffer.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(13, irradianceTex ? irradianceTex : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(14, prefilterTex ? prefilterTex : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(15, brdfLutTex ? brdfLutTex : m_DefaultWhiteTexture.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(16, curRTShadow));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_ShadowComparisonSampler ? m_ShadowComparisonSampler.Get() : m_DefaultSampler.Get()));
                m_DeferredLightingBindingSet = dev->createBindingSet(setDesc, m_DeferredLightingBindingLayout.Get());
            }

            if (m_DeferredLightingPipeline && m_DeferredLightingBindingSet) {
                nvrhi::GraphicsState lightingState;
                lightingState.setPipeline(m_DeferredLightingPipeline.Get());
                lightingState.setFramebuffer(lightingFb);
                lightingState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                lightingState.addBindingSet(m_DeferredLightingBindingSet.Get());
                cl->setGraphicsState(lightingState);

                nvrhi::DrawArguments args;
                args.setVertexCount(3);
                args.setInstanceCount(1);
                cl->draw(args);

                m_Stats.drawCalls++;
            }

            // =========================================================================
            // Deferred Pass 4.5: Forward Emissive Pass (Additive HDR Emission)
            // Eliminates 8B Emissive RT from G-Buffer MRT while supporting full HDR emission!
            // =========================================================================
            if (m_GBufferDepth) {
                cl->setTextureState(m_GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthRead);
                cl->commitBarriers();
            }
            RenderForwardEmissivePass(cl, scene, lightingFb, view, proj, viewport->GetWidth(), viewport->GetHeight());
            if (m_GBufferDepth && ((m_ProceduralSkyEnabled && effectiveSkyEnabled) || (m_VolumetricCloudsEnabled && effectiveSkyEnabled))) {
                cl->setTextureState(m_GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            // Procedural Sky Pass (Physical Atmosphere on background pixels depth >= 0.9999f)
            if (m_ProceduralSkyEnabled && effectiveSkyEnabled && m_GBufferDepth) {
                if (InitProceduralSkyPipelines()) {
                    ProceduralSkyConstantBufferData skyData{};
                    skyData.InvViewProj = glm::inverse(proj * view);
                    skyData.CameraPos = glm::vec4(camPos, sunIntensity);
                    skyData.SunDir = glm::vec4(sunDir, 0.9996f);
                    skyData.SunColor = glm::vec4(sunColor, m_TotalTime);
                    skyData.RayleighParams = glm::vec4(rayleighScattering, rayleighScaleHeight);
                    skyData.MieParams = glm::vec4(mieScattering, mieScaleHeight);
                    skyData.AtmosphereParams = glm::vec4(planetRadius, atmosphereRadius, mieDirectionalG, m_ReversedZEnabled ? 1.0f : 0.0f);
                    skyData.SkyAndHorizonTint = glm::vec4(skyTint, cloudsDensity);
                    skyData.HorizonTintAndClouds = glm::vec4(horizonTint, cloudsHeight);
                    cl->writeBuffer(m_ProceduralSkyCB.Get(), &skyData, sizeof(skyData));

                    auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
                    if (!m_ProceduralSkyPipeline || !(m_CurrentProceduralSkyFbInfo == lightingFb->getFramebufferInfo())) {
                        m_CurrentProceduralSkyFbInfo = lightingFb->getFramebufferInfo();
                        nvrhi::GraphicsPipelineDesc skyPipeDesc;
                        skyPipeDesc.setInputLayout(nullptr);
                        skyPipeDesc.setVertexShader(m_ProceduralSky_VS.Get());
                        skyPipeDesc.setPixelShader(m_ProceduralSky_PS.Get());
                        skyPipeDesc.addBindingLayout(m_ProceduralSkyBindingLayout.Get());
                        skyPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                        skyPipeDesc.renderState.rasterState.setCullNone();
                        skyPipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
                        skyPipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
                        m_ProceduralSkyPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                            dev, skyPipeDesc, m_CurrentProceduralSkyFbInfo, 0x50534B59ULL // "PSKY"
                        );
                    }

                    nvrhi::ITexture* currentSkyDepth = m_GBufferDepth ? m_GBufferDepth.Get() : nullptr;
                    if (!m_ProceduralSkyBindingSet || m_CurrentSkyDepthTex != currentSkyDepth) {
                        m_CurrentSkyDepthTex = currentSkyDepth;
                        nvrhi::BindingSetDesc set;
                        set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ProceduralSkyCB.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, currentSkyDepth ? currentSkyDepth : m_DefaultWhiteTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                        m_ProceduralSkyBindingSet = dev->createBindingSet(set, m_ProceduralSkyBindingLayout.Get());
                    }

                    if (m_ProceduralSkyPipeline && m_ProceduralSkyBindingSet) {
                        nvrhi::GraphicsState skyState;
                        skyState.setPipeline(m_ProceduralSkyPipeline.Get());
                        skyState.setFramebuffer(lightingFb);
                        skyState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        skyState.addBindingSet(m_ProceduralSkyBindingSet.Get());
                        cl->setGraphicsState(skyState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Stats.drawCalls++;
                    }
                }
            }

            // Volumetric 3D Clouds Pass (Deferred)
            if (m_VolumetricCloudsEnabled && m_HasActiveClouds && effectiveSkyEnabled && m_GBufferDepth) {
                GPUProfileScope scopeClouds("Volumetric Clouds");
                RenderVolumetricClouds(
                    cl, lightingFb, m_GBufferDepth.Get(),
                    view, proj, camPos,
                    viewport->GetWidth(), viewport->GetHeight(),
                    sunDir, sunColor, sunIntensity
                );
            }

            // =========================================================================
            // Deferred Pass 5: Screen-Space GI (SSGI) & Screen-Space Reflections (SSR)
            // =========================================================================
            GPUProfileScope scopeSSR("SSR & SSGI");
            if (useScreenSpaceEffects) {
                // 1. SSGI Pass
                if (m_SSGIEnabled) {
                    bool ssgiPipeOk = InitSSGIPipelines();
                    bool ssgiResOk = ssgiPipeOk && CreateSSGIResources(viewport->GetWidth(), viewport->GetHeight());
                    if (ssgiResOk && m_SSGIPipeline && m_SSGIBlurPipeline && m_SSGIBindingSet && m_SSGIBlurBindingSet) {
                        SSGIConstantBufferData ssgiData{};
                        ssgiData.Proj = proj;
                        ssgiData.InvProj = glm::inverse(proj);
                        ssgiData.View = view;
                        ssgiData.InvViewProj = glm::inverse(proj * view);
                        ssgiData.ScreenSizeAndRadius = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), m_SSGIRadius);
                        ssgiData.SSGIParams = glm::vec4(float(m_SSGISteps), float(m_SSGIRays), m_SSGIBias, m_SSGIIntensity);
                        cl->writeBuffer(m_SSGICB.Get(), &ssgiData, sizeof(ssgiData));

                        // SSGI Raymarching
                        nvrhi::GraphicsState ssgiState;
                        ssgiState.setPipeline(m_SSGIPipeline.Get());
                        ssgiState.setFramebuffer(m_SSGIFramebuffer.Get());
                        ssgiState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        ssgiState.addBindingSet(m_SSGIBindingSet.Get());
                        cl->setGraphicsState(ssgiState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Stats.drawCalls++;

                        // SSGI Bilateral Blur
                        nvrhi::GraphicsState blurState;
                        blurState.setPipeline(m_SSGIBlurPipeline.Get());
                        blurState.setFramebuffer(m_SSGIBlurredFramebuffer.Get());
                        blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        blurState.addBindingSet(m_SSGIBlurBindingSet.Get());
                        cl->setGraphicsState(blurState);
                        cl->draw(args);
                        m_Stats.drawCalls++;
                    }
                }

                // 2. Hardware Ray Traced Reflections (Off-Screen & Contact Reflections)
                bool rtReflectionsActive = m_RayTracingEnabled && m_RayTracedReflectionsEnabled && m_TLAS && m_Stats.rayTracingSupported;
                if (rtReflectionsActive) {
                    GPUProfileScope scopeRTReflections("Ray Traced Reflections");
                    DispatchRayTracedReflections(
                        cl, view, proj, camPos,
                        m_RayTracedReflectionMaxDistance,
                        m_RayTracedReflectionRoughnessCutoff,
                        m_RayTracedReflectionSamples,
                        viewport->GetWidth(),
                        viewport->GetHeight()
                    );
                }

                // 2.5 Hybrid Screen-Space Reflections (SSR) with Ray Tracing Fallback
                if (m_SSREnabled) {
                    bool ssrPipeOk = InitSSRPipelines();
                    bool ssrResOk = ssrPipeOk && CreateSSRResources(viewport->GetWidth(), viewport->GetHeight());
                    if (ssrResOk && m_SSRPipeline && m_SSRBlurPipeline && m_SSRBindingSet && m_SSRBlurBindingSet) {
                        SSRConstantBufferData ssrData{};
                        ssrData.ViewProj = proj * view;
                        ssrData.InvViewProj = glm::inverse(proj * view);
                        ssrData.View = view;
                        ssrData.InvProj = glm::inverse(proj);
                        ssrData.CameraPosAndMaxDist = glm::vec4(camPos, m_SSRMaxDistance);
                        ssrData.ScreenSizeAndParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                        ssrData.SSRParams = glm::vec4(float(m_SSRMaxSteps), float(m_SSRBinarySteps), m_SSRThickness, m_SSRMaxRoughness);
                        ssrData.SSRIntensityAndJitter = glm::vec4(m_SSRIntensity, 1.0f, m_ReversedZEnabled ? 1.0f : 0.0f, 0.0f);
                        cl->writeBuffer(m_SSRCB.Get(), &ssrData, sizeof(ssrData));

                        // SSR Raymarching
                        nvrhi::GraphicsState ssrState;
                        ssrState.setPipeline(m_SSRPipeline.Get());
                        ssrState.setFramebuffer(m_SSRFramebuffer.Get());
                        ssrState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        ssrState.addBindingSet(m_SSRBindingSet.Get());
                        cl->setGraphicsState(ssrState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Stats.drawCalls++;

                        // SSR Bilateral Blur
                        nvrhi::GraphicsState blurState;
                        blurState.setPipeline(m_SSRBlurPipeline.Get());
                        blurState.setFramebuffer(m_SSRBlurredFramebuffer.Get());
                        blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        blurState.addBindingSet(m_SSRBlurBindingSet.Get());
                        cl->setGraphicsState(blurState);
                        cl->draw(args);
                        m_Stats.drawCalls++;
                    }
                }

                // 3. Combine Direct Lighting + SSGI + SSR into targetFb
                if (m_SSRCombinePipeline && m_SSRCombineBindingSet) {
                    SSRSSGICombineConstantBufferData combData{};
                    combData.CombineParams = glm::vec4(m_SSREnabled ? 1.0f : 0.0f, m_SSGIEnabled ? 1.0f : 0.0f, m_SSRIntensity, m_SSGIIntensity);
                    combData.RTReflectionParams = glm::vec4(rtReflectionsActive ? 1.0f : 0.0f, 1.0f, 0.0f, 0.0f);
                    cl->writeBuffer(m_SSRCombineCB.Get(), &combData, sizeof(combData));

                    nvrhi::GraphicsState combState;
                    combState.setPipeline(m_SSRCombinePipeline.Get());
                    combState.setFramebuffer(targetFb);
                    combState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    combState.addBindingSet(m_SSRCombineBindingSet.Get());
                    cl->setGraphicsState(combState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;
                }
            }

            // Deferred Pass 5.6: Screen-Space Subsurface Scattering (SSSS)
            if (m_SSSEnabled && m_Stats.subsurfaceObjectCount > 0) {
                GPUProfileScope scopeSSS("Subsurface Scattering");
                nvrhi::ITexture* litInput = (useScreenSpaceEffects && m_DeferredLitTexture) ? m_DeferredLitTexture.Get() : targetFb->getDesc().colorAttachments[0].texture;
                DispatchSubsurfaceScattering(
                    cl,
                    litInput,
                    targetFb,
                    proj,
                    m_SSSRadius,
                    m_SSSDepthThreshold,
                    viewport->GetWidth(),
                    viewport->GetHeight()
                );
            }
        } else {
            // =========================================================================
            // Pass 2 (Forward): Forward PBR Pass with Soft Shadows
            // =========================================================================
            if (scene) {
                auto& reg = scene->GetRegistry();
                auto meshView = reg.view<MeshRendererComponent, TransformComponent>();
                for (auto e : meshView) {
                    if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                    auto& mrc = meshView.get<MeshRendererComponent>(e);
                    auto& tc = meshView.get<TransformComponent>(e);

                    bool meshNeedsUpdate = !mrc.MeshCached ||
                                           mrc.CachedMeshHandle != mrc.MeshData ||
                                           !mrc.MeshCachedLoaded;
                    if (meshNeedsUpdate && mrc.MeshData != 0) {
                        mrc.MeshCached = AssetManager::GetMesh(mrc.MeshData);
                        mrc.CachedMeshHandle = mrc.MeshData;
                        mrc.MeshCachedLoaded = AssetManager::IsAssetLoaded(mrc.MeshData);
                    }
                    Ref<Mesh> mesh = mrc.MeshCached;
                    if (!mesh) {
                        mesh = m_DefaultCubeMesh;
                    }

                    MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                    if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) {
                        continue;
                    }

                    // CPU Frustum Culling for Forward Path
                    if (m_FrustumCullingEnabled) {
                        const auto& bounds = mesh->GetBounds();
                        glm::mat4 modelMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                        glm::vec3 worldC = glm::vec3(modelMat * glm::vec4(bounds.Center, 1.0f));
                        float sX = glm::length(glm::vec3(modelMat[0]));
                        float sY = glm::length(glm::vec3(modelMat[1]));
                        float sZ = glm::length(glm::vec3(modelMat[2]));
                        float radius = (bounds.Radius > 0.001f ? bounds.Radius : 1.0f);
                        float worldR = radius * std::max(sX, std::max(sY, sZ)) * 1.15f;
                        bool outside = false;
                        for (int p = 0; p < 6; ++p) {
                            if (glm::dot(glm::vec3(planes[p]), worldC) + planes[p].w < -worldR) {
                                outside = true;
                                break;
                            }
                        }
                        if (outside) {
                            m_Stats.culledInstances++;
                            m_Stats.frustumCulled++;
                            continue;
                        }
                    }

                    ObjectConstantBufferData objData{};
                    objData.Model = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                    objData.InvModel = glm::inverse(objData.Model);
                    objData.BatchStartOffset = 0;
                    objData.UseGPUInstancing = 0;

                    uint64_t entityKey = (scene && scene->GetRegistry().valid(e) && scene->GetRegistry().all_of<IDComponent>(e))
                        ? (uint64_t)scene->GetRegistry().get<IDComponent>(e).ID
                        : (uint64_t)e;
                    auto prevIt = tempCtx.PrevModelMatrices.find(entityKey);
                    objData.PrevModel = (prevIt != tempCtx.PrevModelMatrices.end() && tempCtx.HasPrevViewProj) ? prevIt->second : objData.Model;
                    tempCtx.CurrentModelMatrices[entityKey] = objData.Model;

                    auto slices = CollectMeshDrawSlices(mesh, geom.indexCount);
                    for (const auto& slice : slices) {
                        Ref<MaterialAsset> mat = ResolveSubmeshMaterial(mrc, slice.materialIndex);

                        MaterialConstantBufferData matData{};
                        nvrhi::ITexture* albedoTex = m_DefaultWhiteTexture.Get();
                        nvrhi::ITexture* normalTex = m_DefaultFlatNormalTexture.Get();
                        nvrhi::ITexture* roughTex = m_DefaultWhiteTexture.Get();
                        nvrhi::ITexture* metalTex = m_DefaultWhiteTexture.Get();
                        nvrhi::ITexture* emissiveTex = m_DefaultBlackTexture.Get();

                        if (mat) {
                            glm::vec4 baseColor = mat->GetColor("BaseColor", glm::vec4(0.0f));
                            if (baseColor == glm::vec4(0.0f)) {
                                baseColor = mat->GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
                            }
                            float opacity = mat->GetScalar("Opacity", 1.0f);
                            baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
                            matData.BaseColor = baseColor;
                            matData.Roughness = mat->GetScalar("Roughness", 0.5f);
                            matData.Metallic = mat->GetScalar("Metallic", 0.0f);
                            matData.Specular = mat->GetScalar("Specular", 0.5f);
                            matData.EmissionColor = mat->GetVector3("EmissiveColor", glm::vec3(0.0f));
                            float emIntensity = mat->GetScalar("EmissiveIntensity", 1.0f);
                            matData.EmissionColor *= emIntensity;
                            PopulateMaterialDynamicParams(
                                *mat,
                                opacity,
                                matData.EffectParams,
                                matData.AnimationParams,
                                matData.DistortionParams,
                                matData.HitFlashParams
                            );

                            AssetHandle hAlbedo = mat->GetTexture("AlbedoMap");
                            if (!hAlbedo) hAlbedo = mat->GetTexture("BaseColorMap");
                            if (hAlbedo) {
                                auto t = GetOrCreateTexture(hAlbedo, cl, true);
                                if (t) {
                                    albedoTex = t.Get();
                                    matData.UseAlbedoMap = 1.0f;
                                }
                            }

                            AssetHandle hNormal = mat->GetTexture("NormalMap");
                            if (hNormal) {
                                auto t = GetOrCreateTexture(hNormal, cl, false);
                                if (t) {
                                    normalTex = t.Get();
                                    matData.UseNormalMap = 1.0f;
                                }
                            }

                            AssetHandle hRough = mat->GetTexture("RoughnessMap");
                            if (hRough) {
                                auto t = GetOrCreateTexture(hRough, cl, false);
                                if (t) {
                                    roughTex = t.Get();
                                    matData.UseRoughnessMap = 1.0f;
                                }
                            }

                            AssetHandle hMetal = mat->GetTexture("MetallicMap");
                            if (hMetal) {
                                auto t = GetOrCreateTexture(hMetal, cl, false);
                                if (t) {
                                    metalTex = t.Get();
                                    matData.UseMetallicMap = 1.0f;
                                }
                            }

                            AssetHandle hEmissive = mat->GetTexture("EmissiveMap");
                            if (hEmissive) {
                                auto t = GetOrCreateTexture(hEmissive, cl, true);
                                if (t) {
                                    emissiveTex = t.Get();
                                    matData.UseEmissionMap = 1.0f;
                                }
                            }

                            if (mat->Properties.ShadingModel == EShadingModel::Subsurface) {
                                matData.ShadingModel = 2.0f;
                                m_Stats.subsurfaceObjectCount++;
                            } else if (mat->Properties.ShadingModel == EShadingModel::TwoSidedFoliage) {
                                matData.ShadingModel = 4.0f;
                                m_Stats.subsurfaceObjectCount++;
                            } else if (mat->Properties.ShadingModel == EShadingModel::ClearCoat) {
                                matData.ShadingModel = 3.0f;
                            } else if (mat->Properties.ShadingModel == EShadingModel::Unlit) {
                                matData.ShadingModel = 1.0f;
                            } else {
                                matData.ShadingModel = mat->GetScalar("ShadingModel", 0.0f);
                                if (matData.ShadingModel == 2.0f || matData.ShadingModel == 4.0f) {
                                    m_Stats.subsurfaceObjectCount++;
                                }
                            }

                            matData.SubsurfaceColor = glm::vec4(
                                mat->GetVector3("SubsurfaceColor", glm::vec3(0.95f, 0.45f, 0.35f)),
                                mat->GetScalar("SubsurfaceRadius", 1.2f)
                            );
                            matData.SubsurfaceParams = glm::vec4(
                                mat->GetScalar("SubsurfaceThickness", 0.5f),
                                mat->GetScalar("CurvatureScale", 1.0f),
                                mat->GetScalar("TransmissionIntensity", 1.0f),
                                mat->GetScalar("Distortion", 0.85f)
                            );
                            matData.AlphaParams = glm::vec4(
                                (mat->Properties.BlendMode == EBlendMode::Masked) ? 1.0f : 0.0f,
                                mat->Properties.OpacityMaskClipValue,
                                mat->Properties.TwoSided ? 1.0f : 0.0f,
                                0.0f
                            );
                        } else {
                            matData.BaseColor = glm::vec4(0.75f, 0.78f, 0.82f, 1.0f);
                            matData.Roughness = 0.5f;
                            matData.Metallic = 0.0f;
                            matData.Specular = 0.5f;
                        }

                        if (scene) {
                            auto& reg = scene->GetRegistry();
                            if (reg.valid(e) && reg.all_of<SubsurfaceScatteringComponent>(e)) {
                                const auto& sssComp = reg.get<SubsurfaceScatteringComponent>(e);
                                if (sssComp.Enabled) {
                                    matData.ShadingModel = (sssComp.Profile == SSSProfileType::Foliage) ? 4.0f : 2.0f;
                                    matData.SubsurfaceColor = glm::vec4(sssComp.SubsurfaceColor, sssComp.ScatteringRadius);
                                    matData.SubsurfaceParams = glm::vec4(sssComp.Thickness, sssComp.CurvatureScale, sssComp.TransmissionIntensity, sssComp.Distortion);
                                    m_Stats.subsurfaceObjectCount++;
                                }
                            }
                        }

                        auto bindingSet = GetOrCreateBindingSet(albedoTex, normalTex, roughTex, metalTex, emissiveTex);
                        if (!bindingSet) {
                            continue;
                        }

                        if (m_ObjectCB) {
                            cl->writeBuffer(m_ObjectCB.Get(), &objData, sizeof(objData));
                        }
                        if (m_MaterialCB) {
                            if (mat && mat->ParameterLayout.TotalSize > 0) {
                                auto paramBuf = mat->BuildParameterBuffer();
                                if (!paramBuf.empty()) {
                                    cl->writeBuffer(m_MaterialCB.Get(), paramBuf.data(), std::min((uint32_t)paramBuf.size(), 4096u));
                                } else {
                                    cl->writeBuffer(m_MaterialCB.Get(), &matData, sizeof(matData));
                                }
                            } else {
                                cl->writeBuffer(m_MaterialCB.Get(), &matData, sizeof(matData));
                            }
                        }

                        nvrhi::GraphicsState state;
                        state.setPipeline(m_Pipeline.Get());
                        nvrhi::FramebufferInfo forwardFbInfo = targetFb->getFramebufferInfo();
                        if (!m_Pipeline || !(m_CurrentFramebufferInfo == forwardFbInfo)) {
                            m_CurrentFramebufferInfo = forwardFbInfo;
                            m_Pipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                                m_Device ? m_Device : NVRHIContext::GetDevice(),
                                m_PipelineDesc,
                                m_CurrentFramebufferInfo,
                                0x53544450ULL
                            );
                        }
                        state.setFramebuffer(targetFb);
                        state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        state.addBindingSet(bindingSet.Get());
                        state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                        state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));

                        cl->setGraphicsState(state);
                        nvrhi::DrawArguments args;
                        args.setVertexCount(slice.indexCount);
                        args.setStartIndexLocation(slice.startIndex);
                        args.setInstanceCount(1);
                        cl->drawIndexed(args);

                        m_Stats.drawCalls++;
                        m_Stats.triangles += slice.indexCount / 3;
                    }
                }
            }

            // Update Hi-Z Depth Pyramid from Forward Depth
            if (m_HiZOcclusionCullingEnabled && m_HDRSceneDepthTexture) {
                GenerateHiZPyramid(cl, m_HDRSceneDepthTexture.Get());
            }

            // Procedural Sky Pass for Forward Rendering (Physical Atmosphere on background pixels)
            if (m_ProceduralSkyEnabled && effectiveSkyEnabled && m_HDRSceneDepthTexture) {
                if (InitProceduralSkyPipelines()) {
                    ProceduralSkyConstantBufferData skyData{};
                    skyData.InvViewProj = glm::inverse(proj * view);
                    skyData.CameraPos = glm::vec4(camPos, sunIntensity);
                    skyData.SunDir = glm::vec4(sunDir, 0.9996f);
                    skyData.SunColor = glm::vec4(sunColor, m_TotalTime);
                    skyData.RayleighParams = glm::vec4(rayleighScattering, rayleighScaleHeight);
                    skyData.MieParams = glm::vec4(mieScattering, mieScaleHeight);
                    skyData.AtmosphereParams = glm::vec4(planetRadius, atmosphereRadius, mieDirectionalG, m_ReversedZEnabled ? 1.0f : 0.0f);
                    skyData.SkyAndHorizonTint = glm::vec4(skyTint, cloudsDensity);
                    skyData.HorizonTintAndClouds = glm::vec4(horizonTint, cloudsHeight);
                    cl->writeBuffer(m_ProceduralSkyCB.Get(), &skyData, sizeof(skyData));

                    auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
                    if (!m_ProceduralSkyPipeline || !(m_CurrentProceduralSkyFbInfo == targetFb->getFramebufferInfo())) {
                        m_CurrentProceduralSkyFbInfo = targetFb->getFramebufferInfo();
                        nvrhi::GraphicsPipelineDesc skyPipeDesc;
                        skyPipeDesc.setInputLayout(nullptr);
                        skyPipeDesc.setVertexShader(m_ProceduralSky_VS.Get());
                        skyPipeDesc.setPixelShader(m_ProceduralSky_PS.Get());
                        skyPipeDesc.addBindingLayout(m_ProceduralSkyBindingLayout.Get());
                        skyPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                        skyPipeDesc.renderState.rasterState.setCullNone();
                        skyPipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
                        skyPipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
                        m_ProceduralSkyPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                            dev, skyPipeDesc, m_CurrentProceduralSkyFbInfo, 0x50534B59ULL
                        );
                    }

                    nvrhi::ITexture* currentFwdSkyDepth = m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : nullptr;
                    if (!m_ForwardProceduralSkyBindingSet || m_CurrentForwardSkyDepthTex != currentFwdSkyDepth) {
                        m_CurrentForwardSkyDepthTex = currentFwdSkyDepth;
                        nvrhi::BindingSetDesc set;
                        set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ProceduralSkyCB.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, currentFwdSkyDepth ? currentFwdSkyDepth : m_DefaultWhiteTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                        m_ForwardProceduralSkyBindingSet = dev->createBindingSet(set, m_ProceduralSkyBindingLayout.Get());
                    }

                    if (m_ProceduralSkyPipeline && m_ForwardProceduralSkyBindingSet) {
                        nvrhi::GraphicsState skyState;
                        skyState.setPipeline(m_ProceduralSkyPipeline.Get());
                        skyState.setFramebuffer(targetFb);
                        skyState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        skyState.addBindingSet(m_ForwardProceduralSkyBindingSet.Get());
                        cl->setGraphicsState(skyState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Stats.drawCalls++;
                    }
                }
            }
        }

        // Volumetric 3D Clouds Pass (Forward)
        if (m_VolumetricCloudsEnabled && m_HasActiveClouds) {
            GPUProfileScope scopeClouds("Volumetric Clouds");
            nvrhi::ITexture* depthTex = m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : (m_GBufferDepth ? m_GBufferDepth.Get() : m_DefaultWhiteTexture.Get());
            RenderVolumetricClouds(
                cl, targetFb, depthTex,
                view, proj, camPos,
                viewport->GetWidth(), viewport->GetHeight(),
                sunDir, sunColor, sunIntensity
            );
        }

        // =========================================================================
        // Pass 2.5: Volumetric Fog & Light Shafts (God Rays) Pass
        // =========================================================================
        GPUProfileScope scopeFog("Atmosphere & Fog");
        if (m_VolumetricFogEnabled && m_ShadowDepthTexture) {
            bool fogPipeOk = InitVolumetricFogPipelines();
            bool fogResOk = fogPipeOk && CreateVolumetricFogResources(viewport->GetWidth(), viewport->GetHeight(), targetFb);
            if (fogResOk && m_VolumetricFogPipeline && m_VolumetricFogBlurPipeline && m_VolumetricFogCombinePipeline) {
                VolumetricFogConstantBufferData fogData{};
                fogData.InvViewProj = glm::inverse(proj * view);
                fogData.LightSpaceMatrix = cbData.LightSpaceMatrix;
                fogData.CameraPos = glm::vec4(camPos, m_VolumetricFogMaxDistance);
                fogData.SunDir = glm::vec4(sunDir, sunIntensity);
                fogData.SunColor = glm::vec4(sunColor, m_VolumetricFogAnisotropy);
                fogData.FogParams = glm::vec4(m_VolumetricFogDensity, m_VolumetricFogHeightFalloff, m_VolumetricFogGroundHeight, m_VolumetricFogScattering);
                fogData.ScreenAndStepParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), float(m_VolumetricFogSteps), 1.0f);
                for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
                    fogData.CascadeLightSpaceMatrices[c] = m_CascadeLightSpaceMatrices[c];
                }
                fogData.CascadeSplits = m_CascadeSplits;
                cl->writeBuffer(m_VolumetricFogCB.Get(), &fogData, sizeof(fogData));

                // 1. Raymarching pass
                nvrhi::GraphicsState fogState;
                fogState.setPipeline(m_VolumetricFogPipeline.Get());
                fogState.setFramebuffer(m_VolumetricFogFramebuffer.Get());
                fogState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                fogState.addBindingSet(m_VolumetricFogBindingSet.Get());
                cl->setGraphicsState(fogState);

                nvrhi::DrawArguments args;
                args.setVertexCount(3);
                args.setInstanceCount(1);
                cl->draw(args);
                m_Stats.drawCalls++;

                // 2. Bilateral Blur pass
                nvrhi::GraphicsState blurState;
                blurState.setPipeline(m_VolumetricFogBlurPipeline.Get());
                blurState.setFramebuffer(m_VolumetricFogBlurredFramebuffer.Get());
                blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                blurState.addBindingSet(m_VolumetricFogBlurBindingSet.Get());
                cl->setGraphicsState(blurState);
                cl->draw(args);
                m_Stats.drawCalls++;

                // 3. Additive Combine pass onto targetFb
                nvrhi::GraphicsState combState;
                combState.setPipeline(m_VolumetricFogCombinePipeline.Get());
                combState.setFramebuffer(targetFb);
                combState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                combState.addBindingSet(m_VolumetricFogCombineBindingSet.Get());
                cl->setGraphicsState(combState);
                cl->draw(args);
                m_Stats.drawCalls++;
            }
        }

        // =========================================================================
        // Pass 2.6: GPU Particle Simulation & Rendering (Sparks, Smoke, Fire, Rain)
        // =========================================================================
        GPUProfileScope scopeParticles("GPU Particles & VFX");
        if (m_GPUParticlesEnabled) {
            nvrhi::ITexture* particleDepthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultWhiteTexture.Get());
            bool hasEmitters = false;

            if (scene) {
                auto pView = scene->GetRegistry().view<ParticleEmitterComponent, TransformComponent>();
                for (auto e : pView) {
                    if (scene->GetRegistry().all_of<TagComponent>(e) && !scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                    const auto& [emitter, tc] = pView.get<ParticleEmitterComponent, TransformComponent>(e);
                    if (!emitter.Active) continue;

                    hasEmitters = true;
                    glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                    glm::vec3 emitPos = glm::vec3(worldMat[3]);
                    DispatchParticleSimulation(
                        cl, particleDepthTex, view, proj, camPos,
                        viewport->GetWidth(), viewport->GetHeight(),
                        deltaTime, emitter, emitPos
                    );
                }
            }

            if (hasEmitters) {
                RenderParticles(
                    cl, targetFb, particleDepthTex, view, proj, camPos,
                    viewport->GetWidth(), viewport->GetHeight()
                );
            } else {
                m_Stats.activeParticles = 0;
            }
        }

        // =========================================================================
        // Pass 3: Post-Processing Pipeline (HDR Bloom Pyramid + Tone Mapping + FXAA)
        // =========================================================================
        GPUProfileScope scopePost("PostProcessing");
        if (m_PostProcessingEnabled && m_HDRSceneColorTexture) {
            auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();

            // Check scene for PostProcessVolumeComponent overrides
            if (scene) {
                auto ppView = scene->GetRegistry().view<PostProcessVolumeComponent>();
                for (auto e : ppView) {
                    const auto& pp = ppView.get<PostProcessVolumeComponent>(e);
                    if (pp.Enabled) {
                        m_BloomEnabled = pp.BloomEnabled;
                        m_BloomIntensity = pp.BloomIntensity;
                        m_BloomThreshold = pp.BloomThreshold;
                        if (pp.OverrideSSR) {
                            m_SSREnabled = pp.SSREnabled;
                            m_SSRMaxRoughness = pp.SSRMaxRoughness;
                            m_SSRIntensity = pp.SSRIntensity;
                            m_SSRMaxSteps = uint32_t(std::max(1, pp.SSRSteps));
                        }
                        if (pp.OverrideDoF) {
                            m_DepthOfFieldEnabled = pp.DoFEnabled;
                            m_DoFFocusDistance = pp.DoFFocusDistance;
                            m_DoFFocusRange = pp.DoFFocusRange;
                            m_DoFBokehRadius = pp.DoFBokehRadius;
                            m_DoFAperture = pp.DoFAperture;
                            m_DoFFocalLength = pp.DoFFocalLength;
                        }
                        if (pp.OverrideMotionBlur) {
                            m_MotionBlurEnabled = pp.MotionBlurEnabled;
                            m_MotionBlurIntensity = pp.MotionBlurIntensity;
                            m_MotionBlurSampleCount = pp.MotionBlurSampleCount;
                            m_MotionBlurMaxVelocity = pp.MotionBlurMaxVelocity;
                        }
                        break;
                    }
                }
            }

            // 0. Temporal Anti-Aliasing (TAA) Resolve Pass
            nvrhi::ITexture* resolvedHDRColor = m_HDRSceneColorTexture.Get();
            if (m_TAAEnabled) {
                bool taaPipeOk = InitTAAPipelines();
                bool taaResOk = taaPipeOk && CreateTAAResources(viewport->GetWidth(), viewport->GetHeight());
                if (taaResOk && m_TAAPipeline && tempCtx.TAAHistoryTextures[0]) {
                    uint32_t currIdx = tempCtx.TAACurrentHistoryIndex;
                    uint32_t prevIdx = 1 - currIdx;

                    TAAConstantBufferData taaData{};
                    taaData.CurrentInvViewProj = glm::inverse(proj * view);
                    taaData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : (proj * view);
                    taaData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    taaData.CameraJitter = glm::vec4(currentJitter.x, currentJitter.y, tempCtx.PrevCameraJitter.x, tempCtx.PrevCameraJitter.y);
                    taaData.FeedbackFactor = m_TAAFeedbackFactor;
                    taaData.VarianceGamma = m_TAAVarianceGamma;
                    taaData.SharpenStrength = m_TAASharpenStrength;
                    taaData.ResetHistory = (tempCtx.TAAResetHistory || !tempCtx.HasPrevViewProj) ? 1.0f : 0.0f;
                    cl->writeBuffer(m_TAACB.Get(), &taaData, sizeof(taaData));

                    nvrhi::GraphicsState taaState;
                    taaState.setPipeline(m_TAAPipeline.Get());
                    taaState.setFramebuffer(tempCtx.TAAHistoryFramebuffers[currIdx].Get());
                    taaState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    taaState.addBindingSet(tempCtx.TAABindingSets[currIdx].Get());
                    cl->setGraphicsState(taaState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;

                    resolvedHDRColor = tempCtx.TAAHistoryTextures[currIdx].Get();
                    tempCtx.TAACurrentHistoryIndex = prevIdx;
                    tempCtx.TAAResetHistory = false;
                    tempCtx.TAAFrameIndex = (tempCtx.TAAFrameIndex + 1) % 16;
                }
            }

            // 0.5 Depth of Field (DoF) Bokeh Pass
            if (m_DepthOfFieldEnabled) {
                bool dofPipeOk = InitDepthOfFieldPipelines();
                bool dofResOk = dofPipeOk && CreateDepthOfFieldResources(viewport->GetWidth(), viewport->GetHeight(), resolvedHDRColor);
                if (dofResOk && m_DoFPipeline && m_DoFTexture && m_DoFCB) {
                    DepthOfFieldConstantBufferData dofData{};
                    dofData.InvViewProj = glm::inverse(proj * view);
                    dofData.CameraPos = glm::vec4(camPos, m_ReversedZEnabled ? 1.0f : 0.0f);
                    dofData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    dofData.DoFParams = glm::vec4(m_DoFFocusDistance, m_DoFFocusRange, m_DoFBokehRadius, 1.0f);
                    dofData.CameraParams = glm::vec4(cameraNear, 1000.0f, m_DoFAperture, m_DoFFocalLength);
                    cl->writeBuffer(m_DoFCB.Get(), &dofData, sizeof(dofData));

                    nvrhi::GraphicsState dofState;
                    dofState.setPipeline(m_DoFPipeline.Get());
                    dofState.setFramebuffer(m_DoFFramebuffer.Get());
                    dofState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    dofState.addBindingSet(m_DoFBindingSet.Get());
                    cl->setGraphicsState(dofState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;

                    resolvedHDRColor = m_DoFTexture.Get();
                }
            }

            // 0.6 Velocity-Based Motion Blur Pass
            if (m_MotionBlurEnabled) {
                bool mbPipeOk = InitMotionBlurPipelines();
                bool mbResOk = mbPipeOk && CreateMotionBlurResources(viewport->GetWidth(), viewport->GetHeight(), resolvedHDRColor);
                if (mbResOk && m_MotionBlurPipeline && m_MotionBlurTexture && m_MotionBlurCB) {
                    MotionBlurConstantBufferData mbData{};
                    mbData.CurrentInvViewProj = glm::inverse(proj * view);
                    mbData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : (proj * view);
                    mbData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    mbData.MotionBlurParams = glm::vec4(m_MotionBlurIntensity, m_MotionBlurMaxVelocity / float(viewport->GetWidth()), 0.0001f, float(m_MotionBlurSampleCount));
                    mbData.CameraJitter = glm::vec4(currentJitter.x, currentJitter.y, tempCtx.PrevCameraJitter.x, tempCtx.PrevCameraJitter.y);
                    mbData.CameraParams = glm::vec4(cameraNear, 1000.0f, 0.0f, 0.0f);
                    cl->writeBuffer(m_MotionBlurCB.Get(), &mbData, sizeof(mbData));

                    nvrhi::GraphicsState mbState;
                    mbState.setPipeline(m_MotionBlurPipeline.Get());
                    mbState.setFramebuffer(m_MotionBlurFramebuffer.Get());
                    mbState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    mbState.addBindingSet(m_MotionBlurBindingSet.Get());
                    cl->setGraphicsState(mbState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;

                    resolvedHDRColor = m_MotionBlurTexture.Get();
                }
            }

            // 1. Bloom Downsample Passes (5 Mips)
            if (m_BloomEnabled && m_BloomDownTextures[0]) {
                if (m_UseComputeBloom && m_BloomDownsampleComputePipeline) {
                    for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
                        uint32_t srcW = (i == 0) ? m_HDRSceneWidth : std::max(1u, (m_HDRSceneWidth / 2) >> (i - 1));
                        uint32_t srcH = (i == 0) ? m_HDRSceneHeight : std::max(1u, (m_HDRSceneHeight / 2) >> (i - 1));
                        uint32_t dstW = std::max(1u, (m_HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_HDRSceneHeight / 2) >> i);

                        BloomDownsampleConstantBufferData downData{};
                        downData.TexelSizeAndThreshold = glm::vec4(1.0f / float(srcW), 1.0f / float(srcH), m_BloomThreshold, float(i));
                        cl->writeBuffer(m_BloomDownsampleCB.Get(), &downData, sizeof(downData));

                        nvrhi::ComputeState cState;
                        cState.setPipeline(m_BloomDownsampleComputePipeline.Get());
                        nvrhi::BindingSetHandle curComputeDownSet = m_BloomDownComputeBindingSets[i];
                        if (i == 0 && (m_TAAEnabled || m_DepthOfFieldEnabled || m_MotionBlurEnabled) && m_BloomDownsampleComputeBindingLayout) {
                            auto& cachedSet = m_BloomDownComputeBindingSet0Cache[resolvedHDRColor];
                            if (!cachedSet) {
                                nvrhi::BindingSetDesc csDown0;
                                csDown0.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_BloomDownsampleCB.Get()));
                                csDown0.addItem(nvrhi::BindingSetItem::Texture_SRV(0, resolvedHDRColor));
                                csDown0.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_BloomDownTextures[0].Get()));
                                csDown0.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                                cachedSet = dev->createBindingSet(csDown0, m_BloomDownsampleComputeBindingLayout.Get());
                            }
                            curComputeDownSet = cachedSet;
                        }
                        cState.addBindingSet(curComputeDownSet.Get());
                        cl->setComputeState(cState);
                        cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
                    }
                } else if (m_BloomDownsamplePipeline) {
                    for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
                        uint32_t srcW = (i == 0) ? m_HDRSceneWidth : std::max(1u, (m_HDRSceneWidth / 2) >> (i - 1));
                        uint32_t srcH = (i == 0) ? m_HDRSceneHeight : std::max(1u, (m_HDRSceneHeight / 2) >> (i - 1));
                        uint32_t dstW = std::max(1u, (m_HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_HDRSceneHeight / 2) >> i);

                        BloomDownsampleConstantBufferData downData{};
                        downData.TexelSizeAndThreshold = glm::vec4(1.0f / float(srcW), 1.0f / float(srcH), m_BloomThreshold, float(i));
                        cl->writeBuffer(m_BloomDownsampleCB.Get(), &downData, sizeof(downData));

                        nvrhi::GraphicsState downState;
                        downState.setPipeline(m_BloomDownsamplePipeline.Get());
                        downState.setFramebuffer(m_BloomDownFramebuffers[i].Get());
                        downState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(dstW), float(dstH))
                        ));
                        nvrhi::BindingSetHandle curDownSet = m_BloomDownBindingSets[i];
                        if (i == 0 && (m_TAAEnabled || m_DepthOfFieldEnabled || m_MotionBlurEnabled) && m_BloomDownsampleBindingLayout) {
                            auto& cachedSet = m_BloomDownBindingSet0Cache[resolvedHDRColor];
                            if (!cachedSet) {
                                nvrhi::BindingSetDesc downSet0;
                                downSet0.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_BloomDownsampleCB.Get()));
                                downSet0.addItem(nvrhi::BindingSetItem::Texture_SRV(0, resolvedHDRColor));
                                downSet0.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                                cachedSet = dev->createBindingSet(downSet0, m_BloomDownsampleBindingLayout.Get());
                            }
                            curDownSet = cachedSet;
                        }
                        downState.addBindingSet(curDownSet.Get());
                        cl->setGraphicsState(downState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Stats.drawCalls++;
                    }
                }

                // 2. Bloom Upsample Passes (Mips 3 down to 0)
                if (m_UseComputeBloom && m_BloomUpsampleComputePipeline) {
                    for (int i = 3; i >= 0; --i) {
                        uint32_t lowerW = std::max(1u, (m_HDRSceneWidth / 2) >> (i + 1));
                        uint32_t lowerH = std::max(1u, (m_HDRSceneHeight / 2) >> (i + 1));
                        uint32_t dstW = std::max(1u, (m_HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_HDRSceneHeight / 2) >> i);

                        BloomUpsampleConstantBufferData upData{};
                        upData.TexelSizeAndRadius = glm::vec4(1.0f / float(lowerW), 1.0f / float(lowerH), m_BloomFilterRadius, 0.0f);
                        cl->writeBuffer(m_BloomUpsampleCB.Get(), &upData, sizeof(upData));

                        nvrhi::ComputeState cState;
                        cState.setPipeline(m_BloomUpsampleComputePipeline.Get());
                        cState.addBindingSet(m_BloomUpComputeBindingSets[i].Get());
                        cl->setComputeState(cState);
                        cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
                    }
                } else if (m_BloomUpsamplePipeline) {
                    for (int i = 3; i >= 0; --i) {
                        uint32_t lowerW = std::max(1u, (m_HDRSceneWidth / 2) >> (i + 1));
                        uint32_t lowerH = std::max(1u, (m_HDRSceneHeight / 2) >> (i + 1));
                        uint32_t dstW = std::max(1u, (m_HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_HDRSceneHeight / 2) >> i);

                        BloomUpsampleConstantBufferData upData{};
                        upData.TexelSizeAndRadius = glm::vec4(1.0f / float(lowerW), 1.0f / float(lowerH), m_BloomFilterRadius, 0.0f);
                        cl->writeBuffer(m_BloomUpsampleCB.Get(), &upData, sizeof(upData));

                        nvrhi::GraphicsState upState;
                        upState.setPipeline(m_BloomUpsamplePipeline.Get());
                        upState.setFramebuffer(m_BloomUpFramebuffers[i].Get());
                        upState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(dstW), float(dstH))
                        ));
                        upState.addBindingSet(m_BloomUpBindingSets[i].Get());
                        cl->setGraphicsState(upState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Stats.drawCalls++;
                    }
                }
            }

            // 3. Composite Pass (Tone Mapping, FXAA, Gamma, Vignette, Dithering)
            if (m_CompositeBindingLayout) {
                nvrhi::ITexture* bloomTex = (m_BloomEnabled && m_BloomUpTextures[0]) ? m_BloomUpTextures[0].Get() : m_DefaultBlackTexture.Get();
                nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultWhiteTexture.Get());

                if (m_CachedCompositeBloomTex != bloomTex || m_CachedCompositeDepthTex != depthTex) {
                    m_CachedCompositeBloomTex = bloomTex;
                    m_CachedCompositeDepthTex = depthTex;
                    m_CompositeBindingSetCache.clear();
                }

                auto& cachedCompSet = m_CompositeBindingSetCache[resolvedHDRColor];
                if (!cachedCompSet) {
                    nvrhi::BindingSetDesc compSet;
                    compSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_CompositeCB.Get()));
                    compSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, resolvedHDRColor));
                    compSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, bloomTex));
                    compSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, depthTex));
                    compSet.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                    cachedCompSet = dev->createBindingSet(compSet, m_CompositeBindingLayout.Get());
                }
                m_CompositeBindingSet = cachedCompSet;

                if (!m_CompositePipeline && viewport->GetFramebuffer()) {
                    nvrhi::GraphicsPipelineDesc pipeDesc;
                    pipeDesc.setInputLayout(nullptr);
                    pipeDesc.setVertexShader(m_PostProcessVS.Get());
                    pipeDesc.setPixelShader(m_CompositePS.Get());
                    pipeDesc.addBindingLayout(m_CompositeBindingLayout.Get());
                    pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                    nvrhi::RenderState rs;
                    rs.rasterState.setCullNone();
                    rs.depthStencilState.setDepthTestEnable(false);
                    rs.depthStencilState.setDepthWriteEnable(false);
                    pipeDesc.setRenderState(rs);

                    m_CompositePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                        dev,
                        pipeDesc,
                        viewport->GetFramebuffer()->getFramebufferInfo(),
                        0x434F4D50ULL // "COMP"
                    );
                }

                if (m_CompositePipeline && m_CompositeBindingSet && viewport->GetFramebuffer()) {
                    CompositeConstantBufferData compData{};
                    compData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    compData.PostProcessParams0 = glm::vec4(
                        m_BloomEnabled ? m_BloomIntensity : 0.0f,
                        m_Exposure,
                        m_Gamma,
                        float(static_cast<uint32_t>(m_ToneMapper))
                    );
                    compData.PostProcessParams1 = glm::vec4(
                        m_VignetteIntensity,
                        m_VignetteSmoothness,
                        m_FXAAEnabled ? 1.0f : 0.0f,
                        1.0f // ditherEnabled
                    );
                    cl->writeBuffer(m_CompositeCB.Get(), &compData, sizeof(compData));

                    nvrhi::GraphicsState compState;
                    compState.setPipeline(m_CompositePipeline.Get());
                    compState.setFramebuffer(viewport->GetFramebuffer());
                    compState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    compState.addBindingSet(m_CompositeBindingSet.Get());
                    cl->setGraphicsState(compState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Stats.drawCalls++;
                }
            }
        }

        // =========================================================================
        // Pass 4: Editor Overlays (Floor Grid, Selection Outline Highlight, Camera Visualizer & 3D Transform Gizmo)
        // =========================================================================
        if (m_EnableEditorOverlays && viewport && viewport->GetFramebuffer()) {
            RenderEditorGridPass(cl, view, proj, viewport);
            RenderSelectionOutlinePass(cl, scene, view, proj, viewport);
            RenderCameraVisualizerPass(cl, scene, view, proj, viewport);
            RenderGizmoPass(cl, view, proj, viewport);
        }

        tempCtx.PrevModelMatrices = std::move(tempCtx.CurrentModelMatrices);
        tempCtx.CurrentModelMatrices.clear();
        tempCtx.PrevViewProj = proj * view;
        tempCtx.PrevCameraJitter = currentJitter;
        tempCtx.HasPrevViewProj = true;

        if (m_GpuFrameTimerQueries[m_CurrentTimerIdx]) {
            cl->endTimerQuery(m_GpuFrameTimerQueries[m_CurrentTimerIdx].Get());
            m_CurrentTimerIdx = 1 - m_CurrentTimerIdx;
        }

        auto renderEndTime = std::chrono::high_resolution_clock::now();
        m_Stats.frameTimeMs = std::chrono::duration<float, std::milli>(renderEndTime - renderStartTime).count();
        GPUProfiler::Get().EndFrame();

        viewport->End();
    }


} // namespace Engivix
