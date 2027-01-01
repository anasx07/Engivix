#include "EditorApp.h"
#include "Editor/ProjectManager.h"
#include "SContentBrowser.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "EngivixUI/Runtime/Widgets/Visual/SAsyncImage.h"
#include "Editor/Panels/InputConfigEditorPanel/InputConfigEditorPanel.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Core/DerivedDataCache.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Editor/Panels/ReferenceViewerPanel/ReferenceViewerPanel.h"
#include "Editor/Viewport/AssetViewportClient.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "Engivix/Renderer/TextureCompression.h"
#include "Editor/Viewport/AnimViewportClient.h"
#include <stb_image.h>
#include <stb_image_write.h>
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Theming/Style.h"
#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/UI/Widgets/SThumbnailPreview.h"
#include "Editor/Panels/UIEditorPanel/UIEditorPanel.h"
#include "Editor/Panels/MaterialEditorPanel/MaterialEditorPanel.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Editor/Panels/BehaviorTreeEditorPanel/BehaviorTreeEditorPanel.h"
#include "Editor/Panels/AnimGraphEditorPanel/AnimGraphEditorPanel.h"
#include "Editor/Panels/AnimSequenceEditorPanel/AnimSequenceEditorPanel.h"
#include "Editor/Panels/ScriptEditorPanel/ScriptEditorPanel.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Renderer/MaterialSerializer.h"
#include "Engivix/Renderer/MasterMaterialTemplates.h"
#include "Engivix/Renderer/ProceduralTextureGenerator.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scripting/LuaScriptBackend.h"
#include "Engivix/Input.h"
#include "EngivixUI/Runtime/Platform/FileSystemScanner.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Input/InputTypes.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/MeshLODGenerator.h"
#include "Editor/AssetImportWizard.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Editor/EditorUI.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "Editor/NativeDialogs.h"
#include <vector>
#include <atomic>
#include <cctype>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <algorithm>
#include <ranges>
#include <format>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

static std::atomic<int> s_ActiveBatchImports{ 0 };

static bool IsGeneratedLODMeshPath(const std::filesystem::path& p) {
    std::string ext = p.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext != ".obj") return false;

    std::string stem = p.stem().string();
    std::transform(stem.begin(), stem.end(), stem.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    size_t pos = stem.rfind("_lod");
    if (pos == std::string::npos || pos == 0 || pos + 4 >= stem.size()) return false;
    for (size_t i = pos + 4; i < stem.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(stem[i]))) return false;
    }
    return true;
}

static void DeleteCompanionLODFiles(const std::filesystem::path& baseMeshPath) {
    if (IsGeneratedLODMeshPath(baseMeshPath)) return;
    std::filesystem::path parent = baseMeshPath.parent_path();
    std::string stem = baseMeshPath.stem().string();
    std::error_code ec;

    auto removeOneLod = [&](const std::filesystem::path& lodPath) {
        if (!std::filesystem::exists(lodPath, ec)) return;
        std::string lodStr = lodPath.generic_string();
        Engivix::AssetHandle h = Engivix::AssetRegistry::GetHandleFromPath(lodStr);
        if (h != 0) {
            Engivix::AssetRegistry::SafeDeleteAsset(h, 0);
        }
        std::filesystem::remove(lodPath, ec);
        std::filesystem::remove(lodStr + ".meta", ec);
    };

    for (int i = 1; i <= 8; ++i) {
        removeOneLod(parent / (stem + "_LOD" + std::to_string(i) + ".obj"));
    }
}

static void MoveCompanionLODFiles(const std::filesystem::path& oldBasePath, const std::filesystem::path& newBasePath) {
    if (IsGeneratedLODMeshPath(oldBasePath)) return;
    std::filesystem::path oldParent = oldBasePath.parent_path();
    std::filesystem::path newParent = newBasePath.parent_path();
    std::string oldStem = oldBasePath.stem().string();
    std::string newStem = newBasePath.stem().string();
    std::error_code ec;
    std::vector<std::string> movedLodPaths;

    for (int i = 1; i <= 8; ++i) {
        std::filesystem::path oldLod = oldParent / (oldStem + "_LOD" + std::to_string(i) + ".obj");
        if (!std::filesystem::exists(oldLod, ec)) continue;
        std::filesystem::path newLod = newParent / (newStem + "_LOD" + std::to_string(i) + ".obj");
        std::filesystem::rename(oldLod, newLod, ec);
        if (ec) continue;
        if (std::filesystem::exists(oldLod.string() + ".meta", ec)) {
            std::filesystem::rename(oldLod.string() + ".meta", newLod.string() + ".meta", ec);
        }
        Engivix::AssetRegistry::OnAssetMoved(oldLod.generic_string(), newLod.generic_string());
        movedLodPaths.push_back(newLod.generic_string());
    }

    if (!movedLodPaths.empty()) {
        std::string newMetaPath = newBasePath.generic_string() + ".meta";
        if (std::filesystem::exists(newMetaPath, ec)) {
            try {
                nlohmann::json meta;
                { std::ifstream in(newMetaPath); if (in.is_open()) in >> meta; }
                meta["LODFiles"] = movedLodPaths;
                std::ofstream out(newMetaPath);
                if (out.is_open()) out << meta.dump(4);
            } catch (...) {}
        }
    }
}

static bool IsSubpathOf(const std::filesystem::path& path, const std::filesystem::path& base) {
    auto r1 = path.root_name().string();
    auto r2 = base.root_name().string();
    if (_stricmp(r1.c_str(), r2.c_str()) != 0) return false;
    try {
        std::error_code ec;
        auto rel = std::filesystem::relative(path, base, ec);
        if (ec) return false;
        auto relStr = rel.string();
        return !relStr.empty() && relStr.find("..") == std::string::npos;
    } catch (...) {
        return false;
    }
}

static std::vector<std::string> s_ThumbnailQueue;
static std::set<std::string> s_ThumbnailRequested;
static std::mutex s_ThumbnailMutex;
static std::atomic<size_t> s_ActiveThumbnailWrites{0};
static std::function<void(const std::string&, const std::string&)> s_OnThumbnailGenerated = nullptr;
static std::unordered_map<std::string, int> s_ThumbnailRetries;

SContentBrowser::SContentBrowser() {
    constructUI();
    m_currentDirectory = VirtualRoot;
    updateNavButtons();
    refresh();
}

SContentBrowser::~SContentBrowser() {
    if (m_alive) {
        m_alive->store(false, std::memory_order_release);
    }
    SetOnThumbnailGeneratedCallback(nullptr);
    m_watchers.clear();
    m_sourceWatchers.clear();
    m_registryScanFutures.clear();
}

void SContentBrowser::enqueueRegistryScan(const std::string& dir) {
    if (dir.empty() || dir == VirtualRoot) return;
    // Prune completed futures without blocking UI thread
    m_registryScanFutures.erase(
        std::remove_if(m_registryScanFutures.begin(), m_registryScanFutures.end(), [](const FRegistryScanTask& task) {
            return !task.Future.valid() || task.Future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready;
        }),
        m_registryScanFutures.end()
    );

    const std::string canonicalDir = Engivix::AssetRegistry::CanonicalizePath(dir);
    if (canonicalDir.empty()) return;

    // Skip spawning a redundant scan if an active task already scans this directory or an ancestor root
    for (const auto& active : m_registryScanFutures) {
        if (active.CanonicalDir == canonicalDir) {
            return;
        }
        if (canonicalDir.size() > active.CanonicalDir.size() &&
            canonicalDir.compare(0, active.CanonicalDir.size(), active.CanonicalDir) == 0 &&
            (active.CanonicalDir == "/" || canonicalDir[active.CanonicalDir.size()] == '/')) {
            return;
        }
    }

    // Avoid spawning excessive concurrent scans
    if (m_registryScanFutures.size() < 4) {
        m_registryScanFutures.push_back({canonicalDir, Engivix::AssetRegistry::ScanDirectoryAsync(dir)});
    }
}

void SContentBrowser::addRoot(const std::string& name, const std::filesystem::path& path, const std::string& icon) {
    auto absPath = std::filesystem::absolute(path).lexically_normal();
    m_roots.push_back({name, absPath, icon});
    
    // Asynchronously scan the root directory without blocking UI thread on ~future
    enqueueRegistryScan(absPath.string());

    // Create and start a file watcher for this physical root path
    auto alive = m_alive;
    auto watcher = std::make_unique<Engivix::FileWatcher>(absPath.string(), [this, alive](const std::string& changedPath, const std::string& action) {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        std::lock_guard<std::mutex> lock(m_fileChangesMutex);
        m_pendingFileChanges.push_back({changedPath, action});
    });
    watcher->Start();
    m_watchers.push_back(std::move(watcher));

    updateTreeView();
    refresh();
    syncTreeViewSelection();
}

void SContentBrowser::clearRoots() {
    m_watchers.clear();
    m_roots.clear();
    m_currentDirectory = VirtualRoot;
    std::stack<std::filesystem::path>().swap(m_backStack);
    std::stack<std::filesystem::path>().swap(m_forwardStack);
    updateTreeView();
}

void SContentBrowser::setRootDirectory(const std::filesystem::path& path) {
    clearRoots();
    addRoot("Content", path, "home");
    navigateTo(path);
}

void SContentBrowser::updateNavButtons() {
    if (m_backBtn) m_backBtn->enabled(!m_backStack.empty());
    if (m_forwardBtn) m_forwardBtn->enabled(!m_forwardStack.empty());
    if (m_upBtn) m_upBtn->enabled(m_currentDirectory.string() != VirtualRoot);
}

void SContentBrowser::constructUI() {
    Engivix::AssetRegistry::SetThumbnailInvalidatedCallback([](const std::string& path) {
        SContentBrowser::InvalidateThumbnail(path);
    });

    auto alive = m_alive;
    SetOnThumbnailGeneratedCallback([this, alive](const std::string& assetPath, const std::string& cachePath) {
        if (!alive || !alive->load(std::memory_order_acquire)) return;
        SAssetTile::UpdateTileThumbnail(assetPath, cachePath);
        if (m_assetGrid) {
            m_assetGrid->invalidate(EInvalidateReason::Paint, false);
        }
    });

    auto mainVertical = Engivix::UI::VStack();
    Style FolderIconStyle = Style().Size(48).Color(glm::vec4(1.0f));
    
    m_topBar = Engivix::UI::HStack();
    m_topBar->spacing(3.0f);
    auto addNavBtn = [&](const std::string& iconName, std::function<void()> onClick, Ref<SButton>& outBtn) {
        auto btn = SNew(SButton).style(editor::EditorStyles::IconButton()).widget;
        auto icon = Engivix::UI::Icon(iconName).iconSize(14).color(editor::EditorColors::TextPrimary);
        btn->setContent(icon);
        btn->onClicked(onClick);
        btn->w(24.0f).h(24.0f);
        m_topBar->addSlot(btn).autoWidth().vCenter().p(1, 0);
        outBtn = btn;
        return btn;
    };

    addNavBtn(Engivix::UI::ContentBrowser::Icons::NavBack, [this]() { navigateBack(); }, m_backBtn);
    addNavBtn(Engivix::UI::ContentBrowser::Icons::NavForward, [this]() { navigateForward(); }, m_forwardBtn);
    addNavBtn(Engivix::UI::ContentBrowser::Icons::NavUp, [this]() { navigateUp(); }, m_upBtn);
    m_backBtn->enabled(false);
    m_forwardBtn->enabled(false);
    
    auto refreshBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).widget;
    refreshBtn->setContent(Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::Refresh).iconSize(14).color(editor::EditorColors::TextPrimary));
    refreshBtn->onClicked([this](){ refresh(); });
    refreshBtn->w(24.0f).h(24.0f);
    m_topBar->addSlot(refreshBtn).autoWidth().vCenter().p(1, 0);
    
    auto menuBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).widget;
    menuBtn->setContent(Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::Menu).iconSize(14).color(editor::EditorColors::TextPrimary));
    menuBtn->w(24.0f).h(24.0f);
    m_topBar->addSlot(menuBtn).autoWidth().vCenter().p(1, 0);

    // Subtle 1px separator
    auto sep1 = Engivix::UI::Box().w(1.0f).h(16.0f)[Engivix::UI::Border().color(editor::EditorColors::BorderSubtle)];
    m_topBar->addSlot(sep1).autoWidth().vCenter().p(3, 0);

    m_breadcrumbBar = Engivix::UI::HStack();
    m_breadcrumbBar->spacing(2.0f);

    auto addBtn = SNew(SButton).style(editor::EditorStyles::AddButton()).widget;
    addBtn->h(24.0f);
    addBtn->setContent(Engivix::UI::HStack().spacing(4).vCenter().Children(
        Engivix::UI::Icon("plus").iconSize(12).color(glm::vec4(1.0f)),
        Engivix::UI::Text("Add").color(glm::vec4(1.0f)).bold().fontSize(12.0f).vCenter()
    ).widget);
    addBtn->onClicked([this]() { showContextMenu(m_lastMousePos); });
    m_topBar->addSlot(addBtn).autoWidth().vCenter().p(2, 0);

    auto importBtn = SNew(SButton).style(editor::EditorStyles::SecondaryButton()).widget;
    importBtn->h(24.0f);
    importBtn->setContent(Engivix::UI::HStack().spacing(4).vCenter().Children(
        Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::Import).iconSize(13).color(editor::EditorColors::TextPrimary).vCenter(),
        Engivix::UI::Text("Import").color(editor::EditorColors::TextPrimary).fontSize(12.0f).vCenter()
    ).widget);
    importBtn->onClicked([this]() { onImportClicked(); });
    m_topBar->addSlot(importBtn).autoWidth().vCenter().p(2, 0);

    auto importFolderBtn = SNew(SButton).style(editor::EditorStyles::SecondaryButton()).widget;
    importFolderBtn->h(24.0f);
    importFolderBtn->setContent(Engivix::UI::HStack().spacing(4).vCenter().Children(
        Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::Folder).iconSize(13).color(editor::EditorColors::TextPrimary).vCenter(),
        Engivix::UI::Text("Import Folder").color(editor::EditorColors::TextPrimary).fontSize(12.0f).vCenter()
    ).widget);
    importFolderBtn->onClicked([this]() { onImportFolderClicked(); });
    m_topBar->addSlot(importFolderBtn).autoWidth().vCenter().p(2, 0);

    auto saveAllBtn = SNew(SButton).style(editor::EditorStyles::SecondaryButton()).widget;
    saveAllBtn->h(24.0f);
    saveAllBtn->setContent(Engivix::UI::HStack().spacing(4).vCenter().Children(
        Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::Save).iconSize(13).color(editor::EditorColors::TextPrimary).vCenter(),
        Engivix::UI::Text("Save All").color(editor::EditorColors::TextPrimary).fontSize(12.0f).vCenter()
    ).widget);
    saveAllBtn->onClicked([this]() {
        if (m_unsavedFiles.empty()) return;
        for (auto& [path, content] : m_unsavedFiles) {
            std::ofstream file(path);
            if (file.is_open()) {
                file << content;
                file.close();
            }
        }
        m_unsavedFiles.clear();
        Engivix::UI::UILogger::info("Saved all unsaved assets.");
        refresh();
    });
    m_topBar->addSlot(saveAllBtn).autoWidth().vCenter().p(2, 0);

    auto sep2 = Engivix::UI::Box().w(1.0f).h(16.0f)[Engivix::UI::Border().color(editor::EditorColors::BorderSubtle)];
    m_topBar->addSlot(sep2).autoWidth().vCenter().p(3, 0);

    m_topBar->addSlot(m_breadcrumbBar).grow(1.0f).vCenter().p(2, 0);
    
    m_searchBox = SNew(SSearchBox).placeholder("Search assets...").addClass("pill-search").style(Engivix::UI::Theme::searchBoxStyle());
    m_searchBox->constraints().width(Engivix::UI::Layout::Absolute(200.0f));
    m_searchBox->h(24.0f);
    m_searchBox->onTextChanged([this](const std::string& text) {
        m_searchFilter = text;
        refresh();
    });
    m_topBar->addSlot(m_searchBox).basis(200.0f).grow(0.0f).p(2, 2, 6, 2).vCenter();
    
    auto barBorder = Engivix::UI::Border().color(editor::EditorColors::BackgroundLight).content(m_topBar).p(4.0f, 2.0f);
    auto topContainer = Engivix::UI::Box().h(34.0f)[barBorder];
    mainVertical->addSlot(topContainer).autoHeight();

    m_categoryFilterBar = SNew(SHorizontalBox);
    m_categoryFilterBar->spacing(4.0f);
    updateCategoryFilterBar();
    auto filterBarBorder = Engivix::UI::Border()
        .color(editor::EditorColors::BackgroundDark * 0.95f)
        .p(6.0f, 2.0f)
        .content(m_categoryFilterBar);
    auto filterContainer = Engivix::UI::Box().h(28.0f)[filterBarBorder];
    mainVertical->addSlot(filterContainer).autoHeight();
    
    m_splitter = SNew(SSplitter).orientation(ESplitDirection::Horizontal).style(editor::EditorStyles::SplitterStyle());
    m_folderTree = SNew(STreeView);
    m_folderTree->style(editor::EditorStyles::TreeStyle());
    m_folderTree->onSelectionChanged([this](Ref<FTreeNode> node, Engivix::UI::EInputMods mods) {
        if (node && node->id != m_currentDirectory.string()) {
            navigateTo(node->id);
        }
    });

    m_folderTree->onNodeExpanded([this](Ref<FTreeNode> node) {
        std::error_code ec;
        bool isEmpty = true;
        if (std::filesystem::exists(node->id, ec) && std::filesystem::is_directory(node->id, ec)) {
            isEmpty = std::filesystem::is_empty(node->id, ec);
        }
        node->icon = Engivix::UI::ContentBrowser::GetFolderIcon(true, isEmpty);
        if (node && node->children.size() == 1 && node->children[0]->id == "__LOD_DUMMY__") {
            node->children.clear();
            populateTreeRecursive(node, node->id, 0);
            m_folderTree->invalidateVisibleNodesCache();
        }
    });
    m_folderTree->onNodeCollapsed([this](Ref<FTreeNode> node) {
        std::error_code ec;
        bool isEmpty = true;
        if (std::filesystem::exists(node->id, ec) && std::filesystem::is_directory(node->id, ec)) {
            isEmpty = std::filesystem::is_empty(node->id, ec);
        }
        node->icon = Engivix::UI::ContentBrowser::GetFolderIcon(false, isEmpty);
    });
    m_splitter->addSlot(m_folderTree).size(0.22f).min(180.0f);

    auto gridContainer = Engivix::UI::Border().color(editor::EditorColors::PanelBackground);
    m_assetGrid = SNew(SGridView<FFileEntry>).cellSize(100, 130).gap(10).autoColumns(true);
    m_assetGrid->onMultiSelectionChanged([this](const std::vector<FFileEntry>& entries) {
        m_selectedPaths.clear();
        for (const auto& e : entries) {
            m_selectedPaths.insert(e.Path);
        }
        if (!entries.empty() && m_onAssetSelected) {
            m_onAssetSelected(entries.back().Path);
        }
        if (m_assetGrid) {
            m_assetGrid->invalidate(EInvalidateReason::Paint, false);
        }
    });
    m_assetGrid->onBackgroundContextMenuRequested([this](){ 
        m_selectedPaths.clear(); 
        if (m_assetGrid) {
            m_assetGrid->invalidate(EInvalidateReason::Paint, false);
        }
        showContextMenu(m_lastMousePos); 
    });
    m_assetGrid->onBackgroundClicked([this](){ 
        m_selectedPaths.clear(); 
        if (m_assetGrid) {
            m_assetGrid->invalidate(EInvalidateReason::Paint, false);
        }
        refresh(); 
    });
    m_assetGrid->onGenerateCell([this](int row, int col, const FFileEntry& entry) -> Ref<SWidget> {
        auto tile = CreateRef<SAssetTile>();
        SAssetTile::RegisterTile(entry.Path, tile);
        tile->onThumbnailRequest([this](const std::string& path) { EnqueueThumbnailRequest(path); });
        tile->entry(entry).thumbnailProvider(m_thumbnailProvider);
        tile->selected(TAttribute<bool>([this, p = entry.Path]() { return m_selectedPaths.contains(p); }));
        tile->onDoubleClicked([this, entry](){ onGridViewDoubleClicked(entry); });
        tile->onClicked([this, entry](){ onGridViewSelectionChanged(entry); });
        tile->onRightClicked([this, entry](){ 
            onGridViewSelectionChanged(entry); 
            showContextMenu(m_lastMousePos); 
        });
        tile->onAssetMoved([this](const std::string& oldPath, const std::string& newPath) {
            moveOrRenameAsset(oldPath, newPath);
        });
        tile->onDragDetected([this, entry](const FDragDropEvent& event) {
            auto op = std::make_shared<FDragDropOperation>();
            op->setTag("Asset");
            op->setPayload(entry.Path);
            
            // Create a rich preview identical to the tile
            auto previewTile = CreateRef<SAssetTile>();
            previewTile->onThumbnailRequest([this](const std::string& path) { EnqueueThumbnailRequest(path); });
            previewTile->entry(entry).thumbnailProvider(m_thumbnailProvider);
            
            Ref<SWidget> previewContent = previewTile;
            size_t count = m_selectedPaths.size();
            if (count > 1) {
                // Multi-selection badge preview
                previewContent = SNew(SOverlay)
                    + oSlot()[ previewTile ]
                    + oSlot().hRight().vTop().padding(FMargin{0, 4, 4, 0})[
                        SNew(SBorder)
                            .backgroundColor(glm::vec4{0.2f, 0.5f, 0.9f, 0.95f})
                            .cornerRadius(8.0f)
                            .padding(FMargin{6, 2, 6, 2})
                            [
                                SNew(STextBlock)
                                    .text("+" + std::to_string(count))
                                    .fontSize(10)
                                    .bold()
                                    .color(glm::vec4{1.0f, 1.0f, 1.0f, 1.0f})
                            ]
                    ];
            }

            // Wrap in a box to enforce fixed size matching the grid cells (100x130)
            auto preview = SNew(SBox)
                .widthOverride(100)
                .heightOverride(130)
                .content(previewContent);
                
            op->setVisualPreview(preview);
            return op;
        });
        return tile;
    });
        
    m_loadingWidget = Engivix::UI::Box().hCenter().vCenter().Children(
        Engivix::UI::Text("Loading...").fontSize(16).color(editor::EditorColors::TextSecondary)
    ).widget;
    m_loadingWidget->setVisibility(EVisibility::Collapsed);

    m_emptyWidget = Engivix::UI::Box().hCenter().vCenter().Children(
        Engivix::UI::VStack().Children(
            Engivix::UI::Box().autoHeight().hCenter().Children(Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::FolderClosedEmpty).WithStyle(FolderIconStyle)),
            Engivix::UI::Box().autoHeight().hCenter().p(0, 10, 0, 0).Children(Engivix::UI::Text("This folder is empty").fontSize(14).color(editor::EditorColors::TextDisabled))
        )
    ).widget;
    m_emptyWidget->setVisibility(EVisibility::Collapsed);

    auto gridOverlay = SNew(SOverlay)
        + oSlot().fill()[ m_assetGrid ]
        + oSlot().fill()[ m_loadingWidget ]
        + oSlot().fill()[ m_emptyWidget ];
    
    gridContainer->p(12);
    gridContainer->setContent(gridOverlay);
    m_splitter->addSlot(gridContainer).size(0.8f);
    mainVertical->addSlot(m_splitter).grow(1.0f);
    setContent(mainVertical);
}

