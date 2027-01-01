#include "Engivix/Core/ScalabilityManager.h"
#include "Engivix/Core/RenderPipeline.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/PostProcess.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Core/Log.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <algorithm>

namespace Engivix {

    ScalabilityManager& ScalabilityManager::Get() {
        static ScalabilityManager instance;
        return instance;
    }

    ScalabilityManager::ScalabilityManager() {
        SetDefaults();
    }

    void ScalabilityManager::Init(const std::string& configFilePath) {
        if (!configFilePath.empty()) {
            m_ConfigFilePath = configFilePath;
        }

        std::error_code ec;
        if (std::filesystem::exists(m_ConfigFilePath, ec) && !ec) {
            LoadConfig(m_ConfigFilePath);
        } else {
            SetDefaults();
            SaveConfig(m_ConfigFilePath);
        }
    }

    void ScalabilityManager::Shutdown() {
        SaveConfig(m_ConfigFilePath);
    }

    void ScalabilityManager::SetDefaults() {
        m_Profiles.clear();
        m_AvailablePlatforms = { "PC", "SteamDeck", "Console" };
        m_ActivePlatform = "PC";
        m_CurrentQualityLevel = EQualityLevel::Epic;

        // ── PC Profile ────────────────────────────────────────────────────────
        {
            PlatformScalabilityProfile pc;
            // Low
            pc.Levels[(int)EQualityLevel::Low] = {
                512,    // ShadowMapResolution
                1,      // CascadeCount
                false,  // SSGIEnabled
                2,      // SSGIRays
                4,      // SSGISteps
                false,  // SSREnabled
                12,     // SSRSteps
                1.6f,   // LODBias
                false,  // TAAEnabled
                false,  // SSAOEnabled
                false   // BloomEnabled
            };
            // Medium
            pc.Levels[(int)EQualityLevel::Medium] = {
                1024,   // ShadowMapResolution
                2,      // CascadeCount
                false,  // SSGIEnabled
                4,      // SSGIRays
                6,      // SSGISteps
                true,   // SSREnabled
                20,     // SSRSteps
                1.25f,  // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // High
            pc.Levels[(int)EQualityLevel::High] = {
                2048,   // ShadowMapResolution
                3,      // CascadeCount
                true,   // SSGIEnabled
                4,      // SSGIRays
                8,      // SSGISteps
                true,   // SSREnabled
                32,     // SSRSteps
                1.0f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Epic
            pc.Levels[(int)EQualityLevel::Epic] = {
                2048,   // ShadowMapResolution
                4,      // CascadeCount
                true,   // SSGIEnabled
                8,      // SSGIRays
                8,      // SSGISteps
                true,   // SSREnabled
                48,     // SSRSteps
                0.8f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Cinematic
            pc.Levels[(int)EQualityLevel::Cinematic] = {
                4096,   // ShadowMapResolution
                4,      // CascadeCount
                true,   // SSGIEnabled
                16,     // SSGIRays
                16,     // SSGISteps
                true,   // SSREnabled
                64,     // SSRSteps
                0.5f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            m_Profiles["PC"] = pc;
        }

        // ── SteamDeck Profile ─────────────────────────────────────────────────
        {
            PlatformScalabilityProfile deck;
            // Low
            deck.Levels[(int)EQualityLevel::Low] = {
                512,    // ShadowMapResolution
                1,      // CascadeCount
                false,  // SSGIEnabled
                2,      // SSGIRays
                4,      // SSGISteps
                false,  // SSREnabled
                10,     // SSRSteps
                1.8f,   // LODBias
                false,  // TAAEnabled
                false,  // SSAOEnabled
                false   // BloomEnabled
            };
            // Medium
            deck.Levels[(int)EQualityLevel::Medium] = {
                512,    // ShadowMapResolution
                2,      // CascadeCount
                false,  // SSGIEnabled
                2,      // SSGIRays
                4,      // SSGISteps
                false,  // SSREnabled
                16,     // SSRSteps
                1.4f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // High
            deck.Levels[(int)EQualityLevel::High] = {
                1024,   // ShadowMapResolution
                2,      // CascadeCount
                false,  // SSGIEnabled
                4,      // SSGIRays
                6,      // SSGISteps
                true,   // SSREnabled
                24,     // SSRSteps
                1.0f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Epic
            deck.Levels[(int)EQualityLevel::Epic] = {
                1024,   // ShadowMapResolution
                3,      // CascadeCount
                true,   // SSGIEnabled
                4,      // SSGIRays
                8,      // SSGISteps
                true,   // SSREnabled
                32,     // SSRSteps
                0.9f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Cinematic
            deck.Levels[(int)EQualityLevel::Cinematic] = {
                2048,   // ShadowMapResolution
                4,      // CascadeCount
                true,   // SSGIEnabled
                8,      // SSGIRays
                8,      // SSGISteps
                true,   // SSREnabled
                48,     // SSRSteps
                0.7f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            m_Profiles["SteamDeck"] = deck;
        }

        // ── Console Profile ───────────────────────────────────────────────────
        {
            PlatformScalabilityProfile cons;
            // Low
            cons.Levels[(int)EQualityLevel::Low] = {
                1024,   // ShadowMapResolution
                2,      // CascadeCount
                false,  // SSGIEnabled
                4,      // SSGIRays
                4,      // SSGISteps
                false,  // SSREnabled
                16,     // SSRSteps
                1.4f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Medium
            cons.Levels[(int)EQualityLevel::Medium] = {
                1024,   // ShadowMapResolution
                2,      // CascadeCount
                false,  // SSGIEnabled
                4,      // SSGIRays
                6,      // SSGISteps
                true,   // SSREnabled
                24,     // SSRSteps
                1.2f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // High
            cons.Levels[(int)EQualityLevel::High] = {
                2048,   // ShadowMapResolution
                3,      // CascadeCount
                true,   // SSGIEnabled
                4,      // SSGIRays
                8,      // SSGISteps
                true,   // SSREnabled
                32,     // SSRSteps
                1.0f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Epic
            cons.Levels[(int)EQualityLevel::Epic] = {
                2048,   // ShadowMapResolution
                4,      // CascadeCount
                true,   // SSGIEnabled
                8,      // SSGIRays
                8,      // SSGISteps
                true,   // SSREnabled
                48,     // SSRSteps
                0.8f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            // Cinematic
            cons.Levels[(int)EQualityLevel::Cinematic] = {
                4096,   // ShadowMapResolution
                4,      // CascadeCount
                true,   // SSGIEnabled
                16,     // SSGIRays
                16,     // SSGISteps
                true,   // SSREnabled
                64,     // SSRSteps
                0.5f,   // LODBias
                true,   // TAAEnabled
                true,   // SSAOEnabled
                true    // BloomEnabled
            };
            m_Profiles["Console"] = cons;
        }
    }

    void ScalabilityManager::SetActivePlatform(const std::string& platform) {
        if (m_Profiles.find(platform) != m_Profiles.end()) {
            m_ActivePlatform = platform;
        } else {
            ENG_CORE_WARN("ScalabilityManager: Platform '{}' not found, defaulting to 'PC'", platform);
            m_ActivePlatform = "PC";
        }
    }

    const ScalabilityQualitySettings& ScalabilityManager::GetCurrentSettings() const {
        return GetSettings(m_ActivePlatform, m_CurrentQualityLevel);
    }

    const ScalabilityQualitySettings& ScalabilityManager::GetSettings(const std::string& platform, EQualityLevel level) const {
        auto pIt = m_Profiles.find(platform);
        if (pIt != m_Profiles.end()) {
            auto lIt = pIt->second.Levels.find((int)level);
            if (lIt != pIt->second.Levels.end()) {
                return lIt->second;
            }
        }
        return m_FallbackSettings;
    }

    void ScalabilityManager::SetSettings(const std::string& platform, EQualityLevel level, const ScalabilityQualitySettings& settings) {
        m_Profiles[platform].Levels[(int)level] = settings;
    }

    void ScalabilityManager::ApplyQualityLevel(EQualityLevel level, RenderPipeline& pipeline, Scene* scene) {
        m_CurrentQualityLevel = level;
        const auto& settings = GetCurrentSettings();

        // 1. Shadow Map Resolution
        pipeline.SetShadowMapResolution(settings.ShadowMapResolution);

        // 2. Cascade Count
        pipeline.SetCascadeCount(settings.CascadeCount);
        Renderer3D::SetCSMCascadeCount(settings.CascadeCount);

        // 3. LOD Bias
        pipeline.SetLODBias(settings.LODBias);
        Renderer3D::SetLODBias(settings.LODBias);

        // 4. Post Processing
        if (auto pp = pipeline.GetPostProcess()) {
            pp->SetSSGIEnabled(settings.SSGIEnabled);
            pp->SetSSGIRays(settings.SSGIRays);
            pp->SetSSGISteps(settings.SSGISteps);

            pp->SetSSREnabled(settings.SSREnabled);
            pp->SetSSRSteps(settings.SSRSteps);

            pp->SetTAAEnabled(settings.TAAEnabled);
            pp->SetSSAOEnabled(settings.SSAOEnabled);
            pp->SetBloomEnabled(settings.BloomEnabled);
        }

        // 5. If Scene provided, apply to PostProcessVolumeComponent caps
        if (scene) {
            auto ppView = scene->GetRegistry().view<PostProcessVolumeComponent>();
            for (auto entity : ppView) {
                auto& pp = ppView.get<PostProcessVolumeComponent>(entity);
                if (!settings.BloomEnabled) pp.BloomEnabled = false;
                if (!settings.SSAOEnabled) pp.SSAOEnabled = false;
                if (!settings.SSREnabled) pp.SSREnabled = false;
                pp.SSRSteps = std::min(pp.SSRSteps, settings.SSRSteps);
            }
        }

        ENG_CORE_INFO("ScalabilityManager: Applied Quality '{}' on Platform '{}' (Shadows: {}px, Cascades: {}, SSGI: {}, SSR: {} steps, LOD Bias: {:.2f})",
                      QualityLevelToString(level), m_ActivePlatform, settings.ShadowMapResolution, settings.CascadeCount,
                      settings.SSGIEnabled ? "ON" : "OFF", settings.SSRSteps, settings.LODBias);
    }

    void ScalabilityManager::ApplyCurrentQuality(RenderPipeline& pipeline, Scene* scene) {
        ApplyQualityLevel(m_CurrentQualityLevel, pipeline, scene);
    }

    std::string ScalabilityManager::QualityLevelToString(EQualityLevel level) {
        switch (level) {
            case EQualityLevel::Low:       return "Low";
            case EQualityLevel::Medium:    return "Medium";
            case EQualityLevel::High:      return "High";
            case EQualityLevel::Epic:      return "Epic";
            case EQualityLevel::Cinematic: return "Cinematic";
        }
        return "Epic";
    }

    EQualityLevel ScalabilityManager::StringToQualityLevel(const std::string& str) {
        if (str == "Low")       return EQualityLevel::Low;
        if (str == "Medium")    return EQualityLevel::Medium;
        if (str == "High")      return EQualityLevel::High;
        if (str == "Epic")      return EQualityLevel::Epic;
        if (str == "Cinematic") return EQualityLevel::Cinematic;
        return EQualityLevel::Epic;
    }

    bool ScalabilityManager::LoadConfig(const std::string& configFilePath) {
        std::string finalPath = configFilePath.empty() ? m_ConfigFilePath : configFilePath;
        std::error_code ec;
        if (!std::filesystem::exists(finalPath, ec) || ec) {
            ENG_CORE_WARN("ScalabilityManager: Config file '{}' not found, loading defaults.", finalPath);
            SetDefaults();
            return false;
        }

        try {
            std::ifstream file(finalPath);
            if (!file.is_open()) return false;

            nlohmann::json root = nlohmann::json::parse(file);
            m_ActivePlatform = root.value("active_platform", "PC");
            std::string qStr = root.value("quality_level", "Epic");
            m_CurrentQualityLevel = StringToQualityLevel(qStr);

            if (root.contains("platforms") && root["platforms"].is_object()) {
                m_Profiles.clear();
                for (auto& [platformName, platformJson] : root["platforms"].items()) {
                    if (!platformJson.is_object()) continue;
                    PlatformScalabilityProfile profile;
                    for (int l = 0; l <= 4; l++) {
                        std::string lvlName = QualityLevelToString((EQualityLevel)l);
                        if (platformJson.contains(lvlName) && platformJson[lvlName].is_object()) {
                            const auto& j = platformJson[lvlName];
                            ScalabilityQualitySettings s;
                            s.ShadowMapResolution = j.value("ShadowMapResolution", 2048u);
                            s.CascadeCount        = j.value("CascadeCount", 4);
                            s.SSGIEnabled         = j.value("SSGIEnabled", true);
                            s.SSGIRays            = j.value("SSGIRays", 8);
                            s.SSGISteps           = j.value("SSGISteps", 8);
                            s.SSREnabled          = j.value("SSREnabled", true);
                            s.SSRSteps            = j.value("SSRSteps", 32);
                            s.LODBias             = j.value("LODBias", 1.0f);
                            s.TAAEnabled          = j.value("TAAEnabled", true);
                            s.SSAOEnabled         = j.value("SSAOEnabled", true);
                            s.BloomEnabled        = j.value("BloomEnabled", true);
                            profile.Levels[l] = s;
                        }
                    }
                    m_Profiles[platformName] = profile;
                }
            }
            ENG_CORE_INFO("ScalabilityManager: Loaded configuration from '{}' (Platform: {}, Quality: {})",
                          finalPath, m_ActivePlatform, QualityLevelToString(m_CurrentQualityLevel));
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("ScalabilityManager: Failed to parse '{}': {}", finalPath, e.what());
            SetDefaults();
            return false;
        }
    }

    bool ScalabilityManager::SaveConfig(const std::string& configFilePath) {
        std::string finalPath = configFilePath.empty() ? m_ConfigFilePath : configFilePath;
        try {
            std::filesystem::path p(finalPath);
            if (p.has_parent_path()) {
                std::filesystem::create_directories(p.parent_path());
            }

            nlohmann::json root;
            root["active_platform"] = m_ActivePlatform;
            root["quality_level"] = QualityLevelToString(m_CurrentQualityLevel);

            nlohmann::json platformsJson = nlohmann::json::object();
            for (const auto& [platformName, profile] : m_Profiles) {
                nlohmann::json platformJson = nlohmann::json::object();
                for (int l = 0; l <= 4; l++) {
                    EQualityLevel ql = (EQualityLevel)l;
                    auto it = profile.Levels.find(l);
                    if (it != profile.Levels.end()) {
                        const auto& s = it->second;
                        nlohmann::json lvlJson;
                        lvlJson["ShadowMapResolution"] = s.ShadowMapResolution;
                        lvlJson["CascadeCount"]        = s.CascadeCount;
                        lvlJson["SSGIEnabled"]         = s.SSGIEnabled;
                        lvlJson["SSGIRays"]            = s.SSGIRays;
                        lvlJson["SSGISteps"]           = s.SSGISteps;
                        lvlJson["SSREnabled"]          = s.SSREnabled;
                        lvlJson["SSRSteps"]            = s.SSRSteps;
                        lvlJson["LODBias"]             = s.LODBias;
                        lvlJson["TAAEnabled"]          = s.TAAEnabled;
                        lvlJson["SSAOEnabled"]         = s.SSAOEnabled;
                        lvlJson["BloomEnabled"]        = s.BloomEnabled;
                        platformJson[QualityLevelToString(ql)] = lvlJson;
                    }
                }
                platformsJson[platformName] = platformJson;
            }
            root["platforms"] = platformsJson;

            std::ofstream file(finalPath);
            if (!file.is_open()) return false;
            file << root.dump(4);
            ENG_CORE_INFO("ScalabilityManager: Saved configuration to '{}'", finalPath);
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("ScalabilityManager: Failed to write '{}': {}", finalPath, e.what());
            return false;
        }
    }

}
