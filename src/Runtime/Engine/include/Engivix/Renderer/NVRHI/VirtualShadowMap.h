#pragma once

#include "Engivix/Core.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <vector>
#include <unordered_map>
#include <deque>
#include <memory>
#include <mutex>
#include <cstdint>

namespace Engivix {

    // -------------------------------------------------------------------------
    // VSM Virtual Page & Table Data Structures
    // -------------------------------------------------------------------------
    struct VirtualPageCoord {
        uint8_t Level = 0;
        uint16_t PageX = 0;
        uint16_t PageY = 0;

        bool operator==(const VirtualPageCoord& o) const noexcept {
            return Level == o.Level && PageX == o.PageX && PageY == o.PageY;
        }
    };

    struct alignas(4) PageTableEntry {
        uint16_t PhysicalPageID = 0xFFFF; // 0xFFFF = Unallocated / Not Present
        uint8_t Flags = 0;                // 1 = Allocated, 2 = StaticCached, 4 = Dirty
        uint8_t Age = 0;                  // Frame age for LRU eviction
    };

    enum class VSMPageFlags : uint8_t {
        None         = 0,
        Allocated    = 1 << 0,
        StaticCached = 1 << 1,
        Dirty        = 1 << 2
    };

    inline VSMPageFlags operator|(VSMPageFlags a, VSMPageFlags b) {
        return static_cast<VSMPageFlags>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
    }
    inline bool operator&(VSMPageFlags a, VSMPageFlags b) {
        return (static_cast<uint8_t>(a) & static_cast<uint8_t>(b)) != 0;
    }

    struct VSMClipmapLevel {
        glm::mat4 LightView = glm::mat4(1.0f);
        glm::mat4 LightProj = glm::mat4(1.0f);
        glm::mat4 ViewProj = glm::mat4(1.0f);
        glm::mat4 InvViewProj = glm::mat4(1.0f);
        glm::vec3 Center = glm::vec3(0.0f);
        float Extent = 16.0f;             // World space half-extent
        float TexelSize = 0.0f;           // World space size of 1 virtual texel
        glm::vec2 SnappedMin = glm::vec2(0.0f);
    };

    struct alignas(16) VSMConstantBufferData {
        glm::mat4 ClipmapLightMatrices[8];        // 8 * 64 = 512 bytes
        glm::vec4 ClipmapOriginsAndExtents[8];    // xy = min UV bounds, z = extent, w = texelSize (128 bytes)
        glm::vec4 VirtualParams;                  // x: VirtualRes, y: PageSize, z: PagesPerAxis, w: ClipmapCount
        glm::vec4 PhysicalParams;                 // x: PhysicalRes, y: PhysicalPagesAxis, z: InvPhysicalRes, w: PhysicalPageCount
        glm::vec4 VSMShadowParams;                // x: DepthBias, y: SlopeBias, z: FilterRadius, w: Enabled
    };

    struct VirtualShadowMapStats {
        uint32_t VirtualResolution = 16384;
        uint32_t PageSize = 128;
        uint32_t ClipmapLevels = 8;
        uint32_t PhysicalResolution = 2048;
        uint32_t PhysicalPagesTotal = 256;
        uint32_t PhysicalPagesAllocated = 0;
        uint32_t CachedPagesReused = 0;
        uint32_t DirtyPagesRendered = 0;
        float VRAMSavingsPercentage = 0.0f;
    };

    // -------------------------------------------------------------------------
    // VirtualShadowMap: Hierarchical Depth Page Caching (UE5 Nanite/Lumen Model)
    // -------------------------------------------------------------------------
    class ENG_RENDERER_API VirtualShadowMap {
    public:
        static constexpr uint32_t DEFAULT_VIRTUAL_RESOLUTION = 16384;
        static constexpr uint32_t DEFAULT_PAGE_SIZE = 128;
        static constexpr uint32_t DEFAULT_CLIPMAP_LEVELS = 8;
        static constexpr uint32_t DEFAULT_PHYSICAL_RESOLUTION = 2048;

