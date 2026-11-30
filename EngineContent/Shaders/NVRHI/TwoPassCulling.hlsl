// ==============================================================================
// Engivix Engine - GPU Two-Pass Occlusion Culling (Nanite-Style Model)
// Pass 1 (Early): Tests bounding boxes against Previous Frame Hi-Z with PrevViewProj
// Pass 2 (Late):  Tests remaining boxes against Current Frame Hi-Z with ViewProj
// Generates DrawIndexedIndirectArguments & DrawCountBuffer for ExecuteIndirect
// ==============================================================================

struct GPUDrivenInstance
{
    row_major float4x4 ModelMatrix;
    row_major float4x4 InvModelMatrix;
    row_major float4x4 PrevModelMatrix;
    float4 BoundingCenterRadius; // xyz = center, w = radius
    float4 BoundingBoxMin;       // xyz = local AABB min, w = padding
    float4 BoundingBoxMax;       // xyz = local AABB max, w = padding
    uint IndexCount;
    uint StartIndexLocation;
    int BaseVertexLocation;
    uint MaterialID;
    uint BatchID;
    uint BatchStartOffset;
    uint Flags;
    uint Pad0;
};

struct DrawIndexedIndirectArguments
{
    uint IndexCount;
    uint InstanceCount;
    uint StartIndexLocation;
    int BaseVertexLocation;
    uint StartInstanceLocation;
};

cbuffer TwoPassCullConstants : register(b0)
{
    float4 FrustumPlanes[6]; // Normalized planes (ax + by + cz + d = 0)
    row_major float4x4 ViewProj;
    row_major float4x4 PrevViewProj;
    float4 CameraPosition;   // xyz = pos, w = LODDistanceBias
    float4 ViewportSize;     // xy = width, height; zw = 1/width, 1/height
    uint TotalItems;
    uint CullPhase;          // 0 = Pass 1 (Early), 1 = Pass 2 (Late)
    uint HiZMipLevels;
    uint IsReversedZ;
    uint FrustumCullingEnabled;
    uint HiZCullingEnabled;
    uint Pad0;
    uint Pad1;
};

StructuredBuffer<GPUDrivenInstance> Instances : register(t0);
Texture2D<float> HiZMip0 : register(t1);
Texture2D<float> HiZMip1 : register(t2);
Texture2D<float> HiZMip2 : register(t3);
Texture2D<float> HiZMip3 : register(t4);
Texture2D<float> HiZMip4 : register(t5);
Texture2D<float> HiZMip5 : register(t6);
Texture2D<float> HiZMip6 : register(t7);
Texture2D<float> HiZMip7 : register(t8);

SamplerState HiZSampler : register(s0);

RWStructuredBuffer<DrawIndexedIndirectArguments> IndirectDrawArgs : register(u0);
RWStructuredBuffer<uint> VisibilityMask : register(u1);      // 0 = culled, 1 = pass 1, 2 = pass 2
RWStructuredBuffer<uint> DrawCountBuffer : register(u2);    // [0]=DrawCount, [1]=FrustumCulled, [2]=HiZCulled, [3]=Pass1Count, [4]=Pass2Count

float SampleHiZDepth(float2 uv, int mip)
{
    switch (clamp(mip, 0, 7))
    {
        case 0: return HiZMip0.SampleLevel(HiZSampler, uv, 0).r;
        case 1: return HiZMip1.SampleLevel(HiZSampler, uv, 0).r;
        case 2: return HiZMip2.SampleLevel(HiZSampler, uv, 0).r;
        case 3: return HiZMip3.SampleLevel(HiZSampler, uv, 0).r;
        case 4: return HiZMip4.SampleLevel(HiZSampler, uv, 0).r;
        case 5: return HiZMip5.SampleLevel(HiZSampler, uv, 0).r;
        case 6: return HiZMip6.SampleLevel(HiZSampler, uv, 0).r;
        default: return HiZMip7.SampleLevel(HiZSampler, uv, 0).r;
    }
}

