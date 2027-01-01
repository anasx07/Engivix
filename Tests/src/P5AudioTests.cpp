#include <gtest/gtest.h>
#include "Engivix/Audio/AudioCue.h"
#include "Engivix/Audio/VehicleEngineAudio.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include <cmath>
#include <filesystem>
#include <vector>

using namespace Engivix;

TEST(AudioCueTests, SaveLoadRoundTripAndWeightedAntiRepeat) {
    AudioCuePlayer::Get().ResetState();

    AudioCueAsset cue;
    cue.Name = "FootstepStone";
    cue.Category = "Footstep";
    cue.Bus = AudioBus::SFX;
    cue.VolumeMin = 0.8f;
    cue.VolumeMax = 1.0f;
    cue.PitchMin = 0.9f;
    cue.PitchMax = 1.1f;
    cue.AvoidLastIndex = true;
    cue.CooldownSeconds = 0.1f;
    cue.MaxConcurrentVoices = 4;
    cue.Is3D = true;
    cue.MinDistance = 2.0f;
    cue.MaxDistance = 25.0f;
    cue.Variants = {
        { "Content/Audio/step1.wav", 1.0f, 1.0f, 1.0f },
        { "Content/Audio/step2.wav", 2.0f, 0.95f, 1.05f },
        { "Content/Audio/step3.wav", 1.0f, 1.0f, 1.0f }
    };

    const auto tmpPath = std::filesystem::temp_directory_path() / "engivix_p5_footstep.excue";
    ASSERT_TRUE(cue.SaveToFile(tmpPath.string()));

    AudioCueAsset loaded;
    ASSERT_TRUE(AudioCueAsset::LoadFromFile(tmpPath.string(), loaded));
    EXPECT_EQ(loaded.Name, "FootstepStone");
    EXPECT_EQ(loaded.Variants.size(), 3u);
    EXPECT_EQ(loaded.Bus, AudioBus::SFX);
    EXPECT_TRUE(loaded.Is3D);
    EXPECT_NEAR(loaded.VolumeMin, 0.8f, 1e-4f);
    EXPECT_NEAR(loaded.PitchMax, 1.1f, 1e-4f);

    // Anti-repeat + deterministic selection
    auto s1 = AudioCuePlayer::Get().SelectVariant("test_cue", loaded, 1.0, 1.0f, 0.0f, 0.5f, 0.5f);
    EXPECT_EQ(s1.Index, 0);
    EXPECT_NEAR(s1.Volume, 0.9f, 1e-4f);
    EXPECT_NEAR(s1.Pitch, 1.0f, 1e-4f);

    // Cooldown rejects immediate replay
    auto blocked = AudioCuePlayer::Get().SelectVariant("test_cue", loaded, 1.02, 1.0f, 0.0f, 0.5f, 0.5f);
    EXPECT_EQ(blocked.Index, -1);

    // After cooldown expires, AvoidLastIndex guarantees we never repeat index 0
    auto s2 = AudioCuePlayer::Get().SelectVariant("test_cue", loaded, 1.25, 1.0f, 0.0f, 0.5f, 0.5f);
    EXPECT_NE(s2.Index, s1.Index);
    EXPECT_GE(s2.Index, 0);

    std::error_code ec;
    std::filesystem::remove(tmpPath, ec);
}

TEST(VehicleEngineAudioTests, AllPresetsGenerateFiniteBoundedAudioAndScaleWithRPM) {
    const VehicleEnginePreset presets[] = {
        VehicleEnginePreset::Inline4,
        VehicleEnginePreset::V6Sport,
        VehicleEnginePreset::V8Muscle,
        VehicleEnginePreset::ElectricEV
    };

    for (auto preset : presets) {
        VehicleEngineSynth synth;
        VehicleEngineSynthParams params;
        params.Preset = preset;
        params.IdleRPM = 900.0f;
        params.RedlineRPM = 7000.0f;
        params.MasterVolume = 0.5f;
        params.ExhaustRasp = 0.6f;
        params.TurboWhine = 0.3f;
        synth.Configure(params);
        synth.Reset();

        std::vector<float> buf(2048, 0.0f);
        synth.SetState(900.0f, 0.1f, 1, 0.0f);
        synth.GenerateSamples(buf.data(), static_cast<uint32_t>(buf.size()), 48000.0f);
        const float idleHz = synth.GetFundamentalHz();

        synth.SetState(6900.0f, 1.0f, 1, 45.0f);
        EXPECT_TRUE(synth.IsRevLimiting());
        synth.GenerateSamples(buf.data(), static_cast<uint32_t>(buf.size()), 48000.0f);
        const float highHz = synth.GetFundamentalHz();
        EXPECT_GT(highHz, idleHz * 1.5f);

        // Upshift triggers exhaust pop envelope
        synth.SetState(4200.0f, 0.8f, 2, 48.0f);
        EXPECT_GT(synth.GetShiftPopEnvelope(), 0.5f);
        synth.GenerateSamples(buf.data(), static_cast<uint32_t>(buf.size()), 48000.0f);

        for (float s : buf) {
            ASSERT_TRUE(std::isfinite(s));
            ASSERT_GE(s, -1.0f);
            ASSERT_LE(s, 1.0f);
        }
    }
}

TEST(VehicleEngineAudioTests, ComponentTickReadsVehicleTelemetry) {
    Scene scene;
    auto entity = scene.CreateEntity("TestCar");
    auto& vc = entity.AddComponent<VehicleComponent>();
    vc.IdleRPM = 850.0f;
    vc.RedlineRPM = 7000.0f;
    vc.EngineRPM = 4500.0f;
    vc.CurrentGear = 3;
    vc.CurrentSpeed = 32.0f;

    auto& vac = entity.AddComponent<VehicleAudioComponent>();
    vac.Enabled = true;
    vac.Preset = static_cast<int>(VehicleEnginePreset::V8Muscle);
    vac.MasterVolume = 0.0f; // silent during automated test run

    AudioMixer::Get().Tick(&scene, 0.016f);
    EXPECT_GT(vac.CurrentFrequencyHz, 50.0f);
    EXPECT_GT(vac.CurrentThrottle, 0.2f);
}
