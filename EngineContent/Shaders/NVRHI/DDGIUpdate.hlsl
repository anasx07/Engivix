// =============================================================================
// Engivix Engine - DDGI Probe Atlas Update & Octahedral Border Padding Shaders
// Compatible with Direct3D 11 (cs_5_0), Direct3D 12 (cs_6_0), Vulkan (SPIR-V)
// =============================================================================

#include "DDGICommon.hlsli"

StructuredBuffer<float4> g_RayDataInput       : register(t0);
Texture2D                g_IrradianceHistory  : register(t1);
Texture2D                g_DepthHistory       : register(t2);

RWTexture2D<float4>      g_IrradianceOutput   : register(u0);
RWTexture2D<float2>      g_DepthOutput        : register(u1);

// -----------------------------------------------------------------------------
// 1. Update Irradiance Atlas (8x8 per probe, 6x6 interior + 1 border)
// -----------------------------------------------------------------------------
[numthreads(8, 8, 1)]
void UpdateIrradianceCS(
    uint3 groupId : SV_GroupID,
    uint3 groupThreadId : SV_GroupThreadID,
    uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint probeIndex = groupId.x + groupId.y * uint(g_DDGIRandomRotation.z);
    if (probeIndex >= g_DDGIProbeCount.w)
    {
        return;
    }

    uint2 texelInProbe = groupThreadId.xy;
    uint probeSize = g_DDGIRayParams.y; // 8
    uint interiorSize = probeSize - 2u; // 6

    // Only compute for interior texels
    if (texelInProbe.x < 1u || texelInProbe.x > interiorSize ||
        texelInProbe.y < 1u || texelInProbe.y > interiorSize)
    {
        return;
    }

    // Octahedral direction for this texel
    float2 octUV = float2(texelInProbe - 1u) / float(interiorSize - 1u);
    float3 texelDir = OctDecode(octUV);

    float3 accumulatedRadiance = 0.0f;
    float accumulatedWeight = 0.0001f;
    uint numRays = g_DDGIRayParams.x;
    uint baseRayOffset = probeIndex * numRays;

    // Hemispherical cosine-weighted integration against probe rays
    for (uint r = 0; r < numRays; ++r)
    {
        float4 rayData = g_RayDataInput[baseRayOffset + r];
        float3 rayDir = SphericalFibonacci(r, numRays, g_DDGIRandomRotation.xy);

        float weight = max(0.0f, dot(texelDir, rayDir));
        accumulatedRadiance += rayData.rgb * weight;
        accumulatedWeight += weight;
    }

    float3 newIrradiance = 2.0f * (accumulatedRadiance / accumulatedWeight);

    // Compute destination atlas texel coordinate
    uint probesPerRow = max(1u, uint(g_DDGIRandomRotation.z));
    uint probeX = probeIndex % probesPerRow;
    uint probeY = probeIndex / probesPerRow;
    uint2 atlasCoord = uint2(probeX * probeSize + texelInProbe.x, probeY * probeSize + texelInProbe.y);

    // Exponential Moving Average (Hysteresis)
    float3 historyIrradiance = g_IrradianceHistory.Load(int3(atlasCoord, 0)).rgb;
    float hysteresis = g_DDGIProbeParams.x;
    float3 blended = lerp(newIrradiance, historyIrradiance, hysteresis);

    g_IrradianceOutput[atlasCoord] = float4(blended, 1.0f);
}