void SContentBrowser::navigateTo(const std::filesystem::path& path) {
    if (m_currentDirectory != path) {
        m_backStack.push(m_currentDirectory);
        while (!m_forwardStack.empty()) m_forwardStack.pop();
    }
    m_currentDirectory = path;
    updateNavButtons();
    refresh();
    syncTreeViewSelection();
}

void SContentBrowser::refresh() {
    if (m_currentDirectory.string() == VirtualRoot) {
        std::vector<FFileEntry> entries;
        for (const auto& root : m_roots) {
            FFileEntry e; e.Name = root.Name; e.Path = root.Path.string(); e.IsDirectory = true; e.Type = EFileType::Directory;
            entries.push_back(e);
        }
        applyScanResults(entries);
        return;
    }

    if (!std::filesystem::exists(m_currentDirectory)) return;
    
    // Update lightweight asset metadata for this folder asynchronously without blocking UI thread
    enqueueRegistryScan(m_currentDirectory.string());

    m_loadingWidget->setVisibility(EVisibility::SelfHitTestInvisible);
    m_emptyWidget->setVisibility(EVisibility::Collapsed);
    std::vector<FFileEntry> entries = FileSystemScanner::ScanDirectory(m_currentDirectory.string());
    
    entries.erase(std::remove_if(entries.begin(), entries.end(), [](const FFileEntry& e) {
        if (e.IsDirectory) return false;
        if (IsGeneratedLODMeshPath(e.Path)) return true;
        std::string ext = e.Extension;
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
        static const std::vector<std::string> allowedExts = {
            ".lua", ".cpp", ".h", ".hpp", ".cs", ".exlvl", ".scene",
            ".exasset", ".exprefab", ".exbp", ".exui", ".exgui", ".exiui", ".igui", ".exmat", ".exbt", ".exanim", ".bvh", ".anim", ".input",
            ".png", ".jpg", ".jpeg", ".tga", ".bmp", ".dds", ".webp", ".obj", ".fbx", ".gltf", ".glb", ".exmesh", ".exskel", ".exphysasset",
            ".wav", ".mp3", ".ogg", ".exproj"
        };
        return std::find(allowedExts.begin(), allowedExts.end(), ext) == allowedExts.end();
    }), entries.end());

    std::string currentDirStr = m_currentDirectory.string();
    std::replace(currentDirStr.begin(), currentDirStr.end(), '\\', '/');

    for (auto it = m_unsavedFiles.begin(); it != m_unsavedFiles.end(); ) {
        std::filesystem::path p(it->first);
        if (std::filesystem::exists(p)) {
            it = m_unsavedFiles.erase(it);
        } else {
            std::string parentStr = p.parent_path().string();
            std::replace(parentStr.begin(), parentStr.end(), '\\', '/');
            if (parentStr == currentDirStr) {
                FFileEntry fileEntry;
                fileEntry.Name = p.filename().string();
                fileEntry.Path = it->first;
                fileEntry.Extension = p.extension().string();
                fileEntry.IsDirectory = false;
                fileEntry.IsDirty = true;
                
                std::string ext = fileEntry.Extension;
                std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
                
                if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".dds" || ext == ".webp") fileEntry.Type = EFileType::Texture;
                else if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".exmesh") fileEntry.Type = EFileType::Model;
                else if (ext == ".wav" || ext == ".mp3" || ext == ".ogg") fileEntry.Type = EFileType::Audio;
                else if (ext == ".lua" || ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cs") fileEntry.Type = EFileType::Script;
                else if (ext == ".scene" || ext == ".exlvl") fileEntry.Type = EFileType::Scene;
                else if (ext == ".exprefab") fileEntry.Type = EFileType::Prefab;
                else if (ext == ".exbp") fileEntry.Type = EFileType::Blueprint;
                else if (ext == ".exmat") fileEntry.Type = EFileType::Material;
                else if (ext == ".exbt") fileEntry.Type = EFileType::Asset;
                else if (ext == ".exanim" || ext == ".bvh" || ext == ".anim") fileEntry.Type = EFileType::Animation;
                else if (ext == ".exasset" || ext == ".exskel" || ext == ".exphysasset") fileEntry.Type = EFileType::Asset;
                else if (ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui") fileEntry.Type = EFileType::Asset;
                else fileEntry.Type = EFileType::File;

                entries.push_back(fileEntry);
            }
            ++it;
        }
    }

    std::sort(entries.begin(), entries.end(), [](const FFileEntry& a, const FFileEntry& b) {
        if (a.IsDirectory != b.IsDirectory) return a.IsDirectory;
        return a.Name < b.Name;
    });

    // Auto-enqueue thumbnail generation for visual assets (Material, Blueprint, Mesh, Animation) that lack a cached thumbnail on disk
    for (const auto& entry : entries) {
        if (entry.IsDirectory) continue;
        if (entry.Type == EFileType::Material || entry.Type == EFileType::Model || entry.Type == EFileType::Blueprint || entry.Type == EFileType::Animation || entry.Type == EFileType::Asset) {
            Engivix::AssetMetadata meta;
            bool hasMeta = Engivix::AssetRegistry::GetAssetData(entry.Path, meta);
            bool hasCached = false;
            if (hasMeta && meta.Handle != 0) {
                hasCached = Engivix::AssetRegistry::HasCachedThumbnail(meta.Handle);
            } else if (hasMeta && !meta.ThumbnailPath.empty()) {
                hasCached = !Engivix::AssetRegistry::ResolveThumbnailPath(0, meta.ThumbnailPath).empty();
            }
            if (!hasCached) {
                EnqueueThumbnailRequest(entry.Path);
            }
        }
    }

    applyScanResults(entries);
}

void SContentBrowser::applyScanResults(const std::vector<FFileEntry>& entries) {
    m_loadingWidget->setVisibility(EVisibility::Collapsed);

    std::vector<FFileEntry> filteredEntries;
    for (const auto& entry : entries) {
        if (!entry.IsDirectory && AssetRegistry::IsRawSourceWithCookedCompanion(entry.Path)) {
            if (!m_showRawSources) {
                continue;
            }
            if (MatchesSearchFilter(entry, m_searchFilter)) {
                FFileEntry badged = entry;
                badged.Name += " [Source]";
                filteredEntries.push_back(std::move(badged));
            }
            continue;
        }
        if (MatchesSearchFilter(entry, m_searchFilter)) {
            filteredEntries.push_back(entry);
        }
    }

    m_assetGrid->setItems(filteredEntries);
    m_emptyWidget->setVisibility(filteredEntries.empty() ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed);
    updateBreadcrumbs();
}

void SContentBrowser::updateBreadcrumbs() {
    if (!m_breadcrumbBar) return;
    m_breadcrumbBar->clearSlots();
    auto addCrumb = [&](const std::string& name, const std::string& fullPath, bool isLast) {
        auto btn = SNew(SButton).style(editor::EditorStyles::FlatButton()).widget;
        auto textColor = isLast ? editor::EditorColors::TextPrimary : editor::EditorColors::TextSecondary;
        btn->setContent(Engivix::UI::Text(name).color(textColor).fontSize(12.5f).vCenter()); 
        btn->onClicked([this, fullPath]() { navigateTo(fullPath); });
        btn->h(22.0f);
        btn->padding(5.0f, 1.0f); 
        m_breadcrumbBar->addSlot(btn).autoWidth().vCenter().p(1, 0);
        if (!isLast) {
            auto sep = Engivix::UI::Icon(Engivix::UI::ContentBrowser::Icons::ChevronRight).iconSize(11).color(editor::EditorColors::TextDisabled);
            m_breadcrumbBar->addSlot(sep).autoWidth().vCenter().p(1, 0);
        }
    };

    bool isAtVirtualRoot = m_currentDirectory.string() == VirtualRoot;
    addCrumb("All", VirtualRoot, isAtVirtualRoot);
    if (!isAtVirtualRoot) {
        const FContentRoot* activeRoot = nullptr;
        size_t longestMatch = 0;
        for (const auto& r : m_roots) {
            if (IsSubpathOf(m_currentDirectory, r.Path)) {
                if (r.Path.string().length() > longestMatch) {
                    longestMatch = r.Path.string().length();
                    activeRoot = &r;
                }
            }
        }
        if (activeRoot) {
            std::filesystem::path relPath = std::filesystem::relative(m_currentDirectory, activeRoot->Path);
            if (relPath == ".") relPath = "";
            std::vector<std::string> segments;
            for (auto& part : relPath) if (!part.empty() && part != ".") segments.push_back(part.string());
            addCrumb(activeRoot->Name, activeRoot->Path.string(), segments.empty());
            std::filesystem::path accumulated = activeRoot->Path;
            for (size_t i = 0; i < segments.size(); ++i) {
                accumulated /= segments[i];
                addCrumb(segments[i], accumulated.string(), i == segments.size() - 1);
            }
        }
    }

    // Direct path entry edit button
    auto editBtn = SNew(SButton).style(editor::EditorStyles::IconButton()).widget;
    editBtn->w(20.0f).h(20.0f);
    editBtn->setContent(Engivix::UI::Icon("edit-2").iconSize(12).color(editor::EditorColors::TextSecondary));
    editBtn->onClicked([this]() {
        Ref<SFormDialog> dialog;
        SAssignNew(dialog, SFormDialog);
        dialog->construct();
        dialog->title("Navigate To Path");
        dialog->size({400, 150});
        
        auto namePtr = std::make_shared<std::string>(m_currentDirectory.string());
        auto nameInput = SNew(SEditableText).text(*namePtr).onTextChanged([namePtr](const std::string& v) { *namePtr = v; });
        dialog->addInputSection("Target Path:", nameInput);
        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
        dialog->addAction("Go", [this, dialog, namePtr]() mutable {
            std::string finalPath = *namePtr;
            if (!finalPath.empty()) {
                navigateTo(finalPath);
            }
            dialog->close(true);
        });
        dialog->show();
    });
    m_breadcrumbBar->addSlot(editBtn).autoWidth().vCenter().p(4, 0);
}

void SContentBrowser::onGridViewSelectionChanged(const FFileEntry& entry) {
    bool ctrlHeld = Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftControl)
                 || Engivix::Input::IsKeyPressed(Engivix::KeyCode::RightControl);
    if (ctrlHeld) {
        auto it = m_selectedPaths.find(entry.Path);
        if (it != m_selectedPaths.end())
            m_selectedPaths.erase(it);
        else
            m_selectedPaths.insert(entry.Path);
    } else {
        m_selectedPaths.clear();
        m_selectedPaths.insert(entry.Path);
    }
    if (m_assetGrid) {
        m_assetGrid->invalidate(EInvalidateReason::Paint, false);
    }
    if (m_onAssetSelected) m_onAssetSelected(entry.Path);
}

void SContentBrowser::onGridViewDoubleClicked(const FFileEntry& entry) {
    if (entry.IsDirectory) navigateTo(entry.Path);
    else if (entry.Extension == ".exui" || entry.Extension == ".exgui" || entry.Extension == ".exiui" || entry.Extension == ".igui") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::UIEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".exmat") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::MaterialEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".exbp") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::BlueprintEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".exbt") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::BehaviorTreeEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".exanimgraph") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::AnimGraphEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".exanim" || entry.Extension == ".bvh" || entry.Extension == ".anim") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        bool isGraph = false;
        try {
            if (std::filesystem::exists(entry.Path)) {
                std::ifstream f(entry.Path);
                if (f.is_open()) {
                    nlohmann::json j;
                    f >> j;
                    if (j.contains("nodes") && j["nodes"].is_array()) {
                        isGraph = true;
                    }
                }
            }
        } catch (...) {}
        if (isGraph) {
            Engivix::AnimGraphEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
        } else {
            Engivix::AnimSequenceEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
        }
    }
    else if (entry.Extension == ".lua" || entry.Extension == ".cpp" || entry.Extension == ".h" || entry.Extension == ".hpp") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::ScriptEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".input") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        Engivix::InputConfigEditorPanel::OpenAsset(&app.GetEditorUI(), entry.Path);
    }
    else if (entry.Extension == ".exlvl" || entry.Extension == ".escene" || entry.Extension == ".scene") {
        auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
        app.PromptSaveDirtyContent([path = entry.Path]() {
            Engivix::Application::Get().SubmitPostFrameTask([path]() {
                Engivix::Application::Get().LoadScene(path);
            });
        });
    }
    else if (m_onAssetDoubleClicked) m_onAssetDoubleClicked(entry.Path);
}

void SContentBrowser::navigateBack() {
    if (m_backStack.empty()) return;
    m_forwardStack.push(m_currentDirectory);
    m_currentDirectory = m_backStack.top();
    m_backStack.pop();
    updateNavButtons();
    refresh();
}

void SContentBrowser::navigateForward() {
    if (m_forwardStack.empty()) return;
    m_backStack.push(m_currentDirectory);
    m_currentDirectory = m_forwardStack.top();
    m_forwardStack.pop();
    updateNavButtons();
    refresh();
}

void SContentBrowser::navigateUp() {
    if (m_currentDirectory.string() == VirtualRoot) return;
    bool isAtRoot = false;
    for (const auto& r : m_roots) {
        std::error_code ec;
        if (std::filesystem::equivalent(m_currentDirectory, r.Path, ec) || m_currentDirectory == r.Path) {
            isAtRoot = true;
            break;
        }
    }
    if (isAtRoot) {
        navigateTo(VirtualRoot);
    } else if (m_currentDirectory.has_parent_path()) {
        auto parent = m_currentDirectory.parent_path();
        bool isWithinRoot = false;
        std::string parentStr = parent.lexically_normal().string();
        for (const auto& r : m_roots) {
            std::string rootStr = r.Path.lexically_normal().string();
            if (parentStr.rfind(rootStr, 0) == 0 || parentStr == rootStr) {
                isWithinRoot = true;
                break;
            }
        }
        if (isWithinRoot) {
            navigateTo(parent);
        } else {
            navigateTo(VirtualRoot);
        }
    }
}

