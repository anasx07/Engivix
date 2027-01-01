// =========================================================================
// ParticleRender.hlsl - Engivix NVRHI GPU Particle Billboard Raster Shader
// Supports: D3D11 (DXBC 5.0), D3D12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// Camera-facing & velocity-stretched billboards with soft depth fading
// =========================================================================

struct GPUParticle
{
    float3 Position;
    float  Lifetime;
    float3 Velocity;
    float  Age;
    float4 Color;
    float  Size;
    float  Rotation;
    uint   Type; // 0 = Sparks, 1 = Smoke, 2 = Fire, 3 = Rain
    float  Pad;
};

cbuffer ParticleRenderCB : register(b0)
{
    row_major float4x4 g_View;
    row_major float4x4 g_Proj;
    row_major float4x4 g_ViewProj;
    row_major float4x4 g_InvViewProj;
    float4 g_CameraPos;     // xyz: CameraPos, w: SoftParticlesDistance (e.g. 0.35f)
    float4 g_ScreenParams;   // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_FlipbookParams; // x: UseTexture (0/1), y: Cols, z: Rows, w: BlendFrames (0/1)
};

StructuredBuffer<GPUParticle> g_Particles : register(t0);
Texture2D<float> g_DepthTexture           : register(t1);
Texture2D<float4> g_SpriteTexture         : register(t2);
SamplerState g_PointSampler               : register(s0);
SamplerState g_LinearSampler              : register(s1);

struct ParticleVSOutput
{
    float4 Position  : SV_Position;
    float2 UV        : TEXCOORD0;
    float4 Color     : COLOR0;
    float3 WorldPos  : TEXCOORD1;
    float  NormAge   : TEXCOORD2;
    uint   Type      : BLENDINDICES0;
};

static const float2 QuadOffsets[6] = {
    float2(-1.0f, -1.0f),
    float2( 1.0f, -1.0f),
    float2( 1.0f,  1.0f),
    float2(-1.0f, -1.0f),
    float2( 1.0f,  1.0f),
    float2(-1.0f,  1.0f)
};

static const float2 QuadUVs[6] = {
    float2(0.0f, 1.0f),
    float2(1.0f, 1.0f),
    float2(1.0f, 0.0f),
    float2(0.0f, 1.0f),
    float2(1.0f, 0.0f),
    float2(0.0f, 0.0f)
};

float3 ReconstructWorld(float2 uv, float depth, float4x4 invVP)
{
    float4 clip = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldH = mul(clip, invVP);
    return worldH.xyz / worldH.w;
}

ParticleVSOutput particleVS(uint vertexID : SV_VertexID, uint instanceID : SV_InstanceID)
{
    ParticleVSOutput output;
    uint particleIdx = instanceID;
    GPUParticle p = g_Particles[particleIdx];

    // Dead or invisible particle: collapse to infinity
    if (p.Age >= p.Lifetime || p.Size <= 0.0001f || p.Color.a <= 0.001f)
    {
        output.Position = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.UV = float2(0.0f, 0.0f);
        output.Color = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.WorldPos = float3(0.0f, 0.0f, 0.0f);
        output.NormAge = 1.0f;
        output.Type = 0;
        return output;
    }

    uint vId = vertexID % 6;
    float2 offset = QuadOffsets[vId];
    float2 uv = QuadUVs[vId];

    // Extract camera basis vectors from GLM column-major view matrix stored as row_major HLSL float4x4
    float3 camRight = float3(g_View[0].x, g_View[1].x, g_View[2].x);
    float3 camUp    = float3(g_View[0].y, g_View[1].y, g_View[2].y);
    float3 camFwd   = float3(g_View[0].z, g_View[1].z, g_View[2].z);

    float3 worldPos = p.Position;
    float speed = length(p.Velocity);

    // Stretched billboard for fast sparks or rain streaks
    if ((p.Type == 0 || p.Type == 3) && speed > 2.0f)
    {
        float3 velDir = p.Velocity / speed;
        float3 side = normalize(cross(velDir, -camFwd));
        float stretch = min(speed * 0.04f, 1.2f);

        worldPos += (side * offset.x * p.Size) + (velDir * (offset.y * stretch + stretch * 0.5f) * p.Size * 2.0f);
    }
    else
    {
        // Standard rotated camera-facing billboard
        float c = cos(p.Rotation);
        float s = sin(p.Rotation);
        float2 rotOffset = float2(
            offset.x * c - offset.y * s,
            offset.x * s + offset.y * c
        );
        worldPos += (camRight * rotOffset.x + camUp * rotOffset.y) * p.Size;
    }

    output.Position = mul(float4(worldPos, 1.0f), g_ViewProj);
    output.UV = uv;
    output.Color = p.Color;
    output.WorldPos = worldPos;
    output.NormAge = saturate(p.Age / max(p.Lifetime, 0.001f));
    output.Type = p.Type;

    return output;
}

