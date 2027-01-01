#include "NVRHIUIRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include "EmbeddedShaders.h"
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Core/Context/PaintContext.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Managers/FontManager.h"
#include "MSDFFontRenderer.h"
#include <nvrhi/utils.h>

#include <fstream>
#include <sstream>
#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Engivix::UI {

    static std::string LoadShaderSource(const std::string& relativePath) {
        std::vector<std::string> searchPaths = {
            relativePath,
            "../" + relativePath,
            "../../" + relativePath
        };

#ifdef _WIN32
        char exePathBuf[MAX_PATH] = { 0 };
        if (GetModuleFileNameA(NULL, exePathBuf, MAX_PATH) != 0) {
            std::filesystem::path exeDir = std::filesystem::path(exePathBuf).parent_path();
            searchPaths.push_back((exeDir / relativePath).string());
            searchPaths.push_back((exeDir / "../../../" / relativePath).string());
        }
#endif

        std::string vfsPath = VFS::Resolve(relativePath);
        if (!vfsPath.empty()) {
            searchPaths.insert(searchPaths.begin(), vfsPath);
        }

        for (const auto& path : searchPaths) {
            std::ifstream file(path);
            if (file.is_open()) {
                std::stringstream ss;
                ss << file.rdbuf();
                return ss.str();
            }
        }
        return "";
    }

    NVRHIUIRenderer::NVRHIUIRenderer() {
        m_InstanceData.reserve(MAX_UI_INSTANCES);
    }

    NVRHIUIRenderer::~NVRHIUIRenderer() {
        shutdown();
    }

    bool NVRHIUIRenderer::Init() {
        if (m_Initialized) return true;

        auto dev = NVRHIContext::GetDevice();
        if (!dev) {
            ENG_CORE_WARN("[NVRHIUIRenderer] NVRHI Device is not available during Init.");
            return false;
        }

        NVRHIBackend backend = NVRHIContext::GetBackend();
        std::string hlslSource = LoadShaderSource("EngineContent/Shaders/NVRHI/Renderer2D_UI.hlsl");
        if (hlslSource.empty()) {
            hlslSource = std::string(EmbeddedShaders::Renderer2D_UI);
        }
        if (hlslSource.empty()) {
            ENG_CORE_ERROR("[NVRHIUIRenderer] Failed to load Renderer2D_UI.hlsl!");
            return false;
        }

        ShaderCompileOptions vsOpt;
        vsOpt.source = hlslSource;
        vsOpt.entryPoint = "mainVS";
        vsOpt.stage = nvrhi::ShaderType::Vertex;
        vsOpt.targetBackend = backend;
        vsOpt.debugName = "Renderer2D_UI_VS";
        m_VertexShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, vsOpt);

        ShaderCompileOptions psOpt;
        psOpt.source = hlslSource;
        psOpt.entryPoint = "mainPS";
        psOpt.stage = nvrhi::ShaderType::Pixel;
        psOpt.targetBackend = backend;
        psOpt.debugName = "Renderer2D_UI_PS";
        m_PixelShader = NVRHIPipelineCache::Get().GetOrCreateShader(dev, psOpt);

        if (!m_VertexShader || !m_PixelShader) {
            ENG_CORE_ERROR("[NVRHIUIRenderer] Failed to compile UI shaders!");
            return false;
        }

        // Input Layout: Buffer 0 = Per-vertex, Buffer 1 = Per-instance
        nvrhi::VertexAttributeDesc attributes[] = {
            // Buffer 0 (Unit Quad Geometry)
            nvrhi::VertexAttributeDesc()
                .setName("POSITION")
                .setFormat(nvrhi::Format::RGB32_FLOAT)
                .setBufferIndex(0)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadVertex, Position)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadVertex)))
                .setIsInstanced(false),
            nvrhi::VertexAttributeDesc()
                .setName("TEXCOORD")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setBufferIndex(0)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadVertex, TexCoord)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadVertex)))
                .setIsInstanced(false),

            // Buffer 1 (Per-instance attributes)
            nvrhi::VertexAttributeDesc()
                .setName("COLOR")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, Color)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("PACKED_DATA")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, PackedData)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("DIMENSIONS")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, Dimensions)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("CORNER_RADII")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, CornerRadii)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("BORDER_COLOR")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, BorderColor)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("SHADOW_BLUR")
                .setFormat(nvrhi::Format::R32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, ShadowBlur)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("SHADOW_OFFSET")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, ShadowOffset)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("SHADOW_COLOR")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, ShadowColor)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("CLIP_RECT")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, ClipRect)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("CLIP_CORNER_RADII")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, ClipCornerRadii)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("UV_RECT")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, UVRect)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("INSTANCE_POS")
                .setFormat(nvrhi::Format::RGB32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, Position)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("COLOR_END")
                .setFormat(nvrhi::Format::RGBA32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, ColorEnd)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true),
            nvrhi::VertexAttributeDesc()
                .setName("GRADIENT_PARAMS")
                .setFormat(nvrhi::Format::RG32_FLOAT)
                .setBufferIndex(1)
                .setOffset(static_cast<uint32_t>(offsetof(NVRHIUIQuadInstance, GradientParams)))
                .setElementStride(static_cast<uint32_t>(sizeof(NVRHIUIQuadInstance)))
                .setIsInstanced(true)
        };

        m_InputLayout = dev->createInputLayout(attributes, static_cast<uint32_t>(std::size(attributes)), m_VertexShader.Get());
        if (!m_InputLayout) {
            ENG_CORE_ERROR("[NVRHIUIRenderer] Failed to create input layout.");
            return false;
        }

        // Binding Layout: b0 (ViewProjectionCB), t0 (Texture), s0 (Sampler)
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::All;
        layoutDesc.bindings = {
            nvrhi::BindingLayoutItem::VolatileConstantBuffer(0),
            nvrhi::BindingLayoutItem::Texture_SRV(0),
            nvrhi::BindingLayoutItem::Sampler(0)
        };
        m_BindingLayout = dev->createBindingLayout(layoutDesc);
        if (!m_BindingLayout) {
            ENG_CORE_ERROR("[NVRHIUIRenderer] Failed to create binding layout.");
            return false;
        }

        // Linear clamp sampler
        nvrhi::SamplerDesc samplerDesc;
        samplerDesc.setAllFilters(true);
        samplerDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Clamp);
        m_Sampler = dev->createSampler(samplerDesc);

        // Constant Buffer for ViewProjection + ScreenParams
        struct ViewProjectionCBData {
            glm::mat4 ViewProjection;
            glm::vec4 ScreenParams;
        };
        static_assert(offsetof(ViewProjectionCBData, ViewProjection) == 0);
        static_assert(offsetof(ViewProjectionCBData, ScreenParams) == 64);
        static_assert(sizeof(ViewProjectionCBData) == 80);
        static_assert((sizeof(ViewProjectionCBData) % 16) == 0);
        nvrhi::BufferDesc cbDesc;
        cbDesc.byteSize = sizeof(ViewProjectionCBData);
        cbDesc.isConstantBuffer = true;
        cbDesc.isVolatile = true;
        cbDesc.maxVersions = 16;
        cbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
        cbDesc.keepInitialState = true;
        cbDesc.debugName = "NVRHIUI_ViewProjectionCB";
        m_ViewProjectionCB = dev->createBuffer(cbDesc);

        // Unit Quad Static Vertex Buffer
        NVRHIUIQuadVertex quadVertices[4] = {
            { {-0.5f, -0.5f, 0.0f}, {0.0f, 0.0f} },
            { { 0.5f, -0.5f, 0.0f}, {1.0f, 0.0f} },
            { { 0.5f,  0.5f, 0.0f}, {1.0f, 1.0f} },
            { {-0.5f,  0.5f, 0.0f}, {0.0f, 1.0f} }
        };

        nvrhi::BufferDesc vbDesc;
        vbDesc.byteSize = sizeof(quadVertices);
        vbDesc.isVertexBuffer = true;
        vbDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
        vbDesc.keepInitialState = true;
        vbDesc.debugName = "NVRHIUI_QuadStaticVB";
        m_StaticQuadVB = dev->createBuffer(vbDesc);

        uint16_t quadIndices[6] = { 0, 1, 2, 2, 3, 0 };
        nvrhi::BufferDesc ibDesc;
        ibDesc.byteSize = sizeof(quadIndices);
        ibDesc.isIndexBuffer = true;
        ibDesc.initialState = nvrhi::ResourceStates::IndexBuffer;
        ibDesc.keepInitialState = true;
        ibDesc.debugName = "NVRHIUI_QuadStaticIB";
        m_StaticQuadIB = dev->createBuffer(ibDesc);

        // Dynamic Instance Buffer
        nvrhi::BufferDesc instDesc;
        instDesc.byteSize = sizeof(NVRHIUIQuadInstance) * MAX_UI_INSTANCES;
        instDesc.isVertexBuffer = true;
        instDesc.initialState = nvrhi::ResourceStates::VertexBuffer;
        instDesc.keepInitialState = true;
        instDesc.debugName = "NVRHIUI_InstanceBuffer";
        m_InstanceBuffer = dev->createBuffer(instDesc);

        // Default 1x1 White Texture
        nvrhi::TextureDesc whiteDesc;
        whiteDesc.width = 1;
        whiteDesc.height = 1;
        whiteDesc.format = nvrhi::Format::RGBA8_UNORM;
        whiteDesc.dimension = nvrhi::TextureDimension::Texture2D;
        whiteDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        whiteDesc.keepInitialState = true;
        whiteDesc.debugName = "NVRHIUI_DefaultWhite";
        m_DefaultWhiteTexture = dev->createTexture(whiteDesc);

        // Upload static quad geometry using an independent dedicated command list
        auto uploadCl = NVRHIDeviceManager::Get().CreateCommandList();
        if (uploadCl) {
            uploadCl->open();
            uploadCl->writeBuffer(m_StaticQuadVB.Get(), quadVertices, sizeof(quadVertices));
            uploadCl->writeBuffer(m_StaticQuadIB.Get(), quadIndices, sizeof(quadIndices));

            uint32_t whitePixel = 0xFFFFFFFF;
            uploadCl->writeTexture(m_DefaultWhiteTexture.Get(), 0, 0, &whitePixel, sizeof(uint32_t));

            // Initialize 2048x2048 Dynamic UI Texture Atlas for icons and thumbnails
            if (m_DynamicAtlas.Init(dev, m_BindingLayout.Get(), m_Sampler.Get())) {
                m_DynamicAtlas.FlushPendingUploads(uploadCl);
            }

            uploadCl->close();
            dev->executeCommandList(uploadCl);
        }

        m_Initialized = true;
        ENG_CORE_INFO("[NVRHIUIRenderer] Successfully initialized Slate NVRHI UI Pipeline (D3D11/D3D12/Vulkan).");
        return true;
    }

    void NVRHIUIRenderer::shutdown() {
        m_Pipeline = nullptr;
        m_BindingLayout = nullptr;
        m_InputLayout = nullptr;
        m_VertexShader = nullptr;
        m_PixelShader = nullptr;
        m_Sampler = nullptr;
        m_DefaultWhiteTexture = nullptr;
        m_FontAtlasTexture = nullptr;
        m_IconAtlasTextures.clear();
        m_DynamicAtlas.Shutdown();
        m_StaticQuadVB = nullptr;
        m_StaticQuadIB = nullptr;
        m_InstanceBuffer = nullptr;
        m_ViewProjectionCB = nullptr;
        m_BindingSets.clear();
        m_Initialized = false;
    }

    nvrhi::IFramebuffer* NVRHIUIRenderer::GetTargetFramebuffer() const {
        if (m_CustomFramebuffer) return m_CustomFramebuffer;
        return NVRHIDeviceManager::Get().GetCurrentFramebuffer();
    }

    void NVRHIUIRenderer::EnsureFontAtlasTexture() {
        if (m_FontAtlasTexture) return;
        auto dev = NVRHIContext::GetDevice();
        auto cl = NVRHIContext::GetCommandList();
        if (!dev || !cl) return;

        auto fontRenderer = FontManager::get().getFont();
        if (auto msdfFont = dynamic_cast<const MSDFFontRenderer*>(fontRenderer.get())) {
            int w = 0, h = 0;
            const uint8_t* pixels = msdfFont->getRawAtlasPixels(w, h);
            if (pixels && w > 0 && h > 0) {
                nvrhi::TextureDesc desc;
                desc.width = static_cast<uint32_t>(w);
                desc.height = static_cast<uint32_t>(h);
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "NVRHIUI_FontAtlas";
                m_FontAtlasTexture = dev->createTexture(desc);

                cl->writeTexture(m_FontAtlasTexture.Get(), 0, 0, pixels, static_cast<size_t>(w) * 4);
                ENG_CORE_INFO("[NVRHIUIRenderer] Uploaded MSDF font atlas to NVRHI texture {}x{}", w, h);
            }
        }
    }

    void NVRHIUIRenderer::EnsureIconAtlasTexture(int size) {
        if (m_DynamicAtlas.IsIconTierPacked(size)) return;
        if (m_DynamicAtlas.HasIconTierFailed(size)) {
            // Tier previously failed packing into dynamic atlas; ensure fallback texture is created once
            if (m_IconAtlasTextures.find(size) != m_IconAtlasTextures.end()) return;
            auto dev = NVRHIContext::GetDevice();
            auto cl = NVRHIContext::GetCommandList();
            if (!dev || !cl) return;

            int w = 0, h = 0;
            const uint8_t* pixels = IconLibrary::get().getRawAtlasPixels(size, w, h);
            if (pixels && w > 0 && h > 0) {
                nvrhi::TextureDesc desc;
                desc.width = static_cast<uint32_t>(w);
                desc.height = static_cast<uint32_t>(h);
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "NVRHIUI_IconAtlas_" + std::to_string(size);
                auto iconTex = dev->createTexture(desc);

                cl->writeTexture(iconTex.Get(), 0, 0, pixels, static_cast<size_t>(w) * 4);
                m_IconAtlasTextures[size] = iconTex;
                ENG_CORE_INFO("[NVRHIUIRenderer] Uploaded fallback icon atlas ({}px) to NVRHI texture {}x{}", size, w, h);
            }
            return;
        }

        auto dev = NVRHIContext::GetDevice();
        auto cl = NVRHIContext::GetCommandList();
        if (!dev) return;

        if (m_DynamicAtlas.PackIconLibraryAtlas(size, 2)) {
            if (cl) {
                m_DynamicAtlas.FlushPendingUploads(cl);
            }
        } else {
            // Fallback: standalone individual texture if atlas packing failed
            if (m_IconAtlasTextures.find(size) != m_IconAtlasTextures.end()) return;
            if (!cl) return;

            int w = 0, h = 0;
            const uint8_t* pixels = IconLibrary::get().getRawAtlasPixels(size, w, h);
            if (pixels && w > 0 && h > 0) {
                nvrhi::TextureDesc desc;
                desc.width = static_cast<uint32_t>(w);
                desc.height = static_cast<uint32_t>(h);
                desc.format = nvrhi::Format::RGBA8_UNORM;
                desc.dimension = nvrhi::TextureDimension::Texture2D;
                desc.initialState = nvrhi::ResourceStates::ShaderResource;
                desc.keepInitialState = true;
                desc.debugName = "NVRHIUI_IconAtlas_" + std::to_string(size);
                auto iconTex = dev->createTexture(desc);

                cl->writeTexture(iconTex.Get(), 0, 0, pixels, static_cast<size_t>(w) * 4);
                m_IconAtlasTextures[size] = iconTex;
                ENG_CORE_INFO("[NVRHIUIRenderer] Uploaded fallback icon atlas ({}px) to NVRHI texture {}x{}", size, w, h);
            }
        }
    }

    nvrhi::ITexture* NVRHIUIRenderer::ResolveTexture(TextureHandle handle) {
        if (!handle) return m_DefaultWhiteTexture.Get();

        uintptr_t val = reinterpret_cast<uintptr_t>(handle);
        if (val == 0) return m_DefaultWhiteTexture.Get();

        // 1. Dynamic Atlas Texture Handle or direct pointer
        if (handle == m_DynamicAtlas.GetTextureHandle() ||
            handle == reinterpret_cast<TextureHandle>(m_DynamicAtlas.GetTexture())) {
            return m_DynamicAtlas.GetTexture();
        }

        // 2. Check if this key/handle was allocated in dynamic atlas (thumbnails)
        if (val != 0 && m_DynamicAtlas.HasAllocation(val)) {
            return m_DynamicAtlas.GetTexture();
        }

        // 3. Check if it's the font atlas texture handle
        if (m_FontAtlasTexture && handle == reinterpret_cast<TextureHandle>(m_FontAtlasTexture.Get())) {
            return m_FontAtlasTexture.Get();
        }
        auto font = FontManager::get().getFont();
        if (font) {
            FontTextureHandle fontTex = font->getAtlasTexture();
            if (fontTex != nullptr && handle == fontTex) {
                EnsureFontAtlasTexture();
                if (m_FontAtlasTexture) return m_FontAtlasTexture.Get();
            }
        }

        // 4. Check icon atlas sizes
        for (int sz : IconLibrary::get().getAvailableSizes()) {
            uint32_t atlasTex = IconLibrary::get().getAtlasTexture(sz);
            if (atlasTex != 0 && val == static_cast<uintptr_t>(atlasTex)) {
                EnsureIconAtlasTexture(sz);
                if (m_DynamicAtlas.IsIconTierPacked(sz)) {
                    return m_DynamicAtlas.GetTexture();
                }
                auto it = m_IconAtlasTextures.find(sz);
                if (it != m_IconAtlasTextures.end() && it->second) return it->second.Get();
            }
        }

        // 5. Valid NVRHI virtual memory pointer in 64-bit address space
        // (Used for Viewport RenderTarget textures or other nvrhi::ITexture* handles)
        // Synthetic handles are 32-bit values (< 0x100000000ULL, e.g. 0x20000000, 0x80000000, OpenGL IDs).
        // Real NVRHI 64-bit pointers reside at >= 0x100000000ULL on 64-bit Windows.
        if (val >= 0x100000000ULL) {
            return reinterpret_cast<nvrhi::ITexture*>(handle);
        }

        return m_DefaultWhiteTexture.Get();
    }

    nvrhi::IBindingSet* NVRHIUIRenderer::GetOrCreateBindingSet(nvrhi::ITexture* texture) {
        if (!texture) texture = m_DefaultWhiteTexture.Get();

        auto it = m_BindingSets.find(texture);
        if (it != m_BindingSets.end()) {
            return it->second.Get();
        }

        auto dev = NVRHIContext::GetDevice();
        if (!dev || !m_BindingLayout || !m_ViewProjectionCB || !m_Sampler) return nullptr;

        try {
            nvrhi::BindingSetDesc desc;
            desc.bindings = {
                nvrhi::BindingSetItem::ConstantBuffer(0, m_ViewProjectionCB.Get()),
                nvrhi::BindingSetItem::Texture_SRV(0, texture),
                nvrhi::BindingSetItem::Sampler(0, m_Sampler.Get())
            };

            auto bs = dev->createBindingSet(desc, m_BindingLayout.Get());
            if (bs) {
                m_BindingSets[texture] = bs;
                return bs.Get();
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("[NVRHIUIRenderer] Exception creating binding set: {}", e.what());
        } catch (...) {
            ENG_CORE_ERROR("[NVRHIUIRenderer] Unknown exception creating binding set");
        }
        return nullptr;
    }

    void NVRHIUIRenderer::beginFrame(const glm::mat4& projection) {
        if (!m_Initialized) {
            Init();
        }

        m_drawCallCount = 0;
        m_clipStack.clear();
        m_clipCornerRadiiStack.clear();
        m_currentClipRect = {-1.0f, -1.0f, -1.0f, -1.0f};
        m_currentClipCornerRadii = glm::vec4(0.0f);
        m_elementList.Clear();
        m_activeElementList = nullptr;
        m_InstanceData.clear();
        m_CurrentProjection = projection;

        // Ensure command list is open
        NVRHIDeviceManager::Get().EnsureCommandListOpen();

        auto cl = NVRHIContext::GetCommandList();
        auto targetFB = GetTargetFramebuffer();
        if (cl && targetFB && NVRHIDeviceManager::Get().IsCommandListOpen()) {
            nvrhi::utils::ClearColorAttachment(cl, targetFB, 0, nvrhi::Color(0.07f, 0.08f, 0.10f, 1.0f));
        }

        // Update ViewProjection Constant Buffer
        if (m_ViewProjectionCB) {
            if (cl && NVRHIDeviceManager::Get().IsCommandListOpen()) {
                float vpW = m_viewportSize.x > 0.0f ? m_viewportSize.x : (targetFB ? static_cast<float>(targetFB->getFramebufferInfo().width) : static_cast<float>(NVRHIDeviceManager::Get().GetWidth()));
                float vpH = m_viewportSize.y > 0.0f ? m_viewportSize.y : (targetFB ? static_cast<float>(targetFB->getFramebufferInfo().height) : static_cast<float>(NVRHIDeviceManager::Get().GetHeight()));
                if (vpW <= 0.0f) vpW = 1920.0f;
                if (vpH <= 0.0f) vpH = 1080.0f;

                struct ViewProjectionCBData {
                    glm::mat4 ViewProjection;
                    glm::vec4 ScreenParams;
                } cbData;
                cbData.ViewProjection = glm::orthoLH_ZO(0.0f, vpW, vpH, 0.0f, -100.0f, 100.0f);
                cbData.ScreenParams = glm::vec4(vpW, vpH, 1.0f / vpW, 1.0f / vpH);

                cl->writeBuffer(m_ViewProjectionCB.Get(), &cbData, sizeof(cbData));
            }
        }
    }

    void NVRHIUIRenderer::endFrame() {
        if (m_useSlateBatching && !m_elementList.IsEmpty()) {
            try {
                BatchAndRender(m_elementList);
            } catch (const std::exception& e) {
                ENG_CORE_ERROR("[NVRHIUIRenderer::endFrame] Exception: {}", e.what());
            } catch (...) {
                ENG_CORE_ERROR("[NVRHIUIRenderer::endFrame] Unknown exception");
            }
            m_elementList.Clear();
        }
        m_activeElementList = nullptr;
    }

    void NVRHIUIRenderer::setGlobalAlpha(float alpha) {
        m_globalAlpha = alpha;
    }

    void NVRHIUIRenderer::setRenderLayer(RenderLayer layer) {
        m_currentLayer = layer;
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().SetRenderLayer(layer);
        }
    }

    void NVRHIUIRenderer::setViewport(float width, float height) {
        m_viewportSize = {width, height};
    }

    void NVRHIUIRenderer::setClearColor(const glm::vec4& color) {
    }

    int NVRHIUIRenderer::getDrawCallCount() const {
        return m_drawCallCount;
    }

    RenderLayer NVRHIUIRenderer::getRenderLayer() const {
        return m_currentLayer;
    }

    void NVRHIUIRenderer::setDPIScale(float scale) {
        if (scale > 0.0f) {
            m_dpiScale = scale;
        }
    }

    void NVRHIUIRenderer::clearTextureCache() {
        m_BindingSets.clear();
    }

    uint32_t NVRHIUIRenderer::GetCurrentEffectiveLayerId() const {
        uint32_t base = static_cast<uint32_t>(m_currentLayer) * 10000;
        if (m_useSlateBatching && m_activeElementList) {
            base += m_activeElementList->GetCurrentLayerId();
        }
        return base;
    }

    float NVRHIUIRenderer::getCurrentZ() const {
        float layerBase = static_cast<float>(m_currentLayer) * 0.1f;
        if (m_useSlateBatching && m_activeElementList) {
            layerBase += static_cast<float>(m_activeElementList->GetCurrentLayerId()) * 0.0001f;
        }
        return layerBase;
    }

    void NVRHIUIRenderer::DrawTree(const Ref<SWidget>& root, const Geometry& rootGeometry) {
        if (!root) return;
        if (m_useSlateBatching) {
            m_elementList.Clear();
            m_activeElementList = &m_elementList;
            PaintContext context{ *this, rootGeometry };
            context.elementList = &m_elementList;
            context.layerId = static_cast<uint32_t>(m_currentLayer);
            try {
                root->paint(context);
                BatchAndRender(m_elementList);
            } catch (const std::exception& e) {
                ENG_CORE_ERROR("[NVRHIUIRenderer::DrawTree] Exception during paint/batch: {}", e.what());
            } catch (...) {
                ENG_CORE_ERROR("[NVRHIUIRenderer::DrawTree] Unknown exception during paint/batch");
            }
            m_elementList.Clear();
            m_activeElementList = nullptr;
        } else {
            PaintContext context{ *this, rootGeometry };
            try {
                root->paint(context);
            } catch (const std::exception& e) {
                ENG_CORE_ERROR("[NVRHIUIRenderer::DrawTree] Exception during root->paint: {}", e.what());
            } catch (...) {
                ENG_CORE_ERROR("[NVRHIUIRenderer::DrawTree] Unknown exception during root->paint");
            }
        }
    }

    void NVRHIUIRenderer::BatchAndRender(const FSlateWindowElementList& elementList) {
        if (!m_Initialized) return;

        NVRHIDeviceManager::Get().EnsureCommandListOpen();
        auto dev = NVRHIContext::GetDevice();
        auto cl = NVRHIContext::GetCommandList();
        nvrhi::IFramebuffer* targetFB = GetTargetFramebuffer();
        if (!dev || !cl || !targetFB || !NVRHIDeviceManager::Get().IsCommandListOpen()) return;

        // Flush any pending dynamic atlas uploads (thumbnails & icons)
        m_DynamicAtlas.FlushPendingUploads(cl);

        // Ensure font atlas texture is initialized
        EnsureFontAtlasTexture();
        auto font = FontManager::get().getFont();
        FontTextureHandle fontAtlasTex = font ? font->getAtlasTexture() : nullptr;

        // Preprocess elements: coalesce icons and thumbnails into the shared dynamic atlas texture
        FSlateWindowElementList atlasElementList;
        atlasElementList.SetRenderLayer(elementList.GetRenderLayer());

        for (const auto& elem : elementList.GetElements()) {
            FSlateDrawElement transformed = elem;
            uintptr_t val = reinterpret_cast<uintptr_t>(elem.Texture);

            // If elem has no texture, it's a solid / vector shape.
            // Never remap null texture to icon atlas or dynamic atlas!
            if (!elem.Texture || val == 0) {
                atlasElementList.AddElement(transformed);
                continue;
            }

            // 0. Check if this is a text element or matches the font atlas handle
            if (elem.Type == ESlateElementType::Text || (fontAtlasTex && elem.Texture == fontAtlasTex)) {
                if (m_FontAtlasTexture) {
                    transformed.Texture = reinterpret_cast<TextureHandle>(m_FontAtlasTexture.Get());
                }
                atlasElementList.AddElement(transformed);
                continue;
            }

            bool remapped = false;
            // 1. Check if elem.Texture is an IconLibrary atlas handle
            for (int sz : IconLibrary::get().getAvailableSizes()) {
                uint32_t atlasTex = IconLibrary::get().getAtlasTexture(sz);
                if (atlasTex != 0 && val == static_cast<uintptr_t>(atlasTex)) {
                    EnsureIconAtlasTexture(sz);
                    if (m_DynamicAtlas.IsIconTierPacked(sz)) {
                        transformed.UVRect = m_DynamicAtlas.RemapIconUV(sz, elem.UVRect);
                        transformed.Texture = m_DynamicAtlas.GetTextureHandle();
                        remapped = true;
                    } else {
                        auto it = m_IconAtlasTextures.find(sz);
                        if (it != m_IconAtlasTextures.end() && it->second) {
                            transformed.Texture = reinterpret_cast<TextureHandle>(it->second.Get());
                            remapped = true;
                        }
                    }
                    break;
                }
            }

            // 2. Check if elem.Texture is an allocated thumbnail in dynamic atlas
            if (!remapped && val != 0 && m_DynamicAtlas.HasAllocation(val)) {
                transformed.UVRect = m_DynamicAtlas.RemapThumbnailUV(val, elem.UVRect);
                transformed.Texture = m_DynamicAtlas.GetTextureHandle();
            } else if (!remapped && val < 0x100000000ULL && val != 0) {
                // Any 32-bit handle not found in dynamic atlas or icon library: fallback to white
                transformed.Texture = reinterpret_cast<TextureHandle>(m_DefaultWhiteTexture.Get());
            }

            atlasElementList.AddElement(transformed);
        }

        m_slateBatcher.BuildBatches(atlasElementList);
        const auto& batches = m_slateBatcher.GetBatches();
        if (batches.empty()) return;

        // Ensure Graphics Pipeline exists for this framebuffer format
        if (!m_Pipeline) {
            nvrhi::GraphicsPipelineDesc pipeDesc;
            pipeDesc.setInputLayout(m_InputLayout.Get());
            pipeDesc.setVertexShader(m_VertexShader.Get());
            pipeDesc.setPixelShader(m_PixelShader.Get());
            pipeDesc.addBindingLayout(m_BindingLayout.Get());
            pipeDesc.setPrimType(nvrhi::PrimitiveType::TriangleList);

            // Alpha blending: SrcAlpha / InvSrcAlpha
            nvrhi::BlendState blendState;
            blendState.targets[0]
                .setBlendEnable(true)
                .setSrcBlend(nvrhi::BlendFactor::SrcAlpha)
                .setDestBlend(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOp(nvrhi::BlendOp::Add)
                .setSrcBlendAlpha(nvrhi::BlendFactor::One)
                .setDestBlendAlpha(nvrhi::BlendFactor::InvSrcAlpha)
                .setBlendOpAlpha(nvrhi::BlendOp::Add);

            nvrhi::RasterState rasterState;
            rasterState.cullMode = nvrhi::RasterCullMode::None;
            rasterState.fillMode = nvrhi::RasterFillMode::Solid;
            rasterState.scissorEnable = false;
            rasterState.depthClipEnable = false;

            nvrhi::DepthStencilState depthState;
            depthState.depthTestEnable = false;
            depthState.depthWriteEnable = false;

            nvrhi::RenderState renderState;
            renderState.blendState = blendState;
            renderState.rasterState = rasterState;
            renderState.depthStencilState = depthState;
            pipeDesc.setRenderState(renderState);

            m_Pipeline = dev->createGraphicsPipeline(pipeDesc, targetFB);
            if (!m_Pipeline) {
                ENG_CORE_ERROR("[NVRHIUIRenderer] Failed to create graphics pipeline.");
                return;
            }
        }

        // Always update ViewProjection CB right before draw submission
        float vpW = m_viewportSize.x > 0.0f ? m_viewportSize.x : static_cast<float>(targetFB->getFramebufferInfo().width);
        float vpH = m_viewportSize.y > 0.0f ? m_viewportSize.y : static_cast<float>(targetFB->getFramebufferInfo().height);
        if (vpW <= 0.0f) vpW = static_cast<float>(NVRHIDeviceManager::Get().GetWidth());
        if (vpH <= 0.0f) vpH = static_cast<float>(NVRHIDeviceManager::Get().GetHeight());
        if (vpW <= 0.0f) vpW = 1920.0f;
        if (vpH <= 0.0f) vpH = 1080.0f;

        if (m_ViewProjectionCB) {
            struct ViewProjectionCBData {
                glm::mat4 ViewProjection;
                glm::vec4 ScreenParams;
            } cbData;
            cbData.ViewProjection = glm::orthoLH_ZO(0.0f, vpW, vpH, 0.0f, -100.0f, 100.0f);
            cbData.ScreenParams = glm::vec4(vpW, vpH, 1.0f / vpW, 1.0f / vpH);
            cl->writeBuffer(m_ViewProjectionCB.Get(), &cbData, sizeof(cbData));
        }

        // Collect instance data (reuse member buffer to avoid per-frame heap allocation)
        m_InstanceData.clear();
        m_DispatchList.clear();
        if (m_DispatchList.capacity() < batches.size()) {
            m_DispatchList.reserve(batches.size());
        }

        for (const auto& batch : batches) {
            uint32_t startIdx = static_cast<uint32_t>(m_InstanceData.size());
            nvrhi::ITexture* tex = ResolveTexture(batch.Key.Texture);

            for (const auto& elem : batch.Elements) {
                if (m_InstanceData.size() >= MAX_UI_INSTANCES) break;

                float effectType = 1.0f; // Default: UI Box SDF (rect, rounded corners, border, shadow)
                float rotation = 0.0f;
                float gradientType = -1.0f;

                if (elem.Type == ESlateElementType::Text) {
                    effectType = 2.0f; // MTSDF Text
                } else if (elem.Type == ESlateElementType::Gradient) {
                    effectType = 1.0f;
                    gradientType = elem.Rotation;
                } else if (elem.Rotation == 3.0f) {
                    effectType = 3.0f; // Triangle SDF
                } else if (elem.Rotation == 4.0f) {
                    effectType = 4.0f; // Annulus Sector SDF
                } else {
                    effectType = 1.0f; // UI Box SDF
                    rotation = elem.Rotation;
                }

                NVRHIUIQuadInstance inst{};
                inst.Position = glm::vec3(elem.Rect.x + elem.Rect.z * 0.5f, elem.Rect.y + elem.Rect.w * 0.5f, 0.0f);
                inst.Dimensions = glm::vec2(elem.Rect.z, elem.Rect.w);
                inst.Color = elem.TintColor;
                inst.Color.a *= m_globalAlpha;
                inst.PackedData = glm::vec4(0.0f, effectType, elem.BorderWidth, rotation);

                inst.CornerRadii = glm::vec4(elem.Corners.topLeft.radius, elem.Corners.topRight.radius,
                                             elem.Corners.bottomRight.radius, elem.Corners.bottomLeft.radius);
                inst.BorderColor = elem.BorderColor;
                inst.ShadowBlur = elem.ShadowBlur;
                inst.ShadowOffset = elem.ShadowOffset;
                inst.ShadowColor = elem.ShadowColor;
                inst.ClipRect = elem.ClipRect;
                inst.ClipCornerRadii = elem.ClipCornerRadii;
                inst.UVRect = elem.UVRect;
                inst.ColorEnd = elem.BorderColor; // For gradients
                inst.GradientParams = glm::vec2(gradientType, 0.0f);

                m_InstanceData.push_back(inst);
            }

            uint32_t count = static_cast<uint32_t>(m_InstanceData.size()) - startIdx;
            if (count > 0) {
                // Coalesce consecutive dispatches sharing the same bound texture:
                // ClipRect, ClipCornerRadii, EffectType, and UVRect are all per-instance attributes.
                if (!m_DispatchList.empty() && m_DispatchList.back().Texture == tex &&
                    m_DispatchList.back().InstanceStart + m_DispatchList.back().InstanceCount == startIdx) {
                    m_DispatchList.back().InstanceCount += count;
                } else {
                    m_DispatchList.push_back({ tex, startIdx, count });
                }
            }
        }

        if (m_InstanceData.empty()) return;

        // Write instance data to GPU
        cl->writeBuffer(m_InstanceBuffer.Get(), m_InstanceData.data(), m_InstanceData.size() * sizeof(NVRHIUIQuadInstance));

        // Build invariant graphics state once outside the per-batch loop
        nvrhi::GraphicsState baseState;
        baseState.setPipeline(m_Pipeline.Get());
        baseState.setFramebuffer(targetFB);
        baseState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(m_StaticQuadVB.Get()).setSlot(0).setOffset(0));
        baseState.addVertexBuffer(nvrhi::VertexBufferBinding().setBuffer(m_InstanceBuffer.Get()).setSlot(1).setOffset(0));
        baseState.setIndexBuffer(nvrhi::IndexBufferBinding().setBuffer(m_StaticQuadIB.Get()).setFormat(nvrhi::Format::R16_UINT).setOffset(0));
        baseState.viewport.addViewportAndScissorRect(nvrhi::Viewport(0.0f, vpW, 0.0f, vpH, 0.0f, 1.0f));

        nvrhi::DrawArguments args;
        args.vertexCount = 6;
        args.startIndexLocation = 0;
        args.startVertexLocation = 0;
        args.startInstanceLocation = 0;

        // Submit draw calls
        for (const auto& disp : m_DispatchList) {
            nvrhi::IBindingSet* bs = GetOrCreateBindingSet(disp.Texture);
            if (!bs) continue;

            nvrhi::GraphicsState state = baseState;
            state.vertexBuffers[1].offset = disp.InstanceStart * sizeof(NVRHIUIQuadInstance);
            state.addBindingSet(bs);

            args.instanceCount = disp.InstanceCount;

            cl->setGraphicsState(state);
            cl->drawIndexed(args);
            m_drawCallCount++;
        }

        static int s_RenderLogCount = 0;
        if (s_RenderLogCount++ < 3) {
            ENG_CORE_INFO("[NVRHIUIRenderer] Rendered frame #{}: batches={}, instances={}, drawCalls={}, targetFB={}x{}",
                s_RenderLogCount, batches.size(), m_InstanceData.size(), m_drawCallCount, (int)vpW, (int)vpH);
        }
    }

    void NVRHIUIRenderer::InvalidateRegion(const glm::vec4& rect) {
        if (rect.z <= 0.0f || rect.w <= 0.0f) return;
        if (m_hasDirtyRegion) {
            float minX = std::min(m_dirtyRegion.x, rect.x);
            float minY = std::min(m_dirtyRegion.y, rect.y);
            float maxX = std::max(m_dirtyRegion.x + m_dirtyRegion.z, rect.x + rect.z);
            float maxY = std::max(m_dirtyRegion.y + m_dirtyRegion.w, rect.y + rect.w);
            m_dirtyRegion = { minX, minY, maxX - minX, maxY - minY };
        } else {
            m_dirtyRegion = rect;
            m_hasDirtyRegion = true;
        }
    }

    void NVRHIUIRenderer::ClearDirtyRegions() {
        m_dirtyRegion = { 0.0f, 0.0f, 0.0f, 0.0f };
        m_hasDirtyRegion = false;
    }

    void NVRHIUIRenderer::beginViewportRenderPass(const glm::vec4& viewportRect) {
    }

    void NVRHIUIRenderer::endViewportRenderPass() {
    }

    void NVRHIUIRenderer::pushClipRect(const glm::vec4& rect) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().PushClip(rect);
        }
        m_clipStack.push_back(m_currentClipRect);
        m_clipCornerRadiiStack.push_back(m_currentClipCornerRadii);
        m_currentClipCornerRadii = glm::vec4(0.0f);
        if (m_currentClipRect.z < 0.0f) {
            m_currentClipRect = rect;
        } else {
            float x = std::max(m_currentClipRect.x, rect.x);
            float y = std::max(m_currentClipRect.y, rect.y);
            float r = std::min(m_currentClipRect.x + m_currentClipRect.z, rect.x + rect.z);
            float b = std::min(m_currentClipRect.y + m_currentClipRect.w, rect.y + rect.w);
            m_currentClipRect = {x, y, std::max(0.0f, r - x), std::max(0.0f, b - y)};
        }
    }

    void NVRHIUIRenderer::pushClipShape(const glm::vec4& rect, const CornerSpec& corners) {
        glm::vec4 radii(corners.topLeft.radius, corners.topRight.radius, corners.bottomRight.radius, corners.bottomLeft.radius);
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().PushClip(rect, radii);
        }
        m_clipStack.push_back(m_currentClipRect);
        m_clipCornerRadiiStack.push_back(m_currentClipCornerRadii);
        m_currentClipCornerRadii = radii;
        if (m_currentClipRect.z < 0.0f) {
            m_currentClipRect = rect;
        } else {
            float x = std::max(m_currentClipRect.x, rect.x);
            float y = std::max(m_currentClipRect.y, rect.y);
            float r = std::min(m_currentClipRect.x + m_currentClipRect.z, rect.x + rect.z);
            float b = std::min(m_currentClipRect.y + m_currentClipRect.w, rect.y + rect.w);
            m_currentClipRect = {x, y, std::max(0.0f, r - x), std::max(0.0f, b - y)};
        }
    }

    void NVRHIUIRenderer::popClipRect() {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            GetActiveElementListRef().PopClip();
        }
        if (!m_clipStack.empty()) {
            m_currentClipRect = m_clipStack.back();
            m_clipStack.pop_back();
        } else {
            m_currentClipRect = {-1.0f, -1.0f, -1.0f, -1.0f};
        }
        if (!m_clipCornerRadiiStack.empty()) {
            m_currentClipCornerRadii = m_clipCornerRadiiStack.back();
            m_clipCornerRadiiStack.pop_back();
        } else {
            m_currentClipCornerRadii = glm::vec4(0.0f);
        }
    }

    glm::vec4 NVRHIUIRenderer::getCurrentClipRect() const {
        return m_currentClipRect;
    }

    void NVRHIUIRenderer::resetClipping() {
        m_clipStack.clear();
        m_clipCornerRadiiStack.clear();
        m_currentClipRect = {-1.0f, -1.0f, -1.0f, -1.0f};
        m_currentClipCornerRadii = glm::vec4(0.0f);
    }

    void NVRHIUIRenderer::drawRect(const glm::vec4& rect, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, c);
            return;
        }
    }

    void NVRHIUIRenderer::drawGradientRect(const glm::vec4& rect, const glm::vec4& colorStart, const glm::vec4& colorEnd, EGradientType type, const glm::vec4& cornerRadii) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 cs = colorStart; cs.a *= m_globalAlpha;
            glm::vec4 ce = colorEnd; ce.a *= m_globalAlpha;
            CornerSpec corners;
            corners.topLeft.radius = cornerRadii.x;
            corners.topRight.radius = cornerRadii.y;
            corners.bottomRight.radius = cornerRadii.z;
            corners.bottomLeft.radius = cornerRadii.w;
            FSlateDrawElement::MakeGradient(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, cs, ce, static_cast<int>(type), corners);
            return;
        }
    }

    void NVRHIUIRenderer::drawRotatedRect(const glm::vec2& center, const glm::vec2& size, float rotation, const glm::vec4& color, float cornerRadius) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            CornerSpec corners(cornerRadius);
            glm::vec4 rect(center.x - size.x * 0.5f, center.y - size.y * 0.5f, size.x, size.y);
            FSlateDrawElement elem;
            elem.Type = ESlateElementType::Box;
            elem.LayerId = GetCurrentEffectiveLayerId();
            elem.Rect = rect;
            elem.TintColor = c;
            elem.Corners = corners;
            elem.Rotation = rotation;
            elem.ClipRect = GetActiveElementListRef().GetCurrentClipRect();
            elem.ClipCornerRadii = GetActiveElementListRef().GetCurrentClipCorners();
            GetActiveElementListRef().AddElement(elem);
            return;
        }
    }

    void NVRHIUIRenderer::drawRoundedRect(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            CornerSpec corners(cornerRadius);
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, c, corners);
            return;
        }
    }

    void NVRHIUIRenderer::drawRoundedRectStroke(const glm::vec4& rect, const glm::vec4& color, float cornerRadius, float lineWidth, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            CornerSpec corners(cornerRadius);
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, glm::vec4(0.0f), corners, lineWidth, c);
            return;
        }
    }

    void NVRHIUIRenderer::drawTexturedRoundedRect(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, float cornerRadius, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            CornerSpec corners(cornerRadius);
            FSlateDrawElement::MakeTexturedBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c, corners);
            return;
        }
    }

    void NVRHIUIRenderer::drawTexturedRect(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, bool useSDF) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            if (useSDF) {
                FSlateDrawElement::MakeText(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c);
            } else {
                FSlateDrawElement::MakeTexturedBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c);
            }
            return;
        }
    }

    void NVRHIUIRenderer::drawSDFText(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const glm::vec4& color, const FTextEffectsBase& effects) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            FSlateDrawElement::MakeText(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c, effects);
            return;
        }
    }

    void NVRHIUIRenderer::drawAnnulusSector(const glm::vec2& center, float innerRadius, float outerRadius, float startAngle, float endAngle, const glm::vec4& color, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            glm::vec4 rect(center.x - outerRadius, center.y - outerRadius, outerRadius * 2.0f, outerRadius * 2.0f);
            CornerSpec corners;
            corners.setRadii(innerRadius, outerRadius, startAngle, endAngle);
            FSlateDrawElement elem;
            elem.Type = ESlateElementType::Box;
            elem.LayerId = GetCurrentEffectiveLayerId();
            elem.Rect = rect;
            elem.TintColor = c;
            elem.Corners = corners;
            elem.Rotation = 4.0f; // EffectType = 4.0
            elem.ClipRect = GetActiveElementListRef().GetCurrentClipRect();
            elem.ClipCornerRadii = GetActiveElementListRef().GetCurrentClipCorners();
            GetActiveElementListRef().AddElement(elem);
            return;
        }
    }

    void NVRHIUIRenderer::drawTriangle(const glm::vec2& p0, const glm::vec2& p1, const glm::vec2& p2, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            float minX = std::min({p0.x, p1.x, p2.x});
            float minY = std::min({p0.y, p1.y, p2.y});
            float maxX = std::max({p0.x, p1.x, p2.x});
            float maxY = std::max({p0.y, p1.y, p2.y});
            glm::vec4 rect(minX, minY, maxX - minX, maxY - minY);
            CornerSpec corners;
            corners.setRadii(p0.x, p0.y, p1.x, p1.y);
            FSlateDrawElement elem;
            elem.Type = ESlateElementType::Box;
            elem.LayerId = GetCurrentEffectiveLayerId();
            elem.Rect = rect;
            elem.TintColor = c;
            elem.Corners = corners;
            elem.BorderColor = glm::vec4(p2.x, p2.y, 0.0f, 0.0f);
            elem.Rotation = 3.0f; // EffectType = 3.0
            elem.ClipRect = GetActiveElementListRef().GetCurrentClipRect();
            elem.ClipCornerRadii = GetActiveElementListRef().GetCurrentClipCorners();
            GetActiveElementListRef().AddElement(elem);
            return;
        }
    }

    void NVRHIUIRenderer::drawIcon(const glm::vec4& rect, const std::string& iconName, const glm::vec4& color) {
        const auto& icon = IconLibrary::get().getIcon(iconName);
        if (!icon.isValid) return;

        EnsureIconAtlasTexture(32);
        glm::vec4 uvRect(icon.uvMin.x, icon.uvMin.y, icon.uvMax.x - icon.uvMin.x, icon.uvMax.y - icon.uvMin.y);

        if (m_DynamicAtlas.IsIconTierPacked(32)) {
            glm::vec4 remappedUV = m_DynamicAtlas.RemapIconUV(32, uvRect);
            drawTexturedRect(rect, remappedUV, m_DynamicAtlas.GetTextureHandle(), color, false);
        } else {
            drawTexturedRect(rect, uvRect, toTextureHandle(IconLibrary::get().getAtlasTexture(32)), color, false);
        }
    }

    void NVRHIUIRenderer::drawBlurredRect(const glm::vec4& rect, const glm::vec4& blurColor, float blurStrength, float cornerRadius) {
        drawRoundedRect(rect, blurColor, cornerRadius);
    }

    void NVRHIUIRenderer::drawShape(const glm::vec4& rect, const CornerSpec& corners, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, c, corners);
            return;
        }
    }

    void NVRHIUIRenderer::drawTexturedShape(const glm::vec4& rect, const glm::vec4& uvRect, TextureHandle texture, const CornerSpec& corners, const glm::vec4& color) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            FSlateDrawElement::MakeTexturedBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, texture, uvRect, c, corners);
            return;
        }
    }

    void NVRHIUIRenderer::drawShapeOutline(const glm::vec4& rect, const CornerSpec& corners, const glm::vec4& color, float lineWidth, int segments) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = color; c.a *= m_globalAlpha;
            FSlateDrawElement::MakeBox(GetActiveElementListRef(), GetCurrentEffectiveLayerId(), rect, glm::vec4(0.0f), corners, lineWidth, c);
            return;
        }
    }

    void NVRHIUIRenderer::drawAdvancedRect(const glm::vec4& rect, const FAdvancedRectEffects& effects) {
        if (m_useSlateBatching && !m_isDispatchingBatches) {
            glm::vec4 c = effects.color; c.a *= m_globalAlpha;
            FSlateDrawElement elem;
            elem.Type = ESlateElementType::Box;
            elem.LayerId = GetCurrentEffectiveLayerId();
            elem.Rect = rect;
            elem.TintColor = c;
            elem.Corners = effects.corners;
            elem.BorderWidth = effects.borderWidth;
            elem.BorderColor = effects.borderColor;
            elem.ShadowBlur = effects.shadowBlur;
            elem.ShadowOffset = effects.shadowOffset;
            elem.ShadowColor = effects.shadowColor;
            elem.Rotation = 0.0f;
            elem.ClipRect = m_currentClipRect;
            elem.ClipCornerRadii = m_currentClipCornerRadii;
            GetActiveElementListRef().AddElement(elem);
            return;
        }
    }

} // namespace Engivix::UI
