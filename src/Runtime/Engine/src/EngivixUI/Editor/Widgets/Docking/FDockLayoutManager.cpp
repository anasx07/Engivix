#include "FDockLayoutManager.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "FDockLayoutConfig.h"
#include <algorithm>

namespace Engivix::UI {

    FDockLayoutManager::FDockLayoutManager() {
        m_RootNode = std::make_unique<FDockNodeState>();
        m_RootNode->NodeId = m_NextNodeId++;
    }

    void FDockLayoutManager::NotifyLayoutChanged(FDockNodeState* Node) {
        if (m_OnLayoutChanged && Node) {
            m_OnLayoutChanged(Node);
        }
    }

    void FDockLayoutManager::AddTab(Ref<SDockTab> Tab, FDockNodeState* TargetNode, bool SetActive) {
        if (!Tab) return;
        if (!TargetNode) TargetNode = m_RootNode.get();

        if (!TargetNode->IsLeaf()) {
            UILogger::warn("[FDockLayoutManager::AddTab] Cannot add tab to non-leaf node.");
            return;
        }

        auto it = std::find(TargetNode->Tabs.begin(), TargetNode->Tabs.end(), Tab);
        if (it != TargetNode->Tabs.end()) return;

        TargetNode->Tabs.push_back(Tab);
        
        if (SetActive || TargetNode->Tabs.size() == 1) {
            TargetNode->ActiveTab = Tab;
        }
        
        NotifyLayoutChanged(TargetNode);
    }

    FDockNodeState* FDockLayoutManager::FindNodeContainingTab(FDockNodeState* Node, const Ref<SDockTab>& Tab) {
        if (!Node || !Tab) return nullptr;
        if (Node->IsLeaf()) {
            if (std::find(Node->Tabs.begin(), Node->Tabs.end(), Tab) != Node->Tabs.end()) {
                return Node;
            }
            return nullptr;
        }
        if (auto found = FindNodeContainingTab(Node->ChildA.get(), Tab)) return found;
        if (auto found = FindNodeContainingTab(Node->ChildB.get(), Tab)) return found;
        return nullptr;
    }

    void FDockLayoutManager::RemoveTab(Ref<SDockTab> Tab) {
        if (!Tab || Tab->isPinned()) return;

        FDockNodeState* Node = FindNodeContainingTab(m_RootNode.get(), Tab);
        if (!Node) return;

        auto it = std::find(Node->Tabs.begin(), Node->Tabs.end(), Tab);
        if (it != Node->Tabs.end()) {
            Node->Tabs.erase(it);
            // Tab->setActive(false); // Widget state logic handled downstream
            
            if (Node->ActiveTab == Tab) {
                if (!Node->Tabs.empty()) {
                    Node->ActiveTab = Node->Tabs[0];
                } else {
                    Node->ActiveTab = nullptr;
                }
            }

            NotifyLayoutChanged(Node);

            if (Node->Tabs.empty() && Node->Parent) {
                CheckAndCollapse(Node);
            }
        }
    }

    void FDockLayoutManager::MoveTab(Ref<SDockTab> Tab, FDockNodeState* TargetNode, int NewIndex) {
        if (!Tab || !TargetNode || !TargetNode->IsLeaf()) return;

        auto it = std::find(TargetNode->Tabs.begin(), TargetNode->Tabs.end(), Tab);
        if (it == TargetNode->Tabs.end()) return;

        int currentIndex = static_cast<int>(std::distance(TargetNode->Tabs.begin(), it));
        if (currentIndex == NewIndex) return;

        NewIndex = std::clamp(NewIndex, 0, (int)TargetNode->Tabs.size() - 1);
        TargetNode->Tabs.erase(TargetNode->Tabs.begin() + currentIndex);
        TargetNode->Tabs.insert(TargetNode->Tabs.begin() + NewIndex, Tab);
        TargetNode->ActiveTab = Tab;

        NotifyLayoutChanged(TargetNode);
    }

