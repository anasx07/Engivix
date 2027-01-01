// =========================================================================
// Engivix Engine - Deferred Shading, SSAO & Clustered Light Culling HLSL Shader
// Target Backends: Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =========================================================================

#define CLUSTER_GRID_X 16
#define CLUSTER_GRID_Y 9
#define CLUSTER_GRID_Z 24
#define TOTAL_CLUSTERS (CLUSTER_GRID_X * CLUSTER_GRID_Y * CLUSTER_GRID_Z) // 3456
#define MAX_LIGHTS_PER_CLUSTER 64
#define MAX_GLOBAL_LIGHT_INDICES 131072

#include "VirtualShadowMap.hlsli"
StructuredBuffer<VSMPageTableEntry> g_VSMPageTable : register(t17);
Texture2DArray g_VSMPhysicalAtlas : register(t18);

cbuffer SceneCB : register(b0)
{
    row_major float4x4 g_View;
    row_major float4x4 g_Proj;
    row_major float4x4 g_ViewProj;
    row_major float4x4 g_InvViewProj;
    row_major float4x4 g_LightSpaceMatrix;
    row_major float4x4 g_SpotLightSpaceMatrix;
    row_major float4x4 g_PrevViewProj;
    float4 g_CameraJitter;       // xy: Current Jitter (UV), zw: Previous Jitter (UV)
    float4 g_CameraPos;
    float4 g_SunDirection;
    float4 g_SunColor;
    float4 g_AmbientColor;
    float4 g_ShadowParams;       // x: DepthBias, y: NormalBias, z: ShadowIntensity, w: 1.0 / ShadowMapResolution
    float4 g_SpotLightPos;       // xyz: Position, w: Range
    float4 g_SpotLightDir;       // xyz: Direction, w: Intensity
    float4 g_SpotLightColor;     // rgb: Color, w: Falloff
    float4 g_SpotLightParams;    // x: cos(Inner), y: cos(Outer), z: CastShadows, w: NormalBias
    float4 g_PointLightPos;      // xyz: Position, w: Radius/Range
    float4 g_PointLightColor;    // rgb: Color, w: Intensity
    float4 g_PointLightParams;   // x: Falloff, y: CastShadows, z: DepthBias, w: NormalBias
    float4 g_ScreenParams;       // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_SSAOParams;         // x: Radius, y: Bias, z: Intensity, w: SampleCount
    float g_Time;
    float g_DeltaTime;
    float2 g_Padding;
    row_major float4x4 g_CascadeLightSpaceMatrices[4];
    float4 g_CascadeSplits;      // x: c0, y: c1, z: c2, w: c3
    float4 g_CascadeParams;
    row_major float4x4 g_SpotLightSpaceMatrices[4];
    float4 g_RayTracingParams;   // x: RTShadowEnabled, y: RTReflectionsEnabled, z: MaxDist, w: Samples
};

cbuffer ObjectCB : register(b1)
{
    row_major float4x4 g_Model;
    row_major float4x4 g_InvModel;
    row_major float4x4 g_PrevModel;
    uint g_BatchStartOffset;
    uint g_UseGPUInstancing;
    uint2 g_ObjPad;
};

#ifndef CUSTOM_MATERIAL_COMPUTE
cbuffer MaterialCB : register(b2)
{
    float4 g_BaseColor;
    float g_Metallic;
    float g_Roughness;
    float g_Specular;
    float g_UseAlbedoMap;
    float g_UseNormalMap;
    float g_UseRoughnessMap;
    float g_UseMetallicMap;
    float g_UseEmissionMap;
    float3 g_EmissionColor;
    float  g_ShadingModel;       // 0: DefaultLit, 1: Unlit, 2: Subsurface, 3: ClearCoat, 4: TwoSidedFoliage
    float4 g_SubsurfaceColor;    // rgb: Color, a: Radius
    float4 g_SubsurfaceParams;   // x: Thickness, y: CurvatureScale, z: TransmissionIntensity, w: Distortion
    float4 g_EffectParams;       // x: UVScrollU, y: UVScrollV, z: FresnelPower, w: FresnelIntensity
    float4 g_AnimationParams;    // x: PulseSpeed, y: WaveStrength, z: RadialSpinSpeed, w: Opacity
    float4 g_DistortionParams;   // x: DistortionStrength, y: DistortionSpeed, z: DistortionScale, w: SwirlStrength
    float4 g_HitFlashParams;     // rgb: HitFlashColor, w: HitFlashAmount
    float4 g_AlphaParams;        // x: MaskedEnabled, y: AlphaCutoff, z: TwoSided, w: Reserved
};
#endif

struct GPUPointLight {
    float4 Position;   // xyz: Position, w: Radius
    float4 Color;      // rgb: Color, w: Intensity
    float4 Params;     // x: Falloff, y: CastShadows, z: DepthBias, w: NormalBias
};

struct GPUSpotLight {
    float4 Position;   // xyz: Position, w: Range
    float4 Direction;  // xyz: Direction, w: Intensity
    float4 Color;      // rgb: Color, w: Falloff
    float4 Params;     // x: cos(Inner), y: cos(Outer), z: CastShadows, w: NormalBias
};

cbuffer LightArrayCB : register(b1)
{
    uint g_PointLightCount;
    uint g_SpotLightCount;
    float2 g_LightArrayPad;
    GPUPointLight g_PointLights[128];
    GPUSpotLight g_SpotLights[64];
};

cbuffer ClusterCB : register(b2)
{
    row_major float4x4 g_ClusterView;
    row_major float4x4 g_ClusterInvProj;
    float4   g_ClusterScreenDim;   // x: width, y: height, z: 1/w, w: 1/h
    float4   g_ClusterDepthParams; // x: zNear, y: zFar, z: log(zFar/zNear), w: 1/log(zFar/zNear)
    uint     g_ClusterPointLightCount;
    uint     g_ClusterSpotLightCount;
    uint     g_ClusterGridX;
    uint     g_ClusterGridY;
    uint     g_ClusterGridZ;
    uint     g_ClusterMaxLights;
    uint     g_UseClusteredCulling;
    uint     g_ClusterPad1;
};

// -------------------------------------------------------------------------
// Samplers
// -------------------------------------------------------------------------
#ifndef G_SAMPLER_DEFINED
#define G_SAMPLER_DEFINED 1
SamplerState g_Sampler                 : register(s0);
#endif
SamplerComparisonState g_ShadowSampler : register(s1);

// -------------------------------------------------------------------------
// Pass 1: G-Buffer Shaders
// -------------------------------------------------------------------------
#ifndef CUSTOM_MATERIAL_COMPUTE
Texture2D g_AlbedoTexture    : register(t0);
Texture2D g_NormalTexture    : register(t1);
Texture2D g_RoughnessTexture : register(t2);
Texture2D g_MetallicTexture  : register(t3);
Texture2D g_EmissionTexture  : register(t4);
#endif

struct GPUDrivenInstance
{
    row_major float4x4 Model;
    row_major float4x4 InvModel;
    row_major float4x4 PrevModel;
    float4 BoundingCenterRadius;
    float4 BoundingBoxMin;
    float4 BoundingBoxMax;
    uint IndexCount;
    uint StartIndexLocation;
    int  BaseVertexLocation;
    uint MaterialID;
    uint BatchID;
    uint BatchStartOffset;
    uint Flags;
    uint Pad0;
};

struct GPUMaterialData
{
    float4 BaseColor;
    float  Metallic;
    float  Roughness;
    float  Specular;
    float  UseAlbedoMap;
    float  UseNormalMap;
    float  UseRoughnessMap;
    float  UseMetallicMap;
    float  UseEmissionMap;
    float3 EmissionColor;
    float  ShadingModel;
    float4 SubsurfaceColor;
    float4 SubsurfaceParams;
    float4 EffectParams;
    float4 AnimationParams;
    float4 DistortionParams;
    float4 HitFlashParams;
    float4 AlphaParams;
    uint   AlbedoTexID;
    uint   NormalTexID;
    uint   RoughnessTexID;
    uint   MetallicTexID;
    uint   EmissionTexID;
    uint   PadTex0;
    uint   PadTex1;
    uint   PadTex2;
};

#ifdef ENGIVIX_BINDLESS_GBUFFER
Texture2D g_BindlessTextures[] : register(t0, space2);
#endif

