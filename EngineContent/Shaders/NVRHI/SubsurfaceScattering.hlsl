// =========================================================================
// Engivix Engine - Screen-Space Subsurface Scattering (SSSS) HLSL Shader
// Target Backends: Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// Separable bilateral filter with multi-dipole human skin diffusion profile
// =========================================================================

cbuffer SSSConstantBuffer : register(b0)
{
    row_major float4x4 g_InvProj;
    float4 g_ScreenParams; // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_SSSParams;    // x: SSSRadius, y: DepthThreshold, z: SampleCount, w: FollowSurface
    float4 g_Direction;    // xy: Direction (1,0 for X pass; 0,1 for Y pass), zw: Unused
};

SamplerState g_Sampler : register(s0);

Texture2D g_InputColorTexture    : register(t0);
Texture2D g_GBufferDepthTexture  : register(t1);
Texture2D g_GBufferNormalTexture : register(t2);
Texture2D g_GBufferMaterialTex   : register(t3);
Texture2D g_GBufferEmissiveTex   : register(t4);

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

FullscreenVSOutput fullscreenVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 0.0f, 1.0f);
    return output;
}

// -------------------------------------------------------------------------
// Jimenez et al. 6-Gaussian diffusion profile weights for human skin
// Red penetrates deepest (hemoglobin/flesh), Green medium, Blue absorbed fast
// -------------------------------------------------------------------------
static const float g_SampleOffsets[6] = {
    0.0f, 0.0538f, 0.2066f, 0.4733f, 0.8577f, 1.3772f
};

static const float3 g_SampleWeights[6] = {
    float3(0.233f, 0.455f, 0.649f), // Center
    float3(0.100f, 0.336f, 0.344f),
    float3(0.118f, 0.198f, 0.000f),
    float3(0.113f, 0.007f, 0.007f),
    float3(0.358f, 0.004f, 0.000f),
    float3(0.078f, 0.000f, 0.000f)  // Deep red penetration
};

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

float LinearizeDepth(float depth)
{
    if (depth <= 0.00001f || depth >= 1.0f) return 1000.0f;
    float4 clipPos = float4(0.0f, 0.0f, depth, 1.0f);
    float4 viewPos = mul(clipPos, g_InvProj);
    return max(abs(viewPos.z / max(viewPos.w, 1e-6f)), 0.1f);
}

float4 subsurfacePS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepthTexture.SampleLevel(g_Sampler, input.uv, 0).r;
    float4 centerColor = g_InputColorTexture.SampleLevel(g_Sampler, input.uv, 0);

    // Sky or void
    if (depth >= 1.0f || depth <= 0.00001f)
    {
        return centerColor;
    }

    float4 matData = g_GBufferMaterialTex.SampleLevel(g_Sampler, input.uv, 0);
    float shadingModel = round(matData.b * 255.0f);

    // Only blur Subsurface (2) and TwoSidedFoliage (4) pixels
    bool isSubsurface = (abs(shadingModel - 2.0f) < 0.5f);
    bool isFoliage = (abs(shadingModel - 4.0f) < 0.5f);
    if (!isSubsurface && !isFoliage)
    {
        return centerColor;
    }

    float linearDepth = LinearizeDepth(depth);
    float2 normalOct = g_GBufferNormalTexture.SampleLevel(g_Sampler, input.uv, 0).xy;
    float3 centerNormal = OctahedralDecode(normalOct);
    float4 sssData = g_GBufferEmissiveTex.SampleLevel(g_Sampler, input.uv, 0);
    float3 sssColor = sssData.rgb;
    float sssRadius = max(matData.a * 10.0f, 0.1f);

    // Screen-space diffusion radius scaled by distance from camera
    float stepScale = (g_SSSParams.x * sssRadius) / linearDepth;
    float2 blurStep = g_Direction.xy * stepScale * g_ScreenParams.zw * 25.0f;

    float3 accumColor = centerColor.rgb * g_SampleWeights[0];
    float3 totalWeight = g_SampleWeights[0];

    // Bilateral multi-dipole diffusion sampling
    [unroll]
    for (int i = 1; i < 6; ++i)
    {
        float offset = g_SampleOffsets[i];
        float3 baseWeight = g_SampleWeights[i];

        // Foliage profile: shift absorption towards green/yellow
        if (isFoliage)
        {
            baseWeight = float3(baseWeight.g * 0.5f, baseWeight.r * 0.9f + baseWeight.g * 0.3f, baseWeight.b * 0.2f);
        }

        // Positive side sample
        float2 uvPos = input.uv + blurStep * offset;
        float dPos = LinearizeDepth(g_GBufferDepthTexture.SampleLevel(g_Sampler, uvPos, 0).r);
        float3 cPos = g_InputColorTexture.SampleLevel(g_Sampler, uvPos, 0).rgb;
        float3 nPos = OctahedralDecode(g_GBufferNormalTexture.SampleLevel(g_Sampler, uvPos, 0).xy);
        float dDiffPos = abs(linearDepth - dPos) * g_SSSParams.y;
        float wPosFactor = exp(-dDiffPos * dDiffPos * 0.5f) * saturate(dot(centerNormal, nPos));
        float3 wPos = baseWeight * wPosFactor;
        accumColor += cPos * wPos;
        totalWeight += wPos;

        // Negative side sample
        float2 uvNeg = input.uv - blurStep * offset;
        float dNeg = LinearizeDepth(g_GBufferDepthTexture.SampleLevel(g_Sampler, uvNeg, 0).r);
        float3 cNeg = g_InputColorTexture.SampleLevel(g_Sampler, uvNeg, 0).rgb;
        float3 nNeg = OctahedralDecode(g_GBufferNormalTexture.SampleLevel(g_Sampler, uvNeg, 0).xy);
        float dDiffNeg = abs(linearDepth - dNeg) * g_SSSParams.y;
        float wNegFactor = exp(-dDiffNeg * dDiffNeg * 0.5f) * saturate(dot(centerNormal, nNeg));
        float3 wNeg = baseWeight * wNegFactor;
        accumColor += cNeg * wNeg;
        totalWeight += wNeg;
    }

    float3 finalColor = accumColor / max(totalWeight, float3(0.0001f, 0.0001f, 0.0001f));
    return float4(finalColor, centerColor.a);
}
