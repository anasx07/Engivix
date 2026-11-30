#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "NVRHIShaderSources.h"
#include "EmbeddedShaders.h"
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
        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadVolumetricCloudsSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_VolumetricClouds_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "cloudsVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricClouds_VS";
            m_VolumetricClouds_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricClouds_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "cloudsPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricClouds_PS";
            m_VolumetricClouds_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricCloudsCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "cloudsCombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricCloudsCombine_PS";
            m_VolumetricCloudsCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricClouds_VS || !m_VolumetricClouds_PS || !m_VolumetricCloudsCombine_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile VolumetricClouds shaders");
            return false;
        }

        if (!m_VolumetricCloudsBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_VolumetricCloudsBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_VolumetricCloudsCombineBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_VolumetricCloudsCombineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_VolumetricCloudsBindingLayout && m_VolumetricCloudsCombineBindingLayout;
    }

    bool NVRHISceneRenderer::CreateVolumetricCloudsResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = (!m_VolumetricCloudsTexture ||
            m_VolumetricCloudsTexture->getDesc().width != width ||
            m_VolumetricCloudsTexture->getDesc().height != height);

        if (sizeChanged) {
            m_VolumetricCloudsFramebuffer = nullptr;
            m_VolumetricCloudsTexture = nullptr;
            m_VolumetricCloudsBindingSet = nullptr;
            m_VolumetricCloudsCombineBindingSet = nullptr;
            m_VolumetricCloudsPipeline = nullptr;
            m_VolumetricCloudsCombinePipeline = nullptr;
            m_CurrentCloudsDepthTex = nullptr;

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
            m_VolumetricCloudsTexture = dev->createTexture(desc);
            if (!m_VolumetricCloudsTexture) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_VolumetricCloudsTexture.Get());
            m_VolumetricCloudsFramebuffer = dev->createFramebuffer(fbDesc);
            if (!m_VolumetricCloudsFramebuffer) return false;
        }

        if (!m_VolumetricCloudsCB) {
            m_VolumetricCloudsCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(VolumetricCloudsConstantBufferData),
                "NVRHIScene_VolumetricCloudsCB",
                true
            );
        }

        if (!m_DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.addressU = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressV = nvrhi::SamplerAddressMode::Repeat;
            sDesc.addressW = nvrhi::SamplerAddressMode::Repeat;
            sDesc.maxAnisotropy = 4.0f;
            m_DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_DefaultWhiteTexture) {
            nvrhi::TextureDesc wDesc;
            wDesc.width = 1;
            wDesc.height = 1;
            wDesc.format = nvrhi::Format::RGBA8_UNORM;
            wDesc.isShaderResource = true;
            wDesc.debugName = "NVRHI_DefaultWhiteTexture_Lazy";
            m_DefaultWhiteTexture = dev->createTexture(wDesc);
        }

        nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultWhiteTexture.Get());
        nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();

        if (sizeChanged || !m_VolumetricCloudsBindingSet || m_CurrentCloudsDepthTex != depthTex) {
            m_CurrentCloudsDepthTex = depthTex;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_VolumetricCloudsCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex ? depthTex : m_DefaultWhiteTexture.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_VolumetricCloudsBindingSet = dev->createBindingSet(setDesc, m_VolumetricCloudsBindingLayout.Get());
        }

        if (sizeChanged || !m_VolumetricCloudsCombineBindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_VolumetricCloudsTexture.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_VolumetricCloudsCombineBindingSet = dev->createBindingSet(setDesc, m_VolumetricCloudsCombineBindingLayout.Get());
        }

        return m_VolumetricCloudsTexture && m_VolumetricCloudsFramebuffer;
    }

    void NVRHISceneRenderer::DestroyVolumetricCloudsResources() {
        m_VolumetricCloudsFramebuffer = nullptr;
        m_VolumetricCloudsTexture = nullptr;
        m_VolumetricCloudsBindingSet = nullptr;
        m_VolumetricCloudsCombineBindingSet = nullptr;
        m_VolumetricCloudsPipeline = nullptr;
        m_VolumetricCloudsCombinePipeline = nullptr;
        m_CurrentCloudsDepthTex = nullptr;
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
        if (!m_VolumetricCloudsEnabled || !cl || !targetFb || width == 0 || height == 0) return;
        if (!InitVolumetricCloudsPipelines()) return;
        if (!CreateVolumetricCloudsResources(width, height)) return;

        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (!dev) return;

        // If depth texture changed, re-bind
        if (depthTex && m_CurrentCloudsDepthTex != depthTex) {
            m_CurrentCloudsDepthTex = depthTex;
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_VolumetricCloudsCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
            m_VolumetricCloudsBindingSet = dev->createBindingSet(setDesc, m_VolumetricCloudsBindingLayout.Get());
        }

        // 1. Raymarching Graphics Pipeline
        if (!m_VolumetricCloudsPipeline || !(m_CurrentVolumetricCloudsFbInfo == m_VolumetricCloudsFramebuffer->getFramebufferInfo())) {
            m_CurrentVolumetricCloudsFbInfo = m_VolumetricCloudsFramebuffer->getFramebufferInfo();
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_VolumetricClouds_VS.Get());
            pipeDesc.setPixelShader(m_VolumetricClouds_PS.Get());
            pipeDesc.addBindingLayout(m_VolumetricCloudsBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            m_VolumetricCloudsPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_CurrentVolumetricCloudsFbInfo, 0x56434C44ULL // "VCLD"
            );
        }

        // 2. Alpha Combine Pipeline (SrcBlend: One, DstBlend: InvSrcAlpha)
        if (!m_VolumetricCloudsCombinePipeline || !(m_CurrentVolumetricCloudsCombineFbInfo == targetFb->getFramebufferInfo())) {
            m_CurrentVolumetricCloudsCombineFbInfo = targetFb->getFramebufferInfo();
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_VolumetricClouds_VS.Get());
            pipeDesc.setPixelShader(m_VolumetricCloudsCombine_PS.Get());
            pipeDesc.addBindingLayout(m_VolumetricCloudsCombineBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.renderState.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::One)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add);

            m_VolumetricCloudsCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_CurrentVolumetricCloudsCombineFbInfo, 0x5643434DULL // "VCCM"
            );
        }

        if (!m_VolumetricCloudsPipeline || !m_VolumetricCloudsCombinePipeline) return;

        // Write Constant Buffer
        VolumetricCloudsConstantBufferData cbData{};
        cbData.InvViewProj = glm::inverse(proj * view);
        cbData.CameraPos = glm::vec4(camPos, m_TotalTime);
        cbData.SunDir = glm::vec4(sunDir, sunIntensity);
        cbData.SunColor = glm::vec4(sunColor, m_CloudAnisotropy);
        cbData.CloudParams = glm::vec4(m_CloudCoverage, m_CloudDensity, m_CloudHeightMin, m_CloudHeightMax);
        cbData.WindParams = glm::vec4(m_CloudWind, m_CloudWindSpeed);
        cbData.ExtinctionAndScattering = glm::vec4(m_CloudAbsorption, m_CloudScattering, m_CloudDetailStrength, m_CloudDetailScale);
        cbData.StepAndScreenParams = glm::vec4(float(width), float(height), float(m_CloudRaySteps), float(m_CloudLightSteps));
        cbData.AmbientAndBaseColor = glm::vec4(m_CloudBaseColor, m_CloudSilverLining);
        cbData.MultiScatteringParams = glm::vec4(m_CloudMultiScattering, 0.7f, 0.00008f, m_DayNightStarsVisibility);

        cl->writeBuffer(m_VolumetricCloudsCB.Get(), &cbData, sizeof(cbData));

        // Pass A: Raymarch into m_VolumetricCloudsFramebuffer
        nvrhi::GraphicsState raymarchState;
        raymarchState.setPipeline(m_VolumetricCloudsPipeline.Get());
        raymarchState.setFramebuffer(m_VolumetricCloudsFramebuffer.Get());
        raymarchState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(width), float(height))
        ));
        raymarchState.addBindingSet(m_VolumetricCloudsBindingSet.Get());
        cl->setGraphicsState(raymarchState);

        nvrhi::DrawArguments args;
        args.setVertexCount(3);
        args.setInstanceCount(1);
        cl->draw(args);
        m_Stats.drawCalls++;

        // Pass B: Alpha composite onto targetFb
        nvrhi::GraphicsState combineState;
        combineState.setPipeline(m_VolumetricCloudsCombinePipeline.Get());
        combineState.setFramebuffer(targetFb);
        combineState.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(width), float(height))
        ));
        combineState.addBindingSet(m_VolumetricCloudsCombineBindingSet.Get());
        cl->setGraphicsState(combineState);
        cl->draw(args);
        m_Stats.drawCalls++;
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

        if (!m_ProceduralSky_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "skyVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "ProceduralSky_VS";
            m_ProceduralSky_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_ProceduralSky_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "skyPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "ProceduralSky_PS";
            m_ProceduralSky_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_ProceduralSky_VS || !m_ProceduralSky_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile ProceduralSky shaders");
            return false;
        }

        if (!m_ProceduralSkyBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            m_ProceduralSkyBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_ProceduralSkyBindingLayout != nullptr;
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

        if (!m_VolumetricFog_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFog_VS";
            m_VolumetricFog_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricFog_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFog_PS";
            m_VolumetricFog_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricFogBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFogBlur_PS";
            m_VolumetricFogBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricFogCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "volumetricFogCombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "VolumetricFogCombine_PS";
            m_VolumetricFogCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_VolumetricFog_VS || !m_VolumetricFog_PS || !m_VolumetricFogBlur_PS || !m_VolumetricFogCombine_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile VolumetricFog shaders");
            return false;
        }

        if (!m_VolumetricFogBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // ShadowMap
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Shadow comparison sampler
            m_VolumetricFogBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_VolumetricFogBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Fog Raw
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            m_VolumetricFogBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_VolumetricFogCombineBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Blurred Fog
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Linear sampler
            m_VolumetricFogCombineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_VolumetricFogBindingLayout && m_VolumetricFogBlurBindingLayout && m_VolumetricFogCombineBindingLayout;
    }

    bool NVRHISceneRenderer::CreateVolumetricFogResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFbOverride) {
        if (width == 0 || height == 0) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = (!m_VolumetricFogTexture || m_VolumetricFogTexture->getDesc().width != width || m_VolumetricFogTexture->getDesc().height != height);

        if (sizeChanged) {
            m_VolumetricFogFramebuffer = nullptr;
            m_VolumetricFogTexture = nullptr;
            m_VolumetricFogBlurredFramebuffer = nullptr;
            m_VolumetricFogBlurredTexture = nullptr;
            m_VolumetricFogBindingSet = nullptr;
            m_VolumetricFogBlurBindingSet = nullptr;
            m_VolumetricFogCombineBindingSet = nullptr;
            m_VolumetricFogPipeline = nullptr;
            m_VolumetricFogBlurPipeline = nullptr;
            m_VolumetricFogCombinePipeline = nullptr;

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
            m_VolumetricFogTexture = dev->createTexture(fogDesc);
            if (!m_VolumetricFogTexture) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_VolumetricFogTexture.Get());
            m_VolumetricFogFramebuffer = dev->createFramebuffer(fbDesc);
            if (!m_VolumetricFogFramebuffer) return false;

            fogDesc.debugName = "NVRHI_VolumetricFogBlurredTexture";
            m_VolumetricFogBlurredTexture = dev->createTexture(fogDesc);
            if (!m_VolumetricFogBlurredTexture) return false;

            nvrhi::FramebufferDesc blurFbDesc;
            blurFbDesc.addColorAttachment(m_VolumetricFogBlurredTexture.Get());
            m_VolumetricFogBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
            if (!m_VolumetricFogBlurredFramebuffer) return false;
        }

        if (!m_VolumetricFogPipeline && m_VolumetricFogFramebuffer && m_VolumetricFogBindingLayout && m_VolumetricFog_VS && m_VolumetricFog_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_VolumetricFog_PS.Get());
            pipeDesc.addBindingLayout(m_VolumetricFogBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            m_VolumetricFogPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_VolumetricFogFramebuffer->getFramebufferInfo(), 0x56464F47ULL // "VFOG"
            );
        }

        if (!m_VolumetricFogBlurPipeline && m_VolumetricFogBlurredFramebuffer && m_VolumetricFogBlurBindingLayout && m_VolumetricFog_VS && m_VolumetricFogBlur_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_VolumetricFogBlur_PS.Get());
            pipeDesc.addBindingLayout(m_VolumetricFogBlurBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);
            pipeDesc.renderState.rasterState.setCullNone();
            pipeDesc.renderState.depthStencilState.setDepthTestEnable(false);
            pipeDesc.renderState.depthStencilState.setDepthWriteEnable(false);
            m_VolumetricFogBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, m_VolumetricFogBlurredFramebuffer->getFramebufferInfo(), 0x5646424CULL // "VFBL"
            );
        }

        nvrhi::IFramebuffer* targetFb = targetFbOverride ? targetFbOverride : ((m_PostProcessingEnabled && m_HDRSceneFramebuffer) ? m_HDRSceneFramebuffer.Get() : nullptr);
        if (targetFb && !m_VolumetricFogCombinePipeline && m_VolumetricFogCombineBindingLayout && m_VolumetricFog_VS && m_VolumetricFogCombine_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_VolumetricFog_VS.Get());
            pipeDesc.setPixelShader(m_VolumetricFogCombine_PS.Get());
            pipeDesc.addBindingLayout(m_VolumetricFogCombineBindingLayout.Get());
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

            m_VolumetricFogCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev, pipeDesc, targetFb->getFramebufferInfo(), 0x5646434DULL // "VFCM"
            );
        }

        nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultBlackTexture.Get());
        nvrhi::ITexture* shadowTex = m_ShadowDepthTexture ? m_ShadowDepthTexture.Get() : (m_DefaultShadowTextureArray ? m_DefaultShadowTextureArray.Get() : m_DefaultBlackTexture.Get());
        nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();
        nvrhi::ISampler* shadowSamp = m_ShadowComparisonSampler ? m_ShadowComparisonSampler.Get() : m_DefaultSampler.Get();

        const bool depthChanged = (m_CurrentFogDepthTex != depthTex);
        const bool shadowChanged = (m_CurrentFogShadowTex != shadowTex);

        if (sizeChanged || !m_VolumetricFogBindingSet || depthChanged || shadowChanged) {
            m_CurrentFogDepthTex = depthTex;
            m_CurrentFogShadowTex = shadowTex;
            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_VolumetricFogCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, shadowTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, shadowSamp));
            m_VolumetricFogBindingSet = dev->createBindingSet(set, m_VolumetricFogBindingLayout.Get());
        }

        if (sizeChanged || !m_VolumetricFogBlurBindingSet || depthChanged) {
            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_VolumetricFogCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, depthTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_VolumetricFogTexture.Get()));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_VolumetricFogBlurBindingSet = dev->createBindingSet(set, m_VolumetricFogBlurBindingLayout.Get());
        }

        if (sizeChanged || !m_VolumetricFogCombineBindingSet) {
            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_VolumetricFogCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_VolumetricFogBlurredTexture.Get()));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, linearSamp));
            m_VolumetricFogCombineBindingSet = dev->createBindingSet(set, m_VolumetricFogCombineBindingLayout.Get());
        }

        return m_VolumetricFogPipeline && m_VolumetricFogBlurPipeline && m_VolumetricFogBindingSet && m_VolumetricFogBlurBindingSet;
    }

    void NVRHISceneRenderer::DestroyVolumetricFogResources() {
        m_VolumetricFogBindingSet = nullptr;
        m_VolumetricFogBlurBindingSet = nullptr;
        m_VolumetricFogCombineBindingSet = nullptr;
        m_CurrentFogDepthTex = nullptr;
        m_CurrentFogShadowTex = nullptr;
        m_VolumetricFogBlurBindingSet = nullptr;
        m_VolumetricFogCombineBindingSet = nullptr;
        m_VolumetricFogPipeline = nullptr;
        m_VolumetricFogBlurPipeline = nullptr;
        m_VolumetricFogCombinePipeline = nullptr;
        m_VolumetricFogFramebuffer = nullptr;
        m_VolumetricFogTexture = nullptr;
        m_VolumetricFogBlurredFramebuffer = nullptr;
        m_VolumetricFogBlurredTexture = nullptr;
    }


} // namespace Engivix
