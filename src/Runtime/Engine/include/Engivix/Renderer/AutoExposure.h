#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Archive.h"
#include <nlohmann/json.hpp>
#include <glm/glm.hpp>
#include <vector>
#include <string>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace Engivix {

    /**
     * Auto-Exposure Metering Method (Equivalent to EAutoExposureMethod in Unreal Engine 5).
     */
    enum class EAutoExposureMethod {
        Manual = 0,     // Fixed EV100 or Physical Camera (ISO, f-stop, shutter speed)
        Basic = 1,      // Average scene luminance (geometric mean)
        Histogram = 2   // 64-bin logarithmic luminance histogram with percentile filtering
    };

    /**
     * Auto-Exposure & Eye Adaptation Settings (Equivalent to UE5 FPostProcessSettings auto-exposure parameters).
     */
    struct ENGIVIX_API AutoExposureSettings {
        bool Enabled = true;
        EAutoExposureMethod Method = EAutoExposureMethod::Histogram;

        // Luminance bounds in EV100
        // e.g. -4.0 EV (~0.06 cd/m^2, dark night/indoor) to +8.0 EV (~256 cd/m^2, bright outdoor)
        float MinEV100 = -4.0f;
        float MaxEV100 = 8.0f;

        // Adaptation speeds (in EV stops per second / exponential factor)
        // Eye constricts pupil rapidly when moving to bright areas (SpeedUp ~ 3.0),
        // and rods adapt slowly when moving to dark areas (SpeedDown ~ 1.0)
        float SpeedUp = 3.0f;
        float SpeedDown = 1.0f;

        // Exposure compensation in EV stops (+1.0 = 2x brighter, -1.0 = 2x darker)
        float ExposureCompensation = 0.0f;

        // 64-bin Histogram range and percentile filtering
        float HistogramLogMin = -8.0f; // Lowest log2 luminance (-8 EV)
        float HistogramLogMax = 16.0f; // Highest log2 luminance (+16 EV)
        float LowPercentile = 0.10f;   // Lower bound percentile cut (e.g. 10% discards dark vignetting/shadows)
        float HighPercentile = 0.90f;  // Upper bound percentile cut (e.g. 90% discards bright specular glints/sun)

        // Physical Camera Exposure (ISO, Aperture f-stop, Shutter Speed)
        bool ApplyPhysicalCameraExposure = false;
        float Aperture = 2.8f;              // f-number (f-stop, e.g. f/2.8, f/8)
        float ShutterSpeed = 1.0f / 60.0f;  // Shutter time in seconds (e.g. 1/60s, 1/125s)
        float ISO = 100.0f;                 // Sensitivity (e.g. 100, 400, 800)

        // Manual fixed exposure when Method == Manual and ApplyPhysicalCameraExposure is false
        float FixedEV100 = 0.0f;

        /**
         * Computes physical camera EV100:
         * EV100 = log2((N^2 / t) * (100 / S))
         * where N = Aperture, t = ShutterSpeed, S = ISO.
         */
        float CalculatePhysicalEV100() const {
            float f2 = Aperture * Aperture;
            float safeISO = std::max(1.0f, ISO);
            float safeShutter = std::max(0.00001f, ShutterSpeed);
            return std::log2((f2 / safeShutter) * (100.0f / safeISO));
        }

        void Serialize(IArchive& ar) {
            ar.Serialize("Enabled", Enabled);
            int32_t method = static_cast<int32_t>(Method);
            ar.Serialize("Method", method);
            Method = static_cast<EAutoExposureMethod>(method);
            ar.Serialize("MinEV100", MinEV100);
            ar.Serialize("MaxEV100", MaxEV100);
            ar.Serialize("SpeedUp", SpeedUp);
            ar.Serialize("SpeedDown", SpeedDown);
            ar.Serialize("ExposureCompensation", ExposureCompensation);
            ar.Serialize("HistogramLogMin", HistogramLogMin);
            ar.Serialize("HistogramLogMax", HistogramLogMax);
            ar.Serialize("LowPercentile", LowPercentile);
            ar.Serialize("HighPercentile", HighPercentile);
            ar.Serialize("ApplyPhysicalCameraExposure", ApplyPhysicalCameraExposure);
            ar.Serialize("Aperture", Aperture);
            ar.Serialize("ShutterSpeed", ShutterSpeed);
            ar.Serialize("ISO", ISO);
            ar.Serialize("FixedEV100", FixedEV100);
        }
    };

    inline void to_json(nlohmann::json& j, const AutoExposureSettings& s) {
        j = nlohmann::json{
            { "Enabled", s.Enabled },
            { "Method", static_cast<int>(s.Method) },
            { "MinEV100", s.MinEV100 },
            { "MaxEV100", s.MaxEV100 },
            { "SpeedUp", s.SpeedUp },
            { "SpeedDown", s.SpeedDown },
            { "ExposureCompensation", s.ExposureCompensation },
            { "HistogramLogMin", s.HistogramLogMin },
            { "HistogramLogMax", s.HistogramLogMax },
            { "LowPercentile", s.LowPercentile },
            { "HighPercentile", s.HighPercentile },
            { "ApplyPhysicalCameraExposure", s.ApplyPhysicalCameraExposure },
            { "Aperture", s.Aperture },
            { "ShutterSpeed", s.ShutterSpeed },
            { "ISO", s.ISO },
            { "FixedEV100", s.FixedEV100 }
        };
    }

    inline void from_json(const nlohmann::json& j, AutoExposureSettings& s) {
        s.Enabled = j.value("Enabled", true);
        s.Method = static_cast<EAutoExposureMethod>(j.value("Method", static_cast<int>(EAutoExposureMethod::Histogram)));
        s.MinEV100 = j.value("MinEV100", -4.0f);
        s.MaxEV100 = j.value("MaxEV100", 8.0f);
        s.SpeedUp = j.value("SpeedUp", 3.0f);
        s.SpeedDown = j.value("SpeedDown", 1.0f);
        s.ExposureCompensation = j.value("ExposureCompensation", 0.0f);
        s.HistogramLogMin = j.value("HistogramLogMin", -8.0f);
        s.HistogramLogMax = j.value("HistogramLogMax", 16.0f);
        s.LowPercentile = j.value("LowPercentile", 0.10f);
        s.HighPercentile = j.value("HighPercentile", 0.90f);
        s.ApplyPhysicalCameraExposure = j.value("ApplyPhysicalCameraExposure", false);
        s.Aperture = j.value("Aperture", 2.8f);
        s.ShutterSpeed = j.value("ShutterSpeed", 1.0f / 60.0f);
        s.ISO = j.value("ISO", 100.0f);
        s.FixedEV100 = j.value("FixedEV100", 0.0f);
    }

    /**
     * Eye Adaptation / Auto-Exposure Pipeline Controller (Inspired by UE 5.8 PostProcessEyeAdaptation).
     * Performs 64-bin histogram analysis, percentile filtering, physical camera mapping,
     * and temporal eye adaptation (differential equation for human pupillary reaction).
     */
    class ENGIVIX_API EyeAdaptation {
    public:
        static constexpr size_t HISTOGRAM_BINS = 64;

        EyeAdaptation();
        ~EyeAdaptation() = default;

        /**
         * Resets adaptation state to given exposure and EV100 (e.g. on camera cut or level load).
         */
        void Reset(float initialExposure = 1.0f, float initialEV100 = 0.0f);

        /**
         * Advances adaptation state over deltaTime using provided settings and measured scene luminance.
         * Returns the adapted exposure multiplier to be uploaded to the tonemapping shader.
         */
        float Update(float deltaTime, const AutoExposureSettings& settings, float measuredLuminance = -1.0f);

        /**
         * Computes target average luminance from a buffer of HDR luminance samples using a 64-bin histogram
         * and percentile outlier rejection.
         */
        float ComputeHistogramAverageLuminance(const float* luminanceSamples, size_t sampleCount, const AutoExposureSettings& settings);

        /**
         * Computes target geometric mean luminance from a buffer of HDR luminance samples (Basic method).
         */
        float ComputeBasicAverageLuminance(const float* luminanceSamples, size_t sampleCount) const;

        // State accessors
        float GetCurrentExposure() const { return m_CurrentExposure; }
        float GetCurrentEV100() const { return m_CurrentEV100; }
        float GetTargetExposure() const { return m_TargetExposure; }
        float GetTargetEV100() const { return m_TargetEV100; }
        float GetLastAverageLuminance() const { return m_LastAverageLuminance; }
        const std::vector<uint32_t>& GetLastHistogram() const { return m_Histogram; }

        // Photometric Conversions (ISO 12232:2006 Standard)
        static float EV100ToLuminance(float ev100, float luminanceMax = 1.0f);
        static float LuminanceToEV100(float luminance, float luminanceMax = 1.0f);
        static float EV100ToExposure(float ev100, float compensation = 0.0f);
        static float ExposureToEV100(float exposure);
        static float CalculateLuminance(const glm::vec3& linearColor);

    private:
        float m_CurrentExposure = 1.0f;
        float m_CurrentEV100 = 0.0f;
        float m_TargetExposure = 1.0f;
        float m_TargetEV100 = 0.0f;
        float m_LastAverageLuminance = 0.18f; // Middle-grey standard
        bool m_FirstFrame = true;

        std::vector<uint32_t> m_Histogram;
    };

} // namespace Engivix
