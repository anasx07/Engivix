// =========================================================================
// Engivix Engine - NVRHI Slate / 2D UI HLSL Shader
// Industry Standard Direct3D 11, Direct3D 12, and Vulkan UI Rendering
// =========================================================================

cbuffer ViewProjectionCB : register(b0)
{
    row_major float4x4 u_ViewProjection;
    float4 u_ScreenParams; // x: Width, y: Height, z: 1/Width, w: 1/Height
};

Texture2D g_Texture : register(t0);
SamplerState g_Sampler : register(s0);

struct VSInput
{
    // Per-vertex attributes (Quad geometry)
    float3 position           : POSITION;
    float2 texCoord           : TEXCOORD;

    // Per-instance attributes
    float4 color              : COLOR;
    float4 packedData         : PACKED_DATA; // x: TexIndex, y: EffectType, z: BorderWidth, w: Rotation
    float2 dimensions         : DIMENSIONS;
    float4 cornerRadii        : CORNER_RADII; // TL, TR, BR, BL
    float4 borderColor        : BORDER_COLOR;
    float  shadowBlur         : SHADOW_BLUR;
    float2 shadowOffset       : SHADOW_OFFSET;
    float4 shadowColor        : SHADOW_COLOR;
    float4 clipRect           : CLIP_RECT;
    float4 clipCornerRadii    : CLIP_CORNER_RADII;
    float4 uvRect             : UV_RECT;
    float3 instancePosition   : INSTANCE_POS;
    float4 colorEnd           : COLOR_END;
    float2 gradientParams     : GRADIENT_PARAMS; // x: GradientType (-1: None, 0: Vert, 1: Horiz, 2: Diag)
};

struct PSInput
{
    float4 position           : SV_Position;
    float4 color              : COLOR0;
    float4 colorEnd           : COLOR1;
    float  gradientType       : GRADIENT_TYPE;
    float2 texCoord           : TEXCOORD0;
    float  effectType         : EFFECT_TYPE;
    float2 dimensions         : DIMENSIONS;
    float4 cornerRadii        : CORNER_RADII;
    float  borderWidth        : BORDER_WIDTH;
    float4 borderColor        : BORDER_COLOR;
    float  shadowBlur         : SHADOW_BLUR;
    float2 shadowOffset       : SHADOW_OFFSET;
    float4 shadowColor        : SHADOW_COLOR;
    float4 clipRect           : CLIP_RECT;
    float4 clipCornerRadii    : CLIP_CORNER_RADII;
    float2 localPosition      : LOCAL_POS;
    float2 uiPos              : UI_POS;
};

PSInput mainVS(VSInput input)
{
    PSInput output;

    float effectType  = input.packedData.y;
    float borderWidth = input.packedData.z;
    float rotation    = input.packedData.w;

    float2 unrotatedLocalPos = input.position.xy * input.dimensions;
    float2 localPos = unrotatedLocalPos;

    if (abs(rotation) > 0.0001f)
    {
        float cosA = cos(rotation);
        float sinA = sin(rotation);
        localPos = float2(
            unrotatedLocalPos.x * cosA - unrotatedLocalPos.y * sinA,
            unrotatedLocalPos.x * sinA + unrotatedLocalPos.y * cosA
        );
    }

    float3 worldPos = float3(input.instancePosition.xy + localPos, input.instancePosition.z);

    output.position        = mul(float4(worldPos, 1.0f), u_ViewProjection);
    output.color           = input.color;
    output.colorEnd        = input.colorEnd;
    output.gradientType    = input.gradientParams.x;
    output.texCoord        = input.uvRect.xy + input.texCoord * input.uvRect.zw;
    output.effectType      = effectType;
    output.dimensions      = input.dimensions;
    output.cornerRadii     = input.cornerRadii;
    output.borderWidth     = borderWidth;
    output.borderColor     = input.borderColor;
    output.shadowBlur      = input.shadowBlur;
    output.shadowOffset    = input.shadowOffset;
    output.shadowColor     = input.shadowColor;
    output.clipRect        = input.clipRect;
    output.clipCornerRadii = input.clipCornerRadii;
    output.localPosition   = unrotatedLocalPos;
    output.uiPos           = worldPos.xy;

    return output;
}

// Analytical Gaussian error function approximation (Abramowitz & Stegun / Evan Wallace)
// Used by Figma / Flutter / WebRender for single-pass O(1) rounded-box drop shadows.
float4 GaussianErf(float4 x)
{
    float4 s = sign(x);
    float4 a = abs(x);
    x = 1.0f + (0.278393f + (0.230389f + 0.078108f * (a * a)) * a) * a;
    x *= x;
    return s - s / (x * x);
}

