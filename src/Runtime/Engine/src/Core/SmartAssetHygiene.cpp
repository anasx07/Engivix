#include "Engivix/Core/SmartAssetHygiene.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Material.h"

#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Theming/Theme.h"

#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <unordered_set>
#include <iomanip>

namespace Engivix {

    static std::function<void(const std::string&, int)> s_NotificationCallback = nullptr;

    void SetHygieneNotificationCallback(std::function<void(const std::string&, int)> cb) {
        s_NotificationCallback = std::move(cb);
    }

    static void SendNotification(const std::string& message, int type = 0) {
        if (s_NotificationCallback) {
            s_NotificationCallback(message, type);
        } else {
            if (type == 1) {
                ENG_CORE_INFO("SmartAssetHygiene: {}", message);
            } else if (type == 2) {
                ENG_CORE_WARN("SmartAssetHygiene: {}", message);
            } else {
                ENG_CORE_INFO("SmartAssetHygiene: {}", message);
            }
        }
    }

    std::string SmartAssetHygiene::FormatBytes(uint64_t bytes) {
        const char* units[] = { "B", "KB", "MB", "GB", "TB" };
        int unitIndex = 0;
        double size = static_cast<double>(bytes);
        while (size >= 1024.0 && unitIndex < 4) {
            size /= 1024.0;
            unitIndex++;
        }
        std::stringstream ss;
        ss << std::fixed << std::setprecision(1) << size << " " << units[unitIndex];
        return ss.str();
    }

    static bool IsProjectFileToCheck(const std::filesystem::path& p) {
        std::string ext = p.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        return ext == ".exlvl" || ext == ".scene" || ext == ".exbp" ||
               ext == ".exmat" || ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui" ||
               ext == ".exbt"  || ext == ".exanim" || ext == ".exprefab" || ext == ".exasset" ||
               ext == ".lua"   || ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cs" ||
               ext == ".exproj";
    }

    static std::vector<std::string> GetProjectScanDirectories() {
        std::vector<std::string> scanDirs;
        std::unordered_set<std::string> unique;

        auto addIfExists = [&](const std::string& d) {
            std::error_code ec;
            if (!d.empty() && std::filesystem::exists(d, ec) && unique.insert(d).second) {
                scanDirs.push_back(d);
            }
        };

        addIfExists("Assets");
        addIfExists("assets");
        addIfExists("Content");
        addIfExists("content");
        addIfExists("Config");
        addIfExists(".");

        return scanDirs;
    }

