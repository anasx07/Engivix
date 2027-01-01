#pragma once

#include "Engivix/Core.h"
#include <string>
#include <vector>
#include <unordered_set>
#include <filesystem>
#include <functional>
#include <cstdint>

namespace Engivix {

    struct ENG_EDITOR_SUPPORT_API BuildStripStats {
        size_t TotalAssets = 0;
        size_t RetainedAssets = 0;
        size_t PrunedAssets = 0;
        uint64_t TotalBytes = 0;
        uint64_t RetainedBytes = 0;
        uint64_t PrunedBytes = 0;
        std::vector<std::string> RetainedAssetPaths;
        std::vector<std::string> PrunedAssetPaths;
        std::vector<std::string> MissingReferences;
    };

    class ENG_EDITOR_SUPPORT_API SmartBuildStripper {
    public:
        using ProgressCallback = std::function<void(float progress, const std::string& currentStage, const std::string& currentAsset)>;

        /**
         * Analyzes reachable dependencies starting from the project's startup level and project settings.
         * Returns statistics and lists of retained and pruned assets.
         */
        static BuildStripStats AnalyzeDependencies(
            const std::filesystem::path& projectDir,
            const std::string& startupLevelPath = ""
        );

        /**
         * Strips unused assets from Content and stages only reachable assets into targetContentDir.
         * Generates BuildManifest.json containing strip statistics.
         */
        static BuildStripStats StripAndStageContent(
            const std::filesystem::path& projectDir,
            const std::filesystem::path& targetContentDir,
            const std::string& startupLevelPath = "",
            ProgressCallback onProgress = nullptr
        );

        /**
         * Returns true if a path relative to EngineContent belongs to editor-only / AI tool directories
         * (e.g., Templates, models/AI, Scripts/Kimodo, model checkpoints) that must never ship in games.
         */
        static bool IsEditorOnlyEngineContentPath(const std::string& relativePath);

        /**
         * Analyzes EngineContent files against core runtime requirements and project references.
         */
        static BuildStripStats AnalyzeEngineContentDependencies(
            const std::filesystem::path& projectDir,
            const std::filesystem::path& srcEngineContentDir,
            const std::string& startupLevelPath = ""
        );

        /**
         * Strips editor-only and unreferenced EngineContent assets, staging only required runtime
         * EngineContent into targetEngineContentDir and removing stale pruned files if present.
         */
        static BuildStripStats StripAndStageEngineContent(
            const std::filesystem::path& projectDir,
            const std::filesystem::path& srcEngineContentDir,
            const std::filesystem::path& targetEngineContentDir,
            const std::string& startupLevelPath = "",
            ProgressCallback onProgress = nullptr
        );

        /**
         * Helper to find all direct and indirect asset references in a level (.exlvl or .scene file).
         */
        static void ExtractReferencesFromLevel(
            const std::filesystem::path& levelFilePath,
            std::unordered_set<std::string>& outReferencedPaths,
            std::unordered_set<uint64_t>& outReferencedHandles
        );

        /**
         * Helper to find all direct texture and shader references in a material (.exmat file).
         */
        static void ExtractReferencesFromMaterial(
            const std::filesystem::path& materialFilePath,
            std::unordered_set<std::string>& outReferencedPaths,
            std::unordered_set<uint64_t>& outReferencedHandles
        );

        /**
         * Helper to find all asset references in a blueprint (.exbp or .blueprint file).
         */
        static void ExtractReferencesFromBlueprint(
            const std::filesystem::path& blueprintFilePath,
            std::unordered_set<std::string>& outReferencedPaths,
            std::unordered_set<uint64_t>& outReferencedHandles
        );
    };

} // namespace Engivix
