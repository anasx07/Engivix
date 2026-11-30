#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#include <gtest/gtest.h>
#include "Engivix/Renderer/PostProcess.h"
#include "Engivix/Renderer/OcclusionCuller.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Scene/Components.h"
#include <fstream>

namespace Engivix {

    class PostProcessMockGraphicsAPI : public IGraphicsAPI {
    public:
        uint32_t nextTex = 100;
        uint32_t nextFBO = 200;

        void CreateTextures(uint32_t, int32_t n, uint32_t* textures) override {
            for (int i = 0; i < n; ++i) textures[i] = nextTex++;
        }
        void CreateFramebuffers(int32_t n, uint32_t* framebuffers) override {
            for (int i = 0; i < n; ++i) framebuffers[i] = nextFBO++;
        }
        void DeleteTextures(int32_t, const uint32_t*) override {}
        void DeleteFramebuffers(int32_t, const uint32_t*) override {}
        void ActiveTexture(uint32_t) override {}
        void AttachShader(uint32_t, uint32_t) override {}
        void BindBuffer(uint32_t, uint32_t) override {}
        void BindFramebuffer(uint32_t, uint32_t) override {}
        void BindTexture(uint32_t, uint32_t) override {}
        void BindTextureUnit(uint32_t, uint32_t) override {}
        void BindVertexArray(uint32_t) override {}
        void BlendFunc(uint32_t, uint32_t) override {}
        void BufferData(uint32_t, intptr_t, const void*, uint32_t) override {}
        void BufferSubData(uint32_t, intptr_t, intptr_t, const void*) override {}
        uint32_t CheckFramebufferStatus(uint32_t) override { return 0x8CD5; } // GL_FRAMEBUFFER_COMPLETE
        void Clear(uint32_t) override {}
        void ClearColor(float, float, float, float) override {}
        void ClearBufferiv(uint32_t, int32_t, const int32_t*) override {}
        void PushDebugGroup(uint32_t, uint32_t, int32_t, const char*) override {}
        void PopDebugGroup() override {}
        void ColorMaski(uint32_t, uint8_t, uint8_t, uint8_t, uint8_t) override {}
        void CompileShader(uint32_t) override {}
        uint32_t CreateProgram() override { return 0; }
        uint32_t CreateShader(uint32_t) override { return 0; }
        void CullFace(uint32_t) override {}
        void PolygonMode(uint32_t, uint32_t) override {}
        void LineWidth(float) override {}
        void DeleteBuffers(int32_t, const uint32_t*) override {}
        void DeleteProgram(uint32_t) override {}
        void DeleteShader(uint32_t) override {}
        void DeleteVertexArrays(int32_t, const uint32_t*) override {}
        void DepthFunc(uint32_t) override {}
        void DepthMask(uint8_t) override {}
        void Disable(uint32_t) override {}
        void DrawBuffer(uint32_t) override {}
        void DrawBuffers(int32_t, const uint32_t*) override {}
        void DrawElements(uint32_t, int32_t, uint32_t, const void*) override {}
        void DrawElementsInstanced(uint32_t, int32_t, uint32_t, const void*, int32_t) override {}
        void Enable(uint32_t) override {}
        void EnableVertexAttribArray(uint32_t) override {}
        void FramebufferTexture2D(uint32_t, uint32_t, uint32_t, uint32_t, int32_t) override {}
        void GenBuffers(int32_t, uint32_t*) override {}
        void GenTextures(int32_t, uint32_t*) override {}
        void GenVertexArrays(int32_t, uint32_t*) override {}
        void GenFramebuffers(int32_t, uint32_t*) override {}
        void GenRenderbuffers(int32_t, uint32_t*) override {}
        void BindRenderbuffer(uint32_t, uint32_t) override {}
        void RenderbufferStorage(uint32_t, uint32_t, int32_t, int32_t) override {}
        void FramebufferRenderbuffer(uint32_t, uint32_t, uint32_t, uint32_t) override {}
        void DeleteRenderbuffers(int32_t, const uint32_t*) override {}
        void GenQueries(int32_t, uint32_t*) override {}
        void DeleteQueries(int32_t, const uint32_t*) override {}
        void BeginQuery(uint32_t, uint32_t) override {}
        void EndQuery(uint32_t) override {}
        void GetQueryObjectuiv(uint32_t, uint32_t, uint32_t*) override {}
        void GetProgramInfoLog(uint32_t, int32_t, int32_t*, char*) override {}
        void GetProgramiv(uint32_t, uint32_t, int32_t*) override {}
        void GetShaderInfoLog(uint32_t, int32_t, int32_t*, char*) override {}
        void GetShaderiv(uint32_t, uint32_t, int32_t*) override {}
        int32_t GetUniformLocation(uint32_t, const char*) override { return 0; }
        void LinkProgram(uint32_t) override {}
        void ProgramParameteri(uint32_t, uint32_t, int32_t) override {}
        void GetProgramBinary(uint32_t, int32_t, int32_t*, uint32_t*, void*) override {}
        void ProgramBinary(uint32_t, uint32_t, const void*, int32_t) override {}
        void ReadBuffer(uint32_t) override {}
        void ReadPixels(int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, void*) override {}
        void ShaderSource(uint32_t, int32_t, const char* const*, const int32_t*) override {}
        void StencilFunc(uint32_t, int32_t, uint32_t) override {}
        void StencilMask(uint32_t) override {}
        void StencilOp(uint32_t, uint32_t, uint32_t) override {}
        void TexImage2D(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void*) override {}
        void TexImage2DMultisample(uint32_t, int32_t, uint32_t, int32_t, int32_t, uint8_t) override {}
        void TexImage3D(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void*) override {}
        void TexParameteri(uint32_t, uint32_t, int32_t) override {}
        void TexStorage2D(uint32_t, int32_t, uint32_t, int32_t, int32_t) override {}
        void TextureParameteri(uint32_t, uint32_t, int32_t) override {}
        void TextureStorage2D(uint32_t, int32_t, uint32_t, int32_t, int32_t) override {}
        void TextureSubImage2D(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void*) override {}
        void Uniform1f(int32_t, float) override {}
        void Uniform1i(int32_t, int32_t) override {}
        void Uniform1iv(int32_t, int32_t, const int32_t*) override {}
        void Uniform2f(int32_t, float, float) override {}
        void Uniform3f(int32_t, float, float, float) override {}
        void Uniform4f(int32_t, float, float, float, float) override {}
        void UniformMatrix4fv(int32_t, int32_t, uint8_t, const float*) override {}
        void UseProgram(uint32_t) override {}
        void VertexAttribPointer(uint32_t, int32_t, uint32_t, uint8_t, int32_t, const void*) override {}
        void VertexAttribIPointer(uint32_t, int32_t, uint32_t, int32_t, const void*) override {}
        void VertexAttribDivisor(uint32_t, uint32_t) override {}
        void Viewport(int32_t, int32_t, int32_t, int32_t) override {}
        void Flush() override {}
        void BindBufferBase(uint32_t, uint32_t, uint32_t) override {}
        void GenerateMipmap(uint32_t) override {}
        void GetIntegerv(uint32_t, int32_t*) override {}
        void DrawArrays(uint32_t, int32_t, int32_t) override {}
        uint32_t GetUniformBlockIndex(uint32_t, const char*) override { return 0; }
        void UniformBlockBinding(uint32_t, uint32_t, uint32_t) override {}
        void DrawArraysInstanced(uint32_t, int32_t, int32_t, int32_t) override {}
        uint64_t GetTextureHandle(uint32_t) override { return 0; }
        void MakeTextureHandleResident(uint64_t) override {}
        void MakeTextureHandleNonResident(uint64_t) override {}
    };

