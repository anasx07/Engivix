// Engivix Engine - Editor Overlay HLSL Shader
// Selection Silhouette, Selection Outline, and 3D Transform Gizmo

cbuffer SilhouetteCB : register(b0)
{
    row_major float4x4 g_WorldViewProj;
};

struct VSInput
{
    float3 Position  : POSITION;
    float3 Normal    : NORMAL;
    float2 TexCoord  : TEXCOORD;
    float3 Tangent   : TANGENT;
    float3 Bitangent : BINORMAL;
};

struct SilhouetteVSOutput
{
    float4 Position : SV_Position;
};

SilhouetteVSOutput selectionSilhouetteVS(VSInput input)
{
    SilhouetteVSOutput output;
    output.Position = mul(float4(input.Position, 1.0f), g_WorldViewProj);
    return output;
}

float4 selectionSilhouettePS(SilhouetteVSOutput input) : SV_Target
{
    return float4(1.0f, 1.0f, 1.0f, 1.0f);
}

// Outline composite pass
cbuffer OutlineCB : register(b0)
{
    float4 g_OutlineColor;
    float4 g_ScreenParams; // x: width, y: height, z: 1/width, w: 1/height
    float4 g_OutlineParams; // x: radius, y: innerFillAlpha, zw: 0
};

Texture2D g_MaskTexture : register(t0);
SamplerState g_MaskSampler : register(s0);

struct FullscreenVSOutput
{
    float4 Position : SV_Position;
    float2 TexCoord : TEXCOORD0;
};

