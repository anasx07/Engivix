#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Meshlet.h"
#include "Engivix/Renderer/NVRHI/GPUScene.h"
#include "Engivix/Renderer/NVRHI/NVRHIBindlessHeap.h"
#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Renderer/NVRHI/GPUOcclusionCulling.h"
#include "Engivix/Renderer/NVRHI/DDGIVolume.h"
#include "Engivix/Renderer/NVRHI/TemporalSuperResolution.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "NVRHIShaderSources.h"
#include "EmbeddedShaders.h"
#include <fstream>
#include <sstream>
#include <vector>
#include <cmath>
#include <algorithm>

namespace Engivix {

    std::string NVRHISceneRenderer::LoadHiZSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/HiZGenerate.hlsl",
            "../EngineContent/Shaders/NVRHI/HiZGenerate.hlsl",
            "../../EngineContent/Shaders/NVRHI/HiZGenerate.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/HiZGenerate.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string c = buffer.str();
                if (!c.empty()) return c;
            }
        }

        return std::string(EmbeddedShaders::HiZGenerate);
    }

    std::string NVRHISceneRenderer::LoadInstanceCullingSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/InstanceCulling.hlsl",
            "../EngineContent/Shaders/NVRHI/InstanceCulling.hlsl",
            "../../EngineContent/Shaders/NVRHI/InstanceCulling.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/InstanceCulling.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string c = buffer.str();
                if (!c.empty()) return c;
            }
        }

        return std::string(EmbeddedShaders::InstanceCulling);
    }

    std::string NVRHISceneRenderer::LoadParticleSimulateSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/ParticleSimulate.hlsl",
            "../EngineContent/Shaders/NVRHI/ParticleSimulate.hlsl",
            "../../EngineContent/Shaders/NVRHI/ParticleSimulate.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/ParticleSimulate.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string c = buffer.str();
                if (!c.empty()) return c;
            }
        }

        return std::string(EmbeddedShaders::ParticleSimulate);
    }

    std::string NVRHISceneRenderer::LoadParticleRenderSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/ParticleRender.hlsl",
            "../EngineContent/Shaders/NVRHI/ParticleRender.hlsl",
            "../../EngineContent/Shaders/NVRHI/ParticleRender.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/ParticleRender.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string c = buffer.str();
                if (!c.empty()) return c;
            }
        }

        return std::string(EmbeddedShaders::ParticleRender);
    }

    bool NVRHISceneRenderer::CreateParticleResources() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_ParticleSimulationCB) {
            m_ParticleSimulationCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ParticleSimulationConstantBufferData),
                "NVRHI_ParticleSimulationCB",
                false
            );
        }

        if (!m_ParticleRenderCB) {
            m_ParticleRenderCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(ParticleRenderConstantBufferData),
                "NVRHI_ParticleRenderCB",
                false
            );
        }

        if (!m_ParticleBuffer) {
            uint32_t count = std::max(1024u, m_MaxGPUParticles);
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = count * sizeof(GPUParticleData);
            bDesc.structStride = sizeof(GPUParticleData);
            bDesc.debugName = "NVRHI_GPUParticlesBuffer";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_ParticleBuffer = dev->createBuffer(bDesc);
        }

        m_ParticlesInitialized = (m_ParticleBuffer && m_ParticleSimulationCB && m_ParticleRenderCB);
        return m_ParticlesInitialized;
    }

    void NVRHISceneRenderer::DestroyParticleResources() {
        m_ParticleBuffer = nullptr;
        m_ParticleSimulationCB = nullptr;
        m_ParticleRenderCB = nullptr;
        m_ParticleSimulateBindingSet = nullptr;
        m_ParticleRenderBindingSet = nullptr;
        m_ParticleCachedSimDepth = nullptr;
        m_ParticleCachedRenderDepth = nullptr;
        m_ParticlesInitialized = false;
    }

    bool NVRHISceneRenderer::InitParticlePipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        NVRHIBackend backend = NVRHIContext::GetBackend();

        // 1. Compile ParticleSimulateCS
        if (!m_ParticleSimulateCS) {
            std::string simSource = LoadParticleSimulateSource();
            ShaderCompileOptions opt;
            opt.source = simSource;
            opt.entryPoint = "ParticleSimulateCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "ParticleSimulateCS";
            m_ParticleSimulateCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_ParticleSimulateCS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile ParticleSimulateCS");
            return false;
        }

        // 2. Compile ParticleRenderVS & PS
        std::string renderSource = LoadParticleRenderSource();
        if (!m_ParticleRenderVS) {
            ShaderCompileOptions opt;
            opt.source = renderSource;
            opt.entryPoint = "particleVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "ParticleRenderVS";
            m_ParticleRenderVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_ParticleRenderPS) {
            ShaderCompileOptions opt;
            opt.source = renderSource;
            opt.entryPoint = "particlePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "ParticleRenderPS";
            m_ParticleRenderPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_ParticleRenderVS || !m_ParticleRenderPS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile ParticleRender shaders");
            return false;
        }

        // 3. Compute Binding Layout & Pipeline
        if (!m_ParticleSimulateBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));   // u0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));            // t0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // s0
            m_ParticleSimulateBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_ParticleSimulatePipeline && m_ParticleSimulateBindingLayout && m_ParticleSimulateCS) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_ParticleSimulateCS.Get());
            cpDesc.addBindingLayout(m_ParticleSimulateBindingLayout.Get());
            m_ParticleSimulatePipeline = dev->createComputePipeline(cpDesc);
        }

        // 4. Render Binding Layout
        if (!m_ParticleRenderBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));   // t0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));            // t1
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // s0
            m_ParticleRenderBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_ParticleSimulatePipeline && m_ParticleRenderBindingLayout;
    }

    void NVRHISceneRenderer::DispatchParticleSimulation(
        nvrhi::ICommandList* cl,
        nvrhi::ITexture* depthTexture,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos,
        uint32_t screenWidth,
        uint32_t screenHeight,
        float deltaTime,
        const ParticleEmitterComponent& emitter,
        const glm::vec3& emitterPos
    ) {
        if (!cl || !m_GPUParticlesEnabled) return;
        if (!InitParticlePipelines()) return;
        if (!CreateParticleResources()) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_ParticleSimulatePipeline || !m_ParticleBuffer || !m_ParticleSimulationCB) return;

        uint32_t activeCount = std::min(emitter.MaxParticles, m_MaxGPUParticles);
        if (activeCount == 0) return;

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        ParticleSimulationConstantBufferData cbData{};
        cbData.View = view;
        cbData.Proj = proj;
        cbData.ViewProj = viewProj;
        cbData.InvViewProj = invViewProj;
        cbData.CameraPos = glm::vec4(camPos, deltaTime);
        cbData.ScreenParams = glm::vec4(float(screenWidth), float(screenHeight), 1.0f / float(screenWidth), 1.0f / float(screenHeight));
        cbData.EmitterPos = glm::vec4(emitterPos, m_TotalTime);
        cbData.EmitterParams0 = glm::vec4(static_cast<float>(emitter.Type), emitter.SpawnRate, emitter.InitialSpeed, emitter.Spread);
        cbData.EmitterParams1 = glm::vec4(emitter.Gravity.y, emitter.Bounce, emitter.CollisionDamping, emitter.CollisionThickness);
        cbData.ParticleParams = glm::vec4(emitter.Lifetime, emitter.Size, (emitter.EnableDepthCollision && m_ParticleDepthCollisionEnabled) ? 1.0f : 0.0f, static_cast<float>(activeCount));
        cbData.ColorStart = emitter.ColorStart;
        cbData.ColorEnd = emitter.ColorEnd;

        cl->writeBuffer(m_ParticleSimulationCB.Get(), &cbData, sizeof(cbData));

        nvrhi::ITexture* depthSRV = depthTexture ? depthTexture : m_DefaultWhiteTexture.Get();
        nvrhi::ISampler* sampler = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();

        if (!m_ParticleSimulateBindingSet || m_ParticleCachedSimDepth != depthSRV) {
            m_ParticleCachedSimDepth = depthSRV;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ParticleSimulationCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_ParticleBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthSRV));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));
            m_ParticleSimulateBindingSet = dev->createBindingSet(setDesc, m_ParticleSimulateBindingLayout.Get());
        }

        if (m_ParticleSimulateBindingSet) {
            nvrhi::ComputeState cState;
            cState.setPipeline(m_ParticleSimulatePipeline.Get());
            cState.addBindingSet(m_ParticleSimulateBindingSet.Get());
            cl->setComputeState(cState);

            uint32_t groupCount = (activeCount + 63) / 64;
            cl->dispatch(groupCount, 1, 1);
            m_Stats.activeParticles = activeCount;
        }
    }

    void NVRHISceneRenderer::RenderParticles(
        nvrhi::ICommandList* cl,
        nvrhi::IFramebuffer* targetFb,
        nvrhi::ITexture* depthTexture,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos,
        uint32_t screenWidth,
        uint32_t screenHeight
    ) {
        if (!cl || !targetFb || !m_GPUParticlesEnabled || m_Stats.activeParticles == 0) return;
        if (!InitParticlePipelines() || !CreateParticleResources()) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_ParticleBuffer || !m_ParticleRenderCB) return;

        const auto& fbInfo = targetFb->getFramebufferInfo();
        if (!m_ParticleRenderPipeline || !(m_CurrentParticleRenderFbInfo == fbInfo)) {
            m_CurrentParticleRenderFbInfo = fbInfo;

            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setVertexShader(m_ParticleRenderVS.Get());
            pipeDesc.setPixelShader(m_ParticleRenderPS.Get());
            pipeDesc.addBindingLayout(m_ParticleRenderBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);

            pipeDesc.renderState.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::One)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::One)
                .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOpAlpha(nvrhi::BlendOp::Add);

            m_ParticleRenderPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, fbInfo, 0x50525443ULL // "PRTC"
            );
        }

        if (!m_ParticleRenderPipeline) return;

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        ParticleRenderConstantBufferData rcbData{};
        rcbData.View = view;
        rcbData.Proj = proj;
        rcbData.ViewProj = viewProj;
        rcbData.InvViewProj = invViewProj;
        rcbData.CameraPos = glm::vec4(camPos, m_ParticleSoftDistance);
        rcbData.ScreenParams = glm::vec4(float(screenWidth), float(screenHeight), 1.0f / float(screenWidth), 1.0f / float(screenHeight));

        cl->writeBuffer(m_ParticleRenderCB.Get(), &rcbData, sizeof(rcbData));

        nvrhi::ITexture* depthSRV = depthTexture ? depthTexture : m_DefaultWhiteTexture.Get();
        nvrhi::ISampler* sampler = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();

        if (!m_ParticleRenderBindingSet || m_ParticleCachedRenderDepth != depthSRV) {
            m_ParticleCachedRenderDepth = depthSRV;
            nvrhi::BindingSetDesc rSetDesc;
            rSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ParticleRenderCB.Get()));
            rSetDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_ParticleBuffer.Get()));
            rSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthSRV));
            rSetDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));
            m_ParticleRenderBindingSet = dev->createBindingSet(rSetDesc, m_ParticleRenderBindingLayout.Get());
        }

        if (m_ParticleRenderBindingSet) {
            nvrhi::GraphicsState gState;
            gState.setPipeline(m_ParticleRenderPipeline.Get());
            gState.setFramebuffer(targetFb);
            gState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(float(screenWidth), float(screenHeight))
            ));
            gState.addBindingSet(m_ParticleRenderBindingSet.Get());
            cl->setGraphicsState(gState);

            nvrhi::DrawArguments drawArgs;
            drawArgs.setVertexCount(6);
            drawArgs.setInstanceCount(m_Stats.activeParticles);
            cl->draw(drawArgs);

            m_Stats.drawCalls++;
        }
    }

    bool NVRHISceneRenderer::CreateGPUDrivenResources() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_InstanceBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(GPUDrivenInstanceData);
            bDesc.structStride = sizeof(GPUDrivenInstanceData);
            bDesc.debugName = "NVRHI_GPUDrivenInstances";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_InstanceBuffer = dev->createBuffer(bDesc);
        }

        if (!m_GPUMaterialBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(GPUMaterialData);
            bDesc.structStride = sizeof(GPUMaterialData);
            bDesc.debugName = "NVRHI_GPUMaterialBuffer";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_GPUMaterialBuffer = dev->createBuffer(bDesc);
        }

        if (!m_CulledDrawArgsUAVBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(nvrhi::DrawIndexedIndirectArguments);
            bDesc.structStride = sizeof(nvrhi::DrawIndexedIndirectArguments);
            bDesc.debugName = "NVRHI_CulledDrawArgsUAV";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_CulledDrawArgsUAVBuffer = dev->createBuffer(bDesc);
        }

        if (!m_IndirectDrawArgsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(nvrhi::DrawIndexedIndirectArguments);
            bDesc.structStride = 0;
            bDesc.debugName = "NVRHI_IndirectDrawArgs";
            bDesc.isDrawIndirectArgs = true;
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::IndirectArgument;
            bDesc.keepInitialState = true;
            m_IndirectDrawArgsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_CompactedDrawArgsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GPU_INSTANCES * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_CompactedDrawArgs";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_CompactedDrawArgsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_IndirectDrawCountBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = 16 * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_IndirectDrawCounts";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_IndirectDrawCountBuffer = dev->createBuffer(bDesc);
        }

        return m_InstanceBuffer && m_GPUMaterialBuffer && m_CulledDrawArgsUAVBuffer && m_IndirectDrawArgsBuffer && m_CompactedDrawArgsBuffer && m_IndirectDrawCountBuffer;
    }

    void NVRHISceneRenderer::DestroyGPUDrivenResources() {
        m_InstanceBuffer = nullptr;
        m_GPUMaterialBuffer = nullptr;
        m_CulledDrawArgsUAVBuffer = nullptr;
        m_IndirectDrawArgsBuffer = nullptr;
        m_CompactedDrawArgsBuffer = nullptr;
        m_IndirectDrawCountBuffer = nullptr;
        GetActiveTemporalContext().InstanceCullingBindingSet = nullptr;
        GetActiveTemporalContext().CachedInstanceBuffer = nullptr;
        m_GBufferBindingSetCache.clear();
    }

    bool NVRHISceneRenderer::CreateHiZResources(uint32_t baseWidth, uint32_t baseHeight) {
        if (baseWidth == 0 || baseHeight == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        auto& tempCtx = GetActiveTemporalContext();

        uint32_t clampedBaseW = (baseWidth > 0) ? std::min(baseWidth, HIZ_BASE_WIDTH) : HIZ_BASE_WIDTH;
        uint32_t clampedBaseH = (baseHeight > 0) ? std::min(baseHeight, HIZ_BASE_HEIGHT) : HIZ_BASE_HEIGHT;

        if (tempCtx.HiZMipTextures[0] && tempCtx.HiZMipTextures[0]->getDesc().width == clampedBaseW && tempCtx.HiZMipTextures[0]->getDesc().height == clampedBaseH) {
            return true;
        }

        DestroyHiZResources();

        for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
            uint32_t mipW = std::max(1u, clampedBaseW >> i);
            uint32_t mipH = std::max(1u, clampedBaseH >> i);

            nvrhi::TextureDesc tDesc;
            tDesc.width = mipW;
            tDesc.height = mipH;
            tDesc.format = nvrhi::Format::R32_FLOAT;
            tDesc.dimension = nvrhi::TextureDimension::Texture2D;
            tDesc.isShaderResource = true;
            tDesc.isUAV = true;
            tDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            tDesc.keepInitialState = true;
            tDesc.debugName = "NVRHI_HiZ_Mip_" + std::to_string(i);
            tempCtx.HiZMipTextures[i] = dev->createTexture(tDesc);
            if (!tempCtx.HiZMipTextures[i]) return false;
        }

        if (!m_HiZPointSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(false);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            m_HiZPointSampler = dev->createSampler(sDesc);
        }

        return true;
    }

    void NVRHISceneRenderer::DestroyHiZResources() {
        auto& tempCtx = GetActiveTemporalContext();
        for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
            tempCtx.HiZMipTextures[i] = nullptr;
            tempCtx.HiZMipBindingSets[i] = nullptr;
        }
        tempCtx.HiZCachedDepthTexture = nullptr;
        tempCtx.InstanceCullingBindingSet = nullptr;
        tempCtx.CachedInstanceBuffer = nullptr;
        tempCtx.MeshletCullBindingSet = nullptr;
        tempCtx.CachedMeshletBuffer = nullptr;
        tempCtx.HiZInitialized = false;
    }

    bool NVRHISceneRenderer::InitHiZPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadHiZSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_HiZDownsampleCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "HiZDownsampleCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "HiZDownsampleCS";
            m_HiZDownsampleCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_HiZDownsampleCS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile HiZDownsampleCS");
            return false;
        }

        if (!m_HiZBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_HiZBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_HiZPipeline && m_HiZBindingLayout && m_HiZDownsampleCS) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_HiZDownsampleCS.Get());
            cpDesc.addBindingLayout(m_HiZBindingLayout.Get());
            m_HiZPipeline = dev->createComputePipeline(cpDesc);
        }

        return m_HiZPipeline != nullptr;
    }

    bool NVRHISceneRenderer::InitInstanceCullingPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadInstanceCullingSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_InstanceCullingCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "InstanceCullingCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "InstanceCullingCS";
            m_InstanceCullingCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_InstanceCullingCS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile InstanceCullingCS");
            return false;
        }

        if (!m_InstanceCullingBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));   // t0 (Instances)
            for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
                layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1 + i));   // t1..t8 (HiZ Mips)
            }
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                 // s0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));   // u0 (IndirectDrawArgs)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));   // u1 (CompactedDrawArgs)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2));   // u2 (DrawCountBuffer)
            m_InstanceCullingBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_InstanceCullingPipeline && m_InstanceCullingBindingLayout && m_InstanceCullingCS) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_InstanceCullingCS.Get());
            cpDesc.addBindingLayout(m_InstanceCullingBindingLayout.Get());
            m_InstanceCullingPipeline = dev->createComputePipeline(cpDesc);
        }

        return m_InstanceCullingPipeline != nullptr;
    }

    void NVRHISceneRenderer::GenerateHiZPyramid(nvrhi::ICommandList* cl, nvrhi::ITexture* depthTexture) {
        if (!cl || !depthTexture) return;
        if (!InitHiZPipelines()) return;
        if (!CreateHiZResources(HIZ_BASE_WIDTH, HIZ_BASE_HEIGHT)) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_HiZPipeline || !m_HiZCB) return;

        auto& tempCtx = GetActiveTemporalContext();

        // Pass 0: Downsample from full-res depthTexture into Mip 0
        {
            cl->setTextureState(depthTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->setTextureState(tempCtx.HiZMipTextures[0].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
            cl->commitBarriers();

            uint32_t srcW = depthTexture->getDesc().width;
            uint32_t srcH = depthTexture->getDesc().height;
            uint32_t dstW = tempCtx.HiZMipTextures[0]->getDesc().width;
            uint32_t dstH = tempCtx.HiZMipTextures[0]->getDesc().height;

            HiZConstantBufferData cbData{};
            cbData.SourceSize = glm::vec4(float(srcW), float(srcH), 1.0f / float(srcW), 1.0f / float(srcH));
            cbData.DestSize = glm::vec4(float(dstW), float(dstH), 1.0f / float(dstW), 1.0f / float(dstH));
            cbData.IsFirstMip = 1;
            cbData.MipLevel = 0;
            cbData.IsReversedZ = m_ReversedZEnabled ? 1 : 0;
            cl->writeBuffer(m_HiZCB.Get(), &cbData, sizeof(cbData));

            if (tempCtx.HiZCachedDepthTexture != depthTexture) {
                tempCtx.HiZCachedDepthTexture = depthTexture;
                tempCtx.HiZMipBindingSets[0] = nullptr;
            }

            if (!tempCtx.HiZMipBindingSets[0]) {
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_HiZCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTexture));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, tempCtx.HiZMipTextures[0].Get()));
                tempCtx.HiZMipBindingSets[0] = dev->createBindingSet(setDesc, m_HiZBindingLayout.Get());
            }

            if (tempCtx.HiZMipBindingSets[0]) {
                nvrhi::ComputeState cState;
                cState.setPipeline(m_HiZPipeline.Get());
                cState.addBindingSet(tempCtx.HiZMipBindingSets[0].Get());
                cl->setComputeState(cState);
                cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
            }
        }

        // Passes 1..7: Downsample from Mip k-1 into Mip k
        for (uint32_t k = 1; k < HIZ_MIP_COUNT; ++k) {
            cl->setTextureState(tempCtx.HiZMipTextures[k - 1].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->setTextureState(tempCtx.HiZMipTextures[k].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
            cl->commitBarriers();
            uint32_t srcW = tempCtx.HiZMipTextures[k - 1]->getDesc().width;
            uint32_t srcH = tempCtx.HiZMipTextures[k - 1]->getDesc().height;
            uint32_t dstW = tempCtx.HiZMipTextures[k]->getDesc().width;
            uint32_t dstH = tempCtx.HiZMipTextures[k]->getDesc().height;

            HiZConstantBufferData cbData{};
            cbData.SourceSize = glm::vec4(float(srcW), float(srcH), 1.0f / float(srcW), 1.0f / float(srcH));
            cbData.DestSize = glm::vec4(float(dstW), float(dstH), 1.0f / float(dstW), 1.0f / float(dstH));
            cbData.IsFirstMip = 0;
            cbData.MipLevel = k;
            cbData.IsReversedZ = m_ReversedZEnabled ? 1 : 0;
            cl->writeBuffer(m_HiZCB.Get(), &cbData, sizeof(cbData));

            if (!tempCtx.HiZMipBindingSets[k]) {
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_HiZCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, tempCtx.HiZMipTextures[k - 1].Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, tempCtx.HiZMipTextures[k].Get()));
                tempCtx.HiZMipBindingSets[k] = dev->createBindingSet(setDesc, m_HiZBindingLayout.Get());
            }

            if (tempCtx.HiZMipBindingSets[k]) {
                nvrhi::ComputeState cState;
                cState.setPipeline(m_HiZPipeline.Get());
                cState.addBindingSet(tempCtx.HiZMipBindingSets[k].Get());
                cl->setComputeState(cState);
                cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
            }
        }

        if (HIZ_MIP_COUNT > 0 && tempCtx.HiZMipTextures[HIZ_MIP_COUNT - 1]) {
            cl->setTextureState(tempCtx.HiZMipTextures[HIZ_MIP_COUNT - 1].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->commitBarriers();
        }

        tempCtx.HiZInitialized = true;
    }


    // =========================================================================
    // Meshlet Culling Subsystem
    // =========================================================================

    std::string NVRHISceneRenderer::LoadMeshletCullSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/MeshletCull.hlsl",
            "../EngineContent/Shaders/NVRHI/MeshletCull.hlsl",
            "../../EngineContent/Shaders/NVRHI/MeshletCull.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/MeshletCull.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string c = buffer.str();
                if (!c.empty()) return c;
            }
        }

        return std::string(EmbeddedShaders::MeshletCull);
    }

    bool NVRHISceneRenderer::InitMeshletPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_MeshletCullCS) {
            std::string hlslSource = LoadMeshletCullSource();
            NVRHIBackend backend = NVRHIContext::GetBackend();

            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "MeshletCullCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "MeshletCullCS";
            m_MeshletCullCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_MeshletCullCS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile MeshletCullCS");
            return false;
        }

        if (!m_MeshletCullBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));   // t0 (Meshlets)
            for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
                layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1 + i));   // t1..t8 (HiZ Mips)
            }
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                 // s0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));   // u0 (IndirectDrawArgs)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));   // u1 (CompactedMeshlets)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2));   // u2 (MeshletStatsBuffer)
            m_MeshletCullBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_MeshletCullPipeline && m_MeshletCullBindingLayout && m_MeshletCullCS) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_MeshletCullCS.Get());
            cpDesc.addBindingLayout(m_MeshletCullBindingLayout.Get());
            m_MeshletCullPipeline = dev->createComputePipeline(cpDesc);
        }

        return m_MeshletCullPipeline != nullptr;
    }

    bool NVRHISceneRenderer::CreateMeshletResources(uint32_t maxMeshlets) {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        maxMeshlets = std::max(maxMeshlets, 1024u);

        if (m_AllocatedMeshletCapacity < maxMeshlets) {
            m_MeshletBuffer = nullptr;
            m_MeshletDrawArgsBuffer = nullptr;
            m_MeshletCompactedBuffer = nullptr;
            m_MeshletStatsBuffer = nullptr;
            GetActiveTemporalContext().MeshletCullBindingSet = nullptr;
            GetActiveTemporalContext().CachedMeshletBuffer = nullptr;
            m_AllocatedMeshletCapacity = maxMeshlets;
        }

        if (!m_MeshletCullCB) {
            m_MeshletCullCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(MeshletCullConstantBufferData),
                "NVRHIScene_MeshletCullCB",
                true
            );
        }

        if (!m_MeshletBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = m_AllocatedMeshletCapacity * sizeof(MeshletGPU);
            bDesc.structStride = sizeof(MeshletGPU);
            bDesc.debugName = "NVRHI_Meshlets";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_MeshletBuffer = dev->createBuffer(bDesc);
        }

        if (!m_MeshletDrawArgsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = m_AllocatedMeshletCapacity * sizeof(nvrhi::DrawIndexedIndirectArguments);
            bDesc.structStride = sizeof(nvrhi::DrawIndexedIndirectArguments);
            bDesc.debugName = "NVRHI_MeshletDrawArgs";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_MeshletDrawArgsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_MeshletCompactedBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = m_AllocatedMeshletCapacity * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_MeshletCompacted";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_MeshletCompactedBuffer = dev->createBuffer(bDesc);
        }

        if (!m_MeshletStatsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = 16 * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_MeshletStats";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_MeshletStatsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            m_DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_HiZPointSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(false);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            m_HiZPointSampler = dev->createSampler(sDesc);
        }

        if (!m_DefaultBlackTexture) {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DefaultBlackTexture";
            m_DefaultBlackTexture = dev->createTexture(desc);
        }

        return m_MeshletBuffer && m_MeshletDrawArgsBuffer && m_MeshletCompactedBuffer && m_MeshletStatsBuffer && m_MeshletCullCB;
    }

    void NVRHISceneRenderer::DestroyMeshletResources() {
        m_MeshletBuffer = nullptr;
        m_MeshletDrawArgsBuffer = nullptr;
        m_MeshletCompactedBuffer = nullptr;
        m_MeshletStatsBuffer = nullptr;
        GetActiveTemporalContext().MeshletCullBindingSet = nullptr;
        GetActiveTemporalContext().CachedMeshletBuffer = nullptr;
        m_AllocatedMeshletCapacity = 0;
    }

    void NVRHISceneRenderer::DispatchMeshletCulling(
        nvrhi::ICommandList* cl,
        const std::vector<MeshletGPU>& meshlets,
        const glm::mat4& model,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos,
        uint32_t screenWidth,
        uint32_t screenHeight,
        nvrhi::ITexture* hiZTexture
    ) {
        if (!cl || meshlets.empty()) return;
        if (!InitMeshletPipelines()) return;
        if (!CreateMeshletResources(static_cast<uint32_t>(meshlets.size()))) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return;

        uint32_t totalMeshlets = static_cast<uint32_t>(meshlets.size());

        // Upload meshlet data
        cl->writeBuffer(m_MeshletBuffer.Get(), meshlets.data(), totalMeshlets * sizeof(MeshletGPU));

        // Zero out stats buffer
        uint32_t zeroStats[16] = { 0 };
        cl->writeBuffer(m_MeshletStatsBuffer.Get(), zeroStats, sizeof(zeroStats));

        glm::mat4 vp = proj * view;
        glm::vec4 planes[6] = {
            glm::vec4(vp[0][3] + vp[0][0], vp[1][3] + vp[1][0], vp[2][3] + vp[2][0], vp[3][3] + vp[3][0]), // Left
            glm::vec4(vp[0][3] - vp[0][0], vp[1][3] - vp[1][0], vp[2][3] - vp[2][0], vp[3][3] - vp[3][0]), // Right
            glm::vec4(vp[0][3] + vp[0][1], vp[1][3] + vp[1][1], vp[2][3] + vp[2][1], vp[3][3] + vp[3][1]), // Bottom
            glm::vec4(vp[0][3] - vp[0][1], vp[1][3] - vp[1][1], vp[2][3] - vp[2][1], vp[3][3] - vp[3][1]), // Top
            glm::vec4(vp[0][2],            vp[1][2],            vp[2][2],            vp[3][2]),            // Near
            glm::vec4(vp[0][3] - vp[0][2], vp[1][3] - vp[1][2], vp[2][3] - vp[2][2], vp[3][3] - vp[3][2])  // Far
        };

        for (int p = 0; p < 6; ++p) {
            float len = glm::length(glm::vec3(planes[p]));
            if (len > 1e-6f) planes[p] /= len;
        }

        // Zero-stall CPU evaluation for profiler overlay and stats verification
        uint32_t visibleCount = 0;
        uint32_t frustumCount = 0;
        uint32_t coneCount = 0;
        uint32_t lodCount = 0;
        uint32_t hizCount = 0;

        for (const auto& m : meshlets) {
            glm::vec3 worldCenter = glm::vec3(model * glm::vec4(glm::vec3(m.BoundingCenterRadius), 1.0f));
            float sX = glm::length(glm::vec3(model[0]));
            float sY = glm::length(glm::vec3(model[1]));
            float sZ = glm::length(glm::vec3(model[2]));
            float maxScale = std::max(sX, std::max(sY, sZ));
            float worldRadius = m.BoundingCenterRadius.w * maxScale * 1.15f;

            float camDist = glm::length(worldCenter - camPos);
            bool visible = true;

            if (camDist > m_MeshletMaxDrawDistance) {
                visible = false;
                lodCount++;
            } else if (m_MeshletDistanceLODEnabled) {
                float effectiveDist = camDist * std::max(0.01f, m_MeshletLODDistanceBias);
                if (effectiveDist < m.MinDistance || effectiveDist >= m.MaxDistance) {
                    visible = false;
                    lodCount++;
                }
            }

            if (visible && m_FrustumCullingEnabled) {
                for (int p = 0; p < 6; ++p) {
                    float dist = glm::dot(glm::vec3(planes[p]), worldCenter) + planes[p].w;
                    if (dist < -worldRadius) {
                        visible = false;
                        frustumCount++;
                        break;
                    }
                }
            }

            if (visible && m_MeshletConeCullingEnabled && m.ConeApexAndCutoff.w > -1.5f) {
                glm::vec3 worldApex = glm::vec3(model * glm::vec4(glm::vec3(m.ConeApexAndCutoff), 1.0f));
                glm::vec3 worldAxis = glm::normalize(glm::mat3(model) * glm::vec3(m.ConeAxis));
                if (MeshletBuilder::IsConeBackfacing(worldApex, worldAxis, m.ConeApexAndCutoff.w, camPos)) {
                    visible = false;
                    coneCount++;
                }
            }

            if (visible && m_MeshletHiZCullingEnabled && hiZTexture) {
                glm::vec4 clipPos = vp * glm::vec4(worldCenter, 1.0f);
                if (clipPos.w > 0.001f) {
                    float ndcZ = clipPos.z / clipPos.w;
                    if (ndcZ > 0.999f) {
                        visible = false;
                        hizCount++;
                    }
                }
            }

            if (visible) {
                visibleCount++;
            }
        }

        m_Stats.totalMeshlets = totalMeshlets;
        m_Stats.visibleMeshlets = visibleCount;
        m_Stats.frustumCulledMeshlets = frustumCount;
        m_Stats.coneCulledMeshlets = coneCount;
        m_Stats.lodCulledMeshlets = lodCount;
        m_Stats.hiZCulledMeshlets = hizCount;

        auto& tempCtx = GetActiveTemporalContext();

        // Fill constant buffer
        MeshletCullConstantBufferData cbData{};
        for (int p = 0; p < 6; ++p) cbData.FrustumPlanes[p] = planes[p];
        cbData.ViewProj = vp;
        cbData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : vp;
        cbData.ModelMatrix = model;
        cbData.CameraPosition = glm::vec4(camPos, m_MeshletLODDistanceBias);
        cbData.ViewportSize = glm::vec4(
            static_cast<float>(screenWidth),
            static_cast<float>(screenHeight),
            1.0f / static_cast<float>(screenWidth),
            1.0f / static_cast<float>(screenHeight)
        );
        cbData.TotalMeshlets = totalMeshlets;
        cbData.FrustumCullingEnabled = m_FrustumCullingEnabled ? 1 : 0;
        cbData.ConeCullingEnabled = m_MeshletConeCullingEnabled ? 1 : 0;
        cbData.HiZCullingEnabled = (m_MeshletHiZCullingEnabled && hiZTexture) ? 1 : 0;
        cbData.DistanceLODEnabled = m_MeshletDistanceLODEnabled ? 1 : 0;
        cbData.HiZMipLevels = hiZTexture ? HIZ_MIP_COUNT : 0;
        cbData.MaxDrawDistance = m_MeshletMaxDrawDistance;
        cbData.IsReversedZ = m_ReversedZEnabled ? 1.0f : 0.0f;

        cl->writeBuffer(m_MeshletCullCB.Get(), &cbData, sizeof(cbData));

        // Create / update binding set
        if (!tempCtx.MeshletCullBindingSet || tempCtx.CachedMeshletBuffer != m_MeshletBuffer.Get()) {
            tempCtx.CachedMeshletBuffer = m_MeshletBuffer.Get();
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_MeshletCullCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_MeshletBuffer.Get()));

            for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
                nvrhi::ITexture* mipTex = tempCtx.HiZMipTextures[i] ? tempCtx.HiZMipTextures[i].Get() : m_DefaultBlackTexture.Get();
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1 + i, mipTex));
            }

            nvrhi::ISampler* sampler = m_HiZPointSampler ? m_HiZPointSampler.Get() : m_DefaultSampler.Get();
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));

            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_MeshletDrawArgsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_MeshletCompactedBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_MeshletStatsBuffer.Get()));

            tempCtx.MeshletCullBindingSet = dev->createBindingSet(setDesc, m_MeshletCullBindingLayout.Get());
        }

        if (tempCtx.MeshletCullBindingSet) {
            nvrhi::ComputeState cState;
            cState.setPipeline(m_MeshletCullPipeline.Get());
            cState.addBindingSet(tempCtx.MeshletCullBindingSet.Get());
            cl->setComputeState(cState);
            cl->dispatch((totalMeshlets + 63) / 64, 1, 1);
        }
    }

    // -------------------------------------------------------------------------
    // Hardware Mesh Shading (Task / Amplification & Mesh Shaders) & Bindless Pipeline
    // -------------------------------------------------------------------------
    struct alignas(16) SceneMeshShaderConstantBufferData {
        glm::mat4 ViewProj;
        glm::mat4 PrevViewProj;
        glm::vec4 CameraPosition;   // xyz = pos, w = LODDistanceBias
        glm::vec4 FrustumPlanes[6]; // Normalized frustum planes
        glm::vec4 ViewportSize;     // xy = size, zw = 1/size
        uint32_t TotalMeshlets;
        uint32_t FrustumCullingEnabled;
        uint32_t ConeCullingEnabled;
        uint32_t DistanceLODEnabled;
        float MaxDrawDistance;
        float IsReversedZ;
        uint32_t BaseInstanceIndex;
        uint32_t PadConstants;
    };

    bool NVRHISceneRenderer::IsMeshShaderSupported() const {
        auto dev = NVRHIContext::GetDevice();
        return dev && dev->queryFeatureSupport(nvrhi::Feature::Meshlets);
    }

    bool NVRHISceneRenderer::InitMeshShaderPipeline() {
        if (m_MeshletDeferredPipeline) return true;

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !dev->queryFeatureSupport(nvrhi::Feature::Meshlets)) {
            return false;
        }

        // 1. Initialize GPU Scene and Bindless Heap
        if (!NVRHIBindlessHeap::Get().IsInitialized()) {
            NVRHIBindlessHeap::Get().Initialize(dev);
        }
        if (!GPUScene::Get().IsInitialized()) {
            GPUScene::Get().Initialize(dev);
        }

        // 2. Create Constant Buffer for Mesh Shader Constants
        if (!m_MeshShaderCB) {
            nvrhi::BufferDesc cbDesc;
            cbDesc.byteSize = sizeof(SceneMeshShaderConstantBufferData);
            cbDesc.debugName = "NVRHI_SceneMeshShaderCB";
            cbDesc.isConstantBuffer = true;
            m_MeshShaderCB = dev->createBuffer(cbDesc);
            if (!m_MeshShaderCB) return false;
        }

        // 3. Create Constants Binding Layout (space 0, slot 0)
        if (!m_MeshShaderConstantsBindingLayout) {
            nvrhi::BindingLayoutDesc bDesc;
            bDesc.setVisibility(nvrhi::ShaderType::All);
            bDesc.setRegisterSpaceAndDescriptorSet(0);
            bDesc.addItem(nvrhi::BindingLayoutItem::ConstantBuffer(0));
            bDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_MeshShaderConstantsBindingLayout = dev->createBindingLayout(bDesc);
            if (!m_MeshShaderConstantsBindingLayout) return false;
        }

        // 4. Create Constants Binding Set
        if (!m_MeshShaderConstantsBindingSet) {
            nvrhi::BindingSetDesc sDesc;
            sDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_MeshShaderCB.Get()));
            sDesc.addItem(nvrhi::BindingSetItem::Sampler(0, NVRHIBindlessHeap::Get().GetDefaultSampler()));
            m_MeshShaderConstantsBindingSet = dev->createBindingSet(sDesc, m_MeshShaderConstantsBindingLayout.Get());
            if (!m_MeshShaderConstantsBindingSet) return false;
        }

        // 5. Compile Task, Mesh, and Pixel Shaders
        auto& cache = NVRHIPipelineCache::Get();
        std::string source = std::string(EmbeddedShaders::SceneMeshShader);
        NVRHIBackend backend = (dev->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) ? NVRHIBackend::Vulkan : NVRHIBackend::D3D12;

        ShaderCompileOptions asOpt;
        asOpt.source = source;
        asOpt.entryPoint = "ASMain";
        asOpt.stage = nvrhi::ShaderType::Amplification;
        asOpt.targetBackend = backend;
        asOpt.debugName = "SceneMeshShader_AS";
        nvrhi::ShaderHandle asShader = cache.GetOrCreateShader(dev, asOpt);

        ShaderCompileOptions msOpt;
        msOpt.source = source;
        msOpt.entryPoint = "MSMain";
        msOpt.stage = nvrhi::ShaderType::Mesh;
        msOpt.targetBackend = backend;
        msOpt.debugName = "SceneMeshShader_MS";
        nvrhi::ShaderHandle msShader = cache.GetOrCreateShader(dev, msOpt);

        ShaderCompileOptions psOpt;
        psOpt.source = source;
        psOpt.entryPoint = "PSMain";
        psOpt.stage = nvrhi::ShaderType::Pixel;
        psOpt.targetBackend = backend;
        psOpt.debugName = "SceneMeshShader_PS";
        nvrhi::ShaderHandle psShader = cache.GetOrCreateShader(dev, psOpt);

        if (!asShader || !msShader || !psShader) {
            ENG_CORE_WARN("[NVRHISceneRenderer] Failed to compile Task/Mesh/Pixel shaders for Mesh Shading pipeline!");
            return false;
        }

        // 6. Create Meshlet Pipeline Desc
        nvrhi::MeshletPipelineDesc pDesc;
        pDesc.setAmplificationShader(asShader.Get());
        pDesc.setMeshShader(msShader.Get());
        pDesc.setPixelShader(psShader.Get());
        pDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

        // Binding Layouts:
        // Set 0: Constants (space 0)
        pDesc.addBindingLayout(m_MeshShaderConstantsBindingLayout.Get());
        // Set 1: GPUScene Buffers (space 0)
        pDesc.addBindingLayout(GPUScene::Get().GetSceneBindingLayout());
        // Set 2: Bindless Texture Descriptor Table (space 1)
        pDesc.addBindingLayout(NVRHIBindlessHeap::Get().GetBindingLayout());

        // Render State (Deferred G-Buffer)
        pDesc.renderState.depthStencilState.depthTestEnable = true;
        pDesc.renderState.depthStencilState.depthWriteEnable = true;
        pDesc.renderState.depthStencilState.depthFunc = m_ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual;
        pDesc.renderState.rasterState.cullMode = nvrhi::RasterCullMode::Back;

        // G-Buffer formats: 4 Color targets (RGBA16F, RGBA16F, RGBA16F, RGBA16F) + Depth (D32)
        nvrhi::FramebufferInfo fbInfo;
        fbInfo.colorFormats.push_back(nvrhi::Format::RGBA16_FLOAT); // GBufferA
        fbInfo.colorFormats.push_back(nvrhi::Format::RGBA16_FLOAT); // GBufferB
        fbInfo.colorFormats.push_back(nvrhi::Format::RGBA16_FLOAT); // GBufferC
        fbInfo.colorFormats.push_back(nvrhi::Format::RGBA16_FLOAT); // GBufferD
        fbInfo.depthFormat = nvrhi::Format::D32;

        m_MeshletDeferredPipeline = dev->createMeshletPipeline(pDesc, fbInfo);
        if (!m_MeshletDeferredPipeline) {
            ENG_CORE_WARN("[NVRHISceneRenderer] Failed to create G-Buffer Meshlet Pipeline!");
            return false;
        }

        ENG_CORE_INFO("[NVRHISceneRenderer] Hardware Mesh Shading (Task + Mesh Shaders + Bindless Heap) Pipeline initialized successfully!");
        return true;
    }

    void NVRHISceneRenderer::RenderSceneMeshShaderPass(
        nvrhi::ICommandList* cl,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos,
        uint32_t screenWidth,
        uint32_t screenHeight,
        nvrhi::IFramebuffer* gbufferFramebuffer
    ) {
        if (!cl || !gbufferFramebuffer) return;
        if (!IsMeshShaderSupported() || !m_MeshShaderRenderingEnabled) return;
        if (!InitMeshShaderPipeline()) return;

        uint32_t totalMeshlets = GPUScene::Get().GetTotalMeshletsCount();
        if (totalMeshlets == 0) return;

        // Update GPU Scene structured buffers
        GPUScene::Get().UpdateGPUBuffers(cl);

        glm::mat4 vp = proj * view;
        glm::vec4 planes[6] = {
            glm::vec4(vp[0][3] + vp[0][0], vp[1][3] + vp[1][0], vp[2][3] + vp[2][0], vp[3][3] + vp[3][0]), // Left
            glm::vec4(vp[0][3] - vp[0][0], vp[1][3] - vp[1][0], vp[2][3] - vp[2][0], vp[3][3] - vp[3][0]), // Right
            glm::vec4(vp[0][3] + vp[0][1], vp[1][3] + vp[1][1], vp[2][3] + vp[2][1], vp[3][3] + vp[3][1]), // Bottom
            glm::vec4(vp[0][3] - vp[0][1], vp[1][3] - vp[1][1], vp[2][3] - vp[2][1], vp[3][3] - vp[3][1]), // Top
            glm::vec4(vp[0][2],            vp[1][2],            vp[2][2],            vp[3][2]),            // Near
            glm::vec4(vp[0][3] - vp[0][2], vp[1][3] - vp[1][2], vp[2][3] - vp[2][2], vp[3][3] - vp[3][2])  // Far
        };

        for (int p = 0; p < 6; ++p) {
            float len = glm::length(glm::vec3(planes[p]));
            if (len > 1e-6f) planes[p] /= len;
        }

        auto& tempCtx = GetActiveTemporalContext();

        // Write Constant Buffer
        SceneMeshShaderConstantBufferData cbData{};
        cbData.ViewProj = vp;
        cbData.PrevViewProj = tempCtx.HasPrevViewProj ? tempCtx.PrevViewProj : vp;
        cbData.CameraPosition = glm::vec4(camPos, m_MeshletLODDistanceBias);
        for (int p = 0; p < 6; ++p) cbData.FrustumPlanes[p] = planes[p];
        cbData.ViewportSize = glm::vec4(
            static_cast<float>(screenWidth),
            static_cast<float>(screenHeight),
            1.0f / static_cast<float>(screenWidth),
            1.0f / static_cast<float>(screenHeight)
        );
        cbData.TotalMeshlets = totalMeshlets;
        cbData.FrustumCullingEnabled = m_FrustumCullingEnabled ? 1 : 0;
        cbData.ConeCullingEnabled = m_MeshletConeCullingEnabled ? 1 : 0;
        cbData.DistanceLODEnabled = m_MeshletDistanceLODEnabled ? 1 : 0;
        cbData.MaxDrawDistance = m_MeshletMaxDrawDistance;
        cbData.IsReversedZ = m_ReversedZEnabled ? 1.0f : 0.0f;
        cbData.BaseInstanceIndex = 0;

        cl->writeBuffer(m_MeshShaderCB.Get(), &cbData, sizeof(cbData));

        // Bind Meshlet State
        nvrhi::MeshletState mState;
        mState.setPipeline(m_MeshletDeferredPipeline.Get());
        mState.setFramebuffer(gbufferFramebuffer);
        mState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(0.0f, static_cast<float>(screenWidth), 0.0f, static_cast<float>(screenHeight), 0.0f, 1.0f)
        ));

        // Set 0: Constants (space 0)
        mState.addBindingSet(m_MeshShaderConstantsBindingSet.Get());
        // Set 1: GPUScene (space 0)
        mState.addBindingSet(GPUScene::Get().GetSceneBindingSet());
        // Set 2: Global Bindless Texture Descriptor Table (space 1)
        mState.addBindingSet(NVRHIBindlessHeap::Get().GetDescriptorTable());

        cl->setMeshletState(mState);

        // Hardware Amplification Shader Dispatch (32 meshlets per task threadgroup)
        uint32_t dispatchGroups = (totalMeshlets + 31) / 32;
        cl->dispatchMesh(dispatchGroups, 1, 1);

        m_Stats.meshShaderSupported = true;
        m_Stats.meshShaderUsed = true;
        m_Stats.meshShaderDispatches++;
        m_Stats.bindlessEnabled = true;
    }

    bool NVRHISceneRenderer::InitVirtualShadowMap() {
        if (m_VirtualShadowMap && m_VirtualShadowMap->IsInitialized()) {
            return true;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_VirtualShadowMap) {
            m_VirtualShadowMap = std::make_unique<VirtualShadowMap>();
        }

        return m_VirtualShadowMap->Initialize(dev);
    }

    bool NVRHISceneRenderer::InitGPUOcclusionCulling() {
        if (m_GPUOcclusionCulling && m_GPUOcclusionCulling->IsInitialized()) {
            return true;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_GPUOcclusionCulling) {
            m_GPUOcclusionCulling = std::make_unique<GPUOcclusionCulling>();
        }

        return m_GPUOcclusionCulling->Initialize(dev);
    }

    bool NVRHISceneRenderer::InitDDGIVolume() {
        return InitDDGIVolume(DDGIVolumeDesc{});
    }

    bool NVRHISceneRenderer::InitDDGIVolume(const DDGIVolumeDesc& desc) {
        if (m_DDGIVolume && m_DDGIVolume->IsInitialized()) {
            return true;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_DDGIVolume) {
            m_DDGIVolume = std::make_unique<DDGIVolume>();
        }

        return m_DDGIVolume->Init(dev, desc);
    }

    bool NVRHISceneRenderer::InitTSR() {
        return InitTSR(TSRDesc{});
    }

    bool NVRHISceneRenderer::InitTSR(const TSRDesc& desc) {
        if (m_TSR && m_TSR->IsInitialized()) {
            return true;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_TSR) {
            m_TSR = std::make_unique<TemporalSuperResolution>();
        }

        return m_TSR->Init(dev, desc);
    }

} // namespace Engivix
