#include "SceneDoctorPanel.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Engivix/Core/SceneManager.h"
#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Core/AssetManager.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"

#include <filesystem>
#include <iomanip>
#include <sstream>
#include <algorithm>

namespace Engivix {

    static std::shared_ptr<SceneDoctorPanel::State> s_PanelState;

    void SceneDoctorPanel::Refresh(std::shared_ptr<State> state) {
        if (!state || !state->MainContainer || !state->Editor) return;
        state->MainContainer->setContent(Build(state, state->Editor));
    }

    Ref<Engivix::UI::SWidget> SceneDoctorPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;
        state->Editor = editor;

        auto root = SNew(SVerticalBox).spacing(8);

        // ====================================================================
        // Top Header: Title, Description, and Navigation Tabs
        // ====================================================================
        auto headerBox = SNew(SVerticalBox).spacing(8);

        auto titleRow = SNew(SHorizontalBox).spacing(10).vCenter();
        titleRow->addSlot(
            SNew(SIcon).iconName("stethoscope").size(24.0f).color(glm::vec4(0.35f, 0.78f, 0.98f, 1.0f))
        ).autoWidth().vCenter();

        auto titleTextCol = SNew(SVerticalBox).spacing(2);
        titleTextCol->addSlot(
            SNew(STextBlock).text("Scene Doctor & GPU Profiler").fontSize(15).bold().color(glm::vec4(1.0f))
        ).autoHeight();
        titleTextCol->addSlot(
            SNew(STextBlock).text("Automated Performance Diagnostics, Hardware GPU Pass Timers & VRAM Memory Breakdown").fontSize(11).color(glm::vec4(0.65f, 0.65f, 0.70f, 1.0f))
        ).autoHeight();

        titleRow->addSlot(titleTextCol).fill().vCenter();
        *headerBox << vSlot().autoHeight()[titleRow];

        // Tabs Selector Row: [ 🩺 Scene Doctor ] [ ⏱️ GPU Profiler ] [ 💾 VRAM Breakdown ]
        auto tabsRow = SNew(SHorizontalBox).spacing(6);

        auto makeTabBtn = [state](SceneDoctorTab tab, const std::string& icon, const std::string& label) {
            bool isActive = (state->ActiveTab == tab);
            glm::vec4 bgColor = isActive ? glm::vec4(0.16f, 0.44f, 0.82f, 1.0f) : glm::vec4(0.18f, 0.18f, 0.22f, 0.9f);
            glm::vec4 textColor = isActive ? glm::vec4(1.0f) : glm::vec4(0.75f, 0.75f, 0.80f, 1.0f);

            auto btnContent = SNew(SHorizontalBox).spacing(6).vCenter();
            btnContent->addSlot(SNew(SIcon).iconName(icon).size(14.0f).color(textColor)).autoWidth().vCenter();
            btnContent->addSlot(SNew(STextBlock).text(label).fontSize(11).bold(isActive).color(textColor)).autoWidth().vCenter();

            return SNew(SButton)
                .padding(10, 6)
                .color(bgColor)
                .onClicked([state, tab]() {
                    state->ActiveTab = tab;
                    Refresh(state);
                })
                [btnContent];
        };

        tabsRow->addSlot(makeTabBtn(SceneDoctorTab::Doctor, "stethoscope", "Scene Doctor (Fix My FPS)")).autoWidth();
        tabsRow->addSlot(makeTabBtn(SceneDoctorTab::GPUProfiler, "activity", "GPU Hardware Profiler")).autoWidth();
        tabsRow->addSlot(makeTabBtn(SceneDoctorTab::VRAM, "database", "VRAM Breakdown")).autoWidth();

        *headerBox << vSlot().autoHeight()[tabsRow];