StructuredBuffer<GPUDrivenInstance> g_InstanceBuffer           : register(t5);
StructuredBuffer<uint>              g_CompactedInstanceIndices : register(t6);
StructuredBuffer<GPUMaterialData>   g_MaterialBuffer           : register(t7);
struct BoneMatrixEntry
{
    row_major float4x4 Matrix;
};
StructuredBuffer<BoneMatrixEntry>    g_BoneMatrices            : register(t8);

struct VSInput
{
    float3 position     : POSITION;
    float3 normal       : NORMAL;
    float2 uv           : TEXCOORD0;
    float3 tangent      : TANGENT;
    float3 bitangent    : BINORMAL;
    int4   boneIDs      : BLENDINDICES;
    float4 boneWeights  : BLENDWEIGHT;
};

struct GBufferVSOutput
{
    float4 position    : SV_Position;
    float3 worldPos    : POSITION0;
    float3 normal      : NORMAL0;
    float2 uv          : TEXCOORD0;
    float3 tangent     : TANGENT0;
    float3 bitangent   : BINORMAL0;
    float4 currClipPos : TEXCOORD1;
    float4 prevClipPos : TEXCOORD2;
    nointerpolation uint materialID : TEXCOORD3;
};

typedef GBufferVSOutput PSInput;
#define PSINPUT_DEFINED 1

#include "MaterialTemplate.hlsli"

// -------------------------------------------------------------------------
// Octahedral Normal Encoding & Decoding
// Compresses 3D unit normal (x, y, z) into 2 signed channels (u, v) in [-1, 1]
// for storage in RG16_SNORM (4 bytes total instead of 8 bytes RGBA16_FLOAT).
// Saves 4 bytes per pixel while preserving sub-degree angular precision.
// -------------------------------------------------------------------------
float2 OctWrap(float2 v)
{
    float2 s = float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
    return (1.0f - abs(v.yx)) * s;
}

float2 OctahedralEncode(float3 n)
{
    float l = abs(n.x) + abs(n.y) + abs(n.z);
    if (l < 1e-6f) return float2(0.0f, 0.0f);
    n /= l;
    return (n.z >= 0.0f) ? n.xy : OctWrap(n.xy);
}

float3 OctahedralDecode(float2 f)
{
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? -t : t, n.y >= 0.0f ? -t : t);
    return normalize(n);
}

struct GBufferPSOutput
{
    float4 GBufferA : SV_Target0; // rgb: Albedo, a: Metallic
    float2 GBufferB : SV_Target1; // rg: Octahedral Normal (RG16_SNORM)
    float4 GBufferC : SV_Target2; // r: Roughness, g: AO, b: ShadingModel, a: SSSRadius
    float2 Velocity : SV_Target3; // rg: Motion Vectors (UV space delta, RG16_FLOAT)
};

GBufferVSOutput gbufferVS(VSInput input, uint instanceID : SV_InstanceID)
{
    GBufferVSOutput output;

    float4x4 model     = g_Model;
    float4x4 invModel  = g_InvModel;
    float4x4 prevModel = g_PrevModel;
    uint matID         = 0;
    uint bonePacked    = (g_ObjPad.x & 0xFFFFFu) | ((g_ObjPad.y & 0xFFFu) << 20);

    if (g_UseGPUInstancing != 0)
    {
        uint realInstanceIdx = g_CompactedInstanceIndices[g_BatchStartOffset + instanceID];
        GPUDrivenInstance inst = g_InstanceBuffer[realInstanceIdx];
        model      = inst.Model;
        invModel   = inst.InvModel;
        prevModel  = inst.PrevModel;
        matID      = inst.MaterialID;
        bonePacked = inst.Pad0;
    }

    float3 localPos  = input.position;
    float3 localNorm = input.normal;
    float3 localTang = input.tangent;
    float3 localBit  = input.bitangent;

    uint boneOffset = bonePacked & 0xFFFFFu;
    uint boneCount  = bonePacked >> 20;
    if (boneCount > 0)
    {
        float4 skPos  = float4(0.0f, 0.0f, 0.0f, 0.0f);
        float3 skNorm = float3(0.0f, 0.0f, 0.0f);
        float3 skTang = float3(0.0f, 0.0f, 0.0f);
        float3 skBit  = float3(0.0f, 0.0f, 0.0f);
        float totalW  = 0.0f;

        [unroll]
        for (int k = 0; k < 4; ++k)
        {
            int bId = input.boneIDs[k];
            float w = input.boneWeights[k];
            if (bId >= 0 && (uint)bId < boneCount && w > 1e-5f)
            {
                row_major float4x4 bm = g_BoneMatrices[boneOffset + (uint)bId].Matrix;
                float3x3 bm3 = (float3x3)bm;
                skPos  += mul(float4(localPos, 1.0f), bm) * w;
                skNorm += mul(localNorm, bm3) * w;
                skTang += mul(localTang, bm3) * w;
                skBit  += mul(localBit, bm3) * w;
                totalW += w;
            }
        }
        if (totalW > 1e-4f)
        {
            float invW = 1.0f / totalW;
            localPos  = skPos.xyz * invW;
            localNorm = (length(skNorm) > 1e-5f) ? normalize(skNorm) : input.normal;
            localTang = (length(skTang) > 1e-5f) ? normalize(skTang) : input.tangent;
            localBit  = (length(skBit) > 1e-5f) ? normalize(skBit) : input.bitangent;
        }
    }

    float4 worldPos    = mul(float4(localPos, 1.0f), model);
    output.worldPos    = worldPos.xyz;
    output.position    = mul(worldPos, g_ViewProj);
    output.normal      = normalize(mul(invModel, float4(localNorm, 0.0f)).xyz);
    output.tangent     = normalize(mul(float4(localTang, 0.0f), model).xyz);
    output.bitangent   = normalize(mul(float4(localBit, 0.0f), model).xyz);
    output.uv          = input.uv;
    output.currClipPos = output.position;
    output.prevClipPos = mul(mul(float4(localPos, 1.0f), prevModel), g_PrevViewProj);
    output.materialID  = matID;
    return output;
}

