#include "SAsyncImage.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "Engivix/Core/TaskScheduler.h"
#include "stb_image.h"
#include "Engivix/Core/VFS.h"
#include <filesystem>
#include <iostream>
#include <vector>
#include <chrono>

#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"

namespace Engivix::UI {

struct PendingGPUUpload {
    std::weak_ptr<std::atomic<bool>> weakAlive;
    std::shared_ptr<std::mutex> mutex;
    SAsyncImage* widget = nullptr;
    unsigned char* pixelData = nullptr;
    int width = 0;
    int height = 0;
    int channels = 0;
};

static std::vector<PendingGPUUpload> s_GPUUploadQueue;
static std::mutex s_GPUUploadMutex;
static uint64_t s_LastFrameTimeMs = 0;
static size_t s_UploadsThisFrame = 0;

static void EnqueueGPUUpload(std::weak_ptr<std::atomic<bool>> weakAlive, std::shared_ptr<std::mutex> mutex, SAsyncImage* widget, unsigned char* data, int width, int height, int channels) {
    std::lock_guard<std::mutex> lock(s_GPUUploadMutex);
    s_GPUUploadQueue.push_back({ weakAlive, mutex, widget, data, width, height, channels });
}

size_t SAsyncImage::GetPendingGPUUploadCount() {
    std::lock_guard<std::mutex> lock(s_GPUUploadMutex);
    return s_GPUUploadQueue.size();
}

void SAsyncImage::ClearPendingGPUUploads() {
    std::lock_guard<std::mutex> lock(s_GPUUploadMutex);
    for (auto& item : s_GPUUploadQueue) {
        if (item.pixelData) {
            stbi_image_free(item.pixelData);
            item.pixelData = nullptr;
        }
    }
    s_GPUUploadQueue.clear();
}

void SAsyncImage::ProcessPendingGPUUploads(size_t maxUploadsPerFrame) {
    auto nowMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();

    // Reset frame upload budget every ~10ms window
    if (nowMs - s_LastFrameTimeMs >= 10) {
        s_LastFrameTimeMs = nowMs;
        s_UploadsThisFrame = 0;
    }

    if (s_UploadsThisFrame >= maxUploadsPerFrame) {
        return;
    }

    size_t allowed = maxUploadsPerFrame - s_UploadsThisFrame;
    std::vector<PendingGPUUpload> itemsToUpload;
    {
        std::lock_guard<std::mutex> lock(s_GPUUploadMutex);
        if (s_GPUUploadQueue.empty()) return;

        size_t count = std::min(allowed, s_GPUUploadQueue.size());
        itemsToUpload.assign(s_GPUUploadQueue.begin(), s_GPUUploadQueue.begin() + count);
        s_GPUUploadQueue.erase(s_GPUUploadQueue.begin(), s_GPUUploadQueue.begin() + count);
    }

    s_UploadsThisFrame += itemsToUpload.size();

    for (auto& item : itemsToUpload) {
        auto alive = item.weakAlive.lock();
        if (!alive || !*alive) {
            if (item.pixelData) {
                stbi_image_free(item.pixelData);
                item.pixelData = nullptr;
            }
            continue;
        }

        std::shared_ptr<UITexture> uiTex;
        bool signalLoaded = false;
        std::function<void()> onLoadedCallback = nullptr;

        {
            std::lock_guard<std::mutex> lock(*item.mutex);
            if (!*alive || item.widget->m_cancelLoad) {
                if (item.pixelData) {
                    stbi_image_free(item.pixelData);
                    item.pixelData = nullptr;
                }
                continue;
            }

            if (item.pixelData) {
                // Progressive GPU upload: uses TextureStorage2D + TextureSubImage2D via UIBackend abstract factory
                uiTex = UIApplication::get().createTexture(item.width, item.height, item.pixelData);
                item.widget->m_ownedTexture = uiTex;

                void* handle = uiTex ? uiTex->TextureHandle : nullptr;
                if (handle && item.widget->m_image) {
                    item.widget->m_image->texture(handle);
                    // The dynamic atlas remaps UVs automatically during Slate batch building
                    item.widget->m_image->uvRect(glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
                    item.widget->m_image->tint(item.widget->m_tint);
                    item.widget->m_image->size(item.widget->m_size);
                }

                stbi_image_free(item.pixelData);
                item.pixelData = nullptr;

                item.widget->m_loadState = ELoadState::Loaded;
                signalLoaded = true;
                onLoadedCallback = item.widget->m_onLoaded;
            }
        }

        item.widget->updateVisibility();
        item.widget->invalidate(EInvalidateReason::Paint, false);

        if (signalLoaded && onLoadedCallback) {
            onLoadedCallback();
        }
    }
}
    
SAsyncImage::SAsyncImage() 
    : m_loadState(ELoadState::Idle)
    , m_cancelLoad(false)
    , m_isStateChanged(false) 
    , m_mutex(std::make_shared<std::mutex>())
    , m_alive(std::make_shared<std::atomic<bool>>(true))
{
    m_image = CreateRef<SImage>();
    m_image->allowNullTexture(true); 
    
    // SCompoundWidget must have a single child slot.
    // We use an Overlay to layer the image and the placeholder.
    auto overlay = CreateRef<SOverlay>();
    overlay->addSlot(m_image)
        .fill();
    
    setContent(overlay);
}

SAsyncImage& SAsyncImage::placeholder(Ref<SWidget> p) {
    if (m_placeholder == p) return *this;
    
    auto overlay = static_pointer_cast<SOverlay>(m_slot.widget);
    if (m_placeholder) {
        overlay->removeChild(m_placeholder);
    }

    m_placeholder = p;
    if (m_placeholder) {
        overlay->addSlot(m_placeholder).fill();
    }
    updateVisibility();
    return *this;
}

SAsyncImage& SAsyncImage::placeholderColor(const glm::vec4& color) {
    m_placeholderColor = color;
    m_usePlaceholderColor = true;
    updateVisibility();
    return *this;
}

SAsyncImage& SAsyncImage::size(const glm::vec2& s) {
    m_size = s;
    m_image->size(s);
    return *this;
}

SAsyncImage& SAsyncImage::tint(const glm::vec4& c) {
    m_tint = c;
    m_image->tint(c);
    return *this;
}

SAsyncImage& SAsyncImage::fadeDuration(float duration) {
    m_fadeDuration = duration;
    return *this;
}

SAsyncImage& SAsyncImage::url(const std::string& path) {
    if (m_path == path) return *this;
    
    m_path = path;
    loadAsync(path);
    return *this;
}

void SAsyncImage::invalidateCache() {
    {
        std::lock_guard<std::mutex> lock(*m_mutex);
        m_loadState = ELoadState::Idle;
        m_cancelLoad = true;
        m_isStateChanged = false;
    }
    if (m_image) {
        m_image->texture(nullptr);
    }
    m_ownedTexture = nullptr;
    updateVisibility();
    invalidate(EInvalidateReason::Paint, false);
}

void SAsyncImage::reload() {
    if (!m_path.empty()) {
        std::string p = m_path;
        invalidateCache();
        loadAsync(p);
    }
}

void SAsyncImage::InvalidateTexture(const std::string& path) {
    // Static hook: invalidates pending uploads matching path if needed
    (void)path;
}

void SAsyncImage::loadAsync(const std::string& path) {
    m_path = path;
    if (path.empty()) {
        invalidateCache();
        return;
    }

    {
        std::lock_guard<std::mutex> lock(*m_mutex);
        m_loadState = ELoadState::Loading;
        m_cancelLoad = false;
        m_isStateChanged = false;
    }

    std::weak_ptr<std::atomic<bool>> weakAlive = m_alive;
    std::shared_ptr<std::mutex> mutex = m_mutex;

    TaskScheduler::Get().Enqueue([this, path, weakAlive, mutex]() {
        auto alive = weakAlive.lock();
        if (!alive || !*alive) return;

        std::string resolvedPath = path;
        std::error_code ec;
        if (!std::filesystem::exists(resolvedPath, ec)) {
            std::string root = Engivix::VFS::GetActiveProjectRoot();
            if (!root.empty()) {
                auto p = std::filesystem::path(root) / path;
                if (std::filesystem::exists(p, ec)) {
                    resolvedPath = p.lexically_normal().string();
                }
            }
        }
        if (!std::filesystem::exists(resolvedPath, ec)) {
            std::string vfsPath = Engivix::VFS::Resolve(path);
            if (!vfsPath.empty() && std::filesystem::exists(vfsPath, ec)) {
                resolvedPath = vfsPath;
            }
        }

        int width = 0, height = 0, channels = 0;
        unsigned char* data = stbi_load(resolvedPath.c_str(), &width, &height, &channels, 4);

        alive = weakAlive.lock();
        if (!alive || !*alive) {
            if (data) stbi_image_free(data);
            return;
        }

        std::lock_guard<std::mutex> lock(*mutex);
        if (!*alive || m_cancelLoad) {
            if (data) stbi_image_free(data);
            return;
        }

        if (data) {
            EnqueueGPUUpload(weakAlive, mutex, this, data, width, height, channels);
        } else {
            m_loadState = ELoadState::Failed;
            m_isStateChanged = true;
        }
    });
    
    updateVisibility();
}

SAsyncImage& SAsyncImage::texture(unsigned int texId) {
    m_image->texture(texId);
    m_loadState = ELoadState::Loaded;
    updateVisibility();
    return *this;
}

SAsyncImage& SAsyncImage::texture(TextureHandle tex) {
    m_image->texture(tex);
    m_loadState = ELoadState::Loaded;
    updateVisibility();
    return *this;
}

SAsyncImage& SAsyncImage::cornerRadius(float radius) {
    SCompoundWidget::cornerRadius(radius);
    m_image->cornerRadius(radius);
    if (m_placeholder) m_placeholder->cornerRadius(radius);
    return *this;
}

SAsyncImage& SAsyncImage::cornerShape(CornerShape shape, float radius) {
    SCompoundWidget::cornerShape(shape, radius);
    m_image->cornerShape(shape, radius);
    if (m_placeholder) m_placeholder->cornerShape(shape, radius);
    return *this;
}

SAsyncImage& SAsyncImage::cornerSpec(const CornerSpec& spec) {
    SCompoundWidget::cornerSpec(spec);
    m_image->cornerSpec(spec);
    if (m_placeholder) m_placeholder->cornerSpec(spec);
    return *this;
}

SAsyncImage& SAsyncImage::rounded() {
    SCompoundWidget::rounded();
    m_image->rounded();
    if (m_placeholder) m_placeholder->rounded();
    return *this;
}

SAsyncImage& SAsyncImage::pill() {
    SCompoundWidget::pill();
    m_image->pill();
    if (m_placeholder) m_placeholder->pill();
    return *this;
}

SAsyncImage& SAsyncImage::scaleMode(SImage::EImageScaleMode mode) {
    m_image->scaleMode(mode);
    return *this;
}

SAsyncImage& SAsyncImage::onLoaded(std::function<void()> callback) {
    m_onLoaded = callback;
    return *this;
}

SAsyncImage& SAsyncImage::onFailed(std::function<void()> callback) {
    m_onFailed = callback;
    return *this;
}

glm::vec2 SAsyncImage::computeContentSize() const {
    return m_size;
}

void SAsyncImage::onTick(float deltaTime) {
    SCompoundWidget::onTick(deltaTime);
    
    // Frame budget: upload at most 1-2 queued GPU textures per frame to prevent hitching
    ProcessPendingGPUUploads(2);

    if (m_isStateChanged) {
        bool signalFailed = false;

        {
            std::lock_guard<std::mutex> lock(*m_mutex);
            if (m_loadState == ELoadState::Failed) {
                signalFailed = true;
                if (m_image) {
                    m_image->tint(glm::vec4(1.0f, 0.0f, 1.0f, 1.0f)); 
                }
            }
            m_isStateChanged = false;
        }
        
        updateVisibility();
        if (signalFailed && m_onFailed) m_onFailed();
    }
}

void SAsyncImage::onPaint(const PaintContext& context) const {
    SCompoundWidget::onPaint(context);
}

void SAsyncImage::onArrangeChildren(const Geometry& allottedGeometry) {
    m_geometry = allottedGeometry;
    m_geometry.lifecycle = WidgetLifecycle::LayoutValid;
    Geometry childGeom = allottedGeometry;
    if (m_image) m_image->arrangeChildren(childGeom);
    if (m_placeholder) m_placeholder->arrangeChildren(childGeom);
    if (m_slot.widget) m_slot.widget->arrangeChildren(childGeom);
}

void SAsyncImage::updateVisibility() {
    if (m_loadState == ELoadState::Loaded) {
        m_image->visibility(EVisibility::Visible);
        if (m_placeholder) m_placeholder->visibility(EVisibility::Collapsed);
    } else {
        m_image->visibility(EVisibility::Hidden);
        if (m_placeholder) m_placeholder->visibility(EVisibility::Visible);
    }
}

SAsyncImage::~SAsyncImage() {
    if (m_alive) {
        *m_alive = false;
    }
    if (m_mutex) {
        std::lock_guard<std::mutex> lock(*m_mutex);
        m_cancelLoad = true;
    }
}

} // namespace Engivix::UI