        VirtualShadowMap();
        ~VirtualShadowMap();

        VirtualShadowMap(const VirtualShadowMap&) = delete;
        VirtualShadowMap& operator=(const VirtualShadowMap&) = delete;

        // Lifecycle
        bool Initialize(
            nvrhi::IDevice* device,
            uint32_t physicalRes = DEFAULT_PHYSICAL_RESOLUTION,
            uint32_t virtualRes = DEFAULT_VIRTUAL_RESOLUTION,
            uint32_t pageSize = DEFAULT_PAGE_SIZE,
            uint32_t clipmapLevels = DEFAULT_CLIPMAP_LEVELS
        );
        void Shutdown();

        [[nodiscard]] bool IsInitialized() const noexcept { return m_Initialized; }

        // Clipmap Updates
        void UpdateClipmaps(
            const glm::vec3& cameraPos,
            const glm::vec3& lightDir,
            float baseExtent = 16.0f,
            float extentMultiplier = 2.0f
        );

        // Page Allocation & Management
        uint16_t RequestPage(uint32_t level, uint32_t pageX, uint32_t pageY);
        void MarkPageDirty(uint32_t level, uint32_t pageX, uint32_t pageY);
        void InvalidateBoundingBox(uint32_t level, const glm::vec3& boxMin, const glm::vec3& boxMax);
        void RequestPagesForBounds(uint32_t level, const glm::vec3& boxMin, const glm::vec3& boxMax);
        void AgePagesAndEvict(uint32_t maxAgeFrames = 60);
        void BeginFrame();
        void ClearDirtyPage(const VirtualPageCoord& page);
        [[nodiscard]] uint16_t GetResidentPhysicalPage(const VirtualPageCoord& page) const;

        // GPU Upload & Synchronization
        void UpdateGPUBuffers(nvrhi::ICommandList* cl);
        bool DispatchGPUPageMarking(nvrhi::ICommandList* cl, const std::vector<glm::vec4>& casterBounds);
        [[nodiscard]] nvrhi::IBuffer* GetPageMarkBuffer() const noexcept { return m_PageMarkBuffer.Get(); }

        // Accessors
        [[nodiscard]] nvrhi::ITexture* GetPhysicalDepthTexture() const noexcept { return m_PhysicalDepthTexture.Get(); }
        [[nodiscard]] nvrhi::IFramebuffer* GetPhysicalPageFramebuffer(uint16_t physicalPageID) const noexcept {
            return physicalPageID < m_PhysicalPageFramebuffers.size() ? m_PhysicalPageFramebuffers[physicalPageID].Get() : nullptr;
        }
        [[nodiscard]] glm::mat4 GetPageViewProjection(const VirtualPageCoord& page) const;
        [[nodiscard]] nvrhi::IBuffer* GetPageTableBuffer() const noexcept { return m_PageTableBuffer.Get(); }
        [[nodiscard]] nvrhi::IBuffer* GetConstantBuffer() const noexcept { return m_VSMCB.Get(); }
        [[nodiscard]] nvrhi::IBindingLayout* GetBindingLayout() const noexcept { return m_BindingLayout.Get(); }
        [[nodiscard]] nvrhi::IBindingSet* GetBindingSet() const noexcept { return m_BindingSet.Get(); }

        [[nodiscard]] const VSMClipmapLevel& GetClipmapLevel(uint32_t level) const {
            assert(level < m_ClipmapLevels);
            return m_Clipmaps[level];
        }

        [[nodiscard]] const VirtualShadowMapStats& GetStats() const noexcept { return m_Stats; }

        void SetEnabled(bool enabled) { m_Enabled = enabled; }
        [[nodiscard]] bool IsEnabled() const noexcept { return m_Enabled; }

        // Helper calculations
        [[nodiscard]] uint32_t GetPagesPerAxis() const noexcept { return m_PagesPerAxis; }
        [[nodiscard]] uint32_t GetPhysicalPagesPerAxis() const noexcept { return m_PhysicalPagesPerAxis; }
        [[nodiscard]] uint32_t GetTotalPhysicalPages() const noexcept { return m_TotalPhysicalPages; }

