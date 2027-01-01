// PlanarReflection.hlsl — Physically-based Planar Mirror & Animated Water Surface
// Engivix Engine (UE5 / Unity HDRP standard)
// Single volatile CB (b0) for Pass B so it works identically in Forward & Deferred,
// PointClampSampler (s1) for D32 SceneDepth, plus real offscreen mirrored scene capture.

cbuffer PlanarReflectionCB : register(b0)
{
    row_major float4x4 g_ViewProj;
    row_major float4x4 g_InvViewProj;
    row_major float4x4 g_Model;
    row_major float4x4 g_ReflectionViewProj;
    float4 g_CameraPosAndTime;      // xyz: camPos, w: time
    float4 g_SunDirAndIntensity;    // xyz: sunDir, w: sunIntensity
    float4 g_SunColorAndRoughness;  // rgb: sunColor, w: roughness
    float4 g_WaterTintAndOpacity;   // rgb: waterTint, w: opacity
    float4 g_Params0;               // x: reflectivity, y: isWater, z: waveStrength, w: waveSpeed
    float4 g_Params1;               // x: waveScale, y: normalDistortion, z: fresnelPower, w: hasCaptureTex
    float4 g_PlaneSizeAndScreen;    // xy: planeSize (X,Z), zw: invScreenSize (1/w, 1/h)
    float4 g_ClipPlane;             // xyz: normal, w: -dot(normal, planePos)
    float4 g_DepthParams;           // x: hasDepth (0/1), y: unused, z: depthFadeDist, w: localPointLightCount
    float4 g_LocalLightPos[4];      // xyz: pos, w: radius
    float4 g_LocalLightColor[4];    // rgb: color, w: intensity
    float4 g_FoamColorAndWidth;     // rgb: foamColor, w: foamWidth
    float4 g_UnderwaterColorAndDensity; // rgb: underwaterColor, w: fogDensity
    float4 g_FoamAndUnderwaterFlags;    // x: foamIntensity, y: isSubmerged (0/1), z: planeHeightY, w: unused
};

cbuffer PlanarObjectCB : register(b1)
{
    row_major float4x4 g_ObjModel;
    float4 g_ObjBaseColor;      // rgb: albedo tint, a: emissive intensity
    float4 g_ObjEmissiveColor;  // rgb: emissive color, w: useAlbedoTex (0/1)
};

Texture2D   g_ReflectionTex : register(t0);
TextureCube g_PrefilterMap  : register(t1);
Texture2D   g_SceneDepthTex : register(t2);
Texture2D   g_ObjAlbedoTex  : register(t3);
SamplerState g_LinearSampler : register(s0);
SamplerState g_PointSampler  : register(s1);

static const float PI = 3.14159265359f;

// -------------------------------------------------------------------------
// Pass A: Offscreen Mirrored Scene Capture (planarCaptureVS / PS)
// -------------------------------------------------------------------------
struct CaptureVSInput
{
    float3 position  : POSITION;
    float3 normal    : NORMAL;
    float2 uv        : TEXCOORD0;
    float3 tangent   : TANGENT;
    float3 bitangent : BINORMAL;
};

struct CaptureVSOutput
{
    float4 position  : SV_Position;
    float3 worldPos  : TEXCOORD0;
    float3 worldN    : TEXCOORD1;
    float2 uv        : TEXCOORD2;
    float  clipDist  : SV_ClipDistance0;
};

CaptureVSOutput planarCaptureVS(CaptureVSInput input)
{
    float4 worldPos = mul(float4(input.position, 1.0f), g_ObjModel);
    float3 worldN = normalize(mul(input.normal, (float3x3)g_ObjModel));

    CaptureVSOutput o;
    o.worldPos = worldPos.xyz;
    o.worldN = worldN;
    o.uv = input.uv;
    o.position = mul(worldPos, g_ReflectionViewProj);
    o.clipDist = dot(worldPos.xyz, g_ClipPlane.xyz) + g_ClipPlane.w + 0.05f;
    return o;
}

