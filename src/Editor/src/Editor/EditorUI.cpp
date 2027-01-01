#include "EditorApp.h"
#include "EditorUI.h"
#include "Engivix/Core/Plugin.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SNumberField.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SColorPicker.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenuBar.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "EngivixUI/Runtime/Widgets/Window/SPopup.h"
#include "EngivixUI/Runtime/Widgets/Visual/SToast.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "EngivixUI/Runtime/Widgets/Feedback/SProgressBar.h"
#include "EngivixUI/Runtime/Managers/PopupManager.h"
#include "EngivixUI/Runtime/Managers/IconLibrary.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "Engivix/Renderer/GraphicsAPI.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockSpace.h"
#include "EngivixUI/Editor/Widgets/Docking/FTabManager.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockingTabWell.h"

#include "Engivix/Application.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/SceneEvents.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Renderer2D.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/PerformanceDiagnosticsManager.h"
#include "Engivix/EditorSupport/AutoSaveManager.h"
#include "Engivix/Core/TaskScheduler.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIPipelineCache.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"

#include "Editor/LevelViewport/Gizmo/Gizmo.h"
#include "Editor/EditorCamera.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Editor/Viewport/LevelViewportClient.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Engivix/Scene/SceneCommands.h"

#include "Engivix/Scripting/ScriptEngine.h"
#include "Engivix/Scene/ScriptableEntity.h"

#include "Engivix/Core/AssetManager.h"
#include "NativeDialogs.h"
#if defined(_WIN32)
#include <psapi.h>
#pragma comment(lib, "psapi.lib")
#endif
#include "Panels/OutlinerPanel/OutlinerPanel.h"
#include "Panels/PrimitivesPanel/PrimitivesPanel.h"
#include "Panels/MenuBarPanel/MenuBarPanel.h"
#include "Panels/SceneDoctorPanel/SceneDoctorPanel.h"
#include "Panels/DetailsPanel/DetailsPanel.h"
#include "Panels/DetailsPanel/DetailCustomizations.h"
#include "Panels/WorldSettingsPanel/WorldSettingsPanel.h"
#include "Panels/ViewportPanel/ViewportPanel.h"
#include "Panels/ContentBrowserPanel/ContentBrowserPanel.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Engivix/Core/VFS.h"

#include "Engivix/UI/UIEngine.h"
#include <filesystem>
#include <format>
#include <fstream>
#include <nlohmann/json.hpp>
#include "Panels/ProjectSettingsPanel/ProjectSettingsPanel.h"
#include "Panels/UIEditorPanel/UIEditorPanel.h"
#include "Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Panels/MaterialEditorPanel/MaterialEditorPanel.h"
#include "Panels/ScriptEditorPanel/ScriptEditorPanel.h"
#include "Panels/SkyBuilderPanel/SkyBuilderPanel.h"
#include "Panels/AssetGarbageCollectorPanel/AssetGarbageCollectorPanel.h"

namespace Engivix {

    struct BackgroundTaskStatusData {
        std::mutex Mutex;
        bool Active = false;
        std::string TaskName;
        float Progress = -1.0f;
    };
    static BackgroundTaskStatusData s_BackgroundTaskStatus;

    struct EditorEventListener {
        EditorUI* m_Editor;

        EditorEventListener(EditorUI* editor) : m_Editor(editor) {}

        void OnSceneLoaded(const SceneLoadedEvent& e) {
            auto& state = m_Editor->GetState();
            if (state.Selection) {
                state.Selection->SetSelection(entt::null);
            }
            if (auto title = state.ViewportTitle.lock()) {
                if (!e.LevelPath.empty()) {
                    title->text(std::filesystem::path(e.LevelPath).stem().string());
                } else {
                    const bool hasScene = Application::HasInstance() && Application::Get().GetActiveScene() != nullptr;
                    title->text(hasScene ? "Untitled*" : "No Level Loaded");
                }
            }
            OutlinerPanel::Refresh(m_Editor);
        }

        void OnEntityCreated(const EntityCreatedEvent& e) {
            OutlinerPanel::Refresh(m_Editor);
        }

        void OnEntityDestroyed(const EntityDestroyedEvent& e) {
            auto& state = m_Editor->GetState();
            if (state.Selection && state.Selection->GetPrimary() == e.Entity) {
                state.Selection->SetSelection(entt::null);
            }
            OutlinerPanel::Refresh(m_Editor);
        }
    };

    EditorUI::EditorUI() {
        m_EventListener = new EditorEventListener(this);
    }

    EditorUI::~EditorUI() {

        if (m_EventsSubscribed) {
            Application::Get().GetEventBus().Unsubscribe<SceneLoadedEvent, &EditorEventListener::OnSceneLoaded>(m_EventListener);
            Application::Get().GetEventBus().Unsubscribe<EntityCreatedEvent, &EditorEventListener::OnEntityCreated>(m_EventListener);
            Application::Get().GetEventBus().Unsubscribe<EntityDestroyedEvent, &EditorEventListener::OnEntityDestroyed>(m_EventListener);
            m_EventsSubscribed = false;
        }
        delete m_EventListener;
    }

    Ref<Engivix::UI::SContentBrowser> EditorUI::GetContentBrowser() const {
        return m_State.ContentBrowser.lock();
    }

    void EditorUI::ToggleContentDrawer() {
        using namespace Engivix::UI;
        auto existing = m_State.ContentDrawerPopup.lock();
        if (existing) {
            if (existing->isClosing()) {
                existing->cancelClosing();
            } else {
                existing->hide();
            }
            return;
        }

        auto contentBrowser = ContentBrowserPanel::Build(this, m_State.ProjectPath);
        auto drawerContent = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(glm::vec4(0.25f, 0.25f, 0.25f, 1.0f))
            .borderThickness(1.0f)
            .padding(8)
            .content(contentBrowser);

        auto popup = SNew(SPopup)
            .content(drawerContent);
        popup->slideDirection(Engivix::UI::EPopupSlideDirection::Up);
        popup->draggableHeaderHeight(48.0f);
        popup->keepBackgroundInInitialPlace(true);
        popup->onDismiss([this]() {
            m_State.ContentDrawerPopup.reset();
        });
        m_State.ContentDrawerPopup = popup;

        float winWidth = (float)Application::Get().GetWindow().GetWidth();
        float winHeight = (float)Application::Get().GetWindow().GetHeight();

        float drawerWidth = 900.0f;
        float drawerHeight = 400.0f;

        popup->widthOverride(drawerWidth).heightOverride(drawerHeight);

        PopupManager::get().addPopup(popup)
            .anchorWidget(m_State.ContentDrawerButton.lock())
            .anchorPoint({(winWidth - drawerWidth) / 2.0f, winHeight - 20.0f})
            .orientation(EPopupOrientation::Above)
            .autoFlip(false);
    }

    void EditorUI::ToggleDiagnosticsPopup() {
        using namespace Engivix::UI;
        auto existing = m_State.DiagnosticsPopup.lock();
        if (existing) {
            if (existing->isClosing()) {
                existing->cancelClosing();
            } else {
                existing->hide();
            }
            return;
        }

        auto widget = BuildDiagnosticsWidget();
        auto popup = SNew(SPopup).content(widget);
        popup->slideDirection(Engivix::UI::EPopupSlideDirection::Up);
        popup->draggableHeaderHeight(36.0f);
        popup->keepBackgroundInInitialPlace(true);
        popup->onDismiss([this]() {
            m_State.DiagnosticsPopup.reset();
        });
        m_State.DiagnosticsPopup = popup;

        float popupWidth = 660.0f;
        float popupHeight = 460.0f;
        popup->widthOverride(popupWidth).heightOverride(popupHeight);

        float winWidth = (float)Application::Get().GetWindow().GetWidth();
        float winHeight = (float)Application::Get().GetWindow().GetHeight();

        PopupManager::get().addPopup(popup)
            .anchorWidget(m_State.DiagnosticsButton.lock())
            .anchorPoint({winWidth - popupWidth - 16.0f, winHeight - 20.0f})
            .orientation(EPopupOrientation::Above)
            .autoFlip(false);
    }

    Ref<Engivix::UI::SWidget> EditorUI::BuildDiagnosticsWidget() {
        using namespace Engivix::UI;

        auto alerts = PerformanceDiagnosticsManager::Get().GetAlerts();
        uint32_t warnCount = PerformanceDiagnosticsManager::Get().GetWarningCount();
        uint32_t critCount = PerformanceDiagnosticsManager::Get().GetCriticalCount();

        auto listVBox = SNew(SVerticalBox).spacing(8.0f);

        if (alerts.empty()) {
            listVBox->addSlot()
                .autoHeight()
                .padding(32.0f)
                .content(
                    SNew(SVerticalBox).spacing(10.0f)
                    + vSlot().autoHeight().hCenter().content(
                        SNew(SImage).iconName("circle-check", 32).size(32.0f, 32.0f).color(glm::vec4(0.3f, 0.85f, 0.4f, 1.0f))
                    )
                    + vSlot().autoHeight().hCenter().content(
                        SNew(SLabel).text("No Performance Issues Detected").color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))
                    )
                    + vSlot().autoHeight().hCenter().content(
                        SNew(SLabel).text("Textures, meshes, and tick logic are running optimally.").color(glm::vec4(0.55f, 0.55f, 0.55f, 1.0f))
                    )
                );
        } else {
            for (const auto& alert : alerts) {
                glm::vec4 accentColor = (alert.Severity == DiagnosticSeverity::Critical) 
                    ? glm::vec4(1.0f, 0.35f, 0.35f, 1.0f) 
                    : glm::vec4(1.0f, 0.8f, 0.2f, 1.0f);
                std::string icon = (alert.Severity == DiagnosticSeverity::Critical) ? "alert-octagon" : "alert-triangle";

                auto cardVBox = SNew(SVerticalBox).spacing(6.0f);

                // Row 1: Header with Icon, Title, and Action button or Severity Badge
                auto headerRow = SNew(SHorizontalBox).spacing(8.0f);
                headerRow->addSlot().autoWidth().vCenter().content(
                    SNew(SImage).iconName(icon, 18).size(18.0f, 18.0f).color(accentColor)
                );
                headerRow->addSlot().fill().vCenter().content(
                    SNew(STextBlock).text(alert.Title).bold().fontSize(13.5f).color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
                );

                if (alert.EntityID != 0) {
                    const UUID targetUuid = alert.EntityID;
                    headerRow->addSlot().autoWidth().vCenter().content(
                        SNew(SButton)
                            .padding(10.0f, 5.0f)
                            .glass()
                            .tooltip("Jump to offending entity in Outliner & Details")
                            .onClicked([this, targetUuid]() {
                                if (auto scene = Application::Get().GetActiveScene()) {
                                    Entity ent = scene->FindEntityByUUID(targetUuid);
                                    if (ent.IsValid() && m_State.Selection) {
                                        m_State.Selection->SetSelection(ent.GetHandle());
                                        OutlinerPanel::Refresh(this);
                                        DetailsPanel::Refresh(this);
                                        if (auto popup = m_State.DiagnosticsPopup.lock()) {
                                            popup->hide();
                                            m_State.DiagnosticsPopup.reset();
                                        }
                                    } else {
                                        ShowNotification("Entity no longer exists in active scene.", 2);
                                    }
                                }
                            })
                            .content(
                                SNew(SHorizontalBox).spacing(4.0f)
                                + hSlot().autoWidth().vCenter().content(
                                    SNew(SImage).iconName("crosshair", 12).size(12.0f, 12.0f).color(glm::vec4(0.85f, 0.90f, 0.98f, 1.0f))
                                )
                                + hSlot().autoWidth().vCenter().content(
                                    SNew(SLabel).text("Select").color(glm::vec4(0.85f, 0.90f, 0.98f, 1.0f))
                                )
                            )
                    );
                }

                if (alert.HasFixAction) {
                    std::string alertId = alert.Id;
                    std::string fixLabel = alert.FixActionLabel.empty() ? "Quick Fix" : alert.FixActionLabel;
                    headerRow->addSlot().autoWidth().vCenter().content(
                        SNew(SButton)
                            .padding(12.0f, 5.0f)
                            .glass()
                            .onClicked([this, alertId]() {
                                auto& sceneMgr = Application::Get().GetSceneManager();
                                if (PerformanceDiagnosticsManager::Get().ExecuteFix(alertId, sceneMgr)) {
                                    ShowNotification("Fixed: Performance issue resolved.", 1);
                                    if (auto popup = m_State.DiagnosticsPopup.lock()) {
                                        popup->content(BuildDiagnosticsWidget());
                                    }
                                }
                            })
                            .content(
                                SNew(SHorizontalBox).spacing(4.0f)
                                + hSlot().autoWidth().vCenter().content(
                                    SNew(SImage).iconName("wrench", 12).size(12.0f, 12.0f).color(glm::vec4(0.35f, 0.85f, 1.0f, 1.0f))
                                )
                                + hSlot().autoWidth().vCenter().content(
                                    SNew(SLabel).text(fixLabel).color(glm::vec4(0.35f, 0.85f, 1.0f, 1.0f))
                                )
                            )
                    );
                } else {
                    std::string sevText = (alert.Severity == DiagnosticSeverity::Critical) ? "CRITICAL" : "WARNING";
                    headerRow->addSlot().autoWidth().vCenter().content(
                        SNew(SLabel).text(sevText).color(accentColor)
                    );
                }

                cardVBox->addSlot().autoHeight().content(headerRow);

                // Row 2: Message (spans full card width, zero horizontal interference)
                cardVBox->addSlot().autoHeight().content(
                    SNew(STextBlock).text(alert.Message).color(accentColor).fontSize(13.0f).autoWrap(true).wrapWidth(560.0f)
                );

                // Row 3: Suggested Fix (spans full card width)
                if (!alert.SuggestedFix.empty()) {
                    cardVBox->addSlot().autoHeight().content(
                        SNew(STextBlock).text("Suggested Fix: " + alert.SuggestedFix).color(glm::vec4(0.65f, 0.65f, 0.65f, 1.0f)).fontSize(12.0f).autoWrap(true).wrapWidth(560.0f)
                    );
                }

                auto card = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.14f, 0.14f, 0.16f, 0.95f))
                    .borderColor(accentColor * 0.45f)
                    .borderThickness(1.0f)
                    .cornerRadius(6.0f)
                    .p(12.0f, 10.0f)
                    .content(cardVBox);

                listVBox->addSlot().autoHeight().content(card);
            }
        }

        auto header = SNew(SHorizontalBox).spacing(8.0f)
            + hSlot().autoWidth().vCenter().content(
                SNew(SImage).iconName("activity", 18).size(18.0f, 18.0f).color(glm::vec4(0.4f, 0.8f, 1.0f, 1.0f))
            )
            + hSlot().autoWidth().vCenter().content(
                SNew(SLabel).text("Performance Diagnostics").color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
            )
            + hSlot().fill().content(SNew(SSpacer))
            + hSlot().autoWidth().vCenter().content(
                SNew(SButton)
                    .padding(8.0f, 4.0f)
                    .glass()
                    .onClicked([this]() {
                        auto& sceneMgr = Application::Get().GetSceneManager();
                        PerformanceDiagnosticsManager::Get().RunDiagnostics(sceneMgr);
                        if (auto popup = m_State.DiagnosticsPopup.lock()) {
                            popup->content(BuildDiagnosticsWidget());
                        }
                    })
                    .content(
                        SNew(SHorizontalBox).spacing(4.0f)
                        + hSlot().autoWidth().vCenter().content(
                            SNew(SImage).iconName("refresh-cw", 12).size(12.0f, 12.0f).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))
                        )
                        + hSlot().autoWidth().vCenter().content(
                            SNew(SLabel).text("Scan Now").color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f))
                        )
                    )
            );

        auto scrollArea = SNew(SScrollBox).content(listVBox);

        std::string summaryText = std::to_string(alerts.size()) + " issue(s) detected (" + 
                                  std::to_string(warnCount) + " warnings, " + 
                                  std::to_string(critCount) + " critical)";
        const bool hasAnyAutoFix = std::any_of(alerts.begin(), alerts.end(), [](const auto& a) { return a.HasFixAction; });
        auto footer = SNew(SHorizontalBox).spacing(8.0f)
            + hSlot().fill().vCenter().content(
                SNew(SLabel).text(summaryText).color(glm::vec4(0.5f, 0.5f, 0.5f, 1.0f))
            );
        if (hasAnyAutoFix) {
            footer->addSlot().autoWidth().vCenter().content(
                SNew(SButton)
                    .padding(10.0f, 4.0f)
                    .glass()
                    .tooltip("Run all available automatic fixes")
                    .onClicked([this]() {
                        auto& sceneMgr = Application::Get().GetSceneManager();
                        uint32_t fixed = PerformanceDiagnosticsManager::Get().FixAllFPSIssues(sceneMgr);
                        PerformanceDiagnosticsManager::Get().RunDiagnostics(sceneMgr);
                        OutlinerPanel::Refresh(this);
                        DetailsPanel::Refresh(this);
                        ShowNotification(fixed > 0
                            ? ("Auto-Fix resolved " + std::to_string(fixed) + " issue(s).")
                            : "No automatic fixes were applied.", fixed > 0 ? 1 : 0);
                        if (auto popup = m_State.DiagnosticsPopup.lock()) {
                            popup->content(BuildDiagnosticsWidget());
                        }
                    })
                    .content(
                        SNew(SHorizontalBox).spacing(4.0f)
                        + hSlot().autoWidth().vCenter().content(
                            SNew(SImage).iconName("wrench", 12).size(12.0f, 12.0f).color(glm::vec4(0.35f, 0.92f, 0.58f, 1.0f))
                        )
                        + hSlot().autoWidth().vCenter().content(
                            SNew(SLabel).text("Fix All").color(glm::vec4(0.35f, 0.92f, 0.58f, 1.0f))
                        )
                    )
            );
        }
        footer->addSlot().autoWidth().vCenter().content(
                SNew(SButton)
                    .padding(8.0f, 4.0f)
                    .glass()
                    .onClicked([this]() {
                        if (auto popup = m_State.DiagnosticsPopup.lock()) {
                            popup->hide();
                            m_State.DiagnosticsPopup.reset();
                        }
                        SceneDoctorPanel::ShowInTab(this);
                    })
                    .content(
                        SNew(SHorizontalBox).spacing(4.0f)
                        + hSlot().autoWidth().vCenter().content(
                            SNew(SImage).iconName("activity", 12).size(12.0f, 12.0f).color(glm::vec4(0.4f, 0.8f, 1.0f, 1.0f))
                        )
                        + hSlot().autoWidth().vCenter().content(
                            SNew(SLabel).text("Open Scene Doctor").color(glm::vec4(0.4f, 0.8f, 1.0f, 1.0f))
                        )
                    )
            );

        return SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark * 0.95f)
            .borderColor(glm::vec4(0.3f, 0.3f, 0.3f, 1.0f))
            .borderThickness(1.0f)
            .cornerRadius(8.0f)
            .p(12.0f)
            .content(
                SNew(SVerticalBox).spacing(10.0f)
                + vSlot().autoHeight().content(header)
                + vSlot().fill().content(scrollArea)
                + vSlot().autoHeight().content(footer)
            );
    }

    static uint64_t GetCurrentProcessRAMBytes() {
#if defined(_WIN32)
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
            return pmc.WorkingSetSize;
        }
