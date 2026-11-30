#pragma once

#include "Engivix/Core/Ref.h"
#include "SDockTab.h"
#include <memory>
#include <vector>
#include <string>

namespace Engivix::UI {

    enum class EDockSplit {
        None,
        Left,
        Right,
        Top,
        Bottom
    };

    /**
     * @brief Pure data model representing a node in the docking layout tree.
     * Separated from the GUI logic (SDockNode) for strict Model-View separation.
     */
    struct FDockNodeState {
        // Tree relation
        FDockNodeState* Parent = nullptr;
        std::unique_ptr<FDockNodeState> ChildA;
        std::unique_ptr<FDockNodeState> ChildB;

        // Leaf data
        std::vector<Ref<SDockTab>> Tabs;
        Ref<SDockTab> ActiveTab;

        // Split data
        EDockSplit SplitType = EDockSplit::None;
        float SplitRatio = 0.5f;

        // Identity
        uint32_t NodeId = 0;

        // Helpers
        bool IsLeaf() const { return SplitType == EDockSplit::None; }
        bool HasTabs() const { return !Tabs.empty(); }

        // Fetch all tabs in this subtree
        std::vector<Ref<SDockTab>> GetAllTabs() const {
            std::vector<Ref<SDockTab>> AllTabs;
            if (IsLeaf()) {
                AllTabs = Tabs;
            } else {
                if (ChildA) {
                    auto ATabs = ChildA->GetAllTabs();
                    AllTabs.insert(AllTabs.end(), ATabs.begin(), ATabs.end());
                }
                if (ChildB) {
                    auto BTabs = ChildB->GetAllTabs();
                    AllTabs.insert(AllTabs.end(), BTabs.begin(), BTabs.end());
                }
            }
            return AllTabs;
        }
    };

} // namespace Engivix::UI
