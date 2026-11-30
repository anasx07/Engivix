#pragma once

#include "Engivix/Core.h"

#include "FDockNodeState.h"
#include <memory>
#include <functional>
#include <nlohmann/json.hpp>

namespace Engivix::UI {
    class SDockTab;

    /**
     * @brief Manages the pure data layout of a docking space.
     * Owns the hierarchy of FDockNodeState objects via std::unique_ptr.
     * Triggers callbacks when layout structure mutates.
     */
    class ENG_UI_EDITOR_API FDockLayoutManager {
    public:
        using FOnLayoutChanged = std::function<void(FDockNodeState*)>;

        FDockLayoutManager();
        ~FDockLayoutManager() = default;

        // --- Core Access ---
        FDockNodeState* GetRootNode() const { return m_RootNode.get(); }
        void NotifyLayoutChanged(FDockNodeState* Node);

        // --- Mutators ---
        void AddTab(Ref<SDockTab> Tab, FDockNodeState* TargetNode = nullptr, bool SetActive = true);
        void RemoveTab(Ref<SDockTab> Tab);
        void MoveTab(Ref<SDockTab> Tab, FDockNodeState* TargetNode, int NewIndex);
        
        void SplitNode(FDockNodeState* TargetNode, EDockSplit Direction, float Ratio, Ref<SDockTab> NewContent = nullptr);
        void SetActiveTab(FDockNodeState* Node, Ref<SDockTab> Tab);
        void UpdateSplitRatio(FDockNodeState* Node, float NewRatio);

        // --- Serialization ---
        nlohmann::json SaveState() const;
        void LoadState(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& TabSpawner);

        // --- Callbacks ---
        void BindLayoutChanged(FOnLayoutChanged Callback) { m_OnLayoutChanged = Callback; }

    private:
        nlohmann::json SaveNodeState(const FDockNodeState* Node) const;
        void LoadNodeState(FDockNodeState* Node, const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& TabSpawner);
        
        void CheckAndCollapse(FDockNodeState* Node);
        void CollapseNode(FDockNodeState* Node);
        void AdoptChild(FDockNodeState* Parent, std::unique_ptr<FDockNodeState> Survivor);
        FDockNodeState* FindNodeContainingTab(FDockNodeState* Node, const Ref<SDockTab>& Tab);

        std::unique_ptr<FDockNodeState> m_RootNode;
        uint32_t m_NextNodeId = 1;
        FOnLayoutChanged m_OnLayoutChanged;
    };

} // namespace Engivix::UI
