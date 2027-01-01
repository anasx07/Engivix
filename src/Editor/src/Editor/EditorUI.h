#pragma once
#include <memory>
#include <string>
#include <functional>
#include <vector>
#include <algorithm>
#include "Engivix/Core.h"
#include "Engivix/Input.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Renderer/Shader.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Renderer/NVRHI/NVRHIDefs.h"
#include <entt/entt.hpp>
#include "EngivixUI/Runtime/Core/Base/SWidget.h"
#include "EngivixUI/Runtime/Widgets/Data/STreeView.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include <glm/glm.hpp>
#include "Editor/EditorCamera.h"
#include "Editor/LevelViewport/Gizmo/Gizmo.h"

namespace Engivix::UI {
    class SContentBrowser;
    class STreeView;
    class STextBlock;
    class SVerticalBox;
    class SDockNode;
    class SDockSpace;
    class SDockTab;
    class SBox;
    class SBorder;
    class SPopup;
    struct FTreeNode;
    class SButton;
    class SLabel;
    class SImage;
    class SProgressBar;
    class FLayout;
}

namespace Engivix {

    class Scene;
    class Texture2D;
    class SViewportWidget;

    struct SelectionState {
        std::vector<entt::entity> SelectedEntities;
        std::vector<std::vector<entt::entity>> SelectionHistory; // Simple history
        std::function<void()> onSelectionChanged;
        std::vector<std::function<void()>> SelectionChangedCallbacks;

        void AddSelectionChangedCallback(std::function<void()> cb) {
            SelectionChangedCallbacks.push_back(cb);
        }

        void TriggerSelectionChanged() {
            if (onSelectionChanged) onSelectionChanged();
            // Snapshot to avoid iterator invalidation if a callback registers/modifies callbacks
            auto callbacksSnapshot = SelectionChangedCallbacks;
            for (const auto& cb : callbacksSnapshot) {
                if (cb) cb();
            }
        }

        void ClearSelectionAndHistory() {
            SelectedEntities.clear();
            SelectionHistory.clear();
            TriggerSelectionChanged();
        }

        entt::entity GetPrimary() const {
            return SelectedEntities.empty() ? entt::null : SelectedEntities.front();
        }

        void SetSelection(entt::entity e) {
            if (!SelectedEntities.empty()) {
                SelectionHistory.push_back(SelectedEntities);
                if (SelectionHistory.size() > 10) SelectionHistory.erase(SelectionHistory.begin());
            }
            SelectedEntities.clear();
            if (e != entt::null) SelectedEntities.push_back(e);
            TriggerSelectionChanged();
        }

        void SetSelection(entt::null_t) {
            SetSelection(static_cast<entt::entity>(entt::null));
        }

        void SetSelection(const std::vector<entt::entity>& entities) {
            if (!SelectedEntities.empty()) {
                SelectionHistory.push_back(SelectedEntities);
                if (SelectionHistory.size() > 10) SelectionHistory.erase(SelectionHistory.begin());
            }
            SelectedEntities = entities;
            SelectedEntities.erase(
                std::remove(SelectedEntities.begin(), SelectedEntities.end(), entt::null),
                SelectedEntities.end()
            );
            TriggerSelectionChanged();
        }

        void AddToSelection(entt::entity e) {
            if (e == entt::null) return;
            if (std::find(SelectedEntities.begin(), SelectedEntities.end(), e) == SelectedEntities.end())
                SelectedEntities.push_back(e);
            TriggerSelectionChanged();
        }

        void AddToSelection(const std::vector<entt::entity>& entities) {
            bool changed = false;
            for (auto e : entities) {
                if (e == entt::null) continue;
                if (std::find(SelectedEntities.begin(), SelectedEntities.end(), e) == SelectedEntities.end()) {
                    SelectedEntities.push_back(e);
                    changed = true;
                }
            }
            if (changed) {
                TriggerSelectionChanged();
            }
        }

        void ToggleSelection(entt::entity e) {
            if (e == entt::null) return;
            auto it = std::find(SelectedEntities.begin(), SelectedEntities.end(), e);
            if (it != SelectedEntities.end())
                SelectedEntities.erase(it);
            else
                SelectedEntities.push_back(e);
            TriggerSelectionChanged();
        }

        bool HasSelection() const {
            return !SelectedEntities.empty();
        }
    };

