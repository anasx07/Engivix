// =============================================================================
// Engivix Engine - DDGI Probe Ray Tracing / Dynamic Radiance Compute Shader
// Compatible with Direct3D 11 (cs_5_0), Direct3D 12 (cs_6_0), Vulkan (SPIR-V)
// =============================================================================

#include "DDGICommon.hlsli"

cbuffer DDGISceneLightingCB : register(b1)
{
    float4 g_DDGISunDirection;   // xyz: Direction towards light, w: Sun Intensity
    float4 g_DDGISunColor;       // rgb: Sun Radiance Color, w: Shadow Enabled
    float4 g_DDGISkyColor;       // rgb: Horizon/Zenith Sky Color, w: Sky Intensity
    float4 g_DDGIGroundColor;    // rgb: Ground Albedo/Bounce, w: Ambient Floor
};

// Previous frame probes for multi-bounce GI
Texture2D    g_IrradianceHistory : register(t0);
Texture2D    g_DepthHistory      : register(t1);
SamplerState g_LinearSampler     : register(s0);

// Output: float4(radiance.rgb, hitDistance) per probe per ray
RWStructuredBuffer<float4> g_RayDataOutput : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    uint rayIndex = dispatchThreadId.x;
    uint probeIndex = dispatchThreadId.y;

    if (probeIndex >= g_DDGIProbeCount.w || rayIndex >= g_DDGIRayParams.x)
    {
        return;
    }

    // Probe position and ray direction on unit sphere
    float3 probeWorldPos = GetProbeWorldPositionByIndex(probeIndex);
    float3 rayDir = SphericalFibonacci(rayIndex, g_DDGIRayParams.x, g_DDGIRandomRotation.xy);

    // 1. Directional Sun Lighting
    float NdotL = saturate(dot(rayDir, -g_DDGISunDirection.xyz));
    float3 sunRadiance = g_DDGISunColor.rgb * g_DDGISunDirection.w * NdotL;

    // 2. Sky / Atmosphere Ambient Radiance
    float skyFactor = saturate(rayDir.y * 0.5f + 0.5f);
    float3 ambientRadiance = lerp(g_DDGIGroundColor.rgb, g_DDGISkyColor.rgb, skyFactor) * g_DDGISkyColor.w;

    // 3. Multi-Bounce Global Illumination
    // Sample previous frame DDGI probes at ray hit position
    float maxDist = g_DDGIGridOrigin.w > 0.1f ? g_DDGIGridOrigin.w : 50.0f;
    float jitter = frac(sin(dot(float2(probeIndex, rayIndex), float2(12.9898f, 78.233f))) * 43758.5453f);
    float hitDistance = min(maxDist, 4.0f + 2.0f * jitter);

    float3 hitPoint = probeWorldPos + rayDir * hitDistance;
    float3 multiBounce = EvaluateDDGI(
        hitPoint,
        -rayDir,
        -rayDir,
        g_IrradianceHistory,
        g_DepthHistory,
        g_LinearSampler
    );

    float3 totalRadiance = sunRadiance + ambientRadiance + multiBounce * g_DDGIGridSpacing.w;

    uint outputIndex = probeIndex * g_DDGIRayParams.x + rayIndex;
    g_RayDataOutput[outputIndex] = float4(totalRadiance, hitDistance);
}
