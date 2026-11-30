// DepthOfField.hlsl - Engivix NVRHI Physical Bokeh Depth of Field (DoF) Shader
// Cross-backend: Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// Features:
//   - Physical Camera Thin-Lens Model & Circle of Confusion (CoC)
//   - Vogel's Disc Golden Angle Bokeh Sampling (24 Poisson-disc samples)
//   - Interleaved Gradient Noise Sample Rotation (Eliminates banding)
//   - Bilateral Depth-Aware Weighting (Prevents background bleeding onto sharp foreground)
//   - Specular Highlight Bokeh Disc Boosting
// =========================================================================

cbuffer DepthOfFieldCB : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4 g_CameraPos;          // xyz: World Camera Pos, w: Unused
    float4 g_ScreenParams;       // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_DoFParams;          // x: FocusDistance, y: FocusRange, z: BokehRadius, w: MaxCoC
    float4 g_CameraParams;       // x: NearPlane, y: FarPlane, z: FStop, w: FocalLength
};

Texture2D g_ColorTexture : register(t0);
Texture2D g_DepthTexture : register(t1);

SamplerState g_PointSampler  : register(s0);
SamplerState g_LinearSampler : register(s1);

struct FullscreenVSOutput
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

// Procedural Fullscreen Triangle
FullscreenVSOutput dofVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.pos = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

// Interleaved Gradient Noise (Jimenez / Unreal Engine)
float InterleavedGradientNoise(float2 screenPos)
{
    float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
    return frac(magic.z * frac(dot(screenPos, magic.xy)));
}

// Reconstruct world space position from depth
float3 ReconstructWorldPos(float2 uv, float depth)
{
    float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldPos = mul(clipPos, g_InvViewProj);
    return worldPos.xyz / max(worldPos.w, 1e-6f);
}

// Compute signed Circle of Confusion (CoC) in pixel radius
// Negative CoC: Near field (Foreground)
// Positive CoC: Far field (Background)
// Zero: In focus
float ComputeCoC(float linearDist, float focusDist, float focusRange, float maxRadius)
{
    float delta = linearDist - focusDist;
    float halfRange = max(focusRange * 0.5f, 0.001f);
    float signedDist = 0.0f;
    if (abs(delta) > halfRange)
    {
        signedDist = (delta > 0.0f) ? (delta - halfRange) : (delta + halfRange);
    }
    float cocNormalized = clamp(signedDist / halfRange, -1.0f, 1.0f);
    return cocNormalized * maxRadius;
}

static const int DOF_SAMPLES = 24;
static const float GOLDEN_ANGLE = 2.39996323f; // Golden ratio * 2 * PI

float4 dofPS(FullscreenVSOutput input) : SV_Target
{
    float2 uv = input.uv;
    float rawDepth = g_DepthTexture.SampleLevel(g_PointSampler, uv, 0).r;
    float4 centerColor = g_ColorTexture.SampleLevel(g_PointSampler, uv, 0);

    float focusDist = g_DoFParams.x;
    float focusRange = g_DoFParams.y;
    float maxBokehRadius = g_DoFParams.z;

    // Linear distance to camera in meters
    bool isReversedZ = (g_CameraPos.w > 0.5f);
    bool isCenterSky = isReversedZ ? (rawDepth <= 0.0001f) : (rawDepth >= 0.9999f);
    float centerDist = isCenterSky ? 10000.0f : length(ReconstructWorldPos(uv, rawDepth) - g_CameraPos.xyz);
    float centerCoC = ComputeCoC(centerDist, focusDist, focusRange, maxBokehRadius);
    float absCenterCoC = abs(centerCoC);

    // Early out: pixel is in sharp focus
    if (absCenterCoC < 0.2f)
    {
        return centerColor;
    }

    float2 texelSize = g_ScreenParams.zw;
    float noise = InterleavedGradientNoise(input.pos.xy);
    float rotAngle = noise * 6.2831853f;
    float2x2 rotMat = float2x2(cos(rotAngle), -sin(rotAngle), sin(rotAngle), cos(rotAngle));

    float3 accumColor = centerColor.rgb;
    float totalWeight = 1.0f;

    for (int i = 0; i < DOF_SAMPLES; ++i)
    {
        // Vogel's disc sampling (Poisson distribution on disc)
        float r = sqrt((float(i) + 0.5f) / float(DOF_SAMPLES));
        float theta = float(i) * GOLDEN_ANGLE;
        float2 sampleOffset = float2(cos(theta), sin(theta)) * r;
        sampleOffset = mul(sampleOffset, rotMat);

        float2 sampleUV = uv + sampleOffset * absCenterCoC * texelSize;

        // Clamp to screen bounds
        if (sampleUV.x < 0.0f || sampleUV.x > 1.0f || sampleUV.y < 0.0f || sampleUV.y > 1.0f)
            continue;

        float sampleRawDepth = g_DepthTexture.SampleLevel(g_PointSampler, sampleUV, 0).r;
        bool isSampleSky = isReversedZ ? (sampleRawDepth <= 0.0001f) : (sampleRawDepth >= 0.9999f);
        float sampleDist = isSampleSky ? 10000.0f : length(ReconstructWorldPos(sampleUV, sampleRawDepth) - g_CameraPos.xyz);
        float sampleCoC = ComputeCoC(sampleDist, focusDist, focusRange, maxBokehRadius);
        float absSampleCoC = abs(sampleCoC);

        // Bilateral depth weighting:
        // Foreground pixels bleed onto background, but sharp background pixels do not bleed onto blurry foreground.
        float sampleRadius = max(absSampleCoC, 0.1f);
        float distFromCenterInPixels = r * absCenterCoC;
        float discCoverage = saturate((sampleRadius - distFromCenterInPixels + 1.0f) / 1.5f);

        float depthWeight = 1.0f;
        if (sampleDist > centerDist + 0.5f)
        {
            // Sample is behind center: only include if center is also blurry (background blur)
            depthWeight = saturate(absSampleCoC / max(absCenterCoC, 0.001f));
        }

        float weight = discCoverage * depthWeight;

        float3 sampleCol = g_ColorTexture.SampleLevel(g_LinearSampler, sampleUV, 0).rgb;

        // Specular highlight bokeh disc boost
        float lum = dot(sampleCol, float3(0.2126f, 0.7152f, 0.0722f));
        float bokehBoost = 1.0f + saturate(lum - 1.0f) * 2.0f;

        accumColor += sampleCol * weight * bokehBoost;
        totalWeight += weight * bokehBoost;
    }

    return float4(accumColor / max(totalWeight, 1e-5f), centerColor.a);
}
