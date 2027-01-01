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
    float2 g_Padding; // x: RawHDR, y: ShadowUseStructuredBuffer
    row_major float4x4 g_CascadeLightSpaceMatrices[4];
    float4 g_CascadeSplits;      // x: c0, y: c1, z: c2, w: c3
    float4 g_CascadeParams;      // x: CascadeCount (4), y: BlendRange, z: DebugCascades (0/1), w: 1.0 / Resolution
    row_major float4x4 g_SpotLightSpaceMatrices[4];
    float4 g_RayTracingParams;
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
    float g_ShadingModel;
    float4 g_SubsurfaceColor;
    float4 g_SubsurfaceParams;
    float4 g_EffectParams;    // x: UVScrollU, y: UVScrollV, z: FresnelPower, w: FresnelIntensity
    float4 g_AnimationParams; // x: PulseSpeed, y: WaveStrength, z: RadialSpinSpeed, w: Opacity
    float4 g_DistortionParams;// x: DistortionStrength, y: DistortionSpeed, z: DistortionScale, w: SwirlStrength
    float4 g_HitFlashParams;  // rgb: HitFlashColor, w: HitFlashAmount
    float4 g_AlphaParams;     // x: MaskedEnabled, y: AlphaCutoff, z: TwoSided, w: Reserved
};

Texture2D g_AlbedoTexture              : register(t0);
Texture2D g_NormalTexture              : register(t1);
Texture2D g_RoughnessTexture           : register(t2);
Texture2D g_MetallicTexture            : register(t3);
Texture2D g_EmissionTexture            : register(t4);
Texture2DArray g_ShadowMapTexture      : register(t5);
Texture2D g_PointShadowAtlas           : register(t7);
StructuredBuffer<float4> g_PointShadowAtlasRects : register(t8);

SamplerState g_Sampler                 : register(s0);
SamplerComparisonState g_ShadowSampler : register(s1);

struct BoneMatrixEntry
{
    row_major float4x4 Matrix;
};
StructuredBuffer<BoneMatrixEntry> g_BoneMatrices : register(t9);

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

struct PSInput
{
    float4 position  : SV_Position;
    float3 worldPos  : POSITION0;
    float3 normal    : NORMAL0;
    float2 uv        : TEXCOORD0;
    float3 tangent   : TANGENT0;
    float3 bitangent : BINORMAL0;
};

// ----------------------------------------------------
// Shadow Depth Pass Shaders (Structured Buffer & Instancing)
// ----------------------------------------------------
StructuredBuffer<float4x4> g_ShadowTransforms : register(t10);

float3 SkinLocalPosition(VSInput input)
{
    float3 localPos = input.position;
    if (g_ObjPad.y > 0)
    {
        float4 skPos = float4(0.0f, 0.0f, 0.0f, 0.0f);
        float totalW = 0.0f;
        [unroll]
        for (int k = 0; k < 4; ++k)
        {
            int bId = input.boneIDs[k];
            float w = input.boneWeights[k];
            if (bId >= 0 && (uint)bId < g_ObjPad.y && w > 1e-5f)
            {
                row_major float4x4 bm = g_BoneMatrices[g_ObjPad.x + (uint)bId].Matrix;
                skPos += mul(float4(localPos, 1.0f), bm) * w;
                totalW += w;
            }
        }
        if (totalW > 1e-4f)
        {
            localPos = skPos.xyz / totalW;
        }
    }
    return localPos;
}

float4 shadowVS(VSInput input, uint instanceID : SV_InstanceID) : SV_Position
{
    float3 localPos = SkinLocalPosition(input);

    float4 worldPos;
    if (g_Padding.y > 0.5f)
    {
        // g_ShadowTransforms from StructuredBuffer is always column-major in DXC/FXC.
        // Index with g_BatchStartOffset so multiple batches/cascades never overwrite slot 0.
        worldPos = mul(g_ShadowTransforms[g_BatchStartOffset + instanceID], float4(localPos, 1.0f));
    }
    else
    {
        // g_Model in cbuffer is row_major, so mul(Vector, Matrix) is used:
        worldPos = mul(float4(localPos, 1.0f), g_Model);
    }
    return mul(worldPos, g_LightSpaceMatrix);
}

void shadowPS()
{
}