[numthreads(64, 1, 1)]
void TwoPassCullCS(uint3 DTid : SV_DispatchThreadID)
{
    uint instanceIdx = DTid.x;
    if (instanceIdx >= TotalItems)
        return;

    // In Pass 2 (Late Pass): Skip if already drawn in Pass 1
    if (CullPhase == 1)
    {
        if (VisibilityMask[instanceIdx] == 1)
            return;
    }

    GPUDrivenInstance inst = Instances[instanceIdx];

    // Compute world-space center and radius
    float3 worldCenter = mul(float4(inst.BoundingCenterRadius.xyz, 1.0f), inst.ModelMatrix).xyz;
    float scaleX = length(inst.ModelMatrix[0].xyz);
    float scaleY = length(inst.ModelMatrix[1].xyz);
    float scaleZ = length(inst.ModelMatrix[2].xyz);
    float maxScale = max(scaleX, max(scaleY, scaleZ));
    float worldRadius = inst.BoundingCenterRadius.w * maxScale * 1.15f;

    bool visible = true;
    bool culledByFrustum = false;
    bool culledByHiZ = false;

    // -----------------------------------------------------------------
    // Frustum Culling against 6 normalized planes
    // -----------------------------------------------------------------
    if (FrustumCullingEnabled != 0)
    {
        [unroll]
        for (int p = 0; p < 6; ++p)
        {
            float dist = dot(FrustumPlanes[p].xyz, worldCenter) + FrustumPlanes[p].w;
            if (dist < -worldRadius)
            {
                visible = false;
                culledByFrustum = true;
                break;
            }
        }
    }

    // -----------------------------------------------------------------
    // Hi-Z Occlusion Culling
    // Pass 1: Uses PrevViewProj and Previous Frame Hi-Z
    // Pass 2: Uses ViewProj and Current Frame Hi-Z
    // -----------------------------------------------------------------
    if (visible && HiZCullingEnabled != 0 && HiZMipLevels > 0)
    {
        row_major float4x4 activeMatrix = (CullPhase == 0) ? PrevViewProj : ViewProj;

        float3 bMin = inst.BoundingBoxMin.xyz;
        float3 bMax = inst.BoundingBoxMax.xyz;

        float3 localCorners[8] = {
            float3(bMin.x, bMin.y, bMin.z),
            float3(bMax.x, bMin.y, bMin.z),
            float3(bMin.x, bMax.y, bMin.z),
            float3(bMax.x, bMax.y, bMin.z),
            float3(bMin.x, bMin.y, bMax.z),
            float3(bMax.x, bMin.y, bMax.z),
            float3(bMin.x, bMax.y, bMax.z),
            float3(bMax.x, bMax.y, bMax.z)
        };

        bool anyBehindCamera = false;
        bool anyOutsideScreen = false;
        float2 minUV = float2(1.0f, 1.0f);
        float2 maxUV = float2(0.0f, 0.0f);
        float minZ = 1.0f;
        float maxZ = 0.0f;

        [unroll]
        for (int c = 0; c < 8; ++c)
        {
            float4 worldPos = mul(float4(localCorners[c], 1.0f), inst.ModelMatrix);
            float4 clipPos = mul(worldPos, activeMatrix);

            if (clipPos.w <= 0.001f)
            {
                anyBehindCamera = true;
                break;
            }

            float3 ndc = clipPos.xyz / clipPos.w;
            float2 uv;
            uv.x = ndc.x * 0.5f + 0.5f;
            uv.y = -ndc.y * 0.5f + 0.5f;

            if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f)
            {
                anyOutsideScreen = true;
            }

            minUV = min(minUV, uv);
            maxUV = max(maxUV, uv);
            minZ = min(minZ, ndc.z);
            maxZ = max(maxZ, ndc.z);
        }

        // Only cull if fully on screen and in front of near plane
        if (!anyBehindCamera && !anyOutsideScreen)
        {
            minUV = saturate(minUV);
            maxUV = saturate(maxUV);
            minZ = saturate(minZ);
            maxZ = saturate(maxZ);

            float2 sizeInPixels = (maxUV - minUV) * ViewportSize.xy;
            float maxDim = max(sizeInPixels.x, sizeInPixels.y);

            // Select mip level such that footprint is roughly 2x2 texels
            int targetMip = (int)clamp(floor(log2(max(1.0f, maxDim))), 0.0f, (float)(HiZMipLevels - 1));

            // Conservative 4-tap footprint query
            float z0 = SampleHiZDepth(float2(minUV.x, minUV.y), targetMip);
            float z1 = SampleHiZDepth(float2(maxUV.x, minUV.y), targetMip);
            float z2 = SampleHiZDepth(float2(minUV.x, maxUV.y), targetMip);
            float z3 = SampleHiZDepth(float2(maxUV.x, maxUV.y), targetMip);

            if (IsReversedZ != 0)
            {
                float minOccluderDepth = min(min(z0, z1), min(z2, z3));
                if (minOccluderDepth > 0.001f && minOccluderDepth < 0.999f && maxZ < (minOccluderDepth - 0.005f))
                {
                    visible = false;
                    culledByHiZ = true;
                }
            }
            else
            {
                float maxOccluderDepth = max(max(z0, z1), max(z2, z3));
                if (maxOccluderDepth > 0.001f && maxOccluderDepth < 0.999f && minZ > (maxOccluderDepth + 0.005f))
                {
                    visible = false;
                    culledByHiZ = true;
                }
            }
        }
        else if (CullPhase == 0 && (anyBehindCamera || anyOutsideScreen))
        {
            // In Pass 1 (Early Pass), if an object was behind camera or off-screen in the previous frame,
            // we do NOT draw it in Pass 1; instead we leave it for Pass 2 to test against the current frame!
            visible = false;
        }
    }

    // -----------------------------------------------------------------
    // Emission of Indirect Draw Command
    // -----------------------------------------------------------------
    if (visible)
    {
        uint drawIndex;
        InterlockedAdd(DrawCountBuffer[0], 1, drawIndex);

        DrawIndexedIndirectArguments args;
        args.IndexCount = inst.IndexCount;
        args.InstanceCount = 1;
        args.StartIndexLocation = inst.StartIndexLocation;
        args.BaseVertexLocation = inst.BaseVertexLocation;
        args.StartInstanceLocation = instanceIdx;

        IndirectDrawArgs[drawIndex] = args;

        if (CullPhase == 0)
        {
            VisibilityMask[instanceIdx] = 1; // Drawn in Pass 1
            InterlockedAdd(DrawCountBuffer[3], 1);
        }
        else
        {
            VisibilityMask[instanceIdx] = 2; // Drawn in Pass 2
            InterlockedAdd(DrawCountBuffer[4], 1);
        }
    }
    else
    {
        if (CullPhase == 0)
        {
            VisibilityMask[instanceIdx] = 0; // Not drawn in Pass 1
        }

        if (culledByFrustum)
        {
            InterlockedAdd(DrawCountBuffer[1], 1);
        }
        else if (culledByHiZ)
        {
            InterlockedAdd(DrawCountBuffer[2], 1);
        }
    }
}