    AssetUsageInfo SmartAssetHygiene::FindAssetUsages(AssetHandle handle, const std::string& inFilePath) {
        AssetUsageInfo info;
        info.Handle = handle;
        info.FilePath = inFilePath;

        if (info.Handle == 0 && !info.FilePath.empty()) {
            info.Handle = AssetRegistry::GetHandleFromPath(info.FilePath);
            if (info.Handle == 0) {
                AssetMetadata meta;
                if (AssetRegistry::GetAssetData(info.FilePath, meta)) {
                    info.Handle = meta.Handle;
                }
            }
        }

        if (info.FilePath.empty() && info.Handle != 0) {
            info.FilePath = AssetManager::GetPath(info.Handle);
        }

        std::filesystem::path fp(info.FilePath);
        info.AssetName = fp.filename().string();
        if (info.AssetName.empty() && info.Handle != 0) {
            info.AssetName = "Asset_" + std::to_string((uint64_t)info.Handle);
        }

        AssetMetadata meta;
        if (info.Handle != 0 && AssetRegistry::GetAssetData(info.Handle, meta)) {
            info.Type = meta.Type;
        } else if (!info.FilePath.empty()) {
            info.Type = AssetRegistry::DetermineAssetType(fp);
        }

        std::string canonicalTarget = AssetRegistry::CanonicalizePath(info.FilePath);
        std::string targetHandleStr = (info.Handle != 0) ? std::to_string((uint64_t)info.Handle) : "";

        // 1. Check Active In-Memory Scene
        try {
            if (Application::IsInitialized()) {
                if (auto scene = Application::Get().GetSceneManager().GetActiveScene()) {
                    auto& reg = scene->GetRegistry();

                    auto meshView = reg.view<MeshRendererComponent>();
                    for (auto e : meshView) {
                        const auto& mrc = meshView.get<MeshRendererComponent>(e);
                        bool isMatch = false;
                        if (info.Handle != 0) {
                            if (mrc.MeshData == info.Handle || mrc.Material == info.Handle) isMatch = true;
                            for (auto lod : mrc.LODMeshes) {
                                if (lod == info.Handle) isMatch = true;
                            }
                        }
                        if (isMatch) {
                            std::string tag = "MeshEntity";
                            if (reg.all_of<TagComponent>(e)) tag = reg.get<TagComponent>(e).Tag;
                            info.ActiveSceneEntities.push_back(tag + " (Mesh/Material in Active Level)");
                        }
                    }

                    auto spriteView = reg.view<SpriteRendererComponent>();
                    for (auto e : spriteView) {
                        const auto& src = spriteView.get<SpriteRendererComponent>(e);
                        if (info.Handle != 0 && src.Texture == info.Handle) {
                            std::string tag = "SpriteEntity";
                            if (reg.all_of<TagComponent>(e)) tag = reg.get<TagComponent>(e).Tag;
                            info.ActiveSceneEntities.push_back(tag + " (Sprite Texture in Active Level)");
                        }
                    }

                    auto bpView = reg.view<BlueprintComponent>();
                    for (auto e : bpView) {
                        const auto& bc = bpView.get<BlueprintComponent>(e);
                        if (info.Handle != 0 && bc.BlueprintAsset == info.Handle) {
                            std::string tag = "BlueprintEntity";
                            if (reg.all_of<TagComponent>(e)) tag = reg.get<TagComponent>(e).Tag;
                            info.ActiveSceneEntities.push_back(tag + " (Blueprint in Active Level)");
                        }
                    }
                }
            }
        } catch (...) {}

        // 2. Check AssetManager Runtime Dependents
        if (info.Handle != 0) {
            const auto& dependents = AssetManager::GetDependents(info.Handle);
            for (auto depHandle : dependents) {
                std::string depPath = AssetManager::GetPath(depHandle);
                if (!depPath.empty() && depPath != info.FilePath) {
                    info.ReferencingFiles.push_back(depPath);
                }
            }
        }

        // 3. Check All Project Disk Files
        auto scanDirs = GetProjectScanDirectories();
        std::unordered_set<std::string> visitedFiles;

        for (const auto& dirPath : scanDirs) {
            std::error_code ec;
            if (!std::filesystem::exists(dirPath, ec)) continue;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(dirPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                if (!entry.is_regular_file()) continue;

                const auto& p = entry.path();
                if (!IsProjectFileToCheck(p)) continue;

                std::string cPath = AssetRegistry::CanonicalizePath(p.string());
                if (cPath == canonicalTarget) continue; // Skip self

                if (visitedFiles.insert(cPath).second) {
                    std::ifstream file(p, std::ios::in | std::ios::binary);
                    if (file.is_open()) {
                        std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                        
                        bool hasRef = false;
                        if (!targetHandleStr.empty() && content.find(targetHandleStr) != std::string::npos) {
                            hasRef = true;
                        } else if (!info.AssetName.empty() && content.find(info.AssetName) != std::string::npos) {
                            hasRef = true;
                        } else if (!canonicalTarget.empty() && content.find(canonicalTarget) != std::string::npos) {
                            hasRef = true;
                        }

                        if (hasRef) {
                            info.ReferencingFiles.push_back(p.string());
                        }
                    }
                }
            }
        }

        // Clean & sort lists
        std::sort(info.ReferencingFiles.begin(), info.ReferencingFiles.end());
        info.ReferencingFiles.erase(std::unique(info.ReferencingFiles.begin(), info.ReferencingFiles.end()), info.ReferencingFiles.end());

        std::sort(info.ActiveSceneEntities.begin(), info.ActiveSceneEntities.end());
        info.ActiveSceneEntities.erase(std::unique(info.ActiveSceneEntities.begin(), info.ActiveSceneEntities.end()), info.ActiveSceneEntities.end());

        return info;
    }

