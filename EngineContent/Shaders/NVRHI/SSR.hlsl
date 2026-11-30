// =============================================================================
// Engivix Engine - Screen-Space Reflections (SSR) & Combine Shaders (HLSL)
// Compatible with Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =============================================================================

cbuffer SSRCB : register(b0)
{
    row_major float4x4 g_ViewProj;
    row_major float4x4 g_InvViewProj;
    row_major float4x4 g_View;
    row_major float4x4 g_InvProj;
    float4 g_CameraPosAndMaxDist;   // xyz: CameraPos, w: MaxDistance
    float4 g_ScreenSizeAndParams;   // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_SSRParams;             // x: MaxSteps, y: BinarySteps, z: Thickness, w: MaxRoughness
    float4 g_SSRIntensityAndJitter; // x: Intensity, y: Jitter, zw: padding
};

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

// -----------------------------------------------------------------------------
// Vertex Shader: Fullscreen Triangle
// -----------------------------------------------------------------------------
FullscreenVSOutput ssrVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 0.0f, 1.0f);
    return output;
}

// -----------------------------------------------------------------------------
// SSR Pixel Shader
// -----------------------------------------------------------------------------
Texture2D    g_LitSceneColor        : register(t0);
Texture2D    g_GBufferDepth         : register(t1);
Texture2D    g_GBufferNormal        : register(t2);
Texture2D    g_GBufferAlbedo        : register(t3);
Texture2D    g_GBufferMaterial      : register(t4);
Texture2D    g_RayTracedReflections : register(t5);

SamplerState g_PointClampSampler  : register(s0);
SamplerState g_LinearClampSampler : register(s1);

float2 OctWrap(float2 v)
{
    float2 s = float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
    return (1.0f - abs(v.yx)) * s;
}

float3 OctahedralDecode(float2 f)
{
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? -t : t, n.y >= 0.0f ? -t : t);
    return normalize(n);
}

float3 ReconstructWorldPos(float2 uv, float depth, float4x4 invViewProj)
{
    float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldPos = mul(clipPos, invViewProj);
    return worldPos.xyz / max(abs(worldPos.w), 1e-6f);
}

