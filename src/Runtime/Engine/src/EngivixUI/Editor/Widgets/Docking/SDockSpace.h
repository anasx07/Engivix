#pragma once

#include "Engivix/Core.h"

#include "EngivixUI/Runtime/Core/Base/SCompoundWidget.h"
#include "SDockNode.h"
#include <memory> 
#include <functional>
#include <nlohmann/json.hpp>

namespace Engivix::UI {

    /**
     * @brief The root container for the docking system.
     * Manages a tree of SDockNodes.
     */
    class ENG_UI_EDITOR_API SDockSpace : public SCompoundWidget {
    public:
        SDockSpace();

        void construct();

        // Dock a tab into the system
        // For now, simple API: just add to root node
        void dockTab(Ref<SDockTab> tab);

        // Get the root node (for serialization/traversal)
        Ref<SDockNode> getRootNode() const { return m_rootNode; }
        void setRootNode(Ref<SDockNode> root) {
            m_rootNode = root;
            if (m_rootNode) {
                m_rootNode->setDockStyle(m_style);
                m_rootNode->setDockHost(m_dockHost);
            }
            setContent(m_rootNode);
        }

        // Lock/Unlock the entire backing tree
        void setLocked(bool locked) { if (m_rootNode) m_rootNode->setLocked(locked); }

        // --- Host and Style ---
        void setDockHost(IDockSystemHost* host);
        void setDockStyle(const FDockStyle& style);
        IDockSystemHost* getDockHost() const { return m_dockHost; }
        const FDockStyle& getDockStyle() const { return m_style; }

        // Clear all tabs (for loading new layout)
        void clearLayout();

        // --- Persistence ---
        nlohmann::json saveLayout() const;
        void loadLayout(const nlohmann::json& j, const std::function<Ref<SDockTab>(const std::string&)>& tabSpawner);

        // --- Fill available space ---
        SDockSpace& fill() {
            if (m_yogaNode) {
                YGNodeStyleSetFlexGrow(m_yogaNode, 1.0f);
                YGNodeStyleSetFlexBasis(m_yogaNode, 0.0f);
                YGNodeStyleSetAlignSelf(m_yogaNode, YGAlignStretch);
            }
            return *this;
        }

    public:
        // --- Drag and Drop ---
        virtual bool canAcceptDrop(const FDragDropEvent& event) const override;
        virtual void onDragEnter(const FDragDropEvent& event) override;
        virtual void onDragOver(const FDragDropEvent& event) override;
        virtual void onDragLeave() override;
        virtual bool onDrop(const FDragDropEvent& event) override;

    private:
        Ref<SDockNode> m_rootNode;
        IDockSystemHost* m_dockHost = nullptr;
        FDockStyle m_style;
    };

    /**
     * @brief Helper for global docking layout management.
     * Can save/load the entire workspace including floating windows.
     */
    class ENG_UI_EDITOR_API FDockingLayout {
    public:
        using FTabSpawner = std::function<Ref<SDockTab>(const std::string&)>;

        static nlohmann::json Save(Ref<SDockSpace> mainSpace);
        static void Load(Ref<SDockSpace> mainSpace, const nlohmann::json& j, FTabSpawner spawner);
    };

}




