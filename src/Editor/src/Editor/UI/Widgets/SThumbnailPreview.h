#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Widgets/Visual/SAsyncImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Renderer/Material.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/ContentBrowser/ContentBrowserCommon.h"

#include <filesystem>
#include <algorithm>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Engivix {

class ENG_EDITOR_CORE_API SThumbnailPreview : public Engivix::UI::SCompoundWidget {
public:
    SThumbnailPreview() {
        m_previewSize = 42;
        widthOverride(42.0f);
        heightOverride(42.0f);
        setCursor(Engivix::UI::ECursorType::Arrow);

        m_asyncImage = CreateRef<Engivix::UI::SAsyncImage>();
        m_asyncImage->size(glm::vec2((float)m_previewSize, (float)m_previewSize));
        m_asyncImage->fill();
        m_asyncImage->setCursor(Engivix::UI::ECursorType::Arrow);

        setContent(m_asyncImage);
        updateThumbnail();
    }

    SThumbnailPreview& previewSize(int size) {
        m_previewSize = size;
        widthOverride((float)size);
        heightOverride((float)size);
        if (m_asyncImage) {
            m_asyncImage->size(glm::vec2((float)size, (float)size));
        }
        updateThumbnail();
        invalidateLayout();
        return *this;
    }

    SThumbnailPreview& mesh(AssetHandle h) {
        m_handle = h;
        m_assetType = AssetType::Mesh;
        updateThumbnail();
        return *this;
    }

    SThumbnailPreview& material(AssetHandle h) {
        m_handle = h;
        m_assetType = AssetType::Material;
        updateThumbnail();
        return *this;
    }

    SThumbnailPreview& blueprint(AssetHandle h) {
        m_handle = h;
        m_assetType = AssetType::Blueprint;
        updateThumbnail();
        return *this;
    }
    SThumbnailPreview& setAsset(AssetHandle h, AssetType type) {
        m_handle = h;
        m_assetType = type;
        updateThumbnail();
        return *this;
    }

    SThumbnailPreview& asset(AssetHandle h, AssetType type) {
        return setAsset(h, type);
    }

    // Compatibility overload
    SThumbnailPreview& material(const MaterialData& m) {
        return *this;
    }

    SThumbnailPreview& animate(bool a) {
        return *this;
    }

    ~SThumbnailPreview() override {
        unregisterFromActivePreviews();
    }

    virtual glm::vec2 computeDesiredSize() const override {
        return {(float)m_previewSize, (float)m_previewSize};
    }

    virtual glm::vec2 computeContentSize() const override {
        return {(float)m_previewSize, (float)m_previewSize};
    }

    virtual bool needsTick() const override {
        return m_waitingForThumbnail;
    }

    virtual void onTick(float dt) override {
        Engivix::UI::SCompoundWidget::onTick(dt);

        if (!m_waitingForThumbnail) return;

        // Throttled fallback check: poll disk at most once every 500ms (0.5s) instead of every frame (16ms)
        m_pollTimer += dt;
        if (m_pollTimer < 0.5f) {
            return;
        }
        m_pollTimer = 0.0f;

        Engivix::AssetMetadata meta;
        std::string candidatePath;
        if (Engivix::AssetRegistry::GetAssetData(m_handle, meta) && !meta.ThumbnailPath.empty()) {
            candidatePath = meta.ThumbnailPath;
        }
        std::error_code ec;
        if (!candidatePath.empty() && std::filesystem::exists(candidatePath, ec)) {
            applyThumbnail(candidatePath);
        } else if (!m_cachedThumbnailPath.empty() && std::filesystem::exists(m_cachedThumbnailPath, ec)) {
            applyThumbnail(m_cachedThumbnailPath);
        }
    }

    void applyThumbnail(const std::string& thumbnailPath) {
        m_waitingForThumbnail = false;
        m_cachedThumbnailPath = thumbnailPath;
        if (m_asyncImage) {
            m_asyncImage->fill();
            m_asyncImage->invalidateCache();
            m_asyncImage->loadAsync(thumbnailPath);
        }
        invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        unregisterFromActivePreviews();
    }

    static void OnThumbnailReady(const std::string& assetPath, const std::string& thumbnailPath) {
        if (assetPath.empty() || thumbnailPath.empty()) return;
        std::string norm = Engivix::AssetRegistry::CanonicalizePath(assetPath);
        std::vector<SThumbnailPreview*> targets;
        {
            std::lock_guard<std::mutex> lock(s_ActivePreviewsMutex);
            for (auto it = s_ActivePreviewsByPath.begin(); it != s_ActivePreviewsByPath.end(); ++it) {
                if (it->first == norm || 
                    (it->first.length() > norm.length() && it->first.ends_with("/" + norm)) || 
                    (norm.length() > it->first.length() && norm.ends_with("/" + it->first))) {
                    for (auto* p : it->second) {
                        if (p) targets.push_back(p);
                    }
                }
            }
        }
        for (auto* p : targets) {
            p->applyThumbnail(thumbnailPath);
        }
    }

private:
    void registerToActivePreviews() {
        unregisterFromActivePreviews();
        std::lock_guard<std::mutex> lock(s_ActivePreviewsMutex);
        if (m_handle != 0) {
            s_ActivePreviewsByHandle[m_handle].push_back(this);
        }
        if (!m_requestedAssetPath.empty()) {
            std::string norm = Engivix::AssetRegistry::CanonicalizePath(m_requestedAssetPath);
            s_ActivePreviewsByPath[norm].push_back(this);
        }
    }