void SContentBrowser::onTick(float deltaTime) {
    SCompoundWidget::onTick(deltaTime);
    if (m_isGridPending) {
        std::vector<FFileEntry> results;
        { std::lock_guard<std::mutex> lock(m_pendingMutex); results = std::move(m_pendingResults); m_isGridPending = false; }
        applyScanResults(results);
        scanAndWatchTrackedSourcesInDirectory(m_currentDirectory);
    }
    if (m_firstTick) { m_firstTick = false; updateTreeView(); }

    // Process pending filesystem changes from our multi-threaded OS-level file watcher
    // Defer while a batch ImportFiles job is actively writing textures, materials, LODs, and .meta files
    std::vector<FFileChangeEvent> fileChanges;
    if (s_ActiveBatchImports.load(std::memory_order_acquire) == 0) {
        std::lock_guard<std::mutex> lock(m_fileChangesMutex);
        if (!m_pendingFileChanges.empty()) {
            fileChanges = std::move(m_pendingFileChanges);
            m_pendingFileChanges.clear();
        }
    }

    if (!fileChanges.empty()) {
        bool needsRefresh = false;
        bool needsTreeUpdate = false;
        std::unordered_set<std::string> seenFileEvents;

        for (const auto& change : fileChanges) {
            std::string normalizedPath = change.Path;
            std::replace(normalizedPath.begin(), normalizedPath.end(), '\\', '/');

            // Skip all .meta files from triggering asset pipelines or thumbnail requests
            if (normalizedPath.ends_with(".meta") || normalizedPath.find(".meta.") != std::string::npos) {
                continue;
            }

            std::string eventKey = change.Action + "|" + normalizedPath;
            std::transform(eventKey.begin(), eventKey.end(), eventKey.begin(), ::tolower);
            if (!seenFileEvents.insert(eventKey).second) {
                continue;
            }

            if (change.Action == "added") {
                std::error_code ec;
                if (std::filesystem::is_directory(normalizedPath, ec)) {
                    needsTreeUpdate = true;
                } else {
                    Engivix::AssetType type = Engivix::AssetRegistry::DetermineAssetType(normalizedPath);
                    if (type != Engivix::AssetType::Unknown) {
                        // Automatically trigger background asset import
                        Engivix::AssetManager::ImportAsset(normalizedPath);
                        
                        // Request a progressive thumbnail redraw only for visible 3D visual assets (skip hidden _LOD*.obj files)
                        if (!IsGeneratedLODMeshPath(normalizedPath) &&
                            (type == Engivix::AssetType::Blueprint || type == Engivix::AssetType::Material || type == Engivix::AssetType::Mesh)) {
                            {
                                std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
                                s_ThumbnailRequested.erase(normalizedPath);
                            }
                            EnqueueThumbnailRequest(normalizedPath);
                        }
                    }
                }
                needsRefresh = true;
            }
            else if (change.Action == "removed") {
                Engivix::AssetMetadata metadata;
                if (Engivix::AssetRegistry::GetAssetData(normalizedPath, metadata)) {
                    Engivix::AssetRegistry::UnregisterAsset(metadata.Handle);
                    if (!metadata.ThumbnailPath.empty() && std::filesystem::exists(metadata.ThumbnailPath)) {
                        std::filesystem::remove(metadata.ThumbnailPath);
                    }
                }
                
                // If the removed path was in our selected paths, remove it
                m_selectedPaths.erase(normalizedPath);

                needsTreeUpdate = true;
                needsRefresh = true;
            }
            else if (change.Action == "modified") {
                std::error_code ec;
                if (!std::filesystem::is_directory(normalizedPath, ec)) {
                    // Auto Re-import raw authoring sources (.fbx/.obj/.gltf/.glb) via FileWatcher + Hash DDC:
                    // Skips false timestamp touches automatically when content hash is unchanged.
                    if (Engivix::AssetRegistry::IsRawSourceWithCookedCompanion(normalizedPath)) {
                        const uint64_t srcHash = Engivix::DerivedDataCache::ComputeFileHash(normalizedPath);
                        if (srcHash != 0 && !Engivix::DerivedDataCache::Contains("source_reimport", srcHash)) {
                            const uint8_t marker = 1;
                            Engivix::DerivedDataCache::Store("source_reimport", srcHash, &marker, 1);
                            std::string extLower = std::filesystem::path(normalizedPath).extension().string();
                            std::transform(extLower.begin(), extLower.end(), extLower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                            if (extLower == ".fbx") {
                                const std::string reimportPath = normalizedPath;
                                Engivix::TaskScheduler::Get().Dispatch([reimportPath]() {
                                    s_ActiveBatchImports.fetch_add(1, std::memory_order_acq_rel);
                                    const auto res = Engivix::SmartAssetPipeline::ImportSkeletalCharacterZeroTouch(reimportPath);
                                    s_ActiveBatchImports.fetch_sub(1, std::memory_order_acq_rel);
                                    if (res.Success) {
                                        ENG_CORE_INFO("SContentBrowser: Auto re-imported '{}' (mesh + {} anim(s) + skeleton)", reimportPath, res.AnimationPaths.size());
                                    }
                                }, nullptr, TaskPriority::Low);
                                needsRefresh = true;
                                continue;
                            }
                        } else if (srcHash != 0) {
                            // Unchanged bytes on disk — skip expensive re-import
                            continue;
                        }
                    }

                    Engivix::AssetType type = Engivix::AssetRegistry::DetermineAssetType(normalizedPath);
                    if (type != Engivix::AssetType::Unknown) {
                        Engivix::AssetHandle existingHandle = Engivix::AssetRegistry::GetHandleFromPath(normalizedPath);
                        if (existingHandle == 0) {
                            const std::string virtualPath = Engivix::VFS::ToVirtualPath(normalizedPath);
                            if (!virtualPath.empty()) {
                                existingHandle = Engivix::AssetRegistry::GetHandleFromPath(virtualPath);
                            }
                            if (existingHandle == 0) {
                                auto normalizeLower = [](std::string s) {
                                    std::replace(s.begin(), s.end(), '\\', '/');
                                    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                                    return s;
                                };
                                const std::string normTarget = normalizeLower(normalizedPath);
                                const std::string virtTarget = normalizeLower(virtualPath);
                                Engivix::AssetManager::ForEachLoadedAsset([&](Engivix::AssetHandle h, const Engivix::Ref<Engivix::Asset>&) {
                                    if (existingHandle != 0) return;
                                    const std::string regPath = normalizeLower(Engivix::AssetManager::GetPath(h));
                                    if (!regPath.empty() && (regPath == normTarget || (!virtTarget.empty() && regPath == virtTarget))) {
                                        existingHandle = h;
                                    }
                                });
                            }
                        }
                        if (existingHandle != 0) {
                            Engivix::AssetManager::ReloadAsset(existingHandle);
                            // Live-invalidate cached material pointers on active scene entities
                            if (type == Engivix::AssetType::Material && Engivix::Application::HasInstance()) {
                                if (auto scene = Engivix::Application::Get().GetActiveScene()) {
                                    auto view = scene->GetRegistry().view<Engivix::MeshRendererComponent>();
                                    for (auto ent : view) {
                                        auto& mrc = view.get<Engivix::MeshRendererComponent>(ent);
                                        bool usesMat = (mrc.Material == existingHandle || mrc.CachedMaterialHandle == existingHandle);
                                        if (!usesMat) {
                                            for (auto mh : mrc.Materials) {
                                                if (mh == existingHandle) { usesMat = true; break; }
                                            }
                                        }
                                        if (!usesMat) {
                                            for (const auto& sc : mrc.SubmeshMaterialsCached) {
                                                if (sc.Handle == existingHandle) { usesMat = true; break; }
                                            }
                                        }
                                        if (usesMat) {
                                            mrc.MaterialCached = nullptr;
                                            mrc.CachedMaterialHandle = 0;
                                            mrc.MaterialCachedLoaded = false;
                                            mrc.SubmeshMaterialsCached.clear();
                                        }
                                    }
                                    ENG_CORE_INFO("SContentBrowser: Live hot-reloaded material '{}'", normalizedPath);
                                }
                            } else if (type == Engivix::AssetType::Texture2D) {
                                ENG_CORE_INFO("SContentBrowser: Live hot-reloaded texture '{}'", normalizedPath);
                            }
                        }
                    }
                    if (!IsGeneratedLODMeshPath(normalizedPath) &&
                        (type == Engivix::AssetType::Blueprint || type == Engivix::AssetType::Material || type == Engivix::AssetType::Mesh || type == Engivix::AssetType::Texture2D)) {
                        // InvalidateThumbnail already erases & re-enqueues thumbnail generation once
                        InvalidateThumbnail(normalizedPath);
                    }

                    // Trigger live script hot-reloading if it is a Lua script
                    if (normalizedPath.ends_with(".lua")) {
                        Engivix::ScriptEngine::GetLuaBackend().OnScriptModified(normalizedPath);
                    }

                    // Live-Sync active .exlvl scene when modified externally (e.g., by EngivixProjectTool / MCP / AI)
                    if (normalizedPath.ends_with(".exlvl") && Engivix::Service<Engivix::SceneManager>::IsRegistered() && Engivix::Application::HasInstance()) {
                        auto& sm = Engivix::Service<Engivix::SceneManager>::Get();
                        if (!sm.IsPlaying()) {
                            auto normalizeLower = [](std::string s) {
                                std::replace(s.begin(), s.end(), '\\', '/');
                                std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                                return s;
                            };
                            const std::string activePath = sm.GetActiveLevelPath();
                            if (!activePath.empty() && normalizeLower(activePath) == normalizeLower(normalizedPath)) {
                                static std::string s_LastLevelReloadPath;
                                static std::chrono::steady_clock::time_point s_LastLevelReloadTime{};
                                const auto nowSync = std::chrono::steady_clock::now();
                                if (s_LastLevelReloadPath != normalizedPath || (nowSync - s_LastLevelReloadTime) >= std::chrono::milliseconds(400)) {
                                    if (!sm.IsDirty()) {
                                        std::ifstream chk(normalizedPath);
                                        if (chk.is_open() && chk.peek() != std::ifstream::traits_type::eof()) {
                                            chk.close();
                                            s_LastLevelReloadPath = normalizedPath;
                                            s_LastLevelReloadTime = nowSync;
                                            Engivix::Application::Get().LoadScene(activePath);
                                            ENG_CORE_INFO("SContentBrowser: Live-Sync reloaded active level '{}' after external edit.", activePath);
                                        }
                                    } else {
                                        ENG_CORE_WARN("SContentBrowser: External change detected on active level '{}', skipped auto-reload because scene has unsaved changes.", activePath);
                                    }
                                }
                            }
                        }
                    }
                }
                // Note: file modifications do not alter directory listing and are updated in-place via SAssetTile/HotReload; avoid full grid refresh loops.
            }
        }

        if (needsTreeUpdate) {
            updateTreeView();
        }
        if (needsRefresh) {
            refresh();
        }
    }

    // Debounced auto-reimport when external Blender/author source files are updated on disk
    if (s_ActiveBatchImports.load(std::memory_order_acquire) == 0) {
        std::vector<std::string> readyContentAssets;
        const auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lock(m_sourceChangesMutex);
            for (auto it = m_pendingSourceReimports.begin(); it != m_pendingSourceReimports.end(); ) {
                if (now - it->second >= std::chrono::milliseconds(350)) {
                    if (auto mapIt = m_sourceToContentAssets.find(it->first); mapIt != m_sourceToContentAssets.end()) {
                        for (const auto& contentPath : mapIt->second) {
                            readyContentAssets.push_back(contentPath);
                        }
                    }
                    it = m_pendingSourceReimports.erase(it);
                } else {
                    ++it;
                }
            }
        }
        for (const auto& contentPath : readyContentAssets) {
            reimportAssetWithOptionalNewFile(contentPath);
        }
    }

    // Progressive GPU upload: Upload up to 1-2 textures per frame
    SAsyncImage::ProcessPendingGPUUploads(2);

    // Process thumbnail requests asynchronously without blocking UI rendering
    if (HasPendingThumbnailRequests()) {
        ProcessNextThumbnailRequest();
    }
}

void SContentBrowser::onMouseMove(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    m_lastMousePos = mouseEvent.position;
}

FReply SContentBrowser::onMouseButtonDown(const Geometry& myGeometry, const FMouseEvent& mouseEvent) {
    if (mouseEvent.button == EKeys::RightMouseButton) { 
        Engivix::UI::UILogger::info("Content Browser: Right click at {}, {}", mouseEvent.position.x, mouseEvent.position.y);
        showContextMenu(mouseEvent.position);
        return FReply::Handled();
    }
    return FReply::Unhandled();
}

void SContentBrowser::onPaint(const Engivix::UI::PaintContext& context) const {
    SCompoundWidget::onPaint(context);
}

void SContentBrowser::updateTreeView() {
    saveTreeExpansionState();
    m_folderTree->clear();
    auto allRootNode = CreateRef<FTreeNode>(VirtualRoot, "All");
    allRootNode->icon = Engivix::UI::ContentBrowser::GetFolderIcon(true, m_roots.empty());
    allRootNode->expanded = true;
    for (const auto& root : m_roots) {
        auto rootNode = CreateRef<FTreeNode>(root.Path.string(), root.Name);
        rootNode->icon = root.Icon.empty() ? "home" : root.Icon;
        populateTreeRecursive(rootNode, root.Path, 0);
        if (m_expandedPaths.contains(root.Path)) rootNode->expanded = true;
        restoreTreeExpansionState(rootNode);
        allRootNode->addChild(rootNode);
    }
    m_folderTree->addRoot(allRootNode);
}

void SContentBrowser::populateTreeRecursive(Ref<FTreeNode> parent, const std::filesystem::path& path, int depth) {
    if (path.empty() || path.string() == VirtualRoot) return;
    if (!std::filesystem::exists(path) || !std::filesystem::is_directory(path)) return;
    try {
        for (auto const& entry : std::filesystem::directory_iterator(path)) {
            if (entry.is_directory()) {
                auto name = entry.path().filename().string();
                if (name.starts_with(".")) continue;
                auto node = CreateRef<FTreeNode>(entry.path().string(), name);
                node->icon = Engivix::UI::ContentBrowser::GetFolderIcon(false, std::filesystem::is_empty(entry.path()));
                if (depth < 1) populateTreeRecursive(node, entry.path(), depth + 1);
                else { auto dummy = CreateRef<FTreeNode>("__LOD_DUMMY__", ""); node->addChild(dummy); }
                parent->addChild(node);
            }
        }
    } catch(...) {}
}

void SContentBrowser::showContextMenu(const glm::vec2& screenPos) {
    glm::vec2 mousePos = Engivix::UI::UIApplication::get().getInputRouter()->getLastMousePosition();
    Engivix::UI::UILogger::info("Content Browser: Opening context menu at {}, {}", mousePos.x, mousePos.y);
    auto menu = Engivix::UI::BuildMenu([this](Engivix::UI::FMenuBuilder& builder) {
        builder.Item("New Folder", [this]() { createNewFolder(); }, "folder-plus", "Ctrl+N")
               .Separator()
               .Item("New Blueprint", [this]() { createNewBlueprint(); }, "nodetree")
               .Item("New Behavior Tree", [this]() { createNewBehaviorTree(); }, "workflow")
               .Item("New Animation Graph", [this]() { createAnimGraph(); }, "action")
               .Item("New UI Blueprint", [this]() { createNewUIBlueprint(); }, "layout");
        
        std::string lang = ((Engivix::EditorApp&)Engivix::Application::Get()).GetProjectManager().GetProjectLanguage();
        if (lang == "C++") builder.Item("New C++ Script", [this]() { createCppScript(); }, "file-code");
        else builder.Item("New Lua Script", [this]() { createLuaScript(); }, "file-code");

        builder.Item("New Material", [this]() { createMaterial(); }, "material")
               .Item("Generate PBR Material...", [this]() { openGeneratePBRMaterialDialog(); }, "texture")
               .Item("Template: Standard PBR", [this]() {
                   std::string p = MasterMaterialTemplates::CreateTemplate(EMasterMaterialTemplate::StandardPBR, m_currentDirectory.generic_string());
                   EditorUI::ShowNotification("Created Master Material: " + std::filesystem::path(p).filename().string(), 1);
                   refresh();
               }, "outliner_ob_mesh")
               .Item("Template: Glass / Water", [this]() {
                   std::string p = MasterMaterialTemplates::CreateTemplate(EMasterMaterialTemplate::GlassWater, m_currentDirectory.generic_string());
                   EditorUI::ShowNotification("Created Master Material: " + std::filesystem::path(p).filename().string(), 1);
                   refresh();
               }, "droplet")
               .Item("Template: Foliage (Wind Sway)", [this]() {
                   std::string p = MasterMaterialTemplates::CreateTemplate(EMasterMaterialTemplate::FoliageWind, m_currentDirectory.generic_string());
                   EditorUI::ShowNotification("Created Master Material: " + std::filesystem::path(p).filename().string(), 1);
                   refresh();
               }, "wind")
               .Item("Template: Emissive Neon", [this]() {
                   std::string p = MasterMaterialTemplates::CreateTemplate(EMasterMaterialTemplate::EmissiveNeon, m_currentDirectory.generic_string());
                   EditorUI::ShowNotification("Created Master Material: " + std::filesystem::path(p).filename().string(), 1);
                   refresh();
               }, "zap")
               .Item("Template: Auto-Slope Terrain", [this]() {
                   std::string p = MasterMaterialTemplates::CreateTemplate(EMasterMaterialTemplate::AutoTerrain, m_currentDirectory.generic_string());
                   EditorUI::ShowNotification("Created Master Material: " + std::filesystem::path(p).filename().string(), 1);
                   refresh();
               }, "mountain")
               .Separator()
               .Item("New Input Configuration", [this]() { createInputConfig(); }, "sliders")
               .Item("New Level", [this]() { createLevel(); }, "scene_data")
               .Item("Create Folder Import Rule (ImportProfile.json)", [this]() {
                   std::filesystem::path profilePath = m_currentDirectory / "ImportProfile.json";
                   if (std::filesystem::exists(profilePath)) {
                       EditorUI::ShowNotification("ImportProfile.json already exists in this folder.", 2);
                   } else {
                       ImportProfile p = SmartAssetPipeline::ResolveImportProfile(m_currentDirectory.generic_string());
                       if (p.SaveToFile(profilePath.generic_string())) {
                           EditorUI::ShowNotification("Created ImportProfile.json for folder rules!", 1);
                           refresh();
                       }
                   }
               }, "settings")
               .Separator();

        if (!m_selectedPaths.empty()) {
            auto firstSelected = *m_selectedPaths.begin();
            std::filesystem::path p(firstSelected);
            std::string ext = p.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".webp" || ext == ".dds") {
                builder.Item("Reimport Texture", [this, firstSelected]() {
                    reimportAssetWithOptionalNewFile(firstSelected.generic_string());
                }, "refresh-cw");
                builder.Item("Reimport With New File...", [this, firstSelected]() {
                    auto picked = Engivix::NativeDialogs::OpenFile(L"Textures (*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.webp;*.dds)", L"*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.webp;*.dds");
                    if (picked.has_value() && !picked->empty()) {
                        reimportAssetWithOptionalNewFile(firstSelected.generic_string(), *picked);
                    }
                }, "upload");
                builder.Separator();
                builder.Item("Convert to Material", [this, firstSelected]() { createMaterialFromTexture(firstSelected.string()); }, "material");
                builder.Item("Auto-PBR Material from Textures", [this, firstSelected]() {
                    std::filesystem::path p(firstSelected);
                    std::string dir = p.has_parent_path() ? p.parent_path().generic_string() : "";
                    auto sets = SmartAssetPipeline::ScanDirectoryForPBRSets(dir);
                    int created = 0;
                    for (const auto& set : sets) {
                        std::string mat = SmartAssetPipeline::CreatePBRMaterial(set);
                        if (!mat.empty()) created++;
                    }
                    if (created > 0) {
                        EditorUI::ShowNotification("Created " + std::to_string(created) + " PBR Material(s)!", 1);
                        refresh();
                    } else {
                        EditorUI::ShowNotification("No matching PBR texture sets found in folder.", 2);
                    }
                }, "layers");
                builder.Separator();
            }
            if (ext == ".obj" || ext == ".glb" || ext == ".gltf" || ext == ".fbx" || ext == ".dae" || ext == ".exmesh") {
                builder.Item("Reimport Mesh", [this, firstSelected]() {
                    reimportAssetWithOptionalNewFile(firstSelected.generic_string());
                }, "refresh-cw");
                builder.Item("Reimport With New File...", [this, firstSelected]() {
                    auto picked = Engivix::NativeDialogs::OpenFile(L"3D Models (*.fbx;*.gltf;*.glb;*.obj;*.dae;*.exmesh)", L"*.fbx;*.gltf;*.glb;*.obj;*.dae;*.exmesh");
                    if (picked.has_value() && !picked->empty()) {
                        reimportAssetWithOptionalNewFile(firstSelected.generic_string(), *picked);
                    }
                }, "upload");
                builder.Separator();
                builder.Item("Import Into Level / Split Prefab (.exprefab)...", [this, firstSelected]() {
                    AssetImportWizard::ShowSceneHierarchyImport(firstSelected.string(), firstSelected.parent_path().string());
                }, "layers");
                builder.Item("Import Skeletal Character + Animations + Physics Rig", [this, firstSelected]() {
                    auto profile = SmartAssetPipeline::ResolveImportProfile(firstSelected.parent_path().string());
                    profile.ImportAnimations = true;
                    auto skelRes = SmartAssetPipeline::ImportSkeletalCharacterZeroTouch(firstSelected.string(), profile, nullptr, true);
                    if (skelRes.Success) {
                        EditorUI::ShowNotification(
                            "Skeletal Rig Ready: " + std::to_string(skelRes.BoneCount) + " bones, " +
                            std::to_string(skelRes.AnimationPaths.size()) + " anim(s), " +
                            std::to_string(skelRes.PhysicsBodiesCount) + " physics bodies", 1);
                        refresh();
                    } else {
                        EditorUI::ShowNotification("No skeleton/rig found or skeletal import failed for " + firstSelected.filename().string(), 2);
                    }
                }, "user");
                builder.Item("Smart Zero-Touch Setup (PBR + 4 LODs + Collider)", [this, firstSelected]() {
                    auto profile = SmartAssetPipeline::ResolveImportProfile(firstSelected.parent_path().string());
                    if (SmartAssetPipeline::ImportMeshZeroTouch(firstSelected.string(), profile)) {
                        EditorUI::ShowNotification("Smart Zero-Touch setup complete for " + firstSelected.filename().string() + "!", 1);
                        refresh();
                    } else {
                        EditorUI::ShowNotification("Failed to execute Smart Zero-Touch setup.", 2);
                    }
                }, "outliner_ob_mesh");
                builder.Item("Auto-Generate 4 LODs (LOD0..LOD3)", [this, firstSelected]() {
                    std::vector<AssetHandle> lods;
                    std::vector<float> dists;
                    if (MeshLODGenerator::GenerateLODFiles(firstSelected.string(), lods, dists, { 0.60f, 0.35f, 0.15f }, { 15.0f, 35.0f, 60.0f })) {
                        EditorUI::ShowNotification("Generated 4 LODs for " + firstSelected.filename().string(), 1);
                        refresh();
                    } else {
                        EditorUI::ShowNotification("Failed to generate LODs for mesh.", 2);
                    }
                }, "layers");
                builder.Separator();
            }
            if (ext == ".exmat") {
                builder.Item("Create Material Instance", [this, firstSelected]() { createMaterialInstance(firstSelected.string()); }, "material")
                       .Separator();
            }
            if (ext == ".exprefab") {
                builder.Item("Instantiate Prefab Into Level", [this, firstSelected]() {
                    if (auto scene = Application::Get().GetActiveScene()) {
                        Entity root = PrefabManager::InstantiatePrefab(scene.get(), firstSelected.generic_string());
                        if (root) {
                            auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                            auto& editorUI = app.GetEditorUI();
                            if (auto selection = editorUI.GetSelectionState()) {
                                selection->SetSelection(root.GetHandle());
                            }
                            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, root.GetHandle()));
                            app.SetSceneDirty(true);
                            OutlinerPanel::Refresh(&editorUI);
                            EditorUI::ShowNotification("Instantiated Prefab: " + firstSelected.filename().string(), 1);
                        }
                    }
                }, "layers")
                .Separator();
            }
            
            builder.Item("Reference Viewer", [this, firstSelected]() {
                auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
                ReferenceViewerPanel::OpenAsset(&app.GetEditorUI(), firstSelected.string());
            }, "eye")
            .Separator()
            .Item("Rename", [this]() { renameSelected(); }, "edit-2", "F2")
            .Item("Delete", [this]() { deleteSelected(); }, "trash-2", "Del");
        }
    });
    menu->setNativeWindowContextOverride(getNativeWindowContext());
    menu->show(mousePos, nullptr);
}

