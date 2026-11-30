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

        if (!m_SSR_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SSR_VS";
            m_SSR_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSR_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSR_PS";
            m_SSR_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSRBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSRBlur_PS";
            m_SSRBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSR_VS || !m_SSR_PS || !m_SSRBlur_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile SSR shaders");
            return false;
        }

        if (!m_SSRBindingLayout) {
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
            m_SSRBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_SSRBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Raw SSR Texture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_SSRBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_SSRBindingLayout && m_SSRBlurBindingLayout;
    }

    bool NVRHISceneRenderer::CreateSSRResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        nvrhi::ITexture* inDepthTex = m_GBufferDepth ? m_GBufferDepth.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* inNormalTex = m_GBufferNormal ? m_GBufferNormal.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* inMaterialTex = m_GBufferMaterial ? m_GBufferMaterial.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* inLitTex = m_DeferredLitTexture ? m_DeferredLitTexture.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* inRTReflTex = (m_RayTracingEnabled && m_RayTracedReflectionsEnabled && m_RayTracedReflectionsTexture) ? m_RayTracedReflectionsTexture.Get() : m_DefaultBlackTexture.Get();

        if (m_SSRTexture && m_SSRTexture->getDesc().width == width && m_SSRTexture->getDesc().height == height &&
            m_SSRBindingSet && m_SSRBlurBindingSet &&
            m_CurrentSSRDepthTex == inDepthTex &&
            m_CurrentSSRNormalTex == inNormalTex &&
            m_CurrentSSRMaterialTex == inMaterialTex &&
            m_CurrentSSRLitTex == inLitTex &&
            m_CurrentSSRRTReflTex == inRTReflTex)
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
        m_SSRTexture = dev->createTexture(ssrDesc);
        if (!m_SSRTexture) return false;

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_SSRTexture.Get());
        m_SSRFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_SSRFramebuffer) return false;

        nvrhi::TextureDesc blurDesc = ssrDesc;
        blurDesc.debugName = "NVRHI_SSR_Blurred";
        m_SSRBlurredTexture = dev->createTexture(blurDesc);
        if (!m_SSRBlurredTexture) return false;

        nvrhi::FramebufferDesc blurFbDesc;
        blurFbDesc.addColorAttachment(m_SSRBlurredTexture.Get());
        m_SSRBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
        if (!m_SSRBlurredFramebuffer) return false;

        if (!m_SSRPipeline && m_SSRFramebuffer && m_SSRBindingLayout && m_SSR_VS && m_SSR_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_SSR_VS.Get());
            pipeDesc.setPixelShader(m_SSR_PS.Get());
            pipeDesc.addBindingLayout(m_SSRBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSRPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_SSRFramebuffer->getFramebufferInfo(),
                0x53535250ULL // "SSRP"
            );
        }

        if (!m_SSRBlurPipeline && m_SSRBlurredFramebuffer && m_SSRBlurBindingLayout && m_SSR_VS && m_SSRBlur_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_SSR_VS.Get());
            pipeDesc.setPixelShader(m_SSRBlur_PS.Get());
            pipeDesc.addBindingLayout(m_SSRBlurBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSRBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_SSRBlurredFramebuffer->getFramebufferInfo(),
                0x53535242ULL // "SSRB"
            );
        }

        nvrhi::ITexture* litTex = m_DeferredLitTexture ? m_DeferredLitTexture.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* normalTex = m_GBufferNormal ? m_GBufferNormal.Get() : m_DefaultFlatNormalTexture.Get();
        nvrhi::ITexture* albedoTex = m_GBufferAlbedo ? m_GBufferAlbedo.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* matTex = m_GBufferMaterial ? m_GBufferMaterial.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* rtReflTex = (m_RayTracingEnabled && m_RayTracedReflectionsEnabled && m_RayTracedReflectionsTexture) ? m_RayTracedReflectionsTexture.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ISampler* pointSamp = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();

        nvrhi::BindingSetDesc ssrSet;
        ssrSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSRCB.Get()));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, litTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(3, albedoTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(4, matTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Texture_SRV(5, rtReflTex));
        ssrSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        ssrSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_SSRBindingSet = dev->createBindingSet(ssrSet, m_SSRBindingLayout.Get());

        nvrhi::BindingSetDesc blurSet;
        blurSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSRCB.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_SSRTexture.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_SSRBlurBindingSet = dev->createBindingSet(blurSet, m_SSRBlurBindingLayout.Get());

        m_CurrentSSRDepthTex = inDepthTex;
        m_CurrentSSRNormalTex = inNormalTex;
        m_CurrentSSRMaterialTex = inMaterialTex;
        m_CurrentSSRLitTex = inLitTex;
        m_CurrentSSRRTReflTex = inRTReflTex;

        return m_SSRPipeline && m_SSRBlurPipeline && m_SSRBindingSet && m_SSRBlurBindingSet;
    }

    void NVRHISceneRenderer::DestroySSRResources() {
        m_SSRBindingSet = nullptr;
        m_SSRBlurBindingSet = nullptr;
        m_CurrentSSRDepthTex = nullptr;
        m_CurrentSSRNormalTex = nullptr;
        m_CurrentSSRMaterialTex = nullptr;
        m_CurrentSSRLitTex = nullptr;
        m_CurrentSSRRTReflTex = nullptr;
        m_SSRBlurBindingSet = nullptr;
        m_SSRPipeline = nullptr;
        m_SSRBlurPipeline = nullptr;
        m_SSRFramebuffer = nullptr;
        m_SSRTexture = nullptr;
        m_SSRBlurredFramebuffer = nullptr;
        m_SSRBlurredTexture = nullptr;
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

        if (!m_SSGI_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssgiVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SSGI_VS";
            m_SSGI_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSGI_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssgiPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSGI_PS";
            m_SSGI_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSGIBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssgiBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSGIBlur_PS";
            m_SSGIBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSGI_VS || !m_SSGI_PS || !m_SSGIBlur_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile SSGI shaders");
            return false;
        }

        if (!m_SSGIBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Lit Scene Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // GBuffer Albedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_SSGIBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_SSGIBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Raw SSGI Texture
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // GBuffer Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // GBuffer Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point clamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear clamp
            m_SSGIBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_SSGIBindingLayout && m_SSGIBlurBindingLayout;
    }

    bool NVRHISceneRenderer::CreateSSGIResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        nvrhi::ITexture* inDepthTex = m_GBufferDepth ? m_GBufferDepth.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* inNormalTex = m_GBufferNormal ? m_GBufferNormal.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* inLitTex = m_DeferredLitTexture ? m_DeferredLitTexture.Get() : m_DefaultWhiteTexture.Get();

        if (m_SSGITexture && m_SSGITexture->getDesc().width == width && m_SSGITexture->getDesc().height == height &&
            m_SSGIBindingSet && m_SSGIBlurBindingSet &&
            m_CurrentSSGIDepthTex == inDepthTex &&
            m_CurrentSSGINormalTex == inNormalTex &&
            m_CurrentSSGILitTex == inLitTex)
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
        m_SSGITexture = dev->createTexture(ssgiDesc);
        if (!m_SSGITexture) return false;

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_SSGITexture.Get());
        m_SSGIFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_SSGIFramebuffer) return false;

        nvrhi::TextureDesc blurDesc = ssgiDesc;
        blurDesc.debugName = "NVRHI_SSGI_Blurred";
        m_SSGIBlurredTexture = dev->createTexture(blurDesc);
        if (!m_SSGIBlurredTexture) return false;

        nvrhi::FramebufferDesc blurFbDesc;
        blurFbDesc.addColorAttachment(m_SSGIBlurredTexture.Get());
        m_SSGIBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
        if (!m_SSGIBlurredFramebuffer) return false;

        if (!m_SSGIPipeline && m_SSGIFramebuffer && m_SSGIBindingLayout && m_SSGI_VS && m_SSGI_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_SSGI_VS.Get());
            pipeDesc.setPixelShader(m_SSGI_PS.Get());
            pipeDesc.addBindingLayout(m_SSGIBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSGIPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_SSGIFramebuffer->getFramebufferInfo(),
                0x53534749ULL // "SSGI"
            );
        }

        if (!m_SSGIBlurPipeline && m_SSGIBlurredFramebuffer && m_SSGIBlurBindingLayout && m_SSGI_VS && m_SSGIBlur_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_SSGI_VS.Get());
            pipeDesc.setPixelShader(m_SSGIBlur_PS.Get());
            pipeDesc.addBindingLayout(m_SSGIBlurBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSGIBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_SSGIBlurredFramebuffer->getFramebufferInfo(),
                0x53474942ULL // "SGIB"
            );
        }

        nvrhi::ITexture* litTex = m_DeferredLitTexture ? m_DeferredLitTexture.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* normalTex = m_GBufferNormal ? m_GBufferNormal.Get() : m_DefaultFlatNormalTexture.Get();
        nvrhi::ITexture* albedoTex = m_GBufferAlbedo ? m_GBufferAlbedo.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ISampler* pointSamp = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();

        nvrhi::BindingSetDesc ssgiSet;
        ssgiSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSGICB.Get()));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, litTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Texture_SRV(3, albedoTex));
        ssgiSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        ssgiSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_SSGIBindingSet = dev->createBindingSet(ssgiSet, m_SSGIBindingLayout.Get());

        nvrhi::BindingSetDesc blurSet;
        blurSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSGICB.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_SSGITexture.Get()));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
        blurSet.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
        blurSet.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
        m_SSGIBlurBindingSet = dev->createBindingSet(blurSet, m_SSGIBlurBindingLayout.Get());

        m_CurrentSSGIDepthTex = inDepthTex;
        m_CurrentSSGINormalTex = inNormalTex;
        m_CurrentSSGILitTex = inLitTex;

        return m_SSGIPipeline && m_SSGIBlurPipeline && m_SSGIBindingSet && m_SSGIBlurBindingSet;
    }

    void NVRHISceneRenderer::DestroySSGIResources() {
        m_SSGIBindingSet = nullptr;
        m_SSGIBlurBindingSet = nullptr;
        m_CurrentSSGIDepthTex = nullptr;
        m_CurrentSSGINormalTex = nullptr;
        m_CurrentSSGILitTex = nullptr;
        m_SSGIBlurBindingSet = nullptr;
        m_SSGIPipeline = nullptr;
        m_SSGIBlurPipeline = nullptr;
        m_SSGIFramebuffer = nullptr;
        m_SSGITexture = nullptr;
        m_SSGIBlurredFramebuffer = nullptr;
        m_SSGIBlurredTexture = nullptr;
    }

    bool NVRHISceneRenderer::InitSSRCombinePipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadSSRSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_SSR_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "SSR_VS";
            m_SSR_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSRCombine_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssrSSGICombinePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "SSRCombine_PS";
            m_SSRCombine_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSR_VS || !m_SSRCombine_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile SSRCombine shaders");
            return false;
        }

        if (!m_SSRCombineBindingLayout) {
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
            m_SSRCombineBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_SSRCombineBindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateSSRCombineResources(uint32_t width, uint32_t height, nvrhi::IFramebuffer* targetFb) {
        if (width == 0 || height == 0) return false;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_DeferredLitTexture || m_DeferredLitTexture->getDesc().width != width || m_DeferredLitTexture->getDesc().height != height) {
            m_DeferredLitFramebuffer = nullptr;
            m_DeferredLitTexture = nullptr;
            m_SSRCombineBindingSet = nullptr;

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
            m_DeferredLitTexture = dev->createTexture(litDesc);
            if (!m_DeferredLitTexture) return false;

            nvrhi::FramebufferDesc fbDesc;
            fbDesc.addColorAttachment(m_DeferredLitTexture.Get());
            m_DeferredLitFramebuffer = dev->createFramebuffer(fbDesc);
            if (!m_DeferredLitFramebuffer) return false;
        }

        if (!targetFb) {
            targetFb = (m_PostProcessingEnabled && m_HDRSceneFramebuffer) ? m_HDRSceneFramebuffer.Get() : nullptr;
        }
        if (!targetFb) return false;

        if (!m_SSRCombinePipeline && targetFb && m_SSRCombineBindingLayout && m_SSR_VS && m_SSRCombine_PS) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_SSR_VS.Get());
            pipeDesc.setPixelShader(m_SSRCombine_PS.Get());
            pipeDesc.addBindingLayout(m_SSRCombineBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_SSRCombinePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                targetFb->getFramebufferInfo(),
                0x5352434DULL // "SRCM"
            );
        }

        nvrhi::ITexture* ssrTex = m_SSRBlurredTexture ? m_SSRBlurredTexture.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ITexture* ssgiTex = m_SSGIBlurredTexture ? m_SSGIBlurredTexture.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ITexture* albedoTex = m_GBufferAlbedo ? m_GBufferAlbedo.Get() : m_DefaultWhiteTexture.Get();
        nvrhi::ITexture* rtReflTex = (m_RayTracingEnabled && m_RayTracedReflectionsEnabled && m_RayTracedReflectionsTexture) ? m_RayTracedReflectionsTexture.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ISampler* pointSamp = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();

        if (!m_SSRCombineBindingSet ||
            m_CachedSSRCombineDeferredLitTex != m_DeferredLitTexture.Get() ||
            m_CachedSSRCombineSSRTex != ssrTex ||
            m_CachedSSRCombineSSGITex != ssgiTex ||
            m_CachedSSRCombineAlbedoTex != albedoTex ||
            m_CachedSSRCombineRTReflectionsTex != rtReflTex)
        {
            m_CachedSSRCombineDeferredLitTex = m_DeferredLitTexture.Get();
            m_CachedSSRCombineSSRTex = ssrTex;
            m_CachedSSRCombineSSGITex = ssgiTex;
            m_CachedSSRCombineAlbedoTex = albedoTex;
            m_CachedSSRCombineRTReflectionsTex = rtReflTex;

            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SSRCombineCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_DeferredLitTexture.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, ssrTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(2, ssgiTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(3, albedoTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(4, rtReflTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            m_SSRCombineBindingSet = dev->createBindingSet(set, m_SSRCombineBindingLayout.Get());
        }

        return m_SSRCombinePipeline && m_SSRCombineBindingSet;
    }

    void NVRHISceneRenderer::DestroySSRCombineResources() {
        m_SSRCombineBindingSet = nullptr;
        m_SSRCombinePipeline = nullptr;
        m_DeferredLitFramebuffer = nullptr;
        m_DeferredLitTexture = nullptr;
        m_CachedSSRCombineDeferredLitTex = nullptr;
        m_CachedSSRCombineSSRTex = nullptr;
        m_CachedSSRCombineSSGITex = nullptr;
        m_CachedSSRCombineAlbedoTex = nullptr;
        m_CachedSSRCombineRTReflectionsTex = nullptr;
    }


} // namespace Engivix
