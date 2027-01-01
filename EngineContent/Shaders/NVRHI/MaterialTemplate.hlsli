#ifndef MATERIAL_TEMPLATE_HLSLI
#define MATERIAL_TEMPLATE_HLSLI

// =========================================================================
// Engivix Engine - Material System Template Interface
// Provides standardized MaterialInputs structure and ComputeMaterial(PSInput)
// =========================================================================

#ifndef PSINPUT_DEFINED
#define PSINPUT_DEFINED
struct PSInput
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
#endif

// -------------------------------------------------------------------------
// Material Inputs Structure (Universal Material Attribute Interface)
// -------------------------------------------------------------------------
struct MaterialInputs
{
    float3 BaseColor;
    float  Metallic;
    float  Specular;
    float  Roughness;
    float3 Emissive;
    float3 Normal;              // Perturbed / world-space normal
    float  Opacity;
    float  AO;
    float3 SubsurfaceColor;
    float  SubsurfaceRadius;
    float  ClearCoat;
    float  ClearCoatRoughness;
    float  Refraction;
    float3 WorldPositionOffset;
    float  ShadingModel;        // 0: DefaultLit, 1: Unlit, 2: Subsurface, 3: ClearCoat, 4: TwoSidedFoliage
};

// -------------------------------------------------------------------------
// Default MaterialInputs Initializer
// -------------------------------------------------------------------------
MaterialInputs MakeDefaultMaterialInputs()
{
    MaterialInputs mat;
    mat.BaseColor           = float3(1.0f, 1.0f, 1.0f);
    mat.Metallic            = 0.0f;
    mat.Specular            = 0.5f;
    mat.Roughness           = 0.5f;
    mat.Emissive            = float3(0.0f, 0.0f, 0.0f);
    mat.Normal              = float3(0.0f, 0.0f, 1.0f);
    mat.Opacity             = 1.0f;
    mat.AO                  = 1.0f;
    mat.SubsurfaceColor     = float3(1.0f, 1.0f, 1.0f);
    mat.SubsurfaceRadius    = 0.0f;
    mat.ClearCoat           = 0.0f;
    mat.ClearCoatRoughness  = 0.04f;
    mat.Refraction          = 1.0f;
    mat.WorldPositionOffset = float3(0.0f, 0.0f, 0.0f);
    mat.ShadingModel        = 0.0f; // DefaultLit
    return mat;
}

// -------------------------------------------------------------------------
// Permanent Magenta Fallback MaterialInputs (for async compile / error state)
// -------------------------------------------------------------------------
MaterialInputs MakeMagentaFallbackMaterialInputs(PSInput input)
{
    MaterialInputs mat = MakeDefaultMaterialInputs();
    float2 cUV = floor(input.uv * 16.0f);
    float pattern = fmod(cUV.x + cUV.y, 2.0f);
    float3 magentaBright = float3(1.0f, 0.0f, 1.0f);
    float3 magentaDark   = float3(0.15f, 0.0f, 0.15f);
    mat.BaseColor = (pattern > 0.5f) ? magentaBright : magentaDark;
    mat.Metallic  = 0.0f;
    mat.Specular  = 0.5f;
    mat.Roughness = 0.5f;
    mat.Emissive  = float3(0.2f, 0.0f, 0.2f);
    mat.Normal    = normalize(input.normal);
    mat.AO        = 1.0f;
    return mat;
}

// -------------------------------------------------------------------------
// Color Space & Utility Math Functions
// -------------------------------------------------------------------------
float3 sRGBToLinear(float3 c)
{
    float3 linearLow = c / 12.92f;
    float3 linearHigh = pow(max((c + 0.055f) / 1.055f, 0.0f), 2.4f);
    float3 isHigh = step(0.04045f, c);
    return lerp(linearLow, linearHigh, isHigh);
}

float3 LinearToSrgb(float3 c)
{
    float3 srgbLow = c * 12.92f;
    float3 srgbHigh = 1.055f * pow(max(c, 0.0f), 1.0f / 2.4f) - 0.055f;
    float3 isHigh = step(0.0031308f, c);
    return lerp(srgbLow, srgbHigh, isHigh);
}

