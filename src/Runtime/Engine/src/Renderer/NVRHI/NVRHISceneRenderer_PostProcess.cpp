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
#include <cmath>
#include <algorithm>

namespace Engivix {

    bool NVRHISceneRenderer::InitPostProcessPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadPostProcessSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->PostProcessVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "postProcessVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_VS";
            m_Impl->PostProcessVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->BloomDownsamplePS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomDownsamplePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomDownsamplePS";
            m_Impl->BloomDownsamplePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->BloomUpsamplePS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomUpsamplePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomUpsamplePS";
            m_Impl->BloomUpsamplePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->CompositePS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "compositePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_CompositePS";
            m_Impl->CompositePS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->BloomDownsampleCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomDownsampleCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomDownsampleCS";
            m_Impl->BloomDownsampleCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->BloomUpsampleCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "bloomUpsampleCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "PostProcess_BloomUpsampleCS";
            m_Impl->BloomUpsampleCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->PostProcessVS || !m_Impl->BloomDownsamplePS || !m_Impl->BloomUpsamplePS || !m_Impl->CompositePS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile post-process raster shaders");
            return false;
        }

        if (!m_Impl->BloomDownsampleBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->BloomDownsampleBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->BloomUpsampleBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->BloomUpsampleBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->CompositeBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->CompositeBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->BloomDownsampleComputeBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->BloomDownsampleComputeBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->BloomDownsampleComputePipeline && m_Impl->BloomDownsampleCS && m_Impl->BloomDownsampleComputeBindingLayout) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_Impl->BloomDownsampleCS.Get());
            cpDesc.addBindingLayout(m_Impl->BloomDownsampleComputeBindingLayout.Get());
            m_Impl->BloomDownsampleComputePipeline = dev->createComputePipeline(cpDesc);
        }

        if (!m_Impl->BloomUpsampleComputeBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_UAV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->BloomUpsampleComputeBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->BloomUpsampleComputePipeline && m_Impl->BloomUpsampleCS && m_Impl->BloomUpsampleComputeBindingLayout) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_Impl->BloomUpsampleCS.Get());
            cpDesc.addBindingLayout(m_Impl->BloomUpsampleComputeBindingLayout.Get());
            m_Impl->BloomUpsampleComputePipeline = dev->createComputePipeline(cpDesc);
        }

        return true;
    }

    bool NVRHISceneRenderer::CreatePostProcessResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        if (m_Impl->HDRSceneWidth == width && m_Impl->HDRSceneHeight == height && m_Impl->HDRSceneFramebuffer != nullptr) {
            return true;
        }

        DestroyPostProcessResources();

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        m_Impl->HDRSceneWidth = width;
        m_Impl->HDRSceneHeight = height;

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
        m_Impl->HDRSceneColorTexture = dev->createTexture(hdrDesc);
        if (!m_Impl->HDRSceneColorTexture) return false;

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
        m_Impl->HDRSceneDepthTexture = dev->createTexture(depthDesc);

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_Impl->HDRSceneColorTexture.Get());
        if (m_Impl->RenderPath == NVRHIRenderPath::Forward && m_Impl->HDRSceneDepthTexture) {
            fbDesc.setDepthAttachment(m_Impl->HDRSceneDepthTexture.Get());
        }
        m_Impl->HDRSceneFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_Impl->HDRSceneFramebuffer) return false;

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
            m_Impl->BloomDownTextures[i] = dev->createTexture(downDesc);

            nvrhi::FramebufferDesc downFb;
            downFb.addColorAttachment(m_Impl->BloomDownTextures[i].Get());
            m_Impl->BloomDownFramebuffers[i] = dev->createFramebuffer(downFb);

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
            m_Impl->BloomUpTextures[i] = dev->createTexture(upDesc);

            nvrhi::FramebufferDesc upFb;
            upFb.addColorAttachment(m_Impl->BloomUpTextures[i].Get());
            m_Impl->BloomUpFramebuffers[i] = dev->createFramebuffer(upFb);
        }

        // 3. Create Raster Graphics Pipelines for Bloom Downsample & Upsample
        if (!m_Impl->BloomDownsamplePipeline && m_Impl->BloomDownFramebuffers[0] && m_Impl->BloomDownsampleBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->PostProcessVS.Get());
            pipeDesc.setPixelShader(m_Impl->BloomDownsamplePS.Get());
            pipeDesc.addBindingLayout(m_Impl->BloomDownsampleBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->BloomDownsamplePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->BloomDownFramebuffers[0]->getFramebufferInfo(),
                0x42444F57ULL // "BDOW"
            );
        }

        if (!m_Impl->BloomUpsamplePipeline && m_Impl->BloomUpFramebuffers[0] && m_Impl->BloomUpsampleBindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->PostProcessVS.Get());
            pipeDesc.setPixelShader(m_Impl->BloomUpsamplePS.Get());
            pipeDesc.addBindingLayout(m_Impl->BloomUpsampleBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->BloomUpsamplePipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                m_Impl->BloomUpFramebuffers[0]->getFramebufferInfo(),
                0x42555053ULL // "BUPS"
            );
        }

        // 4. Create Raster Binding Sets (use LinearClamp so bright edges never wrap across the viewport!)
        if (!m_Impl->LinearClampSampler) {
            nvrhi::SamplerDesc sDesc;
            sDesc.setAllFilters(true);
            sDesc.addressU = nvrhi::SamplerAddressMode::Clamp;
            sDesc.addressV = nvrhi::SamplerAddressMode::Clamp;
            sDesc.addressW = nvrhi::SamplerAddressMode::Clamp;
            m_Impl->LinearClampSampler = dev->createSampler(sDesc);
        }
        nvrhi::ISampler* bloomSamp = m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get();
        for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
            nvrhi::BindingSetDesc downSet;
            downSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->BloomDownsampleCB.Get()));
            downSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 0 ? m_Impl->HDRSceneColorTexture.Get() : m_Impl->BloomDownTextures[i - 1].Get()));
            downSet.addItem(nvrhi::BindingSetItem::Sampler(0, bloomSamp));
            m_Impl->BloomDownBindingSets[i] = dev->createBindingSet(downSet, m_Impl->BloomDownsampleBindingLayout.Get());
        }

        for (uint32_t i = 0; i < 4; ++i) {
            nvrhi::BindingSetDesc upSet;
            upSet.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->BloomUpsampleCB.Get()));
            upSet.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 3 ? m_Impl->BloomDownTextures[4].Get() : m_Impl->BloomUpTextures[i + 1].Get()));
            upSet.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->BloomDownTextures[i].Get()));
            upSet.addItem(nvrhi::BindingSetItem::Sampler(0, bloomSamp));
            m_Impl->BloomUpBindingSets[i] = dev->createBindingSet(upSet, m_Impl->BloomUpsampleBindingLayout.Get());
        }

        // 5. Create Compute Binding Sets
        if (m_Impl->BloomDownsampleComputeBindingLayout) {
            for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
                nvrhi::BindingSetDesc csDown;
                csDown.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->BloomDownsampleCB.Get()));
                csDown.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 0 ? m_Impl->HDRSceneColorTexture.Get() : m_Impl->BloomDownTextures[i - 1].Get()));
                csDown.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->BloomDownTextures[i].Get()));
                csDown.addItem(nvrhi::BindingSetItem::Sampler(0, bloomSamp));
                m_Impl->BloomDownComputeBindingSets[i] = dev->createBindingSet(csDown, m_Impl->BloomDownsampleComputeBindingLayout.Get());
            }
        }

        if (m_Impl->BloomUpsampleComputeBindingLayout) {
            for (uint32_t i = 0; i < 4; ++i) {
                nvrhi::BindingSetDesc csUp;
                csUp.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->BloomUpsampleCB.Get()));
                csUp.addItem(nvrhi::BindingSetItem::Texture_SRV(0, i == 3 ? m_Impl->BloomDownTextures[4].Get() : m_Impl->BloomUpTextures[i + 1].Get()));
                csUp.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_Impl->BloomDownTextures[i].Get()));
                csUp.addItem(nvrhi::BindingSetItem::Texture_UAV(0, m_Impl->BloomUpTextures[i].Get()));
                csUp.addItem(nvrhi::BindingSetItem::Sampler(0, bloomSamp));
                m_Impl->BloomUpComputeBindingSets[i] = dev->createBindingSet(csUp, m_Impl->BloomUpsampleComputeBindingLayout.Get());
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

        m_Impl->HDRSceneFramebuffer = nullptr;
        m_Impl->HDRSceneColorTexture = nullptr;
        m_Impl->HDRSceneDepthTexture = nullptr;
        m_Impl->ForwardProceduralSkyBindingSet = nullptr;
        m_Impl->CurrentForwardSkyDepthTex = nullptr;

        for (uint32_t i = 0; i < BLOOM_MIP_COUNT; ++i) {
            m_Impl->BloomDownFramebuffers[i] = nullptr;
            m_Impl->BloomDownTextures[i] = nullptr;
            m_Impl->BloomDownBindingSets[i] = nullptr;
            m_Impl->BloomDownComputeBindingSets[i] = nullptr;

            m_Impl->BloomUpFramebuffers[i] = nullptr;
            m_Impl->BloomUpTextures[i] = nullptr;
            m_Impl->BloomUpBindingSets[i] = nullptr;
            m_Impl->BloomUpComputeBindingSets[i] = nullptr;
        }

        m_Impl->CompositeBindingSet = nullptr;
        m_Impl->CachedCompositeResolvedHDR = nullptr;
        m_Impl->CachedCompositeBloomTex = nullptr;
        m_Impl->CachedCompositeDepthTex = nullptr;
        m_Impl->CachedBloomResolvedColor = nullptr;
        m_Impl->BloomDownComputeBindingSet0Dynamic = nullptr;
        m_Impl->BloomDownBindingSet0Dynamic = nullptr;
        m_Impl->CompositeBindingSetCache.clear();
        m_Impl->BloomDownComputeBindingSet0Cache.clear();
        m_Impl->BloomDownBindingSet0Cache.clear();
        m_Impl->CompositePipeline = nullptr;
        m_Impl->BloomDownsamplePipeline = nullptr;
        m_Impl->BloomUpsamplePipeline = nullptr;

        m_Impl->HDRSceneWidth = 0;
        m_Impl->HDRSceneHeight = 0;
    }

    float NVRHISceneRenderer::Halton(uint32_t index, uint32_t base) {
        if (base < 2u) return 0.0f;

        float result = 0.0f;
        const float baseF = static_cast<float>(base);
        float f = 1.0f / baseF;
        uint32_t i = index;
        while (i > 0) {
            result += f * static_cast<float>(i % base);
            i /= base;
            f /= baseF;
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

        if (!m_Impl->TAAVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "taaVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "TAA_VS";
            m_Impl->TAAVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->TAAPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "taaPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "TAA_PS";
            m_Impl->TAAPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->TAAVS || !m_Impl->TAAPS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile TAA shaders");
            return false;
        }

        if (!m_Impl->TAABindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Pixel;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Current HDR
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // History
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // Velocity
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear
            m_Impl->TAABindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->TAABindingLayout != nullptr;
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

        if (!m_Impl->TAAPipeline && tempCtx.TAAHistoryFramebuffers[0] && m_Impl->TAABindingLayout) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(nullptr);
            pipeDesc.setVertexShader(m_Impl->TAAVS.Get());
            pipeDesc.setPixelShader(m_Impl->TAAPS.Get());
            pipeDesc.addBindingLayout(m_Impl->TAABindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            pipeDesc.setRenderState(rs);

            m_Impl->TAAPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                pipeDesc,
                tempCtx.TAAHistoryFramebuffers[0]->getFramebufferInfo(),
                0x54414150ULL // "TAAP"
            );
        }

        nvrhi::ITexture* velTex = m_Impl->GBufferVelocity ? m_Impl->GBufferVelocity.Get() : m_Impl->DefaultBlackTexture.Get();
        nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());
        nvrhi::ISampler* pointSamp = m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get();
        nvrhi::ISampler* linearSamp = m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get();

        if (!tempCtx.TAABindingSets[0] || !tempCtx.TAABindingSets[1] ||
            tempCtx.TAACachedColorInput != m_Impl->HDRSceneColorTexture.Get() ||
            tempCtx.TAACachedDepthInput != depthTex ||
            tempCtx.TAACachedVelocityInput != velTex) {

            tempCtx.TAACachedColorInput = m_Impl->HDRSceneColorTexture.Get();
            tempCtx.TAACachedDepthInput = depthTex;
            tempCtx.TAACachedVelocityInput = velTex;

            // Binding set 0: writes to History 0, reads History 1
            nvrhi::BindingSetDesc set0;
            set0.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->TAACB.Get()));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->HDRSceneColorTexture.Get()));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(1, tempCtx.TAAHistoryTextures[1].Get()));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(2, velTex));
            set0.addItem(nvrhi::BindingSetItem::Texture_SRV(3, depthTex));
            set0.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set0.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            tempCtx.TAABindingSets[0] = dev->createBindingSet(set0, m_Impl->TAABindingLayout.Get());

            // Binding set 1: writes to History 1, reads History 0
            nvrhi::BindingSetDesc set1;
            set1.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->TAACB.Get()));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->HDRSceneColorTexture.Get()));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(1, tempCtx.TAAHistoryTextures[0].Get()));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(2, velTex));
            set1.addItem(nvrhi::BindingSetItem::Texture_SRV(3, depthTex));
            set1.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set1.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            tempCtx.TAABindingSets[1] = dev->createBindingSet(set1, m_Impl->TAABindingLayout.Get());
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
        m_Impl->TAAPipeline = nullptr;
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

        if (!m_Impl->DoF_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "dofVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "DoF_VS";
            m_Impl->DoF_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->DoF_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "dofPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "DoF_PS";
            m_Impl->DoF_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->DoF_VS || !m_Impl->DoF_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile DepthOfField shaders");
            return false;
        }

        if (!m_Impl->DoFCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(DepthOfFieldConstantBufferData);
            bDesc.debugName = "NVRHI_DoFCB";
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 16;
            m_Impl->DoFCB = dev->createBuffer(bDesc);
        }

        if (!m_Impl->DoFBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Input HDR Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear
            m_Impl->DoFBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->DoFBindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateDepthOfFieldResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = !m_Impl->DoFTexture || m_Impl->DoFTexture->getDesc().width != width || m_Impl->DoFTexture->getDesc().height != height;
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
            m_Impl->DoFTexture = dev->createTexture(desc);
            if (!m_Impl->DoFTexture) return false;

            nvrhi::FramebufferDesc fb;
            fb.addColorAttachment(m_Impl->DoFTexture.Get());
            m_Impl->DoFFramebuffer = dev->createFramebuffer(fb);
            if (!m_Impl->DoFFramebuffer) return false;

            if (m_Impl->DoFBindingLayout && m_Impl->DoF_VS && m_Impl->DoF_PS) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(nullptr);
                pipeDesc.setVertexShader(m_Impl->DoF_VS.Get());
                pipeDesc.setPixelShader(m_Impl->DoF_PS.Get());
                pipeDesc.addBindingLayout(m_Impl->DoFBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullNone();
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);
                pipeDesc.setRenderState(rs);

                m_Impl->DoFPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    pipeDesc,
                    m_Impl->DoFFramebuffer->getFramebufferInfo(),
                    0x444F4650ULL // "DOFP"
                );
            }
        }

        if (!m_Impl->DoFBindingSet || m_Impl->DoFCachedInput != inputColor || sizeChanged) {
            nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());
            nvrhi::ISampler* pointSamp = m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get();
            nvrhi::ISampler* linearSamp = m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get();
            nvrhi::ITexture* inCol = inputColor ? inputColor : (m_Impl->HDRSceneColorTexture ? m_Impl->HDRSceneColorTexture.Get() : m_Impl->DefaultBlackTexture.Get());

            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->DoFCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inCol));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, depthTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            m_Impl->DoFBindingSet = dev->createBindingSet(set, m_Impl->DoFBindingLayout.Get());
            m_Impl->DoFCachedInput = inCol;
        }

        return m_Impl->DoFTexture != nullptr && m_Impl->DoFPipeline != nullptr && m_Impl->DoFBindingSet != nullptr;
    }

    void NVRHISceneRenderer::DestroyDepthOfFieldResources() {
        m_Impl->DoFTexture = nullptr;
        m_Impl->DoFFramebuffer = nullptr;
        m_Impl->DoFBindingSet = nullptr;
        m_Impl->DoFPipeline = nullptr;
        m_Impl->DoFCachedInput = nullptr;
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

        if (!m_Impl->MotionBlur_VS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "motionBlurVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "MotionBlur_VS";
            m_Impl->MotionBlur_VS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->MotionBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "motionBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "MotionBlur_PS";
            m_Impl->MotionBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->MotionBlur_VS || !m_Impl->MotionBlur_PS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile MotionBlur shaders");
            return false;
        }

        if (!m_Impl->MotionBlurCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(MotionBlurConstantBufferData);
            bDesc.debugName = "NVRHI_MotionBlurCB";
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 16;
            m_Impl->MotionBlurCB = dev->createBuffer(bDesc);
        }

        if (!m_Impl->MotionBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // Input HDR Color
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // Velocity
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // Depth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // Point
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // Linear
            m_Impl->MotionBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        return m_Impl->MotionBlurBindingLayout != nullptr;
    }

    bool NVRHISceneRenderer::CreateMotionBlurResources(uint32_t width, uint32_t height, nvrhi::ITexture* inputColor) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        bool sizeChanged = !m_Impl->MotionBlurTexture || m_Impl->MotionBlurTexture->getDesc().width != width || m_Impl->MotionBlurTexture->getDesc().height != height;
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
            m_Impl->MotionBlurTexture = dev->createTexture(desc);
            if (!m_Impl->MotionBlurTexture) return false;

            nvrhi::FramebufferDesc fb;
            fb.addColorAttachment(m_Impl->MotionBlurTexture.Get());
            m_Impl->MotionBlurFramebuffer = dev->createFramebuffer(fb);
            if (!m_Impl->MotionBlurFramebuffer) return false;

            if (m_Impl->MotionBlurBindingLayout && m_Impl->MotionBlur_VS && m_Impl->MotionBlur_PS) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(nullptr);
                pipeDesc.setVertexShader(m_Impl->MotionBlur_VS.Get());
                pipeDesc.setPixelShader(m_Impl->MotionBlur_PS.Get());
                pipeDesc.addBindingLayout(m_Impl->MotionBlurBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullNone();
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);
                pipeDesc.setRenderState(rs);

                m_Impl->MotionBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev,
                    pipeDesc,
                    m_Impl->MotionBlurFramebuffer->getFramebufferInfo(),
                    0x4D424C50ULL // "MBLP"
                );
            }
        }

        if (!m_Impl->MotionBlurBindingSet || m_Impl->MotionBlurCachedInput != inputColor || sizeChanged) {
            nvrhi::ITexture* velTex = m_Impl->GBufferVelocity ? m_Impl->GBufferVelocity.Get() : m_Impl->DefaultBlackTexture.Get();
            nvrhi::ITexture* depthTex = m_Impl->GBufferDepth ? m_Impl->GBufferDepth.Get() : (m_Impl->HDRSceneDepthTexture ? m_Impl->HDRSceneDepthTexture.Get() : m_Impl->DefaultWhiteTexture.Get());
            nvrhi::ISampler* pointSamp = m_Impl->PointClampSampler ? m_Impl->PointClampSampler.Get() : m_Impl->DefaultSampler.Get();
            nvrhi::ISampler* linearSamp = m_Impl->LinearClampSampler ? m_Impl->LinearClampSampler.Get() : m_Impl->DefaultSampler.Get();
            nvrhi::ITexture* inCol = inputColor ? inputColor : (m_Impl->HDRSceneColorTexture ? m_Impl->HDRSceneColorTexture.Get() : m_Impl->DefaultBlackTexture.Get());

            nvrhi::BindingSetDesc set;
            set.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->MotionBlurCB.Get()));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(0, inCol));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(1, velTex));
            set.addItem(nvrhi::BindingSetItem::Texture_SRV(2, depthTex));
            set.addItem(nvrhi::BindingSetItem::Sampler(0, pointSamp));
            set.addItem(nvrhi::BindingSetItem::Sampler(1, linearSamp));
            m_Impl->MotionBlurBindingSet = dev->createBindingSet(set, m_Impl->MotionBlurBindingLayout.Get());
            m_Impl->MotionBlurCachedInput = inCol;
        }

        return m_Impl->MotionBlurTexture != nullptr && m_Impl->MotionBlurPipeline != nullptr && m_Impl->MotionBlurBindingSet != nullptr;
    }

    void NVRHISceneRenderer::DestroyMotionBlurResources() {
        m_Impl->MotionBlurTexture = nullptr;
        m_Impl->MotionBlurFramebuffer = nullptr;
        m_Impl->MotionBlurBindingSet = nullptr;
        m_Impl->MotionBlurPipeline = nullptr;
        m_Impl->MotionBlurCachedInput = nullptr;
    }


} // namespace Engivix
