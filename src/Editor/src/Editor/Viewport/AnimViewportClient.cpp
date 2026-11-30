#include "AnimViewportClient.h"
#include "SViewportWidget.h"
#include "Engivix/Renderer/Renderer.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/RenderCommand.h"
#include "Engivix/Input.h"
#include "Engivix/Core/KeyCodes.h"
#include "Engivix/Core/Log.h"
#include <stb_image_write.h>

#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <cmath>

namespace Engivix {

    AnimViewportClient::AnimViewportClient()
        : m_Camera(45.0f, 1.777f, 0.1f, 1000.0f)
    {
        m_Camera.SetDistance(m_CameraDistance);
        m_Camera.SetPitch(-0.25f);
        m_Camera.SetYaw(-0.785f);
        m_Camera.SetFocalPoint(glm::vec3(0.0f, 1.0f, 0.0f));
        m_Camera.SetEnablePhysicsCollision(false);

        BuildDefaultHumanoidRig();
    }

    void AnimViewportClient::ResetCamera() {
        m_Camera.SetYaw(-0.785f);
        m_Camera.SetPitch(-0.25f);
        m_Camera.SetDistance(m_CameraDistance);
        m_Camera.SetFocalPoint(glm::vec3(0.0f, 1.0f, 0.0f));
    }

    void AnimViewportClient::BuildDefaultHumanoidRig() {
        m_Skeleton = CreateRef<Skeleton>();
        m_Skeleton->BoneCounter = 0;
        m_Skeleton->GlobalInverseTransform = glm::mat4(1.0f);

        auto addBone = [&](const std::string& name, const glm::vec3& localPos, SkeletonNode* parentNode) -> SkeletonNode* {
            BoneInfo info;
            info.ID = m_Skeleton->BoneCounter++;
            info.OffsetMatrix = glm::inverse(glm::translate(glm::mat4(1.0f), localPos));
            m_Skeleton->BoneInfoMap[name] = info;

            SkeletonNode node;
            node.Name = name;
            node.Transformation = glm::translate(glm::mat4(1.0f), localPos);

            if (!parentNode) {
                m_Skeleton->RootNode = node;
                return &m_Skeleton->RootNode;
            } else {
                parentNode->Children.push_back(node);
                return &parentNode->Children.back();
            }
        };

        // Standard Humanoid Hierarchy:
        // Root -> Hips
        auto* root = addBone("Root", glm::vec3(0.0f, 0.0f, 0.0f), nullptr);
        auto* hips = addBone("Hips", glm::vec3(0.0f, 1.0f, 0.0f), root);
        auto* spine = addBone("Spine", glm::vec3(0.0f, 0.2f, 0.0f), hips);
        auto* spine1 = addBone("Spine1", glm::vec3(0.0f, 0.2f, 0.0f), spine);
        auto* neck = addBone("Neck", glm::vec3(0.0f, 0.2f, 0.0f), spine1);
        auto* head = addBone("Head", glm::vec3(0.0f, 0.15f, 0.0f), neck);

        // Left Arm
        auto* clavL = addBone("LeftShoulder", glm::vec3(-0.08f, 0.15f, 0.0f), spine1);
        auto* armL = addBone("LeftArm", glm::vec3(-0.20f, 0.0f, 0.0f), clavL);
        auto* foreArmL = addBone("LeftForeArm", glm::vec3(-0.25f, 0.0f, 0.0f), armL);
        auto* handL = addBone("LeftHand", glm::vec3(-0.18f, 0.0f, 0.0f), foreArmL);

        // Right Arm
        auto* clavR = addBone("RightShoulder", glm::vec3(0.08f, 0.15f, 0.0f), spine1);
        auto* armR = addBone("RightArm", glm::vec3(0.20f, 0.0f, 0.0f), clavR);
        auto* foreArmR = addBone("RightForeArm", glm::vec3(0.25f, 0.0f, 0.0f), armR);
        auto* handR = addBone("RightHand", glm::vec3(0.18f, 0.0f, 0.0f), foreArmR);

        // Left Leg
        auto* upLegL = addBone("LeftUpLeg", glm::vec3(-0.12f, -0.05f, 0.0f), hips);
        auto* legL = addBone("LeftLeg", glm::vec3(0.0f, -0.45f, 0.0f), upLegL);
        auto* footL = addBone("LeftFoot", glm::vec3(0.0f, -0.45f, 0.05f), legL);

        // Right Leg
        auto* upLegR = addBone("RightUpLeg", glm::vec3(0.12f, -0.05f, 0.0f), hips);
        auto* legR = addBone("RightLeg", glm::vec3(0.0f, -0.45f, 0.0f), upLegR);
        auto* footR = addBone("RightFoot", glm::vec3(0.0f, -0.45f, 0.05f), legR);

        m_Animator = CreateRef<Animator>(m_Skeleton);

        // Generate procedural idle breathing motion clip
        auto idleClip = CreateRef<AnimationClip>();
        idleClip->Name = "Humanoid_Idle_Default";
        idleClip->Duration = 60.0f; // 2.0s at 30 fps
        idleClip->TicksPerSecond = 30.0f;
        idleClip->SkeletonRef = m_Skeleton;

        for (int f = 0; f <= 60; ++f) {
            float time = (float)f;
            float progress = (float)f / 60.0f * 6.2831853f; // 2*PI

            float hipBob = std::sin(progress) * 0.02f;
            idleClip->Channels["Hips"].Positions.push_back({ glm::vec3(0.0f, 1.0f + hipBob, 0.0f), time });
            idleClip->Channels["Hips"].Rotations.push_back({ glm::quat(1.0f, 0.0f, 0.0f, 0.0f), time });
            idleClip->Channels["Hips"].Scales.push_back({ glm::vec3(1.0f), time });

            float spineTilt = std::sin(progress) * 0.03f;
            idleClip->Channels["Spine"].Rotations.push_back({ glm::angleAxis(spineTilt, glm::vec3(1.0f, 0.0f, 0.0f)), time });
            idleClip->Channels["Head"].Rotations.push_back({ glm::angleAxis(-spineTilt * 0.5f, glm::vec3(1.0f, 0.0f, 0.0f)), time });
        }

        m_CurrentClip = idleClip;
        m_Animator->PlayAnimation(idleClip, true);
        m_FPS = 30.0f;
        m_CurrentTime = 0.0f;
    }

