#include "Engivix/EditorSupport/SmartBuildStripper.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/Log.h"
#include <nlohmann/json.hpp>
#include <fstream>
#include <queue>
#include <algorithm>
#include <cctype>

namespace Engivix {

    using json = nlohmann::json;

    namespace {
        std::string NormalizePath(const std::string& pathStr) {
            std::string result = pathStr;
            std::replace(result.begin(), result.end(), '\\', '/');
            while (!result.empty() && (result.back() == ' ' || result.back() == '\t' || result.back() == '\r' || result.back() == '\n')) {
                result.pop_back();
            }
            return result;
        }

        std::string ToLower(std::string str) {
            std::transform(str.begin(), str.end(), str.begin(), [](unsigned char c) { return (char)std::tolower(c); });
            return str;
        }

        bool HasAssetExtension(const std::string& path) {
            std::string ext = ToLower(std::filesystem::path(path).extension().string());
            return ext == ".exlvl" || ext == ".scene" || ext == ".exmat" || ext == ".exbp" ||
                   ext == ".blueprint" || ext == ".png" || ext == ".jpg" || ext == ".jpeg" ||
                   ext == ".tga" || ext == ".bmp" || ext == ".dds" || ext == ".webp" || ext == ".hdr" ||
                   ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".exmesh" || ext == ".exprefab" ||
                   ext == ".exskel" || ext == ".exphysasset" || ext == ".wav" || ext == ".mp3" ||
                   ext == ".ogg" || ext == ".lua" || ext == ".exsh" || ext == ".ttf" || ext == ".otf" ||
                   ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui" ||
                   ext == ".exanim" || ext == ".exvat" || ext == ".excue" || ext == ".bvh" || ext == ".hlsl" || ext == ".hlsli";
        }

        void TraverseJsonForReferences(
            const json& j,
            std::unordered_set<std::string>& outPaths,
            std::unordered_set<uint64_t>& outHandles
        ) {
            if (j.is_string()) {
                std::string val = j.get<std::string>();
                if (!val.empty() && HasAssetExtension(val)) {
                    outPaths.insert(NormalizePath(val));
                }
            } else if (j.is_number_integer() || j.is_number_unsigned()) {
                uint64_t handle = j.get<uint64_t>();
                if (handle > 1000) { // Asset handles are typically large 64-bit non-zero IDs
                    outHandles.insert(handle);
                }
            } else if (j.is_object()) {
                for (auto it = j.begin(); it != j.end(); ++it) {
                    const std::string& key = it.key();
                    if (it.value().is_string()) {
                        std::string val = it.value().get<std::string>();
                        if (!val.empty()) {
                            if (key == "MeshPath" || key == "SkeletalMeshPath" ||
                                key == "MaterialPath" || key == "ParentMaterial" || key == "TexturePath" ||
                                key == "BlueprintPath" || key == "SoundPath" ||
                                key == "AnimationPath" || key == "TargetAnimationPath" ||
                                key == "ScriptName" || key == "ScriptPath" ||
                                key == "value" || HasAssetExtension(val)) {
                                outPaths.insert(NormalizePath(val));
                            }
                        }
                    } else if (it.value().is_number_integer() || it.value().is_number_unsigned()) {
                        const bool isTypedTextureValue = (key == "value" && j.value("type", "") == "Texture");
                        if (key == "MeshHandle" || key == "MaterialHandle" || key == "ParentMaterialHandle" ||
                            key == "TextureHandle" || key == "BlueprintHandle" || key == "ShaderHandle" ||
                            isTypedTextureValue) {
                            uint64_t handle = it.value().get<uint64_t>();
                            if (handle > 1000) outHandles.insert(handle);
                        }
                    } else if (it.value().is_array()) {
                        const bool isHandleArray = (key == "MaterialHandles" || key == "LODHandles" ||
                                                    key == "Materials" || key == "LODMeshes");
                        for (const auto& item : it.value()) {
                            if (item.is_string() && !item.get<std::string>().empty()) {
                                if (HasAssetExtension(item.get<std::string>()) || key == "MaterialPaths" || key == "LODPaths") {
                                    outPaths.insert(NormalizePath(item.get<std::string>()));
                                }
                            } else if (isHandleArray && (item.is_number_integer() || item.is_number_unsigned())) {
                                uint64_t handle = item.get<uint64_t>();
                                if (handle > 1000) outHandles.insert(handle);
                            } else if (item.is_object() || item.is_array()) {
                                TraverseJsonForReferences(item, outPaths, outHandles);
                            }
                        }
                    } else if (it.value().is_object()) {
                        TraverseJsonForReferences(it.value(), outPaths, outHandles);
                    }
                }
            } else if (j.is_array()) {
                for (const auto& item : j) {
                    TraverseJsonForReferences(item, outPaths, outHandles);
                }
            }
        }

