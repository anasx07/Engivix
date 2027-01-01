#include <limits>
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/ScriptableAsset.h"
#include <fstream>
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/BlueprintSerializer.h"
#include "Engivix/Core/TaskScheduler.h"
#include <stb_image.h>
#include <deque>
#include <exception>
#include <memory>
#include <system_error>
#include <unordered_set>
#include <cstring>

namespace Engivix {

    namespace {
        std::string ResolveLoadTarget(const std::string& virtualPath) {
            std::string resolved = VFS::Resolve(virtualPath);
            std::error_code ec;
            if (!resolved.empty() && std::filesystem::exists(resolved, ec)) {
                return resolved;
            }
            return virtualPath;
        }

        bool AssetExistsOnDiskOrVFS(const std::string& virtualPath, const std::string& resolvedPath) {
            std::error_code ec;
            if (!resolvedPath.empty() && std::filesystem::exists(resolvedPath, ec)) {
                return true;
            }
            return VFS::Exists(virtualPath);
        }

        stbi_uc* DecodeStbiImage(const std::string& virtualPath, const std::string& physicalPath, int& width, int& height, int& channels) {
            std::error_code ec;
            auto tryDecodeDDSBytes = [&](const std::vector<uint8_t>& fileBytes) -> stbi_uc* {
                DDSImageData dds;
                std::vector<uint8_t> rgba;
                uint32_t dw = 0, dh = 0;
                if (TextureCompression::ParseDDSFromMemory(fileBytes.data(), fileBytes.size(), dds) &&
                    TextureCompression::DecodeDDSToRGBA(dds, rgba, dw, dh) && !rgba.empty()) {
                    width = static_cast<int>(dw);
                    height = static_cast<int>(dh);
                    channels = 4;
                    stbi_uc* buf = static_cast<stbi_uc*>(std::malloc(rgba.size()));
                    if (buf) {
                        std::memcpy(buf, rgba.data(), rgba.size());
                        return buf;
                    }
                }
                return nullptr;
            };

            if (!physicalPath.empty() && std::filesystem::exists(physicalPath, ec)) {
                if (TextureCompression::IsDDSFile(physicalPath)) {
                    DDSImageData dds;
                    std::vector<uint8_t> rgba;
                    uint32_t dw = 0, dh = 0;
                    if (TextureCompression::LoadDDSAsRGBA(physicalPath, rgba, dw, dh) && !rgba.empty()) {
                        width = static_cast<int>(dw);
                        height = static_cast<int>(dh);
                        channels = 4;
                        stbi_uc* buf = static_cast<stbi_uc*>(std::malloc(rgba.size()));
                        if (buf) {
                            std::memcpy(buf, rgba.data(), rgba.size());
                            return buf;
                        }
                    }
                }
                return stbi_load(physicalPath.c_str(), &width, &height, &channels, 0);
            }
            std::vector<uint8_t> bytes = VFS::ReadFile(virtualPath);
            if (!bytes.empty()) {
                if (TextureCompression::IsDDSBytes(bytes.data(), bytes.size())) {
                    if (stbi_uc* ddsBuf = tryDecodeDDSBytes(bytes)) return ddsBuf;
                }
                if (bytes.size() > static_cast<size_t>((std::numeric_limits<int>::max)())) return nullptr;
                return stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, &channels, 0);
            }
            return nullptr;
        }

        // Heap-backed holders intentionally avoid C++ static destruction. GPU
        // placeholders stay alive until process exit so no final Ref release can
        // run after the renderer/device has been shut down.
        Ref<Texture2D>& Texture2DPlaceholder() {
            static auto* placeholder = new Ref<Texture2D>();
            return *placeholder;
        }

        Ref<TextureCube>& TextureCubePlaceholder() {
            static auto* placeholder = new Ref<TextureCube>();
            return *placeholder;
        }

        Ref<Texture3D>& Texture3DPlaceholder() {
            static auto* placeholder = new Ref<Texture3D>();
            return *placeholder;
        }

        Ref<Mesh>& MeshPlaceholder() {
            static auto* placeholder = new Ref<Mesh>();
            return *placeholder;
        }

        Ref<Mesh>& SpherePlaceholder() {
            static auto* placeholder = new Ref<Mesh>();
            return *placeholder;
        }

        Ref<Mesh>& CylinderPlaceholder() {
            static auto* placeholder = new Ref<Mesh>();
            return *placeholder;
        }

        Ref<Mesh>& TorusPlaceholder() {
            static auto* placeholder = new Ref<Mesh>();
            return *placeholder;
        }

