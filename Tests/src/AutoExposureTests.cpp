#include <gtest/gtest.h>
#include "Engivix/Renderer/AutoExposure.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include <nlohmann/json.hpp>
#include <vector>
#include <cmath>

using namespace Engivix;

TEST(AutoExposureTests, PhysicalCameraEV100Calculation) {
    AutoExposureSettings settings;
    settings.ApplyPhysicalCameraExposure = true;

    // 1. Classic "Sunny 16" Rule:
    // f/16, shutter 1/125s (0.008s), ISO 100
    // EV100 = log2((16^2 / 0.008) * (100 / 100)) = log2(256 / 0.008) = log2(32000) ≈ 14.96578
    settings.Aperture = 16.0f;
    settings.ShutterSpeed = 1.0f / 125.0f;
    settings.ISO = 100.0f;
    EXPECT_NEAR(settings.CalculatePhysicalEV100(), 14.9658f, 0.01f);

    // 2. Indoor / Twilight Setting:
    // f/2.8, shutter 1/30s, ISO 800
    // EV100 = log2((2.8^2 / (1/30)) * (100 / 800)) = log2(7.84 * 30 * 0.125) = log2(29.4) ≈ 4.8777
    settings.Aperture = 2.8f;
    settings.ShutterSpeed = 1.0f / 30.0f;
    settings.ISO = 800.0f;
    EXPECT_NEAR(settings.CalculatePhysicalEV100(), 4.8777f, 0.01f);

    // 3. Dark Night / High Sensitivity Setting:
    // f/1.4, shutter 1/15s, ISO 3200
    // EV100 = log2((1.96 * 15) * (100 / 3200)) = log2(29.4 * 0.03125) = log2(0.91875) ≈ -0.122
    settings.Aperture = 1.4f;
    settings.ShutterSpeed = 1.0f / 15.0f;
    settings.ISO = 3200.0f;
    EXPECT_NEAR(settings.CalculatePhysicalEV100(), -0.122f, 0.01f);
}

TEST(AutoExposureTests, PhotometricConversionsRoundTrip) {
    // Luminance to EV100 and back
    float testLuminanceValues[] = { 0.01f, 0.18f, 1.0f, 10.0f, 100.0f, 5000.0f };
    for (float lum : testLuminanceValues) {
        float ev = EyeAdaptation::LuminanceToEV100(lum);
        float recoveredLum = EyeAdaptation::EV100ToLuminance(ev);
        EXPECT_NEAR(lum, recoveredLum, 0.001f * lum);
    }

    // Exposure to EV100 and back
    float testEVValues[] = { -4.0f, -2.0f, 0.0f, 2.5f, 6.0f, 12.0f };
    for (float ev : testEVValues) {
        float exposure = EyeAdaptation::EV100ToExposure(ev);
        float recoveredEV = EyeAdaptation::ExposureToEV100(exposure);
        EXPECT_NEAR(ev, recoveredEV, 0.001f);
    }

    // Rec.709 Relative Luminance
    glm::vec3 pureWhite(1.0f, 1.0f, 1.0f);
    EXPECT_NEAR(EyeAdaptation::CalculateLuminance(pureWhite), 1.0f, 0.001f);

    glm::vec3 pureGreen(0.0f, 1.0f, 0.0f);
    EXPECT_NEAR(EyeAdaptation::CalculateLuminance(pureGreen), 0.7152f, 0.001f);

    glm::vec3 pureRed(1.0f, 0.0f, 0.0f);
    EXPECT_NEAR(EyeAdaptation::CalculateLuminance(pureRed), 0.2126f, 0.001f);
}

