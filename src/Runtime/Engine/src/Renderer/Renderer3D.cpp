#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/DrawCommand.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/RenderPipeline.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Application.h"
#include <glm/gtc/matrix_transform.hpp>
#include <GLFW/glfw3.h>
#include <algorithm>

namespace Engivix {

    std::unique_ptr<Renderer3D::Renderer3DData> Renderer3D::s_Data = nullptr;

    namespace {
        template<typename CreateFn>
        Ref<Mesh> ResolvePrimitiveMesh(Ref<Mesh>* activeSlot, WeakRef<Mesh>& fallbackWeak, CreateFn&& creator) {
            if (activeSlot && *activeSlot) {
                return *activeSlot;
            }
            static std::mutex s_PrimitiveFallbackMutex;
            std::lock_guard<std::mutex> lock(s_PrimitiveFallbackMutex);
            Ref<Mesh> shared = fallbackWeak.Lock();
            if (!shared) {
                shared = creator();
                fallbackWeak = shared;
            }
            return shared;
        }

        WeakRef<Mesh> s_FallbackCubeMesh;
        WeakRef<Mesh> s_FallbackSphereMesh;
        WeakRef<Mesh> s_FallbackConeMesh;
        WeakRef<Mesh> s_FallbackCylinderMesh;
        WeakRef<Mesh> s_FallbackTorusMesh;
        WeakRef<Mesh> s_FallbackGizmoTorusMesh;
    }

    Ref<Mesh> Renderer3D::GetCubeMesh() {
        return ResolvePrimitiveMesh(s_Data ? &s_Data->CubeMesh : nullptr, s_FallbackCubeMesh, []() { return Mesh::CreateCube(); });
    }

    Ref<Mesh> Renderer3D::GetSphereMesh() {
        return ResolvePrimitiveMesh(s_Data ? &s_Data->SphereMesh : nullptr, s_FallbackSphereMesh, []() { return Mesh::CreateSphere(); });
    }

    Ref<Mesh> Renderer3D::GetConeMesh() {
        return ResolvePrimitiveMesh(s_Data ? &s_Data->ConeMesh : nullptr, s_FallbackConeMesh, []() { return Mesh::CreateCone(); });
    }

    Ref<Mesh> Renderer3D::GetCylinderMesh() {
        return ResolvePrimitiveMesh(s_Data ? &s_Data->CylinderMesh : nullptr, s_FallbackCylinderMesh, []() { return Mesh::CreateCylinder(); });
    }

    Ref<Mesh> Renderer3D::GetTorusMesh() {
        return ResolvePrimitiveMesh(s_Data ? &s_Data->TorusMesh : nullptr, s_FallbackTorusMesh, []() { return Mesh::CreateTorus(); });
    }

    Ref<Mesh> Renderer3D::GetGizmoTorusMesh() {
        return ResolvePrimitiveMesh(s_Data ? &s_Data->GizmoTorusMesh : nullptr, s_FallbackGizmoTorusMesh, []() { return Mesh::CreateGizmoTorus(); });
    }

    void MaterialData::SetDefaults() {
        Parameters.clear();
        BlendMode = EBlendMode::Opaque;
        ShadingModel = EShadingModel::DefaultLit;
        TwoSided = false;
        InstructionCount = 0;
        TextureCount = 0;
        SetColor("AlbedoColor", {1.0f, 1.0f, 1.0f, 1.0f});
        SetVector3("EmissiveColor", {0.0f, 0.0f, 0.0f});
        SetScalar("EmissiveIntensity", 1.0f);
        SetScalar("Opacity", 1.0f);
        SetScalar("OpacityMaskClipValue", 0.3333f);
        SetScalar("Metallic", 0.0f);
        SetScalar("Roughness", 0.6f);
        SetScalar("Specular", 0.5f);
        SetScalar("NormalScale", 1.0f);
        SetVector2("UVScale", {1.0f, 1.0f});
        SetVector2("UVOffset", {0.0f, 0.0f});
        SetVector3("SubsurfaceColor", {1.0f, 0.8f, 0.6f});
        SetScalar("ClearCoat", 0.0f);
        SetScalar("ClearCoatRoughness", 0.04f);
        SetTexture("AlbedoMap", Renderer3D::GetDefaultGridTextureHandle());
        SetTexture("NormalMap", 0);
        SetTexture("MetallicMap", 0);
        SetTexture("RoughnessMap", 0);
        SetTexture("AOMap", 0);
        SetTexture("EmissiveMap", 0);
        SetTexture("ORMMap", 0);
    }

    MaterialAsset::MaterialAsset(const MaterialAsset& other) {
        *this = other;
    }

    MaterialAsset& MaterialAsset::operator=(const MaterialAsset& other) {
        if (this == &other) return *this;
        Handle = other.Handle;
        Properties = other.Properties;
        PropertyOverrides = other.PropertyOverrides;
        Data = other.Data;
        ShaderHandle = other.ShaderHandle;
        ParentMaterial = other.ParentMaterial;
        Revision = other.Revision;
        ParameterLayout = other.ParameterLayout;
        StaticKey = other.StaticKey;
        CompiledHLSL = other.CompiledHLSL;

        m_RenderProxy = {};
        m_ResolvedEffectiveMaterial.reset();
        m_ProxyMutex = std::make_unique<std::mutex>();
        return *this;
    }

    size_t MaterialAsset::GetMemoryUsage() const {
        size_t mem = sizeof(MaterialAsset) + Data.Parameters.size() * 64ULL;
        if (m_RenderProxy.IsValid) {
            mem += sizeof(MaterialRenderProxy) + m_RenderProxy.Data.Parameters.size() * 64ULL + m_RenderProxy.ParameterBuffer.size();
        }
        return mem;
    }

    void MaterialAsset::InvalidateRenderProxy() {
        if (!m_ProxyMutex) {
            m_ProxyMutex = std::make_unique<std::mutex>();
        }
        std::lock_guard<std::mutex> lock(*m_ProxyMutex);
        m_RenderProxy.IsValid = false;
        m_ResolvedEffectiveMaterial.reset();
    }

    uint32_t MaterialAsset::GetEffectiveRevision(int maxDepth) const {
        uint32_t effectiveRev = Revision;
        if (ParentMaterial != 0 && maxDepth > 0) {
            auto parent = AssetManager::GetMaterial(ParentMaterial);
            if (parent) {
                effectiveRev = (effectiveRev * 397) ^ parent->GetEffectiveRevision(maxDepth - 1);
            }
        }
        return effectiveRev;
    }

    AssetHandle MaterialAsset::GetShaderHandle(int maxDepth) const {
        if (ParentMaterial != 0 && maxDepth > 0) {
            auto parent = AssetManager::GetMaterial(ParentMaterial);
            if (parent) {
                AssetHandle parentShader = parent->GetShaderHandle(maxDepth - 1);
                if (parentShader != 0) return parentShader;
            }
        }
        return ShaderHandle;
    }

    MaterialAsset MaterialAsset::ResolveMaterialHierarchy(int maxDepth) const {
        if (ParentMaterial != 0 && maxDepth > 0) {
            auto parent = AssetManager::GetMaterial(ParentMaterial);
            if (parent) {
                MaterialAsset effectiveParent = parent->GetEffectiveMaterial(maxDepth - 1);
                return MergeMaterial(effectiveParent, *this);
            }
        }
        return *this;
    }

    const MaterialRenderProxy& MaterialAsset::GetRenderProxy() const {
        if (!m_ProxyMutex) {
            static std::mutex s_FallbackInitMutex;
            std::lock_guard<std::mutex> fallbackLock(s_FallbackInitMutex);
            if (!m_ProxyMutex) {
                m_ProxyMutex = std::make_unique<std::mutex>();
            }
        }
        std::lock_guard<std::mutex> lock(*m_ProxyMutex);
        uint32_t currentRev = GetEffectiveRevision();
        if (!m_RenderProxy.IsValid || m_RenderProxy.EffectiveRevision != currentRev) {
            MaterialAsset effective = ResolveMaterialHierarchy();
            m_RenderProxy.EffectiveRevision = currentRev;
            m_RenderProxy.Properties = effective.Properties;
            m_RenderProxy.Data = effective.Data;
            m_RenderProxy.ParameterLayout = effective.ParameterLayout;
            m_RenderProxy.StaticKey = effective.StaticKey;
            m_RenderProxy.CompiledHLSL = effective.CompiledHLSL;

            size_t size = effective.ParameterLayout.TotalSize > 0 ? effective.ParameterLayout.TotalSize : 80;
            m_RenderProxy.ParameterBuffer.assign(size, 0);
            if (effective.ParameterLayout.TotalSize > 0) {
                effective.PackParameters(m_RenderProxy.ParameterBuffer.data(), m_RenderProxy.ParameterBuffer.size());
            }
            m_RenderProxy.IsValid = true;

            if (!m_ResolvedEffectiveMaterial) {
                m_ResolvedEffectiveMaterial = std::make_shared<MaterialAsset>();
            }
            *m_ResolvedEffectiveMaterial = effective;
        }
        return m_RenderProxy;
    }

    MaterialAsset MaterialAsset::GetEffectiveMaterial(int maxDepth) const {
        if (ParentMaterial == 0) {
            return *this;
        }
        (void)GetRenderProxy();
        if (m_ResolvedEffectiveMaterial) {
            return *m_ResolvedEffectiveMaterial;
        }
        return ResolveMaterialHierarchy(maxDepth);
    }

    const MaterialAsset& MaterialAsset::GetResolvedEffectiveMaterial(int maxDepth) const {
        if (ParentMaterial == 0) {
            return *this;
        }
        (void)GetRenderProxy();
        if (m_ResolvedEffectiveMaterial) {
            return *m_ResolvedEffectiveMaterial;
        }
        return *this;
    }

    void MaterialAsset::PackParameters(uint8_t* outBuffer, size_t bufferSize) const {
        if (!outBuffer || bufferSize == 0) return;
        std::memset(outBuffer, 0, bufferSize);

        for (const auto& u : ParameterLayout.Uniforms) {
            if (u.Offset + u.Size > bufferSize) continue;

            std::string paramName = u.Name;
            if (paramName.rfind("u_", 0) == 0) {
                paramName = paramName.substr(2);
            }

            if (u.Type == "float") {
                float val = u.DefaultValue.x;
                if (Data.HasParameter(paramName)) {
                    val = Data.GetScalar(paramName, val);
                } else if (Data.HasParameter(u.Name)) {
                    val = Data.GetScalar(u.Name, val);
                }
                std::memcpy(outBuffer + u.Offset, &val, sizeof(float));
            } else if (u.Type == "float4") {
                glm::vec4 val = u.DefaultValue;
                if (Data.HasParameter(paramName)) {
                    val = Data.GetVector4(paramName, val);
                } else if (Data.HasParameter(u.Name)) {
                    val = Data.GetVector4(u.Name, val);
                }
                std::memcpy(outBuffer + u.Offset, &val, sizeof(glm::vec4));
            } else if (u.Type == "float2") {
                glm::vec2 val(u.DefaultValue.x, u.DefaultValue.y);
                if (Data.HasParameter(paramName)) {
                    val = Data.GetVector2(paramName, val);
                } else if (Data.HasParameter(u.Name)) {
                    val = Data.GetVector2(u.Name, val);
                }
                std::memcpy(outBuffer + u.Offset, &val, sizeof(glm::vec2));
            } else if (u.Type == "float3") {
                glm::vec3 val(u.DefaultValue.x, u.DefaultValue.y, u.DefaultValue.z);
                if (Data.HasParameter(paramName)) {
                    val = Data.GetVector3(paramName, val);
                } else if (Data.HasParameter(u.Name)) {
                    val = Data.GetVector3(u.Name, val);
                }
                std::memcpy(outBuffer + u.Offset, &val, sizeof(glm::vec3));
            }
        }
    }

    std::vector<uint8_t> MaterialAsset::BuildParameterBuffer() const {
        if (ParentMaterial != 0) {
            return GetRenderProxy().ParameterBuffer;
        }
        size_t size = ParameterLayout.TotalSize > 0 ? ParameterLayout.TotalSize : 80;
        std::vector<uint8_t> buffer(size, 0);
        if (ParameterLayout.TotalSize > 0) {
            PackParameters(buffer.data(), buffer.size());
        }
        return buffer;
    }

    namespace {
        inline glm::vec2 OctWrap(const glm::vec2& v) {
            glm::vec2 signVal = glm::vec2(
                v.x >= 0.0f ? 1.0f : -1.0f,
                v.y >= 0.0f ? 1.0f : -1.0f
            );
            return (glm::vec2(1.0f) - glm::abs(glm::vec2(v.y, v.x))) * signVal;
        }
    }

    glm::vec2 Renderer3D::EncodeNormalOctahedron(const glm::vec3& normal) {
        float sum = std::abs(normal.x) + std::abs(normal.y) + std::abs(normal.z);
        glm::vec3 n = (sum > 1e-6f) ? (normal / sum) : glm::vec3(0.0f, 0.0f, 1.0f);
        glm::vec2 oct = (n.z >= 0.0f) ? glm::vec2(n.x, n.y) : OctWrap(glm::vec2(n.x, n.y));
        return oct * 0.5f + 0.5f;
    }

    glm::vec3 Renderer3D::DecodeNormalOctahedron(const glm::vec2& encoded) {
        glm::vec2 f = encoded * 2.0f - 1.0f;
        glm::vec3 n = glm::vec3(f.x, f.y, 1.0f - std::abs(f.x) - std::abs(f.y));
        float t = std::clamp(-n.z, 0.0f, 1.0f);
        glm::vec2 signVal = glm::vec2(
            n.x >= 0.0f ? 1.0f : -1.0f,
            n.y >= 0.0f ? 1.0f : -1.0f
        );
        n.x += signVal.x * (-t);
        n.y += signVal.y * (-t);
        return glm::normalize(n);
    }

    glm::vec3 Renderer3D::ReconstructWorldPosition(const glm::vec2& uv, float depth, const glm::mat4& invViewProj) {
        glm::vec4 clip = glm::vec4(uv * 2.0f - 1.0f, depth * 2.0f - 1.0f, 1.0f);
        glm::vec4 worldH = invViewProj * clip;
        float w = std::abs(worldH.w) > 1e-6f ? worldH.w : 1.0f;
        return glm::vec3(worldH) / w;
    }

    static float s_CustomCurrentTime = 0.0f;
    static float s_CustomPrevTime = 0.0f;
    static bool s_HasCustomTime = false;

