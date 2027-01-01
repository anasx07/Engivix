#pragma once

#include "Engivix/Renderer/Mesh.h"
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

namespace Engivix {

    struct RoadControlPoint {
        glm::vec3 Position{ 0.0f };
        float BankDeg = 0.0f; // Positive = bank inward/right around forward axis
    };

    struct RoadSplineParams {
        std::vector<RoadControlPoint> ControlPoints;
        bool Closed = true;
        int Segments = 180;
        float RoadWidth = 18.0f;
        float CurbWidth = 0.9f;
        float CurbHeight = 0.14f;
        float BarrierHeight = 1.25f;
        float BarrierThickness = 0.65f;
        float RoadUVLengthScale = 12.0f;
        float CurbUVLengthScale = 4.0f;
        float BarrierUVLengthScale = 8.0f;
        bool IncludeCurbs = true;
        bool IncludeBarriers = true;
    };

    struct RoadSplineSample {
        glm::vec3 Position{ 0.0f };
        glm::vec3 Forward{ 0.0f, 0.0f, 1.0f };
        glm::vec3 Right{ 1.0f, 0.0f, 0.0f };
        glm::vec3 Up{ 0.0f, 1.0f, 0.0f };
        float ArcLength = 0.0f;
    };

    struct GeneratedRoadMesh {
        std::vector<Vertex> Vertices;
        std::vector<uint32_t> Indices;
        std::vector<Submesh> Submeshes;
        std::vector<RoadSplineSample> Samples;
        float TotalLength = 0.0f;
    };

    class RoadSplineGenerator {
    public:
        static RoadSplineParams MakeNightCityCircuitPreset() {
            RoadSplineParams p;
            p.Closed = true;
            p.Segments = 200;
            p.RoadWidth = 20.0f;
            p.CurbWidth = 1.0f;
            p.CurbHeight = 0.14f;
            p.BarrierHeight = 1.35f;
            p.BarrierThickness = 0.7f;
            // Smooth oval/sweeping street circuit starting at (0,0,0) heading +Z
            p.ControlPoints = {
                { {   0.0f, 0.0f,   0.0f },  0.0f }, // Start/Finish straight
                { {   0.0f, 0.0f,  75.0f },  0.0f }, // Mid main straight
                { {  18.0f, 0.0f, 138.0f }, -7.0f }, // Turn 1 entry (banked right)
                { {  70.0f, 0.0f, 162.0f }, -10.0f }, // North sweeping apex
                { { 122.0f, 0.0f, 138.0f }, -7.0f }, // Turn 2 exit
                { { 140.0f, 0.0f,  75.0f },  0.0f }, // Back straight (tunnel)
                { { 140.0f, 0.0f,   0.0f },  0.0f }, // Back straight end
                { { 122.0f, 0.0f, -62.0f }, -7.0f }, // Turn 3 entry
                { {  70.0f, 0.0f, -86.0f }, -10.0f }, // South sweeping apex
                { {  18.0f, 0.0f, -62.0f }, -7.0f }, // Turn 4 exit -> back to (0,0,0)
            };
            return p;
        }

