// =========================================================================
// VolumetricFog.hlsl - Engivix NVRHI Temporal Froxel Volumetric Fog
// Features:
//   - 160x90x64 Exponential Froxel Grid (Compute Inject + Integrate)
//   - Temporal Reprojection with History Clamp (PrevViewProj)
//   - Local Point Lights & Spot Lights (Stadium Floodlights!)
//   - Dual-lobe Mie + 2-octave Multi-Scattering Directional Sun + CSM
//   - Legacy per-pixel raymarch fallback retained for D3D11 compatibility
// Supports: D3D11 (DXBC 5.0), D3D12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =========================================================================

cbuffer VolumetricFogConstantBuffer : register(b0)
{
    row_major float4x4 g_InvViewProj;
    row_major float4x4 g_LightSpaceMatrix;
    float4 g_CameraPos;             // xyz: camPos, w: MaxDistance
    float4 g_SunDir;                // xyz: light forward dir, w: SunIntensity
    float4 g_SunColor;              // rgb: SunColor, w: AnisotropyG (e.g. 0.72)
    float4 g_FogParams;             // x: Density, y: HeightFalloff, z: GroundHeight, w: ScatteringCoeff
    float4 g_ScreenAndStepParams;   // x: width, y: height, z: RaySteps (e.g. 32), w: JitterAmount
    row_major float4x4 g_CascadeLightSpaceMatrices[4];
    float4 g_CascadeSplits;         // x: c0, y: c1, z: c2, w: c3
    row_major float4x4 g_PrevViewProj;
    float4 g_FroxelParams;          // x: NearPlane, y: TemporalBlend, z: PointLightCount, w: SpotLightCount
    float4 g_FroxelGridSize;        // xyz: 160, 90, 64, w: FrameIndex
};

struct FogPointLight {
    float4 Position;   // xyz: Position, w: Radius
    float4 Color;      // rgb: Color, w: Intensity
    float4 Params;     // x: Falloff, y: CastShadows, z: DepthBias, w: NormalBias
};

struct FogSpotLight {
    float4 Position;   // xyz: Position, w: Range
    float4 Direction;  // xyz: Direction, w: Intensity
    float4 Color;      // rgb: Color, w: Falloff
    float4 Params;     // x: cos(Inner), y: cos(Outer), z: CastShadows, w: NormalBias
};

Texture2D g_GBufferDepth               : register(t0);
Texture2DArray g_ShadowMap             : register(t1);
Texture3D<float4> g_FroxelHistory      : register(t2);
StructuredBuffer<FogPointLight> g_FogPointLights : register(t3);
StructuredBuffer<FogSpotLight> g_FogSpotLights   : register(t4);
Texture3D<float4> g_FroxelIntegrated   : register(t5);
SamplerState g_Sampler                 : register(s0);
SamplerComparisonState g_ShadowSampler : register(s1);

RWTexture3D<float4> g_FroxelScatteringOut : register(u0);
RWTexture3D<float4> g_FroxelIntegratedOut : register(u0);

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

FullscreenVSOutput volumetricFogVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

static const float PI = 3.14159265359f;

// Interleaved Gradient Noise for artifact-free temporal/spatial dithering
float InterleavedGradientNoise(float2 pixelPos)
{
    float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
    return frac(magic.z * frac(dot(pixelPos, magic.xy)));
}

// Cornette-Shanks / Henyey-Greenstein phase function for forward Mie scattering
float PhaseHenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1.0f + g2 - 2.0f * g * cosTheta, 0.001f);
    return (1.0f - g2) / (4.0f * PI * pow(denom, 1.5f));
}

// Dual-lobe Cornette-Shanks / Henyey-Greenstein phase function (UE5 / Hillaire style)
float PhaseDualLobe(float cosTheta, float g)
{
    const float gBack = -0.3f * g;
    return 0.75f * PhaseHenyeyGreenstein(cosTheta, g) + 0.25f * PhaseHenyeyGreenstein(cosTheta, gBack);
}

