#pragma once

#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>

namespace Engivix::ShaderLayoutVerification {

    // 1. SceneCB (1328 bytes, 16-byte aligned) - DeferredShading.hlsl & StandardPBR.hlsl
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, View) == 0);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, Proj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, ViewProj) == 128);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, InvViewProj) == 192);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, LightSpaceMatrix) == 256);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SpotLightSpaceMatrix) == 320);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, PrevViewProj) == 384);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, CameraJitter) == 448);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, CameraPos) == 464);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SunDirection) == 480);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SunColor) == 496);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, AmbientColor) == 512);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, ShadowParams) == 528);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SpotLightPos) == 544);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SpotLightDir) == 560);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SpotLightColor) == 576);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SpotLightParams) == 592);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, PointLightPos) == 608);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, PointLightColor) == 624);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, PointLightParams) == 640);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, ScreenParams) == 656);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SSAOParams) == 672);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, Time) == 688);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, DeltaTime) == 692);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, Padding) == 696);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, CascadeLightSpaceMatrices) == 704);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, CascadeSplits) == 960);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, CascadeParams) == 976);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, SpotLightSpaceMatrices) == 992);
    static_assert(offsetof(NVRHISceneRenderer::SceneConstantBufferData, RayTracingParams) == 1248);
    static_assert(sizeof(NVRHISceneRenderer::SceneConstantBufferData) == 1264);
    static_assert((sizeof(NVRHISceneRenderer::SceneConstantBufferData) % 16) == 0);

    // 2. ObjectCB (208 bytes, 16-byte aligned) - DeferredShading.hlsl & StandardPBR.hlsl
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, Model) == 0);
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, InvModel) == 64);
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, PrevModel) == 128);
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, BatchStartOffset) == 192);
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, UseGPUInstancing) == 196);
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, PadObj0) == 200);
    static_assert(offsetof(NVRHISceneRenderer::ObjectConstantBufferData, PadObj1) == 204);
    static_assert(sizeof(NVRHISceneRenderer::ObjectConstantBufferData) == 208);
    static_assert((sizeof(NVRHISceneRenderer::ObjectConstantBufferData) % 16) == 0);

    // 3. MaterialCB (176 bytes, 16-byte aligned) - DeferredShading.hlsl & StandardPBR.hlsl
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, BaseColor) == 0);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, Metallic) == 16);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, Roughness) == 20);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, Specular) == 24);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, UseAlbedoMap) == 28);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, UseNormalMap) == 32);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, UseRoughnessMap) == 36);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, UseMetallicMap) == 40);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, UseEmissionMap) == 44);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, EmissionColor) == 48);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, ShadingModel) == 60);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, SubsurfaceColor) == 64);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, SubsurfaceParams) == 80);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, EffectParams) == 96);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, AnimationParams) == 112);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, DistortionParams) == 128);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, HitFlashParams) == 144);
    static_assert(offsetof(NVRHISceneRenderer::MaterialConstantBufferData, AlphaParams) == 160);
    static_assert(sizeof(NVRHISceneRenderer::MaterialConstantBufferData) == 176);
    static_assert((sizeof(NVRHISceneRenderer::MaterialConstantBufferData) % 16) == 0);

    // 4. LightArrayCB (10256 bytes, 16-byte aligned) - DeferredShading.hlsl
    static_assert(offsetof(NVRHISceneRenderer::LightArrayConstantBufferData, PointLightCount) == 0);
    static_assert(offsetof(NVRHISceneRenderer::LightArrayConstantBufferData, SpotLightCount) == 4);
    static_assert(offsetof(NVRHISceneRenderer::LightArrayConstantBufferData, Padding) == 8);
    static_assert(offsetof(NVRHISceneRenderer::LightArrayConstantBufferData, PointLights) == 16);
    static_assert(offsetof(NVRHISceneRenderer::LightArrayConstantBufferData, SpotLights) == 6160);
    static_assert(sizeof(NVRHISceneRenderer::LightArrayConstantBufferData) == 10256);
    static_assert((sizeof(NVRHISceneRenderer::LightArrayConstantBufferData) % 16) == 0);

    // 5. ClusterCB (192 bytes, 16-byte aligned) - DeferredShading.hlsl
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, View) == 0);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, InvProj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, ScreenDim) == 128);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, DepthParams) == 144);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, PointLightCount) == 160);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, SpotLightCount) == 164);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, GridX) == 168);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, GridY) == 172);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, GridZ) == 176);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, MaxLightsPerCluster) == 180);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, UseClusteredCulling) == 184);
    static_assert(offsetof(NVRHISceneRenderer::ClusterConstantBufferData, Pad) == 188);
    static_assert(sizeof(NVRHISceneRenderer::ClusterConstantBufferData) == 192);
    static_assert((sizeof(NVRHISceneRenderer::ClusterConstantBufferData) % 16) == 0);

    // 6. DecalCB (400 bytes, 16-byte aligned) - DeferredDecal.hlsl
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalWorld) == 0);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalInvWorld) == 64);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, ViewProj) == 128);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, InvViewProj) == 192);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalColor) == 256);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalParams0) == 272);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalParams1) == 288);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalEmissiveColor) == 304);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, ScreenParams) == 320);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, CameraPos) == 336);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalForward) == 352);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalTangent) == 368);
    static_assert(offsetof(NVRHISceneRenderer::DecalConstantBufferData, DecalBitangent) == 384);
    static_assert(sizeof(NVRHISceneRenderer::DecalConstantBufferData) == 400);
    static_assert((sizeof(NVRHISceneRenderer::DecalConstantBufferData) % 16) == 0);

    // 7. SSRCB (320 bytes, 16-byte aligned) - SSR.hlsl
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, ViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, InvViewProj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, View) == 128);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, InvProj) == 192);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, CameraPosAndMaxDist) == 256);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, ScreenSizeAndParams) == 272);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, SSRParams) == 288);
    static_assert(offsetof(NVRHISceneRenderer::SSRConstantBufferData, SSRIntensityAndJitter) == 304);
    static_assert(sizeof(NVRHISceneRenderer::SSRConstantBufferData) == 320);
    static_assert((sizeof(NVRHISceneRenderer::SSRConstantBufferData) % 16) == 0);

    // 8. SSGICB (288 bytes, 16-byte aligned) - SSGI.hlsl
    static_assert(offsetof(NVRHISceneRenderer::SSGIConstantBufferData, Proj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::SSGIConstantBufferData, InvProj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::SSGIConstantBufferData, View) == 128);
    static_assert(offsetof(NVRHISceneRenderer::SSGIConstantBufferData, InvViewProj) == 192);
    static_assert(offsetof(NVRHISceneRenderer::SSGIConstantBufferData, ScreenSizeAndRadius) == 256);
    static_assert(offsetof(NVRHISceneRenderer::SSGIConstantBufferData, SSGIParams) == 272);
    static_assert(sizeof(NVRHISceneRenderer::SSGIConstantBufferData) == 288);
    static_assert((sizeof(NVRHISceneRenderer::SSGIConstantBufferData) % 16) == 0);

    // 9. SSRSSGICombineCB (32 bytes, 16-byte aligned) - SSR.hlsl
    static_assert(offsetof(NVRHISceneRenderer::SSRSSGICombineConstantBufferData, CombineParams) == 0);
    static_assert(offsetof(NVRHISceneRenderer::SSRSSGICombineConstantBufferData, RTReflectionParams) == 16);
    static_assert(sizeof(NVRHISceneRenderer::SSRSSGICombineConstantBufferData) == 32);
    static_assert((sizeof(NVRHISceneRenderer::SSRSSGICombineConstantBufferData) % 16) == 0);

    // 10. ProceduralSkyConstantBuffer (192 bytes, 16-byte aligned) - ProceduralSky.hlsl
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, InvViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, CameraPos) == 64);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, SunDir) == 80);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, SunColor) == 96);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, RayleighParams) == 112);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, MieParams) == 128);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, AtmosphereParams) == 144);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, SkyAndHorizonTint) == 160);
    static_assert(offsetof(NVRHISceneRenderer::ProceduralSkyConstantBufferData, HorizonTintAndClouds) == 176);
    static_assert(sizeof(NVRHISceneRenderer::ProceduralSkyConstantBufferData) == 192);
    static_assert((sizeof(NVRHISceneRenderer::ProceduralSkyConstantBufferData) % 16) == 0);

    // 11. VolumetricFogConstantBuffer (576 bytes, 16-byte aligned) - VolumetricFog.hlsl
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, InvViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, LightSpaceMatrix) == 64);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, CameraPos) == 128);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, SunDir) == 144);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, SunColor) == 160);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, FogParams) == 176);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, ScreenAndStepParams) == 192);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, CascadeLightSpaceMatrices) == 208);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, CascadeSplits) == 464);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, PrevViewProj) == 480);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, FroxelParams) == 544);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricFogConstantBufferData, FroxelGridSize) == 560);
    static_assert(sizeof(NVRHISceneRenderer::VolumetricFogConstantBufferData) == 576);
    static_assert((sizeof(NVRHISceneRenderer::VolumetricFogConstantBufferData) % 16) == 0);

    // 12. VolumetricCloudsConstantBuffer (208 bytes, 16-byte aligned) - VolumetricClouds.hlsl
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, InvViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, CameraPos) == 64);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, SunDir) == 80);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, SunColor) == 96);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, CloudParams) == 112);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, WindParams) == 128);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, ExtinctionAndScattering) == 144);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, StepAndScreenParams) == 160);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, AmbientAndBaseColor) == 176);
    static_assert(offsetof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData, MultiScatteringParams) == 192);
    static_assert(sizeof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData) == 208);
    static_assert((sizeof(NVRHISceneRenderer::VolumetricCloudsConstantBufferData) % 16) == 0);

    // 13. CullingConstants (256 bytes, 16-byte aligned) - InstanceCulling.hlsl
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, FrustumPlanes) == 0);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, ViewProj) == 96);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, PrevViewProj) == 160);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, ViewportSize) == 224);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, TotalInstances) == 240);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, HiZEnabled) == 244);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, HiZMipLevels) == 248);
    static_assert(offsetof(NVRHISceneRenderer::CullingConstantBufferData, FrustumCullingEnabled) == 252);
    static_assert(sizeof(NVRHISceneRenderer::CullingConstantBufferData) == 256);
    static_assert((sizeof(NVRHISceneRenderer::CullingConstantBufferData) % 16) == 0);

    // 14. MeshletCullingConstants (352 bytes, 16-byte aligned) - MeshletCull.hlsl
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, FrustumPlanes) == 0);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, ViewProj) == 96);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, PrevViewProj) == 160);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, ModelMatrix) == 224);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, CameraPosition) == 288);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, ViewportSize) == 304);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, TotalMeshlets) == 320);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, FrustumCullingEnabled) == 324);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, ConeCullingEnabled) == 328);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, HiZCullingEnabled) == 332);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, DistanceLODEnabled) == 336);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, HiZMipLevels) == 340);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, MaxDrawDistance) == 344);
    static_assert(offsetof(NVRHISceneRenderer::MeshletCullConstantBufferData, IsReversedZ) == 348);
    static_assert(sizeof(NVRHISceneRenderer::MeshletCullConstantBufferData) == 352);
    static_assert((sizeof(NVRHISceneRenderer::MeshletCullConstantBufferData) % 16) == 0);

    // 15. HiZConstants (48 bytes, 16-byte aligned) - HiZGenerate.hlsl
    static_assert(offsetof(NVRHISceneRenderer::HiZConstantBufferData, SourceSize) == 0);
    static_assert(offsetof(NVRHISceneRenderer::HiZConstantBufferData, DestSize) == 16);
    static_assert(offsetof(NVRHISceneRenderer::HiZConstantBufferData, IsFirstMip) == 32);
    static_assert(offsetof(NVRHISceneRenderer::HiZConstantBufferData, MipLevel) == 36);
    static_assert(offsetof(NVRHISceneRenderer::HiZConstantBufferData, IsReversedZ) == 40);
    static_assert(offsetof(NVRHISceneRenderer::HiZConstantBufferData, Pad1) == 44);
    static_assert(sizeof(NVRHISceneRenderer::HiZConstantBufferData) == 48);
    static_assert((sizeof(NVRHISceneRenderer::HiZConstantBufferData) % 16) == 0);

    // 16. BloomDownsampleCB (16 bytes, 16-byte aligned) - PostProcess.hlsl
    static_assert(offsetof(NVRHISceneRenderer::BloomDownsampleConstantBufferData, TexelSizeAndThreshold) == 0);
    static_assert(sizeof(NVRHISceneRenderer::BloomDownsampleConstantBufferData) == 16);
    static_assert((sizeof(NVRHISceneRenderer::BloomDownsampleConstantBufferData) % 16) == 0);

    // 17. BloomUpsampleCB (16 bytes, 16-byte aligned) - PostProcess.hlsl
    static_assert(offsetof(NVRHISceneRenderer::BloomUpsampleConstantBufferData, TexelSizeAndRadius) == 0);
    static_assert(sizeof(NVRHISceneRenderer::BloomUpsampleConstantBufferData) == 16);
    static_assert((sizeof(NVRHISceneRenderer::BloomUpsampleConstantBufferData) % 16) == 0);

    // 18. CompositeCB (48 bytes, 16-byte aligned) - PostProcess.hlsl
    static_assert(offsetof(NVRHISceneRenderer::CompositeConstantBufferData, ScreenParams) == 0);
    static_assert(offsetof(NVRHISceneRenderer::CompositeConstantBufferData, PostProcessParams0) == 16);
    static_assert(offsetof(NVRHISceneRenderer::CompositeConstantBufferData, PostProcessParams1) == 32);
    static_assert(sizeof(NVRHISceneRenderer::CompositeConstantBufferData) == 48);
    static_assert((sizeof(NVRHISceneRenderer::CompositeConstantBufferData) % 16) == 0);

    // 19. TAACB (176 bytes, 16-byte aligned) - TAA.hlsl
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, CurrentInvViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, PrevViewProj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, ScreenParams) == 128);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, CameraJitter) == 144);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, FeedbackFactor) == 160);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, VarianceGamma) == 164);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, SharpenStrength) == 168);
    static_assert(offsetof(NVRHISceneRenderer::TAAConstantBufferData, ResetHistory) == 172);
    static_assert(sizeof(NVRHISceneRenderer::TAAConstantBufferData) == 176);
    static_assert((sizeof(NVRHISceneRenderer::TAAConstantBufferData) % 16) == 0);

    // 20. DepthOfFieldCB (128 bytes, 16-byte aligned) - DepthOfField.hlsl
    static_assert(offsetof(NVRHISceneRenderer::DepthOfFieldConstantBufferData, InvViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::DepthOfFieldConstantBufferData, CameraPos) == 64);
    static_assert(offsetof(NVRHISceneRenderer::DepthOfFieldConstantBufferData, ScreenParams) == 80);
    static_assert(offsetof(NVRHISceneRenderer::DepthOfFieldConstantBufferData, DoFParams) == 96);
    static_assert(offsetof(NVRHISceneRenderer::DepthOfFieldConstantBufferData, CameraParams) == 112);
    static_assert(sizeof(NVRHISceneRenderer::DepthOfFieldConstantBufferData) == 128);
    static_assert((sizeof(NVRHISceneRenderer::DepthOfFieldConstantBufferData) % 16) == 0);

    // 21. MotionBlurCB (192 bytes, 16-byte aligned) - MotionBlur.hlsl
    static_assert(offsetof(NVRHISceneRenderer::MotionBlurConstantBufferData, CurrentInvViewProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::MotionBlurConstantBufferData, PrevViewProj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::MotionBlurConstantBufferData, ScreenParams) == 128);
    static_assert(offsetof(NVRHISceneRenderer::MotionBlurConstantBufferData, MotionBlurParams) == 144);
    static_assert(offsetof(NVRHISceneRenderer::MotionBlurConstantBufferData, CameraJitter) == 160);
    static_assert(offsetof(NVRHISceneRenderer::MotionBlurConstantBufferData, CameraParams) == 176);
    static_assert(sizeof(NVRHISceneRenderer::MotionBlurConstantBufferData) == 192);
    static_assert((sizeof(NVRHISceneRenderer::MotionBlurConstantBufferData) % 16) == 0);

    // 22. ParticleSimulationCB (384 bytes, 16-byte aligned) - ParticleSimulate.hlsl
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, View) == 0);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, Proj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, ViewProj) == 128);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, InvViewProj) == 192);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, CameraPos) == 256);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, ScreenParams) == 272);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, EmitterPos) == 288);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, EmitterParams0) == 304);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, EmitterParams1) == 320);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, ParticleParams) == 336);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, ColorStart) == 352);
    static_assert(offsetof(NVRHISceneRenderer::ParticleSimulationConstantBufferData, ColorEnd) == 368);
    static_assert(sizeof(NVRHISceneRenderer::ParticleSimulationConstantBufferData) == 384);
    static_assert((sizeof(NVRHISceneRenderer::ParticleSimulationConstantBufferData) % 16) == 0);

    // 23. ParticleRenderCB (304 bytes, 16-byte aligned) - ParticleRender.hlsl
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, View) == 0);
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, Proj) == 64);
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, ViewProj) == 128);
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, InvViewProj) == 192);
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, CameraPos) == 256);
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, ScreenParams) == 272);
    static_assert(offsetof(NVRHISceneRenderer::ParticleRenderConstantBufferData, FlipbookParams) == 288);
    static_assert(sizeof(NVRHISceneRenderer::ParticleRenderConstantBufferData) == 304);
    static_assert((sizeof(NVRHISceneRenderer::ParticleRenderConstantBufferData) % 16) == 0);

    // 24. SSSConstantBuffer (112 bytes, 16-byte aligned) - SubsurfaceScattering.hlsl
    static_assert(offsetof(NVRHISceneRenderer::SubsurfaceScatteringConstantBufferData, InvProj) == 0);
    static_assert(offsetof(NVRHISceneRenderer::SubsurfaceScatteringConstantBufferData, ScreenParams) == 64);
    static_assert(offsetof(NVRHISceneRenderer::SubsurfaceScatteringConstantBufferData, SSSParams) == 80);
    static_assert(offsetof(NVRHISceneRenderer::SubsurfaceScatteringConstantBufferData, Direction) == 96);
    static_assert(sizeof(NVRHISceneRenderer::SubsurfaceScatteringConstantBufferData) == 112);
    static_assert((sizeof(NVRHISceneRenderer::SubsurfaceScatteringConstantBufferData) % 16) == 0);

} // namespace Engivix::ShaderLayoutVerification