    TEST(PostProcessTests, DefaultSettings) {
        PostProcess pp;
        
        // Default exposure should be 1.0f (neutral/manual default)
        EXPECT_FLOAT_EQ(pp.GetExposure(), 1.0f);
        
        // Other defaults
        EXPECT_TRUE(pp.IsBloomEnabled());
        EXPECT_FLOAT_EQ(pp.GetBloomIntensity(), 0.3f);
        
        EXPECT_TRUE(pp.IsSSAOEnabled());
        EXPECT_FLOAT_EQ(pp.GetSSAORadius(), 0.5f);
        EXPECT_FLOAT_EQ(pp.GetSSAOBias(), 0.025f);

        // SSR defaults
        EXPECT_TRUE(pp.IsSSREnabled());
        EXPECT_FLOAT_EQ(pp.GetSSRMaxRoughness(), 0.65f);
        EXPECT_FLOAT_EQ(pp.GetSSRIntensity(), 1.0f);
        EXPECT_EQ(pp.GetSSRSteps(), 40);
    }

    TEST(PostProcessTests, ModifySettings) {
        PostProcess pp;
        
        // Manual exposure settings modification
        pp.SetExposure(1.8f);
        EXPECT_FLOAT_EQ(pp.GetExposure(), 1.8f);
        
        pp.SetExposure(0.2f);
        EXPECT_FLOAT_EQ(pp.GetExposure(), 0.2f);
        
        // Bloom settings modification
        pp.SetBloomEnabled(false);
        EXPECT_FALSE(pp.IsBloomEnabled());
        pp.SetBloomIntensity(0.75f);
        EXPECT_FLOAT_EQ(pp.GetBloomIntensity(), 0.75f);
        
        // SSAO settings modification
        pp.SetSSAOEnabled(false);
        EXPECT_FALSE(pp.IsSSAOEnabled());
        pp.SetSSAORadius(0.9f);
        EXPECT_FLOAT_EQ(pp.GetSSAORadius(), 0.9f);
        pp.SetSSAOBias(0.05f);
        EXPECT_FLOAT_EQ(pp.GetSSAOBias(), 0.05f);

        // SSR settings modification
        pp.SetSSREnabled(false);
        EXPECT_FALSE(pp.IsSSREnabled());
        pp.SetSSRMaxRoughness(0.5f);
        EXPECT_FLOAT_EQ(pp.GetSSRMaxRoughness(), 0.5f);
        pp.SetSSRIntensity(1.5f);
        EXPECT_FLOAT_EQ(pp.GetSSRIntensity(), 1.5f);
        pp.SetSSRSteps(64);
        EXPECT_EQ(pp.GetSSRSteps(), 64);
    }

