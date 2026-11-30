// =============================================================================
// Engivix Engine - Dynamic Diffuse Global Illumination (DDGI) Common Library
// Direct3D 11 / Direct3D 12 / Vulkan HLSL Library
// =============================================================================

#ifndef DDGI_COMMON_HLSLI
#define DDGI_COMMON_HLSLI

// -----------------------------------------------------------------------------
// Constant Buffer Definitions
// -----------------------------------------------------------------------------
cbuffer DDGICB : register(b0)
{
    float4 g_DDGIGridOrigin;          // xyz: World-space min origin, w: MaxRayDistance
    float4 g_DDGIGridSpacing;         // xyz: Spacing between probes, w: EnergyPreservation
    uint4  g_DDGIProbeCount;          // xyz: Probes count (X, Y, Z), w: TotalProbes
    float4 g_DDGIProbeParams;         // x: Hysteresis, y: NormalBias, z: ViewBias, w: IndirectIntensity
    uint4  g_DDGITextureDimensions;   // x: IrradianceWidth, y: IrradianceHeight, z: DepthWidth, w: DepthHeight
    uint4  g_DDGIRayParams;           // x: RaysPerProbe, y: IrradianceProbeSize (8), z: DepthProbeSize (16), w: FrameIndex
    float4 g_DDGIRandomRotation;      // xy: Random rotation per frame, zw: ProbesPerRow, ProbesPerCol
};

static const float DDGI_PI = 3.14159265358979323846f;
static const float DDGI_TWO_PI = 6.28318530717958647692f;
static const float DDGI_GOLDEN_RATIO = 1.618033988749895f;

// -----------------------------------------------------------------------------
// Octahedral Projection Mapping
// Maps 3D unit direction vector <-> 2D unit square [-1, 1]
// -----------------------------------------------------------------------------
float2 OctWrap(float2 v)
{
    float2 s = float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
    return (1.0f - abs(v.yx)) * s;
}

float2 OctEncode(float3 n)
{
    n /= (abs(n.x) + abs(n.y) + abs(n.z));
    float2 oct = (n.z >= 0.0f) ? n.xy : OctWrap(n.xy);
    return oct * 0.5f + 0.5f; // Remap from [-1, 1] to [0, 1]
}

float3 OctDecode(float2 f)
{
    f = f * 2.0f - 1.0f; // Remap from [0, 1] to [-1, 1]
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? -t : t, n.y >= 0.0f ? -t : t);
    return normalize(n);
}

// -----------------------------------------------------------------------------
// Spherical Fibonacci Ray Generation
// Distributes N points uniformly across the surface of a unit sphere
// -----------------------------------------------------------------------------
float3 SphericalFibonacci(uint index, uint numSamples, float2 randomOffset)
{
    float phi = 2.0f * DDGI_PI * frac(float(index) * (DDGI_GOLDEN_RATIO - 1.0f) + randomOffset.x);
    float cosTheta = 1.0f - (2.0f * float(index) + 1.0f) / float(numSamples);
    float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
    return float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);
}

// -----------------------------------------------------------------------------
// Probe Grid Coordinate Conversions
// -----------------------------------------------------------------------------
uint3 ProbeIndexToCoord(uint probeIndex)
{
    uint3 coord;
    coord.x = probeIndex % g_DDGIProbeCount.x;
    coord.y = (probeIndex / g_DDGIProbeCount.x) % g_DDGIProbeCount.y;
    coord.z = probeIndex / (g_DDGIProbeCount.x * g_DDGIProbeCount.y);
    return coord;
}

uint ProbeCoordToIndex(uint3 coord)
{
    return coord.x + coord.y * g_DDGIProbeCount.x + coord.z * (g_DDGIProbeCount.x * g_DDGIProbeCount.y);
}

float3 GetProbeWorldPosition(uint3 coord)
{
    return g_DDGIGridOrigin.xyz + float3(coord) * g_DDGIGridSpacing.xyz;
}

float3 GetProbeWorldPositionByIndex(uint probeIndex)
{
    return GetProbeWorldPosition(ProbeIndexToCoord(probeIndex));
}

// -----------------------------------------------------------------------------
// Probe Atlas Texel Coordinate Mapping
// -----------------------------------------------------------------------------
float2 GetProbeAtlasUV(uint probeIndex, float2 octahedralUV, uint probeSizeWithBorder, uint2 atlasDimensions)
{
    uint probesPerRow = max(1u, uint(g_DDGIRandomRotation.z));
    uint probeX = probeIndex % probesPerRow;
    uint probeY = probeIndex / probesPerRow;

    // Interior probe texels are (probeSize - 2), plus 1 border texel on each edge
    uint interiorSize = probeSizeWithBorder - 2u;
    float2 probeCornerTexel = float2(probeX * probeSizeWithBorder, probeY * probeSizeWithBorder);
    float2 texelCoord = probeCornerTexel + 1.0f + octahedralUV * float(interiorSize - 1u);

    return (texelCoord + 0.5f) / float2(atlasDimensions);
}

