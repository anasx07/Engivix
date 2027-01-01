#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "NVRHISceneRenderer_Impl.h"
#include "Engivix/Renderer/NVRHI/NVRHIBindlessHeap.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/VFS.h"
#include "NVRHIShaderSources.h"
#include "EmbeddedShaders.h"
#include <stb_image.h>
#include <fstream>
#include <sstream>
#include <vector>
#include <unordered_set>

namespace Engivix {

    bool NVRHISceneRenderer::CreateGBufferResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        if (m_Impl->GBufferWidth == width && m_Impl->GBufferHeight == height && m_Impl->GBufferFramebuffer) {
            return true;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        DestroyGBufferResources();

        m_Impl->GBufferWidth = width;
        m_Impl->GBufferHeight = height;
        GetActiveTemporalContext().HasPrevViewProj = false;

        // 1. RT0: Albedo (RGB) + Metallic (A)
        nvrhi::TextureDesc albedoDesc;
        albedoDesc.width = width;
        albedoDesc.height = height;
        albedoDesc.format = nvrhi::Format::RGBA8_UNORM;
        albedoDesc.dimension = nvrhi::TextureDimension::Texture2D;
        albedoDesc.isRenderTarget = true;
        albedoDesc.isShaderResource = true;
        albedoDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        albedoDesc.keepInitialState = true;
        albedoDesc.debugName = "NVRHI_GBuffer_Albedo";
        m_Impl->GBufferAlbedo = dev->createTexture(albedoDesc);

        // 2. RT1: Normal (Octahedral RG16_SNORM, 4 Bytes instead of 8 Bytes RGBA16_FLOAT)
        nvrhi::TextureDesc normalDesc;
        normalDesc.width = width;
        normalDesc.height = height;
        normalDesc.format = nvrhi::Format::RG16_SNORM;
        normalDesc.dimension = nvrhi::TextureDimension::Texture2D;
        normalDesc.isRenderTarget = true;
        normalDesc.isShaderResource = true;
        normalDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        normalDesc.keepInitialState = true;
        normalDesc.debugName = "NVRHI_GBuffer_Normal";
        m_Impl->GBufferNormal = dev->createTexture(normalDesc);

        // 3. RT2: Roughness (R) + AO (G) + ShadingModel (B) + SSSRadius (A) - RGBA8_UNORM (4 Bytes)
        nvrhi::TextureDesc matDesc;
        matDesc.width = width;
        matDesc.height = height;
        matDesc.format = nvrhi::Format::RGBA8_UNORM;
        matDesc.dimension = nvrhi::TextureDimension::Texture2D;
        matDesc.isRenderTarget = true;
        matDesc.isShaderResource = true;
        matDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        matDesc.keepInitialState = true;
        matDesc.debugName = "NVRHI_GBuffer_Material";
        m_Impl->GBufferMaterial = dev->createTexture(matDesc);

        // 4. RT3: Velocity (RG16_FLOAT, 4 Bytes)
        // (Standalone 8B Emissive RT removed from G-Buffer MRT to save 25%-37.5% VRAM bandwidth)
        m_Impl->GBufferEmissive = m_Impl->DefaultBlackTexture;

        nvrhi::TextureDesc velDesc;
        velDesc.width = width;
        velDesc.height = height;
        velDesc.format = nvrhi::Format::RG16_FLOAT;
        velDesc.dimension = nvrhi::TextureDimension::Texture2D;
        velDesc.isRenderTarget = true;
        velDesc.isShaderResource = true;
        velDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        velDesc.keepInitialState = true;
        velDesc.debugName = "NVRHI_GBuffer_Velocity";
        m_Impl->GBufferVelocity = dev->createTexture(velDesc);

        // 5. Depth D32 (4 Bytes)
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
        depthDesc.debugName = "NVRHI_GBuffer_Depth";
        m_Impl->GBufferDepth = dev->createTexture(depthDesc);

        if (!m_Impl->GBufferAlbedo || !m_Impl->GBufferNormal || !m_Impl->GBufferMaterial || !m_Impl->GBufferVelocity || !m_Impl->GBufferDepth) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create one or more GBuffer textures.");
            return false;
        }

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_Impl->GBufferAlbedo.Get());
        fbDesc.addColorAttachment(m_Impl->GBufferNormal.Get());
        fbDesc.addColorAttachment(m_Impl->GBufferMaterial.Get());
        fbDesc.addColorAttachment(m_Impl->GBufferVelocity.Get());
        fbDesc.setDepthAttachment(m_Impl->GBufferDepth.Get());
        m_Impl->GBufferFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_Impl->GBufferFramebuffer) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create GBuffer Framebuffer.");
            return false;
        }

        // 6. SSAO Raw Texture (R8_UNORM)
        nvrhi::TextureDesc ssaoDesc;
        ssaoDesc.width = width;
        ssaoDesc.height = height;
        ssaoDesc.format = nvrhi::Format::R8_UNORM;
        ssaoDesc.dimension = nvrhi::TextureDimension::Texture2D;
        ssaoDesc.isRenderTarget = true;
        ssaoDesc.isShaderResource = true;
        ssaoDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        ssaoDesc.keepInitialState = true;
        ssaoDesc.debugName = "NVRHI_SSAO_Raw";
        m_Impl->SSAOTexture = dev->createTexture(ssaoDesc);

        if (m_Impl->SSAOTexture) {
            nvrhi::FramebufferDesc ssaoFbDesc;
            ssaoFbDesc.addColorAttachment(m_Impl->SSAOTexture.Get());
            m_Impl->SSAOFramebuffer = dev->createFramebuffer(ssaoFbDesc);
        }

        // 7. SSAO Blurred Texture (R8_UNORM)
        nvrhi::TextureDesc blurDesc;
        blurDesc.width = width;
        blurDesc.height = height;
        blurDesc.format = nvrhi::Format::R8_UNORM;
        blurDesc.dimension = nvrhi::TextureDimension::Texture2D;
        blurDesc.isRenderTarget = true;
        blurDesc.isShaderResource = true;
        blurDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        blurDesc.keepInitialState = true;
        blurDesc.debugName = "NVRHI_SSAO_Blurred";
        m_Impl->SSAOBlurredTexture = dev->createTexture(blurDesc);

        if (m_Impl->SSAOBlurredTexture) {
            nvrhi::FramebufferDesc blurFbDesc;
            blurFbDesc.addColorAttachment(m_Impl->SSAOBlurredTexture.Get());
            m_Impl->SSAOBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
        }

        m_Impl->GBufferBindingSetCache.clear();
        m_Impl->SSAOBindingSet = nullptr;
        m_Impl->SSAOBlurBindingSet = nullptr;
        m_Impl->DeferredLightingBindingSet = nullptr;
        m_Impl->GBufferPipeline = nullptr;
        m_Impl->FallbackGBufferPipeline = nullptr;
        m_Impl->GBufferFallbackPS = nullptr;
        m_Impl->SSAOPipeline = nullptr;
        m_Impl->SSAOBlurPipeline = nullptr;

        CreateDecalResources(width, height);

        return m_Impl->GBufferFramebuffer && m_Impl->SSAOFramebuffer && m_Impl->SSAOBlurredFramebuffer;
    }

    void NVRHISceneRenderer::DestroyGBufferResources() {
        DestroyDecalResources();

        m_Impl->GBufferFramebuffer = nullptr;
        m_Impl->GBufferAlbedo = nullptr;
        m_Impl->GBufferNormal = nullptr;
        m_Impl->GBufferMaterial = nullptr;
        m_Impl->GBufferEmissive = nullptr;
        m_Impl->GBufferVelocity = nullptr;
        m_Impl->GBufferDepth = nullptr;

        m_Impl->SSAOFramebuffer = nullptr;
        m_Impl->SSAOTexture = nullptr;
        m_Impl->SSAOBlurredFramebuffer = nullptr;
        m_Impl->SSAOBlurredTexture = nullptr;

        m_Impl->GBufferBindingSetCache.clear();
        m_Impl->SSAOBindingSet = nullptr;
        m_Impl->SSAOBlurBindingSet = nullptr;
        m_Impl->DeferredLightingBindingSet = nullptr;
        m_Impl->CurrentSSAODepthTex = nullptr;
        m_Impl->CurrentSSAONormalTex = nullptr;
        m_Impl->CurrentDeferredLightingDepthTex = nullptr;
        m_Impl->CurrentDeferredLightingAlbedoTex = nullptr;
        m_Impl->CurrentDeferredLightingNormalTex = nullptr;
        m_Impl->CurrentDeferredLightingMatTex = nullptr;
        m_Impl->CurrentDeferredLightingSSAOTex = nullptr;
        m_Impl->CurrentDeferredLightingShadowTex = nullptr;
        m_Impl->CurrentDeferredLightingRTShadowTex = nullptr;

        m_Impl->ProceduralSkyBindingSet = nullptr;
        m_Impl->CurrentSkyDepthTex = nullptr;

        m_Impl->VolumetricFogBindingSet = nullptr;
        m_Impl->VolumetricFogBlurBindingSet = nullptr;
        m_Impl->VolumetricFogCombineBindingSet = nullptr;
        m_Impl->CurrentFogDepthTex = nullptr;
        m_Impl->CurrentFogShadowTex = nullptr;

        m_Impl->SSRBindingSet = nullptr;
        m_Impl->SSRBlurBindingSet = nullptr;
        m_Impl->CurrentSSRDepthTex = nullptr;
        m_Impl->CurrentSSRNormalTex = nullptr;
        m_Impl->CurrentSSRMaterialTex = nullptr;
        m_Impl->CurrentSSRLitTex = nullptr;

        m_Impl->SSGIBindingSet = nullptr;
        m_Impl->SSGIBlurBindingSet = nullptr;
        m_Impl->CurrentSSGIDepthTex = nullptr;
        m_Impl->CurrentSSGINormalTex = nullptr;
        m_Impl->CurrentSSGILitTex = nullptr;

        m_Impl->SSRCombineBindingSet = nullptr;
        m_Impl->CachedSSRCombineDeferredLitTex = nullptr;
        m_Impl->CachedSSRCombineSSRTex = nullptr;
        m_Impl->CachedSSRCombineSSGITex = nullptr;
        m_Impl->CachedSSRCombineAlbedoTex = nullptr;

        m_Impl->GBufferPipeline = nullptr;
        m_Impl->FallbackGBufferPipeline = nullptr;
        m_Impl->GBufferFallbackPS = nullptr;
        m_Impl->SSAOPipeline = nullptr;
        m_Impl->SSAOBlurPipeline = nullptr;
        m_Impl->EmissiveForwardPipeline = nullptr;
        m_Impl->TranslucentForwardPipeline = nullptr;
        m_Impl->AdditiveForwardPipeline = nullptr;
        m_Impl->EmissiveForwardFramebuffer = nullptr;

        m_Impl->GBufferWidth = 0;
        m_Impl->GBufferHeight = 0;
    }

    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetDecalPipeline(DecalBlendMode mode) const {
        uint32_t idx = static_cast<uint32_t>(mode);
        return idx < 5 ? m_Impl->DecalPipelines[idx].Get() : nullptr;
    }

    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetDecalPipeline() const {
        return m_Impl->DecalPipelines[0].Get();
    }

    std::string NVRHISceneRenderer::LoadDecalSource() {
        std::vector<std::string> searchPaths = {
            "EngineContent/Shaders/NVRHI/DeferredDecal.hlsl",
            "../EngineContent/Shaders/NVRHI/DeferredDecal.hlsl",
            "../../EngineContent/Shaders/NVRHI/DeferredDecal.hlsl"
        };

        std::string vfsPath = VFS::Resolve("EngineContent/Shaders/NVRHI/DeferredDecal.hlsl");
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

        return std::string(EmbeddedShaders::DeferredDecal);
    }

    bool NVRHISceneRenderer::InitDecalPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadDecalSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->DecalVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "decalVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "DeferredDecal_VS";
            m_Impl->DecalVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->DecalPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "decalPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "DeferredDecal_PS";
            m_Impl->DecalPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->DecalVS || !m_Impl->DecalPS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile Deferred Decal shaders.");
            return false;
        }

        if (!m_Impl->DecalCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(DecalConstantBufferData);
            bDesc.debugName = "NVRHI_DecalCB";
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 64;
            m_Impl->DecalCB = dev->createBuffer(bDesc);
        }

        if (!m_Impl->DecalBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // GBufferDepth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // DecalAlbedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // DecalNormal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // DecalMaterial
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // PointClamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // LinearClamp
            m_Impl->DecalBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->InputLayout && m_Impl->DecalVS) {
            nvrhi::VertexAttributeDesc attributes[] = {
                nvrhi::VertexAttributeDesc()
                    .setName("POSITION")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Position)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("NORMAL")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Normal)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("TEXCOORD")
                    .setFormat(nvrhi::Format::RG32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, TexCoord)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("TANGENT")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Tangent)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("BINORMAL")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Bitangent)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex)))
            };
            m_Impl->InputLayout = dev->createInputLayout(attributes, 5, m_Impl->DecalVS.Get());
        }

        if (m_Impl->DecalFramebuffer && m_Impl->InputLayout && m_Impl->DecalBindingLayout && m_Impl->DecalVS && m_Impl->DecalPS) {
            nvrhi::FramebufferInfo fbInfo = m_Impl->DecalFramebuffer->getFramebufferInfo();

            for (uint32_t mode = 0; mode < 5; ++mode) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(m_Impl->InputLayout.Get());
                pipeDesc.setVertexShader(m_Impl->DecalVS.Get());
                pipeDesc.setPixelShader(m_Impl->DecalPS.Get());
                pipeDesc.addBindingLayout(m_Impl->DecalBindingLayout.Get());
                pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

                nvrhi::RenderState rs;
                rs.rasterState.setCullFront();
                rs.rasterState.setDepthClipEnable(false);
                rs.depthStencilState.setDepthTestEnable(false);
                rs.depthStencilState.setDepthWriteEnable(false);

                if (mode == 0) { // Translucent
                    rs.blendState.targets[0]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                        .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue);
                    rs.blendState.targets[1]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                        .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red | nvrhi::ColorMask::Green);
                    rs.blendState.targets[2]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                        .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red);
                } else if (mode == 1) { // Stain
                    rs.blendState.targets[0]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::DstColor)
                        .setDestBlend(nvrhi::BlendFactor::Zero)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue);
                    rs.blendState.targets[1].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                    rs.blendState.targets[2].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                } else if (mode == 2) { // NormalOnly
                    rs.blendState.targets[0].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                    rs.blendState.targets[1]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                        .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red | nvrhi::ColorMask::Green);
                    rs.blendState.targets[2].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                } else if (mode == 3) { // Emissive
                    rs.blendState.targets[0]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::One)
                        .setDestBlend(nvrhi::BlendFactor::One)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue);
                    rs.blendState.targets[1].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                    rs.blendState.targets[2].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                } else if (mode == 4) { // AlbedoOnly
                    rs.blendState.targets[0]
                        .setBlendEnable(true)
                        .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                        .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                        .setBlendOp(nvrhi::BlendOp::Add)
                        .setColorWriteMask(nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue);
                    rs.blendState.targets[1].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                    rs.blendState.targets[2].disableBlend().setColorWriteMask(static_cast<nvrhi::ColorMask>(0));
                }

                pipeDesc.setRenderState(rs);

                m_Impl->DecalPipelines[mode] = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev, pipeDesc, fbInfo, 0x44454341ULL + mode // "DECA" + mode
                );
            }
        }

        return m_Impl->DecalCB && m_Impl->DecalBindingLayout && m_Impl->DecalVS && m_Impl->DecalPS;
    }

    bool NVRHISceneRenderer::CreateDecalResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_Impl->GBufferAlbedo || !m_Impl->GBufferNormal || !m_Impl->GBufferMaterial) {
            return false;
        }

        DestroyDecalResources();

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_Impl->GBufferAlbedo.Get());
        fbDesc.addColorAttachment(m_Impl->GBufferNormal.Get());
        fbDesc.addColorAttachment(m_Impl->GBufferMaterial.Get());
        m_Impl->DecalFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_Impl->DecalFramebuffer) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create Decal Framebuffer.");
            return false;
        }

        m_Impl->DecalBindingSetCache.clear();
        for (auto& pipe : m_Impl->DecalPipelines) {
            pipe = nullptr;
        }

        return InitDecalPipelines();
    }

    void NVRHISceneRenderer::DestroyDecalResources() {
        m_Impl->DecalFramebuffer = nullptr;
        m_Impl->DecalBindingSetCache.clear();
        for (auto& pipe : m_Impl->DecalPipelines) {
            pipe = nullptr;
        }
    }

    void NVRHISceneRenderer::RenderDeferredDecals(
        nvrhi::ICommandList* cl,
        const std::shared_ptr<Scene>& scene,
        const glm::mat4& view,
        const glm::mat4& proj,
        const glm::vec3& camPos
    ) {
        if (!m_Impl->DeferredDecalsEnabled || !scene || !cl) return;
        if (!m_Impl->DecalFramebuffer || !m_Impl->GBufferDepth) return;
        if (!InitDecalPipelines()) return;
        if (!m_Impl->DefaultCubeMesh) {
            m_Impl->DefaultCubeMesh = Mesh::CreateCube();
        }
        if (!m_Impl->DefaultCubeMesh) return;

        auto& reg = scene->GetRegistry();
        auto viewDecals = reg.view<DecalComponent, TransformComponent>();

        struct DecalItem {
            DecalComponent* decal;
            TransformComponent* tc;
            entt::entity entity;
        };
        std::vector<DecalItem> activeDecals;
        for (auto entity : viewDecals) {
            auto [decal, tc] = viewDecals.get<DecalComponent, TransformComponent>(entity);
            if (decal.Enabled && decal.Opacity > 0.001f) {
                activeDecals.push_back({ &decal, &tc, entity });
            }
        }

        m_Impl->ActiveDecalCount = static_cast<uint32_t>(activeDecals.size());
        if (activeDecals.empty()) return;

        std::stable_sort(activeDecals.begin(), activeDecals.end(), [](const DecalItem& a, const DecalItem& b) {
            return a.decal->SortOrder < b.decal->SortOrder;
        });

        MeshGeometryGPU geom = GetOrCreateMeshGeometry(m_Impl->DefaultCubeMesh, cl);
        if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) return;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return;

        glm::mat4 viewProj = proj * view;
        glm::mat4 invViewProj = glm::inverse(viewProj);

        auto getTextureFromPathOrAsset = [&](const std::string& path, AssetHandle handle, bool sRGB) -> nvrhi::ITexture* {
            if (handle) {
                auto t = GetOrCreateTexture(handle, cl, sRGB);
                if (t) return t.Get();
            }
            if (!path.empty()) {
                uint64_t pathKey = std::hash<std::string>{}(path);
                auto it = m_Impl->TextureCache.find(pathKey);
                if (it != m_Impl->TextureCache.end()) return it->second.Get();

                int width = 0, height = 0;
                stbi_uc* data = LoadNVRHITextureRGBA(path, width, height);
                if (data && width > 0 && height > 0) {
                    nvrhi::TextureDesc desc;
                    desc.width = static_cast<uint32_t>(width);
                    desc.height = static_cast<uint32_t>(height);
                    desc.format = sRGB ? nvrhi::Format::SRGBA8_UNORM : nvrhi::Format::RGBA8_UNORM;
                    desc.dimension = nvrhi::TextureDimension::Texture2D;
                    desc.initialState = nvrhi::ResourceStates::ShaderResource;
                    desc.keepInitialState = true;
                    desc.debugName = "NVRHI_DecalTex_" + path;
                    auto nvrhiTex = dev->createTexture(desc);
                    if (nvrhiTex) {
                        cl->writeTexture(nvrhiTex.Get(), 0, 0, data, static_cast<size_t>(width * 4), 0);
                        m_Impl->TextureCache[pathKey] = nvrhiTex;
                        stbi_image_free(data);
                        return nvrhiTex.Get();
                    }
                    stbi_image_free(data);
                }
            }
            return nullptr;
        };

        for (const auto& item : activeDecals) {
            const DecalComponent& decal = *item.decal;
            const TransformComponent& tc = *item.tc;

            glm::mat4 decalWorld = scene ? scene->GetRenderTransform(item.entity) : tc.GetTransform();
            glm::mat4 decalInvWorld = glm::inverse(decalWorld);

            glm::vec3 forward = glm::normalize(glm::vec3(decalWorld[2]));
            glm::vec3 tangent = glm::normalize(glm::vec3(decalWorld[0]));
            glm::vec3 bitangent = glm::normalize(glm::vec3(-decalWorld[1]));

            nvrhi::ITexture* albedoTex = nullptr;
            if (decal.AlbedoTexture) {
                albedoTex = getTextureFromPathOrAsset(decal.AlbedoTexture->GetPath(), 0, true);
            }
            if (!albedoTex && !decal.AlbedoTexturePath.empty()) {
                albedoTex = getTextureFromPathOrAsset(decal.AlbedoTexturePath, 0, true);
            }
            if (!albedoTex) albedoTex = m_Impl->DefaultWhiteTexture.Get();

            nvrhi::ITexture* normalTex = nullptr;
            if (decal.NormalTexture) {
                normalTex = getTextureFromPathOrAsset(decal.NormalTexture->GetPath(), 0, false);
            }
            if (!normalTex && !decal.NormalTexturePath.empty()) {
                normalTex = getTextureFromPathOrAsset(decal.NormalTexturePath, 0, false);
            }
            if (!normalTex) normalTex = m_Impl->DefaultFlatNormalTexture.Get();

            nvrhi::ITexture* materialTex = nullptr;
            if (decal.MaterialTexture) {
                materialTex = getTextureFromPathOrAsset(decal.MaterialTexture->GetPath(), 0, false);
            }
            if (!materialTex && !decal.MaterialTexturePath.empty()) {
                materialTex = getTextureFromPathOrAsset(decal.MaterialTexturePath, 0, false);
            }
            if (!materialTex) materialTex = m_Impl->DefaultWhiteTexture.Get();

            DecalBindingKey key;
            key.depth = m_Impl->GBufferDepth.Get();
            key.albedo = albedoTex;
            key.normal = normalTex;
            key.material = materialTex;

            auto it = m_Impl->DecalBindingSetCache.find(key);
            nvrhi::BindingSetHandle bindingSet;
            if (it != m_Impl->DecalBindingSetCache.end()) {
                bindingSet = it->second;
            } else {
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->DecalCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_Impl->GBufferDepth.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, albedoTex));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, materialTex));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->PointClampSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_Impl->DefaultSampler.Get()));
                bindingSet = dev->createBindingSet(setDesc, m_Impl->DecalBindingLayout.Get());
                if (bindingSet) {
                    m_Impl->DecalBindingSetCache[key] = bindingSet;
                }
            }

            if (!bindingSet) continue;

            bool hasNormalTexture = (decal.NormalTexture != nullptr) || !decal.NormalTexturePath.empty();
            float effectiveNormalStrength = (hasNormalTexture || decal.BlendMode == DecalBlendMode::NormalOnly) ? decal.NormalStrength : 0.0f;

            DecalConstantBufferData cbData{};
            cbData.DecalWorld = decalWorld;
            cbData.DecalInvWorld = decalInvWorld;
            cbData.ViewProj = viewProj;
            cbData.InvViewProj = invViewProj;
            cbData.DecalColor = decal.DecalColor;
            float invAngleFade = 1.0f / std::max(decal.AngleFadeRange, 0.001f);
            cbData.DecalParams0 = glm::vec4(
                decal.Opacity,
                static_cast<float>(decal.BlendMode),
                decal.AngleCutoff,
                invAngleFade
            );
            cbData.DecalParams1 = glm::vec4(
                effectiveNormalStrength,
                decal.Roughness,
                decal.Metallic,
                decal.EmissiveIntensity
            );
            cbData.DecalEmissiveColor = glm::vec4(decal.EmissiveColor, 1.0f);
            cbData.ScreenParams = glm::vec4(
                static_cast<float>(m_Impl->GBufferWidth),
                static_cast<float>(m_Impl->GBufferHeight),
                m_Impl->GBufferWidth > 0 ? 1.0f / static_cast<float>(m_Impl->GBufferWidth) : 0.0f,
                m_Impl->GBufferHeight > 0 ? 1.0f / static_cast<float>(m_Impl->GBufferHeight) : 0.0f
            );
            cbData.CameraPos = glm::vec4(camPos, m_Impl->ReversedZEnabled ? 1.0f : 0.0f);
            cbData.DecalForward = glm::vec4(forward, 0.0f);
            cbData.DecalTangent = glm::vec4(tangent, 0.0f);
            cbData.DecalBitangent = glm::vec4(bitangent, 0.0f);

            cl->writeBuffer(m_Impl->DecalCB.Get(), &cbData, sizeof(cbData));

            uint32_t blendIdx = static_cast<uint32_t>(decal.BlendMode);
            if (blendIdx >= 5) blendIdx = 0;
            nvrhi::IGraphicsPipeline* pipeline = m_Impl->DecalPipelines[blendIdx].Get();
            if (!pipeline) continue;

            nvrhi::GraphicsState state;
            state.setPipeline(pipeline);
            state.setFramebuffer(m_Impl->DecalFramebuffer.Get());
            state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(float(m_Impl->GBufferWidth), float(m_Impl->GBufferHeight))
            ));
            state.addBindingSet(bindingSet.Get());
            state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
            state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));

            cl->setGraphicsState(state);

            nvrhi::DrawArguments args;
            args.setVertexCount(geom.indexCount);
            args.setInstanceCount(1);
            cl->drawIndexed(args);

            m_Impl->Stats.drawCalls++;
            m_Impl->Stats.triangles += geom.indexCount / 3;
        }
    }

    void NVRHISceneRenderer::RenderForwardEmissivePass(
        nvrhi::ICommandList* cl,
        const std::shared_ptr<Scene>& scene,
        nvrhi::IFramebuffer* lightingFb,
        const glm::mat4& view,
        const glm::mat4& proj,
        uint32_t width,
        uint32_t height
    ) {
        if (!cl || !scene || !lightingFb || !m_Impl->GBufferVS || !m_Impl->EmissiveForwardPS || !m_Impl->InputLayout || !m_Impl->GBufferBindingLayout) {
            return;
        }

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;

        auto& reg = scene->GetRegistry();
        auto meshView = reg.view<MeshRendererComponent, TransformComponent>();

        struct ForwardItem {
            entt::entity entity;
            Ref<MaterialAsset> mat;
            bool isTranslucent = false;
            bool isAdditive = false;
            float distSq = 0.0f;
            uint32_t startIndex = 0;
            uint32_t indexCount = 0;
        };

        glm::vec3 camWorldPos = glm::vec3(glm::inverse(view)[3]);
        std::vector<ForwardItem> emissiveItems;
        std::vector<ForwardItem> translucentItems;

        for (auto e : meshView) {
            if (reg.all_of<TagComponent>(e) && !reg.get<TagComponent>(e).IsVisible) continue;
            auto& mrc = meshView.get<MeshRendererComponent>(e);
            Ref<Mesh> mesh = mrc.MeshCached;
            if (!mesh && mrc.MeshData != 0) mesh = AssetManager::GetMesh(mrc.MeshData);
            if (!mesh) mesh = m_Impl->DefaultCubeMesh;
            uint32_t totalIdx = mesh ? static_cast<uint32_t>(mesh->GetIndexCount()) : 0u;
            auto slices = CollectMeshDrawSlices(mesh, totalIdx);

            for (const auto& slice : slices) {
                Ref<MaterialAsset> mat = ResolveSubmeshMaterial(mrc, slice.materialIndex);
                if (!mat) continue;

                const bool isTranslucent = (mat->Properties.BlendMode == EBlendMode::Translucent);
                const bool isAdditive = (mat->Properties.BlendMode == EBlendMode::Additive);
                if (isTranslucent || isAdditive) {
                    glm::mat4 worldMat = scene ? scene->GetRenderTransform(e) : meshView.get<TransformComponent>(e).GetTransform();
                    glm::vec3 d = glm::vec3(worldMat[3]) - camWorldPos;
                    translucentItems.push_back({ e, mat, isTranslucent, isAdditive, glm::dot(d, d), slice.startIndex, slice.indexCount });
                    continue;
                }

                glm::vec3 emColor = mat->GetVector3("EmissiveColor", glm::vec3(0.0f));
                float emIntensity = mat->GetScalar("EmissiveIntensity", 1.0f);
                emColor *= emIntensity;
                float hitFlashAmt = mat->GetScalar(
                    "HitFlashAmount",
                    mat->GetScalar("HitFlash", mat->GetScalar("HitFlashIntensity", 0.0f))
                );
                float fresnelIntensity = mat->GetScalar("FresnelIntensity", 0.0f);
                AssetHandle hEm = mat->GetTexture("EmissiveMap");
                if (glm::length(emColor) > 0.001f || hEm != 0 || hitFlashAmt > 0.001f || fresnelIntensity > 0.001f) {
                    emissiveItems.push_back({ e, mat, false, false, 0.0f, slice.startIndex, slice.indexCount });
                }
            }
        }

        if (emissiveItems.empty() && translucentItems.empty()) return;

        // Back-to-front depth sort for translucent surfaces
        std::sort(translucentItems.begin(), translucentItems.end(), [](const ForwardItem& a, const ForwardItem& b) {
            return a.distSq > b.distSq;
        });

        const auto& fbDesc = lightingFb->getDesc();
        if (fbDesc.colorAttachments.empty() || !fbDesc.colorAttachments[0].texture) return;
        nvrhi::ITexture* litColorTex = fbDesc.colorAttachments[0].texture;

        if (!m_Impl->EmissiveForwardFramebuffer ||
            m_Impl->EmissiveForwardFramebuffer->getDesc().colorAttachments[0].texture != litColorTex ||
            m_Impl->EmissiveForwardFramebuffer->getDesc().depthAttachment.texture != m_Impl->GBufferDepth.Get()) {
            nvrhi::FramebufferDesc fb;
            fb.addColorAttachment(litColorTex);
            if (m_Impl->GBufferDepth) {
                fb.setDepthAttachment(m_Impl->GBufferDepth.Get());
            }
            m_Impl->EmissiveForwardFramebuffer = dev->createFramebuffer(fb);
        }
        if (!m_Impl->EmissiveForwardFramebuffer) return;

        nvrhi::FramebufferInfo emissiveFbInfo = m_Impl->EmissiveForwardFramebuffer->getFramebufferInfo();
        auto makeForwardPipeline = [&](nvrhi::IShader* ps, nvrhi::BlendFactor srcB, nvrhi::BlendFactor dstB, uint64_t cacheKey) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(m_Impl->SkinnedInputLayout ? m_Impl->SkinnedInputLayout.Get() : m_Impl->InputLayout.Get());
            pipeDesc.setVertexShader(m_Impl->GBufferVS.Get());
            pipeDesc.setPixelShader(ps);
            pipeDesc.addBindingLayout(m_Impl->GBufferBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            rs.blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(srcB)
                .setDestBlend(dstB)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::Zero)
                .setDestBlendAlpha(nvrhi::BlendFactor::One)
                .setBlendOpAlpha(nvrhi::BlendOp::Add)
                .setColorWriteMask(nvrhi::ColorMask::All);
            pipeDesc.setRenderState(rs);

            return NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(dev, pipeDesc, emissiveFbInfo, cacheKey);
        };

        if (!(m_Impl->CurrentEmissiveForwardFbInfo == emissiveFbInfo)) {
            m_Impl->CurrentEmissiveForwardFbInfo = emissiveFbInfo;
            m_Impl->EmissiveForwardPipeline = nullptr;
            m_Impl->TranslucentForwardPipeline = nullptr;
            m_Impl->AdditiveForwardPipeline = nullptr;
        }
        if (!m_Impl->EmissiveForwardPipeline) {
            m_Impl->EmissiveForwardPipeline = makeForwardPipeline(m_Impl->EmissiveForwardPS.Get(), nvrhi::BlendFactor::One, nvrhi::BlendFactor::One, 0x454D4953ULL);
        }
        if (m_Impl->TranslucentForwardPS && !m_Impl->TranslucentForwardPipeline) {
            m_Impl->TranslucentForwardPipeline = makeForwardPipeline(m_Impl->TranslucentForwardPS.Get(), nvrhi::BlendFactor::SrcAlpha, nvrhi::BlendFactor::InvSrcAlpha, 0x5452414EULL);
        }
        if (m_Impl->TranslucentForwardPS && !m_Impl->AdditiveForwardPipeline) {
            m_Impl->AdditiveForwardPipeline = makeForwardPipeline(m_Impl->TranslucentForwardPS.Get(), nvrhi::BlendFactor::SrcAlpha, nvrhi::BlendFactor::One, 0x41444454ULL);
        }

        auto drawForwardItem = [&](const ForwardItem& item, nvrhi::IGraphicsPipeline* pipe) {
            if (!pipe) return;
            auto& mrc = reg.get<MeshRendererComponent>(item.entity);
            auto& tc = reg.get<TransformComponent>(item.entity);
            const Ref<MaterialAsset>& mat = item.mat;

            Ref<Mesh> mesh = mrc.MeshCached;
            if (!mesh && mrc.MeshData != 0) {
                mesh = AssetManager::GetMesh(mrc.MeshData);
            }
            if (!mesh) mesh = m_Impl->DefaultCubeMesh;

            MeshGeometryGPU geom = GetOrCreateMeshGeometry(mesh, cl);
            if (!geom.vertexBuffer || !geom.indexBuffer || geom.indexCount == 0) return;

            MaterialConstantBufferData matData{};
            glm::vec4 baseColor = mat->GetColor("BaseColor", glm::vec4(0.0f));
            if (baseColor == glm::vec4(0.0f)) {
                baseColor = mat->GetColor("AlbedoColor", glm::vec4(0.8f, 0.82f, 0.85f, 1.0f));
            }
            float opacity = mat->GetScalar("Opacity", 1.0f);
            baseColor.a = glm::clamp(baseColor.a * opacity, 0.0f, 1.0f);
            matData.BaseColor = baseColor;
            matData.Roughness = mat->GetScalar("Roughness", 0.5f);
            matData.Metallic = mat->GetScalar("Metallic", 0.0f);
            matData.Specular = mat->GetScalar("Specular", 0.5f);
            matData.EmissionColor = mat->GetVector3("EmissiveColor", glm::vec3(0.0f)) * mat->GetScalar("EmissiveIntensity", 1.0f);
            matData.ShadingModel = static_cast<float>(mat->Properties.ShadingModel);
            PopulateMaterialDynamicParams(
                *mat,
                opacity,
                matData.EffectParams,
                matData.AnimationParams,
                matData.DistortionParams,
                matData.HitFlashParams
            );

            nvrhi::ITexture* albedoTex = m_Impl->DefaultWhiteTexture.Get();
            nvrhi::ITexture* normalTex = m_Impl->DefaultFlatNormalTexture.Get();
            nvrhi::ITexture* roughTex = m_Impl->DefaultWhiteTexture.Get();
            nvrhi::ITexture* metalTex = m_Impl->DefaultWhiteTexture.Get();
            nvrhi::ITexture* emissiveTex = m_Impl->DefaultBlackTexture.Get();

            if (AssetHandle hAlb = mat->GetTexture("AlbedoMap"); hAlb != 0) {
                if (auto t = GetOrCreateTexture(hAlb, cl, true)) { albedoTex = t.Get(); matData.UseAlbedoMap = 1.0f; }
            }
            if (AssetHandle hNorm = mat->GetTexture("NormalMap"); hNorm != 0) {
                if (auto t = GetOrCreateTexture(hNorm, cl, false)) { normalTex = t.Get(); matData.UseNormalMap = 1.0f; }
            }
            if (AssetHandle hEm = mat->GetTexture("EmissiveMap"); hEm != 0) {
                if (auto t = GetOrCreateTexture(hEm, cl, true)) { emissiveTex = t.Get(); matData.UseEmissionMap = 1.0f; }
            }

            auto bindingSet = GetOrCreateGBufferBindingSet(albedoTex, normalTex, roughTex, metalTex, emissiveTex);
            if (!bindingSet) return;

            ObjectConstantBufferData objData{};
            objData.Model = scene ? scene->GetRenderTransform(item.entity) : tc.GetTransform();
            objData.InvModel = glm::inverse(objData.Model);

            const uint64_t entityKey = (scene && reg.valid(item.entity) && reg.all_of<IDComponent>(item.entity))
                ? static_cast<uint64_t>(reg.get<IDComponent>(item.entity).ID)
                : static_cast<uint64_t>(item.entity);
            auto& tempCtx = GetActiveTemporalContext();
            auto prevIt = tempCtx.PrevModelMatrices.find(entityKey);
            objData.PrevModel = (prevIt != tempCtx.PrevModelMatrices.end() && tempCtx.HasPrevViewProj) ? prevIt->second : objData.Model;
            tempCtx.CurrentModelMatrices[entityKey] = objData.Model;

            if (m_Impl->ObjectCB) cl->writeBuffer(m_Impl->ObjectCB.Get(), &objData, sizeof(objData));
            if (m_Impl->MaterialCB) {
                const auto& proxy = mat->GetRenderProxy();
                if (proxy.ParameterLayout.TotalSize > 0 && !proxy.ParameterBuffer.empty()) {
                    cl->writeBuffer(m_Impl->MaterialCB.Get(), proxy.ParameterBuffer.data(), std::min<size_t>(proxy.ParameterBuffer.size(), 4096uz));
                } else {
                    cl->writeBuffer(m_Impl->MaterialCB.Get(), &matData, sizeof(matData));
                }
            }

            nvrhi::GraphicsState state;
            state.setPipeline(pipe);
            state.setFramebuffer(m_Impl->EmissiveForwardFramebuffer.Get());
            state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(static_cast<float>(width), static_cast<float>(height))
            ));
            state.addBindingSet(bindingSet.Get());
            state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
            state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));

            cl->setGraphicsState(state);
            nvrhi::DrawArguments args;
            uint32_t drawCount = item.indexCount > 0 ? item.indexCount : geom.indexCount;
            args.setVertexCount(drawCount);
            args.setStartIndexLocation(item.startIndex);
            args.setInstanceCount(1);
            cl->drawIndexed(args);

            m_Impl->Stats.drawCalls++;
            m_Impl->Stats.triangles += drawCount / 3;
        };

        for (const auto& item : emissiveItems) {
            drawForwardItem(item, m_Impl->EmissiveForwardPipeline.Get());
        }
        for (const auto& item : translucentItems) {
            nvrhi::IGraphicsPipeline* targetPipe = item.isAdditive
                ? m_Impl->AdditiveForwardPipeline.Get()
                : m_Impl->TranslucentForwardPipeline.Get();
            drawForwardItem(item, targetPipe);
        }
    }

    bool NVRHISceneRenderer::InitDeferredPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadDeferredShadingSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_Impl->GBufferVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gbufferVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_GBufferVS";
            m_Impl->GBufferVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->GBufferPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gbufferPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_GBufferPS";
            m_Impl->GBufferPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        const bool supportsBindlessGBuffer = (backend == NVRHIBackend::D3D12 || backend == NVRHIBackend::Vulkan);
        if (supportsBindlessGBuffer && !m_Impl->BindlessGBufferPS) {
            if (!NVRHIBindlessHeap::Get().IsInitialized()) {
                NVRHIBindlessHeap::Get().Initialize(dev);
            }
            if (NVRHIBindlessHeap::Get().IsInitialized()) {
                ShaderCompileOptions opt;
                opt.source = hlslSource;
                opt.entryPoint = "gbufferPS";
                opt.stage = nvrhi::ShaderType::Pixel;
                opt.targetBackend = backend;
                opt.defines.push_back({ "ENGIVIX_BINDLESS_GBUFFER", "1" });
                opt.debugName = "Deferred_GBufferPS_Bindless";
                m_Impl->BindlessGBufferPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
            }
        }

        if (!m_Impl->GBufferFallbackPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gbufferFallbackPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_GBufferFallbackPS";
            m_Impl->GBufferFallbackPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->FullscreenVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "fullscreenVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_FullscreenVS";
            m_Impl->FullscreenVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSAO_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssaoPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_SSAO_PS";
            m_Impl->SSAO_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->SSAOBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssaoBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_SSAOBlur_PS";
            m_Impl->SSAOBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->DeferredLighting_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "deferredLightingPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_Lighting_PS";
            m_Impl->DeferredLighting_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->ClusterCullingCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "clusterCullingCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_ClusterCulling_CS";
            m_Impl->ClusterCullingCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->EmissiveForwardPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "emissivePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_EmissiveForward_PS";
            m_Impl->EmissiveForwardPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->TranslucentForwardPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "translucentPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_TranslucentForward_PS";
            m_Impl->TranslucentForwardPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_Impl->GBufferVS || !m_Impl->GBufferPS || !m_Impl->FullscreenVS || !m_Impl->SSAO_PS || !m_Impl->SSAOBlur_PS || !m_Impl->DeferredLighting_PS || !m_Impl->ClusterCullingCS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile one or more Deferred Shading shaders.");
            return false;
        }

        // Shared input layout if not already created
        if (!m_Impl->InputLayout && m_Impl->GBufferVS) {
            nvrhi::VertexAttributeDesc attributes[] = {
                nvrhi::VertexAttributeDesc()
                    .setName("POSITION")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Position)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("NORMAL")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Normal)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("TEXCOORD")
                    .setFormat(nvrhi::Format::RG32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, TexCoord)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("TANGENT")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Tangent)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("BINORMAL")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Bitangent)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex)))
            };
            m_Impl->InputLayout = dev->createInputLayout(attributes, 5, m_Impl->GBufferVS.Get());
        }

        if (!m_Impl->SkinnedInputLayout && m_Impl->GBufferVS) {
            nvrhi::VertexAttributeDesc skinnedAttributes[] = {
                nvrhi::VertexAttributeDesc()
                    .setName("POSITION")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Position)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("NORMAL")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Normal)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("TEXCOORD")
                    .setFormat(nvrhi::Format::RG32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, TexCoord)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("TANGENT")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Tangent)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("BINORMAL")
                    .setFormat(nvrhi::Format::RGB32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, Bitangent)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("BLENDINDICES")
                    .setFormat(nvrhi::Format::RGBA32_SINT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, BoneIDs)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex))),
                nvrhi::VertexAttributeDesc()
                    .setName("BLENDWEIGHT")
                    .setFormat(nvrhi::Format::RGBA32_FLOAT)
                    .setOffset(static_cast<uint32_t>(offsetof(Vertex, BoneWeights)))
                    .setElementStride(static_cast<uint32_t>(sizeof(Vertex)))
            };
            m_Impl->SkinnedInputLayout = dev->createInputLayout(skinnedAttributes, 7, m_Impl->GBufferVS.Get());
        }

        // G-Buffer Binding Layout
        if (!m_Impl->GBufferBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0)); // SceneCB
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1)); // ObjectCB (BatchStartOffset)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2)); // MaterialCB (Custom Material Graph fallback)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));            // Albedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));            // Normal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));            // Roughness
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));            // Metallic
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4));            // Emissive
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(5));   // g_InstanceBuffer (t5)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(6));   // g_CompactedInstanceIndices (t6)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(7));   // g_MaterialBuffer (t7)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(8));   // g_BoneMatrices (t8)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->GBufferBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // SSAO Binding Layout
        if (!m_Impl->SSAOBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->SSAOBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // SSAO Blur Binding Layout
        if (!m_Impl->SSAOBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_Impl->SSAOBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // Clustered Light Culling Buffers
        if (!m_Impl->ClusteredPointLightsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_CLUSTERED_POINT_LIGHTS * sizeof(GPUPointLight);
            bDesc.structStride = sizeof(GPUPointLight);
            bDesc.debugName = "NVRHI_ClusteredPointLights";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_Impl->ClusteredPointLightsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_Impl->ClusteredSpotLightsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_CLUSTERED_SPOT_LIGHTS * sizeof(GPUSpotLight);
            bDesc.structStride = sizeof(GPUSpotLight);
            bDesc.debugName = "NVRHI_ClusteredSpotLights";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_Impl->ClusteredSpotLightsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_Impl->ClusterGridBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = TOTAL_CLUSTERS * sizeof(glm::uvec4);
            bDesc.structStride = sizeof(glm::uvec4);
            bDesc.debugName = "NVRHI_ClusterGrid";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_Impl->ClusterGridBuffer = dev->createBuffer(bDesc);
        }

        if (!m_Impl->ClusterIndexListBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GLOBAL_LIGHT_INDICES * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_ClusterIndexList";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_Impl->ClusterIndexListBuffer = dev->createBuffer(bDesc);
        }

        if (!m_Impl->ClusterIndexAtomicBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = 4 * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_ClusterIndexAtomic";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_Impl->ClusterIndexAtomicBuffer = dev->createBuffer(bDesc);
        }

        // Clustered Light Culling Binding Layout, Pipeline & Binding Set
        if (!m_Impl->ClusterCullingBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2));
            m_Impl->ClusterCullingBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_Impl->ClusterCullingPipeline && m_Impl->ClusterCullingCS && m_Impl->ClusterCullingBindingLayout) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_Impl->ClusterCullingCS.Get());
            cpDesc.addBindingLayout(m_Impl->ClusterCullingBindingLayout.Get());
            m_Impl->ClusterCullingPipeline = dev->createComputePipeline(cpDesc);
        }

        if (!m_Impl->ClusterCullingBindingSet && m_Impl->ClusterCullingBindingLayout && m_Impl->ClusterCB &&
            m_Impl->ClusteredPointLightsBuffer && m_Impl->ClusteredSpotLightsBuffer &&
            m_Impl->ClusterGridBuffer && m_Impl->ClusterIndexListBuffer && m_Impl->ClusterIndexAtomicBuffer) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_Impl->ClusterCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_Impl->ClusteredPointLightsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(10, m_Impl->ClusteredSpotLightsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_Impl->ClusterGridBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_Impl->ClusterIndexListBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_Impl->ClusterIndexAtomicBuffer.Get()));
            m_Impl->ClusterCullingBindingSet = dev->createBindingSet(setDesc, m_Impl->ClusterCullingBindingLayout.Get());
        }

        // Deferred Lighting Binding Layout
        if (!m_Impl->DeferredLightingBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(3)); // VSM constants
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(6));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(11));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(12));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(13)); // Irradiance Map (Cube)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(14)); // Prefilter Env Map (Cube)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(15)); // BRDF LUT (2D)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(16)); // Ray-Traced Shadow Mask (2D)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(17)); // VSM page table
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(18)); // VSM physical depth pages
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(19)); // Shared Dynamic 2D Shadow Atlas (Point + Spot)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(20)); // Shared Shadow Atlas UV rects
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(21)); // Spot Shadow Atlas lightSpaceMatrices
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));
            m_Impl->DeferredLightingBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // G-Buffer Pipeline
        if (!m_Impl->GBufferPipeline && m_Impl->GBufferFramebuffer && m_Impl->SkinnedInputLayout && m_Impl->GBufferBindingLayout) {
            nvrhi::GraphicsPipelineDesc gbufferPipeDesc;
            gbufferPipeDesc.setInputLayout(m_Impl->SkinnedInputLayout.Get());
            gbufferPipeDesc.setVertexShader(m_Impl->GBufferVS.Get());
            gbufferPipeDesc.setPixelShader(m_Impl->GBufferPS.Get());
            gbufferPipeDesc.addBindingLayout(m_Impl->GBufferBindingLayout.Get());
            gbufferPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            gbufferPipeDesc.setRenderState(rs);

            m_Impl->GBufferPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                gbufferPipeDesc,
                m_Impl->GBufferFramebuffer->getFramebufferInfo(),
                0x47425547ULL
            );
        }

        // Permanent Fallback G-Buffer Pipeline (Magenta Checkerboard)
        if (!m_Impl->FallbackGBufferPipeline && m_Impl->GBufferFramebuffer && m_Impl->SkinnedInputLayout && m_Impl->GBufferBindingLayout && m_Impl->GBufferFallbackPS) {
            nvrhi::GraphicsPipelineDesc fbPipeDesc;
            fbPipeDesc.setInputLayout(m_Impl->SkinnedInputLayout.Get());
            fbPipeDesc.setVertexShader(m_Impl->GBufferVS.Get());
            fbPipeDesc.setPixelShader(m_Impl->GBufferFallbackPS.Get());
            fbPipeDesc.addBindingLayout(m_Impl->GBufferBindingLayout.Get());
            fbPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            fbPipeDesc.setRenderState(rs);

            m_Impl->FallbackGBufferPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                fbPipeDesc,
                m_Impl->GBufferFramebuffer->getFramebufferInfo(),
                0x47424642ULL
            );
        }

        // Bindless G-Buffer Pipeline (SM 6.6 / Vulkan: collapses different Texture2D materials into 1 indirect draw per mesh)
        if (supportsBindlessGBuffer &&
            NVRHIBindlessHeap::Get().IsInitialized() &&
            NVRHIBindlessHeap::Get().GetBindingLayout() &&
            NVRHIBindlessHeap::Get().GetDescriptorTable() &&
            !m_Impl->BindlessGBufferPipeline &&
            m_Impl->GBufferFramebuffer &&
            m_Impl->SkinnedInputLayout &&
            m_Impl->GBufferBindingLayout &&
            m_Impl->BindlessGBufferPS)
        {
            nvrhi::GraphicsPipelineDesc bindlessPipeDesc;
            bindlessPipeDesc.setInputLayout(m_Impl->SkinnedInputLayout.Get());
            bindlessPipeDesc.setVertexShader(m_Impl->GBufferVS.Get());
            bindlessPipeDesc.setPixelShader(m_Impl->BindlessGBufferPS.Get());
            bindlessPipeDesc.addBindingLayout(m_Impl->GBufferBindingLayout.Get());
            bindlessPipeDesc.addBindingLayout(NVRHIBindlessHeap::Get().GetBindingLayout());
            bindlessPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            bindlessPipeDesc.setRenderState(rs);

            m_Impl->BindlessGBufferPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                bindlessPipeDesc,
                m_Impl->GBufferFramebuffer->getFramebufferInfo(),
                0x424E4447ULL // "BNDG"
            );

            if (m_Impl->BindlessGBufferPipeline && !m_Impl->BindlessGBufferBindingSet &&
                m_Impl->DefaultWhiteTexture && m_Impl->DefaultBlackTexture) {
                m_Impl->BindlessGBufferBindingSet = GetOrCreateGBufferBindingSet(
                    m_Impl->DefaultWhiteTexture.Get(),
                    m_Impl->DefaultWhiteTexture.Get(),
                    m_Impl->DefaultWhiteTexture.Get(),
                    m_Impl->DefaultWhiteTexture.Get(),
                    m_Impl->DefaultBlackTexture.Get()
                );
            }

            m_Impl->GBufferBindlessEnabled = (m_Impl->BindlessGBufferPipeline != nullptr && m_Impl->BindlessGBufferBindingSet != nullptr);
            if (m_Impl->GBufferBindlessEnabled) {
                ENG_CORE_INFO("[NVRHISceneRenderer] Bindless G-Buffer Material Table active (register space 2).");
            }
        }

        // SSAO Pipeline
        if (!m_Impl->SSAOPipeline && m_Impl->SSAOFramebuffer && m_Impl->FullscreenVS && m_Impl->SSAO_PS && m_Impl->SSAOBindingLayout) {
            nvrhi::GraphicsPipelineDesc ssaoPipeDesc;
            ssaoPipeDesc.setInputLayout(nullptr);
            ssaoPipeDesc.setVertexShader(m_Impl->FullscreenVS.Get());
            ssaoPipeDesc.setPixelShader(m_Impl->SSAO_PS.Get());
            ssaoPipeDesc.addBindingLayout(m_Impl->SSAOBindingLayout.Get());
            ssaoPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            ssaoPipeDesc.setRenderState(rs);

            m_Impl->SSAOPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                ssaoPipeDesc,
                m_Impl->SSAOFramebuffer->getFramebufferInfo(),
                0x5353414FULL
            );
        }

        // SSAO Blur Pipeline
        if (!m_Impl->SSAOBlurPipeline && m_Impl->SSAOBlurredFramebuffer && m_Impl->FullscreenVS && m_Impl->SSAOBlur_PS && m_Impl->SSAOBlurBindingLayout) {
            nvrhi::GraphicsPipelineDesc blurPipeDesc;
            blurPipeDesc.setInputLayout(nullptr);
            blurPipeDesc.setVertexShader(m_Impl->FullscreenVS.Get());
            blurPipeDesc.setPixelShader(m_Impl->SSAOBlur_PS.Get());
            blurPipeDesc.addBindingLayout(m_Impl->SSAOBlurBindingLayout.Get());
            blurPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            blurPipeDesc.setRenderState(rs);

            m_Impl->SSAOBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                blurPipeDesc,
                m_Impl->SSAOBlurredFramebuffer->getFramebufferInfo(),
                0x424C5552ULL
            );
        }

        return m_Impl->GBufferBindingLayout && m_Impl->SSAOBindingLayout && m_Impl->SSAOBlurBindingLayout && m_Impl->DeferredLightingBindingLayout;
    }

    nvrhi::BindingSetHandle NVRHISceneRenderer::GetOrCreateGBufferBindingSet(
        nvrhi::ITexture* albedo,
        nvrhi::ITexture* normal,
        nvrhi::ITexture* rough,
        nvrhi::ITexture* metal,
        nvrhi::ITexture* emissive
    ) {
        if (!m_Impl->GBufferBindingLayout) {
            InitDeferredPipelines();
        }
        if (!m_Impl->GBufferBindingLayout) return nullptr;

        MaterialBindingKey key{ albedo, normal, rough, metal, emissive };
        auto it = m_Impl->GBufferBindingSetCache.find(key);
        if (it != m_Impl->GBufferBindingSetCache.end()) {
            return it->second;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        if (!m_Impl->InstanceBuffer || !m_Impl->GPUMaterialBuffer || !m_Impl->CompactedDrawArgsBuffer) {
            CreateGPUDrivenResources();
        }

        // Fall back to default textures if any slot is null; never pass nullptr into D3D12 createBindingSet.
        if (!albedo)   albedo   = m_Impl->DefaultWhiteTexture.Get();
        if (!normal)   normal   = m_Impl->DefaultWhiteTexture.Get();
        if (!rough)    rough    = m_Impl->DefaultWhiteTexture.Get();
        if (!metal)    metal    = m_Impl->DefaultWhiteTexture.Get();
        if (!emissive) emissive = m_Impl->DefaultBlackTexture.Get();

        if (!m_Impl->BoneMatricesBuffer) {
            constexpr uint32_t kInitialBones = 16384u; // 256 characters x 64 bones (~1 MB VRAM)
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = kInitialBones * sizeof(glm::mat4);
            bDesc.structStride = sizeof(glm::mat4);
            bDesc.debugName = "NVRHI_GPUBoneMatrices";
            bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
            bDesc.keepInitialState = true;
            m_Impl->BoneMatricesBuffer = dev->createBuffer(bDesc);
            m_Impl->AllocatedBoneMatrixCapacity = m_Impl->BoneMatricesBuffer ? kInitialBones : 0u;
        }

        if (!albedo || !normal || !rough || !metal || !emissive ||
            !m_Impl->SceneCB || !m_Impl->ObjectCB || !m_Impl->MaterialCB ||
            !m_Impl->InstanceBuffer || !m_Impl->CompactedDrawArgsBuffer || !m_Impl->GPUMaterialBuffer ||
            !m_Impl->BoneMatricesBuffer || !m_Impl->DefaultSampler) {
            return nullptr;
        }

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_Impl->SceneCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_Impl->ObjectCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_Impl->MaterialCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, albedo));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, normal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, rough));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, metal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissive));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(5, m_Impl->InstanceBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(6, m_Impl->CompactedDrawArgsBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(7, m_Impl->GPUMaterialBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(8, m_Impl->BoneMatricesBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_Impl->DefaultSampler.Get()));

        auto set = dev->createBindingSet(setDesc, m_Impl->GBufferBindingLayout.Get());
        if (set) {
            m_Impl->GBufferBindingSetCache[key] = set;
        }
        return set;
    }

    uint32_t NVRHISceneRenderer::GetOrRegisterBindlessTexture(nvrhi::ITexture* texture, uint32_t fallbackSlot) {
        if (!texture || !NVRHIBindlessHeap::Get().IsInitialized()) {
            return fallbackSlot;
        }
        if (texture == m_Impl->DefaultWhiteTexture.Get()) return NVRHIBindlessHeap::SLOT_DEFAULT_WHITE;
        if (texture == m_Impl->DefaultBlackTexture.Get()) return NVRHIBindlessHeap::SLOT_DEFAULT_BLACK;

        if (auto it = m_Impl->BindlessTextureSlots.find(texture); it != m_Impl->BindlessTextureSlots.end()) {
            return it->second;
        }
        const uint32_t slot = NVRHIBindlessHeap::Get().RegisterTexture(texture);
        m_Impl->BindlessTextureSlots.emplace(texture, slot);
        return slot;
    }



    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetOrCreateMaterialGBufferPipeline(const Ref<MaterialAsset>& mat, bool async) {
        if (!mat) {
            return m_Impl->GBufferPipeline.Get();
        }
        const auto& proxy = mat->GetRenderProxy();
        if (proxy.StaticKey == 0 || proxy.CompiledHLSL.empty()) {
            return m_Impl->GBufferPipeline.Get();
        }

        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev || !m_Impl->GBufferFramebuffer || !m_Impl->SkinnedInputLayout || !m_Impl->GBufferBindingLayout) {
            return m_Impl->GBufferPipeline.Get();
        }

        const bool isMasked = (mat->Properties.BlendMode == EBlendMode::Masked);
        const bool isTwoSided = mat->Properties.TwoSided ||
                                mat->Properties.ShadingModel == EShadingModel::TwoSidedFoliage;
        uint32_t clipBits = 0;
        if (isMasked) {
            float clipVal = glm::clamp(mat->Properties.OpacityMaskClipValue, 0.0f, 1.0f);
            clipBits = static_cast<uint32_t>(std::round(clipVal * 1000.0f));
        }
        uint64_t pipelineKey = (0x47425547ULL ^ proxy.StaticKey) ^
            (isMasked ? (0x4D41534BULL | (static_cast<uint64_t>(clipBits) << 32)) : 0ULL) ^
            (isTwoSided ? 0x54574F5349444544ULL : 0ULL);
        const auto& fbInfo = m_Impl->GBufferFramebuffer->getFramebufferInfo();

        // 1. If pipeline is already built and cached, return immediately (fast-path)
        if (auto cachedPipe = NVRHIPipelineCache::Get().GetGraphicsPipeline(pipelineKey, dev, fbInfo)) {
            return cachedPipe.Get();
        }

        // 2. Prepare shader compile options
        ShaderCompileOptions opt;
        std::string maskedHeader;
        if (isMasked) {
            float clipVal = glm::clamp(mat->Properties.OpacityMaskClipValue, 0.0f, 1.0f);
            maskedHeader = "#define MATERIAL_BLEND_MASKED 1\n#define MATERIAL_OPACITY_CLIP " + std::to_string(clipVal) + "f\n";
        }
        opt.source = "#define CUSTOM_MATERIAL_COMPUTE 1\n" + maskedHeader + LoadDeferredShadingSource() + "\n" + proxy.CompiledHLSL;
        opt.entryPoint = "gbufferPS";
        opt.stage = nvrhi::ShaderType::Pixel;
        opt.targetBackend = NVRHIContext::GetBackend();
        opt.debugName = "Deferred_GBufferPS_Mat_" + std::to_string(proxy.StaticKey);

        // 3. Asynchronous compilation check:
        // If async compilation is requested and shader bytecode is not yet ready in cache,
        // enqueue compilation on background worker threads via TaskScheduler and return fallback pipeline.
        if (async && !NVRHIPipelineCache::Get().IsShaderReady(opt, dev)) {
            if (!NVRHIPipelineCache::Get().IsShaderFailed(opt)) {
                NVRHIPipelineCache::Get().EnqueueShaderCompileAsync(opt);
            }
            return m_Impl->FallbackGBufferPipeline ? m_Impl->FallbackGBufferPipeline.Get() : m_Impl->GBufferPipeline.Get();
        }

        // 4. Compile or retrieve cached shader (instant on cache hit / worker completion)
        nvrhi::ShaderHandle ps = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        if (ps) {
            nvrhi::GraphicsPipelineDesc gbufferPipeDesc;
            gbufferPipeDesc.setInputLayout(m_Impl->SkinnedInputLayout.Get());
            gbufferPipeDesc.setVertexShader(m_Impl->GBufferVS.Get());
            gbufferPipeDesc.setPixelShader(ps.Get());
            gbufferPipeDesc.addBindingLayout(m_Impl->GBufferBindingLayout.Get());
            gbufferPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullMode(isTwoSided ? nvrhi::RasterCullMode::None : nvrhi::RasterCullMode::Back);
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_Impl->ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            gbufferPipeDesc.setRenderState(rs);

            auto pipe = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                gbufferPipeDesc,
                fbInfo,
                pipelineKey
            );

            if (pipe) return pipe.Get();
        }

        // 5. On failure, return fallback pipeline
        return m_Impl->FallbackGBufferPipeline ? m_Impl->FallbackGBufferPipeline.Get() : m_Impl->GBufferPipeline.Get();
    }

    void NVRHISceneRenderer::PrewarmSceneMaterials(
        std::shared_ptr<Scene> scene,
        std::function<void(float progress, const std::string& status)> onProgress
    ) {
        if (!scene) return;
        auto dev = m_Impl->Device ? m_Impl->Device : NVRHIContext::GetDevice();
        if (!dev) return;

        if (onProgress) onProgress(0.65f, "Prewarming Deferred GBuffer & Shaders...");

        // 1. Ensure GBuffer framebuffer and base deferred pipelines exist
        if (!m_Impl->GBufferFramebuffer) {
            CreateGBufferResources(1920, 1080);
        }
        if (!m_Impl->GBufferPipeline) {
            InitDeferredPipelines();
        }

        auto& reg = scene->GetRegistry();
        auto meshView = reg.view<MeshRendererComponent>();

        std::unordered_set<AssetHandle> materialHandles;
        std::unordered_set<AssetHandle> meshHandles;

        for (auto e : meshView) {
            auto& mrc = meshView.get<MeshRendererComponent>(e);
            if (mrc.MeshData != 0) {
                meshHandles.insert(mrc.MeshData);
            }
            for (AssetHandle h : mrc.Materials) {
                if (h != 0) materialHandles.insert(h);
            }
            if (mrc.Material != 0) {
                materialHandles.insert(mrc.Material);
            }
        }

        // 2. Preload Meshes & pre-populate render cache on components
        for (AssetHandle meshH : meshHandles) {
            AssetManager::GetMesh(meshH);
        }

        for (auto e : meshView) {
            auto& mrc = meshView.get<MeshRendererComponent>(e);
            if (mrc.MeshData != 0) {
                mrc.MeshCached = AssetManager::GetMesh(mrc.MeshData);
                mrc.CachedMeshHandle = mrc.MeshData;
                mrc.MeshCachedLoaded = AssetManager::IsAssetLoaded(mrc.MeshData);
            }
            AssetHandle matH = mrc.GetMaterial(0);
            if (matH != 0) {
                mrc.MaterialCached = AssetManager::GetMaterial(matH);
                mrc.CachedMaterialHandle = matH;
                mrc.MaterialCachedLoaded = AssetManager::IsAssetLoaded(matH);
                if (mrc.MaterialCached) {
                    mrc.CachedMaterialRevision = mrc.MaterialCached->GetEffectiveRevision();
                }
            }
        }

        // 3. Prewarm Materials, Textures, and compile Shaders / PSOs
        size_t total = materialHandles.size();
        size_t current = 0;
        for (AssetHandle matH : materialHandles) {
            Ref<MaterialAsset> mat = AssetManager::GetMaterial(matH);
            if (mat) {
                // Force proxy initialization
                (void)mat->GetRenderProxy();

                // Preload referenced textures
                for (const auto& [paramName, param] : mat->Data.Parameters) {
                    if (param.ParamType == MaterialParameter::Type::Texture && param.Texture != 0) {
                        AssetManager::GetTexture2D(param.Texture);
                    }
                }

                // Precompile GBuffer Pipeline (PSO) synchronously during prewarm
                GetOrCreateMaterialGBufferPipeline(mat, false);
            }
            current++;
            if (onProgress && total > 0) {
                float p = 0.68f + 0.12f * ((float)current / (float)total);
                std::string matPath = AssetManager::GetPath(matH);
                std::string matName = !matPath.empty() ? std::filesystem::path(matPath).filename().string() : ("Material " + std::to_string(current));
                onProgress(p, "Compiling Shader Pipeline for " + matName + " (" + std::to_string(current) + "/" + std::to_string(total) + ")...");
            }
        }
    }

} // namespace Engivix
