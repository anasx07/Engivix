#pragma once

#include "Engivix/Core.h"

#include "IViewportClient.h"
#include "Engivix/Scene/Components.h"
#include "Editor/LevelViewport/Gizmo/Gizmo.h"
#include <memory>
#include <string>
#include <unordered_map>
#include "Engivix/Core/CommandHistory.h"
#include <nlohmann/json.hpp>

namespace Engivix {
    struct SelectionState;
    class Scene;
    class EditorCamera;
}

namespace Engivix {

    class SViewportWidget;
    class ENG_EDITOR_CORE_API AltDuplicateDragCommand : public ICommand {
    public:
        AltDuplicateDragCommand(
            std::shared_ptr<Scene> scene,
            const std::vector<entt::entity>& originalEntities,
            const std::vector<entt::entity>& clonedEntities,
            std::shared_ptr<SelectionState> selectionState
        );

        virtual void Execute() override;
        virtual void Undo() override;
        virtual std::string GetDescription() const override;

        const std::vector<entt::entity>& GetClonedEntities() const { return m_ClonedEntities; }
        const std::vector<entt::entity>& GetOriginalEntities() const { return m_OriginalEntities; }

    private:
        std::shared_ptr<Scene> m_Scene;
        std::vector<entt::entity> m_OriginalEntities;
        std::vector<entt::entity> m_ClonedEntities;
        std::shared_ptr<SelectionState> m_SelectionState;
        std::vector<nlohmann::json> m_StoredSnapshots;
        bool m_ExecutedOnce = false;
    };

    enum class ViewportType {
        Perspective,
        Top,
        Front,
        Side
    };

    class ENG_EDITOR_CORE_API LevelViewportClient : public IViewportClient {
    public:
        LevelViewportClient(std::shared_ptr<Engivix::SelectionState> selectionState);

        void SetType(ViewportType type) { m_Type = type; }
        ViewportType GetType() const { return m_Type; }

        glm::mat4 GetViewMatrix() const;
        glm::mat4 GetProjectionMatrix() const;
        glm::mat4 GetViewProjection() const;

        virtual void SetViewportWidget(WeakRef<SViewportWidget> widget) override { m_ViewportWidget = widget; }
        virtual void SetViewportRect(const glm::vec4& rect) override;

        virtual void OnTick(float deltaTime) override;
        virtual void OnViewportResized(uint32_t width, uint32_t height) override;

        virtual bool CanAcceptDrop(const Engivix::UI::FDragDropEvent& event) const override;
        virtual bool OnDrop(const Engivix::UI::FDragDropEvent& event) override;

        virtual Engivix::UI::FReply OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual Engivix::UI::FReply OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual Engivix::UI::FReply OnKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) override;
        virtual Engivix::UI::FReply OnMouseWheel(float delta) override;

        void setGridSnapping(bool enabled) { m_gridSnappingEnabled = enabled; }
        void setGridSnapSize(float size) { m_gridSnapSize = size; }
        void setWorldSpace(bool worldSpace) { m_isWorldSpace = worldSpace; }

        bool isGridSnapping() const { return m_gridSnappingEnabled; }
        float getGridSnapSize() const { return m_gridSnapSize; }
        bool isWorldSpace() const { return m_isWorldSpace; }
        UI::GizmoType getActiveGizmo() const { return m_activeGizmo; }
        virtual bool IsDraggingGizmo() const override { return m_isDraggingGizmo; }

        void SnapSelectedToFloor(std::shared_ptr<Engivix::Scene> sceneOverride = nullptr);
        void SnapSelectedToSurface(std::shared_ptr<Engivix::Scene> sceneOverride = nullptr);
        void PhysicsDropSelected(std::shared_ptr<Engivix::Scene> sceneOverride = nullptr);
        void FocusSelected(std::shared_ptr<Engivix::Scene> sceneOverride = nullptr);

        struct FoliageScatterSettings {
            bool Enabled = false;
            float BrushRadius = 4.0f;
            int Density = 3;
            float MinScale = 0.8f;
            float MaxScale = 1.2f;
            bool RandomYaw = true;
            bool AlignToNormal = true;
            float PaintSpacing = 1.5f;
            std::vector<std::string> MeshAssets;
            std::string SelectedPrimitive = "Cube";
        };

        void SetFoliageMode(bool enabled);
        bool IsFoliageMode() const { return m_foliageSettings.Enabled; }
        FoliageScatterSettings& GetFoliageSettings() { return m_foliageSettings; }
        const FoliageScatterSettings& GetFoliageSettings() const { return m_foliageSettings; }
        void PaintFoliageAt(const glm::vec2& mousePos);
        bool GetFoliageBrushInfo(glm::vec3& outCenter, glm::vec3& outNormal, float& outRadius) const;

        void RotateSunStart();
        void RotateSunUpdate(const glm::vec2& mouseDelta);
        void RotateSunEnd();
        bool IsRotatingSun() const { return m_isRotatingSun; }

        struct RaycastHit {
            bool Hit = false;
            glm::vec3 Point = glm::vec3(0.0f);
            glm::vec3 Normal = glm::vec3(0.0f, 1.0f, 0.0f);
            float Distance = 0.0f;
            entt::entity Entity = entt::null;
        };

