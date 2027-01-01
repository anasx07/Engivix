#include "DynamicUIAtlas.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "Engivix/Core/Log.h"
#include <cstring>
#include <algorithm>
#include <cmath>

namespace Engivix::UI {

DynamicUIAtlas::DynamicUIAtlas(uint32_t width, uint32_t height, EAtlasPackingStrategy strategy)
    : m_Width(std::clamp(width, 4u, 8192u)), m_Height(std::clamp(height, 4u, 8192u)), m_Strategy(strategy) {
    Reset();
}

DynamicUIAtlas::~DynamicUIAtlas() {
    Shutdown();
}

void DynamicUIAtlas::Reset() {
    std::lock_guard<std::mutex> lock(m_Mutex);

    m_AtlasPixels.assign(static_cast<size_t>(m_Width) * static_cast<size_t>(m_Height) * 4, 0);
    m_Allocations.clear();
    m_IconTiers.clear();
    m_FailedTiers.clear();
    m_FreeSpaces.clear();

    // Start with the full canvas as a single free rectangle
    m_FreeSpaces.push_back({ 0, 0, static_cast<int>(m_Width), static_cast<int>(m_Height) });

    // Grid state
    m_GridCurrentX = 0;
    m_GridCurrentY = 0;
    m_GridRowHeight = 0;

    // Reserve a 4x4 pure white pixel block at (0,0) for default / untextured quads
    AtlasRect whiteRect;
    if (AllocateGuillotine(4, 4, 0, whiteRect)) {
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                size_t idx = (static_cast<size_t>(whiteRect.y + y) * m_Width + (whiteRect.x + x)) * 4;
                m_AtlasPixels[idx + 0] = 255;
                m_AtlasPixels[idx + 1] = 255;
                m_AtlasPixels[idx + 2] = 255;
                m_AtlasPixels[idx + 3] = 255;
            }
        }
        AtlasAllocation whiteAlloc;
        whiteAlloc.rect = whiteRect;
        whiteAlloc.uvRect = glm::vec4(
            static_cast<float>(whiteRect.x + 1) / static_cast<float>(m_Width),
            static_cast<float>(whiteRect.y + 1) / static_cast<float>(m_Height),
            2.0f / static_cast<float>(m_Width),
            2.0f / static_cast<float>(m_Height)
        );
        whiteAlloc.isValid = true;
        // Note: Do NOT store under key 0 in m_Allocations so HasAllocation(0) returns false.
        // Untextured quads use m_DefaultWhiteTexture and never remap to the dynamic atlas.
    }

    m_IsDirty = true;
}

bool DynamicUIAtlas::Init(nvrhi::IDevice* device, nvrhi::IBindingLayout* bindingLayout, nvrhi::ISampler* sampler) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (!device) return false;

    if (m_AtlasTexture) {
        m_AtlasTexture = nullptr;
    }

    nvrhi::TextureDesc desc;
    desc.width = m_Width;
    desc.height = m_Height;
    desc.format = nvrhi::Format::RGBA8_UNORM;
    desc.dimension = nvrhi::TextureDimension::Texture2D;
    desc.initialState = nvrhi::ResourceStates::ShaderResource;
    desc.keepInitialState = true;
    desc.debugName = "NVRHIUI_DynamicAtlas_" + std::to_string(m_Width) + "x" + std::to_string(m_Height);

    m_AtlasTexture = device->createTexture(desc);
    if (!m_AtlasTexture) {
        ENG_CORE_ERROR("[DynamicUIAtlas] Failed to create NVRHI texture {}x{}.", m_Width, m_Height);
        return false;
    }

    m_Initialized = true;
    m_IsDirty = true;
    ENG_CORE_INFO("[DynamicUIAtlas] Initialized {}x{} RGBA8 dynamic UI texture atlas.", m_Width, m_Height);
    return true;
}

void DynamicUIAtlas::Shutdown() {
    std::lock_guard<std::mutex> lock(m_Mutex);
    m_AtlasTexture = nullptr;
    m_Allocations.clear();
    m_IconTiers.clear();
    m_FailedTiers.clear();
    m_FreeSpaces.clear();
    m_AtlasPixels.clear();
    m_Initialized = false;
    m_IsDirty = false;
}