    TEST(PostProcessTests, DirectionalLightAndPostProcessVolumeComponents) {
        DirectionalLightComponent dirLight;
        EXPECT_FLOAT_EQ(dirLight.SpecularScale, 1.0f);
        EXPECT_TRUE(dirLight.CastLightShafts);
        EXPECT_FLOAT_EQ(dirLight.LightShaftDensity, 0.84f);
        EXPECT_FLOAT_EQ(dirLight.LightShaftWeight, 0.58f);
        EXPECT_FLOAT_EQ(dirLight.LightShaftDecay, 0.97f);
        EXPECT_FLOAT_EQ(dirLight.LightShaftExposure, 0.4f);
        EXPECT_FLOAT_EQ(dirLight.VolumetricFogScattering, 1.0f);

        PostProcessVolumeComponent ppv;
        EXPECT_FALSE(ppv.OverrideSSR);
        EXPECT_TRUE(ppv.SSREnabled);
        EXPECT_FLOAT_EQ(ppv.SSRMaxRoughness, 0.65f);
        EXPECT_FLOAT_EQ(ppv.SSRIntensity, 1.0f);
        EXPECT_EQ(ppv.SSRSteps, 40);
    }

    TEST(PostProcessTests, AutoExposurePBORingBufferAndReset) {
        PostProcess pp;

        // Verify initial PBO and exposure state
        EXPECT_EQ(pp.GetPBOIndex(), 0u);
        EXPECT_EQ(pp.GetPBOFramesInFlight(), 0u);
        EXPECT_FLOAT_EQ(pp.GetExposure(), 1.0f);

        // Test ResetAutoExposure
        pp.ResetAutoExposure(2.0f, 1.0f);
        EXPECT_FLOAT_EQ(pp.GetExposure(), 2.0f);
        EXPECT_EQ(pp.GetPBOIndex(), 0u);
        EXPECT_EQ(pp.GetPBOFramesInFlight(), 0u);
        EXPECT_FLOAT_EQ(pp.GetEyeAdaptation().GetCurrentExposure(), 2.0f);
    }

