#include "Engivix/Renderer/NVRHI/TemporalSuperResolution.h"
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Core/Log.h"
#include "EmbeddedShaders.h"
#include <cmath>
#include <algorithm>

namespace Engivix {

    TemporalSuperResolution::TemporalSuperResolution() {
        m_Desc = TSRDesc{};
    }

    TemporalSuperResolution::~TemporalSuperResolution() {
        Shutdown();
    }

    float TemporalSuperResolution::Halton(uint32_t index, uint32_t base) {
        float f = 1.0f;
        float r = 0.0f;
        while (index > 0) {
            f /= static_cast<float>(base);
            r += f * static_cast<float>(index % base);
            index /= base;
        }
        return r;
    }

    glm::vec2 TemporalSuperResolution::GetJitterUV(uint32_t frameIndex) const {
        uint32_t phases = std::max(2u, m_Desc.JitterPhaseCount);
        uint32_t phase = (frameIndex % phases) + 1;
        float jx = Halton(phase, 2) - 0.5f;
        float jy = Halton(phase, 3) - 0.5f;

        float rw = static_cast<float>(std::max(1u, m_Desc.RenderResolution.x));
        float rh = static_cast<float>(std::max(1u, m_Desc.RenderResolution.y));
        return glm::vec2(jx / rw, jy / rh);
    }

    glm::vec2 TemporalSuperResolution::GetJitterNDC(uint32_t frameIndex) const {
        return GetJitterUV(frameIndex) * 2.0f;
    }

    void TemporalSuperResolution::UpdateStatsAndConstants() {
        m_Desc.DisplayResolution.x = std::max(16u, m_Desc.DisplayResolution.x);
        m_Desc.DisplayResolution.y = std::max(16u, m_Desc.DisplayResolution.y);
        m_Desc.RenderResolution.x = std::max(16u, m_Desc.RenderResolution.x);
        m_Desc.RenderResolution.y = std::max(16u, m_Desc.RenderResolution.y);

        float renderPixels = static_cast<float>(m_Desc.RenderResolution.x) * static_cast<float>(m_Desc.RenderResolution.y);
        float displayPixels = static_cast<float>(m_Desc.DisplayResolution.x) * static_cast<float>(m_Desc.DisplayResolution.y);

        float scaleRatio = static_cast<float>(m_Desc.DisplayResolution.x) / static_cast<float>(m_Desc.RenderResolution.x);

        m_Stats.RenderResolution = m_Desc.RenderResolution;
        m_Stats.DisplayResolution = m_Desc.DisplayResolution;
        m_Stats.ResolutionScaleRatio = scaleRatio;
        m_Stats.FPSGainEstimatePercentage = std::max(0.0f, (1.0f - (renderPixels / displayPixels)) * 100.0f);

        // 2 x Display Texture @ RGBA16_FLOAT (8 bytes/texel) + CB
        size_t displayTexBytes = static_cast<size_t>(m_Desc.DisplayResolution.x) * m_Desc.DisplayResolution.y * 8;
        m_Stats.VRAMUsageBytes = 2 * displayTexBytes + sizeof(TSRConstantBufferData);
        m_Stats.CurrentFrameIndex = m_FrameCounter;

        // Fill CB Data
        m_CBData.RenderResolution = glm::vec4(
            static_cast<float>(m_Desc.RenderResolution.x),
            static_cast<float>(m_Desc.RenderResolution.y),
            1.0f / static_cast<float>(m_Desc.RenderResolution.x),
            1.0f / static_cast<float>(m_Desc.RenderResolution.y)
        );
        m_CBData.DisplayResolution = glm::vec4(
            static_cast<float>(m_Desc.DisplayResolution.x),
            static_cast<float>(m_Desc.DisplayResolution.y),
            1.0f / static_cast<float>(m_Desc.DisplayResolution.x),
            1.0f / static_cast<float>(m_Desc.DisplayResolution.y)
        );
        m_CBData.CameraJitter = glm::vec4(m_CurrentJitterUV.x, m_CurrentJitterUV.y, m_PrevJitterUV.x, m_PrevJitterUV.y);
        m_CBData.TSRScaleParams = glm::vec4(
            scaleRatio,
            m_Desc.FeedbackFactor,
            m_Desc.VarianceGamma,
            m_Desc.SharpenStrength
        );
        m_CBData.TSRParams = glm::vec4(
            m_ResetHistory ? 1.0f : 0.0f,
            static_cast<float>(m_FrameCounter),
            1.0f,
            0.0f
        );
    }

