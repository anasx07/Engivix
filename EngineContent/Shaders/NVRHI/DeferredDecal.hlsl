// =========================================================================
// Engivix Engine - Deferred Decal HLSL Shader (Screen-Space Projected Box Decals)
// Target Backends: Direct3D 11 (DXBC 5.0), Direct3D 12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// =========================================================================

cbuffer DecalCB : register(b0)
{
    row_major float4x4 g_DecalWorld;          // Decal box world matrix
    row_major float4x4 g_DecalInvWorld;       // Decal box inverse world matrix
    row_major float4x4 g_ViewProj;            // View-Projection matrix
    row_major float4x4 g_InvViewProj;         // Inverse View-Projection matrix
    float4 g_DecalColor;                      // Base color tint & alpha (RGBA)
    float4 g_DecalParams0;                    // x: Opacity, y: BlendMode (0:Translucent, 1:Stain, 2:NormalOnly, 3:Emissive, 4:AlbedoOnly), z: AngleCutoff, w: InvAngleFadeRange
    float4 g_DecalParams1;                    // x: NormalStrength, y: Roughness, z: Metallic, w: EmissiveIntensity
    float4 g_DecalEmissiveColor;              // rgb: Emissive Color, w: Unused
    float4 g_ScreenParams;                    // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_CameraPos;                       // xyz: Camera position in world space, w: Unused
    float4 g_DecalForward;                    // xyz: Decal projection forward vector in world space, w: Unused
    float4 g_DecalTangent;                    // xyz: Decal tangent vector in world space, w: Unused
    float4 g_DecalBitangent;                  // xyz: Decal bitangent vector in world space, w: Unused
};

Texture2D g_GBufferDepth       : register(t0);
Texture2D g_DecalAlbedo        : register(t1);
Texture2D g_DecalNormal        : register(t2);
Texture2D g_DecalMaterial      : register(t3); // R: Roughness, G: Metallic, B: Specular/AO

SamplerState g_PointClampSampler  : register(s0);
SamplerState g_LinearClampSampler : register(s1);

struct DecalVSInput
{
    float3 position  : POSITION;
    float3 normal    : NORMAL;
    float2 uv        : TEXCOORD0;
    float3 tangent   : TANGENT;
    float3 bitangent : BINORMAL;
};

struct DecalVSOutput
{
    float4 position    : SV_Position;
    float4 clipPos     : TEXCOORD0;
};

DecalVSOutput decalVS(DecalVSInput input)
{
    DecalVSOutput output;
    float4 worldPos = mul(float4(input.position, 1.0f), g_DecalWorld);
    output.position = mul(worldPos, g_ViewProj);
    output.clipPos = output.position;
    return output;
}

// Reconstruct world space position from scene depth buffer
float3 DecalReconstructWorldPos(float2 uv, float depth)
{
    float4 clipPos = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldPosH = mul(clipPos, g_InvViewProj);
    return worldPosH.xyz / max(worldPosH.w, 1e-6f);
}

float2 OctWrap(float2 v)
{
    float2 s = float2(v.x >= 0.0f ? 1.0f : -1.0f, v.y >= 0.0f ? 1.0f : -1.0f);
    return (1.0f - abs(v.yx)) * s;
}

float2 OctahedralEncode(float3 n)
{
    float l = abs(n.x) + abs(n.y) + abs(n.z);
    if (l < 1e-6f) return float2(0.0f, 0.0f);
    n /= l;
    return (n.z >= 0.0f) ? n.xy : OctWrap(n.xy);
}

struct DecalPSOutput
{
    float4 Albedo   : SV_Target0; // rgb: Albedo, a: Metallic
    float4 Normal   : SV_Target1; // rg: Octahedral Normal (RG16_SNORM), b: Unused, a: Normal Blend Alpha
    float4 Material : SV_Target2; // r: Roughness, g: AO, b: ShadingModel, a: Unused
};