    bool AnimViewportClient::LoadAnimationClip(const std::string& animPath) {
        if (animPath.empty()) return false;

        std::string resolvedPath = animPath;
        if (std::filesystem::path(animPath).extension() == ".exanim") {
            std::ifstream file(animPath);
            if (file.is_open()) {
                try {
                    nlohmann::json j;
                    file >> j;
                    if (j.contains("Animation") && j["Animation"].contains("CompanionBVH")) {
                        std::string bvh = j["Animation"]["CompanionBVH"].get<std::string>();
                        if (std::filesystem::exists(bvh)) {
                            resolvedPath = bvh;
                        }
                    }
                } catch (...) {}
            }
            if (resolvedPath == animPath) {
                auto bvhAlt = std::filesystem::path(animPath).replace_extension(".bvh");
                if (std::filesystem::exists(bvhAlt)) {
                    resolvedPath = bvhAlt.string();
                }
            }
        }

        Ref<AnimationClip> clip = AnimationClip::LoadFromFile(resolvedPath);
        if (!clip) {
            ENG_CORE_ERROR("AnimViewportClient: Failed to load animation clip from '{}'", animPath);
            return false;
        }

        SetAnimationClip(clip);
        m_CurrentAnimPath = animPath;
        ENG_CORE_INFO("AnimViewportClient: Loaded animation clip '{}' (duration: {:.2f}s, channels: {})", clip->Name, GetDuration(), clip->Channels.size());
        return true;
    }

    void AnimViewportClient::SetAnimationClip(Ref<AnimationClip> clip) {
        if (!clip) return;
        m_CurrentClip = clip;
        if (clip->SkeletonRef) {
            m_Skeleton = clip->SkeletonRef;
        }
        if (!m_Animator) {
            m_Animator = CreateRef<Animator>(m_Skeleton);
        } else {
            m_Animator->SetSkeleton(m_Skeleton);
        }

        m_Animator->PlayAnimation(clip, m_IsLooping);
        m_Animator->SetPlaying(m_IsPlaying);
        m_Animator->SetPlaybackSpeed(m_PlaybackSpeed);
        m_FPS = (clip->TicksPerSecond > 0.0f) ? clip->TicksPerSecond : 30.0f;
        m_CurrentTime = 0.0f;
    }

