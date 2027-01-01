#include "Engivix/Renderer/NVRHI/DDGIVolume.h"
#include "Engivix/Renderer/NVRHI/NVRHIRenderGraph.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Core/Log.h"
#include "EmbeddedShaders.h"
#include <cmath>
#include <algorithm>

namespace Engivix {

    DDGIVolume::DDGIVolume() {
        m_Desc = DDGIVolumeDesc{};
    }

    DDGIVolume::~DDGIVolume() {
        Shutdown();
    }

    bool DDGIVolume::Init(nvrhi::IDevice* device, const DDGIVolumeDesc& desc) {
        if (m_Initialized) {
            Shutdown();
        }

        m_Device = device;
        m_Desc = desc;

        // Ensure minimum valid probe counts
        m_Desc.ProbeCount.x = std::max(2u, m_Desc.ProbeCount.x);
        m_Desc.ProbeCount.y = std::max(2u, m_Desc.ProbeCount.y);
        m_Desc.ProbeCount.z = std::max(2u, m_Desc.ProbeCount.z);
        m_Desc.RaysPerProbe = std::max(16u, m_Desc.RaysPerProbe);

        uint32_t totalProbes = m_Desc.ProbeCount.x * m_Desc.ProbeCount.y * m_Desc.ProbeCount.z;

        // Calculate 2D atlas probe packing layout
        uint32_t probesPerRow = 64;
        uint32_t probesPerCol = 32;
        if (totalProbes != 2048) {
            probesPerRow = static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<float>(totalProbes))));
            probesPerRow = std::max(1u, probesPerRow);
            probesPerCol = (totalProbes + probesPerRow - 1) / probesPerRow;
        }

        uint32_t irrWidth = probesPerRow * IRRADIANCE_PROBE_SIZE;
        uint32_t irrHeight = probesPerCol * IRRADIANCE_PROBE_SIZE;
        uint32_t depthWidth = probesPerRow * DEPTH_PROBE_SIZE;
        uint32_t depthHeight = probesPerCol * DEPTH_PROBE_SIZE;

        // Populate Constant Buffer Data
        m_CBData.GridOrigin = glm::vec4(m_Desc.Origin, m_Desc.MaxRayDistance);
        m_CBData.GridSpacing = glm::vec4(m_Desc.ProbeSpacing, m_Desc.EnergyPreservation);
        m_CBData.ProbeCount = glm::uvec4(m_Desc.ProbeCount.x, m_Desc.ProbeCount.y, m_Desc.ProbeCount.z, totalProbes);
        m_CBData.ProbeParams = glm::vec4(m_Desc.Hysteresis, m_Desc.NormalBias, m_Desc.ViewBias, m_Desc.IndirectIntensity);
        m_CBData.TextureDimensions = glm::uvec4(irrWidth, irrHeight, depthWidth, depthHeight);
        m_CBData.RayParams = glm::uvec4(m_Desc.RaysPerProbe, IRRADIANCE_PROBE_SIZE, DEPTH_PROBE_SIZE, 0);
        m_CBData.RandomRotation = glm::vec4(0.0f, 0.0f, static_cast<float>(probesPerRow), static_cast<float>(probesPerCol));

        // Default Scene Lighting
        m_LightingData.SunDirection = glm::vec4(0.0f, -1.0f, 0.0f, 1.0f);
        m_LightingData.SunColor = glm::vec4(1.0f, 0.95f, 0.85f, 1.0f);
        m_LightingData.SkyColor = glm::vec4(0.2f, 0.4f, 0.8f, 1.0f);
        m_LightingData.GroundColor = glm::vec4(0.15f, 0.12f, 0.10f, 0.2f);

        // Update Stats
        m_Stats.TotalProbes = totalProbes;
        m_Stats.RaysPerProbe = m_Desc.RaysPerProbe;
        m_Stats.TotalRays = totalProbes * m_Desc.RaysPerProbe;
        m_Stats.IrradianceAtlasRes = glm::uvec2(irrWidth, irrHeight);
        m_Stats.DepthAtlasRes = glm::uvec2(depthWidth, depthHeight);

        // Calculate VRAM footprint
        size_t irradianceAtlasBytes = static_cast<size_t>(irrWidth) * irrHeight * 8; // RGBA16_FLOAT = 8 bytes
        size_t depthAtlasBytes = static_cast<size_t>(depthWidth) * depthHeight * 4;       // RG16_FLOAT = 4 bytes
        size_t rayBufferBytes = static_cast<size_t>(m_Stats.TotalRays) * sizeof(glm::vec4);
        m_Stats.VRAMUsageBytes = 2 * irradianceAtlasBytes + 2 * depthAtlasBytes + rayBufferBytes + sizeof(DDGIConstantBufferData) + sizeof(DDGISceneLightingData);
        m_Stats.CurrentFrameIndex = 0;

        m_ActiveIndex = 0;
        m_FrameCounter = 0;

        // If physical device is present, create GPU resources and pipelines
        if (m_Device) {
            if (!CreateResources()) {
                ENG_CORE_ERROR("[DDGIVolume] Failed to create GPU resources!");
                Shutdown();
                return false;
            }

            if (!CreatePipelines()) {
                ENG_CORE_ERROR("[DDGIVolume] Failed to create compute pipelines!");
                Shutdown();
                return false;
            }
        }

        m_Initialized = true;
        ENG_CORE_INFO("[DDGIVolume] Initialized successfully. Grid: {}x{}x{} ({} probes), Rays/Probe: {}, Atlases: Irradiance {}x{}, Depth {}x{}, VRAM: {:.2f} MB",
            m_Desc.ProbeCount.x, m_Desc.ProbeCount.y, m_Desc.ProbeCount.z, totalProbes,
            m_Desc.RaysPerProbe, irrWidth, irrHeight, depthWidth, depthHeight,
            static_cast<double>(m_Stats.VRAMUsageBytes) / (1024.0 * 1024.0));

        return true;
    }

    void DDGIVolume::Shutdown() {
        for (uint32_t i = 0; i < 2; ++i) {
            m_IrradianceTextures[i] = nullptr;
            m_DepthTextures[i] = nullptr;
            m_RayTraceBindingSet[i] = nullptr;
            m_UpdateIrradianceBindingSet[i] = nullptr;
            m_UpdateDepthBindingSet[i] = nullptr;
            m_UpdateBordersBindingSet[i] = nullptr;
        }

        m_RayDataBuffer = nullptr;
        m_ConstantBuffer = nullptr;
        m_SceneLightingCB = nullptr;
        m_LinearClampSampler = nullptr;
        m_PointClampSampler = nullptr;

        m_RayTracePipeline = nullptr;
        m_RayTraceShader = nullptr;
        m_RayTraceBindingLayout = nullptr;
        m_TLAS = nullptr;

        m_UpdateIrradiancePipeline = nullptr;
        m_UpdateIrradianceShader = nullptr;
        m_UpdateDepthPipeline = nullptr;
        m_UpdateDepthShader = nullptr;
        m_UpdateBordersPipeline = nullptr;
        m_UpdateBordersShader = nullptr;
        m_UpdateBindingLayout = nullptr;

        m_Initialized = false;
        m_Device = nullptr;
        m_ActiveIndex = 0;
        m_FrameCounter = 0;
    }

    bool DDGIVolume::CreateResources() {
        if (!m_Device) return false;

        // 1. Double-buffered Irradiance Textures (RGBA16_FLOAT)
        for (uint32_t i = 0; i < 2; ++i) {
            nvrhi::TextureDesc tDesc;
            tDesc.width = m_Stats.IrradianceAtlasRes.x;
            tDesc.height = m_Stats.IrradianceAtlasRes.y;
            tDesc.format = nvrhi::Format::RGBA16_FLOAT;
            tDesc.dimension = nvrhi::TextureDimension::Texture2D;
            tDesc.isShaderResource = true;
            tDesc.isUAV = true;
            tDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            tDesc.keepInitialState = true;
            tDesc.debugName = "DDGI_IrradianceAtlas_" + std::to_string(i);

            m_IrradianceTextures[i] = m_Device->createTexture(tDesc);
            if (!m_IrradianceTextures[i]) return false;
        }

        // 2. Double-buffered Depth Textures (RG16_FLOAT)
        for (uint32_t i = 0; i < 2; ++i) {
            nvrhi::TextureDesc tDesc;
            tDesc.width = m_Stats.DepthAtlasRes.x;
            tDesc.height = m_Stats.DepthAtlasRes.y;
            tDesc.format = nvrhi::Format::RG16_FLOAT;
            tDesc.dimension = nvrhi::TextureDimension::Texture2D;
            tDesc.isShaderResource = true;
            tDesc.isUAV = true;
            tDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            tDesc.keepInitialState = true;
            tDesc.debugName = "DDGI_DepthAtlas_" + std::to_string(i);

            m_DepthTextures[i] = m_Device->createTexture(tDesc);
            if (!m_DepthTextures[i]) return false;
        }

        // 3. Transient Ray Data Buffer
        nvrhi::BufferDesc rayBufDesc;
        rayBufDesc.byteSize = static_cast<uint64_t>(m_Stats.TotalRays) * sizeof(glm::vec4);
        rayBufDesc.structStride = sizeof(glm::vec4);
        rayBufDesc.canHaveUAVs = true;
        rayBufDesc.initialState = nvrhi::ResourceStates::Common;
        rayBufDesc.keepInitialState = true;
        rayBufDesc.debugName = "DDGI_RayDataBuffer";

        m_RayDataBuffer = m_Device->createBuffer(rayBufDesc);
        if (!m_RayDataBuffer) return false;

        // 4. Constant Buffers
        nvrhi::BufferDesc cbDesc;
        cbDesc.byteSize = sizeof(DDGIConstantBufferData);
        cbDesc.isConstantBuffer = true;
        cbDesc.isVolatile = true;
        cbDesc.maxVersions = 64;
        cbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
        cbDesc.keepInitialState = true;
        cbDesc.debugName = "DDGI_ConstantBuffer";

        m_ConstantBuffer = m_Device->createBuffer(cbDesc);
        if (!m_ConstantBuffer) return false;

        nvrhi::BufferDesc lightCbDesc;
        lightCbDesc.byteSize = sizeof(DDGISceneLightingData);
        lightCbDesc.isConstantBuffer = true;
        lightCbDesc.isVolatile = true;
        lightCbDesc.maxVersions = 64;
        lightCbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
        lightCbDesc.keepInitialState = true;
        lightCbDesc.debugName = "DDGI_SceneLightingCB";

        m_SceneLightingCB = m_Device->createBuffer(lightCbDesc);
        if (!m_SceneLightingCB) return false;

        // 5. Samplers
        nvrhi::SamplerDesc linDesc;
        linDesc.setAllFilters(true);
        linDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_LinearClampSampler = m_Device->createSampler(linDesc);
        if (!m_LinearClampSampler) return false;

        nvrhi::SamplerDesc ptDesc;
        ptDesc.setAllFilters(false);
        ptDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_PointClampSampler = m_Device->createSampler(ptDesc);
        if (!m_PointClampSampler) return false;

        return true;
    }

    bool DDGIVolume::CreatePipelines() {
        if (!m_Device) return false;

        NVRHIBackend backend = NVRHIBackend::D3D12;
        if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::D3D11) backend = NVRHIBackend::D3D11;
        else if (m_Device->getGraphicsAPI() == nvrhi::GraphicsAPI::VULKAN) backend = NVRHIBackend::Vulkan;

        // 1. Ray Trace Pipeline
        if (!m_RayTraceShader) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::DDGIRayTrace);
            opt.entryPoint = "main";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "DDGIRayTraceCS";
            m_RayTraceShader = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_RayTraceShader) return false;

        if (!m_RayTraceBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0: DDGIConstantsCB
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1)); // b1: DDGISceneLightingCB
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));            // t0: g_IrradianceHistory
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));            // t1: g_DepthHistory
            layoutDesc.addItem(nvrhi::BindingLayoutItem::RayTracingAccelStruct(2));  // t2: g_SceneTLAS
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));                // s0: g_LinearSampler
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));   // u0: g_RayDataOutput

            m_RayTraceBindingLayout = m_Device->createBindingLayout(layoutDesc);
        }
        if (!m_RayTraceBindingLayout) return false;

        if (!m_RayTracePipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_RayTraceShader.Get());
            cpDesc.addBindingLayout(m_RayTraceBindingLayout.Get());
            m_RayTracePipeline = m_Device->createComputePipeline(cpDesc);
        }
        if (!m_RayTracePipeline) return false;

        // 2. Update Layout & Pipelines
        if (!m_UpdateIrradianceShader) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::DDGIUpdate);
            opt.entryPoint = "UpdateIrradianceCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "UpdateIrradianceCS";
            m_UpdateIrradianceShader = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_UpdateIrradianceShader) return false;

        if (!m_UpdateDepthShader) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::DDGIUpdate);
            opt.entryPoint = "UpdateDepthCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "UpdateDepthCS";
            m_UpdateDepthShader = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_UpdateDepthShader) return false;

        if (!m_UpdateBordersShader) {
            ShaderCompileOptions opt;
            opt.source = std::string(EmbeddedShaders::DDGIUpdate);
            opt.entryPoint = "UpdateBordersCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "UpdateBordersCS";
            m_UpdateBordersShader = NVRHIPipelineCache::Get().GetOrCreateShader(m_Device, opt);
        }
        if (!m_UpdateBordersShader) return false;

        if (!m_UpdateBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // b0: DDGIConstantsCB
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));   // t0: g_RayDataInput
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));            // t1: g_IrradianceHistory
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));            // t2: g_DepthHistory
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));            // u0: g_IrradianceOutput
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(1));            // u1: g_DepthOutput

            m_UpdateBindingLayout = m_Device->createBindingLayout(layoutDesc);
        }
        if (!m_UpdateBindingLayout) return false;

        if (!m_UpdateIrradiancePipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_UpdateIrradianceShader.Get());
            cpDesc.addBindingLayout(m_UpdateBindingLayout.Get());
            m_UpdateIrradiancePipeline = m_Device->createComputePipeline(cpDesc);
        }
        if (!m_UpdateIrradiancePipeline) return false;

        if (!m_UpdateDepthPipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_UpdateDepthShader.Get());
            cpDesc.addBindingLayout(m_UpdateBindingLayout.Get());
            m_UpdateDepthPipeline = m_Device->createComputePipeline(cpDesc);
        }
        if (!m_UpdateDepthPipeline) return false;

        if (!m_UpdateBordersPipeline) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_UpdateBordersShader.Get());
            cpDesc.addBindingLayout(m_UpdateBindingLayout.Get());
            m_UpdateBordersPipeline = m_Device->createComputePipeline(cpDesc);
        }
        if (!m_UpdateBordersPipeline) return false;

        // 3. Create Binding Sets for both buffer indices (Ping-Pong)
        for (uint32_t h = 0; h < 2; ++h) {
            uint32_t histIdx = 1 - h;

            // Update Binding Set (Shared for Irradiance, Depth, and Border passes)
            nvrhi::BindingSetDesc updateSetDesc;
            updateSetDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ConstantBuffer.Get()));
            updateSetDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_RayDataBuffer.Get()));
            updateSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_IrradianceTextures[histIdx].Get()));
            updateSetDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_DepthTextures[histIdx].Get()));
            updateSetDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_IrradianceTextures[h].Get()));
            updateSetDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(1, m_DepthTextures[h].Get()));

            m_UpdateIrradianceBindingSet[h] = m_Device->createBindingSet(updateSetDesc, m_UpdateBindingLayout.Get());
            if (!m_UpdateIrradianceBindingSet[h]) return false;

            m_UpdateDepthBindingSet[h] = m_UpdateIrradianceBindingSet[h];
            m_UpdateBordersBindingSet[h] = m_UpdateIrradianceBindingSet[h];
        }

        return true;
    }

    bool DDGIVolume::CreateRayTraceBindingSets() {
        if (!m_Initialized || !m_TLAS || !m_RayTraceBindingLayout) return false;

        for (uint32_t h = 0; h < 2; ++h) {
            const uint32_t histIdx = 1 - h;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_ConstantBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_SceneLightingCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_IrradianceTextures[histIdx].Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_DepthTextures[histIdx].Get()));
            setDesc.addItem(nvrhi::BindingSetItem::RayTracingAccelStruct(2, m_TLAS));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_LinearClampSampler.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_RayDataBuffer.Get()));

            m_RayTraceBindingSet[h] = m_Device->createBindingSet(setDesc, m_RayTraceBindingLayout.Get());
            if (!m_RayTraceBindingSet[h]) return false;
        }
        return true;
    }

    bool DDGIVolume::SetTLAS(nvrhi::rt::IAccelStruct* tlas) {
        if (!tlas || !m_Initialized) return false;
        if (m_TLAS != tlas) {
            m_TLAS = tlas;
            m_RayTraceBindingSet[0] = nullptr;
            m_RayTraceBindingSet[1] = nullptr;
        }
        if (!m_RayTraceBindingSet[0] || !m_RayTraceBindingSet[1]) {
            return CreateRayTraceBindingSets();
        }
        return true;
    }

    void DDGIVolume::Update(const glm::vec3& centerPosition, float deltaTime) {
        // Grid snapping to probe spacing to prevent high-frequency flickering
        glm::vec3 halfExtents = glm::vec3(m_Desc.ProbeCount) * m_Desc.ProbeSpacing * 0.5f;
        glm::vec3 minPos = centerPosition - halfExtents;

        minPos.x = std::floor(minPos.x / m_Desc.ProbeSpacing.x) * m_Desc.ProbeSpacing.x;
        minPos.y = std::floor(minPos.y / m_Desc.ProbeSpacing.y) * m_Desc.ProbeSpacing.y;
        minPos.z = std::floor(minPos.z / m_Desc.ProbeSpacing.z) * m_Desc.ProbeSpacing.z;
        m_CBData.GridOrigin = glm::vec4(minPos, m_Desc.MaxRayDistance);

        // Advance frame counter and random rotation
        m_FrameCounter++;
        float phi = static_cast<float>(m_FrameCounter) * 0.618033988749895f;
        float theta = static_cast<float>(m_FrameCounter) * 0.381966011250105f;
        m_CBData.RandomRotation.x = phi;
        m_CBData.RandomRotation.y = theta;
        m_CBData.RayParams.w = m_FrameCounter;
        m_Stats.CurrentFrameIndex = m_FrameCounter;
    }

    void DDGIVolume::SetLighting(
        const glm::vec3& sunDir,
        const glm::vec3& sunColor,
        float sunIntensity,
        const glm::vec3& skyColor
    ) {
        glm::vec3 normSun = glm::length(sunDir) > 1e-4f ? glm::normalize(sunDir) : glm::vec3(0.0f, -1.0f, 0.0f);
        m_LightingData.SunDirection = glm::vec4(normSun, sunIntensity);
        m_LightingData.SunColor = glm::vec4(sunColor, 1.0f);
        m_LightingData.SkyColor = glm::vec4(skyColor, 1.0f);
    }

    void DDGIVolume::DispatchRays(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized || !m_RayTracePipeline || !m_TLAS || !m_RayTraceBindingSet[m_ActiveIndex]) return;

        cl->writeBuffer(m_ConstantBuffer.Get(), &m_CBData, sizeof(m_CBData));
        cl->writeBuffer(m_SceneLightingCB.Get(), &m_LightingData, sizeof(m_LightingData));

        nvrhi::ComputeState state;
        state.setPipeline(m_RayTracePipeline.Get());
        state.addBindingSet(m_RayTraceBindingSet[m_ActiveIndex].Get());
        cl->setComputeState(state);

        uint32_t groupX = (m_Desc.RaysPerProbe + 63) / 64;
        cl->dispatch(groupX, m_Stats.TotalProbes, 1);

        cl->setBufferState(m_RayDataBuffer.Get(), nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
    }

    void DDGIVolume::DispatchIrradiance(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized || !m_UpdateIrradiancePipeline) return;

        nvrhi::ComputeState state;
        state.setPipeline(m_UpdateIrradiancePipeline.Get());
        state.addBindingSet(m_UpdateIrradianceBindingSet[m_ActiveIndex].Get());
        cl->setComputeState(state);

        uint32_t probesPerRow = static_cast<uint32_t>(m_CBData.RandomRotation.z);
        uint32_t probesPerCol = static_cast<uint32_t>(m_CBData.RandomRotation.w);
        cl->dispatch(probesPerRow, probesPerCol, 1);
    }

    void DDGIVolume::DispatchDepth(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized || !m_UpdateDepthPipeline) return;

        nvrhi::ComputeState state;
        state.setPipeline(m_UpdateDepthPipeline.Get());
        state.addBindingSet(m_UpdateDepthBindingSet[m_ActiveIndex].Get());
        cl->setComputeState(state);

        uint32_t probesPerRow = static_cast<uint32_t>(m_CBData.RandomRotation.z);
        uint32_t probesPerCol = static_cast<uint32_t>(m_CBData.RandomRotation.w);
        cl->dispatch(probesPerRow, probesPerCol, 1);
    }

    void DDGIVolume::DispatchBorders(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized || !m_UpdateBordersPipeline) return;

        nvrhi::ComputeState state;
        state.setPipeline(m_UpdateBordersPipeline.Get());
        state.addBindingSet(m_UpdateBordersBindingSet[m_ActiveIndex].Get());
        cl->setComputeState(state);

        cl->dispatch(1, 1, m_Stats.TotalProbes);

        cl->setTextureState(m_IrradianceTextures[m_ActiveIndex].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(m_DepthTextures[m_ActiveIndex].Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
    }

    void DDGIVolume::ExecuteAll(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized) return;

        DispatchRays(cl);
        DispatchIrradiance(cl);
        DispatchDepth(cl);
        DispatchBorders(cl);
    }

    void DDGIVolume::EndFrame() {
        m_ActiveIndex = 1 - m_ActiveIndex;
    }

    void DDGIVolume::RegisterPasses(NVRHIRenderGraph& graph) {
        if (!m_Initialized) return;

        uint32_t activeIdx = m_ActiveIndex;
        uint32_t histIdx = 1 - activeIdx;

        // Import persistent DDGI resources into RenderGraph
        RGTextureHandle activeIrr = graph.ImportTexture("DDGI_ActiveIrradiance", m_IrradianceTextures[activeIdx].Get(), nvrhi::ResourceStates::ShaderResource);
        RGTextureHandle histIrr = graph.ImportTexture("DDGI_HistIrradiance", m_IrradianceTextures[histIdx].Get(), nvrhi::ResourceStates::ShaderResource);
        RGTextureHandle activeDepth = graph.ImportTexture("DDGI_ActiveDepth", m_DepthTextures[activeIdx].Get(), nvrhi::ResourceStates::ShaderResource);
        RGTextureHandle histDepth = graph.ImportTexture("DDGI_HistDepth", m_DepthTextures[histIdx].Get(), nvrhi::ResourceStates::ShaderResource);
        RGBufferHandle rayData = graph.ImportBuffer("DDGI_RayData", m_RayDataBuffer.Get(), nvrhi::ResourceStates::Common);

        // Pass 1: DDGI_RayTrace
        graph.AddPass("DDGI_RayTrace",
            [=](RGPassBuilder& builder) {
                builder.SetQueue(nvrhi::CommandQueue::Graphics);
                builder.SetHasSideEffects(true);
                builder.Read(histIrr, nvrhi::ResourceStates::ShaderResource);
                builder.Read(histDepth, nvrhi::ResourceStates::ShaderResource);
                builder.Write(rayData, nvrhi::ResourceStates::UnorderedAccess);
            },
            [this](RGPassContext& ctx) {
                DispatchRays(ctx.commandList);
            }
        );

        // Pass 2: DDGI_UpdateIrradiance
        graph.AddPass("DDGI_UpdateIrradiance",
            [=](RGPassBuilder& builder) {
                builder.SetQueue(nvrhi::CommandQueue::Graphics);
                builder.SetHasSideEffects(true);
                builder.Read(rayData, nvrhi::ResourceStates::ShaderResource);
                builder.Read(histIrr, nvrhi::ResourceStates::ShaderResource);
                builder.Write(activeIrr, nvrhi::ResourceStates::UnorderedAccess);
            },
            [this](RGPassContext& ctx) {
                DispatchIrradiance(ctx.commandList);
            }
        );

        // Pass 3: DDGI_UpdateDepth
        graph.AddPass("DDGI_UpdateDepth",
            [=](RGPassBuilder& builder) {
                builder.SetQueue(nvrhi::CommandQueue::Graphics);
                builder.SetHasSideEffects(true);
                builder.Read(rayData, nvrhi::ResourceStates::ShaderResource);
                builder.Read(histDepth, nvrhi::ResourceStates::ShaderResource);
                builder.Write(activeDepth, nvrhi::ResourceStates::UnorderedAccess);
            },
            [this](RGPassContext& ctx) {
                DispatchDepth(ctx.commandList);
            }
        );

        // Pass 4: DDGI_UpdateBorders
        graph.AddPass("DDGI_UpdateBorders",
            [=](RGPassBuilder& builder) {
                builder.SetQueue(nvrhi::CommandQueue::Graphics);
                builder.SetHasSideEffects(true);
                builder.ReadWrite(activeIrr, nvrhi::ResourceStates::UnorderedAccess);
                builder.ReadWrite(activeDepth, nvrhi::ResourceStates::UnorderedAccess);
            },
            [this](RGPassContext& ctx) {
                DispatchBorders(ctx.commandList);
            }
        );
    }

} // namespace Engivix
