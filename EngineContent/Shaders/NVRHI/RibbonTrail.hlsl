// Engivix NVRHI Ribbon Trail Shader
// Procedural layered ribbon trail shader inspired by / compatible with Rigmatik animforge.effect.export presets.
// Renders into HDRSceneColor with depth test (no depth write) and alpha blending so HDR Bloom automatically lights up slashes.

cbuffer RibbonTrailCB : register(b0) {
    float4x4 g_ViewProj;
    float4   g_Color;          // rgb = base body color, a = layer index (0=top with rim, 1/2=deeper)
    float4   g_MidColor;       // rgb = mid gradient color, a = head UV
    float4   g_TipColor;       // rgb = tip highlight color, a = tail UV
    float4   g_Params0;        // x = time, y = noiseScale, z = flow, w = erosion
    float4   g_Params1;        // x = intensity, y = streak, z = rimGlow, w = fade (0..1)
    float4   g_Params2;        // x = groundY, y = reserved, z = reserved, w = reserved
};

struct VSInput {
    float3 Position : POSITION;
    float3 UVDist   : TEXCOORD0;
};

struct PSInput {
    float4 Position : SV_POSITION;
    float2 UV       : TEXCOORD0;
    float3 WorldPos : TEXCOORD1;
};

PSInput VSMain(VSInput input) {
    PSInput o;
    o.Position = mul(g_ViewProj, float4(input.Position, 1.0));
    o.UV = input.UVDist.xy;
    o.WorldPos = input.Position;
    return o;
}

float hash2(float2 p) {
    uint2 q = uint2(int2(floor(p))) * uint2(1597334673u, 3812015801u);
    uint n = (q.x ^ q.y) * 1597334673u;
    return (float)n * (1.0 / 4294967295.0);
}

float vnoise(float2 p) {
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0 - 2.0 * f);
    return lerp(
        lerp(hash2(i), hash2(i + float2(1.0, 0.0)), u.x),
        lerp(hash2(i + float2(0.0, 1.0)), hash2(i + float2(1.0, 1.0)), u.x),
        u.y
    );
}

float fbm(float2 p) {
    return 0.55 * vnoise(p) + 0.30 * vnoise(p * 2.1 + 3.7) + 0.15 * vnoise(p * 4.3 + 9.1);
}

float4 PSMain(PSInput input) : SV_TARGET {
    float layer      = g_Color.a;
    float head       = g_MidColor.a;
    float tail       = g_TipColor.a;
    float time       = g_Params0.x;
    float noiseScale = g_Params0.y;
    float flow       = g_Params0.z;
    float erosion    = g_Params0.w;
    float intensity  = g_Params1.x;
    float streak     = g_Params1.y;
    float rimGlow    = g_Params1.z;
    float fade       = g_Params1.w;
    float groundY    = g_Params2.x;

    float x = input.UV.x;
    float y = input.UV.y;
    float t = saturate((x - tail) / max(1e-4, head - tail));

    // Flow lines: stretched along swing, bent by slower noise so they never read as flat rings
    float2 p = float2(
        x * noiseScale * 5.5 - time * flow * 0.35 + layer * 7.3,
        y * noiseScale * (2.4 + 6.5 * streak) + x * 2.2 + layer * 3.1
    );
    float bend = fbm(p * 0.5 + 11.0);
    float n = fbm(p + float2(bend * 1.3, bend * 2.8));
    float lines = lerp(n, smoothstep(0.32, 0.72, n), streak);

    // Layer cross-blade offset; crisp outer edge
    float lo = layer * 0.2;
    float across = smoothstep(lo, lo + 0.3, y) * smoothstep(1.0, 0.975, y);

    // Tail tapers toward outer edge like a brush stroke
    float yl = 1.0 - (0.2 + 0.8 * pow(max(t, 1e-4), 0.75));
    float taper = smoothstep(yl, yl + 0.16, y);

    // Erosion eats tail-first along noise strokes
    float eat = erosion * (1.0 - t) * 1.3 + layer * 0.06;
    float cut = smoothstep(eat, eat + 0.1, lines + t * 0.22);
    float inside = step(tail, x) * step(x, head);
    float a = across * taper * cut * inside;

    // Color ramp: base -> mid -> tip pushed by flow lines
    float g = saturate(t * 0.55 + y * 0.45 + (lines - 0.5) * 0.6 - layer * 0.22);
    float3 col = (g < 0.5)
        ? lerp(g_Color.rgb, g_MidColor.rgb, g * 2.0)
        : lerp(g_MidColor.rgb, g_TipColor.rgb, (g - 0.5) * 2.0);
    col *= (0.7 + 0.6 * lines) * intensity;
    col += g_TipColor.rgb * smoothstep(0.66, 0.78, n) * streak * intensity * 0.7;

    // Bright outer rim glow on top layer only
    float rim = smoothstep(0.955, 0.99, y) * rimGlow * (0.35 + 0.65 * t) * inside
                * step(layer, 0.5) * smoothstep(eat * 0.5, eat * 0.5 + 0.1, lines + t * 0.4);
    col += float3(1.0, 1.0, 1.0) * rim * intensity * 1.4;
    a = saturate(a + rim);

    // End-of-swing breakup fade with glowing burn edge
    float gone = fade * 1.15;
    float burn = 1.0 - smoothstep(lines - 0.1, lines + 0.02, gone);
    col += g_TipColor.rgb * intensity * 0.8 * step(0.001, fade) * (1.0 - smoothstep(0.0, 0.09, abs(lines - gone)));
    a *= burn;

    // Clip gracefully at ground plane
    a *= smoothstep(groundY, groundY + 0.04, input.WorldPos.y);

    if (a < 0.005) discard;
    return float4(col, a);
}