TextureHandle DynamicUIAtlas::GetTextureHandle() const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    return reinterpret_cast<TextureHandle>(m_AtlasTexture.Get());
}

bool DynamicUIAtlas::AllocateGuillotine(int w, int h, int padding, AtlasRect& outRect) {
    int neededW = w + padding * 2;
    int neededH = h + padding * 2;

    int bestIdx = -1;
    int bestShortSide = 0x7FFFFFFF;
    int bestArea = 0x7FFFFFFF;

    for (size_t i = 0; i < m_FreeSpaces.size(); ++i) {
        const auto& space = m_FreeSpaces[i];
        if (space.w >= neededW && space.h >= neededH) {
            int leftoverW = space.w - neededW;
            int leftoverH = space.h - neededH;
            int shortSide = std::min(leftoverW, leftoverH);
            int area = space.w * space.h;

            // Best Short Side Fit (BSSF) with Best Area Fit (BAF) tie breaker
            if (shortSide < bestShortSide || (shortSide == bestShortSide && area < bestArea)) {
                bestShortSide = shortSide;
                bestArea = area;
                bestIdx = static_cast<int>(i);
            }
        }
    }

    if (bestIdx < 0) {
        ENG_CORE_WARN("[DynamicUIAtlas] Guillotine bin packing failed to allocate {}x{} (padding={}). Atlas full!", w, h, padding);
        return false;
    }

    AtlasRect space = m_FreeSpaces[bestIdx];
    m_FreeSpaces.erase(m_FreeSpaces.begin() + bestIdx);

    outRect.x = space.x + padding;
    outRect.y = space.y + padding;
    outRect.w = w;
    outRect.h = h;

    int leftoverW = space.w - neededW;
    int leftoverH = space.h - neededH;

    // Guillotine shorter-axis split rule
    if (leftoverW <= leftoverH) {
        // Horizontal split first
        if (leftoverW > 0) {
            m_FreeSpaces.push_back({ space.x + neededW, space.y, leftoverW, neededH });
        }
        if (leftoverH > 0) {
            m_FreeSpaces.push_back({ space.x, space.y + neededH, space.w, leftoverH });
        }
    } else {
        // Vertical split first
        if (leftoverW > 0) {
            m_FreeSpaces.push_back({ space.x + neededW, space.y, leftoverW, space.h });
        }
        if (leftoverH > 0) {
            m_FreeSpaces.push_back({ space.x, space.y + neededH, neededW, leftoverH });
        }
    }

    return true;
}

bool DynamicUIAtlas::AllocateGrid(int w, int h, int padding, AtlasRect& outRect) {
    int neededW = w + padding * 2;
    int neededH = h + padding * 2;
    int step = std::max(m_GridCellSize, std::max(neededW, neededH));

    if (m_GridCurrentX + step > static_cast<int>(m_Width)) {
        m_GridCurrentX = 0;
        m_GridCurrentY += m_GridRowHeight;
        m_GridRowHeight = 0;
    }

    if (m_GridCurrentY + step > static_cast<int>(m_Height)) {
        ENG_CORE_WARN("[DynamicUIAtlas] Grid bin packing failed to allocate {}x{} (step={}). Atlas full!", w, h, step);
        return false;
    }

    outRect.x = m_GridCurrentX + padding;
    outRect.y = m_GridCurrentY + padding;
    outRect.w = w;
    outRect.h = h;

    m_GridCurrentX += step;
    m_GridRowHeight = std::max(m_GridRowHeight, step);
    return true;
}

