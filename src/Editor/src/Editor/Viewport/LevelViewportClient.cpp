#include "LevelViewportClient.h"
#include "SViewportWidget.h"
#include "../Panels/DetailsPanel/DetailsPanel.h"
#include "../Panels/DetailsPanel/DetailCustomizations.h"
#include "Editor/ActorSpawner.h"
#include "Engivix/Application.h"
#include "EditorApp.h"
#include "Engivix/Scene/Scene.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/PrefabManager.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Core/BlueprintAsset.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Scene/SceneCommands.h"
#include "Engivix/Input.h"

#include "Engivix/Core/KeyCodes.h"
#include "Engivix/Renderer/Mesh.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/EditorSupport/SmartAssetPipeline.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "Engivix/Core/GameplayPhysicsAutomations.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "Engivix/UI/IGUI.h"
#include "Engivix/Physics/PhysicsWorld3D.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/quaternion.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <limits>
#include <algorithm>
#include <memory>
#include <random>
#include <unordered_set>
#include <unordered_map>

namespace Engivix {

    // --- Alt Duplicate Drag Command Methods ---
    AltDuplicateDragCommand::AltDuplicateDragCommand(
        std::shared_ptr<Scene> scene,
        const std::vector<entt::entity>& originalEntities,
        const std::vector<entt::entity>& clonedEntities,
        std::shared_ptr<SelectionState> selectionState
    )
        : m_Scene(scene)
        , m_OriginalEntities(originalEntities)
        , m_ClonedEntities(clonedEntities)
        , m_SelectionState(selectionState)
        , m_ExecutedOnce(false)
    {
        if (m_Scene) {
            for (auto ent : m_ClonedEntities) {
                if (m_Scene->GetRegistry().valid(ent)) {
                    m_StoredSnapshots.push_back(PrefabSerializer::SerializeToJSON(Entity{ ent, m_Scene.get() }));
                }
            }
        }
    }

    void AltDuplicateDragCommand::Execute() {
        if (!m_Scene) return;

        if (!m_ExecutedOnce) {
            m_ExecutedOnce = true;
            return;
        }

        m_ClonedEntities.clear();
        for (const auto& json : m_StoredSnapshots) {
            Entity newEntity = PrefabSerializer::DeserializeFromJSON(m_Scene.get(), json, false);
            if (newEntity.IsValid()) {
                m_ClonedEntities.push_back(newEntity.GetHandle());
            }
        }

        if (m_SelectionState && !m_ClonedEntities.empty()) {
            m_SelectionState->SetSelection(m_ClonedEntities);
        }
    }

    void AltDuplicateDragCommand::Undo() {
        if (!m_Scene) return;

        for (auto ent : m_ClonedEntities) {
            if (m_Scene->GetRegistry().valid(ent)) {
                m_Scene->DestroyEntity({ ent, m_Scene.get() });
            }
        }
        m_ClonedEntities.clear();

        if (m_SelectionState) {
            std::vector<entt::entity> validOriginals;
            for (auto ent : m_OriginalEntities) {
                if (m_Scene->GetRegistry().valid(ent)) {
                    validOriginals.push_back(ent);
                }
            }
            m_SelectionState->SetSelection(validOriginals);
        }
    }

    std::string AltDuplicateDragCommand::GetDescription() const {
        return "Alt-Duplicate & Drag (" + std::to_string(m_StoredSnapshots.size()) + " Entities)";
    }


    static glm::quat RotationBetweenVectors(glm::vec3 start, glm::vec3 dest) {
        start = glm::normalize(start);
        dest = glm::normalize(dest);

        float cosTheta = glm::dot(start, dest);
        glm::vec3 rotationAxis;

        if (cosTheta < -1.0f + 0.001f) {
            rotationAxis = glm::cross(glm::vec3(0.0f, 0.0f, 1.0f), start);
            if (glm::length2(rotationAxis) < 0.01f)
                rotationAxis = glm::cross(glm::vec3(1.0f, 0.0f, 0.0f), start);
            rotationAxis = glm::normalize(rotationAxis);
            return glm::angleAxis(glm::pi<float>(), rotationAxis);
        }

        if (cosTheta > 1.0f - 0.001f) {
            return glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        }

        rotationAxis = glm::cross(start, dest);
        float s = std::sqrt((1.0f + cosTheta) * 2.0f);
        float invs = 1.0f / s;

        return glm::quat(
            s * 0.5f,
            rotationAxis.x * invs,
            rotationAxis.y * invs,
            rotationAxis.z * invs
        );
    }

    LevelViewportClient::LevelViewportClient(std::shared_ptr<Engivix::SelectionState> selectionState)
        : m_selectionState(selectionState) {
    }

    glm::mat4 LevelViewportClient::GetViewMatrix() const {
        if (!Application::HasInstance()) {
            return glm::lookAt(glm::vec3(0.0f, 10.0f, 15.0f), glm::vec3(0.0f), glm::vec3(0.0f, 1.0f, 0.0f));
        }
        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& camera = app.GetEditorUI().GetEditorCamera();
        if (m_Type == ViewportType::Perspective) {
            return camera.GetViewMatrix();
        }
        auto focalPoint = camera.GetFocalPoint();
        auto distance = camera.GetDistance();
        if (m_Type == ViewportType::Top) {
            return glm::lookAt(focalPoint + glm::vec3(0.0f, distance, 0.0f), focalPoint, glm::vec3(0.0f, 0.0f, -1.0f));
        } else if (m_Type == ViewportType::Front) {
            return glm::lookAt(focalPoint + glm::vec3(0.0f, 0.0f, distance), focalPoint, glm::vec3(0.0f, 1.0f, 0.0f));
        } else if (m_Type == ViewportType::Side) {
            return glm::lookAt(focalPoint + glm::vec3(distance, 0.0f, 0.0f), focalPoint, glm::vec3(0.0f, 1.0f, 0.0f));
        }
        return camera.GetViewMatrix();
    }

    glm::mat4 LevelViewportClient::GetProjectionMatrix() const {
        if (!Application::HasInstance()) {
            float width = m_ViewportRect.z > 0.0f ? m_ViewportRect.z : 1280.0f;
            float height = m_ViewportRect.w > 0.0f ? m_ViewportRect.w : 720.0f;
            return glm::perspective(glm::radians(45.0f), width / height, 0.1f, 1000.0f);
        }
        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& camera = app.GetEditorUI().GetEditorCamera();
        if (m_Type == ViewportType::Perspective) {
            return camera.GetProjection();
        }
        auto distance = camera.GetDistance();
        float width = m_ViewportRect.z;
        float height = m_ViewportRect.w;
        float aspect = (width > 0.0f && height > 0.0f) ? (width / height) : 1.778f;
        float orthoH = std::clamp(distance * 0.9f, 12.0f, 220.0f);
        float orthoW = orthoH * aspect;
        // Use [0, 1] clip-space depth (matches NVRHI D3D12/Vulkan NDC instead of OpenGL [-1, 1])
        return glm::orthoRH_ZO(-orthoW * 0.5f, orthoW * 0.5f, -orthoH * 0.5f, orthoH * 0.5f, -500.0f, 500.0f);
    }

    glm::mat4 LevelViewportClient::GetViewProjection() const {
        return GetProjectionMatrix() * GetViewMatrix();
    }

    void LevelViewportClient::SetViewportRect(const glm::vec4& rect) {
        IViewportClient::SetViewportRect(rect);
        if (m_Type == ViewportType::Perspective && Application::HasInstance()) {
            auto& app = static_cast<EditorApp&>(Application::Get());
            app.GetEditorUI().GetState().ViewportRect = rect;
        }
    }

    void LevelViewportClient::OnViewportResized(uint32_t width, uint32_t height) {
        if (width == 0 || height == 0 || !Application::HasInstance()) return;
        if (auto scene = Application::Get().GetActiveScene()) {
            scene->OnViewportResize(width, height);
        }
        auto& app = static_cast<EditorApp&>(Application::Get());
        app.GetEditorUI().GetEditorCamera().SetViewportSize((float)width, (float)height);
        if (m_Type == ViewportType::Perspective) {
            app.GetEditorUI().GetState().ViewportRect.z = (float)width;
            app.GetEditorUI().GetState().ViewportRect.w = (float)height;
        }
    }

    void LevelViewportClient::OnTick(float deltaTime) {
        if (m_isRotatingSun) {
            bool ctrlPressed = Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftControl) || Engivix::Input::IsKeyPressed(Engivix::KeyCode::RightControl);
            bool lPressed = Engivix::Input::IsKeyPressed(Engivix::KeyCode::L);
            if (!ctrlPressed || !lPressed) {
                RotateSunEnd();
            }
        }

        if (m_PilotedEntity != entt::null) {
            auto scene = Application::Get().GetActiveScene();
            if (scene && scene->GetRegistry().valid(m_PilotedEntity) && scene->GetRegistry().all_of<TransformComponent>(m_PilotedEntity)) {
                if (Engivix::Input::IsKeyPressed(Engivix::KeyCode::Escape)) {
                    StopPiloting();
                } else {
                    auto& app = static_cast<EditorApp&>(Application::Get());
                    auto& camera = app.GetEditorUI().GetState().Camera;
                    auto& tc = scene->GetRegistry().get<TransformComponent>(m_PilotedEntity);
                    tc.Translation = camera.GetPosition();
                    tc.Rotation = glm::vec3(camera.GetPitch(), camera.GetYaw(), 0.0f);
                    tc.DirtyTick++;
                    tc.IsWorldDirty = true;
                }
            } else {
                m_PilotedEntity = entt::null;
            }
        }

        auto widget = m_ViewportWidget.lock();
        if (!widget) return;

        if (m_Type == ViewportType::Perspective) {
            auto fb = widget->GetFramebuffer();
            if (fb && fb->GetSpecification().Width > 0 && fb->GetSpecification().Height > 0) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                app.GetEditorUI().GetEditorCamera().SetViewportSize((float)fb->GetSpecification().Width, (float)fb->GetSpecification().Height);
                app.GetEditorUI().GetState().ViewportRect.z = (float)fb->GetSpecification().Width;
                app.GetEditorUI().GetState().ViewportRect.w = (float)fb->GetSpecification().Height;
            }

