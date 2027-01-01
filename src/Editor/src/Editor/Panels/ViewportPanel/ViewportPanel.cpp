#include "EditorApp.h"
#include "ViewportPanel.h"
#include "Editor/EditorUI.h"
#include "Engivix/Application.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Editor/Viewport/LevelViewportClient.h"
#include "Editor/LevelViewport/Gizmo/Gizmo.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SOverlay.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Layout/SWidgetSwitcher.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Menu/SMenu.h"
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"
#include "EngivixUI/Runtime/Core/Context/UIApplication.h"
#include "EngivixUI/Runtime/Core/Utilities/UILogger.h"
#include "EngivixUI/Runtime/Input/InputRouter.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Scene/SceneState.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Framebuffer.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "Engivix/Core/ScalabilityManager.h"
#include "Editor/Panels/ProjectSettingsPanel/ProjectSettingsPanel.h"
#include "Engivix/Navigation/NavMeshManager.h"
#include "EngivixUI/Runtime/Widgets/Visual/SImage.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Engivix/Renderer/NVRHI/NVRHIViewport.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include <chrono>
#include "Engivix/Renderer/GPUProfiler.h"
#include <filesystem>
#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
    #ifndef NOMINMAX
        #define NOMINMAX
    #endif
    #include <windows.h>
#endif

namespace Engivix {

    Ref<Engivix::UI::SButton> ViewportPanel::s_PlayButton;
    Ref<Engivix::UI::SButton> ViewportPanel::s_ChevronButton;
    Ref<Engivix::UI::SButton> ViewportPanel::s_StopButton;
    Ref<Engivix::UI::SImage> ViewportPanel::s_MiniPreviewImage;
    Ref<Engivix::UI::SBorder> ViewportPanel::s_MiniPreviewBorder;
    Ref<Engivix::UI::STextBlock> ViewportPanel::s_MiniPreviewTitle;
    Ref<Engivix::UI::STextBlock> ViewportPanel::s_MiniPreviewBadgeText;
    Ref<Engivix::UI::SBorder> ViewportPanel::s_PlayModeBorder;
    Ref<Engivix::UI::SBorder> ViewportPanel::s_PlayModeBadge;
    Ref<Engivix::UI::SButton> ViewportPanel::s_KeepEntityButton;
    bool ViewportPanel::s_ShowGPUStatsOverlay = false;
    Ref<Engivix::UI::SWidget> ViewportPanel::s_GPUStatsOverlay;

    Ref<Engivix::UI::SWidget> ViewportPanel::BuildGPUStatsOverlay(EditorUI* editor) {
        using namespace Engivix::UI;

        auto makeRow = [](const std::string& icon, const glm::vec4& iconColor, const TAttribute<std::string>& textAttr, const glm::vec4& textColor = glm::vec4(0.92f, 0.93f, 0.95f, 1.0f)) {
            return SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[ Icon(icon).iconSize(11).color(iconColor) ]
                + hSlot().fill().vCenter()[ SNew(STextBlock).text(textAttr).fontSize(10).color(textColor) ];
        };

        // 1. Backend & Mode Header
        auto headerRow = SNew(SHorizontalBox).spacing(6).vCenter()
            + hSlot().autoWidth().vCenter()[
                Icon("cpu").iconSize(13).color(glm::vec4(0.25f, 0.80f, 0.98f, 1.0f))
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(STextBlock).text("GPU Profiler & Stats").bold().fontSize(11).color(glm::vec4(0.96f, 0.96f, 0.98f, 1.0f))
            ]
            + hSlot().fill().vCenter()[
                SNew(SSpacer)
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SBorder)
                    .backgroundColor(glm::vec4(0.12f, 0.35f, 0.65f, 0.85f))
                    .cornerRadius(3.0f)
                    .padding(4.0f, 1.0f)[
                        SNew(STextBlock).text(TAttribute<std::string>([editor]() {
                            if (!editor->GetState().UseNVRHIViewport) return "OpenGL";
                            switch (editor->GetState().ActiveRHIBackend) {
                                case NVRHIBackend::D3D12: return "D3D12";
                                case NVRHIBackend::D3D11: return "D3D11";
                                case NVRHIBackend::Vulkan: return "Vulkan";
                                default: return "NVRHI";
                            }
                        })).fontSize(9).bold().color(glm::vec4(0.95f, 0.95f, 1.0f, 1.0f))
                    ]
            ]
            + hSlot().autoWidth().vCenter()[
                SNew(SButton)
                    .padding(4, 2)
                    .cornerRadius(3.0f)
                    .color(glm::vec4(0.20f, 0.22f, 0.26f, 0.70f))
                    .tooltip("Close GPU Stats Overlay (Re-open with [Stats] in toolbar)")
                    .onClicked([]() {
                        s_ShowGPUStatsOverlay = false;
                        if (s_GPUStatsOverlay) {
                            s_GPUStatsOverlay->setVisibility(Engivix::UI::EVisibility::Collapsed);
                        }
                    })
                    [ Icon("x").iconSize(10).color(glm::vec4(0.8f, 0.8f, 0.8f, 1.0f)) ]
            ];

        struct VpPerfSmoother {
            std::chrono::steady_clock::time_point LastUpdate{};
            float AccumGpuMs = 0.0f;
            float AccumFrameMs = 0.0f;
            uint32_t SampleCount = 0;
            float DisplayGpuMs = 0.0f;
            float DisplayFrameMs = 16.6f;
            float DisplayFps = 60.0f;
            std::string Text = "GPU: 0.00 ms | Frame: 16.6 ms (60 FPS)";

            void Update(EditorUI* editor) {
                auto now = std::chrono::steady_clock::now();
                if (SampleCount == 0 && DisplayGpuMs <= 0.001f) {
                    LastUpdate = now;
                }

                const FrameStats fs = GPUProfiler::Get().GetFrameStats();
                const float curFrame = (fs.FrameMs > 0.001f) ? fs.FrameMs : 16.6f;
                const float passSumMs = GPUProfiler::Get().GetTotalGPUTimeMs();
                float curGpu = (passSumMs > 0.001f) ? passSumMs : fs.GPUMs;
                if (editor && editor->GetState().UseNVRHIViewport && editor->GetState().NvrhiSceneRenderer) {
                    const auto& s = editor->GetState().NvrhiSceneRenderer->GetStats();
                    // Guard against cross-frame D3D12 timer query queue-overlap spikes exceeding real wall-clock frame time
                    if (s.gpuTimeMs > 0.001f && s.gpuTimeMs <= curFrame * 1.05f) {
                        curGpu = s.gpuTimeMs;
                    }
                }

                AccumGpuMs += curGpu;
                AccumFrameMs += curFrame;
                SampleCount++;

                float elapsed = std::chrono::duration<float>(now - LastUpdate).count();
                if (elapsed >= 0.35f || Text.find("0.00 ms") != std::string::npos) {
                    float avgGpu = (SampleCount > 0) ? (AccumGpuMs / SampleCount) : curGpu;
                    float avgFrame = (SampleCount > 0) ? (AccumFrameMs / SampleCount) : curFrame;

                    if (DisplayGpuMs <= 0.001f) {
                        DisplayGpuMs = avgGpu;
                        DisplayFrameMs = avgFrame;
                    } else {
                        DisplayGpuMs = DisplayGpuMs * 0.4f + avgGpu * 0.6f;
                        DisplayFrameMs = DisplayFrameMs * 0.4f + avgFrame * 0.6f;
                    }
                    DisplayFps = (DisplayFrameMs > 0.001f) ? (1000.0f / DisplayFrameMs) : 60.0f;

                    char buf[160];
                    snprintf(buf, sizeof(buf), "Frame: %.1f ms (%.0f FPS) | Game: %.1f UI: %.1f GPU: %.2f ms",
                             DisplayFrameMs, DisplayFps, fs.GameMs, fs.RenderUIMs, DisplayGpuMs);
                    Text = buf;

                    LastUpdate = now;
                    AccumGpuMs = 0.0f;
                    AccumFrameMs = 0.0f;
                    SampleCount = 0;
                }
            }
        };

        auto vpSmoother = std::make_shared<VpPerfSmoother>();

        // 2. Performance Line: Total GPU Time & FPS
        auto perfRow = makeRow("zap", glm::vec4(0.98f, 0.82f, 0.20f, 1.0f), TAttribute<std::string>([editor, vpSmoother]() {
            vpSmoother->Update(editor);
            return vpSmoother->Text;
        }), glm::vec4(0.98f, 0.85f, 0.35f, 1.0f));

