// RayTracing.hlsl - Hardware Ray Traced Shadows & Reflections via DXR 1.1 / Vulkan RT RayQuery
// Part of the Engivix Engine NVRHI Render Pipeline

#ifdef ENGIVIX_BINDLESS_RT
Texture2D g_BindlessTextures[]                     : register(t0, space2);
#endif

struct RTGlobalVertex
{
    float3 Normal;
    float2 UV;
};

struct RTInstanceMaterial
{
    float4 AlbedoRoughness;   // rgb: Albedo, a: Roughness
    float4 EmissiveMetallic;  // rgb: HDR Emissive, a: Metallic
    float4 TexInfo;           // x: AlbedoTexID, y: EmissiveTexID, z: UseAlbedoMap, w: UseEmissionMap
    uint4  GeomInfo;          // x: VertexOffset, y: IndexOffset, z: ValidFlag, w: 0
};

RaytracingAccelerationStructure SceneTLAS          : register(t0);
Texture2D<float> DepthTexture                      : register(t1);
Texture2D<float4> NormalTexture                    : register(t2);
Texture2D<float4> RoughnessMetalTexture            : register(t3);
Texture2D<float4> SceneColorTexture                : register(t4);
TextureCube SkyboxTexture                          : register(t5);
StructuredBuffer<RTInstanceMaterial> RTMaterials   : register(t6);
Texture2D<float4> RawReflectionsTexture            : register(t7);
StructuredBuffer<RTGlobalVertex> RTGlobalVertices  : register(t8);
StructuredBuffer<uint> RTGlobalIndices             : register(t9);
Texture2D<float4> HistoryReflectionsTexture        : register(t10);
Texture2D<float> HistoryShadowTexture              : register(t11);
Texture2D<float4> AlbedoTexture                    : register(t12);
SamplerState LinearSampler                         : register(s0);

cbuffer RayTracingShadowConstants : register(b0)
{
    row_major float4x4 InvViewProj;
    row_major float4x4 ShadowPrevViewProj;
    float4 LightDirection;   // xyz: light dir towards light source, w: light radius / penumbra angle
    float4 ShadowParams;      // x: sample count, y: minT, z: maxDistance, w: bias
    float2 ScreenSize;
    float2 InvScreenSize;
    float4 ShadowTemporalParams; // x: frameIndex, y: hasHistory, z: blendAlpha, w: 0
};