float4 planarCapturePS(CaptureVSOutput input) : SV_Target
{
    float3 N = normalize(input.worldN);
    float3 baseColor = g_ObjBaseColor.rgb;
    if (g_ObjEmissiveColor.w > 0.5f)
    {
        baseColor *= g_ObjAlbedoTex.Sample(g_LinearSampler, input.uv).rgb;
    }

    float3 Lsun = normalize(-g_SunDirAndIntensity.xyz + float3(0.0f, 1e-4f, 0.0f));
    float NdotL = saturate(dot(N, Lsun));
    float3 lighting = g_SunColorAndRoughness.rgb * g_SunDirAndIntensity.w * NdotL * baseColor;
    lighting += baseColor * float3(0.18f, 0.20f, 0.24f);

    uint pCount = min((uint)g_DepthParams.w, 4u);
    [unroll]
    for (uint i = 0; i < 4u; ++i)
    {
        if (i >= pCount) break;
        float3 toL = g_LocalLightPos[i].xyz - input.worldPos;
        float dist = length(toL);
        float rad = max(g_LocalLightPos[i].w, 0.001f);
        if (dist < rad && dist > 0.001f)
        {
            float3 L = toL / dist;
            float ratio = saturate(dist / rad);
            float win = (1.0f - ratio * ratio);
            win = win * win;
            float atten = win / max(dist * dist + 1.0f, 1.0f);
            lighting += baseColor * g_LocalLightColor[i].rgb * g_LocalLightColor[i].w * saturate(dot(N, L)) * atten;
        }
    }

    lighting += g_ObjEmissiveColor.rgb * g_ObjBaseColor.a;
    return float4(max(lighting, float3(0.0f, 0.0f, 0.0f)), 1.0f);
}

// -------------------------------------------------------------------------
// Pass B: Water / Mirror Surface Composite (planarVS / planarPS)
// -------------------------------------------------------------------------
struct VSOutput
{
    float4 position : SV_Position;
    float3 worldPos : TEXCOORD0;
    float3 worldN   : TEXCOORD1;
    float2 localUV  : TEXCOORD2;
};

VSOutput planarVS(uint vid : SV_VertexID)
{
    static const float2 kCorners[6] = {
        float2(-0.5f, -0.5f), float2( 0.5f, -0.5f), float2( 0.5f,  0.5f),
        float2(-0.5f, -0.5f), float2( 0.5f,  0.5f), float2(-0.5f,  0.5f)
    };
    float2 c = kCorners[vid];
    float3 localPos = float3(c.x * g_PlaneSizeAndScreen.x, 0.0f, c.y * g_PlaneSizeAndScreen.y);

    float4 worldPos = mul(float4(localPos, 1.0f), g_Model);
    float3 worldN = normalize(mul(float3(0.0f, 1.0f, 0.0f), (float3x3)g_Model));

    VSOutput o;
    o.worldPos = worldPos.xyz;
    o.worldN = worldN;
    o.localUV = c + 0.5f;
    o.position = mul(worldPos, g_ViewProj);
    return o;
}

float WaveOctaveAA(float freq, float pixelFootprint)
{
    // Nyquist-style screen-space footprint fade (pixelFootprint in world meters per pixel).
    // Fades out each wave octave before its wavelength drops below ~2-4 pixels to prevent moire.
    float cyclesPerPixel = pixelFootprint * freq * (1.0f / (2.0f * PI));
    float fade = 1.0f - smoothstep(0.12f, 0.38f, cyclesPerPixel);
    return fade * fade;
}

