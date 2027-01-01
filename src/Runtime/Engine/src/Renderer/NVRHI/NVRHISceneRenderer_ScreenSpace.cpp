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
#include <vector>

namespace Engivix {

    std::string NVRHISceneRenderer::LoadSSRSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/SSR.hlsl",
            "../EngineContent/Shaders/NVRHI/SSR.hlsl",
            "../../EngineContent/Shaders/NVRHI/SSR.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/SSR.hlsl");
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

        return std::string(EmbeddedShaders::SSR);
    }

    bool NVRHISceneRenderer::InitSSRPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadSSRSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->SSR_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SSR_VS";
            m_Impl->SSR_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSR_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSR_PS";
            m_Impl->SSR_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSRBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSRBlur_PS";
            m_Impl->SSRBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSR_VS || !m_Impl->SSR_PS || !m_Impl->SSRBlur_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile SSR shaders");
            return false;
        }

        if (!m_Impl->SSRBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Lit Scene Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // GBuffer Albedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4)); // GBuffer Material
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5)); // Ray-Traced Reflections Fallback
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_Impl->SSRBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->SSRBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Raw SSR Texture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4)); // GBuffer Material (roughness-aware bilateral blur)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_Impl->SSRBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->SSRBindingLayout && m_Impl->SSRBlurBindingLayout;
    }

    bool NVRHISceneRenderer::CreateSSRResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        nvrhi::ITexture* inDepthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* inNormalTex = m_Impl->GBufferNormal ? m_Impl->GBufferNormal.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* inMaterialTex = m_Impl->GBufferMaterial ? m_Impl->GBufferMaterial.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* inLitTex = m_Impl->DeferredLitTexture ? m_Impl->DeferredLitTexture.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* inRTReflTex = (m_Impl->RayTracingEnabled && m_Impl->RayTracedReflectionsEnabled && m_Impl->RayTracedReflectionsTexture) ? m_Impl->RayTracedReflectionsTexture.Get() : m_Impl->DefaultBlackTexture.Get();

        if (m_Impl->SSRTexture && m_Impl->SSRTexture->getDesc().width == width && m_Impl->SSRTexture->getDesc().height == height &&
            m_Impl->SSRBindingSet && m_Impl->SSRBlurBindingSet &&
            m_Impl->CurrentSSRDepthTex == inDepthTex &&
            m_Impl->CurrentSSRNormalTex == inNormalTex &&
            m_Impl->CurrentSSRMaterialTex == inMaterialTex &&
            m_Impl->CurrentSSRLitTex == inLitTex &&
            m_Impl->CurrentSSRRTReflTex == inRTReflTex)
        {
            return true;
        }

        DestroySSRResources();

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        nvrhi::TextureDesc ssrDesc;
        ssrDesc.width = width;
        ssrDesc.height = height;
        ssrDesc.format = nvrhi::Format::RGBA16_FLOAT;
        ssrDesc.dimension = nvrhi::TextureDimension::Texture2D;
        ssrDesc.isRenderTarget = true;
        ssrDesc.isShaderResource = true;
        ssrDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        ssrDesc.keepInitialState = true;
        ssrDesc.debugName = "NVRHI_SSR_Raw";
        m_Impl->SSRTexture = dev->createTexture(ssrDesc);
        if (!m_Impl->SSRTexture) return false;

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_Impl->SSRTexture.Get());
        m_Impl->SSRFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_Impl->SSRFramebuffer) return false;

        nvrhi::TextureDesc blurDesc = ssrDesc;
        blurDesc.debugName = "NVRHI_SSR_Blurred";
        m_Impl->SSRBlurredTexture = dev->createTexture(blurDesc);
        if (!m_Impl->SSRBlurredTexture) return false;

        nvrhi::FramebufferDesc blurFbDesc;
        blurFbDesc.addColorAttachment(m_Impl->SSRBlurredTexture.Get());
        m_Impl->SSRBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
        if (!m_Impl->SSRBlurredFramebuffer) return false;

        if (!m_Impl->SSRPipeline && m_Impl->SSRFramebuffer && m_Impl->SSRBindingLayout && m_Impl->SSR_VS && m_Impl->SSR_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->SSR_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SSR_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSRBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSRPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->SSRFramebuffer->getFramebufferInfo(),
                0x53535250ULL // "SSRP"
            );
        }

        if (!m_Impl->SSRBlurPipeline && m_Impl->SSRBlurredFramebuffer && m_Impl->SSRBlurBindingLayout && m_Impl->SSR_VS && m_Impl->SSRBlur_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->SSR_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SSRBlur_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSRBlurBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSRBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->SSRBlurredFramebuffer->getFramebufferInfo(),
                0x53535242ULL // "SSRB"
            );
        }

        nvrhi::ITexture* litTex = m_Impl->DeferredLitTexture ? m_Impl->DeferredLitTexture.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* normalTex = m_Impl->GBufferNormal ? m_Impl->GBufferNormal.Get() : m_Impl->DefaultFlatNormalTexture.Get();
        nvrhi::ITexture* albedoTex = m_Impl->GBufferAlbedo ? m_Impl->GBufferAlbedo.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* matTex = m_Impl->GBufferMaterial ? m_Impl->GBufferMaterial.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* rtReflTex = (m_Impl->RayTracingEnabled && m_Impl->RayTracedReflectionsEnabled && m_Impl->RayTracedReflectionsTexture) ? m_Impl->RayTracedReflectionsTexture.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ISampler* pointSamp = m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_Impl->DefaultSampler.Get();

        nvrhi::BindingSetDesc ssrSet;
        ssrSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSRCB.Get()));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, litTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(3, albedoTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(4, matTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(5, rtReflTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        ssrSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_Impl->SSRBindingSet = dev->createBindingSet(ssrSet, m_Impl->SSRBindingLayout.Get());

        nvrhi::BindingSetDesc blurSet;
        blurSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSRCB.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->SSRTexture.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(4, matTex));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_Impl->SSRBlurBindingSet = dev->createBindingSet(blurSet, m_Impl->SSRBlurBindingLayout.Get());

        m_Impl->CurrentSSRDepthTex = inDepthTex;
        m_Impl->CurrentSSRNormalTex = inNormalTex;
        m_Impl->CurrentSSRMaterialTex = inMaterialTex;
        m_Impl->CurrentSSRLitTex = inLitTex;
        m_Impl->CurrentSSRRTReflTex = inRTReflTex;

        return m_Impl->SSRPipeline && m_Impl->SSRBlurPipeline && m_Impl->SSRBindingSet && m_Impl->SSRBlurBindingSet;
    }

    void NVRHISceneRenderer::DestroySSRResources() {
        m_Impl->SSRBindingSet = nullptr;
        m_Impl->SSRBlurBindingSet = nullptr;
        m_Impl->CurrentSSRDepthTex = nullptr;
        m_Impl->CurrentSSRNormalTex = nullptr;
        m_Impl->CurrentSSRMaterialTex = nullptr;
        m_Impl->CurrentSSRLitTex = nullptr;
        m_Impl->CurrentSSRRTReflTex = nullptr;
        m_Impl->SSRBlurBindingSet = nullptr;
        m_Impl->SSRPipeline = nullptr;
        m_Impl->SSRBlurPipeline = nullptr;
        m_Impl->SSRFramebuffer = nullptr;
        m_Impl->SSRTexture = nullptr;
        m_Impl->SSRBlurredFramebuffer = nullptr;
        m_Impl->SSRBlurredTexture = nullptr;
    }

    std::string NVRHISceneRenderer::LoadSSGISource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/SSGI.hlsl",
            "../EngineContent/Shaders/NVRHI/SSGI.hlsl",
            "../../EngineContent/Shaders/NVRHI/SSGI.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/SSGI.hlsl");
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

        return std::string(EmbeddedShaders::SSGI);
    }

    bool NVRHISceneRenderer::InitSSGIPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadSSGISource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->SSGI_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssgiVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SSGI_VS";
            m_Impl->SSGI_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSGI_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssgiPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSGI_PS";
            m_Impl->SSGI_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSGIBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssgiBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSGIBlur_PS";
            m_Impl->SSGIBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSGI_VS || !m_Impl->SSGI_PS || !m_Impl->SSGIBlur_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile SSGI shaders");
            return false;
        }

        if (!m_Impl->SSGIBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Lit Scene Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // GBuffer Albedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_Impl->SSGIBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->SSGIBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Raw SSGI Texture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_Impl->SSGIBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->SSGIBindingLayout && m_Impl->SSGIBlurBindingLayout;
    }

    bool NVRHISceneRenderer::CreateSSGIResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        nvrhi::ITexture* inDepthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* inNormalTex = m_Impl->GBufferNormal ? m_Impl->GBufferNormal.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* inLitTex = m_Impl->DeferredLitTexture ? m_Impl->DeferredLitTexture.Get() : m_Impl->DefaultWhiteTexture.Get();

        if (m_Impl->SSGITexture && m_Impl->SSGITexture->getDesc().width == width && m_Impl->SSGITexture->getDesc().height == height &&
            m_Impl->SSGIBindingSet && m_Impl->SSGIBlurBindingSet &&
            m_Impl->CurrentSSGIDepthTex == inDepthTex &&
            m_Impl->CurrentSSGINormalTex == inNormalTex &&
            m_Impl->CurrentSSGILitTex == inLitTex)
        {
            return true;
        }

        DestroySSGIResources();

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        nvrhi::TextureDesc ssgiDesc;
        ssgiDesc.width = width;
        ssgiDesc.height = height;
        ssgiDesc.format = nvrhi::Format::RGBA16_FLOAT;
        ssgiDesc.dimension = nvrhi::TextureDimension::Texture2D;
        ssgiDesc.isRenderTarget = true;
        ssgiDesc.isShaderResource = true;
        ssgiDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        ssgiDesc.keepInitialState = true;
        ssgiDesc.debugName = "NVRHI_SSGI_Raw";
        m_Impl->SSGITexture = dev->createTexture(ssgiDesc);
        if (!m_Impl->SSGITexture) return false;

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_Impl->SSGITexture.Get());
        m_Impl->SSGIFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_Impl->SSGIFramebuffer) return false;

        nvrhi::TextureDesc blurDesc = ssgiDesc;
        blurDesc.debugName = "NVRHI_SSGI_Blurred";
        m_Impl->SSGIBlurredTexture = dev->createTexture(blurDesc);
        if (!m_Impl->SSGIBlurredTexture) return false;

        nvrhi::FramebufferDesc blurFbDesc;
        blurFbDesc.addColorAttachment(m_Impl->SSGIBlurredTexture.Get());
        m_Impl->SSGIBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
        if (!m_Impl->SSGIBlurredFramebuffer) return false;

        if (!m_Impl->SSGIPipeline && m_Impl->SSGIFramebuffer && m_Impl->SSGIBindingLayout && m_Impl->SSGI_VS && m_Impl->SSGI_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->SSGI_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SSGI_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSGIBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSGIPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->SSGIFramebuffer->getFramebufferInfo(),
                0x53534749ULL // "SSGI"
            );
        }

        if (!m_Impl->SSGIBlurPipeline && m_Impl->SSGIBlurredFramebuffer && m_Impl->SSGIBlurBindingLayout && m_Impl->SSGI_VS && m_Impl->SSGIBlur_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->SSGI_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SSGIBlur_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSGIBlurBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSGIBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->SSGIBlurredFramebuffer->getFramebufferInfo(),
                0x53474942ULL // "SGIB"
            );
        }

        nvrhi::ITexture* litTex = m_Impl->DeferredLitTexture ? m_Impl->DeferredLitTexture.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* normalTex = m_Impl->GBufferNormal ? m_Impl->GBufferNormal.Get() : m_Impl->DefaultFlatNormalTexture.Get();
        nvrhi::ITexture* albedoTex = m_Impl->GBufferAlbedo ? m_Impl->GBufferAlbedo.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ISampler* pointSamp = m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_Impl->DefaultSampler.Get();

        nvrhi::BindingSetDesc ssgiSet;
        ssgiSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSGICB.Get()));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, litTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(3, albedoTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        ssgiSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_Impl->SSGIBindingSet = dev->createBindingSet(ssgiSet, m_Impl->SSGIBindingLayout.Get());

        nvrhi::BindingSetDesc blurSet;
        blurSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSGICB.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->SSGITexture.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_Impl->SSGIBlurBindingSet = dev->createBindingSet(blurSet, m_Impl->SSGIBlurBindingLayout.Get());

        m_Impl->CurrentSSGIDepthTex = inDepthTex;
        m_Impl->CurrentSSGINormalTex = inNormalTex;
        m_Impl->CurrentSSGILitTex = inLitTex;

        return m_Impl->SSGIPipeline && m_Impl->SSGIBlurPipeline && m_Impl->SSGIBindingSet && m_Impl->SSGIBlurBindingSet;
    }

    void NVRHISceneRenderer::DestroySSGIResources() {
        m_Impl->SSGIBindingSet = nullptr;
        m_Impl->SSGIBlurBindingSet = nullptr;
        m_Impl->CurrentSSGIDepthTex = nullptr;
        m_Impl->CurrentSSGINormalTex = nullptr;
        m_Impl->CurrentSSGILitTex = nullptr;
        m_Impl->SSGIBlurBindingSet = nullptr;
        m_Impl->SSGIPipeline = nullptr;
        m_Impl->SSGIBlurPipeline = nullptr;
        m_Impl->SSGIFramebuffer = nullptr;
        m_Impl->SSGITexture = nullptr;
        m_Impl->SSGIBlurredFramebuffer = nullptr;
        m_Impl->SSGIBlurredTexture = nullptr;
    }

    bool NVRHISceneRenderer::InitSSRCombinePipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadSSRSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->SSR_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SSR_VS";
            m_Impl->SSR_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSRCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrSSGICombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSRCombine_PS";
            m_Impl->SSRCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSR_VS || !m_Impl->SSRCombine_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile SSRCombine shaders");
            return false;
        }

        if (!m_Impl->SSRCombineBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Lit scene color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // SSR Blurred
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // SSGI Blurred
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // Albedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4)); // Ray-Traced Reflections
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_Impl->SSRCombineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->SSRCombineBindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateSSRCombineResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFb) {
        if (width == 0 || height == 0) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_Impl->DeferredLitTexture || m_Impl->DeferredLitTexture->getDesc().width != width || m_Impl->DeferredLitTexture->getDesc().height != height) {
            m_Impl->DeferredLitFramebuffer = nullptr;
            m_Impl->DeferredLitTexture = nullptr;
            m_Impl->SSRCombineBindingSet = nullptr;

            nvrhi::TextureDesc litDesc;
            litDesc.width = width;
            litDesc.height = height;
            litDesc.format = nvrhi::Format::RGBA16_FLOAT;
            litDesc.dimension = nvrhi::TextureDimension::Texture2D;
            litDesc.isRenderTarget = true;
            litDesc.isShaderResource = true;
            litDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            litDesc.keepInitialState = true;
            litDesc.debugName = "NVRHI_DeferredLitTexture";
            m_Impl->DeferredLitTexture = dev->createTexture(litDesc);
            if (!m_Impl->DeferredLitTexture) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_Impl->DeferredLitTexture.Get());
            m_Impl->DeferredLitFramebuffer = dev->createFramebuffer(fbDesc);
            if (!m_Impl->DeferredLitFramebuffer) return false;
        }

        if (!targetFb) {
            targetFb = (m_Impl->PostProcessingEnabled && m_Impl->HDRSceneFramebuffer) ? m_Impl->HDRSceneFramebuffer.Get() : nullptr;
        }
        if (!targetFb) return false;

        if (!m_Impl->SSRCombinePipeline && targetFb && m_Impl->SSRCombineBindingLayout && m_Impl->SSR_VS && m_Impl->SSRCombine_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->SSR_VS.Get());
            pipeDesc.setPixelShader(m_Impl->SSRCombine_PS.Get());
            pipeDesc.addBindingLayout(m_Impl->SSRCombineBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->SSRCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                targetFb->getFramebufferInfo(),
                0x5352434DULL // "SRCM"
            );
        }

        nvrhi::ITexture* ssrTex = m_Impl->SSRBlurredTexture ? m_Impl->SSRBlurredTexture.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ITexture* ssgiTex = m_Impl->SSGIBlurredTexture ? m_Impl->SSGIBlurredTexture.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ITexture* albedoTex = m_Impl->GBufferAlbedo ? m_Impl->GBufferAlbedo.Get() : m_Impl->DefaultWhiteTexture.Get();
        nvrhi::ITexture* rtReflTex = (m_Impl->RayTracingEnabled && m_Impl->RayTracedReflectionsEnabled && m_Impl->RayTracedReflectionsTexture) ? m_Impl->RayTracedReflectionsTexture.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ISampler* pointSamp = m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_Impl->DefaultSampler.Get();

        if (!m_Impl->SSRCombineBindingSet ||
            m_Impl->CachedSSRCombineDeferredLitTex != m_Impl->DeferredLitTexture.Get() ||
            m_Impl->CachedSSRCombineSSRTex != ssrTex ||
            m_Impl->CachedSSRCombineSSGITex != ssgiTex ||
            m_Impl->CachedSSRCombineAlbedoTex != albedoTex ||
            m_Impl->CachedSSRCombineRTReflectionsTex != rtReflTex)
        {
            m_Impl->CachedSSRCombineDeferredLitTex = m_Impl->DeferredLitTexture.Get();
            m_Impl->CachedSSRCombineSSRTex = ssrTex;
            m_Impl->CachedSSRCombineSSGITex = ssgiTex;
            m_Impl->CachedSSRCombineAlbedoTex = albedoTex;
            m_Impl->CachedSSRCombineRTReflectionsTex = rtReflTex;

            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SSRCombineCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->DeferredLitTexture.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, ssrTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(2, ssgiTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(3, albedoTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(4, rtReflTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            m_Impl->SSRCombineBindingSet = dev->createBindingSet(set, m_Impl->SSRCombineBindingLayout.Get());
        }

        return m_Impl->SSRCombinePipeline && m_Impl->SSRCombineBindingSet;
    }

    void NVRHISceneRenderer::DestroySSRCombineResources() {
        m_Impl->SSRCombineBindingSet = nullptr;
        m_Impl->SSRCombinePipeline = nullptr;
        m_Impl->DeferredLitFramebuffer = nullptr;
        m_Impl->DeferredLitTexture = nullptr;
        m_Impl->CachedSSRCombineDeferredLitTex = nullptr;
        m_Impl->CachedSSRCombineSSRTex = nullptr;
        m_Impl->CachedSSRCombineSSGITex = nullptr;
        m_Impl->CachedSSRCombineAlbedoTex = nullptr;
        m_Impl->CachedSSRCombineRTReflectionsTex = nullptr;
    }


} // namespace Engivix