// Integral of a 1D Gaussian along X for a slice of the rounded box at vertical offset y
float RoundedBoxShadowX(float x, float y, float sigma, float corner, float2 halfSize)
{
    float delta = min(halfSize.y - corner - abs(y), 0.0f);
    float curved = halfSize.x - corner + sqrt(max(0.0f, corner * corner - delta * delta));
    float2 integral = 0.5f + 0.5f * GaussianErf(float4(x - curved, x + curved, 0.0f, 0.0f) * (0.70710678f / sigma)).xy;
    return max(0.0f, integral.y - integral.x);
}

float RoundedBoxShadow(float2 p, float2 halfSize, float corner, float sigma)
{
    float low = p.y - halfSize.y;
    float high = p.y + halfSize.y;
    float start = clamp(-3.0f * sigma, low, high);
    float end = clamp(3.0f * sigma, low, high);

    float stepY = (end - start) / 4.0f;
    float y = start + stepY * 0.5f;
    float value = 0.0f;
    [unroll]
    for (int i = 0; i < 4; ++i)
    {
        value += RoundedBoxShadowX(p.x, p.y - y, sigma, corner, halfSize) * exp(-0.5f * (y * y) / (sigma * sigma));
        y += stepY;
    }
    return clamp(value * stepY * 0.39894228f / sigma, 0.0f, 1.0f);
}

float RoundedRectSDF(float2 p, float2 b, float4 r)
{
    // r: x=TopLeft, y=TopRight, z=BottomRight, w=BottomLeft
    float4 mappedR = r;
    mappedR.xy = (p.x > 0.0f) ? mappedR.yz : mappedR.xw;
    mappedR.x  = (p.y > 0.0f) ? mappedR.y  : mappedR.x;

    float2 q = abs(p) - b + mappedR.x;
    return min(max(q.x, q.y), 0.0f) + length(max(q, 0.0f)) - mappedR.x;
}

float TriangleSDF(float2 p, float2 p0, float2 p1, float2 p2)
{
    float2 e0 = p1 - p0, e1 = p2 - p1, e2 = p0 - p2;
    float2 v0 = p - p0, v1 = p - p1, v2 = p - p2;
    float2 pq0 = v0 - e0 * clamp(dot(v0, e0) / max(dot(e0, e0), 0.00001f), 0.0f, 1.0f);
    float2 pq1 = v1 - e1 * clamp(dot(v1, e1) / max(dot(e1, e1), 0.00001f), 0.0f, 1.0f);
    float2 pq2 = v2 - e2 * clamp(dot(v2, e2) / max(dot(e2, e2), 0.00001f), 0.0f, 1.0f);
    float s = sign(e0.x * e2.y - e0.y * e2.x);
    float2 d = min(min(
        float2(dot(pq0, pq0), s * (v0.x * e0.y - v0.y * e0.x)),
        float2(dot(pq1, pq1), s * (v1.x * e1.y - v1.y * e1.x))),
        float2(dot(pq2, pq2), s * (v2.x * e2.y - v2.y * e2.x)));
    return -sqrt(d.x) * sign(d.y);
}