TEST(AutoExposureTests, HistogramOutlierRejection) {
    EyeAdaptation eye;
    AutoExposureSettings settings;
    settings.Method = EAutoExposureMethod::Histogram;
    settings.HistogramLogMin = -8.0f;
    settings.HistogramLogMax = 16.0f;
    settings.LowPercentile = 0.10f;  // Filter out lowest 10%
    settings.HighPercentile = 0.90f; // Filter out highest 10%

    // Construct a scene containing:
    // - 100 dark outlier pixels (0.0001 cd/m^2, shadows/vignetting)
    // - 800 mid-grey subject pixels (0.18 cd/m^2)
    // - 100 blinding specular glints (1000.0 cd/m^2, direct sun reflections)
    std::vector<float> sceneSamples;
    sceneSamples.reserve(1000);

    for (int i = 0; i < 100; ++i) sceneSamples.push_back(0.0001f);
    for (int i = 0; i < 800; ++i) sceneSamples.push_back(0.18f);
    for (int i = 0; i < 100; ++i) sceneSamples.push_back(1000.0f);

    // Compute average luminance using 64-bin histogram with percentile clipping
    float avgLuminance = eye.ComputeHistogramAverageLuminance(sceneSamples.data(), sceneSamples.size(), settings);

    // Because the 10% dark outliers and 10% bright glints are rejected,
    // the measured luminance should be close to 0.18 cd/m^2!
    EXPECT_NEAR(avgLuminance, 0.18f, 0.03f);

    // Verify the 64-bin histogram was populated
    const auto& hist = eye.GetLastHistogram();
    EXPECT_EQ(hist.size(), EyeAdaptation::HISTOGRAM_BINS);
    uint32_t totalHistogramSamples = 0;
    for (uint32_t count : hist) {
        totalHistogramSamples += count;
    }
    EXPECT_EQ(totalHistogramSamples, 1000u);
}

TEST(AutoExposureTests, TemporalEyeAdaptationAsymmetry) {
    EyeAdaptation eye;
    AutoExposureSettings settings;
    settings.Enabled = true;
    settings.Method = EAutoExposureMethod::Histogram;
    settings.SpeedUp = 4.0f;   // Fast dark -> bright constriction
    settings.SpeedDown = 1.0f; // Slow bright -> dark rod adaptation
    settings.MinEV100 = -8.0f;
    settings.MaxEV100 = 16.0f;

    // Frame 0: Initialize eye in mid-grey environment (L = 1.0, EV = 0)
    eye.Reset(1.0f, 0.0f);
    eye.Update(0.016f, settings, 1.0f);
    EXPECT_NEAR(eye.GetCurrentEV100(), 0.0f, 0.01f);

    // 1. Dark to Bright Transition: Suddenly step out into bright sunlight (L = 64.0, EV = 6.0)
    // Step forward 0.1 seconds with SpeedUp = 4.0
    float exposureAfterBrightStep = eye.Update(0.1f, settings, 64.0f);
    float evAfterBrightStep = eye.GetCurrentEV100();
    float progressBright = evAfterBrightStep / 6.0f; // fraction of 6.0 reached

    // Factor for SpeedUp (4.0) over 0.1s: 1.0 - 2^(-0.1 * 4.0) = 1.0 - 2^(-0.4) ≈ 1.0 - 0.7578 = 0.2421
    EXPECT_NEAR(progressBright, 0.2421f, 0.05f);

    // 2. Bright to Dark Transition:
    // Reset eye in bright sunlight (EV = 6.0)
    eye.Reset(EyeAdaptation::EV100ToExposure(6.0f), 6.0f);
    eye.Update(0.016f, settings, 64.0f);

    // Step back into darkness (L = 1.0, EV = 0.0) over 0.1s with SpeedDown = 1.0
    float exposureAfterDarkStep = eye.Update(0.1f, settings, 1.0f);
    float evAfterDarkStep = eye.GetCurrentEV100();
    float dropAmount = 6.0f - evAfterDarkStep;
    float progressDark = dropAmount / 6.0f;

    // Factor for SpeedDown (1.0) over 0.1s: 1.0 - 2^(-0.1 * 1.0) = 1.0 - 2^(-0.1) ≈ 1.0 - 0.933 = 0.067
    EXPECT_NEAR(progressDark, 0.067f, 0.03f);

    // SpeedUp adaptation must be noticeably faster than SpeedDown adaptation!
    EXPECT_GT(progressBright, progressDark * 2.0f);
}

