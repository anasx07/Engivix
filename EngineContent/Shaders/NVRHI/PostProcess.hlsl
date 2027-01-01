// =========================================================================
// PostProcess.hlsl - Engivix NVRHI Post-Processing Pipeline
// Features:
// - Procedural Fullscreen Triangle
// - 5-Mip Dual-Kawase / Jimenez Bloom Pyramid (Downsampling with soft-knee prefilter)
// - 5-Mip Tent Filter Bloom Upsampling (Additive accumulation)
// - Tone Mapping (ACES Filmic, Reinhard, Uncharted2, Linear)
// - Fast Approximate Anti-Aliasing (FXAA)
// - Exposure, Gamma, Vignette, Dithering
// =========================================================================

// -------------------------------------------------------------------------
// Constant Buffers
// -------------------------------------------------------------------------
cbuffer BloomDownsampleCB : register(b0)
{
    float4 g_TexelSizeAndThreshold; // x: 1/w, y: 1/h, z: threshold, w: mipLevel
};

cbuffer BloomUpsampleCB : register(b0)
{
    float4 g_TexelSizeAndRadius;    // x: 1/w, y: 1/h, z: filterRadius, w: unused
};

cbuffer CompositeCB : register(b0)
{
    float4 g_ScreenParams;          // x: width, y: height, z: 1/w, w: 1/h
    float4 g_PostProcessParams0;    // x: bloomIntensity, y: exposure, z: gamma, w: tonemapper (0: ACES, 1: Reinhard, 2: Uncharted2, 3: Linear)
    float4 g_PostProcessParams1;    // x: vignetteIntensity, y: vignetteSmoothness, z: fxaaEnabled, w: ditherEnabled
};

// -------------------------------------------------------------------------
// Textures & Samplers
// -------------------------------------------------------------------------
Texture2D g_SourceTexture          : register(t0);
Texture2D g_HigherMipTexture       : register(t1);
Texture2D g_SceneColorTexture      : register(t0);
Texture2D g_BloomTexture           : register(t1);
Texture2D g_DepthTexture           : register(t2);

SamplerState g_LinearSampler       : register(s0);

// UAVs for Compute Shaders
RWTexture2D<float4> g_RWOutputTexture : register(u0);

// -------------------------------------------------------------------------
// Fullscreen Vertex Shader
// -------------------------------------------------------------------------
struct FullscreenVSOutput
{
    float4 position : SV_Position;
    float2 uv       : TEXCOORD0;
};

FullscreenVSOutput postProcessVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    float2 uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.uv = uv;
    output.position = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, 0.0f, 1.0f);
    return output;
}

// -------------------------------------------------------------------------
// Helper: Soft-Knee Prefilter for Bloom
// -------------------------------------------------------------------------
float3 PrefilterBloom(float3 color, float threshold)
{
    float brightness = max(color.r, max(color.g, color.b));
    float knee = max(threshold * 0.5f, 0.0001f);
    float soft = brightness - threshold + knee;
    soft = clamp(soft, 0.0f, 2.0f * knee);
    soft = (soft * soft) / (4.0f * knee);
    float weight = max(soft, brightness - threshold) / max(brightness, 0.0001f);
    return color * clamp(weight, 0.0f, 1.0f);
}