float4 ssrPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepth.SampleLevel(g_PointClampSampler, input.uv, 0).r;
    bool isReversedZ = (g_SSRIntensityAndJitter.z > 0.5f);
    bool isSky = isReversedZ ? (depth <= 0.00001f) : (depth >= 1.0f || depth <= 0.00001f);
    if (isSky)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float4 gMat = g_GBufferMaterial.SampleLevel(g_PointClampSampler, input.uv, 0);
    float roughness = clamp(gMat.r, 0.04f, 1.0f);
    float maxRoughness = g_SSRParams.w > 0.01f ? g_SSRParams.w : 0.8f;
    if (roughness > maxRoughness)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float2 gNormalOct = g_GBufferNormal.SampleLevel(g_PointClampSampler, input.uv, 0).xy;
    float3 N = OctahedralDecode(gNormalOct);

    float4 gAlbedo = g_GBufferAlbedo.SampleLevel(g_PointClampSampler, input.uv, 0);
    float3 albedo = gAlbedo.rgb;
    float metallic = saturate(gAlbedo.a);
    float specular = 0.5f;

    float3 worldPos = ReconstructWorldPos(input.uv, depth, g_InvViewProj);
    float3 V = normalize(g_CameraPosAndMaxDist.xyz - worldPos);
    float NoV = max(dot(N, V), 0.0f);

    float3 R = normalize(reflect(-V, N));
    if (dot(R, N) <= 0.0f)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float maxDist = g_CameraPosAndMaxDist.w > 0.1f ? g_CameraPosAndMaxDist.w : 30.0f;
    int maxSteps = int(g_SSRParams.x > 0.0f ? g_SSRParams.x : 40.0f);
    int binarySteps = int(g_SSRParams.y > 0.0f ? g_SSRParams.y : 6.0f);
    float thickness = g_SSRParams.z > 0.001f ? g_SSRParams.z : 0.5f;
    float stepSize = maxDist / float(maxSteps);

    // Hash noise jitter to eliminate raymarching stepping banding
    float2 p = input.uv * g_ScreenSizeAndParams.xy;
    float jitter = frac(sin(dot(p, float2(12.9898f, 78.233f))) * 43758.5453f);
    float3 rayPos = worldPos + N * 0.02f + R * (stepSize * jitter);

    bool hitFound = false;
    float2 hitUV = float2(0.0f, 0.0f);
    float3 hitWorldPos = float3(0.0f, 0.0f, 0.0f);

    for (int i = 0; i < maxSteps; ++i)
    {
        rayPos += R * stepSize;

        float4 clip = mul(float4(rayPos, 1.0f), g_ViewProj);
        if (clip.w <= 0.001f) break;

        float2 sampleUV = (clip.xy / clip.w) * float2(0.5f, -0.5f) + 0.5f;
        if (sampleUV.x < 0.0f || sampleUV.x > 1.0f || sampleUV.y < 0.0f || sampleUV.y > 1.0f)
        {
            break;
        }

        float sampleDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, sampleUV, 0).r;
        bool isSampleSky = isReversedZ ? (sampleDepth <= 0.00001f) : (sampleDepth >= 1.0f || sampleDepth <= 0.00001f);
        if (isSampleSky) continue;

        float3 sceneWorldPos = ReconstructWorldPos(sampleUV, sampleDepth, g_InvViewProj);

        float rayDist = -mul(float4(rayPos, 1.0f), g_View).z;
        float sceneDist = -mul(float4(sceneWorldPos, 1.0f), g_View).z;
        float depthDiff = rayDist - sceneDist;

        float2 sceneNormalOct = g_GBufferNormal.SampleLevel(g_PointClampSampler, sampleUV, 0).xy;
        float3 sceneN = OctahedralDecode(sceneNormalOct);

        float searchThickness = max(thickness, stepSize);
        if (depthDiff >= 0.0f && depthDiff < searchThickness && dot(sceneN, R) < 0.0f)
        {
            // Binary search refinement
            float3 startPos = rayPos - R * stepSize;
            float3 endPos = rayPos;

            for (int b = 0; b < binarySteps; ++b)
            {
                float3 midPos = (startPos + endPos) * 0.5f;
                float4 midClip = mul(float4(midPos, 1.0f), g_ViewProj);
                if (midClip.w <= 0.001f) break;

                float2 midUV = (midClip.xy / midClip.w) * float2(0.5f, -0.5f) + 0.5f;
                float midDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, midUV, 0).r;
                float3 midSceneWorld = ReconstructWorldPos(midUV, midDepth, g_InvViewProj);

                float midRayDist = -mul(float4(midPos, 1.0f), g_View).z;
                float midSceneDist = -mul(float4(midSceneWorld, 1.0f), g_View).z;
                float diff = midRayDist - midSceneDist;

                if (diff > 0.0f)
                    endPos = midPos;
                else
                    startPos = midPos;
            }

            float3 finalPos = (startPos + endPos) * 0.5f;
            float4 finalClip = mul(float4(finalPos, 1.0f), g_ViewProj);
            hitUV = (finalClip.xy / finalClip.w) * float2(0.5f, -0.5f) + 0.5f;
            float hitDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, hitUV, 0).r;
            hitWorldPos = ReconstructWorldPos(hitUV, hitDepth, g_InvViewProj);

            float finalRayDist = -mul(float4(finalPos, 1.0f), g_View).z;
            float finalSceneDist = -mul(float4(hitWorldPos, 1.0f), g_View).z;
            float finalDiff = abs(finalRayDist - finalSceneDist);

            if (length(hitWorldPos - worldPos) > 0.05f && finalDiff < searchThickness)
            {
                hitFound = true;
                break;
            }
        }
    }

    // Roughness fade: reflections fade smoothly as roughness increases
    float roughFade = saturate(1.0f - roughness / maxRoughness);
    roughFade = roughFade * roughFade;

    // Schlick Fresnel approximation
    float3 dielectricF0 = float3(0.04f, 0.04f, 0.04f) * (specular > 0.0001f ? specular : 1.0f);
    float3 F0 = lerp(dielectricF0, albedo, metallic);
    float3 F = F0 + (float3(1.0f, 1.0f, 1.0f) - F0) * pow(1.0f - NoV, 5.0f);
    float intensity = g_SSRIntensityAndJitter.x > 0.0f ? g_SSRIntensityAndJitter.x : 1.0f;

    // Sample hardware ray-traced reflections fallback
    float4 rtRefl = g_RayTracedReflections.SampleLevel(g_LinearClampSampler, input.uv, 0);

    float3 reflectionRadiance = float3(0.0f, 0.0f, 0.0f);
    float confidence = 0.0f;

    if (hitFound)
    {
        float3 sampledColor = g_LitSceneColor.SampleLevel(g_LinearClampSampler, hitUV, 0).rgb;

        // Smooth screen edge fade
        float2 edgeDists = min(hitUV, 1.0f - hitUV);
        float edgeFactor = saturate(min(edgeDists.x, edgeDists.y) / 0.12f);
        edgeFactor = smoothstep(0.0f, 1.0f, edgeFactor);

        // Hybrid blend: if screen edge fade reduces SSR confidence, blend with hardware ray-traced reflections
        if (edgeFactor < 1.0f && any(rtRefl.rgb > 0.0f))
        {
            reflectionRadiance = lerp(rtRefl.rgb, sampledColor, edgeFactor);
            confidence = max(edgeFactor, rtRefl.a);
        }
        else
        {
            reflectionRadiance = sampledColor;
            confidence = edgeFactor;
        }
    }
    else
    {
        // Screen-space ray missed or went off-screen: use Ray-Traced Reflections fallback
        reflectionRadiance = rtRefl.rgb;
        confidence = rtRefl.a;
    }

    if (all(reflectionRadiance <= 0.0f))
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float3 finalReflection = reflectionRadiance * F * roughFade * intensity;
    float finalConfidence = saturate(confidence * roughFade);

    return float4(max(finalReflection, float3(0.0f, 0.0f, 0.0f)), finalConfidence);
}

