#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "Platform/FileSystemScanner.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Data/SGridView.h"
#include "SAssetTile.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include <stack>
#include <atomic>
#include <future>
#include <memory>
#include <mutex>
#include <set>
#include <chrono>
#include <unordered_map>
#include <unordered_set>
#include <filesystem>
#include "ContentBrowserCommon.h"
#include "Engivix/Core/FileWatcher.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"

namespace Engivix::UI {
    
struct FContentRoot {
    std::string Name;
    std::filesystem::path Path;
    std::string Icon;
};

enum class EAssetCategoryFilter {
    All = 0,
    Blueprints,
    Materials,
    Textures,
    Audio,
    Levels,
    Models,
    Animations
};

class ENG_EDITOR_CORE_API SContentBrowser : public SCompoundWidget {
public:
    SContentBrowser();
    virtual ~SContentBrowser() override;

    // --- Configuration ---
    void addRoot(const std::string& name, const std::filesystem::path& path, const std::string& icon = "");
    void clearRoots();
    
    // Set the primary root directory to browse (Legacy/Shortcut)
    void setRootDirectory(const std::filesystem::path& path);
    SContentBrowser& rootDirectory(const std::filesystem::path& path) { setRootDirectory(path); return *this; }
    
    // Get currently viewed directory
    std::filesystem::path getCurrentDirectory() const { return m_currentDirectory; }

    // --- Interaction ---
    void navigateTo(const std::filesystem::path& path);
    void navigateUp();
    void navigateBack();
    void navigateForward();
    void refresh();
    void selectAsset(const std::filesystem::path& path) {
        if (std::filesystem::exists(path)) {
            if (!std::filesystem::is_directory(path)) {
                navigateTo(path.parent_path());
                m_selectedPaths.clear();
                m_selectedPaths.insert(path);
                refresh();
            } else {
                navigateTo(path);
            }
        }
    }

    // Callbacks
    SContentBrowser& onAssetCreated(std::function<void(const std::string&)> callback) {
        m_onAssetCreated = callback;
        return *this;
    }
    SContentBrowser& onCreated(std::function<void(const std::string&)> callback) { return onAssetCreated(callback); }

    SContentBrowser& onAssetSelected(std::function<void(const std::string&)> callback) {
        m_onAssetSelected = callback;
        return *this;
    }
    SContentBrowser& onSelected(std::function<void(const std::string&)> callback) { return onAssetSelected(callback); }

    SContentBrowser& onCreateLevelRequested(std::function<void(const std::string&)> callback) {
        m_onCreateLevelRequested = callback;
        return *this;
    }

    SContentBrowser& onAssetDoubleClicked(std::function<void(const std::string&)> callback) {
        m_onAssetDoubleClicked = callback;
        return *this;
    }
    SContentBrowser& onDoubleClicked(std::function<void(const std::string&)> callback) { return onAssetDoubleClicked(callback); }

    // Thumbnail Provider
    SContentBrowser& setThumbnailProvider(std::function<std::string(const FFileEntry&)> provider) {
        m_thumbnailProvider = provider;
        return *this;
    }
    SContentBrowser& thumbnailProvider(std::function<std::string(const FFileEntry&)> provider) { return setThumbnailProvider(provider); }

    // --- Lifecycle ---
    virtual void onTick(float deltaTime) override;
    virtual bool needsTick() const override { return m_firstTick || m_isScanning || HasPendingThumbnailRequests() || SAsyncImage::GetPendingGPUUploadCount() > 0 || SCompoundWidget::needsTick(); }

    // --- Input ---
    virtual void onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) override;
    virtual FReply onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) override;
    virtual void onPaint(const Engivix::UI::PaintContext& context) const override;
    
    // --- Actions ---
    void showContextMenu(const glm::vec2& screenPos);
    void createNewBlueprint();
    void createNewBehaviorTree();
    void createNewUIBlueprint();
    void createLuaScript();
    void createCppScript();
    void createLevel();
    void createInputConfig();
    void createAnimGraph();
    void createMaterialInstance(const std::string& parentPath);

    // --- Accessors ---
    const std::set<std::filesystem::path>& GetSelectedPaths() const { return m_selectedPaths; }
    std::filesystem::path GetSelectedPath() const { return m_selectedPaths.empty() ? std::filesystem::path() : *m_selectedPaths.begin(); }
    const std::vector<FContentRoot>& getRoots() const { return m_roots; }
    void createMaterial();
    void createMaterialFromTexture(const std::string& texturePath);
    void openGeneratePBRMaterialDialog();
    void createNewFolder();
    void deleteSelected();
    void promptSafeDeleteAsset(const std::filesystem::path& path, const Engivix::AssetMetadata& meta, const Engivix::AssetReferenceUsage& usage, std::function<void()> onDone);
    void renameSelected();
    void moveOrRenameAsset(const std::string& oldPathStr, const std::string& newPathStr);
    void onImportClicked();
    void onImportFolderClicked();
    void ImportFiles(const std::vector<std::string>& paths, bool showBatchOptions = true);
    void executeBatchImport(const std::vector<std::string>& paths, const Engivix::ImportProfile& profile);
    void registerExternalSourceWatch(const std::string& contentAssetPath, const std::string& sourceFilePath);
    void scanAndWatchTrackedSourcesInDirectory(const std::filesystem::path& dir);
    void reimportAssetWithOptionalNewFile(const std::string& assetPath, const std::string& newSourceFile = "");
    
    // --- Thumbnail Generator ---
    static void EnqueueThumbnailRequest(const std::string& path);
    static void InvalidateThumbnail(const std::string& path);
    static void ProcessNextThumbnailRequest();
    static bool HasPendingThumbnailRequests();
    static void ClearThumbnailQueue();
    static size_t GetActiveThumbnailWrites();
    static void SetOnThumbnailGeneratedCallback(std::function<void(const std::string&, const std::string&)> callback);

    EAssetCategoryFilter getActiveCategoryFilter() const { return m_activeCategoryFilter; }
    void setActiveCategoryFilter(EAssetCategoryFilter filter) { m_activeCategoryFilter = filter; updateCategoryFilterBar(); }
    bool MatchesSearchFilter(const FFileEntry& entry, const std::string& filter);
    
    // --- Layout ---
    virtual glm::vec2 computeContentSize() const override {
        return {600.0f, 400.0f}; // Default size
    }

    // --- Constants ---
    static inline const std::string VirtualRoot = "/All";

