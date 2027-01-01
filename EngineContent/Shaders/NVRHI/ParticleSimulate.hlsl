// =========================================================================
// ParticleSimulate.hlsl - Engivix NVRHI GPU Particle Simulation Compute Shader
// Supports: D3D11 (DXBC 5.0), D3D12 (DXIL 6.0), Vulkan (SPIR-V 1.2)
// High-performance simulation for millions of particles with depth collision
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

cbuffer ParticleSimulationCB : register(b0)
{
    row_major float4x4 g_View;
    row_major float4x4 g_Proj;
    row_major float4x4 g_ViewProj;
    row_major float4x4 g_InvViewProj;
    float4 g_CameraPos;          // xyz: CameraPos, w: DeltaTime
    float4 g_ScreenParams;       // x: Width, y: Height, z: 1/Width, w: 1/Height
    float4 g_EmitterPos;         // xyz: EmitterPos, w: TotalTime
    float4 g_EmitterParams0;     // x: ParticleType, y: SpawnRate, z: InitialSpeed, w: Spread
    float4 g_EmitterParams1;     // x: Gravity, y: BounceFactor, z: CollisionDamping, w: CollisionThickness
    float4 g_ParticleParams;     // x: BaseLifetime, y: BaseSize, z: DepthCollisionEnabled, w: MaxParticles
    float4 g_ColorStart;         // rgba
    float4 g_ColorEnd;           // rgba
};

RWStructuredBuffer<GPUParticle> g_Particles : register(u0);

Texture2D<float> g_DepthTexture : register(t0);
SamplerState g_PointSampler     : register(s0);

// Fast GPU pseudo-random hash generator
float Hash(uint s)
{
    s ^= 2747636419u;
    s *= 2654435769u;
    s ^= s >> 16;
    s *= 2654435769u;
    s ^= s >> 16;
    s *= 2654435769u;
    return float(s) / 4294967295.0f;
}

float3 Hash3(uint s)
{
    return float3(
        Hash(s),
        Hash(s + 1013904223u),
        Hash(s + 2027808447u)
    );
}

float3 ReconstructWorld(float2 uv, float depth, float4x4 invVP)
{
    float4 clip = float4(uv.x * 2.0f - 1.0f, (1.0f - uv.y) * 2.0f - 1.0f, depth, 1.0f);
    float4 worldH = mul(clip, invVP);
    return worldH.xyz / worldH.w;
}

