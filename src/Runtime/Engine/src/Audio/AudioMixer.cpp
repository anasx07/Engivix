#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Core/VFS.h"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>

namespace Engivix {

    namespace {
        std::string ResolveSettingsFilePath(const std::string& projectRoot) {
            std::string root = projectRoot.empty() ? VFS::GetActiveProjectRoot() : projectRoot;
            if (root.empty()) return "";
            return (std::filesystem::path(root) / "Saved" / "Config" / "GameUserSettings.json").string();
        }

        size_t ToIndex(AudioBus bus) {
            size_t idx = static_cast<size_t>(bus);
            return idx < 4 ? idx : 1; // Default SFX
        }
    }

    AudioMixer& AudioMixer::Get() {
        static AudioMixer s_Instance;
        return s_Instance;
    }

    void AudioMixer::ResetDefaults() {
        m_BusVolumes = { 1.0f, 1.0f, 1.0f, 1.0f };
        m_BusMuted = { false, false, false, false };
        m_SceneFades.clear();
    }

    void AudioMixer::SetBusVolume(AudioBus bus, float volume) {
        m_BusVolumes[ToIndex(bus)] = std::clamp(volume, 0.0f, 1.0f);
    }

    float AudioMixer::GetBusVolume(AudioBus bus) const {
        return m_BusVolumes[ToIndex(bus)];
    }

    void AudioMixer::SetBusMuted(AudioBus bus, bool muted) {
        m_BusMuted[ToIndex(bus)] = muted;
    }

    bool AudioMixer::IsBusMuted(AudioBus bus) const {
        return m_BusMuted[ToIndex(bus)];
    }

    float AudioMixer::GetEffectiveBusGain(AudioBus bus) const {
        if (m_BusMuted[ToIndex(AudioBus::Master)]) {
            return 0.0f;
        }
        const float masterGain = m_BusVolumes[ToIndex(AudioBus::Master)];
        if (bus == AudioBus::Master) {
            return masterGain;
        }
        if (m_BusMuted[ToIndex(bus)]) {
            return 0.0f;
        }
        return masterGain * m_BusVolumes[ToIndex(bus)];
    }

    float AudioMixer::ComputeSourceGain(const AudioSourceComponent& asc, float spatialAttenuation, float occlusion) const {
        if (!asc.IsPlaying || asc.IsPaused || asc.Mute) {
            return 0.0f;
        }
        const float baseVol = std::clamp(asc.Volume, 0.0f, 1.0f);
        const float spatial = std::clamp(spatialAttenuation, 0.0f, 1.0f) * (1.0f - std::clamp(occlusion, 0.0f, 1.0f));
        return baseVol * GetEffectiveBusGain(asc.Bus) * spatial;
    }

    float AudioMixer::ComputeSourceGain(Scene* scene, uint32_t entityId, const AudioSourceComponent& asc, float spatialAttenuation, float occlusion) const {
        return ComputeSourceGain(asc, spatialAttenuation, occlusion) * GetVoiceFadeGain(scene, entityId);
    }

    float AudioMixer::GetVoiceFadeGain(Scene* scene, uint32_t entityId) const {
        if (!scene) return 1.0f;
        auto sceneIt = m_SceneFades.find(scene);
        if (sceneIt == m_SceneFades.end()) return 1.0f;
        auto fadeIt = sceneIt->second.find(entityId);
        if (fadeIt == sceneIt->second.end()) return 1.0f;
        return std::clamp(fadeIt->second.CurrentGain, 0.0f, 1.0f);
    }

    bool AudioMixer::FadeSourceGain(Scene* scene, uint32_t entityId, float targetGain, float durationSec, bool stopOnFinish) {
        if (!scene) return false;
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) {
            return false;
        }

        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        const float clampedTarget = std::clamp(targetGain, 0.0f, 1.0f);

