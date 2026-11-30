#include "ReferenceViewerPanel.h"
#include "Editor/EditorUI.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/AssetRegistry.h"
#include "EngivixUI/Editor/GraphNodes/Widgets/SGraphPanel.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include <filesystem>
#include <algorithm>
#include <unordered_set>

namespace Engivix {

    Ref<Engivix::UI::SWidget> ReferenceViewerPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;
        state->Editor = editor;

        Ref<Graph> m_Graph = CreateRef<Graph>();

        std::string assetPath = state->CurrentFilePath;
        std::string assetName = std::filesystem::path(assetPath).filename().string();
        if (assetName.empty()) assetName = "Asset_" + std::to_string((uint64_t)state->CurrentAssetHandle);

        std::unordered_set<AssetHandle> visited;
        visited.insert(state->CurrentAssetHandle);

        // 1. Create Target Node (Center)
        auto targetNode = CreateRef<GraphNode>("target_" + std::to_string((uint64_t)state->CurrentAssetHandle), assetName);
        targetNode->nodeType = "reference_viewer_center";
        targetNode->position = { 0.0f, 0.0f };
        m_Graph->addNode(targetNode);

        // 2. Add Dependencies (Left)
        auto dependencies = AssetManager::GetDependencies(state->CurrentAssetHandle);
        float startY = -(dependencies.size() - 1) * 60.0f;
        for (size_t i = 0; i < dependencies.size(); ++i) {
            AssetHandle depHandle = dependencies[i];
            
            // Cycle & duplicate protection
            if (visited.find(depHandle) != visited.end()) continue;
            visited.insert(depHandle);

            std::string depPath = AssetManager::GetPath(depHandle);
            std::string depName = std::filesystem::path(depPath).filename().string();
            if (depName.empty()) depName = "Asset_" + std::to_string((uint64_t)depHandle);

            auto depNode = CreateRef<GraphNode>("dep_" + std::to_string((uint64_t)depHandle), depName);
            depNode->nodeType = "reference_viewer_dependency";
            depNode->position = { -300.0f, startY + i * 120.0f };
            m_Graph->addNode(depNode);

            // Add pins & link
            auto* outPin = depNode->addOutputPin("References", PinType::Execution);
            auto* inPin = targetNode->addInputPin(depName, PinType::Execution);
            m_Graph->addLink(outPin, inPin);
        }

        // 3. Add Referencers (Right)
        auto dependents = AssetManager::GetDependents(state->CurrentAssetHandle);
        startY = -(dependents.size() - 1) * 60.0f;
        for (size_t i = 0; i < dependents.size(); ++i) {
            AssetHandle depHandle = dependents[i];
            
            // Cycle & duplicate protection
            if (visited.find(depHandle) != visited.end()) continue;
            visited.insert(depHandle);

            std::string depPath = AssetManager::GetPath(depHandle);
            std::string depName = std::filesystem::path(depPath).filename().string();
            if (depName.empty()) depName = "Asset_" + std::to_string((uint64_t)depHandle);

            auto depNode = CreateRef<GraphNode>("ref_" + std::to_string((uint64_t)depHandle), depName);
            depNode->nodeType = "reference_viewer_referencer";
            depNode->position = { 300.0f, startY + i * 120.0f };
            m_Graph->addNode(depNode);

            // Add pins & link
            auto* inPin = depNode->addInputPin("Referenced By", PinType::Execution);
            auto* outPin = targetNode->addOutputPin(depName, PinType::Execution);
            m_Graph->addLink(outPin, inPin);
        }

        auto graphPanel = SNew(SGraphPanel);
        graphPanel->setGraph(m_Graph);
        graphPanel->syncNodeWidgets();
        graphPanel->watermarkText("REFERENCE VIEWER");
        graphPanel->watermarkColor(glm::vec4(1.0f, 1.0f, 1.0f, 0.05f));

        auto header = SNew(SBorder)
            .backgroundColor(glm::vec4(0.15f, 0.15f, 0.15f, 1.0f))
            .padding(8)
            .content(
                SNew(SHorizontalBox)
                + hSlot().fill()[
                    Text("Reference Viewer: " + assetPath).fontSize(14).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))
                ]
            );

        return SNew(SBorder)
            .color(glm::vec4(0.12f, 0.12f, 0.12f, 1.0f))
            .content(
                SNew(SVerticalBox)
                + vSlot().autoHeight()[ header ]
                + vSlot().fill()[ graphPanel ]
            );
    }

    void ReferenceViewerPanel::ShowInTab(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;
        if (!editor) return;

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "ReferenceViewer_" + std::to_string((uint64_t)state->CurrentAssetHandle);
        if (auto existing = mainNode->findTabById(tabId)) {
            mainNode->addTab(existing, true);
            return;
        }

        auto content = Build(state, editor);
        std::string tabTitle = "Ref: " + std::filesystem::path(state->CurrentFilePath).stem().string();

        auto tab = SNew(SDockTab)
            .tabId(tabId)
            .title(tabTitle)
            .icon("search")
            .content(content)
            .majorTab(true)
            .widget;

        mainNode->addTab(tab, true);
    }

    void ReferenceViewerPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
        auto state = std::make_shared<State>();
        state->CurrentFilePath = filePath;
        state->CurrentAssetHandle = AssetManager::ImportAsset(filePath);
        ShowInTab(state, editor);
    }

}
