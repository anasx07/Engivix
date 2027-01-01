#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "NVRHIShaderSources.h"
#include "EmbeddedShaders.h"
#include <cmath>
#include <fstream>
#include <sstream>
#include <vector>

namespace Engivix {

    std::string NVRHISceneRenderer::LoadVolumetricCloudsSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/VolumetricClouds.hlsl",
            "../EngineContent/Shaders/NVRHI/VolumetricClouds.hlsl",
            "../../EngineContent/Shaders/NVRHI/VolumetricClouds.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/VolumetricClouds.hlsl");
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

        return std::string(EmbeddedShaders::VolumetricClouds);
    }

    bool NVRHISceneRenderer::InitVolumetricCloudsPipelines() {
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadVolumetricCloudsSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->VolumetricClouds_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "cloudsVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricClouds_VS";
            m_Impl->VolumetricClouds_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricClouds_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "cloudsPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricClouds_PS";
            m_Impl->VolumetricClouds_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricCloudsCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "cloudsCombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricCloudsCombine_PS";
            m_Impl->VolumetricCloudsCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricClouds_VS || !m_Impl->VolumetricClouds_PS || !m_Impl->VolumetricCloudsCombine_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile VolumetricClouds shaders");
            return false;
        }

        if (!m_Impl->VolumetricCloudsBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->VolumetricCloudsBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->VolumetricCloudsCombineBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->VolumetricCloudsCombineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->VolumetricCloudsBindingLayout && m_Impl->VolumetricCloudsCombineBindingLayout;
    }

    bool NVRHISceneRenderer::CreateVolumetricCloudsResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = (!m_Impl->VolumetricCloudsTexture ||
            m_Impl->VolumetricCloudsTexture->getDesc().width != width ||
            m_Impl->VolumetricCloudsTexture->getDesc().height != height);

        if (sizeChanged) {
            m_Impl->VolumetricCloudsFramebuffer = nullptr;
            m_Impl->VolumetricCloudsTexture = nullptr;
            m_Impl->VolumetricCloudsBindingSet = nullptr;
            m_Impl->VolumetricCloudsCombineBindingSet = nullptr;
            m_Impl->VolumetricCloudsPipeline = nullptr;
            m_Impl->VolumetricCloudsCombinePipeline = nullptr;
            m_Impl->CurrentCloudsDepthTex = nullptr;

            nvrhi::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "VolumetricClouds_Texture";
            m_Impl->VolumetricCloudsTexture = dev->createTexture(desc);
            if (!m_Impl->VolumetricCloudsTexture) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_Impl->VolumetricCloudsTexture.Get());
            m_Impl->VolumetricCloudsFramebuffer = dev->createFramebuffer(fbDesc);
            if (!m_Impl->VolumetricCloudsFramebuffer) return false;
        }

        if (!m_Impl->VolumetricCloudsCB) {
            m_Impl->VolumetricCloudsCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(VolumetricCloudsConstantBufferData),
                "NVRHIScene_VolumetricCloudsCB",
                true
            );
        }

        if (!m_Impl->DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.addressU = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressV = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressW = nvrhi::SamplerAddressMode::Repeat;
            sDesc.maxAnisotropy = 4.0f;
            m_Impl->DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_Impl->DefaultWhiteTexture) {
            nvrhi::TextureDesc wDesc;
            wDesc.width = 1;
            wDesc.height = 1;
            wDesc.format = nvrhi::Format::RGBA8_UNORM;
            wDesc.isShaderResource = true;
            wDesc.debugName = "NVRHI_DefaultWhiteTexture_Lazy";
            m_Impl->DefaultWhiteTexture = dev->createTexture(wDesc);
        }

        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());
        nvrhi::ISampler* linearSamp = m_Impl->DefaultSampler.Get();

        if (sizeChanged || !m_Impl->VolumetricCloudsBindingSet || m_Impl->CurrentCloudsDepthTex != depthTex) {
            m_Impl->CurrentCloudsDepthTex = depthTex;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricCloudsCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex ? depthTex : m_Impl->DefaultWhiteTexture.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_Impl->VolumetricCloudsBindingSet = dev->createBindingSet(setDesc, m_Impl->VolumetricCloudsBindingLayout.Get());
        }

        if (sizeChanged || !m_Impl->VolumetricCloudsCombineBindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->VolumetricCloudsTexture.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_Impl->VolumetricCloudsCombineBindingSet = dev->createBindingSet(setDesc, m_Impl->VolumetricCloudsCombineBindingLayout.Get());
        }

        return m_Impl->VolumetricCloudsTexture && m_Impl->VolumetricCloudsFramebuffer;
    }

    void NVRHISceneRenderer::DestroyVolumetricCloudsResources() {
        m_Impl->VolumetricCloudsFramebuffer = nullptr;
        m_Impl->VolumetricCloudsTexture = nullptr;
        m_Impl->VolumetricCloudsBindingSet = nullptr;
        m_Impl->VolumetricCloudsCombineBindingSet = nullptr;
        m_Impl->VolumetricCloudsPipeline = nullptr;
        m_Impl->VolumetricCloudsCombinePipeline = nullptr;
        m_Impl->CurrentCloudsDepthTex = nullptr;
    }

    void NVRHISceneRenderer::RenderVolumetricClouds(
        nvrhi::ICommandList* cl,
        nvrhi::IFramebuffer* targetFb,
        nvrhi::ITexture* depthTex,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos,
        uint32_t width,
        uint32_t height,
        const glm::vec3& sunDir,
        const glm::vec3& sunColor,
        float sunIntensity
    ) {
        if (!m_Impl->VolumetricCloudsEnabled || !cl || !targetFb || width == 0 || height == 0) return;
        if (!InitVolumetricCloudsPipelines()) return;
        // Render volumetric clouds at half resolution (4x fewer raymarch pixels) and composite full-res
        const uint32_t cloudW = std::max(1u, width / 2);
        const uint32_t cloudH = std::max(1u, height / 2);
        if (!CreateVolumetricCloudsResources(cloudW, cloudH)) return;

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev || !m_Impl->VolumetricCloudsFramebuffer || !m_Impl->DefaultSampler) return;

        // If depth texture changed, re-bind
        if (depthTex && m_Impl->CurrentCloudsDepthTex != depthTex) {
            m_Impl->CurrentCloudsDepthTex = depthTex;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricCloudsCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
            m_Impl->VolumetricCloudsBindingSet = dev->createBindingSet(setDesc, m_Impl->VolumetricCloudsBindingLayout.Get());
        }

        // 1. Raymarching Graphics Pipeline
        if (!m_Impl->VolumetricCloudsPipeline || !(m_Impl->CurrentVolumetricCloudsFbInfo == m_Impl->VolumetricCloudsFramebuffer->getFramebufferInfo())) {
            m_Impl->CurrentVolumetricCloudsFbInfo = m_Impl->VolumetricCloudsFramebuffer->getFramebufferInfo();
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->VolumetricClouds_VS.Get());
            pipeDesc.setPixelShader(m_Impl->VolumetricClouds_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->VolumetricCloudsBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            m_Impl->VolumetricCloudsPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_Impl->CurrentVolumetricCloudsFbInfo, 0x56434C44ULL // "VCLD"
            );
        }

        // 2. Alpha Combine Pipeline (SrcBlend: One, DstBlend: InvSrcAlpha)
        if (!m_Impl->VolumetricCloudsCombinePipeline || !(m_Impl->CurrentVolumetricCloudsCombineFbInfo == targetFb->getFramebufferInfo())) {
            m_Impl->CurrentVolumetricCloudsCombineFbInfo = targetFb->getFramebufferInfo();
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->VolumetricClouds_VS.Get());
            pipeDesc.setPixelShader(m_Impl->VolumetricCloudsCombine_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->VolumetricCloudsCombineBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.renderState.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::One)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add);

            m_Impl->VolumetricCloudsCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_Impl->CurrentVolumetricCloudsCombineFbInfo, 0x5643434DULL // "VCCM"
            );
        }

        if (!m_Impl->VolumetricCloudsPipeline || !m_Impl->VolumetricCloudsCombinePipeline) return;

        // Write Constant Buffer
        VolumetricCloudsConstantBufferData cbData{};
        cbData.InvViewProj = glm::inverse(proj * view);
        cbData.CameraPos = glm::vec4(camPos, m_Impl->TotalTime);
        cbData.SunDir = glm::vec4(sunDir, sunIntensity);
        cbData.SunColor = glm::vec4(sunColor, m_Impl->CloudAnisotropy);
        cbData.CloudParams = glm::vec4(m_Impl->CloudCoverage, m_Impl->CloudDensity, m_Impl->CloudHeightMin, m_Impl->CloudHeightMax);
        cbData.WindParams = glm::vec4(m_Impl->CloudWind, m_Impl->CloudWindSpeed);
        cbData.ExtinctionAndScattering = glm::vec4(m_Impl->CloudAbsorption, m_Impl->CloudScattering, m_Impl->CloudDetailStrength, m_Impl->CloudDetailScale);
        cbData.StepAndScreenParams = glm::vec4(float(cloudW), float(cloudH), float(m_Impl->CloudRaySteps), float(m_Impl->CloudLightSteps));
        cbData.AmbientAndBaseColor = glm::vec4(m_Impl->CloudBaseColor, m_Impl->CloudSilverLining);
        cbData.MultiScatteringParams = glm::vec4(m_Impl->CloudMultiScattering, 0.7f, 0.00008f, m_Impl->DayNightStarsVisibility);

        cl->writeBuffer(m_Impl->VolumetricCloudsCB.Get(), &cbData, sizeof(cbData));

        // Pass A: Raymarch into half-res m_VolumetricCloudsFramebuffer
        nvrhi::GraphicsState raymarchState;
        raymarchState.setPipeline(m_Impl->VolumetricCloudsPipeline.Get());
        raymarchState.setFramebuffer(m_Impl->VolumetricCloudsFramebuffer.Get());
        raymarchState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(cloudW), float(cloudH))
        ));
        raymarchState.addBindingSet(m_Impl->VolumetricCloudsBindingSet.Get());
        cl->setGraphicsState(raymarchState);

        nvrhi::DrawArguments args;
        args.setVertexCount(3);
        args.setInstanceCount(1);
        cl->draw(args);
        m_Impl->Stats.drawCalls++;

        // Pass B: Alpha composite onto targetFb
        nvrhi::GraphicsState combineState;
        combineState.setPipeline(m_Impl->VolumetricCloudsCombinePipeline.Get());
        combineState.setFramebuffer(targetFb);
        combineState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(width), float(height))
        ));
        combineState.addBindingSet(m_Impl->VolumetricCloudsCombineBindingSet.Get());
        cl->setGraphicsState(combineState);
        cl->draw(args);
        m_Impl->Stats.drawCalls++;
    }

    std::string NVRHISceneRenderer::LoadProceduralSkySource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/ProceduralSky.hlsl",
            "../EngineContent/Shaders/NVRHI/ProceduralSky.hlsl",
            "../../EngineContent/Shaders/NVRHI/ProceduralSky.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/ProceduralSky.hlsl");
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

        return std::string(EmbeddedShaders::ProceduralSky);
    }

    bool NVRHISceneRenderer::InitProceduralSkyPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadProceduralSkySource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->ProceduralSky_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "skyVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "ProceduralSky_VS";
            m_Impl->ProceduralSky_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->ProceduralSky_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "skyPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "ProceduralSky_PS";
            m_Impl->ProceduralSky_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->ProceduralSky_VS || !m_Impl->ProceduralSky_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile ProceduralSky shaders");
            return false;
        }

        if (!m_Impl->ProceduralSkyBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Hillaire Transmittance LUT (256x64)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // Hillaire Multi-Scattering LUT (32x32)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            m_Impl->ProceduralSkyBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // Precompute shaders & layouts for Hillaire 2020 Transmittance & Multi-Scattering LUTs
        if (!m_Impl->SkyTransmittance_CS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "transmittanceLUTCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "SkyTransmittanceLUT_CS";
            m_Impl->SkyTransmittance_CS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }
        if (!m_Impl->SkyMultiScattering_CS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "multiScatteringLUTCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "SkyMultiScatteringLUT_CS";
            m_Impl->SkyMultiScattering_CS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }
        if (!m_Impl->SkyTransmittanceLayout && m_Impl->SkyTransmittance_CS) {
            nvrhi::BindingLayoutDesc ld;
            ld.visibility = nvrhi::ShaderType::Compute;
            ld.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_Impl->SkyTransmittanceLayout = CreateBindingLayout(dev, ld);
        }
        if (!m_Impl->SkyMultiScatteringLayout && m_Impl->SkyMultiScattering_CS) {
            nvrhi::BindingLayoutDesc ld;
            ld.visibility = nvrhi::ShaderType::Compute;
            ld.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Transmittance LUT
            ld.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            m_Impl->SkyMultiScatteringLayout = CreateBindingLayout(dev, ld);
        }

        return m_Impl->ProceduralSkyBindingLayout != nullptr;
    }

    void NVRHISceneRenderer::EnsureSkyLUTs(nvrhi::ICommandList* cl, const ProceduralSkyConstantBufferData& skyData) {
        if (!cl) return;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;

        if (!m_Impl->SkyTransmittanceLUT) {
            nvrhi::TextureDesc desc;
            desc.width = 256;
            desc.height = 64;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isShaderResource = true;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "Hillaire_TransmittanceLUT";
            m_Impl->SkyTransmittanceLUT = dev->createTexture(desc);
            m_Impl->SkyTransmittanceBindingSet = nullptr;
            m_Impl->SkyMultiScatteringBindingSet = nullptr;
            m_Impl->SkyLUTsComputed = false;
        }
        if (!m_Impl->SkyMultiScatteringLUT) {
            nvrhi::TextureDesc desc;
            desc.width = 32;
            desc.height = 32;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isShaderResource = true;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "Hillaire_MultiScatteringLUT";
            m_Impl->SkyMultiScatteringLUT = dev->createTexture(desc);
            m_Impl->SkyMultiScatteringBindingSet = nullptr;
            m_Impl->SkyLUTsComputed = false;
        }

        const glm::vec3 tint(skyData.SkyAndHorizonTint.x, skyData.SkyAndHorizonTint.y, skyData.SkyAndHorizonTint.z);
        const float planetR = skyData.AtmosphereParams.x;
        const float atmosR  = skyData.AtmosphereParams.y;
        const bool paramsChanged =
            (std::abs(tint.x - m_Impl->LastSkyLUTTint.x) > 1e-4f) ||
            (std::abs(tint.y - m_Impl->LastSkyLUTTint.y) > 1e-4f) ||
            (std::abs(tint.z - m_Impl->LastSkyLUTTint.z) > 1e-4f) ||
            (std::abs(planetR - m_Impl->LastSkyLUTPlanetRadius) > 1e-3f) ||
            (std::abs(atmosR  - m_Impl->LastSkyLUTAtmosphereRadius) > 1e-3f);

        if (m_Impl->SkyLUTsComputed && !paramsChanged) return;
        if (!m_Impl->SkyTransmittance_CS || !m_Impl->SkyMultiScattering_CS ||
            !m_Impl->SkyTransmittanceLayout || !m_Impl->SkyMultiScatteringLayout ||
            !m_Impl->ProceduralSkyCB || !m_Impl->DefaultSampler) {
            return;
        }

        if (!m_Impl->SkyTransmittancePipeline) {
            nvrhi::ComputePipelineDesc pDesc;
            pDesc.setComputeShader(m_Impl->SkyTransmittance_CS.Get());
            pDesc.addBindingLayout(m_Impl->SkyTransmittanceLayout.Get());
            m_Impl->SkyTransmittancePipeline = dev->createComputePipeline(pDesc);
        }
        if (!m_Impl->SkyMultiScatteringPipeline) {
            nvrhi::ComputePipelineDesc pDesc;
            pDesc.setComputeShader(m_Impl->SkyMultiScattering_CS.Get());
            pDesc.addBindingLayout(m_Impl->SkyMultiScatteringLayout.Get());
            m_Impl->SkyMultiScatteringPipeline = dev->createComputePipeline(pDesc);
        }
        if (!m_Impl->SkyTransmittancePipeline || !m_Impl->SkyMultiScatteringPipeline) return;

        // Pass 1: Transmittance LUT (256x64)
        if (!m_Impl->SkyTransmittanceBindingSet) {
            nvrhi::BindingSetDesc bsDesc;
            bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->ProceduralSkyCB.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->SkyTransmittanceLUT.Get()));
            m_Impl->SkyTransmittanceBindingSet = dev->createBindingSet(bsDesc, m_Impl->SkyTransmittanceLayout.Get());
        }
        if (m_Impl->SkyTransmittanceBindingSet) {
            nvrhi::ComputeState cs;
            cs.setPipeline(m_Impl->SkyTransmittancePipeline.Get());
            cs.addBindingSet(m_Impl->SkyTransmittanceBindingSet.Get());
            cl->setComputeState(cs);
            cl->dispatch(256 / 8, 64 / 8, 1);
        }

        // Pass 2: Hillaire 2020 Multi-Scattering LUT (32x32)
        if (!m_Impl->SkyMultiScatteringBindingSet) {
            nvrhi::BindingSetDesc bsDesc;
            bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->ProceduralSkyCB.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->SkyTransmittanceLUT.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->SkyMultiScatteringLUT.Get()));
            m_Impl->SkyMultiScatteringBindingSet = dev->createBindingSet(bsDesc, m_Impl->SkyMultiScatteringLayout.Get());
        }
        if (m_Impl->SkyMultiScatteringBindingSet) {
            nvrhi::ComputeState cs;
            cs.setPipeline(m_Impl->SkyMultiScatteringPipeline.Get());
            cs.addBindingSet(m_Impl->SkyMultiScatteringBindingSet.Get());
            cl->setComputeState(cs);
            cl->dispatch(32 / 8, 32 / 8, 1);
        }

        m_Impl->LastSkyLUTTint = tint;
        m_Impl->LastSkyLUTPlanetRadius = planetR;
        m_Impl->LastSkyLUTAtmosphereRadius = atmosR;
        m_Impl->SkyLUTsComputed = true;
    }

    void NVRHISceneRenderer::DestroySkyLUTResources() {
        m_Impl->SkyTransmittanceLUT = nullptr;
        m_Impl->SkyMultiScatteringLUT = nullptr;
        m_Impl->SkyTransmittanceBindingSet = nullptr;
        m_Impl->SkyMultiScatteringBindingSet = nullptr;
        m_Impl->SkyTransmittance_CS = nullptr;
        m_Impl->SkyMultiScattering_CS = nullptr;
        m_Impl->LastSkyLUTTint = glm::vec3(-1.0f);
        m_Impl->LastSkyLUTPlanetRadius = -1.0f;
        m_Impl->LastSkyLUTAtmosphereRadius = -1.0f;
        m_Impl->SkyTransmittanceLayout = nullptr;
        m_Impl->SkyMultiScatteringLayout = nullptr;
        m_Impl->SkyTransmittancePipeline = nullptr;
        m_Impl->SkyMultiScatteringPipeline = nullptr;
        m_Impl->SkyLUTsComputed = false;
    }

    std::string NVRHISceneRenderer::LoadVolumetricFogSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/VolumetricFog.hlsl",
            "../EngineContent/Shaders/NVRHI/VolumetricFog.hlsl",
            "../../EngineContent/Shaders/NVRHI/VolumetricFog.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/VolumetricFog.hlsl");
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

        return std::string(EmbeddedShaders::VolumetricFog);
    }

    bool NVRHISceneRenderer::InitVolumetricFogPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadVolumetricFogSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->VolumetricFog_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFog_VS";
            m_Impl->VolumetricFog_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricFog_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFog_PS";
            m_Impl->VolumetricFog_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricFogBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFogBlur_PS";
            m_Impl->VolumetricFogBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricFogCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogCombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFogCombine_PS";
            m_Impl->VolumetricFogCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->VolumetricFog_VS || !m_Impl->VolumetricFog_PS || !m_Impl->VolumetricFogBlur_PS || !m_Impl->VolumetricFogCombine_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile VolumetricFog shaders");
            return false;
        }

        if (!m_Impl->VolumetricFogBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // ShadowMap
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Shadow comparison sampler
            m_Impl->VolumetricFogBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->VolumetricFogBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Fog Raw
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            m_Impl->VolumetricFogBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->VolumetricFogCombineBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Blurred Fog
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            m_Impl->VolumetricFogCombineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->VolumetricFogBindingLayout && m_Impl->VolumetricFogBlurBindingLayout && m_Impl->VolumetricFogCombineBindingLayout;
    }

    bool NVRHISceneRenderer::CreateVolumetricFogResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFbOverride) {
        if (width == 0 || height == 0) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = (!m_Impl->VolumetricFogTexture || m_Impl->VolumetricFogTexture->getDesc().width != width || m_Impl->VolumetricFogTexture->getDesc().height != height);

        if (sizeChanged) {
            m_Impl->VolumetricFogFramebuffer = nullptr;
            m_Impl->VolumetricFogTexture = nullptr;
            m_Impl->VolumetricFogBlurredFramebuffer = nullptr;
            m_Impl->VolumetricFogBlurredTexture = nullptr;
            m_Impl->VolumetricFogBindingSet = nullptr;
            m_Impl->VolumetricFogBlurBindingSet = nullptr;
            m_Impl->VolumetricFogCombineBindingSet = nullptr;
            m_Impl->VolumetricFogPipeline = nullptr;
            m_Impl->VolumetricFogBlurPipeline = nullptr;
            m_Impl->VolumetricFogCombinePipeline = nullptr;

            nvrhi::TextureDesc fogDesc;
            fogDesc.width = width;
            fogDesc.height = height;
            fogDesc.format = nvrhi::Format::RGBA16_FLOAT;
            fogDesc.dimension = nvrhi::TextureDimension::Texture2D;
            fogDesc.isRenderTarget = true;
            fogDesc.isShaderResource = true;
            fogDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            fogDesc.keepInitialState = true;
            fogDesc.debugName = "NVRHI_VolumetricFogTexture";
            m_Impl->VolumetricFogTexture = dev->createTexture(fogDesc);
            if (!m_Impl->VolumetricFogTexture) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_Impl->VolumetricFogTexture.Get());
            m_Impl->VolumetricFogFramebuffer = dev->createFramebuffer(fbDesc);
            if (!m_Impl->VolumetricFogFramebuffer) return false;

            fogDesc.debugName = "NVRHI_VolumetricFogBlurredTexture";
            m_Impl->VolumetricFogBlurredTexture = dev->createTexture(fogDesc);
            if (!m_Impl->VolumetricFogBlurredTexture) return false;

            nvrhi::FramebufferDesc blurFbDesc;
            blurFbDesc.addColorAttachment(m_Impl->VolumetricFogBlurredTexture.Get());
            m_Impl->VolumetricFogBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
            if (!m_Impl->VolumetricFogBlurredFramebuffer) return false;
        }

        if (!m_Impl->VolumetricFogPipeline && m_Impl->VolumetricFogFramebuffer && m_Impl->VolumetricFogBindingLayout && m_Impl->VolumetricFog_VS && m_Impl->VolumetricFog_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_Impl->VolumetricFog_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->VolumetricFogBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            m_Impl->VolumetricFogPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_Impl->VolumetricFogFramebuffer->getFramebufferInfo(), 0x56464F47ULL // "VFOG"
            );
        }

        if (!m_Impl->VolumetricFogBlurPipeline && m_Impl->VolumetricFogBlurredFramebuffer && m_Impl->VolumetricFogBlurBindingLayout && m_Impl->VolumetricFog_VS && m_Impl->VolumetricFogBlur_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_Impl->VolumetricFogBlur_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->VolumetricFogBlurBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            m_Impl->VolumetricFogBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_Impl->VolumetricFogBlurredFramebuffer->getFramebufferInfo(), 0x5646424CULL // "VFBL"
            );
        }

        nvrhi::IFramebuffer* targetFb = targetFbOverride ? targetFbOverride : ((m_Impl->PostProcessingEnabled && m_Impl->HDRSceneFramebuffer) ? m_Impl->HDRSceneFramebuffer.Get() : nullptr);
        if (targetFb && !m_Impl->VolumetricFogCombinePipeline && m_Impl->VolumetricFogCombineBindingLayout && m_Impl->VolumetricFog_VS && m_Impl->VolumetricFogCombine_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_Impl->VolumetricFogCombine_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->VolumetricFogCombineBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);

            // Additive blending: Dst = Dst * 1 + Src * 1
            pipeDesc.renderState.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::One)
                .setDestBlend(nvrhi::BlendFactor::One)
                .setBlendOp(nvrhi::BlendOp::Add);

            m_Impl->VolumetricFogCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, targetFb->getFramebufferInfo(), 0x5646434DULL // "VFCM"
            );
        }

        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultBlackTexture.Get());
        nvrhi::ITexture* shadowTex = m_Impl->ShadowSubsystem.ShadowDepthTexture ? m_Impl->ShadowSubsystem.ShadowDepthTexture.Get() : (m_Impl->ShadowSubsystem.DefaultShadowTextureArray ? m_Impl->ShadowSubsystem.DefaultShadowTextureArray.Get() : m_Impl->DefaultBlackTexture.Get());
        nvrhi::ISampler* linearSamp = m_Impl->DefaultSampler.Get();
        nvrhi::ISampler* shadowSamp = m_Impl->ShadowSubsystem.ShadowComparisonSampler ? m_Impl->ShadowSubsystem.ShadowComparisonSampler.Get() : m_Impl->DefaultSampler.Get();

        const bool depthChanged = (m_Impl->CurrentFogDepthTex != depthTex);
        const bool shadowChanged = (m_Impl->CurrentFogShadowTex != shadowTex);

        if (sizeChanged || !m_Impl->VolumetricFogBindingSet || depthChanged || shadowChanged) {
            m_Impl->CurrentFogDepthTex = depthTex;
            m_Impl->CurrentFogShadowTex = shadowTex;
            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricFogCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, shadowTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, shadowSamp));
            m_Impl->VolumetricFogBindingSet = dev->createBindingSet(set, m_Impl->VolumetricFogBindingLayout.Get());
        }

        if (sizeChanged || !m_Impl->VolumetricFogBlurBindingSet || depthChanged) {
            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricFogCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->VolumetricFogTexture.Get()));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_Impl->VolumetricFogBlurBindingSet = dev->createBindingSet(set, m_Impl->VolumetricFogBlurBindingLayout.Get());
        }

        if (sizeChanged || !m_Impl->VolumetricFogCombineBindingSet) {
            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricFogCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->VolumetricFogBlurredTexture.Get()));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_Impl->VolumetricFogCombineBindingSet = dev->createBindingSet(set, m_Impl->VolumetricFogCombineBindingLayout.Get());
        }

        return m_Impl->VolumetricFogPipeline && m_Impl->VolumetricFogBlurPipeline && m_Impl->VolumetricFogBindingSet && m_Impl->VolumetricFogBlurBindingSet;
    }

    void NVRHISceneRenderer::DestroyVolumetricFogResources() {
        DestroyFroxelResources();
        m_Impl->VolumetricFogBindingSet = nullptr;
        m_Impl->VolumetricFogBlurBindingSet = nullptr;
        m_Impl->VolumetricFogCombineBindingSet = nullptr;
        m_Impl->CurrentFogDepthTex = nullptr;
        m_Impl->CurrentFogShadowTex = nullptr;
        m_Impl->VolumetricFogBlurBindingSet = nullptr;
        m_Impl->VolumetricFogCombineBindingSet = nullptr;
        m_Impl->VolumetricFogPipeline = nullptr;
        m_Impl->VolumetricFogBlurPipeline = nullptr;
        m_Impl->VolumetricFogCombinePipeline = nullptr;
        m_Impl->VolumetricFogFramebuffer = nullptr;
        m_Impl->VolumetricFogTexture = nullptr;
        m_Impl->VolumetricFogBlurredFramebuffer = nullptr;
        m_Impl->VolumetricFogBlurredTexture = nullptr;
    }

    bool NVRHISceneRenderer::InitFroxelPipelines() {
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;
        const NVRHIBackend backend = NVRHIContext::GetBackend();
        if (backend != NVRHIBackend::D3D12 && backend != NVRHIBackend::Vulkan) {
            return false;
        }

        const std::string hlslSource = LoadVolumetricFogSource();
        if (!m_Impl->VolumetricFog_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFog_VS";
            m_Impl->VolumetricFog_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }
        if (!m_Impl->FroxelInject_CS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "froxelInjectCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "FroxelInject_CS";
            m_Impl->FroxelInject_CS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }
        if (!m_Impl->FroxelIntegrate_CS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "froxelIntegrateCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "FroxelIntegrate_CS";
            m_Impl->FroxelIntegrate_CS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }
        if (!m_Impl->FroxelCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "froxelCombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "FroxelCombine_PS";
            m_Impl->FroxelCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }
        if (!m_Impl->VolumetricFog_VS || !m_Impl->FroxelInject_CS || !m_Impl->FroxelIntegrate_CS || !m_Impl->FroxelCombine_PS) {
            return false;
        }

        if (!m_Impl->FroxelInjectLayout) {
            nvrhi::BindingLayoutDesc ld;
            ld.visibility = nvrhi::ShaderType::Compute;
            ld.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // ShadowMap
            ld.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // History Texture3D
            ld.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(3)); // Point Lights
            ld.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(4)); // Spot Lights
            ld.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            ld.addItem(nvrhi::BindingLayoutItem::Sampler(1));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0)); // Output Scattering Texture3D
            m_Impl->FroxelInjectLayout = CreateBindingLayout(dev, ld);
        }
        if (!m_Impl->FroxelIntegrateLayout) {
            nvrhi::BindingLayoutDesc ld;
            ld.visibility = nvrhi::ShaderType::Compute;
            ld.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // Current Scattering Texture3D
            ld.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0)); // Output Integrated Texture3D
            m_Impl->FroxelIntegrateLayout = CreateBindingLayout(dev, ld);
        }
        if (!m_Impl->FroxelCombineLayout) {
            nvrhi::BindingLayoutDesc ld;
            ld.visibility = nvrhi::ShaderType::Pixel;
            ld.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            ld.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Depth
            ld.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5)); // Integrated Froxel Texture3D
            ld.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->FroxelCombineLayout = CreateBindingLayout(dev, ld);
        }

        if (!m_Impl->FroxelInjectPipeline && m_Impl->FroxelInjectLayout) {
            nvrhi::ComputePipelineDesc pDesc;
            pDesc.setComputeShader(m_Impl->FroxelInject_CS.Get());
            pDesc.addBindingLayout(m_Impl->FroxelInjectLayout.Get());
            m_Impl->FroxelInjectPipeline = dev->createComputePipeline(pDesc);
        }
        if (!m_Impl->FroxelIntegratePipeline && m_Impl->FroxelIntegrateLayout) {
            nvrhi::ComputePipelineDesc pDesc;
            pDesc.setComputeShader(m_Impl->FroxelIntegrate_CS.Get());
            pDesc.addBindingLayout(m_Impl->FroxelIntegrateLayout.Get());
            m_Impl->FroxelIntegratePipeline = dev->createComputePipeline(pDesc);
        }

        return m_Impl->FroxelInjectPipeline && m_Impl->FroxelIntegratePipeline && m_Impl->FroxelCombineLayout;
    }

    bool NVRHISceneRenderer::CreateFroxelResources() {
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        auto makeVol = [&](const char* name) -> nvrhi::TextureHandle {
            nvrhi::TextureDesc desc;
            desc.width = kFroxelWidth;
            desc.height = kFroxelHeight;
            desc.depth = kFroxelDepth;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture3D;
            desc.isShaderResource = true;
            desc.isUAV = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = name;
            return dev->createTexture(desc);
        };

        if (!m_Impl->FroxelScatteringA) m_Impl->FroxelScatteringA = makeVol("Froxel_ScatteringA");
        if (!m_Impl->FroxelScatteringB) m_Impl->FroxelScatteringB = makeVol("Froxel_ScatteringB");
        if (!m_Impl->FroxelIntegrated)  m_Impl->FroxelIntegrated  = makeVol("Froxel_Integrated");
        return m_Impl->FroxelScatteringA && m_Impl->FroxelScatteringB && m_Impl->FroxelIntegrated;
    }

    void NVRHISceneRenderer::DestroyFroxelResources() {
        m_Impl->FroxelScatteringA = nullptr;
        m_Impl->FroxelScatteringB = nullptr;
        m_Impl->FroxelIntegrated = nullptr;
        m_Impl->FroxelInject_CS = nullptr;
        m_Impl->FroxelIntegrate_CS = nullptr;
        m_Impl->FroxelCombine_PS = nullptr;
        m_Impl->FroxelInjectLayout = nullptr;
        m_Impl->FroxelIntegrateLayout = nullptr;
        m_Impl->FroxelCombineLayout = nullptr;
        m_Impl->FroxelInjectBindingSets[0] = nullptr;
        m_Impl->FroxelInjectBindingSets[1] = nullptr;
        m_Impl->FroxelIntegrateBindingSets[0] = nullptr;
        m_Impl->FroxelIntegrateBindingSets[1] = nullptr;
        m_Impl->FroxelCombineBindingSet = nullptr;
        m_Impl->CurrentFroxelShadowTex = nullptr;
        m_Impl->CurrentFroxelShadowSamp = nullptr;
        m_Impl->CurrentFroxelPointLightsBuf = nullptr;
        m_Impl->CurrentFroxelSpotLightsBuf = nullptr;
        m_Impl->CurrentFroxelDepthTex = nullptr;
        m_Impl->FroxelInjectPipeline = nullptr;
        m_Impl->FroxelIntegratePipeline = nullptr;
        m_Impl->FroxelCombinePipeline = nullptr;
        m_Impl->FroxelPingPong = 0;
        m_Impl->FroxelFrameIndex = 0;
        m_Impl->FroxelLastViewportKey = nullptr;
        m_Impl->FroxelLastCameraPos = glm::vec3(0.0f);
        m_Impl->FroxelLastForwardDir = glm::vec3(0.0f, 0.0f, -1.0f);
        m_Impl->FroxelHasHistory = false;
    }

    bool NVRHISceneRenderer::RenderFroxelVolumetricFog(
        nvrhi::ICommandList* cl,
        nvrhi::IFramebuffer* targetFb,
        nvrhi::ITexture* depthTex,
        const VolumetricFogConstantBufferData& fogData,
        uint32_t viewportWidth,
        uint32_t viewportHeight,
        uint32_t pointLightCount,
        uint32_t spotLightCount,
        const void* viewportKey,
        bool hasPrevViewProj,
        const glm::vec3& cameraForward
    ) {
        if (!m_Impl->FroxelEnabled || !cl || !targetFb || !depthTex || !m_Impl->VolumetricFogCB) return false;
        if (!m_Impl->ClusteredPointLightsBuffer || !m_Impl->ClusteredSpotLightsBuffer) return false;
        if (!InitFroxelPipelines() || !CreateFroxelResources()) return false;

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_Impl->FroxelCombinePipeline || !(m_Impl->CurrentFroxelCombineFbInfo == targetFb->getFramebufferInfo())) {
            m_Impl->CurrentFroxelCombineFbInfo = targetFb->getFramebufferInfo();
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_Impl->FroxelCombine_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->FroxelCombineLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            // Exact Beer-Lambert composite: Final = InScattering * 1 + SceneColor * Transmittance
            pipeDesc.renderState.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::One)
                .setDestBlend(nvrhi::BlendFactor::SrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add);
            m_Impl->FroxelCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_Impl->CurrentFroxelCombineFbInfo, 0x46525843ULL // "FRXC"
            );
        }
        if (!m_Impl->FroxelCombinePipeline) return false;

        VolumetricFogConstantBufferData cb = fogData;
        const glm::vec3 camPos(fogData.CameraPos.x, fogData.CameraPos.y, fogData.CameraPos.z);
        const float fwdLenSq = glm::dot(cameraForward, cameraForward);
        const glm::vec3 normFwd = (fwdLenSq > 1e-6f) ? (cameraForward / std::sqrt(fwdLenSq)) : glm::vec3(0.0f, 0.0f, -1.0f);
        const bool viewportChanged = (viewportKey != m_Impl->FroxelLastViewportKey);
        const bool camFinite = std::isfinite(camPos.x) && std::isfinite(camPos.y) && std::isfinite(camPos.z) &&
                               std::isfinite(normFwd.x) && std::isfinite(normFwd.y) && std::isfinite(normFwd.z);
        const bool cameraTeleported = !camFinite || (glm::length(camPos - m_Impl->FroxelLastCameraPos) > 15.0f);
        const bool cameraSnapped = !camFinite || (glm::dot(normFwd, m_Impl->FroxelLastForwardDir) < 0.35f);
        const bool resetHistory = !m_Impl->FroxelHasHistory || m_Impl->FroxelFrameIndex == 0 || !hasPrevViewProj ||
                                  viewportChanged || cameraTeleported || cameraSnapped;
        if (resetHistory) {
            m_Impl->FroxelFrameIndex = 0;
        }
        const float temporalBlend = resetHistory ? 0.0f : 0.85f;
        cb.FroxelParams = glm::vec4(0.5f, temporalBlend, float(pointLightCount), float(spotLightCount));
        cb.FroxelGridSize = glm::vec4(float(kFroxelWidth), float(kFroxelHeight), float(kFroxelDepth), float(m_Impl->FroxelFrameIndex));
        cl->writeBuffer(m_Impl->VolumetricFogCB.Get(), &cb, sizeof(cb));

        nvrhi::ITexture* historyTex = (m_Impl->FroxelPingPong == 0) ? m_Impl->FroxelScatteringA.Get() : m_Impl->FroxelScatteringB.Get();
        nvrhi::ITexture* currentTex = (m_Impl->FroxelPingPong == 0) ? m_Impl->FroxelScatteringB.Get() : m_Impl->FroxelScatteringA.Get();
        nvrhi::ITexture* shadowTex = m_Impl->ShadowSubsystem.ShadowDepthTexture
            ? m_Impl->ShadowSubsystem.ShadowDepthTexture.Get()
            : (m_Impl->ShadowSubsystem.DefaultShadowTextureArray ? m_Impl->ShadowSubsystem.DefaultShadowTextureArray.Get() : m_Impl->DefaultBlackTexture.Get());
        nvrhi::ISampler* linearSamp = m_Impl->DefaultSampler.Get();
        nvrhi::ISampler* shadowSamp = m_Impl->ShadowSubsystem.ShadowComparisonSampler
            ? m_Impl->ShadowSubsystem.ShadowComparisonSampler.Get()
            : m_Impl->DefaultSampler.Get();

        // Rebuild cached Inject binding sets only when bound resources change (0 allocs/frame steady-state).
        const bool injectDepsChanged =
            (m_Impl->CurrentFroxelShadowTex != shadowTex) ||
            (m_Impl->CurrentFroxelShadowSamp != shadowSamp) ||
            (m_Impl->CurrentFroxelPointLightsBuf != m_Impl->ClusteredPointLightsBuffer.Get()) ||
            (m_Impl->CurrentFroxelSpotLightsBuf != m_Impl->ClusteredSpotLightsBuffer.Get());
        if (injectDepsChanged) {
            m_Impl->CurrentFroxelShadowTex = shadowTex;
            m_Impl->CurrentFroxelShadowSamp = shadowSamp;
            m_Impl->CurrentFroxelPointLightsBuf = m_Impl->ClusteredPointLightsBuffer.Get();
            m_Impl->CurrentFroxelSpotLightsBuf = m_Impl->ClusteredSpotLightsBuffer.Get();
            m_Impl->FroxelInjectBindingSets[0] = nullptr;
            m_Impl->FroxelInjectBindingSets[1] = nullptr;
        }

        const uint32_t pp = m_Impl->FroxelPingPong & 1u;
        if (!m_Impl->FroxelInjectBindingSets[pp]) {
            nvrhi::BindingSetDesc bsDesc;
            bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricFogCB.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, shadowTex));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, historyTex));
            bsDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(3, m_Impl->ClusteredPointLightsBuffer.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(4, m_Impl->ClusteredSpotLightsBuffer.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            bsDesc.addItem(nvrhi::BindingSetItem::Sampler(1, shadowSamp));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, currentTex));
            m_Impl->FroxelInjectBindingSets[pp] = dev->createBindingSet(bsDesc, m_Impl->FroxelInjectLayout.Get());
        }
        if (!m_Impl->FroxelInjectBindingSets[pp]) return false;

        // Pass 1: Inject participating media + sun CSM + local point/spot lights + temporal reprojection
        {
            nvrhi::ComputeState cs;
            cs.setPipeline(m_Impl->FroxelInjectPipeline.Get());
            cs.addBindingSet(m_Impl->FroxelInjectBindingSets[pp].Get());
            cl->setComputeState(cs);
            cl->dispatch((kFroxelWidth + 7) / 8, (kFroxelHeight + 7) / 8, kFroxelDepth);
        }

        if (!m_Impl->FroxelIntegrateBindingSets[pp]) {
            nvrhi::BindingSetDesc bsDesc;
            bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricFogCB.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, currentTex));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->FroxelIntegrated.Get()));
            m_Impl->FroxelIntegrateBindingSets[pp] = dev->createBindingSet(bsDesc, m_Impl->FroxelIntegrateLayout.Get());
        }
        if (!m_Impl->FroxelIntegrateBindingSets[pp]) return false;

        // Pass 2: Front-to-back Beer-Lambert integration
        {
            nvrhi::ComputeState cs;
            cs.setPipeline(m_Impl->FroxelIntegratePipeline.Get());
            cs.addBindingSet(m_Impl->FroxelIntegrateBindingSets[pp].Get());
            cl->setComputeState(cs);
            cl->dispatch((kFroxelWidth + 7) / 8, (kFroxelHeight + 7) / 8, 1);
        }

        if (!m_Impl->FroxelCombineBindingSet || m_Impl->CurrentFroxelDepthTex != depthTex) {
            m_Impl->CurrentFroxelDepthTex = depthTex;
            nvrhi::BindingSetDesc bsDesc;
            bsDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->VolumetricFogCB.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            bsDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(5, m_Impl->FroxelIntegrated.Get()));
            bsDesc.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_Impl->FroxelCombineBindingSet = dev->createBindingSet(bsDesc, m_Impl->FroxelCombineLayout.Get());
        }
        if (!m_Impl->FroxelCombineBindingSet) return false;

        // Pass 3: Single-pass trilinear composite onto HDR scene target
        {
            nvrhi::GraphicsState gs;
            gs.setPipeline(m_Impl->FroxelCombinePipeline.Get());
            gs.setFramebuffer(targetFb);
            gs.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(float(viewportWidth), float(viewportHeight))
            ));
            gs.addBindingSet(m_Impl->FroxelCombineBindingSet.Get());
            cl->setGraphicsState(gs);
            nvrhi::DrawArguments args;
            args.setVertexCount(3);
            args.setInstanceCount(1);
            cl->draw(args);
            m_Impl->Stats.drawCalls++;
        }

        m_Impl->FroxelLastViewportKey = viewportKey;
        m_Impl->FroxelLastCameraPos = camFinite ? camPos : glm::vec3(0.0f);
        m_Impl->FroxelLastForwardDir = camFinite ? normFwd : glm::vec3(0.0f, 0.0f, -1.0f);
        m_Impl->FroxelHasHistory = camFinite;
        m_Impl->FroxelPingPong ^= 1u;
        m_Impl->FroxelFrameIndex++;
        return true;
    }


} // namespace Engivix
