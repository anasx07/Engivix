#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/Log.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/constants.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>
#include <algorithm>
#include <fstream>
#include <filesystem>
#include <nlohmann/json.hpp>

namespace Engivix {

    entt::entity EnvironmentAtmosphereManager::FindPrimarySun(std::shared_ptr<Scene> scene) {
        if (!scene) return entt::null;
        auto view = scene->GetRegistry().view<DirectionalLightComponent>();
        for (auto ent : view) {
            if (scene->GetRegistry().valid(ent)) {
                return ent;
            }
        }
        return entt::null;
    }

    entt::entity EnvironmentAtmosphereManager::FindSkySphere(std::shared_ptr<Scene> scene) {
        if (!scene) return entt::null;
        auto view = scene->GetRegistry().view<SkySphereComponent>();
        for (auto ent : view) {
            if (scene->GetRegistry().valid(ent)) {
                return ent;
            }
        }
        return entt::null;
    }

    entt::entity EnvironmentAtmosphereManager::FindPostProcessVolume(std::shared_ptr<Scene> scene) {
        if (!scene) return entt::null;
        auto view = scene->GetRegistry().view<PostProcessVolumeComponent>();
        for (auto ent : view) {
            if (scene->GetRegistry().valid(ent)) {
                return ent;
            }
        }
        return entt::null;
    }

    TimeOfDayAtmosphereState EnvironmentAtmosphereManager::CalculateAtmosphereFromSunDirection(const glm::vec3& sunForwardDir) {
        TimeOfDayAtmosphereState state;

        glm::vec3 forward = glm::length2(sunForwardDir) > 0.0001f ? glm::normalize(sunForwardDir) : glm::vec3(0.0f, -0.707f, -0.707f);
        // Vector pointing TO the sun
        glm::vec3 S = -forward;

        float elevationRad = std::asin(std::clamp(S.y, -1.0f, 1.0f));
        float elevationDeg = glm::degrees(elevationRad);
        float azimuthRad = std::atan2(S.x, S.z);
        float azimuthDeg = glm::degrees(azimuthRad);

        state.SunElevationDegrees = elevationDeg;
        state.SunAzimuthDegrees = azimuthDeg;

        float s_y = S.y;

        auto lerpVec3 = [](const glm::vec3& a, const glm::vec3& b, float t) {
            return a + (b - a) * std::clamp(t, 0.0f, 1.0f);
        };
        auto lerpFloat = [](float a, float b, float t) {
            return a + (b - a) * std::clamp(t, 0.0f, 1.0f);
        };

        if (s_y >= 0.25f) {
            // High Noon / Clear Daylight
            state.PhaseName = "Daylight";
            state.SunColor = glm::vec3(1.0f, 0.98f, 0.92f);
            state.SunIntensity = 2.5f;
            state.SkyTint = glm::vec3(1.0f, 1.0f, 1.0f);
            state.HorizonTint = glm::vec3(0.95f, 0.98f, 1.0f);
            state.CloudsColor = glm::vec3(1.0f, 1.0f, 1.0f);
            state.CloudsDensity = 0.22f;
        } else if (s_y >= 0.02f) {
            // Golden Hour / Sunset Transition
            state.PhaseName = "Golden Hour Sunset";
            float u = (s_y - 0.02f) / (0.25f - 0.02f);
            u = glm::smoothstep(0.0f, 1.0f, u);

            glm::vec3 sunsetSunColor(1.0f, 0.50f, 0.18f);
            glm::vec3 noonSunColor(1.0f, 0.98f, 0.92f);
            state.SunColor = lerpVec3(sunsetSunColor, noonSunColor, u);
            state.SunIntensity = lerpFloat(1.5f, 2.5f, u);

            glm::vec3 sunsetSkyTint(0.95f, 0.65f, 0.60f);
            state.SkyTint = lerpVec3(sunsetSkyTint, glm::vec3(1.0f), u);

            glm::vec3 sunsetHorizon(1.0f, 0.45f, 0.12f);
            state.HorizonTint = lerpVec3(sunsetHorizon, glm::vec3(0.95f, 0.98f, 1.0f), u);

            glm::vec3 sunsetClouds(1.0f, 0.58f, 0.32f);
            state.CloudsColor = lerpVec3(sunsetClouds, glm::vec3(1.0f), u);
            state.CloudsDensity = lerpFloat(0.32f, 0.22f, u);
        } else if (s_y >= -0.12f) {
            // Twilight / Blue Hour
            state.PhaseName = "Twilight / Blue Hour";
            float v = (s_y - (-0.12f)) / (0.02f - (-0.12f));
            v = glm::smoothstep(0.0f, 1.0f, v);

            glm::vec3 duskSunColor(0.35f, 0.15f, 0.25f);
            glm::vec3 sunsetSunColor(1.0f, 0.50f, 0.18f);
            state.SunColor = lerpVec3(duskSunColor, sunsetSunColor, v);
            state.SunIntensity = lerpFloat(0.20f, 1.5f, v);

            glm::vec3 duskSkyTint(0.12f, 0.14f, 0.28f);
            glm::vec3 sunsetSkyTint(0.95f, 0.65f, 0.60f);
            state.SkyTint = lerpVec3(duskSkyTint, sunsetSkyTint, v);

            glm::vec3 duskHorizon(0.25f, 0.12f, 0.22f);
            glm::vec3 sunsetHorizon(1.0f, 0.45f, 0.12f);
            state.HorizonTint = lerpVec3(duskHorizon, sunsetHorizon, v);

            glm::vec3 duskClouds(0.18f, 0.14f, 0.22f);
            glm::vec3 sunsetClouds(1.0f, 0.58f, 0.32f);
            state.CloudsColor = lerpVec3(duskClouds, sunsetClouds, v);
            state.CloudsDensity = lerpFloat(0.38f, 0.32f, v);
        } else {
            // Night / Moonlit Sky
            state.PhaseName = "Night / Moonlight";
            state.SunColor = glm::vec3(0.40f, 0.52f, 0.75f);
            state.SunIntensity = 0.12f;
            state.SkyTint = glm::vec3(0.03f, 0.04f, 0.08f);
            state.HorizonTint = glm::vec3(0.02f, 0.03f, 0.05f);
            state.CloudsColor = glm::vec3(0.06f, 0.07f, 0.10f);
            state.CloudsDensity = 0.40f;
        }

        return state;
    }