float2 ComputeWaveGradient(float2 wp, float time, float scale, float speed, float pixelFootprint, out float outFilteredEnergy)
{
    float2 grad = float2(0.0f, 0.0f);
    const float t = time * speed;

    const float f0 = 0.65f * scale;
    const float a0 = WaveOctaveAA(f0, pixelFootprint);
    const float2 d0 = float2(0.86f, 0.51f);
    grad += d0 * cos(dot(wp, d0) * f0 + t * 1.15f) * (0.45f * a0);

    const float f1 = 1.28f * scale;
    const float a1 = WaveOctaveAA(f1, pixelFootprint);
    const float2 d1 = float2(-0.62f, 0.78f);
    grad += d1 * cos(dot(wp, d1) * f1 - t * 1.55f) * (0.28f * a1);

    const float f2 = 2.45f * scale;
    const float a2 = WaveOctaveAA(f2, pixelFootprint);
    const float2 d2 = float2(0.24f, -0.97f);
    grad += d2 * cos(dot(wp, d2) * f2 + t * 2.10f) * (0.16f * a2);

    const float f3 = 4.30f * scale;
    const float a3 = WaveOctaveAA(f3, pixelFootprint);
    const float2 d3 = float2(-0.91f, -0.41f);
    grad += d3 * cos(dot(wp, d3) * f3 - t * 2.85f) * (0.10f * a3);

    // Filtered sub-pixel wave energy converted to GGX roughness (Toksvig-style energy conservation)
    float totalW = 0.45f + 0.28f + 0.16f + 0.10f;
    float keptW = 0.45f * a0 + 0.28f * a1 + 0.16f * a2 + 0.10f * a3;
    outFilteredEnergy = saturate(1.0f - keptW / totalW);
    return grad;
}

float DistributionGGX(float NdotH, float roughness)
{
    float a = max(roughness, 0.03f) * max(roughness, 0.03f);
    float a2 = a * a;
    float denom = (NdotH * NdotH * (a2 - 1.0f) + 1.0f);
    return a2 / max(PI * denom * denom, 1e-6f);
}

