// =========================================================================
// ProceduralSky.hlsl - Engivix NVRHI Physical Atmosphere & Procedural Sky
// Supports: D3D11 (DXBC 5.0), D3D12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =========================================================================

cbuffer ProceduralSkyConstantBuffer : register(b0)
{
    row_major float4x4 g_InvViewProj;
    float4 g_CameraPos;             // xyz: camPos, w: SunIntensity
    float4 g_SunDir;               // xyz: normalized sunDir (pointing away from sun), w: SunDiskSize
    float4 g_SunColor;             // rgb: SunColor, w: Time
    float4 g_RayleighParams;       // xyz: RayleighScattering, w: RayleighScaleHeight
    float4 g_MieParams;            // xyz: MieScattering, w: MieScaleHeight
    float4 g_AtmosphereParams;     // x: PlanetRadius, y: AtmosphereRadius, z: MieDirectionalG, w: padding
    float4 g_SkyAndHorizonTint;    // rgb: SkyTint, w: CloudsDensity
    float4 g_HorizonTintAndClouds; // rgb: HorizonTint, w: CloudsHeight
};

Texture2D g_GBufferDepth : register(t0);
SamplerState g_Sampler   : register(s0);

struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv : TEXCOORD0;
};

FullscreenVSOutput skyVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

static const float PI = 3.14159265359f;

float hash21(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.1031f);
    p3 += dot(p3, p3.yzx + 33.33f);
    return frac((p3.x + p3.y) * p3.z);
}

float noise2D(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    return lerp(
        lerp(hash21(i + float2(0.0f, 0.0f)), hash21(i + float2(1.0f, 0.0f)), u.x),
        lerp(hash21(i + float2(0.0f, 1.0f)), hash21(i + float2(1.0f, 1.0f)), u.x),
        u.y
    );
}

float fbm2D(float2 p)
{
    float v = 0.0f;
    float a = 0.5f;
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        v += a * noise2D(p);
        p = p * 2.05f + float2(13.1f, 17.4f);
        a *= 0.5f;
    }
    return v;
}

float4 skyPS(FullscreenVSOutput input) : SV_Target
{
    // Discard pixels where foreground geometry is present
    float depth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;
    bool isReversedZ = (g_AtmosphereParams.w > 0.5f);
    if (isReversedZ ? (depth > 0.0001f) : (depth < 0.9999f))
    {
        discard;
    }

    // Reconstruct world-space viewing ray (far plane in Reversed-Z is 0.0f, in standard is 1.0f)
    float4 clipPos = float4(input.uv.x * 2.0f - 1.0f, (1.0f - input.uv.y) * 2.0f - 1.0f, isReversedZ ? 0.0f : 1.0f, 1.0f);
    float4 worldPosH = mul(clipPos, g_InvViewProj);
    float3 worldPos = worldPosH.xyz / worldPosH.w;
    float3 rayDir = normalize(worldPos - g_CameraPos.xyz);

    // Sun direction pointing to the sun
    float3 sunDirToLight = normalize(-g_SunDir.xyz);
    float sunIntensity = max(g_CameraPos.w, 0.0f);
    float3 sunColor = g_SunColor.rgb * sunIntensity;

    float up = rayDir.y;
    float sunDot = max(dot(rayDir, sunDirToLight), 0.0f);

    // Analytical Rayleigh and atmospheric chromatic gradient
    float3 skyTint = g_SkyAndHorizonTint.rgb;
    float3 horizonTint = g_HorizonTintAndClouds.rgb;

    float skySunFactor = clamp(sunIntensity, 0.2f, 2.5f);
    float3 skySunColor = g_SunColor.rgb * skySunFactor;

    // Zenith is deep atmospheric blue, horizon is brighter and warm
    float3 zenithSky = skySunColor * float3(0.18f, 0.32f, 0.56f) * skyTint;
    float3 horizonSky = skySunColor * float3(0.42f, 0.46f, 0.52f) * horizonTint;
    float3 groundTone = horizonSky * float3(0.70f, 0.72f, 0.76f); // Atmospheric ground haze matching horizon

    float3 skyColor = float3(0.0f, 0.0f, 0.0f);

    if (up >= 0.0f)
    {
        float h = pow(saturate(up), 0.55f);
        skyColor = lerp(horizonSky, zenithSky, h);

        // Forward Mie scattering solar aureole (corona glow around sun)
        float g = clamp(g_AtmosphereParams.z, 0.6f, 0.98f);
        float g2 = g * g;
        float denom = max(1.0f + g2 - 2.0f * g * sunDot, 0.001f);
        float miePhase = (1.0f - g2) / (4.0f * PI * pow(denom, 1.5f));
        skyColor += sunColor * float3(1.0f, 0.94f, 0.82f) * (miePhase * 0.15f);

        // Crisp Solar Disk
        float sunAngularRadius = g_SunDir.w > 0.0001f ? g_SunDir.w : 0.9996f; // ~0.5 degree disk
        float sunDisk = smoothstep(sunAngularRadius - 0.0005f, sunAngularRadius, sunDot);
        skyColor += sunColor * sunDisk * 12.0f;

        // Procedural Clouds Layer
        float cloudDensity = g_SkyAndHorizonTint.w;
        if (cloudDensity > 0.01f && up > 0.02f)
        {
            float cloudHeight = max(g_HorizonTintAndClouds.w, 800.0f);
            float tCloud = cloudHeight / max(up, 0.03f);
            float2 cloudUV = (g_CameraPos.xz + rayDir.xz * tCloud) * 0.0003f + float2(g_SunColor.w * 0.005f, 0.0f);
            float cloudFbm = fbm2D(cloudUV);
            float cloudMask = smoothstep(1.0f - cloudDensity * 0.7f, 1.0f, cloudFbm);

            float3 cloudLitColor = sunColor * float3(1.1f, 1.05f, 0.95f) * (0.6f + 0.4f * sunDot);
            float3 cloudAmbient = zenithSky * 0.5f;
            float3 cloudFinal = lerp(cloudAmbient, cloudLitColor, 0.8f);

            skyColor = lerp(skyColor, cloudFinal, cloudMask * saturate(up * 4.0f));
        }
    }
    else
    {
        // Lower hemisphere (smooth atmospheric ground haze instead of black abyss)
        float gFactor = saturate(-up * 1.5f);
        skyColor = lerp(horizonSky, groundTone, gFactor);
    }

    return float4(skyColor, 1.0f);
}