        // 3. Visible Instances Line
        auto instRow = makeRow("layers", glm::vec4(0.25f, 0.85f, 0.65f, 1.0f), TAttribute<std::string>([editor]() {
            uint32_t total = 0, culled = 0;
            if (editor->GetState().UseNVRHIViewport && editor->GetState().NvrhiSceneRenderer) {
                const auto& s = editor->GetState().NvrhiSceneRenderer->GetStats();
                total = s.instances;
                culled = s.culledInstances;
            } else {
                auto r3d = Renderer3D::GetStats();
                total = r3d.Instances;
            }
            uint32_t visible = (total >= culled) ? (total - culled) : 0;
            float pct = total > 0 ? (float(visible) / float(total) * 100.0f) : 100.0f;
            char buf[96];
            snprintf(buf, sizeof(buf), "Instances: %u / %u (%.1f%% Visible)", visible, total, pct);
            return std::string(buf);
        }));

        // 4. Culled Instances Breakdown Line (Frustum vs Hi-Z)
        auto cullRow = makeRow("eye-off", glm::vec4(0.95f, 0.50f, 0.25f, 1.0f), TAttribute<std::string>([editor]() {
            uint32_t culled = 0, frustum = 0, hiZ = 0;
            if (editor->GetState().UseNVRHIViewport && editor->GetState().NvrhiSceneRenderer) {
                const auto& s = editor->GetState().NvrhiSceneRenderer->GetStats();
                culled = s.culledInstances;
                frustum = s.frustumCulled;
                hiZ = s.hiZCulled;
            }
            char buf[110];
            snprintf(buf, sizeof(buf), "Culled: %u (Frustum: %u | Hi-Z: %u)", culled, frustum, hiZ);
            return std::string(buf);
        }));

        // 5. Draw Calls & Triangles
        auto geomRow = makeRow("box", glm::vec4(0.65f, 0.65f, 0.95f, 1.0f), TAttribute<std::string>([editor]() {
            uint32_t dc = 0, tris = 0;
            if (editor->GetState().UseNVRHIViewport && editor->GetState().NvrhiSceneRenderer) {
                const auto& s = editor->GetState().NvrhiSceneRenderer->GetStats();
                dc = s.drawCalls;
                tris = s.triangles;
            } else {
                auto r3d = Renderer3D::GetStats();
                dc = r3d.DrawCalls;
                tris = 0;
            }
            char buf[96];
            if (tris >= 1000) {
                snprintf(buf, sizeof(buf), "Draw Calls: %u | Tris: %.1fk", dc, float(tris) / 1000.0f);
            } else {
                snprintf(buf, sizeof(buf), "Draw Calls: %u | Tris: %u", dc, tris);
            }
            return std::string(buf);
        }));

        // 6. GPU Particles Row
        auto particleRow = makeRow("zap", glm::vec4(1.0f, 0.70f, 0.25f, 1.0f), TAttribute<std::string>([editor]() {
            uint32_t count = 0;
            if (editor->GetState().UseNVRHIViewport && editor->GetState().NvrhiSceneRenderer) {
                count = editor->GetState().NvrhiSceneRenderer->GetStats().activeParticles;
            }
            char buf[96];
            if (count >= 1000) {
                snprintf(buf, sizeof(buf), "Particles: %.1fk (Depth Collision)", float(count) / 1000.0f);
            } else {
                snprintf(buf, sizeof(buf), "Particles: %u (Depth Collision)", count);
            }
            return std::string(buf);
        }));

        // 7. GPU Passes Breakdown Row
        auto passRow = makeRow("clock", glm::vec4(0.40f, 0.75f, 0.95f, 1.0f), TAttribute<std::string>([]() {
            auto passes = GPUProfiler::Get().GetPasses();
            if (passes.empty()) {
                return std::string("Passes: GBuffer, Shadows, Lighting, Post");
            }
            std::string text = "Passes: ";
            for (size_t i = 0; i < passes.size() && i < 4; ++i) {
                if (i > 0) text += " | ";
                char pbuf[48];
                snprintf(pbuf, sizeof(pbuf), "%s: %.1fms", passes[i].Name.c_str(), passes[i].SmoothTimeMs > 0.0f ? passes[i].SmoothTimeMs : passes[i].TimeMs);
                text += pbuf;
            }
            return text;
        }), glm::vec4(0.75f, 0.85f, 0.92f, 0.90f));

        auto divider = SNew(SBox).h(1.0f).hFill()[
            SNew(SBorder).backgroundColor(glm::vec4(0.20f, 0.28f, 0.38f, 0.65f)).padding(0.0f)
        ];