    void unregisterFromActivePreviews() {
        std::lock_guard<std::mutex> lock(s_ActivePreviewsMutex);
        if (m_handle != 0) {
            auto it = s_ActivePreviewsByHandle.find(m_handle);
            if (it != s_ActivePreviewsByHandle.end()) {
                auto& vec = it->second;
                vec.erase(std::remove(vec.begin(), vec.end(), this), vec.end());
                if (vec.empty()) s_ActivePreviewsByHandle.erase(it);
            }
        }
        if (!m_requestedAssetPath.empty()) {
            std::string norm = Engivix::AssetRegistry::CanonicalizePath(m_requestedAssetPath);
            auto it = s_ActivePreviewsByPath.find(norm);
            if (it != s_ActivePreviewsByPath.end()) {
                auto& vec = it->second;
                vec.erase(std::remove(vec.begin(), vec.end(), this), vec.end());
                if (vec.empty()) s_ActivePreviewsByPath.erase(it);
            }
        }
    }

    void updateThumbnail() {
        if (!m_asyncImage) return;

        unregisterFromActivePreviews();
        m_waitingForThumbnail = false;
        m_pollTimer = 0.5f;
        m_cachedThumbnailPath.clear();
        m_requestedAssetPath.clear();

        // Style matching UE5 ClassIcon conventions
        std::string iconName = "box-perspective";
        glm::vec4 activeColor = glm::vec4{0.0f, 0.8f, 0.85f, 0.9f}; // Cyan for Mesh
        glm::vec4 emptyColor = glm::vec4{0.45f, 0.5f, 0.55f, 0.5f}; // Muted Slate

        if (m_assetType == AssetType::Material) {
            iconName = "sphere";
            activeColor = glm::vec4{0.25f, 0.85f, 0.25f, 0.9f}; // Green for Material
        } else if (m_assetType == AssetType::Blueprint) {
            iconName = Engivix::UI::ContentBrowser::Icons::Blueprint;
            activeColor = glm::vec4{0.2f, 0.6f, 1.0f, 0.9f};     // Blue for Blueprint
        }

        if (m_handle == 0) {
            // Empty / None slot: display muted class icon
            m_asyncImage->placeholder(Engivix::UI::Icon(iconName).iconSize(std::max(16, m_previewSize / 2)).color(emptyColor).widget);
            m_asyncImage->url("");
            return;
        }

        // Active asset handle: display colored class icon placeholder
        m_asyncImage->placeholder(Engivix::UI::Icon(iconName).iconSize(std::max(16, m_previewSize / 2)).color(activeColor).widget);

        // Check if pre-rendered thumbnail exists (check metadata, resolved path, then canonical cache path)
        AssetMetadata metadata;
        std::error_code ec;
        std::string cachePath;
        const bool hasMeta = AssetRegistry::GetAssetData(m_handle, metadata);
        if (hasMeta && !metadata.ThumbnailPath.empty() && std::filesystem::exists(metadata.ThumbnailPath, ec)) {
            cachePath = metadata.ThumbnailPath;
        } else {
            std::string resolvedThumb = AssetRegistry::ResolveThumbnailPath(m_handle);
            if (!resolvedThumb.empty() && std::filesystem::exists(resolvedThumb, ec)) {
                cachePath = resolvedThumb;
            } else {
                cachePath = AssetRegistry::GetThumbnailCachePath(m_handle);
            }
        }

        if (!cachePath.empty() && std::filesystem::exists(cachePath, ec)) {
            m_cachedThumbnailPath = cachePath;
            m_asyncImage->fill();
            m_asyncImage->loadAsync(cachePath);
        } else {
            // Request asynchronous thumbnail generation
            std::string assetPath = AssetManager::GetPath(m_handle);
            if (assetPath.empty() && hasMeta && !metadata.FilePath.empty()) {
                assetPath = metadata.FilePath;
            }

            std::string physicalAssetPath = Engivix::VFS::Resolve(assetPath);
            std::error_code existsEc;
            if ((physicalAssetPath.empty() || !std::filesystem::exists(physicalAssetPath, existsEc)) && !assetPath.empty()) {
                if (std::filesystem::exists(assetPath, existsEc)) {
                    physicalAssetPath = assetPath;
                }
            }
            if (!physicalAssetPath.empty() && std::filesystem::exists(physicalAssetPath, existsEc)) {
                m_cachedThumbnailPath = cachePath;
                m_requestedAssetPath = assetPath;
                m_waitingForThumbnail = true;
                m_pollTimer = 0.0f;
                registerToActivePreviews();
                Engivix::UI::SContentBrowser::EnqueueThumbnailRequest(assetPath);
            }
        }
    }

private:
    AssetHandle m_handle = 0;
    AssetType m_assetType = AssetType::Mesh;
    int m_previewSize = 42;
    bool m_waitingForThumbnail = false;
    float m_pollTimer = 0.5f;
    std::string m_cachedThumbnailPath;
    std::string m_requestedAssetPath;
    Ref<Engivix::UI::SAsyncImage> m_asyncImage;

    static inline std::mutex s_ActivePreviewsMutex;
    static inline std::unordered_map<AssetHandle, std::vector<SThumbnailPreview*>> s_ActivePreviewsByHandle;
    static inline std::unordered_map<std::string, std::vector<SThumbnailPreview*>> s_ActivePreviewsByPath;
};

} // namespace Engivix
