#include "Engivix/Renderer/Shader.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "ShaderPreprocessor.h"
#include <glm/gtc/type_ptr.hpp>
#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <filesystem>
#include <unordered_set>
#include <array>
#include <string_view>

namespace Engivix {

    namespace {
        constexpr uint64_t kFNV1aOffsetBasis = 14695981039346656037ULL;
        constexpr uint64_t kFNV1aPrime       = 1099511628211ULL;

        constexpr uint64_t HashAppend(uint64_t hash, std::string_view str) noexcept
        {
            for (char c : str) {
                hash ^= static_cast<uint64_t>(static_cast<unsigned char>(c));
                hash *= kFNV1aPrime;
            }
            return hash;
        }

        bool BindShaderBlocks(unsigned int programID, bool* outHasInstanceBlock = nullptr) {
            unsigned int cameraIdx = GraphicsAPI::GetUniformBlockIndex(programID, "CameraBlock");
            if (cameraIdx != 0xFFFFFFFF) GraphicsAPI::UniformBlockBinding(programID, cameraIdx, 0);

            unsigned int lightIdx = GraphicsAPI::GetUniformBlockIndex(programID, "LightBlock");
            if (lightIdx != 0xFFFFFFFF) GraphicsAPI::UniformBlockBinding(programID, lightIdx, 1);

            unsigned int skyIdx = GraphicsAPI::GetUniformBlockIndex(programID, "SkyBlock");
            if (skyIdx != 0xFFFFFFFF) GraphicsAPI::UniformBlockBinding(programID, skyIdx, 2);

            unsigned int instMatIdx = GraphicsAPI::GetUniformBlockIndex(programID, "InstanceMaterialBlock");
            if (instMatIdx != 0xFFFFFFFF) {
                GraphicsAPI::UniformBlockBinding(programID, instMatIdx, 4);
                if (outHasInstanceBlock) *outHasInstanceBlock = true;
            } else if (outHasInstanceBlock) {
                *outHasInstanceBlock = false;
            }

            unsigned int matIdx = GraphicsAPI::GetUniformBlockIndex(programID, "MaterialBlock");
            if (matIdx != 0xFFFFFFFF) {
                GraphicsAPI::UniformBlockBinding(programID, matIdx, 3);
                return true;
            }
            return false;
        }

        void AnalyzeShaderSourceComplexity(std::string_view fragmentSource, int& outInstructions, int& outSamplers) {
            int fsInstructions = 24; // Base fragment overhead
            int fsSamplers = 0;

            auto countOccurrences = [&](std::string_view token) -> int {
                int count = 0;
                size_t pos = 0;
                while ((pos = fragmentSource.find(token, pos)) != std::string_view::npos) {
                    ++count;
                    pos += token.size();
                }
                return count;
            };

            const int texCount = countOccurrences("texture(") + countOccurrences("textureLod(");
            const int fetchCount = countOccurrences("texelFetch(");
            fsSamplers += texCount + fetchCount;
            fsInstructions += texCount * 16 + fetchCount * 12;

            static constexpr std::array<std::string_view, 8> kTransFunctions = {
                "pow(", "sin(", "cos(", "tan(", "exp(", "log(", "sqrt(", "inversesqrt("
            };
            for (std::string_view fn : kTransFunctions) {
                fsInstructions += countOccurrences(fn) * 5;
            }

            static constexpr std::array<std::string_view, 5> kVecFunctions = {
                "dot(", "cross(", "normalize(", "reflect(", "refract("
            };
            for (std::string_view fn : kVecFunctions) {
                fsInstructions += countOccurrences(fn) * 4;
            }

            static constexpr std::array<std::string_view, 3> kMathFunctions = {
                "mix(", "clamp(", "smoothstep("
            };
            for (std::string_view fn : kMathFunctions) {
                fsInstructions += countOccurrences(fn) * 2;
            }

            fsInstructions += countOccurrences("discard;") * 15;

            outInstructions = fsInstructions;
            outSamplers = fsSamplers;
        }
    }

    Shader::Shader(const std::string& filepath)
        : m_FilePath(filepath), m_RendererID(0), m_IsLoaded(false), m_IsErrorFallback(false),
          m_EstimatedInstructionCount(0), m_TextureSamplerCount(0)
    {
        m_Alive = std::make_shared<bool>(true);
        Reload();
    }

