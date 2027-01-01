#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIBindlessHeap.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include "EmbeddedShaders.h"
#include <fstream>
#include <sstream>
#include <algorithm>

namespace Engivix {

    // =========================================================================
    // Ray Tracing Constant Buffer Structures & HLSL Loading
    // =========================================================================

    struct RayTracingShadowConstantsData {
        glm::mat4 InvViewProj;
        glm::mat4 ShadowPrevViewProj;
        glm::vec4 LightDirection;
        glm::vec4 ShadowParams;
        glm::vec2 ScreenSize;
        glm::vec2 InvScreenSize;
        glm::vec4 ShadowTemporalParams;
    };
    static_assert(offsetof(RayTracingShadowConstantsData, InvViewProj) == 0);
    static_assert(offsetof(RayTracingShadowConstantsData, ShadowPrevViewProj) == 64);
    static_assert(offsetof(RayTracingShadowConstantsData, LightDirection) == 128);
    static_assert(offsetof(RayTracingShadowConstantsData, ShadowParams) == 144);
    static_assert(offsetof(RayTracingShadowConstantsData, ScreenSize) == 160);
    static_assert(offsetof(RayTracingShadowConstantsData, InvScreenSize) == 168);
    static_assert(offsetof(RayTracingShadowConstantsData, ShadowTemporalParams) == 176);
    static_assert(sizeof(RayTracingShadowConstantsData) == 192);
    static_assert((sizeof(RayTracingShadowConstantsData) % 16) == 0);

