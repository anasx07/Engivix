#include "FTabManager.h"
#include "SDockingTabWell.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Widgets/Window/SWindow.h"
#include "SFloatingDockPanel.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include <algorithm>

namespace Engivix::UI {

    Ref<FTabManager> FTabManager::Get() {
        static Ref<FTabManager> s_Instance = CreateRef<FTabManager>();
        return s_Instance;
    }

    void FTabManager::RegisterTabSpawner(
        const std::string& TabId, 
        FOnSpawnTab Spawner, 
        const std::string& DisplayName, 
        const std::string& IconName,
        bool CanClose
    ) {
        FTabSpawnerEntry entry;
        entry.TabId = TabId;
        entry.Spawner = Spawner;
        entry.DisplayName = DisplayName.empty() ? TabId : DisplayName;
        entry.IconName = IconName;
        entry.CanClose = CanClose;

        m_Spawners[TabId] = entry;
        UILogger::info("[FTabManager] Registered tab spawner: '{}' ('{}')", TabId, entry.DisplayName);
    }

    void FTabManager::UnregisterTabSpawner(const std::string& TabId) {
        m_Spawners.erase(TabId);
        UILogger::info("[FTabManager] Unregistered tab spawner: '{}'", TabId);
    }

    bool FTabManager::HasTabSpawner(const std::string& TabId) const {
        return m_Spawners.find(TabId) != m_Spawners.end();
    }

    const FTabSpawnerEntry* FTabManager::FindTabSpawner(const std::string& TabId) const {
        auto it = m_Spawners.find(TabId);
        if (it != m_Spawners.end()) {
            return &it->second;
        }
        return nullptr;
    }

    std::vector<FTabSpawnerEntry> FTabManager::GetAllRegisteredSpawners() const {
        std::vector<FTabSpawnerEntry> result;
        result.reserve(m_Spawners.size());
        for (const auto& [id, entry] : m_Spawners) {
            result.push_back(entry);
        }
        return result;
    }

    void FTabManager::SetMainDockSpace(Ref<SDockSpace> DockSpace) {
        m_MainDockSpace = DockSpace;
    }

    Ref<SDockSpace> FTabManager::GetMainDockSpace() const {
        return m_MainDockSpace.lock();
    }

    Ref<SDockTab> FTabManager::FindExistingLiveTab(const std::string& TabId) const {
        // 1. Check main dock space
        if (auto dockSpace = m_MainDockSpace.lock()) {
            if (auto root = dockSpace->getRootNode()) {
                if (auto tab = root->findTabById(TabId)) {
                    return tab;
                }
            }
        }

        // 2. Check all floating windows
        if (UIApplication::isSet()) {
            const auto& windows = UIApplication::get().getWindows();
            for (const auto& w : windows) {
                if (!w) continue;
                if (auto win = dynamic_pointer_cast<SWindow>(w)) {
                    auto content = win->getContent();
                    if (auto floatPanel = dynamic_pointer_cast<SFloatingDockPanel>(content)) {
                        if (auto dockNode = floatPanel->getDockNode()) {
                            if (auto tab = dockNode->findTabById(TabId)) {
                                return tab;
                            }
                        }
                    }
                } else if (auto floatPanel = dynamic_pointer_cast<SFloatingDockPanel>(w)) {
                    if (auto dockNode = floatPanel->getDockNode()) {
                        if (auto tab = dockNode->findTabById(TabId)) {
                            return tab;
                        }
                    }
                }
            }
        }

        return nullptr;
    }

    Ref<SDockNode> FTabManager::FindNodeContainingTab(const std::string& TabId) const {
        if (auto dockSpace = m_MainDockSpace.lock()) {
            return FindNodeContainingTabRecursive(dockSpace->getRootNode(), TabId);
        }
        return nullptr;
    }

    Ref<SDockNode> FTabManager::FindNodeContainingTabRecursive(Ref<SDockNode> Node, const std::string& TabId) const {
        if (!Node) return nullptr;

        if (Node->isLeaf()) {
            for (const auto& t : Node->getTabs()) {
                if (t && t->getTabId() == TabId) {
                    return Node;
                }
            }
            return nullptr;
        }

        if (auto foundA = FindNodeContainingTabRecursive(Node->getChildA(), TabId)) {
            return foundA;
        }
        if (auto foundB = FindNodeContainingTabRecursive(Node->getChildB(), TabId)) {
            return foundB;
        }

        return nullptr;
    }

    Ref<SDockNode> FTabManager::GetPrimaryDockNode() const {
        if (auto dockSpace = m_MainDockSpace.lock()) {
            return GetPrimaryLeafNodeRecursive(dockSpace->getRootNode());
        }
        return nullptr;
    }

    Ref<SDockNode> FTabManager::GetPrimaryLeafNodeRecursive(Ref<SDockNode> Node) const {
        if (!Node) return nullptr;
        if (Node->isLeaf()) return Node;

        if (auto leafA = GetPrimaryLeafNodeRecursive(Node->getChildA())) {
            return leafA;
        }
        if (auto leafB = GetPrimaryLeafNodeRecursive(Node->getChildB())) {
            return leafB;
        }

        return nullptr;
    }

    Ref<SDockTab> FTabManager::SpawnTab(const std::string& TabId, const nlohmann::json& payload) {
        auto it = m_Spawners.find(TabId);
        if (it == m_Spawners.end()) {
            UILogger::warn("[FTabManager] Cannot spawn tab '{}': No spawner registered", TabId);
            return nullptr;
        }

        FSpawnTabArgs args;
        args.TabId = TabId;
        args.Payload = payload;

        auto newTab = it->second.Spawner(args);
        if (!newTab) {
            UILogger::error("[FTabManager] Spawner for '{}' returned null tab", TabId);
            return nullptr;
        }

        return newTab;
    }