    void EnvironmentAtmosphereManager::UpdateDynamicTimeOfDay(std::shared_ptr<Scene> scene, entt::entity sunEntity) {
        if (!scene) return;

        if (sunEntity == entt::null || !scene->GetRegistry().valid(sunEntity)) {
            sunEntity = FindPrimarySun(scene);
        }
        if (sunEntity == entt::null || !scene->GetRegistry().valid(sunEntity)) return;

        auto& reg = scene->GetRegistry();
        if (!reg.all_of<TransformComponent>(sunEntity) || !reg.all_of<DirectionalLightComponent>(sunEntity)) return;

        auto& sunTr = reg.get<TransformComponent>(sunEntity);
        auto& sunLight = reg.get<DirectionalLightComponent>(sunEntity);

        glm::mat4 rotMat = sunTr.GetInterpolatedTransformWithoutScale(1.0f);
        glm::vec3 forward = glm::normalize(glm::vec3(rotMat * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));

        TimeOfDayAtmosphereState state = CalculateAtmosphereFromSunDirection(forward);

        // Update Sun Light component
        sunLight.Color = state.SunColor;
        sunLight.Intensity = state.SunIntensity;

        // Update SkySphere component if present
        entt::entity skyEnt = FindSkySphere(scene);
        if (skyEnt != entt::null && reg.valid(skyEnt) && reg.all_of<SkySphereComponent>(skyEnt)) {
            auto& sky = reg.get<SkySphereComponent>(skyEnt);
            sky.SkyTint = state.SkyTint;
            sky.HorizonTint = state.HorizonTint;
            sky.CloudsColor = state.CloudsColor;
            sky.CloudsDensity = state.CloudsDensity;
            sky.SunIntensity = std::max(5.0f, state.SunIntensity * 8.0f);
        }
    }

    void EnvironmentAtmosphereManager::SetSunAngles(std::shared_ptr<Scene> scene, float pitchDegrees, float yawDegrees) {
        if (!scene || !std::isfinite(pitchDegrees) || !std::isfinite(yawDegrees)) return;
        entt::entity sun = FindPrimarySun(scene);
        auto& reg = scene->GetRegistry();
        if (sun == entt::null || !reg.valid(sun) || !reg.all_of<TransformComponent>(sun)) return;

        auto& tr = reg.get<TransformComponent>(sun);
        glm::vec3 euler(glm::radians(pitchDegrees), glm::radians(yawDegrees), 0.0f);
        tr.SetRotation(euler);

        UpdateDynamicTimeOfDay(scene, sun);
    }