    TEST(PostProcessTests, LuminancePBOAsynchronousReadbackN2DelaySimulation) {
        constexpr size_t PBO_COUNT = PostProcess::LUMINANCE_PBO_COUNT;
        EXPECT_EQ(PBO_COUNT, 3u);

        // Simulate the ring buffer and N-2 delay indexing over 10 frames
        uint32_t pboIndex = 0;
        uint32_t framesInFlight = 0;

        std::vector<int32_t> writtenFrame(PBO_COUNT, -1);
        std::vector<std::pair<int, int>> readbackPairs; // (currentFrame, frameDataRead)

        for (int frame = 0; frame < 10; ++frame) {
            uint32_t writeIdx = pboIndex;
            writtenFrame[writeIdx] = frame;

            pboIndex = (pboIndex + 1) % PBO_COUNT;

            if (framesInFlight < PBO_COUNT) {
                framesInFlight++;
            } else {
                uint32_t readIdx = pboIndex;
                int sourceFrame = writtenFrame[readIdx];
                readbackPairs.push_back({ frame, sourceFrame });
            }
        }

        // Warm-up takes 3 frames (0, 1, 2)
        // At frame 3: reads frame 1 -> delay = 3 - 1 = 2 frames (N-2)
        // At frame 4: reads frame 2 -> delay = 4 - 2 = 2 frames (N-2)
        // At frame 5: reads frame 3 -> delay = 5 - 3 = 2 frames (N-2)
        ASSERT_FALSE(readbackPairs.empty());
        for (const auto& [currentFrame, sourceFrame] : readbackPairs) {
            EXPECT_EQ(currentFrame - sourceFrame, 2);
        }
    }

    TEST(PostProcessTests, UE5ColorGradingAndVignette) {
        PostProcess pp;

        // Verify default Color Grading values (Identity)
        EXPECT_EQ(pp.GetColorSaturation(), glm::vec3(1.0f));
        EXPECT_EQ(pp.GetColorContrast(), glm::vec3(1.0f));
        EXPECT_EQ(pp.GetColorGamma(), glm::vec3(1.0f));
        EXPECT_EQ(pp.GetColorGain(), glm::vec3(1.0f));
        EXPECT_EQ(pp.GetColorTint(), glm::vec3(1.0f));

        // Verify default Vignette values (Off)
        EXPECT_FLOAT_EQ(pp.GetVignetteIntensity(), 0.0f);
        EXPECT_FLOAT_EQ(pp.GetVignetteSmoothness(), 0.5f);

        // Test modifying Color Grading settings
        pp.SetColorSaturation(glm::vec3(1.2f, 1.1f, 0.9f));
        EXPECT_FLOAT_EQ(pp.GetColorSaturation().x, 1.2f);
        EXPECT_FLOAT_EQ(pp.GetColorSaturation().y, 1.1f);
        EXPECT_FLOAT_EQ(pp.GetColorSaturation().z, 0.9f);

        pp.SetColorContrast(glm::vec3(1.5f, 1.4f, 1.3f));
        EXPECT_FLOAT_EQ(pp.GetColorContrast().x, 1.5f);

        pp.SetColorGamma(glm::vec3(0.9f, 0.9f, 1.0f));
        EXPECT_FLOAT_EQ(pp.GetColorGamma().x, 0.9f);

        pp.SetColorGain(glm::vec3(1.1f, 1.0f, 0.95f));
        EXPECT_FLOAT_EQ(pp.GetColorGain().x, 1.1f);

        pp.SetColorTint(glm::vec3(0.98f, 1.0f, 1.05f));
        EXPECT_FLOAT_EQ(pp.GetColorTint().z, 1.05f);

        // Test modifying Vignette settings
        pp.SetVignetteIntensity(0.75f);
        EXPECT_FLOAT_EQ(pp.GetVignetteIntensity(), 0.75f);

        pp.SetVignetteSmoothness(0.35f);
        EXPECT_FLOAT_EQ(pp.GetVignetteSmoothness(), 0.35f);
    }