TEST(AutoExposureTests, ExposureCompensationAndClamping) {
    EyeAdaptation eye;
    AutoExposureSettings settings;
    settings.Enabled = true;
    settings.MinEV100 = 0.0f; // Clamped at EV 0 minimum
    settings.MaxEV100 = 4.0f; // Clamped at EV 4 maximum
    settings.SpeedUp = 100.0f; // Instant for this test

    // 1. Test Min EV Clamping:
    // Very dark scene: L = 0.001 (EV ~ -10.0), clamped to MinEV100 = 0.0
    eye.Reset();
    eye.Update(0.1f, settings, 0.001f);
    EXPECT_NEAR(eye.GetTargetEV100(), 0.0f, 0.001f);
    EXPECT_NEAR(eye.GetTargetExposure(), 1.0f, 0.001f);

    // 2. Test Max EV Clamping:
    // Blinding scene: L = 1000.0 (EV ~ 9.96), clamped to MaxEV100 = 4.0
    eye.Update(0.1f, settings, 1000.0f);
    EXPECT_NEAR(eye.GetTargetEV100(), 4.0f, 0.001f);
    // EV 4 -> Exposure = 2^(-4) = 0.0625
    EXPECT_NEAR(eye.GetTargetExposure(), 0.0625f, 0.001f);

    // 3. Test Exposure Compensation:
    // +1 stop compensation doubles exposure
    settings.ExposureCompensation = 1.0f;
    eye.Update(0.1f, settings, 1000.0f);
    EXPECT_NEAR(eye.GetTargetExposure(), 0.125f, 0.001f); // 2 * 0.0625 = 0.125

    // -1 stop compensation halves exposure
    settings.ExposureCompensation = -1.0f;
    eye.Update(0.1f, settings, 1000.0f);
    EXPECT_NEAR(eye.GetTargetExposure(), 0.03125f, 0.001f); // 0.5 * 0.0625 = 0.03125
}

TEST(AutoExposureTests, PostProcessVolumeComponentIntegration) {
    auto scene = std::make_shared<Scene>();
    Entity volumeEntity = scene->CreateEntity();

    auto& pp = volumeEntity.AddComponent<PostProcessVolumeComponent>();
    EXPECT_TRUE(pp.Enabled);
    EXPECT_TRUE(pp.Unbound);

    // Configure volume with physical auto exposure
    pp.AutoExposure.Method = EAutoExposureMethod::Histogram;
    pp.AutoExposure.MinEV100 = -2.0f;
    pp.AutoExposure.MaxEV100 = 10.0f;
    pp.AutoExposure.SpeedUp = 4.0f;
    pp.AutoExposure.SpeedDown = 1.5f;
    pp.AutoExposure.ExposureCompensation = 0.5f;

    // Verify reflection fields are accessible
    EXPECT_EQ(PostProcessVolumeComponent::GetTypeName(), std::string("PostProcessVolumeComponent"));
    EXPECT_EQ(PostProcessVolumeComponent::GetVersion(), 1u);
}

