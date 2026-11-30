// ==============================================================================
// Engivix Engine - Hierarchical Z (Hi-Z) Depth Pyramid Generation Compute Shader
// Conservative downsampling for GPU-driven occlusion culling
// ==============================================================================

cbuffer HiZConstants : register(b0)
{
    float4 SourceSize; // xy = width, height; zw = 1/width, 1/height
    float4 DestSize;   // xy = width, height; zw = 1/width, 1/height
    uint IsFirstMip;
    uint MipLevel;
    uint IsReversedZ;
    uint Pad1;
};

Texture2D<float> SourceDepth : register(t0);
SamplerState PointClampSampler : register(s0);
RWTexture2D<float> DestDepth : register(u0);

[numthreads(8, 8, 1)]
void HiZDownsampleCS(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= (uint)DestSize.x || DTid.y >= (uint)DestSize.y)
        return;

    // Conservative depth reduction:
    // Standard Depth (0.0=near, 1.0=far): maximum depth in 2x2 tile
    // Reversed-Z Depth (1.0=near, 0.0=far): minimum depth in 2x2 tile
    uint2 maxCoord = (uint2)max(int2(0, 0), int2((int)SourceSize.x - 1, (int)SourceSize.y - 1));
    uint2 srcCoord;
    uint2 stepSize = uint2(1, 1);
    if (IsFirstMip != 0)
    {
        float2 scale = SourceSize.xy / DestSize.xy;
        srcCoord = (uint2)floor(float2(DTid.xy) * scale);
        stepSize = max(uint2(1, 1), (uint2)round(scale * 0.5f));
    }
    else
    {
        srcCoord = DTid.xy * 2;
    }

    uint2 c0 = min(srcCoord + uint2(0, 0), maxCoord);
    uint2 c1 = min(srcCoord + uint2(stepSize.x, 0), maxCoord);
    uint2 c2 = min(srcCoord + uint2(0, stepSize.y), maxCoord);
    uint2 c3 = min(srcCoord + stepSize, maxCoord);

    float d0 = SourceDepth.Load(int3(c0, 0)).r;
    float d1 = SourceDepth.Load(int3(c1, 0)).r;
    float d2 = SourceDepth.Load(int3(c2, 0)).r;
    float d3 = SourceDepth.Load(int3(c3, 0)).r;

    float resultDepth;
    if (IsReversedZ != 0)
    {
        resultDepth = min(min(d0, d1), min(d2, d3));
        if (SourceSize.x > (DestSize.x * 2.0f))
        {
            uint2 c4 = min(srcCoord + uint2(2, 0), maxCoord);
            uint2 c5 = min(srcCoord + uint2(2, 1), maxCoord);
            resultDepth = min(resultDepth, min(SourceDepth.Load(int3(c4, 0)).r, SourceDepth.Load(int3(c5, 0)).r));
        }
        if (SourceSize.y > (DestSize.y * 2.0f))
        {
            uint2 c6 = min(srcCoord + uint2(0, 2), maxCoord);
            uint2 c7 = min(srcCoord + uint2(1, 2), maxCoord);
            resultDepth = min(resultDepth, min(SourceDepth.Load(int3(c6, 0)).r, SourceDepth.Load(int3(c7, 0)).r));
        }
    }
    else
    {
        resultDepth = max(max(d0, d1), max(d2, d3));
        if (SourceSize.x > (DestSize.x * 2.0f))
        {
            uint2 c4 = min(srcCoord + uint2(2, 0), maxCoord);
            uint2 c5 = min(srcCoord + uint2(2, 1), maxCoord);
            resultDepth = max(resultDepth, max(SourceDepth.Load(int3(c4, 0)).r, SourceDepth.Load(int3(c5, 0)).r));
        }
        if (SourceSize.y > (DestSize.y * 2.0f))
        {
            uint2 c6 = min(srcCoord + uint2(0, 2), maxCoord);
            uint2 c7 = min(srcCoord + uint2(1, 2), maxCoord);
            resultDepth = max(resultDepth, max(SourceDepth.Load(int3(c6, 0)).r, SourceDepth.Load(int3(c7, 0)).r));
        }
    }

    DestDepth[DTid.xy] = resultDepth;
}