struct ShadowMaskedVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

ShadowMaskedVSOutput shadowMaskedVS(VSInput input, uint instanceID : SV_InstanceID)
{
    ShadowMaskedVSOutput output;
    float3 localPos = SkinLocalPosition(input);
    float4 worldPos;
    if (g_Padding.y > 0.5f)
    {
        worldPos = mul(g_ShadowTransforms[g_BatchStartOffset + instanceID], float4(localPos, 1.0f));
    }
    else
    {
        worldPos = mul(float4(localPos, 1.0f), g_Model);
    }
    output.position = mul(worldPos, g_LightSpaceMatrix);
    output.uv = input.uv;
    return output;
}

void shadowMaskedPS(ShadowMaskedVSOutput input)
{
    float4 baseColor = g_BaseColor;
    if (g_UseAlbedoMap > 0.5f)
    {
        baseColor *= g_AlbedoTexture.Sample(g_Sampler, input.uv);
    }
    if (g_AlphaParams.x > 0.5f)
    {
        clip(saturate(baseColor.a * g_AnimationParams.w) - g_AlphaParams.y);
    }
}

// ----------------------------------------------------
// Main Forward PBR Shaders
// ----------------------------------------------------
PSInput mainVS(VSInput input)
{
    PSInput output;
    float4 worldPos = mul(float4(input.position, 1.0f), g_Model);
    output.worldPos = worldPos.xyz;
    output.position = mul(worldPos, g_ViewProj);
    output.normal = normalize(mul(g_InvModel, float4(input.normal, 0.0f)).xyz);
    output.tangent = normalize(mul(float4(input.tangent, 0.0f), g_Model).xyz);
    output.bitangent = normalize(mul(float4(input.bitangent, 0.0f), g_Model).xyz);
    output.uv = input.uv;
    return output;
}

// ----------------------------------------------------
// Directional Light Cascaded Shadow Maps (CSM - 4 Cascades)
// ----------------------------------------------------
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

// ----------------------------------------------------
// Spot Light Soft PCF Shadow
// ----------------------------------------------------
float CalculateSpotShadow(float3 worldPos, float3 N)
{
    float3 biasedPos = worldPos + N * g_SpotLightParams.w;
    float4 lightSpacePos = mul(float4(biasedPos, 1.0f), g_SpotLightSpaceMatrix);
    float3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

    float2 shadowUV;
    shadowUV.x = projCoords.x * 0.5f + 0.5f;
    shadowUV.y = -projCoords.y * 0.5f + 0.5f;
    float currentDepth = projCoords.z - 0.0015f;

    if (shadowUV.x < 0.001f || shadowUV.x > 0.999f ||
        shadowUV.y < 0.001f || shadowUV.y > 0.999f ||
        projCoords.z > 1.0f || projCoords.z < 0.0f)
    {
        return 1.0f;
    }

    float4 rect = g_PointShadowAtlasRects[768]; // Slot 0 = closest shadow-casting spot light in shared atlas
    if (rect.z <= 0.0f || rect.w <= 0.0f)
    {
        return 1.0f;
    }

    float2 atlasMin = rect.xy;
    float2 atlasMax = rect.xy + rect.zw;
    float2 baseUV = atlasMin + saturate(shadowUV) * rect.zw;
    const float atlasTexel = 1.0f / 4096.0f;

    float shadow = 0.0f;
    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            float2 sampleUV = clamp(baseUV + float2(x, y) * atlasTexel, atlasMin, atlasMax);
            shadow += g_PointShadowAtlas.SampleCmpLevelZero(g_ShadowSampler, sampleUV, currentDepth);
        }
    }
    return shadow * (1.0f / 9.0f);
}

