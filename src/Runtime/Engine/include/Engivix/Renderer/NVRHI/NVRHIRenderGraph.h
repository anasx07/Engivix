#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <nvrhi/utils.h>
#include <string>
#include <vector>
#include <unordered_map>
#include <memory>
#include <functional>
#include <mutex>
#include <cstdint>
#include <iostream>

namespace Engivix {

    struct RGTextureHandle {
        uint32_t id = 0;

        bool IsValid() const { return id != 0; }
        bool operator==(const RGTextureHandle& o) const { return id == o.id; }
        bool operator!=(const RGTextureHandle& o) const { return id != o.id; }
        bool operator<(const RGTextureHandle& o) const { return id < o.id; }
        explicit operator bool() const { return IsValid(); }
    };

    struct RGBufferHandle {
        uint32_t id = 0;

        bool IsValid() const { return id != 0; }
        bool operator==(const RGBufferHandle& o) const { return id == o.id; }
        bool operator!=(const RGBufferHandle& o) const { return id != o.id; }
        bool operator<(const RGBufferHandle& o) const { return id < o.id; }
        explicit operator bool() const { return IsValid(); }
    };

    constexpr RGTextureHandle RG_INVALID_TEXTURE{ 0 };
    constexpr RGBufferHandle RG_INVALID_BUFFER{ 0 };

    inline std::ostream& operator<<(std::ostream& os, const RGTextureHandle& h) {
        return os << h.id;
    }
    inline std::ostream& operator<<(std::ostream& os, const RGBufferHandle& h) {
        return os << h.id;
    }

}

namespace std {
    template <>
    struct hash<Engivix::RGTextureHandle> {
        size_t operator()(const Engivix::RGTextureHandle& h) const noexcept {
            return std::hash<uint32_t>{}(h.id);
        }
    };

    template <>
    struct hash<Engivix::RGBufferHandle> {
        size_t operator()(const Engivix::RGBufferHandle& h) const noexcept {
            return std::hash<uint32_t>{}(h.id);
        }
    };
}

namespace Engivix {

    // -------------------------------------------------------------------------
    // Render Graph Resource Descriptors
    // -------------------------------------------------------------------------
    struct NRGTextureDesc {
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t depth = 1;
        uint32_t arraySize = 1;
        uint32_t mipLevels = 1;
        uint32_t sampleCount = 1;
        nvrhi::Format format = nvrhi::Format::RGBA8_UNORM;
        nvrhi::TextureDimension dimension = nvrhi::TextureDimension::Texture2D;
        bool isRenderTarget = true;
        bool isUAV = false;
        bool isTypeless = false;
        nvrhi::Color clearColor = nvrhi::Color(0.0f);
        bool useClearValue = false;

        static NRGTextureDesc Create2D(
            uint32_t w,
            uint32_t h,
            nvrhi::Format fmt,
            bool isRT = true,
            bool isUAV = false
        ) {
            NRGTextureDesc d;
            d.width = w;
            d.height = h;
            d.format = fmt;
            d.isRenderTarget = isRT;
            d.isUAV = isUAV;
            return d;
        }

        bool IsCompatible(const NRGTextureDesc& other) const {
            return width == other.width &&
                   height == other.height &&
                   depth == other.depth &&
                   arraySize == other.arraySize &&
                   mipLevels == other.mipLevels &&
                   sampleCount == other.sampleCount &&
                   format == other.format &&
                   dimension == other.dimension &&
                   isRenderTarget == other.isRenderTarget &&
                   isUAV == other.isUAV;
        }

        size_t GetEstimatedByteSize() const {
            uint32_t bpp = 4;
            switch (format) {
                case nvrhi::Format::R8_UNORM:
                case nvrhi::Format::R8_UINT:
                    bpp = 1; break;
                case nvrhi::Format::RG8_UNORM:
                case nvrhi::Format::R16_FLOAT:
                case nvrhi::Format::R16_UNORM:
                case nvrhi::Format::R16_UINT:
                case nvrhi::Format::D16:
                    bpp = 2; break;
                case nvrhi::Format::RGBA8_UNORM:
                case nvrhi::Format::RGBA8_SNORM:
                case nvrhi::Format::BGRA8_UNORM:
                case nvrhi::Format::SRGBA8_UNORM:
                case nvrhi::Format::RG16_FLOAT:
                case nvrhi::Format::RG16_SNORM:
                case nvrhi::Format::R32_FLOAT:
                case nvrhi::Format::R32_UINT:
                case nvrhi::Format::D24S8:
                case nvrhi::Format::D32:
                case nvrhi::Format::R11G11B10_FLOAT:
                case nvrhi::Format::R10G10B10A2_UNORM:
                    bpp = 4; break;
                case nvrhi::Format::RGBA16_FLOAT:
                case nvrhi::Format::RGBA16_UNORM:
                case nvrhi::Format::RGBA16_SNORM:
                case nvrhi::Format::RG32_FLOAT:
                    bpp = 8; break;
                case nvrhi::Format::RGBA32_FLOAT:
                    bpp = 16; break;
                default:
                    bpp = 4; break;
            }
            return static_cast<size_t>(width) * height * depth * arraySize * sampleCount * bpp;
        }
    };
    using RGTextureDesc = NRGTextureDesc;