        void ScanTextFileForReferences(
            const std::filesystem::path& filePath,
            const std::unordered_map<std::string, std::filesystem::path>& relativePathMap,
            const std::unordered_map<std::string, std::filesystem::path>& filenameMap,
            std::unordered_set<std::string>& outDiscoveredPaths
        ) {
            try {
                std::ifstream f(filePath);
                if (!f.is_open()) return;
                std::string line;
                while (std::getline(f, line)) {
                    std::string lowerLine = ToLower(line);
                    std::replace(lowerLine.begin(), lowerLine.end(), '\\', '/');
                    for (const auto& [relLower, targetRel] : relativePathMap) {
                        if (!relLower.empty() && lowerLine.find(relLower) != std::string::npos) {
                            outDiscoveredPaths.insert(targetRel.generic_string());
                        }
                    }
                    for (const auto& [fnameLower, targetRel] : filenameMap) {
                        if (!fnameLower.empty() && lowerLine.find(fnameLower) != std::string::npos) {
                            outDiscoveredPaths.insert(fnameLower);
                        }
                    }
                }
            } catch (...) {}
        }

        bool CopyFileIfChanged(const std::filesystem::path& src, const std::filesystem::path& dst) {
            std::filesystem::create_directories(dst.parent_path());
            bool needCopy = true;
            if (std::filesystem::exists(dst)) {
                std::error_code ec1, ec2;
                auto tSrc = std::filesystem::last_write_time(src, ec1);
                auto tDst = std::filesystem::last_write_time(dst, ec2);
                auto sSrc = std::filesystem::file_size(src, ec1);
                auto sDst = std::filesystem::file_size(dst, ec2);
                if (!ec1 && !ec2 && tSrc <= tDst && sSrc == sDst) {
                    needCopy = false;
                }
            }
            if (needCopy) {
                std::filesystem::copy_file(src, dst, std::filesystem::copy_options::overwrite_existing);
            }
            return needCopy;
        }

        void SyncRemoveUnretainedFiles(
            const std::filesystem::path& targetDir,
            const std::unordered_set<std::string>& retainedLowerRelPaths
        ) {
            if (!std::filesystem::exists(targetDir)) return;
            std::error_code ec;
            std::vector<std::filesystem::path> filesToDelete;
            std::vector<std::filesystem::path> dirs;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(targetDir, ec)) {
                if (ec) break;
                if (entry.is_regular_file(ec)) {
                    auto rel = std::filesystem::relative(entry.path(), targetDir, ec);
                    if (!ec) {
                        std::string key = ToLower(NormalizePath(rel.generic_string()));
                        if (retainedLowerRelPaths.count(key) == 0) {
                            filesToDelete.push_back(entry.path());
                        }
                    }
                } else if (entry.is_directory(ec)) {
                    dirs.push_back(entry.path());
                }
            }
            for (const auto& p : filesToDelete) {
                std::filesystem::remove(p, ec);
            }
            // Remove empty directories deepest-first
            std::sort(dirs.begin(), dirs.end(), [](const auto& a, const auto& b) {
                return a.generic_string().size() > b.generic_string().size();
            });
            for (const auto& d : dirs) {
                if (std::filesystem::is_empty(d, ec) && !ec) {
                    std::filesystem::remove(d, ec);
                }
            }
        }

        void CollectAssetReferencesFromFile(
            const std::filesystem::path& filePath,
            const std::unordered_map<std::string, std::filesystem::path>& relativePathMap,
            const std::unordered_map<std::string, std::filesystem::path>& filenameMap,
            std::unordered_set<std::string>& outDiscoveredPaths,
            std::unordered_set<uint64_t>& outDiscoveredHandles
        ) {
            std::string ext = ToLower(filePath.extension().string());
            if (ext == ".exlvl" || ext == ".scene") {
                SmartBuildStripper::ExtractReferencesFromLevel(filePath, outDiscoveredPaths, outDiscoveredHandles);
            } else if (ext == ".exmat") {
                SmartBuildStripper::ExtractReferencesFromMaterial(filePath, outDiscoveredPaths, outDiscoveredHandles);
            } else if (ext == ".exbp" || ext == ".blueprint") {
                SmartBuildStripper::ExtractReferencesFromBlueprint(filePath, outDiscoveredPaths, outDiscoveredHandles);
            } else if (ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui" || ext == ".exproj" || ext == ".json") {
                SmartBuildStripper::ExtractReferencesFromLevel(filePath, outDiscoveredPaths, outDiscoveredHandles);
                ScanTextFileForReferences(filePath, relativePathMap, filenameMap, outDiscoveredPaths);
            } else if (ext == ".lua") {
                ScanTextFileForReferences(filePath, relativePathMap, filenameMap, outDiscoveredPaths);
            }
        }

