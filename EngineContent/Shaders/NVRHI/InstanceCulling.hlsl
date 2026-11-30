// ==============================================================================
// Engivix Engine - GPU-Driven Instance Culling Compute Shader
// Frustum Culling + Hierarchical Z (Hi-Z) Depth Occlusion Culling
// Generates DrawIndexedIndirectArguments with zero CPU overhead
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

cbuffer CullingConstants : register(b0)
{
    float4 FrustumPlanes[6]; // ax + by + cz + d = 0, normalized
    row_major float4x4 ViewProj;
    row_major float4x4 PrevViewProj;
    float4 ViewportSize;     // xy = width, height; zw = 1/width, 1/height
    uint TotalInstances;
    uint HiZEnabled;
    uint HiZMipLevels;
    uint FrustumCullingEnabled;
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
RWStructuredBuffer<uint> CompactedDrawArgs : register(u1);
RWStructuredBuffer<uint> DrawCountBuffer : register(u2); // [0] = visible, [1] = frustum culled, [2] = hiz culled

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
void InstanceCullingCS(uint3 DTid : SV_DispatchThreadID)
{
    uint instanceIdx = DTid.x;
    if (instanceIdx >= TotalInstances)
        return;

    GPUDrivenInstance inst = Instances[instanceIdx];

    bool visible = true;
    bool culledByFrustum = false;
    bool culledByHiZ = false;

    // Extract world-space center and radius for bounding sphere
    float3 worldCenter = mul(float4(inst.BoundingCenterRadius.xyz, 1.0f), inst.ModelMatrix).xyz;
    float scaleX = length(inst.ModelMatrix[0].xyz);
    float scaleY = length(inst.ModelMatrix[1].xyz);
    float scaleZ = length(inst.ModelMatrix[2].xyz);
    float maxScale = max(scaleX, max(scaleY, scaleZ));
    float worldRadius = inst.BoundingCenterRadius.w * maxScale * 1.15f;

    // -------------------------------------------------------------
    // Pass 1: Frustum Culling
    // -------------------------------------------------------------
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

    // -------------------------------------------------------------
    // Pass 2: Hi-Z Occlusion Culling
    // -------------------------------------------------------------
    if (visible && HiZEnabled != 0 && HiZMipLevels > 0)
    {
        // 8 corners of local AABB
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
        bool anyOutsidePrevScreen = false;
        float2 minUV = float2(1.0f, 1.0f);
        float2 maxUV = float2(0.0f, 0.0f);
        float minZ = 1.0f;
        float maxZ = 0.0f;

        [unroll]
        for (int c = 0; c < 8; ++c)
        {
            float4 worldPos = mul(float4(localCorners[c], 1.0f), inst.ModelMatrix);
            // Project using PrevViewProj because the Hi-Z pyramid was generated in the previous frame
            float4 clipPos = mul(worldPos, PrevViewProj);

            if (clipPos.w <= 0.001f)
            {
                anyBehindCamera = true;
                break;
            }

            float3 ndc = clipPos.xyz / clipPos.w;
            float2 uv;
            uv.x = ndc.x * 0.5f + 0.5f;
            uv.y = -ndc.y * 0.5f + 0.5f; // DirectX / Vulkan UV origin (top-left)

            if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f)
            {
                anyOutsidePrevScreen = true;
            }

            minUV = min(minUV, uv);
            maxUV = max(maxUV, uv);
            minZ = min(minZ, ndc.z);
            maxZ = max(maxZ, ndc.z);
        }

        // Only cull if fully on screen in the previous frame and in front of near plane
        if (!anyBehindCamera && !anyOutsidePrevScreen)
        {
            minUV = saturate(minUV);
            maxUV = saturate(maxUV);
            minZ = saturate(minZ);
            maxZ = saturate(maxZ);

            float2 sizeInPixels = (maxUV - minUV) * ViewportSize.xy;
            float maxDim = max(sizeInPixels.x, sizeInPixels.y);

            // Select mip level such that footprint is small (roughly 2x2 texels)
            int targetMip = (int)clamp(floor(log2(max(1.0f, maxDim))), 0.0f, (float)(HiZMipLevels - 1));

            // Conservative 4-tap footprint query
            float z0 = SampleHiZDepth(float2(minUV.x, minUV.y), targetMip);
            float z1 = SampleHiZDepth(float2(maxUV.x, minUV.y), targetMip);
            float z2 = SampleHiZDepth(float2(minUV.x, maxUV.y), targetMip);
            float z3 = SampleHiZDepth(float2(maxUV.x, maxUV.y), targetMip);

            bool isReversedZ = (FrustumCullingEnabled & 2u) != 0u;
            if (isReversedZ)
            {
                float minOccluderDepth = min(min(z0, z1), min(z2, z3));
                // In Reversed-Z: sky is 0.0f. If occluder is geometry (> 0.001f) and object's nearest point is behind occluder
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
    }

    // -------------------------------------------------------------
    // Output Draw Indexed Indirect Arguments & Batch Compaction
    // -------------------------------------------------------------
    if (visible)
    {
        // 1. Increment visible instance count for this batch and get local slot
        uint localSlot = 0;
        InterlockedAdd(IndirectDrawArgs[inst.BatchID].InstanceCount, 1u, localSlot);

        // 2. Record real instanceIdx in CompactedDrawArgs at batch start offset + local slot
        CompactedDrawArgs[inst.BatchStartOffset + localSlot] = instanceIdx;

        // 3. Stats counter (Total Visible)
        InterlockedAdd(DrawCountBuffer[0], 1u);
    }
    else
    {
        if (culledByFrustum)
        {
            InterlockedAdd(DrawCountBuffer[1], 1u);
        }
        else if (culledByHiZ)
        {
            InterlockedAdd(DrawCountBuffer[2], 1u);
        }
    }
}
