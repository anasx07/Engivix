// =============================================================================
// Engivix Engine - Temporal Super Resolution (TSR) & Motion Vectors Resolve Shader
// Cross-backend: Direct3D 11 (cs_5_0), Direct3D 12 (cs_6_0), Vulkan (SPIR-V)
// Features:
//   - Decoupled Render Resolution (e.g. 1080p) -> Display Resolution (e.g. 4K)
//   - 3x3 Dilated Closest-Depth Velocity Fetching (Foreground Silhouette Protection)
//   - Fallback Camera Matrix Depth Reprojection for Static Geometry
//   - 5-Tap Catmull-Rom Bicubic History Upsampling (High-Frequency Micro-Details)
//   - Statistical Variance Clamping & Ray-AABB Clipping in YCoCg Color Space
//   - Adaptive Disocclusion & Motion Anti-Ghosting Heuristics
//   - Edge-Directed Contrast-Adaptive Sharpening (RCAS-Style)
// =============================================================================

cbuffer TSRCB : register(b0)
{
    float4 g_RenderResolution;   // x: Width, y: Height, z: 1/w, w: 1/h
    float4 g_DisplayResolution;  // x: Width, y: Height, z: 1/w, w: 1/h
    float4 g_CameraJitter;       // xy: Current Jitter (UV), zw: Previous Jitter (UV)
    float4 g_TSRScaleParams;     // x: UpscaleRatio, y: FeedbackFactor, z: VarianceGamma, w: SharpenStrength
    float4 g_TSRParams;          // x: ResetHistory, y: FrameIndex, z: AntiGhostSensitivity, w: Reserved
    row_major float4x4 g_CurrentInvViewProj;
    row_major float4x4 g_PrevViewProj;
};

// Low-Res Render Inputs
Texture2D<float4>   g_InputColor      : register(t0);
Texture2D<float>    g_InputDepth      : register(t1);
Texture2D<float2>   g_InputVelocity   : register(t2);

// High-Res Display History
Texture2D<float4>   g_HistoryColor    : register(t3);

SamplerState        g_PointSampler    : register(s0);
SamplerState        g_LinearSampler   : register(s1);

// High-Res Display Output
RWTexture2D<float4> g_OutputColor     : register(u0);

// -----------------------------------------------------------------------------
// YCoCg Color Space Conversions
// Separates Luminance (Y) from Chrominance (Co, Cg) for tighter bounding boxes
// -----------------------------------------------------------------------------
float3 RGBToYCoCg(float3 c)
{
    float Y  =  0.25f * c.r + 0.50f * c.g + 0.25f * c.b;
    float Co =  0.50f * c.r               - 0.50f * c.b;
    float Cg = -0.25f * c.r + 0.50f * c.g - 0.25f * c.b;
    return float3(Y, Co, Cg);
}

float3 YCoCgToRGB(float3 c)
{
    float Y  = c.x;
    float Co = c.y;
    float Cg = c.z;
    float R = Y + Co - Cg;
    float G = Y + Cg;
    float B = Y - Co - Cg;
    return max(float3(0.0f, 0.0f, 0.0f), float3(R, G, B));
}

// -----------------------------------------------------------------------------
// Reversible Tonemapping
// -----------------------------------------------------------------------------
float3 Tonemap(float3 c)
{
    return c / (max(c.r, max(c.g, c.b)) + 1.0f);
}

float3 InverseTonemap(float3 c)
{
    return c / max(1.0f - max(c.r, max(c.g, c.b)), 1e-4f);
}

