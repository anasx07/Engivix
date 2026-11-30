#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <nlohmann/json.hpp>
#include <miniaudio.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <vector>

namespace Engivix {

    struct AudioMixer::BackendState {
        struct Voice {
            ma_sound Sound{};
            bool Initialized = false;
            ma_decoder Decoder{};
            bool DecoderInitialized = false;
            std::vector<uint8_t> SourceData;
            std::string SourcePath;
        };

        ma_engine Engine{};
        bool EngineInitialized = false;
        bool EngineInitFailureLogged = false;
        std::unordered_map<uint64_t, std::unordered_map<uint32_t, std::unique_ptr<Voice>>> Voices;
        std::unordered_map<uint64_t, std::unordered_set<uint32_t>> MusicEntities;

        static void ReleaseVoice(Voice& voice) {
            if (voice.Initialized) {
                ma_sound_stop(&voice.Sound);
                ma_sound_uninit(&voice.Sound);
                voice.Initialized = false;
            }
            if (voice.DecoderInitialized) {
                ma_decoder_uninit(&voice.Decoder);
                voice.DecoderInitialized = false;
            }
            voice.SourceData.clear();
        }

        ~BackendState() {
            for (auto& [sceneId, voices] : Voices) {
                (void)sceneId;
                for (auto& [entityId, voice] : voices) {
                    (void)entityId;
                    ReleaseVoice(*voice);
                }
            }
            if (EngineInitialized) ma_engine_uninit(&Engine);
        }
    };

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

