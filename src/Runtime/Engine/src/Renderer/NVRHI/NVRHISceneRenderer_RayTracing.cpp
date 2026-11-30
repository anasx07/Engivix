#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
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
        glm::vec4 LightDirection;
        glm::vec4 ShadowParams;
        glm::vec2 ScreenSize;
        glm::vec2 InvScreenSize;
        glm::vec2 Pad0;
        glm::vec2 Pad1;
    };
    static_assert(offsetof(RayTracingShadowConstantsData, InvViewProj) == 0);
    static_assert(offsetof(RayTracingShadowConstantsData, LightDirection) == 64);
    static_assert(offsetof(RayTracingShadowConstantsData, ShadowParams) == 80);
    static_assert(offsetof(RayTracingShadowConstantsData, ScreenSize) == 96);
    static_assert(offsetof(RayTracingShadowConstantsData, InvScreenSize) == 104);
    static_assert(offsetof(RayTracingShadowConstantsData, Pad0) == 112);
    static_assert(offsetof(RayTracingShadowConstantsData, Pad1) == 120);
    static_assert(sizeof(RayTracingShadowConstantsData) == 128);
    static_assert((sizeof(RayTracingShadowConstantsData) % 16) == 0);

    struct RayTracingReflectionConstantsData {
        glm::mat4 ReflInvViewProj;
        glm::mat4 ReflViewProj;
        glm::vec4 CameraPos;
        glm::vec4 ReflectionParams;
        glm::vec2 ReflScreenSize;
        glm::vec2 ReflInvScreenSize;
        glm::vec2 Pad1;
        glm::vec2 Pad2;
    };
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflInvViewProj) == 0);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflViewProj) == 64);
    static_assert(offsetof(RayTracingReflectionConstantsData, CameraPos) == 128);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflectionParams) == 144);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflScreenSize) == 160);
    static_assert(offsetof(RayTracingReflectionConstantsData, ReflInvScreenSize) == 168);
    static_assert(offsetof(RayTracingReflectionConstantsData, Pad1) == 176);
    static_assert(offsetof(RayTracingReflectionConstantsData, Pad2) == 184);
    static_assert(sizeof(RayTracingReflectionConstantsData) == 192);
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

        if (!m_RayTracedShadowMaskTexture ||
            m_RayTracedShadowMaskTexture->getDesc().width != width ||
            m_RayTracedShadowMaskTexture->getDesc().height != height) {

            nvrhi::TextureDesc shadowDesc;
            shadowDesc.width = width;
            shadowDesc.height = height;
            shadowDesc.format = nvrhi::Format::R8_UNORM;
            shadowDesc.isShaderResource = true;
            shadowDesc.isUAV = true;
            shadowDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            shadowDesc.keepInitialState = true;
            shadowDesc.debugName = "RayTracedShadowMask";
            m_RayTracedShadowMaskTexture = dev->createTexture(shadowDesc);
            if (!m_RayTracedShadowMaskTexture) return false;

            m_RayTracedShadowsBindingSet = nullptr;
        }

        if (!m_RayTracedReflectionsTexture ||
            m_RayTracedReflectionsTexture->getDesc().width != width ||
            m_RayTracedReflectionsTexture->getDesc().height != height) {

            nvrhi::TextureDesc reflDesc;
            reflDesc.width = width;
            reflDesc.height = height;
            reflDesc.format = nvrhi::Format::RGBA16_FLOAT;
            reflDesc.isShaderResource = true;
            reflDesc.isUAV = true;
            reflDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            reflDesc.keepInitialState = true;
            reflDesc.debugName = "RayTracedReflections";
            m_RayTracedReflectionsTexture = dev->createTexture(reflDesc);
            if (!m_RayTracedReflectionsTexture) return false;

            m_RayTracedReflectionsBindingSet = nullptr;
        }

        if (!m_RayTracingShadowCB) {
            m_RayTracingShadowCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(RayTracingShadowConstantsData),
                "NVRHIScene_RayTracingShadowCB",
                true
            );
        }

        if (!m_RayTracingReflectionCB) {
            m_RayTracingReflectionCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(RayTracingReflectionConstantsData),
                "NVRHIScene_RayTracingReflectionCB",
                true
            );
        }

        return m_RayTracedShadowMaskTexture && m_RayTracedReflectionsTexture && m_RayTracingShadowCB && m_RayTracingReflectionCB;
    }

    void NVRHISceneRenderer::DestroyRayTracingResources() {
        m_RayTracedShadowMaskTexture = nullptr;
        m_RayTracedReflectionsTexture = nullptr;
        m_RayTracingShadowCB = nullptr;
        m_RayTracingReflectionCB = nullptr;

        m_RayTracedShadowsPipeline = nullptr;
        m_RayTracedShadowsBindingSet = nullptr;
        m_RayTracedShadowsBindingLayout = nullptr;
        m_RayTracedShadowsCS = nullptr;

        m_RayTracedReflectionsPipeline = nullptr;
        m_RayTracedReflectionsBindingSet = nullptr;
        m_RayTracedReflectionsBindingLayout = nullptr;
        m_RayTracedReflectionsCS = nullptr;
        m_CurrentRayTracedReflectionsLitTex = nullptr;
        m_CurrentRayTracedReflectionsSkyboxTex = nullptr;

        m_TLAS = nullptr;
        m_TLASAllocatedCapacity = 0;
        m_TLASBuilt = false;
        m_TLASForceRebuild = false;
        m_TLASFramesSinceRebuild = 0;
        m_PrevTLASInstances.clear();
        m_BLASCache.clear();
    }

    bool NVRHISceneRenderer::InitRayTracingPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;
        if (!IsRayTracingSupported()) return false;

        if (!m_RayTracedShadowsPipeline) {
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
            m_RayTracedShadowsCS = dev->createShader(shaderDesc, result.bytecode.data(), result.bytecode.size());
            if (!m_RayTracedShadowsCS) return false;

            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::RayTracingAccelStruct(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_RayTracedShadowsBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_RayTracedShadowsBindingLayout) return false;

            nvrhi::ComputePipelineDesc pipeDesc;
            pipeDesc.setComputeShader(m_RayTracedShadowsCS.Get());
            pipeDesc.addBindingLayout(m_RayTracedShadowsBindingLayout.Get());
            m_RayTracedShadowsPipeline = dev->createComputePipeline(pipeDesc);
            if (!m_RayTracedShadowsPipeline) return false;
        }

        if (!m_RayTracedReflectionsPipeline) {
            std::string source = LoadRayTracingSource();
            if (source.empty()) return false;

            auto currentBackend = NVRHIContext::GetBackend();
            ShaderCompileOptions opts;
            opts.source = source;
            opts.entryPoint = "RayTracedReflectionsCS";
            opts.stage = nvrhi::ShaderType::Compute;
            opts.targetBackend = currentBackend;
            opts.debugName = "RayTracedReflectionsCS";

            auto result = NVRHIShaderCompiler::Compile(opts);
            if (!result.success || result.bytecode.empty()) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile RayTracedReflectionsCS: {}", result.errorMessage);
                return false;
            }

            nvrhi::ShaderDesc shaderDesc(nvrhi::ShaderType::Compute);
            shaderDesc.debugName = "RayTracedReflectionsCS";
            m_RayTracedReflectionsCS = dev->createShader(shaderDesc, result.bytecode.data(), result.bytecode.size());
            if (!m_RayTracedReflectionsCS) return false;

            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::RayTracingAccelStruct(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4)); // SceneColor (Deferred Lit Texture)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5)); // Skybox (PrefilterEnvTexture)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_RayTracedReflectionsBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_RayTracedReflectionsBindingLayout) return false;

            nvrhi::ComputePipelineDesc pipeDesc;
            pipeDesc.setComputeShader(m_RayTracedReflectionsCS.Get());
            pipeDesc.addBindingLayout(m_RayTracedReflectionsBindingLayout.Get());
            m_RayTracedReflectionsPipeline = dev->createComputePipeline(pipeDesc);
            if (!m_RayTracedReflectionsPipeline) return false;
        }

        return true;
    }

    nvrhi::rt::IAccelStruct* NVRHISceneRenderer::GetOrCreateBLAS(const Ref<Mesh>& mesh, nvrhi::ICommandList* cl) {
        if (!mesh || !cl) return nullptr;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct)) return nullptr;

        uint64_t key = (mesh->Handle != 0) ? static_cast<uint64_t>(mesh->Handle) : reinterpret_cast<uint64_t>(mesh.get());
        auto it = m_BLASCache.find(key);
        if (it != m_BLASCache.end() && it->second) {
            return it->second.Get();
        }

        MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
        if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0 || geom.vertexCount == 0) {
            return nullptr;
        }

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

        nvrhi::rt::AccelStructDesc asDesc;
        asDesc.setIsTopLevel(false);
        asDesc.addBottomLevelGeometry(geomDesc);
        asDesc.setBuildFlags(nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
        asDesc.setDebugName("BLAS_" + std::to_string(key));

        auto blas = dev->createAccelStruct(asDesc);
        if (!blas) return nullptr;

        cl->buildBottomLevelAccelStruct(blas.Get(), &geomDesc, 1, nvrhi::rt::AccelStructBuildFlags::PreferFastTrace);
        m_BLASCache[key] = blas;
        m_Stats.blasCount = static_cast<uint32_t>(m_BLASCache.size());
        return blas.Get();
    }

    bool NVRHISceneRenderer::BuildSceneTLAS(nvrhi::ICommandList* cl, const std::vector<nvrhi::rt::InstanceDesc>& instances) {
        if (!cl || instances.empty()) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !dev->queryFeatureSupport(nvrhi::Feature::RayTracingAccelStruct)) return false;

        size_t reqInstances = instances.size();
        bool capacityExceeded = (!m_TLAS || m_TLASAllocatedCapacity < reqInstances);
        if (capacityExceeded) {
            size_t allocCapacity = std::max<size_t>(reqInstances * 2, 64);
            nvrhi::rt::AccelStructDesc tlasDesc;
            tlasDesc.setIsTopLevel(true);
            tlasDesc.setTopLevelMaxInstances(allocCapacity);
            tlasDesc.setBuildFlags(nvrhi::rt::AccelStructBuildFlags::PreferFastTrace | nvrhi::rt::AccelStructBuildFlags::AllowUpdate);
            tlasDesc.setDebugName("SceneTLAS");

            m_TLAS = dev->createAccelStruct(tlasDesc);
            if (!m_TLAS) return false;
            m_TLASAllocatedCapacity = allocCapacity;
            m_TLASBuilt = false;
            m_PrevTLASInstances.clear();
            m_RayTracedShadowsBindingSet = nullptr;
            m_RayTracedReflectionsBindingSet = nullptr;
        }

        // Determine if we can perform a Refit (PerformUpdate) or if a full Rebuild is required.
        // In DXR/Vulkan RT, PerformUpdate updates leaf transforms and refits BVH bounds
        // up to ~80% faster than a full bottom-up tree rebuild from scratch.
        bool canPerformUpdate = m_TLASBuilt &&
                                (m_TLAS != nullptr) &&
                                !m_TLASForceRebuild &&
                                (m_TLASFramesSinceRebuild < m_TLASRebuildInterval) &&
                                (instances.size() == m_PrevTLASInstances.size());

        if (canPerformUpdate) {
            for (size_t i = 0; i < instances.size(); ++i) {
                if (instances[i].bottomLevelAS != m_PrevTLASInstances[i].blas ||
                    instances[i].instanceID != m_PrevTLASInstances[i].instanceID ||
                    instances[i].instanceMask != m_PrevTLASInstances[i].instanceMask ||
                    instances[i].flags != m_PrevTLASInstances[i].flags) {
                    canPerformUpdate = false;
                    break;
                }
            }
        }

        nvrhi::rt::AccelStructBuildFlags buildFlags = canPerformUpdate
            ? (nvrhi::rt::AccelStructBuildFlags::PerformUpdate | nvrhi::rt::AccelStructBuildFlags::PreferFastTrace)
            : nvrhi::rt::AccelStructBuildFlags::PreferFastTrace;

        cl->buildTopLevelAccelStruct(
            m_TLAS.Get(),
            instances.data(),
            instances.size(),
            buildFlags
        );

        if (canPerformUpdate) {
            m_Stats.tlasRefitted = true;
            m_Stats.tlasRefitCount++;
            m_TLASFramesSinceRebuild++;
        } else {
            m_TLASBuilt = true;
            m_TLASForceRebuild = false;
            m_TLASFramesSinceRebuild = 0;
            m_Stats.tlasRefitted = false;
            m_Stats.tlasRebuildCount++;

            m_PrevTLASInstances.resize(instances.size());
            for (size_t i = 0; i < instances.size(); ++i) {
                m_PrevTLASInstances[i].blas = instances[i].bottomLevelAS;
                m_PrevTLASInstances[i].instanceID = instances[i].instanceID;
                m_PrevTLASInstances[i].instanceMask = instances[i].instanceMask;
                m_PrevTLASInstances[i].flags = instances[i].flags;
            }
        }

        m_Stats.tlasInstanceCount = static_cast<uint32_t>(instances.size());
        return true;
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
        if (!cl || !m_TLAS || !m_GBufferDepth || !m_GBufferNormal || width == 0 || height == 0) return;
        if (!IsRayTracingSupported()) return;

        if (!InitRayTracingPipelines()) return;
        if (!CreateRayTracingResources(width, height)) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_RayTracedShadowsPipeline || !m_RayTracedShadowsBindingLayout) return;

        glm::mat4 invViewProj = glm::inverse(proj * view);

        RayTracingShadowConstantsData cbData{};
        cbData.InvViewProj = invViewProj;
        cbData.LightDirection = glm::vec4(glm::normalize(lightDir), penumbraAngle);
        cbData.ShadowParams = glm::vec4(static_cast<float>(samples), 0.01f, 1000.0f, 0.03f);
        cbData.ScreenSize = glm::vec2(static_cast<float>(width), static_cast<float>(height));
        cbData.InvScreenSize = glm::vec2(1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height));
        cl->writeBuffer(m_RayTracingShadowCB.Get(), &cbData, sizeof(cbData));

        if (!m_RayTracedShadowsBindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::RayTracingAccelStruct(0, m_TLAS.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_GBufferDepth.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_GBufferNormal.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_RayTracingShadowCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_RayTracedShadowMaskTexture.Get()));
            m_RayTracedShadowsBindingSet = dev->createBindingSet(setDesc, m_RayTracedShadowsBindingLayout.Get());
        }
        if (!m_RayTracedShadowsBindingSet) return;

        cl->setTextureState(m_RayTracedShadowMaskTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        cl->commitBarriers();

        nvrhi::ComputeState cState;
        cState.setPipeline(m_RayTracedShadowsPipeline.Get());
        cState.addBindingSet(m_RayTracedShadowsBindingSet.Get());
        cl->setComputeState(cState);
        cl->dispatch((width + 7) / 8, (height + 7) / 8, 1);

        cl->setTextureState(m_RayTracedShadowMaskTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();

        m_Stats.rayTracedShadowsPass = true;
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
        if (!cl || !m_TLAS || !m_GBufferDepth || !m_GBufferNormal || !m_GBufferMaterial || width == 0 || height == 0) return;
        if (!IsRayTracingSupported()) return;

        if (!InitRayTracingPipelines()) return;
        if (!CreateRayTracingResources(width, height)) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_RayTracedReflectionsPipeline || !m_RayTracedReflectionsBindingLayout) return;

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        RayTracingReflectionConstantsData cbData{};
        cbData.ReflInvViewProj = invViewProj;
        cbData.ReflViewProj = viewProj;
        cbData.CameraPos = glm::vec4(camPos, 1.0f);
        cbData.ReflectionParams = glm::vec4(maxDistance, roughnessCutoff, static_cast<float>(samples), 0.03f);
        cbData.ReflScreenSize = glm::vec2(static_cast<float>(width), static_cast<float>(height));
        cbData.ReflInvScreenSize = glm::vec2(1.0f / static_cast<float>(width), 1.0f / static_cast<float>(height));
        cl->writeBuffer(m_RayTracingReflectionCB.Get(), &cbData, sizeof(cbData));

        nvrhi::ITexture* litColor = m_DeferredLitTexture ? m_DeferredLitTexture.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* skyboxTex = m_CurrentBoundPrefilter ? m_CurrentBoundPrefilter : (m_PrefilterEnvTexture ? m_PrefilterEnvTexture.Get() : nullptr);
        if (!skyboxTex) {
            InitIBLResources(cl);
            skyboxTex = m_PrefilterEnvTexture ? m_PrefilterEnvTexture.Get() : nullptr;
        }

        if (!skyboxTex) {
            ENG_CORE_WARN("[NVRHISceneRenderer] DispatchRayTracedReflections skipped: skybox / prefilter cubemap is null.");
            return;
        }

        if (!m_RayTracedReflectionsBindingSet ||
            m_CurrentRayTracedReflectionsLitTex != litColor ||
            m_CurrentRayTracedReflectionsSkyboxTex != skyboxTex) {
            m_CurrentRayTracedReflectionsLitTex = litColor;
            m_CurrentRayTracedReflectionsSkyboxTex = skyboxTex;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::RayTracingAccelStruct(0, m_TLAS.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_GBufferDepth.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_GBufferNormal.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_GBufferMaterial.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, litColor));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, skyboxTex));
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_RayTracingReflectionCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_RayTracedReflectionsTexture.Get()));
            m_RayTracedReflectionsBindingSet = dev->createBindingSet(setDesc, m_RayTracedReflectionsBindingLayout.Get());
        }
        if (!m_RayTracedReflectionsBindingSet) return;

        cl->setTextureState(m_RayTracedReflectionsTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
        cl->commitBarriers();

        nvrhi::ComputeState cState;
        cState.setPipeline(m_RayTracedReflectionsPipeline.Get());
        cState.addBindingSet(m_RayTracedReflectionsBindingSet.Get());
        cl->setComputeState(cState);
        cl->dispatch((width + 7) / 8, (height + 7) / 8, 1);

        cl->setTextureState(m_RayTracedReflectionsTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();

        m_Stats.rayTracedReflectionsPass = true;
    }

} // namespace Engivix