    void FDockLayoutManager::SplitNode(FDockNodeState* TargetNode, EDockSplit Direction, float Ratio, Ref<SDockTab> NewContent) {
        if (!TargetNode || Direction == EDockSplit::None) return;

        auto ChildA = std::make_unique<FDockNodeState>();
        ChildA->NodeId = m_NextNodeId++;
        ChildA->Parent = TargetNode;

        auto ChildB = std::make_unique<FDockNodeState>();
        ChildB->NodeId = m_NextNodeId++;
        ChildB->Parent = TargetNode;

        bool newInA = (Direction == EDockSplit::Left || Direction == EDockSplit::Top);
        auto& OldChild = newInA ? ChildB : ChildA;
        auto& NewChild = newInA ? ChildA : ChildB;

        OldChild->Tabs = std::move(TargetNode->Tabs);
        OldChild->ActiveTab = TargetNode->ActiveTab;

        if (NewContent) {
            NewChild->Tabs.push_back(NewContent);
            NewChild->ActiveTab = NewContent;
        }

        TargetNode->Tabs.clear();
        TargetNode->ActiveTab = nullptr;
        TargetNode->SplitType = Direction;
        TargetNode->SplitRatio = newInA ? Ratio : (1.0f - Ratio);

        TargetNode->ChildA = std::move(ChildA);
        TargetNode->ChildB = std::move(ChildB);

        NotifyLayoutChanged(TargetNode);
    }

    void FDockLayoutManager::SetActiveTab(FDockNodeState* Node, Ref<SDockTab> Tab) {
        if (!Node || !Tab) return;
        auto it = std::find(Node->Tabs.begin(), Node->Tabs.end(), Tab);
        if (it != Node->Tabs.end()) {
            Node->ActiveTab = Tab;
            NotifyLayoutChanged(Node); // Update UI
        }
    }

    void FDockLayoutManager::UpdateSplitRatio(FDockNodeState* Node, float NewRatio) {
        if (!Node || Node->IsLeaf()) return;
        Node->SplitRatio = std::clamp(NewRatio, 0.05f, 0.95f);
        NotifyLayoutChanged(Node);
    }

    void FDockLayoutManager::CheckAndCollapse(FDockNodeState* Node) {
        if (!Node || !Node->Parent) return;
        auto Parent = Node->Parent;
        if (!Parent->ChildA || !Parent->ChildB) return;

        if (Node == Parent->ChildA.get()) {
            AdoptChild(Parent, std::move(Parent->ChildB));
        } else if (Node == Parent->ChildB.get()) {
            AdoptChild(Parent, std::move(Parent->ChildA));
        }
    }

    void FDockLayoutManager::AdoptChild(FDockNodeState* Parent, std::unique_ptr<FDockNodeState> Survivor) {
        if (!Survivor) return;

        if (Survivor->IsLeaf()) {
            Parent->Tabs = std::move(Survivor->Tabs);
            Parent->ActiveTab = Survivor->ActiveTab;
            Parent->SplitType = EDockSplit::None;
            Parent->ChildA.reset();
            Parent->ChildB.reset();
        } else {
            Parent->SplitType = Survivor->SplitType;
            Parent->SplitRatio = Survivor->SplitRatio;
            
            Parent->ChildA = std::move(Survivor->ChildA);
            if (Parent->ChildA) Parent->ChildA->Parent = Parent;
            
            Parent->ChildB = std::move(Survivor->ChildB);
            if (Parent->ChildB) Parent->ChildB->Parent = Parent;
        }

        NotifyLayoutChanged(Parent);
    }

    void FDockLayoutManager::CollapseNode(FDockNodeState* Node) {
        if (!Node || Node->IsLeaf()) return;
        
        auto AllTabs = Node->GetAllTabs();
        Node->ChildA.reset();
        Node->ChildB.reset();
        Node->SplitType = EDockSplit::None;
        Node->SplitRatio = 0.5f;
        
        Node->Tabs = std::move(AllTabs);
        if (!Node->Tabs.empty()) {
            Node->ActiveTab = Node->Tabs[0];
        } else {
            Node->ActiveTab = nullptr;
        }
        
        NotifyLayoutChanged(Node);
    }

    nlohmann::json FDockLayoutManager::SaveState() const {
        return SaveNodeState(m_RootNode.get());
    }