template<typename ContentWriter>
std::string SContentBrowser::createAssetFile(const std::string& baseName, const std::string& extension, ContentWriter writer) {
    if (m_currentDirectory.empty() || m_currentDirectory.string() == VirtualRoot) return "";
    std::filesystem::path fullPath = m_currentDirectory / (baseName + extension);
    int counter = 1;
    
    auto checkExists = [&](const std::filesystem::path& p) {
        if (std::filesystem::exists(p)) return true;
        std::string ps = p.string();
        std::replace(ps.begin(), ps.end(), '\\', '/');
        return m_unsavedFiles.contains(ps);
    };

    while (checkExists(fullPath)) {
        fullPath = m_currentDirectory / std::format("{}_{}{}", baseName, counter++, extension);
    }
    
    try {
        std::stringstream ss;
        writer(ss);
        std::string pathStr = fullPath.string();
        std::replace(pathStr.begin(), pathStr.end(), '\\', '/');

        std::ofstream out(fullPath);
        if (out.is_open()) {
            out << ss.str();
            out.close();
        }

        m_unsavedFiles[pathStr] = ss.str();
        refresh();
        if (m_onAssetCreated) m_onAssetCreated(pathStr);
        return pathStr;
    } catch(...) { return ""; }
}

void SContentBrowser::createNewBlueprint() {
    auto namePtr = std::make_shared<std::string>("NewBlueprint");
    auto classPtr = std::make_shared<std::string>("Actor");
    
    Ref<SFormDialog> dialog;
    SAssignNew(dialog, SFormDialog);
    dialog->title("Create Blueprint").size({420, 320}).minSize({380, 280});
    
    auto nameInput = SNew(SEditableText).text(*namePtr).onTextChanged([namePtr](const std::string& v){ *namePtr = v; });
    auto classInput = SNew(SComboBox);
    classInput->addItem("Actor");
    classInput->addItem("Component");
    classInput->addItem("GameMode");
    classInput->selectIndex(0);
    classInput->onSelectionChanged([classPtr](int, const FComboBoxItem& i){ *classPtr = i.label; });
    
    dialog->addInputSection("Name:", nameInput);
    dialog->addInputSection("Base Class:", classInput);
    
    dialog->addAction("Cancel", [dialog]() { dialog->close(false); });
    dialog->addAction("Create", [this, dialog, namePtr, classPtr]() {
        if (namePtr->empty()) *namePtr = "NewBlueprint";
        std::string createdPath = createAssetFile(*namePtr, ".exbp", [classPtr, namePtr](std::ostream& file) {
            nlohmann::json j; 
            j["type"] = "Blueprint"; 
            j["name"] = *namePtr;
            j["Name"] = *namePtr;
            j["version"] = 1; 
            j["base_class"] = *classPtr;
            j["components"] = nlohmann::json::array();
            file << j.dump(4);
        });
        
        if (!createdPath.empty()) {
            auto& app = static_cast<Engivix::EditorApp&>(Engivix::Application::Get());
            Engivix::BlueprintEditorPanel::OpenAsset(&app.GetEditorUI(), createdPath);
        }
        
        dialog->close(true);
    });
    dialog->show();
}

void SContentBrowser::createNewBehaviorTree() {
    createAssetFile("NewBehaviorTree", ".exbt", [](std::ostream& file) {
        nlohmann::json j;
        j["Type"] = "Selector";
        j["Name"] = "Root Selector";
        file << j.dump(4);
    });
}

void SContentBrowser::createNewUIBlueprint() {
    createAssetFile("NewUI", ".exgui", [](std::ostream& file) {
        nlohmann::json j;
        j["Name"] = "CanvasRoot"; j["Type"] = "Box"; j["Orientation"] = "Vertical"; j["Children"] = nlohmann::json::array();
        file << j.dump(4);
    });
}

void SContentBrowser::createLuaScript() {
    createAssetFile("NewScript", ".lua", [](std::ostream& file) {
        file << "-- Engivix Lua Script\nfunction OnCreate()\n    \nend\n\nfunction OnUpdate(dt)\n    \nend\n";
    });
}

void SContentBrowser::createCppScript() {
    createAssetFile("NewScript", ".cpp", [](std::ostream& file) {
        file << "#include \"Engivix/Core.h\"\n"
             << "#include \"Engivix/Scene/ScriptableEntity.h\"\n"
             << "#include \"Engivix/Scripting/ScriptEngine.h\"\n\n"
             << "class NewScript : public Engivix::ScriptableEntity {\n"
             << "public:\n"
             << "    void OnCreate() override {}\n"
             << "    void OnUpdate(float dt) override {}\n"
             << "};\n\n"
             << "REGISTER_SCRIPT(NewScript);\n";
    });
}

void SContentBrowser::createMaterial() {
    createAssetFile("NewMaterial", ".exmat", [](std::ostream& file) {
        nlohmann::json j;
        j["Handle"] = (uint64_t)Engivix::AssetHandle();
        j["Version"] = 1;
        j["Properties"] = {
            { "Domain", 0 },
            { "BlendMode", 0 },
            { "ShadingModel", 0 },
            { "TwoSided", false }
        };
        j["Parameters"] = nlohmann::json::object();
        file << j.dump(4);
    });
}

void SContentBrowser::openGeneratePBRMaterialDialog() {
    using namespace Engivix::UI;

    // Resolve target directories (works even if user is at VirtualRoot /All)
    std::filesystem::path targetMatDir = m_currentDirectory;
    std::filesystem::path projectContentRoot;
    if (!m_roots.empty()) {
        projectContentRoot = m_roots[0].Path;
    }
    if (targetMatDir.empty() || targetMatDir.string() == VirtualRoot || !std::filesystem::exists(targetMatDir)) {
        targetMatDir = !projectContentRoot.empty() ? (projectContentRoot / "Materials") : std::filesystem::current_path();
    }
    std::filesystem::path targetTexDir = !projectContentRoot.empty()
        ? (projectContentRoot / "Textures")
        : targetMatDir;

    struct GenState {
        std::string Name = "Arena_Stone";
        int PresetIndex = 0; // matches GetAvailablePresets()[0]
        int SizeIndex = 2;   // 1024
        float Seed = 1337.0f;
        float TileRepeat = 2.0f;
        float NormalStrength = 1.15f;
        float Wetness = 0.0f;
        float WorldUVScale = 0.25f;
        bool UseCustomTint = false;
        glm::vec4 TintColor = { 1.0f, 1.0f, 1.0f, 1.0f };
        bool GenerateORM = false;
        int PreviewChannel = 0; // 0=Albedo, 1=Normal, 2=Roughness, 3=AO
        uint32_t PreviewSeq = 0;
        std::string LastPreviewFile;
    };
    auto state = std::make_shared<GenState>();

    const auto presets = Engivix::ProceduralTextureGenerator::GetAvailablePresets();
    for (size_t i = 0; i < presets.size(); ++i) {
        if (presets[i] == "stone") { state->PresetIndex = static_cast<int>(i); break; }
    }
    static const std::vector<uint32_t> kSizes = { 256, 512, 1024, 2048 };

    Ref<SModalDialog> modal;
    SAssignNew(modal, SModalDialog)
        .title("Generate Procedural PBR Material")
        .size(glm::vec2(720.0f, 465.0f));

    auto previewImg = SNew(SAsyncImage)
        .size(220.0f, 220.0f)
        .cornerRadius(6.0f).widget;
    previewImg->placeholderColor(glm::vec4(0.10f, 0.10f, 0.12f, 1.0f));
    auto previewInfo = SNew(STextBlock)
        .text("Live Preview (128px)")
        .fontSize(10.0f)
        .color(glm::vec4(0.62f, 0.65f, 0.72f, 1.0f)).widget;

    auto updatePreview = [state, presets, previewImg, previewInfo]() {
        Engivix::ProceduralTextureParams p;
        if (state->PresetIndex >= 0 && state->PresetIndex < static_cast<int>(presets.size())) {
            Engivix::ProceduralTextureGenerator::ParsePreset(presets[state->PresetIndex], p.Preset);
        }
        p.Size = 128;
        p.Seed = static_cast<uint32_t>(std::max(1.0f, state->Seed));
        p.TileRepeat = static_cast<uint32_t>(std::clamp(state->TileRepeat, 1.0f, 16.0f));
        p.NormalStrength = state->NormalStrength;
        p.Wetness = state->Wetness;
        if (state->UseCustomTint) {
            p.UseCustomTint = true;
            p.Tint = glm::vec3(state->TintColor.r, state->TintColor.g, state->TintColor.b);
        }

        Engivix::ProceduralTextureMaps maps;
        if (!Engivix::ProceduralTextureGenerator::GenerateMaps(p, maps)) return;

        const std::vector<uint8_t>* buf = &maps.AlbedoRGB;
        const char* chName = "Albedo";
        if (state->PreviewChannel == 1)      { buf = &maps.NormalRGB;    chName = "Normal"; }
        else if (state->PreviewChannel == 2) { buf = &maps.RoughnessRGB; chName = "Roughness"; }
        else if (state->PreviewChannel == 3) { buf = &maps.AORGB;        chName = "AO"; }

        std::filesystem::path prevDir = std::filesystem::temp_directory_path() / "engivix_pbr_preview";
        std::error_code ec;
        std::filesystem::create_directories(prevDir, ec);
        if (!state->LastPreviewFile.empty()) {
            std::filesystem::remove(state->LastPreviewFile, ec);
        }
        state->PreviewSeq++;
        std::filesystem::path outPath = prevDir / ("preview_" + std::to_string(state->PreviewSeq) + ".png");
        if (stbi_write_png(outPath.string().c_str(), static_cast<int>(maps.Width), static_cast<int>(maps.Height), 3, buf->data(), static_cast<int>(maps.Width) * 3)) {
            state->LastPreviewFile = outPath.string();
            SAsyncImage::InvalidateTexture(state->LastPreviewFile);
            previewImg->loadAsync(state->LastPreviewFile);
            std::string presetLabel = (state->PresetIndex >= 0 && state->PresetIndex < static_cast<int>(presets.size())) ? presets[state->PresetIndex] : "stone";
            previewInfo->text(presetLabel + " • " + chName + " • Rough " + std::to_string(static_cast<int>(maps.AverageRoughness * 100.0f)) + "%");
        }
    };

    auto nameInput = SNew(SEditableText).text(state->Name);
    nameInput->onTextChanged([state](const std::string& val) { state->Name = val; });

    auto presetCombo = SNew(SComboBox);
    for (const auto& p : presets) presetCombo->addItem(p);
    presetCombo->selectIndex(state->PresetIndex);
    presetCombo->onSelectionChanged([state, updatePreview](int idx, const FComboBoxItem&) {
        state->PresetIndex = idx;
        updatePreview();
    });

    auto sizeCombo = SNew(SComboBox);
    for (uint32_t sz : kSizes) sizeCombo->addItem(std::to_string(sz) + " x " + std::to_string(sz));
    sizeCombo->selectIndex(state->SizeIndex);
    sizeCombo->onSelectionChanged([state](int idx, const FComboBoxItem&) { state->SizeIndex = idx; });

    auto makeRow = [](const std::string& label, Ref<SWidget> control) {
        return SNew(SHorizontalBox).spacing(8)
            + hSlot().basis(135.0f).vCenter()[SNew(STextBlock).text(label).color(glm::vec4(0.75f, 0.77f, 0.82f, 1.0f))]
            + hSlot().fill().vCenter()[control];
    };

    auto tintSwatch = SNew(SBorder)
        .backgroundColor(state->TintColor)
        .borderColor(glm::vec4(0.0f, 0.0f, 0.0f, 0.6f))
        .borderThickness(1.0f)
        .cornerRadius(3.0f).widget;
    tintSwatch->constraints().rules.push_back(FConstraint::Abs(EConstraintAttribute::Height, EConstraintType::EQ, 22.0f));
    tintSwatch->hFill();
    auto tintBtn = SNew(SButton)[tintSwatch];
    tintBtn->hFill();
    tintBtn->onClicked([state, tintSwatch, updatePreview]() {
        auto picker = SNew(SColorPicker)
            .color(state->TintColor)
            .onColorChanged([state, tintSwatch, updatePreview](const glm::vec4& picked) {
                state->TintColor = picked;
                state->UseCustomTint = true;
                tintSwatch->backgroundColor(glm::vec4(picked.r, picked.g, picked.b, 1.0f));
                updatePreview();
            });
        auto popup = SNew(SPopup)[picker];
        glm::vec2 pos = UIApplication::get().getInputRouter()->getLastMousePosition();
        popup->show(pos);
        PopupManager::get().addPopup(popup).anchorPoint(pos);
    });

    auto leftCol = SNew(SVerticalBox).spacing(8)
        + vSlot().autoHeight()[makeRow("Material Name", nameInput)]
        + vSlot().autoHeight()[makeRow("Preset", presetCombo)]
        + vSlot().autoHeight()[makeRow("Resolution", sizeCombo)]
        + vSlot().autoHeight()[makeRow("Seed", SNew(SNumberField).value(state->Seed).onValueChanged([state, updatePreview](float v) { state->Seed = v; updatePreview(); }))]
        + vSlot().autoHeight()[makeRow("Tile Repeat", SNew(SNumberField).value(state->TileRepeat).onValueChanged([state, updatePreview](float v) { state->TileRepeat = std::clamp(v, 1.0f, 16.0f); updatePreview(); }))]
        + vSlot().autoHeight()[makeRow("Normal Strength", SNew(SSlider).min(0.2f).max(2.5f).value(state->NormalStrength).onValueChanged([state, updatePreview](float v) { state->NormalStrength = v; updatePreview(); }))]
        + vSlot().autoHeight()[makeRow("Wetness (Puddles)", SNew(SSlider).min(0.0f).max(1.0f).value(state->Wetness).onValueChanged([state, updatePreview](float v) { state->Wetness = v; updatePreview(); }))]
        + vSlot().autoHeight()[makeRow("World UV Scale", SNew(SNumberField).value(state->WorldUVScale).onValueChanged([state](float v) { state->WorldUVScale = std::max(0.0f, v); }))]
        + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(8)
            + hSlot().basis(135.0f).vCenter()[
                SNew(SCheckbox).label("Custom Tint").isChecked(state->UseCustomTint).onChanged([state, updatePreview](bool checked) {
                    state->UseCustomTint = checked;
                    updatePreview();
                })
            ]
            + hSlot().fill().vCenter()[tintBtn]
        ]
        + vSlot().autoHeight()[
            SNew(SCheckbox).label("Generate Packed ORM (R=AO, G=Rough, B=Metal)").isChecked(state->GenerateORM).onChanged([state](bool checked) {
                state->GenerateORM = checked;
            })
        ];

    auto makeChBtn = [state, updatePreview](const std::string& label, int ch) {
        return SNew(SButton)
            .text(label)
            .padding(6, 3)
            .onClicked([state, ch, updatePreview]() {
                state->PreviewChannel = ch;
                updatePreview();
            });
    };

    auto previewFrame = SNew(SBorder)
        .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 1.0f))
        .borderColor(glm::vec4(0.26f, 0.28f, 0.34f, 1.0f))
        .borderThickness(1.0f)
        .cornerRadius(6.0f)
        .padding(4).widget;
    previewFrame->setContent(previewImg);

    auto rightCol = SNew(SVerticalBox).spacing(6)
        + vSlot().autoHeight().hCenter()[previewFrame]
        + vSlot().autoHeight().hCenter()[previewInfo]
        + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(4)
            + hSlot().fill()[makeChBtn("Albedo", 0)]
            + hSlot().fill()[makeChBtn("Normal", 1)]
            + hSlot().fill()[makeChBtn("Rough", 2)]
            + hSlot().fill()[makeChBtn("AO", 3)]
        ];

    auto form = SNew(SVerticalBox).spacing(10).padding(12)
        + vSlot().fill()[
            SNew(SHorizontalBox).spacing(16)
            + hSlot().fill()[leftCol]
            + hSlot().basis(236.0f)[rightCol]
        ];

    // Generate initial live preview immediately on open
    updatePreview();

    auto generateBtn = SNew(SButton)
        .text("Generate PBR Material")
        .padding(14, 6)
        .color(glm::vec4(0.18f, 0.48f, 0.82f, 1.0f))
        .onClicked([this, modal, state, presets, targetMatDir, targetTexDir]() {
            if (state->Name.empty()) {
                EditorUI::ShowNotification("Please enter a material name.", 2);
                return;
            }
            Engivix::ProceduralTextureParams params;
            if (state->PresetIndex >= 0 && state->PresetIndex < static_cast<int>(presets.size())) {
                Engivix::ProceduralTextureGenerator::ParsePreset(presets[state->PresetIndex], params.Preset);
            }
            params.Size = kSizes[std::clamp(state->SizeIndex, 0, static_cast<int>(kSizes.size()) - 1)];
            params.Seed = static_cast<uint32_t>(std::max(1.0f, state->Seed));
            params.TileRepeat = static_cast<uint32_t>(std::clamp(state->TileRepeat, 1.0f, 16.0f));
            params.NormalStrength = state->NormalStrength;
            params.Wetness = state->Wetness;
            params.GenerateORM = state->GenerateORM;
            if (state->UseCustomTint) {
                params.UseCustomTint = true;
                params.Tint = glm::vec3(state->TintColor.r, state->TintColor.g, state->TintColor.b);
            }

            std::error_code ec;
            std::filesystem::create_directories(targetTexDir, ec);
            std::filesystem::create_directories(targetMatDir, ec);

            const std::string texPrefix = "T_" + state->Name;
            auto t0 = std::chrono::steady_clock::now();
            auto res = Engivix::ProceduralTextureGenerator::GenerateToFiles(params, targetTexDir.generic_string(), texPrefix);
            if (!res.Success) {
                EditorUI::ShowNotification("Failed to generate textures: " + res.Error, 3);
                return;
            }

            std::filesystem::path matPath = targetMatDir / ("M_" + state->Name + ".exmat");
            std::string virtMat = Engivix::VFS::ToVirtualPath(matPath.generic_string());
            if (virtMat.empty()) virtMat = matPath.generic_string();
            Engivix::AssetHandle matHandle = static_cast<Engivix::AssetHandle>(std::hash<std::string>{}(virtMat));

            if (std::filesystem::exists(matPath, ec)) {
                try {
                    std::ifstream existing(matPath);
                    nlohmann::json ej;
                    existing >> ej;
                    if (ej.contains("Handle") && ej["Handle"].is_number_unsigned() && ej["Handle"].get<uint64_t>() != 0) {
                        matHandle = static_cast<Engivix::AssetHandle>(ej["Handle"].get<uint64_t>());
                    }
                } catch (...) {}
            }

            auto toVirt = [](const std::string& absP) -> std::string {
                if (absP.empty()) return "";
                std::string v = Engivix::VFS::ToVirtualPath(absP);
                return !v.empty() ? v : absP;
            };
            const std::string alb = toVirt(res.AlbedoPath);
            const std::string nrm = toVirt(res.NormalPath);
            const std::string rgh = toVirt(res.RoughnessPath);
            const std::string ao  = toVirt(res.AOPath);
            const std::string orm = toVirt(res.ORMPath);

            nlohmann::ordered_json matParams = {
                {"AlbedoColor",  { {"type", "Color"},   {"value", { 1.0f, 1.0f, 1.0f, 1.0f }} }},
                {"AlbedoMap",    { {"type", "Texture"}, {"value", alb}, {"path", alb} }},
                {"NormalMap",    { {"type", "Texture"}, {"value", nrm}, {"path", nrm} }},
                {"RoughnessMap", { {"type", "Texture"}, {"value", rgh}, {"path", rgh} }},
                {"AOMap",        { {"type", "Texture"}, {"value", ao},  {"path", ao}  }},
                {"Roughness",    { {"type", "Scalar"},  {"value", res.AverageRoughness} }},
                {"Metallic",     { {"type", "Scalar"},  {"value", res.AverageMetallic} }}
            };
            if (!orm.empty()) {
                matParams["ORMMap"] = { {"type", "Texture"}, {"value", orm}, {"path", orm} };
            }
            if (state->WorldUVScale > 0.0f) {
                matParams["WorldAlignedUVScale"] = { {"type", "Scalar"}, {"value", state->WorldUVScale} };
            }

            nlohmann::ordered_json texDict = { {"Albedo", alb}, {"Normal", nrm}, {"Roughness", rgh}, {"AO", ao} };
            if (!orm.empty()) texDict["ORM"] = orm;

            nlohmann::ordered_json matJson = {
                {"Version", 1},
                {"Handle", static_cast<uint64_t>(matHandle)},
                {"Name", "M_" + state->Name},
                {"ShaderPath", "assets/shaders/Renderer3D.exsh"},
                {"AlbedoColor", { 1.0f, 1.0f, 1.0f, 1.0f }},
                {"Roughness", res.AverageRoughness},
                {"Metallic", res.AverageMetallic},
                {"AlbedoMapPath", alb},
                {"NormalMapPath", nrm},
                {"RoughnessMapPath", rgh},
                {"AOMapPath", ao},
                {"Textures", texDict},
                {"Parameters", matParams},
                {"Properties", {
                    {"BlendMode", 0}, {"Domain", 0}, {"OpacityMaskClipValue", 0.5},
                    {"ShadingModel", 0}, {"TwoSided", false}
                }}
            };
            if (!orm.empty()) matJson["ORMMapPath"] = orm;

            std::ofstream mf(matPath);
            if (mf.is_open()) {
                mf << matJson.dump(2) << "\n";
            }

            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            EditorUI::ShowNotification("Generated M_" + state->Name + " (" + std::to_string(params.Size) + "px) in " + std::to_string(ms) + " ms!", 1);
            refresh();
            if (modal) modal->close();
        });

    auto cancelBtn = SNew(SButton)
        .text("Cancel")
        .padding(12, 6)
        .onClicked([modal]() { if (modal) modal->close(); });

    *form << vSlot().autoHeight().padding(0, 8, 0, 0)[
        SNew(SHorizontalBox).spacing(8)
        + hSlot().fill()[SNew(SSpacer)]
        + hSlot().autoWidth()[cancelBtn]
        + hSlot().autoWidth()[generateBtn]
    ];

    modal->setContent(form);
    modal->show();
}

