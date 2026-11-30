#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <cmath>

namespace Engivix {

    VirtualShadowMap::VirtualShadowMap() {
        m_Clipmaps.resize(m_ClipmapLevels);
        size_t totalVirtualPages = static_cast<size_t>(m_ClipmapLevels) * m_PagesPerAxis * m_PagesPerAxis;
        m_PageTable.assign(totalVirtualPages, PageTableEntry{});
        m_PhysicalPageInUse.assign(m_TotalPhysicalPages, false);
        m_PhysicalPageToVirtual.resize(m_TotalPhysicalPages);
        m_FreePhysicalPages.clear();
        for (uint16_t i = 0; i < static_cast<uint16_t>(m_TotalPhysicalPages); ++i) {
            m_FreePhysicalPages.push_back(i);
        }
    }

    VirtualShadowMap::~VirtualShadowMap() {
        Shutdown();
    }

    bool VirtualShadowMap::Initialize(
        nvrhi::IDevice* device,
        uint32_t physicalRes,
        uint32_t virtualRes,
        uint32_t pageSize,
        uint32_t clipmapLevels
    ) {
        std::lock_guard<std::mutex> lock(m_Mutex);

        if (m_Initialized) Shutdown();

        m_Device = device;
        m_PhysicalResolution = physicalRes;
        m_VirtualResolution = virtualRes;
        m_PageSize = pageSize;
        m_ClipmapLevels = std::min(clipmapLevels, 8u);

        m_PagesPerAxis = m_VirtualResolution / m_PageSize;
        m_PhysicalPagesPerAxis = m_PhysicalResolution / m_PageSize;
        m_TotalPhysicalPages = m_PhysicalPagesPerAxis * m_PhysicalPagesPerAxis;

        // Initialize Page Table
        size_t totalVirtualPages = static_cast<size_t>(m_ClipmapLevels) * m_PagesPerAxis * m_PagesPerAxis;
        m_PageTable.assign(totalVirtualPages, PageTableEntry{});
        m_PageTableDirty = true;

        // Initialize Physical Pool
        m_PhysicalPageInUse.assign(m_TotalPhysicalPages, false);
        m_PhysicalPageToVirtual.resize(m_TotalPhysicalPages);
        m_FreePhysicalPages.clear();
        for (uint16_t i = 0; i < static_cast<uint16_t>(m_TotalPhysicalPages); ++i) {
            m_FreePhysicalPages.push_back(i);
        }
        m_DirtyPages.clear();

        m_Clipmaps.resize(m_ClipmapLevels);

        if (m_Device) {
            if (!CreateGPUResources()) {
                ENG_CORE_ERROR("[VirtualShadowMap] Failed to create GPU resources!");
                Shutdown();
                return false;
            }
        }

        m_Stats.VirtualResolution = m_VirtualResolution;
        m_Stats.PageSize = m_PageSize;
        m_Stats.ClipmapLevels = m_ClipmapLevels;
        m_Stats.PhysicalResolution = m_PhysicalResolution;
        m_Stats.PhysicalPagesTotal = m_TotalPhysicalPages;
        m_Stats.PhysicalPagesAllocated = 0;
        m_Stats.CachedPagesReused = 0;
        m_Stats.DirtyPagesRendered = 0;

        // Compute VRAM savings
        double theoreticalVRAM = static_cast<double>(m_ClipmapLevels) * m_VirtualResolution * m_VirtualResolution * 4.0;
        double actualVRAM = static_cast<double>(m_PhysicalResolution) * m_PhysicalResolution * 4.0 + totalVirtualPages * sizeof(PageTableEntry);
        m_Stats.VRAMSavingsPercentage = static_cast<float>((1.0 - (actualVRAM / theoreticalVRAM)) * 100.0);

        m_Initialized = true;
        ENG_CORE_INFO("[VirtualShadowMap] Initialized successfully. Virtual: {}x{}, Physical: {}x{}, Pages: {} (Saved: {:.2f}%% VRAM)",
            m_VirtualResolution, m_VirtualResolution, m_PhysicalResolution, m_PhysicalResolution, m_TotalPhysicalPages, m_Stats.VRAMSavingsPercentage);
        return true;
    }

    void VirtualShadowMap::Shutdown() {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_BindingSet = nullptr;
        m_BindingLayout = nullptr;
        m_VSMCB = nullptr;
        m_PageTableBuffer = nullptr;
        m_PhysicalDepthTexture = nullptr;

        m_PageTable.clear();
        m_PhysicalPageInUse.clear();
        m_PhysicalPageToVirtual.clear();
        m_FreePhysicalPages.clear();
        m_DirtyPages.clear();
        m_Clipmaps.clear();

        m_Initialized = false;
        m_Device = nullptr;
    }