    Shader::Shader(const std::string& vertexSrc, const std::string& fragmentSrc)
        : m_RendererID(0), m_IsLoaded(false), m_IsErrorFallback(false),
          m_EstimatedInstructionCount(0), m_TextureSamplerCount(0)
    {
        if (!GraphicsAPI::GetImpl()) return;

        AnalyzeShaderSourceComplexity(fragmentSrc, m_EstimatedInstructionCount, m_TextureSamplerCount);

        unsigned int vs = CompileShader(GL_VERTEX_SHADER, vertexSrc);
        unsigned int fs = CompileShader(GL_FRAGMENT_SHADER, fragmentSrc);

        if (vs == 0 || fs == 0)
        {
            if (vs != 0) GraphicsAPI::DeleteShader(vs);
            if (fs != 0) GraphicsAPI::DeleteShader(fs);
            LoadErrorFallbackShader("Embedded shader stage compilation failed");
            return;
        }

        m_RendererID = GraphicsAPI::CreateProgram();
        if (m_RendererID == 0)
        {
            GraphicsAPI::DeleteShader(vs);
            GraphicsAPI::DeleteShader(fs);
            LoadErrorFallbackShader("GraphicsAPI::CreateProgram failed");
            return;
        }

        GraphicsAPI::AttachShader(m_RendererID, vs);
        GraphicsAPI::AttachShader(m_RendererID, fs);
        GraphicsAPI::LinkProgram(m_RendererID);

        int isLinked = 0;
        GraphicsAPI::GetProgramiv(m_RendererID, GL_LINK_STATUS, &isLinked);
        if (isLinked == GL_FALSE)
        {
            int maxLength = 0;
            GraphicsAPI::GetProgramiv(m_RendererID, GL_INFO_LOG_LENGTH, &maxLength);
            int bufSize = maxLength > 0 ? maxLength : 4096;
            std::vector<char> infoLog(bufSize);
            GraphicsAPI::GetProgramInfoLog(m_RendererID, bufSize, nullptr, infoLog.data());
            infoLog[bufSize - 1] = '\0';
            
            GraphicsAPI::DeleteProgram(m_RendererID);
            m_RendererID = 0;
            GraphicsAPI::DeleteShader(vs);
            GraphicsAPI::DeleteShader(fs);

            ENG_CORE_ERROR("Shader linking failed: {0}", infoLog.data());
            LoadErrorFallbackShader(std::string("Embedded shader linking failed: ") + infoLog.data());
            return;
        }

        GraphicsAPI::DeleteShader(vs);
        GraphicsAPI::DeleteShader(fs);

        m_HasMaterialBlock = BindShaderBlocks(m_RendererID, &m_HasInstanceMaterialBlock);
        m_IsLoaded = true;
        m_IsErrorFallback = false;
    }

    Shader::~Shader()
    {
        if (m_Alive) {
            *m_Alive = false;
        }
        if (m_RendererID && GraphicsAPI::GetImpl())
            GraphicsAPI::DeleteProgram(m_RendererID);
    }

    void Shader::Reload(bool async)
    {
        if (m_FilePath.empty()) {
            ENG_CORE_WARN("Cannot reload shader without a filepath.");
            return;
        }

        // Keep previous valid shader bound during async hot-reload until new program links
        if (m_RendererID == 0) {
            m_IsLoaded = false;
        }

        if (async && Service<TaskScheduler>::IsRegistered()) {
            // Asynchronously preprocess on low-priority background thread
            TaskScheduler::Get().Enqueue([this, filepath = m_FilePath, alive = m_Alive]() {
                ShaderSource source = ShaderPreprocessor::Preprocess(filepath);
                if (source.VertexSource.empty() && source.FragmentSource.empty()) {
                     ENG_CORE_ERROR("Preprocess failed asynchronously for shader: {0}", filepath);
                     TaskScheduler::Get().EnqueueMainThread([this, filepath, alive]() {
                         if (!*alive) return;
                         LoadErrorFallbackShader("Preprocess failed asynchronously for: " + filepath);
                     });
                     return;
                }

                if (!*alive) return;

                // Dispatch compilation and linking to Main Thread
                TaskScheduler::Get().EnqueueMainThread([this, source = std::move(source), alive]() {
                    if (!*alive) return;

                    CompileAndLink(source);
                });
            });
        } else {
            ShaderSource source = ShaderPreprocessor::Preprocess(m_FilePath);
            if (source.VertexSource.empty() && source.FragmentSource.empty()) {
                ENG_CORE_ERROR("Preprocess failed for shader: {0}", m_FilePath);
                LoadErrorFallbackShader("Preprocess failed for: " + m_FilePath);
                return;
            }

            CompileAndLink(source);
        }
    }