        if (durationSec <= 0.0001f) {
            auto sceneIt = m_SceneFades.find(scene);
            if (sceneIt != m_SceneFades.end()) {
                sceneIt->second.erase(entityId);
            }
            if (stopOnFinish) {
                asc.IsPlaying = false;
                asc.IsPaused = false;
                asc.PausedByScene = false;
                asc.CurrentVolume = 0.0f;
            } else if (clampedTarget < 0.9999f) {
                VoiceFadeState state;
                state.CurrentGain = clampedTarget;
                state.StartGain = clampedTarget;
                state.TargetGain = clampedTarget;
                state.Elapsed = 0.0f;
                state.Duration = 0.0f;
                state.StopOnFinish = false;
                m_SceneFades[scene][entityId] = state;
                asc.CurrentVolume = ComputeSourceGain(scene, entityId, asc);
            } else {
                asc.CurrentVolume = ComputeSourceGain(scene, entityId, asc);
            }
            return true;
        }

        VoiceFadeState state;
        state.StartGain = GetVoiceFadeGain(scene, entityId);
        state.CurrentGain = state.StartGain;
        state.TargetGain = clampedTarget;
        state.Elapsed = 0.0f;
        state.Duration = durationSec;
        state.StopOnFinish = stopOnFinish;
        m_SceneFades[scene][entityId] = state;
        asc.CurrentVolume = ComputeSourceGain(scene, entityId, asc);
        return true;
    }

    uint32_t AudioMixer::PlayMusic(Scene* scene, const std::string& resolvedPath, float volume, bool loop, float fadeInSec) {
        if (!scene || resolvedPath.empty()) return 0;

        Entity music = scene->CreateEntity("LuaAudioMusic");
        auto& asc = music.AddComponent<AudioSourceComponent>();
        asc.SoundPath = resolvedPath;
        asc.Bus = AudioBus::Music;
        asc.Volume = std::clamp(volume, 0.0f, 1.0f);
        asc.IsLooping = loop;
        asc.Is3D = false;
        asc.IsPlaying = true;

        const uint32_t id = static_cast<uint32_t>(music.GetHandle());
        if (fadeInSec > 0.0001f) {
            VoiceFadeState state;
            state.StartGain = 0.0f;
            state.CurrentGain = 0.0f;
            state.TargetGain = 1.0f;
            state.Elapsed = 0.0f;
            state.Duration = fadeInSec;
            state.StopOnFinish = false;
            m_SceneFades[scene][id] = state;
            asc.CurrentVolume = 0.0f;
        } else {
            asc.CurrentVolume = ComputeSourceGain(scene, id, asc);
        }
        return id;
    }

    uint32_t AudioMixer::CrossfadeMusic(Scene* scene, const std::string& resolvedPath, float fadeSec, float volume, bool loop) {
        if (!scene || resolvedPath.empty()) return 0;

        std::vector<uint32_t> oldMusicIds;
        scene->GetRegistry().view<AudioSourceComponent>().each([&](auto ent, auto& asc) {
            if (asc.Bus == AudioBus::Music && asc.IsPlaying) {
                oldMusicIds.push_back(static_cast<uint32_t>(ent));
            }
        });

        for (uint32_t oldId : oldMusicIds) {
            FadeSourceGain(scene, oldId, 0.0f, fadeSec, true);
        }

        return PlayMusic(scene, resolvedPath, volume, loop, fadeSec);
    }

    void AudioMixer::StopMusic(Scene* scene, float fadeOutSec) {
        if (!scene) return;
        std::vector<uint32_t> musicIds;
        scene->GetRegistry().view<AudioSourceComponent>().each([&](auto ent, auto& asc) {
            if (asc.Bus == AudioBus::Music && asc.IsPlaying) {
                musicIds.push_back(static_cast<uint32_t>(ent));
            }
        });
        for (uint32_t id : musicIds) {
            FadeSourceGain(scene, id, 0.0f, fadeOutSec, true);
        }
    }

    void AudioMixer::ClearSceneFades(Scene* scene) {
        if (!scene) return;
        m_SceneFades.erase(scene);
    }

    void AudioMixer::Tick(Scene* scene, float deltaTime) {
        if (!scene) return;
        const float dt = std::max(0.0f, deltaTime);

        auto sceneIt = m_SceneFades.find(scene);
        if (sceneIt != m_SceneFades.end()) {
            auto& fades = sceneIt->second;
            auto& reg = scene->GetRegistry();
            for (auto it = fades.begin(); it != fades.end(); ) {
                const uint32_t id = it->first;
                entt::entity handle = static_cast<entt::entity>(id);
                if (!reg.valid(handle) || !reg.all_of<AudioSourceComponent>(handle)) {
                    it = fades.erase(it);
                    continue;
                }

                auto& asc = reg.get<AudioSourceComponent>(handle);
                auto& f = it->second;
                if (f.Duration > 0.0001f) {
                    f.Elapsed = std::min(f.Duration, f.Elapsed + dt);
                    const float t = std::clamp(f.Elapsed / f.Duration, 0.0f, 1.0f);
                    // Smoothstep ease so crossfades sound balanced and non-abrupt
                    const float smooth = t * t * (3.0f - 2.0f * t);
                    f.CurrentGain = f.StartGain + (f.TargetGain - f.StartGain) * smooth;
                    if (t >= 1.0f) {
                        f.CurrentGain = f.TargetGain;
                        if (f.StopOnFinish) {
                            asc.IsPlaying = false;
                            asc.IsPaused = false;
                            asc.PausedByScene = false;
                            asc.CurrentVolume = 0.0f;
                            it = fades.erase(it);
                            continue;
                        }
                        if (f.TargetGain >= 0.9999f) {
                            it = fades.erase(it);
                            continue;
                        }
                        f.Duration = 0.0f;
                    }
                }
                ++it;
            }
        }

        RefreshSceneMix(scene);
    }

    bool AudioMixer::SetSourceVolume(Scene* scene, uint32_t entityId, float volume) const {
        if (!scene) return false;
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) {
            return false;
        }
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        asc.Volume = std::clamp(volume, 0.0f, 1.0f);
        asc.CurrentVolume = ComputeSourceGain(asc);
        return true;
    }

    bool AudioMixer::SetSourceBus(Scene* scene, uint32_t entityId, AudioBus bus) const {
        if (!scene) return false;
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) {
            return false;
        }
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        asc.Bus = bus;
        asc.CurrentVolume = ComputeSourceGain(asc);
        return true;
    }

    void AudioMixer::PauseBus(Scene* scene, AudioBus bus) const {
        if (!scene) return;
        scene->GetRegistry().view<AudioSourceComponent>().each([bus](auto entity, auto& asc) {
            (void)entity;
            if ((bus == AudioBus::Master || asc.Bus == bus) && asc.IsPlaying && !asc.IsPaused) {
                asc.IsPaused = true;
                asc.PausedByScene = false;
                asc.CurrentVolume = 0.0f;
            }
        });
    }

    void AudioMixer::ResumeBus(Scene* scene, AudioBus bus) const {
        if (!scene) return;
        scene->GetRegistry().view<AudioSourceComponent>().each([this, bus](auto entity, auto& asc) {
            (void)entity;
            if ((bus == AudioBus::Master || asc.Bus == bus) && asc.IsPlaying && asc.IsPaused) {
                asc.IsPaused = false;
                asc.PausedByScene = false;
                asc.CurrentVolume = ComputeSourceGain(asc);
            }
        });
    }

    void AudioMixer::StopBus(Scene* scene, AudioBus bus) const {
        if (!scene) return;
        scene->GetRegistry().view<AudioSourceComponent>().each([bus](auto entity, auto& asc) {
            (void)entity;
            if (bus == AudioBus::Master || asc.Bus == bus) {
                asc.IsPlaying = false;
                asc.IsPaused = false;
                asc.PausedByScene = false;
                asc.CurrentVolume = 0.0f;
            }
        });
    }

    void AudioMixer::RefreshSceneMix(Scene* scene) const {
        if (!scene) return;
        scene->GetRegistry().view<AudioSourceComponent>().each([this, scene](auto entity, auto& asc) {
            if (!asc.IsPlaying || asc.IsPaused || asc.Mute) {
                asc.CurrentVolume = 0.0f;
            } else if (!asc.Is3D) {
                asc.CurrentVolume = ComputeSourceGain(scene, static_cast<uint32_t>(entity), asc);
            }
        });
    }

    bool AudioMixer::LoadUserSettings(const std::string& projectRoot) {
        std::string path = ResolveSettingsFilePath(projectRoot);
        if (path.empty() || !std::filesystem::exists(path)) {
            return false;
        }
        try {
            std::ifstream in(path);
            if (!in.is_open()) return false;
            nlohmann::json rootJson;
            in >> rootJson;

            const nlohmann::json* audioObj = nullptr;
            if (rootJson.contains("Audio") && rootJson["Audio"].is_object()) {
                audioObj = &rootJson["Audio"];
            } else {
                audioObj = &rootJson;
            }

            bool loadedAny = false;
            auto readFloat = [&](const char* key, AudioBus bus) {
                if (audioObj->contains(key) && (*audioObj)[key].is_number()) {
                    SetBusVolume(bus, (*audioObj)[key].get<float>());
                    loadedAny = true;
                }
            };
            auto readBool = [&](const char* key, AudioBus bus) {
                if (audioObj->contains(key) && (*audioObj)[key].is_boolean()) {
                    SetBusMuted(bus, (*audioObj)[key].get<bool>());
                    loadedAny = true;
                }
            };

            readFloat("MasterVolume", AudioBus::Master);
            readFloat("SFXVolume", AudioBus::SFX);
            readFloat("MusicVolume", AudioBus::Music);
            readFloat("UIVolume", AudioBus::UI);

            readBool("MasterMuted", AudioBus::Master);
            readBool("SFXMuted", AudioBus::SFX);
            readBool("MusicMuted", AudioBus::Music);
            readBool("UIMuted", AudioBus::UI);

            return loadedAny;
        } catch (...) {
            return false;
        }
    }

    bool AudioMixer::SaveUserSettings(const std::string& projectRoot) const {
        std::string path = ResolveSettingsFilePath(projectRoot);
        if (path.empty()) return false;
        try {
            std::filesystem::create_directories(std::filesystem::path(path).parent_path());
            nlohmann::json rootJson = nlohmann::json::object();
            if (std::filesystem::exists(path)) {
                std::ifstream in(path);
                if (in.is_open()) {
                    try { in >> rootJson; } catch (...) { rootJson = nlohmann::json::object(); }
                }
            }
            if (!rootJson.is_object()) {
                rootJson = nlohmann::json::object();
            }

            rootJson["Audio"] = {
                { "MasterVolume", GetBusVolume(AudioBus::Master) },
                { "SFXVolume",    GetBusVolume(AudioBus::SFX) },
                { "MusicVolume",  GetBusVolume(AudioBus::Music) },
                { "UIVolume",     GetBusVolume(AudioBus::UI) },
                { "MasterMuted",  IsBusMuted(AudioBus::Master) },
                { "SFXMuted",     IsBusMuted(AudioBus::SFX) },
                { "MusicMuted",   IsBusMuted(AudioBus::Music) },
                { "UIMuted",      IsBusMuted(AudioBus::UI) }
            };

            std::ofstream out(path);
            if (!out.is_open()) return false;
            out << rootJson.dump(4);
            return true;
        } catch (...) {
            return false;
        }
    }

    AudioBus AudioMixer::ParseAudioBus(const std::string& name) {
        std::string lower = name;
        std::transform(lower.begin(), lower.end(), lower.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower == "master") return AudioBus::Master;
        if (lower == "music" || lower == "bgm") return AudioBus::Music;
        if (lower == "ui") return AudioBus::UI;
        return AudioBus::SFX;
    }

    const char* AudioMixer::AudioBusToString(AudioBus bus) {
        switch (bus) {
            case AudioBus::Master: return "Master";
            case AudioBus::SFX:    return "SFX";
            case AudioBus::Music:  return "Music";
            case AudioBus::UI:     return "UI";
            default:               return "SFX";
        }
    }

}
