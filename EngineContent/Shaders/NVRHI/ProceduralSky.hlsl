// =========================================================================
// ProceduralSky.hlsl - Engivix NVRHI Hillaire 2020 Physical Atmosphere
// Features:
//   - Precomputed Transmittance LUT (256x64)
//   - Hillaire 2020 Multi-Scattering LUT (32x32)
//   - Ozone absorption band (realistic twilight/sunset hues)
//   - Physically-based Rayleigh + Cornette-Shanks Mie sky view integration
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
    float4 g_AtmosphereParams;     // x: PlanetRadius, y: AtmosphereRadius, z: MieDirectionalG, w: IsReversedZ
    float4 g_SkyAndHorizonTint;    // rgb: SkyTint, w: CloudsDensity
    float4 g_HorizonTintAndClouds; // rgb: HorizonTint, w: CloudsHeight
};

Texture2D g_GBufferDepth       : register(t0);
Texture2D g_TransmittanceLUT   : register(t1);
Texture2D g_MultiScatteringLUT : register(t2);
SamplerState g_Sampler         : register(s0);

RWTexture2D<float4> g_OutTransmittanceLUT   : register(u0);
RWTexture2D<float4> g_OutMultiScatteringLUT : register(u0);

static const float PI = 3.14159265359f;

// Standard Earth atmosphere constants (kilometers) - Hillaire 2020 EGSR
static const float kBottomRadiusKm = 6360.0f;
static const float kTopRadiusKm    = 6460.0f;
static const float3 kRayleighScatterBase = float3(5.802e-3f, 13.558e-3f, 33.100e-3f);
static const float  kRayleighScaleHeight = 8.0f;
static const float  kMieScatterBase      = 3.996e-3f;
static const float  kMieAbsorbBase       = 4.400e-3f;
static const float  kMieScaleHeight      = 1.2f;
static const float3 kOzoneAbsorbBase     = float3(0.650e-3f, 1.881e-3f, 0.085e-3f);
static const float3 kGroundAlbedo        = float3(0.28f, 0.28f, 0.30f);

static const int kTransmittanceLUTWidth  = 256;
static const int kTransmittanceLUTHeight = 64;
static const int kMultiScatterLUTRes     = 32;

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

float RaySphereIntersectNearest(float3 r0, float3 rd, float radius)
{
    float a = dot(rd, rd);
    float b = 2.0f * dot(rd, r0);
    float c = dot(r0, r0) - radius * radius;
    float disc = b * b - 4.0f * a * c;
    if (disc < 0.0f || a <= 1e-8f)
    {
        return -1.0f;
    }
    float sqrtDisc = sqrt(disc);
    float t0 = (-b - sqrtDisc) / (2.0f * a);
    float t1 = (-b + sqrtDisc) / (2.0f * a);
    if (t0 >= 0.0f) return t0;
    if (t1 >= 0.0f) return t1;
    return -1.0f;
}

struct MediumSample
{
    float3 scattering;
    float3 extinction;
    float3 rayleighScatter;
    float3 mieScatter;
};

MediumSample SampleMedium(float heightKm)
{
    float h = max(heightKm, 0.0f);
    float dR = exp(-h / kRayleighScaleHeight);
    float dM = exp(-h / kMieScaleHeight);
    float dO = max(0.0f, 1.0f - abs(h - 25.0f) / 15.0f);

    float3 rayleighTint = max(g_SkyAndHorizonTint.rgb, float3(0.05f, 0.05f, 0.05f));
    MediumSample s;
    s.rayleighScatter = kRayleighScatterBase * dR * lerp(float3(1.0f, 1.0f, 1.0f), rayleighTint, 0.25f);
    s.mieScatter = float3(kMieScatterBase, kMieScatterBase, kMieScatterBase) * dM;
    float3 mieExt = float3(kMieScatterBase + kMieAbsorbBase, kMieScatterBase + kMieAbsorbBase, kMieScatterBase + kMieAbsorbBase) * dM;
    float3 ozoneExt = kOzoneAbsorbBase * dO;

    s.scattering = s.rayleighScatter + s.mieScatter;
    s.extinction = s.rayleighScatter + mieExt + ozoneExt;
    return s;
}