    void Shader::CompileAndLink(const ShaderSource& source) {
        if (!GraphicsAPI::GetImpl()) {
            return;
        }

        // Generate unique driver-specific shader hash without concatenating full sources
        const char* vendor = glGetString ? reinterpret_cast<const char*>(glGetString(GL_VENDOR)) : nullptr;
        const char* renderer = glGetString ? reinterpret_cast<const char*>(glGetString(GL_RENDERER)) : nullptr;
        const char* version = glGetString ? reinterpret_cast<const char*>(glGetString(GL_VERSION)) : nullptr;

        uint64_t sourceHash = kFNV1aOffsetBasis;
        sourceHash = HashAppend(sourceHash, source.VertexSource);
        sourceHash = HashAppend(sourceHash, "\n");
        sourceHash = HashAppend(sourceHash, source.FragmentSource);
        sourceHash = HashAppend(sourceHash, "\n");
        if (vendor) sourceHash = HashAppend(sourceHash, vendor);
        sourceHash = HashAppend(sourceHash, " | ");
        if (renderer) sourceHash = HashAppend(sourceHash, renderer);
        sourceHash = HashAppend(sourceHash, " | ");
        if (version) sourceHash = HashAppend(sourceHash, version);

        std::filesystem::path cachePath;
        try {
            std::filesystem::path physicalPath = VFS::Resolve(m_FilePath);
            std::filesystem::path cacheDir = physicalPath.parent_path() / "cache";
            cachePath = cacheDir / (std::to_string(sourceHash) + ".bin");
        } catch (const std::exception& e) {
            ENG_CORE_WARN("Failed to resolve shader cache path for {0}: {1}", m_FilePath, e.what());
        }

        // Binary shader caching disabled for OpenGL driver stability (prevents corrupt sampler arrays like u_Textures[32])
        constexpr bool s_EnableShaderBinaryCache = false;
        bool loadedFromCache = false;
        unsigned int newRendererID = 0;

        // Try loading from shader cache
        if (s_EnableShaderBinaryCache && !cachePath.empty() && std::filesystem::exists(cachePath)) {
            std::ifstream in(cachePath, std::ios::binary);
            if (in) {
                unsigned int binaryFormat = 0;
                int binaryLength = 0;
                in.read(reinterpret_cast<char*>(&binaryFormat), sizeof(binaryFormat));
                in.read(reinterpret_cast<char*>(&binaryLength), sizeof(binaryLength));

                if (in && binaryLength > 0 && binaryLength < 50 * 1024 * 1024) {
                    std::vector<char> binaryData(binaryLength);
                    in.read(binaryData.data(), binaryLength);

                    if (in) {
                        newRendererID = GraphicsAPI::CreateProgram();
                        GraphicsAPI::ProgramBinary(newRendererID, binaryFormat, binaryData.data(), binaryLength);

                        int isLinked = 0;
                        GraphicsAPI::GetProgramiv(newRendererID, GL_LINK_STATUS, &isLinked);
                        if (isLinked == GL_TRUE) {
                            loadedFromCache = true;
                            ENG_CORE_INFO("Loaded shader from cache: {0} (Hash: {1})", m_FilePath, sourceHash);
                        } else {
                            ENG_CORE_WARN("Shader cache link failed for {0}, falling back to compilation.", m_FilePath);
                            GraphicsAPI::DeleteProgram(newRendererID);
                            newRendererID = 0;
                        }
                    }
                }
            }
        }

        // Fallback to compilation from source
        if (!loadedFromCache) {
            unsigned int vs = CompileShader(GL_VERTEX_SHADER, source.VertexSource);
            unsigned int fs = CompileShader(GL_FRAGMENT_SHADER, source.FragmentSource);

            if (vs == 0 || fs == 0) {
                if (vs != 0) GraphicsAPI::DeleteShader(vs);
                if (fs != 0) GraphicsAPI::DeleteShader(fs);
                LoadErrorFallbackShader("Shader compilation failed (vertex or fragment syntax error)");
                return;
            }

            newRendererID = GraphicsAPI::CreateProgram();
            if (newRendererID == 0) {
                GraphicsAPI::DeleteShader(vs);
                GraphicsAPI::DeleteShader(fs);
                LoadErrorFallbackShader("GraphicsAPI::CreateProgram returned 0");
                return;
            }

            GraphicsAPI::ProgramParameteri(newRendererID, GL_PROGRAM_BINARY_RETRIEVABLE_HINT, GL_TRUE);

            GraphicsAPI::AttachShader(newRendererID, vs);
            GraphicsAPI::AttachShader(newRendererID, fs);
            GraphicsAPI::LinkProgram(newRendererID);

            int isLinked = 0;
            GraphicsAPI::GetProgramiv(newRendererID, GL_LINK_STATUS, &isLinked);
            if (isLinked == GL_FALSE)
            {
                int maxLength = 0;
                GraphicsAPI::GetProgramiv(newRendererID, GL_INFO_LOG_LENGTH, &maxLength);
                int bufSize = maxLength > 0 ? maxLength : 4096;
                std::vector<char> infoLog(bufSize);
                GraphicsAPI::GetProgramInfoLog(newRendererID, bufSize, nullptr, infoLog.data());
                infoLog[bufSize - 1] = '\0';
                
                GraphicsAPI::DeleteProgram(newRendererID);
                GraphicsAPI::DeleteShader(vs);
                GraphicsAPI::DeleteShader(fs);

                ENG_CORE_ERROR("Shader reloading failed (linking): {0}", infoLog.data());
                LoadErrorFallbackShader(std::string("Shader linking failed: ") + infoLog.data());
                return;
            }

            GraphicsAPI::DeleteShader(vs);
            GraphicsAPI::DeleteShader(fs);

            // Successfully linked, retrieve and cache the binary
            if (s_EnableShaderBinaryCache && !cachePath.empty()) {
                int binaryLength = 0;
                GraphicsAPI::GetProgramiv(newRendererID, GL_PROGRAM_BINARY_LENGTH, &binaryLength);
                if (binaryLength > 0) {
                    std::vector<char> binaryData(binaryLength);
                    unsigned int binaryFormat = 0;
                    GraphicsAPI::GetProgramBinary(newRendererID, binaryLength, nullptr, &binaryFormat, binaryData.data());

                    try {
                        std::filesystem::create_directories(cachePath.parent_path());
                        std::ofstream out(cachePath, std::ios::binary);
                        if (out) {
                            out.write(reinterpret_cast<const char*>(&binaryFormat), sizeof(binaryFormat));
                            out.write(reinterpret_cast<const char*>(&binaryLength), sizeof(binaryLength));
                            out.write(binaryData.data(), binaryLength);
                            ENG_CORE_INFO("Saved shader binary cache for: {0} (Hash: {1})", m_FilePath, sourceHash);
                        } else {
                            ENG_CORE_WARN("Failed to write shader cache file: {0}", cachePath.string());
                        }
                    } catch (const std::exception& e) {
                        ENG_CORE_WARN("Failed to save shader binary cache for {0}: {1}", m_FilePath, e.what());
                    }
                }
            }
        }

        if (m_RendererID != 0) {
            GraphicsAPI::DeleteProgram(m_RendererID);
        }
        m_RendererID = newRendererID;
        m_UniformLocationCache.clear();
        m_IsLoaded = true;
        m_IsErrorFallback = false;

        m_HasMaterialBlock = BindShaderBlocks(m_RendererID, &m_HasInstanceMaterialBlock);
        AnalyzeShaderSourceComplexity(source.FragmentSource, m_EstimatedInstructionCount, m_TextureSamplerCount);
        
        ENG_CORE_INFO("Successfully loaded shader: {0} (~{1} instructions, {2} samplers)", m_FilePath, m_EstimatedInstructionCount, m_TextureSamplerCount);
    }

