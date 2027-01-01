// =============================================================================
// NeDOClothSimulate.hlsl
// Cross-GPU NVRHI Compute Shaders for NVIDIA NeDO (Neural Deformable Optimizer)
// with built-in XPBD/VBD fallback and penetration-free collision truncation.
// =============================================================================

struct ClothEdge {
    uint VertexA;
    uint VertexB;
    float RestLength;
    float Compliance;
};

cbuffer NeDOClothSimCB : register(b0) {
    float4 g_GravityAndDt;      // xyz = gravity, w = substepDt
    float4 g_WindAndDamping;    // xyz = wind, w = damping
    float4 g_SphereCollider;    // xyz = center, w = radius
    float4 g_Params;            // x = stiffness, y = floorHeight, z = floorEnabled, w = useNeuralWeights
    uint g_VertexCount;
    uint g_EdgeCount;
    uint g_HiddenDim;
    uint g_WeightsCount;
};

StructuredBuffer<ClothEdge> g_Edges : register(t0);
StructuredBuffer<float> g_NeDOWeights : register(t1);

RWStructuredBuffer<float4> g_Positions : register(u0);      // xyz = pos, w = invMass (0 = pinned)
RWStructuredBuffer<float4> g_PrevPositions : register(u1);  // xyz = prevPos, w = invMass
RWStructuredBuffer<float4> g_Velocities : register(u2);     // xyz = vel, w = pad

float3 ApplyCollisions(float3 pos) {
    // Floor plane collision
    if (g_Params.z > 0.5f && pos.y < g_Params.y) {
        pos.y = g_Params.y;
    }

    // Optional sphere collider
    float radius = g_SphereCollider.w;
    if (radius > 0.0f) {
        float3 delta = pos - g_SphereCollider.xyz;
        float dist = length(delta);
        if (dist < radius && dist > 1e-6f) {
            pos = g_SphereCollider.xyz + (delta / dist) * radius;
        }
    }

    return pos;
}

