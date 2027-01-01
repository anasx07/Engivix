#include "Engivix/Physics/PhysicalMaterial.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Physics/PhysicsWorld.h"
#include <fstream>
#include <cmath>
#include <vector>
#include <algorithm>
#include <filesystem>
#include <random>
#include <cstring>
#include <array>
#include <string_view>
#include <nlohmann/json.hpp>

namespace Engivix {

    namespace {

#pragma pack(push, 1)
        struct WavHeader {
            char riff[4] = { 'R', 'I', 'F', 'F' };
            uint32_t chunkSize = 0;
            char wave[4] = { 'W', 'A', 'V', 'E' };
            char fmt[4] = { 'f', 'm', 't', ' ' };
            uint32_t subchunk1Size = 16;
            uint16_t audioFormat = 1; // PCM
            uint16_t numChannels = 1; // Mono
            uint32_t sampleRate = 44100;
            uint32_t byteRate = 44100 * 1 * 2;
            uint16_t blockAlign = 1 * 2;
            uint16_t bitsPerSample = 16;
            char data[4] = { 'd', 'a', 't', 'a' };
            uint32_t subchunk2Size = 0;
        };
#pragma pack(pop)

        void WriteWavFile(const std::string& filepath, const std::vector<int16_t>& samples, uint32_t sampleRate = 44100) {
            std::filesystem::path p(filepath);
            if (p.has_parent_path()) {
                std::error_code ec;
                std::filesystem::create_directories(p.parent_path(), ec);
            }

            WavHeader header;
            header.sampleRate = sampleRate;
            header.byteRate = sampleRate * header.numChannels * (header.bitsPerSample / 8);
            header.blockAlign = header.numChannels * (header.bitsPerSample / 8);
            header.subchunk2Size = static_cast<uint32_t>(samples.size() * sizeof(int16_t));
            header.chunkSize = 36 + header.subchunk2Size;

            std::ofstream out(filepath, std::ios::binary);
            if (!out) return;
            out.write(reinterpret_cast<const char*>(&header), sizeof(header));
            out.write(reinterpret_cast<const char*>(samples.data()), samples.size() * sizeof(int16_t));
        }

        constexpr float PI = 3.14159265358979323846f;