    struct RayTracingReflectionConstantsData {
        glm::mat4 ReflInvViewProj;
        glm::mat4 ReflViewProj;
        glm::mat4 ReflPrevViewProj;
        glm::vec4 CameraPos;
        glm::vec4 ReflectionParams;
        glm::vec2 ReflScreenSize;
        glm::vec2 ReflInvScreenSize;
        glm::vec4 SunDirIntensity;
        glm::vec4 SunColor;
        glm::vec4 AmbientAndCount;
        glm::vec4 ReflTemporalParams;
    };
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflInvViewProj) == 0);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflViewProj) == 64);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflPrevViewProj) == 128);
    static_assert(offsetof(RayTracingReflectionConstantsData, CameraPos) == 192);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflectionParams) == 208);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflScreenSize) == 224);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflInvScreenSize) == 232);
    static_assert(offsetof(RayTracingReflectionConstantsData, SunDirIntensity) == 240);
    static_assert(offsetof(RayTracingReflectionConstantsData, SunColor) == 256);
    static_assert(offsetof(RayTracingReflectionConstantsData, AmbientAndCount) == 272);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflTemporalParams) == 288);
    static_assert(sizeof(RayTracingReflectionConstantsData) == 304);
    static_assert((sizeof(RayTracingReflectionConstantsData) % 16) == 0);

    std::string NVRHISceneRenderer::LoadRayTracingSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/RayTracing.hlsl",
            "../EngineContent/Shaders/NVRHI/RayTracing.hlsl",
            "../../EngineContent/Shaders/NVRHI/RayTracing.hlsl"
        };

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string content = buffer.str();
                if (!content.empty()) return content;
            }
        }

        std::string resolved = VFS::Resolve("Engine://Shaders/NVRHI/RayTracing.hlsl");
        if (!resolved.empty()) {
            std::ifstream file(resolved);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                return buffer.str();
            }
        }
        return std::string(EmbeddedShaders::RayTracing);
    }

    bool NVRHISceneRenderer::IsRayTracingSupported() const {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;
        return dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct) &&
               dev->queryFeatureSupport(nvrhi::Feature::RayQuery);
    }

    bool NVRHISceneRenderer::CreateRayTracingResources(uint32_t width, uint32_t height) {
        auto dev = NVRHIContext::GetDevice();
        if (!dev || width == 0 || height == 0) return false;

        if (!m_Impl->RayTracedShadowMaskTexture ||
            m_Impl->RayTracedShadowMaskTexture->getDesc().width != width ||
            m_Impl->RayTracedShadowMaskTexture->getDesc().height != height) {

            nvrhi::TextureDesc shadowDesc;
            shadowDesc.width = width;
            shadowDesc.height = height;
            shadowDesc.format = nvrhi::Format::R8_UNORM;
            shadowDesc.isShaderResource = true;
            shadowDesc.isUAV = true;
            shadowDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            shadowDesc.keepInitialState = true;
            shadowDesc.debugName = "RayTracedShadowMask";
            m_Impl->RayTracedShadowMaskTexture = dev->createTexture(shadowDesc);
            if (!m_Impl->RayTracedShadowMaskTexture) return false;

            shadowDesc.debugName = "RayTracedShadowHistory";
            m_Impl->RayTracedShadowHistoryTexture = dev->createTexture(shadowDesc);
            if (!m_Impl->RayTracedShadowHistoryTexture) return false;

            m_Impl->RayTracedShadowsBindingSet = nullptr;
            m_Impl->RTHasPrevViewProj = false;
        }

        if (!m_Impl->RayTracedReflectionsTexture ||
            m_Impl->RayTracedReflectionsTexture->getDesc().width != width ||
            m_Impl->RayTracedReflectionsTexture->getDesc().height != height) {

            nvrhi::TextureDesc reflDesc;
            reflDesc.width = width;
            reflDesc.height = height;
            reflDesc.format = nvrhi::Format::RGBA16_FLOAT;
            reflDesc.isShaderResource = true;
            reflDesc.isUAV = true;
            reflDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            reflDesc.keepInitialState = true;
            reflDesc.debugName = "RayTracedReflections";
            m_Impl->RayTracedReflectionsTexture = dev->createTexture(reflDesc);
            if (!m_Impl->RayTracedReflectionsTexture) return false;

            reflDesc.debugName = "RayTracedReflectionsRaw";
            m_Impl->RayTracedReflectionsRawTexture = dev->createTexture(reflDesc);
            if (!m_Impl->RayTracedReflectionsRawTexture) return false;

            reflDesc.debugName = "RayTracedReflectionsHistory";
            m_Impl->RayTracedReflectionsHistoryTexture = dev->createTexture(reflDesc);
            if (!m_Impl->RayTracedReflectionsHistoryTexture) return false;

            m_Impl->RayTracedReflectionsBindingSet = nullptr;
            m_Impl->RayTracedReflectionsDenoiseBindingSet = nullptr;
            m_Impl->RTHasPrevViewProj = false;
        }

        if (!m_Impl->RayTracingShadowCB) {
            m_Impl->RayTracingShadowCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(RayTracingShadowConstantsData),
                "NVRHIScene_RayTracingShadowCB",
                true
            );
        }

        if (!m_Impl->RayTracingReflectionCB) {
            m_Impl->RayTracingReflectionCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(RayTracingReflectionConstantsData),
                "NVRHIScene_RayTracingReflectionCB",
                true
            );
        }

        return m_Impl->RayTracedShadowMaskTexture && m_Impl->RayTracedReflectionsTexture && m_Impl->RayTracingShadowCB && m_Impl->RayTracingReflectionCB;
    }

    void NVRHISceneRenderer::DestroyRayTracingResources() {
        m_Impl->RayTracedShadowMaskTexture = nullptr;
        m_Impl->RayTracedShadowHistoryTexture = nullptr;
        m_Impl->RayTracedReflectionsTexture = nullptr;
        m_Impl->RayTracedReflectionsRawTexture = nullptr;
        m_Impl->RayTracedReflectionsHistoryTexture = nullptr;
        m_Impl->RayTracingShadowCB = nullptr;
        m_Impl->RayTracingReflectionCB = nullptr;

        m_Impl->RayTracedShadowsPipeline = nullptr;
        m_Impl->RayTracedShadowsBindingSet = nullptr;
        m_Impl->RayTracedShadowsBindingLayout = nullptr;
        m_Impl->RayTracedShadowsCS = nullptr;

        m_Impl->RayTracedReflectionsPipeline = nullptr;
        m_Impl->RayTracedReflectionsBindingSet = nullptr;
        m_Impl->RayTracedReflectionsBindingLayout = nullptr;
        m_Impl->RayTracedReflectionsCS = nullptr;
        m_Impl->RayTracedReflectionsDenoisePipeline = nullptr;
        m_Impl->RayTracedReflectionsDenoiseBindingSet = nullptr;
        m_Impl->RayTracedReflectionsDenoiseBindingLayout = nullptr;
        m_Impl->RayTracedReflectionsDenoiseCS = nullptr;
        m_Impl->CurrentRayTracedReflectionsLitTex = nullptr;
        m_Impl->CurrentRayTracedReflectionsSkyboxTex = nullptr;

        m_Impl->TLAS = nullptr;
        m_Impl->TLASAllocatedCapacity = 0;
        m_Impl->TLASBuilt = false;
        m_Impl->TLASForceRebuild = false;
        m_Impl->TLASFramesSinceRebuild = 0;
        m_Impl->RTInstanceMaterialBuffer = nullptr;
        m_Impl->RTInstanceMaterialCapacity = 0;
        m_Impl->RTInstanceMaterialCount = 0;
        m_Impl->RTGlobalVertexBuffer = nullptr;
        m_Impl->RTGlobalIndexBuffer = nullptr;
        m_Impl->RTGlobalVertexCapacity = 0;
        m_Impl->RTGlobalIndexCapacity = 0;
        m_Impl->RTGlobalVerticesCPU.clear();
        m_Impl->RTGlobalIndicesCPU.clear();
        m_Impl->BLASGeomMap.clear();
        m_Impl->RTGlobalGeomDirty = false;
        m_Impl->RTHasPrevViewProj = false;
        m_Impl->RTFrameIndex = 0;
        m_Impl->PrevTLASInstances.clear();
        m_Impl->BLASCache.clear();
    }

    bool NVRHISceneRenderer::InitRayTracingPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;
        if (!IsRayTracingSupported()) return false;

        if (!m_Impl->RayTracedShadowsPipeline) {
            std::string source = LoadRayTracingSource();
            if (source.empty()) return false;

            auto currentBackend = NVRHIContext::GetBackend();
            ShaderCompileOptions opts;
            opts.source = source;
            opts.entryPoint = "RayTracedShadowsCS";
            opts.stage = nvrhi::ShaderType::Compute;
            opts.targetBackend = currentBackend;
            opts.debugName = "RayTracedShadowsCS";

            auto result = NVRHIShaderCompiler::Compile(opts);
            if (!result.success || result.bytecode.empty()) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile RayTracedShadowsCS: {}", result.errorMessage);
                return false;
            }

            nvrhi::ShaderDesc shaderDesc(nvrhi::ShaderType::Compute);
            shaderDesc.debugName = "RayTracedShadowsCS";
            m_Impl->RayTracedShadowsCS = dev->createShader(shaderDesc, result.bytecode.data(), result.bytecode.size());
            if (!m_Impl->RayTracedShadowsCS) return false;

            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::RayTracingAccelStruct(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(11)); // HistoryShadowTexture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_Impl->RayTracedShadowsBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_Impl->RayTracedShadowsBindingLayout) return false;

            nvrhi::ComputePipelineDesc pipeDesc;
            pipeDesc.setComputeShader(m_Impl->RayTracedShadowsCS.Get());
            pipeDesc.addBindingLayout(m_Impl->RayTracedShadowsBindingLayout.Get());
            m_Impl->RayTracedShadowsPipeline = dev->createComputePipeline(pipeDesc);
            if (!m_Impl->RayTracedShadowsPipeline) return false;
        }

        if (!m_Impl->RayTracedReflectionsPipeline) {
            std::string source = LoadRayTracingSource();
            if (source.empty()) return false;

            auto currentBackend = NVRHIContext::GetBackend();
            const bool useBindlessRT = (currentBackend == NVRHIBackend::D3D12 || currentBackend == NVRHIBackend::Vulkan) &&
                                       NVRHIBindlessHeap::Get().IsInitialized() &&
                                       NVRHIBindlessHeap::Get().GetBindingLayout() != nullptr;
            ShaderCompileOptions opts;
            opts.source = source;
            opts.entryPoint = "RayTracedReflectionsCS";
            opts.stage = nvrhi::ShaderType::Compute;
            opts.targetBackend = currentBackend;
            opts.debugName = "RayTracedReflectionsCS";
            if (useBindlessRT) {
                opts.defines.push_back({ "ENGIVIX_BINDLESS_RT", "1" });
            }

            auto result = NVRHIShaderCompiler::Compile(opts);
            if (!result.success || result.bytecode.empty()) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile RayTracedReflectionsCS: {}", result.errorMessage);
                return false;
            }

            nvrhi::ShaderDesc shaderDesc(nvrhi::ShaderType::Compute);
            shaderDesc.debugName = "RayTracedReflectionsCS";
            m_Impl->RayTracedReflectionsCS = dev->createShader(shaderDesc, result.bytecode.data(), result.bytecode.size());
            if (!m_Impl->RayTracedReflectionsCS) return false;

            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::RayTracingAccelStruct(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4)); // SceneColor (Deferred Lit Texture)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5)); // Skybox (PrefilterEnvTexture)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(6)); // RTInstanceMaterials
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(8)); // RTGlobalVertices (Normal + UV)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9)); // RTGlobalIndices
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(12)); // GBufferAlbedo (rgb: Albedo, a: Metallic) for PBR Fresnel
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_Impl->RayTracedReflectionsBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_Impl->RayTracedReflectionsBindingLayout) return false;

            nvrhi::ComputePipelineDesc pipeDesc;
            pipeDesc.setComputeShader(m_Impl->RayTracedReflectionsCS.Get());
            pipeDesc.addBindingLayout(m_Impl->RayTracedReflectionsBindingLayout.Get());
            if (useBindlessRT) {
                pipeDesc.addBindingLayout(NVRHIBindlessHeap::Get().GetBindingLayout());
            }
            m_Impl->RayTracedReflectionsPipeline = dev->createComputePipeline(pipeDesc);
            if (!m_Impl->RayTracedReflectionsPipeline) return false;
        }

        if (!m_Impl->RayTracedReflectionsDenoisePipeline) {
            std::string source = LoadRayTracingSource();
            if (source.empty()) return false;

            ShaderCompileOptions opts;
            opts.source = source;
            opts.entryPoint = "RayTracedReflectionsDenoiseCS";
            opts.stage = nvrhi::ShaderType::Compute;
            opts.targetBackend = NVRHIContext::GetBackend();
            opts.debugName = "RayTracedReflectionsDenoiseCS";

            auto result = NVRHIShaderCompiler::Compile(opts);
            if (!result.success || result.bytecode.empty()) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile RayTracedReflectionsDenoiseCS: {}", result.errorMessage);
                return false;
            }

            nvrhi::ShaderDesc shaderDesc(nvrhi::ShaderType::Compute);
            shaderDesc.debugName = "RayTracedReflectionsDenoiseCS";
            m_Impl->RayTracedReflectionsDenoiseCS = dev->createShader(shaderDesc, result.bytecode.data(), result.bytecode.size());
            if (!m_Impl->RayTracedReflectionsDenoiseCS) return false;

            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // DepthTexture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // NormalTexture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // RoughnessMetalTexture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(7)); // RawReflectionsTexture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(10)); // HistoryReflectionsTexture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0)); // OutReflections (denoised)
            m_Impl->RayTracedReflectionsDenoiseBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_Impl->RayTracedReflectionsDenoiseBindingLayout) return false;

            nvrhi::ComputePipelineDesc pipeDesc;
            pipeDesc.setComputeShader(m_Impl->RayTracedReflectionsDenoiseCS.Get());
            pipeDesc.addBindingLayout(m_Impl->RayTracedReflectionsDenoiseBindingLayout.Get());
            m_Impl->RayTracedReflectionsDenoisePipeline = dev->createComputePipeline(pipeDesc);
            if (!m_Impl->RayTracedReflectionsDenoisePipeline) return false;
        }

        return true;
    }

    nvrhi::rt::IAccelStruct* NVRHISceneRenderer::GetOrCreateBLAS(const Ref<Mesh>& mesh, nvrhi::ICommandList* cl) {
        if (!mesh || !cl) return nullptr;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct)) return nullptr;

        uint64_t key = (mesh->Handle != 0) ? static_cast<uint64_t>(mesh->Handle) : reinterpret_cast<uint64_t>(mesh.get());
        auto it = m_Impl->BLASCache.find(key);
        if (it != m_Impl->BLASCache.end() && it->second) {
            return it->second.Get();
        }

        MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
        if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0 || geom.vertexCount == 0) {
            return nullptr;
        }

        std::vector<nvrhi::rt::GeometryDesc> geomDescs;
        const auto& submeshes = mesh->GetSubmeshes();
        geomDescs.reserve(submeshes.empty() ? 1 : submeshes.size());

        for (const auto& sub : submeshes) {
            if (sub.IndexCount == 0 || sub.BaseIndex + sub.IndexCount > geom.indexCount) continue;
            if (sub.BaseVertex >= geom.vertexCount) continue;

            nvrhi::rt::GeometryTriangles triangles;
            triangles.setVertexBuffer(geom.vertexBuffer.Get())
                     .setVertexFormat(nvrhi::Format::RGB32_FLOAT)
                     .setVertexStride(sizeof(Vertex))
                     .setVertexCount(geom.vertexCount - sub.BaseVertex)
                     .setVertexOffset(static_cast<uint64_t>(sub.BaseVertex) * sizeof(Vertex))
                     .setIndexBuffer(geom.indexBuffer.Get())
                     .setIndexFormat(nvrhi::Format::R32_UINT)
                     .setIndexCount(sub.IndexCount)
                     .setIndexOffset(static_cast<uint64_t>(sub.BaseIndex) * sizeof(uint32_t));

            nvrhi::rt::GeometryDesc geomDesc;
            geomDesc.setTriangles(triangles);
            geomDesc.setFlags(nvrhi::rt::GeometryFlags::Opaque);
            geomDescs.push_back(geomDesc);
        }

        if (geomDescs.empty()) {
            nvrhi::rt::GeometryTriangles triangles;
            triangles.setVertexBuffer(geom.vertexBuffer.Get())
                     .setVertexFormat(nvrhi::Format::RGB32_FLOAT)
                     .setVertexStride(sizeof(Vertex))
                     .setVertexCount(geom.vertexCount)
                     .setVertexOffset(0)
                     .setIndexBuffer(geom.indexBuffer.Get())
                     .setIndexFormat(nvrhi::Format::R32_UINT)
                     .setIndexCount(geom.indexCount)
                     .setIndexOffset(0);

            nvrhi::rt::GeometryDesc geomDesc;
            geomDesc.setTriangles(triangles);
            geomDesc.setFlags(nvrhi::rt::GeometryFlags::Opaque);
            geomDescs.push_back(geomDesc);
        }

        nvrhi::rt::AccelStructDesc asDesc;
        asDesc.setIsTopLevel(false);
        for (const auto& gd : geomDescs) {
            asDesc.addBottomLevelGeometry(gd);
        }
        asDesc.setBuildFlags(nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
        asDesc.setDebugName("BLAS_" + std::to_string(key));

        auto blas = dev->createAccelStruct(asDesc);
        if (!blas) return nullptr;

        cl->buildBottomLevelAccelStruct(blas.Get(), geomDescs.data(), geomDescs.size(), nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
        m_Impl->BLASCache[key] = blas;
        m_Impl->Stats.blasCount = static_cast<uint32_t>(m_Impl->BLASCache.size());

        // Append vertex Normal/UV + Indices once per unique BLAS for exact DXR 1.1 barycentric shading
        const auto& verts = mesh->GetVertices();
        const auto& inds = mesh->GetIndices();
        if (!verts.empty() && !inds.empty()) {
            const uint32_t vOff = static_cast<uint32_t>(m_Impl->RTGlobalVerticesCPU.size());
            const uint32_t iOff = static_cast<uint32_t>(m_Impl->RTGlobalIndicesCPU.size());
            m_Impl->RTGlobalVerticesCPU.reserve(vOff + verts.size());
            for (const auto& v : verts) {
                m_Impl->RTGlobalVerticesCPU.push_back({ v.Normal, v.TexCoord });
            }
            m_Impl->RTGlobalIndicesCPU.insert(m_Impl->RTGlobalIndicesCPU.end(), inds.begin(), inds.end());
            m_Impl->BLASGeomMap[key] = { vOff, iOff };
            m_Impl->RTGlobalGeomDirty = true;
        }
        return blas.Get();
    }

    bool NVRHISceneRenderer::GetBLASGeomOffsets(const Ref<Mesh>& mesh, uint32_t& outVertexOffset, uint32_t& outIndexOffset) const {
        if (!mesh) return false;
        const uint64_t key = (mesh->Handle != 0) ? static_cast<uint64_t>(mesh->Handle) : reinterpret_cast<uint64_t>(mesh.get());
        auto it = m_Impl->BLASGeomMap.find(key);
        if (it == m_Impl->BLASGeomMap.end()) return false;
        outVertexOffset = it->second.VertexOffset;
        outIndexOffset = it->second.IndexOffset;
        return true;
    }

    void NVRHISceneRenderer::UploadRTGlobalGeometryIfDirty(nvrhi::ICommandList* cl) {
        if (!cl) return;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return;

        const bool needInitial = (!m_Impl->RTGlobalVertexBuffer || !m_Impl->RTGlobalIndexBuffer);
        if (!m_Impl->RTGlobalGeomDirty && !needInitial) return;

        const size_t reqVerts = std::max<size_t>(m_Impl->RTGlobalVerticesCPU.size(), 1);
        if (!m_Impl->RTGlobalVertexBuffer || m_Impl->RTGlobalVertexCapacity < reqVerts) {
            const size_t allocV = std::max<size_t>(reqVerts * 2, 1024);
            nvrhi::BufferDesc vd;
            vd.byteSize = allocV * sizeof(RTGlobalVertex);
            vd.structStride = sizeof(RTGlobalVertex);
            vd.initialState = nvrhi::ResourceStates::ShaderResource;
            vd.keepInitialState = true;
            vd.debugName = "RTGlobalVertexBuffer";
            m_Impl->RTGlobalVertexBuffer = dev->createBuffer(vd);
            m_Impl->RTGlobalVertexCapacity = m_Impl->RTGlobalVertexBuffer ? allocV : 0;
            m_Impl->RayTracedReflectionsBindingSet = nullptr;
        }

        const size_t reqInds = std::max<size_t>(m_Impl->RTGlobalIndicesCPU.size(), 3);
        if (!m_Impl->RTGlobalIndexBuffer || m_Impl->RTGlobalIndexCapacity < reqInds) {
            const size_t allocI = std::max<size_t>(reqInds * 2, 3072);
            nvrhi::BufferDesc id;
            id.byteSize = allocI * sizeof(uint32_t);
            id.structStride = sizeof(uint32_t);
            id.initialState = nvrhi::ResourceStates::ShaderResource;
            id.keepInitialState = true;
            id.debugName = "RTGlobalIndexBuffer";
            m_Impl->RTGlobalIndexBuffer = dev->createBuffer(id);
            m_Impl->RTGlobalIndexCapacity = m_Impl->RTGlobalIndexBuffer ? allocI : 0;
            m_Impl->RayTracedReflectionsBindingSet = nullptr;
        }

        if (m_Impl->RTGlobalVertexBuffer) {
            if (!m_Impl->RTGlobalVerticesCPU.empty()) {
                cl->writeBuffer(m_Impl->RTGlobalVertexBuffer.Get(), m_Impl->RTGlobalVerticesCPU.data(),
                                m_Impl->RTGlobalVerticesCPU.size() * sizeof(RTGlobalVertex));
            } else {
                RTGlobalVertex dummyV{};
                cl->writeBuffer(m_Impl->RTGlobalVertexBuffer.Get(), &dummyV, sizeof(dummyV));
            }
        }
        if (m_Impl->RTGlobalIndexBuffer) {
            if (!m_Impl->RTGlobalIndicesCPU.empty()) {
                cl->writeBuffer(m_Impl->RTGlobalIndexBuffer.Get(), m_Impl->RTGlobalIndicesCPU.data(),
                                m_Impl->RTGlobalIndicesCPU.size() * sizeof(uint32_t));
            } else {
                uint32_t dummyI[3] = { 0, 0, 0 };
                cl->writeBuffer(m_Impl->RTGlobalIndexBuffer.Get(), dummyI, sizeof(dummyI));
            }
        }
        m_Impl->RTGlobalGeomDirty = false;
    }

    bool NVRHISceneRenderer::BuildSceneTLAS(nvrhi::ICommandList* cl, const std::vector<nvrhi::rt::InstanceDesc>& instances) {
        if (!cl || instances.empty()) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct)) return false;

        size_t reqInstances = instances.size();
        bool capacityExceeded = (!m_Impl->TLAS || m_Impl->TLASAllocatedCapacity < reqInstances);
        if (capacityExceeded) {
            size_t allocCapacity = std::max<size_t>(reqInstances * 2, 64);
            nvrhi::rt::AccelStructDesc tlasDesc;
            tlasDesc.setIsTopLevel(true);
            tlasDesc.setTopLevelMaxInstances(allocCapacity);
            tlasDesc.setBuildFlags(nvrhi::rt::AccelStructBuildFlags::PreferFastTrace | nvrhi::rt::AccelStructBuildFlags::AllowUpdate);
            tlasDesc.setDebugName("SceneTLAS");

            m_Impl->TLAS = dev->createAccelStruct(tlasDesc);
            if (!m_Impl->TLAS) return false;
            m_Impl->TLASAllocatedCapacity = allocCapacity;
            m_Impl->TLASBuilt = false;
            m_Impl->PrevTLASInstances.clear();
            m_Impl->RayTracedShadowsBindingSet = nullptr;
            m_Impl->RayTracedReflectionsBindingSet = nullptr;
        }

        // Determine if we can perform a Refit (PerformUpdate) or if a full Rebuild is required.
        // In DXR/Vulkan RT, PerformUpdate updates leaf transforms and refits BVH bounds
        // up to ~80% faster than a full bottom-up tree rebuild from scratch.
        bool canPerformUpdate = m_Impl->TLASBuilt &&
                                (m_Impl->TLAS != nullptr) &&
                                !m_Impl->TLASForceRebuild &&
                                (m_Impl->TLASFramesSinceRebuild < m_Impl->TLASRebuildInterval) &&
                                (instances.size() == m_Impl->PrevTLASInstances.size());

        if (canPerformUpdate) {
            for (size_t i = 0; i < instances.size(); ++i) {
                if (instances[i].bottomLevelAS != m_Impl->PrevTLASInstances[i].blas ||
                    instances[i].instanceID != m_Impl->PrevTLASInstances[i].instanceID ||
                    instances[i].instanceMask != m_Impl->PrevTLASInstances[i].instanceMask ||
                    instances[i].flags != m_Impl->PrevTLASInstances[i].flags) {
                    canPerformUpdate = false;
                    break;
                }
            }
        }

        nvrhi::rt::AccelStructBuildFlags buildFlags = canPerformUpdate
            ? (nvrhi::rt::AccelStructBuildFlags::PerformUpdate | nvrhi::rt::AccelStructBuildFlags::PreferFastTrace)
            : nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;

        cl->buildTopLevelAccelStruct(
            m_Impl->TLAS.Get(),
            instances.data(),
            instances.size(),
            buildFlags
        );

        if (canPerformUpdate) {
            m_Impl->Stats.tlasRefitted = true;
            m_Impl->Stats.tlasRefitCount++;
            m_Impl->TLASFramesSinceRebuild++;
        } else {
            m_Impl->TLASBuilt = true;
            m_Impl->TLASForceRebuild = false;
            m_Impl->TLASFramesSinceRebuild = 0;
            m_Impl->Stats.tlasRefitted = false;
            m_Impl->Stats.tlasRebuildCount++;

            m_Impl->PrevTLASInstances.resize(instances.size());
            for (size_t i = 0; i < instances.size(); ++i) {
                m_Impl->PrevTLASInstances[i].blas = instances[i].bottomLevelAS;
                m_Impl->PrevTLASInstances[i].instanceID = instances[i].instanceID;
                m_Impl->PrevTLASInstances[i].instanceMask = instances[i].instanceMask;
                m_Impl->PrevTLASInstances[i].flags = instances[i].flags;
            }
        }

        m_Impl->Stats.tlasInstanceCount = static_cast<uint32_t>(instances.size());
        return true;
    }

    void NVRHISceneRenderer::UploadRTInstanceMaterials(nvrhi::ICommandList* cl, const std::vector<RTInstanceMaterialData>& materials) {
        if (!cl) return;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return;

        const size_t reqCount = std::max<size_t>(materials.size(), 1);
        if (!m_Impl->RTInstanceMaterialBuffer || m_Impl->RTInstanceMaterialCapacity < reqCount) {
            const size_t allocCap = std::max<size_t>(reqCount * 2, 128);
            nvrhi::BufferDesc bufDesc;
            bufDesc.byteSize = allocCap * sizeof(RTInstanceMaterialData);
            bufDesc.structStride = sizeof(RTInstanceMaterialData);
            bufDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            bufDesc.keepInitialState = true;
            bufDesc.debugName = "RTInstanceMaterialBuffer";
            m_Impl->RTInstanceMaterialBuffer = dev->createBuffer(bufDesc);
            m_Impl->RTInstanceMaterialCapacity = m_Impl->RTInstanceMaterialBuffer ? allocCap : 0;
            m_Impl->RayTracedReflectionsBindingSet = nullptr;
        }
        if (!m_Impl->RTInstanceMaterialBuffer) return;

        if (!materials.empty()) {
            cl->writeBuffer(m_Impl->RTInstanceMaterialBuffer.Get(), materials.data(), materials.size() * sizeof(RTInstanceMaterialData));
            m_Impl->RTInstanceMaterialCount = static_cast<uint32_t>(materials.size());
        } else {
            RTInstanceMaterialData dummy{};
            cl->writeBuffer(m_Impl->RTInstanceMaterialBuffer.Get(), &dummy, sizeof(dummy));
            m_Impl->RTInstanceMaterialCount = 0;
        }
    }

    void NVRHISceneRenderer::DispatchRayTracedShadows(
        nvrhi::ICommandList* cl,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& lightDir,
        float penumbraAngle,
        uint32_t samples,
        uint32_t width,
        uint32_t height
    ) {
        if (!cl || !m_Impl->TLAS || !m_Impl->GBufferDepth || !m_Impl->GBufferNormal || width == 0 || height == 0) return;
        if (!IsRayTracingSupported()) return;

        if (!InitRayTracingPipelines()) return;
        if (!CreateRayTracingResources(width, height)) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_Impl->RayTracedShadowsPipeline || !m_Impl->RayTracedShadowsBindingLayout) return;

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        RayTracingShadowConstantsData cbData{};
        cbData.InvViewProj = invViewProj;
        cbData.ShadowPrevViewProj = m_Impl->RTHasPrevViewProj ? m_Impl->RTPrevViewProj : viewProj;
        cbData.LightDirection = glm::vec4(glm::normalize(lightDir), penumbraAngle);
        cbData.ShadowParams = glm::vec4(static_cast<float>(samples), 0.01f, 1000.0f, 0.03f);
        cbData.ScreenSize = glm::vec2(static_cast<float>(width), static_cast<float>(height));
        cbData.InvScreenSize = glm::vec2(1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height));
        cbData.ShadowTemporalParams = glm::vec4(static_cast<float>(m_Impl->RTFrameIndex), m_Impl->RTHasPrevViewProj ? 1.0f : 0.0f, 0.18f, 0.0f);
        cl->writeBuffer(m_Impl->RayTracingShadowCB.Get(), &cbData, sizeof(cbData));

        if (!m_Impl->RayTracedShadowsBindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::RayTracingAccelStruct(0, m_Impl->TLAS.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->GBufferDepth.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->GBufferNormal.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(11, m_Impl->RayTracedShadowHistoryTexture.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->RayTracingShadowCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->RayTracedShadowMaskTexture.Get()));
            m_Impl->RayTracedShadowsBindingSet = dev->createBindingSet(setDesc, m_Impl->RayTracedShadowsBindingLayout.Get());
        }
        if (!m_Impl->RayTracedShadowsBindingSet) return;

        cl->setTextureState(m_Impl->RayTracedShadowMaskTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        cl->commitBarriers();

        nvrhi::ComputeState cState;
        cState.setPipeline(m_Impl->RayTracedShadowsPipeline.Get());
        cState.addBindingSet(m_Impl->RayTracedShadowsBindingSet.Get());
        cl->setComputeState(cState);
        cl->dispatch((width + 7) / 8, (height + 7) / 8, 1);

        // Save current shadow mask to history buffer for next frame's SVGF temporal blend
        cl->setTextureState(m_Impl->RayTracedShadowMaskTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopySource);
        cl->setTextureState(m_Impl->RayTracedShadowHistoryTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest);
        cl->commitBarriers();
        cl->copyTexture(m_Impl->RayTracedShadowHistoryTexture.Get(), nvrhi::TextureSlice(), m_Impl->RayTracedShadowMaskTexture.Get(), nvrhi::TextureSlice());

        cl->setTextureState(m_Impl->RayTracedShadowHistoryTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(m_Impl->RayTracedShadowMaskTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();

        m_Impl->Stats.rayTracedShadowsPass = true;
    }

    void NVRHISceneRenderer::DispatchRayTracedReflections(
        nvrhi::ICommandList* cl,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos,
        float maxDistance,
        float roughnessCutoff,
        uint32_t samples,
        uint32_t width,
        uint32_t height
    ) {
        if (!cl || !m_Impl->TLAS || !m_Impl->GBufferDepth || !m_Impl->GBufferNormal || !m_Impl->GBufferMaterial || !m_Impl->GBufferAlbedo || width == 0 || height == 0) return;
        if (!IsRayTracingSupported()) return;

        if (!InitRayTracingPipelines()) return;
        if (!CreateRayTracingResources(width, height)) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_Impl->RayTracedReflectionsPipeline || !m_Impl->RayTracedReflectionsBindingLayout) return;

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        RayTracingReflectionConstantsData cbData{};
        cbData.ReflInvViewProj = invViewProj;
        cbData.ReflViewProj = viewProj;
        cbData.ReflPrevViewProj = m_Impl->RTHasPrevViewProj ? m_Impl->RTPrevViewProj : viewProj;
        cbData.CameraPos = glm::vec4(camPos, 1.0f);
        cbData.ReflectionParams = glm::vec4(maxDistance, roughnessCutoff, static_cast<float>(samples), 0.03f);
        cbData.ReflScreenSize = glm::vec2(static_cast<float>(width), static_cast<float>(height));
        cbData.ReflInvScreenSize = glm::vec2(1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height));
        cbData.SunDirIntensity = m_Impl->RTSunDirIntensity;
        cbData.SunColor = m_Impl->RTSunColor;
        cbData.AmbientAndCount = glm::vec4(glm::vec3(m_Impl->RTAmbientColor), static_cast<float>(m_Impl->RTInstanceMaterialCount));
        cbData.ReflTemporalParams = glm::vec4(static_cast<float>(m_Impl->RTFrameIndex), m_Impl->RTHasPrevViewProj ? 1.0f : 0.0f, 0.14f, 0.0f);
        cl->writeBuffer(m_Impl->RayTracingReflectionCB.Get(), &cbData, sizeof(cbData));

        if (!m_Impl->RTInstanceMaterialBuffer) {
            std::vector<RTInstanceMaterialData> emptyMats;
            UploadRTInstanceMaterials(cl, emptyMats);
        }
        UploadRTGlobalGeometryIfDirty(cl);

        nvrhi::ITexture* litColor = m_Impl->DeferredLitTexture ? m_Impl->DeferredLitTexture.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* skyboxTex = m_Impl->CurrentBoundPrefilter ? m_Impl->CurrentBoundPrefilter : (m_Impl->PrefilterEnvTexture ? m_Impl->PrefilterEnvTexture.Get() : nullptr);
        if (!skyboxTex) {
            InitIBLResources(cl);
            skyboxTex = m_Impl->PrefilterEnvTexture ? m_Impl->PrefilterEnvTexture.Get() : nullptr;
        }

        if (!skyboxTex) {
            ENG_CORE_WARN("[NVRHISceneRenderer] DispatchRayTracedReflections skipped: skybox / prefilter cubemap is null.");
            return;
        }

        if (!m_Impl->RayTracedReflectionsBindingSet ||
            m_Impl->CurrentRayTracedReflectionsLitTex != litColor ||
            m_Impl->CurrentRayTracedReflectionsSkyboxTex != skyboxTex) {
            m_Impl->CurrentRayTracedReflectionsLitTex = litColor;
            m_Impl->CurrentRayTracedReflectionsSkyboxTex = skyboxTex;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::RayTracingAccelStruct(0, m_Impl->TLAS.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->GBufferDepth.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->GBufferNormal.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Impl->GBufferMaterial.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, litColor));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, skyboxTex));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(6, m_Impl->RTInstanceMaterialBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(8, m_Impl->RTGlobalVertexBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_Impl->RTGlobalIndexBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(12, m_Impl->GBufferAlbedo.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->RayTracingReflectionCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->RayTracedReflectionsRawTexture.Get()));
            m_Impl->RayTracedReflectionsBindingSet = dev->createBindingSet(setDesc, m_Impl->RayTracedReflectionsBindingLayout.Get());
        }
        if (!m_Impl->RayTracedReflectionsBindingSet) return;

        if (!m_Impl->RayTracedReflectionsDenoiseBindingSet && m_Impl->RayTracedReflectionsDenoiseBindingLayout) {
            nvrhi::BindingSetDesc dDesc;
            dDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->GBufferDepth.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->GBufferNormal.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Impl->GBufferMaterial.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(7, m_Impl->RayTracedReflectionsRawTexture.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(10, m_Impl->RayTracedReflectionsHistoryTexture.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->RayTracingReflectionCB.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
            dDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->RayTracedReflectionsTexture.Get()));
            m_Impl->RayTracedReflectionsDenoiseBindingSet = dev->createBindingSet(dDesc, m_Impl->RayTracedReflectionsDenoiseBindingLayout.Get());
        }

        // Pass 1: GGX multi-sample ray-traced reflections into Raw buffer
        cl->setTextureState(m_Impl->RayTracedReflectionsRawTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        cl->commitBarriers();

        nvrhi::ComputeState cState;
        cState.setPipeline(m_Impl->RayTracedReflectionsPipeline.Get());
        cState.addBindingSet(m_Impl->RayTracedReflectionsBindingSet.Get());
        if ((NVRHIContext::GetBackend() == NVRHIBackend::D3D12 || NVRHIContext::GetBackend() == NVRHIBackend::Vulkan) &&
            NVRHIBindlessHeap::Get().IsInitialized() &&
            NVRHIBindlessHeap::Get().GetDescriptorTable() != nullptr) {
            cState.addBindingSet(NVRHIBindlessHeap::Get().GetDescriptorTable());
        }
        cl->setComputeState(cState);
        cl->dispatch((width + 7) / 8, (height + 7) / 8, 1);

        // Pass 2: Edge-preserving bilateral spatial denoiser -> final RayTracedReflectionsTexture
        cl->setTextureState(m_Impl->RayTracedReflectionsRawTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(m_Impl->RayTracedReflectionsTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        cl->commitBarriers();

        if (m_Impl->RayTracedReflectionsDenoisePipeline && m_Impl->RayTracedReflectionsDenoiseBindingSet) {
            nvrhi::ComputeState dState;
            dState.setPipeline(m_Impl->RayTracedReflectionsDenoisePipeline.Get());
            dState.addBindingSet(m_Impl->RayTracedReflectionsDenoiseBindingSet.Get());
            cl->setComputeState(dState);
            cl->dispatch((width + 7) / 8, (height + 7) / 8, 1);
        }

        // Save denoised reflection output to History texture for next frame's SVGF/NRD temporal blend
        cl->setTextureState(m_Impl->RayTracedReflectionsTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopySource);
        cl->setTextureState(m_Impl->RayTracedReflectionsHistoryTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::CopyDest);
        cl->commitBarriers();
        cl->copyTexture(m_Impl->RayTracedReflectionsHistoryTexture.Get(), nvrhi::TextureSlice(), m_Impl->RayTracedReflectionsTexture.Get(), nvrhi::TextureSlice());

        cl->setTextureState(m_Impl->RayTracedReflectionsHistoryTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(m_Impl->RayTracedReflectionsTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();

        m_Impl->RTPrevViewProj = viewProj;
        m_Impl->RTHasPrevViewProj = true;
        m_Impl->RTFrameIndex++;

        m_Impl->Stats.rayTracedReflectionsPass = true;
    }

} // namespace Engivix