    void AnimViewportClient::Play() {
        m_IsPlaying = true;
        if (m_Animator) m_Animator->Play();
    }

    void AnimViewportClient::Pause() {
        m_IsPlaying = false;
        if (m_Animator) m_Animator->Pause();
    }

    bool AnimViewportClient::IsPlaying() const {
        return m_IsPlaying;
    }

    void AnimViewportClient::SetTime(float t) {
        float dur = GetDuration();
        if (dur > 0.0001f) {
            if (m_IsLooping) {
                while (t < 0.0f) t += dur;
                t = std::fmod(t, dur);
            } else {
                t = glm::clamp(t, 0.0f, dur);
            }
        } else {
            t = 0.0f;
        }

        m_CurrentTime = t;
        if (m_Animator) {
            m_Animator->SetCurrentTimeInSeconds(t);
        }
    }

    float AnimViewportClient::GetTime() const {
        if (m_Animator && m_CurrentClip && m_CurrentClip->TicksPerSecond > 0.0f) {
            return m_Animator->GetCurrentTimeInSeconds();
        }
        return m_CurrentTime;
    }

    float AnimViewportClient::GetDuration() const {
        if (m_CurrentClip && m_CurrentClip->TicksPerSecond > 0.0001f) {
            return m_CurrentClip->GetDurationInSeconds();
        }
        return 2.0f;
    }

    void AnimViewportClient::SetPlaybackSpeed(float speed) {
        m_PlaybackSpeed = std::max(0.01f, speed);
        if (m_Animator) m_Animator->SetPlaybackSpeed(m_PlaybackSpeed);
    }

    float AnimViewportClient::GetPlaybackSpeed() const {
        return m_PlaybackSpeed;
    }

    void AnimViewportClient::SetLoop(bool loop) {
        m_IsLooping = loop;
        if (m_Animator) m_Animator->SetLoop(loop);
    }

    bool AnimViewportClient::IsLooping() const {
        return m_IsLooping;
    }

    void AnimViewportClient::StepFrame(int frameDelta) {
        float dt = (m_FPS > 0.0f) ? (1.0f / m_FPS) : (1.0f / 30.0f);
        SetTime(GetTime() + frameDelta * dt);
    }

    uint32_t AnimViewportClient::GetCurrentFrame() const {
        return static_cast<uint32_t>(std::floor(GetTime() * m_FPS + 0.5f));
    }

    uint32_t AnimViewportClient::GetTotalFrames() const {
        return static_cast<uint32_t>(std::floor(GetDuration() * m_FPS + 0.5f));
    }

    float AnimViewportClient::GetFPS() const {
        return m_FPS;
    }

    void AnimViewportClient::OnViewportResized(uint32_t width, uint32_t height) {
        if (width > 0 && height > 0) {
            m_Camera.SetViewportSize((float)width, (float)height);
        }
    }

    void AnimViewportClient::OnTick(float deltaTime) {
        std::shared_ptr<Framebuffer> fb = m_ExplicitFramebuffer;
        if (!fb) {
            if (auto widget = m_ViewportWidget.lock()) {
                fb = widget->GetFramebuffer();
            }
        }

        if (m_ViewportRect.z > 0 && m_ViewportRect.w > 0) {
            m_Camera.SetViewportSize(m_ViewportRect.z, m_ViewportRect.w);
        } else if (fb && fb->GetSpecification().Width > 0 && fb->GetSpecification().Height > 0) {
            m_Camera.SetViewportSize((float)fb->GetSpecification().Width, (float)fb->GetSpecification().Height);
        }

        m_Camera.OnUpdate(deltaTime, false);

        if (m_IsPlaying && m_Animator) {
            m_Animator->UpdateAnimation(deltaTime);
            m_CurrentTime = m_Animator->GetCurrentTimeInSeconds();
        }
    }