    bool SmartAssetHygiene::ReplaceAssetReferences(AssetHandle oldHandle, const std::string& oldPath, 
                                                   AssetHandle newHandle, const std::string& newPath) {
        if (oldHandle == 0 && oldPath.empty()) return false;
        if (newHandle == 0 && newPath.empty()) return false;

        std::string oldCanonical = AssetRegistry::CanonicalizePath(oldPath);
        std::string newCanonical = AssetRegistry::CanonicalizePath(newPath);
        std::string oldHandleStr = (oldHandle != 0) ? std::to_string((uint64_t)oldHandle) : "";
        std::string newHandleStr = (newHandle != 0) ? std::to_string((uint64_t)newHandle) : "";

        std::string oldFilename = std::filesystem::path(oldPath).filename().string();
        std::string newFilename = std::filesystem::path(newPath).filename().string();

        size_t replacedCount = 0;

        // 1. Update In-Memory Active Scene
        try {
            if (Application::IsInitialized()) {
                if (auto scene = Application::Get().GetSceneManager().GetActiveScene()) {
                    auto& reg = scene->GetRegistry();

                    // MeshRendererComponent
                    auto meshView = reg.view<MeshRendererComponent>();
                    for (auto e : meshView) {
                        auto& mrc = meshView.get<MeshRendererComponent>(e);
                        bool updated = false;
                        if (oldHandle != 0) {
                            if (mrc.MeshData == oldHandle) { mrc.MeshData = newHandle; updated = true; }
                            if (mrc.Material == oldHandle) { mrc.Material = newHandle; updated = true; }
                            for (auto& lod : mrc.LODMeshes) {
                                if (lod == oldHandle) { lod = newHandle; updated = true; }
                            }
                        }
                        if (updated) {
                            mrc.MeshCached = nullptr;
                            mrc.MaterialCached = nullptr;
                            mrc.CachedMeshHandle = 0;
                            mrc.CachedMaterialHandle = 0;
                            replacedCount++;
                        }
                    }

                    // SpriteRendererComponent
                    auto spriteView = reg.view<SpriteRendererComponent>();
                    for (auto e : spriteView) {
                        auto& src = spriteView.get<SpriteRendererComponent>(e);
                        if (oldHandle != 0 && src.Texture == oldHandle) {
                            src.Texture = newHandle;
                            replacedCount++;
                        }
                    }

                    // BlueprintComponent
                    auto bpView = reg.view<BlueprintComponent>();
                    for (auto e : bpView) {
                        auto& bc = bpView.get<BlueprintComponent>(e);
                        if (oldHandle != 0 && bc.BlueprintAsset == oldHandle) {
                            bc.BlueprintAsset = newHandle;
                            replacedCount++;
                        }
                    }

                    scene->FixupAssetReferences(oldPath, newPath);
                }
            }
        } catch (...) {}

        // 2. Update On-Disk Project Files
        auto scanDirs = GetProjectScanDirectories();
        std::unordered_set<std::string> visitedFiles;

        for (const auto& dirPath : scanDirs) {
            std::error_code ec;
            if (!std::filesystem::exists(dirPath, ec)) continue;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(dirPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                if (!entry.is_regular_file()) continue;

                const auto& p = entry.path();
                if (!IsProjectFileToCheck(p)) continue;

                std::string cPath = AssetRegistry::CanonicalizePath(p.string());
                if (cPath == oldCanonical) continue; // Skip the asset itself

                if (visitedFiles.insert(cPath).second) {
                    std::ifstream inFile(p, std::ios::in | std::ios::binary);
                    if (!inFile.is_open()) continue;

                    std::string content((std::istreambuf_iterator<char>(inFile)), std::istreambuf_iterator<char>());
                    inFile.close();

                    bool fileModified = false;

                    // Replace handle ID occurrences
                    if (!oldHandleStr.empty() && !newHandleStr.empty()) {
                        size_t pos = 0;
                        while ((pos = content.find(oldHandleStr, pos)) != std::string::npos) {
                            content.replace(pos, oldHandleStr.length(), newHandleStr);
                            pos += newHandleStr.length();
                            fileModified = true;
                        }
                    }

                    // Replace canonical path occurrences
                    if (!oldCanonical.empty() && !newCanonical.empty()) {
                        size_t pos = 0;
                        while ((pos = content.find(oldCanonical, pos)) != std::string::npos) {
                            content.replace(pos, oldCanonical.length(), newCanonical);
                            pos += newCanonical.length();
                            fileModified = true;
                        }
                    }

                    // Replace raw path occurrences
                    if (!oldPath.empty() && !newPath.empty() && oldPath != oldCanonical) {
                        size_t pos = 0;
                        while ((pos = content.find(oldPath, pos)) != std::string::npos) {
                            content.replace(pos, oldPath.length(), newPath);
                            pos += newPath.length();
                            fileModified = true;
                        }
                    }

                    // Replace filename occurrences if file is a material or script
                    if (!oldFilename.empty() && !newFilename.empty() && oldFilename != newFilename) {
                        size_t pos = 0;
                        while ((pos = content.find(oldFilename, pos)) != std::string::npos) {
                            content.replace(pos, oldFilename.length(), newFilename);
                            pos += newFilename.length();
                            fileModified = true;
                        }
                    }

                    if (fileModified) {
                        std::ofstream outFile(p, std::ios::out | std::ios::trunc | std::ios::binary);
                        if (outFile.is_open()) {
                            outFile << content;
                            outFile.close();
                            replacedCount++;
                            ENG_CORE_INFO("SmartAssetHygiene: Redirected references in '{}'", p.string());
                        }
                    }
                }
            }
        }

        // 3. Transfer AssetManager Dependents
        if (oldHandle != 0) {
            auto dependents = AssetManager::GetDependents(oldHandle);
            for (auto dep : dependents) {
                if (newHandle != 0) {
                    AssetManager::RegisterDependency(newHandle, dep);
                }
            }
            AssetManager::ClearDependencies(oldHandle);
        }

        // 4. Safely Delete Old Physical Asset & Unregister
        std::error_code ec;
        if (!oldPath.empty() && std::filesystem::exists(oldPath, ec)) {
            std::filesystem::remove(oldPath, ec);
            std::string metaPath = oldPath + ".meta";
            if (std::filesystem::exists(metaPath, ec)) {
                std::filesystem::remove(metaPath, ec);
            }
        }
        if (oldHandle != 0) {
            AssetRegistry::UnregisterAsset(oldHandle);
        }

        ENG_CORE_INFO("SmartAssetHygiene: Successfully redirected {} references from '{}' to '{}' and deleted original.", 
                      replacedCount, oldPath, newPath);
        return true;
    }

