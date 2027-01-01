// =========================================================================
// Engivix Engine - Temporal Anti-Aliasing (TAA) HLSL Shader
// Cross-backend: Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// Features:
//   - 3x3 Closest-Depth Dilated Velocity Fetching
//   - Fallback Camera Depth Reprojection for Static Geometry / Background
//   - Epic Games / Karis Reversible Tonemapping in HDR Color Space
//   - 3x3 Neighborhood Variance Clipping & AABB Clamping (Ghosting Elimination)
//   - Adaptive Specular & Contrast Anti-Ghosting Heuristics
//   - Contrast-Adaptive Sharpening (RCAS-style)
// =========================================================================

cbuffer TAACB : register(b0)
{
    row_major float4x4 g_CurrentInvViewProj;
    row_major float4x4 g_PrevViewProj;
    float4 g_ScreenParams;       // x: Width, y: Height, z: 1/w, w: 1/h
    float4 g_CameraJitter;       // xy: Current Jitter (UV), zw: Previous Jitter (UV)
    float g_FeedbackFactor;      // History blend weight (0.90 - 0.95)
    float g_VarianceGamma;       // Statistical variance multiplier (1.25)
    float g_SharpenStrength;     // Post-resolve sharpening (0.1 - 0.3)
    float g_ResetHistory;        // 1.0 = discard history, 0.0 = accumulate
};

Texture2D g_CurrentColorTexture : register(t0);
Texture2D g_HistoryColorTexture : register(t1);
Texture2D g_VelocityTexture     : register(t2);
Texture2D g_DepthTexture        : register(t3);

SamplerState g_PointSampler     : register(s0);
SamplerState g_LinearSampler    : register(s1);

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

FullscreenVSOutput taaVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 0.0f, 1.0f);
    return output;
}

// -------------------------------------------------------------------------
// Karis / Epic Games Reversible HDR Tonemapping
// Compresses high dynamic range luminance into [0, 1] before statistical
// neighborhood clamping to prevent bright specular fireflies from smearing.
// -------------------------------------------------------------------------
float3 Tonemap(float3 c)
{
    return c / (max(c.r, max(c.g, c.b)) + 1.0f);
}

float3 InverseTonemap(float3 c)
{
    return c / max(1.0f - max(c.r, max(c.g, c.b)), 1e-4f);
}

// -------------------------------------------------------------------------
// Ray-AABB Clipping in Color Space
// Clips history sample along the line from history towards current towards
// the local 3x3 bounding box.
// -------------------------------------------------------------------------
float3 ClipHistory(float3 history, float3 current, float3 boxMin, float3 boxMax)
{
    float3 dir = history - current;
    float3 tSub;
    tSub.x = (dir.x < 0.0f) ? (boxMin.x - current.x) : (boxMax.x - current.x);
    tSub.y = (dir.y < 0.0f) ? (boxMin.y - current.y) : (boxMax.y - current.y);
    tSub.z = (dir.z < 0.0f) ? (boxMin.z - current.z) : (boxMax.z - current.z);
    float3 t = tSub / max(abs(dir), 1e-5f);
    float tClamp = clamp(min(t.x, min(t.y, t.z)), 0.0f, 1.0f);
    return current + dir * tClamp;
}