    Ref<SDockTab> FTabManager::TryInvokeTab(const std::string& TabId) {
        // 1. Bring existing live tab to foreground if open
        if (auto existingTab = FindExistingLiveTab(TabId)) {
            if (auto node = FindNodeContainingTab(TabId)) {
                node->setActiveTab(existingTab);
            }
            UILogger::info("[FTabManager] Activated existing live tab: '{}'", TabId);
            return existingTab;
        }

        // 2. Spawn from registered spawner
        auto newTab = SpawnTab(TabId);
        if (!newTab) {
            return nullptr;
        }

        // Find leaf node to dock into
        auto targetNode = GetPrimaryDockNode();
        if (targetNode) {
            targetNode->addTab(newTab, true);
            UILogger::info("[FTabManager] Spawned and docked tab '{}' into primary dock node", TabId);
        } else {
            UILogger::warn("[FTabManager] Spawned tab '{}' but no primary dock node found", TabId);
        }

        return newTab;
    }

    bool FTabManager::CloseTab(const std::string& TabId) {
        auto tab = FindExistingLiveTab(TabId);
        if (!tab) return false;

        if (auto node = FindNodeContainingTab(TabId)) {
            node->removeTab(tab);
            UILogger::info("[FTabManager] Closed tab: '{}'", TabId);
            return true;
        }

        return false;
    }

    void FTabManager::RestoreLayout(std::shared_ptr<FLayout> Layout, Ref<SDockSpace> TargetDockSpace) {
        if (!Layout) {
            UILogger::error("[FTabManager] RestoreLayout: Layout is null");
            return;
        }

        auto dockSpace = TargetDockSpace ? TargetDockSpace : m_MainDockSpace.lock();
        if (!dockSpace) {
            UILogger::error("[FTabManager] RestoreLayout: No dock space specified or available");
            return;
        }

        auto primaryArea = Layout->GetPrimaryArea();
        if (!primaryArea) {
            UILogger::error("[FTabManager] RestoreLayout: Layout '{}' has no primary area", Layout->GetLayoutName());
            return;
        }

        UILogger::info("[FTabManager] Restoring layout: '{}'", Layout->GetLayoutName());

        auto rootNode = BuildNodeFromLayout(primaryArea);
        dockSpace->setRootNode(rootNode);
        dockSpace->invalidateLayout();

        UILogger::info("[FTabManager] Layout restored successfully");
    }

    Ref<SDockNode> FTabManager::BuildNodeFromLayout(std::shared_ptr<FLayoutNode> LayoutNode) {
        if (!LayoutNode) {
            return SNew(SDockNode);
        }

        if (LayoutNode->GetType() == ELayoutNodeType::Stack) {
            auto stack = std::dynamic_pointer_cast<FStack>(LayoutNode);
            auto node = SNew(SDockNode);

            for (const auto& spec : stack->GetTabs()) {
                if (spec.State == ETabState::OpenedTab) {
                    if (auto tab = SpawnTab(spec.TabId)) {
                        bool isFg = (spec.TabId == stack->GetForegroundTab());
                        node->addTab(tab, isFg);
                    } else {
                        UILogger::warn("[FTabManager] BuildNodeFromLayout: Tab spawner '{}' not found", spec.TabId);
                    }
                }
            }

            return node;
        }

        // Splitter or Area
        auto splitter = std::dynamic_pointer_cast<FSplitter>(LayoutNode);
        const auto& children = splitter->GetChildren();

        if (children.empty()) {
            return SNew(SDockNode);
        }

        if (children.size() == 1) {
            return BuildNodeFromLayout(children[0]);
        }

        // Recursively build binary split tree from N children
        std::function<Ref<SDockNode>(size_t, size_t)> buildRange = [&](size_t start, size_t end) -> Ref<SDockNode> {
            if (start == end) {
                return BuildNodeFromLayout(children[start]);
            }

            if (start + 1 == end) {
                auto nodeA = BuildNodeFromLayout(children[start]);
                auto nodeB = BuildNodeFromLayout(children[end]);

                float wA = children[start]->GetSizeCoefficient();
                float wB = children[end]->GetSizeCoefficient();
                float total = wA + wB;
                float ratio = (total > 0.001f) ? (wA / total) : 0.5f;

                EDockSplit dir = (splitter->GetOrientation() == ESplitDirection::Horizontal) ? EDockSplit::Right : EDockSplit::Bottom;
                auto splitNode = SNew(SDockNode);
                splitNode->setupSplit(dir, ratio, nodeA, nodeB);
                return splitNode;
            }

            // More than 2 children: split child[start] vs rest
            auto nodeA = BuildNodeFromLayout(children[start]);
            auto nodeRest = buildRange(start + 1, end);

            float wA = children[start]->GetSizeCoefficient();
            float wRest = 0.0f;
            for (size_t i = start + 1; i <= end; ++i) {
                wRest += children[i]->GetSizeCoefficient();
            }

            float total = wA + wRest;
            float ratio = (total > 0.001f) ? (wA / total) : 0.5f;

            EDockSplit dir = (splitter->GetOrientation() == ESplitDirection::Horizontal) ? EDockSplit::Right : EDockSplit::Bottom;
            auto splitNode = SNew(SDockNode);
            splitNode->setupSplit(dir, ratio, nodeA, nodeRest);
            return splitNode;
        };

        return buildRange(0, children.size() - 1);
    }

} // namespace Engivix::UI
