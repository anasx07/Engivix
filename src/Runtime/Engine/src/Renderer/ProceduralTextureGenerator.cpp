#include "Engivix/Renderer/ProceduralTextureGenerator.h"
#include "Engivix/Core/Log.h"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <thread>

namespace Engivix {

    namespace {
        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kTwoPi = 6.28318530717958647692f;

        inline float Clamp01(float v) { return std::clamp(v, 0.0f, 1.0f); }
        inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
        inline glm::vec3 Lerp3(const glm::vec3& a, const glm::vec3& b, float t) { return a + (b - a) * t; }
        inline float Smoothstep(float e0, float e1, float x) {
            float denom = e1 - e0;
            if (std::abs(denom) < 1e-6f) return (x >= e1) ? 1.0f : 0.0f;
            float t = Clamp01((x - e0) / denom);
            return t * t * (3.0f - 2.0f * t);
        }
        inline uint8_t ToByte(float v) {
            int i = static_cast<int>(std::lround(Clamp01(v) * 255.0f));
            return static_cast<uint8_t>(std::clamp(i, 0, 255));
        }

        // Fast deterministic periodic integer hash in [0, 1)
        inline uint32_t HashU32(int x, int y, uint32_t seed, int period) {
            int px = ((x % period) + period) % period;
            int py = ((y % period) + period) % period;
            uint32_t h = static_cast<uint32_t>(px) * 374761393u
                       ^ static_cast<uint32_t>(py) * 668265263u
                       ^ (seed * 2246822519u);
            h = (h ^ (h >> 13)) * 1274126177u;
            return h ^ (h >> 16);
        }

        inline float Hash01(int x, int y, uint32_t seed, int period) {
            return static_cast<float>(HashU32(x, y, seed, period) & 0x00FFFFFFu) / 16777216.0f;
        }

        inline float ValueNoisePeriodic(float u, float v, int period, uint32_t seed) {
            float x = u * static_cast<float>(period);
            float y = v * static_cast<float>(period);
            int ix = static_cast<int>(std::floor(x));
            int iy = static_cast<int>(std::floor(y));
            float fx = x - static_cast<float>(ix);
            float fy = y - static_cast<float>(iy);
            // Quintic Hermite interpolation for C2 smooth normal derivatives
            float ux = fx * fx * fx * (fx * (fx * 6.0f - 15.0f) + 10.0f);
            float uy = fy * fy * fy * (fy * (fy * 6.0f - 15.0f) + 10.0f);

            float a = Hash01(ix,     iy,     seed, period);
            float b = Hash01(ix + 1, iy,     seed, period);
            float c = Hash01(ix,     iy + 1, seed, period);
            float d = Hash01(ix + 1, iy + 1, seed, period);
            return Lerp(Lerp(a, b, ux), Lerp(c, d, ux), uy);
        }

        inline float FbmPeriodic(float u, float v, int basePeriod, int octaves, uint32_t seed, float gain = 0.5f) {
            float sum = 0.0f, amp = 0.5f, norm = 0.0f;
            int p = std::max(1, basePeriod);
            for (int i = 0; i < octaves; ++i) {
                sum += amp * ValueNoisePeriodic(u, v, p, seed + static_cast<uint32_t>(i) * 97u);
                norm += amp;
                amp *= gain;
                p *= 2;
            }
            return sum / std::max(norm, 1e-6f);
        }

        inline float RidgedFbmPeriodic(float u, float v, int basePeriod, int octaves, uint32_t seed) {
            float sum = 0.0f, amp = 0.5f, norm = 0.0f;
            int p = std::max(1, basePeriod);
            for (int i = 0; i < octaves; ++i) {
                float n = ValueNoisePeriodic(u, v, p, seed + static_cast<uint32_t>(i) * 131u);
                float r = 1.0f - std::abs(n * 2.0f - 1.0f);
                sum += amp * (r * r);
                norm += amp;
                amp *= 0.5f;
                p *= 2;
            }
            return sum / std::max(norm, 1e-6f);
        }

        struct VoronoiResult {
            float F1 = 1.0f;       // Distance to closest cell center
            float F2 = 1.0f;       // Distance to second closest
            float Edge = 0.0f;     // F2 - F1 (0 at cell border, >0 inside)
            float CellHash = 0.0f; // Stable per-cell value in [0, 1)
        };