    bool TemporalSuperResolution::Init(nvrhi::IDevice* device, const TSRDesc& desc) {
        if (m_Initialized) {
            Shutdown();
        }

        m_Device = device;
        m_Desc = desc;

        // Resolve Quality Mode
        if (m_Desc.QualityMode != TSRQualityMode::Custom) {
            float scale = 1.0f;
            switch (m_Desc.QualityMode) {
                case TSRQualityMode::Native:           scale = 1.0f; break;
                case TSRQualityMode::Quality:          scale = 1.5f; break;
                case TSRQualityMode::Balanced:         scale = 1.7f; break;
                case TSRQualityMode::Performance:      scale = 2.0f; break;
                case TSRQualityMode::UltraPerformance: scale = 3.0f; break;
                default:                               scale = 2.0f; break;
            }
            m_Desc.RenderResolution = glm::uvec2(
                static_cast<uint32_t>(std::round(static_cast<float>(m_Desc.DisplayResolution.x) / scale)),
                static_cast<uint32_t>(std::round(static_cast<float>(m_Desc.DisplayResolution.y) / scale))
            );
        }

        m_ActiveHistoryIndex = 0;
        m_FrameCounter = 0;
        m_ResetHistory = true;
        m_CurrentJitterUV = GetJitterUV(0);
        m_PrevJitterUV = m_CurrentJitterUV;

        UpdateStatsAndConstants();

        if (m_Device) {
            if (!CreateResources()) {
                ENG_CORE_ERROR("[TSR] Failed to create GPU resources!");
                Shutdown();
                return false;
            }

            if (!CreatePipelines()) {
                ENG_CORE_ERROR("[TSR] Failed to create compute pipeline!");
                Shutdown();
                return false;
            }
        }

        m_Initialized = true;
        ENG_CORE_INFO("[TSR] Initialized successfully. Render: {}x{}, Display: {}x{} (Scale: {:.2f}x, Est. Pixel Reduction: {:.1f}%%, VRAM: {:.2f} MB)",
            m_Desc.RenderResolution.x, m_Desc.RenderResolution.y,
            m_Desc.DisplayResolution.x, m_Desc.DisplayResolution.y,
            m_Stats.ResolutionScaleRatio, m_Stats.FPSGainEstimatePercentage,
            static_cast<double>(m_Stats.VRAMUsageBytes) / (1024.0 * 1024.0));

        return true;
    }

    void TemporalSuperResolution::Shutdown() {
        for (uint32_t i = 0; i < 2; ++i) {
            m_HistoryTextures[i] = nullptr;
            m_BindingSets[i] = nullptr;
        }

        m_ConstantBuffer = nullptr;
        m_PointSampler = nullptr;
        m_LinearSampler = nullptr;
        m_ComputePipeline = nullptr;
        m_BindingLayout = nullptr;
        m_TSRShader = nullptr;

        m_CachedInputColor = nullptr;
        m_CachedInputDepth = nullptr;
        m_CachedInputVelocity = nullptr;

        m_Initialized = false;
        m_Device = nullptr;
        m_ActiveHistoryIndex = 0;
        m_FrameCounter = 0;
    }

