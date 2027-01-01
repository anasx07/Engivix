#pragma once
#include "Engivix/Core.h"
#include "Engivix/Core/AssetManager.h"
#include <string>
#include <vector>
#include <unordered_map>
#include <mutex>
#include <future>

namespace Engivix {

    class Scene;

    struct ENGIVIX_API AssetReferenceUsage {
        AssetHandle TargetHandle = 0;
        std::string AssetPath;
        std::string AssetName;
        AssetType Type = AssetType::Unknown;

        struct SceneRef {
            uint32_t EntityID = 0;
            std::string EntityName;
            std::string ComponentName;
        };
        std::vector<SceneRef> SceneReferences;

        struct AssetRef {
            AssetHandle Handle = 0;
            std::string AssetName;
            std::string AssetPath;
            AssetType Type = AssetType::Unknown;
            std::string Relationship;
        };
        std::vector<AssetRef> AssetReferences;

        [[nodiscard]] size_t GetTotalCount() const {
            return SceneReferences.size() + AssetReferences.size();
        }
        [[nodiscard]] bool HasReferences() const {
            return GetTotalCount() > 0;
        }
    };

    struct ENGIVIX_API AssetMetadata {
        AssetHandle Handle = 0;
        std::string Name;
        std::string FilePath;
        AssetType Type = AssetType::Unknown;
        std::vector<std::string> Tags;
        std::string ThumbnailPath;
        std::string SourceFilePath;
    };

    class ENGIVIX_API AssetRegistry {
    public:
        static void Initialize();
        static void Shutdown();

        // Asynchronously scans a directory (and all subdirectories) for assets
        static std::future<void> ScanDirectoryAsync(const std::string& path);
        static void ScanDirectory(const std::string& path);
        static void ScanVFSDirectory(const std::string& virtualRoot);

        // Get asset metadata
        static bool GetAssetData(AssetHandle handle, AssetMetadata& outMetadata);
        static bool GetAssetData(const std::string& path, AssetMetadata& outMetadata);
        static AssetHandle GetHandleFromPath(const std::string& path);

        static std::vector<AssetMetadata> GetAssetsOfType(AssetType type);
        static std::vector<AssetMetadata> GetAssetsInDirectory(const std::string& directoryPath);
        static std::unordered_map<AssetHandle, AssetMetadata> GetRegistryMap();

        static void RegisterAsset(const AssetMetadata& metadata);
        static void UnregisterAsset(AssetHandle handle);
        static size_t ClearProjectAssets(const std::string& projectRoot = "");
        static bool IsProjectAssetPath(const std::string& path, const std::string& projectRoot = "");
        static void OnAssetMoved(const std::string& oldPath, const std::string& newPath);

        // Reference Queries and Safe Asset Deletion
        static AssetReferenceUsage FindAssetReferences(AssetHandle handle, Scene* scene = nullptr);
        static void ReplaceAssetReferences(AssetHandle oldHandle, AssetHandle newHandle, Scene* scene = nullptr);
        static bool SafeDeleteAsset(AssetHandle handle, AssetHandle replacementHandle = 0, Scene* scene = nullptr);
        static const char* GetAssetTypeDisplayName(AssetType type);
        // Returns true if filePath is a raw authoring source (.fbx/.obj/.gltf/.glb) that
        // already has a cooked engine companion (.exmesh/.exanim) or lives in an Animations folder.
        static bool IsRawSourceWithCookedCompanion(const std::filesystem::path& filePath);

        using FOnThumbnailInvalidated = std::function<void(const std::string&)>;
        static void SetThumbnailInvalidatedCallback(FOnThumbnailInvalidated cb);
        static void InvalidateThumbnail(const std::string& path);

        // Thumbnail Storage & Resolution Helpers
        static std::string GetThumbnailCacheDirectory();
        static std::string GetThumbnailCachePath(AssetHandle handle);
        static bool HasCachedThumbnail(AssetHandle handle, std::string* outPath = nullptr);
        static std::string ResolveThumbnailPath(AssetHandle handle, const std::string& preferredPath = "");

        // Helper to load or write .meta file
        static bool ReadMetadataFromFile(const std::string& assetPath, AssetMetadata& outMetadata);
        static void WriteMetadataToFile(const std::string& assetPath, const AssetMetadata& metadata);
        static std::string CanonicalizePath(const std::string& path);
        static AssetType DetermineAssetType(const std::filesystem::path& filePath);

    private:
        static void ScanDirectoryInternal(const std::string& path);
        static void ProcessFile(const std::filesystem::path& filePath);

        static std::unordered_map<AssetHandle, AssetMetadata> s_Registry;
        static std::unordered_map<std::string, AssetHandle> s_PathToHandleMap;
        static std::recursive_mutex s_Mutex;
        static bool s_Initialized;
    };

}