void SContentBrowser::createMaterialFromTexture(const std::string& texturePath) {
    if (m_currentDirectory.empty() || m_currentDirectory.string() == VirtualRoot) return;
    
    std::filesystem::path p(texturePath);
    std::string baseName = p.stem().string() + "_Mat";
    std::filesystem::path fullPath = m_currentDirectory / (baseName + ".exmat");
    int counter = 1;
    while (std::filesystem::exists(fullPath)) {
        fullPath = m_currentDirectory / std::format("{}_{}.exmat", baseName, counter++);
    }
    
    // Write directly to disk so MaterialSerializer::Deserialize can read it
    try {
        nlohmann::json j;
        j["AlbedoColor"] = { 1.0, 1.0, 1.0, 1.0 };
        j["Metallic"] = 0.0;
        j["Roughness"] = 0.5;
        j["AlbedoMapPath"] = texturePath;
        
        std::ofstream out(fullPath);
        out << j.dump(4);
        out.close();
        
        refresh();
        if (m_onAssetCreated) {
            std::string pathStr = fullPath.string();
            std::replace(pathStr.begin(), pathStr.end(), '\\', '/');
            m_onAssetCreated(pathStr);
        }
    } catch (...) {}
}

void SContentBrowser::createLevel() {
    if (m_onCreateLevelRequested) { m_onCreateLevelRequested(m_currentDirectory.string()); return; }
    createAssetFile("NewLevel", ".exlvl", [](std::ostream& file) {
        nlohmann::json j; j["type"] = "Level"; j["entities"] = nlohmann::json::array();
        file << j.dump(4);
    });
}

void SContentBrowser::createInputConfig() {
    createAssetFile("NewInput", ".input", [](std::ostream& file) {
        file << ProjectManager::GetDefaultInputConfigJson().dump(4);
    });
}

void SContentBrowser::createAnimGraph() {
    createAssetFile("NewAnimGraph", ".exanim", [](std::ostream& file) {
        nlohmann::json j;
        j["Graph"]["nodes"] = nlohmann::json::array();
        j["Graph"]["links"] = nlohmann::json::array();
        file << j.dump(4);
    });
}

void SContentBrowser::createNewFolder() {
    if (m_currentDirectory.empty() || m_currentDirectory.string() == VirtualRoot) return;
    std::string baseName = "NewFolder";
    std::filesystem::path fullPath = m_currentDirectory / baseName;
    int counter = 1;
    while (std::filesystem::exists(fullPath)) fullPath = m_currentDirectory / std::format("{}_{}", baseName, counter++);
    try { std::filesystem::create_directory(fullPath); refresh(); } catch(...) {}
}

void SContentBrowser::promptSafeDeleteAsset(const std::filesystem::path& path, const Engivix::AssetMetadata& meta, const Engivix::AssetReferenceUsage& usage, std::function<void()> onDone) {
    size_t refCount = usage.GetTotalCount();
    float dialogHeight = 270.0f + std::min(refCount, (size_t)5) * 20.0f + (refCount > 5 ? 20.0f : 0.0f);
    dialogHeight = glm::clamp(dialogHeight, 310.0f, 410.0f);

    Ref<SModalDialog> modal;
    SAssignNew(modal, SModalDialog)
        .title("Safe Delete - Asset References Detected")
        .size(glm::vec2(540, dialogHeight));

    std::string assetName = meta.Name.empty() ? path.filename().string() : meta.Name;
    const char* typeName = Engivix::AssetRegistry::GetAssetTypeDisplayName(meta.Type);

    // 1. Warning Card Banner
    auto warningBanner = SNew(SBorder)
        .backgroundColor(glm::vec4(0.14f, 0.08f, 0.06f, 0.95f))
        .borderColor(glm::vec4(0.85f, 0.45f, 0.15f, 0.85f))
        .borderThickness(1.0f)
        .cornerSpec(CornerSpec().setRadii(4.0f, 4.0f, 4.0f, 4.0f))
        .padding(12, 10)
        .content(Engivix::UI::HStack().spacing(10).Children(
            Engivix::UI::Icon("alert-triangle").iconSize(24).color(glm::vec4(0.98f, 0.62f, 0.15f, 1.0f)).vCenter(),
            Engivix::UI::VStack().spacing(4).Children(
                Engivix::UI::Text(std::format("Asset '{}' is currently in use!", assetName))
                    .bold().fontSize(13.0f).color(glm::vec4(1.0f, 0.92f, 0.85f, 1.0f)),
                Engivix::UI::Text(std::format("This {} is referenced by {} item(s) across the scene and assets.", typeName, usage.GetTotalCount()))
                    .fontSize(11.5f).color(glm::vec4(0.82f, 0.78f, 0.74f, 1.0f))
            )
        ).widget);

    // 2. Reference list items
    auto refListStack = Engivix::UI::VStack().spacing(3);
    size_t shownCount = 0;
    const size_t maxToShow = 8;

    for (const auto& sr : usage.SceneReferences) {
        if (shownCount++ < maxToShow) {
            refListStack.Children(
                Engivix::UI::HStack().spacing(4).Children(
                    Engivix::UI::Text("  • [Scene]").bold().color(glm::vec4(0.35f, 0.75f, 0.95f, 1.0f)).fontSize(11.5f),
                    Engivix::UI::Text(std::format("Entity \"{}\" ({})", sr.EntityName, sr.ComponentName))
                        .color(editor::EditorColors::TextPrimary).fontSize(11.5f)
                )
            );
        }
    }

    for (const auto& ar : usage.AssetReferences) {
        if (shownCount++ < maxToShow) {
            refListStack.Children(
                Engivix::UI::HStack().spacing(4).Children(
                    Engivix::UI::Text("  • [Asset]").bold().color(glm::vec4(0.85f, 0.65f, 0.35f, 1.0f)).fontSize(11.5f),
                    Engivix::UI::Text(std::format("\"{}\" ({})", ar.AssetName, ar.Relationship))
                        .color(editor::EditorColors::TextPrimary).fontSize(11.5f)
                )
            );
        }
    }

    if (usage.GetTotalCount() > maxToShow) {
        size_t rem = usage.GetTotalCount() - maxToShow;
        refListStack.Children(
            Engivix::UI::Text(std::format("  ... and {} more reference(s)", rem))
                .italic().color(editor::EditorColors::TextSecondary).fontSize(11.0f)
        );
    }

    auto referencesBox = SNew(SBorder)
        .backgroundColor(glm::vec4(0.04f, 0.04f, 0.05f, 0.9f))
        .borderColor(glm::vec4(0.22f, 0.22f, 0.26f, 0.6f))
        .borderThickness(1.0f)
        .cornerSpec(CornerSpec().setRadii(4.0f, 4.0f, 4.0f, 4.0f))
        .padding(10, 8)
        .content(refListStack.widget);

    // 3. Replacement Asset Dropdown
    auto candidates = Engivix::AssetRegistry::GetAssetsOfType(meta.Type);
    std::vector<Engivix::AssetMetadata> validReplacements;
    for (const auto& c : candidates) {
        if (c.Handle != meta.Handle) {
            validReplacements.push_back(c);
        }
    }

    auto formatAssetLabel = [](const Engivix::AssetMetadata& assetMeta) -> std::string {
        std::string name = assetMeta.Name;
        if (name.empty()) {
            name = std::filesystem::path(assetMeta.FilePath).stem().string();
        }
        if (name.empty()) {
            name = "UnnamedAsset";
        }

        std::string rawPath = assetMeta.FilePath;
        std::replace(rawPath.begin(), rawPath.end(), '\\', '/');

        std::string loc;
        std::string lowerPath = rawPath;
        std::transform(lowerPath.begin(), lowerPath.end(), lowerPath.begin(), ::tolower);

        size_t pos = lowerPath.rfind("enginecontent/");
        if (pos != std::string::npos) {
            loc = "EngineContent/" + rawPath.substr(pos + 14);
        } else {
            pos = lowerPath.rfind("/assets/");
            if (pos != std::string::npos) {
                loc = rawPath.substr(pos + 8);
            } else {
                pos = lowerPath.rfind("/content/");
                if (pos != std::string::npos) {
                    loc = rawPath.substr(pos + 9);
                } else {
                    std::filesystem::path p(rawPath);
                    if (p.has_parent_path()) {
                        loc = p.parent_path().filename().string() + "/" + p.filename().string();
                    } else {
                        loc = p.filename().string();
                    }
                }
            }
        }

        if (!loc.empty()) {
            return std::format("{} ({})", name, loc);
        }
        return name;
    };

    auto chosenReplacement = std::make_shared<Engivix::AssetHandle>(0);
    auto replaceCombo = SNew(SComboBox);
    replaceCombo->heightOverride(28.0f);
    if (!validReplacements.empty()) {
        *chosenReplacement = validReplacements[0].Handle;
        for (const auto& c : validReplacements) {
            replaceCombo->addItem(formatAssetLabel(c));
        }
        replaceCombo->selectIndex(0);
        replaceCombo->onChanged([chosenReplacement, validReplacements](int idx) {
            if (idx >= 0 && idx < (int)validReplacements.size()) {
                *chosenReplacement = validReplacements[idx].Handle;
            }
        });
    } else {
        replaceCombo->addItem(std::format("(No alternative {} assets available)", typeName));
        replaceCombo->setEnabled(false);
    }

    // 4. Action Buttons
    auto cancelBtn = SNew(SButton)
        .style(editor::EditorStyles::SecondaryButton())
        .content(Engivix::UI::Text("Cancel").color(editor::EditorColors::TextPrimary).fontSize(12.0f).vCenter())
        .onClicked([modal]() { modal->close(); })
        .h(30.0f);

    auto forceDeleteBtn = SNew(SButton)
        .style(editor::EditorStyles::DangerButton())
        .content(Engivix::UI::Text("Force Delete").color(glm::vec4(1.0f)).bold().fontSize(12.0f).vCenter())
        .onClicked([modal, path, meta, onDone]() {
            auto activeScene = Engivix::Application::Get().GetSceneManager().GetActiveScene();
            DeleteCompanionLODFiles(path);
            Engivix::AssetRegistry::SafeDeleteAsset(meta.Handle, 0, activeScene.get());
            modal->close();
            if (onDone) onDone();
        })
        .h(30.0f);

    auto replaceAndDeleteBtn = SNew(SButton)
        .style(validReplacements.empty() ? editor::EditorStyles::SecondaryButton() : editor::EditorStyles::PrimaryButton())
        .content(Engivix::UI::Text("Replace References & Delete").color(glm::vec4(1.0f)).bold().fontSize(12.0f).vCenter())
        .onClicked([modal, path, meta, chosenReplacement, onDone]() {
            if (*chosenReplacement != 0) {
                auto activeScene = Engivix::Application::Get().GetSceneManager().GetActiveScene();
                DeleteCompanionLODFiles(path);
                Engivix::AssetRegistry::SafeDeleteAsset(meta.Handle, *chosenReplacement, activeScene.get());
            }
            modal->close();
            if (onDone) onDone();
        })
        .h(30.0f);

    if (validReplacements.empty()) {
        replaceAndDeleteBtn->setEnabled(false);
    }

    auto buttons = Engivix::UI::HStack().spacing(8).Children(
        Engivix::UI::Box().Children(cancelBtn).grow(1.0f),
        Engivix::UI::Box().Children(forceDeleteBtn).grow(1.2f),
        Engivix::UI::Box().Children(replaceAndDeleteBtn).grow(1.8f)
    );

    auto dialogContent = Engivix::UI::VStack().spacing(10).p(12).Children(
        Engivix::UI::Box().autoHeight().Children(warningBanner),
        Engivix::UI::Text("Referenced by:").color(editor::EditorColors::TextSecondary).fontSize(11.5f),
        Engivix::UI::Box().autoHeight().Children(referencesBox),
        Engivix::UI::Text("Replace references with:").color(editor::EditorColors::TextSecondary).fontSize(11.5f),
        Engivix::UI::Box().h(28.0f).Children(replaceCombo),
        Engivix::UI::Box().h(4.0f),
        Engivix::UI::Box().autoHeight().Children(buttons)
    );

    modal->setContent(dialogContent.widget);
    modal->show();
}

void SContentBrowser::deleteSelected() {
    if (m_selectedPaths.empty()) return;

    auto paths = m_selectedPaths;
    auto activeScene = Engivix::Application::Get().GetSceneManager().GetActiveScene();

    for (const auto& p : paths) {
        if (std::filesystem::is_directory(p)) continue;

        Engivix::AssetMetadata meta;
        bool hasMeta = Engivix::AssetRegistry::GetAssetData(p.string(), meta);
        Engivix::AssetHandle handle = hasMeta ? meta.Handle : Engivix::AssetRegistry::GetHandleFromPath(p.string());

        if (handle != 0) {
            auto usage = Engivix::AssetRegistry::FindAssetReferences(handle, activeScene.get());
            if (usage.HasReferences()) {
                promptSafeDeleteAsset(p, meta, usage, [this, paths, p]() {
                    for (const auto& remPath : paths) {
                        if (remPath == p) continue;
                        DeleteCompanionLODFiles(remPath);
                        Engivix::AssetHandle h = Engivix::AssetRegistry::GetHandleFromPath(remPath.string());
                        if (h != 0) {
                            Engivix::AssetRegistry::SafeDeleteAsset(h, 0);
                        } else {
                            try { std::filesystem::remove_all(remPath); } catch (...) {}
                        }
                    }
                    m_selectedPaths.clear();
                    refresh();
                });
                return;
            }
        }
    }

    // No references detected on any selected file, delete cleanly directly
    for (const auto& p : paths) {
        // Boundary check: ensure path is strictly inside a content root and is not the root itself
        bool isInsideRoot = false;
        std::string pStr = p.lexically_normal().string();
        for (const auto& r : m_roots) {
            std::string rootStr = r.Path.lexically_normal().string();
            if (pStr.rfind(rootStr, 0) == 0 && pStr != rootStr) {
                isInsideRoot = true;
                break;
            }
        }
        if (!isInsideRoot) continue; // Deny deletion outside roots

        DeleteCompanionLODFiles(p);
        Engivix::AssetHandle h = Engivix::AssetRegistry::GetHandleFromPath(p.string());
        if (h != 0) {
            Engivix::AssetRegistry::SafeDeleteAsset(h, 0, activeScene.get());
        } else {
            try { std::filesystem::remove_all(p); } catch (...) {}
        }
    }
    m_selectedPaths.clear();
    refresh();
}

FReply SContentBrowser::onKeyDown(const Geometry& myGeometry, const FKeyEvent& keyEvent) {
    if (keyEvent.key == EKeys::Delete) {
        deleteSelected();
        return FReply::Handled();
    }
    if (keyEvent.key == EKeys::F2) {
        renameSelected();
        return FReply::Handled();
    }
    return SCompoundWidget::onKeyDown(myGeometry, keyEvent);
}

void SContentBrowser::renameSelected() {
    if (m_selectedPaths.empty()) return;
    std::filesystem::path oldPath = *m_selectedPaths.begin();
    std::string oldName = oldPath.filename().string();
    auto newNamePtr = std::make_shared<std::string>(oldName);
    Ref<SModalDialog> modal;
    SAssignNew(modal, SModalDialog).title("Rename Asset").size(glm::vec2(350, 180));
    auto nameInput = SNew(SEditableText).text(oldName).onTextChanged([newNamePtr](const std::string& val) { *newNamePtr = val; });
    nameInput->hFill();
    auto premiumInput = SNew(SBorder)
        .backgroundColor(glm::vec4(0.05f, 0.05f, 0.05f, 0.9f))
        .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 0.5f)).borderThickness(1.0f)
        .cornerSpec(CornerSpec().setRadii(3.0f, 3.0f, 3.0f, 3.0f)).padding(6, 4)
        .heightOverride(24.0f).content(nameInput);

    auto buttons = Engivix::UI::HStack().Children(
        Engivix::UI::Button("Cancel").onClicked([modal]() { modal->close(); }).grow(1.0f).p(5),
        Engivix::UI::Button("Rename").onClicked([this, modal, newNamePtr, oldPath]() {
            if (!newNamePtr->empty() && *newNamePtr != oldPath.filename().string()) {
                std::filesystem::path newPath = oldPath.parent_path() / *newNamePtr;
                moveOrRenameAsset(oldPath.string(), newPath.string());
            }
            modal->close();
        }).grow(1.0f).p(5)
    );
    modal->setContent(Engivix::UI::VStack().Children(Engivix::UI::Label("Enter new name:").autoHeight().p(10), Engivix::UI::Box().autoHeight().p(10).Children(premiumInput), Engivix::UI::Box().autoHeight().p(10).Children(buttons)).widget);
    modal->show();
}

void SContentBrowser::moveOrRenameAsset(const std::string& oldPathStr, const std::string& newPathStr) {
    if (oldPathStr.empty() || newPathStr.empty() || oldPathStr == newPathStr) return;

    std::filesystem::path oldPath(oldPathStr);
    std::filesystem::path newPath(newPathStr);

    std::error_code ec;
    if (!std::filesystem::exists(oldPath, ec)) return;

    try {
        // 1. Rename/Move physical file on disk
        std::filesystem::rename(oldPath, newPath, ec);
        if (ec) {
            ENG_CORE_ERROR("SContentBrowser: Failed to move/rename file '{}' -> '{}': {}", oldPathStr, newPathStr, ec.message());
            return;
        }

        // 2. Move associated .meta file if exists
        std::string oldMeta = oldPathStr + ".meta";
        std::string newMeta = newPathStr + ".meta";
        if (std::filesystem::exists(oldMeta, ec)) {
            std::filesystem::rename(oldMeta, newMeta, ec);
        }

        // 3. Update AssetRegistry and AssetManager (+ companion hidden LOD files)
        Engivix::AssetRegistry::OnAssetMoved(oldPathStr, newPathStr);
        MoveCompanionLODFiles(oldPath, newPath);

        // 4. Update References in active scene
        auto activeScene = Engivix::Application::Get().GetSceneManager().GetActiveScene();
        if (activeScene) {
            activeScene->FixupAssetReferences(oldPathStr, newPathStr);
        }

        m_selectedPaths = {newPath.string()};
        ENG_CORE_INFO("SContentBrowser: Successfully moved/renamed '{}' -> '{}' with reference fixup", oldPathStr, newPathStr);

        refresh();
    } catch (const std::exception& e) {
        ENG_CORE_ERROR("SContentBrowser: Exception during move/rename: {}", e.what());
    }
}