        RaycastHit RaycastScene(const glm::vec3& rayOrigin, const glm::vec3& rayDir, entt::entity ignoreEntity = entt::null, std::shared_ptr<Engivix::Scene> sceneOverride = nullptr) const;
        static RaycastHit RaycastSceneStatic(std::shared_ptr<Engivix::Scene> scene, const glm::vec3& rayOrigin, const glm::vec3& rayDir, entt::entity ignoreEntity = entt::null);
        static void CalculateEntityBounds(std::shared_ptr<Engivix::Scene> scene, entt::entity entity, glm::vec3& outLocalMin, glm::vec3& outLocalMax, float& outRadius);
        static void CalculateEntityWorldAABB(std::shared_ptr<Engivix::Scene> scene, entt::entity entity, glm::vec3& outWorldMin, glm::vec3& outWorldMax);
        static void FocusEntities(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection, EditorCamera& camera);
        static void SnapEntitiesToFloor(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection);
        static void SnapEntitiesToSurface(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection);
        static void PhysicsDropEntities(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection);
        static glm::vec3 ComputeSelectionCentroid(std::shared_ptr<Engivix::Scene> scene, const std::vector<entt::entity>& entities);
        glm::vec3 GetSelectionCentroid(std::shared_ptr<Engivix::Scene> scene) const;
        Engivix::TransformComponent GetSelectionGizmoTransform(std::shared_ptr<Engivix::Scene> scene) const;
        static glm::quat ComputeSurfaceAlignment(const glm::vec3& normal, float yawRadians = 0.0f);
        static std::vector<entt::entity> ScatterFoliage(
            std::shared_ptr<Engivix::Scene> scene,
            const glm::vec3& centerPoint,
            const glm::vec3& surfaceNormal,
            const FoliageScatterSettings& settings
        );

        // Actor Piloting
        void StartPiloting(entt::entity entity);
        void StopPiloting();
        bool IsPiloting() const { return m_PilotedEntity != entt::null; }
        entt::entity GetPilotedEntity() const { return m_PilotedEntity; }
        void OpenViewportContextMenu(const glm::vec2& screenPos);
        entt::entity SpawnActorHelper(const std::string& actorId, const glm::vec3& spawnPos);

        bool IsAltDuplicating() const { return m_isAltDuplicating; }
        const std::vector<entt::entity>& GetClonedEntities() const { return m_clonedEntities; }
        const std::vector<entt::entity>& GetPreDuplicateSelection() const { return m_preDuplicateSelection; }
        void HandleAssetDrop(const glm::vec2& mousePos, const std::string& assetPath, std::shared_ptr<Engivix::Scene> sceneOverride = nullptr) { handleAssetDrop(mousePos, assetPath, sceneOverride); }
        void HandlePrimitiveDrop(const glm::vec2& mousePos, const std::string& shapeType) { handlePrimitiveDrop(mousePos, shapeType); }

    private:
        void handleAssetDrop(const glm::vec2& mousePos, const std::string& assetPath, std::shared_ptr<Engivix::Scene> sceneOverride = nullptr);
        void handlePrimitiveDrop(const glm::vec2& mousePos, const std::string& shapeType);
        bool hitTestGizmo(const glm::vec2& screenPos);
        glm::vec2 screenToWorld(const glm::vec2& screenPos, std::shared_ptr<Engivix::Scene> scene);
        void handleMousePicking(const glm::vec2& screenPos, const Engivix::UI::FMouseEvent& mouseEvent);
        entt::entity getEntityAt(const glm::vec2& screenPos, std::shared_ptr<Engivix::Scene> sceneOverride = nullptr);

    private:
        std::shared_ptr<Engivix::SelectionState> m_selectionState;
        WeakRef<SViewportWidget> m_ViewportWidget;
        
        Engivix::UI::GizmoType m_activeGizmo = Engivix::UI::GizmoType::None;
        bool m_isDraggingGizmo = false;
        glm::vec2 m_lastMousePos;
        Engivix::TransformComponent m_InitialTransform;
        Engivix::TransformComponent m_UnsnappedTransform;
        std::unordered_map<entt::entity, Engivix::TransformComponent> m_InitialEntityTransforms;
        bool m_isAltDuplicating = false;
        std::vector<entt::entity> m_preDuplicateSelection;
        std::vector<entt::entity> m_clonedEntities;

        bool m_gridSnappingEnabled = true;
        float m_gridSnapSize = 0.5f;
        bool m_isWorldSpace = true;
        ViewportType m_Type = ViewportType::Perspective;

        FoliageScatterSettings m_foliageSettings;
        bool m_isPaintingFoliage = false;
        glm::vec2 m_lastFoliagePaintPos = glm::vec2(-9999.0f);
        std::vector<std::shared_ptr<ICommand>> m_activeFoliageStrokeCommands;
        glm::vec3 m_foliageBrushCenter = glm::vec3(0.0f);
        glm::vec3 m_foliageBrushNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        bool m_foliageBrushValid = false;

        // Dynamic Sun & Time of Day (Ctrl+L)
        bool m_isRotatingSun = false;
        entt::entity m_activeSunEntity = entt::null;
        Engivix::TransformComponent m_initialSunTransform;
        Engivix::DirectionalLightComponent m_initialSunLight;
        Engivix::SkySphereComponent m_initialSky;
        bool m_hadSky = false;

        // Actor Piloting Mode
        entt::entity m_PilotedEntity = entt::null;

        // Viewport Context Menu (RMB click without drag)
        bool m_RMBMoved = false;
        glm::vec2 m_RMBDownPos{0.0f, 0.0f};

        // Interactive 3D RoadSplineComponent Control Point Editing
        bool m_isDraggingSplinePoint = false;
        entt::entity m_draggedSplineEntity = entt::null;
        int m_draggedSplinePointIndex = -1;
        Engivix::RoadSplineComponent m_initialSplineComponent;
        float m_splineDragPlaneY = 0.0f;
    };

}