    bool EnvironmentAtmosphereManager::CreateEnvironment(std::shared_ptr<Scene> scene, EnvironmentPreset preset) {
        if (!scene) return false;
        scene->SetSkyEnabled(true);

        std::vector<std::shared_ptr<ICommand>> commands;
        auto& reg = scene->GetRegistry();

        // 1. Directional Light (Sun)
        entt::entity sun = FindPrimarySun(scene);
        bool createdSun = false;
        if (sun == entt::null) {
            auto sunEntity = scene->CreateEntity("Directional Light (Sun)");
            sun = (entt::entity)sunEntity;
            sunEntity.AddComponent<DirectionalLightComponent>();
            createdSun = true;
            commands.push_back(std::make_shared<EntityCreateCommand>(scene, sun));
        }

        auto& sunTr = reg.get<TransformComponent>(sun);
        auto& sunLight = reg.get<DirectionalLightComponent>(sun);

        sunTr.Translation = glm::vec3(0.0f, 15.0f, 0.0f);
        sunLight.CastLightShafts = true;
        sunLight.LightShaftDensity = 0.85f;
        sunLight.LightShaftWeight = 0.55f;
        sunLight.LightShaftExposure = 0.4f;

        // Configure Sun angles based on preset
        if (preset == EnvironmentPreset::ExteriorDaylight) {
            sunTr.SetRotation(glm::vec3(glm::radians(-48.0f), glm::radians(38.0f), 0.0f));
        } else if (preset == EnvironmentPreset::GoldenHourSunset) {
            sunTr.SetRotation(glm::vec3(glm::radians(-8.0f), glm::radians(75.0f), 0.0f));
        } else if (preset == EnvironmentPreset::NightMoonlight) {
            sunTr.SetRotation(glm::vec3(glm::radians(-55.0f), glm::radians(-45.0f), 0.0f));
        } else if (preset == EnvironmentPreset::OvercastStorm) {
            sunTr.SetRotation(glm::vec3(glm::radians(-35.0f), glm::radians(20.0f), 0.0f));
        } else if (preset == EnvironmentPreset::StudioNeutral) {
            sunTr.SetRotation(glm::vec3(glm::radians(-45.0f), glm::radians(45.0f), 0.0f));
            sunLight.Color = glm::vec3(1.0f, 0.98f, 0.95f);
            sunLight.Intensity = 2.0f;
        }

        // 2. SkySphere / Atmosphere
        entt::entity sky = FindSkySphere(scene);
        if (preset != EnvironmentPreset::StudioNeutral) {
            if (sky == entt::null) {
                auto skyEntity = scene->CreateEntity("Sky Atmosphere");
                sky = (entt::entity)skyEntity;
                auto& skyComp = skyEntity.AddComponent<SkySphereComponent>();
                skyComp.RayleighScattering = { 5.5e-6f, 13.0e-6f, 22.4e-6f };
                skyComp.RayleighScaleHeight = 8000.0f;
                skyComp.MieScattering = 21e-6f;
                skyComp.MieScaleHeight = 1200.0f;
                skyComp.MieDirectionalG = 0.758f;
                skyComp.SunIntensity = 20.0f;
                commands.push_back(std::make_shared<EntityCreateCommand>(scene, sky));
            }

            if (preset == EnvironmentPreset::OvercastStorm && sky != entt::null) {
                auto& skyComp = reg.get<SkySphereComponent>(sky);
                skyComp.CloudsDensity = 0.85f;
                skyComp.CloudsHeight = 1800.0f;
                skyComp.CloudsSpeed = 0.12f;
                skyComp.CloudsColor = glm::vec3(0.4f, 0.42f, 0.45f);
                skyComp.SkyTint = glm::vec3(0.35f, 0.38f, 0.42f);
                skyComp.HorizonTint = glm::vec3(0.3f, 0.32f, 0.35f);
            }
        }

        // 3. PostProcess Volume (Unbound Global)
        entt::entity pp = FindPostProcessVolume(scene);
        if (pp == entt::null) {
            auto ppEntity = scene->CreateEntity("PostProcess Volume");
            pp = (entt::entity)ppEntity;
            auto& ppComp = ppEntity.AddComponent<PostProcessVolumeComponent>();
            ppComp.Unbound = true;
            ppComp.AutoExposure.Enabled = true;
            ppComp.BloomEnabled = true;
            ppComp.BloomThreshold = 0.9f;
            ppComp.BloomIntensity = 0.25f;
            ppComp.SSAOEnabled = true;
            ppComp.SSAORadius = 0.5f;
            ppComp.SSAOIntensity = 1.0f;
            ppComp.SSREnabled = true;
            ppComp.SSRIntensity = 0.8f;
            commands.push_back(std::make_shared<EntityCreateCommand>(scene, pp));
        }

        // 4. Floor Grid / Plane (if scene has no mesh entities)
        bool hasMeshes = false;
        auto meshView = reg.view<MeshRendererComponent>();
        for (auto e : meshView) {
            if (reg.valid(e)) {
                hasMeshes = true;
                break;
            }
        }

        if (!hasMeshes) {
            auto floorEntity = scene->CreateEntity("Floor");
            auto& floorTr = floorEntity.GetComponent<TransformComponent>();
            floorTr.Translation = glm::vec3(0.0f, 0.0f, 0.0f);
            floorTr.Scale = glm::vec3(40.0f, 1.0f, 40.0f);

            auto& mrc = floorEntity.AddComponent<MeshRendererComponent>();
            mrc.MeshData = AssetManager::ImportAsset("EngineContent/models/Cube.glb");
            mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
            mrc.MeshCached = Renderer3D::GetCubeMesh();
            mrc.CachedMeshHandle = mrc.MeshData;
            mrc.MeshCachedLoaded = true;

            auto& box = floorEntity.AddComponent<BoxColliderComponent>();
            box.Size = glm::vec3(20.0f, 0.5f, 20.0f);
            box.Offset = glm::vec3(0.0f, -0.5f, 0.0f);

            commands.push_back(std::make_shared<EntityCreateCommand>(scene, (entt::entity)floorEntity));
        }

        // 5. Update Dynamic Atmosphere Synchronized with Sun
        if (preset != EnvironmentPreset::StudioNeutral && preset != EnvironmentPreset::OvercastStorm) {
            UpdateDynamicTimeOfDay(scene, sun);
        }

        if (!commands.empty()) {
            CommandHistory::ExecuteCommand(std::make_shared<CompositeCommand>(commands, "Create Environment Atmosphere"));
        }

        ENG_CORE_INFO("Created 1-Click Environment Atmosphere (Preset: {})", (int)preset);
        return true;
    }

