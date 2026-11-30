#pragma once

#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include <nvrhi/nvrhi.h>
#include <glm/glm.hpp>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <mutex>
#include <cstdint>
#include <memory>

namespace Engivix::UI {

    /**
     * @brief Bin packing strategy used by DynamicUIAtlas
     */
    enum class EAtlasPackingStrategy : uint8_t {
        Guillotine,     // Guillotine 2D bin packing (Best Short Side Fit / Best Area Fit with shorter axis split)
        Grid            // Uniform grid packing (fixed cell size, GridAtlasPacker style)
    };

    /**
     * @brief Pixel rectangle within the texture atlas
     */
    struct AtlasRect {
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;

        bool operator==(const AtlasRect& o) const {
            return x == o.x && y == o.y && w == o.w && h == o.h;
        }
    };

    /**
     * @brief Information about an allocated item in the dynamic atlas
     */
    struct AtlasAllocation {
        AtlasRect rect;                     // Pixel coordinates within atlas
        glm::vec4 uvRect = glm::vec4(0.0f); // Normalized UV (u, v, du, dv)
        bool isValid = false;
    };

    /**
     * @brief High-performance Dynamic Texture Atlas (4096x4096 RGBA) for UI Icons & Asset Thumbnails.
     * 
     * Packs LunaSVG vector icons across all resolutions and Content Browser asset thumbnails
     * into a single unified GPU texture, drastically reducing descriptor set allocations,
     * pipeline state switches, and draw call batch breaks.
     */
    class DynamicUIAtlas {
    public:
        DynamicUIAtlas(uint32_t width = 4096, uint32_t height = 4096, EAtlasPackingStrategy strategy = EAtlasPackingStrategy::Guillotine);
        ~DynamicUIAtlas();

        // Lifecycle
        bool Init(nvrhi::IDevice* device, nvrhi::IBindingLayout* bindingLayout = nullptr, nvrhi::ISampler* sampler = nullptr);
        void Shutdown();
        void Reset();

        // Dynamic Allocation & Packing
        AtlasAllocation AllocateAndWrite(uint64_t key, int width, int height, const uint8_t* pixels, int padding = 2);
        AtlasAllocation AllocateThumbnail(uint64_t handle, int width, int height, const uint8_t* pixels, int padding = 2);
        AtlasAllocation AllocateIcon(const std::string& iconName, int size = 32, int padding = 2);

        // Bulk / Tier Packing for IconLibrary
        bool PackIconLibraryAtlas(int size, int padding = 2);
        bool IsIconTierPacked(int size) const;
        bool HasIconTierFailed(int size) const;

        // Queries & UV Remapping
        bool HasAllocation(uint64_t key) const;
        bool GetAllocation(uint64_t key, AtlasAllocation& outAlloc) const;
        glm::vec4 RemapThumbnailUV(uint64_t key, const glm::vec4& originalUV) const;
        glm::vec4 RemapIconUV(int size, const glm::vec4& originalUV) const;

        // GPU Synchronization
        void FlushPendingUploads(nvrhi::ICommandList* cl);

        // Accessors
        nvrhi::ITexture* GetTexture() const { return m_AtlasTexture.Get(); }
        TextureHandle GetTextureHandle() const;

        uint32_t GetWidth() const { return m_Width; }
        uint32_t GetHeight() const { return m_Height; }
        uint32_t GetAllocatedItemCount() const;
        float GetOccupancyPercent() const;

        void SetPackingStrategy(EAtlasPackingStrategy strategy) { m_Strategy = strategy; }
        EAtlasPackingStrategy GetPackingStrategy() const { return m_Strategy; }

        void SetGridCellSize(int cellSize) { m_GridCellSize = cellSize; }
        int GetGridCellSize() const { return m_GridCellSize; }

        bool IsDirty() const { return m_IsDirty; }
        const std::vector<uint8_t>& GetRawPixels() const { return m_AtlasPixels; }

    private:
        bool AllocateGuillotine(int w, int h, int padding, AtlasRect& outRect);
        bool AllocateGrid(int w, int h, int padding, AtlasRect& outRect);

    private:
        uint32_t m_Width = 4096;
        uint32_t m_Height = 4096;
        EAtlasPackingStrategy m_Strategy = EAtlasPackingStrategy::Guillotine;

        std::vector<uint8_t> m_AtlasPixels;
        bool m_IsDirty = false;
        bool m_Initialized = false;

        // Guillotine free spaces
        std::vector<AtlasRect> m_FreeSpaces;

        // Grid packing state
        int m_GridCellSize = 64;
        int m_GridCurrentX = 0;
        int m_GridCurrentY = 0;
        int m_GridRowHeight = 0;

        // Key -> Allocation mapping
        std::unordered_map<uint64_t, AtlasAllocation> m_Allocations;

        // IconLibrary Tiers (size -> sub-atlas info)
        struct IconAtlasTier {
            int sourceWidth = 0;
            int sourceHeight = 0;
            AtlasAllocation allocation;
        };
        std::unordered_map<int, IconAtlasTier> m_IconTiers;
        std::unordered_set<int> m_FailedTiers;

        // NVRHI GPU resources
        nvrhi::TextureHandle m_AtlasTexture;

        mutable std::mutex m_Mutex;
    };

} // namespace Engivix::UI
