// =============================================================================
// Engivix Engine - Screen-Space Global Illumination (SSGI) Shaders (HLSL)
// Compatible with Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =============================================================================

cbuffer SSGICB : register(b0)
{
    row_major float4x4 g_Proj;
    row_major float4x4 g_InvProj;
    row_major float4x4 g_View;
    row_major float4x4 g_InvViewProj;
    float4 g_ScreenSizeAndRadius;   // x: Width, y: Height, z: 1/Width, w: Radius
    float4 g_SSGIParams;            // x: Steps, y: Rays, z: Bias, w: Intensity
};

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

// -----------------------------------------------------------------------------
// Vertex Shader: Fullscreen Triangle
// -----------------------------------------------------------------------------
FullscreenVSOutput ssgiVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 0.0f, 1.0f);
    return output;
}

// -----------------------------------------------------------------------------
// SSGI Pixel Shader
// -----------------------------------------------------------------------------
Texture2D    g_LitSceneColor  : register(t0);
Texture2D    g_GBufferDepth   : register(t1);
Texture2D    g_GBufferNormal  : register(t2);
Texture2D    g_GBufferAlbedo  : register(t3);

SamplerState g_PointClampSampler  : register(s0);
SamplerState g_LinearClampSampler : register(s1);

float2 OctWrap(float2 v)
{
    float2 s = float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
    return (1.0f - abs(v.yx)) * s;
}

float3 OctahedralDecode(float2 f)
{
    float3 n = float3(f.x, f.y, 1.0f - abs(f.x) - abs(f.y));
    float t = saturate(-n.z);
    n.xy += float2(n.x >= 0.0f ? -t : t, n.y >= 0.0f ? -t : t);
    return normalize(n);
}

float3 ReconstructViewPos(float2 uv, float depth, float4x4 invProj)
{
    float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 viewPos = mul(clipPos, invProj);
    return viewPos.xyz / max(abs(viewPos.w), 1e-6f);
}

static const float3 g_SSGIRays[8] = {
    float3( 0.33f,  0.12f, 0.85f),
    float3(-0.45f,  0.32f, 0.72f),
    float3( 0.11f, -0.55f, 0.64f),
    float3(-0.21f, -0.41f, 0.80f),
    float3( 0.52f,  0.52f, 0.55f),
    float3(-0.61f,  0.11f, 0.48f),
    float3( 0.05f,  0.64f, 0.51f),
    float3( 0.28f, -0.22f, 0.75f)
};

float4 ssgiPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepth.SampleLevel(g_PointClampSampler, input.uv, 0).r;
    if (depth <= 0.0001f)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float2 gNormalOct = g_GBufferNormal.SampleLevel(g_PointClampSampler, input.uv, 0).xy;
    float3 worldNormal = OctahedralDecode(gNormalOct);
    float3 viewNormal = normalize(mul(float4(worldNormal, 0.0f), g_View).xyz);
    float3 viewPos = ReconstructViewPos(input.uv, depth, g_InvProj);

    // Screen-space noise rotation vector
    float2 p = input.uv * g_ScreenSizeAndRadius.xy;
    float angle = frac(sin(dot(p, float2(12.9898f, 78.233f))) * 43758.5453f) * 6.2831853f;
    float3 randVec = float3(cos(angle), sin(angle), 0.0f);

    float3 tangent = normalize(randVec - viewNormal * dot(randVec, viewNormal));
    float3 bitangent = cross(viewNormal, tangent);
    float3x3 TBN = float3x3(tangent, bitangent, viewNormal);

    float radius = g_ScreenSizeAndRadius.w > 0.01f ? g_ScreenSizeAndRadius.w : 2.0f;
    int numRays = int(g_SSGIParams.y > 0.0f ? g_SSGIParams.y : 8.0f);
    int numSteps = int(g_SSGIParams.x > 0.0f ? g_SSGIParams.x : 8.0f);
    float bias = g_SSGIParams.z > 0.0001f ? g_SSGIParams.z : 0.05f;
    float stepSize = radius / float(numSteps);

    float3 indirectLight = float3(0.0f, 0.0f, 0.0f);
    float totalWeight = 0.0f;

    for (int r = 0; r < numRays; ++r)
    {
        float3 rayDir = normalize(mul(g_SSGIRays[r], TBN));
        if (dot(rayDir, viewNormal) < 0.0f)
        {
            rayDir = -rayDir;
        }

        float noiseOffset = frac(randVec.x * 123.456f + float(r) * 0.1234f);
        float3 currentRayPos = viewPos + viewNormal * bias + rayDir * (stepSize * noiseOffset);

        for (int i = 1; i <= numSteps; ++i)
        {
            currentRayPos += rayDir * stepSize;

            float4 clip = mul(float4(currentRayPos, 1.0f), g_Proj);
            if (clip.w <= 0.001f) break;

            float2 sampleUV = (clip.xy / clip.w) * float2(0.5f, -0.5f) + 0.5f;
            if (sampleUV.x < 0.0f || sampleUV.x > 1.0f || sampleUV.y < 0.0f || sampleUV.y > 1.0f)
            {
                break;
            }

            float sampleDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, sampleUV, 0).r;
            if (sampleDepth <= 0.0001f) continue;

            float3 sampleViewPos = ReconstructViewPos(sampleUV, sampleDepth, g_InvProj);

            float rayDist = -currentRayPos.z;
            float sampleDist = -sampleViewPos.z;
            float depthDiff = rayDist - sampleDist;

            if (depthDiff > bias && depthDiff < (stepSize * 2.0f))
            {
                float3 hitColor = g_LitSceneColor.SampleLevel(g_LinearClampSampler, sampleUV, 0).rgb;
                float distanceAtten = saturate(1.0f - length(sampleViewPos - viewPos) / radius);
                float weight = max(dot(rayDir, viewNormal), 0.0f) * distanceAtten;

                indirectLight += hitColor * weight;
                totalWeight += weight;
                break;
            }
        }
    }

    float intensity = g_SSGIParams.w > 0.0f ? g_SSGIParams.w : 1.0f;
    if (totalWeight > 0.0001f)
    {
        return float4((indirectLight / totalWeight) * intensity, 1.0f);
    }

    return float4(0.0f, 0.0f, 0.0f, 0.0f);
}

