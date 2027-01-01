#pragma once

#include "Engivix/Scene/Components.h"
#include <glm/glm.hpp>
#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Engivix {

    struct ParticleVFXPresetDef {
        std::string Id;
        std::string Label;
        std::string Icon;
        glm::vec4 UiAccent;
        GPUParticleType Type;
        uint32_t MaxParticles;
        float SpawnRate;
        float Lifetime;
        float Size;
        float InitialSpeed;
        float Spread;
        glm::vec3 Gravity;
        float Bounce;
        float CollisionDamping;
        float CollisionThickness;
        bool EnableDepthCollision;
        glm::vec4 ColorStart;
        glm::vec4 ColorEnd;
        bool AddPointLight = false;
        glm::vec3 LightColor = { 1.0f, 0.54f, 0.18f };
        float LightIntensity = 22.0f;
        float LightRadius = 16.0f;
        std::string TexturePath;
        uint32_t FlipbookCols = 1;
        uint32_t FlipbookRows = 1;
        bool BlendFlipbookFrames = true;
    };

    inline const std::vector<ParticleVFXPresetDef>& GetParticleVFXPresets() {
        static const std::vector<ParticleVFXPresetDef> s_Presets = {
            {
                "VFX_TorchFire", "Torch Fire", "light_point", { 1.0f, 0.55f, 0.15f, 1.0f },
                GPUParticleType::Fire, 450, 90.0f, 0.95f, 0.28f, 1.6f, 0.28f,
                { 0.0f, 1.8f, 0.0f }, 0.1f, 0.8f, 0.15f, false,
                { 4.0f, 2.1f, 0.45f, 1.0f }, { 1.8f, 0.25f, 0.03f, 0.0f },
                true, { 1.0f, 0.54f, 0.18f }, 26.0f, 18.0f,
                "EngineContent/Textures/T_Fire_Flipbook.png", 4, 4, true
            },
            {
                "VFX_Campfire", "Campfire", "light_point", { 1.0f, 0.38f, 0.10f, 1.0f },
                GPUParticleType::Fire, 900, 180.0f, 1.25f, 0.36f, 2.2f, 0.45f,
                { 0.0f, 2.4f, 0.0f }, 0.1f, 0.8f, 0.15f, false,
                { 4.5f, 1.8f, 0.30f, 1.0f }, { 1.5f, 0.18f, 0.02f, 0.0f },
                true, { 1.0f, 0.48f, 0.14f }, 36.0f, 22.0f,
                "EngineContent/Textures/T_Fire_Flipbook.png", 4, 4, true
            },
            {
                "VFX_BlueFlame", "Blue Plasma Fire", "light_point", { 0.20f, 0.78f, 1.0f, 1.0f },
                GPUParticleType::Fire, 500, 110.0f, 1.0f, 0.28f, 1.9f, 0.30f,
                { 0.0f, 2.0f, 0.0f }, 0.1f, 0.8f, 0.15f, false,
                { 0.45f, 2.6f, 5.2f, 1.0f }, { 0.08f, 0.35f, 2.2f, 0.0f },
                true, { 0.25f, 0.72f, 1.0f }, 26.0f, 18.0f,
                "EngineContent/Textures/T_Fire_Flipbook.png", 4, 4, true
            },
            {
                "VFX_Sparks", "Sparks Burst", "light_sun", { 1.0f, 0.85f, 0.25f, 1.0f },
                GPUParticleType::Sparks, 300, 140.0f, 0.75f, 0.14f, 7.5f, 0.85f,
                { 0.0f, -9.81f, 0.0f }, 0.55f, 0.85f, 0.25f, true,
                { 3.5f, 2.4f, 0.75f, 1.0f }, { 1.6f, 0.35f, 0.05f, 0.0f },
                false
            },
            {
                "VFX_Smoke", "Thick Smoke", "volume_data", { 0.65f, 0.68f, 0.72f, 1.0f },
                GPUParticleType::Smoke, 350, 60.0f, 3.2f, 0.52f, 1.5f, 0.40f,
                { 0.0f, 0.8f, 0.0f }, 0.0f, 0.5f, 0.25f, false,
                { 0.68f, 0.70f, 0.74f, 0.65f }, { 0.32f, 0.34f, 0.38f, 0.0f },
                false, { 1.0f, 1.0f, 1.0f }, 0.0f, 0.0f,
                "EngineContent/Textures/T_Smoke_Flipbook.png", 4, 4, true
            },
            {
                "VFX_Rain", "Rain", "mat_sphere_sky", { 0.35f, 0.75f, 0.98f, 1.0f },
                GPUParticleType::Rain, 2500, 650.0f, 2.0f, 0.08f, 18.0f, 0.25f,
                { 0.0f, -18.0f, 0.0f }, 0.0f, 0.1f, 0.20f, true,
                { 0.65f, 0.82f, 1.0f, 0.70f }, { 0.45f, 0.65f, 0.95f, 0.0f },
                false
            },
            {
                "VFX_MagicEmbers", "Magic Embers", "lightprobe_cubemap", { 0.82f, 0.38f, 1.0f, 1.0f },
                GPUParticleType::Sparks, 320, 75.0f, 2.2f, 0.12f, 1.4f, 0.95f,
                { 0.0f, 1.2f, 0.0f }, 0.2f, 0.8f, 0.15f, false,
                { 2.8f, 0.85f, 4.8f, 1.0f }, { 0.55f, 0.15f, 1.8f, 0.0f },
                true, { 0.75f, 0.32f, 1.0f }, 18.0f, 14.0f
            }
        };
        return s_Presets;
    }

    inline const ParticleVFXPresetDef* FindParticleVFXPresetById(const std::string& id) {
        for (const auto& p : GetParticleVFXPresets()) {
            if (p.Id == id) return &p;
        }
        return nullptr;
    }

    inline void ApplyParticleVFXPreset(ParticleEmitterComponent& pec, const ParticleVFXPresetDef& preset) {
        pec.Type = preset.Type;
        pec.MaxParticles = preset.MaxParticles;
        pec.SpawnRate = preset.SpawnRate;
        pec.Lifetime = preset.Lifetime;
        pec.Size = preset.Size;
        pec.InitialSpeed = preset.InitialSpeed;
        pec.Spread = preset.Spread;
        pec.Gravity = preset.Gravity;
        pec.Bounce = preset.Bounce;
        pec.CollisionDamping = preset.CollisionDamping;
        pec.CollisionThickness = preset.CollisionThickness;
        pec.EnableDepthCollision = preset.EnableDepthCollision;
        pec.ColorStart = preset.ColorStart;
        pec.ColorEnd = preset.ColorEnd;
        pec.TexturePath = preset.TexturePath;
        pec.FlipbookCols = std::max(1u, preset.FlipbookCols);
        pec.FlipbookRows = std::max(1u, preset.FlipbookRows);
        pec.BlendFlipbookFrames = preset.BlendFlipbookFrames;
        pec.Active = true;
    }

    inline int DetectParticleVFXPresetIndex(const ParticleEmitterComponent& pec) {
        const auto& presets = GetParticleVFXPresets();
        for (size_t i = 0; i < presets.size(); ++i) {
            const auto& p = presets[i];
            if (pec.Type == p.Type &&
                pec.MaxParticles == p.MaxParticles &&
                std::abs(pec.Size - p.Size) < 0.01f &&
                std::abs(pec.Lifetime - p.Lifetime) < 0.05f) {
                return static_cast<int>(i);
            }
        }
        return static_cast<int>(presets.size()); // "Custom"
    }

}