// -------------------------------------------------------------------------
// Pixel Shader: Temporal Anti-Aliasing Resolve
// -------------------------------------------------------------------------
float4 taaPS(FullscreenVSOutput input) : SV_Target
{
    float2 texelSize = g_ScreenParams.zw;
    float2 uv = input.uv;

    // 1. Closest-Depth Search in 3x3 Neighborhood for Dilated Velocity
    // Detect Reversed-Z (near plane maps to 1.0f, far to 0.0f)
    float4 nearTest = mul(float4(0.0f, 0.0f, 1.0f, 1.0f), g_CurrentInvViewProj);
    float4 farTest  = mul(float4(0.0f, 0.0f, 0.0f, 1.0f), g_CurrentInvViewProj);
    bool isReversedZ = (abs(nearTest.w) > abs(farTest.w));

    float bestDepth = isReversedZ ? 0.0f : 1.0f;
    float2 bestOffset = float2(0.0f, 0.0f);

    for (int y = -1; y <= 1; ++y)
    {
        for (int x = -1; x <= 1; ++x)
        {
            float2 sampleUV = uv + float2(x, y) * texelSize;
            float d = g_DepthTexture.SampleLevel(g_PointSampler, sampleUV, 0).r;
            if (isReversedZ ? (d > bestDepth) : (d < bestDepth))
            {
                bestDepth = d;
                bestOffset = float2(x, y) * texelSize;
            }
        }
    }

    // Sample velocity at closest depth offset
    float2 velocity = g_VelocityTexture.SampleLevel(g_PointSampler, uv + bestOffset, 0).xy;

    // If velocity buffer is zero and surface is geometry, fallback to camera reprojection
    bool isGeometry = isReversedZ ? (bestDepth > 0.0001f) : (bestDepth < 0.9999f);
    if (dot(velocity, velocity) < 1e-10f && isGeometry)
    {
        float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, bestDepth, 1.0f);
        float4 worldPos = mul(clipPos, g_CurrentInvViewProj);
        worldPos.xyz /= max(worldPos.w, 1e-6f);
        float4 prevClip = mul(float4(worldPos.xyz, 1.0f), g_PrevViewProj);
        float2 prevUV = (prevClip.xy / max(prevClip.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
        // Both g_CurrentInvViewProj and g_PrevViewProj are unjittered, so historyUV = uv - velocity = prevUV
        // without injecting the Halton jitter cycle into the history buffer (eliminates looping shake).
        velocity = uv - prevUV;
    }

    // Re-center the jittered current color sample to the unjittered pixel center so stationary geometry stays rock-solid.
    float2 unjitteredCurrentUV = clamp(uv + float2(g_CameraJitter.x, -g_CameraJitter.y), float2(0.0f, 0.0f), float2(1.0f, 1.0f));
    float4 currentSample = g_CurrentColorTexture.SampleLevel(g_LinearSampler, unjitteredCurrentUV, 0);
    float3 currentTonemapped = Tonemap(currentSample.rgb);

    // 2. Compute 3x3 Neighborhood Statistics (Mean, Variance, Min, Max)
    float3 m1 = float3(0.0f, 0.0f, 0.0f);
    float3 m2 = float3(0.0f, 0.0f, 0.0f);
    float3 sampleMin = currentTonemapped;
    float3 sampleMax = currentTonemapped;

    float3 crossN = currentSample.rgb;
    float3 crossS = currentSample.rgb;
    float3 crossE = currentSample.rgb;
    float3 crossW = currentSample.rgb;

    for (int ny = -1; ny <= 1; ++ny)
    {
        for (int nx = -1; nx <= 1; ++nx)
        {
            float2 sampleUV = uv + float2(nx, ny) * texelSize;
            float3 c = g_CurrentColorTexture.SampleLevel(g_PointSampler, sampleUV, 0).rgb;
            if (nx == 0 && ny == -1) crossN = c;
            if (nx == 0 && ny == 1)  crossS = c;
            if (nx == 1 && ny == 0)  crossE = c;
            if (nx == -1 && ny == 0) crossW = c;

            float3 cTonemapped = Tonemap(c);
            m1 += cTonemapped;
            m2 += cTonemapped * cTonemapped;
            sampleMin = min(sampleMin, cTonemapped);
            sampleMax = max(sampleMax, cTonemapped);
        }
    }

    float3 mean = m1 / 9.0f;
    float3 variance = abs(m2 / 9.0f - mean * mean);
    float3 stddev = sqrt(variance);

    float gamma = max(g_VarianceGamma, 0.5f);
    float3 boxMin = max(mean - gamma * stddev, sampleMin);
    float3 boxMax = min(mean + gamma * stddev, sampleMax);

    // 3. History UV & Validation
    float2 historyUV = uv - velocity;
    bool validHistory = true;

    if (historyUV.x < 0.0f || historyUV.x > 1.0f || historyUV.y < 0.0f || historyUV.y > 1.0f || g_ResetHistory > 0.5f)
    {
        validHistory = false;
    }

    if (!validHistory)
    {
        return currentSample;
    }

    // 4. Sample and Clip History
    float3 historyColor = g_HistoryColorTexture.SampleLevel(g_LinearSampler, historyUV, 0).rgb;
    float3 historyTonemapped = Tonemap(historyColor);

    // Clip history towards neighborhood box in tonemapped space
    float3 clippedHistory = ClipHistory(historyTonemapped, currentTonemapped, boxMin, boxMax);
    clippedHistory = clamp(clippedHistory, boxMin, boxMax);

    // 5. Anti-Ghosting Heuristics
    // Bright specular points moving across pixels produce high luminance
    float lumCurrent = dot(currentTonemapped, float3(0.2126f, 0.7152f, 0.0722f));
    float specularAntiGhost = smoothstep(0.70f, 0.95f, lumCurrent);

    // Edge contrast anti-ghosting
    float spatialContrast = length(stddev) / max(length(mean), 0.01f);
    float edgeAntiGhost = smoothstep(0.25f, 0.85f, spatialContrast);

    float antiGhost = max(specularAntiGhost, edgeAntiGhost * 0.5f);
    float feedback = lerp(g_FeedbackFactor, 0.2f, antiGhost);

    // 6. Blend in Tonemapped space and reconstruct back to HDR
    float3 blendedTonemapped = lerp(currentTonemapped, clippedHistory, feedback);
    float3 resultHDR = InverseTonemap(blendedTonemapped);

    // 7. Contrast-Adaptive Sharpening
    if (g_SharpenStrength > 0.01f)
    {
        float3 crossAvg = (crossN + crossS + crossE + crossW) * 0.25f;
        resultHDR = max(float3(0.0f, 0.0f, 0.0f), resultHDR + (resultHDR - crossAvg) * g_SharpenStrength);
    }

    return float4(resultHDR, currentSample.a);
}