        void ResolveAssetHandlesToPaths(
            const std::unordered_set<uint64_t>& handles,
            const std::unordered_map<uint64_t, std::filesystem::path>& localHandleMap,
            std::unordered_set<std::string>& outPaths,
            std::vector<std::string>* outMissingRefs = nullptr,
            const std::string& sourceContext = ""
        ) {
            for (uint64_t h : handles) {
                if (h == 0) continue;
                AssetMetadata meta;
                if (AssetRegistry::GetAssetData(static_cast<AssetHandle>(h), meta) && !meta.FilePath.empty()) {
                    outPaths.insert(meta.FilePath);
                    continue;
                }
                auto localIt = localHandleMap.find(h);
                if (localIt != localHandleMap.end()) {
                    outPaths.insert(NormalizePath(localIt->second.generic_string()));
                    continue;
                }
                if (outMissingRefs) {
                    std::string entry = "Handle:" + std::to_string(h);
                    if (!sourceContext.empty()) entry += " (referenced by " + sourceContext + ")";
                    outMissingRefs->push_back(entry);
                }
            }
        }

        bool StartsWithSegment(const std::string& lowerRel, const std::string& prefix) {
            return lowerRel == prefix || (lowerRel.size() > prefix.size() && lowerRel.compare(0, prefix.size(), prefix) == 0 && lowerRel[prefix.size()] == '/');
        }