        auto headerCard = SNew(SBorder)
            .backgroundColor(glm::vec4(0.12f, 0.13f, 0.16f, 1.0f))
            .borderColor(glm::vec4(0.24f, 0.25f, 0.30f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .p(10)
            [headerBox];

        *root << vSlot().autoHeight()[headerCard];

        // Status Notification (if active)
        if (!state->StatusMessage.empty()) {
            glm::vec4 notifBg = state->StatusIsError
                ? glm::vec4(0.45f, 0.12f, 0.12f, 0.95f)
                : glm::vec4(0.12f, 0.38f, 0.25f, 0.95f);

            auto notifRow = SNew(SHorizontalBox).spacing(8).vCenter();
            notifRow->addSlot(
                SNew(STextBlock).text(state->StatusMessage).fontSize(11).bold().color(glm::vec4(1.0f))
            ).fill().vCenter();

            notifRow->addSlot(
                SNew(SButton).text("Dismiss").fontSize(10).padding(6, 2).color(glm::vec4(0.2f, 0.2f, 0.2f, 0.6f))
                .onClicked([state]() {
                    state->StatusMessage.clear();
                    Refresh(state);
                })
            ).autoWidth().vCenter();

            auto notifCard = SNew(SBorder)
                .backgroundColor(notifBg)
                .cornerRadius(4.0f)
                .p(8)
                [notifRow];

            *root << vSlot().autoHeight()[notifCard];
        }

        // ====================================================================
        // Tab 1: Scene Doctor (Fix My FPS)
        // ====================================================================
        if (state->ActiveTab == SceneDoctorTab::Doctor) {
            auto& diag = PerformanceDiagnosticsManager::Get();
            uint32_t crits = diag.GetCriticalCount();
            uint32_t warns = diag.GetWarningCount();
            int score = std::max(0, 100 - static_cast<int>(crits) * 25 - static_cast<int>(warns) * 8);

            glm::vec4 scoreColor = (score >= 90) ? glm::vec4(0.20f, 0.85f, 0.45f, 1.0f) :
                                   (score >= 60) ? glm::vec4(0.95f, 0.75f, 0.20f, 1.0f) :
                                                   glm::vec4(0.95f, 0.25f, 0.25f, 1.0f);

            std::string scoreRating = (score >= 90) ? "EXCELLENT" : (score >= 60) ? "NEEDS ATTENTION" : "CRITICAL BOTTLENECK";

            // Master Action Box
            auto masterCardBox = SNew(SVerticalBox).spacing(10);

            auto masterTopRow = SNew(SHorizontalBox).spacing(12).vCenter();

            // Score Pill
            auto scoreBox = SNew(SVerticalBox).spacing(2);
            scoreBox->addSlot(
                SNew(STextBlock).text(std::to_string(score) + " / 100").fontSize(18).bold().color(scoreColor)
            ).autoHeight();
            scoreBox->addSlot(
                SNew(STextBlock).text(scoreRating).fontSize(10).bold().color(scoreColor)
            ).autoHeight();

            auto scorePill = SNew(SBorder)
                .backgroundColor(glm::vec4(scoreColor.r * 0.15f, scoreColor.g * 0.15f, scoreColor.b * 0.15f, 1.0f))
                .borderColor(scoreColor)
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .p(10)
                [scoreBox];

            masterTopRow->addSlot(scorePill).autoWidth().vCenter();

            // Overview text
            auto overviewCol = SNew(SVerticalBox).spacing(3);
            overviewCol->addSlot(
                SNew(STextBlock).text("Scene Health & Bottleneck Diagnosis").fontSize(13).bold().color(glm::vec4(1.0f))
            ).autoHeight();

            std::string issuesSummary = "Found " + std::to_string(diag.GetTotalAlertCount()) + " issues (" +
                                        std::to_string(crits) + " critical, " + std::to_string(warns) + " warnings).";
            overviewCol->addSlot(
                SNew(STextBlock).text(issuesSummary).fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.75f, 1.0f))
            ).autoHeight();

            masterTopRow->addSlot(overviewCol).fill().vCenter();

            // Buttons: [ ⚡ Fix My FPS ] & [ 🔍 Rescan Scene ]
            auto btnsCol = SNew(SHorizontalBox).spacing(8).vCenter();

            auto fixMyFpsContent = SNew(SHorizontalBox).spacing(6).vCenter();
            fixMyFpsContent->addSlot(SNew(SIcon).iconName("zap").size(15.0f).color(glm::vec4(1.0f))).autoWidth().vCenter();
            fixMyFpsContent->addSlot(SNew(STextBlock).text("⚡ Fix My FPS (Auto-Fix All)").fontSize(12).bold().color(glm::vec4(1.0f))).autoWidth().vCenter();

            auto fixMyFpsBtn = SNew(SButton)
                .padding(12, 8)
                .color(glm::vec4(0.12f, 0.58f, 0.38f, 1.0f)) // Emerald
                .onClicked([state]() {
                    auto& sm = Application::Get().GetSceneManager();
                    uint32_t resolved = PerformanceDiagnosticsManager::Get().FixAllFPSIssues(sm);
                    state->StatusMessage = "⚡ Auto-fixed " + std::to_string(resolved) + " scene performance bottlenecks!";
                    state->StatusIsError = false;
                    Refresh(state);
                })
                [fixMyFpsContent];

            auto rescanContent = SNew(SHorizontalBox).spacing(6).vCenter();
            rescanContent->addSlot(SNew(SIcon).iconName("refresh-cw").size(13.0f).color(glm::vec4(1.0f))).autoWidth().vCenter();
            rescanContent->addSlot(SNew(STextBlock).text("Rescan Scene").fontSize(11).color(glm::vec4(1.0f))).autoWidth().vCenter();

            auto rescanBtn = SNew(SButton)
                .padding(10, 8)
                .color(glm::vec4(0.22f, 0.22f, 0.26f, 1.0f))
                .onClicked([state]() {
                    auto& sm = Application::Get().GetSceneManager();
                    PerformanceDiagnosticsManager::Get().RunDiagnostics(sm);
                    state->StatusMessage = "🔍 Scene re-scanned successfully.";
                    state->StatusIsError = false;
                    Refresh(state);
                })
                [rescanContent];

            btnsCol->addSlot(fixMyFpsBtn).autoWidth().vCenter();
            btnsCol->addSlot(rescanBtn).autoWidth().vCenter();

            masterTopRow->addSlot(btnsCol).autoWidth().vCenter();

            *masterCardBox << vSlot().autoHeight()[masterTopRow];

            auto masterBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.14f, 0.15f, 0.18f, 1.0f))
                .borderColor(glm::vec4(0.28f, 0.30f, 0.36f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .p(10)
                [masterCardBox];

            *root << vSlot().autoHeight()[masterBorder];

            // List of Detected Issues
            auto issuesScrollBox = SNew(SVerticalBox).spacing(8);
            const auto alerts = diag.GetAlerts();

            if (alerts.empty()) {
                auto emptyBox = SNew(SVerticalBox).spacing(4).hCenter();
                emptyBox->addSlot(
                    SNew(STextBlock).text("🎉 No Performance Bottlenecks Detected!").fontSize(14).bold().color(glm::vec4(0.3f, 0.9f, 0.5f, 1.0f))
                ).autoHeight();
                emptyBox->addSlot(
                    SNew(STextBlock).text("Your scene geometry, shadow lights, materials, and textures are running cleanly within performance budget.").fontSize(11).color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f))
                ).autoHeight();

                auto emptyCard = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.10f, 0.12f, 0.11f, 1.0f))
                    .borderColor(glm::vec4(0.18f, 0.35f, 0.22f, 1.0f))
                    .borderThickness(1.0f)
                    .cornerRadius(6.0f)
                    .p(20)
                    [emptyBox];

                *issuesScrollBox << vSlot().autoHeight()[emptyCard];
            } else {
                for (const auto& alert : alerts) {
                    auto cardBox = SNew(SVerticalBox).spacing(6);

                    // Alert Header Row: [Severity Badge] [Category] Title
                    auto cardHeaderRow = SNew(SHorizontalBox).spacing(8).vCenter();

                    glm::vec4 sevColor = (alert.Severity == DiagnosticSeverity::Critical) ? glm::vec4(0.95f, 0.25f, 0.25f, 1.0f) :
                                         (alert.Severity == DiagnosticSeverity::Warning)  ? glm::vec4(0.95f, 0.70f, 0.20f, 1.0f) :
                                                                                            glm::vec4(0.25f, 0.65f, 0.95f, 1.0f);

                    std::string sevName = (alert.Severity == DiagnosticSeverity::Critical) ? "CRITICAL" :
                                          (alert.Severity == DiagnosticSeverity::Warning)  ? "WARNING" : "OPTIMIZATION";

                    auto sevPill = SNew(SBorder)
                        .backgroundColor(glm::vec4(sevColor.r * 0.2f, sevColor.g * 0.2f, sevColor.b * 0.2f, 1.0f))
                        .cornerRadius(3.0f)
                        .p(5, 2)
                        [
                            SNew(STextBlock).text(sevName).fontSize(9).bold().color(sevColor)
                        ];

                    std::string catName = "GENERAL";
                    switch (alert.Category) {
                        case DiagnosticCategory::Mesh: catName = "MESH"; break;
                        case DiagnosticCategory::Lighting: catName = "LIGHTING"; break;
                        case DiagnosticCategory::Texture: catName = "TEXTURE"; break;
                        case DiagnosticCategory::Blueprint: catName = "BLUEPRINT"; break;
                        case DiagnosticCategory::Physics: catName = "PHYSICS"; break;
                        case DiagnosticCategory::Memory: catName = "MEMORY"; break;
                    }

                    auto catPill = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.18f, 0.19f, 0.22f, 1.0f))
                        .cornerRadius(3.0f)
                        .p(6, 2)
                        [
                            SNew(STextBlock).text(catName).fontSize(11.0f).color(glm::vec4(0.7f, 0.75f, 0.8f, 1.0f))
                        ];

                    cardHeaderRow->addSlot(sevPill).autoWidth().vCenter();
                    cardHeaderRow->addSlot(catPill).autoWidth().vCenter();
                    cardHeaderRow->addSlot(
                        SNew(STextBlock).text(alert.Title).fontSize(13.5f).bold().color(glm::vec4(0.95f, 0.95f, 0.98f, 1.0f))
                    ).fill().vCenter();

                    *cardBox << vSlot().autoHeight()[cardHeaderRow];

                    // Message
                    *cardBox << vSlot().autoHeight()[
                        SNew(STextBlock).text(alert.Message).fontSize(12.5f).color(glm::vec4(0.80f, 0.80f, 0.85f, 1.0f)).autoWrap(true).wrapWidth(650.0f)
                    ];

                    // Suggested Fix + Action Button Row
                    auto fixRow = SNew(SHorizontalBox).spacing(8).vCenter();
                    auto fixCol = SNew(SVerticalBox).spacing(2);
                    fixCol->addSlot(
                        SNew(STextBlock).text("💡 Suggested Fix: " + alert.SuggestedFix).fontSize(12.0f).color(glm::vec4(0.35f, 0.75f, 0.85f, 1.0f)).autoWrap(true).wrapWidth(500.0f)
                    ).autoHeight();

                    fixRow->addSlot(fixCol).fill().vCenter();

                    if (alert.HasFixAction) {
                        std::string actionLabel = alert.FixActionLabel.empty() ? "Auto-Fix" : alert.FixActionLabel;
                        std::string alertId = alert.Id;

                        auto actionBtnContent = SNew(SHorizontalBox).spacing(5).vCenter();
                        actionBtnContent->addSlot(SNew(SIcon).iconName("wrench").size(13.0f).color(glm::vec4(1.0f))).autoWidth().vCenter();
                        actionBtnContent->addSlot(SNew(STextBlock).text(actionLabel).fontSize(12.0f).bold().color(glm::vec4(1.0f))).autoWidth().vCenter();

                        auto fixBtn = SNew(SButton)
                            .padding(10, 6)
                            .color(glm::vec4(0.18f, 0.45f, 0.78f, 1.0f)) // Blue accent
                            .onClicked([state, alertId, actionLabel]() {
                                auto& sm = Application::Get().GetSceneManager();
                                bool ok = PerformanceDiagnosticsManager::Get().ExecuteFix(alertId, sm);
                                if (ok) {
                                    state->StatusMessage = "✅ Successfully applied: " + actionLabel;
                                    state->StatusIsError = false;
                                } else {
                                    state->StatusMessage = "⚠️ Could not auto-apply fix for: " + actionLabel;
                                    state->StatusIsError = true;
                                }
                                PerformanceDiagnosticsManager::Get().RunDiagnostics(sm);
                                Refresh(state);
                            })
                            [actionBtnContent];

                        fixRow->addSlot(fixBtn).autoWidth().vCenter();
                    }

                    *cardBox << vSlot().autoHeight()[fixRow];

                    auto alertBorder = SNew(SBorder)
                        .backgroundColor(glm::vec4(0.11f, 0.11f, 0.13f, 1.0f))
                        .borderColor(glm::vec4(0.22f, 0.22f, 0.26f, 1.0f))
                        .borderThickness(1.0f)
                        .cornerRadius(5.0f)
                        .p(8)
                        [cardBox];

                    *issuesScrollBox << vSlot().autoHeight()[alertBorder];
                }
            }

            *root << vSlot().fill()[issuesScrollBox];
        }

        // ====================================================================
        // Tab 2: GPU Hardware Profiler (Real GL_TIME_ELAPSED Timers)
        // ====================================================================
        else if (state->ActiveTab == SceneDoctorTab::GPUProfiler) {
            auto& profiler = GPUProfiler::Get();
            float totalGpuMs = profiler.GetTotalGPUTimeMs();
            int fpsEstimate = (totalGpuMs > 0.05f) ? static_cast<int>(1000.0f / totalGpuMs) : 0;
            const auto passes = profiler.GetPasses();

            // GPU Overview Summary Card
            auto gpuOverviewBox = SNew(SVerticalBox).spacing(8);
            auto gpuHeaderRow = SNew(SHorizontalBox).spacing(12).vCenter();

            // Total GPU Time Pill
            glm::vec4 gpuTimeColor = (totalGpuMs <= 8.33f) ? glm::vec4(0.20f, 0.85f, 0.45f, 1.0f) :
                                     (totalGpuMs <= 16.67f) ? glm::vec4(0.40f, 0.75f, 0.95f, 1.0f) :
                                     (totalGpuMs <= 33.33f) ? glm::vec4(0.95f, 0.70f, 0.20f, 1.0f) :
                                                              glm::vec4(0.95f, 0.25f, 0.25f, 1.0f);

            std::stringstream ssTime;
            ssTime << std::fixed << std::setprecision(2) << totalGpuMs << " ms";

            auto gpuTimeBox = SNew(SVerticalBox).spacing(2);
            gpuTimeBox->addSlot(
                SNew(STextBlock).text(ssTime.str()).fontSize(18).bold().color(gpuTimeColor)
            ).autoHeight();
            gpuTimeBox->addSlot(
                SNew(STextBlock).text(std::to_string(fpsEstimate) + " FPS (GPU Bound Limit)").fontSize(10).bold().color(gpuTimeColor)
            ).autoHeight();

            auto timePill = SNew(SBorder)
                .backgroundColor(glm::vec4(gpuTimeColor.r * 0.15f, gpuTimeColor.g * 0.15f, gpuTimeColor.b * 0.15f, 1.0f))
                .borderColor(gpuTimeColor)
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .p(10)
                [gpuTimeBox];

            gpuHeaderRow->addSlot(timePill).autoWidth().vCenter();

            // Details Col
            auto gpuDetailsCol = SNew(SVerticalBox).spacing(3);
            gpuDetailsCol->addSlot(
                SNew(STextBlock).text("Hardware GPU Pass Timers (GL_TIME_ELAPSED)").fontSize(13).bold().color(glm::vec4(1.0f))
            ).autoHeight();
            gpuDetailsCol->addSlot(
                SNew(STextBlock).text("Double-buffered hardware timestamp queries measuring actual GPU execution times per render pass without CPU pipeline stalls.").fontSize(11).color(glm::vec4(0.68f, 0.68f, 0.72f, 1.0f))
            ).autoHeight();

            gpuHeaderRow->addSlot(gpuDetailsCol).fill().vCenter();

            // Button: [ 📊 Export Chrome Tracing JSON ]
            auto exportTraceContent = SNew(SHorizontalBox).spacing(6).vCenter();
            exportTraceContent->addSlot(SNew(SIcon).iconName("download").size(14.0f).color(glm::vec4(1.0f))).autoWidth().vCenter();
            exportTraceContent->addSlot(SNew(STextBlock).text("Export Chrome Tracing (JSON)").fontSize(11).bold().color(glm::vec4(1.0f))).autoWidth().vCenter();

            auto exportTraceBtn = SNew(SButton)
                .padding(10, 8)
                .color(glm::vec4(0.20f, 0.45f, 0.75f, 1.0f))
                .onClicked([state]() {
                    std::filesystem::create_directories("Saved/Profiling");
                    std::string path = "Saved/Profiling/gpu_trace.json";
                    bool ok = GPUProfiler::Get().ExportChromeTracing(path);
                    if (ok) {
                        state->StatusMessage = "📊 Successfully exported trace: " + path + " (Open in chrome://tracing or ui.perfetto.dev)";
                        state->StatusIsError = false;
                    } else {
                        state->StatusMessage = "❌ Failed to export chrome tracing JSON";
                        state->StatusIsError = true;
                    }
                    Refresh(state);
                })
                [exportTraceContent];

            gpuHeaderRow->addSlot(exportTraceBtn).autoWidth().vCenter();

            *gpuOverviewBox << vSlot().autoHeight()[gpuHeaderRow];

            auto gpuOverviewBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.13f, 0.14f, 0.17f, 1.0f))
                .borderColor(glm::vec4(0.25f, 0.27f, 0.32f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .p(10)
                [gpuOverviewBox];

            *root << vSlot().autoHeight()[gpuOverviewBorder];

            // Render Passes Breakdown Table
            auto passesContainer = SNew(SVerticalBox).spacing(6);

            // Table Header Row
            auto tblHeader = SNew(SHorizontalBox).spacing(16).vCenter();
            tblHeader->addSlot(SNew(STextBlock).text("RENDER PASS").fontSize(11).bold().color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f))).autoWidth();
            tblHeader->addSlot(SNew(STextBlock).text("TIME (MS)").fontSize(11).bold().color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f))).autoWidth();
            tblHeader->addSlot(SNew(STextBlock).text("% FRAME").fontSize(11).bold().color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f))).autoWidth();
            tblHeader->addSlot(SNew(STextBlock).text("TIMELINE SHARE").fontSize(11).bold().color(glm::vec4(0.6f, 0.6f, 0.65f, 1.0f))).fill();

            *passesContainer << vSlot().autoHeight()[
                SNew(SBorder).backgroundColor(glm::vec4(0.11f, 0.11f, 0.14f, 1.0f)).cornerRadius(3.0f).p(8, 4)[tblHeader]
            ];

            for (const auto& pass : passes) {
                float pct = (totalGpuMs > 0.001f) ? (pass.TimeMs / totalGpuMs) * 100.0f : 0.0f;
                pct = std::clamp(pct, 0.0f, 100.0f);

                glm::vec4 passColor = (pass.TimeMs < 1.0f) ? glm::vec4(0.20f, 0.75f, 0.45f, 1.0f) :
                                      (pass.TimeMs < 2.5f) ? glm::vec4(0.90f, 0.70f, 0.20f, 1.0f) :
                                                             glm::vec4(0.95f, 0.30f, 0.25f, 1.0f);

                auto row = SNew(SHorizontalBox).spacing(16).vCenter();

                // Pass name
                row->addSlot(
                    SNew(STextBlock).text(pass.Name).fontSize(11).bold().color(glm::vec4(0.9f, 0.9f, 0.95f, 1.0f))
                ).autoWidth().vCenter();

                // Milliseconds
                std::stringstream ssMs;
                ssMs << std::fixed << std::setprecision(2) << pass.TimeMs << " ms";
                row->addSlot(
                    SNew(STextBlock).text(ssMs.str()).fontSize(11).bold().color(passColor)
                ).autoWidth().vCenter();

                // Percentage
                std::stringstream ssPct;
                ssPct << std::fixed << std::setprecision(1) << pct << "%";
                row->addSlot(
                    SNew(STextBlock).text(ssPct.str()).fontSize(11).color(glm::vec4(0.75f, 0.75f, 0.8f, 1.0f))
                ).autoWidth().vCenter();

                // Progress Bar showing percentage
                auto barBg = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.16f, 0.16f, 0.19f, 1.0f))
                    .cornerRadius(2.0f)
                    .p(1);

                auto barFill = SNew(SBorder)
                    .backgroundColor(passColor)
                    .cornerRadius(2.0f)
                    .p(4);

                auto barBox = SNew(SHorizontalBox);
                barBox->addSlot(barFill).fill(pct);
                if (pct < 99.9f) {
                    barBox->addSlot(SNew(SSpacer)).fill(100.0f - pct);
                }
                barBg->setContent(barBox);

                row->addSlot(barBg).fill().vCenter();

                auto passCard = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f))
                    .borderColor(glm::vec4(0.20f, 0.20f, 0.24f, 1.0f))
                    .borderThickness(1.0f)
                    .cornerRadius(4.0f)
                    .p(8, 6)
                    [row];

                *passesContainer << vSlot().autoHeight()[passCard];
            }

            *root << vSlot().fill()[passesContainer];
        }

        // ====================================================================
        // Tab 3: VRAM Memory Breakdown
        // ====================================================================
        else if (state->ActiveTab == SceneDoctorTab::VRAM) {
            auto breakdown = GPUProfiler::Get().GetVRAMBreakdown();

            double texMb = static_cast<double>(breakdown.TexturesBytes) / (1024.0 * 1024.0);
            double meshMb = static_cast<double>(breakdown.MeshesBytes) / (1024.0 * 1024.0);
            double rtMb = static_cast<double>(breakdown.RenderTargetsBytes) / (1024.0 * 1024.0);
            double totalMb = static_cast<double>(breakdown.TotalVRAMBytes) / (1024.0 * 1024.0);
            double dedicatedMb = static_cast<double>(breakdown.DedicatedVRAMBytes) / (1024.0 * 1024.0);

            float usagePct = (dedicatedMb > 0.0) ? static_cast<float>((totalMb / dedicatedMb) * 100.0) : 0.0f;

            // Total VRAM Card
            auto totalVramBox = SNew(SVerticalBox).spacing(8);

            auto vramTitleRow = SNew(SHorizontalBox).spacing(10).vCenter();
            vramTitleRow->addSlot(
                SNew(STextBlock).text("Total GPU Dedicated VRAM Allocation").fontSize(13).bold().color(glm::vec4(1.0f))
            ).fill().vCenter();

            std::stringstream ssVramUsage;
            ssVramUsage << std::fixed << std::setprecision(1) << (totalMb / 1024.0) << " GB / " << (dedicatedMb / 1024.0) << " GB (" << std::setprecision(1) << usagePct << "%)";

            vramTitleRow->addSlot(
                SNew(STextBlock).text(ssVramUsage.str()).fontSize(12).bold().color(glm::vec4(0.4f, 0.85f, 1.0f, 1.0f))
            ).autoWidth().vCenter();

            *totalVramBox << vSlot().autoHeight()[vramTitleRow];

            // Progress bar
            auto vramBarBg = SNew(SBorder).backgroundColor(glm::vec4(0.15f, 0.15f, 0.18f, 1.0f)).cornerRadius(3.0f).p(1);
            auto vramFill = SNew(SHorizontalBox);

            float texPct = (dedicatedMb > 0.0) ? static_cast<float>((texMb / dedicatedMb) * 100.0) : 0.0f;
            float meshPct = (dedicatedMb > 0.0) ? static_cast<float>((meshMb / dedicatedMb) * 100.0) : 0.0f;
            float rtPct = (dedicatedMb > 0.0) ? static_cast<float>((rtMb / dedicatedMb) * 100.0) : 0.0f;
            float freePct = std::max(0.0f, 100.0f - (texPct + meshPct + rtPct));

            if (texPct > 0.1f) {
                vramFill->addSlot(SNew(SBorder).backgroundColor(glm::vec4(0.18f, 0.58f, 0.95f, 1.0f)).cornerRadius(2.0f).p(6)).fill(texPct);
            }
            if (meshPct > 0.1f) {
                vramFill->addSlot(SNew(SBorder).backgroundColor(glm::vec4(0.20f, 0.78f, 0.45f, 1.0f)).cornerRadius(2.0f).p(6)).fill(meshPct);
            }
            if (rtPct > 0.1f) {
                vramFill->addSlot(SNew(SBorder).backgroundColor(glm::vec4(0.95f, 0.65f, 0.20f, 1.0f)).cornerRadius(2.0f).p(6)).fill(rtPct);
            }
            if (freePct > 0.1f) {
                vramFill->addSlot(SNew(SSpacer)).fill(freePct);
            }
            vramBarBg->setContent(vramFill);

            *totalVramBox << vSlot().autoHeight()[vramBarBg];

            auto totalVramBorder = SNew(SBorder)
                .backgroundColor(glm::vec4(0.13f, 0.14f, 0.17f, 1.0f))
                .borderColor(glm::vec4(0.24f, 0.26f, 0.30f, 1.0f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .p(10)
                [totalVramBox];

            *root << vSlot().autoHeight()[totalVramBorder];

            // Category Cards Stack: Textures, Meshes, Render Targets
            auto categoriesBox = SNew(SVerticalBox).spacing(8);

            auto makeCategoryCard = [](const std::string& icon, const std::string& name, double mb, glm::vec4 accentColor, const std::string& desc) {
                auto catBox = SNew(SVerticalBox).spacing(6);

                auto catTop = SNew(SHorizontalBox).spacing(8).vCenter();
                catTop->addSlot(SNew(SIcon).iconName(icon).size(18.0f).color(accentColor)).autoWidth().vCenter();
                catTop->addSlot(SNew(STextBlock).text(name).fontSize(12).bold().color(glm::vec4(1.0f))).fill().vCenter();

                std::stringstream ssMb;
                ssMb << std::fixed << std::setprecision(1) << mb << " MB";
                catTop->addSlot(SNew(STextBlock).text(ssMb.str()).fontSize(13).bold().color(accentColor)).autoWidth().vCenter();

                *catBox << vSlot().autoHeight()[catTop];
                *catBox << vSlot().autoHeight()[
                    SNew(STextBlock).text(desc).fontSize(11).color(glm::vec4(0.7f, 0.7f, 0.75f, 1.0f))
                ];

                return SNew(SBorder)
                    .backgroundColor(glm::vec4(0.12f, 0.12f, 0.14f, 1.0f))
                    .borderColor(glm::vec4(0.22f, 0.22f, 0.26f, 1.0f))
                    .borderThickness(1.0f)
                    .cornerRadius(5.0f)
                    .p(10)
                    [catBox];
            };

            categoriesBox->addSlot(makeCategoryCard("image", "Textures VRAM", texMb, glm::vec4(0.18f, 0.58f, 0.95f, 1.0f),
                "Active 2D textures, normal maps, roughness/metallic maps, UI icons, and skybox cubemaps loaded into GPU video memory.")).autoHeight();

            categoriesBox->addSlot(makeCategoryCard("box", "Meshes & Geometry (VBO / EBO)", meshMb, glm::vec4(0.20f, 0.78f, 0.45f, 1.0f),
                "Vertex buffer objects, index buffers, skeletal skinning weights, and collision mesh vertex allocations residing in GPU memory.")).autoHeight();

            categoriesBox->addSlot(makeCategoryCard("layers", "Render Targets & Framebuffers", rtMb, glm::vec4(0.95f, 0.65f, 0.20f, 1.0f),
                "GBuffer attachments (Albedo, Normal, Position, ORM), Shadow CSM cascaded depth textures, SSAO, SSGI, SSR, and Post-Process ping-pong buffers.")).autoHeight();

            *root << vSlot().fill()[categoriesBox];
        }

        auto mainBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 1.0f))
            .p(10)
            [root];

        state->MainContainer = mainBorder.widget;
        return mainBorder.widget;
    }

    void SceneDoctorPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        if (!editor) return;

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "SceneDoctor";
        if (auto existing = mainNode->findTabById(tabId)) {
            if (!s_PanelState) {
                s_PanelState = std::make_shared<State>();
            }
            existing->content(Build(s_PanelState, editor));
            mainNode->addTab(existing, true);
            return;
        }

        if (!s_PanelState) {
            s_PanelState = std::make_shared<State>();
        }

        auto content = Build(s_PanelState, editor);
        auto tab = SNew(SDockTab).tabId(tabId).title("Scene Doctor & GPU Profiler").content(content).widget;
        mainNode->addTab(tab);
    }

}