    struct NRGBufferDesc {
        uint64_t byteSize = 0;
        uint32_t structStride = 0;
        nvrhi::Format format = nvrhi::Format::UNKNOWN;
        bool canHaveUAV = false;
        bool canHaveRawViews = false;
        bool isVertexBuffer = false;
        bool isIndexBuffer = false;
        bool isConstantBuffer = false;
        bool isDrawIndirectArgs = false;
        bool isVolatile = false;

        bool IsCompatible(const NRGBufferDesc& other) const {
            return byteSize == other.byteSize &&
                   structStride == other.structStride &&
                   format == other.format &&
                   canHaveUAV == other.canHaveUAV &&
                   isVertexBuffer == other.isVertexBuffer &&
                   isIndexBuffer == other.isIndexBuffer &&
                   isConstantBuffer == other.isConstantBuffer &&
                   isDrawIndirectArgs == other.isDrawIndirectArgs;
        }
    };
    using RGBufferDesc = NRGBufferDesc;

    // -------------------------------------------------------------------------
    // Transient Resource Pool (Physical GPU Memory Aliasing & Reuse)
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API NVRHIRenderGraphPool {
    public:
        static NVRHIRenderGraphPool& Get();

        nvrhi::TextureHandle LeaseTexture(nvrhi::IDevice* device, const RGTextureDesc& desc, uint32_t frameIndex, nvrhi::ResourceStates* outCurrentState = nullptr, bool* outReused = nullptr);
        void ReleaseTexture(nvrhi::TextureHandle texture, const RGTextureDesc& desc, uint32_t frameIndex, nvrhi::ResourceStates finalState = nvrhi::ResourceStates::Common);

        nvrhi::BufferHandle LeaseBuffer(nvrhi::IDevice* device, const RGBufferDesc& desc, uint32_t frameIndex, nvrhi::ResourceStates* outCurrentState = nullptr, bool* outReused = nullptr);
        void ReleaseBuffer(nvrhi::BufferHandle buffer, const RGBufferDesc& desc, uint32_t frameIndex, nvrhi::ResourceStates finalState = nvrhi::ResourceStates::Common);

        void Tick(uint32_t currentFrameIndex);
        void Clear();

        size_t GetPoolTextureCount() const;
        size_t GetAllocatedVRAMBytes() const;

    private:
        NVRHIRenderGraphPool() = default;
        ~NVRHIRenderGraphPool() = default;

        struct PooledTexture {
            nvrhi::TextureHandle texture;
            RGTextureDesc desc;
            nvrhi::ResourceStates currentState = nvrhi::ResourceStates::Common;
            bool inUse = false;
            uint32_t lastFrameUsed = 0;
        };

        struct PooledBuffer {
            nvrhi::BufferHandle buffer;
            RGBufferDesc desc;
            nvrhi::ResourceStates currentState = nvrhi::ResourceStates::Common;
            bool inUse = false;
            uint32_t lastFrameUsed = 0;
        };

        std::vector<PooledTexture> m_Textures;
        std::vector<PooledBuffer> m_Buffers;
        mutable std::mutex m_Mutex;
    };

    // -------------------------------------------------------------------------
    // Pass Execution Context & Declarative Builder
    // -------------------------------------------------------------------------
    class NVRHIRenderGraph;

    struct ENG_RENDERER_API RGPassContext {
        nvrhi::ICommandList* commandList = nullptr;
        nvrhi::IDevice* device = nullptr;
        NVRHIRenderGraph* graph = nullptr;

        nvrhi::ITexture* GetTexture(RGTextureHandle handle) const;
        nvrhi::IBuffer* GetBuffer(RGBufferHandle handle) const;
    };

    class ENG_RENDERER_API RGPassBuilder {
    public:
        RGPassBuilder(NVRHIRenderGraph& graph, uint32_t passIndex);

