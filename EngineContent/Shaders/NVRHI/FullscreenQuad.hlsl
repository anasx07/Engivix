struct VSOutput
{
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOutput mainVS(uint vertexID : SV_VertexID)
{
    VSOutput output;
    output.uv = float2((vertexID << 1) & 2, vertexID & 2);
    output.pos = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}

float4 mainPS(VSOutput input) : SV_Target
{
    float3 topColor = float3(0.08f, 0.12f, 0.18f);
    float3 bottomColor = float3(0.18f, 0.22f, 0.30f);
    float3 color = lerp(topColor, bottomColor, input.uv.y);
    return float4(color, 1.0f);
}