// Multi-scattering approximation (Wrenninge / Frostbite 2-octave sum)
float3 EvaluateMultiScattering(float3 sunRadiance, float3 ambientRadiance, float density, float scatteringCoeff, float shadowFactor, float cosTheta, float g, float opticalDepth)
{
    float3 totalScatter = float3(0.0f, 0.0f, 0.0f);
    float a = 1.0f;
    float b = 1.0f;
    float c = 1.0f;

    [unroll]
    for (int oct = 0; oct < 2; ++oct)
    {
        float phase = (oct == 0)
            ? PhaseDualLobe(cosTheta, g * c)
            : (1.0f / (4.0f * PI));
        float octShadow = (oct == 0) ? shadowFactor : lerp(shadowFactor, 1.0f, 0.65f);
        float energyBoost = exp(-opticalDepth * b * 0.25f);
        totalScatter += a * (sunRadiance * phase * octShadow + ambientRadiance * (1.0f / (4.0f * PI))) * energyBoost;
        a *= 0.45f;
        b *= 0.50f;
        c *= 0.50f;
    }

    return totalScatter * (density * scatteringCoeff);
}

// Exponential slice distribution: crisp near camera, long range for stadiums
float SliceToLinearDepth(float sliceNorm, float nearDist, float farDist)
{
    return nearDist * pow(max(farDist / max(nearDist, 0.01f), 1.01f), saturate(sliceNorm));
}

float LinearDepthToSlice(float dist, float nearDist, float farDist)
{
    float ratio = max(dist, nearDist) / max(nearDist, 0.01f);
    float denom = log(max(farDist / max(nearDist, 0.01f), 1.01f));
    return saturate(log(max(ratio, 1.0f)) / max(denom, 1e-4f));
}

float3 ReconstructWorldPosFromRay(float2 uv, float linearDist)
{
    float4 farClip = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 1.0f, 1.0f);
    float4 farWorldH = mul(farClip, g_InvViewProj);
    float3 farWorld = farWorldH.xyz / max(abs(farWorldH.w), 1e-6f);
    float3 rayDir = normalize(farWorld - g_CameraPos.xyz);
    return g_CameraPos.xyz + rayDir * linearDist;
}

float SampleDirectionalShadow(float3 samplePos, float distFromCam)
{
    if (distFromCam > g_CascadeSplits[3]) return 1.0f;

    int cascadeIdx = 3;
    [unroll]
    for (int c = 0; c < 3; ++c)
    {
        if (distFromCam < g_CascadeSplits[c])
        {
            cascadeIdx = c;
            break;
        }
    }

    float4 lightSpacePos = mul(float4(samplePos, 1.0f), g_CascadeLightSpaceMatrices[cascadeIdx]);
    float3 projCoords = lightSpacePos.xyz / max(abs(lightSpacePos.w), 1e-6f);
    if (projCoords.z < 0.0f || projCoords.z > 1.0f) return 1.0f;

    float2 shadowUV;
    shadowUV.x = projCoords.x * 0.5f + 0.5f;
    shadowUV.y = -projCoords.y * 0.5f + 0.5f;
    if (shadowUV.x < 0.001f || shadowUV.x > 0.999f || shadowUV.y < 0.001f || shadowUV.y > 0.999f) return 1.0f;

    return g_ShadowMap.SampleCmpLevelZero(g_ShadowSampler, float3(shadowUV, float(cascadeIdx)), projCoords.z - 0.002f);
}