AtlasAllocation DynamicUIAtlas::AllocateAndWrite(uint64_t key, int width, int height, const uint8_t* pixels, int padding) {
    std::lock_guard<std::mutex> lock(m_Mutex);

    if (width <= 0 || height <= 0 || padding < 0) {
        return AtlasAllocation{};
    }

    if (key != 0) {
        auto it = m_Allocations.find(key);
        if (it != m_Allocations.end()) {
            return it->second;
        }
    }

    AtlasRect rect{};
    bool success = false;
    if (m_Strategy == EAtlasPackingStrategy::Guillotine) {
        success = AllocateGuillotine(width, height, padding, rect);
    } else {
        success = AllocateGrid(width, height, padding, rect);
    }

    if (!success) {
        return AtlasAllocation{};
    }

    // Blit pixel data into CPU buffer
    if (pixels && !m_AtlasPixels.empty()) {
        for (int r = 0; r < height; ++r) {
            size_t dstIdx = (static_cast<size_t>(rect.y + r) * m_Width + static_cast<size_t>(rect.x)) * 4;
            const uint8_t* src = &pixels[static_cast<size_t>(r) * static_cast<size_t>(width) * 4];
            std::memcpy(&m_AtlasPixels[dstIdx], src, static_cast<size_t>(width) * 4);
        }

        // Extrude border pixels into padding to eliminate bilinear color bleed
        if (padding > 0) {
            for (int p = 1; p <= padding; ++p) {
                // Top row extrusion
                if (rect.y - p >= 0) {
                    size_t dst = (static_cast<size_t>(rect.y - p) * m_Width + rect.x) * 4;
                    size_t src = (static_cast<size_t>(rect.y) * m_Width + rect.x) * 4;
                    std::memcpy(&m_AtlasPixels[dst], &m_AtlasPixels[src], static_cast<size_t>(width) * 4);
                }
                // Bottom row extrusion
                if (rect.y + height - 1 + p < static_cast<int>(m_Height)) {
                    size_t dst = (static_cast<size_t>(rect.y + height - 1 + p) * m_Width + rect.x) * 4;
                    size_t src = (static_cast<size_t>(rect.y + height - 1) * m_Width + rect.x) * 4;
                    std::memcpy(&m_AtlasPixels[dst], &m_AtlasPixels[src], static_cast<size_t>(width) * 4);
                }
            }

            // Left & right column extrusion (including corners)
            for (int r = -padding; r < height + padding; ++r) {
                int py = rect.y + r;
                if (py < 0 || py >= static_cast<int>(m_Height)) continue;

                size_t rowStart = static_cast<size_t>(py) * m_Width * 4;
                for (int p = 1; p <= padding; ++p) {
                    if (rect.x - p >= 0) {
                        std::memcpy(&m_AtlasPixels[rowStart + (rect.x - p) * 4],
                                    &m_AtlasPixels[rowStart + rect.x * 4], 4);
                    }
                    if (rect.x + width - 1 + p < static_cast<int>(m_Width)) {
                        std::memcpy(&m_AtlasPixels[rowStart + (rect.x + width - 1 + p) * 4],
                                    &m_AtlasPixels[rowStart + (rect.x + width - 1) * 4], 4);
                    }
                }
            }
        }
    }

    AtlasAllocation alloc;
    alloc.rect = rect;
    alloc.uvRect = glm::vec4(
        static_cast<float>(rect.x) / static_cast<float>(m_Width),
        static_cast<float>(rect.y) / static_cast<float>(m_Height),
        static_cast<float>(rect.w) / static_cast<float>(m_Width),
        static_cast<float>(rect.h) / static_cast<float>(m_Height)
    );
    alloc.isValid = true;

    if (key != 0) {
        m_Allocations[key] = alloc;
    }
    m_IsDirty = true;

    return alloc;
}

