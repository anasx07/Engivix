// =========================================================================
// VolumetricClouds.hlsl - Engivix NVRHI Volumetric 3D Clouds & Atmosphere
// Supports: D3D11 (DXBC 5.0), D3D12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =========================================================================

cbuffer VolumetricCloudsConstantBuffer : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4 g_CameraPos;                // xyz: camPos, w: TotalTime
    float4 g_SunDir;                  // xyz: normalized sunDir (pointing away from sun), w: SunIntensity
    float4 g_SunColor;                // rgb: SunColor, w: AnisotropyG (e.g. 0.7f)
    float4 g_CloudParams;             // x: CloudCoverage (0..1), y: CloudDensity, z: CloudHeightMin, w: CloudHeightMax
    float4 g_WindParams;              // xyz: WindDirection (normalized), w: WindSpeed
    float4 g_ExtinctionAndScattering; // x: Absorption (Beer), y: Scattering (HG), z: DetailStrength, w: DetailScale
    float4 g_StepAndScreenParams;     // x: RenderWidth, y: RenderHeight, z: RaySteps (e.g. 48), w: LightSteps (e.g. 6)
    float4 g_AmbientAndBaseColor;     // rgb: BaseColor, w: SilverLiningIntensity
    float4 g_MultiScatteringParams;   // x: MultiScattering, y: SilverLiningSpread, z: WeatherScale, w: StarsVisibility
};

Texture2D g_GBufferDepth : register(t0);
SamplerState g_Sampler   : register(s0);

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

FullscreenVSOutput cloudsVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

static const float PI = 3.14159265359f;
static const float PLANET_RADIUS = 6360000.0f; // Earth radius in meters

// Interleaved Gradient Noise for artifact-free spatial dithering
float InterleavedGradientNoise(float2 pixelPos)
{
    float3 magic = float3(0.06711056f, 0.00583715f, 52.9829189f);
    return frac(magic.z * frac(dot(pixelPos, magic.xy)));
}

// 3D Hash functions
float3 hash33(float3 p)
{
    p = float3(dot(p, float3(127.1f, 311.7f, 74.7f)),
               dot(p, float3(269.5f, 183.3f, 246.1f)),
               dot(p, float3(113.5f, 271.9f, 124.6f)));
    return frac(sin(p) * 43758.5453123f);
}

float hash31(float3 p)
{
    float3 p3 = frac(p * 0.1031f);
    p3 += dot(p3, p3.yzx + 33.33f);
    return frac((p3.x + p3.y) * p3.z);
}

// 3D Value Noise with cubic Hermite interpolation
float noise3D(float3 p)
{
    float3 i = floor(p);
    float3 f = frac(p);
    float3 u = f * f * (3.0f - 2.0f * f);

    float n000 = hash31(i + float3(0.0f, 0.0f, 0.0f));
    float n100 = hash31(i + float3(1.0f, 0.0f, 0.0f));
    float n010 = hash31(i + float3(0.0f, 1.0f, 0.0f));
    float n110 = hash31(i + float3(1.0f, 1.0f, 0.0f));
    float n001 = hash31(i + float3(0.0f, 0.0f, 1.0f));
    float n101 = hash31(i + float3(1.0f, 0.0f, 1.0f));
    float n011 = hash31(i + float3(0.0f, 1.0f, 1.0f));
    float n111 = hash31(i + float3(1.0f, 1.0f, 1.0f));

    return lerp(
        lerp(lerp(n000, n100, u.x), lerp(n010, n110, u.x), u.y),
        lerp(lerp(n001, n101, u.x), lerp(n011, n111, u.x), u.y),
        u.z
    );
}

// 3D Worley (Cellular) Noise - produces billowy, puffy cumulus cells
float worley3D(float3 p)
{
    float3 id = floor(p);
    float3 fd = frac(p);
    float minDist = 1.0f;

    [unroll]
    for (int x = -1; x <= 1; ++x)
    {
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            [unroll]
            for (int z = -1; z <= 1; ++z)
            {
                float3 neighbor = float3(float(x), float(y), float(z));
                float3 pt = hash33(id + neighbor);
                float3 diff = neighbor + pt - fd;
                float dist = dot(diff, diff);
                minDist = min(minDist, dist);
            }
        }
    }
    return 1.0f - saturate(sqrt(minDist));
}

