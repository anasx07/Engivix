#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/Ref.h"
#include "Engivix/Core/RefCounted.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/AutoExposure.h"
#include <memory>
#include <vector>
#include <array>

namespace Engivix {

    class ENGIVIX_API PostProcess {
    public:
        PostProcess();
        ~PostProcess();

        void Init(uint32_t width, uint32_t height);
        void Shutdown();
        void Resize(uint32_t width, uint32_t height);

        // Bloom
        static constexpr uint32_t BLOOM_MIP_COUNT = 5;
        struct BloomMip {
            std::shared_ptr<Framebuffer> FBO;
            uint32_t Width = 0;
            uint32_t Height = 0;
        };

        void SetBloomEnabled(bool enabled) { m_BloomEnabled = enabled; }
        void SetBloomThreshold(float t) { m_BloomThreshold = t; }
        void SetBloomIntensity(float i) { m_BloomIntensity = i; }
        bool IsBloomEnabled() const { return m_BloomEnabled; }
        float GetBloomThreshold() const { return m_BloomThreshold; }
        float GetBloomIntensity() const { return m_BloomIntensity; }
        const std::array<BloomMip, BLOOM_MIP_COUNT>& GetBloomPyramid() const { return m_BloomPyramid; }

        // SSAO
        void SetSSAOEnabled(bool enabled) { m_SSAOEnabled = enabled; }
        void SetSSAORadius(float r) { m_SSAORadius = r; }
        void SetSSAOIntensity(float i) { m_SSAOIntensity = i; }
        void SetSSAOBias(float b) { m_SSAOBias = b; }
        bool IsSSAOEnabled() const { return m_SSAOEnabled; }
        float GetSSAORadius() const { return m_SSAORadius; }
        float GetSSAOIntensity() const { return m_SSAOIntensity; }
        float GetSSAOBias() const { return m_SSAOBias; }

        // Auto-Exposure & Eye Adaptation
        void SetAutoExposureEnabled(bool enabled) { m_AutoExposureSettings.Enabled = enabled; }
        bool IsAutoExposureEnabled() const { return m_AutoExposureSettings.Enabled; }
        void SetAutoExposureSettings(const AutoExposureSettings& settings) { m_AutoExposureSettings = settings; }
        const AutoExposureSettings& GetAutoExposureSettings() const { return m_AutoExposureSettings; }
        AutoExposureSettings& GetAutoExposureSettings() { return m_AutoExposureSettings; }

        const EyeAdaptation& GetEyeAdaptation() const { return m_EyeAdaptation; }
        EyeAdaptation& GetEyeAdaptation() { return m_EyeAdaptation; }
        void ResetAutoExposure(float initialExposure = 1.0f, float initialEV100 = 0.0f);

        // PBO Asynchronous Readback Diagnostics (N-2 frame delay pipeline)
        static constexpr size_t LUMINANCE_PBO_COUNT = 3;
        uint32_t GetLuminancePBO(size_t index) const { return index < LUMINANCE_PBO_COUNT ? m_LuminancePBOs[index] : 0; }
        uint32_t GetPBOIndex() const { return m_PBOIndex; }
        uint32_t GetPBOFramesInFlight() const { return m_PBOFramesInFlight; }

        // Tonemapping
        void SetExposure(float e) { m_Exposure = e; }
        float GetExposure() const { return m_Exposure; }

        // Color Grading (Inspired by UE5 PostProcessSettings)
        void SetColorSaturation(const glm::vec3& saturation) { m_ColorSaturation = saturation; }
        const glm::vec3& GetColorSaturation() const { return m_ColorSaturation; }

        void SetColorContrast(const glm::vec3& contrast) { m_ColorContrast = contrast; }
        const glm::vec3& GetColorContrast() const { return m_ColorContrast; }

        void SetColorGamma(const glm::vec3& gamma) { m_ColorGamma = gamma; }
        const glm::vec3& GetColorGamma() const { return m_ColorGamma; }

        void SetColorGain(const glm::vec3& gain) { m_ColorGain = gain; }
        const glm::vec3& GetColorGain() const { return m_ColorGain; }

        void SetColorTint(const glm::vec3& tint) { m_ColorTint = tint; }
        const glm::vec3& GetColorTint() const { return m_ColorTint; }

        // Vignette (Inspired by UE5 PostProcessSettings)
        void SetVignetteIntensity(float intensity) { m_VignetteIntensity = std::max(0.0f, intensity); }
        float GetVignetteIntensity() const { return m_VignetteIntensity; }

        void SetVignetteSmoothness(float smoothness) { m_VignetteSmoothness = std::clamp(smoothness, 0.01f, 1.0f); }
        float GetVignetteSmoothness() const { return m_VignetteSmoothness; }

        // TAA
        void SetTAAEnabled(bool enabled) { m_TAAEnabled = enabled; }
        bool IsTAAEnabled() const { return m_TAAEnabled; }

        // SSGI
        void SetSSGIEnabled(bool enabled) { m_SSGIEnabled = enabled; }
        void SetSSGIRadius(float r) { m_SSGIRadius = r; }
        void SetSSGISteps(int s) { m_SSGISteps = s; }
        void SetSSGIRays(int r) { m_SSGIRays = r; }
        bool IsSSGIEnabled() const { return m_SSGIEnabled; }
        float GetSSGIRadius() const { return m_SSGIRadius; }
        int GetSSGISteps() const { return m_SSGISteps; }
        int GetSSGIRays() const { return m_SSGIRays; }

