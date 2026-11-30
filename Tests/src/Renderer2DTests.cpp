#include <gtest/gtest.h>
#include "Engivix/Core/VFS.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/Renderer2D.h"
#include <vector>
#include <filesystem>
#include <fstream>
#include <algorithm>

namespace Engivix {

    struct TestQuadInstance {
        glm::vec3 Position;
        glm::vec4 Color;
        glm::vec4 PackedData; // x = TexIndex, y = EffectType, z = BorderWidth, w = Rotation

        // UI Shader Effects
        glm::vec2 Dimensions;
        glm::vec4 CornerRadii;
        glm::vec4 BorderColor;
        float ShadowBlur;
        glm::vec2 ShadowOffset;
        glm::vec4 ShadowColor;
        glm::vec4 ClipRect;
        glm::vec4 ClipCornerRadii;
        glm::vec4 UVRect;
        glm::vec4 ColorEnd;
        glm::vec2 GradientParams;
    };

    class Renderer2DTestsGraphicsAPI : public IGraphicsAPI {
    public:
        std::vector<TestQuadInstance> UploadedInstances;

        void BufferSubData(uint32_t target, intptr_t offset, intptr_t size, const void* data) override {
            if (target == 0x8892 /* GL_ARRAY_BUFFER */ && data != nullptr) {
                size_t instanceCount = size / sizeof(TestQuadInstance);
                const TestQuadInstance* instances = static_cast<const TestQuadInstance*>(data);
                for (size_t i = 0; i < instanceCount; ++i) {
                    UploadedInstances.push_back(instances[i]);
                }
            }
        }

        // All other virtual functions as no-ops
        void GenVertexArrays(int32_t n, uint32_t* arrays) override {
            for (int i = 0; i < n; ++i) arrays[i] = i + 1;
        }
        void GenBuffers(int32_t n, uint32_t* buffers) override {
            for (int i = 0; i < n; ++i) buffers[i] = i + 1;
        }
        void DeleteVertexArrays(int32_t, const uint32_t*) override {}
        void DeleteBuffers(int32_t, const uint32_t*) override {}
        void CreateTextures(uint32_t, int32_t n, uint32_t* textures) override {
            static uint32_t s_NextId = 10;
            if (textures) {
                for (int i = 0; i < n; ++i) textures[i] = ++s_NextId;
            }
        }
        void CreateFramebuffers(int32_t, uint32_t*) override {}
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
        uint32_t CheckFramebufferStatus(uint32_t) override { return 0x8CD5; } // GL_FRAMEBUFFER_COMPLETE
        void Clear(uint32_t) override {}
        void ClearColor(float, float, float, float) override {}
        void ClearBufferiv(uint32_t, int32_t, const int32_t*) override {}
        void PushDebugGroup(uint32_t, uint32_t, int32_t, const char*) override {}
        void PopDebugGroup() override {}
        void ColorMaski(uint32_t, uint8_t, uint8_t, uint8_t, uint8_t) override {}
        void CompileShader(uint32_t) override {}
        uint32_t CreateProgram() override { return 1; }
        uint32_t CreateShader(uint32_t) override { return 1; }
        void CullFace(uint32_t) override {}
        void PolygonMode(uint32_t, uint32_t) override {}
        void LineWidth(float) override {}
        void DeleteProgram(uint32_t) override {}
        void DeleteShader(uint32_t) override {}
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
        void GenTextures(int32_t, uint32_t*) override {}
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
        void GetProgramiv(uint32_t, uint32_t, int32_t* params) override {
            *params = 1; // GL_TRUE
        }
        void GetShaderInfoLog(uint32_t, int32_t, int32_t*, char*) override {}
        void GetShaderiv(uint32_t, uint32_t, int32_t* params) override {
            *params = 1; // GL_TRUE
        }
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

