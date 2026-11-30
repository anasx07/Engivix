#pragma once

#include "Engivix/Core.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include <memory>
#include <string>

namespace Engivix {

    enum class EnvironmentPreset {
        ExteriorDaylight,
        GoldenHourSunset,
        NightMoonlight,
        StudioNeutral,
        OvercastStorm
    };

    struct TimeOfDayAtmosphereState {
        glm::vec3 SunColor = { 1.0f, 0.98f, 0.92f };
        float SunIntensity = 2.5f;
        glm::vec3 SkyTint = { 1.0f, 1.0f, 1.0f };
        glm::vec3 HorizonTint = { 0.95f, 0.98f, 1.0f };
        glm::vec3 CloudsColor = { 1.0f, 1.0f, 1.0f };
        float CloudsDensity = 0.22f;
        float SunElevationDegrees = 45.0f;
        float SunAzimuthDegrees = 35.0f;
        std::string PhaseName = "Daylight";
    };

    class ENGIVIX_API EnvironmentAtmosphereManager {
    public:
        // 1-Click Environment Setup: creates/updates Sun, Sky, PostProcess, and Floor Grid
        static bool CreateEnvironment(std::shared_ptr<Scene> scene, EnvironmentPreset preset = EnvironmentPreset::ExteriorDaylight);

        // Locates primary environment entities in the scene
        static entt::entity FindPrimarySun(std::shared_ptr<Scene> scene);
        static entt::entity FindSkySphere(std::shared_ptr<Scene> scene);
        static entt::entity FindPostProcessVolume(std::shared_ptr<Scene> scene);

        // Computes dynamic physical sky/sun parameters from a Sun forward direction
        static TimeOfDayAtmosphereState CalculateAtmosphereFromSunDirection(const glm::vec3& sunForwardDir);

        // Dynamically updates the SkySphere and DirectionalLight in real-time as the Sun rotates
        static void UpdateDynamicTimeOfDay(std::shared_ptr<Scene> scene, entt::entity sunEntity = entt::null);

        // Directly sets the Sun's Pitch (elevation) and Yaw (azimuth) and synchronizes atmosphere
        static void SetSunAngles(std::shared_ptr<Scene> scene, float pitchDegrees, float yawDegrees);

        // Apply a named preset: "Sunny AAA Day", "Cyberpunk Night", "Golden Hour Sunset", "Horror Fog" (and legacy presets)
        static bool ApplyNamedPreset(std::shared_ptr<Scene> scene, const std::string& presetName);

        // Save and Load PostProcess & Atmosphere profiles (PostProcessProfile.json)
        static bool SavePostProcessProfile(std::shared_ptr<Scene> scene, const std::string& filePath = "");
        static bool LoadPostProcessProfile(std::shared_ptr<Scene> scene, const std::string& filePath = "");
    };

}