float3 BlackBody(float temp)
{
    float t = temp / 100.0f;
    float r = 0.0f, g = 0.0f, b = 0.0f;
    if (t <= 66.0f) {
        r = 255.0f;
        g = clamp(99.4708025861f * log(max(t, 1.0f)) - 161.1195681661f, 0.0f, 255.0f);
        b = (t <= 19.0f) ? 0.0f : clamp(138.5177312231f * log(max(t - 10.0f, 1.0f)) - 305.0447927307f, 0.0f, 255.0f);
    } else {
        r = clamp(329.698727446f * pow(max(t - 60.0f, 1.0f), -0.1332047592f), 0.0f, 255.0f);
        g = clamp(288.1221695283f * pow(max(t - 60.0f, 1.0f), -0.0755148492f), 0.0f, 255.0f);
        b = 255.0f;
    }
    return float3(r, g, b) / 255.0f;
}

// -------------------------------------------------------------------------
// Standard Node Library Functions (Data-Driven Nodes)
// -------------------------------------------------------------------------
inline float MapRange(float val, float inMin, float inMax, float outMin, float outMax)
{
    return lerp(outMin, outMax, saturate((val - inMin) / max(inMax - inMin, 0.00001f)));
}

inline float2 MapRange(float2 val, float2 inMin, float2 inMax, float2 outMin, float2 outMax)
{
    return lerp(outMin, outMax, saturate((val - inMin) / max(inMax - inMin, 0.00001f)));
}

inline float3 MapRange(float3 val, float3 inMin, float3 inMax, float3 outMin, float3 outMax)
{
    return lerp(outMin, outMax, saturate((val - inMin) / max(inMax - inMin, 0.00001f)));
}

inline float4 MapRange(float4 val, float4 inMin, float4 inMax, float4 outMin, float4 outMax)
{
    return lerp(outMin, outMax, saturate((val - inMin) / max(inMax - inMin, 0.00001f)));
}

inline float2 CustomRotator(float2 uv, float2 center, float angle)
{
    float2 c = uv - center;
    float a = angle * 6.2831853f;
    float sinA = sin(a);
    float cosA = cos(a);
    return float2(c.x * cosA - c.y * sinA, c.x * sinA + c.y * cosA) + center;
}

inline float3 Desaturation(float3 color, float frac)
{
    float luma = dot(color, float3(0.299f, 0.587f, 0.114f));
    return lerp(color, float3(luma, luma, luma), frac);
}

inline float Fresnel(float3 worldPos, float3 normal, float exponent, float baseReflectFraction, float3 cameraPos)
{
    float3 V = normalize(cameraPos - worldPos);
    float ndotv = saturate(dot(normalize(normal), V));
    return baseReflectFraction + (1.0f - baseReflectFraction) * pow(1.0f - ndotv, exponent);
}

inline float2 Panner(float2 coord, float2 speed, float time)
{
    return coord + speed * time;
}

inline float2 EvaluateAnimatedUV(float2 uv, float4 effectParams, float4 animParams, float4 distortionParams, float time)
{
    float2 outUV = uv;
    float spinSpeed = animParams.z;
    if (abs(spinSpeed) > 0.0001f)
    {
        outUV = CustomRotator(outUV, float2(0.5f, 0.5f), time * spinSpeed);
    }

    float swirlStrength = distortionParams.w;
    if (abs(swirlStrength) > 0.0001f)
    {
        float2 centered = outUV - float2(0.5f, 0.5f);
        float dist = length(centered);
        float swirlFactor = saturate(1.0f - dist * 1.4142135f);
        float angle = swirlStrength * swirlFactor * swirlFactor;
        float s = sin(angle);
        float c = cos(angle);
        outUV = float2(centered.x * c - centered.y * s, centered.x * s + centered.y * c) + float2(0.5f, 0.5f);
    }

    float distStrength = distortionParams.x;
    if (abs(distStrength) > 0.0001f)
    {
        float distSpeed = max(distortionParams.y, 0.1f);
        float distScale = max(distortionParams.z, 0.5f);
        float t = time * distSpeed;
        float2 warp;
        warp.x = sin(outUV.y * distScale + t) * cos(outUV.x * distScale * 0.75f - t * 0.65f);
        warp.y = cos(outUV.x * distScale - t * 0.9f) * sin(outUV.y * distScale * 0.85f + t * 0.55f);
        outUV += warp * distStrength;
    }

    float waveStrength = animParams.y;
    if (abs(waveStrength) > 0.0001f)
    {
        float2 d = outUV - float2(0.5f, 0.5f);
        float dist = length(d);
        float ripple = sin(dist * 18.0f - time * max(animParams.x, 1.5f)) * 0.025f * waveStrength;
        outUV += (dist > 0.0001f ? (d / dist) : float2(0.0f, 0.0f)) * ripple;
    }
    outUV += effectParams.xy * time;
    return outUV;
}