    FDockLayoutConfig BuildLayoutConfig(const FDockNodeState* Node) {
        FDockLayoutConfig config;
        if (!Node) return config;

        switch (Node->SplitType) {
            case EDockSplit::Left:   config.splitType = "Left"; break;
            case EDockSplit::Right:  config.splitType = "Right"; break;
            case EDockSplit::Top:    config.splitType = "Top"; break;
            case EDockSplit::Bottom: config.splitType = "Bottom"; break;
            default: config.splitType = "None"; break;
        }
        config.splitRatio = Node->SplitRatio;

        if (!Node->IsLeaf()) {
            if (Node->ChildA) config.childA = std::make_unique<FDockLayoutConfig>(BuildLayoutConfig(Node->ChildA.get()));
            if (Node->ChildB) config.childB = std::make_unique<FDockLayoutConfig>(BuildLayoutConfig(Node->ChildB.get()));
        } else {
            for (auto& tab : Node->Tabs) {
                 nlohmann::json tabJson = tab->saveState(); // SDockTab now builds FTabConfig and returns json
                 auto tConfig = tabJson.get<FTabConfig>();
                 tConfig.active = (tab == Node->ActiveTab);
                 config.tabs.push_back(tConfig);
            }
        }
        return config;
    }

    nlohmann::json FDockLayoutManager::SaveNodeState(const FDockNodeState* Node) const {
        if (!Node) return nlohmann::json::object();
        FDockLayoutConfig config = BuildLayoutConfig(Node);
        nlohmann::json j = config; // Uses nlohmann C++20 reflection
        return j;
    }

    void FDockLayoutManager::LoadState(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& TabSpawner) {
        m_RootNode = std::make_unique<FDockNodeState>();
        m_RootNode->NodeId = m_NextNodeId++;
        LoadNodeState(m_RootNode.get(), j, TabSpawner);
        NotifyLayoutChanged(m_RootNode.get());
    }

    void FDockLayoutManager::LoadNodeState(FDockNodeState* Node, const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& TabSpawner) {
        if (!Node) return;
        
        auto config = j.get<FDockLayoutConfig>();

        Node->SplitType = EDockSplit::None;
        if (config.splitType == "Left") Node->SplitType = EDockSplit::Left;
        else if (config.splitType == "Right") Node->SplitType = EDockSplit::Right;
        else if (config.splitType == "Top") Node->SplitType = EDockSplit::Top;
        else if (config.splitType == "Bottom") Node->SplitType = EDockSplit::Bottom;
        else if (config.splitType == "1") Node->SplitType = EDockSplit::Right; // Legacy support
        else if (config.splitType == "2") Node->SplitType = EDockSplit::Bottom;

        Node->SplitRatio = config.splitRatio;

        if (Node->SplitType != EDockSplit::None) {
            Node->ChildA = std::make_unique<FDockNodeState>();
            Node->ChildA->NodeId = m_NextNodeId++;
            Node->ChildA->Parent = Node;
            if (config.childA) {
                nlohmann::json childAJson = *config.childA; // Convert via reflection back
                LoadNodeState(Node->ChildA.get(), childAJson, TabSpawner);
            }

            Node->ChildB = std::make_unique<FDockNodeState>();
            Node->ChildB->NodeId = m_NextNodeId++;
            Node->ChildB->Parent = Node;
            if (config.childB) {
                nlohmann::json childBJson = *config.childB;
                LoadNodeState(Node->ChildB.get(), childBJson, TabSpawner);
            }
        } else {
            for (const auto& tabConfig : config.tabs) {
                if (tabConfig.id.empty()) continue;
                
                auto tab = TabSpawner(tabConfig.id);
                if (tab) {
                    nlohmann::json tabJson = tabConfig; // Bounce thru json for standard interface
                    tab->loadState(tabJson);
                    Node->Tabs.push_back(tab);
                    if (tabConfig.active) {
                        Node->ActiveTab = tab;
                    }
                } else {
                    UILogger::warn("[FDockLayoutManager] Missing tab spawner for {}", tabConfig.id);
                }
            }
            if (!Node->ActiveTab && !Node->Tabs.empty()) {
                Node->ActiveTab = Node->Tabs[0];
            }
        }
    }

} // namespace Engivix::UI