// -------------------------------------------------------------------------
// Pass 1: Bloom Downsample (Raster & Compute)
// Jimenez 13-tap filter with soft-knee prefiltering
// -------------------------------------------------------------------------
float4 SampleBloomDownsample(float2 uv, float2 texelSize, float threshold, float mipLevel)
{
    float x = texelSize.x;
    float y = texelSize.y;

    // 4 diagonal corners (radius 2)
    float3 a = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-2.0f * x,  2.0f * y), 0).rgb;
    float3 c = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( 2.0f * x,  2.0f * y), 0).rgb;
    float3 i = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-2.0f * x, -2.0f * y), 0).rgb;
    float3 k = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( 2.0f * x, -2.0f * y), 0).rgb;

    // 4 cardinal axes (radius 2)
    float3 b = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( 0.0f,      2.0f * y), 0).rgb;
    float3 f = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-2.0f * x,  0.0f), 0).rgb;
    float3 h = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( 2.0f * x,  0.0f), 0).rgb;
    float3 j = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( 0.0f,     -2.0f * y), 0).rgb;

    // 4 inner corners (radius 1)
    float3 d = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-x,  y), 0).rgb;
    float3 e = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( x,  y), 0).rgb;
    float3 g = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-x, -y), 0).rgb;
    float3 l = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( x, -y), 0).rgb;

    // Center sample
    float3 center = g_SourceTexture.SampleLevel(g_LinearSampler, uv, 0).rgb;

    if (mipLevel < 0.5f)
    {
        // 5 overlapping 2x2 bilinear boxes + soft knee thresholding
        float3 box0 = (d + e + g + l) * 0.25f;
        float3 box1 = (a + b + f + center) * 0.25f;
        float3 box2 = (b + c + center + h) * 0.25f;
        float3 box3 = (f + center + i + j) * 0.25f;
        float3 box4 = (center + h + j + k) * 0.25f;

        box0 = PrefilterBloom(box0, threshold);
        box1 = PrefilterBloom(box1, threshold);
        box2 = PrefilterBloom(box2, threshold);
        box3 = PrefilterBloom(box3, threshold);
        box4 = PrefilterBloom(box4, threshold);

        float3 result = box0 * 0.5f + (box1 + box2 + box3 + box4) * 0.125f;
        return float4(result, 1.0f);
    }
    else
    {
        // Jimenez 13-tap weighted sum
        float3 downsampleResult = (d + e + g + l) * 0.125f +
                                  (a + c + i + k) * 0.03125f +
                                  (b + f + h + j) * 0.0625f +
                                  center * 0.125f;
        return float4(downsampleResult, 1.0f);
    }
}

float4 bloomDownsamplePS(FullscreenVSOutput input) : SV_Target
{
    return SampleBloomDownsample(input.uv, g_TexelSizeAndThreshold.xy, g_TexelSizeAndThreshold.z, g_TexelSizeAndThreshold.w);
}

[numthreads(8, 8, 1)]
void bloomDownsampleCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    float2 texelSize = g_TexelSizeAndThreshold.xy;
    float2 uv = (float2(dispatchThreadId.xy) + 0.5f) * texelSize;
    float4 color = SampleBloomDownsample(uv, texelSize, g_TexelSizeAndThreshold.z, g_TexelSizeAndThreshold.w);
    g_RWOutputTexture[dispatchThreadId.xy] = color;
}

// -------------------------------------------------------------------------
// Pass 2: Bloom Upsample (Raster & Compute)
// 9-tap 3x3 tent filter with additive blend
// -------------------------------------------------------------------------
float4 SampleBloomUpsample(float2 uv, float2 texelSize, float filterRadius)
{
    float x = texelSize.x * filterRadius;
    float y = texelSize.y * filterRadius;

    // 9-tap 3x3 tent filter
    float3 a = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-x,  y), 0).rgb;
    float3 b = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(0.0f,  y), 0).rgb;
    float3 c = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( x,  y), 0).rgb;

    float3 d = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-x,  0.0f), 0).rgb;
    float3 e = g_SourceTexture.SampleLevel(g_LinearSampler, uv, 0).rgb;
    float3 f = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( x,  0.0f), 0).rgb;

    float3 g = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(-x, -y), 0).rgb;
    float3 h = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2(0.0f, -y), 0).rgb;
    float3 i = g_SourceTexture.SampleLevel(g_LinearSampler, uv + float2( x, -y), 0).rgb;

    // Tent weights: [1 2 1] / 4 in X and Y => 1/16, 2/16, 4/16...
    float3 upsampleResult = (a + c + g + i) * (1.0f / 16.0f) +
                            (b + d + f + h) * (2.0f / 16.0f) +
                            e * (4.0f / 16.0f);

    // Additive accumulation with higher mip texture
    float3 baseColor = g_HigherMipTexture.SampleLevel(g_LinearSampler, uv, 0).rgb;
    return float4(upsampleResult + baseColor, 1.0f);
}