float PhaseRayleigh(float cosTheta)
{
    return (3.0f / (16.0f * PI)) * (1.0f + cosTheta * cosTheta);
}

float PhaseCornetteShanksMie(float cosTheta, float g)
{
    float g2 = g * g;
    float k = 3.0f / (8.0f * PI) * (1.0f - g2) / (2.0f + g2);
    float denom = max(1.0f + g2 - 2.0f * g * cosTheta, 0.001f);
    return k * (1.0f + cosTheta * cosTheta) / pow(denom, 1.5f);
}

// Hillaire 2020 transmittance LUT parameterization (Bruneton mapping)
float2 RMuToTransmittanceUV(float r, float mu)
{
    float H = sqrt(max(0.0f, kTopRadiusKm * kTopRadiusKm - kBottomRadiusKm * kBottomRadiusKm));
    float rho = sqrt(max(0.0f, r * r - kBottomRadiusKm * kBottomRadiusKm));

    float disc = r * r * (mu * mu - 1.0f) + kTopRadiusKm * kTopRadiusKm;
    float d = max(0.0f, -r * mu + sqrt(max(disc, 0.0f)));
    float dMin = kTopRadiusKm - r;
    float dMax = rho + H;
    float xMu = (d - dMin) / max(dMax - dMin, 1e-4f);
    float xR = rho / max(H, 1e-4f);
    return saturate(float2(xMu, xR));
}

void TransmittanceUVToRMu(float2 uv, out float r, out float mu)
{
    float xMu = saturate(uv.x);
    float xR = saturate(uv.y);
    float H = sqrt(max(0.0f, kTopRadiusKm * kTopRadiusKm - kBottomRadiusKm * kBottomRadiusKm));
    float rho = H * xR;
    r = sqrt(rho * rho + kBottomRadiusKm * kBottomRadiusKm);

    float dMin = kTopRadiusKm - r;
    float dMax = rho + H;
    float d = dMin + xMu * (dMax - dMin);
    mu = (d <= 1e-5f) ? 1.0f : (H * H - rho * rho - d * d) / (2.0f * r * d);
    mu = clamp(mu, -1.0f, 1.0f);
}

float3 ComputeOpticalDepthToTop(float3 worldPosKm, float3 dir, int steps)
{
    float tAtm = RaySphereIntersectNearest(worldPosKm, dir, kTopRadiusKm);
    if (tAtm <= 0.0f) return float3(0.0f, 0.0f, 0.0f);

    float dt = tAtm / float(steps);
    float3 opticalDepth = float3(0.0f, 0.0f, 0.0f);
    for (int i = 0; i < steps; ++i)
    {
        float t = (float(i) + 0.5f) * dt;
        float3 p = worldPosKm + dir * t;
        float h = length(p) - kBottomRadiusKm;
        MediumSample m = SampleMedium(h);
        opticalDepth += m.extinction * dt;
    }
    return opticalDepth;
}

float3 SampleTransmittanceLUT(float r, float mu)
{
    float2 uv = RMuToTransmittanceUV(clamp(r, kBottomRadiusKm, kTopRadiusKm), clamp(mu, -1.0f, 1.0f));
    return g_TransmittanceLUT.SampleLevel(g_Sampler, uv, 0).rgb;
}

float3 SampleMultiScatteringLUT(float r, float sunCosZenith)
{
    float u = saturate(sunCosZenith * 0.5f + 0.5f);
    float v = saturate((r - kBottomRadiusKm) / (kTopRadiusKm - kBottomRadiusKm));
    return g_MultiScatteringLUT.SampleLevel(g_Sampler, float2(u, v), 0).rgb;
}