void SContentBrowser::syncTreeViewSelection() {
    if (m_currentDirectory.empty() || !m_folderTree) return;
    if (m_currentDirectory.string() == VirtualRoot) {
        if (!m_folderTree->getRoots().empty()) m_folderTree->selectNode(m_folderTree->getRoots()[0]);
        return;
    }
    Ref<FTreeNode> currentNode = nullptr;
    size_t longestMatch = 0;
    auto& roots = m_folderTree->getRoots();
    if (roots.empty()) return;
    auto allRoot = roots[0];
    for (const auto& child : allRoot->children) {
        if (IsSubpathOf(m_currentDirectory, child->id)) {
            if (child->id.length() > longestMatch) {
                longestMatch = child->id.length();
                currentNode = child;
            }
        }
    }
    if (!currentNode) return;
    if (allRoot) allRoot->expanded = true;
    currentNode->expanded = true;
    std::filesystem::path relPath = std::filesystem::relative(m_currentDirectory, currentNode->id);
    if (relPath == ".") { m_folderTree->selectNode(currentNode); m_folderTree->invalidateVisibleNodesCache(); return; }
    for (const auto& part : relPath) {
        if (part == ".") continue;
        if (currentNode->children.size() == 1 && currentNode->children[0]->id == "__LOD_DUMMY__") {
             currentNode->children.clear(); populateTreeRecursive(currentNode, currentNode->id, 0);
        }
        auto it = std::find_if(currentNode->children.begin(), currentNode->children.end(), [&](const Ref<FTreeNode>& n) { return n->label == part.string(); });
        if (it != currentNode->children.end()) { currentNode = *it; currentNode->expanded = true; }
        else return; 
    }
    m_folderTree->selectNode(currentNode); m_folderTree->invalidateVisibleNodesCache();
}

static std::string ToLowerStr(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

static bool IsSupportedMeshImportExt(const std::string& extLower) {
    return extLower == ".fbx" || extLower == ".obj" || extLower == ".gltf" || extLower == ".glb" || extLower == ".dae";
}

static bool IsSupportedTextureImportExt(const std::string& extLower) {
    return extLower == ".png" || extLower == ".jpg" || extLower == ".jpeg" || extLower == ".tga" || extLower == ".bmp" || extLower == ".webp" || extLower == ".dds";
}

static void CopyDirectoryForPackImport(
    const std::filesystem::path& srcRoot,
    const std::filesystem::path& destRoot,
    std::vector<std::string>& outTexturePaths,
    std::vector<std::string>& outMeshPaths,
    std::vector<std::pair<std::string, std::string>>& outCopiedSourcePairs,
    int& outCopiedCount
) {
    std::error_code ec;
    std::filesystem::create_directories(destRoot, ec);

    // Detect multi-format pack roots (e.g. FBX/, glTF/, OBJ/, FBX (Unity)/) to avoid importing 4x duplicate meshes
    auto isFormatFolderName = [](const std::string& nameLower) -> int {
        if (nameLower == "gltf" || nameLower == "glb") return 4;
        if (nameLower == "fbx") return 3;
        if (nameLower == "dae" || nameLower == "collada") return 2;
        if (nameLower == "obj") return 1;
        if (nameLower == "fbx (unity)" || nameLower == "fbx_unity" || nameLower == "unity" || nameLower == "unreal") return 0;
        return -1;
    };

    std::vector<std::filesystem::path> formatSubdirs;
    std::filesystem::path chosenFormatSubdir;
    int bestFormatRank = -1;

    for (const auto& entry : std::filesystem::directory_iterator(srcRoot, ec)) {
        if (!entry.is_directory(ec)) continue;
        std::string dirNameLow = ToLowerStr(entry.path().filename().string());
        int rank = isFormatFolderName(dirNameLow);
        if (rank >= 0) {
            formatSubdirs.push_back(entry.path());
            if (rank > bestFormatRank) {
                bestFormatRank = rank;
                chosenFormatSubdir = entry.path();
            }
        }
    }

    const bool deduplicateFormats = (formatSubdirs.size() >= 2 && !chosenFormatSubdir.empty());

    for (auto it = std::filesystem::recursive_directory_iterator(srcRoot, ec);
         it != std::filesystem::recursive_directory_iterator(); ++it) {
        if (ec) continue;
        const auto& path = it->path();
        if (it->is_directory(ec)) {
            if (deduplicateFormats && path.parent_path() == srcRoot) {
                std::string dirNameLow = ToLowerStr(path.filename().string());
                if (isFormatFolderName(dirNameLow) >= 0 && path != chosenFormatSubdir) {
                    it.disable_recursion_pending();
                    continue;
                }
            }
            continue;
        }
        if (!it->is_regular_file(ec)) continue;

        std::filesystem::path rel = std::filesystem::relative(path, srcRoot, ec);
        if (ec || rel.empty()) continue;

        std::filesystem::path destPath = destRoot / rel;
        std::filesystem::create_directories(destPath.parent_path(), ec);
        std::filesystem::copy_file(path, destPath, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) continue;

        outCopiedCount++;
        std::string extLow = ToLowerStr(destPath.extension().string());
        std::string genericDest = destPath.generic_string();
        std::string genericSrc = path.lexically_normal().generic_string();
        if (IsSupportedTextureImportExt(extLow)) {
            outTexturePaths.push_back(genericDest);
            outCopiedSourcePairs.emplace_back(genericDest, genericSrc);
        } else if (IsSupportedMeshImportExt(extLow)) {
            outMeshPaths.push_back(genericDest);
            outCopiedSourcePairs.emplace_back(genericDest, genericSrc);
        }
    }
}

void SContentBrowser::onImportClicked() {
    auto paths = Engivix::NativeDialogs::PickFiles();
    if (!paths.empty()) ImportFiles(paths);
}

void SContentBrowser::onImportFolderClicked() {
    auto folderPath = Engivix::NativeDialogs::PickFolder();
    if (folderPath.has_value() && !folderPath->empty()) {
        ImportFiles({ *folderPath });
    }
}

void SContentBrowser::ImportFiles(const std::vector<std::string>& paths, bool showBatchOptions) {
    if (m_currentDirectory.empty() || m_currentDirectory.string() == VirtualRoot || paths.empty()) return;

    auto initialProfile = SmartAssetPipeline::ResolveImportProfile(m_currentDirectory.generic_string());
    std::error_code ec;
    bool containsFolder = false;
    int meshFileCount = 0;
    for (const auto& pathStr : paths) {
        std::filesystem::path src(pathStr);
        if (std::filesystem::is_directory(src, ec)) {
            containsFolder = true;
        } else if (IsSupportedMeshImportExt(ToLowerStr(src.extension().string()))) {
            meshFileCount++;
        }
    }

    if (showBatchOptions && (containsFolder || paths.size() > 1 || meshFileCount > 1)) {
        BatchImportSummary summary;
        summary.EntryCount = static_cast<int>(paths.size());
        summary.ContainsFolder = containsFolder;
        summary.TargetDirectory = m_currentDirectory.generic_string();
        if (paths.size() == 1) {
            summary.DisplayTitle = std::filesystem::path(paths[0]).filename().string();
        } else {
            summary.DisplayTitle = std::to_string(paths.size()) + " Selected Items";
        }

        Engivix::WeakRef<SContentBrowser> weakSelf(this);
        AssetImportWizard::ShowBatchImportDialog(summary, initialProfile, [weakSelf, paths](const ImportProfile& chosenProfile) {
            if (auto self = weakSelf.lock()) {
                self->executeBatchImport(paths, chosenProfile);
            }
        });
        return;
    }

    executeBatchImport(paths, initialProfile);
}

void SContentBrowser::executeBatchImport(const std::vector<std::string>& paths, const ImportProfile& profile) {
    if (m_currentDirectory.empty() || m_currentDirectory.string() == VirtualRoot || paths.empty()) return;

    struct ActiveImportScope {
        ActiveImportScope() { s_ActiveBatchImports.fetch_add(1, std::memory_order_acq_rel); }
        ~ActiveImportScope() { s_ActiveBatchImports.fetch_sub(1, std::memory_order_acq_rel); }
    };
    auto importScope = std::make_shared<ActiveImportScope>();

    EditorUI::SetBackgroundTaskStatus("Preparing batch import (" + std::to_string(paths.size()) + " item(s))...", 0.05f);

    Engivix::WeakRef<SContentBrowser> weakSelf(this);
    auto uiNotifications = std::make_shared<std::vector<std::string>>();
    auto copiedSourcePairs = std::make_shared<std::vector<std::pair<std::string, std::string>>>();
    std::filesystem::path batchTargetDir = m_currentDirectory;
    std::string batchMergeName = "Pack";
    std::error_code ec;
    if (paths.size() == 1 && std::filesystem::is_directory(std::filesystem::path(paths[0]), ec)) {
        batchMergeName = std::filesystem::path(paths[0]).filename().string();
    } else if (!m_currentDirectory.filename().empty()) {
        batchMergeName = m_currentDirectory.filename().string();
    }

    // Offload ALL file copies, Assimp material inspection, texture compression, LODs, and material generation to TaskScheduler
    TaskScheduler::Get().Enqueue([paths, profile, batchTargetDir, batchMergeName, copiedSourcePairs, uiNotifications]() {
        int count = 0;
        std::vector<std::string> importedTexturePaths;
        std::unordered_set<std::string> importedTextureSet;
        std::vector<std::string> importedMeshPaths;
        std::error_code workerEc;

        // Cache per-directory loose texture scans across all meshes in the same pack folder
        std::unordered_map<std::string, std::unordered_map<std::string, std::filesystem::path>> dirTexCache;

        auto pushUniqueTexture = [&](const std::string& gDst) {
            if (importedTextureSet.insert(gDst).second) {
                importedTexturePaths.push_back(gDst);
            }
        };

        auto copyLooseTextureIfPresent = [&](const std::filesystem::path& texSrc) {
            if (!std::filesystem::exists(texSrc, workerEc) || !std::filesystem::is_regular_file(texSrc, workerEc)) return;
            std::filesystem::path destTexDir = batchTargetDir / "Textures";
            std::filesystem::create_directories(destTexDir, workerEc);
            std::filesystem::path destTex = destTexDir / texSrc.filename();
            if (!std::filesystem::exists(destTex, workerEc)) {
                std::filesystem::copy_file(texSrc, destTex, std::filesystem::copy_options::overwrite_existing, workerEc);
                if (!workerEc) {
                    std::string gDst = destTex.generic_string();
                    pushUniqueTexture(gDst);
                    copiedSourcePairs->emplace_back(gDst, texSrc.lexically_normal().generic_string());
                }
            }
        };

        for (size_t i = 0; i < paths.size(); ++i) {
            const auto& pathStr = paths[i];
            try {
                std::filesystem::path srcPath(pathStr);
                if (!std::filesystem::exists(srcPath, workerEc)) continue;

                EditorUI::SetBackgroundTaskStatus(
                    "Staging " + srcPath.filename().string() + "...",
                    0.05f + 0.15f * (static_cast<float>(i) / static_cast<float>(std::max<size_t>(1, paths.size())))
                );

                if (std::filesystem::is_directory(srcPath, workerEc)) {
                    std::filesystem::path destRoot = batchTargetDir / srcPath.filename();
                    size_t beforeCount = importedTexturePaths.size();
                    CopyDirectoryForPackImport(srcPath, destRoot, importedTexturePaths, importedMeshPaths, *copiedSourcePairs, count);
                    for (size_t k = beforeCount; k < importedTexturePaths.size(); ++k) {
                        importedTextureSet.insert(importedTexturePaths[k]);
                    }
                    continue;
                }

                std::filesystem::path destPath = batchTargetDir / srcPath.filename();
                std::filesystem::copy_file(srcPath, destPath, std::filesystem::copy_options::overwrite_existing, workerEc);
                if (workerEc) continue;
                count++;

                std::string extLow = ToLowerStr(destPath.extension().string());
                std::string genericDest = destPath.generic_string();
                std::string genericSrc = srcPath.lexically_normal().generic_string();
                if (IsSupportedTextureImportExt(extLow)) {
                    pushUniqueTexture(genericDest);
                    copiedSourcePairs->emplace_back(genericDest, genericSrc);
                } else if (IsSupportedMeshImportExt(extLow)) {
                    copiedSourcePairs->emplace_back(genericDest, genericSrc);
                    if (extLow == ".gltf") {
                        std::filesystem::path binSrc = srcPath;
                        binSrc.replace_extension(".bin");
                        if (std::filesystem::exists(binSrc, workerEc)) {
                            std::filesystem::copy_file(binSrc, destPath.parent_path() / binSrc.filename(), std::filesystem::copy_options::overwrite_existing, workerEc);
                        }
                    } else if (extLow == ".obj") {
                        std::filesystem::path mtlSrc = srcPath;
                        mtlSrc.replace_extension(".mtl");
                        if (std::filesystem::exists(mtlSrc, workerEc)) {
                            std::filesystem::copy_file(mtlSrc, destPath.parent_path() / mtlSrc.filename(), std::filesystem::copy_options::overwrite_existing, workerEc);
                        }
                    }

                    std::vector<Engivix::ExtractedMaterialInfo> previewMats;
                    Engivix::Mesh::ExtractMaterialsFromFile(destPath.generic_string(), previewMats);
                    std::filesystem::path srcParent = srcPath.parent_path();
                    std::string parentKey = ToLowerStr(srcParent.lexically_normal().generic_string());
                    auto cacheIt = dirTexCache.find(parentKey);
                    if (cacheIt == dirTexCache.end()) {
                        std::unordered_map<std::string, std::filesystem::path> scanned;
                        std::filesystem::path srcGrandParent = srcParent.has_parent_path() ? srcParent.parent_path() : std::filesystem::path{};
                        for (const auto& dirCand : { srcParent, srcParent / "Textures", srcParent / "textures", srcGrandParent / "Textures", srcGrandParent / "textures" }) {
                            if (dirCand.empty() || !std::filesystem::exists(dirCand, workerEc)) continue;
                            for (const auto& entry : std::filesystem::directory_iterator(dirCand, workerEc)) {
                                if (entry.is_regular_file(workerEc) && IsSupportedTextureImportExt(ToLowerStr(entry.path().extension().string()))) {
                                    std::string fnLow = ToLowerStr(entry.path().filename().string());
                                    if (scanned.find(fnLow) == scanned.end()) {
                                        scanned[fnLow] = entry.path();
                                    }
                                }
                            }
                        }
                        cacheIt = dirTexCache.emplace(parentKey, std::move(scanned)).first;
                    }
                    const auto& sourceTexByName = cacheIt->second;

                    for (const auto& mat : previewMats) {
                        const std::string* texUris[] = { &mat.AlbedoTexture, &mat.NormalTexture, &mat.RoughnessTexture, &mat.MetallicTexture, &mat.AOTexture, &mat.EmissiveTexture };
                        bool anyMatchedForMat = false;
                        for (const std::string* uriPtr : texUris) {
                            if (uriPtr->empty()) continue;
                            std::string cleanUri = *uriPtr;
                            std::replace(cleanUri.begin(), cleanUri.end(), '\\', '/');
                            std::filesystem::path relCand = (srcParent / cleanUri).lexically_normal();
                            if (std::filesystem::exists(relCand, workerEc)) {
                                copyLooseTextureIfPresent(relCand);
                                anyMatchedForMat = true;
                            } else {
                                std::string fnLow = ToLowerStr(std::filesystem::path(cleanUri).filename().string());
                                if (auto it = sourceTexByName.find(fnLow); it != sourceTexByName.end()) {
                                    copyLooseTextureIfPresent(it->second);
                                    anyMatchedForMat = true;
                                }
                            }
                        }

                        if (!anyMatchedForMat && !mat.Name.empty()) {
                            std::string matLow = ToLowerStr(mat.Name);
                            for (const auto& [fnLow, texSrcPath] : sourceTexByName) {
                                std::string stemLow = ToLowerStr(texSrcPath.stem().string());
                                if (stemLow == matLow || stemLow.rfind(matLow + "_", 0) == 0) {
                                    copyLooseTextureIfPresent(texSrcPath);
                                }
                            }
                        }
                    }

                    importedMeshPaths.push_back(genericDest);
                }
            } catch (...) {}
        }

        if (count == 0) {
            EditorUI::ClearBackgroundTaskStatus();
            return;
        }

        int meshesProcessed = 0;
        std::atomic<int> texturesProcessed{ 0 };
        std::atomic<size_t> texturesDone{ 0 };
        size_t total = importedTexturePaths.size() + importedMeshPaths.size();
        if (total == 0) total = 1;

        // 1. Import & BC7/BC5/BC4 compress Textures FIRST in parallel across worker pool
        if (!importedTexturePaths.empty()) {
            const uint32_t texCount = static_cast<uint32_t>(importedTexturePaths.size());
            TaskScheduler::Get().ParallelFor(texCount, 1u, [&](uint32_t startIdx, uint32_t batchCount) {
                for (uint32_t k = 0; k < batchCount; ++k) {
                    const std::string& destStr = importedTexturePaths[startIdx + k];
                    size_t done = texturesDone.fetch_add(1, std::memory_order_relaxed) + 1;
                    float currentFrac = 0.20f + 0.30f * (static_cast<float>(done) / static_cast<float>(texCount));
                    EditorUI::SetBackgroundTaskStatus(
                        "Processing texture (" + std::to_string(done) + "/" + std::to_string(texCount) + ") " +
                        std::filesystem::path(destStr).filename().string() + "...",
                        currentFrac
                    );
                    if (SmartAssetPipeline::ImportTextureZeroTouch(destStr, profile)) {
                        texturesProcessed.fetch_add(1, std::memory_order_relaxed);
                    }
                }
            });
        }

        // 2. Import Meshes (either Merge All Meshes into unified .exmesh OR per-mesh Zero-Touch)
        std::vector<std::string> baseMeshes;
        for (const auto& destStr : importedMeshPaths) {
            std::string stem = std::filesystem::path(destStr).stem().string();
            if (stem.find("_LOD") == std::string::npos) {
                baseMeshes.push_back(destStr);
            }
        }

        if (profile.MergeAllMeshes && baseMeshes.size() > 1) {
            std::filesystem::path mergedPath = batchTargetDir / (batchMergeName + "_Merged.exmesh");
            auto progressCb = [](const std::string& status, float frac) {
                EditorUI::SetBackgroundTaskStatus(status, 0.50f + frac * 0.45f);
            };
            std::string createdMerged = SmartAssetPipeline::MergeMeshesToExMesh(baseMeshes, mergedPath.generic_string(), profile, progressCb);
            if (!createdMerged.empty()) {
                meshesProcessed = static_cast<int>(baseMeshes.size());
                uiNotifications->push_back("Merged " + std::to_string(meshesProcessed) + " meshes -> " + std::filesystem::path(createdMerged).filename().string());
            }
        } else {
            for (size_t idx = 0; idx < baseMeshes.size(); ++idx) {
                const auto& destStr = baseMeshes[idx];
                auto progressCb = [idx, &baseMeshes](const std::string& status, float frac) {
                    float totalFrac = 0.50f + 0.45f * ((static_cast<float>(idx) + frac) / static_cast<float>(std::max<size_t>(1, baseMeshes.size())));
                    EditorUI::SetBackgroundTaskStatus(status, totalFrac);
                };
                if (SmartAssetPipeline::ImportMeshZeroTouch(destStr, profile, progressCb)) {
                    meshesProcessed++;
                }
            }
        }

        // 3. Auto-PBR Material Generation for standalone texture-only imports
        std::vector<PBRTextureSet> pbrSets;
        if (meshesProcessed == 0 && !importedTexturePaths.empty()) {
            pbrSets = SmartAssetPipeline::FindPBRTextureSets(importedTexturePaths);
            for (const auto& set : pbrSets) {
                std::string createdMat = SmartAssetPipeline::CreatePBRMaterial(set);
                if (!createdMat.empty()) {
                    uiNotifications->push_back("Auto-created PBR Material: " + std::filesystem::path(createdMat).filename().string());
                }
            }
        }

        const int texTotal = texturesProcessed.load(std::memory_order_relaxed);
        if (meshesProcessed > 0) {
            uiNotifications->push_back(
                "Smart Zero-Touch: Imported " + std::to_string(meshesProcessed) + " 3D Model(s) & " +
                std::to_string(texTotal) + " Texture(s) with Auto-PBR Materials!"
            );
        } else if (texTotal > 0 && pbrSets.empty()) {
            uiNotifications->push_back("Imported " + std::to_string(texTotal) + " texture(s) with folder rules.");
        }

        // 4. Persist external SourceFilePath in .meta for one-click / auto file-watcher reimport
        for (const auto& [dstPath, srcPath] : *copiedSourcePairs) {
            SmartAssetPipeline::SetAssetSourceFile(dstPath, srcPath);
        }

        EditorUI::ClearBackgroundTaskStatus();
    }, TaskPriority::Normal, [weakSelf, copiedSourcePairs, uiNotifications, importScope]() mutable {
        importScope.reset();
        for (const auto& msg : *uiNotifications) {
            EditorUI::ShowNotification(msg, 1);
        }
        if (auto self = weakSelf.lock()) {
            for (const auto& [dstPath, srcPath] : *copiedSourcePairs) {
                self->registerExternalSourceWatch(dstPath, srcPath);
            }
            self->refresh();
        }
    });
}

void SContentBrowser::registerExternalSourceWatch(const std::string& contentAssetPath, const std::string& sourceFilePath) {
    if (contentAssetPath.empty() || sourceFilePath.empty()) return;
    std::error_code ec;
    std::filesystem::path srcP = std::filesystem::path(sourceFilePath).lexically_normal();
    std::filesystem::path dstP = std::filesystem::path(contentAssetPath).lexically_normal();
    if (!srcP.has_parent_path()) return;

    // Ignore internal Content files already covered by m_watchers
    std::string srcDirLow = ToLowerStr(srcP.parent_path().generic_string());
    std::string srcKey = ToLowerStr(srcP.generic_string());
    std::string dstGeneric = dstP.generic_string();
    if (ToLowerStr(dstGeneric) == srcKey) return;

    {
        std::lock_guard<std::mutex> lock(m_sourceChangesMutex);
        auto& list = m_sourceToContentAssets[srcKey];
        if (std::find(list.begin(), list.end(), dstGeneric) == list.end()) {
            list.push_back(dstGeneric);
        }
    }

    if (m_watchedSourceDirs.find(srcDirLow) != m_watchedSourceDirs.end()) {
        return;
    }
    if (!std::filesystem::exists(srcP.parent_path(), ec) || !std::filesystem::is_directory(srcP.parent_path(), ec)) {
        return;
    }

    m_watchedSourceDirs.insert(srcDirLow);
    auto alive = m_alive;
    auto watcher = std::make_unique<Engivix::FileWatcher>(
        srcP.parent_path().generic_string(),
        [this, alive](const std::string& changedPath, const std::string& action) {
            if (!alive || !alive->load(std::memory_order_acquire)) return;
            if (action != "modified" && action != "added") return;
            std::string key = ToLowerStr(std::filesystem::path(changedPath).lexically_normal().generic_string());
            std::lock_guard<std::mutex> lock(m_sourceChangesMutex);
            if (m_sourceToContentAssets.find(key) != m_sourceToContentAssets.end()) {
                m_pendingSourceReimports[key] = std::chrono::steady_clock::now();
            }
        }
    );
    watcher->Start();
    m_sourceWatchers.push_back(std::move(watcher));
}

void SContentBrowser::scanAndWatchTrackedSourcesInDirectory(const std::filesystem::path& dir) {
    std::error_code ec;
    if (dir.empty() || dir.string() == VirtualRoot || !std::filesystem::exists(dir, ec)) return;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec)) continue;
        std::string pStr = entry.path().generic_string();
        if (ToLowerStr(entry.path().extension().string()) == ".meta") continue;
        std::string trackedSrc = SmartAssetPipeline::GetAssetSourceFile(pStr);
        if (!trackedSrc.empty()) {
            registerExternalSourceWatch(pStr, trackedSrc);
        }
    }
}