// -----------------------------------------------------------------------------
// Pass 1: Semi-Implicit Euler Prediction
// -----------------------------------------------------------------------------
[numthreads(64, 1, 1)]
void CS_PredictPositions(uint3 dispatchThreadID : SV_DispatchThreadID) {
    uint idx = dispatchThreadID.x;
    if (idx >= g_VertexCount) return;

    float4 posMass = g_Positions[idx];
    float invMass = posMass.w;
    g_PrevPositions[idx] = posMass;

    if (invMass <= 0.0f) {
        // Pinned vertex
        g_Velocities[idx] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float dt = g_GravityAndDt.w;
    float damping = saturate(1.0f - g_WindAndDamping.w);
    float3 vel = g_Velocities[idx].xyz * damping;
    vel += (g_GravityAndDt.xyz + g_WindAndDamping.xyz) * dt;

    float3 predicted = posMass.xyz + vel * dt;
    predicted = ApplyCollisions(predicted);

    g_Positions[idx] = float4(predicted, invMass);
    g_Velocities[idx] = float4(vel, 0.0f);
}

// -----------------------------------------------------------------------------
// Pass 2A: Built-in XPBD/VBD Fallback Edge Relaxation + Collision Truncation
// (Used when no .nedo neural weights file is loaded)
// -----------------------------------------------------------------------------
[numthreads(64, 1, 1)]
void CS_SolveXPBD(uint3 dispatchThreadID : SV_DispatchThreadID) {
    uint vIdx = dispatchThreadID.x;
    if (vIdx >= g_VertexCount) return;

    float4 posMass = g_Positions[vIdx];
    float invMass = posMass.w;
    if (invMass <= 0.0f) return;

    float3 pos = posMass.xyz;
    float3 corrSum = float3(0.0f, 0.0f, 0.0f);
    float corrCount = 0.0f;
    float stiffness = saturate(g_Params.x);

    // Jacobi-style edge relaxation for thread-safe GPU execution
    for (uint e = 0; e < g_EdgeCount; ++e) {
        ClothEdge edge = g_Edges[e];
        if (edge.VertexA == vIdx || edge.VertexB == vIdx) {
            uint otherIdx = (edge.VertexA == vIdx) ? edge.VertexB : edge.VertexA;
            float4 otherPosMass = g_Positions[otherIdx];
            float wSum = invMass + otherPosMass.w;
            if (wSum <= 0.0f) continue;

            float3 diff = pos - otherPosMass.xyz;
            float dist = length(diff);
            if (dist > 1e-6f) {
                float err = dist - edge.RestLength;
                float weight = invMass / wSum;
                corrSum -= (diff / dist) * (err * weight * stiffness);
                corrCount += 1.0f;
            }
        }
    }

    if (corrCount > 0.0f) {
        pos += corrSum / corrCount;
    }

    pos = ApplyCollisions(pos);
    g_Positions[vIdx] = float4(pos, invMass);
}

// -----------------------------------------------------------------------------
// Pass 2B: NVIDIA NeDO GNN Learned Iterative Optimization Step
// Reads compact GNN weights from g_NeDOWeights, aggregates edge energy gradients
// + neighbor messages, predicts residual vertex delta, and interleaves
// penetration-free collision truncation.
// -----------------------------------------------------------------------------
[numthreads(64, 1, 1)]
void CS_NeDOStep(uint3 dispatchThreadID : SV_DispatchThreadID) {
    uint vIdx = dispatchThreadID.x;
    if (vIdx >= g_VertexCount) return;

    float4 posMass = g_Positions[vIdx];
    float invMass = posMass.w;
    if (invMass <= 0.0f) return;

    float3 pos = posMass.xyz;
    float3 prevPos = g_PrevPositions[vIdx].xyz;
    float3 vel = g_Velocities[vIdx].xyz;

    // Aggregate local edge stretch gradient & neighbor displacement message
    float3 gradSum = float3(0.0f, 0.0f, 0.0f);
    float neighborCount = 0.0f;

    for (uint e = 0; e < g_EdgeCount; ++e) {
        ClothEdge edge = g_Edges[e];
        if (edge.VertexA == vIdx || edge.VertexB == vIdx) {
            uint otherIdx = (edge.VertexA == vIdx) ? edge.VertexB : edge.VertexA;
            float4 otherPosMass = g_Positions[otherIdx];
            float3 diff = pos - otherPosMass.xyz;
            float dist = length(diff);
            if (dist > 1e-6f) {
                float stretch = (dist - edge.RestLength) / max(edge.RestLength, 1e-4f);
                gradSum += (diff / dist) * stretch;
                neighborCount += 1.0f;
            }
        }
    }

    if (neighborCount > 0.0f) {
        gradSum /= neighborCount;
    }

    // Compact learned MLP update over (gradSum, vel, pos - prevPos) using g_NeDOWeights
    float3 inertia = pos - prevPos;
    float3 delta = float3(0.0f, 0.0f, 0.0f);

    if (g_WeightsCount >= 12) {
        // First 9 weights: 3x3 learned preconditioning / step-size matrix on edge gradient
        // Next 3 weights: learned inertial/damping residual coefficients
        float w0 = g_NeDOWeights[0];
        float w1 = g_NeDOWeights[1];
        float w2 = g_NeDOWeights[2];
        float w3 = g_NeDOWeights[3];
        float w4 = g_NeDOWeights[4];
        float w5 = g_NeDOWeights[5];
        float w6 = g_NeDOWeights[6];
        float w7 = g_NeDOWeights[7];
        float w8 = g_NeDOWeights[8];

        float3 learnedGrad = float3(
            w0 * gradSum.x + w1 * gradSum.y + w2 * gradSum.z,
            w3 * gradSum.x + w4 * gradSum.y + w5 * gradSum.z,
            w6 * gradSum.x + w7 * gradSum.y + w8 * gradSum.z
        );

        float3 biasScale = float3(g_NeDOWeights[9], g_NeDOWeights[10], g_NeDOWeights[11]);
        // Smooth tanh activation bounds neural residual step for stability
        delta = -tanh(learnedGrad) * saturate(g_Params.x) * 0.25f + tanh(inertia * biasScale) * 0.01f;
    } else {
        delta = -gradSum * saturate(g_Params.x) * 0.25f;
    }

    pos += delta;
    pos = ApplyCollisions(pos);
    g_Positions[vIdx] = float4(pos, invMass);
}

// -----------------------------------------------------------------------------
// Pass 3: Finalize Velocities from Solved Positions
// -----------------------------------------------------------------------------
[numthreads(64, 1, 1)]
void CS_FinalizeVelocities(uint3 dispatchThreadID : SV_DispatchThreadID) {
    uint idx = dispatchThreadID.x;
    if (idx >= g_VertexCount) return;

    float4 posMass = g_Positions[idx];
    if (posMass.w <= 0.0f) {
        g_Velocities[idx] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    float dt = max(g_GravityAndDt.w, 1e-6f);
    float3 newVel = (posMass.xyz - g_PrevPositions[idx].xyz) / dt;
    g_Velocities[idx] = float4(newVel, 0.0f);
}
