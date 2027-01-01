// GPU-Driven Virtual Shadow Map (VSM) Page Marking Compute Shader
// Marks covered virtual pages across all clipmap levels in parallel using InterlockedOr,
// eliminating the CPU O(Casters * Levels * Pages) loop for open-world scenes (2,000+ props).

cbuffer VSMPageMarkCB : register(b0)
{
    row_major float4x4 ClipmapViewProj[8];
    uint PagesPerAxis;
    uint ClipmapLevels;
    uint CasterCount;
    uint Padding0;
};

StructuredBuffer<float4> g_CasterBounds : register(t0); // xyz = worldCenter, w = worldRadius
RWStructuredBuffer<uint> g_PageMarkFlags : register(u0); // 1 uint per virtual page [level][y][x]

[numthreads(64, 1, 1)]
void main(uint3 dispatchThreadID : SV_DispatchThreadID)
{
    uint casterIdx = dispatchThreadID.x;
    if (casterIdx >= CasterCount)
        return;

    float4 b = g_CasterBounds[casterIdx];
    float3 bMin = b.xyz - b.w;
    float3 bMax = b.xyz + b.w;
    uint pagesPerLevel = PagesPerAxis * PagesPerAxis;

    [loop]
    for (uint level = 0; level < ClipmapLevels && level < 8; ++level)
    {
        float2 uvMin = float2(1.0f, 1.0f);
        float2 uvMax = float2(0.0f, 0.0f);

        [unroll]
        for (uint i = 0; i < 8; ++i)
        {
            float3 corner = float3(
                (i & 1) ? bMax.x : bMin.x,
                (i & 2) ? bMax.y : bMin.y,
                (i & 4) ? bMax.z : bMin.z
            );
            float4 p = mul(ClipmapViewProj[level], float4(corner, 1.0f));
            if (abs(p.w) < 1e-6f) continue;
            float3 ndc = p.xyz / p.w;
            float2 uv = float2(ndc.x * 0.5f + 0.5f, -ndc.y * 0.5f + 0.5f);
            uvMin = min(uvMin, uv);
            uvMax = max(uvMax, uv);
        }

        if (uvMax.x < 0.0f || uvMin.x > 1.0f || uvMax.y < 0.0f || uvMin.y > 1.0f)
            continue;

        uint maxIdx = PagesPerAxis - 1;
        uint minX = (uint)clamp(floor(uvMin.x * PagesPerAxis), 0.0f, (float)maxIdx);
        uint maxX = (uint)clamp(floor(uvMax.x * PagesPerAxis), 0.0f, (float)maxIdx);
        uint minY = (uint)clamp(floor(uvMin.y * PagesPerAxis), 0.0f, (float)maxIdx);
        uint maxY = (uint)clamp(floor(uvMax.y * PagesPerAxis), 0.0f, (float)maxIdx);

        uint spanX = maxX - minX + 1;
        uint spanY = maxY - minY + 1;
        if (spanX * spanY > 1024u)
            continue;

        uint levelOffset = level * pagesPerLevel;
        for (uint y = minY; y <= maxY; ++y)
        {
            uint rowOffset = levelOffset + y * PagesPerAxis;
            for (uint x = minX; x <= maxX; ++x)
            {
                InterlockedOr(g_PageMarkFlags[rowOffset + x], 1u);
            }
        }
    }
}