cbuffer RayTracingReflectionConstants : register(b0)
{
    row_major float4x4 ReflInvViewProj;
    row_major float4x4 ReflViewProj;
    row_major float4x4 ReflPrevViewProj;
    float4 CameraPos;
    float4 ReflectionParams;  // x: maxDistance, y: roughnessCutoff, z: samples, w: bias
    float2 ReflScreenSize;
    float2 ReflInvScreenSize;
    float4 SunDirIntensity;   // xyz: sun/moon dir, w: intensity
    float4 SunColor;          // rgb: sun/moon color
    float4 AmbientAndCount;   // rgb: ambient/sky fill, w: material count
    float4 ReflTemporalParams; // x: frameIndex, y: hasHistory, z: blendAlpha, w: 0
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

float3 SampleReflectionEnvironmentFallback(float3 direction, float roughness)
{
    float mipLevel = saturate(roughness) * 4.0f;
    float3 environmentRadiance = SkyboxTexture.SampleLevel(LinearSampler, direction, mipLevel).rgb;
    if (all(environmentRadiance <= 0.001f))
    {
        environmentRadiance = lerp(
            float3(0.1f, 0.12f, 0.15f),
            float3(0.35f, 0.5f, 0.7f),
            saturate(direction.y * 0.5f + 0.5f)
        );
    }
    return environmentRadiance;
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

    float frameSeed = fmod(ShadowTemporalParams.x, 16.0f);
    for (uint i = 0; i < numSamples; ++i)
    {
        float2 sampleUV;
        sampleUV.x = Hash21(float2(DTid.xy) + float2((float(i) + frameSeed * 3.0f) * 13.1f, (float(i) + frameSeed) * 7.3f));
        sampleUV.y = Hash21(float2(DTid.xy) + float2((float(i) + frameSeed * 5.0f) * 31.7f, (float(i) + frameSeed) * 19.9f));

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

    // SVGF Temporal Accumulation for soft RT shadows
    if (ShadowTemporalParams.y > 0.5f)
    {
        float4 prevClip = mul(float4(worldPos, 1.0f), ShadowPrevViewProj);
        if (prevClip.w > 1e-4f)
        {
            float2 prevUV = (prevClip.xy / prevClip.w) * float2(0.5f, -0.5f) + 0.5f;
            if (prevUV.x >= 0.0f && prevUV.x <= 1.0f && prevUV.y >= 0.0f && prevUV.y <= 1.0f)
            {
                float prevShadow = HistoryShadowTexture.SampleLevel(LinearSampler, prevUV, 0);
                float alpha = clamp(ShadowTemporalParams.z, 0.08f, 1.0f);
                finalShadow = lerp(prevShadow, finalShadow, alpha);
            }
        }
    }
    OutShadowMask[DTid.xy] = finalShadow;
}

// =========================================================================
// Ray Traced Reflections Compute Shader (GGX Roughness Importance Sampling)
// =========================================================================

float InterleavedGradientNoise(float2 pixelPos)
{
    return frac(52.9829189f * frac(dot(pixelPos, float2(0.06711056f, 0.00583715f))));
}

float3 SampleGGXHalfVector(float2 Xi, float3 N, float roughness)
{
    // Slightly tightened lobe eliminates extreme outlier fireflies on glossy/wet surfaces
    float a = max(roughness * roughness, 0.002f);
    float a2 = a * a;

    float phi = 2.0f * 3.14159265f * Xi.x;
    float cosTheta = sqrt((1.0f - Xi.y) / max(1.0f + (a2 - 1.0f) * Xi.y, 1e-6f));
    float sinTheta = sqrt(max(0.0f, 1.0f - cosTheta * cosTheta));

    float3 H = float3(cos(phi) * sinTheta, sin(phi) * sinTheta, cosTheta);

    float3 T, B;
    CreateOrthonormalBasis(N, T, B);
    return normalize(T * H.x + B * H.y + N * H.z);
}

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
    float roughness = saturate(roughMetal.r);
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
    float3 mirrorR = reflect(V, normal);

    // Physically-based Schlick Fresnel with roughness attenuation (prevents 25x mirror glare on dielectrics like eyes/skin)
    float4 gAlbedo = AlbedoTexture[DTid.xy];
    float3 surfaceAlbedo = gAlbedo.rgb;
    float surfaceMetallic = saturate(gAlbedo.a);
    float NoV = saturate(dot(normal, -V));
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), surfaceAlbedo, surfaceMetallic);
    float3 F = F0 + (max(float3(1.0f - roughness, 1.0f - roughness, 1.0f - roughness), F0) - F0) * pow(1.0f - NoV, 5.0f);

    float bias = ReflectionParams.w > 0.0f ? ReflectionParams.w : 0.03f;
    float3 rayOrigin = worldPos + normal * bias;
    float maxDist = ReflectionParams.x > 0.0f ? ReflectionParams.x : 100.0f;

    // Near-mirror surfaces trace 1 crisp ray; rougher surfaces use GGX importance sampling
    uint requestedSamples = clamp((uint)max(ReflectionParams.z, 1.0f), 1u, 4u);
    uint numSamples = (roughness < 0.04f) ? 1u : requestedSamples;
    float roughFade = 1.0f - saturate(roughness / roughnessCutoff);

    float4 accumResult = float4(0.0f, 0.0f, 0.0f, 0.0f);
    uint matCount = (uint)AmbientAndCount.w;

    float frameIdx = fmod(ReflTemporalParams.x, 16.0f);
    for (uint s = 0u; s < numSamples; ++s)
    {
        float3 R = mirrorR;
        if (roughness >= 0.06f)
        {
            // Temporally-animated Interleaved Gradient Noise (R2 sequence) so 1-2 SPP
            // converges smoothly over frames under SVGF temporal accumulation!
            float2 jitterPos = float2(DTid.xy) + float2((float)s * 5.588238f + frameIdx * 7.548776f, (float)s * 3.141592f + frameIdx * 5.698402f);
            float2 xi;
            xi.x = InterleavedGradientNoise(jitterPos);
            xi.y = InterleavedGradientNoise(jitterPos.yx + float2(17.1f, 31.7f));
            // Keep sample inside core GGX lobe to avoid bright salt-and-pepper emissive dots
            xi.y = min(xi.y, 0.55f);

            float lobeRough = saturate(roughness * 0.65f);
            float3 H = SampleGGXHalfVector(xi, normal, lobeRough);
            float3 sampleR = reflect(V, H);
            if (dot(sampleR, normal) > 0.02f)
            {
                R = normalize(sampleR);
            }
        }

        // Reflection radiance depends on the nearest surface along the ray.
        RayQuery<RAY_FLAG_CULL_NON_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> q;

        RayDesc ray;
        ray.Origin = rayOrigin;
        ray.Direction = R;
        ray.TMin = 0.02f;
        ray.TMax = maxDist;

        q.TraceRayInline(SceneTLAS, RAY_FLAG_NONE, 0xFF, ray);
        while (q.Proceed())
        {
        }

        if (q.CommittedStatus() == COMMITTED_TRIANGLE_HIT)
        {
            float hitT = q.CommittedRayT();
            float3 hitPos = ray.Origin + ray.Direction * hitT;
            float distFade = saturate(1.0f - (hitT / maxDist));
            float hitWeight = distFade * roughFade;

            // AAA World-Space RT Shading (GTA VI / UE5 Lumen style):
            // Evaluate per-(instance, submesh) material & HDR emissive directly from
            // TLAS InstanceID (base material offset) + GeometryIndex (submesh index)!
            uint matIndex = q.CommittedInstanceID() + q.CommittedGeometryIndex();
            float3 worldRadiance = float3(0.0f, 0.0f, 0.0f);
            bool hasWorldMaterial = (matCount > 0u && matIndex < matCount);
            if (hasWorldMaterial)
            {
                RTInstanceMaterial mat = RTMaterials[matIndex];
                float3 albedo = mat.AlbedoRoughness.rgb;
                float hitRoughness = saturate(mat.AlbedoRoughness.a);
                float3 emissive = mat.EmissiveMetallic.rgb;
                float hitMetallic = saturate(mat.EmissiveMetallic.a);

                // Exact DXR 1.1 Barycentric Vertex Normal & UV Interpolation from Global RT Geometry Table
                float3 hitWorldN = float3(0.0f, 1.0f, 0.0f);
                float3 absDir = abs(ray.Direction);
                float2 hitUV = (absDir.y > absDir.x && absDir.y > absDir.z)
                    ? frac(hitPos.xz * 0.25f)
                    : ((absDir.x > absDir.z) ? frac(hitPos.zy * 0.25f) : frac(hitPos.xy * 0.25f));

                if (mat.GeomInfo.z > 0u)
                {
                    uint primIdx = q.CommittedPrimitiveIndex();
                    uint idxBase = mat.GeomInfo.y + primIdx * 3u;
                    uint vtxBase = mat.GeomInfo.x;
                    uint i0 = RTGlobalIndices[idxBase + 0u] + vtxBase;
                    uint i1 = RTGlobalIndices[idxBase + 1u] + vtxBase;
                    uint i2 = RTGlobalIndices[idxBase + 2u] + vtxBase;

                    RTGlobalVertex gv0 = RTGlobalVertices[i0];
                    RTGlobalVertex gv1 = RTGlobalVertices[i1];
                    RTGlobalVertex gv2 = RTGlobalVertices[i2];

                    float2 bary = q.CommittedTriangleBarycentrics();
                    float w0 = 1.0f - bary.x - bary.y;
                    hitUV = gv0.UV * w0 + gv1.UV * bary.x + gv2.UV * bary.y;

                    float3 objN = gv0.Normal * w0 + gv1.Normal * bary.x + gv2.Normal * bary.y;
                    float3x4 objToWorld = q.CommittedObjectToWorld3x4();
                    float3 worldN = mul(objToWorld, float4(objN, 0.0f));
                    float nLen = length(worldN);
                    if (nLen > 1e-4f)
                    {
                        hitWorldN = worldN / nLen;
                        if (dot(hitWorldN, ray.Direction) > 0.0f) hitWorldN = -hitWorldN;
                    }
                }

#ifdef ENGIVIX_BINDLESS_RT
                if (mat.TexInfo.z > 0.5f)
                {
                    uint albedoID = (uint)mat.TexInfo.x;
                    albedo *= g_BindlessTextures[NonUniformResourceIndex(albedoID)].SampleLevel(LinearSampler, hitUV, 1.5f).rgb;
                }
                if (mat.TexInfo.w > 0.5f)
                {
                    uint emissiveID = (uint)mat.TexInfo.y;
                    emissive *= g_BindlessTextures[NonUniformResourceIndex(emissiveID)].SampleLevel(LinearSampler, hitUV, 1.5f).rgb;
                }
#endif

                float3 sunDir = normalize(SunDirIntensity.xyz + float3(0.0f, 1e-4f, 0.0f));
                float hitNdotL = saturate(dot(hitWorldN, sunDir)) * 0.75f + 0.25f;
                float3 directTerm = SunColor.rgb * SunDirIntensity.w * hitNdotL * 0.65f;
                float3 ambientTerm = max(AmbientAndCount.rgb, float3(0.03f, 0.04f, 0.06f));
                float3 envTerm = SampleReflectionEnvironmentFallback(reflect(ray.Direction, hitWorldN), hitRoughness);

                float3 diffuseLit = albedo * (1.0f - hitMetallic) * (directTerm + ambientTerm);
                float3 metalLit = lerp(float3(0.04f, 0.04f, 0.04f), albedo, hitMetallic) * envTerm * 0.55f;
                worldRadiance = emissive + diffuseLit + metalLit;
            }
            else
            {
                worldRadiance = SampleReflectionEnvironmentFallback(R, roughness);
            }

            // Project hit position into screen-space with smooth edge cross-fade into world-space RT radiance
            float4 clipPos = mul(float4(hitPos, 1.0f), ReflViewProj);
            float screenBlend = 0.0f;
            float3 screenRadiance = worldRadiance;
            if (clipPos.w > 1e-4f)
            {
                float2 hitUV = (clipPos.xy / clipPos.w) * float2(0.5f, -0.5f) + 0.5f;
                if (hitUV.x >= 0.0f && hitUV.x <= 1.0f && hitUV.y >= 0.0f && hitUV.y <= 1.0f)
                {
                    screenRadiance = SceneColorTexture.SampleLevel(LinearSampler, hitUV, 0).rgb;
                    float2 edgeDist = min(hitUV, 1.0f - hitUV);
                    screenBlend = saturate(min(edgeDist.x, edgeDist.y) / 0.06f);
                }
            }

            float3 hitRadiance = lerp(worldRadiance, screenRadiance, screenBlend);
            accumResult += float4(hitRadiance * F * hitWeight, hitWeight);
        }
        // On ray miss (sky), do not add sky fallback here — DeferredLighting's Split-Sum Specular IBL
        // already integrates the environment cubemap (adding it here double-counts sky glare on glossy dielectrics).
    }

    OutReflections[DTid.xy] = accumResult / float(numSamples);
}