// =========================================================================
// Froxel Compute Pass 1: Light & Participating Media Injection + Temporal Reprojection
// Grid: 160 x 90 x 64
// =========================================================================
[numthreads(8, 8, 1)]
void froxelInjectCS(uint3 tid : SV_DispatchThreadID)
{
    uint3 gridSize = uint3(max(g_FroxelGridSize.xyz, float3(1.0f, 1.0f, 1.0f)));
    if (tid.x >= gridSize.x || tid.y >= gridSize.y || tid.z >= gridSize.z)
    {
        return;
    }

    float nearDist = max(g_FroxelParams.x, 0.2f);
    float farDist = g_CameraPos.w > 0.0f ? g_CameraPos.w : 120.0f;
    float jitter = InterleavedGradientNoise(float2(tid.xy) + float2(g_FroxelGridSize.w * 5.588f, tid.z * 1.618f));
    float2 uv = (float2(tid.xy) + 0.5f) / float2(gridSize.xy);
    float sliceNorm = (float(tid.z) + lerp(0.5f, jitter, g_ScreenAndStepParams.w)) / float(gridSize.z);
    float linearDist = SliceToLinearDepth(sliceNorm, nearDist, farDist);

    float3 worldPos = ReconstructWorldPosFromRay(uv, linearDist);
    float3 viewVec = worldPos - g_CameraPos.xyz;
    float3 rayDir = normalize(viewVec);

    float baseDensity = g_FogParams.x;
    float heightFalloff = g_FogParams.y;
    float groundHeight = g_FogParams.z;
    float scatteringCoeff = g_FogParams.w;

    float density = baseDensity * exp(-heightFalloff * max(0.0f, worldPos.y - groundHeight));
    float extinction = density * scatteringCoeff;

    float3 inScattering = float3(0.0f, 0.0f, 0.0f);
    if (density > 0.0001f)
    {
        // 1. Directional Sun (dual-lobe Mie + 2-octave multi-scattering + CSM shadow)
        float3 sunDirToLight = normalize(-g_SunDir.xyz);
        float cosThetaSun = dot(rayDir, sunDirToLight);
        float gAniso = clamp(g_SunColor.w, -0.9f, 0.95f);
        float shadowFactor = SampleDirectionalShadow(worldPos, linearDist);
        float3 sunRadiance = g_SunColor.rgb * g_SunDir.w;
        float3 ambientRadiance = lerp(float3(0.18f, 0.24f, 0.34f), g_SunColor.rgb * 0.22f, 0.35f) * max(g_SunDir.w * 0.35f, 0.15f);

        inScattering += EvaluateMultiScattering(
            sunRadiance, ambientRadiance, density, scatteringCoeff, shadowFactor, cosThetaSun, gAniso, linearDist * extinction * 0.5f
        );

        // 2. Local Point Lights (Stadium bulbs, torches, portals)
        uint pointCount = uint(min(g_FroxelParams.z, 128.0f));
        for (uint p = 0; p < pointCount; ++p)
        {
            FogPointLight pl = g_FogPointLights[p];
            float3 toLight = pl.Position.xyz - worldPos;
            float distSq = dot(toLight, toLight);
            float radius = max(pl.Position.w, 0.01f);
            float radiusSq = radius * radius;
            if (distSq >= radiusSq) continue;

            float dist = sqrt(max(distSq, 1e-5f));
            float3 L = toLight / dist;
            float win = saturate(1.0f - (distSq / radiusSq));
            win *= win;
            float atten = win / max(distSq + 1.0f, 1.0f);
            float phase = PhaseDualLobe(dot(rayDir, L), gAniso * 0.85f);
            inScattering += pl.Color.rgb * (pl.Color.w * atten * phase * density * scatteringCoeff);
        }

        // 3. Local Spot Lights (Stadium floodlights!)
        uint spotCount = uint(min(g_FroxelParams.w, 64.0f));
        for (uint s = 0; s < spotCount; ++s)
        {
            FogSpotLight sl = g_FogSpotLights[s];
            float3 toLight = sl.Position.xyz - worldPos;
            float distSq = dot(toLight, toLight);
            float range = max(sl.Position.w, 0.01f);
            float rangeSq = range * range;
            if (distSq >= rangeSq) continue;

            float dist = sqrt(max(distSq, 1e-5f));
            float3 L = toLight / dist;
            float cosAngle = dot(-L, normalize(sl.Direction.xyz));
            float cosOuter = sl.Params.y;
            float cosInner = max(sl.Params.x, cosOuter + 0.001f);
            float cone = saturate((cosAngle - cosOuter) / (cosInner - cosOuter));
            if (cone <= 0.0f) continue;

            float win = saturate(1.0f - (distSq / rangeSq));
            win *= win;
            float atten = (win * cone * cone) / max(distSq + 1.0f, 1.0f);
            float phase = PhaseDualLobe(dot(rayDir, L), gAniso);
            inScattering += sl.Color.rgb * (sl.Direction.w * atten * phase * density * scatteringCoeff);
        }
    }

    float4 currentSample = float4(clamp(inScattering, 0.0f, 8.0f), extinction);

    // 4. Temporal Reprojection against previous frame froxel history
    float temporalBlend = saturate(g_FroxelParams.y);
    if (temporalBlend > 0.001f)
    {
        float3 unjitteredWorld = ReconstructWorldPosFromRay(uv, SliceToLinearDepth((float(tid.z) + 0.5f) / float(gridSize.z), nearDist, farDist));
        float4 prevClip = mul(float4(unjitteredWorld, 1.0f), g_PrevViewProj);
        if (prevClip.w > 0.001f)
        {
            float2 prevNDC = prevClip.xy / prevClip.w;
            float2 prevUV = float2(prevNDC.x * 0.5f + 0.5f, 0.5f - prevNDC.y * 0.5f);
            float prevZ = LinearDepthToSlice(prevClip.w, nearDist, farDist);
            if (prevUV.x >= 0.0f && prevUV.x <= 1.0f && prevUV.y >= 0.0f && prevUV.y <= 1.0f && prevZ >= 0.0f && prevZ <= 1.0f)
            {
                float4 history = g_FroxelHistory.SampleLevel(g_Sampler, float3(prevUV, prevZ), 0);
                currentSample = lerp(currentSample, history, temporalBlend);
            }
        }
    }

    g_FroxelScatteringOut[tid] = currentSample;
}

