#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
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

        if (!m_Impl->DefaultSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
            m_Impl->DefaultSampler = dev->createSampler(sDesc);
        }

        if (!m_Impl->SSSCB) {
            m_Impl->SSSCB = NVRHIContext::Get().CreateConstantBuffer(
                sizeof(SubsurfaceScatteringConstantBufferData),
                "NVRHI_SSS_CB",
                true
            );
            if (!m_Impl->SSSCB) return false;
        }

        if (!m_Impl->SSSBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4));
            m_Impl->SSSBindingLayout = CreateBindingLayout(dev, layoutDesc);
            if (!m_Impl->SSSBindingLayout) return false;
        }

        if (!m_Impl->SSS_VS) {
            std::string source = LoadSSSSource();
            if (source.empty()) source = LoadDeferredShadingSource();
            if (!source.empty()) {
                ShaderCompileOptions vsOpts;
                vsOpts.source = source;
                vsOpts.entryPoint = "fullscreenVS";
                vsOpts.stage = nvrhi::ShaderType::Vertex;
                vsOpts.targetBackend = NVRHIContext::GetBackend();
                vsOpts.debugName = "SSS_FullscreenVS";
                m_Impl->SSS_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, vsOpts);
            }
            if (!m_Impl->SSS_VS && m_Impl->FullscreenVS) {
                m_Impl->SSS_VS = m_Impl->FullscreenVS;
            }
        }
        if (!m_Impl->FullscreenVS && m_Impl->SSS_VS) {
            m_Impl->FullscreenVS = m_Impl->SSS_VS;
        }

        if (!m_Impl->SSS_PS) {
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

            m_Impl->SSS_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, psOpts);
            if (!m_Impl->SSS_PS) return false;
        }

        return true;
    }

    bool NVRHISceneRenderer::CreateSSSResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_Impl->SSSTextureX || m_Impl->SSSTextureX->getDesc().width != width || m_Impl->SSSTextureX->getDesc().height != height) {
            m_Impl->SSSFramebufferX = nullptr;
            m_Impl->SSSTextureX = nullptr;
            m_Impl->SSSBindingSetX = nullptr;
            m_Impl->SSSBindingSetY = nullptr;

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
            m_Impl->SSSTextureX = dev->createTexture(desc);
            if (!m_Impl->SSSTextureX) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_Impl->SSSTextureX.Get());
            m_Impl->SSSFramebufferX = dev->createFramebuffer(fbDesc);
            if (!m_Impl->SSSFramebufferX) return false;
        }

        // Release unused m_SSSTextureY / m_SSSFramebufferY (Pass 2 renders directly into targetFb)
        m_Impl->SSSFramebufferY = nullptr;
        m_Impl->SSSTextureY = nullptr;

        auto vs = m_Impl->SSS_VS ? m_Impl->SSS_VS.Get() : m_Impl->FullscreenVS.Get();
        if (!m_Impl->SSSPipelineX && m_Impl->SSSFramebufferX && vs && m_Impl->SSS_PS && m_Impl->SSSBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(vs);
            pipeDesc.setPixelShader(m_Impl->SSS_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSSBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSSPipelineX = dev->createGraphicsPipeline(pipeDesc, m_Impl->SSSFramebufferX.Get());
        }

        return true;
    }

    void NVRHISceneRenderer::DestroySSSResources() {
        m_Impl->SSSTextureX = nullptr;
        m_Impl->SSSTextureY = nullptr;
        m_Impl->SSSFramebufferX = nullptr;
        m_Impl->SSSFramebufferY = nullptr;
        m_Impl->SSSBindingSetX = nullptr;
        m_Impl->SSSBindingSetY = nullptr;
        m_Impl->SSSCachedLitTex = nullptr;
        m_Impl->SSSCachedEmissiveTex = nullptr;
        m_Impl->SSSCB = nullptr;
        m_Impl->SSS_VS = nullptr;
        m_Impl->SSS_PS = nullptr;
        m_Impl->SSSPipeline = nullptr;
        m_Impl->SSSPipelineX = nullptr;
        m_Impl->SSSBindingLayout = nullptr;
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
        if (!cl || !inputLitTex || !targetFb || !m_Impl->GBufferDepth || !m_Impl->GBufferNormal || !m_Impl->GBufferMaterial || width == 0 || height == 0) {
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
        auto vs = m_Impl->SSS_VS ? m_Impl->SSS_VS.Get() : m_Impl->FullscreenVS.Get();
        if (!dev || !m_Impl->SSSCB || !m_Impl->SSSBindingLayout || !m_Impl->SSS_PS || !vs) {
            ENG_CORE_WARN("[SSSS] Early return: missing CB, layout, PS or VS");
            return;
        }

        if (!m_Impl->SSSPipelineX) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(vs);
            pipeDesc.setPixelShader(m_Impl->SSS_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSSBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSSPipelineX = dev->createGraphicsPipeline(pipeDesc, m_Impl->SSSFramebufferX.Get());
            if (!m_Impl->SSSPipelineX) {
                ENG_CORE_WARN("[SSSS] Early return: failed to create m_Impl->SSSPipelineX");
                return;
            }
        }

        if (!m_Impl->SSSPipeline || !(m_Impl->CurrentSSSFbInfo == targetFb->getFramebufferInfo())) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(vs);
            pipeDesc.setPixelShader(m_Impl->SSS_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSSBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.blendState.targets[0].setBlendEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSSPipeline = dev->createGraphicsPipeline(pipeDesc, targetFb);
            if (!m_Impl->SSSPipeline) {
                ENG_CORE_WARN("[SSSS] Early return: failed to create m_Impl->SSSPipeline for targetFb");
                return;
            }
            m_Impl->CurrentSSSFbInfo = targetFb->getFramebufferInfo();
        }

        nvrhi::ITexture* emissiveTex = m_Impl->GBufferEmissive ? m_Impl->GBufferEmissive.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ISampler* sampler = m_Impl->DefaultSampler.Get();

        if (!m_Impl->SSSBindingSetX || !m_Impl->SSSBindingSetY || m_Impl->SSSCachedLitTex != inputLitTex || m_Impl->SSSCachedEmissiveTex != emissiveTex) {
            m_Impl->SSSCachedLitTex = inputLitTex;
            m_Impl->SSSCachedEmissiveTex = emissiveTex;

            nvrhi::BindingSetDesc setXDesc;
            setXDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSSCB.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inputLitTex));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->GBufferDepth.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->GBufferNormal.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Impl->GBufferMaterial.Get()));
            setXDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissiveTex));
            m_Impl->SSSBindingSetX = dev->createBindingSet(setXDesc, m_Impl->SSSBindingLayout.Get());

            nvrhi::BindingSetDesc setYDesc;
            setYDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSSCB.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Sampler(0, sampler));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->SSSTextureX.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->GBufferDepth.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, m_Impl->GBufferNormal.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, m_Impl->GBufferMaterial.Get()));
            setYDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissiveTex));
            m_Impl->SSSBindingSetY = dev->createBindingSet(setYDesc, m_Impl->SSSBindingLayout.Get());
        }

        if (!m_Impl->SSSBindingSetX || !m_Impl->SSSBindingSetY) {
            ENG_CORE_WARN("[SSSS] Early return: failed to create SSS binding sets");
            return;
        }

        // ----------------------------------------------------
        // Pass 1: Horizontal Blur (InputLit -> SSSTextureX)
        // ----------------------------------------------------
        cl->setTextureState(inputLitTex, nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        cl->setTextureState(m_Impl->SSSTextureX.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        cl->commitBarriers();

        const float wF = static_cast<float>(std::max(width, 1u));
        const float hF = static_cast<float>(std::max(height, 1u));

        SubsurfaceScatteringConstantBufferData cbX{};
        cbX.InvProj = glm::inverse(proj);
        cbX.ScreenParams = glm::vec4(wF, hF, 1.0f / wF, 1.0f / hF);
        cbX.SSSParams = glm::vec4(radius, depthThreshold, static_cast<float>(m_Impl->SSSSamples), 1.0f);
        cbX.Direction = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
        cl->writeBuffer(m_Impl->SSSCB.Get(), &cbX, sizeof(cbX));

        nvrhi::GraphicsState stateX;
        stateX.setPipeline(m_Impl->SSSPipelineX.Get());
        stateX.setFramebuffer(m_Impl->SSSFramebufferX.Get());
        stateX.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(wF, hF)
        ));
        stateX.addBindingSet(m_Impl->SSSBindingSetX.Get());
        cl->setGraphicsState(stateX);

        nvrhi::DrawArguments args;
        args.setVertexCount(3);
        args.setInstanceCount(1);
        cl->draw(args);
        m_Impl->Stats.drawCalls++;

        // ----------------------------------------------------
        // Pass 2: Vertical Blur (SSSTextureX -> TargetFb)
        // ----------------------------------------------------
        cl->setTextureState(m_Impl->SSSTextureX.Get(), nvrhi::AllSubresources, nvrhi::ResourceStates::ShaderResource);
        if (!targetFb->getDesc().colorAttachments.empty() && targetFb->getDesc().colorAttachments[0].texture) {
            cl->setTextureState(targetFb->getDesc().colorAttachments[0].texture, nvrhi::AllSubresources, nvrhi::ResourceStates::RenderTarget);
        }
        cl->commitBarriers();
        SubsurfaceScatteringConstantBufferData cbY = cbX;
        cbY.Direction = glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
        cl->writeBuffer(m_Impl->SSSCB.Get(), &cbY, sizeof(cbY));

        nvrhi::GraphicsState stateY;
        stateY.setPipeline(m_Impl->SSSPipeline.Get());
        stateY.setFramebuffer(targetFb);
        stateY.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
            nvrhi::Viewport(wF, hF)
        ));
        stateY.addBindingSet(m_Impl->SSSBindingSetY.Get());
        cl->setGraphicsState(stateY);
        cl->draw(args);
        m_Impl->Stats.drawCalls++;

        m_Impl->Stats.subsurfaceScatteringPass = true;
    }

} // namespace Engivix