    bool TemporalSuperResolution::CreateResources() {
        if (!m_Device) return false;

        // Double-buffered display-res textures
        for (uint32_t i = 0; i < 2; ++i) {
            nvrhi::TextureDesc desc;
            desc.width = m_Desc.DisplayResolution.x;
            desc.height = m_Desc.DisplayResolution.y;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isShaderResource = true;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "TSR_HistoryTexture_" + std::to_string(i);

            m_HistoryTextures[i] = m_Device->createTexture(desc);
            if (!m_HistoryTextures[i]) return false;
        }

        // Constant Buffer
        nvrhi::BufferDesc cbDesc;
        cbDesc.byteSize = sizeof(TSRConstantBufferData);
        cbDesc.isConstantBuffer = true;
        cbDesc.isVolatile = true;
        cbDesc.debugName = "TSR_ConstantBuffer";

        m_ConstantBuffer = m_Device->createBuffer(cbDesc);
        if (!m_ConstantBuffer) return false;

        // Samplers
        nvrhi::SamplerDesc ptDesc;
        ptDesc.setAllFilters(false);
        ptDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_PointSampler = m_Device->createSampler(ptDesc);
        if (!m_PointSampler) return false;

        nvrhi::SamplerDesc linDesc;
        linDesc.setAllFilters(true);
        linDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_LinearSampler = m_Device->createSampler(linDesc);
        if (!m_LinearSampler) return false;

        return true;
    }