GBufferPSOutput gbufferPS(GBufferVSOutput input)
{
    MaterialInputs mat = ComputeMaterial(input);

#ifdef MATERIAL_BLEND_MASKED
    #ifndef MATERIAL_OPACITY_CLIP
    #define MATERIAL_OPACITY_CLIP 0.333f
    #endif
    clip(mat.Opacity - MATERIAL_OPACITY_CLIP);
#else
    #if defined(CUSTOM_MATERIAL_COMPUTE)
        float4 runtimeAlphaParams = (g_UseGPUInstancing != 0) ? g_MaterialBuffer[input.materialID].AlphaParams : float4(0.0f, 0.5f, 0.0f, 0.0f);
    #elif defined(ENGIVIX_BINDLESS_GBUFFER)
        float4 runtimeAlphaParams = (g_UseGPUInstancing != 0) ? g_MaterialBuffer[input.materialID].AlphaParams : g_AlphaParams;
    #else
        float4 runtimeAlphaParams = g_AlphaParams;
    #endif
    if (runtimeAlphaParams.x > 0.5f)
    {
        clip(mat.Opacity - max(runtimeAlphaParams.y, 0.01f));
    }
#endif

    GBufferPSOutput output;
    output.GBufferA = float4(mat.BaseColor, mat.Metallic);
    output.GBufferB = OctahedralEncode(mat.Normal);

    float shadingModel = mat.ShadingModel;
    float sssRadius = mat.SubsurfaceRadius;
    output.GBufferC = float4(mat.Roughness, mat.AO, shadingModel / 255.0f, sssRadius);

    float2 currUV = (input.currClipPos.xy / max(input.currClipPos.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
    float2 prevUV = (input.prevClipPos.xy / max(input.prevClipPos.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
    output.Velocity = (currUV - float2(g_CameraJitter.x, -g_CameraJitter.y)) - prevUV;
    return output;
}

GBufferPSOutput gbufferFallbackPS(GBufferVSOutput input)
{
    MaterialInputs mat = MakeMagentaFallbackMaterialInputs(input);

    GBufferPSOutput output;
    output.GBufferA = float4(mat.BaseColor, mat.Metallic);
    output.GBufferB = OctahedralEncode(mat.Normal);

    float shadingModel = mat.ShadingModel;
    float sssRadius = mat.SubsurfaceRadius;
    output.GBufferC = float4(mat.Roughness, mat.AO, shadingModel / 255.0f, sssRadius);

    float2 currUV = (input.currClipPos.xy / max(input.currClipPos.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
    float2 prevUV = (input.prevClipPos.xy / max(input.prevClipPos.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
    output.Velocity = (currUV - float2(g_CameraJitter.x, -g_CameraJitter.y)) - prevUV;
    return output;
}

// -------------------------------------------------------------------------
// Pass 2: Procedural Fullscreen Triangle
// -------------------------------------------------------------------------
struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

FullscreenVSOutput fullscreenVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 0.0f, 1.0f);
    return output;
}

// -------------------------------------------------------------------------
// Pass 3: Screen-Space Ambient Occlusion (SSAO)
// -------------------------------------------------------------------------
Texture2D g_DepthTexture        : register(t0);
Texture2D g_GBufferNormalTex    : register(t1);

static const float3 g_SSAOKernel[16] = {
    float3( 0.038f,  0.082f,  0.134f),
    float3(-0.124f,  0.045f,  0.211f),
    float3( 0.187f, -0.156f,  0.312f),
    float3(-0.254f, -0.198f,  0.423f),
    float3( 0.312f,  0.245f,  0.512f),
    float3(-0.389f,  0.287f,  0.601f),
    float3( 0.423f, -0.345f,  0.689f),
    float3(-0.487f, -0.389f,  0.745f),
    float3( 0.534f,  0.412f,  0.812f),
    float3(-0.578f,  0.456f,  0.867f),
    float3( 0.612f, -0.498f,  0.901f),
    float3(-0.645f, -0.523f,  0.934f),
    float3( 0.689f,  0.545f,  0.956f),
    float3(-0.723f,  0.567f,  0.978f),
    float3( 0.756f, -0.589f,  0.989f),
    float3(-0.801f, -0.612f,  1.000f)
};

float3 ReconstructWorldPos(float2 uv, float depth, float4x4 invViewProj)
{
    float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldPos = mul(clipPos, invViewProj);
    return worldPos.xyz / worldPos.w;
}

float ssaoPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_DepthTexture.SampleLevel(g_Sampler, input.uv, 0).r;
    bool isSky = (g_Padding.y > 0.5f) ? (depth <= 0.00001f) : (depth >= 1.0f || depth <= 0.00001f);
    if (isSky)
    {
        return 1.0f;
    }

    float3 worldPos = ReconstructWorldPos(input.uv, depth, g_InvViewProj);
    float3 viewPos = mul(float4(worldPos, 1.0f), g_View).xyz;

    float2 normalOct = g_GBufferNormalTex.SampleLevel(g_Sampler, input.uv, 0).xy;
    float3 worldNormal = OctahedralDecode(normalOct);
    float3 viewNormal = normalize(mul(float4(worldNormal, 0.0f), g_View).xyz);

    // Screen-space pseudo-random rotation per pixel
    float2 p = input.uv * g_ScreenParams.xy;
    float angle = frac(sin(dot(p, float2(12.9898f, 78.233f))) * 43758.5453f) * 6.2831853f;
    float3 randVec = float3(cos(angle), sin(angle), 0.0f);

    float3 tangent = normalize(randVec - viewNormal * dot(randVec, viewNormal));
    float3 bitangent = cross(viewNormal, tangent);
    float3x3 TBN = float3x3(tangent, bitangent, viewNormal);

    float radius = g_SSAOParams.x > 0.01f ? g_SSAOParams.x : 0.5f;
    float bias = g_SSAOParams.y > 0.0001f ? g_SSAOParams.y : 0.025f;
    float intensity = g_SSAOParams.z > 0.01f ? g_SSAOParams.z : 1.5f;

    float occlusion = 0.0f;
    [unroll]
    for (int i = 0; i < 16; ++i)
    {
        float3 sampleDir = mul(g_SSAOKernel[i], TBN);
        float3 samplePos = viewPos + sampleDir * radius;

        float4 offset = float4(samplePos, 1.0f);
        offset = mul(offset, g_Proj);
        offset.xyz /= offset.w;
        float2 sampleUV = float2(offset.x * 0.5f + 0.5f, -offset.y * 0.5f + 0.5f);

        if (sampleUV.x < 0.0f || sampleUV.x > 1.0f || sampleUV.y < 0.0f || sampleUV.y > 1.0f)
            continue;

        float sampleSceneDepth = g_DepthTexture.SampleLevel(g_Sampler, sampleUV, 0).r;
        float3 sampleWorldPos = ReconstructWorldPos(sampleUV, sampleSceneDepth, g_InvViewProj);
        float3 sampleViewPos = mul(float4(sampleWorldPos, 1.0f), g_View).xyz;

        float rangeCheck = smoothstep(0.0f, 1.0f, radius / (abs(viewPos.z - sampleViewPos.z) + 0.0001f));
        occlusion += (sampleViewPos.z >= samplePos.z + bias ? 1.0f : 0.0f) * rangeCheck;
    }

    occlusion = 1.0f - (occlusion / 16.0f) * intensity;
    return clamp(occlusion, 0.0f, 1.0f);
}

// -------------------------------------------------------------------------
// Bilateral Depth-Aware SSAO Blur Pass
// -------------------------------------------------------------------------
Texture2D g_RawSSAOTexture    : register(t0);
Texture2D g_BlurDepthTexture  : register(t1);

float LinearViewDepthFast(float rawDepth, float2 depthCoeffs)
{
    float denom = dot(float2(rawDepth, 1.0f), depthCoeffs);
    return 1.0f / max(abs(denom), 1e-6f);
}

float ssaoBlurPS(FullscreenVSOutput input) : SV_Target
{
    float2 texelSize = g_ScreenParams.zw;
    float result = 0.0f;
    float rawCenterDepth = g_BlurDepthTexture.SampleLevel(g_Sampler, input.uv, 0).r;

    // Fast analytical linear view depth parameters from g_Proj (row_major)
    // Avoids 2x 4x4 matrix multiplications per tap (50 mat4*vec4 per pixel)
    float2 depthCoeffs = float2(-g_Proj[2][3], g_Proj[2][2]) / max(abs(g_Proj[3][2]), 1e-6f);
    float centerDepth = LinearViewDepthFast(rawCenterDepth, depthCoeffs);
    float totalWeight = 0.0f;

    [unroll]
    for (int x = -2; x <= 2; ++x)
    {
        [unroll]
        for (int y = -2; y <= 2; ++y)
        {
            float2 offset = float2(x, y) * texelSize;
            float rawSampleDepth = g_BlurDepthTexture.SampleLevel(g_Sampler, input.uv + offset, 0).r;
            float sampleDepth = LinearViewDepthFast(rawSampleDepth, depthCoeffs);
            float depthDiff = abs(centerDepth - sampleDepth);
            float weight = exp(-depthDiff * 8.0f);

            result += g_RawSSAOTexture.SampleLevel(g_Sampler, input.uv + offset, 0).r * weight;
            totalWeight += weight;
        }
    }

    return totalWeight > 0.0001f ? (result / totalWeight) : 1.0f;
}

// -------------------------------------------------------------------------
// Clustered Light Culling Compute Shader
// -------------------------------------------------------------------------
RWStructuredBuffer<uint4> g_RWClusterGrid             : register(u0); // x: ptOffset, y: ptCount, z: spOffset, w: spCount
RWStructuredBuffer<uint>  g_RWGlobalLightIndexList    : register(u1);
RWStructuredBuffer<uint>  g_RWGlobalLightIndexAtomic  : register(u2); // [0]: point light counter, [1]: spot light counter

StructuredBuffer<GPUPointLight> g_AllPointLights      : register(t9);
StructuredBuffer<GPUSpotLight>  g_AllSpotLights       : register(t10);

[numthreads(16, 9, 1)]
void clusterCullingCS(uint3 DTid : SV_DispatchThreadID)
{
    uint cx = DTid.x;
    uint cy = DTid.y;
    uint cz = DTid.z;

    if (cx >= CLUSTER_GRID_X || cy >= CLUSTER_GRID_Y || cz >= CLUSTER_GRID_Z)
        return;

    uint clusterIndex = cz * (CLUSTER_GRID_X * CLUSTER_GRID_Y) + cy * CLUSTER_GRID_X + cx;

    // Early-out when there are no local point/spot lights to assign
    if (g_ClusterPointLightCount == 0 && g_ClusterSpotLightCount == 0)
    {
        g_RWClusterGrid[clusterIndex] = uint4(0, 0, 0, 0);
        return;
    }

    float2 tileMinUV = float2(float(cx) / float(CLUSTER_GRID_X), float(cy) / float(CLUSTER_GRID_Y));
    float2 tileMaxUV = float2(float(cx + 1) / float(CLUSTER_GRID_X), float(cy + 1) / float(CLUSTER_GRID_Y));

    float minX = tileMinUV.x * 2.0f - 1.0f;
    float maxX = tileMaxUV.x * 2.0f - 1.0f;
    float minY = (1.0f - tileMaxUV.y) * 2.0f - 1.0f;
    float maxY = (1.0f - tileMinUV.y) * 2.0f - 1.0f;

    float zNear = g_ClusterDepthParams.x;
    float zFar  = g_ClusterDepthParams.y;
    float tileNearZ = zNear * pow(max(zFar / zNear, 1.0001f), float(cz) / float(CLUSTER_GRID_Z));
    float tileFarZ  = zNear * pow(max(zFar / zNear, 1.0001f), float(cz + 1) / float(CLUSTER_GRID_Z));

    // Use interior NDC depth z=0.5 so frustum rays are valid for both Standard-Z and Reversed-Z
    float4 p0 = mul(float4(minX, minY, 0.5f, 1.0f), g_ClusterInvProj);
    float4 p1 = mul(float4(maxX, minY, 0.5f, 1.0f), g_ClusterInvProj);
    float4 p2 = mul(float4(minX, maxY, 0.5f, 1.0f), g_ClusterInvProj);
    float4 p3 = mul(float4(maxX, maxY, 0.5f, 1.0f), g_ClusterInvProj);

    float3 r0 = p0.xyz / p0.w;
    float3 r1 = p1.xyz / p1.w;
    float3 r2 = p2.xyz / p2.w;
    float3 r3 = p3.xyz / p3.w;

    float r0z = abs(r0.z) > 0.0001f ? r0.z : -1.0f;
    float r1z = abs(r1.z) > 0.0001f ? r1.z : -1.0f;
    float r2z = abs(r2.z) > 0.0001f ? r2.z : -1.0f;
    float r3z = abs(r3.z) > 0.0001f ? r3.z : -1.0f;

    float3 cNear0 = r0 * (-tileNearZ / r0z);
    float3 cNear1 = r1 * (-tileNearZ / r1z);
    float3 cNear2 = r2 * (-tileNearZ / r2z);
    float3 cNear3 = r3 * (-tileNearZ / r3z);

    float3 cFar0  = r0 * (-tileFarZ / r0z);
    float3 cFar1  = r1 * (-tileFarZ / r1z);
    float3 cFar2  = r2 * (-tileFarZ / r2z);
    float3 cFar3  = r3 * (-tileFarZ / r3z);

    float3 aabbMin = min(cNear0, min(cNear1, min(cNear2, min(cNear3, min(cFar0, min(cFar1, min(cFar2, cFar3)))))));
    float3 aabbMax = max(cNear0, max(cNear1, max(cNear2, max(cNear3, max(cFar0, max(cFar1, max(cFar2, cFar3)))))));

    uint localPointIndices[MAX_LIGHTS_PER_CLUSTER];
    uint localPointCount = 0;
    uint totalPointLights = g_ClusterPointLightCount;

    for (uint pIdx = 0; pIdx < totalPointLights; ++pIdx)
    {
        GPUPointLight pl = g_AllPointLights[pIdx];
        if (pl.Color.w <= 0.001f) continue;

        float3 posView = mul(float4(pl.Position.xyz, 1.0f), g_ClusterView).xyz;
        float radius = pl.Position.w * 1.08f; // Small conservative margin prevents hard tile-edge seams

        float3 closestPt = clamp(posView, aabbMin, aabbMax);
        float3 delta = closestPt - posView;
        if (dot(delta, delta) <= (radius * radius))
        {
            if (localPointCount < MAX_LIGHTS_PER_CLUSTER)
            {
                localPointIndices[localPointCount++] = pIdx;
            }
        }
    }

    uint localSpotIndices[MAX_LIGHTS_PER_CLUSTER];
    uint localSpotCount = 0;
    uint totalSpotLights = g_ClusterSpotLightCount;

    for (uint sIdx = 0; sIdx < totalSpotLights; ++sIdx)
    {
        GPUSpotLight sl = g_AllSpotLights[sIdx];
        if (sl.Direction.w <= 0.001f) continue;

        float3 posView = mul(float4(sl.Position.xyz, 1.0f), g_ClusterView).xyz;
        float range = sl.Position.w * 1.08f; // Small conservative margin prevents hard tile-edge seams

        float3 closestPt = clamp(posView, aabbMin, aabbMax);
        float3 delta = closestPt - posView;
        if (dot(delta, delta) <= (range * range))
        {
            if (localSpotCount < MAX_LIGHTS_PER_CLUSTER)
            {
                localSpotIndices[localSpotCount++] = sIdx;
            }
        }
    }

    uint pointOffset = 0;
    if (localPointCount > 0)
    {
        InterlockedAdd(g_RWGlobalLightIndexAtomic[0], localPointCount, pointOffset);
        for (uint i = 0; i < localPointCount; ++i)
        {
            if (pointOffset + i < MAX_GLOBAL_LIGHT_INDICES)
            {
                g_RWGlobalLightIndexList[pointOffset + i] = localPointIndices[i];
            }
        }
    }

    uint spotOffset = 0;
    if (localSpotCount > 0)
    {
        InterlockedAdd(g_RWGlobalLightIndexAtomic[1], localSpotCount, spotOffset);
        for (uint j = 0; j < localSpotCount; ++j)
        {
            if (spotOffset + j < MAX_GLOBAL_LIGHT_INDICES)
            {
                g_RWGlobalLightIndexList[spotOffset + j] = localSpotIndices[j];
            }
        }
    }

    g_RWClusterGrid[clusterIndex] = uint4(pointOffset, localPointCount, spotOffset, localSpotCount);
}

// -------------------------------------------------------------------------
// Pass 4: Deferred Lighting (Cluster & Multi-Light GGX PBR)
// -------------------------------------------------------------------------
Texture2D g_GBufferAlbedo       : register(t0);
Texture2D g_GBufferNormal       : register(t1);
Texture2D g_GBufferMaterial     : register(t2);
Texture2D g_GBufferEmissive     : register(t3);
Texture2D g_GBufferSceneDepth   : register(t4);
Texture2D g_SSAOBlurredTexture  : register(t5);
Texture2DArray g_ShadowMapTexture : register(t6);

TextureCube g_IrradianceMap     : register(t13);
TextureCube g_PrefilterMap      : register(t14);
Texture2D   g_BRDFLutTexture    : register(t15);
Texture2D   g_RayTracedShadowTexture : register(t16);
Texture2D   g_PointShadowAtlas  : register(t19);
StructuredBuffer<float4> g_PointShadowAtlasRects : register(t20);
struct SpotShadowMatrixEntry
{
    row_major float4x4 Matrix;
};
StructuredBuffer<SpotShadowMatrixEntry> g_SpotShadowAtlasMatrices : register(t21);

StructuredBuffer<uint4> g_ClusterGrid          : register(t11);
StructuredBuffer<uint>  g_GlobalLightIndexList : register(t12);

static const float PI = 3.14159265359f;

float DistributionGGX(float3 N, float3 H, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0f);
    float NdotH2 = NdotH * NdotH;
    float denom = (NdotH2 * (a2 - 1.0f) + 1.0f);
    return a2 / (PI * denom * denom + 1e-7f);
}

float GeometrySchlickGGX(float NdotV, float roughness)
{
    float r = (roughness + 1.0f);
    float k = (r * r) / 8.0f;
    return NdotV / (NdotV * (1.0f - k) + k + 1e-7f);
}

float GeometrySmith(float3 N, float3 V, float3 L, float roughness)
{
    float NdotV = max(dot(N, V), 0.0f);
    float NdotL = max(dot(N, L), 0.0f);
    return GeometrySchlickGGX(NdotV, roughness) * GeometrySchlickGGX(NdotL, roughness);
}

float3 FresnelSchlick(float cosTheta, float3 F0)
{
    return F0 + (1.0f - F0) * pow(clamp(1.0f - cosTheta, 0.0f, 1.0f), 5.0f);
}

float3 FresnelSchlickRoughness(float cosTheta, float3 F0, float roughness)
{
    return F0 + (max(float3(1.0f - roughness, 1.0f - roughness, 1.0f - roughness), F0) - F0) * pow(clamp(1.0f - cosTheta, 0.0f, 1.0f), 5.0f);
}

float2 EnvBRDFApprox(float roughness, float NoV)
{
    const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
    float4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28f * NoV)) * r.x + r.y;
    return float2(-1.04f, 0.04f) * a004 + r.zw;
}

float SampleSingleCascade(float3 worldPos, float3 N, int cascade)
{
    float normalBias = g_ShadowParams.y * (1.0f + float(cascade) * 1.5f);
    float3 sunDirToLight = normalize(-g_SunDirection.xyz);
    float slopeFactor = saturate(1.0f - max(dot(N, sunDirToLight), 0.0f));
    float depthBias = (g_ShadowParams.x + slopeFactor * 0.003f) * (1.0f + float(cascade) * 1.5f);

    float3 biasedPos = worldPos + N * normalBias;
    float4 lightSpacePos = mul(float4(biasedPos, 1.0f), g_CascadeLightSpaceMatrices[cascade]);
    float3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

    float2 shadowUV;
    shadowUV.x = projCoords.x * 0.5f + 0.5f;
    shadowUV.y = -projCoords.y * 0.5f + 0.5f;
    float currentDepth = projCoords.z - depthBias;

    if (shadowUV.x < 0.001f || shadowUV.x > 0.999f ||
        shadowUV.y < 0.001f || shadowUV.y > 0.999f ||
        projCoords.z > 1.0f || projCoords.z < 0.0f)
    {
        return 1.0f;
    }

    float shadow = 0.0f;
    float texelSize = g_CascadeParams.w;

    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            float2 offset = float2(x, y) * texelSize;
            shadow += g_ShadowMapTexture.SampleCmpLevelZero(
                g_ShadowSampler,
                float3(shadowUV + offset, float(cascade)),
                currentDepth
            );
        }
    }
    return shadow / 9.0f;
}