// -----------------------------------------------------------------------------
// Bilateral SSR Blur Pixel Shader
// -----------------------------------------------------------------------------
Texture2D g_RawSSRTexture : register(t0);

float4 ssrBlurPS(FullscreenVSOutput input) : SV_Target
{
    float4 centerSSR = g_RawSSRTexture.SampleLevel(g_PointClampSampler, input.uv, 0);
    float centerDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, input.uv, 0).r;
    bool isReversedZ = (g_SSRIntensityAndJitter.z > 0.5f);
    bool isCenterSky = isReversedZ ? (centerDepth <= 0.00001f) : (centerDepth >= 1.0f || centerDepth <= 0.00001f);
    if (isCenterSky)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float4 gMat = g_GBufferMaterial.SampleLevel(g_PointClampSampler, input.uv, 0);
    float roughness = clamp(gMat.r, 0.04f, 1.0f);

    // If surface is pure mirror (roughness < 0.08), skip blurring to keep pixel-crisp reflections
    if (roughness < 0.08f)
    {
        return centerSSR;
    }

    float2 centerNormalOct = g_GBufferNormal.SampleLevel(g_PointClampSampler, input.uv, 0).xy;
    float3 centerNormal = OctahedralDecode(centerNormalOct);
    float blurRadius = clamp(roughness * 4.0f, 1.0f, 4.0f);
    float2 texelSize = g_ScreenSizeAndParams.zw;

    float4 accumColor = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float totalWeight = 0.0f;

    static const float2 offsets[9] = {
        float2(-1.0f, -1.0f), float2(0.0f, -1.0f), float2(1.0f, -1.0f),
        float2(-1.0f,  0.0f), float2(0.0f,  0.0f), float2(1.0f,  0.0f),
        float2(-1.0f,  1.0f), float2(0.0f,  1.0f), float2(1.0f,  1.0f)
    };

    static const float weights[9] = {
        0.0625f, 0.125f,  0.0625f,
        0.125f,  0.250f,  0.125f,
        0.0625f, 0.125f,  0.0625f
    };

    [unroll]
    for (int i = 0; i < 9; ++i)
    {
        float2 sampleUV = input.uv + offsets[i] * texelSize * blurRadius;
        float sampleDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, sampleUV, 0).r;
        float2 sampleNormalOct = g_GBufferNormal.SampleLevel(g_PointClampSampler, sampleUV, 0).xy;
        float3 sampleNormal = OctahedralDecode(sampleNormalOct);
        float4 sampleSSR = g_RawSSRTexture.SampleLevel(g_LinearClampSampler, sampleUV, 0);

        // Depth similarity (prevent bleeding over silhouettes)
        float depthDiff = abs(centerDepth - sampleDepth);
        float depthWeight = saturate(1.0f - depthDiff * 100.0f);

        // Normal similarity (prevent bleeding around corners)
        float normalWeight = pow(max(dot(centerNormal, sampleNormal), 0.0f), 16.0f);

        float w = weights[i] * depthWeight * normalWeight;
        accumColor += sampleSSR * w;
        totalWeight += w;
    }

    return totalWeight > 0.0001f ? (accumColor / totalWeight) : centerSSR;
}