float2 ComputeFlipbookUV(float2 baseUV, uint frameIdx, uint cols, uint rows)
{
    uint safeCols = max(cols, 1u);
    uint safeRows = max(rows, 1u);
    uint total = safeCols * safeRows;
    uint f = frameIdx % total;
    uint cx = f % safeCols;
    uint cy = f / safeCols;
    float2 cellSize = float2(1.0f / float(safeCols), 1.0f / float(safeRows));
    return (float2(float(cx), float(cy)) + baseUV) * cellSize;
}

float4 particlePS(ParticleVSOutput input) : SV_Target
{
    float4 spriteSample = float4(1.0f, 1.0f, 1.0f, 1.0f);
    float shapeAlpha = 1.0f;

    if (g_FlipbookParams.x > 0.5f)
    {
        uint cols = max(uint(g_FlipbookParams.y + 0.5f), 1u);
        uint rows = max(uint(g_FlipbookParams.z + 0.5f), 1u);
        uint totalFrames = cols * rows;
        if (totalFrames > 1u)
        {
            float fPos = saturate(input.NormAge) * float(totalFrames - 1u);
            uint f0 = uint(floor(fPos));
            uint f1 = min(f0 + 1u, totalFrames - 1u);
            float blendT = frac(fPos);

            float4 c0 = g_SpriteTexture.Sample(g_LinearSampler, ComputeFlipbookUV(input.UV, f0, cols, rows));
            if (g_FlipbookParams.w > 0.5f && f1 != f0)
            {
                float4 c1 = g_SpriteTexture.Sample(g_LinearSampler, ComputeFlipbookUV(input.UV, f1, cols, rows));
                spriteSample = lerp(c0, c1, blendT);
            }
            else
            {
                spriteSample = c0;
            }
        }
        else
        {
            spriteSample = g_SpriteTexture.Sample(g_LinearSampler, input.UV);
        }
        shapeAlpha = spriteSample.a;
    }
    else
    {
        float dist = length(input.UV - 0.5f) * 2.0f;
        if (dist > 1.0f)
            discard;

        if (input.Type == 1) // Smoke: soft gaussian puff
        {
            shapeAlpha = exp(-dist * dist * 3.0f);
        }
        else if (input.Type == 2) // Fire: hot luminous core
        {
            shapeAlpha = pow(saturate(1.0f - dist), 1.35f);
        }
        else if (input.Type == 3) // Rain: slim droplet
        {
            shapeAlpha = saturate(1.0f - abs(input.UV.x - 0.5f) * 2.5f);
        }
        else // Sparks: sharp bright point
        {
            shapeAlpha = pow(saturate(1.0f - dist), 2.0f);
        }
    }

    // -------------------------------------------------------------
    // Soft Particle Depth Fading
    // Prevents harsh line intersection artifacts with scene meshes
    // -------------------------------------------------------------
    float2 screenUV = input.Position.xy * g_ScreenParams.zw;
    float sceneDepth = g_DepthTexture.SampleLevel(g_PointSampler, screenUV, 0).r;

    float softFade = 1.0f;
    if (sceneDepth > 0.0001f && sceneDepth < 0.9999f)
    {
        float3 sceneWorldPos = ReconstructWorld(screenUV, sceneDepth, g_InvViewProj);
        float distScene = distance(g_CameraPos.xyz, sceneWorldPos);
        float distParticle = distance(g_CameraPos.xyz, input.WorldPos);
        float depthDiff = distScene - distParticle;

        float softDistance = max(g_CameraPos.w, 0.05f);
        softFade = saturate(depthDiff / softDistance);
    }

    float finalAlpha = input.Color.a * shapeAlpha * softFade;
    if (finalAlpha <= 0.002f)
        discard;

    // Emissive HDR pre-multiplied color output
    return float4(spriteSample.rgb * input.Color.rgb * finalAlpha, finalAlpha);
}