    bool EnvironmentAtmosphereManager::ApplyNamedPreset(std::shared_ptr<Scene> scene, const std::string& presetName) {
        if (!scene) return false;

        auto& reg = scene->GetRegistry();

        // 1. Find or create SkySphere
        entt::entity skyEnt = FindSkySphere(scene);
        if (skyEnt == entt::null || !reg.valid(skyEnt)) {
            auto entity = scene->CreateEntity("Sky Atmosphere");
            skyEnt = (entt::entity)entity;
            entity.AddComponent<SkySphereComponent>();
        }
        auto& sky = reg.get<SkySphereComponent>(skyEnt);

        // 2. Find or create Directional Light
        entt::entity sunEnt = FindPrimarySun(scene);
        if (sunEnt == entt::null || !reg.valid(sunEnt)) {
            auto entity = scene->CreateEntity("Directional Light (Sun)");
            sunEnt = (entt::entity)entity;
            entity.AddComponent<DirectionalLightComponent>();
        }
        auto& sun = reg.get<DirectionalLightComponent>(sunEnt);
        auto& sunTr = reg.get<TransformComponent>(sunEnt);

        // 3. Find or create PostProcessVolume
        entt::entity ppEnt = FindPostProcessVolume(scene);
        if (ppEnt == entt::null || !reg.valid(ppEnt)) {
            auto entity = scene->CreateEntity("PostProcess Volume");
            ppEnt = (entt::entity)entity;
            entity.AddComponent<PostProcessVolumeComponent>();
        }
        auto& pp = reg.get<PostProcessVolumeComponent>(ppEnt);
        pp.Enabled = true;
        pp.Unbound = true;

        if (presetName == "Sunny AAA Day" || presetName == "Sunny Day" || presetName == "ExteriorDaylight") {
            // Sun
            sun.Color = glm::vec3(1.0f, 0.98f, 0.92f);
            sun.Intensity = 1.3f;
            sun.SpecularScale = 1.0f;
            sun.CastLightShafts = true;
            sun.LightShaftDensity = 0.85f;
            sun.LightShaftWeight = 0.55f;
            sun.LightShaftExposure = 0.40f;
            sun.CascadeSplitLambda = 0.75f;
            sunTr.SetRotation(glm::vec3(glm::radians(-50.0f), glm::radians(40.0f), 0.0f));

            // Sky
            sky.RayleighScattering = { 5.8e-6f, 13.5e-6f, 33.1e-6f };
            sky.RayleighScaleHeight = 8000.0f;
            sky.MieScattering = 21e-6f;
            sky.MieScaleHeight = 1200.0f;
            sky.MieDirectionalG = 0.78f;
            sky.PlanetRadius = 6360000.0f;
            sky.AtmosphereRadius = 6420000.0f;
            sky.SunIntensity = 22.0f;
            sky.SkyTint = { 1.0f, 1.0f, 1.0f };
            sky.HorizonTint = { 1.0f, 1.0f, 1.0f };
            sky.CloudsDensity = 0.20f;
            sky.CloudsHeight = 2500.0f;
            sky.CloudsSpeed = 0.05f;
            sky.CloudsColor = { 1.0f, 1.0f, 1.0f };

            // PostProcess
            pp.BloomEnabled = true;
            pp.BloomIntensity = 0.25f;
            pp.BloomThreshold = 1.1f;
            pp.SSAOEnabled = true;
            pp.SSAOIntensity = 1.0f;
            pp.SSAORadius = 0.5f;
            pp.SSREnabled = true;
            pp.SSRIntensity = 1.0f;
            pp.SSRMaxRoughness = 0.65f;
            pp.SSRSteps = 40;
            pp.AutoExposure.Enabled = true;
            pp.AutoExposure.Method = EAutoExposureMethod::Histogram;
            pp.AutoExposure.MinEV100 = -2.0f;
            pp.AutoExposure.MaxEV100 = 8.0f;
            pp.AutoExposure.SpeedUp = 3.0f;
            pp.AutoExposure.SpeedDown = 1.0f;
            pp.AutoExposure.ExposureCompensation = 0.0f;
            pp.AutoExposure.HistogramLogMin = -8.0f;
            pp.AutoExposure.HistogramLogMax = 16.0f;
            pp.AutoExposure.LowPercentile = 0.10f;
            pp.AutoExposure.HighPercentile = 0.90f;
        } else if (presetName == "Cyberpunk Night" || presetName == "NightMoonlight") {
            // Sun / Moon
            sun.Color = glm::vec3(0.15f, 0.45f, 0.95f);
            sun.Intensity = 0.20f;
            sun.SpecularScale = 1.4f;
            sun.CastLightShafts = true;
            sun.LightShaftDensity = 0.92f;
            sun.LightShaftWeight = 0.70f;
            sun.LightShaftExposure = 0.60f;
            sun.CascadeSplitLambda = 0.85f;
            sunTr.SetRotation(glm::vec3(glm::radians(-25.0f), glm::radians(140.0f), 0.0f));

            // Sky
            sky.RayleighScattering = { 1.0e-6f, 4.0e-6f, 15.0e-6f };
            sky.RayleighScaleHeight = 5000.0f;
            sky.MieScattering = 85e-6f;
            sky.MieScaleHeight = 800.0f;
            sky.MieDirectionalG = 0.88f;
            sky.PlanetRadius = 6360000.0f;
            sky.AtmosphereRadius = 6420000.0f;
            sky.SunIntensity = 0.5f;
            sky.SkyTint = { 0.04f, 0.08f, 0.22f };
            sky.HorizonTint = { 0.55f, 0.05f, 0.45f };
            sky.CloudsDensity = 0.65f;
            sky.CloudsHeight = 1800.0f;
            sky.CloudsSpeed = 0.08f;
            sky.CloudsColor = { 0.15f, 0.05f, 0.25f };

            // PostProcess
            pp.BloomEnabled = true;
            pp.BloomIntensity = 1.20f;
            pp.BloomThreshold = 0.70f;
            pp.SSAOEnabled = true;
            pp.SSAOIntensity = 1.3f;
            pp.SSAORadius = 0.6f;
            pp.SSREnabled = true;
            pp.SSRIntensity = 1.2f;
            pp.SSRMaxRoughness = 0.75f;
            pp.SSRSteps = 48;
            pp.AutoExposure.Enabled = true;
            pp.AutoExposure.Method = EAutoExposureMethod::Histogram;
            pp.AutoExposure.MinEV100 = -6.0f;
            pp.AutoExposure.MaxEV100 = 2.0f;
            pp.AutoExposure.SpeedUp = 3.0f;
            pp.AutoExposure.SpeedDown = 1.0f;
            pp.AutoExposure.ExposureCompensation = 0.5f;
            pp.AutoExposure.HistogramLogMin = -10.0f;
            pp.AutoExposure.HistogramLogMax = 12.0f;
            pp.AutoExposure.LowPercentile = 0.05f;
            pp.AutoExposure.HighPercentile = 0.95f;
        } else if (presetName == "Golden Hour Sunset" || presetName == "Sunset") {
            // Sun
            sun.Color = glm::vec3(1.0f, 0.55f, 0.15f);
            sun.Intensity = 1.10f;
            sun.SpecularScale = 1.2f;
            sun.CastLightShafts = true;
            sun.LightShaftDensity = 0.90f;
            sun.LightShaftWeight = 0.65f;
            sun.LightShaftExposure = 0.50f;
            sun.CascadeSplitLambda = 0.70f;
            sunTr.SetRotation(glm::vec3(glm::radians(-12.0f), glm::radians(70.0f), 0.0f));

            // Sky
            sky.RayleighScattering = { 6.5e-6f, 16.0e-6f, 38.0e-6f };
            sky.RayleighScaleHeight = 8000.0f;
            sky.MieScattering = 45e-6f;
            sky.MieScaleHeight = 1500.0f;
            sky.MieDirectionalG = 0.85f;
            sky.PlanetRadius = 6360000.0f;
            sky.AtmosphereRadius = 6420000.0f;
            sky.SunIntensity = 18.0f;
            sky.SkyTint = { 1.0f, 0.45f, 0.18f };
            sky.HorizonTint = { 1.0f, 0.68f, 0.25f };
            sky.CloudsDensity = 0.45f;
            sky.CloudsHeight = 2200.0f;
            sky.CloudsSpeed = 0.06f;
            sky.CloudsColor = { 1.0f, 0.52f, 0.22f };

            // PostProcess
            pp.BloomEnabled = true;
            pp.BloomIntensity = 0.65f;
            pp.BloomThreshold = 0.90f;
            pp.SSAOEnabled = true;
            pp.SSAOIntensity = 1.1f;
            pp.SSAORadius = 0.55f;
            pp.SSREnabled = true;
            pp.SSRIntensity = 1.0f;
            pp.SSRMaxRoughness = 0.65f;
            pp.SSRSteps = 40;
            pp.AutoExposure.Enabled = true;
            pp.AutoExposure.Method = EAutoExposureMethod::Histogram;
            pp.AutoExposure.MinEV100 = -3.0f;
            pp.AutoExposure.MaxEV100 = 6.0f;
            pp.AutoExposure.SpeedUp = 3.0f;
            pp.AutoExposure.SpeedDown = 1.0f;
            pp.AutoExposure.ExposureCompensation = 0.2f;
            pp.AutoExposure.HistogramLogMin = -8.0f;
            pp.AutoExposure.HistogramLogMax = 14.0f;
            pp.AutoExposure.LowPercentile = 0.10f;
            pp.AutoExposure.HighPercentile = 0.90f;
        } else if (presetName == "Horror Fog" || presetName == "Overcast" || presetName == "Alien Red") {
            // Sun
            sun.Color = glm::vec3(0.55f, 0.60f, 0.65f);
            sun.Intensity = 0.25f;
            sun.SpecularScale = 0.5f;
            sun.CastLightShafts = true;
            sun.LightShaftDensity = 0.70f;
            sun.LightShaftWeight = 0.40f;
            sun.LightShaftExposure = 0.25f;
            sun.CascadeSplitLambda = 0.60f;
            sunTr.SetRotation(glm::vec3(glm::radians(-75.0f), glm::radians(15.0f), 0.0f));

            // Sky
            sky.RayleighScattering = { 2.0e-6f, 2.5e-6f, 3.0e-6f };
            sky.RayleighScaleHeight = 4000.0f;
            sky.MieScattering = 220e-6f;
            sky.MieScaleHeight = 600.0f;
            sky.MieDirectionalG = 0.50f;
            sky.PlanetRadius = 6360000.0f;
            sky.AtmosphereRadius = 6420000.0f;
            sky.SunIntensity = 2.5f;
            sky.SkyTint = { 0.12f, 0.14f, 0.15f };
            sky.HorizonTint = { 0.20f, 0.22f, 0.24f };
            sky.CloudsDensity = 0.95f;
            sky.CloudsHeight = 900.0f;
            sky.CloudsSpeed = 0.02f;
            sky.CloudsColor = { 0.18f, 0.20f, 0.22f };

            // PostProcess
            pp.BloomEnabled = true;
            pp.BloomIntensity = 0.15f;
            pp.BloomThreshold = 1.50f;
            pp.SSAOEnabled = true;
            pp.SSAOIntensity = 1.8f;
            pp.SSAORadius = 0.8f;
            pp.SSREnabled = true;
            pp.SSRIntensity = 0.5f;
            pp.SSRMaxRoughness = 0.50f;
            pp.SSRSteps = 32;
            pp.AutoExposure.Enabled = true;
            pp.AutoExposure.Method = EAutoExposureMethod::Histogram;
            pp.AutoExposure.MinEV100 = -4.0f;
            pp.AutoExposure.MaxEV100 = 3.0f;
            pp.AutoExposure.SpeedUp = 2.0f;
            pp.AutoExposure.SpeedDown = 1.0f;
            pp.AutoExposure.ExposureCompensation = -0.3f;
            pp.AutoExposure.HistogramLogMin = -7.0f;
            pp.AutoExposure.HistogramLogMax = 10.0f;
            pp.AutoExposure.LowPercentile = 0.10f;
            pp.AutoExposure.HighPercentile = 0.85f;
        }

        if (Renderer3D::IsInitialized()) {
            Renderer3D::SetEnvironment(sky);

            // Auto-recapture reflection probes
            auto probeView = reg.view<ReflectionProbeComponent>();
            for (auto ent : probeView) {
                auto& rpc = reg.get<ReflectionProbeComponent>(ent);
                if (!rpc.CapturedProbe || rpc.CapturedProbe->GetWidth() != (uint32_t)rpc.Resolution) {
                    rpc.CapturedProbe = CreateRef<TextureCube>((uint32_t)rpc.Resolution);
                }
                glm::vec3 pos(0.0f);
                if (reg.all_of<TransformComponent>(ent)) {
                    pos = reg.get<TransformComponent>(ent).Translation;
                }
                Renderer3D::CaptureReflectionProbe(pos, scene.get(), rpc.CapturedProbe);
            }
        }

        ENG_CORE_INFO("Applied Environment Preset '{}'", presetName);
        return true;
    }