// =========================================================================
// Froxel Compute Pass 2: Front-to-Back Beer-Lambert Ray Integration
// =========================================================================
[numthreads(8, 8, 1)]
void froxelIntegrateCS(uint3 tid : SV_DispatchThreadID)
{
    uint3 gridSize = uint3(max(g_FroxelGridSize.xyz, float3(1.0f, 1.0f, 1.0f)));
    if (tid.x >= gridSize.x || tid.y >= gridSize.y)
    {
        return;
    }

    float nearDist = max(g_FroxelParams.x, 0.2f);
    float farDist = g_CameraPos.w > 0.0f ? g_CameraPos.w : 120.0f;

    float3 accumLight = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;
    float prevDist = nearDist;

    for (uint z = 0; z < gridSize.z; ++z)
    {
        float nextDist = SliceToLinearDepth(float(z + 1) / float(gridSize.z), nearDist, farDist);
        float sliceThickness = max(nextDist - prevDist, 0.001f);
        prevDist = nextDist;

        float4 s = g_FroxelHistory[uint3(tid.xy, z)]; // Current injected scattering bound on t2
        float extinction = max(s.w, 0.0f);
        float sliceTrans = exp(-extinction * sliceThickness);

        float3 sliceScatter = s.rgb * (1.0f - sliceTrans) / max(extinction, 1e-4f);
        accumLight += transmittance * sliceScatter;
        transmittance *= sliceTrans;

        g_FroxelIntegratedOut[uint3(tid.xy, z)] = float4(clamp(accumLight, 0.0f, 4.0f), transmittance);
    }
}