// =========================================================================
// Compute Pass 1: Precompute Transmittance LUT (256x64)
// =========================================================================
[numthreads(8, 8, 1)]
void transmittanceLUTCS(uint3 dispatchThreadID : SV_DispatchThreadID)
{
    if (dispatchThreadID.x >= uint(kTransmittanceLUTWidth) || dispatchThreadID.y >= uint(kTransmittanceLUTHeight))
    {
        return;
    }

    float2 uv = (float2(dispatchThreadID.xy) + 0.5f) / float2(kTransmittanceLUTWidth, kTransmittanceLUTHeight);
    float r, mu;
    TransmittanceUVToRMu(uv, r, mu);

    float3 pos = float3(0.0f, r, 0.0f);
    float3 dir = float3(sqrt(max(0.0f, 1.0f - mu * mu)), mu, 0.0f);

    float3 opticalDepth = ComputeOpticalDepthToTop(pos, dir, 32);
    float3 transmittance = exp(-opticalDepth);
    g_OutTransmittanceLUT[dispatchThreadID.xy] = float4(transmittance, 1.0f);
}

// =========================================================================
// Compute Pass 2: Hillaire 2020 Multi-Scattering LUT (32x32)
// Solves infinite-order isotropic scattering via L_2nd / (1 - f_ms)
// =========================================================================
float3 GetSphericalDirection(float theta, float phi)
{
    float sinT = sin(theta);
    return float3(sinT * cos(phi), cos(theta), sinT * sin(phi));
}

[numthreads(8, 8, 1)]
void multiScatteringLUTCS(uint3 dispatchThreadID : SV_DispatchThreadID)
{
    if (dispatchThreadID.x >= uint(kMultiScatterLUTRes) || dispatchThreadID.y >= uint(kMultiScatterLUTRes))
    {
        return;
    }

    float2 uv = (float2(dispatchThreadID.xy) + 0.5f) / float2(kMultiScatterLUTRes, kMultiScatterLUTRes);
    float sunCosZenith = uv.x * 2.0f - 1.0f;
    float heightKm = lerp(0.05f, kTopRadiusKm - kBottomRadiusKm - 0.5f, uv.y);
    float r = kBottomRadiusKm + heightKm;

    float3 worldPos = float3(0.0f, r, 0.0f);
    float3 sunDir = normalize(float3(sqrt(max(0.0f, 1.0f - sunCosZenith * sunCosZenith)), sunCosZenith, 0.0f));

    const float isoPhase = 1.0f / (4.0f * PI);
    const int dirSamples = 16; // Fibonacci-like stratified sphere samples
    const float dOmega = (4.0f * PI) / float(dirSamples);

    float3 lum2ndOrder = float3(0.0f, 0.0f, 0.0f);
    float3 fMs = float3(0.0f, 0.0f, 0.0f);

    const float goldenAngle = 2.39996323f;
    for (int d = 0; d < dirSamples; ++d)
    {
        float y = 1.0f - (float(d) + 0.5f) / float(dirSamples) * 2.0f;
        float theta = acos(clamp(y, -1.0f, 1.0f));
        float phi = goldenAngle * float(d);
        float3 rayDir = GetSphericalDirection(theta, phi);

        float tGround = RaySphereIntersectNearest(worldPos, rayDir, kBottomRadiusKm);
        float tAtm = RaySphereIntersectNearest(worldPos, rayDir, kTopRadiusKm);
        float tMax = (tGround >= 0.0f) ? tGround : max(tAtm, 0.0f);

        const int raySteps = 12;
        float dt = tMax / float(raySteps);
        float3 throughput = float3(1.0f, 1.0f, 1.0f);
        float3 lum = float3(0.0f, 0.0f, 0.0f);
        float3 f = float3(0.0f, 0.0f, 0.0f);

        for (int s = 0; s < raySteps; ++s)
        {
            float t = (float(s) + 0.5f) * dt;
            float3 p = worldPos + rayDir * t;
            float pr = length(p);
            float ph = pr - kBottomRadiusKm;
            MediumSample m = SampleMedium(ph);

            float3 stepTrans = exp(-m.extinction * dt);
            float3 safeExt = max(m.extinction, float3(1e-6f, 1e-6f, 1e-6f));

            float3 pUp = p / max(pr, 1e-4f);
            float muSun = dot(pUp, sunDir);
            float3 sunTrans = SampleTransmittanceLUT(pr, muSun);
            float earthShadow = (RaySphereIntersectNearest(p, sunDir, kBottomRadiusKm) >= 0.0f) ? 0.0f : 1.0f;

            float3 sIn = m.scattering * (sunTrans * earthShadow * isoPhase);
            float3 sInt = (sIn - sIn * stepTrans) / safeExt;
            lum += throughput * sInt;

            float3 fInt = (m.scattering - m.scattering * stepTrans) / safeExt;
            f += throughput * fInt;

            throughput *= stepTrans;
        }

        if (tGround >= 0.0f)
        {
            float3 hitP = worldPos + rayDir * tGround;
            float3 n = normalize(hitP);
            float ndl = saturate(dot(n, sunDir));
            float3 sunTrans = SampleTransmittanceLUT(kBottomRadiusKm, dot(n, sunDir));
            lum += throughput * sunTrans * (kGroundAlbedo / PI) * ndl;
        }

        lum2ndOrder += lum * isoPhase * dOmega;
        fMs += f * isoPhase * dOmega;
    }

    float3 psiMs = lum2ndOrder / max(float3(1.0f, 1.0f, 1.0f) - fMs, float3(0.05f, 0.05f, 0.05f));
    g_OutMultiScatteringLUT[dispatchThreadID.xy] = float4(max(psiMs, float3(0.0f, 0.0f, 0.0f)), 1.0f);
}