#endif
        return 512ULL * 1024ULL * 1024ULL;
    }

    void EditorUI::UpdateDiagnosticsStatusBar(float deltaTime) {
        // 1. Contextual Quick Tips (Left Side - only update when changed)
        if (auto tipsLabel = m_State.ToolTipsLabel.lock()) {
            std::shared_ptr<LevelViewportClient> levelClient = nullptr;
            if (auto vp = m_State.Viewport.lock()) {
                levelClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
            }

            const char* tip = "Viewport: Click to Select | F: Frame | Right-Click: Context Menu | Alt+LMB: Orbit";
            if (levelClient && levelClient->IsPiloting()) {
                tip = "Piloting Actor: WASD + RMB Look | Shift: Speed Up | Esc: Eject";
            } else if (m_State.Selection && m_State.Selection->HasSelection()) {
                if (m_State.ActiveGizmoMode == Engivix::UI::GizmoMode::Translate) {
                    tip = "Gizmo Translate: Drag Axis | Hold Shift: Move Camera with Object | Hold Alt: Duplicate | End: Snap to Ground";
                } else if (m_State.ActiveGizmoMode == Engivix::UI::GizmoMode::Rotate) {
                    tip = "Gizmo Rotate: Drag Ring | Hold Shift: Snapping (15°) | End: Snap to Ground";
                } else if (m_State.ActiveGizmoMode == Engivix::UI::GizmoMode::Scale) {
                    tip = "Gizmo Scale: Drag Cube | Hold Shift: Uniform Scale | End: Snap to Ground";
                }
            }
            static const char* s_LastTip = nullptr;
            if (s_LastTip != tip) {
                s_LastTip = tip;
                tipsLabel->text(std::string(tip));
            }
        }

        // 2. Dynamic Background Task & Shader Compilation Tracking (Every Frame for smooth progress & instant reactivity)
        bool hasBgTask = false;
        std::string bgTaskName = "Importing Assets / LODs...";
        float bgTaskProgress = -1.0f;
        {
            std::lock_guard<std::mutex> lock(s_BackgroundTaskStatus.Mutex);
            hasBgTask = s_BackgroundTaskStatus.Active;
            if (hasBgTask) {
                if (!s_BackgroundTaskStatus.TaskName.empty()) {
                    bgTaskName = s_BackgroundTaskStatus.TaskName;
                }
                bgTaskProgress = s_BackgroundTaskStatus.Progress;
            }
        }

        // Shader Compilation & Pipeline Cache Tracking
        auto& pipeCache = NVRHIPipelineCache::Get();
        size_t activeShaders = pipeCache.GetActiveShaderCompilationCount();
        uint32_t totalShadersCompiled = pipeCache.GetTotalShadersCompiled();

        static uint32_t s_LastReportedShadersCompiled = totalShadersCompiled;
        static bool s_WasCompilingShaders = false;
        static float s_CompletionHoldTimer = 0.0f;
        static std::string s_LastCompletedTaskName = "";

        bool isShaderCompiling = (activeShaders > 0);

        if (totalShadersCompiled > s_LastReportedShadersCompiled) {
            uint32_t count = totalShadersCompiled - s_LastReportedShadersCompiled;
            s_LastReportedShadersCompiled = totalShadersCompiled;
            s_CompletionHoldTimer = 2.0f;
            s_LastCompletedTaskName = (count > 1) 
                ? (std::to_string(count) + " shaders compiled")
                : "Shaders compiled successfully";

            // Surface UE-style Toast notification
            ShowNotification("Shaders compiled successfully", 1 /* Success */);

            // Invalidate active viewport so newly compiled material displays immediately
            if (auto vp = m_State.Viewport.lock()) {
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        } else if (s_WasCompilingShaders && !isShaderCompiling) {
            s_CompletionHoldTimer = 2.0f;
            s_LastCompletedTaskName = "Shaders compiled successfully";
            ShowNotification("Shaders compiled successfully", 1 /* Success */);
            if (auto vp = m_State.Viewport.lock()) {
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        }
        s_WasCompilingShaders = isShaderCompiling;

        if (s_CompletionHoldTimer > 0.0f) {
            s_CompletionHoldTimer -= deltaTime;
        }

        size_t queuedTasks = TaskScheduler::Get().GetQueuedTaskCount();
        size_t inFlightTasks = TaskScheduler::Get().GetInFlightTaskCount();
        bool hasScheduledTasks = (queuedTasks + inFlightTasks) > 0;
        bool isAssetLoading = AssetManager::IsAnyAssetLoading();

        bool showBackgroundWidget = isShaderCompiling || (s_CompletionHoldTimer > 0.0f) || hasBgTask || isAssetLoading || hasScheduledTasks;

        if (auto taskWidget = m_State.BackgroundTaskWidget.lock()) {
            if (showBackgroundWidget) {
                taskWidget->setVisibility(Engivix::UI::EVisibility::Visible);

                glm::vec4 labelColor = glm::vec4(0.55f, 0.82f, 1.0f, 1.0f); // Info blue

                if (isShaderCompiling) {
                    std::string curName = pipeCache.GetCurrentCompilingShaderName();
                    if (activeShaders > 1) {
                        bgTaskName = "Compiling Shaders (" + std::to_string(activeShaders) + ")...";
                    } else if (!curName.empty()) {
                        bgTaskName = "Compiling: " + curName + "...";
                    } else {
                        bgTaskName = "Compiling Shaders...";
                    }
                    bgTaskProgress = -1.0f;
                } else if (s_CompletionHoldTimer > 0.0f) {
                    bgTaskName = s_LastCompletedTaskName.empty() ? "Shaders compiled" : s_LastCompletedTaskName;
                    bgTaskProgress = 1.0f;
                    labelColor = glm::vec4(0.40f, 0.85f, 0.55f, 1.0f); // Success green
                } else if (hasBgTask) {
                    // Already set from s_BackgroundTaskStatus
                } else if (isAssetLoading) {
                    bgTaskName = "Loading Assets...";
                    bgTaskProgress = -1.0f;
                } else if (hasScheduledTasks) {
                    bgTaskName = "Processing Tasks (" + std::to_string(queuedTasks + inFlightTasks) + ")...";
                    bgTaskProgress = -1.0f;
                }

                if (auto pBar = m_State.BackgroundProgressBar.lock()) {
                    if (bgTaskProgress >= 0.0f) {
                        pBar->value(std::clamp(bgTaskProgress, 0.0f, 1.0f));
                    } else {
                        static float s_taskProg = 0.1f;
                        s_taskProg += deltaTime * 0.6f;
                        if (s_taskProg > 1.0f) s_taskProg = 0.1f;
                        pBar->value(s_taskProg);
                    }
                }

                if (auto taskLbl = m_State.BackgroundTaskLabel.lock()) {
                    taskLbl->text(bgTaskName);
                    taskLbl->color(labelColor);
                }
            } else {
                if (taskWidget->getVisibility() != Engivix::UI::EVisibility::Collapsed) {
                    taskWidget->setVisibility(Engivix::UI::EVisibility::Collapsed);
                }
            }
        }

        static float s_PerfAccumDelta = 0.0f;
        static float s_PerfAccumGpu = 0.0f;
        static uint32_t s_PerfSamples = 0;
        static float s_SmoothedFps = 60.0f;
        static float s_SmoothedMs = 16.6f;
        static float s_SmoothedGpu = 0.0f;

        s_PerfAccumDelta += deltaTime;
        float frameGpuMs = 0.0f;
        if (m_State.UseNVRHIViewport && m_State.NvrhiSceneRenderer) {
            frameGpuMs = m_State.NvrhiSceneRenderer->GetStats().gpuTimeMs;
        }
        if (frameGpuMs <= 0.001f) {
            frameGpuMs = GPUProfiler::Get().GetTotalGPUTimeMs();
        }
        s_PerfAccumGpu += frameGpuMs;
        s_PerfSamples++;

        m_State.PerformanceUpdateTimer += deltaTime;
        if (m_State.PerformanceUpdateTimer >= 0.35f) {
            float avgDelta = (s_PerfSamples > 0) ? (s_PerfAccumDelta / s_PerfSamples) : deltaTime;
            float avgGpu = (s_PerfSamples > 0) ? (s_PerfAccumGpu / s_PerfSamples) : frameGpuMs;
            s_PerfAccumDelta = 0.0f;
            s_PerfAccumGpu = 0.0f;
            s_PerfSamples = 0;
            m_State.PerformanceUpdateTimer = 0.0f;

            float curMs = avgDelta * 1000.0f;
            float curFps = (avgDelta > 0.0001f) ? (1.0f / avgDelta) : 60.0f;
            if (s_SmoothedGpu <= 0.001f) {
                s_SmoothedGpu = avgGpu;
                s_SmoothedMs = curMs;
                s_SmoothedFps = curFps;
            } else {
                s_SmoothedGpu = s_SmoothedGpu * 0.4f + avgGpu * 0.6f;
                s_SmoothedMs = s_SmoothedMs * 0.4f + curMs * 0.6f;
                s_SmoothedFps = s_SmoothedFps * 0.4f + curFps * 0.6f;
            }

            // 3. AutoSave Indicator (Center)
            auto& autoSave = AutoSaveManager::Get();
            bool isDirty = Application::Get().GetSceneManager().IsDirty();

            if (auto autoSaveLbl = m_State.AutoSaveStatusLabel.lock()) {
                if (isDirty) {
                    autoSaveLbl->text("Unsaved changes");
                    autoSaveLbl->color(glm::vec4(0.95f, 0.72f, 0.25f, 1.0f));
                } else {
                    std::string timeAgo = autoSave.GetFormattedTimeSinceLastSave();
                    autoSaveLbl->text(timeAgo);
                    autoSaveLbl->color(glm::vec4(0.40f, 0.85f, 0.55f, 1.0f));
                }
            }
            if (auto autoSaveIcon = m_State.AutoSaveIcon.lock()) {
                if (isDirty) {
                    autoSaveIcon->iconName("edit-3");
                    autoSaveIcon->color(glm::vec4(0.95f, 0.72f, 0.25f, 1.0f));
                } else {
                    autoSaveIcon->iconName("check");
                    autoSaveIcon->color(glm::vec4(0.40f, 0.85f, 0.55f, 1.0f));
                }
            }

            // 3. Performance Stats (Right): unified FrameStats (Frame / Game / UI / Wait / GPU / RAM / VRAM)
            if (auto statsLabel = m_State.PerformanceStatsLabel.lock()) {
                const FrameStats fs = GPUProfiler::Get().GetFrameStats();
                VRAMBreakdown vram = GPUProfiler::Get().GetVRAMBreakdown();
                uint64_t vramMB = vram.TotalVRAMBytes / (1024ULL * 1024ULL);
                uint64_t ramMB = GetCurrentProcessRAMBytes() / (1024ULL * 1024ULL);

                char buf[224];
#if defined(ENG_BUILD_DEBUG) || defined(_DEBUG) || !defined(NDEBUG)
                snprintf(buf, sizeof(buf), "[DEBUG] %.0f FPS (%.1f ms) | Game: %.1f UI: %.1f Wait: %.1f | GPU: %.1f ms | RAM: %llu MB | VRAM: %llu MB",
                         s_SmoothedFps, s_SmoothedMs, fs.GameMs, fs.RenderUIMs, fs.PresentMs, s_SmoothedGpu, ramMB, vramMB);
#else
                snprintf(buf, sizeof(buf), "%.0f FPS (%.1f ms) | Game: %.1f UI: %.1f Wait: %.1f | GPU: %.1f ms | RAM: %llu MB | VRAM: %llu MB",
                         s_SmoothedFps, s_SmoothedMs, fs.GameMs, fs.RenderUIMs, fs.PresentMs, s_SmoothedGpu, ramMB, vramMB);
#endif
                statsLabel->text(std::string(buf));
            }

            // 4. Scene Doctor Alert Badge (Right)
            auto& diag = PerformanceDiagnosticsManager::Get();
            uint32_t critCount = diag.GetCriticalCount();
            uint32_t warnCount = diag.GetWarningCount();

            if (auto diagLabel = m_State.DiagnosticsLabel.lock()) {
                if (critCount > 0) {
                    diagLabel->text(std::to_string(critCount) + " Critical");
                    diagLabel->color(glm::vec4(1.0f, 0.35f, 0.35f, 1.0f));
                } else if (warnCount > 0) {
                    diagLabel->text(std::to_string(warnCount) + (warnCount == 1 ? " Issue" : " Issues"));
                    diagLabel->color(glm::vec4(1.0f, 0.8f, 0.2f, 1.0f));
                } else {
                    diagLabel->text("Doctor: OK");
                    diagLabel->color(glm::vec4(0.5f, 0.9f, 0.5f, 1.0f));
                }
            }

            if (auto diagIcon = m_State.DiagnosticsIcon.lock()) {
                if (critCount > 0) {
                    diagIcon->iconName("alert-octagon");
                    diagIcon->color(glm::vec4(1.0f, 0.35f, 0.35f, 1.0f));
                } else if (warnCount > 0) {
                    diagIcon->iconName("alert-triangle");
                    diagIcon->color(glm::vec4(1.0f, 0.8f, 0.2f, 1.0f));
                } else {
                    diagIcon->iconName("check");
                    diagIcon->color(glm::vec4(0.3f, 0.85f, 0.4f, 1.0f));
                }
            }
        }
    }

    void EditorUI::RenderSelectionOutline(std::shared_ptr<Scene> scene, std::shared_ptr<Framebuffer> fb, const glm::mat4& view, const glm::mat4& proj) {
        if (!scene || !fb || !m_State.Selection || !m_State.Selection->HasSelection()) return;

        // 1. Collect all selected entities and their hierarchy children
        std::vector<int> selectedIDs;
        auto collectDescendants = [&](auto self, entt::entity e) -> void {
            if (e == entt::null || !scene->GetRegistry().valid(e)) return;
            selectedIDs.push_back((int)(uint32_t)e);
            if (scene->GetRegistry().all_of<RelationshipComponent>(e)) {
                const auto& rel = scene->GetRegistry().get<RelationshipComponent>(e);
                entt::entity child = rel.FirstChild;
                while (child != entt::null && scene->GetRegistry().valid(child)) {
                    self(self, child);
                    if (scene->GetRegistry().all_of<RelationshipComponent>(child)) {
                        child = scene->GetRegistry().get<RelationshipComponent>(child).NextSibling;
                    } else {
                        break;
                    }
                }
            }
        };

        for (auto selected : m_State.Selection->SelectedEntities) {
            if (scene->GetRegistry().valid(selected)) {
                collectDescendants(collectDescendants, selected);
            }
        }

        if (selectedIDs.empty()) return;
        std::sort(selectedIDs.begin(), selectedIDs.end());
        selectedIDs.erase(std::unique(selectedIDs.begin(), selectedIDs.end()), selectedIDs.end());

        // Check if any entity in selection has a MeshRendererComponent
        bool hasMesh = false;
        for (int id : selectedIDs) {
            entt::entity e = (entt::entity)(uint32_t)id;
            if (scene->GetRegistry().valid(e) && scene->GetRegistry().all_of<MeshRendererComponent>(e)) {
                hasMesh = true;
                break;
            }
        }
        if (!hasMesh) return;

        uint32_t width = fb->GetSpecification().Width;
        uint32_t height = fb->GetSpecification().Height;
        if (width == 0 || height == 0) return;

        // 2. Ensure mask framebuffer matches dimensions (with Depth buffer so meshes have proper self-occlusion)
        if (!m_SelectionMaskFB || 
            m_SelectionMaskFB->GetSpecification().Width != width || 
            m_SelectionMaskFB->GetSpecification().Height != height) 
        {
            FramebufferSpecification maskSpec;
            maskSpec.Width = width;
            maskSpec.Height = height;
            maskSpec.Attachments = { FramebufferTextureFormat::RGBA8, FramebufferTextureFormat::Depth };
            m_SelectionMaskFB = Framebuffer::Create(maskSpec);
        }


        // 4. Ensure shaders are loaded
        if (!m_SelectionSilhouetteShader) {
            if (std::filesystem::exists("assets/shaders/SelectionSilhouette.exsh")) {
                m_SelectionSilhouetteShader = AssetManager::GetShader(AssetManager::ImportAsset("assets/shaders/SelectionSilhouette.exsh"));
            }
            if (!m_SelectionSilhouetteShader) {
                const std::string vs = R"(#version 330 core
layout (location = 0) in vec3 a_Position;
uniform mat4 u_ViewProjection;
uniform mat4 u_Transform;
void main() {
    gl_Position = u_ViewProjection * u_Transform * vec4(a_Position, 1.0);
})";
                const std::string fs = R"(#version 330 core
layout (location = 0) out vec4 FragColor;
void main() {
    FragColor = vec4(1.0, 0.0, 0.0, 1.0);
})";
                m_SelectionSilhouetteShader = CreateRef<Shader>(vs, fs);
            }
        }

        if (!m_SelectionOutlineShader) {
            if (std::filesystem::exists("assets/shaders/SelectionOutline.exsh")) {
                m_SelectionOutlineShader = AssetManager::GetShader(AssetManager::ImportAsset("assets/shaders/SelectionOutline.exsh"));
            }
            if (!m_SelectionOutlineShader) {
                const std::string vs = R"(#version 330 core
layout (location = 0) in vec3 a_Position;
layout (location = 1) in vec2 a_TexCoord;
out vec2 v_TexCoord;
void main() {
    v_TexCoord = a_TexCoord;
    gl_Position = vec4(a_Position, 1.0);
})";
                const std::string fs = R"(#version 330 core
layout (location = 0) out vec4 FragColor;
in vec2 v_TexCoord;
uniform sampler2D u_MaskTexture;
uniform float u_OutlineWidth;
uniform vec4 u_VisibleColor;

void main() {
    ivec2 centerCoord = ivec2(gl_FragCoord.xy);
    float centerVis = texelFetch(u_MaskTexture, centerCoord, 0).r;

    if (centerVis > 0.5) {
        discard;
    }

    float maxRadius = u_OutlineWidth + 0.25;
    float minDist = 999.0;
    ivec2 size = textureSize(u_MaskTexture, 0);

    for (int y = -2; y <= 2; ++y) {
        for (int x = -2; x <= 2; ++x) {
            if (x == 0 && y == 0) continue;
            float d = length(vec2(float(x), float(y)));
            if (d > maxRadius) continue;

            ivec2 sampleCoord = centerCoord + ivec2(x, y);
            if (sampleCoord.x >= 0 && sampleCoord.x < size.x &&
                sampleCoord.y >= 0 && sampleCoord.y < size.y) {
                float s = texelFetch(u_MaskTexture, sampleCoord, 0).r;
                if (s > 0.5) {
                    minDist = min(minDist, d);
                }
            }
        }
    }

    if (minDist <= maxRadius) {
        float edge = clamp((maxRadius - minDist) * 1.5, 0.0, 1.0);
        FragColor = vec4(u_VisibleColor.rgb, u_VisibleColor.a * edge);
        return;
    }

    discard;
})";
                m_SelectionOutlineShader = CreateRef<Shader>(vs, fs);
            }
        }

        // 5. PASS 1: Render ONLY the selected entities into the mask framebuffer
        // This produces a pure, solid silhouette of the selected object with NO holes from other foreground objects!
        m_SelectionMaskFB->Bind();
        RenderCommand::SetViewport(0, 0, width, height);
        RenderCommand::SetClearColor(glm::vec4(0.0f, 0.0f, 0.0f, 0.0f));
        RenderCommand::Clear();
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Less);
        RenderCommand::SetBlend(false);
        RenderCommand::SetCullFace(false);

        m_SelectionSilhouetteShader->Bind();
        m_SelectionSilhouetteShader->SetMat4("u_ViewProjection", proj * view);

        for (int id : selectedIDs) {
            entt::entity e = (entt::entity)(uint32_t)id;
            if (!scene->GetRegistry().valid(e)) continue;
            if (scene->GetRegistry().all_of<MeshRendererComponent>(e)) {
                auto& mrc = scene->GetRegistry().get<MeshRendererComponent>(e);
                glm::mat4 modelTransform = scene->GetWorldTransform(e);
                m_SelectionSilhouetteShader->SetMat4("u_Transform", modelTransform);

                Ref<Mesh> mesh = mrc.MeshCached;
                if (!mesh && mrc.MeshData != 0) {
                    mesh = AssetManager::GetMesh(mrc.MeshData);
                    mrc.MeshCached = mesh;
                    mrc.MeshCachedLoaded = true;
                }
                if (!mesh) {
                    static Ref<Mesh> s_DefaultCube = Mesh::CreateCube();
                    mesh = s_DefaultCube;
                }
                if (mesh) {
                    mesh->Draw();
                }
            }
        }
        m_SelectionSilhouetteShader->Unbind();

        // 6. PASS 2: Post-Process Outline Composite onto target viewport framebuffer
        fb->Bind();
        RenderCommand::SetViewport(0, 0, width, height);

        // Make sure we only write to Color Attachment 0, NOT EntityID attachment 1
        GraphicsAPI::ColorMaski(0, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

        RenderCommand::SetBlend(true);
        RenderCommand::SetBlendFunc(EBlendFactor::SrcAlpha, EBlendFactor::OneMinusSrcAlpha);
        RenderCommand::SetDepthTest(false);
        RenderCommand::SetDepthMask(false);
        RenderCommand::SetCullFace(false);

        m_SelectionOutlineShader->Bind();
        GraphicsAPI::ActiveTexture(GL_TEXTURE0);
        GraphicsAPI::BindTexture(GL_TEXTURE_2D, m_SelectionMaskFB->GetColorAttachmentRendererID(0));
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        GraphicsAPI::TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        m_SelectionOutlineShader->SetInt("u_MaskTexture", 0);
        m_SelectionOutlineShader->SetFloat("u_OutlineWidth", 2.0f);
        m_SelectionOutlineShader->SetFloat4("u_VisibleColor", 1.0f, 0.6f, 0.0f, 1.0f);


        m_SelectionOutlineShader->Unbind();

        // 7. Restore default state
        RenderCommand::SetDepthTest(true);
        RenderCommand::SetDepthMask(true);
        RenderCommand::SetDepthFunc(ECompareFunction::Less);
        RenderCommand::SetBlend(false);
    }

    void EditorUI::RenderViewportOverlays(std::shared_ptr<Scene> scene, std::shared_ptr<Framebuffer> fb, const glm::mat4& view, const glm::mat4& proj) {
        if (!fb || m_State.UseNVRHIViewport) return;
        fb->Bind();

        // Editor overlays (light icons, selection highlight, gizmos) are purely visual
        // and must NOT write to the entity-ID picking attachment (index 1).
        // Blending on integer attachments is undefined behavior in OpenGL.
        GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

        glm::mat4 viewProj = proj * view;
        bool is3D = Application::Get().GetEngineMode() == EngineMode::Mode3D;

        if (is3D) {
            if (m_State.LightIcon) {
                Renderer2D::BeginScene(viewProj);
                auto pview = scene->GetRegistry().view<TransformComponent, PointLightComponent>();
                for (auto entity : pview) {
                    auto& transform = pview.get<TransformComponent>(entity);
                    auto& light = pview.get<PointLightComponent>(entity);
                    Renderer2D::DrawQuad(transform.Translation, { 0.5f, 0.5f }, m_State.LightIcon, glm::vec4(light.Color, 1.0f));
                }
                Renderer2D::EndScene();
            }
        } else {
            Renderer2D::BeginScene(viewProj);
            float gridSpacing = 1.0f;
            int gridRange = 50; 
            for (int i = -gridRange; i <= gridRange; ++i) {
                float pos = (float)i * gridSpacing;
                bool isMajor = (i % 5 == 0);
                glm::vec4 color = isMajor ? glm::vec4(0.25f, 0.25f, 0.25f, 1.0f) : glm::vec4(0.18f, 0.18f, 0.18f, 1.0f);
                Renderer2D::DrawQuad({pos, 0.0f}, {0.015f, (float)gridRange * 2.0f}, color);
                Renderer2D::DrawQuad({0.0f, pos}, {(float)gridRange * 2.0f, 0.015f}, color);
            }
            Renderer2D::DrawQuad({0.0f, 0.0f}, {0.025f, (float)gridRange * 2.0f}, {0.1f, 0.5f, 0.1f, 1.0f}); 
            Renderer2D::DrawQuad({0.0f, 0.0f}, {(float)gridRange * 2.0f, 0.025f}, {0.5f, 0.1f, 0.1f, 1.0f}); 
            Renderer2D::EndScene();
        }

        // Always draw 3D editor models and gizmos (Camera, Directional Light Sun, Point Light)
        if (is3D) {
            // Gather scene directional lights so editor overlays never overwrite scene lighting & CSM state
            std::vector<DirectionalLight> overlayLights;
            if (scene) {
                auto dirLightView = scene->GetRegistry().view<TransformComponent, DirectionalLightComponent, TagComponent>();
                for (auto entity : dirLightView) {
                    if (!dirLightView.get<TagComponent>(entity).IsVisible) continue;
                    auto& transform = dirLightView.get<TransformComponent>(entity);
                    auto& light = dirLightView.get<DirectionalLightComponent>(entity);
                    glm::mat4 rotation = transform.GetTransformWithoutScale();
                    glm::vec3 direction = glm::normalize(glm::vec3(rotation * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));
                    overlayLights.push_back({ direction, light.Color, light.Intensity, light.SpecularScale, light.CastLightShafts, light.LightShaftDensity, light.LightShaftWeight, light.LightShaftDecay, light.LightShaftExposure, light.VolumetricFogScattering });
                }
            }
            if (overlayLights.empty() && m_State.EditorLight.Enabled) {
                DirectionalLight edL;
                edL.Direction = m_State.EditorLight.Direction;
                edL.Color     = m_State.EditorLight.Color;
                edL.Intensity = m_State.EditorLight.Intensity;
                overlayLights.push_back(edL);
            }

            Renderer3D::BeginScene(view, proj, proj, overlayLights, {}, true);

            // ── Camera Visualizer ──
            if (m_State.CameraMesh != 0) {
                auto camView = scene->GetRegistry().view<TransformComponent, CameraComponent, TagComponent>();
                for (auto entity : camView) {
                    if (!camView.get<TagComponent>(entity).IsVisible) continue;

                    auto& transform = camView.get<TransformComponent>(entity);

                    bool isSelected = false;
                    if (m_State.Selection) {
                        const auto& selected = m_State.Selection->SelectedEntities;
                        isSelected = (std::find(selected.begin(), selected.end(), entity) != selected.end());
                    }

                    Material camMat;
                    glm::vec4 bodyColor = isSelected ? glm::vec4(1.0f, 0.6f, 0.0f, 1.0f) : glm::vec4(1.0f, 0.0f, 0.0f, 1.0f);
                    camMat.SetColor("AlbedoColor", bodyColor);
                    camMat.SetScalar("Roughness", 0.6f);
                    camMat.SetScalar("Metallic", 0.0f);

                    glm::mat4 worldMat = scene ? scene->GetWorldTransform(entity) : transform.GetTransform();
                    glm::mat4 modelTransform = worldMat * glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(0.0f, 1.0f, 0.0f)) * glm::scale(glm::mat4(1.0f), glm::vec3(0.4f));
                    GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    Renderer3D::DrawMesh(m_State.CameraMesh, modelTransform, camMat, 0, (int)entity);
                    GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);

                    if (isSelected) {
                        RenderCommand::SetDepthTest(true);

                        auto& cam = camView.get<CameraComponent>(entity);
                        float drawFar = glm::min(cam.ProjectionType == CameraProjectionType::Perspective ? cam.PerspFar : cam.OrthoFar, 15.0f);
                        glm::mat4 visualProj;
                        if (cam.ProjectionType == CameraProjectionType::Perspective) {
                            visualProj = glm::perspective(cam.PerspFOV, cam.AspectRatio, cam.PerspNear, drawFar);
                        } else {
                            float halfW = cam.OrthoSize * cam.AspectRatio * 0.5f, halfH = cam.OrthoSize * 0.5f;
                            visualProj = glm::ortho(-halfW, halfW, -halfH, halfH, cam.OrthoNear, drawFar);
                        }

                        glm::mat4 worldNoScale = worldMat;
                        worldNoScale[0] = glm::length(glm::vec3(worldMat[0])) > 1e-4f ? glm::vec4(glm::normalize(glm::vec3(worldMat[0])), 0.0f) : glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
                        worldNoScale[1] = glm::length(glm::vec3(worldMat[1])) > 1e-4f ? glm::vec4(glm::normalize(glm::vec3(worldMat[1])), 0.0f) : glm::vec4(0.0f, 1.0f, 0.0f, 0.0f);
                        worldNoScale[2] = glm::length(glm::vec3(worldMat[2])) > 1e-4f ? glm::vec4(glm::normalize(glm::vec3(worldMat[2])), 0.0f) : glm::vec4(0.0f, 0.0f, 1.0f, 0.0f);
                        glm::mat4 invVP = glm::inverse(visualProj * glm::inverse(worldNoScale));
                        glm::vec4 ndcCorners[8] = {
                            { -1.0f,  1.0f, -1.0f, 1.0f },
                            {  1.0f,  1.0f, -1.0f, 1.0f },
                            { -1.0f, -1.0f, -1.0f, 1.0f },
                            {  1.0f, -1.0f, -1.0f, 1.0f },
                            { -1.0f,  1.0f,  1.0f, 1.0f },
                            {  1.0f,  1.0f,  1.0f, 1.0f },
                            { -1.0f, -1.0f,  1.0f, 1.0f },
                            {  1.0f, -1.0f,  1.0f, 1.0f }
                        };
                        glm::vec3 worldCorners[8];
                        for (int i = 0; i < 8; i++) {
                            glm::vec4 worldPos = invVP * ndcCorners[i];
                            worldCorners[i] = glm::vec3(worldPos) / worldPos.w;
                        }
                        glm::vec4 frustumColor = glm::vec4(1.0f, 0.6f, 0.0f, 1.0f);
                        
                        // Near
                        Renderer3D::DrawLine(worldCorners[0], worldCorners[1], frustumColor);
                        Renderer3D::DrawLine(worldCorners[1], worldCorners[3], frustumColor);
                        Renderer3D::DrawLine(worldCorners[3], worldCorners[2], frustumColor);
                        Renderer3D::DrawLine(worldCorners[2], worldCorners[0], frustumColor);

                        // Far
                        Renderer3D::DrawLine(worldCorners[4], worldCorners[5], frustumColor);
                        Renderer3D::DrawLine(worldCorners[5], worldCorners[7], frustumColor);
                        Renderer3D::DrawLine(worldCorners[7], worldCorners[6], frustumColor);
                        Renderer3D::DrawLine(worldCorners[6], worldCorners[4], frustumColor);

                        // Sides
                        Renderer3D::DrawLine(worldCorners[0], worldCorners[4], frustumColor);
                        Renderer3D::DrawLine(worldCorners[1], worldCorners[5], frustumColor);
                        Renderer3D::DrawLine(worldCorners[2], worldCorners[6], frustumColor);
                        Renderer3D::DrawLine(worldCorners[3], worldCorners[7], frustumColor);
                    }
                }
            }

            // ── Directional Light (Sun) Visualizer ──
            auto sphereMesh = Renderer3D::GetSphereMesh();
            AssetHandle sunMeshHandle = (m_State.SunMesh != 0) ? m_State.SunMesh : (sphereMesh ? sphereMesh->Handle : AssetHandle(0));

            auto dirView = scene->GetRegistry().view<TransformComponent, DirectionalLightComponent, TagComponent>();
            for (auto entity : dirView) {
                if (!dirView.get<TagComponent>(entity).IsVisible) continue;

                auto& transform = dirView.get<TransformComponent>(entity);
                auto& light = dirView.get<DirectionalLightComponent>(entity);

                bool isSelected = false;
                if (m_State.Selection) {
                    const auto& selected = m_State.Selection->SelectedEntities;
                    isSelected = (std::find(selected.begin(), selected.end(), entity) != selected.end());
                }

                glm::vec3 sunPos = transform.Translation;

                // Adaptive scale based on camera distance so it remains clear and selectable
                glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
                float dist = (proj[3][3] == 1.0f) ? 15.0f : glm::distance(camPos, sunPos);
                float scale = glm::clamp(dist * 0.045f, 0.4f, 3.5f);

                // 1. Sun Sphere Model
                Material sunMat;
                glm::vec4 sunColor = isSelected ? glm::vec4(1.0f, 0.6f, 0.0f, 1.0f) : glm::vec4(1.0f, 0.88f, 0.2f, 1.0f);
                sunMat.SetColor("AlbedoColor", sunColor);
                sunMat.SetVector3("EmissiveColor", glm::vec3(sunColor) * 1.5f);
                sunMat.SetScalar("Unlit", 1.0f);
                sunMat.SetTexture("AlbedoMap", 0);

                glm::mat4 sunSphereTransform = glm::translate(glm::mat4(1.0f), sunPos) * glm::scale(glm::mat4(1.0f), glm::vec3(0.5f * scale));
                if (sphereMesh) {
                    GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    Renderer3D::DrawMeshDirect(sphereMesh, sunSphereTransform, sunMat, 0, (int)entity);
                    GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                } else if (sunMeshHandle != 0) {
                    GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    Renderer3D::DrawMesh(sunMeshHandle, sunSphereTransform, sunMat, 0, (int)entity);
                    GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                }

                // 2. Light Direction Vector (where the sunlight is traveling and looking towards)
                glm::mat4 rot = glm::rotate(glm::mat4(1.0f), transform.Rotation.x, {1,0,0})
                    * glm::rotate(glm::mat4(1.0f), transform.Rotation.y, {0,1,0})
                    * glm::rotate(glm::mat4(1.0f), transform.Rotation.z, {0,0,1});
                glm::vec3 sunDir = glm::normalize(glm::vec3(rot * glm::vec4(0.0f, 0.0f, -1.0f, 0.0f)));

                // Build orthogonal frame
                glm::vec3 guideUp = (std::abs(sunDir.y) < 0.99f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, 0.0f, 1.0f);
                glm::vec3 sunRight = glm::normalize(glm::cross(sunDir, guideUp));
                glm::vec3 sunUp = glm::cross(sunRight, sunDir);

                glm::vec4 rayColor = isSelected ? glm::vec4(1.0f, 0.65f, 0.0f, 1.0f) : glm::vec4(1.0f, 0.85f, 0.25f, 0.95f);
                glm::vec4 mainArrowColor = isSelected ? glm::vec4(1.0f, 0.95f, 0.4f, 1.0f) : glm::vec4(1.0f, 0.88f, 0.2f, 1.0f);

                // 3. Sun Corona Spikes (8 radial rays radiating out from the sphere)
                for (int i = 0; i < 8; i++) {
                    float angle = (float)i * (6.2831853f / 8.0f);
                    glm::vec3 radial = sunRight * std::cos(angle) + sunUp * std::sin(angle);
                    Renderer3D::DrawLine(sunPos + radial * (0.3f * scale), sunPos + radial * (0.55f * scale), rayColor);
                }

                // 4. Directional Parallel Light Ring (Disc perpendicular to sunDir)
                const int circleSegments = 24;
                float ringRadius = 0.75f * scale;
                for (int i = 0; i < circleSegments; i++) {
                    float a0 = (float)i * (6.2831853f / (float)circleSegments);
                    float a1 = (float)(i + 1) * (6.2831853f / (float)circleSegments);
                    glm::vec3 p0 = sunPos + (sunRight * std::cos(a0) + sunUp * std::sin(a0)) * ringRadius;
                    glm::vec3 p1 = sunPos + (sunRight * std::cos(a1) + sunUp * std::sin(a1)) * ringRadius;
                    Renderer3D::DrawLine(p0, p1, rayColor);
                }

                // 5. Four Parallel Sunlight Shafts projecting forward
                float shaftLen = (isSelected ? 3.8f : 2.4f) * scale;
                glm::vec3 cardinalOffsets[4] = {
                    sunRight * ringRadius,
                    -sunRight * ringRadius,
                    sunUp * ringRadius,
                    -sunUp * ringRadius
                };

                for (int i = 0; i < 4; i++) {
                    glm::vec3 start = sunPos + cardinalOffsets[i];
                    glm::vec3 end = start + sunDir * shaftLen;
                    Renderer3D::DrawLine(start, end, rayColor);

                    // Barb on each parallel shaft tip
                    float tipLen = 0.28f * scale;
                    float tipRad = 0.1f * scale;
                    glm::vec3 barbBase = end - sunDir * tipLen;
                    glm::vec3 barbOffset = (i < 2) ? sunRight : sunUp;
                    Renderer3D::DrawLine(end, barbBase + barbOffset * tipRad, rayColor);
                    Renderer3D::DrawLine(end, barbBase - barbOffset * tipRad, rayColor);
                }

                // 6. Prominent Central Pointer Arrow
                float mainArrowLen = shaftLen + 0.8f * scale;
                glm::vec3 mainTip = sunPos + sunDir * mainArrowLen;
                Renderer3D::DrawLine(sunPos, mainTip, mainArrowColor);

                // 3D 4-fin Arrowhead at the central tip
                float headLen = 0.55f * scale;
                float headRad = 0.18f * scale;
                glm::vec3 headBase = mainTip - sunDir * headLen;
                Renderer3D::DrawLine(mainTip, headBase + sunRight * headRad, mainArrowColor);
                Renderer3D::DrawLine(mainTip, headBase - sunRight * headRad, mainArrowColor);
                Renderer3D::DrawLine(mainTip, headBase + sunUp * headRad, mainArrowColor);
                Renderer3D::DrawLine(mainTip, headBase - sunUp * headRad, mainArrowColor);

                // Collar connecting the arrowhead fins
                Renderer3D::DrawLine(headBase + sunRight * headRad, headBase + sunUp * headRad, mainArrowColor);
                Renderer3D::DrawLine(headBase + sunUp * headRad, headBase - sunRight * headRad, mainArrowColor);
                Renderer3D::DrawLine(headBase - sunRight * headRad, headBase - sunUp * headRad, mainArrowColor);
                Renderer3D::DrawLine(headBase - sunUp * headRad, headBase + sunRight * headRad, mainArrowColor);
            }

            // ── Point Light Visualizer ──
            auto pointLightView = scene->GetRegistry().view<TransformComponent, PointLightComponent, TagComponent>();
            for (auto entity : pointLightView) {
                if (!pointLightView.get<TagComponent>(entity).IsVisible) continue;

                auto& transform = pointLightView.get<TransformComponent>(entity);
                auto& light = pointLightView.get<PointLightComponent>(entity);

                bool isSelected = false;
                if (m_State.Selection) {
                    const auto& selected = m_State.Selection->SelectedEntities;
                    isSelected = (std::find(selected.begin(), selected.end(), entity) != selected.end());
                }

                glm::vec3 bulbPos = transform.Translation;
                glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
                float dist = (proj[3][3] == 1.0f) ? 15.0f : glm::distance(camPos, bulbPos);
                float scale = glm::clamp(dist * 0.035f, 0.3f, 2.5f);

                Material bulbMat;
                glm::vec4 bulbColor = isSelected ? glm::vec4(1.0f, 0.6f, 0.0f, 1.0f) : glm::vec4(light.Color.r, light.Color.g, light.Color.b, 1.0f);
                bulbMat.SetColor("AlbedoColor", bulbColor);
                bulbMat.SetVector3("EmissiveColor", glm::vec3(bulbColor) * 1.5f);
                bulbMat.SetScalar("Unlit", 1.0f);
                bulbMat.SetTexture("AlbedoMap", 0);

                glm::mat4 bulbTransform = glm::translate(glm::mat4(1.0f), bulbPos) * glm::scale(glm::mat4(1.0f), glm::vec3(0.35f * scale));
                if (sphereMesh) {
                    GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    Renderer3D::DrawMeshDirect(sphereMesh, bulbTransform, bulbMat, 0, (int)entity);
                    GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                } else if (sunMeshHandle != 0) {
                    GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    Renderer3D::DrawMesh(sunMeshHandle, bulbTransform, bulbMat, 0, (int)entity);
                    GraphicsAPI::ColorMaski(1, GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
                }

                // If point light is selected, draw wireframe sphere for light radius
                if (isSelected && light.Radius > 0.05f) {
                    glm::vec4 radColor = glm::vec4(1.0f, 0.65f, 0.0f, 0.45f);
                    const int circleSegs = 24;
                    for (int i = 0; i < circleSegs; i++) {
                        float a0 = (float)i * (6.2831853f / (float)circleSegs);
                        float a1 = (float)(i + 1) * (6.2831853f / (float)circleSegs);
                        // XY circle
                        Renderer3D::DrawLine(bulbPos + glm::vec3(std::cos(a0), std::sin(a0), 0.0f) * light.Radius,
                                             bulbPos + glm::vec3(std::cos(a1), std::sin(a1), 0.0f) * light.Radius, radColor);
                        // XZ circle
                        Renderer3D::DrawLine(bulbPos + glm::vec3(std::cos(a0), 0.0f, std::sin(a0)) * light.Radius,
                                             bulbPos + glm::vec3(std::cos(a1), 0.0f, std::sin(a1)) * light.Radius, radColor);
                        // YZ circle
                        Renderer3D::DrawLine(bulbPos + glm::vec3(0.0f, std::cos(a0), std::sin(a0)) * light.Radius,
                                             bulbPos + glm::vec3(0.0f, std::cos(a1), std::sin(a1)) * light.Radius, radColor);
                    }
                }
            }

            Renderer3D::EndScene();
        }

        if (m_State.Selection && m_State.Selection->HasSelection()) {
            entt::entity primarySelected = m_State.Selection->GetPrimary();
            bool hasPrimary = (primarySelected != entt::null && scene->GetRegistry().valid(primarySelected) && scene->GetRegistry().all_of<TransformComponent>(primarySelected));

            if (is3D) {
                // Screen-Space Post-Process Selection Outline (constant 2px width across all geometries and distances)
                RenderSelectionOutline(scene, fb, view, proj);

                Renderer3D::BeginScene(view, proj, proj, {}, {}, true);
                
                bool wasWireframe = Renderer3D::IsWireframeMode();
                if (wasWireframe) Renderer3D::SetWireframeMode(false);

                // Draw Gizmos and Orientation Triad HUD for primary entity
                if (hasPrimary) {
                    TransformComponent transform = scene->GetRegistry().get<TransformComponent>(primarySelected);
                    if (m_State.Selection && m_State.Selection->SelectedEntities.size() > 1) {
                        glm::vec3 centroid(0.0f);
                        int count = 0;
                        for (auto ent : m_State.Selection->SelectedEntities) {
                            if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<TransformComponent>(ent)) {
                                glm::mat4 wm = scene->GetWorldTransform(ent);
                                centroid += glm::vec3(wm[3]);
                                count++;
                            }
                        }
                        if (count > 0) {
                            transform.Translation = centroid / static_cast<float>(count);
                        }
                    } else {
                        glm::mat4 worldMat = scene->GetWorldTransform(primarySelected);
                        transform.Translation = glm::vec3(worldMat[3]);
                    }
                    
                    // Draw 3D Audio Attenuation Sphere Gizmos
                    if (scene->GetRegistry().all_of<AudioSourceComponent>(primarySelected)) {
                        auto& asc = scene->GetRegistry().get<AudioSourceComponent>(primarySelected);
                        auto sphereMesh = Renderer3D::GetSphereMesh();
                        if (sphereMesh) {
                            Renderer3D::SetWireframeMode(true);
                            RenderCommand::SetDepthMask(false);
                            
                            // 1. Inner Sphere (MinDistance) - Cyan
                            Material minMat;
                            minMat.SetColor("AlbedoColor", { 0.0f, 0.85f, 0.85f, 0.6f });
                            minMat.SetScalar("Unlit", 1.0f);
                            minMat.SetTexture("AlbedoMap", 0);
                            glm::mat4 minModel = glm::translate(glm::mat4(1.0f), transform.Translation) 
                                               * glm::scale(glm::mat4(1.0f), glm::vec3(asc.MinDistance));
                            Renderer3D::DrawMesh(sphereMesh->Handle, minModel, minMat);

                            // 2. Outer Sphere (MaxDistance) - Faded Orange
                            Material maxMat;
                            maxMat.SetColor("AlbedoColor", { 0.85f, 0.45f, 0.0f, 0.3f });
                            maxMat.SetScalar("Unlit", 1.0f);
                            maxMat.SetTexture("AlbedoMap", 0);
                            glm::mat4 maxModel = glm::translate(glm::mat4(1.0f), transform.Translation) 
                                               * glm::scale(glm::mat4(1.0f), glm::vec3(asc.MaxDistance));
                            Renderer3D::DrawMesh(sphereMesh->Handle, maxModel, maxMat);

                            RenderCommand::SetDepthMask(true);
                            Renderer3D::SetWireframeMode(false);
                        }
                    }

                    // Retrieve isWorldSpace state and active gizmo dynamically from active LevelViewportClient
                    bool isWorldSpace = false;
                    Engivix::UI::GizmoType activeGizmo = Engivix::UI::GizmoType::None;
                    if (auto vp = m_State.Viewport.lock()) {
                        if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                            isWorldSpace = client->isWorldSpace();
                            activeGizmo = client->getActiveGizmo();
                        }
                    }

                    glm::vec3 camPos = glm::vec3(glm::inverse(view)[3]);
                    float distance = glm::distance(camPos, transform.Translation);
                    float scaleFactor = std::max(0.05f, distance * 0.12f);

                    // 3D Gizmos with Depth X-Ray pass
                    UI::Gizmo::Draw(transform, m_State.ActiveGizmoMode, activeGizmo, isWorldSpace, scaleFactor);
                }

                if (auto vp = m_State.Viewport.lock()) {
                    if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                        glm::vec3 brushCenter, brushNormal;
                        float brushRadius;
                        if (client->GetFoliageBrushInfo(brushCenter, brushNormal, brushRadius)) {
                            glm::vec3 n = glm::length2(brushNormal) > 0.0001f ? glm::normalize(brushNormal) : glm::vec3(0.0f, 1.0f, 0.0f);
                            glm::vec3 up = (std::abs(n.y) > 0.9f) ? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
                            glm::vec3 u = glm::normalize(glm::cross(up, n));
                            glm::vec3 v = glm::cross(n, u);
                            const int segments = 32;
                            glm::vec4 circleColor(0.2f, 0.95f, 0.4f, 0.85f);
                            for (int i = 0; i < segments; ++i) {
                                float a0 = (float)i * (2.0f * glm::pi<float>() / (float)segments);
                                float a1 = (float)(i + 1) * (2.0f * glm::pi<float>() / (float)segments);
                                glm::vec3 p0 = brushCenter + u * (brushRadius * std::cos(a0)) + v * (brushRadius * std::sin(a0)) + n * 0.03f;
                                glm::vec3 p1 = brushCenter + u * (brushRadius * std::cos(a1)) + v * (brushRadius * std::sin(a1)) + n * 0.03f;
                                Renderer3D::DrawLine(p0, p1, circleColor);
                            }
                            Renderer3D::DrawLine(brushCenter - u * 0.35f + n * 0.03f, brushCenter + u * 0.35f + n * 0.03f, circleColor);
                            Renderer3D::DrawLine(brushCenter - v * 0.35f + n * 0.03f, brushCenter + v * 0.35f + n * 0.03f, circleColor);
                        }
                    }
                }

                // 3D NavMesh Walkable Overlay Visualizer
                if (NavMeshManager::Get().IsVisualizationEnabled()) {
                    NavMeshManager::Get().DrawDebugVisualization();
                }

                // UE5-style PlayerStart 3D Editor Visualizers (ground ring, spawn pillar, +Z forward arrow)
                {
                    auto psView = scene->GetRegistry().view<TransformComponent, PlayerStartComponent>();
                    for (auto psEnt : psView) {
                        const auto& ps = psView.get<PlayerStartComponent>(psEnt);
                        const glm::mat4 worldMat = scene->GetWorldTransform(psEnt);
                        const glm::vec3 origin = glm::vec3(worldMat[3]);
                        const glm::quat rotQuat = glm::quat(psView.get<TransformComponent>(psEnt).Rotation);
                        const glm::vec3 fwd = glm::normalize(rotQuat * glm::vec3(0.0f, 0.0f, 1.0f));
                        const glm::vec3 right = glm::normalize(rotQuat * glm::vec3(1.0f, 0.0f, 0.0f));
                        const glm::vec3 up = glm::normalize(rotQuat * glm::vec3(0.0f, 1.0f, 0.0f));

                        const glm::vec4 ringColor = ps.Enabled
                            ? glm::vec4(0.15f, 0.95f, 0.65f, 0.95f)
                            : glm::vec4(0.55f, 0.55f, 0.60f, 0.60f);
                        const glm::vec4 arrowColor = ps.Enabled
                            ? glm::vec4(0.20f, 0.85f, 1.0f, 1.0f)
                            : glm::vec4(0.55f, 0.55f, 0.60f, 0.60f);

                        const float radius = std::max(0.25f, ps.SpawnRadius);
                        const float height = 1.65f;
                        constexpr int kSegs = 24;
                        for (int i = 0; i < kSegs; ++i) {
                            float a0 = (float)i * (2.0f * glm::pi<float>() / (float)kSegs);
                            float a1 = (float)(i + 1) * (2.0f * glm::pi<float>() / (float)kSegs);
                            glm::vec3 d0 = right * (radius * std::cos(a0)) + fwd * (radius * std::sin(a0));
                            glm::vec3 d1 = right * (radius * std::cos(a1)) + fwd * (radius * std::sin(a1));
                            Renderer3D::DrawLine(origin + d0 + up * 0.05f, origin + d1 + up * 0.05f, ringColor);
                            Renderer3D::DrawLine(origin + d0 * 0.7f + up * height, origin + d1 * 0.7f + up * height, ringColor);
                        }
                        // 4 vertical capsule guide struts
                        for (int k = 0; k < 4; ++k) {
                            float a = (float)k * (0.5f * glm::pi<float>());
                            glm::vec3 dir = right * std::cos(a) + fwd * std::sin(a);
                            Renderer3D::DrawLine(origin + dir * radius + up * 0.05f, origin + dir * (radius * 0.7f) + up * height, ringColor);
                        }
                        // Bold +Z Forward Spawn Direction Arrow
                        const glm::vec3 arrowStart = origin + up * 0.85f;
                        const glm::vec3 arrowTip = arrowStart + fwd * 1.9f;
                        Renderer3D::DrawLine(arrowStart, arrowTip, arrowColor);
                        Renderer3D::DrawLine(arrowTip, arrowTip - fwd * 0.45f + right * 0.30f, arrowColor);
                        Renderer3D::DrawLine(arrowTip, arrowTip - fwd * 0.45f - right * 0.30f, arrowColor);
                        Renderer3D::DrawLine(arrowTip, arrowTip - fwd * 0.45f + up * 0.22f, arrowColor);
                        Renderer3D::DrawLine(arrowTip, arrowTip - fwd * 0.45f - up * 0.22f, arrowColor);
                    }
                }

                // AAA RoadSplineComponent 3D Racing-Line Visualizer (centerline + road-edge bounds)
                {
                    auto rsView = scene->GetRegistry().view<TransformComponent, RoadSplineComponent>();
                    for (auto rsEnt : rsView) {
                        const auto& rs = rsView.get<RoadSplineComponent>(rsEnt);
                        if (!rs.Enabled || rs.ControlPoints.size() < 2) continue;
                        const glm::mat4 worldMat = scene->GetWorldTransform(rsEnt);
                        const auto& pts = rs.ControlPoints;
                        const size_t n = pts.size();
                        const size_t segs = rs.ClosedLoop ? n : (n - 1);
                        const glm::vec4 centerCol(0.15f, 0.90f, 1.0f, 0.90f);
                        const glm::vec4 edgeCol(1.0f, 0.65f, 0.15f, 0.45f);
                        const float halfW = rs.RoadWidth * 0.5f;
                        auto getW = [&](int idx) -> glm::vec3 {
                            int w = rs.ClosedLoop ? ((idx % (int)n) + (int)n) % (int)n : std::clamp(idx, 0, (int)n - 1);
                            return glm::vec3(worldMat * glm::vec4(pts[w], 1.0f)) + glm::vec3(0.0f, 0.35f, 0.0f);
                        };
                        for (size_t i = 0; i < segs; ++i) {
                            const glm::vec3 p0 = getW((int)i - 1);
                            const glm::vec3 p1 = getW((int)i);
                            const glm::vec3 p2 = getW((int)i + 1);
                            const glm::vec3 p3 = getW((int)i + 2);
                            glm::vec3 prev = p1;
                            for (int s = 1; s <= 10; ++s) {
                                const float t = (float)s / 10.0f;
                                const float t2 = t * t, t3 = t2 * t;
                                const glm::vec3 cur = 0.5f * ((2.0f * p1) + (-p0 + p2) * t + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 + (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
                                Renderer3D::DrawLine(prev, cur, centerCol);
                                glm::vec3 d = cur - prev; d.y = 0.0f;
                                float len = glm::length(d);
                                if (len > 1e-4f) {
                                    glm::vec3 right = glm::normalize(glm::cross(glm::vec3(0.0f, 1.0f, 0.0f), d / len));
                                    Renderer3D::DrawLine(prev + right * halfW, cur + right * halfW, edgeCol);
                                    Renderer3D::DrawLine(prev - right * halfW, cur - right * halfW, edgeCol);
                                }
                                prev = cur;
                            }
                        }

                        // Draw interactive 3D control-point handles (gold diamonds; selected point = larger bright green)
                        const bool isSelectedSpline = (m_State.Selection && m_State.Selection->GetPrimary() == rsEnt);
                        for (size_t i = 0; i < n; ++i) {
                            const glm::vec3 cp = getW(static_cast<int>(i));
                            const bool isActivePt = isSelectedSpline &&
                                (RoadSplineCustomization::s_SelectedSplineEntity == rsEnt) &&
                                (RoadSplineCustomization::s_SelectedPointIndex == static_cast<int>(i));
                            const float r = isActivePt ? 1.15f : 0.65f;
                            const glm::vec4 col = isActivePt
                                ? glm::vec4(0.15f, 1.0f, 0.35f, 1.0f)
                                : glm::vec4(1.0f, 0.82f, 0.15f, 0.95f);
                            Renderer3D::DrawLine(cp + glm::vec3(-r, 0, 0), cp + glm::vec3(0, r, 0), col);
                            Renderer3D::DrawLine(cp + glm::vec3(0, r, 0),  cp + glm::vec3(r, 0, 0), col);
                            Renderer3D::DrawLine(cp + glm::vec3(r, 0, 0),  cp + glm::vec3(0, -r, 0), col);
                            Renderer3D::DrawLine(cp + glm::vec3(0, -r, 0), cp + glm::vec3(-r, 0, 0), col);
                            Renderer3D::DrawLine(cp + glm::vec3(0, 0, -r), cp + glm::vec3(0, r, 0), col);
                            Renderer3D::DrawLine(cp + glm::vec3(0, r, 0),  cp + glm::vec3(0, 0, r), col);
                            Renderer3D::DrawLine(cp + glm::vec3(0, 0, r),  cp + glm::vec3(0, -r, 0), col);
                            Renderer3D::DrawLine(cp + glm::vec3(0, -r, 0), cp + glm::vec3(0, 0, -r), col);
                        }
                    }
                }

                // Open-World Cell Streaming Grid & Load/HLOD Radii Visualizer
                {
                    auto wsView = scene->GetRegistry().view<TransformComponent, WorldStreamingVolumeComponent>();
                    for (auto wsEnt : wsView) {
                        const auto& ws = wsView.get<WorldStreamingVolumeComponent>(wsEnt);
                        if (!ws.Enabled || !ws.ShowCellGridInEditor) continue;
                        const glm::vec3 origin = glm::vec3(scene->GetWorldTransform(wsEnt)[3]);
                        const float cs = std::max(16.0f, ws.CellSize);
                        const float y = origin.y + 0.25f;
                        const glm::vec4 gridCol(0.25f, 0.55f, 0.85f, 0.35f);
                        const int halfCells = 4;
                        const float minX = std::floor(origin.x / cs - halfCells) * cs;
                        const float maxX = std::floor(origin.x / cs + halfCells) * cs;
                        const float minZ = std::floor(origin.z / cs - halfCells) * cs;
                        const float maxZ = std::floor(origin.z / cs + halfCells) * cs;
                        for (int i = -halfCells; i <= halfCells; ++i) {
                            const float gx = std::floor(origin.x / cs + i) * cs;
                            const float gz = std::floor(origin.z / cs + i) * cs;
                            Renderer3D::DrawLine({ gx, y, minZ }, { gx, y, maxZ }, gridCol);
                            Renderer3D::DrawLine({ minX, y, gz }, { maxX, y, gz }, gridCol);
                        }
                        auto drawRing = [&](float rad, const glm::vec4& col) {
                            constexpr int kSegs = 48;
                            for (int s = 0; s < kSegs; ++s) {
                                const float a0 = (static_cast<float>(s) / kSegs) * glm::two_pi<float>();
                                const float a1 = (static_cast<float>(s + 1) / kSegs) * glm::two_pi<float>();
                                Renderer3D::DrawLine(
                                    { origin.x + std::cos(a0) * rad, y + 0.1f, origin.z + std::sin(a0) * rad },
                                    { origin.x + std::cos(a1) * rad, y + 0.1f, origin.z + std::sin(a1) * rad },
                                    col
                                );
                            }
                        };
                        drawRing(ws.LoadRadius, { 0.15f, 0.95f, 0.55f, 0.80f });
                        drawRing(ws.HLODRadius, { 1.0f, 0.65f, 0.15f, 0.60f });
                    }
                }

                Renderer3D::EndScene();

                if (wasWireframe) Renderer3D::SetWireframeMode(true);
            } else {
                Renderer2D::BeginScene(viewProj);
                for (auto selected : m_State.Selection->SelectedEntities) {
                    if (!scene->GetRegistry().valid(selected) || !scene->GetRegistry().all_of<TransformComponent>(selected)) continue;
                    TransformComponent transform = scene->GetRegistry().get<TransformComponent>(selected);
                    glm::mat4 worldMat = scene->GetWorldTransform(selected);
                    transform.Translation = glm::vec3(worldMat[3]);
                    Renderer2D::DrawQuad(transform.Translation + glm::vec3{0.35f, 0.0f, 0.0f}, {0.3f, 0.04f}, {1.0f, 0.2f, 0.2f, 1.0f});
                    Renderer2D::DrawQuad(transform.Translation + glm::vec3{0.0f, 0.35f, 0.0f}, {0.04f, 0.3f}, {0.2f, 1.0f, 0.2f, 1.0f});
                    Renderer2D::DrawQuad(transform.Translation, {transform.Scale.x + 0.05f, transform.Scale.y + 0.05f}, {1.0f, 0.8f, 0.0f, 0.3f});
                }
                Renderer2D::EndScene();
            }
        }

        bool wasWireframeHUD = Renderer3D::IsWireframeMode();
        if (wasWireframeHUD) Renderer3D::SetWireframeMode(false);

        // Orientation Triad HUD — always visible in 3D mode, pinned to bottom-left corner
        if (is3D && m_State.ShowTriad) {
            glm::mat4 triadProjection = glm::ortho(-1.0f, 1.0f, -1.0f, 1.0f, -10.0f, 10.0f);
            Renderer3D::BeginScene(glm::mat4(1.0f), triadProjection, triadProjection, {}, {}, true);

            RenderCommand::SetPolygonMode(EPolygonFace::FrontAndBack, EPolygonMode::Fill);

            // Camera rotation only (no translation) — rotates the axis stubs
            glm::mat4 camRot = glm::mat4(glm::mat3(view));

            const float triadScale = 0.08f;
            const glm::vec3 triadCenter = { -0.82f, -0.82f, 0.0f }; // fixed bottom-left NDC

            auto drawTriadAxis = [&](const glm::vec3& localAxis, const glm::vec4& color) {
                Material m;
                m.SetColor("AlbedoColor", color);
                m.SetScalar("Unlit", 1.0f);
                m.SetTexture("AlbedoMap", 0);
                glm::mat4 model = glm::translate(glm::mat4(1.0f), triadCenter)
                                * glm::scale(glm::mat4(1.0f), glm::vec3(triadScale))
                                * camRot
                                * glm::translate(glm::mat4(1.0f), localAxis * 0.5f)
                                * glm::scale(glm::mat4(1.0f), localAxis * 0.9f + glm::vec3(0.05f));
                Renderer3D::DrawCube(model, m);
            };

            drawTriadAxis({1, 0, 0}, {1, 0, 0, 1}); // X — Red
            drawTriadAxis({0, 1, 0}, {0, 1, 0, 1}); // Y — Green
            drawTriadAxis({0, 0, 1}, {0, 0, 1, 1}); // Z — Blue

            Renderer3D::EndScene();
        }

        if (wasWireframeHUD) Renderer3D::SetWireframeMode(true);

        // Re-enable writes to all attachments before unbinding
        GraphicsAPI::ColorMaski(1, GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

        fb->Unbind();
    }

    void EditorUI::OnRenderEditor(std::shared_ptr<Scene> scene) {
        if (!scene) return;
        if (Application::Get().GetSceneState() == SceneState::Play) return;
        if (m_State.UseNVRHIViewport) return;

        if (m_State.SplitLayout) {
            std::shared_ptr<LevelViewportClient> topClient;
            if (auto vp = m_State.TopViewport.lock()) {
                topClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
            }
            std::shared_ptr<LevelViewportClient> frontClient;
            if (auto vp = m_State.FrontViewport.lock()) {
                frontClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
            }
            std::shared_ptr<LevelViewportClient> sideClient;
            if (auto vp = m_State.SideViewport.lock()) {
                sideClient = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient());
            }

            // 1. Perspective View
            RenderViewportOverlays(scene, m_State.Framebuffer, m_State.Camera.GetViewMatrix(), m_State.Camera.GetProjection());

            // 2. Top View
            if (m_State.TopFramebuffer && topClient) {
                RenderViewportOverlays(scene, m_State.TopFramebuffer, topClient->GetViewMatrix(), topClient->GetProjectionMatrix());
            }

            // 3. Front View
            if (m_State.FrontFramebuffer && frontClient) {
                RenderViewportOverlays(scene, m_State.FrontFramebuffer, frontClient->GetViewMatrix(), frontClient->GetProjectionMatrix());
            }

            // 4. Side View
            if (m_State.SideFramebuffer && sideClient) {
                RenderViewportOverlays(scene, m_State.SideFramebuffer, sideClient->GetViewMatrix(), sideClient->GetProjectionMatrix());
            }
        } else {
            RenderViewportOverlays(scene, m_State.Framebuffer, m_State.Camera.GetViewMatrix(), m_State.Camera.GetProjection());
        }

        auto fb = GetFramebuffer();
        if (fb) fb->Bind();

        uint32_t width = fb ? fb->GetSpecification().Width : Application::Get().GetWindow().GetWidth();
        uint32_t height = fb ? fb->GetSpecification().Height : Application::Get().GetWindow().GetHeight();
        UIEngine::Render(scene, width, height);

        if (fb) {
            fb->Unbind();
            auto& windowManager = Application::Get().GetWindowManager();
            Renderer::SetViewport(0, 0, windowManager.GetWidth(), windowManager.GetHeight());
        }
    }

    void EditorUI::ShowCreateLevelModal(const std::string& projectPath, const std::string& saveDir) {
        using namespace Engivix::UI;
        Ref<SFormDialog> dialog = SNew(SFormDialog);
        dialog->construct();
        dialog->title("New Level");
        dialog->size({560, 440});
        
        Ref<SEditableText> levelNameInput = SNew(SEditableText).text("New Level");
        Ref<SEditableText> saveLocationInput;
        std::string sanitizedDir = saveDir;
        if (sanitizedDir == "/All") sanitizedDir = "";
        if (sanitizedDir.empty()) {
            std::string defaultSavePath = (std::filesystem::path(projectPath).parent_path() / "Content" / "Levels").string();
            saveLocationInput = SNew(SEditableText).text(defaultSavePath);
        }
        
        Ref<SComboBox> levelTypeCombo = SNew(SComboBox).widget;
        levelTypeCombo->addItem("3D Level"); levelTypeCombo->addItem("2D Level");
        levelTypeCombo->selectIndex(0);
            
        // UE5-Style Level Template Selection: 0 = Standard Level, 1 = Blank Level
        std::shared_ptr<int> selectedTemplate = std::make_shared<int>(0);

        // Helper lambda to construct a AAA Unreal Engine 5 style template card
        auto makeTemplateCard = [&](int templateIndex,
                                    const std::string& bannerIcon,
                                    const glm::vec4& iconColor,
                                    const glm::vec4& bannerBg,
                                    const std::string& title,
                                    const std::string& badgeText,
                                    const glm::vec4& badgeBg,
                                    const glm::vec4& badgeTextCol,
                                    const std::string& line1,
                                    const std::string& line2) -> Ref<SWidget> {
            // Visual Top Banner
            auto banner = SNew(SBorder)
                .cornerRadius(6.0f)
                .heightOverride(68.0f)
                .backgroundColor(bannerBg)
                .center()
                [
                    Engivix::UI::Icon(bannerIcon).iconSize(32).color(iconColor)
                ];

            // Card Text Info Area
            auto infoBox = SNew(SVerticalBox).spacing(5.0f)
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(6.0f).vCenter()
                    + hSlot().fill(1.0f).vCenter()[
                        SNew(STextBlock).text(title).bold().fontSize(12.0f).color(glm::vec4(0.96f, 0.96f, 0.98f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(SBorder)
                            .cornerRadius(3.0f)
                            .backgroundColor(badgeBg)
                            .padding(6.0f, 2.0f)[
                                SNew(STextBlock).text(badgeText).fontSize(8.5f).bold().color(badgeTextCol)
                            ]
                    ]
                ]
                + vSlot().autoHeight()[
                    SNew(SVerticalBox).spacing(2.0f)
                    + vSlot().autoHeight()[
                        SNew(STextBlock).text("- " + line1).fontSize(9.5f).color(glm::vec4(0.65f, 0.70f, 0.78f, 1.0f))
                    ]
                    + vSlot().autoHeight()[
                        SNew(STextBlock).text("- " + line2).fontSize(9.5f).color(glm::vec4(0.65f, 0.70f, 0.78f, 1.0f))
                    ]
                ];

            auto cardContent = SNew(SVerticalBox).spacing(8.0f)
                + vSlot().autoHeight()[banner]
                + vSlot().autoHeight()[infoBox];

            Ref<SBorder> cardBorder = SNew(SBorder).widget;
            WeakRef<SBorder> weakBorder = cardBorder;

            cardBorder->cornerRadius(8.0f);
            cardBorder->borderThickness(1.8f);
            cardBorder->heightOverride(154.0f);
            cardBorder->padding(10.0f);
            cardBorder->borderColor(TAttribute<glm::vec4>([selectedTemplate, templateIndex, weakBorder]() {
                if (*selectedTemplate == templateIndex) {
                    return glm::vec4(0.20f, 0.58f, 0.98f, 1.0f); // UE5 Blue Accent
                }
                if (auto b = weakBorder.lock()) {
                    if (b->isHovered()) return glm::vec4(0.35f, 0.40f, 0.48f, 0.90f);
                }
                return glm::vec4(0.18f, 0.20f, 0.24f, 0.70f);
            }));
            cardBorder->color(TAttribute<glm::vec4>([selectedTemplate, templateIndex, weakBorder]() {
                if (*selectedTemplate == templateIndex) {
                    return glm::vec4(0.11f, 0.16f, 0.25f, 0.98f);
                }
                if (auto b = weakBorder.lock()) {
                    if (b->isHovered()) return glm::vec4(0.10f, 0.12f, 0.16f, 0.95f);
                }
                return glm::vec4(0.07f, 0.08f, 0.10f, 0.90f);
            }));
            cardBorder->onMouseButtonDown([selectedTemplate, templateIndex](const Geometry&, const FMouseEvent&) {
                *selectedTemplate = templateIndex;
                return FReply::Handled();
            });
            cardBorder->setContent(cardContent);
            cardBorder->setCursor(ECursorType::Hand);

            return cardBorder;
        };

        auto cardStandard = makeTemplateCard(
            0,
            "sun",
            glm::vec4(1.0f, 0.84f, 0.36f, 1.0f),
            glm::vec4(0.12f, 0.22f, 0.36f, 0.85f),
            "Standard",
            "Default",
            glm::vec4(0.14f, 0.36f, 0.68f, 0.90f),
            glm::vec4(0.85f, 0.93f, 1.0f, 1.0f),
            "Sky atmosphere & sunlight",
            "Starter camera & ground cube"
        );

        auto cardBlank = makeTemplateCard(
            1,
            "box",
            glm::vec4(0.65f, 0.70f, 0.80f, 0.90f),
            glm::vec4(0.06f, 0.07f, 0.09f, 0.95f),
            "Empty Level",
            "Blank",
            glm::vec4(0.22f, 0.24f, 0.28f, 0.90f),
            glm::vec4(0.75f, 0.78f, 0.84f, 1.0f),
            "Completely empty black void",
            "Zero lights, sky, or actors"
        );

        auto cardsRow = SNew(SHorizontalBox).spacing(12.0f);
        *cardsRow << hSlot().fill(1.0f)[cardStandard];
        *cardsRow << hSlot().fill(1.0f)[cardBlank];

        dialog->addInputSection("Choose Level Template:", cardsRow);
        dialog->addInputSection("Level Name:", levelNameInput);
        if (saveLocationInput) dialog->addInputSection("Save Location:", saveLocationInput);
        dialog->addInputSection("Dimension:", levelTypeCombo);

        std::shared_ptr<int> selectedType = std::make_shared<int>(0);
        levelTypeCombo->onSelectionChanged([selectedType](int index, const FComboBoxItem&) { *selectedType = index; });
        
        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
        auto saveDirCopy = std::make_shared<std::string>(sanitizedDir);
        dialog->addAction("Create Level", [this, dialog, levelNameInput, selectedTemplate, selectedType, saveLocationInput, saveDirCopy]() mutable {
            NewSceneOptions options;
            options.Name = levelNameInput->getText();
            options.Is2D = (*selectedType == 1);
            options.Template = (*selectedTemplate == 1) ? LevelTemplate::Blank : LevelTemplate::Standard;
            options.EnableLighting = (*selectedTemplate == 0);
            options.EnableSky = (*selectedTemplate == 0);
            options.EnableGrid = true;
            if (!saveDirCopy->empty()) options.SavePath = *saveDirCopy;
            else if (saveLocationInput) options.SavePath = saveLocationInput->getText();
            Application::Get().NewScene(options);
            dialog->close(true);
        }, true);
        dialog->show();
    }
 
    void EditorUI::ShowSaveAsModal(const std::string& projectPath) {
        using namespace Engivix::UI;
        Ref<SFormDialog> dialog = SNew(SFormDialog);
        dialog->construct();
        dialog->title("Save Level As...");
        dialog->size({400, 220});
        Ref<SEditableText> levelNameInput = SNew(SEditableText).text("New Level");
        std::string defaultSavePath = (std::filesystem::path(projectPath).parent_path() / "Content" / "Levels").string();
        Ref<SEditableText> saveLocationInput = SNew(SEditableText).text(defaultSavePath);
        dialog->addInputSection("Level Name:", levelNameInput);
        dialog->addInputSection("Save Location:", saveLocationInput);
        dialog->addAction("Cancel", [dialog]() mutable { dialog->close(false); });
        dialog->addAction("Save", [dialog, levelNameInput, saveLocationInput]() mutable {
            std::string name = levelNameInput->getText();
            std::string loc = saveLocationInput->getText();
            std::filesystem::path dir = loc;
            if (!std::filesystem::exists(dir)) std::filesystem::create_directories(dir);
            std::filesystem::path filePath = dir / (name + ".exlvl");
            static_cast<Engivix::EditorApp&>(Engivix::Application::Get()).SaveSceneAs(filePath.string());
            EditorUI::ShowNotification("Saved scene as: " + name, 1);
            dialog->close(true);
        });
        dialog->show();
    }

    Ref<Engivix::UI::SWidget> EditorUI::Build(const std::string& projectPath, const std::string& activeLevelPath, std::function<void()> onBackToWelcome) {
        using namespace Engivix::UI;
        ENG_CORE_INFO("[TRACE] EditorUI::Build start");
        m_State.ProjectPath = projectPath;
        m_State.Selection = std::make_shared<SelectionState>();
        m_State.Selection->AddSelectionChangedCallback([this]() {
            OutlinerPanel::SyncSelection(this);
        });

        ENG_CORE_INFO("[TRACE] Event bus subscribe");
        if (m_EventsSubscribed) {
            Application::Get().GetEventBus().Unsubscribe<SceneLoadedEvent, &EditorEventListener::OnSceneLoaded>(m_EventListener);
            Application::Get().GetEventBus().Unsubscribe<EntityCreatedEvent, &EditorEventListener::OnEntityCreated>(m_EventListener);
            Application::Get().GetEventBus().Unsubscribe<EntityDestroyedEvent, &EditorEventListener::OnEntityDestroyed>(m_EventListener);
            m_EventsSubscribed = false;
        }
        Application::Get().GetEventBus().Subscribe<SceneLoadedEvent, &EditorEventListener::OnSceneLoaded>(m_EventListener);
        Application::Get().GetEventBus().Subscribe<EntityCreatedEvent, &EditorEventListener::OnEntityCreated>(m_EventListener);
        Application::Get().GetEventBus().Subscribe<EntityDestroyedEvent, &EditorEventListener::OnEntityDestroyed>(m_EventListener);
        m_EventsSubscribed = true;

        ENG_CORE_INFO("[TRACE] Getting MainFramebuffer");
        m_State.Framebuffer = Application::Get().GetMainFramebuffer();

        ENG_CORE_INFO("[TRACE] LightIcon import");
        if (!m_State.LightIcon) {
            std::string iconPath = Engivix::UI::IconLibrary::get().ensureCachedPNG("sphere", 128);
            if (std::filesystem::exists(iconPath)) {
                m_State.LightIcon = AssetManager::GetTexture2D(AssetManager::ImportAsset(iconPath));
            }
        }

        ENG_CORE_INFO("[TRACE] CameraMesh import");
        if (m_State.CameraMesh == 0) {
            m_State.CameraMesh = AssetManager::ImportAsset("EngineContent/models/Camera.glb");
        }
        ENG_CORE_INFO("[TRACE] SunMesh import");
        if (m_State.SunMesh == 0) {
            m_State.SunMesh = AssetManager::ImportAsset("EngineContent/models/Sphere.glb");
        }

        ENG_CORE_INFO("[TRACE] Building panels: MenuBarPanel");
        auto menuBar = MenuBarPanel::Build(this, projectPath, onBackToWelcome);
        ENG_CORE_INFO("[TRACE] Building panels: OutlinerPanel");
        auto outlinerPanel = OutlinerPanel::Build(this);
        ENG_CORE_INFO("[TRACE] Building panels: PrimitivesPanel");
        auto primitivesPanel = PrimitivesPanel::Build(this);
        ENG_CORE_INFO("[TRACE] Building panels: ViewportPanel");
        auto viewportPanel = ViewportPanel::Build(this, activeLevelPath);
        ENG_CORE_INFO("[TRACE] Building panels: ContentBrowserPanel");
        auto contentBrowserPanel = ContentBrowserPanel::Build(this, projectPath);
        ENG_CORE_INFO("[TRACE] Building panels: DetailsPanel");
        auto detailsPanel = DetailsPanel::Build(this);
        ENG_CORE_INFO("[TRACE] Building panels: WorldSettingsPanel");
        auto worldSettingsPanel = WorldSettingsPanel::Build(this);

        ENG_CORE_INFO("[TRACE] OnEditorInit on plugins");
        // Initialize tool plugins
        auto toolPlugins = PluginManager::Get().GetPluginsOfType<IToolPlugin>();
        for (auto* plugin : toolPlugins) {
            plugin->OnEditorInit(this);
        }

        ENG_CORE_INFO("[TRACE] OutlinerPanel Refresh");
        OutlinerPanel::Refresh(this);

        ENG_CORE_INFO("[TRACE] Key handlers");
        // Undo/Redo handled via InputRouter fallback after focused widget check
        Engivix::UI::UIApplication::get().getInputRouter()->setUnhandledKeyHandler([this](EKeys key, EInputMods mods) -> bool {
            bool ctrl = (mods & EInputMods::Control) != EInputMods::None;
            bool shift = (mods & EInputMods::Shift) != EInputMods::None;
            if (ctrl && key == EKeys::Z) { CommandHistory::Undo(); DetailsPanel::Refresh(this); return true; }
            if (ctrl && key == EKeys::Y) { CommandHistory::Redo(); DetailsPanel::Refresh(this); return true; }
            if (mods == EInputMods::None || shift) {
                if (key == EKeys::F && !shift) {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && m_State.Selection) {
                        LevelViewportClient::FocusEntities(scene, m_State.Selection, m_State.Camera);
                        if (auto vp = m_State.Viewport.lock()) vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        return true;
                    }
                }
                if (key == EKeys::End) {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && m_State.Selection) {
                        if (shift) {
                            LevelViewportClient::SnapEntitiesToSurface(scene, m_State.Selection);
                        } else {
                            LevelViewportClient::SnapEntitiesToFloor(scene, m_State.Selection);
                        }
                        if (auto vp = m_State.Viewport.lock()) vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        return true;
                    }
                }
                if (key == EKeys::P && !ctrl && !shift) {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && m_State.Selection) {
                        LevelViewportClient::PhysicsDropEntities(scene, m_State.Selection);
                        if (auto vp = m_State.Viewport.lock()) vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        return true;
                    }
                }
            }
            return false;
        });

        // — Central Shortcut Registry —
        Application::Get().RegisterShortcut(KeyCode::Delete, InputMod::None, [this]() {
            if (m_State.Selection && !m_State.Selection->SelectedEntities.empty()) {
                if (auto scene = Application::Get().GetActiveScene()) {
                    const auto& selected = m_State.Selection->SelectedEntities;
                    std::vector<std::shared_ptr<ICommand>> commands;
                    for (auto entID : selected) {
                        commands.push_back(std::make_shared<EntityDeleteCommand>(scene, entID));
                    }

                    auto composite = std::make_shared<CompositeCommand>(commands, "Delete " + std::to_string(selected.size()) + " Entities");
                    CommandHistory::ExecuteCommand(composite);

                    m_State.Selection->SetSelection(std::vector<entt::entity>{});
                    OutlinerPanel::Refresh(this);
                }
            }
        });
        Application::Get().RegisterShortcut(KeyCode::D,       InputMod::Control, [this]() {
            if (m_State.Selection && !m_State.Selection->SelectedEntities.empty()) {
                if (auto scene = Application::Get().GetActiveScene()) {
                    const auto& selected = m_State.Selection->SelectedEntities;
                    std::vector<std::shared_ptr<ICommand>> commands;
                    for (auto entID : selected) {
                        commands.push_back(std::make_shared<EntityDuplicateCommand>(scene, entID));
                    }

                    auto composite = std::make_shared<CompositeCommand>(commands, "Duplicate " + std::to_string(selected.size()) + " Entities");
                    CommandHistory::ExecuteCommand(composite);

                    std::vector<entt::entity> duplicatedEntities;
                    for (const auto& cmd : commands) {
                        auto dupCmd = std::static_pointer_cast<EntityDuplicateCommand>(cmd);
                        duplicatedEntities.push_back(dupCmd->GetNewEntity());
                    }
                    m_State.Selection->SetSelection(duplicatedEntities);
                    OutlinerPanel::Refresh(this);
                }
            }
        });
        Application::Get().RegisterShortcut(KeyCode::S, InputMod::Control, []() { static_cast<EditorApp&>(Application::Get()).SaveScene(); });
        Application::Get().RegisterShortcut(KeyCode::F, InputMod::None, [this]() {
            auto scene = Application::Get().GetActiveScene();
            if (scene && m_State.Selection) {
                LevelViewportClient::FocusEntities(scene, m_State.Selection, m_State.Camera);
                if (auto vp = m_State.Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        });
        Application::Get().RegisterShortcut(KeyCode::End, InputMod::None, [this]() {
            auto scene = Application::Get().GetActiveScene();
            if (scene && m_State.Selection) {
                LevelViewportClient::SnapEntitiesToFloor(scene, m_State.Selection);
                if (auto vp = m_State.Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        });
        Application::Get().RegisterShortcut(KeyCode::End, InputMod::Shift, [this]() {
            auto scene = Application::Get().GetActiveScene();
            if (scene && m_State.Selection) {
                LevelViewportClient::SnapEntitiesToSurface(scene, m_State.Selection);
                if (auto vp = m_State.Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        });
        Application::Get().RegisterShortcut(KeyCode::P, InputMod::None, [this]() {
            auto scene = Application::Get().GetActiveScene();
            if (scene && m_State.Selection) {
                LevelViewportClient::PhysicsDropEntities(scene, m_State.Selection);
                if (auto vp = m_State.Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        });
        auto setGizmoMode = [this](Engivix::UI::GizmoMode mode) {
            m_State.ActiveGizmoMode = mode;
            if (auto vp = m_State.Viewport.lock()) {
                vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        };

        Application::Get().RegisterShortcut(KeyCode::W, InputMod::None, [this, setGizmoMode]() {
            if (!Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) {
                setGizmoMode(Engivix::UI::GizmoMode::Translate);
            }
        });
        Application::Get().RegisterShortcut(KeyCode::E, InputMod::None, [this, setGizmoMode]() {
            if (!Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) {
                setGizmoMode(Engivix::UI::GizmoMode::Rotate);
            }
        });
        Application::Get().RegisterShortcut(KeyCode::R, InputMod::None, [this, setGizmoMode]() {
            if (!Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) {
                setGizmoMode(Engivix::UI::GizmoMode::Scale);
            }
        });
        Application::Get().RegisterShortcut(KeyCode::W, InputMod::Control, [setGizmoMode](){ setGizmoMode(Engivix::UI::GizmoMode::Translate); });
        Application::Get().RegisterShortcut(KeyCode::E, InputMod::Control, [setGizmoMode](){ setGizmoMode(Engivix::UI::GizmoMode::Rotate); });
        Application::Get().RegisterShortcut(KeyCode::R, InputMod::Control, [setGizmoMode](){ setGizmoMode(Engivix::UI::GizmoMode::Scale); });
        Application::Get().RegisterShortcut(KeyCode::F5, InputMod::None,  []() {
            if (!Application::Get().GetSceneManager().IsPlaying()) {
                Application::Get().OnScenePlay();
            }
        });
        Application::Get().RegisterShortcut(KeyCode::F5, InputMod::Shift, []() {
            static_cast<EditorApp&>(Application::Get()).StopPlayModeWithConfirmation();
        });
        Application::Get().RegisterShortcut(KeyCode::Period, InputMod::Control | InputMod::Shift, []() { static_cast<EditorApp&>(Application::Get()).GetRenderPipeline().ReloadShaders(); });
        Application::Get().RegisterShortcut(KeyCode::Space, InputMod::Control, [this]() { ToggleContentDrawer(); });

        // --- Setup FTabManager Tab Spawners ---
        auto tabManager = FTabManager::Get();

        tabManager->RegisterTabSpawner("LevelViewport", [this, viewportPanel](const FSpawnTabArgs&) -> Ref<SDockTab> {
            return SNew(SDockTab)
                .tabId("LevelViewport")
                .title("Viewport")
                .icon("eye")
                .content(viewportPanel)
                .widget;
        }, "Viewport", "eye", true);

        tabManager->RegisterTabSpawner("Outliner", [this, outlinerPanel](const FSpawnTabArgs&) -> Ref<SDockTab> {
            return SNew(SDockTab)
                .tabId("Outliner")
                .title("Outliner")
                .icon("list")
                .content(outlinerPanel)
                .widget;
        }, "Outliner", "list", true);

        tabManager->RegisterTabSpawner("Primitives", [this, primitivesPanel](const FSpawnTabArgs&) -> Ref<SDockTab> {
            return SNew(SDockTab)
                .tabId("Primitives")
                .title("Place Actors")
                .icon("cube")
                .content(primitivesPanel)
                .widget;
        }, "Place Actors", "cube", true);

        tabManager->RegisterTabSpawner("Details", [this, detailsPanel](const FSpawnTabArgs&) -> Ref<SDockTab> {
            return SNew(SDockTab)
                .tabId("Details")
                .title("Details")
                .icon("sliders")
                .content(detailsPanel)
                .widget;
        }, "Details", "sliders", true);

        tabManager->RegisterTabSpawner("WorldSettings", [this, worldSettingsPanel](const FSpawnTabArgs&) -> Ref<SDockTab> {
            return SNew(SDockTab)
                .tabId("WorldSettings")
                .title("World Settings")
                .icon("globe")
                .content(worldSettingsPanel)
                .widget;
        }, "World Settings", "globe", true);

        tabManager->RegisterTabSpawner("ContentBrowser", [this, contentBrowserPanel](const FSpawnTabArgs&) -> Ref<SDockTab> {
            return SNew(SDockTab)
                .tabId("ContentBrowser")
                .title("Content Browser")
                .icon("folder")
                .content(contentBrowserPanel)
                .widget;
        }, "Content Browser", "folder", true);

        // --- Declarative Default Layout (UE5 Slate Style) ---
        m_DefaultLayout = FLayout::NewLayout("DefaultEditorLayout");
        auto primaryArea = FLayout::NewPrimaryArea();
        primaryArea->SetOrientation(ESplitDirection::Horizontal);

        auto leftSplit = FSplitter::Create(ESplitDirection::Vertical)
            ->SetSizeCoefficient(0.16f)
            ->Split(FStack::Create()->AddTab("Outliner", ETabState::OpenedTab)->SetSizeCoefficient(0.65f))
            ->Split(FStack::Create()->AddTab("Primitives", ETabState::OpenedTab)->SetSizeCoefficient(0.35f));

        auto centerSplit = FSplitter::Create(ESplitDirection::Vertical)
            ->SetSizeCoefficient(0.56f)
            ->Split(FStack::Create()->AddTab("LevelViewport", ETabState::OpenedTab)->SetSizeCoefficient(0.75f))
            ->Split(FStack::Create()->AddTab("ContentBrowser", ETabState::OpenedTab)->SetSizeCoefficient(0.25f));

        auto rightSplit = FStack::Create()
            ->AddTab("Details", ETabState::OpenedTab)
            ->AddTab("WorldSettings", ETabState::OpenedTab)
            ->SetForegroundTab("Details")
            ->SetSizeCoefficient(0.28f);

        primaryArea->Split(leftSplit)->Split(centerSplit)->Split(rightSplit);
        m_DefaultLayout->AddArea(primaryArea);

        // --- Level Editor Inner DockSpace (Tier 2: Minor Tabs, e.g. Outliner, Viewport, Details) ---
        FDockStyle minorStyle;
        minorStyle.tabHeight = 26.0f;

        auto levelEditorDockSpace = SNew(SDockSpace);
        levelEditorDockSpace->fill();
        levelEditorDockSpace->setDockStyle(minorStyle);
        m_State.LevelEditorDockSpace = levelEditorDockSpace.widget;
        m_State.MainDockSpace = levelEditorDockSpace.widget;
        tabManager->SetMainDockSpace(levelEditorDockSpace.widget);
        tabManager->RestoreLayout(m_DefaultLayout, levelEditorDockSpace.widget);

        // --- Root Major Dock Node (Tier 1: Major Document Tabs - UE5 Style) ---
        FDockStyle majorStyle;
        majorStyle.tabHeight = 36.0f;

        auto rootMajorDockNode = SNew(SDockNode);
        rootMajorDockNode->fill();
        rootMajorDockNode->setDockStyle(majorStyle);

        auto levelEditorTab = SNew(SDockTab)
            .tabId("LevelEditor")
            .title("Level Editor")
            .icon("3d")
            .content(levelEditorDockSpace.widget)
            .majorTab(true)
            .pinned(true)
            .widget;

        rootMajorDockNode->addTab(levelEditorTab, true);

        m_State.MainDockNode = rootMajorDockNode.widget;
        m_State.LevelEditorTab = levelEditorTab;
        m_State.LevelEditorContent = levelEditorDockSpace.widget;

        Ref<Engivix::UI::SButton> drawerBtn;
        Ref<Engivix::UI::SButton> diagBtn;
        Ref<Engivix::UI::SLabel> statsLbl;
        Ref<Engivix::UI::SLabel> diagLbl;
        Ref<Engivix::UI::SImage> diagIcn;

        Ref<Engivix::UI::SLabel> tipsLbl;
        Ref<Engivix::UI::SLabel> autoSaveLbl;
        Ref<Engivix::UI::SImage> autoSaveIcn;
        Ref<Engivix::UI::SHorizontalBox> bgTaskWidget;
        Ref<Engivix::UI::SLabel> bgTaskLbl;
        Ref<Engivix::UI::SProgressBar> bgTaskProg;

        // Mini Background Task widget (hidden when idle)
        SAssignNew(bgTaskWidget, SHorizontalBox)
            .spacing(6.0f)
            + hSlot().autoWidth().vCenter().content(
                SAssignNew(bgTaskProg, SProgressBar)
                    .value(0.2f)
                    .widthOverride(80.0f)
                    .heightOverride(6.0f)
            )
            + hSlot().autoWidth().vCenter().content(
                SAssignNew(bgTaskLbl, SLabel)
                    .text("Importing...")
                    .color(glm::vec4(0.55f, 0.82f, 1.0f, 1.0f))
            );
        bgTaskWidget->setVisibility(Engivix::UI::EVisibility::Collapsed);

        auto bottomBar = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark * 0.82f)
            .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
            .borderThickness(1.0f)
            .heightOverride(24.0f)
            .p(6.0f, 2.0f)
            .content(
                SNew(SHorizontalBox)
                // Left 1: Content Drawer
                + hSlot().autoWidth().vCenter().content(
                    SAssignNew(drawerBtn, SButton)
                        .onClicked([this]() { ToggleContentDrawer(); })
                        .padding(8.0f, 2.0f)
                        .glass()
                        .content(
                            SNew(SHorizontalBox).spacing(5.0f)
                            + hSlot().autoWidth().vCenter().content(
                                SNew(SImage).iconName("folder").size(13.0f, 13.0f).color(glm::vec4(1.0f, 0.85f, 0.35f, 1.0f))
                            )
                            + hSlot().autoWidth().vCenter().content(
                                SNew(SLabel).text("Content Drawer").color(glm::vec4(0.88f, 0.88f, 0.90f, 1.0f))
                            )
                        )
                )
                // Separator
                + hSlot().autoWidth().vCenter().padding(6.0f, 0.0f).content(
                    SNew(SBorder).backgroundColor(glm::vec4(0.26f, 0.26f, 0.28f, 1.0f)).widthOverride(1.0f).heightOverride(14.0f)
                )
                // Left 2: Contextual Tool Tips
                + hSlot().autoWidth().vCenter().content(
                    SNew(SHorizontalBox).spacing(5.0f)
                    + hSlot().autoWidth().vCenter().content(
                        SNew(SImage).iconName("info").size(12.0f, 12.0f).color(glm::vec4(0.55f, 0.60f, 0.68f, 1.0f))
                    )
                    + hSlot().autoWidth().vCenter().content(
                        SAssignNew(tipsLbl, SLabel)
                            .text("Gizmo Translate: Drag Axis | Hold Shift: Move Camera with Object | Hold Alt: Duplicate | End: Snap to Ground")
                            .color(glm::vec4(0.72f, 0.75f, 0.78f, 1.0f))
                    )
                )
                // Spacer 1
                + hSlot().fill().content(SNew(SSpacer))
                // Center: AutoSave indicator + Background Tasks
                + hSlot().autoWidth().vCenter().padding(12.0f, 0.0f).content(
                    SNew(SHorizontalBox).spacing(8.0f)
                    + hSlot().autoWidth().vCenter().content(
                        SNew(SHorizontalBox).spacing(5.0f)
                        + hSlot().autoWidth().vCenter().content(
                            SAssignNew(autoSaveIcn, SImage).iconName("check").size(12.0f, 12.0f).color(glm::vec4(0.40f, 0.85f, 0.55f, 1.0f))
                        )
                        + hSlot().autoWidth().vCenter().content(
                            SAssignNew(autoSaveLbl, SLabel)
                                .text("Saved just now")
                                .color(glm::vec4(0.65f, 0.82f, 0.68f, 1.0f))
                        )
                    )
                    + hSlot().autoWidth().vCenter().content(bgTaskWidget)
                )
                // Spacer 2
                + hSlot().fill().content(SNew(SSpacer))
                // Right 1: Performance / GPU / RAM / VRAM
                + hSlot().autoWidth().vCenter().padding(0.0f, 0.0f, 8.0f, 0.0f).content(
                    SAssignNew(statsLbl, SLabel)
                        .text("60 FPS (16.6 ms) | GPU: 2.8 ms | RAM: 512 MB | VRAM: 720 MB")
                        .color(glm::vec4(0.60f, 0.62f, 0.66f, 1.0f))
                )
                // Separator
                + hSlot().autoWidth().vCenter().padding(4.0f, 0.0f).content(
                    SNew(SBorder).backgroundColor(glm::vec4(0.26f, 0.26f, 0.28f, 1.0f)).widthOverride(1.0f).heightOverride(14.0f)
                )
                // Right 2: Scene Doctor Alert Badge Button
                + hSlot().autoWidth().vCenter().content(
                    SAssignNew(diagBtn, SButton)
                        .onClicked([this]() { ToggleDiagnosticsPopup(); })
                        .padding(6.0f, 2.0f)
                        .glass()
                        .content(
                            SNew(SHorizontalBox).spacing(5.0f)
                            + hSlot().autoWidth().vCenter().content(
                                SAssignNew(diagIcn, SImage).iconName("check").size(12.0f, 12.0f).color(glm::vec4(0.3f, 0.85f, 0.4f, 1.0f))
                            )
                            + hSlot().autoWidth().vCenter().content(
                                SAssignNew(diagLbl, SLabel).text("Doctor: OK").color(glm::vec4(0.5f, 0.9f, 0.5f, 1.0f))
                            )
                        )
                )
            );
        m_State.ContentDrawerButton = drawerBtn;
        m_State.DiagnosticsButton = diagBtn;
        m_State.DiagnosticsIcon = diagIcn;
        m_State.DiagnosticsLabel = diagLbl;
        m_State.PerformanceStatsLabel = statsLbl;
        m_State.ToolTipsLabel = tipsLbl;
        m_State.AutoSaveStatusLabel = autoSaveLbl;
        m_State.AutoSaveIcon = autoSaveIcn;
        m_State.BackgroundTaskWidget = bgTaskWidget;
        m_State.BackgroundTaskLabel = bgTaskLbl;
        m_State.BackgroundProgressBar = bgTaskProg;

        return SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .padding(0)
            .content(
                SNew(SVerticalBox)
                + vSlot().autoHeight().content(menuBar)
                + vSlot().fill().content(rootMajorDockNode)
                + vSlot().autoHeight().content(bottomBar)
            );
    }

    void EditorUI::TryInvokePanel(const std::string& tabId) {
        if (m_State.LevelEditorTab) {
            if (auto rootNode = m_State.MainDockNode.lock()) {
                rootNode->setActiveTab(m_State.LevelEditorTab);
            }
        }
        Engivix::UI::FTabManager::Get()->TryInvokeTab(tabId);
    }

    void EditorUI::ResetLayout() {
        if (auto levelDock = m_State.LevelEditorDockSpace.lock()) {
            if (m_DefaultLayout) {
                Engivix::UI::FTabManager::Get()->RestoreLayout(m_DefaultLayout, levelDock);
                OutlinerPanel::Refresh(this);
                DetailsPanel::Refresh(this);
                WorldSettingsPanel::Refresh(this);
                ENG_CORE_INFO("Level Editor layout reset to default layout.");
            }
        }
        if (auto rootNode = m_State.MainDockNode.lock()) {
            if (m_State.LevelEditorTab) {
                rootNode->setActiveTab(m_State.LevelEditorTab);
            }
        }
    }

    void EditorUI::SetBackgroundTaskStatus(const std::string& taskName, float progressFraction) {
        std::lock_guard<std::mutex> lock(s_BackgroundTaskStatus.Mutex);
        s_BackgroundTaskStatus.Active = true;
        s_BackgroundTaskStatus.TaskName = taskName;
        s_BackgroundTaskStatus.Progress = progressFraction;
    }

    void EditorUI::ClearBackgroundTaskStatus() {
        std::lock_guard<std::mutex> lock(s_BackgroundTaskStatus.Mutex);
        s_BackgroundTaskStatus.Active = false;
        s_BackgroundTaskStatus.TaskName.clear();
        s_BackgroundTaskStatus.Progress = -1.0f;
    }

    void EditorUI::ShowNotification(const std::string& message, int type) {
        auto toast = CreateRef<Engivix::UI::SToast>();
        toast->message(message).type((Engivix::UI::EToastType)type);
        float width = (float)Application::Get().GetWindow().GetWidth();
        float height = (float)Application::Get().GetWindow().GetHeight();
        Engivix::UI::PopupManager::get().addPopup(toast).anchorPoint({width / 2.0f, height - 100.0f}).orientation(Engivix::UI::EPopupOrientation::Above).autoFlip(false);
    }

    std::string EditorUI::GetUserSettingsPath() const {
        if (m_State.ProjectPath.empty()) return "";
        return m_State.ProjectPath + ".user";
    }

    void EditorUI::SaveUserSettings() {
        std::string path = GetUserSettingsPath();
        const std::string layoutPath = "Saved/EditorLayout.json";

        nlohmann::json j;

        // 0. Last active project path
        j["last_project"] = m_State.ProjectPath;

        // 1. Layout state: Inner Minor DockSpace (LevelEditorDockSpace)
        auto mainSpace = m_State.MainDockSpace.lock();
        if (mainSpace) {
            j["dock_layout"] = mainSpace->saveLayout();
        }

        // 2. Layout state: Root Major DockNode (Major document tabs: Level Editor, Scene Doctor, Material Editor, UI Editor, etc.)
        if (auto mainNode = m_State.MainDockNode.lock()) {
            j["major_dock_layout"] = mainNode->saveState();
        }

        // 3. Camera state
        auto& camera = m_State.Camera;
        const auto& focalPoint = camera.GetFocalPoint();
        j["camera"]["focal_x"] = focalPoint.x;
        j["camera"]["focal_y"] = focalPoint.y;
        j["camera"]["focal_z"] = focalPoint.z;
        j["camera"]["distance"] = camera.GetDistance();
        j["camera"]["pitch"] = camera.GetPitch();
        j["camera"]["yaw"] = camera.GetYaw();

        // 4. UI Active file path
        j["ui_active_file"] = m_State.UIActiveFilePath;

        // Always save layout to Saved/EditorLayout.json
        try {
            if (!std::filesystem::exists("Saved")) {
                std::filesystem::create_directories("Saved");
            }
            std::ofstream layoutFile(layoutPath);
            if (layoutFile.is_open()) {
                layoutFile << j.dump(4);
            }
        } catch (const std::exception& e) {
            ENG_CORE_ERROR("Failed to save editor layout to {}: {}", layoutPath, e.what());
        }

        // Also save to project user settings if path exists
        if (!path.empty()) {
            try {
                std::ofstream file(path);
                if (file.is_open()) {
                    file << j.dump(4);
                }
            } catch (const std::exception& e) {
                ENG_CORE_ERROR("Failed to save user settings: {}", e.what());
            }
        }
    }

    void EditorUI::LoadUserSettings() {
        std::string path = GetUserSettingsPath();
        const std::string layoutPath = "Saved/EditorLayout.json";

        nlohmann::json j;
        bool loaded = false;

        // 1. Try project-specific user settings first if present
        if (!path.empty() && std::filesystem::exists(path)) {
            try {
                std::ifstream file(path);
                if (file.is_open()) {
                    j = nlohmann::json::parse(file);
                    loaded = true;
                }
            } catch (const std::exception& e) {
                ENG_CORE_WARN("Failed to load project user settings: {}", e.what());
            }
        }

        // 2. Fall back to Saved/EditorLayout.json if not loaded from project file
        if (!loaded && std::filesystem::exists(layoutPath)) {
            try {
                std::ifstream file(layoutPath);
                if (file.is_open()) {
                    j = nlohmann::json::parse(file);
                    loaded = true;
                }
            } catch (const std::exception& e) {
                ENG_CORE_WARN("Failed to load layout from {}: {}", layoutPath, e.what());
            }
        }

        if (!loaded) return;

        // 1. Load Camera State
        if (j.contains("camera")) {
            auto& camJson = j["camera"];
            auto& camera = m_State.Camera;
            if (camJson.contains("focal_x") && camJson.contains("focal_y") && camJson.contains("focal_z")) {
                glm::vec3 focalPoint;
                focalPoint.x = camJson["focal_x"].get<float>();
                focalPoint.y = camJson["focal_y"].get<float>();
                focalPoint.z = camJson["focal_z"].get<float>();
                camera.SetFocalPoint(focalPoint);
            }
            if (camJson.contains("distance")) {
                camera.SetDistance(camJson["distance"].get<float>());
            }
            if (camJson.contains("pitch")) {
                camera.SetPitch(camJson["pitch"].get<float>());
            }
            if (camJson.contains("yaw")) {
                camera.SetYaw(camJson["yaw"].get<float>());
            }
        }

        // 2. Load UI Active File Path
        if (j.contains("ui_active_file")) {
            m_State.UIActiveFilePath = j["ui_active_file"].get<std::string>();
        }

        // 3. Spawner covering Major & Minor Tabs (Scene Doctor, UI Sequencer / Editor, Material Editor, etc.)
        auto tabSpawner = [this](const std::string& id) -> Ref<Engivix::UI::SDockTab> {
            if (id == "LevelEditor") {
                return m_State.LevelEditorTab;
            }
            else if (id == "Outliner" || id == "Primitives" || id == "LevelViewport" || id == "Details" || id == "WorldSettings" || id == "ContentBrowser") {
                return Engivix::UI::FTabManager::Get()->SpawnTab(id);
            }
            else if (id == "SceneDoctor") {
                SceneDoctorPanel::ShowInTab(this);
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("SceneDoctor");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id == "ContentBrowserTab") {
                ContentBrowserPanel::ShowInTab(this);
                if (auto dockSpace = m_State.MainDockSpace.lock()) {
                    if (auto root = dockSpace->getRootNode()) {
                        auto tab = root->findTabById("ContentBrowserTab");
                        if (tab) { root->removeTab(tab); return tab; }
                    }
                }
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("ContentBrowserTab");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id == "ProjectSettings") {
                ProjectSettingsPanel::ShowInTab(this);
                if (auto dockSpace = m_State.MainDockSpace.lock()) {
                    if (auto root = dockSpace->getRootNode()) {
                        auto tab = root->findTabById("ProjectSettings");
                        if (tab) { root->removeTab(tab); return tab; }
                    }
                }
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("ProjectSettings");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id == "EditorSettings") {
                EditorSettingsPanel::ShowInTab(this);
                if (auto dockSpace = m_State.MainDockSpace.lock()) {
                    if (auto root = dockSpace->getRootNode()) {
                        auto tab = root->findTabById("EditorSettings");
                        if (tab) { root->removeTab(tab); return tab; }
                    }
                }
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("EditorSettings");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id == "UIEditorTab") {
                if (!m_State.UIActiveFilePath.empty() && std::filesystem::exists(m_State.UIActiveFilePath)) {
                    UIEditorPanel::OpenAsset(this, m_State.UIActiveFilePath);
                } else {
                    UIEditorPanel::ShowInTab(this);
                }
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("UIEditorTab");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id == "SkyBuilder" || id == "SkyBuilderTab") {
                SkyBuilderPanel::ShowInTab(this);
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("SkyBuilderTab");
                    if (!tab) tab = mainNode->findTabById("SkyBuilder");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id == "AssetGarbageCollector") {
                AssetGarbageCollectorPanel::ShowInTab(this);
                if (auto mainNode = m_State.MainDockNode.lock()) {
                    auto tab = mainNode->findTabById("AssetGarbageCollector");
                    if (tab) { mainNode->removeTab(tab); return tab; }
                }
            }
            else if (id.rfind("BlueprintEditorTab_", 0) == 0) {
                std::string filePath = id.substr(19); // Length of "BlueprintEditorTab_" is 19
                if (!filePath.empty() && std::filesystem::exists(filePath)) {
                    BlueprintEditorPanel::OpenAsset(this, filePath);
                    if (auto mainNode = m_State.MainDockNode.lock()) {
                        auto tab = mainNode->findTabById(id);
                        if (tab) { mainNode->removeTab(tab); return tab; }
                    }
                }
            }
            else if (id.rfind("MaterialEditorTab_", 0) == 0) {
                std::string filePath = id.substr(18); // Length of "MaterialEditorTab_" is 18
                if (!filePath.empty() && std::filesystem::exists(filePath)) {
                    MaterialEditorPanel::OpenAsset(this, filePath);
                    if (auto mainNode = m_State.MainDockNode.lock()) {
                        auto tab = mainNode->findTabById(id);
                        if (tab) { mainNode->removeTab(tab); return tab; }
                    }
                }
            }
            else if (id.rfind("ScriptEditorTab_", 0) == 0) {
                std::string filePath = id.substr(16); // Length of "ScriptEditorTab_" is 16
                if (!filePath.empty() && std::filesystem::exists(filePath)) {
                    ScriptEditorPanel::OpenAsset(this, filePath);
                    if (auto mainNode = m_State.MainDockNode.lock()) {
                        auto tab = mainNode->findTabById(id);
                        if (tab) { mainNode->removeTab(tab); return tab; }
                    }
                }
            }
            return nullptr;
        };

        // 4. Load Layout State: Inner Level Editor DockSpace
        auto mainSpace = m_State.MainDockSpace.lock();
        if (mainSpace && j.contains("dock_layout")) {
            std::string layoutDump = j["dock_layout"].dump();
            if (layoutDump.find("\"LevelEditor\"") != std::string::npos) {
                // Migrate old single-tab layout to the new Slate individual tab layout
                ENG_CORE_INFO("Migrating legacy single-tab layout to UE5-style multi-tab layout.");
                Engivix::UI::FTabManager::Get()->RestoreLayout(m_DefaultLayout, mainSpace);
                OutlinerPanel::Refresh(this);
                DetailsPanel::Refresh(this);
                WorldSettingsPanel::Refresh(this);
            } else {
                try {
                    mainSpace->loadLayout(j["dock_layout"], tabSpawner);
                    OutlinerPanel::Refresh(this);
                    DetailsPanel::Refresh(this);
                    WorldSettingsPanel::Refresh(this);
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("Failed to load dock layout state: {}", e.what());
                }
            }
        }

        // 5. Load Major Document Tabs State (Root Major Dock Node)
        if (auto mainNode = m_State.MainDockNode.lock()) {
            if (j.contains("major_dock_layout")) {
                try {
                    mainNode->loadState(j["major_dock_layout"], tabSpawner);
                    // Ensure LevelEditor tab is always present and attached
                    if (!mainNode->findTabById("LevelEditor") && m_State.LevelEditorTab) {
                        mainNode->addTab(m_State.LevelEditorTab, true);
                    }
                } catch (const std::exception& e) {
                    ENG_CORE_ERROR("Failed to load major dock layout state: {}", e.what());
                }
            }
        }
    }
}
