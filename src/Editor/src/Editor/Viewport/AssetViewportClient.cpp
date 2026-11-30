#include "AssetViewportClient.h"
#include "SViewportWidget.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Input.h"
#include "Engivix/Core/KeyCodes.h"
#include <stb_image_write.h>

#include <glm/gtc/matrix_transform.hpp>
#include <unordered_set>

namespace Engivix {

    AssetViewportClient::AssetViewportClient() : m_Camera(35.0f, 1.0f, 0.1f, 500.0f) {
        m_material.SetDefaults();
        m_materialLoaded = true;
        m_bgColor = glm::vec4(0.12f, 0.12f, 0.125f, 1.0f);
        ResetCamera();
        SetPreviewPrimitive(EPreviewPrimitiveType::Sphere);
    }

    AssetViewportClient::~AssetViewportClient() {
        if (m_NvrhiRenderer) {
            m_NvrhiRenderer->Shutdown();
            m_NvrhiRenderer.reset();
        }
        m_NvrhiViewport.reset();
        m_PreviewScene.reset();
    }

    static glm::mat4 GetComponentWorldTransform(
        const BlueprintAsset::BlueprintComponentNode& compNode,
        const std::vector<BlueprintAsset::BlueprintComponentNode>& components,
        std::unordered_set<uint64_t>& visitedIds,
        int depth = 0
    ) {
        glm::mat4 rot = glm::rotate(glm::mat4(1.0f), glm::radians(compNode.Rotation.y), {0,1,0})
                      * glm::rotate(glm::mat4(1.0f), glm::radians(compNode.Rotation.x), {1,0,0})
                      * glm::rotate(glm::mat4(1.0f), glm::radians(compNode.Rotation.z), {0,0,1});
        glm::mat4 localTransform = glm::translate(glm::mat4(1.0f), compNode.Position) * rot * glm::scale(glm::mat4(1.0f), compNode.Scale);

        if (depth >= 64) {
            return localTransform;
        }

        visitedIds.insert((uint64_t)compNode.Id);

        if (compNode.ParentId != 0 && visitedIds.find((uint64_t)compNode.ParentId) == visitedIds.end()) {
            for (const auto& parent : components) {
                if (parent.Id == compNode.ParentId) {
                    return GetComponentWorldTransform(parent, components, visitedIds, depth + 1) * localTransform;
                }
            }
        }
        return localTransform;
    }

    static glm::mat4 GetComponentWorldTransform(const BlueprintAsset::BlueprintComponentNode& compNode, const std::vector<BlueprintAsset::BlueprintComponentNode>& components) {
        std::unordered_set<uint64_t> visitedIds;
        return GetComponentWorldTransform(compNode, components, visitedIds, 0);
    }

    void AssetViewportClient::AutoFrameBounds(const BoundingSphere& bounds) {
        float radius = bounds.Radius;
        if (radius <= 0.001f) radius = 0.5f;

        float fovRad = glm::radians(m_Camera.GetFOV());
        float halfFov = fovRad * 0.5f;
        float sinHalfFov = std::sin(halfFov);
        if (sinHalfFov < 0.001f) sinHalfFov = 0.2588f; // ~15 deg fallback

        float targetDistance = (radius / sinHalfFov) * 1.15f;
        targetDistance = std::max(targetDistance, 0.15f);

        m_camDist = targetDistance;
        m_Camera.SetFocalPoint(bounds.Center);
        m_Camera.SetDistance(targetDistance);
        m_Camera.SetPitch(-0.35f);
        m_Camera.SetYaw(-0.785f);
        m_hasAutoFramed = true;
    }

    void AssetViewportClient::AutoFrameMesh(Ref<Mesh> mesh) {
        if (!mesh) return;
        BoundingSphere bounds = mesh->GetBounds();
        if (bounds.Radius <= 0.001f) {
            const auto& vertices = mesh->GetVertices();
            if (!vertices.empty()) {
                glm::vec3 minPt = vertices[0].Position;
                glm::vec3 maxPt = vertices[0].Position;
                for (const auto& v : vertices) {
                    minPt = glm::min(minPt, v.Position);
                    maxPt = glm::max(maxPt, v.Position);
                }
                bounds.Center = (minPt + maxPt) * 0.5f;
                bounds.Radius = glm::distance(minPt, maxPt) * 0.5f;
                bounds.Min = minPt;
                bounds.Max = maxPt;
            }
        }
        if (bounds.Radius < 0.001f) bounds.Radius = 1.0f;
        AutoFrameBounds(bounds);
    }

