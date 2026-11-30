#pragma once

#include "Engivix/Core.h"

#include "AssetViewportClient.h"
#include "Editor/Panels/BlueprintEditorPanel/BlueprintEditorPanel.h"
#include "Editor/LevelViewport/Gizmo/Gizmo.h"

namespace Engivix {

    /**
     * Interactive UE5-grade viewport client for the Blueprint Editor.
     * Extends AssetViewportClient (which handles 3D rendering) and adds:
     *  - Full Camera controls: orbit (right-click / Alt+LMB), pan (middle-click), zoom (scroll), WASD flight
     *  - Component picking: ray-based left-click selection of blueprint components (hierarchically aware)
     *  - 3D Interactive Transform Gizmos: Translate (W), Rotate (E), Scale (R) with grid snapping
     *  - Coordinate space: World / Local toggle
     *  - Keyboard shortcuts: W, E, R (Gizmo modes), F (Focus on component), Delete / Backspace (Delete component)
     *  - Direct live synchronization with Details and Components panels
     */
    class ENG_EDITOR_CORE_API BlueprintViewportClient : public AssetViewportClient {
    public:
        BlueprintViewportClient();

        // Input handling overrides
        virtual Engivix::UI::FReply OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual Engivix::UI::FReply OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void OnMouseCaptureLost() override;
        virtual Engivix::UI::FReply OnKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) override;
        virtual Engivix::UI::FReply OnMouseWheel(float delta) override;
        
        virtual void OnTick(float deltaTime) override;
        virtual void UpdateCamera(float deltaTime) override;
        virtual void OnRenderGizmos() override;

        // Link to blueprint editor state for component picking and selection
        void SetBlueprintState(std::weak_ptr<BlueprintEditorPanel::State> state) { m_BPState = state; }

        // Gizmo mode controls
        void SetGizmoMode(Engivix::UI::GizmoMode mode);
        Engivix::UI::GizmoMode GetGizmoMode() const { return m_GizmoMode; }
        
        void SetWorldSpace(bool worldSpace);
        bool IsWorldSpace() const { return m_isWorldSpace; }

        void SetGridSnapping(bool enabled) { m_gridSnappingEnabled = enabled; }
        bool IsGridSnapping() const { return m_gridSnappingEnabled; }

        void SetGridSnapSize(float size) { m_gridSnapSize = size; }
        float GetGridSnapSize() const { return m_gridSnapSize; }
        void CycleGridSnapSize();

        Engivix::UI::GizmoType GetActiveGizmo() const { return m_isDraggingGizmo ? m_activeGizmo : Engivix::UI::GizmoType::None; }
        bool IsDraggingGizmo() const { return m_isDraggingGizmo; }

        // Camera speed controls
        void CycleCameraSpeed() { m_Camera.CycleSpeed(); }
        float GetCameraSpeed() const { return m_Camera.GetSpeed(); }

        // Viewport actions
        void FocusOnSelected();
        void ResetCamera();
        void DeleteSelectedComponent();

        static glm::mat4 GetComponentWorldTransformHelper(const BlueprintAsset::BlueprintComponentNode& compNode, const std::vector<BlueprintAsset::BlueprintComponentNode>& components);
        static glm::mat4 GetParentWorldTransformHelper(const BlueprintAsset::BlueprintComponentNode& compNode, const std::vector<BlueprintAsset::BlueprintComponentNode>& components);

    private:
        bool hitTestGizmo(const glm::vec2& mousePos, Engivix::UI::GizmoType& outType);
        std::string PickComponent(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent);

        std::weak_ptr<BlueprintEditorPanel::State> m_BPState;

        // Gizmo & Transform manipulation state
        Engivix::UI::GizmoMode m_GizmoMode = Engivix::UI::GizmoMode::Translate;
        Engivix::UI::GizmoType m_activeGizmo = Engivix::UI::GizmoType::None;
        Engivix::UI::GizmoType m_hoveredGizmo = Engivix::UI::GizmoType::None;
        bool m_isDraggingGizmo = false;
        bool m_isWorldSpace = false;
        bool m_gridSnappingEnabled = true;
        float m_gridSnapSize = 10.0f;
        float m_rotationSnapAngle = 15.0f;
        float m_scaleSnapSize = 0.25f;

        glm::vec2 m_lastMousePos{0.0f};
        glm::vec3 m_InitialPosition{0.0f};
        glm::vec3 m_InitialRotation{0.0f};
        glm::vec3 m_InitialScale{1.0f};
        glm::vec3 m_UnsnappedPosition{0.0f};
        glm::vec3 m_UnsnappedRotation{0.0f};
        glm::vec3 m_UnsnappedScale{1.0f};
    };

}