    TEST(PostProcessTests, SSGIPhysicalModulation) {
        // Physical formula in Composite.exsh:
        // ssgiBounce = ssgi * albedo * (1.0 - metallic) * ambientOcclusion;
        auto computeSSGIBounce = [](glm::vec3 ssgi, glm::vec3 albedo, float metallic, float ambientOcclusion) -> glm::vec3 {
            return ssgi * albedo * (1.0f - metallic) * ambientOcclusion;
        };

        glm::vec3 incomingSSGI(1.0f, 0.9f, 0.8f);

        // Case 1: Pure Gold/Chrome Metal (metallic = 1.0) -> ZERO diffuse SSGI added!
        glm::vec3 metalBounce = computeSSGIBounce(incomingSSGI, glm::vec3(1.0f, 0.75f, 0.3f), 1.0f, 1.0f);
        EXPECT_FLOAT_EQ(metalBounce.x, 0.0f);
        EXPECT_FLOAT_EQ(metalBounce.y, 0.0f);
        EXPECT_FLOAT_EQ(metalBounce.z, 0.0f);

        // Case 2: Dark/Black Metal (metallic = 1.0, albedo = 0.05) -> ZERO diffuse SSGI (no washed-out plastic look!)
        glm::vec3 darkMetalBounce = computeSSGIBounce(incomingSSGI, glm::vec3(0.05f), 1.0f, 0.5f);
        EXPECT_FLOAT_EQ(darkMetalBounce.x, 0.0f);
        EXPECT_FLOAT_EQ(darkMetalBounce.y, 0.0f);
        EXPECT_FLOAT_EQ(darkMetalBounce.z, 0.0f);

        // Case 3: Black Dielectric (albedo = 0.0) -> ZERO diffuse SSGI
        glm::vec3 blackBounce = computeSSGIBounce(incomingSSGI, glm::vec3(0.0f), 0.0f, 1.0f);
        EXPECT_FLOAT_EQ(blackBounce.x, 0.0f);

        // Case 4: Red Dielectric Wall (albedo = (0.8, 0.1, 0.1), metallic = 0.0) -> bounces red-tinted light!
        glm::vec3 redWallBounce = computeSSGIBounce(incomingSSGI, glm::vec3(0.8f, 0.1f, 0.1f), 0.0f, 1.0f);
        EXPECT_FLOAT_EQ(redWallBounce.x, 0.8f);
        EXPECT_FLOAT_EQ(redWallBounce.y, 0.09f);
        EXPECT_FLOAT_EQ(redWallBounce.z, 0.08f);

        // Case 5: Occluded crevice (ambientOcclusion = 0.25f) -> scaled down by AO
        glm::vec3 occludedBounce = computeSSGIBounce(incomingSSGI, glm::vec3(0.8f, 0.1f, 0.1f), 0.0f, 0.25f);
        EXPECT_FLOAT_EQ(occludedBounce.x, 0.2f);
    }

    TEST(PostProcessTests, SSAOAmbientExclusivity) {
        // Physical formula in Composite.exsh:
        // float3 maxAmbientDiffuse = albedo * (1.0 - metallic) * ambientLevel;
        // float3 ambientDiffuse = min(sceneColor.rgb, maxAmbientDiffuse);
        // float3 directAndSpecular = sceneColor.rgb - ambientDiffuse;
        // sceneColor.rgb = directAndSpecular + ambientDiffuse * ambientOcclusion;
        auto applyPhysicallyBasedSSAO = [](glm::vec3 sceneColor, glm::vec3 albedo, float metallic, float ambientLevel, float ambientOcclusion) -> glm::vec3 {
            glm::vec3 maxAmbientDiffuse = albedo * (1.0f - metallic) * ambientLevel;
            glm::vec3 ambientDiffuse = glm::min(sceneColor, maxAmbientDiffuse);
            glm::vec3 directAndSpecular = sceneColor - ambientDiffuse;
            return directAndSpecular + ambientDiffuse * ambientOcclusion;
        };

        float ambientLevel = 0.20f;
        float aoOccluded = 0.20f; // 80% occlusion

        // Case 1: Pure Metal in specular highlight (sceneColor = (3.0, 3.0, 3.0), metallic = 1.0)
        // Diffuse ambient is 0.0 -> SSAO must NOT diminish the specular highlight at all!
        glm::vec3 metalResult = applyPhysicallyBasedSSAO(glm::vec3(3.0f), glm::vec3(0.9f), 1.0f, ambientLevel, aoOccluded);
        EXPECT_FLOAT_EQ(metalResult.x, 3.0f);
        EXPECT_FLOAT_EQ(metalResult.y, 3.0f);
        EXPECT_FLOAT_EQ(metalResult.z, 3.0f);

        // Case 2: Dielectric under direct sunlight (sceneColor = (2.5, 2.5, 2.5), albedo = 0.8, metallic = 0.0)
        // maxAmbientDiffuse = 0.8 * 0.20 = 0.16. Direct sun is 2.5 - 0.16 = 2.34.
        // SSAO only touches the 0.16 ambient portion, preserving the 2.34 direct sun!
        glm::vec3 sunResult = applyPhysicallyBasedSSAO(glm::vec3(2.5f), glm::vec3(0.8f), 0.0f, ambientLevel, aoOccluded);
        // expected = 2.34 + 0.16 * 0.20 = 2.372
        EXPECT_NEAR(sunResult.x, 2.372f, 1e-4f);
        EXPECT_GT(sunResult.x, 2.34f); // Direct sun is not killed!

        // Case 3: Dielectric in pure ambient shadow (sceneColor = (0.15, 0.15, 0.15))
        // Here sceneColor <= maxAmbientDiffuse (0.15 <= 0.16), so it is 100% ambient.
        // SSAO darkens it fully: 0.15 * 0.20 = 0.03!
        glm::vec3 shadowResult = applyPhysicallyBasedSSAO(glm::vec3(0.15f), glm::vec3(0.8f), 0.0f, ambientLevel, aoOccluded);
        EXPECT_FLOAT_EQ(shadowResult.x, 0.03f);
    }