    void Shader::LoadErrorFallbackShader(const std::string& reason)
    {
        m_IsErrorFallback = true;
        m_IsLoaded = true;
        m_UniformLocationCache.clear();
        m_EstimatedInstructionCount = 10;
        m_TextureSamplerCount = 0;

        if (!GraphicsAPI::GetImpl()) {
            return;
        }

        if (m_RendererID != 0) {
            GraphicsAPI::DeleteProgram(m_RendererID);
            m_RendererID = 0;
        }

        static const std::string s_ErrorVS =
            "#version 330 core\n"
            "layout(location = 0) in vec3 a_Position;\n"
            "layout(location = 1) in vec3 a_Normal;\n"
            "layout(location = 2) in vec2 a_TexCoord;\n"
            "layout(location = 3) in vec3 a_Tangent;\n"
            "layout(location = 4) in vec3 a_Bitangent;\n"
            "layout(location = 5) in mat4 a_InstanceTransform;\n"
            "layout(location = 9) in int a_InstanceEntityID;\n"
            "\n"
            "layout(std140) uniform CameraBlock {\n"
            "    mat4 u_ViewProjection;\n"
            "    mat4 u_View;\n"
            "    mat4 u_Projection;\n"
            "    mat4 u_InvViewProjection;\n"
            "    mat4 u_PrevViewProjection;\n"
            "    mat4 u_UnjitteredViewProjection;\n"
            "    mat4 u_PrevUnjitteredViewProjection;\n"
            "    vec4 u_CameraPos;\n"
            "};\n"
            "\n"
            "uniform mat4 u_ViewProjFallback;\n"
            "uniform mat4 u_Transform;\n"
            "\n"
            "out vec3 v_WorldPos;\n"
            "out vec3 v_Normal;\n"
            "out vec2 v_TexCoord;\n"
            "flat out int v_EntityID;\n"
            "\n"
            "void main() {\n"
            "    mat4 model = (a_InstanceTransform[3][3] != 0.0) ? a_InstanceTransform : ((u_Transform[3][3] != 0.0) ? u_Transform : mat4(1.0));\n"
            "    vec4 worldPos = model * vec4(a_Position, 1.0);\n"
            "    v_WorldPos = worldPos.xyz;\n"
            "    mat3 normalMatrix = mat3(transpose(inverse(model)));\n"
            "    v_Normal = normalize(normalMatrix * a_Normal);\n"
            "    v_TexCoord = a_TexCoord;\n"
            "    v_EntityID = (a_InstanceTransform[3][3] != 0.0) ? a_InstanceEntityID : -1;\n"
            "    mat4 vp = (u_ViewProjection[3][3] != 0.0 || u_ViewProjection[0][0] != 0.0) ? u_ViewProjection : u_ViewProjFallback;\n"
            "    if (vp[3][3] == 0.0 && vp[0][0] == 0.0) {\n"
            "        vp = mat4(1.0);\n"
            "    }\n"
            "    gl_Position = vp * worldPos;\n"
            "}\n";

        static const std::string s_ErrorFS =
            "#version 330 core\n"
            "layout(location = 0) out vec4 FragColor;\n"
            "layout(location = 1) out int o_EntityID;\n"
            "\n"
            "in vec3 v_WorldPos;\n"
            "in vec3 v_Normal;\n"
            "in vec2 v_TexCoord;\n"
            "flat in int v_EntityID;\n"
            "\n"
            "void main() {\n"
            "    vec2 uv = v_TexCoord * 16.0;\n"
            "    if (length(v_TexCoord) < 0.0001) {\n"
            "        vec3 absN = abs(v_Normal);\n"
            "        if (absN.x > absN.y && absN.x > absN.z) {\n"
            "            uv = v_WorldPos.yz * 4.0;\n"
            "        } else if (absN.y > absN.z) {\n"
            "            uv = v_WorldPos.xz * 4.0;\n"
            "        } else {\n"
            "            uv = v_WorldPos.xy * 4.0;\n"
            "        }\n"
            "    }\n"
            "    vec2 check = floor(uv);\n"
            "    float pattern = mod(check.x + check.y, 2.0);\n"
            "    vec3 magentaBright = vec3(1.0, 0.0, 1.0);\n"
            "    vec3 magentaDark   = vec3(0.08, 0.0, 0.08);\n"
            "    vec3 checkerColor  = mix(magentaDark, magentaBright, pattern);\n"
            "    vec3 lightDir = normalize(vec3(0.4, 0.8, 0.5));\n"
            "    float ndotl = max(dot(normalize(v_Normal), lightDir), 0.0);\n"
            "    float diffuse = 0.45 + 0.55 * ndotl;\n"
            "    FragColor = vec4(checkerColor * diffuse, 1.0);\n"
            "    o_EntityID = v_EntityID;\n"
            "}\n";

        unsigned int vs = CompileShader(GL_VERTEX_SHADER, s_ErrorVS);
        unsigned int fs = CompileShader(GL_FRAGMENT_SHADER, s_ErrorFS);

        if (vs != 0 && fs != 0) {
            m_RendererID = GraphicsAPI::CreateProgram();
            if (m_RendererID != 0) {
                GraphicsAPI::AttachShader(m_RendererID, vs);
                GraphicsAPI::AttachShader(m_RendererID, fs);
                GraphicsAPI::LinkProgram(m_RendererID);

                int isLinked = 0;
                GraphicsAPI::GetProgramiv(m_RendererID, GL_LINK_STATUS, &isLinked);
                if (isLinked == GL_FALSE) {
                    GraphicsAPI::DeleteProgram(m_RendererID);
                    m_RendererID = 0;
                    ENG_CORE_ERROR("Critical: Error Fallback Shader failed to link!");
                } else {
                    m_HasMaterialBlock = BindShaderBlocks(m_RendererID, &m_HasInstanceMaterialBlock);
                }
            }
            GraphicsAPI::DeleteShader(vs);
            GraphicsAPI::DeleteShader(fs);
        } else {
            if (vs != 0) GraphicsAPI::DeleteShader(vs);
            if (fs != 0) GraphicsAPI::DeleteShader(fs);
            ENG_CORE_ERROR("Critical: Error Fallback Shader failed to compile!");
        }

        ENG_CORE_WARN("Shader '{0}' fell back to Magenta Error Shader. Reason: {1}", 
            m_FilePath.empty() ? "Embedded Source" : m_FilePath, reason);
    }

