// =============================================================================
// Engivix Engine - DDGI Probe Ray Tracing / Dynamic Radiance Compute Shader
// Requires shader model 6.5 RayQuery support (Direct3D 12 or Vulkan)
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
RaytracingAccelerationStructure g_SceneTLAS : register(t2);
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

    // Trace the actual scene and use the committed hit distance. Drain traversal
    // so the query commits the closest geometry along the probe ray.
    float maxDist = g_DDGIGridOrigin.w > 0.1f ? g_DDGIGridOrigin.w : 50.0f;
    RayDesc ray;
    ray.Origin = probeWorldPos;
    ray.Direction = rayDir;
    ray.TMin = max(g_DDGIProbeParams.y * 0.1f, 0.01f);
    ray.TMax = maxDist;

    RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(g_SceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
    while (query.Proceed())
    {
    }

    bool hasHit = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
    float hitDistance = hasHit ? query.CommittedRayT() : maxDist;
    float3 totalRadiance;

    if (hasHit)
    {
        float3 hitPoint = probeWorldPos + rayDir * hitDistance;
        totalRadiance = EvaluateDDGI(
            hitPoint,
            -rayDir,
            -rayDir,
            g_IrradianceHistory,
            g_DepthHistory,
            g_LinearSampler
        ) * g_DDGIGridSpacing.w;
    }
    else
    {
        // A miss sees the configured sky/ground environment and directional sun.
        float skyFactor = saturate(rayDir.y * 0.5f + 0.5f);
        float3 environment = lerp(g_DDGIGroundColor.rgb, g_DDGISkyColor.rgb, skyFactor) * g_DDGISkyColor.w;
        float NdotL = saturate(dot(rayDir, -g_DDGISunDirection.xyz));
        float3 sunRadiance = g_DDGISunColor.rgb * g_DDGISunDirection.w * NdotL;
        totalRadiance = environment + sunRadiance;
    }

    uint outputIndex = probeIndex * g_DDGIRayParams.x + rayIndex;
    g_RayDataOutput[outputIndex] = float4(totalRadiance, hitDistance);
}