    void AssetViewportClient::AutoFrameBlueprint(Ref<BlueprintAsset> bpAsset) {
        if (!bpAsset || bpAsset->Components.empty()) return;

        glm::vec3 worldMin(std::numeric_limits<float>::max());
        glm::vec3 worldMax(std::numeric_limits<float>::lowest());
        bool foundAnyMesh = false;

        for (const auto& compNode : bpAsset->Components) {
            std::string renderPath = compNode.AssetPath;
            if (renderPath.empty()) {
                if (compNode.Type == ComponentType::CollisionBox) renderPath = "EngineContent/models/Cube.glb";
                else if (compNode.Type == ComponentType::CollisionSphere) renderPath = "EngineContent/models/Sphere.glb";
                else if (compNode.Type == ComponentType::CollisionCapsule) renderPath = "EngineContent/models/Capsule.glb";
                else if (compNode.Type == ComponentType::Camera) renderPath = "EngineContent/models/Camera.glb";
            }
            if (renderPath.empty()) continue;

            AssetHandle compMeshHandle = AssetManager::ImportAsset(renderPath);
            Ref<Mesh> m = AssetManager::GetMesh(compMeshHandle);
            if (!m) {
                if (renderPath.find("Cube") != std::string::npos) m = Mesh::CreateCube();
                else if (renderPath.find("Sphere") != std::string::npos) m = Mesh::CreateSphere();
            }
            if (m) {
                foundAnyMesh = true;
                glm::mat4 w = GetComponentWorldTransform(compNode, bpAsset->Components);
                const auto& b = m->GetBounds();
                for (int i = 0; i < 8; ++i) {
                    glm::vec3 corner(
                        (i & 1) ? b.Max.x : b.Min.x,
                        (i & 2) ? b.Max.y : b.Min.y,
                        (i & 4) ? b.Max.z : b.Min.z
                    );
                    glm::vec3 wc = glm::vec3(w * glm::vec4(corner, 1.0f));
                    worldMin = glm::min(worldMin, wc);
                    worldMax = glm::max(worldMax, wc);
                }
            }
        }

        if (foundAnyMesh && worldMin.x <= worldMax.x) {
            BoundingSphere compositeBounds;
            compositeBounds.Center = (worldMin + worldMax) * 0.5f;
            compositeBounds.Radius = glm::distance(worldMin, worldMax) * 0.5f;
            compositeBounds.Min = worldMin;
            compositeBounds.Max = worldMax;
            AutoFrameBounds(compositeBounds);
        } else {
            BoundingSphere defaultBounds;
            defaultBounds.Center = glm::vec3(0.0f);
            defaultBounds.Radius = 1.0f;
            AutoFrameBounds(defaultBounds);
        }
    }

    void AssetViewportClient::AutoFrame() {
        Ref<BlueprintAsset> bpAsset = m_liveBlueprint ? m_liveBlueprint : AssetManager::GetBlueprint(m_blueprintHandle);
        if (bpAsset) {
            AutoFrameBlueprint(bpAsset);
        } else if (m_meshHandle) {
            Ref<Mesh> mesh = AssetManager::GetMesh(m_meshHandle);
            if (mesh) AutoFrameMesh(mesh);
        } else {
            BoundingSphere sphereBounds;
            sphereBounds.Center = glm::vec3(0.0f);
            sphereBounds.Radius = 0.5f;
            AutoFrameBounds(sphereBounds);
        }
    }

    AssetViewportClient& AssetViewportClient::mesh(AssetHandle h) {
        m_meshHandle = h;
        m_blueprintHandle = 0;
        m_liveBlueprint = nullptr;
        m_hasAutoFramed = false;
        Ref<Mesh> m = AssetManager::GetMesh(h);
        if (m) {
            AutoFrameMesh(m);
        }
        return *this;
    }

    AssetViewportClient& AssetViewportClient::blueprint(AssetHandle h) {
        m_blueprintHandle = h;
        m_meshHandle = 0;
        m_hasAutoFramed = false;
        Ref<BlueprintAsset> bp = AssetManager::GetBlueprint(h);
        if (bp) {
            AutoFrameBlueprint(bp);
        }
        return *this;
    }

    void AssetViewportClient::UpdateCamera(float deltaTime) {
        m_Camera.OnUpdate(deltaTime, false);
    }

    AssetViewportClient& AssetViewportClient::liveBlueprint(Ref<BlueprintAsset> bp) {
        if (m_liveBlueprint == bp) return *this;
        m_liveBlueprint = bp;
        m_blueprintHandle = 0;
        m_meshHandle = 0;
        m_hasAutoFramed = false;
        if (bp) {
            AutoFrameBlueprint(bp);
        }
        return *this;
    }

    AssetViewportClient& AssetViewportClient::animation(const std::string& animPath) {
        m_animPath = animPath;
        m_hasAutoFramed = false;
        return *this;
    }

    AssetViewportClient& AssetViewportClient::material(const MaterialData& m) {
        m_material = m;
        m_materialLoaded = true;
        if (!m_meshHandle && !m_blueprintHandle && !m_liveBlueprint) {
            SetPreviewPrimitive(m_primitiveType);
            BoundingSphere sphereBounds;
            sphereBounds.Center = glm::vec3(0.0f);
            sphereBounds.Radius = 0.5f;
            AutoFrameBounds(sphereBounds);
        }
        return *this;
    }