    float Renderer3D::GetCurrentTime() {
        if (s_HasCustomTime) return s_CustomCurrentTime;
        return s_Data ? s_Data->CurrentTime : (float)glfwGetTime();
    }

    float Renderer3D::GetPrevTime() {
        if (s_HasCustomTime) return s_CustomPrevTime;
        return s_Data ? s_Data->PrevTime : (float)glfwGetTime();
    }

    void Renderer3D::SetCustomTime(float currentTime, float prevTime) {
        s_CustomCurrentTime = currentTime;
        s_CustomPrevTime = prevTime;
        s_HasCustomTime = true;
        if (s_Data) {
            s_Data->CurrentTime = currentTime;
            s_Data->PrevTime = prevTime;
            s_Data->HasPrevTime = true;
        }
    }

    AssetHandle Renderer3D::GetDefaultGridTextureHandle() {
        static AssetHandle s_DefaultGridHandle = 0;
        if (s_DefaultGridHandle == 0) {
            s_DefaultGridHandle = AssetManager::ImportAsset("EngineContent/Textures/DefaultGrid.png");
        }
        return s_DefaultGridHandle;
    }

    MaterialData ToRuntimeMaterial(const MaterialAsset& asset) {
        MaterialAsset effective = asset.GetEffectiveMaterial();
        MaterialData mat = effective.Data;
        mat.BlendMode = effective.Properties.BlendMode;
        mat.ShadingModel = effective.Properties.ShadingModel;
        mat.TwoSided = effective.Properties.TwoSided;
        mat.SetScalar("OpacityMaskClipValue", effective.Properties.OpacityMaskClipValue);
        return mat;
    }

    GPUInstanceMaterial ToGPUInstanceMaterial(const MaterialData& material) {
        GPUInstanceMaterial inst;
        inst.AlbedoColor = material.GetColor("AlbedoColor", glm::vec4(1.0f, 1.0f, 1.0f, 1.0f));
        inst.AlbedoColor.w = material.GetScalar("Opacity", 1.0f);
        inst.PBRParameters = glm::vec4(
            material.GetScalar("Metallic", 0.0f),
            material.GetScalar("Roughness", 0.6f),
            material.GetScalar("Specular", 0.5f),
            material.GetScalar("NormalScale", 1.0f)
        );
        glm::vec3 emi = material.GetVector3("EmissiveColor", glm::vec3(0.0f, 0.0f, 0.0f));
        float emiIntensity = material.GetScalar("EmissiveIntensity", 1.0f);
        inst.EmissiveColor = glm::vec4(emi, emiIntensity);
        glm::vec2 uvScale = material.GetVector2("UVScale", glm::vec2(1.0f, 1.0f));
        glm::vec2 uvOffset = material.GetVector2("UVOffset", glm::vec2(0.0f, 0.0f));
        inst.UVTransform = glm::vec4(uvScale.x, uvScale.y, uvOffset.x, uvOffset.y);
        return inst;
    }

    bool CanBatchMaterial(Shader* shader, const MaterialData& a, const MaterialData& b) {
        if (a.BlendMode != b.BlendMode) return false;
        if (a.TwoSided != b.TwoSided) return false;
        if (a.ShadingModel != b.ShadingModel) return false;

        if (a.BlendMode == EBlendMode::Masked) {
            float clipA = a.GetScalar("OpacityMaskClipValue", 0.3333f);
            float clipB = b.GetScalar("OpacityMaskClipValue", 0.3333f);
            if (std::abs(clipA - clipB) > 1e-4f) return false;
        }

        // Texture handles must match exactly
        if (a.GetTexture("AlbedoMap") != b.GetTexture("AlbedoMap")) return false;
        if (a.GetTexture("NormalMap") != b.GetTexture("NormalMap")) return false;
        if (a.GetTexture("MetallicMap") != b.GetTexture("MetallicMap")) return false;
        if (a.GetTexture("RoughnessMap") != b.GetTexture("RoughnessMap")) return false;
        if (a.GetTexture("AOMap") != b.GetTexture("AOMap")) return false;
        if (a.GetTexture("EmissiveMap") != b.GetTexture("EmissiveMap")) return false;
        if (a.GetTexture("ORMMap") != b.GetTexture("ORMMap")) return false;

        AssetHandle maskA = a.GetTexture("OpacityMaskMap");
        if (!maskA) maskA = a.GetTexture("MaskMap");
        AssetHandle maskB = b.GetTexture("OpacityMaskMap");
        if (!maskB) maskB = b.GetTexture("MaskMap");
        if (maskA != maskB) return false;

        // If shader supports InstanceMaterialBlock (e.g. DeferredGeometry, Renderer3D):
        // differing scalar/vector parameters (Roughness, Color, etc.) are handled per-instance in InstanceMaterialUBO!
        if (shader && shader->HasInstanceMaterialBlock()) {
            return true;
        }

        // Fallback for shaders without InstanceMaterialBlock: scalar/vector parameters must match
        if (a.GetColor("AlbedoColor") != b.GetColor("AlbedoColor")) return false;
        if (std::abs(a.GetScalar("Roughness", 0.6f) - b.GetScalar("Roughness", 0.6f)) > 1e-4f) return false;
        if (std::abs(a.GetScalar("Metallic", 0.0f) - b.GetScalar("Metallic", 0.0f)) > 1e-4f) return false;
        if (std::abs(a.GetScalar("Specular", 0.5f) - b.GetScalar("Specular", 0.5f)) > 1e-4f) return false;
        if (std::abs(a.GetScalar("NormalScale", 1.0f) - b.GetScalar("NormalScale", 1.0f)) > 1e-4f) return false;
        if (a.GetVector3("EmissiveColor") != b.GetVector3("EmissiveColor")) return false;
        if (std::abs(a.GetScalar("EmissiveIntensity", 1.0f) - b.GetScalar("EmissiveIntensity", 1.0f)) > 1e-4f) return false;
        if (a.GetVector2("UVScale", {1.0f, 1.0f}) != b.GetVector2("UVScale", {1.0f, 1.0f})) return false;
        if (a.GetVector2("UVOffset", {0.0f, 0.0f}) != b.GetVector2("UVOffset", {0.0f, 0.0f})) return false;

        return true;
    }

    Renderer3D::Statistics Renderer3D::GetStats() {
        return s_Data ? s_Data->Stats : Statistics{};
    }

    void Renderer3D::ResetStats() {
        if (s_Data) {
            s_Data->Stats = Statistics{};
        }
    }

