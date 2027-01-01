#include "Engivix/Renderer/PostProcess.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Application.h"
#include "Engivix/Renderer/Renderer3D.h"
#include <random>

namespace Engivix {

    PostProcess::PostProcess() {}
    PostProcess::~PostProcess() { Shutdown(); }

    void PostProcess::SetupFullscreenQuad() {
        float quad[] = {
            // pos               // texcoord
            -1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
             1.0f, -1.0f, 0.0f,  1.0f, 0.0f,
             1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
            -1.0f,  1.0f, 0.0f,  0.0f, 1.0f,
        };

        GraphicsAPI::GenVertexArrays(1, &m_QuadVAO);
        GraphicsAPI::GenBuffers(1, &m_QuadVBO);
        GraphicsAPI::BindVertexArray(m_QuadVAO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, m_QuadVBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
        GraphicsAPI::EnableVertexAttribArray(1);
        GraphicsAPI::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
        GraphicsAPI::BindVertexArray(0);
    }

    void PostProcess::GenerateSSAONoiseAndSamples() {
        std::uniform_real_distribution<float> randomFloats(0.0, 1.0); // random floats between [0.0, 1.0]
        std::default_random_engine generator;
        
        m_SSAOSamples.clear();
        for (unsigned int i = 0; i < 64; ++i) {
            glm::vec3 sample(
                randomFloats(generator) * 2.0 - 1.0, 
                randomFloats(generator) * 2.0 - 1.0, 
                randomFloats(generator)
            );
            sample = glm::normalize(sample);
            sample *= randomFloats(generator);
            float scale = float(i) / 64.0f;
            
            // scale samples so they're more aligned to center of kernel
            scale = glm::mix(0.1f, 1.0f, scale * scale);
            sample *= scale;
            m_SSAOSamples.push_back(sample);  
        }

        m_SSAOSampleUniformNames.clear();
        m_SSAOSampleUniformNames.reserve(64);
        for (unsigned int i = 0; i < 64; ++i) {
            m_SSAOSampleUniformNames.push_back("u_Samples[" + std::to_string(i) + "]");
        }

        std::vector<glm::vec3> ssaoNoise;
        for (unsigned int i = 0; i < 16; i++) {
            glm::vec3 noise(
                randomFloats(generator) * 2.0 - 1.0, 
                randomFloats(generator) * 2.0 - 1.0, 
                0.0f);
            ssaoNoise.push_back(noise);
        }  

        GraphicsAPI::GenTextures(1, &m_NoiseTexture);
        GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_NoiseTexture);
        GraphicsAPI::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 4, 4, 0, GL_RGB, GL_FLOAT, &ssaoNoise[0]);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);  

        // Create 1x1 black texture for blank fallback velocity
        float blackPixel[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        GraphicsAPI::GenTextures(1, &m_BlackTexture);
        GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_BlackTexture);
        GraphicsAPI::TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, 1, 1, 0, GL_RGBA, GL_FLOAT, blackPixel);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    }

    void PostProcess::Init(uint32_t width, uint32_t height) {
        SetupFullscreenQuad();
        GenerateSSAONoiseAndSamples();

        m_BloomExtractShader = CreateRef<Shader>("assets/shaders/BloomExtract.exsh");
        m_BlurShader = CreateRef<Shader>("assets/shaders/Blur.exsh");
        m_BloomDownsampleShader = CreateRef<Shader>("assets/shaders/BloomDownsample.exsh");
        m_BloomUpsampleShader = CreateRef<Shader>("assets/shaders/BloomUpsample.exsh");
        m_CompositeShader = CreateRef<Shader>("assets/shaders/Composite.exsh");
        m_SSAOShader = CreateRef<Shader>("assets/shaders/SSAO.exsh");
        m_SSAOTemporalShader = CreateRef<Shader>("assets/shaders/SSAOTemporal.exsh");
        m_SSAOBlurShader = CreateRef<Shader>("assets/shaders/SSAOBlur.exsh");
        m_TAAShader = CreateRef<Shader>("assets/shaders/TAA.exsh");
        m_SSGIShader = CreateRef<Shader>("assets/shaders/SSGI.exsh");
        m_SSGIBlurShader = CreateRef<Shader>("assets/shaders/SSGIBlur.exsh");
        m_SSGITemporalShader = CreateRef<Shader>("assets/shaders/SSGITemporal.exsh");
        m_SunShaftsShader = CreateRef<Shader>("assets/shaders/SunShafts.exsh");
        m_SSRShader = CreateRef<Shader>("assets/shaders/SSR.exsh");
        m_SSRBlurShader = CreateRef<Shader>("assets/shaders/SSRBlur.exsh");
        m_LuminanceDownsampleShader = CreateRef<Shader>("assets/shaders/LuminanceDownsample.exsh");

        Resize(width, height);
    }

    void PostProcess::Shutdown() {
        if (GraphicsAPI::GetImpl()) {
            if (m_QuadVAO) { GraphicsAPI::DeleteVertexArrays(1, &m_QuadVAO); m_QuadVAO = 0; }
            if (m_QuadVBO) { GraphicsAPI::DeleteBuffers(1, &m_QuadVBO); m_QuadVBO = 0; }
            if (m_NoiseTexture) { GraphicsAPI::DeleteTextures(1, &m_NoiseTexture); m_NoiseTexture = 0; }
            if (m_BlackTexture) { GraphicsAPI::DeleteTextures(1, &m_BlackTexture); m_BlackTexture = 0; }
        } else {
            m_QuadVAO = 0;
            m_QuadVBO = 0;
            m_NoiseTexture = 0;
            m_BlackTexture = 0;
        }
        for (auto& mip : m_BloomPyramid) {
            mip.FBO.reset();
            mip.Width = 0;
            mip.Height = 0;
        }
        m_BloomDownsampleShader.reset();
        m_BloomUpsampleShader.reset();
        m_PingFB.reset();
        m_PongFB.reset();
        m_SSAOFB.reset();
        m_SSAOHistoryFBs[0].reset();
        m_SSAOHistoryFBs[1].reset();
        m_SSAOBlurFB.reset();
        m_CompositeFB.reset();
        m_TAAShader.reset();
        m_TAAHistoryFBs[0].reset();
        m_TAAHistoryFBs[1].reset();
        m_SSGIShader.reset();
        m_SSGIBlurShader.reset();
        m_SSGITemporalShader.reset();
        m_SSGIFB.reset();
        m_SSGIHistoryFBs[0].reset();
        m_SSGIHistoryFBs[1].reset();
        m_SSGIBlurFB.reset();
        m_SunShaftsShader.reset();
        m_SunShaftsFB.reset();
        m_SSRShader.reset();
        m_SSRBlurShader.reset();
        m_SSRFB.reset();
        m_SSRBlurFB.reset();
        if (GraphicsAPI::GetImpl() && m_LuminancePBOs[0] != 0) {
            GraphicsAPI::DeleteBuffers(static_cast<int32_t>(LUMINANCE_PBO_COUNT), m_LuminancePBOs);
            for (size_t i = 0; i < LUMINANCE_PBO_COUNT; ++i) {
                m_LuminancePBOs[i] = 0;
            }
        }
        for (size_t i = 0; i < LUMINANCE_PBO_COUNT; ++i) {
            if (m_LuminanceSyncs[i]) {
                glDeleteSync(static_cast<GLsync>(m_LuminanceSyncs[i]));
                m_LuminanceSyncs[i] = nullptr;
            }
        }
        m_PBOIndex = 0;
        m_PBOFramesInFlight = 0;
        m_LuminanceDownsampleShader.reset();
        m_LuminanceFB.reset();
    }

    void PostProcess::Resize(uint32_t width, uint32_t height) {
        if (width < 1) width = 1;
        if (height < 1) height = 1;

        if (m_CompositeFB && m_CompositeFB->GetSpecification().Width == width && m_CompositeFB->GetSpecification().Height == height) {
            return;
        }

        uint32_t mipWidth = width / 2;
        uint32_t mipHeight = height / 2;
        if (mipWidth < 1) mipWidth = 1;
        if (mipHeight < 1) mipHeight = 1;

        for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
            FramebufferSpecification bloomSpec;
            bloomSpec.Width = mipWidth;
            bloomSpec.Height = mipHeight;
            bloomSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
            m_BloomPyramid[i].FBO = Framebuffer::Create(bloomSpec);
            m_BloomPyramid[i].Width = mipWidth;
            m_BloomPyramid[i].Height = mipHeight;

            mipWidth = std::max(1u, mipWidth / 2);
            mipHeight = std::max(1u, mipHeight / 2);
        }

        m_PingFB = m_BloomPyramid[0].FBO;
        FramebufferSpecification pongSpec;
        pongSpec.Width = m_BloomPyramid[0].Width;
        pongSpec.Height = m_BloomPyramid[0].Height;
        pongSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
        m_PongFB = Framebuffer::Create(pongSpec);

        FramebufferSpecification ssaoSpec;
        ssaoSpec.Width = width;
        ssaoSpec.Height = height;
        ssaoSpec.Attachments = { FramebufferTextureFormat::R16F };
        m_SSAOFB = Framebuffer::Create(ssaoSpec);
        m_SSAOHistoryFBs[0] = Framebuffer::Create(ssaoSpec);
        m_SSAOHistoryFBs[1] = Framebuffer::Create(ssaoSpec);
        m_SSAOBlurFB = Framebuffer::Create(ssaoSpec);

        for (int i = 0; i < 2; ++i) {
            if (m_SSAOHistoryFBs[i]) {
                m_SSAOHistoryFBs[i]->Bind();
                GraphicsAPI::ClearColor(1.0f, 1.0f, 1.0f, 1.0f);
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                m_SSAOHistoryFBs[i]->Unbind();
            }
        }

        FramebufferSpecification compositeSpec;
        compositeSpec.Width = width;
        compositeSpec.Height = height;
        compositeSpec.Attachments = { FramebufferTextureFormat::RGBA8 };
        m_CompositeFB = Framebuffer::Create(compositeSpec);

        FramebufferSpecification ssgiSpec;
        ssgiSpec.Width = width;
        ssgiSpec.Height = height;
        ssgiSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
        m_SSGIFB = Framebuffer::Create(ssgiSpec);
        m_SSGIHistoryFBs[0] = Framebuffer::Create(ssgiSpec);
        m_SSGIHistoryFBs[1] = Framebuffer::Create(ssgiSpec);
        m_SSGIBlurFB = Framebuffer::Create(ssgiSpec);

        FramebufferSpecification taaSpec;
        taaSpec.Width = width;
        taaSpec.Height = height;
        taaSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
        m_TAAHistoryFBs[0] = Framebuffer::Create(taaSpec);
        m_TAAHistoryFBs[1] = Framebuffer::Create(taaSpec);
        m_FirstFrame = true;

        FramebufferSpecification shaftsSpec;
        shaftsSpec.Width = width / 2;
        shaftsSpec.Height = height / 2;
        if (shaftsSpec.Width < 1) shaftsSpec.Width = 1;
        if (shaftsSpec.Height < 1) shaftsSpec.Height = 1;
        shaftsSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
        m_SunShaftsFB = Framebuffer::Create(shaftsSpec);

        FramebufferSpecification ssrSpec;
        ssrSpec.Width = width;
        ssrSpec.Height = height;
        ssrSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
        m_SSRFB = Framebuffer::Create(ssrSpec);
        m_SSRBlurFB = Framebuffer::Create(ssrSpec);

        // 64x64 Luminance downsampling buffer for Auto-Exposure histogram analysis
        FramebufferSpecification lumSpec;
        lumSpec.Width = 64;
        lumSpec.Height = 64;
        lumSpec.Attachments = { FramebufferTextureFormat::RGBA16F };
        m_LuminanceFB = Framebuffer::Create(lumSpec);
        m_LuminanceBuffer.resize(64 * 64 * 4, 0.18f);

        // Triple-buffered PBOs for non-blocking asynchronous luminance readback (N-2 frame delay)
        if (GraphicsAPI::GetImpl()) {
            if (m_LuminancePBOs[0] == 0) {
                GraphicsAPI::GenBuffers(static_cast<int32_t>(LUMINANCE_PBO_COUNT), m_LuminancePBOs);
            }
            for (size_t i = 0; i < LUMINANCE_PBO_COUNT; ++i) {
                GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, m_LuminancePBOs[i]);
                GraphicsAPI::BufferData(GL_PIXEL_PACK_BUFFER, 64 * 64 * 4 * sizeof(float), nullptr, GL_STREAM_READ);
            }
            GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
        }
        m_PBOIndex = 0;
        m_PBOFramesInFlight = 0;
    }

    void PostProcess::ResetAutoExposure(float initialExposure, float initialEV100) {
        m_EyeAdaptation.Reset(initialExposure, initialEV100);
        m_Exposure = initialExposure;
        m_PBOIndex = 0;
        m_PBOFramesInFlight = 0;
    }

    void PostProcess::ResetTemporalHistory() {
        m_FirstFrame = true;
        for (int i = 0; i < 2; i++) {
            if (m_TAAHistoryFBs[i]) {
                m_TAAHistoryFBs[i]->Bind();
                GraphicsAPI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f);
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                m_TAAHistoryFBs[i]->Unbind();
            }
            if (m_SSAOHistoryFBs[i]) {
                m_SSAOHistoryFBs[i]->Bind();
                GraphicsAPI::ClearColor(1.0f, 1.0f, 1.0f, 1.0f);
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                m_SSAOHistoryFBs[i]->Unbind();
            }
            if (m_SSGIHistoryFBs[i]) {
                m_SSGIHistoryFBs[i]->Bind();
                GraphicsAPI::ClearColor(0.0f, 0.0f, 0.0f, 0.0f);
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                m_SSGIHistoryFBs[i]->Unbind();
            }
        }
    }

    void PostProcess::Apply(const std::shared_ptr<Framebuffer>& target, const glm::mat4& projection, float deltaTime, const glm::vec2& letterboxMin, const glm::vec2& letterboxMax) {
        if (!target) return;

        // Post-processing passes should always overwrite. Disable blending to prevent trailing/ghosting!
        RenderCommand::SetBlend(false);

        uint32_t width = target->GetSpecification().Width;
        uint32_t height = target->GetSpecification().Height;
        if (width < 1) width = 1;
        if (height < 1) height = 1;

        uint32_t sceneTexture = target->GetColorAttachmentRendererID(0);
        uint32_t depthTexture = target->GetDepthAttachmentRendererID();
        
        uint32_t resolvedSceneTexture = sceneTexture;

        glm::mat4 currentVP = projection * Renderer3D::GetViewMatrix();
        if (m_FirstFrame) {
            m_PrevVP = currentVP;
            m_FirstFrame = false;
        }

        // TAA Pass (Must run BEFORE Bloom/Tonemapping on raw HDR data to prevent gradient smearing)
        if (m_TAAEnabled && m_TAAShader && m_TAAHistoryFBs[0] && m_TAAHistoryFBs[1]) {
            uint32_t outputHistoryIndex = 1 - m_TAAHistoryIndex;

            m_TAAHistoryFBs[outputHistoryIndex]->Bind();
            GraphicsAPI::Viewport(0, 0, width, height);
            m_TAAShader->Bind();

            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, sceneTexture);
            m_TAAShader->SetInt("u_CurrentColor", 0);

            GraphicsAPI::ActiveTexture(GL_TEXTURE1);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_TAAHistoryFBs[m_TAAHistoryIndex]->GetColorAttachmentRendererID(0));
            m_TAAShader->SetInt("u_HistoryColor", 1);

            GraphicsAPI::ActiveTexture(GL_TEXTURE2);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
            m_TAAShader->SetInt("u_DepthMap", 2);

            GraphicsAPI::ActiveTexture(GL_TEXTURE3);
            uint32_t velocityTexture = m_BlackTexture;
            auto gbuffer = Application::Get().GetRenderPipeline().GetGBufferFBO();
            if (gbuffer && gbuffer->GetColorAttachmentRendererID(3) != 0) {
                velocityTexture = gbuffer->GetColorAttachmentRendererID(3);
            }
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, velocityTexture);
            m_TAAShader->SetInt("u_VelocityMap", 3);

            m_TAAShader->SetMat4("u_CurrentInvVP", glm::inverse(currentVP));
            m_TAAShader->SetMat4("u_PrevVP", m_PrevVP);
            m_TAAShader->SetFloat("u_FeedbackFactor", 0.08f);
            m_TAAShader->SetFloat2("u_TexelSize", 1.0f / (float)width, 1.0f / (float)height);

            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_TAAHistoryFBs[outputHistoryIndex]->Unbind();

            m_TAAHistoryIndex = outputHistoryIndex;
            
            resolvedSceneTexture = m_TAAHistoryFBs[outputHistoryIndex]->GetColorAttachmentRendererID(0);
        }

        // Auto-Exposure & Eye Adaptation Pass (Physical Photometric Metering & Histogram)
        if (m_AutoExposureSettings.Enabled && !Renderer3D::IsUnlit()) {
            if (m_AutoExposureSettings.Method == EAutoExposureMethod::Manual) {
                m_Exposure = m_EyeAdaptation.Update(deltaTime, m_AutoExposureSettings);
            } else if (m_LuminanceDownsampleShader && m_LuminanceFB) {
                m_LuminanceFB->Bind();
                GraphicsAPI::Viewport(0, 0, 64, 64);
                m_LuminanceDownsampleShader->Bind();
                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
                m_LuminanceDownsampleShader->SetInt("u_Scene", 0);
                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);

                // Lazily allocate PBOs if not already created
                if (m_LuminancePBOs[0] == 0 && GraphicsAPI::GetImpl()) {
                    GraphicsAPI::GenBuffers(static_cast<int32_t>(LUMINANCE_PBO_COUNT), m_LuminancePBOs);
                    for (size_t i = 0; i < LUMINANCE_PBO_COUNT; ++i) {
                        GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, m_LuminancePBOs[i]);
                        GraphicsAPI::BufferData(GL_PIXEL_PACK_BUFFER, 64 * 64 * 4 * sizeof(float), nullptr, GL_STREAM_READ);
                    }
                    GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                    m_PBOIndex = 0;
                    m_PBOFramesInFlight = 0;
                }

                if (m_LuminancePBOs[0] != 0) {
                    // 1. Asynchronous readback into write PBO (zero CPU pipeline stall)
                    uint32_t writeIdx = m_PBOIndex;
                    GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, m_LuminancePBOs[writeIdx]);
                    GraphicsAPI::ReadPixels(0, 0, 64, 64, GL_RGBA, GL_FLOAT, nullptr);
                    GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, 0);

                    // Insert fence sync after DMA copy command
                    if (m_LuminanceSyncs[writeIdx]) {
                        glDeleteSync(static_cast<GLsync>(m_LuminanceSyncs[writeIdx]));
                    }
                    m_LuminanceSyncs[writeIdx] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);

                    m_LuminanceFB->Unbind();

                    // Advance ring buffer pointer
                    m_PBOIndex = (m_PBOIndex + 1) % LUMINANCE_PBO_COUNT;

                    // With 3 PBOs, read buffer N-2 frames in the past to guarantee completion without GPU stalls
                    if (m_PBOFramesInFlight < LUMINANCE_PBO_COUNT) {
                        m_PBOFramesInFlight++;
                        m_Exposure = m_EyeAdaptation.Update(deltaTime, m_AutoExposureSettings);
                    } else {
                        uint32_t readIdx = m_PBOIndex;

                        bool gpuReady = true;
                        if (m_LuminanceSyncs[readIdx]) {
                            GLenum waitResult = glClientWaitSync(static_cast<GLsync>(m_LuminanceSyncs[readIdx]), 0, 0);
                            if (waitResult != GL_ALREADY_SIGNALED && waitResult != GL_CONDITION_SATISFIED) {
                                gpuReady = false; // GPU still working on this buffer, skip to prevent stalling
                            }
                        }

                        if (gpuReady) {
                            GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, m_LuminancePBOs[readIdx]);
                            void* ptr = GraphicsAPI::MapBufferRange(GL_PIXEL_PACK_BUFFER, 0, 64 * 64 * 4 * sizeof(float), GL_MAP_READ_BIT);
                            if (!ptr) {
                                ptr = GraphicsAPI::MapBuffer(GL_PIXEL_PACK_BUFFER, GL_READ_ONLY);
                            }

                            if (ptr) {
                                const float* mappedFloats = reinterpret_cast<const float*>(ptr);
                                std::memcpy(m_LuminanceBuffer.data(), mappedFloats, 64 * 64 * 4 * sizeof(float));
                                GraphicsAPI::UnmapBuffer(GL_PIXEL_PACK_BUFFER);

                                std::vector<float> scalarLuminance(64 * 64);
                                for (size_t i = 0; i < 64 * 64; ++i) {
                                    scalarLuminance[i] = m_LuminanceBuffer[i * 4];
                                }

                                float measuredLum = 0.18f;
                                if (m_AutoExposureSettings.Method == EAutoExposureMethod::Histogram) {
                                    measuredLum = m_EyeAdaptation.ComputeHistogramAverageLuminance(scalarLuminance.data(), scalarLuminance.size(), m_AutoExposureSettings);
                                } else {
                                    measuredLum = m_EyeAdaptation.ComputeBasicAverageLuminance(scalarLuminance.data(), scalarLuminance.size());
                                }

                                m_Exposure = m_EyeAdaptation.Update(deltaTime, m_AutoExposureSettings, measuredLum);
                            } else {
                                m_Exposure = m_EyeAdaptation.Update(deltaTime, m_AutoExposureSettings);
                            }
                            GraphicsAPI::BindBuffer(GL_PIXEL_PACK_BUFFER, 0);
                        } else {
                            m_Exposure = m_EyeAdaptation.Update(deltaTime, m_AutoExposureSettings);
                        }
                    }
                } else {
                    // Fallback path when PBOs are unsupported / headless
                    GraphicsAPI::ReadPixels(0, 0, 64, 64, GL_RGBA, GL_FLOAT, m_LuminanceBuffer.data());
                    m_LuminanceFB->Unbind();

                    std::vector<float> scalarLuminance(64 * 64);
                    for (size_t i = 0; i < 64 * 64; ++i) {
                        scalarLuminance[i] = m_LuminanceBuffer[i * 4];
                    }

                    float measuredLum = 0.18f;
                    if (m_AutoExposureSettings.Method == EAutoExposureMethod::Histogram) {
                        measuredLum = m_EyeAdaptation.ComputeHistogramAverageLuminance(scalarLuminance.data(), scalarLuminance.size(), m_AutoExposureSettings);
                    } else {
                        measuredLum = m_EyeAdaptation.ComputeBasicAverageLuminance(scalarLuminance.data(), scalarLuminance.size());
                    }

                    m_Exposure = m_EyeAdaptation.Update(deltaTime, m_AutoExposureSettings, measuredLum);
                }
            }
        } else {
            m_Exposure = 1.0f;
        }

        uint32_t sunShaftsTexture = m_BlackTexture; // Default to no shafts

        // Pass 0.5: Sun Shafts / God Rays (if enabled and we have a valid sun)
        const DirectionalLight* primarySun = Renderer3D::GetPrimaryDirectionalLight();
        bool sunCastsShafts = primarySun ? primarySun->CastLightShafts : true;
        if (m_SunShaftsEnabled && sunCastsShafts && m_SunShaftsShader && m_SunShaftsFB && !Renderer3D::IsUnlit() && glm::length(Renderer3D::GetSunColor()) > 0.001f) {
            glm::vec3 sunDirection = -Renderer3D::GetSunDirection();
            glm::mat4 vp = projection * Renderer3D::GetViewMatrix();
            glm::vec4 sunClipPos = vp * glm::vec4(sunDirection, 0.0f); // 0.0 w makes it project infinitely far!

            if (sunClipPos.w > 0.0f) {
                glm::vec3 sunNdc = glm::vec3(sunClipPos) / sunClipPos.w;
                glm::vec2 sunScreenPos = glm::vec2(sunNdc) * 0.5f + 0.5f;

                // Only draw shafts if the sun is actually on screen!
                if (sunScreenPos.x >= -0.2f && sunScreenPos.x <= 1.2f && sunScreenPos.y >= -0.2f && sunScreenPos.y <= 1.2f) {
                    uint32_t sw = m_SunShaftsFB->GetSpecification().Width;
                    uint32_t sh = m_SunShaftsFB->GetSpecification().Height;

                    m_SunShaftsFB->Bind();
                    GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                    GraphicsAPI::Viewport(0, 0, sw, sh);
                    m_SunShaftsShader->Bind();

                    GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
                    m_SunShaftsShader->SetInt("u_CurrentColor", 0);

                    GraphicsAPI::ActiveTexture(GL_TEXTURE1);
                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
                    m_SunShaftsShader->SetInt("u_DepthMap", 1);

                    m_SunShaftsShader->SetFloat2("u_SunScreenPos", sunScreenPos.x, sunScreenPos.y);
                    glm::vec3 rawColor = Renderer3D::GetSunColor();
                    glm::vec3 sunColor = (glm::length(rawColor) > 0.001f) ? glm::normalize(rawColor) : glm::vec3(1.0f);
                    m_SunShaftsShader->SetFloat3("u_SunColor", sunColor.x, sunColor.y, sunColor.z);

                    if (primarySun) {
                        m_SunShaftsShader->SetFloat("u_SunDensity", primarySun->LightShaftDensity);
                        m_SunShaftsShader->SetFloat("u_SunWeight", primarySun->LightShaftWeight);
                        m_SunShaftsShader->SetFloat("u_SunDecay", primarySun->LightShaftDecay);
                        m_SunShaftsShader->SetFloat("u_SunExposure", primarySun->LightShaftExposure);
                    }

                    GraphicsAPI::BindVertexArray(m_QuadVAO);
                    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                    m_SunShaftsFB->Unbind();

                    // Perform horizontal blur: m_SunShaftsFB -> m_PingFB
                    m_PingFB->Bind();
                    GraphicsAPI::Viewport(0, 0, sw, sh);
                    m_BlurShader->Bind();
                    GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SunShaftsFB->GetColorAttachmentRendererID(0));
                    m_BlurShader->SetInt("u_Image", 0);
                    m_BlurShader->SetInt("u_Horizontal", 1);
                    GraphicsAPI::BindVertexArray(m_QuadVAO);
                    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                    m_PingFB->Unbind();

                    // Perform vertical blur: m_PingFB -> m_SunShaftsFB
                    m_SunShaftsFB->Bind();
                    GraphicsAPI::Viewport(0, 0, sw, sh);
                    GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_PingFB->GetColorAttachmentRendererID(0));
                    m_BlurShader->SetInt("u_Horizontal", 0);
                    GraphicsAPI::BindVertexArray(m_QuadVAO);
                    glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                    m_SunShaftsFB->Unbind();

                    sunShaftsTexture = m_SunShaftsFB->GetColorAttachmentRendererID(0);
                }
            }
        }

        // 5-Mip Dual-Kawase / Jimenez Bloom Pyramid (if enabled)
        if (m_BloomEnabled && m_BloomDownsampleShader && m_BloomUpsampleShader && m_BloomPyramid[0].FBO) {
            // 1. Downsample passes (Mip 0 from Scene with soft knee threshold, then down to Mip 4)
            RenderCommand::SetBlend(false);
            m_BloomDownsampleShader->Bind();

            // Pass 0: Full-res scene -> Mip 0
            m_BloomPyramid[0].FBO->Bind();
            GraphicsAPI::Viewport(0, 0, m_BloomPyramid[0].Width, m_BloomPyramid[0].Height);
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
            m_BloomDownsampleShader->SetInt("u_SourceTexture", 0);
            m_BloomDownsampleShader->SetFloat2("u_TexelSize", 1.0f / (float)width, 1.0f / (float)height);
            m_BloomDownsampleShader->SetInt("u_MipLevel", 0);
            m_BloomDownsampleShader->SetFloat("u_Threshold", m_BloomThreshold);
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_BloomPyramid[0].FBO->Unbind();

            // Passes 1 to 4: Mip (i - 1) -> Mip i
            for (uint32_t i = 1; i < BLOOM_MIP_COUNT; ++i) {
                m_BloomPyramid[i].FBO->Bind();
                GraphicsAPI::Viewport(0, 0, m_BloomPyramid[i].Width, m_BloomPyramid[i].Height);
                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_BloomPyramid[i - 1].FBO->GetColorAttachmentRendererID(0));
                m_BloomDownsampleShader->SetInt("u_SourceTexture", 0);
                m_BloomDownsampleShader->SetFloat2("u_TexelSize", 1.0f / (float)m_BloomPyramid[i - 1].Width, 1.0f / (float)m_BloomPyramid[i - 1].Height);
                m_BloomDownsampleShader->SetInt("u_MipLevel", (int)i);
                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                m_BloomPyramid[i].FBO->Unbind();
            }

            // 2. Upsample passes with Additive Blending: Mip 4 -> Mip 3 -> Mip 2 -> Mip 1 -> Mip 0
            RenderCommand::SetBlend(true);
            RenderCommand::SetBlendFunc(EBlendFactor::One, EBlendFactor::One);
            m_BloomUpsampleShader->Bind();
            m_BloomUpsampleShader->SetFloat("u_FilterRadius", 1.0f);

            for (int i = (int)BLOOM_MIP_COUNT - 1; i > 0; --i) {
                const auto& srcMip = m_BloomPyramid[i];
                const auto& dstMip = m_BloomPyramid[i - 1];

                dstMip.FBO->Bind();
                GraphicsAPI::Viewport(0, 0, dstMip.Width, dstMip.Height);
                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, srcMip.FBO->GetColorAttachmentRendererID(0));
                m_BloomUpsampleShader->SetInt("u_SourceTexture", 0);
                m_BloomUpsampleShader->SetFloat2("u_TexelSize", 1.0f / (float)srcMip.Width, 1.0f / (float)srcMip.Height);
                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                dstMip.FBO->Unbind();
            }

            RenderCommand::SetBlend(false);
        } else if (m_BloomEnabled && m_PingFB && m_PongFB && m_BloomExtractShader && m_BlurShader) {
            uint32_t hw = width / 2;
            uint32_t hh = height / 2;
            if (hw < 1) hw = 1;
            if (hh < 1) hh = 1;

            // Pass 1: Extract bright areas to ping (half-res)
            m_PingFB->Bind();
            GraphicsAPI::Viewport(0, 0, hw, hh);
            m_BloomExtractShader->Bind();
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
            m_BloomExtractShader->SetInt("u_Scene", 0);
            m_BloomExtractShader->SetFloat("u_Threshold", m_BloomThreshold);
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_PingFB->Unbind();

            // Pass 2: Horizontal blur ping → pong
            m_PongFB->Bind();
            GraphicsAPI::Viewport(0, 0, hw, hh);
            m_BlurShader->Bind();
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_PingFB->GetColorAttachmentRendererID(0));
            m_BlurShader->SetInt("u_Image", 0);
            m_BlurShader->SetInt("u_Horizontal", 1);
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_PongFB->Unbind();

            // Pass 3: Vertical blur pong → ping
            m_PingFB->Bind();
            GraphicsAPI::Viewport(0, 0, hw, hh);
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_PongFB->GetColorAttachmentRendererID(0));
            m_BlurShader->SetInt("u_Horizontal", 0);
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_PingFB->Unbind();
        }

        // SSAO Pass (if enabled)
        if (m_SSAOEnabled && m_SSAOFB && m_SSAOBlurFB) {
            // Generate SSAO
            m_SSAOFB->Bind();
            GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
            GraphicsAPI::Viewport(0, 0, width, height);
            m_SSAOShader->Bind();
            
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
            m_SSAOShader->SetInt("u_DepthMap", 0);
            
            GraphicsAPI::ActiveTexture(GL_TEXTURE1);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_NoiseTexture);
            m_SSAOShader->SetInt("u_NoiseMap", 1);

            auto gbuffer = Application::Get().GetRenderPipeline().GetGBufferFBO();
            if (gbuffer && gbuffer->GetColorAttachmentRendererID(1) != 0) {
                GraphicsAPI::ActiveTexture(GL_TEXTURE2);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(1));
                m_SSAOShader->SetInt("u_GBufferB", 2);
            }
            m_SSAOShader->SetMat4("u_View", Renderer3D::GetViewMatrix());
            
            for (unsigned int i = 0; i < 64; ++i) {
                m_SSAOShader->SetFloat3(m_SSAOSampleUniformNames[i], m_SSAOSamples[i].x, m_SSAOSamples[i].y, m_SSAOSamples[i].z);
            }
            
            m_SSAOShader->SetMat4("u_Projection", projection);
            m_SSAOShader->SetMat4("u_InvProjection", glm::inverse(projection));
            m_SSAOShader->SetFloat2("u_ScreenSize", (float)width, (float)height);
            m_SSAOShader->SetFloat("u_Radius", m_SSAORadius);
            m_SSAOShader->SetFloat("u_Bias", m_SSAOBias);
            
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_SSAOFB->Unbind();

            // SSAO Temporal Accumulation
            uint32_t currentHistoryIndex = 1 - m_SSAOHistoryIndex;
            m_SSAOHistoryFBs[currentHistoryIndex]->Bind();
            GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
            GraphicsAPI::Viewport(0, 0, width, height);
            m_SSAOTemporalShader->Bind();

            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSAOFB->GetColorAttachmentRendererID(0));
            m_SSAOTemporalShader->SetInt("u_CurrentSSAO", 0);

            GraphicsAPI::ActiveTexture(GL_TEXTURE1);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSAOHistoryFBs[m_SSAOHistoryIndex]->GetColorAttachmentRendererID(0));
            m_SSAOTemporalShader->SetInt("u_HistorySSAO", 1);

            GraphicsAPI::ActiveTexture(GL_TEXTURE2);
            uint32_t velocityTexture = m_BlackTexture;
            if (gbuffer && gbuffer->GetColorAttachmentRendererID(3) != 0) {
                velocityTexture = gbuffer->GetColorAttachmentRendererID(3);
            }
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, velocityTexture);
            m_SSAOTemporalShader->SetInt("u_VelocityMap", 2);

            GraphicsAPI::ActiveTexture(GL_TEXTURE3);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
            m_SSAOTemporalShader->SetInt("u_DepthMap", 3);

            m_SSAOTemporalShader->SetMat4("u_CurrentInvVP", glm::inverse(currentVP));
            m_SSAOTemporalShader->SetMat4("u_PrevVP", m_PrevVP);

            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_SSAOHistoryFBs[currentHistoryIndex]->Unbind();

            m_SSAOHistoryIndex = currentHistoryIndex;

            // Blur SSAO (4x4 Edge-preserving Bilateral Filter)
            m_SSAOBlurFB->Bind();
            GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
            GraphicsAPI::Viewport(0, 0, width, height);
            m_SSAOBlurShader->Bind();
            
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSAOHistoryFBs[m_SSAOHistoryIndex]->GetColorAttachmentRendererID(0));
            m_SSAOBlurShader->SetInt("u_SSAOInput", 0);

            GraphicsAPI::ActiveTexture(GL_TEXTURE1);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
            m_SSAOBlurShader->SetInt("u_DepthMap", 1);

            GraphicsAPI::ActiveTexture(GL_TEXTURE2);
            uint32_t normalTexture = (gbuffer && gbuffer->GetColorAttachmentRendererID(1) != 0) ? gbuffer->GetColorAttachmentRendererID(1) : m_BlackTexture;
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, normalTexture);
            m_SSAOBlurShader->SetInt("u_GBufferB", 2);

            m_SSAOBlurShader->SetFloat2("u_TexelSize", 1.0f / (float)width, 1.0f / (float)height);
            
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_SSAOBlurFB->Unbind();
        }

        // SSGI Pass (if enabled)
        if (m_SSGIEnabled && m_SSGIFB && m_SSGIBlurFB && m_SSGIShader && m_SSGIBlurShader && m_SSGITemporalShader && m_SSGIHistoryFBs[0] && m_SSGIHistoryFBs[1]) {
            auto gbuffer = Application::Get().GetRenderPipeline().GetGBufferFBO();
            if (gbuffer) {
                // 1. Render Raw SSGI
                m_SSGIFB->Bind();
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                GraphicsAPI::Viewport(0, 0, width, height);
                m_SSGIShader->Bind();

                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
                m_SSGIShader->SetInt("u_CurrentColor", 0);

                GraphicsAPI::ActiveTexture(GL_TEXTURE1);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(1));
                m_SSGIShader->SetInt("u_GBufferB", 1);

                GraphicsAPI::ActiveTexture(GL_TEXTURE3);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
                m_SSGIShader->SetInt("u_DepthMap", 3);

                GraphicsAPI::ActiveTexture(GL_TEXTURE4);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_NoiseTexture);
                m_SSGIShader->SetInt("u_NoiseMap", 4);

                m_SSGIShader->SetMat4("u_Projection", projection);
                m_SSGIShader->SetMat4("u_InvProjection", glm::inverse(projection));
                m_SSGIShader->SetMat4("u_View", Renderer3D::GetViewMatrix());
                m_SSGIShader->SetMat4("u_InvView", glm::inverse(Renderer3D::GetViewMatrix()));

                m_SSGIShader->SetFloat("u_Radius", m_SSGIRadius);
                m_SSGIShader->SetFloat("u_Bias", 0.05f);
                m_SSGIShader->SetInt("u_Steps", m_SSGISteps);
                m_SSGIShader->SetInt("u_Rays", m_SSGIRays);
                m_SSGIShader->SetFloat2("u_ScreenSize", (float)width, (float)height);

                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                m_SSGIFB->Unbind();

                // 2. Perform SSGI Temporal Denoising & Accumulation
                uint32_t currentHistoryIndex = 1 - m_SSGIHistoryIndex;
                m_SSGIHistoryFBs[currentHistoryIndex]->Bind();
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                GraphicsAPI::Viewport(0, 0, width, height);
                m_SSGITemporalShader->Bind();

                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSGIFB->GetColorAttachmentRendererID(0));
                m_SSGITemporalShader->SetInt("u_CurrentSSGI", 0);

                GraphicsAPI::ActiveTexture(GL_TEXTURE1);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSGIHistoryFBs[m_SSGIHistoryIndex]->GetColorAttachmentRendererID(0));
                m_SSGITemporalShader->SetInt("u_HistorySSGI", 1);

                GraphicsAPI::ActiveTexture(GL_TEXTURE2);
                uint32_t velocityTexture = m_BlackTexture;
                if (gbuffer && gbuffer->GetColorAttachmentRendererID(3) != 0) {
                    velocityTexture = gbuffer->GetColorAttachmentRendererID(3);
                }
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, velocityTexture);
                m_SSGITemporalShader->SetInt("u_VelocityMap", 2);

                GraphicsAPI::ActiveTexture(GL_TEXTURE3);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
                m_SSGITemporalShader->SetInt("u_DepthMap", 3);

                m_SSGITemporalShader->SetMat4("u_CurrentInvVP", glm::inverse(currentVP));
                m_SSGITemporalShader->SetMat4("u_PrevVP", m_PrevVP);

                m_SSGITemporalShader->SetFloat2("u_TexelSize", 1.0f / (float)width, 1.0f / (float)height);
                m_SSGITemporalShader->SetFloat("u_Feedback", 0.90f);

                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                m_SSGIHistoryFBs[currentHistoryIndex]->Unbind();

                m_SSGIHistoryIndex = currentHistoryIndex;

                // 3. Perform Bilateral Blur on temporally accumulated SSGI
                m_SSGIBlurFB->Bind();
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                GraphicsAPI::Viewport(0, 0, width, height);
                m_SSGIBlurShader->Bind();

                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSGIHistoryFBs[m_SSGIHistoryIndex]->GetColorAttachmentRendererID(0));
                m_SSGIBlurShader->SetInt("u_SSGIInput", 0);

                GraphicsAPI::ActiveTexture(GL_TEXTURE1);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
                m_SSGIBlurShader->SetInt("u_DepthMap", 1);

                GraphicsAPI::ActiveTexture(GL_TEXTURE2);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(1));
                m_SSGIBlurShader->SetInt("u_GBufferB", 2);

                m_SSGIBlurShader->SetFloat2("u_TexelSize", 1.0f / (float)width, 1.0f / (float)height);

                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                m_SSGIBlurFB->Unbind();
            }
        }

        // SSR Pass (Screen-Space Reflections)
        if (m_SSREnabled && m_SSRFB && m_SSRBlurFB && m_SSRShader && m_SSRBlurShader && !Renderer3D::IsUnlit()) {
            auto gbuffer = Application::Get().GetRenderPipeline().GetGBufferFBO();
            if (gbuffer) {
                // 1. Raymarch SSR into m_SSRFB
                m_SSRFB->Bind();
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                GraphicsAPI::Viewport(0, 0, width, height);
                m_SSRShader->Bind();

                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
                m_SSRShader->SetInt("u_SceneColor", 0);

                GraphicsAPI::ActiveTexture(GL_TEXTURE1);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(0));
                m_SSRShader->SetInt("u_GBufferA", 1);

                GraphicsAPI::ActiveTexture(GL_TEXTURE2);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(1));
                m_SSRShader->SetInt("u_GBufferB", 2);

                GraphicsAPI::ActiveTexture(GL_TEXTURE4);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
                m_SSRShader->SetInt("u_DepthMap", 4);

                GraphicsAPI::ActiveTexture(GL_TEXTURE5);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_NoiseTexture);
                m_SSRShader->SetInt("u_NoiseMap", 5);

                GraphicsAPI::ActiveTexture(GL_TEXTURE6);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(4));
                m_SSRShader->SetInt("u_GBufferE", 6);

                glm::mat4 vp = projection * Renderer3D::GetViewMatrix();
                m_SSRShader->SetMat4("u_ViewProjection", vp);
                m_SSRShader->SetMat4("u_InvViewProjection", glm::inverse(vp));
                m_SSRShader->SetMat4("u_View", Renderer3D::GetViewMatrix());
                m_SSRShader->SetMat4("u_Projection", projection);

                glm::vec3 cameraPos = glm::vec3(glm::inverse(Renderer3D::GetViewMatrix())[3]);
                m_SSRShader->SetFloat3("u_CameraPos", cameraPos.x, cameraPos.y, cameraPos.z);

                m_SSRShader->SetInt("u_MaxSteps", m_SSRSteps);
                m_SSRShader->SetInt("u_BinarySteps", 6);
                m_SSRShader->SetFloat("u_MaxDistance", 30.0f);
                m_SSRShader->SetFloat("u_Thickness", 0.5f);
                m_SSRShader->SetFloat("u_MaxRoughness", m_SSRMaxRoughness);
                m_SSRShader->SetFloat("u_Intensity", m_SSRIntensity);
                m_SSRShader->SetFloat2("u_ScreenSize", (float)width, (float)height);

                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                m_SSRFB->Unbind();

                // 2. Cross-Bilateral Blur into m_SSRBlurFB
                m_SSRBlurFB->Bind();
                GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
                GraphicsAPI::Viewport(0, 0, width, height);
                m_SSRBlurShader->Bind();

                GraphicsAPI::ActiveTexture(GL_TEXTURE0);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSRFB->GetColorAttachmentRendererID(0));
                m_SSRBlurShader->SetInt("u_SSRInput", 0);

                GraphicsAPI::ActiveTexture(GL_TEXTURE1);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
                m_SSRBlurShader->SetInt("u_DepthMap", 1);

                GraphicsAPI::ActiveTexture(GL_TEXTURE2);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(1));
                m_SSRBlurShader->SetInt("u_GBufferB", 2);

                m_SSRBlurShader->SetFloat2("u_TexelSize", 1.0f / (float)width, 1.0f / (float)height);

                GraphicsAPI::BindVertexArray(m_QuadVAO);
                glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
                m_SSRBlurFB->Unbind();
            }
        }

        // Composite Pass: write to m_CompositeFB
        if (m_CompositeFB) {
            m_CompositeFB->Bind();
            GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT);
            GraphicsAPI::Viewport(0, 0, width, height);
            m_CompositeShader->Bind();
            
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, resolvedSceneTexture);
            m_CompositeShader->SetInt("u_Scene", 0);
            
            GraphicsAPI::ActiveTexture(GL_TEXTURE1);
            if (m_BloomEnabled && m_PingFB) {
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_PingFB->GetColorAttachmentRendererID(0));
            } else {
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
            }
            m_CompositeShader->SetInt("u_Bloom", 1);
            
            if (m_SSAOEnabled && m_SSAOBlurFB) {
                GraphicsAPI::ActiveTexture(GL_TEXTURE2);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSAOBlurFB->GetColorAttachmentRendererID(0));
                m_CompositeShader->SetInt("u_SSAOMap", 2);
                m_CompositeShader->SetInt("u_SSAOEnabled", 1);
            } else {
                m_CompositeShader->SetInt("u_SSAOEnabled", 0);
            }

            if (m_SSGIEnabled && m_SSGIBlurFB) {
                GraphicsAPI::ActiveTexture(GL_TEXTURE3);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSGIBlurFB->GetColorAttachmentRendererID(0));
                m_CompositeShader->SetInt("u_SSGIMap", 3);
                m_CompositeShader->SetInt("u_SSGIEnabled", 1);
            } else {
                m_CompositeShader->SetInt("u_SSGIEnabled", 0);
            }

            // Upload depth map, inverse view-projection, and camera position for height fog
            GraphicsAPI::ActiveTexture(GL_TEXTURE4);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, depthTexture);
            m_CompositeShader->SetInt("u_DepthMap", 4);

            // Upload Sun Shafts map to unit 5
            GraphicsAPI::ActiveTexture(GL_TEXTURE5);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, sunShaftsTexture);
            m_CompositeShader->SetInt("u_SunShaftsMap", 5);

            // Upload SSR map to unit 6
            if (m_SSREnabled && m_SSRBlurFB && !Renderer3D::IsUnlit()) {
                GraphicsAPI::ActiveTexture(GL_TEXTURE6);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SSRBlurFB->GetColorAttachmentRendererID(0));
                m_CompositeShader->SetInt("u_SSRMap", 6);
                m_CompositeShader->SetInt("u_SSREnabled", 1);
            } else {
                m_CompositeShader->SetInt("u_SSREnabled", 0);
            }

            // Upload GBufferA (Albedo / Metallic) to unit 7
            auto gbuffer = Application::Get().GetRenderPipeline().GetGBufferFBO();
            bool hasGBuffer = (gbuffer && gbuffer->GetColorAttachmentRendererID(0) != 0);
            GraphicsAPI::ActiveTexture(GL_TEXTURE7);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, hasGBuffer ? gbuffer->GetColorAttachmentRendererID(0) : m_BlackTexture);
            m_CompositeShader->SetInt("u_GBufferA", 7);
            m_CompositeShader->SetInt("u_HasGBuffer", hasGBuffer ? 1 : 0);

            if (primarySun) {
                m_CompositeShader->SetFloat3("u_SunDirection", primarySun->Direction.x, primarySun->Direction.y, primarySun->Direction.z);
                m_CompositeShader->SetFloat3("u_SunLightColor", primarySun->Color.x * primarySun->Intensity, primarySun->Color.y * primarySun->Intensity, primarySun->Color.z * primarySun->Intensity);
                m_CompositeShader->SetFloat("u_VolumetricScattering", primarySun->VolumetricFogScattering);
            } else {
                glm::vec3 sunDir = Renderer3D::GetSunDirection();
                glm::vec3 sunCol = Renderer3D::GetSunColor();
                m_CompositeShader->SetFloat3("u_SunDirection", sunDir.x, sunDir.y, sunDir.z);
                m_CompositeShader->SetFloat3("u_SunLightColor", sunCol.x, sunCol.y, sunCol.z);
                m_CompositeShader->SetFloat("u_VolumetricScattering", 1.0f);
            }

            glm::mat4 invVP = glm::inverse(projection * Renderer3D::GetViewMatrix());
            m_CompositeShader->SetMat4("u_InvViewProjection", invVP);
            
            glm::vec3 cameraPos = glm::vec3(glm::inverse(Renderer3D::GetViewMatrix())[3]);
            m_CompositeShader->SetFloat4("u_CameraPos", cameraPos.x, cameraPos.y, cameraPos.z, 1.0f);
            
            bool isUnlit = Renderer3D::IsUnlit();
            m_CompositeShader->SetInt("u_IsUnlit", isUnlit ? 1 : 0);
            m_CompositeShader->SetFloat("u_BloomIntensity", (m_BloomEnabled && !isUnlit) ? m_BloomIntensity : 0.0f);
            m_CompositeShader->SetFloat("u_Exposure", isUnlit ? 1.0f : m_Exposure);
            m_CompositeShader->SetFloat3("u_ColorSaturation", m_ColorSaturation.x, m_ColorSaturation.y, m_ColorSaturation.z);
            m_CompositeShader->SetFloat3("u_ColorContrast", m_ColorContrast.x, m_ColorContrast.y, m_ColorContrast.z);
            m_CompositeShader->SetFloat3("u_ColorGamma", m_ColorGamma.x, m_ColorGamma.y, m_ColorGamma.z);
            m_CompositeShader->SetFloat3("u_ColorGain", m_ColorGain.x, m_ColorGain.y, m_ColorGain.z);
            m_CompositeShader->SetFloat3("u_ColorTint", m_ColorTint.x, m_ColorTint.y, m_ColorTint.z);
            m_CompositeShader->SetFloat("u_VignetteIntensity", m_VignetteIntensity);
            m_CompositeShader->SetFloat("u_VignetteSmoothness", m_VignetteSmoothness);
            m_CompositeShader->SetFloat2("u_LetterboxMin", letterboxMin.x, letterboxMin.y);
            m_CompositeShader->SetFloat2("u_LetterboxMax", letterboxMax.x, letterboxMax.y);
            
            GraphicsAPI::BindVertexArray(m_QuadVAO);
            glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
            m_CompositeFB->Unbind();

            glBindFramebuffer(GL_READ_FRAMEBUFFER, m_CompositeFB->GetRendererID());
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, target->GetRendererID());
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glDrawBuffer(GL_COLOR_ATTACHMENT0);
            glBlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);

            // Restore target's draw buffers if it has multiple color attachments
            int colorAttachmentCount = 0;
            for (const auto& attachment : target->GetSpecification().Attachments.Attachments) {
                if (attachment.TextureFormat != FramebufferTextureFormat::Depth &&
                    attachment.TextureFormat != FramebufferTextureFormat::None) {
                    colorAttachmentCount++;
                }
            }
            if (colorAttachmentCount > 1) {
                glBindFramebuffer(GL_FRAMEBUFFER, target->GetRendererID());
                GLenum buffers[4] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2, GL_COLOR_ATTACHMENT3 };
                glDrawBuffers(colorAttachmentCount, buffers);
            }
            glBindFramebuffer(GL_FRAMEBUFFER, 0);

            // Clean up and reset active texture unit to GL_TEXTURE0 to prevent OpenGL state leaks!
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
        }

        m_PrevVP = currentVP;

        // Re-enable blending for subsequent UI rendering passes!
        RenderCommand::SetBlend(true);
        RenderCommand::SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::OneMinusSrcAlpha);
    }

}
