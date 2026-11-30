#include "Engivix/Renderer/NVRHI/NVRHIBindlessHeap.h"
#include "Engivix/Core/Log.h"
#include <algorithm>

namespace Engivix {

    NVRHIBindlessHeap& NVRHIBindlessHeap::Get() {
        static NVRHIBindlessHeap instance;
        return instance;
    }

    NVRHIBindlessHeap::NVRHIBindlessHeap() = default;

    NVRHIBindlessHeap::~NVRHIBindlessHeap() {
        Shutdown();
    }

    bool NVRHIBindlessHeap::Initialize(nvrhi::IDevice* device, uint32_t capacity) {
        if (m_Initialized.load(std::memory_order_acquire)) {
            return true;
        }

        if (!device) {
            ENG_CORE_ERROR("[NVRHIBindlessHeap] Cannot initialize with null device!");
            return false;
        }

        m_Device = device;
        m_Capacity = std::clamp(capacity, 1024u, 65536u);

        // 1. Create Bindless Layout spanning BINDLESS_REGISTER_SPACE (space 1)
        nvrhi::BindlessLayoutDesc layoutDesc;
        layoutDesc.setVisibility(nvrhi::ShaderType::All);
        layoutDesc.setFirstSlot(0);
        layoutDesc.setMaxCapacity(m_Capacity);
        layoutDesc.setLayoutType(nvrhi::BindlessLayoutDesc::LayoutType::Immutable);
        layoutDesc.addRegisterSpace(nvrhi::BindingLayoutItem::Texture_SRV(BINDLESS_REGISTER_SPACE).setSize(m_Capacity));

        m_BindingLayout = m_Device->createBindlessLayout(layoutDesc);
        if (!m_BindingLayout) {
            ENG_CORE_ERROR("[NVRHIBindlessHeap] Failed to create NVRHI BindlessLayout!");
            return false;
        }

        // 2. Create and resize Descriptor Table
        m_DescriptorTable = m_Device->createDescriptorTable(m_BindingLayout.Get());
        if (!m_DescriptorTable) {
            ENG_CORE_ERROR("[NVRHIBindlessHeap] Failed to create NVRHI DescriptorTable!");
            m_BindingLayout = nullptr;
            return false;
        }

        m_Device->resizeDescriptorTable(m_DescriptorTable.Get(), m_Capacity, false);

        // 3. Create Default Sampler (Linear wrap)
        nvrhi::SamplerDesc sDesc;
        sDesc.setAllFilters(true);
        sDesc.setAllAddressModes(nvrhi::SamplerAddressMode::Wrap);
        m_DefaultSampler = m_Device->createSampler(sDesc);

        // 4. Create Reserved Default Textures
        if (!CreateDefaultTextures()) {
            ENG_CORE_ERROR("[NVRHIBindlessHeap] Failed to create default fallback textures!");
            Shutdown();
            return false;
        }

        // Initialize slots tracking
        {
            std::lock_guard<std::mutex> lock(m_SlotMutex);
            m_RegisteredTextures.resize(m_Capacity, nullptr);
            m_FreeSlots.clear();
            m_HighWaterMark = RESERVED_SLOTS;

            m_RegisteredTextures[SLOT_DEFAULT_WHITE] = m_DefaultWhiteTexture.Get();
            m_RegisteredTextures[SLOT_DEFAULT_NORMAL] = m_DefaultNormalTexture.Get();
            m_RegisteredTextures[SLOT_DEFAULT_ROUGHNESS_METAL] = m_DefaultRoughnessMetalTexture.Get();
            m_RegisteredTextures[SLOT_DEFAULT_BLACK] = m_DefaultBlackTexture.Get();
        }

        m_Initialized.store(true, std::memory_order_release);
        ENG_CORE_INFO("[NVRHIBindlessHeap] Initialized successfully with capacity = {} descriptors", m_Capacity);
        return true;
    }

    void NVRHIBindlessHeap::Shutdown() {
        if (!m_Initialized.load(std::memory_order_acquire)) {
            return;
        }

        std::lock_guard<std::mutex> lock(m_SlotMutex);
        m_DefaultWhiteTexture = nullptr;
        m_DefaultNormalTexture = nullptr;
        m_DefaultRoughnessMetalTexture = nullptr;
        m_DefaultBlackTexture = nullptr;
        m_DefaultSampler = nullptr;

        m_DescriptorTable = nullptr;
        m_BindingLayout = nullptr;
        m_Device = nullptr;
        m_RegisteredTextures.clear();
        m_FreeSlots.clear();
        m_HighWaterMark = 0;
        m_Capacity = 0;

        m_Initialized.store(false, std::memory_order_release);
        ENG_CORE_INFO("[NVRHIBindlessHeap] Shutdown complete");
    }