        inline VoronoiResult VoronoiPeriodic(float u, float v, int cells, uint32_t seed, float jitter = 0.85f) {
            float x = u * static_cast<float>(cells);
            float y = v * static_cast<float>(cells);
            int ix = static_cast<int>(std::floor(x));
            int iy = static_cast<int>(std::floor(y));
            float fx = x - static_cast<float>(ix);
            float fy = y - static_cast<float>(iy);

            float minD1 = 8.0f, minD2 = 8.0f;
            float bestHash = 0.0f;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    int cx = ix + dx;
                    int cy = iy + dy;
                    float rx = 0.5f + (Hash01(cx, cy, seed + 17u, cells) - 0.5f) * jitter;
                    float ry = 0.5f + (Hash01(cx, cy, seed + 53u, cells) - 0.5f) * jitter;
                    float ddx = static_cast<float>(dx) + rx - fx;
                    float ddy = static_cast<float>(dy) + ry - fy;
                    float dist = std::sqrt(ddx * ddx + ddy * ddy);
                    if (dist < minD1) {
                        minD2 = minD1;
                        minD1 = dist;
                        bestHash = Hash01(cx, cy, seed + 199u, cells);
                    } else if (dist < minD2) {
                        minD2 = dist;
                    }
                }
            }
            VoronoiResult res;
            res.F1 = minD1;
            res.F2 = minD2;
            res.Edge = minD2 - minD1;
            res.CellHash = bestHash;
            return res;
        }

        struct PixelSurface {
            glm::vec3 Albedo{ 0.5f };
            float Height = 0.5f;
            float Roughness = 0.7f;
            float Metallic = 0.0f;
            float CavityAO = 1.0f;
        };

        float PresetDefaultNormalStrength(ProceduralTexturePreset preset) {
            switch (preset) {
            case ProceduralTexturePreset::Sand:        return 4.5f;
            case ProceduralTexturePreset::Stone:       return 9.5f;
            case ProceduralTexturePreset::Cobblestone: return 11.5f;
            case ProceduralTexturePreset::Asphalt:     return 5.0f;
            case ProceduralTexturePreset::Wood:        return 6.0f;
            case ProceduralTexturePreset::Metal:       return 3.5f;
            case ProceduralTexturePreset::Brick:       return 10.0f;
            case ProceduralTexturePreset::Concrete:    return 5.5f;
            case ProceduralTexturePreset::Grass:       return 7.5f;
            case ProceduralTexturePreset::Marble:      return 2.5f;
            }
            return 6.0f;
        }

        PixelSurface EvaluateSurface(ProceduralTexturePreset preset, float u, float v, int rep, uint32_t seed) {
            PixelSurface s;
            switch (preset) {
            case ProceduralTexturePreset::Sand: {
                float warpX = (FbmPeriodic(u, v, 3 * rep, 4, seed + 11u) - 0.5f) * 0.22f;
                float warpY = (FbmPeriodic(u, v, 3 * rep, 4, seed + 29u) - 0.5f) * 0.14f;
                float phase = (v * 12.0f * rep + warpX * 10.0f) * kTwoPi;
                // Asymmetric wind-swept sand dune ripples
                float ripple = 0.5f + 0.5f * std::sin(phase + 0.35f * std::sin(phase));
                float macro = FbmPeriodic(u + warpY, v, 4 * rep, 4, seed + 41u);
                float grain = ValueNoisePeriodic(u, v, 128 * rep, seed + 73u) * 0.6f
                            + ValueNoisePeriodic(u, v, 256 * rep, seed + 97u) * 0.4f;
                auto peb = VoronoiPeriodic(u, v, 20 * rep, seed + 149u, 0.9f);
                float pebbleMask = Smoothstep(0.18f, 0.04f, peb.F1) * Smoothstep(0.68f, 0.90f, peb.CellHash);

                s.Height = Clamp01(ripple * 0.52f + macro * 0.24f + grain * 0.18f + pebbleMask * 0.24f);
                glm::vec3 warmSand(0.66f, 0.53f, 0.37f);
                glm::vec3 shadowSand(0.44f, 0.34f, 0.22f);
                glm::vec3 pebbleCol(0.46f, 0.40f, 0.32f);
                s.Albedo = Lerp3(shadowSand, warmSand, Clamp01(0.35f + ripple * 0.45f + (macro - 0.5f) * 0.35f + (grain - 0.5f) * 0.18f));
                s.Albedo = Lerp3(s.Albedo, pebbleCol * (0.82f + peb.CellHash * 0.32f), pebbleMask * 0.85f);
                float sparkle = Smoothstep(0.91f, 0.99f, ValueNoisePeriodic(u, v, 256 * rep, seed + 313u));
                s.Roughness = Clamp01(0.84f + (1.0f - ripple) * 0.10f - sparkle * 0.35f - pebbleMask * 0.15f);
                s.CavityAO = Clamp01(0.78f + ripple * 0.22f);
                break;
            }
            case ProceduralTexturePreset::Stone: {
                int rows = 4 * rep;
                int cols = 2 * rep;
                float gv = v * static_cast<float>(rows);
                int row = static_cast<int>(std::floor(gv));
                float rv = gv - static_cast<float>(row);
                float xOff = (row % 2 != 0) ? 0.5f : 0.0f;
                float gu = u * static_cast<float>(cols) + xOff;
                int col = static_cast<int>(std::floor(gu));
                float ru = gu - static_cast<float>(col);

                // Subtle organic wobble along stone block edges
                float edgeWarp = (FbmPeriodic(u, v, 12 * rep, 3, seed + 5u) - 0.5f) * 0.028f;
                float dV = std::min(rv, 1.0f - rv) + edgeWarp;
                float dU = std::min(ru, 1.0f - ru) + edgeWarp * 0.6f;
                float mortarV = Smoothstep(0.014f, 0.055f, dV);
                float mortarU = Smoothstep(0.008f, 0.032f, dU);
                float bevel = std::min(mortarU, mortarV);

                float blockTone = 0.82f + Hash01(col, row, seed + 211u, std::max(cols, rows) * 2) * 0.34f;
                float pits = FbmPeriodic(u, v, 8 * rep, 5, seed + 53u);
                float crackWarpX = (FbmPeriodic(u, v, 10 * rep, 3, seed + 67u) - 0.5f) * 0.045f;
                float crackWarpY = (FbmPeriodic(u, v, 10 * rep, 3, seed + 79u) - 0.5f) * 0.045f;
                auto crack = VoronoiPeriodic(u + crackWarpX, v + crackWarpY, 7 * rep, seed + 89u, 0.92f);
                float crackRegion = Smoothstep(0.46f, 0.72f, FbmPeriodic(u, v, 4 * rep, 3, seed + 173u));
                float microCrack = Smoothstep(0.038f, 0.004f, crack.Edge) * crackRegion * 0.75f;
                float fine = ValueNoisePeriodic(u, v, 128 * rep, seed + 149u);

                float stoneH = Clamp01(0.68f + (pits - 0.5f) * 0.32f + (fine - 0.5f) * 0.08f - microCrack * 0.45f);
                s.Height = Clamp01(Lerp(0.08f + fine * 0.06f, stoneH, bevel));

                glm::vec3 mortarCol(0.16f, 0.15f, 0.14f);
                glm::vec3 stoneCol = glm::vec3(0.45f, 0.42f, 0.38f) * blockTone * (0.78f + pits * 0.38f);
                stoneCol *= (1.0f - microCrack * 0.40f);
                s.Albedo = Lerp3(mortarCol, stoneCol, bevel);
                s.Roughness = Clamp01(Lerp(0.94f, 0.68f + (1.0f - pits) * 0.20f + microCrack * 0.15f, bevel));
                s.CavityAO = Clamp01(Lerp(0.32f, 0.82f + pits * 0.18f - microCrack * 0.35f, bevel));
                break;
            }
            case ProceduralTexturePreset::Cobblestone: {
                int cells = 7 * rep;
                float wx = (FbmPeriodic(u, v, 6 * rep, 3, seed + 7u) - 0.5f) * 0.05f;
                float wy = (FbmPeriodic(u, v, 6 * rep, 3, seed + 19u) - 0.5f) * 0.05f;
                auto vor = VoronoiPeriodic(u + wx, v + wy, cells, seed + 31u, 0.82f);
                float stoneMask = Smoothstep(0.05f, 0.16f, vor.Edge);
                float dome = std::sqrt(Clamp01(1.0f - vor.F1 * vor.F1 * 1.15f));
                float surf = FbmPeriodic(u, v, 16 * rep, 4, seed + 101u);

                s.Height = Clamp01(Lerp(0.08f, 0.35f + dome * 0.52f + (surf - 0.5f) * 0.16f, stoneMask));
                glm::vec3 dirtCol(0.14f, 0.13f, 0.11f);
                glm::vec3 warmStone = Lerp3(glm::vec3(0.30f, 0.29f, 0.28f), glm::vec3(0.46f, 0.41f, 0.35f), vor.CellHash);
                warmStone *= (0.80f + surf * 0.35f);
                s.Albedo = Lerp3(dirtCol, warmStone, stoneMask);
                s.Roughness = Clamp01(Lerp(0.95f, 0.56f + (1.0f - dome) * 0.28f + (1.0f - surf) * 0.12f, stoneMask));
                s.CavityAO = Clamp01(Lerp(0.28f, 0.72f + dome * 0.28f, stoneMask));
                break;
            }
            case ProceduralTexturePreset::Asphalt: {
                float aggregate = ValueNoisePeriodic(u, v, 128 * rep, seed + 13u) * 0.55f
                                + ValueNoisePeriodic(u, v, 256 * rep, seed + 29u) * 0.45f;
                float medium = FbmPeriodic(u, v, 16 * rep, 4, seed + 47u);
                float macro = FbmPeriodic(u, v, 4 * rep, 3, seed + 61u);
                auto cracks = VoronoiPeriodic(u, v, 5 * rep, seed + 107u, 0.92f);
                float crackLine = Smoothstep(0.026f, 0.004f, cracks.Edge) * Smoothstep(0.50f, 0.72f, macro);

                s.Height = Clamp01(0.52f + (aggregate - 0.5f) * 0.28f + (medium - 0.5f) * 0.22f - crackLine * 0.42f);
                float pebbleGlint = Smoothstep(0.84f, 0.97f, ValueNoisePeriodic(u, v, 192 * rep, seed + 223u));
                glm::vec3 baseTar = glm::vec3(0.11f, 0.115f, 0.125f) * (0.76f + macro * 0.35f + medium * 0.20f);
                baseTar += glm::vec3(0.14f, 0.14f, 0.135f) * pebbleGlint * 0.45f;
                baseTar *= (1.0f - crackLine * 0.65f);
                s.Albedo = baseTar;
                s.Roughness = Clamp01(0.72f + (1.0f - aggregate) * 0.16f - pebbleGlint * 0.20f + crackLine * 0.20f);
                s.CavityAO = Clamp01(0.85f + aggregate * 0.15f - crackLine * 0.55f);
                break;
            }
            case ProceduralTexturePreset::Wood: {
                int planks = 6 * rep;
                float gu = u * static_cast<float>(planks);
                int plankIdx = static_cast<int>(std::floor(gu));
                float ru = gu - static_cast<float>(plankIdx);
                float seamU = Smoothstep(0.012f, 0.045f, std::min(ru, 1.0f - ru));
                float plankHash = Hash01(plankIdx, 0, seed + 37u, planks);

                // Horizontal staggered butt joint every 2 repeats
                float gv = v * static_cast<float>(rep) + plankHash;
                float rv = gv - std::floor(gv);
                float seamV = Smoothstep(0.004f, 0.014f, std::min(rv, 1.0f - rv));
                float plankMask = std::min(seamU, seamV);

                // Domain-warped wood rings & fiber streaks
                float warp = FbmPeriodic(u + plankHash, v * 0.5f, 4 * rep, 4, seed + 71u) * 2.4f;
                float rings = 0.5f + 0.5f * std::sin((ru * 7.5f + warp) * kTwoPi);
                float fibers = ValueNoisePeriodic(u * 6.0f, v * 0.25f, 64 * rep, seed + 113u);

                s.Height = Clamp01(Lerp(0.08f, 0.62f + rings * 0.18f + (fibers - 0.5f) * 0.14f, plankMask));
                glm::vec3 darkWood(0.24f, 0.14f, 0.08f);
                glm::vec3 lightWood(0.46f, 0.29f, 0.16f);
                glm::vec3 woodCol = Lerp3(darkWood, lightWood, Clamp01(rings * 0.65f + fibers * 0.35f));
                woodCol *= (0.84f + plankHash * 0.30f);
                s.Albedo = Lerp3(glm::vec3(0.07f, 0.04f, 0.025f), woodCol, plankMask);
                s.Roughness = Clamp01(Lerp(0.90f, 0.44f + (1.0f - rings) * 0.24f + (1.0f - fibers) * 0.10f, plankMask));
                s.CavityAO = Clamp01(Lerp(0.30f, 0.88f + rings * 0.12f, plankMask));
                break;
            }
            case ProceduralTexturePreset::Metal: {
                // Anisotropic brushed metal grain + subtle hammered macro dents + oxidation wear
                float brush = FbmPeriodic(u * 0.25f, v * 4.0f, 32 * rep, 4, seed + 23u);
                float microBrush = ValueNoisePeriodic(u * 0.5f, v * 8.0f, 64 * rep, seed + 59u);
                float dents = FbmPeriodic(u, v, 6 * rep, 4, seed + 97u);
                float wear = Smoothstep(0.62f, 0.85f, FbmPeriodic(u, v, 5 * rep, 4, seed + 157u));

                s.Height = Clamp01(0.50f + (dents - 0.5f) * 0.30f + (brush - 0.5f) * 0.18f + (microBrush - 0.5f) * 0.08f);
                glm::vec3 steel(0.62f, 0.64f, 0.67f);
                glm::vec3 oxide(0.32f, 0.28f, 0.25f);
                s.Albedo = Lerp3(steel * (0.85f + brush * 0.25f), oxide, wear * 0.55f);
                s.Metallic = Clamp01(Lerp(0.92f, 0.35f, wear * 0.7f));
                s.Roughness = Clamp01(0.24f + (1.0f - brush) * 0.16f + wear * 0.42f);
                s.CavityAO = Clamp01(0.84f + dents * 0.16f);
                break;
            }
            case ProceduralTexturePreset::Brick: {
                int rows = 8 * rep;
                int cols = 4 * rep;
                float gv = v * static_cast<float>(rows);
                int row = static_cast<int>(std::floor(gv));
                float rv = gv - static_cast<float>(row);
                float xOff = (row % 2 != 0) ? 0.5f : 0.0f;
                float gu = u * static_cast<float>(cols) + xOff;
                int col = static_cast<int>(std::floor(gu));
                float ru = gu - static_cast<float>(col);

                float chip = (FbmPeriodic(u, v, 16 * rep, 3, seed + 19u) - 0.5f) * 0.05f;
                float mV = Smoothstep(0.05f, 0.13f, std::min(rv, 1.0f - rv) + chip);
                float mU = Smoothstep(0.025f, 0.07f, std::min(ru, 1.0f - ru) + chip * 0.5f);
                float brickMask = std::min(mU, mV);

                float kiln = Hash01(col, row, seed + 173u, std::max(cols, rows) * 2);
                float grit = FbmPeriodic(u, v, 16 * rep, 4, seed + 83u);
                s.Height = Clamp01(Lerp(0.12f + grit * 0.08f, 0.70f + (grit - 0.5f) * 0.24f, brickMask));

                glm::vec3 mortar(0.46f, 0.44f, 0.40f);
                glm::vec3 clay = Lerp3(glm::vec3(0.44f, 0.16f, 0.12f), glm::vec3(0.62f, 0.26f, 0.17f), kiln);
                clay *= (0.78f + grit * 0.36f);
                s.Albedo = Lerp3(mortar, clay, brickMask);
                s.Roughness = Clamp01(Lerp(0.94f, 0.76f + (1.0f - grit) * 0.16f, brickMask));
                s.CavityAO = Clamp01(Lerp(0.38f, 0.86f + grit * 0.14f, brickMask));
                break;
            }
            case ProceduralTexturePreset::Concrete: {
                float macro = FbmPeriodic(u, v, 4 * rep, 5, seed + 31u);
                float fine = ValueNoisePeriodic(u, v, 96 * rep, seed + 79u);
                float stain = Smoothstep(0.55f, 0.85f, FbmPeriodic(u * 2.0f, v * 0.5f, 4 * rep, 4, seed + 127u));
                // Subtle architectural formwork seam grid
                float fU = std::fmod(u * 2.0f * rep, 1.0f);
                float fV = std::fmod(v * 2.0f * rep, 1.0f);
                float seam = std::min(Smoothstep(0.004f, 0.015f, std::min(fU, 1.0f - fU)),
                                      Smoothstep(0.004f, 0.015f, std::min(fV, 1.0f - fV)));

                s.Height = Clamp01(Lerp(0.28f, 0.55f + (macro - 0.5f) * 0.28f + (fine - 0.5f) * 0.14f, seam));
                glm::vec3 conc = glm::vec3(0.48f, 0.48f, 0.46f) * (0.78f + macro * 0.34f - stain * 0.16f);
                s.Albedo = Lerp3(conc * 0.55f, conc, seam);
                s.Roughness = Clamp01(0.76f + (1.0f - macro) * 0.16f + stain * 0.08f);
                s.CavityAO = Clamp01(Lerp(0.50f, 0.85f + macro * 0.15f, seam));
                break;
            }
            case ProceduralTexturePreset::Grass: {
                float macro = FbmPeriodic(u, v, 4 * rep, 4, seed + 17u);
                float blades1 = RidgedFbmPeriodic(u * 2.0f, v * 2.0f, 16 * rep, 4, seed + 43u);
                float blades2 = ValueNoisePeriodic(u, v, 128 * rep, seed + 91u);
                float soilMask = Smoothstep(0.28f, 0.12f, macro);

                s.Height = Clamp01(Lerp(0.45f + blades1 * 0.42f + (blades2 - 0.5f) * 0.15f, 0.18f + blades2 * 0.12f, soilMask));
                glm::vec3 lush(0.16f, 0.34f, 0.10f);
                glm::vec3 dryTip(0.32f, 0.40f, 0.14f);
                glm::vec3 soil(0.22f, 0.16f, 0.11f);
                glm::vec3 turf = Lerp3(lush, dryTip, Clamp01(blades1 * 0.7f + (macro - 0.4f) * 0.6f));
                s.Albedo = Lerp3(turf, soil, soilMask);
                s.Roughness = Clamp01(Lerp(0.76f + (1.0f - blades1) * 0.16f, 0.92f, soilMask));
                s.CavityAO = Clamp01(0.55f + blades1 * 0.45f);
                break;
            }
            case ProceduralTexturePreset::Marble: {
                float qx = FbmPeriodic(u, v, 3 * rep, 4, seed + 13u);
                float qy = FbmPeriodic(u + 0.37f, v + 0.19f, 3 * rep, 4, seed + 47u);
                float warp = FbmPeriodic(u + qx * 0.35f, v + qy * 0.35f, 4 * rep, 5, seed + 89u);
                float veinRaw = std::abs(std::sin((u * 3.0f * rep + v * 2.0f * rep + warp * 4.5f) * kPi));
                float vein = Smoothstep(0.18f, 0.01f, veinRaw);
                float fineVein = Smoothstep(0.12f, 0.005f, std::abs(std::sin((u * 7.0f * rep - v * 5.0f * rep + qx * 5.0f) * kPi))) * 0.45f;
                float veinMask = Clamp01(vein + fineVein);

                s.Height = Clamp01(0.62f - veinMask * 0.18f + (warp - 0.5f) * 0.10f);
                glm::vec3 ivory(0.84f, 0.82f, 0.79f);
                glm::vec3 veinCol(0.28f, 0.27f, 0.26f);
                s.Albedo = Lerp3(ivory * (0.92f + warp * 0.12f), veinCol, veinMask * 0.85f);
                s.Roughness = Clamp01(0.16f + veinMask * 0.22f + (1.0f - warp) * 0.08f);
                s.CavityAO = Clamp01(0.92f - veinMask * 0.15f);
                break;
            }
            }
            return s;
        }
    }

    bool ProceduralTextureGenerator::ParsePreset(const std::string& name, ProceduralTexturePreset& outPreset) {
        std::string s = name;
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (s == "sand")        { outPreset = ProceduralTexturePreset::Sand; return true; }
        if (s == "stone")       { outPreset = ProceduralTexturePreset::Stone; return true; }
        if (s == "cobblestone" || s == "cobble") { outPreset = ProceduralTexturePreset::Cobblestone; return true; }
        if (s == "asphalt" || s == "tarmac" || s == "road") { outPreset = ProceduralTexturePreset::Asphalt; return true; }
        if (s == "wood" || s == "planks") { outPreset = ProceduralTexturePreset::Wood; return true; }
        if (s == "metal" || s == "steel" || s == "bronze") { outPreset = ProceduralTexturePreset::Metal; return true; }
        if (s == "brick" || s == "bricks") { outPreset = ProceduralTexturePreset::Brick; return true; }
        if (s == "concrete")    { outPreset = ProceduralTexturePreset::Concrete; return true; }
        if (s == "grass" || s == "turf") { outPreset = ProceduralTexturePreset::Grass; return true; }
        if (s == "marble")      { outPreset = ProceduralTexturePreset::Marble; return true; }
        return false;
    }

    std::string ProceduralTextureGenerator::PresetToString(ProceduralTexturePreset preset) {
        switch (preset) {
        case ProceduralTexturePreset::Sand:        return "sand";
        case ProceduralTexturePreset::Stone:       return "stone";
        case ProceduralTexturePreset::Cobblestone: return "cobblestone";
        case ProceduralTexturePreset::Asphalt:     return "asphalt";
        case ProceduralTexturePreset::Wood:        return "wood";
        case ProceduralTexturePreset::Metal:       return "metal";
        case ProceduralTexturePreset::Brick:       return "brick";
        case ProceduralTexturePreset::Concrete:    return "concrete";
        case ProceduralTexturePreset::Grass:       return "grass";
        case ProceduralTexturePreset::Marble:      return "marble";
        }
        return "stone";
    }

    std::vector<std::string> ProceduralTextureGenerator::GetAvailablePresets() {
        return { "sand", "stone", "cobblestone", "asphalt", "wood", "metal", "brick", "concrete", "grass", "marble" };
    }

    bool ProceduralTextureGenerator::GenerateMaps(const ProceduralTextureParams& params, ProceduralTextureMaps& outMaps) {
        const uint32_t sz = std::clamp(params.Size, 64u, 2048u);
        const int rep = static_cast<int>(std::clamp(params.TileRepeat, 1u, 16u));
        const uint32_t pixelCount = sz * sz;

        outMaps.Width = sz;
        outMaps.Height = sz;
        outMaps.AlbedoRGB.resize(pixelCount * 3);
        outMaps.NormalRGB.resize(pixelCount * 3);
        outMaps.RoughnessRGB.resize(pixelCount * 3);
        outMaps.AORGB.resize(pixelCount * 3);
        outMaps.MetallicRGB.resize(pixelCount * 3);
        if (params.GenerateORM) {
            outMaps.ORMRGB.resize(pixelCount * 3);
        } else {
            outMaps.ORMRGB.clear();
        }

        std::vector<float> heightBuf(pixelCount, 0.5f);
        std::vector<float> cavityAOBuf(pixelCount, 1.0f);
        std::vector<float> roughBuf(pixelCount, 0.7f);
        std::vector<float> metalBuf(pixelCount, 0.0f);

        const float wetness = Clamp01(params.Wetness);
        const float roughScale = std::clamp(params.RoughnessScale, 0.05f, 3.0f);

        unsigned int threadCount = std::max(1u, std::min(8u, std::thread::hardware_concurrency()));
        if (sz < 256) threadCount = 1;

        auto runParallelRows = [&](auto&& rowFn) {
            if (threadCount <= 1) {
                for (uint32_t y = 0; y < sz; ++y) rowFn(y);
                return;
            }
            std::vector<std::thread> workers;
            workers.reserve(threadCount);
            const uint32_t rowsPerThread = (sz + threadCount - 1) / threadCount;
            for (unsigned int t = 0; t < threadCount; ++t) {
                const uint32_t yStart = t * rowsPerThread;
                const uint32_t yEnd = std::min(sz, yStart + rowsPerThread);
                if (yStart >= yEnd) break;
                workers.emplace_back([&, yStart, yEnd]() {
                    for (uint32_t y = yStart; y < yEnd; ++y) rowFn(y);
                });
            }
            for (auto& w : workers) w.join();
        };

        // Pass 1: Parallel Albedo, Height, Roughness, Metallic, CavityAO synthesis
        runParallelRows([&](uint32_t y) {
            const float v = static_cast<float>(y) / static_cast<float>(sz);
            for (uint32_t x = 0; x < sz; ++x) {
                const float u = static_cast<float>(x) / static_cast<float>(sz);
                PixelSurface s = EvaluateSurface(params.Preset, u, v, rep, params.Seed);

                if (params.UseCustomTint) {
                    s.Albedo *= params.Tint;
                }

                // Optional wetness / puddle synthesis (darkens porous albedo + smoothly flattens puddles + prevents specular fireflies)
                if (wetness > 0.001f) {
                    float puddleNoise = FbmPeriodic(u, v, 2 * rep, 4, params.Seed + 991u);
                    float puddleLevel = wetness * 0.85f;
                    float puddleMask = 1.0f - Smoothstep(puddleLevel - 0.12f, puddleLevel + 0.12f, s.Height * 0.55f + puddleNoise * 0.45f);
                    float dampMask = Clamp01(wetness * 0.55f + puddleMask * 0.50f);
                    s.Albedo *= Lerp(1.0f, 0.55f, dampMask);
                    s.Roughness = Lerp(s.Roughness, 0.24f, puddleMask);
                    s.Roughness = Lerp(s.Roughness, std::max(0.28f, s.Roughness * 0.72f), wetness * (1.0f - puddleMask));
                    s.Height = Lerp(s.Height, 0.42f, puddleMask * 0.90f);
                }

                s.Roughness = Clamp01(s.Roughness * roughScale);

                const size_t idx = static_cast<size_t>(y) * sz + x;
                heightBuf[idx] = s.Height;
                cavityAOBuf[idx] = s.CavityAO;
                roughBuf[idx] = s.Roughness;
                metalBuf[idx] = s.Metallic;

                outMaps.AlbedoRGB[idx * 3 + 0] = ToByte(s.Albedo.r);
                outMaps.AlbedoRGB[idx * 3 + 1] = ToByte(s.Albedo.g);
                outMaps.AlbedoRGB[idx * 3 + 2] = ToByte(s.Albedo.b);
            }
        });

        // Pass 2: Parallel 3x3 Sobel Tangent-Space Normal + Multi-Tap Horizon Cavity AO + ORM packing
        const float normalStrength = PresetDefaultNormalStrength(params.Preset) * std::clamp(params.NormalStrength, 0.05f, 5.0f)
                                   * (static_cast<float>(sz) / 512.0f);
        auto sampleH = [&](int x, int y) -> float {
            int wx = ((x % static_cast<int>(sz)) + static_cast<int>(sz)) % static_cast<int>(sz);
            int wy = ((y % static_cast<int>(sz)) + static_cast<int>(sz)) % static_cast<int>(sz);
            return heightBuf[static_cast<size_t>(wy) * sz + static_cast<size_t>(wx)];
        };

        runParallelRows([&](uint32_t y) {
            const int iy = static_cast<int>(y);
            for (uint32_t x = 0; x < sz; ++x) {
                const int ix = static_cast<int>(x);
                // 3x3 Sobel filter for artifact-free tangent-space normals
                float tl = sampleH(ix - 1, iy - 1), t = sampleH(ix, iy - 1), tr = sampleH(ix + 1, iy - 1);
                float l  = sampleH(ix - 1, iy    ), c = sampleH(ix, iy    ), r  = sampleH(ix + 1, iy    );
                float bl = sampleH(ix - 1, iy + 1), b = sampleH(ix, iy + 1), br = sampleH(ix + 1, iy + 1);

                float dX = ((tr + 2.0f * r + br) - (tl + 2.0f * l + bl)) * 0.25f * normalStrength;
                float dY = ((bl + 2.0f * b + br) - (tl + 2.0f * t + tr)) * 0.25f * normalStrength;
                glm::vec3 n = glm::normalize(glm::vec3(-dX, -dY, 1.0f));

                // Multi-radius height-based ambient occlusion combined with material cavity AO
                float avgNear = (tl + t + tr + l + r + bl + b + br) * 0.125f;
                float avgFar = (sampleH(ix - 4, iy) + sampleH(ix + 4, iy) + sampleH(ix, iy - 4) + sampleH(ix, iy + 4)) * 0.25f;
                float heightAO = Clamp01(1.0f - std::max(0.0f, (avgNear - c) * 2.2f + (avgFar - c) * 1.4f));
                float finalAO = Clamp01(cavityAOBuf[static_cast<size_t>(y) * sz + x] * Lerp(0.65f, 1.0f, heightAO));

                const size_t idx = static_cast<size_t>(y) * sz + x;
                outMaps.NormalRGB[idx * 3 + 0] = ToByte(n.x * 0.5f + 0.5f);
                outMaps.NormalRGB[idx * 3 + 1] = ToByte(n.y * 0.5f + 0.5f);
                outMaps.NormalRGB[idx * 3 + 2] = ToByte(n.z * 0.5f + 0.5f);

                const uint8_t aoB = ToByte(finalAO);
                const uint8_t rghB = ToByte(roughBuf[idx]);
                const uint8_t metB = ToByte(metalBuf[idx]);
                outMaps.AORGB[idx * 3 + 0] = aoB; outMaps.AORGB[idx * 3 + 1] = aoB; outMaps.AORGB[idx * 3 + 2] = aoB;
                outMaps.RoughnessRGB[idx * 3 + 0] = rghB; outMaps.RoughnessRGB[idx * 3 + 1] = rghB; outMaps.RoughnessRGB[idx * 3 + 2] = rghB;
                outMaps.MetallicRGB[idx * 3 + 0] = metB; outMaps.MetallicRGB[idx * 3 + 1] = metB; outMaps.MetallicRGB[idx * 3 + 2] = metB;
                if (params.GenerateORM) {
                    outMaps.ORMRGB[idx * 3 + 0] = aoB;
                    outMaps.ORMRGB[idx * 3 + 1] = rghB;
                    outMaps.ORMRGB[idx * 3 + 2] = metB;
                }
            }
        });

        double sumRough = 0.0, sumMetal = 0.0;
        float maxMetal = 0.0f;
        for (size_t i = 0; i < pixelCount; ++i) {
            sumRough += roughBuf[i];
            sumMetal += metalBuf[i];
            if (metalBuf[i] > maxMetal) maxMetal = metalBuf[i];
        }
        outMaps.AverageRoughness = static_cast<float>(sumRough / static_cast<double>(pixelCount));
        outMaps.AverageMetallic = static_cast<float>(sumMetal / static_cast<double>(pixelCount));
        outMaps.HasMetallicDetail = (maxMetal > 0.02f);
        return true;
    }

    ProceduralTextureExportResult ProceduralTextureGenerator::GenerateToFiles(
        const ProceduralTextureParams& params,
        const std::string& outputDir,
        const std::string& filePrefix
    ) {
        ProceduralTextureExportResult res;
        res.PresetName = PresetToString(params.Preset);

        ProceduralTextureMaps maps;
        if (!GenerateMaps(params, maps)) {
            res.Error = "ProceduralTextureGenerator::GenerateMaps failed.";
            return res;
        }

        std::filesystem::path dir(outputDir);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        if (ec) {
            res.Error = "Failed to create output directory: " + outputDir;
            return res;
        }

        const std::string prefix = filePrefix.empty() ? ("T_" + res.PresetName) : filePrefix;
        const int w = static_cast<int>(maps.Width);
        const int h = static_cast<int>(maps.Height);

        auto savePng = [&](const std::string& suffix, const std::vector<uint8_t>& rgb, std::string& outPath) -> bool {
            std::filesystem::path p = (dir / (prefix + suffix)).lexically_normal();
            if (stbi_write_png(p.string().c_str(), w, h, 3, rgb.data(), w * 3) == 0) {
                res.Error = "stbi_write_png failed for: " + p.generic_string();
                return false;
            }
            outPath = p.generic_string();
            return true;
        };

        if (!savePng("_Albedo.png", maps.AlbedoRGB, res.AlbedoPath)) return res;
        if (!savePng("_Normal.png", maps.NormalRGB, res.NormalPath)) return res;
        if (!savePng("_Roughness.png", maps.RoughnessRGB, res.RoughnessPath)) return res;
        if (!savePng("_AO.png", maps.AORGB, res.AOPath)) return res;
        if (maps.HasMetallicDetail) {
            if (!savePng("_Metallic.png", maps.MetallicRGB, res.MetallicPath)) return res;
        }
        if (params.GenerateORM && !maps.ORMRGB.empty()) {
            if (!savePng("_ORM.png", maps.ORMRGB, res.ORMPath)) return res;
        }

        res.Width = maps.Width;
        res.Height = maps.Height;
        res.AverageRoughness = maps.AverageRoughness;
        res.AverageMetallic = maps.AverageMetallic;
        res.Success = true;
        return res;
    }

}