void SContentBrowser::reimportAssetWithOptionalNewFile(const std::string& assetPath, const std::string& newSourceFile) {
    if (assetPath.empty()) return;
    EditorUI::SetBackgroundTaskStatus("Reimporting " + std::filesystem::path(assetPath).filename().string() + "...", 0.25f);
    ReimportResult res = SmartAssetPipeline::ReimportAsset(assetPath, newSourceFile);
    EditorUI::ClearBackgroundTaskStatus();

    if (res.Success) {
        if (!newSourceFile.empty()) {
            registerExternalSourceWatch(res.AssetPath, newSourceFile);
        }
        InvalidateThumbnail(res.AssetPath);
        EnqueueThumbnailRequest(res.AssetPath);
        refresh();
        EditorUI::ShowNotification(res.Message, 1);
    } else {
        EditorUI::ShowNotification(res.Message.empty() ? "Reimport failed!" : res.Message, 2);
    }
}

void SContentBrowser::saveTreeExpansionState() {}
void SContentBrowser::restoreTreeExpansionState(Ref<FTreeNode> node) {
    if (m_expandedPaths.contains(node->id)) node->expanded = true;
    for (auto& child : node->children) restoreTreeExpansionState(child);
}

void SContentBrowser::createMaterialInstance(const std::string& parentPath) {
    createAssetFile("MI_" + std::filesystem::path(parentPath).stem().string(), ".exmat", [&](std::ostream& file) {
        AssetHandle parentHandle = AssetManager::ImportAsset(parentPath);
        auto parentAsset = AssetManager::GetMaterial(parentHandle);

        nlohmann::json j;
        j["Handle"] = (uint64_t)Engivix::AssetHandle();
        j["Version"] = 1;
        j["ParentMaterial"] = parentPath;
        if (parentHandle != 0) {
            j["ParentMaterialHandle"] = static_cast<uint64_t>(parentHandle);
        }
        if (parentAsset && parentAsset->ShaderHandle != 0) {
            j["ShaderHandle"] = static_cast<uint64_t>(parentAsset->ShaderHandle);
        }

        if (parentAsset) {
            j["Properties"] = {
                { "Domain",                   static_cast<int>(parentAsset->Properties.Domain) },
                { "BlendMode",                static_cast<int>(parentAsset->Properties.BlendMode) },
                { "ShadingModel",             static_cast<int>(parentAsset->Properties.ShadingModel) },
                { "TwoSided",                 parentAsset->Properties.TwoSided },
                { "IsThinSurface",            parentAsset->Properties.IsThinSurface },
                { "UseMaterialAttributes",     parentAsset->Properties.UseMaterialAttributes },
                { "EnableGPWire",             parentAsset->Properties.EnableGPWire },
                { "CastRayTracedShadows",     parentAsset->Properties.CastRayTracedShadows },
                { "OpacityMaskClipValue",     parentAsset->Properties.OpacityMaskClipValue },
                { "TwoSidedSeparatePass",     parentAsset->Properties.TwoSidedSeparatePass },
                { "CastContactShadows",       parentAsset->Properties.CastContactShadows },
                { "DitheredLOD",              parentAsset->Properties.DitheredLOD },
                { "DitherOpacityMask",        parentAsset->Properties.DitherOpacityMask },
                { "TranslucencyLightingMode", parentAsset->Properties.TranslucencyLightingMode },
                { "RefractionDepthBias",      parentAsset->Properties.RefractionDepthBias },
                { "SeparateTranslucency",     parentAsset->Properties.SeparateTranslucency },
                { "DisableDepthTest",         parentAsset->Properties.DisableDepthTest },
                { "WriteDepthPass",           parentAsset->Properties.WriteDepthPass }
            };

            j["PropertyOverrides"] = {
                { "Domain",                   false },
                { "BlendMode",                false },
                { "ShadingModel",             false },
                { "TwoSided",                 false },
                { "IsThinSurface",            false },
                { "UseMaterialAttributes",     false },
                { "EnableGPWire",             false },
                { "CastRayTracedShadows",     false },
                { "OpacityMaskClipValue",     false },
                { "TwoSidedSeparatePass",     false },
                { "CastContactShadows",       false },
                { "DitheredLOD",              false },
                { "DitherOpacityMask",        false },
                { "TranslucencyLightingMode", false },
                { "RefractionDepthBias",      false },
                { "SeparateTranslucency",     false },
                { "DisableDepthTest",         false },
                { "WriteDepthPass",           false }
            };

            j["Parameters"] = nlohmann::json::object();
            for (const auto& [name, param] : parentAsset->Data.Parameters) {
                nlohmann::json pj;
                pj["override"] = false;
                switch (param.ParamType) {
                    case MaterialParameter::Type::Scalar:
                        pj["type"] = "Scalar";
                        pj["value"] = param.Scalar;
                        break;
                    case MaterialParameter::Type::Vector2:
                        pj["type"] = "Vector2";
                        pj["value"] = { param.Vector.x, param.Vector.y };
                        break;
                    case MaterialParameter::Type::Vector3:
                        pj["type"] = "Vector3";
                        pj["value"] = { param.Vector.x, param.Vector.y, param.Vector.z };
                        break;
                    case MaterialParameter::Type::Vector4:
                        pj["type"] = "Vector4";
                        pj["value"] = { param.Vector.x, param.Vector.y, param.Vector.z, param.Vector.w };
                        break;
                    case MaterialParameter::Type::Color:
                        pj["type"] = "Color";
                        pj["value"] = { param.Vector.r, param.Vector.g, param.Vector.b, param.Vector.a };
                        break;
                    case MaterialParameter::Type::Texture:
                        pj["type"] = "Texture";
                        if (param.Texture) pj["value"] = static_cast<uint64_t>(param.Texture);
                        else pj["value"] = nullptr;
                        break;
                }
                j["Parameters"][name] = pj;
            }
        } else {
            j["Properties"] = {
                { "Domain", 0 }, { "BlendMode", 0 }, { "ShadingModel", 0 }, { "TwoSided", false }
            };
            j["Parameters"] = nlohmann::json::object();
            j["Parameters"]["AlbedoColor"] = { {"type", "Color"}, {"value", {1.0, 1.0, 1.0, 1.0}}, {"override", false} };
            j["Parameters"]["Metallic"] = { {"type", "Scalar"}, {"value", 0.0}, {"override", false} };
            j["Parameters"]["Roughness"] = { {"type", "Scalar"}, {"value", 0.5}, {"override", false} };
            j["Parameters"]["Opacity"] = { {"type", "Scalar"}, {"value", 1.0}, {"override", false} };
            j["Parameters"]["EmissiveColor"] = { {"type", "Vector3"}, {"value", {0.0, 0.0, 0.0}}, {"override", false} };
        }

        file << j.dump(4);
    });
}

bool SContentBrowser::HasPendingThumbnailRequests() {
    std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
    return !s_ThumbnailQueue.empty() || s_ActiveThumbnailWrites.load(std::memory_order_relaxed) > 0;
}

void SContentBrowser::ClearThumbnailQueue() {
    std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
    s_ThumbnailQueue.clear();
    s_ThumbnailRequested.clear();
    s_ThumbnailRetries.clear();
}

size_t SContentBrowser::GetActiveThumbnailWrites() {
    return s_ActiveThumbnailWrites.load(std::memory_order_relaxed);
}

void SContentBrowser::SetOnThumbnailGeneratedCallback(std::function<void(const std::string&, const std::string&)> callback) {
    std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
    s_OnThumbnailGenerated = std::move(callback);
}

