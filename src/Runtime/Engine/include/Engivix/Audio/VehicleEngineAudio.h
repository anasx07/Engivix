#pragma once

#include "Engivix/Core.h"
#include <cstdint>

namespace Engivix {

    enum class VehicleEnginePreset : int {
        Inline4    = 0,
        V6Sport    = 1,
        V8Muscle   = 2,
        ElectricEV = 3
    };

    struct VehicleEngineSynthParams {
        VehicleEnginePreset Preset = VehicleEnginePreset::V6Sport;
        float IdleRPM = 850.0f;
        float RedlineRPM = 7000.0f;
        float MasterVolume = 0.35f;
        float ExhaustRasp = 0.45f;   // 0..1 harmonic / soft-clip growl
        float TurboWhine = 0.25f;    // 0..1 high-frequency whine under throttle
    };

    // Pure CPU multi-layer Forza/FMOD-style procedural vehicle engine synthesizer.
    // Works with ZERO .wav assets required and is 100% deterministic & unit-testable.
    class ENGIVIX_API VehicleEngineSynth {
    public:
        void Configure(const VehicleEngineSynthParams& params);
        void SetState(float rpm, float throttle01, int gear, float speedMps);

        // Generates mono float PCM samples in [-1, 1] at sampleRate Hz.
        void GenerateSamples(float* outMono, uint32_t frameCount, float sampleRate);

        // Instantaneous computed firing frequency in Hz (exposed for diagnostics & tests).
        float GetFundamentalHz() const;
        float GetNormalizedRPM() const { return m_NormRPM; }
        bool IsRevLimiting() const { return m_NormRPM >= 0.96f; }
        float GetShiftPopEnvelope() const { return m_ShiftPopEnv; }

        void Reset();

    private:
        VehicleEngineSynthParams m_Params{};
        float m_TargetRPM = 850.0f;
        float m_CurrentRPM = 850.0f;
        float m_NormRPM = 0.0f;
        float m_Throttle = 0.0f;
        float m_SpeedMps = 0.0f;
        int m_LastGear = 1;
        float m_ShiftPopEnv = 0.0f;

        double m_Phase = 0.0;
        double m_SubPhase = 0.0;
        double m_TurboPhase = 0.0;
        double m_LimiterPhase = 0.0;
    };

} // namespace Engivix
