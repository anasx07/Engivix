#pragma once

#include "Engivix/Core.h"
#include <glm/glm.hpp>
#include <cstdint>
#include <string>
#include <vector>

namespace Engivix {

    enum class ProceduralTexturePreset : uint32_t {
        Sand = 0,
        Stone,
        Cobblestone,
        Asphalt,
        Wood,
        Metal,
        Brick,
        Concrete,
        Grass,
        Marble
    };

    struct ProceduralTextureParams {
        ProceduralTexturePreset Preset = ProceduralTexturePreset::Stone;
        uint32_t Size = 1024;               // 256, 512, 1024, or 2048
        uint32_t Seed = 1337;
        uint32_t TileRepeat = 1;            // Pattern density multiplier (>= 1)
        glm::vec3 Tint = { 1.0f, 1.0f, 1.0f };
        bool UseCustomTint = false;
        float NormalStrength = 1.0f;        // Multiplier on preset normal bump depth
        float RoughnessScale = 1.0f;        // Multiplier on roughness channel
        float Wetness = 0.0f;               // 0..1 adds puddle darkening + low-roughness puddles
        bool GenerateORM = false;           // Also pack R=AO, G=Roughness, B=Metallic
    };

    struct ProceduralTextureMaps {
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::vector<uint8_t> AlbedoRGB;     // Width * Height * 3 (sRGB)
        std::vector<uint8_t> NormalRGB;     // Width * Height * 3 (Tangent-space OpenGL/DX normal)
        std::vector<uint8_t> RoughnessRGB;  // Width * Height * 3 (Linear grayscale)
        std::vector<uint8_t> AORGB;         // Width * Height * 3 (Linear grayscale)
        std::vector<uint8_t> MetallicRGB;   // Width * Height * 3 (Linear grayscale)
        std::vector<uint8_t> ORMRGB;        // Width * Height * 3 (R=AO, G=Rough, B=Metal)
        float AverageRoughness = 0.7f;
        float AverageMetallic = 0.0f;
        bool HasMetallicDetail = false;
    };

    struct ProceduralTextureExportResult {
        bool Success = false;
        std::string Error;
        std::string PresetName;
        uint32_t Width = 0;
        uint32_t Height = 0;
        std::string AlbedoPath;
        std::string NormalPath;
        std::string RoughnessPath;
        std::string AOPath;
        std::string MetallicPath;
        std::string ORMPath;
        float AverageRoughness = 0.7f;
        float AverageMetallic = 0.0f;
    };

    class ENGIVIX_API ProceduralTextureGenerator {
    public:
        static bool ParsePreset(const std::string& name, ProceduralTexturePreset& outPreset);
        static std::string PresetToString(ProceduralTexturePreset preset);
        static std::vector<std::string> GetAvailablePresets();

        // Synthesize seamless, tileable multi-map PBR textures in memory (multithreaded).
        static bool GenerateMaps(const ProceduralTextureParams& params, ProceduralTextureMaps& outMaps);

        // Synthesize and write PNG texture maps (<prefix>_Albedo.png, _Normal.png, _Roughness.png, _AO.png, etc.).
        static ProceduralTextureExportResult GenerateToFiles(
            const ProceduralTextureParams& params,
            const std::string& outputDir,
            const std::string& filePrefix
        );
    };

}
