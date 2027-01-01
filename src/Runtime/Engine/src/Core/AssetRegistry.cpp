#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Service.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Core/VFS.h"
#include "Engivix/Application.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cstring>
#include <unordered_set>

namespace Engivix {

    std::unordered_map<AssetHandle, AssetMetadata> AssetRegistry::s_Registry;
    std::unordered_map<std::string, AssetHandle> AssetRegistry::s_PathToHandleMap;
    std::recursive_mutex AssetRegistry::s_Mutex;
    bool AssetRegistry::s_Initialized = false;

    namespace {
        // Lock hierarchy: s_InitScanMutex -> s_MetaWriteMutex -> AssetRegistry::s_Mutex -> AssetManager::s_Mutex.
        // Never hold s_Mutex across filesystem scans, .meta disk I/O, or AssetManager calls.
        std::mutex s_InitScanMutex;
        std::mutex s_MetaWriteMutex;
    }

    void AssetRegistry::Initialize() {
        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);
            if (s_Initialized) return;
        }

        std::lock_guard<std::mutex> initLock(s_InitScanMutex);
        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);
            if (s_Initialized) return;
            s_Initialized = true;
            ENG_CORE_INFO("AssetRegistry: Initialized.");
        }

        std::error_code ec;
        std::string engineContentPath = "EngineContent";
        if (!std::filesystem::exists(engineContentPath, ec)) {
            if (std::filesystem::exists("../EngineContent", ec)) engineContentPath = "../EngineContent";
            else if (std::filesystem::exists("../../src/Runtime/Engine/EngineContent", ec)) engineContentPath = "../../src/Runtime/Engine/EngineContent";
            else if (std::filesystem::exists("../../src/Engine/EngineContent", ec)) engineContentPath = "../../src/Engine/EngineContent";
        }
        if (std::filesystem::exists(engineContentPath, ec)) {
            ScanDirectoryInternal(engineContentPath);
        }
    }

    void AssetRegistry::Shutdown() {
        std::lock_guard<std::mutex> initLock(s_InitScanMutex);
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        if (!s_Initialized) return;
        s_Registry.clear();
        s_PathToHandleMap.clear();
        s_Initialized = false;
        ENG_CORE_INFO("AssetRegistry: Shutdown.");
    }

    std::future<void> AssetRegistry::ScanDirectoryAsync(const std::string& path) {
        return std::async(std::launch::async, [path]() {
            ScanDirectory(path);
        });
    }

    void AssetRegistry::ScanDirectory(const std::string& path) {
        Initialize();
        ScanDirectoryInternal(path);
    }

    void AssetRegistry::ScanVFSDirectory(const std::string& virtualRoot) {
        if (virtualRoot.empty()) return;
        Initialize();

        auto registerVfsAsset = [](const std::string& assetVfsPath) {
            AssetType type = DetermineAssetType(assetVfsPath);
            if (type == AssetType::Unknown || type == AssetType::Shader) return;

            std::string canonicalPath = CanonicalizePath(assetVfsPath);
            AssetMetadata metadata;
            metadata.FilePath = canonicalPath;
            metadata.Name = std::filesystem::path(canonicalPath).stem().string();
            metadata.Type = type;

            if (ReadMetadataFromFile(assetVfsPath, metadata) && metadata.Handle != 0) {
                RegisterAsset(metadata);
                AssetManager::ImportAsset(metadata.Handle, metadata.FilePath);
            }
        };

        for (const std::string& metaPath : VFS::ListFiles(virtualRoot, ".meta")) {
            if (metaPath.size() > 5 && metaPath.ends_with(".meta")) {
                registerVfsAsset(metaPath.substr(0, metaPath.size() - 5));
            }
        }
        for (const char* nativeExt : { ".exmat", ".exbp", ".exprefab" }) {
            for (const std::string& nativePath : VFS::ListFiles(virtualRoot, nativeExt)) {
                registerVfsAsset(nativePath);
            }
        }
    }

    void AssetRegistry::ScanDirectoryInternal(const std::string& path) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) || !std::filesystem::is_directory(path, ec)) {
            return;
        }

        for (const auto& entry : std::filesystem::recursive_directory_iterator(path, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (entry.is_regular_file(ec)) {
                ProcessFile(entry.path());
            }
        }
    }

    void AssetRegistry::ProcessFile(const std::filesystem::path& filePath) {
        std::string pathStr = filePath.string();
        std::string ext = filePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });

        // Skip meta files themselves or recursive .meta files
        if (ext == ".meta" || pathStr.ends_with(".meta") || pathStr.find(".meta.") != std::string::npos) return;

        AssetType type = DetermineAssetType(filePath);
        if (type == AssetType::Unknown || type == AssetType::Shader) return;

        std::string canonicalPathStr = CanonicalizePath(filePath.string());

        AssetMetadata metadata;
        metadata.FilePath = canonicalPathStr;
        metadata.Name = filePath.stem().string();
        metadata.Type = type;

        // Try reading existing meta file outside s_Mutex; serialize missing .meta creation under s_MetaWriteMutex.
        if (!ReadMetadataFromFile(canonicalPathStr, metadata) || metadata.Handle == 0) {
            std::lock_guard<std::mutex> metaLock(s_MetaWriteMutex);
            if (!ReadMetadataFromFile(canonicalPathStr, metadata) || metadata.Handle == 0) {
                AssetMetadata existing;
                if (GetAssetData(canonicalPathStr, existing) && existing.Handle != 0) {
                    metadata = existing;
                } else {
                    metadata.Handle = AssetHandle(); // Generate UUID
                    WriteMetadataToFile(canonicalPathStr, metadata);
                }
            }
        }

        // Register in cache (briefly locks s_Mutex)
        RegisterAsset(metadata);

        // Register in AssetManager outside s_Mutex to avoid blocking UI lookups or inverting lock order
        AssetManager::ImportAsset(metadata.Handle, metadata.FilePath);
    }

    namespace {
        std::string NormalizeStemSpaces(std::string stem) {
            std::replace(stem.begin(), stem.end(), ' ', '_');
            return stem;
        }

        bool HasCompanionFile(const std::filesystem::path& dir, const std::string& stem, const char* ext, const char* subdir = nullptr) {
            std::error_code ec;
            const std::filesystem::path base = subdir ? (dir / subdir) : dir;
            if (std::filesystem::exists(base / (stem + ext), ec)) return true;
            const std::string underscored = NormalizeStemSpaces(stem);
            if (underscored != stem && std::filesystem::exists(base / (underscored + ext), ec)) return true;
            return false;
        }
    }

    bool AssetRegistry::IsRawSourceWithCookedCompanion(const std::filesystem::path& filePath) {
        std::string ext = filePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        if (ext != ".fbx" && ext != ".obj" && ext != ".gltf" && ext != ".glb") {
            return false;
        }
        std::string lowerPath = filePath.generic_string();
        std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        const std::string stem = filePath.stem().string();
        const std::filesystem::path dir = filePath.parent_path();
        const bool hasExmesh = HasCompanionFile(dir, stem, ".exmesh") ||
                               HasCompanionFile(dir, stem, ".exmesh", "Models");
        const bool hasExanim = HasCompanionFile(dir, stem, ".exanim") ||
                               HasCompanionFile(dir, stem, ".exanim", "Animations");
        const bool inAnimDir = (ext == ".fbx") && (lowerPath.find("/animations/") != std::string::npos);
        return hasExmesh || hasExanim || inAnimDir;
    }

    AssetType AssetRegistry::DetermineAssetType(const std::filesystem::path& filePath) {
        std::string filename = filePath.filename().string();
        std::string ext = filePath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });

        if (ext == ".meta" || filename.find(".meta.") != std::string::npos || filePath.string().ends_with(".meta"))
            return AssetType::Unknown;

        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".dds" || ext == ".webp") 
            return AssetType::Texture2D;
        if (ext == ".fbx") {
            // If this FBX is an animation-only clip (inside an Animations folder, or already
            // converted to a companion .exanim without a companion .exmesh), classify it as Animation.
            // Check both original stem and space->underscore stem (SmartAssetPipeline naming).
            std::string lowerPath = filePath.generic_string();
            std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            const std::string stem = filePath.stem().string();
            const std::filesystem::path dir = filePath.parent_path();
            const bool hasExmesh = HasCompanionFile(dir, stem, ".exmesh") ||
                                   HasCompanionFile(dir, stem, ".exmesh", "Models");
            const bool hasExanim = HasCompanionFile(dir, stem, ".exanim") ||
                                   HasCompanionFile(dir, stem, ".exanim", "Animations");
            const bool inAnimationsDir = lowerPath.find("/animations/") != std::string::npos;
            if (!hasExmesh && (hasExanim || inAnimationsDir)) {
                return AssetType::Animation;
            }
            return AssetType::Mesh;
        }
        if (ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".exmesh")
            return AssetType::Mesh;
        if (ext == ".wav" || ext == ".mp3" || ext == ".ogg") 
            return AssetType::Unknown; // audio, not registered as asset type for now
        if (ext == ".exbp") 
            return AssetType::Blueprint;
        if (ext == ".exmat") 
            return AssetType::Material;
        if (ext == ".exsh" || ext == ".glsl")
            return AssetType::Shader;
        if (ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui")
            return AssetType::UI;
        if (ext == ".exanim" || ext == ".bvh" || ext == ".anim")
            return AssetType::Animation;
        
        return AssetType::Unknown;
    }

    std::string AssetRegistry::GetThumbnailCacheDirectory() {
        std::string root = VFS::GetActiveProjectRoot();
        std::filesystem::path dir;
        if (!root.empty()) {
            dir = std::filesystem::path(root) / "Saved" / "Thumbnails";
        } else {
            dir = std::filesystem::path("cache") / "thumbnails";
        }
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir.lexically_normal().generic_string();
    }

    std::string AssetRegistry::GetThumbnailCachePath(AssetHandle handle) {
        if (handle == 0) return "";
        std::string root = VFS::GetActiveProjectRoot();
        std::string filename = std::to_string((uint64_t)handle) + ".png";
        std::error_code ec;

        if (!root.empty()) {
            // Check if fallback project cache exists
            std::filesystem::path legacyProjCache = std::filesystem::path(root) / "cache" / "thumbnails" / filename;
            if (std::filesystem::exists(legacyProjCache, ec) && std::filesystem::is_regular_file(legacyProjCache, ec) && std::filesystem::file_size(legacyProjCache, ec) > 0) {
                return legacyProjCache.lexically_normal().generic_string();
            }

            std::filesystem::path dir = std::filesystem::path(root) / "Saved" / "Thumbnails";
            std::filesystem::create_directories(dir, ec);
            return (dir / filename).lexically_normal().generic_string();
        }

        // No project open (e.g. unit tests or engine content)
        std::filesystem::path dir = std::filesystem::path("cache") / "thumbnails";
        std::filesystem::create_directories(dir, ec);
        return (dir / filename).lexically_normal().generic_string();
    }

    bool AssetRegistry::HasCachedThumbnail(AssetHandle handle, std::string* outPath) {
        if (handle == 0) return false;

        std::string filename = std::to_string((uint64_t)handle) + ".png";
        std::error_code ec;
        std::string root = VFS::GetActiveProjectRoot();

        // 1. Check <ProjectDir>/Saved/Thumbnails/<Handle>.png
        if (!root.empty()) {
            std::filesystem::path p = std::filesystem::path(root) / "Saved" / "Thumbnails" / filename;
            if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec) && std::filesystem::file_size(p, ec) > 0) {
                if (outPath) *outPath = p.lexically_normal().generic_string();
                return true;
            }
        }

        // 2. Check <ProjectDir>/cache/thumbnails/<Handle>.png
        if (!root.empty()) {
            std::filesystem::path p = std::filesystem::path(root) / "cache" / "thumbnails" / filename;
            if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec) && std::filesystem::file_size(p, ec) > 0) {
                if (outPath) *outPath = p.lexically_normal().generic_string();
                return true;
            }
        }

        // 3. Check Saved/Thumbnails/<Handle>.png (relative to CWD)
        {
            std::filesystem::path p = std::filesystem::path("Saved") / "Thumbnails" / filename;
            if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec) && std::filesystem::file_size(p, ec) > 0) {
                if (outPath) *outPath = p.lexically_normal().generic_string();
                return true;
            }
        }

        // 4. Check cache/thumbnails/<Handle>.png (CWD fallback / unit tests)
        {
            std::filesystem::path p = std::filesystem::path("cache") / "thumbnails" / filename;
            if (std::filesystem::exists(p, ec) && std::filesystem::is_regular_file(p, ec) && std::filesystem::file_size(p, ec) > 0) {
                if (outPath) *outPath = p.lexically_normal().generic_string();
                return true;
            }
        }

        return false;
    }

    std::string AssetRegistry::ResolveThumbnailPath(AssetHandle handle, const std::string& preferredPath) {
        std::error_code ec;

        // Check preferredPath first
        if (!preferredPath.empty()) {
            std::filesystem::path prefPath(preferredPath);
            if (std::filesystem::exists(prefPath, ec) && std::filesystem::is_regular_file(prefPath, ec) && std::filesystem::file_size(prefPath, ec) > 0) {
                return prefPath.lexically_normal().generic_string();
            }
            std::string root = VFS::GetActiveProjectRoot();
            if (!root.empty()) {
                std::filesystem::path absPref = std::filesystem::path(root) / prefPath;
                if (std::filesystem::exists(absPref, ec) && std::filesystem::is_regular_file(absPref, ec) && std::filesystem::file_size(absPref, ec) > 0) {
                    return absPref.lexically_normal().generic_string();
                }
            }
            std::string resolvedVfs = VFS::Resolve(preferredPath);
            if (!resolvedVfs.empty() && std::filesystem::exists(resolvedVfs, ec) && std::filesystem::file_size(resolvedVfs, ec) > 0) {
                return std::filesystem::path(resolvedVfs).lexically_normal().generic_string();
            }
        }

        // If not found by preferredPath, check cached thumbnail by handle
        std::string foundPath;
        if (handle != 0 && HasCachedThumbnail(handle, &foundPath)) {
            return foundPath;
        }

        return "";
    }

    bool AssetRegistry::GetAssetData(AssetHandle handle, AssetMetadata& outMetadata) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto it = s_Registry.find(handle);
        if (it != s_Registry.end()) {
            outMetadata = it->second;
            // Validate or populate ThumbnailPath
            std::error_code ec;
            bool thumbExists = false;
            if (!outMetadata.ThumbnailPath.empty()) {
                thumbExists = std::filesystem::exists(outMetadata.ThumbnailPath, ec) && std::filesystem::file_size(outMetadata.ThumbnailPath, ec) > 0;
            }
            if (!thumbExists) {
                std::string resolved = ResolveThumbnailPath(handle, outMetadata.ThumbnailPath);
                if (!resolved.empty()) {
                    outMetadata.ThumbnailPath = resolved;
                    it->second.ThumbnailPath = resolved;
                } else {
                    outMetadata.ThumbnailPath.clear();
                    it->second.ThumbnailPath.clear();
                }
            }
            return true;
        }
        return false;
    }

    bool AssetRegistry::GetAssetData(const std::string& path, AssetMetadata& outMetadata) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::string normalizedPath = CanonicalizePath(path);

        auto it = s_PathToHandleMap.find(normalizedPath);
        if (it != s_PathToHandleMap.end()) {
            return GetAssetData(it->second, outMetadata);
        }
        return false;
    }

    AssetHandle AssetRegistry::GetHandleFromPath(const std::string& path) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::string normalizedPath = CanonicalizePath(path);
        auto it = s_PathToHandleMap.find(normalizedPath);
        if (it != s_PathToHandleMap.end()) {
            return it->second;
        }
        return 0;
    }

    std::vector<AssetMetadata> AssetRegistry::GetAssetsOfType(AssetType type) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::vector<AssetMetadata> results;
        for (const auto& [handle, metadata] : s_Registry) {
            if (metadata.Type == type) {
                results.push_back(metadata);
            }
        }
        return results;
    }

    std::vector<AssetMetadata> AssetRegistry::GetAssetsInDirectory(const std::string& directoryPath) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::string dir = CanonicalizePath(directoryPath);
        if (!dir.empty() && dir.back() != '/') dir += '/';

        std::vector<AssetMetadata> results;
        for (const auto& [handle, metadata] : s_Registry) {
            if (metadata.FilePath.find(dir) == 0) {
                // Make sure it's directly in this folder (no further slashes)
                std::string rel = metadata.FilePath.substr(dir.length());
                if (rel.find('/') == std::string::npos) {
                    results.push_back(metadata);
                }
            }
        }
        return results;
    }

    std::unordered_map<AssetHandle, AssetMetadata> AssetRegistry::GetRegistryMap() {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        return s_Registry;
    }

    void AssetRegistry::RegisterAsset(const AssetMetadata& metadata) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        AssetMetadata copy = metadata;
        copy.FilePath = CanonicalizePath(metadata.FilePath);
        std::error_code ec;
        bool thumbExists = false;
        if (!copy.ThumbnailPath.empty()) {
            thumbExists = std::filesystem::exists(copy.ThumbnailPath, ec) && std::filesystem::file_size(copy.ThumbnailPath, ec) > 0;
        }
        if (!thumbExists && copy.Handle != 0) {
            std::string resolved = ResolveThumbnailPath(copy.Handle, copy.ThumbnailPath);
            if (!resolved.empty()) {
                copy.ThumbnailPath = resolved;
            } else {
                copy.ThumbnailPath.clear();
            }
        }
        s_Registry[copy.Handle] = copy;
        if (!copy.FilePath.empty()) {
            s_PathToHandleMap[copy.FilePath] = copy.Handle;
        }
    }

    void AssetRegistry::UnregisterAsset(AssetHandle handle) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        auto it = s_Registry.find(handle);
        if (it != s_Registry.end()) {
            s_PathToHandleMap.erase(it->second.FilePath);
            s_Registry.erase(it);
        }
    }

    bool AssetRegistry::IsProjectAssetPath(const std::string& path, const std::string& projectRoot) {
        if (path.empty()) return false;

        std::string canonPath = CanonicalizePath(path);
        // Strip leading "./" or "/" if any from virtual mount checks
        std::string trimmed = canonPath;
        if (trimmed.rfind("./", 0) == 0) {
            trimmed = trimmed.substr(2);
        }

        // Virtual mounts scoped to the active project (unmounted/remounted on project switch)
        static const char* kProjectPrefixes[] = { "content", "project_content", "project" };
        for (const char* prefix : kProjectPrefixes) {
            size_t len = std::strlen(prefix);
            if (trimmed == prefix || (trimmed.size() > len && trimmed.compare(0, len, prefix) == 0 && trimmed[len] == '/')) {
                return true;
            }
        }

        std::string resolvedRoot = projectRoot.empty() ? VFS::GetActiveProjectRoot() : projectRoot;
        if (!resolvedRoot.empty()) {
            std::error_code ec;
            std::string absRoot = std::filesystem::absolute(resolvedRoot, ec).lexically_normal().string();
            std::string canonRoot = CanonicalizePath(absRoot);
            if (!canonRoot.empty() &&
                (canonPath == canonRoot || (canonPath.size() > canonRoot.size() && canonPath.compare(0, canonRoot.size(), canonRoot) == 0 && canonPath[canonRoot.size()] == '/'))) {
                return true;
            }

            // Also match non-absolutized projectRoot if caller passed a relative or symbolic root
            std::string rawCanonRoot = CanonicalizePath(resolvedRoot);
            if (!rawCanonRoot.empty() && rawCanonRoot != canonRoot &&
                (canonPath == rawCanonRoot || (canonPath.size() > rawCanonRoot.size() && canonPath.compare(0, rawCanonRoot.size(), rawCanonRoot) == 0 && canonPath[rawCanonRoot.size()] == '/'))) {
                return true;
            }
        }

        return false;
    }

    size_t AssetRegistry::ClearProjectAssets(const std::string& projectRoot) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        std::vector<AssetHandle> toRemove;
        for (const auto& [handle, meta] : s_Registry) {
            if (IsProjectAssetPath(meta.FilePath, projectRoot)) {
                toRemove.push_back(handle);
            }
        }
        for (AssetHandle handle : toRemove) {
            auto it = s_Registry.find(handle);
            if (it != s_Registry.end()) {
                s_PathToHandleMap.erase(it->second.FilePath);
                s_Registry.erase(it);
            }
        }
        if (!toRemove.empty()) {
            ENG_CORE_INFO("AssetRegistry: Cleared {} project-scoped asset entries.", toRemove.size());
        }
        return toRemove.size();
    }

    void AssetRegistry::OnAssetMoved(const std::string& oldPathStr, const std::string& newPathStr) {
        std::string oldCanonical = CanonicalizePath(oldPathStr);
        std::string newCanonical = CanonicalizePath(newPathStr);
        AssetHandle handle = 0;
        AssetMetadata movedMeta;
        bool writeMovedMeta = false;

        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);
            auto it = s_PathToHandleMap.find(oldCanonical);
            if (it != s_PathToHandleMap.end()) {
                handle = it->second;
                s_PathToHandleMap.erase(it);
                s_PathToHandleMap[newCanonical] = handle;

                auto regIt = s_Registry.find(handle);
                if (regIt != s_Registry.end()) {
                    regIt->second.FilePath = newCanonical;
                    regIt->second.Name = std::filesystem::path(newCanonical).stem().string();
                    movedMeta = regIt->second;
                    writeMovedMeta = true;
                }
            }
        }

        if (writeMovedMeta) {
            std::lock_guard<std::mutex> metaLock(s_MetaWriteMutex);
            WriteMetadataToFile(newCanonical, movedMeta);
        }

        if (handle != 0) {
            AssetManager::OnAssetMoved(handle, newCanonical);
            ENG_CORE_INFO("AssetRegistry: Updated moved asset '{}' -> '{}' (Handle={})", oldCanonical, newCanonical, (uint64_t)handle);
        }
    }

    static AssetRegistry::FOnThumbnailInvalidated s_ThumbnailInvalidatedCallback;

    void AssetRegistry::SetThumbnailInvalidatedCallback(FOnThumbnailInvalidated cb) {
        std::lock_guard<std::recursive_mutex> lock(s_Mutex);
        s_ThumbnailInvalidatedCallback = std::move(cb);
    }

    void AssetRegistry::InvalidateThumbnail(const std::string& path) {
        std::string canonicalPath = CanonicalizePath(path);
        FOnThumbnailInvalidated callbackCopy;
        {
            std::lock_guard<std::recursive_mutex> lock(s_Mutex);
            callbackCopy = s_ThumbnailInvalidatedCallback;
            auto it = s_PathToHandleMap.find(canonicalPath);
            if (it != s_PathToHandleMap.end()) {
                auto regIt = s_Registry.find(it->second);
                if (regIt != s_Registry.end()) {
                    std::error_code ec;
                    if (!regIt->second.ThumbnailPath.empty() && std::filesystem::exists(regIt->second.ThumbnailPath, ec)) {
                        std::filesystem::remove(regIt->second.ThumbnailPath, ec);
                    }
                    std::string canonicalCache = GetThumbnailCachePath(regIt->second.Handle);
                    if (!canonicalCache.empty() && std::filesystem::exists(canonicalCache, ec)) {
                        std::filesystem::remove(canonicalCache, ec);
                    }
                    std::string defaultCache = "cache/thumbnails/" + std::to_string((uint64_t)regIt->second.Handle) + ".png";
                    if (std::filesystem::exists(defaultCache, ec)) {
                        std::filesystem::remove(defaultCache, ec);
                    }
                    std::string root = VFS::GetActiveProjectRoot();
                    if (!root.empty()) {
                        std::filesystem::path legacyProjCache = std::filesystem::path(root) / "cache" / "thumbnails" / (std::to_string((uint64_t)regIt->second.Handle) + ".png");
                        if (std::filesystem::exists(legacyProjCache, ec)) {
                            std::filesystem::remove(legacyProjCache, ec);
                        }
                    }
                    regIt->second.ThumbnailPath = "";
                    WriteMetadataToFile(canonicalPath, regIt->second);
                }
            }
        }

        if (callbackCopy) {
            callbackCopy(path);
        }
    }

    static bool IsNativeAsset(const std::string& path) {
        std::string ext = std::filesystem::path(path).extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
        return ext == ".exbp" || ext == ".exmat" || ext == ".exlvl" || ext == ".exprefab" || ext == ".exasset";
    }

    bool AssetRegistry::ReadMetadataFromFile(const std::string& assetPath, AssetMetadata& outMetadata) {
        if (assetPath.ends_with(".meta") || assetPath.find(".meta.") != std::string::npos) return false;

        std::string readPath = IsNativeAsset(assetPath) ? assetPath : (assetPath + ".meta");
        nlohmann::json j;
        std::error_code ec;
        if (std::filesystem::exists(readPath, ec)) {
            std::ifstream in(readPath);
            if (!in.is_open()) return false;
            try {
                in >> j;
            } catch (...) {
                return false;
            }
        } else if (VFS::Exists(readPath)) {
            std::vector<uint8_t> bytes = VFS::ReadFile(readPath);
            if (bytes.empty()) return false;
            try {
                j = nlohmann::json::parse(bytes.begin(), bytes.end());
            } catch (...) {
                return false;
            }
        } else {
            return false;
        }

        try {
            if (j.contains("Handle")) {
                if (j["Handle"].is_number()) {
                    outMetadata.Handle = AssetHandle(j["Handle"].get<uint64_t>());
                } else if (j["Handle"].is_string()) {
                    outMetadata.Handle = AssetHandle(std::stoull(j["Handle"].get<std::string>()));
                }
            }
            if (j.contains("Name")) outMetadata.Name = j["Name"].get<std::string>();
            if (j.contains("Type")) {
                if (j["Type"].is_number()) {
                    outMetadata.Type = static_cast<AssetType>(j["Type"].get<uint8_t>());
                } else if (j["Type"].is_string()) {
                    std::string tStr = j["Type"].get<std::string>();
                    if (tStr == "Blueprint") outMetadata.Type = AssetType::Blueprint;
                    else if (tStr == "Material") outMetadata.Type = AssetType::Material;
                    else if (tStr == "Texture2D") outMetadata.Type = AssetType::Texture2D;
                    else if (tStr == "Mesh") outMetadata.Type = AssetType::Mesh;
                    else if (tStr == "Shader") outMetadata.Type = AssetType::Shader;
                    else if (tStr == "UI") outMetadata.Type = AssetType::UI;
                    else if (tStr == "Animation") outMetadata.Type = AssetType::Animation;
                }
            }
            // Self-heal stale .fbx.meta files that cached Type=Mesh before companion .exanim existed
            if (outMetadata.Type == AssetType::Mesh && !outMetadata.FilePath.empty()) {
                const std::string resolvedCheck = VFS::Resolve(outMetadata.FilePath);
                const std::filesystem::path checkPath = !resolvedCheck.empty() ? std::filesystem::path(resolvedCheck) : std::filesystem::path(outMetadata.FilePath);
                if (DetermineAssetType(checkPath) == AssetType::Animation) {
                    outMetadata.Type = AssetType::Animation;
                }
            }
            if (j.contains("Tags")) outMetadata.Tags = j["Tags"].get<std::vector<std::string>>();
            if (j.contains("ThumbnailPath")) outMetadata.ThumbnailPath = j["ThumbnailPath"].get<std::string>();
            if (j.contains("SourceFilePath") && j["SourceFilePath"].is_string()) {
                outMetadata.SourceFilePath = j["SourceFilePath"].get<std::string>();
            }
            return true;
        } catch (...) {
            return false;
        }
    }

    void AssetRegistry::WriteMetadataToFile(const std::string& assetPath, const AssetMetadata& metadata) {
        // Never write a .meta file for a .meta file
        if (assetPath.ends_with(".meta") || assetPath.find(".meta.") != std::string::npos) {
            return;
        }

        bool isNative = IsNativeAsset(assetPath);
        // Do not write .meta files for non-asset types, unknown types, or shaders
        if (!isNative && (metadata.Type == AssetType::Unknown || metadata.Type == AssetType::Shader)) {
            return;
        }

        std::string writePath = isNative ? assetPath : (assetPath + ".meta");
        std::error_code ec;
        if (!std::filesystem::exists(writePath, ec)) {
            std::string resolvedWrite = VFS::Resolve(writePath);
            if (!resolvedWrite.empty()) {
                writePath = std::move(resolvedWrite);
            }
        }

        nlohmann::json j;
        if (std::filesystem::exists(writePath, ec)) {
            // Preserve existing native asset data or SmartAssetPipeline importer metadata (.meta)
            std::ifstream in(writePath);
            if (in.is_open()) {
                try {
                    in >> j;
                } catch (...) {}
                in.close();
            }
        }

        j["Handle"] = (uint64_t)metadata.Handle;
        j["Name"] = metadata.Name;
        j["Type"] = static_cast<uint8_t>(metadata.Type);
        j["Tags"] = metadata.Tags;
        std::string serializedThumb = metadata.ThumbnailPath;
        if (!serializedThumb.empty()) {
            const std::string projRoot = VFS::GetActiveProjectRoot();
            if (!projRoot.empty()) {
                std::error_code ec;
                std::filesystem::path normThumb = std::filesystem::path(serializedThumb).lexically_normal();
                std::filesystem::path normRoot = std::filesystem::path(projRoot).lexically_normal();
                if (normThumb.is_absolute()) {
                    std::filesystem::path rel = normThumb.lexically_relative(normRoot);
                    if (!rel.empty() && rel.native().find(L"..") != 0) {
                        serializedThumb = rel.generic_string();
                    }
                }
            } else {
                std::string virt = VFS::ToVirtualPath(serializedThumb);
                if (!virt.empty()) serializedThumb = virt;
            }
        }
        j["ThumbnailPath"] = serializedThumb;
        if (!metadata.SourceFilePath.empty()) {
            j["SourceFilePath"] = metadata.SourceFilePath;
        }

        std::ofstream out(writePath);
        if (out.is_open()) {
            out << j.dump(4);
            out.close();
        }
    }

    std::string AssetRegistry::CanonicalizePath(const std::string& path) {
        if (path.empty()) return "";
        // Store canonical VFS-relative paths (e.g. "enginecontent/...", "content/...") directly in AssetRegistry
        // so projects remain 100% portable across machines and Debug/Release build directories.
        std::string pathStr = VFS::ToVirtualPath(path);
        // Strip trailing slashes
        while (pathStr.length() > 1 && pathStr.back() == '/') {
            pathStr.pop_back();
        }
        return pathStr;
    }

    const char* AssetRegistry::GetAssetTypeDisplayName(AssetType type) {
        switch (type) {
            case AssetType::Texture2D:   return "Texture";
            case AssetType::TextureCube: return "Cube Texture";
            case AssetType::Texture3D:   return "3D Texture";
            case AssetType::Mesh:        return "Mesh";
            case AssetType::Shader:      return "Shader";
            case AssetType::Material:    return "Material";
            case AssetType::Blueprint:   return "Blueprint";
            case AssetType::Scriptable:  return "Script";
            case AssetType::UI:          return "UI Widget";
            case AssetType::Animation:   return "Animation";
            default:                     return "Asset";
        }
    }

    AssetReferenceUsage AssetRegistry::FindAssetReferences(AssetHandle handle, Scene* scene) {
        AssetReferenceUsage usage;
        if (handle == 0) return usage;

        usage.TargetHandle = handle;
        AssetMetadata targetMeta;
        if (GetAssetData(handle, targetMeta)) {
            usage.AssetPath = targetMeta.FilePath;
            usage.AssetName = targetMeta.Name;
            usage.Type = targetMeta.Type;
        } else {
            usage.AssetPath = AssetManager::GetPath(handle);
            usage.AssetName = std::filesystem::path(usage.AssetPath).stem().string();
        }

        // 1. Scene references
        if (!scene && Service<SceneManager>::IsRegistered()) {
            auto activeScene = Service<SceneManager>::Get().GetActiveScene();
            if (activeScene) scene = activeScene.get();
        }

        if (scene) {
            auto sceneRefs = scene->FindAssetReferences(handle);
            for (const auto& sr : sceneRefs) {
                usage.SceneReferences.push_back({
                    static_cast<uint32_t>(sr.EntityID),
                    sr.EntityName,
                    sr.ComponentName
                });
            }
        }

        // 2. Tracked dependents in AssetManager
        std::unordered_set<AssetHandle> visitedAssetDeps;
        const auto& dependents = AssetManager::GetDependents(handle);
        for (auto depHandle : dependents) {
            if (depHandle == handle || visitedAssetDeps.count(depHandle)) continue;
            visitedAssetDeps.insert(depHandle);

            AssetMetadata depMeta;
            if (GetAssetData(depHandle, depMeta)) {
                usage.AssetReferences.push_back({
                    depHandle,
                    depMeta.Name,
                    depMeta.FilePath,
                    depMeta.Type,
                    "Dependent Asset"
                });
            } else {
                std::string p = AssetManager::GetPath(depHandle);
                usage.AssetReferences.push_back({
                    depHandle,
                    std::filesystem::path(p).stem().string(),
                    p,
                    AssetType::Unknown,
                    "Dependent Asset"
                });
            }
        }

        // 3. Inspect loaded Material assets
        AssetManager::ForEachLoadedAsset([&](AssetHandle h, const Ref<Asset>& asset) {
            if (h == handle || visitedAssetDeps.count(h) || !asset) return;
            Ref<MaterialAsset> mat = asset.As<MaterialAsset>();
            if (mat) {
                if (mat->ParentMaterial == handle) {
                    visitedAssetDeps.insert(h);
                    AssetMetadata depMeta;
                    GetAssetData(h, depMeta);
                    usage.AssetReferences.push_back({
                        h,
                        depMeta.Name.empty() ? ("Material_" + std::to_string((uint64_t)h)) : depMeta.Name,
                        depMeta.FilePath,
                        AssetType::Material,
                        "Parent Material Instance"
                    });
                } else {
                    for (const auto& pair : mat->Data.Parameters) {
                        const auto& paramName = pair.first;
                        const auto& param = pair.second;
                        if (param.ParamType == MaterialParameter::Type::Texture && param.Texture == handle) {
                            visitedAssetDeps.insert(h);
                            AssetMetadata depMeta;
                            GetAssetData(h, depMeta);
                            usage.AssetReferences.push_back({
                                h,
                                depMeta.Name.empty() ? ("Material_" + std::to_string((uint64_t)h)) : depMeta.Name,
                                depMeta.FilePath,
                                AssetType::Material,
                                "Material Parameter (" + paramName + ")"
                            });
                            break;
                        }
                    }
                }
            }
        });

        return usage;
    }

    void AssetRegistry::ReplaceAssetReferences(AssetHandle oldHandle, AssetHandle newHandle, Scene* scene) {
        if (oldHandle == 0 || oldHandle == newHandle) return;

        // 1. Scene references
        if (!scene && Service<SceneManager>::IsRegistered()) {
            auto activeScene = Service<SceneManager>::Get().GetActiveScene();
            if (activeScene) scene = activeScene.get();
        }

        if (scene) {
            scene->ReplaceAssetReferences(oldHandle, newHandle);
        }

        // 2. Replace in loaded Material assets
        AssetManager::ForEachLoadedAsset([&](AssetHandle h, const Ref<Asset>& asset) {
            if (!asset) return;
            Ref<MaterialAsset> mat = asset.As<MaterialAsset>();
            if (mat) {
                bool changed = false;
                if (mat->ParentMaterial == oldHandle) {
                    mat->ParentMaterial = newHandle;
                    changed = true;
                }
                for (auto& pair : mat->Data.Parameters) {
                    auto& param = pair.second;
                    if (param.ParamType == MaterialParameter::Type::Texture && param.Texture == oldHandle) {
                        param.Texture = newHandle;
                        changed = true;
                    }
                }
                if (changed) {
                    AssetMetadata matMeta;
                    if (GetAssetData(h, matMeta) && !matMeta.FilePath.empty()) {
                        MaterialSerializer::Serialize(matMeta.FilePath, mat);
                    }
                }
            }
        });

        // 3. Update AssetManager dependencies
        const auto dependents = AssetManager::GetDependents(oldHandle);
        for (auto dep : dependents) {
            if (newHandle != 0) {
                AssetManager::AddDependency(dep, newHandle);
            }
        }
        AssetManager::ClearDependencies(oldHandle);

        ENG_CORE_INFO("AssetRegistry: Replaced all references to asset {} with {}", (uint64_t)oldHandle, (uint64_t)newHandle);
    }

    bool AssetRegistry::SafeDeleteAsset(AssetHandle handle, AssetHandle replacementHandle, Scene* scene) {
        if (handle == 0) return false;

        // 1. Lookup file path & metadata before any unregistration
        std::string filePath;
        AssetMetadata meta;
        if (GetAssetData(handle, meta)) {
            filePath = meta.FilePath;
        } else {
            filePath = AssetManager::GetPath(handle);
        }

        // 2. Replace references if replacement handle was provided
        if (replacementHandle != 0) {
            ReplaceAssetReferences(handle, replacementHandle, scene);
        }

        // 3. Delete cached thumbnail if present
        std::error_code ec;
        if (!meta.ThumbnailPath.empty() && std::filesystem::exists(meta.ThumbnailPath, ec)) {
            std::filesystem::remove(meta.ThumbnailPath, ec);
        }
        std::string canonicalCache = GetThumbnailCachePath(handle);
        if (!canonicalCache.empty() && std::filesystem::exists(canonicalCache, ec)) {
            std::filesystem::remove(canonicalCache, ec);
        }
        std::string defaultCache = "cache/thumbnails/" + std::to_string((uint64_t)handle) + ".png";
        if (std::filesystem::exists(defaultCache, ec)) {
            std::filesystem::remove(defaultCache, ec);
        }
        std::string root = VFS::GetActiveProjectRoot();
        if (!root.empty()) {
            std::filesystem::path legacyProjCache = std::filesystem::path(root) / "cache" / "thumbnails" / (std::to_string((uint64_t)handle) + ".png");
            if (std::filesystem::exists(legacyProjCache, ec)) {
                std::filesystem::remove(legacyProjCache, ec);
            }
        }

        // 4. Unregister from AssetRegistry first so no callbacks re-serialize metadata
        UnregisterAsset(handle);

        // 5. Remove physical files from disk
        if (!filePath.empty()) {
            std::filesystem::remove(filePath, ec);
            std::filesystem::remove(filePath + ".meta", ec);
        }

        // 6. Evict from AssetManager
        AssetManager::RemoveAsset(handle);

        ENG_CORE_INFO("AssetRegistry: Safe-deleted asset {} ('{}')", (uint64_t)handle, filePath);
        return true;
    }

}