    unsigned int Shader::CompileShader(unsigned int type, const std::string& source)
    {
        if (source.empty() || !GraphicsAPI::GetImpl()) return 0;

        unsigned int id = GraphicsAPI::CreateShader(type);
        if (id == 0) return 0;

        const char* src = source.c_str();
        GraphicsAPI::ShaderSource(id, 1, &src, nullptr);
        GraphicsAPI::CompileShader(id);

        int isCompiled = 0;
        GraphicsAPI::GetShaderiv(id, GL_COMPILE_STATUS, &isCompiled);
        if (isCompiled == GL_FALSE)
        {
            int maxLength = 0;
            GraphicsAPI::GetShaderiv(id, GL_INFO_LOG_LENGTH, &maxLength);
            int bufSize = maxLength > 0 ? maxLength : 4096;
            std::vector<char> infoLog(bufSize);
            GraphicsAPI::GetShaderInfoLog(id, bufSize, nullptr, infoLog.data());
            infoLog[bufSize - 1] = '\0';
            GraphicsAPI::DeleteShader(id);

            ENG_CORE_ERROR("{0} shader compilation failed for '{1}': {2}", 
                (type == GL_VERTEX_SHADER ? "Vertex" : "Fragment"), m_FilePath.empty() ? "Embedded Source" : m_FilePath, infoLog.data());
            return 0;
        }

        return id;
    }

