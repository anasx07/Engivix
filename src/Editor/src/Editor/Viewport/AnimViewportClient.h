#pragma once

#include "Engivix/Core.h"

#include "IViewportClient.h"
#include "Editor/EditorCamera.h"
#include "Engivix/Core/AssetManager.h"
#include "Engivix/Animation/SkeletalAnimation.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Framebuffer.h"
#include <glm/glm.hpp>
#include <string>
#include <memory>
#include <vector>

namespace Engivix {

    class SViewportWidget;

    enum class EAnimViewportViewMode {
        Lit,
        Unlit,
        Wireframe
    };

    class ENG_EDITOR_CORE_API AnimViewportClient : public IViewportClient {
    public:
        AnimViewportClient();
        ~AnimViewportClient() override = default;

        // Viewport Widget & Framebuffer
        void SetViewportWidget(WeakRef<SViewportWidget> widget) override { m_ViewportWidget = widget; }
        void SetExplicitFramebuffer(std::shared_ptr<Framebuffer> fb) { m_ExplicitFramebuffer = fb; }
        std::shared_ptr<Framebuffer> GetExplicitFramebuffer() const { return m_ExplicitFramebuffer; }

        // Lifecycle
        void OnTick(float deltaTime) override;
        void OnRender() override;
        void OnViewportResized(uint32_t width, uint32_t height) override;

        // Interactive Orbit Camera Controls
        Engivix::UI::FReply OnMouseButtonDown(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        Engivix::UI::FReply OnMouseButtonUp(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        void OnMouseMove(const Engivix::UI::Geometry& myGeometry, const Engivix::UI::FMouseEvent& mouseEvent) override;
        Engivix::UI::FReply OnMouseWheel(float delta) override;

        void ResetCamera();
        EditorCamera& GetCamera() { return m_Camera; }
        const EditorCamera& GetCamera() const { return m_Camera; }

        // View Mode: Lit, Unlit, Wireframe
        void SetViewMode(EAnimViewportViewMode mode) { m_ViewMode = mode; }
        EAnimViewportViewMode GetViewMode() const { return m_ViewMode; }

        // Grid
        void SetShowGrid(bool show) { m_ShowGrid = show; }
        bool IsShowGrid() const { return m_ShowGrid; }

        // Skeleton Bone Debug Lines
        void SetShowBones(bool show) { m_ShowBones = show; }
        bool IsShowBones() const { return m_ShowBones; }
        void SetHighlightedBone(const std::string& boneName) { m_HighlightedBone = boneName; }
        const std::string& GetHighlightedBone() const { return m_HighlightedBone; }

        // Transport Controls
        void Play();
        void Pause();
        bool IsPlaying() const;
        void SetTime(float t);
        float GetTime() const;
        float GetDuration() const;
        void SetPlaybackSpeed(float speed);
        float GetPlaybackSpeed() const;
        void SetLoop(bool loop);
        bool IsLooping() const;

        // Frame / Step Controls
        void StepFrame(int frameDelta);
        uint32_t GetCurrentFrame() const;
        uint32_t GetTotalFrames() const;
        float GetFPS() const;

        // Animation Clip & Rig Loading
        bool LoadAnimationClip(const std::string& animPath);
        void SetAnimationClip(Ref<AnimationClip> clip);
        Ref<AnimationClip> GetCurrentClip() const { return m_CurrentClip; }

        Ref<Animator> GetAnimator() const { return m_Animator; }
        Ref<Skeleton> GetSkeleton() const { return m_Skeleton; }

        void SetBackgroundColor(const glm::vec4& color) { m_BgColor = color; }
        const glm::vec4& GetBackgroundColor() const { return m_BgColor; }

        // Build default procedural humanoid skeleton rig if no animation loaded
        void BuildDefaultHumanoidRig();

        // Screen / Viewport Frame Capture
        bool CaptureFrame(std::vector<uint8_t>& outPixels, uint32_t& outWidth, uint32_t& outHeight);
        bool CaptureFrameToPNG(const std::string& outputPath);

    private:
        void TraverseAndDrawBone(const SkeletonNode& node, const glm::mat4& parentTransform);

    private:
        WeakRef<SViewportWidget> m_ViewportWidget;
        std::shared_ptr<Framebuffer> m_ExplicitFramebuffer;
        EditorCamera m_Camera;

        EAnimViewportViewMode m_ViewMode = EAnimViewportViewMode::Lit;
        bool m_ShowGrid = true;
        bool m_ShowBones = true;
        std::string m_HighlightedBone = "";
        glm::vec4 m_BgColor{ 0.13f, 0.14f, 0.16f, 1.0f };

        // Internal preview scene animation components
        Ref<Animator> m_Animator;
        Ref<Skeleton> m_Skeleton;
        Ref<AnimationClip> m_CurrentClip;
        std::string m_CurrentAnimPath;

        // Transport state
        float m_CurrentTime = 0.0f;
        float m_PlaybackSpeed = 1.0f;
        bool m_IsPlaying = true;
        bool m_IsLooping = true;
        float m_FPS = 30.0f;

        // Mouse Drag / Orbit
        bool m_IsDragging = false;
        int m_DragButton = -1; // 0=LMB (orbit), 1=RMB (zoom), 2=MMB (pan)
        glm::vec2 m_LastMousePos{ 0.0f, 0.0f };
        float m_CameraDistance = 3.5f;
    };

} // namespace Engivix