        bool FileExists(const std::string& path) {
            if (path.empty()) return false;
            std::error_code error;
            return std::filesystem::exists(path, error) && !error;
        }
    }

    AudioMixer& AudioMixer::Get() {
        static AudioMixer s_Instance;
        return s_Instance;
    }

    AudioMixer::AudioMixer() : m_Backend(std::make_unique<BackendState>()) {}
    AudioMixer::~AudioMixer() = default;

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
        auto sceneIt = m_SceneFades.find(scene->GetInstanceId());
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
            auto sceneIt = m_SceneFades.find(scene->GetInstanceId());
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
                m_SceneFades[scene->GetInstanceId()][entityId] = state;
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
        m_SceneFades[scene->GetInstanceId()][entityId] = state;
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
        m_Backend->MusicEntities[scene->GetInstanceId()].insert(id);
        if (fadeInSec > 0.0001f) {
            VoiceFadeState state;
            state.StartGain = 0.0f;
            state.CurrentGain = 0.0f;
            state.TargetGain = 1.0f;
            state.Elapsed = 0.0f;
            state.Duration = fadeInSec;
            state.StopOnFinish = false;
            m_SceneFades[scene->GetInstanceId()][id] = state;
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
        const uint64_t sceneId = scene->GetInstanceId();
        m_SceneFades.erase(sceneId);
        auto musicIt = m_Backend->MusicEntities.find(sceneId);
        if (musicIt != m_Backend->MusicEntities.end()) {
            for (uint32_t id : musicIt->second) {
                const entt::entity entity = static_cast<entt::entity>(id);
                if (scene->GetRegistry().valid(entity)) scene->DestroyEntity(Entity(entity, scene));
            }
        }
        auto voicesIt = m_Backend->Voices.find(sceneId);
        if (voicesIt != m_Backend->Voices.end()) {
            for (auto& [entityId, voice] : voicesIt->second) {
                (void)entityId;
                BackendState::ReleaseVoice(*voice);
            }
            m_Backend->Voices.erase(voicesIt);
        }
        m_Backend->MusicEntities.erase(sceneId);
    }

    void AudioMixer::Tick(Scene* scene, float deltaTime) {
        if (!scene) return;
        const float dt = std::max(0.0f, deltaTime);

        const uint64_t sceneId = scene->GetInstanceId();
        auto sceneIt = m_SceneFades.find(sceneId);
        std::vector<uint32_t> destroyMusic;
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
                            if (m_Backend->MusicEntities[sceneId].contains(id)) destroyMusic.push_back(id);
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

        auto& reg = scene->GetRegistry();
        if (!m_Backend->EngineInitialized) {
            const ma_result initResult = ma_engine_init(nullptr, &m_Backend->Engine);
            if (initResult == MA_SUCCESS) {
                m_Backend->EngineInitialized = true;
                m_Backend->EngineInitFailureLogged = false;
            } else {
                if (!m_Backend->EngineInitFailureLogged) {
                    ENG_CORE_ERROR("AudioMixer: Failed to initialize miniaudio output device (error {0}).", static_cast<int>(initResult));
                    m_Backend->EngineInitFailureLogged = true;
                }
                auto& registry = scene->GetRegistry();
                std::vector<uint32_t> failedMusic;
                for (auto [entity, asc] : registry.view<AudioSourceComponent>().each()) {
                    if (asc.IsPlaying) asc.IsPlaying = false;
                    const uint32_t id = static_cast<uint32_t>(entity);
                    if (m_Backend->MusicEntities[sceneId].contains(id)) failedMusic.push_back(id);
                }
                for (uint32_t id : failedMusic) {
                    const entt::entity entity = static_cast<entt::entity>(id);
                    if (registry.valid(entity)) scene->DestroyEntity(Entity(entity, scene));
                    m_Backend->MusicEntities[sceneId].erase(id);
                }
                m_Backend->MusicEntities.erase(sceneId);
                RefreshSceneMix(scene);
                return;
            }
        }

        auto& voices = m_Backend->Voices[sceneId];
        auto sourceView = reg.view<AudioSourceComponent>();
        for (auto entity : sourceView) {
            const uint32_t id = static_cast<uint32_t>(entity);
            auto& asc = sourceView.get<AudioSourceComponent>(entity);
            auto voiceIt = voices.find(id);
            if (!asc.IsPlaying || asc.SoundPath.empty()) {
                if (voiceIt != voices.end()) {
                    BackendState::ReleaseVoice(*voiceIt->second);
                    voices.erase(voiceIt);
                }
                if (m_Backend->MusicEntities[sceneId].contains(id)) destroyMusic.push_back(id);
                continue;
            }

            std::string path = asc.SoundPath;
            if (!FileExists(path)) path = VFS::Resolve(path);
            if (voiceIt != voices.end() && voiceIt->second->SourcePath != asc.SoundPath) {
                BackendState::ReleaseVoice(*voiceIt->second);
                voices.erase(voiceIt);
                voiceIt = voices.end();
            }
            if (voiceIt == voices.end()) {
                auto voice = std::make_unique<BackendState::Voice>();
                ma_result result = MA_SUCCESS;
                if (FileExists(path)) {
                    result = ma_sound_init_from_file(&m_Backend->Engine, path.c_str(), MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, nullptr, &voice->Sound);
                } else {
                    voice->SourceData = VFS::ReadFile(asc.SoundPath);
                    if (voice->SourceData.empty()) {
                        result = MA_ERROR;
                    } else {
                        result = ma_decoder_init_memory(voice->SourceData.data(), voice->SourceData.size(), nullptr, &voice->Decoder);
                        if (result == MA_SUCCESS) {
                            voice->DecoderInitialized = true;
                            result = ma_sound_init_from_data_source(&m_Backend->Engine, &voice->Decoder, MA_SOUND_FLAG_NO_SPATIALIZATION, nullptr, &voice->Sound);
                        }
                    }
                }
                if (result != MA_SUCCESS) {
                    ENG_CORE_WARN("AudioMixer: Failed to load audio source '{0}' (error {1}).", asc.SoundPath, static_cast<int>(result));
                    BackendState::ReleaseVoice(*voice);
                    asc.IsPlaying = false;
                    if (m_Backend->MusicEntities[sceneId].contains(id)) destroyMusic.push_back(id);
                    continue;
                }
                voice->Initialized = true;
                voice->SourcePath = asc.SoundPath;
                voiceIt = voices.emplace(id, std::move(voice)).first;
            }

            auto& voice = *voiceIt->second;
            ma_sound_set_looping(&voice.Sound, asc.IsLooping ? MA_TRUE : MA_FALSE);
            ma_sound_set_pitch(&voice.Sound, std::max(0.01f, asc.Pitch));
            const float sourceGain = asc.Is3D
                ? std::clamp(asc.CurrentVolume, 0.0f, 1.0f)
                : ComputeSourceGain(scene, id, asc);
            ma_sound_set_volume(&voice.Sound, sourceGain);
            if (asc.IsPaused || asc.PausedByScene) {
                if (ma_sound_is_playing(&voice.Sound)) ma_sound_stop(&voice.Sound);
            } else if (!asc.IsLooping && ma_sound_at_end(&voice.Sound)) {
                asc.IsPlaying = false;
                BackendState::ReleaseVoice(voice);
                voices.erase(id);
                if (m_Backend->MusicEntities[sceneId].contains(id)) destroyMusic.push_back(id);
                continue;
            } else if (!ma_sound_is_playing(&voice.Sound)) {
                ma_sound_start(&voice.Sound);
            }
        }

        for (auto it = voices.begin(); it != voices.end();) {
            const entt::entity entity = static_cast<entt::entity>(it->first);
            if (!reg.valid(entity) || !reg.all_of<AudioSourceComponent>(entity)) {
                BackendState::ReleaseVoice(*it->second);
                it = voices.erase(it);
            } else {
                ++it;
            }
        }
        if (voices.empty()) m_Backend->Voices.erase(sceneId);

        std::sort(destroyMusic.begin(), destroyMusic.end());
        destroyMusic.erase(std::unique(destroyMusic.begin(), destroyMusic.end()), destroyMusic.end());
        for (uint32_t id : destroyMusic) {
            auto& transientMusic = m_Backend->MusicEntities[sceneId];
            if (!transientMusic.erase(id)) continue;
            const entt::entity entity = static_cast<entt::entity>(id);
            if (reg.valid(entity)) scene->DestroyEntity(Entity(entity, scene));
        }
        if (m_Backend->MusicEntities[sceneId].empty()) m_Backend->MusicEntities.erase(sceneId);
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