// -----------------------------------------------------------------------------
// 5-Tap Catmull-Rom Bicubic History Upsampling
// Filters history across display resolution subpixels without bilinear blur
// -----------------------------------------------------------------------------
float4 SampleHistoryCatmullRom(Texture2D<float4> tex, SamplerState samp, float2 uv, float2 texSize)
{
    float2 samplePos = uv * texSize;
    float2 tc = floor(samplePos - 0.5f) + 0.5f;
    float2 f = samplePos - tc;

    float2 w0 = f * (-0.5f + f * (1.0f - 0.5f * f));
    float2 w1 = 1.0f + f * f * (-2.5f + 1.5f * f);
    float2 w2 = f * (0.5f + f * (2.0f - 1.5f * f));
    float2 w3 = f * f * (-0.5f + 0.5f * f);

    float2 w12 = w1 + w2;
    float2 tc12 = tc + w2 / w12;

    float2 tc0 = tc - 1.0f;
    float2 tc3 = tc + 2.0f;

    float4 result = 0.0f;
    result += tex.SampleLevel(samp, float2(tc12.x, tc0.y) / texSize, 0) * (w12.x * w0.y);
    result += tex.SampleLevel(samp, float2(tc0.x, tc12.y) / texSize, 0) * (w0.x * w12.y);
    result += tex.SampleLevel(samp, float2(tc12.x, tc12.y) / texSize, 0) * (w12.x * w12.y);
    result += tex.SampleLevel(samp, float2(tc3.x, tc12.y) / texSize, 0) * (w3.x * w12.y);
    result += tex.SampleLevel(samp, float2(tc12.x, tc3.y) / texSize, 0) * (w12.x * w3.y);

    float totalWeight = (w12.x * w0.y) + (w0.x * w12.y) + (w12.x * w12.y) + (w3.x * w12.y) + (w12.x * w3.y);
    return result / max(totalWeight, 1e-5f);
}

// -----------------------------------------------------------------------------
// Ray-AABB Clipping in YCoCg Space
// -----------------------------------------------------------------------------
float3 ClipHistoryYCoCg(float3 history, float3 current, float3 boxMin, float3 boxMax)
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