float CalculateDirectionalShadow(float3 worldPos, float3 N, float viewDepth, inout float3 debugTint)
{
    // Return full light beyond cascade 3 max distance (prevents distant floor from turning black)
    if (viewDepth > g_CascadeSplits[3])
    {
        return 1.0f;
    }

    // 1. Select Cascade based on view-space linear depth
    int cascadeIndex = 3;
    [unroll]
    for (int i = 0; i < 3; ++i)
    {
        if (viewDepth < g_CascadeSplits[i])
        {
            cascadeIndex = i;
            break;
        }
    }

    // 2. Debug Cascade Visualization
    if (g_CascadeParams.z > 0.5f)
    {
        if (cascadeIndex == 0) debugTint = float3(1.0f, 0.25f, 0.25f);      // Red: Close
        else if (cascadeIndex == 1) debugTint = float3(0.25f, 1.0f, 0.25f); // Green: Near-Mid
        else if (cascadeIndex == 2) debugTint = float3(0.25f, 0.5f, 1.0f);  // Blue: Mid-Far
        else debugTint = float3(1.0f, 0.9f, 0.2f);                          // Yellow: Far
    }

    // 3. Primary Cascade Shadow Sample
    float shadow = SampleSingleCascade(worldPos, N, cascadeIndex);

    // 4. Smooth Cascade Seam Blending (eliminates harsh resolution boundary lines)
    if (cascadeIndex < 3)
    {
        float splitDist = g_CascadeSplits[cascadeIndex];
        float prevSplit = (cascadeIndex == 0) ? 0.1f : g_CascadeSplits[cascadeIndex - 1];
        float cascadeSpan = splitDist - prevSplit;
        float blendBand = max(cascadeSpan * g_CascadeParams.y, 0.5f);
        float blendStart = splitDist - blendBand;

        if (viewDepth > blendStart)
        {
            float blendWeight = clamp((viewDepth - blendStart) / blendBand, 0.0f, 1.0f);
            float nextShadow = SampleSingleCascade(worldPos, N, cascadeIndex + 1);
            shadow = lerp(shadow, nextShadow, blendWeight);

            if (g_CascadeParams.z > 0.5f)
            {
                float3 nextColor;
                if (cascadeIndex + 1 == 1) nextColor = float3(0.25f, 1.0f, 0.25f);
                else if (cascadeIndex + 1 == 2) nextColor = float3(0.25f, 0.5f, 1.0f);
                else nextColor = float3(1.0f, 0.9f, 0.2f);
                debugTint = lerp(debugTint, nextColor, blendWeight * 0.5f);
            }
        }
    }

    return lerp(1.0f - g_ShadowParams.z, 1.0f, shadow);
}