        // SSR (Screen-Space Reflections)
        void SetSSREnabled(bool enabled) { m_SSREnabled = enabled; }
        bool IsSSREnabled() const { return m_SSREnabled; }
        void SetSSRMaxRoughness(float r) { m_SSRMaxRoughness = r; }
        float GetSSRMaxRoughness() const { return m_SSRMaxRoughness; }
        void SetSSRIntensity(float i) { m_SSRIntensity = i; }
        float GetSSRIntensity() const { return m_SSRIntensity; }
        void SetSSRSteps(int s) { m_SSRSteps = s; }
        int GetSSRSteps() const { return m_SSRSteps; }
        const std::shared_ptr<Framebuffer>& GetSSRFBO() const { return m_SSRFB; }
        const std::shared_ptr<Framebuffer>& GetSSRBlurFBO() const { return m_SSRBlurFB; }

        void ResetTemporalHistory();

        void Apply(const std::shared_ptr<Framebuffer>& target, const glm::mat4& projection, float deltaTime = 0.01667f, const glm::vec2& letterboxMin = glm::vec2(0.0f), const glm::vec2& letterboxMax = glm::vec2(1.0f));

    private:
        void SetupFullscreenQuad();
        void GenerateSSAONoiseAndSamples();

        Ref<Shader> m_BloomExtractShader;
        Ref<Shader> m_BlurShader;
        Ref<Shader> m_BloomDownsampleShader;
        Ref<Shader> m_BloomUpsampleShader;
        Ref<Shader> m_CompositeShader;
        Ref<Shader> m_SSAOShader;
        Ref<Shader> m_SSAOTemporalShader;
        Ref<Shader> m_SSAOBlurShader;
        Ref<Shader> m_TAAShader;
        Ref<Shader> m_SSGIShader;
        Ref<Shader> m_SSGIBlurShader;
        Ref<Shader> m_SSGITemporalShader;
        Ref<Shader> m_SunShaftsShader;
        Ref<Shader> m_SSRShader;
        Ref<Shader> m_SSRBlurShader;

        std::shared_ptr<Framebuffer> m_PingFB;
        std::shared_ptr<Framebuffer> m_PongFB;
        std::array<BloomMip, BLOOM_MIP_COUNT> m_BloomPyramid;
        std::shared_ptr<Framebuffer> m_SSAOFB;
        std::shared_ptr<Framebuffer> m_SSAOHistoryFBs[2];
        std::shared_ptr<Framebuffer> m_SSAOBlurFB;
        std::shared_ptr<Framebuffer> m_CompositeFB;
        std::shared_ptr<Framebuffer> m_TAAHistoryFBs[2];
        std::shared_ptr<Framebuffer> m_SSGIFB;
        std::shared_ptr<Framebuffer> m_SSGIHistoryFBs[2];
        std::shared_ptr<Framebuffer> m_SSGIBlurFB;
        std::shared_ptr<Framebuffer> m_SunShaftsFB;
        std::shared_ptr<Framebuffer> m_SSRFB;
        std::shared_ptr<Framebuffer> m_SSRBlurFB;

        unsigned int m_QuadVAO = 0;
        unsigned int m_QuadVBO = 0;
        unsigned int m_NoiseTexture = 0;
        unsigned int m_BlackTexture = 0;

        std::vector<glm::vec3> m_SSAOSamples;
        std::vector<std::string> m_SSAOSampleUniformNames;

        bool m_BloomEnabled = true;
        float m_BloomThreshold = 0.8f;
        float m_BloomIntensity = 0.3f;

        bool m_SSAOEnabled = true;
        uint32_t m_SSAOHistoryIndex = 0;
        float m_SSAORadius = 0.5f;
        float m_SSAOIntensity = 1.0f;
        float m_SSAOBias = 0.025f;

        bool m_TAAEnabled = false;
        bool m_FirstFrame = true;
        uint32_t m_TAAHistoryIndex = 0;
        glm::mat4 m_PrevVP = glm::mat4(1.0f);

        bool m_SSGIEnabled = false;
        uint32_t m_SSGIHistoryIndex = 0;
        float m_SSGIRadius = 1.5f;
        int m_SSGISteps = 8;
        int m_SSGIRays = 8;

        bool m_SSREnabled = true;
        float m_SSRMaxRoughness = 0.65f;
        float m_SSRIntensity = 1.0f;
        int m_SSRSteps = 40;

        float m_Exposure = 1.0f;
        bool m_SunShaftsEnabled = true;

        // UE5 Color Grading & Film controls
        glm::vec3 m_ColorSaturation = glm::vec3(1.0f);
        glm::vec3 m_ColorContrast = glm::vec3(1.0f);
        glm::vec3 m_ColorGamma = glm::vec3(1.0f);
        glm::vec3 m_ColorGain = glm::vec3(1.0f);
        glm::vec3 m_ColorTint = glm::vec3(1.0f);

        float m_VignetteIntensity = 0.0f;
        float m_VignetteSmoothness = 0.5f;

        Ref<Shader> m_LuminanceDownsampleShader;
        std::shared_ptr<Framebuffer> m_LuminanceFB;
        AutoExposureSettings m_AutoExposureSettings;
        EyeAdaptation m_EyeAdaptation;
        std::vector<float> m_LuminanceBuffer;

        // Double/Triple-buffered PBOs for non-blocking asynchronous luminance readback (N-2 frame delay)
        uint32_t m_LuminancePBOs[LUMINANCE_PBO_COUNT] = { 0, 0, 0 };
        void* m_LuminanceSyncs[LUMINANCE_PBO_COUNT] = { nullptr, nullptr, nullptr };
        uint32_t m_PBOIndex = 0;
        uint32_t m_PBOFramesInFlight = 0;
    };

}