    TEST(Renderer2DTests, ZSortingAscendingAndStable) {
        Renderer2DTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::filesystem::path tempDir = "./test_renderer2d_sorting_temp";
        struct RAII_Cleanup {
            std::filesystem::path dir;
            ~RAII_Cleanup() {
                Renderer2D::Shutdown();
                GraphicsAPI::SetImpl(nullptr);
                VFS::Unmount("assets");
                std::filesystem::remove_all(dir);
            }
        } cleanup{ tempDir };

        VFS::Init();
        std::filesystem::create_directories(tempDir / "shaders");
        {
            std::ofstream f(tempDir / "shaders/Renderer2D.exsh");
            f << "#type vertex\n"
              << "void main() {}\n"
              << "#type fragment\n"
              << "void main() {}\n";
        }
        VFS::Mount("assets", std::filesystem::absolute(tempDir).string());

        Renderer2D::Init();
        Renderer2D::ResetStats();

        Renderer2D::BeginScene(glm::mat4(1.0f));

        // Submit quads in a mixed Z order:
        // We will assign a unique red color value representing the submission sequence
        // Red = 1.0f (Z = 5.0) -> first submitted
        // Red = 2.0f (Z = 1.0) -> second submitted
        // Red = 3.0f (Z = 3.0) -> third submitted
        // Red = 4.0f (Z = 1.0) -> fourth submitted (shares same Z as second)
        // Red = 5.0f (Z = -2.0) -> fifth submitted
        
        Renderer2D::DrawQuad({ 0.0f, 0.0f, 5.0f }, { 1.0f, 1.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
        Renderer2D::DrawQuad({ 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f }, { 2.0f, 0.0f, 0.0f, 1.0f });
        Renderer2D::DrawQuad({ 0.0f, 0.0f, 3.0f }, { 1.0f, 1.0f }, { 3.0f, 0.0f, 0.0f, 1.0f });
        Renderer2D::DrawQuad({ 0.0f, 0.0f, 1.0f }, { 1.0f, 1.0f }, { 4.0f, 0.0f, 0.0f, 1.0f });
        Renderer2D::DrawQuad({ 0.0f, 0.0f, -2.0f }, { 1.0f, 1.0f }, { 5.0f, 0.0f, 0.0f, 1.0f });

        Renderer2D::EndScene();

        // 5 quads = 5 instances should have been uploaded
        ASSERT_EQ(mockAPI.UploadedInstances.size(), 5);

        // Let's extract the order of quads by getting the Red color component of each instance
        std::vector<float> sortedRedValues;
        for (size_t i = 0; i < 5; ++i) {
            sortedRedValues.push_back(mockAPI.UploadedInstances[i].Color.r);
        }

        // Expected sorted order based on Z (ascending):
        // 1. Z = -2.0 -> Red = 5.0f
        // 2. Z = 1.0  -> Red = 2.0f (first of Z = 1.0 due to stable_sort)
        // 3. Z = 1.0  -> Red = 4.0f (second of Z = 1.0 due to stable_sort)
        // 4. Z = 3.0  -> Red = 3.0f
        // 5. Z = 5.0  -> Red = 1.0f

        std::vector<float> expectedRedValues = { 5.0f, 2.0f, 4.0f, 3.0f, 1.0f };
        EXPECT_EQ(sortedRedValues, expectedRedValues);
    }

    TEST(Renderer2DTests, TexturedUIQuadPreservesRotation) {
        Renderer2DTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::filesystem::path tempDir = "./test_renderer2d_rotation_temp";
        struct RAII_Cleanup {
            std::filesystem::path dir;
            ~RAII_Cleanup() {
                Renderer2D::Shutdown();
                GraphicsAPI::SetImpl(nullptr);
                VFS::Unmount("assets");
                std::filesystem::remove_all(dir);
            }
        } cleanup{ tempDir };

        VFS::Init();
        std::filesystem::create_directories(tempDir / "shaders");
        {
            std::ofstream f(tempDir / "shaders/Renderer2D.exsh");
            f << "#type vertex\n"
              << "void main() {}\n"
              << "#type fragment\n"
              << "void main() {}\n";
        }
        VFS::Mount("assets", std::filesystem::absolute(tempDir).string());

        Renderer2D::Init();
        Renderer2D::ResetStats();

        Renderer2D::BeginScene(glm::mat4(1.0f));

        // 1. DrawUIQuad with raw textureID
        Renderer2D::UIQuadParams paramsRaw;
        paramsRaw.Rotation = 0.785398f; // ~45 deg
        Renderer2D::DrawUIQuad({ 10.0f, 20.0f, 0.0f }, { 100.0f, 100.0f }, 42u, { 1.0f, 1.0f, 1.0f, 1.0f }, paramsRaw);

        // 2. DrawUIQuad with Ref<Texture2D>
        Renderer2D::UIQuadParams paramsRef;
        paramsRef.Rotation = 1.570796f; // ~90 deg
        Ref<Texture2D> testTex = CreateRef<Texture2D>(64, 64);
        Renderer2D::DrawUIQuad({ 30.0f, 40.0f, 0.0f }, { 50.0f, 50.0f }, testTex, { 0.5f, 0.5f, 0.5f, 1.0f }, paramsRef);

        // 3. DrawUIQuad 2D overload with raw textureID
        Renderer2D::UIQuadParams params2D;
        params2D.Rotation = 2.356194f; // ~135 deg
        Renderer2D::DrawUIQuad({ 50.0f, 60.0f }, { 80.0f, 80.0f }, 99u, { 1.0f, 0.0f, 0.0f, 1.0f }, params2D);

        Renderer2D::EndScene();

        ASSERT_EQ(mockAPI.UploadedInstances.size(), 3);
        EXPECT_NEAR(mockAPI.UploadedInstances[0].PackedData.w, 0.785398f, 1e-4f);
        EXPECT_NEAR(mockAPI.UploadedInstances[1].PackedData.w, 1.570796f, 1e-4f);
        EXPECT_NEAR(mockAPI.UploadedInstances[2].PackedData.w, 2.356194f, 1e-4f);
    }

}
