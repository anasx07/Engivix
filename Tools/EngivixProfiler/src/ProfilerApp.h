#pragma once

#include "ProfilerModel.h"
#include <Engivix.h>
#include <Engivix/Core/Ref.h>

namespace Engivix::UI {
    class SLabel;
    class SBadge;
    class SButton;
    class SDrawCanvas;
    class SDataTable;
    class SProgressBar;
    class SStatusBar;
    class SToastHost;
    class SVerticalBox;
}

namespace Engivix::Tools {

    class ProfilerApp : public Engivix::Application {
    public:
        explicit ProfilerApp(int maxFrames = 0, Engivix::CommandLineArgs args = {});
        ~ProfilerApp() override;

        void OnUpdate(float deltaTime) override;
        void OnWindowClose(const Engivix::WindowCloseEvent& e) override;
        void OnKeyPressed(const Engivix::KeyPressedEvent& e) override;

    private:
        void BuildUI();
        void RefreshCharts();
        void RefreshTable();
        void RefreshMemoryGauges();
        void RefreshKPIsAndStatus();
        void ShowToast(const std::string& message, int toastType = 0);

        ProfilerModel m_Model;
        bool m_Paused = false;
        bool m_ShowExpertSettings = false;
        float m_SampleTimer = 0.0f;
        float m_UiRefreshTimer = 0.0f;

        int m_MaxFrames = 0;
        int m_FrameCount = 0;

        // Toolbar profile buttons
        Engivix::Ref<Engivix::UI::SButton> m_BtnArena;
        Engivix::Ref<Engivix::UI::SButton> m_BtnRacer;
        Engivix::Ref<Engivix::UI::SButton> m_BtnOpenWorld;
        Engivix::Ref<Engivix::UI::SButton> m_BtnLive;
        Engivix::Ref<Engivix::UI::SButton> m_BtnPause;

        // KPI labels & status badge
        Engivix::Ref<Engivix::UI::SLabel> m_KpiFps;
        Engivix::Ref<Engivix::UI::SLabel> m_KpiFrameMs;
        Engivix::Ref<Engivix::UI::SLabel> m_KpiGpuMs;
        Engivix::Ref<Engivix::UI::SLabel> m_KpiDraws;
        Engivix::Ref<Engivix::UI::SBadge> m_BudgetBadge;

        // Charts & Table
        Engivix::Ref<Engivix::UI::SDrawCanvas> m_FrameChart;
        Engivix::Ref<Engivix::UI::SLabel> m_ChartScaleLabel;
        Engivix::Ref<Engivix::UI::SDrawCanvas> m_PassChart;
        Engivix::Ref<Engivix::UI::SDataTable> m_PassTable;

        // Memory gauges (Linear + Circular SProgressBar)
        Engivix::Ref<Engivix::UI::SProgressBar> m_VramBar;
        Engivix::Ref<Engivix::UI::SLabel> m_VramLabel;
        Engivix::Ref<Engivix::UI::SProgressBar> m_RamBar;
        Engivix::Ref<Engivix::UI::SLabel> m_RamLabel;
        Engivix::Ref<Engivix::UI::SProgressBar> m_ShadowCircular;
        Engivix::Ref<Engivix::UI::SProgressBar> m_ShadowBar;
        Engivix::Ref<Engivix::UI::SLabel> m_ShadowLabel;
        Engivix::Ref<Engivix::UI::SProgressBar> m_RingBar;
        Engivix::Ref<Engivix::UI::SLabel> m_RingLabel;

        // Expert panel container
        Engivix::Ref<Engivix::UI::SVerticalBox> m_ExpertContainer;
        Engivix::Ref<Engivix::UI::SStatusBar> m_StatusBar;
        Engivix::Ref<Engivix::UI::SToastHost> m_ToastContainer;
    };

} // namespace Engivix::Tools