// ----------------------------------------------------
// Point Light Dynamic 2D Shadow Atlas PCF (Frostbite / HDRP standard)
// ----------------------------------------------------
float CalculatePointShadow(float3 worldPos, float3 N)
{
    float3 biasedPos = worldPos + N * g_PointLightParams.w;
    float3 d = biasedPos - g_PointLightPos.xyz;
    float3 ad = abs(d);

    int face = 0;
    float major = 1.0f;
    float2 uv = float2(0.5f, 0.5f);

    if (ad.x >= ad.y && ad.x >= ad.z)
    {
        if (d.x > 0.0f) { face = 0; major = d.x;  uv = float2(-d.z, -d.y) / major * 0.5f + 0.5f; }
        else            { face = 1; major = -d.x; uv = float2( d.z, -d.y) / major * 0.5f + 0.5f; }
    }
    else if (ad.y >= ad.x && ad.y >= ad.z)
    {
        if (d.y > 0.0f) { face = 2; major = d.y;  uv = float2( d.x,  d.z) / major * 0.5f + 0.5f; }
        else            { face = 3; major = -d.y; uv = float2( d.x, -d.z) / major * 0.5f + 0.5f; }
    }
    else
    {
        if (d.z > 0.0f) { face = 4; major = d.z;  uv = float2( d.x, -d.y) / major * 0.5f + 0.5f; }
        else            { face = 5; major = -d.z; uv = float2(-d.x, -d.y) / major * 0.5f + 0.5f; }
    }

    float f = g_PointLightPos.w; // Radius
    float n = 0.1f;
    if (major >= f || major <= n)
    {
        return 1.0f;
    }

    float4 rect = g_PointShadowAtlasRects[face]; // Slot 0 = closest shadow-casting point light
    if (rect.z <= 0.0f || rect.w <= 0.0f)
    {
        return 1.0f;
    }

    float normZ = (f / (f - n)) * (1.0f - n / major);
    float compareDepth = normZ - g_PointLightParams.z;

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

float4 mainPS(PSInput input) : SV_Target
{
    float2 uv = input.uv;
    if (abs(g_AnimationParams.z) > 0.0001f)
    {
        float2 c = uv - float2(0.5f, 0.5f);
        float a = g_Time * g_AnimationParams.z * 6.2831853f;
        float sinA = sin(a);
        float cosA = cos(a);
        uv = float2(c.x * cosA - c.y * sinA, c.x * sinA + c.y * cosA) + float2(0.5f, 0.5f);
    }
    if (abs(g_DistortionParams.w) > 0.0001f)
    {
        float2 centered = uv - float2(0.5f, 0.5f);
        float dist = length(centered);
        float swirlFactor = saturate(1.0f - dist * 1.4142135f);
        float angle = g_DistortionParams.w * swirlFactor * swirlFactor;
        float s = sin(angle);
        float c = cos(angle);
        uv = float2(centered.x * c - centered.y * s, centered.x * s + centered.y * c) + float2(0.5f, 0.5f);
    }
    if (abs(g_DistortionParams.x) > 0.0001f)
    {
        float distSpeed = max(g_DistortionParams.y, 0.1f);
        float distScale = max(g_DistortionParams.z, 0.5f);
        float t = g_Time * distSpeed;
        float2 warp;
        warp.x = sin(uv.y * distScale + t) * cos(uv.x * distScale * 0.75f - t * 0.65f);
        warp.y = cos(uv.x * distScale - t * 0.9f) * sin(uv.y * distScale * 0.85f + t * 0.55f);
        uv += warp * g_DistortionParams.x;
    }
    if (abs(g_AnimationParams.y) > 0.0001f)
    {
        float2 d = uv - float2(0.5f, 0.5f);
        float dist = length(d);
        float ripple = sin(dist * 18.0f - g_Time * max(g_AnimationParams.x, 1.5f)) * 0.025f * g_AnimationParams.y;
        uv += (dist > 0.0001f ? (d / dist) : float2(0.0f, 0.0f)) * ripple;
    }
    uv += g_EffectParams.xy * g_Time;

    float3 N = normalize(input.normal);
    if (g_UseNormalMap > 0.5f)
    {
        float3 rawNormal = g_NormalTexture.Sample(g_Sampler, uv).xyz;
        float2 nXY = rawNormal.xy * 2.0f - 1.0f;
        float nZ = (rawNormal.z < 0.05f) ? sqrt(saturate(1.0f - dot(nXY, nXY))) : (rawNormal.z * 2.0f - 1.0f);
        float3 mapNormal = normalize(float3(nXY, nZ));
        float3 T = normalize(input.tangent);
        float3 B = normalize(input.bitangent);
        T = normalize(T - dot(T, N) * N);
        if (length(B) < 0.001f)
        {
            B = cross(N, T);
        }
        else
        {
            B = normalize(B - dot(B, N) * N - dot(B, T) * T);
        }
        float3x3 TBN = float3x3(T, B, N);
        N = normalize(mul(mapNormal, TBN));
    }

    float4 baseColor = g_BaseColor;
    if (g_UseAlbedoMap > 0.5f)
    {
        baseColor *= g_AlbedoTexture.Sample(g_Sampler, uv);
    }
    float3 albedo = baseColor.rgb;
    float alpha = saturate(baseColor.a * g_AnimationParams.w);
    if (g_AlphaParams.x > 0.5f)
    {
        clip(alpha - g_AlphaParams.y);
    }

    float roughness = g_Roughness;
    if (g_UseRoughnessMap > 0.5f)
    {
        roughness *= g_RoughnessTexture.Sample(g_Sampler, uv).r;
    }
    roughness = clamp(roughness, 0.04f, 1.0f);

    float metallic = g_Metallic;
    if (g_UseMetallicMap > 0.5f)
    {
        metallic *= g_MetallicTexture.Sample(g_Sampler, uv).r;
    }
    metallic = clamp(metallic, 0.0f, 1.0f);

    float3 emission = g_EmissionColor;
    if (g_UseEmissionMap > 0.5f)
    {
        emission *= g_EmissionTexture.Sample(g_Sampler, uv).rgb;
    }
    if (abs(g_AnimationParams.x) > 0.0001f)
    {
        emission *= (0.78f + 0.22f * sin(g_Time * g_AnimationParams.x));
    }
    if (abs(g_AnimationParams.y) > 0.0001f)
    {
        float radialDist = length(input.uv - float2(0.5f, 0.5f));
        float wave = 0.5f + 0.5f * sin(radialDist * 22.0f - g_Time * max(g_AnimationParams.x, 2.5f));
        float ringGlow = pow(wave, 2.5f) * g_AnimationParams.y;
        emission *= (1.0f + ringGlow * 0.85f);
        alpha = saturate(alpha + ringGlow * 0.22f);
    }

    float3 V = normalize(g_CameraPos.xyz - input.worldPos);
    if (abs(g_EffectParams.w) > 0.0001f)
    {
        float fresnelPow = max(g_EffectParams.z, 0.5f);
        float ndotv = saturate(dot(N, V));
        float fresnel = 0.02f + 0.98f * pow(1.0f - ndotv, fresnelPow);
        float3 rimColor = (dot(emission, emission) > 0.0001f) ? emission : albedo;
        emission += rimColor * (fresnel * g_EffectParams.w);
        alpha = saturate(alpha + fresnel * g_EffectParams.w * 0.30f);
    }
    float flashAmount = max(g_HitFlashParams.w, 0.0f);
    if (flashAmount > 0.0001f)
    {
        float flashBlend = saturate(flashAmount);
        float ndotvFlash = saturate(dot(N, V));
        float flashFresnel = 0.25f + 0.75f * pow(1.0f - ndotvFlash, 2.0f);
        float3 flashColor = max(g_HitFlashParams.rgb, float3(0.0f, 0.0f, 0.0f));
        albedo = lerp(albedo, saturate(flashColor), flashBlend * 0.85f);
        emission += flashColor * flashAmount * (1.0f + 0.65f * flashFresnel);
        alpha = saturate(alpha + flashBlend * 0.25f);
    }
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), albedo, metallic);
    float specPower = clamp((2.0f / (roughness * roughness)) - 2.0f, 1.0f, 256.0f);

    // 1. Directional Light
    float3 L = normalize(-g_SunDirection.xyz);
    float3 H = normalize(L + V);
    float NdotL = max(dot(N, L), 0.0f);
    float NdotH = max(dot(N, H), 0.0f);
    float4 viewPos = mul(float4(input.worldPos, 1.0f), g_View);
    float viewDepth = abs(viewPos.z);
    float3 csmDebugTint = float3(1.0f, 1.0f, 1.0f);
    float dirShadowFactor = CalculateDirectionalShadow(input.worldPos, N, viewDepth, csmDebugTint);
    float3 dirDiffuse = albedo * (1.0f - metallic) * g_SunColor.rgb * NdotL * dirShadowFactor * csmDebugTint;
    float3 dirSpecular = F0 * pow(NdotH, specPower) * (NdotL > 0.0f ? 1.0f : 0.0f) * g_Specular * dirShadowFactor * csmDebugTint;

    // 2. Spot Light
    float3 spotDiffuse = float3(0.0f, 0.0f, 0.0f);
    float3 spotSpecular = float3(0.0f, 0.0f, 0.0f);
    float3 toSpot = g_SpotLightPos.xyz - input.worldPos;
    float spotDist = length(toSpot);
    if (spotDist < g_SpotLightPos.w && g_SpotLightDir.w > 0.0f)
    {
        float3 spotL = normalize(toSpot);
        float spotCos = dot(-spotL, normalize(g_SpotLightDir.xyz));
        float spotCone = clamp((spotCos - g_SpotLightParams.y) / max(g_SpotLightParams.x - g_SpotLightParams.y, 0.0001f), 0.0f, 1.0f);
        float spotDistFactor = clamp(1.0f - (spotDist / g_SpotLightPos.w), 0.0f, 1.0f);
        float spotAtten = spotCone * pow(spotDistFactor, g_SpotLightColor.w);

        if (spotAtten > 0.0f)
        {
            float spotShadow = 1.0f;
            if (g_SpotLightParams.z > 0.5f)
            {
                spotShadow = CalculateSpotShadow(input.worldPos, N);
            }
            float spotNdotL = max(dot(N, spotL), 0.0f);
            float3 spotH = normalize(spotL + V);
            float spotNdotH = max(dot(N, spotH), 0.0f);

            spotDiffuse = albedo * (1.0f - metallic) * g_SpotLightColor.rgb * g_SpotLightDir.w * spotNdotL * spotAtten * spotShadow;
            spotSpecular = F0 * pow(spotNdotH, specPower) * (spotNdotL > 0.0f ? 1.0f : 0.0f) * g_Specular * g_SpotLightDir.w * spotAtten * spotShadow;
        }
    }

    // 3. Point Light
    float3 ptDiffuse = float3(0.0f, 0.0f, 0.0f);
    float3 ptSpecular = float3(0.0f, 0.0f, 0.0f);
    float3 toPt = g_PointLightPos.xyz - input.worldPos;
    float ptDist = length(toPt);
    if (ptDist < g_PointLightPos.w && g_PointLightColor.w > 0.0f)
    {
        float3 ptL = normalize(toPt);
        float ptDistFactor = clamp(1.0f - (ptDist / g_PointLightPos.w), 0.0f, 1.0f);
        float ptAtten = pow(ptDistFactor, g_PointLightParams.x) / max(ptDist * ptDist, 0.01f);
        ptAtten = clamp(ptAtten, 0.0f, 50.0f);

        float ptShadow = 1.0f;
        if (g_PointLightParams.y > 0.5f)
        {
            ptShadow = CalculatePointShadow(input.worldPos, N);
        }
        float ptNdotL = max(dot(N, ptL), 0.0f);
        float3 ptH = normalize(ptL + V);
        float ptNdotH = max(dot(N, ptH), 0.0f);

        ptDiffuse = albedo * (1.0f - metallic) * g_PointLightColor.rgb * g_PointLightColor.w * ptNdotL * ptAtten * ptShadow;
        ptSpecular = F0 * pow(ptNdotH, specPower) * (ptNdotL > 0.0f ? 1.0f : 0.0f) * g_Specular * g_PointLightColor.w * ptAtten * ptShadow;
    }

    float3 ambient = albedo * g_AmbientColor.rgb;
    float3 finalColor = dirDiffuse + dirSpecular + spotDiffuse + spotSpecular + ptDiffuse + ptSpecular + ambient + emission;

    if (g_CascadeParams.z > 0.5f)
    {
        finalColor *= csmDebugTint;
    }

    // Direct linear HDR output when Post-Processing pipeline is enabled
    if (g_Padding.x > 0.5f)
    {
        return float4(finalColor, alpha);
    }

    // Reinhard Tone Mapping & Gamma Correction
    finalColor = finalColor / (finalColor + float3(1.0f, 1.0f, 1.0f));
    finalColor = pow(finalColor, float3(1.0f / 2.2f, 1.0f / 2.2f, 1.0f / 2.2f));

    return float4(finalColor, alpha);
}
