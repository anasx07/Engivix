#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <cstdint>

namespace Engivix {

    class RenderPipeline;
    class Scene;

    enum class EQualityLevel {
        Low = 0,
        Medium = 1,
        High = 2,
        Epic = 3,
        Cinematic = 4
    };

    struct ScalabilityQualitySettings {
        uint32_t ShadowMapResolution = 2048;
        int CascadeCount = 4;
        bool SSGIEnabled = true;
        int SSGIRays = 8;
        int SSGISteps = 8;
        bool SSREnabled = true;
        int SSRSteps = 32;
        float LODBias = 1.0f;
        bool TAAEnabled = true;
        bool SSAOEnabled = true;
        bool BloomEnabled = true;
    };

    struct PlatformScalabilityProfile {
        std::unordered_map<int, ScalabilityQualitySettings> Levels;
    };

    class ENGIVIX_API ScalabilityManager {
    public:
        static ScalabilityManager& Get();

        void Init(const std::string& configFilePath = "Saved/ScalabilityConfig.json");
        void Shutdown();

        bool LoadConfig(const std::string& configFilePath = "");
        bool SaveConfig(const std::string& configFilePath = "");
        void SetDefaults();

        void SetActivePlatform(const std::string& platform);
        const std::string& GetActivePlatform() const { return m_ActivePlatform; }
        const std::vector<std::string>& GetAvailablePlatforms() const { return m_AvailablePlatforms; }

        void SetQualityLevel(EQualityLevel level) { m_CurrentQualityLevel = level; }
        EQualityLevel GetQualityLevel() const { return m_CurrentQualityLevel; }

        const ScalabilityQualitySettings& GetCurrentSettings() const;
        const ScalabilityQualitySettings& GetSettings(const std::string& platform, EQualityLevel level) const;
        void SetSettings(const std::string& platform, EQualityLevel level, const ScalabilityQualitySettings& settings);

        // Apply quality level to runtime systems
        void ApplyQualityLevel(EQualityLevel level, RenderPipeline& pipeline, Scene* scene = nullptr);
        void ApplyCurrentQuality(RenderPipeline& pipeline, Scene* scene = nullptr);

        static std::string QualityLevelToString(EQualityLevel level);
        static EQualityLevel StringToQualityLevel(const std::string& str);

    private:
        ScalabilityManager();
        ~ScalabilityManager() = default;

        std::string m_ConfigFilePath = "Saved/ScalabilityConfig.json";
        std::string m_ActivePlatform = "PC";
        EQualityLevel m_CurrentQualityLevel = EQualityLevel::Epic;
        std::vector<std::string> m_AvailablePlatforms = { "PC", "SteamDeck", "Console" };
        std::unordered_map<std::string, PlatformScalabilityProfile> m_Profiles;
        ScalabilityQualitySettings m_FallbackSettings;
    };

}