// =========================================================================
// Bilateral Spatial Denoiser for Rough GGX Ray Traced Reflections
// =========================================================================
[numthreads(8, 8, 1)]
void RayTracedReflectionsDenoiseCS(uint3 DTid : SV_DispatchThreadID)
{
    uint width = (uint)ReflScreenSize.x;
    uint height = (uint)ReflScreenSize.y;
    if (DTid.x >= width || DTid.y >= height)
        return;

    int2 center = int2(DTid.xy);
    float centerDepth = DepthTexture[center];
    float4 centerRefl = RawReflectionsTexture[center];

    if (centerDepth <= 0.0001f || centerDepth >= 0.99999f)
    {
        OutReflections[center] = centerRefl;
        return;
    }

    float centerRough = saturate(RoughnessMetalTexture[center].r);
    // Keep mirror-smooth surfaces crisp (no spatial blur)
    if (centerRough < 0.04f)
    {
        OutReflections[center] = centerRefl;
        return;
    }

    float3 centerNormal = OctahedralDecode(NormalTexture[center].xy);

    // Roughness-adaptive wide bilateral kernel: smooths glossy wet-asphalt GGX streaks
    // into silky reflections while preserving sharp curb/wall/car silhouettes.
    int stepSize = (centerRough > 0.20f) ? 2 : 1;
    float sigmaSpatial = lerp(1.5f, 3.0f, saturate(centerRough / 0.45f));
    float invTwoSigmaSq = 1.0f / (2.0f * sigmaSpatial * sigmaSpatial);

    float4 sumColor = centerRefl;
    float sumWeight = 1.0f;

    [unroll]
    for (int dy = -3; dy <= 3; ++dy)
    {
        [unroll]
        for (int dx = -3; dx <= 3; ++dx)
        {
            if (dx == 0 && dy == 0)
                continue;

            int2 p = center + int2(dx, dy) * stepSize;
            if (p.x < 0 || p.y < 0 || p.x >= (int)width || p.y >= (int)height)
                continue;

            float d = DepthTexture[p];
            if (d <= 0.0001f || d >= 0.99999f)
                continue;

            // Relative depth edge-stop (tolerant across road slope, sharp across objects)
            float depthDiff = abs(d - centerDepth) / max(centerDepth, 1e-4f);
            float wDepth = exp(-depthDiff * 70.0f);

            // Normal edge-stop relaxed for bumpy wet tarmac normal maps (still stops at 90° edges)
            float3 n = OctahedralDecode(NormalTexture[p].xy);
            float wNormal = pow(saturate(dot(centerNormal, n)), 8.0f);

            float r = saturate(RoughnessMetalTexture[p].r);
            float wRough = exp(-abs(r - centerRough) * 6.0f);

            float distSq = float(dx * dx + dy * dy);
            float wSpatial = exp(-distSq * invTwoSigmaSq);

            float w = wDepth * wNormal * wRough * wSpatial;
            if (w > 1e-4f)
            {
                sumColor += RawReflectionsTexture[p] * w;
                sumWeight += w;
            }
        }
    }

    float4 spatialDenoised = sumColor / max(sumWeight, 1e-4f);

    // SVGF / NRD Temporal Accumulation with 3x3 Neighborhood Variance Clamping (zero ghosting!)
    if (ReflTemporalParams.y > 0.5f)
    {
        float2 uv = (float2(DTid.xy) + 0.5f) * ReflInvScreenSize;
        float3 worldPos = ReconstructWorldPosition(uv, centerDepth, ReflInvViewProj);
        float4 prevClip = mul(float4(worldPos, 1.0f), ReflPrevViewProj);
        if (prevClip.w > 1e-4f)
        {
            float2 prevUV = (prevClip.xy / prevClip.w) * float2(0.5f, -0.5f) + 0.5f;
            if (prevUV.x >= 0.0f && prevUV.x <= 1.0f && prevUV.y >= 0.0f && prevUV.y <= 1.0f)
            {
                // Compute 3x3 local neighborhood first & second moments for variance clipping
                float4 m1 = float4(0.0f, 0.0f, 0.0f, 0.0f);
                float4 m2 = float4(0.0f, 0.0f, 0.0f, 0.0f);
                float nCount = 0.0f;
                [unroll]
                for (int ny = -1; ny <= 1; ++ny)
                {
                    [unroll]
                    for (int nx = -1; nx <= 1; ++nx)
                    {
                        int2 np = clamp(center + int2(nx, ny), int2(0, 0), int2((int)width - 1, (int)height - 1));
                        float4 c = RawReflectionsTexture[np];
                        m1 += c;
                        m2 += c * c;
                        nCount += 1.0f;
                    }
                }
                float4 mu = m1 / nCount;
                float4 sigma = sqrt(max(m2 / nCount - mu * mu, 0.0f));
                float4 boxMin = mu - sigma * 1.35f;
                float4 boxMax = mu + sigma * 1.35f;

                float4 history = HistoryReflectionsTexture.SampleLevel(LinearSampler, prevUV, 0);
                float4 clampedHistory = clamp(history, min(boxMin, spatialDenoised), max(boxMax, spatialDenoised));
                float alpha = clamp(ReflTemporalParams.z, 0.08f, 1.0f);
                spatialDenoised = lerp(clampedHistory, spatialDenoised, alpha);
            }
        }
    }

    OutReflections[center] = spatialDenoised;
}