        static GeneratedRoadMesh Generate(const RoadSplineParams& params) {
            GeneratedRoadMesh out;
            const int nPts = static_cast<int>(params.ControlPoints.size());
            if (nPts < (params.Closed ? 3 : 2)) return out;

            const int segments = std::max(8, params.Segments);
            const int sampleCount = params.Closed ? (segments + 1) : (segments + 1);
            out.Samples.reserve(sampleCount);

            auto getPt = [&](int idx) -> const RoadControlPoint& {
                if (params.Closed) {
                    int w = ((idx % nPts) + nPts) % nPts;
                    return params.ControlPoints[w];
                }
                return params.ControlPoints[std::clamp(idx, 0, nPts - 1)];
            };

            auto catmull = [](const glm::vec3& p0, const glm::vec3& p1, const glm::vec3& p2, const glm::vec3& p3, float t) -> glm::vec3 {
                const float t2 = t * t;
                const float t3 = t2 * t;
                return 0.5f * ((2.0f * p1) +
                    (-p0 + p2) * t +
                    (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                    (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
            };
            auto catmullF = [](float p0, float p1, float p2, float p3, float t) -> float {
                const float t2 = t * t;
                const float t3 = t2 * t;
                return 0.5f * ((2.0f * p1) +
                    (-p0 + p2) * t +
                    (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
                    (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
            };

            const float span = static_cast<float>(params.Closed ? nPts : (nPts - 1));
            std::vector<float> banks(sampleCount, 0.0f);
            float accumLen = 0.0f;

            for (int i = 0; i < sampleCount; ++i) {
                float u = (static_cast<float>(i) / static_cast<float>(segments)) * span;
                if (params.Closed && i == segments) u = 0.0f;
                int seg = static_cast<int>(std::floor(u));
                float t = u - static_cast<float>(seg);
                const auto& p0 = getPt(seg - 1);
                const auto& p1 = getPt(seg);
                const auto& p2 = getPt(seg + 1);
                const auto& p3 = getPt(seg + 2);

                RoadSplineSample s;
                s.Position = catmull(p0.Position, p1.Position, p2.Position, p3.Position, t);
                banks[i] = catmullF(p0.BankDeg, p1.BankDeg, p2.BankDeg, p3.BankDeg, t);
                if (i > 0) {
                    accumLen += glm::length(s.Position - out.Samples.back().Position);
                }
                s.ArcLength = accumLen;
                out.Samples.push_back(s);
            }
            out.TotalLength = accumLen;

            // Compute orthonormal banked frames
            const glm::vec3 worldUp(0.0f, 1.0f, 0.0f);
            for (int i = 0; i < sampleCount; ++i) {
                int iPrev = (i == 0) ? (params.Closed ? segments - 1 : 0) : (i - 1);
                int iNext = (i == segments) ? (params.Closed ? 1 : segments) : (i + 1);
                glm::vec3 fwd = out.Samples[iNext].Position - out.Samples[iPrev].Position;
                if (glm::length(fwd) < 1e-5f) fwd = glm::vec3(0.0f, 0.0f, 1.0f);
                fwd = glm::normalize(fwd);

                glm::vec3 right = glm::cross(worldUp, fwd);
                if (glm::length(right) < 1e-5f) right = glm::vec3(1.0f, 0.0f, 0.0f);
                right = glm::normalize(right);
                glm::vec3 up = glm::normalize(glm::cross(fwd, right));

                // Apply banking roll around forward tangent
                const float bankRad = glm::radians(banks[i]);
                const float c = std::cos(bankRad);
                const float sn = std::sin(bankRad);
                glm::vec3 bankedRight = right * c + up * sn;
                glm::vec3 bankedUp = -right * sn + up * c;

                out.Samples[i].Forward = fwd;
                out.Samples[i].Right = glm::normalize(bankedRight);
                out.Samples[i].Up = glm::normalize(bankedUp);
            }

            const float halfW = params.RoadWidth * 0.5f;

            auto makeVertex = [](const glm::vec3& pos, const glm::vec3& nrm, const glm::vec2& uv, const glm::vec3& tan, const glm::vec3& bitan) -> Vertex {
                Vertex v{};
                v.Position = pos;
                v.Normal = glm::normalize(nrm);
                v.TexCoord = uv;
                v.Tangent = glm::normalize(tan);
                v.Bitangent = glm::normalize(bitan);
                return v;
            };

            auto appendSubmeshBounds = [&](Submesh& sm, uint32_t vStart, uint32_t vEnd) {
                glm::vec3 mn(std::numeric_limits<float>::max());
                glm::vec3 mx(std::numeric_limits<float>::lowest());
                for (uint32_t i = vStart; i < vEnd; ++i) {
                    mn = glm::min(mn, out.Vertices[i].Position);
                    mx = glm::max(mx, out.Vertices[i].Position);
                }
                sm.Bounds.Min = mn;
                sm.Bounds.Max = mx;
                sm.Bounds.Center = 0.5f * (mn + mx);
                sm.Bounds.Radius = 0.5f * glm::length(mx - mn);
            };

            auto pushStrip = [&](const std::vector<glm::vec3>& leftPts,
                                 const std::vector<glm::vec3>& rightPts,
                                 const std::vector<glm::vec3>& normals,
                                 float uvLenScale,
                                 bool flipWinding) {
                const uint32_t vStart = static_cast<uint32_t>(out.Vertices.size());
                for (int i = 0; i < sampleCount; ++i) {
                    const float vCoord = out.Samples[i].ArcLength / std::max(uvLenScale, 0.5f);
                    const glm::vec3& tan = out.Samples[i].Right;
                    const glm::vec3& bitan = out.Samples[i].Forward;
                    out.Vertices.push_back(makeVertex(leftPts[i], normals[i], { 0.0f, vCoord }, tan, bitan));
                    out.Vertices.push_back(makeVertex(rightPts[i], normals[i], { 1.0f, vCoord }, tan, bitan));
                }
                for (int i = 0; i < segments; ++i) {
                    const uint32_t a = vStart + static_cast<uint32_t>(i * 2);
                    const uint32_t b = a + 1;
                    const uint32_t c = a + 2;
                    const uint32_t d = a + 3;
                    if (!flipWinding) {
                        out.Indices.push_back(a); out.Indices.push_back(c); out.Indices.push_back(b);
                        out.Indices.push_back(b); out.Indices.push_back(c); out.Indices.push_back(d);
                    } else {
                        out.Indices.push_back(a); out.Indices.push_back(b); out.Indices.push_back(c);
                        out.Indices.push_back(b); out.Indices.push_back(d); out.Indices.push_back(c);
                    }
                }
            };

            // ── Submesh 0: Road Asphalt Surface ──────────────────────────
            {
                Submesh sm;
                sm.BaseVertex = 0;
                sm.BaseIndex = static_cast<uint32_t>(out.Indices.size());
                sm.MaterialIndex = 0;
                sm.Name = "Road_Asphalt";
                const uint32_t vStart = static_cast<uint32_t>(out.Vertices.size());

                std::vector<glm::vec3> lPts(sampleCount), rPts(sampleCount), nrms(sampleCount);
                for (int i = 0; i < sampleCount; ++i) {
                    const auto& s = out.Samples[i];
                    lPts[i] = s.Position - s.Right * halfW;
                    rPts[i] = s.Position + s.Right * halfW;
                    nrms[i] = s.Up;
                }
                pushStrip(lPts, rPts, nrms, params.RoadUVLengthScale, false);

                sm.IndexCount = static_cast<uint32_t>(out.Indices.size()) - sm.BaseIndex;
                appendSubmeshBounds(sm, vStart, static_cast<uint32_t>(out.Vertices.size()));
                out.Submeshes.push_back(sm);
            }

            // ── Submesh 1: Curbing / Rumble Strips ───────────────────────
            if (params.IncludeCurbs && params.CurbWidth > 0.05f) {
                Submesh sm;
                sm.BaseVertex = 0;
                sm.BaseIndex = static_cast<uint32_t>(out.Indices.size());
                sm.MaterialIndex = 1;
                sm.Name = "Road_Curbs";
                const uint32_t vStart = static_cast<uint32_t>(out.Vertices.size());

                std::vector<glm::vec3> ll(sampleCount), lr(sampleCount), ln(sampleCount);
                std::vector<glm::vec3> rl(sampleCount), rr(sampleCount), rn(sampleCount);
                for (int i = 0; i < sampleCount; ++i) {
                    const auto& s = out.Samples[i];
                    ll[i] = s.Position - s.Right * (halfW + params.CurbWidth) + s.Up * params.CurbHeight;
                    lr[i] = s.Position - s.Right * halfW;
                    ln[i] = glm::normalize(s.Up + s.Right * 0.25f);

                    rl[i] = s.Position + s.Right * halfW;
                    rr[i] = s.Position + s.Right * (halfW + params.CurbWidth) + s.Up * params.CurbHeight;
                    rn[i] = glm::normalize(s.Up - s.Right * 0.25f);
                }
                pushStrip(ll, lr, ln, params.CurbUVLengthScale, false);
                pushStrip(rl, rr, rn, params.CurbUVLengthScale, false);

                sm.IndexCount = static_cast<uint32_t>(out.Indices.size()) - sm.BaseIndex;
                appendSubmeshBounds(sm, vStart, static_cast<uint32_t>(out.Vertices.size()));
                out.Submeshes.push_back(sm);
            }

            // ── Submesh 2: Continuous Curved Concrete Barriers ───────────
            if (params.IncludeBarriers && params.BarrierHeight > 0.1f) {
                Submesh sm;
                sm.BaseVertex = 0;
                sm.BaseIndex = static_cast<uint32_t>(out.Indices.size());
                sm.MaterialIndex = 2;
                sm.Name = "Road_Barriers";
                const uint32_t vStart = static_cast<uint32_t>(out.Vertices.size());

                const float edge = halfW + (params.IncludeCurbs ? params.CurbWidth : 0.0f);
                const float baseY = params.IncludeCurbs ? params.CurbHeight : 0.0f;
                const float topY = baseY + params.BarrierHeight;
                const float thick = params.BarrierThickness;

                std::vector<glm::vec3> lInB(sampleCount), lInT(sampleCount), lOutB(sampleCount), lOutT(sampleCount), lNIn(sampleCount), lNOut(sampleCount), lNTop(sampleCount);
                std::vector<glm::vec3> rInB(sampleCount), rInT(sampleCount), rOutB(sampleCount), rOutT(sampleCount), rNIn(sampleCount), rNOut(sampleCount), rNTop(sampleCount);
                for (int i = 0; i < sampleCount; ++i) {
                    const auto& s = out.Samples[i];
                    lInB[i]  = s.Position - s.Right * edge + s.Up * baseY;
                    lInT[i]  = s.Position - s.Right * edge + s.Up * topY;
                    lOutB[i] = s.Position - s.Right * (edge + thick) + s.Up * baseY;
                    lOutT[i] = s.Position - s.Right * (edge + thick) + s.Up * topY;
                    lNIn[i]  = s.Right;
                    lNOut[i] = -s.Right;
                    lNTop[i] = s.Up;

                    rInB[i]  = s.Position + s.Right * edge + s.Up * baseY;
                    rInT[i]  = s.Position + s.Right * edge + s.Up * topY;
                    rOutB[i] = s.Position + s.Right * (edge + thick) + s.Up * baseY;
                    rOutT[i] = s.Position + s.Right * (edge + thick) + s.Up * topY;
                    rNIn[i]  = -s.Right;
                    rNOut[i] = s.Right;
                    rNTop[i] = s.Up;
                }
                // Left wall (inner face, top cap, outer face)
                pushStrip(lInB, lInT, lNIn, params.BarrierUVLengthScale, true);
                pushStrip(lOutT, lInT, lNTop, params.BarrierUVLengthScale, false);
                pushStrip(lOutT, lOutB, lNOut, params.BarrierUVLengthScale, true);
                // Right wall (inner face, top cap, outer face)
                pushStrip(rInT, rInB, rNIn, params.BarrierUVLengthScale, true);
                pushStrip(rInT, rOutT, rNTop, params.BarrierUVLengthScale, false);
                pushStrip(rOutB, rOutT, rNOut, params.BarrierUVLengthScale, true);

                sm.IndexCount = static_cast<uint32_t>(out.Indices.size()) - sm.BaseIndex;
                appendSubmeshBounds(sm, vStart, static_cast<uint32_t>(out.Vertices.size()));
                out.Submeshes.push_back(sm);
            }

            return out;
        }
    };

}