    void AnimViewportClient::TraverseAndDrawBone(const SkeletonNode& node, const glm::mat4& parentTransform) {
        glm::mat4 nodeGlobalTransform;
        if (!m_Animator || !m_Animator->GetSocketTransform(node.Name, nodeGlobalTransform)) {
            nodeGlobalTransform = parentTransform * node.Transformation;
        }

        glm::vec3 parentPos = glm::vec3(parentTransform[3]);
        glm::vec3 childPos = glm::vec3(nodeGlobalTransform[3]);

        // Draw bone link if parent and child have distinct positions
        if (glm::distance(parentPos, childPos) > 0.001f) {
            bool isHighlighted = (!m_HighlightedBone.empty() && 
                                 (node.Name == m_HighlightedBone || m_HighlightedBone == node.Name));
            glm::vec4 boneColor = isHighlighted ? glm::vec4(1.0f, 0.85f, 0.1f, 1.0f) // Highlight: Gold/Amber
                                                : glm::vec4(0.2f, 0.85f, 0.95f, 1.0f); // UE5 Cyan

            Renderer3D::DrawLine(parentPos, childPos, boneColor);

            if (isHighlighted) {
                glm::vec3 dir = childPos - parentPos;
                glm::vec3 upRef = (std::abs(dir.y) > 0.95f * glm::length(dir)) ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0);
                glm::vec3 perp = glm::normalize(glm::cross(dir, upRef)) * 0.015f;
                Renderer3D::DrawLine(parentPos + perp, childPos + perp, boneColor);
                Renderer3D::DrawLine(parentPos - perp, childPos - perp, boneColor);
            }
        }

        // Draw small joint marker at joint position
        glm::vec3 jointPos = childPos;
        float jointSize = (node.Name == m_HighlightedBone) ? 0.035f : 0.018f;
        glm::vec4 jointColor = (node.Name == m_HighlightedBone) ? glm::vec4(1.0f, 0.35f, 0.2f, 1.0f) 
                                                                : glm::vec4(0.95f, 0.95f, 0.95f, 0.85f);
        Renderer3D::DrawLine(jointPos - glm::vec3(jointSize, 0, 0), jointPos + glm::vec3(jointSize, 0, 0), jointColor);
        Renderer3D::DrawLine(jointPos - glm::vec3(0, jointSize, 0), jointPos + glm::vec3(0, jointSize, 0), jointColor);
        Renderer3D::DrawLine(jointPos - glm::vec3(0, 0, jointSize), jointPos + glm::vec3(0, 0, jointSize), jointColor);