    bool TemporalSuperResolution::CreatePipelines() {
        if (!m_Device) return false;

        NVRHIBackend backend = NVRHIBackend::D3D12;
        if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D11) backend = NVRHIBackend::D3D11;
        else if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) backend = NVRHIBackend::Vulkan;

        if (!m_TSRShader) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::TSR);
            opt.entryPoint = "main";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "TSR_CS";
            m_TSRShader = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_TSRShader) return false;

        if (!m_BindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0: TSRCB
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));            // t0: g_InputColor
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));            // t1: g_InputDepth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));            // t2: g_InputVelocity
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));            // t3: g_HistoryColor
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // s0: PointSampler
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));                // s1: LinearSampler
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));            // u0: g_OutputColor

            m_BindingLayout = m_Device->createBindingLayout(layoutDesc);
        }
        if (!m_BindingLayout) return false;

        if (!m_ComputePipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_TSRShader.Get());
            cpDesc.addBindingLayout(m_BindingLayout.Get());
            m_ComputePipeline = m_Device->createComputePipeline(cpDesc);
        }

        return m_ComputePipeline != nullptr;
    }

    void TemporalSuperResolution::Update(float deltaTime) {
        m_PrevJitterUV = m_CurrentJitterUV;
        m_FrameCounter++;
        m_CurrentJitterUV = GetJitterUV(m_FrameCounter);
        UpdateStatsAndConstants();
    }

    void TemporalSuperResolution::SetResolutions(uint32_t displayW, uint32_t displayH, TSRQualityMode mode) {
        TSRDesc newDesc = m_Desc;
        newDesc.DisplayResolution = glm::uvec2(displayW, displayH);
        newDesc.QualityMode = mode;
        Init(m_Device, newDesc);
    }

    void TemporalSuperResolution::SetCustomRenderResolution(uint32_t renderW, uint32_t renderH) {
        TSRDesc newDesc = m_Desc;
        newDesc.RenderResolution = glm::uvec2(renderW, renderH);
        newDesc.QualityMode = TSRQualityMode::Custom;
        Init(m_Device, newDesc);
    }

    void TemporalSuperResolution::Dispatch(
        nvrhi::ICommandList* cl,
        nvrhi::ITexture* inputColor,
        nvrhi::ITexture* inputDepth,
        nvrhi::ITexture* inputVelocity,
        const glm::mat4& currentInvViewProj,
        const glm::mat4& prevViewProj
    ) {
        if (!cl || !m_Initialized || !m_ComputePipeline || !inputColor) return;

        m_CBData.CurrentInvViewProj = currentInvViewProj;
        m_CBData.PrevViewProj = prevViewProj;
        m_CBData.CameraJitter = glm::vec4(m_CurrentJitterUV.x, m_CurrentJitterUV.y, m_PrevJitterUV.x, m_PrevJitterUV.y);
        m_CBData.TSRParams.x = m_ResetHistory ? 1.0f : 0.0f;
        m_CBData.TSRParams.y = static_cast<float>(m_FrameCounter);

        cl->writeBuffer(m_ConstantBuffer.Get(), &m_CBData, sizeof(m_CBData));

        uint32_t currIdx = m_ActiveHistoryIndex;
        uint32_t prevIdx = 1 - currIdx;

        // Check if binding sets need creation or update
        if (!m_BindingSets[currIdx] ||
            m_CachedInputColor != inputColor ||
            m_CachedInputDepth != inputDepth ||
            m_CachedInputVelocity != inputVelocity) {

            m_CachedInputColor = inputColor;
            m_CachedInputDepth = inputDepth;
            m_CachedInputVelocity = inputVelocity;

            for (uint32_t h = 0; h < 2; ++h) {
                uint32_t histSourceIdx = 1 - h;
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ConstantBuffer.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inputColor));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, inputDepth));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, inputVelocity));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_HistoryTextures[histSourceIdx].Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_PointSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_LinearSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_HistoryTextures[h].Get()));

                m_BindingSets[h] = m_Device->createBindingSet(setDesc, m_BindingLayout.Get());
            }
        }

        nvrhi::ComputeState cState;
        cState.setPipeline(m_ComputePipeline.Get());
        cState.addBindingSet(m_BindingSets[currIdx].Get());
        cl->setComputeState(cState);

        uint32_t dispatchX = (m_Desc.DisplayResolution.x + 7) / 8;
        uint32_t dispatchY = (m_Desc.DisplayResolution.y + 7) / 8;
        cl->dispatch(dispatchX, dispatchY, 1);

        cl->setTextureState(m_HistoryTextures[currIdx].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();

        m_ResetHistory = false;
    }

    void TemporalSuperResolution::EndFrame() {
        m_ActiveHistoryIndex = 1 - m_ActiveHistoryIndex;
    }

    RGTextureHandle TemporalSuperResolution::RegisterPasses(
        NVRHIRenderGraph& graph,
        RGTextureHandle inputColor,
        RGTextureHandle inputDepth,
        RGTextureHandle inputVelocity
    ) {
        if (!m_Initialized) return RG_INVALID_TEXTURE;

        uint32_t currIdx = m_ActiveHistoryIndex;
        uint32_t prevIdx = 1 - currIdx;

        RGTextureHandle historySource = graph.ImportTexture(
            "TSR_HistorySource",
            m_HistoryTextures[prevIdx].Get(),
            nvrhi::ResourceStates::ShaderResource
        );

        RGTextureHandle historyOutput = graph.ImportTexture(
            "TSR_HistoryOutput",
            m_HistoryTextures[currIdx].Get(),
            nvrhi::ResourceStates::ShaderResource
        );

        graph.AddPass("TSR_TemporalResolve",
            [=](RGPassBuilder& builder) {
                builder.SetQueue(nvrhi::CommandQueue::Graphics);
                builder.SetHasSideEffects(true);
                builder.Read(inputColor, nvrhi::ResourceStates::ShaderResource);
                builder.Read(inputDepth, nvrhi::ResourceStates::ShaderResource);
                builder.Read(inputVelocity, nvrhi::ResourceStates::ShaderResource);
                builder.Read(historySource, nvrhi::ResourceStates::ShaderResource);
                builder.Write(historyOutput, nvrhi::ResourceStates::UnorderedAccess);
            },
            [this, inputColor, inputDepth, inputVelocity](RGPassContext& ctx) {
                nvrhi::ITexture* colorTex = ctx.GetTexture(inputColor);
                nvrhi::ITexture* depthTex = ctx.GetTexture(inputDepth);
                nvrhi::ITexture* velTex = ctx.GetTexture(inputVelocity);

                Dispatch(
                    ctx.commandList,
                    colorTex,
                    depthTex,
                    velTex,
                    m_CBData.CurrentInvViewProj,
                    m_CBData.PrevViewProj
                );
            }
        );

        return historyOutput;
    }

} // namespace Engivix