        RGPassBuilder& Read(RGTextureHandle handle, nvrhi::ResourceStates state = nvrhi::ResourceStates::ShaderResource);
        RGPassBuilder& Write(RGTextureHandle handle, nvrhi::ResourceStates state = nvrhi::ResourceStates::RenderTarget);
        RGPassBuilder& ReadWrite(RGTextureHandle handle, nvrhi::ResourceStates state = nvrhi::ResourceStates::UnorderedAccess);

        RGPassBuilder& Read(RGBufferHandle handle, nvrhi::ResourceStates state = nvrhi::ResourceStates::ShaderResource);
        RGPassBuilder& Write(RGBufferHandle handle, nvrhi::ResourceStates state = nvrhi::ResourceStates::UnorderedAccess);

        RGPassBuilder& SetQueue(nvrhi::CommandQueue queue);
        RGPassBuilder& SetHasSideEffects(bool sideEffects = true);

    private:
        NVRHIRenderGraph& m_Graph;
        uint32_t m_PassIndex;
    };

    struct NRGPass {
        std::string name;
        uint32_t passIndex = 0;
        nvrhi::CommandQueue queue = nvrhi::CommandQueue::Graphics;
        bool hasSideEffects = false;
        bool isCulled = false;

        struct TextureAccess {
            RGTextureHandle handle;
            nvrhi::ResourceStates state;
            bool isWrite;
        };

        struct BufferAccess {
            RGBufferHandle handle;
            nvrhi::ResourceStates state;
            bool isWrite;
        };

        std::vector<TextureAccess> textureAccesses;
        std::vector<BufferAccess> bufferAccesses;

        std::function<void(RGPassContext&)> execute;
    };
    using RGPass = NRGPass;

    // -------------------------------------------------------------------------
    // Render Graph Execution Statistics
    // -------------------------------------------------------------------------
    struct RGStats {
        uint32_t totalPasses = 0;
        uint32_t executedPasses = 0;
        uint32_t culledPasses = 0;
        uint32_t totalTransientTextures = 0;
        uint32_t totalTransientBuffers = 0;
        uint32_t physicalTexturesLeased = 0;
        uint32_t physicalTexturesReused = 0;
        size_t theoreticalVRAMBytes = 0;
        size_t actualVRAMBytes = 0;
        size_t savedVRAMBytes = 0;
        float vramSavingsPercent = 0.0f;
    };

    // -------------------------------------------------------------------------
    // Main NVRHI Render Graph (NRG)
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API NVRHIRenderGraph {
    public:
        NVRHIRenderGraph();
        ~NVRHIRenderGraph();

        NVRHIRenderGraph(NVRHIRenderGraph&&) noexcept;
        NVRHIRenderGraph& operator=(NVRHIRenderGraph&&) noexcept;
        NVRHIRenderGraph(const NVRHIRenderGraph&) = delete;
        NVRHIRenderGraph& operator=(const NVRHIRenderGraph&) = delete;

        void Reset();

        // Register transient resource (allocated from pool during graph execution)
        RGTextureHandle CreateTransientTexture(const std::string& name, const RGTextureDesc& desc);
        RGBufferHandle CreateTransientBuffer(const std::string& name, const RGBufferDesc& desc);

        // Import external non-transient resource (e.g. backbuffer or persistent history)
        RGTextureHandle ImportTexture(
            const std::string& name,
            nvrhi::ITexture* externalTexture,
            nvrhi::ResourceStates initialState = nvrhi::ResourceStates::ShaderResource
        );

        RGBufferHandle ImportBuffer(
            const std::string& name,
            nvrhi::IBuffer* externalBuffer,
            nvrhi::ResourceStates initialState = nvrhi::ResourceStates::Common
        );

        // Add a declarative render pass
        void AddPass(
            const std::string& name,
            const std::function<void(RGPassBuilder&)>& setup,
            const std::function<void(RGPassContext&)>& execute
        );

        // Compile: dependency resolution, topological sort, dead pass culling, lifetime analysis
        bool Compile();

        // Execute: resource leasing, automatic barriers, pass execution, resource releasing
        void Execute(nvrhi::ICommandList* cl, nvrhi::IDevice* device, uint32_t frameIndex = 0);

        // Resolve handles to underlying NVRHI pointers
        nvrhi::ITexture* GetTexture(RGTextureHandle handle) const;
        nvrhi::IBuffer* GetBuffer(RGBufferHandle handle) const;

        // Diagnostics
        const RGStats& GetStats() const;
        const std::vector<uint32_t>& GetExecutionOrder() const;
        std::string DumpGraphText() const;
        std::string DumpGraphViz() const;

    private:
        friend class RGPassBuilder;

        struct Impl;
        std::unique_ptr<Impl> m_Impl;
    };

}