    void AssetViewportClient::SetPreviewPrimitive(EPreviewPrimitiveType type) {
        m_primitiveType = type;
        switch (type) {
            case EPreviewPrimitiveType::Sphere:
                m_meshHandle = AssetManager::ImportAsset("EngineContent/models/Sphere.glb");
                m_meshScale = 1.0f;
                m_camDist = 3.0f;
                m_Camera.SetDistance(3.0f);
                break;
            case EPreviewPrimitiveType::Cube:
                m_meshHandle = AssetManager::ImportAsset("EngineContent/models/Cube.glb");
                m_meshScale = 0.85f;
                m_camDist = 3.2f;
                m_Camera.SetDistance(3.2f);
                break;
            case EPreviewPrimitiveType::Cylinder:
                m_meshHandle = AssetManager::ImportAsset("EngineContent/models/Cylinder.glb");
                m_meshScale = 0.85f;
                m_camDist = 3.2f;
                m_Camera.SetDistance(3.2f);
                break;
            case EPreviewPrimitiveType::Plane:
                m_meshHandle = AssetManager::ImportAsset("EngineContent/models/Plane.glb");
                m_meshScale = 1.2f;
                m_camDist = 2.8f;
                m_Camera.SetDistance(2.8f);
                break;
            case EPreviewPrimitiveType::Torus:
                m_meshHandle = AssetManager::ImportAsset("EngineContent/models/Torus.glb");
                m_meshScale = 1.0f;
                m_camDist = 3.0f;
                m_Camera.SetDistance(3.0f);
                break;
        }
    }

    void AssetViewportClient::ResetCamera() {
        m_Camera.SetYaw(-0.785f);
        m_Camera.SetPitch(-0.35f);
        m_Camera.SetDistance(m_camDist);
        float yOffset = m_drawGrid ? m_meshScale : 0.0f;
        m_Camera.SetFocalPoint(glm::vec3(0.0f, yOffset, 0.0f));
    }

    void AssetViewportClient::OnTick(float deltaTime) {
        std::shared_ptr<Framebuffer> fb = m_explicitFramebuffer;
        auto widget = m_ViewportWidget.lock();
        if (!fb && widget) {
            fb = widget->GetFramebuffer();
        }
        if (!fb && !widget && !NVRHIDeviceManager::Get().IsInitialized()) return;

        if (m_materialHandle && !m_materialLoaded) {
            auto matAsset = AssetManager::GetAsset<AssetType::Material>(m_materialHandle);
            if (matAsset) {
                m_material = matAsset->Data;
                m_shaderHandle = matAsset->ShaderHandle;
                m_materialLoaded = true;
            }
        }

        // Failsafe: if dragging flag is set but the mouse button is physically released, cancel drag
        if (m_isDragging) {
            bool isStillPressed = false;
            if (m_dragButton == 0 && Input::IsMouseButtonPressed(KeyCode::LeftMouseButton)) isStillPressed = true;
            else if (m_dragButton == 1 && Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) isStillPressed = true;
            else if (m_dragButton == 2 && Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton)) isStillPressed = true;

            if (!isStillPressed) {
                m_isDragging = false;
                m_dragButton = -1;
            }
        }

        if (m_animate && !m_isDragging) {
            bool isInteracting = Input::IsMouseButtonPressed(KeyCode::RightMouseButton) ||
                                 Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton) ||
                                 Input::IsMouseButtonPressed(KeyCode::LeftMouseButton);
            
            bool isHovered = false;
            if (m_ViewportRect.z > 0 && m_ViewportRect.w > 0) {
                float mx = Input::GetMouseX();
                float my = Input::GetMouseY();
                isHovered = (mx >= m_ViewportRect.x && mx <= m_ViewportRect.x + m_ViewportRect.z &&
                             my >= m_ViewportRect.y && my <= m_ViewportRect.y + m_ViewportRect.w);
            }

