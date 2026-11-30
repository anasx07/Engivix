// MotionBlur.hlsl - Engivix NVRHI Velocity-Based Motion Blur Shader
// Cross-backend: Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// Features:
//   - Directional Reconstruction Blur using G-Buffer Motion Vectors (RT4)
//   - Camera Reprojection Fallback for Static Geometry and Background
//   - Interleaved Gradient Noise Jittering to eliminate banding / strobing
//   - Depth-Aware Weighting to eliminate background edge smearing
//   - Adaptive Speed Thresholding for Zero-Overhead Static Areas
// =========================================================================

cbuffer MotionBlurCB : register(b0)
{
    row_major float4x4 g_CurrentInvViewProj;
    row_major float4x4 g_PrevViewProj;
    float4 g_ScreenParams;       // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_MotionBlurParams;   // x: VelocityScale, y: MaxBlurRadiusUV, z: MinVelocityUV, w: SampleCount
    float4 g_CameraJitter;       // xy: curr, zw: prev
    float4 g_CameraParams;       // x: NearPlane, y: FarPlane, zw: Unused
};

Texture2D g_ColorTexture    : register(t0);
Texture2D g_VelocityTexture : register(t1);
Texture2D g_DepthTexture    : register(t2);

SamplerState g_PointSampler  : register(s0);
SamplerState g_LinearSampler : register(s1);

struct FullscreenVSOutput
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

// Procedural Fullscreen Triangle
FullscreenVSOutput motionBlurVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.pos = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

// Interleaved Gradient Noise (Jimenez)
float InterleavedGradientNoise(float2 screenPos)
{
    float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
    return frac(magic.z * frac(dot(screenPos, magic.xy)));
}

float4 motionBlurPS(FullscreenVSOutput input) : SV_Target
{
    float2 uv = input.uv;
    float4 centerColor = g_ColorTexture.SampleLevel(g_PointSampler, uv, 0);
    float depth = g_DepthTexture.SampleLevel(g_PointSampler, uv, 0).r;

    // Fetch per-pixel motion vector (delta in UV space)
    float2 velocity = g_VelocityTexture.SampleLevel(g_PointSampler, uv, 0).xy;

    // Camera Reprojection Fallback for static geometry and background
    if (dot(velocity, velocity) < 1e-10f && depth > 0.0001f)
    {
        float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
        float4 worldPos = mul(clipPos, g_CurrentInvViewProj);
        worldPos.xyz /= max(worldPos.w, 1e-6f);
        float4 prevClip = mul(float4(worldPos.xyz, 1.0f), g_PrevViewProj);
        float2 prevUV = (prevClip.xy / max(prevClip.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
        velocity = (uv - float2(g_CameraJitter.x, -g_CameraJitter.y)) - prevUV;
    }

    // Apply Velocity Scale (Shutter Angle simulation)
    velocity *= g_MotionBlurParams.x;

    float speed = length(velocity);
    float minSpeed = g_MotionBlurParams.z;
    float maxSpeed = g_MotionBlurParams.y;

    // Early out: pixel is static or moving too slow to blur
    if (speed < minSpeed)
    {
        return centerColor;
    }

    // Clamp maximum blur radius
    if (speed > maxSpeed)
    {
        velocity = (velocity / speed) * maxSpeed;
        speed = maxSpeed;
    }

    int sampleCount = int(clamp(g_MotionBlurParams.w, 4.0f, 32.0f));
    float noise = InterleavedGradientNoise(input.pos.xy) - 0.5f;

    float3 accumColor = centerColor.rgb;
    float totalWeight = 1.0f;

    for (int i = 0; i < sampleCount; ++i)
    {
        // Jittered directional ray sampling in [-0.5, 0.5] along velocity vector
        float t = (float(i) + 0.5f + noise) / float(sampleCount) - 0.5f;
        float2 sampleUV = uv + velocity * t;

        // Skip samples outside screen
        if (sampleUV.x < 0.0f || sampleUV.x > 1.0f || sampleUV.y < 0.0f || sampleUV.y > 1.0f)
            continue;

        float sampleDepth = g_DepthTexture.SampleLevel(g_PointSampler, sampleUV, 0).r;
        float depthDiff = sampleDepth - depth;

        // Depth-aware weighting:
        // In Reversed-Z, closer samples have larger depth (sampleDepth > depth).
        // If sample is significantly in front of center pixel, give it lower weight
        // to prevent background blurring over sharp foreground edges.
        float weight = (depthDiff > 0.01f) ? 0.15f : 1.0f;

        float3 sampleColor = g_ColorTexture.SampleLevel(g_LinearSampler, sampleUV, 0).rgb;
        accumColor += sampleColor * weight;
        totalWeight += weight;
    }

    return float4(accumColor / max(totalWeight, 1e-5f), centerColor.a);
}