        [[nodiscard]] glm::uvec2 GetPhysicalPageTexelCoord(uint16_t physicalPageID) const noexcept {
            uint32_t px = physicalPageID % m_PhysicalPagesPerAxis;
            uint32_t py = physicalPageID / m_PhysicalPagesPerAxis;
            return glm::uvec2(px * m_PageSize, py * m_PageSize);
        }

        [[nodiscard]] const std::vector<VirtualPageCoord>& GetDirtyPages() const noexcept { return m_DirtyPages; }
        void ClearDirtyPages();

    private:
        [[nodiscard]] uint32_t GetPageTableIndex(uint32_t level, uint32_t pageX, uint32_t pageY) const noexcept {
            return (level * m_PagesPerAxis * m_PagesPerAxis) + (pageY * m_PagesPerAxis) + pageX;
        }

        bool CreateGPUResources();

        bool m_Initialized = false;
        bool m_Enabled = true;
        nvrhi::IDevice* m_Device = nullptr;

        uint32_t m_VirtualResolution = DEFAULT_VIRTUAL_RESOLUTION;
        uint32_t m_PageSize = DEFAULT_PAGE_SIZE;
        uint32_t m_ClipmapLevels = DEFAULT_CLIPMAP_LEVELS;
        uint32_t m_PhysicalResolution = DEFAULT_PHYSICAL_RESOLUTION;

        uint32_t m_PagesPerAxis = 128;
        uint32_t m_PhysicalPagesPerAxis = 16;
        uint32_t m_TotalPhysicalPages = 256;

        // CPU Page Table: [Level][PageY][PageX]
        std::vector<PageTableEntry> m_PageTable;
        bool m_PageTableDirty = true;

        // Physical Page Allocator
        std::vector<bool> m_PhysicalPageInUse;
        std::vector<VirtualPageCoord> m_PhysicalPageToVirtual;
        std::deque<uint16_t> m_FreePhysicalPages;
        std::vector<VirtualPageCoord> m_DirtyPages;
        uint32_t m_NewPageAllocationsThisFrame = 0;
        static constexpr uint32_t MAX_NEW_PAGES_PER_FRAME = 4;

        // Clipmaps
        std::vector<VSMClipmapLevel> m_Clipmaps;
        glm::vec3 m_LightDirection = glm::vec3(0.0f, -1.0f, 0.0f);

        // GPU Resources
        nvrhi::TextureHandle m_PhysicalDepthTexture;
        std::vector<nvrhi::FramebufferHandle> m_PhysicalPageFramebuffers;
        nvrhi::BufferHandle m_PageTableBuffer;
        nvrhi::BufferHandle m_VSMCB;
        nvrhi::BindingLayoutHandle m_BindingLayout;
        nvrhi::BindingSetHandle m_BindingSet;

        // GPU-Driven Page Marking Compute Pipeline
        nvrhi::BufferHandle m_PageMarkCB;
        nvrhi::BufferHandle m_CasterBoundsBuffer;
        nvrhi::BufferHandle m_PageMarkBuffer;
        nvrhi::BindingLayoutHandle m_PageMarkBindingLayout;
        nvrhi::BindingSetHandle m_PageMarkBindingSet;
        nvrhi::ComputePipelineHandle m_PageMarkPipeline;
        uint32_t m_CasterBoundsCapacity = 0;
        bool m_PageMarkInitAttempted = false;

        bool InitPageMarkingPipeline();

        mutable std::mutex m_Mutex;
        VirtualShadowMapStats m_Stats{};
    };

} // namespace Engivix

namespace std {
    template<>
    struct hash<Engivix::VirtualPageCoord> {
        size_t operator()(const Engivix::VirtualPageCoord& p) const noexcept {
            return (static_cast<size_t>(p.Level) << 32) | (static_cast<size_t>(p.PageX) << 16) | static_cast<size_t>(p.PageY);
        }
    };
}