    AssetHygieneAuditResult SmartAssetHygiene::AuditProjectAssets() {
        AssetHygieneAuditResult result;
        auto assets = AssetRegistry::GetRegistryMap();

        for (const auto& [handle, metadata] : assets) {
            std::string canonicalPath = AssetRegistry::CanonicalizePath(metadata.FilePath);
            std::string ext = std::filesystem::path(metadata.FilePath).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

            // Ignore internal engine content
            if (canonicalPath.find("enginecontent") != std::string::npos ||
                canonicalPath.find("resources") != std::string::npos) {
                continue;
            }

            // Code, scenes, and project definitions are never orphans
            if (ext == ".exlvl" || ext == ".scene" || ext == ".lua" ||
                ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cs" ||
                ext == ".exsh" || ext == ".glsl" || ext == ".hlsl" || ext == ".exproj") {
                continue;
            }

            // Check usages
            auto usages = FindAssetUsages(handle, metadata.FilePath);
            if (!usages.IsUsed()) {
                OrphanAssetInfo orphan;
                orphan.Handle = handle;
                orphan.FilePath = metadata.FilePath;
                orphan.AssetName = metadata.Name.empty() ? std::filesystem::path(metadata.FilePath).filename().string() : metadata.Name;
                orphan.Type = metadata.Type;

                std::error_code ec;
                if (std::filesystem::exists(metadata.FilePath, ec)) {
                    orphan.FileSizeBytes = std::filesystem::file_size(metadata.FilePath, ec);
                }
                result.TotalOrphanSizeBytes += orphan.FileSizeBytes;
                result.OrphanAssets.push_back(orphan);
            }

            // Check broken dependencies
            auto dependencies = AssetManager::GetDependencies(handle);
            for (auto dep : dependencies) {
                std::string depPath = AssetManager::GetPath(dep);
                std::error_code ec;
                if (!depPath.empty() && !std::filesystem::exists(depPath, ec)) {
                    result.BrokenReferences.push_back({ metadata.FilePath, depPath });
                }
            }
        }

        // Sort orphans alphabetically
        std::sort(result.OrphanAssets.begin(), result.OrphanAssets.end(), [](const OrphanAssetInfo& a, const OrphanAssetInfo& b) {
            return a.FilePath < b.FilePath;
        });

        return result;
    }