// Shared Dynamic 2D Shadow Atlas Spot Light sampling (Frostbite / Unity HDRP / Doom Eternal).
// Spot light tiles live in g_PointShadowAtlasRects[768 + spotAtlasIdx].
float CalculateSpotShadow(float3 worldPos, float3 N, int spotAtlasIdx)
{
    if (spotAtlasIdx < 0)
    {
        return 1.0f;
    }

    float4 rect = g_PointShadowAtlasRects[768 + spotAtlasIdx];
    if (rect.z <= 0.0f || rect.w <= 0.0f)
    {
        return 1.0f;
    }

    float4x4 lightMatrix = g_SpotShadowAtlasMatrices[spotAtlasIdx].Matrix;
    float3 biasedPos = worldPos + N * 0.02f;
    float4 lightSpacePos = mul(float4(biasedPos, 1.0f), lightMatrix);
    if (lightSpacePos.w <= 0.0001f)
    {
        return 1.0f;
    }
    float3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

    float2 uv;
    uv.x = projCoords.x * 0.5f + 0.5f;
    uv.y = -projCoords.y * 0.5f + 0.5f;
    if (uv.x < 0.001f || uv.x > 0.999f ||
        uv.y < 0.001f || uv.y > 0.999f ||
        projCoords.z > 1.0f || projCoords.z < 0.0f)
    {
        return 1.0f;
    }

    float currentDepth = projCoords.z - 0.0015f;
    float2 atlasMin = rect.xy;
    float2 atlasMax = rect.xy + rect.zw;
    float2 baseUV = atlasMin + saturate(uv) * rect.zw;
    const float atlasTexel = 1.0f / 4096.0f;

    float shadow = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float2 sampleUV = clamp(baseUV + float2(x, y) * atlasTexel, atlasMin, atlasMax);
            shadow += g_PointShadowAtlas.SampleCmpLevelZero(g_ShadowSampler, sampleUV, currentDepth);
        }
    }
    return shadow * (1.0f / 9.0f);
}

// Dynamic 2D Shadow Atlas sampling (Frostbite / Unity HDRP / Doom Eternal standard).
// Selects the major-axis cubemap face matching D3D12/Vulkan lookAtLH + perspectiveLH_ZO,
// maps into the light's dynamically allocated tile inside the 4096x4096 D32 atlas,
// and performs a clamped 3x3 PCF filter with zero cross-tile bleeding.
float CalculatePointShadowAtlas(float3 worldPos, float3 N, float3 lightPos, float lightRadius, int faceBase)
{
    float3 biasedPos = worldPos + N * 0.02f;
    float3 d = biasedPos - lightPos;
    float3 ad = abs(d);

    int face = 0;
    float major = 1.0f;
    float2 uv = float2(0.5f, 0.5f);

    if (ad.x >= ad.y && ad.x >= ad.z)
    {
        if (d.x > 0.0f)
        {
            face = 0; // +X
            major = d.x;
            uv = float2(-d.z, -d.y) / major * 0.5f + 0.5f;
        }
        else
        {
            face = 1; // -X
            major = -d.x;
            uv = float2(d.z, -d.y) / major * 0.5f + 0.5f;
        }
    }
    else if (ad.y >= ad.x && ad.y >= ad.z)
    {
        if (d.y > 0.0f)
        {
            face = 2; // +Y
            major = d.y;
            uv = float2(d.x, d.z) / major * 0.5f + 0.5f;
        }
        else
        {
            face = 3; // -Y
            major = -d.y;
            uv = float2(d.x, -d.z) / major * 0.5f + 0.5f;
        }
    }
    else
    {
        if (d.z > 0.0f)
        {
            face = 4; // +Z
            major = d.z;
            uv = float2(d.x, -d.y) / major * 0.5f + 0.5f;
        }
        else
        {
            face = 5; // -Z
            major = -d.z;
            uv = float2(-d.x, -d.y) / major * 0.5f + 0.5f;
        }
    }

    const float f = lightRadius;
    const float n = 0.1f;
    if (major >= f || major <= n)
    {
        return 1.0f;
    }

    float4 rect = g_PointShadowAtlasRects[faceBase + face]; // (uMin, vMin, uScale, vScale)
    if (rect.z <= 0.0f || rect.w <= 0.0f)
    {
        return 1.0f;
    }

    float normZ = (f / (f - n)) * (1.0f - n / major);
    float compareDepth = normZ - 0.002f;

    float2 atlasMin = rect.xy;
    float2 atlasMax = rect.xy + rect.zw;
    float2 baseUV = atlasMin + saturate(uv) * rect.zw;
    const float atlasTexel = 1.0f / 4096.0f;

    float shadow = 0.0f;
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float2 sampleUV = clamp(baseUV + float2(x, y) * atlasTexel, atlasMin, atlasMax);
            shadow += g_PointShadowAtlas.SampleCmpLevelZero(g_ShadowSampler, sampleUV, compareDepth);
        }
    }
    return shadow * (1.0f / 9.0f);
}