        std::vector<int16_t> GenerateWoodImpact(float duration = 0.22f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(1337);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 24.0f);
                float s1 = std::sin(2.0f * PI * 180.0f * t);
                float s2 = 0.45f * std::sin(2.0f * PI * 95.0f * t);
                float noise = dist(rng) * std::exp(-t * 80.0f) * 0.25f;
                float val = (s1 + s2 + noise) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 30000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateStoneImpact(float duration = 0.25f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(2024);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 28.0f);
                float s1 = std::sin(2.0f * PI * 480.0f * t);
                float s2 = 0.5f * std::sin(2.0f * PI * 960.0f * t);
                float click = dist(rng) * std::exp(-t * 120.0f) * 0.6f;
                float val = (s1 * 0.7f + s2 * 0.4f + click) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 31000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateMetalImpact(float duration = 0.45f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(404);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 9.0f);
                float s1 = std::sin(2.0f * PI * 880.0f * t);
                float s2 = 0.6f * std::sin(2.0f * PI * 1420.0f * t);
                float s3 = 0.35f * std::sin(2.0f * PI * 2250.0f * t);
                float transient = dist(rng) * std::exp(-t * 100.0f) * 0.35f;
                float val = (s1 * 0.5f + s2 * 0.3f + s3 * 0.2f + transient) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 30000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateDirtImpact(float duration = 0.20f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(555);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 30.0f);
                float s1 = std::sin(2.0f * PI * 110.0f * t);
                float noise = dist(rng) * std::exp(-t * 40.0f) * 0.7f;
                float val = (s1 * 0.6f + noise * 0.5f) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 28000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateWoodStoneImpact(float duration = 0.24f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(777);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 24.0f);
                float wood = std::sin(2.0f * PI * 180.0f * t) * 0.6f;
                float stone = std::sin(2.0f * PI * 520.0f * t) * 0.5f;
                float click = dist(rng) * std::exp(-t * 90.0f) * 0.4f;
                float val = (wood + stone + click) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 30000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateWoodMetalImpact(float duration = 0.32f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float envWood = std::exp(-t * 22.0f);
                float envMetal = std::exp(-t * 12.0f);
                float wood = std::sin(2.0f * PI * 170.0f * t) * envWood * 0.6f;
                float metal = (std::sin(2.0f * PI * 920.0f * t) + 0.4f * std::sin(2.0f * PI * 1550.0f * t)) * envMetal * 0.5f;
                float val = wood + metal;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 30000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateWoodDirtImpact(float duration = 0.22f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(888);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 26.0f);
                float wood = std::sin(2.0f * PI * 140.0f * t) * 0.6f;
                float dirt = dist(rng) * std::exp(-t * 40.0f) * 0.5f;
                float val = (wood + dirt) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 28000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateMetalStoneImpact(float duration = 0.35f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(999);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 14.0f);
                float s1 = std::sin(2.0f * PI * 750.0f * t) * 0.5f;
                float s2 = std::sin(2.0f * PI * 1350.0f * t) * 0.4f;
                float click = dist(rng) * std::exp(-t * 100.0f) * 0.5f;
                float val = (s1 + s2 + click) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 31000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateWoodFootstep(float duration = 0.14f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(1234);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 36.0f);
                float f1 = std::sin(2.0f * PI * 220.0f * t);
                float f2 = 0.4f * std::sin(2.0f * PI * 440.0f * t);
                float click = dist(rng) * std::exp(-t * 110.0f) * 0.45f;
                float val = (f1 + f2 + click) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 28000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateStoneFootstep(float duration = 0.13f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(2345);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 46.0f);
                float f1 = std::sin(2.0f * PI * 540.0f * t);
                float f2 = 0.45f * std::sin(2.0f * PI * 1120.0f * t);
                float snap = dist(rng) * std::exp(-t * 140.0f) * 0.65f;
                float val = (f1 * 0.6f + f2 * 0.4f + snap) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 29000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateMetalFootstep(float duration = 0.18f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(3456);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 22.0f);
                float f1 = std::sin(2.0f * PI * 840.0f * t) * 0.5f;
                float f2 = std::sin(2.0f * PI * 1680.0f * t) * 0.35f;
                float f3 = std::sin(2.0f * PI * 2420.0f * t) * 0.2f;
                float ping = dist(rng) * std::exp(-t * 120.0f) * 0.4f;
                float val = (f1 + f2 + f3 + ping) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 29000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateDirtFootstep(float duration = 0.16f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(4567);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 26.0f);
                float f1 = std::sin(2.0f * PI * 115.0f * t) * 0.55f;
                float crunch = dist(rng) * std::exp(-t * 42.0f) * 0.75f;
                float val = (f1 + crunch) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 26000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateWaterFootstep(float duration = 0.20f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(5678);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 18.0f);
                float freq = 320.0f * (1.0f - t * 3.5f);
                float f1 = std::sin(2.0f * PI * std::max(120.0f, freq) * t) * 0.6f;
                float splash = dist(rng) * std::exp(-t * 30.0f) * 0.5f;
                float val = (f1 + splash) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 27000.0f);
            }
            return samples;
        }

        std::vector<int16_t> GenerateDefaultFootstep(float duration = 0.15f, uint32_t sampleRate = 44100) {
            size_t numSamples = static_cast<size_t>(duration * sampleRate);
            std::vector<int16_t> samples(numSamples);
            std::mt19937 rng(6789);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);

            for (size_t i = 0; i < numSamples; ++i) {
                float t = static_cast<float>(i) / sampleRate;
                float env = std::exp(-t * 32.0f);
                float f1 = std::sin(2.0f * PI * 180.0f * t) * 0.6f;
                float click = dist(rng) * std::exp(-t * 90.0f) * 0.45f;
                float val = (f1 + click) * env;
                val = std::clamp(val, -1.0f, 1.0f);
                samples[i] = static_cast<int16_t>(val * 27000.0f);
            }
            return samples;
        }

    } // anonymous namespace

    std::string PhysicalSurfaceToString(EPhysicalSurface surface) {
        switch (surface) {
            case EPhysicalSurface::Default: return "Default";
            case EPhysicalSurface::Wood:    return "Wood";
            case EPhysicalSurface::Stone:   return "Stone";
            case EPhysicalSurface::Metal:   return "Metal";
            case EPhysicalSurface::Dirt:    return "Dirt";
            case EPhysicalSurface::Flesh:   return "Flesh";
            case EPhysicalSurface::Glass:   return "Glass";
            case EPhysicalSurface::Water:   return "Water";
            default:                        return "Default";
        }
    }

    EPhysicalSurface StringToPhysicalSurface(const std::string& str) {
        if (str == "Wood")    return EPhysicalSurface::Wood;
        if (str == "Stone")   return EPhysicalSurface::Stone;
        if (str == "Metal")   return EPhysicalSurface::Metal;
        if (str == "Dirt")    return EPhysicalSurface::Dirt;
        if (str == "Flesh")   return EPhysicalSurface::Flesh;
        if (str == "Glass")   return EPhysicalSurface::Glass;
        if (str == "Water")   return EPhysicalSurface::Water;
        return EPhysicalSurface::Default;
    }

    PhysicalImpactMatrix& PhysicalImpactMatrix::Get() {
        static PhysicalImpactMatrix instance;
        return instance;
    }

    PhysicalImpactMatrix::PhysicalImpactMatrix() {
        ResetDefaults();
    }

    void PhysicalImpactMatrix::ResetDefaults() {
        m_Matrix.clear();

        m_DefaultCue.SoundPath = "EngineContent/Sounds/Impact_Wood.wav";
        m_DefaultCue.BaseVolume = 1.0f;
        m_DefaultCue.BasePitch = 1.0f;
        m_DefaultCue.PitchVariation = 0.05f;

        // Wood combinations
        SetImpactCue(EPhysicalSurface::Wood, EPhysicalSurface::Wood,
            { "EngineContent/Sounds/Impact_Wood.wav", 1.0f, 1.0f, 0.05f });
        SetImpactCue(EPhysicalSurface::Wood, EPhysicalSurface::Stone,
            { "EngineContent/Sounds/Impact_Wood_Stone.wav", 1.0f, 1.0f, 0.05f });
        SetImpactCue(EPhysicalSurface::Wood, EPhysicalSurface::Metal,
            { "EngineContent/Sounds/Impact_Wood_Metal.wav", 1.0f, 1.0f, 0.05f });
        SetImpactCue(EPhysicalSurface::Wood, EPhysicalSurface::Dirt,
            { "EngineContent/Sounds/Impact_Wood_Dirt.wav", 0.9f, 0.95f, 0.05f });

        // Stone combinations
        SetImpactCue(EPhysicalSurface::Stone, EPhysicalSurface::Stone,
            { "EngineContent/Sounds/Impact_Stone.wav", 1.0f, 1.0f, 0.05f });
        SetImpactCue(EPhysicalSurface::Stone, EPhysicalSurface::Metal,
            { "EngineContent/Sounds/Impact_Metal_Stone.wav", 1.0f, 1.0f, 0.05f });
        SetImpactCue(EPhysicalSurface::Stone, EPhysicalSurface::Dirt,
            { "EngineContent/Sounds/Impact_Dirt.wav", 0.85f, 0.9f, 0.05f });

        // Metal combinations
        SetImpactCue(EPhysicalSurface::Metal, EPhysicalSurface::Metal,
            { "EngineContent/Sounds/Impact_Metal.wav", 1.0f, 1.0f, 0.05f });
        SetImpactCue(EPhysicalSurface::Metal, EPhysicalSurface::Dirt,
            { "EngineContent/Sounds/Impact_Dirt.wav", 0.85f, 0.9f, 0.05f });

        // Dirt combinations
        SetImpactCue(EPhysicalSurface::Dirt, EPhysicalSurface::Dirt,
            { "EngineContent/Sounds/Impact_Dirt.wav", 0.8f, 0.9f, 0.05f });

        // Flesh / Glass / Water fallbacks
        SetImpactCue(EPhysicalSurface::Glass, EPhysicalSurface::Glass,
            { "EngineContent/Sounds/Impact_Stone.wav", 1.0f, 1.25f, 0.05f });
        SetImpactCue(EPhysicalSurface::Flesh, EPhysicalSurface::Stone,
            { "EngineContent/Sounds/Impact_Dirt.wav", 0.9f, 0.85f, 0.05f });
        SetImpactCue(EPhysicalSurface::Flesh, EPhysicalSurface::Wood,
            { "EngineContent/Sounds/Impact_Dirt.wav", 0.85f, 0.85f, 0.05f });

        // Footstep Cues
        m_FootstepMatrix.clear();
        m_DefaultFootstepCue.SoundPath = "EngineContent/Sounds/Footstep.wav";
        m_DefaultFootstepCue.BaseVolume = 0.60f;
        m_DefaultFootstepCue.BasePitch = 1.0f;
        m_DefaultFootstepCue.PitchVariation = 0.08f;

        SetFootstepCue(EPhysicalSurface::Wood,
            { "EngineContent/Sounds/Footstep_Wood.wav", 0.60f, 1.0f, 0.08f });
        SetFootstepCue(EPhysicalSurface::Stone,
            { "EngineContent/Sounds/Footstep_Stone.wav", 0.65f, 1.0f, 0.07f });
        SetFootstepCue(EPhysicalSurface::Metal,
            { "EngineContent/Sounds/Footstep_Metal.wav", 0.70f, 1.0f, 0.06f });
        SetFootstepCue(EPhysicalSurface::Dirt,
            { "EngineContent/Sounds/Footstep_Dirt.wav", 0.55f, 0.95f, 0.09f });
        SetFootstepCue(EPhysicalSurface::Water,
            { "EngineContent/Sounds/Footstep_Water.wav", 0.65f, 1.05f, 0.10f });
        SetFootstepCue(EPhysicalSurface::Flesh,
            { "EngineContent/Sounds/Footstep_Dirt.wav", 0.50f, 0.85f, 0.08f });
        SetFootstepCue(EPhysicalSurface::Glass,
            { "EngineContent/Sounds/Footstep_Stone.wav", 0.60f, 1.25f, 0.05f });
        SetFootstepCue(EPhysicalSurface::Default,
            { "EngineContent/Sounds/Footstep.wav", 0.60f, 1.0f, 0.08f });
    }

    uint16_t PhysicalImpactMatrix::MakePairKey(EPhysicalSurface a, EPhysicalSurface b) {
        uint8_t minS = static_cast<uint8_t>(a) < static_cast<uint8_t>(b) ? static_cast<uint8_t>(a) : static_cast<uint8_t>(b);
        uint8_t maxS = static_cast<uint8_t>(a) > static_cast<uint8_t>(b) ? static_cast<uint8_t>(a) : static_cast<uint8_t>(b);
        return static_cast<uint16_t>((static_cast<uint16_t>(minS) << 8) | static_cast<uint16_t>(maxS));
    }

    void PhysicalImpactMatrix::SetImpactCue(EPhysicalSurface a, EPhysicalSurface b, const PhysicalImpactCue& cue) {
        uint16_t key = MakePairKey(a, b);
        m_Matrix[key] = cue;
    }

    PhysicalImpactCue PhysicalImpactMatrix::GetImpactCue(EPhysicalSurface a, EPhysicalSurface b) const {
        uint16_t key = MakePairKey(a, b);
        auto it = m_Matrix.find(key);
        if (it != m_Matrix.end()) {
            return it->second;
        }

        // Fallback: self-collision of either surface
        if (a != EPhysicalSurface::Default) {
            uint16_t keyA = MakePairKey(a, a);
            auto itA = m_Matrix.find(keyA);
            if (itA != m_Matrix.end()) return itA->second;
        }
        if (b != EPhysicalSurface::Default) {
            uint16_t keyB = MakePairKey(b, b);
            auto itB = m_Matrix.find(keyB);
            if (itB != m_Matrix.end()) return itB->second;
        }

        return m_DefaultCue;
    }

    PhysicalImpactResult PhysicalImpactMatrix::EvaluateImpact(
        EPhysicalSurface a,
        EPhysicalSurface b,
        float relativeVelocity,
        float minVelocity,
        float maxVelocity,
        float volumeScale
    ) const {
        PhysicalImpactResult res;
        if (relativeVelocity < minVelocity) {
            res.ShouldPlay = false;
            return res;
        }

        PhysicalImpactCue cue = GetImpactCue(a, b);
        res.SoundPath = cue.SoundPath;
        res.ShouldPlay = true;

        float range = (maxVelocity > minVelocity) ? (maxVelocity - minVelocity) : 1.0f;
        float t = std::clamp((relativeVelocity - minVelocity) / range, 0.0f, 1.0f);

        // Dynamic Volume scaling: non-linear quadratic ease curve
        float velocityVolume = 0.25f + 0.75f * (t * (2.0f - t));
        res.Volume = std::clamp(velocityVolume * cue.BaseVolume * volumeScale, 0.1f, 1.0f);

        // Subtle pitch rise with collision speed
        res.Pitch = cue.BasePitch * (0.95f + 0.10f * t);

        return res;
    }

    void PhysicalImpactMatrix::SetFootstepCue(EPhysicalSurface surface, const FootstepAudioCue& cue) {
        m_FootstepMatrix[static_cast<uint8_t>(surface)] = cue;
    }

    FootstepAudioCue PhysicalImpactMatrix::GetFootstepCue(EPhysicalSurface surface) const {
        auto it = m_FootstepMatrix.find(static_cast<uint8_t>(surface));
        if (it != m_FootstepMatrix.end()) {
            return it->second;
        }
        return m_DefaultFootstepCue;
    }

    PhysicalImpactResult PhysicalImpactMatrix::EvaluateFootstep(
        EPhysicalSurface surface,
        bool isSprinting,
        float volumeScale
    ) const {
        FootstepAudioCue cue = GetFootstepCue(surface);
        PhysicalImpactResult res;
        res.SoundPath = cue.SoundPath;
        res.ShouldPlay = true;

        // Sprinting adds +35% volume
        float sprintMultiplier = isSprinting ? 1.35f : 1.0f;
        res.Volume = std::clamp(cue.BaseVolume * sprintMultiplier * volumeScale, 0.1f, 1.0f);

        // Random subtle pitch variation around base pitch
        static thread_local std::mt19937 s_Rng(1337);
        const float pitchVar = std::isfinite(cue.PitchVariation) ? std::clamp(cue.PitchVariation, 0.0f, 1.0f) : 0.0f;
        std::uniform_real_distribution<float> pDist(-pitchVar, pitchVar);
        res.Pitch = std::clamp(cue.BasePitch + pDist(s_Rng), 0.5f, 2.0f);

        return res;
    }

    PhysicalImpactResult PhysicalImpactMatrix::EvaluateLanding(
        EPhysicalSurface surface,
        float impactSpeed,
        float volumeScale
    ) const {
        PhysicalImpactResult res;
        if (impactSpeed < 0.5f) {
            res.ShouldPlay = false;
            return res;
        }

        // Landing uses the primary surface self-impact sound with impact-speed scaling
        PhysicalImpactCue impactCue = GetImpactCue(surface, surface);
        res.SoundPath = impactCue.SoundPath;
        res.ShouldPlay = true;

        float t = std::clamp((impactSpeed - 1.0f) / 10.0f, 0.0f, 1.0f);
        res.Volume = std::clamp((0.4f + 0.6f * t) * impactCue.BaseVolume * volumeScale, 0.2f, 1.0f);

        static thread_local std::mt19937 s_Rng(2048);
        const float pitchVar = std::isfinite(impactCue.PitchVariation) ? std::clamp(impactCue.PitchVariation, 0.0f, 1.0f) : 0.0f;
        std::uniform_real_distribution<float> pDist(-pitchVar, pitchVar);
        res.Pitch = std::clamp(impactCue.BasePitch * (0.95f + 0.12f * t) + pDist(s_Rng), 0.5f, 2.0f);

        return res;
    }

    void PhysicalImpactMatrix::EnsureDefaultAudioFilesExist(const std::string& baseDir) {
        if (VFS::IsPakMounted("EngineContent") || VFS::Exists(baseDir + "/Impact_Wood.wav")) {
            return;
        }

        std::filesystem::path dir(baseDir);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);

        struct SoundGen {
            std::string_view filename;
            std::vector<int16_t> (*generator)();
        };

        static constexpr std::array<SoundGen, 14> sounds = {{
            { "Impact_Wood.wav",       []() { return GenerateWoodImpact(); } },
            { "Impact_Stone.wav",      []() { return GenerateStoneImpact(); } },
            { "Impact_Metal.wav",      []() { return GenerateMetalImpact(); } },
            { "Impact_Dirt.wav",       []() { return GenerateDirtImpact(); } },
            { "Impact_Wood_Stone.wav", []() { return GenerateWoodStoneImpact(); } },
            { "Impact_Wood_Metal.wav", []() { return GenerateWoodMetalImpact(); } },
            { "Impact_Wood_Dirt.wav",  []() { return GenerateWoodDirtImpact(); } },
            { "Impact_Metal_Stone.wav",[]() { return GenerateMetalStoneImpact(); } },
            { "Footstep_Wood.wav",     []() { return GenerateWoodFootstep(); } },
            { "Footstep_Stone.wav",    []() { return GenerateStoneFootstep(); } },
            { "Footstep_Metal.wav",    []() { return GenerateMetalFootstep(); } },
            { "Footstep_Dirt.wav",     []() { return GenerateDirtFootstep(); } },
            { "Footstep_Water.wav",    []() { return GenerateWaterFootstep(); } },
            { "Footstep.wav",          []() { return GenerateDefaultFootstep(); } }
        }};

        for (const auto& item : sounds) {
            std::filesystem::path p = dir / item.filename;
            if (!std::filesystem::exists(p)) {
                auto samples = item.generator();
                WriteWavFile(p.string(), samples);
            }
        }
    }

    bool PhysicalImpactMatrix::SaveToFile(const std::string& filePath) const {
        nlohmann::json j;
        j["mappings"] = nlohmann::json::array();
        for (const auto& [key, cue] : m_Matrix) {
            EPhysicalSurface a = static_cast<EPhysicalSurface>((key >> 8) & 0xFF);
            EPhysicalSurface b = static_cast<EPhysicalSurface>(key & 0xFF);
            nlohmann::json entry;
            entry["surfaceA"] = PhysicalSurfaceToString(a);
            entry["surfaceB"] = PhysicalSurfaceToString(b);
            entry["soundPath"] = cue.SoundPath;
            entry["baseVolume"] = cue.BaseVolume;
            entry["basePitch"] = cue.BasePitch;
            entry["pitchVariation"] = cue.PitchVariation;
            j["mappings"].push_back(entry);
        }

        j["footsteps"] = nlohmann::json::array();
        for (const auto& [surfaceKey, cue] : m_FootstepMatrix) {
            EPhysicalSurface surf = static_cast<EPhysicalSurface>(surfaceKey);
            nlohmann::json entry;
            entry["surface"] = PhysicalSurfaceToString(surf);
            entry["soundPath"] = cue.SoundPath;
            entry["baseVolume"] = cue.BaseVolume;
            entry["basePitch"] = cue.BasePitch;
            entry["pitchVariation"] = cue.PitchVariation;
            j["footsteps"].push_back(entry);
        }

        std::filesystem::path p(filePath);
        if (p.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(p.parent_path(), ec);
        }

        std::ofstream out(filePath);
        if (!out) return false;
        out << j.dump(4);
        return true;
    }

    bool PhysicalImpactMatrix::LoadFromFile(const std::string& filePath) {
        if (!std::filesystem::exists(filePath)) return false;
        std::ifstream in(filePath);
        if (!in) return false;

        nlohmann::json j;
        try {
            in >> j;
            if (j.contains("mappings") && j["mappings"].is_array()) {
                for (const auto& entry : j["mappings"]) {
                    if (!entry.is_object()) continue;
                    std::string sA = entry.value("surfaceA", "Default");
                    std::string sB = entry.value("surfaceB", "Default");
                    PhysicalImpactCue cue;
                    cue.SoundPath = entry.value("soundPath", "EngineContent/Sounds/Impact_Wood.wav");
                    cue.BaseVolume = std::clamp(entry.value("baseVolume", 1.0f), 0.0f, 4.0f);
                    cue.BasePitch = std::clamp(entry.value("basePitch", 1.0f), 0.1f, 4.0f);
                    cue.PitchVariation = std::clamp(entry.value("pitchVariation", 0.05f), 0.0f, 1.0f);

                    SetImpactCue(StringToPhysicalSurface(sA), StringToPhysicalSurface(sB), cue);
                }
            }

            if (j.contains("footsteps") && j["footsteps"].is_array()) {
                for (const auto& entry : j["footsteps"]) {
                    if (!entry.is_object()) continue;
                    std::string surfName = entry.value("surface", "Default");
                    FootstepAudioCue cue;
                    cue.SoundPath = entry.value("soundPath", "EngineContent/Sounds/Footstep.wav");
                    cue.BaseVolume = std::clamp(entry.value("baseVolume", 0.60f), 0.0f, 4.0f);
                    cue.BasePitch = std::clamp(entry.value("basePitch", 1.0f), 0.1f, 4.0f);
                    cue.PitchVariation = std::clamp(entry.value("pitchVariation", 0.08f), 0.0f, 1.0f);

                    SetFootstepCue(StringToPhysicalSurface(surfName), cue);
                }
            }

            return true;
        } catch (...) {
            return false;
        }
    }

    EPhysicalSurface DetectSurfaceAtPosition(
        Scene* scene,
        const glm::vec3& worldPos,
        float rayDistance,
        uint32_t ignoreEntityID,
        Entity* outGroundEntity
    ) {
        if (!scene) return EPhysicalSurface::Default;

        auto* pw = scene->GetPhysicsWorld();
        if (!pw) return EPhysicalSurface::Default;

        glm::vec3 rayStart = worldPos + glm::vec3(0.0f, 0.25f, 0.0f);
        glm::vec3 rayDir = glm::vec3(0.0f, -1.0f, 0.0f);
        HitResult hit = (ignoreEntityID != 0xFFFFFFFF)
            ? pw->RaycastIgnoring(rayStart, rayDir, rayDistance, ignoreEntityID)
            : pw->Raycast(rayStart, rayDir, rayDistance);

        if (hit.Hit && hit.EntityID != ignoreEntityID && hit.EntityID != 0xFFFFFFFF) {
            Entity groundEntity((entt::entity)hit.EntityID, scene);
            if (outGroundEntity) *outGroundEntity = groundEntity;

            if (groundEntity.IsValid()) {
                if (groundEntity.HasComponent<PhysicalMaterialComponent>()) {
                    return groundEntity.GetComponent<PhysicalMaterialComponent>().SurfaceType;
                }

                // Fallback: Inspect TagComponent or Entity Name
                if (groundEntity.HasComponent<TagComponent>()) {
                    std::string tagLower = groundEntity.GetComponent<TagComponent>().Tag;
                    std::transform(tagLower.begin(), tagLower.end(), tagLower.begin(), [](unsigned char c) { return (char)std::tolower(c); });
                    if (tagLower.find("wood") != std::string::npos) return EPhysicalSurface::Wood;
                    if (tagLower.find("stone") != std::string::npos || tagLower.find("rock") != std::string::npos || tagLower.find("stair") != std::string::npos || tagLower.find("terrace") != std::string::npos) return EPhysicalSurface::Stone;
                    if (tagLower.find("metal") != std::string::npos || tagLower.find("steel") != std::string::npos || tagLower.find("iron") != std::string::npos || tagLower.find("ramp") != std::string::npos) return EPhysicalSurface::Metal;
                    if (tagLower.find("dirt") != std::string::npos || tagLower.find("ground") != std::string::npos || tagLower.find("soil") != std::string::npos || tagLower.find("grass") != std::string::npos || tagLower.find("floor") != std::string::npos) return EPhysicalSurface::Dirt;
                    if (tagLower.find("water") != std::string::npos) return EPhysicalSurface::Water;
                }
            }
        }

        return EPhysicalSurface::Default;
    }

} // namespace Engivix