AtlasAllocation DynamicUIAtlas::AllocateThumbnail(uint64_t handle, int width, int height, const uint8_t* pixels, int padding) {
    constexpr int kMaxThumbnailDim = 128;
    if (pixels && width > 0 && height > 0 && (width > kMaxThumbnailDim || height > kMaxThumbnailDim)) {
        const float scale = static_cast<float>(kMaxThumbnailDim) / static_cast<float>(std::max(width, height));
        const int dstW = std::max(1, static_cast<int>(std::lround(width * scale)));
        const int dstH = std::max(1, static_cast<int>(std::lround(height * scale)));
        std::vector<uint8_t> resized(static_cast<size_t>(dstW) * static_cast<size_t>(dstH) * 4u, 0);

        for (int y = 0; y < dstH; ++y) {
            const float sy = (static_cast<float>(y) + 0.5f) * (static_cast<float>(height) / static_cast<float>(dstH)) - 0.5f;
            const int y0 = std::clamp(static_cast<int>(std::floor(sy)), 0, height - 1);
            const int y1 = std::min(y0 + 1, height - 1);
            const float fy = std::clamp(sy - static_cast<float>(y0), 0.0f, 1.0f);

            for (int x = 0; x < dstW; ++x) {
                const float sx = (static_cast<float>(x) + 0.5f) * (static_cast<float>(width) / static_cast<float>(dstW)) - 0.5f;
                const int x0 = std::clamp(static_cast<int>(std::floor(sx)), 0, width - 1);
                const int x1 = std::min(x0 + 1, width - 1);
                const float fx = std::clamp(sx - static_cast<float>(x0), 0.0f, 1.0f);

                const uint8_t* p00 = pixels + (static_cast<size_t>(y0) * width + x0) * 4u;
                const uint8_t* p10 = pixels + (static_cast<size_t>(y0) * width + x1) * 4u;
                const uint8_t* p01 = pixels + (static_cast<size_t>(y1) * width + x0) * 4u;
                const uint8_t* p11 = pixels + (static_cast<size_t>(y1) * width + x1) * 4u;
                uint8_t* dst = resized.data() + (static_cast<size_t>(y) * dstW + x) * 4u;

                for (int c = 0; c < 4; ++c) {
                    const float top = p00[c] + (p10[c] - p00[c]) * fx;
                    const float bot = p01[c] + (p11[c] - p01[c]) * fx;
                    dst[c] = static_cast<uint8_t>(std::clamp(std::lround(top + (bot - top) * fy), 0L, 255L));
                }
            }
        }

        return AllocateAndWrite(handle, dstW, dstH, resized.data(), padding);
    }
    return AllocateAndWrite(handle, width, height, pixels, padding);
}

AtlasAllocation DynamicUIAtlas::AllocateIcon(const std::string& iconName, int size, int padding) {
    uint64_t iconKey = std::hash<std::string>{}(iconName + "@" + std::to_string(size));
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        auto it = m_Allocations.find(iconKey);
        if (it != m_Allocations.end()) {
            return it->second;
        }
    }

    // Retrieve from IconLibrary
    const auto& iconData = IconLibrary::get().getIcon(iconName, size);
    if (!iconData.isValid) {
        return AtlasAllocation{};
    }

    int rawW = 0, rawH = 0;
    const uint8_t* rawPixels = IconLibrary::get().getRawAtlasPixels(size, rawW, rawH);
    if (!rawPixels || rawW <= 0 || rawH <= 0) {
        return AtlasAllocation{};
    }

    // Extract sub-rectangle of icon from IconLibrary raw pixels
    int srcX = std::max(0, static_cast<int>(std::round(iconData.uvMin.x * rawW)));
    int srcY = std::max(0, static_cast<int>(std::round(iconData.uvMin.y * rawH)));
    int srcW = iconData.width > 0 ? iconData.width : size;
    int srcH = iconData.height > 0 ? iconData.height : size;
    if (srcX + srcW > rawW) srcW = rawW - srcX;
    if (srcY + srcH > rawH) srcH = rawH - srcY;

    std::vector<uint8_t> subPixels(static_cast<size_t>(srcW) * static_cast<size_t>(srcH) * 4);
    for (int y = 0; y < srcH; ++y) {
        const uint8_t* srcRow = &rawPixels[((srcY + y) * rawW + srcX) * 4];
        std::memcpy(&subPixels[y * srcW * 4], srcRow, static_cast<size_t>(srcW) * 4);
    }

    return AllocateAndWrite(iconKey, srcW, srcH, subPixels.data(), padding);
}