        for (const auto& child : node.Children) {
            TraverseAndDrawBone(child, nodeGlobalTransform);
        }
    }

    void AnimViewportClient::OnRender() {
        if (!Renderer3D::IsInitialized()) return;

        std::shared_ptr<Framebuffer> fb = m_ExplicitFramebuffer;
        if (!fb) {
            if (auto widget = m_ViewportWidget.lock()) {
                fb = widget->GetFramebuffer();
            }
        }
        if (!fb) return;

        fb->Bind();
        uint32_t fbW = fb->GetSpecification().Width > 0 ? fb->GetSpecification().Width : (m_ViewportRect.z > 0 ? (uint32_t)m_ViewportRect.z : 128);
        uint32_t fbH = fb->GetSpecification().Height > 0 ? fb->GetSpecification().Height : (m_ViewportRect.w > 0 ? (uint32_t)m_ViewportRect.w : 128);
        RenderCommand::SetViewport(0, 0, fbW, fbH);
        RenderCommand::SetClearColor(m_BgColor);
        RenderCommand::Clear();

        glm::mat4 view = m_Camera.GetViewMatrix();
        glm::mat4 proj = m_Camera.GetProjection();

        // Balanced UE5 Persona 3-Point Light Rig
        std::vector<DirectionalLight> lights;
        lights.push_back({ glm::normalize(glm::vec3(-0.6f, -0.8f, -0.5f)), { 1.0f, 0.98f, 0.95f }, 2.6f });
        lights.push_back({ glm::normalize(glm::vec3(0.7f, -0.5f, -0.5f)), { 0.85f, 0.90f, 1.0f }, 1.2f });
        lights.push_back({ glm::normalize(glm::vec3(0.3f, -0.7f, 0.8f)), { 0.95f, 0.98f, 1.0f }, 1.5f });

        bool wasWireframe = Renderer3D::IsWireframeMode();
        bool wasUnlit = Renderer3D::IsUnlit();
        if (wasWireframe) Renderer3D::SetWireframeMode(false);
        if (wasUnlit) Renderer3D::SetUnlit(false);

        if (m_ViewMode == EAnimViewportViewMode::Wireframe) {
            Renderer3D::SetWireframeMode(true);
        } else if (m_ViewMode == EAnimViewportViewMode::Unlit) {
            Renderer3D::SetUnlit(true);
        }

        Renderer3D::SetTonemapOutput(true);
        Renderer3D::BeginScene(view, proj, proj, lights);

        // 1. Procedural Ground Grid with reflections/shadows
        if (m_ShowGrid) {
            Renderer3D::DrawGrid();
        }

        // 2. Render Skeleton Bone Debug Lines
        if (m_ShowBones && m_Skeleton) {
            TraverseAndDrawBone(m_Skeleton->RootNode, glm::mat4(1.0f));
        }

        Renderer3D::EndScene();

        if (wasWireframe) Renderer3D::SetWireframeMode(true);
        if (wasUnlit) Renderer3D::SetUnlit(true);

        fb->Unbind();
    }

    Engivix::UI::FReply AnimViewportClient::OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton ||
            mouseEvent.button == Engivix::UI::EKeys::RightMouseButton ||
            mouseEvent.button == Engivix::UI::EKeys::MiddleMouseButton)
        {
            m_IsDragging = true;
            m_LastMousePos = mouseEvent.position;
            m_DragButton = (mouseEvent.button == Engivix::UI::EKeys::LeftMouseButton) ? 0 :
                           (mouseEvent.button == Engivix::UI::EKeys::RightMouseButton) ? 1 : 2;
            return Engivix::UI::FReply::Handled();
        }
        return Engivix::UI::FReply::Unhandled();
    }

    Engivix::UI::FReply AnimViewportClient::OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (m_IsDragging) {
            m_IsDragging = false;
            m_DragButton = -1;
            return Engivix::UI::FReply::Handled();
        }
        return Engivix::UI::FReply::Unhandled();
    }

    void AnimViewportClient::OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) {
        if (!m_IsDragging) return;

        glm::vec2 delta = mouseEvent.position - m_LastMousePos;
        m_LastMousePos = mouseEvent.position;

        if (m_DragButton == 0) {
            // LMB: Orbit around character focal point (Yaw & Pitch)
            float yaw = m_Camera.GetYaw() - delta.x * 0.008f;
            float pitch = glm::clamp(m_Camera.GetPitch() + delta.y * 0.008f, -1.45f, 1.45f);
            m_Camera.SetYaw(yaw);
            m_Camera.SetPitch(pitch);
        } else if (m_DragButton == 1) {
            // RMB: Smooth Zoom / Dolly distance
            float newDist = glm::clamp(m_Camera.GetDistance() + delta.y * 0.02f, 0.5f, 30.0f);
            m_Camera.SetDistance(newDist);
        } else if (m_DragButton == 2) {
            // MMB: Pan camera focal point in camera plane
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

    Engivix::UI::FReply AnimViewportClient::OnMouseWheel(float delta) {
        float newDist = glm::clamp(m_Camera.GetDistance() - delta * 0.35f, 0.5f, 30.0f);
        m_Camera.SetDistance(newDist);
        return Engivix::UI::FReply::Handled();
    }

    bool AnimViewportClient::CaptureFrame(std::vector<uint8_t>& outPixels, uint32_t& outWidth, uint32_t& outHeight) {
        return false;
    }

    bool AnimViewportClient::CaptureFrameToPNG(const std::string& outputPath) {
        std::vector<uint8_t> pixels;
        uint32_t width = 0, height = 0;
        if (!CaptureFrame(pixels, width, height)) return false;
        if (pixels.empty() || width == 0 || height == 0) return false;

        std::filesystem::path p(outputPath);
        std::error_code ec;
        std::filesystem::create_directories(p.parent_path(), ec);

        std::vector<uint8_t> finalPixels(width * height * 4);
        for (uint32_t y = 0; y < height; ++y) {
            std::memcpy(&finalPixels[y * width * 4], &pixels[(height - 1 - y) * width * 4], width * 4);
        }
        for (size_t i = 3; i < finalPixels.size(); i += 4) {
            finalPixels[i] = 255;
        }

        int res = stbi_write_png(outputPath.c_str(), static_cast<int>(width), static_cast<int>(height), 4, finalPixels.data(), static_cast<int>(width * 4));
        return res != 0;
    }

} // namespace Engivix