// Physically-based windowed inverse-square attenuation (UE4/5 & Frostbite standard).
// Smoothly reaches exact 0 at dist == radius while eliminating harsh bright circular hotspots.
float ComputeWindowedInverseSquareAttenuation(float dist, float radius, float falloffExponent)
{
    float invRadius = 1.0f / max(radius, 0.001f);
    float ratio = saturate(dist * invRadius);
    float ratio2 = ratio * ratio;
    float window = saturate(1.0f - ratio2 * ratio2);
    window *= window;
    float distSq = max(dist * dist, 0.01f);
    float invSq = 1.0f / (distSq + 1.0f);
    float expScale = clamp(falloffExponent * 0.5f, 0.5f, 3.0f);
    float smoothWindow = (window > 0.0001f) ? pow(window, expScale) : 0.0f;
    return invSq * smoothWindow;
}

void EvaluatePointLight(
    GPUPointLight pl,
    uint pIdx,
    float3 worldPos,
    float3 N,
    float3 V,
    float roughness,
    float metallic,
    float3 baseColor,
    float3 F0,
    bool isSubsurface,
    bool isFoliage,
    float3 subsurfaceColor,
    float thickness,
    inout float3 directLighting
)
{
    if (pl.Color.w <= 0.001f) return;

    float3 toPt = pl.Position.xyz - worldPos;
    float dist = length(toPt);
    if (dist < pl.Position.w && dist > 0.001f)
    {
        float3 L = toPt / dist;
        float3 H = normalize(V + L);
        float NdotL = max(dot(N, L), 0.0f);
        float atten = ComputeWindowedInverseSquareAttenuation(dist, pl.Position.w, pl.Params.x);
        float3 radiance = pl.Color.rgb * pl.Color.w;

        float shadow = 1.0f;
        int atlasFaceBase = int(round(pl.Params.z));
        if (pl.Params.y > 0.5f && atlasFaceBase >= 0)
        {
            shadow = CalculatePointShadowAtlas(worldPos, N, pl.Position.xyz, pl.Position.w, atlasFaceBase);
        }

        if (NdotL > 0.0f)
        {
            float NDF = DistributionGGX(N, H, roughness);
            float G   = GeometrySmith(N, V, L, roughness);
            float3 F  = FresnelSchlick(max(dot(H, V), 0.0f), F0);

            float3 kS = F;
            float3 kD = (float3(1.0f, 1.0f, 1.0f) - kS) * (1.0f - metallic);

            float3 numerator = NDF * G * F;
            float denominator = 4.0f * max(dot(N, V), 0.0f) * NdotL + 0.0001f;
            float3 spec = numerator / denominator;

            directLighting += (kD * baseColor / PI + spec) * radiance * NdotL * atten * shadow;
        }

        // Subsurface & Foliage transmission from point light
        if (isSubsurface || isFoliage)
        {
            float3 transL = L + N * (isSubsurface ? 0.6f : 0.4f);
            float transDot = saturate(dot(-V, normalize(transL)));
            float transGlow = pow(transDot, isSubsurface ? 6.0f : 4.0f);
            float3 trans = subsurfaceColor * radiance * transGlow * (1.0f - thickness) * atten * (isSubsurface ? 0.6f : 1.0f);
            directLighting += trans;
        }
    }
}

void EvaluateSpotLight(
    GPUSpotLight sl,
    uint sIdx,
    float3 worldPos,
    float3 N,
    float3 V,
    float roughness,
    float metallic,
    float3 baseColor,
    float3 F0,
    bool isSubsurface,
    bool isFoliage,
    float3 subsurfaceColor,
    float thickness,
    inout float3 directLighting
)
{
    if (sl.Direction.w <= 0.001f) return;

    float3 toSpot = sl.Position.xyz - worldPos;
    float dist = length(toSpot);
    if (dist < sl.Position.w && dist > 0.001f)
    {
        float3 L = toSpot / dist;
        float cosTheta = dot(-L, normalize(sl.Direction.xyz));
        float cosInner = sl.Params.x;
        float cosOuter = sl.Params.y;

        if (cosTheta > cosOuter)
        {
            float spotEffect = smoothstep(cosOuter, cosInner, cosTheta);
            float atten = spotEffect * ComputeWindowedInverseSquareAttenuation(dist, sl.Position.w, sl.Color.w);
            float3 radiance = sl.Color.rgb * sl.Direction.w;

            float3 H = normalize(V + L);
            float NdotL = max(dot(N, L), 0.0f);

            if (NdotL > 0.0f)
            {
                float shadow = 1.0f;
                int spotAtlasIdx = int(round(sl.Params.w));
                if (sl.Params.z > 0.5f && spotAtlasIdx >= 0)
                {
                    shadow = CalculateSpotShadow(worldPos, N, spotAtlasIdx);
                }

                float NDF = DistributionGGX(N, H, roughness);
                float G   = GeometrySmith(N, V, L, roughness);
                float3 F  = FresnelSchlick(max(dot(H, V), 0.0f), F0);

                float3 kS = F;
                float3 kD = (float3(1.0f, 1.0f, 1.0f) - kS) * (1.0f - metallic);

                float3 numerator = NDF * G * F;
                float denominator = 4.0f * max(dot(N, V), 0.0f) * NdotL + 0.0001f;
                float3 spec = numerator / denominator;

                directLighting += (kD * baseColor / PI + spec) * radiance * NdotL * atten * shadow;
            }

            // Subsurface & Foliage transmission from spot light
            if (isSubsurface || isFoliage)
            {
                float3 transL = L + N * (isSubsurface ? 0.6f : 0.4f);
                float transDot = saturate(dot(-V, normalize(transL)));
                float transGlow = pow(transDot, isSubsurface ? 6.0f : 4.0f);
                float3 trans = subsurfaceColor * radiance * transGlow * (1.0f - thickness) * atten * (isSubsurface ? 0.6f : 1.0f);
                directLighting += trans;
            }
        }
    }
}