bool DynamicUIAtlas::PackIconLibraryAtlas(int size, int padding) {
    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        if (m_IconTiers.find(size) != m_IconTiers.end()) {
            return true;
        }
        if (m_FailedTiers.find(size) != m_FailedTiers.end()) {
            return false;
        }
    }

    int w = 0, h = 0;
    const uint8_t* pixels = IconLibrary::get().getRawAtlasPixels(size, w, h);
    if (!pixels || w <= 0 || h <= 0) {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_FailedTiers.insert(size);
        return false;
    }

    uint64_t tierKey = static_cast<uint64_t>(0xF0000000ULL | static_cast<uint32_t>(size));
    AtlasAllocation alloc = AllocateAndWrite(tierKey, w, h, pixels, padding);
    if (!alloc.isValid) {
        {
            std::lock_guard<std::mutex> lock(m_Mutex);
            m_FailedTiers.insert(size);
        }
        ENG_CORE_WARN("[DynamicUIAtlas] IconLibrary {}px tier ({}x{}) exceeds dynamic atlas capacity. Using fallback texture.", size, w, h);
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_Mutex);
        m_IconTiers[size] = { w, h, alloc };
    }

    ENG_CORE_INFO("[DynamicUIAtlas] Successfully packed IconLibrary {}px tier ({}x{}) at ({}, {}) in dynamic atlas.",
        size, w, h, alloc.rect.x, alloc.rect.y);
    return true;
}

bool DynamicUIAtlas::IsIconTierPacked(int size) const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_IconTiers.find(size) != m_IconTiers.end();
}

bool DynamicUIAtlas::HasIconTierFailed(int size) const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_FailedTiers.find(size) != m_FailedTiers.end();
}

bool DynamicUIAtlas::HasAllocation(uint64_t key) const {
    if (key == 0) return false;
    std::lock_guard<std::mutex> lock(m_Mutex);
    return m_Allocations.find(key) != m_Allocations.end();
}

bool DynamicUIAtlas::GetAllocation(uint64_t key, AtlasAllocation& outAlloc) const {
    if (key == 0) return false;
    std::lock_guard<std::mutex> lock(m_Mutex);
    auto it = m_Allocations.find(key);
    if (it != m_Allocations.end()) {
        outAlloc = it->second;
        return true;
    }
    return false;
}

glm::vec4 DynamicUIAtlas::RemapThumbnailUV(uint64_t key, const glm::vec4& originalUV) const {
    if (key == 0) return originalUV;
    std::lock_guard<std::mutex> lock(m_Mutex);
    auto it = m_Allocations.find(key);
    if (it != m_Allocations.end()) {
        const glm::vec4& aUV = it->second.uvRect;
        return glm::vec4(
            aUV.x + originalUV.x * aUV.z,
            aUV.y + originalUV.y * aUV.w,
            originalUV.z * aUV.z,
            originalUV.w * aUV.w
        );
    }
    return originalUV;
}

glm::vec4 DynamicUIAtlas::RemapIconUV(int size, const glm::vec4& originalUV) const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    auto it = m_IconTiers.find(size);
    if (it != m_IconTiers.end()) {
        const glm::vec4& tUV = it->second.allocation.uvRect;
        return glm::vec4(
            tUV.x + originalUV.x * tUV.z,
            tUV.y + originalUV.y * tUV.w,
            originalUV.z * tUV.z,
            originalUV.w * tUV.w
        );
    }
    return originalUV;
}

void DynamicUIAtlas::FlushPendingUploads(nvrhi::ICommandList* cl) {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (!m_IsDirty || !cl || !m_AtlasTexture || m_AtlasPixels.empty()) {
        return;
    }

    cl->writeTexture(m_AtlasTexture.Get(), 0, 0, m_AtlasPixels.data(), static_cast<size_t>(m_Width) * 4);
    m_IsDirty = false;
}

uint32_t DynamicUIAtlas::GetAllocatedItemCount() const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    return static_cast<uint32_t>(m_Allocations.size());
}

float DynamicUIAtlas::GetOccupancyPercent() const {
    std::lock_guard<std::mutex> lock(m_Mutex);
    if (m_Width == 0 || m_Height == 0) return 0.0f;

    uint64_t usedArea = 0;
    for (const auto& [key, alloc] : m_Allocations) {
        usedArea += static_cast<uint64_t>(alloc.rect.w) * static_cast<uint64_t>(alloc.rect.h);
    }
    uint64_t totalArea = static_cast<uint64_t>(m_Width) * static_cast<uint64_t>(m_Height);
    return (static_cast<float>(usedArea) / static_cast<float>(totalArea)) * 100.0f;
}

} // namespace Engivix::UI
