// RayTracing.hlsl - Hardware Ray Traced Shadows & Reflections via DXR 1.1 / Vulkan RT RayQuery
// Part of the Engivix Engine NVRHI Render Pipeline

RaytracingAccelerationStructure SceneTLAS : register(t0);
Texture2D<float> DepthTexture             : register(t1);
Texture2D<float4> NormalTexture           : register(t2);
Texture2D<float4> RoughnessMetalTexture   : register(t3);
Texture2D<float4> SceneColorTexture       : register(t4);
TextureCube SkyboxTexture                 : register(t5);
SamplerState LinearSampler                : register(s0);

cbuffer RayTracingShadowConstants : register(b0)
{
    row_major float4x4 InvViewProj;
    float4 LightDirection;   // xyz: light dir towards light source, w: light radius / penumbra angle
    float4 ShadowParams;      // x: sample count, y: minT, z: maxDistance, w: bias
    float2 ScreenSize;
    float2 InvScreenSize;
    float2 ShadowPad0;
    float2 ShadowPad1;
};

cbuffer RayTracingReflectionConstants : register(b0)
{
    row_major float4x4 ReflInvViewProj;
    row_major float4x4 ReflViewProj;
    float4 CameraPos;
    float4 ReflectionParams;  // x: maxDistance, y: roughnessCutoff, z: samples, w: bias
    float2 ReflScreenSize;
    float2 ReflInvScreenSize;
    float2 ReflPad0;
    float2 ReflPad1;
};

RWTexture2D<float> OutShadowMask          : register(u0);
RWTexture2D<float4> OutReflections        : register(u0);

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

// Reconstruct world position from depth and UV
float3 ReconstructWorldPosition(float2 uv, float depth, row_major float4x4 invVP)
{
    float4 ndc = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 world = mul(ndc, invVP);
    return world.xyz / world.w;
}

// Simple hash for pseudo-random numbers
float Hash21(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

// Generate an orthogonal tangent basis from a normal
void CreateOrthonormalBasis(float3 N, out float3 T, out float3 B)
{
    if (abs(N.z) < 0.999f)
        T = normalize(cross(N, float3(0.0f, 0.0f, 1.0f)));
    else
        T = normalize(cross(N, float3(1.0f, 0.0f, 0.0f)));
    B = cross(N, T);
}

// Sample a direction in a cone around N with aperture angle (in radians)
float3 SampleConeDirection(float3 N, float2 uvSample, float angle)
{
    float3 T, B;
    CreateOrthonormalBasis(N, T, B);

    float cosTheta = lerp(cos(angle), 1.0f, uvSample.x);
    float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));
    float phi = 2.0f * 3.14159265f * uvSample.y;

    return normalize(T * (sinTheta * cos(phi)) + B * (sinTheta * sin(phi)) + N * cosTheta);
}

// =========================================================================
// Ray Traced Shadows Compute Shader
// =========================================================================
[numthreads(8, 8, 1)]
void RayTracedShadowsCS(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= (uint)ScreenSize.x || DTid.y >= (uint)ScreenSize.y)
        return;

    float depth = DepthTexture[DTid.xy];
    // Background / sky is never in shadow (covers both Reversed-Z and Standard-Z)
    if (depth <= 0.0001f || depth >= 0.99999f)
    {
        OutShadowMask[DTid.xy] = 1.0f;
        return;
    }

    float2 uv = (float2(DTid.xy) + 0.5f) * InvScreenSize;
    float3 worldPos = ReconstructWorldPosition(uv, depth, InvViewProj);
    float3 normal = OctahedralDecode(NormalTexture[DTid.xy].xy);

    float3 L = normalize(LightDirection.xyz);
    float NdotL = dot(normal, L);
    if (NdotL <= 0.0f)
    {
        // Facing away from light: self-shadowed
        OutShadowMask[DTid.xy] = 0.0f;
        return;
    }

    float bias = ShadowParams.w > 0.0f ? ShadowParams.w : 0.03f;
    float3 rayOrigin = worldPos + normal * bias;
    float maxDist = ShadowParams.z > 0.0f ? ShadowParams.z : 1000.0f;
    float penumbraAngle = radians(LightDirection.w > 0.0f ? LightDirection.w : 1.5f);
    uint numSamples = max(1u, (uint)ShadowParams.x);

    float shadowSum = 0.0f;

    for (uint i = 0; i < numSamples; ++i)
    {
        float2 sampleUV;
        sampleUV.x = Hash21(float2(DTid.xy) + float2(i * 13.1f, i * 7.3f));
        sampleUV.y = Hash21(float2(DTid.xy) + float2(i * 31.7f, i * 19.9f));

        float3 rayDir = (numSamples == 1u || penumbraAngle <= 0.001f) 
            ? L 
            : SampleConeDirection(L, sampleUV, penumbraAngle);

        RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;

        RayDesc ray;
        ray.Origin = rayOrigin;
        ray.Direction = rayDir;
        ray.TMin = ShadowParams.y > 0.0f ? ShadowParams.y : 0.01f;
        ray.TMax = maxDist;

        q.TraceRayInline(
            SceneTLAS,
            RAY_FLAG_NONE,
            0xFF,
            ray
        );

        q.Proceed();

        if (q.CommittedStatus() == COMMITTED_NOTHING)
        {
            shadowSum += 1.0f;
        }
    }

    float finalShadow = shadowSum / float(numSamples);
    OutShadowMask[DTid.xy] = finalShadow;
}

