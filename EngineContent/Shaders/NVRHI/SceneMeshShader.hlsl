// ==============================================================================
// Engivix Engine - Scene Task, Mesh & Pixel Shaders (Mesh Shading Pipeline)
// DirectX 12 (as_6_5, ms_6_5) & Vulkan (GL_EXT_mesh_shader)
// Zero CPU Draw Overhead via GPU Scene & Bindless Descriptor Tables
// ==============================================================================

#ifndef MESHLET_MAX_VERTICES
#define MESHLET_MAX_VERTICES 64
#endif

#ifndef MESHLET_MAX_TRIANGLES
#define MESHLET_MAX_TRIANGLES 128
#endif

#ifndef TASK_GROUP_SIZE
#define TASK_GROUP_SIZE 32
#endif

// -----------------------------------------------------------------------------
// Data Structures
// -----------------------------------------------------------------------------
struct GPUSceneInstanceData
{
    row_major float4x4 Model;
    row_major float4x4 InvModel;
    row_major float4x4 PrevModel;
    float4 BoundingCenterRadius; // xyz = center, w = radius
    float4 BoundingBoxMin;       // xyz = min, w = padding
    float4 BoundingBoxMax;       // xyz = max, w = padding
    uint MaterialIndex;
    uint MeshletOffset;
    uint MeshletCount;
    uint Flags;
    uint EntityID;
    uint Pad0;
    uint Pad1;
    uint Pad2;
};

struct GPUSceneMaterialData
{
    uint AlbedoTextureID;
    uint NormalTextureID;
    uint RoughnessMetalTextureID;
    uint EmissiveTextureID;
    uint OcclusionTextureID;
    uint ShadingModel;
    uint Flags;
    uint Pad0;
    float4 BaseColor;
    float Metallic;
    float Roughness;
    float Specular;
    float AlphaCutoff;
    float3 EmissionColor;
    float Pad1;
};

struct GPUMeshletDesc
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

struct MeshletVertexInput
{
    float3 Position;
    float3 Normal;
    float4 Tangent;
    float2 TexCoord;
};

struct TaskPayload
{
    uint MeshletIndices[TASK_GROUP_SIZE];
};

struct VertexOutput
{
    float4 PositionCS : SV_Position;
    float4 CurrentClipPos : TEXCOORD1;
    float4 PreviousClipPos : TEXCOORD2;
    float3 WorldPos   : POSITION;
    float3 NormalWS   : NORMAL;
    float4 TangentWS  : TANGENT;
    float2 UV         : TEXCOORD0;
    nointerpolation uint InstanceID : BLENDINDICES0;
    nointerpolation uint MaterialID : BLENDINDICES1;
};

// -----------------------------------------------------------------------------
// Constant Buffers & Descriptors
// -----------------------------------------------------------------------------
cbuffer SceneMeshShaderConstants : register(b0, space0)
{
    row_major float4x4 ViewProj;
    row_major float4x4 PrevViewProj;
    float4 CameraPosition;   // xyz = pos, w = LODDistanceBias
    float4 FrustumPlanes[6]; // Normalized frustum planes
    float4 ViewportSize;     // xy = size, zw = 1/size
    uint TotalMeshlets;
    uint FrustumCullingEnabled;
    uint ConeCullingEnabled;
    uint DistanceLODEnabled;
    float MaxDrawDistance;
    float IsReversedZ;
    uint BaseInstanceIndex;
    uint PadConstants;
};

// Persistent GPU Scene Buffers (space1)
StructuredBuffer<GPUSceneInstanceData> GPUSceneInstances     : register(t0, space1);
StructuredBuffer<GPUSceneMaterialData> GPUSceneMaterials     : register(t1, space1);
StructuredBuffer<GPUMeshletDesc>       GPUMeshlets           : register(t2, space1);
StructuredBuffer<MeshletVertexInput>   GPUMeshletVertices    : register(t3, space1);
StructuredBuffer<uint>                 GPUMeshletTriangles   : register(t4, space1);

// Global Bindless Texture Heap (space2)
Texture2D    g_BindlessTextures[] : register(t0, space2);
SamplerState g_BindlessSampler    : register(s0, space0);

// -----------------------------------------------------------------------------
// Amplification / Task Shader (ASMain)
// -----------------------------------------------------------------------------
groupshared TaskPayload s_Payload;
groupshared uint s_SurvivingCount;