    void Shader::Bind() const
    {
        if (m_IsLoaded && m_RendererID != 0 && GraphicsAPI::GetImpl())
            GraphicsAPI::UseProgram(m_RendererID);
    }

    void Shader::Unbind() const
    {
        if (GraphicsAPI::GetImpl())
            GraphicsAPI::UseProgram(0);
    }

    int Shader::GetUniformLocation(const std::string& name) const
    {
        auto it = m_UniformLocationCache.find(name);
        if (it != m_UniformLocationCache.end())
            return it->second;

        if (m_RendererID == 0 || !GraphicsAPI::GetImpl())
            return -1;

        int location = GraphicsAPI::GetUniformLocation(m_RendererID, name.c_str());
        if (location == -1 && name.find('[') == std::string::npos) {
            // For GLSL array uniforms (e.g. u_Textures), OpenGL spec requires querying u_Textures[0]
            std::string arrayName = name + "[0]";
            location = GraphicsAPI::GetUniformLocation(m_RendererID, arrayName.c_str());
        }

        if (location == -1) {
            if (m_IsErrorFallback) {
                // Silently ignore missing uniforms on fallback error shaders
                m_UniformLocationCache[name] = -1;
                return -1;
            }

            // Quietly ignore missing common engine uniforms that might be optimized out or missing in custom shaders
            static const std::unordered_set<std::string_view> engineUniforms = {
                // Always-bound engine globals (may be optimized out by the driver)
                "u_LightSpaceMatrix", "u_View", "u_Projection", "u_ViewProjection", "u_CameraPos",
                "u_Time", "u_PrevTime", "u_ReflectionProbe",
                "u_ShadowMap", "u_ShadowEnabled",
                "u_ShadowMap0", "u_ShadowMap1", "u_ShadowMap2", "u_ShadowMap3",
                "u_ShadowMaps", "u_ShadowMaps[0]", "u_ShadowMaps[1]", "u_ShadowMaps[2]", "u_ShadowMaps[3]",
                "u_PointShadowMaps", "u_PointShadowMaps[0]", "u_PointShadowMaps[1]", "u_PointShadowMaps[2]", "u_PointShadowMaps[3]",
                // Material & geometry-pass uniforms absent or optimized out in custom/deferred shaders
                "u_Unlit", "u_TonemapOutput", "u_AlbedoColor", "u_EmissiveColor", "u_Opacity",
                "u_Metallic", "u_Roughness", "u_Specular", "u_NormalScale", "u_EmissiveIntensity",
                "u_UVScale", "u_UVOffset", "u_TwoSided", "u_BlendMode", "u_OpacityMaskClipValue",
                "u_ShadingModel", "u_SubsurfaceColor", "u_ClearCoat", "u_ClearCoatRoughness",
                "u_AlbedoMap", "u_NormalMap", "u_MetallicMap", "u_RoughnessMap", "u_AOMap", "u_EmissiveMap", "u_ORMMap", "u_OpacityMaskMap",
                "u_UseAlbedoMap", "u_UseNormalMap", "u_UseMetallicMap", "u_UseRoughnessMap", "u_UseAOMap", "u_UseEmissiveMap", "u_UseORMMap", "u_UseOpacityMaskMap",
                // Deferred lighting / TAA / shadow uniforms absent in forward / geometry shaders
                "u_CurrentInvVP", "u_PrevVP", "u_GBufferC", "u_GBufferF", "u_InvView", "u_SceneDepth",
                // Depth PrePass and Shadow Pass material & WPO uniforms
                "u_WorldPositionOffset", "u_WindStrength", "u_WindSpeed", "u_HasAlbedoMap", "u_IsMasked", "u_ShadowPass"
            };
            if (engineUniforms.find(name) == engineUniforms.end()) {
                ENG_CORE_WARN("Warning: uniform '{0}' doesn't exist!", name);
            }
        }

        m_UniformLocationCache[name] = location;
        return location;
    }