    bool VirtualShadowMap::CreateGPUResources() {
        if (!m_Device) return false;

        // 1. Physical Depth Texture Atlas (e.g. 2048x2048 D32)
        nvrhi::TextureDesc tDesc;
        tDesc.width = m_PhysicalResolution;
        tDesc.height = m_PhysicalResolution;
        tDesc.format = nvrhi::Format::D32;
        tDesc.isRenderTarget = true;
        tDesc.isUAV = false;
        tDesc.initialState = nvrhi::ResourceStates::DepthWrite;
        tDesc.keepInitialState = true;
        tDesc.debugName = "VSM_PhysicalDepthAtlas";
        m_PhysicalDepthTexture = m_Device->createTexture(tDesc);
        if (!m_PhysicalDepthTexture) return false;

        // 2. Page Table Structured Buffer
        size_t totalVirtualPages = static_cast<size_t>(m_ClipmapLevels) * m_PagesPerAxis * m_PagesPerAxis;
        nvrhi::BufferDesc bDesc;
        bDesc.byteSize = totalVirtualPages * sizeof(PageTableEntry);
        bDesc.structStride = sizeof(PageTableEntry);
        bDesc.canHaveRawViews = false;
        bDesc.canHaveUAVs = false;
        bDesc.initialState = nvrhi::ResourceStates::ShaderResource;
        bDesc.keepInitialState = true;
        bDesc.debugName = "VSM_PageTableBuffer";
        m_PageTableBuffer = m_Device->createBuffer(bDesc);
        if (!m_PageTableBuffer) return false;

        // 3. VSM Constant Buffer
        nvrhi::BufferDesc cbDesc;
        cbDesc.byteSize = sizeof(VSMConstantBufferData);
        cbDesc.isConstantBuffer = true;
        cbDesc.isVolatile = true;
        cbDesc.debugName = "VSM_ConstantBuffer";
        m_VSMCB = m_Device->createBuffer(cbDesc);
        if (!m_VSMCB) return false;

        // 4. Binding Layout (Register Space 0)
        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.setVisibility(nvrhi::ShaderType::All);
        layoutDesc.setRegisterSpaceAndDescriptorSet(0);
        layoutDesc.addItem(nvrhi::BindingLayoutItem::ConstantBuffer(0));
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));
        layoutDesc.addItem(nvrhi::BindingLayoutItem::Texture_SRV(1));
        m_BindingLayout = m_Device->createBindingLayout(layoutDesc);
        if (!m_BindingLayout) return false;

        // 5. Binding Set
        nvrhi::BindingSetDesc setDesc;
        setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_VSMCB.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_PageTableBuffer.Get()));
        setDesc.addItem(nvrhi::BindingSetItem::Texture_SRV(1, m_PhysicalDepthTexture.Get()));
        m_BindingSet = m_Device->createBindingSet(setDesc, m_BindingLayout.Get());

        return m_BindingSet != nullptr;
    }

    void VirtualShadowMap::UpdateClipmaps(
        const glm::vec3& cameraPos,
        const glm::vec3& lightDir,
        float baseExtent,
        float extentMultiplier
    ) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_LightDirection = glm::normalize(lightDir);

        glm::vec3 lightForward = -m_LightDirection;
        glm::vec3 upRef = (std::abs(lightForward.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        glm::vec3 lightRight = glm::normalize(glm::cross(upRef, lightForward));
        glm::vec3 lightUp = glm::cross(lightForward, lightRight);

        for (uint32_t level = 0; level < m_ClipmapLevels; ++level) {
            auto& clip = m_Clipmaps[level];
            clip.Extent = baseExtent * std::pow(extentMultiplier, static_cast<float>(level));
            clip.TexelSize = (2.0f * clip.Extent) / static_cast<float>(m_VirtualResolution);

            // Project camera position into light basis
            float camX = glm::dot(cameraPos, lightRight);
            float camY = glm::dot(cameraPos, lightUp);
            float camZ = glm::dot(cameraPos, lightForward);

            // Snap to virtual texels to eliminate texel swimming / shimmering artifacts
            float snappedX = std::floor(camX / clip.TexelSize) * clip.TexelSize;
            float snappedY = std::floor(camY / clip.TexelSize) * clip.TexelSize;
            clip.Center = (lightRight * snappedX) + (lightUp * snappedY) + (lightForward * camZ);

            clip.LightView = glm::lookAt(clip.Center + lightForward * 500.0f, clip.Center, lightUp);
            clip.LightProj = glm::ortho(-clip.Extent, clip.Extent, -clip.Extent, clip.Extent, 0.1f, 1000.0f);
            clip.ViewProj = clip.LightProj * clip.LightView;
            clip.InvViewProj = glm::inverse(clip.ViewProj);
            clip.SnappedMin = glm::vec2(snappedX - clip.Extent, snappedY - clip.Extent);
        }
    }

    uint16_t VirtualShadowMap::RequestPage(uint32_t level, uint32_t pageX, uint32_t pageY) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (level >= m_ClipmapLevels || pageX >= m_PagesPerAxis || pageY >= m_PagesPerAxis) {
            return 0xFFFF;
        }

        uint32_t tableIdx = GetPageTableIndex(level, pageX, pageY);
        PageTableEntry& entry = m_PageTable[tableIdx];

        if (entry.Flags & static_cast<uint8_t>(VSMPageFlags::Allocated)) {
            // Already cached: reset age (LRU)
            entry.Age = 0;
            m_Stats.CachedPagesReused++;
            return entry.PhysicalPageID;
        }

        // Allocate physical page
        uint16_t physID = 0xFFFF;
        if (!m_FreePhysicalPages.empty()) {
            physID = m_FreePhysicalPages.front();
            m_FreePhysicalPages.pop_front();
        } else {
            // Pool is full: Evict oldest page (highest Age)
            uint8_t oldestAge = 0;
            uint16_t victimPhysID = 0;
            uint32_t victimTableIdx = 0;

            for (uint16_t p = 0; p < m_TotalPhysicalPages; ++p) {
                const auto& vCoord = m_PhysicalPageToVirtual[p];
                uint32_t tIdx = GetPageTableIndex(vCoord.Level, vCoord.PageX, vCoord.PageY);
                if (m_PageTable[tIdx].Age >= oldestAge) {
                    oldestAge = m_PageTable[tIdx].Age;
                    victimPhysID = p;
                    victimTableIdx = tIdx;
                }
            }

            // Evict victim
            m_PageTable[victimTableIdx].PhysicalPageID = 0xFFFF;
            m_PageTable[victimTableIdx].Flags = static_cast<uint8_t>(VSMPageFlags::None);
            m_PageTable[victimTableIdx].Age = 0;
            physID = victimPhysID;
        }

        entry.PhysicalPageID = physID;
        entry.Flags = static_cast<uint8_t>(VSMPageFlags::Allocated | VSMPageFlags::Dirty);
        entry.Age = 0;

        m_PhysicalPageInUse[physID] = true;
        m_PhysicalPageToVirtual[physID] = VirtualPageCoord{ static_cast<uint8_t>(level), static_cast<uint16_t>(pageX), static_cast<uint16_t>(pageY) };
        m_DirtyPages.push_back(VirtualPageCoord{ static_cast<uint8_t>(level), static_cast<uint16_t>(pageX), static_cast<uint16_t>(pageY) });

        m_PageTableDirty = true;
        m_Stats.PhysicalPagesAllocated = static_cast<uint32_t>(m_TotalPhysicalPages - m_FreePhysicalPages.size());
        m_Stats.DirtyPagesRendered++;

        return physID;
    }

    void VirtualShadowMap::MarkPageDirty(uint32_t level, uint32_t pageX, uint32_t pageY) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (level >= m_ClipmapLevels || pageX >= m_PagesPerAxis || pageY >= m_PagesPerAxis) return;

        uint32_t tableIdx = GetPageTableIndex(level, pageX, pageY);
        PageTableEntry& entry = m_PageTable[tableIdx];
        if (entry.Flags & static_cast<uint8_t>(VSMPageFlags::Allocated)) {
            entry.Flags |= static_cast<uint8_t>(VSMPageFlags::Dirty);
            m_DirtyPages.push_back(VirtualPageCoord{ static_cast<uint8_t>(level), static_cast<uint16_t>(pageX), static_cast<uint16_t>(pageY) });
            m_PageTableDirty = true;
        }
    }

    void VirtualShadowMap::InvalidateBoundingBox(uint32_t level, const glm::vec3& boxMin, const glm::vec3& boxMax) {
        if (level >= m_ClipmapLevels) return;
        const auto& clip = m_Clipmaps[level];

        glm::vec4 corners[8] = {
            glm::vec4(boxMin.x, boxMin.y, boxMin.z, 1.0f),
            glm::vec4(boxMax.x, boxMin.y, boxMin.z, 1.0f),
            glm::vec4(boxMin.x, boxMax.y, boxMin.z, 1.0f),
            glm::vec4(boxMax.x, boxMax.y, boxMin.z, 1.0f),
            glm::vec4(boxMin.x, boxMin.y, boxMax.z, 1.0f),
            glm::vec4(boxMax.x, boxMin.y, boxMax.z, 1.0f),
            glm::vec4(boxMin.x, boxMax.y, boxMax.z, 1.0f),
            glm::vec4(boxMax.x, boxMax.y, boxMax.z, 1.0f)
        };

        glm::vec2 uvMin(1.0f);
        glm::vec2 uvMax(0.0f);

        for (int i = 0; i < 8; ++i) {
            glm::vec4 p = clip.ViewProj * corners[i];
            glm::vec3 ndc = glm::vec3(p) / p.w;
            glm::vec2 uv = glm::vec2(ndc.x * 0.5f + 0.5f, -ndc.y * 0.5f + 0.5f);
            uvMin = glm::min(uvMin, uv);
            uvMax = glm::max(uvMax, uv);
        }

        if (uvMax.x < 0.0f || uvMin.x > 1.0f || uvMax.y < 0.0f || uvMin.y > 1.0f) return;

        uint32_t minPX = static_cast<uint32_t>(std::clamp(uvMin.x * m_PagesPerAxis, 0.0f, static_cast<float>(m_PagesPerAxis - 1)));
        uint32_t maxPX = static_cast<uint32_t>(std::clamp(uvMax.x * m_PagesPerAxis, 0.0f, static_cast<float>(m_PagesPerAxis - 1)));
        uint32_t minPY = static_cast<uint32_t>(std::clamp(uvMin.y * m_PagesPerAxis, 0.0f, static_cast<float>(m_PagesPerAxis - 1)));
        uint32_t maxPY = static_cast<uint32_t>(std::clamp(uvMax.y * m_PagesPerAxis, 0.0f, static_cast<float>(m_PagesPerAxis - 1)));

        for (uint32_t py = minPY; py <= maxPY; ++py) {
            for (uint32_t px = minPX; px <= maxPX; ++px) {
                MarkPageDirty(level, px, py);
            }
        }
    }

    void VirtualShadowMap::AgePagesAndEvict(uint32_t maxAgeFrames) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (size_t i = 0; i < m_PageTable.size(); ++i) {
            auto& entry = m_PageTable[i];
            if (entry.Flags & static_cast<uint8_t>(VSMPageFlags::Allocated)) {
                if (entry.Age < 255) entry.Age++;
                if (entry.Age >= maxAgeFrames) {
                    // Evict
                    uint16_t physID = entry.PhysicalPageID;
                    entry.PhysicalPageID = 0xFFFF;
                    entry.Flags = static_cast<uint8_t>(VSMPageFlags::None);
                    entry.Age = 0;

                    m_PhysicalPageInUse[physID] = false;
                    m_FreePhysicalPages.push_back(physID);
                    m_PageTableDirty = true;
                }
            }
        }
        m_Stats.PhysicalPagesAllocated = static_cast<uint32_t>(m_TotalPhysicalPages - m_FreePhysicalPages.size());
    }

    void VirtualShadowMap::UpdateGPUBuffers(nvrhi::ICommandList* cl) {
        if (!cl || !m_Initialized) return;
        std::lock_guard<std::mutex> lock(m_Mutex);

        // 1. Upload Page Table Structured Buffer
        if (m_PageTableDirty && m_PageTableBuffer) {
            cl->writeBuffer(m_PageTableBuffer.Get(), m_PageTable.data(), m_PageTable.size() * sizeof(PageTableEntry));
            m_PageTableDirty = false;
        }

        // 2. Upload VSM Constant Buffer
        if (m_VSMCB) {
            VSMConstantBufferData cbData{};
            for (uint32_t i = 0; i < m_ClipmapLevels; ++i) {
                cbData.ClipmapLightMatrices[i] = m_Clipmaps[i].ViewProj;
                cbData.ClipmapOriginsAndExtents[i] = glm::vec4(
                    m_Clipmaps[i].SnappedMin.x,
                    m_Clipmaps[i].SnappedMin.y,
                    m_Clipmaps[i].Extent,
                    m_Clipmaps[i].TexelSize
                );
            }
            cbData.VirtualParams = glm::vec4(
                static_cast<float>(m_VirtualResolution),
                static_cast<float>(m_PageSize),
                static_cast<float>(m_PagesPerAxis),
                static_cast<float>(m_ClipmapLevels)
            );
            cbData.PhysicalParams = glm::vec4(
                static_cast<float>(m_PhysicalResolution),
                static_cast<float>(m_PhysicalPagesPerAxis),
                1.0f / static_cast<float>(m_PhysicalResolution),
                static_cast<float>(m_TotalPhysicalPages)
            );
            cbData.VSMShadowParams = glm::vec4(0.0005f, 0.002f, 1.5f, m_Enabled ? 1.0f : 0.0f);

            cl->writeBuffer(m_VSMCB.Get(), &cbData, sizeof(cbData));
        }

        // Reset dirty pages tracker for the next frame
        m_DirtyPages.clear();
    }

} // namespace Engivix