float4 bloomUpsamplePS(FullscreenVSOutput input) : SV_Target
{
    return SampleBloomUpsample(input.uv, g_TexelSizeAndRadius.xy, g_TexelSizeAndRadius.z);
}

[numthreads(8, 8, 1)]
void bloomUpsampleCS(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    float2 texelSize = g_TexelSizeAndRadius.xy;
    float2 uv = (float2(dispatchThreadId.xy) + 0.5f) * texelSize;
    float4 color = SampleBloomUpsample(uv, texelSize, g_TexelSizeAndRadius.z);
    g_RWOutputTexture[dispatchThreadId.xy] = color;
}

// -------------------------------------------------------------------------
// Pass 3: Composite Pass (Tone Mapping, FXAA, Gamma, Vignette, Dithering)
// -------------------------------------------------------------------------
float3 ACESFilm(float3 x)
{
    float a = 2.51f;
    float b = 0.03f;
    float c = 2.43f;
    float d = 0.59f;
    float e = 0.14f;
    return saturate((x * (a * x + b)) / (x * (c * x + d) + e));
}

float3 Reinhard(float3 x)
{
    return x / (1.0f + x);
}

float3 Uncharted2Tonemap(float3 x)
{
    float A = 0.15f;
    float B = 0.50f;
    float C = 0.10f;
    float D = 0.20f;
    float E = 0.02f;
    float F = 0.30f;
    return ((x * (A * x + C * B) + D * E) / (x * (A * x + B) + D * F)) - E / F;
}

float3 ApplyToneMapping(float3 color, uint type)
{
    if (type == 0) return ACESFilm(color);
    if (type == 1) return Reinhard(color);
    if (type == 2) {
        float W = 11.2f;
        float3 curr = Uncharted2Tonemap(color * 2.0f);
        float3 whiteScale = 1.0f / Uncharted2Tonemap(float3(W, W, W));
        return saturate(curr * whiteScale);
    }
    return saturate(color);
}

float Luma(float3 color)
{
    return dot(color, float3(0.299f, 0.587f, 0.114f));
}

float DitherHash(float2 uv)
{
    return frac(sin(dot(uv, float2(12.9898f, 78.233f))) * 43758.5453f);
}

float3 SampleTonemappedColor(float2 sampleUV, float exposure, float bloomIntensity, uint tonemapperType, float gamma)
{
    float3 hdr = g_SceneColorTexture.SampleLevel(g_LinearSampler, sampleUV, 0).rgb;
    float3 bloom = g_BloomTexture.SampleLevel(g_LinearSampler, sampleUV, 0).rgb;
    float3 col = (hdr + bloom * bloomIntensity) * exposure;
    float3 m = ApplyToneMapping(col, tonemapperType);
    return pow(max(m, float3(0.0f, 0.0f, 0.0f)), 1.0f / max(gamma, 0.0001f));
}