    size_t SmartAssetHygiene::MoveOrphansToFolder(const std::vector<std::string>& orphanPaths, const std::string& targetFolder) {
        if (orphanPaths.empty()) return 0;

        std::error_code ec;
        std::filesystem::create_directories(targetFolder, ec);
        if (ec) {
            ENG_CORE_ERROR("SmartAssetHygiene: Failed to create target folder '{}': {}", targetFolder, ec.message());
            return 0;
        }

        size_t movedCount = 0;
        for (const auto& pathStr : orphanPaths) {
            std::filesystem::path srcPath(pathStr);
            if (!std::filesystem::exists(srcPath, ec)) continue;

            std::filesystem::path dstPath = std::filesystem::path(targetFolder) / srcPath.filename();

            // Prevent collision
            int counter = 1;
            while (std::filesystem::exists(dstPath, ec)) {
                std::string stem = srcPath.stem().string();
                std::string ext = srcPath.extension().string();
                dstPath = std::filesystem::path(targetFolder) / (stem + "_" + std::to_string(counter++) + ext);
            }

            std::filesystem::rename(srcPath, dstPath, ec);
            if (!ec) {
                // Move .meta if exists
                std::string srcMeta = pathStr + ".meta";
                std::string dstMeta = dstPath.string() + ".meta";
                if (std::filesystem::exists(srcMeta, ec)) {
                    std::filesystem::rename(srcMeta, dstMeta, ec);
                }

                AssetRegistry::OnAssetMoved(pathStr, dstPath.string());
                movedCount++;
            }
        }

        ENG_CORE_INFO("SmartAssetHygiene: Successfully moved {} orphan asset(s) to '{}'", movedCount, targetFolder);
        return movedCount;
    }

    size_t SmartAssetHygiene::PurgeOrphanAssets(const std::vector<std::string>& orphanPaths) {
        size_t purgedCount = 0;
        std::error_code ec;

        for (const auto& pathStr : orphanPaths) {
            AssetHandle handle = AssetRegistry::GetHandleFromPath(pathStr);
            if (handle == 0) {
                AssetMetadata meta;
                if (AssetRegistry::GetAssetData(pathStr, meta)) handle = meta.Handle;
            }

            if (std::filesystem::exists(pathStr, ec)) {
                std::filesystem::remove(pathStr, ec);
            }
            std::string metaPath = pathStr + ".meta";
            if (std::filesystem::exists(metaPath, ec)) {
                std::filesystem::remove(metaPath, ec);
            }

            if (handle != 0) {
                AssetRegistry::UnregisterAsset(handle);
                AssetManager::ClearDependencies(handle);
            }
            purgedCount++;
        }

        ENG_CORE_INFO("SmartAssetHygiene: Purged {} orphan asset(s) from project.", purgedCount);
        return purgedCount;
    }