// -------------------------------------------------------------------------
// ComputeMaterial
// Evaluates all PBR surface inputs from textures, parameters, and vertex data.
// -------------------------------------------------------------------------
#ifndef CUSTOM_MATERIAL_COMPUTE
MaterialInputs ComputeMaterial(PSInput input)
{
    MaterialInputs mat = MakeDefaultMaterialInputs();

    float4 baseColor = g_BaseColor;
    float metallic = g_Metallic;
    float specular = g_Specular;
    float roughness = g_Roughness;
    float3 emissive = g_EmissionColor;
    float useAlbedoMap = g_UseAlbedoMap;
    float useNormalMap = g_UseNormalMap;
    float useRoughnessMap = g_UseRoughnessMap;
    float useMetallicMap = g_UseMetallicMap;
    float useEmissionMap = g_UseEmissionMap;
    float shadingModel = g_ShadingModel;
    float4 subColor = g_SubsurfaceColor;
    float4 effectParams = g_EffectParams;
    float4 animParams = g_AnimationParams;
    float4 distortionParams = g_DistortionParams;
    float4 hitFlashParams = g_HitFlashParams;
    float4 alphaParams = g_AlphaParams;
    uint albedoTexID = 0;
    uint normalTexID = 1;
    uint roughnessTexID = 0;
    uint metallicTexID = 0;
    uint emissionTexID = 3;

    if (g_UseGPUInstancing != 0)
    {
        GPUMaterialData gpuMat = g_MaterialBuffer[input.materialID];
        baseColor = gpuMat.BaseColor;
        metallic = gpuMat.Metallic;
        specular = gpuMat.Specular;
        roughness = gpuMat.Roughness;
        emissive = gpuMat.EmissionColor;
        useAlbedoMap = gpuMat.UseAlbedoMap;
        useNormalMap = gpuMat.UseNormalMap;
        useRoughnessMap = gpuMat.UseRoughnessMap;
        useMetallicMap = gpuMat.UseMetallicMap;
        useEmissionMap = gpuMat.UseEmissionMap;
        shadingModel = gpuMat.ShadingModel;
        subColor = gpuMat.SubsurfaceColor;
        effectParams = gpuMat.EffectParams;
        animParams = gpuMat.AnimationParams;
        distortionParams = gpuMat.DistortionParams;
        hitFlashParams = gpuMat.HitFlashParams;
        alphaParams = gpuMat.AlphaParams;
        albedoTexID = gpuMat.AlbedoTexID;
        normalTexID = gpuMat.NormalTexID;
        roughnessTexID = gpuMat.RoughnessTexID;
        metallicTexID = gpuMat.MetallicTexID;
        emissionTexID = gpuMat.EmissionTexID;
    }

#ifdef ENGIVIX_BINDLESS_GBUFFER
    #define ENG_SAMPLE_MAT_TEX(texObj, texId, uv) g_BindlessTextures[NonUniformResourceIndex(texId)].Sample(g_Sampler, uv)
#else
    #define ENG_SAMPLE_MAT_TEX(texObj, texId, uv) texObj.Sample(g_Sampler, uv)
#endif

    float2 baseUV = input.uv;
    if (alphaParams.w > 0.001f)
    {
        float3 absN = abs(normalize(input.normal));
        if (absN.y >= absN.x && absN.y >= absN.z)
            baseUV = input.worldPos.xz * alphaParams.w;
        else if (absN.x >= absN.z)
            baseUV = input.worldPos.zy * alphaParams.w;
        else
            baseUV = input.worldPos.xy * alphaParams.w;
    }
    float2 sampleUV = EvaluateAnimatedUV(baseUV, effectParams, animParams, distortionParams, g_Time);

    // 1. Normal Mapping & TBN Perturbation
    float3 N = normalize(input.normal);
    if (useNormalMap > 0.5f)
    {
        float3 rawNormal = ENG_SAMPLE_MAT_TEX(g_NormalTexture, normalTexID, sampleUV).xyz;
        float2 nXY = rawNormal.xy * 2.0f - 1.0f;
        // Support both 3-channel RGB normal maps and 2-channel BC5_UNORM (R, G, 0) normal maps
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
    mat.Normal = N;

    // 2. Base Color & Opacity
    if (useAlbedoMap > 0.5f)
    {
        baseColor *= ENG_SAMPLE_MAT_TEX(g_AlbedoTexture, albedoTexID, sampleUV);
    }
    mat.BaseColor = baseColor.rgb;
    mat.Opacity   = saturate(baseColor.a * animParams.w);
    if (alphaParams.x > 0.5f)
    {
        clip(mat.Opacity - alphaParams.y);
    }

    // 3. Metallic
    if (useMetallicMap > 0.5f)
    {
        metallic = ENG_SAMPLE_MAT_TEX(g_MetallicTexture, metallicTexID, sampleUV).r;
    }
    mat.Metallic = saturate(metallic);

    // 4. Specular
    mat.Specular = saturate(specular);

    // 5. Roughness
    if (useRoughnessMap > 0.5f)
    {
        roughness = ENG_SAMPLE_MAT_TEX(g_RoughnessTexture, roughnessTexID, sampleUV).r;
    }
    mat.Roughness = clamp(roughness, 0.04f, 1.0f);

    // 6. Emissive + Animated Pulse / Energy Wave / Fresnel Edge Glow
    if (useEmissionMap > 0.5f)
    {
        emissive *= ENG_SAMPLE_MAT_TEX(g_EmissionTexture, emissionTexID, sampleUV).rgb;
    }
#undef ENG_SAMPLE_MAT_TEX
    float pulseSpeed = animParams.x;
    if (abs(pulseSpeed) > 0.0001f)
    {
        float pulse = 0.78f + 0.22f * sin(g_Time * pulseSpeed);
        emissive *= pulse;
    }
    float waveStrength = animParams.y;
    if (abs(waveStrength) > 0.0001f)
    {
        float radialDist = length(input.uv - float2(0.5f, 0.5f));
        float wave = 0.5f + 0.5f * sin(radialDist * 22.0f - g_Time * max(pulseSpeed, 2.5f));
        float ringGlow = pow(wave, 2.5f) * waveStrength;
        emissive *= (1.0f + ringGlow * 0.85f);
        mat.Opacity = saturate(mat.Opacity + ringGlow * 0.22f);
    }
    float fresnelIntensity = effectParams.w;
    if (abs(fresnelIntensity) > 0.0001f)
    {
        float fresnelPow = max(effectParams.z, 0.5f);
        float fresnel = Fresnel(input.worldPos, N, fresnelPow, 0.02f, g_CameraPos.xyz);
        float3 rimColor = (dot(emissive, emissive) > 0.0001f) ? emissive : mat.BaseColor;
        emissive += rimColor * (fresnel * fresnelIntensity);
        mat.Opacity = saturate(mat.Opacity + fresnel * fresnelIntensity * 0.30f);
    }

    float flashAmount = max(hitFlashParams.w, 0.0f);
    if (flashAmount > 0.0001f)
    {
        float flashBlend = saturate(flashAmount);
        float flashFresnel = Fresnel(input.worldPos, N, 2.0f, 0.25f, g_CameraPos.xyz);
        float3 flashColor = max(hitFlashParams.rgb, float3(0.0f, 0.0f, 0.0f));
        mat.BaseColor = lerp(mat.BaseColor, saturate(flashColor), flashBlend * 0.85f);
        emissive += flashColor * flashAmount * (1.0f + 0.65f * flashFresnel);
        mat.Opacity = saturate(mat.Opacity + flashBlend * 0.25f);
    }
    mat.Emissive = emissive;

    // 7. Ambient Occlusion
    mat.AO = 1.0f;

    // 8. Subsurface Scattering
    mat.SubsurfaceColor  = subColor.rgb;
    mat.SubsurfaceRadius = clamp(subColor.a * 0.1f, 0.0f, 1.0f);

    // 9. Clear Coat
    mat.ClearCoat          = (shadingModel == 3.0f) ? 1.0f : 0.0f;
    mat.ClearCoatRoughness = 0.04f;

    // 10. Refraction & Shading Model
    mat.Refraction   = 1.0f;
    mat.ShadingModel = shadingModel;

    return mat;
}
#else
MaterialInputs ComputeMaterial(PSInput input);
#endif // CUSTOM_MATERIAL_COMPUTE

#endif // MATERIAL_TEMPLATE_HLSLI