// =========================================================================
// Ray Traced Reflections Compute Shader
// =========================================================================
[numthreads(8, 8, 1)]
void RayTracedReflectionsCS(uint3 DTid : SV_DispatchThreadID)
{
    if (DTid.x >= (uint)ReflScreenSize.x || DTid.y >= (uint)ReflScreenSize.y)
        return;

    float depth = DepthTexture[DTid.xy];
    if (depth <= 0.0001f || depth >= 0.99999f)
    {
        OutReflections[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float4 roughMetal = RoughnessMetalTexture[DTid.xy];
    float roughness = roughMetal.r;
    float roughnessCutoff = ReflectionParams.y > 0.0f ? ReflectionParams.y : 0.6f;

    // Skip excessively rough surfaces
    if (roughness > roughnessCutoff)
    {
        OutReflections[DTid.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float2 uv = (float2(DTid.xy) + 0.5f) * ReflInvScreenSize;
    float3 worldPos = ReconstructWorldPosition(uv, depth, ReflInvViewProj);
    float3 normal = OctahedralDecode(NormalTexture[DTid.xy].xy);

    float3 V = normalize(worldPos - CameraPos.xyz);
    float3 R = reflect(V, normal);

    float bias = ReflectionParams.w > 0.0f ? ReflectionParams.w : 0.03f;
    float3 rayOrigin = worldPos + normal * bias;
    float maxDist = ReflectionParams.x > 0.0f ? ReflectionParams.x : 100.0f;

    RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;

    RayDesc ray;
    ray.Origin = rayOrigin;
    ray.Direction = R;
    ray.TMin = 0.02f;
    ray.TMax = maxDist;

    q.TraceRayInline(
        SceneTLAS,
        RAY_FLAG_NONE,
        0xFF,
        ray
    );

    q.Proceed();

    float4 reflectionResult = float4(0.0f, 0.0f, 0.0f, 0.0f);

    if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
    {
        float hitT = q.CommittedRayT();
        float3 hitPos = ray.Origin + ray.Direction * hitT;

        // Distance attenuation
        float distFade = saturate(1.0f - (hitT / maxDist));
        // Roughness blur attenuation
        float roughFade = 1.0f - saturate(roughness / roughnessCutoff);

        float hitWeight = distFade * roughFade;
        float3 hitRadiance = float3(0.0f, 0.0f, 0.0f);

        // Project hit position into screen-space with near plane guard against NaN/Inf
        float4 clipPos = mul(float4(hitPos, 1.0f), ReflViewProj);
        bool onScreen = false;
        if (clipPos.w > 1e-4f)
        {
            float2 hitUV = (clipPos.xy / clipPos.w) * float2(0.5f, -0.5f) + 0.5f;
            if (hitUV.x >= 0.0f && hitUV.x <= 1.0f && hitUV.y >= 0.0f && hitUV.y <= 1.0f)
            {
                hitRadiance = SceneColorTexture.SampleLevel(LinearSampler, hitUV, 0).rgb;
                onScreen = true;
            }
        }

        if (!onScreen)
        {
            // Off-screen hit: sample skybox / prefiltered environment cubemap
            float mipLevel = roughness * 4.0f;
            float3 skyColor = SkyboxTexture.SampleLevel(LinearSampler, R, mipLevel).rgb;
            if (all(skyColor <= 0.001f))
            {
                skyColor = lerp(float3(0.15f, 0.18f, 0.22f), float3(0.4f, 0.55f, 0.75f), saturate(R.y * 0.5f + 0.5f));
            }
            hitRadiance = skyColor * 0.5f;
        }

        reflectionResult = float4(hitRadiance * hitWeight, hitWeight);
    }
    else
    {
        // Ray missed all geometry: skybox radiance fallback
        float mipLevel = roughness * 4.0f;
        float3 skyColor = SkyboxTexture.SampleLevel(LinearSampler, R, mipLevel).rgb;
        if (all(skyColor <= 0.001f))
        {
            skyColor = lerp(float3(0.1f, 0.12f, 0.15f), float3(0.35f, 0.5f, 0.7f), saturate(R.y * 0.5f + 0.5f));
        }
        float roughFade = 1.0f - saturate(roughness / roughnessCutoff);
        reflectionResult = float4(skyColor * roughFade, 0.0f);
    }

    OutReflections[DTid.xy] = reflectionResult;
}