    bool EnvironmentAtmosphereManager::SavePostProcessProfile(std::shared_ptr<Scene> scene, const std::string& filePath) {
        if (!scene) return false;

        std::string finalPath = filePath.empty() ? "Saved/PostProcessProfile.json" : filePath;
        try {
            std::filesystem::path p(finalPath);
            if (p.has_parent_path()) {
                std::filesystem::create_directories(p.parent_path());
            }

            nlohmann::json root;
            root["type"] = "PostProcessProfile";
            root["version"] = 1;

            auto& reg = scene->GetRegistry();

            // PostProcessVolume
            entt::entity ppEnt = FindPostProcessVolume(scene);
            if (ppEnt != entt::null && reg.valid(ppEnt) && reg.all_of<PostProcessVolumeComponent>(ppEnt)) {
                const auto& pp = reg.get<PostProcessVolumeComponent>(ppEnt);
                nlohmann::json ppJson;
                ppJson["Enabled"] = pp.Enabled;
                ppJson["Unbound"] = pp.Unbound;
                ppJson["Priority"] = pp.Priority;
                ppJson["BlendWeight"] = pp.BlendWeight;
                ppJson["BloomEnabled"] = pp.BloomEnabled;
                ppJson["BloomIntensity"] = pp.BloomIntensity;
                ppJson["BloomThreshold"] = pp.BloomThreshold;
                ppJson["OverrideBloom"] = pp.OverrideBloom;
                ppJson["SSAOEnabled"] = pp.SSAOEnabled;
                ppJson["SSAOIntensity"] = pp.SSAOIntensity;
                ppJson["SSAORadius"] = pp.SSAORadius;
                ppJson["OverrideSSAO"] = pp.OverrideSSAO;
                ppJson["SSREnabled"] = pp.SSREnabled;
                ppJson["SSRIntensity"] = pp.SSRIntensity;
                ppJson["SSRMaxRoughness"] = pp.SSRMaxRoughness;
                ppJson["SSRSteps"] = pp.SSRSteps;
                ppJson["OverrideSSR"] = pp.OverrideSSR;

                nlohmann::json aeJson;
                aeJson["Enabled"] = pp.AutoExposure.Enabled;
                aeJson["Method"] = static_cast<int>(pp.AutoExposure.Method);
                aeJson["MinEV100"] = pp.AutoExposure.MinEV100;
                aeJson["MaxEV100"] = pp.AutoExposure.MaxEV100;
                aeJson["SpeedUp"] = pp.AutoExposure.SpeedUp;
                aeJson["SpeedDown"] = pp.AutoExposure.SpeedDown;
                aeJson["ExposureCompensation"] = pp.AutoExposure.ExposureCompensation;
                aeJson["HistogramLogMin"] = pp.AutoExposure.HistogramLogMin;
                aeJson["HistogramLogMax"] = pp.AutoExposure.HistogramLogMax;
                aeJson["LowPercentile"] = pp.AutoExposure.LowPercentile;
                aeJson["HighPercentile"] = pp.AutoExposure.HighPercentile;
                aeJson["ApplyPhysicalCameraExposure"] = pp.AutoExposure.ApplyPhysicalCameraExposure;
                aeJson["Aperture"] = pp.AutoExposure.Aperture;
                aeJson["ShutterSpeed"] = pp.AutoExposure.ShutterSpeed;
                aeJson["ISO"] = pp.AutoExposure.ISO;
                aeJson["FixedEV100"] = pp.AutoExposure.FixedEV100;
                ppJson["AutoExposure"] = aeJson;

                root["PostProcess"] = ppJson;
            }

            // SkySphere
            entt::entity skyEnt = FindSkySphere(scene);
            if (skyEnt != entt::null && reg.valid(skyEnt) && reg.all_of<SkySphereComponent>(skyEnt)) {
                const auto& sky = reg.get<SkySphereComponent>(skyEnt);
                nlohmann::json skyJson;
                skyJson["RayleighScattering"] = { sky.RayleighScattering.r, sky.RayleighScattering.g, sky.RayleighScattering.b };
                skyJson["RayleighScaleHeight"] = sky.RayleighScaleHeight;
                skyJson["MieScattering"] = sky.MieScattering;
                skyJson["MieScaleHeight"] = sky.MieScaleHeight;
                skyJson["MieDirectionalG"] = sky.MieDirectionalG;
                skyJson["PlanetRadius"] = sky.PlanetRadius;
                skyJson["AtmosphereRadius"] = sky.AtmosphereRadius;
                skyJson["SunIntensity"] = sky.SunIntensity;
                skyJson["SkyTint"] = { sky.SkyTint.r, sky.SkyTint.g, sky.SkyTint.b };
                skyJson["HorizonTint"] = { sky.HorizonTint.r, sky.HorizonTint.g, sky.HorizonTint.b };
                skyJson["CloudsDensity"] = sky.CloudsDensity;
                skyJson["CloudsHeight"] = sky.CloudsHeight;
                skyJson["CloudsSpeed"] = sky.CloudsSpeed;
                skyJson["CloudsColor"] = { sky.CloudsColor.r, sky.CloudsColor.g, sky.CloudsColor.b };
                root["Sky"] = skyJson;
            }

            // Sun
            entt::entity sunEnt = FindPrimarySun(scene);
            if (sunEnt != entt::null && reg.valid(sunEnt) && reg.all_of<DirectionalLightComponent>(sunEnt)) {
                const auto& sun = reg.get<DirectionalLightComponent>(sunEnt);
                nlohmann::json sunJson;
                sunJson["Color"] = { sun.Color.r, sun.Color.g, sun.Color.b };
                sunJson["Intensity"] = sun.Intensity;
                sunJson["SpecularScale"] = sun.SpecularScale;
                sunJson["CastLightShafts"] = sun.CastLightShafts;
                sunJson["LightShaftDensity"] = sun.LightShaftDensity;
                sunJson["LightShaftWeight"] = sun.LightShaftWeight;
                sunJson["LightShaftDecay"] = sun.LightShaftDecay;
                sunJson["LightShaftExposure"] = sun.LightShaftExposure;
                sunJson["VolumetricFogScattering"] = sun.VolumetricFogScattering;
                sunJson["CascadeSplitLambda"] = sun.CascadeSplitLambda;

                if (reg.all_of<TransformComponent>(sunEnt)) {
                    const auto& tr = reg.get<TransformComponent>(sunEnt);
                    glm::vec3 rot = tr.Rotation;
                    sunJson["Pitch"] = glm::degrees(rot.x);
                    sunJson["Yaw"] = glm::degrees(rot.y);
                }
                root["Sun"] = sunJson;
            }

            std::ofstream out(finalPath);
            if (!out.is_open()) return false;
            out << root.dump(4);
            ENG_CORE_INFO("Saved PostProcessProfile to '{}'", finalPath);
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("Failed to save PostProcessProfile: {}", e.what());
            return false;
        }
    }

