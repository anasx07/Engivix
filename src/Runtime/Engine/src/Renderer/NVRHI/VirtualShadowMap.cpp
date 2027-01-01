#include "Engivix/Renderer/NVRHI/VirtualShadowMap.h"
#include "Engivix/Renderer/NVRHI/NVRHIContext.h"
#include "Engivix/Renderer/NVRHI/NVRHIShaderCompiler.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include <algorithm>
#include <cmath>
#include <limits>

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
        if (m_Initialized) Shutdown();
        std::lock_guard<std::mutex> lock(m_Mutex);

        if (!device || physicalRes == 0 || virtualRes == 0 || pageSize == 0 ||
            physicalRes % pageSize != 0 || virtualRes % pageSize != 0 ||
            clipmapLevels == 0 || clipmapLevels > 8) return false;

        m_Device = device;
        m_PhysicalResolution = physicalRes;
        m_VirtualResolution = virtualRes;
        m_PageSize = pageSize;
        m_ClipmapLevels = clipmapLevels;

        m_PagesPerAxis = m_VirtualResolution / m_PageSize;
        m_PhysicalPagesPerAxis = m_PhysicalResolution / m_PageSize;
        m_TotalPhysicalPages = m_PhysicalPagesPerAxis * m_PhysicalPagesPerAxis;
        if (m_PagesPerAxis == 0 || m_TotalPhysicalPages == 0 || m_TotalPhysicalPages >= 0xFFFFu ||
            m_PagesPerAxis > std::numeric_limits<uint16_t>::max()) return false;
        const uint64_t virtualPageCount = static_cast<uint64_t>(m_PagesPerAxis) * m_PagesPerAxis * m_ClipmapLevels;
        if (virtualPageCount > std::numeric_limits<uint32_t>::max()) return false;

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
                m_BindingSet = nullptr; m_BindingLayout = nullptr; m_VSMCB = nullptr;
                m_PageTableBuffer = nullptr; m_PhysicalDepthTexture = nullptr;
                m_PhysicalPageFramebuffers.clear(); m_Device = nullptr;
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
        m_PhysicalPageFramebuffers.clear();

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

        // Physical pages are array slices so each dirty page can be cleared independently.
        nvrhi::TextureDesc tDesc;
        tDesc.width = m_PageSize;
        tDesc.height = m_PageSize;
        tDesc.arraySize = m_TotalPhysicalPages;
        tDesc.dimension = nvrhi::TextureDimension::Texture2DArray;
        tDesc.format = nvrhi::Format::D32;
        tDesc.isRenderTarget = true;
        tDesc.isShaderResource = true;
        tDesc.isUAV = false;
        tDesc.initialState = nvrhi::ResourceStates::DepthWrite;
        tDesc.keepInitialState = true;
        tDesc.debugName = "VSM_PhysicalDepthAtlas";
        m_PhysicalDepthTexture = m_Device->createTexture(tDesc);
        if (!m_PhysicalDepthTexture) return false;
        m_PhysicalPageFramebuffers.resize(m_TotalPhysicalPages);
        for (uint32_t page = 0; page < m_TotalPhysicalPages; ++page) {
            nvrhi::FramebufferDesc fbDesc;
            fbDesc.setDepthAttachment(m_PhysicalDepthTexture.Get(), nvrhi::TextureSubresourceSet().setArraySlices(page, 1));
            m_PhysicalPageFramebuffers[page] = m_Device->createFramebuffer(fbDesc);
            if (!m_PhysicalPageFramebuffers[page]) return false;
        }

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
        cbDesc.maxVersions = 64;
        cbDesc.initialState = nvrhi::ResourceStates::ConstantBuffer;
        cbDesc.keepInitialState = true;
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
        const glm::vec3 normalizedLight = glm::length(lightDir) > 1e-5f ? glm::normalize(lightDir) : glm::vec3(0.0f, -1.0f, 0.0f);
        const bool lightChanged = glm::dot(normalizedLight, m_LightDirection) < 0.99999f;
        bool clipmapMoved = lightChanged;
        m_LightDirection = normalizedLight;

        glm::vec3 lightForward = -m_LightDirection;
        glm::vec3 upRef = (std::abs(lightForward.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
        glm::vec3 lightRight = glm::normalize(glm::cross(upRef, lightForward));
        glm::vec3 lightUp = glm::cross(lightForward, lightRight);

        for (uint32_t level = 0; level < m_ClipmapLevels; ++level) {
            auto& clip = m_Clipmaps[level];
            const glm::vec3 previousCenter = clip.Center;
            const bool hadPrevious = clip.TexelSize > 0.0f;
            clip.Extent = baseExtent * std::pow(extentMultiplier, static_cast<float>(level));
            clip.TexelSize = (2.0f * clip.Extent) / static_cast<float>(m_VirtualResolution);

            // Project camera position into light basis
            float camX = glm::dot(cameraPos, lightRight);
            float camY = glm::dot(cameraPos, lightUp);
            float camZ = glm::dot(cameraPos, lightForward);

            // Snap to virtual texels to eliminate texel swimming / shimmering artifacts
            float snappedX = std::floor(camX / clip.TexelSize) * clip.TexelSize;
            float snappedY = std::floor(camY / clip.TexelSize) * clip.TexelSize;
            const float snappedZ = std::floor(camZ / clip.TexelSize) * clip.TexelSize;
            clip.Center = (lightRight * snappedX) + (lightUp * snappedY) + (lightForward * snappedZ);

            clip.LightView = glm::lookAt(clip.Center + lightForward * 500.0f, clip.Center, lightUp);
            clip.LightProj = glm::ortho(-clip.Extent, clip.Extent, -clip.Extent, clip.Extent, 0.1f, 1000.0f);
            clip.ViewProj = clip.LightProj * clip.LightView;
            clip.InvViewProj = glm::inverse(clip.ViewProj);
            clip.SnappedMin = glm::vec2(snappedX - clip.Extent, snappedY - clip.Extent);
            if (hadPrevious && glm::length(clip.Center - previousCenter) > clip.TexelSize * 0.25f) clipmapMoved = true;
        }
        // Clipmap page coordinates are camera-relative. Old cached mappings become stale
        // whenever the light basis or snapped origin changes, so invalidate the pool atomically.
        if (clipmapMoved) {
            for (auto& entry : m_PageTable) entry = PageTableEntry{};
            std::fill(m_PhysicalPageInUse.begin(), m_PhysicalPageInUse.end(), false);
            m_FreePhysicalPages.clear();
            for (uint32_t p = 0; p < m_TotalPhysicalPages; ++p) m_FreePhysicalPages.push_back(static_cast<uint16_t>(p));
            m_DirtyPages.clear();
            m_PageTableDirty = true;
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

        if (m_NewPageAllocationsThisFrame >= MAX_NEW_PAGES_PER_FRAME) return 0xFFFF;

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
                if (!m_PhysicalPageInUse[p]) continue;
                const auto& vCoord = m_PhysicalPageToVirtual[p];
                const uint32_t tIdx = GetPageTableIndex(vCoord.Level, vCoord.PageX, vCoord.PageY);
                if (tIdx < m_PageTable.size() && m_PageTable[tIdx].Age >= oldestAge) {
                    oldestAge = m_PageTable[tIdx].Age;
                    victimPhysID = p;
                    victimTableIdx = tIdx;
                }
            }

            // Evict victim
            if (victimTableIdx < m_PageTable.size()) {
                m_PageTable[victimTableIdx].PhysicalPageID = 0xFFFF;
                m_PageTable[victimTableIdx].Flags = static_cast<uint8_t>(VSMPageFlags::None);
                m_PageTable[victimTableIdx].Age = 0;
            }
            const auto evictedCoord = m_PhysicalPageToVirtual[victimPhysID];
            std::erase(m_DirtyPages, evictedCoord);
            physID = victimPhysID;
        }

        entry.PhysicalPageID = physID;
        entry.Flags = static_cast<uint8_t>(VSMPageFlags::Allocated | VSMPageFlags::Dirty);
        entry.Age = 0;

        m_PhysicalPageInUse[physID] = true;
        ++m_NewPageAllocationsThisFrame;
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
        if ((entry.Flags & static_cast<uint8_t>(VSMPageFlags::Allocated)) &&
            !(entry.Flags & static_cast<uint8_t>(VSMPageFlags::Dirty))) {
            entry.Flags |= static_cast<uint8_t>(VSMPageFlags::Dirty);
            m_DirtyPages.push_back(VirtualPageCoord{ static_cast<uint8_t>(level), static_cast<uint16_t>(pageX), static_cast<uint16_t>(pageY) });
            m_PageTableDirty = true;
        }
    }

    void VirtualShadowMap::RequestPagesForBounds(uint32_t level, const glm::vec3& boxMin, const glm::vec3& boxMax) {
        if (level >= m_ClipmapLevels || level >= m_Clipmaps.size()) return;
        const auto& clip = m_Clipmaps[level];
        glm::vec2 uvMin(1.0f), uvMax(0.0f);
        for (uint32_t i = 0; i < 8; ++i) {
            const glm::vec3 corner(
                (i & 1) ? boxMax.x : boxMin.x,
                (i & 2) ? boxMax.y : boxMin.y,
                (i & 4) ? boxMax.z : boxMin.z);
            const glm::vec4 p = clip.ViewProj * glm::vec4(corner, 1.0f);
            if (std::abs(p.w) < 1e-6f) continue;
            const glm::vec3 ndc = glm::vec3(p) / p.w;
            const glm::vec2 uv(ndc.x * 0.5f + 0.5f, -ndc.y * 0.5f + 0.5f);
            uvMin = glm::min(uvMin, uv);
            uvMax = glm::max(uvMax, uv);
        }
        if (uvMax.x < 0.0f || uvMin.x > 1.0f || uvMax.y < 0.0f || uvMin.y > 1.0f) return;
        const uint32_t minX = static_cast<uint32_t>(std::clamp(std::floor(uvMin.x * m_PagesPerAxis), 0.0f, float(m_PagesPerAxis - 1)));
        const uint32_t maxX = static_cast<uint32_t>(std::clamp(std::floor(uvMax.x * m_PagesPerAxis), 0.0f, float(m_PagesPerAxis - 1)));
        const uint32_t minY = static_cast<uint32_t>(std::clamp(std::floor(uvMin.y * m_PagesPerAxis), 0.0f, float(m_PagesPerAxis - 1)));
        const uint32_t maxY = static_cast<uint32_t>(std::clamp(std::floor(uvMax.y * m_PagesPerAxis), 0.0f, float(m_PagesPerAxis - 1)));
        // Skip oversized bounds that cover an entire clipmap level to prevent O(W*H) CPU spikes.
        const uint32_t spanX = maxX - minX + 1;
        const uint32_t spanY = maxY - minY + 1;
        if (spanX * spanY > 1024u) return;
        std::lock_guard<std::mutex> lock(m_Mutex);
        const uint32_t levelOffset = level * m_PagesPerAxis * m_PagesPerAxis;
        for (uint32_t y = minY; y <= maxY; ++y) {
            const uint32_t rowOffset = levelOffset + y * m_PagesPerAxis;
            for (uint32_t x = minX; x <= maxX; ++x) {
                const uint32_t tableIdx = rowOffset + x;
                if (tableIdx >= m_PageTable.size()) continue;
                PageTableEntry& entry = m_PageTable[tableIdx];
                if (entry.Flags & static_cast<uint8_t>(VSMPageFlags::Allocated)) {
                    entry.Age = 0;
                    m_Stats.CachedPagesReused++;
                    continue;
                }
                if (m_NewPageAllocationsThisFrame >= MAX_NEW_PAGES_PER_FRAME) {
                    return;
                }
                uint16_t physID = 0xFFFF;
                if (!m_FreePhysicalPages.empty()) {
                    physID = m_FreePhysicalPages.front();
                    m_FreePhysicalPages.pop_front();
                } else {
                    uint8_t oldestAge = 0;
                    uint16_t victimPhysID = 0;
                    uint32_t victimTableIdx = 0;
                    for (uint16_t p = 0; p < m_TotalPhysicalPages; ++p) {
                        if (!m_PhysicalPageInUse[p]) continue;
                        const auto& vCoord = m_PhysicalPageToVirtual[p];
                        const uint32_t tIdx = GetPageTableIndex(vCoord.Level, vCoord.PageX, vCoord.PageY);
                        if (tIdx < m_PageTable.size() && m_PageTable[tIdx].Age >= oldestAge) {
                            oldestAge = m_PageTable[tIdx].Age;
                            victimPhysID = p;
                            victimTableIdx = tIdx;
                        }
                    }
                    if (victimTableIdx < m_PageTable.size()) {
                        m_PageTable[victimTableIdx].PhysicalPageID = 0xFFFF;
                        m_PageTable[victimTableIdx].Flags = static_cast<uint8_t>(VSMPageFlags::None);
                        m_PageTable[victimTableIdx].Age = 0;
                    }
                    const auto evictedCoord = m_PhysicalPageToVirtual[victimPhysID];
                    std::erase(m_DirtyPages, evictedCoord);
                    physID = victimPhysID;
                }
                entry.PhysicalPageID = physID;
                entry.Flags = static_cast<uint8_t>(VSMPageFlags::Allocated | VSMPageFlags::Dirty);
                entry.Age = 0;
                m_PhysicalPageInUse[physID] = true;
                ++m_NewPageAllocationsThisFrame;
                m_PhysicalPageToVirtual[physID] = VirtualPageCoord{ static_cast<uint8_t>(level), static_cast<uint16_t>(x), static_cast<uint16_t>(y) };
                m_DirtyPages.push_back(VirtualPageCoord{ static_cast<uint8_t>(level), static_cast<uint16_t>(x), static_cast<uint16_t>(y) });
                m_PageTableDirty = true;
                m_Stats.PhysicalPagesAllocated = static_cast<uint32_t>(m_TotalPhysicalPages - m_FreePhysicalPages.size());
                m_Stats.DirtyPagesRendered++;
            }
        }
    }

    glm::mat4 VirtualShadowMap::GetPageViewProjection(const VirtualPageCoord& page) const {
        if (page.Level >= m_Clipmaps.size()) return glm::mat4(1.0f);
        const auto& clip = m_Clipmaps[page.Level];
        const float pageExtent = (2.0f * clip.Extent) / static_cast<float>(m_PagesPerAxis);
        const float left = -clip.Extent + static_cast<float>(page.PageX) * pageExtent;
        const float top = clip.Extent - static_cast<float>(page.PageY) * pageExtent;
        const glm::mat4 pageProjection = glm::ortho(left, left + pageExtent, top - pageExtent, top, 0.1f, 1000.0f);
        return pageProjection * clip.LightView;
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
            const glm::vec4 p = clip.ViewProj * corners[i];
            if (std::abs(p.w) < 1e-6f) continue;
            const glm::vec3 ndc = glm::vec3(p) / p.w;
            const glm::vec2 uv = glm::vec2(ndc.x * 0.5f + 0.5f, -ndc.y * 0.5f + 0.5f);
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
                    const uint16_t physID = entry.PhysicalPageID;
                    entry.PhysicalPageID = 0xFFFF;
                    entry.Flags = static_cast<uint8_t>(VSMPageFlags::None);
                    entry.Age = 0;

                    if (physID < m_TotalPhysicalPages) {
                        m_PhysicalPageInUse[physID] = false;
                        m_FreePhysicalPages.push_back(physID);
                    }
                    m_PageTableDirty = true;
                }
            }
        }
        std::erase_if(m_DirtyPages, [this](const VirtualPageCoord& c) {
            const uint32_t idx = GetPageTableIndex(c.Level, c.PageX, c.PageY);
            return idx >= m_PageTable.size() || m_PageTable[idx].PhysicalPageID == 0xFFFF;
        });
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

    }

    void VirtualShadowMap::ClearDirtyPages() {
        std::lock_guard<std::mutex> lock(m_Mutex);
        for (const auto& page : m_DirtyPages) {
            if (page.Level >= m_ClipmapLevels || page.PageX >= m_PagesPerAxis || page.PageY >= m_PagesPerAxis) continue;
            auto& entry = m_PageTable[GetPageTableIndex(page.Level, page.PageX, page.PageY)];
            entry.Flags &= ~static_cast<uint8_t>(VSMPageFlags::Dirty);
        }
        if (!m_DirtyPages.empty()) m_PageTableDirty = true;
        m_DirtyPages.clear();
    }

    void VirtualShadowMap::BeginFrame() {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_NewPageAllocationsThisFrame = 0;
    }

    uint16_t VirtualShadowMap::GetResidentPhysicalPage(const VirtualPageCoord& page) const {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (page.Level >= m_ClipmapLevels || page.PageX >= m_PagesPerAxis || page.PageY >= m_PagesPerAxis)
            return 0xFFFF;
        const auto& entry = m_PageTable[GetPageTableIndex(page.Level, page.PageX, page.PageY)];
        return (entry.Flags & static_cast<uint8_t>(VSMPageFlags::Allocated)) ? entry.PhysicalPageID : 0xFFFF;
    }

    void VirtualShadowMap::ClearDirtyPage(const VirtualPageCoord& page) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (page.Level < m_ClipmapLevels && page.PageX < m_PagesPerAxis && page.PageY < m_PagesPerAxis) {
            auto& entry = m_PageTable[GetPageTableIndex(page.Level, page.PageX, page.PageY)];
            entry.Flags &= ~static_cast<uint8_t>(VSMPageFlags::Dirty);
            m_PageTableDirty = true;
        }
        m_DirtyPages.erase(std::remove(m_DirtyPages.begin(), m_DirtyPages.end(), page), m_DirtyPages.end());
    }

    bool VirtualShadowMap::InitPageMarkingPipeline() {
        if (m_PageMarkPipeline) return true;
        if (m_PageMarkInitAttempted || !m_Device) return false;
        m_PageMarkInitAttempted = true;

        std::vector<uint8_t> bytes = VFS::ReadFile("EngineContent/Shaders/NVRHI/VSMPageMarking.hlsl");
        if (bytes.empty()) {
            bytes = VFS::ReadFile("Shaders/NVRHI/VSMPageMarking.hlsl");
        }
        if (bytes.empty()) {
            ENG_CORE_WARN("[VirtualShadowMap] VSMPageMarking.hlsl not found; falling back to CPU page marking.");
            return false;
        }

        ShaderCompileOptions opt;
        opt.source.assign(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        opt.entryPoint = "main";
        opt.stage = nvrhi::ShaderType::Compute;
        opt.targetBackend = NVRHIContext::GetBackend();
        opt.debugName = "VSMPageMarkingCS";

        auto compiled = NVRHIShaderCompiler::Compile(opt);
        if (!compiled.success || compiled.bytecode.empty()) {
            ENG_CORE_WARN("[VirtualShadowMap] Failed to compile VSMPageMarking.hlsl: {}", compiled.errorMessage);
            return false;
        }

        auto cs = m_Device->createShader(
            nvrhi::ShaderDesc(nvrhi::ShaderType::Compute).setDebugName("VSMPageMarkingCS"),
            compiled.bytecode.data(),
            compiled.bytecode.size()
        );
        if (!cs) return false;

        m_PageMarkCB = m_Device->createBuffer(
            nvrhi::BufferDesc()
                .setByteSize(sizeof(glm::mat4) * 8 + sizeof(uint32_t) * 4)
                .setIsConstantBuffer(true)
                .setIsVolatile(true)
                .setMaxVersions(16)
                .setDebugName("VSM_PageMarkCB")
        );

        const size_t totalPages = static_cast<size_t>(m_ClipmapLevels) * m_PagesPerAxis * m_PagesPerAxis;
        m_PageMarkBuffer = m_Device->createBuffer(
            nvrhi::BufferDesc()
                .setByteSize(totalPages * sizeof(uint32_t))
                .setStructStride(sizeof(uint32_t))
                .setCanHaveUAVs(true)
                .setInitialState(nvrhi::ResourceStates::UnorderedAccess)
                .setKeepInitialState(true)
                .setDebugName("VSM_PageMarkFlags")
        );

        nvrhi::BindingLayoutDesc layoutDesc;
        layoutDesc.visibility = nvrhi::ShaderType::Compute;
        layoutDesc.addItem(nvrhi::BindingLayoutItem::VolatileConstantBuffer(0));
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_SRV(0));
        layoutDesc.addItem(nvrhi::BindingLayoutItem::StructuredBuffer_UAV(0));
        m_PageMarkBindingLayout = m_Device->createBindingLayout(layoutDesc);
        if (!m_PageMarkBindingLayout || !m_PageMarkCB || !m_PageMarkBuffer) return false;

        nvrhi::ComputePipelineDesc pDesc;
        pDesc.setComputeShader(cs.Get());
        pDesc.addBindingLayout(m_PageMarkBindingLayout.Get());
        m_PageMarkPipeline = m_Device->createComputePipeline(pDesc);
        if (m_PageMarkPipeline) {
            ENG_CORE_INFO("[VirtualShadowMap] GPU-driven page marking compute pipeline initialized.");
        }
        return m_PageMarkPipeline != nullptr;
    }

    bool VirtualShadowMap::DispatchGPUPageMarking(nvrhi::ICommandList* cl, const std::vector<glm::vec4>& casterBounds) {
        if (!cl || !m_Initialized || casterBounds.empty()) return false;
        if (!InitPageMarkingPipeline()) return false;

        const uint32_t casterCount = static_cast<uint32_t>(casterBounds.size());
        if (!m_CasterBoundsBuffer || m_CasterBoundsCapacity < casterCount) {
            m_CasterBoundsCapacity = std::max(casterCount, std::max(256u, m_CasterBoundsCapacity * 2u));
            m_CasterBoundsBuffer = m_Device->createBuffer(
                nvrhi::BufferDesc()
                    .setByteSize(static_cast<uint64_t>(m_CasterBoundsCapacity) * sizeof(glm::vec4))
                    .setStructStride(sizeof(glm::vec4))
                    .setInitialState(nvrhi::ResourceStates::ShaderResource)
                    .setKeepInitialState(true)
                    .setDebugName("VSM_CasterBounds")
            );
            m_PageMarkBindingSet = nullptr;
        }
        if (!m_CasterBoundsBuffer) return false;

        if (!m_PageMarkBindingSet) {
            nvrhi::BindingSetDesc setDesc;
            setDesc.addItem(nvrhi::BindingSetItem::ConstantBuffer(0, m_PageMarkCB.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_SRV(0, m_CasterBoundsBuffer.Get()));
            setDesc.addItem(nvrhi::BindingSetItem::StructuredBuffer_UAV(0, m_PageMarkBuffer.Get()));
            m_PageMarkBindingSet = m_Device->createBindingSet(setDesc, m_PageMarkBindingLayout.Get());
        }
        if (!m_PageMarkBindingSet) return false;

        struct PageMarkCBData {
            glm::mat4 ClipmapViewProj[8];
            uint32_t PagesPerAxis;
            uint32_t ClipmapLevels;
            uint32_t CasterCount;
            uint32_t Padding0;
        } cb{};
        for (uint32_t i = 0; i < std::min<uint32_t>(m_ClipmapLevels, 8u); ++i) {
            cb.ClipmapViewProj[i] = m_Clipmaps[i].ViewProj;
        }
        cb.PagesPerAxis = m_PagesPerAxis;
        cb.ClipmapLevels = m_ClipmapLevels;
        cb.CasterCount = casterCount;

        cl->writeBuffer(m_PageMarkCB.Get(), &cb, sizeof(cb));
        cl->writeBuffer(m_CasterBoundsBuffer.Get(), casterBounds.data(), static_cast<size_t>(casterCount) * sizeof(glm::vec4));
        cl->clearBufferUInt(m_PageMarkBuffer.Get(), 0u);

        nvrhi::ComputeState state;
        state.setPipeline(m_PageMarkPipeline.Get());
        state.addBindingSet(m_PageMarkBindingSet.Get());
        cl->setComputeState(state);
        cl->dispatch((casterCount + 63u) / 64u, 1u, 1u);
        return true;
    }

} // namespace Engivix