        void StageRetainedAndWriteManifest(
            const std::filesystem::path& srcRootDir,
            const std::filesystem::path& targetDir,
            const std::filesystem::path& manifestPath,
            const std::string& startupLevelPath,
            const std::string& stageLabel,
            const std::string& completeTitle,
            const BuildStripStats& stats,
            const SmartBuildStripper::ProgressCallback& onProgress
        ) {
            std::filesystem::create_directories(targetDir);

            std::unordered_set<std::string> retainedLowerSet;
            retainedLowerSet.reserve(stats.RetainedAssetPaths.size());
            for (const auto& relPathStr : stats.RetainedAssetPaths) {
                retainedLowerSet.insert(ToLower(NormalizePath(relPathStr)));
            }
            SyncRemoveUnretainedFiles(targetDir, retainedLowerSet);

            size_t copied = 0;
            size_t total = stats.RetainedAssetPaths.size();

            for (const auto& relPathStr : stats.RetainedAssetPaths) {
                std::filesystem::path src = srcRootDir / relPathStr;
                std::filesystem::path dst = targetDir / relPathStr;

                try {
                    CopyFileIfChanged(src, dst);
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("SmartBuildStripper: Error copying '{}' -> '{}': {}", src.string(), dst.string(), e.what());
                }

                copied++;
                if (onProgress && total > 0) {
                    float p = 0.10f + 0.85f * ((float)copied / (float)total);
                    onProgress(p, stageLabel, std::filesystem::path(relPathStr).filename().string());
                }
            }

            try {
                json manifest;
                manifest["StartupLevel"] = startupLevelPath;
                manifest["TotalAssets"] = stats.TotalAssets;
                manifest["RetainedAssets"] = stats.RetainedAssets;
                manifest["PrunedAssets"] = stats.PrunedAssets;
                manifest["TotalBytes"] = stats.TotalBytes;
                manifest["RetainedBytes"] = stats.RetainedBytes;
                manifest["PrunedBytes"] = stats.PrunedBytes;
                manifest["SavedMegabytes"] = (double)stats.PrunedBytes / (1024.0 * 1024.0);
                manifest["RetainedAssetPaths"] = stats.RetainedAssetPaths;
                manifest["PrunedAssetPaths"] = stats.PrunedAssetPaths;
                if (!stats.MissingReferences.empty()) {
                    manifest["MissingReferences"] = stats.MissingReferences;
                    ENG_CORE_WARN("SmartBuildStripper: {} broken/missing asset reference(s) detected during cook! Check BuildManifest.json.",
                                  stats.MissingReferences.size());
                }

                std::ofstream mOut(manifestPath);
                if (mOut.is_open()) {
                    mOut << manifest.dump(4);
                }
            } catch (...) {}

            if (onProgress) onProgress(1.0f, completeTitle, "Pruned " + std::to_string(stats.PrunedAssets) + " unused assets");
        }
    }

    void SmartBuildStripper::ExtractReferencesFromLevel(
        const std::filesystem::path& levelFilePath,
        std::unordered_set<std::string>& outReferencedPaths,
        std::unordered_set<uint64_t>& outReferencedHandles
    ) {
        if (!std::filesystem::exists(levelFilePath)) return;
        try {
            std::ifstream file(levelFilePath);
            if (!file.is_open()) return;
            json j;
            file >> j;
            TraverseJsonForReferences(j, outReferencedPaths, outReferencedHandles);
        } catch (...) {}
    }

    void SmartBuildStripper::ExtractReferencesFromMaterial(
        const std::filesystem::path& materialFilePath,
        std::unordered_set<std::string>& outReferencedPaths,
        std::unordered_set<uint64_t>& outReferencedHandles
    ) {
        if (!std::filesystem::exists(materialFilePath)) return;
        try {
            std::ifstream file(materialFilePath);
            if (!file.is_open()) return;
            json j;
            file >> j;
            TraverseJsonForReferences(j, outReferencedPaths, outReferencedHandles);
        } catch (...) {}
    }

    void SmartBuildStripper::ExtractReferencesFromBlueprint(
        const std::filesystem::path& blueprintFilePath,
        std::unordered_set<std::string>& outReferencedPaths,
        std::unordered_set<uint64_t>& outReferencedHandles
    ) {
        if (!std::filesystem::exists(blueprintFilePath)) return;
        try {
            std::ifstream file(blueprintFilePath);
            if (!file.is_open()) return;
            json j;
            file >> j;
            TraverseJsonForReferences(j, outReferencedPaths, outReferencedHandles);
        } catch (...) {}
    }

    BuildStripStats SmartBuildStripper::AnalyzeDependencies(
        const std::filesystem::path& projectDir,
        const std::string& startupLevelPath
    ) {
        BuildStripStats stats;
        std::filesystem::path contentDir = projectDir / "Content";
        if (!std::filesystem::exists(contentDir)) {
            return stats;
        }

        // Map of lowercase relative path and filename to canonical relative path in Content
        std::unordered_map<std::string, std::filesystem::path> relativePathMap;
        std::unordered_map<std::string, std::filesystem::path> filenameMap;
        std::vector<std::filesystem::path> allContentFiles;

        for (const auto& entry : std::filesystem::recursive_directory_iterator(contentDir)) {
            if (entry.is_regular_file()) {
                auto rel = std::filesystem::relative(entry.path(), contentDir);
                std::string relStr = NormalizePath(rel.generic_string());
                std::string filenameStr = entry.path().filename().generic_string();

                relativePathMap[ToLower(relStr)] = rel;
                filenameMap[ToLower(filenameStr)] = rel;
                allContentFiles.push_back(rel);

                std::error_code ec;
                uint64_t sz = std::filesystem::file_size(entry.path(), ec);
                stats.TotalBytes += sz;
                stats.TotalAssets++;
            }
        }

        // Helper to resolve an arbitrary path string to a relative path inside Content
        auto resolveToContentRel = [&](const std::string& raw) -> std::filesystem::path {
            std::string cleaned = NormalizePath(raw);
            if (cleaned.empty()) return {};

            // Strip prefix if contains "Content/"
            std::string lower = ToLower(cleaned);
            auto posContent = lower.find("content/");
            if (posContent != std::string::npos) {
                std::string sub = lower.substr(posContent + 8);
                auto it = relativePathMap.find(sub);
                if (it != relativePathMap.end()) return it->second;
            }

            // Direct check in relative path map
            auto itRel = relativePathMap.find(lower);
            if (itRel != relativePathMap.end()) return itRel->second;

            // Filename check
            std::string fname = ToLower(std::filesystem::path(cleaned).filename().generic_string());
            auto itName = filenameMap.find(fname);
            if (itName != filenameMap.end()) return itName->second;

            return {};
        };

        // Assets that must be kept
        std::unordered_set<std::string> reachableRelativePaths;
        std::queue<std::filesystem::path> pendingQueue;

        // 1. Seed roots: Startup Level(s)
        std::filesystem::path startupRel;
        if (!startupLevelPath.empty()) {
            startupRel = resolveToContentRel(startupLevelPath);
        }

        if (!startupRel.empty()) {
            pendingQueue.push(startupRel);
            reachableRelativePaths.insert(NormalizePath(startupRel.generic_string()));
        } else {
            // If no specific startup level given, look for any .exlvl or .scene file as root
            for (const auto& rel : allContentFiles) {
                std::string ext = ToLower(rel.extension().string());
                if (ext == ".exlvl" || ext == ".scene") {
                    pendingQueue.push(rel);
                    reachableRelativePaths.insert(NormalizePath(rel.generic_string()));
                }
            }
        }

        // 2. Always keep Lua scripts, Fonts, and config files in Content
        for (const auto& rel : allContentFiles) {
            std::string ext = ToLower(rel.extension().string());
            if (ext == ".lua" || ext == ".ttf" || ext == ".otf" || ext == ".json" || ext == ".ini" || ext == ".excfg") {
                if (reachableRelativePaths.insert(NormalizePath(rel.generic_string())).second) {
                    pendingQueue.push(rel);
                }
            }
        }

        // Build a local Handle -> relative asset path map from .meta files so CLI tools (EngivixProjectTool)
        // resolve handle-only references (e.g. MaterialInstance texture parameters) without requiring prior Editor scan.
        std::unordered_map<uint64_t, std::filesystem::path> localHandleMap;
        for (const auto& rel : allContentFiles) {
            std::string relStr = NormalizePath(rel.generic_string());
            std::string lowerRel = ToLower(relStr);
            if (lowerRel.size() > 5 && lowerRel.ends_with(".meta")) {
                std::string targetKey = lowerRel.substr(0, lowerRel.size() - 5);
                auto targetIt = relativePathMap.find(targetKey);
                if (targetIt != relativePathMap.end()) {
                    try {
                        std::ifstream mf(contentDir / rel);
                        if (mf.is_open()) {
                            json mj;
                            mf >> mj;
                            uint64_t h = 0;
                            if (mj.contains("Handle")) {
                                if (mj["Handle"].is_number_unsigned() || mj["Handle"].is_number_integer()) h = mj["Handle"].get<uint64_t>();
                                else if (mj["Handle"].is_string()) h = std::stoull(mj["Handle"].get<std::string>());
                            }
                            if (h != 0) localHandleMap[h] = targetIt->second;
                        }
                    } catch (...) {}
                }
            }
        }

        // 3. BFS Dependency Traversal
        auto enqueueContentRefsFromFile = [&](const std::filesystem::path& filePath) {
            std::unordered_set<std::string> discoveredPaths;
            std::unordered_set<uint64_t> discoveredHandles;
            CollectAssetReferencesFromFile(filePath, relativePathMap, filenameMap, discoveredPaths, discoveredHandles);
            std::string ext = ToLower(filePath.extension().string());
            std::vector<std::string>* missingTarget = (ext == ".exmat") ? &stats.MissingReferences : nullptr;
            std::string ctx = filePath.filename().string();
            ResolveAssetHandlesToPaths(discoveredHandles, localHandleMap, discoveredPaths, missingTarget, ctx);
            for (const auto& p : discoveredPaths) {
                std::filesystem::path resolvedRel = resolveToContentRel(p);
                if (!resolvedRel.empty()) {
                    std::string key = NormalizePath(resolvedRel.generic_string());
                    if (reachableRelativePaths.insert(key).second) {
                        pendingQueue.push(resolvedRel);
                    }
                }
            }
        };

        // Also scan top-level project Scripts/ folder (e.g. Scripts/MainMenu.lua loading Levels)
        std::filesystem::path scriptsDir = projectDir / "Scripts";
        if (std::filesystem::exists(scriptsDir)) {
            std::error_code ec;
            for (const auto& entry : std::filesystem::recursive_directory_iterator(scriptsDir, ec)) {
                if (ec) break;
                if (entry.is_regular_file(ec)) {
                    std::string ext = ToLower(entry.path().extension().string());
                    if (ext == ".lua" || ext == ".json") {
                        enqueueContentRefsFromFile(entry.path());
                    }
                }
            }
        }

        while (!pendingQueue.empty()) {
            std::filesystem::path currentRel = pendingQueue.front();
            pendingQueue.pop();
            enqueueContentRefsFromFile(contentDir / currentRel);
        }

        // 3.5. Retain cooked companions for reachable source assets + sidecar .meta files
        std::vector<std::string> reachableSnapshot(reachableRelativePaths.begin(), reachableRelativePaths.end());
        for (const auto& relStr : reachableSnapshot) {
            std::string lowerRel = ToLower(relStr);
            if (lowerRel.ends_with(".png") || lowerRel.ends_with(".jpg") || lowerRel.ends_with(".jpeg") ||
                lowerRel.ends_with(".tga") || lowerRel.ends_with(".bmp")) {
                std::string ddsKey = ToLower(NormalizePath(std::filesystem::path(relStr).replace_extension(".dds").generic_string()));
                auto ddsIt = relativePathMap.find(ddsKey);
                if (ddsIt != relativePathMap.end()) {
                    reachableRelativePaths.insert(NormalizePath(ddsIt->second.generic_string()));
                }
            }

            // Shipping exclusion: raw authoring sources (.fbx/.obj/.gltf/.glb) that already have a
            // cooked engine companion (.exmesh/.exanim) or sit in an Animations folder are excluded
            // from Shipping builds. Ensure any referenced raw source's cooked companion is retained.
            const std::filesystem::path relFs(relStr);
            const std::string stemLower = ToLower(relFs.stem().string());
            const std::filesystem::path parentFs = relFs.parent_path();
            if (lowerRel.ends_with(".fbx") || lowerRel.ends_with(".obj") ||
                lowerRel.ends_with(".gltf") || lowerRel.ends_with(".glb")) {
                auto tryRetain = [&](const std::filesystem::path& candidate) {
                    std::string key = ToLower(NormalizePath(candidate.generic_string()));
                    auto it = relativePathMap.find(key);
                    if (it != relativePathMap.end()) {
                        reachableRelativePaths.insert(NormalizePath(it->second.generic_string()));
                    }
                };
                tryRetain(parentFs / (stemLower + ".exmesh"));
                tryRetain(parentFs / "Models" / (stemLower + ".exmesh"));
                tryRetain(parentFs / (stemLower + ".exanim"));
                tryRetain(parentFs / "Animations" / (stemLower + ".exanim"));
                tryRetain(parentFs / (stemLower + ".exskel"));
                tryRetain(parentFs / "Skeletons" / (stemLower + ".exskel"));
            }

            // Mesh cooking writes the native EXMH payload as a sibling named <source>.cooked.
            if (lowerRel.ends_with(".obj") || lowerRel.ends_with(".fbx") || lowerRel.ends_with(".gltf") ||
                lowerRel.ends_with(".glb") || lowerRel.ends_with(".dae") || lowerRel.ends_with(".3ds") ||
                lowerRel.ends_with(".ply") || lowerRel.ends_with(".stl") || lowerRel.ends_with(".x") ||
                lowerRel.ends_with(".blend") || lowerRel.ends_with(".exmesh")) {
                std::string cookedKey = ToLower(NormalizePath(relStr + ".cooked"));
                auto cookedIt = relativePathMap.find(cookedKey);
                if (cookedIt != relativePathMap.end()) {
                    reachableRelativePaths.insert(NormalizePath(cookedIt->second.generic_string()));
                }
            }
        }
        reachableSnapshot.assign(reachableRelativePaths.begin(), reachableRelativePaths.end());
        for (const auto& relStr : reachableSnapshot) {
            std::string metaKey = ToLower(relStr) + ".meta";
            auto metaIt = relativePathMap.find(metaKey);
            if (metaIt != relativePathMap.end()) {
                reachableRelativePaths.insert(NormalizePath(metaIt->second.generic_string()));
            }
        }

        // 4. Categorize assets into Retained and Pruned
        size_t excludedRawSources = 0;
        for (const auto& rel : allContentFiles) {
            std::string relStr = NormalizePath(rel.generic_string());
            std::filesystem::path fullPath = contentDir / rel;
            std::error_code ec;
            uint64_t sz = std::filesystem::file_size(fullPath, ec);

            const bool isExcludedRawSource = AssetRegistry::IsRawSourceWithCookedCompanion(fullPath);
            if (!isExcludedRawSource && reachableRelativePaths.count(relStr) > 0) {
                stats.RetainedAssets++;
                stats.RetainedBytes += sz;
                stats.RetainedAssetPaths.push_back(relStr);
            } else {
                if (isExcludedRawSource && reachableRelativePaths.count(relStr) > 0) {
                    excludedRawSources++;
                }
                stats.PrunedAssets++;
                stats.PrunedBytes += sz;
                stats.PrunedAssetPaths.push_back(relStr);
            }
        }
        if (excludedRawSources > 0) {
            ENG_CORE_INFO("SmartBuildStripper: Excluded {} raw source file(s) (.fbx/.obj/.gltf/.glb) with cooked companions from Shipping output.", excludedRawSources);
        }

        std::sort(stats.RetainedAssetPaths.begin(), stats.RetainedAssetPaths.end());
        std::sort(stats.PrunedAssetPaths.begin(), stats.PrunedAssetPaths.end());

        return stats;
    }

    BuildStripStats SmartBuildStripper::StripAndStageContent(
        const std::filesystem::path& projectDir,
        const std::filesystem::path& targetContentDir,
        const std::string& startupLevelPath,
        ProgressCallback onProgress
    ) {
        if (onProgress) onProgress(0.05f, "Analyzing asset dependencies...", startupLevelPath);

        BuildStripStats stats = AnalyzeDependencies(projectDir, startupLevelPath);
        std::filesystem::path srcContentDir = projectDir / "Content";

        if (!std::filesystem::exists(srcContentDir)) {
            return stats;
        }

        StageRetainedAndWriteManifest(
            srcContentDir,
            targetContentDir,
            targetContentDir.parent_path() / "BuildManifest.json",
            startupLevelPath,
            "Staging Reachable Content...",
            "Content Staging Complete",
            stats,
            onProgress
        );

        return stats;
    }

    bool SmartBuildStripper::IsEditorOnlyEngineContentPath(const std::string& relativePath) {
        std::string lower = ToLower(NormalizePath(relativePath));
        if (lower.empty()) return false;

        if (StartsWithSegment(lower, "templates") ||
            StartsWithSegment(lower, "models/ai") ||
            StartsWithSegment(lower, "scripts/kimodo") ||
            StartsWithSegment(lower, "__pycache__") ||
            lower.find("/__pycache__/") != std::string::npos) {
            return true;
        }

        std::string ext = ToLower(std::filesystem::path(lower).extension().string());
        return ext == ".safetensors" || ext == ".onnx" || ext == ".pt" ||
               ext == ".pth" || ext == ".ckpt" || ext == ".pyc";
    }

    BuildStripStats SmartBuildStripper::AnalyzeEngineContentDependencies(
        const std::filesystem::path& projectDir,
        const std::filesystem::path& srcEngineContentDir,
        const std::string& startupLevelPath
    ) {
        BuildStripStats stats;
        if (!std::filesystem::exists(srcEngineContentDir)) {
            return stats;
        }

        std::unordered_map<std::string, std::filesystem::path> relativePathMap;
        std::unordered_map<std::string, std::filesystem::path> filenameMap;
        std::unordered_map<std::string, std::filesystem::path> metaByOwnerLower;
        std::vector<std::filesystem::path> allEngineFiles;

        std::error_code ec;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(srcEngineContentDir, ec)) {
            if (ec) break;
            if (!entry.is_regular_file(ec)) continue;

            auto rel = std::filesystem::relative(entry.path(), srcEngineContentDir, ec);
            if (ec) continue;
            std::string relStr = NormalizePath(rel.generic_string());
            std::string lowerRel = ToLower(relStr);

            allEngineFiles.push_back(rel);
            uint64_t sz = std::filesystem::file_size(entry.path(), ec);
            stats.TotalBytes += sz;
            stats.TotalAssets++;

            // Never index editor-only/AI assets so they cannot be accidentally pulled in
            if (IsEditorOnlyEngineContentPath(relStr)) {
                continue;
            }

            if (ToLower(rel.extension().string()) == ".meta") {
                std::string ownerLower = lowerRel.substr(0, lowerRel.size() - 5);
                metaByOwnerLower[ownerLower] = rel;
                continue;
            }

            relativePathMap[lowerRel] = rel;
            std::string fnameLower = ToLower(rel.filename().generic_string());
            if (filenameMap.find(fnameLower) == filenameMap.end()) {
                filenameMap[fnameLower] = rel;
            }
        }

        auto resolveToEngineRel = [&](const std::string& raw) -> std::filesystem::path {
            std::string cleaned = NormalizePath(raw);
            if (cleaned.empty()) return {};

            std::string lower = ToLower(cleaned);
            const std::string prefix = "enginecontent/";
            auto posEngine = lower.find(prefix);
            if (posEngine != std::string::npos) {
                std::string sub = lower.substr(posEngine + prefix.size());
                auto it = relativePathMap.find(sub);
                if (it != relativePathMap.end()) return it->second;
            }

            auto itRel = relativePathMap.find(lower);
            if (itRel != relativePathMap.end()) return itRel->second;

            // Skip ambiguous bare filenames when path points explicitly to project Content/
            if (posEngine == std::string::npos && lower.find("content/") != std::string::npos) {
                return {};
            }

            std::string fname = ToLower(std::filesystem::path(cleaned).filename().generic_string());
            auto itName = filenameMap.find(fname);
            if (itName != filenameMap.end()) return itName->second;

            return {};
        };

        std::unordered_set<std::string> reachableCanonical;
        std::unordered_set<std::string> reachableLower;
        std::queue<std::filesystem::path> pendingQueue;

        auto markReachable = [&](const std::filesystem::path& rel) {
            std::string relStr = NormalizePath(rel.generic_string());
            std::string lowerRel = ToLower(relStr);
            if (reachableLower.insert(lowerRel).second) {
                reachableCanonical.insert(relStr);
                pendingQueue.push(rel);
            }
        };

        // 1. Seed mandatory runtime engine assets (Shaders, Sounds, Default UI, core primitives, DefaultGrid, Default materials)
        static const std::unordered_set<std::string> kCoreEngineFiles = {
            "models/cube.glb",
            "models/sphere.glb",
            "models/cylinder.glb",
            "models/cone.glb",
            "models/plane.glb",
            "models/torus.glb",
            "models/capsule.glb",
            "materials/default.exmat",
            "materials/defaultmaterial.exmat",
            "materials/m_energyportal.exmat",
            "materials/m_forcefield.exmat",
            "materials/m_translucentenergy.exmat",
            "textures/defaultgrid.png"
        };

        for (const auto& [lowerRel, rel] : relativePathMap) {
            if (StartsWithSegment(lowerRel, "shaders") ||
                StartsWithSegment(lowerRel, "sounds") ||
                StartsWithSegment(lowerRel, "ui") ||
                kCoreEngineFiles.count(lowerRel) > 0) {
                markReachable(rel);
            }
        }

        // 2. Scan project's reachable Content assets, project Scripts/, and .exproj for EngineContent references
        auto enqueueEngineRefsFromFile = [&](const std::filesystem::path& filePath) {
            std::unordered_set<std::string> discoveredPaths;
            std::unordered_set<uint64_t> discoveredHandles;
            CollectAssetReferencesFromFile(filePath, relativePathMap, filenameMap, discoveredPaths, discoveredHandles);
            static const std::unordered_map<uint64_t, std::filesystem::path> kEmptyHandleMap;
            ResolveAssetHandlesToPaths(discoveredHandles, kEmptyHandleMap, discoveredPaths);
            for (const auto& p : discoveredPaths) {
                std::filesystem::path resolvedRel = resolveToEngineRel(p);
                if (!resolvedRel.empty()) {
                    markReachable(resolvedRel);
                }
            }
        };

        if (!projectDir.empty() && std::filesystem::exists(projectDir, ec)) {
            BuildStripStats contentStats = AnalyzeDependencies(projectDir, startupLevelPath);
            std::filesystem::path projectContentDir = projectDir / "Content";
            for (const auto& relContent : contentStats.RetainedAssetPaths) {
                enqueueEngineRefsFromFile(projectContentDir / relContent);
            }

            std::filesystem::path projectScriptsDir = projectDir / "Scripts";
            if (std::filesystem::exists(projectScriptsDir, ec)) {
                for (const auto& entry : std::filesystem::recursive_directory_iterator(projectScriptsDir, ec)) {
                    if (ec) break;
                    if (entry.is_regular_file(ec)) {
                        std::string ext = ToLower(entry.path().extension().string());
                        if (ext == ".lua" || ext == ".json") {
                            enqueueEngineRefsFromFile(entry.path());
                        }
                    }
                }
            }

            for (const auto& entry : std::filesystem::directory_iterator(projectDir, ec)) {
                if (ec) break;
                if (entry.is_regular_file(ec) && ToLower(entry.path().extension().string()) == ".exproj") {
                    enqueueEngineRefsFromFile(entry.path());
                }
            }
        }

        // 3. Transitive BFS inside EngineContent (e.g., referenced EngineContent .exmat -> its textures; .obj -> .mtl)
        while (!pendingQueue.empty()) {
            std::filesystem::path currentRel = pendingQueue.front();
            pendingQueue.pop();

            if (ToLower(currentRel.extension().string()) == ".obj") {
                std::filesystem::path mtlRel = currentRel;
                mtlRel.replace_extension(".mtl");
                auto itMtl = relativePathMap.find(ToLower(NormalizePath(mtlRel.generic_string())));
                if (itMtl != relativePathMap.end()) {
                    markReachable(itMtl->second);
                }
            }

            enqueueEngineRefsFromFile(srcEngineContentDir / currentRel);
        }

        // 4. Retain companion .meta files ONLY for retained EngineContent assets
        std::vector<std::filesystem::path> retainedMetaRels;
        for (const auto& lowerRel : reachableLower) {
            auto itMeta = metaByOwnerLower.find(lowerRel);
            if (itMeta != metaByOwnerLower.end()) {
                retainedMetaRels.push_back(itMeta->second);
            }
        }
        for (const auto& metaRel : retainedMetaRels) {
            std::string relStr = NormalizePath(metaRel.generic_string());
            if (reachableLower.insert(ToLower(relStr)).second) {
                reachableCanonical.insert(relStr);
            }
        }

        // 5. Partition into Retained vs Pruned
        for (const auto& rel : allEngineFiles) {
            std::string relStr = NormalizePath(rel.generic_string());
            uint64_t sz = std::filesystem::file_size(srcEngineContentDir / rel, ec);

            if (reachableLower.count(ToLower(relStr)) > 0) {
                stats.RetainedAssets++;
                stats.RetainedBytes += sz;
                stats.RetainedAssetPaths.push_back(relStr);
            } else {
                stats.PrunedAssets++;
                stats.PrunedBytes += sz;
                stats.PrunedAssetPaths.push_back(relStr);
            }
        }

        std::sort(stats.RetainedAssetPaths.begin(), stats.RetainedAssetPaths.end());
        std::sort(stats.PrunedAssetPaths.begin(), stats.PrunedAssetPaths.end());

        return stats;
    }

    BuildStripStats SmartBuildStripper::StripAndStageEngineContent(
        const std::filesystem::path& projectDir,
        const std::filesystem::path& srcEngineContentDir,
        const std::filesystem::path& targetEngineContentDir,
        const std::string& startupLevelPath,
        ProgressCallback onProgress
    ) {
        if (onProgress) onProgress(0.05f, "Analyzing EngineContent usage...", startupLevelPath);

        BuildStripStats stats = AnalyzeEngineContentDependencies(projectDir, srcEngineContentDir, startupLevelPath);
        if (!std::filesystem::exists(srcEngineContentDir)) {
            return stats;
        }

        StageRetainedAndWriteManifest(
            srcEngineContentDir,
            targetEngineContentDir,
            targetEngineContentDir.parent_path() / "EngineBuildManifest.json",
            startupLevelPath,
            "Staging Required EngineContent...",
            "EngineContent Stripping Complete",
            stats,
            onProgress
        );

        return stats;
    }

} // namespace Engivix
