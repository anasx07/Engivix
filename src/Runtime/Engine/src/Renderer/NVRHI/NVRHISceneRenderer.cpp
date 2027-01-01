#include "Engivix/Renderer/NVRHI/NVRHIBindlessHeap.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Renderer/NVRHI/GPUOcclusionCulling.h"
#include "Engivix/Renderer/NVRHI/DDGIVolume.h"
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include "Engivix/Renderer/NVRHI/TemporalSuperResolution.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Crowd/VATAnimationData.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Memory.h"
#include "Engivix/Core/ScalabilityManager.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include <chrono>
#include <stb_image.h>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <filesystem>
#include <nlohmann/json.hpp>

#include "NVRHIShaderSources.h"
#include "EmbeddedShaders.h"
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

    NVRHISceneRenderer::NVRHISceneRenderer()
        : m_Impl(std::make_unique<Impl>()) {}

    NVRHISceneRenderer::~NVRHISceneRenderer() {
        if (m_Impl->ActiveViewport) {
            m_Impl->ActiveViewport->RemoveDestroyCallback(this);
            m_Impl->ActiveViewport = nullptr;
        }
        Shutdown();
    }

    void NVRHISceneRenderer::SetActiveViewport(NVRHIViewport* viewport) {
        if (m_Impl->ActiveViewport == viewport) return;
        if (m_Impl->ActiveViewport) {
            m_Impl->ActiveViewport->RemoveDestroyCallback(this);
        }
        m_Impl->ActiveViewport = viewport;
        if (m_Impl->ActiveViewport) {
            m_Impl->ActiveViewport->AddDestroyCallback(this, [this]() {
                m_Impl->ActiveViewport = nullptr;
            });
        }
    }

    ViewportTemporalContext& NVRHISceneRenderer::GetActiveTemporalContext() {
        return m_Impl->ActiveViewport ? m_Impl->ActiveViewport->GetTemporalContext() : m_Impl->DefaultTemporalContext;
    }

    const ViewportTemporalContext& NVRHISceneRenderer::GetActiveTemporalContext() const {
        return m_Impl->ActiveViewport ? m_Impl->ActiveViewport->GetTemporalContext() : m_Impl->DefaultTemporalContext;
    }

    bool NVRHISceneRenderer::Init() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) {
            return false;
        }

        if (!InitVirtualShadowMap()) {
            ENG_CORE_WARN("[NVRHISceneRenderer] VSM initialization failed; cascaded shadows remain active.");
            m_Impl->ShadowSubsystem.VSMEnabled = false;
        }

        if (!m_Impl->SceneCB) {
            m_Impl->SceneCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SceneConstantBufferData),
                "NVRHIScene_SceneCB",
                true,
                128
            );
        }

        if (!m_Impl->ObjectCB) {
            m_Impl->ObjectCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ObjectConstantBufferData),
                "NVRHIScene_ObjectCB",
                true,
                512
            );
        }

        if (!m_Impl->MaterialCB) {
            uint32_t matCBSize = std::max((uint32_t)sizeof(MaterialConstantBufferData), 4096u);
            m_Impl->MaterialCB = NVRHIContext::Get().CreateConstantBuffer(
                matCBSize,
                "NVRHIScene_MaterialCB",
                true,
                512
            );
        }

        if (!m_Impl->LightArrayCB) {
            m_Impl->LightArrayCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(LightArrayConstantBufferData),
                "NVRHIScene_LightArrayCB",
                true
            );
        }

        if (!m_Impl->ClusterCB) {
            m_Impl->ClusterCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ClusterConstantBufferData),
                "NVRHIScene_ClusterCB",
                true
            );
        }

        if (!m_Impl->BloomDownsampleCB) {
            m_Impl->BloomDownsampleCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(BloomDownsampleConstantBufferData),
                "NVRHIScene_BloomDownsampleCB",
                true
            );
        }

        if (!m_Impl->BloomUpsampleCB) {
            m_Impl->BloomUpsampleCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(BloomUpsampleConstantBufferData),
                "NVRHIScene_BloomUpsampleCB",
                true
            );
        }

        if (!m_Impl->CompositeCB) {
            m_Impl->CompositeCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(CompositeConstantBufferData),
                "NVRHIScene_CompositeCB",
                true
            );
        }

        if (!m_Impl->TAACB) {
            m_Impl->TAACB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(TAAConstantBufferData),
                "NVRHIScene_TAACB",
                true
            );
        }

        if (!m_Impl->DoFCB) {
            m_Impl->DoFCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(DepthOfFieldConstantBufferData),
                "NVRHIScene_DoFCB",
                true
            );
        }

        if (!m_Impl->MotionBlurCB) {
            m_Impl->MotionBlurCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(MotionBlurConstantBufferData),
                "NVRHIScene_MotionBlurCB",
                true
            );
        }

        if (!m_Impl->SSRCB) {
            m_Impl->SSRCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SSRConstantBufferData),
                "NVRHIScene_SSRCB",
                true
            );
        }

        if (!m_Impl->SSGICB) {
            m_Impl->SSGICB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SSGIConstantBufferData),
                "NVRHIScene_SSGICB",
                true
            );
        }

        if (!m_Impl->SSRCombineCB) {
            m_Impl->SSRCombineCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SSRSSGICombineConstantBufferData),
                "NVRHIScene_SSRCombineCB",
                true
            );
        }

        if (!m_Impl->ProceduralSkyCB) {
            m_Impl->ProceduralSkyCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ProceduralSkyConstantBufferData),
                "NVRHIScene_ProceduralSkyCB",
                true
            );
        }

        if (!m_Impl->VolumetricFogCB) {
            m_Impl->VolumetricFogCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(VolumetricFogConstantBufferData),
                "NVRHIScene_VolumetricFogCB",
                true
            );
        }

        if (!m_Impl->CullingCB) {
            m_Impl->CullingCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(CullingConstantBufferData),
                "NVRHIScene_CullingCB",
                true
            );
        }

        if (!m_Impl->HiZCB) {
            m_Impl->HiZCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(HiZConstantBufferData),
                "NVRHIScene_HiZCB",
                true,
                128
            );
        }

        if (!m_Impl->VolumetricCloudsCB) {
            m_Impl->VolumetricCloudsCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(VolumetricCloudsConstantBufferData),
                "NVRHIScene_VolumetricCloudsCB",
                true
            );
        }

        if (!m_Impl->DefaultCubeMesh) {
            m_Impl->DefaultCubeMesh = Mesh::CreateCube();
        }

        m_Impl->Device = dev;
        m_Impl->Initialized = true;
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

        m_Impl->PostProcessVS = nullptr;
        m_Impl->BloomDownsamplePS = nullptr;
        m_Impl->BloomUpsamplePS = nullptr;
        m_Impl->CompositePS = nullptr;
        m_Impl->BloomDownsampleCS = nullptr;
        m_Impl->BloomUpsampleCS = nullptr;

        m_Impl->BloomDownsampleBindingLayout = nullptr;
        m_Impl->BloomUpsampleBindingLayout = nullptr;
        m_Impl->CompositeBindingLayout = nullptr;
        m_Impl->BloomDownsamplePipeline = nullptr;
        m_Impl->BloomUpsamplePipeline = nullptr;
        m_Impl->CompositePipeline = nullptr;

        m_Impl->BloomDownsampleComputeBindingLayout = nullptr;
        m_Impl->BloomUpsampleComputeBindingLayout = nullptr;
        m_Impl->BloomDownsampleComputePipeline = nullptr;
        m_Impl->BloomUpsampleComputePipeline = nullptr;

        m_Impl->BloomDownsampleCB = nullptr;
        m_Impl->BloomUpsampleCB = nullptr;
        m_Impl->CompositeCB = nullptr;
        DestroyGBufferResources();

        m_Impl->DecalCB = nullptr;
        m_Impl->DecalVS = nullptr;
        m_Impl->DecalPS = nullptr;
        m_Impl->DecalBindingLayout = nullptr;
        m_Impl->DecalBindingSetCache.clear();
        for (auto& p : m_Impl->DecalPipelines) p = nullptr;
        for (uint32_t i = 0; i < Impl::kGpuTimerRing; ++i) {
            m_Impl->GpuFrameTimerQueries[i] = nullptr;
            m_Impl->GpuFrameTimerInFlight[i] = false;
        }

        m_Impl->GBufferPipeline = nullptr;
        m_Impl->BindlessGBufferPipeline = nullptr;
        m_Impl->BindlessGBufferPS = nullptr;
        m_Impl->BindlessGBufferBindingSet = nullptr;
        m_Impl->BindlessTextureSlots.clear();
        m_Impl->GBufferBindlessEnabled = false;
        m_Impl->FallbackGBufferPipeline = nullptr;
        m_Impl->GBufferFallbackPS = nullptr;
        m_Impl->GBufferBindingSetCache.clear();
        m_Impl->GBufferBindingLayout = nullptr;
        m_Impl->GBufferVS = nullptr;
        m_Impl->GBufferPS = nullptr;
        m_Impl->EmissiveForwardPS = nullptr;
        m_Impl->TranslucentForwardPS = nullptr;
        m_Impl->TranslucentForwardPipeline = nullptr;
        m_Impl->AdditiveForwardPipeline = nullptr;
        m_Impl->EmissiveForwardPipeline = nullptr;
        m_Impl->EmissiveForwardFramebuffer = nullptr;

        m_Impl->SSAOPipeline = nullptr;
        m_Impl->SSAOBindingSet = nullptr;
        m_Impl->SSAOBindingLayout = nullptr;
        m_Impl->SSAO_PS = nullptr;

        m_Impl->SSAOBlurPipeline = nullptr;
        m_Impl->SSAOBlurBindingSet = nullptr;
        m_Impl->SSAOBlurBindingLayout = nullptr;
        m_Impl->SSAOBlur_PS = nullptr;

        m_Impl->DeferredLightingPipeline = nullptr;
        m_Impl->DeferredLightingBindingSet = nullptr;
        m_Impl->DeferredLightingBindingLayout = nullptr;
        m_Impl->DeferredLighting_PS = nullptr;
        m_Impl->FullscreenVS = nullptr;

        m_Impl->ClusterCullingPipeline = nullptr;
        m_Impl->ClusterCullingBindingSet = nullptr;
        m_Impl->ClusterCullingBindingLayout = nullptr;
        m_Impl->ClusterCullingCS = nullptr;
        m_Impl->ClusterCB = nullptr;
        m_Impl->ClusteredPointLightsBuffer = nullptr;
        m_Impl->ClusteredSpotLightsBuffer = nullptr;
        m_Impl->ClusterGridBuffer = nullptr;
        m_Impl->ClusterIndexListBuffer = nullptr;
        m_Impl->ClusterIndexAtomicBuffer = nullptr;

        m_Impl->Pipeline = nullptr;
        m_Impl->ShadowSubsystem.ShadowPipeline = nullptr;
        m_Impl->ShadowSubsystem.ShadowMaskedPipeline = nullptr;
        m_Impl->ShadowSubsystem.ShadowBindingSet = nullptr;
        m_Impl->ShadowSubsystem.ShadowBindingLayout = nullptr;
        m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout = nullptr;
        m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.clear();
        m_Impl->ShadowSubsystem.ShadowVertexShader = nullptr;
        m_Impl->ShadowSubsystem.ShadowMaskedVertexShader = nullptr;
        m_Impl->ShadowSubsystem.ShadowMaskedPixelShader = nullptr;
        m_Impl->ShadowSubsystem.ShadowTransformsBuffer = nullptr;
        for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
            m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[c] = nullptr;
        }
        m_Impl->ShadowSubsystem.ShadowFramebuffer = nullptr;
        m_Impl->ShadowSubsystem.ShadowDepthTexture = nullptr;
        m_Impl->ShadowSubsystem.DefaultShadowTextureArray = nullptr;
        m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer = nullptr;
        m_Impl->ShadowSubsystem.PointShadowAtlasTexture = nullptr;
        m_Impl->ShadowSubsystem.PointShadowAtlasStaticFramebuffer = nullptr;
        m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture = nullptr;
        m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer = nullptr;
        m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer = nullptr;
        m_Impl->ShadowSubsystem.AtlasDepthClearPipeline = nullptr;
        m_Impl->ShadowSubsystem.AtlasDepthClearVS = nullptr;
        m_Impl->ShadowSubsystem.LastCasterSnapshots.clear();
        m_Impl->ShadowSubsystem.DynamicCasterKeys.clear();
        m_Impl->ShadowSubsystem.PointShadowAtlasRects.clear();
        m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.clear();
        m_Impl->ShadowSubsystem.FallbackVSMConstantBuffer = nullptr;
        m_Impl->ShadowSubsystem.FallbackVSMPageTableBuffer = nullptr;
        m_Impl->ClothSolvers.clear();
        m_Impl->CurrentDeferredLightingSpotShadowTex = nullptr;
        m_Impl->CurrentDeferredLightingPointShadowTex = nullptr;
        m_Impl->CurrentDeferredLightingVSMReady = false;
        InvalidateShadowCache();
        m_Impl->ShadowSubsystem.ShadowComparisonSampler = nullptr;
        m_Impl->BindingSetCache.clear();
        m_Impl->BindingLayout = nullptr;
        m_Impl->InputLayout = nullptr;
        m_Impl->SkinnedInputLayout = nullptr;
        m_Impl->BoneMatricesBuffer = nullptr;
        m_Impl->AllocatedBoneMatrixCapacity = 0;
        m_Impl->EntityBoneSliceMap.clear();
        m_Impl->FrameBoneMatrices.clear();
        m_Impl->VertexShader = nullptr;
        m_Impl->PixelShader = nullptr;
        m_Impl->SceneCB = nullptr;
        m_Impl->ObjectCB = nullptr;
        m_Impl->MaterialCB = nullptr;
        m_Impl->LightArrayCB = nullptr;
        m_Impl->DefaultWhiteTexture = nullptr;
        m_Impl->DefaultFlatNormalTexture = nullptr;
        m_Impl->DefaultBlackTexture = nullptr;
        m_Impl->BRDFLutTexture = nullptr;
        m_Impl->IrradianceTexture = nullptr;
        m_Impl->PrefilterEnvTexture = nullptr;
        m_Impl->CurrentBoundIrradiance = nullptr;
        m_Impl->CurrentBoundPrefilter = nullptr;
        m_Impl->IBLTexturesInitialized = false;
        m_Impl->DefaultSampler = nullptr;
        m_Impl->LinearClampSampler = nullptr;
        m_Impl->PointClampSampler = nullptr;

        DestroyTAAResources();
        m_Impl->TAAVS = nullptr;
        m_Impl->TAAPS = nullptr;
        m_Impl->TAABindingLayout = nullptr;
        m_Impl->TAACB = nullptr;

        DestroyDepthOfFieldResources();
        m_Impl->DoF_VS = nullptr;
        m_Impl->DoF_PS = nullptr;
        m_Impl->DoFBindingLayout = nullptr;
        m_Impl->DoFCB = nullptr;

        DestroyMotionBlurResources();
        m_Impl->PlanarReflectionBindingSet = nullptr;
        m_Impl->PlanarCaptureBindingSetCache.clear();
        m_Impl->PlanarReflectionPipeline = nullptr;
        m_Impl->PlanarCapturePipeline = nullptr;
        m_Impl->PlanarUnderwaterPipeline = nullptr;
        m_Impl->PlanarReflectionBindingLayout = nullptr;
        m_Impl->PlanarCaptureBindingLayout = nullptr;
        m_Impl->PlanarReflectionVS = nullptr;
        m_Impl->PlanarReflectionPS = nullptr;
        m_Impl->PlanarCaptureVS = nullptr;
        m_Impl->PlanarCapturePS = nullptr;
        m_Impl->PlanarUnderwaterVS = nullptr;
        m_Impl->PlanarUnderwaterPS = nullptr;
        m_Impl->PlanarReflectionCB = nullptr;
        m_Impl->PlanarObjectCB = nullptr;
        m_Impl->VATCrowdBindingSet = nullptr;
        m_Impl->VATCrowdPipeline = nullptr;
        m_Impl->VATCrowdReflectionPipeline = nullptr;
        m_Impl->VATCrowdFB = nullptr;
        m_Impl->VATCrowdCachedColor = nullptr;
        m_Impl->VATCrowdCachedDepth = nullptr;
        m_Impl->VATCrowdBindingLayout = nullptr;
        m_Impl->VATCrowdVS = nullptr;
        m_Impl->VATCrowdPS = nullptr;
        m_Impl->VATCrowdCB = nullptr;
        m_Impl->VATCrowdVB = nullptr;
        m_Impl->VATCrowdIB = nullptr;
        m_Impl->VATCrowdPosTex = nullptr;
        m_Impl->VATCrowdPosBuf = nullptr;
        m_Impl->VATCrowdInstanceBuffer = nullptr;
        m_Impl->VATCrowdInstanceCapacity = 0;
        m_Impl->VATCrowdCachedInstanceCount = 0;
        m_Impl->VATCrowdCachedKey = 0;
        m_Impl->VATCrowdCachedAmplitude = -1.0f;
        m_Impl->VATCrowdCachedMeshHandle = 0;
        m_Impl->VATCrowdActiveVertexCount = 48;
        m_Impl->VATCrowdActiveFrameCount = 30;
        m_Impl->VATCrowdActiveDuration = 1.2f;
        m_Impl->VATCrowdCachedVATPath.clear();
        m_Impl->VATCrowdCachedVATWriteTime = 0;
        m_Impl->RibbonTrailBindingSet = nullptr;
        m_Impl->RibbonTrailPipeline = nullptr;
        m_Impl->RibbonTrailFB = nullptr;
        m_Impl->RibbonTrailCachedColor = nullptr;
        m_Impl->RibbonTrailCachedDepth = nullptr;
        m_Impl->RibbonTrailBindingLayout = nullptr;
        m_Impl->RibbonTrailVS = nullptr;
        m_Impl->RibbonTrailPS = nullptr;
        m_Impl->RibbonTrailCB = nullptr;
        m_Impl->RibbonTrailVB = nullptr;
        m_Impl->RibbonTrailIB = nullptr;
        m_Impl->RibbonTrailVBCap = 0;
        m_Impl->RibbonTrailIBCap = 0;
        m_Impl->RibbonTrailBuilders.clear();
        m_Impl->PlanarReflectionFB = nullptr;
        m_Impl->PlanarReflectionColorTex = nullptr;
        m_Impl->PlanarReflectionDepthTex = nullptr;
        m_Impl->PlanarReflectionCachedPrefilter = nullptr;
        m_Impl->PlanarReflectionCachedDepth = nullptr;
        m_Impl->PlanarReflectionCachedColor = nullptr;
        m_Impl->PlanarReflectionWidth = 0;
        m_Impl->PlanarReflectionHeight = 0;
        m_Impl->MotionBlur_VS = nullptr;
        m_Impl->MotionBlur_PS = nullptr;
        m_Impl->MotionBlurBindingLayout = nullptr;
        m_Impl->MotionBlurCB = nullptr;

        DestroySSRCombineResources();
        m_Impl->SSRCombine_PS = nullptr;
        m_Impl->SSRCombineBindingLayout = nullptr;
        m_Impl->SSRCombineCB = nullptr;

        DestroySSRResources();
        m_Impl->SSR_VS = nullptr;
        m_Impl->SSR_PS = nullptr;
        m_Impl->SSRBlur_PS = nullptr;
        m_Impl->SSRBindingLayout = nullptr;
        m_Impl->SSRBlurBindingLayout = nullptr;
        m_Impl->SSRCB = nullptr;

        DestroySSGIResources();
        m_Impl->SSGI_VS = nullptr;
        m_Impl->SSGI_PS = nullptr;
        m_Impl->SSGIBlur_PS = nullptr;
        m_Impl->SSGIBindingLayout = nullptr;
        m_Impl->SSGIBlurBindingLayout = nullptr;
        m_Impl->SSGICB = nullptr;

        m_Impl->ProceduralSky_VS = nullptr;
        m_Impl->ProceduralSky_PS = nullptr;
        m_Impl->ProceduralSkyBindingLayout = nullptr;
        m_Impl->ProceduralSkyBindingSet = nullptr;
        m_Impl->ForwardProceduralSkyBindingSet = nullptr;
        m_Impl->CurrentSkyDepthTex = nullptr;
        m_Impl->CurrentForwardSkyDepthTex = nullptr;
        DestroySkyLUTResources();
        m_Impl->ProceduralSkyPipeline = nullptr;
        m_Impl->ProceduralSkyCB = nullptr;

        DestroyVolumetricFogResources();
        m_Impl->VolumetricFog_VS = nullptr;
        m_Impl->VolumetricFog_PS = nullptr;
        m_Impl->VolumetricFogBlur_PS = nullptr;
        m_Impl->VolumetricFogCombine_PS = nullptr;
        m_Impl->VolumetricFogBindingLayout = nullptr;
        m_Impl->VolumetricFogBlurBindingLayout = nullptr;
        m_Impl->VolumetricFogCombineBindingLayout = nullptr;
        m_Impl->VolumetricFogPipeline = nullptr;
        m_Impl->VolumetricFogBlurPipeline = nullptr;
        m_Impl->VolumetricFogCombinePipeline = nullptr;
        m_Impl->VolumetricFogCB = nullptr;

        DestroyVolumetricCloudsResources();
        m_Impl->VolumetricClouds_VS = nullptr;
        m_Impl->VolumetricClouds_PS = nullptr;
        m_Impl->VolumetricCloudsCombine_PS = nullptr;
        m_Impl->VolumetricCloudsBindingLayout = nullptr;
        m_Impl->VolumetricCloudsCombineBindingLayout = nullptr;
        m_Impl->VolumetricCloudsPipeline = nullptr;
        m_Impl->VolumetricCloudsCombinePipeline = nullptr;
        m_Impl->VolumetricCloudsCB = nullptr;

        DestroyGPUDrivenResources();
        DestroyHiZResources();
        m_Impl->CullingCB = nullptr;
        m_Impl->HiZCB = nullptr;
        m_Impl->InstanceCullingPipeline = nullptr;
        m_Impl->InstanceCullingBindingLayout = nullptr;
        m_Impl->InstanceCullingCS = nullptr;
        m_Impl->HiZPipeline = nullptr;
        m_Impl->HiZBindingLayout = nullptr;
        m_Impl->HiZDownsampleCS = nullptr;
        m_Impl->HiZPointSampler = nullptr;

        DestroyMeshletResources();
        m_Impl->MeshletCullCB = nullptr;
        m_Impl->MeshletCullPipeline = nullptr;
        m_Impl->MeshletCullBindingLayout = nullptr;
        m_Impl->MeshletCullCS = nullptr;
        m_Impl->MeshletDeferredPipeline = nullptr;
        m_Impl->MeshShaderConstantsBindingLayout = nullptr;
        m_Impl->MeshShaderConstantsBindingSet = nullptr;
        m_Impl->MeshShaderCB = nullptr;

        if (m_Impl->ShadowSubsystem.VirtualShadowMapInstance) {
            m_Impl->ShadowSubsystem.VirtualShadowMapInstance->Shutdown();
            m_Impl->ShadowSubsystem.VirtualShadowMapInstance = nullptr;
        }

        m_Impl->DefaultTemporalContext.DestroyResources();
        if (m_Impl->ActiveViewport) {
            m_Impl->ActiveViewport->RemoveDestroyCallback(this);
            m_Impl->ActiveViewport = nullptr;
        }

        DestroyParticleResources();
        m_Impl->ParticleSimulateCS = nullptr;
        m_Impl->ParticleRenderVS = nullptr;
        m_Impl->ParticleRenderPS = nullptr;
        m_Impl->ParticleSimulateBindingLayout = nullptr;
        m_Impl->ParticleSimulatePipeline = nullptr;
        m_Impl->ParticleRenderBindingLayout = nullptr;
        m_Impl->ParticleRenderPipeline = nullptr;
        m_Impl->ParticlesInitialized = false;

        if (m_Impl->DDGIVolume) {
            m_Impl->DDGIVolume->Shutdown();
            m_Impl->DDGIVolume.reset();
        }
        DestroyRayTracingResources();
        DestroySSSResources();
        DestroyOverlayResources();

        m_Impl->TextureCache.clear();
        InvalidateGeometryCache();
        m_Impl->DefaultCubeMesh = nullptr;
        m_Impl->Device = nullptr;
        m_Impl->Initialized = false;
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
            m_Impl->Pipeline = nullptr;
            m_Impl->VertexShader = nullptr;
            m_Impl->PixelShader = nullptr;
            m_Impl->ShadowSubsystem.ShadowPipeline = nullptr;
            m_Impl->ShadowSubsystem.ShadowMaskedPipeline = nullptr;
            m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.clear();
            m_Impl->ShadowSubsystem.ShadowVertexShader = nullptr;
            m_Impl->ShadowSubsystem.ShadowMaskedVertexShader = nullptr;
            m_Impl->ShadowSubsystem.ShadowMaskedPixelShader = nullptr;
        }

        if (matches("deferred") || matches("gbuffer") || matches("lighting") || matches("cluster")) {
            m_Impl->DeferredLightingPipeline = nullptr;
            m_Impl->DeferredLighting_PS = nullptr;
            m_Impl->DeferredLightingBindingSet = nullptr;
            m_Impl->GBufferPipeline = nullptr;
            m_Impl->BindlessGBufferPipeline = nullptr;
            m_Impl->BindlessGBufferPS = nullptr;
            m_Impl->BindlessGBufferBindingSet = nullptr;
            m_Impl->BindlessTextureSlots.clear();
            m_Impl->GBufferBindlessEnabled = false;
            m_Impl->FallbackGBufferPipeline = nullptr;
            m_Impl->GBufferFallbackPS = nullptr;
            m_Impl->GBufferVS = nullptr;
            m_Impl->GBufferPS = nullptr;
            m_Impl->GBufferBindingSetCache.clear();
            m_Impl->ClusterCullingPipeline = nullptr;
            m_Impl->ClusterCullingCS = nullptr;
            m_Impl->ClusterCullingBindingSet = nullptr;
            m_Impl->EmissiveForwardPipeline = nullptr;
            m_Impl->EmissiveForwardPS = nullptr;
        m_Impl->TranslucentForwardPS = nullptr;
        m_Impl->TranslucentForwardPipeline = nullptr;
        m_Impl->AdditiveForwardPipeline = nullptr;
            m_Impl->FullscreenVS = nullptr;
        }

        if (matches("sky") || matches("procedural") || matches("atmosphere") || matches("cloud") || matches("fog")) {
            DestroySkyLUTResources();
        m_Impl->ProceduralSkyPipeline = nullptr;
            m_Impl->ProceduralSky_VS = nullptr;
            m_Impl->ProceduralSky_PS = nullptr;
            m_Impl->VolumetricCloudsPipeline = nullptr;
            m_Impl->VolumetricClouds_VS = nullptr;
            m_Impl->VolumetricClouds_PS = nullptr;
            m_Impl->VolumetricCloudsCombinePipeline = nullptr;
            m_Impl->VolumetricCloudsCombine_PS = nullptr;
            m_Impl->VolumetricFogPipeline = nullptr;
            m_Impl->VolumetricFog_VS = nullptr;
            m_Impl->VolumetricFog_PS = nullptr;
            m_Impl->VolumetricFogBlurPipeline = nullptr;
            m_Impl->VolumetricFogBlur_PS = nullptr;
            m_Impl->VolumetricFogCombinePipeline = nullptr;
            m_Impl->VolumetricFogCombine_PS = nullptr;
        }

        if (matches("postprocess") || matches("composite") || matches("bloom") || matches("taa") || matches("dof") || matches("motionblur")) {
            m_Impl->CompositePipeline = nullptr;
            m_Impl->CompositePS = nullptr;
            m_Impl->PostProcessVS = nullptr;
            m_Impl->BloomDownsamplePipeline = nullptr;
            m_Impl->BloomUpsamplePipeline = nullptr;
            m_Impl->BloomDownsampleComputePipeline = nullptr;
            m_Impl->BloomUpsampleComputePipeline = nullptr;
            m_Impl->BloomDownsamplePS = nullptr;
            m_Impl->BloomUpsamplePS = nullptr;
            m_Impl->BloomDownsampleCS = nullptr;
            m_Impl->BloomUpsampleCS = nullptr;
            m_Impl->TAAPipeline = nullptr;
            m_Impl->TAAPS = nullptr;
            m_Impl->TAAVS = nullptr;
            m_Impl->DoFPipeline = nullptr;
            m_Impl->DoF_PS = nullptr;
            m_Impl->MotionBlurPipeline = nullptr;
            m_Impl->MotionBlur_PS = nullptr;
        }

        if (matches("ssao")) {
            m_Impl->SSAOPipeline = nullptr;
            m_Impl->SSAOBlurPipeline = nullptr;
            m_Impl->SSAO_PS = nullptr;
            m_Impl->SSAOBlur_PS = nullptr;
            m_Impl->SSAOBindingSet = nullptr;
            m_Impl->SSAOBlurBindingSet = nullptr;
        }

        if (matches("raytracing") || matches("raytraced")) {
            m_Impl->RayTracedShadowsPipeline = nullptr;
            m_Impl->RayTracedShadowsCS = nullptr;
            m_Impl->RayTracedShadowsBindingLayout = nullptr;
            m_Impl->RayTracedShadowsBindingSet = nullptr;

            m_Impl->RayTracedReflectionsPipeline = nullptr;
            m_Impl->RayTracedReflectionsCS = nullptr;
            m_Impl->RayTracedReflectionsBindingLayout = nullptr;
            m_Impl->RayTracedReflectionsBindingSet = nullptr;

            m_Impl->RayTracedReflectionsDenoisePipeline = nullptr;
            m_Impl->RayTracedReflectionsDenoiseCS = nullptr;
            m_Impl->RayTracedReflectionsDenoiseBindingLayout = nullptr;
            m_Impl->RayTracedReflectionsDenoiseBindingSet = nullptr;
            ENG_CORE_INFO("[ShaderHotReload] Invalidated Ray Tracing compute pipelines (RayTracing.hlsl) for live reload.");
        }

        if (matches("ssr") || matches("ssgi")) {
            m_Impl->SSRPipeline = nullptr;
            m_Impl->SSRBlurPipeline = nullptr;
            m_Impl->SSRCombinePipeline = nullptr;
            m_Impl->SSR_VS = nullptr;
            m_Impl->SSR_PS = nullptr;
            m_Impl->SSRBlur_PS = nullptr;
            m_Impl->SSRCombine_PS = nullptr;
            m_Impl->SSGIPipeline = nullptr;
            m_Impl->SSGIBlurPipeline = nullptr;
            m_Impl->SSGI_VS = nullptr;
            m_Impl->SSGI_PS = nullptr;
            m_Impl->SSGIBlur_PS = nullptr;
        }

        if (matches("overlay") || matches("selection") || matches("gizmo") || matches("grid")) {
            m_Impl->SelectionSilhouettePipeline = nullptr;
            m_Impl->SelectionOutlinePipeline = nullptr;
            m_Impl->GizmoSolidPipeline = nullptr;
            m_Impl->GizmoXRayPipeline = nullptr;
            m_Impl->EditorGridPipeline = nullptr;
            m_Impl->SelectionSilhouette_PS = nullptr;
            m_Impl->SelectionSilhouette_VS = nullptr;
            m_Impl->SelectionOutline_PS = nullptr;
            m_Impl->SelectionOutline_VS = nullptr;
            m_Impl->EditorGrid_PS = nullptr;
        }

        if (matches("decal")) {
            for (auto& p : m_Impl->DecalPipelines) p = nullptr;
            m_Impl->DecalVS = nullptr;
            m_Impl->DecalPS = nullptr;
        }

        if (matches("subsurface") || matches("sss")) {
            m_Impl->SSSPipeline = nullptr;
            m_Impl->SSSPipelineX = nullptr;
            m_Impl->SSS_PS = nullptr;
        }

        if (matches("hiz") || matches("cull") || matches("meshlet") || matches("particle")) {
            m_Impl->HiZPipeline = nullptr;
            m_Impl->InstanceCullingPipeline = nullptr;
            m_Impl->MeshletCullPipeline = nullptr;
            m_Impl->ParticleSimulatePipeline = nullptr;
            m_Impl->ParticleRenderPipeline = nullptr;
        }

        if (matches("raytracing") || matches("rt")) {
            m_Impl->RayTracedShadowsPipeline = nullptr;
            m_Impl->RayTracedReflectionsPipeline = nullptr;
        }

        ResetTemporalHistory();
        ENG_CORE_INFO("[NVRHISceneRenderer] Stale PSOs invalidated for '{}'", shaderNameOrPath.empty() ? "all" : shaderNameOrPath);
    }

    void NVRHISceneRenderer::InvalidateGeometryCache() {
        if (auto dev = NVRHIContext::GetDevice()) {
            dev->waitForIdle();
        }
        m_Impl->DeferredReleases.clear();
        m_Impl->GeometryCache.clear();
        m_Impl->GeometryRevisions.clear();
        m_Impl->BLASCache.clear();
        m_Impl->TLASAllocatedCapacity = 0;
        m_Impl->TLASBuilt = false;
        m_Impl->TLASForceRebuild = true;
        m_Impl->PrevTLASInstances.clear();
        m_Impl->RayTracedShadowsBindingSet = nullptr;
        m_Impl->RayTracedReflectionsBindingSet = nullptr;
        m_Impl->Stats.blasCount = 0;
        m_Impl->GBufferBindingSetCache.clear();
        m_Impl->BindingSetCache.clear();
    }

    void NVRHISceneRenderer::InvalidateMeshGeometry(const Ref<Mesh>& mesh) {
        if (!mesh) return;
        uint64_t key = (mesh->Handle != 0) ? static_cast<uint64_t>(mesh->Handle) : reinterpret_cast<uint64_t>(mesh.get());
        InvalidateMeshGeometry(key);
    }

    void NVRHISceneRenderer::InvalidateMeshGeometry(uint64_t key) {
        m_Impl->GeometryCache.erase(key);
        m_Impl->BLASCache.erase(key);
        m_Impl->Stats.blasCount = static_cast<uint32_t>(m_Impl->BLASCache.size());
    }

    glm::vec4 NVRHISceneRenderer::ComputeCascadeSplits(float nearPlane, float farPlane) {
        float maxDist = std::min(farPlane, m_Impl->ShadowSubsystem.CSMMaxDistance);
        if (maxDist <= nearPlane + 1.0f) {
            maxDist = nearPlane + 100.0f;
        }

        float lambda = glm::clamp(m_Impl->ShadowSubsystem.CSMSplitLambda, 0.0f, 1.0f);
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

        if (!m_Impl->DefaultWhiteTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultWhiteTexture";
            m_Impl->DefaultWhiteTexture = dev->createTexture(desc);
            if (m_Impl->DefaultWhiteTexture) {
                uint32_t whitePixel = 0xFFFFFFFF;
                cl->writeTexture(m_Impl->DefaultWhiteTexture.Get(), 0, 0, &whitePixel, sizeof(uint32_t), 0);
            }
        }

        if (!m_Impl->DefaultFlatNormalTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultFlatNormalTexture";
            m_Impl->DefaultFlatNormalTexture = dev->createTexture(desc);
            if (m_Impl->DefaultFlatNormalTexture) {
                // (128, 128, 255, 255) -> tangent space normal (0, 0, 1)
                uint8_t normalPixel[4] = { 128, 128, 255, 255 };
                cl->writeTexture(m_Impl->DefaultFlatNormalTexture.Get(), 0, 0, normalPixel, sizeof(normalPixel), 0);
            }
        }

        if (!m_Impl->DefaultBlackTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultBlackTexture";
            m_Impl->DefaultBlackTexture = dev->createTexture(desc);
            if (m_Impl->DefaultBlackTexture) {
                uint32_t blackPixel = 0xFF000000;
                cl->writeTexture(m_Impl->DefaultBlackTexture.Get(), 0, 0, &blackPixel, sizeof(uint32_t), 0);
            }
        }

        if (!m_Impl->DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.addressU = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressV = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressW = nvrhi::SamplerAddressMode::Repeat;
            sDesc.maxAnisotropy = 4.0f;
            m_Impl->DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_Impl->PointClampSampler) {
            nvrhi::SamplerDesc pDesc;
            pDesc.setAllFilters(false);
            pDesc.addressU = nvrhi::SamplerAddressMode::Clamp;
            pDesc.addressV = nvrhi::SamplerAddressMode::Clamp;
            pDesc.addressW = nvrhi::SamplerAddressMode::Clamp;
            m_Impl->PointClampSampler = dev->createSampler(pDesc);
        }

        if (!m_Impl->ShadowSubsystem.ShadowDepthTexture) {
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
            m_Impl->ShadowSubsystem.ShadowDepthTexture = dev->createTexture(shadowDesc);
            if (m_Impl->ShadowSubsystem.ShadowDepthTexture) {
                cl->clearDepthStencilTexture(m_Impl->ShadowSubsystem.ShadowDepthTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_Impl->ShadowSubsystem.ShadowDepthTexture) {
            for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
                if (!m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[c]) {
                    nvrhi::FramebufferDesc fbDesc;
                    fbDesc.setDepthAttachment(
                        m_Impl->ShadowSubsystem.ShadowDepthTexture.Get(),
                        nvrhi::TextureSubresourceSet().setArraySlices(c, 1)
                    );
                    m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[c] = dev->createFramebuffer(fbDesc);
                }
            }
            m_Impl->ShadowSubsystem.ShadowFramebuffer = m_Impl->ShadowSubsystem.ShadowCascadeFramebuffers[0];
        }

        if (!m_Impl->ShadowSubsystem.DefaultShadowTextureArray) {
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
            m_Impl->ShadowSubsystem.DefaultShadowTextureArray = dev->createTexture(dummyDesc);
            if (m_Impl->ShadowSubsystem.DefaultShadowTextureArray) {
                cl->clearDepthStencilTexture(m_Impl->ShadowSubsystem.DefaultShadowTextureArray.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (!m_Impl->ShadowSubsystem.PointShadowAtlasTexture) {
            nvrhi::TextureDesc atlasDesc;
            atlasDesc.width = DynamicShadowAtlas::DEFAULT_ATLAS_SIZE;
            atlasDesc.height = DynamicShadowAtlas::DEFAULT_ATLAS_SIZE;
            atlasDesc.arraySize = 1;
            atlasDesc.dimension = nvrhi::TextureDimension::Texture2D;
            atlasDesc.format = nvrhi::Format::D32;
            atlasDesc.isRenderTarget = true;
            atlasDesc.isShaderResource = true;
            atlasDesc.isTypeless = true;
            atlasDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            atlasDesc.keepInitialState = true;
            atlasDesc.debugName = "NVRHI_PointShadowAtlasTexture";
            m_Impl->ShadowSubsystem.PointShadowAtlasTexture = dev->createTexture(atlasDesc);
            if (m_Impl->ShadowSubsystem.PointShadowAtlasTexture) {
                cl->clearDepthStencilTexture(m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_Impl->ShadowSubsystem.PointShadowAtlasTexture && !m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer) {
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.setDepthAttachment(m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get());
            m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer = dev->createFramebuffer(fbDesc);
        }

        if (!m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture) {
            nvrhi::TextureDesc staticAtlasDesc;
            staticAtlasDesc.width = DynamicShadowAtlas::DEFAULT_ATLAS_SIZE;
            staticAtlasDesc.height = DynamicShadowAtlas::DEFAULT_ATLAS_SIZE;
            staticAtlasDesc.arraySize = 1;
            staticAtlasDesc.dimension = nvrhi::TextureDimension::Texture2D;
            staticAtlasDesc.format = nvrhi::Format::D32;
            staticAtlasDesc.isRenderTarget = true;
            staticAtlasDesc.isShaderResource = true;
            staticAtlasDesc.isTypeless = true;
            staticAtlasDesc.initialState = nvrhi::ResourceStates::CopySource;
            staticAtlasDesc.keepInitialState = true;
            staticAtlasDesc.debugName = "NVRHI_PointShadowAtlasStaticTexture";
            m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture = dev->createTexture(staticAtlasDesc);
            if (m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture) {
                cl->clearDepthStencilTexture(m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);
            }
        }

        if (m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture && !m_Impl->ShadowSubsystem.PointShadowAtlasStaticFramebuffer) {
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.setDepthAttachment(m_Impl->ShadowSubsystem.PointShadowAtlasStaticTexture.Get());
            m_Impl->ShadowSubsystem.PointShadowAtlasStaticFramebuffer = dev->createFramebuffer(fbDesc);
        }

        if (!m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer) {
            constexpr size_t maxAtlasRects = MAX_CLUSTERED_POINT_LIGHTS * 6 + MAX_CLUSTERED_SPOT_LIGHTS;
            nvrhi::BufferDesc rectsDesc;
            rectsDesc.byteSize = maxAtlasRects * sizeof(glm::vec4);
            rectsDesc.structStride = sizeof(glm::vec4);
            rectsDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            rectsDesc.keepInitialState = true;
            rectsDesc.debugName = "NVRHI_ShadowAtlasRectsBuffer";
            m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer = dev->createBuffer(rectsDesc);
            m_Impl->ShadowSubsystem.PointShadowAtlasRects.assign(maxAtlasRects, glm::vec4(0.0f));
            if (m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer) {
                cl->writeBuffer(
                    m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer.Get(),
                    m_Impl->ShadowSubsystem.PointShadowAtlasRects.data(),
                    maxAtlasRects * sizeof(glm::vec4)
                );
            }
        }

        if (!m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer) {
            constexpr size_t maxSpotMatrices = MAX_CLUSTERED_SPOT_LIGHTS;
            nvrhi::BufferDesc matDesc;
            matDesc.byteSize = maxSpotMatrices * sizeof(glm::mat4);
            matDesc.structStride = sizeof(glm::mat4);
            matDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            matDesc.keepInitialState = true;
            matDesc.debugName = "NVRHI_SpotShadowAtlasMatricesBuffer";
            m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer = dev->createBuffer(matDesc);
            m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.assign(maxSpotMatrices, glm::mat4(1.0f));
            if (m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer) {
                cl->writeBuffer(
                    m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer.Get(),
                    m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.data(),
                    maxSpotMatrices * sizeof(glm::mat4)
                );
            }
        }

        if (!m_Impl->ShadowSubsystem.ShadowComparisonSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Border);
            sDesc.setBorderColor(nvrhi::Color(1.0f, 1.0f, 1.0f, 1.0f));
            sDesc.setReductionType(nvrhi::SamplerReductionType::Comparison);
            m_Impl->ShadowSubsystem.ShadowComparisonSampler = dev->createSampler(sDesc);
        }

        InitIBLResources(cl);

        return m_Impl->DefaultWhiteTexture && m_Impl->DefaultFlatNormalTexture && m_Impl->DefaultBlackTexture &&
               m_Impl->DefaultSampler && m_Impl->ShadowSubsystem.ShadowDepthTexture && m_Impl->ShadowSubsystem.ShadowFramebuffer &&
               m_Impl->ShadowSubsystem.PointShadowAtlasTexture && m_Impl->ShadowSubsystem.PointShadowAtlasFramebuffer &&
               m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer && m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer &&
               m_Impl->ShadowSubsystem.ShadowComparisonSampler &&
               m_Impl->BRDFLutTexture && m_Impl->IrradianceTexture && m_Impl->PrefilterEnvTexture;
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
        if (!m_Impl->BRDFLutTexture) {
            if (s_SharedBRDFLutTexture && s_SharedBRDFLutDevice == dev) {
                m_Impl->BRDFLutTexture = s_SharedBRDFLutTexture;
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
                m_Impl->BRDFLutTexture = dev->createTexture(desc);

                if (m_Impl->BRDFLutTexture) {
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
                    cl->writeTexture(m_Impl->BRDFLutTexture.Get(), 0, 0, lutData.data(), LUT_SIZE * 4, 0);
                    s_SharedBRDFLutTexture = m_Impl->BRDFLutTexture;
                    s_SharedBRDFLutDevice = dev;
                }
            }
        }

        // 2. Irradiance Cubemap (32 x 32, 6 faces, 1 mip)
        if (!m_Impl->IrradianceTexture) {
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
            m_Impl->IrradianceTexture = dev->createTexture(desc);
        }

        // 3. Prefiltered Radiance Cubemap (64 x 64, 6 faces, 5 mips)
        if (!m_Impl->PrefilterEnvTexture) {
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
            m_Impl->PrefilterEnvTexture = dev->createTexture(desc);
        }

        if (!m_Impl->CurrentBoundIrradiance) m_Impl->CurrentBoundIrradiance = m_Impl->IrradianceTexture.Get();
        if (!m_Impl->CurrentBoundPrefilter) m_Impl->CurrentBoundPrefilter = m_Impl->PrefilterEnvTexture.Get();
    }

    void NVRHISceneRenderer::UpdateDefaultIBLTextures(
        nvrhi::ICommandList* cl,
        const glm::vec3& sunDir,
        const glm::vec3& sunColor,
        const glm::vec3& ambientColor,
        const glm::vec3& skyTint,
        const glm::vec3& horizonTint
    ) {
        if (!cl || !m_Impl->IrradianceTexture || !m_Impl->PrefilterEnvTexture) return;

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
            cl->writeTexture(m_Impl->IrradianceTexture.Get(), face, 0, facePixels.data(), IRRAD_SIZE * 4, 0);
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
                cl->writeTexture(m_Impl->PrefilterEnvTexture.Get(), face, mip, facePixels.data(), mipDim * 4, 0);
            }
        }

        m_Impl->LastIBLSunDir = sunDir;
        m_Impl->LastIBLSunColor = sunColor;
        m_Impl->LastIBLAmbient = ambientColor;
        m_Impl->IBLTexturesInitialized = true;
    }

    nvrhi::TextureHandle NVRHISceneRenderer::GetOrCreateTexture(
        AssetHandle handle,
        nvrhi::ICommandList* cl,
        bool sRGB
    ) {
        if (!handle || !cl) return nullptr;

        uint64_t key = handle;
        const uint64_t currentRev = AssetManager::GetHandleRevision(handle);
        auto it = m_Impl->TextureCache.find(key);
        if (it != m_Impl->TextureCache.end()) {
            auto revIt = m_Impl->TextureRevisions.find(key);
            if (revIt != m_Impl->TextureRevisions.end() && revIt->second == currentRev) {
                return it->second;
            }
            // Texture handle reloaded: evict stale GPU texture + bindless slot entry + all cached binding sets referencing it
            m_Impl->BindlessTextureSlots.erase(it->second.Get());
            m_Impl->TextureCache.erase(it);
            m_Impl->TextureRevisions.erase(key);
            m_Impl->BindingSetCache.clear();
            m_Impl->GBufferBindingSetCache.clear();
            m_Impl->DecalBindingSetCache.clear();
            m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.clear();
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
                    m_Impl->TextureCache[key] = ddsTex;
                    m_Impl->TextureRevisions[key] = currentRev;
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
            m_Impl->TextureCache[key] = nvrhiTex;
            m_Impl->TextureRevisions[key] = currentRev;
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
        if (!m_Impl->BindingLayout) return nullptr;

        MaterialBindingKey key{ albedo, normal, rough, metal, emissive };
        auto it = m_Impl->BindingSetCache.find(key);
        if (it != m_Impl->BindingSetCache.end()) {
            return it->second;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_Impl->ObjectCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_Impl->MaterialCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, albedo));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, normal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, rough));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, metal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissive));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, m_Impl->ShadowSubsystem.ShadowDepthTexture ? m_Impl->ShadowSubsystem.ShadowDepthTexture.Get() : (m_Impl->ShadowSubsystem.DefaultShadowTextureArray ? m_Impl->ShadowSubsystem.DefaultShadowTextureArray.Get() : m_Impl->DefaultWhiteTexture.Get())));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(7, m_Impl->ShadowSubsystem.PointShadowAtlasTexture ? m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get() : m_Impl->DefaultWhiteTexture.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(8, m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_Impl->ShadowSubsystem.ShadowComparisonSampler ? m_Impl->ShadowSubsystem.ShadowComparisonSampler.Get() : m_Impl->DefaultSampler.Get()));

        auto set = dev->createBindingSet(setDesc, m_Impl->BindingLayout.Get());
        if (set) {
            m_Impl->BindingSetCache[key] = set;
        }
        return set;
    }

    nvrhi::BindingLayoutHandle NVRHISceneRenderer::CreateBindingLayout(nvrhi::IDevice* dev, const nvrhi::BindingLayoutDesc& desc) {
        if (!dev) dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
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

        m_Impl->VertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, vsOpt);
        m_Impl->PixelShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, psOpt);

        if (!m_Impl->VertexShader || !m_Impl->PixelShader) {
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

        if (!m_Impl->InputLayout) {
            m_Impl->InputLayout = dev->createInputLayout(attributes, 5, m_Impl->VertexShader.Get());
            if (!m_Impl->InputLayout) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create InputLayout.");
                return false;
            }
        }

        if (!m_Impl->BindingLayout) {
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
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(7));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(8));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));
            m_Impl->BindingLayout = CreateBindingLayout(dev, layoutDesc);

            if (!m_Impl->BindingLayout) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create BindingLayout.");
                return false;
            }
        }

        if (!m_Impl->SkinnedInputLayout && m_Impl->VertexShader) {
            nvrhi::VertexAttributeDesc skinnedAttributes[] = {
                nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Position))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("NORMAL").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Normal))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, TexCoord))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("TANGENT").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Tangent))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("BINORMAL").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Bitangent))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("BLENDINDICES").setFormat(nvrhi::Format::RGBA32_SINT).setOffset(static_cast<uint32_t>(offsetof(Vertex, BoneIDs))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("BLENDWEIGHT").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, BoneWeights))).setElementStride(static_cast<uint32_t>(sizeof(Vertex)))
            };
            m_Impl->SkinnedInputLayout = dev->createInputLayout(skinnedAttributes, 7, m_Impl->VertexShader.Get());
        }

        m_Impl->PipelineDesc = nvrhi::GraphicsPipelineDesc();
        m_Impl->PipelineDesc.setInputLayout(m_Impl->SkinnedInputLayout ? m_Impl->SkinnedInputLayout.Get() : m_Impl->InputLayout.Get());
        m_Impl->PipelineDesc.setVertexShader(m_Impl->VertexShader.Get());
        m_Impl->PipelineDesc.setPixelShader(m_Impl->PixelShader.Get());
        m_Impl->PipelineDesc.addBindingLayout(m_Impl->BindingLayout.Get());
        m_Impl->PipelineDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

        nvrhi::RenderState renderState;
        renderState.rasterState.setCullNone();
        renderState.depthStencilState.setDepthTestEnable(true);
        renderState.depthStencilState.setDepthWriteEnable(true);
        renderState.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
        m_Impl->PipelineDesc.setRenderState(renderState);

        m_Impl->CurrentFramebufferInfo = viewport->GetFramebuffer()->getFramebufferInfo();
        m_Impl->Pipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
            dev,
            m_Impl->PipelineDesc,
            m_Impl->CurrentFramebufferInfo
        );

        if (!m_Impl->Pipeline) {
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

        m_Impl->ShadowSubsystem.ShadowVertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, shadowVsOpt);
        if (!m_Impl->ShadowSubsystem.ShadowVertexShader) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile shadow vertex shader.");
            return false;
        }

        if (!m_Impl->ShadowSubsystem.ShadowTransformsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(glm::mat4);
            bDesc.structStride = sizeof(glm::mat4);
            bDesc.debugName = "NVRHI_ShadowTransformsBuffer";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            bDesc.keepInitialState = true;
            m_Impl->ShadowSubsystem.ShadowTransformsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_Impl->BoneMatricesBuffer) {
            constexpr uint32_t kInitialBones = 16384u; // 256 characters x 64 bones (~1 MB VRAM)
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = kInitialBones * sizeof(glm::mat4);
            bDesc.structStride = sizeof(glm::mat4);
            bDesc.debugName = "NVRHI_GPUBoneMatrices";
            bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            bDesc.keepInitialState = true;
            m_Impl->BoneMatricesBuffer = dev->createBuffer(bDesc);
            m_Impl->AllocatedBoneMatrixCapacity = m_Impl->BoneMatricesBuffer ? kInitialBones : 0u;
        }

        if (!m_Impl->SkinnedInputLayout && m_Impl->ShadowSubsystem.ShadowVertexShader) {
            nvrhi::VertexAttributeDesc skinnedAttributes[] = {
                nvrhi::VertexAttributeDesc().setName("POSITION").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Position))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("NORMAL").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Normal))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("TEXCOORD").setFormat(nvrhi::Format::RG32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, TexCoord))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("TANGENT").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Tangent))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("BINORMAL").setFormat(nvrhi::Format::RGB32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, Bitangent))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("BLENDINDICES").setFormat(nvrhi::Format::RGBA32_SINT).setOffset(static_cast<uint32_t>(offsetof(Vertex, BoneIDs))).setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc().setName("BLENDWEIGHT").setFormat(nvrhi::Format::RGBA32_FLOAT).setOffset(static_cast<uint32_t>(offsetof(Vertex, BoneWeights))).setElementStride(static_cast<uint32_t>(sizeof(Vertex)))
            };
            m_Impl->SkinnedInputLayout = dev->createInputLayout(skinnedAttributes, 7, m_Impl->ShadowSubsystem.ShadowVertexShader.Get());
        }

        if (!m_Impl->ShadowSubsystem.ShadowBindingLayout) {
            nvrhi::BindingLayoutDesc shadowLayoutDesc;
            shadowLayoutDesc.visibility = nvrhi::ShaderType::Vertex;
            shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
            if (m_Impl->ShadowSubsystem.ShadowTransformsBuffer) {
                shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10));
            }
            if (m_Impl->BoneMatricesBuffer) {
                shadowLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
            }
            m_Impl->ShadowSubsystem.ShadowBindingLayout = CreateBindingLayout(dev, shadowLayoutDesc);
            if (!m_Impl->ShadowSubsystem.ShadowBindingLayout) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create shadow BindingLayout.");
                return false;
            }
        }

        if (!m_Impl->ShadowSubsystem.ShadowBindingSet) {
            nvrhi::BindingSetDesc shadowSetDesc;
            shadowSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
            shadowSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_Impl->ObjectCB.Get()));
            if (m_Impl->ShadowSubsystem.ShadowTransformsBuffer) {
                shadowSetDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(10, m_Impl->ShadowSubsystem.ShadowTransformsBuffer.Get()));
            }
            if (m_Impl->BoneMatricesBuffer) {
                shadowSetDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_Impl->BoneMatricesBuffer.Get()));
            }
            m_Impl->ShadowSubsystem.ShadowBindingSet = dev->createBindingSet(shadowSetDesc, m_Impl->ShadowSubsystem.ShadowBindingLayout.Get());
            if (!m_Impl->ShadowSubsystem.ShadowBindingSet) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create shadow BindingSet.");
                return false;
            }
        }

        if (m_Impl->ShadowSubsystem.ShadowFramebuffer) {
            nvrhi::GraphicsPipelineDesc shadowPipeDesc;
            shadowPipeDesc.setInputLayout(m_Impl->SkinnedInputLayout ? m_Impl->SkinnedInputLayout.Get() : m_Impl->InputLayout.Get());
            shadowPipeDesc.setVertexShader(m_Impl->ShadowSubsystem.ShadowVertexShader.Get());
            shadowPipeDesc.setPixelShader(nullptr);
            shadowPipeDesc.addBindingLayout(m_Impl->ShadowSubsystem.ShadowBindingLayout.Get());
            shadowPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState shadowRenderState;
            shadowRenderState.rasterState.setCullNone();
            shadowRenderState.rasterState.depthBias = 100;
            shadowRenderState.rasterState.slopeScaledDepthBias = 2.0f;
            shadowRenderState.depthStencilState.setDepthTestEnable(true);
            shadowRenderState.depthStencilState.setDepthWriteEnable(true);
            shadowRenderState.depthStencilState.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
            shadowPipeDesc.setRenderState(shadowRenderState);

            m_Impl->ShadowSubsystem.ShadowPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                shadowPipeDesc,
                m_Impl->ShadowSubsystem.ShadowFramebuffer->getFramebufferInfo(),
                0x534841444F57ULL
            );

            // Masked Alpha-Cutout Shadow Pipeline (for foliage leaves, grass, fences, etc.)
            ShaderCompileOptions maskedVsOpt;
            maskedVsOpt.source = hlslSource;
            maskedVsOpt.entryPoint = "shadowMaskedVS";
            maskedVsOpt.stage = nvrhi::ShaderType::Vertex;
            maskedVsOpt.targetBackend = backend;
            maskedVsOpt.debugName = "StandardPBR_ShadowMaskedVS";
            m_Impl->ShadowSubsystem.ShadowMaskedVertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, maskedVsOpt);

            ShaderCompileOptions maskedPsOpt;
            maskedPsOpt.source = hlslSource;
            maskedPsOpt.entryPoint = "shadowMaskedPS";
            maskedPsOpt.stage = nvrhi::ShaderType::Pixel;
            maskedPsOpt.targetBackend = backend;
            maskedPsOpt.debugName = "StandardPBR_ShadowMaskedPS";
            m_Impl->ShadowSubsystem.ShadowMaskedPixelShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, maskedPsOpt);

            if (!m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout) {
                nvrhi::BindingLayoutDesc maskedLayoutDesc;
                maskedLayoutDesc.visibility = nvrhi::ShaderType::All;
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10));
                maskedLayoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
                m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout = CreateBindingLayout(dev, maskedLayoutDesc);
            }

            if (m_Impl->ShadowSubsystem.ShadowMaskedVertexShader && m_Impl->ShadowSubsystem.ShadowMaskedPixelShader && m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout) {
                nvrhi::GraphicsPipelineDesc maskedShadowDesc;
                maskedShadowDesc.setInputLayout(m_Impl->SkinnedInputLayout ? m_Impl->SkinnedInputLayout.Get() : m_Impl->InputLayout.Get());
                maskedShadowDesc.setVertexShader(m_Impl->ShadowSubsystem.ShadowMaskedVertexShader.Get());
                maskedShadowDesc.setPixelShader(m_Impl->ShadowSubsystem.ShadowMaskedPixelShader.Get());
                maskedShadowDesc.addBindingLayout(m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout.Get());
                maskedShadowDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                maskedShadowDesc.setRenderState(shadowRenderState);

                m_Impl->ShadowSubsystem.ShadowMaskedPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    maskedShadowDesc,
                    m_Impl->ShadowSubsystem.ShadowFramebuffer->getFramebufferInfo(),
                    0x53484D41534BULL
                );
            }
        }

        return m_Impl->Pipeline != nullptr;
    }

    nvrhi::BindingSetHandle NVRHISceneRenderer::GetOrCreateShadowMaskedBindingSet(nvrhi::ITexture* albedoTex) {
        nvrhi::ITexture* effectiveAlbedo = albedoTex ? albedoTex : m_Impl->DefaultWhiteTexture.Get();
        if (!effectiveAlbedo || !m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout || !m_Impl->DefaultSampler ||
            !m_Impl->ShadowSubsystem.ShadowTransformsBuffer || !m_Impl->BoneMatricesBuffer) return nullptr;

        if (auto it = m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.find(effectiveAlbedo); it != m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.end()) {
            return it->second;
        }

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_Impl->ObjectCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_Impl->MaterialCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, effectiveAlbedo));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
        if (m_Impl->ShadowSubsystem.ShadowTransformsBuffer) {
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(10, m_Impl->ShadowSubsystem.ShadowTransformsBuffer.Get()));
        }
        if (m_Impl->BoneMatricesBuffer) {
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_Impl->BoneMatricesBuffer.Get()));
        }

        auto bindingSet = dev->createBindingSet(setDesc, m_Impl->ShadowSubsystem.ShadowMaskedBindingLayout.Get());
        if (bindingSet) {
            if (m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.size() > 512) m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.clear();
            m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache[effectiveAlbedo] = bindingSet;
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
        const auto& vertices = mesh->GetVertices();
        const auto& indices = mesh->GetIndices();
        if (vertices.empty() || indices.empty()) {
            return {};
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !cl) return {};

        const size_t neededVBBytes = vertices.size() * sizeof(Vertex);
        const size_t neededIBBytes = indices.size() * sizeof(uint32_t);
        size_t allocVBBytes = neededVBBytes;
        size_t allocIBBytes = neededIBBytes;

        auto it = m_Impl->GeometryCache.find(key);
        if (it != m_Impl->GeometryCache.end()) {
            auto revIt = m_Impl->GeometryRevisions.find(key);
            if (revIt != m_Impl->GeometryRevisions.end() && revIt->second == currentRev) {
                return it->second;
            }

            // In-place dynamic GPU update when capacity is sufficient and not bound to a static BLAS
            const bool hasBLAS = (m_Impl->BLASCache.find(key) != m_Impl->BLASCache.end());
            if (!hasBLAS && it->second.vertexBuffer && it->second.indexBuffer &&
                it->second.vertexBuffer->getDesc().byteSize >= neededVBBytes &&
                it->second.indexBuffer->getDesc().byteSize >= neededIBBytes) {
                cl->writeBuffer(it->second.vertexBuffer.Get(), vertices.data(), neededVBBytes);
                cl->writeBuffer(it->second.indexBuffer.Get(), indices.data(), neededIBBytes);
                it->second.vertexCount = static_cast<uint32_t>(vertices.size());
                it->second.indexCount = static_cast<uint32_t>(indices.size());
                m_Impl->GeometryRevisions[key] = currentRev;
                return it->second;
            }

            // Need to reallocate (grow or rebuild): retire old GPU resources after 4 frames so in-flight command lists stay valid!
            const uint64_t retireFrame = m_Impl->ResourceFrameCounter + 4;
            if (it->second.vertexBuffer) {
                allocVBBytes = std::max(neededVBBytes, static_cast<size_t>(it->second.vertexBuffer->getDesc().byteSize) * 2);
                m_Impl->DeferredReleases.push_back({ retireFrame, it->second.vertexBuffer, nullptr });
            }
            if (it->second.indexBuffer) {
                allocIBBytes = std::max(neededIBBytes, static_cast<size_t>(it->second.indexBuffer->getDesc().byteSize) * 2);
                m_Impl->DeferredReleases.push_back({ retireFrame, it->second.indexBuffer, nullptr });
            }
            if (auto blasIt = m_Impl->BLASCache.find(key); blasIt != m_Impl->BLASCache.end()) {
                if (blasIt->second) {
                    m_Impl->DeferredReleases.push_back({ retireFrame, nullptr, blasIt->second });
                }
                m_Impl->BLASCache.erase(blasIt);
            }
            m_Impl->GeometryCache.erase(it);
            m_Impl->GeometryRevisions.erase(key);
        }

        bool rtSupported = dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct);

        nvrhi::BufferDesc vbDesc;
        vbDesc.byteSize = allocVBBytes;
        vbDesc.isVertexBuffer = true;
        vbDesc.isAccelStructBuildInput = rtSupported;
        vbDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
        vbDesc.keepInitialState = true;
        vbDesc.debugName = "NVRHI_Mesh_VB_" + std::to_string(key);
        auto vb = dev->createBuffer(vbDesc);
        if (!vb) return {};
        cl->writeBuffer(vb.Get(), vertices.data(), neededVBBytes);

        nvrhi::BufferDesc ibDesc;
        ibDesc.byteSize = allocIBBytes;
        ibDesc.isIndexBuffer = true;
        ibDesc.isAccelStructBuildInput = rtSupported;
        ibDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
        ibDesc.keepInitialState = true;
        ibDesc.debugName = "NVRHI_Mesh_IB_" + std::to_string(key);
        auto ib = dev->createBuffer(ibDesc);
        if (!ib) return {};
        cl->writeBuffer(ib.Get(), indices.data(), neededIBBytes);

        MeshGeometryGPU geom;
        geom.vertexBuffer = vb;
        geom.indexBuffer = ib;
        geom.indexCount = static_cast<uint32_t>(indices.size());
        geom.vertexCount = static_cast<uint32_t>(vertices.size());

        m_Impl->GeometryCache[key] = geom;
        m_Impl->GeometryRevisions[key] = currentRev;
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

        // Advance frame counter & safely release deferred GPU resources after 4 frames in flight
        ++m_Impl->ResourceFrameCounter;
        if (!m_Impl->DeferredReleases.empty()) {
            const uint64_t curFrame = m_Impl->ResourceFrameCounter;
            std::erase_if(m_Impl->DeferredReleases, [curFrame](const auto& item) {
                return item.RetireAfterFrame <= curFrame;
            });
        }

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
        glm::mat4 proj = (m_Impl->ReversedZEnabled ? s_GLToD3DClipReversed : s_GLToD3DClipStandard) * inProj;
        viewport->SetClearDepth(m_Impl->ReversedZEnabled ? 0.0f : 1.0f);

        auto currentDev = NVRHIContext::GetDevice();
        if (m_Impl->Device != currentDev) {
            Shutdown();
            m_Impl->Device = currentDev;
            if (!Init()) return;
        }

        if (!m_Impl->Initialized) {
            if (!Init()) return;
        }

        if (!viewport || !viewport->IsValid()) {
            if (viewport) viewport->Init(viewport->GetWidth(), viewport->GetHeight());
            if (!viewport || !viewport->IsValid()) return;
        }

        auto renderStartTime = std::chrono::high_resolution_clock::now();
        GPUProfiler::Get().BeginFrame();

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (dev) {
            // Poll the oldest slot in the 4-slot ring (safe for D3D12 3 frames in flight)
            const uint32_t oldestIdx = (m_Impl->CurrentTimerIdx + 1u) % Impl::kGpuTimerRing;
            if (m_Impl->GpuFrameTimerInFlight[oldestIdx] &&
                m_Impl->GpuFrameTimerQueries[oldestIdx] &&
                dev->pollTimerQuery(m_Impl->GpuFrameTimerQueries[oldestIdx].Get())) {
                float seconds = dev->getTimerQueryTime(m_Impl->GpuFrameTimerQueries[oldestIdx].Get());
                if (std::isfinite(seconds) && seconds >= 0.0f && seconds < 1.0f) {
                    m_Impl->Stats.gpuTimeMs = seconds * 1000.0f;
                }
                dev->resetTimerQuery(m_Impl->GpuFrameTimerQueries[oldestIdx].Get());
                m_Impl->GpuFrameTimerInFlight[oldestIdx] = false;
            }
        }

        m_Impl->TotalTime += deltaTime;
        m_Impl->Stats.drawCalls = 0;
        m_Impl->Stats.instances = 0;
        m_Impl->Stats.triangles = 0;
        m_Impl->Stats.shadowDrawCalls = 0;
        m_Impl->Stats.shadowCulledInstances = 0;
        m_Impl->Stats.shadowTotalInstances = 0;
        m_Impl->Stats.subsurfaceScatteringPass = false;
        m_Impl->Stats.subsurfaceObjectCount = 0;

        glm::mat4 invView = glm::inverse(view);
        glm::vec3 camPos = glm::vec3(invView[3]);

        // Sun (Directional Light) defaults - initialized from editor light settings
        glm::vec3 sunDir = (glm::length(m_Impl->EditorLight.Direction) > 0.001f)
            ? glm::normalize(m_Impl->EditorLight.Direction)
            : glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
        glm::vec3 sunColor = m_Impl->EditorLight.Color;
        float sunIntensity = m_Impl->EditorLight.Enabled ? m_Impl->EditorLight.Intensity : 0.0f;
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
        m_Impl->Stats.cachedShadowsUsed = 0;

        std::vector<ShadowSpotLightInfo> shadowSpotLights;
        std::vector<ShadowPointLightInfo> shadowPointLights;

        if (scene) {
            scene->PrecomputeRenderTransforms(scene->GetInterpolationAlpha());
            auto& reg = scene->GetRegistry();

            m_Impl->VolumetricFogEnabled = false;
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
                m_Impl->VolumetricFogEnabled = dl.CastLightShafts;
                if (dl.CastLightShafts) {
                    m_Impl->VolumetricFogDensity = dl.LightShaftDensity * 0.015f * std::clamp(dl.LightShaftExposure, 0.05f, 2.0f);
                    m_Impl->VolumetricFogScattering = dl.VolumetricFogScattering;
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

                if (slc.CastShadows) {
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
                    info.shadowSlot = -1;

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

                if (plc.CastShadows) {
                    ShadowPointLightInfo info;
                    info.entityID = static_cast<uint32_t>(e);
                    info.position = pos;
                    info.color = plc.Color;
                    info.intensity = plc.Intensity;
                    info.radius = rad;
                    info.falloff = plc.Falloff;
                    info.shadowSlot = -1;
                    shadowPointLights.push_back(info);
                }
            }

            // Prioritize shadow-casting point lights closest to the camera (AAA standard).
            // All lights that fit in the Dynamic 2D Shadow Atlas (4096x4096 D32) receive dynamic
            // 512 / 256 / 128 tiles with NO hardcoded 4- or 8-light cap.
            std::sort(
                shadowPointLights.begin(),
                shadowPointLights.end(),
                [&](const ShadowPointLightInfo& a, const ShadowPointLightInfo& b) {
                    const glm::vec3 da = a.position - camPos;
                    const glm::vec3 db = b.position - camPos;
                    return glm::dot(da, da) < glm::dot(db, db);
                }
            );
            if (shadowPointLights.size() > MAX_CLUSTERED_POINT_LIGHTS) {
                shadowPointLights.resize(MAX_CLUSTERED_POINT_LIGHTS);
            }

            m_Impl->ShadowSubsystem.PointShadowAtlas.Reset();
            constexpr size_t spotRectBase = MAX_CLUSTERED_POINT_LIGHTS * 6;
            const size_t maxAtlasRects = spotRectBase + MAX_CLUSTERED_SPOT_LIGHTS;
            if (m_Impl->ShadowSubsystem.PointShadowAtlasRects.size() != maxAtlasRects) {
                m_Impl->ShadowSubsystem.PointShadowAtlasRects.assign(maxAtlasRects, glm::vec4(0.0f));
            } else {
                std::fill(m_Impl->ShadowSubsystem.PointShadowAtlasRects.begin(), m_Impl->ShadowSubsystem.PointShadowAtlasRects.end(), glm::vec4(0.0f));
            }
            if (m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.size() != MAX_CLUSTERED_SPOT_LIGHTS) {
                m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices.assign(MAX_CLUSTERED_SPOT_LIGHTS, glm::mat4(1.0f));
            }

            // Distance-sort Spot lights and allocate 1 tile each inside the shared 4096x4096 atlas
            std::sort(
                shadowSpotLights.begin(),
                shadowSpotLights.end(),
                [&](const ShadowSpotLightInfo& a, const ShadowSpotLightInfo& b) {
                    const glm::vec3 da = a.position - camPos;
                    const glm::vec3 db = b.position - camPos;
                    return glm::dot(da, da) < glm::dot(db, db);
                }
            );
            if (shadowSpotLights.size() > MAX_CLUSTERED_SPOT_LIGHTS) {
                shadowSpotLights.resize(MAX_CLUSTERED_SPOT_LIGHTS);
            }
            for (size_t i = 0; i < shadowSpotLights.size(); ++i) {
                auto& sInfo = shadowSpotLights[i];
                sInfo.shadowSlot = (i < MAX_SHADOW_SPOT_LIGHTS) ? static_cast<int32_t>(i) : -1;
                const float distToCam = glm::length(sInfo.position - camPos);
                const uint32_t desiredTileSize = DynamicShadowAtlas::ChooseTileSize(distToCam, sInfo.range);
                DynamicShadowAtlas::TileAllocation alloc = m_Impl->ShadowSubsystem.PointShadowAtlas.AllocateTile(desiredTileSize);
                if (alloc.valid) {
                    sInfo.atlasSpotIndex = static_cast<int32_t>(i);
                    sInfo.atlasTileX = alloc.x;
                    sInfo.atlasTileY = alloc.y;
                    sInfo.atlasTileSize = alloc.size;
                    m_Impl->ShadowSubsystem.PointShadowAtlasRects[spotRectBase + i] = alloc.uvRect;
                    m_Impl->ShadowSubsystem.SpotShadowAtlasMatrices[i] = sInfo.lightSpaceMatrix;
                } else {
                    sInfo.atlasSpotIndex = -1;
                    sInfo.atlasTileSize = 0;
                }
            }

            uint32_t nextAtlasFaceBase = 0;
            for (size_t i = 0; i < shadowPointLights.size(); ++i) {
                auto& info = shadowPointLights[i];
                info.shadowSlot = (i < MAX_SHADOW_POINT_LIGHTS) ? static_cast<int32_t>(i) : -1;
                const glm::vec3& pos = info.position;
                const float distToCam = glm::length(pos - camPos);
                const uint32_t desiredTileSize = DynamicShadowAtlas::ChooseTileSize(distToCam, info.radius);

                DynamicShadowAtlas::TileAllocation faces[6];
                uint32_t actualTileSize = 0;
                if (nextAtlasFaceBase + 6 <= spotRectBase &&
                    m_Impl->ShadowSubsystem.PointShadowAtlas.AllocatePointLight(desiredTileSize, faces, actualTileSize))
                {
                    info.atlasFaceBase = static_cast<int32_t>(nextAtlasFaceBase);
                    info.atlasTileSize = actualTileSize;
                    for (int f = 0; f < 6; ++f) {
                        info.atlasTileX[f] = faces[f].x;
                        info.atlasTileY[f] = faces[f].y;
                        m_Impl->ShadowSubsystem.PointShadowAtlasRects[nextAtlasFaceBase + f] = faces[f].uvRect;
                    }
                    nextAtlasFaceBase += 6;
                } else {
                    info.atlasFaceBase = -1;
                    info.atlasTileSize = 0;
                }

                // D3D12 / Vulkan TextureCubeArray convention uses a left-handed face basis.
                // Using lookAtRH with OpenGL up=(0,-1,0) mirrors Face -Y along Z (casting shadows
                // on the opposite side under point lights) and inverts Y on side faces.
                glm::mat4 pointLightProj = glm::perspectiveLH_ZO(glm::radians(90.0f), 1.0f, 0.1f, info.radius);
                glm::mat4 pointFaceViews[6] = {
                    glm::lookAtLH(pos, pos + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f,  1.0f,  0.0f)), // +X
                    glm::lookAtLH(pos, pos + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f,  1.0f,  0.0f)), // -X
                    glm::lookAtLH(pos, pos + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)), // +Y
                    glm::lookAtLH(pos, pos + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)), // -Y
                    glm::lookAtLH(pos, pos + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f,  1.0f,  0.0f)), // +Z
                    glm::lookAtLH(pos, pos + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f,  1.0f,  0.0f))  // -Z
                };
                for (int f = 0; f < 6; ++f) {
                    info.faceMatrices[f] = pointLightProj * pointFaceViews[f];
                }
            }

            m_Impl->Stats.shadowAtlasUsedCells = m_Impl->ShadowSubsystem.PointShadowAtlas.GetUsedCellCount();
            m_Impl->Stats.shadowAtlasTotalCells = m_Impl->ShadowSubsystem.PointShadowAtlas.GetTotalCellCount();
            m_Impl->Stats.shadowAtlasPointLights = nextAtlasFaceBase / 6;
            uint32_t atlasSpotCount = 0;
            for (const auto& sInfo : shadowSpotLights) {
                if (sInfo.atlasSpotIndex >= 0) ++atlasSpotCount;
            }
            m_Impl->Stats.shadowAtlasSpotLights = atlasSpotCount;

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
                    m_Impl->DayNightStarsVisibility = dnc.StarsVisibility;
                    m_Impl->TimeOfDay = dnc.TimeOfDay;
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
                m_Impl->HasActiveClouds = false;
                for (auto e : cloudsView) {
                    const auto& vcc = cloudsView.get<VolumetricCloudsComponent>(e);
                    if (vcc.Enabled) {
                        m_Impl->HasActiveClouds = true;
                        m_Impl->VolumetricCloudsEnabled = true;
                        m_Impl->CloudCoverage = vcc.CloudCoverage;
                        m_Impl->CloudDensity = vcc.CloudDensity;
                        m_Impl->CloudHeightMin = vcc.CloudHeightMin;
                        m_Impl->CloudHeightMax = vcc.CloudHeightMax;
                        m_Impl->CloudWind = vcc.WindDirection;
                        m_Impl->CloudWindSpeed = vcc.WindSpeed;
                        m_Impl->CloudAbsorption = vcc.Absorption;
                        m_Impl->CloudScattering = vcc.Scattering;
                        m_Impl->CloudAnisotropy = vcc.ScatteringAnisotropy;
                        m_Impl->CloudDetailScale = vcc.DetailScale;
                        m_Impl->CloudDetailStrength = vcc.DetailStrength;
                        m_Impl->CloudRaySteps = vcc.RaySteps;
                        m_Impl->CloudLightSteps = vcc.LightSteps;
                        m_Impl->CloudSilverLining = vcc.SilverLiningIntensity;
                        m_Impl->CloudMultiScattering = vcc.MultiScattering;
                        m_Impl->CloudBaseColor = vcc.BaseColor;
                    }
                    break;
                }
            }

            auto meshletView = reg.view<MeshletComponent>();
            if (!meshletView.empty()) {
                for (auto e : meshletView) {
                    const auto& mc = meshletView.get<MeshletComponent>(e);
                    if (mc.Enabled) {
                        m_Impl->MeshletRenderingEnabled = true;
                        m_Impl->MeshletConeCullingEnabled = mc.EnableConeCulling;
                        m_Impl->MeshletDistanceLODEnabled = mc.EnableDistanceLOD;
                        m_Impl->MeshletHiZCullingEnabled = mc.EnableHiZCulling;
                        m_Impl->MeshletLODDistanceBias = mc.LODDistanceBias;
                        m_Impl->MeshletMaxDrawDistance = mc.MaxDrawDistance;
                    }
                    break;
                }
            }

            auto rtView = reg.view<RayTracingComponent>();
            if (!rtView.empty()) {
                for (auto e : rtView) {
                    const auto& rtc = rtView.get<RayTracingComponent>(e);
                    m_Impl->RayTracingEnabled = rtc.Enabled;
                    m_Impl->RayTracedShadowsEnabled = rtc.EnableShadows;
                    m_Impl->RayTracedReflectionsEnabled = rtc.EnableReflections;
                    m_Impl->RayTracedShadowPenumbraAngle = rtc.ShadowPenumbraAngle;
                    m_Impl->RayTracedShadowSamples = rtc.ShadowSamples;
                    m_Impl->RayTracedReflectionMaxDistance = rtc.ReflectionMaxDistance;
                    m_Impl->RayTracedReflectionRoughnessCutoff = rtc.ReflectionRoughnessCutoff;
                    m_Impl->RayTracedReflectionSamples = rtc.ReflectionSamples;
                    break;
                }
            }
        }

        bool sceneSkyEnabled = scene ? scene->IsSkyEnabled() : true;
        bool hasSkySphere = false;
        bool hasActiveDayNight = false;
        if (scene) {
            hasSkySphere = !scene->GetRegistry().view<SkySphereComponent>().empty();
            auto dncView = scene->GetRegistry().view<DayNightCycleComponent>();
            for (auto e : dncView) {
                if (dncView.get<DayNightCycleComponent>(e).Enabled) {
                    hasActiveDayNight = true;
                    break;
                }
            }
        }
        bool effectiveSkyEnabled = sceneSkyEnabled || hasSkySphere;

        if (!effectiveSkyEnabled) {
            clearColor = nvrhi::Color(0.0f, 0.0f, 0.0f, 1.0f);
            ambientColor = glm::vec3(0.0f);
            skyTint = glm::vec3(0.0f);
            horizonTint = glm::vec3(0.0f);
        } else if (!hasSkySphere && !hasActiveDayNight) {
            // Scale default sky/IBL smoothly with directional light intensity so night scenes
            // (low moonlight intensity) don't get blasted by a pure-white (1,1,1) daytime IBL.
            float skyScale = std::clamp(sunIntensity / 1.5f, 0.0f, 1.0f);
            skyTint = glm::mix(glm::vec3(0.025f, 0.04f, 0.10f), glm::vec3(0.50f, 0.68f, 1.0f), skyScale);
            horizonTint = glm::mix(glm::vec3(0.03f, 0.05f, 0.12f), glm::vec3(0.72f, 0.80f, 0.92f), skyScale);
            ambientColor = glm::mix(glm::vec3(0.025f, 0.035f, 0.07f), glm::vec3(0.30f, 0.34f, 0.42f), skyScale);
            clearColor = nvrhi::Color(
                std::clamp(skyTint.r * 0.25f, 0.0f, 1.0f),
                std::clamp(skyTint.g * 0.25f, 0.0f, 1.0f),
                std::clamp(skyTint.b * 0.30f, 0.0f, 1.0f),
                1.0f
            );
        }

        m_Impl->Stats.rayTracingSupported = IsRayTracingSupported();
        m_Impl->Stats.rayTracedShadowsPass = false;
        m_Impl->Stats.rayTracedReflectionsPass = false;
        m_Impl->Stats.blasCount = static_cast<uint32_t>(m_Impl->BLASCache.size());
        m_Impl->Stats.tlasInstanceCount = 0;
        m_Impl->Stats.tlasRefitted = false;

        viewport->Begin(clearColor);

        auto cl = NVRHIContext::GetCommandList();
        if (!cl) {
            viewport->End();
            return;
        }

        if (dev) {
            for (uint32_t i = 0; i < Impl::kGpuTimerRing; ++i) {
                if (!m_Impl->GpuFrameTimerQueries[i]) {
                    m_Impl->GpuFrameTimerQueries[i] = dev->createTimerQuery();
                    m_Impl->GpuFrameTimerInFlight[i] = false;
                }
            }
        }
        if (m_Impl->GpuFrameTimerQueries[m_Impl->CurrentTimerIdx] && !m_Impl->GpuFrameTimerInFlight[m_Impl->CurrentTimerIdx]) {
            if (dev) dev->resetTimerQuery(m_Impl->GpuFrameTimerQueries[m_Impl->CurrentTimerIdx].Get());
            cl->beginTimerQuery(m_Impl->GpuFrameTimerQueries[m_Impl->CurrentTimerIdx].Get());
        }

        InitDefaultResources(cl);
        if (scene) {
            UpdateClothSimulations(cl, scene.get(), deltaTime);
        }

        glm::vec3 iblSunColor = sunColor * std::clamp(sunIntensity, 0.0f, 2.0f);
        float sunDiff = glm::distance(sunDir, m_Impl->LastIBLSunDir);
        float colDiff = glm::distance(iblSunColor, m_Impl->LastIBLSunColor);
        float ambDiff = glm::distance(ambientColor, m_Impl->LastIBLAmbient);
        if (!m_Impl->IBLTexturesInitialized || sunDiff > 0.01f || colDiff > 0.01f || ambDiff > 0.01f) {
            UpdateDefaultIBLTextures(cl, sunDir, iblSunColor, ambientColor, skyTint, horizonTint);
        }

        if (!viewport->GetFramebuffer()) {
            viewport->End();
            return;
        }

        if (!m_Impl->Pipeline || !(m_Impl->CurrentFramebufferInfo == viewport->GetFramebuffer()->getFramebufferInfo())) {
            if (!InitPipelines(viewport)) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Pipeline initialization failed, skipping draw.");
                viewport->End();
                return;
            }
        }

        // Directional Light Cascaded Shadow Maps (CSM - 4 Cascades)
        float cameraNear = 0.1f;
        m_Impl->ShadowSubsystem.CascadeSplits = ComputeCascadeSplits(cameraNear, m_Impl->ShadowSubsystem.CSMMaxDistance);

        float prevSplit = cameraNear;
        for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
            float splitNear = prevSplit;
            float splitFar = m_Impl->ShadowSubsystem.CascadeSplits[c];
            m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[c] = ComputeCascadeLightSpaceMatrix(view, proj, sunDir, splitNear, splitFar);
            prevSplit = splitFar;
        }
        glm::mat4 lightSpaceMatrix = m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[0];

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

        // Point Light Perspective Cubemap Matrices (6 Faces — D3D12/Vulkan LH cubemap convention)
        glm::mat4 pointLightProj = glm::perspectiveLH_ZO(glm::radians(90.0f), 1.0f, 0.1f, pointRadius);
        glm::mat4 pointFaceViews[6] = {
            glm::lookAtLH(pointPos, pointPos + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f,  1.0f,  0.0f)), // +X
            glm::lookAtLH(pointPos, pointPos + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f,  1.0f,  0.0f)), // -X
            glm::lookAtLH(pointPos, pointPos + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)), // +Y
            glm::lookAtLH(pointPos, pointPos + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)), // -Y
            glm::lookAtLH(pointPos, pointPos + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f,  1.0f,  0.0f)), // +Z
            glm::lookAtLH(pointPos, pointPos + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f,  1.0f,  0.0f))  // -Z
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
            cbData.CascadeLightSpaceMatrices[c] = m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[c];
        }
        cbData.CascadeSplits = m_Impl->ShadowSubsystem.CascadeSplits;
        cbData.CascadeParams = glm::vec4(
            float(CASCADE_COUNT),
            m_Impl->ShadowSubsystem.CSMBlendRange,
            m_Impl->ShadowSubsystem.CSMDebugEnabled ? 1.0f : 0.0f,
            1.0f / float(SHADOW_MAP_RESOLUTION)
        );
        for (uint32_t slot = 0; slot < MAX_SHADOW_SPOT_LIGHTS; ++slot) {
            cbData.SpotLightSpaceMatrices[slot] = (slot < shadowSpotLights.size()) ? shadowSpotLights[slot].lightSpaceMatrix : glm::mat4(1.0f);
        }

        bool rtShadowsActive = m_Impl->RayTracingEnabled && m_Impl->RayTracedShadowsEnabled && m_Impl->TLAS && m_Impl->Stats.rayTracingSupported;
        bool rtReflectionsActive = m_Impl->RayTracingEnabled && m_Impl->RayTracedReflectionsEnabled && m_Impl->TLAS && m_Impl->Stats.rayTracingSupported;
        cbData.RayTracingParams = glm::vec4(
            rtShadowsActive ? 1.0f : 0.0f,
            rtReflectionsActive ? 1.0f : 0.0f,
            m_Impl->RayTracedReflectionMaxDistance,
            float(m_Impl->RayTracedShadowSamples)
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
        cbData.SSAOParams = glm::vec4(m_Impl->SSAORadius, m_Impl->SSAOBias, m_Impl->SSAOIntensity, m_Impl->SSAOEnabled ? 16.0f : 0.0f);

        cbData.Time = m_Impl->TotalTime;
        cbData.DeltaTime = deltaTime;

        if (m_Impl->RenderPath == NVRHIRenderPath::Deferred) {
            bool gbufferOk = CreateGBufferResources(viewport->GetWidth(), viewport->GetHeight());
            bool pipeOk = gbufferOk && InitDeferredPipelines();
            if (!gbufferOk || !pipeOk) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Deferred Shading setup failed, fallback to Forward.");
                m_Impl->RenderPath = NVRHIRenderPath::Forward;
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

        struct GBufferBatchKey {
            const nvrhi::IBuffer* vertexBuffer = nullptr;
            const nvrhi::IBuffer* indexBuffer = nullptr;
            uint32_t startIndexLocation = 0;
            uint32_t indexCount = 0;
            const nvrhi::IGraphicsPipeline* pipeline = nullptr;
            const nvrhi::IBindingSet* bindingSet = nullptr;
            const MaterialAsset* customGraphMat = nullptr;

            bool operator==(const GBufferBatchKey& o) const {
                return vertexBuffer == o.vertexBuffer &&
                       indexBuffer == o.indexBuffer &&
                       startIndexLocation == o.startIndexLocation &&
                       indexCount == o.indexCount &&
                       pipeline == o.pipeline &&
                       bindingSet == o.bindingSet &&
                       customGraphMat == o.customGraphMat;
            }
        };

        struct GBufferBatchKeyHash {
            size_t operator()(const GBufferBatchKey& k) const noexcept {
                size_t h = reinterpret_cast<size_t>(k.vertexBuffer);
                h ^= reinterpret_cast<size_t>(k.indexBuffer) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= static_cast<size_t>(k.startIndexLocation) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= static_cast<size_t>(k.indexCount) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= reinterpret_cast<size_t>(k.pipeline) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= reinterpret_cast<size_t>(k.bindingSet) + 0x9e3779b9u + (h << 6) + (h >> 2);
                h ^= reinterpret_cast<size_t>(k.customGraphMat) + 0x9e3779b9u + (h << 6) + (h >> 2);
                return h;
            }
        };

        FrameVector<GBufferBatchAccumulator> batchAccumulators;
        std::unordered_map<GBufferBatchKey, size_t, GBufferBatchKeyHash> batchLookup;
        batchLookup.reserve(64);
        std::vector<nvrhi::rt::InstanceDesc> rtInstances;
        std::vector<RTInstanceMaterialData> rtMaterials;
        rtInstances.reserve(512);
        rtMaterials.reserve(512);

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
                Ref<Mesh> mesh = mrc.MeshCached ? mrc.MeshCached : m_Impl->DefaultCubeMesh;
                if (!mesh) continue;

                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) {
                    continue;
                }

                const auto& bounds = mesh->GetBounds();
                glm::mat4 modelMat = scene ? scene->GetRenderTransform(e) : tc.GetTransform();
                glm::mat4 invModelMat = glm::inverse(modelMat);
                const uint64_t entityKey = (scene && reg.valid(e) && reg.all_of<IDComponent>(e))
                    ? static_cast<uint64_t>(reg.get<IDComponent>(e).ID)
                    : static_cast<uint64_t>(e);
                auto prevIt = tempCtx.PrevModelMatrices.find(entityKey);
                glm::mat4 prevModelMat = (prevIt != tempCtx.PrevModelMatrices.end() && tempCtx.HasPrevViewProj) ? prevIt->second : modelMat;
                tempCtx.CurrentModelMatrices[entityKey] = modelMat;

                auto slices = CollectMeshDrawSlices(mesh, geom.indexCount);
                for (const auto& slice : slices) {
                    Ref<MaterialAsset> mat = ResolveSubmeshMaterial(mrc, slice.materialIndex);
                    if (mat) {
                        const auto blendMode = mat->GetRenderProxy().Properties.BlendMode;
                        if (blendMode == EBlendMode::Translucent || blendMode == EBlendMode::Additive) {
                            // Rendered after Deferred Lighting in sorted Forward Translucent/Additive pass
                            continue;
                        }
                    }

                    GPUMaterialData matData{};
                    nvrhi::ITexture* albedoTex = m_Impl->DefaultWhiteTexture.Get();
                    nvrhi::ITexture* normalTex = m_Impl->DefaultFlatNormalTexture.Get();
                    nvrhi::ITexture* roughTex = m_Impl->DefaultWhiteTexture.Get();
                    nvrhi::ITexture* metalTex = m_Impl->DefaultWhiteTexture.Get();
                    nvrhi::ITexture* emissiveTex = m_Impl->DefaultBlackTexture.Get();

                    if (mat) {
                        const auto& matProxy = mat->GetRenderProxy();
                        glm::vec4 baseColor = mat->GetColor("BaseColor", glm::vec4(0.0f));
                        if (baseColor == glm::vec4(0.0f)) {
                            baseColor = mat->GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
                        }
                        const float opacity = mat->GetScalar("Opacity", 1.0f);
                        baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
                        matData.BaseColor = baseColor;
                        matData.Roughness = mat->GetScalar("Roughness", 0.5f);
                        matData.Metallic = mat->GetScalar("Metallic", 0.0f);
                        matData.Specular = mat->GetScalar("Specular", 0.5f);
                        matData.EmissionColor = mat->GetVector3("EmissiveColor", glm::vec3(0.0f)) * mat->GetScalar("EmissiveIntensity", 1.0f);
                        matData.ShadingModel = static_cast<float>(matProxy.Properties.ShadingModel);
                        matData.SubsurfaceColor = mat->GetColor("SubsurfaceColor", glm::vec4(1.0f, 0.2f, 0.1f, 1.0f));
                        matData.SubsurfaceParams = glm::vec4(
                            mat->GetScalar("SubsurfaceThickness", 0.5f),
                            mat->GetScalar("SubsurfaceRadius", 1.0f),
                            mat->GetScalar("TransmissionIntensity", 0.8f),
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

                    if (const AssetHandle hAlb = mat->GetTexture("AlbedoMap"); hAlb != 0) {
                        auto texHandle = GetOrCreateTexture(hAlb, cl, true);
                        albedoTex = texHandle ? texHandle.Get() : m_Impl->DefaultWhiteTexture.Get();
                        matData.UseAlbedoMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (const AssetHandle hNorm = mat->GetTexture("NormalMap"); hNorm != 0) {
                        auto texHandle = GetOrCreateTexture(hNorm, cl, false);
                        normalTex = texHandle ? texHandle.Get() : m_Impl->DefaultFlatNormalTexture.Get();
                        matData.UseNormalMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (const AssetHandle hRough = mat->GetTexture("RoughnessMap"); hRough != 0) {
                        auto texHandle = GetOrCreateTexture(hRough, cl, false);
                        roughTex = texHandle ? texHandle.Get() : m_Impl->DefaultWhiteTexture.Get();
                        matData.UseRoughnessMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (const AssetHandle hMetal = mat->GetTexture("MetallicMap"); hMetal != 0) {
                        auto texHandle = GetOrCreateTexture(hMetal, cl, false);
                        metalTex = texHandle ? texHandle.Get() : m_Impl->DefaultWhiteTexture.Get();
                        matData.UseMetallicMap = texHandle ? 1.0f : 0.0f;
                    }
                    if (const AssetHandle hEmiss = mat->GetTexture("EmissiveMap"); hEmiss != 0) {
                        auto texHandle = GetOrCreateTexture(hEmiss, cl, false);
                        emissiveTex = texHandle ? texHandle.Get() : m_Impl->DefaultBlackTexture.Get();
                        matData.UseEmissionMap = texHandle ? 1.0f : 0.0f;
                    }
                    matData.AlphaParams = glm::vec4(
                        (matProxy.Properties.BlendMode == EBlendMode::Masked) ? 1.0f : 0.0f,
                        matProxy.Properties.OpacityMaskClipValue,
                        matProxy.Properties.TwoSided ? 1.0f : 0.0f,
                        mat->GetScalar("WorldAlignedUVScale", mat->GetScalar("TriplanarScale", 0.0f))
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
                        m_Impl->Stats.subsurfaceObjectCount++;
                    }
                } else if (mat) {
                    if (mat->Properties.ShadingModel == EShadingModel::Subsurface) {
                        matData.ShadingModel = 2.0f;
                        m_Impl->Stats.subsurfaceObjectCount++;
                    } else if (mat->Properties.ShadingModel == EShadingModel::TwoSidedFoliage) {
                        matData.ShadingModel = 4.0f;
                        m_Impl->Stats.subsurfaceObjectCount++;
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

                const bool isCustomGraphPipeline = (gbufferPipe != nullptr && gbufferPipe != m_Impl->GBufferPipeline.Get());
                const bool useBindlessForBatch = (m_Impl->GPUDrivenRenderingEnabled && m_Impl->GBufferBindlessEnabled && !isCustomGraphPipeline &&
                                                  m_Impl->BindlessGBufferPipeline && m_Impl->BindlessGBufferBindingSet &&
                                                  NVRHIBindlessHeap::Get().IsInitialized() &&
                                                  NVRHIBindlessHeap::Get().GetDescriptorTable());
                if (useBindlessForBatch) {
                    matData.AlbedoTexID    = GetOrRegisterBindlessTexture(albedoTex,   NVRHIBindlessHeap::SLOT_DEFAULT_WHITE);
                    matData.NormalTexID    = GetOrRegisterBindlessTexture(normalTex,   NVRHIBindlessHeap::SLOT_DEFAULT_NORMAL);
                    matData.RoughnessTexID = GetOrRegisterBindlessTexture(roughTex,    NVRHIBindlessHeap::SLOT_DEFAULT_WHITE);
                    matData.MetallicTexID  = GetOrRegisterBindlessTexture(metalTex,    NVRHIBindlessHeap::SLOT_DEFAULT_WHITE);
                    matData.EmissionTexID  = GetOrRegisterBindlessTexture(emissiveTex, NVRHIBindlessHeap::SLOT_DEFAULT_BLACK);
                }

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

                // Only split batches by MaterialAsset* for custom material-graph pipelines
                // that depend on per-material MaterialCB parameters. Default-pipeline meshes
                // read per-instance PBR data directly from g_MaterialBuffer[input.materialID]
                // and (on D3D12/Vulkan) sample per-instance textures from NVRHIBindlessHeap (space2).
                const MaterialAsset* batchCustomMat = isCustomGraphPipeline ? mat.get() : nullptr;
                nvrhi::IGraphicsPipeline* effectivePipe = useBindlessForBatch ? m_Impl->BindlessGBufferPipeline.Get() : gbufferPipe;
                nvrhi::BindingSetHandle effectiveSet = useBindlessForBatch ? m_Impl->BindlessGBufferBindingSet : gbufferBindingSet;

                const GBufferBatchKey batchKey{
                    geom.vertexBuffer.Get(),
                    geom.indexBuffer.Get(),
                    slice.startIndex,
                    slice.indexCount,
                    effectivePipe,
                    effectiveSet.Get(),
                    batchCustomMat
                };

                size_t targetBatchIdx = 0;
                if (auto it = batchLookup.find(batchKey); it != batchLookup.end()) {
                    targetBatchIdx = it->second;
                } else {
                    GBufferBatchAccumulator newBatch;
                    newBatch.geom = geom;
                    newBatch.startIndexLocation = slice.startIndex;
                    newBatch.indexCount = slice.indexCount;
                    newBatch.pipeline = effectivePipe;
                    newBatch.bindingSet = effectiveSet;
                    newBatch.customGraphMat = isCustomGraphPipeline ? mat : nullptr;
                    targetBatchIdx = batchAccumulators.size();
                    batchAccumulators.push_back(std::move(newBatch));
                    batchLookup.emplace(batchKey, targetBatchIdx);
                }

                batchAccumulators[targetBatchIdx].instances.push_back({ inst, matData });
                }

                // Multi-material per-submesh TLAS instance (1 TLAS instance per entity;
                // InstanceID = base offset into RTInstanceMaterialBuffer, indexed by InstanceID + GeometryIndex())
                // Skip translucent non-RT-shadow meshes (e.g. dynamic skidmark ribbons, decals, VFX) from BLAS/TLAS!
                bool skipRTForMesh = false;
                if (mrc.Material != 0) {
                    if (auto primaryMat = AssetManager::GetMaterial(mrc.Material)) {
                        const auto& props = primaryMat->GetResolvedEffectiveMaterial().Properties;
                        if (props.BlendMode == EBlendMode::Translucent && !props.CastRayTracedShadows) {
                            skipRTForMesh = true;
                        }
                    }
                }
                if (m_Impl->Stats.rayTracingSupported && m_Impl->RayTracingEnabled && !skipRTForMesh) {
                    auto blas = GetOrCreateBLAS(mesh, cl);
                    if (blas) {
                        const uint32_t baseMatOffset = static_cast<uint32_t>(rtMaterials.size());
                        nvrhi::rt::InstanceDesc rtDesc;
                        rtDesc.setBLAS(blas);
                        nvrhi::rt::AffineTransform affine{};
                        ConvertMat4ToAffineTransform(modelMat, affine);
                        rtDesc.setTransform(affine);
                        rtDesc.setInstanceID(baseMatOffset);
                        rtDesc.setInstanceMask(0xFF);
                        rtInstances.push_back(rtDesc);

                        auto extractRTMat = [&](const Ref<MaterialAsset>& subMat) {
                            RTInstanceMaterialData rtMat{};
                            if (subMat) {
                                glm::vec4 baseColor = subMat->GetColor("BaseColor", glm::vec4(0.0f));
                                if (baseColor == glm::vec4(0.0f)) {
                                    baseColor = subMat->GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
                                }
                                rtMat.AlbedoRoughness = glm::vec4(glm::vec3(baseColor), subMat->GetScalar("Roughness", 0.5f));
                                rtMat.EmissiveMetallic = glm::vec4(
                                    subMat->GetVector3("EmissiveColor", glm::vec3(0.0f)) * subMat->GetScalar("EmissiveIntensity", 1.0f),
                                    subMat->GetScalar("Metallic", 0.0f)
                                );
                                if (NVRHIBindlessHeap::Get().IsInitialized()) {
                                    if (const AssetHandle hAlb = subMat->GetTexture("AlbedoMap"); hAlb != 0) {
                                        if (auto t = GetOrCreateTexture(hAlb, cl, true)) {
                                            rtMat.TexInfo.x = static_cast<float>(GetOrRegisterBindlessTexture(t.Get(), NVRHIBindlessHeap::SLOT_DEFAULT_WHITE));
                                            rtMat.TexInfo.z = 1.0f;
                                        }
                                    }
                                    if (const AssetHandle hEm = subMat->GetTexture("EmissiveMap"); hEm != 0) {
                                        if (auto t = GetOrCreateTexture(hEm, cl, false)) {
                                            rtMat.TexInfo.y = static_cast<float>(GetOrRegisterBindlessTexture(t.Get(), NVRHIBindlessHeap::SLOT_DEFAULT_BLACK));
                                            rtMat.TexInfo.w = 1.0f;
                                        }
                                    }
                                }
                            }
                            return rtMat;
                        };

                        uint32_t blasVtxOff = 0, blasIdxOff = 0;
                        const bool hasBlasGeom = GetBLASGeomOffsets(mesh, blasVtxOff, blasIdxOff);
                        bool pushedAny = false;
                        for (const auto& sub : mesh->GetSubmeshes()) {
                            if (sub.IndexCount == 0 || sub.BaseIndex + sub.IndexCount > geom.indexCount) continue;
                            if (sub.BaseVertex >= geom.vertexCount) continue;
                            RTInstanceMaterialData subRtMat = extractRTMat(ResolveSubmeshMaterial(mrc, sub.MaterialIndex));
                            if (hasBlasGeom) {
                                subRtMat.GeomInfo = glm::uvec4(blasVtxOff + sub.BaseVertex, blasIdxOff + sub.BaseIndex, 1u, 0u);
                            }
                            rtMaterials.push_back(subRtMat);
                            pushedAny = true;
                        }
                        if (!pushedAny) {
                            RTInstanceMaterialData subRtMat = extractRTMat(ResolveSubmeshMaterial(mrc, 0));
                            if (hasBlasGeom) {
                                subRtMat.GeomInfo = glm::uvec4(blasVtxOff, blasIdxOff, 1u, 0u);
                            }
                            rtMaterials.push_back(subRtMat);
                        }
                    }
                }
            }

            // ── InstancedStaticMeshComponent (UE5-grade: 1 entity = 1,000+ GPU-driven instances) ──
            struct ISMRTCandidate {
                nvrhi::rt::InstanceDesc Desc;
                float DistSq = 0.0f;
                bool IsEmissive = false;
            };
            // =========================================================================
            // SkeletalMeshComponent + GPU Linear Blend Skinning (g_BoneMatrices)
            // Zero CPU vertex cloning — 1 shared VB per character mesh!
            // =========================================================================
            {
                m_Impl->FrameBoneMatrices.clear();
                m_Impl->EntityBoneSliceMap.clear();
                auto skelView = reg.view<SkeletalMeshComponent, TransformComponent>();
                for (auto e : skelView) {
                    if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                    auto& sm = skelView.get<SkeletalMeshComponent>(e);
                    if (sm.MeshData == 0 && !sm.MeshPath.empty()) {
                        sm.MeshData = AssetManager::ImportAsset(sm.MeshPath);
                    }
                    if (sm.Material == 0 && !sm.MaterialPath.empty()) {
                        sm.Material = AssetManager::ImportAsset(sm.MaterialPath);
                    }
                    if (!sm.MaterialPaths.empty() && sm.Materials.size() < sm.MaterialPaths.size()) {
                        sm.Materials.resize(sm.MaterialPaths.size(), 0);
                        for (size_t mi = 0; mi < sm.MaterialPaths.size(); ++mi) {
                            if (sm.Materials[mi] == 0 && !sm.MaterialPaths[mi].empty()) {
                                sm.Materials[mi] = AssetManager::ImportAsset(sm.MaterialPaths[mi]);
                            }
                        }
                    }
                    if (sm.MeshData == 0) continue;

                    Ref<Mesh> baseMesh = AssetManager::GetMesh(sm.MeshData);
                    if (!baseMesh) continue;
                    const auto& baseVerts = baseMesh->GetVertices();
                    const auto& baseIndices = baseMesh->GetIndices();
                    if (baseVerts.empty() || baseIndices.empty()) continue;

                    Ref<Mesh> renderMesh = baseMesh;
                    const bool meshReady = AssetManager::IsAssetLoaded(sm.MeshData);

                    // Auto-initialize & preview AnimatorComponent only once the real skeletal mesh is loaded
                    // (prevents attaching/reading a skeleton on the shared async placeholder cube mesh).
                    if (meshReady && reg.all_of<AnimatorComponent>(e)) {
                        auto& anim = reg.get<AnimatorComponent>(e);
                        const bool animMissingOrChanged =
                            !anim.RuntimeAnimator ||
                            !anim.RuntimeAnimator->GetSkeleton() ||
                            !anim.RuntimeAnimator->GetCurrentAnimation() ||
                            (!anim.RuntimeAnimator->IsCrossFading() &&
                             !anim.CurrentAnimationPath.empty() &&
                             anim.RuntimeAnimator->GetCurrentAnimation()->FilePath != anim.CurrentAnimationPath &&
                             anim.RuntimeAnimator->GetCurrentAnimation()->FilePath != anim.TargetAnimationPath);
                        if (anim.IsPlaying && animMissingOrChanged && !anim.CurrentAnimationPath.empty()) {
                            Ref<Skeleton> skel = baseMesh->GetSkeleton();
                            if (!skel && !sm.MeshPath.empty()) {
                                skel = Skeleton::ExtractFromFile(sm.MeshPath);
                                if (skel) baseMesh->SetSkeleton(skel);
                            }
                            if (skel) {
                                if (Ref<AnimationClip> clip = AnimationClip::LoadFromFile(anim.CurrentAnimationPath, skel)) {
                                    if (!anim.RuntimeAnimator) {
                                        anim.RuntimeAnimator = CreateRef<Animator>(skel);
                                    } else {
                                        anim.RuntimeAnimator->SetSkeleton(skel);
                                    }
                                    anim.RuntimeAnimator->PlayAnimation(clip, anim.IsLooping);
                                    int firstWeightedVert = -1;
                                    for (size_t vi = 0; vi < baseVerts.size(); ++vi) {
                                        if (baseVerts[vi].BoneIDs[0] >= 0 && baseVerts[vi].BoneWeights[0] > 0.0f) {
                                            firstWeightedVert = static_cast<int>(vi);
                                            break;
                                        }
                                    }
                                    ENG_CORE_INFO("[SkeletalAnim] Started '{}' on '{}' (bones={}, channels={}, dur={:.2f}s, firstWeightedVtx={})",
                                        anim.CurrentAnimationPath, sm.MeshPath, skel->BoneCounter, clip->Channels.size(), clip->GetDurationInSeconds(), firstWeightedVert);
                                } else {
                                    static std::unordered_set<std::string> s_WarnedAnims;
                                    if (s_WarnedAnims.insert(anim.CurrentAnimationPath).second) {
                                        ENG_CORE_WARN("[SkeletalAnim] Failed to load animation clip '{}'", anim.CurrentAnimationPath);
                                    }
                                }
                            } else {
                                static std::unordered_set<std::string> s_WarnedSkels;
                                if (s_WarnedSkels.insert(sm.MeshPath).second) {
                                    ENG_CORE_WARN("[SkeletalAnim] Failed to extract skeleton from '{}'", sm.MeshPath);
                                }
                            }
                        }
                        if (anim.IsPlaying && anim.RuntimeAnimator && !scene && deltaTime > 0.0f) {
                            anim.RuntimeAnimator->UpdateAnimation(deltaTime * anim.PlaybackSpeed);
                        }
                        uint32_t boneSliceOffset = 0u;
                        uint32_t boneSliceCount = 0u;
                        if (anim.RuntimeAnimator && anim.RuntimeAnimator->GetSkeleton() && !anim.RuntimeAnimator->GetFinalBoneMatrices().empty()) {
                            const auto& bones = anim.RuntimeAnimator->GetFinalBoneMatrices();
                            const uint64_t entKey = static_cast<uint64_t>(e);
                            const uint32_t count = static_cast<uint32_t>(std::min<size_t>(bones.size(), 4095u));
                            if (count > 0) {
                                boneSliceOffset = static_cast<uint32_t>(m_Impl->FrameBoneMatrices.size());
                                boneSliceCount = count;
                                m_Impl->FrameBoneMatrices.insert(m_Impl->FrameBoneMatrices.end(), bones.begin(), bones.begin() + count);
                                m_Impl->EntityBoneSliceMap[entKey] = { boneSliceOffset, boneSliceCount };
                            }
                        }
                    }

                    // Compute packed bone slice outside AnimatorComponent scope (0 = static/unskinned)
                    uint32_t packedBoneSlice = 0u;
                    if (auto bIt = m_Impl->EntityBoneSliceMap.find(static_cast<uint64_t>(e)); bIt != m_Impl->EntityBoneSliceMap.end()) {
                        packedBoneSlice = (bIt->second.first & 0xFFFFFu) | ((bIt->second.second & 0xFFFu) << 20);
                    }

                    MeshGeometryGPU geom = GetOrCreateMeshGeometry(renderMesh, cl);
                    if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) continue;

                    const glm::mat4 modelMat = scene ? scene->GetRenderTransform(e) : skelView.get<TransformComponent>(e).GetTransform();
                    const glm::mat4 prevModelMat = skelView.get<TransformComponent>(e).PrevTransform;
                    const auto& bounds = renderMesh->GetBounds();

                    const auto& submeshes = renderMesh->GetSubmeshes();
                    const size_t subCount = submeshes.empty() ? 1 : submeshes.size();
                    for (size_t si = 0; si < subCount; ++si) {
                        const uint32_t subStartIdx = submeshes.empty() ? 0u : submeshes[si].BaseIndex;
                        const uint32_t subIdxCount = submeshes.empty() ? geom.indexCount : submeshes[si].IndexCount;
                        const int32_t subBaseVtx = submeshes.empty() ? 0 : static_cast<int32_t>(submeshes[si].BaseVertex);
                        const uint32_t matSlot = submeshes.empty() ? 0u : submeshes[si].MaterialIndex;
                        if (subIdxCount == 0 || subStartIdx + subIdxCount > geom.indexCount) continue;

                        const AssetHandle matH = sm.GetMaterial(matSlot);
                        Ref<MaterialAsset> mat = (matH != 0) ? AssetManager::GetMaterial(matH) : nullptr;
                        GPUMaterialData matData{};
                        nvrhi::ITexture* albedoTex = m_Impl->DefaultWhiteTexture.Get();
                        nvrhi::ITexture* normalTex = m_Impl->DefaultFlatNormalTexture.Get();
                        nvrhi::ITexture* roughTex = m_Impl->DefaultWhiteTexture.Get();
                        nvrhi::ITexture* metalTex = m_Impl->DefaultWhiteTexture.Get();
                        nvrhi::ITexture* emissiveTex = m_Impl->DefaultBlackTexture.Get();
                        bool isTwoSided = false;
                        if (mat) {
                            const auto& matProxy = mat->GetRenderProxy();
                            glm::vec4 baseColor = mat->GetColor("BaseColor", glm::vec4(0.0f));
                            if (baseColor == glm::vec4(0.0f)) baseColor = mat->GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
                            const float opacity = mat->GetScalar("Opacity", 1.0f);
                            baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
                            matData.BaseColor = baseColor;
                            matData.Roughness = mat->GetScalar("Roughness", 0.5f);
                            matData.Metallic = mat->GetScalar("Metallic", 0.0f);
                            matData.Specular = mat->GetScalar("Specular", 0.5f);
                            matData.EmissionColor = mat->GetVector3("EmissiveColor", glm::vec3(0.0f)) * mat->GetScalar("EmissiveIntensity", 1.0f);
                            matData.ShadingModel = static_cast<float>(matProxy.Properties.ShadingModel);
                            PopulateMaterialDynamicParams(
                                *mat,
                                opacity,
                                matData.EffectParams,
                                matData.AnimationParams,
                                matData.DistortionParams,
                                matData.HitFlashParams
                            );
                            isTwoSided = matProxy.Properties.TwoSided || (matProxy.Properties.BlendMode == EBlendMode::Masked);
                            matData.AlphaParams = glm::vec4(
                                (matProxy.Properties.BlendMode == EBlendMode::Masked) ? 1.0f : 0.0f,
                                matProxy.Properties.OpacityMaskClipValue,
                                isTwoSided ? 1.0f : 0.0f,
                                0.0f
                            );
                            if (AssetHandle hAlb = mat->GetTexture("AlbedoMap"); hAlb != 0) { if (auto t = GetOrCreateTexture(hAlb, cl, true)) { albedoTex = t.Get(); matData.UseAlbedoMap = 1.0f; } }
                            if (AssetHandle hNorm = mat->GetTexture("NormalMap"); hNorm != 0) { if (auto t = GetOrCreateTexture(hNorm, cl, false)) { normalTex = t.Get(); matData.UseNormalMap = 1.0f; } }
                            if (AssetHandle hRough = mat->GetTexture("RoughnessMap"); hRough != 0) { if (auto t = GetOrCreateTexture(hRough, cl, false)) { roughTex = t.Get(); matData.UseRoughnessMap = 1.0f; } }
                            if (AssetHandle hMetal = mat->GetTexture("MetallicMap"); hMetal != 0) { if (auto t = GetOrCreateTexture(hMetal, cl, false)) { metalTex = t.Get(); matData.UseMetallicMap = 1.0f; } }
                            if (AssetHandle hEm = mat->GetTexture("EmissiveMap"); hEm != 0) { if (auto t = GetOrCreateTexture(hEm, cl, false)) { emissiveTex = t.Get(); matData.UseEmissionMap = 1.0f; } }
                        } else {
                            matData.BaseColor = glm::vec4(0.82f, 0.84f, 0.88f, 1.0f);
                            matData.Roughness = 0.55f;
                            matData.AnimationParams = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
                        }

                        // Apply per-entity SkeletalMeshComponent hit-flash across all submeshes (without mutating shared MaterialAssets)
                        float smFlashAmount = 0.0f;
                        if (sm.HitFlashTimer > 0.0f && sm.HitFlashDuration > 1e-5f) {
                            smFlashAmount = sm.HitFlashPeakAmount * (sm.HitFlashTimer / sm.HitFlashDuration);
                        } else if (sm.HitFlashDuration <= 1e-5f && sm.HitFlashPeakAmount > 0.0f) {
                            smFlashAmount = sm.HitFlashPeakAmount;
                        }
                        if (smFlashAmount > matData.HitFlashParams.w) {
                            matData.HitFlashParams = glm::vec4(sm.HitFlashColor, smFlashAmount);
                        }

                        const bool useBindlessForSkel = (m_Impl->GPUDrivenRenderingEnabled && m_Impl->GBufferBindlessEnabled &&
                                                         m_Impl->BindlessGBufferPipeline && m_Impl->BindlessGBufferBindingSet &&
                                                         NVRHIBindlessHeap::Get().IsInitialized() &&
                                                         NVRHIBindlessHeap::Get().GetDescriptorTable());
                        if (useBindlessForSkel) {
                            matData.AlbedoTexID    = GetOrRegisterBindlessTexture(albedoTex,   NVRHIBindlessHeap::SLOT_DEFAULT_WHITE);
                            matData.NormalTexID    = GetOrRegisterBindlessTexture(normalTex,   NVRHIBindlessHeap::SLOT_DEFAULT_NORMAL);
                            matData.RoughnessTexID = GetOrRegisterBindlessTexture(roughTex,    NVRHIBindlessHeap::SLOT_DEFAULT_WHITE);
                            matData.MetallicTexID  = GetOrRegisterBindlessTexture(metalTex,    NVRHIBindlessHeap::SLOT_DEFAULT_WHITE);
                            matData.EmissionTexID  = GetOrRegisterBindlessTexture(emissiveTex, NVRHIBindlessHeap::SLOT_DEFAULT_BLACK);
                        }

                        nvrhi::BindingSetHandle gbufferSet = useBindlessForSkel
                            ? m_Impl->BindlessGBufferBindingSet
                            : GetOrCreateGBufferBindingSet(albedoTex, normalTex, roughTex, metalTex, emissiveTex);
                        if (!gbufferSet) continue;

                        nvrhi::IGraphicsPipeline* targetPipe = useBindlessForSkel
                            ? m_Impl->BindlessGBufferPipeline.Get()
                            : m_Impl->GBufferPipeline.Get();
                        GBufferBatchKey batchKey{
                            geom.vertexBuffer.Get(),
                            geom.indexBuffer.Get(),
                            subStartIdx,
                            subIdxCount,
                            targetPipe,
                            gbufferSet.Get(),
                            nullptr
                        };
                        size_t targetBatchIdx = 0;
                        if (auto batchIt = batchLookup.find(batchKey); batchIt != batchLookup.end()) {
                            targetBatchIdx = batchIt->second;
                        } else {
                            GBufferBatchAccumulator newBatch;
                            newBatch.geom = geom;
                            newBatch.startIndexLocation = subStartIdx;
                            newBatch.indexCount = subIdxCount;
                            newBatch.pipeline = targetPipe;
                            newBatch.bindingSet = gbufferSet;
                            targetBatchIdx = batchAccumulators.size();
                            batchAccumulators.push_back(std::move(newBatch));
                            batchLookup.emplace(batchKey, targetBatchIdx);
                        }

                        GPUDrivenInstanceData inst{};
                        inst.Model = modelMat;
                        inst.InvModel = glm::inverse(modelMat);
                        inst.PrevModel = prevModelMat;
                        inst.BoundingCenterRadius = glm::vec4(bounds.Center, std::max(bounds.Radius, 2.5f));
                        inst.BoundingBoxMin = glm::vec4(bounds.Min, 0.0f);
                        inst.BoundingBoxMax = glm::vec4(bounds.Max, 0.0f);
                        inst.IndexCount = subIdxCount;
                        inst.StartIndexLocation = subStartIdx;
                        inst.BaseVertexLocation = subBaseVtx;
                        inst.Flags = 1;
                        inst.MaterialID = 0;
                        inst.Pad0 = packedBoneSlice;
                        batchAccumulators[targetBatchIdx].instances.push_back({ inst, matData });
                    }
                }
            }

            constexpr size_t kMaxTLASInstances = 4096;
            std::vector<ISMRTCandidate> ismRtCandidates;
            auto ismView = reg.view<InstancedStaticMeshComponent, TransformComponent>();
            for (auto e : ismView) {
                if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
                const auto& ism = ismView.get<InstancedStaticMeshComponent>(e);
                if (ism.MeshData == 0 || ism.Positions.empty()) continue;

                Ref<Mesh> mesh = AssetManager::GetMesh(ism.MeshData);
                if (!mesh) continue;
                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) continue;

                Ref<MaterialAsset> mat = (ism.Material != 0) ? AssetManager::GetMaterial(ism.Material) : nullptr;
                GPUMaterialData matData{};
                nvrhi::ITexture* albedoTex = m_Impl->DefaultWhiteTexture.Get();
                nvrhi::ITexture* normalTex = m_Impl->DefaultFlatNormalTexture.Get();
                nvrhi::ITexture* roughTex = m_Impl->DefaultWhiteTexture.Get();
                nvrhi::ITexture* metalTex = m_Impl->DefaultWhiteTexture.Get();
                nvrhi::ITexture* emissiveTex = m_Impl->DefaultBlackTexture.Get();
                if (mat) {
                    glm::vec4 baseColor = mat->GetColor("BaseColor", glm::vec4(0.0f));
                    if (baseColor == glm::vec4(0.0f)) baseColor = mat->GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
                    matData.BaseColor = baseColor;
                    matData.Roughness = mat->GetScalar("Roughness", 0.5f);
                    matData.Metallic = mat->GetScalar("Metallic", 0.0f);
                    matData.Specular = mat->GetScalar("Specular", 0.5f);
                    matData.EmissionColor = mat->GetVector3("EmissiveColor", glm::vec3(0.0f)) * mat->GetScalar("EmissiveIntensity", 1.0f);
                    matData.ShadingModel = static_cast<float>(mat->GetRenderProxy().Properties.ShadingModel);
                    if (AssetHandle hAlb = mat->GetTexture("AlbedoMap"); hAlb != 0) { if (auto t = GetOrCreateTexture(hAlb, cl, true)) { albedoTex = t.Get(); matData.UseAlbedoMap = 1.0f; } }
                    if (AssetHandle hNorm = mat->GetTexture("NormalMap"); hNorm != 0) { if (auto t = GetOrCreateTexture(hNorm, cl, false)) { normalTex = t.Get(); matData.UseNormalMap = 1.0f; } }
                    if (AssetHandle hRough = mat->GetTexture("RoughnessMap"); hRough != 0) { if (auto t = GetOrCreateTexture(hRough, cl, false)) { roughTex = t.Get(); matData.UseRoughnessMap = 1.0f; } }
                    if (AssetHandle hMetal = mat->GetTexture("MetallicMap"); hMetal != 0) { if (auto t = GetOrCreateTexture(hMetal, cl, false)) { metalTex = t.Get(); matData.UseMetallicMap = 1.0f; } }
                    if (AssetHandle hEm = mat->GetTexture("EmissiveMap"); hEm != 0) { if (auto t = GetOrCreateTexture(hEm, cl, false)) { emissiveTex = t.Get(); matData.UseEmissionMap = 1.0f; } }
                } else {
                    matData.BaseColor = glm::vec4(0.8f, 0.82f, 0.85f, 1.0f);
                    matData.Roughness = 0.5f;
                }

                nvrhi::BindingSetHandle gbufferSet = GetOrCreateGBufferBindingSet(albedoTex, normalTex, roughTex, metalTex, emissiveTex);
                if (!gbufferSet) continue;

                nvrhi::IGraphicsPipeline* targetPipe = m_Impl->GBufferPipeline.Get();
                GBufferBatchKey batchKey{
                    geom.vertexBuffer.Get(),
                    geom.indexBuffer.Get(),
                    0u,
                    geom.indexCount,
                    targetPipe,
                    gbufferSet.Get(),
                    nullptr
                };
                size_t targetBatchIdx = 0;
                if (auto it = batchLookup.find(batchKey); it != batchLookup.end()) {
                    targetBatchIdx = it->second;
                } else {
                    GBufferBatchAccumulator newBatch;
                    newBatch.geom = geom;
                    newBatch.startIndexLocation = 0u;
                    newBatch.indexCount = geom.indexCount;
                    newBatch.pipeline = targetPipe;
                    newBatch.bindingSet = gbufferSet;
                    targetBatchIdx = batchAccumulators.size();
                    batchAccumulators.push_back(std::move(newBatch));
                    batchLookup.emplace(batchKey, targetBatchIdx);
                }

                const glm::mat4 parentWorld = scene ? scene->GetRenderTransform(e) : ismView.get<TransformComponent>(e).GetTransform();
                const auto& bounds = mesh->GetBounds();
                auto& instVec = batchAccumulators[targetBatchIdx].instances;
                const size_t count = ism.Positions.size();
                instVec.reserve(instVec.size() + count);
                nvrhi::rt::IAccelStruct* ismBlas = (m_Impl->Stats.rayTracingSupported && m_Impl->RayTracingEnabled)
                    ? GetOrCreateBLAS(mesh, cl)
                    : nullptr;
                uint32_t ismGeomCount = 0;
                if (ismBlas) {
                    for (const auto& sub : mesh->GetSubmeshes()) {
                        if (sub.IndexCount == 0 || sub.BaseIndex + sub.IndexCount > geom.indexCount) continue;
                        if (sub.BaseVertex >= geom.vertexCount) continue;
                        ismGeomCount++;
                    }
                    if (ismGeomCount == 0) ismGeomCount = 1;
                }
                RTInstanceMaterialData ismRtMat{};
                ismRtMat.AlbedoRoughness = glm::vec4(glm::vec3(matData.BaseColor), matData.Roughness);
                ismRtMat.EmissiveMetallic = glm::vec4(matData.EmissionColor, matData.Metallic);
                if (NVRHIBindlessHeap::Get().IsInitialized()) {
                    if (matData.UseAlbedoMap > 0.5f && albedoTex) {
                        ismRtMat.TexInfo.x = static_cast<float>(GetOrRegisterBindlessTexture(albedoTex, NVRHIBindlessHeap::SLOT_DEFAULT_WHITE));
                        ismRtMat.TexInfo.z = 1.0f;
                    }
                    if (matData.UseEmissionMap > 0.5f && emissiveTex) {
                        ismRtMat.TexInfo.y = static_cast<float>(GetOrRegisterBindlessTexture(emissiveTex, NVRHIBindlessHeap::SLOT_DEFAULT_BLACK));
                        ismRtMat.TexInfo.w = 1.0f;
                    }
                }
                const uint32_t ismBaseMatOffset = ismBlas ? static_cast<uint32_t>(rtMaterials.size()) : 0u;
                const bool ismIsEmissive = (matData.EmissionColor.x > 0.01f || matData.EmissionColor.y > 0.01f || matData.EmissionColor.z > 0.01f);
                if (ismBlas) {
                    uint32_t ismVtxOff = 0, ismIdxOff = 0;
                    const bool hasIsmGeom = GetBLASGeomOffsets(mesh, ismVtxOff, ismIdxOff);
                    if (mesh->GetSubmeshes().empty()) {
                        RTInstanceMaterialData m = ismRtMat;
                        if (hasIsmGeom) m.GeomInfo = glm::uvec4(ismVtxOff, ismIdxOff, 1u, 0u);
                        rtMaterials.push_back(m);
                    } else {
                        for (const auto& sub : mesh->GetSubmeshes()) {
                            if (sub.IndexCount == 0 || sub.BaseIndex + sub.IndexCount > geom.indexCount) continue;
                            if (sub.BaseVertex >= geom.vertexCount) continue;
                            RTInstanceMaterialData m = ismRtMat;
                            if (hasIsmGeom) m.GeomInfo = glm::uvec4(ismVtxOff + sub.BaseVertex, ismIdxOff + sub.BaseIndex, 1u, 0u);
                            rtMaterials.push_back(m);
                        }
                    }
                    ismRtCandidates.reserve(ismRtCandidates.size() + count);
                }
                for (size_t i = 0; i < count; ++i) {
                    const glm::vec3 r = (i < ism.Rotations.size()) ? ism.Rotations[i] : glm::vec3(0.0f);
                    const glm::vec3 s = (i < ism.Scales.size()) ? ism.Scales[i] : glm::vec3(1.0f);
                    TransformComponent instTC;
                    instTC.Translation = ism.Positions[i];
                    instTC.Rotation = r;
                    instTC.Scale = s;
                    glm::mat4 modelMat = parentWorld * instTC.GetTransform();
                    GPUDrivenInstanceData inst{};
                    inst.Model = modelMat;
                    inst.InvModel = glm::inverse(modelMat);
                    inst.PrevModel = modelMat;
                    inst.BoundingCenterRadius = glm::vec4(bounds.Center, bounds.Radius > 0.001f ? bounds.Radius : 1.0f);
                    inst.BoundingBoxMin = glm::vec4(bounds.Min, 0.0f);
                    inst.BoundingBoxMax = glm::vec4(bounds.Max, 0.0f);
                    inst.IndexCount = geom.indexCount;
                    inst.StartIndexLocation = 0u;
                    inst.BaseVertexLocation = 0;
                    inst.Flags = 1;
                    inst.MaterialID = 0;
                    instVec.push_back({ inst, matData });

                    if (ismBlas) {
                        nvrhi::rt::InstanceDesc rtDesc;
                        rtDesc.setBLAS(ismBlas);
                        nvrhi::rt::AffineTransform affine{};
                        ConvertMat4ToAffineTransform(modelMat, affine);
                        rtDesc.setTransform(affine);
                        rtDesc.setInstanceID(ismBaseMatOffset);
                        rtDesc.setInstanceMask(0xFF);

                        const glm::vec3 worldPos = glm::vec3(modelMat[3]);
                        const glm::vec3 delta = worldPos - camPos;
                        const float distSq = glm::dot(delta, delta);
                        ismRtCandidates.push_back({ rtDesc, distSq, ismIsEmissive });
                    }
                }
            }

            // Prioritize emissive + closest-to-camera ISM instances when exceeding TLAS cap
            if (!ismRtCandidates.empty() && rtInstances.size() < kMaxTLASInstances) {
                const size_t remaining = kMaxTLASInstances - rtInstances.size();
                if (ismRtCandidates.size() > remaining) {
                    std::partial_sort(
                        ismRtCandidates.begin(),
                        ismRtCandidates.begin() + static_cast<ptrdiff_t>(remaining),
                        ismRtCandidates.end(),
                        [](const ISMRTCandidate& a, const ISMRTCandidate& b) {
                            if (a.IsEmissive != b.IsEmissive) return a.IsEmissive > b.IsEmissive;
                            return a.DistSq < b.DistSq;
                        }
                    );
                }
                const size_t take = std::min(remaining, ismRtCandidates.size());
                rtInstances.reserve(rtInstances.size() + take);
                for (size_t i = 0; i < take; ++i) {
                    rtInstances.push_back(ismRtCandidates[i].Desc);
                }
            }
        }

        if (!rtInstances.empty()) {
            m_Impl->RTSunDirIntensity = glm::vec4(sunDir, sunIntensity);
            m_Impl->RTSunColor = glm::vec4(sunColor, 1.0f);
            m_Impl->RTAmbientColor = glm::vec4(ambientColor, 1.0f);
            UploadRTGlobalGeometryIfDirty(cl);
            UploadRTInstanceMaterials(cl, rtMaterials);
            if (BuildSceneTLAS(cl, rtInstances) && m_Impl->DDGIEnabled && m_Impl->Stats.rayTracingSupported) {
                if (InitDDGIVolume()) {
                    if (m_Impl->DDGIVolume->SetTLAS(m_Impl->TLAS.Get())) {
                        m_Impl->DDGIVolume->Update(camPos, deltaTime);
                        m_Impl->DDGIVolume->SetLighting(sunDir, sunColor, sunIntensity, ambientColor);
                        NVRHIRenderGraph ddgiGraph;
                        m_Impl->DDGIVolume->RegisterPasses(ddgiGraph);
                        if (ddgiGraph.Compile()) {
                            ddgiGraph.Execute(cl, dev, m_Impl->DDGIVolume->GetStats().CurrentFrameIndex);
                            m_Impl->DDGIVolume->EndFrame();
                        } else {
                            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile DDGI render graph; skipping DDGI update.");
                        }
                    }
                }
            }
        }

        m_Impl->GBufferBatches.clear();
        m_Impl->GBufferBatches.reserve(batchAccumulators.size());
        size_t totalGatheredInstances = 0;
        for (const auto& acc : batchAccumulators) {
            totalGatheredInstances += acc.instances.size();
        }
        FrameVector<GPUDrivenInstanceData> gpuInstances;
        FrameVector<GPUMaterialData> gpuMaterials;
        FrameVector<nvrhi::DrawIndexedIndirectArguments> initialIndirectArgs;
        gpuInstances.reserve(totalGatheredInstances);
        gpuMaterials.reserve(totalGatheredInstances);
        initialIndirectArgs.reserve(batchAccumulators.size());

        for (auto& acc : batchAccumulators) {
            if (acc.instances.empty()) continue;
            GBufferIndirectBatch batch;
            batch.geom = acc.geom;
            batch.startIndexLocation = acc.startIndexLocation;
            batch.indexCount = acc.indexCount;
            batch.pipeline = acc.pipeline;
            batch.bindingSet = acc.bindingSet;
            batch.customGraphMat = acc.customGraphMat.get();
            batch.batchIndex = static_cast<uint32_t>(m_Impl->GBufferBatches.size());
            batch.batchStartOffset = static_cast<uint32_t>(gpuInstances.size());
            batch.maxInstances = static_cast<uint32_t>(acc.instances.size());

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
            batch.instances = std::move(acc.instances);
            m_Impl->GBufferBatches.push_back(std::move(batch));
        }

        uint32_t totalInstances = static_cast<uint32_t>(gpuInstances.size());
        m_Impl->Stats.instances = totalInstances;
        m_Impl->Stats.culledInstances = 0;
        m_Impl->Stats.frustumCulled = 0;
        m_Impl->Stats.hiZCulled = 0;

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

        if (m_Impl->GPUDrivenRenderingEnabled && totalInstances > 0) {
            GPUProfileScope scopeCull("GPU Culling & Hi-Z");
            CreateGPUDrivenResources();
            InitInstanceCullingPipelines();
            CreateHiZResources(HIZ_BASE_WIDTH, HIZ_BASE_HEIGHT);

            if (m_Impl->InstanceCullingPipeline && m_Impl->InstanceBuffer && m_Impl->CulledDrawArgsUAVBuffer && m_Impl->IndirectDrawArgsBuffer && m_Impl->IndirectDrawCountBuffer && m_Impl->CullingCB) {
                cl->writeBuffer(m_Impl->InstanceBuffer.Get(), gpuInstances.data(), totalInstances * sizeof(GPUDrivenInstanceData));
                if (!gpuMaterials.empty() && m_Impl->GPUMaterialBuffer) {
                    cl->writeBuffer(m_Impl->GPUMaterialBuffer.Get(), gpuMaterials.data(), gpuMaterials.size() * sizeof(GPUMaterialData));
                }
                if (!initialIndirectArgs.empty()) {
                    cl->writeBuffer(m_Impl->CulledDrawArgsUAVBuffer.Get(), initialIndirectArgs.data(), initialIndirectArgs.size() * sizeof(nvrhi::DrawIndexedIndirectArguments));
                }

                uint32_t zeroCounts[4] = { 0, 0, 0, 0 };
                cl->writeBuffer(m_Impl->IndirectDrawCountBuffer.Get(), zeroCounts, sizeof(zeroCounts));

                // CPU frustum tracking for zero-stall profiler stats
                uint32_t cpuFrustumCulled = 0;
                if (m_Impl->FrustumCullingEnabled) {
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
                m_Impl->Stats.frustumCulled = cpuFrustumCulled;
                m_Impl->Stats.hiZCulled = 0;
                m_Impl->Stats.culledInstances = cpuFrustumCulled;

                CullingConstantBufferData cullingData{};
                for (int p = 0; p < 6; ++p) cullingData.FrustumPlanes[p] = planes[p];
                cullingData.ViewProj = vp;
                cullingData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : vp;
                cullingData.ViewportSize = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                cullingData.TotalInstances = totalInstances;
                cullingData.HiZEnabled = (m_Impl->HiZOcclusionCullingEnabled && tempCtx.HiZInitialized) ? 1 : 0;
                cullingData.HiZMipLevels = HIZ_MIP_COUNT;
                cullingData.FrustumCullingEnabled = (m_Impl->FrustumCullingEnabled ? 1 : 0) | (m_Impl->ReversedZEnabled ? 2 : 0);
                cl->writeBuffer(m_Impl->CullingCB.Get(), &cullingData, sizeof(cullingData));

                auto dev = NVRHIContext::GetDevice();
                if (!tempCtx.InstanceCullingBindingSet || tempCtx.CachedInstanceBuffer != m_Impl->InstanceBuffer.Get()) {
                    tempCtx.CachedInstanceBuffer = m_Impl->InstanceBuffer.Get();
                    nvrhi::BindingSetDesc setDesc;
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->CullingCB.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_Impl->InstanceBuffer.Get()));
                    for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
                        nvrhi::ITexture* mipTex = tempCtx.HiZMipTextures[i] ? tempCtx.HiZMipTextures[i].Get() : m_Impl->DefaultBlackTexture.Get();
                        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1 + i, mipTex));
                    }
                    setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->HiZPointSampler ? m_Impl->HiZPointSampler.Get() : m_Impl->DefaultSampler.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_Impl->CulledDrawArgsUAVBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_Impl->CompactedDrawArgsBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_Impl->IndirectDrawCountBuffer.Get()));
                    tempCtx.InstanceCullingBindingSet = dev->createBindingSet(setDesc, m_Impl->InstanceCullingBindingLayout.Get());
                }

                if (tempCtx.InstanceCullingBindingSet) {
                    nvrhi::ComputeState cState;
                    cState.setPipeline(m_Impl->InstanceCullingPipeline.Get());
                    cState.addBindingSet(tempCtx.InstanceCullingBindingSet.Get());
                    cl->setComputeState(cState);
                    cl->dispatch((totalInstances + 63) / 64, 1, 1);

                    // Copy culled indirect arguments from UAV buffer into indirect args buffer
                    if (!m_Impl->GBufferBatches.empty()) {
                        cl->copyBuffer(
                            m_Impl->IndirectDrawArgsBuffer.Get(),
                            0,
                            m_Impl->CulledDrawArgsUAVBuffer.Get(),
                            0,
                            m_Impl->GBufferBatches.size() * sizeof(nvrhi::DrawIndexedIndirectArguments)
                        );
                        cl->setBufferState(m_Impl->IndirectDrawArgsBuffer.Get(), nvrhi::ResourceStates::IndirectArgument);
                    }
                }
            }
        }

        // =========================================================================
        // Upload all skeletal characters' bone matrices in ONE single GPU write before Shadow + GBuffer passes
        if (!m_Impl->FrameBoneMatrices.empty()) {
            const uint32_t needed = static_cast<uint32_t>(m_Impl->FrameBoneMatrices.size());
            if (!m_Impl->BoneMatricesBuffer || needed > m_Impl->AllocatedBoneMatrixCapacity) {
                const uint32_t newCap = std::max(needed, std::max(m_Impl->AllocatedBoneMatrixCapacity * 2u, 16384u));
                nvrhi::BufferDesc bDesc;
                bDesc.byteSize = static_cast<size_t>(newCap) * sizeof(glm::mat4);
                bDesc.structStride = sizeof(glm::mat4);
                bDesc.debugName = "NVRHI_GPUBoneMatrices";
                bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                bDesc.keepInitialState = true;
                m_Impl->BoneMatricesBuffer = dev->createBuffer(bDesc);
                m_Impl->AllocatedBoneMatrixCapacity = m_Impl->BoneMatricesBuffer ? newCap : 0u;
                // Rebuild cached binding sets referencing the old buffer handle
                m_Impl->GBufferBindingSetCache.clear();
                m_Impl->BindlessGBufferBindingSet = nullptr;
                m_Impl->ShadowSubsystem.ShadowBindingSet = nullptr;
                m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.clear();
            }
            if (m_Impl->BoneMatricesBuffer) {
                cl->writeBuffer(
                    m_Impl->BoneMatricesBuffer.Get(),
                    m_Impl->FrameBoneMatrices.data(),
                    static_cast<size_t>(needed) * sizeof(glm::mat4),
                    0
                );
            }
        }
        RenderShadowPass(scene, cl, dev, camPos, sunDir, cbData, shadowSpotLights, shadowPointLights);

        // Jitter camera projection if TAA is enabled
        glm::vec2 currentJitter = glm::vec2(0.0f);
        glm::mat4 activeProj = proj;
        if (m_Impl->TAAEnabled) {
            m_Impl->PostProcessingEnabled = true;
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

        if (m_Impl->RenderPath == NVRHIRenderPath::Deferred) {
            bool gbufferOk = CreateGBufferResources(viewport->GetWidth(), viewport->GetHeight());
            bool pipeOk = gbufferOk && InitDeferredPipelines();

            if (!gbufferOk || !pipeOk) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Deferred Shading setup failed, fallback to Forward.");
                m_Impl->RenderPath = NVRHIRenderPath::Forward;
            }
        }

        if (scene) {
            auto ppView = scene->GetRegistry().view<PostProcessVolumeComponent>();
            for (auto e : ppView) {
                const auto& pp = ppView.get<PostProcessVolumeComponent>(e);
                if (pp.Enabled) {
                    m_Impl->PostProcessingEnabled = true;
                    m_Impl->BloomEnabled = pp.BloomEnabled;
                    m_Impl->BloomIntensity = pp.BloomIntensity;
                    m_Impl->BloomThreshold = pp.BloomThreshold;
                    if (pp.OverrideSSR) {
                        m_Impl->SSREnabled = pp.SSREnabled;
                        m_Impl->SSRMaxRoughness = pp.SSRMaxRoughness;
                        m_Impl->SSRIntensity = pp.SSRIntensity;
                        m_Impl->SSRMaxSteps = uint32_t(std::max(1, pp.SSRSteps));
                    }
                    break;
                }
            }
        }

        if (m_Impl->PostProcessingEnabled) {
            bool ppPipeOk = InitPostProcessPipelines();
            bool ppResOk = ppPipeOk && CreatePostProcessResources(viewport->GetWidth(), viewport->GetHeight());
            if (!ppPipeOk || !ppResOk) {
                ENG_CORE_WARN("[NVRHISceneRenderer] Post-Processing setup failed, fallback to direct rendering.");
                m_Impl->PostProcessingEnabled = false;
            }
        }

        // Set RawHDR flag and ReversedZ flag in SceneCB padding:
        // [0]: RawHDR (1.0f when post-processing is enabled, 0.0f otherwise)
        // [1]: ReversedZ (1.0f when Reversed-Z depth is active, 0.0f otherwise)
        cbData.Padding[0] = m_Impl->PostProcessingEnabled ? 1.0f : 0.0f;
        cbData.Padding[1] = m_Impl->ReversedZEnabled ? 1.0f : 0.0f;
        if (m_Impl->SceneCB) {
            cl->writeBuffer(m_Impl->SceneCB.Get(), &cbData, sizeof(cbData));
        }

        nvrhi::IFramebuffer* targetFb = (m_Impl->PostProcessingEnabled && m_Impl->HDRSceneFramebuffer) ? m_Impl->HDRSceneFramebuffer.Get() : viewport->GetFramebuffer();
        if (m_Impl->PostProcessingEnabled && m_Impl->HDRSceneColorTexture) {
            cl->clearTextureFloat(m_Impl->HDRSceneColorTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            if (m_Impl->HDRSceneDepthTexture && m_Impl->RenderPath == NVRHIRenderPath::Forward) {
                cl->clearDepthStencilTexture(m_Impl->HDRSceneDepthTexture.Get(), nvrhi::AllSubresources, true, m_Impl->ReversedZEnabled ? 0.0f : 1.0f, false, 0);
            }
        }

        if (m_Impl->RenderPath == NVRHIRenderPath::Deferred) {
            auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();

            // =========================================================================
            // Deferred Pass 2: G-Buffer MRT Geometry Pass
            // =========================================================================
            GPUProfileScope scopeGBuffer("GBuffer Pass");

            // Explicitly transition G-Buffer render targets and depth to write states
            if (m_Impl->GBufferAlbedo) cl->setTextureState(m_Impl->GBufferAlbedo.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_Impl->GBufferNormal) cl->setTextureState(m_Impl->GBufferNormal.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_Impl->GBufferMaterial) cl->setTextureState(m_Impl->GBufferMaterial.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_Impl->GBufferVelocity) cl->setTextureState(m_Impl->GBufferVelocity.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
            if (m_Impl->GBufferDepth) cl->setTextureState(m_Impl->GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthWrite);
            cl->commitBarriers();

            if (m_Impl->GBufferAlbedo) cl->clearTextureFloat(m_Impl->GBufferAlbedo.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            if (m_Impl->GBufferNormal) cl->clearTextureFloat(m_Impl->GBufferNormal.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            if (m_Impl->GBufferMaterial) cl->clearTextureFloat(m_Impl->GBufferMaterial.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            if (m_Impl->GBufferVelocity) {
                cl->clearTextureFloat(m_Impl->GBufferVelocity.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
            }
            if (m_Impl->GBufferDepth) cl->clearDepthStencilTexture(m_Impl->GBufferDepth.Get(), nvrhi::AllSubresources, true, m_Impl->ReversedZEnabled ? 0.0f : 1.0f, false, 0);

            if (m_Impl->GPUDrivenRenderingEnabled && !m_Impl->GBufferBatches.empty()) {
                nvrhi::GraphicsState baseState;
                baseState.setFramebuffer(m_Impl->GBufferFramebuffer.Get());
                baseState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(static_cast<float>(m_Impl->GBufferWidth), static_cast<float>(m_Impl->GBufferHeight))
                ));
                baseState.setIndirectParams(m_Impl->IndirectDrawArgsBuffer.Get());

                for (const auto& batch : m_Impl->GBufferBatches) {
                    ObjectConstantBufferData batchObjCB{};
                    batchObjCB.BatchStartOffset = batch.batchStartOffset;
                    batchObjCB.UseGPUInstancing = 1;
                    cl->writeBuffer(m_Impl->ObjectCB.Get(), &batchObjCB, sizeof(batchObjCB));

                    if (batch.customGraphMat) {
                        const auto& proxy = batch.customGraphMat->GetRenderProxy();
                        if (proxy.ParameterLayout.TotalSize > 0 && !proxy.ParameterBuffer.empty()) {
                            cl->writeBuffer(m_Impl->MaterialCB.Get(), proxy.ParameterBuffer.data(), std::min<size_t>(proxy.ParameterBuffer.size(), 4096uz));
                        } else {
                            MaterialConstantBufferData dummyMatCB{};
                            cl->writeBuffer(m_Impl->MaterialCB.Get(), &dummyMatCB, sizeof(dummyMatCB));
                        }
                    } else {
                        MaterialConstantBufferData dummyMatCB{};
                        cl->writeBuffer(m_Impl->MaterialCB.Get(), &dummyMatCB, sizeof(dummyMatCB));
                    }

                    nvrhi::GraphicsState state = baseState;
                    state.setPipeline(batch.pipeline ? batch.pipeline : m_Impl->GBufferPipeline.Get());
                    state.addBindingSet(batch.bindingSet);
                    if (m_Impl->GBufferBindlessEnabled && batch.pipeline == m_Impl->BindlessGBufferPipeline.Get() && NVRHIBindlessHeap::Get().GetDescriptorTable()) {
                        state.addBindingSet(NVRHIBindlessHeap::Get().GetDescriptorTable());
                    }
                    state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(batch.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                    state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(batch.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                    cl->setGraphicsState(state);
                    cl->drawIndexedIndirect(batch.batchIndex * sizeof(nvrhi::DrawIndexedIndirectArguments), 1);

                    m_Impl->Stats.drawCalls++;
                    uint32_t batchIndexCount = batch.indexCount > 0 ? batch.indexCount : batch.geom.indexCount;
                    m_Impl->Stats.triangles += (batchIndexCount / 3) * batch.maxInstances;
                }
            } else if (!m_Impl->GBufferBatches.empty()) {
                // Non-GPU-Driven Direct CPU Draw Loop (UseGPUInstancing = 0)
                for (const auto& batch : m_Impl->GBufferBatches) {
                    for (const auto& instItem : batch.instances) {
                        // CPU Frustum Culling when GPU culling is disabled
                        if (m_Impl->FrustumCullingEnabled) {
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
                                m_Impl->Stats.culledInstances++;
                                m_Impl->Stats.frustumCulled++;
                                continue;
                            }
                        }

                        ObjectConstantBufferData objCB{};
                        objCB.Model = instItem.inst.Model;
                        objCB.InvModel = instItem.inst.InvModel;
                        objCB.PrevModel = instItem.inst.PrevModel;
                        objCB.BatchStartOffset = 0;
                        objCB.UseGPUInstancing = 0;
                        cl->writeBuffer(m_Impl->ObjectCB.Get(), &objCB, sizeof(objCB));

                        if (batch.customGraphMat) {
                            const auto& proxy = batch.customGraphMat->GetRenderProxy();
                            if (proxy.ParameterLayout.TotalSize > 0 && !proxy.ParameterBuffer.empty()) {
                                cl->writeBuffer(m_Impl->MaterialCB.Get(), proxy.ParameterBuffer.data(), std::min<size_t>(proxy.ParameterBuffer.size(), 4096uz));
                            } else {
                                MaterialConstantBufferData dummyMatCB{};
                                cl->writeBuffer(m_Impl->MaterialCB.Get(), &dummyMatCB, sizeof(dummyMatCB));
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
                            cl->writeBuffer(m_Impl->MaterialCB.Get(), &matCB, sizeof(matCB));
                        }

                        nvrhi::GraphicsState state;
                        state.setPipeline(batch.pipeline ? batch.pipeline : m_Impl->GBufferPipeline.Get());
                        state.setFramebuffer(m_Impl->GBufferFramebuffer.Get());
                        state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(m_Impl->GBufferWidth), float(m_Impl->GBufferHeight))
                        ));
                        state.addBindingSet(batch.bindingSet);
                        if (m_Impl->GBufferBindlessEnabled && batch.pipeline == m_Impl->BindlessGBufferPipeline.Get() && NVRHIBindlessHeap::Get().GetDescriptorTable()) {
                            state.addBindingSet(NVRHIBindlessHeap::Get().GetDescriptorTable());
                        }
                        state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(batch.geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                        state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(batch.geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                        cl->setGraphicsState(state);

                        nvrhi::DrawArguments args;
                        uint32_t drawIndexCount = batch.indexCount > 0 ? batch.indexCount : batch.geom.indexCount;
                        args.setVertexCount(drawIndexCount);
                        args.setStartIndexLocation(batch.startIndexLocation);
                        args.setInstanceCount(1);
                        cl->drawIndexed(args);

                        m_Impl->Stats.drawCalls++;
                        m_Impl->Stats.triangles += drawIndexCount / 3;
                    }
                }
            }

            // Transition depth to ShaderResource for reading in Decals, Hi-Z, SSAO, SSR, Lighting
            if (m_Impl->GBufferDepth) {
                cl->setTextureState(m_Impl->GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            // =========================================================================
            // Deferred Pass 2.5: Deferred Decals Pass (Screen-Space Projected Box Decals)
            // =========================================================================
            if (m_Impl->DeferredDecalsEnabled) {
                GPUProfileScope scopeDecals("Deferred Decals");
                RenderDeferredDecals(cl, scene, view, proj, camPos);
            }

            // Batch transition GBuffer color attachments to ShaderResource for read passes
            if (m_Impl->GBufferAlbedo) cl->setTextureState(m_Impl->GBufferAlbedo.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            if (m_Impl->GBufferNormal) cl->setTextureState(m_Impl->GBufferNormal.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            if (m_Impl->GBufferMaterial) cl->setTextureState(m_Impl->GBufferMaterial.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            if (m_Impl->GBufferVelocity) cl->setTextureState(m_Impl->GBufferVelocity.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->commitBarriers();

            // Update Hi-Z Depth Pyramid from G-Buffer Depth
            if (m_Impl->HiZOcclusionCullingEnabled && m_Impl->GBufferDepth) {
                GenerateHiZPyramid(cl, m_Impl->GBufferDepth.Get());
            }

            // =========================================================================
            // Deferred Pass 2.8: Hardware Ray Traced Shadows (DXR 1.1 / Vulkan RT)
            // =========================================================================
            if (m_Impl->RayTracingEnabled && m_Impl->RayTracedShadowsEnabled && m_Impl->TLAS && m_Impl->Stats.rayTracingSupported) {
                GPUProfileScope scopeRTShadows("Ray Traced Shadows");
                DispatchRayTracedShadows(
                    cl, view, proj, -sunDir,
                    m_Impl->RayTracedShadowPenumbraAngle,
                    m_Impl->RayTracedShadowSamples,
                    viewport->GetWidth(),
                    viewport->GetHeight()
                );
            }

            // =========================================================================
            // Deferred Pass 3: SSAO & SSAO Blur Passes
            // =========================================================================
            if (m_Impl->SSAOEnabled && m_Impl->SSAOPipeline && m_Impl->SSAOBlurPipeline) {
                nvrhi::ITexture* curSSAODepth = m_Impl->GBufferDepth.Get();
                nvrhi::ITexture* curSSAONormal = m_Impl->GBufferNormal.Get();
                const bool ssaoDepthChanged = (m_Impl->CurrentSSAODepthTex != curSSAODepth);
                const bool ssaoNormalChanged = (m_Impl->CurrentSSAONormalTex != curSSAONormal);

                if (!m_Impl->SSAOBindingSet || ssaoDepthChanged || ssaoNormalChanged) {
                    m_Impl->CurrentSSAODepthTex = curSSAODepth;
                    m_Impl->CurrentSSAONormalTex = curSSAONormal;
                    nvrhi::BindingSetDesc ssaoSetDesc;
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, curSSAODepth ? curSSAODepth : m_Impl->DefaultWhiteTexture.Get()));
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, curSSAONormal ? curSSAONormal : m_Impl->DefaultWhiteTexture.Get()));
                    ssaoSetDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                    m_Impl->SSAOBindingSet = dev->createBindingSet(ssaoSetDesc, m_Impl->SSAOBindingLayout.Get());
                }

                if (m_Impl->SSAOBindingSet && m_Impl->SSAOFramebuffer) {
                    nvrhi::GraphicsState ssaoState;
                    ssaoState.setPipeline(m_Impl->SSAOPipeline.Get());
                    ssaoState.setFramebuffer(m_Impl->SSAOFramebuffer.Get());
                    ssaoState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(m_Impl->GBufferWidth), float(m_Impl->GBufferHeight))
                    ));
                    ssaoState.addBindingSet(m_Impl->SSAOBindingSet.Get());
                    cl->setGraphicsState(ssaoState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Impl->Stats.drawCalls++;
                }

                if (!m_Impl->SSAOBlurBindingSet || ssaoDepthChanged) {
                    nvrhi::BindingSetDesc blurSetDesc;
                    blurSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
                    blurSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->SSAOTexture.Get()));
                    blurSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, curSSAODepth ? curSSAODepth : m_Impl->DefaultWhiteTexture.Get()));
                    blurSetDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                    m_Impl->SSAOBlurBindingSet = dev->createBindingSet(blurSetDesc, m_Impl->SSAOBlurBindingLayout.Get());
                }

                if (m_Impl->SSAOBlurBindingSet && m_Impl->SSAOBlurredFramebuffer) {
                    nvrhi::GraphicsState blurState;
                    blurState.setPipeline(m_Impl->SSAOBlurPipeline.Get());
                    blurState.setFramebuffer(m_Impl->SSAOBlurredFramebuffer.Get());
                    blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(m_Impl->GBufferWidth), float(m_Impl->GBufferHeight))
                    ));
                    blurState.addBindingSet(m_Impl->SSAOBlurBindingSet.Get());
                    cl->setGraphicsState(blurState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Impl->Stats.drawCalls++;
                }
            } else if (m_Impl->SSAOBlurredTexture) {
                cl->clearTextureFloat(m_Impl->SSAOBlurredTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(1.0f, 1.0f, 1.0f, 1.0f));
            }

            // =========================================================================
            // Deferred Pass 4: Clustered Light Culling (Compute Shader) & Lighting Pass
            // =========================================================================
            GPUProfileScope scopeLight("Clustered Lighting");
            LightArrayConstantBufferData lightArrayData{};
            lightArrayData.PointLightCount = 0;
            lightArrayData.SpotLightCount = 0;

            FrameVector<GPUPointLight> allPointLights;
            allPointLights.reserve(128);
            FrameVector<GPUSpotLight> allSpotLights;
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
                    float atlasFaceBase = -1.0f;
                    if (plc.CastShadows) {
                        for (size_t s = 0; s < shadowPointLights.size(); ++s) {
                            if (shadowPointLights[s].entityID == static_cast<uint32_t>(e)) {
                                atlasFaceBase = float(shadowPointLights[s].atlasFaceBase);
                                break;
                            }
                        }
                    }
                    pl.Params = glm::vec4(plc.Falloff, plc.CastShadows ? 1.0f : 0.0f, atlasFaceBase, 0.02f);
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
                    float atlasSpotIdx = -1.0f;
                    if (slc.CastShadows) {
                        for (size_t s = 0; s < shadowSpotLights.size(); ++s) {
                            if (shadowSpotLights[s].entityID == static_cast<uint32_t>(e)) {
                                atlasSpotIdx = float(shadowSpotLights[s].atlasSpotIndex);
                                break;
                            }
                        }
                    }
                    sl.Params = glm::vec4(inner, outer, slc.CastShadows ? 1.0f : 0.0f, atlasSpotIdx);
                    allSpotLights.push_back(sl);

                    if (lightArrayData.SpotLightCount < 64) {
                        lightArrayData.SpotLights[lightArrayData.SpotLightCount++] = sl;
                    }
                }
            }

            if (m_Impl->LightArrayCB) {
                cl->writeBuffer(m_Impl->LightArrayCB.Get(), &lightArrayData, sizeof(lightArrayData));
            }

            // Upload to clustered buffers (clamped to GPU buffer capacity)
            const size_t pointCount = std::min<size_t>(allPointLights.size(), MAX_CLUSTERED_POINT_LIGHTS);
            if (m_Impl->ClusteredPointLightsBuffer && pointCount > 0) {
                cl->writeBuffer(m_Impl->ClusteredPointLightsBuffer.Get(), allPointLights.data(), pointCount * sizeof(GPUPointLight));
            }
            const size_t spotCount = std::min<size_t>(allSpotLights.size(), MAX_CLUSTERED_SPOT_LIGHTS);
            if (m_Impl->ClusteredSpotLightsBuffer && spotCount > 0) {
                cl->writeBuffer(m_Impl->ClusteredSpotLightsBuffer.Get(), allSpotLights.data(), spotCount * sizeof(GPUSpotLight));
            }
            if (m_Impl->ClusterIndexAtomicBuffer) {
                static constexpr std::array<uint32_t, 4> kZeroAtomics{ 0u, 0u, 0u, 0u };
                cl->writeBuffer(m_Impl->ClusterIndexAtomicBuffer.Get(), kZeroAtomics.data(), kZeroAtomics.size() * sizeof(uint32_t));
            }

            if (m_Impl->ClusterCB) {
                ClusterConstantBufferData clusterCBData{};
                clusterCBData.View = view;
                clusterCBData.InvProj = glm::inverse(proj);
                const float gbW = static_cast<float>(std::max(m_Impl->GBufferWidth, 1u));
                const float gbH = static_cast<float>(std::max(m_Impl->GBufferHeight, 1u));
                clusterCBData.ScreenDim = glm::vec4(gbW, gbH, 1.0f / gbW, 1.0f / gbH);
                const float zNear = 0.1f;
                const float zFar = 1000.0f;
                clusterCBData.DepthParams = glm::vec4(zNear, zFar, std::log(zFar / zNear), 1.0f / std::log(zFar / zNear));
                clusterCBData.PointLightCount = static_cast<uint32_t>(pointCount);
                clusterCBData.SpotLightCount = static_cast<uint32_t>(spotCount);
                m_Impl->LastPointLightCount = static_cast<uint32_t>(pointCount);
                m_Impl->LastSpotLightCount = static_cast<uint32_t>(spotCount);
                clusterCBData.GridX = CLUSTER_GRID_X;
                clusterCBData.GridY = CLUSTER_GRID_Y;
                clusterCBData.GridZ = CLUSTER_GRID_Z;
                clusterCBData.MaxLightsPerCluster = 64;
                const bool hasLocalLights = (pointCount > 0 || spotCount > 0);
                clusterCBData.UseClusteredCulling = (m_Impl->ClusteredCullingEnabled && hasLocalLights) ? 1 : 0;
                cl->writeBuffer(m_Impl->ClusterCB.Get(), &clusterCBData, sizeof(clusterCBData));
            }

            // Dispatch Clustered Light Culling Compute Shader only when local lights exist
            // Explicit CopyDest -> UnorderedAccess -> ShaderResource barriers eliminate
            // D3D12 race conditions that caused flashing 16x9 rectangular light tiles!
            if (m_Impl->ClusteredCullingEnabled && (pointCount > 0 || spotCount > 0) && m_Impl->ClusterCullingPipeline && m_Impl->ClusterCullingBindingSet) {
                cl->setBufferState(m_Impl->ClusterIndexAtomicBuffer.Get(), nvrhi::ResourceStates::UnorderedAccess);
                cl->setBufferState(m_Impl->ClusterGridBuffer.Get(), nvrhi::ResourceStates::UnorderedAccess);
                cl->setBufferState(m_Impl->ClusterIndexListBuffer.Get(), nvrhi::ResourceStates::UnorderedAccess);
                cl->commitBarriers();

                nvrhi::ComputeState cState;
                cState.setPipeline(m_Impl->ClusterCullingPipeline.Get());
                cState.addBindingSet(m_Impl->ClusterCullingBindingSet.Get());
                cl->setComputeState(cState);
                cl->dispatch(1, 1, CLUSTER_GRID_Z);

                cl->setBufferState(m_Impl->ClusterGridBuffer.Get(), nvrhi::ResourceStates::ShaderResource);
                cl->setBufferState(m_Impl->ClusterIndexListBuffer.Get(), nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            nvrhi::IFramebuffer* lightingFb = targetFb;
            const auto qualityLevel = ScalabilityManager::Get().GetQualityLevel();
            const bool allowHighQualityScreenSpace = (qualityLevel >= EQualityLevel::High);
            bool rtReflectionsActive = m_Impl->RayTracingEnabled && m_Impl->RayTracedReflectionsEnabled && m_Impl->TLAS && m_Impl->Stats.rayTracingSupported;
            bool useScreenSpaceEffects = (allowHighQualityScreenSpace && (m_Impl->SSREnabled || m_Impl->SSGIEnabled)) || rtReflectionsActive;
            if (useScreenSpaceEffects) {
                bool combPipeOk = InitSSRCombinePipelines();
                bool combResOk = combPipeOk && CreateSSRCombineResources(viewport->GetWidth(), viewport->GetHeight(), targetFb);
                if (combResOk && m_Impl->DeferredLitFramebuffer) {
                    lightingFb = m_Impl->DeferredLitFramebuffer.Get();
                    cl->clearTextureFloat(m_Impl->DeferredLitTexture.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
                } else {
                    useScreenSpaceEffects = false;
                }
            }

            if (!m_Impl->DeferredLightingPipeline || !(m_Impl->CurrentDeferredFbInfo == lightingFb->getFramebufferInfo())) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(nullptr);
                pipeDesc.setVertexShader(m_Impl->FullscreenVS.Get());
                pipeDesc.setPixelShader(m_Impl->DeferredLighting_PS.Get());
                pipeDesc.addBindingLayout(m_Impl->DeferredLightingBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullNone();
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);
                pipeDesc.setRenderState(rs);

                m_Impl->CurrentDeferredFbInfo = lightingFb->getFramebufferInfo();
                m_Impl->DeferredLightingPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    pipeDesc,
                    m_Impl->CurrentDeferredFbInfo,
                    0x4445464DULL
                );
            }

            nvrhi::ITexture* irradianceTex = m_Impl->CurrentBoundIrradiance ? m_Impl->CurrentBoundIrradiance : m_Impl->IrradianceTexture.Get();
            nvrhi::ITexture* prefilterTex = m_Impl->CurrentBoundPrefilter ? m_Impl->CurrentBoundPrefilter : m_Impl->PrefilterEnvTexture.Get();
            nvrhi::ITexture* brdfLutTex = m_Impl->BRDFLutTexture.Get();

            nvrhi::ITexture* curGBAlbedo = m_Impl->GBufferAlbedo.Get();
            nvrhi::ITexture* curGBNormal = m_Impl->GBufferNormal.Get();
            nvrhi::ITexture* curGBMat = m_Impl->GBufferMaterial.Get();
            nvrhi::ITexture* curGBDepth = m_Impl->GBufferDepth.Get();
            nvrhi::ITexture* curSSAO = m_Impl->SSAOBlurredTexture ? m_Impl->SSAOBlurredTexture.Get() : m_Impl->DefaultWhiteTexture.Get();
            nvrhi::ITexture* curShadow = m_Impl->ShadowSubsystem.ShadowDepthTexture ? m_Impl->ShadowSubsystem.ShadowDepthTexture.Get() : (m_Impl->ShadowSubsystem.DefaultShadowTextureArray ? m_Impl->ShadowSubsystem.DefaultShadowTextureArray.Get() : m_Impl->DefaultWhiteTexture.Get());
            nvrhi::ITexture* curSpotShadow = m_Impl->ShadowSubsystem.PointShadowAtlasTexture ? m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get() : m_Impl->DefaultWhiteTexture.Get();
            nvrhi::ITexture* curPointShadow = m_Impl->ShadowSubsystem.PointShadowAtlasTexture ? m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get() : m_Impl->DefaultWhiteTexture.Get();
            nvrhi::ITexture* curRTShadow = (rtShadowsActive && m_Impl->RayTracedShadowMaskTexture) ? m_Impl->RayTracedShadowMaskTexture.Get() : m_Impl->DefaultWhiteTexture.Get();

            auto* vsm = m_Impl->ShadowSubsystem.VirtualShadowMapInstance.get();
            const bool vsmReady = (vsm != nullptr && vsm->IsInitialized() &&
                vsm->GetConstantBuffer() != nullptr &&
                vsm->GetPageTableBuffer() != nullptr &&
                vsm->GetPhysicalDepthTexture() != nullptr);

            if (!m_Impl->DeferredLightingBindingSet ||
                m_Impl->CurrentDeferredLightingDepthTex != curGBDepth ||
                m_Impl->CurrentDeferredLightingAlbedoTex != curGBAlbedo ||
                m_Impl->CurrentDeferredLightingNormalTex != curGBNormal ||
                m_Impl->CurrentDeferredLightingMatTex != curGBMat ||
                m_Impl->CurrentDeferredLightingSSAOTex != curSSAO ||
                m_Impl->CurrentDeferredLightingShadowTex != curShadow ||
                m_Impl->CurrentDeferredLightingSpotShadowTex != curSpotShadow ||
                m_Impl->CurrentDeferredLightingPointShadowTex != curPointShadow ||
                m_Impl->CurrentDeferredLightingRTShadowTex != curRTShadow ||
                m_Impl->CurrentDeferredLightingIrradianceTex != irradianceTex ||
                m_Impl->CurrentDeferredLightingPrefilterTex != prefilterTex ||
                m_Impl->CurrentDeferredLightingBRDFLutTex != brdfLutTex ||
                m_Impl->CurrentDeferredLightingVSMReady != vsmReady)
            {
                nvrhi::IBuffer* vsmCB = vsmReady ? vsm->GetConstantBuffer() : nullptr;
                nvrhi::IBuffer* vsmPageTable = vsmReady ? vsm->GetPageTableBuffer() : nullptr;
                nvrhi::ITexture* vsmPhysicalTex = vsmReady ? vsm->GetPhysicalDepthTexture() : m_Impl->ShadowSubsystem.DefaultShadowTextureArray.Get();

                if (!vsmReady) {
                    if (!m_Impl->ShadowSubsystem.FallbackVSMConstantBuffer) {
                        nvrhi::BufferDesc cbDesc;
                        cbDesc.byteSize = sizeof(VSMConstantBufferData);
                        cbDesc.isConstantBuffer = true;
                        cbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
                        cbDesc.keepInitialState = true;
                        cbDesc.debugName = "NVRHI_FallbackVSMConstantBuffer";
                        m_Impl->ShadowSubsystem.FallbackVSMConstantBuffer = dev->createBuffer(cbDesc);
                        if (m_Impl->ShadowSubsystem.FallbackVSMConstantBuffer) {
                            VSMConstantBufferData zeroVsmCB{};
                            cl->writeBuffer(m_Impl->ShadowSubsystem.FallbackVSMConstantBuffer.Get(), &zeroVsmCB, sizeof(zeroVsmCB));
                        }
                    }
                    if (!m_Impl->ShadowSubsystem.FallbackVSMPageTableBuffer) {
                        nvrhi::BufferDesc ptDesc;
                        ptDesc.byteSize = sizeof(uint32_t);
                        ptDesc.structStride = sizeof(uint32_t);
                        ptDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                        ptDesc.keepInitialState = true;
                        ptDesc.debugName = "NVRHI_FallbackVSMPageTableBuffer";
                        m_Impl->ShadowSubsystem.FallbackVSMPageTableBuffer = dev->createBuffer(ptDesc);
                        if (m_Impl->ShadowSubsystem.FallbackVSMPageTableBuffer) {
                            const uint32_t unallocatedEntry = 0xFFFFu;
                            cl->writeBuffer(m_Impl->ShadowSubsystem.FallbackVSMPageTableBuffer.Get(), &unallocatedEntry, sizeof(unallocatedEntry));
                        }
                    }
                    vsmCB = m_Impl->ShadowSubsystem.FallbackVSMConstantBuffer.Get();
                    vsmPageTable = m_Impl->ShadowSubsystem.FallbackVSMPageTableBuffer.Get();
                }

                const bool clusteredBuffersValid = m_Impl->ClusteredPointLightsBuffer && m_Impl->ClusteredSpotLightsBuffer &&
                                                   m_Impl->ClusterGridBuffer && m_Impl->ClusterIndexListBuffer;
                if (!vsmCB || !vsmPageTable || !vsmPhysicalTex || !clusteredBuffersValid) {
                    ENG_CORE_ERROR("NVRHISceneRenderer: Missing VSM/clustered buffers for deferred lighting binding set");
                } else {
                    m_Impl->CurrentDeferredLightingDepthTex = curGBDepth;
                    m_Impl->CurrentDeferredLightingAlbedoTex = curGBAlbedo;
                    m_Impl->CurrentDeferredLightingNormalTex = curGBNormal;
                    m_Impl->CurrentDeferredLightingMatTex = curGBMat;
                    m_Impl->CurrentDeferredLightingSSAOTex = curSSAO;
                    m_Impl->CurrentDeferredLightingShadowTex = curShadow;
                    m_Impl->CurrentDeferredLightingSpotShadowTex = curSpotShadow;
                    m_Impl->CurrentDeferredLightingPointShadowTex = curPointShadow;
                    m_Impl->CurrentDeferredLightingRTShadowTex = curRTShadow;
                    m_Impl->CurrentDeferredLightingIrradianceTex = irradianceTex;
                    m_Impl->CurrentDeferredLightingPrefilterTex = prefilterTex;
                    m_Impl->CurrentDeferredLightingBRDFLutTex = brdfLutTex;
                    m_Impl->CurrentDeferredLightingVSMReady = vsmReady;

                    nvrhi::BindingSetDesc setDesc;
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_Impl->LightArrayCB.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_Impl->ClusterCB.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(3, vsmCB));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, curGBAlbedo ? curGBAlbedo : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, curGBNormal ? curGBNormal : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, curGBMat ? curGBMat : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Impl->GBufferEmissive ? m_Impl->GBufferEmissive.Get() : m_Impl->DefaultBlackTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, curGBDepth ? curGBDepth : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, curSSAO));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(6, curShadow));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_Impl->ClusteredPointLightsBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(10, m_Impl->ClusteredSpotLightsBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(11, m_Impl->ClusterGridBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(12, m_Impl->ClusterIndexListBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(13, irradianceTex ? irradianceTex : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(14, prefilterTex ? prefilterTex : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(15, brdfLutTex ? brdfLutTex : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(16, curRTShadow));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(17, vsmPageTable));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(18, vsmPhysicalTex));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(19, m_Impl->ShadowSubsystem.PointShadowAtlasTexture ? m_Impl->ShadowSubsystem.PointShadowAtlasTexture.Get() : m_Impl->DefaultWhiteTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(20, m_Impl->ShadowSubsystem.PointShadowAtlasRectsBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(21, m_Impl->ShadowSubsystem.SpotShadowAtlasMatricesBuffer.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_Impl->ShadowSubsystem.ShadowComparisonSampler ? m_Impl->ShadowSubsystem.ShadowComparisonSampler.Get() : m_Impl->DefaultSampler.Get()));
                    m_Impl->DeferredLightingBindingSet = dev->createBindingSet(setDesc, m_Impl->DeferredLightingBindingLayout.Get());
                }
            }

            if (m_Impl->DeferredLightingPipeline && m_Impl->DeferredLightingBindingSet) {
                nvrhi::GraphicsState lightingState;
                lightingState.setPipeline(m_Impl->DeferredLightingPipeline.Get());
                lightingState.setFramebuffer(lightingFb);
                lightingState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                lightingState.addBindingSet(m_Impl->DeferredLightingBindingSet.Get());
                cl->setGraphicsState(lightingState);

                nvrhi::DrawArguments args;
                args.setVertexCount(3);
                args.setInstanceCount(1);
                cl->draw(args);

                m_Impl->Stats.drawCalls++;
            }

            // =========================================================================
            // Deferred Pass 4.5: Forward Emissive Pass (Additive HDR Emission)
            // Eliminates 8B Emissive RT from G-Buffer MRT while supporting full HDR emission!
            // =========================================================================
            if (m_Impl->GBufferDepth) {
                cl->setTextureState(m_Impl->GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::DepthRead);
                cl->commitBarriers();
            }
            RenderForwardEmissivePass(cl, scene, lightingFb, view, proj, viewport->GetWidth(), viewport->GetHeight());
            if (m_Impl->GBufferDepth && ((m_Impl->ProceduralSkyEnabled && effectiveSkyEnabled) || (m_Impl->VolumetricCloudsEnabled && effectiveSkyEnabled))) {
                cl->setTextureState(m_Impl->GBufferDepth.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
                cl->commitBarriers();
            }

            // Procedural Sky Pass (Physical Atmosphere on background pixels depth >= 0.9999f)
            if (m_Impl->ProceduralSkyEnabled && effectiveSkyEnabled && m_Impl->GBufferDepth) {
                if (InitProceduralSkyPipelines()) {
                    ProceduralSkyConstantBufferData skyData{};
                    skyData.InvViewProj = glm::inverse(proj * view);
                    skyData.CameraPos = glm::vec4(camPos, sunIntensity);
                    skyData.SunDir = glm::vec4(sunDir, 0.9996f);
                    skyData.SunColor = glm::vec4(sunColor, m_Impl->TotalTime);
                    skyData.RayleighParams = glm::vec4(rayleighScattering, rayleighScaleHeight);
                    skyData.MieParams = glm::vec4(mieScattering, mieScaleHeight);
                    skyData.AtmosphereParams = glm::vec4(planetRadius, atmosphereRadius, mieDirectionalG, m_Impl->ReversedZEnabled ? 1.0f : 0.0f);
                    skyData.SkyAndHorizonTint = glm::vec4(skyTint, cloudsDensity);
                    skyData.HorizonTintAndClouds = glm::vec4(horizonTint, cloudsHeight);
                    cl->writeBuffer(m_Impl->ProceduralSkyCB.Get(), &skyData, sizeof(skyData));

                    auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
                    if (!m_Impl->ProceduralSkyPipeline || !(m_Impl->CurrentProceduralSkyFbInfo == lightingFb->getFramebufferInfo())) {
                        m_Impl->CurrentProceduralSkyFbInfo = lightingFb->getFramebufferInfo();
                        nvrhi::GraphicsPipelineDesc skyPipeDesc;
                        skyPipeDesc.setInputLayout(nullptr);
                        skyPipeDesc.setVertexShader(m_Impl->ProceduralSky_VS.Get());
                        skyPipeDesc.setPixelShader(m_Impl->ProceduralSky_PS.Get());
                        skyPipeDesc.addBindingLayout(m_Impl->ProceduralSkyBindingLayout.Get());
                        skyPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                        skyPipeDesc.renderState.rasterState.setCullNone();
                        skyPipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
                        skyPipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
                        m_Impl->ProceduralSkyPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                            dev, skyPipeDesc, m_Impl->CurrentProceduralSkyFbInfo, 0x50534B59ULL // "PSKY"
                        );
                    }

                    EnsureSkyLUTs(cl, skyData);
                    nvrhi::ITexture* currentSkyDepth = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : nullptr;
                    if (!m_Impl->ProceduralSkyBindingSet || m_Impl->CurrentSkyDepthTex != currentSkyDepth) {
                        m_Impl->CurrentSkyDepthTex = currentSkyDepth;
                        nvrhi::BindingSetDesc set;
                        set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->ProceduralSkyCB.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, currentSkyDepth ? currentSkyDepth : m_Impl->DefaultWhiteTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->SkyTransmittanceLUT ? m_Impl->SkyTransmittanceLUT.Get() : m_Impl->DefaultWhiteTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->SkyMultiScatteringLUT ? m_Impl->SkyMultiScatteringLUT.Get() : m_Impl->DefaultBlackTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                        m_Impl->ProceduralSkyBindingSet = dev->createBindingSet(set, m_Impl->ProceduralSkyBindingLayout.Get());
                    }

                    if (m_Impl->ProceduralSkyPipeline && m_Impl->ProceduralSkyBindingSet) {
                        nvrhi::GraphicsState skyState;
                        skyState.setPipeline(m_Impl->ProceduralSkyPipeline.Get());
                        skyState.setFramebuffer(lightingFb);
                        skyState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        skyState.addBindingSet(m_Impl->ProceduralSkyBindingSet.Get());
                        cl->setGraphicsState(skyState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }
            }

            // Volumetric 3D Clouds Pass (Deferred) — skip below Medium quality
            if (m_Impl->VolumetricCloudsEnabled && m_Impl->HasActiveClouds && effectiveSkyEnabled && m_Impl->GBufferDepth && qualityLevel >= EQualityLevel::Medium) {
                GPUProfileScope scopeClouds("Volumetric Clouds");
                RenderVolumetricClouds(
                    cl, lightingFb, m_Impl->GBufferDepth.Get(),
                    view, proj, camPos,
                    viewport->GetWidth(), viewport->GetHeight(),
                    sunDir, sunColor, sunIntensity
                );
            }

            // =========================================================================
            // Deferred Pass 5: Screen-Space GI (SSGI) & Screen-Space Reflections (SSR)
            // =========================================================================
            if (useScreenSpaceEffects) {
                GPUProfileScope scopeSSR("SSR & SSGI");
                // 1. SSGI Pass
                if (m_Impl->SSGIEnabled) {
                    bool ssgiPipeOk = InitSSGIPipelines();
                    bool ssgiResOk = ssgiPipeOk && CreateSSGIResources(viewport->GetWidth(), viewport->GetHeight());
                    if (ssgiResOk && m_Impl->SSGIPipeline && m_Impl->SSGIBlurPipeline && m_Impl->SSGIBindingSet && m_Impl->SSGIBlurBindingSet) {
                        SSGIConstantBufferData ssgiData{};
                        ssgiData.Proj = proj;
                        ssgiData.InvProj = glm::inverse(proj);
                        ssgiData.View = view;
                        ssgiData.InvViewProj = glm::inverse(proj * view);
                        ssgiData.ScreenSizeAndRadius = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), m_Impl->SSGIRadius);
                        ssgiData.SSGIParams = glm::vec4(float(m_Impl->SSGISteps), float(m_Impl->SSGIRays), m_Impl->SSGIBias, m_Impl->SSGIIntensity);
                        cl->writeBuffer(m_Impl->SSGICB.Get(), &ssgiData, sizeof(ssgiData));

                        // SSGI Raymarching
                        nvrhi::GraphicsState ssgiState;
                        ssgiState.setPipeline(m_Impl->SSGIPipeline.Get());
                        ssgiState.setFramebuffer(m_Impl->SSGIFramebuffer.Get());
                        ssgiState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        ssgiState.addBindingSet(m_Impl->SSGIBindingSet.Get());
                        cl->setGraphicsState(ssgiState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;

                        // SSGI Bilateral Blur
                        nvrhi::GraphicsState blurState;
                        blurState.setPipeline(m_Impl->SSGIBlurPipeline.Get());
                        blurState.setFramebuffer(m_Impl->SSGIBlurredFramebuffer.Get());
                        blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        blurState.addBindingSet(m_Impl->SSGIBlurBindingSet.Get());
                        cl->setGraphicsState(blurState);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }

                // 2. Hardware Ray Traced Reflections (Off-Screen & Contact Reflections)
                bool rtReflectionsActive = m_Impl->RayTracingEnabled && m_Impl->RayTracedReflectionsEnabled && m_Impl->TLAS && m_Impl->Stats.rayTracingSupported;
                if (rtReflectionsActive) {
                    GPUProfileScope scopeRTReflections("Ray Traced Reflections");
                    DispatchRayTracedReflections(
                        cl, view, proj, camPos,
                        m_Impl->RayTracedReflectionMaxDistance,
                        m_Impl->RayTracedReflectionRoughnessCutoff,
                        m_Impl->RayTracedReflectionSamples,
                        viewport->GetWidth(),
                        viewport->GetHeight()
                    );
                }

                // 2.5 Hybrid Screen-Space Reflections (SSR) with Ray Tracing Fallback
                if (m_Impl->SSREnabled) {
                    bool ssrPipeOk = InitSSRPipelines();
                    bool ssrResOk = ssrPipeOk && CreateSSRResources(viewport->GetWidth(), viewport->GetHeight());
                    if (ssrResOk && m_Impl->SSRPipeline && m_Impl->SSRBlurPipeline && m_Impl->SSRBindingSet && m_Impl->SSRBlurBindingSet) {
                        SSRConstantBufferData ssrData{};
                        ssrData.ViewProj = proj * view;
                        ssrData.InvViewProj = glm::inverse(proj * view);
                        ssrData.View = view;
                        ssrData.InvProj = glm::inverse(proj);
                        ssrData.CameraPosAndMaxDist = glm::vec4(camPos, m_Impl->SSRMaxDistance);
                        ssrData.ScreenSizeAndParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                        ssrData.SSRParams = glm::vec4(float(m_Impl->SSRMaxSteps), float(m_Impl->SSRBinarySteps), m_Impl->SSRThickness, m_Impl->SSRMaxRoughness);
                        ssrData.SSRIntensityAndJitter = glm::vec4(m_Impl->SSRIntensity, 1.0f, m_Impl->ReversedZEnabled ? 1.0f : 0.0f, 0.0f);
                        cl->writeBuffer(m_Impl->SSRCB.Get(), &ssrData, sizeof(ssrData));

                        // SSR Raymarching
                        nvrhi::GraphicsState ssrState;
                        ssrState.setPipeline(m_Impl->SSRPipeline.Get());
                        ssrState.setFramebuffer(m_Impl->SSRFramebuffer.Get());
                        ssrState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        ssrState.addBindingSet(m_Impl->SSRBindingSet.Get());
                        cl->setGraphicsState(ssrState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;

                        // SSR Bilateral Blur
                        nvrhi::GraphicsState blurState;
                        blurState.setPipeline(m_Impl->SSRBlurPipeline.Get());
                        blurState.setFramebuffer(m_Impl->SSRBlurredFramebuffer.Get());
                        blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        blurState.addBindingSet(m_Impl->SSRBlurBindingSet.Get());
                        cl->setGraphicsState(blurState);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }

                // 3. Combine Direct Lighting + SSGI + SSR into targetFb
                if (m_Impl->SSRCombinePipeline && m_Impl->SSRCombineBindingSet) {
                    SSRSSGICombineConstantBufferData combData{};
                    combData.CombineParams = glm::vec4(m_Impl->SSREnabled ? 1.0f : 0.0f, m_Impl->SSGIEnabled ? 1.0f : 0.0f, m_Impl->SSRIntensity, m_Impl->SSGIIntensity);
                    combData.RTReflectionParams = glm::vec4(rtReflectionsActive ? 1.0f : 0.0f, 1.0f, 0.0f, 0.0f);
                    cl->writeBuffer(m_Impl->SSRCombineCB.Get(), &combData, sizeof(combData));

                    nvrhi::GraphicsState combState;
                    combState.setPipeline(m_Impl->SSRCombinePipeline.Get());
                    combState.setFramebuffer(targetFb);
                    combState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    combState.addBindingSet(m_Impl->SSRCombineBindingSet.Get());
                    cl->setGraphicsState(combState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Impl->Stats.drawCalls++;
                }
            }

            // Deferred Pass 5.6: Screen-Space Subsurface Scattering (SSSS)
            if (m_Impl->SSSEnabled && m_Impl->Stats.subsurfaceObjectCount > 0) {
                GPUProfileScope scopeSSS("Subsurface Scattering");
                nvrhi::ITexture* litInput = (useScreenSpaceEffects && m_Impl->DeferredLitTexture) ? m_Impl->DeferredLitTexture.Get() : targetFb->getDesc().colorAttachments[0].texture;
                DispatchSubsurfaceScattering(
                    cl,
                    litInput,
                    targetFb,
                    proj,
                    m_Impl->SSSRadius,
                    m_Impl->SSSDepthThreshold,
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
                        mesh = m_Impl->DefaultCubeMesh;
                    }

                    MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                    if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) {
                        continue;
                    }

                    // CPU Frustum Culling for Forward Path
                    if (m_Impl->FrustumCullingEnabled) {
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
                            m_Impl->Stats.culledInstances++;
                            m_Impl->Stats.frustumCulled++;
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
                        nvrhi::ITexture* albedoTex = m_Impl->DefaultWhiteTexture.Get();
                        nvrhi::ITexture* normalTex = m_Impl->DefaultFlatNormalTexture.Get();
                        nvrhi::ITexture* roughTex = m_Impl->DefaultWhiteTexture.Get();
                        nvrhi::ITexture* metalTex = m_Impl->DefaultWhiteTexture.Get();
                        nvrhi::ITexture* emissiveTex = m_Impl->DefaultBlackTexture.Get();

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
                                m_Impl->Stats.subsurfaceObjectCount++;
                            } else if (mat->Properties.ShadingModel == EShadingModel::TwoSidedFoliage) {
                                matData.ShadingModel = 4.0f;
                                m_Impl->Stats.subsurfaceObjectCount++;
                            } else if (mat->Properties.ShadingModel == EShadingModel::ClearCoat) {
                                matData.ShadingModel = 3.0f;
                            } else if (mat->Properties.ShadingModel == EShadingModel::Unlit) {
                                matData.ShadingModel = 1.0f;
                            } else {
                                matData.ShadingModel = mat->GetScalar("ShadingModel", 0.0f);
                                if (matData.ShadingModel == 2.0f || matData.ShadingModel == 4.0f) {
                                    m_Impl->Stats.subsurfaceObjectCount++;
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
                                mat->GetScalar("WorldAlignedUVScale", mat->GetScalar("TriplanarScale", 0.0f))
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
                                    m_Impl->Stats.subsurfaceObjectCount++;
                                }
                            }
                        }

                        auto bindingSet = GetOrCreateBindingSet(albedoTex, normalTex, roughTex, metalTex, emissiveTex);
                        if (!bindingSet) {
                            continue;
                        }

                        if (m_Impl->ObjectCB) {
                            cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));
                        }
                        if (m_Impl->MaterialCB) {
                            if (mat && mat->ParameterLayout.TotalSize > 0) {
                                auto paramBuf = mat->BuildParameterBuffer();
                                if (!paramBuf.empty()) {
                                    cl->writeBuffer(m_Impl->MaterialCB.Get(), paramBuf.data(), std::min((uint32_t)paramBuf.size(), 4096u));
                                } else {
                                    cl->writeBuffer(m_Impl->MaterialCB.Get(), &matData, sizeof(matData));
                                }
                            } else {
                                cl->writeBuffer(m_Impl->MaterialCB.Get(), &matData, sizeof(matData));
                            }
                        }

                        nvrhi::GraphicsState state;
                        state.setPipeline(m_Impl->Pipeline.Get());
                        nvrhi::FramebufferInfo forwardFbInfo = targetFb->getFramebufferInfo();
                        if (!m_Impl->Pipeline || !(m_Impl->CurrentFramebufferInfo == forwardFbInfo)) {
                            m_Impl->CurrentFramebufferInfo = forwardFbInfo;
                            m_Impl->Pipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                                m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice(),
                                m_Impl->PipelineDesc,
                                m_Impl->CurrentFramebufferInfo,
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

                        m_Impl->Stats.drawCalls++;
                        m_Impl->Stats.triangles += slice.indexCount / 3;
                    }
                }
            }

            // Update Hi-Z Depth Pyramid from Forward Depth
            if (m_Impl->HiZOcclusionCullingEnabled && m_Impl->HDRSceneDepthTexture) {
                GenerateHiZPyramid(cl, m_Impl->HDRSceneDepthTexture.Get());
            }

            // Procedural Sky Pass for Forward Rendering (Physical Atmosphere on background pixels)
            if (m_Impl->ProceduralSkyEnabled && effectiveSkyEnabled && m_Impl->HDRSceneDepthTexture) {
                if (InitProceduralSkyPipelines()) {
                    ProceduralSkyConstantBufferData skyData{};
                    skyData.InvViewProj = glm::inverse(proj * view);
                    skyData.CameraPos = glm::vec4(camPos, sunIntensity);
                    skyData.SunDir = glm::vec4(sunDir, 0.9996f);
                    skyData.SunColor = glm::vec4(sunColor, m_Impl->TotalTime);
                    skyData.RayleighParams = glm::vec4(rayleighScattering, rayleighScaleHeight);
                    skyData.MieParams = glm::vec4(mieScattering, mieScaleHeight);
                    skyData.AtmosphereParams = glm::vec4(planetRadius, atmosphereRadius, mieDirectionalG, m_Impl->ReversedZEnabled ? 1.0f : 0.0f);
                    skyData.SkyAndHorizonTint = glm::vec4(skyTint, cloudsDensity);
                    skyData.HorizonTintAndClouds = glm::vec4(horizonTint, cloudsHeight);
                    cl->writeBuffer(m_Impl->ProceduralSkyCB.Get(), &skyData, sizeof(skyData));

                    auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
                    if (!m_Impl->ProceduralSkyPipeline || !(m_Impl->CurrentProceduralSkyFbInfo == targetFb->getFramebufferInfo())) {
                        m_Impl->CurrentProceduralSkyFbInfo = targetFb->getFramebufferInfo();
                        nvrhi::GraphicsPipelineDesc skyPipeDesc;
                        skyPipeDesc.setInputLayout(nullptr);
                        skyPipeDesc.setVertexShader(m_Impl->ProceduralSky_VS.Get());
                        skyPipeDesc.setPixelShader(m_Impl->ProceduralSky_PS.Get());
                        skyPipeDesc.addBindingLayout(m_Impl->ProceduralSkyBindingLayout.Get());
                        skyPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                        skyPipeDesc.renderState.rasterState.setCullNone();
                        skyPipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
                        skyPipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
                        m_Impl->ProceduralSkyPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                            dev, skyPipeDesc, m_Impl->CurrentProceduralSkyFbInfo, 0x50534B59ULL
                        );
                    }

                    EnsureSkyLUTs(cl, skyData);
                    nvrhi::ITexture* currentFwdSkyDepth = m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : nullptr;
                    if (!m_Impl->ForwardProceduralSkyBindingSet || m_Impl->CurrentForwardSkyDepthTex != currentFwdSkyDepth) {
                        m_Impl->CurrentForwardSkyDepthTex = currentFwdSkyDepth;
                        nvrhi::BindingSetDesc set;
                        set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->ProceduralSkyCB.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, currentFwdSkyDepth ? currentFwdSkyDepth : m_Impl->DefaultWhiteTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->SkyTransmittanceLUT ? m_Impl->SkyTransmittanceLUT.Get() : m_Impl->DefaultWhiteTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->SkyMultiScatteringLUT ? m_Impl->SkyMultiScatteringLUT.Get() : m_Impl->DefaultBlackTexture.Get()));
                        set.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                        m_Impl->ForwardProceduralSkyBindingSet = dev->createBindingSet(set, m_Impl->ProceduralSkyBindingLayout.Get());
                    }

                    if (m_Impl->ProceduralSkyPipeline && m_Impl->ForwardProceduralSkyBindingSet) {
                        nvrhi::GraphicsState skyState;
                        skyState.setPipeline(m_Impl->ProceduralSkyPipeline.Get());
                        skyState.setFramebuffer(targetFb);
                        skyState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                        ));
                        skyState.addBindingSet(m_Impl->ForwardProceduralSkyBindingSet.Get());
                        cl->setGraphicsState(skyState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }
            }
        }

        // Volumetric 3D Clouds Pass (Forward)
        if (m_Impl->VolumetricCloudsEnabled && m_Impl->HasActiveClouds) {
            GPUProfileScope scopeClouds("Volumetric Clouds");
            nvrhi::ITexture* depthTex = m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : (m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : m_Impl->DefaultWhiteTexture.Get());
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
        if (m_Impl->VolumetricFogEnabled && m_Impl->ShadowSubsystem.ShadowDepthTexture) {
            bool fogPipeOk = InitVolumetricFogPipelines();
            bool fogResOk = fogPipeOk && CreateVolumetricFogResources(viewport->GetWidth(), viewport->GetHeight(), targetFb);
            if (fogResOk && m_Impl->VolumetricFogPipeline && m_Impl->VolumetricFogBlurPipeline && m_Impl->VolumetricFogCombinePipeline) {
                VolumetricFogConstantBufferData fogData{};
                fogData.InvViewProj = glm::inverse(proj * view);
                fogData.LightSpaceMatrix = cbData.LightSpaceMatrix;
                fogData.CameraPos = glm::vec4(camPos, m_Impl->VolumetricFogMaxDistance);
                fogData.SunDir = glm::vec4(sunDir, sunIntensity);
                fogData.SunColor = glm::vec4(sunColor, m_Impl->VolumetricFogAnisotropy);
                fogData.FogParams = glm::vec4(m_Impl->VolumetricFogDensity, m_Impl->VolumetricFogHeightFalloff, m_Impl->VolumetricFogGroundHeight, m_Impl->VolumetricFogScattering);
                fogData.ScreenAndStepParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), float(m_Impl->VolumetricFogSteps), 1.0f);
                for (uint32_t c = 0; c < CASCADE_COUNT; ++c) {
                    fogData.CascadeLightSpaceMatrices[c] = m_Impl->ShadowSubsystem.CascadeLightSpaceMatrices[c];
                }
                fogData.CascadeSplits = m_Impl->ShadowSubsystem.CascadeSplits;
                fogData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : (proj * view);

                // Prefer Temporal Froxel Grid (160x90x64) with local point/spot lights on D3D12/Vulkan
                nvrhi::ITexture* fogDepthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : m_Impl->HDRSceneDepthTexture.Get();
                const glm::mat4 invView = glm::inverse(view);
                const glm::vec3 camForward = -glm::vec3(invView[2]);
                if (RenderFroxelVolumetricFog(
                        cl, targetFb, fogDepthTex, fogData,
                        viewport->GetWidth(), viewport->GetHeight(),
                        m_Impl->LastPointLightCount, m_Impl->LastSpotLightCount,
                        viewport, tempCtx.HasPrevViewProj, camForward)) {
                    // Rendered via temporal froxel compute + single-pass Beer-Lambert composite
                } else {
                    cl->writeBuffer(m_Impl->VolumetricFogCB.Get(), &fogData, sizeof(fogData));

                // 1. Raymarching pass
                nvrhi::GraphicsState fogState;
                fogState.setPipeline(m_Impl->VolumetricFogPipeline.Get());
                fogState.setFramebuffer(m_Impl->VolumetricFogFramebuffer.Get());
                fogState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                fogState.addBindingSet(m_Impl->VolumetricFogBindingSet.Get());
                cl->setGraphicsState(fogState);

                nvrhi::DrawArguments args;
                args.setVertexCount(3);
                args.setInstanceCount(1);
                cl->draw(args);
                m_Impl->Stats.drawCalls++;

                // 2. Bilateral Blur pass
                nvrhi::GraphicsState blurState;
                blurState.setPipeline(m_Impl->VolumetricFogBlurPipeline.Get());
                blurState.setFramebuffer(m_Impl->VolumetricFogBlurredFramebuffer.Get());
                blurState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                blurState.addBindingSet(m_Impl->VolumetricFogBlurBindingSet.Get());
                cl->setGraphicsState(blurState);
                cl->draw(args);
                m_Impl->Stats.drawCalls++;

                // 3. Additive Combine pass onto targetFb
                nvrhi::GraphicsState combState;
                combState.setPipeline(m_Impl->VolumetricFogCombinePipeline.Get());
                combState.setFramebuffer(targetFb);
                combState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                    nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                ));
                combState.addBindingSet(m_Impl->VolumetricFogCombineBindingSet.Get());
                cl->setGraphicsState(combState);
                cl->draw(args);
                m_Impl->Stats.drawCalls++;
                }
            }
        }

        bool vatCrowdRenderedThisFrame = false;
        // =========================================================================
        // Pass 2.58: VAT (Vertex Animation Texture) Instanced Crowds
        // Renders 1,000–20,000+ cheering stadium spectators in 1 single draw call.
        // Zero overhead when no active VATCrowdComponent exists in the scene.
        // =========================================================================
        if (scene && targetFb) {
            auto vatView = scene->GetRegistry().view<VATCrowdComponent, TransformComponent>();
            VATCrowdComponent* activeVat = nullptr;
            glm::vec3 activeVatOrigin(0.0f);
            for (auto e : vatView) {
                if (scene->GetRegistry().all_of<TagComponent>(e) && !scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                auto& vc = vatView.get<VATCrowdComponent>(e);
                if (vc.Enabled && (vc.InstanceCount > 0 || vc.UseSceneCrowdAgents)) {
                    activeVat = &vc;
                    activeVatOrigin = vatView.get<TransformComponent>(e).Translation;
                    break;
                }
            }

            if (activeVat) {
                GPUProfileScope scopeVAT("VAT Instanced Crowds");
                constexpr uint32_t kVATFrames = 30;

                // 1. Build compact spectator silhouette OR upload custom rigged FanMesh (.exmesh)
                const AssetHandle desiredMeshHandle = activeVat->FanMesh;
                if (!m_Impl->VATCrowdVB || !m_Impl->VATCrowdIB || m_Impl->VATCrowdCachedMeshHandle != desiredMeshHandle) {
                    struct VATVertex {
                        glm::vec3 Position;
                        glm::vec3 Normal;
                    };
                    std::vector<VATVertex> verts;
                    std::vector<uint32_t> indices;

                    bool loadedCustomMesh = false;
                    if (desiredMeshHandle != 0) {
                        // Always call GetMesh() to trigger async load if not cached yet,
                        // but NEVER upload AssetManager's temporary cube placeholder while still loading!
                        Ref<Mesh> customMesh = AssetManager::GetMesh(desiredMeshHandle);
                        if (AssetManager::IsAssetLoaded(desiredMeshHandle) && customMesh) {
                            const auto& srcVerts = customMesh->GetVertices();
                            const auto& srcIdx = customMesh->GetIndices();
                            if (!srcVerts.empty() && !srcIdx.empty()) {
                                verts.reserve(srcVerts.size());
                                for (const auto& sv : srcVerts) {
                                    verts.push_back({ sv.Position, sv.Normal });
                                }
                                indices = srcIdx;
                                loadedCustomMesh = true;
                            }
                        }
                    }

                    if (!loadedCustomMesh) {
                        auto addBox = [&](const glm::vec3& center, const glm::vec3& halfExt) {
                            const glm::vec3 c[8] = {
                                center + glm::vec3(-halfExt.x, -halfExt.y,  halfExt.z),
                                center + glm::vec3( halfExt.x, -halfExt.y,  halfExt.z),
                                center + glm::vec3( halfExt.x,  halfExt.y,  halfExt.z),
                                center + glm::vec3(-halfExt.x,  halfExt.y,  halfExt.z),
                                center + glm::vec3(-halfExt.x, -halfExt.y, -halfExt.z),
                                center + glm::vec3( halfExt.x, -halfExt.y, -halfExt.z),
                                center + glm::vec3( halfExt.x,  halfExt.y, -halfExt.z),
                                center + glm::vec3(-halfExt.x,  halfExt.y, -halfExt.z),
                            };
                            const uint32_t faces[6][4] = {
                                {0,1,2,3}, {5,4,7,6}, {4,0,3,7}, {1,5,6,2}, {3,2,6,7}, {4,5,1,0}
                            };
                            const glm::vec3 norms[6] = {
                                {0,0,1}, {0,0,-1}, {-1,0,0}, {1,0,0}, {0,1,0}, {0,-1,0}
                            };
                            for (int f = 0; f < 6; ++f) {
                                const uint32_t base = static_cast<uint32_t>(verts.size());
                                for (int k = 0; k < 4; ++k) verts.push_back({ c[faces[f][k]], norms[f] });
                                indices.push_back(base + 0); indices.push_back(base + 1); indices.push_back(base + 2);
                                indices.push_back(base + 0); indices.push_back(base + 2); indices.push_back(base + 3);
                            }
                        };
                        // Fallback torso + head silhouette (48 verts, 72 indices)
                        addBox(glm::vec3(0.0f, 0.72f, 0.0f), glm::vec3(0.24f, 0.42f, 0.14f));
                        addBox(glm::vec3(0.0f, 1.32f, 0.0f), glm::vec3(0.14f, 0.14f, 0.14f));
                    }

                    nvrhi::BufferDesc vbDesc;
                    vbDesc.byteSize = verts.size() * sizeof(VATVertex);
                    vbDesc.isVertexBuffer = true;
                    vbDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
                    vbDesc.keepInitialState = true;
                    vbDesc.debugName = "VATCrowdVB";
                    m_Impl->VATCrowdVB = dev->createBuffer(vbDesc);
                    if (m_Impl->VATCrowdVB) cl->writeBuffer(m_Impl->VATCrowdVB.Get(), verts.data(), vbDesc.byteSize);

                    nvrhi::BufferDesc ibDesc;
                    ibDesc.byteSize = indices.size() * sizeof(uint32_t);
                    ibDesc.isIndexBuffer = true;
                    ibDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
                    ibDesc.keepInitialState = true;
                    ibDesc.debugName = "VATCrowdIB";
                    m_Impl->VATCrowdIB = dev->createBuffer(ibDesc);
                    if (m_Impl->VATCrowdIB) cl->writeBuffer(m_Impl->VATCrowdIB.Get(), indices.data(), ibDesc.byteSize);
                    m_Impl->VATCrowdIndexCount = static_cast<uint32_t>(indices.size());
                    m_Impl->VATCrowdActiveVertexCount = static_cast<uint32_t>(verts.size());
                    // Only lock cache handle once the custom mesh has actually loaded
                    // (prevents caching a permanent fallback if an FBX loads asynchronously).
                    m_Impl->VATCrowdCachedMeshHandle = (desiredMeshHandle == 0 || loadedCustomMesh) ? desiredMeshHandle : AssetHandle(0);
                    m_Impl->VATCrowdCachedVATWriteTime = -1; // refresh VAT if mesh changed
                }

                // 2. Load real baked .exvat animation asset (with hot-reload) OR bake procedural cheering loop
                const float clampedAmp = std::clamp(activeVat->CheerAmplitude, 0.0f, 1.5f);
                const std::string& desiredVatPath = activeVat->VATAssetPath;
                int64_t vatMtime = 0;
                std::string resolvedVatPath;
                if (!desiredVatPath.empty()) {
                    resolvedVatPath = VFS::Resolve(desiredVatPath);
                    if (resolvedVatPath.empty()) resolvedVatPath = desiredVatPath;
                    std::error_code ec;
                    if (std::filesystem::exists(resolvedVatPath, ec)) {
                        vatMtime = static_cast<int64_t>(std::filesystem::last_write_time(resolvedVatPath, ec).time_since_epoch().count());
                    }
                }

                const bool vatPathChanged = (m_Impl->VATCrowdCachedVATPath != desiredVatPath) || (m_Impl->VATCrowdCachedVATWriteTime != vatMtime);
                const bool procAmpChanged = desiredVatPath.empty() && (std::fabs(m_Impl->VATCrowdCachedAmplitude - clampedAmp) > 1e-3f);
                if (!m_Impl->VATCrowdPosBuf || vatPathChanged || procAmpChanged) {
                    VATClipTexture vatTex{};
                    bool loadedExvat = false;
                    if (!resolvedVatPath.empty() && vatMtime > 0) {
                        loadedExvat = VATBaker::LoadExvat(resolvedVatPath, vatTex);
                    }
                    if (!loadedExvat) {
                        const uint32_t procVerts = std::max(1u, m_Impl->VATCrowdActiveVertexCount);
                        std::vector<glm::vec3> bindPose(procVerts, glm::vec3(0.0f));
                        std::vector<std::vector<glm::vec3>> frames(kVATFrames, std::vector<glm::vec3>(procVerts, glm::vec3(0.0f)));
                        for (uint32_t f = 0; f < kVATFrames; ++f) {
                            const float phase = (static_cast<float>(f) / static_cast<float>(kVATFrames)) * 6.28318530718f;
                            const float bounce = std::max(0.0f, std::sin(phase)) * clampedAmp;
                            const float sway = std::sin(phase * 0.5f) * (clampedAmp * 0.18f);
                            for (uint32_t v = 0; v < procVerts; ++v) {
                                const float weight = (v >= procVerts / 2u) ? 1.15f : 0.85f;
                                frames[f][v] = glm::vec3(sway * weight, bounce * weight, 0.0f);
                            }
                        }
                        vatTex = VATBaker::BakeFromKeyframes(bindPose, frames, std::max(0.1f, activeVat->ClipDuration));
                    }

                    if (vatTex.IsValid()) {
                        // Use a linear StructuredBuffer<float4> instead of Texture2D:
                        // eliminates D3D12/Vulkan's 16,384-pixel width cap so high-poly Mixamo
                        // / rigged characters work cleanly with zero truncation or failures!
                        nvrhi::BufferDesc sbDesc;
                        sbDesc.byteSize = vatTex.PositionDeltas.size() * sizeof(glm::vec4);
                        sbDesc.structStride = sizeof(glm::vec4);
                        sbDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                        sbDesc.keepInitialState = true;
                        sbDesc.debugName = "VATCrowdPosBuf";
                        m_Impl->VATCrowdPosBuf = dev->createBuffer(sbDesc);
                        if (m_Impl->VATCrowdPosBuf) {
                            cl->writeBuffer(m_Impl->VATCrowdPosBuf.Get(), vatTex.PositionDeltas.data(), sbDesc.byteSize);
                        }
                        m_Impl->VATCrowdActiveFrameCount = vatTex.FrameCount;
                        m_Impl->VATCrowdActiveDuration = vatTex.Duration;
                    }
                    m_Impl->VATCrowdCachedAmplitude = clampedAmp;
                    m_Impl->VATCrowdCachedVATPath = desiredVatPath;
                    m_Impl->VATCrowdCachedVATWriteTime = vatMtime;
                    m_Impl->VATCrowdBindingSet = nullptr;
                }

                // 3. Compile VATCrowd.hlsl shaders (cached in DerivedDataCache) & build pipeline lazily
                if (!m_Impl->VATCrowdVS || !m_Impl->VATCrowdPS) {
                    const std::string hlslSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/VATCrowd.hlsl", EmbeddedShaders::VATCrowd);
                    if (!hlslSrc.empty()) {
                        const auto backend = NVRHIContext::GetBackend();
                        ShaderCompileOptions vsOpt; vsOpt.source = hlslSrc; vsOpt.entryPoint = "VSMain"; vsOpt.stage = nvrhi::ShaderType::Vertex; vsOpt.targetBackend = backend; vsOpt.debugName = "VATCrowd_VS";
                        ShaderCompileOptions psOpt; psOpt.source = hlslSrc; psOpt.entryPoint = "PSMain"; psOpt.stage = nvrhi::ShaderType::Pixel;  psOpt.targetBackend = backend; psOpt.debugName = "VATCrowd_PS";
                        const auto vsRes = NVRHIShaderCompiler::Compile(vsOpt);
                        const auto psRes = NVRHIShaderCompiler::Compile(psOpt);
                        if (vsRes.success && psRes.success) {
                            m_Impl->VATCrowdVS = dev->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Vertex).setEntryName("VSMain"), vsRes.bytecode.data(), vsRes.bytecode.size());
                            m_Impl->VATCrowdPS = dev->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel).setEntryName("PSMain"),  psRes.bytecode.data(), psRes.bytecode.size());
                        }
                    }
                }

                if (!m_Impl->VATCrowdCB) {
                    nvrhi::BufferDesc cbDesc;
                    cbDesc.byteSize = sizeof(glm::mat4) + sizeof(glm::vec4) * 2;
                    cbDesc.isConstantBuffer = true;
                    cbDesc.isVolatile = true;
                    cbDesc.maxVersions = 16;
                    cbDesc.debugName = "VATCrowdCB";
                    m_Impl->VATCrowdCB = dev->createBuffer(cbDesc);
                }

                if (!m_Impl->VATCrowdBindingLayout) {
                    nvrhi::BindingLayoutDesc lDesc;
                    lDesc.setVisibility(nvrhi::ShaderType::All);
                    lDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
                    lDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));
                    lDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(1));
                    m_Impl->VATCrowdBindingLayout = dev->createBindingLayout(lDesc);
                }

                // Use a framebuffer pairing HDRSceneColor + GBufferDepth in Deferred mode
                // (targetFb / HDRSceneFramebuffer has NO depth attachment in Deferred mode, which
                // caused fans behind opaque geometry to draw on top of the Cube!).
                nvrhi::IFramebuffer* vatFb = targetFb;
                if (m_Impl->RenderPath == NVRHIRenderPath::Deferred && m_Impl->HDRSceneColorTexture && m_Impl->GBufferDepth) {
                    if (!m_Impl->VATCrowdFB ||
                        m_Impl->VATCrowdCachedColor != m_Impl->HDRSceneColorTexture.Get() ||
                        m_Impl->VATCrowdCachedDepth != m_Impl->GBufferDepth.Get()) {
                        nvrhi::FramebufferDesc fbDesc;
                        fbDesc.addColorAttachment(m_Impl->HDRSceneColorTexture.Get());
                        fbDesc.setDepthAttachment(m_Impl->GBufferDepth.Get());
                        m_Impl->VATCrowdFB = dev->createFramebuffer(fbDesc);
                        m_Impl->VATCrowdCachedColor = m_Impl->HDRSceneColorTexture.Get();
                        m_Impl->VATCrowdCachedDepth = m_Impl->GBufferDepth.Get();
                    }
                    if (m_Impl->VATCrowdFB) {
                        vatFb = m_Impl->VATCrowdFB.Get();
                    }
                }

                const auto& curFbInfo = vatFb->getFramebufferInfo();
                if (m_Impl->VATCrowdVS && m_Impl->VATCrowdPS && m_Impl->VATCrowdBindingLayout &&
                    (!m_Impl->VATCrowdPipeline || m_Impl->VATCrowdFbInfo != curFbInfo)) {
                    nvrhi::VertexAttributeDesc attrs[2];
                    attrs[0].name = "POSITION"; attrs[0].format = nvrhi::Format::RGB32_FLOAT; attrs[0].offset = 0; attrs[0].elementStride = sizeof(float) * 6;
                    attrs[1].name = "NORMAL";   attrs[1].format = nvrhi::Format::RGB32_FLOAT; attrs[1].offset = sizeof(float) * 3; attrs[1].elementStride = sizeof(float) * 6;
                    auto vatInputLayout = dev->createInputLayout(attrs, 2, m_Impl->VATCrowdVS.Get());

                    nvrhi::GraphicsPipelineDesc pDesc;
                    pDesc.inputLayout = vatInputLayout;
                    pDesc.VS = m_Impl->VATCrowdVS;
                    pDesc.PS = m_Impl->VATCrowdPS;
                    pDesc.primType = nvrhi::PrimitiveType::TriangleList;
                    pDesc.bindingLayouts = { m_Impl->VATCrowdBindingLayout };
                    pDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Back;
                    pDesc.renderState.depthStencilState.depthTestEnable = true;
                    pDesc.renderState.depthStencilState.depthWriteEnable = true;
                    pDesc.renderState.depthStencilState.depthFunc = m_Impl->ReversedZEnabled
                        ? nvrhi::ComparisonFunc::GreaterOrEqual
                        : nvrhi::ComparisonFunc::LessOrEqual;
                    m_Impl->VATCrowdPipeline = dev->createGraphicsPipeline(pDesc, curFbInfo);
                    m_Impl->VATCrowdFbInfo = curFbInfo;
                }

                // 4. Rebuild instance StructuredBuffer only when params change (or every frame if driven by live CrowdAgents)
                const uint32_t reqCount = static_cast<uint32_t>(std::clamp(activeVat->InstanceCount, 0, 20000));
                uint64_t paramKey = 14695981039346656037ULL;
                auto mixU64 = [&](uint64_t v) { paramKey ^= v; paramKey *= 1099511628211ULL; };
                mixU64(reqCount);
                mixU64(static_cast<uint64_t>(std::max(1, activeVat->Rows)));
                mixU64(static_cast<uint64_t>(activeVat->Seed));
                mixU64(static_cast<uint64_t>(std::lround(activeVat->InnerRadius * 100.0f)));
                mixU64(static_cast<uint64_t>(std::lround(activeVat->RowSpacing * 100.0f)));
                mixU64(static_cast<uint64_t>(std::lround(activeVat->RowHeightStep * 100.0f)));
                mixU64(static_cast<uint64_t>(std::lround(activeVatOrigin.x * 100.0f)));
                mixU64(static_cast<uint64_t>(std::lround(activeVatOrigin.y * 100.0f)));
                mixU64(static_cast<uint64_t>(std::lround(activeVatOrigin.z * 100.0f)));

                if (activeVat->UseSceneCrowdAgents || m_Impl->VATCrowdCachedKey != paramKey || !m_Impl->VATCrowdInstanceBuffer) {
                    std::vector<VATInstanceData> instances;
                    if (activeVat->UseSceneCrowdAgents) {
                        CrowdBatchBuilder::BuildFromScene(scene.get(), m_Impl->TotalTime, m_Impl->VATCrowdActiveFrameCount, instances);
                    } else {
                        CrowdBatchBuilder::GenerateStadiumCrowdGrid(
                            reqCount,
                            activeVatOrigin,
                            std::max(1.0f, activeVat->InnerRadius),
                            std::max(0.25f, activeVat->RowSpacing),
                            activeVat->RowHeightStep,
                            static_cast<uint32_t>(std::max(1, activeVat->Rows)),
                            m_Impl->VATCrowdActiveFrameCount,
                            instances,
                            static_cast<uint32_t>(activeVat->Seed)
                        );
                    }

                    const uint32_t count = static_cast<uint32_t>(instances.size());
                    if (count > 0) {
                        if (!m_Impl->VATCrowdInstanceBuffer || count > m_Impl->VATCrowdInstanceCapacity) {
                            const uint32_t newCap = std::max(count, std::max(1024u, m_Impl->VATCrowdInstanceCapacity * 2u));
                            nvrhi::BufferDesc sbDesc;
                            sbDesc.byteSize = static_cast<size_t>(newCap) * sizeof(VATInstanceData);
                            sbDesc.structStride = sizeof(VATInstanceData);
                            sbDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                            sbDesc.keepInitialState = true;
                            sbDesc.debugName = "VATCrowdInstanceBuffer";
                            m_Impl->VATCrowdInstanceBuffer = dev->createBuffer(sbDesc);
                            m_Impl->VATCrowdInstanceCapacity = m_Impl->VATCrowdInstanceBuffer ? newCap : 0;
                            m_Impl->VATCrowdBindingSet = nullptr;
                        }
                        if (m_Impl->VATCrowdInstanceBuffer) {
                            cl->writeBuffer(m_Impl->VATCrowdInstanceBuffer.Get(), instances.data(), static_cast<size_t>(count) * sizeof(VATInstanceData));
                        }
                    }
                    m_Impl->VATCrowdCachedInstanceCount = count;
                    m_Impl->VATCrowdCachedKey = paramKey;
                }

                // 5. Bind & draw ALL spectators in 1 single instanced GPU draw call!
                if (m_Impl->VATCrowdPipeline && m_Impl->VATCrowdVB && m_Impl->VATCrowdIB &&
                    m_Impl->VATCrowdCB && m_Impl->VATCrowdPosBuf && m_Impl->VATCrowdInstanceBuffer &&
                    m_Impl->VATCrowdCachedInstanceCount > 0) {
                    if (!m_Impl->VATCrowdBindingSet) {
                        nvrhi::BindingSetDesc bsDesc;
                        bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VATCrowdCB.Get()));
                        bsDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_Impl->VATCrowdInstanceBuffer.Get()));
                        bsDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(1, m_Impl->VATCrowdPosBuf.Get()));
                        m_Impl->VATCrowdBindingSet = dev->createBindingSet(bsDesc, m_Impl->VATCrowdBindingLayout.Get());
                    }

                    if (m_Impl->VATCrowdBindingSet) {
                        struct CrowdCBData {
                            glm::mat4 ViewProj;
                            glm::vec4 TimeParams;
                            glm::vec4 SunDir;
                        } cb{};
                        cb.ViewProj = proj * view;
                        cb.TimeParams = glm::vec4(m_Impl->TotalTime, std::max(0.1f, m_Impl->VATCrowdActiveDuration), static_cast<float>(m_Impl->VATCrowdActiveVertexCount), static_cast<float>(m_Impl->VATCrowdActiveFrameCount));
                        cb.SunDir = glm::vec4(glm::normalize(-sunDir), 0.0f);
                        cl->writeBuffer(m_Impl->VATCrowdCB.Get(), &cb, sizeof(cb));

                        nvrhi::GraphicsState state;
                        state.setPipeline(m_Impl->VATCrowdPipeline.Get());
                        state.setFramebuffer(vatFb);
                        state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(static_cast<float>(curFbInfo.width), static_cast<float>(curFbInfo.height))
                        ));
                        state.addBindingSet(m_Impl->VATCrowdBindingSet.Get());
                        state.addVertexBuffer(nvrhi::VertexBufferBinding{ m_Impl->VATCrowdVB.Get(), 0, 0 });
                        state.setIndexBuffer(nvrhi::IndexBufferBinding{ m_Impl->VATCrowdIB.Get(), nvrhi::Format::R32_UINT, 0 });
                        cl->setGraphicsState(state);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(m_Impl->VATCrowdIndexCount);
                        args.setInstanceCount(m_Impl->VATCrowdCachedInstanceCount);
                        cl->drawIndexed(args);
                        m_Impl->Stats.drawCalls++;
                        vatCrowdRenderedThisFrame = true;
                    }
                }
            }
        }

        // =========================================================================
        // Pass 2.55: Planar Reflection & Animated Water Surfaces (UE5 / HDRP standard)
        // Zero overhead when no active PlanarReflectionComponent exists in scene.
        // =========================================================================
        if (scene) {
            auto prView = scene->GetRegistry().view<PlanarReflectionComponent, TransformComponent>();
            bool hasActivePlanar = false;
            for (auto e : prView) {
                if (scene->GetRegistry().all_of<TagComponent>(e) && !scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                if (prView.get<PlanarReflectionComponent>(e).Enabled) {
                    hasActivePlanar = true;
                    break;
                }
            }

            if (hasActivePlanar && targetFb) {
                GPUProfileScope scopePlanar("Planar Reflections & Water");

                struct PlanarReflectionCBData {
                    glm::mat4 ViewProj;
                    glm::mat4 InvViewProj;
                    glm::mat4 Model;
                    glm::mat4 ReflectionViewProj;
                    glm::vec4 CameraPosAndTime;
                    glm::vec4 SunDirAndIntensity;
                    glm::vec4 SunColorAndRoughness;
                    glm::vec4 WaterTintAndOpacity;
                    glm::vec4 Params0;
                    glm::vec4 Params1;
                    glm::vec4 PlaneSizeAndScreen;
                    glm::vec4 ClipPlane;
                    glm::vec4 DepthParams;
                    glm::vec4 LocalLightPos[4];
                    glm::vec4 LocalLightColor[4];
                    glm::vec4 FoamColorAndWidth;
                    glm::vec4 UnderwaterColorAndDensity;
                    glm::vec4 FoamAndUnderwaterFlags;
                };

                struct PlanarObjectCBData {
                    glm::mat4 Model;
                    glm::vec4 BaseColorAndEmissiveInt;
                    glm::vec4 EmissiveAndUseAlbedo;
                };

                if (!m_Impl->PlanarReflectionCB) {
                    nvrhi::BufferDesc cbDesc;
                    cbDesc.byteSize = sizeof(PlanarReflectionCBData);
                    cbDesc.isConstantBuffer = true;
                    cbDesc.isVolatile = true;
                    cbDesc.maxVersions = 16;
                    cbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
                    cbDesc.keepInitialState = true;
                    cbDesc.debugName = "NVRHI_PlanarReflectionCB";
                    m_Impl->PlanarReflectionCB = dev->createBuffer(cbDesc);
                }

                if (!m_Impl->PlanarObjectCB) {
                    nvrhi::BufferDesc objCbDesc;
                    objCbDesc.byteSize = sizeof(PlanarObjectCBData);
                    objCbDesc.isConstantBuffer = true;
                    objCbDesc.isVolatile = true;
                    objCbDesc.maxVersions = 512;
                    objCbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
                    objCbDesc.keepInitialState = true;
                    objCbDesc.debugName = "NVRHI_PlanarObjectCB";
                    m_Impl->PlanarObjectCB = dev->createBuffer(objCbDesc);
                }

                if (!m_Impl->PlanarReflectionVS || !m_Impl->PlanarReflectionPS || !m_Impl->PlanarCaptureVS || !m_Impl->PlanarCapturePS || !m_Impl->PlanarUnderwaterVS || !m_Impl->PlanarUnderwaterPS) {
                    const std::string hlslSource = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/PlanarReflection.hlsl", EmbeddedShaders::PlanarReflection);
                    if (!hlslSource.empty()) {
                        const auto backend = NVRHIContext::GetBackend();
                        ShaderCompileOptions opt;
                        opt.source = hlslSource;
                        opt.targetBackend = backend;

                        opt.entryPoint = "planarVS";
                        opt.stage = nvrhi::ShaderType::Vertex;
                        opt.debugName = "PlanarReflection_VS";
                        m_Impl->PlanarReflectionVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);

                        opt.entryPoint = "planarPS";
                        opt.stage = nvrhi::ShaderType::Pixel;
                        opt.debugName = "PlanarReflection_PS";
                        m_Impl->PlanarReflectionPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);

                        opt.entryPoint = "planarCaptureVS";
                        opt.stage = nvrhi::ShaderType::Vertex;
                        opt.debugName = "PlanarCapture_VS";
                        m_Impl->PlanarCaptureVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);

                        opt.entryPoint = "planarCapturePS";
                        opt.stage = nvrhi::ShaderType::Pixel;
                        opt.debugName = "PlanarCapture_PS";
                        m_Impl->PlanarCapturePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);

                        opt.entryPoint = "planarUnderwaterVS";
                        opt.stage = nvrhi::ShaderType::Vertex;
                        opt.debugName = "PlanarUnderwater_VS";
                        m_Impl->PlanarUnderwaterVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);

                        opt.entryPoint = "planarUnderwaterPS";
                        opt.stage = nvrhi::ShaderType::Pixel;
                        opt.debugName = "PlanarUnderwater_PS";
                        m_Impl->PlanarUnderwaterPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
                    }
                }

                // Allocate half-resolution offscreen reflection RT + D32 depth buffer
                const uint32_t fullW = std::max(viewport->GetWidth(), 1u);
                const uint32_t fullH = std::max(viewport->GetHeight(), 1u);
                const uint32_t reflW = std::max(fullW / 2u, 128u);
                const uint32_t reflH = std::max(fullH / 2u, 128u);
                if (!m_Impl->PlanarReflectionColorTex || m_Impl->PlanarReflectionWidth != reflW || m_Impl->PlanarReflectionHeight != reflH) {
                    m_Impl->PlanarReflectionFB = nullptr;
                    m_Impl->PlanarReflectionColorTex = nullptr;
                    m_Impl->PlanarReflectionDepthTex = nullptr;
                    m_Impl->PlanarCapturePipeline = nullptr;
                    m_Impl->PlanarReflectionBindingSet = nullptr;

                    nvrhi::TextureDesc colDesc;
                    colDesc.width = reflW;
                    colDesc.height = reflH;
                    colDesc.format = nvrhi::Format::RGBA16_FLOAT;
                    colDesc.dimension = nvrhi::TextureDimension::Texture2D;
                    colDesc.isRenderTarget = true;
                    colDesc.isShaderResource = true;
                    colDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                    colDesc.keepInitialState = true;
                    colDesc.debugName = "NVRHI_PlanarReflectionColor";
                    m_Impl->PlanarReflectionColorTex = dev->createTexture(colDesc);

                    nvrhi::TextureDesc dDesc;
                    dDesc.width = reflW;
                    dDesc.height = reflH;
                    dDesc.format = nvrhi::Format::D32;
                    dDesc.dimension = nvrhi::TextureDimension::Texture2D;
                    dDesc.isRenderTarget = true;
                    dDesc.isShaderResource = false;
                    dDesc.initialState = nvrhi::ResourceStates::DepthWrite;
                    dDesc.keepInitialState = true;
                    dDesc.debugName = "NVRHI_PlanarReflectionDepth";
                    m_Impl->PlanarReflectionDepthTex = dev->createTexture(dDesc);

                    if (m_Impl->PlanarReflectionColorTex && m_Impl->PlanarReflectionDepthTex) {
                        nvrhi::FramebufferDesc fbDesc;
                        fbDesc.addColorAttachment(m_Impl->PlanarReflectionColorTex.Get());
                        fbDesc.setDepthAttachment(m_Impl->PlanarReflectionDepthTex.Get());
                        m_Impl->PlanarReflectionFB = dev->createFramebuffer(fbDesc);
                    }
                    m_Impl->PlanarReflectionWidth = reflW;
                    m_Impl->PlanarReflectionHeight = reflH;
                }

                if (!m_Impl->PlanarReflectionBindingLayout) {
                    nvrhi::BindingLayoutDesc layoutDesc;
                    layoutDesc.visibility = nvrhi::ShaderType::All;
                    layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // PlanarReflectionCB
                    layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));            // g_ReflectionTex
                    layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));            // g_PrefilterMap
                    layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));            // g_SceneDepthTex
                    layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // g_LinearSampler
                    layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));                // g_PointSampler (D32 depth)
                    m_Impl->PlanarReflectionBindingLayout = CreateBindingLayout(dev, layoutDesc);
                }

                if (!m_Impl->PlanarCaptureBindingLayout) {
                    nvrhi::BindingLayoutDesc capLayout;
                    capLayout.visibility = nvrhi::ShaderType::All;
                    capLayout.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // PlanarReflectionCB
                    capLayout.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1)); // PlanarObjectCB
                    capLayout.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));            // g_ObjAlbedoTex
                    capLayout.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // g_LinearSampler
                    m_Impl->PlanarCaptureBindingLayout = CreateBindingLayout(dev, capLayout);
                }

                if (m_Impl->PlanarCaptureVS && m_Impl->PlanarCapturePS && m_Impl->PlanarCaptureBindingLayout &&
                    m_Impl->PlanarReflectionFB && m_Impl->InputLayout && !m_Impl->PlanarCapturePipeline)
                {
                    nvrhi::GraphicsPipelineDesc capDesc;
                    capDesc.setInputLayout(m_Impl->InputLayout.Get());
                    capDesc.setVertexShader(m_Impl->PlanarCaptureVS.Get());
                    capDesc.setPixelShader(m_Impl->PlanarCapturePS.Get());
                    capDesc.addBindingLayout(m_Impl->PlanarCaptureBindingLayout.Get());
                    capDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                    nvrhi::RenderState rs;
                    rs.rasterState.setCullNone();
                    rs.depthStencilState.setDepthTestEnable(true);
                    rs.depthStencilState.setDepthWriteEnable(true);
                    rs.depthStencilState.setDepthFunc(nvrhi::ComparisonFunc::LessOrEqual);
                    capDesc.setRenderState(rs);
                    m_Impl->PlanarCapturePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                        dev, capDesc, m_Impl->PlanarReflectionFB->getFramebufferInfo(), 0x504C414E43415054ULL
                    );
                }

                if (m_Impl->PlanarReflectionVS && m_Impl->PlanarReflectionPS && m_Impl->PlanarReflectionBindingLayout &&
                    (!m_Impl->PlanarReflectionPipeline || !(m_Impl->PlanarReflectionFbInfo == targetFb->getFramebufferInfo())))
                {
                    nvrhi::GraphicsPipelineDesc pipeDesc;
                    pipeDesc.setVertexShader(m_Impl->PlanarReflectionVS.Get());
                    pipeDesc.setPixelShader(m_Impl->PlanarReflectionPS.Get());
                    pipeDesc.addBindingLayout(m_Impl->PlanarReflectionBindingLayout.Get());
                    pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                    nvrhi::RenderState rs;
                    rs.rasterState.setCullNone();
                    // targetFb has no depth target; depth occlusion is handled manually in planarPS via g_SceneDepthTex.
                    rs.depthStencilState.setDepthTestEnable(false);
                    rs.depthStencilState.setDepthWriteEnable(false);
                    rs.blendState.targets[0].setBlendEnable(true);
                    rs.blendState.targets[0].setSrcBlend(nvrhi::BlendFactor::SrcAlpha);
                    rs.blendState.targets[0].setDestBlend(nvrhi::BlendFactor::InvSrcAlpha);
                    rs.blendState.targets[0].setBlendOp(nvrhi::BlendOp::Add);
                    rs.blendState.targets[0].setSrcBlendAlpha(nvrhi::BlendFactor::Zero);
                    rs.blendState.targets[0].setDestBlendAlpha(nvrhi::BlendFactor::One);
                    rs.blendState.targets[0].setBlendOpAlpha(nvrhi::BlendOp::Add);
                    pipeDesc.setRenderState(rs);

                    m_Impl->PlanarReflectionFbInfo = targetFb->getFramebufferInfo();
                    m_Impl->PlanarReflectionPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                        dev, pipeDesc, m_Impl->PlanarReflectionFbInfo, 0x504C414E41525245ULL
                    );
                    m_Impl->PlanarUnderwaterPipeline = nullptr;
                }

                if (m_Impl->PlanarUnderwaterVS && m_Impl->PlanarUnderwaterPS && m_Impl->PlanarReflectionBindingLayout && !m_Impl->PlanarUnderwaterPipeline) {
                    nvrhi::GraphicsPipelineDesc uwDesc;
                    uwDesc.setVertexShader(m_Impl->PlanarUnderwaterVS.Get());
                    uwDesc.setPixelShader(m_Impl->PlanarUnderwaterPS.Get());
                    uwDesc.addBindingLayout(m_Impl->PlanarReflectionBindingLayout.Get());
                    uwDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
                    nvrhi::RenderState rs;
                    rs.rasterState.setCullNone();
                    rs.depthStencilState.setDepthTestEnable(false);
                    rs.depthStencilState.setDepthWriteEnable(false);
                    rs.blendState.targets[0].setBlendEnable(true);
                    rs.blendState.targets[0].setSrcBlend(nvrhi::BlendFactor::SrcAlpha);
                    rs.blendState.targets[0].setDestBlend(nvrhi::BlendFactor::InvSrcAlpha);
                    rs.blendState.targets[0].setBlendOp(nvrhi::BlendOp::Add);
                    rs.blendState.targets[0].setSrcBlendAlpha(nvrhi::BlendFactor::Zero);
                    rs.blendState.targets[0].setDestBlendAlpha(nvrhi::BlendFactor::One);
                    rs.blendState.targets[0].setBlendOpAlpha(nvrhi::BlendOp::Add);
                    uwDesc.setRenderState(rs);
                    m_Impl->PlanarUnderwaterPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                        dev, uwDesc, targetFb->getFramebufferInfo(), 0x504C414E55575452ULL
                    );
                }

                nvrhi::ITexture* prefilterTex = m_Impl->CurrentBoundPrefilter ? m_Impl->CurrentBoundPrefilter : m_Impl->PrefilterEnvTexture.Get();
                nvrhi::ITexture* sceneDepthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());
                nvrhi::ITexture* reflColorTex = m_Impl->PlanarReflectionColorTex ? m_Impl->PlanarReflectionColorTex.Get() : m_Impl->DefaultBlackTexture.Get();

                if (m_Impl->PlanarReflectionBindingLayout && m_Impl->PlanarReflectionCB &&
                    (!m_Impl->PlanarReflectionBindingSet ||
                     m_Impl->PlanarReflectionCachedPrefilter != prefilterTex ||
                     m_Impl->PlanarReflectionCachedDepth != sceneDepthTex ||
                     m_Impl->PlanarReflectionCachedColor != reflColorTex))
                {
                    nvrhi::BindingSetDesc setDesc;
                    setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->PlanarReflectionCB.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, reflColorTex));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, prefilterTex ? prefilterTex : m_Impl->DefaultBlackTexture.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, sceneDepthTex));
                    setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                    setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get()));
                    m_Impl->PlanarReflectionBindingSet = dev->createBindingSet(setDesc, m_Impl->PlanarReflectionBindingLayout.Get());
                    m_Impl->PlanarReflectionCachedPrefilter = prefilterTex;
                    m_Impl->PlanarReflectionCachedDepth = sceneDepthTex;
                    m_Impl->PlanarReflectionCachedColor = reflColorTex;
                }

                if (m_Impl->PlanarReflectionPipeline && m_Impl->PlanarReflectionBindingSet && m_Impl->PlanarReflectionCB) {
                    const float vpW = static_cast<float>(fullW);
                    const float vpH = static_cast<float>(fullH);
                    const glm::mat4 curVP = proj * view;
                    const glm::mat4 curInvVP = glm::inverse(curVP);
                    const bool hasSceneDepth = (m_Impl->GBufferDepth != nullptr || m_Impl->HDRSceneDepthTexture != nullptr);

                    auto getCaptureBindingSet = [&](nvrhi::ITexture* tex) -> nvrhi::BindingSetHandle {
                        nvrhi::ITexture* key = tex ? tex : m_Impl->DefaultWhiteTexture.Get();
                        auto it = m_Impl->PlanarCaptureBindingSetCache.find(key);
                        if (it != m_Impl->PlanarCaptureBindingSetCache.end()) return it->second;
                        if (!m_Impl->PlanarCaptureBindingLayout || !m_Impl->PlanarObjectCB) return nullptr;
                        nvrhi::BindingSetDesc cDesc;
                        cDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->PlanarReflectionCB.Get()));
                        cDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_Impl->PlanarObjectCB.Get()));
                        cDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, key));
                        cDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
                        auto bs = dev->createBindingSet(cDesc, m_Impl->PlanarCaptureBindingLayout.Get());
                        if (bs) m_Impl->PlanarCaptureBindingSetCache[key] = bs;
                        return bs;
                    };

                    for (auto e : prView) {
                        if (scene->GetRegistry().all_of<TagComponent>(e) && !scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                        const auto& pr = prView.get<PlanarReflectionComponent>(e);
                        if (!pr.Enabled) continue;

                        const glm::mat4 worldMat = scene->GetRenderTransform(e);
                        const glm::vec3 planePos = glm::vec3(worldMat[3]);
                        const glm::vec3 planeN = glm::normalize(glm::vec3(worldMat * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)));
                        const float d = -glm::dot(planeN, planePos);

                        // Householder mirror reflection matrix across plane (planeN, d)
                        glm::mat4 reflectMat(1.0f);
                        reflectMat[0][0] = 1.0f - 2.0f * planeN.x * planeN.x;
                        reflectMat[1][0] = -2.0f * planeN.x * planeN.y;
                        reflectMat[2][0] = -2.0f * planeN.x * planeN.z;
                        reflectMat[3][0] = -2.0f * planeN.x * d;
                        reflectMat[0][1] = -2.0f * planeN.y * planeN.x;
                        reflectMat[1][1] = 1.0f - 2.0f * planeN.y * planeN.y;
                        reflectMat[2][1] = -2.0f * planeN.y * planeN.z;
                        reflectMat[3][1] = -2.0f * planeN.y * d;
                        reflectMat[0][2] = -2.0f * planeN.z * planeN.x;
                        reflectMat[1][2] = -2.0f * planeN.z * planeN.y;
                        reflectMat[2][2] = 1.0f - 2.0f * planeN.z * planeN.z;
                        reflectMat[3][2] = -2.0f * planeN.z * d;

                        const bool doCapture = pr.UseRealPlanarCapture &&
                            m_Impl->PlanarCapturePipeline &&
                            m_Impl->PlanarReflectionFB &&
                            m_Impl->PlanarReflectionColorTex &&
                            m_Impl->PlanarObjectCB;

                        PlanarReflectionCBData cb{};
                        cb.ViewProj = curVP;
                        cb.InvViewProj = curInvVP;
                        cb.Model = worldMat;
                        cb.ReflectionViewProj = curVP * reflectMat;
                        cb.CameraPosAndTime = glm::vec4(camPos, m_Impl->TotalTime);
                        cb.SunDirAndIntensity = glm::vec4(sunDir, sunIntensity);
                        cb.SunColorAndRoughness = glm::vec4(sunColor, pr.Roughness);
                        cb.WaterTintAndOpacity = glm::vec4(pr.WaterTint, pr.Opacity);
                        cb.Params0 = glm::vec4(pr.Reflectivity, pr.IsWater ? 1.0f : 0.0f, pr.WaveStrength, pr.WaveSpeed);
                        cb.Params1 = glm::vec4(pr.WaveScale, pr.NormalDistortion, pr.FresnelPower, doCapture ? 1.0f : 0.0f);
                        cb.PlaneSizeAndScreen = glm::vec4(pr.PlaneSize.x, pr.PlaneSize.y, 1.0f / vpW, 1.0f / vpH);
                        cb.ClipPlane = glm::vec4(planeN, d);
                        uint32_t localLightCount = 0;
                        auto ptView = scene->GetRegistry().view<PointLightComponent, TransformComponent>();
                        for (auto pe : ptView) {
                            if (localLightCount >= 4) break;
                            if (scene->GetRegistry().all_of<TagComponent>(pe) && !scene->GetRegistry().get<TagComponent>(pe).IsVisible) continue;
                            const auto& pl = ptView.get<PointLightComponent>(pe);
                            const glm::vec3 pPos = glm::vec3(scene->GetRenderTransform(pe)[3]);
                            cb.LocalLightPos[localLightCount] = glm::vec4(pPos, pl.Radius > 0.1f ? pl.Radius : 12.0f);
                            cb.LocalLightColor[localLightCount] = glm::vec4(pl.Color, pl.Intensity);
                            ++localLightCount;
                        }
                        cb.DepthParams = glm::vec4(hasSceneDepth ? 1.0f : 0.0f, 0.0f, 1.6f, static_cast<float>(localLightCount));

                        // Check if camera is submerged beneath this water plane (within XZ bounds)
                        const glm::vec3 camLocal = glm::vec3(glm::inverse(worldMat) * glm::vec4(camPos, 1.0f));
                        const bool isSubmerged = pr.IsWater && pr.EnableUnderwaterTint &&
                            (camPos.y < planePos.y - 0.02f) &&
                            (std::abs(camLocal.x) <= pr.PlaneSize.x * 0.5f) &&
                            (std::abs(camLocal.z) <= pr.PlaneSize.y * 0.5f);

                        cb.FoamColorAndWidth = glm::vec4(pr.FoamColor, pr.FoamWidth);
                        cb.UnderwaterColorAndDensity = glm::vec4(pr.UnderwaterColor, pr.UnderwaterFogDensity);
                        cb.FoamAndUnderwaterFlags = glm::vec4(pr.FoamIntensity, isSubmerged ? 1.0f : 0.0f, planePos.y, 0.0f);
                        cl->writeBuffer(m_Impl->PlanarReflectionCB.Get(), &cb, sizeof(cb));

                        // Pass A: Render mirrored scene into half-res PlanarReflectionColorTex
                        if (doCapture) {
                            cl->clearTextureFloat(m_Impl->PlanarReflectionColorTex.Get(), nvrhi::AllSubresources, nvrhi::Color(0.0f, 0.0f, 0.0f, 0.0f));
                            cl->clearDepthStencilTexture(m_Impl->PlanarReflectionDepthTex.Get(), nvrhi::AllSubresources, true, 1.0f, false, 0);

                            auto& reg = scene->GetRegistry();
                            auto capVP = nvrhi::ViewportState().addViewportAndScissorRect(nvrhi::Viewport(float(reflW), float(reflH)));

                            // Capture Static Meshes
                            auto meshView = reg.view<MeshRendererComponent, TransformComponent>();
                            for (auto me : meshView) {
                                if (reg.all_of<TagComponent>(me) && !reg.get<TagComponent>(me).IsVisible) continue;
                                auto& mrc = meshView.get<MeshRendererComponent>(me);
                                Ref<Mesh> mesh = mrc.MeshCached ? mrc.MeshCached : (mrc.MeshData != 0 ? AssetManager::GetMesh(mrc.MeshData) : m_Impl->DefaultCubeMesh);
                                if (!mesh) continue;
                                MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
                                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) continue;

                                PlanarObjectCBData obj{};
                                obj.Model = scene->GetRenderTransform(me);
                                obj.BaseColorAndEmissiveInt = glm::vec4(0.85f, 0.85f, 0.85f, 0.0f);
                                obj.EmissiveAndUseAlbedo = glm::vec4(0.0f, 0.0f, 0.0f, 0.0f);
                                nvrhi::ITexture* albTex = m_Impl->DefaultWhiteTexture.Get();
                                if (auto mat = ResolveSubmeshMaterial(mrc, 0)) {
                                    glm::vec4 bc = mat->GetColor("BaseColor", mat->GetColor("AlbedoColor", glm::vec4(1.0f)));
                                    glm::vec4 em = mat->GetColor("EmissionColor", glm::vec4(0.0f));
                                    float emI = mat->GetScalar("EmissionIntensity", 0.0f);
                                    obj.BaseColorAndEmissiveInt = glm::vec4(bc.r, bc.g, bc.b, emI);
                                    obj.EmissiveAndUseAlbedo = glm::vec4(em.r, em.g, em.b, 0.0f);
                                    AssetHandle hAlb = mat->GetTexture("AlbedoMap");
                                    if (!hAlb) hAlb = mat->GetTexture("BaseColorMap");
                                    if (hAlb != 0) {
                                        if (auto t = GetOrCreateTexture(hAlb, cl, true)) {
                                            albTex = t.Get();
                                            obj.EmissiveAndUseAlbedo.w = 1.0f;
                                        }
                                    }
                                }
                                auto bs = getCaptureBindingSet(albTex);
                                if (!bs) continue;
                                cl->writeBuffer(m_Impl->PlanarObjectCB.Get(), &obj, sizeof(obj));

                                nvrhi::GraphicsState cst;
                                cst.setPipeline(m_Impl->PlanarCapturePipeline.Get());
                                cst.setFramebuffer(m_Impl->PlanarReflectionFB.Get());
                                cst.setViewport(capVP);
                                cst.addBindingSet(bs.Get());
                                cst.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                                cst.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                                cl->setGraphicsState(cst);
                                nvrhi::DrawArguments dargs;
                                dargs.setVertexCount(geom.indexCount);
                                dargs.setInstanceCount(1);
                                cl->drawIndexed(dargs);
                                m_Impl->Stats.drawCalls++;
                            }

                            // Capture Skeletal Characters (shared base mesh)
                            auto skelView = reg.view<SkeletalMeshComponent, TransformComponent>();
                            for (auto se : skelView) {
                                if (reg.all_of<TagComponent>(se) && !reg.get<TagComponent>(se).IsVisible) continue;
                                auto& sm = skelView.get<SkeletalMeshComponent>(se);
                                Ref<Mesh> baseSkel = sm.MeshCached ? sm.MeshCached : (sm.MeshData != 0 ? AssetManager::GetMesh(sm.MeshData) : nullptr);
                                if (!baseSkel) continue;
                                MeshGeometryGPU geom = GetOrCreateMeshGeometry(baseSkel, cl);
                                if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) continue;

                                auto bs = getCaptureBindingSet(m_Impl->DefaultWhiteTexture.Get());
                                if (!bs) continue;
                                PlanarObjectCBData obj{};
                                obj.Model = scene->GetRenderTransform(se);
                                obj.BaseColorAndEmissiveInt = glm::vec4(0.85f, 0.72f, 0.58f, 0.0f);
                                obj.EmissiveAndUseAlbedo = glm::vec4(0.0f);
                                cl->writeBuffer(m_Impl->PlanarObjectCB.Get(), &obj, sizeof(obj));

                                nvrhi::GraphicsState cst;
                                cst.setPipeline(m_Impl->PlanarCapturePipeline.Get());
                                cst.setFramebuffer(m_Impl->PlanarReflectionFB.Get());
                                cst.setViewport(capVP);
                                cst.addBindingSet(bs.Get());
                                cst.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
                                cst.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));
                                cl->setGraphicsState(cst);
                                nvrhi::DrawArguments dargs;
                                dargs.setVertexCount(geom.indexCount);
                                dargs.setInstanceCount(1);
                                cl->drawIndexed(dargs);
                                m_Impl->Stats.drawCalls++;
                            }

                            // Capture VAT Instanced Crowds in 1 single draw call so stadium fans
                            // appear accurately in the water planar reflection as well as refraction!
                            if (vatCrowdRenderedThisFrame &&
                                m_Impl->VATCrowdVS && m_Impl->VATCrowdPS && m_Impl->VATCrowdBindingLayout &&
                                m_Impl->VATCrowdVB && m_Impl->VATCrowdIB && m_Impl->VATCrowdCB &&
                                m_Impl->VATCrowdBindingSet && m_Impl->VATCrowdCachedInstanceCount > 0 &&
                                m_Impl->PlanarReflectionFB) {
                                const auto& reflFbInfo = m_Impl->PlanarReflectionFB->getFramebufferInfo();
                                if (!m_Impl->VATCrowdReflectionPipeline || m_Impl->VATCrowdReflectionFbInfo != reflFbInfo) {
                                    nvrhi::VertexAttributeDesc vatAttrs[2];
                                    vatAttrs[0].name = "POSITION"; vatAttrs[0].format = nvrhi::Format::RGB32_FLOAT; vatAttrs[0].offset = 0; vatAttrs[0].elementStride = sizeof(float) * 6;
                                    vatAttrs[1].name = "NORMAL";   vatAttrs[1].format = nvrhi::Format::RGB32_FLOAT; vatAttrs[1].offset = sizeof(float) * 3; vatAttrs[1].elementStride = sizeof(float) * 6;
                                    auto vatReflIL = dev->createInputLayout(vatAttrs, 2, m_Impl->VATCrowdVS.Get());

                                    nvrhi::GraphicsPipelineDesc rpDesc;
                                    rpDesc.inputLayout = vatReflIL;
                                    rpDesc.VS = m_Impl->VATCrowdVS;
                                    rpDesc.PS = m_Impl->VATCrowdPS;
                                    rpDesc.primType = nvrhi::PrimitiveType::TriangleList;
                                    rpDesc.bindingLayouts = { m_Impl->VATCrowdBindingLayout };
                                    rpDesc.renderState.rasterState.setCullNone();
                                    rpDesc.renderState.depthStencilState.depthTestEnable = true;
                                    rpDesc.renderState.depthStencilState.depthWriteEnable = true;
                                    rpDesc.renderState.depthStencilState.depthFunc = nvrhi::ComparisonFunc::LessOrEqual;
                                    m_Impl->VATCrowdReflectionPipeline = dev->createGraphicsPipeline(rpDesc, reflFbInfo);
                                    m_Impl->VATCrowdReflectionFbInfo = reflFbInfo;
                                }

                                if (m_Impl->VATCrowdReflectionPipeline) {
                                    struct CrowdReflCBData {
                                        glm::mat4 ViewProj;
                                        glm::vec4 TimeParams;
                                        glm::vec4 SunDir;
                                    } reflCb{};
                                    reflCb.ViewProj = cb.ReflectionViewProj;
                                    reflCb.TimeParams = glm::vec4(m_Impl->TotalTime, std::max(0.1f, m_Impl->VATCrowdActiveDuration), static_cast<float>(m_Impl->VATCrowdActiveVertexCount), static_cast<float>(m_Impl->VATCrowdActiveFrameCount));
                                    reflCb.SunDir = glm::vec4(glm::normalize(-sunDir), 0.0f);
                                    cl->writeBuffer(m_Impl->VATCrowdCB.Get(), &reflCb, sizeof(reflCb));

                                    nvrhi::GraphicsState vst;
                                    vst.setPipeline(m_Impl->VATCrowdReflectionPipeline.Get());
                                    vst.setFramebuffer(m_Impl->PlanarReflectionFB.Get());
                                    vst.setViewport(capVP);
                                    vst.addBindingSet(m_Impl->VATCrowdBindingSet.Get());
                                    vst.addVertexBuffer(nvrhi::VertexBufferBinding{ m_Impl->VATCrowdVB.Get(), 0, 0 });
                                    vst.setIndexBuffer(nvrhi::IndexBufferBinding{ m_Impl->VATCrowdIB.Get(), nvrhi::Format::R32_UINT, 0 });
                                    cl->setGraphicsState(vst);

                                    nvrhi::DrawArguments vargs;
                                    vargs.setVertexCount(m_Impl->VATCrowdIndexCount);
                                    vargs.setInstanceCount(m_Impl->VATCrowdCachedInstanceCount);
                                    cl->drawIndexed(vargs);
                                    m_Impl->Stats.drawCalls++;
                                }
                            }

                            // NVRHI automatic state tracking transitions PlanarReflectionColorTex -> ShaderResource for Pass B
                        }

                        // Pass B: Composite water / mirror plane onto HDR target
                        cl->writeBuffer(m_Impl->PlanarReflectionCB.Get(), &cb, sizeof(cb));
                        nvrhi::GraphicsState st;
                        st.setPipeline(m_Impl->PlanarReflectionPipeline.Get());
                        st.setFramebuffer(targetFb);
                        st.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(nvrhi::Viewport(vpW, vpH)));
                        st.addBindingSet(m_Impl->PlanarReflectionBindingSet.Get());
                        cl->setGraphicsState(st);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(6);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;

                        // Pass C: Fullscreen underwater absorption tint, Beer-Lambert fog & caustic shimmer
                        if (isSubmerged && m_Impl->PlanarUnderwaterPipeline) {
                            nvrhi::GraphicsState uwSt;
                            uwSt.setPipeline(m_Impl->PlanarUnderwaterPipeline.Get());
                            uwSt.setFramebuffer(targetFb);
                            uwSt.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(nvrhi::Viewport(vpW, vpH)));
                            uwSt.addBindingSet(m_Impl->PlanarReflectionBindingSet.Get());
                            cl->setGraphicsState(uwSt);

                            nvrhi::DrawArguments uwArgs;
                            uwArgs.setVertexCount(3);
                            uwArgs.setInstanceCount(1);
                            cl->draw(uwArgs);
                            m_Impl->Stats.drawCalls++;
                        }
                    }
                }
            }
        }

        // =========================================================================
        // Pass 2.6: GPU Particle Simulation & Rendering (Sparks, Smoke, Fire, Rain)
        // =========================================================================
        if (m_Impl->GPUParticlesEnabled && scene) {
            auto pView = scene->GetRegistry().view<ParticleEmitterComponent, TransformComponent>();
            bool hasActiveEmitter = false;
            for (auto e : pView) {
                if (scene->GetRegistry().all_of<TagComponent>(e) && !scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                if (pView.get<ParticleEmitterComponent>(e).Active) {
                    hasActiveEmitter = true;
                    break;
                }
            }

            if (hasActiveEmitter) {
                GPUProfileScope scopeParticles("GPU Particles & VFX");
                m_Impl->ActiveParticleEmittersThisFrame.clear();
                m_Impl->Stats.activeParticles = 0;
                nvrhi::ITexture* particleDepthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());
                for (auto e : pView) {
                    if (scene->GetRegistry().all_of<TagComponent>(e) && !scene->GetRegistry().get<TagComponent>(e).IsVisible) continue;
                    const auto& [emitter, tc] = pView.get<ParticleEmitterComponent, TransformComponent>(e);
                    if (!emitter.Active) continue;

                    glm::mat4 worldMat = scene->GetRenderTransform(e);
                    glm::vec3 emitPos = glm::vec3(worldMat[3]);
                    DispatchParticleSimulation(
                        cl, particleDepthTex, view, proj, camPos,
                        viewport->GetWidth(), viewport->GetHeight(),
                        deltaTime, emitter, emitPos,
                        static_cast<uint64_t>(e)
                    );
                }

                RenderParticles(
                    cl, targetFb, particleDepthTex, view, proj, camPos,
                    viewport->GetWidth(), viewport->GetHeight()
                );
            } else {
                m_Impl->Stats.activeParticles = 0;
            }
        } else {
            m_Impl->Stats.activeParticles = 0;
        }

        // =========================================================================
        // Pass 2.62: Generic Arc-Interpolated Ribbon Trail VFX (Rigmatik-compatible)
        // Reusable for sword slashes, car taillight ribbons, ball trails, & spells.
        // Zero overhead when no RibbonTrailComponent exists in the scene.
        // =========================================================================
        if (scene && targetFb) {
            auto rtView = scene->GetRegistry().view<RibbonTrailComponent, TransformComponent>();
            bool anyRibbon = false;
            for (auto e : rtView) {
                if (rtView.get<RibbonTrailComponent>(e).Enabled) { anyRibbon = true; break; }
            }

            if (anyRibbon) {
                GPUProfileScope scopeRibbon("Ribbon Trails");
                const float dt = (m_Impl->RibbonTrailPrevTime >= 0.0f)
                    ? std::clamp(m_Impl->TotalTime - m_Impl->RibbonTrailPrevTime, 0.0f, 0.1f)
                    : 0.016f;
                m_Impl->RibbonTrailPrevTime = m_Impl->TotalTime;

                // Lazily compile RibbonTrail.hlsl (cached in DerivedDataCache)
                if (!m_Impl->RibbonTrailVS || !m_Impl->RibbonTrailPS) {
                    const std::string hlslSrc = LoadNVRHIHLSLSource("EngineContent/Shaders/NVRHI/RibbonTrail.hlsl", EmbeddedShaders::RibbonTrail);
                    if (!hlslSrc.empty()) {
                        const auto backend = NVRHIContext::GetBackend();
                        ShaderCompileOptions vsOpt; vsOpt.source = hlslSrc; vsOpt.entryPoint = "VSMain"; vsOpt.stage = nvrhi::ShaderType::Vertex; vsOpt.targetBackend = backend; vsOpt.debugName = "RibbonTrail_VS";
                        ShaderCompileOptions psOpt; psOpt.source = hlslSrc; psOpt.entryPoint = "PSMain"; psOpt.stage = nvrhi::ShaderType::Pixel;  psOpt.targetBackend = backend; psOpt.debugName = "RibbonTrail_PS";
                        const auto vsRes = NVRHIShaderCompiler::Compile(vsOpt);
                        const auto psRes = NVRHIShaderCompiler::Compile(psOpt);
                        if (vsRes.success && psRes.success) {
                            m_Impl->RibbonTrailVS = dev->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Vertex).setEntryName("VSMain"), vsRes.bytecode.data(), vsRes.bytecode.size());
                            m_Impl->RibbonTrailPS = dev->createShader(nvrhi::ShaderDesc().setShaderType(nvrhi::ShaderType::Pixel).setEntryName("PSMain"),  psRes.bytecode.data(), psRes.bytecode.size());
                        }
                    }
                }

                if (!m_Impl->RibbonTrailCB) {
                    nvrhi::BufferDesc cbDesc;
                    cbDesc.byteSize = sizeof(glm::mat4) + sizeof(glm::vec4) * 6;
                    cbDesc.isConstantBuffer = true;
                    cbDesc.isVolatile = true;
                    cbDesc.maxVersions = 64;
                    cbDesc.debugName = "RibbonTrailCB";
                    m_Impl->RibbonTrailCB = dev->createBuffer(cbDesc);
                }

                if (!m_Impl->RibbonTrailBindingLayout) {
                    nvrhi::BindingLayoutDesc lDesc;
                    lDesc.setVisibility(nvrhi::ShaderType::All);
                    lDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
                    m_Impl->RibbonTrailBindingLayout = dev->createBindingLayout(lDesc);
                }

                if (!m_Impl->RibbonTrailBindingSet && m_Impl->RibbonTrailBindingLayout && m_Impl->RibbonTrailCB) {
                    nvrhi::BindingSetDesc bsDesc;
                    bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->RibbonTrailCB.Get()));
                    m_Impl->RibbonTrailBindingSet = dev->createBindingSet(bsDesc, m_Impl->RibbonTrailBindingLayout.Get());
                }

                // Pair HDRSceneColor + GBufferDepth in Deferred mode for accurate occlusion behind walls/actors
                nvrhi::IFramebuffer* rtFb = targetFb;
                if (m_Impl->RenderPath == NVRHIRenderPath::Deferred && m_Impl->HDRSceneColorTexture && m_Impl->GBufferDepth) {
                    if (!m_Impl->RibbonTrailFB ||
                        m_Impl->RibbonTrailCachedColor != m_Impl->HDRSceneColorTexture.Get() ||
                        m_Impl->RibbonTrailCachedDepth != m_Impl->GBufferDepth.Get()) {
                        nvrhi::FramebufferDesc fbDesc;
                        fbDesc.addColorAttachment(m_Impl->HDRSceneColorTexture.Get());
                        fbDesc.setDepthAttachment(m_Impl->GBufferDepth.Get());
                        m_Impl->RibbonTrailFB = dev->createFramebuffer(fbDesc);
                        m_Impl->RibbonTrailCachedColor = m_Impl->HDRSceneColorTexture.Get();
                        m_Impl->RibbonTrailCachedDepth = m_Impl->GBufferDepth.Get();
                    }
                    if (m_Impl->RibbonTrailFB) {
                        rtFb = m_Impl->RibbonTrailFB.Get();
                    }
                }

                const auto& rtFbInfo = rtFb->getFramebufferInfo();
                if (m_Impl->RibbonTrailVS && m_Impl->RibbonTrailPS && m_Impl->RibbonTrailBindingLayout &&
                    (!m_Impl->RibbonTrailPipeline || m_Impl->RibbonTrailFbInfo != rtFbInfo)) {
                    // Pack UV (float2) + Dist (float) into a single TEXCOORD0 RGB32_FLOAT attribute
                    // to avoid D3D12 semantic-index mismatch (E_INVALIDARG 0x80070057).
                    nvrhi::VertexAttributeDesc attrs[2];
                    attrs[0].name = "POSITION"; attrs[0].format = nvrhi::Format::RGB32_FLOAT; attrs[0].offset = offsetof(RibbonTrailVertex, Position); attrs[0].elementStride = sizeof(RibbonTrailVertex);
                    attrs[1].name = "TEXCOORD"; attrs[1].format = nvrhi::Format::RGB32_FLOAT; attrs[1].offset = offsetof(RibbonTrailVertex, UV);       attrs[1].elementStride = sizeof(RibbonTrailVertex);
                    auto rtIL = dev->createInputLayout(attrs, 2, m_Impl->RibbonTrailVS.Get());

                    nvrhi::GraphicsPipelineDesc pDesc;
                    pDesc.inputLayout = rtIL;
                    pDesc.VS = m_Impl->RibbonTrailVS;
                    pDesc.PS = m_Impl->RibbonTrailPS;
                    pDesc.primType = nvrhi::PrimitiveType::TriangleList;
                    pDesc.bindingLayouts = { m_Impl->RibbonTrailBindingLayout };
                    pDesc.renderState.rasterState.setCullNone();
                    pDesc.renderState.depthStencilState.depthTestEnable = true;
                    pDesc.renderState.depthStencilState.depthWriteEnable = false;
                    pDesc.renderState.depthStencilState.depthFunc = m_Impl->ReversedZEnabled
                        ? nvrhi::ComparisonFunc::GreaterOrEqual
                        : nvrhi::ComparisonFunc::LessOrEqual;
                    auto& blend = pDesc.renderState.blendState.targets[0];
                    blend.blendEnable = true;
                    blend.srcBlend = nvrhi::BlendFactor::SrcAlpha;
                    blend.destBlend = nvrhi::BlendFactor::InvSrcAlpha;
                    blend.blendOp = nvrhi::BlendOp::Add;
                    blend.srcBlendAlpha = nvrhi::BlendFactor::One;
                    blend.destBlendAlpha = nvrhi::BlendFactor::InvSrcAlpha;
                    blend.blendOpAlpha = nvrhi::BlendOp::Add;

                    m_Impl->RibbonTrailPipeline = dev->createGraphicsPipeline(pDesc, rtFbInfo);
                    m_Impl->RibbonTrailFbInfo = rtFbInfo;
                }

                if (m_Impl->RibbonTrailPipeline && m_Impl->RibbonTrailBindingSet) {
                    struct RibbonTrailCBData {
                        glm::mat4 ViewProj;
                        glm::vec4 Color;
                        glm::vec4 MidColor;
                        glm::vec4 TipColor;
                        glm::vec4 Params0;
                        glm::vec4 Params1;
                        glm::vec4 Params2;
                    };

                    std::vector<RibbonTrailVertex> verts;
                    std::vector<uint32_t> indices;

                    for (auto e : rtView) {
                        auto& tc = rtView.get<RibbonTrailComponent>(e);
                        if (!tc.Enabled) continue;

                        // Apply 1-click preset or Rigmatik .json when changed
                        if (!tc.RigmatikJsonPath.empty() && tc.RigmatikJsonPath != tc.LastAppliedJsonPath) {
                            RibbonTrailStyle style = RibbonTrailBuilder::GetPresetStyle(static_cast<RibbonTrailPreset>(std::clamp(tc.Preset, 0, 5)));
                            if (RibbonTrailBuilder::LoadRigmatikTrailJson(tc.RigmatikJsonPath, style)) {
                                tc.BaseColor = style.BaseColor; tc.MidColor = style.MidColor; tc.TipColor = style.TipColor;
                                tc.Layers = style.Layers; tc.Reach = style.Reach; tc.Width = style.Width;
                                tc.Streak = style.Streak; tc.RimGlow = style.RimGlow; tc.NoiseScale = style.NoiseScale;
                                tc.FlowSpeed = style.FlowSpeed; tc.Erosion = style.Erosion; tc.Intensity = style.Intensity;
                                tc.Lifetime = style.Lifetime;
                            }
                            tc.LastAppliedJsonPath = tc.RigmatikJsonPath;
                        } else if (tc.Preset != tc.LastAppliedPreset) {
                            RibbonTrailStyle style = RibbonTrailBuilder::GetPresetStyle(static_cast<RibbonTrailPreset>(std::clamp(tc.Preset, 0, 5)));
                            tc.BaseColor = style.BaseColor; tc.MidColor = style.MidColor; tc.TipColor = style.TipColor;
                            tc.Layers = style.Layers; tc.Reach = style.Reach; tc.Width = style.Width;
                            tc.Streak = style.Streak; tc.RimGlow = style.RimGlow; tc.NoiseScale = style.NoiseScale;
                            tc.FlowSpeed = style.FlowSpeed; tc.Erosion = style.Erosion; tc.Intensity = style.Intensity;
                            tc.Lifetime = style.Lifetime;
                            tc.LastAppliedPreset = tc.Preset;
                        }

                        glm::mat4 worldMat = scene->GetRenderTransform(e);
                        if (!tc.SocketBoneName.empty() && scene->GetRegistry().all_of<AnimatorComponent>(e)) {
                            const auto& animComp = scene->GetRegistry().get<AnimatorComponent>(e);
                            if (animComp.RuntimeAnimator) {
                                glm::mat4 boneMat(1.0f);
                                if (animComp.RuntimeAnimator->GetSocketTransform(tc.SocketBoneName, boneMat)) {
                                    worldMat = worldMat * boneMat;
                                }
                            }
                        }

                        glm::vec3 rootPos = glm::vec3(worldMat * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f));
                        glm::vec3 tipPos  = glm::vec3(worldMat * glm::vec4(tc.TipOffset, 1.0f));
                        bool isEmittingNow = tc.Emitting;

                        if (tc.PreviewSwing) {
                            // Continuous curved slash arc preview in Edit Mode (no Play required!)
                            const float ang = m_Impl->TotalTime * 6.5f;
                            const float bladeLen = std::max(0.6f, glm::length(tc.TipOffset));
                            const glm::vec3 pivot = rootPos + glm::vec3(0.0f, tc.SocketBoneName.empty() ? 1.15f : 0.0f, 0.0f);
                            const glm::vec3 dir(std::cos(ang), std::sin(ang * 0.5f) * 0.35f, std::sin(ang));
                            rootPos = pivot + dir * 0.25f;
                            tipPos  = pivot + dir * (0.25f + bladeLen);
                            isEmittingNow = true;
                        }

                        auto& builder = m_Impl->RibbonTrailBuilders[static_cast<uint32_t>(e)];
                        builder.Update(dt, isEmittingNow, rootPos, tipPos, tc.Lifetime);
                        if (!builder.IsVisible()) continue;

                        builder.BuildGeometry(tc.Width, tc.Reach, verts, indices);
                        if (verts.empty() || indices.empty()) continue;

                        const size_t vbBytes = verts.size() * sizeof(RibbonTrailVertex);
                        const size_t ibBytes = indices.size() * sizeof(uint32_t);
                        if (!m_Impl->RibbonTrailVB || vbBytes > m_Impl->RibbonTrailVBCap) {
                            m_Impl->RibbonTrailVBCap = std::max(vbBytes, size_t(4096 * sizeof(RibbonTrailVertex)));
                            nvrhi::BufferDesc d;
                            d.byteSize = m_Impl->RibbonTrailVBCap;
                            d.isVertexBuffer = true;
                            d.initialState = nvrhi::ResourceStates::VertexBuffer;
                            d.keepInitialState = true;
                            d.debugName = "RibbonTrailVB";
                            m_Impl->RibbonTrailVB = dev->createBuffer(d);
                        }
                        if (!m_Impl->RibbonTrailIB || ibBytes > m_Impl->RibbonTrailIBCap) {
                            m_Impl->RibbonTrailIBCap = std::max(ibBytes, size_t(12288 * sizeof(uint32_t)));
                            nvrhi::BufferDesc d;
                            d.byteSize = m_Impl->RibbonTrailIBCap;
                            d.isIndexBuffer = true;
                            d.initialState = nvrhi::ResourceStates::IndexBuffer;
                            d.keepInitialState = true;
                            d.debugName = "RibbonTrailIB";
                            m_Impl->RibbonTrailIB = dev->createBuffer(d);
                        }
                        if (!m_Impl->RibbonTrailVB || !m_Impl->RibbonTrailIB) continue;

                        cl->writeBuffer(m_Impl->RibbonTrailVB.Get(), verts.data(), vbBytes);
                        cl->writeBuffer(m_Impl->RibbonTrailIB.Get(), indices.data(), ibBytes);

                        const int layerCount = std::clamp(tc.Layers, 1, 3);
                        for (int k = 0; k < layerCount; ++k) {
                            const float layerIdx = static_cast<float>(layerCount - 1 - k); // deeper first, 0 (rim) last
                            RibbonTrailCBData cb{};
                            cb.ViewProj = proj * view;
                            cb.Color    = glm::vec4(tc.BaseColor, layerIdx);
                            cb.MidColor = glm::vec4(tc.MidColor, builder.GetHeadU());
                            cb.TipColor = glm::vec4(tc.TipColor, builder.GetTailU());
                            cb.Params0  = glm::vec4(m_Impl->TotalTime, tc.NoiseScale, tc.FlowSpeed, tc.Erosion);
                            cb.Params1  = glm::vec4(tc.Intensity, tc.Streak, tc.RimGlow, builder.GetFade());
                            cb.Params2  = glm::vec4(tc.GroundClipY, 0.0f, 0.0f, 0.0f);
                            cl->writeBuffer(m_Impl->RibbonTrailCB.Get(), &cb, sizeof(cb));

                            nvrhi::GraphicsState st;
                            st.setPipeline(m_Impl->RibbonTrailPipeline.Get());
                            st.setFramebuffer(rtFb);
                            st.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                                nvrhi::Viewport(static_cast<float>(rtFbInfo.width), static_cast<float>(rtFbInfo.height))
                            ));
                            st.addBindingSet(m_Impl->RibbonTrailBindingSet.Get());
                            st.addVertexBuffer(nvrhi::VertexBufferBinding{ m_Impl->RibbonTrailVB.Get(), 0, 0 });
                            st.setIndexBuffer(nvrhi::IndexBufferBinding{ m_Impl->RibbonTrailIB.Get(), nvrhi::Format::R32_UINT, 0 });
                            cl->setGraphicsState(st);

                            nvrhi::DrawArguments dargs;
                            dargs.setVertexCount(static_cast<uint32_t>(indices.size()));
                            dargs.setInstanceCount(1);
                            cl->drawIndexed(dargs);
                            m_Impl->Stats.drawCalls++;
                        }
                    }
                }
            }
        }

        // =========================================================================
        // Pass 3: Post-Processing Pipeline (HDR Bloom Pyramid + Tone Mapping + FXAA)
        // =========================================================================
        if (m_Impl->PostProcessingEnabled && m_Impl->HDRSceneColorTexture) {
            GPUProfileScope scopePost("PostProcessing");
            auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();

            // Check scene for PostProcessVolumeComponent overrides
            if (scene) {
                auto ppView = scene->GetRegistry().view<PostProcessVolumeComponent>();
                for (auto e : ppView) {
                    const auto& pp = ppView.get<PostProcessVolumeComponent>(e);
                    if (pp.Enabled) {
                        m_Impl->BloomEnabled = pp.BloomEnabled;
                        m_Impl->BloomIntensity = pp.BloomIntensity;
                        m_Impl->BloomThreshold = pp.BloomThreshold;
                        if (pp.OverrideSSR) {
                            m_Impl->SSREnabled = pp.SSREnabled;
                            m_Impl->SSRMaxRoughness = pp.SSRMaxRoughness;
                            m_Impl->SSRIntensity = pp.SSRIntensity;
                            m_Impl->SSRMaxSteps = uint32_t(std::max(1, pp.SSRSteps));
                        }
                        if (pp.OverrideDoF) {
                            m_Impl->DepthOfFieldEnabled = pp.DoFEnabled;
                            m_Impl->DoFFocusDistance = pp.DoFFocusDistance;
                            m_Impl->DoFFocusRange = pp.DoFFocusRange;
                            m_Impl->DoFBokehRadius = pp.DoFBokehRadius;
                            m_Impl->DoFAperture = pp.DoFAperture;
                            m_Impl->DoFFocalLength = pp.DoFFocalLength;
                        }
                        if (pp.OverrideMotionBlur) {
                            m_Impl->MotionBlurEnabled = pp.MotionBlurEnabled;
                            m_Impl->MotionBlurIntensity = pp.MotionBlurIntensity;
                            m_Impl->MotionBlurSampleCount = pp.MotionBlurSampleCount;
                            m_Impl->MotionBlurMaxVelocity = pp.MotionBlurMaxVelocity;
                        }
                        break;
                    }
                }
            }

            // 0. Temporal Anti-Aliasing (TAA) Resolve Pass
            nvrhi::ITexture* resolvedHDRColor = m_Impl->HDRSceneColorTexture.Get();
            if (m_Impl->TAAEnabled) {
                bool taaPipeOk = InitTAAPipelines();
                bool taaResOk = taaPipeOk && CreateTAAResources(viewport->GetWidth(), viewport->GetHeight());
                if (taaResOk && m_Impl->TAAPipeline && tempCtx.TAAHistoryTextures[0]) {
                    uint32_t currIdx = tempCtx.TAACurrentHistoryIndex;
                    uint32_t prevIdx = 1 - currIdx;

                    TAAConstantBufferData taaData{};
                    taaData.CurrentInvViewProj = glm::inverse(proj * view);
                    taaData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : (proj * view);
                    taaData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    taaData.CameraJitter = glm::vec4(currentJitter.x, currentJitter.y, tempCtx.PrevCameraJitter.x, tempCtx.PrevCameraJitter.y);
                    taaData.FeedbackFactor = m_Impl->TAAFeedbackFactor;
                    taaData.VarianceGamma = m_Impl->TAAVarianceGamma;
                    taaData.SharpenStrength = m_Impl->TAASharpenStrength;
                    taaData.ResetHistory = (tempCtx.TAAResetHistory || !tempCtx.HasPrevViewProj) ? 1.0f : 0.0f;
                    cl->writeBuffer(m_Impl->TAACB.Get(), &taaData, sizeof(taaData));

                    nvrhi::GraphicsState taaState;
                    taaState.setPipeline(m_Impl->TAAPipeline.Get());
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
                    m_Impl->Stats.drawCalls++;

                    resolvedHDRColor = tempCtx.TAAHistoryTextures[currIdx].Get();
                    tempCtx.TAACurrentHistoryIndex = prevIdx;
                    tempCtx.TAAResetHistory = false;
                    tempCtx.TAAFrameIndex = (tempCtx.TAAFrameIndex + 1) % 16;
                }
            }

            // 0.5 Depth of Field (DoF) Bokeh Pass
            if (m_Impl->DepthOfFieldEnabled) {
                bool dofPipeOk = InitDepthOfFieldPipelines();
                bool dofResOk = dofPipeOk && CreateDepthOfFieldResources(viewport->GetWidth(), viewport->GetHeight(), resolvedHDRColor);
                if (dofResOk && m_Impl->DoFPipeline && m_Impl->DoFTexture && m_Impl->DoFCB) {
                    DepthOfFieldConstantBufferData dofData{};
                    dofData.InvViewProj = glm::inverse(proj * view);
                    dofData.CameraPos = glm::vec4(camPos, m_Impl->ReversedZEnabled ? 1.0f : 0.0f);
                    dofData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    dofData.DoFParams = glm::vec4(m_Impl->DoFFocusDistance, m_Impl->DoFFocusRange, m_Impl->DoFBokehRadius, 1.0f);
                    dofData.CameraParams = glm::vec4(cameraNear, 1000.0f, m_Impl->DoFAperture, m_Impl->DoFFocalLength);
                    cl->writeBuffer(m_Impl->DoFCB.Get(), &dofData, sizeof(dofData));

                    nvrhi::GraphicsState dofState;
                    dofState.setPipeline(m_Impl->DoFPipeline.Get());
                    dofState.setFramebuffer(m_Impl->DoFFramebuffer.Get());
                    dofState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    dofState.addBindingSet(m_Impl->DoFBindingSet.Get());
                    cl->setGraphicsState(dofState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Impl->Stats.drawCalls++;

                    resolvedHDRColor = m_Impl->DoFTexture.Get();
                }
            }

            // 0.6 Velocity-Based Motion Blur Pass
            if (m_Impl->MotionBlurEnabled) {
                bool mbPipeOk = InitMotionBlurPipelines();
                bool mbResOk = mbPipeOk && CreateMotionBlurResources(viewport->GetWidth(), viewport->GetHeight(), resolvedHDRColor);
                if (mbResOk && m_Impl->MotionBlurPipeline && m_Impl->MotionBlurTexture && m_Impl->MotionBlurCB) {
                    MotionBlurConstantBufferData mbData{};
                    mbData.CurrentInvViewProj = glm::inverse(proj * view);
                    mbData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : (proj * view);
                    mbData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    mbData.MotionBlurParams = glm::vec4(m_Impl->MotionBlurIntensity, m_Impl->MotionBlurMaxVelocity / float(viewport->GetWidth()), 0.0001f, float(m_Impl->MotionBlurSampleCount));
                    mbData.CameraJitter = glm::vec4(currentJitter.x, currentJitter.y, tempCtx.PrevCameraJitter.x, tempCtx.PrevCameraJitter.y);
                    mbData.CameraParams = glm::vec4(cameraNear, 1000.0f, 0.0f, 0.0f);
                    cl->writeBuffer(m_Impl->MotionBlurCB.Get(), &mbData, sizeof(mbData));

                    nvrhi::GraphicsState mbState;
                    mbState.setPipeline(m_Impl->MotionBlurPipeline.Get());
                    mbState.setFramebuffer(m_Impl->MotionBlurFramebuffer.Get());
                    mbState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    mbState.addBindingSet(m_Impl->MotionBlurBindingSet.Get());
                    cl->setGraphicsState(mbState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Impl->Stats.drawCalls++;

                    resolvedHDRColor = m_Impl->MotionBlurTexture.Get();
                }
            }

            // 1. Bloom Downsample Passes (5 Mips)
            if (m_Impl->BloomEnabled && m_Impl->BloomDownTextures[0]) {
                if (m_Impl->UseComputeBloom && m_Impl->BloomDownsampleComputePipeline) {
                    for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
                        uint32_t srcW = (i == 0) ? m_Impl->HDRSceneWidth : std::max(1u, (m_Impl->HDRSceneWidth / 2) >> (i - 1));
                        uint32_t srcH = (i == 0) ? m_Impl->HDRSceneHeight : std::max(1u, (m_Impl->HDRSceneHeight / 2) >> (i - 1));
                        uint32_t dstW = std::max(1u, (m_Impl->HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_Impl->HDRSceneHeight / 2) >> i);

                        BloomDownsampleConstantBufferData downData{};
                        downData.TexelSizeAndThreshold = glm::vec4(1.0f / float(srcW), 1.0f / float(srcH), m_Impl->BloomThreshold, float(i));
                        cl->writeBuffer(m_Impl->BloomDownsampleCB.Get(), &downData, sizeof(downData));

                        nvrhi::ComputeState cState;
                        cState.setPipeline(m_Impl->BloomDownsampleComputePipeline.Get());
                        nvrhi::BindingSetHandle curComputeDownSet = m_Impl->BloomDownComputeBindingSets[i];
                        if (i == 0 && (m_Impl->TAAEnabled || m_Impl->DepthOfFieldEnabled || m_Impl->MotionBlurEnabled) && m_Impl->BloomDownsampleComputeBindingLayout) {
                            auto& cachedSet = m_Impl->BloomDownComputeBindingSet0Cache[resolvedHDRColor];
                            if (!cachedSet) {
                                nvrhi::BindingSetDesc csDown0;
                                csDown0.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->BloomDownsampleCB.Get()));
                                csDown0.addItem(nvrhi::BindingSetItem::Texture_SRV(0, resolvedHDRColor));
                                csDown0.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->BloomDownTextures[0].Get()));
                                if (!m_Impl->LinearClampSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.addressU = nvrhi::SamplerAddressMode::Clamp;
            sDesc.addressV = nvrhi::SamplerAddressMode::Clamp;
            sDesc.addressW = nvrhi::SamplerAddressMode::Clamp;
            m_Impl->LinearClampSampler = dev->createSampler(sDesc);
        }
        nvrhi::ISampler* ppLinearClamp = m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get();
        csDown0.addItem(nvrhi::BindingSetItem::Sampler(0, ppLinearClamp));
                                cachedSet = dev->createBindingSet(csDown0, m_Impl->BloomDownsampleComputeBindingLayout.Get());
                            }
                            curComputeDownSet = cachedSet;
                        }
                        cState.addBindingSet(curComputeDownSet.Get());
                        cl->setComputeState(cState);
                        cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
                    }
                } else if (m_Impl->BloomDownsamplePipeline) {
                    for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
                        uint32_t srcW = (i == 0) ? m_Impl->HDRSceneWidth : std::max(1u, (m_Impl->HDRSceneWidth / 2) >> (i - 1));
                        uint32_t srcH = (i == 0) ? m_Impl->HDRSceneHeight : std::max(1u, (m_Impl->HDRSceneHeight / 2) >> (i - 1));
                        uint32_t dstW = std::max(1u, (m_Impl->HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_Impl->HDRSceneHeight / 2) >> i);

                        BloomDownsampleConstantBufferData downData{};
                        downData.TexelSizeAndThreshold = glm::vec4(1.0f / float(srcW), 1.0f / float(srcH), m_Impl->BloomThreshold, float(i));
                        cl->writeBuffer(m_Impl->BloomDownsampleCB.Get(), &downData, sizeof(downData));

                        nvrhi::GraphicsState downState;
                        downState.setPipeline(m_Impl->BloomDownsamplePipeline.Get());
                        downState.setFramebuffer(m_Impl->BloomDownFramebuffers[i].Get());
                        downState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(dstW), float(dstH))
                        ));
                        nvrhi::BindingSetHandle curDownSet = m_Impl->BloomDownBindingSets[i];
                        if (i == 0 && (m_Impl->TAAEnabled || m_Impl->DepthOfFieldEnabled || m_Impl->MotionBlurEnabled) && m_Impl->BloomDownsampleBindingLayout) {
                            auto& cachedSet = m_Impl->BloomDownBindingSet0Cache[resolvedHDRColor];
                            if (!cachedSet) {
                                nvrhi::BindingSetDesc downSet0;
                                downSet0.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->BloomDownsampleCB.Get()));
                                downSet0.addItem(nvrhi::BindingSetItem::Texture_SRV(0, resolvedHDRColor));
                                downSet0.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get()));
                                cachedSet = dev->createBindingSet(downSet0, m_Impl->BloomDownsampleBindingLayout.Get());
                            }
                            curDownSet = cachedSet;
                        }
                        downState.addBindingSet(curDownSet.Get());
                        cl->setGraphicsState(downState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }

                // 2. Bloom Upsample Passes (Mips 3 down to 0)
                if (m_Impl->UseComputeBloom && m_Impl->BloomUpsampleComputePipeline) {
                    for (int i = 3; i >= 0; --i) {
                        uint32_t lowerW = std::max(1u, (m_Impl->HDRSceneWidth / 2) >> (i + 1));
                        uint32_t lowerH = std::max(1u, (m_Impl->HDRSceneHeight / 2) >> (i + 1));
                        uint32_t dstW = std::max(1u, (m_Impl->HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_Impl->HDRSceneHeight / 2) >> i);

                        BloomUpsampleConstantBufferData upData{};
                        upData.TexelSizeAndRadius = glm::vec4(1.0f / float(lowerW), 1.0f / float(lowerH), m_Impl->BloomFilterRadius, 0.0f);
                        cl->writeBuffer(m_Impl->BloomUpsampleCB.Get(), &upData, sizeof(upData));

                        nvrhi::ComputeState cState;
                        cState.setPipeline(m_Impl->BloomUpsampleComputePipeline.Get());
                        cState.addBindingSet(m_Impl->BloomUpComputeBindingSets[i].Get());
                        cl->setComputeState(cState);
                        cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
                    }
                } else if (m_Impl->BloomUpsamplePipeline) {
                    for (int i = 3; i >= 0; --i) {
                        uint32_t lowerW = std::max(1u, (m_Impl->HDRSceneWidth / 2) >> (i + 1));
                        uint32_t lowerH = std::max(1u, (m_Impl->HDRSceneHeight / 2) >> (i + 1));
                        uint32_t dstW = std::max(1u, (m_Impl->HDRSceneWidth / 2) >> i);
                        uint32_t dstH = std::max(1u, (m_Impl->HDRSceneHeight / 2) >> i);

                        BloomUpsampleConstantBufferData upData{};
                        upData.TexelSizeAndRadius = glm::vec4(1.0f / float(lowerW), 1.0f / float(lowerH), m_Impl->BloomFilterRadius, 0.0f);
                        cl->writeBuffer(m_Impl->BloomUpsampleCB.Get(), &upData, sizeof(upData));

                        nvrhi::GraphicsState upState;
                        upState.setPipeline(m_Impl->BloomUpsamplePipeline.Get());
                        upState.setFramebuffer(m_Impl->BloomUpFramebuffers[i].Get());
                        upState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                            nvrhi::Viewport(float(dstW), float(dstH))
                        ));
                        upState.addBindingSet(m_Impl->BloomUpBindingSets[i].Get());
                        cl->setGraphicsState(upState);

                        nvrhi::DrawArguments args;
                        args.setVertexCount(3);
                        args.setInstanceCount(1);
                        cl->draw(args);
                        m_Impl->Stats.drawCalls++;
                    }
                }
            }

            // 3. Composite Pass (Tone Mapping, FXAA, Gamma, Vignette, Dithering)
            if (m_Impl->CompositeBindingLayout) {
                nvrhi::ITexture* bloomTex = (m_Impl->BloomEnabled && m_Impl->BloomUpTextures[0]) ? m_Impl->BloomUpTextures[0].Get() : m_Impl->DefaultBlackTexture.Get();
                nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());

                if (m_Impl->CachedCompositeBloomTex != bloomTex || m_Impl->CachedCompositeDepthTex != depthTex) {
                    m_Impl->CachedCompositeBloomTex = bloomTex;
                    m_Impl->CachedCompositeDepthTex = depthTex;
                    m_Impl->CompositeBindingSetCache.clear();
                }

                auto& cachedCompSet = m_Impl->CompositeBindingSetCache[resolvedHDRColor];
                if (!cachedCompSet) {
                    nvrhi::BindingSetDesc compSet;
                    compSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->CompositeCB.Get()));
                    compSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, resolvedHDRColor));
                    compSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, bloomTex));
                    compSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, depthTex));
                    compSet.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get()));
                    cachedCompSet = dev->createBindingSet(compSet, m_Impl->CompositeBindingLayout.Get());
                }
                m_Impl->CompositeBindingSet = cachedCompSet;

                if (!m_Impl->CompositePipeline && viewport->GetFramebuffer()) {
                    nvrhi::GraphicsPipelineDesc pipeDesc;
                    pipeDesc.setInputLayout(nullptr);
                    pipeDesc.setVertexShader(m_Impl->PostProcessVS.Get());
                    pipeDesc.setPixelShader(m_Impl->CompositePS.Get());
                    pipeDesc.addBindingLayout(m_Impl->CompositeBindingLayout.Get());
                    pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                    nvrhi::RenderState rs;
                    rs.rasterState.setCullNone();
                    rs.depthStencilState.setDepthTestEnable(false);
                    rs.depthStencilState.setDepthWriteEnable(false);
                    pipeDesc.setRenderState(rs);

                    m_Impl->CompositePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                        dev,
                        pipeDesc,
                        viewport->GetFramebuffer()->getFramebufferInfo(),
                        0x434F4D50ULL // "COMP"
                    );
                }

                if (m_Impl->CompositePipeline && m_Impl->CompositeBindingSet && viewport->GetFramebuffer()) {
                    CompositeConstantBufferData compData{};
                    compData.ScreenParams = glm::vec4(float(viewport->GetWidth()), float(viewport->GetHeight()), 1.0f / float(viewport->GetWidth()), 1.0f / float(viewport->GetHeight()));
                    compData.PostProcessParams0 = glm::vec4(
                        m_Impl->BloomEnabled ? m_Impl->BloomIntensity : 0.0f,
                        m_Impl->Exposure,
                        m_Impl->Gamma,
                        float(static_cast<uint32_t>(m_Impl->ToneMapper))
                    );
                    compData.PostProcessParams1 = glm::vec4(
                        m_Impl->VignetteIntensity,
                        m_Impl->VignetteSmoothness,
                        m_Impl->FXAAEnabled ? 1.0f : 0.0f,
                        1.0f // ditherEnabled
                    );
                    cl->writeBuffer(m_Impl->CompositeCB.Get(), &compData, sizeof(compData));

                    nvrhi::GraphicsState compState;
                    compState.setPipeline(m_Impl->CompositePipeline.Get());
                    compState.setFramebuffer(viewport->GetFramebuffer());
                    compState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                        nvrhi::Viewport(float(viewport->GetWidth()), float(viewport->GetHeight()))
                    ));
                    compState.addBindingSet(m_Impl->CompositeBindingSet.Get());
                    cl->setGraphicsState(compState);

                    nvrhi::DrawArguments args;
                    args.setVertexCount(3);
                    args.setInstanceCount(1);
                    cl->draw(args);
                    m_Impl->Stats.drawCalls++;
                }
            }
        }

        // =========================================================================
        // Pass 4: Editor Overlays (Floor Grid, Selection Outline Highlight, Camera Visualizer & 3D Transform Gizmo)
        // =========================================================================
        if (m_Impl->EnableEditorOverlays && viewport && viewport->GetFramebuffer()) {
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

        if (m_Impl->GpuFrameTimerQueries[m_Impl->CurrentTimerIdx] && !m_Impl->GpuFrameTimerInFlight[m_Impl->CurrentTimerIdx]) {
            cl->endTimerQuery(m_Impl->GpuFrameTimerQueries[m_Impl->CurrentTimerIdx].Get());
            m_Impl->GpuFrameTimerInFlight[m_Impl->CurrentTimerIdx] = true;
            m_Impl->CurrentTimerIdx = (m_Impl->CurrentTimerIdx + 1u) % Impl::kGpuTimerRing;
        }

        auto renderEndTime = std::chrono::high_resolution_clock::now();
        m_Impl->Stats.frameTimeMs = std::chrono::duration<float, std::milli>(renderEndTime - renderStartTime).count();
        GPUProfiler::Get().EndFrame();

        viewport->End();
    }

    nvrhi::BufferHandle NVRHISceneRenderer::GetClothPositionsBuffer(uint64_t entityID) const noexcept {
        auto it = m_Impl->ClothSolvers.find(entityID);
        if (it == m_Impl->ClothSolvers.end()) return nullptr;
        return it->second.Solver.GetPositionsBufferHandle();
    }

    void NVRHISceneRenderer::ClearSceneCaches() {
        m_Impl->GBufferBindingSetCache.clear();
        m_Impl->DecalBindingSetCache.clear();
        m_Impl->BindingSetCache.clear();
        m_Impl->ShadowSubsystem.ShadowMaskedBindingSetCache.clear();
        m_Impl->ClothSolvers.clear();
    }

    void NVRHISceneRenderer::UpdateClothSimulations(nvrhi::ICommandList* cl, Scene* scene, float deltaTime) {
        if (!cl || !scene) return;
        nvrhi::IDevice* dev = NVRHIDeviceManager::Get().GetDevice();
        if (!dev) return;

        static constexpr std::array<glm::vec3, 16> kDefaultPatchVerts = []() consteval {
            std::array<glm::vec3, 16> verts{};
            for (uint32_t y = 0; y < 4; ++y) {
                for (uint32_t x = 0; x < 4; ++x) {
                    verts[y * 4 + x] = { static_cast<float>(x) * 0.5f, 2.0f - static_cast<float>(y) * 0.5f, 0.0f };
                }
            }
            return verts;
        }();

        static constexpr std::array<uint32_t, 54> kDefaultPatchIndices = []() consteval {
            std::array<uint32_t, 54> indices{};
            size_t out = 0;
            for (uint32_t y = 0; y < 3; ++y) {
                for (uint32_t x = 0; x < 3; ++x) {
                    const uint32_t i0 = y * 4 + x;
                    const uint32_t i1 = i0 + 1;
                    const uint32_t i2 = i0 + 4;
                    const uint32_t i3 = i2 + 1;
                    indices[out++] = i0; indices[out++] = i1; indices[out++] = i2;
                    indices[out++] = i1; indices[out++] = i3; indices[out++] = i2;
                }
            }
            return indices;
        }();

        ++m_Impl->ClothFrameIndex;
        auto& registry = scene->GetRegistry();
        auto view = registry.view<IDComponent, ClothComponent>();

        for (auto entity : view) {
            const auto& idComp = view.get<IDComponent>(entity);
            const auto& cloth = view.get<ClothComponent>(entity);
            if (!cloth.Enabled) continue;

            const uint64_t eid = static_cast<uint64_t>(idComp.ID);
            auto& entry = m_Impl->ClothSolvers[eid];
            entry.LastSeenFrame = m_Impl->ClothFrameIndex;

            if (!entry.Solver.IsInitialized()) {
                if (!entry.Solver.Initialize(dev)) {
                    continue;
                }

                bool meshCreated = false;
                if (registry.all_of<MeshRendererComponent>(entity)) {
                    const auto& mrc = registry.get<MeshRendererComponent>(entity);
                    const Mesh* meshPtr = mrc.MeshCached.get();
                    Ref<Mesh> transientRef;
                    if (!meshPtr && mrc.MeshData != 0) {
                        transientRef = AssetManager::GetMesh(mrc.MeshData);
                        meshPtr = transientRef.get();
                    }
                    if (meshPtr && !meshPtr->GetVertices().empty() && !meshPtr->GetIndices().empty()) {
                        const auto& verts = meshPtr->GetVertices();
                        std::vector<glm::vec3> restPositions;
                        restPositions.reserve(verts.size());
                        for (const auto& v : verts) {
                            restPositions.push_back(v.Position);
                        }
                        meshCreated = entry.Solver.CreateClothMesh(
                            cl,
                            restPositions,
                            std::span<const uint32_t>{ meshPtr->GetIndices() },
                            cloth.PinnedVertices
                        ).has_value();
                    }
                }

                if (!meshCreated) {
                    if (!entry.Solver.CreateClothMesh(cl, kDefaultPatchVerts, kDefaultPatchIndices, cloth.PinnedVertices)) {
                        entry.Solver.Shutdown();
                        continue;
                    }
                }
            }

            if (!cloth.WeightsPath.empty() && entry.AttemptedWeightsPath != cloth.WeightsPath) {
                entry.AttemptedWeightsPath = cloth.WeightsPath;
                if (auto res = entry.Solver.LoadWeightsFromFile(cl, cloth.WeightsPath); !res) {
                    ENG_CORE_WARN("[NeDOCloth] Falling back to XPBD for '{}'", cloth.WeightsPath);
                }
            }

            NeDOClothStepParams params;
            params.Gravity = cloth.Gravity;
            params.Wind = cloth.Wind;
            params.DeltaTime = (deltaTime > 1e-5f) ? deltaTime : (1.0f / 60.0f);
            params.Stiffness = cloth.Stiffness;
            params.BendingStiffness = cloth.BendingStiffness;
            params.Damping = cloth.Damping;
            params.FloorHeight = cloth.FloorHeight;
            params.FloorCollisionEnabled = cloth.FloorCollisionEnabled;
            params.SolverIterations = cloth.SolverIterations;
            params.Substeps = cloth.Substeps;

            entry.Solver.Step(cl, params);
        }

        // Zero-allocation pruning of destroyed or disabled entities
        std::erase_if(m_Impl->ClothSolvers, [frame = m_Impl->ClothFrameIndex](const auto& kv) noexcept {
            return kv.second.LastSeenFrame != frame;
        });
    }

} // namespace Engivix