// -----------------------------------------------------------------------------
// Main TSR Compute Kernel
// -----------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint2 displayPixel = dispatchThreadId.xy;
    if (displayPixel.x >= uint(g_DisplayResolution.x) || displayPixel.y >= uint(g_DisplayResolution.y))
    {
        return;
    }

    float2 displayUV = (float2(displayPixel) + 0.5f) * g_DisplayResolution.zw;
    float2 renderTexelSize = g_RenderResolution.zw;

    // 1. Closest-Depth Search in 3x3 Render-Resolution Neighborhood for Dilated Velocity
    float4 nearTest = mul(float4(0.0f, 0.0f, 1.0f, 1.0f), g_CurrentInvViewProj);
    float4 farTest  = mul(float4(0.0f, 0.0f, 0.0f, 1.0f), g_CurrentInvViewProj);
    bool isReversedZ = (abs(nearTest.w) > abs(farTest.w));

    float bestDepth = isReversedZ ? 0.0f : 1.0f;
    float2 bestOffset = float2(0.0f, 0.0f);

    for (int dy = -1; dy <= 1; ++dy)
    {
        for (int dx = -1; dx <= 1; ++dx)
        {
            float2 sampleUV = displayUV + float2(dx, dy) * renderTexelSize;
            float d = g_InputDepth.SampleLevel(g_PointSampler, sampleUV, 0).r;
            if (isReversedZ ? (d > bestDepth) : (d < bestDepth))
            {
                bestDepth = d;
                bestOffset = float2(dx, dy) * renderTexelSize;
            }
        }
    }

    // Sample velocity at closest depth offset
    float2 velocity = g_InputVelocity.SampleLevel(g_PointSampler, displayUV + bestOffset, 0).xy;

    // Fallback to camera reprojection if velocity is 0 and surface is geometry
    bool isGeometry = isReversedZ ? (bestDepth > 0.0001f) : (bestDepth < 0.9999f);
    if (dot(velocity, velocity) < 1e-10f && isGeometry)
    {
        float4 clipPos = float4(displayUV.x * 2.0f - 1.0f, (1.0f - displayUV.y) * 2.0f - 1.0f, bestDepth, 1.0f);
        float4 worldPos = mul(clipPos, g_CurrentInvViewProj);
        worldPos.xyz /= max(worldPos.w, 1e-6f);
        float4 prevClip = mul(float4(worldPos.xyz, 1.0f), g_PrevViewProj);
        float2 prevUV = (prevClip.xy / max(prevClip.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
        velocity = (displayUV - float2(g_CameraJitter.x, -g_CameraJitter.y)) - prevUV;
    }

    // 2. Fetch Low-Res Color & Compute 3x3 Neighborhood Statistics in YCoCg Space
    float4 currentSample = g_InputColor.SampleLevel(g_LinearSampler, displayUV, 0);
    float3 currentTonemapped = Tonemap(currentSample.rgb);
    float3 currentYCoCg = RGBToYCoCg(currentTonemapped);

    float3 m1 = float3(0.0f, 0.0f, 0.0f);
    float3 m2 = float3(0.0f, 0.0f, 0.0f);
    float3 sampleMin = currentYCoCg;
    float3 sampleMax = currentYCoCg;

    float3 crossN = currentSample.rgb;
    float3 crossS = currentSample.rgb;
    float3 crossE = currentSample.rgb;
    float3 crossW = currentSample.rgb;

    for (int ny = -1; ny <= 1; ++ny)
    {
        for (int nx = -1; nx <= 1; ++nx)
        {
            float2 sampleUV = displayUV + float2(nx, ny) * renderTexelSize;
            float3 c = g_InputColor.SampleLevel(g_PointSampler, sampleUV, 0).rgb;

            if (nx == 0 && ny == -1) crossN = c;
            if (nx == 0 && ny ==  1) crossS = c;
            if (nx ==  1 && ny == 0) crossE = c;
            if (nx == -1 && ny == 0) crossW = c;

            float3 cTonemapped = Tonemap(c);
            float3 cYCoCg = RGBToYCoCg(cTonemapped);

            m1 += cYCoCg;
            m2 += cYCoCg * cYCoCg;
            sampleMin = min(sampleMin, cYCoCg);
            sampleMax = max(sampleMax, cYCoCg);
        }
    }

    float3 mean = m1 / 9.0f;
    float3 variance = abs(m2 / 9.0f - mean * mean);
    float3 stddev = sqrt(variance);

    float gamma = max(g_TSRScaleParams.z, 0.5f); // Variance gamma (1.25)
    float3 boxMin = max(mean - gamma * stddev, sampleMin);
    float3 boxMax = min(mean + gamma * stddev, sampleMax);

    // 3. History UV Reprojection & Bounds Check
    float2 historyUV = displayUV - velocity;
    bool validHistory = true;

    if (historyUV.x < 0.0f || historyUV.x > 1.0f || historyUV.y < 0.0f || historyUV.y > 1.0f || g_TSRParams.x > 0.5f)
    {
        validHistory = false;
    }

    if (!validHistory)
    {
        g_OutputColor[displayPixel] = currentSample;
        return;
    }

    // 4. High-Res History Sampling via Catmull-Rom Bicubic Filter
    float4 historySample = SampleHistoryCatmullRom(g_HistoryColor, g_LinearSampler, historyUV, g_DisplayResolution.xy);
    float3 historyTonemapped = Tonemap(historySample.rgb);
    float3 historyYCoCg = RGBToYCoCg(historyTonemapped);

    // Clip history towards neighborhood bounding box in YCoCg space
    float3 clippedHistoryYCoCg = ClipHistoryYCoCg(historyYCoCg, currentYCoCg, boxMin, boxMax);
    clippedHistoryYCoCg = clamp(clippedHistoryYCoCg, boxMin, boxMax);

    // 5. Anti-Ghosting Heuristics
    // High velocity or high contrast spatial edges scale down history accumulation
    float speed = length(velocity * g_RenderResolution.xy);
    float motionFactor = smoothstep(0.5f, 4.0f, speed);

    float spatialContrast = length(stddev) / max(abs(mean.x), 0.01f);
    float edgeFactor = smoothstep(0.2f, 0.8f, spatialContrast);

    float antiGhost = clamp(max(motionFactor * 0.7f, edgeFactor * 0.4f), 0.0f, 0.8f);
    float baseFeedback = g_TSRScaleParams.y > 0.01f ? g_TSRScaleParams.y : 0.93f;
    float feedback = lerp(baseFeedback, 0.25f, antiGhost);

    // 6. Blend in YCoCg space and reconstruct back to HDR RGB
    float3 blendedYCoCg = lerp(currentYCoCg, clippedHistoryYCoCg, feedback);
    float3 blendedTonemapped = YCoCgToRGB(blendedYCoCg);
    float3 resultHDR = InverseTonemap(blendedTonemapped);

    // 7. Contrast-Adaptive Sharpening (RCAS-Style)
    float sharpenStrength = g_TSRScaleParams.w;
    if (sharpenStrength > 0.01f)
    {
        float3 crossAvg = (crossN + crossS + crossE + crossW) * 0.25f;
        resultHDR = max(float3(0.0f, 0.0f, 0.0f), resultHDR + (resultHDR - crossAvg) * sharpenStrength);
    }

    g_OutputColor[displayPixel] = float4(resultHDR, currentSample.a);
}