DecalPSOutput decalPS(DecalVSOutput input)
{
    // Screen-space texture coordinates [0, 1]
    float2 screenUV = input.position.xy * g_ScreenParams.zw;
    if (g_ScreenParams.z <= 0.0f || g_ScreenParams.w <= 0.0f)
    {
        screenUV = (input.clipPos.xy / max(input.clipPos.w, 1e-6f)) * float2(0.5f, -0.5f) + 0.5f;
    }

    // Sample scene depth from G-Buffer
    float depth = g_GBufferDepth.SampleLevel(g_PointClampSampler, screenUV, 0).r;

    // Discard background / sky pixels
    bool isReversedZ = (g_CameraPos.w > 0.5f);
    bool isSky = isReversedZ ? (depth <= 0.000001f) : (depth >= 1.0f || depth <= 0.000001f);
    if (isSky)
    {
        discard;
    }

    // Reconstruct world space position of underlying surface
    float3 worldPos = DecalReconstructWorldPos(screenUV, depth);

    // Transform world space position into decal local box space [-0.5, 0.5]^3
    float4 localPos = mul(float4(worldPos, 1.0f), g_DecalInvWorld);

    // Discard pixels outside the bounding box
    if (abs(localPos.x) > 0.5f || abs(localPos.y) > 0.5f || abs(localPos.z) > 0.5f)
    {
        discard;
    }

    // Projected UV coordinates on local X-Y plane
    float2 decalUV = float2(localPos.x + 0.5f, 0.5f - localPos.y);

    // Compute geometric surface normal from depth derivatives
    float3 ddxPos = ddx(worldPos);
    float3 ddyPos = ddy(worldPos);
    float3 geomNormal = normalize(cross(ddyPos, ddxPos));
    if (dot(geomNormal, g_CameraPos.xyz - worldPos) < 0.0f)
    {
        geomNormal = -geomNormal;
    }

    // Angle attenuation (grazing angle fade to prevent texture stretching)
    float cosCutoff = g_DecalParams0.z;
    float invAngleFade = g_DecalParams0.w;
    float angleCos = max(dot(geomNormal, -g_DecalForward.xyz), 0.0f);
    float angleFade = saturate((angleCos - cosCutoff) * invAngleFade);

    // Depth boundary and box edge fading
    float depthFade = saturate((0.5f - abs(localPos.z)) / 0.1f);
    float boxEdgeFade = saturate((0.5f - abs(localPos.x)) / 0.05f) * saturate((0.5f - abs(localPos.y)) / 0.05f);

    // Sample decal textures
    float4 texAlbedo = g_DecalAlbedo.Sample(g_LinearClampSampler, decalUV);
    float4 texNormal = g_DecalNormal.Sample(g_LinearClampSampler, decalUV);
    float4 texMaterial = g_DecalMaterial.Sample(g_LinearClampSampler, decalUV);

    float decalOpacity = g_DecalParams0.x * g_DecalColor.a * texAlbedo.a * angleFade * depthFade * boxEdgeFade;
    if (decalOpacity <= 0.001f)
    {
        discard;
    }

    // Albedo & Color
    float3 albedoColor = texAlbedo.rgb * g_DecalColor.rgb;

    // Normal mapping
    float normalStrength = g_DecalParams1.x;
    float3 unpackedNormal = texNormal.xyz * 2.0f - 1.0f;
    unpackedNormal.xy *= normalStrength;
    unpackedNormal = normalize(unpackedNormal);

    // Reconstruct tangent frame aligned with the underlying geometric surface normal.
    // This anchors the decal's normal map directly onto the actual surface rather than the bounding box,
    // ensuring decalWorldNormal stays strictly in the same hemisphere as geomNormal and eliminating
    // OctWrap fold discontinuities across the z=0 equator during hardware ROP blending.
    float3 surfaceNormal = geomNormal;
    float3 surfaceTangent = g_DecalTangent.xyz - dot(g_DecalTangent.xyz, surfaceNormal) * surfaceNormal;
    float lenT = length(surfaceTangent);
    surfaceTangent = (lenT > 1e-4f) ? (surfaceTangent / lenT) : cross(surfaceNormal, abs(surfaceNormal.z) < 0.99f ? float3(0.0f, 0.0f, 1.0f) : float3(1.0f, 0.0f, 0.0f));
    float3 surfaceBitangent = cross(surfaceNormal, surfaceTangent);

    float3 decalWorldNormal = normalize(
        unpackedNormal.x * surfaceTangent +
        unpackedNormal.y * surfaceBitangent +
        unpackedNormal.z * surfaceNormal
    );

    // Prevent hemisphere flipping across the z=0 equator relative to surfaceNormal
    if (surfaceNormal.z >= 0.0f)
    {
        decalWorldNormal.z = max(decalWorldNormal.z, 0.001f);
    }
    else
    {
        decalWorldNormal.z = min(decalWorldNormal.z, -0.001f);
    }
    decalWorldNormal = normalize(decalWorldNormal);

    float normalBlendAlpha = (normalStrength > 0.001f) ? (decalOpacity * saturate(normalStrength)) : 0.0f;
    float2 encodedNormal = OctahedralEncode(decalWorldNormal);

    // Material properties
    float roughness = saturate(g_DecalParams1.y * texMaterial.r);
    float metallic  = saturate(g_DecalParams1.z * texMaterial.g);
    float specular  = saturate(texMaterial.b * 0.5f);

    // Emissive
    float emissiveIntensity = g_DecalParams1.w;
    float3 emissiveColor = g_DecalEmissiveColor.rgb * emissiveIntensity * texAlbedo.rgb;

    uint blendMode = (uint)round(g_DecalParams0.y);

    DecalPSOutput output;
    if (blendMode == 1) // Stain mode (Multiplicative albedo, does not alter normals)
    {
        output.Albedo = float4(lerp(float3(1.0f, 1.0f, 1.0f), albedoColor, decalOpacity), metallic);
        output.Normal = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.Material = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    else if (blendMode == 2) // NormalOnly mode
    {
        output.Albedo = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.Normal = float4(encodedNormal.x, encodedNormal.y, 0.0f, normalBlendAlpha);
        output.Material = float4(roughness, 1.0f, 0.0f, decalOpacity);
    }
    else if (blendMode == 3) // Emissive mode (Albedo write)
    {
        output.Albedo = float4(emissiveColor * decalOpacity, 0.0f);
        output.Normal = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.Material = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    else if (blendMode == 4) // AlbedoOnly mode
    {
        output.Albedo = float4(albedoColor, decalOpacity);
        output.Normal = float4(0.0f, 0.0f, 0.0f, 0.0f);
        output.Material = float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    else // 0: Translucent mode
    {
        output.Albedo = float4(albedoColor, decalOpacity);
        output.Normal = float4(encodedNormal.x, encodedNormal.y, 0.0f, normalBlendAlpha);
        output.Material = float4(roughness, 1.0f, 0.0f, decalOpacity);
    }

    return output;
}

// Entry point aliases for default compilation
DecalVSOutput mainVS(DecalVSInput input)
{
    return decalVS(input);
}

DecalPSOutput mainPS(DecalVSOutput input)
{
    return decalPS(input);
}

