// Engivix VAT (Vertex Animation Texture) Instanced Crowd Shader
// Uses a linear StructuredBuffer<float4> (zero 16,384-pixel Texture2D width cap!)
// so high-poly Mixamo/rigged characters render cleanly alongside low-poly crowd LODs.

cbuffer CrowdCB : register(b0)
{
    float4x4 g_ViewProj;
    float4   g_TimeParams; // x = elapsedTime, y = clipDuration, z = vertexCount, w = totalFrames
    float4   g_SunDir;     // xyz = normalized direction toward sun
};

struct VATInstanceData
{
    float4x4 WorldTransform;
    float4   AnimParams;   // x = phaseOffset (0..1), y = playSpeed, z = clipRowStart, w = clipFrameCount
    float4   TintColor;    // rgb = jersey tint, a = brightness
};

StructuredBuffer<VATInstanceData> g_Instances      : register(t0);
StructuredBuffer<float4>          g_VATPositionBuf : register(t1);

struct VSInput
{
    float3 Position   : POSITION;
    float3 Normal     : NORMAL;
    uint   VertexID   : SV_VertexID;
    uint   InstanceID : SV_InstanceID;
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float3 Normal   : NORMAL;
    float4 Tint     : COLOR0;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    VATInstanceData inst = g_Instances[input.InstanceID];

    float clipFrames  = max(inst.AnimParams.w, 1.0);
    float duration    = max(g_TimeParams.y, 0.01);
    uint  vertexCount = max((uint)g_TimeParams.z, 1u);
    uint  totalFrames = max((uint)g_TimeParams.w, 1u);

    float tNorm = frac(inst.AnimParams.x + (g_TimeParams.x * inst.AnimParams.y) / duration);
    float fIdx  = tNorm * clipFrames;
    uint  f0    = ((uint)floor(fIdx)) % (uint)clipFrames;
    uint  f1    = (f0 + 1u) % (uint)clipFrames;
    float blend = frac(fIdx);

    uint rowBase = (uint)inst.AnimParams.z;
    uint idx0 = ((rowBase + f0) % totalFrames) * vertexCount + (input.VertexID % vertexCount);
    uint idx1 = ((rowBase + f1) % totalFrames) * vertexCount + (input.VertexID % vertexCount);

    float3 delta0 = g_VATPositionBuf[idx0].xyz;
    float3 delta1 = g_VATPositionBuf[idx1].xyz;
    float3 animatedPos = input.Position + lerp(delta0, delta1, blend);

    float4 worldPos = mul(inst.WorldTransform, float4(animatedPos, 1.0));
    output.Position = mul(g_ViewProj, worldPos);
    output.Normal   = normalize(mul((float3x3)inst.WorldTransform, input.Normal));
    output.Tint     = inst.TintColor;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float3 N = normalize(input.Normal);
    float3 L = normalize(g_SunDir.xyz);
    float ndl = saturate(dot(N, L));
    float3 lit = input.Tint.rgb * input.Tint.a * (0.28 + 0.72 * ndl);
    return float4(lit, 1.0);
}
