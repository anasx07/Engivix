#include "Engivix/Renderer/AutoExposure.h"
#include <numeric>

namespace Engivix {

    EyeAdaptation::EyeAdaptation() {
        m_Histogram.resize(HISTOGRAM_BINS, 0);
        Reset();
    }

    void EyeAdaptation::Reset(float initialExposure, float initialEV100) {
        m_CurrentExposure = initialExposure;
        m_TargetExposure = initialExposure;
        m_CurrentEV100 = initialEV100;
        m_TargetEV100 = initialEV100;
        m_LastAverageLuminance = EV100ToLuminance(initialEV100);
        m_FirstFrame = true;
        std::fill(m_Histogram.begin(), m_Histogram.end(), 0);
    }

    float EyeAdaptation::EV100ToLuminance(float ev100, float luminanceMax) {
        return luminanceMax * std::exp2(ev100);
    }

    float EyeAdaptation::LuminanceToEV100(float luminance, float luminanceMax) {
        float safeLum = std::max(luminance, 0.00001f);
        return std::log2(safeLum / std::max(luminanceMax, 0.00001f));
    }

    float EyeAdaptation::EV100ToExposure(float ev100, float compensation) {
        return std::exp2(-(ev100 - compensation));
    }

    float EyeAdaptation::ExposureToEV100(float exposure) {
        float safeExp = std::max(exposure, 0.00001f);
        return -std::log2(safeExp);
    }

    float EyeAdaptation::CalculateLuminance(const glm::vec3& linearColor) {
        // Photometric Rec.709 relative luminance coefficients
        return glm::dot(linearColor, glm::vec3(0.2126f, 0.7152f, 0.0722f));
    }

    float EyeAdaptation::ComputeHistogramAverageLuminance(const float* luminanceSamples, size_t sampleCount, const AutoExposureSettings& settings) {
        std::fill(m_Histogram.begin(), m_Histogram.end(), 0);
        if (!luminanceSamples || sampleCount == 0) {
            return m_LastAverageLuminance;
        }

        const float logMin = settings.HistogramLogMin;
        const float logMax = settings.HistogramLogMax;
        const float logRange = std::max(0.0001f, logMax - logMin);

        // 1. Bin all samples into the 64-bin histogram
        size_t finiteSamples = 0;
        for (size_t i = 0; i < sampleCount; ++i) {
            if (!std::isfinite(luminanceSamples[i])) continue;
            ++finiteSamples;
            float lum = std::max(luminanceSamples[i], 0.00001f);
            float logLum = std::log2(lum);
            float normPos = (logLum - logMin) / logRange;
            int bin = static_cast<int>(std::floor(normPos * static_cast<float>(HISTOGRAM_BINS)));
            bin = std::clamp(bin, 0, static_cast<int>(HISTOGRAM_BINS - 1));
            m_Histogram[bin]++;
        }

        if (finiteSamples == 0) {
            return m_LastAverageLuminance;
        }

        // 2. Percentile outlier filtering (discards shadows and blinding speculars)
        float totalSamples = static_cast<float>(finiteSamples);
        float minFractionSum = totalSamples * std::clamp(settings.LowPercentile, 0.0f, 1.0f);
        float maxFractionSum = totalSamples * std::clamp(settings.HighPercentile, 0.0f, 1.0f);

        float weightedLogSum = 0.0f;
        float validCount = 0.0f;

        for (size_t i = 0; i < HISTOGRAM_BINS; ++i) {
            float localVal = static_cast<float>(m_Histogram[i]);

            // Remove outlier at lower end
            float sub = std::min(localVal, minFractionSum);
            localVal -= sub;
            minFractionSum -= sub;
            maxFractionSum -= sub;

            // Remove outlier at upper end
            localVal = std::min(localVal, maxFractionSum);
            maxFractionSum -= localVal;

            if (localVal > 0.0f) {
                float binCenterLogLum = logMin + (static_cast<float>(i) + 0.5f) / static_cast<float>(HISTOGRAM_BINS) * logRange;
                weightedLogSum += localVal * binCenterLogLum;
                validCount += localVal;
            }
        }

        if (validCount <= 0.0f) {
            return EV100ToLuminance(settings.MinEV100);
        }

        float avgLogLuminance = weightedLogSum / validCount;
        return std::exp2(avgLogLuminance);
    }

    float EyeAdaptation::ComputeBasicAverageLuminance(const float* luminanceSamples, size_t sampleCount) const {
        if (!luminanceSamples || sampleCount == 0) {
            return m_LastAverageLuminance;
        }

        float logSum = 0.0f;
        size_t finiteSamples = 0;
        for (size_t i = 0; i < sampleCount; ++i) {
            if (!std::isfinite(luminanceSamples[i])) continue;
            float lum = std::max(luminanceSamples[i], 0.00001f);
            logSum += std::log2(lum);
            ++finiteSamples;
        }

        if (finiteSamples == 0) {
            return m_LastAverageLuminance;
        }

        float avgLogLum = logSum / static_cast<float>(finiteSamples);
        return std::exp2(avgLogLum);
    }

    float EyeAdaptation::Update(float deltaTime, const AutoExposureSettings& settings, float measuredLuminance) {
        if (!settings.Enabled) {
            m_TargetExposure = 1.0f;
            m_CurrentExposure = 1.0f;
            m_CurrentEV100 = 0.0f;
            m_TargetEV100 = 0.0f;
            return m_CurrentExposure;
        }

        // 1. Determine Target EV100 and Target Exposure
        if (settings.Method == EAutoExposureMethod::Manual) {
            float targetEV = settings.ApplyPhysicalCameraExposure 
                ? settings.CalculatePhysicalEV100() 
                : settings.FixedEV100;

            m_TargetEV100 = targetEV;
            m_TargetExposure = EV100ToExposure(targetEV, settings.ExposureCompensation);
            m_CurrentEV100 = m_TargetEV100;
            m_CurrentExposure = m_TargetExposure;
            m_FirstFrame = false;
            return m_CurrentExposure;
        }

        // Automatic modes (Histogram or Basic)
        if (std::isfinite(measuredLuminance) && measuredLuminance > 0.0f) {
            m_LastAverageLuminance = measuredLuminance;
        }

        float measuredEV = LuminanceToEV100(m_LastAverageLuminance);
        float targetEV = std::clamp(measuredEV, settings.MinEV100, settings.MaxEV100);

        m_TargetEV100 = targetEV;
        m_TargetExposure = EV100ToExposure(targetEV, settings.ExposureCompensation);

        if (m_FirstFrame) {
            m_CurrentEV100 = m_TargetEV100;
            m_CurrentExposure = m_TargetExposure;
            m_FirstFrame = false;
            return m_CurrentExposure;
        }

        // 2. Temporal Eye Adaptation (Pupillary Reaction Differential Equation)
        float diffEV = m_TargetEV100 - m_CurrentEV100;
        
        // SpeedUp when scene becomes brighter (pupil constricts rapidly)
        // SpeedDown when scene becomes darker (rods take time to adjust)
        float adaptSpeed = (diffEV > 0.0f) ? settings.SpeedUp : settings.SpeedDown;

        float frameTime = std::isfinite(deltaTime) ? std::max(0.0f, deltaTime) : 0.0f;
        float factor = 1.0f - std::exp2(-frameTime * adaptSpeed);
        factor = std::clamp(factor, 0.0f, 1.0f);

        m_CurrentEV100 += diffEV * factor;
        m_CurrentExposure = EV100ToExposure(m_CurrentEV100, settings.ExposureCompensation);

        return m_CurrentExposure;
    }

} // namespace Engivix
