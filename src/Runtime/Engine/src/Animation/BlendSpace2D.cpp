#define GLM_ENABLE_EXPERIMENTAL
#include "Engivix/Animation/BlendSpace2D.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Core/Log.h"
#include <glm/gtx/norm.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cmath>

namespace Engivix {

    int BlendSpace2D::AddSample(const glm::vec2& position, Ref<AnimationClip> clip, const std::string& path, float playbackRate) {
        BlendSample2D sample;
        sample.Position = position;
        sample.Animation = clip;
        sample.AnimationPath = path.empty() && clip ? clip->FilePath : path;
        sample.PlaybackRate = playbackRate;
        Samples.push_back(sample);
        return (int)Samples.size() - 1;
    }

    void BlendSpace2D::AddSampleWrapped(float directionAngle, float speed, Ref<AnimationClip> clip, const std::string& path, float playbackRate) {
        if (std::abs(directionAngle) >= 179.9f) {
            AddSample(glm::vec2(-180.0f, speed), clip, path, playbackRate);
            AddSample(glm::vec2(180.0f, speed), clip, path, playbackRate);
        } else {
            AddSample(glm::vec2(directionAngle, speed), clip, path, playbackRate);
        }
    }

    bool BlendSpace2D::RemoveSample(int index) {
        if (index >= 0 && index < (int)Samples.size()) {
            Samples.erase(Samples.begin() + index);
            AutoTriangulate();
            return true;
        }
        return false;
    }

    void BlendSpace2D::ClearSamples() {
        Samples.clear();
        Triangles.clear();
    }

    void BlendSpace2D::AddTriangle(int i0, int i1, int i2) {
        Triangles.push_back(BlendTriangle{ { i0, i1, i2 } });
    }

    void BlendSpace2D::ClearTriangles() {
        Triangles.clear();
    }

    namespace {
        struct Edge {
            int V0, V1;
            bool operator==(const Edge& other) const {
                return (V0 == other.V0 && V1 == other.V1) || (V0 == other.V1 && V1 == other.V0);
            }
        };

        struct Triangle2D {
            int V0, V1, V2;
            glm::vec2 P0, P1, P2;

            bool CircumcircleContains(const glm::vec2& pt) const {
                float d = 2.0f * (P0.x * (P1.y - P2.y) + P1.x * (P2.y - P0.y) + P2.x * (P0.y - P1.y));
                if (std::abs(d) < 1e-7f) return false;

                float uX = ((P0.x * P0.x + P0.y * P0.y) * (P1.y - P2.y) +
                            (P1.x * P1.x + P1.y * P1.y) * (P2.y - P0.y) +
                            (P2.x * P2.x + P2.y * P2.y) * (P0.y - P1.y)) / d;

                float uY = ((P0.x * P0.x + P0.y * P0.y) * (P2.x - P1.x) +
                            (P1.x * P1.x + P1.y * P1.y) * (P0.x - P2.x) +
                            (P2.x * P2.x + P2.y * P2.y) * (P1.x - P0.x)) / d;

                glm::vec2 center(uX, uY);
                float r2 = glm::distance2(P0, center);
                float dist2 = glm::distance2(pt, center);
                return dist2 <= (r2 + 1e-5f);
            }
        };
    }

    void BlendSpace2D::AutoTriangulate() {
        Triangles.clear();
        if (Samples.size() < 3) return;

        int numPoints = (int)Samples.size();
        float xSpan = std::max(0.001f, XMax - XMin);
        float ySpan = std::max(0.001f, YMax - YMin);

        // Normalize point coordinates to [0, 1] for scale-invariant Delaunay triangulation
        std::vector<glm::vec2> normPts(numPoints);
        for (int i = 0; i < numPoints; ++i) {
            normPts[i] = glm::vec2(
                (Samples[i].Position.x - XMin) / xSpan,
                (Samples[i].Position.y - YMin) / ySpan
            );
        }

        // Super-triangle enclosing the normalized unit square
        int idSuper0 = numPoints;
        int idSuper1 = numPoints + 1;
        int idSuper2 = numPoints + 2;

        std::vector<glm::vec2> allPts = normPts;
        allPts.push_back(glm::vec2(-10.0f, -10.0f));
        allPts.push_back(glm::vec2(10.0f, -10.0f));
        allPts.push_back(glm::vec2(0.5f, 20.0f));

        std::vector<Triangle2D> currentTriangles;
        currentTriangles.push_back(Triangle2D{
            idSuper0, idSuper1, idSuper2,
            allPts[idSuper0], allPts[idSuper1], allPts[idSuper2]
        });

        // Bowyer-Watson point insertion
        for (int i = 0; i < numPoints; ++i) {
            const glm::vec2& pt = allPts[i];
            std::vector<Triangle2D> badTriangles;
            std::vector<Edge> polygonEdges;

            for (const auto& tri : currentTriangles) {
                if (tri.CircumcircleContains(pt)) {
                    badTriangles.push_back(tri);
                    polygonEdges.push_back({ tri.V0, tri.V1 });
                    polygonEdges.push_back({ tri.V1, tri.V2 });
                    polygonEdges.push_back({ tri.V2, tri.V0 });
                }
            }

            // Remove bad triangles
            std::erase_if(currentTriangles, [&](const Triangle2D& t) {
                for (const auto& b : badTriangles) {
                    if (t.V0 == b.V0 && t.V1 == b.V1 && t.V2 == b.V2) return true;
                }
                return false;
            });

            // Keep only unique polygon boundary edges (edges not shared by 2 bad triangles)
            std::vector<Edge> uniqueEdges;
            for (size_t e1 = 0; e1 < polygonEdges.size(); ++e1) {
                bool shared = false;
                for (size_t e2 = 0; e2 < polygonEdges.size(); ++e2) {
                    if (e1 != e2 && polygonEdges[e1] == polygonEdges[e2]) {
                        shared = true;
                        break;
                    }
                }
                if (!shared) {
                    uniqueEdges.push_back(polygonEdges[e1]);
                }
            }

            // Re-triangulate the cavity
            for (const auto& edge : uniqueEdges) {
                currentTriangles.push_back(Triangle2D{
                    edge.V0, edge.V1, i,
                    allPts[edge.V0], allPts[edge.V1], pt
                });
            }
        }

        // Remove any triangle connected to super-triangle vertices
        for (const auto& tri : currentTriangles) {
            if (tri.V0 >= numPoints || tri.V1 >= numPoints || tri.V2 >= numPoints) {
                continue;
            }
            Triangles.push_back(BlendTriangle{ { tri.V0, tri.V1, tri.V2 } });
        }
    }