float4 compositePS(FullscreenVSOutput input) : SV_Target
{
    float2 uv = input.uv;
    float2 texelSize = g_ScreenParams.zw;

    float bloomIntensity = g_PostProcessParams0.x;
    float exposure       = g_PostProcessParams0.y;
    float gamma          = g_PostProcessParams0.z;
    uint  tonemapperType = (uint)g_PostProcessParams0.w;

    float vignetteIntensity  = g_PostProcessParams1.x;
    float vignetteSmoothness = g_PostProcessParams1.y;
    bool  fxaaEnabled        = g_PostProcessParams1.z > 0.5f;
    bool  ditherEnabled      = g_PostProcessParams1.w > 0.5f;

    // Fetch scene HDR color and bloom
    float4 sceneRaw = g_SceneColorTexture.SampleLevel(g_LinearSampler, uv, 0);
    float3 bloomRaw = g_BloomTexture.SampleLevel(g_LinearSampler, uv, 0).rgb;

    float3 hdrColor = sceneRaw.rgb + bloomRaw * bloomIntensity;
    hdrColor *= exposure;

    // Apply Tonemapping
    float3 mapped = ApplyToneMapping(hdrColor, tonemapperType);

    // Gamma correction
    mapped = pow(max(mapped, float3(0.0f, 0.0f, 0.0f)), 1.0f / max(gamma, 0.0001f));

    // FXAA Anti-Aliasing (Screen Space in Perceptual LDR Space)
    if (fxaaEnabled)
    {
        float3 rgbDown  = SampleTonemappedColor(uv + float2(0.0f, -texelSize.y), exposure, bloomIntensity, tonemapperType, gamma);
        float3 rgbUp    = SampleTonemappedColor(uv + float2(0.0f,  texelSize.y), exposure, bloomIntensity, tonemapperType, gamma);
        float3 rgbLeft  = SampleTonemappedColor(uv + float2(-texelSize.x, 0.0f), exposure, bloomIntensity, tonemapperType, gamma);
        float3 rgbRight = SampleTonemappedColor(uv + float2( texelSize.x, 0.0f), exposure, bloomIntensity, tonemapperType, gamma);

        float lumaCenter = Luma(mapped);
        float lumaDown   = Luma(rgbDown);
        float lumaUp     = Luma(rgbUp);
        float lumaLeft   = Luma(rgbLeft);
        float lumaRight  = Luma(rgbRight);

        float lumaMin = min(lumaCenter, min(min(lumaDown, lumaUp), min(lumaLeft, lumaRight)));
        float lumaMax = max(lumaCenter, max(max(lumaDown, lumaUp), max(lumaLeft, lumaRight)));
        float range = lumaMax - lumaMin;

        if (range >= max(0.05f, lumaMax * 0.125f))
        {
            float2 dir;
            dir.x = -((lumaLeft + lumaRight) - (lumaCenter * 2.0f));
            dir.y =  ((lumaDown + lumaUp)    - (lumaCenter * 2.0f));
            float dirReduce = max((lumaLeft + lumaRight + lumaDown + lumaUp) * (0.25f * 0.03125f), 0.0001f);
            float rcpDirMin = 1.0f / (min(abs(dir.x), abs(dir.y)) + dirReduce);
            dir = clamp(dir * rcpDirMin, float2(-8.0f, -8.0f), float2(8.0f, 8.0f)) * texelSize;

            float3 rgbA = 0.5f * (
                SampleTonemappedColor(uv + dir * (1.0f / 3.0f - 0.5f), exposure, bloomIntensity, tonemapperType, gamma) +
                SampleTonemappedColor(uv + dir * (2.0f / 3.0f - 0.5f), exposure, bloomIntensity, tonemapperType, gamma)
            );
            float3 rgbB = rgbA * 0.5f + 0.25f * (
                SampleTonemappedColor(uv + dir * (0.0f / 3.0f - 0.5f), exposure, bloomIntensity, tonemapperType, gamma) +
                SampleTonemappedColor(uv + dir * (3.0f / 3.0f - 0.5f), exposure, bloomIntensity, tonemapperType, gamma)
            );

            float lumaB = Luma(rgbB);
            mapped = ((lumaB < lumaMin) || (lumaB > lumaMax)) ? rgbA : rgbB;
        }
    }

    // Vignette
    if (vignetteIntensity > 0.001f)
    {
        float2 uvCenter = uv - 0.5f;
        float dist = length(uvCenter);
        float vignette = smoothstep(0.8f, 0.8f - vignetteSmoothness, dist * (1.0f + vignetteIntensity));
        mapped *= lerp(1.0f, vignette, vignetteIntensity);
    }

    // High quality dithering
    if (ditherEnabled)
    {
        float d = (DitherHash(uv) - 0.5f) / 255.0f;
        mapped += float3(d, d, d);
    }

    // Final LDR viewport output is always opaque (prevents translucent passes from punching alpha holes in Editor viewport)
    return float4(saturate(mapped), 1.0f);
}
