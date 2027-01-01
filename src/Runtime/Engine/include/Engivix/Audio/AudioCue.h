#pragma once

#include "Engivix/Core.h"
#include "Engivix/Audio/AudioMixer.h"
#include <cstdint>
#include <string>
#include <vector>

namespace Engivix {

    class Scene;

    struct AudioCueVariant {
        std::string SoundPath;
        float Weight = 1.0f;
        float VolumeScale = 1.0f;
        float PitchScale = 1.0f;
    };

    struct AudioCueSelection {
        int Index = -1;
        std::string SoundPath;
        float Volume = 1.0f;
        float Pitch = 1.0f;
    };

    // Data-driven UE5/Wwise-style Sound Cue Container (.excue JSON asset).
    // Supports weighted random selection, anti-repetition, volume/pitch randomization,
    // cooldown throttling, and concurrency limits.
    struct ENGIVIX_API AudioCueAsset {
        std::string Name = "NewAudioCue";
        std::string Category = "SFX";
        AudioBus Bus = AudioBus::SFX;
        std::vector<AudioCueVariant> Variants;

        float VolumeMin = 0.90f;
        float VolumeMax = 1.00f;
        float PitchMin = 0.95f;
        float PitchMax = 1.05f;

        bool AvoidLastIndex = true;
        float CooldownSeconds = 0.0f;
        int MaxConcurrentVoices = 4;

        bool Is3D = false;
        float MinDistance = 1.0f;
        float MaxDistance = 30.0f;

        bool IsValid() const { return !Variants.empty(); }

        bool SaveToFile(const std::string& filePath) const;
        static bool LoadFromFile(const std::string& filePath, AudioCueAsset& outCue);
        // Thread-safe mtime-cached loader (returns nullptr on failure).
        static const AudioCueAsset* LoadCached(const std::string& filePath);
    };

    class ENGIVIX_API AudioCuePlayer {
    public:
        static AudioCuePlayer& Get();

        // Deterministic/testable selection with weighted random, anti-repeat, and cooldown check.
        // Pass random01 in [0,1) to keep unit tests 100% reproducible; pass < 0 for internal RNG.
        AudioCueSelection SelectVariant(const std::string& cueKey,
                                        const AudioCueAsset& cue,
                                        double nowSeconds,
                                        float volumeMultiplier = 1.0f,
                                        float randomVariant01 = -1.0f,
                                        float randomVolume01 = -1.0f,
                                        float randomPitch01 = -1.0f);

        uint32_t PlayCue2D(Scene* scene, const AudioCueAsset& cue, float volumeMultiplier = 1.0f, const std::string& cueKeyOverride = "");
        uint32_t PlayCue2D(Scene* scene, const std::string& cueFilePath, float volumeMultiplier = 1.0f);

        uint32_t PlayCue3D(Scene* scene, const AudioCueAsset& cue, float x, float y, float z, float volumeMultiplier = 1.0f, const std::string& cueKeyOverride = "");
        uint32_t PlayCue3D(Scene* scene, const std::string& cueFilePath, float x, float y, float z, float volumeMultiplier = 1.0f);

        void ResetState();
    };

} // namespace Engivix