FullscreenVSOutput selectionOutlineVS(uint vertexID : SV_VertexID)
{
    FullscreenVSOutput output;
    output.TexCoord = float2((vertexID << 1) & 2, vertexID & 2);
    output.Position = float4(output.TexCoord * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

float4 selectionOutlinePS(FullscreenVSOutput input) : SV_Target
{
    int2 texSize;
    g_MaskTexture.GetDimensions(texSize.x, texSize.y);
    int2 centerCoord = int2(input.TexCoord * float2(texSize));

    float centerMask = g_MaskTexture.Load(int3(centerCoord, 0)).r;
    float maxRadius = max(1.0f, g_OutlineParams.x);
    float fillAlpha = g_OutlineParams.y;

    if (centerMask < 0.5f)
    {
        int r = int(ceil(maxRadius));
        float minDist = 999.0f;

        [unroll]
        for (int y = -3; y <= 3; ++y)
        {
            [unroll]
            for (int x = -3; x <= 3; ++x)
            {
                if (abs(x) > r || abs(y) > r) continue;
                int2 sampleCoord = centerCoord + int2(x, y);
                if (sampleCoord.x >= 0 && sampleCoord.x < texSize.x &&
                    sampleCoord.y >= 0 && sampleCoord.y < texSize.y)
                {
                    float s = g_MaskTexture.Load(int3(sampleCoord, 0)).r;
                    if (s > 0.5f)
                    {
                        float dist = length(float2(x, y));
                        if (dist < minDist) minDist = dist;
                    }
                }
            }
        }

        if (minDist <= maxRadius)
        {
            float edge = saturate((maxRadius - minDist) * 1.5f + 0.3f);
            return float4(g_OutlineColor.rgb, g_OutlineColor.a * edge);
        }
        discard;
    }
    else
    {
        bool nearInnerEdge = false;
        [unroll]
        for (int y = -1; y <= 1; ++y)
        {
            [unroll]
            for (int x = -1; x <= 1; ++x)
            {
                if (x == 0 && y == 0) continue;
                int2 sampleCoord = centerCoord + int2(x, y);
                if (sampleCoord.x >= 0 && sampleCoord.x < texSize.x &&
                    sampleCoord.y >= 0 && sampleCoord.y < texSize.y)
                {
                    float s = g_MaskTexture.Load(int3(sampleCoord, 0)).r;
                    if (s < 0.5f)
                    {
                        nearInnerEdge = true;
                        break;
                    }
                }
            }
            if (nearInnerEdge) break;
        }

        if (nearInnerEdge)
        {
            return float4(g_OutlineColor.rgb, 0.85f);
        }
        if (fillAlpha > 0.001f)
        {
            return float4(g_OutlineColor.rgb, fillAlpha);
        }
        discard;
    }

    return float4(0, 0, 0, 0);
}

// 3D Transform Gizmo pass
cbuffer GizmoCB : register(b0)
{
    row_major float4x4 g_GizmoWorldViewProj;
    float4 g_GizmoColor;
};

struct GizmoVSOutput
{
    float4 Position : SV_Position;
};

GizmoVSOutput gizmoVS(VSInput input)
{
    GizmoVSOutput output;
    output.Position = mul(float4(input.Position, 1.0f), g_GizmoWorldViewProj);
    return output;
}

float4 gizmoPS(GizmoVSOutput input) : SV_Target
{
    return g_GizmoColor;
}

// Infinite Editor Floor Grid pass (Y = 0 plane, Anti-Aliased + Scene Depth Occluded)
cbuffer EditorGridCB : register(b0)
{
    row_major float4x4 g_GridViewProj;
    row_major float4x4 g_GridInvViewProj;
    float4 g_GridCameraPos; // xyz = camera position
    float4 g_GridParams;    // x = cellSize (1.0m), y = fadeDistance (220.0m), z = opacity (1.0), w = reversedZ
};

struct EditorGridPSOutput
{
    float4 Color : SV_Target;
    float  Depth : SV_Depth;
};

float3 UnprojectGridPoint(float x, float y, float z, float4x4 invVP)
{
    float4 unprojected = mul(float4(x, y, z, 1.0f), invVP);
    return unprojected.xyz / ((abs(unprojected.w) > 1e-6f) ? unprojected.w : 1e-6f);
}

float PristineGrid(float2 uv, float lineWidth)
{
    float2 dUV = fwidth(uv);
    float2 gridDist = abs(frac(uv - 0.5f) - 0.5f);
    float2 lineDist = gridDist / max(dUV, float2(1e-5f, 1e-5f));
    float lineFactor = min(lineDist.x, lineDist.y);
    float lineVal = 1.0f - min(lineFactor / lineWidth, 1.0f);
    float maxD = max(dUV.x, dUV.y);
    float lodFade = 1.0f - smoothstep(0.18f, 0.45f, maxD);
    return lineVal * lodFade;
}

EditorGridPSOutput editorGridPS(FullscreenVSOutput input)
{
    EditorGridPSOutput output;

    float2 ndcXY = float2(input.TexCoord.x * 2.0f - 1.0f, 1.0f - input.TexCoord.y * 2.0f);
    float3 p0 = UnprojectGridPoint(ndcXY.x, ndcXY.y, 0.9f, g_GridInvViewProj);
    float3 p1 = UnprojectGridPoint(ndcXY.x, ndcXY.y, 0.1f, g_GridInvViewProj);

    float3 rayDir = p1 - p0;
    float denom = rayDir.y;
    bool validRay = (abs(denom) >= 1e-6f);
    float safeDenom = validRay ? denom : 1.0f;
    float t = -p0.y / safeDenom;
    float3 fragPos3D = p0 + t * rayDir;

    float cellSize = max(g_GridParams.x, 0.01f);
    float fadeDist = max(g_GridParams.y, 10.0f);
    float baseOpacity = saturate(g_GridParams.z);

    // Evaluate derivatives across full 2x2 pixel quad before discarding
    float2 gridCoord = fragPos3D.xz / cellSize;
    float minorLine = PristineGrid(gridCoord, 1.0f);
    float majorLine = PristineGrid(gridCoord * 0.1f, 1.25f);
    float macroLine = PristineGrid(gridCoord * 0.01f, 1.4f);
    float2 dPos = fwidth(fragPos3D.xz);

    if (!validRay) discard;

    float4 clip = mul(float4(fragPos3D, 1.0f), g_GridViewProj);
    if (clip.w <= 1e-4f) discard;
    float ndcZ = clip.z / clip.w;
    if (ndcZ < 0.0f || ndcZ > 1.0f) discard;

    float3 camPos = g_GridCameraPos.xyz;
    float dist3D = length(fragPos3D - camPos);
    float distXZ = length(fragPos3D.xz - camPos.xz);
    float3 viewDir = (dist3D > 1e-4f) ? (fragPos3D - camPos) / dist3D : float3(0.0f, -1.0f, 0.0f);

    float horizonFade = 1.0f - exp(-abs(viewDir.y) * 18.0f);
    float minorFade = exp(-pow(distXZ / (fadeDist * 0.35f), 2.0f));
    float majorFade = exp(-pow(distXZ / fadeDist, 2.0f));
    float macroFade = exp(-pow(distXZ / (fadeDist * 4.0f), 2.0f));

    float minorAlpha = minorLine * minorFade * 0.38f;
    float majorAlpha = majorLine * majorFade * 0.68f;
    float macroAlpha = macroLine * macroFade * 0.45f;

    float3 minorColor = float3(0.36f, 0.39f, 0.44f);
    float3 majorColor = float3(0.56f, 0.60f, 0.66f);
    float3 macroColor = float3(0.48f, 0.52f, 0.58f);

    float3 gridColor = minorColor;
    float gridAlpha = minorAlpha;

    gridColor = lerp(gridColor, majorColor, majorAlpha);
    gridAlpha = max(gridAlpha, majorAlpha);

    gridColor = lerp(gridColor, macroColor, macroAlpha);
    gridAlpha = max(gridAlpha, macroAlpha);

    // Primary world coordinate axes on XZ ground plane (X = Red, Z = Blue)
    float xAxisLine = 1.0f - min(abs(fragPos3D.z) / max(dPos.y * 1.5f, 1e-4f), 1.0f);
    float zAxisLine = 1.0f - min(abs(fragPos3D.x) / max(dPos.x * 1.5f, 1e-4f), 1.0f);
    float axisFade = exp(-pow(distXZ / (fadeDist * 1.5f), 2.0f));

    float zAlpha = zAxisLine * axisFade * 0.85f;
    gridColor = lerp(gridColor, float3(0.24f, 0.55f, 0.96f), zAlpha);
    gridAlpha = max(gridAlpha, zAlpha);

    float xAlpha = xAxisLine * axisFade * 0.85f;
    gridColor = lerp(gridColor, float3(0.88f, 0.24f, 0.24f), xAlpha);
    gridAlpha = max(gridAlpha, xAlpha);

    gridAlpha *= horizonFade * baseOpacity;
    if (gridAlpha <= 0.002f) discard;

    output.Color = float4(gridColor, saturate(gridAlpha));
    output.Depth = ndcZ;
    return output;
}
