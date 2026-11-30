#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Interfaces/IUIRenderer.h"
#include "SImage.h"
namespace Engivix::UI {
    struct UITexture;
}
#include <thread>
#include <atomic>
#include <mutex>
#include <functional>
#include <memory>

namespace Engivix::UI {

// ============================================================================
// SAsyncImage - Image widget with async loading and placeholder support
// ============================================================================
class ENG_UI_CORE_API SAsyncImage : public SCompoundWidget {
public:
    enum class ELoadState {
        Idle,
        Loading,
        Loaded,
        Failed
    };
    
    SAsyncImage();

    SAsyncImage& placeholder(Ref<SWidget> p);
    SAsyncImage& placeholderColor(const glm::vec4& color);
    
    SAsyncImage& size(const glm::vec2& s);
    SAsyncImage& size(float x, float y) { return size(glm::vec2(x, y)); }
    SAsyncImage& tint(const glm::vec4& c);
    SAsyncImage& tint(float r, float g, float b, float a = 1.0f) { return tint(glm::vec4(r, g, b, a)); }
    SAsyncImage& fadeDuration(float duration);
    SAsyncImage& url(const std::string& path);
    void loadAsync(const std::string& path);
    void reload();
    void invalidateCache();
    static void InvalidateTexture(const std::string& path);
    SAsyncImage& texture(unsigned int texId);
    SAsyncImage& texture(TextureHandle tex);

    virtual SAsyncImage& cornerRadius(float radius) override;
    virtual SAsyncImage& cornerShape(CornerShape shape, float radius) override;
    virtual SAsyncImage& cornerSpec(const CornerSpec& spec) override;

    virtual SAsyncImage& rounded() override;
    virtual SAsyncImage& pill() override;

    SAsyncImage& scaleMode(SImage::EImageScaleMode mode);
    SAsyncImage& fill() { return scaleMode(SImage::EImageScaleMode::Fill); }
    SAsyncImage& fit() { return scaleMode(SImage::EImageScaleMode::Fit); }
    SAsyncImage& stretch() { return scaleMode(SImage::EImageScaleMode::Stretch); }
    SAsyncImage& center() { return scaleMode(SImage::EImageScaleMode::Center); }
    SAsyncImage& tile() { return scaleMode(SImage::EImageScaleMode::Tile); }
    
    ELoadState getLoadState() const { return m_loadState; }
    bool isLoading() const { return m_loadState == ELoadState::Loading; }
    bool isLoaded() const { return m_loadState == ELoadState::Loaded; }
    
    SAsyncImage& onLoaded(std::function<void()> callback);
    SAsyncImage& onFailed(std::function<void()> callback);
    
    virtual glm::vec2 computeContentSize() const override;
    virtual void onTick(float deltaTime) override;
    virtual bool needsTick() const override { return true; } // Always tick to check async results
    virtual void onPaint(const PaintContext& context) const override;
    virtual void onArrangeChildren(const Geometry& allottedGeometry) override;
    
    // Progressive GPU Upload Queue (Budgeted: 1-2 textures per frame via TextureSubImage2D)
    static void ProcessPendingGPUUploads(size_t maxUploadsPerFrame = 2);
    static size_t GetPendingGPUUploadCount();
    static void ClearPendingGPUUploads();

    ~SAsyncImage();

public:
    void updateVisibility();

    Ref<SImage> m_image;
    Ref<SWidget> m_placeholder;
    
    // Moved to public for debugging access issues
    glm::vec4 m_placeholderColor = {0.2f, 0.2f, 0.2f, 1.0f};
    bool m_usePlaceholderColor = false;
    
    glm::vec2 m_size = {100.0f, 100.0f};
    glm::vec4 m_tint = {1.0f, 1.0f, 1.0f, 1.0f};
    
    std::string m_path;
    ELoadState m_loadState = ELoadState::Idle;
    float m_loadProgress = 0.0f;
    float m_fadeAlpha = 1.0f;
    float m_fadeDuration = 0.2f;
    
    // Owned texture for async result
    std::shared_ptr<UITexture> m_ownedTexture;

    // Async data
    struct RawData {
        unsigned char* data = nullptr;
        int width = 0;
        int height = 0;
        int channels = 0;
    } m_loadData;

    std::shared_ptr<std::thread> m_loadThread;
    bool m_cancelLoad = false;
    bool m_isStateChanged = false;
    std::shared_ptr<std::mutex> m_mutex;
    std::shared_ptr<std::atomic<bool>> m_alive;
    
    // Callbacks
    std::function<void()> m_onLoaded;
    std::function<void()> m_onFailed;
};

} // namespace Engivix::UI



