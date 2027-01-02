#include "ProfilerApp.h"

#include <Engivix/Core/Log.h>
#include <Engivix/Renderer/GPUProfiler.h>
#include <Engivix/Renderer/NVRHI/NVRHIDeviceManager.h>

#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Renderer/UIBackend.h"
#include "EngivixUI/Runtime/Theming/Theme.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Data/SDataTable.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SProgressBar.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SToast.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SSliderField.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Visual/SBadge.h"
#include "EngivixUI/Runtime/Widgets/Visual/SDrawCanvas.h"
#include "EngivixUI/Runtime/Widgets/Visual/SStatusBar.h"

#include <algorithm>
#include <filesystem>
#include <iomanip>
#include <sstream>

namespace Engivix::Tools {

    using namespace Engivix::UI;

    namespace {
        std::string Fmt(float v, int prec = 2) {
            std::ostringstream ss;
            ss << std::fixed << std::setprecision(prec) << v;
            return ss.str();
        }

        glm::vec4 ThresholdColor(float ratio) {
            if (ratio >= 0.85f) return { 0.92f, 0.28f, 0.28f, 1.0f };
            if (ratio >= 0.65f) return { 0.95f, 0.65f, 0.20f, 1.0f };
            return { 0.24f, 0.78f, 0.46f, 1.0f };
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

    ProfilerApp::ProfilerApp(int maxFrames, Engivix::CommandLineArgs args)
        : Engivix::Application(Engivix::EngineMode::Mode2D, args, false)
        , m_MaxFrames(maxFrames)
    {
        GetWindowManager().SetTitle("Engivix Live GPU Frame & Profiler Dashboard — Powered by EXUI");
        BuildUI();

        RegisterShortcut(KeyCode::E, InputMod::Control, [this]() {
            const std::string outPath = (std::filesystem::current_path() / "profiler_export.csv").string();
            ShowToast(m_Model.ExportCSV(outPath) ? ("Exported CSV: " + outPath) : "CSV export failed", m_Model.ExportCSV(outPath) ? 1 : 3);
        });

        RefreshCharts();
        RefreshTable();
        RefreshMemoryGauges();
        RefreshKPIsAndStatus();
    }

    ProfilerApp::~ProfilerApp() {
        m_BtnArena.Reset();
        m_BtnRacer.Reset();
        m_BtnOpenWorld.Reset();
        m_BtnLive.Reset();
        m_BtnPause.Reset();
        m_KpiFps.Reset();
        m_KpiFrameMs.Reset();
        m_KpiGpuMs.Reset();
        m_KpiDraws.Reset();
        m_BudgetBadge.Reset();
        m_FrameChart.Reset();
        m_ChartScaleLabel.Reset();
        m_PassChart.Reset();
        m_PassTable.Reset();
        m_VramBar.Reset();
        m_VramLabel.Reset();
        m_RamBar.Reset();
        m_RamLabel.Reset();
        m_ShadowCircular.Reset();
        m_ShadowBar.Reset();
        m_ShadowLabel.Reset();
        m_RingBar.Reset();
        m_RingLabel.Reset();
        m_ExpertContainer.Reset();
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

    void ProfilerApp::OnWindowClose(const Engivix::WindowCloseEvent& e) {
        Application::OnWindowClose(e);
    }

    void ProfilerApp::OnKeyPressed(const Engivix::KeyPressedEvent& e) {
        Application::OnKeyPressed(e);
        if (e.Code == KeyCode::Space) {
            m_Paused = !m_Paused;
            if (m_BtnPause) m_BtnPause->text(m_Paused ? "Resume" : "Pause");
            RefreshKPIsAndStatus();
        } else if (e.Code == KeyCode::R) {
            m_Model.ResetPeaks();
            RefreshTable();
            RefreshKPIsAndStatus();
            ShowToast("Reset peak timings", 0);
        }
    }

    void ProfilerApp::OnUpdate(float deltaTime) {
        if (m_MaxFrames > 0) {
            ++m_FrameCount;
            if (m_FrameCount >= m_MaxFrames) {
                Close();
                return;
            }
        }

        if (m_Paused) return;

        m_SampleTimer += deltaTime;
        m_UiRefreshTimer += deltaTime;

        if (m_SampleTimer >= 0.08f) {
            const float wallMs = std::max(0.1f, deltaTime * 1000.0f);
            const float gpuMs = Engivix::GPUProfiler::Get().GetTotalGPUTimeMs();
            m_Model.Sample(m_SampleTimer, wallMs, gpuMs);
            m_SampleTimer = 0.0f;
            RefreshCharts();
            RefreshMemoryGauges();
            RefreshKPIsAndStatus();
        }

        // Refresh sortable table at 4 Hz so clicking column headers stays buttery responsive
        if (m_UiRefreshTimer >= 0.25f) {
            m_UiRefreshTimer = 0.0f;
            RefreshTable();
        }
    }

    void ProfilerApp::BuildUI() {
        const auto& palette = Theme::get().getPalette();

        auto selectProfile = [this](TelemetryProfile p) {
            m_Model.SetProfile(p);
            auto styleBtn = [](Ref<SButton>& b, bool active) {
                if (!b) return;
                glm::vec4 c = active ? glm::vec4(0.20f, 0.48f, 0.84f, 1.0f) : glm::vec4(0.20f, 0.21f, 0.26f, 1.0f);
                b->color(c);
                b->normal().color(c);
            };
            styleBtn(m_BtnArena,     p == TelemetryProfile::ArenaVanguard180);
            styleBtn(m_BtnRacer,     p == TelemetryProfile::NightStreetRacer60);
            styleBtn(m_BtnOpenWorld, p == TelemetryProfile::HeavyOpenWorld4K);
            styleBtn(m_BtnLive,      p == TelemetryProfile::LiveEngine);
            RefreshCharts();
            RefreshTable();
            RefreshMemoryGauges();
            RefreshKPIsAndStatus();
        };

        m_BtnArena     = MakePillButton("ArenaVanguard", glm::vec4(0.20f, 0.48f, 0.84f, 1.0f), [=]() { selectProfile(TelemetryProfile::ArenaVanguard180); });
        m_BtnRacer     = MakePillButton("Night Racer",   glm::vec4(0.20f, 0.21f, 0.26f, 1.0f), [=]() { selectProfile(TelemetryProfile::NightStreetRacer60); });
        m_BtnOpenWorld = MakePillButton("Open-World 4K", glm::vec4(0.20f, 0.21f, 0.26f, 1.0f), [=]() { selectProfile(TelemetryProfile::HeavyOpenWorld4K); });
        m_BtnLive      = MakePillButton("Live Engine",   glm::vec4(0.20f, 0.21f, 0.26f, 1.0f), [=]() { selectProfile(TelemetryProfile::LiveEngine); });

        m_BtnPause = MakePillButton("Pause", glm::vec4(0.55f, 0.36f, 0.16f, 1.0f), [this]() {
            m_Paused = !m_Paused;
            if (m_BtnPause) m_BtnPause->text(m_Paused ? "Resume" : "Pause");
            RefreshKPIsAndStatus();
        });

        auto resetBtn = MakePillButton("Reset Peaks", glm::vec4(0.24f, 0.25f, 0.30f, 1.0f), [this]() {
            m_Model.ResetPeaks();
            RefreshTable();
            RefreshKPIsAndStatus();
            ShowToast("Reset peak timings", 0);
        });

        auto csvBtn = MakePillButton("Export CSV", glm::vec4(0.16f, 0.56f, 0.34f, 1.0f), [this]() {
            const std::string out = (std::filesystem::current_path() / "profiler_export.csv").string();
            const bool ok = m_Model.ExportCSV(out);
            ShowToast(ok ? ("Saved " + out) : "Export failed", ok ? 1 : 3);
        });

        auto jsonBtn = MakePillButton("Export JSON", glm::vec4(0.45f, 0.30f, 0.65f, 1.0f), [this]() {
            const std::string out = (std::filesystem::current_path() / "profiler_export.json").string();
            const bool ok = m_Model.ExportJSON(out);
            ShowToast(ok ? ("Saved " + out) : "Export failed", ok ? 1 : 3);
        });

        auto expertCheck = CreateRef<SCheckbox>();
        expertCheck->label("Expert Tuning")
            .isChecked(m_ShowExpertSettings)
            .onCheckStateChanged([this](bool v) {
                m_ShowExpertSettings = v;
                if (m_ExpertContainer) {
                    m_ExpertContainer->visibility(v ? EVisibility::Visible : EVisibility::Collapsed);
                }
            });

        auto toolbar = CreateRef<SBorder>();
        toolbar->color(glm::vec4(0.11f, 0.115f, 0.135f, 1.0f))
            .borderColor(glm::vec4(0.22f, 0.23f, 0.27f, 1.0f))
            .borderThickness(1.0f)
            .padding(FMargin(10.0f, 7.0f));
        toolbar->setContent(
            HStack().spacing(8.0f).vCenter()
            + hSlot().autoWidth().vCenter()[ Label("ENGIVIX GPU PROFILER").bold().color({ 0.35f, 0.72f, 1.0f, 1.0f }) ]
            + hSlot().autoWidth().vCenter()[ m_BtnArena ]
            + hSlot().autoWidth().vCenter()[ m_BtnRacer ]
            + hSlot().autoWidth().vCenter()[ m_BtnOpenWorld ]
            + hSlot().autoWidth().vCenter()[ m_BtnLive ]
            + hSlot().fill(1.0f)[ SNew(SSpacer) ]
            + hSlot().autoWidth().vCenter()[ m_BtnPause ]
            + hSlot().autoWidth().vCenter()[ resetBtn ]
            + hSlot().autoWidth().vCenter()[ csvBtn ]
            + hSlot().autoWidth().vCenter()[ jsonBtn ]
            + hSlot().autoWidth().vCenter()[ expertCheck ]
        );

        // ── KPI Card Strip ───────────────────────────────────────────────────
        auto makeKpiCard = [&](const std::string& title, Ref<SLabel>& outValue, const glm::vec4& accent) {
            outValue = Label("--").bold().color(accent).widget;
            auto card = CreateRef<SBorder>();
            card->color(glm::vec4(0.125f, 0.13f, 0.155f, 1.0f))
                .borderColor(glm::vec4(0.22f, 0.24f, 0.30f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .padding(FMargin(12.0f, 8.0f));
            card->setContent(
                VStack().spacing(3.0f)
                + vSlot().autoHeight()[ Label(title).color(palette.OnSurfaceVariant) ]
                + vSlot().autoHeight()[ outValue ]
            );
            return card;
        };

        m_BudgetBadge = CreateRef<SBadge>();
        m_BudgetBadge->text("ON BUDGET").colorGreen();

        auto kpiStrip = HStack().spacing(8.0f).vCenter()
            + hSlot().fill(1.0f)[ makeKpiCard("FPS", m_KpiFps, { 0.35f, 0.88f, 0.56f, 1.0f }) ]
            + hSlot().fill(1.0f)[ makeKpiCard("FRAME TIME", m_KpiFrameMs, { 0.35f, 0.72f, 1.00f, 1.0f }) ]
            + hSlot().fill(1.0f)[ makeKpiCard("GPU TIME", m_KpiGpuMs, { 0.96f, 0.68f, 0.25f, 1.0f }) ]
            + hSlot().fill(1.0f)[ makeKpiCard("DRAW CALLS", m_KpiDraws, { 0.82f, 0.58f, 0.98f, 1.0f }) ]
            + hSlot().autoWidth().vCenter()[ m_BudgetBadge ];

        // ── Charts (SDrawCanvas) ─────────────────────────────────────────────
        m_FrameChart = CreateRef<SDrawCanvas>();
        m_FrameChart->size(780.0f, 185.0f);

        m_PassChart = CreateRef<SDrawCanvas>();
        m_PassChart->size(780.0f, 70.0f);

        m_ChartScaleLabel = Label("Y-Axis: Auto (0–24 ms)  |  Frame (Blue)  |  GPU (Amber)  |  60 FPS = 16.67ms  |  120 FPS = 8.33ms").color({ 0.58f, 0.62f, 0.70f, 1.0f }).widget;

        auto frameChartCard = CreateRef<SBorder>();
        frameChartCard->color(glm::vec4(0.095f, 0.10f, 0.12f, 1.0f))
            .borderColor(glm::vec4(0.20f, 0.22f, 0.27f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(FMargin(10.0f, 8.0f));
        frameChartCard->setContent(
            VStack().spacing(6.0f)
            + vSlot().autoHeight()[
                HStack().spacing(12.0f).vCenter()
                + hSlot().fill(1.0f)[ Label("FRAME & GPU TIME HISTORY (ms)").bold().color(palette.OnSurface) ]
                + hSlot().autoWidth()[ m_ChartScaleLabel ]
            ]
            + vSlot().autoHeight()[ m_FrameChart ]
            + vSlot().autoHeight()[ Label("STACKED GPU PASS BREAKDOWN").bold().color(palette.OnSurfaceVariant) ]
            + vSlot().autoHeight()[ m_PassChart ]
        );

        // ── Sortable GPU Passes Table (SDataTable) ───────────────────────────
        m_PassTable = CreateRef<SDataTable>();
        m_PassTable->enableSearch(true)
            .addColumn("pass",   "Render Pass", 220.0f)
            .addColumn("avg",    "Avg (ms)",    100.0f)
            .addColumn("peak",   "Peak (ms)",   100.0f)
            .addColumn("pct",    "% GPU",        90.0f)
            .addColumn("draws",  "Draws",        80.0f)
            .addColumn("status", "Status",      100.0f);
        m_PassTable->construct();

        auto leftPane = CreateRef<SBorder>();
        leftPane->color(glm::vec4(0.10f, 0.105f, 0.125f, 1.0f)).padding(FMargin(8.0f));
        leftPane->setContent(
            VStack().spacing(8.0f)
            + vSlot().autoHeight()[ kpiStrip ]
            + vSlot().autoHeight()[ frameChartCard ]
            + vSlot().fill(1.0f)[ m_PassTable ]
        );

        // ── Right Pane: Memory & Atlas Gauges (SProgressBar Linear + Circular)
        m_VramBar = CreateRef<SProgressBar>();
        m_VramBar->type(EProgressBarType::Linear).heightOverride(12.0f);
        m_VramLabel = Label("248 / 4096 MB").color(palette.OnSurfaceVariant).widget;

        m_RamBar = CreateRef<SProgressBar>();
        m_RamBar->type(EProgressBarType::Linear).heightOverride(12.0f);
        m_RamLabel = Label("799 / 8192 MB").color(palette.OnSurfaceVariant).widget;

        m_ShadowCircular = CreateRef<SProgressBar>();
        m_ShadowCircular->type(EProgressBarType::Circular).thickness(8.0f).widthOverride(64.0f).heightOverride(64.0f);
        auto shadowRingBox = Box().w(64.0f).h(64.0f).content(m_ShadowCircular);
        m_ShadowBar = CreateRef<SProgressBar>();
        m_ShadowBar->type(EProgressBarType::Linear).heightOverride(10.0f);
        m_ShadowLabel = Label("432 / 1024 cells").color(palette.OnSurfaceVariant).widget;

        m_RingBar = CreateRef<SProgressBar>();
        m_RingBar->type(EProgressBarType::Linear).heightOverride(12.0f);
        m_RingLabel = Label("0.4 / 128 MB").color(palette.OnSurfaceVariant).widget;

        auto makeGaugeCard = [&](const std::string& title, Ref<SProgressBar> bar, Ref<SLabel> lbl) {
            auto c = CreateRef<SBorder>();
            c->color(glm::vec4(0.125f, 0.13f, 0.155f, 1.0f))
                .borderColor(glm::vec4(0.22f, 0.24f, 0.30f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .padding(FMargin(10.0f, 8.0f));
            c->setContent(
                VStack().spacing(6.0f)
                + vSlot().autoHeight()[ Label(title).bold().color(palette.OnSurface) ]
                + vSlot().autoHeight()[ bar ]
                + vSlot().autoHeight()[ lbl ]
            );
            return c;
        };

        auto shadowCard = CreateRef<SBorder>();
        shadowCard->color(glm::vec4(0.125f, 0.13f, 0.155f, 1.0f))
            .borderColor(glm::vec4(0.22f, 0.24f, 0.30f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(FMargin(10.0f, 8.0f));
        shadowCard->setContent(
            VStack().spacing(8.0f)
            + vSlot().autoHeight()[ Label("SHADOW ATLAS (4096×4096 D32)").bold().color(palette.OnSurface) ]
            + vSlot().autoHeight()[
                HStack().spacing(12.0f).vCenter()
                + hSlot().autoWidth().vCenter()[ shadowRingBox ]
                + hSlot().fill(1.0f).vCenter()[
                    VStack().spacing(6.0f)
                    + vSlot().autoHeight()[ m_ShadowBar ]
                    + vSlot().autoHeight()[ m_ShadowLabel ]
                ]
            ]
        );

        // Expert Settings (Progressive Complexity)
        auto budgetSlider = CreateRef<SSliderField>();
        budgetSlider->minValue(4.0f).maxValue(33.33f).value(m_Model.BudgetTargetMs)
            .onValueChanged([this](float v) {
                m_Model.BudgetTargetMs = v;
                RefreshCharts();
                RefreshKPIsAndStatus();
            });
        auto yMaxSlider = CreateRef<SSliderField>();
        yMaxSlider->minValue(8.0f).maxValue(60.0f).value(m_Model.ChartYMaxMs)
            .onValueChanged([this](float v) {
                m_Model.ChartYMaxMs = v;
                RefreshCharts();
            });
        auto smoothSlider = CreateRef<SSliderField>();
        smoothSlider->minValue(0.02f).maxValue(1.0f).value(m_Model.SmoothingAlpha)
            .onValueChanged([this](float v) {
                m_Model.SmoothingAlpha = v;
            });

        auto autoScaleCheck = CreateRef<SCheckbox>();
        autoScaleCheck->label("Auto-Fit Y-Axis Scale")
            .isChecked(m_Model.AutoScaleY)
            .onCheckStateChanged([this](bool v) {
                m_Model.AutoScaleY = v;
                RefreshCharts();
            });

        m_ExpertContainer = VStack().spacing(6.0f);
        m_ExpertContainer->addSlot().autoHeight()[ Label("EXPERT PROFILER TUNING").bold().color({ 0.45f, 0.75f, 1.0f, 1.0f }) ];
        m_ExpertContainer->addSlot().autoHeight()[ autoScaleCheck ];
        m_ExpertContainer->addSlot().autoHeight()[ Label("Budget Target (ms)").color(palette.OnSurfaceVariant) ];
        m_ExpertContainer->addSlot().autoHeight()[ budgetSlider ];
        m_ExpertContainer->addSlot().autoHeight()[ Label("Manual Chart Y-Max (ms)").color(palette.OnSurfaceVariant) ];
        m_ExpertContainer->addSlot().autoHeight()[ yMaxSlider ];
        m_ExpertContainer->addSlot().autoHeight()[ Label("EMA Smoothing").color(palette.OnSurfaceVariant) ];
        m_ExpertContainer->addSlot().autoHeight()[ smoothSlider ];
        m_ExpertContainer->visibility(EVisibility::Collapsed);

        auto rightScroll = SNew(SScrollBox)[
            VStack().spacing(8.0f)
            + vSlot().autoHeight()[ makeGaugeCard("GPU VRAM USAGE", m_VramBar, m_VramLabel) ]
            + vSlot().autoHeight()[ makeGaugeCard("SYSTEM RAM USAGE", m_RamBar, m_RamLabel) ]
            + vSlot().autoHeight()[ shadowCard ]
            + vSlot().autoHeight()[ makeGaugeCard("FRAME RING ALLOCATOR", m_RingBar, m_RingLabel) ]
            + vSlot().autoHeight()[ m_ExpertContainer ]
        ].widget;

        auto rightPane = CreateRef<SBorder>();
        rightPane->color(glm::vec4(0.095f, 0.10f, 0.118f, 1.0f)).padding(FMargin(8.0f));
        rightPane->setContent(rightScroll);

        auto splitter = CreateRef<SSplitter>();
        splitter->orientation(ESplitDirection::Horizontal);
        splitter->fill();
        splitter->addSlot(leftPane).fill(0.70f).minWidth(520.0f);
        splitter->addSlot(rightPane).fill(0.30f).minWidth(260.0f);

        m_StatusBar = CreateRef<SStatusBar>();
        m_StatusBar->backgroundColor(glm::vec4(0.08f, 0.085f, 0.105f, 1.0f))
            .leftText("Profile: ArenaVanguard (180 FPS)")
            .centerText("LIVE")
            .rightText("Space Pause  |  R Reset Peaks  |  Ctrl+E Export CSV");

        m_ToastContainer = VStack().spacing(6.0f);

        auto mainCol = VStack().spacing(0.0f)
            + vSlot().autoHeight()[ toolbar ]
            + vSlot().fill(1.0f)[ splitter ]
            + vSlot().autoHeight()[ m_StatusBar ];

        auto rootOverlay = SNew(SOverlay)
            + oSlot().hFill().vFill()[ mainCol ]
            + oSlot().hRight().vBottom().padding(FMargin(0.0f, 0.0f, 16.0f, 36.0f))[ m_ToastContainer ];

        if (auto* uiBackend = GetUIBackend()) {
            uiBackend->setRootWidget(rootOverlay.widget);
        }
    }

    void ProfilerApp::RefreshCharts() {
        if (m_FrameChart) {
            const float W = std::max(200.0f, m_FrameChart->getAllottedGeometry().size().x > 10.0f ? m_FrameChart->getAllottedGeometry().size().x : 780.0f);
            const float H = 185.0f;

            const auto& fHist = m_Model.GetFrameHistory();
            const auto& gHist = m_Model.GetGpuHistory();

            float yMax = std::max(8.0f, m_Model.ChartYMaxMs);
            if (m_Model.AutoScaleY) {
                float observedMax = std::max(18.0f, m_Model.BudgetTargetMs * 1.1f);
                for (float v : fHist) observedMax = std::max(observedMax, v);
                for (float v : gHist) observedMax = std::max(observedMax, v);
                // Add 18% headroom and snap ceiling cleanly up to a multiple of 4 ms
                const float padded = observedMax * 1.18f;
                yMax = std::ceil(padded / 4.0f) * 4.0f;
                yMax = std::max(20.0f, yMax);
            }

            if (m_ChartScaleLabel) {
                std::string mode = m_Model.AutoScaleY ? "Auto" : "Fixed";
                m_ChartScaleLabel->text(
                    "Y: " + mode + " (0–" + Fmt(yMax, 0) + " ms)  |  Frame (Blue)  |  GPU (Amber)  |  60 FPS = 16.67ms  |  120 FPS = 8.33ms"
                );
            }

            auto* c = m_FrameChart->begin();

            // Background
            c->fillStyle({ 0.07f, 0.075f, 0.095f, 1.0f })->fillRect(0, 0, W, H);

            // Subtle horizontal grid
            c->strokeStyle({ 0.16f, 0.175f, 0.21f, 1.0f })->lineWidth(1.0f);
            for (int g = 1; g <= 4; ++g) {
                const float gy = H * (static_cast<float>(g) / 4.0f);
                c->drawLine(0, gy, W, gy);
            }

            // Target budget lines (60 FPS = 16.67ms, 120 FPS = 8.33ms, custom target)
            auto drawBudget = [&](float ms, const glm::vec4& col) {
                if (ms > yMax) return;
                const float by = H - (ms / yMax) * H;
                c->strokeStyle(col)->lineWidth(1.2f)->drawLine(0, by, W, by);
            };
            drawBudget(8.33f,  { 0.24f, 0.78f, 0.46f, 0.65f });
            drawBudget(16.67f, { 0.96f, 0.68f, 0.20f, 0.75f });
            drawBudget(m_Model.BudgetTargetMs, { 0.95f, 0.35f, 0.35f, 0.55f });

            auto drawSeries = [&](const std::deque<float>& hist, const glm::vec4& col, float lw) {
                if (hist.size() < 2) return;
                c->strokeStyle(col)->lineWidth(lw);
                const float stepX = W / static_cast<float>(ProfilerModel::kHistoryCapacity - 1);
                const size_t offset = ProfilerModel::kHistoryCapacity - hist.size();
                for (size_t i = 1; i < hist.size(); ++i) {
                    const float x0 = static_cast<float>(offset + i - 1) * stepX;
                    const float x1 = static_cast<float>(offset + i) * stepX;
                    const float y0 = H - std::clamp(hist[i - 1] / yMax, 0.0f, 1.0f) * H;
                    const float y1 = H - std::clamp(hist[i] / yMax, 0.0f, 1.0f) * H;
                    c->drawLine(x0, y0, x1, y1);
                }
                const float lastX = static_cast<float>(offset + hist.size() - 1) * stepX;
                const float lastY = H - std::clamp(hist.back() / yMax, 0.0f, 1.0f) * H;
                c->fillStyle(col)->fillCircle(lastX, lastY, 3.5f);
            };

            drawSeries(gHist, { 0.98f, 0.68f, 0.22f, 1.0f }, 1.8f);
            drawSeries(fHist, { 0.30f, 0.72f, 1.00f, 1.0f }, 2.2f);
            c->strokeStyle({ 0.22f, 0.25f, 0.32f, 1.0f })->lineWidth(1.0f)->strokeRect(0, 0, W, H);
            c->end();
        }

        if (m_PassChart) {
            const float W = std::max(200.0f, m_PassChart->getAllottedGeometry().size().x > 10.0f ? m_PassChart->getAllottedGeometry().size().x : 780.0f);
            const float H = 70.0f;
            auto* c = m_PassChart->begin();
            c->fillStyle({ 0.07f, 0.075f, 0.095f, 1.0f })->fillRect(0, 0, W, H);

            const auto& passes = m_Model.GetPasses();
            const float total = std::max(0.001f, m_Model.GetCurrentGpuMs());
            float cursorX = 4.0f;
            const float usableW = std::max(10.0f, W - 8.0f);
            for (const auto& p : passes) {
                const float segW = std::max(3.0f, (p.CurrentMs / total) * usableW);
                c->fillStyle(p.Color)->fillRect(cursorX, 14.0f, segW - 1.5f, 42.0f);
                cursorX += segW;
            }
            c->strokeStyle({ 0.22f, 0.25f, 0.32f, 1.0f })->lineWidth(1.0f)->strokeRect(0, 0, W, H);
            c->end();
        }
    }

    void ProfilerApp::RefreshTable() {
        if (!m_PassTable) return;
        std::vector<FTableRow> rows;
        const float total = std::max(0.001f, m_Model.GetCurrentGpuMs());
        for (const auto& p : m_Model.GetPasses()) {
            const float pct = (p.SmoothMs / total) * 100.0f;
            FTableRow r;
            r["pass"]   = p.Name;
            r["avg"]    = Fmt(p.SmoothMs, 2);
            r["peak"]   = Fmt(p.PeakMs, 2);
            r["pct"]    = Fmt(pct, 1) + "%";
            r["draws"]  = std::to_string(p.DrawCalls);
            r["status"] = (p.SmoothMs > 3.0f) ? "HEAVY" : (p.SmoothMs > 1.5f ? "WATCH" : "OK");
            rows.push_back(std::move(r));
        }
        m_PassTable->setRows(rows);
    }

    void ProfilerApp::RefreshMemoryGauges() {
        const auto& m = m_Model.GetMemory();

        const float vramRatio = std::clamp(m.VramUsedMB / std::max(1.0f, m.VramBudgetMB), 0.0f, 1.0f);
        if (m_VramBar) m_VramBar->value(vramRatio).color(ThresholdColor(vramRatio));
        if (m_VramLabel) m_VramLabel->text(Fmt(m.VramUsedMB, 0) + " / " + Fmt(m.VramBudgetMB, 0) + " MB  (" + Fmt(vramRatio * 100.0f, 1) + "%)");

        const float ramRatio = std::clamp(m.RamUsedMB / std::max(1.0f, m.RamBudgetMB), 0.0f, 1.0f);
        if (m_RamBar) m_RamBar->value(ramRatio).color(ThresholdColor(ramRatio));
        if (m_RamLabel) m_RamLabel->text(Fmt(m.RamUsedMB, 0) + " / " + Fmt(m.RamBudgetMB, 0) + " MB  (" + Fmt(ramRatio * 100.0f, 1) + "%)");

        const float shadowRatio = std::clamp(static_cast<float>(m.ShadowAtlasUsedCells) / std::max(1, m.ShadowAtlasTotalCells), 0.0f, 1.0f);
        const glm::vec4 shadowCol = ThresholdColor(shadowRatio);
        if (m_ShadowCircular) m_ShadowCircular->value(shadowRatio).color(shadowCol);
        if (m_ShadowBar) m_ShadowBar->value(shadowRatio).color(shadowCol);
        if (m_ShadowLabel) m_ShadowLabel->text(std::to_string(m.ShadowAtlasUsedCells) + " / " + std::to_string(m.ShadowAtlasTotalCells) + " cells (" + Fmt(shadowRatio * 100.0f, 1) + "%)");

        const float ringRatio = std::clamp(m.RingUsedMB / std::max(1.0f, m.RingTotalMB), 0.0f, 1.0f);
        if (m_RingBar) m_RingBar->value(ringRatio).color(ThresholdColor(ringRatio));
        if (m_RingLabel) m_RingLabel->text(Fmt(m.RingUsedMB, 2) + " / " + Fmt(m.RingTotalMB, 0) + " MB  (" + Fmt(ringRatio * 100.0f, 1) + "%)");
    }

    void ProfilerApp::RefreshKPIsAndStatus() {
        if (m_KpiFps) m_KpiFps->text(Fmt(m_Model.GetCurrentFPS(), 0) + " FPS");
        if (m_KpiFrameMs) m_KpiFrameMs->text(Fmt(m_Model.GetCurrentFrameMs(), 2) + " ms  (avg " + Fmt(m_Model.GetAvgFrameMs(), 2) + ")");
        if (m_KpiGpuMs) m_KpiGpuMs->text(Fmt(m_Model.GetCurrentGpuMs(), 2) + " ms");
        if (m_KpiDraws) m_KpiDraws->text(std::to_string(m_Model.GetTotalDrawCalls()) + " calls");

        if (m_BudgetBadge) {
            if (m_Model.GetCurrentFrameMs() <= m_Model.BudgetTargetMs) {
                m_BudgetBadge->text("ON BUDGET").colorGreen();
            } else if (m_Model.GetCurrentFrameMs() <= m_Model.BudgetTargetMs * 1.25f) {
                m_BudgetBadge->text("NEAR BUDGET").colorOrange();
            } else {
                m_BudgetBadge->text("OVER BUDGET").colorRed();
            }
        }

        if (m_StatusBar) {
            m_StatusBar
                ->leftText(std::string("Profile: ") + m_Model.GetProfileName() + "  |  Peak: " + Fmt(m_Model.GetPeakFrameMs(), 2) + " ms")
                .centerText(m_Paused ? "PAUSED" : ("LIVE  #" + std::to_string(m_Model.GetFrameCounter())));
        }
    }

    void ProfilerApp::ShowToast(const std::string& message, int toastType) {
        if (!m_ToastContainer) return;
        auto children = m_ToastContainer->getChildren();
        while (children.size() >= 3) {
            m_ToastContainer->removeChild(children.front());
            children.erase(children.begin());
        }
        EToastType tt = (toastType == 1) ? EToastType::Success :
                        (toastType == 2) ? EToastType::Warning :
                        (toastType == 3) ? EToastType::Error : EToastType::Info;
        auto toast = CreateRef<SToast>();
        WeakRef<SToast> weakToast = toast;
        toast->message(message).type(tt).duration(3.0f).onExpired([this, weakToast]() {
            if (auto strong = weakToast.lock(); strong && m_ToastContainer) {
                m_ToastContainer->removeChild(strong);
            }
        });
        toast->construct();
        m_ToastContainer->addSlot().autoHeight()[ toast ];
    }

} // namespace Engivix::Tools
