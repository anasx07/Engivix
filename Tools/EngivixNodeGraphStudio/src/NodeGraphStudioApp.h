#pragma once

#include "GraphTemplates.h"
#include <Engivix.h>
#include <Engivix/Core/CommandHistory.h>
#include <Engivix/Core/Ref.h>
#include <string>

namespace Engivix::UI {
    class SBadge;
    class SBox;
    class SButton;
    class SGraphActionMenu;
    class SGraphMinimap;
    class SGraphPanel;
    class SLabel;
    class SStatusBar;
    class SToastHost;
    class SVerticalBox;
}

namespace Engivix::Tools {

    class NodeGraphStudioApp : public Engivix::Application {
    public:
        NodeGraphStudioApp(int maxFrames = 0, Engivix::CommandLineArgs args = {});
        ~NodeGraphStudioApp() override;

        void OnUpdate(float deltaTime) override;
        void OnWindowClose(const Engivix::WindowCloseEvent& e) override;
        void OnKeyPressed(const Engivix::KeyPressedEvent& e) override;

    private:
        void BuildUI();
        void LoadMode(GraphMode mode);
        void RefreshInspector();
        void RefreshStatusBar();
        void ShowActionMenuAt(const glm::vec2& graphPos, const glm::vec2& screenPos);
        void ExportGraphJSON();

        int m_MaxFrames = 0;
        int m_FrameCount = 0;
        float m_FpsTimer = 0.0f;
        int m_FpsFrames = 0;
        float m_CurrentFps = 0.0f;

        GraphMode m_Mode = GraphMode::Blueprint;
        bool m_SnapToGrid = true;
        bool m_ShowMinimap = true;

        Engivix::Ref<Engivix::UI::Graph> m_Graph;
        Engivix::Ref<Engivix::UI::SGraphPanel> m_GraphPanel;
        Engivix::Ref<Engivix::UI::SGraphMinimap> m_Minimap;
        Engivix::Ref<Engivix::UI::SBox> m_MinimapHost;
        Engivix::Ref<Engivix::UI::SGraphActionMenu> m_ActionMenu;

        Engivix::Ref<Engivix::UI::SButton> m_BtnBlueprint;
        Engivix::Ref<Engivix::UI::SButton> m_BtnShader;
        Engivix::Ref<Engivix::UI::SButton> m_BtnAudio;

        Engivix::Ref<Engivix::UI::SBadge> m_FpsBadge;
        Engivix::Ref<Engivix::UI::SLabel> m_InspectorTitle;
        Engivix::Ref<Engivix::UI::SLabel> m_InspectorMeta;
        Engivix::Ref<Engivix::UI::SVerticalBox> m_InspectorPins;
        Engivix::Ref<Engivix::UI::SStatusBar> m_StatusBar;
        Engivix::Ref<Engivix::UI::SToastHost> m_ToastHost;
    };

} // namespace Engivix::Tools
