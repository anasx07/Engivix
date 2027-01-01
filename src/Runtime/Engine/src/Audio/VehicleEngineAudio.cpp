#include "Engivix/Audio/VehicleEngineAudio.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    namespace {
        constexpr double kTwoPi = 6.28318530717958647692;

        float CylinderCountForPreset(VehicleEnginePreset preset) {
            switch (preset) {
                case VehicleEnginePreset::Inline4:    return 4.0f;
                case VehicleEnginePreset::V6Sport:    return 6.0f;
                case VehicleEnginePreset::V8Muscle:   return 8.0f;
                case VehicleEnginePreset::ElectricEV: return 2.0f;
                default:                              return 6.0f;
            }
        }
    }

    void VehicleEngineSynth::Configure(const VehicleEngineSynthParams& params) {
        m_Params = params;
        m_Params.IdleRPM = std::max(100.0f, m_Params.IdleRPM);
        m_Params.RedlineRPM = std::max(m_Params.IdleRPM + 500.0f, m_Params.RedlineRPM);
        m_Params.MasterVolume = std::clamp(m_Params.MasterVolume, 0.0f, 1.0f);
        m_Params.ExhaustRasp = std::clamp(m_Params.ExhaustRasp, 0.0f, 1.0f);
        m_Params.TurboWhine = std::clamp(m_Params.TurboWhine, 0.0f, 1.0f);
    }

    void VehicleEngineSynth::Reset() {
        m_TargetRPM = m_Params.IdleRPM;
        m_CurrentRPM = m_Params.IdleRPM;
        m_NormRPM = 0.0f;
        m_Throttle = 0.0f;
        m_SpeedMps = 0.0f;
        m_LastGear = 1;
        m_ShiftPopEnv = 0.0f;
        m_Phase = 0.0;
        m_SubPhase = 0.0;
        m_TurboPhase = 0.0;
        m_LimiterPhase = 0.0;
    }

    void VehicleEngineSynth::SetState(float rpm, float throttle01, int gear, float speedMps) {
        const float safeRpm = std::isfinite(rpm) ? rpm : m_Params.IdleRPM;
        m_TargetRPM = std::clamp(safeRpm, m_Params.IdleRPM * 0.5f, m_Params.RedlineRPM * 1.05f);
        m_Throttle = std::isfinite(throttle01) ? std::clamp(throttle01, 0.0f, 1.0f) : 0.0f;
        m_SpeedMps = std::isfinite(speedMps) ? std::fabs(speedMps) : 0.0f;

        if (gear > m_LastGear && m_LastGear >= 1 && m_NormRPM > 0.35f) {
            // Trigger crisp upshift exhaust pop / bark envelope
            m_ShiftPopEnv = 1.0f;
        }
        m_LastGear = gear;
        m_NormRPM = std::clamp((m_TargetRPM - m_Params.IdleRPM) / (m_Params.RedlineRPM - m_Params.IdleRPM), 0.0f, 1.0f);
    }

    float VehicleEngineSynth::GetFundamentalHz() const {
        if (m_Params.Preset == VehicleEnginePreset::ElectricEV) {
            return 110.0f + m_NormRPM * 980.0f;
        }
        const float cyl = CylinderCountForPreset(m_Params.Preset);
        // 4-stroke firing frequency: (cyl / 2) * (RPM / 60)
        return std::max(18.0f, (cyl * 0.5f) * (m_CurrentRPM / 60.0f));
    }

    void VehicleEngineSynth::GenerateSamples(float* outMono, uint32_t frameCount, float sampleRate) {
        if (!outMono || frameCount == 0 || sampleRate <= 1.0f) return;

        const double invSr = 1.0 / static_cast<double>(sampleRate);
        const float rpmSmoothCoeff = std::clamp(18.0f * static_cast<float>(invSr), 0.0001f, 0.1f);
        const float popDecay = std::exp(-16.0f * static_cast<float>(invSr));
        const bool isEV = (m_Params.Preset == VehicleEnginePreset::ElectricEV);

        for (uint32_t i = 0; i < frameCount; ++i) {
            m_CurrentRPM += (m_TargetRPM - m_CurrentRPM) * rpmSmoothCoeff;
            const float normRpm = std::clamp(
                (m_CurrentRPM - m_Params.IdleRPM) / (m_Params.RedlineRPM - m_Params.IdleRPM), 0.0f, 1.0f);

            const float f0 = GetFundamentalHz();
            m_Phase += kTwoPi * static_cast<double>(f0) * invSr;
            if (m_Phase >= kTwoPi) m_Phase -= kTwoPi;

            m_SubPhase += kTwoPi * static_cast<double>(f0 * 0.5f) * invSr;
            if (m_SubPhase >= kTwoPi) m_SubPhase -= kTwoPi;

            const double turboHz = isEV ? (320.0 + normRpm * 2200.0) : (900.0 + normRpm * 3400.0);
            m_TurboPhase += kTwoPi * turboHz * invSr;
            if (m_TurboPhase >= kTwoPi) m_TurboPhase -= kTwoPi;

            float sample = 0.0f;
            if (isEV) {
                const float whine = static_cast<float>(std::sin(m_Phase) * 0.45 + std::sin(m_Phase * 2.0) * 0.18);
                const float inverter = static_cast<float>(std::sin(m_TurboPhase)) * (0.12f + m_Params.TurboWhine * 0.25f) * normRpm;
                sample = (whine + inverter) * (0.25f + 0.75f * (0.35f * m_Throttle + 0.65f * normRpm));
            } else {
                const float h1 = static_cast<float>(std::sin(m_Phase));
                const float h2 = static_cast<float>(std::sin(m_Phase * 2.0));
                const float h3 = static_cast<float>(std::sin(m_Phase * 3.0));
                const float sub = static_cast<float>(std::sin(m_SubPhase));

                const float rasp = m_Params.ExhaustRasp * (0.4f + 0.6f * m_Throttle);
                float body = sub * 0.34f + h1 * 0.46f + h2 * (0.22f + 0.22f * rasp) + h3 * (0.08f + 0.18f * rasp);

                // Soft-clip exhaust saturation under load/throttle
                const float drive = 1.0f + rasp * 1.8f;
                body = std::tanh(body * drive);

                // Subtle turbo spool whine
                const float turbo = static_cast<float>(std::sin(m_TurboPhase)) * m_Params.TurboWhine * (normRpm * normRpm) * (0.2f + 0.8f * m_Throttle) * 0.22f;

                // Upshift pop / bark
                const float pop = m_ShiftPopEnv * sub * 0.45f;
                m_ShiftPopEnv *= popDecay;

                // Rev-limiter fuel-cut stutter above 96% redline
                float limiterGate = 1.0f;
                if (normRpm >= 0.96f) {
                    m_LimiterPhase += kTwoPi * 16.0 * invSr;
                    if (m_LimiterPhase >= kTwoPi) m_LimiterPhase -= kTwoPi;
                    limiterGate = (std::sin(m_LimiterPhase) > -0.15) ? 1.0f : 0.15f;
                } else {
                    m_LimiterPhase = 0.0;
                }

                const float loadGain = 0.38f + 0.42f * normRpm + 0.20f * m_Throttle;
                sample = (body * loadGain + turbo + pop) * limiterGate;
            }

            outMono[i] = std::clamp(sample * m_Params.MasterVolume, -1.0f, 1.0f);
        }
    }

} // namespace Engivix
