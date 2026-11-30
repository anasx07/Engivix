#pragma once

#include "Engivix/Core.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include <nvrhi/nvrhi.h>
#include <memory>
#include <vector>
#include <mutex>
#include <atomic>
#include <cstdint>

namespace Engivix {

    class ENGIVIX_API NVRHIBindlessHeap {
    public:
        static constexpr uint32_t DEFAULT_CAPACITY = 16384;
        static constexpr uint32_t BINDLESS_REGISTER_SPACE = 2;

        // Reserved default texture slot indices
        static constexpr uint32_t SLOT_DEFAULT_WHITE = 0;
        static constexpr uint32_t SLOT_DEFAULT_NORMAL = 1;
        static constexpr uint32_t SLOT_DEFAULT_ROUGHNESS_METAL = 2;
        static constexpr uint32_t SLOT_DEFAULT_BLACK = 3;
        static constexpr uint32_t RESERVED_SLOTS = 4;

        static NVRHIBindlessHeap& Get();

        NVRHIBindlessHeap();
        ~NVRHIBindlessHeap();

        NVRHIBindlessHeap(const NVRHIBindlessHeap&) = delete;
        NVRHIBindlessHeap& operator=(const NVRHIBindlessHeap&) = delete;

        // Lifecycle
        bool Initialize(nvrhi::IDevice* device, uint32_t capacity = DEFAULT_CAPACITY);
        void Shutdown();
        bool IsInitialized() const { return m_Initialized.load(std::memory_order_acquire); }

        // Texture registration (Returns unique bindless texture ID)
        uint32_t RegisterTexture(nvrhi::ITexture* texture);
        void UnregisterTexture(uint32_t slot);
        void UpdateTexture(uint32_t slot, nvrhi::ITexture* texture);

        // Accessors
        nvrhi::IBindingLayout*   GetBindingLayout() const { return m_BindingLayout.Get(); }
        nvrhi::IDescriptorTable* GetDescriptorTable() const { return m_DescriptorTable.Get(); }
        nvrhi::ISampler*         GetDefaultSampler() const { return m_DefaultSampler.Get(); }

        uint32_t GetCapacity() const { return m_Capacity; }
        uint32_t GetActiveTextureCount() const;

        // Helper for default texture IDs
        uint32_t GetWhiteTextureID() const { return SLOT_DEFAULT_WHITE; }
        uint32_t GetNormalTextureID() const { return SLOT_DEFAULT_NORMAL; }
        uint32_t GetRoughnessMetalTextureID() const { return SLOT_DEFAULT_ROUGHNESS_METAL; }
        uint32_t GetBlackTextureID() const { return SLOT_DEFAULT_BLACK; }

    private:
        bool CreateDefaultTextures();

        std::atomic<bool> m_Initialized{ false };
        nvrhi::DeviceHandle m_Device;
        uint32_t m_Capacity = 0;

        nvrhi::BindingLayoutHandle m_BindingLayout;
        nvrhi::DescriptorTableHandle m_DescriptorTable;
        nvrhi::SamplerHandle m_DefaultSampler;

        // Reserved default textures
        nvrhi::TextureHandle m_DefaultWhiteTexture;
        nvrhi::TextureHandle m_DefaultNormalTexture;
        nvrhi::TextureHandle m_DefaultRoughnessMetalTexture;
        nvrhi::TextureHandle m_DefaultBlackTexture;

        // Thread-safe slot management
        mutable std::mutex m_SlotMutex;
        std::vector<uint32_t> m_FreeSlots;
        std::vector<nvrhi::ITexture*> m_RegisteredTextures;
        uint32_t m_HighWaterMark = 0;
    };

} // namespace Engivix
