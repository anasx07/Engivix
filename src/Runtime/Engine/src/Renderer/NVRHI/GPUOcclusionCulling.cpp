#include "Engivix/Renderer/NVRHI/GPUOcclusionCulling.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Core/Log.h"
#include "EmbeddedShaders.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    GPUOcclusionCulling::GPUOcclusionCulling() = default;

    GPUOcclusionCulling::~GPUOcclusionCulling() {
        Shutdown();
    }

    bool GPUOcclusionCulling::Initialize(
        nvrhi::IDevice* device,
        uint32_t maxInstances,
        uint32_t baseWidth,
        uint32_t baseHeight
    ) {
        std::lock_guard<std::mutex> lock(m_Mutex);

        if (m_Initialized) Shutdown();

        m_Device = device;
        m_MaxInstances = std::max(maxInstances, 1024u);
        m_BaseWidth = std::max(baseWidth, 64u);
        m_BaseHeight = std::max(baseHeight, 64u);
        m_CurrentHiZIndex = 0;
        m_PrevHiZIndex = 1;

        m_Stats.TotalInstances = 0;
        m_Stats.Pass1Visible = 0;
        m_Stats.Pass2Visible = 0;
        m_Stats.FrustumCulled = 0;
        m_Stats.HiZCulled = 0;
        m_Stats.OverdrawReductionPercentage = 0.0f;

        if (m_Device) {
            if (!CreateGPUResources()) {
                ENG_CORE_ERROR("[GPUOcclusionCulling] Failed to create GPU resources!");
                Shutdown();
                return false;
            }

            if (!InitCullingPipeline() || !InitHiZPipelines()) {
                ENG_CORE_ERROR("[GPUOcclusionCulling] Failed to initialize compute pipelines!");
                Shutdown();
                return false;
            }
        }

        m_Initialized = true;
        ENG_CORE_INFO("[GPUOcclusionCulling] Initialized successfully. MaxInstances: {}, HiZ Base: {}x{}",
            m_MaxInstances, m_BaseWidth, m_BaseHeight);
        return true;
    }

    void GPUOcclusionCulling::Shutdown() {
        std::lock_guard<std::mutex> lock(m_Mutex);

        for (uint32_t h = 0; h < 2; ++h) {
            for (uint32_t m = 0; m < HIZ_MIP_COUNT; ++m) {
                m_HiZMipTextures[h][m] = nullptr;
                m_HiZMipBindingSets[h][m] = nullptr;
            }
            m_IndirectDrawArgsBuffer[h] = nullptr;
            m_DrawCountBuffer[h] = nullptr;
        }

        m_VisibilityMaskBuffer = nullptr;
        m_CachedDepthTextures = {};
        m_CullBindingSets = {};
        m_CachedCullInstanceBuffer = nullptr;

        m_CullCS = nullptr;
        m_CullBindingLayout = nullptr;
        m_CullPipeline = nullptr;
        m_CullCB = nullptr;

        m_HiZDownsampleCS = nullptr;
        m_HiZBindingLayout = nullptr;
        m_HiZPipeline = nullptr;
        m_HiZCB = nullptr;
        m_HiZPointSampler = nullptr;

        m_Initialized = false;
        m_Device = nullptr;
    }

    bool GPUOcclusionCulling::CreateGPUResources() {
        if (!m_Device) return false;

        // 1. Double-buffered Hi-Z Textures (2 history chains x 8 mips)
        for (uint32_t h = 0; h < 2; ++h) {
            for (uint32_t m = 0; m < HIZ_MIP_COUNT; ++m) {
                uint32_t mipW = std::max(1u, m_BaseWidth >> m);
                uint32_t mipH = std::max(1u, m_BaseHeight >> m);

                nvrhi::TextureDesc tDesc;
                tDesc.width = mipW;
                tDesc.height = mipH;
                tDesc.format = nvrhi::Format::R32_FLOAT;
                tDesc.dimension = nvrhi::TextureDimension::Texture2D;
                tDesc.isShaderResource = true;
                tDesc.isUAV = true;
                tDesc.initialState = nvrhi::ResourceStates::ShaderResource;
                tDesc.keepInitialState = true;
                tDesc.debugName = "GPU_HiZ_H" + std::to_string(h) + "_Mip" + std::to_string(m);

                m_HiZMipTextures[h][m] = m_Device->createTexture(tDesc);
                if (!m_HiZMipTextures[h][m]) return false;
            }
        }

        // 2. Point Sampler for Hi-Z
        if (!m_HiZPointSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(false);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            m_HiZPointSampler = m_Device->createSampler(sDesc);
            if (!m_HiZPointSampler) return false;
        }

        // 3. Indirect Draw Argument & Count Buffers for Pass 1 and Pass 2
        for (uint32_t h = 0; h < 2; ++h) {
            nvrhi::BufferDesc argDesc;
            argDesc.byteSize = m_MaxInstances * sizeof(nvrhi::DrawIndexedIndirectArguments);
            argDesc.structStride = sizeof(nvrhi::DrawIndexedIndirectArguments);
            argDesc.debugName = "GPU_IndirectDrawArgs_Pass" + std::to_string(h + 1);
            argDesc.canHaveUAVs = true;
            argDesc.isDrawIndirectArgs = true;
            argDesc.initialState = nvrhi::ResourceStates::Common;
            argDesc.keepInitialState = true;
            m_IndirectDrawArgsBuffer[h] = m_Device->createBuffer(argDesc);
            if (!m_IndirectDrawArgsBuffer[h]) return false;

            nvrhi::BufferDesc countDesc;
            countDesc.byteSize = 16 * sizeof(uint32_t);
            countDesc.structStride = sizeof(uint32_t);
            countDesc.debugName = "GPU_DrawCount_Pass" + std::to_string(h + 1);
            countDesc.canHaveUAVs = true;
            countDesc.isDrawIndirectArgs = true;
            countDesc.initialState = nvrhi::ResourceStates::Common;
            countDesc.keepInitialState = true;
            m_DrawCountBuffer[h] = m_Device->createBuffer(countDesc);
            if (!m_DrawCountBuffer[h]) return false;
        }

        // 4. Visibility Mask Buffer (1 uint32_t per instance: 0 = culled, 1 = pass 1, 2 = pass 2)
        nvrhi::BufferDesc maskDesc;
        maskDesc.byteSize = m_MaxInstances * sizeof(uint32_t);
        maskDesc.structStride = sizeof(uint32_t);
        maskDesc.debugName = "GPU_VisibilityMask";
        maskDesc.canHaveUAVs = true;
        maskDesc.initialState = nvrhi::ResourceStates::Common;
        maskDesc.keepInitialState = true;
        m_VisibilityMaskBuffer = m_Device->createBuffer(maskDesc);
        if (!m_VisibilityMaskBuffer) return false;

        // 5. Constant Buffers
        nvrhi::BufferDesc cullCbDesc;
        cullCbDesc.byteSize = sizeof(TwoPassCullConstants);
        cullCbDesc.isConstantBuffer = true;
        cullCbDesc.isVolatile = true;
        cullCbDesc.maxVersions = 64;
        cullCbDesc.debugName = "GPU_TwoPassCullCB";
        m_CullCB = m_Device->createBuffer(cullCbDesc);
        if (!m_CullCB) return false;

        nvrhi::BufferDesc hizCbDesc;
        hizCbDesc.byteSize = sizeof(HiZGenerateConstants);
        hizCbDesc.isConstantBuffer = true;
        hizCbDesc.isVolatile = true;
        hizCbDesc.maxVersions = 64;
        hizCbDesc.debugName = "GPU_HiZGenerateCB";
        m_HiZCB = m_Device->createBuffer(hizCbDesc);
        if (!m_HiZCB) return false;

        return true;
    }

    bool GPUOcclusionCulling::InitCullingPipeline() {
        if (!m_Device) return false;

        NVRHIBackend backend = NVRHIBackend::D3D12;
        if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D11) backend = NVRHIBackend::D3D11;
        else if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) backend = NVRHIBackend::Vulkan;

        if (!m_CullCS) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::TwoPassCulling);
            opt.entryPoint = "TwoPassCullCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "TwoPassCullCS";
            m_CullCS = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_CullCS) return false;

        if (!m_CullBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));   // t0 (Instances)
            for (uint32_t i = 0; i < HIZ_MIP_COUNT; ++i) {
                layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1 + i));   // t1..t8 (HiZ Mips)
            }
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                 // s0 (HiZSampler)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));   // u0 (IndirectDrawArgs)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));   // u1 (VisibilityMask)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2));   // u2 (DrawCountBuffer)

            m_CullBindingLayout = m_Device->createBindingLayout(layoutDesc);
        }
        if (!m_CullBindingLayout) return false;

        if (!m_CullPipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_CullCS.Get());
            cpDesc.addBindingLayout(m_CullBindingLayout.Get());
            m_CullPipeline = m_Device->createComputePipeline(cpDesc);
        }

        return m_CullPipeline != nullptr;
    }

    bool GPUOcclusionCulling::InitHiZPipelines() {
        if (!m_Device) return false;

        NVRHIBackend backend = NVRHIBackend::D3D12;
        if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D11) backend = NVRHIBackend::D3D11;
        else if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) backend = NVRHIBackend::Vulkan;

        if (!m_HiZDownsampleCS) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::HiZGenerate);
            opt.entryPoint = "HiZDownsampleCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "HiZDownsampleCS";
            m_HiZDownsampleCS = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_HiZDownsampleCS) return false;

        if (!m_HiZBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));            // t0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // s0
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));            // u0
            m_HiZBindingLayout = m_Device->createBindingLayout(layoutDesc);
        }
        if (!m_HiZBindingLayout) return false;

        if (!m_HiZPipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_HiZDownsampleCS.Get());
            cpDesc.addBindingLayout(m_HiZBindingLayout.Get());
            m_HiZPipeline = m_Device->createComputePipeline(cpDesc);
        }

        return m_HiZPipeline != nullptr;
    }

    void GPUOcclusionCulling::BeginFrame(
        const glm::mat4& viewProj,
        const glm::mat4& prevViewProj,
        const glm::vec3& camPos,
        uint32_t viewportWidth,
        uint32_t viewportHeight,
        bool reversedZ
    ) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_ReversedZ = reversedZ;

        // Calculate 6 normalized frustum planes
        glm::vec4 planes[6] = {
            glm::vec4(viewProj[0][3] + viewProj[0][0], viewProj[1][3] + viewProj[1][0], viewProj[2][3] + viewProj[2][0], viewProj[3][3] + viewProj[3][0]), // Left
            glm::vec4(viewProj[0][3] - viewProj[0][0], viewProj[1][3] - viewProj[1][0], viewProj[2][3] - viewProj[2][0], viewProj[3][3] - viewProj[3][0]), // Right
            glm::vec4(viewProj[0][3] + viewProj[0][1], viewProj[1][3] + viewProj[1][1], viewProj[2][3] + viewProj[2][1], viewProj[3][3] + viewProj[3][1]), // Bottom
            glm::vec4(viewProj[0][3] - viewProj[0][1], viewProj[1][3] - viewProj[1][1], viewProj[2][3] - viewProj[2][1], viewProj[3][3] - viewProj[3][1]), // Top
            glm::vec4(viewProj[0][2],                  viewProj[1][2],                  viewProj[2][2],                  viewProj[3][2]),                  // Near
            glm::vec4(viewProj[0][3] - viewProj[0][2], viewProj[1][3] - viewProj[1][2], viewProj[2][3] - viewProj[2][2], viewProj[3][3] - viewProj[3][2])  // Far
        };

        for (int p = 0; p < 6; ++p) {
            float len = glm::length(glm::vec3(planes[p]));
            if (len > 1e-6f) planes[p] /= len;
            m_CurrentConstants.FrustumPlanes[p] = planes[p];
        }

        m_CurrentConstants.ViewProj = viewProj;
        m_CurrentConstants.PrevViewProj = prevViewProj;
        m_CurrentConstants.CameraPosition = glm::vec4(camPos, 1.0f);
        m_CurrentConstants.ViewportSize = glm::vec4(
            static_cast<float>(viewportWidth),
            static_cast<float>(viewportHeight),
            1.0f / static_cast<float>(viewportWidth),
            1.0f / static_cast<float>(viewportHeight)
        );
        m_CurrentConstants.HiZMipLevels = HIZ_MIP_COUNT;
        m_CurrentConstants.IsReversedZ = m_ReversedZ ? 1 : 0;
        m_CurrentConstants.FrustumCullingEnabled = m_FrustumCullingEnabled ? 1 : 0;
        m_CurrentConstants.HiZCullingEnabled = m_HiZCullingEnabled ? 1 : 0;
    }

    void GPUOcclusionCulling::DispatchCullPass1(
        nvrhi::ICommandList* cl,
        nvrhi::IBuffer* instanceBuffer,
        uint32_t instanceCount
    ) {
        if (!cl || !instanceBuffer || instanceCount == 0 || !m_Device) return;
        std::lock_guard<std::mutex> lock(m_Mutex);

        const uint32_t clampedCount = std::min(instanceCount, m_MaxInstances);
        m_CurrentConstants.TotalItems = clampedCount;
        m_CurrentConstants.CullPhase = 0; // Pass 1 (Early)

        // Clear Pass 1 Draw Count Buffer
        static constexpr std::array<uint32_t, 16> kZeroCounts{};
        cl->writeBuffer(m_DrawCountBuffer[0].Get(), kZeroCounts.data(), kZeroCounts.size() * sizeof(uint32_t));

        // Write Cull Constant Buffer
        cl->writeBuffer(m_CullCB.Get(), &m_CurrentConstants, sizeof(m_CurrentConstants));

        if (m_CachedCullInstanceBuffer != instanceBuffer) {
            m_CullBindingSets = {};
            m_CachedCullInstanceBuffer = instanceBuffer;
        }

        auto& bindingSet = m_CullBindingSets[0][m_PrevHiZIndex];
        if (!bindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_CullCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, instanceBuffer));
            for (uint32_t m = 0; m < HIZ_MIP_COUNT; ++m) {
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1 + m, m_HiZMipTextures[m_PrevHiZIndex][m].Get()));
            }
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_IndirectDrawArgsBuffer[0].Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_VisibilityMaskBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_DrawCountBuffer[0].Get()));
            bindingSet = m_Device->createBindingSet(setDesc, m_CullBindingLayout.Get());
        }
        if (!bindingSet) return;

        nvrhi::ComputeState cState;
        cState.setPipeline(m_CullPipeline.Get());
        cState.addBindingSet(bindingSet.Get());
        cl->setComputeState(cState);
        cl->dispatch((instanceCount + 63) / 64, 1, 1);

        // UAV Barrier on indirect draw args and count buffer
        cl->setBufferState(m_IndirectDrawArgsBuffer[0].Get(), nvrhi::ResourceStates::IndirectArgument);
        cl->setBufferState(m_DrawCountBuffer[0].Get(), nvrhi::ResourceStates::IndirectArgument);
        cl->commitBarriers();
    }

    void GPUOcclusionCulling::BuildCurrentHiZ(
        nvrhi::ICommandList* cl,
        nvrhi::ITexture* depthTexture
    ) {
        if (!cl || !depthTexture || !m_Device) return;
        std::lock_guard<std::mutex> lock(m_Mutex);

        uint32_t targetChain = m_CurrentHiZIndex;

        // Pass 0: Downsample from full-resolution depthTexture into Mip 0
        {
            cl->setTextureState(depthTexture, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->setTextureState(m_HiZMipTextures[targetChain][0].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
            cl->commitBarriers();

            uint32_t srcW = depthTexture->getDesc().width;
            uint32_t srcH = depthTexture->getDesc().height;
            uint32_t dstW = m_HiZMipTextures[targetChain][0]->getDesc().width;
            uint32_t dstH = m_HiZMipTextures[targetChain][0]->getDesc().height;

            HiZGenerateConstants cbData{};
            cbData.SourceSize = glm::vec4(float(srcW), float(srcH), 1.0f / float(srcW), 1.0f / float(srcH));
            cbData.DestSize = glm::vec4(float(dstW), float(dstH), 1.0f / float(dstW), 1.0f / float(dstH));
            cbData.IsFirstMip = 1;
            cbData.MipLevel = 0;
            cbData.IsReversedZ = m_ReversedZ ? 1 : 0;
            cl->writeBuffer(m_HiZCB.Get(), &cbData, sizeof(cbData));

            if (m_CachedDepthTextures[targetChain] != depthTexture) {
                m_CachedDepthTextures[targetChain] = depthTexture;
                m_HiZMipBindingSets[targetChain][0] = nullptr;
            }

            if (!m_HiZMipBindingSets[targetChain][0]) {
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_HiZCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTexture));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_HiZMipTextures[targetChain][0].Get()));
                m_HiZMipBindingSets[targetChain][0] = m_Device->createBindingSet(setDesc, m_HiZBindingLayout.Get());
            }

            if (m_HiZMipBindingSets[targetChain][0]) {
                nvrhi::ComputeState cState;
                cState.setPipeline(m_HiZPipeline.Get());
                cState.addBindingSet(m_HiZMipBindingSets[targetChain][0].Get());
                cl->setComputeState(cState);
                cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
            }
        }

        // Passes 1..7: Downsample from Mip k-1 into Mip k
        for (uint32_t k = 1; k < HIZ_MIP_COUNT; ++k) {
            cl->setTextureState(m_HiZMipTextures[targetChain][k - 1].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
            cl->setTextureState(m_HiZMipTextures[targetChain][k].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::UnorderedAccess);
            cl->commitBarriers();

            uint32_t srcW = m_HiZMipTextures[targetChain][k - 1]->getDesc().width;
            uint32_t srcH = m_HiZMipTextures[targetChain][k - 1]->getDesc().height;
            uint32_t dstW = m_HiZMipTextures[targetChain][k]->getDesc().width;
            uint32_t dstH = m_HiZMipTextures[targetChain][k]->getDesc().height;

            HiZGenerateConstants cbData{};
            cbData.SourceSize = glm::vec4(float(srcW), float(srcH), 1.0f / float(srcW), 1.0f / float(srcH));
            cbData.DestSize = glm::vec4(float(dstW), float(dstH), 1.0f / float(dstW), 1.0f / float(dstH));
            cbData.IsFirstMip = 0;
            cbData.MipLevel = k;
            cbData.IsReversedZ = m_ReversedZ ? 1 : 0;
            cl->writeBuffer(m_HiZCB.Get(), &cbData, sizeof(cbData));

            if (!m_HiZMipBindingSets[targetChain][k]) {
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_HiZCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_HiZMipTextures[targetChain][k - 1].Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_HiZMipTextures[targetChain][k].Get()));
                m_HiZMipBindingSets[targetChain][k] = m_Device->createBindingSet(setDesc, m_HiZBindingLayout.Get());
            }

            if (m_HiZMipBindingSets[targetChain][k]) {
                nvrhi::ComputeState cState;
                cState.setPipeline(m_HiZPipeline.Get());
                cState.addBindingSet(m_HiZMipBindingSets[targetChain][k].Get());
                cl->setComputeState(cState);
                cl->dispatch((dstW + 7) / 8, (dstH + 7) / 8, 1);
            }
        }

        // Transition final mip to ShaderResource
        cl->setTextureState(m_HiZMipTextures[targetChain][HIZ_MIP_COUNT - 1].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
    }

    void GPUOcclusionCulling::DispatchCullPass2(
        nvrhi::ICommandList* cl,
        nvrhi::IBuffer* instanceBuffer,
        uint32_t instanceCount
    ) {
        if (!cl || !instanceBuffer || instanceCount == 0 || !m_Device) return;
        std::lock_guard<std::mutex> lock(m_Mutex);

        m_CurrentConstants.TotalItems = instanceCount;
        m_CurrentConstants.CullPhase = 1; // Pass 2 (Late)

        // Clear Pass 2 Draw Count Buffer
        uint32_t zeroCounts[16] = { 0 };
        cl->writeBuffer(m_DrawCountBuffer[1].Get(), zeroCounts, sizeof(zeroCounts));

        // Write Cull Constant Buffer
        cl->writeBuffer(m_CullCB.Get(), &m_CurrentConstants, sizeof(m_CurrentConstants));

        if (m_CachedCullInstanceBuffer != instanceBuffer) {
            m_CullBindingSets = {};
            m_CachedCullInstanceBuffer = instanceBuffer;
        }

        auto& bindingSet = m_CullBindingSets[1][m_CurrentHiZIndex];
        if (!bindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_CullCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, instanceBuffer));
            for (uint32_t m = 0; m < HIZ_MIP_COUNT; ++m) {
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1 + m, m_HiZMipTextures[m_CurrentHiZIndex][m].Get()));
            }
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_HiZPointSampler.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_IndirectDrawArgsBuffer[1].Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_VisibilityMaskBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_DrawCountBuffer[1].Get()));
            bindingSet = m_Device->createBindingSet(setDesc, m_CullBindingLayout.Get());
        }
        if (!bindingSet) return;

        nvrhi::ComputeState cState;
        cState.setPipeline(m_CullPipeline.Get());
        cState.addBindingSet(bindingSet.Get());
        cl->setComputeState(cState);
        cl->dispatch((instanceCount + 63) / 64, 1, 1);

        // UAV Barrier on indirect draw args and count buffer
        cl->setBufferState(m_IndirectDrawArgsBuffer[1].Get(), nvrhi::ResourceStates::IndirectArgument);
        cl->setBufferState(m_DrawCountBuffer[1].Get(), nvrhi::ResourceStates::IndirectArgument);
        cl->commitBarriers();
    }

    void GPUOcclusionCulling::EndFrame() {
        std::lock_guard<std::mutex> lock(m_Mutex);
        // Swap current and previous Hi-Z indices
        std::swap(m_CurrentHiZIndex, m_PrevHiZIndex);
    }

} // namespace Engivix