            if (Application::Get().GetSceneManager().GetActiveScene()) {
                auto scene = Application::Get().GetSceneManager().GetActiveScene();
                if (scene) {
                    auto view = scene->GetRegistry().view<UIComponent>();
                    bool foundUI = false;
                    for (auto entity : view) {
                        auto& ui = view.get<UIComponent>(entity);
                        if (ui.Space == EUISpace::WorldSpace) continue; // WorldSpace UI is rendered into 3D scene space
                        Ref<Engivix::UI::SWidget> uiWidget = nullptr;
                        if (ui.IGUIRoot) {
                            uiWidget = ui.IGUIRoot->GetUIWidget();
                            if (!uiWidget) {
                                uiWidget = ui.IGUIRoot->Build();
                            }
                        } else if (ui.RootWidget) {
                            try {
                                auto* rawWidget = static_cast<Engivix::UI::SWidget*>(ui.RootWidget);
                                if (rawWidget) {
                                    uiWidget = rawWidget->shared_from_this();
                                }
                            } catch (const std::bad_weak_ptr& e) {
                                ENG_CORE_WARN("LevelViewportClient: UIComponent::RootWidget is not managed by an active Ref/shared_ptr: {0}", e.what());
                                uiWidget = nullptr;
                            } catch (const std::exception& e) {
                                ENG_CORE_WARN("LevelViewportClient: Exception accessing UIComponent::RootWidget: {0}", e.what());
                                uiWidget = nullptr;
                            } catch (...) {
                                ENG_CORE_WARN("LevelViewportClient: Unknown exception accessing UIComponent::RootWidget");
                                uiWidget = nullptr;
                            }
                        }

                        if (uiWidget) {
                            if (widget->GetUIOverlay()->getContentWidget() != uiWidget) {
                                widget->GetUIOverlay()->setContent(uiWidget);
                            }
                            foundUI = true;
                            break;
                        }
                    }
                    if (!foundUI && widget->GetUIOverlay()->getContentWidget()) {
                        widget->GetUIOverlay()->setContent(nullptr);
                    }

                    auto msgOverlay = widget->GetMsgOverlay();
                    auto& msgs = scene->GetScreenMessages();
                    bool messagesChanged = false;
                    if (msgOverlay->getChildren().size() != msgs.size()) {
                        messagesChanged = true;
                    }
                    while (msgOverlay->getChildren().size() > msgs.size()) {
                        auto children = msgOverlay->getChildren();
                        msgOverlay->removeChild(children.back());
                    }

                    auto children = msgOverlay->getChildren();
                    for (size_t i = 0; i < msgs.size(); ++i) {
                        if (i < children.size()) {
                            auto textBlock = static_pointer_cast<Engivix::UI::STextBlock>(children[i]);
                            if (textBlock->getText() != msgs[i].Text || textBlock->getColor() != msgs[i].Color) {
                                textBlock->text(msgs[i].Text);
                                textBlock->color(msgs[i].Color);
                                messagesChanged = true;
                            }
                        } else {
                            msgOverlay->addSlot()
                                .content(SNew(Engivix::UI::STextBlock)
                                    .text(msgs[i].Text)
                                    .color(msgs[i].Color)
                                    .widget);
                            messagesChanged = true;
                        }
                    }
                    if (messagesChanged) {
                        msgOverlay->invalidate(Engivix::UI::SWidget::EInvalidateReason::Layout);
                    }
                }
            } else {
                if (widget->GetUIOverlay()->getContentWidget()) {
                    widget->GetUIOverlay()->setContent(nullptr);
                }
                widget->GetMsgOverlay()->clearSlots();
            }
        }
    }

    bool LevelViewportClient::CanAcceptDrop(const Engivix::UI::FDragDropEvent& event) const {
        if (!event.operation) return false;
        const std::string& tag = event.operation->getTag();
        if (tag == "Asset" || tag == "Primitive") return true;
        if (tag == "NativeFiles") {
            auto nativeOp = std::dynamic_pointer_cast<Engivix::UI::FNativeFileDragDropOp>(event.operation);
            if (nativeOp && !nativeOp->files.empty()) {
                for (const auto& file : nativeOp->files) {
                    std::string ext = std::filesystem::path(file).extension().string();
                    for (auto& c : ext) if (c >= 'A' && c <= 'Z') c += 32;
                    if (ext == ".obj" || ext == ".fbx" || ext == ".gltf" || ext == ".glb" || ext == ".dae" || ext == ".stl" ||
                        ext == ".exmesh" || ext == ".exprefab" || ext == ".exmat" || ext == ".exbp") {
                        return true;
                    }
                }
            }
        }
        return false;
    }

    bool LevelViewportClient::OnDrop(const Engivix::UI::FDragDropEvent& event) {
        if (!event.operation) return false;
        const std::string& tag = event.operation->getTag();
        if (tag == "Asset") {
            handleAssetDrop(event.mousePosition, event.operation->getPayload<std::string>());
            return true;
        } else if (tag == "NativeFiles") {
            auto nativeOp = std::dynamic_pointer_cast<Engivix::UI::FNativeFileDragDropOp>(event.operation);
            if (nativeOp && !nativeOp->files.empty()) {
                for (const auto& file : nativeOp->files) {
                    handleAssetDrop(event.mousePosition, file);
                }
                return true;
            }
        } else if (tag == "Primitive") {
            handlePrimitiveDrop(event.mousePosition, event.operation->getPayload<std::string>());
            return true;
        }
        return false;
    }
    void LevelViewportClient::CalculateEntityBounds(std::shared_ptr<Engivix::Scene> scene, entt::entity entity, glm::vec3& outLocalMin, glm::vec3& outLocalMax, float& outRadius) {
        outLocalMin = glm::vec3(-0.5f);
        outLocalMax = glm::vec3(0.5f);
        outRadius = 0.5f;

        if (!scene || entity == entt::null || !scene->GetRegistry().valid(entity)) return;

        auto& registry = scene->GetRegistry();
        if (registry.all_of<Engivix::MeshRendererComponent>(entity)) {
            auto& mrc = registry.get<Engivix::MeshRendererComponent>(entity);
            if (mrc.MeshCached) {
                auto& b = mrc.MeshCached->GetBounds();
                outLocalMin = b.Min;
                outLocalMax = b.Max;
                outRadius = b.Radius;
            } else if (mrc.MeshData) {
                auto mesh = Engivix::AssetManager::GetMesh(mrc.MeshData);
                if (mesh) {
                    auto& b = mesh->GetBounds();
                    outLocalMin = b.Min;
                    outLocalMax = b.Max;
                    outRadius = b.Radius;
                }
            }
        } else if (registry.all_of<Engivix::BoxColliderComponent>(entity)) {
            auto& box = registry.get<Engivix::BoxColliderComponent>(entity);
            outLocalMin = box.Offset - box.Size;
            outLocalMax = box.Offset + box.Size;
            outRadius = glm::length(box.Size);
        } else if (registry.all_of<Engivix::SphereColliderComponent>(entity)) {
            auto& sph = registry.get<Engivix::SphereColliderComponent>(entity);
            outLocalMin = sph.Offset - glm::vec3(sph.Radius);
            outLocalMax = sph.Offset + glm::vec3(sph.Radius);
            outRadius = sph.Radius;
        } else if (registry.all_of<Engivix::CapsuleColliderComponent>(entity)) {
            auto& cap = registry.get<Engivix::CapsuleColliderComponent>(entity);
            float halfH = cap.Height * 0.5f;
            outLocalMin = cap.Offset - glm::vec3(cap.Radius, halfH + cap.Radius, cap.Radius);
            outLocalMax = cap.Offset + glm::vec3(cap.Radius, halfH + cap.Radius, cap.Radius);
            outRadius = halfH + cap.Radius;
        }

        if (outRadius < 0.01f) outRadius = 0.5f;
        if (glm::distance(outLocalMin, outLocalMax) < 0.001f) {
            outLocalMin = glm::vec3(-outRadius);
            outLocalMax = glm::vec3(outRadius);
        }
    }

    void LevelViewportClient::CalculateEntityWorldAABB(std::shared_ptr<Engivix::Scene> scene, entt::entity entity, glm::vec3& outWorldMin, glm::vec3& outWorldMax) {
        outWorldMin = glm::vec3(-0.5f);
        outWorldMax = glm::vec3(0.5f);
        if (!scene || entity == entt::null || !scene->GetRegistry().valid(entity)) return;

        glm::vec3 locMin, locMax;
        float radius;
        CalculateEntityBounds(scene, entity, locMin, locMax, radius);

        glm::mat4 worldTr = scene->GetWorldTransform(entity);
        glm::vec3 corners[8] = {
            {locMin.x, locMin.y, locMin.z},
            {locMin.x, locMin.y, locMax.z},
            {locMin.x, locMax.y, locMin.z},
            {locMin.x, locMax.y, locMax.z},
            {locMax.x, locMin.y, locMin.z},
            {locMax.x, locMin.y, locMax.z},
            {locMax.x, locMax.y, locMin.z},
            {locMax.x, locMax.y, locMax.z}
        };

        outWorldMin = glm::vec3(std::numeric_limits<float>::max());
        outWorldMax = glm::vec3(-std::numeric_limits<float>::max());
        for (int i = 0; i < 8; ++i) {
            glm::vec3 worldCorner = glm::vec3(worldTr * glm::vec4(corners[i], 1.0f));
            outWorldMin = glm::min(outWorldMin, worldCorner);
            outWorldMax = glm::max(outWorldMax, worldCorner);
        }
    }

    LevelViewportClient::RaycastHit LevelViewportClient::RaycastSceneStatic(std::shared_ptr<Engivix::Scene> scene, const glm::vec3& rayOrigin, const glm::vec3& rayDir, entt::entity ignoreEntity) {
        RaycastHit result;
        result.Hit = false;
        result.Distance = std::numeric_limits<float>::max();

        if (!scene) return result;

        auto& registry = scene->GetRegistry();
        auto transformView = registry.view<Engivix::TransformComponent>();

        for (auto other : transformView) {
            if (other == ignoreEntity) continue;
            if (registry.all_of<Engivix::TagComponent>(other)) {
                if (!registry.get<Engivix::TagComponent>(other).IsVisible) continue;
            }

            if (!registry.all_of<Engivix::MeshRendererComponent>(other) &&
                !registry.all_of<Engivix::BoxColliderComponent>(other) &&
                !registry.all_of<Engivix::SphereColliderComponent>(other) &&
                !registry.all_of<Engivix::CapsuleColliderComponent>(other) &&
                !registry.all_of<Engivix::CameraComponent>(other) &&
                !registry.all_of<Engivix::PlayerStartComponent>(other) &&
                !registry.all_of<Engivix::ParticleEmitterComponent>(other) &&
                !registry.all_of<Engivix::PointLightComponent>(other)) {
                continue;
            }

            glm::mat4 worldTr = scene->GetWorldTransform(other);
            float det = glm::determinant(worldTr);
            if (std::abs(det) < 1e-6f) continue;

            glm::mat4 invWorld = glm::inverse(worldTr);
            glm::vec3 localRayOrigin = glm::vec3(invWorld * glm::vec4(rayOrigin, 1.0f));
            glm::vec3 localRayDir = glm::normalize(glm::vec3(invWorld * glm::vec4(rayDir, 0.0f)));

            glm::vec3 locMin, locMax;
            float radius;
            CalculateEntityBounds(scene, other, locMin, locMax, radius);

            if (registry.all_of<Engivix::PlayerStartComponent>(other) && !registry.all_of<Engivix::MeshRendererComponent>(other)) {
                const auto& ps = registry.get<Engivix::PlayerStartComponent>(other);
                const float pickRadius = std::max(0.65f, ps.SpawnRadius);
                const glm::vec3 proxyCenter = glm::vec3(0.0f, 0.85f, 0.0f);
                const glm::vec3 oc = localRayOrigin - proxyCenter;
                const float b = glm::dot(oc, localRayDir);
                const float c = glm::dot(oc, oc) - pickRadius * pickRadius;
                const float disc = b * b - c;
                if (disc >= 0.0f) {
                    const float sqrtDisc = std::sqrt(disc);
                    float t = -b - sqrtDisc;
                    if (t < 0.001f) t = -b + sqrtDisc;
                    if (t > 0.001f) {
                        const glm::vec3 localHit = localRayOrigin + localRayDir * t;
                        const glm::vec3 worldHit = glm::vec3(worldTr * glm::vec4(localHit, 1.0f));
                        const float dist = glm::distance(rayOrigin, worldHit);
                        if (dist < result.Distance) {
                            result.Hit = true;
                            result.Distance = dist;
                            result.Point = worldHit;
                            result.Normal = glm::normalize(worldHit - glm::vec3(worldTr * glm::vec4(proxyCenter, 1.0f)));
                            result.Entity = other;
                        }
                    }
                }
                continue;
            }

            if (registry.all_of<Engivix::ParticleEmitterComponent>(other) && !registry.all_of<Engivix::MeshRendererComponent>(other)) {
                const auto& pe = registry.get<Engivix::ParticleEmitterComponent>(other);
                glm::vec3 boxMin, boxMax;
                if (pe.Type == Engivix::GPUParticleType::Fire || pe.Type == Engivix::GPUParticleType::Smoke) {
                    const float halfW = std::clamp(pe.Size * 2.2f, 0.45f, 1.25f);
                    const float plumeH = std::clamp(pe.InitialSpeed * pe.Lifetime * 0.9f, 0.9f, 2.8f);
                    boxMin = glm::vec3(-halfW, -0.15f, -halfW);
                    boxMax = glm::vec3( halfW, plumeH,  halfW);
                } else {
                    const float r = std::clamp(pe.Size * 2.5f, 0.50f, 1.20f);
                    boxMin = glm::vec3(-r, -r, -r);
                    boxMax = glm::vec3( r,  r,  r);
                }
                float tMin = 0.0f, tMax = 1e9f;
                bool hitBox = true;
                for (int axis = 0; axis < 3; ++axis) {
                    if (std::abs(localRayDir[axis]) < 1e-6f) {
                        if (localRayOrigin[axis] < boxMin[axis] || localRayOrigin[axis] > boxMax[axis]) { hitBox = false; break; }
                    } else {
                        float invD = 1.0f / localRayDir[axis];
                        float t0 = (boxMin[axis] - localRayOrigin[axis]) * invD;
                        float t1 = (boxMax[axis] - localRayOrigin[axis]) * invD;
                        if (t0 > t1) std::swap(t0, t1);
                        tMin = std::max(tMin, t0);
                        tMax = std::min(tMax, t1);
                        if (tMin > tMax) { hitBox = false; break; }
                    }
                }
                if (hitBox && tMax > 0.001f) {
                    const float t = (tMin > 0.001f) ? tMin : tMax;
                    const glm::vec3 localHit = localRayOrigin + localRayDir * t;
                    const glm::vec3 worldHit = glm::vec3(worldTr * glm::vec4(localHit, 1.0f));
                    const float dist = glm::distance(rayOrigin, worldHit);
                    if (dist < result.Distance) {
                        result.Hit = true;
                        result.Distance = dist;
                        result.Point = worldHit;
                        result.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
                        result.Entity = other;
                    }
                }
                continue;
            }

            if (registry.all_of<Engivix::CameraComponent>(other) && !registry.all_of<Engivix::MeshRendererComponent>(other)) {
                glm::vec3 oc = localRayOrigin;
                float b = glm::dot(oc, localRayDir);
                float camRadius = 0.45f;
                float c = glm::dot(oc, oc) - camRadius * camRadius;
                float disc = b * b - c;
                if (disc >= 0.0f) {
                    float sqrtDisc = std::sqrt(disc);
                    float t = -b - sqrtDisc;
                    if (t < 0.001f) t = -b + sqrtDisc;
                    if (t > 0.001f) {
                        glm::vec3 localHit = localRayOrigin + localRayDir * t;
                        glm::vec3 worldHit = glm::vec3(worldTr * glm::vec4(localHit, 1.0f));
                        float dist = glm::distance(rayOrigin, worldHit);
                        if (dist < result.Distance) {
                            result.Hit = true;
                            result.Distance = dist;
                            result.Point = worldHit;
                            result.Normal = glm::normalize(worldHit - glm::vec3(worldTr[3]));
                            result.Entity = other;
                        }
                    }
                }
                continue;
            }

            if (registry.all_of<Engivix::SphereColliderComponent>(other) && !registry.all_of<Engivix::MeshRendererComponent>(other)) {
                auto& sph = registry.get<Engivix::SphereColliderComponent>(other);
                glm::vec3 oc = localRayOrigin - sph.Offset;
                float b = glm::dot(oc, localRayDir);
                float c = glm::dot(oc, oc) - sph.Radius * sph.Radius;
                float disc = b * b - c;
                if (disc >= 0.0f) {
                    float sqrtDisc = std::sqrt(disc);
                    float t = -b - sqrtDisc;
                    if (t < 0.001f) t = -b + sqrtDisc;
                    if (t > 0.001f) {
                        glm::vec3 localHit = localRayOrigin + localRayDir * t;
                        glm::vec3 worldHit = glm::vec3(worldTr * glm::vec4(localHit, 1.0f));
                        float dist = glm::distance(rayOrigin, worldHit);
                        if (dist < result.Distance) {
                            result.Hit = true;
                            result.Distance = dist;
                            result.Point = worldHit;
                            glm::vec3 localNormal = glm::normalize(localHit - sph.Offset);
                            result.Normal = glm::normalize(glm::vec3(glm::transpose(invWorld) * glm::vec4(localNormal, 0.0f)));
                            result.Entity = other;
                        }
                    }
                }
            } else {
                float tmin = -1e9f, tmax = 1e9f;
                glm::vec3 enterNorm(0.0f);
                bool validIntersection = true;

                for (int i = 0; i < 3; ++i) {
                    if (std::abs(localRayDir[i]) > 1e-6f) {
                        float invD = 1.0f / localRayDir[i];
                        float t0 = (locMin[i] - localRayOrigin[i]) * invD;
                        float t1 = (locMax[i] - localRayOrigin[i]) * invD;
                        glm::vec3 n0(0.0f), n1(0.0f);
                        n0[i] = -1.0f;
                        n1[i] = 1.0f;
                        if (invD < 0.0f) {
                            std::swap(t0, t1);
                            std::swap(n0, n1);
                        }
                        if (t0 > tmin) {
                            tmin = t0;
                            enterNorm = n0;
                        }
                        tmax = std::min(tmax, t1);
                        if (tmin > tmax) {
                            validIntersection = false;
                            break;
                        }
                    } else {
                        if (localRayOrigin[i] < locMin[i] || localRayOrigin[i] > locMax[i]) {
                            validIntersection = false;
                            break;
                        }
                    }
                }

                if (validIntersection && tmax > 0.001f) {
                    float hitT = (tmin > 0.001f) ? tmin : tmax;
                    glm::vec3 localHit = localRayOrigin + localRayDir * hitT;
                    glm::vec3 worldHit = glm::vec3(worldTr * glm::vec4(localHit, 1.0f));
                    float dist = glm::distance(rayOrigin, worldHit);
                    if (dist > 0.001f && dist < result.Distance) {
                        result.Hit = true;
                        result.Distance = dist;
                        result.Point = worldHit;
                        glm::vec3 worldNorm = glm::normalize(glm::vec3(glm::transpose(invWorld) * glm::vec4(enterNorm, 0.0f)));
                        if (glm::dot(worldNorm, rayDir) > 0.0f) worldNorm = -worldNorm;
                        result.Normal = worldNorm;
                        result.Entity = other;
                    }
                }
            }
        }

        // Default floor plane at Y = 0.0f
        if (std::abs(rayDir.y) > 1e-6f) {
            float t = -rayOrigin.y / rayDir.y;
            if (t > 0.001f) {
                glm::vec3 worldHit = rayOrigin + rayDir * t;
                float dist = glm::distance(rayOrigin, worldHit);
                if (dist < result.Distance) {
                    result.Hit = true;
                    result.Distance = dist;
                    result.Point = worldHit;
                    result.Normal = (rayOrigin.y >= 0.0f) ? glm::vec3(0.0f, 1.0f, 0.0f) : glm::vec3(0.0f, -1.0f, 0.0f);
                    result.Entity = entt::null;
                }
            }
        }

        return result;
    }

    LevelViewportClient::RaycastHit LevelViewportClient::RaycastScene(const glm::vec3& rayOrigin, const glm::vec3& rayDir, entt::entity ignoreEntity, std::shared_ptr<Engivix::Scene> sceneOverride) const {
        auto scene = sceneOverride ? sceneOverride : (Engivix::Application::HasInstance() ? Engivix::Application::Get().GetActiveScene() : nullptr);
        return RaycastSceneStatic(scene, rayOrigin, rayDir, ignoreEntity);
    }

    void LevelViewportClient::SnapEntitiesToFloor(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection) {
        if (!scene || !selection) return;

        std::vector<entt::entity> entitiesToSnap;
        if (!selection->SelectedEntities.empty()) {
            entitiesToSnap = selection->SelectedEntities;
        } else if (selection->GetPrimary() != entt::null) {
            entitiesToSnap.push_back(selection->GetPrimary());
        }

        if (entitiesToSnap.empty()) return;

        std::vector<std::shared_ptr<ICommand>> commands;

        for (auto ent : entitiesToSnap) {
            if (!scene->GetRegistry().valid(ent)) continue;
            if (!scene->GetRegistry().all_of<TransformComponent>(ent)) continue;

            auto oldTransform = scene->GetRegistry().get<TransformComponent>(ent);
            glm::mat4 worldTr = scene->GetWorldTransform(ent);

            glm::vec3 worldMin, worldMax;
            CalculateEntityWorldAABB(scene, ent, worldMin, worldMax);

            float bottomOffset = worldTr[3].y - worldMin.y;

            glm::vec3 rayOrigin = glm::vec3(worldTr[3].x, worldMax.y + 0.05f, worldTr[3].z);
            glm::vec3 rayDir = glm::vec3(0.0f, -1.0f, 0.0f);

            auto hit = RaycastSceneStatic(scene, rayOrigin, rayDir, ent);

            float targetFloorY = 0.0f;
            if (hit.Hit && hit.Point.y <= worldMin.y + 0.05f) {
                targetFloorY = hit.Point.y;
            } else {
                targetFloorY = 0.0f;
            }

            float deltaY = (targetFloorY + bottomOffset) - worldTr[3].y;
            if (std::abs(deltaY) > 0.0001f) {
                auto newTransform = oldTransform;
                newTransform.Translation.y += deltaY;
                newTransform.SetDirty();

                commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, ent, newTransform));

                std::string name = "Entity";
                if (scene->GetRegistry().all_of<TagComponent>(ent)) {
                    name = scene->GetRegistry().get<TagComponent>(ent).Tag;
                }
                Engivix::UI::UILogger::info("Snapped '{}' to floor at Y = {:.2f}", name, targetFloorY);
            }
        }

        if (!commands.empty()) {
            if (commands.size() == 1) {
                CommandHistory::ExecuteCommand(commands[0]);
            } else {
                CommandHistory::ExecuteCommand(std::make_shared<CompositeCommand>(commands, "Snap To Floor"));
            }
        }
    }

    void LevelViewportClient::SnapSelectedToFloor(std::shared_ptr<Engivix::Scene> sceneOverride) {
        auto scene = sceneOverride ? sceneOverride : Engivix::Application::Get().GetActiveScene();
        if (!scene || !m_selectionState) return;

        SnapEntitiesToFloor(scene, m_selectionState);

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    glm::quat LevelViewportClient::ComputeSurfaceAlignment(const glm::vec3& normal, float yawRadians) {
        glm::vec3 n = glm::length2(normal) > 0.0001f ? glm::normalize(normal) : glm::vec3(0.0f, 1.0f, 0.0f);
        float dotUp = glm::dot(n, glm::vec3(0.0f, 1.0f, 0.0f));

        if (dotUp > 0.85f) {
            // Floor or gentle slope: align Up with surface normal, preserve Yaw
            glm::quat alignQuat = RotationBetweenVectors(glm::vec3(0.0f, 1.0f, 0.0f), n);
            glm::quat yawQuat = glm::angleAxis(yawRadians, glm::vec3(0.0f, 1.0f, 0.0f));
            return alignQuat * yawQuat;
        } else if (dotUp < -0.85f) {
            // Ceiling: upside down
            glm::quat alignQuat = RotationBetweenVectors(glm::vec3(0.0f, 1.0f, 0.0f), n);
            glm::quat yawQuat = glm::angleAxis(yawRadians, glm::vec3(0.0f, 1.0f, 0.0f));
            return alignQuat * yawQuat;
        } else {
            // Vertical or steep wall:
            // Local +Y points up along wall surface (orthogonal to normal, towards world up)
            // Local +Z points away from wall along normal N
            // Local +X points sideways along wall
            glm::vec3 wallUp = glm::vec3(0.0f, 1.0f, 0.0f) - n * dotUp;
            if (glm::length2(wallUp) < 0.001f) {
                wallUp = glm::vec3(0.0f, 1.0f, 0.0f);
            } else {
                wallUp = glm::normalize(wallUp);
            }
            glm::vec3 wallRight = glm::normalize(glm::cross(wallUp, n));
            wallUp = glm::normalize(glm::cross(n, wallRight));

            glm::mat3 rotMatrix(wallRight, wallUp, n);
            return glm::quat_cast(rotMatrix);
        }
    }

    void LevelViewportClient::SnapEntitiesToSurface(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection) {
        if (!scene || !selection) return;

        std::vector<entt::entity> entitiesToSnap;
        if (!selection->SelectedEntities.empty()) {
            entitiesToSnap = selection->SelectedEntities;
        } else if (selection->GetPrimary() != entt::null) {
            entitiesToSnap.push_back(selection->GetPrimary());
        }

        if (entitiesToSnap.empty()) return;

        std::vector<std::shared_ptr<ICommand>> commands;

        for (auto ent : entitiesToSnap) {
            if (!scene->GetRegistry().valid(ent)) continue;
            if (!scene->GetRegistry().all_of<TransformComponent>(ent)) continue;

            auto oldTransform = scene->GetRegistry().get<TransformComponent>(ent);
            glm::mat4 worldTr = scene->GetWorldTransform(ent);

            glm::vec3 worldMin, worldMax;
            CalculateEntityWorldAABB(scene, ent, worldMin, worldMax);
            glm::vec3 center = 0.5f * (worldMin + worldMax);

            struct ProbeDir { glm::vec3 origin; glm::vec3 dir; };
            std::vector<ProbeDir> probes = {
                { glm::vec3(center.x, worldMax.y + 0.05f, center.z), glm::vec3(0.0f, -1.0f, 0.0f) }, // Downward
                { center, -glm::normalize(glm::vec3(worldTr[2])) },                                   // Back
                { center, glm::normalize(glm::vec3(worldTr[2])) },                                    // Forward
                { center, -glm::normalize(glm::vec3(worldTr[0])) },                                   // Left
                { center, glm::normalize(glm::vec3(worldTr[0])) }                                     // Right
            };

            RaycastHit closestHit;
            closestHit.Hit = false;
            closestHit.Distance = std::numeric_limits<float>::max();

            for (const auto& probe : probes) {
                auto hit = RaycastSceneStatic(scene, probe.origin, probe.dir, ent);
                if (hit.Hit && hit.Distance < closestHit.Distance) {
                    closestHit = hit;
                }
            }

            if (!closestHit.Hit) {
                closestHit.Hit = true;
                closestHit.Point = glm::vec3(center.x, 0.0f, center.z);
                closestHit.Normal = glm::vec3(0.0f, 1.0f, 0.0f);
            }

            float bottomOffset = worldTr[3].y - worldMin.y;
            if (bottomOffset <= 0.01f) bottomOffset = 0.5f;

            glm::vec3 newPos = closestHit.Point + closestHit.Normal * bottomOffset;
            glm::quat newRot = ComputeSurfaceAlignment(closestHit.Normal, oldTransform.Rotation.y);

            auto newTransform = oldTransform;
            newTransform.Translation = newPos;
            newTransform.SetRotation(newRot);
            newTransform.SetDirty();

            commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, ent, newTransform));

            std::string name = "Entity";
            if (scene->GetRegistry().all_of<TagComponent>(ent)) {
                name = scene->GetRegistry().get<TagComponent>(ent).Tag;
            }
            Engivix::UI::UILogger::info("Aligned and snapped '{}' to surface at ({:.2f}, {:.2f}, {:.2f})", name, newPos.x, newPos.y, newPos.z);
        }

        if (!commands.empty()) {
            if (commands.size() == 1) {
                CommandHistory::ExecuteCommand(commands[0]);
            } else {
                CommandHistory::ExecuteCommand(std::make_shared<CompositeCommand>(commands, "Snap To Surface"));
            }
        }
    }

    void LevelViewportClient::SnapSelectedToSurface(std::shared_ptr<Engivix::Scene> sceneOverride) {
        auto scene = sceneOverride ? sceneOverride : Engivix::Application::Get().GetActiveScene();
        if (!scene || !m_selectionState) return;

        SnapEntitiesToSurface(scene, m_selectionState);

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void LevelViewportClient::PhysicsDropEntities(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection) {
        if (!scene || !selection) return;

        std::vector<entt::entity> entitiesToDrop;
        if (!selection->SelectedEntities.empty()) {
            entitiesToDrop = selection->SelectedEntities;
        } else if (selection->GetPrimary() != entt::null) {
            entitiesToDrop.push_back(selection->GetPrimary());
        }

        if (entitiesToDrop.empty()) return;

        auto& reg = scene->GetRegistry();

        auto floorEntity = scene->CreateEntity("__PhysicsDrop_Floor__");
        auto& ftr = floorEntity.GetComponent<TransformComponent>();
        ftr.Translation = glm::vec3(0.0f, -0.25f, 0.0f);
        auto& fbox = floorEntity.AddComponent<BoxColliderComponent>();
        fbox.Size = glm::vec3(500.0f, 0.25f, 500.0f);
        auto& frb = floorEntity.AddComponent<RigidbodyComponent>();
        frb.Type = RigidbodyComponent::BodyType::Static;

        struct DroppingEntityState {
            entt::entity Entity;
            TransformComponent InitialTransform;
            bool HadRigidBody = false;
            RigidbodyComponent OriginalRB;
            bool AddedTempCollider = false;
        };
        std::vector<DroppingEntityState> states;

        for (auto ent : entitiesToDrop) {
            if (!reg.valid(ent) || !reg.all_of<TransformComponent>(ent)) continue;

            DroppingEntityState state;
            state.Entity = ent;
            state.InitialTransform = reg.get<TransformComponent>(ent);
            state.HadRigidBody = reg.all_of<RigidbodyComponent>(ent);
            if (state.HadRigidBody) state.OriginalRB = reg.get<RigidbodyComponent>(ent);

            if (!reg.all_of<BoxColliderComponent>(ent) && !reg.all_of<SphereColliderComponent>(ent) && !reg.all_of<CapsuleColliderComponent>(ent)) {
                glm::vec3 locMin, locMax;
                float radius;
                CalculateEntityBounds(scene, ent, locMin, locMax, radius);
                auto& box = reg.emplace<BoxColliderComponent>(ent);
                box.Size = glm::max(glm::vec3(0.05f), (locMax - locMin) * 0.5f);
                box.Offset = (locMin + locMax) * 0.5f;
                state.AddedTempCollider = true;
            }

            auto& rb = reg.emplace_or_replace<RigidbodyComponent>(ent);
            rb.Type = RigidbodyComponent::BodyType::Dynamic;
            rb.Mass = 10.0f;
            rb.LinearDamping = 0.2f;
            rb.AngularDamping = 0.2f;

            states.push_back(state);
        }

        PhysicsWorld3D physicsWorld(scene.get());
        physicsWorld.OnRuntimeStart();

        const float fixedTimeStep = 1.0f / 60.0f;
        for (int step = 0; step < 120; ++step) {
            physicsWorld.OnUpdateRuntime(fixedTimeStep);
        }

        physicsWorld.OnRuntimeStop();

        scene->DestroyEntity(floorEntity);

        std::vector<std::shared_ptr<ICommand>> commands;
        for (auto& state : states) {
            auto finalTransform = reg.get<TransformComponent>(state.Entity);
            if (state.AddedTempCollider) {
                reg.remove<BoxColliderComponent>(state.Entity);
            }
            if (state.HadRigidBody) {
                reg.replace<RigidbodyComponent>(state.Entity, state.OriginalRB);
            } else {
                reg.remove<RigidbodyComponent>(state.Entity);
            }

            reg.replace<TransformComponent>(state.Entity, state.InitialTransform);
            commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, state.Entity, finalTransform));
        }

        if (!commands.empty()) {
            CommandHistory::ExecuteCommand(std::make_shared<CompositeCommand>(commands, "Physics Drop Entities (" + std::to_string(commands.size()) + ")"));
            ENG_CORE_INFO("Completed Physics Drop for {} entities.", commands.size());
        }
    }

    void LevelViewportClient::PhysicsDropSelected(std::shared_ptr<Engivix::Scene> sceneOverride) {
        auto scene = sceneOverride ? sceneOverride : Engivix::Application::Get().GetActiveScene();
        if (!scene || !m_selectionState) return;

        PhysicsDropEntities(scene, m_selectionState);

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    std::vector<entt::entity> LevelViewportClient::ScatterFoliage(
        std::shared_ptr<Engivix::Scene> scene,
        const glm::vec3& centerPoint,
        const glm::vec3& surfaceNormal,
        const FoliageScatterSettings& settings
    ) {
        std::vector<entt::entity> createdEntities;
        if (!scene || settings.Density <= 0) return createdEntities;

        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_real_distribution<float> distAngle(0.0f, glm::two_pi<float>());
        std::uniform_real_distribution<float> distRadius(0.0f, 1.0f);
        std::uniform_real_distribution<float> distScale(settings.MinScale, settings.MaxScale);
        std::uniform_real_distribution<float> distYaw(0.0f, glm::two_pi<float>());

        glm::vec3 up = glm::length2(surfaceNormal) > 0.0001f ? glm::normalize(surfaceNormal) : glm::vec3(0.0f, 1.0f, 0.0f);
        glm::vec3 tangent = std::abs(up.y) < 0.999f ? glm::normalize(glm::cross(up, glm::vec3(0.0f, 1.0f, 0.0f))) : glm::vec3(1.0f, 0.0f, 0.0f);
        glm::vec3 bitangent = glm::normalize(glm::cross(up, tangent));

        for (int i = 0; i < settings.Density; ++i) {
            float angle = distAngle(gen);
            float r = std::sqrt(distRadius(gen)) * settings.BrushRadius;

            glm::vec3 offset = (tangent * std::cos(angle) + bitangent * std::sin(angle)) * r;
            glm::vec3 probeOrigin = centerPoint + offset + up * 5.0f;
            glm::vec3 probeDir = -up;

            auto hit = RaycastSceneStatic(scene, probeOrigin, probeDir);
            glm::vec3 spawnPos = hit.Hit ? hit.Point : (centerPoint + offset);
            glm::vec3 normal = hit.Hit ? hit.Normal : up;

            float yaw = settings.RandomYaw ? distYaw(gen) : 0.0f;
            glm::quat rot = settings.AlignToNormal ? ComputeSurfaceAlignment(normal, yaw) : glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
            float scaleVal = distScale(gen);

            std::string primName = settings.SelectedPrimitive.empty() ? "Cube" : settings.SelectedPrimitive;
            auto entity = scene->CreateEntity(primName);
            auto& tr = entity.GetComponent<TransformComponent>();
            tr.Translation = spawnPos;
            tr.SetRotation(rot);
            tr.Scale = glm::vec3(scaleVal);

            auto& mrc = entity.AddComponent<MeshRendererComponent>();
            if (!settings.MeshAssets.empty()) {
                int meshIdx = i % (int)settings.MeshAssets.size();
                mrc.MeshData = AssetManager::ImportAsset(settings.MeshAssets[meshIdx]);
                mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
            } else {
                mrc.MeshData = AssetManager::ImportAsset("EngineContent/models/" + primName + ".glb");
                mrc.Material = AssetManager::ImportAsset("EngineContent/materials/Default.exmat");
                if (primName == "Cube") mrc.MeshCached = Renderer3D::GetCubeMesh();
                else if (primName == "Sphere") mrc.MeshCached = Renderer3D::GetSphereMesh();
                else if (primName == "Cylinder") mrc.MeshCached = Renderer3D::GetCylinderMesh();
                else if (primName == "Torus") mrc.MeshCached = Renderer3D::GetTorusMesh();
                else if (primName == "Cone") mrc.MeshCached = Renderer3D::GetConeMesh();
                mrc.CachedMeshHandle = mrc.MeshData;
                mrc.MeshCachedLoaded = true;
            }

            createdEntities.push_back((entt::entity)entity);
        }

        return createdEntities;
    }

    void LevelViewportClient::SetFoliageMode(bool enabled) {
        m_foliageSettings.Enabled = enabled;
        if (!enabled) {
            m_isPaintingFoliage = false;
        }
        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    bool LevelViewportClient::GetFoliageBrushInfo(glm::vec3& outCenter, glm::vec3& outNormal, float& outRadius) const {
        if (!m_foliageSettings.Enabled || !m_foliageBrushValid) return false;
        outCenter = m_foliageBrushCenter;
        outNormal = m_foliageBrushNormal;
        outRadius = m_foliageSettings.BrushRadius;
        return true;
    }

    void LevelViewportClient::PaintFoliageAt(const glm::vec2& mousePos) {
        auto scene = Engivix::Application::Get().GetActiveScene();
        if (!scene || m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return;

        float relX = mousePos.x - m_ViewportRect.x;
        float relY = mousePos.y - m_ViewportRect.y;
        float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
        float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;

        glm::mat4 invVP = glm::inverse(GetViewProjection());
        glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f); rayStart /= rayStart.w;
        glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f); rayEnd /= rayEnd.w;
        glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));

        auto hit = RaycastScene(glm::vec3(rayStart), rayDir);
        if (!hit.Hit) return;

        auto spawned = ScatterFoliage(scene, hit.Point, hit.Normal, m_foliageSettings);
        for (auto ent : spawned) {
            m_activeFoliageStrokeCommands.push_back(std::make_shared<EntityCreateCommand>(scene, ent));
        }

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void LevelViewportClient::FocusEntities(std::shared_ptr<Engivix::Scene> scene, std::shared_ptr<Engivix::SelectionState> selection, EditorCamera& camera) {
        if (!scene) return;

        std::vector<entt::entity> selected;
        if (selection) {
            if (!selection->SelectedEntities.empty()) {
                selected = selection->SelectedEntities;
            } else if (selection->GetPrimary() != entt::null) {
                selected.push_back(selection->GetPrimary());
            }
        }

        if (selected.empty()) {
            auto& reg = scene->GetRegistry();
            auto view = reg.view<TransformComponent>();
            for (auto ent : view) {
                if (reg.valid(ent)) {
                    selected.push_back(ent);
                }
            }
        }

        if (selected.empty()) return;

        glm::vec3 unionMin(std::numeric_limits<float>::max());
        glm::vec3 unionMax(-std::numeric_limits<float>::max());
        bool validBounds = false;

        for (auto ent : selected) {
            if (!scene->GetRegistry().valid(ent)) continue;
            if (!scene->GetRegistry().all_of<TransformComponent>(ent)) continue;

            glm::vec3 wMin, wMax;
            CalculateEntityWorldAABB(scene, ent, wMin, wMax);
            unionMin = glm::min(unionMin, wMin);
            unionMax = glm::max(unionMax, wMax);
            validBounds = true;
        }

        if (!validBounds) return;

        glm::vec3 center = (unionMin + unionMax) * 0.5f;
        float radius = glm::distance(unionMin, unionMax) * 0.5f;
        if (radius < 0.05f) radius = 0.5f;

        float targetDist = radius * 2.5f;
        targetDist = std::clamp(targetDist, 0.5f, 5000.0f);

        camera.Focus(center, targetDist);
    }

    void LevelViewportClient::FocusSelected(std::shared_ptr<Engivix::Scene> sceneOverride) {
        auto scene = sceneOverride ? sceneOverride : Engivix::Application::Get().GetActiveScene();
        if (!scene || !m_selectionState) return;

        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& camera = app.GetEditorUI().GetState().Camera;

        FocusEntities(scene, m_selectionState, camera);

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void LevelViewportClient::RotateSunStart() {
        auto scene = Engivix::Application::Get().GetActiveScene();
        if (!scene) return;

        entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
        if (sun == entt::null) {
            EnvironmentAtmosphereManager::CreateEnvironment(scene, EnvironmentPreset::ExteriorDaylight);
            sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
        }

        if (sun == entt::null || !scene->GetRegistry().valid(sun)) return;

        auto& reg = scene->GetRegistry();
        if (!reg.all_of<TransformComponent>(sun) || !reg.all_of<DirectionalLightComponent>(sun)) return;

        m_activeSunEntity = sun;
        m_initialSunTransform = reg.get<TransformComponent>(sun);
        m_initialSunLight = reg.get<DirectionalLightComponent>(sun);

        entt::entity sky = EnvironmentAtmosphereManager::FindSkySphere(scene);
        if (sky != entt::null && reg.valid(sky) && reg.all_of<SkySphereComponent>(sky)) {
            m_hadSky = true;
            m_initialSky = reg.get<SkySphereComponent>(sky);
        } else {
            m_hadSky = false;
        }

        m_isRotatingSun = true;
        m_lastMousePos = Engivix::Input::GetMousePosition();
        ENG_CORE_INFO("Started dynamic Sun / Time of Day rotation (Ctrl+L)");
    }

    void LevelViewportClient::RotateSunUpdate(const glm::vec2& mouseDelta) {
        if (!m_isRotatingSun || m_activeSunEntity == entt::null) return;

        auto scene = Engivix::Application::Get().GetActiveScene();
        if (!scene || !scene->GetRegistry().valid(m_activeSunEntity)) return;

        auto& reg = scene->GetRegistry();
        if (!reg.all_of<TransformComponent>(m_activeSunEntity)) return;

        auto& tr = reg.get<TransformComponent>(m_activeSunEntity);

        float pitch = glm::degrees(tr.Rotation.x);
        float yaw = glm::degrees(tr.Rotation.y);

        bool fineSpeed = Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftShift);
        float sens = fineSpeed ? 0.12f : 0.35f;

        yaw += mouseDelta.x * sens;
        pitch -= mouseDelta.y * sens;
        pitch = std::clamp(pitch, -88.0f, 88.0f);

        tr.SetRotation(glm::vec3(glm::radians(pitch), glm::radians(yaw), 0.0f));

        EnvironmentAtmosphereManager::UpdateDynamicTimeOfDay(scene, m_activeSunEntity);

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void LevelViewportClient::RotateSunEnd() {
        if (!m_isRotatingSun) return;
        m_isRotatingSun = false;

        auto scene = Engivix::Application::Get().GetActiveScene();
        if (!scene || m_activeSunEntity == entt::null || !scene->GetRegistry().valid(m_activeSunEntity)) return;

        auto& reg = scene->GetRegistry();
        if (!reg.all_of<TransformComponent>(m_activeSunEntity) || !reg.all_of<DirectionalLightComponent>(m_activeSunEntity)) return;

        auto finalSunTr = reg.get<TransformComponent>(m_activeSunEntity);
        auto finalSunLight = reg.get<DirectionalLightComponent>(m_activeSunEntity);

        reg.replace<TransformComponent>(m_activeSunEntity, m_initialSunTransform);
        reg.replace<DirectionalLightComponent>(m_activeSunEntity, m_initialSunLight);

        std::vector<std::shared_ptr<ICommand>> commands;
        commands.push_back(std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, m_activeSunEntity, finalSunTr));
        commands.push_back(std::make_shared<ComponentReplaceCommand<DirectionalLightComponent>>(scene, m_activeSunEntity, finalSunLight));

        entt::entity sky = EnvironmentAtmosphereManager::FindSkySphere(scene);
        if (m_hadSky && sky != entt::null && reg.valid(sky) && reg.all_of<SkySphereComponent>(sky)) {
            auto finalSky = reg.get<SkySphereComponent>(sky);
            reg.replace<SkySphereComponent>(sky, m_initialSky);
            commands.push_back(std::make_shared<ComponentReplaceCommand<SkySphereComponent>>(scene, sky, finalSky));
        }

        if (!commands.empty()) {
            CommandHistory::ExecuteCommand(std::make_shared<CompositeCommand>(commands, "Rotate Sun / Time of Day"));
        }

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
        ENG_CORE_INFO("Finished dynamic Sun / Time of Day rotation (Ctrl+L)");
    }
    void LevelViewportClient::handleAssetDrop(const glm::vec2& mousePos, const std::string& assetPath, std::shared_ptr<Engivix::Scene> sceneOverride) {
        auto scene = sceneOverride;
        if (!scene && Engivix::Application::HasInstance()) {
            scene = Engivix::Application::Get().GetActiveScene();
        }
        if (!scene) {
            Engivix::UI::UILogger::warn("Cannot spawn asset: No active scene. Create or open a level first.");
            return;
        }

        bool is3D = Engivix::Application::HasInstance() ? (Engivix::Application::Get().GetEngineMode() == Engivix::EngineMode::Mode3D) : true;
        glm::vec3 spawnPos{ 0.0f };
        glm::vec3 surfaceNormal{ 0.0f, 1.0f, 0.0f };
        entt::entity hitRaycastEntity = entt::null;

        if (is3D) {
            if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return;
            float relX = mousePos.x - m_ViewportRect.x;
            float relY = mousePos.y - m_ViewportRect.y;
            float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
            float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;

            glm::mat4 invVP = glm::inverse(GetViewProjection());
            glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f); rayStart /= rayStart.w;
            glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f); rayEnd /= rayEnd.w;
            glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));

            auto hit = RaycastScene(glm::vec3(rayStart), rayDir, entt::null, scene);
            if (hit.Hit) {
                spawnPos = hit.Point;
                surfaceNormal = hit.Normal;
                hitRaycastEntity = hit.Entity;
            } else {
                if (std::abs(rayDir.y) > 0.001f) {
                    float t = -rayStart.y / rayDir.y;
                    spawnPos = glm::vec3(rayStart) + rayDir * t;
                } else {
                    spawnPos = glm::vec3(rayStart) + rayDir * 10.0f;
                }
                surfaceNormal = glm::vec3(0.0f, 1.0f, 0.0f);
            }
        } else {
            glm::vec2 worldPos = screenToWorld(mousePos, scene);
            spawnPos = glm::vec3(worldPos, 0.0f);
            surfaceNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        }
        
        std::string ext = std::filesystem::path(assetPath).extension().string();
        for (auto& c : ext) if (c >= 'A' && c <= 'Z') c += 32;

        if (ext == ".obj" || ext == ".gltf" || ext == ".glb" || ext == ".fbx" || ext == ".dae" || ext == ".stl" || ext == ".exmesh") {
            std::string entityName = std::filesystem::path(assetPath).stem().string();
            auto entity = scene->CreateEntity(entityName);
            auto& transform = entity.GetComponent<Engivix::TransformComponent>();

            bool isSkeletal = false;
            uint32_t boneCount = 0, animCount = 0;
            Mesh::InspectAssetInfo(assetPath, isSkeletal, boneCount, animCount);
            AssetHandle meshAssetHandle = AssetManager::ImportAsset(assetPath);
            if (isSkeletal) {
                auto& smc = entity.AddComponent<Engivix::SkeletalMeshComponent>();
                smc.MeshData = meshAssetHandle;
                smc.MeshPath = assetPath;
            } else {
                auto& mrc = entity.AddComponent<Engivix::MeshRendererComponent>();
                mrc.MeshData = meshAssetHandle;
            }

            // Execute smart asset automations (collision generation, PBR material assignment, LODs, skeletal animator)
            SmartAssetPipeline::ProcessMeshAutomations(Entity{(entt::entity)entity, scene.get()}, assetPath);

            glm::quat alignQuat = ComputeSurfaceAlignment(surfaceNormal);
            float bottomOffset = isSkeletal ? 0.0f : 0.5f;
            auto mesh = AssetManager::GetMesh(meshAssetHandle);
            if (mesh) {
                bottomOffset = std::max(0.0f, -mesh->GetBounds().Min.y);
            }
            if (is3D) {
                transform.Translation = spawnPos + surfaceNormal * bottomOffset;
                transform.SetRotation(alignQuat);
            } else {
                transform.Translation = spawnPos;
            }
            
            if (m_selectionState) m_selectionState->SetSelection((entt::entity)entity);
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, entity.GetHandle()));
            Engivix::UI::UILogger::info("Spawned {} '{}' at ({:.2f}, {:.2f}, {:.2f})", isSkeletal ? "SkeletalCharacter" : "StaticMeshActor", entityName, transform.Translation.x, transform.Translation.y, transform.Translation.z);
            if (auto widget = m_ViewportWidget.lock()) {
                widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        } else if (ext == ".exmat") {
            entt::entity targetEntity = getEntityAt(mousePos, scene);
            if (targetEntity == entt::null && hitRaycastEntity != entt::null) {
                targetEntity = hitRaycastEntity;
            }

            if (targetEntity != entt::null) {
                entt::entity meshEntity = targetEntity;
                if (!scene->GetRegistry().all_of<Engivix::MeshRendererComponent>(meshEntity)) {
                    if (scene->GetRegistry().all_of<RelationshipComponent>(meshEntity)) {
                        entt::entity child = scene->GetRegistry().get<RelationshipComponent>(meshEntity).FirstChild;
                        while (child != entt::null) {
                            if (scene->GetRegistry().all_of<Engivix::MeshRendererComponent>(child)) {
                                meshEntity = child;
                                break;
                            }
                            child = scene->GetRegistry().get<RelationshipComponent>(child).NextSibling;
                        }
                    }
                }

                if (scene->GetRegistry().all_of<Engivix::MeshRendererComponent>(meshEntity)) {
                    auto mrc = scene->GetRegistry().get<Engivix::MeshRendererComponent>(meshEntity);
                    AssetHandle newMat = AssetManager::ImportAsset(assetPath);
                    mrc.SetMaterial(0, newMat);
                    mrc.Material = newMat;
                    mrc.MaterialCached = nullptr;
                    mrc.CachedMaterialHandle = 0;
                    mrc.MaterialCachedLoaded = false;
                    mrc.SubmeshMaterialsCached.clear();
                    
                    Engivix::CommandHistory::ExecuteCommand(
                        std::make_shared<Engivix::ComponentReplaceCommand<Engivix::MeshRendererComponent>>(
                            scene, meshEntity, mrc
                        )
                    );
                    if (m_selectionState) m_selectionState->SetSelection(meshEntity);
                    std::string tagName = scene->GetRegistry().all_of<TagComponent>(meshEntity) ? scene->GetRegistry().get<TagComponent>(meshEntity).Tag : "Entity";
                    Engivix::UI::UILogger::info("Applied material '{}' to '{}'", assetPath, tagName);
                    if (auto widget = m_ViewportWidget.lock()) {
                        widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                } else {
                    Engivix::UI::UILogger::warn("Target entity does not have a MeshRendererComponent to receive material.");
                }
            } else {
                Engivix::UI::UILogger::warn("No mesh found under cursor to drop material onto.");
            }
        } else if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".tga") {
            Engivix::UI::UILogger::warn("Cannot drop raw textures on meshes. Create a Material (.exmat) first.");
        } else if (ext == ".exbp") {
            std::string entityName = std::filesystem::path(assetPath).stem().string();
            auto entity = scene->CreateEntity(entityName);
            auto& transform = entity.GetComponent<Engivix::TransformComponent>();

            glm::quat alignQuat = ComputeSurfaceAlignment(surfaceNormal);
            if (is3D) {
                transform.Translation = spawnPos + surfaceNormal * 0.5f;
                transform.SetRotation(alignQuat);
            } else {
                transform.Translation = spawnPos;
            }
            
            auto& bc = entity.AddComponent<Engivix::BlueprintComponent>();
            bc.BlueprintAsset = AssetManager::ImportAsset(assetPath);
            bc.BlueprintName = std::filesystem::path(assetPath).stem().string();
            bc.IsInstanced = false;
            
            AssetManager::GetAsset<AssetType::Blueprint>(bc.BlueprintAsset);
            scene->RebuildBlueprintInstances(entity);

            if (m_selectionState) m_selectionState->SetSelection((entt::entity)entity);
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, entity.GetHandle()));
            Engivix::UI::UILogger::info("Spawned blueprint: {}", assetPath);
        } else if (ext == ".exprefab") {
            Entity root = PrefabManager::InstantiatePrefab(scene.get(), assetPath, spawnPos, glm::vec3(0.0f), glm::vec3(1.0f));
            if (root) {
                if (m_selectionState) m_selectionState->SetSelection((entt::entity)root);
                CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, root.GetHandle()));
                Engivix::UI::UILogger::info("Instantiated prefab '{}' at ({:.2f}, {:.2f}, {:.2f})",
                    std::filesystem::path(assetPath).filename().string(), spawnPos.x, spawnPos.y, spawnPos.z);
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            } else {
                Engivix::UI::UILogger::warn("Failed to instantiate prefab: {}", assetPath);
            }
        }
    }

    void LevelViewportClient::handlePrimitiveDrop(const glm::vec2& mousePos, const std::string& shapeType) {
        auto scene = Engivix::Application::Get().GetActiveScene();
        if (!scene) {
            Engivix::UI::UILogger::warn("Cannot spawn primitive: No active scene. Create or open a level first.");
            return;
        }

        bool is3D = Engivix::Application::Get().GetEngineMode() == Engivix::EngineMode::Mode3D;
        glm::vec3 spawnPos{ 0.0f };
        glm::vec3 surfaceNormal{ 0.0f, 1.0f, 0.0f };

        if (is3D) {
            if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return;
            float relX = mousePos.x - m_ViewportRect.x;
            float relY = mousePos.y - m_ViewportRect.y;
            float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
            float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;

            glm::mat4 invVP = glm::inverse(GetViewProjection());
            glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f); rayStart /= rayStart.w;
            glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f); rayEnd /= rayEnd.w;
            glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));

            auto hit = RaycastScene(glm::vec3(rayStart), rayDir, entt::null, scene);
            if (hit.Hit) {
                spawnPos = hit.Point;
                surfaceNormal = hit.Normal;
            } else {
                if (std::abs(rayDir.y) > 0.001f) {
                    float t = -rayStart.y / rayDir.y;
                    spawnPos = glm::vec3(rayStart) + rayDir * t;
                } else {
                    spawnPos = glm::vec3(rayStart) + rayDir * 10.0f;
                }
                surfaceNormal = glm::vec3(0.0f, 1.0f, 0.0f);
            }
        } else {
            glm::vec2 worldPos = screenToWorld(mousePos, scene);
            spawnPos = glm::vec3(worldPos, 0.0f);
            surfaceNormal = glm::vec3(0.0f, 1.0f, 0.0f);
        }

        ActorSpawnOptions spawnOpts;
        spawnOpts.AlignToSurface = is3D;
        spawnOpts.SurfaceNormal = surfaceNormal;
        spawnOpts.ApplyDropOffsets = is3D;
        entt::entity spawned = ActorSpawner::SpawnAt(scene, shapeType, spawnPos, spawnOpts);
        if (spawned != entt::null) {
            if (m_selectionState) {
                m_selectionState->SetSelection(spawned);
            }
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, spawned));
            Engivix::UI::UILogger::info("Dropped '{}' at ({}, {}, {})", shapeType, spawnPos.x, spawnPos.y, spawnPos.z);
        }
    }

    Engivix::UI::FReply LevelViewportClient::OnKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) {
        if (m_PilotedEntity != entt::null && (keyEvent.key == Engivix::UI::EKeys::Escape || Engivix::Input::IsKeyPressed(Engivix::KeyCode::Escape))) {
            StopPiloting();
            return Engivix::UI::FReply::Handled();
        }

        if (m_isDraggingGizmo && (keyEvent.key == Engivix::UI::EKeys::Escape || Engivix::Input::IsKeyPressed(Engivix::KeyCode::Escape))) {
            auto scene = Engivix::Application::Get().GetActiveScene();
            if (scene) {
                if (m_isAltDuplicating && !m_clonedEntities.empty()) {
                    for (auto ent : m_clonedEntities) {
                        if (scene->GetRegistry().valid(ent)) {
                            scene->DestroyEntity({ ent, scene.get() });
                        }
                    }
                    if (m_selectionState) {
                        m_selectionState->SetSelection(m_preDuplicateSelection);
                    }
                } else {
                    for (const auto& [ent, initTransform] : m_InitialEntityTransforms) {
                        if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                            scene->GetRegistry().replace<Engivix::TransformComponent>(ent, initTransform);
                        }
                    }
                }
            }
            m_isDraggingGizmo = false;
            m_isAltDuplicating = false;
            m_clonedEntities.clear();
            m_preDuplicateSelection.clear();
            m_InitialEntityTransforms.clear();
            if (auto widget = m_ViewportWidget.lock()) {
                widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            return Engivix::UI::FReply::Handled();
        }

        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& uiState = app.GetEditorUI().GetState();

        bool rmbDown = Engivix::Input::IsMouseButtonPressed(Engivix::KeyCode::RightMouseButton);
        if (!rmbDown && !keyEvent.hasShift() && !keyEvent.hasAlt()) {
            if (keyEvent.key == Engivix::UI::EKeys::W) {
                uiState.ActiveGizmoMode = Engivix::UI::GizmoMode::Translate;
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                return Engivix::UI::FReply::Handled();
            } else if (keyEvent.key == Engivix::UI::EKeys::E) {
                uiState.ActiveGizmoMode = Engivix::UI::GizmoMode::Rotate;
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                return Engivix::UI::FReply::Handled();
            } else if (keyEvent.key == Engivix::UI::EKeys::R) {
                uiState.ActiveGizmoMode = Engivix::UI::GizmoMode::Scale;
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                return Engivix::UI::FReply::Handled();
            }
        }
        if (keyEvent.key == Engivix::UI::EKeys::V && !keyEvent.hasCtrl()) {
            m_gridSnappingEnabled = !m_gridSnappingEnabled;
            Engivix::UI::UILogger::info("Grid snapping: {}", m_gridSnappingEnabled ? "ON" : "OFF");
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::End) {
            if (keyEvent.hasShift()) {
                SnapSelectedToSurface();
            } else {
                SnapSelectedToFloor();
            }
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::P && !keyEvent.hasCtrl()) {
            PhysicsDropSelected();
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::F && !keyEvent.hasCtrl()) {
            FocusSelected();
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::N && !keyEvent.hasCtrl()) {
            NavMeshManager::Get().ToggleVisualization();
            if (auto widget = m_ViewportWidget.lock()) {
                widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::L && keyEvent.hasCtrl()) {
            RotateSunStart();
            return Engivix::UI::FReply::Handled();
        }
        return Engivix::UI::FReply::Unhandled();
    }

    Engivix::UI::FReply LevelViewportClient::OnMouseWheel(float delta) {
        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& camera = app.GetEditorUI().GetState().Camera;
        camera.MouseZoom(delta);
        return Engivix::UI::FReply::Handled();
    }

    Engivix::UI::FReply LevelViewportClient::OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (myGeometry.size().x > 1.0f && myGeometry.size().y > 1.0f) {
            SetViewportRect({std::round(myGeometry.absolutePosition().x), std::round(myGeometry.absolutePosition().y), std::round(myGeometry.size().x), std::round(myGeometry.size().y)});
        }
        auto& app = static_cast<EditorApp&>(Application::Get());
        if (auto widget = m_ViewportWidget.lock()) {
            if (m_Type == ViewportType::Perspective) {
                app.GetEditorUI().GetState().Viewport = widget;
            }
        }

        if (Engivix::Application::Get().GetSceneState() != Engivix::SceneState::Edit) {
            if (Engivix::Application::Get().GetSceneState() == Engivix::SceneState::Play) {
                return Engivix::UI::FReply::Handled().setFocus();
            }
            return Engivix::UI::FReply::Unhandled();
        }

        if (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton) {
            if (m_isDraggingGizmo) {
                auto scene = Engivix::Application::Get().GetActiveScene();
                if (scene) {
                    if (m_isAltDuplicating && !m_clonedEntities.empty()) {
                        for (auto ent : m_clonedEntities) {
                            if (scene->GetRegistry().valid(ent)) {
                                scene->DestroyEntity({ ent, scene.get() });
                            }
                        }
                        if (m_selectionState) {
                            m_selectionState->SetSelection(m_preDuplicateSelection);
                        }
                    } else {
                        for (const auto& [ent, initTransform] : m_InitialEntityTransforms) {
                            if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                                scene->GetRegistry().replace<Engivix::TransformComponent>(ent, initTransform);
                            }
                        }
                    }
                }
                m_isDraggingGizmo = false;
                m_isAltDuplicating = false;
                m_clonedEntities.clear();
                m_preDuplicateSelection.clear();
                m_InitialEntityTransforms.clear();
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                return Engivix::UI::FReply::Handled().release().setFocus();
            }
            m_RMBDownPos = mouseEvent.position;
            m_RMBMoved = false;
            return Engivix::UI::FReply::Handled().setFocus();
        }

        if (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton) {
            if (m_foliageSettings.Enabled) {
                m_isPaintingFoliage = true;
                m_activeFoliageStrokeCommands.clear();
                m_lastFoliagePaintPos = mouseEvent.position;
                PaintFoliageAt(mouseEvent.position);
                return Engivix::UI::FReply::Handled().setFocus();
            }

            if (!mouseEvent.hasCtrl() && !mouseEvent.hasShift()) {
                if (m_selectionState && m_selectionState->GetPrimary() != entt::null) {
                    auto scene = Engivix::Application::Get().GetActiveScene();
                    const entt::entity prim = m_selectionState->GetPrimary();
                    // Interactive 3D RoadSplineComponent control-point picking & drag
                    if (scene && scene->GetRegistry().valid(prim) &&
                        scene->GetRegistry().all_of<Engivix::TransformComponent, Engivix::RoadSplineComponent>(prim) &&
                        m_ViewportRect.z > 1.0f && m_ViewportRect.w > 1.0f) {
                        const auto& rs = scene->GetRegistry().get<Engivix::RoadSplineComponent>(prim);
                        const glm::mat4 worldMat = scene->GetWorldTransform(prim);
                        const glm::mat4 vp = GetViewProjection();
                        int bestPt = -1;
                        float bestDistPx = 18.0f;
                        for (size_t i = 0; i < rs.ControlPoints.size(); ++i) {
                            const glm::vec3 wp = glm::vec3(worldMat * glm::vec4(rs.ControlPoints[i], 1.0f)) + glm::vec3(0.0f, 0.35f, 0.0f);
                            const glm::vec4 clip = vp * glm::vec4(wp, 1.0f);
                            if (clip.w <= 0.001f) continue;
                            const glm::vec3 ndc = glm::vec3(clip) / clip.w;
                            if (ndc.z < -1.0f || ndc.z > 1.0f) continue;
                            const float sx = m_ViewportRect.x + (ndc.x * 0.5f + 0.5f) * m_ViewportRect.z;
                            const float sy = m_ViewportRect.y + (0.5f - ndc.y * 0.5f) * m_ViewportRect.w;
                            const float d = glm::distance(mouseEvent.position, glm::vec2(sx, sy));
                            if (d < bestDistPx) {
                                bestDistPx = d;
                                bestPt = static_cast<int>(i);
                            }
                        }
                        if (bestPt >= 0) {
                            m_isDraggingSplinePoint = true;
                            m_draggedSplineEntity = prim;
                            m_draggedSplinePointIndex = bestPt;
                            m_initialSplineComponent = rs;
                            m_lastMousePos = mouseEvent.position;
                            const glm::vec3 wp = glm::vec3(worldMat * glm::vec4(rs.ControlPoints[bestPt], 1.0f));
                            m_splineDragPlaneY = wp.y;
                            RoadSplineCustomization::s_SelectedSplineEntity = prim;
                            RoadSplineCustomization::s_SelectedPointIndex = bestPt;
                            DetailsPanel::Refresh(&app.GetEditorUI());
                            return Engivix::UI::FReply::Handled().capture().setFocus();
                        }
                    }

                    if (scene && scene->GetRegistry().valid(m_selectionState->GetPrimary())) {
                        if (hitTestGizmo(mouseEvent.position)) {
                            bool isAlt = mouseEvent.hasAlt() || Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftAlt) || Engivix::Input::IsKeyPressed(Engivix::KeyCode::RightAlt);
                            bool isTranslateGizmo = (m_activeGizmo == Engivix::UI::GizmoType::TranslateX ||
                                                     m_activeGizmo == Engivix::UI::GizmoType::TranslateY ||
                                                     m_activeGizmo == Engivix::UI::GizmoType::TranslateZ ||
                                                     m_activeGizmo == Engivix::UI::GizmoType::TranslateXY ||
                                                     m_activeGizmo == Engivix::UI::GizmoType::TranslateYZ ||
                                                     m_activeGizmo == Engivix::UI::GizmoType::TranslateXZ);

                            if (isAlt && isTranslateGizmo) {
                                m_isAltDuplicating = true;
                                m_preDuplicateSelection = m_selectionState->SelectedEntities;
                                m_clonedEntities.clear();
                                for (auto ent : m_preDuplicateSelection) {
                                    if (scene->GetRegistry().valid(ent)) {
                                        Entity src = { ent, scene.get() };
                                        Entity clone = scene->DuplicateEntity(src);
                                        m_clonedEntities.push_back(clone.GetHandle());
                                    }
                                }
                                if (!m_clonedEntities.empty()) {
                                    m_selectionState->SetSelection(m_clonedEntities);
                                }
                            } else {
                                m_isAltDuplicating = false;
                                m_preDuplicateSelection.clear();
                                m_clonedEntities.clear();
                            }

                            m_isDraggingGizmo = true;
                            m_lastMousePos = mouseEvent.position;
                            m_InitialTransform = GetSelectionGizmoTransform(scene);
                            m_UnsnappedTransform = m_InitialTransform;

                            m_InitialEntityTransforms.clear();
                            for (auto ent : m_selectionState->SelectedEntities) {
                                if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                                    m_InitialEntityTransforms[ent] = scene->GetRegistry().get<Engivix::TransformComponent>(ent);
                                }
                            }
                            return Engivix::UI::FReply::Handled().capture().setFocus();
                        }
                    }
                }
            }
            handleMousePicking(mouseEvent.position, mouseEvent);
            return Engivix::UI::FReply::Handled().setFocus();
        }

        if (mouseEvent.button == Engivix::UI::EKeys::MiddleMouseButton) {
            return Engivix::UI::FReply::Handled().setFocus();
        }
        return Engivix::UI::FReply::Unhandled();
    }

    Engivix::UI::FReply LevelViewportClient::OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton) {
            if (m_isRotatingSun) {
                RotateSunEnd();
                return Engivix::UI::FReply::Handled();
            }

            if (m_isDraggingSplinePoint) {
                auto scene = Engivix::Application::Get().GetActiveScene();
                if (scene && scene->GetRegistry().valid(m_draggedSplineEntity) &&
                    scene->GetRegistry().all_of<Engivix::RoadSplineComponent>(m_draggedSplineEntity)) {
                    auto finalSpline = scene->GetRegistry().get<Engivix::RoadSplineComponent>(m_draggedSplineEntity);
                    scene->GetRegistry().replace<Engivix::RoadSplineComponent>(m_draggedSplineEntity, m_initialSplineComponent);
                    Engivix::CommandHistory::ExecuteCommand(
                        std::make_shared<Engivix::ComponentReplaceCommand<Engivix::RoadSplineComponent>>(scene, m_draggedSplineEntity, finalSpline)
                    );
                }
                m_isDraggingSplinePoint = false;
                m_draggedSplineEntity = entt::null;
                m_draggedSplinePointIndex = -1;
                auto& app = static_cast<EditorApp&>(Application::Get());
                DetailsPanel::Refresh(&app.GetEditorUI());
                return Engivix::UI::FReply::Handled().release();
            }

            if (m_isPaintingFoliage) {
                m_isPaintingFoliage = false;
                if (!m_activeFoliageStrokeCommands.empty()) {
                    auto compCmd = std::make_shared<CompositeCommand>(m_activeFoliageStrokeCommands, "Paint Foliage (" + std::to_string(m_activeFoliageStrokeCommands.size()) + ")");
                    CommandHistory::ExecuteCommand(compCmd);
                    m_activeFoliageStrokeCommands.clear();
                }
                return Engivix::UI::FReply::Handled();
            }

            if (m_isDraggingGizmo && m_selectionState && !m_InitialEntityTransforms.empty()) {
                auto scene = Engivix::Application::Get().GetActiveScene();
                if (scene) {
                    if (m_isAltDuplicating && !m_clonedEntities.empty()) {
                        auto altCmd = std::make_shared<Engivix::AltDuplicateDragCommand>(
                            scene, m_preDuplicateSelection, m_clonedEntities, m_selectionState
                        );
                        Engivix::CommandHistory::ExecuteCommand(altCmd);
                        m_isAltDuplicating = false;
                        m_preDuplicateSelection.clear();
                        m_clonedEntities.clear();
                    } else {
                        std::vector<std::shared_ptr<ICommand>> commands;
                        for (const auto& [ent, initTransform] : m_InitialEntityTransforms) {
                            if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                                auto finalTransform = scene->GetRegistry().get<Engivix::TransformComponent>(ent);
                                scene->GetRegistry().replace<Engivix::TransformComponent>(ent, initTransform);
                                commands.push_back(
                                    std::make_shared<Engivix::ComponentReplaceCommand<Engivix::TransformComponent>>(
                                        scene, ent, finalTransform
                                    )
                                );
                            }
                        }

                        if (commands.size() == 1) {
                            Engivix::CommandHistory::ExecuteCommand(commands.front());
                        } else if (commands.size() > 1) {
                            auto compCmd = std::make_shared<Engivix::CompositeCommand>(
                                commands, "Transform " + std::to_string(commands.size()) + " Entities"
                            );
                            Engivix::CommandHistory::ExecuteCommand(compCmd);
                        }
                    }

                    if (m_selectionState->onSelectionChanged) m_selectionState->onSelectionChanged();
                    NavMeshManager::Get().NotifySceneChanged(scene);
                }
                m_InitialEntityTransforms.clear();
            }
            bool wasDraggingGizmo = m_isDraggingGizmo;
            m_isDraggingGizmo = false;
            m_isAltDuplicating = false;
            if (!hitTestGizmo(mouseEvent.position)) {
                m_activeGizmo = Engivix::UI::GizmoType::None;
            }
            if (wasDraggingGizmo) {
                return Engivix::UI::FReply::Handled().release();
            }
        }

        if (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton) {
            auto& app = static_cast<EditorApp&>(Application::Get());
            if (!m_RMBMoved && !app.GetEditorUI().GetEditorCamera().IsRightMouseDragging()) {
                OpenViewportContextMenu(mouseEvent.position);
                return Engivix::UI::FReply::Handled();
            }
        }
        return Engivix::UI::FReply::Unhandled();
    }

    void LevelViewportClient::OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (glm::distance(mouseEvent.position, m_RMBDownPos) > 4.0f) {
            m_RMBMoved = true;
        }

        if (myGeometry.size().x > 1.0f && myGeometry.size().y > 1.0f) {
            SetViewportRect({std::round(myGeometry.absolutePosition().x), std::round(myGeometry.absolutePosition().y), std::round(myGeometry.size().x), std::round(myGeometry.size().y)});
        }
        auto& app = static_cast<EditorApp&>(Application::Get());
        bool containsMouse = myGeometry.contains(mouseEvent.position);
        app.GetEditorUI().SetViewportHovered(containsMouse);
        if (containsMouse) {
            if (auto widget = m_ViewportWidget.lock()) {
                if (m_Type == ViewportType::Perspective) {
                    app.GetEditorUI().GetState().Viewport = widget;
                }
            }
        }

        if (Engivix::Application::Get().GetSceneState() != Engivix::SceneState::Edit) return;

        if (m_isRotatingSun) {
            bool ctrlPressed = Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftControl) || Engivix::Input::IsKeyPressed(Engivix::KeyCode::RightControl);
            bool lPressed = Engivix::Input::IsKeyPressed(Engivix::KeyCode::L);
            if (!ctrlPressed || !lPressed) {
                RotateSunEnd();
            } else {
                glm::vec2 mouseDelta = mouseEvent.position - m_lastMousePos;
                m_lastMousePos = mouseEvent.position;
                RotateSunUpdate(mouseDelta);
                return;
            }
        }

        if (m_isDraggingSplinePoint && m_ViewportRect.z > 1.0f && m_ViewportRect.w > 1.0f) {
            auto scene = Engivix::Application::Get().GetActiveScene();
            if (scene && scene->GetRegistry().valid(m_draggedSplineEntity) &&
                scene->GetRegistry().all_of<Engivix::TransformComponent, Engivix::RoadSplineComponent>(m_draggedSplineEntity)) {
                auto& rs = scene->GetRegistry().get<Engivix::RoadSplineComponent>(m_draggedSplineEntity);
                if (m_draggedSplinePointIndex >= 0 && m_draggedSplinePointIndex < static_cast<int>(rs.ControlPoints.size())) {
                    const glm::mat4 worldMat = scene->GetWorldTransform(m_draggedSplineEntity);
                    const glm::mat4 invWorld = glm::inverse(worldMat);
                    if (Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftShift) || Engivix::Input::IsKeyPressed(Engivix::KeyCode::RightShift)) {
                        const float dy = -(mouseEvent.position.y - m_lastMousePos.y) * 0.08f;
                        rs.ControlPoints[m_draggedSplinePointIndex].y += dy;
                        m_splineDragPlaneY += dy;
                    } else {
                        const float relX = mouseEvent.position.x - m_ViewportRect.x;
                        const float relY = mouseEvent.position.y - m_ViewportRect.y;
                        const float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
                        const float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;
                        const glm::mat4 invVP = glm::inverse(GetViewProjection());
                        glm::vec4 r0 = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f); r0 /= r0.w;
                        glm::vec4 r1 = invVP * glm::vec4(ndcX, ndcY,  1.0f, 1.0f); r1 /= r1.w;
                        const glm::vec3 rayO(r0);
                        const glm::vec3 rayD = glm::normalize(glm::vec3(r1 - r0));
                        if (std::abs(rayD.y) > 1e-4f) {
                            const float t = (m_splineDragPlaneY - rayO.y) / rayD.y;
                            if (t > 0.0f && t < 5000.0f) {
                                const glm::vec3 hitWorld = rayO + rayD * t;
                                const glm::vec3 hitLocal = glm::vec3(invWorld * glm::vec4(hitWorld, 1.0f));
                                rs.ControlPoints[m_draggedSplinePointIndex].x = hitLocal.x;
                                rs.ControlPoints[m_draggedSplinePointIndex].z = hitLocal.z;
                            }
                        }
                    }
                    m_lastMousePos = mouseEvent.position;
                    if (auto widget = m_ViewportWidget.lock()) {
                        widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                }
            }
            return;
        }

        if (m_foliageSettings.Enabled && m_ViewportRect.z > 0.0f && m_ViewportRect.w > 0.0f) {
            float relX = mouseEvent.position.x - m_ViewportRect.x;
            float relY = mouseEvent.position.y - m_ViewportRect.y;
            float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
            float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;
            glm::mat4 invVP = glm::inverse(GetViewProjection());
            glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f); rayStart /= rayStart.w;
            glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f); rayEnd /= rayEnd.w;
            glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));
            auto hit = RaycastScene(glm::vec3(rayStart), rayDir);
            if (hit.Hit) {
                m_foliageBrushCenter = hit.Point;
                m_foliageBrushNormal = hit.Normal;
                m_foliageBrushValid = true;
            } else {
                m_foliageBrushValid = false;
            }

            if (m_isPaintingFoliage) {
                if (glm::distance(mouseEvent.position, m_lastFoliagePaintPos) >= 15.0f) {
                    PaintFoliageAt(mouseEvent.position);
                    m_lastFoliagePaintPos = mouseEvent.position;
                }
            }
            if (auto widget = m_ViewportWidget.lock()) {
                widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        }

        if (m_isDraggingGizmo && m_selectionState && m_selectionState->GetPrimary() != entt::null) {
            auto scene = Engivix::Application::Get().GetActiveScene();
            if (scene && scene->GetRegistry().valid(m_selectionState->GetPrimary())) {
                glm::vec2 mouseDelta = mouseEvent.position - m_lastMousePos;
                bool is3D = Engivix::Application::Get().GetEngineMode() == Engivix::EngineMode::Mode3D;

                auto snap = [this](float value) { 
                    if (m_gridSnappingEnabled) {
                        return std::round(value / m_gridSnapSize) * m_gridSnapSize;
                    }
                    return value; 
                };
                auto snapRotation = [this](float value) { 
                    if (m_gridSnappingEnabled) {
                        float step = 15.0f * (3.14159265f / 180.0f);
                        return std::round(value / step) * step;
                    }
                    return value; 
                };
                auto snapScale = [this](float value) { 
                    if (m_gridSnappingEnabled) {
                        return std::round(value / 0.25f) * 0.25f;
                    }
                    return value; 
                };

                if (is3D) {
                    bool fineSpeed = Engivix::Input::IsKeyPressed(Engivix::KeyCode::LeftShift);
                    glm::mat4 viewProj = GetViewProjection();
                    glm::mat4 viewMatrix = GetViewMatrix();

                    switch (m_activeGizmo) {
                        case Engivix::UI::GizmoType::TranslateX:
                        case Engivix::UI::GizmoType::TranslateY:
                        case Engivix::UI::GizmoType::TranslateZ:
                        case Engivix::UI::GizmoType::TranslateXY:
                        case Engivix::UI::GizmoType::TranslateYZ:
                        case Engivix::UI::GizmoType::TranslateXZ: {
                            glm::vec3 moveDelta = Engivix::UI::Gizmo::CalculateTranslationDelta(
                                mouseDelta, m_activeGizmo, m_UnsnappedTransform, viewProj, m_ViewportRect, m_isWorldSpace, fineSpeed, &mouseEvent.position
                            );
                            m_UnsnappedTransform.Translation += moveDelta;
                            glm::vec3 snappedPivotPos(
                                snap(m_UnsnappedTransform.Translation.x),
                                snap(m_UnsnappedTransform.Translation.y),
                                snap(m_UnsnappedTransform.Translation.z)
                            );
                            glm::vec3 totalMoveDelta = snappedPivotPos - m_InitialTransform.Translation;

                            for (const auto& [ent, initTc] : m_InitialEntityTransforms) {
                                if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                                    auto& tc = scene->GetRegistry().get<Engivix::TransformComponent>(ent);
                                    tc.Translation = initTc.Translation + totalMoveDelta;
                                }
                            }
                            break;
                        }
                        case Engivix::UI::GizmoType::RotateX:
                        case Engivix::UI::GizmoType::RotateY:
                        case Engivix::UI::GizmoType::RotateZ: {
                            float rotDelta = Engivix::UI::Gizmo::CalculateRotationDelta(
                                mouseDelta, mouseEvent.position, m_activeGizmo, m_UnsnappedTransform, viewMatrix, viewProj, m_ViewportRect, m_isWorldSpace, fineSpeed
                            );
                            glm::vec3 axis(0.0f);
                            float totalRotDelta = 0.0f;
                            if (m_activeGizmo == Engivix::UI::GizmoType::RotateX) {
                                m_UnsnappedTransform.Rotation.x += rotDelta;
                                axis = glm::vec3(1.0f, 0.0f, 0.0f);
                                totalRotDelta = snapRotation(m_UnsnappedTransform.Rotation.x) - m_InitialTransform.Rotation.x;
                            } else if (m_activeGizmo == Engivix::UI::GizmoType::RotateY) {
                                m_UnsnappedTransform.Rotation.y += rotDelta;
                                axis = glm::vec3(0.0f, 1.0f, 0.0f);
                                totalRotDelta = snapRotation(m_UnsnappedTransform.Rotation.y) - m_InitialTransform.Rotation.y;
                            } else if (m_activeGizmo == Engivix::UI::GizmoType::RotateZ) {
                                m_UnsnappedTransform.Rotation.z += rotDelta;
                                axis = glm::vec3(0.0f, 0.0f, 1.0f);
                                totalRotDelta = snapRotation(m_UnsnappedTransform.Rotation.z) - m_InitialTransform.Rotation.z;
                            }

                            if (!m_isWorldSpace) {
                                axis = glm::normalize(m_InitialTransform.GetOrientation() * axis);
                            }

                            glm::quat deltaQuat = glm::angleAxis(totalRotDelta, axis);
                            glm::vec3 pivot = m_InitialTransform.Translation;

                            for (const auto& [ent, initTc] : m_InitialEntityTransforms) {
                                if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                                    auto& tc = scene->GetRegistry().get<Engivix::TransformComponent>(ent);
                                    glm::vec3 relPos = initTc.Translation - pivot;
                                    tc.Translation = pivot + (deltaQuat * relPos);
                                    glm::quat newRot = deltaQuat * initTc.GetOrientation();
                                    tc.SetRotation(newRot);

                                    if (scene->GetRegistry().all_of<Engivix::DirectionalLightComponent>(ent)) {
                                        Engivix::EnvironmentAtmosphereManager::UpdateDynamicTimeOfDay(scene, ent);
                                    }
                                }
                            }
                            break;
                        }
                        case Engivix::UI::GizmoType::ScaleX:
                        case Engivix::UI::GizmoType::ScaleY:
                        case Engivix::UI::GizmoType::ScaleZ:
                        case Engivix::UI::GizmoType::ScaleGlobal: {
                            glm::vec3 scaleDelta = Engivix::UI::Gizmo::CalculateScaleDelta(
                                mouseDelta, m_activeGizmo, m_UnsnappedTransform, viewProj, m_ViewportRect, m_isWorldSpace, fineSpeed
                            );
                            m_UnsnappedTransform.Scale += scaleDelta;
                            glm::vec3 snappedPivotScale(
                                snapScale(m_UnsnappedTransform.Scale.x),
                                snapScale(m_UnsnappedTransform.Scale.y),
                                snapScale(m_UnsnappedTransform.Scale.z)
                            );
                            glm::vec3 safeInitScale = glm::max(glm::vec3(0.0001f), glm::abs(m_InitialTransform.Scale));
                            glm::vec3 scaleMultiplier = snappedPivotScale / safeInitScale;
                            glm::vec3 pivot = m_InitialTransform.Translation;

                            for (const auto& [ent, initTc] : m_InitialEntityTransforms) {
                                if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                                    auto& tc = scene->GetRegistry().get<Engivix::TransformComponent>(ent);
                                    glm::vec3 relPos = initTc.Translation - pivot;
                                    tc.Translation = pivot + (relPos * scaleMultiplier);
                                    tc.Scale = initTc.Scale * scaleMultiplier;
                                }
                            }
                            break;
                        }
                        default:
                            break;
                    }

                    // UE5-style Socket Gizmo: if a dragged entity has an active SocketAttachmentComponent,
                    // convert the new world transform back into bone-local Location/Rotation/Scale offsets
                    // so UpdateSocketAttachments() never snaps the weapon back to its old offset!
                    {
                        auto& reg = scene->GetRegistry();
                        auto stripPrefix = [](const std::string& s) -> std::string {
                            size_t cut = 0;
                            if (size_t c = s.rfind(':'); c != std::string::npos && c + 1 < s.size()) cut = std::max(cut, c + 1);
                            if (size_t p = s.rfind('|'); p != std::string::npos && p + 1 < s.size()) cut = std::max(cut, p + 1);
                            return (cut > 0) ? s.substr(cut) : s;
                        };
                        for (const auto& [ent, initTc] : m_InitialEntityTransforms) {
                            if (!reg.valid(ent) || !reg.all_of<Engivix::SocketAttachmentComponent, Engivix::TransformComponent>(ent)) continue;
                            auto& sa = reg.get<Engivix::SocketAttachmentComponent>(ent);
                            if (!sa.Enabled || sa.BoneName.empty()) continue;

                            entt::entity target = entt::null;
                            if (sa.TargetEntityUUID != 0) {
                                Entity found = scene->FindEntityByUUID(Engivix::UUID(sa.TargetEntityUUID));
                                if (found) target = static_cast<entt::entity>(found);
                            } else if (reg.all_of<Engivix::RelationshipComponent>(ent)) {
                                auto& rel = reg.get<Engivix::RelationshipComponent>(ent);
                                if (rel.Parent != entt::null && reg.valid(rel.Parent)) target = rel.Parent;
                            }
                            if (target == entt::null || target == ent || !reg.valid(target)) continue;
                            if (!reg.all_of<Engivix::AnimatorComponent, Engivix::TransformComponent>(target)) continue;

                            auto& targetAnim = reg.get<Engivix::AnimatorComponent>(target);
                            if (!targetAnim.RuntimeAnimator) continue;
                            glm::mat4 boneLocalMat(1.0f);
                            bool resolved = targetAnim.RuntimeAnimator->GetSocketTransform(sa.BoneName, boneLocalMat);
                            if (!resolved) {
                                const std::string targetNorm = stripPrefix(sa.BoneName);
                                std::vector<std::string> allBones;
                                targetAnim.RuntimeAnimator->GetAllBoneNames(allBones);
                                for (const auto& b : allBones) {
                                    if (stripPrefix(b) == targetNorm) {
                                        resolved = targetAnim.RuntimeAnimator->GetSocketTransform(b, boneLocalMat);
                                        break;
                                    }
                                }
                            }
                            if (!resolved) continue;

                            glm::mat4 socketWorld = scene->GetWorldTransform(target) * boneLocalMat;
                            if (!sa.InheritScale) {
                                for (int col = 0; col < 3; ++col) {
                                    glm::vec3 axis = glm::vec3(socketWorld[col]);
                                    float len = glm::length(axis);
                                    if (len > 1e-5f) socketWorld[col] = glm::vec4(axis / len, 0.0f);
                                }
                            }
                            const auto& tc = reg.get<Engivix::TransformComponent>(ent);
                            glm::mat4 localOffset = glm::inverse(socketWorld) * tc.GetTransform();
                            glm::vec3 c0 = glm::vec3(localOffset[0]);
                            glm::vec3 c1 = glm::vec3(localOffset[1]);
                            glm::vec3 c2 = glm::vec3(localOffset[2]);
                            glm::vec3 scale(glm::length(c0), glm::length(c1), glm::length(c2));
                            glm::mat3 rotMat(1.0f);
                            if (scale.x > 1e-5f) rotMat[0] = c0 / scale.x;
                            if (scale.y > 1e-5f) rotMat[1] = c1 / scale.y;
                            if (scale.z > 1e-5f) rotMat[2] = c2 / scale.z;

                            sa.LocationOffset = glm::vec3(localOffset[3]);
                            sa.RotationOffset = glm::degrees(glm::eulerAngles(glm::quat_cast(rotMat)));
                            sa.ScaleOffset = scale;
                        }
                    }
                } else {
                    glm::vec2 currentWorldPos = screenToWorld(mouseEvent.position, scene);
                    glm::vec2 lastWorldPos = screenToWorld(m_lastMousePos, scene);
                    glm::vec2 deltaWorld = currentWorldPos - lastWorldPos;

                    if (m_activeGizmo == Engivix::UI::GizmoType::TranslateX) {
                        m_UnsnappedTransform.Translation.x += deltaWorld.x;
                    } else if (m_activeGizmo == Engivix::UI::GizmoType::TranslateY) {
                        m_UnsnappedTransform.Translation.y += deltaWorld.y;
                    } else if (m_activeGizmo == Engivix::UI::GizmoType::TranslateXY) {
                        m_UnsnappedTransform.Translation.x += deltaWorld.x;
                        m_UnsnappedTransform.Translation.y += deltaWorld.y;
                    }

                    glm::vec3 snappedPivotPos(
                        snap(m_UnsnappedTransform.Translation.x),
                        snap(m_UnsnappedTransform.Translation.y),
                        m_UnsnappedTransform.Translation.z
                    );
                    glm::vec3 totalMoveDelta = snappedPivotPos - m_InitialTransform.Translation;

                    for (const auto& [ent, initTc] : m_InitialEntityTransforms) {
                        if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                            auto& tc = scene->GetRegistry().get<Engivix::TransformComponent>(ent);
                            tc.Translation = initTc.Translation + totalMoveDelta;
                        }
                    }
                }

                if (Engivix::Application::Get().GetSceneState() == Engivix::SceneState::Play) {
                    for (const auto& [ent, initTc] : m_InitialEntityTransforms) {
                        if (scene->GetRegistry().all_of<Engivix::IDComponent>(ent)) {
                            UUID u = scene->GetRegistry().get<Engivix::IDComponent>(ent).ID;
                            Engivix::Application::Get().GetSceneManager().MarkSimulationEntityModified(u);
                        }
                    }
                }

                m_lastMousePos = mouseEvent.position;
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        } else {
            hitTestGizmo(mouseEvent.position);
        }
    }

    glm::vec3 LevelViewportClient::ComputeSelectionCentroid(std::shared_ptr<Engivix::Scene> scene, const std::vector<entt::entity>& entities) {
        if (!scene || entities.empty()) {
            return glm::vec3(0.0f);
        }
        glm::vec3 centroid(0.0f);
        int count = 0;
        for (auto ent : entities) {
            if (scene->GetRegistry().valid(ent) && scene->GetRegistry().all_of<Engivix::TransformComponent>(ent)) {
                glm::mat4 wm = scene->GetWorldTransform(ent);
                centroid += glm::vec3(wm[3]);
                count++;
            }
        }
        return count > 0 ? (centroid / static_cast<float>(count)) : glm::vec3(0.0f);
    }

    glm::vec3 LevelViewportClient::GetSelectionCentroid(std::shared_ptr<Engivix::Scene> scene) const {
        if (!m_selectionState) return glm::vec3(0.0f);
        return ComputeSelectionCentroid(scene, m_selectionState->SelectedEntities);
    }

    Engivix::TransformComponent LevelViewportClient::GetSelectionGizmoTransform(std::shared_ptr<Engivix::Scene> scene) const {
        Engivix::TransformComponent transform;
        if (!scene || !m_selectionState || m_selectionState->GetPrimary() == entt::null ||
            !scene->GetRegistry().valid(m_selectionState->GetPrimary()) ||
            !scene->GetRegistry().all_of<Engivix::TransformComponent>(m_selectionState->GetPrimary())) {
            return transform;
        }
        transform = scene->GetRegistry().get<Engivix::TransformComponent>(m_selectionState->GetPrimary());
        if (m_selectionState->SelectedEntities.size() > 1) {
            transform.Translation = GetSelectionCentroid(scene);
            transform.Scale = glm::vec3(1.0f);
        } else {
            glm::mat4 worldMat = scene->GetWorldTransform(m_selectionState->GetPrimary());
            transform.Translation = glm::vec3(worldMat[3]);
        }
        return transform;
    }

    bool LevelViewportClient::hitTestGizmo(const glm::vec2& screenPos) {
        auto scene = Engivix::Application::HasInstance() ? Engivix::Application::Get().GetActiveScene() : nullptr;
        if (!scene || !m_selectionState || m_selectionState->GetPrimary() == entt::null) return false;

        auto transform = GetSelectionGizmoTransform(scene);
        bool is3D = Engivix::Application::HasInstance() ? (Engivix::Application::Get().GetEngineMode() == Engivix::EngineMode::Mode3D) : true;

        if (is3D) {
            if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return false;
            float relX = screenPos.x - m_ViewportRect.x;
            float relY = screenPos.y - m_ViewportRect.y;
            float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
            float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;

            glm::mat4 invVP = glm::inverse(GetViewProjection());
            glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
            rayStart /= rayStart.w;
            glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
            rayEnd /= rayEnd.w;
            glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));

            Engivix::UI::GizmoMode activeMode = Engivix::UI::GizmoMode::Translate;
            if (Engivix::Application::HasInstance()) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                activeMode = app.GetEditorUI().GetState().ActiveGizmoMode;
            }

            return Engivix::UI::Gizmo::HitTest(glm::vec3(rayStart), rayDir, transform, activeMode, m_activeGizmo, m_isWorldSpace);
        } else {
            glm::vec2 worldPos = screenToWorld(screenPos, scene);
            return Engivix::UI::Gizmo::HitTest2D(worldPos, transform, m_activeGizmo);
        }
    }

    glm::vec2 LevelViewportClient::screenToWorld(const glm::vec2& screenPos, std::shared_ptr<Engivix::Scene> scene) {
        if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return { 0.0f, 0.0f };
        float relX = screenPos.x - m_ViewportRect.x;
        float relY = screenPos.y - m_ViewportRect.y;

        float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
        float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;

        auto& app = static_cast<EditorApp&>(Application::Get());
        glm::mat4 invVP = glm::inverse(app.GetEditorUI().GetEditorCamera().GetViewProjection());
        glm::vec4 worldPos = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
        if (worldPos.w != 0.0f) worldPos /= worldPos.w;

        return { worldPos.x, worldPos.y };
    }

    void LevelViewportClient::handleMousePicking(const glm::vec2& screenPos, const Engivix::UI::FMouseEvent& mouseEvent) {
        entt::entity clickedEntity = getEntityAt(screenPos);
        if (m_selectionState) {
            if (mouseEvent.hasCtrl()) {
                m_selectionState->ToggleSelection(clickedEntity);
            } else if (mouseEvent.hasShift()) {
                m_selectionState->AddToSelection(clickedEntity);
            } else {
                m_selectionState->SetSelection(clickedEntity);
            }
        }
    }

    entt::entity LevelViewportClient::getEntityAt(const glm::vec2& screenPos, std::shared_ptr<Engivix::Scene> sceneOverride) {
        auto scene = sceneOverride;
        if (!scene && Engivix::Application::HasInstance()) {
            scene = Engivix::Application::Get().GetActiveScene();
        }
        if (!scene) return entt::null;

        auto isLockedRecursive = [&](entt::entity ent) -> bool {
            entt::entity curr = ent;
            auto& reg = scene->GetRegistry();
            while (curr != entt::null && reg.valid(curr)) {
                if (reg.all_of<Engivix::TagComponent>(curr)) {
                    if (reg.get<Engivix::TagComponent>(curr).IsLocked) return true;
                }
                if (reg.all_of<Engivix::RelationshipComponent>(curr)) {
                    curr = reg.get<Engivix::RelationshipComponent>(curr).Parent;
                } else {
                    break;
                }
            }
            return false;
        };

        bool is3D = Engivix::Application::HasInstance() ? (Engivix::Application::Get().GetEngineMode() == Engivix::EngineMode::Mode3D) : true;

        if (is3D) {
            if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return entt::null;
            float relX = screenPos.x - m_ViewportRect.x;
            float relY = screenPos.y - m_ViewportRect.y;
            float fbY = m_ViewportRect.w - relY;

            if (relX >= 0 && relX < m_ViewportRect.z && fbY >= 0 && fbY < m_ViewportRect.w) {
                auto widget = m_ViewportWidget.lock();
                if (widget) {
                    auto fb = widget->GetFramebuffer();
                    if (fb) {
                        int entityID = fb->ReadPixel(1, (int)relX, (int)fbY);
                        if (entityID != -1 && scene->GetRegistry().valid((entt::entity)entityID)) {
                            entt::entity candidate = (entt::entity)entityID;
                            if (!isLockedRecursive(candidate)) {
                                return candidate;
                            }
                        }
                    }
                }

                // Fallback for NVRHI / CPU raycast picking:
                glm::mat4 invVP = glm::inverse(GetViewProjection());
                float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
                float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;
                glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
                if (rayStart.w != 0.0f) rayStart /= rayStart.w;
                glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
                if (rayEnd.w != 0.0f) rayEnd /= rayEnd.w;
                glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));

                auto hit = RaycastSceneStatic(scene, glm::vec3(rayStart), rayDir);
                if (hit.Hit && hit.Entity != entt::null && !isLockedRecursive(hit.Entity)) {
                    return hit.Entity;
                }
            }
            return entt::null;
        }

        glm::vec2 worldPos = screenToWorld(screenPos, scene);

        auto& registry = scene->GetRegistry();
        entt::entity clickedEntity = entt::null;
        float maxZ = -1e9f;

        auto view = registry.view<Engivix::TransformComponent>();
        for (auto entityHandle : view) {
            if (isLockedRecursive(entityHandle)) continue;
            auto& transform = view.get<Engivix::TransformComponent>(entityHandle);

            bool isLight = registry.all_of<Engivix::DirectionalLightComponent>(entityHandle) || 
                           registry.all_of<Engivix::PointLightComponent>(entityHandle) ||
                           registry.all_of<Engivix::PlayerStartComponent>(entityHandle) ||
                           registry.all_of<Engivix::ParticleEmitterComponent>(entityHandle);

            float halfX = 0.0f;
            float halfY = 0.0f;

            if (isLight) {
                halfX = 0.25f;
                halfY = 0.25f;
            } else {
                halfX = std::abs(transform.Scale.x) * 0.5f;
                halfY = std::abs(transform.Scale.y) * 0.5f;
            }

            if (worldPos.x >= transform.Translation.x - halfX && worldPos.x <= transform.Translation.x + halfX &&
                worldPos.y >= transform.Translation.y - halfY && worldPos.y <= transform.Translation.y + halfY) 
            {
                if (transform.Translation.z >= maxZ) {
                    clickedEntity = entityHandle;
                    maxZ = transform.Translation.z;
                }
            }
        }
        return clickedEntity;
    }

    void LevelViewportClient::StartPiloting(entt::entity entity) {
        auto scene = Application::Get().GetActiveScene();
        if (!scene || !scene->GetRegistry().valid(entity) || !scene->GetRegistry().all_of<TransformComponent>(entity)) return;

        m_PilotedEntity = entity;
        auto& tc = scene->GetRegistry().get<TransformComponent>(entity);
        auto& app = static_cast<EditorApp&>(Application::Get());
        auto& camera = app.GetEditorUI().GetState().Camera;

        camera.SetPitch(tc.Rotation.x);
        camera.SetYaw(tc.Rotation.y);
        camera.SetFocalPoint(tc.Translation + camera.GetForwardDirection() * camera.GetDistance());

        std::string name = "Actor";
        if (scene->GetRegistry().all_of<TagComponent>(entity)) {
            name = scene->GetRegistry().get<TagComponent>(entity).Tag;
        }
        Engivix::UI::UILogger::info("Piloting: {} (Press ESC to Eject)", name);
    }

    void LevelViewportClient::StopPiloting() {
        if (m_PilotedEntity != entt::null) {
            m_PilotedEntity = entt::null;
            Engivix::UI::UILogger::info("Ejected from Pilot Mode");
        }
    }

    entt::entity LevelViewportClient::SpawnActorHelper(const std::string& actorId, const glm::vec3& spawnPos) {
        auto scene = Application::Get().GetActiveScene();
        if (!scene) return entt::null;

        entt::entity spawnedEntity = ActorSpawner::SpawnAt(scene, actorId, spawnPos);
        if (spawnedEntity != entt::null) {
            CommandHistory::ExecuteCommand(std::make_shared<EntityCreateCommand>(scene, spawnedEntity));
            if (m_selectionState) {
                m_selectionState->SetSelection(spawnedEntity);
            }
            if (auto widget = m_ViewportWidget.lock()) {
                widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
            Engivix::UI::UILogger::info("Spawned {}", actorId);
        }

        return spawnedEntity;
    }

    void LevelViewportClient::OpenViewportContextMenu(const glm::vec2& screenPos) {
        auto scene = Application::Get().GetActiveScene();
        if (!scene || m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return;

        // Raycast to find the 3D world hit point under the cursor
        float relX = screenPos.x - m_ViewportRect.x;
        float relY = screenPos.y - m_ViewportRect.y;
        float ndcX = (relX / m_ViewportRect.z) * 2.0f - 1.0f;
        float ndcY = 1.0f - (relY / m_ViewportRect.w) * 2.0f;
        glm::mat4 invVP = glm::inverse(GetViewProjection());
        glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
        if (rayStart.w != 0.0f) rayStart /= rayStart.w;
        glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
        if (rayEnd.w != 0.0f) rayEnd /= rayEnd.w;
        glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));
        glm::vec3 rayOrigin = glm::vec3(rayStart);

        auto hit = RaycastScene(rayOrigin, rayDir);
        glm::vec3 hitPoint;
        if (hit.Hit) {
            hitPoint = hit.Point;
        } else {
            if (std::abs(rayDir.y) > 1e-4f) {
                float t = -rayOrigin.y / rayDir.y;
                if (t > 0.0f) {
                    hitPoint = rayOrigin + rayDir * t;
                } else {
                    hitPoint = rayOrigin + rayDir * 10.0f;
                }
            } else {
                hitPoint = rayOrigin + rayDir * 10.0f;
            }
        }

        entt::entity primarySelected = m_selectionState ? m_selectionState->GetPrimary() : entt::null;

        auto menu = Engivix::UI::BuildMenu([this, hitPoint, primarySelected](Engivix::UI::FMenuBuilder& builder) {
            builder.Submenu("Place Actor Here", [this, hitPoint](Engivix::UI::FMenuBuilder& sub) {
                sub.Item("Cube", [this, hitPoint]() {
                    SpawnActorHelper("Cube", hitPoint + glm::vec3(0.0f, 0.5f, 0.0f));
                }, "box")
                .Item("Sphere", [this, hitPoint]() {
                    SpawnActorHelper("Sphere", hitPoint + glm::vec3(0.0f, 0.5f, 0.0f));
                }, "circle")
                .Item("Cylinder", [this, hitPoint]() {
                    SpawnActorHelper("Cylinder", hitPoint + glm::vec3(0.0f, 0.5f, 0.0f));
                }, "cylinder")
                .Item("Plane", [this, hitPoint]() {
                    SpawnActorHelper("Plane", hitPoint);
                }, "square")
                .Separator()
                .Item("Point Light", [this, hitPoint]() {
                    SpawnActorHelper("PointLight", hitPoint + glm::vec3(0.0f, 1.0f, 0.0f));
                }, "sun")
                .Item("Directional Light", [this, hitPoint]() {
                    SpawnActorHelper("DirectionalLight", hitPoint + glm::vec3(0.0f, 5.0f, 0.0f));
                }, "sun")
                .Item("Camera", [this, hitPoint]() {
                    SpawnActorHelper("Camera", hitPoint + glm::vec3(0.0f, 1.5f, 0.0f));
                }, "camera")
                .Separator()
                .Item("Third-Person Character", [this, hitPoint]() {
                    SpawnActorHelper("ThirdPersonCharacter", hitPoint);
                }, "user")
                .Item("First-Person Rig", [this, hitPoint]() {
                    SpawnActorHelper("FirstPersonRig", hitPoint);
                }, "eye");
            }, "plus-circle");

            builder.Item("Spawn Player Here", [this, hitPoint]() {
                auto scene = Application::Get().GetActiveScene();
                if (!scene) return;
                auto& reg = scene->GetRegistry();
                entt::entity playerEnt = entt::null;
                // Prefer a player entity by tag, else fall back to primary camera owner
                for (auto e : reg.view<TagComponent, TransformComponent>()) {
                    const auto& tag = reg.get<TagComponent>(e).Tag;
                    if (tag.find("Player") != std::string::npos || tag.find("RollingSphere") != std::string::npos) {
                        playerEnt = e;
                        break;
                    }
                }
                if (playerEnt == entt::null) {
                    for (auto e : reg.view<CameraComponent, TransformComponent>()) {
                        if (reg.get<CameraComponent>(e).Primary) {
                            playerEnt = e;
                            break;
                        }
                    }
                }
                if (playerEnt != entt::null && reg.valid(playerEnt) && reg.all_of<TransformComponent>(playerEnt)) {
                    auto newTr = reg.get<TransformComponent>(playerEnt);
                    newTr.Translation = hitPoint + glm::vec3(0.0f, 1.0f, 0.0f);
                    CommandHistory::ExecuteCommand(
                        std::make_shared<ComponentReplaceCommand<TransformComponent>>(scene, playerEnt, newTr)
                    );
                    if (m_selectionState) {
                        m_selectionState->SetSelection(playerEnt);
                    }
                }
            }, "user");

            if (primarySelected != entt::null) {
                builder.Item("Snap Selected to Cursor", [this, hitPoint, primarySelected]() {
                    auto scene = Application::Get().GetActiveScene();
                    if (scene && scene->GetRegistry().valid(primarySelected) && scene->GetRegistry().all_of<TransformComponent>(primarySelected)) {
                        auto currentTr = scene->GetRegistry().get<TransformComponent>(primarySelected);
                        auto newTr = currentTr;
                        newTr.Translation = hitPoint;
                        CommandHistory::ExecuteCommand(
                            std::make_shared<ComponentReplaceCommand<TransformComponent>>(
                                scene, primarySelected, newTr
                            )
                        );
                        if (m_selectionState && m_selectionState->onSelectionChanged) {
                            m_selectionState->onSelectionChanged();
                        }
                    }
                }, "crosshair");
            }

            builder.Separator();

            if (m_PilotedEntity != entt::null) {
                builder.Item("Eject Pilot Mode (ESC)", [this]() {
                    StopPiloting();
                }, "log-out", "ESC");
            } else if (primarySelected != entt::null) {
                auto scene = Application::Get().GetActiveScene();
                std::string label = "Pilot Selected Actor";
                if (scene && scene->GetRegistry().valid(primarySelected) && scene->GetRegistry().all_of<TagComponent>(primarySelected)) {
                    label = "Pilot " + scene->GetRegistry().get<TagComponent>(primarySelected).Tag;
                }
                builder.Item(label, [this, primarySelected]() {
                    StartPiloting(primarySelected);
                }, "eye");
            }
        });

        menu->show(screenPos);
    }

}