    void SmartAssetHygiene::ShowSafeDeleteDialog(const std::string& assetPath, std::function<void(bool deleted)> onComplete) {
        using namespace Engivix::UI;

        AssetHandle handle = AssetRegistry::GetHandleFromPath(assetPath);
        if (handle == 0) {
            AssetMetadata meta;
            if (AssetRegistry::GetAssetData(assetPath, meta)) handle = meta.Handle;
        }

        auto usage = FindAssetUsages(handle, assetPath);
        std::string filename = std::filesystem::path(assetPath).filename().string();

        // -------------------------------------------------------------
        // Case 1: Asset is NOT used anywhere -> Standard delete confirmation
        // -------------------------------------------------------------
        if (!usage.IsUsed()) {
            auto modal = SNew(SModalDialog);
            modal->title("Confirm Delete Asset");
            modal->size(glm::vec2(460, 160));

            auto content = SNew(SVerticalBox)
                + vSlot().autoHeight().padding(14, 12, 14, 8)[
                    SNew(STextBlock)
                    .text("Are you sure you want to delete '" + filename + "'?\nThis asset is not referenced by any level or material.")
                    .fontSize(12)
                    .color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
                ]
                + vSlot().autoHeight().padding(14, 8, 14, 12)[
                    SNew(SHorizontalBox)
                    + hSlot().fill()[ Engivix::UI::Spacer() ]
                    + hSlot().autoWidth().padding(4, 0)[
                        SNew(SButton).padding(12, 6)
                        .content(SNew(STextBlock).text("Cancel").fontSize(11))
                        .onClicked([modal, onComplete]() {
                            modal->close(false);
                            if (onComplete) onComplete(false);
                        })
                    ]
                    + hSlot().autoWidth().padding(4, 0)[
                        SNew(SButton).padding(12, 6)
                        .color(glm::vec4(0.85f, 0.20f, 0.20f, 1.0f))
                        .content(SNew(STextBlock).text("Delete").fontSize(11).color(glm::vec4(1.0f)))
                        .onClicked([modal, assetPath, filename, onComplete]() {
                            PurgeOrphanAssets({ assetPath });
                            SendNotification("Deleted asset '" + filename + "'", 1);
                            modal->close(true);
                            if (onComplete) onComplete(true);
                        })
                    ]
                ];

            modal->content(content);
            modal->show();
            return;
        }

        // -------------------------------------------------------------
        // Case 2: Asset IS used -> Safe Delete & Auto-Redirector Dialog
        // -------------------------------------------------------------
        auto modal = SNew(SModalDialog);
        modal->title("Safe Delete: " + filename);
        modal->size(glm::vec2(560, 440));

        // 1. Warning Banner
        auto warningBox = SNew(SBorder)
            .backgroundColor(glm::vec4(0.35f, 0.22f, 0.05f, 0.95f))
            .padding(10)
            .cornerRadius(4.0f)
            .content(
                SNew(STextBlock)
                .text("WARNING: This asset is currently used in " + std::to_string(usage.TotalReferenceCount()) + " location(s)!\n"
                      "Deleting it directly will break levels and materials. Select a replacement asset to redirect all references.")
                .fontSize(11)
                .color(glm::vec4(1.0f, 0.82f, 0.35f, 1.0f))
            );

        // 2. Referencers List
        auto refListBox = SNew(SVerticalBox);
        for (const auto& entityStr : usage.ActiveSceneEntities) {
            refListBox->addSlot(
                SNew(STextBlock)
                .text("  • " + entityStr)
                .fontSize(10)
                .color(glm::vec4(0.40f, 0.80f, 1.0f, 1.0f))
            ).autoHeight().padding(2, 1);
        }
        for (const auto& fileStr : usage.ReferencingFiles) {
            refListBox->addSlot(
                SNew(STextBlock)
                .text("  • " + fileStr)
                .fontSize(10)
                .color(glm::vec4(0.90f, 0.90f, 0.90f, 1.0f))
            ).autoHeight().padding(2, 1);
        }

        auto refScrollBox = SNew(SScrollBox)
            .showScrollbar(true)
            .content(refListBox);

        auto refContainer = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 0.95f))
            .padding(6)
            .cornerRadius(4.0f)
            .content(SNew(SBox).heightOverride(100.0f).content(refScrollBox));

        // 3. Replacement Asset Dropdown
        auto candidates = AssetRegistry::GetAssetsOfType(usage.Type);
        auto candidatePtrs = std::make_shared<std::vector<AssetMetadata>>();

        for (const auto& m : candidates) {
            if (m.Handle != usage.Handle && m.FilePath != usage.FilePath && !m.FilePath.empty()) {
                candidatePtrs->push_back(m);
            }
        }

        auto selectedCandidate = std::make_shared<AssetMetadata>();
        auto replacementCombo = SNew(SComboBox);
        replacementCombo->heightOverride(26.0f);

        if (!candidatePtrs->empty()) {
            for (const auto& m : *candidatePtrs) {
                std::string label = m.Name.empty() ? std::filesystem::path(m.FilePath).stem().string() : m.Name;
                std::string rawPath = m.FilePath;
                std::replace(rawPath.begin(), rawPath.end(), '\\', '/');
                std::string lowerPath = rawPath;
                std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::tolower);
                std::string loc;
                size_t pos = lowerPath.rfind("enginecontent/");
                if (pos != std::string::npos) {
                    loc = "EngineContent/" + rawPath.substr(pos + 14);
                } else if ((pos = lowerPath.rfind("/assets/")) != std::string::npos) {
                    loc = rawPath.substr(pos + 8);
                } else if ((pos = lowerPath.rfind("/content/")) != std::string::npos) {
                    loc = rawPath.substr(pos + 9);
                } else {
                    std::filesystem::path p(rawPath);
                    loc = p.has_parent_path() ? (p.parent_path().filename().string() + "/" + p.filename().string()) : p.filename().string();
                }
                replacementCombo->addItem(loc.empty() ? label : std::format("{} ({})", label, loc));
            }
            replacementCombo->selectIndex(0);
            *selectedCandidate = candidatePtrs->front();

            replacementCombo->onSelectionChanged([candidatePtrs, selectedCandidate](int idx, const FComboBoxItem&) {
                if (idx >= 0 && idx < (int)candidatePtrs->size()) {
                    *selectedCandidate = (*candidatePtrs)[idx];
                }
            });
        } else {
            replacementCombo->addItem("No compatible assets found in project");
        }

        // 4. Action Buttons
        auto buttonsLayout = SNew(SHorizontalBox)
            + hSlot().fill()[ Engivix::UI::Spacer() ]
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(10, 6)
                .content(SNew(STextBlock).text("Cancel").fontSize(11))
                .onClicked([modal, onComplete]() {
                    modal->close(false);
                    if (onComplete) onComplete(false);
                })
            ]
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(10, 6)
                .color(glm::vec4(0.70f, 0.20f, 0.20f, 1.0f))
                .content(SNew(STextBlock).text("Force Delete").fontSize(11).color(glm::vec4(1.0f)))
                .onClicked([modal, assetPath, filename, onComplete]() {
                    PurgeOrphanAssets({ assetPath });
                    SendNotification("Force deleted asset '" + filename + "' (references broken)", 2);
                    modal->close(true);
                    if (onComplete) onComplete(true);
                })
            ]
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(12, 6)
                .color(glm::vec4(0.12f, 0.48f, 0.85f, 1.0f))
                .content(SNew(STextBlock).text("Replace References & Delete").fontSize(11).bold().color(glm::vec4(1.0f)))
                .onClicked([modal, usage, assetPath, filename, selectedCandidate, onComplete]() {
                    if (selectedCandidate->Handle != 0 || !selectedCandidate->FilePath.empty()) {
                        ReplaceAssetReferences(usage.Handle, assetPath, selectedCandidate->Handle, selectedCandidate->FilePath);
                        std::string targetName = selectedCandidate->Name.empty() ? 
                            std::filesystem::path(selectedCandidate->FilePath).filename().string() : selectedCandidate->Name;
                        SendNotification("Redirected references to '" + targetName + "' and safely deleted '" + filename + "'.", 1);
                        modal->close(true);
                        if (onComplete) onComplete(true);
                    } else {
                        SendNotification("No replacement asset selected. Choose a replacement or Force Delete.", 2);
                    }
                })
            ];

        auto mainContent = SNew(SVerticalBox)
            + vSlot().autoHeight().padding(12, 10, 12, 6)[ warningBox ]
            + vSlot().autoHeight().padding(12, 6, 12, 2)[
                SNew(STextBlock).text("Referenced by:").fontSize(11).bold().color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
            ]
            + vSlot().autoHeight().padding(12, 2, 12, 8)[ refContainer ]
            + vSlot().autoHeight().padding(12, 6, 12, 2)[
                SNew(STextBlock).text("Select replacement asset:").fontSize(11).bold().color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
            ]
            + vSlot().autoHeight().padding(12, 2, 12, 12)[ replacementCombo ]
            + vSlot().autoHeight().padding(12, 8, 12, 12)[ buttonsLayout ];

        modal->content(mainContent);
        modal->show();
    }

    void SmartAssetHygiene::ShowUnusedAssetsCleanerModal(std::function<void()> onComplete) {
        using namespace Engivix::UI;

        auto modal = SNew(SModalDialog);
        modal->title("Smart Asset Hygiene - Unused Assets Cleaner");
        modal->size(glm::vec2(660, 520));

        auto auditResult = std::make_shared<AssetHygieneAuditResult>(AuditProjectAssets());

        // Header info banner
        std::string summaryText = "Found " + std::to_string(auditResult->OrphanAssets.size()) + 
                                  " unused asset(s) (" + FormatBytes(auditResult->TotalOrphanSizeBytes) + " total)";
        if (!auditResult->BrokenReferences.empty()) {
            summaryText += " | " + std::to_string(auditResult->BrokenReferences.size()) + " broken reference(s)";
        }

        auto summaryBanner = SNew(SBorder)
            .backgroundColor(glm::vec4(0.12f, 0.22f, 0.32f, 0.95f))
            .padding(10)
            .cornerRadius(4.0f)
            .content(
                SNew(STextBlock)
                .text(summaryText)
                .fontSize(12)
                .bold()
                .color(glm::vec4(0.40f, 0.80f, 1.0f, 1.0f))
            );

        // List of orphan assets
        auto orphanListBox = SNew(SVerticalBox);
        if (auditResult->OrphanAssets.empty()) {
            orphanListBox->addSlot(
                SNew(STextBlock)
                .text("Great job! No orphan or unused assets detected in this project.")
                .fontSize(11)
                .color(glm::vec4(0.45f, 0.85f, 0.45f, 1.0f))
            ).autoHeight().padding(10);
        } else {
            for (const auto& orphan : auditResult->OrphanAssets) {
                std::string sizeStr = FormatBytes(orphan.FileSizeBytes);
                orphanListBox->addSlot(
                    SNew(SHorizontalBox)
                    + hSlot().fill().vCenter()[
                        SNew(STextBlock)
                        .text("  • " + orphan.FilePath)
                        .fontSize(10)
                        .color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter().padding(8, 0)[
                        SNew(STextBlock)
                        .text(sizeStr)
                        .fontSize(10)
                        .color(glm::vec4(0.6f, 0.6f, 0.6f, 1.0f))
                    ]
                ).autoHeight().padding(4, 2);
            }
        }

        auto listScrollBox = SNew(SScrollBox)
            .showScrollbar(true)
            .content(orphanListBox);

        auto listContainer = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 0.95f))
            .padding(6)
            .cornerRadius(4.0f)
            .content(SNew(SBox).heightOverride(220.0f).content(listScrollBox));

        // Action Buttons
        auto buttons = SNew(SHorizontalBox)
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(10, 6)
                .content(SNew(STextBlock).text("Purge RAM Cache").fontSize(11))
                .onClicked([]() {
                    AssetManager::CollectUnusedAssets();
                    SendNotification("RAM asset cache cleared.", 1);
                })
            ]
            + hSlot().fill()[ Engivix::UI::Spacer() ]
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(10, 6)
                .content(SNew(STextBlock).text("Close").fontSize(11))
                .onClicked([modal, onComplete]() {
                    modal->close(false);
                    if (onComplete) onComplete();
                })
            ]
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(10, 6)
                .color(glm::vec4(0.20f, 0.55f, 0.30f, 1.0f))
                .content(SNew(STextBlock).text("Move to Assets/_Unused").fontSize(11).bold().color(glm::vec4(1.0f)))
                .onClicked([modal, auditResult, onComplete]() {
                    if (auditResult->OrphanAssets.empty()) {
                        modal->close(false);
                        return;
                    }
                    std::vector<std::string> paths;
                    for (const auto& a : auditResult->OrphanAssets) paths.push_back(a.FilePath);
                    size_t moved = MoveOrphansToFolder(paths, "Assets/_Unused");
                    SendNotification("Moved " + std::to_string(moved) + " unused assets to 'Assets/_Unused/'.", 1);
                    modal->close(true);
                    if (onComplete) onComplete();
                })
            ]
            + hSlot().autoWidth().padding(4, 0)[
                SNew(SButton).padding(10, 6)
                .color(glm::vec4(0.80f, 0.20f, 0.20f, 1.0f))
                .content(SNew(STextBlock).text("Purge All (Permanent)").fontSize(11).bold().color(glm::vec4(1.0f)))
                .onClicked([modal, auditResult, onComplete]() {
                    if (auditResult->OrphanAssets.empty()) {
                        modal->close(false);
                        return;
                    }
                    std::vector<std::string> paths;
                    for (const auto& a : auditResult->OrphanAssets) paths.push_back(a.FilePath);
                    size_t purged = PurgeOrphanAssets(paths);
                    SendNotification("Permanently purged " + std::to_string(purged) + " unused assets.", 1);
                    modal->close(true);
                    if (onComplete) onComplete();
                })
            ];

        auto mainContent = SNew(SVerticalBox)
            + vSlot().autoHeight().padding(12, 10, 12, 8)[ summaryBanner ]
            + vSlot().autoHeight().padding(12, 2, 12, 2)[
                SNew(STextBlock).text("Unused / Orphan Assets:").fontSize(11).bold().color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f))
            ]
            + vSlot().fill().padding(12, 2, 12, 10)[ listContainer ]
            + vSlot().autoHeight().padding(12, 6, 12, 12)[ buttons ];

        modal->content(mainContent);
        modal->show();
    }

} // namespace Engivix