// -----------------------------------------------------------------------------
// Bilateral SSGI Blur Pixel Shader
// -----------------------------------------------------------------------------
Texture2D g_RawSSGITexture : register(t0);

float4 ssgiBlurPS(FullscreenVSOutput input) : SV_Target
{
    float4 centerColor = g_RawSSGITexture.SampleLevel(g_PointClampSampler, input.uv, 0);
    float centerDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, input.uv, 0).r;
    if (centerDepth <= 0.0001f)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    float4 gNormal = g_GBufferNormal.SampleLevel(g_PointClampSampler, input.uv, 0);
    float3 centerNormal = OctahedralDecode(gNormal.xy);

    float2 texelSize = 1.0f / max(g_ScreenSizeAndRadius.xy, float2(1.0f, 1.0f));
    float4 accumColor = float4(0.0f, 0.0f, 0.0f, 0.0f);
    float totalWeight = 0.0f;

    static const float2 offsets[9] = {
        float2(-1.0f, -1.0f), float2(0.0f, -1.0f), float2(1.0f, -1.0f),
        float2(-1.0f,  0.0f), float2(0.0f,  0.0f), float2(1.0f,  0.0f),
        float2(-1.0f,  1.0f), float2(0.0f,  1.0f), float2(1.0f,  1.0f)
    };

    static const float weights[9] = {
        0.0625f, 0.125f,  0.0625f,
        0.125f,  0.250f,  0.125f,
        0.0625f, 0.125f,  0.0625f
    };

    [unroll]
    for (int i = 0; i < 9; ++i)
    {
        float2 sampleUV = input.uv + offsets[i] * texelSize * 2.0f;
        float sampleDepth = g_GBufferDepth.SampleLevel(g_PointClampSampler, sampleUV, 0).r;
        float2 sampleNormalOct = g_GBufferNormal.SampleLevel(g_PointClampSampler, sampleUV, 0).xy;
        float3 sampleNormal = OctahedralDecode(sampleNormalOct);
        float4 sampleColor = g_RawSSGITexture.SampleLevel(g_LinearClampSampler, sampleUV, 0);

        float depthDiff = abs(centerDepth - sampleDepth);
        float depthWeight = saturate(1.0f - depthDiff * 100.0f);
        float normalWeight = pow(max(dot(centerNormal, sampleNormal), 0.0f), 16.0f);

        float w = weights[i] * depthWeight * normalWeight;
        accumColor += sampleColor * w;
        totalWeight += w;
    }

    return totalWeight > 0.0001f ? (accumColor / totalWeight) : centerColor;
}