float Hash21(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

float ValueNoise2D(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0f - 2.0f * f);
    float a = Hash21(i);
    float b = Hash21(i + float2(1.0f, 0.0f));
    float c = Hash21(i + float2(0.0f, 1.0f));
    float d = Hash21(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float ComputeFoamPattern(float2 wp, float time, float scale, float speed)
{
    float t = time * speed * 0.45f;
    float2 uv0 = wp * (1.35f * scale) + float2(t * 0.32f, -t * 0.21f);
    float2 uv1 = wp * (2.85f * scale) + float2(-t * 0.27f, t * 0.38f);
    float n0 = ValueNoise2D(uv0);
    float n1 = ValueNoise2D(uv1);
    return saturate(n0 * 0.62f + n1 * 0.38f);
}

float3 ReconstructWorld(float2 uv, float depth, float4x4 invVP)
{
    float4 clip = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldH = mul(clip, invVP);
    return worldH.xyz / max(abs(worldH.w), 1e-6f) * (worldH.w < 0.0f ? -1.0f : 1.0f);
}

float4 planarPS(VSOutput input) : SV_Target
{
    const float time = g_CameraPosAndTime.w;
    const float3 camPos = g_CameraPosAndTime.xyz;
    const float roughness = saturate(g_SunColorAndRoughness.w);
    const float3 waterTint = g_WaterTintAndOpacity.rgb;
    const float baseOpacity = saturate(g_WaterTintAndOpacity.w);
    const float reflectivity = saturate(g_Params0.x);
    const bool isWater = g_Params0.y > 0.5f;
    const float waveStrength = g_Params0.z;
    const float waveSpeed = g_Params0.w;
    const float waveScale = max(g_Params1.x, 0.05f);
    const float normalDistortion = g_Params1.y;
    const float fresnelPow = max(g_Params1.z, 1.0f);
    const bool hasCapture = g_Params1.w > 0.5f;
    const float3 foamColor = g_FoamColorAndWidth.rgb;
    const float foamWidth = max(g_FoamColorAndWidth.w, 0.0f);
    const float foamIntensity = saturate(g_FoamAndUnderwaterFlags.x);

    // Evaluate screen-space pixel footprint BEFORE any conditional discard (required for valid derivatives)
    const float2 wpDx = ddx(input.worldPos.xz);
    const float2 wpDy = ddy(input.worldPos.xz);
    const float pixelFootprint = max(length(wpDx), length(wpDy));
    const float camDist = distance(camPos, input.worldPos);

    // Projection-agnostic depth occlusion, soft shoreline fade & shoreline foam depth
    float depthFade = 1.0f;
    float waterDepth = 100.0f;
    bool hasValidDepth = false;
    if (g_DepthParams.x > 0.5f)
    {
        float2 screenUV = input.position.xy * g_PlaneSizeAndScreen.zw;
        float sceneRawZ = g_SceneDepthTex.SampleLevel(g_PointSampler, screenUV, 0.0f).r;
        if (sceneRawZ > 0.0001f && sceneRawZ < 0.9999f)
        {
            float3 sceneWorldPos = ReconstructWorld(screenUV, sceneRawZ, g_InvViewProj);
            float distScene = distance(camPos, sceneWorldPos);
            float distWater = distance(camPos, input.worldPos);
            waterDepth = distScene - distWater;
            if (waterDepth < -0.02f)
            {
                discard;
            }
            hasValidDepth = true;
            if (isWater)
            {
                depthFade = smoothstep(0.0f, max(g_DepthParams.z, 0.1f), max(waterDepth, 0.0f));
            }
        }
    }

    float3 N = normalize(input.worldN);
    float2 waveGrad = float2(0.0f, 0.0f);
    float filteredWaveEnergy = 0.0f;
    if (isWater && waveStrength > 0.001f)
    {
        float distFade = 1.0f - smoothstep(45.0f, 220.0f, camDist);
        waveGrad = ComputeWaveGradient(input.worldPos.xz, time, waveScale, waveSpeed, pixelFootprint, filteredWaveEnergy) * (waveStrength * distFade);
        N = normalize(N + float3(-waveGrad.x, 0.0f, -waveGrad.y));
        filteredWaveEnergy = max(filteredWaveEnergy, 1.0f - distFade);
    }

    float3 V = normalize(camPos - input.worldPos);
    bool viewingFromBelow = (dot(input.worldN, V) < 0.0f);

    // Underwater view looking UP at the water surface: Snell's Window + total internal reflection
    if (isWater && viewingFromBelow)
    {
        float3 Nunder = normalize(-N);
        float NdotVunder = saturate(dot(Nunder, V));
        // Critical angle for water (IOR 1.333) is ~48.6 deg -> cos(48.6 deg) ≈ 0.66
        float snellWindow = smoothstep(0.56f, 0.74f, NdotVunder);
        float3 skyUpColor = float3(0.38f, 0.58f, 0.74f) + g_SunColorAndRoughness.rgb * max(g_SunDirAndIntensity.w, 0.25f) * 0.18f;
        float3 tirColor = g_UnderwaterColorAndDensity.rgb * 1.15f;
        float3 underSurface = lerp(tirColor, skyUpColor, snellWindow);
        float underAlpha = lerp(0.78f, 0.26f, snellWindow);
        return float4(underSurface, underAlpha);
    }

    float NdotV = saturate(dot(N, V));

    float F0 = isWater ? 0.02f : 0.90f;
    float fresnel = F0 + (1.0f - F0) * pow(max(1.0f - NdotV, 1e-4f), fresnelPow);
    fresnel = saturate(fresnel * reflectivity);

    // Environment sky reflection (IBL + vibrant analytic sky fallback)
    float3 R = reflect(-V, N);
    R.y = max(R.y, 0.001f);
    float3 iblRefl = max(g_PrefilterMap.SampleLevel(g_LinearSampler, R, roughness * 5.0f).rgb, float3(0.0f, 0.0f, 0.0f));
    float skyUp = saturate(R.y);
    float3 skyHorizon = float3(0.42f, 0.56f, 0.76f);
    float3 skyZenith  = float3(0.12f, 0.28f, 0.58f);
    float3 sunDirToLight = normalize(-g_SunDirAndIntensity.xyz + float3(0.0f, 1e-4f, 0.0f));
    float sunGlow = pow(max(saturate(dot(R, sunDirToLight)), 1e-4f), 32.0f) * max(g_SunDirAndIntensity.w, 0.25f);
    float3 fallbackSky = lerp(skyHorizon, skyZenith, pow(max(skyUp, 1e-4f), 0.65f)) + g_SunColorAndRoughness.rgb * sunGlow * 0.6f;
    float iblLum = dot(iblRefl, float3(0.299f, 0.587f, 0.114f));
    iblRefl = lerp(fallbackSky, iblRefl, smoothstep(0.05f, 0.15f, iblLum));

    // Real offscreen mirrored scene capture
    float3 reflColor = iblRefl;
    if (hasCapture)
    {
        float4 reflClip = mul(float4(input.worldPos, 1.0f), g_ReflectionViewProj);
        float2 reflUV = float2(0.5f, 0.5f);
        if (reflClip.w > 0.001f)
        {
            float2 ndc = reflClip.xy / reflClip.w;
            reflUV.x = ndc.x * 0.5f + 0.5f;
            reflUV.y = -ndc.y * 0.5f + 0.5f;
        }
        reflUV += waveGrad * normalDistortion;
        float2 clampedUV = clamp(reflUV, float2(0.002f, 0.002f), float2(0.998f, 0.998f));
        float4 captured = g_ReflectionTex.SampleLevel(g_LinearSampler, clampedUV, 0.0f);
        float edgeX = smoothstep(0.0f, 0.05f, reflUV.x) * smoothstep(1.0f, 0.95f, reflUV.x);
        float edgeY = smoothstep(0.0f, 0.05f, reflUV.y) * smoothstep(1.0f, 0.95f, reflUV.y);
        float hitWeight = saturate(captured.a) * edgeX * edgeY;
        reflColor = lerp(iblRefl, max(captured.rgb, float3(0.0f, 0.0f, 0.0f)), hitWeight);
    }

    // Sun + Local Point-Light GGX specular sparkles (with anti-aliased sub-pixel wave roughness)
    float3 Hsun = normalize(V + sunDirToLight);
    float aaRoughBoost = isWater ? (filteredWaveEnergy * 0.16f * saturate(waveStrength)) : 0.0f;
    float specRough = saturate(max(roughness, isWater ? 0.05f : 0.02f) + aaRoughBoost);
    float3 specLighting = g_SunColorAndRoughness.rgb * g_SunDirAndIntensity.w *
        DistributionGGX(saturate(dot(N, Hsun)), specRough) * saturate(dot(N, sunDirToLight)) * 0.25f;

    uint pCount = min((uint)g_DepthParams.w, 4u);
    [unroll]
    for (uint i = 0; i < 4u; ++i)
    {
        if (i >= pCount) break;
        float3 toL = g_LocalLightPos[i].xyz - input.worldPos;
        float dist = length(toL);
        float rad = max(g_LocalLightPos[i].w, 0.001f);
        if (dist < rad && dist > 0.001f)
        {
            float3 L = toL / dist;
            float3 H = normalize(V + L);
            float ratio = saturate(dist / rad);
            float win = (1.0f - ratio * ratio);
            win = win * win;
            float atten = win / max(dist * dist + 0.5f, 0.5f);
            float D = DistributionGGX(saturate(dot(N, H)), max(specRough, 0.08f));
            specLighting += g_LocalLightColor[i].rgb * g_LocalLightColor[i].w * D * saturate(dot(N, L)) * atten * 0.20f;
        }
    }

    // Animated Shoreline Foam (where water intersects walls, cubes, pillars, terrain)
    float foamMask = 0.0f;
    if (isWater && hasValidDepth && foamWidth > 0.001f && foamIntensity > 0.001f)
    {
        float dClamped = max(waterDepth, 0.0f);
        if (dClamped < foamWidth * 1.4f)
        {
            float foamNoise = ComputeFoamPattern(input.worldPos.xz, time, waveScale, waveSpeed);
            float lapWave = 0.5f + 0.5f * sin(dClamped * 9.0f - time * waveSpeed * 2.6f + foamNoise * 4.5f);
            float shoreFalloff = 1.0f - smoothstep(0.0f, foamWidth, dClamped);
            float cellularFoam = smoothstep(0.32f, 0.72f, foamNoise * 0.75f + lapWave * 0.35f) * shoreFalloff;
            float contactRim = 1.0f - smoothstep(0.0f, min(foamWidth * 0.25f, 0.16f), dClamped);
            foamMask = saturate(max(cellularFoam, contactRim * 0.85f) * foamIntensity);
        }
    }

    float3 baseColor = isWater ? waterTint : float3(0.08f, 0.14f, 0.20f);
    float3 waterShaded = lerp(baseColor, reflColor, fresnel) + specLighting;
    float3 litFoam = foamColor * (0.35f + 0.65f * saturate(g_SunDirAndIntensity.w) * g_SunColorAndRoughness.rgb);
    float3 finalColor = clamp(lerp(waterShaded, litFoam, foamMask), float3(0.0f, 0.0f, 0.0f), float3(64.0f, 64.0f, 64.0f));
    float alpha = isWater ? saturate(max(lerp(baseOpacity * 0.55f, 1.0f, fresnel) * depthFade, foamMask * 0.92f)) : 1.0f;

    return float4(finalColor, alpha);
}

// -------------------------------------------------------------------------
// Pass C: Fullscreen Underwater Tint, Beer-Lambert Fog & Caustic Shimmer
// Runs only when camera is submerged inside an active Water PlanarReflection.
// -------------------------------------------------------------------------
struct UnderwaterVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

UnderwaterVSOutput planarUnderwaterVS(uint vid : SV_VertexID)
{
    UnderwaterVSOutput o;
    float2 pos = float2((vid == 1) ? 3.0f : -1.0f, (vid == 2) ? -3.0f : 1.0f);
    o.position = float4(pos, 0.0f, 1.0f);
    o.uv = float2(pos.x * 0.5f + 0.5f, -pos.y * 0.5f + 0.5f);
    return o;
}

float4 planarUnderwaterPS(UnderwaterVSOutput input) : SV_Target
{
    const float3 camPos = g_CameraPosAndTime.xyz;
    const float time = g_CameraPosAndTime.w;
    const float3 underwaterColor = g_UnderwaterColorAndDensity.rgb;
    const float fogDensity = max(g_UnderwaterColorAndDensity.w, 0.001f);
    const float planeY = g_FoamAndUnderwaterFlags.z;

    float fogAmount = 0.24f;
    float causticBoost = 0.0f;

    if (g_DepthParams.x > 0.5f)
    {
        float sceneRawZ = g_SceneDepthTex.SampleLevel(g_PointSampler, input.uv, 0.0f).r;
        if (sceneRawZ > 0.0001f && sceneRawZ < 0.9999f)
        {
            float3 sceneWorldPos = ReconstructWorld(input.uv, sceneRawZ, g_InvViewProj);
            float dist = distance(camPos, sceneWorldPos);
            // Beer-Lambert exponential underwater fog
            fogAmount = saturate(1.0f - exp(-dist * fogDensity));
            fogAmount = lerp(0.16f, 0.88f, fogAmount);

            // Subtle animated underwater caustic shimmer on submerged surfaces
            if (sceneWorldPos.y < planeY - 0.05f && dist < 35.0f)
            {
                float c0 = ComputeFoamPattern(sceneWorldPos.xz * 0.55f, time * 1.1f, 1.0f, g_Params0.w);
                float c1 = ComputeFoamPattern(sceneWorldPos.xz * 0.85f + float2(3.1f, -2.7f), -time * 0.85f, 1.0f, g_Params0.w);
                float caustic = pow(saturate(c0 * c1 * 2.2f), 2.5f);
                causticBoost = caustic * saturate(1.0f - dist / 35.0f) * 0.22f;
            }
        }
        else
        {
            // Open underwater void/horizon
            fogAmount = 0.72f;
        }
    }

    // Gentle underwater edge vignette
    float2 centered = input.uv * 2.0f - 1.0f;
    float vignette = saturate(dot(centered, centered) * 0.22f);
    float3 tintCol = underwaterColor * (1.0f - vignette * 0.35f) + float3(0.35f, 0.75f, 0.85f) * causticBoost;
    float finalAlpha = saturate(fogAmount + vignette * 0.14f);
    return float4(tintCol, finalAlpha);
}