float4 mainPS(PSInput input) : SV_Target
{
    // Scissor / Rounded Clipping Rect
    if (input.clipRect.z >= 0.0f)
    {
        float2 clipCenter = input.clipRect.xy + input.clipRect.zw * 0.5f;
        float2 clipHalfSize = input.clipRect.zw * 0.5f;
        float2 p = input.uiPos - clipCenter;

        float d = RoundedRectSDF(p, clipHalfSize, input.clipCornerRadii);
        if (d > 0.0f)
        {
            discard;
        }
    }

    // Base Color & Gradients
    float4 baseColor = input.color;
    if (input.gradientType >= -0.5f)
    {
        float2 extents = max(input.dimensions * 0.5f, float2(0.0001f, 0.0001f));
        float2 norm = clamp((input.localPosition / extents) * 0.5f + 0.5f, 0.0f, 1.0f);

        float t = 0.0f;
        if (input.gradientType < 0.5f)
        {
            t = norm.y; // Vertical
        }
        else if (input.gradientType < 1.5f)
        {
            t = norm.x; // Horizontal
        }
        else
        {
            t = clamp((norm.x + norm.y) * 0.5f, 0.0f, 1.0f); // Diagonal
        }
        baseColor = lerp(input.color, input.colorEnd, t);
    }

    float4 sampledTex = g_Texture.Sample(g_Sampler, input.texCoord);
    float4 texColor = baseColor * sampledTex;

    // Effect Dispatch
    if (input.effectType > 4.5f) // 5.0 = Analytical Gaussian Drop Shadow (SDF + erf)
    {
        float sigma = max(input.shadowBlur, 0.5f);
        float2 halfSize = max(input.shadowOffset, float2(0.0f, 0.0f));
        float corner = min(input.cornerRadii.x, min(halfSize.x, halfSize.y));
        float alpha = RoundedBoxShadow(input.localPosition, halfSize, corner, sigma);
        float4 resultColor = float4(input.color.rgb, input.color.a * alpha);
        if (resultColor.a < 0.001f) discard;
        return resultColor;
    }
    else if (input.effectType > 3.5f) // 4.0 = Annulus Sector SDF
    {
        float rIn = input.cornerRadii.x;
        float rOut = input.cornerRadii.y;
        float startAngle = input.cornerRadii.z;
        float endAngle = input.cornerRadii.w;

        float2 p = input.localPosition;
        float dist = length(p);
        float radialDist = max(rIn - dist, dist - rOut);

        float angle = atan2(p.y, p.x);
        float PI2 = 6.28318530718f;
        float da = fmod(angle - startAngle, PI2);
        if (da < 0.0f) da += PI2;

        float sweep = fmod(endAngle - startAngle, PI2);
        if (sweep <= 0.0f) sweep += PI2;

        float angularDist = (da <= sweep) ? -1.0f : min(da - sweep, PI2 - da) * dist;
        float d = max(radialDist, angularDist);

        float alpha = 1.0f - smoothstep(-0.5f, 0.5f, d);
        float4 resultColor = input.color;
        resultColor.a *= alpha;
        if (resultColor.a < 0.001f) discard;
        return resultColor;
    }
    else if (input.effectType > 2.5f) // 3.0 = Triangle SDF
    {
        float2 p0 = input.cornerRadii.xy;
        float2 p1 = input.cornerRadii.zw;
        float2 p2 = input.borderColor.xy;

        float d = TriangleSDF(input.localPosition, p0, p1, p2);
        float alpha = 1.0f - smoothstep(-0.5f, 0.5f, d);
        float4 resultColor = input.color;
        resultColor.a *= alpha;
        if (resultColor.a < 0.001f) discard;
        return resultColor;
    }
    else if (input.effectType > 1.5f) // 2.0 = MTSDF / SDF Text
    {
        // MTSDF distance calculation (median of RGB, intersected with Alpha SDF)
        float dist = max(min(sampledTex.r, sampledTex.g), min(max(sampledTex.r, sampledTex.g), sampledTex.b));
        if (sampledTex.a > 0.001f)
        {
            dist = min(dist, sampledTex.a);
        }

        uint texW = 512, texH = 512;
        g_Texture.GetDimensions(texW, texH);
        float2 unitRange = float2(4.0f, 4.0f) / float2(max(texW, 1), max(texH, 1));
        float2 screenTexSize = float2(1.0f, 1.0f) / max(fwidth(input.texCoord), float2(0.00001f, 0.00001f));
        float screenPxRange = max(0.5f * dot(unitRange, screenTexSize), 1.0f);

        float sigDist = (dist - 0.5f) * screenPxRange;
        float alpha = clamp(sigDist + 0.5f, 0.0f, 1.0f);

        float4 resultColor = input.color;
        resultColor.a *= alpha;
        if (resultColor.a < 0.001f) discard;
        return resultColor;
    }
    else if (input.effectType > 0.5f) // 1.0 = UI Box with Rounded Corners, Border and Box Shadow
    {
        float2 extents = input.dimensions * 0.5f;
        float4 r = input.cornerRadii;

        // Shadow distance
        float shadowAlpha = 0.0f;
        if (input.shadowBlur > 0.0f)
        {
            float shadowDist = RoundedRectSDF(input.localPosition - input.shadowOffset, extents, r);
            float blur = input.shadowBlur;
            shadowAlpha = 1.0f - smoothstep(-blur, blur, shadowDist);
            shadowAlpha *= input.shadowColor.a;
        }

        // Rect distance
        float dist = RoundedRectSDF(input.localPosition, extents, r);
        float edgeSoftness = clamp(fwidth(dist), 0.7f, 1.5f);
        float bgAlpha = 1.0f - smoothstep(-0.5f * edgeSoftness, 0.5f * edgeSoftness, dist);

        // Border distance
        float borderAlpha = 0.0f;
        if (input.borderWidth > 0.0f)
        {
            float borderDist = abs(dist + input.borderWidth * 0.5f) - input.borderWidth * 0.5f;
            borderAlpha = 1.0f - smoothstep(-0.5f * edgeSoftness, 0.5f * edgeSoftness, borderDist);
        }

        // Blend
        float4 resultColor = texColor;

        if (input.borderWidth > 0.0f)
        {
            resultColor = lerp(resultColor, input.borderColor, borderAlpha);
        }

        if (input.shadowBlur > 0.0f && bgAlpha < 1.0f)
        {
            float4 shadowFill = float4(input.shadowColor.rgb, shadowAlpha);
            resultColor = lerp(shadowFill, resultColor, bgAlpha);
        }
        else
        {
            resultColor.a *= bgAlpha;
        }

        if (resultColor.a < 0.001f) discard;
        return resultColor;
    }

    if (texColor.a < 0.001f) discard;
    return texColor;
}
