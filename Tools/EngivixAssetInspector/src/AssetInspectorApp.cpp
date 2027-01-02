#include "AssetInspectorApp.h"

#include <Engivix/Audio/AudioCue.h>
#include <Engivix/Audio/AudioMixer.h>
#include <Engivix/Core/DerivedDataCache.h>
#include <Engivix/Core/Log.h>
#include <Engivix/Core/VFS.h>
#include <Engivix/Renderer/NVRHI/NVRHIDeviceManager.h>
#include <Engivix/Scene/Scene.h>

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SToast.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SCodeEditor.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorBlock.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SDivider.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Visual/SAsyncImage.h"
#include "EngivixUI/Runtime/Widgets/Visual/SBadge.h"
#include "EngivixUI/Runtime/Widgets/Visual/SStatusBar.h"
#include "EngivixUI/Editor/Widgets/Property/SPropertyGrid.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace Engivix::Tools {

    using namespace Engivix::UI;

    namespace {
        std::string FormatFloat(float v, int precision = 2) {
            std::ostringstream ss;
            ss << std::fixed << std::setprecision(precision) << v;
            return ss.str();
        }

        std::string FormatBytes(size_t bytes) {
            if (bytes < 1024) return std::to_string(bytes) + " B";
            if (bytes < 1024 * 1024) return FormatFloat(static_cast<float>(bytes) / 1024.0f, 1) + " KB";
            return FormatFloat(static_cast<float>(bytes) / (1024.0f * 1024.0f), 2) + " MB";
        }

        std::string ResolveDefaultContentFolder() {
            // Try common Engivix vertical slice Content directories first so first launch feels immediately alive!
            std::vector<std::filesystem::path> candidates;
            if (const char* userProfile = std::getenv("USERPROFILE")) {
                candidates.push_back(std::filesystem::path(userProfile) / "Documents" / "Engivix" / "Projects" / "ArenaVanguard" / "Content");
                candidates.push_back(std::filesystem::path(userProfile) / "Documents" / "Engivix" / "Projects");
            }
            candidates.push_back(std::filesystem::current_path() / "EngineContent");
            candidates.push_back(std::filesystem::current_path());

            std::error_code ec;
            for (const auto& c : candidates) {
                if (std::filesystem::exists(c, ec) && std::filesystem::is_directory(c, ec)) {
                    return c.lexically_normal().string();
                }
            }
            return std::filesystem::current_path().string();
        }

        Ref<SButton> MakePillButton(const std::string& label, const glm::vec4& bg, std::function<void()> onClick) {
            auto btn = SNew(SButton)
                .text(label)
                .padding(8.0f, 4.0f)
                .cornerRadius(4.0f)
                .onClicked(std::move(onClick))
                .widget;
            btn->color(bg);
            btn->normal().color(bg);
            btn->hovered().color(bg + glm::vec4(0.08f, 0.08f, 0.10f, 0.0f));
            btn->clicked().color(bg - glm::vec4(0.04f, 0.04f, 0.04f, 0.0f));
            return btn;
        }
    }

    AssetInspectorApp::AssetInspectorApp(const std::string& initialPath, int maxFrames, Engivix::CommandLineArgs args)
        : Engivix::Application(Engivix::EngineMode::Mode2D, args, false)
        , m_MaxFrames(maxFrames)
    {
        GetWindowManager().SetTitle("Engivix Asset Inspector (.exmat / .exanim / .excue) — Powered by EXUI");

        BuildUI();

        // Register Ctrl+S and Ctrl+R shortcuts
        RegisterShortcut(KeyCode::S, InputMod::Control, [this]() { SaveCurrentAsset(); });
        RegisterShortcut(KeyCode::R, InputMod::Control, [this]() { ReloadCurrentAsset(); });

        if (!initialPath.empty()) {
            OpenPath(initialPath);
        } else {
            OpenPath(ResolveDefaultContentFolder());
        }

        ENG_CORE_INFO("EngivixAssetInspector: Ready (Root='{}')", m_RootFolder);
    }

    AssetInspectorApp::~AssetInspectorApp() {
        StopAudioCuePreview();
        m_AudioPreviewScene.reset();

        m_RootPathInput.Reset();
        m_TreeSearchBox.Reset();
        m_AssetTree.Reset();
        m_AssetTitleLabel.Reset();
        m_AssetTypeBadge.Reset();
        m_DirtyBadge.Reset();
        m_FilterBtnAll.Reset();
        m_FilterBtnMat.Reset();
        m_FilterBtnAnim.Reset();
        m_FilterBtnCue.Reset();
        m_InspectorScroll.Reset();
        m_InspectorHost.Reset();
        m_JsonEditor.Reset();
        m_JsonStatusLabel.Reset();
        m_StatusBar.Reset();
        m_ToastContainer.Reset();

        if (auto* uiBackend = GetUIBackend()) {
            uiBackend->setRootWidget(nullptr);
            uiBackend->shutdown();
        }
        if (NVRHIDeviceManager::Get().IsInitialized()) {
            NVRHIDeviceManager::Get().Shutdown();
        }
    }

    void AssetInspectorApp::OnWindowClose(const Engivix::WindowCloseEvent& e) {
        Application::OnWindowClose(e);
    }

    void AssetInspectorApp::OnWindowDrop(const Engivix::WindowDropEvent& e) {
        Application::OnWindowDrop(e);
        if (e.Paths.empty()) return;

        // Open first dropped folder or supported asset!
        for (const auto& dropped : e.Paths) {
            std::error_code ec;
            std::filesystem::path p(dropped);
            if (std::filesystem::is_directory(p, ec) || AssetDocument::DetectKind(p) != AssetKind::Unknown) {
                OpenPath(dropped);
                ShowToast("Dropped: " + p.filename().string(), 1);
                return;
            }
        }
        ShowToast("Dropped file is not a folder, .exmat, .exanim, or .excue", 2);
    }

    void AssetInspectorApp::OnKeyPressed(const Engivix::KeyPressedEvent& e) {
        Application::OnKeyPressed(e);
        if (e.Code == KeyCode::F5) {
            RebuildAssetTree();
            ShowToast("Refreshed asset tree", 0);
        }
    }

    void AssetInspectorApp::OnUpdate(float deltaTime) {
        if (m_MaxFrames > 0) {
            ++m_FrameCount;
            if (m_FrameCount >= m_MaxFrames) {
                Close();
                return;
            }
        }

        // Flush progressive async texture uploads for .exmat thumbnails
        SAsyncImage::ProcessPendingGPUUploads(2);

        // Live disk hot-reload polling (every 0.45s)
        if (m_HotReloadEnabled && !m_Doc.FilePath.empty()) {
            m_HotReloadTimer += deltaTime;
            if (m_HotReloadTimer >= 0.45f) {
                m_HotReloadTimer = 0.0f;
                if (m_Doc.HasDiskModification()) {
                    if (!m_Doc.Dirty) {
                        if (m_Doc.Reload()) {
                            RebuildInspectorPane();
                            RefreshJsonPreview();
                            RefreshHeaderAndStatus();
                            ShowToast("Hot-reloaded from disk: " + m_Doc.DisplayName, 1);
                        }
                    } else if (!m_Doc.ExternalChangeDetected) {
                        m_Doc.ExternalChangeDetected = true;
                        RefreshHeaderAndStatus();
                        ShowToast("External disk edit detected (unsaved local changes kept — click Reload to sync)", 2);
                    }
                }
            }
        }
    }

    void AssetInspectorApp::BuildUI() {
        const auto& palette = Theme::get().getPalette();

        // ── Top Studio Toolbar ──────────────────────────────────────────────
        m_RootPathInput = SNew(SEditableText)
            .placeholder("Folder or asset path (.exmat / .exanim / .excue) — or drag & drop here...")
            .onTextCommitted([this](const std::string& p) {
                if (!p.empty()) OpenPath(p);
            })
            .widget;

        auto openBtn = MakePillButton("Open", glm::vec4(0.18f, 0.42f, 0.78f, 1.0f), [this]() {
            if (m_RootPathInput) OpenPath(m_RootPathInput->getText());
        });

        auto saveBtn = MakePillButton("Save (Ctrl+S)", glm::vec4(0.16f, 0.56f, 0.34f, 1.0f), [this]() {
            SaveCurrentAsset();
        });

        auto reloadBtn = MakePillButton("Reload", glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [this]() {
            ReloadCurrentAsset();
        });

        auto newCueBtn = MakePillButton("+ New .excue", glm::vec4(0.45f, 0.30f, 0.65f, 1.0f), [this]() {
            CreateNewAudioCueInRoot();
        });

        auto hotReloadToggle = CreateRef<SCheckbox>();
        hotReloadToggle->label("Hot-Reload")
            .isChecked(m_HotReloadEnabled)
            .onCheckStateChanged([this](bool checked) {
                m_HotReloadEnabled = checked;
                RefreshHeaderAndStatus();
                ShowToast(checked ? "Live Hot-Reload ON" : "Live Hot-Reload OFF", 0);
            });

        auto expertToggle = CreateRef<SCheckbox>();
        expertToggle->label("Show Expert Settings")
            .isChecked(m_ShowExpertSettings)
            .onCheckStateChanged([this](bool checked) {
                m_ShowExpertSettings = checked;
                RebuildInspectorPane();
            });

        auto toolbar = CreateRef<SBorder>();
        toolbar->color(glm::vec4(0.11f, 0.115f, 0.135f, 1.0f))
            .borderColor(glm::vec4(0.22f, 0.23f, 0.27f, 1.0f))
            .borderThickness(1.0f)
            .padding(FMargin(10.0f, 7.0f));
        toolbar->setContent(
            HStack().spacing(8.0f).vCenter()
            + hSlot().autoWidth().vCenter()[
                Label("ENGIVIX ASSET INSPECTOR").bold().color(glm::vec4(0.35f, 0.72f, 1.0f, 1.0f))
            ]
            + hSlot().fill(1.0f).vCenter()[ m_RootPathInput ]
            + hSlot().autoWidth().vCenter()[ openBtn ]
            + hSlot().autoWidth().vCenter()[ saveBtn ]
            + hSlot().autoWidth().vCenter()[ reloadBtn ]
            + hSlot().autoWidth().vCenter()[ newCueBtn ]
            + hSlot().autoWidth().vCenter()[ hotReloadToggle ]
            + hSlot().autoWidth().vCenter()[ expertToggle ]
        );

        // ── Left Pane: Asset Explorer (SSearchBox + Type Filter + STreeView) ─
        m_TreeSearchBox = SNew(SSearchBox)
            .placeholder("Filter assets...")
            .onTextChanged([this](const std::string& q) {
                m_SearchQuery = q;
                if (m_AssetTree) {
                    m_AssetTree->setFilterText(q);
                }
            })
            .widget;

        auto setFilter = [this](FilterKind fk) {
            m_FilterKind = fk;
            RebuildAssetTree();
        };

        m_FilterBtnAll  = MakePillButton("All",   glm::vec4(0.22f, 0.44f, 0.78f, 1.0f), [=]() { setFilter(FilterKind::All); });
        m_FilterBtnMat  = MakePillButton("MAT",   glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [=]() { setFilter(FilterKind::Material); });
        m_FilterBtnAnim = MakePillButton("ANIM",  glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [=]() { setFilter(FilterKind::Animation); });
        m_FilterBtnCue  = MakePillButton("CUE",   glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [=]() { setFilter(FilterKind::AudioCue); });

        auto filterRow = HStack().spacing(4.0f)
            + hSlot().fill(1.0f)[ m_FilterBtnAll ]
            + hSlot().fill(1.0f)[ m_FilterBtnMat ]
            + hSlot().fill(1.0f)[ m_FilterBtnAnim ]
            + hSlot().fill(1.0f)[ m_FilterBtnCue ];

        m_AssetTree = CreateRef<STreeView>();
        m_AssetTree->onSelectionChanged([this](Ref<FTreeNode> node, EInputMods) {
            if (!node) return;
            auto it = node->attributes.find("assetPath");
            if (it != node->attributes.end() && !it->second.empty()) {
                SelectAssetFile(it->second);
            }
        });

        auto leftPane = SNew(SBorder)
            .color(glm::vec4(0.095f, 0.10f, 0.118f, 1.0f))
            .padding(FMargin(8.0f, 8.0f))[
                VStack().spacing(6.0f)
                + vSlot().autoHeight()[
                    HStack().spacing(6.0f).vCenter()
                    + hSlot().fill(1.0f)[ Label("ASSET BROWSER").bold().color(palette.OnSurfaceVariant) ]
                    + hSlot().autoWidth()[
                        MakePillButton("Refresh", glm::vec4(0.20f, 0.21f, 0.26f, 1.0f), [this]() {
                            RebuildAssetTree();
                        })
                    ]
                ]
                + vSlot().autoHeight()[ m_TreeSearchBox ]
                + vSlot().autoHeight()[ filterRow ]
                + vSlot().fill(1.0f)[ m_AssetTree ]
            ].widget;

        // ── Center Pane: Structured Property Inspector ───────────────────────
        m_AssetTitleLabel = Label("Select or drop an .exmat / .exanim / .excue asset").bold().color(palette.OnSurface);
        m_AssetTypeBadge = CreateRef<SBadge>();
        m_AssetTypeBadge->text("READY").colorGray();
        m_DirtyBadge = CreateRef<SBadge>();
        m_DirtyBadge->text("CLEAN").colorGreen();

        auto inspectorHeader = SNew(SBorder)
            .color(glm::vec4(0.125f, 0.13f, 0.155f, 1.0f))
            .padding(FMargin(10.0f, 8.0f))[
                HStack().spacing(8.0f).vCenter()
                + hSlot().autoWidth().vCenter()[ m_AssetTypeBadge ]
                + hSlot().fill(1.0f).vCenter()[ m_AssetTitleLabel ]
                + hSlot().autoWidth().vCenter()[ m_DirtyBadge ]
            ].widget;

        m_InspectorHost = VStack().spacing(8.0f);
        m_InspectorScroll = SNew(SScrollBox)[ m_InspectorHost ].widget;

        auto centerPane = SNew(SBorder)
            .color(glm::vec4(0.105f, 0.11f, 0.13f, 1.0f))
            .padding(FMargin(0.0f))[
                VStack().spacing(0.0f)
                + vSlot().autoHeight()[ inspectorHeader ]
                + vSlot().fill(1.0f).p(8.0f)[ m_InspectorScroll ]
            ].widget;

        // ── Right Pane: Live JSON Code Editor (SCodeEditor) ──────────────────
        m_JsonEditor = CreateRef<SCodeEditor>();
        m_JsonEditor->language(ECodeLanguage::CPlusPlus)
            .showLineNumbers(true)
            .fontSize(13.0f)
            .text("{\n  \"hint\": \"Select an asset on the left or drag & drop a file/folder into this window.\"\n}");

        m_JsonStatusLabel = Label("Live JSON synced").color(palette.OnSurfaceVariant);

        auto applyJsonBtn = MakePillButton("Apply JSON", glm::vec4(0.20f, 0.48f, 0.80f, 1.0f), [this]() {
            if (!m_JsonEditor || m_Doc.Kind == AssetKind::Unknown) return;
            std::string err;
            if (m_Doc.ApplyJsonText(m_JsonEditor->getText(), err)) {
                RebuildInspectorPane();
                RefreshHeaderAndStatus();
                if (m_JsonStatusLabel) m_JsonStatusLabel->text("Applied JSON to inspector (press Save to write disk)");
                ShowToast("Applied JSON edits", 1);
            } else {
                if (m_JsonStatusLabel) m_JsonStatusLabel->text(err);
                ShowToast(err, 3);
            }
        });

        auto formatJsonBtn = MakePillButton("Sync from UI", glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [this]() {
            RefreshJsonPreview();
            if (m_JsonStatusLabel) m_JsonStatusLabel->text("Synced JSON from Inspector UI");
        });

        auto rightPane = SNew(SBorder)
            .color(glm::vec4(0.09f, 0.095f, 0.112f, 1.0f))
            .padding(FMargin(8.0f, 8.0f))[
                VStack().spacing(6.0f)
                + vSlot().autoHeight()[
                    HStack().spacing(6.0f).vCenter()
                    + hSlot().fill(1.0f)[ Label("LIVE JSON").bold().color(palette.OnSurfaceVariant) ]
                    + hSlot().autoWidth()[ formatJsonBtn ]
                    + hSlot().autoWidth()[ applyJsonBtn ]
                ]
                + vSlot().fill(1.0f)[ m_JsonEditor ]
                + vSlot().autoHeight()[ m_JsonStatusLabel ]
            ].widget;

        // ── 3-Pane Horizontal Splitter ───────────────────────────────────────
        auto splitter = CreateRef<SSplitter>();
        splitter->orientation(ESplitDirection::Horizontal);
        splitter->fill();
        splitter->addSlot(leftPane).fill(0.24f).minWidth(200.0f);
        splitter->addSlot(centerPane).fill(0.46f).minWidth(320.0f);
        splitter->addSlot(rightPane).fill(0.30f).minWidth(240.0f);

        // ── Bottom Status Bar ────────────────────────────────────────────────
        m_StatusBar = CreateRef<SStatusBar>();
        m_StatusBar->backgroundColor(glm::vec4(0.08f, 0.085f, 0.105f, 1.0f))
            .leftText("Ready")
            .centerText("0 assets")
            .rightText("Ctrl+S Save  |  Ctrl+R Reload  |  F5 Refresh  |  Drop files/folders");

        // ── Toast Notification Overlay ───────────────────────────────────────
        m_ToastContainer = VStack().spacing(6.0f);

        auto mainLayout = VStack().spacing(0.0f)
            + vSlot().autoHeight()[ toolbar ]
            + vSlot().fill(1.0f)[ splitter ]
            + vSlot().autoHeight()[ m_StatusBar ];

        auto rootOverlay = SNew(SOverlay)
            + oSlot().hFill().vFill()[ mainLayout ]
            + oSlot().hRight().vBottom().padding(FMargin(0.0f, 0.0f, 16.0f, 36.0f))[ m_ToastContainer ];

        if (auto* uiBackend = GetUIBackend()) {
            uiBackend->setRootWidget(rootOverlay.widget);
        }

        RebuildInspectorPane();
    }

    void AssetInspectorApp::OpenPath(const std::string& rawPath) {
        if (rawPath.empty()) return;

        std::string cleaned = rawPath;
        // Strip surrounding quotes if pasted from Windows Explorer "Copy as path"
        if (cleaned.size() >= 2 && cleaned.front() == '"' && cleaned.back() == '"') {
            cleaned = cleaned.substr(1, cleaned.size() - 2);
        }

        std::error_code ec;
        std::filesystem::path p(cleaned);
        if (!std::filesystem::exists(p, ec)) {
            ShowToast("Path not found: " + cleaned, 3);
            return;
        }

        if (std::filesystem::is_directory(p, ec)) {
            m_RootFolder = p.lexically_normal().string();
            if (m_RootPathInput) m_RootPathInput->text(m_RootFolder);

            // Auto-configure DerivedDataCache next to project root if Content/ was opened
            if (p.filename() == "Content" && p.has_parent_path()) {
                Engivix::DerivedDataCache::SetCacheDirectory((p.parent_path() / ".engivix_ddc").string());
            }

            RebuildAssetTree();
            RefreshHeaderAndStatus();
            return;
        }

        // Single file opened or dropped
        if (AssetDocument::DetectKind(p) != AssetKind::Unknown) {
            if (p.has_parent_path()) {
                m_RootFolder = p.parent_path().lexically_normal().string();
                if (m_RootPathInput) m_RootPathInput->text(m_RootFolder);
                RebuildAssetTree();
            }
            SelectAssetFile(p.lexically_normal().string());
        } else {
            ShowToast("Unsupported asset file: " + p.filename().string(), 2);
        }
    }

    Ref<FTreeNode> AssetInspectorApp::ScanDirectoryRecursive(const std::filesystem::path& dir, size_t& outAssetCount) {
        std::error_code ec;
        std::vector<std::filesystem::directory_entry> subDirs;
        std::vector<std::filesystem::directory_entry> files;

        for (const auto& entry : std::filesystem::directory_iterator(dir, std::filesystem::directory_options::skip_permission_denied, ec)) {
            if (entry.is_directory(ec)) {
                const std::string name = entry.path().filename().string();
                if (!name.empty() && name[0] == '.') continue;
                subDirs.push_back(entry);
            } else if (entry.is_regular_file(ec)) {
                const AssetKind k = AssetDocument::DetectKind(entry.path());
                if (k == AssetKind::Unknown) continue;
                if (m_FilterKind == FilterKind::Material  && k != AssetKind::Material)  continue;
                if (m_FilterKind == FilterKind::Animation && k != AssetKind::Animation) continue;
                if (m_FilterKind == FilterKind::AudioCue  && k != AssetKind::AudioCue)  continue;
                files.push_back(entry);
            }
        }

        std::sort(subDirs.begin(), subDirs.end(), [](const auto& a, const auto& b) {
            return a.path().filename().string() < b.path().filename().string();
        });
        std::sort(files.begin(), files.end(), [](const auto& a, const auto& b) {
            return a.path().filename().string() < b.path().filename().string();
        });

        auto folderNode = CreateRef<FTreeNode>(dir.string(), dir.filename().string().empty() ? dir.string() : dir.filename().string());
        folderNode->icon = "folder";
        folderNode->iconColor = { 0.85f, 0.72f, 0.35f, 1.0f };
        folderNode->expanded = true;

        for (const auto& sd : subDirs) {
            size_t subCount = 0;
            auto childFolder = ScanDirectoryRecursive(sd.path(), subCount);
            if (childFolder && subCount > 0) {
                folderNode->addChild(childFolder);
                outAssetCount += subCount;
            }
        }

        for (const auto& f : files) {
            const AssetKind k = AssetDocument::DetectKind(f.path());
            std::string prefix = (k == AssetKind::Material) ? "[MAT] " :
                                 (k == AssetKind::Animation) ? "[ANIM] " : "[CUE] ";
            auto fileNode = CreateRef<FTreeNode>(f.path().string(), prefix + f.path().filename().string());
            fileNode->attributes["assetPath"] = f.path().lexically_normal().string();
            if (k == AssetKind::Material) {
                fileNode->icon = "circle";
                fileNode->iconColor = { 0.35f, 0.78f, 1.0f, 1.0f };
            } else if (k == AssetKind::Animation) {
                fileNode->icon = "play";
                fileNode->iconColor = { 0.42f, 0.88f, 0.52f, 1.0f };
            } else {
                fileNode->icon = "volume-2";
                fileNode->iconColor = { 0.92f, 0.55f, 0.98f, 1.0f };
            }
            folderNode->addChild(fileNode);
            ++outAssetCount;
        }

        return folderNode;
    }

    void AssetInspectorApp::RebuildAssetTree() {
        if (!m_AssetTree) return;

        // Highlight active filter pill
        auto styleFilter = [](Ref<SButton>& btn, bool active) {
            if (!btn) return;
            glm::vec4 c = active ? glm::vec4(0.20f, 0.48f, 0.82f, 1.0f) : glm::vec4(0.20f, 0.21f, 0.26f, 1.0f);
            btn->color(c);
            btn->normal().color(c);
        };
        styleFilter(m_FilterBtnAll,  m_FilterKind == FilterKind::All);
        styleFilter(m_FilterBtnMat,  m_FilterKind == FilterKind::Material);
        styleFilter(m_FilterBtnAnim, m_FilterKind == FilterKind::Animation);
        styleFilter(m_FilterBtnCue,  m_FilterKind == FilterKind::AudioCue);

        m_AssetTree->clear();
        m_ScannedAssetCount = 0;

        if (m_RootFolder.empty()) return;

        std::error_code ec;
        std::filesystem::path rootPath(m_RootFolder);
        if (!std::filesystem::exists(rootPath, ec) || !std::filesystem::is_directory(rootPath, ec)) {
            return;
        }

        auto rootNode = ScanDirectoryRecursive(rootPath, m_ScannedAssetCount);
        if (rootNode && m_ScannedAssetCount > 0) {
            m_AssetTree->addRoot(rootNode);
            if (!m_SearchQuery.empty()) {
                m_AssetTree->setFilterText(m_SearchQuery);
            }
        } else {
            auto emptyNode = CreateRef<FTreeNode>("__empty__", "No .exmat / .exanim / .excue found");
            emptyNode->enabled = false;
            m_AssetTree->addRoot(emptyNode);
        }

        RefreshHeaderAndStatus();
    }

    void AssetInspectorApp::SelectAssetFile(const std::string& filePath) {
        if (!m_Doc.Load(filePath)) {
            ShowToast(m_Doc.LastError, 3);
            return;
        }
        m_HotReloadTimer = 0.0f;
        RebuildInspectorPane();
        RefreshJsonPreview();
        RefreshHeaderAndStatus();
    }

    void AssetInspectorApp::SaveCurrentAsset() {
        if (m_Doc.Kind == AssetKind::Unknown) {
            ShowToast("No asset selected to save", 2);
            return;
        }
        if (m_Doc.Save()) {
            RefreshJsonPreview();
            RefreshHeaderAndStatus();
            ShowToast("Saved " + m_Doc.DisplayName, 1);
        } else {
            ShowToast(m_Doc.LastError, 3);
        }
    }

    void AssetInspectorApp::ReloadCurrentAsset() {
        if (m_Doc.FilePath.empty()) return;
        if (m_Doc.Reload()) {
            RebuildInspectorPane();
            RefreshJsonPreview();
            RefreshHeaderAndStatus();
            ShowToast("Reloaded " + m_Doc.DisplayName, 0);
        } else {
            ShowToast(m_Doc.LastError, 3);
        }
    }

    void AssetInspectorApp::CreateNewAudioCueInRoot() {
        if (m_RootFolder.empty()) {
            ShowToast("Open a folder first to create a new .excue asset", 2);
            return;
        }

        std::filesystem::path dir(m_RootFolder);
        std::filesystem::path candidate = dir / "SFX_NewCue.excue";
        int idx = 1;
        std::error_code ec;
        while (std::filesystem::exists(candidate, ec)) {
            candidate = dir / ("SFX_NewCue_" + std::to_string(idx++) + ".excue");
        }

        if (m_Doc.CreateStarterAudioCue(candidate.string())) {
            RebuildAssetTree();
            RebuildInspectorPane();
            RefreshJsonPreview();
            RefreshHeaderAndStatus();
            ShowToast("Created " + candidate.filename().string(), 1);
        } else {
            ShowToast(m_Doc.LastError, 3);
        }
    }

    void AssetInspectorApp::PlayCurrentAudioCue(int variantIndex) {
        if (m_Doc.Kind != AssetKind::AudioCue) return;
        if (!m_Doc.AudioCue.IsValid()) {
            ShowToast("Audio cue has no sound variants to play.", 2);
            return;
        }

        if (!m_AudioPreviewScene) {
            m_AudioPreviewScene = std::make_shared<Engivix::Scene>();
        }

        auto resolveSoundPath = [&](const std::string& rawPath) -> std::string {
            if (rawPath.empty()) return {};
            std::error_code ec;
            std::filesystem::path p(rawPath);
            if (std::filesystem::exists(p, ec)) return p.lexically_normal().string();

            if (!m_Doc.FilePath.empty()) {
                std::filesystem::path cueDir = std::filesystem::path(m_Doc.FilePath).parent_path();
                if (std::filesystem::exists(cueDir / p, ec)) {
                    return (cueDir / p).lexically_normal().string();
                }
                if (cueDir.has_parent_path() && std::filesystem::exists(cueDir.parent_path() / p, ec)) {
                    return (cueDir.parent_path() / p).lexically_normal().string();
                }
            }

            if (!m_RootFolder.empty()) {
                std::filesystem::path rootP(m_RootFolder);
                if (std::filesystem::exists(rootP / p, ec)) {
                    return (rootP / p).lexically_normal().string();
                }
                if (rootP.has_parent_path() && std::filesystem::exists(rootP.parent_path() / p, ec)) {
                    return (rootP.parent_path() / p).lexically_normal().string();
                }
            }

            std::string vfsResolved = Engivix::VFS::Resolve(rawPath);
            if (!vfsResolved.empty() && std::filesystem::exists(vfsResolved, ec)) {
                return vfsResolved;
            }
            return {};
        };

        Engivix::AudioCueAsset previewCue = m_Doc.AudioCue;
        if (variantIndex >= 0 && variantIndex < static_cast<int>(m_Doc.AudioCue.Variants.size())) {
            previewCue.Variants.clear();
            previewCue.Variants.push_back(m_Doc.AudioCue.Variants[static_cast<size_t>(variantIndex)]);
            previewCue.CooldownSeconds = 0.0f;
            previewCue.AvoidLastIndex = false;
        }

        size_t resolvedCount = 0;
        for (auto& v : previewCue.Variants) {
            std::string resolved = resolveSoundPath(v.SoundPath);
            if (!resolved.empty()) {
                v.SoundPath = resolved;
                ++resolvedCount;
            }
        }

        if (resolvedCount == 0) {
            ShowToast("Sound file not found on disk. Check variant SoundPath.", 3);
            return;
        }

        const uint32_t handle = Engivix::AudioCuePlayer::Get().PlayCue2D(
            m_AudioPreviewScene.get(), previewCue, 1.0f, m_Doc.FilePath + (variantIndex >= 0 ? ("#v" + std::to_string(variantIndex)) : ""));
        if (handle != 0) {
            m_LastCueVoiceHandle = handle;
            ShowToast("Playing cue: " + previewCue.Name + (variantIndex >= 0 ? (" (Variant #" + std::to_string(variantIndex + 1) + ")") : ""), 1);
        } else {
            ShowToast("Could not play cue (check cooldown, max voices, or audio format).", 2);
        }
    }

    void AssetInspectorApp::StopAudioCuePreview() {
        if (m_AudioPreviewScene && m_LastCueVoiceHandle != 0) {
            Engivix::AudioMixer::Get().StopSource(m_AudioPreviewScene.get(), m_LastCueVoiceHandle);
            m_LastCueVoiceHandle = 0;
        }
    }

    void AssetInspectorApp::MarkDirty(bool refreshJson) {
        m_Doc.Dirty = true;
        if (refreshJson) {
            RefreshJsonPreview();
        }
        RefreshHeaderAndStatus();
    }

    void AssetInspectorApp::RefreshJsonPreview() {
        if (!m_JsonEditor) return;
        if (m_Doc.Kind == AssetKind::Unknown) {
            m_JsonEditor->text("{\n  \"hint\": \"Select an asset on the left or drag & drop a file/folder here.\"\n}");
            return;
        }
        m_JsonEditor->text(m_Doc.BuildPreviewJson());
        if (m_JsonStatusLabel) {
            if (m_Doc.Kind == AssetKind::Animation) {
                m_JsonStatusLabel->text("Compact JSON mode (50k+ keyframe tracks preserved safely on disk)");
            } else {
                m_JsonStatusLabel->text("Live JSON synced with Inspector UI");
            }
        }
    }

    void AssetInspectorApp::RefreshHeaderAndStatus() {
        if (m_AssetTitleLabel) {
            if (m_Doc.Kind == AssetKind::Unknown) {
                m_AssetTitleLabel->text("Select or drop an .exmat / .exanim / .excue asset");
            } else {
                m_AssetTitleLabel->text(m_Doc.DisplayName + (m_Doc.Dirty ? " *" : ""));
            }
        }

        if (m_AssetTypeBadge) {
            m_AssetTypeBadge->text(AssetDocument::KindTag(m_Doc.Kind));
            if (m_Doc.Kind == AssetKind::Material) m_AssetTypeBadge->colorBlue();
            else if (m_Doc.Kind == AssetKind::Animation) m_AssetTypeBadge->colorGreen();
            else if (m_Doc.Kind == AssetKind::AudioCue) m_AssetTypeBadge->backgroundColor({ 0.60f, 0.32f, 0.85f, 1.0f });
            else m_AssetTypeBadge->colorGray();
        }

        if (m_DirtyBadge) {
            if (m_Doc.Kind == AssetKind::Unknown) {
                m_DirtyBadge->text("IDLE").colorGray();
            } else if (m_Doc.ExternalChangeDetected) {
                m_DirtyBadge->text("DISK CHANGED").colorOrange();
            } else if (m_Doc.Dirty) {
                m_DirtyBadge->text("UNSAVED").colorOrange();
            } else {
                m_DirtyBadge->text("SAVED").colorGreen();
            }
        }

        if (m_StatusBar) {
            std::string left = m_Doc.FilePath.empty() ? ("Folder: " + m_RootFolder) : m_Doc.FilePath;
            std::string center = std::to_string(m_ScannedAssetCount) + " assets  |  Hot-Reload: " + (m_HotReloadEnabled ? "ON" : "OFF");
            m_StatusBar->leftText(left).centerText(center);
        }
    }

    void AssetInspectorApp::ShowToast(const std::string& message, int toastType) {
        if (!m_ToastContainer) return;

        // Keep max 3 visible toasts
        auto children = m_ToastContainer->getChildren();
        while (children.size() >= 3) {
            m_ToastContainer->removeChild(children.front());
            children.erase(children.begin());
        }

        EToastType tt = EToastType::Info;
        if (toastType == 1) tt = EToastType::Success;
        else if (toastType == 2) tt = EToastType::Warning;
        else if (toastType == 3) tt = EToastType::Error;

        auto toast = CreateRef<SToast>();
        WeakRef<SToast> weakToast = toast;
        toast->message(message).type(tt).duration(3.2f).onExpired([this, weakToast]() {
            if (auto strong = weakToast.lock()) {
                if (m_ToastContainer) {
                    m_ToastContainer->removeChild(strong);
                }
            }
        });
        toast->construct();
        m_ToastContainer->addSlot().autoHeight()[ toast ];
    }

    void AssetInspectorApp::RebuildInspectorPane() {
        if (!m_InspectorHost) return;
        m_InspectorHost->clearSlots();

        if (m_Doc.Kind == AssetKind::Unknown) {
            m_InspectorHost->addSlot().autoHeight().p(16.0f)[
                VStack().spacing(10.0f)
                + vSlot().autoHeight()[ Label("Engivix Standalone Asset Inspector").bold().color({ 0.85f, 0.90f, 1.0f, 1.0f }) ]
                + vSlot().autoHeight()[ Label("Fast standalone EXUI tool for tuning .exmat materials, .exanim animation notifies/DDC, and .excue audio cues without opening the full Engine Editor.").color({ 0.65f, 0.68f, 0.75f, 1.0f }) ]
                + vSlot().autoHeight()[ Label("Tip: Click any asset in the left tree, or drag & drop any file/folder directly onto this window!").color({ 0.45f, 0.72f, 1.0f, 1.0f }) ]
            ];
            return;
        }

        auto grid = CreateRef<SPropertyGrid>();
        grid->construct();

        if (m_Doc.Kind == AssetKind::Material) {
            BuildMaterialInspector(grid);
        } else if (m_Doc.Kind == AssetKind::Animation) {
            BuildAnimationInspector(grid);
        } else if (m_Doc.Kind == AssetKind::AudioCue) {
            BuildAudioCueInspector(grid);
        }

        m_InspectorHost->addSlot().autoHeight()[ grid ];
    }

    void AssetInspectorApp::BuildMaterialInspector(Ref<SPropertyGrid> grid) {
        auto& mat = m_Doc.Material;

        // ── 1-Click PBR Presets (Basic Mode — Progressive Complexity) ────────
        grid->addCategory("1-Click PBR Presets");
        auto presetRow = HStack().spacing(6.0f);
        for (const char* preset : { "Matte Plastic", "Brushed Metal", "Polished Gold", "Glowing Visor", "Glass" }) {
            std::string pName(preset);
            presetRow->addSlot().autoWidth()[
                MakePillButton(pName, glm::vec4(0.20f, 0.22f, 0.28f, 1.0f), [this, pName]() {
                    m_Doc.ApplyMaterialPreset(pName);
                    RebuildInspectorPane();
                    RefreshJsonPreview();
                    RefreshHeaderAndStatus();
                    ShowToast("Applied preset: " + pName, 1);
                })
            ];
        }
        grid->addProperty("Preset", presetRow);

        // ── Core PBR Surface Properties ──────────────────────────────────────
        grid->addCategory("Surface PBR");

        auto albedoBlock = SNew(SColorBlock).color(mat.AlbedoColor).size(64.0f, 22.0f).cornerRadius(4.0f).widget;
        auto albedoHexLabel = Label(rgbToHex(mat.AlbedoColor, true)).color({ 0.72f, 0.76f, 0.84f, 1.0f }).widget;
        auto albedoSwatchRow = HStack().spacing(8.0f).vCenter()
            + hSlot().autoWidth().vCenter()[ albedoBlock ]
            + hSlot().autoWidth().vCenter()[ albedoHexLabel ];
        auto albedoPicker = CreateRef<SColorPicker>();
        albedoPicker->color(mat.AlbedoColor)
            .size(230.0f, 165.0f)
            .showAlpha(true)
            .showHex(true)
            .showPreview(true)
            .onColorChanged([this, albedoBlock, albedoHexLabel](const glm::vec4& c) {
                m_Doc.Material.AlbedoColor = c;
                if (albedoBlock) albedoBlock->color(c);
                if (albedoHexLabel) albedoHexLabel->text(rgbToHex(c, true));
                MarkDirty(true);
            });
        grid->addProperty("Albedo Swatch", albedoSwatchRow);
        grid->addProperty("Albedo Color", albedoPicker);

        auto addSliderProp = [&](const std::string& label, float& target, float minV, float maxV) {
            auto numField = CreateRef<SNumberField>();
            numField->value(target).min(minV).max(maxV);
            numField->widthOverride(76.0f);
            auto slider = CreateRef<SSlider>();
            slider->minValue(minV).maxValue(maxV).value(target);

            slider->onValueChanged([this, &target, numField](float v) {
                target = v;
                if (numField) numField->previewValue(v);
                MarkDirty(true);
            });
            numField->onValueCommitted([this, &target, slider](float v) {
                target = v;
                if (slider) slider->value(v);
                MarkDirty(true);
            });

            auto row = HStack().spacing(8.0f).vCenter()
                + hSlot().fill(1.0f).vCenter()[ slider ]
                + hSlot().autoWidth().vCenter()[ numField ];
            grid->addProperty(label, row);
        };

        addSliderProp("Roughness", mat.Roughness, 0.0f, 1.0f);
        addSliderProp("Metallic", mat.Metallic, 0.0f, 1.0f);
        addSliderProp("Opacity", mat.Opacity, 0.0f, 1.0f);

        auto blendCombo = CreateRef<SComboBox>();
        blendCombo->items(std::vector<std::string>{ "Opaque", "Masked", "Translucent", "Additive" })
            .selectIndex(mat.BlendMode)
            .onChanged([this](int idx) {
                m_Doc.Material.BlendMode = idx;
                MarkDirty(true);
            });
        grid->addProperty("Blend Mode", blendCombo);

        auto twoSidedCheck = CreateRef<SCheckbox>();
        twoSidedCheck->label("Render Both Faces")
            .isChecked(mat.TwoSided)
            .onCheckStateChanged([this](bool v) {
                m_Doc.Material.TwoSided = v;
                MarkDirty(true);
            });
        grid->addProperty("Two Sided", twoSidedCheck);

        // ── Emissive Section ─────────────────────────────────────────────────
        grid->addCategory("Emissive Glow");
        addSliderProp("Emissive Intensity", mat.EmissiveIntensity, 0.0f, 20.0f);

        auto emissiveBlock = SNew(SColorBlock).color(mat.EmissiveColor).size(64.0f, 22.0f).cornerRadius(4.0f).widget;
        auto emissiveHexLabel = Label(rgbToHex(mat.EmissiveColor, false)).color({ 0.72f, 0.76f, 0.84f, 1.0f }).widget;
        auto emissiveSwatchRow = HStack().spacing(8.0f).vCenter()
            + hSlot().autoWidth().vCenter()[ emissiveBlock ]
            + hSlot().autoWidth().vCenter()[ emissiveHexLabel ];
        auto emissivePicker = CreateRef<SColorPicker>();
        emissivePicker->color(mat.EmissiveColor)
            .size(230.0f, 145.0f)
            .showAlpha(false)
            .showHex(true)
            .showPreview(true)
            .onColorChanged([this, emissiveBlock, emissiveHexLabel](const glm::vec4& c) {
                m_Doc.Material.EmissiveColor = c;
                if (emissiveBlock) emissiveBlock->color(c);
                if (emissiveHexLabel) emissiveHexLabel->text(rgbToHex(c, false));
                MarkDirty(true);
            });
        grid->addProperty("Emissive Swatch", emissiveSwatchRow);
        grid->addProperty("Emissive Color", emissivePicker);

        // ── Expert Settings (Progressive Complexity — Hidden in Basic Mode) ──
        if (m_ShowExpertSettings) {
            grid->addCategory("Advanced Rendering & Textures (Expert)");

            auto shadingCombo = CreateRef<SComboBox>();
            shadingCombo->items(std::vector<std::string>{ "Default Lit", "Unlit", "Subsurface", "Clear Coat", "Two-Sided Foliage" })
                .selectIndex(mat.ShadingModel)
                .onChanged([this](int idx) {
                    m_Doc.Material.ShadingModel = idx;
                    MarkDirty(true);
                });
            grid->addProperty("Shading Model", shadingCombo);
            addSliderProp("Mask Clip Value", mat.OpacityMaskClipValue, 0.0f, 1.0f);

            auto addTexSlot = [&](const std::string& label, std::string& target) {
                auto ed = SNew(SEditableText)
                    .text(target)
                    .placeholder("None")
                    .onTextCommitted([this, &target](const std::string& s) {
                        target = s;
                        MarkDirty(true);
                    })
                    .widget;
                grid->addProperty(label, ed);
            };

            addTexSlot("Albedo Map", mat.AlbedoMap);
            addTexSlot("Normal Map", mat.NormalMap);

            // ── Texture Thumbnail Previews (SAsyncImage) ─────────────────────
            auto makeTexPreview = [](const std::string& caption, const std::string& path) -> Ref<SWidget> {
                auto card = VStack().spacing(4.0f);
                auto thumb = CreateRef<SAsyncImage>();
                thumb->size(88.0f, 88.0f)
                    .fit()
                    .cornerRadius(6.0f)
                    .placeholderColor({ 0.16f, 0.17f, 0.21f, 1.0f });
                std::error_code ec;
                if (!path.empty() && std::filesystem::exists(path, ec)) {
                    thumb->url(path);
                }
                std::string shortName = path.empty() ? "(None)" : std::filesystem::path(path).filename().string();
                if (shortName.size() > 18) shortName = shortName.substr(0, 15) + "...";
                card->addSlot().autoHeight()[ thumb ];
                card->addSlot().autoHeight()[ Label(caption).bold().color({ 0.78f, 0.82f, 0.90f, 1.0f }) ];
                card->addSlot().autoHeight()[ Label(shortName).color({ 0.55f, 0.58f, 0.66f, 1.0f }) ];
                return card;
            };

            auto thumbRow = HStack().spacing(14.0f)
                + hSlot().autoWidth()[ makeTexPreview("Albedo", mat.AlbedoMap) ]
                + hSlot().autoWidth()[ makeTexPreview("Normal", mat.NormalMap) ];
            grid->addProperty("Previews", thumbRow);

            addTexSlot("Roughness Map", mat.RoughnessMap);
            addTexSlot("Metallic Map", mat.MetallicMap);
            addTexSlot("AO Map", mat.AOMap);
            addTexSlot("Emissive Map", mat.EmissiveMap);
            addTexSlot("Shader Path", mat.ShaderPath);
        }
    }

    void AssetInspectorApp::BuildAnimationInspector(Ref<SPropertyGrid> grid) {
        auto& anim = m_Doc.Anim;

        // ── Clip Summary & DerivedDataCache ──────────────────────────────────
        grid->addCategory("Animation Clip Summary");

        auto nameEdit = SNew(SEditableText)
            .text(anim.Name)
            .onTextCommitted([this](const std::string& s) {
                m_Doc.Anim.Name = s;
                MarkDirty(true);
            })
            .widget;
        grid->addProperty("Clip Name", nameEdit);
        grid->addProperty("Duration", Label(FormatFloat(anim.DurationSeconds, 3) + " s  (" + FormatFloat(anim.TotalFrames, 1) + " frames @ " + FormatFloat(anim.FPS, 1) + " FPS)").color({ 0.85f, 0.90f, 1.0f, 1.0f }));
        grid->addProperty("Channels / Keys", Label(std::to_string(anim.ChannelCount) + " bones  |  Pos: " + std::to_string(anim.TotalPosKeys) + "  Rot: " + std::to_string(anim.TotalRotKeys) + "  Scale: " + std::to_string(anim.TotalScaleKeys)).color({ 0.72f, 0.86f, 0.76f, 1.0f }));
        grid->addProperty("File Size", Label(FormatBytes(anim.FileSizeBytes) + (anim.Compressed ? "  (Compressed)" : "  (Uncompressed)")).color({ 0.75f, 0.78f, 0.85f, 1.0f }));

        auto rootMotionCheck = CreateRef<SCheckbox>();
        rootMotionCheck->label("Extract Root Motion (XZ)")
            .isChecked(anim.RootMotion)
            .onCheckStateChanged([this](bool v) {
                m_Doc.Anim.RootMotion = v;
                MarkDirty(true);
            });
        grid->addProperty("Root Motion", rootMotionCheck);

        // DerivedDataCache binary status + 1-click Cook!
        auto ddcBadge = SNew(SBadge)
            .text(anim.IsCookedInDDC ? "DDC COOKED (ENGANIM1)" : "NOT COOKED")
            .widget;
        if (anim.IsCookedInDDC) ddcBadge->colorGreen();
        else ddcBadge->colorOrange();

        auto cookBtn = MakePillButton("Cook to DDC", glm::vec4(0.18f, 0.48f, 0.78f, 1.0f), [this]() {
            std::string status;
            bool ok = m_Doc.CookAnimToDDC(status);
            RebuildInspectorPane();
            ShowToast(status, ok ? 1 : 3);
        });

        auto ddcRow = HStack().spacing(8.0f).vCenter()
            + hSlot().autoWidth().vCenter()[ ddcBadge ]
            + hSlot().autoWidth().vCenter()[ cookBtn ];
        grid->addProperty("Binary Cache", ddcRow);

        // ── Interactive AnimNotifies Timeline Editor ─────────────────────────
        grid->addCategory("Anim Notifies (" + std::to_string(anim.Notifies.size()) + ")");

        auto quickAddRow = HStack().spacing(6.0f)
            + hSlot().autoWidth()[
                MakePillButton("+ Footstep_L", glm::vec4(0.22f, 0.38f, 0.52f, 1.0f), [this]() {
                    m_Doc.Anim.Notifies.push_back({ "Footstep_L", m_Doc.Anim.DurationSeconds * 0.25f, "" });
                    MarkDirty(true);
                    RebuildInspectorPane();
                })
            ]
            + hSlot().autoWidth()[
                MakePillButton("+ MeleeSwingStart", glm::vec4(0.55f, 0.26f, 0.24f, 1.0f), [this]() {
                    m_Doc.Anim.Notifies.push_back({ "MeleeSwingStart", m_Doc.Anim.DurationSeconds * 0.30f, "LightAttack" });
                    MarkDirty(true);
                    RebuildInspectorPane();
                })
            ]
            + hSlot().autoWidth()[
                MakePillButton("+ Custom Notify", glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [this]() {
                    m_Doc.Anim.Notifies.push_back({ "CustomNotify", 0.0f, "" });
                    MarkDirty(true);
                    RebuildInspectorPane();
                })
            ];
        grid->addProperty("Quick Add", quickAddRow);

        for (size_t i = 0; i < anim.Notifies.size(); ++i) {
            auto& ev = anim.Notifies[i];
            auto nameBox = SNew(SEditableText)
                .text(ev.Name)
                .placeholder("Notify Name")
                .onTextCommitted([this, i](const std::string& v) {
                    if (i < m_Doc.Anim.Notifies.size()) {
                        m_Doc.Anim.Notifies[i].Name = v;
                        MarkDirty(true);
                    }
                })
                .widget;

            auto timeField = CreateRef<SNumberField>();
            timeField->value(ev.TimeStamp)
                .min(0.0f)
                .max(std::max(0.1f, anim.DurationSeconds))
                .onValueCommitted([this, i](float v) {
                    if (i < m_Doc.Anim.Notifies.size()) {
                        m_Doc.Anim.Notifies[i].TimeStamp = v;
                        MarkDirty(true);
                    }
                });
            timeField->widthOverride(76.0f);

            auto payloadBox = SNew(SEditableText)
                .text(ev.Payload)
                .placeholder("Payload")
                .onTextCommitted([this, i](const std::string& v) {
                    if (i < m_Doc.Anim.Notifies.size()) {
                        m_Doc.Anim.Notifies[i].Payload = v;
                        MarkDirty(true);
                    }
                })
                .widget;

            auto delBtn = MakePillButton("X", glm::vec4(0.62f, 0.20f, 0.22f, 1.0f), [this, i]() {
                if (i < m_Doc.Anim.Notifies.size()) {
                    m_Doc.Anim.Notifies.erase(m_Doc.Anim.Notifies.begin() + static_cast<ptrdiff_t>(i));
                    MarkDirty(true);
                    RebuildInspectorPane();
                }
            });

            auto notifyRow = HStack().spacing(6.0f).vCenter()
                + hSlot().fill(0.42f)[ nameBox ]
                + hSlot().autoWidth()[ timeField ]
                + hSlot().fill(0.38f)[ payloadBox ]
                + hSlot().autoWidth()[ delBtn ];

            grid->addProperty("Notify #" + std::to_string(i + 1), notifyRow);
        }

        // ── Expert: Source Mesh & Bone Channels Preview ──────────────────────
        if (m_ShowExpertSettings) {
            grid->addCategory("Skeleton Tracks & Metadata (Expert)");
            grid->addProperty("Source Mesh", Label(anim.SourceMeshPath.empty() ? "(None)" : anim.SourceMeshPath).color({ 0.7f, 0.74f, 0.82f, 1.0f }));

            std::string previewBones;
            const size_t maxShown = std::min<size_t>(anim.BoneNames.size(), 16);
            for (size_t b = 0; b < maxShown; ++b) {
                if (b > 0) previewBones += ", ";
                previewBones += anim.BoneNames[b];
            }
            if (anim.BoneNames.size() > maxShown) {
                previewBones += " ... (+" + std::to_string(anim.BoneNames.size() - maxShown) + " more)";
            }
            grid->addProperty("Sample Bones", Label(previewBones.empty() ? "(No tracks)" : previewBones).color({ 0.65f, 0.78f, 0.90f, 1.0f }));
        }
    }

    void AssetInspectorApp::BuildAudioCueInspector(Ref<SPropertyGrid> grid) {
        auto& cue = m_Doc.AudioCue;

        grid->addCategory("Audio Cue Settings");

        auto playBtn = MakePillButton("Play Cue", glm::vec4(0.16f, 0.56f, 0.34f, 1.0f), [this]() {
            PlayCurrentAudioCue(-1);
        });
        auto stopBtn = MakePillButton("Stop", glm::vec4(0.55f, 0.24f, 0.24f, 1.0f), [this]() {
            StopAudioCuePreview();
            ShowToast("Stopped audio preview", 0);
        });
        auto previewRow = HStack().spacing(8.0f).vCenter()
            + hSlot().autoWidth()[ playBtn ]
            + hSlot().autoWidth()[ stopBtn ]
            + hSlot().autoWidth().vCenter()[ Label("Live AudioCuePlayer::PlayCue2D preview").color({ 0.55f, 0.58f, 0.66f, 1.0f }) ];
        grid->addProperty("Preview", previewRow);

        auto nameBox = SNew(SEditableText)
            .text(cue.Name)
            .onTextCommitted([this](const std::string& v) {
                m_Doc.AudioCue.Name = v;
                MarkDirty(true);
            })
            .widget;
        grid->addProperty("Cue Name", nameBox);

        auto catBox = SNew(SEditableText)
            .text(cue.Category)
            .onTextCommitted([this](const std::string& v) {
                m_Doc.AudioCue.Category = v;
                MarkDirty(true);
            })
            .widget;
        grid->addProperty("Category", catBox);

        int busIdx = 1;
        switch (cue.Bus) {
            case Engivix::AudioBus::Master: busIdx = 0; break;
            case Engivix::AudioBus::SFX:    busIdx = 1; break;
            case Engivix::AudioBus::Music:  busIdx = 2; break;
            case Engivix::AudioBus::UI:     busIdx = 3; break;
            default: busIdx = 1; break;
        }
        auto busCombo = CreateRef<SComboBox>();
        busCombo->items(std::vector<std::string>{ "Master", "SFX", "Music", "UI" })
            .selectIndex(busIdx)
            .onChanged([this](int idx) {
                static constexpr Engivix::AudioBus kBuses[] = {
                    Engivix::AudioBus::Master,
                    Engivix::AudioBus::SFX,
                    Engivix::AudioBus::Music,
                    Engivix::AudioBus::UI
                };
                if (idx >= 0 && idx < 4) {
                    m_Doc.AudioCue.Bus = kBuses[idx];
                    MarkDirty(true);
                }
            });
        grid->addProperty("Audio Bus", busCombo);

        auto addSliderProp = [&](const std::string& label, float& target, float minV, float maxV) {
            auto numField = CreateRef<SNumberField>();
            numField->value(target).min(minV).max(maxV);
            numField->widthOverride(76.0f);
            auto slider = CreateRef<SSlider>();
            slider->minValue(minV).maxValue(maxV).value(target);
            slider->onValueChanged([this, &target, numField](float v) {
                target = v;
                if (numField) numField->previewValue(v);
                MarkDirty(true);
            });
            numField->onValueCommitted([this, &target, slider](float v) {
                target = v;
                if (slider) slider->value(v);
                MarkDirty(true);
            });
            auto row = HStack().spacing(8.0f).vCenter()
                + hSlot().fill(1.0f).vCenter()[ slider ]
                + hSlot().autoWidth().vCenter()[ numField ];
            grid->addProperty(label, row);
        };

        addSliderProp("Volume Min", cue.VolumeMin, 0.0f, 2.0f);
        addSliderProp("Volume Max", cue.VolumeMax, 0.0f, 2.0f);
        addSliderProp("Pitch Min", cue.PitchMin, 0.25f, 2.5f);
        addSliderProp("Pitch Max", cue.PitchMax, 0.25f, 2.5f);
        addSliderProp("Cooldown (s)", cue.CooldownSeconds, 0.0f, 5.0f);

        auto voicesField = CreateRef<SNumberField>();
        voicesField->type(SNumberField::EType::Integer)
            .value(static_cast<float>(cue.MaxConcurrentVoices))
            .min(1.0f)
            .max(64.0f)
            .onValueCommitted([this](float v) {
                m_Doc.AudioCue.MaxConcurrentVoices = std::max(1, static_cast<int>(std::round(v)));
                MarkDirty(true);
            });
        grid->addProperty("Max Voices", voicesField);

        auto avoidRepeat = CreateRef<SCheckbox>();
        avoidRepeat->label("Avoid Repeating Last Variant")
            .isChecked(cue.AvoidLastIndex)
            .onCheckStateChanged([this](bool v) {
                m_Doc.AudioCue.AvoidLastIndex = v;
                MarkDirty(true);
            });
        grid->addProperty("Anti-Repeat", avoidRepeat);

        // ── Sound Variants ───────────────────────────────────────────────────
        grid->addCategory("Sound Variants (" + std::to_string(cue.Variants.size()) + ")");

        auto addVariantBtn = MakePillButton("+ Add Sound Variant", glm::vec4(0.18f, 0.50f, 0.36f, 1.0f), [this]() {
            m_Doc.AudioCue.Variants.push_back({ "Content/Audio/sfx_variant.wav", 1.0f, 1.0f, 1.0f });
            MarkDirty(true);
            RebuildInspectorPane();
        });
        grid->addProperty("Actions", addVariantBtn);

        for (size_t i = 0; i < cue.Variants.size(); ++i) {
            auto& var = cue.Variants[i];
            auto pathBox = SNew(SEditableText)
                .text(var.SoundPath)
                .placeholder("Content/Audio/sound.wav")
                .onTextCommitted([this, i](const std::string& s) {
                    if (i < m_Doc.AudioCue.Variants.size()) {
                        m_Doc.AudioCue.Variants[i].SoundPath = s;
                        MarkDirty(true);
                    }
                })
                .widget;

            auto weightField = CreateRef<SNumberField>();
            weightField->value(var.Weight)
                .min(0.01f)
                .max(100.0f)
                .onValueCommitted([this, i](float v) {
                    if (i < m_Doc.AudioCue.Variants.size()) {
                        m_Doc.AudioCue.Variants[i].Weight = v;
                        MarkDirty(true);
                    }
                });
            weightField->widthOverride(64.0f);

            auto playVarBtn = MakePillButton("Play", glm::vec4(0.18f, 0.48f, 0.36f, 1.0f), [this, i]() {
                PlayCurrentAudioCue(static_cast<int>(i));
            });

            auto delBtn = MakePillButton("X", glm::vec4(0.62f, 0.20f, 0.22f, 1.0f), [this, i]() {
                if (i < m_Doc.AudioCue.Variants.size()) {
                    m_Doc.AudioCue.Variants.erase(m_Doc.AudioCue.Variants.begin() + static_cast<ptrdiff_t>(i));
                    MarkDirty(true);
                    RebuildInspectorPane();
                }
            });

            auto row = HStack().spacing(6.0f).vCenter()
                + hSlot().fill(1.0f)[ pathBox ]
                + hSlot().autoWidth()[ weightField ]
                + hSlot().autoWidth()[ playVarBtn ]
                + hSlot().autoWidth()[ delBtn ];
            grid->addProperty("Variant #" + std::to_string(i + 1), row);
        }

        // ── Expert 3D Spatialization ─────────────────────────────────────────
        if (m_ShowExpertSettings) {
            grid->addCategory("3D Spatial Attenuation (Expert)");

            auto is3dCheck = CreateRef<SCheckbox>();
            is3dCheck->label("Enable 3D Spatialization")
                .isChecked(cue.Is3D)
                .onCheckStateChanged([this](bool v) {
                    m_Doc.AudioCue.Is3D = v;
                    MarkDirty(true);
                });
            grid->addProperty("Is 3D", is3dCheck);

            addSliderProp("Min Distance", cue.MinDistance, 0.1f, 50.0f);
            addSliderProp("Max Distance", cue.MaxDistance, 1.0f, 200.0f);
        }
    }

} // namespace Engivix::Tools