        return SNew(SBox)
            .widthOverride(305.0f)
            .visibility(s_ShowGPUStatsOverlay ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Collapsed)[
                SNew(SBorder)
                    .backgroundColor(glm::vec4(0.04f, 0.06f, 0.09f, 0.88f))
                    .borderColor(glm::vec4(0.18f, 0.32f, 0.50f, 0.75f))
                    .borderThickness(1.2f)
                    .cornerRadius(6.0f)
                    .padding(10.0f, 8.0f)[
                        SNew(SVerticalBox).spacing(5)
                        + vSlot().autoHeight()[ headerRow ]
                        + vSlot().autoHeight().padding(0, 2)[ divider ]
                        + vSlot().autoHeight()[ perfRow ]
                        + vSlot().autoHeight()[ instRow ]
                        + vSlot().autoHeight()[ cullRow ]
                        + vSlot().autoHeight()[ geomRow ]
                        + vSlot().autoHeight()[ particleRow ]
                        + vSlot().autoHeight()[ passRow ]
                    ]
            ];
    }

    void ViewportPanel::UpdateVisibility() {
        bool isPlaying = Application::Get().GetSceneState() == SceneState::Play;
        bool isEditing = Application::Get().GetSceneState() == SceneState::Edit;

        if (s_PlayButton) {
            s_PlayButton->setVisibility(isPlaying ? Engivix::UI::EVisibility::Collapsed : Engivix::UI::EVisibility::Visible);
        }
        if (s_ChevronButton) {
            s_ChevronButton->setVisibility(isPlaying ? Engivix::UI::EVisibility::Collapsed : Engivix::UI::EVisibility::Visible);
        }
        if (s_StopButton) {
            s_StopButton->setVisibility(isEditing ? Engivix::UI::EVisibility::Collapsed : Engivix::UI::EVisibility::Visible);
        }
        if (s_PlayModeBorder) {
            s_PlayModeBorder->setVisibility(isPlaying ? Engivix::UI::EVisibility::SelfHitTestInvisible : Engivix::UI::EVisibility::Collapsed);
        }
        if (s_PlayModeBadge) {
            s_PlayModeBadge->setVisibility(isPlaying ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Collapsed);
        }

        auto& editorUI = static_cast<EditorApp&>(Application::Get()).GetEditorUI();
        auto& state = editorUI.GetState();
        if (!state.UseNVRHIViewport) {
            bool showPreview = false;
            auto scene = Application::Get().GetActiveScene();
            if (state.Selection && scene) {
                entt::entity selID = state.Selection->GetPrimary();
                if (selID != static_cast<entt::entity>(entt::null)) {
                    Entity selEntity{ selID, scene.get() };
                    if (selEntity.HasComponent<CameraComponent>()) {
                        showPreview = selEntity.GetComponent<CameraComponent>().ShowMiniPreview;
                    }
                }
            }
            if (s_MiniPreviewImage) {
                s_MiniPreviewImage->setVisibility(showPreview ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Collapsed);
            }
            if (s_MiniPreviewBorder) {
                s_MiniPreviewBorder->setVisibility(showPreview ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Collapsed);
            }
            if (state.CameraPreviewFramebuffer && showPreview) {
                s_MiniPreviewImage->texture(state.CameraPreviewFramebuffer->GetColorAttachmentRendererID());
            }
        }
    }

    void ViewportPanel::UpdateCameraPreview(bool show, void* textureHandle, const std::string& cameraName, const std::string& aspectLabel) {
        if (!s_MiniPreviewBorder) return;

        if (!show || !textureHandle) {
            s_MiniPreviewBorder->setVisibility(Engivix::UI::EVisibility::Collapsed);
            return;
        }

        s_MiniPreviewBorder->setVisibility(Engivix::UI::EVisibility::Visible);

        if (s_MiniPreviewImage) {
            s_MiniPreviewImage->texture(reinterpret_cast<Engivix::UI::TextureHandle>(textureHandle));
            s_MiniPreviewImage->uvRect(glm::vec4{0.0f, 0.0f, 1.0f, 1.0f});
            s_MiniPreviewImage->setVisibility(Engivix::UI::EVisibility::Visible);
        }

        if (s_MiniPreviewTitle && !cameraName.empty()) {
            s_MiniPreviewTitle->text(cameraName);
        }

        if (s_MiniPreviewBadgeText && !aspectLabel.empty()) {
            s_MiniPreviewBadgeText->text(aspectLabel);
        }
    }

    Ref<Engivix::UI::SWidget> ViewportPanel::Build(EditorUI* editor, const std::string& activeLevelPath) {
        using namespace Engivix::UI;
        ENG_CORE_INFO("[TRACE] ViewportPanel::Build start");
        auto& state = editor->GetState();

        ENG_CORE_INFO("[TRACE] Viewport title and camera pos");
        const std::string initialLevelTitle = !activeLevelPath.empty()
            ? std::filesystem::path(activeLevelPath).stem().string()
            : ((Application::HasInstance() && Application::Get().GetActiveScene() != nullptr) ? "Untitled*" : "No Level Loaded");
        auto viewportTitle = SNew(STextBlock).text(initialLevelTitle)
                             .fontSize(10).bold().color(glm::vec4(0.85f, 0.85f, 0.88f, 1.0f));
        state.ViewportTitle = viewportTitle;

        auto cameraPosText = SNew(STextBlock).text(TAttribute<std::string>([editor](){
            if (Application::Get().GetSceneState() == SceneState::Play) {
                auto activeScene = Application::Get().GetActiveScene();
                if (activeScene && activeScene->HasPrimaryCamera()) {
                    glm::vec3 camPos = glm::vec3(glm::inverse(activeScene->GetViewMatrix())[3]);
                    char buf[64];
                    snprintf(buf, sizeof(buf), " [Camera: (%.1f, %.1f, %.1f)]", camPos.x, camPos.y, camPos.z);
                    return std::string(buf);
                }
                return std::string(" [Play View]");
            }
            auto pos = editor->GetState().Camera.GetPosition();
            char buf[64];
            snprintf(buf, sizeof(buf), " (%.1f, %.1f, %.1f)", pos.x, pos.y, pos.z);
            return std::string(buf);
        })).fontSize(10).color(glm::vec4(0.65f, 0.65f, 0.70f, 1.0f));

        ENG_CORE_INFO("[TRACE] Checking Framebuffer pointers: state.Framebuffer is {}", (state.Framebuffer ? "VALID" : "NULL"));
        // Ensure other sub-framebuffers exist before creating widgets
        if (!state.TopFramebuffer) {
            ENG_CORE_INFO("[TRACE] Creating sub-framebuffers");
            FramebufferSpecification spec = state.Framebuffer->GetSpecification();
            state.TopFramebuffer = Framebuffer::Create(spec);
            state.FrontFramebuffer = Framebuffer::Create(spec);
            state.SideFramebuffer = Framebuffer::Create(spec);
        }

        ENG_CORE_INFO("[TRACE] Creating Perspective Viewport");
        auto perspClient = std::make_shared<LevelViewportClient>(state.Selection);
        perspClient->SetType(ViewportType::Perspective);
        auto perspViewportBuilder = SNew(SViewportWidget, perspClient, state.Framebuffer);
        Ref<SViewportWidget> perspViewport = perspViewportBuilder.widget;
        perspClient->SetViewportWidget(perspViewport);
        state.Viewport = perspViewport;
        if (state.UseNVRHIViewport && state.NvrhiViewport) {
            perspViewport->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
        }

        // Dedicated widget instance for Split Grid so perspViewport is never double-parented/stolen by SWidgetSwitcher
        auto perspSplitViewportBuilder = SNew(SViewportWidget, perspClient, state.Framebuffer);
        Ref<SViewportWidget> perspSplitViewport = perspSplitViewportBuilder.widget;
        if (state.UseNVRHIViewport && state.NvrhiViewport) {
            perspSplitViewport->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(state.NvrhiViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
        }

        ENG_CORE_INFO("[TRACE] Creating Top Viewport");
        auto topClient = std::make_shared<LevelViewportClient>(state.Selection);
        topClient->SetType(ViewportType::Top);
        auto topViewportBuilder = SNew(SViewportWidget, topClient, state.TopFramebuffer);
        Ref<SViewportWidget> topViewport = topViewportBuilder.widget;
        topClient->SetViewportWidget(topViewport);
        state.TopViewport = topViewport;

        ENG_CORE_INFO("[TRACE] Creating Front Viewport");
        auto frontClient = std::make_shared<LevelViewportClient>(state.Selection);
        frontClient->SetType(ViewportType::Front);
        auto frontViewportBuilder = SNew(SViewportWidget, frontClient, state.FrontFramebuffer);
        Ref<SViewportWidget> frontViewport = frontViewportBuilder.widget;
        frontClient->SetViewportWidget(frontViewport);
        state.FrontViewport = frontViewport;

        ENG_CORE_INFO("[TRACE] Creating Side Viewport");
        auto sideClient = std::make_shared<LevelViewportClient>(state.Selection);
        sideClient->SetType(ViewportType::Side);
        auto sideViewportBuilder = SNew(SViewportWidget, sideClient, state.SideFramebuffer);
        Ref<SViewportWidget> sideViewport = sideViewportBuilder.widget;
        sideClient->SetViewportWidget(sideViewport);
        state.SideViewport = sideViewport;

        ENG_CORE_INFO("[TRACE] Viewport containers lambda setup");
        auto makeViewportContainer = [](Ref<SViewportWidget> vp, const std::string& name, bool alignRight, float topPad) {
            using namespace Engivix::UI;
            auto slot = alignRight
                ? oSlot().hRight().vTop().p(8.0f, topPad, 8.0f, 8.0f)
                : oSlot().hLeft().vTop().p(8.0f, topPad, 8.0f, 8.0f);
            return SNew(SBorder)
                .backgroundColor(glm::vec4{0.08f, 0.08f, 0.08f, 1.0f})
                .borderColor(glm::vec4{0.18f, 0.18f, 0.20f, 1.0f})
                .borderThickness(1.0f)
                .padding(0.0f)[
                    SNew(SOverlay)
                    + oSlot()[vp]
                    + slot[
                        SNew(SBorder)
                        .backgroundColor(glm::vec4{0.0f, 0.0f, 0.0f, 0.65f})
                        .cornerRadius(4.0f)
                        .padding(6.0f, 3.0f)[
                            SNew(STextBlock)
                            .text(name)
                            .fontSize(10)
                            .bold()
                            .color(glm::vec4{0.92f, 0.92f, 0.95f, 0.95f})
                        ]
                    ]
                ];
        };

        ENG_CORE_INFO("[TRACE] makeViewportContainer for perspViewport");
        auto perspContainer = makeViewportContainer(perspSplitViewport, "Perspective", false, 48.0f);
        ENG_CORE_INFO("[TRACE] makeViewportContainer for topViewport");
        auto topContainer = makeViewportContainer(topViewport, "Top", true, 48.0f);
        ENG_CORE_INFO("[TRACE] makeViewportContainer for frontViewport");
        auto frontContainer = makeViewportContainer(frontViewport, "Front", false, 8.0f);
        ENG_CORE_INFO("[TRACE] makeViewportContainer for sideViewport");
        auto sideContainer = makeViewportContainer(sideViewport, "Side", true, 8.0f);

        ENG_CORE_INFO("[TRACE] Creating gridLayout (Vertical/Horizontal box)");
        auto gridLayout = SNew(SVerticalBox)
            + vSlot().fill(1.0f)[
                SNew(SHorizontalBox)
                + hSlot().fill(1.0f)[perspContainer]
                + hSlot().fill(1.0f)[topContainer]
            ]
            + vSlot().fill(1.0f)[
                SNew(SHorizontalBox)
                + hSlot().fill(1.0f)[frontContainer]
                + hSlot().fill(1.0f)[sideContainer]
            ];

        auto switcher = SNew(SWidgetSwitcher);
        switcher->addChild(perspViewport);
        switcher->addChild(gridLayout);
        switcher->activeIndex(state.SplitLayout ? 1 : 0);

        ENG_CORE_INFO("[TRACE] Creating gizmo mode buttons");
        auto translateBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(TAttribute<glm::vec4>([editor]() {
                return editor->GetState().ActiveGizmoMode == Engivix::UI::GizmoMode::Translate 
                    ? glm::vec4(0.12f, 0.38f, 0.72f, 0.95f) 
                    : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .onClicked([editor](){
                editor->GetState().ActiveGizmoMode = Engivix::UI::GizmoMode::Translate;
                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            })
            [Engivix::UI::Icon("move").iconSize(14).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

        auto rotateBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(TAttribute<glm::vec4>([editor]() {
                return editor->GetState().ActiveGizmoMode == Engivix::UI::GizmoMode::Rotate 
                    ? glm::vec4(0.12f, 0.38f, 0.72f, 0.95f) 
                    : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .onClicked([editor](){
                editor->GetState().ActiveGizmoMode = Engivix::UI::GizmoMode::Rotate;
                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            })
            [Engivix::UI::Icon("rotate-cw").iconSize(14).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

        auto scaleBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(TAttribute<glm::vec4>([editor]() {
                return editor->GetState().ActiveGizmoMode == Engivix::UI::GizmoMode::Scale 
                    ? glm::vec4(0.12f, 0.38f, 0.72f, 0.95f) 
                    : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .onClicked([editor](){
                editor->GetState().ActiveGizmoMode = Engivix::UI::GizmoMode::Scale;
                if (auto vp = editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            })
            [Engivix::UI::Icon("maximize-2").iconSize(14).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

        ENG_CORE_INFO("[TRACE] Creating snapToggle button");
        auto snapToggle = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .tooltip("Toggle Grid Snapping (Move / Rotate / Scale)")
            .color(TAttribute<glm::vec4>([editor]() {
                if (auto vp = editor->GetState().Viewport.lock()) {
                    if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                        return client->isGridSnapping() ? glm::vec4(0.12f, 0.38f, 0.72f, 0.95f) : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
                    }
                }
                return glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .onClicked([editor](){
                if (auto vp = editor->GetState().Viewport.lock()) {
                    if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                        client->setGridSnapping(!client->isGridSnapping());
                    }
                }
            })
            [Engivix::UI::Icon("grid").iconSize(14).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

        auto floorGridToggle = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .tooltip("Toggle Viewport Floor Grid Visibility")
            .color(TAttribute<glm::vec4>([editor]() {
                return editor->GetState().ShowViewportGrid
                    ? glm::vec4(0.12f, 0.38f, 0.72f, 0.95f)
                    : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .onClicked([editor](){
                bool nextVisible = !editor->GetState().ShowViewportGrid;
                static_cast<EditorApp&>(Application::Get()).SetViewportGridVisible(nextVisible, true);
            })
            [
                SNew(SHorizontalBox).spacing(3).vCenter()
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("eye").iconSize(12).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Grid").fontSize(10).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))]
            ];

        auto snapValueBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .tooltip("Grid Snap Value (1cm .. 1000cm)")
            .onClickedWithSelf([editor](Ref<Engivix::UI::SButton> btn) {
                auto app = &Engivix::UI::UIApplication::get();

                auto setSnapSize = [editor](float size, const std::string& label) {
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                            client->setGridSnapSize(size);
                            client->setGridSnapping(true);
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    }
                    editor->ShowNotification("Grid Snap: " + label, 1);
                };

                auto snapMenu = BuildMenu([setSnapSize](FMenuBuilder& menu) {
                    menu.Item("1 cm (0.01)", [setSnapSize]() { setSnapSize(0.01f, "1 cm"); })
                        .Item("5 cm (0.05)", [setSnapSize]() { setSnapSize(0.05f, "5 cm"); })
                        .Item("10 cm (0.10)", [setSnapSize]() { setSnapSize(0.10f, "10 cm"); })
                        .Item("50 cm (0.50)", [setSnapSize]() { setSnapSize(0.50f, "50 cm"); })
                        .Item("100 cm / 1m (1.00)", [setSnapSize]() { setSnapSize(1.00f, "1 m"); })
                        .Item("500 cm / 5m (5.00)", [setSnapSize]() { setSnapSize(5.00f, "5 m"); })
                        .Item("1000 cm / 10m (10.00)", [setSnapSize]() { setSnapSize(10.00f, "10 m"); });
                });
                snapMenu->show(btn);
            })
            [
                SNew(SHorizontalBox).spacing(3).vCenter()
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text(TAttribute<std::string>([editor]() {
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                                float val = client->getGridSnapSize();
                                float cm = val * 100.0f;
                                if (cm >= 100.0f && std::abs(cm - std::round(cm / 100.0f) * 100.0f) < 0.01f) {
                                    return std::to_string((int)std::round(cm / 100.0f)) + "m";
                                }
                                return std::to_string((int)std::round(cm)) + "cm";
                            }
                        }
                        return std::string("50cm");
                    })).fontSize(10).bold().color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("chevron-down").iconSize(9).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))
                ]
            ];


        auto camSpeedBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .tooltip("Camera Speed: Click to adjust (1..8) or cycle")
            .onClickedWithSelf([editor](Ref<Engivix::UI::SButton> btn) {
                auto app = &Engivix::UI::UIApplication::get();

                auto setSpeed = [editor](float speed, int level) {
                    editor->GetState().Camera.SetSpeed(speed);
                    editor->ShowNotification("Camera Speed: " + std::to_string(level) + " (" + std::to_string((int)speed) + ")", 1);
                };

                auto camMenu = BuildMenu([setSpeed, editor](FMenuBuilder& menu) {
                    menu.Item("1 - Very Slow / Macro (1.0)", [setSpeed]() { setSpeed(1.0f, 1); })
                        .Item("2 - Slow / Close-up (2.5)", [setSpeed]() { setSpeed(2.5f, 2); })
                        .Item("3 - Moderate / Interior (5.0)", [setSpeed]() { setSpeed(5.0f, 3); })
                        .Item("4 - Default / Normal (10.0)", [setSpeed]() { setSpeed(10.0f, 4); })
                        .Item("5 - Fast / Exterior (20.0)", [setSpeed]() { setSpeed(20.0f, 5); })
                        .Item("6 - Very Fast / Wide (40.0)", [setSpeed]() { setSpeed(40.0f, 6); })
                        .Item("7 - High Speed / Landscape (75.0)", [setSpeed]() { setSpeed(75.0f, 7); })
                        .Item("8 - Maximum / Flight (150.0)", [setSpeed]() { setSpeed(150.0f, 8); })
                        .Separator()
                        .Item("Cycle Next Speed", [editor]() {
                            editor->GetState().Camera.CycleSpeed();
                            editor->ShowNotification("Camera Speed Cycled", 1);
                        }, "refresh-cw");
                });
                camMenu->show(btn);
            })
            [
                SNew(SHorizontalBox).spacing(3).vCenter()
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("camera").iconSize(13).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text(TAttribute<std::string>([editor]() {
                        float spd = editor->GetState().Camera.GetSpeed();
                        int lvl = 4;
                        if (spd <= 1.5f) lvl = 1;
                        else if (spd <= 3.5f) lvl = 2;
                        else if (spd <= 7.0f) lvl = 3;
                        else if (spd <= 14.0f) lvl = 4;
                        else if (spd <= 28.0f) lvl = 5;
                        else if (spd <= 55.0f) lvl = 6;
                        else if (spd <= 100.0f) lvl = 7;
                        else lvl = 8;
                        return std::to_string(lvl);
                    })).fontSize(10).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("chevron-down").iconSize(8).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))
                ]
            ];

        ENG_CORE_INFO("[TRACE] Creating spaceToggle button");
        auto spaceToggle = SNew(SButton)
            .padding(8, 4)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .onClicked([editor](){
                if (auto vp = editor->GetState().Viewport.lock()) {
                    if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                        client->setWorldSpace(!client->isWorldSpace());
                    }
                }
            })
            [SNew(STextBlock).text(TAttribute<std::string>([editor](){
                if (auto vp = editor->GetState().Viewport.lock()) {
                    if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                        return client->isWorldSpace() ? std::string("World") : std::string("Local");
                    }
                }
                return std::string("World");
            })).fontSize(10).bold().color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

        auto layoutToggle = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(TAttribute<glm::vec4>([editor]() {
                return editor->GetState().SplitLayout ? glm::vec4(0.12f, 0.38f, 0.72f, 0.95f) : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .onClicked([editor, switcher, perspSplitViewport]() mutable {
                bool nextSplit = !editor->GetState().SplitLayout;
                editor->GetState().SplitLayout = nextSplit;
                auto& st = editor->GetState();
                if (nextSplit && st.UseNVRHIViewport && st.NvrhiViewport && perspSplitViewport) {
                    perspSplitViewport->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(st.NvrhiViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                }
                switcher->activeIndex(nextSplit ? 1 : 0);
            })
            [Engivix::UI::Icon("layout-grid").iconSize(14).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];


        auto makeSeparator = []() -> Ref<Engivix::UI::SWidget> {
            return SNew(SBox)
                .w(1.0f)
                .h(16.0f)[
                    SNew(SBorder)
                        .backgroundColor(glm::vec4(0.25f, 0.25f, 0.28f, 0.75f))
                        .padding(0.0f)
                ];
        };

        auto playButtonStyle = Engivix::UI::FButtonStyle()
            .cornerRadius(0.0f)
            .cornerSpec(Engivix::UI::CornerSpec()
                .setTopLeft(Engivix::UI::CornerShape::Round, 4.0f)
                .setBottomLeft(Engivix::UI::CornerShape::Round, 4.0f)
                .setTopRight(Engivix::UI::CornerShape::Sharp, 0.0f)
                .setBottomRight(Engivix::UI::CornerShape::Sharp, 0.0f));

        auto chevronStyle = Engivix::UI::FButtonStyle()
            .cornerRadius(0.0f)
            .cornerSpec(Engivix::UI::CornerSpec()
                .setTopLeft(Engivix::UI::CornerShape::Sharp, 0.0f)
                .setBottomLeft(Engivix::UI::CornerShape::Sharp, 0.0f)
                .setTopRight(Engivix::UI::CornerShape::Round, 4.0f)
                .setBottomRight(Engivix::UI::CornerShape::Round, 4.0f));

        s_PlayButton = SNew(SButton).padding(16, 5)
            .text(TAttribute<std::string>([]() {
                return Application::Get().GetSceneState() == SceneState::Play ? "Simulating" : "Play";
            }))
            .style(playButtonStyle)
            .color(TAttribute<glm::vec4>([]() {
                return Application::Get().GetSceneState() == SceneState::Play ? glm::vec4(0.95f, 0.45f, 0.05f, 1.0f) : glm::vec4(0.15f, 0.55f, 0.22f, 1.0f);
            }))
            .onClicked([]() { Application::Get().OnScenePlay(); });

        s_ChevronButton = SNew(SButton).padding(6, 5)
            .style(chevronStyle)
            .color(TAttribute<glm::vec4>([]() {
                return Application::Get().GetSceneState() == SceneState::Play ? glm::vec4(0.85f, 0.40f, 0.05f, 1.0f) : glm::vec4(0.12f, 0.45f, 0.18f, 1.0f);
            }))
            [Engivix::UI::Icon("chevron-down").iconSize(12).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))];

        s_ChevronButton->onClickedWithSelf([](Ref<Engivix::UI::SButton> btn) {
            auto app = &Engivix::UI::UIApplication::get();

            auto playAction = []() { Application::Get().OnScenePlay(); };
            auto newWindowAction = []() { Engivix::UI::UILogger::info("Launching in New Window (Not Implemented)"); };
            auto simulateAction = []() { Engivix::UI::UILogger::info("Starting Simulation Mode (Not Implemented)"); };
            auto mobilePreviewAction = []() { Engivix::UI::UILogger::info("Launching Mobile Preview (Not Implemented)"); };
            auto standaloneAction = []() {
                auto& editorApp = static_cast<EditorApp&>(Application::Get());
                std::string projectPath = editorApp.GetProjectManager().GetActiveProjectPath();
                if (projectPath.empty()) {
                    Engivix::UI::UILogger::warn("Cannot launch Standalone Player: No project is currently loaded.");
                    return;
                }

                std::filesystem::path playerExe;

#ifdef _WIN32
                char currentExePath[MAX_PATH] = { 0 };
                if (GetModuleFileNameA(NULL, currentExePath, MAX_PATH) != 0) {
                    std::filesystem::path dir = std::filesystem::path(currentExePath).parent_path();
                    if (std::filesystem::exists(dir / "EngivixPlayer.exe")) {
                        playerExe = dir / "EngivixPlayer.exe";
                    }
                }
#endif

                if (playerExe.empty()) {
                    std::vector<std::string> searchPaths = {
                        "EngivixPlayer.exe",
                        "build/bin/Debug/EngivixPlayer.exe",
                        "build/bin/Release/EngivixPlayer.exe",
                        "bin/Debug/EngivixPlayer.exe",
                        "bin/Release/EngivixPlayer.exe"
                    };
                    for (const auto& p : searchPaths) {
                        if (std::filesystem::exists(p)) {
                            playerExe = std::filesystem::absolute(p);
                            break;
                        }
                    }
                }

                if (playerExe.empty()) {
                    Engivix::UI::UILogger::error("Standalone Player executable (EngivixPlayer) was not found!");
                    return;
                }

                Engivix::UI::UILogger::info("Launching Standalone Player for project: " + projectPath);

#ifdef _WIN32
                STARTUPINFOA si;
                PROCESS_INFORMATION pi;
                ZeroMemory(&si, sizeof(si));
                si.cb = sizeof(si);
                ZeroMemory(&pi, sizeof(pi));

                std::string cmd = "\"" + playerExe.string() + "\" --project \"" + projectPath + "\"";
                std::string workingDir = playerExe.parent_path().string();

                std::vector<char> cmdBuffer(cmd.begin(), cmd.end());
                cmdBuffer.push_back('\0');

                BOOL success = CreateProcessA(
                    playerExe.string().c_str(),
                    cmdBuffer.data(),
                    NULL,
                    NULL,
                    FALSE,
                    0,
                    NULL,
                    workingDir.c_str(),
                    &si,
                    &pi
                );

                if (success) {
                    CloseHandle(pi.hProcess);
                    CloseHandle(pi.hThread);
                    Engivix::UI::UILogger::info("Standalone Player launched successfully.");
                } else {
                    Engivix::UI::UILogger::error("Failed to launch Standalone Player. Error code: " + std::to_string(GetLastError()));
                }
#else
                std::string cmd = "\"" + playerExe.string() + "\" --project \"" + projectPath + "\" &";
                int res = system(cmd.c_str());
                (void)res;
#endif
            };

            auto playMenu = BuildMenu([&](FMenuBuilder& menu) {
                menu.Item("Play in Viewport", playAction, "play-filled")
                    .Separator()
                    .Item("Play in New Window", newWindowAction, "external-link")
                    .Item("Simulate", simulateAction, "gamepad-2")
                    .Item("Mobile Preview", mobilePreviewAction, "smartphone")
                    .Item("Standalone Game", standaloneAction, "terminal")
                    .Separator()
                    .Item("Test Staged Build", []() {
                        static_cast<EditorApp&>(Application::Get()).LaunchStagedBuild();
                    }, "rocket");
            });
            playMenu->show(btn);
        });

        s_StopButton = SNew(SButton).padding(16, 5)
            .cornerRadius(4.0f)
            .text(TAttribute<std::string>([]() {
                return Application::Get().GetSceneState() == SceneState::Play ? "Stop" : "Stopped";
            }))
            .color(TAttribute<glm::vec4>([]() {
                return Application::Get().GetSceneState() == SceneState::Play ? glm::vec4(0.82f, 0.22f, 0.22f, 1.0f) : glm::vec4(0.16f, 0.12f, 0.12f, 0.7f);
            }))
            .onClicked([]() {
                static_cast<EditorApp&>(Application::Get()).StopPlayModeWithConfirmation();
            });

        s_PlayModeBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.0f))
            .borderColor(glm::vec4(0.96f, 0.52f, 0.12f, 0.95f))
            .borderThickness(3.0f)
            .visibility(Engivix::UI::EVisibility::Collapsed);

        s_KeepEntityButton = SNew(SButton)
            .padding(8, 3)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.85f, 0.45f, 0.10f, 0.90f))
            .tooltip("Keep changes made to the selected entity during simulation (Ctrl+K)")
            .onClicked([]() {
                static_cast<EditorApp&>(Application::Get()).KeepSelectedSimulationChanges();
            })
            .content(
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[ Engivix::UI::Icon("save").iconSize(11).color(glm::vec4(1.0f)) ]
                + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Keep Entity").bold().fontSize(10).color(glm::vec4(1.0f)) ]
            );

        auto pauseBtn = SNew(SButton)
            .padding(8, 3)
            .cornerRadius(4.0f)
            .color(TAttribute<glm::vec4>([]() {
                auto scene = Application::Get().GetActiveScene();
                return (scene && scene->IsPaused())
                    ? glm::vec4(0.22f, 0.58f, 0.90f, 0.95f)
                    : glm::vec4(0.24f, 0.26f, 0.30f, 0.90f);
            }))
            .tooltip("Pause / Resume Play-In-Editor simulation")
            .onClicked([]() {
                if (auto scene = Application::Get().GetActiveScene()) {
                    scene->SetPaused(!scene->IsPaused());
                }
            })
            .content(
                SNew(STextBlock).text(TAttribute<std::string>([]() {
                    auto scene = Application::Get().GetActiveScene();
                    return (scene && scene->IsPaused()) ? "Resume" : "Pause";
                })).bold().fontSize(10).color(glm::vec4(1.0f))
            );

        auto stepBtn = SNew(SButton)
            .padding(8, 3)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.24f, 0.26f, 0.30f, 0.90f))
            .tooltip("Single-step simulation by one frame (1/60s)")
            .onClicked([]() {
                if (auto scene = Application::Get().GetActiveScene()) {
                    scene->SetPaused(false);
                    scene->UpdateRuntime(1.0f / 60.0f);
                    scene->SetPaused(true);
                }
            })
            .content(
                SNew(STextBlock).text("Step").bold().fontSize(10).color(glm::vec4(1.0f))
            );

        s_PlayModeBadge = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.10f, 0.92f))
            .borderColor(glm::vec4(0.96f, 0.52f, 0.12f, 0.90f))
            .borderThickness(1.5f)
            .cornerRadius(6.0f)
            .padding(8.0f, 3.0f)
            .visibility(Engivix::UI::EVisibility::Collapsed)
            [
                SNew(SHorizontalBox).spacing(8).vCenter()
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("gamepad-2").iconSize(14).color(glm::vec4(0.98f, 0.65f, 0.20f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock)
                        .text("PLAYING - ESC Stop | F8 Eject | Ctrl+K Keep")
                        .bold()
                        .fontSize(11)
                        .color(glm::vec4(0.95f, 0.95f, 0.96f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[ pauseBtn ]
                + hSlot().autoWidth().vCenter()[ stepBtn ]
                + hSlot().autoWidth().vCenter()[
                    s_KeepEntityButton
                ]
            ];

        auto centerPlayToolbar = SNew(SBorder)
            .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.88f))
            .borderColor(glm::vec4(0.20f, 0.20f, 0.24f, 0.85f))
            .borderThickness(1.0f)
            .cornerRadius(8.0f)
            .padding(4.0f, 3.0f)[
                SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[
                    SNew(SHorizontalBox).spacing(0)
                    + hSlot().autoWidth()[s_PlayButton]
                    + hSlot().autoWidth()[s_ChevronButton]
                ]
                + hSlot().autoWidth().vCenter()[s_StopButton]
            ];

        auto perspBtn = SNew(SButton)
            .padding(8, 4)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .text(TAttribute<std::string>([editor](){
                return editor->GetState().SplitLayout ? "Split Grid" : "Perspective";
            }))
            .onClicked([editor, switcher, perspSplitViewport]() mutable {
                bool nextSplit = !editor->GetState().SplitLayout;
                editor->GetState().SplitLayout = nextSplit;
                auto& st = editor->GetState();
                if (nextSplit && st.UseNVRHIViewport && st.NvrhiViewport && perspSplitViewport) {
                    perspSplitViewport->SetCustomTexture(reinterpret_cast<Engivix::UI::TextureHandle>(st.NvrhiViewport->GetColorTexture()), {0.0f, 0.0f, 1.0f, 1.0f});
                }
                switcher->activeIndex(nextSplit ? 1 : 0);
            });



        auto viewModeBtn = SNew(SButton)
            .padding(8, 4)
            .cornerRadius(4.0f)
            .color(TAttribute<glm::vec4>([]() {
                if (Renderer3D::IsShaderComplexityMode()) return glm::vec4(0.85f, 0.25f, 0.12f, 0.95f);
                if (Renderer3D::IsWireframeMode()) return glm::vec4(0.12f, 0.38f, 0.72f, 0.95f);
                if (Renderer3D::IsUnlit()) return glm::vec4(0.18f, 0.45f, 0.32f, 0.95f);
                return glm::vec4(0.14f, 0.14f, 0.17f, 0.85f);
            }))
            .tooltip("View Mode: Lit / Unlit / Wireframe / Shader Complexity")
            .onClickedWithSelf([editor](Ref<Engivix::UI::SButton> btn) {
                auto app = &Engivix::UI::UIApplication::get();

                auto setMode = [editor](const std::string& mode) {
                    if (mode == "Lit") {
                        Renderer3D::SetWireframeMode(false);
                        Renderer3D::SetUnlit(false);
                        Renderer3D::SetShaderComplexityMode(false);
                    } else if (mode == "Unlit") {
                        Renderer3D::SetWireframeMode(false);
                        Renderer3D::SetShaderComplexityMode(false);
                        Renderer3D::SetUnlit(true);
                    } else if (mode == "Wireframe") {
                        Renderer3D::SetUnlit(false);
                        Renderer3D::SetShaderComplexityMode(false);
                        Renderer3D::SetWireframeMode(true);
                    } else if (mode == "Complexity") {
                        Renderer3D::SetWireframeMode(false);
                        Renderer3D::SetUnlit(false);
                        Renderer3D::SetShaderComplexityMode(true);
                    }
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                    editor->ShowNotification("View Mode: " + mode, 1);
                };

                auto modeMenu = BuildMenu([setMode](FMenuBuilder& menu) {
                    menu.Item("Lit (PBR Shading & Shadows)", [setMode]() { setMode("Lit"); }, "sun")
                        .Item("Unlit (Base Color Albedo)", [setMode]() { setMode("Unlit"); }, "circle")
                        .Item("Wireframe (Mesh Edges)", [setMode]() { setMode("Wireframe"); }, "box")
                        .Item("Shader Complexity (Overdraw)", [setMode]() { setMode("Complexity"); }, "zap");
                });
                modeMenu->show(btn);
            })
            [
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text(TAttribute<std::string>([]() {
                        if (Renderer3D::IsShaderComplexityMode()) return "Complexity";
                        if (Renderer3D::IsWireframeMode()) return "Wireframe";
                        if (Renderer3D::IsUnlit()) return "Unlit";
                        return "Lit";
                    })).fontSize(10).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    Engivix::UI::Icon("chevron-down").iconSize(9).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))
                ]
            ];

        auto optionsMenuBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .tooltip("Viewport Options (Scalability, RHI Backend, GPU Stats)")
            .onClickedWithSelf([editor](Ref<Engivix::UI::SButton> btn) {
                auto app = &Engivix::UI::UIApplication::get();

                auto applyQuality = [editor](EQualityLevel level) {
                    auto& rpipe = ((Engivix::EditorApp&)Application::Get()).GetRenderPipeline();
                    ScalabilityManager::Get().ApplyQualityLevel(level, rpipe, Application::Get().GetActiveScene().get());
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                    editor->ShowNotification("Quality Scalability: " + ScalabilityManager::QualityLevelToString(level), 1);
                };

                auto switchRHI = [](NVRHIBackend backend) {
                    auto& app = static_cast<EditorApp&>(Application::Get());
                    app.SwitchRHIBackend(backend);
                };

                auto optMenu = BuildMenu([applyQuality, switchRHI, editor](FMenuBuilder& menu) {
                    menu.Submenu("Quality Scalability", [applyQuality](FMenuBuilder& qMenu) {
                        qMenu.Item("Low (Max FPS / Low-end)", [applyQuality]() { applyQuality(EQualityLevel::Low); }, "zap")
                             .Item("Medium (Balanced)", [applyQuality]() { applyQuality(EQualityLevel::Medium); }, "activity")
                             .Item("High (Recommended)", [applyQuality]() { applyQuality(EQualityLevel::High); }, "check-circle")
                             .Item("Epic (Rich Visuals)", [applyQuality]() { applyQuality(EQualityLevel::Epic); }, "award")
                             .Item("Cinematic (Maximum Fidelity)", [applyQuality]() { applyQuality(EQualityLevel::Cinematic); }, "film");
                    }, "sliders")
                    .Submenu("Rendering Backend (RHI)", [switchRHI](FMenuBuilder& rMenu) {
                        rMenu.Item("OpenGL (Standard Engine Backend)", [switchRHI]() { switchRHI(NVRHIBackend::None); }, "layers")
                             .Separator()
                             .Item("NVRHI: Direct3D 12 (Next-Gen DirectX)", [switchRHI]() { switchRHI(NVRHIBackend::D3D12); }, "cpu")
                             .Item("NVRHI: Direct3D 11 (Legacy DirectX)", [switchRHI]() { switchRHI(NVRHIBackend::D3D11); }, "zap")
                             .Item("NVRHI: Vulkan (Cross-Platform Modern)", [switchRHI]() { switchRHI(NVRHIBackend::Vulkan); }, "box");
                    }, "cpu")
                    .Submenu("Hardware Ray Tracing (DXR)", [editor](FMenuBuilder& rtMenu) {
                        auto renderer = editor->GetState().NvrhiSceneRenderer;
                        bool isSupported = renderer ? renderer->GetStats().rayTracingSupported : false;
                        bool rtEnabled = renderer ? renderer->IsRayTracingEnabled() : false;
                        bool rtShadows = renderer ? renderer->IsRayTracedShadowsEnabled() : false;
                        bool rtRefl = renderer ? renderer->IsRayTracedReflectionsEnabled() : false;

                        std::string statusStr = isSupported ? (rtEnabled ? "[ENABLED]" : "[DISABLED]") : "[NOT SUPPORTED]";
                        rtMenu.Item(std::string("Master Ray Tracing: ") + statusStr, [editor, renderer, isSupported]() {
                            if (!renderer || !isSupported) {
                                editor->ShowNotification("Ray Tracing requires Direct3D 12 / Vulkan & DXR GPU!", 2);
                                return;
                            }
                            bool newState = !renderer->IsRayTracingEnabled();
                            renderer->SetRayTracingEnabled(newState);
                            editor->ShowNotification(std::string("Ray Tracing: ") + (newState ? "Enabled" : "Disabled"), 1);
                        }, "cpu")
                        .Separator()
                        .Item(std::string("RT Soft Shadows: ") + (rtShadows ? "[ON]" : "[OFF]"), [editor, renderer, isSupported]() {
                            if (!renderer || !isSupported) return;
                            bool newState = !renderer->IsRayTracedShadowsEnabled();
                            renderer->SetRayTracedShadowsEnabled(newState);
                            editor->ShowNotification(std::string("RT Shadows: ") + (newState ? "Enabled (Ground-Truth Penumbra)" : "Disabled (CSM Cascades)"), 1);
                        }, "sun")
                        .Item(std::string("RT Reflections: ") + (rtRefl ? "[ON]" : "[OFF]"), [editor, renderer, isSupported]() {
                            if (!renderer || !isSupported) return;
                            bool newState = !renderer->IsRayTracedReflectionsEnabled();
                            renderer->SetRayTracedReflectionsEnabled(newState);
                            editor->ShowNotification(std::string("RT Reflections: ") + (newState ? "Enabled (BVH RayQuery)" : "Disabled (Screen-Space Only)"), 1);
                        }, "layers");
                    }, "sparkles")
                    .Item(std::string("Viewport Floor Grid: ") + (editor->GetState().ShowViewportGrid ? "[ON]" : "[OFF]"), [editor]() {
                        bool nextVisible = !editor->GetState().ShowViewportGrid;
                        static_cast<EditorApp&>(Application::Get()).SetViewportGridVisible(nextVisible, true);
                    }, "grid")
                    .Item("Toggle GPU Profiler & Stats Overlay", []() {
                        ViewportPanel::s_ShowGPUStatsOverlay = !ViewportPanel::s_ShowGPUStatsOverlay;
                        if (ViewportPanel::s_GPUStatsOverlay) {
                            ViewportPanel::s_GPUStatsOverlay->setVisibility(ViewportPanel::s_ShowGPUStatsOverlay ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Collapsed);
                        }
                    }, "activity")
                    .Item(std::string("VSync: ") + (NVRHIDeviceManager::Get().IsVSync() ? "[ON]" : "[OFF]"), [editor]() {
                        bool next = !NVRHIDeviceManager::Get().IsVSync();
                        NVRHIDeviceManager::Get().SetVSync(next);
                        if (editor) {
                            editor->ShowNotification(std::string("VSync: ") + (next ? "Enabled" : "Disabled (Tearing)"), 1);
                        }
                    }, "monitor")
                    .Item("Launch EngivixPlayer (Release)", [editor]() {
                        std::filesystem::path playerExe = std::filesystem::current_path() / "Release" / "EngivixPlayer.exe";
                        std::error_code ec;
                        if (!std::filesystem::exists(playerExe, ec)) {
                            playerExe = std::filesystem::path("build/bin/Release/EngivixPlayer.exe");
                        }
                        if (!std::filesystem::exists(playerExe, ec)) {
                            if (editor) {
                                editor->ShowNotification("Release player not found. Build target 'EngivixPlayer' in Release first.", 2);
                            }
                            return;
                        }
                        std::string cmd = "\"" + playerExe.string() + "\"";
                        if (editor && !editor->GetState().ProjectPath.empty()) {
                            cmd += " \"" + editor->GetState().ProjectPath + "\"";
                        }
#ifdef _WIN32
                        STARTUPINFOA si{};
                        si.cb = sizeof(si);
                        PROCESS_INFORMATION pi{};
                        if (CreateProcessA(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
                            CloseHandle(pi.hThread);
                            CloseHandle(pi.hProcess);
                            if (editor) editor->ShowNotification("Launched EngivixPlayer (Release).", 1);
                        } else if (editor) {
                            editor->ShowNotification("Failed to launch EngivixPlayer (Release).", 2);
                        }
#endif
                    }, "play")
                    .Separator()
                    .Item("Project Settings...", [editor]() {
                        EditorSettingsPanel::ShowInTab(editor);
                    }, "settings");
                });
                optMenu->show(btn);
            })
            [
                SNew(SHorizontalBox).spacing(3).vCenter()
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("sliders").iconSize(12).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Options").fontSize(10).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))]
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("chevron-down").iconSize(8).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))]
            ];

        auto toolsMenuBtn = SNew(SButton)
            .padding(6, 4)
            .cornerRadius(4.0f)
            .color(glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .tooltip("Viewport Tools (Snap to Ground, Physics Drop, Foliage, Atmosphere, NavMesh)")
            .onClickedWithSelf([editor](Ref<Engivix::UI::SButton> btn) {
                auto app = &Engivix::UI::UIApplication::get();

                auto toolsMenu = BuildMenu([editor](FMenuBuilder& menu) {
                    menu.Item("Snap to Ground / Floor (End)", [editor]() {
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                                client->SnapSelectedToFloor();
                                editor->ShowNotification("Snapped to Ground (Raycast)", 1);
                            }
                        }
                    }, "arrow-down-to-line")
                    .Item("Simulate Physics Drop (P)", [editor]() {
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                                client->PhysicsDropSelected();
                            }
                        }
                    }, "arrow-down")
                    .Item("Toggle Foliage / Scatter Brush", [editor]() {
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            if (auto client = std::dynamic_pointer_cast<LevelViewportClient>(vp->GetClient())) {
                                client->SetFoliageMode(!client->IsFoliageMode());
                            }
                        }
                    }, "plus")
                    .Submenu("Atmosphere & Sky Presets", [editor](FMenuBuilder& atmoMenu) {
                        auto applyPreset = [editor](EnvironmentPreset preset) {
                            if (auto scene = Application::Get().GetActiveScene()) {
                                EnvironmentAtmosphereManager::CreateEnvironment(scene, preset);
                                if (auto vp = editor->GetState().Viewport.lock()) {
                                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                                }
                            }
                        };
                        atmoMenu.Item("Exterior Daylight (Default)", [applyPreset]() { applyPreset(EnvironmentPreset::ExteriorDaylight); }, "sun")
                                .Item("Golden Hour Sunset", [applyPreset]() { applyPreset(EnvironmentPreset::GoldenHourSunset); }, "sunset")
                                .Item("Night Moonlight", [applyPreset]() { applyPreset(EnvironmentPreset::NightMoonlight); }, "sun-moon")
                                .Item("Studio Neutral", [applyPreset]() { applyPreset(EnvironmentPreset::StudioNeutral); }, "box")
                                .Item("Overcast Storm", [applyPreset]() { applyPreset(EnvironmentPreset::OvercastStorm); }, "cloud-rain");
                    }, "sun")
                    .Item("Toggle NavMesh Debug Display", [editor]() {
                        NavMeshManager::Get().ToggleVisualization();
                        if (auto vp = editor->GetState().Viewport.lock()) {
                            vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                        }
                    }, "navigation");
                });
                toolsMenu->show(btn);
            })
            [
                SNew(SHorizontalBox).spacing(3).vCenter()
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("wrench").iconSize(12).color(glm::vec4(0.9f, 0.9f, 0.9f, 1.0f))]
                + hSlot().autoWidth().vCenter()[SNew(STextBlock).text("Tools").fontSize(10).bold().color(glm::vec4(0.95f, 0.95f, 0.95f, 1.0f))]
                + hSlot().autoWidth().vCenter()[Engivix::UI::Icon("chevron-down").iconSize(8).color(glm::vec4(0.7f, 0.7f, 0.7f, 1.0f))]
            ];

        auto leftViewToolbar = SNew(SBorder)
            .visibility_Bound([]() {
                return Application::Get().GetSceneState() == SceneState::Play
                    ? Engivix::UI::EVisibility::Collapsed
                    : Engivix::UI::EVisibility::Visible;
            })
            .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.88f))
            .borderColor(glm::vec4(0.20f, 0.20f, 0.24f, 0.85f))
            .borderThickness(1.0f)
            .cornerRadius(8.0f)
            .padding(4.0f, 3.0f)[
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[perspBtn]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[viewModeBtn]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[optionsMenuBtn]
            ];

        auto rightToolsToolbar = SNew(SBorder)
            .visibility_Bound([]() {
                return Application::Get().GetSceneState() == SceneState::Play
                    ? Engivix::UI::EVisibility::Collapsed
                    : Engivix::UI::EVisibility::Visible;
            })
            .backgroundColor(glm::vec4(0.06f, 0.06f, 0.08f, 0.88f))
            .borderColor(glm::vec4(0.20f, 0.20f, 0.24f, 0.85f))
            .borderThickness(1.0f)
            .cornerRadius(8.0f)
            .padding(4.0f, 3.0f)[
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[translateBtn]
                + hSlot().autoWidth().vCenter()[rotateBtn]
                + hSlot().autoWidth().vCenter()[scaleBtn]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[spaceToggle]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[snapToggle]
                + hSlot().autoWidth().vCenter()[snapValueBtn]
                + hSlot().autoWidth().vCenter()[floorGridToggle]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[camSpeedBtn]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[toolsMenuBtn]
                + hSlot().autoWidth().vCenter()[makeSeparator()]
                + hSlot().autoWidth().vCenter()[layoutToggle]
            ];

        {
            auto previewFB = state.CameraPreviewFramebuffer;
            unsigned int texId = previewFB != nullptr ? previewFB->GetColorAttachmentRendererID() : 0;
            auto imgBuilder = SNew(Engivix::UI::SImage);
            imgBuilder->texture(texId);
            imgBuilder->uvRect(glm::vec4{0.0f, 1.0f, 1.0f, -1.0f});
            imgBuilder->allowNullTexture(true);
            s_MiniPreviewImage = imgBuilder.widget;
            s_MiniPreviewImage->setVisibility(Engivix::UI::EVisibility::Collapsed);
            
            if (s_MiniPreviewBorder) {
                s_MiniPreviewBorder->setVisibility(Engivix::UI::EVisibility::Collapsed);
            }
        }

        s_GPUStatsOverlay = BuildGPUStatsOverlay(editor);
        UpdateVisibility();

        return SNew(SOverlay)
            + oSlot()[switcher]
            + oSlot().hFill().vFill()[s_PlayModeBorder]
            + oSlot()[
                SNew(SVerticalBox).hCenter().vCenter()
                .visibility_Bound([]() { return Application::Get().GetActiveScene() ? Engivix::UI::EVisibility::Collapsed : Engivix::UI::EVisibility::Visible; })
                + vSlot().autoHeight().hCenter()[SNew(STextBlock).text("LEVEL VIEWPORT").fontSize(32).bold().color(glm::vec4{0.3f, 0.3f, 0.3f, 0.2f})]
                + vSlot().autoHeight().hCenter().p(0, 20)[SNew(STextBlock).text("Please Create Your First Level and Open it in Level Viewport").color(editor::EditorColors::TextDisabled)]
            ]
            + oSlot().hFill().vTop().p(10)[
                SNew(SBox)
                    .visibility(Engivix::UI::EVisibility::SelfHitTestInvisible)
                    .hCenter().vTop()[
                        centerPlayToolbar
                    ]
            ]
            + oSlot().hFill().vTop().p(0, 52, 0, 0)[
                SNew(SBox)
                    .visibility(Engivix::UI::EVisibility::SelfHitTestInvisible)
                    .hCenter().vTop()[
                        s_PlayModeBadge
                    ]
            ]
            + oSlot().hLeft().vTop().p(10)[
                leftViewToolbar
            ]
            + oSlot().hLeft().vTop().p(10, 52)[
                s_GPUStatsOverlay
            ]
            + oSlot().hRight().vTop().p(10)[
                rightToolsToolbar
            ]
            + oSlot().hLeft().vBottom().p(12)[
                SNew(SBorder)
                    .backgroundColor(glm::vec4(0.06f, 0.06f, 0.07f, 0.75f))
                    .borderColor(glm::vec4(0.20f, 0.20f, 0.22f, 0.60f))
                    .borderThickness(1.0f)
                    .cornerRadius(4.0f)
                    .padding(8.0f, 4.0f)[
                        SNew(SHorizontalBox).spacing(6)
                        + hSlot().autoWidth().vCenter()[viewportTitle]
                        + hSlot().autoWidth().vCenter()[cameraPosText]
                    ]
            ]
            + oSlot().hRight().vBottom().p(10)[
                SAssignNew(s_MiniPreviewBorder, SBorder)
                    .visibility(Engivix::UI::EVisibility::Collapsed)
                    .cornerRadius(6.0f)
                    .borderColor(glm::vec4{0.22f, 0.24f, 0.28f, 0.95f})
                    .borderThickness(1.5f)
                    .backgroundColor(glm::vec4{0.10f, 0.11f, 0.13f, 0.95f})
                    .padding(0.0f)[
                        SNew(SVerticalBox)
                        // ── Card Header ──
                        + vSlot().autoHeight()[
                            SNew(SBorder)
                                .backgroundColor(glm::vec4{0.14f, 0.15f, 0.18f, 0.95f})
                                .cornerRadius(6.0f)
                                .padding(6.0f, 4.0f)[
                                    SNew(SHorizontalBox).spacing(6).vCenter()
                                    + hSlot().autoWidth().vCenter()[
                                        Icon("camera").iconSize(12).color(glm::vec4(0.35f, 0.75f, 1.0f, 1.0f))
                                    ]
                                    + hSlot().fill().vCenter()[
                                        SAssignNew(s_MiniPreviewTitle, STextBlock)
                                            .text("Camera Preview")
                                            .fontSize(10)
                                            .bold()
                                            .color(glm::vec4(0.92f, 0.93f, 0.95f, 1.0f))
                                    ]
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(SBorder)
                                            .backgroundColor(glm::vec4(0.18f, 0.22f, 0.28f, 0.85f))
                                            .cornerRadius(3.0f)
                                            .padding(4.0f, 1.0f)[
                                                SAssignNew(s_MiniPreviewBadgeText, STextBlock)
                                                    .text("16:9 Standard")
                                                    .fontSize(9)
                                                    .bold()
                                                    .color(glm::vec4(0.40f, 0.85f, 0.50f, 1.0f))
                                            ]
                                    ]
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(SButton)
                                            .padding(3, 1)
                                            .cornerRadius(3.0f)
                                            .color(glm::vec4(0.25f, 0.27f, 0.30f, 0.60f))
                                            .tooltip("Close Camera Preview")
                                            .onClicked([editor]() {
                                                if (editor) {
                                                    editor->GetState().CameraPreviewDismissed = true;
                                                }
                                                if (s_MiniPreviewBorder) {
                                                    s_MiniPreviewBorder->setVisibility(Engivix::UI::EVisibility::Collapsed);
                                                }
                                            })
                                            [ Icon("x").iconSize(10).color(glm::vec4(0.85f, 0.85f, 0.85f, 1.0f)) ]
                                    ]
                                ]
                        ]
                        // ── Card Image Viewport ──
                        + vSlot().autoHeight()[
                            SNew(SBox).widthOverride(384).heightOverride(216)[
                                s_MiniPreviewImage
                            ]
                        ]
                    ]
            ];
    }
}