    struct EditorUIState {
        std::shared_ptr<Framebuffer> Framebuffer;
        std::shared_ptr<SelectionState> Selection;
        WeakRef<Engivix::UI::STreeView> OutlinerTree;
        std::string OutlinerFilter;
        WeakRef<Engivix::UI::STextBlock> ViewportTitle;
        WeakRef<Engivix::UI::SVerticalBox> DetailsContent;
        WeakRef<Engivix::UI::SVerticalBox> WorldSettingsContent;
        WeakRef<Engivix::UI::SContentBrowser> ContentBrowser;
        WeakRef<Engivix::UI::SDockNode> MainDockNode;
        WeakRef<Engivix::UI::SDockSpace> LevelEditorDockSpace;
        WeakRef<Engivix::UI::SDockSpace> MainDockSpace;
        WeakRef<SViewportWidget> Viewport;
        glm::vec4 ViewportRect = {0, 0, 1280, 720};
        EditorCamera Camera;
        bool SplitLayout = false;
        std::shared_ptr<Engivix::Framebuffer> TopFramebuffer;
        std::shared_ptr<Engivix::Framebuffer> FrontFramebuffer;
        std::shared_ptr<Engivix::Framebuffer> SideFramebuffer;
        WeakRef<SViewportWidget> TopViewport;
        WeakRef<SViewportWidget> FrontViewport;
        WeakRef<SViewportWidget> SideViewport;
        bool ViewportHovered = false;

        Engivix::UI::GizmoMode ActiveGizmoMode = Engivix::UI::GizmoMode::Translate;
        bool ViewWireframe = false;
        bool ViewUnlit = false;

        // NVRHI Viewport & Rendering Transition (Direct3D 12 default on Windows)
        bool UseNVRHIViewport = true;
        NVRHIBackend ActiveRHIBackend = NVRHIBackend::D3D12;
        std::shared_ptr<class NVRHIViewport> NvrhiViewport;
        std::shared_ptr<class NVRHIViewport> NvrhiTopViewport;
        std::shared_ptr<class NVRHIViewport> NvrhiFrontViewport;
        std::shared_ptr<class NVRHIViewport> NvrhiSideViewport;
        std::shared_ptr<class NVRHISceneRenderer> NvrhiSceneRenderer;
        std::shared_ptr<class NVRHIViewport> NvrhiCameraPreviewViewport;
        std::shared_ptr<class NVRHISceneRenderer> NvrhiCameraPreviewRenderer;
        std::shared_ptr<class NVRHISceneRenderer> NvrhiAuxSceneRenderer;
        bool CameraPreviewDismissed = false;
        entt::entity LastSelectedCameraEntity = entt::null;

        Ref<Engivix::UI::SDockTab> LevelEditorTab;
        Ref<Engivix::UI::SWidget> LevelEditorContent;
        Ref<Texture2D> LightIcon;
        AssetHandle CameraMesh = 0;
        AssetHandle SunMesh = 0;