    bool EnvironmentAtmosphereManager::LoadPostProcessProfile(std::shared_ptr<Scene> scene, const std::string& filePath) {
        if (!scene) return false;

        std::string finalPath = filePath.empty() ? "Saved/PostProcessProfile.json" : filePath;
        if (!std::filesystem::exists(finalPath)) {
            ENG_CORE_WARN("PostProcessProfile not found at '{}'", finalPath);
            return false;
        }

        try {
            std::ifstream in(finalPath);
            if (!in.is_open()) return false;
            nlohmann::json root = nlohmann::json::parse(in);

            auto& reg = scene->GetRegistry();

            if (root.contains("PostProcess")) {
                const auto& ppJson = root["PostProcess"];
                entt::entity ppEnt = FindPostProcessVolume(scene);
                if (ppEnt == entt::null || !reg.valid(ppEnt)) {
                    auto entity = scene->CreateEntity("PostProcess Volume");
                    ppEnt = (entt::entity)entity;
                    entity.AddComponent<PostProcessVolumeComponent>();
                }
                auto& pp = reg.get<PostProcessVolumeComponent>(ppEnt);
                pp.Enabled = ppJson.value("Enabled", pp.Enabled);
                pp.Unbound = ppJson.value("Unbound", pp.Unbound);
                pp.Priority = ppJson.value("Priority", pp.Priority);
                pp.BlendWeight = ppJson.value("BlendWeight", pp.BlendWeight);
                pp.BloomEnabled = ppJson.value("BloomEnabled", pp.BloomEnabled);
                pp.BloomIntensity = ppJson.value("BloomIntensity", pp.BloomIntensity);
                pp.BloomThreshold = ppJson.value("BloomThreshold", pp.BloomThreshold);
                pp.OverrideBloom = ppJson.value("OverrideBloom", pp.OverrideBloom);
                pp.SSAOEnabled = ppJson.value("SSAOEnabled", pp.SSAOEnabled);
                pp.SSAOIntensity = ppJson.value("SSAOIntensity", pp.SSAOIntensity);
                pp.SSAORadius = ppJson.value("SSAORadius", pp.SSAORadius);
                pp.OverrideSSAO = ppJson.value("OverrideSSAO", pp.OverrideSSAO);
                pp.SSREnabled = ppJson.value("SSREnabled", pp.SSREnabled);
                pp.SSRIntensity = ppJson.value("SSRIntensity", pp.SSRIntensity);
                pp.SSRMaxRoughness = ppJson.value("SSRMaxRoughness", pp.SSRMaxRoughness);
                pp.SSRSteps = ppJson.value("SSRSteps", pp.SSRSteps);
                pp.OverrideSSR = ppJson.value("OverrideSSR", pp.OverrideSSR);

                if (ppJson.contains("AutoExposure")) {
                    const auto& aeJson = ppJson["AutoExposure"];
                    pp.AutoExposure.Enabled = aeJson.value("Enabled", pp.AutoExposure.Enabled);
                    pp.AutoExposure.Method = static_cast<EAutoExposureMethod>(aeJson.value("Method", static_cast<int>(pp.AutoExposure.Method)));
                    pp.AutoExposure.MinEV100 = aeJson.value("MinEV100", pp.AutoExposure.MinEV100);
                    pp.AutoExposure.MaxEV100 = aeJson.value("MaxEV100", pp.AutoExposure.MaxEV100);
                    pp.AutoExposure.SpeedUp = aeJson.value("SpeedUp", pp.AutoExposure.SpeedUp);
                    pp.AutoExposure.SpeedDown = aeJson.value("SpeedDown", pp.AutoExposure.SpeedDown);
                    pp.AutoExposure.ExposureCompensation = aeJson.value("ExposureCompensation", pp.AutoExposure.ExposureCompensation);
                    pp.AutoExposure.HistogramLogMin = aeJson.value("HistogramLogMin", pp.AutoExposure.HistogramLogMin);
                    pp.AutoExposure.HistogramLogMax = aeJson.value("HistogramLogMax", pp.AutoExposure.HistogramLogMax);
                    pp.AutoExposure.LowPercentile = aeJson.value("LowPercentile", pp.AutoExposure.LowPercentile);
                    pp.AutoExposure.HighPercentile = aeJson.value("HighPercentile", pp.AutoExposure.HighPercentile);
                    pp.AutoExposure.ApplyPhysicalCameraExposure = aeJson.value("ApplyPhysicalCameraExposure", pp.AutoExposure.ApplyPhysicalCameraExposure);
                    pp.AutoExposure.Aperture = aeJson.value("Aperture", pp.AutoExposure.Aperture);
                    pp.AutoExposure.ShutterSpeed = aeJson.value("ShutterSpeed", pp.AutoExposure.ShutterSpeed);
                    pp.AutoExposure.ISO = aeJson.value("ISO", pp.AutoExposure.ISO);
                    pp.AutoExposure.FixedEV100 = aeJson.value("FixedEV100", pp.AutoExposure.FixedEV100);
                }
            }

            if (root.contains("Sky")) {
                const auto& skyJson = root["Sky"];
                entt::entity skyEnt = FindSkySphere(scene);
                if (skyEnt == entt::null || !reg.valid(skyEnt)) {
                    auto entity = scene->CreateEntity("Sky Atmosphere");
                    skyEnt = (entt::entity)entity;
                    entity.AddComponent<SkySphereComponent>();
                }
                auto& sky = reg.get<SkySphereComponent>(skyEnt);
                if (skyJson.contains("RayleighScattering") && skyJson["RayleighScattering"].is_array()) {
                    sky.RayleighScattering = { skyJson["RayleighScattering"][0].get<float>(), skyJson["RayleighScattering"][1].get<float>(), skyJson["RayleighScattering"][2].get<float>() };
                }
                sky.RayleighScaleHeight = skyJson.value("RayleighScaleHeight", sky.RayleighScaleHeight);
                sky.MieScattering = skyJson.value("MieScattering", sky.MieScattering);
                sky.MieScaleHeight = skyJson.value("MieScaleHeight", sky.MieScaleHeight);
                sky.MieDirectionalG = skyJson.value("MieDirectionalG", sky.MieDirectionalG);
                sky.PlanetRadius = skyJson.value("PlanetRadius", sky.PlanetRadius);
                sky.AtmosphereRadius = skyJson.value("AtmosphereRadius", sky.AtmosphereRadius);
                sky.SunIntensity = skyJson.value("SunIntensity", sky.SunIntensity);
                if (skyJson.contains("SkyTint") && skyJson["SkyTint"].is_array()) {
                    sky.SkyTint = { skyJson["SkyTint"][0].get<float>(), skyJson["SkyTint"][1].get<float>(), skyJson["SkyTint"][2].get<float>() };
                }
                if (skyJson.contains("HorizonTint") && skyJson["HorizonTint"].is_array()) {
                    sky.HorizonTint = { skyJson["HorizonTint"][0].get<float>(), skyJson["HorizonTint"][1].get<float>(), skyJson["HorizonTint"][2].get<float>() };
                }
                sky.CloudsDensity = skyJson.value("CloudsDensity", sky.CloudsDensity);
                sky.CloudsHeight = skyJson.value("CloudsHeight", sky.CloudsHeight);
                sky.CloudsSpeed = skyJson.value("CloudsSpeed", sky.CloudsSpeed);
                if (skyJson.contains("CloudsColor") && skyJson["CloudsColor"].is_array()) {
                    sky.CloudsColor = { skyJson["CloudsColor"][0].get<float>(), skyJson["CloudsColor"][1].get<float>(), skyJson["CloudsColor"][2].get<float>() };
                }
                if (Renderer3D::IsInitialized()) {
                    Renderer3D::SetEnvironment(sky);
                }
            }

            if (root.contains("Sun")) {
                const auto& sunJson = root["Sun"];
                entt::entity sunEnt = FindPrimarySun(scene);
                if (sunEnt == entt::null || !reg.valid(sunEnt)) {
                    auto entity = scene->CreateEntity("Directional Light (Sun)");
                    sunEnt = (entt::entity)entity;
                    entity.AddComponent<DirectionalLightComponent>();
                }
                auto& sun = reg.get<DirectionalLightComponent>(sunEnt);
                if (sunJson.contains("Color") && sunJson["Color"].is_array()) {
                    sun.Color = { sunJson["Color"][0].get<float>(), sunJson["Color"][1].get<float>(), sunJson["Color"][2].get<float>() };
                }
                sun.Intensity = sunJson.value("Intensity", sun.Intensity);
                sun.SpecularScale = sunJson.value("SpecularScale", sun.SpecularScale);
                sun.CastLightShafts = sunJson.value("CastLightShafts", sun.CastLightShafts);
                sun.LightShaftDensity = sunJson.value("LightShaftDensity", sun.LightShaftDensity);
                sun.LightShaftWeight = sunJson.value("LightShaftWeight", sun.LightShaftWeight);
                sun.LightShaftDecay = sunJson.value("LightShaftDecay", sun.LightShaftDecay);
                sun.LightShaftExposure = sunJson.value("LightShaftExposure", sun.LightShaftExposure);
                sun.VolumetricFogScattering = sunJson.value("VolumetricFogScattering", sun.VolumetricFogScattering);
                sun.CascadeSplitLambda = sunJson.value("CascadeSplitLambda", sun.CascadeSplitLambda);

                if (reg.all_of<TransformComponent>(sunEnt) && sunJson.contains("Pitch") && sunJson.contains("Yaw")) {
                    float pitch = sunJson["Pitch"].get<float>();
                    float yaw = sunJson["Yaw"].get<float>();
                    reg.get<TransformComponent>(sunEnt).SetRotation(glm::vec3(glm::radians(pitch), glm::radians(yaw), 0.0f));
                }
            }

            // Recapture reflection probes
            if (Renderer3D::IsInitialized()) {
                auto probeView = reg.view<ReflectionProbeComponent>();
                for (auto ent : probeView) {
                    auto& rpc = reg.get<ReflectionProbeComponent>(ent);
                    if (!rpc.CapturedProbe || rpc.CapturedProbe->GetWidth() != (uint32_t)rpc.Resolution) {
                        rpc.CapturedProbe = CreateRef<TextureCube>((uint32_t)rpc.Resolution);
                    }
                    glm::vec3 pos(0.0f);
                    if (reg.all_of<TransformComponent>(ent)) {
                        pos = reg.get<TransformComponent>(ent).Translation;
                    }
                    Renderer3D::CaptureReflectionProbe(pos, scene.get(), rpc.CapturedProbe);
                }
            }

            ENG_CORE_INFO("Loaded PostProcessProfile from '{}'", finalPath);
            return true;
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("Failed to load PostProcessProfile: {}", e.what());
            return false;
        }
    }

}