            if (!isInteracting || !isHovered) {
                float yaw = m_Camera.GetYaw();
                yaw += deltaTime * 0.35f;
                if (yaw > 6.28318f) yaw -= 6.28318f;
                m_Camera.SetYaw(yaw);
            }
        }

        // Viewport dimensions
        uint32_t vpW = (m_ViewportRect.z > 16.0f) ? static_cast<uint32_t>(m_ViewportRect.z) : (fb ? fb->GetSpecification().Width : 512);
        uint32_t vpH = (m_ViewportRect.w > 16.0f) ? static_cast<uint32_t>(m_ViewportRect.w) : (fb ? fb->GetSpecification().Height : 512);
        if (vpW < 16) vpW = 512;
        if (vpH < 16) vpH = 512;

        m_Camera.SetViewportSize(static_cast<float>(vpW), static_cast<float>(vpH));
        UpdateCamera(deltaTime);

        // ── NVRHI Next-Gen 3D Rendering (Direct3D 12 / Vulkan) ──
        if (NVRHIDeviceManager::Get().IsInitialized()) {
            if (!m_NvrhiViewport) {
                m_NvrhiViewport = std::make_shared<NVRHIViewport>(vpW, vpH);
            } else if (m_NvrhiViewport->GetWidth() != vpW || m_NvrhiViewport->GetHeight() != vpH) {
                m_NvrhiViewport->Resize(vpW, vpH);
            }

            if (!m_NvrhiRenderer) {
                m_NvrhiRenderer = std::make_shared<NVRHISceneRenderer>();
                m_NvrhiRenderer->Init();
                m_NvrhiRenderer->SetRenderPath(NVRHIRenderPath::Deferred);
                m_NvrhiRenderer->SetEnableEditorOverlays(false);
            }

            if (!m_hasAutoFramed) {
                AutoFrame();
            }

            if (!m_PreviewScene) {
                m_PreviewScene = std::make_shared<Scene>();

                // Key Light (Warm Key from top-right)
                auto sun = m_PreviewScene->CreateEntity("StudioSun");
                auto& dlc = sun.AddComponent<DirectionalLightComponent>();
                dlc.Color = { 1.0f, 0.98f, 0.95f };
                dlc.Intensity = 2.6f;
                auto& sltc = sun.GetComponent<TransformComponent>();
                sltc.Rotation = { -45.0f, 35.0f, 0.0f };
                m_SunEntity = sun.GetHandle();

                // Fill Light (Soft cool fill from top-left)
                auto fill = m_PreviewScene->CreateEntity("StudioFill");
                auto& fdlc = fill.AddComponent<DirectionalLightComponent>();
                fdlc.Color = { 0.85f, 0.90f, 1.0f };
                fdlc.Intensity = 1.2f;
                auto& ftc = fill.GetComponent<TransformComponent>();
                ftc.Rotation = { -60.0f, 145.0f, 0.0f };
                m_FillLightEntity = fill.GetHandle();

                // Rim Light (Contour highlight from behind)
                auto rim = m_PreviewScene->CreateEntity("StudioRim");
                auto& rdlc = rim.AddComponent<DirectionalLightComponent>();
                rdlc.Color = { 0.95f, 0.98f, 1.0f };
                rdlc.Intensity = 1.6f;
                auto& rtc = rim.GetComponent<TransformComponent>();
                rtc.Rotation = { -40.0f, -145.0f, 0.0f };
                m_RimLightEntity = rim.GetHandle();

                auto ent = m_PreviewScene->CreateEntity("PreviewMesh");
                auto& mrc = ent.AddComponent<MeshRendererComponent>();
                m_PreviewMaterialAsset = CreateRef<MaterialAsset>();
                mrc.MaterialCached = m_PreviewMaterialAsset;
                mrc.MaterialCachedLoaded = true;
                m_PreviewEntity = ent.GetHandle();
            }

            Ref<BlueprintAsset> bpAsset = m_liveBlueprint ? m_liveBlueprint : AssetManager::GetBlueprint(m_blueprintHandle);
            if (bpAsset) {
                if (m_PreviewEntity != entt::null && m_PreviewScene->GetRegistry().valid(m_PreviewEntity)) {
                    auto& mrc = m_PreviewScene->GetRegistry().get<MeshRendererComponent>(m_PreviewEntity);
                    mrc.MeshCachedLoaded = false;
                }

                for (auto e : m_BlueprintEntities) {
                    if (m_PreviewScene->GetRegistry().valid(e)) {
                        m_PreviewScene->DestroyEntity(Entity{ e, m_PreviewScene.get() });
                    }
                }
                m_BlueprintEntities.clear();

                for (const auto& compNode : bpAsset->Components) {
                    std::string renderPath = compNode.AssetPath;
                    float modelScale = 1.0f;
                    if (renderPath.empty()) {
                        if (compNode.Type == ComponentType::Camera) renderPath = "EngineContent/models/Camera.glb";
                        else if (compNode.Type == ComponentType::CollisionBox) renderPath = "EngineContent/models/Cube.glb";
                        else if (compNode.Type == ComponentType::CollisionSphere) renderPath = "EngineContent/models/Sphere.glb";
                        else if (compNode.Type == ComponentType::CollisionCapsule) renderPath = "EngineContent/models/Capsule.glb";
                        else if (compNode.Type == ComponentType::LightPoint || compNode.Type == ComponentType::LightDirectional) {
                            renderPath = "EngineContent/models/Sphere.glb";
                            modelScale = 0.25f;
                        } else if (compNode.Type == ComponentType::LightSpot) {
                            renderPath = "EngineContent/models/Cone.glb";
                            modelScale = 0.35f;
                        } else if (compNode.Type == ComponentType::Audio) {
                            renderPath = "EngineContent/models/Sphere.glb";
                            modelScale = 0.15f;
                        }
                    }
                    if (renderPath.empty()) continue;

                    AssetHandle compMeshHandle = AssetManager::ImportAsset(renderPath);
                    Ref<Mesh> compMesh = AssetManager::GetMesh(compMeshHandle);
                    if (!compMesh) {
                        if (renderPath.find("Cube") != std::string::npos) compMesh = Mesh::CreateCube();
                        else if (renderPath.find("Sphere") != std::string::npos) compMesh = Mesh::CreateSphere();
                        else if (renderPath.find("Cone") != std::string::npos) compMesh = Mesh::CreateCone();
                        else if (renderPath.find("Cylinder") != std::string::npos) compMesh = Mesh::CreateCylinder();
                    }

                    if (compMesh) {
                        glm::mat4 worldTransform = GetComponentWorldTransform(compNode, bpAsset->Components);
                        if (modelScale != 1.0f) {
                            worldTransform = glm::scale(worldTransform, glm::vec3(modelScale));
                        }

                        auto compEntity = m_PreviewScene->CreateEntity(compNode.Name.empty() ? "BPComponent" : compNode.Name);
                        auto& tc = compEntity.GetComponent<TransformComponent>();
                        glm::vec3 compTrans, compScale;
                        glm::quat compRot;
                        DecomposeTransform(worldTransform, compTrans, compRot, compScale);
                        tc.Translation = compTrans;
                        tc.SetRotation(compRot);
                        tc.Scale = compScale;

                        auto& mrc = compEntity.AddComponent<MeshRendererComponent>();
                        mrc.MeshData = compMeshHandle;
                        mrc.MeshCached = compMesh;
                        mrc.MeshCachedLoaded = true;

                        Ref<MaterialAsset> compMat = CreateRef<MaterialAsset>();
                        compMat->Data = m_material;
                        if (!compNode.MaterialPath.empty()) {
                            AssetHandle matHandle = AssetManager::ImportAsset(compNode.MaterialPath);
                            if (matHandle) {
                                auto importedMat = AssetManager::GetMaterial(matHandle);
                                if (importedMat) {
                                    compMat->Data = ToRuntimeMaterial(*importedMat);
                                }
                            }
                        }
                        glm::vec4 alb = compMat->GetColor("AlbedoColor", glm::vec4(1.0f));
                        compMat->SetColor("BaseColor", alb);
                        mrc.MaterialCached = compMat;
                        mrc.MaterialCachedLoaded = true;

                        m_BlueprintEntities.push_back(compEntity.GetHandle());
                    }
                }
            } else {
                if (!m_BlueprintEntities.empty()) {
                    for (auto e : m_BlueprintEntities) {
                        if (m_PreviewScene->GetRegistry().valid(e)) {
                            m_PreviewScene->DestroyEntity(Entity{ e, m_PreviewScene.get() });
                        }
                    }
                    m_BlueprintEntities.clear();
                }

                if (m_PreviewScene && m_PreviewScene->GetRegistry().valid(m_PreviewEntity)) {
                    auto& mrc = m_PreviewScene->GetRegistry().get<MeshRendererComponent>(m_PreviewEntity);
                    auto& tc = m_PreviewScene->GetRegistry().get<TransformComponent>(m_PreviewEntity);
                    tc.Scale = glm::vec3(m_meshScale);

                    mrc.MeshData = m_meshHandle;
                    Ref<Mesh> mesh = AssetManager::GetMesh(m_meshHandle);
                    if (!mesh) {
                        switch (m_primitiveType) {
                            case EPreviewPrimitiveType::Sphere:   mesh = Mesh::CreateSphere(); break;
                            case EPreviewPrimitiveType::Cube:     mesh = Mesh::CreateCube(); break;
                            case EPreviewPrimitiveType::Cylinder: mesh = Mesh::CreateCylinder(); break;
                            case EPreviewPrimitiveType::Plane:    mesh = Mesh::CreateCube(); tc.Scale = glm::vec3(m_meshScale * 1.5f, 0.01f, m_meshScale * 1.5f); break;
                            case EPreviewPrimitiveType::Torus:    mesh = Mesh::CreateTorus(); break;
                        }
                    }
                    mrc.MeshCached = mesh;
                    mrc.MeshCachedLoaded = (mesh != nullptr);

                    if (m_PreviewMaterialAsset) {
                        m_PreviewMaterialAsset->Data = m_material;
                        m_PreviewMaterialAsset->Handle = m_materialHandle;
                        m_PreviewMaterialAsset->ShaderHandle = m_shaderHandle;
                        if (m_PreviewMaterialAsset->HasParameter("BaseColor")) {
                            m_PreviewMaterialAsset->SetColor("AlbedoColor", m_PreviewMaterialAsset->GetColor("BaseColor"));
                        } else if (m_PreviewMaterialAsset->HasParameter("AlbedoColor")) {
                            m_PreviewMaterialAsset->SetColor("BaseColor", m_PreviewMaterialAsset->GetColor("AlbedoColor"));
                        }
                        if (m_material.HasParameter("EmissiveColor")) {
                            m_PreviewMaterialAsset->SetColor("Emissive", m_material.GetColor("EmissiveColor"));
                        }
                        mrc.MaterialCached = m_PreviewMaterialAsset;
                        mrc.MaterialCachedLoaded = true;
                    }
                }
            }

            NVRHISceneRenderer::EditorLightParams elp;
            elp.Enabled = (m_viewMode == EViewportViewMode::Lit);
            elp.Direction = glm::normalize(glm::vec3(-0.6f, -0.8f, -0.5f));
            elp.Color = glm::vec3(1.0f, 0.98f, 0.95f);
            elp.Intensity = 2.8f;
            m_NvrhiRenderer->SetEditorLight(elp);
            m_NvrhiRenderer->SetShowGrid(m_drawGrid);
            m_NvrhiRenderer->SetEnableEditorOverlays(m_drawGrid || m_NvrhiRenderer->GetGizmoParams().Enabled);

            glm::mat4 view = m_Camera.GetViewMatrix();
            glm::mat4 proj = m_Camera.GetProjection();
            m_NvrhiRenderer->ResetTemporalHistory();
            m_NvrhiRenderer->RenderScene(m_PreviewScene, view, proj, m_NvrhiViewport.get(), deltaTime);

            if (widget) {
                widget->SetCustomTexture(
                    reinterpret_cast<Engivix::UI::TextureHandle>(m_NvrhiViewport->GetColorTexture()),
                    glm::vec4(0.0f, 0.0f, 1.0f, 1.0f)
                );
            }
        }
    }

    void AssetViewportClient::OnViewportResized(uint32_t width, uint32_t height) {
        if (width > 0 && height > 0) {
            m_Camera.SetViewportSize((float)width, (float)height);
            if (m_NvrhiViewport && (m_NvrhiViewport->GetWidth() != width || m_NvrhiViewport->GetHeight() != height)) {
                m_NvrhiViewport->Resize(width, height);
            }
        }
    }

    void AssetViewportClient::OnRender() {
        if (NVRHIDeviceManager::Get().IsInitialized()) return;
        if (!Renderer3D::IsInitialized()) return;

        std::shared_ptr<Framebuffer> fb = m_explicitFramebuffer;
        if (!fb) {
            if (auto widget = m_ViewportWidget.lock()) {
                fb = widget->GetFramebuffer();
            }
        }
        if (!fb) return;

        if (!m_meshHandle) {
            m_meshHandle = AssetManager::ImportAsset("EngineContent/models/Sphere.glb");
        }

        glm::mat4 view = m_Camera.GetViewMatrix();
        glm::mat4 proj = m_Camera.GetProjection();

        fb->Bind();
        uint32_t fbW = fb->GetSpecification().Width > 0 ? fb->GetSpecification().Width : (m_ViewportRect.z > 0 ? (uint32_t)m_ViewportRect.z : 128);
        uint32_t fbH = fb->GetSpecification().Height > 0 ? fb->GetSpecification().Height : (m_ViewportRect.w > 0 ? (uint32_t)m_ViewportRect.w : 128);
        RenderCommand::SetViewport(0, 0, fbW, fbH);
        RenderCommand::SetClearColor(m_bgColor);
        RenderCommand::Clear();

        // Balanced UE5 Studio 3-Point Light Rig
        std::vector<DirectionalLight> lights;
        // Key Light: warm main directional light shining from front-top-right
        lights.push_back({glm::normalize(glm::vec3(-0.6f, -0.8f, -0.5f)), {1.0f, 0.98f, 0.95f}, 2.6f});
        // Fill Light: soft cool directional light from front-top-left to soften shadows
        lights.push_back({glm::normalize(glm::vec3(0.7f, -0.5f, -0.5f)), {0.85f, 0.90f, 1.0f}, 1.2f});
        // Rim Light: contour light from behind-above to highlight silhouette contours
        lights.push_back({glm::normalize(glm::vec3(0.3f, -0.7f, 0.8f)), {0.95f, 0.98f, 1.0f}, 1.5f});

        bool wasWireframe = Renderer3D::IsWireframeMode();
        bool wasUnlit = Renderer3D::IsUnlit();
        bool wasComplexity = Renderer3D::IsShaderComplexityMode();
        if (wasWireframe) Renderer3D::SetWireframeMode(false);
        if (wasUnlit) Renderer3D::SetUnlit(false);
        if (wasComplexity) Renderer3D::SetShaderComplexityMode(false);

        if (m_viewMode == EViewportViewMode::Wireframe) {
            Renderer3D::SetWireframeMode(true);
        } else if (m_viewMode == EViewportViewMode::Unlit) {
            Renderer3D::SetUnlit(true);
        } else if (m_viewMode == EViewportViewMode::Complexity) {
            Renderer3D::SetShaderComplexityMode(true);
        }

        // Enable Tonemapping & sRGB gamma output for preview viewports without postprocessing pass
        Renderer3D::SetTonemapOutput(true);

        Renderer3D::BeginScene(view, proj, proj, lights);

        if (m_drawGrid || m_drawGridOnly) {
            Renderer3D::DrawGrid();
        }

        if (!m_drawGridOnly) {
            if (m_material.ShadingModel == EShadingModel::Unlit) {
                Renderer3D::SetUnlit(true);
            }

            Ref<BlueprintAsset> bpAsset = m_liveBlueprint ? m_liveBlueprint : AssetManager::GetBlueprint(m_blueprintHandle);
            if (bpAsset) {
                for (auto& compNode : bpAsset->Components) {
                    std::string renderPath = compNode.AssetPath;
                    float modelScale = 1.0f;

                    if (renderPath.empty()) {
                        if (compNode.Type == ComponentType::Camera) {
                            renderPath = "EngineContent/models/Camera.glb";
                        } else if (compNode.Type == ComponentType::CollisionBox) {
                            renderPath = "EngineContent/models/Cube.glb";
                        } else if (compNode.Type == ComponentType::CollisionSphere) {
                            renderPath = "EngineContent/models/Sphere.glb";
                        } else if (compNode.Type == ComponentType::CollisionCapsule) {
                            renderPath = "EngineContent/models/Capsule.glb";
                        } else if (compNode.Type == ComponentType::LightPoint || compNode.Type == ComponentType::LightDirectional) {
                            renderPath = "EngineContent/models/Sphere.glb";
                            modelScale = 0.25f;
                        } else if (compNode.Type == ComponentType::LightSpot) {
                            renderPath = "EngineContent/models/Cone.glb";
                            modelScale = 0.35f;
                        } else if (compNode.Type == ComponentType::Audio) {
                            renderPath = "EngineContent/models/Sphere.glb";
                            modelScale = 0.15f;
                        } else {
                            renderPath = "EngineContent/models/Sphere.glb";
                            modelScale = 0.15f;
                        }
                    }

                    AssetHandle compMeshHandle = AssetManager::ImportAsset(renderPath);
                    if (compMeshHandle) {
                        glm::mat4 worldTransform = GetComponentWorldTransform(compNode, bpAsset->Components);
                        glm::mat4 finalMeshTransform = (modelScale != 1.0f) ? glm::scale(worldTransform, glm::vec3(modelScale)) : worldTransform;
                        
                        MaterialData matData = m_material;
                        AssetHandle compShaderHandle = 0;
                        if (!compNode.MaterialPath.empty()) {
                            AssetHandle matHandle = AssetManager::ImportAsset(compNode.MaterialPath);
                            if (matHandle) {
                                auto matAsset = AssetManager::GetMaterial(matHandle);
                                if (matAsset) {
                                    matData = ToRuntimeMaterial(*matAsset);
                                    compShaderHandle = matAsset->ShaderHandle;
                                }
                            }
                        } else if (compNode.AssetPath.empty()) {
                            matData.ShadingModel = EShadingModel::Unlit;
                            if (compNode.Type == ComponentType::Camera) {
                                matData.SetColor("AlbedoColor", glm::vec4(0.3f, 0.4f, 0.9f, 0.7f));
                            } else if (compNode.Type == ComponentType::CollisionBox || compNode.Type == ComponentType::CollisionSphere || compNode.Type == ComponentType::CollisionCapsule) {
                                matData.SetColor("AlbedoColor", glm::vec4(0.1f, 0.9f, 0.1f, 0.6f));
                            } else if (compNode.Type == ComponentType::LightPoint || compNode.Type == ComponentType::LightSpot || compNode.Type == ComponentType::LightDirectional) {
                                matData.SetColor("AlbedoColor", glm::vec4(1.0f, 0.9f, 0.1f, 0.8f));
                            } else {
                                matData.SetColor("AlbedoColor", glm::vec4(0.5f, 0.5f, 0.6f, 0.7f));
                            }
                        }
                        
                        bool isHighlighted = (!m_highlightedComponentName.empty() && compNode.Name == m_highlightedComponentName);
                        if (isHighlighted) {
                            matData.SetColor("AlbedoColor", glm::vec4(1.0f, 0.6f, 0.1f, 1.0f));
                        }
                        
                        Renderer3D::DrawMesh(compMeshHandle, finalMeshTransform, matData, compShaderHandle);
                        
                        if (isHighlighted) {
                            Renderer3D::SetWireframeMode(true);
                            glm::mat4 highlightTransform = glm::scale(worldTransform, glm::vec3(modelScale * 1.03f));
                            MaterialData wireMat = m_material;
                            wireMat.ShadingModel = EShadingModel::Unlit;
                            wireMat.SetColor("AlbedoColor", glm::vec4(1.0f, 0.8f, 0.2f, 1.0f));
                            Renderer3D::DrawMesh(compMeshHandle, highlightTransform, wireMat, compShaderHandle);
                            Renderer3D::SetWireframeMode(m_viewMode == EViewportViewMode::Wireframe);
                        }
                    }
                }
            } else if (m_meshHandle) {
                float yOffset = m_drawGrid ? m_meshScale : 0.0f;
                glm::mat4 meshTransform = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, yOffset, 0.0f))
                                        * glm::scale(glm::mat4(1.0f), glm::vec3(m_meshScale));
                Renderer3D::DrawMesh(m_meshHandle, meshTransform, m_material, m_shaderHandle);
            }
        }

        OnRenderGizmos();

        Renderer3D::EndScene();
        Renderer3D::SetTonemapOutput(false);

        Renderer3D::SetWireframeMode(wasWireframe);
        Renderer3D::SetUnlit(wasUnlit);
        Renderer3D::SetShaderComplexityMode(wasComplexity);

        fb->Unbind();
    }

    Engivix::UI::FReply AssetViewportClient::OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton ||
            mouseEvent.button == Engivix::UI::EKeys::RightMouseButton ||
            mouseEvent.button == Engivix::UI::EKeys::MiddleMouseButton)
        {
            m_isDragging = true;
            m_lastMousePos = mouseEvent.position;
            m_dragButton = (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton) ? 0 :
                           (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton) ? 1 : 2;
            return Engivix::UI::FReply::Handled().capture().setFocus();
        }
        return Engivix::UI::FReply::Unhandled();
    }

    Engivix::UI::FReply AssetViewportClient::OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        int releasedBtn = (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton) ? 0 :
                          (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton) ? 1 :
                          (mouseEvent.button == Engivix::UI::EKeys::MiddleMouseButton) ? 2 : -1;
        if (m_isDragging && (releasedBtn == m_dragButton || releasedBtn == -1 ||
            (!Input::IsMouseButtonPressed(KeyCode::LeftMouseButton) &&
             !Input::IsMouseButtonPressed(KeyCode::RightMouseButton) &&
             !Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton))))
        {
            m_isDragging = false;
            m_dragButton = -1;
            return Engivix::UI::FReply::Handled().release();
        }
        return Engivix::UI::FReply::Unhandled();
    }

    void AssetViewportClient::OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (!m_isDragging) return;

        // Failsafe: verify that the dragging button is physically still pressed
        bool isStillPressed = false;
        if (m_dragButton == 0 && Input::IsMouseButtonPressed(KeyCode::LeftMouseButton)) isStillPressed = true;
        else if (m_dragButton == 1 && Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) isStillPressed = true;
        else if (m_dragButton == 2 && Input::IsMouseButtonPressed(KeyCode::MiddleMouseButton)) isStillPressed = true;

        if (!isStillPressed) {
            m_isDragging = false;
            m_dragButton = -1;
            return;
        }

        glm::vec2 delta = mouseEvent.position - m_lastMousePos;
        m_lastMousePos = mouseEvent.position;

        if (m_dragButton == 0) {
            // Left Mouse Drag: Orbit around focal point (Yaw & Pitch)
            float yaw = m_Camera.GetYaw() - delta.x * 0.008f;
            float pitch = glm::clamp(m_Camera.GetPitch() + delta.y * 0.008f, -1.45f, 1.45f);
            m_Camera.SetYaw(yaw);
            m_Camera.SetPitch(pitch);
        } else if (m_dragButton == 1) {
            // Right Mouse Drag: Smooth Zoom / Dolly distance
            float newDist = glm::clamp(m_Camera.GetDistance() + delta.y * 0.02f, 0.6f, 25.0f);
            m_Camera.SetDistance(newDist);
        } else if (m_dragButton == 2) {
            // Middle Mouse Drag: Pan camera focal point
            glm::mat4 invView = glm::inverse(m_Camera.GetViewMatrix());
            glm::vec3 right = glm::vec3(invView[0]);
            glm::vec3 up = glm::vec3(invView[1]);
            float panSpeed = m_Camera.GetDistance() * 0.002f;
            glm::vec3 focal = m_Camera.GetFocalPoint();
            focal -= right * delta.x * panSpeed;
            focal += up * delta.y * panSpeed;
            m_Camera.SetFocalPoint(focal);
        }
    }

    void AssetViewportClient::OnMouseCaptureLost() {
        m_isDragging = false;
        m_dragButton = -1;
    }

    Engivix::UI::FReply AssetViewportClient::OnMouseWheel(float delta) {
        float newDist = glm::clamp(m_Camera.GetDistance() - delta * 0.35f, 0.6f, 25.0f);
        m_Camera.SetDistance(newDist);
        return Engivix::UI::FReply::Handled();
    }

    bool AssetViewportClient::CaptureFrame(std::vector<uint8_t>& outPixels, uint32_t& outWidth, uint32_t& outHeight) {
        if (NVRHIDeviceManager::Get().IsInitialized()) {
            if (!m_NvrhiViewport || !m_NvrhiRenderer || !m_PreviewScene) {
                OnTick(0.016f);
            }
            if (m_NvrhiViewport) {
                auto colorTex = m_NvrhiViewport->GetColorTexture();
                if (colorTex) {
                    return NVRHIDeviceManager::Get().ReadTexturePixels(colorTex, outPixels, outWidth, outHeight);
                }
            }
        }
        return false;
    }

    bool AssetViewportClient::CaptureFrameToPNG(const std::string& outputPath) {
        std::vector<uint8_t> pixels;
        uint32_t width = 0, height = 0;
        if (!CaptureFrame(pixels, width, height)) return false;
        if (pixels.empty() || width == 0 || height == 0) return false;

        std::filesystem::path p(outputPath);
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);

        std::vector<uint8_t> finalPixels;
        if (!NVRHIDeviceManager::Get().IsInitialized()) {
            finalPixels.resize(width * height * 4);
            for (uint32_t y = 0; y < height; ++y) {
                std::memcpy(&finalPixels[y * width * 4], &pixels[(height - 1 - y) * width * 4], width * 4);
            }
        } else {
            finalPixels = std::move(pixels);
        }
        for (size_t i = 3; i < finalPixels.size(); i += 4) {
            finalPixels[i] = 255;
        }

        // Center crop to square and downsample to standard 256x256 thumbnail
        int targetDim = 256;
        int minDim = static_cast<int>(std::min(width, height));
        int cropX = (static_cast<int>(width) - minDim) / 2;
        int cropY = (static_cast<int>(height) - minDim) / 2;

        std::vector<uint8_t> squarePixels(static_cast<size_t>(targetDim) * targetDim * 4);
        float scale = static_cast<float>(minDim) / static_cast<float>(targetDim);
        for (int dy = 0; dy < targetDim; ++dy) {
            int sy = cropY + static_cast<int>(dy * scale);
            if (sy >= static_cast<int>(height)) sy = static_cast<int>(height) - 1;
            for (int dx = 0; dx < targetDim; ++dx) {
                int sx = cropX + static_cast<int>(dx * scale);
                if (sx >= static_cast<int>(width)) sx = static_cast<int>(width) - 1;
                size_t srcIdx = (static_cast<size_t>(sy) * width + sx) * 4;
                size_t dstIdx = (static_cast<size_t>(dy) * targetDim + dx) * 4;
                squarePixels[dstIdx + 0] = finalPixels[srcIdx + 0];
                squarePixels[dstIdx + 1] = finalPixels[srcIdx + 1];
                squarePixels[dstIdx + 2] = finalPixels[srcIdx + 2];
                squarePixels[dstIdx + 3] = finalPixels[srcIdx + 3];
            }
        }

        int res = stbi_write_png(outputPath.c_str(), targetDim, targetDim, 4, squarePixels.data(), targetDim * 4);
        return res != 0;
    }

}