    void Renderer3D::Init()
    {
        if (!GraphicsAPI::GetImpl()) return;

        s_Data = std::make_unique<Renderer3DData>();
        
        AssetHandle meshShader = AssetManager::ImportAsset("assets/shaders/Renderer3D.exsh");
        AssetHandle skySphereShader = AssetManager::ImportAsset("assets/shaders/SkySphere.exsh");
        AssetHandle gridShader = AssetManager::ImportAsset("assets/shaders/Grid.exsh");
        AssetHandle depthPrePassShader = AssetManager::ImportAsset("assets/shaders/DepthPrePass.exsh");
        AssetHandle lineShader = AssetManager::ImportAsset("assets/shaders/Line.exsh");

        s_Data->DefaultMeshShaderHandle = meshShader;
        s_Data->MeshShader = AssetManager::GetShader(meshShader);
        s_Data->SkySphereShader = AssetManager::GetShader(skySphereShader);
        s_Data->GridShader = AssetManager::GetShader(gridShader);
        s_Data->DepthPrePassShader = AssetManager::GetShader(depthPrePassShader);
        s_Data->LineShader = AssetManager::GetShader(lineShader);

        InitDeferred();

        s_Data->CubeMesh = Mesh::CreateCube();
        s_Data->SphereMesh = Mesh::CreateSphere();
        s_Data->ConeMesh = Mesh::CreateCone();
        s_Data->CylinderMesh = Mesh::CreateCylinder();
        s_Data->TorusMesh = Mesh::CreateTorus();
        s_Data->GizmoTorusMesh = Mesh::CreateGizmoTorus();

        float quadVertices[] = {
            // pos               // texcoord
            -1.0f,  1.0f, 0.0f,  0.0f, 1.0f,
            -1.0f, -1.0f, 0.0f,  0.0f, 0.0f,
             1.0f,  1.0f, 0.0f,  1.0f, 1.0f,
             1.0f, -1.0f, 0.0f,  1.0f, 0.0f
        };

        GraphicsAPI::GenVertexArrays(1, &s_Data->QuadVAO);
        GraphicsAPI::GenBuffers(1, &s_Data->QuadVBO);
        GraphicsAPI::BindVertexArray(s_Data->QuadVAO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->QuadVBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, sizeof(quadVertices), &quadVertices, GL_STATIC_DRAW);
        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)0);
        GraphicsAPI::EnableVertexAttribArray(1);
        GraphicsAPI::VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 5 * sizeof(float), (void*)(3 * sizeof(float)));
        GraphicsAPI::BindVertexArray(0);

        // Create VAO/VBO for dynamic line drawing
        GraphicsAPI::GenVertexArrays(1, &s_Data->LineVAO);
        GraphicsAPI::GenBuffers(1, &s_Data->LineVBO);
        GraphicsAPI::BindVertexArray(s_Data->LineVAO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->LineVBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, 6 * sizeof(float), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::EnableVertexAttribArray(0);
        GraphicsAPI::VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 3 * sizeof(float), (void*)0);
        GraphicsAPI::BindVertexArray(0);

        GraphicsAPI::GenBuffers(1, &s_Data->InstanceVBO);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->InstanceVBO);
        GraphicsAPI::BufferData(GL_ARRAY_BUFFER, 1024 * sizeof(InstanceData), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, 0);

        // Create UBOs
        GraphicsAPI::GenBuffers(1, &s_Data->CameraUBO);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->CameraUBO);
        GraphicsAPI::BufferData(GL_UNIFORM_BUFFER, sizeof(GPUCameraData), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 0, s_Data->CameraUBO);

        GraphicsAPI::GenBuffers(1, &s_Data->LightUBO);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->LightUBO);
        GraphicsAPI::BufferData(GL_UNIFORM_BUFFER, sizeof(GPULightData), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 1, s_Data->LightUBO);

        GraphicsAPI::GenBuffers(1, &s_Data->SkyUBO);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->SkyUBO);
        GraphicsAPI::BufferData(GL_UNIFORM_BUFFER, sizeof(GPUSkyData), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 2, s_Data->SkyUBO);

        GraphicsAPI::GenBuffers(1, &s_Data->MaterialUBO);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->MaterialUBO);
        GraphicsAPI::BufferData(GL_UNIFORM_BUFFER, sizeof(GPUMaterialBlock), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 3, s_Data->MaterialUBO);

        GraphicsAPI::GenBuffers(1, &s_Data->InstanceMaterialUBO);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->InstanceMaterialUBO);
        GraphicsAPI::BufferData(GL_UNIFORM_BUFFER, 512 * sizeof(GPUInstanceMaterial), nullptr, GL_DYNAMIC_DRAW);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 4, s_Data->InstanceMaterialUBO);

        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    void Renderer3D::Shutdown()
    {
        if (!s_Data) return;
        if (s_Data->LineVAO) GraphicsAPI::DeleteVertexArrays(1, &s_Data->LineVAO);
        if (s_Data->LineVBO) GraphicsAPI::DeleteBuffers(1, &s_Data->LineVBO);
        if (s_Data->InstanceVBO) GraphicsAPI::DeleteBuffers(1, &s_Data->InstanceVBO);
        if (s_Data->QuadVAO) GraphicsAPI::DeleteVertexArrays(1, &s_Data->QuadVAO);
        if (s_Data->QuadVBO) GraphicsAPI::DeleteBuffers(1, &s_Data->QuadVBO);
        if (s_Data->CameraUBO) GraphicsAPI::DeleteBuffers(1, &s_Data->CameraUBO);
        if (s_Data->LightUBO) GraphicsAPI::DeleteBuffers(1, &s_Data->LightUBO);
        if (s_Data->SkyUBO) GraphicsAPI::DeleteBuffers(1, &s_Data->SkyUBO);
        if (s_Data->MaterialUBO) GraphicsAPI::DeleteBuffers(1, &s_Data->MaterialUBO);
        if (s_Data->InstanceMaterialUBO) GraphicsAPI::DeleteBuffers(1, &s_Data->InstanceMaterialUBO);
        s_Data->InstancedVAOs.clear();
        s_Data.reset();
    }

    void Renderer3D::ReloadShaders()
    {
        if (!s_Data) return;
        InvalidateShaderCache(0);
        if (s_Data->MeshShader) s_Data->MeshShader->Reload();
        if (s_Data->SkySphereShader) s_Data->SkySphereShader->Reload();
        if (s_Data->GridShader) s_Data->GridShader->Reload();
        if (s_Data->DepthPrePassShader) s_Data->DepthPrePassShader->Reload();
        if (s_Data->DeferredGeometryShader) s_Data->DeferredGeometryShader->Reload();
        if (s_Data->DeferredLightingShader) s_Data->DeferredLightingShader->Reload();
    }

    void Renderer3D::InvalidateShaderCache(uint32_t programID)
    {
        if (!s_Data) return;
        if (programID == 0 || s_Data->BoundShaderID == programID) {
            s_Data->BoundShaderID = 0;
        }
        if (programID == 0) {
            s_Data->GlobalsUploaded.clear();
        } else {
            s_Data->GlobalsUploaded.erase(programID);
        }
    }

    uint32_t Renderer3D::GetBoundShaderID()
    {
        return s_Data ? s_Data->BoundShaderID : 0;
    }

    bool Renderer3D::IsGlobalUploaded(uint32_t programID)
    {
        return s_Data && s_Data->GlobalsUploaded.count(programID) > 0;
    }

    void Renderer3D::InitForTesting()
    {
        if (!s_Data) {
            s_Data = std::make_unique<Renderer3DData>();
        }
    }

    void Renderer3D::SetBoundShaderIDForTesting(uint32_t id)
    {
        if (s_Data) s_Data->BoundShaderID = id;
    }

    void Renderer3D::MarkGlobalUploadedForTesting(uint32_t programID)
    {
        if (s_Data) s_Data->GlobalsUploaded.insert(programID);
    }

    void Renderer3D::RegisterInstancedVAOForTesting(uint32_t vao)
    {
        if (s_Data && vao != 0) s_Data->InstancedVAOs.insert(vao);
    }

    bool Renderer3D::IsInitialized()
    {
        return s_Data != nullptr;
    }

    void Renderer3D::CaptureReflectionProbe(const glm::vec3& position, Scene* scene, Ref<TextureCube>& outCubemap)
    {
        if (!s_Data || !outCubemap || !scene) return;

        uint32_t resolution = outCubemap->GetWidth();

        // Create temporary framebuffer
        GLuint captureFBO, captureRBO;
        GraphicsAPI::GenFramebuffers(1, &captureFBO);
        GraphicsAPI::GenRenderbuffers(1, &captureRBO);

        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, captureFBO);
        GraphicsAPI::BindRenderbuffer(GL_RENDERBUFFER, captureRBO);
        GraphicsAPI::RenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, resolution, resolution);
        GraphicsAPI::FramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, captureRBO);

        glm::mat4 captureProjection = glm::perspective(glm::radians(90.0f), 1.0f, 0.1f, 1000.0f);
        glm::mat4 captureViews[] =
        {
            glm::lookAt(position, position + glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
            glm::lookAt(position, position + glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
            glm::lookAt(position, position + glm::vec3( 0.0f,  1.0f,  0.0f), glm::vec3(0.0f,  0.0f,  1.0f)),
            glm::lookAt(position, position + glm::vec3( 0.0f, -1.0f,  0.0f), glm::vec3(0.0f,  0.0f, -1.0f)),
            glm::lookAt(position, position + glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3(0.0f, -1.0f,  0.0f)),
            glm::lookAt(position, position + glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3(0.0f, -1.0f,  0.0f))
        };

        GraphicsAPI::Viewport(0, 0, resolution, resolution);

        for (unsigned int i = 0; i < 6; ++i)
        {
            GraphicsAPI::FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, outCubemap->GetRendererID(), 0);
            GraphicsAPI::Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

            scene->RenderScene(captureViews[i], captureProjection, false); // false = don't draw grid
        }

        GraphicsAPI::BindFramebuffer(GL_FRAMEBUFFER, 0);

        // Generate mipmaps
        GraphicsAPI::BindTexture(GL_TEXTURE_CUBE_MAP, outCubemap->GetRendererID());
        GraphicsAPI::GenerateMipmap(GL_TEXTURE_CUBE_MAP);

        // Cleanup
        GraphicsAPI::DeleteFramebuffers(1, &captureFBO);
        GraphicsAPI::DeleteRenderbuffers(1, &captureRBO);
        
        // Restore viewport based on MainFramebuffer if needed, or caller handles it.
    }

    void Renderer3D::BeginScene(const glm::mat4& view, const glm::mat4& projection, const glm::mat4& unjitteredProjection, const std::vector<DirectionalLight>& dirLights, const std::vector<PointLight>& pointLights, bool isOverlay)
    {
        if (!s_Data) return;

        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Less);
        RenderCommand::SetDepthMask(true);
        
        RenderCommand::SetCullFace(true);
        RenderCommand::SetCullFaceMode(ECullMode::Back);

        RenderCommand::SetBlend(false);

        s_Data->View = view;
        s_Data->Projection = projection;
        s_Data->CameraPosition = glm::vec3(glm::inverse(view)[3]);
        s_Data->DirectionalLights = dirLights;
        s_Data->PointLights = pointLights;

        // Reset per-frame shader state caches
        s_Data->BoundShaderID = 0;
        s_Data->GlobalsUploaded.clear();
        s_Data->InScene = true;
        s_Data->RenderQueue.clear();
        ResetStats();

        // Update Camera UBO data
        glm::mat4 currentVP = projection * view;
        glm::mat4 unjitteredVP = unjitteredProjection * view;
        
        if (!isOverlay) {
            if (!s_Data->HasMainScenePrevVP) {
                s_Data->CameraBufferData.PrevViewProjection = currentVP;
                s_Data->CameraBufferData.PrevUnjitteredViewProjection = unjitteredVP;
                s_Data->HasMainScenePrevVP = true;
            } else {
                s_Data->CameraBufferData.PrevViewProjection = s_Data->PrevMainSceneVP;
                s_Data->CameraBufferData.PrevUnjitteredViewProjection = s_Data->PrevMainSceneUnjitteredVP;
            }
            s_Data->PrevMainSceneVP = currentVP;
            s_Data->PrevMainSceneUnjitteredVP = unjitteredVP;

            float now = (float)glfwGetTime();
            if (!s_Data->HasPrevTime) {
                s_Data->PrevTime = now;
                s_Data->CurrentTime = now;
                s_Data->HasPrevTime = true;
            } else {
                s_Data->PrevTime = s_Data->CurrentTime;
                s_Data->CurrentTime = now;
            }
        } else {
            // For overlay/triad/HUD passes, keep currentVP as both prev and curr to prevent velocity pollution
            s_Data->CameraBufferData.PrevViewProjection = currentVP;
            s_Data->CameraBufferData.PrevUnjitteredViewProjection = unjitteredVP;
        }
        
        s_Data->CameraBufferData.ViewProjection = currentVP;
        s_Data->CameraBufferData.UnjitteredViewProjection = unjitteredVP;
        s_Data->CameraBufferData.View = view;
        s_Data->CameraBufferData.Projection = projection;
        s_Data->CameraBufferData.InvViewProjection = glm::inverse(currentVP);
        s_Data->CameraBufferData.CameraPos = glm::vec4(s_Data->CameraPosition, 1.0f);

        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->CameraUBO);
        GraphicsAPI::BufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(GPUCameraData), &s_Data->CameraBufferData);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 0, s_Data->CameraUBO);

        // Update Light & Sky UBOs
        UpdateLightUBO();
        UpdateSkyUBO();

        // Bind UBOs to slot 1 & 2
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 1, s_Data->LightUBO);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 2, s_Data->SkyUBO);

        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, 0);

        // Upload to default mesh shader
        if (s_Data->MeshShader) {
            s_Data->MeshShader->Bind();
            s_Data->BoundShaderID = s_Data->MeshShader->GetRendererID();
            UploadGlobalUniforms(s_Data->MeshShader.get());
            s_Data->GlobalsUploaded.insert(s_Data->MeshShader->GetRendererID());
        }
    }

    void Renderer3D::EndScene()
    {
        if (s_Data) {
            Flush();
            s_Data->InScene = false;
            s_Data->ShadowMapTexture = 0;
            s_Data->CSMEnabled = 0;
            s_Data->PointShadowMaps.clear();
            s_Data->ActiveReflectionProbe = nullptr;
            
            UpdateLightUBO();
            UpdateSkyUBO();
        }

        // For interop with 2D/UI, we typically want these disabled or back to defaults
        RenderCommand::SetDepthTest(false);
        RenderCommand::SetCullFace(false);
        RenderCommand::SetBlend(true);
    }

    void Renderer3D::SetShadowData(const glm::mat4& lightSpaceMatrix, uint32_t shadowMapTex)
    {
        if (!s_Data) return;
        s_Data->ShadowLightSpaceMatrix = lightSpaceMatrix;
        s_Data->ShadowMapTexture = shadowMapTex;
        UpdateLightUBO();
    }

    void Renderer3D::SetPointLightShadowData(const std::vector<Ref<TextureCube>>& shadowMaps) {
        if (!s_Data) return;
        s_Data->PointShadowMaps = shadowMaps;
        UpdateLightUBO();
    }

    void Renderer3D::SetWireframeMode(bool enabled)
    {
        Flush();
        if (s_Data) s_Data->WireframeMode = enabled;
    }

    bool Renderer3D::IsWireframeMode()
    {
        return s_Data ? s_Data->WireframeMode : false;
    }

    void Renderer3D::SetUnlit(bool unlit)
    {
        Flush();
        if (!s_Data) return;
        s_Data->UnlitMode = unlit;
        if (s_Data->MeshShader) s_Data->MeshShader->SetInt("u_Unlit", unlit ? 1 : 0);
        if (s_Data->DeferredGeometryShader) {
            s_Data->DeferredGeometryShader->SetInt("u_Unlit", unlit ? 1 : 0);
        }
    }

    bool Renderer3D::IsUnlit()
    {
        return s_Data ? s_Data->UnlitMode : false;
    }

    static bool s_FallbackShaderComplexity = false;

    void Renderer3D::SetShaderComplexityMode(bool enabled)
    {
        s_FallbackShaderComplexity = enabled;
        if (s_Data) {
            s_Data->ShaderComplexityMode = enabled;
            if (enabled) {
                s_Data->WireframeMode = false;
                s_Data->UnlitMode = false;
            }
        }
    }

    bool Renderer3D::IsShaderComplexityMode()
    {
        return s_Data ? s_Data->ShaderComplexityMode : s_FallbackShaderComplexity;
    }

    glm::vec4 Renderer3D::CalculateShaderComplexityColor(const Material& material, uint32_t shaderID, const Shader* shader)
    {
        int estimatedInstructions = 0;

        // 1. If material carries live compiled instruction count from its graph, use it as baseline
        if (material.InstructionCount > 0) {
            estimatedInstructions = material.InstructionCount;
        }
        // 2. Otherwise if shader object is available with analyzed instruction count
        else if (shader && shader->GetEstimatedInstructionCount() > 0) {
            estimatedInstructions = shader->GetEstimatedInstructionCount();
        }
        // 3. Fallback based on shading model and blend mode
        else {
            if (material.ShadingModel == EShadingModel::Unlit) {
                estimatedInstructions = 16;
            } else {
                estimatedInstructions = 48; // Base rasterization & PBR BRDF
                if (material.ShadingModel == EShadingModel::Subsurface) estimatedInstructions += 45;
                else if (material.ShadingModel == EShadingModel::ClearCoat) estimatedInstructions += 38;

                if (material.BlendMode == EBlendMode::Masked) estimatedInstructions += 15;
                else if (material.BlendMode == EBlendMode::Translucent) estimatedInstructions += 35;
            }
        }

        // Texture count & sampler cost calculation across all parameters
        if (material.InstructionCount == 0 && (!shader || shader->GetEstimatedInstructionCount() == 0)) {
            // Standard 7 maps (exact values for backward compatibility)
            if (material.GetTexture("AlbedoMap") != 0)    estimatedInstructions += 16;
            if (material.GetTexture("NormalMap") != 0)    estimatedInstructions += 32; // Normal sampling, unpack, TBN mul, normalize
            if (material.GetTexture("MetallicMap") != 0)  estimatedInstructions += 12;
            if (material.GetTexture("RoughnessMap") != 0) estimatedInstructions += 12;
            if (material.GetTexture("AOMap") != 0)        estimatedInstructions += 10;
            if (material.GetTexture("ORMMap") != 0)       estimatedInstructions += 18;
            if (material.GetTexture("EmissiveMap") != 0)  estimatedInstructions += 14;

            // Plus any additional custom textures in material.Parameters
            for (const auto& [name, param] : material.Parameters) {
                if (param.ParamType == MaterialParameter::Type::Texture && param.Texture != 0) {
                    if (name != "AlbedoMap" && name != "NormalMap" && name != "MetallicMap" &&
                        name != "RoughnessMap" && name != "AOMap" && name != "ORMMap" && name != "EmissiveMap") {
                        std::string lowerName = name;
                        for (char& c : lowerName) c = (char)std::tolower(c);
                        if (lowerName.find("normal") != std::string::npos || lowerName.find("norm") != std::string::npos || lowerName.find("nrm") != std::string::npos) {
                            estimatedInstructions += 32;
                        } else {
                            estimatedInstructions += 16;
                        }
                    }
                }
            }
        }

        // Light loop impact for lit materials
        if (material.ShadingModel != EShadingModel::Unlit && s_Data) {
            estimatedInstructions += static_cast<int>(s_Data->DirectionalLights.size()) * 25;
            estimatedInstructions += static_cast<int>(s_Data->PointLights.size()) * 30;
        }

        // Normalize to 0.0 -> 1.0 where 260+ instructions is red/magenta
        float ratio = std::clamp(static_cast<float>(estimatedInstructions) / 260.0f, 0.0f, 1.0f);

        // Unreal Engine standard Shader Complexity Color Ramp:
        // Green (Cheap) -> Lime -> Yellow -> Orange -> Red -> Magenta (Heavy Overdraw)
        if (ratio <= 0.25f) {
            float t = ratio / 0.25f;
            return glm::mix(glm::vec4(0.0f, 0.90f, 0.10f, 1.0f), glm::vec4(0.40f, 0.95f, 0.05f, 1.0f), t);
        } else if (ratio <= 0.50f) {
            float t = (ratio - 0.25f) / 0.25f;
            return glm::mix(glm::vec4(0.40f, 0.95f, 0.05f, 1.0f), glm::vec4(1.0f, 0.90f, 0.0f, 1.0f), t);
        } else if (ratio <= 0.75f) {
            float t = (ratio - 0.50f) / 0.25f;
            return glm::mix(glm::vec4(1.0f, 0.90f, 0.0f, 1.0f), glm::vec4(1.0f, 0.50f, 0.0f, 1.0f), t);
        } else if (ratio <= 0.90f) {
            float t = (ratio - 0.75f) / 0.15f;
            return glm::mix(glm::vec4(1.0f, 0.50f, 0.0f, 1.0f), glm::vec4(1.0f, 0.05f, 0.05f, 1.0f), t);
        } else {
            float t = (ratio - 0.90f) / 0.10f;
            return glm::mix(glm::vec4(1.0f, 0.05f, 0.05f, 1.0f), glm::vec4(1.0f, 0.0f, 0.85f, 1.0f), t);
        }
    }

    void Renderer3D::SetTonemapOutput(bool enabled)
    {
        if (s_Data) {
            s_Data->TonemapOutput = enabled;
            if (s_Data->MeshShader) {
                s_Data->MeshShader->SetInt("u_TonemapOutput", enabled ? 1 : 0);
            }
        }
    }

    bool Renderer3D::IsTonemapOutput()
    {
        return s_Data ? s_Data->TonemapOutput : false;
    }

    void Renderer3D::UpdateLightUBO() {
        if (!s_Data || s_Data->LightUBO == 0) return;

        s_Data->LightBufferData.DirLightCount = (int)std::min(s_Data->DirectionalLights.size(), (size_t)4);
        for (int i = 0; i < s_Data->LightBufferData.DirLightCount; i++) {
            s_Data->LightBufferData.DirLights[i].Direction = glm::vec4(s_Data->DirectionalLights[i].Direction, s_Data->DirectionalLights[i].Intensity);
            s_Data->LightBufferData.DirLights[i].Color = glm::vec4(s_Data->DirectionalLights[i].Color, s_Data->DirectionalLights[i].SpecularScale);
        }

        s_Data->LightBufferData.PointLightCount = (int)std::min(s_Data->PointLights.size(), (size_t)16);
        for (int i = 0; i < s_Data->LightBufferData.PointLightCount; i++) {
            s_Data->LightBufferData.PointLights[i].Position = glm::vec4(s_Data->PointLights[i].Position, s_Data->PointLights[i].Intensity);
            s_Data->LightBufferData.PointLights[i].Color = glm::vec4(s_Data->PointLights[i].Color, s_Data->PointLights[i].Radius);
            s_Data->LightBufferData.PointLights[i].Parameters = glm::vec4(s_Data->PointLights[i].Falloff, (float)s_Data->PointLights[i].CastShadows, (float)s_Data->PointLights[i].ShadowMapIndex, 0.0f);
        }

        s_Data->LightBufferData.ShadowEnabled = (s_Data->ShadowMapTexture != 0) ? 1 : 0;
        s_Data->LightBufferData.LightSpaceMatrix = s_Data->ShadowLightSpaceMatrix;
        s_Data->LightBufferData.CascadeCount = s_Data->CSMEnabled ? s_Data->CSMCascadeCount : 0;
        s_Data->LightBufferData.ShadowPCFSamples = 3;
        s_Data->LightBufferData.ShadowBias = 0.0005f;

        for (int i = 0; i < 4; i++) {
            s_Data->LightBufferData.LightSpaceMatrices[i] = s_Data->CSMLightMatrices[i];
        }
        s_Data->LightBufferData.CascadeSplits = glm::vec4(s_Data->CSMSplits[0], s_Data->CSMSplits[1], s_Data->CSMSplits[2], s_Data->CSMSplits[3]);
        s_Data->LightBufferData.CascadeRadii = glm::vec4(s_Data->CSMRadii[0], s_Data->CSMRadii[1], s_Data->CSMRadii[2], s_Data->CSMRadii[3]);
        s_Data->LightBufferData.CascadeZFar = glm::vec4(s_Data->CSMZFar[0], s_Data->CSMZFar[1], s_Data->CSMZFar[2], s_Data->CSMZFar[3]);

        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->LightUBO);
        GraphicsAPI::BufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(GPULightData), &s_Data->LightBufferData);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    void Renderer3D::UpdateSkyUBO() {
        if (!s_Data || s_Data->SkyUBO == 0) return;

        float effectiveSunIntensity = s_Data->DirectionalLights.empty() ? 0.0f : (s_Data->SunIntensity * std::max(s_Data->DirectionalLights[0].Intensity, 0.0f));
        s_Data->SkyBufferData.RayleighScattering = glm::vec4(s_Data->RayleighScattering, s_Data->RayleighScaleHeight);
        s_Data->SkyBufferData.MieParameters = glm::vec4(s_Data->MieScattering, s_Data->MieScaleHeight, s_Data->MieDirectionalG, 0.0f);
        s_Data->SkyBufferData.AtmosphereRadius = glm::vec4(s_Data->PlanetRadius, s_Data->AtmosphereRadius, effectiveSunIntensity, 1.0f);
        s_Data->SkyBufferData.SkyTint = glm::vec4(s_Data->SkyTint, s_Data->CloudsDensity);
        s_Data->SkyBufferData.HorizonTint = glm::vec4(s_Data->HorizonTint, s_Data->CloudsHeight);
        s_Data->SkyBufferData.CloudsColorAndSpeed = glm::vec4(s_Data->CloudsColor, s_Data->CloudsSpeed);
        s_Data->SkyBufferData.UseReflectionProbe = (s_Data->ActiveReflectionProbe != nullptr) ? 1 : 0;
        s_Data->SkyBufferData.IBLEnabled = 1;

        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->SkyUBO);
        GraphicsAPI::BufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(GPUSkyData), &s_Data->SkyBufferData);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, 0);
    }

    void Renderer3D::SetupMaterial(Shader* activeShader, const Material& material) {
        if (!activeShader || activeShader->GetRendererID() == 0 || !s_Data) return;

        if (s_Data->WireframeMode) {
            activeShader->SetInt("u_Unlit", 1);
            activeShader->SetFloat4("u_AlbedoColor", 0.0f, 1.0f, 1.0f, 1.0f);
            activeShader->SetInt("u_UseAlbedoMap", 0);
            activeShader->SetInt("u_UseNormalMap", 0);
            activeShader->SetInt("u_UseMetallicMap", 0);
            activeShader->SetInt("u_UseRoughnessMap", 0);
            activeShader->SetInt("u_UseAOMap", 0);
            activeShader->SetInt("u_UseEmissiveMap", 0);
            activeShader->SetInt("u_UseORMMap", 0);
            return;
        }

        GPUMaterialBlock uboData;
        uboData.AlbedoColor = material.GetColor("AlbedoColor", {1.0f, 1.0f, 1.0f, 1.0f});
        uboData.EmissiveColor = glm::vec4(material.GetVector3("EmissiveColor", {0.0f, 0.0f, 0.0f}), material.GetScalar("Opacity", 1.0f));
        uboData.PBRParameters = glm::vec4(
            material.GetScalar("Metallic", 0.0f),
            material.GetScalar("Roughness", 0.6f),
            material.GetScalar("Specular", 0.5f),
            material.GetScalar("NormalScale", 1.0f)
        );
        glm::vec2 uvScale = material.GetVector2("UVScale", {1.0f, 1.0f});
        glm::vec2 uvOffset = material.GetVector2("UVOffset", {0.0f, 0.0f});
        uboData.UVTransform = glm::vec4(uvScale.x, uvScale.y, uvOffset.x, uvOffset.y);

        bool materialUnlit = (material.HasParameter("Unlit") && material.GetScalar("Unlit") != 0.0f) ||
                             (material.ShadingModel == EShadingModel::Unlit);
        bool isUnlit = (s_Data && s_Data->UnlitMode) || materialUnlit;

        uboData.AdvancedParams = glm::vec4(
            material.GetScalar("EmissiveIntensity", 1.0f),
            material.TwoSided ? 1.0f : 0.0f,
            material.GetScalar("OpacityMaskClipValue", 0.3333f),
            isUnlit ? 1.0f : 0.0f
        );

        bool useAlbedo = material.HasParameter("AlbedoMap") && (material.GetTexture("AlbedoMap") != 0);
        if (materialUnlit) {
            static AssetHandle s_DefaultGridHandle = 0;
            if (s_DefaultGridHandle == 0) {
                s_DefaultGridHandle = AssetManager::ImportAsset("EngineContent/Textures/DefaultGrid.png");
            }
            if (material.GetTexture("AlbedoMap") == s_DefaultGridHandle) {
                useAlbedo = false;
            }
        }
        uboData.UseAlbedoMap = useAlbedo ? 1 : 0;
        if (materialUnlit) {
            uboData.UseNormalMap = 0;
            uboData.UseMetallicMap = 0;
            uboData.UseRoughnessMap = 0;
            uboData.UseAOMap = 0;
            uboData.UseEmissiveMap = 0;
            uboData.UseORMMap = 0;
        } else {
            uboData.UseNormalMap    = material.HasParameter("NormalMap")    && material.GetTexture("NormalMap")    ? 1 : 0;
            uboData.UseMetallicMap  = material.HasParameter("MetallicMap")  && material.GetTexture("MetallicMap")  ? 1 : 0;
            uboData.UseRoughnessMap = material.HasParameter("RoughnessMap") && material.GetTexture("RoughnessMap") ? 1 : 0;
            uboData.UseAOMap        = material.HasParameter("AOMap")        && material.GetTexture("AOMap")        ? 1 : 0;
            uboData.UseEmissiveMap  = material.HasParameter("EmissiveMap")  && material.GetTexture("EmissiveMap")  ? 1 : 0;
            uboData.UseORMMap       = material.HasParameter("ORMMap")       && material.GetTexture("ORMMap")       ? 1 : 0;
        }
        uboData.BlendMode = (int)material.BlendMode;

        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->MaterialUBO);
        GraphicsAPI::BufferSubData(GL_UNIFORM_BUFFER, 0, sizeof(GPUMaterialBlock), &uboData);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 3, s_Data->MaterialUBO);
        GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, 0);

        auto BindTextureSlot = [](AssetHandle handle, int unit) {
            GraphicsAPI::ActiveTexture(GL_TEXTURE0 + unit);
            if (handle) {
                auto tex = AssetManager::GetTexture2D(handle);
                if (tex) {
                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, tex->GetRendererID());
                    return;
                }
            }
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
        };

        if (uboData.UseAlbedoMap)    BindTextureSlot(material.GetTexture("AlbedoMap"), 16);
        if (uboData.UseNormalMap)    BindTextureSlot(material.GetTexture("NormalMap"), 17);
        if (uboData.UseMetallicMap)  BindTextureSlot(material.GetTexture("MetallicMap"), 18);
        if (uboData.UseRoughnessMap) BindTextureSlot(material.GetTexture("RoughnessMap"), 19);
        if (uboData.UseAOMap)        BindTextureSlot(material.GetTexture("AOMap"), 20);
        if (uboData.UseEmissiveMap)  BindTextureSlot(material.GetTexture("EmissiveMap"), 21);
        if (uboData.UseORMMap)       BindTextureSlot(material.GetTexture("ORMMap"), 22);

        AssetHandle opacityMaskHandle = material.GetTexture("OpacityMaskMap");
        if (!opacityMaskHandle) opacityMaskHandle = material.GetTexture("MaskMap");
        bool useOpacityMask = (opacityMaskHandle != 0);
        activeShader->SetInt("u_UseOpacityMaskMap", useOpacityMask ? 1 : 0);
        if (useOpacityMask) {
            BindTextureSlot(opacityMaskHandle, 23);
        } else {
            GraphicsAPI::ActiveTexture(GL_TEXTURE0 + 23);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, 0);
        }

        // Fallback for custom / legacy shaders lacking MaterialBlock
        if (!activeShader->HasMaterialBlock()) {
            activeShader->SetInt("u_Unlit", isUnlit ? 1 : 0);
            glm::vec4 alb = uboData.AlbedoColor;
            glm::vec3 emi = glm::vec3(uboData.EmissiveColor);
            activeShader->SetFloat4("u_AlbedoColor", alb.r, alb.g, alb.b, alb.a);
            activeShader->SetFloat3("u_EmissiveColor", emi.r, emi.g, emi.b);
            activeShader->SetFloat("u_Opacity", uboData.EmissiveColor.w);
            activeShader->SetFloat("u_Metallic", uboData.PBRParameters.x);
            activeShader->SetFloat("u_Roughness", uboData.PBRParameters.y);
            activeShader->SetFloat("u_Specular", uboData.PBRParameters.z);
            activeShader->SetFloat("u_NormalScale", uboData.PBRParameters.w);
            activeShader->SetFloat("u_EmissiveIntensity", uboData.AdvancedParams.x);
            activeShader->SetFloat2("u_UVScale", uvScale.x, uvScale.y);
            activeShader->SetFloat2("u_UVOffset", uvOffset.x, uvOffset.y);
            activeShader->SetInt("u_TwoSided", material.TwoSided ? 1 : 0);
            activeShader->SetInt("u_BlendMode", (int)material.BlendMode);
            activeShader->SetFloat("u_OpacityMaskClipValue", material.GetScalar("OpacityMaskClipValue", 0.3333f));
            
            activeShader->SetInt("u_UseAlbedoMap",    uboData.UseAlbedoMap);
            activeShader->SetInt("u_UseNormalMap",    uboData.UseNormalMap);
            activeShader->SetInt("u_UseMetallicMap",  uboData.UseMetallicMap);
            activeShader->SetInt("u_UseRoughnessMap", uboData.UseRoughnessMap);
            activeShader->SetInt("u_UseAOMap",        uboData.UseAOMap);
            activeShader->SetInt("u_UseEmissiveMap",   uboData.UseEmissiveMap);
            activeShader->SetInt("u_UseORMMap",        uboData.UseORMMap);
        }

        activeShader->SetInt("u_ShadingModel", (int)material.ShadingModel);
        glm::vec3 ssc = material.GetVector3("SubsurfaceColor", glm::vec3(1.0f, 0.8f, 0.6f));
        activeShader->SetFloat3("u_SubsurfaceColor", ssc.r, ssc.g, ssc.b);
        activeShader->SetFloat("u_ClearCoat", material.GetScalar("ClearCoat", 0.0f));
        activeShader->SetFloat("u_ClearCoatRoughness", material.GetScalar("ClearCoatRoughness", 0.04f));

        // Handle any non-standard custom parameters
        int customTexUnit = 23;
        for (const auto& [name, param] : material.Parameters) {
            if (name == "AlbedoColor" || name == "EmissiveColor" || name == "EmissiveIntensity" ||
                name == "Opacity" || name == "Metallic" || name == "Roughness" ||
                name == "Specular" || name == "NormalScale" || name == "UVScale" ||
                name == "UVOffset" || name == "OpacityMaskClipValue" || name == "Unlit" ||
                name == "AlbedoMap" || name == "NormalMap" || name == "MetallicMap" ||
                name == "RoughnessMap" || name == "AOMap" || name == "EmissiveMap" ||
                name == "ORMMap" || name == "SubsurfaceColor" || name == "ClearCoat" ||
                name == "ClearCoatRoughness") {
                continue;
            }

            const std::string& un = param.GetUniformName(name);
            switch (param.ParamType) {
                case MaterialParameter::Type::Scalar:  activeShader->SetFloat(un, param.Scalar); break;
                case MaterialParameter::Type::Vector2: activeShader->SetFloat2(un, param.Vector.x, param.Vector.y); break;
                case MaterialParameter::Type::Vector3: activeShader->SetFloat3(un, param.Vector.x, param.Vector.y, param.Vector.z); break;
                case MaterialParameter::Type::Vector4:
                case MaterialParameter::Type::Color:   activeShader->SetFloat4(un, param.Vector.x, param.Vector.y, param.Vector.z, param.Vector.w); break;
                case MaterialParameter::Type::Texture:
                    if (param.Texture && customTexUnit < 32) {
                        auto tex = AssetManager::GetTexture2D(param.Texture);
                        if (tex) {
                            tex->Bind(customTexUnit);
                            activeShader->SetInt(un, customTexUnit);
                            customTexUnit++;
                        }
                    }
                    break;
            }
        }

        RenderCommand::SetCullFace(!material.TwoSided);

        if (material.BlendMode == EBlendMode::Translucent) {
            RenderCommand::SetBlend(true);
            RenderCommand::SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::OneMinusSrcAlpha);
        } else if (material.BlendMode == EBlendMode::Additive) {
            RenderCommand::SetBlend(true);
            RenderCommand::SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::One);
        } else if (material.BlendMode == EBlendMode::Modulate) {
            RenderCommand::SetBlend(true);
            RenderCommand::SetBlendFunc(EBlendFactor::DstColor, EBlendFactor::Zero);
        } else {
            RenderCommand::SetBlend(false);
        }
    }

    void Renderer3D::UploadGlobalUniforms(Shader* shader) {
        // State Resets for non-default shaders
        shader->SetInt("u_Unlit", 0);
        shader->SetInt("u_TonemapOutput", (s_Data && s_Data->TonemapOutput) ? 1 : 0);
        shader->SetFloat4("u_AlbedoColor", 1.0f, 1.0f, 1.0f, 1.0f);
        float curTime = s_Data ? s_Data->CurrentTime : (float)glfwGetTime();
        float prevTime = s_Data ? s_Data->PrevTime : curTime;
        shader->SetFloat("u_Time", curTime);
        shader->SetFloat("u_PrevTime", prevTime);

        // Fixed sampler uniform bindings for MaterialBlock
        shader->SetInt("u_AlbedoMap", 16);
        shader->SetInt("u_NormalMap", 17);
        shader->SetInt("u_MetallicMap", 18);
        shader->SetInt("u_RoughnessMap", 19);
        shader->SetInt("u_AOMap", 20);
        shader->SetInt("u_EmissiveMap", 21);
        shader->SetInt("u_ORMMap", 22);
        shader->SetInt("u_OpacityMaskMap", 23);

        static const std::string s_PointShadowUniforms[4] = {
            "u_PointShadowMaps[0]", "u_PointShadowMaps[1]", "u_PointShadowMaps[2]", "u_PointShadowMaps[3]"
        };

        // Bind Point Shadow Maps (Units 5..8, always assign uniforms to avoid sampler conflict with Unit 0)
        for (int i = 0; i < 4; i++) {
            if (i < (int)s_Data->PointShadowMaps.size() && s_Data->PointShadowMaps[i]) {
                GraphicsAPI::ActiveTexture(GL_TEXTURE5 + i);
                GraphicsAPI::BindTexture(GL_TEXTURE_CUBE_MAP, s_Data->PointShadowMaps[i]->GetRendererID());
            }
            shader->SetInt(s_PointShadowUniforms[i], 5 + i);
        }

        // Reflection Probe (Unit 9 - always assign uniform to avoid sampler conflict with Unit 0)
        if (s_Data->ActiveReflectionProbe) {
            GraphicsAPI::ActiveTexture(GL_TEXTURE9);
            GraphicsAPI::BindTexture(GL_TEXTURE_CUBE_MAP, s_Data->ActiveReflectionProbe->GetRendererID());
        }
        shader->SetInt("u_ReflectionProbe", 9);

        // Shadows
        if (s_Data->ShadowMapTexture != 0) {
            if (s_Data->CSMEnabled) {
                static const std::string s_CSMSingleUniforms[4] = {
                    "u_ShadowMap0", "u_ShadowMap1", "u_ShadowMap2", "u_ShadowMap3"
                };
                for (int i = 0; i < 4; i++) {
                    GraphicsAPI::ActiveTexture(GL_TEXTURE12 + i);
                    GraphicsAPI::BindTexture(GL_TEXTURE_2D, s_Data->CSMTextures[i]);
                    shader->SetInt(s_CSMSingleUniforms[i], 12 + i);
                }
            } else {
                GraphicsAPI::ActiveTexture(GL_TEXTURE12);
                GraphicsAPI::BindTexture(GL_TEXTURE_2D, s_Data->ShadowMapTexture);
                shader->SetInt("u_ShadowMap", 12);
                shader->SetInt("u_ShadowMap0", 12);
            }
        }
        if (s_Data->InstanceMaterialUBO != 0) {
            GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 4, s_Data->InstanceMaterialUBO);
        }
        GraphicsAPI::ActiveTexture(GL_TEXTURE0);
    }

    void Renderer3D::SetEnvironment(const SkySphereComponent& skySphere) {
        if (!s_Data) return;
        s_Data->RayleighScattering = skySphere.RayleighScattering;
        s_Data->RayleighScaleHeight = skySphere.RayleighScaleHeight;
        s_Data->MieScattering = skySphere.MieScattering;
        s_Data->MieScaleHeight = skySphere.MieScaleHeight;
        s_Data->MieDirectionalG = skySphere.MieDirectionalG;
        s_Data->PlanetRadius = skySphere.PlanetRadius;
        s_Data->AtmosphereRadius = skySphere.AtmosphereRadius;
        s_Data->SunIntensity = skySphere.SunIntensity;
        s_Data->SkyTint = skySphere.SkyTint;
        s_Data->HorizonTint = skySphere.HorizonTint;
        s_Data->CloudsDensity = skySphere.CloudsDensity;
        s_Data->CloudsHeight = skySphere.CloudsHeight;
        s_Data->CloudsSpeed = skySphere.CloudsSpeed;
        s_Data->CloudsColor = skySphere.CloudsColor;
        UpdateSkyUBO();
    }

    void Renderer3D::SetReflectionProbe(Ref<TextureCube> probe) {
        if (!s_Data) return;
        s_Data->ActiveReflectionProbe = probe;
        UpdateSkyUBO();
    }

    void Renderer3D::DrawSkySphere()
    {
        if (!s_Data || s_Data->SkySphereShader == 0) return;
        Flush();

        RenderCommand::SetDepthFunc(ECompareFunction::LessEqual); // SkySphere is at depth 1.0, LEQUAL ensures it's drawn behind everything
        RenderCommand::SetDepthMask(false);     // Disable depth writing for sky sphere!
        RenderCommand::SetCullFace(false);      // Fullscreen background quad should never be culled
        
        s_Data->SkySphereShader->Bind();
        s_Data->BoundShaderID = s_Data->SkySphereShader->GetRendererID();
        s_Data->SkySphereShader->SetFloat("u_Time", s_Data->CurrentTime);
        
        // Remove translation from view matrix so SkySphere stays centered
        glm::mat4 skySphereView = glm::mat4(glm::mat3(s_Data->View)); 
        s_Data->SkySphereShader->SetMat4("u_ViewProjection", s_Data->Projection * skySphereView);
        
        // Render procedural fullscreen quad
        GraphicsAPI::BindVertexArray(s_Data->QuadVAO);
        GraphicsAPI::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        GraphicsAPI::BindVertexArray(0);
        
        RenderCommand::SetCullFace(true);       // Re-enable backface culling
        RenderCommand::SetDepthMask(true);      // Re-enable depth writing
        RenderCommand::SetDepthFunc(ECompareFunction::Less);
    }

    void Renderer3D::DrawLine(const glm::vec3& start, const glm::vec3& end, const glm::vec4& color)
    {
        if (!s_Data || !s_Data->LineShader) return;
        Flush();

        float vertices[] = {
            start.x, start.y, start.z,
            end.x, end.y, end.z
        };

        GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->LineVBO);
        GraphicsAPI::BufferSubData(GL_ARRAY_BUFFER, 0, sizeof(vertices), vertices);

        Shader* activeShader = s_Data->LineShader.get();
        activeShader->Bind();
        s_Data->BoundShaderID = activeShader->GetRendererID();
        activeShader->SetMat4("u_ViewProjection", s_Data->Projection * s_Data->View);
        activeShader->SetFloat4("u_Color", color.r, color.g, color.b, color.a);

        GraphicsAPI::BindVertexArray(s_Data->LineVAO);
        GraphicsAPI::DrawArrays(GL_LINES, 0, 2);
        GraphicsAPI::BindVertexArray(0);
    }

    uint64_t Renderer3D::ComputeMaterialID(AssetHandle materialHandle, const Material& material) {
        uint64_t hash = 14695981039346656037ULL;
        auto hashCombine = [&hash](uint64_t val) {
            hash ^= val;
            hash *= 1099511628211ULL;
        };
        auto hashBytes = [&hash](const void* data, size_t size) {
            const uint8_t* p = reinterpret_cast<const uint8_t*>(data);
            for (size_t i = 0; i < size; ++i) {
                hash ^= p[i];
                hash *= 1099511628211ULL;
            }
        };

        if (materialHandle != 0) {
            hashCombine((uint64_t)materialHandle);
        }
        hashCombine((uint64_t)material.BlendMode);
        hashCombine((uint64_t)material.ShadingModel);
        hashCombine(material.TwoSided ? 1 : 0);

        for (const auto& [name, param] : material.Parameters) {
            hashBytes(name.data(), name.size());
            hashCombine((uint64_t)param.ParamType);
            hashCombine((uint64_t)param.Texture);
            hashBytes(&param.Scalar, sizeof(float));
            hashBytes(&param.Vector, sizeof(glm::vec4));
        }
        return hash;
    }

    void Renderer3D::SubmitQueuedCommands(std::vector<QueuedMeshCommand>& commands) {
        if (commands.empty() || !s_Data) return;

        // Sort: Opaque before transparent, opaque by (ShaderID, MeshVAO, MaterialBatchKey), transparent back-to-front
        std::sort(commands.begin(), commands.end(), [](const QueuedMeshCommand& a, const QueuedMeshCommand& b) {
            bool aTrans = (a.BlendMode != EBlendMode::Opaque && a.BlendMode != EBlendMode::Masked);
            bool bTrans = (b.BlendMode != EBlendMode::Opaque && b.BlendMode != EBlendMode::Masked);

            if (!aTrans && bTrans) return true;
            if (aTrans && !bTrans) return false;

            if (aTrans && bTrans) {
                return a.SortDistance > b.SortDistance;
            }

            if (a.ShaderID != b.ShaderID)
                return a.ShaderID < b.ShaderID;

            uint32_t vaoA = a.MeshRef ? a.MeshRef->GetVAO() : 0;
            uint32_t vaoB = b.MeshRef ? b.MeshRef->GetVAO() : 0;
            if (vaoA != vaoB)
                return vaoA < vaoB;

            uint64_t keyA = ComputeMaterialBatchKey(a.MaterialInstance);
            uint64_t keyB = ComputeMaterialBatchKey(b.MaterialInstance);
            return keyA < keyB;
        });

        Ref<Mesh> currentMesh = nullptr;
        uint32_t currentShaderID = 0;
        Shader* currentShader = nullptr;
        const Material* currentMaterialData = nullptr;
        std::vector<InstanceData> batchInstances;
        std::vector<GPUInstanceMaterial> batchInstanceMaterials;

        auto flushCurrentBatch = [&]() {
            if (batchInstances.empty() || !currentMesh || !currentShader) return;
            if (s_Data && s_Data->ShaderComplexityMode) {
                Material complexityMat;
                complexityMat.SetColor("AlbedoColor", CalculateShaderComplexityColor(*currentMaterialData, currentShaderID, currentShader));
                complexityMat.SetScalar("Roughness", 1.0f);
                complexityMat.SetScalar("Metallic", 0.0f);
                SetupMaterial(currentShader, complexityMat);
                currentShader->SetInt("u_Unlit", 1);
            } else {
                SetupMaterial(currentShader, *currentMaterialData);
            }
            RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials);
            batchInstances.clear();
            batchInstanceMaterials.clear();
        };

        for (const auto& cmd : commands) {
            if (!cmd.MeshRef) continue;

            bool shaderChanged = (cmd.ShaderID != currentShaderID) || (currentShader == nullptr);
            bool meshChanged = (currentMesh == nullptr) || (cmd.MeshRef->GetVAO() != currentMesh->GetVAO());
            bool materialChanged = (currentMaterialData == nullptr) || !CanBatchMaterial(currentShader, cmd.MaterialInstance, *currentMaterialData);

            if (shaderChanged || materialChanged || meshChanged) {
                flushCurrentBatch();

                currentMesh = cmd.MeshRef;
                currentMaterialData = &cmd.MaterialInstance;

                if (shaderChanged) {
                    currentShaderID = cmd.ShaderID;
                    Ref<Shader> shader = AssetManager::GetShader(cmd.ShaderHandle);
                    currentShader = (shader && shader->GetRendererID() != 0) ? shader.get() : s_Data->MeshShader.get();

                    if (currentShader && currentShader->GetRendererID() != s_Data->BoundShaderID) {
                        currentShader->Bind();
                        s_Data->BoundShaderID = currentShader->GetRendererID();
                    }

                    if (currentShader && s_Data->GlobalsUploaded.find(currentShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
                        UploadGlobalUniforms(currentShader);
                        s_Data->GlobalsUploaded.insert(currentShader->GetRendererID());
                    }
                }
            }

            batchInstances.push_back(cmd.Instance);
            batchInstanceMaterials.push_back(ToGPUInstanceMaterial(cmd.MaterialInstance));
        }

        flushCurrentBatch();
    }

    void Renderer3D::Flush() {
        if (!s_Data || s_Data->RenderQueue.empty()) return;
        SubmitQueuedCommands(s_Data->RenderQueue);
        s_Data->RenderQueue.clear();
    }

    size_t Renderer3D::GetQueuedDrawCommandCount() {
        return (s_Data) ? s_Data->RenderQueue.size() : 0;
    }

    void Renderer3D::DrawMeshDirect(const Ref<Mesh>& mesh, const glm::mat4& transform, const Material& material, AssetHandle shaderHandle, int entityID)
    {
        if (!mesh) return;

        Ref<Shader> shader = AssetManager::GetShader(shaderHandle);
        Shader* activeShader = (shader && shader->GetRendererID() != 0) ? shader.get() : (s_Data ? s_Data->MeshShader.get() : nullptr);
        if (!activeShader || activeShader->GetRendererID() == 0) return;

        if (s_Data && s_Data->InScene) {
            QueuedMeshCommand cmd;
            cmd.MeshRef = mesh;
            cmd.MeshHandle = mesh->Handle;
            cmd.ShaderHandle = shaderHandle;
            cmd.ShaderID = activeShader->GetRendererID();
            cmd.MaterialID = ComputeMaterialID(0, material);
            cmd.MaterialInstance = material;
            cmd.Instance.Transform = transform;
            cmd.Instance.PrevTransform = transform;
            cmd.Instance.EntityID = entityID;
            cmd.BlendMode = material.BlendMode;
            cmd.SortDistance = glm::distance(s_Data->CameraPosition, glm::vec3(transform[3]));
            s_Data->RenderQueue.push_back(cmd);
            return;
        }

        // Direct submission fallback outside BeginScene/EndScene
        std::vector<QueuedMeshCommand> singleCmdList;
        QueuedMeshCommand cmd;
        cmd.MeshRef = mesh;
        cmd.MeshHandle = mesh->Handle;
        cmd.ShaderHandle = shaderHandle;
        cmd.ShaderID = activeShader->GetRendererID();
        cmd.MaterialID = ComputeMaterialID(0, material);
        cmd.MaterialInstance = material;
        cmd.Instance.Transform = transform;
        cmd.Instance.PrevTransform = transform;
        cmd.Instance.EntityID = entityID;
        cmd.BlendMode = material.BlendMode;
        singleCmdList.push_back(cmd);
        SubmitQueuedCommands(singleCmdList);
    }

    void Renderer3D::DrawMesh(AssetHandle meshHandle, const glm::mat4& transform, const Material& material, AssetHandle shaderHandle, int entityID)
    {
        Ref<Mesh> mesh = AssetManager::GetMesh(meshHandle);
        if (!mesh && s_Data) {
            if (s_Data->SphereMesh && s_Data->SphereMesh->Handle == meshHandle) mesh = s_Data->SphereMesh;
            else if (s_Data->CubeMesh && s_Data->CubeMesh->Handle == meshHandle) mesh = s_Data->CubeMesh;
            else if (s_Data->ConeMesh && s_Data->ConeMesh->Handle == meshHandle) mesh = s_Data->ConeMesh;
            else if (s_Data->CylinderMesh && s_Data->CylinderMesh->Handle == meshHandle) mesh = s_Data->CylinderMesh;
            else if (s_Data->TorusMesh && s_Data->TorusMesh->Handle == meshHandle) mesh = s_Data->TorusMesh;
            else mesh = s_Data->CubeMesh;
        }
        if (!mesh) return;

        if (s_Data && s_Data->InScene) {
            Ref<Shader> shader = AssetManager::GetShader(shaderHandle);
            Shader* activeShader = (shader && shader->GetRendererID() != 0) ? shader.get() : (s_Data ? s_Data->MeshShader.get() : nullptr);
            if (!activeShader || activeShader->GetRendererID() == 0) return;

            QueuedMeshCommand cmd;
            cmd.MeshRef = mesh;
            cmd.MeshHandle = meshHandle;
            cmd.ShaderHandle = shaderHandle;
            cmd.ShaderID = activeShader->GetRendererID();
            cmd.MaterialID = ComputeMaterialID(0, material);
            cmd.MaterialInstance = material;
            cmd.Instance.Transform = transform;
            cmd.Instance.PrevTransform = transform;
            cmd.Instance.EntityID = entityID;
            cmd.BlendMode = material.BlendMode;
            cmd.SortDistance = glm::distance(s_Data->CameraPosition, glm::vec3(transform[3]));
            s_Data->RenderQueue.push_back(cmd);
            return;
        }

        DrawMeshDirect(mesh, transform, material, shaderHandle, entityID);
    }

    void Renderer3D::DrawCube(const glm::mat4& transform, const Material& material, AssetHandle shaderHandle, int entityID)
    {
        DrawMeshDirect(s_Data ? s_Data->CubeMesh : nullptr, transform, material, shaderHandle, entityID);
    }

    void Renderer3D::DrawCone(const glm::mat4& transform, const Material& material, AssetHandle shaderHandle, int entityID)
    {
        DrawMeshDirect(s_Data ? s_Data->ConeMesh : nullptr, transform, material, shaderHandle, entityID);
    }

    void Renderer3D::DrawCylinder(const glm::mat4& transform, const Material& material, AssetHandle shaderHandle, int entityID)
    {
        DrawMeshDirect(s_Data ? s_Data->CylinderMesh : nullptr, transform, material, shaderHandle, entityID);
    }

    void Renderer3D::DrawTorus(const glm::mat4& transform, const Material& material, AssetHandle shaderHandle, int entityID)
    {
        DrawMeshDirect(s_Data ? s_Data->GizmoTorusMesh : nullptr, transform, material, shaderHandle, entityID);
    }

    void Renderer3D::DrawCubeDirect(const glm::mat4& transform)
    {
        if (s_Data->CubeMesh) {
            uint32_t activeShaderID;
            GraphicsAPI::GetIntegerv(GL_CURRENT_PROGRAM, (GLint*)&activeShaderID);
            if (activeShaderID > 0) {
                InstanceData inst;
                inst.Transform = transform;
                inst.PrevTransform = transform;
                inst.EntityID = -1;
                RenderBatch(s_Data->CubeMesh, nullptr, { inst });
            }
        }
    }

    void Renderer3D::DrawGrid()
    {
        if (!s_Data || !s_Data->GridShader) return;
        Flush();

        RenderCommand::SetBlend(true);
        GraphicsAPI::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        RenderCommand::SetDepthMask(false);
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthFunc(ECompareFunction::LessEqual);
        
        // Disable writes to the entity-ID attachment (index 1) during grid rendering.
        // Blending on integer attachments is undefined behavior in OpenGL.
        GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 0, s_Data->CameraUBO);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 1, s_Data->LightUBO);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 2, s_Data->SkyUBO);

        s_Data->GridShader->Bind();
        s_Data->BoundShaderID = s_Data->GridShader->GetRendererID();
        
        GraphicsAPI::BindVertexArray(s_Data->QuadVAO);
        GraphicsAPI::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        
        // Re-enable writes to attachment 1
        GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        
        RenderCommand::SetDepthFunc(ECompareFunction::Less);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetBlend(false);
    }

    static float s_LODBias = 1.0f;

    void Renderer3D::SetLODBias(float bias) {
        s_LODBias = std::max(0.01f, bias);
    }

    float Renderer3D::GetLODBias() {
        return s_LODBias;
    }

    void Renderer3D::SetCSMCascadeCount(int count) {
        if (s_Data) {
            s_Data->CSMCascadeCount = std::clamp(count, 1, 4);
            UpdateLightUBO();
        }
    }

    int Renderer3D::GetCSMCascadeCount() {
        return s_Data ? s_Data->CSMCascadeCount : 4;
    }

    void Renderer3D::SetCSMData(const std::array<glm::mat4, 4>& lightMatrices,
                                 const std::array<float, 4>& splits,
                                 const std::array<uint32_t, 4>& textures,
                                 const std::array<float, 4>& radii,
                                 const std::array<float, 4>& zFar,
                                 int cascadeCount) {
        if (!s_Data) return;
        s_Data->CSMLightMatrices = lightMatrices;
        s_Data->CSMSplits = splits;
        s_Data->CSMTextures = textures;
        s_Data->CSMRadii = radii;
        s_Data->CSMZFar = zFar;
        s_Data->CSMCascadeCount = std::clamp(cascadeCount, 1, 4);
        s_Data->CSMEnabled = 1;
        s_Data->ShadowLightSpaceMatrix = lightMatrices[0];
        s_Data->ShadowMapTexture = textures[0];
        UpdateLightUBO();
    }

    void Renderer3D::DepthPrePass(const std::vector<DrawCommand>& commands) {
        if (!s_Data || !s_Data->DepthPrePassShader || commands.empty()) return;
        Flush();
        for (uint32_t i = 0; i < 8; ++i) {
            GraphicsAPI::ColorMaski(i, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
        }
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Less);

        float currentTime = s_Data ? s_Data->CurrentTime : (float)glfwGetTime();
        float prevTime = s_Data ? s_Data->PrevTime : currentTime;

        Ref<Mesh> currentMesh = nullptr;
        AssetHandle currentMeshHandle = 0;
        AssetHandle currentShaderHandle = 0;
        Shader* currentShader = nullptr;
        const Material* currentMaterialData = nullptr;
        std::vector<InstanceData> batchInstances;
        uint32_t currentSubmeshIndex = 0;
        bool currentHasSubmesh = false;

        bool currentTwoSided = false;
        int currentIsMasked = -1;
        int currentHasAlbedo = -1;
        float currentClip = -1.0f;
        glm::vec2 currentUVScale = glm::vec2(-999.0f);
        glm::vec2 currentUVOffset = glm::vec2(-999.0f);
        glm::vec3 currentWPO = glm::vec3(-999.0f);
        float currentWindStrength = -999.0f;
        float currentWindSpeed = -999.0f;
        uint32_t currentAlbedoID = 0;

        auto flushCurrentBatch = [&]() {
            if (batchInstances.empty() || !currentMesh || !currentShader) return;
            if (currentShader != s_Data->DepthPrePassShader.get()) {
                if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
            }
            RenderBatch(currentMesh, currentShader, batchInstances, nullptr, currentSubmeshIndex, currentHasSubmesh);
            batchInstances.clear();
        };

        for (const auto& cmd : commands) {
            if (cmd.BlendMode != EBlendMode::Opaque && cmd.BlendMode != EBlendMode::Masked) continue;

            Ref<Mesh> mesh = AssetManager::GetMesh(cmd.MeshHandle);
            if (!mesh) mesh = s_Data->CubeMesh;
            if (!mesh) continue;

            const auto& mat = cmd.GetMaterial();
            bool isMasked = (cmd.BlendMode == EBlendMode::Masked);
            bool twoSided = mat.TwoSided;
            float clipVal = mat.GetScalar("OpacityMaskClipValue", 0.3333f);
            glm::vec2 uvScale = mat.GetVector2("UVScale", glm::vec2(1.0f));
            glm::vec2 uvOffset = mat.GetVector2("UVOffset", glm::vec2(0.0f));
            glm::vec3 wpo = mat.GetVector3("WorldPositionOffset", glm::vec3(0.0f));
            float windStrength = mat.GetScalar("WindStrength", 0.0f);
            float windSpeed = mat.GetScalar("WindSpeed", 0.0f);

            AssetHandle albedoHandle = 0;
            if (isMasked) {
                albedoHandle = mat.GetTexture("OpacityMaskMap");
                if (!albedoHandle) albedoHandle = mat.GetTexture("AlbedoMap");
                if (!albedoHandle) albedoHandle = mat.GetTexture("BaseColorMap");
                if (!albedoHandle) albedoHandle = mat.GetTexture("MaskMap");
            }
            Ref<Texture2D> albedoTex = albedoHandle ? AssetManager::GetTexture2D(albedoHandle) : nullptr;
            uint32_t albedoID = albedoTex ? albedoTex->GetRendererID() : 0;

            AssetHandle targetShaderHandle = cmd.ShaderHandle;
            Ref<Shader> customShader = (targetShaderHandle != 0 && targetShaderHandle != s_Data->DefaultMeshShaderHandle) 
                ? AssetManager::GetShader(targetShaderHandle) : nullptr;
            Shader* targetShader = (customShader && customShader->GetRendererID() != 0) 
                ? customShader.get() : s_Data->DepthPrePassShader.get();

            if (cmd.IsAnimated && cmd.BoneMatrices && !cmd.BoneMatrices->empty()) {
                flushCurrentBatch();

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentShader = targetShader;
                currentShaderHandle = targetShaderHandle;
                currentMaterialData = &mat;
                currentSubmeshIndex = cmd.SubmeshIndex;
                currentHasSubmesh = cmd.HasSubmesh;

                RenderCommand::SetCullFace(!twoSided);
                currentTwoSided = twoSided;

                targetShader->Bind();
                targetShader->SetInt("u_IsAnimated", 1);
                targetShader->SetMat4Array("u_BoneMatrices[0]", cmd.BoneMatrices->data(), (uint32_t)std::min<size_t>(cmd.BoneMatrices->size(), 100));
                targetShader->SetFloat("u_Time", currentTime);
                targetShader->SetFloat("u_PrevTime", prevTime);

                if (targetShader == s_Data->DepthPrePassShader.get()) {
                    targetShader->SetInt("u_IsMasked", isMasked ? 1 : 0);
                    targetShader->SetFloat("u_OpacityMaskClipValue", clipVal);
                    targetShader->SetFloat2("u_UVScale", uvScale);
                    targetShader->SetFloat2("u_UVOffset", uvOffset);
                    targetShader->SetFloat3("u_WorldPositionOffset", wpo.x, wpo.y, wpo.z);
                    targetShader->SetFloat("u_WindStrength", windStrength);
                    targetShader->SetFloat("u_WindSpeed", windSpeed);
                    targetShader->SetInt("u_HasAlbedoMap", (albedoID != 0) ? 1 : 0);
                    if (albedoID != 0) {
                        targetShader->SetInt("u_AlbedoMap", 0);
                        albedoTex->Bind(0);
                    }
                } else {
                    targetShader->SetInt("u_ShadowPass", 0);
                    SetupMaterial(targetShader, mat);
                }

                InstanceData inst;
                inst.Transform = cmd.Transform;
                inst.PrevTransform = cmd.PrevTransform;
                inst.EntityID = cmd.EntityID;
                RenderBatch(currentMesh, targetShader, { inst }, nullptr, cmd.SubmeshIndex, cmd.HasSubmesh);

                targetShader->SetInt("u_IsAnimated", 0);
                currentMesh = nullptr;
                currentMeshHandle = 0;
                continue;
            }

            bool stateChanged = false;
            if (currentMesh != mesh || cmd.MeshHandle != currentMeshHandle) stateChanged = true;
            if (currentShader != targetShader || targetShaderHandle != currentShaderHandle) stateChanged = true;
            if (cmd.HasSubmesh != currentHasSubmesh || (cmd.HasSubmesh && cmd.SubmeshIndex != currentSubmeshIndex)) stateChanged = true;
            if (currentTwoSided != twoSided) stateChanged = true;
            if (targetShader == s_Data->DepthPrePassShader.get()) {
                if (currentIsMasked != (isMasked ? 1 : 0)) stateChanged = true;
                if (isMasked) {
                    if (currentAlbedoID != albedoID) stateChanged = true;
                    if (std::abs(currentClip - clipVal) > 1e-4f) stateChanged = true;
                }
                if (currentUVScale != uvScale) stateChanged = true;
                if (currentUVOffset != uvOffset) stateChanged = true;
                if (currentWPO != wpo) stateChanged = true;
                if (std::abs(currentWindStrength - windStrength) > 1e-4f) stateChanged = true;
                if (std::abs(currentWindSpeed - windSpeed) > 1e-4f) stateChanged = true;
            } else {
                if (currentMaterialData != &mat) stateChanged = true;
            }

            if (stateChanged) {
                flushCurrentBatch();

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentShader = targetShader;
                currentShaderHandle = targetShaderHandle;
                currentMaterialData = &mat;
                currentSubmeshIndex = cmd.SubmeshIndex;
                currentHasSubmesh = cmd.HasSubmesh;

                currentShader->Bind();
                currentShader->SetInt("u_IsAnimated", 0);
                currentShader->SetFloat("u_Time", currentTime);
                currentShader->SetFloat("u_PrevTime", prevTime);

                if (currentTwoSided != twoSided) {
                    currentTwoSided = twoSided;
                    RenderCommand::SetCullFace(!currentTwoSided);
                    if (!currentTwoSided) RenderCommand::SetCullFaceMode(ECullMode::Back);
                }

                if (currentShader == s_Data->DepthPrePassShader.get()) {
                    currentIsMasked = isMasked ? 1 : 0;
                    currentShader->SetInt("u_IsMasked", currentIsMasked);
                    currentClip = clipVal;
                    currentShader->SetFloat("u_OpacityMaskClipValue", currentClip);
                    currentUVScale = uvScale;
                    currentShader->SetFloat2("u_UVScale", currentUVScale);
                    currentUVOffset = uvOffset;
                    currentShader->SetFloat2("u_UVOffset", currentUVOffset);
                    currentWPO = wpo;
                    currentShader->SetFloat3("u_WorldPositionOffset", currentWPO.x, currentWPO.y, currentWPO.z);
                    currentWindStrength = windStrength;
                    currentShader->SetFloat("u_WindStrength", currentWindStrength);
                    currentWindSpeed = windSpeed;
                    currentShader->SetFloat("u_WindSpeed", currentWindSpeed);

                    currentAlbedoID = albedoID;
                    currentHasAlbedo = (albedoID != 0) ? 1 : 0;
                    currentShader->SetInt("u_HasAlbedoMap", currentHasAlbedo);
                    if (currentHasAlbedo) {
                        currentShader->SetInt("u_AlbedoMap", 0);
                        albedoTex->Bind(0);
                    }
                } else {
                    currentShader->SetInt("u_ShadowPass", 0);
                    SetupMaterial(targetShader, mat);
                }
            }

            InstanceData inst;
            inst.Transform = cmd.Transform;
            inst.PrevTransform = cmd.PrevTransform;
            inst.EntityID = cmd.EntityID;
            batchInstances.push_back(inst);
        }

        flushCurrentBatch();

        for (uint32_t i = 0; i < 8; ++i) {
            GraphicsAPI::ColorMaski(i, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        }
        RenderCommand::SetDepthFunc(ECompareFunction::LessEqual);
    }

    void Renderer3D::DrawMeshInstanced(AssetHandle meshHandle, const std::vector<glm::mat4>& transforms,
                                        const Material& material, AssetHandle shaderHandle,
                                        const std::vector<int>& entityIDs) {
        if (transforms.empty()) return;
        Flush();

        Ref<Shader> shader = AssetManager::GetShader(shaderHandle);
        Shader* activeShader = (shader && shader->GetRendererID() != 0) ? shader.get() : (s_Data ? s_Data->MeshShader.get() : nullptr);
        if (!activeShader || activeShader->GetRendererID() == 0) return;

        if (activeShader->GetRendererID() != s_Data->BoundShaderID) {
            activeShader->Bind();
            s_Data->BoundShaderID = activeShader->GetRendererID();
        }
        if (s_Data->GlobalsUploaded.find(activeShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
            UploadGlobalUniforms(activeShader);
            s_Data->GlobalsUploaded.insert(activeShader->GetRendererID());
        }

        SetupMaterial(activeShader, material);

        Ref<Mesh> mesh = AssetManager::GetMesh(meshHandle);
        if (!mesh && s_Data) {
            if (s_Data->SphereMesh && s_Data->SphereMesh->Handle == meshHandle) mesh = s_Data->SphereMesh;
            else if (s_Data->CubeMesh && s_Data->CubeMesh->Handle == meshHandle) mesh = s_Data->CubeMesh;
            else if (s_Data->ConeMesh && s_Data->ConeMesh->Handle == meshHandle) mesh = s_Data->ConeMesh;
            else if (s_Data->CylinderMesh && s_Data->CylinderMesh->Handle == meshHandle) mesh = s_Data->CylinderMesh;
            else if (s_Data->TorusMesh && s_Data->TorusMesh->Handle == meshHandle) mesh = s_Data->TorusMesh;
            else mesh = s_Data->CubeMesh;
        }
        if (!mesh) return;

        std::vector<InstanceData> instances(transforms.size());
        for (size_t i = 0; i < transforms.size(); ++i) {
            instances[i].Transform = transforms[i];
            instances[i].PrevTransform = transforms[i]; // Default to current transform if no prev supplied
            instances[i].EntityID = (i < entityIDs.size()) ? entityIDs[i] : -1;
        }

        RenderBatch(mesh, activeShader, instances);
    }

    void Renderer3D::InitDeferred() {
        AssetHandle geomShader = AssetManager::ImportAsset("assets/shaders/DeferredGeometry.exsh");
        AssetHandle lightShader = AssetManager::ImportAsset("assets/shaders/DeferredLighting.exsh");
        s_Data->DeferredGeometryShader = AssetManager::GetShader(geomShader);
        s_Data->DeferredLightingShader = AssetManager::GetShader(lightShader);
    }

    bool Renderer3D::IsDeferredAvailable() {
        return s_Data && s_Data->DeferredGeometryShader && s_Data->DeferredLightingShader;
    }

    AssetHandle Renderer3D::GetDefaultMeshShaderHandle() {
        return s_Data ? s_Data->DefaultMeshShaderHandle : AssetHandle(0);
    }

    void Renderer3D::GeometryPass(const std::vector<DrawCommand>& commands) {
        if (!s_Data || !s_Data->DeferredGeometryShader || commands.empty()) return;
        Flush();

        Ref<Mesh> currentMesh = nullptr;
        AssetHandle currentMeshHandle = 0;
        AssetHandle currentShaderHandle = 0;
        Shader* currentShader = nullptr;
        const Material* currentMaterialData = nullptr;
        std::vector<InstanceData> batchInstances;
        std::vector<GPUInstanceMaterial> batchInstanceMaterials;
        uint32_t currentSubmeshIndex = 0;
        bool currentHasSubmesh = false;

        auto flushCurrentBatch = [&]() {
            if (batchInstances.empty() || !currentMesh || !currentShader) return;
            if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
            RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials, currentSubmeshIndex, currentHasSubmesh);
            batchInstances.clear();
            batchInstanceMaterials.clear();
        };

        for (const auto& cmd : commands) {
            if (cmd.BlendMode != EBlendMode::Opaque && cmd.BlendMode != EBlendMode::Masked) continue;

            Ref<Mesh> mesh = AssetManager::GetMesh(cmd.MeshHandle);
            if (!mesh) mesh = s_Data->CubeMesh;
            if (!mesh) continue;

            AssetHandle targetShaderHandle = (cmd.ShaderHandle != 0) ? cmd.ShaderHandle : s_Data->DefaultMeshShaderHandle;

            if (cmd.IsAnimated && cmd.BoneMatrices && !cmd.BoneMatrices->empty()) {
                flushCurrentBatch();

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentMaterialData = &cmd.GetMaterial();

                if (!currentShader || targetShaderHandle != currentShaderHandle) {
                    currentShaderHandle = targetShaderHandle;
                    Ref<Shader> shader = (currentShaderHandle != s_Data->DefaultMeshShaderHandle) ? AssetManager::GetShader(currentShaderHandle) : nullptr;
                    currentShader = (shader && shader->GetRendererID() != 0) ? shader.get() : s_Data->DeferredGeometryShader.get();

                    if (currentShader && currentShader->GetRendererID() != s_Data->BoundShaderID) {
                        currentShader->Bind();
                        s_Data->BoundShaderID = currentShader->GetRendererID();
                    }

                    if (currentShader && s_Data->GlobalsUploaded.find(currentShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
                        UploadGlobalUniforms(currentShader);
                        s_Data->GlobalsUploaded.insert(currentShader->GetRendererID());
                    }
                }

                if (currentShader) {
                    if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
                    currentShader->SetInt("u_IsAnimated", 1);
                    currentShader->SetMat4Array("u_BoneMatrices[0]", cmd.BoneMatrices->data(), (uint32_t)std::min<size_t>(cmd.BoneMatrices->size(), 100));

                    InstanceData inst;
                    inst.Transform = cmd.Transform;
                    inst.PrevTransform = cmd.PrevTransform;
                    inst.EntityID = cmd.EntityID;
                    RenderBatch(currentMesh, currentShader, { inst }, nullptr, cmd.SubmeshIndex, cmd.HasSubmesh);

                    currentShader->SetInt("u_IsAnimated", 0);
                }

                currentMesh = nullptr;
                currentMeshHandle = 0;
                continue;
            }

            Shader* targetShader = currentShader;
            if (!targetShader || targetShaderHandle != currentShaderHandle) {
                Ref<Shader> shader = (targetShaderHandle != s_Data->DefaultMeshShaderHandle) ? AssetManager::GetShader(targetShaderHandle) : nullptr;
                targetShader = (shader && shader->GetRendererID() != 0) ? shader.get() : s_Data->DeferredGeometryShader.get();
            }

            const Material& mat = cmd.GetMaterial();

            bool mustFlush = false;
            if (!currentMesh || cmd.MeshHandle != currentMeshHandle || currentMesh != mesh) mustFlush = true;
            if (!currentShader || targetShaderHandle != currentShaderHandle || currentShader != targetShader) mustFlush = true;
            if (!currentMaterialData || !CanBatchMaterial(targetShader, mat, *currentMaterialData)) mustFlush = true;
            if (cmd.HasSubmesh != currentHasSubmesh || (cmd.HasSubmesh && cmd.SubmeshIndex != currentSubmeshIndex)) mustFlush = true;

            if (mustFlush) {
                flushCurrentBatch();

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentMaterialData = &mat;
                currentSubmeshIndex = cmd.SubmeshIndex;
                currentHasSubmesh = cmd.HasSubmesh;

                if (!currentShader || targetShaderHandle != currentShaderHandle) {
                    currentShaderHandle = targetShaderHandle;
                    currentShader = targetShader;

                    if (currentShader && currentShader->GetRendererID() != s_Data->BoundShaderID) {
                        currentShader->Bind();
                        s_Data->BoundShaderID = currentShader->GetRendererID();
                    }

                    if (currentShader && s_Data->GlobalsUploaded.find(currentShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
                        UploadGlobalUniforms(currentShader);
                        s_Data->GlobalsUploaded.insert(currentShader->GetRendererID());
                    }
                }
            }

            InstanceData inst;
            inst.Transform = cmd.Transform;
            inst.PrevTransform = cmd.PrevTransform;
            inst.EntityID = cmd.EntityID;
            batchInstances.push_back(inst);
            batchInstanceMaterials.push_back(ToGPUInstanceMaterial(mat));
        }

        flushCurrentBatch();
    }

    glm::mat4 Renderer3D::GetViewMatrix() {
        return s_Data ? s_Data->View : glm::mat4(1.0f);
    }

    glm::vec3 Renderer3D::GetSunDirection() {
        if (s_Data && !s_Data->DirectionalLights.empty()) {
            return s_Data->DirectionalLights[0].Direction;
        }
        return glm::normalize(glm::vec3(-0.4f, -0.8f, -0.4f));
    }

    glm::vec3 Renderer3D::GetSunColor() {
        if (s_Data && !s_Data->DirectionalLights.empty()) {
            return s_Data->DirectionalLights[0].Color * s_Data->DirectionalLights[0].Intensity;
        }
        return { 0.0f, 0.0f, 0.0f };
    }

    const DirectionalLight* Renderer3D::GetPrimaryDirectionalLight() {
        if (s_Data && !s_Data->DirectionalLights.empty()) {
            return &s_Data->DirectionalLights[0];
        }
        return nullptr;
    }

    void Renderer3D::LightingPass(const std::vector<DrawCommand>& /*commands*/) {
        if (!s_Data->DeferredLightingShader) return;

        // Disable depth test/write for fullscreen quad
        RenderCommand::SetDepthTest(false);
        RenderCommand::SetDepthMask(false);

        auto* shader = s_Data->DeferredLightingShader.get();
        shader->Bind();
        s_Data->BoundShaderID = shader->GetRendererID();

        // Ensure global uniform buffers are bound to slots 0 (Camera), 1 (Light), 2 (Sky)
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 0, s_Data->CameraUBO);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 1, s_Data->LightUBO);
        GraphicsAPI::BindBufferBase(GL_UNIFORM_BUFFER, 2, s_Data->SkyUBO);

        // Bind G-buffer textures (attachments 0, 1 of the current GBuffer FBO, depth, emissive, custom data)
        auto& rp = Application::Get().GetRenderPipeline();
        auto gbuffer = rp.GetGBufferFBO();
        if (gbuffer) {
            GraphicsAPI::ActiveTexture(GL_TEXTURE0);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(0));
            shader->SetInt("u_GBufferA", 0);

            GraphicsAPI::ActiveTexture(GL_TEXTURE1);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(1));
            shader->SetInt("u_GBufferB", 1);

            GraphicsAPI::ActiveTexture(GL_TEXTURE3);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetDepthAttachmentRendererID());
            shader->SetInt("u_SceneDepth", 3);

            GraphicsAPI::ActiveTexture(GL_TEXTURE4);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(4));
            shader->SetInt("u_GBufferE", 4);

            GraphicsAPI::ActiveTexture(GL_TEXTURE24);
            GraphicsAPI::BindTexture(GL_TEXTURE_2D, gbuffer->GetColorAttachmentRendererID(5));
            shader->SetInt("u_GBufferF", 24);
        }

        // Upload lighting, CSM, point light shadows, reflection probes
        UploadGlobalUniforms(shader);

        // Fullscreen quad
        GraphicsAPI::BindVertexArray(s_Data->QuadVAO);
        GraphicsAPI::DrawArrays(GL_TRIANGLE_STRIP, 0, 4);

        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthMask(true);
    }

    void Renderer3D::OpaquePass(const std::vector<DrawCommand>& commands, bool customOnly) {
        if (commands.empty() || !s_Data) return;
        Flush();

        bool prevTonemap = s_Data->TonemapOutput;
        if (customOnly) {
            s_Data->TonemapOutput = false;
        }

        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthFunc(ECompareFunction::LessEqual);
        RenderCommand::SetBlend(false);

        Ref<Mesh> currentMesh = nullptr;
        AssetHandle currentMeshHandle = 0;
        AssetHandle currentShaderHandle = 0;
        Shader* currentShader = nullptr;
        const Material* currentMaterialData = nullptr;
        std::vector<InstanceData> batchInstances;
        std::vector<GPUInstanceMaterial> batchInstanceMaterials;
        uint32_t currentSubmeshIndex = 0;
        bool currentHasSubmesh = false;

        for (const auto& cmd : commands) {
            if (cmd.BlendMode != EBlendMode::Opaque && cmd.BlendMode != EBlendMode::Masked) continue;
            if (customOnly && (cmd.ShaderHandle == 0 || cmd.ShaderHandle == s_Data->DefaultMeshShaderHandle)) continue;

            Ref<Mesh> mesh = AssetManager::GetMesh(cmd.MeshHandle);
            if (!mesh) mesh = s_Data->CubeMesh;
            if (!mesh) continue;

            if (cmd.IsAnimated && cmd.BoneMatrices && !cmd.BoneMatrices->empty()) {
                if (!batchInstances.empty() && currentMesh && currentShader) {
                    if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
                    RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials, currentSubmeshIndex, currentHasSubmesh);
                    batchInstances.clear();
                    batchInstanceMaterials.clear();
                }

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentMaterialData = &cmd.GetMaterial();
                currentSubmeshIndex = cmd.SubmeshIndex;
                currentHasSubmesh = cmd.HasSubmesh;

                if (!currentShader || cmd.ShaderHandle != currentShaderHandle) {
                    currentShaderHandle = cmd.ShaderHandle;
                    Ref<Shader> shader = AssetManager::GetShader(currentShaderHandle);
                    currentShader = (shader && shader->GetRendererID() != 0) ? shader.get() : (s_Data ? s_Data->MeshShader.get() : nullptr);

                    if (currentShader && currentShader->GetRendererID() != s_Data->BoundShaderID) {
                        currentShader->Bind();
                        s_Data->BoundShaderID = currentShader->GetRendererID();
                    }

                    if (currentShader && s_Data->GlobalsUploaded.find(currentShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
                        UploadGlobalUniforms(currentShader);
                        s_Data->GlobalsUploaded.insert(currentShader->GetRendererID());
                    }
                    if (customOnly && currentShader) {
                        currentShader->SetInt("u_TonemapOutput", 0);
                    }
                }

                if (currentShader) {
                    if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
                    currentShader->SetInt("u_IsAnimated", 1);
                    currentShader->SetMat4Array("u_BoneMatrices[0]", cmd.BoneMatrices->data(), (uint32_t)std::min<size_t>(cmd.BoneMatrices->size(), 100));

                    InstanceData inst;
                    inst.Transform = cmd.Transform;
                    inst.PrevTransform = cmd.PrevTransform;
                    inst.EntityID = cmd.EntityID;
                    RenderBatch(currentMesh, currentShader, { inst }, nullptr, cmd.SubmeshIndex, cmd.HasSubmesh);

                    currentShader->SetInt("u_IsAnimated", 0);
                }

                currentMesh = nullptr;
                currentMeshHandle = 0;
                continue;
            }

            Shader* targetShader = currentShader;
            if (!targetShader || cmd.ShaderHandle != currentShaderHandle) {
                Ref<Shader> shader = AssetManager::GetShader(cmd.ShaderHandle);
                targetShader = (shader && shader->GetRendererID() != 0) ? shader.get() : (s_Data ? s_Data->MeshShader.get() : nullptr);
            }

            const Material& mat = cmd.GetMaterial();

            bool mustFlush = false;
            if (!currentMesh || cmd.MeshHandle != currentMeshHandle || currentMesh != mesh) mustFlush = true;
            if (!currentShader || cmd.ShaderHandle != currentShaderHandle || currentShader != targetShader) mustFlush = true;
            if (!currentMaterialData || !CanBatchMaterial(targetShader, mat, *currentMaterialData)) mustFlush = true;
            if (cmd.HasSubmesh != currentHasSubmesh || (cmd.HasSubmesh && cmd.SubmeshIndex != currentSubmeshIndex)) mustFlush = true;

            if (mustFlush) {
                if (!batchInstances.empty() && currentMesh && currentShader) {
                    if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
                    RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials, currentSubmeshIndex, currentHasSubmesh);
                    batchInstances.clear();
                    batchInstanceMaterials.clear();
                }

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentMaterialData = &mat;
                currentSubmeshIndex = cmd.SubmeshIndex;
                currentHasSubmesh = cmd.HasSubmesh;

                if (!currentShader || cmd.ShaderHandle != currentShaderHandle) {
                    currentShaderHandle = cmd.ShaderHandle;
                    currentShader = targetShader;

                    if (currentShader && currentShader->GetRendererID() != s_Data->BoundShaderID) {
                        currentShader->Bind();
                        s_Data->BoundShaderID = currentShader->GetRendererID();
                    }

                    if (currentShader && s_Data->GlobalsUploaded.find(currentShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
                        UploadGlobalUniforms(currentShader);
                        s_Data->GlobalsUploaded.insert(currentShader->GetRendererID());
                    }
                    if (customOnly && currentShader) {
                        currentShader->SetInt("u_TonemapOutput", 0);
                    }
                }
            }

            InstanceData inst;
            inst.Transform = cmd.Transform;
            inst.PrevTransform = cmd.PrevTransform;
            inst.EntityID = cmd.EntityID;
            batchInstances.push_back(inst);
            batchInstanceMaterials.push_back(ToGPUInstanceMaterial(mat));
        }

        if (!batchInstances.empty() && currentMesh && currentShader) {
            if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
            RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials);
        }

        if (customOnly) {
            s_Data->TonemapOutput = prevTonemap;
        }
    }

    void Renderer3D::CustomOpaquePass(const std::vector<DrawCommand>& /*commands*/) {
        // Custom opaque/masked materials are rendered directly into the G-Buffer in GeometryPass.
    }

    void Renderer3D::TransparentPass(const std::vector<DrawCommand>& commands) {
        if (commands.empty()) return;
        Flush();

        // Filter and sort transparent commands back-to-front (furthest from camera first)
        std::vector<DrawCommand> transparentCommands;
        transparentCommands.reserve(commands.size());
        for (auto cmd : commands) {
            if (cmd.BlendMode == EBlendMode::Opaque || cmd.BlendMode == EBlendMode::Masked) continue;

            if (cmd.SortDistance <= 0.0f && s_Data) {
                cmd.SortDistance = glm::distance(s_Data->CameraPosition, glm::vec3(cmd.Transform[3]));
            }
            transparentCommands.push_back(cmd);
        }

        if (transparentCommands.empty()) return;

        std::stable_sort(transparentCommands.begin(), transparentCommands.end(), [](const DrawCommand& a, const DrawCommand& b) {
            if (std::abs(a.SortDistance - b.SortDistance) > 1e-4f) {
                return a.SortDistance > b.SortDistance; // Back-to-front: further first
            }
            return a.EntityID < b.EntityID;
        });

        RenderCommand::SetBlend(true);
        GraphicsAPI::BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        RenderCommand::SetDepthMask(false);

        Ref<Mesh> currentMesh = nullptr;
        AssetHandle currentMeshHandle = 0;
        AssetHandle currentShaderHandle = 0;
        Shader* currentShader = nullptr;
        const Material* currentMaterialData = nullptr;
        std::vector<InstanceData> batchInstances;
        std::vector<GPUInstanceMaterial> batchInstanceMaterials;
        uint32_t currentSubmeshIndex = 0;
        bool currentHasSubmesh = false;

        for (const auto& cmd : transparentCommands) {
            Ref<Mesh> mesh = AssetManager::GetMesh(cmd.MeshHandle);
            if (!mesh) mesh = s_Data->CubeMesh;
            if (!mesh) continue;

            Shader* targetShader = currentShader;
            if (!targetShader || cmd.ShaderHandle != currentShaderHandle) {
                Ref<Shader> shader = AssetManager::GetShader(cmd.ShaderHandle);
                targetShader = (shader && shader->GetRendererID() != 0) ? shader.get() : (s_Data ? s_Data->MeshShader.get() : nullptr);
            }

            const Material& mat = cmd.GetMaterial();

            bool mustFlush = false;
            if (!currentMesh || cmd.MeshHandle != currentMeshHandle || currentMesh != mesh) mustFlush = true;
            if (!currentShader || cmd.ShaderHandle != currentShaderHandle || currentShader != targetShader) mustFlush = true;
            if (!currentMaterialData || !CanBatchMaterial(targetShader, mat, *currentMaterialData)) mustFlush = true;
            if (cmd.HasSubmesh != currentHasSubmesh || (cmd.HasSubmesh && cmd.SubmeshIndex != currentSubmeshIndex)) mustFlush = true;

            if (mustFlush) {
                if (!batchInstances.empty() && currentMesh && currentShader) {
                    if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
                    RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials, currentSubmeshIndex, currentHasSubmesh);
                    batchInstances.clear();
                    batchInstanceMaterials.clear();
                }

                currentMesh = mesh;
                currentMeshHandle = cmd.MeshHandle;
                currentMaterialData = &mat;
                currentSubmeshIndex = cmd.SubmeshIndex;
                currentHasSubmesh = cmd.HasSubmesh;

                if (!currentShader || cmd.ShaderHandle != currentShaderHandle) {
                    currentShaderHandle = cmd.ShaderHandle;
                    currentShader = targetShader;

                    if (currentShader && currentShader->GetRendererID() != s_Data->BoundShaderID) {
                        currentShader->Bind();
                        s_Data->BoundShaderID = currentShader->GetRendererID();
                    }

                    if (currentShader && s_Data->GlobalsUploaded.find(currentShader->GetRendererID()) == s_Data->GlobalsUploaded.end()) {
                        UploadGlobalUniforms(currentShader);
                        s_Data->GlobalsUploaded.insert(currentShader->GetRendererID());
                    }
                }
            }

            InstanceData inst;
            inst.Transform = cmd.Transform;
            inst.PrevTransform = cmd.PrevTransform;
            inst.EntityID = cmd.EntityID;
            batchInstances.push_back(inst);
            batchInstanceMaterials.push_back(ToGPUInstanceMaterial(mat));
        }

        if (!batchInstances.empty() && currentMesh && currentShader) {
            if (currentMaterialData) SetupMaterial(currentShader, *currentMaterialData);
            RenderBatch(currentMesh, currentShader, batchInstances, &batchInstanceMaterials, currentSubmeshIndex, currentHasSubmesh);
        }

        RenderCommand::SetDepthMask(true);
        RenderCommand::SetBlend(false);
    }

    void Renderer3D::RenderBatch(const Ref<Mesh>& mesh, Shader* shader, const std::vector<InstanceData>& instances, const std::vector<GPUInstanceMaterial>* instanceMaterials, uint32_t submeshIndex, bool hasSubmesh) {
        if (!mesh || instances.empty()) return;

        bool wireframe = s_Data && s_Data->WireframeMode;
        if (wireframe) {
            RenderCommand::SetPolygonMode(EPolygonFace::FrontAndBack, EPolygonMode::Line);
        }

        uint32_t vao = mesh->GetVAO();
        if (mesh->GetConfiguredInstanceVBO() != s_Data->InstanceVBO || s_Data->InstancedVAOs.find(vao) == s_Data->InstancedVAOs.end()) {
            GraphicsAPI::BindVertexArray(vao);
            GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->InstanceVBO);
            
            GLsizei stride = sizeof(InstanceData);
            for (int i = 0; i < 4; ++i) {
                GraphicsAPI::EnableVertexAttribArray(5 + i);
                GraphicsAPI::VertexAttribPointer(5 + i, 4, GL_FLOAT, GL_FALSE, stride, (void*)(offsetof(InstanceData, Transform) + i * sizeof(glm::vec4)));
                GraphicsAPI::VertexAttribDivisor(5 + i, 1);
            }
            
            for (int i = 0; i < 4; ++i) {
                GraphicsAPI::EnableVertexAttribArray(10 + i);
                GraphicsAPI::VertexAttribPointer(10 + i, 4, GL_FLOAT, GL_FALSE, stride, (void*)(offsetof(InstanceData, PrevTransform) + i * sizeof(glm::vec4)));
                GraphicsAPI::VertexAttribDivisor(10 + i, 1);
            }
            
            GraphicsAPI::EnableVertexAttribArray(9);
            GraphicsAPI::VertexAttribIPointer(9, 1, GL_INT, stride, (void*)offsetof(InstanceData, EntityID));
            GraphicsAPI::VertexAttribDivisor(9, 1);

            s_Data->InstancedVAOs.insert(vao);
            mesh->SetConfiguredInstanceVBO(s_Data->InstanceVBO);
        }

        bool hasInstMats = (instanceMaterials && !instanceMaterials->empty() && shader && shader->HasInstanceMaterialBlock());
        if (shader && shader->HasInstanceMaterialBlock()) {
            shader->SetInt("u_HasInstanceMaterials", hasInstMats ? 1 : 0);
        }

        const size_t maxInstances = 512;
        size_t count = instances.size();
        for (size_t offset = 0; offset < count; offset += maxInstances) {
            size_t batchSize = std::min(maxInstances, count - offset);
            
            GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, s_Data->InstanceVBO);
            GraphicsAPI::BufferSubData(GL_ARRAY_BUFFER, 0, batchSize * sizeof(InstanceData), &instances[offset]);
            GraphicsAPI::BindBuffer(GL_ARRAY_BUFFER, 0);

            if (hasInstMats && s_Data->InstanceMaterialUBO != 0) {
                GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, s_Data->InstanceMaterialUBO);
                GraphicsAPI::BufferSubData(GL_UNIFORM_BUFFER, 0, batchSize * sizeof(GPUInstanceMaterial), &(*instanceMaterials)[offset]);
                GraphicsAPI::BindBuffer(GL_UNIFORM_BUFFER, 0);
            }

            if (hasSubmesh) {
                mesh->DrawSubmeshInstanced(submeshIndex, (uint32_t)batchSize);
            } else {
                mesh->DrawInstanced((uint32_t)batchSize);
            }
            if (s_Data) {
                s_Data->Stats.DrawCalls++;
                s_Data->Stats.Instances += (uint32_t)batchSize;
            }
        }
        
        if (wireframe) {
            RenderCommand::SetPolygonMode(EPolygonFace::FrontAndBack, EPolygonMode::Fill);
        }
        
        GraphicsAPI::BindVertexArray(0);
    }

    void Renderer3D::UnregisterInstancedVAO(uint32_t vao)
    {
        if (s_Data && vao != 0) {
            s_Data->InstancedVAOs.erase(vao);
        }
    }

    bool Renderer3D::IsVAOInstanced(uint32_t vao)
    {
        if (s_Data && vao != 0) {
            return s_Data->InstancedVAOs.find(vao) != s_Data->InstancedVAOs.end();
        }
        return false;
    }

}