// Multi-octave Perlin-Worley FBM for macro cloud billows
float perlinWorleyFBM(float3 p)
{
    float pNoise = noise3D(p * 1.0f) * 0.5f + noise3D(p * 2.02f) * 0.25f + noise3D(p * 4.05f) * 0.125f;
    float wNoise = worley3D(p * 0.8f);
    return lerp(wNoise, pNoise, 0.45f);
}

// Detail erosion noise (high-frequency Worley)
float detailWorleyFBM(float3 p)
{
    return worley3D(p * 2.0f) * 0.6f + worley3D(p * 4.0f) * 0.4f;
}

// Atmospheric curved shell ray intersection
bool IntersectAtmosphereShell(float3 ro, float3 rd, float rInner, float rOuter, out float tEnter, out float tExit)
{
    float3 planetCenter = float3(ro.x, -PLANET_RADIUS, ro.z);
    float3 d = ro - planetCenter;

    // Outer sphere intersection
    float bOuter = dot(rd, d);
    float cOuter = dot(d, d) - rOuter * rOuter;
    float discOuter = bOuter * bOuter - cOuter;
    if (discOuter < 0.0f)
    {
        tEnter = 0.0f;
        tExit = 0.0f;
        return false;
    }

    float sqrtDiscOuter = sqrt(discOuter);
    float t0Outer = -bOuter - sqrtDiscOuter;
    float t1Outer = -bOuter + sqrtDiscOuter;

    // Inner sphere intersection
    float cInner = dot(d, d) - rInner * rInner;
    float discInner = bOuter * bOuter - cInner;
    float t0Inner = 0.0f;
    float t1Inner = 0.0f;
    bool hitInner = false;

    if (discInner >= 0.0f)
    {
        float sqrtDiscInner = sqrt(discInner);
        t0Inner = -bOuter - sqrtDiscInner;
        t1Inner = -bOuter + sqrtDiscInner;
        hitInner = true;
    }

    float camAltitude = length(d) - PLANET_RADIUS;

    if (camAltitude < rInner - PLANET_RADIUS)
    {
        // Camera below clouds (ground perspective)
        if (!hitInner || t1Inner <= 0.0f)
        {
            tEnter = 0.0f;
            tExit = 0.0f;
            return false;
        }
        tEnter = max(t1Inner, 0.0f);
        tExit = max(t1Outer, 0.0f);
    }
    else if (camAltitude > rOuter - PLANET_RADIUS)
    {
        // Camera above cloud layer (orbit / space view)
        if (t0Outer <= 0.0f)
        {
            tEnter = 0.0f;
            tExit = 0.0f;
            return false;
        }
        tEnter = t0Outer;
        tExit = hitInner && t0Inner > 0.0f ? t0Inner : t1Outer;
    }
    else
    {
        // Camera inside cloud layer
        tEnter = 0.0f;
        tExit = hitInner && t0Inner > 0.0f ? t0Inner : t1Outer;
    }

    return tExit > tEnter && tExit > 0.0f;
}

// Height density curve
float GetHeightDensityEnvelope(float hNorm)
{
    float bottomFade = smoothstep(0.0f, 0.18f, hNorm);
    float topFade = smoothstep(1.0f, 0.65f, hNorm);
    return bottomFade * topFade;
}

// Sample cloud density at world coordinate P
float SampleCloudDensity(float3 p, float hNorm, float coverage, float densityMultiplier, float detailStrength, float detailScale)
{
    float heightEnv = GetHeightDensityEnvelope(hNorm);
    if (heightEnv < 0.001f) return 0.0f;

    // Base noise frequency
    float3 basePos = p * 0.00015f;
    float baseNoise = perlinWorleyFBM(basePos);

    // Weather coverage mapping: threshold noise by coverage
    float cloudThreshold = 1.0f - coverage;
    float rawDensity = saturate((baseNoise - cloudThreshold) / max(coverage, 0.05f));
    rawDensity *= heightEnv;

    if (rawDensity > 0.01f && detailStrength > 0.0f)
    {
        // Erode edges with high-frequency detail noise
        float3 detailPos = p * detailScale;
        float detailNoise = detailWorleyFBM(detailPos);
        rawDensity = saturate(rawDensity - (1.0f - detailNoise) * detailStrength * (1.0f - hNorm * 0.5f));
    }

    return rawDensity * densityMultiplier;
}

// Henyey-Greenstein phase function
float HenyeyGreenstein(float cosTheta, float g)
{
    float g2 = g * g;
    float denom = max(1.0f + g2 - 2.0f * g * cosTheta, 0.001f);
    return (1.0f - g2) / (4.0f * PI * pow(denom, 1.5f));
}

