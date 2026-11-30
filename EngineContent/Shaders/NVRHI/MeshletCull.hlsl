// ==============================================================================
// Engivix Engine - GPU-Driven Meshlet & Cluster LOD Culling Compute Shader
// Nanite-Style Hierarchical Cluster Processing:
// 1. Distance-based Continuous Cluster LOD Selection
// 2. Frustum Culling against 6 Normalized Planes
// 3. Cluster Normal Cone Backface Culling (dot(viewDir, coneAxis) < cutoff)
// 4. Hierarchical Z (Hi-Z) Depth Occlusion Culling
// Generates DrawIndexedIndirectArguments with Zero CPU Overhead
// ==============================================================================

struct GPUMeshlet
{
    float4 BoundingCenterRadius; // xyz = center, w = radius
    float4 BoundingBoxMin;       // xyz = min, w = LODError
    float4 BoundingBoxMax;       // xyz = max, w = (float)LODLevel
    float4 ConeApexAndCutoff;    // xyz = apex, w = cone cutoff (-sin(max_angle))
    float4 ConeAxis;             // xyz = axis, w = padding
    uint VertexOffset;
    uint VertexCount;
    uint TriangleOffset;
    uint TriangleCount;
    uint InstanceID;
    uint MaterialID;
    float MinDistance;
    float MaxDistance;
};

struct DrawIndexedIndirectArguments
{
    uint IndexCount;
    uint InstanceCount;
    uint StartIndexLocation;
    int BaseVertexLocation;
    uint StartInstanceLocation;
};

cbuffer MeshletCullingConstants : register(b0)
{
    float4 FrustumPlanes[6]; // ax + by + cz + d = 0, normalized
    row_major float4x4 ViewProj;
    row_major float4x4 PrevViewProj;
    row_major float4x4 ModelMatrix;
    float4 CameraPosition;   // xyz = pos, w = LODDistanceBias
    float4 ViewportSize;     // xy = width, height; zw = 1/width, 1/height
    uint TotalMeshlets;
    uint FrustumCullingEnabled;
    uint ConeCullingEnabled;
    uint HiZCullingEnabled;
    uint DistanceLODEnabled;
    uint HiZMipLevels;
    float MaxDrawDistance;
    float IsReversedZ;
};

StructuredBuffer<GPUMeshlet> Meshlets : register(t0);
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
RWStructuredBuffer<uint> CompactedMeshlets : register(u1);
RWStructuredBuffer<uint> MeshletStatsBuffer : register(u2); // [0] = visible, [1] = frustum, [2] = cone, [3] = lod, [4] = hiz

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
void MeshletCullCS(uint3 DTid : SV_DispatchThreadID)
{
    uint meshletIdx = DTid.x;
    if (meshletIdx >= TotalMeshlets)
        return;

    GPUMeshlet m = Meshlets[meshletIdx];

    bool visible = true;
    bool culledByFrustum = false;
    bool culledByCone = false;
    bool culledByLOD = false;
    bool culledByHiZ = false;

    // Transform bounding center & radius to world space
    float3 worldCenter = mul(float4(m.BoundingCenterRadius.xyz, 1.0f), ModelMatrix).xyz;
    float scaleX = length(ModelMatrix[0].xyz);
    float scaleY = length(ModelMatrix[1].xyz);
    float scaleZ = length(ModelMatrix[2].xyz);
    float maxScale = max(scaleX, max(scaleY, scaleZ));
    float worldRadius = m.BoundingCenterRadius.w * maxScale;

    // Distance to camera
    float camDist = length(worldCenter - CameraPosition.xyz);

    // -------------------------------------------------------------
    // Stage 1: Distance & Continuous Cluster LOD Selection
    // -------------------------------------------------------------
    if (camDist > MaxDrawDistance)
    {
        visible = false;
        culledByLOD = true;
    }
    else if (DistanceLODEnabled != 0)
    {
        float lodBias = max(0.01f, CameraPosition.w);
        float effectiveDist = camDist * lodBias;

        if (effectiveDist < m.MinDistance || effectiveDist >= m.MaxDistance)
        {
            visible = false;
            culledByLOD = true;
        }
    }

    // -------------------------------------------------------------
    // Stage 2: Frustum Culling
    // -------------------------------------------------------------
    if (visible && FrustumCullingEnabled != 0)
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
    // Stage 3: Cluster Normal Cone Backface Culling
    // If dot(viewDir, coneAxis) < cutoff (-sin(max_angle)), all
    // triangles in the cluster are guaranteed to face away from camera
    // -------------------------------------------------------------
    if (visible && ConeCullingEnabled != 0 && m.ConeApexAndCutoff.w > -1.5f)
    {
        float3 worldApex = mul(float4(m.ConeApexAndCutoff.xyz, 1.0f), ModelMatrix).xyz;
        float3 worldAxis = normalize(mul(m.ConeAxis.xyz, (float3x3)ModelMatrix));
        float cutoff = m.ConeApexAndCutoff.w;

        float3 toCam = CameraPosition.xyz - worldApex;
        float toCamLen = length(toCam);
        if (toCamLen > 1e-4f)
        {
            float3 viewDir = toCam / toCamLen;
            if (dot(viewDir, worldAxis) < cutoff)
            {
                visible = false;
                culledByCone = true;
            }
        }
    }

    // -------------------------------------------------------------
    // Stage 4: Hi-Z Depth Occlusion Culling
    // -------------------------------------------------------------
    if (visible && HiZCullingEnabled != 0 && HiZMipLevels > 0)
    {
        float3 bMin = m.BoundingBoxMin.xyz;
        float3 bMax = m.BoundingBoxMax.xyz;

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
            float4 worldPos = mul(float4(localCorners[c], 1.0f), ModelMatrix);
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
            uv.y = -ndc.y * 0.5f + 0.5f;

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

            int targetMip = (int)clamp(floor(log2(max(1.0f, maxDim))), 0.0f, (float)(HiZMipLevels - 1));

            float z0 = SampleHiZDepth(float2(minUV.x, minUV.y), targetMip);
            float z1 = SampleHiZDepth(float2(maxUV.x, minUV.y), targetMip);
            float z2 = SampleHiZDepth(float2(minUV.x, maxUV.y), targetMip);
            float z3 = SampleHiZDepth(float2(maxUV.x, maxUV.y), targetMip);

            if (IsReversedZ > 0.5f)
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
    // Output Draw Indexed Indirect Arguments
    // -------------------------------------------------------------
    DrawIndexedIndirectArguments args;
    args.IndexCount = m.TriangleCount * 3u;
    args.InstanceCount = visible ? 1u : 0u;
    args.StartIndexLocation = m.TriangleOffset;
    args.BaseVertexLocation = (int)m.VertexOffset;
    args.StartInstanceLocation = meshletIdx;

    IndirectDrawArgs[meshletIdx] = args;

    if (visible)
    {
        uint visSlot;
        InterlockedAdd(MeshletStatsBuffer[0], 1u, visSlot);
        CompactedMeshlets[visSlot] = meshletIdx;
    }
    else
    {
        if (culledByFrustum)
        {
            InterlockedAdd(MeshletStatsBuffer[1], 1u);
        }
        else if (culledByCone)
        {
            InterlockedAdd(MeshletStatsBuffer[2], 1u);
        }
        else if (culledByLOD)
        {
            InterlockedAdd(MeshletStatsBuffer[3], 1u);
        }
        else if (culledByHiZ)
        {
            InterlockedAdd(MeshletStatsBuffer[4], 1u);
        }
    }
}