        Ref<Mesh>& ConePlaceholder() {
            static auto* placeholder = new Ref<Mesh>();
            return *placeholder;
        }
    }

    static std::unordered_set<AssetHandle> s_LoadingAssets;
    static std::unordered_set<AssetHandle> s_RecentlyLoadedAssets;
    static std::unordered_map<AssetHandle, float> s_LoadingProgress;
    // Tracks what type was requested on a cache miss so LoadAsync dispatches correctly
    static std::unordered_map<AssetHandle, AssetType> s_RequestedTypes;
    static std::atomic<uint64_t> s_AssetRevision{ 1 };
    static std::mutex s_HandleRevisionMutex;
    static std::unordered_map<AssetHandle, uint64_t> s_HandleRevisions;
    static std::vector<AssetManager::FOnAssetReloaded> s_OnAssetReloadedCallbacks;

    // ────── Static members ──────

    std::unordered_map<AssetHandle, Ref<Asset>> AssetManager::s_Assets;
    std::unordered_map<AssetHandle, size_t> AssetManager::s_CachedAssetMemoryUsage;
    size_t AssetManager::s_TotalMemoryUsage = 0;
    std::unordered_map<AssetHandle, std::string> AssetManager::s_Registry;
    static std::unordered_map<std::string, AssetHandle> s_PathToHandle;
    std::unordered_map<AssetHandle, std::vector<std::string>> AssetManager::s_CubeRegistry;
    std::unordered_map<AssetHandle, uint32_t> AssetManager::s_3DRegistry;
    std::unordered_map<AssetHandle, std::filesystem::file_time_type> AssetManager::s_LastWriteTimes;
    std::unordered_map<AssetHandle, std::vector<AssetHandle>> AssetManager::s_Dependents;
    std::recursive_mutex AssetManager::s_Mutex;

    void AssetManager::CacheAsset(AssetHandle handle, Ref<Asset> asset) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);

        if (auto usageIt = s_CachedAssetMemoryUsage.find(handle); usageIt != s_CachedAssetMemoryUsage.end()) {
            s_TotalMemoryUsage -= std::min(s_TotalMemoryUsage, usageIt->second);
            s_CachedAssetMemoryUsage.erase(usageIt);
        }

        if (asset) {
            const size_t memoryUsage = asset->GetMemoryUsage();
            s_TotalMemoryUsage += memoryUsage;
            s_CachedAssetMemoryUsage[handle] = memoryUsage;
        }
        s_Assets[handle] = std::move(asset);
    }

    bool AssetManager::EraseCachedAsset(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto assetIt = s_Assets.find(handle);
        if (assetIt == s_Assets.end()) return false;

        if (auto usageIt = s_CachedAssetMemoryUsage.find(handle); usageIt != s_CachedAssetMemoryUsage.end()) {
            s_TotalMemoryUsage -= std::min(s_TotalMemoryUsage, usageIt->second);
            s_CachedAssetMemoryUsage.erase(usageIt);
        }
        s_Assets.erase(assetIt);
        return true;
    }

    // Resolves `handle` to a canonical registry path while maintaining strict lock order:
    // AssetManager::s_Mutex is released across AssetRegistry::GetAssetData so it never nests
    // inside AssetManager::s_Mutex. Note: if caller entered recursively with lock depth > 1,
    // AssetRegistry::s_Mutex still cannot call back into AssetManager::s_Mutex anyway.
    static std::string ResolveAndCachePathLocked(
        std::unique_lock<std::recursive_mutex>& lock,
        AssetHandle handle,
        std::unordered_map<AssetHandle, std::string>& registry) {
        if (handle == 0) return {};
        if (auto regIt = registry.find(handle); regIt != registry.end() && !regIt->second.empty()) {
            return regIt->second;
        }

        lock.unlock();
        AssetMetadata meta;
        const bool found = AssetRegistry::GetAssetData(handle, meta) && !meta.FilePath.empty();
        lock.lock();

        if (auto regIt = registry.find(handle); regIt != registry.end() && !regIt->second.empty()) {
            return regIt->second;
        }
        if (found) {
            std::string canonicalPath = AssetRegistry::CanonicalizePath(meta.FilePath);
            if (!canonicalPath.empty()) {
                registry[handle] = canonicalPath;
                s_PathToHandle[canonicalPath] = handle;
                return canonicalPath;
            }
        }
        return {};
    }

    std::recursive_mutex& AssetManager::GetMutex() {
        return s_Mutex;
    }

    Ref<MaterialAsset> AssetManager::FindMaterialByName(const std::string& name) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::string searchName = name;
        std::transform(searchName.begin(), searchName.end(), searchName.begin(), [](unsigned char c){ return std::tolower(c); });
        std::replace(searchName.begin(), searchName.end(), '\\', '/');

        for (const auto& [handle, filepath] : s_Registry) {
            std::string pathLower = filepath;
            std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), [](unsigned char c){ return std::tolower(c); });
            std::replace(pathLower.begin(), pathLower.end(), '\\', '/');

            if (pathLower.find(searchName) != std::string::npos) {
                return GetMaterial(handle);
            }
        }
        return nullptr;
    }

    std::unordered_set<AssetHandle> AssetManager::s_LockedAssets;
    // Negative cache for handles whose synchronous disk load failed; prevents per-frame I/O + log storms.
    // Cleared on ReloadAsset(), RemoveAsset(), and Clear().
    static std::unordered_set<AssetHandle> s_FailedAssets;
    std::vector<AssetManager::FOnAssetReleased> AssetManager::s_OnAssetReleasedCallbacks;

    std::list<AssetHandle> AssetManager::s_LruList;
    std::unordered_map<AssetHandle, std::list<AssetHandle>::iterator> AssetManager::s_LruMap;
    size_t AssetManager::s_MemoryBudget = 512ULL * 1024ULL * 1024ULL; // 512 MB default budget
    size_t AssetManager::s_CacheCapacity = std::numeric_limits<size_t>::max();
    static float s_HotReloadAccumulator = 0.0f;

    // ────── Async Load Queue (Thread-Safe Vector) ──────

    static std::deque<AssetHandle> s_Queue;
    static std::atomic<bool> s_IsProcessingQueue{ false };
    static TaskCounter s_AssetWorkerTasks{ 0 };

    struct AssetManagerLifecycle {
        ~AssetManagerLifecycle() {
            AssetManager::Shutdown();
        }
    };
    static AssetManagerLifecycle s_Lifecycle;

    static void PushRequest(AssetHandle h) {
        std::lock_guard<std::recursive_mutex> lock(AssetManager::GetMutex());
        s_Queue.push_back(h);
    }

    static bool PopRequest(AssetHandle& outHandle) {
        std::lock_guard<std::recursive_mutex> lock(AssetManager::GetMutex());
        if (s_Queue.empty()) return false;
        outHandle = s_Queue.front();
        s_Queue.pop_front();
        return true;
    }

    // ────── Per-type loading dispatch ──────

    Ref<Asset> AssetManager::LoadTypedAsset(AssetHandle handle, AssetType type) {
        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // Cache hit
        auto cacheIt = s_Assets.find(handle);
        if (cacheIt != s_Assets.end()) {
            RecordAccess(handle);
            return cacheIt->second;
        }
        // Negative cache hit (avoid retrying missing/corrupt files every frame)
        if (s_FailedAssets.contains(handle)) {
            return nullptr;
        }

        // Check registry (unlocks s_Mutex around AssetRegistry fallback)
        std::string virtualPath = ResolveAndCachePathLocked(lock, handle, s_Registry);
        if (auto postLookupIt = s_Assets.find(handle); postLookupIt != s_Assets.end()) {
            RecordAccess(handle);
            return postLookupIt->second;
        }
        if (virtualPath.empty()) {
            // Try cube registry
            auto cubeIt = s_CubeRegistry.find(handle);
            if (cubeIt == s_CubeRegistry.end()) return nullptr;

            // TextureCube
            std::vector<std::string> resolvedPaths;
            for (const auto& path : cubeIt->second)
                resolvedPaths.push_back(ResolveLoadTarget(path));

            auto texture = CreateRef<TextureCube>(resolvedPaths);
            texture->Handle = handle;
            CacheAsset(handle, texture);
            s_AssetRevision++;
            RecordAccess(handle);

            std::error_code ec;
            if (!resolvedPaths.empty() && std::filesystem::exists(resolvedPaths[0], ec))
                s_LastWriteTimes[handle] = std::filesystem::last_write_time(resolvedPaths[0], ec);

            ENG_CORE_INFO("AssetManager: Loaded TextureCube");
            return texture;
        }

        std::string physicalPath = ResolveLoadTarget(virtualPath);
        std::error_code ec;

        Ref<Asset> asset;
        switch (type) {
            case AssetType::Texture2D: {
                auto tex = CreateRef<Texture2D>(physicalPath);
                asset = tex;
                break;
            }
            case AssetType::Texture3D: {
                auto depthIt = s_3DRegistry.find(handle);
                if (depthIt == s_3DRegistry.end() || depthIt->second == 0) return nullptr;

                int stripWidth = 0;
                int stripHeight = 0;
                int channels = 0;
                using StbiBuffer = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
                StbiBuffer strip(DecodeStbiImage(virtualPath, physicalPath, stripWidth, stripHeight, channels), &stbi_image_free);
                if (!strip || (channels != 3 && channels != 4) || stripWidth % static_cast<int>(depthIt->second) != 0) {
                    ENG_CORE_ERROR("AssetManager: Texture3D load failed: {}", physicalPath);
                    return nullptr;
                }

                const uint32_t depth = depthIt->second;
                const uint32_t sliceWidth = static_cast<uint32_t>(stripWidth) / depth;
                const uint32_t sliceHeight = static_cast<uint32_t>(stripHeight);
                const uint32_t channelCount = static_cast<uint32_t>(channels);
                std::vector<uint8_t> packed(static_cast<size_t>(sliceWidth) * sliceHeight * depth * channelCount);
                for (uint32_t z = 0; z < depth; ++z) {
                    for (uint32_t row = 0; row < sliceHeight; ++row) {
                        const stbi_uc* src = strip.get() + (static_cast<size_t>(row) * stripWidth + z * sliceWidth) * channelCount;
                        uint8_t* dst = packed.data() + (static_cast<size_t>(z) * sliceHeight + row) * sliceWidth * channelCount;
                        std::memcpy(dst, src, static_cast<size_t>(sliceWidth) * channelCount);
                    }
                }
                asset = CreateRef<Texture3D>(sliceWidth, sliceHeight, depth, packed.data(), channelCount);
                break;
            }
            case AssetType::Mesh: {
                auto mesh = CreateRef<Mesh>(physicalPath);
                asset = mesh;
                break;
            }
            case AssetType::Shader: {
                auto shader = CreateRef<Shader>(physicalPath);
                asset = shader;
                break;
            }
            case AssetType::Material: {
                auto mat = CreateRef<MaterialAsset>();
                mat->Handle = handle;
                if (!MaterialSerializer::Deserialize(physicalPath, mat)) {
                    s_FailedAssets.insert(handle);
                    return nullptr;
                }
                asset = mat;
                break;
            }
            case AssetType::Blueprint: {
                auto bp = CreateRef<BlueprintAsset>();
                bp->Handle = handle;
                if (!BlueprintSerializer::Deserialize(physicalPath, bp)) {
                    s_FailedAssets.insert(handle);
                    return nullptr;
                }
                asset = bp;
                break;
            }
            case AssetType::Scriptable: {
                auto sa = CreateRef<ScriptableAsset>();
                sa->Handle = handle;

                std::ifstream stream(physicalPath);
                try {
                    if (stream.is_open()) {
                        nlohmann::json data;
                        stream >> data;
                        sa->SetData(std::move(data));
                    } else if (VFS::Exists(virtualPath)) {
                        auto bytes = VFS::ReadFile(virtualPath);
                        if (!bytes.empty()) {
                            nlohmann::json data = nlohmann::json::parse(bytes.begin(), bytes.end());
                            sa->SetData(std::move(data));
                        } else {
                            s_FailedAssets.insert(handle);
                            return nullptr;
                        }
                    } else {
                        ENG_CORE_ERROR("AssetManager: Failed to open ScriptableAsset file {}", physicalPath);
                        s_FailedAssets.insert(handle);
                        return nullptr;
                    }
                } catch (const nlohmann::json::exception& e) {
                    ENG_CORE_ERROR("AssetManager: Failed to parse ScriptableAsset '{}': {}", physicalPath, e.what());
                    s_FailedAssets.insert(handle);
                    return nullptr;
                }
                asset = sa;
                break;
            }
            default:
                return nullptr;
        }

        if (!asset) return nullptr;

        s_FailedAssets.erase(handle);
        asset->Handle = handle;
        CacheAsset(handle, asset);
        s_AssetRevision++;
        RecordAccess(handle);

        if (std::filesystem::exists(physicalPath, ec))
            s_LastWriteTimes[handle] = std::filesystem::last_write_time(physicalPath, ec);

        ENG_CORE_INFO("AssetManager: Loaded {} -> {}", (int)type, virtualPath);
        return asset;
    }

    void AssetManager::SetCacheCapacity(size_t capacity) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_CacheCapacity = capacity;
    }

    size_t AssetManager::GetCacheCapacity() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_CacheCapacity;
    }

    void AssetManager::SetMemoryBudget(size_t bytes) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_MemoryBudget = bytes;
    }

    size_t AssetManager::GetMemoryBudget() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_MemoryBudget;
    }

    void AssetManager::SetMemoryBudgetMB(size_t megabytes) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_MemoryBudget = megabytes * 1024ULL * 1024ULL;
    }

    size_t AssetManager::GetMemoryBudgetMB() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return (s_MemoryBudget + 1024 * 1024 - 1) / (1024 * 1024);
    }

    size_t AssetManager::GetTotalMemoryUsage() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_TotalMemoryUsage;
    }

    size_t AssetManager::GetTotalMemoryUsageMB() {
        return (GetTotalMemoryUsage() + 1024 * 1024 - 1) / (1024 * 1024);
    }

    size_t AssetManager::GetLoadedAssetCount() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_Assets.size();
    }

    void AssetManager::ForEachLoadedAsset(const std::function<void(AssetHandle, const Ref<Asset>&)>& callback) {
        if (!callback) return;
        std::vector<std::pair<AssetHandle, Ref<Asset>>> snapshot;
        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);
            snapshot.reserve(s_Assets.size());
            for (const auto& [handle, asset] : s_Assets) {
                if (asset) snapshot.emplace_back(handle, asset);
            }
        }
        for (const auto& [handle, asset] : snapshot) {
            callback(handle, asset);
        }
    }

    size_t AssetManager::CollectUnusedAssets() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        size_t evictedCount = 0;

        std::vector<AssetHandle> toEvict;
        for (auto rit = s_LruList.rbegin(); rit != s_LruList.rend(); ++rit) {
            AssetHandle handle = *rit;
            if (s_LockedAssets.find(handle) != s_LockedAssets.end()) {
                continue; // Do not evict locked assets
            }

            auto assetIt = s_Assets.find(handle);
            if (assetIt != s_Assets.end()) {
                // If RefCount is <= 1, only s_Assets holds a pointer to this asset!
                if (assetIt->second && assetIt->second->GetRefCount() <= 1) {
                    toEvict.push_back(handle);
                }
            }
        }

        for (AssetHandle handle : toEvict) {
            auto assetIt = s_Assets.find(handle);
            if (assetIt != s_Assets.end() && assetIt->second && assetIt->second->GetRefCount() <= 1) {
                for (const auto& cb : s_OnAssetReleasedCallbacks) {
                    if (cb) cb(handle);
                }

                EraseCachedAsset(handle);
                s_LastWriteTimes.erase(handle);

                auto mapIt = s_LruMap.find(handle);
                if (mapIt != s_LruMap.end()) {
                    s_LruList.erase(mapIt->second);
                    s_LruMap.erase(mapIt);
                }

                evictedCount++;
            }
        }

        if (evictedCount > 0) {
            ENG_CORE_INFO("AssetManager: Garbage Collector evicted {} unreferenced assets from memory cache.", evictedCount);
        }
        return evictedCount;
    }

    void AssetManager::RemoveAsset(AssetHandle handle) {
        if (handle == 0) return;
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto assetIt = s_Assets.find(handle);
        if (assetIt != s_Assets.end()) {
            for (const auto& cb : s_OnAssetReleasedCallbacks) {
                if (cb) cb(handle);
            }
            EraseCachedAsset(handle);
        }
        if (auto regItOld = s_Registry.find(handle); regItOld != s_Registry.end()) {
            s_PathToHandle.erase(regItOld->second);
        }
        s_Registry.erase(handle);
        s_LastWriteTimes.erase(handle);
        s_LockedAssets.erase(handle);
        s_FailedAssets.erase(handle);
        auto mapIt = s_LruMap.find(handle);
        if (mapIt != s_LruMap.end()) {
            s_LruList.erase(mapIt->second);
            s_LruMap.erase(mapIt);
        }
    }

    void AssetManager::RecordAccess(AssetHandle handle) {
        if (handle == 0) return;
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto it = s_LruMap.find(handle);
        if (it != s_LruMap.end()) {
            s_LruList.erase(it->second);
        }
        s_LruList.push_front(handle);
        s_LruMap[handle] = s_LruList.begin();

        // Enforce memory budget threshold (and optional count capacity) via ref-count aware LRU eviction
        while ((s_TotalMemoryUsage > s_MemoryBudget ||
               (s_CacheCapacity != std::numeric_limits<size_t>::max() && s_Assets.size() > s_CacheCapacity)) && 
               !s_LruList.empty()) {
            bool evictedAny = false;
            for (auto rit = s_LruList.rbegin(); rit != s_LruList.rend(); ++rit) {
                AssetHandle lruHandle = *rit;

                if (s_LockedAssets.find(lruHandle) != s_LockedAssets.end()) {
                    continue; // Skip locked assets
                }

                auto assetIt = s_Assets.find(lruHandle);
                if (assetIt != s_Assets.end()) {
                    if (assetIt->second && assetIt->second->GetRefCount() > 1) {
                        // Asset is actively referenced by scene/components, do not evict
                        continue;
                    }

                    size_t freedBytes = assetIt->second ? assetIt->second->GetMemoryUsage() : 0;
                    ENG_CORE_INFO("AssetManager: LRU Evicting unreferenced asset {} (freed {} bytes)", (uint64_t)lruHandle, freedBytes);

                    for (const auto& cb : s_OnAssetReleasedCallbacks) {
                        if (cb) cb(lruHandle);
                    }

                    EraseCachedAsset(lruHandle);
                    s_LastWriteTimes.erase(lruHandle);
                }

                auto mapIt = s_LruMap.find(lruHandle);
                if (mapIt != s_LruMap.end()) {
                    s_LruList.erase(mapIt->second);
                    s_LruMap.erase(mapIt);
                }

                evictedAny = true;
                break; // Restart scan safely after list/map modification
            }

            if (!evictedAny) {
                break; // All remaining loaded assets are in active use or locked
            }
        }
    }

    void AssetManager::AddAssetToCache(AssetHandle handle, Ref<Asset> asset) {
        if (handle == 0 || !asset) return;

        std::lock_guard<std::recursive_mutex> lock(s_Mutex);

        // Stamp the asset's own Handle field for consistency with cache-stamp
        // invalidation logic (e.g. MeshRendererComponent::CachedMeshHandle).
        asset->Handle = handle;

        // Insert into the loaded-assets map — immediately visible to GetMesh / GetMaterial.
        CacheAsset(handle, std::move(asset));
        s_AssetRevision++;

        // Cancel any in-flight async load for this handle: if one was already
        // dispatched it would overwrite this injected asset when it completes.
        s_LoadingAssets.erase(handle);
        s_LoadingProgress.erase(handle);

        // Update the LRU list so the freshly injected asset is treated as MRU
        // and is not immediately eligible for eviction.
        RecordAccess(handle);
    }

    bool AssetManager::IsAssetLoaded(AssetHandle handle) {
        if (handle == 0) return false;
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_Assets.find(handle) != s_Assets.end();
    }


    // ────── Registration ──────

    AssetHandle AssetManager::ImportAsset(const std::string& path) {
        std::string canonicalPath = AssetRegistry::CanonicalizePath(path);
        std::unique_lock<std::recursive_mutex> lock(s_Mutex);
        if (auto it = s_PathToHandle.find(canonicalPath); it != s_PathToHandle.end()) {
            return it->second;
        }
        // Fallback linear check in case s_Registry was populated directly
        for (const auto& [handle, filepath] : s_Registry) {
            if (filepath == canonicalPath) {
                s_PathToHandle[canonicalPath] = handle;
                return handle;
            }
        }
        lock.unlock();

        // Perform AssetRegistry lookup & disk .meta I/O outside AssetManager::s_Mutex
        // to avoid holding s_Mutex across I/O or inverting lock order with AssetRegistry::s_Mutex.
        AssetMetadata meta;
        bool resolved = false;
        if (AssetRegistry::GetAssetData(canonicalPath, meta) && meta.Handle != 0) {
            resolved = true;
        } else if (AssetRegistry::ReadMetadataFromFile(canonicalPath, meta) && meta.Handle != 0) {
            AssetRegistry::RegisterAsset(meta);
            resolved = true;
        } else {
            meta.Handle = AssetHandle();
            meta.FilePath = canonicalPath;
            meta.Name = std::filesystem::path(canonicalPath).stem().string();
            meta.Type = AssetRegistry::DetermineAssetType(canonicalPath);
            AssetRegistry::RegisterAsset(meta);
            AssetRegistry::WriteMetadataToFile(canonicalPath, meta);
            resolved = true;
        }

        lock.lock();
        if (auto it = s_PathToHandle.find(canonicalPath); it != s_PathToHandle.end()) {
            return it->second;
        }
        if (resolved && meta.Handle != 0) {
            s_Registry[meta.Handle] = canonicalPath;
            s_PathToHandle[canonicalPath] = meta.Handle;
            return meta.Handle;
        }
        return 0;
    }

    void AssetManager::ImportAsset(AssetHandle handle, const std::string& path) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::string canonicalPath = AssetRegistry::CanonicalizePath(path);
        s_Registry[handle] = canonicalPath;
        if (!canonicalPath.empty()) {
            s_PathToHandle[canonicalPath] = handle;
        }
    }

    AssetHandle AssetManager::ImportTextureCube(const std::vector<std::string>& paths) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        for (const auto& [handle, cubePaths] : s_CubeRegistry) {
            if (cubePaths == paths) return handle;
        }
        AssetHandle handle;
        s_CubeRegistry[handle] = paths;
        return handle;
    }

    void AssetManager::ImportTextureCube(AssetHandle handle, const std::vector<std::string>& paths) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_CubeRegistry[handle] = paths;
    }

    // ────── Typed accessors (delegate to GetAsset<T>) ──────

    Ref<Texture2D> AssetManager::GetTexture2D(AssetHandle h) {
        if (h == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // 1. Check cache
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<Texture2D>(it->second);
        }

        // 2. Resolve registry path, including metadata-only assets.
        std::string assetPath = ResolveAndCachePathLocked(lock, h, s_Registry);
        if (auto postLookupIt = s_Assets.find(h); postLookupIt != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<Texture2D>(postLookupIt->second);
        }
        if (assetPath.empty()) return nullptr;

        // Fallback to synchronous load if TaskScheduler is not running
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            return GetAsset<AssetType::Texture2D>(h);
        }

        // 3. Dispatch async load if not already loading
        if (s_LoadingAssets.find(h) == s_LoadingAssets.end()) {
            s_LoadingAssets.insert(h);
            s_LoadingProgress[h] = 0.05f;
            s_RequestedTypes[h] = AssetType::Texture2D;
            LoadAsync(h);
        }

        // 4. Return shared placeholder
        auto& placeholder = Texture2DPlaceholder();
        if (!placeholder) {
            uint8_t grayData[16 * 16 * 4];
            std::fill_n(grayData, 16 * 16 * 4, 128);
            placeholder = CreateRef<Texture2D>(16, 16, grayData, 4);
        }
        return placeholder;
    }

    Ref<TextureCube> AssetManager::GetTextureCube(AssetHandle h) {
        if (h == 0) return nullptr;

        std::lock_guard<std::recursive_mutex> lock(s_Mutex);

        // 1. Cache hit
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<TextureCube>(it->second);
        }

        // 2. Must be in cube registry
        auto cubeIt = s_CubeRegistry.find(h);
        if (cubeIt == s_CubeRegistry.end()) {
            // Fall through to synchronous load for backward compat (non-streaming path)
            return GetAsset<AssetType::TextureCube>(h);
        }

        // Fallback to synchronous load if TaskScheduler is not running
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            return GetAsset<AssetType::TextureCube>(h);
        }

        // 3. Dispatch async load if not already in flight
        if (s_LoadingAssets.find(h) == s_LoadingAssets.end()) {
            s_LoadingAssets.insert(h);
            s_LoadingProgress[h] = 0.05f;
            s_RequestedTypes[h] = AssetType::TextureCube;
            LoadAsync(h);
        }

        // 4. Return gray placeholder cube (1x1 per face)
        auto& placeholder = TextureCubePlaceholder();
        if (!placeholder) {
            static uint8_t gray[4] = {128, 128, 128, 255};
            std::vector<void*> faces(6, gray);
            placeholder = CreateRef<TextureCube>(1u, faces, 4u);
        }
        return placeholder;
    }

    Ref<Texture3D> AssetManager::GetTexture3D(AssetHandle h) {
        if (h == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // 1. Cache hit
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<Texture3D>(it->second);
        }

        // 2. Resolve registry path, including metadata-only assets.
        std::string assetPath = ResolveAndCachePathLocked(lock, h, s_Registry);
        if (auto postLookupIt = s_Assets.find(h); postLookupIt != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<Texture3D>(postLookupIt->second);
        }
        if (assetPath.empty() || s_3DRegistry.find(h) == s_3DRegistry.end()) return nullptr;

        // Fallback to synchronous load if TaskScheduler is not running
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            return GetAsset<AssetType::Texture3D>(h);
        }

        // 3. Dispatch async load if not already in flight
        if (s_LoadingAssets.find(h) == s_LoadingAssets.end()) {
            s_LoadingAssets.insert(h);
            s_LoadingProgress[h] = 0.05f;
            s_RequestedTypes[h] = AssetType::Texture3D;
            LoadAsync(h);
        }

        // 4. Return 1x1x1 gray placeholder
        auto& placeholder = Texture3DPlaceholder();
        if (!placeholder) {
            uint8_t gray[4] = {128, 128, 128, 255};
            placeholder = CreateRef<Texture3D>(1u, 1u, 1u, gray, 4u);
        }
        return placeholder;
    }

    Ref<Mesh> AssetManager::GetMesh(AssetHandle h) {
        if (h == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // 1. Check cache
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<Mesh>(it->second);
        }

        // 2. Check registry (unlocks s_Mutex around AssetRegistry fallback)
        std::string assetPath = ResolveAndCachePathLocked(lock, h, s_Registry);
        if (auto postLookupIt = s_Assets.find(h); postLookupIt != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<Mesh>(postLookupIt->second);
        }
        if (assetPath.empty()) return nullptr;

        // Fallback to synchronous load if TaskScheduler is not running
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            return GetAsset<AssetType::Mesh>(h);
        }

        // 3. Dispatch async load if not already loading
        if (s_LoadingAssets.find(h) == s_LoadingAssets.end()) {
            s_LoadingAssets.insert(h);
            s_LoadingProgress[h] = 0.05f;
            s_RequestedTypes[h] = AssetType::Mesh;
            LoadAsync(h);
        }

        // 4. Return matching procedural primitive or shared cube placeholder
        std::string pathLower = assetPath;
        std::transform(pathLower.begin(), pathLower.end(), pathLower.begin(), ::tolower);
        if (pathLower.find("sphere") != std::string::npos) {
            auto& placeholder = SpherePlaceholder();
            if (!placeholder) placeholder = Mesh::CreateSphere();
            return placeholder;
        } else if (pathLower.find("cylinder") != std::string::npos || pathLower.find("capsule") != std::string::npos) {
            auto& placeholder = CylinderPlaceholder();
            if (!placeholder) placeholder = Mesh::CreateCylinder();
            return placeholder;
        } else if (pathLower.find("torus") != std::string::npos) {
            auto& placeholder = TorusPlaceholder();
            if (!placeholder) placeholder = Mesh::CreateTorus();
            return placeholder;
        } else if (pathLower.find("cone") != std::string::npos) {
            auto& placeholder = ConePlaceholder();
            if (!placeholder) placeholder = Mesh::CreateCone();
            return placeholder;
        }

        auto& placeholder = MeshPlaceholder();
        if (!placeholder) placeholder = Mesh::CreateCube();
        return placeholder;
    }

    Ref<Shader>        AssetManager::GetShader(AssetHandle h)       { return GetAsset<AssetType::Shader>(h); }

    Ref<MaterialAsset> AssetManager::GetMaterial(AssetHandle h) {
        if (h == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // 1. Check cache
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<MaterialAsset>(it->second);
        }

        // 2. Check registry (unlocks s_Mutex around AssetRegistry fallback)
        std::string assetPath = ResolveAndCachePathLocked(lock, h, s_Registry);
        if (auto postLookupIt = s_Assets.find(h); postLookupIt != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<MaterialAsset>(postLookupIt->second);
        }
        if (assetPath.empty()) return nullptr;

        // Load material synchronously: .exmat files are small JSON definitions (~5KB)
        // that parse in < 0.5ms. Loading synchronously avoids async race conditions
        // and placeholder fallback textures in the viewport.
        return GetAsset<AssetType::Material>(h);
    }

    Ref<BlueprintAsset> AssetManager::GetBlueprint(AssetHandle h) {
        if (h == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // 1. Check cache
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<BlueprintAsset>(it->second);
        }

        // 2. Check registry (unlocks s_Mutex around AssetRegistry fallback)
        std::string assetPath = ResolveAndCachePathLocked(lock, h, s_Registry);
        if (auto postLookupIt = s_Assets.find(h); postLookupIt != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<BlueprintAsset>(postLookupIt->second);
        }
        if (assetPath.empty()) return nullptr;

        // Fallback to synchronous load if TaskScheduler is not running
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            return GetAsset<AssetType::Blueprint>(h);
        }

        // 3. Dispatch async load if not already loading
        if (s_LoadingAssets.find(h) == s_LoadingAssets.end()) {
            s_LoadingAssets.insert(h);
            s_LoadingProgress[h] = 0.05f;
            s_RequestedTypes[h] = AssetType::Blueprint;
            LoadAsync(h);
        }

        // 4. Return shared placeholder
        static Ref<BlueprintAsset> s_PlaceholderBlueprint;
        if (!s_PlaceholderBlueprint) {
            s_PlaceholderBlueprint = CreateRef<BlueprintAsset>();
        }
        return s_PlaceholderBlueprint;
    }

    Ref<ScriptableAsset> AssetManager::GetScriptable(AssetHandle h) {
        if (h == 0) return nullptr;

        std::unique_lock<std::recursive_mutex> lock(s_Mutex);

        // 1. Check cache
        auto it = s_Assets.find(h);
        if (it != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<ScriptableAsset>(it->second);
        }

        // 2. Resolve registry path, including metadata-only assets.
        std::string assetPath = ResolveAndCachePathLocked(lock, h, s_Registry);
        if (auto postLookupIt = s_Assets.find(h); postLookupIt != s_Assets.end()) {
            RecordAccess(h);
            return dynamic_pointer_cast<ScriptableAsset>(postLookupIt->second);
        }
        if (assetPath.empty()) return nullptr;

        // Fallback to synchronous load if TaskScheduler is not running
        if (TaskScheduler::Get().GetActiveWorkerCount() == 0) {
            return GetAsset<AssetType::Scriptable>(h);
        }

        // 3. Dispatch async load if not already loading
        if (s_LoadingAssets.find(h) == s_LoadingAssets.end()) {
            s_LoadingAssets.insert(h);
            s_LoadingProgress[h] = 0.05f;
            s_RequestedTypes[h] = AssetType::Scriptable;
            LoadAsync(h);
        }

        // 4. Return shared placeholder
        static Ref<ScriptableAsset> s_PlaceholderScriptable;
        if (!s_PlaceholderScriptable) {
            s_PlaceholderScriptable = CreateRef<ScriptableAsset>();
        }
        return s_PlaceholderScriptable;
    }

    // ────── Dependency Tracking ──────

    void AssetManager::AddDependency(AssetHandle dependent, AssetHandle dependency) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto& deps = s_Dependents[dependency];
        if (std::find(deps.begin(), deps.end(), dependent) == deps.end()) {
            deps.push_back(dependent);
        }
    }

    void AssetManager::ClearDependencies(AssetHandle dependent) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        for (auto& [dep, ptr] : s_Dependents) {
            auto& deps = ptr;
            deps.erase(std::remove(deps.begin(), deps.end(), dependent), deps.end());
        }
    }

    std::vector<AssetHandle> AssetManager::GetDependents(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto it = s_Dependents.find(handle);
        return it != s_Dependents.end() ? it->second : std::vector<AssetHandle>{};
    }

    std::vector<AssetHandle> AssetManager::GetDependencies(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::vector<AssetHandle> dependencies;
        for (const auto& [dependency, dependents] : s_Dependents) {
            if (std::find(dependents.begin(), dependents.end(), handle) != dependents.end()) {
                dependencies.push_back(dependency);
            }
        }
        return dependencies;
    }

    void AssetManager::LockAsset(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_LockedAssets.insert(handle);
    }

    void AssetManager::UnlockAsset(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_LockedAssets.erase(handle);
        s_FailedAssets.erase(handle);
    }

    bool AssetManager::IsAssetLocked(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_LockedAssets.find(handle) != s_LockedAssets.end();
    }

    void AssetManager::RegisterOnAssetReleased(FOnAssetReleased callback) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_OnAssetReleasedCallbacks.push_back(std::move(callback));
    }

    // ────── Async Loading ──────

    void AssetManager::LoadAsync(AssetHandle handle) {
        PushRequest(handle);

        // Only start one processing task at a time
        if (s_IsProcessingQueue.exchange(true)) return;

        TaskScheduler::Get().Dispatch([]() {
            while (true) {
                try {
                std::vector<AssetHandle> batch;
                AssetHandle h;
                while (PopRequest(h)) {
                    if (h != 0) batch.push_back(h);
                }

                if (batch.empty()) {
                    // Producers push while holding s_Mutex. Clearing the latch under
                    // that same lock prevents a request from being stranded between
                    // the empty check and the worker going idle.
                    std::lock_guard<std::recursive_mutex> lock(s_Mutex);
                    if (s_Queue.empty()) {
                        s_IsProcessingQueue.store(false);
                        return;
                    }
                    continue;
                }

                // Resolve paths + types under lock
                struct LoadInfo {
                    AssetHandle handle;
                    std::string virtualPath;
                    AssetType   type;
                    uint32_t    depth3D;   // for Texture3D only
                    std::vector<std::string> cubeVirtualPaths;  // for TextureCube only
                    std::vector<std::string> cubePaths;         // resolved paths for TextureCube only
                };
                std::vector<LoadInfo> toLoad;
                {
                    std::lock_guard<std::recursive_mutex> lock(s_Mutex);
                    for (auto h : batch) {
                        AssetType type = AssetType::Texture2D;
                        auto typeIt = s_RequestedTypes.find(h);
                        if (typeIt != s_RequestedTypes.end()) type = typeIt->second;

                        LoadInfo info;
                        info.handle = h;
                        info.type   = type;
                        info.depth3D = 0;

                        if (type == AssetType::TextureCube) {
                            auto cubeIt = s_CubeRegistry.find(h);
                            if (cubeIt != s_CubeRegistry.end()) {
                                for (const auto& p : cubeIt->second) {
                                    info.cubeVirtualPaths.push_back(p);
                                    info.cubePaths.push_back(ResolveLoadTarget(p));
                                }
                                toLoad.push_back(std::move(info));
                            }
                        } else {
                            auto regIt = s_Registry.find(h);
                            if (regIt != s_Registry.end()) {
                                info.virtualPath = regIt->second;
                                if (type == AssetType::Texture3D) {
                                    auto d3It = s_3DRegistry.find(h);
                                    info.depth3D = (d3It != s_3DRegistry.end()) ? d3It->second : 1;
                                }
                                toLoad.push_back(std::move(info));
                            }
                        }
                    }
                }

                // Process each asset (no lock held during disk I/O)
                for (const auto& info : toLoad) {
                    {
                        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
                        s_LoadingProgress[info.handle] = 0.35f;
                    }

                    // ── TextureCube: load 6 face images ──
                    if (info.type == AssetType::TextureCube) {
                        if (info.cubePaths.size() != 6) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        // Decode all 6 faces
                        using StbiBuffer = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
                        struct FaceBuffer { StbiBuffer data{ nullptr, &stbi_image_free }; int w = 0, h = 0, ch = 0; };
                        std::vector<FaceBuffer> faces(6);
                        bool allOk = true;
                        uint32_t resolution = 0;
                        uint32_t channels   = 0;
                        for (int i = 0; i < 6; ++i) {
                            faces[i].data.reset(DecodeStbiImage(info.cubeVirtualPaths[i], info.cubePaths[i], faces[i].w, faces[i].h, faces[i].ch));
                            if (!faces[i].data || faces[i].ch < 3) { allOk = false; break; }
                            if (i == 0) { resolution = faces[i].w; channels = faces[i].ch; }
                        }

                        if (!allOk) {
                            ENG_CORE_ERROR("AssetManager: TextureCube async load failed");
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        // Build face data vec (raw pointers — lifetime managed below)
                        AssetHandle hCopy  = info.handle;
                        uint32_t    res    = resolution;
                        uint32_t    ch     = channels;

                        // Copy face buffers into shared storage for the callback
                        struct FaceStore {
                            std::vector<std::vector<uint8_t>> bufs;
                        };
                        auto store = std::make_shared<FaceStore>();
                        store->bufs.resize(6);
                        for (int i = 0; i < 6; ++i) {
                            size_t bytes = (size_t)faces[i].w * faces[i].h * faces[i].ch;
                            store->bufs[i].assign(faces[i].data.get(), faces[i].data.get() + bytes);
                            faces[i].data.reset();
                        }

                        TaskScheduler::Get().EnqueueMainThread([hCopy, res, ch, store]() {
                            std::vector<void*> ptrs(6);
                            for (int i = 0; i < 6; ++i) ptrs[i] = store->bufs[i].data();
                            auto tex = CreateRef<TextureCube>(res, ptrs, ch);
                            tex->Handle = hCopy;

                            std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                            if (s_CubeRegistry.find(hCopy) == s_CubeRegistry.end()) {
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                                return;
                            }
                            CacheAsset(hCopy, tex);
                            s_AssetRevision++;
                            RecordAccess(hCopy);
                            s_LoadingAssets.erase(hCopy);
                            s_RequestedTypes.erase(hCopy);
                            s_RecentlyLoadedAssets.insert(hCopy);
                            ENG_CORE_INFO("AssetManager: Async loaded TextureCube");
                        });
                        continue;
                    }

                    // ── Texture3D: load strip image ──
                    if (info.type == AssetType::Texture3D) {
                        std::string physPath = ResolveLoadTarget(info.virtualPath);
                        if (!AssetExistsOnDiskOrVFS(info.virtualPath, physPath)) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        uint32_t depth = info.depth3D > 0 ? info.depth3D : 1;
                        int stripW, stripH, channels;
                        using StbiBuffer = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
                        StbiBuffer raw(DecodeStbiImage(info.virtualPath, physPath, stripW, stripH, channels), &stbi_image_free);
                        if (!raw || (channels != 3 && channels != 4) || stripW % (int)depth != 0) {
                            ENG_CORE_ERROR("AssetManager: Texture3D async load failed: {}", physPath);
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        uint32_t sliceW = (uint32_t)(stripW / (int)depth);
                        uint32_t sliceH = (uint32_t)stripH;
                        uint32_t ch     = (uint32_t)channels;

                        // Re-pack into z-major buffer
                        std::vector<uint8_t> packed(sliceW * sliceH * depth * ch);
                        for (uint32_t z = 0; z < depth; ++z) {
                            for (uint32_t row = 0; row < sliceH; ++row) {
                                const stbi_uc* src = raw.get() + (row * stripW + z * sliceW) * ch;
                                uint8_t*       dst = packed.data() + (z * sliceH + row) * sliceW * ch;
                                std::memcpy(dst, src, sliceW * ch);
                            }
                        }
                        raw.reset();

                        AssetHandle hCopy = info.handle;
                        TaskScheduler::Get().EnqueueMainThread([hCopy, sliceW, sliceH, depth, ch, packed = std::move(packed), physPath]() mutable {
                            auto tex = CreateRef<Texture3D>(sliceW, sliceH, depth, packed.data(), ch);
                            tex->Handle = hCopy;

                            std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                            if (s_Registry.find(hCopy) == s_Registry.end() && s_3DRegistry.find(hCopy) == s_3DRegistry.end()) {
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                                return;
                            }
                            CacheAsset(hCopy, tex);
                            s_AssetRevision++;
                            RecordAccess(hCopy);
                            s_LoadingAssets.erase(hCopy);
                            s_RequestedTypes.erase(hCopy);
                            s_RecentlyLoadedAssets.insert(hCopy);
                            std::error_code ec2;
                            if (std::filesystem::exists(physPath, ec2))
                                s_LastWriteTimes[hCopy] = std::filesystem::last_write_time(physPath, ec2);
                            ENG_CORE_INFO("AssetManager: Async loaded Texture3D -> {}", physPath);
                        });
                        continue;
                    }

                    // ── Mesh: load using LoadFromFile (supports physical disk and VFS/pak) ──
                    if (info.type == AssetType::Mesh) {
                        std::string physicalPath = ResolveLoadTarget(info.virtualPath);
                        if (!AssetExistsOnDiskOrVFS(info.virtualPath, physicalPath)) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        std::vector<Vertex> vertices;
                        std::vector<uint32_t> indices;
                        std::vector<Submesh> submeshes;
                        if (Mesh::LoadFromFile(physicalPath, vertices, indices, &submeshes)) {
                            AssetHandle hCopy = info.handle;
                            {
                                std::lock_guard<std::recursive_mutex> lock(s_Mutex);
                                s_LoadingProgress[hCopy] = 0.85f;
                            }
                            std::string virtualPath = info.virtualPath;
                            TaskScheduler::Get().EnqueueMainThread([hCopy, physicalPath, virtualPath, vertices = std::move(vertices), indices = std::move(indices), submeshes = std::move(submeshes)]() {
                                auto mesh = CreateRef<Mesh>(physicalPath, vertices, indices, submeshes);
                                mesh->Handle = hCopy;

                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                if (s_Registry.find(hCopy) == s_Registry.end()) {
                                    s_LoadingAssets.erase(hCopy);
                                    s_RequestedTypes.erase(hCopy);
                                    return;
                                }
                                CacheAsset(hCopy, mesh);
                                s_AssetRevision++;
                                RecordAccess(hCopy);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                                s_RecentlyLoadedAssets.insert(hCopy);
                                std::error_code ec2;
                                if (std::filesystem::exists(physicalPath, ec2))
                                    s_LastWriteTimes[hCopy] = std::filesystem::last_write_time(physicalPath, ec2);
                                ENG_CORE_INFO("AssetManager: Async loaded Mesh -> {}", virtualPath);
                            });
                        } else {
                            ENG_CORE_ERROR("AssetManager: Mesh async load failed: {}", physicalPath);
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                        }
                        continue;
                    }

                    // ── Material: deserialize on background thread ──
                    if (info.type == AssetType::Material) {
                        std::string physicalPath = ResolveLoadTarget(info.virtualPath);
                        if (!AssetExistsOnDiskOrVFS(info.virtualPath, physicalPath)) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        auto mat = CreateRef<MaterialAsset>();
                        mat->Handle = info.handle;
                        if (MaterialSerializer::Deserialize(physicalPath, mat)) {
                            AssetHandle hCopy = info.handle;
                            std::string virtualPath = info.virtualPath;
                            TaskScheduler::Get().EnqueueMainThread([hCopy, mat, physicalPath, virtualPath]() {
                                mat->Handle = hCopy;

                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                if (s_Registry.find(hCopy) == s_Registry.end()) {
                                    s_LoadingAssets.erase(hCopy);
                                    s_RequestedTypes.erase(hCopy);
                                    return;
                                }
                                CacheAsset(hCopy, mat);
                                s_AssetRevision++;
                                RecordAccess(hCopy);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                                s_RecentlyLoadedAssets.insert(hCopy);
                                std::error_code ec2;
                                if (std::filesystem::exists(physicalPath, ec2))
                                    s_LastWriteTimes[hCopy] = std::filesystem::last_write_time(physicalPath, ec2);
                                ENG_CORE_INFO("AssetManager: Async Loaded Material -> {}", virtualPath);
                            });
                        } else {
                            ENG_CORE_ERROR("AssetManager: Material async load failed: {}", physicalPath);
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                        }
                        continue;
                    }

                    // ── Blueprint: deserialize on background thread ──
                    if (info.type == AssetType::Blueprint) {
                        std::string physicalPath = ResolveLoadTarget(info.virtualPath);
                        if (!AssetExistsOnDiskOrVFS(info.virtualPath, physicalPath)) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        auto bp = CreateRef<BlueprintAsset>();
                        bp->Handle = info.handle;
                        if (BlueprintSerializer::Deserialize(physicalPath, bp)) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy, bp, physicalPath]() {
                                bp->Handle = hCopy;

                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                if (s_Registry.find(hCopy) == s_Registry.end()) {
                                    s_LoadingAssets.erase(hCopy);
                                    s_RequestedTypes.erase(hCopy);
                                    return;
                                }
                                CacheAsset(hCopy, bp);
                                s_AssetRevision++;
                                RecordAccess(hCopy);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                                s_RecentlyLoadedAssets.insert(hCopy);
                                std::error_code ec2;
                                if (std::filesystem::exists(physicalPath, ec2))
                                    s_LastWriteTimes[hCopy] = std::filesystem::last_write_time(physicalPath, ec2);
                                ENG_CORE_INFO("AssetManager: Async loaded Blueprint -> {}", physicalPath);
                            });
                        } else {
                            ENG_CORE_ERROR("AssetManager: Blueprint async load failed: {}", physicalPath);
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                        }
                        continue;
                    }

                    // ── Scriptable: deserialize JSON on the worker ──
                    if (info.type == AssetType::Scriptable) {
                        std::string physicalPath = ResolveLoadTarget(info.virtualPath);
                        if (!AssetExistsOnDiskOrVFS(info.virtualPath, physicalPath)) {
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        nlohmann::json data;
                        bool loaded = false;
                        try {
                            std::ifstream stream(physicalPath);
                            if (stream.is_open()) {
                                stream >> data;
                                loaded = true;
                            } else {
                                auto bytes = VFS::ReadFile(info.virtualPath);
                                if (!bytes.empty()) {
                                    data = nlohmann::json::parse(bytes.begin(), bytes.end());
                                    loaded = true;
                                }
                            }
                        } catch (const std::exception& e) {
                            ENG_CORE_ERROR("AssetManager: Scriptable async load failed for {}: {}", physicalPath, e.what());
                        }
                        if (!loaded) {
                            ENG_CORE_ERROR("AssetManager: Scriptable async load failed: {}", physicalPath);
                            AssetHandle hCopy = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([hCopy]() {
                                std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                            });
                            continue;
                        }

                        auto scriptable = CreateRef<ScriptableAsset>();
                        scriptable->Handle = info.handle;
                        scriptable->SetData(std::move(data));
                        AssetHandle hCopy = info.handle;
                        TaskScheduler::Get().EnqueueMainThread([hCopy, scriptable, physicalPath]() {
                            std::lock_guard<std::recursive_mutex> ml(s_Mutex);
                            if (s_Registry.find(hCopy) == s_Registry.end()) {
                                s_LoadingAssets.erase(hCopy);
                                s_RequestedTypes.erase(hCopy);
                                return;
                            }
                            CacheAsset(hCopy, scriptable);
                            s_AssetRevision++;
                            RecordAccess(hCopy);
                            s_LoadingAssets.erase(hCopy);
                            s_RequestedTypes.erase(hCopy);
                            s_RecentlyLoadedAssets.insert(hCopy);
                            std::error_code ec;
                            if (std::filesystem::exists(physicalPath, ec))
                                s_LastWriteTimes[hCopy] = std::filesystem::last_write_time(physicalPath, ec);
                            ENG_CORE_INFO("AssetManager: Async loaded Scriptable -> {}", physicalPath);
                        });
                        continue;
                    }

                    // ── Texture2D: existing path (supports physical disk and VFS/pak) ──
                    std::string physicalPath = ResolveLoadTarget(info.virtualPath);
                    if (!AssetExistsOnDiskOrVFS(info.virtualPath, physicalPath)) {
                        ENG_CORE_ERROR("AssetManager: Async load Texture2D failed, file does not exist: {}", physicalPath);
                        AssetHandle h2 = info.handle;
                        TaskScheduler::Get().EnqueueMainThread([h2]() {
                            std::lock_guard<std::recursive_mutex> mlock(s_Mutex);
                            s_LoadingAssets.erase(h2);
                            s_RequestedTypes.erase(h2);
                        });
                        continue;
                    }

                    std::string ext = std::filesystem::path(info.virtualPath).extension().string();
                    for (auto& c : ext) c = (char)std::tolower((unsigned char)c);

                    if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".dds" || ext == ".webp" ||
                        info.virtualPath.find(".png") != std::string::npos ||
                        info.virtualPath.find(".jpg") != std::string::npos ||
                        info.virtualPath.find(".jpeg") != std::string::npos ||
                        info.virtualPath.find(".tga") != std::string::npos ||
                        info.virtualPath.find(".bmp") != std::string::npos ||
                        info.virtualPath.find(".dds") != std::string::npos ||
                        info.virtualPath.find(".webp") != std::string::npos) {
                        int width, height, channels;
                        using StbiBuffer = std::unique_ptr<stbi_uc, decltype(&stbi_image_free)>;
                        StbiBuffer decoded(DecodeStbiImage(info.virtualPath, physicalPath, width, height, channels), &stbi_image_free);
                        auto data = std::make_shared<StbiBuffer>(std::move(decoded));
                        if (*data) {
                            // Manual flip for thread-safety
                            int rowSize = width * channels;
                            for (int y = 0; y < height / 2; ++y) {
                                stbi_uc* row1 = data->get() + y * rowSize;
                                stbi_uc* row2 = data->get() + (height - 1 - y) * rowSize;
                                for (int x = 0; x < rowSize; ++x) std::swap(row1[x], row2[x]);
                            }

                            AssetHandle h2 = info.handle;
                            {
                                std::lock_guard<std::recursive_mutex> lock(s_Mutex);
                                s_LoadingProgress[h2] = 0.85f;
                            }
                            TaskScheduler::Get().EnqueueMainThread([h2, data, width, height, channels, physicalPath]() {
                                auto texture = CreateRef<Texture2D>(width, height, data->get(), channels);
                                texture->Handle = h2;

                                std::lock_guard<std::recursive_mutex> mlock(s_Mutex);
                                if (s_Registry.find(h2) == s_Registry.end()) {
                                    s_LoadingAssets.erase(h2);
                                    s_RequestedTypes.erase(h2);
                                    return;
                                }
                                CacheAsset(h2, texture);
                                s_AssetRevision++;
                                RecordAccess(h2);
                                s_LoadingAssets.erase(h2);
                                s_RequestedTypes.erase(h2);
                                s_RecentlyLoadedAssets.insert(h2);
                                std::error_code ec2;
                                if (std::filesystem::exists(physicalPath, ec2))
                                    s_LastWriteTimes[h2] = std::filesystem::last_write_time(physicalPath, ec2);
                                ENG_CORE_INFO("AssetManager: Async Loaded Texture2D -> {}", physicalPath);
                            });
                        } else {
                            ENG_CORE_ERROR("AssetManager: Async Load failed for -> {}", physicalPath);
                            AssetHandle h2 = info.handle;
                            TaskScheduler::Get().EnqueueMainThread([h2]() {
                                std::lock_guard<std::recursive_mutex> mlock(s_Mutex);
                                s_LoadingAssets.erase(h2);
                                s_RequestedTypes.erase(h2);
                            });
                        }
                    } else {
                        ENG_CORE_ERROR("AssetManager: Unsupported image format for -> {}", physicalPath);
                        AssetHandle h2 = info.handle;
                        TaskScheduler::Get().EnqueueMainThread([h2]() {
                            std::lock_guard<std::recursive_mutex> mlock(s_Mutex);
                            s_LoadingAssets.erase(h2);
                            s_RequestedTypes.erase(h2);
                        });
                    }
                }
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("AssetManager: Async queue worker failed: {}", e.what());
                } catch (...) {
                    ENG_CORE_ERROR("AssetManager: Async queue worker failed with an unknown error");
                }
            }
        }, &s_AssetWorkerTasks, TaskPriority::Low);
    }

    // ────── Per-Frame Update ──────

    void AssetManager::OnUpdate(float deltaTime) {
        TaskScheduler::Get().DispatchMainThread();

        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);

            // 1. Clear recently loaded flags so they become eligible for LRU eviction next frame
            std::vector<AssetHandle> toClear;
            toClear.insert(toClear.end(), s_RecentlyLoadedAssets.begin(), s_RecentlyLoadedAssets.end());
            for (auto h : toClear) {
                s_RecentlyLoadedAssets.erase(h);
            }

            // 2. Perform LRU Eviction of unused assets if budget or capacity is exceeded
            size_t unusedCount = 0;
            for (const auto& [handle, asset] : s_Assets) {
                if (asset && asset->GetRefCount() == 1 && s_LockedAssets.find(handle) == s_LockedAssets.end()) {
                    unusedCount++;
                }
            }

            while ((s_TotalMemoryUsage > s_MemoryBudget ||
                   (s_CacheCapacity != std::numeric_limits<size_t>::max() && unusedCount > s_CacheCapacity)) && 
                   unusedCount > 0) {
                bool evictedAny = false;
                for (auto rit = s_LruList.rbegin(); rit != s_LruList.rend(); ++rit) {
                    AssetHandle h = *rit;
                    if (s_LockedAssets.find(h) != s_LockedAssets.end()) continue; // Skip locked assets!

                    auto assetIt = s_Assets.find(h);
                    if (assetIt != s_Assets.end() && assetIt->second && assetIt->second->GetRefCount() == 1) {
                        size_t freedBytes = assetIt->second->GetMemoryUsage();
                        ENG_CORE_INFO("AssetManager: LRU Evicting unused asset {} (freed {} bytes)", (uint64_t)h, freedBytes);
                        
                        // Trigger registered asset released callbacks (e.g. physics buffer cleanup)
                        for (const auto& cb : s_OnAssetReleasedCallbacks) {
                            if (cb) cb(h);
                        }

                        EraseCachedAsset(h);
                        s_LastWriteTimes.erase(h);

                        auto mapIt = s_LruMap.find(h);
                        if (mapIt != s_LruMap.end()) {
                            s_LruList.erase(mapIt->second);
                            s_LruMap.erase(mapIt);
                        }

                        unusedCount--;
                        evictedAny = true;
                        break; // Restart scan safely after list/map modification
                    }
                }
                if (!evictedAny) {
                    break;
                }
            }
        }

        // Throttled hot-reload: check once per second
        s_HotReloadAccumulator += deltaTime;
        if (s_HotReloadAccumulator >= 1.0f) {
            s_HotReloadAccumulator = 0.0f;

            std::lock_guard<std::recursive_mutex> lock(s_Mutex);

            std::vector<AssetHandle> changed;
            for (auto it = s_Assets.begin(); it != s_Assets.end(); ++it) {
                if (!it->second) continue;
                AssetHandle h = it->first;
                if (s_LastWriteTimes.find(h) == s_LastWriteTimes.end()) {
                    continue;
                }
                auto regIt = s_Registry.find(h);
                if (regIt != s_Registry.end()) {
                    std::string physPath = VFS::Resolve(regIt->second);
                    if (physPath.empty()) {
                        // Asset path is outside the active VFS sandbox (e.g. unmounted root); stop polling it.
                        s_LastWriteTimes.erase(h);
                        continue;
                    }
                    std::error_code ec;
                    if (std::filesystem::exists(physPath, ec)) {
                        auto currentTime = std::filesystem::last_write_time(physPath, ec);
                        auto ltIt = s_LastWriteTimes.find(h);
                        if (ltIt != s_LastWriteTimes.end() && ltIt->second < currentTime) {
                            changed.push_back(h);
                            s_LastWriteTimes[h] = currentTime;
                        }
                    }
                }
            }

            for (auto h : changed) {
                ENG_CORE_INFO("AssetManager: Hot-reloading {}", s_Registry[h]);
                ReloadAsset(h);
            }
        }
    }

    // ────── Cleanup ──────

    void AssetManager::Shutdown() {
        TaskScheduler::Get().WaitForCounter(s_AssetWorkerTasks);
    }

    void AssetManager::Clear() {
        Shutdown();
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_Assets.clear();
        s_CachedAssetMemoryUsage.clear();
        s_TotalMemoryUsage = 0;
        s_Registry.clear();
        s_PathToHandle.clear();
        s_CubeRegistry.clear();
        s_3DRegistry.clear();
        s_LastWriteTimes.clear();
        s_Dependents.clear();
        s_LoadingAssets.clear();
        s_RecentlyLoadedAssets.clear();
        s_LoadingProgress.clear();
        s_RequestedTypes.clear();
        s_Queue.clear();
        s_LruList.clear();
        s_LruMap.clear();
        s_LockedAssets.clear();
        s_FailedAssets.clear();
        s_OnAssetReleasedCallbacks.clear();
        s_MemoryBudget = 512ULL * 1024ULL * 1024ULL;
        s_CacheCapacity = std::numeric_limits<size_t>::max();
        s_HotReloadAccumulator = 0.0f;
        s_AssetRevision++;
        ENG_CORE_INFO("AssetManager: Cleared all assets.");
    }

    size_t AssetManager::ClearProjectAssets(const std::string& projectRoot) {
        // Ensure any in-flight async worker reading old project paths finishes before clearing
        Shutdown();

        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        const std::string targetRoot = projectRoot.empty() ? VFS::GetActiveProjectRoot() : projectRoot;

        std::unordered_set<AssetHandle> toRemove;
        for (const auto& [handle, path] : s_Registry) {
            if (AssetRegistry::IsProjectAssetPath(path, targetRoot)) {
                toRemove.insert(handle);
            }
        }
        for (const auto& [handle, cubePaths] : s_CubeRegistry) {
            for (const auto& p : cubePaths) {
                if (AssetRegistry::IsProjectAssetPath(p, targetRoot)) {
                    toRemove.insert(handle);
                    break;
                }
            }
        }

        if (toRemove.empty()) {
            s_HotReloadAccumulator = 0.0f;
            return 0;
        }

        for (AssetHandle h : toRemove) {
            auto assetIt = s_Assets.find(h);
            if (assetIt != s_Assets.end()) {
                for (const auto& cb : s_OnAssetReleasedCallbacks) {
                    if (cb) cb(h);
                }
                EraseCachedAsset(h);
            }
            if (auto regItOld = s_Registry.find(h); regItOld != s_Registry.end()) {
                s_PathToHandle.erase(regItOld->second);
            }
            s_Registry.erase(h);
            s_CubeRegistry.erase(h);
            s_3DRegistry.erase(h);
            s_LastWriteTimes.erase(h);
            s_LockedAssets.erase(h);
            s_LoadingAssets.erase(h);
            s_RecentlyLoadedAssets.erase(h);
            s_LoadingProgress.erase(h);
            s_RequestedTypes.erase(h);
            s_Dependents.erase(h);

            auto mapIt = s_LruMap.find(h);
            if (mapIt != s_LruMap.end()) {
                s_LruList.erase(mapIt->second);
                s_LruMap.erase(mapIt);
            }
        }

        // Scrub removed handles from remaining dependency lists and pending async queue
        for (auto& [dep, dependents] : s_Dependents) {
            dependents.erase(
                std::remove_if(dependents.begin(), dependents.end(), [&](AssetHandle h) {
                    return toRemove.find(h) != toRemove.end();
                }),
                dependents.end());
        }
        s_Queue.erase(
            std::remove_if(s_Queue.begin(), s_Queue.end(), [&](AssetHandle h) {
                return toRemove.find(h) != toRemove.end();
            }),
            s_Queue.end());

        s_HotReloadAccumulator = 0.0f;
        s_AssetRevision++;
        ENG_CORE_INFO("AssetManager: Cleared {} project-scoped assets (preserving engine assets).", toRemove.size());
        return toRemove.size();
    }

    // ────── Query ──────

    std::string AssetManager::GetPath(AssetHandle handle) {
        std::unique_lock<std::recursive_mutex> lock(s_Mutex);
        return ResolveAndCachePathLocked(lock, handle, s_Registry);
    }

    void AssetManager::OnAssetMoved(AssetHandle handle, const std::string& newPath) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::string canonicalPath = AssetRegistry::CanonicalizePath(newPath);
        if (auto oldIt = s_Registry.find(handle); oldIt != s_Registry.end()) {
            s_PathToHandle.erase(oldIt->second);
        }
        s_Registry[handle] = canonicalPath;
        if (!canonicalPath.empty()) {
            s_PathToHandle[canonicalPath] = handle;
        }
        if (std::filesystem::exists(canonicalPath)) {
            s_LastWriteTimes[handle] = std::filesystem::last_write_time(canonicalPath);
        }
        ENG_CORE_INFO("AssetManager: Updated path for handle {} -> {}", (uint64_t)handle, canonicalPath);
    }

    std::vector<std::string> AssetManager::GetCubePaths(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto it = s_CubeRegistry.find(handle);
        return it != s_CubeRegistry.end() ? it->second : std::vector<std::string>{};
    }

    bool AssetManager::IsLoading(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_LoadingAssets.find(handle) != s_LoadingAssets.end();
    }

    bool AssetManager::IsAnyAssetLoading() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return !s_LoadingAssets.empty() || s_IsProcessingQueue.load();
    }

    uint64_t AssetManager::GetAssetRevision() {
        return s_AssetRevision.load();
    }

    uint64_t AssetManager::GetHandleRevision(AssetHandle handle) {
        if (handle == 0) return 0;
        std::lock_guard<std::mutex> lock(s_HandleRevisionMutex);
        auto it = s_HandleRevisions.find(handle);
        return (it != s_HandleRevisions.end()) ? it->second : 0;
    }

    void AssetManager::MarkHandleDirty(AssetHandle handle) {
        if (handle == 0) return;
        std::lock_guard<std::mutex> lock(s_HandleRevisionMutex);
        s_HandleRevisions[handle]++;
        s_AssetRevision++;
    }

    void AssetManager::RegisterOnAssetReloaded(FOnAssetReloaded callback) {
        std::lock_guard<std::mutex> lock(s_HandleRevisionMutex);
        if (callback) s_OnAssetReloadedCallbacks.push_back(std::move(callback));
    }

    void AssetManager::ReloadAsset(AssetHandle handle) {
        if (handle == 0) return;

        std::vector<AssetHandle> reloadedHandles;
        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);

            auto evictHandle = [&](AssetHandle h) {
                EraseCachedAsset(h);
                s_FailedAssets.erase(h);
                s_LoadingAssets.erase(h);
                s_LoadingProgress.erase(h);
                auto mapIt = s_LruMap.find(h);
                if (mapIt != s_LruMap.end()) {
                    s_LruList.erase(mapIt->second);
                    s_LruMap.erase(mapIt);
                }
                auto regIt = s_Registry.find(h);
                if (regIt != s_Registry.end()) {
                    std::string physPath = VFS::Resolve(regIt->second);
                    std::error_code ec;
                    if (!physPath.empty() && std::filesystem::exists(physPath, ec)) {
                        s_LastWriteTimes[h] = std::filesystem::last_write_time(physPath, ec);
                    }
                }
                reloadedHandles.push_back(h);
            };

            evictHandle(handle);

            if (auto depIt = s_Dependents.find(handle); depIt != s_Dependents.end()) {
                for (AssetHandle dep : depIt->second) {
                    if (dep != 0 && dep != handle) {
                        evictHandle(dep);
                    }
                }
            }

            s_AssetRevision.fetch_add(1, std::memory_order_relaxed);
        }

        std::vector<FOnAssetReloaded> callbacks;
        {
            std::lock_guard<std::mutex> lock(s_HandleRevisionMutex);
            for (AssetHandle h : reloadedHandles) {
                s_HandleRevisions[h]++;
            }
            callbacks = s_OnAssetReloadedCallbacks;
        }

        for (const auto& cb : callbacks) {
            for (AssetHandle h : reloadedHandles) {
                if (cb) cb(h);
            }
        }
    }

    float AssetManager::GetLoadingProgress(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        if (s_LoadingAssets.find(handle) == s_LoadingAssets.end()) {
            s_LoadingProgress.erase(handle);
            return 1.0f;
        }
        auto it = s_LoadingProgress.find(handle);
        if (it != s_LoadingProgress.end()) {
            return it->second;
        }
        return 0.05f;
    }

    void AssetManager::MockLoadingState(AssetHandle handle, bool loading, float progress) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        if (loading) {
            s_LoadingAssets.insert(handle);
            s_LoadingProgress[handle] = progress;
        } else {
            s_LoadingAssets.erase(handle);
            s_LoadingProgress.erase(handle);
        }
    }

    // Explicit template instantiation for all asset types
    template Ref<AssetOfType<AssetType::Texture2D>>  AssetManager::GetAsset<AssetType::Texture2D>(AssetHandle);
    template Ref<AssetOfType<AssetType::TextureCube>> AssetManager::GetAsset<AssetType::TextureCube>(AssetHandle);
    template Ref<AssetOfType<AssetType::Texture3D>>   AssetManager::GetAsset<AssetType::Texture3D>(AssetHandle);
    template Ref<AssetOfType<AssetType::Mesh>>       AssetManager::GetAsset<AssetType::Mesh>(AssetHandle);
    template Ref<AssetOfType<AssetType::Shader>>     AssetManager::GetAsset<AssetType::Shader>(AssetHandle);
    template Ref<AssetOfType<AssetType::Material>>   AssetManager::GetAsset<AssetType::Material>(AssetHandle);
    template Ref<AssetOfType<AssetType::Blueprint>>  AssetManager::GetAsset<AssetType::Blueprint>(AssetHandle);

}