    void Shader::SetMat4(const std::string& name, const glm::mat4& matrix)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl())
            GraphicsAPI::UniformMatrix4fv(loc, 1, GL_FALSE, glm::value_ptr(matrix));
    }

    void Shader::SetMat4Array(const std::string& name, const glm::mat4* values, uint32_t count)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl() && values && count > 0)
            GraphicsAPI::UniformMatrix4fv(loc, (GLsizei)count, GL_FALSE, glm::value_ptr(values[0]));
    }

    void Shader::SetFloat4(const std::string& name, float v0, float v1, float v2, float v3)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl())
            GraphicsAPI::Uniform4f(loc, v0, v1, v2, v3);
    }

    void Shader::SetFloat3(const std::string& name, float v0, float v1, float v2)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl())
            GraphicsAPI::Uniform3f(loc, v0, v1, v2);
    }

    void Shader::SetFloat2(const std::string& name, float v0, float v1)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl())
            GraphicsAPI::Uniform2f(loc, v0, v1);
    }

    void Shader::SetFloat(const std::string& name, float value)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl())
            GraphicsAPI::Uniform1f(loc, value);
    }

    void Shader::SetInt(const std::string& name, int value)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl())
            GraphicsAPI::Uniform1i(loc, value);
    }

    void Shader::SetIntArray(const std::string& name, int* values, uint32_t count)
    {
        int loc = GetUniformLocation(name);
        if (loc != -1 && GraphicsAPI::GetImpl() && values && count > 0)
            GraphicsAPI::Uniform1iv(loc, static_cast<GLsizei>(count), values);
    }
}
