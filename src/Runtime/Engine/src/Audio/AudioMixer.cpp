#include "Engivix/Audio/AudioMixer.h"
#include "Engivix/Audio/VehicleEngineAudio.h"
#include "Engivix/Crowd/CrowdComponents.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <nlohmann/json.hpp>
#include <miniaudio.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace Engivix {

    namespace {
        bool FileExists(const std::string& path);
    }

    struct AudioMixer::BackendState {
        using SoundBufferPtr = std::shared_ptr<const std::vector<uint8_t>>;

        struct Voice {
            ma_sound Sound{};
            bool Initialized = false;
            ma_decoder Decoder{};
            bool DecoderInitialized = false;
            SoundBufferPtr SourceData;
            std::string SourcePath;
            bool Is3D = false;
            bool HasLastPosition = false;
            glm::vec3 LastPosition{ 0.0f };
        };

        struct PooledVoiceSlot {
            Voice Data;
            uint64_t SceneId = 0;
            uint64_t StartSequence = 0;
            uint32_t HandleId = 0;
            AudioBus Bus = AudioBus::SFX;
            float Volume = 1.0f;
            float MinDistance = 1.0f;
            float MaxDistance = 30.0f;
            glm::vec3 Position{ 0.0f };
            bool Is3D = false;
            bool IsLooping = false;
            bool Active = false;
            bool Paused = false;
            bool PausedByScene = false;
            VoiceFadeState Fade{};
            bool HasFade = false;
        };

        struct VehicleSynthDataSource {
            ma_data_source_base Base{};
            std::mutex Mutex;
            VehicleEngineSynth Synth;
            float SampleRate = 48000.0f;
            std::vector<float> Scratch;

            static ma_result OnRead(ma_data_source* pDataSource, void* pFramesOut, ma_uint64 frameCount, ma_uint64* pFramesRead) {
                auto* self = reinterpret_cast<VehicleSynthDataSource*>(pDataSource);
                if (!self || !pFramesOut || frameCount == 0) {
                    if (pFramesRead) *pFramesRead = 0;
                    return MA_SUCCESS;
                }
                const uint32_t count = static_cast<uint32_t>(frameCount);
                std::lock_guard<std::mutex> lock(self->Mutex);
                if (self->Scratch.size() < count) self->Scratch.resize(count);
                self->Synth.GenerateSamples(self->Scratch.data(), count, self->SampleRate);
                float* out = static_cast<float*>(pFramesOut);
                for (uint32_t i = 0; i < count; ++i) {
                    const float s = self->Scratch[i];
                    out[i * 2 + 0] = s;
                    out[i * 2 + 1] = s;
                }
                if (pFramesRead) *pFramesRead = frameCount;
                return MA_SUCCESS;
            }

            static ma_result OnGetDataFormat(ma_data_source*, ma_format* pFormat, ma_uint32* pChannels, ma_uint32* pSampleRate, ma_channel*, size_t) {
                if (pFormat) *pFormat = ma_format_f32;
                if (pChannels) *pChannels = 2;
                if (pSampleRate) *pSampleRate = 48000;
                return MA_SUCCESS;
            }

            static ma_result OnSeek(ma_data_source*, ma_uint64) { return MA_SUCCESS; }
            static ma_result OnGetCursor(ma_data_source*, ma_uint64* pCursor) { if (pCursor) *pCursor = 0; return MA_SUCCESS; }
            static ma_result OnGetLength(ma_data_source*, ma_uint64* pLength) { if (pLength) *pLength = 0; return MA_SUCCESS; }
        };

        struct VehicleSynthVoice {
            std::unique_ptr<VehicleSynthDataSource> Source;
            ma_sound Sound{};
            bool SoundInitialized = false;
            bool SourceInitialized = false;
            bool LastActive = false;
        };

        std::unordered_map<uint64_t, std::unordered_map<uint32_t, std::unique_ptr<VehicleSynthVoice>>> VehicleSynthVoices;

        void ReleaseVehicleSynthVoice(VehicleSynthVoice& v) {
            if (v.SoundInitialized) {
                ma_sound_uninit(&v.Sound);
                v.SoundInitialized = false;
            }
            if (v.SourceInitialized && v.Source) {
                ma_data_source_uninit(&v.Source->Base);
                v.SourceInitialized = false;
            }
            v.Source.reset();
        }

        struct ListenerCache {
            bool HasLastPosition = false;
            glm::vec3 LastPosition{ 0.0f };
        };

        ma_engine Engine{};
        bool EngineInitialized = false;
        bool EngineInitFailureLogged = false;
        mutable std::mutex SoundCacheMutex;
        std::unordered_map<std::string, SoundBufferPtr> SoundCache;
        std::unordered_map<uint64_t, std::unordered_map<uint32_t, std::unique_ptr<Voice>>> Voices;
        std::unordered_map<uint64_t, std::unordered_set<uint32_t>> MusicEntities;
        std::unordered_map<uint64_t, ListenerCache> Listeners;
        std::array<PooledVoiceSlot, kMaxPooledVoices> PooledVoices{};
        uint64_t NextPooledSequence = 1;
        uint32_t NextPooledGeneration = 1;

        bool EnsureEngineInitialized() {
            if (EngineInitialized) return true;
            const ma_result initResult = ma_engine_init(nullptr, &Engine);
            if (initResult == MA_SUCCESS) {
                EngineInitialized = true;
                EngineInitFailureLogged = false;
                return true;
            }
            if (!EngineInitFailureLogged) {
                ENG_CORE_ERROR("AudioMixer: Failed to initialize miniaudio output device (error {0}).", static_cast<int>(initResult));
                EngineInitFailureLogged = true;
            }
            return false;
        }

        SoundBufferPtr LoadOrGetSoundBytes(const std::string& resolvedPath) {
            if (resolvedPath.empty()) return nullptr;
            {
                std::lock_guard<std::mutex> lock(SoundCacheMutex);
                auto it = SoundCache.find(resolvedPath);
                if (it != SoundCache.end()) {
                    return it->second;
                }
            }

            std::string diskPath = resolvedPath;
            if (!FileExists(diskPath)) diskPath = VFS::Resolve(diskPath);

            std::vector<uint8_t> bytes;
            if (FileExists(diskPath)) {
                std::ifstream file(diskPath, std::ios::binary | std::ios::ate);
                if (file.is_open()) {
                    const std::streamsize size = file.tellg();
                    if (size > 0) {
                        bytes.resize(static_cast<size_t>(size));
                        file.seekg(0, std::ios::beg);
                        if (!file.read(reinterpret_cast<char*>(bytes.data()), size)) {
                            bytes.clear();
                        }
                    }
                }
            }
            if (bytes.empty()) {
                bytes = VFS::ReadFile(resolvedPath);
            }
            if (bytes.empty()) {
                return nullptr;
            }

            auto buffer = std::make_shared<const std::vector<uint8_t>>(std::move(bytes));
            std::lock_guard<std::mutex> lock(SoundCacheMutex);
            auto [it, inserted] = SoundCache.emplace(resolvedPath, buffer);
            return inserted ? buffer : it->second;
        }

        static void ConfigureSpatial3D(ma_sound& sound, float minDist, float maxDist) {
            const float safeMin = (std::isfinite(minDist) && minDist >= 0.01f) ? minDist : 0.01f;
            const float safeMax = (std::isfinite(maxDist) && maxDist > safeMin) ? maxDist : (safeMin + 0.01f);
            ma_sound_set_spatialization_enabled(&sound, MA_TRUE);
            ma_sound_set_attenuation_model(&sound, ma_attenuation_model_inverse);
            ma_sound_set_min_distance(&sound, safeMin);
            ma_sound_set_max_distance(&sound, safeMax);
            ma_sound_set_rolloff(&sound, 1.0f);
            ma_sound_set_doppler_factor(&sound, 1.0f);
        }

        ma_result InitVoiceFromCache(Voice& voice, const std::string& resolvedPath, bool is3D, float minDist = 1.0f, float maxDist = 30.0f) {
            SoundBufferPtr bytes = LoadOrGetSoundBytes(resolvedPath);
            if (!bytes || bytes->empty()) {
                return MA_ERROR;
            }

            ma_result result = ma_decoder_init_memory(bytes->data(), bytes->size(), nullptr, &voice.Decoder);
            if (result != MA_SUCCESS) {
                return result;
            }
            voice.DecoderInitialized = true;
            voice.SourceData = std::move(bytes);

            const ma_uint32 flags = is3D ? 0u : MA_SOUND_FLAG_NO_SPATIALIZATION;
            result = ma_sound_init_from_data_source(&Engine, &voice.Decoder, flags, nullptr, &voice.Sound);
            if (result != MA_SUCCESS) {
                ReleaseVoice(voice);
                return result;
            }

            voice.Initialized = true;
            voice.SourcePath = resolvedPath;
            voice.Is3D = is3D;
            if (is3D) {
                ConfigureSpatial3D(voice.Sound, minDist, maxDist);
            } else {
                ma_sound_set_spatialization_enabled(&voice.Sound, MA_FALSE);
            }
            return MA_SUCCESS;
        }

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
            voice.SourceData.reset();
            voice.SourcePath.clear();
            voice.Is3D = false;
            voice.HasLastPosition = false;
            voice.LastPosition = glm::vec3(0.0f);
        }

        static void ReleasePooledSlot(PooledVoiceSlot& slot) {
            ReleaseVoice(slot.Data);
            slot.SceneId = 0;
            slot.StartSequence = 0;
            slot.HandleId = 0;
            slot.Volume = 1.0f;
            slot.MinDistance = 1.0f;
            slot.MaxDistance = 30.0f;
            slot.Position = glm::vec3(0.0f);
            slot.Is3D = false;
            slot.IsLooping = false;
            slot.Active = false;
            slot.Paused = false;
            slot.PausedByScene = false;
            slot.Fade = VoiceFadeState{};
            slot.HasFade = false;
        }

        PooledVoiceSlot* FindPooledSlot(uint32_t handleId) {
            if ((handleId & kPooledVoiceHandleBit) == 0) return nullptr;
            const size_t idx = static_cast<size_t>(handleId & 0xFFu);
            if (idx < PooledVoices.size() && PooledVoices[idx].Active && PooledVoices[idx].HandleId == handleId) {
                return &PooledVoices[idx];
            }
            return nullptr;
        }

        PooledVoiceSlot* AcquirePooledSlot() {
            PooledVoiceSlot* target = nullptr;
            uint64_t oldestSeq = UINT64_MAX;
            for (auto& slot : PooledVoices) {
                if (slot.Active && !slot.Paused && !slot.IsLooping && slot.Data.Initialized && ma_sound_at_end(&slot.Data.Sound)) {
                    ReleasePooledSlot(slot);
                }
                if (!slot.Active) {
                    return &slot;
                }
                // Prefer stealing a one-shot before stealing a looping ambient/engine sound.
                const uint64_t effectiveSeq = slot.IsLooping ? (slot.StartSequence | (1ull << 62)) : slot.StartSequence;
                if (effectiveSeq < oldestSeq) {
                    oldestSeq = effectiveSeq;
                    target = &slot;
                }
            }
            if (target && target->Active) {
                ReleasePooledSlot(*target);
            }
            return target;
        }

        ~BackendState() {
            for (auto& slot : PooledVoices) {
                ReleasePooledSlot(slot);
            }
            for (auto& [sceneId, voices] : Voices) {
                (void)sceneId;
                for (auto& [entityId, voice] : voices) {
                    (void)entityId;
                    ReleaseVoice(*voice);
                }
            }
            SoundCache.clear();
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
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return 1.0f;
            return slot->HasFade ? std::clamp(slot->Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
        }
        auto sceneIt = m_SceneFades.find(scene->GetInstanceId());
        if (sceneIt == m_SceneFades.end()) return 1.0f;
        auto fadeIt = sceneIt->second.find(entityId);
        if (fadeIt == sceneIt->second.end()) return 1.0f;
        return std::clamp(fadeIt->second.CurrentGain, 0.0f, 1.0f);
    }

    bool AudioMixer::FadeSourceGain(Scene* scene, uint32_t entityId, float targetGain, float durationSec, bool stopOnFinish) {
        if (!scene) return false;
        const float clampedTarget = std::clamp(targetGain, 0.0f, 1.0f);

        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            if (durationSec <= 0.0001f) {
                slot->HasFade = false;
                if (stopOnFinish) {
                    BackendState::ReleasePooledSlot(*slot);
                    return true;
                }
                if (clampedTarget < 0.9999f) {
                    slot->Fade = VoiceFadeState{ clampedTarget, clampedTarget, clampedTarget, 0.0f, 0.0f, false };
                    slot->HasFade = true;
                }
                if (slot->Data.Initialized && !slot->Paused) {
                    const float gain = slot->Volume * GetEffectiveBusGain(slot->Bus) * (slot->HasFade ? slot->Fade.CurrentGain : 1.0f);
                    ma_sound_set_volume(&slot->Data.Sound, gain);
                }
                return true;
            }
            const float startGain = slot->HasFade ? std::clamp(slot->Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
            slot->Fade = VoiceFadeState{ startGain, startGain, clampedTarget, 0.0f, durationSec, stopOnFinish };
            slot->HasFade = true;
            return true;
        }

        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) {
            return false;
        }

        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);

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
        for (auto& slot : m_Backend->PooledVoices) {
            if (slot.Active && slot.SceneId == sceneId) {
                BackendState::ReleasePooledSlot(slot);
            }
        }
        m_Backend->Listeners.erase(sceneId);
        m_Backend->MusicEntities.erase(sceneId);
    }

    uint32_t AudioMixer::PlayOneShot2D(Scene* scene, const std::string& resolvedPath, float volume, AudioBus bus) {
        return PlayPooled2D(scene, resolvedPath, volume, false, bus);
    }

    uint32_t AudioMixer::PlayPooled2D(Scene* scene, const std::string& resolvedPath, float volume, bool loop, AudioBus bus) {
        if (!scene || resolvedPath.empty()) return 0;
        if (!m_Backend->EnsureEngineInitialized()) return 0;

        BackendState::PooledVoiceSlot* target = m_Backend->AcquirePooledSlot();
        if (!target) return 0;

        const ma_result result = m_Backend->InitVoiceFromCache(target->Data, resolvedPath, false);
        if (result != MA_SUCCESS) {
            ENG_CORE_WARN("AudioMixer: Failed to load pooled 2D audio '{0}' (error {1}).", resolvedPath, static_cast<int>(result));
            BackendState::ReleasePooledSlot(*target);
            return 0;
        }

        const size_t slotIndex = static_cast<size_t>(target - m_Backend->PooledVoices.data());
        const uint32_t gen = (m_Backend->NextPooledGeneration++ & 0x007FFFFFu);
        const uint32_t handleId = kPooledVoiceHandleBit | (gen << 8) | static_cast<uint32_t>(slotIndex & 0xFFu);

        target->SceneId = scene->GetInstanceId();
        target->StartSequence = m_Backend->NextPooledSequence++;
        target->HandleId = handleId;
        target->Bus = bus;
        target->Volume = std::clamp(volume, 0.0f, 1.0f);
        target->Is3D = false;
        target->IsLooping = loop;
        target->Active = true;
        target->Paused = false;
        target->PausedByScene = false;
        target->HasFade = false;

        ma_sound_set_looping(&target->Data.Sound, loop ? MA_TRUE : MA_FALSE);
        ma_sound_set_volume(&target->Data.Sound, target->Volume * GetEffectiveBusGain(bus));
        ma_sound_start(&target->Data.Sound);
        return handleId;
    }

    uint32_t AudioMixer::PlayPooled3D(Scene* scene, const std::string& resolvedPath, float x, float y, float z,
                                      float volume, float minDist, float maxDist, bool loop, AudioBus bus) {
        if (!scene || resolvedPath.empty()) return 0;
        if (!m_Backend->EnsureEngineInitialized()) return 0;

        BackendState::PooledVoiceSlot* target = m_Backend->AcquirePooledSlot();
        if (!target) return 0;

        const ma_result result = m_Backend->InitVoiceFromCache(target->Data, resolvedPath, true, minDist, maxDist);
        if (result != MA_SUCCESS) {
            ENG_CORE_WARN("AudioMixer: Failed to load pooled 3D audio '{0}' (error {1}).", resolvedPath, static_cast<int>(result));
            BackendState::ReleasePooledSlot(*target);
            return 0;
        }

        const size_t slotIndex = static_cast<size_t>(target - m_Backend->PooledVoices.data());
        const uint32_t gen = (m_Backend->NextPooledGeneration++ & 0x007FFFFFu);
        const uint32_t handleId = kPooledVoiceHandleBit | (gen << 8) | static_cast<uint32_t>(slotIndex & 0xFFu);

        target->SceneId = scene->GetInstanceId();
        target->StartSequence = m_Backend->NextPooledSequence++;
        target->HandleId = handleId;
        target->Bus = bus;
        target->Volume = std::clamp(volume, 0.0f, 1.0f);
        target->MinDistance = minDist;
        target->MaxDistance = maxDist;
        target->Position = glm::vec3(x, y, z);
        target->Is3D = true;
        target->IsLooping = loop;
        target->Active = true;
        target->Paused = false;
        target->PausedByScene = false;
        target->HasFade = false;

        ma_sound_set_position(&target->Data.Sound, x, y, z);
        ma_sound_set_velocity(&target->Data.Sound, 0.0f, 0.0f, 0.0f);
        ma_sound_set_looping(&target->Data.Sound, loop ? MA_TRUE : MA_FALSE);
        ma_sound_set_volume(&target->Data.Sound, target->Volume * GetEffectiveBusGain(bus));
        ma_sound_start(&target->Data.Sound);
        return handleId;
    }

    size_t AudioMixer::GetActivePooled2DVoiceCount() const {
        size_t count = 0;
        for (const auto& slot : m_Backend->PooledVoices) {
            if (slot.Active && !slot.Is3D) ++count;
        }
        return count;
    }

    size_t AudioMixer::GetActivePooledVoiceCount() const {
        size_t count = 0;
        for (const auto& slot : m_Backend->PooledVoices) {
            if (slot.Active) ++count;
        }
        return count;
    }

    std::future<bool> AudioMixer::PreloadSoundAsync(const std::string& resolvedPath) {
        BackendState* backend = m_Backend.get();
        return std::async(std::launch::async, [backend, resolvedPath]() -> bool {
            return backend && backend->LoadOrGetSoundBytes(resolvedPath) != nullptr;
        });
    }

    size_t AudioMixer::GetCachedSoundCount() const {
        std::lock_guard<std::mutex> lock(m_Backend->SoundCacheMutex);
        return m_Backend->SoundCache.size();
    }

    void AudioMixer::ClearSoundCache() {
        std::lock_guard<std::mutex> lock(m_Backend->SoundCacheMutex);
        m_Backend->SoundCache.clear();
    }

    void AudioMixer::Tick(Scene* scene, float deltaTime) {
        if (!scene) return;
        const float dt = (std::isfinite(deltaTime) && deltaTime > 0.0f) ? deltaTime : 0.0f;

        const uint64_t sceneId = scene->GetInstanceId();

        // Update procedural VehicleAudioComponent voices (Forza/FMOD-style RPM synth)
        {
            auto& reg = scene->GetRegistry();
            auto& sceneSynths = m_Backend->VehicleSynthVoices[sceneId];
            std::unordered_set<uint32_t> aliveIds;
            auto vView = reg.view<VehicleAudioComponent>();
            for (auto e : vView) {
                const uint32_t eid = static_cast<uint32_t>(e);
                auto& vac = vView.get<VehicleAudioComponent>(e);
                if (!vac.Enabled || !vac.UseProceduralSynth) continue;
                aliveIds.insert(eid);

                float rpm = vac.IdleRPM;
                float throttle = 0.0f;
                int gear = 1;
                float speed = 0.0f;
                if (reg.all_of<VehicleComponent>(e)) {
                    const auto& vc = reg.get<VehicleComponent>(e);
                    rpm = vc.EngineRPM;
                    gear = vc.CurrentGear;
                    speed = vc.CurrentSpeed;
                    const float normRpm = std::clamp((vc.EngineRPM - vc.IdleRPM) / std::max(500.0f, vc.RedlineRPM - vc.IdleRPM), 0.0f, 1.0f);
                    throttle = std::clamp(normRpm * 0.85f + (vc.IsDrifting ? 0.25f : 0.0f), 0.0f, 1.0f);
                }
                vac.CurrentThrottle = throttle;

                auto& voicePtr = sceneSynths[eid];
                if (!voicePtr) {
                    voicePtr = std::make_unique<BackendState::VehicleSynthVoice>();
                    voicePtr->Source = std::make_unique<BackendState::VehicleSynthDataSource>();
                    if (m_Backend->EnsureEngineInitialized()) {
                        static ma_data_source_vtable s_VTable = {
                            &BackendState::VehicleSynthDataSource::OnRead,
                            &BackendState::VehicleSynthDataSource::OnSeek,
                            &BackendState::VehicleSynthDataSource::OnGetDataFormat,
                            &BackendState::VehicleSynthDataSource::OnGetCursor,
                            &BackendState::VehicleSynthDataSource::OnGetLength,
                            nullptr,
                            0
                        };
                        ma_data_source_config cfg = ma_data_source_config_init();
                        cfg.vtable = &s_VTable;
                        if (ma_data_source_init(&cfg, &voicePtr->Source->Base) == MA_SUCCESS) {
                            voicePtr->SourceInitialized = true;
                            if (ma_sound_init_from_data_source(&m_Backend->Engine, &voicePtr->Source->Base, 0, nullptr, &voicePtr->Sound) == MA_SUCCESS) {
                                voicePtr->SoundInitialized = true;
                                ma_sound_start(&voicePtr->Sound);
                            }
                        }
                    }
                }

                VehicleEngineSynthParams params;
                params.Preset = static_cast<VehicleEnginePreset>(std::clamp(vac.Preset, 0, 3));
                params.IdleRPM = vac.IdleRPM;
                params.RedlineRPM = vac.RedlineRPM;
                params.MasterVolume = vac.MasterVolume * GetEffectiveBusGain(AudioBus::SFX);
                params.ExhaustRasp = vac.ExhaustRasp;
                params.TurboWhine = vac.TurboWhine;

                {
                    std::lock_guard<std::mutex> lock(voicePtr->Source->Mutex);
                    voicePtr->Source->Synth.Configure(params);
                    voicePtr->Source->Synth.SetState(rpm, throttle, gear, speed);
                    vac.CurrentFrequencyHz = voicePtr->Source->Synth.GetFundamentalHz();
                }

                if (voicePtr->SoundInitialized && reg.all_of<TransformComponent>(e)) {
                    const auto& pos = reg.get<TransformComponent>(e).Translation;
                    ma_sound_set_position(&voicePtr->Sound, pos.x, pos.y, pos.z);
                }
            }
            for (auto it = sceneSynths.begin(); it != sceneSynths.end(); ) {
                if (!aliveIds.contains(it->first)) {
                    if (it->second) m_Backend->ReleaseVehicleSynthVoice(*it->second);
                    it = sceneSynths.erase(it);
                } else {
                    ++it;
                }
            }
        }
        auto hasMusicEntity = [&](uint32_t id) -> bool {
            auto it = m_Backend->MusicEntities.find(sceneId);
            return it != m_Backend->MusicEntities.end() && it->second.contains(id);
        };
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
                            if (hasMusicEntity(id)) destroyMusic.push_back(id);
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
        if (!m_Backend->EnsureEngineInitialized()) {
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

        // Sync active 3D listener transform and velocity (for native miniaudio panning, attenuation & Doppler).
        {
            auto listenerView = reg.view<TransformComponent, AudioListenerComponent>();
            for (auto ent : listenerView) {
                const auto& listener = listenerView.get<AudioListenerComponent>(ent);
                if (!listener.IsActive) continue;
                const auto& tr = listenerView.get<TransformComponent>(ent);
                const glm::vec3 pos = tr.Translation;
                const glm::quat q(tr.Rotation);
                const glm::vec3 forward = q * glm::vec3(0.0f, 0.0f, -1.0f);
                const glm::vec3 up = q * glm::vec3(0.0f, 1.0f, 0.0f);
                glm::vec3 vel(0.0f);
                if (const auto* vc = reg.try_get<VelocityComponent>(ent)) {
                    vel = vc->LinearVelocity;
                } else {
                    auto& lc = m_Backend->Listeners[sceneId];
                    if (lc.HasLastPosition && dt > 0.0001f) {
                        vel = (pos - lc.LastPosition) / dt;
                    }
                    lc.LastPosition = pos;
                    lc.HasLastPosition = true;
                }
                ma_engine_listener_set_position(&m_Backend->Engine, 0, pos.x, pos.y, pos.z);
                ma_engine_listener_set_direction(&m_Backend->Engine, 0, forward.x, forward.y, forward.z);
                ma_engine_listener_set_world_up(&m_Backend->Engine, 0, up.x, up.y, up.z);
                ma_engine_listener_set_velocity(&m_Backend->Engine, 0, vel.x, vel.y, vel.z);
                break;
            }
        }

        // Update pooled 2D/3D voices (zero ECS entities)
        for (auto& slot : m_Backend->PooledVoices) {
            if (!slot.Active || slot.SceneId != sceneId) continue;
            if (!slot.Data.Initialized || (!slot.Paused && !slot.IsLooping && ma_sound_at_end(&slot.Data.Sound))) {
                BackendState::ReleasePooledSlot(slot);
                continue;
            }
            if (slot.HasFade && slot.Fade.Duration > 0.0001f) {
                slot.Fade.Elapsed = std::min(slot.Fade.Duration, slot.Fade.Elapsed + dt);
                const float t = std::clamp(slot.Fade.Elapsed / slot.Fade.Duration, 0.0f, 1.0f);
                const float smooth = t * t * (3.0f - 2.0f * t);
                slot.Fade.CurrentGain = slot.Fade.StartGain + (slot.Fade.TargetGain - slot.Fade.StartGain) * smooth;
                if (t >= 1.0f) {
                    slot.Fade.CurrentGain = slot.Fade.TargetGain;
                    if (slot.Fade.StopOnFinish) {
                        BackendState::ReleasePooledSlot(slot);
                        continue;
                    }
                    if (slot.Fade.TargetGain >= 0.9999f) {
                        slot.HasFade = false;
                    } else {
                        slot.Fade.Duration = 0.0f;
                    }
                }
            }
            const float fadeGain = slot.HasFade ? std::clamp(slot.Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
            const float gain = slot.Paused ? 0.0f : (slot.Volume * GetEffectiveBusGain(slot.Bus) * fadeGain);
            ma_sound_set_volume(&slot.Data.Sound, gain);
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
                if (hasMusicEntity(id)) destroyMusic.push_back(id);
                continue;
            }

            if (voiceIt != voices.end() && (voiceIt->second->SourcePath != asc.SoundPath || voiceIt->second->Is3D != asc.Is3D)) {
                BackendState::ReleaseVoice(*voiceIt->second);
                voices.erase(voiceIt);
                voiceIt = voices.end();
            }
            if (voiceIt == voices.end()) {
                auto voice = std::make_unique<BackendState::Voice>();
                const ma_result result = m_Backend->InitVoiceFromCache(*voice, asc.SoundPath, asc.Is3D, asc.MinDistance, asc.MaxDistance);
                if (result != MA_SUCCESS) {
                    ENG_CORE_WARN("AudioMixer: Failed to load audio source '{0}' (error {1}).", asc.SoundPath, static_cast<int>(result));
                    BackendState::ReleaseVoice(*voice);
                    asc.IsPlaying = false;
                    if (hasMusicEntity(id)) destroyMusic.push_back(id);
                    continue;
                }
                voiceIt = voices.emplace(id, std::move(voice)).first;
            }

            auto& voice = *voiceIt->second;
            ma_sound_set_looping(&voice.Sound, asc.IsLooping ? MA_TRUE : MA_FALSE);
            const float safePitch = (std::isfinite(asc.Pitch) && asc.Pitch > 0.01f) ? asc.Pitch : 0.01f;
            ma_sound_set_pitch(&voice.Sound, safePitch);
            if (asc.Is3D) {
                BackendState::ConfigureSpatial3D(voice.Sound, asc.MinDistance, asc.MaxDistance);
                if (const auto* tr = reg.try_get<TransformComponent>(entity)) {
                    const glm::vec3 pos = tr->Translation;
                    glm::vec3 vel(0.0f);
                    if (const auto* vc = reg.try_get<VelocityComponent>(entity)) {
                        vel = vc->LinearVelocity;
                    } else if (voice.HasLastPosition && dt > 0.0001f) {
                        vel = (pos - voice.LastPosition) / dt;
                    }
                    voice.LastPosition = pos;
                    voice.HasLastPosition = true;
                    ma_sound_set_position(&voice.Sound, pos.x, pos.y, pos.z);
                    ma_sound_set_velocity(&voice.Sound, vel.x, vel.y, vel.z);
                }
            }
            // For 3D voices, let miniaudio apply native distance attenuation/panning without double-attenuating.
            const float sourceGain = asc.Is3D
                ? ComputeSourceGain(scene, id, asc, 1.0f, asc.OcclusionFactor)
                : ComputeSourceGain(scene, id, asc);
            ma_sound_set_volume(&voice.Sound, sourceGain);
            if (asc.IsPaused || asc.PausedByScene) {
                if (ma_sound_is_playing(&voice.Sound)) ma_sound_stop(&voice.Sound);
            } else if (!asc.IsLooping && ma_sound_at_end(&voice.Sound)) {
                asc.IsPlaying = false;
                BackendState::ReleaseVoice(voice);
                voices.erase(id);
                if (hasMusicEntity(id)) destroyMusic.push_back(id);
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

        if (!destroyMusic.empty()) {
            std::sort(destroyMusic.begin(), destroyMusic.end());
            destroyMusic.erase(std::unique(destroyMusic.begin(), destroyMusic.end()), destroyMusic.end());
            auto musicMapIt = m_Backend->MusicEntities.find(sceneId);
            if (musicMapIt != m_Backend->MusicEntities.end()) {
                auto& transientMusic = musicMapIt->second;
                for (uint32_t id : destroyMusic) {
                    if (!transientMusic.erase(id)) continue;
                    const entt::entity entity = static_cast<entt::entity>(id);
                    if (reg.valid(entity)) scene->DestroyEntity(Entity(entity, scene));
                }
                if (transientMusic.empty()) m_Backend->MusicEntities.erase(musicMapIt);
            }
        }
        RefreshSceneMix(scene);
    }

    bool AudioMixer::PauseSource(Scene* scene, uint32_t entityId) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            slot->Paused = true;
            slot->PausedByScene = false;
            if (slot->Data.Initialized && ma_sound_is_playing(&slot->Data.Sound)) {
                ma_sound_stop(&slot->Data.Sound);
            }
            return true;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return false;
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        if (asc.IsPlaying) {
            asc.IsPaused = true;
            asc.PausedByScene = false;
            asc.CurrentVolume = 0.0f;
        }
        return true;
    }

    bool AudioMixer::ResumeSource(Scene* scene, uint32_t entityId) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            slot->Paused = false;
            slot->PausedByScene = false;
            if (slot->Data.Initialized) {
                const float fadeGain = slot->HasFade ? std::clamp(slot->Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
                ma_sound_set_volume(&slot->Data.Sound, slot->Volume * GetEffectiveBusGain(slot->Bus) * fadeGain);
                ma_sound_start(&slot->Data.Sound);
            }
            return true;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return false;
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        asc.IsPaused = false;
        asc.PausedByScene = false;
        asc.CurrentVolume = ComputeSourceGain(scene, entityId, asc);
        return true;
    }

    bool AudioMixer::StopSource(Scene* scene, uint32_t entityId) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            BackendState::ReleasePooledSlot(*slot);
            return true;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return false;
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        asc.IsPlaying = false;
        asc.IsPaused = false;
        asc.PausedByScene = false;
        asc.CurrentVolume = 0.0f;
        return true;
    }

    bool AudioMixer::IsSourcePlaying(Scene* scene, uint32_t entityId) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            return slot->SceneId == scene->GetInstanceId() && slot->Active && !slot->Paused;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return false;
        const auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        return asc.IsPlaying && !asc.IsPaused;
    }

    bool AudioMixer::IsSourcePaused(Scene* scene, uint32_t entityId) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            return slot->SceneId == scene->GetInstanceId() && slot->Active && slot->Paused;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return false;
        return scene->GetRegistry().get<AudioSourceComponent>(handle).IsPaused;
    }

    float AudioMixer::GetSourceVolume(Scene* scene, uint32_t entityId) const {
        if (!scene) return 0.0f;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            return (slot->SceneId == scene->GetInstanceId() && slot->Active) ? slot->Volume : 0.0f;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return 0.0f;
        return scene->GetRegistry().get<AudioSourceComponent>(handle).Volume;
    }

    float AudioMixer::GetSourceCurrentVolume(Scene* scene, uint32_t entityId) const {
        if (!scene) return 0.0f;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId() || !slot->Active || slot->Paused) return 0.0f;
            const float fadeGain = slot->HasFade ? std::clamp(slot->Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
            return slot->Volume * GetEffectiveBusGain(slot->Bus) * fadeGain;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return 0.0f;
        return scene->GetRegistry().get<AudioSourceComponent>(handle).CurrentVolume;
    }

    AudioBus AudioMixer::GetSourceBus(Scene* scene, uint32_t entityId) const {
        if (!scene) return AudioBus::SFX;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            return (slot->SceneId == scene->GetInstanceId() && slot->Active) ? slot->Bus : AudioBus::SFX;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) return AudioBus::SFX;
        return scene->GetRegistry().get<AudioSourceComponent>(handle).Bus;
    }

    void AudioMixer::SetScenePaused(Scene* scene, bool paused) const {
        if (!scene) return;
        const uint64_t sceneId = scene->GetInstanceId();
        for (auto& slot : m_Backend->PooledVoices) {
            if (!slot.Active || slot.SceneId != sceneId) continue;
            if (paused) {
                if (!slot.Paused) {
                    slot.Paused = true;
                    slot.PausedByScene = true;
                    if (slot.Data.Initialized && ma_sound_is_playing(&slot.Data.Sound)) {
                        ma_sound_stop(&slot.Data.Sound);
                    }
                }
            } else if (slot.PausedByScene) {
                slot.PausedByScene = false;
                slot.Paused = false;
                if (slot.Data.Initialized) {
                    const float fadeGain = slot.HasFade ? std::clamp(slot.Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
                    ma_sound_set_volume(&slot.Data.Sound, slot.Volume * GetEffectiveBusGain(slot.Bus) * fadeGain);
                    ma_sound_start(&slot.Data.Sound);
                }
            }
        }
        scene->GetRegistry().view<AudioSourceComponent>().each([this, paused](auto entity, auto& asc) {
            (void)entity;
            if (paused) {
                if (asc.IsPlaying && !asc.IsPaused) {
                    asc.IsPaused = true;
                    asc.PausedByScene = true;
                    asc.CurrentVolume = 0.0f;
                }
            } else if (asc.PausedByScene) {
                asc.PausedByScene = false;
                asc.IsPaused = false;
                asc.CurrentVolume = ComputeSourceGain(asc);
            }
        });
    }

    bool AudioMixer::SetSourceVolume(Scene* scene, uint32_t entityId, float volume) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            slot->Volume = std::clamp(volume, 0.0f, 1.0f);
            if (slot->Data.Initialized && !slot->Paused) {
                const float fadeGain = slot->HasFade ? std::clamp(slot->Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
                ma_sound_set_volume(&slot->Data.Sound, slot->Volume * GetEffectiveBusGain(slot->Bus) * fadeGain);
            }
            return true;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) {
            return false;
        }
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        asc.Volume = std::clamp(volume, 0.0f, 1.0f);
        asc.CurrentVolume = ComputeSourceGain(asc);
        return true;
    }

    bool AudioMixer::SetSourcePitch(Scene* scene, uint32_t entityId, float pitch) const {
        if (!scene) return false;
        const float safePitch = (std::isfinite(pitch) && pitch > 0.01f) ? std::clamp(pitch, 0.1f, 4.0f) : 1.0f;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            if (slot->Data.Initialized) {
                ma_sound_set_pitch(&slot->Data.Sound, safePitch);
                return true;
            }
            return false;
        }
        entt::entity handle = static_cast<entt::entity>(entityId);
        if (!scene->GetRegistry().valid(handle) || !scene->GetRegistry().all_of<AudioSourceComponent>(handle)) {
            return false;
        }
        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(handle);
        asc.Pitch = safePitch;
        if (auto sIt = m_Backend->Voices.find(scene->GetInstanceId()); sIt != m_Backend->Voices.end()) {
            if (auto vIt = sIt->second.find(entityId); vIt != sIt->second.end() && vIt->second && vIt->second->Initialized) {
                ma_sound_set_pitch(&vIt->second->Sound, safePitch);
            }
        }
        return true;
    }

    bool AudioMixer::SetSourceBus(Scene* scene, uint32_t entityId, AudioBus bus) const {
        if (!scene) return false;
        if (auto* slot = m_Backend->FindPooledSlot(entityId)) {
            if (slot->SceneId != scene->GetInstanceId()) return false;
            slot->Bus = bus;
            if (slot->Data.Initialized && !slot->Paused) {
                const float fadeGain = slot->HasFade ? std::clamp(slot->Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
                ma_sound_set_volume(&slot->Data.Sound, slot->Volume * GetEffectiveBusGain(slot->Bus) * fadeGain);
            }
            return true;
        }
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
        const uint64_t sceneId = scene->GetInstanceId();
        for (auto& slot : m_Backend->PooledVoices) {
            if (slot.Active && slot.SceneId == sceneId && (bus == AudioBus::Master || slot.Bus == bus) && !slot.Paused) {
                slot.Paused = true;
                slot.PausedByScene = false;
                if (slot.Data.Initialized && ma_sound_is_playing(&slot.Data.Sound)) {
                    ma_sound_stop(&slot.Data.Sound);
                }
            }
        }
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
        const uint64_t sceneId = scene->GetInstanceId();
        for (auto& slot : m_Backend->PooledVoices) {
            if (slot.Active && slot.SceneId == sceneId && (bus == AudioBus::Master || slot.Bus == bus) && slot.Paused) {
                slot.Paused = false;
                slot.PausedByScene = false;
                if (slot.Data.Initialized) {
                    const float fadeGain = slot.HasFade ? std::clamp(slot.Fade.CurrentGain, 0.0f, 1.0f) : 1.0f;
                    ma_sound_set_volume(&slot.Data.Sound, slot.Volume * GetEffectiveBusGain(slot.Bus) * fadeGain);
                    ma_sound_start(&slot.Data.Sound);
                }
            }
        }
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
        const uint64_t sceneId = scene->GetInstanceId();
        for (auto& slot : m_Backend->PooledVoices) {
            if (slot.Active && slot.SceneId == sceneId && (bus == AudioBus::Master || slot.Bus == bus)) {
                BackendState::ReleasePooledSlot(slot);
            }
        }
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