TEST(AutoExposureTests, PostProcessVolumeComponentSerializationRoundTrip) {
    auto scene = std::make_shared<Scene>();
    Entity volumeEntity = scene->CreateEntity("PPVolume");

    auto& pp = volumeEntity.AddComponent<PostProcessVolumeComponent>();
    pp.Enabled = true;
    pp.Unbound = false;
    pp.Priority = 2.5f;
    pp.BlendWeight = 0.8f;

    // Bloom
    pp.OverrideBloom = true;
    pp.BloomEnabled = true;
    pp.BloomThreshold = 0.95f;
    pp.BloomIntensity = 1.25f;

    // SSAO
    pp.OverrideSSAO = true;
    pp.SSAOEnabled = false;
    pp.SSAORadius = 0.75f;
    pp.SSAOIntensity = 1.5f;

    // SSR
    pp.OverrideSSR = true;
    pp.SSREnabled = false;
    pp.SSRMaxRoughness = 0.45f;
    pp.SSRIntensity = 0.85f;
    pp.SSRSteps = 64;

    // Auto Exposure
    pp.AutoExposure.Enabled = true;
    pp.AutoExposure.Method = EAutoExposureMethod::Histogram;
    pp.AutoExposure.MinEV100 = -3.5f;
    pp.AutoExposure.MaxEV100 = 9.5f;
    pp.AutoExposure.SpeedUp = 4.5f;
    pp.AutoExposure.SpeedDown = 2.0f;
    pp.AutoExposure.ExposureCompensation = 1.25f;

    // Serialize entity to JSON
    nlohmann::json jsonObject;
    ComponentSerializer::SerializeEntity(volumeEntity, jsonObject);

    // Verify all keys are present in JSON
    ASSERT_TRUE(jsonObject.contains("PostProcessVolumeComponent"));
    auto& ppJson = jsonObject["PostProcessVolumeComponent"];
    EXPECT_TRUE(ppJson.contains("OverrideBloom"));
    EXPECT_TRUE(ppJson.contains("BloomThreshold"));
    EXPECT_TRUE(ppJson.contains("OverrideSSAO"));
    EXPECT_TRUE(ppJson.contains("SSAORadius"));
    EXPECT_TRUE(ppJson.contains("OverrideSSR"));
    EXPECT_TRUE(ppJson.contains("AutoExposure"));

    // Deserialize into a new entity
    Entity newEntity = scene->CreateEntity("DeserializedPPVolume");
    ComponentSerializer::DeserializeEntity(newEntity, jsonObject);

    ASSERT_TRUE(newEntity.HasComponent<PostProcessVolumeComponent>());
    const auto& deserializedPP = newEntity.GetComponent<PostProcessVolumeComponent>();

    EXPECT_EQ(deserializedPP.Enabled, pp.Enabled);
    EXPECT_EQ(deserializedPP.Unbound, pp.Unbound);
    EXPECT_FLOAT_EQ(deserializedPP.Priority, pp.Priority);
    EXPECT_FLOAT_EQ(deserializedPP.BlendWeight, pp.BlendWeight);

    // Bloom
    EXPECT_EQ(deserializedPP.OverrideBloom, pp.OverrideBloom);
    EXPECT_EQ(deserializedPP.BloomEnabled, pp.BloomEnabled);
    EXPECT_FLOAT_EQ(deserializedPP.BloomThreshold, pp.BloomThreshold);
    EXPECT_FLOAT_EQ(deserializedPP.BloomIntensity, pp.BloomIntensity);

    // SSAO
    EXPECT_EQ(deserializedPP.OverrideSSAO, pp.OverrideSSAO);
    EXPECT_EQ(deserializedPP.SSAOEnabled, pp.SSAOEnabled);
    EXPECT_FLOAT_EQ(deserializedPP.SSAORadius, pp.SSAORadius);
    EXPECT_FLOAT_EQ(deserializedPP.SSAOIntensity, pp.SSAOIntensity);

    // SSR
    EXPECT_EQ(deserializedPP.OverrideSSR, pp.OverrideSSR);
    EXPECT_EQ(deserializedPP.SSREnabled, pp.SSREnabled);
    EXPECT_FLOAT_EQ(deserializedPP.SSRMaxRoughness, pp.SSRMaxRoughness);
    EXPECT_FLOAT_EQ(deserializedPP.SSRIntensity, pp.SSRIntensity);
    EXPECT_EQ(deserializedPP.SSRSteps, pp.SSRSteps);

    // Auto Exposure
    EXPECT_EQ(deserializedPP.AutoExposure.Enabled, pp.AutoExposure.Enabled);
    EXPECT_EQ(deserializedPP.AutoExposure.Method, pp.AutoExposure.Method);
    EXPECT_FLOAT_EQ(deserializedPP.AutoExposure.MinEV100, pp.AutoExposure.MinEV100);
    EXPECT_FLOAT_EQ(deserializedPP.AutoExposure.MaxEV100, pp.AutoExposure.MaxEV100);
    EXPECT_FLOAT_EQ(deserializedPP.AutoExposure.SpeedUp, pp.AutoExposure.SpeedUp);
    EXPECT_FLOAT_EQ(deserializedPP.AutoExposure.SpeedDown, pp.AutoExposure.SpeedDown);
    EXPECT_FLOAT_EQ(deserializedPP.AutoExposure.ExposureCompensation, pp.AutoExposure.ExposureCompensation);
}