    std::vector<BlendWeightedSample> BlendSpace2D::EvaluateWeights(const glm::vec2& input) const {
        if (Samples.empty()) return {};
        if (Samples.size() == 1) return { { 0, 1.0f } };

        glm::vec2 P = input;
        if (!std::isfinite(P.x)) P.x = XMin;
        if (!std::isfinite(P.y)) P.y = YMin;

        // Angle wrapping on Direction axis (O(1) via std::fmod)
        if (XWrap && (XMax - XMin) > 0.001f) {
            const float range = XMax - XMin;
            P.x = XMin + std::fmod(P.x - XMin, range);
            if (P.x < XMin) P.x += range;
        }
        const float yLo = std::min(YMin, YMax);
        const float yHi = std::max(YMin, YMax);
        P.y = std::clamp(P.y, yLo, yHi);

        // 2-sample line interpolation
        if (Samples.size() == 2) {
            glm::vec2 line = Samples[1].Position - Samples[0].Position;
            float len2 = glm::length2(line);
            float t = (len2 > 1e-6f) ? std::clamp(glm::dot(P - Samples[0].Position, line) / len2, 0.0f, 1.0f) : 0.0f;
            std::vector<BlendWeightedSample> result;
            if (1.0f - t > 0.0001f) result.push_back({ 0, 1.0f - t });
            if (t > 0.0001f) result.push_back({ 1, t });
            return result;
        }

        // Auto-triangulate if empty and >= 3 samples
        if (Triangles.empty() && Samples.size() >= 3) {
            const_cast<BlendSpace2D*>(this)->AutoTriangulate();
        }

        // Test triangles using Barycentric coordinates
        for (const auto& tri : Triangles) {
            if (tri.Indices[0] < 0 || tri.Indices[0] >= (int)Samples.size() ||
                tri.Indices[1] < 0 || tri.Indices[1] >= (int)Samples.size() ||
                tri.Indices[2] < 0 || tri.Indices[2] >= (int)Samples.size()) {
                continue;
            }

            const glm::vec2& a = Samples[tri.Indices[0]].Position;
            const glm::vec2& b = Samples[tri.Indices[1]].Position;
            const glm::vec2& c = Samples[tri.Indices[2]].Position;

            glm::vec2 v0 = b - a;
            glm::vec2 v1 = c - a;
            glm::vec2 v2 = P - a;

            float d00 = glm::dot(v0, v0);
            float d01 = glm::dot(v0, v1);
            float d11 = glm::dot(v1, v1);
            float d20 = glm::dot(v2, v0);
            float d21 = glm::dot(v2, v1);

            float denom = d00 * d11 - d01 * d01;
            if (std::abs(denom) > 1e-6f) {
                float v = (d11 * d20 - d01 * d21) / denom;
                float w = (d00 * d21 - d01 * d20) / denom;
                float u = 1.0f - v - w;

                if (u >= -0.001f && v >= -0.001f && w >= -0.001f) {
                    u = std::max(0.0f, u);
                    v = std::max(0.0f, v);
                    w = std::max(0.0f, w);
                    float sum = u + v + w;
                    if (sum > 0.0001f) {
                        u /= sum; v /= sum; w /= sum;
                        std::vector<BlendWeightedSample> result;
                        if (u > 0.0001f) result.push_back({ tri.Indices[0], u });
                        if (v > 0.0001f) result.push_back({ tri.Indices[1], v });
                        if (w > 0.0001f) result.push_back({ tri.Indices[2], w });
                        return result;
                    }
                }
            }
        }

        // Fallback: Inverse Distance Weighting (IDW) to closest samples
        struct SampleDist {
            int Index;
            float Dist;
        };
        std::vector<SampleDist> distances;
        distances.reserve(Samples.size());

        for (int i = 0; i < (int)Samples.size(); ++i) {
            float dist = glm::distance(P, Samples[i].Position);
            if (dist < 1e-4f) {
                return { { i, 1.0f } };
            }
            distances.push_back({ i, dist });
        }

        std::sort(distances.begin(), distances.end(), [](const SampleDist& a, const SampleDist& b) {
            return a.Dist < b.Dist;
        });

        int k = std::min((int)distances.size(), 3);
        float totalWeight = 0.0f;
        std::vector<BlendWeightedSample> idwResult;
        for (int i = 0; i < k; ++i) {
            float w = 1.0f / (distances[i].Dist * distances[i].Dist);
            totalWeight += w;
            idwResult.push_back({ distances[i].Index, w });
        }

        if (totalWeight > 0.0001f) {
            for (auto& item : idwResult) {
                item.Weight /= totalWeight;
            }
        }

        return idwResult;
    }

