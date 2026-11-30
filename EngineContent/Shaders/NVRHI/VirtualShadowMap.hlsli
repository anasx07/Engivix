#ifndef VIRTUAL_SHADOW_MAP_HLSLI
#define VIRTUAL_SHADOW_MAP_HLSLI

// -----------------------------------------------------------------------------
// Virtual Shadow Map (VSM) Shader Structures & Projection
// Hierarchical Depth Page Caching (UE5 Nanite/Lumen Model)
// -----------------------------------------------------------------------------

struct VSMPageTableEntry
{
    uint PhysicalPageID_Flags; // Lower 16-bit: PhysID (0xFFFF=unallocated), Upper 16-bit: Flags & Age
};

// VSM Constant Buffer
cbuffer VSMConstants : register(b3)
{
    row_major float4x4 g_VSMClipmapMatrices[8];
    float4             g_VSMClipmapOriginsAndExtents[8]; // xy = origin min, z = extent, w = texelSize
    float4             g_VSMVirtualParams;               // x: VirtualRes, y: PageSize, z: PagesPerAxis, w: ClipmapLevels
    float4             g_VSMPhysicalParams;              // x: PhysicalRes, y: PhysicalPagesAxis, z: InvPhysicalRes, w: PhysicalPageCount
    float4             g_VSMShadowParams;                // x: DepthBias, y: SlopeBias, z: FilterRadius, w: Enabled
};

// -----------------------------------------------------------------------------
// Sample Single VSM Clipmap Page
// -----------------------------------------------------------------------------
float SampleVSMClipmapLevel(
    float3 worldPos,
    float3 normal,
    uint level,
    StructuredBuffer<VSMPageTableEntry> pageTable,
    Texture2D physicalAtlas,
    SamplerComparisonState shadowSampler,
    out bool outAllocated
)
{
    outAllocated = false;
    if (level >= (uint)g_VSMVirtualParams.w) return 1.0f;

    float normalBias = g_VSMShadowParams.y * (1.0f + float(level) * 0.5f);
    float3 biasedPos = worldPos + normal * normalBias;

    float4 lightSpacePos = mul(float4(biasedPos, 1.0f), g_VSMClipmapMatrices[level]);
    float3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

    float2 uv = float2(projCoords.x * 0.5f + 0.5f, -projCoords.y * 0.5f + 0.5f);
    float currentDepth = projCoords.z - g_VSMShadowParams.x;

    if (uv.x < 0.001f || uv.x > 0.999f || uv.y < 0.001f || uv.y > 0.999f || projCoords.z > 1.0f || projCoords.z < 0.0f)
    {
        return 1.0f;
    }

    uint pagesPerAxis = (uint)g_VSMVirtualParams.z;
    uint2 virtualPageCoord = uint2(clamp(uv * float(pagesPerAxis), 0.0f, float(pagesPerAxis - 1)));

    uint pageTableIndex = (level * pagesPerAxis * pagesPerAxis) + (virtualPageCoord.y * pagesPerAxis) + virtualPageCoord.x;
    uint entryData = pageTable[pageTableIndex].PhysicalPageID_Flags;
    uint physPageID = entryData & 0xFFFF;

    // Check if page is allocated
    if (physPageID == 0xFFFF)
    {
        return 1.0f; // Page not resident
    }

    outAllocated = true;

    // Map to physical atlas texels
    uint physPagesAxis = (uint)g_VSMPhysicalParams.y;
    float pageSize = g_VSMVirtualParams.y;
    float invPhysicalRes = g_VSMPhysicalParams.z;

    uint2 physPageOrigin = uint2(physPageID % physPagesAxis, physPageID / physPagesAxis) * (uint)pageSize;
    float2 pageFraction = frac(uv * float(pagesPerAxis));
    float2 physicalTexel = (float2(physPageOrigin) + pageFraction * pageSize) * invPhysicalRes;

    // 3x3 Percentage-Closer Filtering (PCF) in physical atlas
    float shadow = 0.0f;
    float texelSize = invPhysicalRes;

    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float2 offset = float2(x, y) * texelSize * g_VSMShadowParams.z;
            shadow += physicalAtlas.SampleCmpLevelZero(
                shadowSampler,
                physicalTexel + offset,
                currentDepth
            );
        }
    }

    return shadow / 9.0f;
}

// -----------------------------------------------------------------------------
// Main Hierarchical VSM Evaluation with Level Blending (Zero Cascade Seams)
// -----------------------------------------------------------------------------
float CalculateVirtualShadow(
    float3 worldPos,
    float3 normal,
    float viewDist,
    StructuredBuffer<VSMPageTableEntry> pageTable,
    Texture2D physicalAtlas,
    SamplerComparisonState shadowSampler
)
{
    if (g_VSMShadowParams.w < 0.5f) return 1.0f;

    // Select base clipmap level based on distance
    float levelFloat = clamp(log2(max(viewDist * 0.0625f, 1.0f)), 0.0f, g_VSMVirtualParams.w - 1.0f);
    uint level0 = (uint)floor(levelFloat);
    uint level1 = min(level0 + 1, (uint)g_VSMVirtualParams.w - 1);
    float blendFactor = frac(levelFloat);

    bool alloc0 = false;
    float shadow0 = SampleVSMClipmapLevel(worldPos, normal, level0, pageTable, physicalAtlas, shadowSampler, alloc0);

    // If level 0 page was not allocated, fall back to level 1 immediately (hierarchical fallback)
    if (!alloc0)
    {
        bool alloc1 = false;
        return SampleVSMClipmapLevel(worldPos, normal, level1, pageTable, physicalAtlas, shadowSampler, alloc1);
    }

    // If close to transition boundary, blend with next coarser level for zero seam transition
    if (blendFactor > 0.7f && level0 != level1)
    {
        bool alloc1 = false;
        float shadow1 = SampleVSMClipmapLevel(worldPos, normal, level1, pageTable, physicalAtlas, shadowSampler, alloc1);
        if (alloc1)
        {
            float weight = (blendFactor - 0.7f) / 0.3f;
            return lerp(shadow0, shadow1, weight);
        }
    }

    return shadow0;
}

#endif // VIRTUAL_SHADOW_MAP_HLSLI
