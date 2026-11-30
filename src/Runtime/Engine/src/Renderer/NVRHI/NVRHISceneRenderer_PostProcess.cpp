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
#include <cmath>
#include <algorithm>

namespace Engivix {

    bool NVRHISceneRenderer::InitPostProcessPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadPostProcessSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_PostProcessVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "postProcessVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_VS";
            m_PostProcessVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_BloomDownsamplePS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomDownsamplePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomDownsamplePS";
            m_BloomDownsamplePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_BloomUpsamplePS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomUpsamplePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomUpsamplePS";
            m_BloomUpsamplePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_CompositePS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "compositePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_CompositePS";
            m_CompositePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_BloomDownsampleCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomDownsampleCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomDownsampleCS";
            m_BloomDownsampleCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_BloomUpsampleCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomUpsampleCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomUpsampleCS";
            m_BloomUpsampleCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_PostProcessVS || !m_BloomDownsamplePS || !m_BloomUpsamplePS || !m_CompositePS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile post-process raster shaders");
            return false;
        }

        if (!m_BloomDownsampleBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_BloomDownsampleBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_BloomUpsampleBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_BloomUpsampleBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_CompositeBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_CompositeBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_BloomDownsampleComputeBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_BloomDownsampleComputeBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_BloomDownsampleComputePipeline && m_BloomDownsampleCS && m_BloomDownsampleComputeBindingLayout) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_BloomDownsampleCS.Get());
            cpDesc.addBindingLayout(m_BloomDownsampleComputeBindingLayout.Get());
            m_BloomDownsampleComputePipeline = dev->createComputePipeline(cpDesc);
        }

        if (!m_BloomUpsampleComputeBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_BloomUpsampleComputeBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_BloomUpsampleComputePipeline && m_BloomUpsampleCS && m_BloomUpsampleComputeBindingLayout) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_BloomUpsampleCS.Get());
            cpDesc.addBindingLayout(m_BloomUpsampleComputeBindingLayout.Get());
            m_BloomUpsampleComputePipeline = dev->createComputePipeline(cpDesc);
        }

        return true;
    }

    bool NVRHISceneRenderer::CreatePostProcessResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        if (m_HDRSceneWidth == width && m_HDRSceneHeight == height && m_HDRSceneFramebuffer != nullptr) {
            return true;
        }

        DestroyPostProcessResources();

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        m_HDRSceneWidth = width;
        m_HDRSceneHeight = height;

        // 1. HDR Scene Color Texture & Framebuffer
        nvrhi::TextureDesc hdrDesc;
        hdrDesc.width = width;
        hdrDesc.height = height;
        hdrDesc.format = nvrhi::Format::RGBA16_FLOAT;
        hdrDesc.dimension = nvrhi::TextureDimension::Texture2D;
        hdrDesc.isRenderTarget = true;
        hdrDesc.isShaderResource = true;
        hdrDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        hdrDesc.keepInitialState = true;
        hdrDesc.debugName = "NVRHI_HDRSceneColor";
        m_HDRSceneColorTexture = dev->createTexture(hdrDesc);
        if (!m_HDRSceneColorTexture) return false;

        nvrhi::TextureDesc depthDesc;
        depthDesc.width = width;
        depthDesc.height = height;
        depthDesc.format = nvrhi::Format::D32;
        depthDesc.dimension = nvrhi::TextureDimension::Texture2D;
        depthDesc.isRenderTarget = true;
        depthDesc.isShaderResource = true;
        depthDesc.isTypeless = true;
        depthDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        depthDesc.keepInitialState = true;
        depthDesc.debugName = "NVRHI_HDRSceneDepth";
        m_HDRSceneDepthTexture = dev->createTexture(depthDesc);

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_HDRSceneColorTexture.Get());
        if (m_RenderPath == NVRHIRenderPath::Forward && m_HDRSceneDepthTexture) {
            fbDesc.setDepthAttachment(m_HDRSceneDepthTexture.Get());
        }
        m_HDRSceneFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_HDRSceneFramebuffer) return false;

        // 2. 5-Mip Bloom Pyramid Textures & Framebuffers
        for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
            uint32_t mipW = std::max(1u, (width / 2) >> i);
            uint32_t mipH = std::max(1u, (height / 2) >> i);

            nvrhi::TextureDesc downDesc;
            downDesc.width = mipW;
            downDesc.height = mipH;
            downDesc.format = nvrhi::Format::RGBA16_FLOAT;
            downDesc.dimension = nvrhi::TextureDimension::Texture2D;
            downDesc.isRenderTarget = true;
            downDesc.isShaderResource = true;
            downDesc.isUAV = true;
            downDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            downDesc.keepInitialState = true;
            downDesc.debugName = "NVRHI_BloomDown_" + std::to_string(i);
            m_BloomDownTextures[i] = dev->createTexture(downDesc);

            nvrhi::FramebufferDesc downFb;
            downFb.addColorAttachment(m_BloomDownTextures[i].Get());
            m_BloomDownFramebuffers[i] = dev->createFramebuffer(downFb);

            nvrhi::TextureDesc upDesc;
            upDesc.width = mipW;
            upDesc.height = mipH;
            upDesc.format = nvrhi::Format::RGBA16_FLOAT;
            upDesc.dimension = nvrhi::TextureDimension::Texture2D;
            upDesc.isRenderTarget = true;
            upDesc.isShaderResource = true;
            upDesc.isUAV = true;
            upDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            upDesc.keepInitialState = true;
            upDesc.debugName = "NVRHI_BloomUp_" + std::to_string(i);
            m_BloomUpTextures[i] = dev->createTexture(upDesc);

            nvrhi::FramebufferDesc upFb;
            upFb.addColorAttachment(m_BloomUpTextures[i].Get());
            m_BloomUpFramebuffers[i] = dev->createFramebuffer(upFb);
        }

        // 3. Create Raster Graphics Pipelines for Bloom Downsample & Upsample
        if (!m_BloomDownsamplePipeline && m_BloomDownFramebuffers[0] && m_BloomDownsampleBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_PostProcessVS.Get());
            pipeDesc.setPixelShader(m_BloomDownsamplePS.Get());
            pipeDesc.addBindingLayout(m_BloomDownsampleBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_BloomDownsamplePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_BloomDownFramebuffers[0]->getFramebufferInfo(),
                0x42444F57ULL // "BDOW"
            );
        }

        if (!m_BloomUpsamplePipeline && m_BloomUpFramebuffers[0] && m_BloomUpsampleBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_PostProcessVS.Get());
            pipeDesc.setPixelShader(m_BloomUpsamplePS.Get());
            pipeDesc.addBindingLayout(m_BloomUpsampleBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_BloomUpsamplePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_BloomUpFramebuffers[0]->getFramebufferInfo(),
                0x42555053ULL // "BUPS"
            );
        }

        // 4. Create Raster Binding Sets
        for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
            nvrhi::BindingSetDesc downSet;
            downSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_BloomDownsampleCB.Get()));
            downSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 0 ? m_HDRSceneColorTexture.Get() : m_BloomDownTextures[i - 1].Get()));
            downSet.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
            m_BloomDownBindingSets[i] = dev->createBindingSet(downSet, m_BloomDownsampleBindingLayout.Get());
        }

        for (uint32_t i = 0; i < 4; ++i) {
            nvrhi::BindingSetDesc upSet;
            upSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_BloomUpsampleCB.Get()));
            upSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 3 ? m_BloomDownTextures[4].Get() : m_BloomUpTextures[i + 1].Get()));
            upSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_BloomDownTextures[i].Get()));
            upSet.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
            m_BloomUpBindingSets[i] = dev->createBindingSet(upSet, m_BloomUpsampleBindingLayout.Get());
        }

        // 5. Create Compute Binding Sets
        if (m_BloomDownsampleComputeBindingLayout) {
            for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
                nvrhi::BindingSetDesc csDown;
                csDown.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_BloomDownsampleCB.Get()));
                csDown.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 0 ? m_HDRSceneColorTexture.Get() : m_BloomDownTextures[i - 1].Get()));
                csDown.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_BloomDownTextures[i].Get()));
                csDown.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                m_BloomDownComputeBindingSets[i] = dev->createBindingSet(csDown, m_BloomDownsampleComputeBindingLayout.Get());
            }
        }

        if (m_BloomUpsampleComputeBindingLayout) {
            for (uint32_t i = 0; i < 4; ++i) {
                nvrhi::BindingSetDesc csUp;
                csUp.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_BloomUpsampleCB.Get()));
                csUp.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 3 ? m_BloomDownTextures[4].Get() : m_BloomUpTextures[i + 1].Get()));
                csUp.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_BloomDownTextures[i].Get()));
                csUp.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_BloomUpTextures[i].Get()));
                csUp.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));
                m_BloomUpComputeBindingSets[i] = dev->createBindingSet(csUp, m_BloomUpsampleComputeBindingLayout.Get());
            }
        }

        return true;
    }

    void NVRHISceneRenderer::DestroyPostProcessResources() {
        DestroyTAAResources();
        DestroyDepthOfFieldResources();
        DestroyMotionBlurResources();
        DestroySSRCombineResources();
        DestroySSRResources();
        DestroySSGIResources();
        DestroyVolumetricFogResources();
        DestroyHiZResources();

        m_HDRSceneFramebuffer = nullptr;
        m_HDRSceneColorTexture = nullptr;
        m_HDRSceneDepthTexture = nullptr;
        m_ForwardProceduralSkyBindingSet = nullptr;
        m_CurrentForwardSkyDepthTex = nullptr;

        for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
            m_BloomDownFramebuffers[i] = nullptr;
            m_BloomDownTextures[i] = nullptr;
            m_BloomDownBindingSets[i] = nullptr;
            m_BloomDownComputeBindingSets[i] = nullptr;

            m_BloomUpFramebuffers[i] = nullptr;
            m_BloomUpTextures[i] = nullptr;
            m_BloomUpBindingSets[i] = nullptr;
            m_BloomUpComputeBindingSets[i] = nullptr;
        }

        m_CompositeBindingSet = nullptr;
        m_CachedCompositeResolvedHDR = nullptr;
        m_CachedCompositeBloomTex = nullptr;
        m_CachedCompositeDepthTex = nullptr;
        m_CachedBloomResolvedColor = nullptr;
        m_BloomDownComputeBindingSet0Dynamic = nullptr;
        m_BloomDownBindingSet0Dynamic = nullptr;
        m_CompositeBindingSetCache.clear();
        m_BloomDownComputeBindingSet0Cache.clear();
        m_BloomDownBindingSet0Cache.clear();
        m_CompositePipeline = nullptr;
        m_BloomDownsamplePipeline = nullptr;
        m_BloomUpsamplePipeline = nullptr;

        m_HDRSceneWidth = 0;
        m_HDRSceneHeight = 0;
    }

    float NVRHISceneRenderer::Halton(uint32_t index, uint32_t base) {
        float result = 0.0f;
        float f = 1.0f / float(base);
        uint32_t i = index;
        while (i > 0) {
            result += f * float(i % base);
            i = i / base;
            f = f / float(base);
        }
        return result;
    }

    std::string NVRHISceneRenderer::LoadTAASource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/TAA.hlsl",
            "../EngineContent/Shaders/NVRHI/TAA.hlsl",
            "../../EngineContent/Shaders/NVRHI/TAA.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/TAA.hlsl");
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

        return std::string(EmbeddedShaders::TAA);
    }

    bool NVRHISceneRenderer::InitTAAPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadTAASource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_TAAVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "taaVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "TAA_VS";
            m_TAAVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_TAAPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "taaPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "TAA_PS";
            m_TAAPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_TAAVS || !m_TAAPS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile TAA shaders");
            return false;
        }

        if (!m_TAABindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Current HDR
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // History
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // Velocity
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear
            m_TAABindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_TAABindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateTAAResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto& tempCtx = GetActiveTemporalContext();
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool needTextureRecreate = !(tempCtx.TAAHistoryTextures[0] &&
            tempCtx.TAAHistoryTextures[0]->getDesc().width == width &&
            tempCtx.TAAHistoryTextures[0]->getDesc().height == height);

        if (needTextureRecreate) {
            tempCtx.TAAHistoryTextures[0] = nullptr;
            tempCtx.TAAHistoryTextures[1] = nullptr;
            tempCtx.TAAHistoryFramebuffers[0] = nullptr;
            tempCtx.TAAHistoryFramebuffers[1] = nullptr;
            tempCtx.TAABindingSets[0] = nullptr;
            tempCtx.TAABindingSets[1] = nullptr;

            for (uint32_t i = 0; i < 2; ++i) {
                nvrhi::TextureDesc desc;
                desc.width = width;
                desc.height = height;
                desc.format = nvrhi::Format::RGBA16_FLOAT;
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.isRenderTarget = true;
                desc.isShaderResource = true;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "NVRHI_TAAHistory_" + std::to_string(i);
                tempCtx.TAAHistoryTextures[i] = dev->createTexture(desc);
                if (!tempCtx.TAAHistoryTextures[i]) return false;

                nvrhi::FramebufferDesc fb;
                fb.addColorAttachment(tempCtx.TAAHistoryTextures[i].Get());
                tempCtx.TAAHistoryFramebuffers[i] = dev->createFramebuffer(fb);
                if (!tempCtx.TAAHistoryFramebuffers[i]) return false;
            }

            tempCtx.TAAResetHistory = true;
            tempCtx.TAACurrentHistoryIndex = 0;
        }

        if (!m_TAAPipeline && tempCtx.TAAHistoryFramebuffers[0] && m_TAABindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_TAAVS.Get());
            pipeDesc.setPixelShader(m_TAAPS.Get());
            pipeDesc.addBindingLayout(m_TAABindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_TAAPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                tempCtx.TAAHistoryFramebuffers[0]->getFramebufferInfo(),
                0x54414150ULL // "TAAP"
            );
        }

        nvrhi::ITexture* velTex = m_GBufferVelocity ? m_GBufferVelocity.Get() : m_DefaultBlackTexture.Get();
        nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultWhiteTexture.Get());
        nvrhi::ISampler* pointSamp = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();

        if (!tempCtx.TAABindingSets[0] || !tempCtx.TAABindingSets[1] ||
            tempCtx.TAACachedColorInput != m_HDRSceneColorTexture.Get() ||
            tempCtx.TAACachedDepthInput != depthTex ||
            tempCtx.TAACachedVelocityInput != velTex) {

            tempCtx.TAACachedColorInput = m_HDRSceneColorTexture.Get();
            tempCtx.TAACachedDepthInput = depthTex;
            tempCtx.TAACachedVelocityInput = velTex;

            // Binding set 0: writes to History 0, reads History 1
            nvrhi::BindingSetDesc set0;
            set0.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_TAACB.Get()));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_HDRSceneColorTexture.Get()));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(1, tempCtx.TAAHistoryTextures[1].Get()));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(2, velTex));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(3, depthTex));
            set0.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set0.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            tempCtx.TAABindingSets[0] = dev->createBindingSet(set0, m_TAABindingLayout.Get());

            // Binding set 1: writes to History 1, reads History 0
            nvrhi::BindingSetDesc set1;
            set1.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_TAACB.Get()));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_HDRSceneColorTexture.Get()));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(1, tempCtx.TAAHistoryTextures[0].Get()));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(2, velTex));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(3, depthTex));
            set1.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set1.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            tempCtx.TAABindingSets[1] = dev->createBindingSet(set1, m_TAABindingLayout.Get());
        }

        return true;
    }

    void NVRHISceneRenderer::DestroyTAAResources() {
        auto& tempCtx = GetActiveTemporalContext();
        for (auto& tex : tempCtx.TAAHistoryTextures) tex = nullptr;
        for (auto& fb : tempCtx.TAAHistoryFramebuffers) fb = nullptr;
        for (auto& set : tempCtx.TAABindingSets) set = nullptr;
        tempCtx.TAACachedColorInput = nullptr;
        tempCtx.TAACachedDepthInput = nullptr;
        tempCtx.TAACachedVelocityInput = nullptr;
        tempCtx.TAACurrentHistoryIndex = 0;
        m_TAAPipeline = nullptr;
    }

    std::string NVRHISceneRenderer::LoadDepthOfFieldSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/DepthOfField.hlsl",
            "../EngineContent/Shaders/NVRHI/DepthOfField.hlsl",
            "../../EngineContent/Shaders/NVRHI/DepthOfField.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/DepthOfField.hlsl");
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

        return std::string(EmbeddedShaders::DepthOfField);
    }

    bool NVRHISceneRenderer::InitDepthOfFieldPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadDepthOfFieldSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_DoF_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "dofVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "DoF_VS";
            m_DoF_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_DoF_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "dofPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "DoF_PS";
            m_DoF_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_DoF_VS || !m_DoF_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile DepthOfField shaders");
            return false;
        }

        if (!m_DoFCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(DepthOfFieldConstantBufferData);
            bDesc.debugName = "NVRHI_DoFCB";
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 16;
            m_DoFCB = dev->createBuffer(bDesc);
        }

        if (!m_DoFBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Input HDR Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear
            m_DoFBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_DoFBindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateDepthOfFieldResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = !m_DoFTexture || m_DoFTexture->getDesc().width != width || m_DoFTexture->getDesc().height != height;
        if (sizeChanged) {
            DestroyDepthOfFieldResources();

            nvrhi::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_DoFTexture";
            m_DoFTexture = dev->createTexture(desc);
            if (!m_DoFTexture) return false;

            nvrhi::FramebufferDesc fb;
            fb.addColorAttachment(m_DoFTexture.Get());
            m_DoFFramebuffer = dev->createFramebuffer(fb);
            if (!m_DoFFramebuffer) return false;

            if (m_DoFBindingLayout && m_DoF_VS && m_DoF_PS) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(nullptr);
                pipeDesc.setVertexShader(m_DoF_VS.Get());
                pipeDesc.setPixelShader(m_DoF_PS.Get());
                pipeDesc.addBindingLayout(m_DoFBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullNone();
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);
                pipeDesc.setRenderState(rs);

                m_DoFPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    pipeDesc,
                    m_DoFFramebuffer->getFramebufferInfo(),
                    0x444F4650ULL // "DOFP"
                );
            }
        }

        if (!m_DoFBindingSet || m_DoFCachedInput != inputColor || sizeChanged) {
            nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultWhiteTexture.Get());
            nvrhi::ISampler* pointSamp = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();
            nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();
            nvrhi::ITexture* inCol = inputColor ? inputColor : (m_HDRSceneColorTexture ? m_HDRSceneColorTexture.Get() : m_DefaultBlackTexture.Get());

            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_DoFCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inCol));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            m_DoFBindingSet = dev->createBindingSet(set, m_DoFBindingLayout.Get());
            m_DoFCachedInput = inCol;
        }

        return m_DoFTexture != nullptr && m_DoFPipeline != nullptr && m_DoFBindingSet != nullptr;
    }

    void NVRHISceneRenderer::DestroyDepthOfFieldResources() {
        m_DoFTexture = nullptr;
        m_DoFFramebuffer = nullptr;
        m_DoFBindingSet = nullptr;
        m_DoFPipeline = nullptr;
        m_DoFCachedInput = nullptr;
    }

    std::string NVRHISceneRenderer::LoadMotionBlurSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/MotionBlur.hlsl",
            "../EngineContent/Shaders/NVRHI/MotionBlur.hlsl",
            "../../EngineContent/Shaders/NVRHI/MotionBlur.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/MotionBlur.hlsl");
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

        return std::string(EmbeddedShaders::MotionBlur);
    }

    bool NVRHISceneRenderer::InitMotionBlurPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadMotionBlurSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_MotionBlur_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "motionBlurVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "MotionBlur_VS";
            m_MotionBlur_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_MotionBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "motionBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "MotionBlur_PS";
            m_MotionBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_MotionBlur_VS || !m_MotionBlur_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile MotionBlur shaders");
            return false;
        }

        if (!m_MotionBlurCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(MotionBlurConstantBufferData);
            bDesc.debugName = "NVRHI_MotionBlurCB";
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 16;
            m_MotionBlurCB = dev->createBuffer(bDesc);
        }

        if (!m_MotionBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Input HDR Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Velocity
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear
            m_MotionBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_MotionBlurBindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateMotionBlurResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = !m_MotionBlurTexture || m_MotionBlurTexture->getDesc().width != width || m_MotionBlurTexture->getDesc().height != height;
        if (sizeChanged) {
            DestroyMotionBlurResources();

            nvrhi::TextureDesc desc;
            desc.width = width;
            desc.height = height;
            desc.format = nvrhi::Format::RGBA16_FLOAT;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.isRenderTarget = true;
            desc.isShaderResource = true;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = "NVRHI_MotionBlurTexture";
            m_MotionBlurTexture = dev->createTexture(desc);
            if (!m_MotionBlurTexture) return false;

            nvrhi::FramebufferDesc fb;
            fb.addColorAttachment(m_MotionBlurTexture.Get());
            m_MotionBlurFramebuffer = dev->createFramebuffer(fb);
            if (!m_MotionBlurFramebuffer) return false;

            if (m_MotionBlurBindingLayout && m_MotionBlur_VS && m_MotionBlur_PS) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(nullptr);
                pipeDesc.setVertexShader(m_MotionBlur_VS.Get());
                pipeDesc.setPixelShader(m_MotionBlur_PS.Get());
                pipeDesc.addBindingLayout(m_MotionBlurBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullNone();
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);
                pipeDesc.setRenderState(rs);

                m_MotionBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    pipeDesc,
                    m_MotionBlurFramebuffer->getFramebufferInfo(),
                    0x4D424C50ULL // "MBLP"
                );
            }
        }

        if (!m_MotionBlurBindingSet || m_MotionBlurCachedInput != inputColor || sizeChanged) {
            nvrhi::ITexture* velTex = m_GBufferVelocity ? m_GBufferVelocity.Get() : m_DefaultBlackTexture.Get();
            nvrhi::ITexture* depthTex = m_GBufferDepth ? m_GBufferDepth.Get() : (m_HDRSceneDepthTexture ? m_HDRSceneDepthTexture.Get() : m_DefaultWhiteTexture.Get());
            nvrhi::ISampler* pointSamp = m_PointClampSampler ? m_PointClampSampler.Get() : m_DefaultSampler.Get();
            nvrhi::ISampler* linearSamp = m_DefaultSampler.Get();
            nvrhi::ITexture* inCol = inputColor ? inputColor : (m_HDRSceneColorTexture ? m_HDRSceneColorTexture.Get() : m_DefaultBlackTexture.Get());

            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_MotionBlurCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inCol));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, velTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(2, depthTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            m_MotionBlurBindingSet = dev->createBindingSet(set, m_MotionBlurBindingLayout.Get());
            m_MotionBlurCachedInput = inCol;
        }

        return m_MotionBlurTexture != nullptr && m_MotionBlurPipeline != nullptr && m_MotionBlurBindingSet != nullptr;
    }

    void NVRHISceneRenderer::DestroyMotionBlurResources() {
        m_MotionBlurTexture = nullptr;
        m_MotionBlurFramebuffer = nullptr;
        m_MotionBlurBindingSet = nullptr;
        m_MotionBlurPipeline = nullptr;
        m_MotionBlurCachedInput = nullptr;
    }


} // namespace Engivix
