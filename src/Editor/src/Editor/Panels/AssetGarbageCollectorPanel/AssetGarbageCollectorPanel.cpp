#include "AssetGarbageCollectorPanel.h"
#include "EditorApp.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Components.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Window/SModalDialog.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <unordered_set>

namespace Engivix {

    static std::shared_ptr<AssetGarbageCollectorPanel::State> s_PanelState;

    Ref<Engivix::UI::SWidget> AssetGarbageCollectorPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;
        state->Editor = editor;

        auto orphanList = SNew(SVerticalBox);
        if (state->OrphanAssets.empty()) {
            orphanList->addSlot(Text("No orphaned assets found.").color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)).fontSize(12)).padding(10).autoHeight();
        } else {
            for (const auto& path : state->OrphanAssets) {
                orphanList->addSlot(
                    SNew(SHorizontalBox)
                    + hSlot().fill()[ Text(path).fontSize(11).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(SButton).style(editor::EditorStyles::SecondaryButton())
                        .content(Text("Delete").fontSize(10))
                        .onClicked([state, path]() {
                            Ref<SModalDialog> modal;
                            SAssignNew(modal, SModalDialog).title("Confirm Delete").size(glm::vec2(440, 150));
                            auto buttons = Engivix::UI::HStack().Children(
                                Engivix::UI::Button("Cancel").onClicked([modal]() { modal->close(); }).grow(1.0f).p(5),
                                Engivix::UI::Button("Delete").onClicked([state, path, modal]() {
                                    AssetHandle h = AssetRegistry::GetHandleFromPath(path);
                                    if (h == 0) {
                                        AssetMetadata meta;
                                        if (AssetRegistry::GetAssetData(path, meta)) {
                                            h = meta.Handle;
                                        }
                                    }

                                    std::error_code ec;
                                    std::filesystem::remove(path, ec);
                                    std::filesystem::remove(path + ".meta", ec);

                                    if (h != 0) {
                                        AssetRegistry::UnregisterAsset(h);
                                        AssetManager::ClearDependencies(h);
                                    }

                                    RunScan(state);
                                    if (state->Editor) ShowInTab(state->Editor);
                                    modal->close();
                                }).grow(1.0f).p(5)
                            );
                            modal->setContent(Engivix::UI::VStack().Children(
                                Engivix::UI::Label("Are you sure you want to delete '" + path + "'? This action cannot be undone.").autoHeight().p(10),
                                Engivix::UI::Box().autoHeight().p(10).Children(buttons)
                            ).widget);
                            modal->show();
                        })
                    ]
                ).padding(4).autoHeight();
            }
        }

        auto brokenList = SNew(SVerticalBox);
        if (state->BrokenReferences.empty()) {
            brokenList->addSlot(Text("No broken references found.").color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f)).fontSize(12)).padding(10).autoHeight();
        } else {
            for (const auto& ref : state->BrokenReferences) {
                std::string msg = ref.first + " -> Missing dependency: " + ref.second;
                brokenList->addSlot(Text(msg).fontSize(11).color(glm::vec4(0.95f, 0.25f, 0.25f, 1.0f))).padding(4).autoHeight();
            }
        }

        auto topBar = SNew(SHorizontalBox)
            + hSlot().vCenter()[ Text("Asset Registry Garbage Collector").fontSize(16).bold().color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f)) ]
            + hSlot().fill()[ Engivix::UI::Spacer() ]
            + hSlot().vCenter().autoWidth().padding(0, 0, 8, 0)[
                SNew(SButton).style(editor::EditorStyles::SecondaryButton())
                .content(Text("Purge Cache Memory").fontSize(12))
                .onClicked([state]() {
                    AssetManager::CollectUnusedAssets();
                    RunScan(state);
                    if (state->Editor) ShowInTab(state->Editor);
                })
            ]
            + hSlot().vCenter().autoWidth()[
                SNew(SButton).style(editor::EditorStyles::SecondaryButton())
                .content(Text("Scan Project").fontSize(12))
                .onClicked([state]() {
                    RunScan(state);
                    if (state->Editor) ShowInTab(state->Editor);
                })
            ];

        auto splitter = SNew(SSplitter).orientation(ESplitDirection::Horizontal).style(editor::EditorStyles::SplitterStyle())
            + hSlot().fill()[
                SNew(SBorder).color(glm::vec4(0.15f, 0.15f, 0.15f, 1.0f)).padding(10)[
                    SNew(SVerticalBox)
                    + vSlot().autoHeight().padding(0, 0, 10, 0)[
                        SNew(SHorizontalBox)
                        + hSlot().fill()[ Text("Orphaned Assets (Unused)").fontSize(13).bold().color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) ]
                        + hSlot().autoWidth()[
                            SNew(SButton).style(editor::EditorStyles::SecondaryButton())
                            .content(Text("Delete All").fontSize(11))
                            .onClicked([state]() {
                                if (state->OrphanAssets.empty()) return;
                                size_t count = state->OrphanAssets.size();
                                Ref<SModalDialog> modal;
                                SAssignNew(modal, SModalDialog).title("Confirm Delete All").size(glm::vec2(440, 150));
                                auto buttons = Engivix::UI::HStack().Children(
                                    Engivix::UI::Button("Cancel").onClicked([modal]() { modal->close(); }).grow(1.0f).p(5),
                                    Engivix::UI::Button("Delete All").onClicked([state, modal]() {
                                        std::error_code ec;
                                        for (const auto& path : state->OrphanAssets) {
                                            AssetHandle h = AssetRegistry::GetHandleFromPath(path);
                                            if (h == 0) {
                                                AssetMetadata meta;
                                                if (AssetRegistry::GetAssetData(path, meta)) {
                                                    h = meta.Handle;
                                                }
                                            }

                                            std::filesystem::remove(path, ec);
                                            std::filesystem::remove(path + ".meta", ec);

                                            if (h != 0) {
                                                AssetRegistry::UnregisterAsset(h);
                                                AssetManager::ClearDependencies(h);
                                            }
                                        }
                                        RunScan(state);
                                        if (state->Editor) ShowInTab(state->Editor);
                                        modal->close();
                                    }).grow(1.0f).p(5)
                                );
                                modal->setContent(Engivix::UI::VStack().Children(
                                    Engivix::UI::Label("Are you sure you want to delete all " + std::to_string(count) + " orphaned assets? This action cannot be undone.").autoHeight().p(10),
                                    Engivix::UI::Box().autoHeight().p(10).Children(buttons)
                                ).widget);
                                modal->show();
                            })
                        ]
                    ]
                    + vSlot().fill()[ orphanList ]
                ]
            ]
            + hSlot().fill()[
                SNew(SBorder).color(glm::vec4(0.15f, 0.15f, 0.15f, 1.0f)).padding(10)[
                    SNew(SVerticalBox)
                    + vSlot().autoHeight().padding(0, 0, 10, 0)[ Text("Broken References").fontSize(13).bold().color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) ]
                    + vSlot().fill()[ brokenList ]
                ]
            ];

        auto mainLayout = SNew(SVerticalBox)
            + vSlot().autoHeight()[ SNew(SBorder).backgroundColor(glm::vec4(0.18f, 0.18f, 0.18f, 1.0f)).padding(10).content(topBar) ]
            + vSlot().fill()[ splitter ];

        return SNew(SBorder)
            .color(glm::vec4(0.12f, 0.12f, 0.12f, 1.0f))
            .content(mainLayout);
    }

    void AssetGarbageCollectorPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        if (!editor) return;

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "AssetGarbageCollector";
        if (auto existing = mainNode->findTabById(tabId)) {
            if (!s_PanelState) {
                s_PanelState = std::make_shared<State>();
                RunScan(s_PanelState);
            }
            existing->content(Build(s_PanelState, editor));
            mainNode->addTab(existing, true);
            return;
        }

        if (!s_PanelState) {
            s_PanelState = std::make_shared<State>();
            RunScan(s_PanelState);
        }

        auto content = Build(s_PanelState, editor);
        auto tab = SNew(SDockTab).tabId(tabId).title("Garbage Collector").content(content).widget;
        mainNode->addTab(tab);
    }

    void AssetGarbageCollectorPanel::RunScan(std::shared_ptr<State> state) {
        state->OrphanAssets.clear();
        state->BrokenReferences.clear();

        struct ProjectFileRecord {
            std::string canonicalPath;
            std::string content;
        };
        std::vector<ProjectFileRecord> projectFiles;

        auto isProjectFileToCheck = [](const std::filesystem::path& p) {
            std::string ext = p.extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            return ext == ".exlvl" || ext == ".scene" || ext == ".exbp" ||
                   ext == ".exmat" || ext == ".exui" || ext == ".exgui" || ext == ".exiui" || ext == ".igui" ||
                   ext == ".exbt"  || ext == ".exanim" || ext == ".exprefab" || ext == ".exasset" ||
                   ext == ".lua"   || ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cs" ||
                   ext == ".exproj";
        };

        std::vector<std::string> scanDirs;
        std::string projectDir;
        try {
            auto& app = (EditorApp&)Application::Get();
            std::string projPath = app.GetProjectManager().GetActiveProjectPath();
            if (!projPath.empty()) {
                projectDir = std::filesystem::path(projPath).parent_path().string();
            }
        } catch (...) {}

        if (!projectDir.empty() && std::filesystem::exists(projectDir)) {
            scanDirs.push_back(projectDir);
        }
        if (std::filesystem::exists("Content")) {
            scanDirs.push_back("Content");
        }
        if (std::filesystem::exists("Assets")) {
            scanDirs.push_back("Assets");
        }

        std::unordered_set<std::string> visitedFiles;
        for (const auto& dirPath : scanDirs) {
            std::error_code ec;
            if (!std::filesystem::exists(dirPath, ec)) continue;

            for (const auto& entry : std::filesystem::recursive_directory_iterator(dirPath, std::filesystem::directory_options::skip_permission_denied, ec)) {
                if (ec) break;
                if (!entry.is_regular_file()) continue;

                const auto& p = entry.path();
                if (isProjectFileToCheck(p)) {
                    std::string cPath = AssetRegistry::CanonicalizePath(p.string());
                    if (visitedFiles.insert(cPath).second) {
                        std::ifstream file(p, std::ios::in | std::ios::binary);
                        if (file.is_open()) {
                            std::string content((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
                            projectFiles.push_back({cPath, std::move(content)});
                        }
                    }
                }
            }
        }

        // Collect asset handles referenced by the active in-memory scene if present
        std::unordered_set<AssetHandle> activeSceneHandles;
        try {
            if (auto scene = Application::Get().GetSceneManager().GetActiveScene()) {
                auto& reg = scene->GetRegistry();
                auto viewSprite = reg.view<SpriteRendererComponent>();
                for (auto e : viewSprite) {
                    const auto& c = viewSprite.get<SpriteRendererComponent>(e);
                    if (c.Texture != 0) activeSceneHandles.insert(c.Texture);
                }
                auto viewMesh = reg.view<MeshRendererComponent>();
                for (auto e : viewMesh) {
                    const auto& c = viewMesh.get<MeshRendererComponent>(e);
                    if (c.MeshData != 0) activeSceneHandles.insert(c.MeshData);
                    if (c.Material != 0) activeSceneHandles.insert(c.Material);
                    for (auto lod : c.LODMeshes) {
                        if (lod != 0) activeSceneHandles.insert(lod);
                    }
                }
                auto viewBP = reg.view<BlueprintComponent>();
                for (auto e : viewBP) {
                    const auto& c = viewBP.get<BlueprintComponent>(e);
                    if (c.BlueprintAsset != 0) activeSceneHandles.insert(c.BlueprintAsset);
                }
            }
        } catch (...) {}

        auto assets = AssetRegistry::GetRegistryMap();
        for (const auto& [handle, metadata] : assets) {
            std::string canonicalAssetPath = AssetRegistry::CanonicalizePath(metadata.FilePath);
            std::string ext = std::filesystem::path(metadata.FilePath).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

            // Never consider engine content / internal engine assets as orphans
            if (canonicalAssetPath.find("enginecontent") != std::string::npos) {
                continue;
            }

            // Entry point files, scripts, and source code are never orphans
            if (ext == ".exlvl" || ext == ".scene" || ext == ".lua" ||
                ext == ".cpp" || ext == ".h" || ext == ".hpp" || ext == ".cs" ||
                ext == ".exsh" || ext == ".glsl" || ext == ".hlsl" || ext == ".exproj") {
                continue;
            }

            // 1. Check for Orphans
            bool isReferenced = false;

            // Check runtime dependents
            const auto& dependents = AssetManager::GetDependents(handle);
            if (!dependents.empty()) {
                isReferenced = true;
            }

            // Check active scene handles
            if (!isReferenced && activeSceneHandles.find(handle) != activeSceneHandles.end()) {
                isReferenced = true;
            }

            // Check references across project files
            if (!isReferenced) {
                std::string handleStr = std::to_string((uint64_t)handle);
                std::string filename = std::filesystem::path(metadata.FilePath).filename().string();

                for (const auto& pf : projectFiles) {
                    // Do not check the asset against itself
                    if (pf.canonicalPath == canonicalAssetPath) {
                        continue;
                    }

                    if ((handle != 0 && pf.content.find(handleStr) != std::string::npos) ||
                        (!filename.empty() && pf.content.find(filename) != std::string::npos)) {
                        isReferenced = true;
                        break;
                    }
                }
            }

            if (!isReferenced) {
                state->OrphanAssets.push_back(metadata.FilePath);
            }

            // 2. Check for Broken References
            auto dependencies = AssetManager::GetDependencies(handle);
            for (auto dep : dependencies) {
                std::string depPath = AssetManager::GetPath(dep);
                std::error_code ec;
                if (!depPath.empty() && !std::filesystem::exists(depPath, ec)) {
                    state->BrokenReferences.push_back({metadata.FilePath, depPath});
                }
            }
        }

        // Sort results alphabetically
        std::sort(state->OrphanAssets.begin(), state->OrphanAssets.end());
        std::sort(state->BrokenReferences.begin(), state->BrokenReferences.end());
    }

}