// -----------------------------------------------------------------------------
// SSR & SSGI Lighting Integration Combine Shader
// -----------------------------------------------------------------------------
cbuffer SSRSSGICombineCB : register(b0)
{
    float4 g_CombineParams;      // x: SSREnabled, y: SSGIEnabled, z: SSRIntensity, w: SSGIIntensity
    float4 g_RTReflectionParams; // x: RTReflectionsEnabled, y: RTReflectionIntensity, zw: pad
};

Texture2D g_CombineLitScene        : register(t0);
Texture2D g_CombineSSRTexture      : register(t1);
Texture2D g_CombineSSGITexture     : register(t2);
Texture2D g_CombineAlbedo          : register(t3);
Texture2D g_CombineRTReflections   : register(t4);

float4 ssrSSGICombinePS(FullscreenVSOutput input) : SV_Target
{
    float4 directColor = g_CombineLitScene.SampleLevel(g_PointClampSampler, input.uv, 0);
    float4 albedoData = g_CombineAlbedo.SampleLevel(g_PointClampSampler, input.uv, 0);
    float3 albedo = albedoData.rgb;

    float3 finalColor = directColor.rgb;

    // Add Diffuse Screen-Space GI (bounce irradiance modulated by surface albedo)
    if (g_CombineParams.y > 0.5f)
    {
        float4 ssgi = g_CombineSSGITexture.SampleLevel(g_LinearClampSampler, input.uv, 0);
        float ssgiIntensity = g_CombineParams.w > 0.0f ? g_CombineParams.w : 1.0f;
        finalColor += ssgi.rgb * albedo * ssgiIntensity;
    }

    // Add Specular Screen-Space Reflections & Hardware Ray-Traced Reflections
    float4 ssr = float4(0.0f, 0.0f, 0.0f, 0.0f);
    if (g_CombineParams.x > 0.5f)
    {
        ssr = g_CombineSSRTexture.SampleLevel(g_LinearClampSampler, input.uv, 0);
    }

    if (g_RTReflectionParams.x > 0.5f)
    {
        float4 rtRefl = g_CombineRTReflections.SampleLevel(g_LinearClampSampler, input.uv, 0);
        float rtIntensity = g_RTReflectionParams.y > 0.0f ? g_RTReflectionParams.y : 1.0f;
        // Hybrid blend: confidence-weighted combination
        // If SSR hit is found (confidence ssr.a > 0), blend SSR with RT reflections for off-screen / grazing angles
        float3 specularReflection = lerp(rtRefl.rgb * rtIntensity, ssr.rgb * (g_CombineParams.z > 0.0f ? g_CombineParams.z : 1.0f), ssr.a);
        if (g_CombineParams.x <= 0.5f)
        {
            specularReflection = rtRefl.rgb * rtIntensity;
        }
        finalColor += specularReflection;
    }
    else if (g_CombineParams.x > 0.5f)
    {
        float ssrIntensity = g_CombineParams.z > 0.0f ? g_CombineParams.z : 1.0f;
        finalColor += ssr.rgb * ssrIntensity;
    }

    return float4(max(finalColor, float3(0.0f, 0.0f, 0.0f)), directColor.a);
}