void SContentBrowser::EnqueueThumbnailRequest(const std::string& path) {
    std::string normalizedPath = path;
    std::replace(normalizedPath.begin(), normalizedPath.end(), '\\', '/');

    // Never generate thumbnails for .meta files, hidden generated LOD meshes, or non-visual files
    if (normalizedPath.ends_with(".meta") || normalizedPath.find(".meta.") != std::string::npos) return;
    if (IsGeneratedLODMeshPath(normalizedPath)) return;

    Engivix::AssetType type = Engivix::AssetRegistry::DetermineAssetType(normalizedPath);
    std::string ext = std::filesystem::path(normalizedPath).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    bool isVisual = (type == Engivix::AssetType::Blueprint ||
                     type == Engivix::AssetType::Material ||
                     type == Engivix::AssetType::Mesh ||
                     type == Engivix::AssetType::Animation ||
                     type == Engivix::AssetType::Texture2D ||
                     ext == ".exmat" || ext == ".exsh" || ext == ".exbp" ||
                     ext == ".exanim" || ext == ".bvh" || ext == ".anim" ||
                     ext == ".obj" || ext == ".fbx" || ext == ".glb" || ext == ".gltf" || ext == ".exmesh" ||
                     ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp");
    if (!isVisual) {
        return;
    }

    std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
    if (s_ThumbnailRequested.contains(normalizedPath)) return;
    s_ThumbnailRequested.insert(normalizedPath);
    s_ThumbnailQueue.push_back(normalizedPath);
}

void SContentBrowser::InvalidateThumbnail(const std::string& path) {
    std::string normalizedPath = path;
    std::replace(normalizedPath.begin(), normalizedPath.end(), '\\', '/');

    Engivix::AssetMetadata metadata;
    if (Engivix::AssetRegistry::GetAssetData(normalizedPath, metadata)) {
        std::error_code ec;
        if (!metadata.ThumbnailPath.empty() && std::filesystem::exists(metadata.ThumbnailPath)) {
            std::filesystem::remove(metadata.ThumbnailPath, ec);
        }
        std::string canonicalCache = Engivix::AssetRegistry::GetThumbnailCachePath(metadata.Handle);
        if (!canonicalCache.empty() && std::filesystem::exists(canonicalCache, ec)) {
            std::filesystem::remove(canonicalCache, ec);
        }
        std::string defaultCache = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        if (std::filesystem::exists(defaultCache)) {
            std::filesystem::remove(defaultCache, ec);
        }
        std::string root = Engivix::VFS::GetActiveProjectRoot();
        if (!root.empty()) {
            std::filesystem::path legacyProjCache = std::filesystem::path(root) / "cache" / "thumbnails" / (std::to_string((uint64_t)metadata.Handle) + ".png");
            if (std::filesystem::exists(legacyProjCache, ec)) {
                std::filesystem::remove(legacyProjCache, ec);
            }
        }
        metadata.ThumbnailPath = "";
        Engivix::AssetRegistry::RegisterAsset(metadata);
    }

    {
        std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
        s_ThumbnailRequested.erase(normalizedPath);
        s_ThumbnailRetries.erase(normalizedPath);
    }
    SAssetTile::InvalidateTile(normalizedPath);
    EnqueueThumbnailRequest(normalizedPath);
}

static std::vector<uint8_t> DownsampleImage128(const uint8_t* src, int srcW, int srcH, int dstW = 128, int dstH = 128) {
    std::vector<uint8_t> dst(dstW * dstH * 4);
    if (!src || srcW <= 0 || srcH <= 0) return dst;

    float scaleX = static_cast<float>(srcW) / static_cast<float>(dstW);
    float scaleY = static_cast<float>(srcH) / static_cast<float>(dstH);

    for (int dy = 0; dy < dstH; ++dy) {
        float syStart = dy * scaleY;
        float syEnd = (dy + 1) * scaleY;
        int y0 = static_cast<int>(syStart);
        int y1 = std::min(static_cast<int>(std::ceil(syEnd)), srcH);

        for (int dx = 0; dx < dstW; ++dx) {
            float sxStart = dx * scaleX;
            float sxEnd = (dx + 1) * scaleX;
            int x0 = static_cast<int>(sxStart);
            int x1 = std::min(static_cast<int>(std::ceil(sxEnd)), srcW);

            float rSum = 0.0f, gSum = 0.0f, bSum = 0.0f, aSum = 0.0f;
            float totalWeight = 0.0f;

            for (int y = y0; y < y1; ++y) {
                float yWeight = std::min(static_cast<float>(y + 1), syEnd) - std::max(static_cast<float>(y), syStart);
                if (yWeight <= 0.0f) continue;

                for (int x = x0; x < x1; ++x) {
                    float xWeight = std::min(static_cast<float>(x + 1), sxEnd) - std::max(static_cast<float>(x), sxStart);
                    if (xWeight <= 0.0f) continue;

                    float weight = xWeight * yWeight;
                    int srcIdx = (y * srcW + x) * 4;
                    rSum += src[srcIdx + 0] * weight;
                    gSum += src[srcIdx + 1] * weight;
                    bSum += src[srcIdx + 2] * weight;
                    aSum += src[srcIdx + 3] * weight;
                    totalWeight += weight;
                }
            }

            int dstIdx = (dy * dstW + dx) * 4;
            if (totalWeight > 0.0001f) {
                dst[dstIdx + 0] = static_cast<uint8_t>(std::clamp(rSum / totalWeight, 0.0f, 255.0f));
                dst[dstIdx + 1] = static_cast<uint8_t>(std::clamp(gSum / totalWeight, 0.0f, 255.0f));
                dst[dstIdx + 2] = static_cast<uint8_t>(std::clamp(bSum / totalWeight, 0.0f, 255.0f));
                dst[dstIdx + 3] = static_cast<uint8_t>(std::clamp(aSum / totalWeight, 0.0f, 255.0f));
            } else {
                int srcIdx = (std::clamp(static_cast<int>(syStart), 0, srcH - 1) * srcW + std::clamp(static_cast<int>(sxStart), 0, srcW - 1)) * 4;
                dst[dstIdx + 0] = src[srcIdx + 0];
                dst[dstIdx + 1] = src[srcIdx + 1];
                dst[dstIdx + 2] = src[srcIdx + 2];
                dst[dstIdx + 3] = src[srcIdx + 3];
            }
        }
    }
    return dst;
}

void SContentBrowser::ProcessNextThumbnailRequest() {
    if (!NVRHIDeviceManager::Get().IsInitialized()) {
        return;
    }

    // Defer GPU thumbnail captures while batch imports are actively staging & compressing assets
    if (s_ActiveBatchImports.load(std::memory_order_acquire) > 0) {
        return;
    }

    std::string path;
    {
        std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
        if (s_ThumbnailQueue.empty()) return;

        // Frame Budgeting: Throttle heavy thumbnail work (~12 thumbnails/sec max) to keep viewport silky smooth
        static auto s_LastThumbnailTime = std::chrono::steady_clock::time_point{};
        auto now = std::chrono::steady_clock::now();
        auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(now - s_LastThumbnailTime).count();
        if (elapsedMs < 80 && s_LastThumbnailTime != std::chrono::steady_clock::time_point{}) return;
        s_LastThumbnailTime = now;

        path = s_ThumbnailQueue.front();
        s_ThumbnailQueue.erase(s_ThumbnailQueue.begin());
    }

    // Safety: Validate that the asset file still physically exists on disk (or isn't a directory)
    std::string physicalPath = Engivix::VFS::Resolve(path);
    std::error_code ec;
    if (physicalPath.empty() || !std::filesystem::exists(physicalPath, ec) || std::filesystem::is_directory(physicalPath, ec)) {
        std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
        s_ThumbnailRequested.erase(path);
        s_ThumbnailRetries.erase(path);
        return; // Silently discard missing, deleted, or expired assets
    }

    if (path.ends_with(".meta") || path.find(".meta.") != std::string::npos) {
        std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
        s_ThumbnailRequested.erase(path);
        s_ThumbnailRetries.erase(path);
        return;
    }

    Engivix::AssetType resolvedType = Engivix::AssetRegistry::DetermineAssetType(path);
    std::string ext = std::filesystem::path(path).extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

    bool isVisual = (resolvedType == Engivix::AssetType::Blueprint ||
                     resolvedType == Engivix::AssetType::Material ||
                     resolvedType == Engivix::AssetType::Mesh ||
                     resolvedType == Engivix::AssetType::Animation ||
                     resolvedType == Engivix::AssetType::Texture2D ||
                     ext == ".exmat" || ext == ".exsh" || ext == ".exbp" ||
                     ext == ".exanim" || ext == ".bvh" || ext == ".anim" ||
                     ext == ".obj" || ext == ".fbx" || ext == ".glb" || ext == ".gltf" || ext == ".exmesh" ||
                     ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp");
    if (!isVisual) {
        std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
        s_ThumbnailRequested.erase(path);
        s_ThumbnailRetries.erase(path);
        return;
    }

    // Double check that it still needs a thumbnail
    Engivix::AssetMetadata metadata;
    if (Engivix::AssetRegistry::GetAssetData(path, metadata) && metadata.Handle != 0) {
        if (!metadata.ThumbnailPath.empty() && std::filesystem::exists(metadata.ThumbnailPath)) {
            std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
            s_ThumbnailRetries.erase(path);
            return; // Already generated
        }
        std::string existingCache;
        if (Engivix::AssetRegistry::HasCachedThumbnail(metadata.Handle, &existingCache)) {
            metadata.ThumbnailPath = existingCache;
            Engivix::AssetRegistry::RegisterAsset(metadata);
            SAssetTile::UpdateTileThumbnail(path, existingCache);
            SThumbnailPreview::OnThumbnailReady(path, existingCache);
            std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
            s_ThumbnailRetries.erase(path);
            return;
        }
    } else {
        // If not in registry or handle is 0, register it first
        Engivix::AssetHandle handle = Engivix::AssetManager::ImportAsset(path);
        metadata.Handle = handle;
        metadata.FilePath = path;
        metadata.Name = std::filesystem::path(path).stem().string();
        metadata.Type = resolvedType;

        Engivix::AssetRegistry::RegisterAsset(metadata);
    }

    // Ensure asset is registered in AssetManager
    if (metadata.Handle != 0) {
        Engivix::AssetManager::ImportAsset(metadata.Handle, path);
    }

    // Now render the thumbnail
    int width = 128;
    int height = 128;
    std::vector<uint8_t> pixels;
    bool isDirect2D = false;

    // Async Fast-path: 2D Texture decoding + downsampling + PNG write completely offloaded off the Main Thread
    if (metadata.Type == AssetType::Texture2D || ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga" || ext == ".bmp" || ext == ".dds" || ext == ".webp") {
        std::string cachePath = Engivix::AssetRegistry::GetThumbnailCachePath(metadata.Handle);
        if (cachePath.empty()) {
            cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
        }

        s_ActiveThumbnailWrites.fetch_add(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
            s_ThumbnailRetries.erase(path);
        }

        auto writeSucceeded = std::make_shared<bool>(false);
        TaskScheduler::Get().Enqueue([cachePath, path, physicalPath, ext, metadata, width, height, writeSucceeded]() {
            struct WriteGuard {
                ~WriteGuard() { s_ActiveThumbnailWrites.fetch_sub(1, std::memory_order_relaxed); }
            } guard;

            std::vector<uint8_t> finalPixels;
            if (ext == ".dds" || Engivix::TextureCompression::IsDDSFile(physicalPath)) {
                std::vector<uint8_t> ddsRgba;
                uint32_t ddsW = 0, ddsH = 0;
                if (Engivix::TextureCompression::LoadDDSAsRGBA(physicalPath, ddsRgba, ddsW, ddsH) && ddsW > 0 && ddsH > 0) {
                    finalPixels = DownsampleImage128(ddsRgba.data(), static_cast<int>(ddsW), static_cast<int>(ddsH), width, height);
                }
            } else {
                int srcW = 0, srcH = 0, srcChannels = 0;
                unsigned char* srcData = stbi_load(physicalPath.c_str(), &srcW, &srcH, &srcChannels, 4);
                if (srcData && srcW > 0 && srcH > 0) {
                    finalPixels = DownsampleImage128(srcData, srcW, srcH, width, height);
                    stbi_image_free(srcData);
                }
            }

            if (finalPixels.empty()) {
                return;
            }
            for (size_t i = 3; i < finalPixels.size(); i += 4) {
                finalPixels[i] = 255;
            }

            std::error_code ec2;
            std::filesystem::create_directories(std::filesystem::path(cachePath).parent_path(), ec2);
            if (stbi_write_png(cachePath.c_str(), width, height, 4, finalPixels.data(), width * 4)) {
                std::string fallbackCache = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
                if (cachePath != fallbackCache) {
                    std::filesystem::create_directories("cache/thumbnails", ec2);
                    std::filesystem::copy_file(cachePath, fallbackCache, std::filesystem::copy_options::overwrite_existing, ec2);
                }
                Engivix::AssetMetadata updatedMeta = metadata;
                updatedMeta.ThumbnailPath = cachePath;
                Engivix::AssetRegistry::RegisterAsset(updatedMeta);
                Engivix::AssetRegistry::WriteMetadataToFile(path, updatedMeta);
                *writeSucceeded = true;
                ENG_CORE_INFO("SContentBrowser: Generated thumbnail for {} -> {}", path, cachePath);
            }
        }, TaskPriority::Low, [path, cachePath, writeSucceeded]() {
            if (!*writeSucceeded) {
                std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
                s_ThumbnailRequested.erase(path);
                s_ThumbnailRetries.erase(path);
                return;
            }
            SAssetTile::UpdateTileThumbnail(path, cachePath);
            SThumbnailPreview::OnThumbnailReady(path, cachePath);
            std::function<void(const std::string&, const std::string&)> cb = nullptr;
            {
                std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
                cb = s_OnThumbnailGenerated;
            }
            if (cb) {
                cb(path, cachePath);
            }
        });
        return;
    } else if (metadata.Type == AssetType::Animation || ext == ".exanim" || ext == ".bvh" || ext == ".anim") {
        auto animClient = std::make_shared<AnimViewportClient>();
        animClient->SetViewportRect(glm::vec4(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
        animClient->SetShowGrid(false);
        animClient->SetBackgroundColor(glm::vec4(0.12f, 0.12f, 0.125f, 1.0f));
        if (animClient->LoadAnimationClip(physicalPath)) {
            float dur = animClient->GetDuration();
            animClient->SetTime(dur * 0.25f); // 25% pose
            animClient->OnTick(0.016f);
            animClient->OnRender();
            uint32_t capW = width, capH = height;
            animClient->CaptureFrame(pixels, capW, capH);
        }
    }

    if (pixels.empty()) {
        // Create Viewport Client
        auto client = std::make_shared<AssetViewportClient>();
        client->SetViewportRect(glm::vec4(0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height)));
        client->animate(false);
        client->backgroundColor({0.12f, 0.12f, 0.125f, 1.0f}); // UE5-style dark background

        if (metadata.Type == AssetType::Mesh || ext == ".obj" || ext == ".fbx" || ext == ".glb" || ext == ".gltf" || ext == ".exmesh") {
            Engivix::AssetManager::GetMesh(metadata.Handle);
            if (!AssetManager::IsAssetLoaded(metadata.Handle) && AssetManager::IsLoading(metadata.Handle)) {
                std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
                int& retries = s_ThumbnailRetries[path];
                if (retries < 120) {
                    retries++;
                    s_ThumbnailQueue.push_back(path);
                    return;
                }
                s_ThumbnailRetries.erase(path);
            }
            client->mesh(metadata.Handle);
        } else if (metadata.Type == AssetType::Material || ext == ".exmat" || ext == ".exsh") {
            auto matAsset = Engivix::AssetManager::GetAsset<Engivix::AssetType::Material>(metadata.Handle);
            if (!matAsset) {
                matAsset = CreateRef<MaterialAsset>();
                matAsset->Handle = metadata.Handle;
                MaterialSerializer::Deserialize(physicalPath, matAsset);
            }
            if (!matAsset) return;

            MaterialData runtimeData = ToRuntimeMaterial(*matAsset);

            // Verify all referenced textures are fully loaded before rendering thumbnail
            bool texturesStillLoading = false;
            for (const auto& [paramName, param] : runtimeData.Parameters) {
                if (param.ParamType == MaterialParameter::Type::Texture && param.Texture != 0) {
                    if (!AssetManager::IsAssetLoaded(param.Texture)) {
                        AssetManager::GetTexture2D(param.Texture); // Kick off async load if not already started
                        if (AssetManager::IsLoading(param.Texture) || !AssetManager::IsAssetLoaded(param.Texture)) {
                            texturesStillLoading = true;
                        }
                    }
                }
            }

            if (texturesStillLoading) {
                std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
                int& retries = s_ThumbnailRetries[path];
                if (retries < 120) { // allow up to ~2 seconds for async disk I/O & decompression
                    retries++;
                    s_ThumbnailQueue.push_back(path);
                    return;
                }
                s_ThumbnailRetries.erase(path);
            }

            client->material(runtimeData);
            std::filesystem::path exshP = std::filesystem::path(physicalPath).replace_extension(".exsh");
            if (std::filesystem::exists(exshP)) {
                AssetHandle shHandle = matAsset->ShaderHandle != 0 ? matAsset->ShaderHandle : AssetManager::ImportAsset(exshP.generic_string());
                if (shHandle != 0) {
                    matAsset->ShaderHandle = shHandle;
                    client->shaderHandle(shHandle);
                }
            } else if (matAsset->ShaderHandle) {
                client->shaderHandle(matAsset->ShaderHandle);
            }
        } else if (metadata.Type == AssetType::Blueprint || ext == ".exbp") {
            Engivix::AssetManager::GetAsset<Engivix::AssetType::Blueprint>(metadata.Handle);
            client->blueprint(metadata.Handle);
        } else if (metadata.Type == AssetType::Animation || ext == ".exanim" || ext == ".bvh" || ext == ".anim") {
            client->SetPreviewPrimitive(EPreviewPrimitiveType::Sphere);
            client->animation(physicalPath);
        } else {
            return;
        }

        client->OnTick(0.016f);
        uint32_t capW = width, capH = height;
        if (!client->CaptureFrame(pixels, capW, capH)) {
            std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
            s_ThumbnailRequested.erase(path);
            s_ThumbnailRetries.erase(path);
            return;
        }
        if (capW != static_cast<uint32_t>(width) || capH != static_cast<uint32_t>(height)) {
            pixels = DownsampleImage128(pixels.data(), static_cast<int>(capW), static_cast<int>(capH), width, height);
        }
    }

    // Generate canonical path for the cached thumbnail (do NOT register ThumbnailPath until PNG is written to disk!)
    std::string cachePath = Engivix::AssetRegistry::GetThumbnailCachePath(metadata.Handle);
    if (cachePath.empty()) {
        cachePath = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
    }

    // Offload vertical pixel flip, PNG compression, directory creation, and file I/O to background workers via TaskScheduler
    s_ActiveThumbnailWrites.fetch_add(1, std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
        s_ThumbnailRetries.erase(path);
    }

    TaskScheduler::Get().Enqueue([cachePath, path, metadata, rawPixels = std::move(pixels), width, height]() {
        struct WriteGuard {
            ~WriteGuard() { s_ActiveThumbnailWrites.fetch_sub(1, std::memory_order_relaxed); }
        } guard;

        std::vector<uint8_t> finalPixels = std::move(rawPixels);
        for (size_t i = 3; i < finalPixels.size(); i += 4) {
            finalPixels[i] = 255;
        }

        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(cachePath).parent_path(), ec);
        int writeSuccess = stbi_write_png(cachePath.c_str(), width, height, 4, finalPixels.data(), width * 4);
        if (writeSuccess) {
            std::string fallbackCache = "cache/thumbnails/" + std::to_string((uint64_t)metadata.Handle) + ".png";
            if (cachePath != fallbackCache) {
                std::filesystem::create_directories("cache/thumbnails", ec);
                std::filesystem::copy_file(cachePath, fallbackCache, std::filesystem::copy_options::overwrite_existing, ec);
            }
            Engivix::AssetMetadata updatedMeta = metadata;
            updatedMeta.ThumbnailPath = cachePath;
            Engivix::AssetRegistry::RegisterAsset(updatedMeta);
            // Do NOT rewrite native asset files (.exmat/.exbp/.exmesh) just for cached ThumbnailPath,
            // as rewriting them triggers FileWatcher "modified" -> InvalidateThumbnail -> infinite loop.
            std::string assetExt = ToLowerStr(std::filesystem::path(path).extension().string());
            bool isNativeFile = (assetExt == ".exmat" || assetExt == ".exbp" || assetExt == ".exmesh" ||
                                 assetExt == ".exskel" || assetExt == ".exphysasset" || assetExt == ".exprefab" ||
                                 assetExt == ".exanim" || assetExt == ".exui" || assetExt == ".exgui" ||
                                 assetExt == ".exiui" || assetExt == ".igui" || assetExt == ".exasset");
            if (!isNativeFile) {
                Engivix::AssetRegistry::WriteMetadataToFile(path, updatedMeta);
            }
            ENG_CORE_INFO("SContentBrowser: Generated thumbnail for {} -> {}", path, cachePath);
        } else {
            ENG_CORE_ERROR("SContentBrowser: Failed to write thumbnail PNG for {} to {}", path, cachePath);
        }
    }, TaskPriority::Low, [path, cachePath]() {
        SAssetTile::UpdateTileThumbnail(path, cachePath);
        SThumbnailPreview::OnThumbnailReady(path, cachePath);
        std::function<void(const std::string&, const std::string&)> cb = nullptr;
        {
            std::lock_guard<std::mutex> lock(s_ThumbnailMutex);
            cb = s_OnThumbnailGenerated;
        }
        if (cb) {
            cb(path, cachePath);
        }
    });
}

void SContentBrowser::updateCategoryFilterBar() {
    if (!m_categoryFilterBar) return;
    m_categoryFilterBar->clearSlots();

    struct CategoryPill {
        EAssetCategoryFilter filter;
        std::string label;
        std::string icon;
        glm::vec4 color;
    };

    std::vector<CategoryPill> pills = {
        { EAssetCategoryFilter::All,        "All",        "layers",              glm::vec4(0.85f, 0.85f, 0.90f, 1.0f) },
        { EAssetCategoryFilter::Blueprints, "Blueprints", "nodetree",            glm::vec4(0.20f, 0.60f, 1.00f, 1.0f) },
        { EAssetCategoryFilter::Materials,  "Materials",  "material",            glm::vec4(0.25f, 0.85f, 0.45f, 1.0f) },
        { EAssetCategoryFilter::Textures,   "Textures",   "image",               glm::vec4(0.95f, 0.35f, 0.35f, 1.0f) },
        { EAssetCategoryFilter::Models,     "Models",     "outliner_ob_mesh",    glm::vec4(0.20f, 0.80f, 0.95f, 1.0f) },
        { EAssetCategoryFilter::Animations, "Animations", "action",              glm::vec4(0.95f, 0.60f, 0.20f, 1.0f) },
        { EAssetCategoryFilter::Audio,      "Audio",      "outliner_ob_speaker", glm::vec4(0.95f, 0.80f, 0.25f, 1.0f) },
        { EAssetCategoryFilter::Levels,     "Levels",     "scene_data",          glm::vec4(0.70f, 0.45f, 0.95f, 1.0f) }
    };

    for (const auto& pill : pills) {
        bool isSelected = (m_activeCategoryFilter == pill.filter);
        auto btn = SNew(SButton).style(editor::EditorStyles::FilterPill(isSelected)).widget;
        btn->h(22.0f);
        btn->padding(6.0f, 2.0f);
        
        auto content = SNew(SHorizontalBox).spacing(4).vCenter()
            + hSlot().autoWidth().vCenter()[
                Engivix::UI::Icon(pill.icon).iconSize(11.0f).color(isSelected ? glm::vec4(1.0f) : pill.color)
            ]
            + hSlot().autoWidth().vCenter()[
                Engivix::UI::Text(pill.label).color(isSelected ? glm::vec4(1.0f) : glm::vec4(0.75f, 0.77f, 0.82f, 0.9f)).bold(isSelected).fontSize(11.0f).vCenter()
            ];
        btn->setContent(content);

        EAssetCategoryFilter targetFilter = pill.filter;
        btn->onClicked([this, targetFilter]() {
            m_activeCategoryFilter = targetFilter;
            updateCategoryFilterBar();
            applyScanResults(m_currentFiles);
        });

        m_categoryFilterBar->addSlot(btn).autoWidth().vCenter().p(2.0f, 0.0f);
    }

    // "Show Raw Sources" toggle pill (UE5 / Unity style: hides raw .fbx/.obj once cooked to .exmesh/.exanim)
    auto rawBtn = SNew(SButton).style(editor::EditorStyles::FilterPill(m_showRawSources)).widget;
    rawBtn->h(22.0f);
    rawBtn->padding(6.0f, 2.0f);
    auto rawContent = SNew(SHorizontalBox).spacing(4).vCenter()
        + hSlot().autoWidth().vCenter()[
            Engivix::UI::Icon(m_showRawSources ? "eye" : "eye-off").iconSize(11.0f).color(m_showRawSources ? glm::vec4(1.0f) : glm::vec4(0.65f, 0.68f, 0.74f, 1.0f))
        ]
        + hSlot().autoWidth().vCenter()[
            Engivix::UI::Text("Show Raw Sources").color(m_showRawSources ? glm::vec4(1.0f) : glm::vec4(0.65f, 0.68f, 0.74f, 0.9f)).bold(m_showRawSources).fontSize(11.0f).vCenter()
        ];
    rawBtn->setContent(rawContent);
    rawBtn->onClicked([this]() {
        m_showRawSources = !m_showRawSources;
        updateCategoryFilterBar();
        applyScanResults(m_currentFiles);
    });
    m_categoryFilterBar->addSlot(rawBtn).autoWidth().vCenter().p(6.0f, 0.0f);
}

bool SContentBrowser::MatchesSearchFilter(const FFileEntry& entry, const std::string& filter) {
    // 1. Category Filter Pass (always allow directories so navigation stays active)
    if (!entry.IsDirectory && m_activeCategoryFilter != EAssetCategoryFilter::All) {
        std::string ext = entry.Extension;
        std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

        bool categoryMatched = false;
        switch (m_activeCategoryFilter) {
            case EAssetCategoryFilter::Blueprints:
                categoryMatched = (entry.Type == EFileType::Blueprint || ext == ".exbp");
                break;
            case EAssetCategoryFilter::Materials:
                categoryMatched = (entry.Type == EFileType::Material || ext == ".exmat");
                break;
            case EAssetCategoryFilter::Textures:
                categoryMatched = (entry.Type == EFileType::Texture || ext == ".extex" || ext == ".png" || ext == ".jpg" || ext == ".tga" || ext == ".bmp");
                break;
            case EAssetCategoryFilter::Audio:
                categoryMatched = (entry.Type == EFileType::Audio || ext == ".wav" || ext == ".mp3" || ext == ".ogg");
                break;
            case EAssetCategoryFilter::Levels:
                categoryMatched = (entry.Type == EFileType::Scene || ext == ".exlvl");
                break;
            case EAssetCategoryFilter::Models:
                categoryMatched = (entry.Type == EFileType::Model || ext == ".glb" || ext == ".gltf" || ext == ".obj" || ext == ".fbx");
                break;
            case EAssetCategoryFilter::Animations:
                categoryMatched = (entry.Type == EFileType::Animation || ext == ".exanim" || ext == ".bvh" || ext == ".anim");
                break;
            default:
                categoryMatched = true;
                break;
        }

        if (!categoryMatched) return false;
    }

    if (filter.empty()) return true;

    // Tokenize search query by space or comma
    std::vector<std::string> tokens;
    std::stringstream ss(filter);
    std::string token;
    while (std::getline(ss, token, ' ')) {
        // Trim token
        token.erase(0, token.find_first_not_of(" \t\r\n,"));
        token.erase(token.find_last_not_of(" \t\r\n,") + 1);
        if (!token.empty()) {
            tokens.push_back(token);
        }
    }

    if (tokens.empty()) return true;

    for (const auto& t : tokens) {
        std::string tokenLower = t;
        std::transform(tokenLower.begin(), tokenLower.end(), tokenLower.begin(), ::tolower);

        bool tokenMatched = false;

        if (tokenLower.rfind("tag:", 0) == 0) {
            std::string tagQuery = tokenLower.substr(4);
            Engivix::AssetMetadata metadata;
            if (Engivix::AssetRegistry::GetAssetData(entry.Path, metadata)) {
                for (const auto& tag : metadata.Tags) {
                    std::string tagLower = tag;
                    std::transform(tagLower.begin(), tagLower.end(), tagLower.begin(), ::tolower);
                    if (tagLower.find(tagQuery) != std::string::npos) {
                        tokenMatched = true;
                        break;
                    }
                }
            }
        }
        else if (tokenLower.rfind("type:", 0) == 0) {
            std::string typeQuery = tokenLower.substr(5);
            std::string ext = entry.Extension;
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

            std::string typeDisplay = "file";
            if (entry.IsDirectory) typeDisplay = "folder";
            else if (entry.Type == EFileType::Texture) typeDisplay = "texture";
            else if (entry.Type == EFileType::Model) typeDisplay = "mesh";
            else if (entry.Type == EFileType::Audio) typeDisplay = "audio";
            else if (entry.Type == EFileType::Script) typeDisplay = "script";
            else if (entry.Type == EFileType::Blueprint) typeDisplay = "blueprint";
            else if (entry.Type == EFileType::Material) typeDisplay = "material";
            else if (entry.Type == EFileType::Scene) typeDisplay = "level";
            else if (entry.Type == EFileType::Prefab) typeDisplay = "prefab";
            else if (entry.Type == EFileType::Animation) typeDisplay = "animation";
            else if (entry.Type == EFileType::Asset) {
                if (ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui") {
                    typeDisplay = "ui";
                } else {
                    // Determine asset type by reading registry
                    Engivix::AssetMetadata metadata;
                    if (Engivix::AssetRegistry::GetAssetData(entry.Path, metadata)) {
                        if (metadata.Type == AssetType::Material) typeDisplay = "material";
                        else if (metadata.Type == AssetType::Mesh) typeDisplay = "mesh";
                        else if (metadata.Type == AssetType::Texture2D) typeDisplay = "texture";
                        else if (metadata.Type == AssetType::Blueprint) typeDisplay = "blueprint";
                        else if (metadata.Type == AssetType::UI) typeDisplay = "ui";
                    }
                }
            }

            if (typeDisplay.find(typeQuery) != std::string::npos) {
                tokenMatched = true;
            }
        }
        else {
            // Standard substring match on name
            std::string nameLower = entry.Name;
            std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
            if (nameLower.find(tokenLower) != std::string::npos) {
                tokenMatched = true;
            }
        }

        if (!tokenMatched) {
            return false; // All tokens must match (AND)
        }
    }

    return true;
}

} // namespace Engivix::UI