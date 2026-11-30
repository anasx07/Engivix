#include "BlueprintViewportClient.h"
#include "Editor/Panels/BlueprintEditorPanel/SBlueprintPreview.h"
#include "Engivix/Application.h"
#include "SViewportWidget.h"
#include "Engivix/Input.h"
#include "Engivix/Core/KeyCodes.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Core/CommandHistory.h"
#include "EngivixUI/Runtime/Widgets/Input/SVectorInput.h"
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <limits>
#include <algorithm>
#include <unordered_set>

namespace Engivix {

    static glm::mat4 GetComponentWorldTransformHelper(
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
                    return GetComponentWorldTransformHelper(parent, components, visitedIds, depth + 1) * localTransform;
                }
            }
        }
        return localTransform;
    }

    glm::mat4 BlueprintViewportClient::GetComponentWorldTransformHelper(const BlueprintAsset::BlueprintComponentNode& compNode, const std::vector<BlueprintAsset::BlueprintComponentNode>& components) {
        std::unordered_set<uint64_t> visitedIds;
        return Engivix::GetComponentWorldTransformHelper(compNode, components, visitedIds, 0);
    }

    glm::mat4 BlueprintViewportClient::GetParentWorldTransformHelper(const BlueprintAsset::BlueprintComponentNode& compNode, const std::vector<BlueprintAsset::BlueprintComponentNode>& components) {
        if (compNode.ParentId == 0) {
            return glm::mat4(1.0f);
        }
        for (const auto& parent : components) {
            if (parent.Id == compNode.ParentId) {
                return GetComponentWorldTransformHelper(parent, components);
            }
        }
        return glm::mat4(1.0f);
    }

    class ChangeComponentTransformCommand : public Engivix::ICommand {
    public:
        ChangeComponentTransformCommand(std::weak_ptr<BlueprintEditorPanel::State> state, const std::string& compName,
                                       const glm::vec3& oldPos, const glm::vec3& newPos,
                                       const glm::vec3& oldRot, const glm::vec3& newRot,
                                       const glm::vec3& oldScale, const glm::vec3& newScale)
            : m_state(state), m_compName(compName),
              m_oldPos(oldPos), m_newPos(newPos),
              m_oldRot(oldRot), m_newRot(newRot),
              m_oldScale(oldScale), m_newScale(newScale) {}

        void Execute() override { Apply(m_newPos, m_newRot, m_newScale); }
        void Undo() override { Apply(m_oldPos, m_oldRot, m_oldScale); }
        std::string GetDescription() const override { return "Transform Blueprint Component"; }

    private:
        void Apply(const glm::vec3& pos, const glm::vec3& rot, const glm::vec3& scale) {
            auto state = m_state.lock();
            if (!state || !state->CurrentBlueprint) return;
            for (auto& c : state->CurrentBlueprint->Components) {
                if (c.Name == m_compName) {
                    c.Position = pos;
                    c.Rotation = rot;
                    c.Scale = scale;
                    break;
                }
            }
            if (state->PropertiesContainer) {
                state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
            }
            if (state->PreviewWidget) {
                state->PreviewWidget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        }

        std::weak_ptr<BlueprintEditorPanel::State> m_state;
        std::string m_compName;
        glm::vec3 m_oldPos, m_newPos;
        glm::vec3 m_oldRot, m_newRot;
        glm::vec3 m_oldScale, m_newScale;
    };

    BlueprintViewportClient::BlueprintViewportClient() : AssetViewportClient() {
        animate(false);
        drawGrid(true);
        m_Camera.SetDistance(6.0f);
        m_Camera.SetFocalPoint(glm::vec3(0.0f, 0.5f, 0.0f));
    }

    void BlueprintViewportClient::SetGizmoMode(Engivix::UI::GizmoMode mode) {
        m_GizmoMode = mode;
        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void BlueprintViewportClient::SetWorldSpace(bool worldSpace) {
        m_isWorldSpace = worldSpace;
        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void BlueprintViewportClient::CycleGridSnapSize() {
        if (m_gridSnapSize < 2.0f) m_gridSnapSize = 5.0f;
        else if (m_gridSnapSize < 7.0f) m_gridSnapSize = 10.0f;
        else if (m_gridSnapSize < 20.0f) m_gridSnapSize = 50.0f;
        else if (m_gridSnapSize < 75.0f) m_gridSnapSize = 100.0f;
        else m_gridSnapSize = 1.0f;

        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void BlueprintViewportClient::UpdateCamera(float deltaTime) {
        bool isHovered = false;
        if (m_ViewportRect.z > 0 && m_ViewportRect.w > 0) {
            float dpiScale = Application::Get().GetWindow().GetDPIScaleFactor();
            if (dpiScale <= 0.0f) dpiScale = 1.0f;
            float mx = Input::GetMouseX();
            float my = Input::GetMouseY();
            
            float scaledX = m_ViewportRect.x * dpiScale;
            float scaledY = m_ViewportRect.y * dpiScale;
            float scaledW = m_ViewportRect.z * dpiScale;
            float scaledH = m_ViewportRect.w * dpiScale;
            
            isHovered = (mx >= scaledX && mx <= scaledX + scaledW &&
                         my >= scaledY && my <= scaledY + scaledH);
        }

        m_Camera.OnUpdate(deltaTime, isHovered, m_isDraggingGizmo);
    }

    void BlueprintViewportClient::OnTick(float deltaTime) {
        auto state = m_BPState.lock();
        if (state) {
            m_highlightedComponentName = state->SelectedComponentName;
        }

        // Configure 3D Transform Gizmo on NVRHI scene renderer if a component is selected
        if (m_NvrhiRenderer) {
            if (state && state->CurrentBlueprint && !state->SelectedComponentName.empty()) {
                const auto& comps = state->CurrentBlueprint->Components;
                auto it = std::find_if(comps.begin(), comps.end(), [&](const auto& c) {
                    return c.Name == state->SelectedComponentName;
                });
                if (it != comps.end()) {
                    glm::mat4 worldTr = GetComponentWorldTransformHelper(*it, comps);
                    NVRHISceneRenderer::GizmoParams gp;
                    gp.Enabled = true;
                    gp.Translation = glm::vec3(worldTr[3]);
                    gp.Rotation = glm::radians(it->Rotation);
                    gp.Mode = static_cast<uint32_t>(m_GizmoMode);
                    gp.HoveredType = static_cast<uint32_t>(m_isDraggingGizmo ? m_activeGizmo : m_hoveredGizmo);
                    gp.IsWorldSpace = m_isWorldSpace;
                    m_NvrhiRenderer->SetGizmoParams(gp);
                } else {
                    m_NvrhiRenderer->SetGizmoParams({});
                }
            } else {
                m_NvrhiRenderer->SetGizmoParams({});
            }
        }

        // Delegate to base AssetViewportClient to manage NVRHI preview scene and rendering
        AssetViewportClient::OnTick(deltaTime);
    }

    void BlueprintViewportClient::OnRenderGizmos() {
        auto state = m_BPState.lock();
        if (!state || !state->CurrentBlueprint || state->SelectedComponentName.empty()) return;

        const auto& comps = state->CurrentBlueprint->Components;
        auto it = std::find_if(comps.begin(), comps.end(), [&](const auto& c) {
            return c.Name == state->SelectedComponentName;
        });

        if (it == comps.end()) return;

        glm::mat4 worldTr = GetComponentWorldTransformHelper(*it, comps);
        
        Engivix::TransformComponent tc;
        tc.Translation = glm::vec3(worldTr[3]);
        tc.Rotation = glm::radians(it->Rotation);
        tc.Scale = it->Scale;

        glm::vec3 camPos = m_Camera.GetPosition();
        float distance = glm::distance(camPos, tc.Translation);
        float scaleFactor = std::max(0.05f, distance * 0.12f);

        RenderCommand::ClearDepth();
        Engivix::UI::GizmoType typeToDraw = m_isDraggingGizmo ? m_activeGizmo : m_hoveredGizmo;
        Engivix::UI::Gizmo::Draw(tc, m_GizmoMode, typeToDraw, m_isWorldSpace, scaleFactor);
    }

    bool BlueprintViewportClient::hitTestGizmo(const glm::vec2& mousePos, Engivix::UI::GizmoType& outType) {
        auto state = m_BPState.lock();
        if (!state || !state->CurrentBlueprint || state->SelectedComponentName.empty()) return false;

        const auto& comps = state->CurrentBlueprint->Components;
        auto it = std::find_if(comps.begin(), comps.end(), [&](const auto& c) {
            return c.Name == state->SelectedComponentName;
        });

        if (it == comps.end()) return false;

        if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return false;

        float dpiScale = Application::Get().GetWindow().GetDPIScaleFactor();
        if (dpiScale <= 0.0f) dpiScale = 1.0f;
        float vpX = m_ViewportRect.x * dpiScale;
        float vpY = m_ViewportRect.y * dpiScale;
        float vpW = m_ViewportRect.z * dpiScale;
        float vpH = m_ViewportRect.w * dpiScale;

        float relX = mousePos.x - vpX;
        float relY = mousePos.y - vpY;
        float ndcX = (relX / vpW) * 2.0f - 1.0f;
        float ndcY = 1.0f - (relY / vpH) * 2.0f;

        glm::mat4 invVP = glm::inverse(m_Camera.GetViewProjection());
        glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
        rayStart /= rayStart.w;
        glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
        rayEnd /= rayEnd.w;
        glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));

        glm::mat4 worldTr = GetComponentWorldTransformHelper(*it, comps);
        Engivix::TransformComponent tc;
        tc.Translation = glm::vec3(worldTr[3]);
        tc.Rotation = glm::radians(it->Rotation);
        tc.Scale = it->Scale;

        return Engivix::UI::Gizmo::HitTest(glm::vec3(rayStart), rayDir, tc, m_GizmoMode, outType, m_isWorldSpace);
    }

    Engivix::UI::FReply BlueprintViewportClient::OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (mouseEvent.button == Engivix::KeyCode::LeftMouseButton) {
            // First: Test Gizmo hit on the currently selected component
            Engivix::UI::GizmoType hitGizmo = Engivix::UI::GizmoType::None;
            if (hitTestGizmo(mouseEvent.position, hitGizmo) && hitGizmo != Engivix::UI::GizmoType::None) {
                m_isDraggingGizmo = true;
                m_activeGizmo = hitGizmo;
                m_lastMousePos = mouseEvent.position;

                auto state = m_BPState.lock();
                if (state && state->CurrentBlueprint) {
                    for (const auto& c : state->CurrentBlueprint->Components) {
                        if (c.Name == state->SelectedComponentName) {
                            m_InitialPosition = c.Position;
                            m_InitialRotation = c.Rotation;
                            m_InitialScale = c.Scale;
                            m_UnsnappedPosition = c.Position;
                            m_UnsnappedRotation = c.Rotation;
                            m_UnsnappedScale = c.Scale;
                            break;
                        }
                    }
                }
                return Engivix::UI::FReply::Handled().capture().setFocus();
            }

            // Second: Test component ray picking
            std::string hitComponent = PickComponent(myGeometry, mouseEvent);
            auto state = m_BPState.lock();
            if (state) {
                if (!hitComponent.empty()) {
                    state->SelectedComponentName = hitComponent;
                } else {
                    state->SelectedComponentName.clear();
                }
                m_highlightedComponentName = state->SelectedComponentName;

                state->SelectedVariableName.clear();
                state->SelectedLocalVariableName.clear();
                state->SelectedFunctionName.clear();
                state->SelectedNode.reset();

                if (state->PropertiesContainer) {
                    state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
                }
                if (state->ComponentsContainer) {
                    state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
                }
                
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
            return Engivix::UI::FReply::Handled();
        } else if (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton ||
                   mouseEvent.button == Engivix::UI::EKeys::MiddleMouseButton) {
            return AssetViewportClient::OnMouseButtonDown(myGeometry, mouseEvent);
        }

        return Engivix::UI::FReply::Unhandled();
    }

    void BlueprintViewportClient::OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        auto state = m_BPState.lock();
        if (!state || !state->CurrentBlueprint) return;

        if (m_isDraggingGizmo && !state->SelectedComponentName.empty()) {
            auto& comps = state->CurrentBlueprint->Components;
            auto it = std::find_if(comps.begin(), comps.end(), [&](auto& c) {
                return c.Name == state->SelectedComponentName;
            });

            if (it != comps.end()) {
                glm::vec2 mouseDelta = mouseEvent.position - m_lastMousePos;
                m_lastMousePos = mouseEvent.position;

                auto snapPos = [this](float value) {
                    if (m_gridSnappingEnabled && m_gridSnapSize > 0.0f) {
                        return std::round(value / m_gridSnapSize) * m_gridSnapSize;
                    }
                    return value;
                };

                auto snapRot = [this](float value) {
                    if (m_gridSnappingEnabled && m_rotationSnapAngle > 0.0f) {
                        return std::round(value / m_rotationSnapAngle) * m_rotationSnapAngle;
                    }
                    return value;
                };

                auto snapScale = [this](float value) {
                    if (m_gridSnappingEnabled && m_scaleSnapSize > 0.0f) {
                        return std::max(0.01f, std::round(value / m_scaleSnapSize) * m_scaleSnapSize);
                    }
                    return std::max(0.01f, value);
                };

                bool fineSpeed = Input::IsKeyPressed(KeyCode::LeftShift);

                glm::mat4 parentWorld = GetParentWorldTransformHelper(*it, comps);
                glm::mat4 localRot = glm::rotate(glm::mat4(1.0f), glm::radians(m_UnsnappedRotation.y), {0,1,0})
                                   * glm::rotate(glm::mat4(1.0f), glm::radians(m_UnsnappedRotation.x), {1,0,0})
                                   * glm::rotate(glm::mat4(1.0f), glm::radians(m_UnsnappedRotation.z), {0,0,1});
                glm::mat4 localTr = glm::translate(glm::mat4(1.0f), m_UnsnappedPosition) * localRot * glm::scale(glm::mat4(1.0f), m_UnsnappedScale);
                glm::mat4 worldTr = parentWorld * localTr;

                Engivix::TransformComponent tc;
                tc.Translation = glm::vec3(worldTr[3]);
                tc.Rotation = glm::radians(it->Rotation);
                tc.Scale = it->Scale;
                glm::mat4 viewProj = m_Camera.GetViewProjection();
                glm::mat4 viewMatrix = m_Camera.GetViewMatrix();

                switch (m_activeGizmo) {
                    case Engivix::UI::GizmoType::TranslateX:
                    case Engivix::UI::GizmoType::TranslateY:
                    case Engivix::UI::GizmoType::TranslateZ:
                    case Engivix::UI::GizmoType::TranslateXY:
                    case Engivix::UI::GizmoType::TranslateYZ:
                    case Engivix::UI::GizmoType::TranslateXZ: {
                        glm::vec3 moveDelta = Engivix::UI::Gizmo::CalculateTranslationDelta(
                            mouseDelta, m_activeGizmo, tc, viewProj, m_ViewportRect, m_isWorldSpace, fineSpeed, &mouseEvent.position
                        );
                        glm::mat4 invParent = glm::mat4(1.0f);
                        if (std::abs(glm::determinant(parentWorld)) > 1e-6f) {
                            invParent = glm::inverse(parentWorld);
                        }
                        glm::vec3 localDelta = glm::vec3(invParent * glm::vec4(moveDelta, 0.0f));
                        m_UnsnappedPosition += localDelta;
                        it->Position.x = snapPos(m_UnsnappedPosition.x);
                        it->Position.y = snapPos(m_UnsnappedPosition.y);
                        it->Position.z = snapPos(m_UnsnappedPosition.z);
                        break;
                    }
                    case Engivix::UI::GizmoType::RotateX:
                    case Engivix::UI::GizmoType::RotateY:
                    case Engivix::UI::GizmoType::RotateZ: {
                        float rotDelta = Engivix::UI::Gizmo::CalculateRotationDelta(
                            mouseDelta, mouseEvent.position, m_activeGizmo, tc, viewMatrix, viewProj, m_ViewportRect, m_isWorldSpace, fineSpeed
                        );
                        if (m_activeGizmo == Engivix::UI::GizmoType::RotateX) {
                            m_UnsnappedRotation.x += rotDelta;
                            it->Rotation.x = snapRot(m_UnsnappedRotation.x);
                        } else if (m_activeGizmo == Engivix::UI::GizmoType::RotateY) {
                            m_UnsnappedRotation.y += rotDelta;
                            it->Rotation.y = snapRot(m_UnsnappedRotation.y);
                        } else if (m_activeGizmo == Engivix::UI::GizmoType::RotateZ) {
                            m_UnsnappedRotation.z += rotDelta;
                            it->Rotation.z = snapRot(m_UnsnappedRotation.z);
                        }
                        break;
                    }
                    case Engivix::UI::GizmoType::ScaleX:
                    case Engivix::UI::GizmoType::ScaleY:
                    case Engivix::UI::GizmoType::ScaleZ:
                    case Engivix::UI::GizmoType::ScaleGlobal: {
                        glm::vec3 scaleDelta = Engivix::UI::Gizmo::CalculateScaleDelta(
                            mouseDelta, m_activeGizmo, tc, viewProj, m_ViewportRect, m_isWorldSpace, fineSpeed
                        );
                        m_UnsnappedScale += scaleDelta;
                        it->Scale.x = snapScale(m_UnsnappedScale.x);
                        it->Scale.y = snapScale(m_UnsnappedScale.y);
                        it->Scale.z = snapScale(m_UnsnappedScale.z);
                        break;
                    }
                    default: break;
                }

                // Update reactive attribute widgets directly instead of rebuilding entire panel
                if (auto posInput = state->ActivePositionInput.lock()) {
                    posInput->value(it->Position);
                }
                if (auto rotInput = state->ActiveRotationInput.lock()) {
                    rotInput->value(it->Rotation);
                }
                if (auto scaleInput = state->ActiveScaleInput.lock()) {
                    scaleInput->value(it->Scale);
                }

                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        } else {
            Engivix::UI::GizmoType prevHover = m_hoveredGizmo;
            hitTestGizmo(mouseEvent.position, m_hoveredGizmo);
            if (m_hoveredGizmo != prevHover) {
                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
            AssetViewportClient::OnMouseMove(myGeometry, mouseEvent);
        }
    }

    void BlueprintViewportClient::OnMouseCaptureLost() {
        if (m_isDraggingGizmo) {
            auto state = m_BPState.lock();
            if (state && state->PropertiesContainer) {
                state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
            }
        }
        m_isDraggingGizmo = false;
        m_activeGizmo = Engivix::UI::GizmoType::None;
        AssetViewportClient::OnMouseCaptureLost();
    }

    Engivix::UI::FReply BlueprintViewportClient::OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (mouseEvent.button == Engivix::KeyCode::LeftMouseButton) {
            if (m_isDraggingGizmo) {
                auto state = m_BPState.lock();
                if (state && state->CurrentBlueprint && !state->SelectedComponentName.empty()) {
                    for (const auto& c : state->CurrentBlueprint->Components) {
                        if (c.Name == state->SelectedComponentName) {
                            if (c.Position != m_InitialPosition || c.Rotation != m_InitialRotation || c.Scale != m_InitialScale) {
                                Engivix::CommandHistory::ExecuteCommand(
                                    std::make_shared<ChangeComponentTransformCommand>(
                                        state, c.Name,
                                        m_InitialPosition, c.Position,
                                        m_InitialRotation, c.Rotation,
                                        m_InitialScale, c.Scale
                                    )
                                );
                            } else if (state->PropertiesContainer) {
                                state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
                            }
                            break;
                        }
                    }
                }
                m_isDraggingGizmo = false;
                m_activeGizmo = Engivix::UI::GizmoType::None;

                if (auto widget = m_ViewportWidget.lock()) {
                    widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
                return Engivix::UI::FReply::Handled().release();
            }
        }
        return AssetViewportClient::OnMouseButtonUp(myGeometry, mouseEvent);
    }

    Engivix::UI::FReply BlueprintViewportClient::OnKeyDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FKeyEvent& keyEvent) {
        // While in camera flight mode (Right Mouse Button pressed), pass keys for WASD movement
        if (Input::IsMouseButtonPressed(KeyCode::RightMouseButton)) {
            return Engivix::UI::FReply::Unhandled();
        }

        if (keyEvent.key == Engivix::UI::EKeys::W && !keyEvent.hasCtrl() && !keyEvent.hasAlt() && !keyEvent.hasShift()) {
            SetGizmoMode(Engivix::UI::GizmoMode::Translate);
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::E && !keyEvent.hasCtrl() && !keyEvent.hasAlt() && !keyEvent.hasShift()) {
            SetGizmoMode(Engivix::UI::GizmoMode::Rotate);
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::R && !keyEvent.hasCtrl() && !keyEvent.hasAlt() && !keyEvent.hasShift()) {
            SetGizmoMode(Engivix::UI::GizmoMode::Scale);
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::F && !keyEvent.hasCtrl()) {
            FocusOnSelected();
            return Engivix::UI::FReply::Handled();
        }
        if (keyEvent.key == Engivix::UI::EKeys::Delete || keyEvent.key == Engivix::UI::EKeys::Backspace) {
            DeleteSelectedComponent();
            return Engivix::UI::FReply::Handled();
        }

        return Engivix::UI::FReply::Unhandled();
    }

    Engivix::UI::FReply BlueprintViewportClient::OnMouseWheel(float delta) {
        m_Camera.MouseZoom(delta);
        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
        return Engivix::UI::FReply::Handled();
    }

    void BlueprintViewportClient::FocusOnSelected() {
        auto state = m_BPState.lock();
        if (state && state->CurrentBlueprint && !state->SelectedComponentName.empty()) {
            const auto& comps = state->CurrentBlueprint->Components;
            for (const auto& comp : comps) {
                if (comp.Name == state->SelectedComponentName) {
                    glm::mat4 worldTr = GetComponentWorldTransformHelper(comp, comps);
                    glm::vec3 worldPos = glm::vec3(worldTr[3]);
                    float extent = std::max(comp.Scale.x, std::max(comp.Scale.y, comp.Scale.z));
                    m_Camera.Focus(worldPos);
                    m_Camera.SetDistance(std::max(3.0f, extent * 3.0f));
                    if (auto widget = m_ViewportWidget.lock()) {
                        widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                    return;
                }
            }
        }
        m_Camera.Focus(glm::vec3(0.0f, 0.5f, 0.0f));
        m_Camera.SetDistance(6.0f);
        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void BlueprintViewportClient::ResetCamera() {
        m_Camera.SetFocalPoint(glm::vec3(0.0f, 0.5f, 0.0f));
        m_Camera.SetDistance(6.0f);
        m_Camera.SetPitch(-0.35f);
        m_Camera.SetYaw(-0.75f);
        if (auto widget = m_ViewportWidget.lock()) {
            widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
        }
    }

    void BlueprintViewportClient::DeleteSelectedComponent() {
        auto state = m_BPState.lock();
        if (!state || !state->CurrentBlueprint || state->SelectedComponentName.empty()) return;

        auto& comps = state->CurrentBlueprint->Components;
        auto it = std::find_if(comps.begin(), comps.end(), [&](const auto& c) {
            return c.Name == state->SelectedComponentName;
        });

        if (it != comps.end()) {
            std::string compName = it->Name;
            comps.erase(it);
            auto& vars = state->CurrentBlueprint->Variables;
            vars.erase(std::remove_if(vars.begin(), vars.end(), [&](const auto& v) {
                return v.Name == compName && v.Type == BlueprintVariableType::Component;
            }), vars.end());

            state->SelectedComponentName.clear();

            if (state->PropertiesContainer) {
                state->PropertiesContainer->setContent(BlueprintEditorPanel::BuildDetailsPanel(state));
            }
            if (state->ComponentsContainer) {
                state->ComponentsContainer->setContent(BlueprintEditorPanel::BuildComponentsPanel(state));
            }
            if (auto widget = m_ViewportWidget.lock()) {
                widget->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
            }
        }
    }

    std::string BlueprintViewportClient::PickComponent(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        auto state = m_BPState.lock();
        if (!state || !state->CurrentBlueprint) return "";

        if (m_ViewportRect.z <= 0.0f || m_ViewportRect.w <= 0.0f) return "";

        float dpiScale = Application::Get().GetWindow().GetDPIScaleFactor();
        if (dpiScale <= 0.0f) dpiScale = 1.0f;
        float vpX = m_ViewportRect.x * dpiScale;
        float vpY = m_ViewportRect.y * dpiScale;
        float vpW = m_ViewportRect.z * dpiScale;
        float vpH = m_ViewportRect.w * dpiScale;

        float relX = mouseEvent.position.x - vpX;
        float relY = mouseEvent.position.y - vpY;
        float ndcX = (relX / vpW) * 2.0f - 1.0f;
        float ndcY = 1.0f - (relY / vpH) * 2.0f;

        glm::mat4 invVP = glm::inverse(m_Camera.GetViewProjection());
        glm::vec4 rayStart = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
        rayStart /= rayStart.w;
        glm::vec4 rayEnd = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);
        rayEnd /= rayEnd.w;

        glm::vec3 rayDir = glm::normalize(glm::vec3(rayEnd - rayStart));
        glm::vec3 rayOrigin = glm::vec3(rayStart);

        std::string hitComponent = "";
        float closestT = std::numeric_limits<float>::max();

        const auto& comps = state->CurrentBlueprint->Components;
        for (const auto& comp : comps) {
            glm::mat4 worldTr = GetComponentWorldTransformHelper(comp, comps);
            glm::vec3 c = glm::vec3(worldTr[3]);
            float r = std::max(comp.Scale.x, std::max(comp.Scale.y, comp.Scale.z));
            if (r < 0.2f) r = 0.5f;

            glm::vec3 oc = rayOrigin - c;
            float a = glm::dot(rayDir, rayDir);
            float b = 2.0f * glm::dot(oc, rayDir);
            float c_val = glm::dot(oc, oc) - r * r;
            float discriminant = b * b - 4 * a * c_val;

            if (discriminant > 0) {
                float t = (-b - sqrt(discriminant)) / (2.0f * a);
                if (t > 0 && t < closestT) {
                    closestT = t;
                    hitComponent = comp.Name;
                }
            }
        }

        return hitComponent;
    }

}
