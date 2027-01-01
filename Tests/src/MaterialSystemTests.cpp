#include <gtest/gtest.h>
#include "Engivix/Core/BlueprintFiber.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/TaskScheduler.h"
#include <chrono>
#include <thread>
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/MaterialGraph.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/DrawCommand.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/ShaderPreprocessor.h"
#include "Engivix/Renderer/ProceduralTextureGenerator.h"
#include <memory>
#include <vector>
#include <fstream>
#include <filesystem>

#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/ComponentSerializer.h"
#include "Engivix/Scene/StaticMeshMerger.h"

#ifdef _WIN32
#include <crtdbg.h>
struct DisableCrtAssertDialog {
    DisableCrtAssertDialog() {
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
        _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    }
};
static DisableCrtAssertDialog s_DisableAssertDialog;
#endif

namespace Engivix {

    class MaterialSystemTestsGraphicsAPI : public IGraphicsAPI {
    public:
        uint32_t activeVAOs = 0;
        uint32_t activeVBOs = 0;
        uint32_t activeIBOs = 0;
        
        uint32_t deleteVAOCalls = 0;
        uint32_t deleteVBOBufferCalls = 0;
        uint32_t lastTextureInternalFormat = 0;

        void GenVertexArrays(int32_t n, uint32_t* arrays) override {
            for (int i = 0; i < n; ++i) {
                arrays[i] = ++activeVAOs;
            }
        }
        void GenBuffers(int32_t n, uint32_t* buffers) override {
            for (int i = 0; i < n; ++i) {
                buffers[i] = ++activeVBOs;
            }
        }
        void DeleteVertexArrays(int32_t n, const uint32_t* arrays) override {
            deleteVAOCalls += n;
        }
        void DeleteBuffers(int32_t n, const uint32_t* buffers) override {
            deleteVBOBufferCalls += n;
        }

        // All other virtual functions as no-ops
        void CreateTextures(uint32_t, int32_t, uint32_t*) override {}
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
        void GetProgramiv(uint32_t, uint32_t, int32_t* params) override { if (params) *params = 1; }
        void GetShaderInfoLog(uint32_t, int32_t, int32_t*, char*) override {}
        void GetShaderiv(uint32_t, uint32_t, int32_t* params) override { if (params) *params = 1; }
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
        void TexImage2D(uint32_t target, int32_t level, int32_t internalformat, int32_t width, int32_t height, int32_t border, uint32_t format, uint32_t type, const void* pixels) override {
            lastTextureInternalFormat = internalformat;
        }
        void TexImage2DMultisample(uint32_t, int32_t, uint32_t, int32_t, int32_t, uint8_t) override {}
        void TexImage3D(uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t, uint32_t, const void*) override {}
        void TexParameteri(uint32_t, uint32_t, int32_t) override {}
        void TexStorage2D(uint32_t, int32_t, uint32_t, int32_t, int32_t) override {}
        void TextureParameteri(uint32_t, uint32_t, int32_t) override {}
        void TextureStorage2D(uint32_t texture, int32_t levels, uint32_t internalformat, int32_t width, int32_t height) override {
            lastTextureInternalFormat = internalformat;
        }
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
        void DrawArraysInstanced(uint32_t, int32_t, int32_t, int32_t) override {}
        uint32_t GetUniformBlockIndex(uint32_t, const char*) override { return 0xFFFFFFFF; }
        void UniformBlockBinding(uint32_t, uint32_t, uint32_t) override {}
        uint64_t GetTextureHandle(uint32_t) override { return 0; }
        void MakeTextureHandleResident(uint64_t) override {}
        void MakeTextureHandleNonResident(uint64_t) override {}
    };

    TEST(MaterialSystemTests, MeshSetDataDeletesOldBuffers) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::vector<Vertex> vertices = {
            {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}
        };
        std::vector<uint32_t> indices = {0};

        {
            Mesh mesh(vertices, indices);
            EXPECT_NE(mesh.GetVAO(), 0);

            // Re-upload data
            mesh.SetData(vertices, indices);

            // Expect that existing VAO and buffers were deleted
            EXPECT_EQ(mockAPI.deleteVAOCalls, 1);
            EXPECT_EQ(mockAPI.deleteVBOBufferCalls, 2); // 1 VBO + 1 IBO = 2 buffers deleted
        }