[numthreads(TASK_GROUP_SIZE, 1, 1)]
void ASMain(
    uint3 groupID          : SV_GroupID,
    uint3 groupThreadID    : SV_GroupThreadID,
    uint3 dispatchThreadID : SV_DispatchThreadID
)
{
    if (groupThreadID.x == 0)
    {
        s_SurvivingCount = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    uint globalMeshletIdx = dispatchThreadID.x;
    bool visible = false;

    if (globalMeshletIdx < TotalMeshlets)
    {
        GPUMeshletDesc m = GPUMeshlets[globalMeshletIdx];
        GPUSceneInstanceData inst = GPUSceneInstances[m.InstanceID];

        // Transform cluster bounding sphere to world space
        float4 localCenterRadius = m.BoundingCenterRadius;
        float3 worldCenter = mul(float4(localCenterRadius.xyz, 1.0f), inst.Model).xyz;

        float scaleX = length(inst.Model[0].xyz);
        float scaleY = length(inst.Model[1].xyz);
        float scaleZ = length(inst.Model[2].xyz);
        float maxScale = max(scaleX, max(scaleY, scaleZ));
        float worldRadius = localCenterRadius.w * maxScale * 1.1f;

        float3 toCam = CameraPosition.xyz - worldCenter;
        float camDist = length(toCam);

        visible = true;

        // 1. Distance & Continuous LOD check
        if (camDist > MaxDrawDistance)
        {
            visible = false;
        }
        else if (DistanceLODEnabled != 0)
        {
            float effectiveDist = camDist * max(0.01f, CameraPosition.w);
            if (effectiveDist < m.MinDistance || effectiveDist >= m.MaxDistance)
            {
                visible = false;
            }
        }

        // 2. Frustum Culling
        if (visible && FrustumCullingEnabled != 0)
        {
            [unroll]
            for (int p = 0; p < 6; ++p)
            {
                float d = dot(FrustumPlanes[p].xyz, worldCenter) + FrustumPlanes[p].w;
                if (d < -worldRadius)
                {
                    visible = false;
                    break;
                }
            }
        }

        // 3. Cluster Normal Cone Backface Culling
        if (visible && ConeCullingEnabled != 0 && m.ConeApexAndCutoff.w > -1.5f)
        {
            float3 worldApex = mul(float4(m.ConeApexAndCutoff.xyz, 1.0f), inst.Model).xyz;
            float3 worldAxis = normalize(mul(m.ConeAxis.xyz, (float3x3)inst.Model));
            float3 viewDir = CameraPosition.xyz - worldApex;
            float viewDist = length(viewDir);

            if (viewDist > 1e-4f)
            {
                viewDir /= viewDist;
                // Backfacing test: if dot(viewDir, coneAxis) >= cutoff, cone faces away
                if (dot(viewDir, worldAxis) >= m.ConeApexAndCutoff.w)
                {
                    visible = false;
                }
            }
        }
    }

    // Compact surviving meshlets into the task payload
    if (visible)
    {
        uint slot;
        InterlockedAdd(s_SurvivingCount, 1, slot);
        if (slot < TASK_GROUP_SIZE)
        {
            s_Payload.MeshletIndices[slot] = globalMeshletIdx;
        }
    }
    GroupMemoryBarrierWithGroupSync();

    uint survivingCount = min(s_SurvivingCount, (uint)TASK_GROUP_SIZE);
    DispatchMesh(survivingCount, 1, 1, s_Payload);
}

// -----------------------------------------------------------------------------
// Mesh Shader (MSMain)
// -----------------------------------------------------------------------------
[outputtopology("triangle")]
[numthreads(64, 1, 1)]
void MSMain(
    in payload TaskPayload payload,
    in uint3 groupID       : SV_GroupID,
    in uint3 groupThreadID : SV_GroupThreadID,
    out vertices VertexOutput outVertices[MESHLET_MAX_VERTICES],
    out indices uint3 outTriangles[MESHLET_MAX_TRIANGLES]
)
{
    uint meshletIdx = payload.MeshletIndices[groupID.x];
    GPUMeshletDesc m = GPUMeshlets[meshletIdx];
    GPUSceneInstanceData inst = GPUSceneInstances[m.InstanceID];

    uint vertexCount = min(m.VertexCount, (uint)MESHLET_MAX_VERTICES);
    uint triangleCount = min(m.TriangleCount, (uint)MESHLET_MAX_TRIANGLES);

    SetMeshOutputCounts(vertexCount, triangleCount);

    // Parallel Vertex Transformation
    for (uint v = groupThreadID.x; v < vertexCount; v += 64)
    {
        MeshletVertexInput vin = GPUMeshletVertices[m.VertexOffset + v];
        float4 worldPos = mul(float4(vin.Position, 1.0f), inst.Model);

        VertexOutput vout;
        vout.PositionCS = mul(worldPos, ViewProj);
        vout.CurrentClipPos = vout.PositionCS;
        float4 previousWorldPos = mul(float4(vin.Position, 1.0f), inst.PrevModel);
        vout.PreviousClipPos = mul(previousWorldPos, PrevViewProj);
        vout.WorldPos   = worldPos.xyz;
        vout.NormalWS   = normalize(mul((float3x3)inst.InvModel, vin.Normal));
        vout.TangentWS  = float4(normalize(mul(vin.Tangent.xyz, (float3x3)inst.Model)), vin.Tangent.w);
        vout.UV         = vin.TexCoord;
        vout.InstanceID = m.InstanceID;
        vout.MaterialID = m.MaterialID;

        outVertices[v] = vout;
    }

    // Parallel Micro-Triangle Output
    for (uint t = groupThreadID.x; t < triangleCount; t += 64)
    {
        uint packedIndex = GPUMeshletTriangles[m.TriangleOffset + t];
        uint i0 = (packedIndex      ) & 0xFF;
        uint i1 = (packedIndex >>  8) & 0xFF;
        uint i2 = (packedIndex >> 16) & 0xFF;

        outTriangles[t] = uint3(i0, i1, i2);
    }
}

// -----------------------------------------------------------------------------
// Pixel Shader (PSMain) - G-Buffer Output with Bindless Textures
// -----------------------------------------------------------------------------
struct PSOutput
{
    float4 GBufferA : SV_Target0; // Albedo.rgb, Metallic.a
    float2 GBufferB : SV_Target1; // Octahedral world normal (RG16_SNORM)
    float4 GBufferC : SV_Target2; // Roughness, AO, ShadingModel, SSS radius
    float2 Velocity : SV_Target3; // Motion vectors in UV space
};

float2 OctahedralEncode(float3 normal)
{
    normal /= max(abs(normal.x) + abs(normal.y) + abs(normal.z), 1e-6f);
    float2 encoded = normal.xy;
    if (normal.z < 0.0f)
    {
        encoded = (1.0f - abs(encoded.yx)) * float2(encoded.x >= 0.0f ? 1.0f : -1.0f,
                                                    encoded.y >= 0.0f ? 1.0f : -1.0f);
    }
    return encoded;
}

float2 ClipToUV(float4 clipPosition)
{
    float2 ndc = clipPosition.xy / max(clipPosition.w, 1e-6f);
    return ndc * float2(0.5f, -0.5f) + 0.5f;
}

PSOutput PSMain(VertexOutput input)
{
    GPUSceneMaterialData mat = GPUSceneMaterials[input.MaterialID];

    // Bindless Texture Sampling
    float4 albedoSample = g_BindlessTextures[NonUniformResourceIndex(mat.AlbedoTextureID)].Sample(g_BindlessSampler, input.UV);
    float4 albedo = albedoSample * mat.BaseColor;

    if (albedo.a < mat.AlphaCutoff)
    {
        discard;
    }

    // Sample normal map or fallback
    float3 N = normalize(input.NormalWS);
    if (mat.NormalTextureID != 1) // 1 = default flat normal
    {
        float3 normalMap = g_BindlessTextures[NonUniformResourceIndex(mat.NormalTextureID)].Sample(g_BindlessSampler, input.UV).rgb * 2.0f - 1.0f;
        float3 T = normalize(input.TangentWS.xyz);
        float3 B = cross(N, T) * input.TangentWS.w;
        float3x3 TBN = float3x3(T, B, N);
        N = normalize(mul(normalMap, TBN));
    }

    // Sample roughness / metal map
    float4 rma = g_BindlessTextures[NonUniformResourceIndex(mat.RoughnessMetalTextureID)].Sample(g_BindlessSampler, input.UV);
    float roughness = clamp(mat.Roughness * rma.g, 0.04f, 1.0f);
    float metallic  = clamp(mat.Metallic * rma.b, 0.0f, 1.0f);

    float ao = 1.0f;
    if (mat.OcclusionTextureID != 0) // 0 = default white texture
    {
        ao = g_BindlessTextures[NonUniformResourceIndex(mat.OcclusionTextureID)].Sample(g_BindlessSampler, input.UV).r;
    }

    PSOutput output;
    output.GBufferA = float4(albedo.rgb, metallic);
    output.GBufferB = OctahedralEncode(N);
    output.GBufferC = float4(roughness, ao, (float)mat.ShadingModel / 255.0f, 0.0f);
    output.Velocity = ClipToUV(input.CurrentClipPos) - ClipToUV(input.PreviousClipPos);

    return output;
}