    bool BlendSpace2D::SaveToFile(const std::string& filepath) const {
        try {
            nlohmann::json j;
            j["Type"] = "BlendSpace2D";
            j["Name"] = Name;

            j["XAxis"] = {
                { "Name", XAxisName },
                { "Min", XMin },
                { "Max", XMax },
                { "Wrap", XWrap }
            };

            j["YAxis"] = {
                { "Name", YAxisName },
                { "Min", YMin },
                { "Max", YMax }
            };

            nlohmann::json samplesArr = nlohmann::json::array();
            for (const auto& sample : Samples) {
                nlohmann::json s;
                s["X"] = sample.Position.x;
                s["Y"] = sample.Position.y;
                s["AnimationPath"] = sample.AnimationPath;
                s["PlaybackRate"] = sample.PlaybackRate;
                samplesArr.push_back(s);
            }
            j["Samples"] = samplesArr;

            nlohmann::json triArr = nlohmann::json::array();
            for (const auto& tri : Triangles) {
                triArr.push_back({ tri.Indices[0], tri.Indices[1], tri.Indices[2] });
            }
            j["Triangles"] = triArr;

            std::ofstream f(filepath);
            if (!f.is_open()) return false;
            f << j.dump(4);
            return true;
        } catch (...) {
            return false;
        }
    }

    bool BlendSpace2D::LoadFromFile(const std::string& filepath, Ref<Skeleton> skeleton) {
        try {
            std::ifstream f(filepath);
            if (!f.is_open()) return false;
            nlohmann::json j;
            f >> j;

            FilePath = filepath;
            Name = j.value("Name", std::filesystem::path(filepath).stem().string());

            if (j.contains("XAxis")) {
                const auto& x = j["XAxis"];
                XAxisName = x.value("Name", "Direction");
                XMin = x.value("Min", -180.0f);
                XMax = x.value("Max", 180.0f);
                XWrap = x.value("Wrap", true);
            }

            if (j.contains("YAxis")) {
                const auto& y = j["YAxis"];
                YAxisName = y.value("Name", "Speed");
                YMin = y.value("Min", 0.0f);
                YMax = y.value("Max", 10.0f);
            }

            Samples.clear();
            if (j.contains("Samples") && j["Samples"].is_array()) {
                for (const auto& s : j["Samples"]) {
                    float x = s.value("X", 0.0f);
                    float y = s.value("Y", 0.0f);
                    std::string animPath = s.value("AnimationPath", "");
                    float rate = s.value("PlaybackRate", 1.0f);

                    Ref<AnimationClip> clip = nullptr;
                    if (!animPath.empty() && std::filesystem::exists(animPath)) {
                        clip = AnimationClip::LoadFromFile(animPath, skeleton);
                    }
                    AddSample(glm::vec2(x, y), clip, animPath, rate);
                }
            }

            Triangles.clear();
            if (j.contains("Triangles") && j["Triangles"].is_array() && !j["Triangles"].empty()) {
                for (const auto& t : j["Triangles"]) {
                    if (t.is_array() && t.size() == 3) {
                        AddTriangle(t[0].get<int>(), t[1].get<int>(), t[2].get<int>());
                    }
                }
            } else if (Samples.size() >= 3) {
                AutoTriangulate();
            }

            return true;
        } catch (...) {
            return false;
        }
    }

    Ref<BlendSpace2D> BlendSpace2D::CreateFromFile(const std::string& filepath, Ref<Skeleton> skeleton) {
        auto bs = CreateRef<BlendSpace2D>();
        if (bs->LoadFromFile(filepath, skeleton)) {
            return bs;
        }
        return nullptr;
    }

} // namespace Engivix