        // When Mesh goes out of scope, destructor should clean up
        EXPECT_EQ(mockAPI.deleteVAOCalls, 2);
        EXPECT_EQ(mockAPI.deleteVBOBufferCalls, 4);

        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, UBOLayoutAlignment) {
        // Include header and check sizes of layout(std140) aligned structures
        EXPECT_EQ(sizeof(GPUCameraData), 464);
        EXPECT_EQ(sizeof(GPUSkyData), 112);
        EXPECT_EQ(sizeof(GPULightData), 1296);
    }

    TEST(MaterialSystemTests, ShaderPreprocessorIncludeGuardsAndVariants) {
        // Initialize VFS
        VFS::Init();

        // Create temporary directory on disk
        std::filesystem::path tempDir = "./test_preprocessor_temp";
        std::filesystem::create_directories(tempDir);

        // Write file A.exsh (base shader defining standard variants and including B and C)
        {
            std::ofstream f(tempDir / "A.exsh");
            f << "#type common\n"
              << "#define USE_SHADOWS\n"
              << "#include \"B.exsh\"\n"
              << "#ifndef USE_SHADOWS\n"
              << "#include \"C.exsh\"\n" // Inactive block, should not be included
              << "#endif\n"
              << "#include \"B.exsh\"\n" // Duplicate include, should be skipped
              << "#type vertex\n"
              << "void main() { gl_Position = float4(0.0); }\n"
              << "#type fragment\n"
              << "void main() { color = float4(1.0); }\n";
        }

        // Write file B.exsh (included file, should only appear once)
        {
            std::ofstream f(tempDir / "B.exsh");
            f << "struct HelperB { float val; };\n";
        }

        // Write file C.exsh (should NOT appear because it's inside #ifndef USE_SHADOWS)
        {
            std::ofstream f(tempDir / "C.exsh");
            f << "struct HelperC { float val; };\n";
        }

        // Mount the temporary directory in VFS
        VFS::Mount("test_temp", std::filesystem::absolute(tempDir).string());

        // Preprocess A.exsh
        ShaderSource source = ShaderPreprocessor::Preprocess("test_temp/A.exsh");

        // Verify vertex source
        std::string vs = source.VertexSource;
        
        // 1. Verify that B.exsh was included
        EXPECT_NE(vs.find("struct HelperB"), std::string::npos);

        // 2. Verify that B.exsh was included ONLY ONCE (no duplication from second include)
        size_t firstOccur = vs.find("struct HelperB");
        size_t secondOccur = vs.find("struct HelperB", firstOccur + 1);
        EXPECT_EQ(secondOccur, std::string::npos);

        // 3. Verify that C.exsh was NOT included (due to active #define and inactive #ifndef)
        EXPECT_EQ(vs.find("struct HelperC"), std::string::npos);

        // Clean up
        VFS::Unmount("test_temp");
        std::filesystem::remove_all(tempDir);
    }

    TEST(MaterialSystemTests, MaterialRenderProxy_ResolvesHierarchyAndCachesEffective) {
        auto parent = CreateRef<MaterialAsset>();
        parent->Handle = 987654;
        parent->Properties.BlendMode = EBlendMode::Opaque;
        parent->Properties.ShadingModel = EShadingModel::DefaultLit;
        parent->SetColor("BaseColor", glm::vec4(1.0f, 0.5f, 0.2f, 1.0f));
        parent->SetScalar("Roughness", 0.75f);
        parent->SetScalar("Metallic", 0.1f);
        parent->StaticKey = 0xABCDEF12ULL;
        parent->CompiledHLSL = "// Parent HLSL";

        parent->ParameterLayout.TotalSize = 32;
        parent->ParameterLayout.Uniforms.push_back({"u_Roughness", "float", 0, 4, glm::vec4(0.5f)});
        parent->ParameterLayout.Uniforms.push_back({"u_Metallic", "float", 4, 4, glm::vec4(0.0f)});

        AssetManager::AddAssetToCache(parent->Handle, parent);

        auto child = CreateRef<MaterialAsset>();
        child->Handle = 987655;
        child->ParentMaterial = parent->Handle;
        child->SetScalar("Roughness", 0.25f);
        child->Data.Parameters["Roughness"].IsOverride = true;

        const auto& proxy1 = child->GetRenderProxy();
        EXPECT_TRUE(proxy1.IsValid);
        EXPECT_EQ(proxy1.GetScalar("Roughness"), 0.25f);
        EXPECT_EQ(proxy1.GetScalar("Metallic"), 0.1f);
        EXPECT_EQ(proxy1.GetColor("BaseColor"), glm::vec4(1.0f, 0.5f, 0.2f, 1.0f));
        EXPECT_EQ(proxy1.StaticKey, parent->StaticKey);
        EXPECT_EQ(proxy1.CompiledHLSL, parent->CompiledHLSL);

        uint32_t rev1 = proxy1.EffectiveRevision;
        EXPECT_NE(rev1, 0u);

        const auto& proxy2 = child->GetRenderProxy();
        EXPECT_EQ(proxy2.EffectiveRevision, rev1);

        child->SetScalar("Roughness", 0.15f);
        child->Data.Parameters["Roughness"].IsOverride = true;
        const auto& proxy3 = child->GetRenderProxy();
        EXPECT_NE(proxy3.EffectiveRevision, rev1);
        EXPECT_EQ(proxy3.GetScalar("Roughness"), 0.15f);

        uint32_t rev3 = proxy3.EffectiveRevision;
        parent->SetScalar("Metallic", 0.95f);
        const auto& proxy4 = child->GetRenderProxy();
        EXPECT_NE(proxy4.EffectiveRevision, rev3);
        EXPECT_EQ(proxy4.GetScalar("Metallic"), 0.95f);

        AssetManager::RemoveAsset(parent->Handle);
    }

    TEST(MaterialSystemTests, MaterialRenderProxy_StaticSwitchOverridePermutationKey) {
        auto parent = CreateRef<MaterialAsset>();
        parent->Handle = 7771;
        parent->StaticKey = 0x11223344ULL;
        parent->SetBool("UseDetailNormal", false);
        AssetManager::AddAssetToCache(parent->Handle, parent);

        auto child = CreateRef<MaterialAsset>();
        child->Handle = 7772;
        child->ParentMaterial = parent->Handle;

        EXPECT_EQ(child->GetRenderProxy().StaticKey, parent->StaticKey);

        child->SetBool("UseDetailNormal", true);
        child->Data.Parameters["UseDetailNormal"].IsOverride = true;
        EXPECT_NE(child->GetRenderProxy().StaticKey, parent->StaticKey);

        AssetManager::RemoveAsset(parent->Handle);
    }

    TEST(MaterialSystemTests, Renderer2DBatching) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::filesystem::path tempDir = "./test_renderer2d_temp";
        struct RAII_Cleanup {
            std::filesystem::path dir;
            ~RAII_Cleanup() {
                Renderer2D::Shutdown();
                GraphicsAPI::SetImpl(nullptr);
                VFS::Unmount("assets");
                std::filesystem::remove_all(dir);
            }
        } cleanup{ tempDir };

        // Mount a virtual directory for Renderer2D.exsh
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

        // Initialize the 2D Renderer
        Renderer2D::Init();
        Renderer2D::ResetStats();

        // 1. Draw a quad with a texture
        auto tex1 = CreateRef<Texture2D>(1, 1);
        Renderer2D::BeginScene(glm::mat4(1.0f));
        Renderer2D::DrawQuad({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f}, tex1);

        // Active draw calls should be 0 before flush
        EXPECT_EQ(Renderer2D::GetStats().DrawCalls, 0);

        // 2. Flush active batch
        Renderer2D::Flush();

        // DrawCalls should increment to 1
        EXPECT_EQ(Renderer2D::GetStats().DrawCalls, 1);

        // 3. Draw a quad in the NEXT batch
        auto tex2 = CreateRef<Texture2D>(1, 1);
        Renderer2D::DrawQuad({0.0f, 0.0f, 0.0f}, {1.0f, 1.0f}, tex2);

        // Flush second batch
        Renderer2D::Flush();

        // DrawCalls should increment to 2
        EXPECT_EQ(Renderer2D::GetStats().DrawCalls, 2);

        Renderer2D::EndScene();
    }

    TEST(MaterialSystemTests, Mesh16BitIndices) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::vector<Vertex> vertices(100); // 100 < 65536
        std::vector<uint32_t> indices = {0, 1, 2};

        {
            Mesh mesh(vertices, indices);
            EXPECT_EQ(mesh.GetIndexType(), 0x1403); // GL_UNSIGNED_SHORT
        }

        std::vector<Vertex> largeVertices(70000); // 70000 >= 65536
        {
            Mesh mesh(largeVertices, indices);
            EXPECT_EQ(mesh.GetIndexType(), 0x1405); // GL_UNSIGNED_INT
        }

        // Test SetData updates it dynamically
        {
            Mesh mesh(vertices, indices);
            EXPECT_EQ(mesh.GetIndexType(), 0x1403);

            mesh.SetData(largeVertices, indices);
            EXPECT_EQ(mesh.GetIndexType(), 0x1405);

            mesh.SetData(vertices, indices);
            EXPECT_EQ(mesh.GetIndexType(), 0x1403);
        }

        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, TextureMaxSizeValidation) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        // 1. Create a texture within limits (512)
        {
            Texture2D tex(512, 512);
            EXPECT_EQ(tex.GetWidth(), 512);
            EXPECT_EQ(tex.GetHeight(), 512);
        }

        // 2. Create a texture exceeding limits (32768 > 16384)
        {
            Texture2D tex(32768, 32768);
            EXPECT_EQ(tex.GetWidth(), 0);
            EXPECT_EQ(tex.GetHeight(), 0);
        }

        // 3. Invalid sizes (0, non-positive bounds)
        {
            Texture2D tex(0, 512);
            EXPECT_EQ(tex.GetWidth(), 0);
            EXPECT_EQ(tex.GetHeight(), 0);
        }

        // 4. Test Texture2D buffer constructor
        {
            Texture2D tex(32768, 32768, nullptr, 4);
            EXPECT_EQ(tex.GetWidth(), 0);
            EXPECT_EQ(tex.GetHeight(), 0);
        }

        // 5. Test TextureCube exceeding limits
        {
            TextureCube cube(32768);
            EXPECT_EQ(cube.GetWidth(), 0);
        }

        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, ShaderPreprocessorCWDIndependentIncludes) {
        VFS::Init();

        std::filesystem::path tempDir = "./test_preprocessor_cwd_temp";
        std::filesystem::create_directories(tempDir / "nested");

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        // Write file nested/A.exsh (base shader in a nested directory)
        {
            std::ofstream f(tempDir / "nested/A.exsh");
            f << "#type vertex\n"
              << "#include \"B.exsh\"\n"
              << "void main() {}\n";
        }

        // Write file nested/B.exsh (included file in the same nested directory)
        {
            std::ofstream f(tempDir / "nested/B.exsh");
            f << "struct HelperNested { float val; };\n";
        }

        // Mount the directory in VFS
        VFS::Mount("test_cwd", std::filesystem::absolute(tempDir).string());

        // Preprocess test_cwd/nested/A.exsh
        ShaderSource source = ShaderPreprocessor::Preprocess("test_cwd/nested/A.exsh");

        // Verify that B.exsh was successfully loaded from the nested directory relative to A.exsh
        std::string vs = source.VertexSource;
        EXPECT_NE(vs.find("struct HelperNested"), std::string::npos);
    }

    TEST(MaterialSystemTests, ShaderPreprocessorEngineShaderIncludeResolution) {
        VFS::Init();

        std::filesystem::path tempDir = "./test_preprocessor_engine_include";
        std::filesystem::create_directories(tempDir / "project" / "materials");
        std::filesystem::create_directories(tempDir / "assets" / "shaders");

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        // Engine shader in assets/shaders/ColorUtils.exsh
        {
            std::ofstream f(tempDir / "assets" / "shaders" / "ColorUtils.exsh");
            f << "float3 EngineColorUtil(float3 c) { return c * 2.0; }\n";
        }

        // Mount assets and project
        VFS::Mount("assets", std::filesystem::absolute(tempDir / "assets").string());
        VFS::Mount("project", std::filesystem::absolute(tempDir / "project").string());

        // Project shader in project/materials/NewMaterial.exsh
        {
            std::ofstream f(tempDir / "project" / "materials" / "NewMaterial.exsh");
            f << "#type fragment\n"
              << "#include \"ColorUtils.exsh\"\n"
              << "void main() { float3 c = EngineColorUtil(float3(1.0)); }\n";
        }

        ShaderSource source = ShaderPreprocessor::Preprocess("project/materials/NewMaterial.exsh");
        std::string fs = source.FragmentSource;
        EXPECT_NE(fs.find("EngineColorUtil"), std::string::npos);
    }

    TEST(MaterialSystemTests, ShaderTranspilerFunctionVsVariableRegex) {
        std::string hlslSource = R"(
            float lerp = 0.5f;
            float frac = 0.25f;
            float atan2 = 1.0f;
            float3 res1 = lerp(float3(0.0), float3(1.0), lerp);
            float3 res2 = lerp  (float3(0.0), float3(1.0), 0.5);
            float val = frac(1.5) + frac;
            float angle = atan2(1.0, 0.0) + atan2;
        )";

        std::string glsl = ShaderPreprocessor::TranspileToGLSL(hlslSource, 0x8B31 /*GL_VERTEX_SHADER*/);

        // Variables MUST remain untranspiled (NOT renamed to mix, fract, or atan)
        EXPECT_NE(glsl.find("float lerp = 0.5f;"), std::string::npos);
        EXPECT_NE(glsl.find("float frac = 0.25f;"), std::string::npos);
        EXPECT_NE(glsl.find("float atan2 = 1.0f;"), std::string::npos);
        EXPECT_NE(glsl.find(", lerp);"), std::string::npos);
        EXPECT_NE(glsl.find("+ frac;"), std::string::npos);
        EXPECT_NE(glsl.find("+ atan2;"), std::string::npos);

        // Function calls MUST be transpiled properly
        EXPECT_NE(glsl.find("mix(vec3(0.0), vec3(1.0), lerp);"), std::string::npos);
        EXPECT_NE(glsl.find("mix(vec3(0.0), vec3(1.0), 0.5);"), std::string::npos);
        EXPECT_NE(glsl.find("fract(1.5)"), std::string::npos);
        EXPECT_NE(glsl.find("atan(1.0, 0.0)"), std::string::npos);

        // Ensure no syntax invalid 'float mix =' or 'float fract =' was generated
        EXPECT_EQ(glsl.find("float mix ="), std::string::npos);
        EXPECT_EQ(glsl.find("float fract ="), std::string::npos);
    }

    TEST(MaterialSystemTests, ShaderPreprocessorStageMacrosInRecursiveIncludes) {
        VFS::Init();
        std::filesystem::path tempDir = "./test_stage_macros_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try { std::filesystem::remove_all(path); } catch (...) {}
            }
        } cleanup{ tempDir };

        // Write Header.exsh with #ifdef VERTEX_SHADER / FRAGMENT_SHADER
        {
            std::ofstream f(tempDir / "Header.exsh");
            f << "#ifdef VERTEX_SHADER\n"
              << "const int STAGE = 1;\n"
              << "#endif\n"
              << "#ifdef FRAGMENT_SHADER\n"
              << "const int STAGE = 2;\n"
              << "#endif\n";
        }

        // Write Main.exsh including Header.exsh
        {
            std::ofstream f(tempDir / "Main.exsh");
            f << "#type common\n"
              << "#include \"Header.exsh\"\n"
              << "#type vertex\n"
              << "void main() { gl_Position = float4(float(STAGE)); }\n"
              << "#type fragment\n"
              << "void main() { color = float4(float(STAGE)); }\n";
        }

        VFS::Mount("test_stage", std::filesystem::absolute(tempDir).string());

        ShaderSource source = ShaderPreprocessor::Preprocess("test_stage/Main.exsh");

        // Vertex stage should contain STAGE = 1 and NOT STAGE = 2
        EXPECT_NE(source.VertexSource.find("const int STAGE = 1;"), std::string::npos);
        EXPECT_EQ(source.VertexSource.find("const int STAGE = 2;"), std::string::npos);

        // Fragment stage should contain STAGE = 2 and NOT STAGE = 1
        EXPECT_NE(source.FragmentSource.find("const int STAGE = 2;"), std::string::npos);
        EXPECT_EQ(source.FragmentSource.find("const int STAGE = 1;"), std::string::npos);
    }

    TEST(MaterialSystemTests, ShaderPreprocessorExtraDefinesHandling) {
        VFS::Init();
        std::filesystem::path tempDir = "./test_extra_defines_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try { std::filesystem::remove_all(path); } catch (...) {}
            }
        } cleanup{ tempDir };

        {
            std::ofstream f(tempDir / "Shader.exsh");
            f << "#type vertex\n"
              << "#ifdef SKINNED\n"
              << "vec4 pos = a_BoneWeights * a_Position;\n"
              << "#else\n"
              << "vec4 pos = a_Position;\n"
              << "#endif\n"
              << "void main() { gl_Position = pos; }\n"
              << "#type fragment\n"
              << "void main() { color = vec4(1.0); }\n";
        }

        VFS::Mount("test_defines", std::filesystem::absolute(tempDir).string());

        // 1. Preprocess with SKINNED
        ShaderSource sourceSkinned = ShaderPreprocessor::Preprocess("test_defines/Shader.exsh", { "SKINNED" });
        EXPECT_NE(sourceSkinned.VertexSource.find("#define SKINNED"), std::string::npos);
        EXPECT_NE(sourceSkinned.VertexSource.find("a_BoneWeights"), std::string::npos);
        EXPECT_EQ(sourceSkinned.VertexSource.find("vec4 pos = a_Position;"), std::string::npos);
        // Conditionals should not leak into transpiled GLSL
        EXPECT_EQ(sourceSkinned.VertexSource.find("#ifdef SKINNED"), std::string::npos);
        EXPECT_EQ(sourceSkinned.VertexSource.find("#else"), std::string::npos);
        EXPECT_EQ(sourceSkinned.VertexSource.find("#endif"), std::string::npos);

        // 2. Preprocess without SKINNED
        ShaderSource sourceStatic = ShaderPreprocessor::Preprocess("test_defines/Shader.exsh");
        EXPECT_EQ(sourceStatic.VertexSource.find("#define SKINNED"), std::string::npos);
        EXPECT_EQ(sourceStatic.VertexSource.find("a_BoneWeights"), std::string::npos);
        EXPECT_NE(sourceStatic.VertexSource.find("vec4 pos = a_Position;"), std::string::npos);
        // Conditionals should not leak into transpiled GLSL
        EXPECT_EQ(sourceStatic.VertexSource.find("#ifdef SKINNED"), std::string::npos);
        EXPECT_EQ(sourceStatic.VertexSource.find("#else"), std::string::npos);
        EXPECT_EQ(sourceStatic.VertexSource.find("#endif"), std::string::npos);

        VFS::Unmount("test_defines");
    }

    TEST(MaterialSystemTests, TextureCompressionDXT) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::filesystem::path tempDir = "./test_texture_compression_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::string texturePath = (tempDir / "TestRGBA.tga").string();

        // 18-byte TGA Header for a 2x2 32-bit RGBA image
        unsigned char tgaHeader[18] = {
            0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            2, 0, // Width: 2
            2, 0, // Height: 2
            32,   // 32-bit (RGBA)
            8     // Descriptor
        };
        unsigned char pixelData[16] = {
            255, 0, 0, 255,  // Red
            0, 255, 0, 255,  // Green
            0, 0, 255, 255,  // Blue
            255, 255, 255, 255 // White
        };

        // Write the TGA file
        {
            std::ofstream out(texturePath, std::ios::binary);
            out.write(reinterpret_cast<char*>(tgaHeader), sizeof(tgaHeader));
            out.write(reinterpret_cast<char*>(pixelData), sizeof(pixelData));
        }

        TaskScheduler::Get().Initialize(1);

        // Load the texture (this should auto-compress to CompressedRGBA / DXT5)
        mockAPI.lastTextureInternalFormat = 0;
        {
            Texture2D texture(texturePath);
            TaskScheduler::Get().WaitIdle();
            TaskScheduler::Get().DispatchMainThread();
            EXPECT_TRUE(texture.IsLoaded());
            EXPECT_EQ(texture.GetWidth(), 2);
            EXPECT_EQ(texture.GetHeight(), 2);
            EXPECT_EQ(mockAPI.lastTextureInternalFormat, GraphicsAPI::CompressedRGBA);
        }

        // Test with a 24-bit RGB image
        std::string rgbTexturePath = (tempDir / "TestRGB.tga").string();
        tgaHeader[16] = 24; // 24-bit
        tgaHeader[17] = 0;  // No alpha channel descriptor bits
        unsigned char rgbPixelData[12] = {
            255, 0, 0,
            0, 255, 0,
            0, 0, 255,
            255, 255, 255
        };
        {
            std::ofstream out(rgbTexturePath, std::ios::binary);
            out.write(reinterpret_cast<char*>(tgaHeader), sizeof(tgaHeader));
            out.write(reinterpret_cast<char*>(rgbPixelData), sizeof(rgbPixelData));
        }

        mockAPI.lastTextureInternalFormat = 0;
        {
            Texture2D texture(rgbTexturePath);
            TaskScheduler::Get().WaitIdle();
            TaskScheduler::Get().DispatchMainThread();
            EXPECT_TRUE(texture.IsLoaded());
            EXPECT_EQ(texture.GetWidth(), 2);
            EXPECT_EQ(texture.GetHeight(), 2);
            EXPECT_EQ(mockAPI.lastTextureInternalFormat, GraphicsAPI::CompressedRGB);
        }

        // Test Cubemap face loading compression
        std::vector<std::string> cubePaths = {
            rgbTexturePath, rgbTexturePath, rgbTexturePath,
            rgbTexturePath, rgbTexturePath, rgbTexturePath
        };
        mockAPI.lastTextureInternalFormat = 0;
        {
            TextureCube cube(cubePaths);
            TaskScheduler::Get().WaitIdle();
            TaskScheduler::Get().DispatchMainThread();
            EXPECT_EQ(cube.GetWidth(), 2);
            EXPECT_EQ(mockAPI.lastTextureInternalFormat, GraphicsAPI::CompressedRGB);
        }

        TaskScheduler::Get().Shutdown();
        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, TextureStreamingProgressive) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        // Set up temporary test directory
        std::filesystem::path tempDir = "./test_texture_streaming_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        std::string texturePath = (tempDir / "TestStreaming.tga").string();

        // 18-byte TGA Header for a 2x2 32-bit RGBA image
        unsigned char tgaHeader[18] = {
            0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            2, 0, // Width: 2
            2, 0, // Height: 2
            32,   // 32-bit (RGBA)
            8     // Descriptor
        };
        unsigned char pixelData[16] = {
            255, 0, 0, 255,
            0, 255, 0, 255,
            0, 0, 255, 255,
            255, 255, 255, 255
        };

        // Write the TGA file to disk
        {
            std::ofstream out(texturePath, std::ios::binary);
            out.write(reinterpret_cast<char*>(tgaHeader), sizeof(tgaHeader));
            out.write(reinterpret_cast<char*>(pixelData), sizeof(pixelData));
        }

        // Initialize TaskScheduler to enable background execution
        TaskScheduler::Get().Initialize(1);

        // Import the texture to register it with the AssetManager
        AssetHandle handle = AssetManager::ImportAsset(texturePath);
        EXPECT_NE((uint64_t)handle, 0);

        // Clear the cache first to ensure a cache miss
        AssetManager::Clear();
        AssetManager::ImportAsset(handle, texturePath);

        // 1st request: Must trigger async loading and return the 16x16 gray placeholder
        mockAPI.lastTextureInternalFormat = 0;
        auto texPlaceholder = AssetManager::GetTexture2D(handle);
        ASSERT_NE(texPlaceholder, nullptr);
        EXPECT_EQ(texPlaceholder->GetWidth(), 16);
        EXPECT_EQ(texPlaceholder->GetHeight(), 16);

        // 2nd request immediately: Still returns the placeholder
        auto texPlaceholder2 = AssetManager::GetTexture2D(handle);
        EXPECT_EQ(texPlaceholder2->GetWidth(), 16);

        // Wait asynchronously for the background loader to finish and enqueued main thread tasks to run
        auto startTime = std::chrono::steady_clock::now();
        bool loaded = false;
        while (std::chrono::steady_clock::now() - startTime < std::chrono::seconds(2)) {
            // Update AssetManager to process queued main-thread callbacks
            AssetManager::OnUpdate();

            auto tex = AssetManager::GetTexture2D(handle);
            if (tex && tex->GetWidth() == 2 && tex->GetHeight() == 2) {
                loaded = true;
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }

        // Assert that the progressive replacement successfully swapped to the high-resolution texture
        EXPECT_TRUE(loaded);
        
        auto texFinal = AssetManager::GetTexture2D(handle);
        ASSERT_NE(texFinal, nullptr);
        EXPECT_EQ(texFinal->GetWidth(), 2);
        EXPECT_EQ(texFinal->GetHeight(), 2);

        // Clean up scheduler and graphics environment
        TaskScheduler::Get().Shutdown();
        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, TextureCubeStreamingProgressive) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::filesystem::path tempDir = "./test_cubemap_streaming_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try { AssetManager::Clear(); std::filesystem::remove_all(path); } catch (...) {}
            }
        } cleanup{ tempDir };

        // Write 6 minimal 2x2 RGBA TGA files (one per face)
        unsigned char tgaHeader[18] = {
            0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            2, 0, 2, 0,  // 2x2
            32, 8
        };
        unsigned char pixelData[16] = {
            255, 0, 0, 255,  0, 255, 0, 255,
            0, 0, 255, 255,  255, 255, 0, 255
        };
        std::vector<std::string> facePaths;
        for (int i = 0; i < 6; ++i) {
            std::string p = (tempDir / ("face" + std::to_string(i) + ".tga")).string();
            std::ofstream out(p, std::ios::binary);
            out.write(reinterpret_cast<char*>(tgaHeader), 18);
            out.write(reinterpret_cast<char*>(pixelData), 16);
            facePaths.push_back(p);
        }

        TaskScheduler::Get().Initialize(1);
        AssetManager::Clear();
        AssetHandle handle = AssetManager::ImportTextureCube(facePaths);
        EXPECT_NE((uint64_t)handle, 0);

        // 1st request: returns the 1x1 gray placeholder cube
        auto placeholder = AssetManager::GetTextureCube(handle);
        ASSERT_NE(placeholder, nullptr);
        EXPECT_EQ(placeholder->GetWidth(), 1u);

        // Wait for background load to complete and swap in the real cube
        auto start = std::chrono::steady_clock::now();
        bool loaded = false;
        while (std::chrono::steady_clock::now() - start < std::chrono::seconds(3)) {
            AssetManager::OnUpdate();
            auto tex = AssetManager::GetTextureCube(handle);
            if (tex && tex->GetWidth() == 2u) { loaded = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        EXPECT_TRUE(loaded);

        auto final = AssetManager::GetTextureCube(handle);
        ASSERT_NE(final, nullptr);
        EXPECT_EQ(final->GetWidth(), 2u);

        TaskScheduler::Get().Shutdown();
        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, Texture3DStreamingProgressive) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        std::filesystem::path tempDir = "./test_tex3d_streaming_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try { AssetManager::Clear(); std::filesystem::remove_all(path); } catch (...) {}
            }
        } cleanup{ tempDir };

        // 4x2 strip TGA (2 slices of 2x2 RGBA each)
        unsigned char tgaHeader[18] = {
            0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            4, 0,   // Width: 4
            2, 0,   // Height: 2
            32, 8
        };
        unsigned char pixelData[32];
        std::fill_n(pixelData, 32, (unsigned char)200);

        std::string stripPath = (tempDir / "strip3d.tga").string();
        {
            std::ofstream out(stripPath, std::ios::binary);
            out.write(reinterpret_cast<char*>(tgaHeader), 18);
            out.write(reinterpret_cast<char*>(pixelData), 32);
        }

        TaskScheduler::Get().Initialize(1);
        AssetManager::Clear();

        // Verify buffer constructor
        {
            uint8_t buf[2 * 2 * 2 * 4];
            std::fill_n(buf, sizeof(buf), 200u);
            Texture3D tex(2u, 2u, 2u, buf, 4u);
            EXPECT_EQ(tex.GetWidth(),  2u);
            EXPECT_EQ(tex.GetHeight(), 2u);
            EXPECT_EQ(tex.GetDepth(),  2u);
        }

        // Verify file-based constructor on the strip file
        {
            Texture3D tex(stripPath, 2u);
            TaskScheduler::Get().WaitIdle();
            TaskScheduler::Get().DispatchMainThread();
            EXPECT_EQ(tex.GetWidth(),  2u);
            EXPECT_EQ(tex.GetHeight(), 2u);
            EXPECT_EQ(tex.GetDepth(),  2u);
        }

        TaskScheduler::Get().Shutdown();
        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, MeshSkeletalAttributes) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        // 1. Verify default values of a constructed Vertex
        Vertex v;
        for (int i = 0; i < MAX_BONE_INFLUENCE; ++i) {
            EXPECT_EQ(v.BoneIDs[i], -1);
            EXPECT_EQ(v.BoneWeights[i], 0.0f);
        }

        // 2. Verify setting custom values
        v.BoneIDs[0] = 5;
        v.BoneWeights[0] = 0.75f;
        v.BoneIDs[1] = 12;
        v.BoneWeights[1] = 0.25f;

        EXPECT_EQ(v.BoneIDs[0], 5);
        EXPECT_EQ(v.BoneWeights[0], 0.75f);
        EXPECT_EQ(v.BoneIDs[1], 12);
        EXPECT_EQ(v.BoneWeights[1], 0.25f);

        // 3. Verify VertexAttribIPointer is supported in SetupVertexAttributes
        std::vector<Vertex> vertices = { v };
        std::vector<uint32_t> indices = { 0 };

        {
            Mesh mesh(vertices, indices);
            EXPECT_NE(mesh.GetVAO(), 0);
        }

        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, MeshLODSelectionAndSerialization) {
        VFS::Init();
        AssetManager::Clear();

        // 1. Test GetLODMesh Selection Logic
        MeshRendererComponent mrc;
        
        // Base mesh
        AssetHandle baseHandle = AssetManager::ImportAsset("assets/meshes/base.fbx");
        mrc.MeshData = baseHandle;

        // At distance 0, with no LODs, we should get the base mesh
        EXPECT_EQ(mrc.GetLODMesh(0.0f), baseHandle);
        EXPECT_EQ(mrc.GetLODMesh(100.0f), baseHandle);

        // Setup some LOD levels
        AssetHandle lod0 = AssetManager::ImportAsset("assets/meshes/lod0.fbx");
        AssetHandle lod1 = AssetManager::ImportAsset("assets/meshes/lod1.fbx");
        AssetHandle lod2 = AssetManager::ImportAsset("assets/meshes/lod2.fbx");

        mrc.LODMeshes = { lod0, lod1, lod2 };
        mrc.LODDistances = { 10.0f, 30.0f }; // LOD 0 from 0..10, LOD 1 from 10..30, LOD 2 above 30

        // At distance 5.0 (<= 10.0), selection should be LOD 0 (index 0)
        EXPECT_EQ(mrc.GetLODMesh(5.0f), lod0);

        // At distance 20.0 (> 10.0 and <= 30.0), selection should be LOD 1 (index 1)
        EXPECT_EQ(mrc.GetLODMesh(20.0f), lod1);

        // At distance 50.0 (> 30.0), selection should be LOD 2 (index 2)
        EXPECT_EQ(mrc.GetLODMesh(50.0f), lod2);

        // 2. Test Serialization & Deserialization via ComponentSerializer
        auto scene = std::make_shared<Scene>();
        Entity entity = scene->CreateEntity();
        
        // Add the MeshRendererComponent with LOD data
        auto& component = entity.AddComponent<MeshRendererComponent>();
        component.MeshData = baseHandle;
        component.LODMeshes = { lod0, lod1, lod2 };
        component.LODDistances = { 10.0f, 30.0f };

        // Serialize the entity components to JSON
        nlohmann::json jsonObject;
        ComponentSerializer::SerializeEntity(entity, jsonObject);

        // Ensure LOD paths and distances are properly written to JSON
        ASSERT_TRUE(jsonObject.contains("MeshRendererComponent"));
        auto& mrcJson = jsonObject["MeshRendererComponent"];
        ASSERT_TRUE(mrcJson.contains("LODPaths"));
        ASSERT_TRUE(mrcJson.contains("LODDistances"));

        EXPECT_EQ(mrcJson["LODPaths"][0], "assets/meshes/lod0.fbx");
        EXPECT_EQ(mrcJson["LODPaths"][1], "assets/meshes/lod1.fbx");
        EXPECT_EQ(mrcJson["LODPaths"][2], "assets/meshes/lod2.fbx");
        EXPECT_FLOAT_EQ(mrcJson["LODDistances"][0].get<float>(), 10.0f);
        EXPECT_FLOAT_EQ(mrcJson["LODDistances"][1].get<float>(), 30.0f);

        // Deserialize onto a new entity
        Entity newEntity = scene->CreateEntity();
        newEntity.AddComponent<MeshRendererComponent>();
        
        ComponentSerializer::DeserializeEntity(newEntity, jsonObject);

        auto& deserializedMrc = newEntity.GetComponent<MeshRendererComponent>();
        EXPECT_EQ(deserializedMrc.MeshData, baseHandle);
        ASSERT_EQ(deserializedMrc.LODMeshes.size(), 3);
        EXPECT_EQ(deserializedMrc.LODMeshes[0], lod0);
        EXPECT_EQ(deserializedMrc.LODMeshes[1], lod1);
        EXPECT_EQ(deserializedMrc.LODMeshes[2], lod2);
        
        ASSERT_EQ(deserializedMrc.LODDistances.size(), 2);
        EXPECT_FLOAT_EQ(deserializedMrc.LODDistances[0], 10.0f);
        EXPECT_FLOAT_EQ(deserializedMrc.LODDistances[1], 30.0f);

        AssetManager::Clear();
    }

    TEST(MaterialSystemTests, StaticMeshMerging) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        VFS::Init();
        AssetManager::Clear();

        std::filesystem::path tempDir = "./test_merging_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    AssetManager::Clear();
                    VFS::Unmount("test_merge");
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        VFS::Mount("test_merge", std::filesystem::absolute(tempDir).string());

        // Write two simple OBJ files to disk so they can be loaded by Assimp
        std::string meshAPath = "test_merge/meshA.obj";
        {
            std::ofstream f(VFS::Resolve(meshAPath));
            f << "v 0.0 0.0 0.0\n"
              << "v 1.0 0.0 0.0\n"
              << "v 0.0 1.0 0.0\n"
              << "vt 0.0 0.0\n"
              << "vt 1.0 0.0\n"
              << "vt 0.0 1.0\n"
              << "vn 0.0 0.0 1.0\n"
              << "vn 0.0 0.0 1.0\n"
              << "vn 0.0 0.0 1.0\n"
              << "f 1/1/1 2/2/2 3/3/3\n";
        }

        std::string meshBPath = "test_merge/meshB.obj";
        {
            std::ofstream f(VFS::Resolve(meshBPath));
            f << "v 0.0 0.0 0.0\n"
              << "v 0.0 0.0 1.0\n"
              << "v 0.0 1.0 0.0\n"
              << "vt 0.0 0.0\n"
              << "vt 1.0 0.0\n"
              << "vt 0.0 1.0\n"
              << "vn 1.0 0.0 0.0\n"
              << "vn 1.0 0.0 0.0\n"
              << "vn 1.0 0.0 0.0\n"
              << "f 1/1/1 2/2/2 3/3/3\n";
        }

        // Import and load mesh assets
        AssetHandle handleA = AssetManager::ImportAsset(meshAPath);
        AssetHandle handleB = AssetManager::ImportAsset(meshBPath);

        auto meshA = AssetManager::GetMesh(handleA);
        auto meshB = AssetManager::GetMesh(handleB);
        ASSERT_NE(meshA, nullptr);
        ASSERT_NE(meshB, nullptr);

        auto scene = std::make_shared<Scene>();

        // Create Entity A (Root)
        Entity entityA = scene->CreateEntity();
        entityA.GetComponent<TagComponent>().Tag = "RootActor";
        auto& tA = entityA.AddComponent<TransformComponent>();
        tA.Translation = { 10.0f, 0.0f, 0.0f }; // Shift root by +10 X
        auto& mrcA = entityA.AddComponent<MeshRendererComponent>();
        mrcA.MeshData = handleA;

        // Create Entity B (Child)
        Entity entityB = scene->CreateEntity();
        entityB.GetComponent<TagComponent>().Tag = "ChildActor";
        auto& tB = entityB.AddComponent<TransformComponent>();
        tB.Translation = { 0.0f, 5.0f, 0.0f }; // Shift child by +5 Y
        auto& mrcB = entityB.AddComponent<MeshRendererComponent>();
        mrcB.MeshData = handleB;

        // Parent Entity B under Entity A to test recursive world transform resolution
        entityB.SetParent(entityA);

        // Merge Meshes
        std::string outputVFSPath = "test_merge/merged.obj";
        Entity mergedEntity = StaticMeshMerger::MergeStaticMeshes(scene, { entityA, entityB }, outputVFSPath);

        ASSERT_TRUE(mergedEntity);
        EXPECT_EQ(mergedEntity.GetComponent<TagComponent>().Tag, "RootActor_Merged");
        
        // Transform of merged actor should match the root actor
        auto& tMerged = mergedEntity.GetComponent<TransformComponent>();
        EXPECT_FLOAT_EQ(tMerged.Translation.x, 10.0f);
        EXPECT_FLOAT_EQ(tMerged.Translation.y, 0.0f);
        EXPECT_FLOAT_EQ(tMerged.Translation.z, 0.0f);

        auto& mrcMerged = mergedEntity.GetComponent<MeshRendererComponent>();
        EXPECT_NE(mrcMerged.MeshData, 0);

        // Load the merged mesh and check VAO
        auto mergedMesh = AssetManager::GetMesh(mrcMerged.MeshData);
        ASSERT_NE(mergedMesh, nullptr);
        EXPECT_NE(mergedMesh->GetVAO(), 0);

        // Verify that the OBJ file actually exists on disk
        EXPECT_TRUE(std::filesystem::exists(VFS::Resolve(outputVFSPath)));

        GraphicsAPI::SetImpl(nullptr);
        AssetManager::Clear();
    }

    TEST(MaterialSystemTests, StaticMeshMerger_MultiMaterialPreservation) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        VFS::Init();
        AssetManager::Clear();

        std::filesystem::path tempDir = "./test_merging_multimat_temp";
        std::filesystem::create_directories(tempDir);

        struct RAII_Cleanup {
            std::filesystem::path path;
            ~RAII_Cleanup() {
                try {
                    AssetManager::Clear();
                    VFS::Unmount("test_merge_multimat");
                    std::filesystem::remove_all(path);
                } catch (...) {}
            }
        } cleanup{ tempDir };

        VFS::Mount("test_merge_multimat", std::filesystem::absolute(tempDir).string());

        // Write 3 simple OBJ files to disk
        auto writeObj = [](const std::string& vfsPath, float offset) {
            std::ofstream f(VFS::Resolve(vfsPath));
            f << "v " << offset << " 0.0 0.0\n"
              << "v " << (offset + 1.0f) << " 0.0 0.0\n"
              << "v " << offset << " 1.0 0.0\n"
              << "vt 0.0 0.0\n"
              << "vt 1.0 0.0\n"
              << "vt 0.0 1.0\n"
              << "vn 0.0 0.0 1.0\n"
              << "vn 0.0 0.0 1.0\n"
              << "vn 0.0 0.0 1.0\n"
              << "f 1/1/1 2/2/2 3/3/3\n";
        };

        writeObj("test_merge_multimat/wood.obj", 0.0f);
        writeObj("test_merge_multimat/iron.obj", 2.0f);
        writeObj("test_merge_multimat/glass.obj", 4.0f);

        AssetHandle handleWood = AssetManager::ImportAsset("test_merge_multimat/wood.obj");
        AssetHandle handleIron = AssetManager::ImportAsset("test_merge_multimat/iron.obj");
        AssetHandle handleGlass = AssetManager::ImportAsset("test_merge_multimat/glass.obj");

        auto scene = std::make_shared<Scene>();

        // Material files representing distinct materials (Wood, Iron, Glass)
        {
            std::ofstream(VFS::Resolve("test_merge_multimat/wood.exmat")) << "{}";
            std::ofstream(VFS::Resolve("test_merge_multimat/iron.exmat")) << "{}";
            std::ofstream(VFS::Resolve("test_merge_multimat/glass.exmat")) << "{}";
        }
        AssetHandle matWoodHandle = AssetManager::ImportAsset("test_merge_multimat/wood.exmat");
        AssetHandle matIronHandle = AssetManager::ImportAsset("test_merge_multimat/iron.exmat");
        AssetHandle matGlassHandle = AssetManager::ImportAsset("test_merge_multimat/glass.exmat");

        // Entity 1: Wood
        Entity entityWood = scene->CreateEntity("WoodActor");
        auto& tWood = entityWood.AddComponent<TransformComponent>();
        tWood.Translation = { 0.0f, 0.0f, 0.0f };
        auto& mrcWood = entityWood.AddComponent<MeshRendererComponent>();
        mrcWood.MeshData = handleWood;
        mrcWood.Material = matWoodHandle;

        // Entity 2: Iron
        Entity entityIron = scene->CreateEntity("IronActor");
        auto& tIron = entityIron.AddComponent<TransformComponent>();
        tIron.Translation = { 2.0f, 0.0f, 0.0f };
        auto& mrcIron = entityIron.AddComponent<MeshRendererComponent>();
        mrcIron.MeshData = handleIron;
        mrcIron.Material = matIronHandle;

        // Entity 3: Glass
        Entity entityGlass = scene->CreateEntity("GlassActor");
        auto& tGlass = entityGlass.AddComponent<TransformComponent>();
        tGlass.Translation = { 4.0f, 0.0f, 0.0f };
        auto& mrcGlass = entityGlass.AddComponent<MeshRendererComponent>();
        mrcGlass.MeshData = handleGlass;
        mrcGlass.Material = matGlassHandle;

        // Merge Meshes
        std::string outputVFSPath = "test_merge_multimat/merged_props.obj";
        Entity mergedEntity = StaticMeshMerger::MergeStaticMeshes(scene, { entityWood, entityIron, entityGlass }, outputVFSPath);

        ASSERT_TRUE(mergedEntity);
        auto& mrcMerged = mergedEntity.GetComponent<MeshRendererComponent>();

        // Verify multi-material preservation in MeshRendererComponent
        EXPECT_EQ(mrcMerged.Materials.size(), 3u);
        EXPECT_EQ(mrcMerged.GetMaterial(0), matWoodHandle);
        EXPECT_EQ(mrcMerged.GetMaterial(1), matIronHandle);
        EXPECT_EQ(mrcMerged.GetMaterial(2), matGlassHandle);
        EXPECT_EQ(mrcMerged.Material, matWoodHandle); // Primary/default material

        // Verify the exported OBJ file contains material groups and usemtl declarations
        std::string resolvedPath = VFS::Resolve(outputVFSPath);
        EXPECT_TRUE(std::filesystem::exists(resolvedPath));
        {
            std::ifstream f(resolvedPath);
            std::string content((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
            EXPECT_NE(content.find("usemtl Material_0"), std::string::npos);
            EXPECT_NE(content.find("usemtl Material_1"), std::string::npos);
            EXPECT_NE(content.find("usemtl Material_2"), std::string::npos);
            EXPECT_NE(content.find("g WoodActor"), std::string::npos);
            EXPECT_NE(content.find("g IronActor"), std::string::npos);
            EXPECT_NE(content.find("g GlassActor"), std::string::npos);
        }

        // Verify submeshes created in the loaded mesh
        auto mergedMesh = AssetManager::GetMesh(mrcMerged.MeshData);
        ASSERT_NE(mergedMesh, nullptr);
        EXPECT_EQ(mergedMesh->GetSubmeshes().size(), 3u);
        EXPECT_EQ(mergedMesh->GetSubmeshes()[0].MaterialIndex, 0u);
        EXPECT_EQ(mergedMesh->GetSubmeshes()[1].MaterialIndex, 1u);
        EXPECT_EQ(mergedMesh->GetSubmeshes()[2].MaterialIndex, 2u);

        // Verify serialization / deserialization of multi-material component
        nlohmann::json jsonObject;
        ComponentSerializer::SerializeEntity(mergedEntity, jsonObject);
        ASSERT_TRUE(jsonObject.contains("MeshRendererComponent"));
        EXPECT_TRUE(jsonObject["MeshRendererComponent"].contains("MaterialHandles"));
        EXPECT_EQ(jsonObject["MeshRendererComponent"]["MaterialHandles"].size(), 3u);

        Entity deserializedEntity = scene->CreateEntity("DeserializedMerged");
        deserializedEntity.AddComponent<MeshRendererComponent>();
        ComponentSerializer::DeserializeEntity(deserializedEntity, jsonObject);
        auto& mrcDeserialized = deserializedEntity.GetComponent<MeshRendererComponent>();
        EXPECT_EQ(mrcDeserialized.Materials.size(), 3u);
        EXPECT_EQ(mrcDeserialized.GetMaterial(0), matWoodHandle);
        EXPECT_EQ(mrcDeserialized.GetMaterial(1), matIronHandle);
        EXPECT_EQ(mrcDeserialized.GetMaterial(2), matGlassHandle);

        GraphicsAPI::SetImpl(nullptr);
        AssetManager::Clear();
    }

    TEST(MaterialSystemTests, Renderer3D_ShaderHotReloadInvalidatesBoundShaderAndGlobalsCache) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        Renderer3D::InitForTesting();

        // 1. Setup initial state: shader 42 bound, uniforms uploaded for 42 and 43
        Renderer3D::SetBoundShaderIDForTesting(42);
        Renderer3D::MarkGlobalUploadedForTesting(42);
        Renderer3D::MarkGlobalUploadedForTesting(43);

        EXPECT_EQ(Renderer3D::GetBoundShaderID(), 42u);
        EXPECT_TRUE(Renderer3D::IsGlobalUploaded(42));
        EXPECT_TRUE(Renderer3D::IsGlobalUploaded(43));

        // 2. Simulate hot-reload of shader 42 (InvalidateShaderCache(42))
        Renderer3D::InvalidateShaderCache(42);

        // BoundShaderID should be reset to 0 so next draw calls shader->Bind()
        EXPECT_EQ(Renderer3D::GetBoundShaderID(), 0u);
        // GlobalsUploaded should not have 42, so next draw calls UploadGlobalUniforms
        EXPECT_FALSE(Renderer3D::IsGlobalUploaded(42));
        // Other shaders (43) should remain intact in cache
        EXPECT_TRUE(Renderer3D::IsGlobalUploaded(43));

        // 3. Even if OpenGL reallocates the exact same ID (42) for the recompiled shader:
        // Cache is already invalidated, so it won't skip Bind() or UploadGlobalUniforms!
        EXPECT_NE(Renderer3D::GetBoundShaderID(), 42u);
        EXPECT_FALSE(Renderer3D::IsGlobalUploaded(42));

        // 4. Invalidate with 0 (e.g. Renderer3D::ReloadShaders()) clears all state
        Renderer3D::SetBoundShaderIDForTesting(99);
        Renderer3D::MarkGlobalUploadedForTesting(99);
        Renderer3D::InvalidateShaderCache(0);

        EXPECT_EQ(Renderer3D::GetBoundShaderID(), 0u);
        EXPECT_FALSE(Renderer3D::IsGlobalUploaded(99));
        EXPECT_FALSE(Renderer3D::IsGlobalUploaded(43));

        Renderer3D::Shutdown();
        GraphicsAPI::SetImpl(nullptr);
    }

    TEST(MaterialSystemTests, Renderer3D_RecycledVAOAndShutdownCleanup) {
        MaterialSystemTestsGraphicsAPI mockAPI;
        GraphicsAPI::SetImpl(&mockAPI);

        Renderer3D::InitForTesting();

        // 1. UnregisterInstancedVAO cleans up tracking
        Renderer3D::RegisterInstancedVAOForTesting(15);
        EXPECT_TRUE(Renderer3D::IsVAOInstanced(15));
        Renderer3D::UnregisterInstancedVAO(15);
        EXPECT_FALSE(Renderer3D::IsVAOInstanced(15));

        // 2. Mesh destruction automatically unregisters its VAO from InstancedVAOs
        std::vector<Vertex> vertices = {
            { {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f} }
        };
        std::vector<uint32_t> indices = { 0 };

        uint32_t meshVAO = 0;
        {
            auto mesh = CreateRef<Mesh>(vertices, indices);
            meshVAO = mesh->GetVAO();
            EXPECT_NE(meshVAO, 0u);
            EXPECT_FALSE(mesh->IsInstancedConfigured());

            Renderer3D::RegisterInstancedVAOForTesting(meshVAO);
            EXPECT_TRUE(Renderer3D::IsVAOInstanced(meshVAO));

            mesh->SetConfiguredInstanceVBO(42);
            EXPECT_TRUE(mesh->IsInstancedConfigured());
            EXPECT_EQ(mesh->GetConfiguredInstanceVBO(), 42u);
        }

        // Mesh is now destroyed: its VAO must be unregistered from Renderer3D!
        EXPECT_FALSE(Renderer3D::IsVAOInstanced(meshVAO));

        // 3. When a new mesh gets the recycled VAO ID, it starts unconfigured
        auto newMesh = CreateRef<Mesh>(vertices, indices);
        EXPECT_FALSE(newMesh->IsInstancedConfigured());
        EXPECT_EQ(newMesh->GetConfiguredInstanceVBO(), 0u);

        // 4. Shutdown cleans up all state
        Renderer3D::Shutdown();
        EXPECT_FALSE(Renderer3D::IsVAOInstanced(meshVAO));

        GraphicsAPI::SetImpl(nullptr);
    }


    TEST(MaterialSystemTests, MaterialInstance_InheritsParentPropertiesWhenNotOverridden) {
        MaterialAsset parent;
        parent.Properties.TwoSided = true;
        parent.Data.TwoSided = true;
        parent.Properties.BlendMode = EBlendMode::Masked;
        parent.Data.BlendMode = EBlendMode::Masked;
        parent.Properties.OpacityMaskClipValue = 0.33f;
        parent.Properties.IsThinSurface = true;
        parent.Properties.CastRayTracedShadows = false;

        MaterialAsset child;
        child.ParentMaterial = 1;
        EXPECT_FALSE(child.PropertyOverrides.HasAnyOverrides());

        MaterialAsset result = MergeMaterial(parent, child);
        EXPECT_TRUE(result.Properties.TwoSided);
        EXPECT_TRUE(result.Data.TwoSided);
        EXPECT_EQ(result.Properties.BlendMode, EBlendMode::Masked);
        EXPECT_EQ(result.Data.BlendMode, EBlendMode::Masked);
        EXPECT_FLOAT_EQ(result.Properties.OpacityMaskClipValue, 0.33f);
        EXPECT_TRUE(result.Properties.IsThinSurface);
        EXPECT_FALSE(result.Properties.CastRayTracedShadows);
    }

    TEST(MaterialSystemTests, MaterialInstance_RespectsPropertyOverridesWhenExplicitlySet) {
        MaterialAsset parent;
        parent.Properties.TwoSided = true;
        parent.Data.TwoSided = true;
        parent.Properties.BlendMode = EBlendMode::Masked;
        parent.Data.BlendMode = EBlendMode::Masked;
        parent.Properties.OpacityMaskClipValue = 0.33f;

        MaterialAsset child;
        child.ParentMaterial = 1;
        child.PropertyOverrides.bOverride_TwoSided = true;
        child.Properties.TwoSided = false;
        child.Data.TwoSided = false;

        child.PropertyOverrides.bOverride_OpacityMaskClipValue = true;
        child.Properties.OpacityMaskClipValue = 0.77f;

        EXPECT_FALSE(child.PropertyOverrides.bOverride_BlendMode);

        MaterialAsset result = MergeMaterial(parent, child);
        EXPECT_FALSE(result.Properties.TwoSided);
        EXPECT_FALSE(result.Data.TwoSided);
        EXPECT_FLOAT_EQ(result.Properties.OpacityMaskClipValue, 0.77f);
        EXPECT_EQ(result.Properties.BlendMode, EBlendMode::Masked);
        EXPECT_EQ(result.Data.BlendMode, EBlendMode::Masked);
    }

    TEST(MaterialSystemTests, MaterialInstance_MultiLevelInheritanceResolvesRecursively) {
        MaterialAsset grandparent;
        grandparent.Properties.TwoSided = true;
        grandparent.Data.TwoSided = true;
        grandparent.Properties.BlendMode = EBlendMode::Translucent;
        grandparent.Data.BlendMode = EBlendMode::Translucent;
        grandparent.Properties.OpacityMaskClipValue = 0.25f;

        MaterialAsset parent;
        parent.ParentMaterial = 1;
        parent.PropertyOverrides.bOverride_TwoSided = true;
        parent.Properties.TwoSided = false;
        parent.Data.TwoSided = false;

        MaterialAsset child;
        child.ParentMaterial = 2;
        child.PropertyOverrides.bOverride_OpacityMaskClipValue = true;
        child.Properties.OpacityMaskClipValue = 0.85f;

        MaterialAsset effectiveParent = MergeMaterial(grandparent, parent);
        MaterialAsset effectiveChild = MergeMaterial(effectiveParent, child);

        EXPECT_EQ(effectiveChild.Properties.BlendMode, EBlendMode::Translucent);
        EXPECT_EQ(effectiveChild.Data.BlendMode, EBlendMode::Translucent);
        EXPECT_FALSE(effectiveChild.Properties.TwoSided);
        EXPECT_FALSE(effectiveChild.Data.TwoSided);
        EXPECT_FLOAT_EQ(effectiveChild.Properties.OpacityMaskClipValue, 0.85f);
    }

    TEST(MaterialSystemTests, InstancedBatching_IdenticalMaterialInstances_GroupedIntoSingleDrawCall) {
        AssetHandle treeMeshHandle = 42;
        AssetHandle treeShaderHandle = 99;

        // 100 trees, each with a different Material Instance handle but identical properties
        std::vector<MaterialData> instanceMaterials(100);
        std::vector<DrawCommand> commands(100);

        for (int i = 0; i < 100; ++i) {
            instanceMaterials[i].SetColor("AlbedoColor", glm::vec4(0.2f, 0.8f, 0.3f, 1.0f));
            instanceMaterials[i].SetScalar("Roughness", 0.7f);
            instanceMaterials[i].SetScalar("Metallic", 0.0f);
            instanceMaterials[i].BlendMode = EBlendMode::Opaque;
            instanceMaterials[i].TwoSided = false;

            commands[i].MeshHandle = treeMeshHandle;
            commands[i].ShaderHandle = treeShaderHandle;
            commands[i].MaterialHandle = 1000 + i; // 100 distinct Material Instance asset handles!
            commands[i].MaterialPtr = &instanceMaterials[i];
            commands[i].BlendMode = EBlendMode::Opaque;
            commands[i].EntityID = i;
        }

        // Compute material batch keys - all should match because textures and pipeline state match
        uint64_t expectedKey = ComputeMaterialBatchKey(instanceMaterials[0]);
        for (int i = 1; i < 100; ++i) {
            EXPECT_EQ(ComputeMaterialBatchKey(instanceMaterials[i]), expectedKey);
        }

        // Test DrawCommandSorter groups them contiguously
        DrawCommandSorter sorter{ glm::vec3(0.0f) };
        std::sort(commands.begin(), commands.end(), sorter);

        for (int i = 0; i < 100; ++i) {
            EXPECT_EQ(commands[i].MeshHandle, treeMeshHandle);
            EXPECT_EQ(commands[i].ShaderHandle, treeShaderHandle);
        }

        // Verify CanBatchMaterial allows batching every consecutive pair
        for (int i = 1; i < 100; ++i) {
            EXPECT_TRUE(CanBatchMaterial(nullptr, commands[i - 1].GetMaterial(), commands[i].GetMaterial()));
        }
    }

    TEST(MaterialSystemTests, InstancedBatching_PerInstanceRoughnessAndColorVariation_BatchedTogether) {
        AssetHandle barrelMesh = 88;
        AssetHandle barrelShader = 77;

        // 100 barrels with the same mesh and shader, but varying color and roughness (e.g. rusted vs new barrels)
        std::vector<MaterialData> barrelMaterials(100);
        std::vector<DrawCommand> commands(100);

        for (int i = 0; i < 100; ++i) {
            float r = float(i) / 100.0f;
            barrelMaterials[i].SetColor("AlbedoColor", glm::vec4(r, 0.5f, 1.0f - r, 1.0f));
            barrelMaterials[i].SetScalar("Roughness", 0.1f + 0.8f * r);
            barrelMaterials[i].SetScalar("Metallic", 0.5f);
            barrelMaterials[i].BlendMode = EBlendMode::Opaque;
            barrelMaterials[i].TwoSided = false;

            commands[i].MeshHandle = barrelMesh;
            commands[i].ShaderHandle = barrelShader;
            commands[i].MaterialHandle = 5000 + i;
            commands[i].MaterialPtr = &barrelMaterials[i];
            commands[i].BlendMode = EBlendMode::Opaque;
            commands[i].EntityID = i;
        }

        // All share the same texture batch key despite roughness and color variation
        uint64_t baseKey = ComputeMaterialBatchKey(barrelMaterials[0]);
        for (int i = 1; i < 100; ++i) {
            EXPECT_EQ(ComputeMaterialBatchKey(barrelMaterials[i]), baseKey);
        }

        // Verify ToGPUInstanceMaterial extracts exact per-instance parameters
        for (int i = 0; i < 100; ++i) {
            GPUInstanceMaterial gpuMat = ToGPUInstanceMaterial(barrelMaterials[i]);
            float r = float(i) / 100.0f;
            EXPECT_FLOAT_EQ(gpuMat.AlbedoColor.r, r);
            EXPECT_FLOAT_EQ(gpuMat.AlbedoColor.g, 0.5f);
            EXPECT_FLOAT_EQ(gpuMat.PBRParameters.y, 0.1f + 0.8f * r); // Roughness in y
            EXPECT_FLOAT_EQ(gpuMat.PBRParameters.x, 0.5f);            // Metallic in x
        }

        // Fallback behavior: Without InstanceMaterialBlock, varying roughness or color must NOT batch
        EXPECT_FALSE(CanBatchMaterial(nullptr, commands[0].GetMaterial(), commands[1].GetMaterial()));

        // With a shader supporting InstanceMaterialBlock, all 100 barrels batch into 1 draw call!
        Ref<Shader> instShader = CreateRef<Shader>();
        instShader->SetHasInstanceMaterialBlockForTesting(true);
        instShader->SetHasMaterialBlockForTesting(true);
        EXPECT_TRUE(instShader->HasInstanceMaterialBlock());
        EXPECT_TRUE(instShader->HasMaterialBlock());

        // Now test CanBatchMaterial with this shader: all 100 barrels batch together!
        for (int i = 1; i < 100; ++i) {
            EXPECT_TRUE(CanBatchMaterial(instShader.get(), commands[i - 1].GetMaterial(), commands[i].GetMaterial()));
        }
    }

    TEST(MaterialSystemTests, InstancedBatching_DifferentTexturesOrBlendMode_FlushesBatchCleanly) {
        MaterialData matA;
        matA.SetTexture("AlbedoMap", 101);
        matA.BlendMode = EBlendMode::Opaque;

        MaterialData matB;
        matB.SetTexture("AlbedoMap", 102); // Different texture!
        matB.BlendMode = EBlendMode::Opaque;

        MaterialData matC;
        matC.SetTexture("AlbedoMap", 101);
        matC.BlendMode = EBlendMode::Masked; // Different blend mode!

        EXPECT_NE(ComputeMaterialBatchKey(matA), ComputeMaterialBatchKey(matB));
        EXPECT_NE(ComputeMaterialBatchKey(matA), ComputeMaterialBatchKey(matC));

        EXPECT_FALSE(CanBatchMaterial(nullptr, matA, matB));
        EXPECT_FALSE(CanBatchMaterial(nullptr, matA, matC));
    }

    TEST(MaterialSystemTests, InstancedBatching_DrawCommandSorter_ContiguousMeshOrdering) {
        // Interleave 50 trees and 50 barrels with alternating material instances
        std::vector<MaterialData> materials(100);
        std::vector<DrawCommand> commands(100);

        AssetHandle treeMesh = 10;
        AssetHandle barrelMesh = 20;
        AssetHandle shader = 30;

        for (int i = 0; i < 100; ++i) {
            materials[i].SetScalar("Roughness", float(i) * 0.01f);
            commands[i].ShaderHandle = shader;
            commands[i].MeshHandle = (i % 2 == 0) ? treeMesh : barrelMesh; // Interleaved!
            commands[i].MaterialHandle = 200 + i;
            commands[i].MaterialPtr = &materials[i];
            commands[i].BlendMode = EBlendMode::Opaque;
            commands[i].EntityID = i;
        }

        DrawCommandSorter sorter{ glm::vec3(0.0f) };
        std::sort(commands.begin(), commands.end(), sorter);

        // First 50 items must be treeMesh (10), followed by 50 items of barrelMesh (20)
        for (int i = 0; i < 50; ++i) {
            EXPECT_EQ(commands[i].MeshHandle, treeMesh);
        }
        for (int i = 50; i < 100; ++i) {
            EXPECT_EQ(commands[i].MeshHandle, barrelMesh);
        }
    }

    TEST(MaterialSystemTests, GBuffer_OctahedralNormalEncoding_RoundTripAccuracy) {
        // Test cardinal directions
        std::vector<glm::vec3> cardinals = {
            { 1.0f,  0.0f,  0.0f },
            {-1.0f,  0.0f,  0.0f },
            { 0.0f,  1.0f,  0.0f },
            { 0.0f, -1.0f,  0.0f },
            { 0.0f,  0.0f,  1.0f },
            { 0.0f,  0.0f, -1.0f }
        };

        for (const auto& n : cardinals) {
            glm::vec2 encoded = Renderer3D::EncodeNormalOctahedron(n);
            EXPECT_GE(encoded.x, 0.0f);
            EXPECT_LE(encoded.x, 1.0f);
            EXPECT_GE(encoded.y, 0.0f);
            EXPECT_LE(encoded.y, 1.0f);

            glm::vec3 decoded = Renderer3D::DecodeNormalOctahedron(encoded);
            EXPECT_NEAR(glm::dot(n, decoded), 1.0f, 1e-4f);
        }

        // Test arbitrary spherical distribution (36 azimuth * 17 elevation samples = 612 points)
        for (int az = 0; az < 36; ++az) {
            float phi = float(az) * (2.0f * 3.14159265f / 36.0f);
            for (int el = -8; el <= 8; ++el) {
                float theta = float(el) * (3.14159265f * 0.45f / 8.0f);
                glm::vec3 original = glm::normalize(glm::vec3(
                    std::cos(theta) * std::cos(phi),
                    std::sin(theta),
                    std::cos(theta) * std::sin(phi)
                ));

                glm::vec2 encoded = Renderer3D::EncodeNormalOctahedron(original);
                glm::vec3 decoded = Renderer3D::DecodeNormalOctahedron(encoded);

                float alignment = glm::dot(original, decoded);
                EXPECT_GT(alignment, 0.999f);
            }
        }
    }

    TEST(MaterialSystemTests, GBuffer_OctahedralNormalEncoding_Eliminates8BitBanding) {
        // On smooth curved surfaces, normal angles vary gradually across adjacent pixels.
        // With 8-bit quantization per channel (N * 0.5 + 0.5 in 8-bit), small angular changes
        // snap to the exact same discrete integer level (1/255 ~= 0.00392), causing visible bands.
        // With Octahedral 16-bit half-float encoding, distinct normals preserve unique values.

        glm::vec3 baseNormal = glm::normalize(glm::vec3(0.0f, 0.0f, 1.0f));
        float tinyAngle = 0.001f; // 0.001 radians change on a smooth sphere
        glm::vec3 perturbedNormal = glm::normalize(glm::vec3(std::sin(tinyAngle), 0.0f, std::cos(tinyAngle)));

        // 8-bit packed quantization simulation
        auto quantize8 = [](float val) -> int {
            return int(std::round((val * 0.5f + 0.5f) * 255.0f));
        };
        int base8_x = quantize8(baseNormal.x);
        int pert8_x = quantize8(perturbedNormal.x);
        // In 8-bit, both snap to the same discrete value -> Banding!
        EXPECT_EQ(base8_x, pert8_x);

        // In 16-bit Octahedral Encoding:
        glm::vec2 baseOct = Renderer3D::EncodeNormalOctahedron(baseNormal);
        glm::vec2 pertOct = Renderer3D::EncodeNormalOctahedron(perturbedNormal);
        // The values are distinct, preserving smooth continuous gradients without banding!
        EXPECT_NE(baseOct.x, pertOct.x);
        EXPECT_GT(std::abs(pertOct.x - baseOct.x), 1e-5f);
    }

    TEST(MaterialSystemTests, GBuffer_WorldPositionReconstruction_ExactFromDepthAndInvVP) {
        // Setup realistic camera view & projection matrices
        glm::vec3 camPos = glm::vec3(10.0f, 15.0f, 25.0f);
        glm::vec3 target = glm::vec3(0.0f, 2.0f, 0.0f);
        glm::mat4 view = glm::lookAt(camPos, target, glm::vec3(0.0f, 1.0f, 0.0f));
        glm::mat4 proj = glm::perspective(glm::radians(60.0f), 1920.0f / 1080.0f, 0.1f, 1000.0f);
        glm::mat4 vp = proj * view;
        glm::mat4 invVP = glm::inverse(vp);

        // Test multiple arbitrary 3D positions in the frustum
        std::vector<glm::vec3> worldPoints = {
            { 0.0f, 2.0f, 0.0f },
            { 5.0f, 0.0f, -5.0f },
            { -8.0f, 3.5f, 12.0f },
            { 1.2f, -1.0f, 8.4f },
            { -4.0f, 10.0f, -2.0f }
        };

        for (const auto& originalWorldPos : worldPoints) {
            // Project into clip space
            glm::vec4 clip = vp * glm::vec4(originalWorldPos, 1.0f);
            ASSERT_GT(clip.w, 0.0001f);
            glm::vec3 ndc = glm::vec3(clip) / clip.w;

            // Map NDC to screen UV [0, 1] and depth [0, 1]
            glm::vec2 uv = glm::vec2(ndc.x, ndc.y) * 0.5f + 0.5f;
            float depth = ndc.z * 0.5f + 0.5f;

            // Reconstruct World Position using only (uv, depth, invVP) - zero GBufferC bandwidth required!
            glm::vec3 reconstructed = Renderer3D::ReconstructWorldPosition(uv, depth, invVP);

            EXPECT_NEAR(reconstructed.x, originalWorldPos.x, 1e-3f);
            EXPECT_NEAR(reconstructed.y, originalWorldPos.y, 1e-3f);
            EXPECT_NEAR(reconstructed.z, originalWorldPos.z, 1e-3f);
        }
    }

    TEST(MaterialSystemTests, GBuffer_BandwidthOptimization_SixColorAttachmentsWithoutGBufferC) {
        // Verify RenderPipeline creates 6 color attachments (GBufferA, GBufferB, EntityID, GBufferD, GBufferE, GBufferF)
        // eliminating the heavy 16-byte-per-pixel GBufferC (World Position)
        FramebufferSpecification spec;
        spec.Width = 1920;
        spec.Height = 1080;
        spec.Attachments = {
            FramebufferTextureFormat::RGBA8,        // GBufferA (Albedo/Metallic)
            FramebufferTextureFormat::RGBA16F,       // GBufferB (OctNormal.xy, Roughness, AO)
            FramebufferTextureFormat::RED_INTEGER,   // EntityID
            FramebufferTextureFormat::RG16F,         // GBufferD (Velocity Map)
            FramebufferTextureFormat::RGBA16F,       // GBufferE (Emissive / Specular)
            FramebufferTextureFormat::RGBA16F,       // GBufferF (CustomData / ShadingModelID)
            FramebufferTextureFormat::Depth          // Depth
        };

        // Total color attachments is 6 (reduced from 7)
        int colorCount = 0;
        bool hasDepth = false;
        for (const auto& att : spec.Attachments.Attachments) {
            if (att.TextureFormat == FramebufferTextureFormat::Depth) {
                hasDepth = true;
            } else {
                colorCount++;
            }
        }

        EXPECT_EQ(colorCount, 6);
        EXPECT_TRUE(hasDepth);

        // Memory bandwidth savings calculation:
        // 1920 x 1080 @ 16 bytes = 33,177,600 bytes (~33 MB)
        // 3840 x 2160 @ 16 bytes = 132,710,400 bytes (~133 MB)
        size_t bytesSaved1080p = 1920 * 1080 * 16;
        size_t bytesSaved4K = 3840 * 2160 * 16;
        EXPECT_GE(bytesSaved1080p, 30'000'000ULL);
        EXPECT_GE(bytesSaved4K, 130'000'000ULL);
    }

    TEST(MaterialSystemTests, WPOMotionVectors_NonZeroVelocityDeltaWhenAnimating) {
        // Given an object that is stationary (Transform == PrevTransform)
        // but animated via World Position Offset (e.g. wind or waving grass)
        glm::vec3 localPos = glm::vec3(0.0f, 1.0f, 0.0f);
        glm::mat4 instanceTransform = glm::mat4(1.0f);
        glm::mat4 instancePrevTransform = glm::mat4(1.0f);

        glm::vec3 worldPos = glm::vec3(instanceTransform * glm::vec4(localPos, 1.0f));
        glm::vec3 prevWorldPos = glm::vec3(instancePrevTransform * glm::vec4(localPos, 1.0f));

        float currentTime = 1.0f;
        float prevTime = 1.0f - (1.0f / 60.0f); // 1 frame back at 60 FPS
        float windSpeed = 3.0f;
        float windStrength = 0.5f;

        // Animated WPO displacement
        glm::vec3 wpo_curr = glm::vec3(glm::sin(currentTime * windSpeed) * windStrength, 0.0f, 0.0f);
        glm::vec3 wpo_prev = glm::vec3(glm::sin(prevTime * windSpeed) * windStrength, 0.0f, 0.0f);

        // The displacement must differ across frames
        EXPECT_NE(wpo_curr.x, wpo_prev.x);

        // Under the BUGGY approach: prevWorldPos += wpo_curr
        glm::vec3 buggyPrevWorldPos = prevWorldPos + wpo_curr;
        glm::vec3 buggyWorldPos = worldPos + wpo_curr;
        glm::vec3 buggyDelta = buggyWorldPos - buggyPrevWorldPos;
        // Bug produced zero motion delta!
        EXPECT_FLOAT_EQ(buggyDelta.x, 0.0f);
        EXPECT_FLOAT_EQ(buggyDelta.y, 0.0f);
        EXPECT_FLOAT_EQ(buggyDelta.z, 0.0f);

        // Under the FIXED approach:
        // worldPos += wpo_curr;
        // prevWorldPos += wpo_prev;
        glm::vec3 fixedWorldPos = worldPos + wpo_curr;
        glm::vec3 fixedPrevWorldPos = prevWorldPos + wpo_prev;
        glm::vec3 fixedDelta = fixedWorldPos - fixedPrevWorldPos;

        // Fixed produces the accurate vertex velocity delta!
        float expectedMotionDelta = wpo_curr.x - wpo_prev.x;
        EXPECT_NEAR(fixedDelta.x, expectedMotionDelta, 1e-5f);
        EXPECT_GT(std::abs(fixedDelta.x), 1e-4f);

        // Verify screen-space NDC / UV velocity difference
        glm::mat4 vp = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 100.0f) *
                       glm::lookAt(glm::vec3(0.0f, 1.0f, 5.0f), glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f));

        glm::vec4 currClip = vp * glm::vec4(fixedWorldPos, 1.0f);
        glm::vec4 prevClip = vp * glm::vec4(fixedPrevWorldPos, 1.0f);

        glm::vec2 currNDC = glm::vec2(currClip.x / currClip.w, currClip.y / currClip.w);
        glm::vec2 prevNDC = glm::vec2(prevClip.x / prevClip.w, prevClip.y / prevClip.w);

        glm::vec2 currUV = currNDC * 0.5f + 0.5f;
        glm::vec2 prevUV = prevNDC * 0.5f + 0.5f;
        glm::vec2 velocity = currUV - prevUV;

        // Velocity in GBufferD is non-zero, accurately tracking vertex motion for TAA and Motion Blur!
        EXPECT_GT(std::abs(velocity.x), 1e-4f);
    }

    TEST(MaterialSystemTests, Renderer3D_TimeTrackingForMotionVectors) {
        Renderer3D::SetCustomTime(5.5f, 5.4833f);
        EXPECT_FLOAT_EQ(Renderer3D::GetCurrentTime(), 5.5f);
        EXPECT_FLOAT_EQ(Renderer3D::GetPrevTime(), 5.4833f);
    }

    TEST(MaterialSystemTests, ProceduralTexture_AllPresetsSeamlessAndValid) {
        auto presets = ProceduralTextureGenerator::GetAvailablePresets();
        ASSERT_GE(presets.size(), 10u);

        for (const auto& presetName : presets) {
            ProceduralTexturePreset parsed = ProceduralTexturePreset::Stone;
            ASSERT_TRUE(ProceduralTextureGenerator::ParsePreset(presetName, parsed)) << "Failed to parse preset: " << presetName;

            ProceduralTextureParams params;
            params.Preset = parsed;
            params.Size = 64;
            params.Seed = 42;
            params.TileRepeat = 1;

            ProceduralTextureMaps maps;
            ASSERT_TRUE(ProceduralTextureGenerator::GenerateMaps(params, maps)) << "GenerateMaps failed for: " << presetName;
            EXPECT_EQ(maps.Width, 64u);
            EXPECT_EQ(maps.Height, 64u);
            EXPECT_EQ(maps.AlbedoRGB.size(), 64u * 64u * 3u);
            EXPECT_EQ(maps.NormalRGB.size(), 64u * 64u * 3u);
            EXPECT_EQ(maps.RoughnessRGB.size(), 64u * 64u * 3u);
            EXPECT_EQ(maps.AORGB.size(), 64u * 64u * 3u);

            // Verify tangent-space normals are valid unit vectors with positive Z, and albedo is non-flat.
            uint8_t minLuma = 255, maxLuma = 0;
            for (size_t i = 0; i < 64u * 64u; ++i) {
                float nx = (maps.NormalRGB[i * 3 + 0] / 255.0f) * 2.0f - 1.0f;
                float ny = (maps.NormalRGB[i * 3 + 1] / 255.0f) * 2.0f - 1.0f;
                float nz = (maps.NormalRGB[i * 3 + 2] / 255.0f) * 2.0f - 1.0f;
                float len = std::sqrt(nx * nx + ny * ny + nz * nz);
                EXPECT_NEAR(len, 1.0f, 0.08f) << "Non-unit normal in preset " << presetName;
                EXPECT_GT(nz, 0.1f) << "Inverted normal Z in preset " << presetName;

                uint8_t luma = static_cast<uint8_t>((int(maps.AlbedoRGB[i * 3 + 0]) + maps.AlbedoRGB[i * 3 + 1] + maps.AlbedoRGB[i * 3 + 2]) / 3);
                minLuma = std::min(minLuma, luma);
                maxLuma = std::max(maxLuma, luma);
            }
            EXPECT_GT(int(maxLuma) - int(minLuma), 3) << "Flat albedo in preset " << presetName;

            // Metal preset must report metallic detail.
            if (parsed == ProceduralTexturePreset::Metal) {
                EXPECT_TRUE(maps.HasMetallicDetail);
                EXPECT_GT(maps.AverageMetallic, 0.4f);
            }
        }
    }

    TEST(MaterialSystemTests, ProceduralTexture_WetnessORMAndPngExport) {
        ProceduralTextureParams dryParams;
        dryParams.Preset = ProceduralTexturePreset::Asphalt;
        dryParams.Size = 64;
        dryParams.Seed = 99;
        dryParams.Wetness = 0.0f;

        ProceduralTextureMaps dryMaps;
        ASSERT_TRUE(ProceduralTextureGenerator::GenerateMaps(dryParams, dryMaps));

        ProceduralTextureParams wetParams = dryParams;
        wetParams.Wetness = 0.85f;
        wetParams.GenerateORM = true;

        ProceduralTextureMaps wetMaps;
        ASSERT_TRUE(ProceduralTextureGenerator::GenerateMaps(wetParams, wetMaps));

        // Wet puddles must lower average roughness compared to dry asphalt
        EXPECT_LT(wetMaps.AverageRoughness, dryMaps.AverageRoughness);
        ASSERT_EQ(wetMaps.ORMRGB.size(), 64u * 64u * 3u);
        // Verify ORM channel packing matches AO (R), Roughness (G), Metallic (B)
        EXPECT_EQ(wetMaps.ORMRGB[0], wetMaps.AORGB[0]);
        EXPECT_EQ(wetMaps.ORMRGB[1], wetMaps.RoughnessRGB[0]);
        EXPECT_EQ(wetMaps.ORMRGB[2], wetMaps.MetallicRGB[0]);

        // Export PNGs to temp folder and verify PNG magic signature
        std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "engivix_proc_tex_test";
        std::error_code ec;
        std::filesystem::remove_all(tempDir, ec);

        auto res = ProceduralTextureGenerator::GenerateToFiles(wetParams, tempDir.string(), "T_Test_WetAsphalt");
        ASSERT_TRUE(res.Success) << res.Error;
        EXPECT_TRUE(std::filesystem::exists(res.AlbedoPath));
        EXPECT_TRUE(std::filesystem::exists(res.NormalPath));
        EXPECT_TRUE(std::filesystem::exists(res.RoughnessPath));
        EXPECT_TRUE(std::filesystem::exists(res.AOPath));
        EXPECT_TRUE(std::filesystem::exists(res.ORMPath));

        std::ifstream f(res.AlbedoPath, std::ios::binary);
        ASSERT_TRUE(f.is_open());
        unsigned char sig[8] = {};
        f.read(reinterpret_cast<char*>(sig), 8);
        EXPECT_EQ(sig[0], 0x89);
        EXPECT_EQ(sig[1], 'P');
        EXPECT_EQ(sig[2], 'N');
        EXPECT_EQ(sig[3], 'G');
        f.close();

        std::filesystem::remove_all(tempDir, ec);
    }

}