// =========================================================================
// Froxel Pass 3: Single-Pass Trilinear Composite onto HDR Scene Color
// Output: (inScattering.rgb, transmittance.a) with SrcBlend=One, DstBlend=SrcAlpha
// =========================================================================
float4 froxelCombinePS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;
    float4 clipPos = float4(input.uv.x * 2.0f - 1.0f, (1.0f - input.uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldH = mul(clipPos, g_InvViewProj);
    float3 worldPos = worldH.xyz / max(abs(worldH.w), 1e-6f);
    float dist = length(worldPos - g_CameraPos.xyz);

    float nearDist = max(g_FroxelParams.x, 0.2f);
    float farDist = g_CameraPos.w > 0.0f ? g_CameraPos.w : 120.0f;
    float zSlice = LinearDepthToSlice(min(dist, farDist), nearDist, farDist);

    float4 fog = g_FroxelIntegrated.SampleLevel(g_Sampler, float3(input.uv, zSlice), 0);
    if (depth <= 0.0001f || depth >= 0.9999f)
    {
        fog.rgb *= 0.25f;
        fog.a = lerp(1.0f, fog.a, 0.35f);
    }
    return float4(clamp(fog.rgb, 0.0f, 2.0f), saturate(fog.a));
}

// -------------------------------------------------------------------------
// Legacy Pass 1: Volumetric Raymarching & In-Scattering (D3D11 fallback)
// -------------------------------------------------------------------------
float4 volumetricFogPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;
    float4 clipPos = float4(input.uv.x * 2.0f - 1.0f, (1.0f - input.uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 sceneWorldPosH = mul(clipPos, g_InvViewProj);
    float3 sceneWorldPos = sceneWorldPosH.xyz / max(abs(sceneWorldPosH.w), 1e-6f);

    float3 camPos = g_CameraPos.xyz;
    float3 rayDir = sceneWorldPos - camPos;
    float rayLength = length(rayDir);
    rayDir = normalize(rayDir);

    float maxDist = min(rayLength, g_CameraPos.w > 0.0f ? g_CameraPos.w : 120.0f);
    if (maxDist <= 0.01f)
    {
        return float4(0.0f, 0.0f, 0.0f, 1.0f);
    }

    uint numSteps = uint(clamp(g_ScreenAndStepParams.z, 8.0f, 64.0f));
    float stepSize = maxDist / float(numSteps);

    float2 pixelPos = input.uv * g_ScreenAndStepParams.xy;
    float jitter = InterleavedGradientNoise(pixelPos);
    float t = (0.5f + jitter * g_ScreenAndStepParams.w) * stepSize;

    float3 sunDirToLight = normalize(-g_SunDir.xyz);
    float cosTheta = dot(rayDir, sunDirToLight);
    float gAniso = clamp(g_SunColor.w, -0.9f, 0.95f);

    float baseDensity = g_FogParams.x;
    float heightFalloff = g_FogParams.y;
    float groundHeight = g_FogParams.z;
    float scatteringCoeff = g_FogParams.w;

    float3 sunRadiance = g_SunColor.rgb * g_SunDir.w;
    float3 ambientRadiance = lerp(float3(0.18f, 0.24f, 0.34f), g_SunColor.rgb * 0.22f, 0.35f) * max(g_SunDir.w * 0.35f, 0.15f);
    float3 accumInScattering = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;
    float opticalDepth = 0.0f;

    [loop]
    for (uint i = 0; i < numSteps; ++i)
    {
        if (transmittance < 0.005f) break;

        float3 samplePos = camPos + rayDir * t;
        float density = baseDensity * exp(-heightFalloff * max(0.0f, samplePos.y - groundHeight));

        if (density > 0.0001f)
        {
            float shadowFactor = SampleDirectionalShadow(samplePos, t);
            float extinction = density * scatteringCoeff;
            float stepOpticalDepth = extinction * stepSize;
            float stepTransmittance = exp(-stepOpticalDepth);
            float3 stepScattering = EvaluateMultiScattering(
                sunRadiance, ambientRadiance, density, scatteringCoeff, shadowFactor, cosTheta, gAniso, opticalDepth
            );

            accumInScattering += stepScattering * (transmittance * (1.0f - stepTransmittance) / max(extinction, 0.0001f));
            transmittance *= stepTransmittance;
            opticalDepth += stepOpticalDepth;
        }

        t += stepSize;
    }

    if (depth <= 0.0001f || depth >= 0.9999f)
    {
        accumInScattering *= 0.15f;
    }
    accumInScattering = clamp(accumInScattering, 0.0f, 1.5f);
    return float4(accumInScattering, transmittance);
}

Texture2D g_VolumetricFogTex : register(t1);

float LinearFogDepth(float2 uv, float rawDepth)
{
    float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, rawDepth, 1.0f);
    float4 worldH = mul(clipPos, g_InvViewProj);
    float3 worldPos = worldH.xyz / max(abs(worldH.w), 1e-6f);
    return length(worldPos - g_CameraPos.xyz);
}

float4 volumetricFogBlurPS(FullscreenVSOutput input) : SV_Target
{
    float2 texelSize = 1.0f / max(g_ScreenAndStepParams.xy, float2(1.0f, 1.0f));
    float rawCenterDepth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;
    float centerDepth = LinearFogDepth(input.uv, rawCenterDepth);
    float4 centerFog = g_VolumetricFogTex.SampleLevel(g_Sampler, input.uv, 0);

    float4 accumColor = centerFog;
    float totalWeight = 1.0f;

    static const float2 offsets[8] = {
        float2(-1, -1), float2(0, -1), float2(1, -1),
        float2(-1,  0),                float2(1,  0),
        float2(-1,  1), float2(0,  1), float2(1,  1)
    };

    [unroll]
    for (int i = 0; i < 8; ++i)
    {
        float2 sampleUV = input.uv + offsets[i] * texelSize * 1.5f;
        float rawSampleDepth = g_GBufferDepth.SampleLevel(g_Sampler, sampleUV, 0).r;
        float4 sampleFog = g_VolumetricFogTex.SampleLevel(g_Sampler, sampleUV, 0);

        float sampleDepth = LinearFogDepth(sampleUV, rawSampleDepth);
        float depthDiff = abs(centerDepth - sampleDepth);
        float weight = exp(-depthDiff * 0.5f);

        accumColor += sampleFog * weight;
        totalWeight += weight;
    }

    return accumColor / totalWeight;
}

float4 volumetricFogCombinePS(FullscreenVSOutput input) : SV_Target
{
    float4 fog = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0);
    return float4(fog.rgb, 1.0f);
}
