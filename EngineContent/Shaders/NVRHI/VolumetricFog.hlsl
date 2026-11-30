// =========================================================================
// VolumetricFog.hlsl - Engivix NVRHI Volumetric Fog & Light Shafts (God Rays)
// Supports: D3D11 (DXBC 5.0), D3D12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =========================================================================

cbuffer VolumetricFogConstantBuffer : register(b0)
{
    row_major float4x4 g_InvViewProj;
    row_major float4x4 g_LightSpaceMatrix;
    float4 g_CameraPos;             // xyz: camPos, w: MaxDistance
    float4 g_SunDir;               // xyz: light forward dir, w: SunIntensity
    float4 g_SunColor;             // rgb: SunColor, w: AnisotropyG (e.g. 0.72)
    float4 g_FogParams;            // x: Density, y: HeightFalloff, z: GroundHeight, w: ScatteringCoeff
    float4 g_ScreenAndStepParams;  // x: width, y: height, z: RaySteps (e.g. 32), w: JitterAmount
    row_major float4x4 g_CascadeLightSpaceMatrices[4];
    float4 g_CascadeSplits;        // x: c0, y: c1, z: c2, w: c3
};

Texture2D g_GBufferDepth               : register(t0);
Texture2DArray g_ShadowMap             : register(t1);
SamplerState g_Sampler                 : register(s0);
SamplerComparisonState g_ShadowSampler : register(s1);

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

// -------------------------------------------------------------------------
// Pass 1: Volumetric Raymarching & In-Scattering
// -------------------------------------------------------------------------
float4 volumetricFogPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;

    // Reconstruct scene world position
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

    // Jitter ray origin with interleaved gradient noise
    float2 pixelPos = input.uv * g_ScreenAndStepParams.xy;
    float jitter = InterleavedGradientNoise(pixelPos);
    float t = (0.5f + jitter * g_ScreenAndStepParams.w) * stepSize;

    float3 sunDirToLight = normalize(-g_SunDir.xyz);
    float cosTheta = dot(rayDir, sunDirToLight);
    float phase = PhaseHenyeyGreenstein(cosTheta, clamp(g_SunColor.w, -0.9f, 0.95f));

    float baseDensity = g_FogParams.x;
    float heightFalloff = g_FogParams.y;
    float groundHeight = g_FogParams.z;
    float scatteringCoeff = g_FogParams.w;

    float3 sunRadiance = g_SunColor.rgb * g_SunDir.w;
    float3 accumInScattering = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;

    [loop]
    for (uint i = 0; i < numSteps; ++i)
    {
        if (transmittance < 0.005f) break;

        float3 samplePos = camPos + rayDir * t;
        float h = samplePos.y;
        float density = baseDensity * exp(-heightFalloff * max(0.0f, h - groundHeight));

        if (density > 0.0001f)
        {
            // Sample cascaded directional shadow map using dynamic cascade splits
            float distFromCam = t;
            float shadowFactor = 1.0f;

            if (distFromCam <= g_CascadeSplits[3])
            {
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
                float3 projCoords = lightSpacePos.xyz / lightSpacePos.w;

                if (projCoords.z >= 0.0f && projCoords.z <= 1.0f)
                {
                    float2 shadowUV;
                    shadowUV.x = projCoords.x * 0.5f + 0.5f;
                    shadowUV.y = -projCoords.y * 0.5f + 0.5f;

                    if (shadowUV.x >= 0.001f && shadowUV.x <= 0.999f &&
                        shadowUV.y >= 0.001f && shadowUV.y <= 0.999f)
                    {
                        shadowFactor = g_ShadowMap.SampleCmpLevelZero(
                            g_ShadowSampler,
                            float3(shadowUV, float(cascadeIdx)),
                            projCoords.z - 0.002f
                        );
                    }
                }
            }

            // In-scattering integral
            float extinction = density * scatteringCoeff;
            float stepTransmittance = exp(-extinction * stepSize);
            float3 stepScattering = sunRadiance * (density * phase * scatteringCoeff) * shadowFactor;

            accumInScattering += stepScattering * (transmittance * (1.0f - stepTransmittance) / max(extinction, 0.0001f));
            transmittance *= stepTransmittance;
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

// -------------------------------------------------------------------------
// Pass 2: Bilateral Depth-Aware Smoothing Filter
// -------------------------------------------------------------------------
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
    float2 texelSize = 1.0f / g_ScreenAndStepParams.xy;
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

// -------------------------------------------------------------------------
// Pass 3: Composite Volumetric Fog onto Scene Color (Additive In-Scattering)
// -------------------------------------------------------------------------
float4 volumetricFogCombinePS(FullscreenVSOutput input) : SV_Target
{
    float4 fog = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0); // Using t0 for input fog texture
    return float4(fog.rgb, 1.0f);
}