// -----------------------------------------------------------------------------
// Chebyshev Visibility / Leak Prevention Test
// Computes probability of unoccluded visibility between sample point and probe
// -----------------------------------------------------------------------------
float EvaluateChebyshevWeight(float distanceToProbe, float meanDistance, float meanVariance)
{
    if (distanceToProbe <= meanDistance)
    {
        return 1.0f; // Directly visible
    }

    float variance = max(0.0001f, meanVariance - meanDistance * meanDistance);
    float diff = distanceToProbe - meanDistance;
    float chebyshev = variance / (variance + diff * diff);

    // Apply Chebyshev exponent to aggressively cut off light leaking through thin walls
    return pow(max(0.0f, chebyshev), 3.0f);
}

// -----------------------------------------------------------------------------
// Evaluate DDGI Indirect Diffuse Irradiance
// -----------------------------------------------------------------------------
float3 EvaluateDDGI(
    float3 worldPos,
    float3 worldNormal,
    float3 viewDir,
    Texture2D g_IrradianceAtlas,
    Texture2D g_DepthAtlas,
    SamplerState g_LinearSampler
)
{
    // Apply normal bias and view bias to push sample point away from surface and avoid self-shadowing
    float3 biasedWorldPos = worldPos + worldNormal * g_DDGIProbeParams.y + (-viewDir) * g_DDGIProbeParams.z;

    // Compute base grid cell coordinate
    float3 gridPos = (biasedWorldPos - g_DDGIGridOrigin.xyz) / g_DDGIGridSpacing.xyz;
    int3 baseCoord = int3(floor(gridPos));
    float3 alpha = frac(gridPos);

    float3 accumulatedIrradiance = 0.0f;
    float accumulatedWeight = 0.0001f;

    // Trilinear blend over the 8 surrounding probes of the grid cell
    for (int i = 0; i < 8; ++i)
    {
        int3 offset = int3((i >> 0) & 1, (i >> 1) & 1, (i >> 2) & 1);
        int3 probeCoord = baseCoord + offset;

        // Clamp to volume boundary
        if (any(probeCoord < 0) || any(probeCoord >= int3(g_DDGIProbeCount.xyz)))
        {
            continue;
        }

        uint probeIndex = ProbeCoordToIndex(uint3(probeCoord));
        float3 probeWorldPos = GetProbeWorldPosition(uint3(probeCoord));

        // Vector from probe to biased sample position
        float3 probeToPoint = biasedWorldPos - probeWorldPos;
        float distanceToPoint = length(probeToPoint);
        float3 dirToPoint = probeToPoint / max(distanceToPoint, 1e-4f);

        // 1. Trilinear Weight
        float3 trilinear = lerp(1.0f - alpha, alpha, float3(offset));
        float trilinearWeight = trilinear.x * trilinear.y * trilinear.z;

        // 2. Normal / Cosine Weight (smooth backface falloff)
        float NdotD = dot(worldNormal, -dirToPoint);
        float normalWeight = saturate(NdotD * 0.5f + 0.5f);
        normalWeight = normalWeight * normalWeight;

        // 3. Chebyshev Visibility Weight (Wall leak prevention)
        float2 depthOctUV = OctEncode(-dirToPoint);
        float2 depthAtlasUV = GetProbeAtlasUV(probeIndex, depthOctUV, g_DDGIRayParams.z, g_DDGITextureDimensions.zw);
        float2 moments = g_DepthAtlas.SampleLevel(g_LinearSampler, depthAtlasUV, 0).rg;
        float visibilityWeight = EvaluateChebyshevWeight(distanceToPoint, moments.x, moments.y);

        float weight = trilinearWeight * normalWeight * visibilityWeight;
        if (weight > 1e-5f)
        {
            // Sample probe irradiance in surface normal direction
            float2 irradianceOctUV = OctEncode(worldNormal);
            float2 irradianceAtlasUV = GetProbeAtlasUV(probeIndex, irradianceOctUV, g_DDGIRayParams.y, g_DDGITextureDimensions.xy);
            float3 probeIrradiance = g_IrradianceAtlas.SampleLevel(g_LinearSampler, irradianceAtlasUV, 0).rgb;

            accumulatedIrradiance += probeIrradiance * weight;
            accumulatedWeight += weight;
        }
    }

    float3 finalIrradiance = (accumulatedIrradiance / accumulatedWeight) * g_DDGIProbeParams.w * g_DDGIGridSpacing.w;
    return max(0.0f, finalIrradiance);
}

#endif // DDGI_COMMON_HLSLI