private:
    void constructUI();
    void updateTreeView();
    void updateGridView(const std::filesystem::path& path);
    void applyScanResults(const std::vector<FFileEntry>& entries);
    void onGridViewSelectionChanged(const FFileEntry& entry);
    void onGridViewDoubleClicked(const FFileEntry& entry);
    void updateBreadcrumbs();
    void updateNavButtons();
    void saveTreeExpansionState();
    void restoreTreeExpansionState(Ref<FTreeNode> node);
    void syncTreeViewSelection();
    
    // Tree Helper
    void populateTreeRecursive(Ref<FTreeNode> node, const std::filesystem::path& path, int depth);
    Ref<FTreeNode> findTreeNodeForPath(const std::filesystem::path& path);

    // State
    std::vector<FContentRoot> m_roots;
    std::filesystem::path m_currentDirectory;
    std::set<std::filesystem::path> m_selectedPaths;
    
    // Navigation History
    std::stack<std::filesystem::path> m_backStack;
    std::stack<std::filesystem::path> m_forwardStack;
    bool m_isNavigatingHistory = false;

    // Child Widgets
    Ref<SSplitter> m_splitter;
    Ref<STreeView> m_folderTree;
    Ref<SGridView<FFileEntry>> m_assetGrid;
    Ref<SHorizontalBox> m_topBar;
    Ref<SHorizontalBox> m_breadcrumbBar;
    Ref<SHorizontalBox> m_categoryFilterBar;
    Ref<SLabel> m_pathLabel;
    Ref<SSearchBox> m_searchBox;
    std::string m_searchFilter;
    EAssetCategoryFilter m_activeCategoryFilter = EAssetCategoryFilter::All;
    bool m_showRawSources = false;
    
    void updateCategoryFilterBar();
    
    // Callbacks
    std::function<void(const std::string&)> m_onAssetCreated;
    std::function<void(const std::string&)> m_onAssetSelected;
    std::function<void(const std::string&)> m_onAssetDoubleClicked;
    std::function<std::string(const FFileEntry&)> m_thumbnailProvider;
    std::function<void(const std::string&)> m_onCreateLevelRequested;
    
    // Cache
    std::vector<FFileEntry> m_currentFiles;
    
    // Async Scanning
    struct FRegistryScanTask {
        std::string CanonicalDir;
        std::future<void> Future;
    };
    std::future<std::vector<FFileEntry>> m_asyncScanFuture;
    std::vector<FRegistryScanTask> m_registryScanFutures;
    std::filesystem::path m_pendingScanPath;
    bool m_isScanning = false;
    void enqueueRegistryScan(const std::string& dir);
    
    glm::vec2 m_lastMousePos{0, 0};

    // Phase 1 Additions
    bool m_firstTick = true;
    std::set<std::filesystem::path> m_expandedPaths;

    // Synchronization
    std::mutex m_pendingMutex;
    std::vector<FFileEntry> m_pendingResults;
    bool m_isGridPending = false;

    struct FFileChangeEvent {
        std::string Path;
        std::string Action; // "added", "removed", "modified"
    };
    // Synchronization & queues MUST outlive watcher threads (destroyed after m_watchers/m_sourceWatchers)
    std::vector<FFileChangeEvent> m_pendingFileChanges;
    std::mutex m_fileChangesMutex;
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
    std::vector<std::unique_ptr<Engivix::FileWatcher>> m_watchers;

    // External Blender/Source File Watchers (auto-reimport on source change preserving AssetHandle)
    std::unordered_set<std::string> m_watchedSourceDirs;
    std::unordered_map<std::string, std::vector<std::string>> m_sourceToContentAssets;
    std::unordered_map<std::string, std::chrono::steady_clock::time_point> m_pendingSourceReimports;
    std::mutex m_sourceChangesMutex;
    std::vector<std::unique_ptr<Engivix::FileWatcher>> m_sourceWatchers;

    // Masterpiece Enhancements
    Ref<SWidget> m_loadingWidget;
    Ref<SWidget> m_emptyWidget;
    Ref<SButton> m_backBtn;
    Ref<SButton> m_forwardBtn;
    Ref<SButton> m_upBtn;

    std::unordered_map<std::string, std::string> m_unsavedFiles;

    /**
     * @brief Helper to create a new asset file with unique naming.
     * @tparam ContentWriter Functor that takes an ostream& and writes content.
     */
    template<typename ContentWriter>
    std::string createAssetFile(const std::string& baseName, const std::string& extension, ContentWriter writer);
};

} // namespace Engivix::UI





