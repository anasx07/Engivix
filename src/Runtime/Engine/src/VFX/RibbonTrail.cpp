#include "Engivix/VFX/RibbonTrail.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace Engivix {

    using json = nlohmann::json;

    namespace {
        glm::vec3 ParseHexColor(const std::string& hex, const glm::vec3& fallback) {
            if (hex.size() < 7 || hex[0] != '#') return fallback;
            auto parseByte = [&](size_t idx) -> float {
                unsigned int val = 0;
                for (int k = 0; k < 2; ++k) {
                    char c = hex[idx + k];
                    val <<= 4;
                    if (c >= '0' && c <= '9') val |= (c - '0');
                    else if (c >= 'a' && c <= 'f') val |= (10 + c - 'a');
                    else if (c >= 'A' && c <= 'F') val |= (10 + c - 'A');
                    else return 0.0f;
                }
                return static_cast<float>(val) / 255.0f;
            };
            return { parseByte(1), parseByte(3), parseByte(5) };
        }
    }

    RibbonTrailStyle RibbonTrailBuilder::GetPresetStyle(RibbonTrailPreset preset) {
        RibbonTrailStyle s;
        switch (preset) {
            case RibbonTrailPreset::SwordSlash:
                s.BaseColor = { 0.667f, 0.753f, 0.831f }; // #AAC0D4
                s.MidColor  = { 0.894f, 0.925f, 0.957f }; // #E4ECF4
                s.TipColor  = { 1.000f, 1.000f, 1.000f }; // #FFFFFF
                s.Layers = 2; s.Reach = 1.30f; s.Streak = 1.00f; s.RimGlow = 0.30f;
                s.Width = 0.95f; s.NoiseScale = 0.60f; s.FlowSpeed = 2.60f; s.Erosion = 0.75f; s.Intensity = 1.10f; s.Lifetime = 0.25f;
                break;
            case RibbonTrailPreset::Fire:
                s.BaseColor = { 0.486f, 0.176f, 0.071f }; // #7C2D12
                s.MidColor  = { 0.976f, 0.451f, 0.086f }; // #F97316
                s.TipColor  = { 0.996f, 0.941f, 0.541f }; // #FEF08A
                s.Layers = 3; s.Reach = 1.25f; s.Streak = 0.85f; s.RimGlow = 0.50f;
                s.Width = 0.85f; s.NoiseScale = 1.50f; s.FlowSpeed = 2.20f; s.Erosion = 0.65f; s.Intensity = 1.70f; s.Lifetime = 0.33f;
                break;
            case RibbonTrailPreset::Frost:
                s.BaseColor = { 0.118f, 0.227f, 0.541f }; // #1E3A8A
                s.MidColor  = { 0.376f, 0.647f, 0.980f }; // #60A5FA
                s.TipColor  = { 1.000f, 1.000f, 1.000f }; // #FFFFFF
                s.Layers = 2; s.Reach = 1.20f; s.Streak = 0.35f; s.RimGlow = 1.00f;
                s.Width = 0.70f; s.NoiseScale = 0.70f; s.FlowSpeed = 0.80f; s.Erosion = 0.35f; s.Intensity = 1.40f; s.Lifetime = 0.32f;
                break;
            case RibbonTrailPreset::Neon:
                s.BaseColor = { 0.055f, 0.455f, 0.565f }; // #0E7490
                s.MidColor  = { 0.133f, 0.827f, 0.933f }; // #22D3EE
                s.TipColor  = { 0.878f, 0.984f, 1.000f }; // #E0FBFF
                s.Layers = 2; s.Reach = 1.15f; s.Streak = 0.50f; s.RimGlow = 0.90f;
                s.Width = 0.70f; s.NoiseScale = 1.00f; s.FlowSpeed = 1.50f; s.Erosion = 0.45f; s.Intensity = 1.60f; s.Lifetime = 0.28f;
                break;
            case RibbonTrailPreset::Arcane:
                s.BaseColor = { 0.118f, 0.227f, 0.541f }; // #1E3A8A
                s.MidColor  = { 0.486f, 0.227f, 0.929f }; // #7C3AED
                s.TipColor  = { 0.961f, 0.816f, 0.996f }; // #F5D0FE
                s.Layers = 3; s.Reach = 1.35f; s.Streak = 0.75f; s.RimGlow = 0.85f;
                s.Width = 0.90f; s.NoiseScale = 1.00f; s.FlowSpeed = 1.40f; s.Erosion = 0.50f; s.Intensity = 1.50f; s.Lifetime = 0.36f;
                break;
            case RibbonTrailPreset::Blood:
                s.BaseColor = { 0.290f, 0.024f, 0.031f }; // #4A0608
                s.MidColor  = { 0.784f, 0.086f, 0.118f }; // #C8161E
                s.TipColor  = { 1.000f, 0.416f, 0.290f }; // #FF6A4A
                s.Layers = 3; s.Reach = 1.45f; s.Streak = 0.80f; s.RimGlow = 0.85f;
                s.Width = 1.00f; s.NoiseScale = 1.20f; s.FlowSpeed = 2.20f; s.Erosion = 0.35f; s.Intensity = 1.10f; s.Lifetime = 0.38f;
                break;
        }
        return s;
    }

    bool RibbonTrailBuilder::LoadRigmatikTrailJson(const std::string& filePath, RibbonTrailStyle& outStyle) {
        std::string resolved = filePath;
        std::error_code ec;
        bool onDisk = std::filesystem::exists(resolved, ec);
        if (!onDisk && !std::filesystem::path(filePath).is_absolute()) {
            resolved = VFS::Resolve(filePath);
            onDisk = !resolved.empty() && std::filesystem::exists(resolved, ec);
        }

        try {
            json j;
            if (onDisk) {
                std::ifstream in(resolved);
                if (!in.is_open()) return false;
                in >> j;
            } else if (VFS::Exists(filePath)) {
                auto bytes = VFS::ReadFile(filePath);
                if (bytes.empty()) return false;
                j = json::parse(bytes.begin(), bytes.end());
            } else {
                return false;
            }

            if (!j.contains("effect") || !j["effect"].contains("layers") || !j["effect"]["layers"].is_array() || j["effect"]["layers"].empty()) {
                return false;
            }
            const auto& layer0 = j["effect"]["layers"][0];
            if (!layer0.contains("params") || !layer0["params"].contains("look")) {
                return false;
            }
            const auto& look = layer0["params"]["look"];
            RibbonTrailStyle s = outStyle;
            if (look.contains("color") && look["color"].is_string()) s.BaseColor = ParseHexColor(look["color"].get<std::string>(), s.BaseColor);
            if (look.contains("mid") && look["mid"].is_string())     s.MidColor  = ParseHexColor(look["mid"].get<std::string>(), s.MidColor);
            if (look.contains("tip") && look["tip"].is_string())     s.TipColor  = ParseHexColor(look["tip"].get<std::string>(), s.TipColor);
            s.Layers     = std::clamp(look.value("layers", s.Layers), 1, 3);
            s.Reach      = look.value("reach", s.Reach);
            s.Width      = look.value("width", s.Width);
            s.Streak     = look.value("streak", s.Streak);
            s.RimGlow    = look.value("rim", s.RimGlow);
            s.NoiseScale = look.value("noise", s.NoiseScale);
            s.FlowSpeed  = look.value("flow", s.FlowSpeed);
            s.Erosion    = look.value("erosion", s.Erosion);
            s.Intensity  = look.value("intensity", s.Intensity);
            const float fps = std::max(1.0f, j["effect"].value("fps", 30.0f));
            const float lenFrames = look.value("length", 10.0f);
            s.Lifetime = std::clamp(lenFrames / fps, 0.05f, 2.0f);
            outStyle = s;
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("RibbonTrailBuilder::LoadRigmatikTrailJson failed for '{}': {}", resolved, e.what());
            return false;
        }
    }

    void RibbonTrailBuilder::Reset() {
        m_Samples.clear();
        m_Now = 0.0f;
        m_EndTime = 0.0f;
        m_Fade = 0.0f;
        m_TotalDist = 0.0f;
        m_Emitting = false;
        m_Frozen = false;
    }

    void RibbonTrailBuilder::AddSample(float t, const glm::vec3& root, const glm::vec3& tip) {
        if (!m_Samples.empty()) {
            m_TotalDist += glm::length(tip - m_Samples.back().Tip);
        }
        m_Samples.push_back({ t, root, tip, m_TotalDist });
    }

    void RibbonTrailBuilder::ArcFill(const RibbonTrailSample& prev, float t1, const glm::vec3& root1, const glm::vec3& tip1) {
        const glm::vec3 v0 = prev.Tip - prev.Root;
        const glm::vec3 v1 = tip1 - root1;
        const float l0 = glm::length(v0);
        const float l1 = glm::length(v1);
        if (l0 < 1e-6f || l1 < 1e-6f) return;

        const glm::vec3 n0 = v0 / l0;
        const glm::vec3 n1 = v1 / l1;
        const float ang = std::acos(std::clamp(glm::dot(n0, n1), -1.0f, 1.0f));
        const int k = std::min(kArcMaxSub, static_cast<int>(std::ceil(ang / kArcStepRad)));
        if (k < 2) return;

        const float s = std::sin(ang);
        for (int j = 1; j < k; ++j) {
            const float w = static_cast<float>(j) / static_cast<float>(k);
            glm::vec3 n;
            if (s > 1e-3f) {
                n = n0 * (std::sin((1.0f - w) * ang) / s) + n1 * (std::sin(w * ang) / s);
            } else {
                n = glm::mix(n0, n1, w);
                const float ml = glm::length(n);
                if (ml > 1e-6f) n /= ml;
            }
            const glm::vec3 grip = glm::mix(prev.Root, root1, w);
            const float len = l0 + (l1 - l0) * w;
            AddSample(prev.Time + (t1 - prev.Time) * w, grip, grip + n * len);
        }
    }

    void RibbonTrailBuilder::Update(float dt, bool emitting, const glm::vec3& rootPos, const glm::vec3& tipPos, float lifetime) {
        m_Lifetime = std::max(0.02f, lifetime);
        m_Now += std::max(0.0f, dt);

        if (emitting && !m_Emitting) {
            m_Samples.clear();
            m_Frozen = false;
            m_Fade = 0.0f;
            m_TotalDist = 0.0f;
        } else if (!emitting && m_Emitting) {
            m_Frozen = true;
            m_Fade = 0.0f;
            m_EndTime = std::max(0.0f, m_Now - std::max(0.0f, dt));
        }
        m_Emitting = emitting;

        if (m_Emitting && !m_Frozen) {
            if (!m_Samples.empty()) {
                ArcFill(m_Samples.back(), m_Now, rootPos, tipPos);
            }
            AddSample(m_Now, rootPos, tipPos);
            while (m_Samples.size() > 2 && m_Samples[1].Time < m_Now - m_Lifetime) {
                m_Samples.erase(m_Samples.begin());
            }
        } else if (m_Frozen) {
            m_Fade = std::min(1.0f, (m_Now - m_EndTime) / m_Lifetime);
        }
    }

    float RibbonTrailBuilder::SampleUAt(float t) const {
        if (m_Samples.empty()) return 0.0f;
        if (t <= m_Samples.front().Time) return m_Samples.front().Distance / kSweepMeters;
        for (size_t i = 1; i < m_Samples.size(); ++i) {
            const auto& b = m_Samples[i];
            if (t <= b.Time) {
                const auto& a = m_Samples[i - 1];
                const float w = (t - a.Time) / std::max(1e-6f, b.Time - a.Time);
                return (a.Distance + (b.Distance - a.Distance) * w) / kSweepMeters;
            }
        }
        return m_Samples.back().Distance / kSweepMeters;
    }

    float RibbonTrailBuilder::GetHeadU() const {
        return SampleUAt(m_Frozen ? m_EndTime : m_Now);
    }

    float RibbonTrailBuilder::GetTailU() const {
        const float at = m_Frozen ? m_EndTime : m_Now;
        return SampleUAt(at - m_Lifetime);
    }

    bool RibbonTrailBuilder::IsVisible() const {
        return m_Samples.size() > 1 && (GetHeadU() - GetTailU()) > 0.0005f && m_Fade < 1.0f;
    }

    void RibbonTrailBuilder::BuildGeometry(float width, float reach, std::vector<RibbonTrailVertex>& outVerts, std::vector<uint32_t>& outIndices) const {
        outVerts.clear();
        outIndices.clear();
        if (m_Samples.size() < 2) return;

        outVerts.reserve(m_Samples.size() * 2);
        outIndices.reserve((m_Samples.size() - 1) * 6);

        for (size_t i = 0; i < m_Samples.size(); ++i) {
            const auto& s = m_Samples[i];
            const float u = s.Distance / kSweepMeters;
            const glm::vec3 inner = s.Tip + (s.Root - s.Tip) * width;
            const glm::vec3 outer = s.Root + (s.Tip - s.Root) * reach;
            outVerts.push_back({ inner, { u, 0.0f }, s.Distance });
            outVerts.push_back({ outer, { u, 1.0f }, s.Distance });

            if (i + 1 < m_Samples.size()) {
                const uint32_t base = static_cast<uint32_t>(i * 2);
                outIndices.push_back(base + 0);
                outIndices.push_back(base + 1);
                outIndices.push_back(base + 2);
                outIndices.push_back(base + 1);
                outIndices.push_back(base + 3);
                outIndices.push_back(base + 2);
            }
        }
    }

} // namespace Engivix
