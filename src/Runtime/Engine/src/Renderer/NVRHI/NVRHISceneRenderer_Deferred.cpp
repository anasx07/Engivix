#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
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
        if (m_GBufferWidth == width && m_GBufferHeight == height && m_GBufferFramebuffer) {
            return true;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        DestroyGBufferResources();

        m_GBufferWidth = width;
        m_GBufferHeight = height;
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
        m_GBufferAlbedo = dev->createTexture(albedoDesc);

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
        m_GBufferNormal = dev->createTexture(normalDesc);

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
        m_GBufferMaterial = dev->createTexture(matDesc);

        // 4. RT3: Velocity (RG16_FLOAT, 4 Bytes)
        // (Standalone 8B Emissive RT removed from G-Buffer MRT to save 25%-37.5% VRAM bandwidth)
        m_GBufferEmissive = m_DefaultBlackTexture;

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
        m_GBufferVelocity = dev->createTexture(velDesc);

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
        m_GBufferDepth = dev->createTexture(depthDesc);

        if (!m_GBufferAlbedo || !m_GBufferNormal || !m_GBufferMaterial || !m_GBufferVelocity || !m_GBufferDepth) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create one or more GBuffer textures.");
            return false;
        }

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_GBufferAlbedo.Get());
        fbDesc.addColorAttachment(m_GBufferNormal.Get());
        fbDesc.addColorAttachment(m_GBufferMaterial.Get());
        fbDesc.addColorAttachment(m_GBufferVelocity.Get());
        fbDesc.setDepthAttachment(m_GBufferDepth.Get());
        m_GBufferFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_GBufferFramebuffer) {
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
        m_SSAOTexture = dev->createTexture(ssaoDesc);

        if (m_SSAOTexture) {
            nvrhi::FramebufferDesc ssaoFbDesc;
            ssaoFbDesc.addColorAttachment(m_SSAOTexture.Get());
            m_SSAOFramebuffer = dev->createFramebuffer(ssaoFbDesc);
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
        m_SSAOBlurredTexture = dev->createTexture(blurDesc);

        if (m_SSAOBlurredTexture) {
            nvrhi::FramebufferDesc blurFbDesc;
            blurFbDesc.addColorAttachment(m_SSAOBlurredTexture.Get());
            m_SSAOBlurredFramebuffer = dev->createFramebuffer(blurFbDesc);
        }

        m_GBufferBindingSetCache.clear();
        m_SSAOBindingSet = nullptr;
        m_SSAOBlurBindingSet = nullptr;
        m_DeferredLightingBindingSet = nullptr;
        m_GBufferPipeline = nullptr;
        m_FallbackGBufferPipeline = nullptr;
        m_GBufferFallbackPS = nullptr;
        m_SSAOPipeline = nullptr;
        m_SSAOBlurPipeline = nullptr;

        CreateDecalResources(width, height);

        return m_GBufferFramebuffer && m_SSAOFramebuffer && m_SSAOBlurredFramebuffer;
    }

    void NVRHISceneRenderer::DestroyGBufferResources() {
        DestroyDecalResources();

        m_GBufferFramebuffer = nullptr;
        m_GBufferAlbedo = nullptr;
        m_GBufferNormal = nullptr;
        m_GBufferMaterial = nullptr;
        m_GBufferEmissive = nullptr;
        m_GBufferVelocity = nullptr;
        m_GBufferDepth = nullptr;

        m_SSAOFramebuffer = nullptr;
        m_SSAOTexture = nullptr;
        m_SSAOBlurredFramebuffer = nullptr;
        m_SSAOBlurredTexture = nullptr;

        m_GBufferBindingSetCache.clear();
        m_SSAOBindingSet = nullptr;
        m_SSAOBlurBindingSet = nullptr;
        m_DeferredLightingBindingSet = nullptr;
        m_CurrentSSAODepthTex = nullptr;
        m_CurrentSSAONormalTex = nullptr;
        m_CurrentDeferredLightingDepthTex = nullptr;
        m_CurrentDeferredLightingAlbedoTex = nullptr;
        m_CurrentDeferredLightingNormalTex = nullptr;
        m_CurrentDeferredLightingMatTex = nullptr;
        m_CurrentDeferredLightingSSAOTex = nullptr;
        m_CurrentDeferredLightingShadowTex = nullptr;
        m_CurrentDeferredLightingRTShadowTex = nullptr;

        m_ProceduralSkyBindingSet = nullptr;
        m_CurrentSkyDepthTex = nullptr;

        m_VolumetricFogBindingSet = nullptr;
        m_VolumetricFogBlurBindingSet = nullptr;
        m_VolumetricFogCombineBindingSet = nullptr;
        m_CurrentFogDepthTex = nullptr;
        m_CurrentFogShadowTex = nullptr;

        m_SSRBindingSet = nullptr;
        m_SSRBlurBindingSet = nullptr;
        m_CurrentSSRDepthTex = nullptr;
        m_CurrentSSRNormalTex = nullptr;
        m_CurrentSSRMaterialTex = nullptr;
        m_CurrentSSRLitTex = nullptr;

        m_SSGIBindingSet = nullptr;
        m_SSGIBlurBindingSet = nullptr;
        m_CurrentSSGIDepthTex = nullptr;
        m_CurrentSSGINormalTex = nullptr;
        m_CurrentSSGILitTex = nullptr;

        m_SSRCombineBindingSet = nullptr;
        m_CachedSSRCombineDeferredLitTex = nullptr;
        m_CachedSSRCombineSSRTex = nullptr;
        m_CachedSSRCombineSSGITex = nullptr;
        m_CachedSSRCombineAlbedoTex = nullptr;

        m_GBufferPipeline = nullptr;
        m_FallbackGBufferPipeline = nullptr;
        m_GBufferFallbackPS = nullptr;
        m_SSAOPipeline = nullptr;
        m_SSAOBlurPipeline = nullptr;
        m_EmissiveForwardPipeline = nullptr;
        m_TranslucentForwardPipeline = nullptr;
        m_AdditiveForwardPipeline = nullptr;
        m_EmissiveForwardFramebuffer = nullptr;

        m_GBufferWidth = 0;
        m_GBufferHeight = 0;
    }

    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetDecalPipeline(DecalBlendMode mode) const {
        uint32_t idx = static_cast<uint32_t>(mode);
        return idx < 5 ? m_DecalPipelines[idx].Get() : nullptr;
    }

    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetDecalPipeline() const {
        return m_DecalPipelines[0].Get();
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

        if (!m_DecalVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "decalVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "DeferredDecal_VS";
            m_DecalVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_DecalPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "decalPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "DeferredDecal_PS";
            m_DecalPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_DecalVS || !m_DecalPS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile Deferred Decal shaders.");
            return false;
        }

        if (!m_DecalCB) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = sizeof(DecalConstantBufferData);
            bDesc.debugName = "NVRHI_DecalCB";
            bDesc.isConstantBuffer = true;
            bDesc.isVolatile = true;
            bDesc.maxVersions = 64;
            m_DecalCB = dev->createBuffer(bDesc);
        }

        if (!m_DecalBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0)); // GBufferDepth
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1)); // DecalAlbedo
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2)); // DecalNormal
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3)); // DecalMaterial
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));     // PointClamp
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));     // LinearClamp
            m_DecalBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_InputLayout && m_DecalVS) {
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
            m_InputLayout = dev->createInputLayout(attributes, 5, m_DecalVS.Get());
        }

        if (m_DecalFramebuffer && m_InputLayout && m_DecalBindingLayout && m_DecalVS && m_DecalPS) {
            nvrhi::FramebufferInfo fbInfo = m_DecalFramebuffer->getFramebufferInfo();

            for (uint32_t mode = 0; mode < 5; ++mode) {
                nvrhi::GraphicsPipelineDesc pipeDesc;
                pipeDesc.setInputLayout(m_InputLayout.Get());
                pipeDesc.setVertexShader(m_DecalVS.Get());
                pipeDesc.setPixelShader(m_DecalPS.Get());
                pipeDesc.addBindingLayout(m_DecalBindingLayout.Get());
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

                m_DecalPipelines[mode] = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                    dev, pipeDesc, fbInfo, 0x44454341ULL + mode // "DECA" + mode
                );
            }
        }

        return m_DecalCB && m_DecalBindingLayout && m_DecalVS && m_DecalPS;
    }

    bool NVRHISceneRenderer::CreateDecalResources(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0) return false;
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        if (!m_GBufferAlbedo || !m_GBufferNormal || !m_GBufferMaterial) {
            return false;
        }

        DestroyDecalResources();

        nvrhi::FramebufferDesc fbDesc;
        fbDesc.addColorAttachment(m_GBufferAlbedo.Get());
        fbDesc.addColorAttachment(m_GBufferNormal.Get());
        fbDesc.addColorAttachment(m_GBufferMaterial.Get());
        m_DecalFramebuffer = dev->createFramebuffer(fbDesc);
        if (!m_DecalFramebuffer) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to create Decal Framebuffer.");
            return false;
        }

        m_DecalBindingSetCache.clear();
        for (auto& pipe : m_DecalPipelines) {
            pipe = nullptr;
        }

        return InitDecalPipelines();
    }

    void NVRHISceneRenderer::DestroyDecalResources() {
        m_DecalFramebuffer = nullptr;
        m_DecalBindingSetCache.clear();
        for (auto& pipe : m_DecalPipelines) {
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
        if (!m_DeferredDecalsEnabled || !scene || !cl) return;
        if (!m_DecalFramebuffer || !m_GBufferDepth) return;
        if (!InitDecalPipelines()) return;
        if (!m_DefaultCubeMesh) {
            m_DefaultCubeMesh = Mesh::CreateCube();
        }
        if (!m_DefaultCubeMesh) return;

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

        m_ActiveDecalCount = static_cast<uint32_t>(activeDecals.size());
        if (activeDecals.empty()) return;

        std::stable_sort(activeDecals.begin(), activeDecals.end(), [](const DecalItem& a, const DecalItem& b) {
            return a.decal->SortOrder < b.decal->SortOrder;
        });

        MeshGeometryGPU geom = GetOrCreateMeshGeometry(m_DefaultCubeMesh, cl);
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
                auto it = m_TextureCache.find(pathKey);
                if (it != m_TextureCache.end()) return it->second.Get();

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
                        m_TextureCache[pathKey] = nvrhiTex;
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
            if (!albedoTex) albedoTex = m_DefaultWhiteTexture.Get();

            nvrhi::ITexture* normalTex = nullptr;
            if (decal.NormalTexture) {
                normalTex = getTextureFromPathOrAsset(decal.NormalTexture->GetPath(), 0, false);
            }
            if (!normalTex && !decal.NormalTexturePath.empty()) {
                normalTex = getTextureFromPathOrAsset(decal.NormalTexturePath, 0, false);
            }
            if (!normalTex) normalTex = m_DefaultFlatNormalTexture.Get();

            nvrhi::ITexture* materialTex = nullptr;
            if (decal.MaterialTexture) {
                materialTex = getTextureFromPathOrAsset(decal.MaterialTexture->GetPath(), 0, false);
            }
            if (!materialTex && !decal.MaterialTexturePath.empty()) {
                materialTex = getTextureFromPathOrAsset(decal.MaterialTexturePath, 0, false);
            }
            if (!materialTex) materialTex = m_DefaultWhiteTexture.Get();

            DecalBindingKey key;
            key.depth = m_GBufferDepth.Get();
            key.albedo = albedoTex;
            key.normal = normalTex;
            key.material = materialTex;

            auto it = m_DecalBindingSetCache.find(key);
            nvrhi::BindingSetHandle bindingSet;
            if (it != m_DecalBindingSetCache.end()) {
                bindingSet = it->second;
            } else {
                nvrhi::BindingSetDesc setDesc;
                setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_DecalCB.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, m_GBufferDepth.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, albedoTex));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, normalTex));
                setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, materialTex));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_PointClampSampler.Get()));
                setDesc.addItem(nvrhi::BindingSetItem::Sampler(1, m_DefaultSampler.Get()));
                bindingSet = dev->createBindingSet(setDesc, m_DecalBindingLayout.Get());
                if (bindingSet) {
                    m_DecalBindingSetCache[key] = bindingSet;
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
                static_cast<float>(m_GBufferWidth),
                static_cast<float>(m_GBufferHeight),
                m_GBufferWidth > 0 ? 1.0f / static_cast<float>(m_GBufferWidth) : 0.0f,
                m_GBufferHeight > 0 ? 1.0f / static_cast<float>(m_GBufferHeight) : 0.0f
            );
            cbData.CameraPos = glm::vec4(camPos, m_ReversedZEnabled ? 1.0f : 0.0f);
            cbData.DecalForward = glm::vec4(forward, 0.0f);
            cbData.DecalTangent = glm::vec4(tangent, 0.0f);
            cbData.DecalBitangent = glm::vec4(bitangent, 0.0f);

            cl->writeBuffer(m_DecalCB.Get(), &cbData, sizeof(cbData));

            uint32_t blendIdx = static_cast<uint32_t>(decal.BlendMode);
            if (blendIdx >= 5) blendIdx = 0;
            nvrhi::IGraphicsPipeline* pipeline = m_DecalPipelines[blendIdx].Get();
            if (!pipeline) continue;

            nvrhi::GraphicsState state;
            state.setPipeline(pipeline);
            state.setFramebuffer(m_DecalFramebuffer.Get());
            state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(float(m_GBufferWidth), float(m_GBufferHeight))
            ));
            state.addBindingSet(bindingSet.Get());
            state.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(geom.vertexBuffer.Get()).setSlot(0).setOffset(0));
            state.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(geom.indexBuffer.Get()).setFormat(nvrhi::Format::R32_UINT).setOffset(0));

            cl->setGraphicsState(state);

            nvrhi::DrawArguments args;
            args.setVertexCount(geom.indexCount);
            args.setInstanceCount(1);
            cl->drawIndexed(args);

            m_Stats.drawCalls++;
            m_Stats.triangles += geom.indexCount / 3;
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
        if (!cl || !scene || !lightingFb || !m_GBufferVS || !m_EmissiveForwardPS || !m_InputLayout || !m_GBufferBindingLayout) {
            return;
        }

        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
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
            if (!mesh) mesh = m_DefaultCubeMesh;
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

        if (!m_EmissiveForwardFramebuffer ||
            m_EmissiveForwardFramebuffer->getDesc().colorAttachments[0].texture != litColorTex ||
            m_EmissiveForwardFramebuffer->getDesc().depthAttachment.texture != m_GBufferDepth.Get()) {
            nvrhi::FramebufferDesc fb;
            fb.addColorAttachment(litColorTex);
            if (m_GBufferDepth) {
                fb.setDepthAttachment(m_GBufferDepth.Get());
            }
            m_EmissiveForwardFramebuffer = dev->createFramebuffer(fb);
        }
        if (!m_EmissiveForwardFramebuffer) return;

        nvrhi::FramebufferInfo emissiveFbInfo = m_EmissiveForwardFramebuffer->getFramebufferInfo();
        auto makeForwardPipeline = [&](nvrhi::IShader* ps, nvrhi::BlendFactor srcB, nvrhi::BlendFactor dstB, uint64_t cacheKey) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(m_InputLayout.Get());
            pipeDesc.setVertexShader(m_GBufferVS.Get());
            pipeDesc.setPixelShader(ps);
            pipeDesc.addBindingLayout(m_GBufferBindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(false);
            rs.depthStencilState.setDepthFunc(m_ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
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

        if (!(m_CurrentEmissiveForwardFbInfo == emissiveFbInfo)) {
            m_CurrentEmissiveForwardFbInfo = emissiveFbInfo;
            m_EmissiveForwardPipeline = nullptr;
            m_TranslucentForwardPipeline = nullptr;
            m_AdditiveForwardPipeline = nullptr;
        }
        if (!m_EmissiveForwardPipeline) {
            m_EmissiveForwardPipeline = makeForwardPipeline(m_EmissiveForwardPS.Get(), nvrhi::BlendFactor::One, nvrhi::BlendFactor::One, 0x454D4953ULL);
        }
        if (m_TranslucentForwardPS && !m_TranslucentForwardPipeline) {
            m_TranslucentForwardPipeline = makeForwardPipeline(m_TranslucentForwardPS.Get(), nvrhi::BlendFactor::SrcAlpha, nvrhi::BlendFactor::InvSrcAlpha, 0x5452414EULL);
        }
        if (m_TranslucentForwardPS && !m_AdditiveForwardPipeline) {
            m_AdditiveForwardPipeline = makeForwardPipeline(m_TranslucentForwardPS.Get(), nvrhi::BlendFactor::SrcAlpha, nvrhi::BlendFactor::One, 0x41444454ULL);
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
            if (!mesh) mesh = m_DefaultCubeMesh;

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

            nvrhi::ITexture* albedoTex = m_DefaultWhiteTexture.Get();
            nvrhi::ITexture* normalTex = m_DefaultFlatNormalTexture.Get();
            nvrhi::ITexture* roughTex = m_DefaultWhiteTexture.Get();
            nvrhi::ITexture* metalTex = m_DefaultWhiteTexture.Get();
            nvrhi::ITexture* emissiveTex = m_DefaultBlackTexture.Get();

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

            uint64_t entityKey = (scene && reg.valid(item.entity) && reg.all_of<IDComponent>(item.entity))
                ? (uint64_t)reg.get<IDComponent>(item.entity).ID
                : (uint64_t)item.entity;
            auto& tempCtx = GetActiveTemporalContext();
            auto prevIt = tempCtx.PrevModelMatrices.find(entityKey);
            objData.PrevModel = (prevIt != tempCtx.PrevModelMatrices.end() && tempCtx.HasPrevViewProj) ? prevIt->second : objData.Model;
            tempCtx.CurrentModelMatrices[entityKey] = objData.Model;

            if (m_ObjectCB) cl->writeBuffer(m_ObjectCB.Get(), &objData, sizeof(objData));
            if (m_MaterialCB) {
                if (mat->ParameterLayout.TotalSize > 0) {
                    auto paramBuf = mat->BuildParameterBuffer();
                    if (!paramBuf.empty()) {
                        cl->writeBuffer(m_MaterialCB.Get(), paramBuf.data(), std::min((uint32_t)paramBuf.size(), 4096u));
                    } else {
                        cl->writeBuffer(m_MaterialCB.Get(), &matData, sizeof(matData));
                    }
                } else {
                    cl->writeBuffer(m_MaterialCB.Get(), &matData, sizeof(matData));
                }
            }

            nvrhi::GraphicsState state;
            state.setPipeline(pipe);
            state.setFramebuffer(m_EmissiveForwardFramebuffer.Get());
            state.setViewport(nvrhi::ViewportState().addViewportAndScissorRect(
                nvrhi::Viewport(float(width), float(height))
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

            m_Stats.drawCalls++;
            m_Stats.triangles += drawCount / 3;
        };

        for (const auto& item : emissiveItems) {
            drawForwardItem(item, m_EmissiveForwardPipeline.Get());
        }
        for (const auto& item : translucentItems) {
            nvrhi::IGraphicsPipeline* targetPipe = item.isAdditive
                ? m_AdditiveForwardPipeline.Get()
                : m_TranslucentForwardPipeline.Get();
            drawForwardItem(item, targetPipe);
        }
    }

    bool NVRHISceneRenderer::InitDeferredPipelines() {
        auto dev = NVRHIContext::GetDevice();
        if (!dev) return false;

        std::string hlslSource = LoadDeferredShadingSource();
        NVRHIBackend backend = NVRHIContext::GetBackend();

        if (!m_GBufferVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gbufferVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_GBufferVS";
            m_GBufferVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_GBufferPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gbufferPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_GBufferPS";
            m_GBufferPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_GBufferFallbackPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "gbufferFallbackPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_GBufferFallbackPS";
            m_GBufferFallbackPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_FullscreenVS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "fullscreenVS";
            opt.stage = nvrhi::ShaderType::Vertex;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_FullscreenVS";
            m_FullscreenVS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSAO_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssaoPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_SSAO_PS";
            m_SSAO_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_SSAOBlur_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "ssaoBlurPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_SSAOBlur_PS";
            m_SSAOBlur_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_DeferredLighting_PS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "deferredLightingPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_Lighting_PS";
            m_DeferredLighting_PS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_ClusterCullingCS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "clusterCullingCS";
            opt.stage = nvrhi::ShaderType::Compute;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_ClusterCulling_CS";
            m_ClusterCullingCS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_EmissiveForwardPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "emissivePS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_EmissiveForward_PS";
            m_EmissiveForwardPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_TranslucentForwardPS) {
            ShaderCompileOptions opt;
            opt.source = hlslSource;
            opt.entryPoint = "translucentPS";
            opt.stage = nvrhi::ShaderType::Pixel;
            opt.targetBackend = backend;
            opt.debugName = "Deferred_TranslucentForward_PS";
            m_TranslucentForwardPS = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        }

        if (!m_GBufferVS || !m_GBufferPS || !m_FullscreenVS || !m_SSAO_PS || !m_SSAOBlur_PS || !m_DeferredLighting_PS || !m_ClusterCullingCS) {
            ENG_CORE_ERROR("[NVRHISceneRenderer] Failed to compile one or more Deferred Shading shaders.");
            return false;
        }

        // Shared input layout if not already created
        if (!m_InputLayout && m_GBufferVS) {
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
            m_InputLayout = dev->createInputLayout(attributes, 5, m_GBufferVS.Get());
        }

        // G-Buffer Binding Layout
        if (!m_GBufferBindingLayout) {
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
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_GBufferBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // SSAO Binding Layout
        if (!m_SSAOBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_SSAOBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // SSAO Blur Binding Layout
        if (!m_SSAOBlurBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            m_SSAOBlurBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // Clustered Light Culling Buffers
        if (!m_ClusteredPointLightsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_CLUSTERED_POINT_LIGHTS * sizeof(GPUPointLight);
            bDesc.structStride = sizeof(GPUPointLight);
            bDesc.debugName = "NVRHI_ClusteredPointLights";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_ClusteredPointLightsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_ClusteredSpotLightsBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_CLUSTERED_SPOT_LIGHTS * sizeof(GPUSpotLight);
            bDesc.structStride = sizeof(GPUSpotLight);
            bDesc.debugName = "NVRHI_ClusteredSpotLights";
            bDesc.canHaveUAVs = false;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_ClusteredSpotLightsBuffer = dev->createBuffer(bDesc);
        }

        if (!m_ClusterGridBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = TOTAL_CLUSTERS * sizeof(glm::uvec4);
            bDesc.structStride = sizeof(glm::uvec4);
            bDesc.debugName = "NVRHI_ClusterGrid";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_ClusterGridBuffer = dev->createBuffer(bDesc);
        }

        if (!m_ClusterIndexListBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = MAX_GLOBAL_LIGHT_INDICES * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_ClusterIndexList";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_ClusterIndexListBuffer = dev->createBuffer(bDesc);
        }

        if (!m_ClusterIndexAtomicBuffer) {
            nvrhi::BufferDesc bDesc;
            bDesc.byteSize = 4 * sizeof(uint32_t);
            bDesc.structStride = sizeof(uint32_t);
            bDesc.debugName = "NVRHI_ClusterIndexAtomic";
            bDesc.canHaveUAVs = true;
            bDesc.initialState = nvrhi::ResourceStates::Common;
            bDesc.keepInitialState = true;
            m_ClusterIndexAtomicBuffer = dev->createBuffer(bDesc);
        }

        // Clustered Light Culling Binding Layout, Pipeline & Binding Set
        if (!m_ClusterCullingBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::Compute;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(2));
            m_ClusterCullingBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        if (!m_ClusterCullingPipeline && m_ClusterCullingCS && m_ClusterCullingBindingLayout) {
            nvrhi::ComputePipelineDesc cpDesc;
            cpDesc.setComputeShader(m_ClusterCullingCS.Get());
            cpDesc.addBindingLayout(m_ClusterCullingBindingLayout.Get());
            m_ClusterCullingPipeline = dev->createComputePipeline(cpDesc);
        }

        if (!m_ClusterCullingBindingSet && m_ClusterCullingBindingLayout && m_ClusterCB &&
            m_ClusteredPointLightsBuffer && m_ClusteredSpotLightsBuffer &&
            m_ClusterGridBuffer && m_ClusterIndexListBuffer && m_ClusterIndexAtomicBuffer) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_ClusterCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(9, m_ClusteredPointLightsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(10, m_ClusteredSpotLightsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_ClusterGridBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(1, m_ClusterIndexListBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(2, m_ClusterIndexAtomicBuffer.Get()));
            m_ClusterCullingBindingSet = dev->createBindingSet(setDesc, m_ClusterCullingBindingLayout.Get());
        }

        // Deferred Lighting Binding Layout
        if (!m_DeferredLightingBindingLayout) {
            nvrhi::BindingLayoutDesc layoutDesc;
            layoutDesc.visibility = nvrhi::ShaderType::All;
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(2));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(3));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(4));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(5));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(6));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(7));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(8));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(9));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(10));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(11));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(12));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(13)); // Irradiance Map (Cube)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(14)); // Prefilter Env Map (Cube)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(15)); // BRDF LUT (2D)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(16)); // Ray-Traced Shadow Mask (2D)
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(0));
            layoutDesc.addItem(nvrhi::BindingLayoutItem::Sampler(1));
            m_DeferredLightingBindingLayout = CreateBindingLayout(dev, layoutDesc);
        }

        // G-Buffer Pipeline
        if (!m_GBufferPipeline && m_GBufferFramebuffer && m_InputLayout && m_GBufferBindingLayout) {
            nvrhi::GraphicsPipelineDesc gbufferPipeDesc;
            gbufferPipeDesc.setInputLayout(m_InputLayout.Get());
            gbufferPipeDesc.setVertexShader(m_GBufferVS.Get());
            gbufferPipeDesc.setPixelShader(m_GBufferPS.Get());
            gbufferPipeDesc.addBindingLayout(m_GBufferBindingLayout.Get());
            gbufferPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            gbufferPipeDesc.setRenderState(rs);

            m_GBufferPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                gbufferPipeDesc,
                m_GBufferFramebuffer->getFramebufferInfo(),
                0x47425547ULL
            );
        }

        // Permanent Fallback G-Buffer Pipeline (Magenta Checkerboard)
        if (!m_FallbackGBufferPipeline && m_GBufferFramebuffer && m_InputLayout && m_GBufferBindingLayout && m_GBufferFallbackPS) {
            nvrhi::GraphicsPipelineDesc fbPipeDesc;
            fbPipeDesc.setInputLayout(m_InputLayout.Get());
            fbPipeDesc.setVertexShader(m_GBufferVS.Get());
            fbPipeDesc.setPixelShader(m_GBufferFallbackPS.Get());
            fbPipeDesc.addBindingLayout(m_GBufferBindingLayout.Get());
            fbPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
            fbPipeDesc.setRenderState(rs);

            m_FallbackGBufferPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                fbPipeDesc,
                m_GBufferFramebuffer->getFramebufferInfo(),
                0x47424642ULL
            );
        }

        // SSAO Pipeline
        if (!m_SSAOPipeline && m_SSAOFramebuffer && m_FullscreenVS && m_SSAO_PS && m_SSAOBindingLayout) {
            nvrhi::GraphicsPipelineDesc ssaoPipeDesc;
            ssaoPipeDesc.setInputLayout(nullptr);
            ssaoPipeDesc.setVertexShader(m_FullscreenVS.Get());
            ssaoPipeDesc.setPixelShader(m_SSAO_PS.Get());
            ssaoPipeDesc.addBindingLayout(m_SSAOBindingLayout.Get());
            ssaoPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            ssaoPipeDesc.setRenderState(rs);

            m_SSAOPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                ssaoPipeDesc,
                m_SSAOFramebuffer->getFramebufferInfo(),
                0x5353414FULL
            );
        }

        // SSAO Blur Pipeline
        if (!m_SSAOBlurPipeline && m_SSAOBlurredFramebuffer && m_FullscreenVS && m_SSAOBlur_PS && m_SSAOBlurBindingLayout) {
            nvrhi::GraphicsPipelineDesc blurPipeDesc;
            blurPipeDesc.setInputLayout(nullptr);
            blurPipeDesc.setVertexShader(m_FullscreenVS.Get());
            blurPipeDesc.setPixelShader(m_SSAOBlur_PS.Get());
            blurPipeDesc.addBindingLayout(m_SSAOBlurBindingLayout.Get());
            blurPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(false);
            rs.depthStencilState.setDepthWriteEnable(false);
            blurPipeDesc.setRenderState(rs);

            m_SSAOBlurPipeline = NVRHIPipelineCache::Get().GetOrCreateGraphicsPipeline(
                dev,
                blurPipeDesc,
                m_SSAOBlurredFramebuffer->getFramebufferInfo(),
                0x424C5552ULL
            );
        }

        return m_GBufferBindingLayout && m_SSAOBindingLayout && m_SSAOBlurBindingLayout && m_DeferredLightingBindingLayout;
    }

    nvrhi::BindingSetHandle NVRHISceneRenderer::GetOrCreateGBufferBindingSet(
        nvrhi::ITexture* albedo,
        nvrhi::ITexture* normal,
        nvrhi::ITexture* rough,
        nvrhi::ITexture* metal,
        nvrhi::ITexture* emissive
    ) {
        if (!m_GBufferBindingLayout) {
            InitDeferredPipelines();
        }
        if (!m_GBufferBindingLayout) return nullptr;

        MaterialBindingKey key{ albedo, normal, rough, metal, emissive };
        auto it = m_GBufferBindingSetCache.find(key);
        if (it != m_GBufferBindingSetCache.end()) {
            return it->second;
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev) return nullptr;

        if (!m_InstanceBuffer || !m_GPUMaterialBuffer || !m_CompactedDrawArgsBuffer) {
            CreateGPUDrivenResources();
        }

        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_SceneCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(1, m_ObjectCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(2, m_MaterialCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(0, albedo));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, normal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(2, rough));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(3, metal));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(4, emissive));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(5, m_InstanceBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(6, m_CompactedDrawArgsBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(7, m_GPUMaterialBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Sampler(0, m_DefaultSampler.Get()));

        auto set = dev->createBindingSet(setDesc, m_GBufferBindingLayout.Get());
        if (set) {
            m_GBufferBindingSetCache[key] = set;
        }
        return set;
    }



    nvrhi::IGraphicsPipeline* NVRHISceneRenderer::GetOrCreateMaterialGBufferPipeline(const Ref<MaterialAsset>& mat, bool async) {
        if (!mat) {
            return m_GBufferPipeline.Get();
        }
        const auto& proxy = mat->GetRenderProxy();
        if (proxy.StaticKey == 0 || proxy.CompiledHLSL.empty()) {
            return m_GBufferPipeline.Get();
        }

        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (!dev || !m_GBufferFramebuffer || !m_InputLayout || !m_GBufferBindingLayout) {
            return m_GBufferPipeline.Get();
        }

        const bool isMasked = (mat->Properties.BlendMode == EBlendMode::Masked);
        uint32_t clipBits = 0;
        if (isMasked) {
            float clipVal = glm::clamp(mat->Properties.OpacityMaskClipValue, 0.0f, 1.0f);
            clipBits = static_cast<uint32_t>(std::round(clipVal * 1000.0f));
        }
        uint64_t pipelineKey = (0x47425547ULL ^ proxy.StaticKey) ^ (isMasked ? (0x4D41534BULL | (static_cast<uint64_t>(clipBits) << 32)) : 0ULL);
        const auto& fbInfo = m_GBufferFramebuffer->getFramebufferInfo();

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
            return m_FallbackGBufferPipeline ? m_FallbackGBufferPipeline.Get() : m_GBufferPipeline.Get();
        }

        // 4. Compile or retrieve cached shader (instant on cache hit / worker completion)
        nvrhi::ShaderHandle ps = NVRHIPipelineCache::Get().GetOrCreateShader(dev, opt);
        if (ps) {
            nvrhi::GraphicsPipelineDesc gbufferPipeDesc;
            gbufferPipeDesc.setInputLayout(m_InputLayout.Get());
            gbufferPipeDesc.setVertexShader(m_GBufferVS.Get());
            gbufferPipeDesc.setPixelShader(ps.Get());
            gbufferPipeDesc.addBindingLayout(m_GBufferBindingLayout.Get());
            gbufferPipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            nvrhi::RenderState rs;
            rs.rasterState.setCullNone();
            rs.depthStencilState.setDepthTestEnable(true);
            rs.depthStencilState.setDepthWriteEnable(true);
            rs.depthStencilState.setDepthFunc(m_ReversedZEnabled ? nvrhi::ComparisonFunc::GreaterOrEqual : nvrhi::ComparisonFunc::LessOrEqual);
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
        return m_FallbackGBufferPipeline ? m_FallbackGBufferPipeline.Get() : m_GBufferPipeline.Get();
    }

    void NVRHISceneRenderer::PrewarmSceneMaterials(
        std::shared_ptr<Scene> scene,
        std::function<void(float progress, const std::string& status)> onProgress
    ) {
        if (!scene) return;
        auto dev = m_Device ? m_Device : NVRHIContext::GetDevice();
        if (!dev) return;

        if (onProgress) onProgress(0.65f, "Prewarming Deferred GBuffer & Shaders...");

        // 1. Ensure GBuffer framebuffer and base deferred pipelines exist
        if (!m_GBufferFramebuffer) {
            CreateGBufferResources(1920, 1080);
        }
        if (!m_GBufferPipeline) {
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