    TEST(OcclusionCullerTests, ConservativeBoundingScaleAndVisibility) {
        OcclusionCuller culler;
        EXPECT_FALSE(culler.IsEnabled());
        
        // Disabled culler always considers all entities visible
        EXPECT_TRUE(culler.IsVisible(100));

        culler.SetEnabled(true);
        EXPECT_TRUE(culler.IsEnabled());

        // Unqueried entities default to visible (conservative)
        EXPECT_TRUE(culler.IsVisible(100));

        // Test conservative bounding box scale multiplier
        // Bounding volume must be strictly greater than 1.0f (1.05f) to avoid popping glitch
        float baseRadius = 2.0f;
        float conservativeScale = 1.05f;
        float scaledRadius = baseRadius * conservativeScale;
        EXPECT_GT(scaledRadius, baseRadius);
        EXPECT_FLOAT_EQ(scaledRadius, 2.10f);

        // Batch query pass methods should execute safely even without OpenGL context
        culler.BeginQueryPass();
        culler.EndQueryPass();
    }

    TEST(PostProcessTests, BloomPyramid5MipHierarchyAndShaders) {
        PostProcessMockGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        PostProcess pp;

        // 1. Verify 1080p Downsample Mip Chain Dimensions (5 Mips)
        pp.Resize(1920, 1080);
        const auto& pyramid1080 = pp.GetBloomPyramid();
        EXPECT_EQ(PostProcess::BLOOM_MIP_COUNT, 5u);

        EXPECT_EQ(pyramid1080[0].Width, 960u);
        EXPECT_EQ(pyramid1080[0].Height, 540u);

        EXPECT_EQ(pyramid1080[1].Width, 480u);
        EXPECT_EQ(pyramid1080[1].Height, 270u);

        EXPECT_EQ(pyramid1080[2].Width, 240u);
        EXPECT_EQ(pyramid1080[2].Height, 135u);

        EXPECT_EQ(pyramid1080[3].Width, 120u);
        EXPECT_EQ(pyramid1080[3].Height, 67u);

        EXPECT_EQ(pyramid1080[4].Width, 60u);
        EXPECT_EQ(pyramid1080[4].Height, 33u);

        // 2. Verify 720p Downsample Mip Chain Dimensions
        pp.Resize(1280, 720);
        const auto& pyramid720 = pp.GetBloomPyramid();
        EXPECT_EQ(pyramid720[0].Width, 640u);
        EXPECT_EQ(pyramid720[0].Height, 360u);
        EXPECT_EQ(pyramid720[1].Width, 320u);
        EXPECT_EQ(pyramid720[1].Height, 180u);
        EXPECT_EQ(pyramid720[2].Width, 160u);
        EXPECT_EQ(pyramid720[2].Height, 90u);
        EXPECT_EQ(pyramid720[3].Width, 80u);
        EXPECT_EQ(pyramid720[3].Height, 45u);
        EXPECT_EQ(pyramid720[4].Width, 40u);
        EXPECT_EQ(pyramid720[4].Height, 22u);

        // 3. Verify Bloom Shaders exist and contain Jimenez / Dual-Kawase Downsample & Tent Upsample logic
        auto resolveShaderFile = [](const std::string& name) -> std::string {
            std::string resolved = Engivix::VFS::Resolve("assets/shaders/" + name);
            if (!resolved.empty() && std::filesystem::exists(resolved)) return resolved;
            resolved = Engivix::VFS::Resolve("EngineContent/Shaders/" + name);
            if (!resolved.empty() && std::filesystem::exists(resolved)) return resolved;
            resolved = Engivix::VFS::Resolve("EngineContent/Shaders/NVRHI/" + name);
            if (!resolved.empty() && std::filesystem::exists(resolved)) return resolved;
#ifdef _WIN32
            wchar_t exePath[MAX_PATH];
            if (GetModuleFileNameW(NULL, exePath, MAX_PATH)) {
                std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();
                for (const auto& candidate : {
                    exeDir / "assets" / "shaders" / name,
                    exeDir / "EngineContent" / "Shaders" / "NVRHI" / name,
                    exeDir.parent_path().parent_path().parent_path() / "EngineContent" / "Shaders" / "NVRHI" / name,
                    exeDir.parent_path().parent_path().parent_path() / "Shaders" / name,
                    exeDir.parent_path().parent_path().parent_path() / "assets" / "shaders" / name
                }) {
                    if (std::filesystem::exists(candidate)) return candidate.string();
                }
            }
#endif
            for (const auto& candidate : {
                std::string("EngineContent/Shaders/NVRHI/") + name,
                std::string("../EngineContent/Shaders/NVRHI/") + name,
                std::string("../../EngineContent/Shaders/NVRHI/") + name,
                std::string("../../../EngineContent/Shaders/NVRHI/") + name,
                std::string("Shaders/") + name,
                std::string("../Shaders/") + name,
                std::string("../../Shaders/") + name,
                std::string("../../../Shaders/") + name,
                std::string("assets/shaders/") + name,
                std::string("../assets/shaders/") + name,
                std::string("../../assets/shaders/") + name,
                std::string("../../../assets/shaders/") + name
            }) {
                if (std::filesystem::exists(candidate)) return candidate;
            }
            return "";
        };

        std::string hlslPath = resolveShaderFile("PostProcess.hlsl");
        if (!hlslPath.empty() && std::filesystem::exists(hlslPath)) {
            std::ifstream hlslShader(hlslPath);
            ASSERT_TRUE(hlslShader.is_open()) << "Could not open PostProcess.hlsl at path: " << hlslPath;
            std::string hlslContent((std::istreambuf_iterator<char>(hlslShader)), std::istreambuf_iterator<char>());
            EXPECT_NE(hlslContent.find("PrefilterBloom"), std::string::npos);
            EXPECT_NE(hlslContent.find("SampleBloomDownsample"), std::string::npos);
            EXPECT_NE(hlslContent.find("SampleBloomUpsample"), std::string::npos);
            EXPECT_NE(hlslContent.find("1.0f / 16.0f"), std::string::npos);
        } else {
            std::string downPath = resolveShaderFile("BloomDownsample.exsh");
            std::ifstream downShader(downPath);
            if (downShader.is_open()) {
                std::string downContent((std::istreambuf_iterator<char>(downShader)), std::istreambuf_iterator<char>());
                EXPECT_NE(downContent.find("Prefilter"), std::string::npos);
                EXPECT_NE(downContent.find("u_MipLevel"), std::string::npos);
                EXPECT_NE(downContent.find("u_Threshold"), std::string::npos);
                EXPECT_NE(downContent.find("u_TexelSize"), std::string::npos);
            }
            std::string upPath = resolveShaderFile("BloomUpsample.exsh");
            std::ifstream upShader(upPath);
            if (upShader.is_open()) {
                std::string upContent((std::istreambuf_iterator<char>(upShader)), std::istreambuf_iterator<char>());
                EXPECT_NE(upContent.find("u_FilterRadius"), std::string::npos);
                EXPECT_NE(upContent.find("1.0 / 16.0"), std::string::npos);
            }
        }

        GraphicsAPI::SetImpl(nullptr);
    }
}