// =========================================================================
// Helper: Simple procedural noise for thin upper cloud veil
// =========================================================================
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

// =========================================================================
// Pixel Shader: Hillaire 2020 Physically-Based Sky Rendering
// =========================================================================
float4 skyPS(FullscreenVSOutput input) : SV_Target
{
    // Discard pixels where foreground geometry is present
    float depth = g_GBufferDepth.SampleLevel(g_Sampler, input.uv, 0).r;
    bool isReversedZ = (g_AtmosphereParams.w > 0.5f);
    if (isReversedZ ? (depth > 0.0001f) : (depth < 0.9999f))
    {
        discard;
    }

    float4 clipPos = float4(input.uv.x * 2.0f - 1.0f, (1.0f - input.uv.y) * 2.0f - 1.0f, isReversedZ ? 0.0f : 1.0f, 1.0f);
    float4 worldPosH = mul(clipPos, g_InvViewProj);
    float3 worldPos = worldPosH.xyz / max(abs(worldPosH.w), 1e-6f);
    float3 rayDir = normalize(worldPos - g_CameraPos.xyz);

    float3 sunDirToLight = normalize(-g_SunDir.xyz);
    float sunIntensity = max(g_CameraPos.w, 0.0f);
    float3 sunRadiance = g_SunColor.rgb * max(sunIntensity * 1.6f, 0.1f);

    float camHeightKm = max(0.05f, g_CameraPos.y * 0.001f + 0.05f);
    float3 viewOrigin = float3(0.0f, kBottomRadiusKm + camHeightKm, 0.0f);

    float tGround = RaySphereIntersectNearest(viewOrigin, rayDir, kBottomRadiusKm);
    float tAtm = RaySphereIntersectNearest(viewOrigin, rayDir, kTopRadiusKm);
    float tMax = (tGround >= 0.0f) ? tGround : max(tAtm, 0.0f);

    float cosTheta = dot(rayDir, sunDirToLight);
    float g = clamp(g_AtmosphereParams.z, 0.5f, 0.95f);
    float phaseR = PhaseRayleigh(cosTheta);
    float phaseM = PhaseCornetteShanksMie(cosTheta, g);

    // Physical single + multi-scattering raymarch using precomputed LUTs
    const int kSteps = 16;
    float dt = tMax / float(kSteps);
    float3 throughput = float3(1.0f, 1.0f, 1.0f);
    float3 skyColor = float3(0.0f, 0.0f, 0.0f);

    [loop]
    for (int i = 0; i < kSteps; ++i)
    {
        float t = (float(i) + 0.5f) * dt;
        float3 p = viewOrigin + rayDir * t;
        float r = length(p);
        float h = r - kBottomRadiusKm;

        MediumSample m = SampleMedium(h);
        float3 stepTrans = exp(-m.extinction * dt);
        float3 safeExt = max(m.extinction, float3(1e-6f, 1e-6f, 1.0e-6f));

        float3 upVec = p / max(r, 1e-4f);
        float muSun = dot(upVec, sunDirToLight);
        float3 sunTrans = SampleTransmittanceLUT(r, muSun);
        float3 multiScatter = SampleMultiScatteringLUT(r, muSun);
        float earthShadow = (RaySphereIntersectNearest(p, sunDirToLight, kBottomRadiusKm) >= 0.0f) ? 0.0f : 1.0f;

        float3 sSingle = (m.rayleighScatter * phaseR + m.mieScatter * phaseM) * (sunTrans * earthShadow);
        float3 sMulti = m.scattering * multiScatter;
        float3 sTotal = (sSingle + sMulti) * sunRadiance;

        float3 sInt = (sTotal - sTotal * stepTrans) / safeExt;
        skyColor += throughput * sInt;
        throughput *= stepTrans;
    }

    // Subtle ground horizon bounce when looking below horizon
    if (tGround >= 0.0f)
    {
        float3 hitP = viewOrigin + rayDir * tGround;
        float3 n = normalize(hitP);
        float muSun = dot(n, sunDirToLight);
        float3 sunTrans = SampleTransmittanceLUT(kBottomRadiusKm, muSun);
        skyColor += throughput * (kGroundAlbedo / PI) * sunTrans * sunRadiance * saturate(muSun);
    }
    else
    {
        // Crisp solar disk attenuated by physical Transmittance LUT
        float sunAngularRadius = g_SunDir.w > 0.0001f ? g_SunDir.w : 0.9996f;
        float sunDisk = smoothstep(sunAngularRadius - 0.0005f, sunAngularRadius, cosTheta);
        if (sunDisk > 0.001f)
        {
            float3 sunTrans = SampleTransmittanceLUT(length(viewOrigin), dot(normalize(viewOrigin), sunDirToLight));
            skyColor += sunRadiance * sunTrans * sunDisk * 18.0f;
        }
    }

    // Optional thin high-altitude procedural clouds tinted by physical atmosphere
    float cloudDensity = g_SkyAndHorizonTint.w;
    if (cloudDensity > 0.01f && rayDir.y > 0.02f)
    {
        float cloudHeight = max(g_HorizonTintAndClouds.w, 800.0f);
        float tCloud = cloudHeight / max(rayDir.y, 0.03f);
        float2 cloudUV = (g_CameraPos.xz + rayDir.xz * tCloud) * 0.0003f + float2(g_SunColor.w * 0.005f, 0.0f);
        float cloudFbm = fbm2D(cloudUV);
        float cloudMask = smoothstep(1.0f - cloudDensity * 0.7f, 1.0f, cloudFbm);

        float3 sunTrans = SampleTransmittanceLUT(length(viewOrigin), sunDirToLight.y);
        float3 cloudLit = sunRadiance * sunTrans * (0.7f + 0.3f * saturate(cosTheta));
        float3 cloudAmb = skyColor * 0.55f;
        skyColor = lerp(skyColor, lerp(cloudAmb, cloudLit, 0.75f), cloudMask * saturate(rayDir.y * 4.0f));
    }

    // Gentle artistic tint blend so user SkyTint / HorizonTint settings still work
    float3 tint = lerp(g_HorizonTintAndClouds.rgb, g_SkyAndHorizonTint.rgb, saturate(rayDir.y * 1.5f));
    skyColor *= lerp(float3(1.0f, 1.0f, 1.0f), tint, 0.35f);

    return float4(max(skyColor, float3(0.0f, 0.0f, 0.0f)), 1.0f);
}