// -----------------------------------------------------------------------------
// 2. Update Depth / Visibility Moments Atlas (16x16 per probe, 14x14 interior + 1 border)
// -----------------------------------------------------------------------------
[numthreads(16, 16, 1)]
void UpdateDepthCS(
    uint3 groupId : SV_GroupID,
    uint3 groupThreadId : SV_GroupThreadID,
    uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint probeIndex = groupId.x + groupId.y * uint(g_DDGIRandomRotation.z);
    if (probeIndex >= g_DDGIProbeCount.w)
    {
        return;
    }

    uint2 texelInProbe = groupThreadId.xy;
    uint probeSize = g_DDGIRayParams.z; // 16
    uint interiorSize = probeSize - 2u; // 14

    if (texelInProbe.x < 1u || texelInProbe.x > interiorSize ||
        texelInProbe.y < 1u || texelInProbe.y > interiorSize)
    {
        return;
    }

    float2 octUV = float2(texelInProbe - 1u) / float(interiorSize - 1u);
    float3 texelDir = OctDecode(octUV);

    float accumulatedDist = 0.0f;
    float accumulatedDistSq = 0.0f;
    float accumulatedWeight = 0.0001f;
    uint numRays = g_DDGIRayParams.x;
    uint baseRayOffset = probeIndex * numRays;

    for (uint r = 0; r < numRays; ++r)
    {
        float4 rayData = g_RayDataInput[baseRayOffset + r];
        float3 rayDir = SphericalFibonacci(r, numRays, g_DDGIRandomRotation.xy);

        float weight = pow(max(0.0f, dot(texelDir, rayDir)), 16.0f); // Sharp depth weighting
        accumulatedDist += rayData.w * weight;
        accumulatedDistSq += (rayData.w * rayData.w) * weight;
        accumulatedWeight += weight;
    }

    float2 newMoments = float2(accumulatedDist / accumulatedWeight, accumulatedDistSq / accumulatedWeight);

    uint probesPerRow = max(1u, uint(g_DDGIRandomRotation.z));
    uint probeX = probeIndex % probesPerRow;
    uint probeY = probeIndex / probesPerRow;
    uint2 atlasCoord = uint2(probeX * probeSize + texelInProbe.x, probeY * probeSize + texelInProbe.y);

    float2 historyMoments = g_DepthHistory.Load(int3(atlasCoord, 0)).rg;
    float hysteresis = g_DDGIProbeParams.x;
    float2 blended = lerp(newMoments, historyMoments, hysteresis);

    g_DepthOutput[atlasCoord] = blended;
}

// -----------------------------------------------------------------------------
// 3. Update Octahedral Borders (Irradiance & Depth Atlas Padding)
// Copies and folds interior border pixels so standard bilinear filtering wraps
// seamlessly across octahedral projection boundaries
// -----------------------------------------------------------------------------
[numthreads(16, 16, 1)]
void UpdateBordersCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint probeIndex = dispatchThreadId.z;
    if (probeIndex >= g_DDGIProbeCount.w)
    {
        return;
    }

    uint probesPerRow = max(1u, uint(g_DDGIRandomRotation.z));
    uint probeX = probeIndex % probesPerRow;
    uint probeY = probeIndex / probesPerRow;

    // 1. Irradiance Borders (8x8 probe, interior 1..6)
    if (dispatchThreadId.x < 8u && dispatchThreadId.y < 8u)
    {
        uint2 t = dispatchThreadId.xy;
        bool isBorder = (t.x == 0u || t.x == 7u || t.y == 0u || t.y == 7u);
        if (isBorder)
        {
            uint2 copyFrom = t;
            if (t.x == 0u) copyFrom.x = 6u;
            else if (t.x == 7u) copyFrom.x = 1u;
            if (t.y == 0u) copyFrom.y = 6u;
            else if (t.y == 7u) copyFrom.y = 1u;

            uint2 dst = uint2(probeX * 8u + t.x, probeY * 8u + t.y);
            uint2 src = uint2(probeX * 8u + copyFrom.x, probeY * 8u + copyFrom.y);
            g_IrradianceOutput[dst] = g_IrradianceOutput[src];
        }
    }

    // 2. Depth Borders (16x16 probe, interior 1..14)
    if (dispatchThreadId.x < 16u && dispatchThreadId.y < 16u)
    {
        uint2 t = dispatchThreadId.xy;
        bool isBorder = (t.x == 0u || t.x == 15u || t.y == 0u || t.y == 15u);
        if (isBorder)
        {
            uint2 copyFrom = t;
            if (t.x == 0u) copyFrom.x = 14u;
            else if (t.x == 15u) copyFrom.x = 1u;
            if (t.y == 0u) copyFrom.y = 14u;
            else if (t.y == 15u) copyFrom.y = 1u;

            uint2 dst = uint2(probeX * 16u + t.x, probeY * 16u + t.y);
            uint2 src = uint2(probeX * 16u + copyFrom.x, probeY * 16u + copyFrom.y);
            g_DepthOutput[dst] = g_DepthOutput[src];
        }
    }
}
