#pragma once

#include "Engivix/Core.h"
#include <array>
#include <cstdint>
#include <future>
#include <string>
#include <unordered_map>
#include <memory>

namespace Engivix {

    class Scene;
    struct AudioSourceComponent;

    enum class AudioBus : uint8_t {
        Master = 0,
        SFX    = 1,
        Music  = 2,
        UI     = 3
    };

    class ENGIVIX_API AudioMixer {
    public:
        static AudioMixer& Get();

        void ResetDefaults();

        void SetBusVolume(AudioBus bus, float volume);
        float GetBusVolume(AudioBus bus) const;

        void SetBusMuted(AudioBus bus, bool muted);
        bool IsBusMuted(AudioBus bus) const;

        // Effective linear gain multiplier [0, 1] combining Master and specific bus gain/mute.
        float GetEffectiveBusGain(AudioBus bus) const;

        // Computes final CurrentVolume for an AudioSourceComponent including bus, mute, and spatial factors.
        float ComputeSourceGain(const AudioSourceComponent& asc, float spatialAttenuation = 1.0f, float occlusion = 0.0f) const;
        float ComputeSourceGain(Scene* scene, uint32_t entityId, const AudioSourceComponent& asc, float spatialAttenuation = 1.0f, float occlusion = 0.0f) const;

        // Fire-and-forget and looping pooled 2D/3D playback (zero ECS entity allocation).
        // Returns a handle with kPooledVoiceHandleBit set, or 0 if playback could not start.
        static constexpr uint32_t kPooledVoiceHandleBit = 0x80000000u;
        static constexpr size_t kMaxPooled2DVoices = 32;
        static constexpr size_t kMaxPooledVoices = 64;
        uint32_t PlayOneShot2D(Scene* scene, const std::string& resolvedPath, float volume = 1.0f, AudioBus bus = AudioBus::SFX);
        uint32_t PlayPooled2D(Scene* scene, const std::string& resolvedPath, float volume = 1.0f, bool loop = false, AudioBus bus = AudioBus::SFX);
        uint32_t PlayPooled3D(Scene* scene, const std::string& resolvedPath, float x, float y, float z,
                              float volume = 1.0f, float minDist = 1.0f, float maxDist = 30.0f,
                              bool loop = false, AudioBus bus = AudioBus::SFX);
        size_t GetActivePooled2DVoiceCount() const;
        size_t GetActivePooledVoiceCount() const;

        // Sound asset memory cache (avoids re-reading .wav files from disk on every play).
        // PreloadSoundAsync loads bytes on a background thread with zero main-thread hitch.
        std::future<bool> PreloadSoundAsync(const std::string& resolvedPath);
        size_t GetCachedSoundCount() const;
        void ClearSoundCache();

        // Active voice runtime controls (supports both pooled voice handles and ECS AudioSourceComponent IDs).
        bool PauseSource(Scene* scene, uint32_t entityId) const;
        bool ResumeSource(Scene* scene, uint32_t entityId) const;
        bool StopSource(Scene* scene, uint32_t entityId) const;
        bool IsSourcePlaying(Scene* scene, uint32_t entityId) const;
        bool IsSourcePaused(Scene* scene, uint32_t entityId) const;
        float GetSourceVolume(Scene* scene, uint32_t entityId) const;
        float GetSourceCurrentVolume(Scene* scene, uint32_t entityId) const;
        AudioBus GetSourceBus(Scene* scene, uint32_t entityId) const;
        bool SetSourceVolume(Scene* scene, uint32_t entityId, float volume) const;
        bool SetSourceBus(Scene* scene, uint32_t entityId, AudioBus bus) const;
        bool SetSourcePitch(Scene* scene, uint32_t entityId, float pitch) const;
        void SetScenePaused(Scene* scene, bool paused) const;
        void PauseBus(Scene* scene, AudioBus bus) const;
        void ResumeBus(Scene* scene, AudioBus bus) const;
        void StopBus(Scene* scene, AudioBus bus) const;
        void RefreshSceneMix(Scene* scene) const;

        // Music playback & smooth fade / crossfade controls
        uint32_t PlayMusic(Scene* scene, const std::string& resolvedPath, float volume = 0.7f, bool loop = true, float fadeInSec = 0.0f);
        uint32_t CrossfadeMusic(Scene* scene, const std::string& resolvedPath, float fadeSec = 1.0f, float volume = 0.7f, bool loop = true);
        void StopMusic(Scene* scene, float fadeOutSec = 0.0f);
        bool FadeSourceGain(Scene* scene, uint32_t entityId, float targetGain, float durationSec, bool stopOnFinish = false);
        float GetVoiceFadeGain(Scene* scene, uint32_t entityId) const;
        void ClearSceneFades(Scene* scene);
        void Tick(Scene* scene, float deltaTime);

        // Persistence via Saved/Config/GameUserSettings.json ("Audio" section)
        bool LoadUserSettings(const std::string& projectRoot = "");
        bool SaveUserSettings(const std::string& projectRoot = "") const;

        static AudioBus ParseAudioBus(const std::string& name);
        static const char* AudioBusToString(AudioBus bus);

    private:
        AudioMixer();
        ~AudioMixer();

        struct BackendState;

        struct VoiceFadeState {
            float CurrentGain = 1.0f;
            float StartGain = 1.0f;
            float TargetGain = 1.0f;
            float Elapsed = 0.0f;
            float Duration = 0.0f;
            bool StopOnFinish = false;
        };

        static constexpr size_t kBusCount = 4;
        std::array<float, kBusCount> m_BusVolumes = { 1.0f, 1.0f, 1.0f, 1.0f };
        std::array<bool, kBusCount>  m_BusMuted   = { false, false, false, false };
        std::unordered_map<uint64_t, std::unordered_map<uint32_t, VoiceFadeState>> m_SceneFades;
        std::unique_ptr<BackendState> m_Backend;
    };

}
