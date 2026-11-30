#pragma once
#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include <unordered_map>
#include <mutex>
#include <utility>

namespace Engivix {

    using RGHandle = uint32_t;
    constexpr RGHandle RG_INVALID_HANDLE = 0;

    enum class RGResourceType : uint8_t { Texture, Buffer };
    enum class RGResourceAccess : uint8_t { Read, Write, ReadWrite };

    struct RGTextureDesc {
        uint32_t Width = 0;
        uint32_t Height = 0;
        uint32_t Samples = 1;
        bool IsDepth = false;
        // Format inferred from usage for now (RGBA8 for color, D24S8 for depth)
    };

    class ENGIVIX_API RenderGraphResourcePool {
    public:
        static RenderGraphResourcePool& Get();

        std::pair<uint32_t, uint32_t> Lease(const RGTextureDesc& desc, uint32_t frameIndex);
        void Release(uint32_t textureID, uint32_t fbo, const RGTextureDesc& desc);
        void Tick(uint32_t currentFrame);
        void Clear();

    private:
        RenderGraphResourcePool() = default;
        ~RenderGraphResourcePool() = default;

        bool IsCompatible(const RGTextureDesc& a, const RGTextureDesc& b);

        struct Entry {
            uint32_t TextureID = 0;
            uint32_t FBO = 0;
            RGTextureDesc Desc;
            bool InUse = false;
            uint32_t LastFrameUsed = 0;
        };

        std::vector<Entry> m_Pool;
        std::mutex m_Mutex;
    };

    struct RGResource {
        std::string Name;
        RGResourceType Type = RGResourceType::Texture;
        RGTextureDesc Desc;

        // For imported resources: existing GL ID
        bool Imported = false;
        uint32_t ExternalID = 0;

        // For transient resources: created during Compile
        uint32_t TransientID = 0;
        uint32_t TransientFBO = 0;

        // Lifetime
        uint32_t FirstUsePass = ~0u;
        uint32_t LastUsePass = ~0u;
    };

    struct RGPass {
        std::string Name;
        std::vector<RGHandle> Reads;
        std::vector<RGHandle> Writes;
        std::function<void(class RenderGraph&)> Execute;
    };

    class ENGIVIX_API RenderGraph {
    public:
        RenderGraph();
        ~RenderGraph();

        void Reset();

        // Import an external OpenGL texture as a named graph resource.
        // externalID = 0 means default framebuffer (backbuffer).
        RGHandle ImportTexture(const std::string& name, uint32_t externalID, uint32_t width, uint32_t height);

        // Create a transient texture managed by the graph.
        RGHandle CreateTexture(const std::string& name, const RGTextureDesc& desc);

        // Add a render pass. Passes are ordered by read/write dependencies.
        void AddPass(const RGPass& pass);

        // Compile the graph: topo-sort, allocate transient resources, cull unused passes.
        void Compile();

        // Execute all passes in compiled order.
        void Execute(uint32_t frameIndex = 0);

        // Get the GL texture ID for a resource (valid after Compile).
        uint32_t GetTextureID(RGHandle handle) const;

        // Get built-in resources
        RGHandle GetBackbuffer() const { return m_BackbufferHandle; }

        // Debug: print pass order and resource lifetimes
        void DumpGraph() const;

    private:
        RGResource& GetResource(RGHandle handle);
        const RGResource& GetResource(RGHandle handle) const;

        void AllocateTransientResource(RGResource& res);
        void FreeTransientResource(RGResource& res);

        void FindResourceLifetimes();
        std::vector<uint32_t> TopologicalSort();

        std::unordered_map<RGHandle, RGResource> m_Resources;
        std::vector<RGPass> m_Passes;
        std::vector<uint32_t> m_ExecutionOrder;

        RGHandle m_NextHandle = 1;
        RGHandle m_BackbufferHandle = RG_INVALID_HANDLE;
        uint32_t m_CurrentFrame = 0;
        bool m_Compiled = false;
    };

}