        // Editor-only directional light (illuminates gizmo/icon models, not scene geometry)
        struct EditorLightSettings {
            glm::vec3 Direction  = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.6f));
            glm::vec3 Color      = glm::vec3(1.0f, 1.0f, 1.0f);
            float     Intensity  = 1.2f;
            bool      Enabled    = true;
        } EditorLight;

        bool ShowTriad = true; // Toggle orientation triad HUD visibility
        bool ShowViewportGrid = true; // Toggle 3D viewport floor grid overlay visibility

        // UI Editor State
        Ref<Engivix::UI::STreeView> UIWidgetTree;
        Ref<Engivix::UI::SBox> UIDesignerCanvas;
        Ref<Engivix::UI::SVerticalBox> UIInspectorContent;
        Ref<Engivix::UI::FTreeNode> UISelectedNode;
        Ref<Engivix::UI::FTreeNode> UICanvasRoot;
        Ref<Engivix::UI::SBorder> UIDesignerContent;
        bool UIIsLivePreview = false;
        std::string UIActiveFilePath;
        bool UIIsDirty = false;
        WeakRef<Engivix::UI::SDockTab> UITab;

        std::shared_ptr<Engivix::Framebuffer> CameraPreviewFramebuffer;
        std::string ProjectPath;
        WeakRef<Engivix::UI::SPopup> ContentDrawerPopup;
        WeakRef<Engivix::UI::SButton> ContentDrawerButton;
        WeakRef<Engivix::UI::SPopup> DiagnosticsPopup;
        WeakRef<Engivix::UI::SButton> DiagnosticsButton;
        WeakRef<Engivix::UI::SLabel> DiagnosticsLabel;
        WeakRef<Engivix::UI::SImage> DiagnosticsIcon;
        WeakRef<Engivix::UI::SLabel> PerformanceStatsLabel;
        WeakRef<Engivix::UI::SLabel> ToolTipsLabel;
        WeakRef<Engivix::UI::SLabel> AutoSaveStatusLabel;
        WeakRef<Engivix::UI::SImage> AutoSaveIcon;
        WeakRef<Engivix::UI::SWidget> BackgroundTaskWidget;
        WeakRef<Engivix::UI::SLabel> BackgroundTaskLabel;
        WeakRef<Engivix::UI::SProgressBar> BackgroundProgressBar;
        float PerformanceUpdateTimer = 0.0f;
    };

    class ENG_EDITOR_CORE_API EditorUI {
    public:
        EditorUI();
        ~EditorUI();

        /// Build the Editor UI for a specific project folder
        /// @param projectPath The project folder to open
        /// @param onBackToWelcome Callback to return to the Welcome Screen
        Ref<Engivix::UI::SWidget> Build(
            const std::string& projectPath = "",
            const std::string& activeLevelPath = "",
            std::function<void()> onBackToWelcome = nullptr
        );

        void OnRenderEditor(std::shared_ptr<Scene> scene);
        void RenderViewportOverlays(std::shared_ptr<Scene> scene, std::shared_ptr<Framebuffer> fb, const glm::mat4& view, const glm::mat4& proj);
        void ShowSaveAsModal(const std::string& projectPath);
        void ShowCreateLevelModal(const std::string& projectPath, const std::string& saveDir = "");
        glm::vec4 GetViewportRect() const { return m_State.ViewportRect; }
        std::shared_ptr<Framebuffer> GetFramebuffer() const { return m_State.Framebuffer; }
        std::shared_ptr<SelectionState> GetSelectionState() const { return m_State.Selection; }
        class EditorCamera& GetEditorCamera() { return m_State.Camera; }
        bool IsViewportHovered() const {
            if (!m_State.ViewportHovered) return false;
            if (m_State.ViewportRect.z > 1.0f && m_State.ViewportRect.w > 1.0f) {
                glm::vec2 mousePos = Engivix::Input::GetMousePosition();
                return (mousePos.x >= m_State.ViewportRect.x &&
                        mousePos.x <= m_State.ViewportRect.x + m_State.ViewportRect.z &&
                        mousePos.y >= m_State.ViewportRect.y &&
                        mousePos.y <= m_State.ViewportRect.y + m_State.ViewportRect.w);
            }
            return m_State.ViewportHovered;
        }
        void SetViewportHovered(bool hovered) { m_State.ViewportHovered = hovered; }
        Ref<Engivix::UI::SContentBrowser> GetContentBrowser() const;
        void ToggleContentDrawer();
        void ToggleDiagnosticsPopup();
        Ref<Engivix::UI::SWidget> BuildDiagnosticsWidget();
        void UpdateDiagnosticsStatusBar(float deltaTime);
        
        static void ShowNotification(const std::string& message, int type = 0); // 0=Info, 1=Success, 2=Warning, 3=Error
        static void SetBackgroundTaskStatus(const std::string& taskName, float progressFraction = -1.0f);
        static void ClearBackgroundTaskStatus();

        void SaveUserSettings();
        void LoadUserSettings();
        std::string GetUserSettingsPath() const;

        EditorUIState& GetState() { return m_State; }

        void TryInvokePanel(const std::string& tabId);
        void ResetLayout();
        std::shared_ptr<Engivix::UI::FLayout> GetDefaultLayout() const { return m_DefaultLayout; }

    private:
        EditorUIState m_State;
        struct EditorEventListener* m_EventListener;
        bool m_EventsSubscribed = false;
        std::shared_ptr<Engivix::UI::FLayout> m_DefaultLayout;

        // Screen-Space Post-Process Selection Outline
        std::shared_ptr<Engivix::Framebuffer> m_SelectionMaskFB;
        Ref<Engivix::Shader> m_SelectionSilhouetteShader;
        Ref<Engivix::Shader> m_SelectionOutlineShader;
        void RenderSelectionOutline(std::shared_ptr<Scene> scene, std::shared_ptr<Framebuffer> fb, const glm::mat4& view, const glm::mat4& proj);
    };

}
