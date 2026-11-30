#pragma once

#include "Engivix/Core.h"

#include "IViewportClient.h"
#include "Editor/EditorCamera.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Material.h"
#include "Engivix/Core/BlueprintAsset.h"
#include <entt/entt.hpp>
#include <glm/glm.hpp>

namespace Engivix {

    class Framebuffer;
    class NVRHIViewport;
    class NVRHISceneRenderer;
    class Scene;
    class MaterialAsset;

    enum class EPreviewPrimitiveType {
        Sphere,
        Cube,
        Cylinder,
        Plane,
        Torus
    };

    class ENG_EDITOR_CORE_API AssetViewportClient : public IViewportClient {
    public:
        AssetViewportClient();
        virtual ~AssetViewportClient() override;

        enum class EViewportViewMode { Lit, Unlit, Wireframe, Complexity };

        virtual void SetViewportWidget(WeakRef<SViewportWidget> widget) override { m_ViewportWidget = widget; }
        void SetExplicitFramebuffer(std::shared_ptr<Framebuffer> fb) { m_explicitFramebuffer = fb; }
        std::shared_ptr<Framebuffer> GetExplicitFramebuffer() const { return m_explicitFramebuffer; }

        virtual void OnTick(float deltaTime) override;
        virtual void UpdateCamera(float deltaTime);
        virtual void OnRender() override;
        virtual void OnRenderGizmos() {}
        virtual void OnViewportResized(uint32_t width, uint32_t height) override;
        
        // Interactive Controls (Orbit, Zoom, Pan)
        virtual Engivix::UI::FReply OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual Engivix::UI::FReply OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        virtual void OnMouseCaptureLost() override;
        virtual Engivix::UI::FReply OnMouseWheel(float delta) override;

        void ResetCamera();

        // Universal Auto-Framing (UE5 Thumbnail Framing)
        void AutoFrame();
        void AutoFrameMesh(Ref<Mesh> mesh);
        void AutoFrameBounds(const BoundingSphere& bounds);
        void AutoFrameBlueprint(Ref<BlueprintAsset> bpAsset);
        bool HasAutoFramed() const { return m_hasAutoFramed; }
        void SetNeedsAutoFrame() { m_hasAutoFramed = false; }

        // Configuration
        AssetViewportClient& mesh(AssetHandle h);
        AssetViewportClient& blueprint(AssetHandle h);
        AssetViewportClient& liveBlueprint(Ref<BlueprintAsset> bp);
        AssetViewportClient& animation(const std::string& animPath);
        AssetViewportClient& material(const MaterialData& m);
        AssetViewportClient& shaderHandle(AssetHandle sh) { m_shaderHandle = sh; return *this; }
        AssetHandle getShaderHandle() const { return m_shaderHandle; }
        AssetViewportClient& materialHandle(AssetHandle h) {
            if (m_materialHandle != h) {
                m_materialHandle = h;
                m_materialLoaded = (h == 0);
            }
            return *this;
        }
        AssetViewportClient& animate(bool a = true) { m_animate = a; return *this; }
        void SetAnimate(bool a) { m_animate = a; }
        bool IsAnimate() const { return m_animate; }

        AssetViewportClient& backgroundColor(const glm::vec4& c) { m_bgColor = c; return *this; }
        AssetViewportClient& cameraDistance(float d) { m_camDist = d; m_Camera.SetDistance(d); return *this; }
        AssetViewportClient& meshScale(float s) { m_meshScale = s; return *this; }
        AssetViewportClient& drawGrid(bool b = true) { m_drawGrid = b; return *this; }
        void SetDrawGrid(bool b) { m_drawGrid = b; }
        bool IsDrawGrid() const { return m_drawGrid; }

        AssetViewportClient& drawGridOnly(bool b = true) { m_drawGridOnly = b; return *this; }
        AssetViewportClient& highlightedComponentName(const std::string& name) { m_highlightedComponentName = name; return *this; }
        AssetViewportClient& viewMode(EViewportViewMode mode) { m_viewMode = mode; return *this; }
        EViewportViewMode GetViewMode() const { return m_viewMode; }
        void SetViewMode(EViewportViewMode mode) { m_viewMode = mode; }

        void SetPreviewPrimitive(EPreviewPrimitiveType type);
        EPreviewPrimitiveType GetPreviewPrimitive() const { return m_primitiveType; }

        MaterialData& getMaterial() { m_materialLoaded = true; return m_material; }
        EditorCamera& GetCamera() { return m_Camera; }

        // Screen / Viewport Frame Capture
        bool CaptureFrame(std::vector<uint8_t>& outPixels, uint32_t& outWidth, uint32_t& outHeight);
        bool CaptureFrameToPNG(const std::string& outputPath);

        // Legacy convenience aliases
        void setAlbedo(const glm::vec4& c) { m_material.SetColor("AlbedoColor", c); m_materialLoaded = true; }
        void setMetallic(float v) { m_material.SetScalar("Metallic", v); m_materialLoaded = true; }
        void setRoughness(float v) { m_material.SetScalar("Roughness", v); m_materialLoaded = true; }
        void setAlbedoMap(AssetHandle h) { m_material.SetTexture("AlbedoMap", h); m_materialLoaded = true; }
        void setNormalMap(AssetHandle h) { m_material.SetTexture("NormalMap", h); m_materialLoaded = true; }
        void setScalarParam(const std::string& n, float v) { m_material.SetScalar(n, v); m_materialLoaded = true; }
        void setColorParam(const std::string& n, const glm::vec4& v) { m_material.SetColor(n, v); m_materialLoaded = true; }
        void setTextureParam(const std::string& n, AssetHandle h) { m_material.SetTexture(n, h); m_materialLoaded = true; }

    protected:
        WeakRef<SViewportWidget> m_ViewportWidget;
        std::shared_ptr<Framebuffer> m_explicitFramebuffer;
        EditorCamera m_Camera;

        AssetHandle m_meshHandle = 0;
        AssetHandle m_blueprintHandle = 0;
        Ref<BlueprintAsset> m_liveBlueprint;
        MaterialData m_material;
        AssetHandle m_materialHandle = 0;
        AssetHandle m_shaderHandle = 0;
        bool m_materialLoaded = true;

        EPreviewPrimitiveType m_primitiveType = EPreviewPrimitiveType::Sphere;
        bool m_animate = true;
        bool m_drawGrid = false;
        bool m_drawGridOnly = false;
        float m_camDist = 3.0f;
        float m_meshScale = 1.0f;
        glm::vec4 m_bgColor = {0.11f, 0.115f, 0.125f, 1.0f};
        std::string m_highlightedComponentName = "";
        EViewportViewMode m_viewMode = EViewportViewMode::Lit;

        // Interactive mouse dragging state
        bool m_isDragging = false;
        glm::vec2 m_lastMousePos{0.0f, 0.0f};
        int m_dragButton = -1; // 0=left, 1=right, 2=middle

        // NVRHI Next-Gen 3D Viewport & Scene Rendering Pipeline
        std::shared_ptr<NVRHIViewport> m_NvrhiViewport;
        std::shared_ptr<NVRHISceneRenderer> m_NvrhiRenderer;
        std::shared_ptr<Scene> m_PreviewScene;
        entt::entity m_PreviewEntity = entt::null;
        entt::entity m_SunEntity = entt::null;
        entt::entity m_FillLightEntity = entt::null;
        entt::entity m_RimLightEntity = entt::null;
        std::vector<entt::entity> m_BlueprintEntities;
        Ref<MaterialAsset> m_PreviewMaterialAsset;
        std::string m_animPath = "";
        bool m_hasAutoFramed = false;
    };

}