float4 deferredLightingPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferSceneDepth.SampleLevel(g_Sampler, input.uv, 0).r;
    bool isSky = (g_Padding.y > 0.5f) ? (depth <= 0.00001f) : (depth >= 1.0f || depth <= 0.00001f);
    if (isSky)
    {
        discard;
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float4 gAlbedo = g_GBufferAlbedo.SampleLevel(g_Sampler, input.uv, 0);
    float2 gNormalOct = g_GBufferNormal.SampleLevel(g_Sampler, input.uv, 0).xy;
    float4 gMat    = g_GBufferMaterial.SampleLevel(g_Sampler, input.uv, 0);
    float4 gEmiss  = g_GBufferEmissive.SampleLevel(g_Sampler, input.uv, 0);
    float  ssao    = g_SSAOBlurredTexture.SampleLevel(g_Sampler, input.uv, 0).r;

    float3 baseColor = gAlbedo.rgb;
    float metallic   = gAlbedo.a;
    float3 N         = OctahedralDecode(gNormalOct);
    float roughness  = clamp(gMat.r, 0.04f, 1.0f);
    float matAO      = gMat.g;
    float3 emissive  = gEmiss.rgb;

    float shadingModel = round(gMat.b * 255.0f);
    float3 subsurfaceColor = baseColor;
    float thickness = 0.5f;
    float sssRadius = max(gMat.a * 10.0f, 0.1f);
    bool isSubsurface = (abs(shadingModel - 2.0f) < 0.5f);
    bool isFoliage = (abs(shadingModel - 4.0f) < 0.5f);
    bool isUnlit = (abs(shadingModel - 1.0f) < 0.5f);

    if (isUnlit)
    {
        if (g_Padding.x > 0.5f)
        {
            return float4(baseColor, 1.0f);
        }
        float3 tonemapped = baseColor / (baseColor + float3(1.0f, 1.0f, 1.0f));
        tonemapped = pow(tonemapped, float3(1.0f / 2.2f, 1.0f / 2.2f, 1.0f / 2.2f));
        return float4(tonemapped, 1.0f);
    }

    float3 worldPos = ReconstructWorldPos(input.uv, depth, g_InvViewProj);
    float3 V = normalize(g_CameraPos.xyz - worldPos);

    float3 F0 = float3(0.04f, 0.04f, 0.04f);
    F0 = lerp(F0, baseColor, metallic);

    float3 directLighting = float3(0.0f, 0.0f, 0.0f);

    // ---------------------------------------------------------------------
    // 1. Directional Light (Sun)
    // ---------------------------------------------------------------------
    float3 sunL = normalize(-g_SunDirection.xyz);
    float3 sunH = normalize(V + sunL);
    float sunNdotL = max(dot(N, sunL), 0.0f);
    float viewDepth = abs(mul(float4(worldPos, 1.0f), g_View).z);
    float3 csmDebugTint = float3(1.0f, 1.0f, 1.0f);

    float shadow = 1.0f;
    if (g_RayTracingParams.x > 0.5f)
    {
        float rtShadow = g_RayTracedShadowTexture.SampleLevel(g_Sampler, input.uv, 0).r;
        float csmShadow = CalculateDirectionalShadow(worldPos, N, viewDepth, csmDebugTint);
        bool vsmResident = false;
        float vsmShadow = CalculateVirtualShadow(worldPos, N, viewDepth, g_VSMPageTable, g_VSMPhysicalAtlas, g_ShadowSampler, vsmResident);
        shadow = min(rtShadow, vsmResident ? vsmShadow : csmShadow);
    }
    else
    {
        bool vsmResident = false;
        float vsmShadow = CalculateVirtualShadow(worldPos, N, viewDepth, g_VSMPageTable, g_VSMPhysicalAtlas, g_ShadowSampler, vsmResident);
        shadow = vsmResident ? vsmShadow : CalculateDirectionalShadow(worldPos, N, viewDepth, csmDebugTint);
    }

    if (isSubsurface)
    {
        // Subsurface Skin Shading (Pre-integrated Curvature Wrap + Terminator Glow)
        float deltaN = length(fwidth(N));
        float deltaP = length(fwidth(worldPos));
        float curvature = saturate((deltaN / max(deltaP, 0.001f)) * 0.05f);

        float sssWrap = 0.35f;
        float wrapNdotL = saturate((dot(N, sunL) + sssWrap) / ((1.0f + sssWrap) * (1.0f + sssWrap)));
        float terminator = pow(saturate(1.0f - abs(dot(N, sunL))), 2.5f) * (curvature * 1.5f + 0.2f);
        float3 skinScatterGlow = subsurfaceColor * terminator;

        float NDF = DistributionGGX(N, sunH, roughness);
        float G   = GeometrySmith(N, V, sunL, roughness);
        float3 F  = FresnelSchlick(max(dot(sunH, V), 0.0f), F0);
        float3 sunSpecular = (NDF * G * F) / (4.0f * max(dot(N, V), 0.0f) * max(sunNdotL, 0.001f) + 0.0001f);

        float sssShadow = lerp(0.2f, 1.0f, shadow);
        float3 kS = F;
        float3 kD = (float3(1.0f, 1.0f, 1.0f) - kS) * (1.0f - metallic);
        directLighting += ((kD * baseColor / PI + skinScatterGlow) * wrapNdotL * sssShadow + sunSpecular * shadow) * g_SunColor.rgb * csmDebugTint;

        // Backlight Transmission (through ears, nostrils, thin flesh)
        float3 transL = sunL + N * 0.7f;
        float transDot = saturate(dot(-V, normalize(transL)));
        float transGlow = pow(transDot, 6.0f) * 2.0f;
        float3 skinTransmission = subsurfaceColor * g_SunColor.rgb * transGlow * (1.0f - thickness) * 0.75f;
        directLighting += skinTransmission;
    }
    else if (isFoliage)
    {
        // Two-Sided Foliage: wrap diffuse + backlight transmission
        float foliageWrap = 0.4f;
        float fNdotL = saturate((dot(N, sunL) + foliageWrap) / ((1.0f + foliageWrap) * (1.0f + foliageWrap)));
        float backNdotL = saturate(dot(-N, sunL)) * 0.85f;

        float NDF = DistributionGGX(N, sunH, roughness);
        float G   = GeometrySmith(N, V, sunL, roughness);
        float3 F  = FresnelSchlick(max(dot(sunH, V), 0.0f), F0);
        float3 sunSpecular = (NDF * G * F) / (4.0f * max(dot(N, V), 0.0f) * max(sunNdotL, 0.001f) + 0.0001f);

        float3 kS = F;
        float3 kD = (float3(1.0f, 1.0f, 1.0f) - kS) * (1.0f - metallic);
        directLighting += (kD * baseColor / PI * (fNdotL * shadow + backNdotL * subsurfaceColor * 0.6f) + sunSpecular * shadow) * g_SunColor.rgb * csmDebugTint;

        float3 foliageTransL = sunL + N * 0.4f;
        float foliageTransDot = saturate(dot(-V, normalize(foliageTransL)));
        float3 foliageTransmission = subsurfaceColor * g_SunColor.rgb * pow(foliageTransDot, 4.0f) * (1.0f - thickness) * 1.5f;
        directLighting += foliageTransmission;
    }
    else if (sunNdotL > 0.0f)
    {
        float NDF = DistributionGGX(N, sunH, roughness);
        float G   = GeometrySmith(N, V, sunL, roughness);
        float3 F  = FresnelSchlick(max(dot(sunH, V), 0.0f), F0);

        float3 kS = F;
        float3 kD = (float3(1.0f, 1.0f, 1.0f) - kS) * (1.0f - metallic);

        float3 numerator = NDF * G * F;
        float denominator = 4.0f * max(dot(N, V), 0.0f) * sunNdotL + 0.0001f;
        float3 sunSpecular = numerator / denominator;

        directLighting += (kD * baseColor / PI + sunSpecular) * g_SunColor.rgb * sunNdotL * shadow * csmDebugTint;
    }

    // ---------------------------------------------------------------------
    // 2. Point Lights & Spot Lights (Clustered or Fallback Array)
    // ---------------------------------------------------------------------
    if (g_UseClusteredCulling > 0)
    {
        float3 viewPos = mul(float4(worldPos, 1.0f), g_ClusterView).xyz;
        float viewDepth = max(-viewPos.z, g_ClusterDepthParams.x);

        uint cx = min(uint(input.uv.x * float(g_ClusterGridX)), g_ClusterGridX - 1);
        uint cy = min(uint(input.uv.y * float(g_ClusterGridY)), g_ClusterGridY - 1);

        float zRatio = clamp(viewDepth / g_ClusterDepthParams.x, 1.0f, g_ClusterDepthParams.y / g_ClusterDepthParams.x);
        float sliceNorm = log(zRatio) * g_ClusterDepthParams.w;
        uint cz = clamp(uint(sliceNorm * float(g_ClusterGridZ)), 0u, g_ClusterGridZ - 1);

        uint clusterIndex = cz * (g_ClusterGridX * g_ClusterGridY) + cy * g_ClusterGridX + cx;
        uint4 clusterRecord = g_ClusterGrid[clusterIndex];

        uint culledPointOffset = clusterRecord.x;
        uint culledPointCount  = min(clusterRecord.y, g_ClusterMaxLights);
        for (uint i = 0; i < culledPointCount; ++i)
        {
            uint pIdx = g_GlobalLightIndexList[culledPointOffset + i];
            GPUPointLight pl = g_AllPointLights[pIdx];
            EvaluatePointLight(pl, pIdx, worldPos, N, V, roughness, metallic, baseColor, F0, isSubsurface, isFoliage, subsurfaceColor, thickness, directLighting);
        }

        uint culledSpotOffset = clusterRecord.z;
        uint culledSpotCount  = min(clusterRecord.w, g_ClusterMaxLights);
        for (uint j = 0; j < culledSpotCount; ++j)
        {
            uint sIdx = g_GlobalLightIndexList[culledSpotOffset + j];
            GPUSpotLight sl = g_AllSpotLights[sIdx];
            EvaluateSpotLight(sl, sIdx, worldPos, N, V, roughness, metallic, baseColor, F0, isSubsurface, isFoliage, subsurfaceColor, thickness, directLighting);
        }
    }
    else
    {
        uint numPointLights = min(g_PointLightCount, 128u);
        for (uint pIdx = 0; pIdx < numPointLights; ++pIdx)
        {
            GPUPointLight pl = g_PointLights[pIdx];
            EvaluatePointLight(pl, pIdx, worldPos, N, V, roughness, metallic, baseColor, F0, isSubsurface, isFoliage, subsurfaceColor, thickness, directLighting);
        }

        uint numSpotLights = min(g_SpotLightCount, 64u);
        for (uint sIdx = 0; sIdx < numSpotLights; ++sIdx)
        {
            GPUSpotLight sl = g_SpotLights[sIdx];
            EvaluateSpotLight(sl, sIdx, worldPos, N, V, roughness, metallic, baseColor, F0, isSubsurface, isFoliage, subsurfaceColor, thickness, directLighting);
        }
    }

    // ---------------------------------------------------------------------
    // 3. Image-Based Lighting (Split-Sum IBL) + SSAO + Emissive
    // ---------------------------------------------------------------------
    float3 emissiveColor = (isSubsurface || isFoliage) ? float3(0.0f, 0.0f, 0.0f) : emissive;
    float aoTerm = max(ssao * matAO, 0.25f);

    float NdotV = max(dot(N, V), 0.001f);
    float3 R = reflect(-V, N);

    // Fresnel with roughness attenuation for ambient environment reflection
    float3 F_ibl = FresnelSchlickRoughness(NdotV, F0, roughness);

    // Diffuse IBL (Irradiance)
    float3 kS_ibl = F_ibl;
    float3 kD_ibl = (1.0f - kS_ibl) * (1.0f - metallic);
    float3 irradiance = g_IrradianceMap.SampleLevel(g_Sampler, N, 0).rgb;
    irradiance = max(irradiance, g_AmbientColor.rgb);
    float3 diffuseIBL = irradiance * baseColor * kD_ibl;

    // Specular IBL (Prefiltered Environment Map + 2D BRDF LUT)
    // 5 mip levels: Mip 0 (roughness=0.0) to Mip 4 (roughness=1.0)
    float maxPrefilterLod = 4.0f;
    float prefilterLod = roughness * maxPrefilterLod;
    float3 prefilteredColor = g_PrefilterMap.SampleLevel(g_Sampler, R, prefilterLod).rgb;
    prefilteredColor = max(prefilteredColor, g_AmbientColor.rgb * 0.5f);

    // Sample 2D BRDF LUT (x = Scale, y = Bias)
    float2 brdfCoord = float2(saturate(NdotV), saturate(roughness));
    float2 envBRDF = g_BRDFLutTexture.SampleLevel(g_Sampler, brdfCoord, 0).rg;
    if (dot(envBRDF, envBRDF) < 0.0001f)
    {
        envBRDF = EnvBRDFApprox(roughness, NdotV);
    }
    // Specular horizon occlusion / directional occlusion
    float specOcclusion = saturate(pow(NdotV + aoTerm, 2.0f) - 1.0f + aoTerm);
    float3 specularIBL = prefilteredColor * (F0 * envBRDF.x + envBRDF.y) * specOcclusion;

    // Diffuse uses material/screen-space AO directly. Specular already applies
    // its directional specular-occlusion term above, so do not multiply it again.
    float3 ambient = diffuseIBL * aoTerm + specularIBL;
    if (isSubsurface || isFoliage)
    {
        ambient += subsurfaceColor * g_AmbientColor.rgb * 0.25f * (1.0f - metallic) * aoTerm;
    }

    float3 finalColor = directLighting + ambient + emissiveColor;

    if (g_CascadeParams.z > 0.5f)
    {
        finalColor *= csmDebugTint;
    }

    // Direct linear HDR output when Post-Processing pipeline is enabled
    if (g_Padding.x > 0.5f)
    {
        return float4(finalColor, 1.0f);
    }

    // Reinhard Tonemapping & Gamma Correction fallback
    finalColor = finalColor / (finalColor + float3(1.0f, 1.0f, 1.0f));
    finalColor = pow(finalColor, float3(1.0f / 2.2f, 1.0f / 2.2f, 1.0f / 2.2f));

    return float4(finalColor, 1.0f);
}