[numthreads(64, 1, 1)]
void ParticleSimulateCS(uint3 DTid : SV_DispatchThreadID)
{
    uint particleIdx = DTid.x;
    uint maxParticles = uint(g_ParticleParams.w);
    if (particleIdx >= maxParticles)
        return;

    GPUParticle p = g_Particles[particleIdx];

    float deltaTime = g_CameraPos.w;
    float totalTime = g_EmitterPos.w;
    uint particleType = uint(g_EmitterParams0.x);
    float baseLifetime = max(g_ParticleParams.x, 0.1f);
    float baseSize = max(g_ParticleParams.y, 0.01f);
    bool depthCollision = g_ParticleParams.z > 0.5f;

    uint seed = particleIdx * 1973u + uint(totalTime * 1000.0f);

    // -------------------------------------------------------------
    // Respawn Dead Particles
    // -------------------------------------------------------------
    if (p.Age >= p.Lifetime || p.Lifetime <= 0.0f)
    {
        bool firstSpawn = (p.Lifetime <= 0.0f);
        float3 rnd = Hash3(seed);
        float3 rndDir = rnd * 2.0f - 1.0f;
        if (length(rndDir) > 0.001f) rndDir = normalize(rndDir);
        else rndDir = float3(0.0f, 1.0f, 0.0f);

        p.Age = 0.0f;
        p.Type = particleType;
        p.Lifetime = baseLifetime * (0.8f + 0.4f * Hash(seed + 77u));
        p.Size = baseSize * (0.8f + 0.4f * Hash(seed + 131u));
        p.Rotation = Hash(seed + 257u) * 6.28318f;
        p.Color = g_ColorStart;

        float speed = g_EmitterParams0.z;
        float spread = g_EmitterParams0.w;

        if (particleType == 0) // Sparks
        {
            p.Position = g_EmitterPos.xyz;
            float3 up = float3(0.0f, 1.0f, 0.0f);
            float3 dir = normalize(lerp(up, rndDir, spread));
            p.Velocity = dir * speed * (0.7f + 0.6f * Hash(seed + 31u));
        }
        else if (particleType == 1) // Smoke
        {
            p.Position = g_EmitterPos.xyz + rndDir * 0.3f;
            float3 upward = float3(0.0f, 1.0f, 0.0f);
            p.Velocity = lerp(upward, rndDir, spread) * speed * 0.4f;
        }
        else if (particleType == 2) // Fire
        {
            p.Position = g_EmitterPos.xyz + float3(rnd.x - 0.5f, 0.0f, rnd.z - 0.5f) * 0.22f;
            p.Velocity = float3((rnd.x - 0.5f) * spread * 1.4f, speed * (0.8f + 0.4f * rnd.y), (rnd.z - 0.5f) * spread * 1.4f);
        }
        else if (particleType == 3) // Rain
        {
            // Spawn in a wide box above the emitter/camera
            float boxSize = 30.0f;
            p.Position = g_EmitterPos.xyz + float3((rnd.x - 0.5f) * boxSize, 15.0f + rnd.y * 5.0f, (rnd.z - 0.5f) * boxSize);
            p.Velocity = float3((rnd.x - 0.5f) * 1.5f, -speed, (rnd.z - 0.5f) * 1.5f);
            p.Lifetime = 2.0f;
            p.Size = baseSize * 0.6f;
        }
        else // Custom default
        {
            p.Position = g_EmitterPos.xyz;
            p.Velocity = rndDir * speed;
        }

        // Stagger initial particle ages so emitters start as a full continuous plume instead of a single blob
        if (firstSpawn)
        {
            float stagger = Hash(seed + 409u);
            p.Age = stagger * p.Lifetime;
            p.Position += p.Velocity * (p.Age * 0.65f);
            p.Color = lerp(g_ColorStart, g_ColorEnd, stagger);
        }

        g_Particles[particleIdx] = p;
        return;
    }

    // -------------------------------------------------------------
    // Physics Integration & Forces
    // -------------------------------------------------------------
    p.Age += deltaTime;
    float normAge = saturate(p.Age / p.Lifetime);

    float gravity = g_EmitterParams1.x;
    float bounce = g_EmitterParams1.y;
    float damping = g_EmitterParams1.z;
    float thickness = max(g_EmitterParams1.w, 0.05f);

    if (particleType == 0) // Sparks
    {
        p.Velocity.y += gravity * deltaTime;
        p.Velocity *= (1.0f - 0.2f * deltaTime); // air drag
        p.Color = lerp(g_ColorStart, g_ColorEnd, normAge);
    }
    else if (particleType == 1) // Smoke
    {
        // Gentle buoyancy and turbulence
        p.Velocity.y += abs(gravity) * 0.25f * deltaTime;
        float3 curl = float3(
            sin(p.Position.y * 2.0f + totalTime),
            cos(p.Position.x * 2.0f + totalTime),
            sin(p.Position.z * 2.0f + totalTime)
        );
        p.Velocity += curl * 0.4f * deltaTime;
        p.Velocity *= (1.0f - 0.8f * deltaTime);
        p.Size = baseSize * (1.0f + normAge * 2.5f); // smoke puffs expand
        p.Color = lerp(g_ColorStart, g_ColorEnd, normAge);
        p.Color.a *= (1.0f - normAge); // smooth fade
    }
    else if (particleType == 2) // Fire
    {
        p.Velocity.y += abs(gravity) * 0.5f * deltaTime;
        p.Velocity.xz += (Hash3(seed + uint(p.Age * 50.0f)).xz - 0.5f) * 2.0f * deltaTime;
        p.Velocity *= (1.0f - 0.5f * deltaTime);
        p.Size = baseSize * (1.0f - normAge * 0.4f); // flames taper as they rise
        p.Color = lerp(g_ColorStart, g_ColorEnd, normAge);
    }
    else if (particleType == 3) // Rain
    {
        p.Velocity.y += gravity * deltaTime;
        p.Color = lerp(g_ColorStart, g_ColorEnd, normAge);
    }

    float3 candidatePos = p.Position + p.Velocity * deltaTime;

    // -------------------------------------------------------------
    // Depth Buffer Collision Detection & Response
    // -------------------------------------------------------------
    if (depthCollision && deltaTime > 0.00001f)
    {
        float4 clip = mul(float4(candidatePos, 1.0f), g_ViewProj);
        if (clip.w > 0.01f)
        {
            float3 ndc = clip.xyz / clip.w;
            if (abs(ndc.x) <= 0.99f && abs(ndc.y) <= 0.99f && ndc.z >= 0.0f && ndc.z <= 1.0f)
            {
                float2 uv = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
                float sceneDepth = g_DepthTexture.SampleLevel(g_PointSampler, uv, 0).r;

                // Non-background geometry
                if (sceneDepth > 0.0001f && sceneDepth < 0.9999f)
                {
                    float3 sceneWorldPos = ReconstructWorld(uv, sceneDepth, g_InvViewProj);
                    float distParticle = distance(g_CameraPos.xyz, candidatePos);
                    float distScene = distance(g_CameraPos.xyz, sceneWorldPos);

                    // If particle penetrates behind the scene surface within tolerance
                    float depthDiff = distParticle - distScene;
                    if (depthDiff >= -0.05f && depthDiff <= thickness)
                    {
                        // Calculate surface normal from depth neighbors
                        float2 texel = g_ScreenParams.zw;
                        float dR = g_DepthTexture.SampleLevel(g_PointSampler, uv + float2(texel.x, 0.0f), 0).r;
                        float dU = g_DepthTexture.SampleLevel(g_PointSampler, uv + float2(0.0f, texel.y), 0).r;
                        float3 wR = ReconstructWorld(uv + float2(texel.x, 0.0f), dR, g_InvViewProj);
                        float3 wU = ReconstructWorld(uv + float2(0.0f, texel.y), dU, g_InvViewProj);

                        float3 normal = normalize(cross(wR - sceneWorldPos, wU - sceneWorldPos));
                        if (dot(normal, p.Velocity) > 0.0f)
                        {
                            normal = -normal;
                        }

                        if (particleType == 3) // Rain dies/splashes on collision
                        {
                            p.Age = p.Lifetime; // terminate raindrop
                            candidatePos = sceneWorldPos;
                            p.Velocity = float3(0.0f, 0.0f, 0.0f);
                        }
                        else if (bounce > 0.05f) // Bouncing particles (sparks, embers)
                        {
                            p.Velocity = reflect(p.Velocity, normal) * bounce * damping;
                            candidatePos = sceneWorldPos + normal * 0.03f; // bias above surface
                        }
                        else // Non-bouncing particles (smoke)
                        {
                            p.Velocity -= normal * dot(p.Velocity, normal);
                            candidatePos = sceneWorldPos + normal * 0.03f;
                        }
                    }
                }
            }
        }
    }

    p.Position = candidatePos;
    g_Particles[particleIdx] = p;
}
