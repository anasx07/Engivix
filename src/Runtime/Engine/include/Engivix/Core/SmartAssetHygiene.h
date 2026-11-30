#pragma once

#include "Engivix/Core.h"
#include "Engivix/Core/Asset.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include <string>
#include <vector>
#include <functional>

namespace Engivix {

    struct ENGIVIX_API AssetUsageInfo {
        AssetHandle Handle = 0;
        std::string FilePath;
        std::string AssetName;
        AssetType Type = AssetType::Unknown;
        std::vector<std::string> ReferencingFiles;     // Disk files (.scene, .exmat, .exbp, .exprefab, etc.)
        std::vector<std::string> ActiveSceneEntities;  // In-memory active scene entities
        
        size_t TotalReferenceCount() const { return ReferencingFiles.size() + ActiveSceneEntities.size(); }
        bool IsUsed() const { return TotalReferenceCount() > 0; }
    };

    struct ENGIVIX_API OrphanAssetInfo {
        AssetHandle Handle = 0;
        std::string FilePath;
        std::string AssetName;
        AssetType Type = AssetType::Unknown;
        uint64_t FileSizeBytes = 0;
    };

    struct ENGIVIX_API AssetHygieneAuditResult {
        std::vector<OrphanAssetInfo> OrphanAssets;
        std::vector<std::pair<std::string, std::string>> BrokenReferences; // <AssetPath, MissingDependencyPath>
        uint64_t TotalOrphanSizeBytes = 0;
    };

    class ENGIVIX_API SmartAssetHygiene {
    public:
        // Analyzes all usages and references of an asset across active scene, disk files, and AssetManager
        static AssetUsageInfo FindAssetUsages(AssetHandle handle, const std::string& filePath);

        // Replaces all references from oldAsset to newAsset across active scene, in-memory materials, and disk files
        static bool ReplaceAssetReferences(AssetHandle oldHandle, const std::string& oldPath, 
                                            AssetHandle newHandle, const std::string& newPath);

        // Finds all orphan assets in the project (assets with 0 references from any scene, material, or script)
        static AssetHygieneAuditResult AuditProjectAssets();

        // Moves a list of orphan assets to a target directory (e.g. Assets/_Unused/)
        static size_t MoveOrphansToFolder(const std::vector<std::string>& orphanPaths, const std::string& targetFolder);

        // Permanently purges a list of orphan assets from disk and registries
        static size_t PurgeOrphanAssets(const std::vector<std::string>& orphanPaths);

        // UI Dialog: Safe Delete prompt or Redirector dialog
        static void ShowSafeDeleteDialog(const std::string& assetPath, std::function<void(bool deleted)> onComplete = nullptr);

        // UI Dialog: 1-Click Unused Assets Cleaner (Audit & Purge)
        static void ShowUnusedAssetsCleanerModal(std::function<void()> onComplete = nullptr);

        // Helper: format bytes into human readable format (KB, MB, GB)
        static std::string FormatBytes(uint64_t bytes);
    };

} // namespace Engivix