// -------------------------------------------------------------------------
// Pass 4.5: Forward Emissive & Translucent Shading
// Directly evaluates HDR emissive & translucent materials into Scene Color.
// -------------------------------------------------------------------------
float4 emissivePS(GBufferVSOutput input) : SV_Target
{
    MaterialInputs mat = ComputeMaterial(input);
    return float4(mat.Emissive, 1.0f);
}

float4 translucentPS(GBufferVSOutput input) : SV_Target
{
    MaterialInputs mat = ComputeMaterial(input);
    float3 N = normalize(mat.Normal);
    float3 V = normalize(g_CameraPos.xyz - input.worldPos);
    // Two-sided glass: orient normal toward viewer for crisp interior & exterior specular
    if (dot(N, V) < 0.0f) N = -N;

    float3 L = normalize(-g_SunDirection.xyz);
    float3 H = normalize(L + V);
    float NdotV = saturate(dot(N, V));
    float NdotL = saturate(dot(N, L));
    float NdotH = saturate(dot(N, H));

    // Schlick Fresnel for dielectric automotive glass (IOR ~ 1.52 -> F0 = 0.042)
    float F0 = lerp(0.042f, 0.90f, mat.Metallic);
    float fresnel = F0 + (1.0f - F0) * pow(1.0f - NdotV, 5.0f);

    // Dual-Lobe GGX Specular: sharp clearcoat reflection + soft secondary body sheen
    float coatRough = max(0.025f, mat.Roughness * 0.30f);
    float bodyRough = max(0.08f, mat.Roughness);
    float coatSpec = DistributionGGX(N, H, coatRough) * 0.25f * NdotL;
    float bodySpec = DistributionGGX(N, H, bodyRough) * 0.08f * NdotL;
    float3 specularDirect = g_SunColor.rgb * (coatSpec + bodySpec) * (0.6f + 0.8f * fresnel);

    // Environment reflection approximation along reflected view ray R (sky + night-city horizon glow)
    float3 R = reflect(-V, N);
    float skyFactor = saturate(R.y * 0.5f + 0.5f);
    float horizonBand = exp(-abs(R.y) * 9.0f);
    float3 upperSky = lerp(max(g_AmbientColor.rgb * 1.4f, float3(0.04f, 0.06f, 0.11f)),
                           max(g_SunColor.rgb * 0.25f, float3(0.12f, 0.18f, 0.28f)), skyFactor);
    float3 cityHorizon = float3(0.18f, 0.34f, 0.42f) * horizonBand * 0.85f;
    float3 envRefl = (upperSky + cityHorizon) * (1.0f - bodyRough * 0.55f);

    // Beer-Lambert tinted glass absorption (thicker optical path at grazing angles)
    float pathThickness = 1.0f / max(NdotV, 0.22f);
    float3 absorptionTint = lerp(mat.BaseColor, mat.BaseColor * mat.BaseColor, saturate((pathThickness - 1.0f) * 0.35f));
    float3 diffuseBody = absorptionTint * (g_SunColor.rgb * (NdotL * 0.45f + 0.15f) + max(g_AmbientColor.rgb, float3(0.08f, 0.10f, 0.14f)));

    // Combine transmitted tinted glass + Fresnel dual-lobe reflection + emissive
    float3 finalColor = lerp(diffuseBody, envRefl, saturate(fresnel * 1.35f)) + specularDirect + envRefl * fresnel * 0.85f + mat.Emissive;

    // Grazing-angle opacity boost: head-on stays clear, shallow angles become mirror-reflective
    float finalAlpha = saturate(lerp(mat.Opacity, 0.92f, fresnel * 0.85f));

    if (g_Padding.x <= 0.5f)
    {
        finalColor = finalColor / (finalColor + float3(1.0f, 1.0f, 1.0f));
        finalColor = pow(finalColor, float3(1.0f / 2.2f, 1.0f / 2.2f, 1.0f / 2.2f));
    }

    return float4(finalColor, finalAlpha);
}