// Dual-lobe phase function (silver lining forward scattering + soft backward reflection)
float DualLobePhase(float cosTheta, float forwardG, float silverSpread)
{
    float forward = HenyeyGreenstein(cosTheta, forwardG);
    float backward = HenyeyGreenstein(cosTheta, -forwardG * 0.35f);
    return lerp(backward, forward, silverSpread);
}

// Night Stars procedural generator
float3 RenderStars(float3 dir, float visibility)
{
    if (visibility <= 0.001f) return float3(0.0f, 0.0f, 0.0f);

    float3 p = dir * 280.0f;
    float n = hash31(floor(p));
    if (n > 0.993f)
    {
        float starIntensity = pow((n - 0.993f) / 0.007f, 3.0f);
        float twinkle = 0.7f + 0.3f * sin(g_CameraPos.w * 3.5f + n * 45.0f);
        float3 starColor = lerp(float3(0.8f, 0.9f, 1.0f), float3(1.0f, 0.85f, 0.6f), frac(n * 13.7f));
        return starColor * (starIntensity * twinkle * visibility * 1.8f);
    }
    return float3(0.0f, 0.0f, 0.0f);
}

// -------------------------------------------------------------------------
// Pass 1: Volumetric Clouds Raymarching
// -------------------------------------------------------------------------
float4 cloudsPS(FullscreenVSOutput input) : SV_Target
{
    float depth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;

    // World position reconstruction from depth
    float4 clipPos = float4(input.uv.x * 2.0f - 1.0f, (1.0f - input.uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 sceneWorldPosH = mul(clipPos, g_InvViewProj);
    float3 sceneWorldPos = sceneWorldPosH.xyz / max(abs(sceneWorldPosH.w), 1e-6f);

    float3 camPos = g_CameraPos.xyz;
    float3 rayDir = sceneWorldPos - camPos;
    float sceneDist = length(rayDir);
    rayDir = normalize(rayDir);

    float coverage = clamp(g_CloudParams.x, 0.0f, 1.0f);
    float densityMul = max(g_CloudParams.y, 0.0f);
    float hMin = max(g_CloudParams.z, 200.0f);
    float hMax = max(g_CloudParams.w, hMin + 200.0f);

    float rInner = PLANET_RADIUS + hMin;
    float rOuter = PLANET_RADIUS + hMax;

    float tEnter = 0.0f;
    float tExit = 0.0f;
    bool hitShell = IntersectAtmosphereShell(camPos, rayDir, rInner, rOuter, tEnter, tExit);

    // Geometry occlusion test:
    float4 nearTest = mul(float4(0.0f, 0.0f, 1.0f, 1.0f), g_InvViewProj);
    float4 farTest  = mul(float4(0.0f, 0.0f, 0.0f, 1.0f), g_InvViewProj);
    bool isReversedZ = (abs(nearTest.w) > abs(farTest.w));
    bool hasGeometry = isReversedZ ? (depth > 0.0001f) : (depth < 0.9999f);

    // If sky is completely clear or ray doesn't intersect cloud layer
    if (!hitShell || coverage < 0.01f || densityMul < 0.0001f)
    {
        float3 stars = hasGeometry ? float3(0.0f, 0.0f, 0.0f) : RenderStars(rayDir, g_MultiScatteringParams.w);
        return float4(stars, 0.0f);
    }

    if (hasGeometry && sceneDist < tEnter)
    {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    // If scene geometry is inside the cloud volume, clamp tExit
    if (hasGeometry && sceneDist < tExit)
    {
        tExit = sceneDist;
    }

    float marchDist = tExit - tEnter;
    if (marchDist <= 1.0f)
    {
        float3 stars = RenderStars(rayDir, g_MultiScatteringParams.w);
        return float4(stars, 0.0f);
    }

    uint numSteps = uint(clamp(g_StepAndScreenParams.z, 16.0f, 96.0f));
    float stepSize = marchDist / float(numSteps);

    // Interleaved Gradient dithering
    float2 pixelPos = input.uv * g_StepAndScreenParams.xy;
    float jitter = InterleavedGradientNoise(pixelPos);
    float t = tEnter + jitter * stepSize;

    float3 sunDirToLight = normalize(-g_SunDir.xyz);
    float cosTheta = dot(rayDir, sunDirToLight);
    float phase = DualLobePhase(cosTheta, clamp(g_SunColor.w, 0.1f, 0.95f), clamp(g_MultiScatteringParams.y, 0.1f, 0.95f));
    phase *= (1.0f + g_AmbientAndBaseColor.w * 0.5f); // Silver lining boost

    float absorption = max(g_ExtinctionAndScattering.x, 0.0001f);
    float scattering = max(g_ExtinctionAndScattering.y, 0.0001f);
    float extinction = absorption + scattering;
    float detailStrength = g_ExtinctionAndScattering.z;
    float detailScale = g_ExtinctionAndScattering.w > 0.00001f ? g_ExtinctionAndScattering.w : 0.0005f;

    float3 windVector = normalize(g_WindParams.xyz);
    float3 windOffset = windVector * (g_WindParams.w * g_CameraPos.w);

    float3 sunRadiance = g_SunColor.rgb * g_SunDir.w;
    float3 baseCloudColor = g_AmbientAndBaseColor.rgb;
    float3 ambientSky = sunRadiance * float3(0.2f, 0.28f, 0.45f) + float3(0.04f, 0.06f, 0.12f);

    float3 accumRadiance = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;
    uint numLightSteps = uint(clamp(g_StepAndScreenParams.w, 3.0f, 12.0f));

    [loop]
    for (uint i = 0; i < numSteps; ++i)
    {
        if (transmittance < 0.01f || t > tExit)
        {
            break;
        }

        float3 samplePos = camPos + rayDir * t;
        float sampleAlt = length(samplePos - float3(camPos.x, -PLANET_RADIUS, camPos.z)) - PLANET_RADIUS;
        float hNorm = saturate((sampleAlt - hMin) / max(hMax - hMin, 1.0f));

        float density = SampleCloudDensity(samplePos + windOffset, hNorm, coverage, densityMul, detailStrength, detailScale);

        if (density > 0.0001f)
        {
            // Light Raymarching to Sun / Moon
            float lightOpticalDepth = 0.0f;
            float lightStepSize = (hMax - hMin) / (float(numLightSteps) * 3.5f);

            [unroll]
            for (uint l = 0; l < 6; ++l)
            {
                if (l >= numLightSteps) break;
                float3 lightPos = samplePos + sunDirToLight * ((float(l) + 0.5f) * lightStepSize);
                float lAlt = length(lightPos - float3(camPos.x, -PLANET_RADIUS, camPos.z)) - PLANET_RADIUS;
                float lNorm = saturate((lAlt - hMin) / max(hMax - hMin, 1.0f));
                float lDensity = SampleCloudDensity(lightPos + windOffset, lNorm, coverage, densityMul, 0.0f, detailScale);
                lightOpticalDepth += lDensity * lightStepSize;
            }

            // Beer-Lambert Law & Multiple scattering approximation
            float beerLight = exp(-lightOpticalDepth * extinction);
            float multiScatter = exp(-lightOpticalDepth * extinction * 0.25f);
            float lightTransmittance = lerp(beerLight, multiScatter, clamp(g_MultiScatteringParams.x, 0.0f, 0.8f));

            // Powder sugar effect: enhances contrast along cloud edges
            float powderSugar = 1.0f - exp(-lightOpticalDepth * 2.0f);
            lightTransmittance *= lerp(1.0f, powderSugar, 0.65f);

            float3 lightScattering = sunRadiance * lightTransmittance * phase;
            float3 ambientScattering = ambientSky * (0.35f + 0.65f * hNorm);
            float3 inScattering = (lightScattering + ambientScattering) * baseCloudColor * scattering;

            // Primary ray extinction
            float stepOpticalDepth = density * stepSize * extinction;
            float stepTransmittance = exp(-stepOpticalDepth);

            accumRadiance += inScattering * (transmittance * (1.0f - stepTransmittance) / max(extinction, 0.0001f));
            transmittance *= stepTransmittance;
        }

        t += stepSize;
    }

    float cloudAlpha = 1.0f - saturate(transmittance);

    // Background Stars (visible where clouds are thin or absent)
    float3 stars = RenderStars(rayDir, g_MultiScatteringParams.w * transmittance);

    return float4(accumRadiance + stars, cloudAlpha);
}

// -------------------------------------------------------------------------
// Pass 2: Volumetric Clouds Alpha Composite Combine
// -------------------------------------------------------------------------
Texture2D g_CloudsTexture : register(t0);

float4 cloudsCombinePS(FullscreenVSOutput input) : SV_Target
{
    return g_CloudsTexture.SampleLevel(g_Sampler, input.uv, 0);
}