    bool NVRHIBindlessHeap::CreateDefaultTextures() {
        if (!m_Device) return false;

        auto create1x1 = [this](const char* name) -> nvrhi::TextureHandle {
            nvrhi::TextureDesc desc;
            desc.width = 1;
            desc.height = 1;
            desc.format = nvrhi::Format::RGBA8_UNORM;
            desc.dimension = nvrhi::TextureDimension::Texture2D;
            desc.initialState = nvrhi::ResourceStates::ShaderResource;
            desc.keepInitialState = true;
            desc.debugName = name;
            return m_Device->createTexture(desc);
        };

        // Slot 0: 1x1 White (255, 255, 255, 255) -> 0xFFFFFFFF
        m_DefaultWhiteTexture = create1x1("Bindless_DefaultWhite");
        // Slot 1: 1x1 Flat Normal (128, 128, 255, 255) -> 0xFFFF8080
        m_DefaultNormalTexture = create1x1("Bindless_DefaultNormal");
        // Slot 2: 1x1 Roughness/Metal (0, 128, 0, 255) -> 0xFF008000
        m_DefaultRoughnessMetalTexture = create1x1("Bindless_DefaultRoughnessMetal");
        // Slot 3: 1x1 Black (0, 0, 0, 0) -> 0x00000000
        m_DefaultBlackTexture = create1x1("Bindless_DefaultBlack");

        if (!m_DefaultWhiteTexture || !m_DefaultNormalTexture || !m_DefaultRoughnessMetalTexture || !m_DefaultBlackTexture) {
            return false;
        }

        uint32_t whitePixel = 0xFFFFFFFF;
        uint32_t normalPixel = 0xFFFF8080;
        uint32_t rmaPixel = 0xFF008000;
        uint32_t blackPixel = 0x00000000;

        nvrhi::CommandListHandle cl = m_Device->createCommandList();
        if (cl) {
            cl->open();
            cl->writeTexture(m_DefaultWhiteTexture.Get(), 0, 0, &whitePixel, sizeof(whitePixel), 0);
            cl->writeTexture(m_DefaultNormalTexture.Get(), 0, 0, &normalPixel, sizeof(normalPixel), 0);
            cl->writeTexture(m_DefaultRoughnessMetalTexture.Get(), 0, 0, &rmaPixel, sizeof(rmaPixel), 0);
            cl->writeTexture(m_DefaultBlackTexture.Get(), 0, 0, &blackPixel, sizeof(blackPixel), 0);
            cl->close();
            m_Device->executeCommandList(cl.Get());
        }

        // Register the 4 reserved slots into the descriptor table
        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(SLOT_DEFAULT_WHITE, m_DefaultWhiteTexture.Get()));
        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(SLOT_DEFAULT_NORMAL, m_DefaultNormalTexture.Get()));
        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(SLOT_DEFAULT_ROUGHNESS_METAL, m_DefaultRoughnessMetalTexture.Get()));
        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(SLOT_DEFAULT_BLACK, m_DefaultBlackTexture.Get()));

        return true;
    }

    uint32_t NVRHIBindlessHeap::RegisterTexture(nvrhi::ITexture* texture) {
        if (!m_Initialized.load(std::memory_order_relaxed)) {
            ENG_CORE_WARN("[NVRHIBindlessHeap] RegisterTexture called while uninitialized! Falling back to 0.");
            return SLOT_DEFAULT_WHITE;
        }

        if (!texture) {
            return SLOT_DEFAULT_WHITE;
        }

        uint32_t slot = 0;
        {
            std::lock_guard<std::mutex> lock(m_SlotMutex);
            if (!m_FreeSlots.empty()) {
                slot = m_FreeSlots.back();
                m_FreeSlots.pop_back();
            } else if (m_HighWaterMark < m_Capacity) {
                slot = m_HighWaterMark++;
            } else {
                ENG_CORE_ERROR("[NVRHIBindlessHeap] Descriptor heap exhausted! Max capacity: {}", m_Capacity);
                return SLOT_DEFAULT_WHITE;
            }

            m_RegisteredTextures[slot] = texture;
        }

        // Write descriptor into the allocated slot
        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(slot, texture));
        return slot;
    }

    void NVRHIBindlessHeap::UnregisterTexture(uint32_t slot) {
        if (!m_Initialized.load(std::memory_order_relaxed)) return;
        if (slot < RESERVED_SLOTS || slot >= m_Capacity) return;

        {
            std::lock_guard<std::mutex> lock(m_SlotMutex);
            if (!m_RegisteredTextures[slot]) return; // already unregistered

            m_RegisteredTextures[slot] = nullptr;
            m_FreeSlots.push_back(slot);
        }

        // Replace with black fallback texture
        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(slot, m_DefaultBlackTexture.Get()));
    }

    void NVRHIBindlessHeap::UpdateTexture(uint32_t slot, nvrhi::ITexture* texture) {
        if (!m_Initialized.load(std::memory_order_relaxed) || slot >= m_Capacity) return;

        nvrhi::ITexture* target = texture ? texture : m_DefaultWhiteTexture.Get();
        {
            std::lock_guard<std::mutex> lock(m_SlotMutex);
            m_RegisteredTextures[slot] = target;
        }

        m_Device->writeDescriptorTable(m_DescriptorTable.Get(), nvrhi::BindingSetItem::Texture_SRV(slot, target));
    }

    uint32_t NVRHIBindlessHeap::GetActiveTextureCount() const {
        if (!m_Initialized.load(std::memory_order_relaxed)) return 0;
        std::lock_guard<std::mutex> lock(m_SlotMutex);
        return m_HighWaterMark - static_cast<uint32_t>(m_FreeSlots.size());
    }

} // namespace Engivix
