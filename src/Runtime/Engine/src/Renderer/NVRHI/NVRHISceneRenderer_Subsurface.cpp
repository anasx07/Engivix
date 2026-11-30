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

namespace Engivix {

    // =========================================================================
    // Screen-Space Subsurface Scattering (SSSS) Implementation
    // =========================================================================

    std::string NVRHISceneRenderer::LoadSSSSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/SubsurfaceScattering.hlsl",
            "../EngineContent/Shaders/NVRHI/SubsurfaceScattering.hlsl",
            "../../EngineContent/Shaders/NVRHI/SubsurfaceScattering.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/SubsurfaceScattering.hlsl");
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream buffer;
                buffer << file.rdbuf();
                std::string content = buffer.str();
                if (!content.empty()) return content;
            }
        }
        return std::string(EmbeddedShaders::SubsurfaceScattering);
    }

    bool NVRHISceneRenderer::InitSSSPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            m_DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_SSSCB) {
            m_SSSCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SubsurfaceScatteringConstantBufferData),
                "NVRHI_SSS_CB",
                true
            );
            if (!m_SSSCB) return false;
        }

        if (!m_SSSBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4));
            m_SSSBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_SSSBindingLayout) return false;
        }

        if (!m_SSS_VS) {
            std::string source = LoadSSSSource();
            if (source.empty()) source = LoadDeferredShadingSource();
            if (!source.empty()) {
                ShaderCompileOptions vsOpts;
                vsOpts.source = source;
                vsOpts.entryPoint = "fullscreenVS";
                vsOpts.stage = nvrhi::ShaderType::Vertex;
                vsOpts.targetBackend = NVRHIContext::GetBackend();
                vsOpts.debugName = "SSS_FullscreenVS";
                m_SSS_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, vsOpts);
            }
            if (!m_SSS_VS && m_FullscreenVS) {
                m_SSS_VS = m_FullscreenVS;
            }
        }
        if (!m_FullscreenVS && m_SSS_VS) {
            m_FullscreenVS = m_SSS_VS;
        }

        if (!m_SSS_PS) {
            std::string source = LoadSSSSource();
            if (source.empty()) {
                ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to load SubsurfaceScattering.hlsl");
                return false;
            }

            ShaderCompileOptions psOpts;
            psOpts.source = source;
            psOpts.entryPoint = "subsurfacePS";
            psOpts.stage = nvrhi::ShaderType::Pixel;
            psOpts.targetBackend = NVRHIContext::GetBackend();
            psOpts.debugName = "SubsurfaceScattering_PS";

            m_SSS_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, psOpts);
            if (!m_SSS_PS) return false;
        }

        return true;
    }

    bool NVRHISceneRenderer::CreateSSSResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_SSSTextureX || m_SSSTextureX->getDesc().width != width || m_SSSTextureX->getDesc().height != height) {
            m_SSSFramebufferX = nullptr;
            m_SSSTextureX = nullptr;
            m_SSSBindingSetX = nullptr;
            m_SSSBindingSetY = nullptr;

            nvrhi::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_SSS_TextureX";
            m_SSSTextureX = dev->createTexture(desc);
            if (!m_SSSTextureX) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_SSSTextureX.Get());
            m_SSSFramebufferX = dev->createFramebuffer(fbDesc);
            if (!m_SSSFramebufferX) return false;
        }

        if (!m_SSSTextureY || m_SSSTextureY->getDesc().width != width || m_SSSTextureY->getDesc().height != height) {
            m_SSSFramebufferY = nullptr;
            m_SSSTextureY = nullptr;

            nvrhi::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_SSS_TextureY";
            m_SSSTextureY = dev->createTexture(desc);
            if (!m_SSSTextureY) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_SSSTextureY.Get());
            m_SSSFramebufferY = dev->createFramebuffer(fbDesc);
            if (!m_SSSFramebufferY) return false;
        }

        auto vs = m_SSS_VS ? m_SSS_VS.Get() : m_FullscreenVS.Get();
        if (!m_SSSPipelineX && m_SSSFramebufferX && vs && m_SSS_PS && m_SSSBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(vs);
            pipeDesc.setPixelShader(m_SSS_PS.Get());
            pipeDesc.addBindingLayout(m_SSSBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSSPipelineX = dev->createGraphicsPipeline(pipeDesc, m_SSSFramebufferX.Get());
        }

        return true;
    }

    void NVRHISceneRenderer::DestroySSSResources() {
        m_SSSTextureX = nullptr;
        m_SSSTextureY = nullptr;
        m_SSSFramebufferX = nullptr;
        m_SSSFramebufferY = nullptr;
        m_SSSBindingSetX = nullptr;
        m_SSSBindingSetY = nullptr;
        m_SSSCachedLitTex = nullptr;
        m_SSSCachedEmissiveTex = nullptr;
        m_SSSCB = nullptr;
        m_SSS_VS = nullptr;
        m_SSS_PS = nullptr;
        m_SSSPipeline = nullptr;
        m_SSSPipelineX = nullptr;
        m_SSSBindingLayout = nullptr;
    }

    void NVRHISceneRenderer::DispatchSubsurfaceScattering(
        nvrhi::ICommandList* cl,
        nvrhi::ITexture* inputLitTex,
        nvrhi::IFramebuffer* targetFb,
        const glm::mat4& proj,
        float radius,
        float depthThreshold,
        uint32_t width,
        uint32_t height
    ) {
        if (!cl || !inputLitTex || !targetFb || !m_GBufferDepth || !m_GBufferNormal || !m_GBufferMaterial || width == 0 || height == 0) {
            ENG_CORE_WARN("[SSSS] Early return: missing G-Buffer or framebuffer resources");
            return;
        }
        if (!InitSSSPipelines()) {
            ENG_CORE_WARN("[SSSS] Early return: InitSSSPipelines failed");
            return;
        }
        if (!CreateSSSResources(width, height)) {
            ENG_CORE_WARN("[SSSS] Early return: CreateSSSResources failed");
            return;
        }

        auto dev = NVRHIContext::GetDevice();
        auto vs = m_SSS_VS ? m_SSS_VS.Get() : m_FullscreenVS.Get();
        if (!dev || !m_SSSCB || !m_SSSBindingLayout || !m_SSS_PS || !vs) {
            ENG_CORE_WARN("[SSSS] Early return: missing CB, layout, PS or VS");
            return;
        }

        if (!m_SSSPipelineX) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(vs);
            pipeDesc.setPixelShader(m_SSS_PS.Get());
            pipeDesc.addBindingLayout(m_SSSBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSSPipelineX = dev->createGraphicsPipeline(pipeDesc, m_SSSFramebufferX.Get());
            if (!m_SSSPipelineX) {
                ENG_CORE_WARN("[SSSS] Early return: failed to create m_SSSPipelineX");
                return;
            }
        }

        if (!m_SSSPipeline || !(m_CurrentSSSFbInfo == targetFb->getFramebufferInfo())) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(vs);
            pipeDesc.setPixelShader(m_SSS_PS.Get());
            pipeDesc.addBindingLayout(m_SSSBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSSPipeline = dev->createGraphicsPipeline(pipeDesc, targetFb);
            if (!m_SSSPipeline) {
                ENG_CORE_WARN("[SSSS] Early return: failed to create m_SSSPipeline for targetFb");
                return;
            }
            m_CurrentSSSFbInfo = targetFb->getFramebufferInfo();
        }

        nvrhi::ITexture* emissiveTex = m_GBufferEmissive ? m_GBufferEmissive.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ISampler* sampler = m_DefaultSampler.Get();

        if (!m_SSSBindingSetX || !m_SSSBindingSetY || m_SSSCachedLitTex != inputLitTex || m_SSSCachedEmissiveTex != emissiveTex) {
            m_SSSCachedLitTex = inputLitTex;
            m_SSSCachedEmissiveTex = emissiveTex;

            nvrhi::BindingSetDesc setXDesc;
            setXDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSSCB.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inputLitTex));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_GBufferDepth.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_GBufferNormal.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_GBufferMaterial.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissiveTex));
            m_SSSBindingSetX = dev->createBindingSet(setXDesc, m_SSSBindingLayout.Get());

            nvrhi::BindingSetDesc setYDesc;
            setYDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSSCB.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_SSSTextureX.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_GBufferDepth.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_GBufferNormal.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_GBufferMaterial.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissiveTex));
            m_SSSBindingSetY = dev->createBindingSet(setYDesc, m_SSSBindingLayout.Get());
        }

        if (!m_SSSBindingSetX || !m_SSSBindingSetY) {
            ENG_CORE_WARN("[SSSS] Early return: failed to create SSS binding sets");
            return;
        }

        // ----------------------------------------------------
        // Pass 1: Horizontal Blur (InputLit -> SSSTextureX)
        // ----------------------------------------------------
        cl->setTextureState(inputLitTex, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(m_SSSTextureX.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->commitBarriers();

        SubsurfaceScatteringConstantBufferData cbX{};
        cbX.InvProj = glm::inverse(proj);
        cbX.ScreenParams = glm::vec4(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
        cbX.SSSParams = glm::vec4(radius, depthThreshold, float(m_SSSSamples), 1.0f);
        cbX.Direction = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        cl->writeBuffer(m_SSSCB.Get(), &cbX, sizeof(cbX));

        nvrhi::GraphicsState stateX;
        stateX.setPipeline(m_SSSPipelineX.Get());
        stateX.setFramebuffer(m_SSSFramebufferX.Get());
        stateX.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(width), float(height))
        ));
        stateX.addBindingSet(m_SSSBindingSetX.Get());
        cl->setGraphicsState(stateX);

        nvrhi::DrawArguments args;
        args.setVertexCount(3);
        args.setInstanceCount(1);
        cl->draw(args);
        m_Stats.drawCalls++;

        // ----------------------------------------------------
        // Pass 2: Vertical Blur (SSSTextureX -> TargetFb)
        // ----------------------------------------------------
        cl->setTextureState(m_SSSTextureX.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->commitBarriers();
        SubsurfaceScatteringConstantBufferData cbY{};
        cbY.InvProj = glm::inverse(proj);
        cbY.ScreenParams = glm::vec4(float(width), float(height), 1.0f / float(width), 1.0f / float(height));
        cbY.SSSParams = glm::vec4(radius, depthThreshold, float(m_SSSSamples), 1.0f);
        cbY.Direction = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        cl->writeBuffer(m_SSSCB.Get(), &cbY, sizeof(cbY));

        nvrhi::GraphicsState stateY;
        stateY.setPipeline(m_SSSPipeline.Get());
        stateY.setFramebuffer(targetFb);
        stateY.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(float(width), float(height))
        ));
        stateY.addBindingSet(m_SSSBindingSetY.Get());
        cl->setGraphicsState(stateY);
        cl->draw(args);
        m_Stats.drawCalls++;

        m_Stats.subsurfaceScatteringPass = true;
    }

} // namespace Engivix
