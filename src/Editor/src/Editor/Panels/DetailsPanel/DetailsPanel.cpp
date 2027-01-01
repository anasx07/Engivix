// Force Rebuild DetailsPanel
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "DetailsPanel.h"
#include "DetailCustomizationRegistry.h"
#include "DetailCustomizations.h"
#include "Editor/EditorUI.h"
#include "EditorApp.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Entity.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SSearchBox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Dialog/SFormDialog.h"
#include "Engivix/Scene/ScriptableEntity.h"
#include "Engivix/Core/Log.h"
#include "Engivix/Core/Memory.h"
#include "Engivix/Renderer/GPUProfiler.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/NVRHI/NVRHISceneRenderer.h"
#include "Engivix/Renderer/NVRHI/NVRHIDeviceManager.h"
#include "Editor/Viewport/SViewportWidget.h"
#include <algorithm>
#include <chrono>
#include "EngivixUI/Runtime/Core/Declarative/SemanticAPI.h"

namespace Engivix {

    static std::string s_DetailsFilter;
    static bool s_RefreshQueued = false;
    static std::unordered_map<std::string, bool> s_ExpertModeMap;
    static bool s_GlobalExpertMode = false;

    const std::string& DetailsPanel::GetFilter() { return s_DetailsFilter; }

    void DetailsPanel::SetFilter(const std::string& filter) { s_DetailsFilter = filter; }

    bool DetailsPanel::IsExpertMode(const std::string& componentName) {
        if (s_GlobalExpertMode) return true;
        if (componentName.empty()) return s_GlobalExpertMode;
        auto it = s_ExpertModeMap.find(componentName);
        if (it != s_ExpertModeMap.end()) return it->second;
        return false;
    }

    void DetailsPanel::SetExpertMode(const std::string& componentName, bool expert) {
        if (componentName.empty()) {
            s_GlobalExpertMode = expert;
        } else {
            s_ExpertModeMap[componentName] = expert;
        }
    }

    void DetailsPanel::ToggleExpertMode(const std::string& componentName) {
        SetExpertMode(componentName, !IsExpertMode(componentName));
    }

    void DetailsPanel::Refresh(EditorUI* editor) {
        if (s_RefreshQueued) return;
        s_RefreshQueued = true;

        Application::Get().SubmitPostFrameTask([editor]() {
            s_RefreshQueued = false;
            RefreshInternal(editor);
        });
    }

    enum class DetailsTab {
        Properties = 0,
        Signals = 1,
        GPUProfiler = 2
    };
    static DetailsTab s_ActiveTab = DetailsTab::Properties;

    static void ShowSignalConnectionModal(Entity entity, ReflectedDelegate sig, Scene* scene, EditorUI* editor) {
        using namespace Engivix::UI;

        auto dialog = SNew(SFormDialog);
        dialog->construct();
        dialog->title("Connect Signal: " + sig.Name);
        dialog->size({400, 300});

        std::vector<Entity> targetEntities;
        auto view = scene->GetRegistry().view<NativeScriptComponent, TagComponent>();
        for (auto ent : view) {
            Entity target{ ent, scene };
            if (target && target.GetHandle() != entity.GetHandle()) {
                targetEntities.push_back(target);
            }
        }

        if (targetEntities.empty()) {
            dialog->close(false);
            ENG_CORE_ERROR("Signals Panel: No valid target script entities found in scene!");
            return;
        }

        auto targetCombo = SNew(SComboBox);
        for (auto ent : targetEntities) {
            targetCombo->addItem(ent.GetComponent<TagComponent>().Tag);
        }

        auto slotCombo = SNew(SComboBox);
        
        auto updateSlotsForTarget = [&](int targetIdx) {
            slotCombo->items(std::vector<std::string>{});
            if (targetIdx >= 0 && targetIdx < (int)targetEntities.size()) {
                Entity selectedTarget = targetEntities[targetIdx];
                auto& dstNsc = selectedTarget.GetComponent<NativeScriptComponent>();
                if (dstNsc.Instance) {
                    for (const auto& method : dstNsc.Instance->GetReflectedMethods()) {
                        slotCombo->addItem(method.Name);
                    }
                }
            }
        };

        targetCombo->onSelectionChanged([updateSlotsForTarget](int idx, const FComboBoxItem&) {
            updateSlotsForTarget(idx);
        });

        targetCombo->selectIndex(0);
        updateSlotsForTarget(0);

        auto modalContent = SNew(SVerticalBox).spacing(10)
            + vSlot().autoHeight()[
                SNew(SHorizontalBox)
                    + hSlot().basis(100).vCenter()[SNew(SLabel).text("Target Entity:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[targetCombo].autoHeight()
            ]
            + vSlot().autoHeight()[
                SNew(SHorizontalBox)
                    + hSlot().basis(100).vCenter()[SNew(SLabel).text("Target Method:").color(editor::EditorColors::TextPrimary)]
                    + hSlot().fill()[slotCombo].autoHeight()
            ]
            + vSlot().autoHeight().padding(0, 20, 0, 0)[
                SNew(SHorizontalBox).spacing(10)
                    + hSlot().fill()
                    + hSlot().autoWidth()[
                        SNew(SButton).text("Cancel").onClicked([dialog]() mutable {
                            dialog->close(false);
                        })
                    ]
                    + hSlot().autoWidth()[
                        SNew(SButton).text("Connect").onClicked([entity, sig, targetEntities, targetCombo, slotCombo, editor, dialog]() mutable {
                            int targetIdx = targetCombo->getSelectedIndex();
                            int slotIdx = slotCombo->getSelectedIndex();

                            if (targetIdx >= 0 && targetIdx < (int)targetEntities.size()) {
                                Entity targetEnt = targetEntities[targetIdx];
                                if (!editor || !entity.GetScene() || !targetEnt.GetScene() ||
                                    !entity.GetScene()->GetRegistry().valid(entity.GetHandle()) ||
                                    !targetEnt.GetScene()->GetRegistry().valid(targetEnt.GetHandle()) ||
                                    !targetEnt.HasComponent<NativeScriptComponent>()) {
                                    dialog->close(false);
                                    return;
                                }
                                auto& dstNsc = targetEnt.GetComponent<NativeScriptComponent>();
                                if (dstNsc.Instance && slotIdx >= 0 && slotIdx < (int)dstNsc.Instance->GetReflectedMethods().size()) {
                                    std::string methodName = dstNsc.Instance->GetReflectedMethods()[slotIdx].Name;

                                    auto& scc = entity.GetScene()->GetRegistry().get_or_emplace<SignalConnectionComponent>(entity.GetHandle());
                                    
                                    SignalConnection conn;
                                    conn.SignalName = sig.Name;
                                    conn.TargetEntity = targetEnt.GetHandle();
                                    conn.TargetMethodName = methodName;

                                    scc.Connections.push_back(conn);

                                    DetailsPanel::Refresh(editor);
                                }
                            }
                            dialog->close(true);
                        })
                    ]
            ];

        dialog->content(modalContent);
        dialog->show();
    }

    static void DrawSignalsPanel(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> wrapper) {
        using namespace Engivix::UI;
        auto scene = entity.GetScene();
        if (!scene) return;

        *wrapper << SNew(STextBlock).text("VISUAL SIGNALS").bold().fontSize(12).color(editor::EditorColors::TextPrimary);

        if (!entity.HasComponent<NativeScriptComponent>()) {
            *wrapper << SNew(STextBlock).text("Selected actor does not have any Script components.").color(editor::EditorColors::TextDisabled);
            return;
        }

        auto& nsc = entity.GetComponent<NativeScriptComponent>();
        if (!nsc.Instance) {
            *wrapper << SNew(STextBlock).text("Script instance is not active (Play game to inspect live signals).").color(editor::EditorColors::TextDisabled);
            return;
        }

        const auto& signals = nsc.Instance->GetReflectedDelegates();
        if (signals.empty()) {
            *wrapper << SNew(STextBlock).text("Script has no registered signals.").color(editor::EditorColors::TextDisabled);
            return;
        }

        for (const auto& sig : signals) {
            auto signalBox = SNew(SVerticalBox).spacing(4);
            
            auto headerBox = SNew(SHorizontalBox)
                + hSlot().fill().vCenter()[
                    SNew(SLabel).text(sig.Name).bold().color(editor::EditorColors::TextPrimary)
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(SButton).text("Connect").onClicked([entity, sig, scene, editor]() {
                        ShowSignalConnectionModal(entity, sig, scene, editor);
                    })
                ];
            
            *signalBox << SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(6).cornerRadius(4)[headerBox];

            if (entity.HasComponent<SignalConnectionComponent>()) {
                auto& scc = entity.GetComponent<SignalConnectionComponent>();
                for (auto& conn : scc.Connections) {
                    if (conn.SignalName == sig.Name) {
                        Entity targetEnt{ conn.TargetEntity, scene };
                        std::string targetName = targetEnt ? targetEnt.GetComponent<TagComponent>().Tag : "Unknown";
                        
                        auto connRow = SNew(SHorizontalBox)
                            + hSlot().fill().vCenter()[
                                SNew(SLabel).text("-> " + targetName + "::" + conn.TargetMethodName).color(editor::EditorColors::TextSecondary)
                            ]
                            + hSlot().autoWidth().vCenter()[
                                SNew(SButton).text("Disconnect").onClicked([entity, conn, editor]() mutable {
                                    if (entity.HasComponent<SignalConnectionComponent>()) {
                                        auto& sccComp = entity.GetComponent<SignalConnectionComponent>();
                                        sccComp.Connections.erase(std::remove_if(sccComp.Connections.begin(), sccComp.Connections.end(), [&](const SignalConnection& c) {
                                            return c.SignalName == conn.SignalName && c.TargetEntity == conn.TargetEntity && c.TargetMethodName == conn.TargetMethodName;
                                        }), sccComp.Connections.end());
                                    }
                                    DetailsPanel::Refresh(editor);
                                })
                            ];
                        *signalBox << SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(4)[connRow];
                    }
                }
            }

            *wrapper << signalBox;
        }
    }

    Ref<Engivix::UI::SWidget> DetailsPanel::BuildGPUProfilerDetailsView(EditorUI* editor) {
        using namespace Engivix::UI;

        auto contentBox = SNew(SVerticalBox).spacing(10);

        // --- 1. Header Banner ---
        auto headerBanner = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.10f, 0.14f, 0.95f))
            .borderColor(glm::vec4(0.20f, 0.35f, 0.55f, 0.80f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(12.0f, 10.0f)[
                SNew(SVerticalBox).spacing(4)
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(8).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        Icon("activity").iconSize(16).color(glm::vec4(0.25f, 0.85f, 0.95f, 1.0f))
                    ]
                    + hSlot().fill().vCenter()[
                        SNew(STextBlock).text("GPU Profiler & Viewport Metrics").fontSize(13).bold().color(glm::vec4(0.95f, 0.95f, 0.98f, 1.0f))
                    ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(SBorder)
                            .backgroundColor(glm::vec4(0.12f, 0.38f, 0.72f, 0.90f))
                            .cornerRadius(4.0f)
                            .padding(6.0f, 2.0f)[
                                SNew(STextBlock).text(TAttribute<std::string>([editor]() {
                                    if (!editor->GetState().UseNVRHIViewport) return "RHI: OpenGL";
                                    switch (editor->GetState().ActiveRHIBackend) {
                                        case NVRHIBackend::D3D12: return "RHI: Direct3D 12";
                                        case NVRHIBackend::D3D11: return "RHI: Direct3D 11";
                                        case NVRHIBackend::Vulkan: return "RHI: Vulkan";
                                        default: return "RHI: NVRHI";
                                    }
                                })).fontSize(10).bold().color(glm::vec4(1.0f))
                            ]
                    ]
                ]
                + vSlot().autoHeight()[
                    SNew(STextBlock)
                        .text("Real-time GPU-driven instance culling, frustum vs Hi-Z occlusion breakdown, and hardware pass times.")
                        .fontSize(10)
                        .color(glm::vec4(0.65f, 0.70f, 0.78f, 1.0f))
                ]
            ];
        *contentBox + vSlot().autoHeight()[ headerBanner ];

        // --- Helper for Metric Cards ---
        auto makeMetricCard = [](const std::string& title, const std::string& icon, const glm::vec4& accentColor, const TAttribute<std::string>& mainVal, const TAttribute<std::string>& subVal) {
            return SNew(SBorder)
                .backgroundColor(glm::vec4(0.09f, 0.11f, 0.14f, 0.90f))
                .borderColor(glm::vec4(0.18f, 0.22f, 0.28f, 0.70f))
                .borderThickness(1.0f)
                .cornerRadius(6.0f)
                .padding(10.0f, 8.0f)[
                    SNew(SVerticalBox).spacing(4)
                    + vSlot().autoHeight()[
                        SNew(SHorizontalBox).spacing(6).vCenter()
                        + hSlot().autoWidth().vCenter()[ Icon(icon).iconSize(12).color(accentColor) ]
                        + hSlot().fill().vCenter()[ SNew(STextBlock).text(title).fontSize(10).bold().color(glm::vec4(0.70f, 0.75f, 0.82f, 1.0f)) ]
                    ]
                    + vSlot().autoHeight()[
                        SNew(STextBlock).text(mainVal).fontSize(16).bold().color(glm::vec4(0.96f, 0.96f, 0.98f, 1.0f))
                    ]
                    + vSlot().autoHeight()[
                        SNew(STextBlock).text(subVal).fontSize(10).color(accentColor)
                    ]
                ];
        };

        // --- 2. Key Metrics Row 1 (Visible Instances & Culled Instances, throttled to ~4 Hz) ---
        struct MetricsCardCache {
            std::chrono::steady_clock::time_point LastUpdate{};
            bool Initialized = false;
            std::string VisibleText = "0 / 0";
            std::string VisibleSubText = "100.0% Rendered to Screen";
            std::string CulledText = "0 Culled";
            std::string CulledSubText = "Frustum: 0 | Hi-Z: 0";
            std::string DrawCallsText = "0 Calls";
            std::string DrawCallsSubText = "0 Triangles | GPU Indirect";
            std::string ShadowAtlasText = "0 / 1024 cells (0.0%)";
            std::string ShadowAtlasSubText = "0 Pt | 0 Spot | Cached: 0";
            std::string FrameAllocText = "0.0 / 64.0 MB (0.0%)";
            std::string FrameAllocSubText = "Peak: 0.0 MB | Ring: 2x | Arenas: 0";

            void Refresh(EditorUI* editor) {
                auto now = std::chrono::steady_clock::now();
                if (Initialized && std::chrono::duration<float>(now - LastUpdate).count() < 0.25f) {
                    return;
                }
                Initialized = true;
                LastUpdate = now;

                uint32_t total = 0, culled = 0, f = 0, h = 0, dc = 0, tris = 0;
                uint32_t atlasUsed = 0, atlasTotal = 1024, atlasPt = 0, atlasSpot = 0, atlasCached = 0, shadowDC = 0;
                if (editor && editor->GetState().UseNVRHIViewport && editor->GetState().NvrhiSceneRenderer) {
                    const auto& s = editor->GetState().NvrhiSceneRenderer->GetStats();
                    total = s.instances;
                    culled = s.culledInstances;
                    f = s.frustumCulled;
                    h = s.hiZCulled;
                    dc = s.drawCalls;
                    tris = s.triangles;
                    atlasUsed = s.shadowAtlasUsedCells;
                    atlasTotal = s.shadowAtlasTotalCells > 0 ? s.shadowAtlasTotalCells : 1024;
                    atlasPt = s.shadowAtlasPointLights;
                    atlasSpot = s.shadowAtlasSpotLights;
                    atlasCached = s.cachedShadowsUsed;
                    shadowDC = s.shadowDrawCalls;
                } else {
                    auto r3d = Renderer3D::GetStats();
                    total = r3d.Instances;
                    dc = r3d.DrawCalls;
                }

                uint32_t visible = (total >= culled) ? (total - culled) : 0;
                float pct = total > 0 ? (float(visible) / float(total) * 100.0f) : 100.0f;

                char buf[64];
                VisibleText = std::to_string(visible) + " / " + std::to_string(total);
                snprintf(buf, sizeof(buf), "%.1f%% Rendered to Screen", pct);
                VisibleSubText = buf;

                CulledText = std::to_string(culled) + " Culled";
                CulledSubText = "Frustum: " + std::to_string(f) + " | Hi-Z: " + std::to_string(h);

                DrawCallsText = std::to_string(dc) + " Calls";
                if (tris >= 1000) {
                    snprintf(buf, sizeof(buf), "%.1fk Triangles | GPU Indirect", float(tris) / 1000.0f);
                    DrawCallsSubText = buf;
                } else {
                    DrawCallsSubText = std::to_string(tris) + " Triangles | GPU Indirect";
                }

                const float atlasPct = atlasTotal > 0 ? (float(atlasUsed) / float(atlasTotal) * 100.0f) : 0.0f;
                snprintf(buf, sizeof(buf), "%u / %u cells (%.1f%%)", atlasUsed, atlasTotal, atlasPct);
                ShadowAtlasText = buf;
                char atlasSubBuf[96];
                snprintf(atlasSubBuf, sizeof(atlasSubBuf), "%u Pt | %u Spot | Cached: %u | Draws: %u",
                         atlasPt, atlasSpot, atlasCached, shadowDC);
                ShadowAtlasSubText = atlasSubBuf;

                const auto faStats = FrameAlloc::GetStats();
                const double usedMB = double(faStats.LastFrameUsedBytes) / (1024.0 * 1024.0);
                const double capMB = double(faStats.TotalCapacityBytes) / (1024.0 * 1024.0);
                const double peakMB = double(faStats.PeakUsedBytes) / (1024.0 * 1024.0);
                const double usedPct = (capMB > 0.0001) ? (usedMB / capMB * 100.0) : 0.0;
                char faBuf[96];
                snprintf(faBuf, sizeof(faBuf), "%.2f / %.1f MB (%.1f%%)", usedMB, capMB, usedPct);
                FrameAllocText = faBuf;
                char faSubBuf[128];
                snprintf(faSubBuf, sizeof(faSubBuf), "Peak: %.2f MB | Ring: %zux | Arenas: %zu | Overflow: %zu",
                         peakMB, faStats.RingCount, faStats.ActiveArenaCount, faStats.OverflowPageCount);
                FrameAllocSubText = faSubBuf;
            }
        };
        auto metricsCache = std::make_shared<MetricsCardCache>();

        auto cardVisible = makeMetricCard(
            "VISIBLE INSTANCES", "layers", glm::vec4(0.30f, 0.88f, 0.55f, 1.0f),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->VisibleText;
            }),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->VisibleSubText;
            })
        );

        auto cardCulled = makeMetricCard(
            "CULLED INSTANCES", "eye-off", glm::vec4(0.96f, 0.52f, 0.22f, 1.0f),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->CulledText;
            }),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->CulledSubText;
            })
        );

        auto row1 = SNew(SHorizontalBox).spacing(8)
            + hSlot().fill(1.0f)[ cardVisible ]
            + hSlot().fill(1.0f)[ cardCulled ];
        *contentBox + vSlot().autoHeight()[ row1 ];

        // --- 3. Key Metrics Row 2 (Draw Calls & GPU Frame Times) ---
        auto cardDrawCalls = makeMetricCard(
            "DRAW CALLS", "box", glm::vec4(0.45f, 0.70f, 0.98f, 1.0f),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->DrawCallsText;
            }),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->DrawCallsSubText;
            })
        );

        struct FrameTimeSmoother {
            std::chrono::steady_clock::time_point LastUpdate{};
            float AccumGpuMs = 0.0f;
            float AccumFrameMs = 0.0f;
            uint32_t SampleCount = 0;
            float DisplayGpuMs = 0.0f;
            float DisplayFrameMs = 16.6f;
            float DisplayFps = 60.0f;
            std::string GpuText = "0.00 ms";
            std::string FrameText = "Frame: 16.6 ms (60 FPS)";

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
                // Refresh display at a stable, readable rate (~350ms, approx. 3 times per second)
                if (elapsed >= 0.35f || GpuText == "0.00 ms") {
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

                    char bufGpu[64];
                    snprintf(bufGpu, sizeof(bufGpu), "%.2f ms", DisplayGpuMs);
                    GpuText = bufGpu;

                    char bufFrame[128];
                    snprintf(bufFrame, sizeof(bufFrame), "Frame: %.1f ms (%.0f FPS) | Game: %.1f UI: %.1f Wait: %.1f",
                             DisplayFrameMs, DisplayFps, fs.GameMs, fs.RenderUIMs, fs.PresentMs);
                    FrameText = bufFrame;

                    LastUpdate = now;
                    AccumGpuMs = 0.0f;
                    AccumFrameMs = 0.0f;
                    SampleCount = 0;
                }
            }
        };

        auto ftSmoother = std::make_shared<FrameTimeSmoother>();

        auto cardFrameTime = makeMetricCard(
            "GPU FRAME TIME", "zap", glm::vec4(0.98f, 0.85f, 0.25f, 1.0f),
            TAttribute<std::string>([editor, ftSmoother]() {
                ftSmoother->Update(editor);
                return ftSmoother->GpuText;
            }),
            TAttribute<std::string>([editor, ftSmoother]() {
                ftSmoother->Update(editor);
                return ftSmoother->FrameText;
            })
        );

        auto row2 = SNew(SHorizontalBox).spacing(8)
            + hSlot().fill(1.0f)[ cardDrawCalls ]
            + hSlot().fill(1.0f)[ cardFrameTime ];
        *contentBox + vSlot().autoHeight()[ row2 ];

        auto cardShadowAtlas = makeMetricCard(
            "SHADOW ATLAS (4096×4096 D32)", "sun", glm::vec4(0.68f, 0.56f, 0.98f, 1.0f),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->ShadowAtlasText;
            }),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->ShadowAtlasSubText;
            })
        );
        *contentBox + vSlot().autoHeight()[ cardShadowAtlas ];

        auto cardFrameAlloc = makeMetricCard(
            "FRAME ALLOCATOR (N/N+1 RING)", "cpu", glm::vec4(0.32f, 0.85f, 0.72f, 1.0f),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->FrameAllocText;
            }),
            TAttribute<std::string>([editor, metricsCache]() {
                metricsCache->Refresh(editor);
                return metricsCache->FrameAllocSubText;
            })
        );
        *contentBox + vSlot().autoHeight()[ cardFrameAlloc ];

        // --- 4. GPU Passes Latency Breakdown Table ---
        auto passesCard = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.10f, 0.13f, 0.90f))
            .borderColor(glm::vec4(0.18f, 0.22f, 0.28f, 0.70f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(10.0f, 8.0f);

        auto passList = SNew(SVerticalBox).spacing(4);
        *passList + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6).vCenter()
            + hSlot().autoWidth().vCenter()[ Icon("clock").iconSize(12).color(glm::vec4(0.40f, 0.80f, 0.98f, 1.0f)) ]
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("GPU RENDER PASSES BREAKDOWN").fontSize(10).bold().color(glm::vec4(0.70f, 0.75f, 0.82f, 1.0f)) ]
        ];

        std::vector<std::pair<std::string, glm::vec4>> trackedPasses = {
            { "GPU Culling & Hi-Z", glm::vec4(0.96f, 0.52f, 0.22f, 1.0f) },
            { "Shadow Pre-Pass",    glm::vec4(0.50f, 0.65f, 0.95f, 1.0f) },
            { "GBuffer Pass",       glm::vec4(0.25f, 0.85f, 0.65f, 1.0f) },
            { "Clustered Lighting", glm::vec4(0.98f, 0.82f, 0.20f, 1.0f) },
            { "Atmosphere & Fog",   glm::vec4(0.35f, 0.75f, 0.95f, 1.0f) },
            { "GPU Particles & VFX", glm::vec4(1.0f, 0.65f, 0.25f, 1.0f) },
            { "SSR & SSGI",         glm::vec4(0.75f, 0.45f, 0.95f, 1.0f) },
            { "PostProcessing",     glm::vec4(0.95f, 0.40f, 0.50f, 1.0f) }
        };

        struct PassTimeCache {
            std::chrono::steady_clock::time_point LastUpdate{};
            bool Initialized = false;
            std::string CachedText = "0.05 ms";

            const std::string& Get(const std::string& pName) {
                auto now = std::chrono::steady_clock::now();
                if (!Initialized || std::chrono::duration<float>(now - LastUpdate).count() >= 0.25f) {
                    Initialized = true;
                    LastUpdate = now;
                    float ms = GPUProfiler::Get().GetPassTimeMs(pName);
                    if (ms <= 0.001f) {
                        for (const auto& p : GPUProfiler::Get().GetPasses()) {
                            if (p.Name == pName) {
                                ms = p.SmoothTimeMs > 0.0f ? p.SmoothTimeMs : p.TimeMs;
                                break;
                            }
                        }
                    }
                    char buf[32];
                    snprintf(buf, sizeof(buf), "%.2f ms", ms > 0.001f ? ms : 0.05f);
                    CachedText = buf;
                }
                return CachedText;
            }
        };

        for (const auto& [passName, passColor] : trackedPasses) {
            std::string pName = passName;
            auto passCache = std::make_shared<PassTimeCache>();
            auto passRow = SNew(SHorizontalBox).spacing(6).vCenter()
                + hSlot().autoWidth().vCenter()[
                    SNew(SBox).w(6.0f).h(6.0f)[
                        SNew(SBorder).backgroundColor(passColor).cornerRadius(3.0f).padding(0.0f)
                    ]
                ]
                + hSlot().fill(1.5f).vCenter()[
                    SNew(STextBlock).text(pName).fontSize(10).color(glm::vec4(0.85f, 0.88f, 0.92f, 1.0f))
                ]
                + hSlot().autoWidth().vCenter()[
                    SNew(STextBlock).text(TAttribute<std::string>([pName, passCache]() {
                        return passCache->Get(pName);
                    })).fontSize(10).bold().color(passColor)
                ];
            *passList + vSlot().autoHeight()[ passRow ];
        }

        passesCard[ passList ];
        *contentBox + vSlot().autoHeight()[ passesCard ];

        // --- 5. GPU-Driven Pipeline Interactive Toggles ---
        auto controlsCard = SNew(SBorder)
            .backgroundColor(glm::vec4(0.08f, 0.10f, 0.13f, 0.90f))
            .borderColor(glm::vec4(0.18f, 0.22f, 0.28f, 0.70f))
            .borderThickness(1.0f)
            .cornerRadius(6.0f)
            .padding(10.0f, 8.0f);

        auto controlsList = SNew(SVerticalBox).spacing(6);
        *controlsList + vSlot().autoHeight()[
            SNew(SHorizontalBox).spacing(6).vCenter()
            + hSlot().autoWidth().vCenter()[ Icon("sliders").iconSize(12).color(glm::vec4(0.35f, 0.95f, 0.65f, 1.0f)) ]
            + hSlot().fill().vCenter()[ SNew(STextBlock).text("GPU PIPELINE & CULLING CONTROLS").fontSize(10).bold().color(glm::vec4(0.70f, 0.75f, 0.82f, 1.0f)) ]
        ];

        auto makeToggleBtn = [editor](const std::string& label, std::function<bool()> isEnabled, std::function<void(bool)> setEnabled) {
            return SNew(SButton)
                .padding(8, 4)
                .cornerRadius(4.0f)
                .color(TAttribute<glm::vec4>([isEnabled]() {
                    return isEnabled() ? glm::vec4(0.12f, 0.45f, 0.75f, 0.95f) : glm::vec4(0.16f, 0.18f, 0.22f, 0.85f);
                }))
                .onClicked([editor, isEnabled, setEnabled, label]() {
                    bool next = !isEnabled();
                    setEnabled(next);
                    editor->ShowNotification(label + ": " + (next ? "Enabled" : "Disabled"), 1);
                    if (auto vp = editor->GetState().Viewport.lock()) {
                        vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                    }
                })
                [
                    SNew(SHorizontalBox).spacing(6).vCenter()
                    + hSlot().fill().vCenter()[ SNew(STextBlock).text(label).fontSize(10).bold().color(glm::vec4(0.95f)) ]
                    + hSlot().autoWidth().vCenter()[
                        SNew(STextBlock).text(TAttribute<std::string>([isEnabled]() {
                            return isEnabled() ? "ON" : "OFF";
                        })).fontSize(10).bold().color(TAttribute<glm::vec4>([isEnabled]() {
                            return isEnabled() ? glm::vec4(0.40f, 0.95f, 0.60f, 1.0f) : glm::vec4(0.75f, 0.75f, 0.75f, 0.8f);
                        }))
                    ]
                ];
        };

        auto btnGPUDriven = makeToggleBtn(
            "GPU-Driven Rendering",
            [editor]() {
                if (editor->GetState().NvrhiSceneRenderer) return editor->GetState().NvrhiSceneRenderer->IsGPUDrivenRenderingEnabled();
                return false;
            },
            [editor](bool val) {
                if (editor->GetState().NvrhiSceneRenderer) editor->GetState().NvrhiSceneRenderer->SetGPUDrivenRenderingEnabled(val);
            }
        );

        auto btnFrustum = makeToggleBtn(
            "Frustum Culling",
            [editor]() {
                if (editor->GetState().NvrhiSceneRenderer) return editor->GetState().NvrhiSceneRenderer->IsFrustumCullingEnabled();
                return true;
            },
            [editor](bool val) {
                if (editor->GetState().NvrhiSceneRenderer) editor->GetState().NvrhiSceneRenderer->SetFrustumCullingEnabled(val);
            }
        );

        auto btnHiZ = makeToggleBtn(
            "Hi-Z Occlusion Culling",
            [editor]() {
                if (editor->GetState().NvrhiSceneRenderer) return editor->GetState().NvrhiSceneRenderer->IsHiZOcclusionCullingEnabled();
                return true;
            },
            [editor](bool val) {
                if (editor->GetState().NvrhiSceneRenderer) editor->GetState().NvrhiSceneRenderer->SetHiZOcclusionCullingEnabled(val);
            }
        );

        auto btnTAA = makeToggleBtn(
            "TAA (Temporal Anti-Aliasing)",
            [editor]() {
                if (editor->GetState().NvrhiSceneRenderer) return editor->GetState().NvrhiSceneRenderer->IsTAAEnabled();
                return true;
            },
            [editor](bool val) {
                if (editor->GetState().NvrhiSceneRenderer) editor->GetState().NvrhiSceneRenderer->SetTAAEnabled(val);
            }
        );

        *controlsList + vSlot().autoHeight()[ btnGPUDriven ];
        *controlsList + vSlot().autoHeight()[ btnFrustum ];
        *controlsList + vSlot().autoHeight()[ btnHiZ ];
        *controlsList + vSlot().autoHeight()[ btnTAA ];

        controlsCard[ controlsList ];
        *contentBox + vSlot().autoHeight()[ controlsCard ];

        return SNew(SScrollBox).p(8)[ contentBox ];
    }

    void DetailsPanel::RefreshInternal(EditorUI* editor) {
        using namespace Engivix::UI;
        auto wrapper = static_pointer_cast<SVerticalBox>(editor->GetState().DetailsContent.lock());
        if (!wrapper) return;

        wrapper->clearSlots();
        auto scene = Application::Get().GetActiveScene();
        auto sel = editor->GetState().Selection;

        if (!scene || !sel || !sel->HasSelection()) {
            *wrapper + vSlot().fill()[
                BuildGPUProfilerDetailsView(editor)
            ];
            return;
        }

        // Validate selected entities
        auto& entities = sel->SelectedEntities;
        entities.erase(std::remove_if(entities.begin(), entities.end(),
            [&](entt::entity e) { return !scene->GetRegistry().valid(e); }), entities.end());

        if (entities.empty()) {
            sel->SetSelection(entt::null);
            return;
        }

        Entity primaryEntity{ entities.front(), scene.get() };

        // 1. Draw UE5 Actor Header Bar
        bool multiSelect = entities.size() > 1;
        if (!multiSelect) {
            std::string actorName = primaryEntity.HasComponent<TagComponent>() ? primaryEntity.GetComponent<TagComponent>().Tag : "Actor";
            std::string actorType = "Actor";
            std::string actorIcon = "empty_axis";
            if (primaryEntity.HasComponent<MeshRendererComponent>()) {
                actorType = "StaticMeshActor";
                actorIcon = "outliner_ob_mesh";
            } else if (primaryEntity.HasComponent<SkeletalMeshComponent>()) {
                actorType = "SkeletalMeshActor";
                actorIcon = "outliner_ob_armature";
            } else if (primaryEntity.HasComponent<PostProcessVolumeComponent>()) {
                actorType = "PostProcessVolume";
                actorIcon = "volume_data";
            } else if (primaryEntity.HasComponent<SkySphereComponent>()) {
                actorType = "SkyAtmosphere";
                actorIcon = "mat_sphere_sky";
            } else if (primaryEntity.HasComponent<CameraComponent>()) {
                actorType = "CameraActor";
                actorIcon = "outliner_ob_camera";
            } else if (primaryEntity.HasComponent<DirectionalLightComponent>()) {
                actorType = "DirectionalLight";
                actorIcon = "light_sun";
            } else if (primaryEntity.HasComponent<PointLightComponent>()) {
                actorType = "PointLight";
                actorIcon = "light_point";
            } else if (primaryEntity.HasComponent<SpotLightComponent>()) {
                actorType = "SpotLight";
                actorIcon = "light_spot";
            } else if (primaryEntity.HasComponent<ReflectionProbeComponent>()) {
                actorType = "ReflectionProbe";
                actorIcon = "lightprobe_cubemap";
            } else if (primaryEntity.HasComponent<AudioSourceComponent>()) {
                actorType = "AudioSource";
                actorIcon = "outliner_ob_speaker";
            } else if (primaryEntity.HasComponent<BlueprintComponent>()) {
                actorType = "BlueprintActor";
                actorIcon = "nodetree";
            }

            entt::entity entID = primaryEntity.GetHandle();
            FEditableTextStyle nameStyle;
            nameStyle.Background = FBrush::Color(glm::vec4(0.0f)); // Transparent when not editing
            nameStyle.BackgroundFocused = FBrush::Color(glm::vec4(0.07f, 0.07f, 0.08f, 1.0f));
            nameStyle.BorderColor = FBrush::Color(glm::vec4(0.0f));
            nameStyle.BorderFocusedColor = FBrush::Color(glm::vec4(0.0f, 0.44f, 0.88f, 1.0f));
            nameStyle.BorderWidth = 1.0f;
            nameStyle.Padding = FMargin(4.0f, 2.0f);
            nameStyle.TextBrush = FBrush::Color(glm::vec4(0.96f, 0.96f, 0.98f, 1.0f));

            auto actorNameInput = SNew(SEditableText)
                .text(actorName)
                .style(nameStyle)
                .onTextChanged([entID](const std::string& t) {
                    if (auto s = Application::Get().GetActiveScene()) {
                        if (s->GetRegistry().valid(entID)) {
                            auto& tc = s->GetRegistry().get_or_emplace<TagComponent>(entID);
                            tc.Tag = t;
                        }
                    }
                });

            auto addCompBtn = SNew(SButton)
                .padding(10, 4)
                .color(glm::vec4(0.06f, 0.48f, 0.25f, 1.0f))
                .onClickedWithSelf([primaryEntity, editor](Ref<Engivix::UI::SButton> btn) {
                    AddComponentCustomization::ShowMenu(primaryEntity, editor, btn);
                })
                .content(
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().autoWidth().vCenter()[ SNew(SIcon).iconName("plus").size(12.0f).color(glm::vec4(1.0f)) ]
                    + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Add").bold().fontSize(11).color(glm::vec4(1.0f)) ]
                );

            auto keepCompBtn = SNew(SButton)
                .padding(10, 4)
                .color(glm::vec4(0.85f, 0.45f, 0.10f, 1.0f))
                .tooltip("Keep changes made to this entity during simulation (Ctrl+K)")
                .visibility(Application::Get().GetSceneState() == SceneState::Play ? Engivix::UI::EVisibility::Visible : Engivix::UI::EVisibility::Collapsed)
                .onClicked([primaryEntity]() {
                    static_cast<EditorApp&>(Application::Get()).KeepSelectedSimulationChanges();
                })
                .content(
                    SNew(SHorizontalBox).spacing(4).vCenter()
                    + hSlot().autoWidth().vCenter()[ SNew(SIcon).iconName("save").size(12.0f).color(glm::vec4(1.0f)) ]
                    + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Keep Changes").bold().fontSize(11).color(glm::vec4(1.0f)) ]
                );

            auto actorHeader = SNew(SBorder)
                .backgroundColor(glm::vec4(0.12f, 0.12f, 0.13f, 1.0f))
                .borderColor(glm::vec4(0.18f, 0.18f, 0.20f, 1.0f))
                .borderThickness(1.0f)
                .padding(8, 6)
                [
                    SNew(SHorizontalBox).spacing(8).vCenter()
                    + hSlot().autoWidth().vCenter()[
                        SNew(SBorder)
                            .backgroundColor(glm::vec4(0.08f, 0.08f, 0.09f, 1.0f))
                            .cornerRadius(4.0f)
                            .padding(5.0f)
                            [ SNew(SIcon).iconName(actorIcon).size(18.0f).color(glm::vec4(0.85f, 0.85f, 0.90f, 1.0f)) ]
                    ]
                    + hSlot().fill().vCenter()[
                        SNew(SVerticalBox).spacing(3)
                        + vSlot().autoHeight()[ actorNameInput ]
                        + vSlot().autoHeight()[ SNew(STextBlock).text(actorType).fontSize(10).color(editor::EditorColors::TextSecondary) ]
                    ]
                    + hSlot().autoWidth().vCenter()[ keepCompBtn ]
                    + hSlot().autoWidth().vCenter()[ addCompBtn ]
                ];

            *wrapper + vSlot().autoHeight()[ actorHeader ];
        }

        auto tabPropertiesBtn = SNew(SButton)
            .padding(8, 4)
            .cornerRadius(3.0f)
            .color(s_ActiveTab == DetailsTab::Properties ? glm::vec4(0.12f, 0.45f, 0.75f, 0.95f) : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .onClicked([editor]() {
                s_ActiveTab = DetailsTab::Properties;
                DetailsPanel::Refresh(editor);
            })
            [
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[ Icon("sliders").iconSize(11).color(glm::vec4(1.0f)) ]
                + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Properties").fontSize(10).bold().color(glm::vec4(1.0f)) ]
            ];

        auto tabSignalsBtn = SNew(SButton)
            .padding(8, 4)
            .cornerRadius(3.0f)
            .color(s_ActiveTab == DetailsTab::Signals ? glm::vec4(0.12f, 0.45f, 0.75f, 0.95f) : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .onClicked([editor]() {
                s_ActiveTab = DetailsTab::Signals;
                DetailsPanel::Refresh(editor);
            })
            [
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[ Icon("zap").iconSize(11).color(glm::vec4(1.0f)) ]
                + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("Signals").fontSize(10).bold().color(glm::vec4(1.0f)) ]
            ];

        auto tabGPUBtn = SNew(SButton)
            .padding(8, 4)
            .cornerRadius(3.0f)
            .color(s_ActiveTab == DetailsTab::GPUProfiler ? glm::vec4(0.12f, 0.45f, 0.75f, 0.95f) : glm::vec4(0.14f, 0.14f, 0.17f, 0.85f))
            .onClicked([editor]() {
                s_ActiveTab = DetailsTab::GPUProfiler;
                DetailsPanel::Refresh(editor);
            })
            [
                SNew(SHorizontalBox).spacing(4).vCenter()
                + hSlot().autoWidth().vCenter()[ Icon("activity").iconSize(11).color(glm::vec4(0.35f, 0.95f, 0.65f, 1.0f)) ]
                + hSlot().autoWidth().vCenter()[ SNew(STextBlock).text("GPU Profiler").fontSize(10).bold().color(glm::vec4(1.0f)) ]
            ];

        auto tabRow = SNew(SHorizontalBox).spacing(4).vCenter()
            + hSlot().autoWidth().vCenter()[ tabPropertiesBtn ]
            + hSlot().autoWidth().vCenter()[ tabSignalsBtn ]
            + hSlot().autoWidth().vCenter()[ tabGPUBtn ];

        *wrapper + vSlot().autoHeight().padding(6, 4, 4, 4)[ tabRow ];

        if (s_ActiveTab == DetailsTab::GPUProfiler) {
            *wrapper + vSlot().fill()[
                BuildGPUProfilerDetailsView(editor)
            ];
            return;
        }

        // 2. Search Box and Global Expert Mode Toggle
        auto searchBox = SNew(SSearchBox)
            .placeholder("Search Details...")
            .value(s_DetailsFilter)
            .style(Engivix::UI::Theme::searchBoxStyle())
            .onTextChanged([editor](const std::string& text) {
                SetFilter(text);
                Refresh(editor);
            }).widget;

        bool isGlobalExpert = DetailsPanel::IsExpertMode("");
        auto expertToggleBtn = SNew(SButton)
            .text(isGlobalExpert ? "Hide Expert Settings" : "Show Expert Settings")
            .padding(8, 4)
            .color(isGlobalExpert ? glm::vec4(0.18f, 0.45f, 0.28f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([editor, isGlobalExpert]() {
                DetailsPanel::SetExpertMode("", !isGlobalExpert);
                DetailsPanel::Refresh(editor);
            });

        auto filterRow = SNew(SHorizontalBox).spacing(6).vCenter()
            + hSlot().fill().vCenter()[ searchBox ]
            + hSlot().autoWidth().vCenter()[ expertToggleBtn ];

        if (s_ActiveTab == DetailsTab::Properties) {
            *wrapper + vSlot().autoHeight().padding(6, 4, 6, 6)[
                filterRow
            ];
        }

        // 3. Draw Tab Content
        if (s_ActiveTab == DetailsTab::Properties) {
            auto detailsContent = SNew(SVerticalBox).spacing(10).widget;
            bool multiSelect = entities.size() > 1;
            if (multiSelect) {
                *detailsContent << 
                    SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
                    [ SNew(SHorizontalBox)
                        + hSlot().autoWidth().vCenter()[SNew(STextBlock).text(std::to_string(entities.size()) + " Entities Selected").bold().fontSize(13).color(editor::EditorColors::TextPrimary)]
                    ]
                ;
            }

            auto& filter = s_DetailsFilter;
            auto matches = [&](const std::string& name) {
                if (filter.empty()) return true;
                std::string ln = name, lf = filter;
                std::transform(ln.begin(), ln.end(), ln.begin(), ::tolower);
                std::transform(lf.begin(), lf.end(), lf.begin(), ::tolower);
                return ln.find(lf) != std::string::npos;
            };

            std::vector<entt::entity> validEntities;
            validEntities.reserve(entities.size());
            for (entt::entity e : entities) {
                if (scene->GetRegistry().valid(e)) {
                    validEntities.push_back(e);
                }
            }

            if (!validEntities.empty()) {
                for (const auto& entry : DetailCustomizationRegistry::GetEntries()) {
                    if (entry.ComponentName == "IDComponent" || entry.ComponentName == "ID Component") {
                        // Hide IDComponent by default; only show read-only when Expert Settings are enabled
                        // to prevent accidental UUID edits that desync Scene::m_EntityMap and prefab links.
                        if (!isGlobalExpert || multiSelect || !matches(entry.ComponentName)) continue;
                        if (!entry.HasComponent(primaryEntity)) continue;
                        const auto& idComp = primaryEntity.GetComponent<IDComponent>();
                        auto idCard = SNew(SBorder)
                            .backgroundColor(glm::vec4(0.11f, 0.12f, 0.15f, 0.90f))
                            .borderColor(glm::vec4(0.24f, 0.26f, 0.30f, 0.70f))
                            .borderThickness(1.0f)
                            .cornerRadius(4.0f)
                            .padding(8.0f, 6.0f)
                            [
                                SNew(SVerticalBox).spacing(4)
                                + vSlot().autoHeight()[
                                    SNew(STextBlock).text("IDComponent (Read-Only)").fontSize(11).bold().color(glm::vec4(0.82f, 0.84f, 0.88f, 1.0f))
                                ]
                                + vSlot().autoHeight()[
                                    SNew(SHorizontalBox).spacing(8).vCenter()
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(STextBlock).text("UUID").fontSize(10).color(glm::vec4(0.60f, 0.64f, 0.70f, 1.0f))
                                    ]
                                    + hSlot().fill().vCenter()[
                                        SNew(STextBlock).text(std::to_string(static_cast<uint64_t>(idComp.ID))).fontSize(10).color(glm::vec4(0.75f, 0.82f, 0.90f, 1.0f))
                                    ]
                                ]
                            ];
                        *detailsContent + vSlot().autoHeight()[ idCard ];
                        continue;
                    }
                    if (!matches(entry.ComponentName)) continue;
                    bool allHaveComponent = std::all_of(validEntities.begin(), validEntities.end(), [&](entt::entity e) {
                        return entry.HasComponent(Entity(e, scene.get()));
                    });
                    if (!allHaveComponent) continue;

                    auto customization = entry.Factory();
                    if (multiSelect && validEntities.size() > 1) {
                        customization->CustomizeDetailsMulti(validEntities, scene, editor, detailsContent);
                    } else {
                        entt::entity singleEnt = validEntities.front();
                        Entity entObj(singleEnt, scene.get());
                        auto compContainer = SNew(SVerticalBox).spacing(2).widget;
                        customization->CustomizeDetails(entObj, editor, compContainer);
                        if (entry.RemoveComponent &&
                            entry.ComponentName != "Transform" &&
                            entry.ComponentName != "Tag" &&
                            !compContainer->getChildren().empty()) {
                            static std::string s_PendingRemoveKey;
                            const std::string removeKey = std::to_string(static_cast<uint32_t>(singleEnt)) + ":" + entry.ComponentName;
                            const bool isConfirming = (s_PendingRemoveKey == removeKey);
                            auto removeFn = entry.RemoveComponent;

                            Ref<SHorizontalBox> removeActions = SNew(SHorizontalBox).spacing(4).vCenter();
                            if (isConfirming) {
                                *removeActions
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(SButton)
                                            .text("Confirm Remove")
                                            .padding(6, 1)
                                            .color(glm::vec4(0.72f, 0.16f, 0.16f, 1.0f))
                                            .onClicked([singleEnt, editor, removeFn]() {
                                                s_PendingRemoveKey.clear();
                                                if (auto s = Application::Get().GetActiveScene()) {
                                                    if (s->GetRegistry().valid(singleEnt)) {
                                                        removeFn(Entity(singleEnt, s.get()));
                                                        DetailsPanel::Refresh(editor);
                                                    }
                                                }
                                            })
                                    ]
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(SButton)
                                            .text("Cancel")
                                            .padding(6, 1)
                                            .color(glm::vec4(0.22f, 0.24f, 0.28f, 1.0f))
                                            .onClicked([editor]() {
                                                s_PendingRemoveKey.clear();
                                                DetailsPanel::Refresh(editor);
                                            })
                                    ];
                            } else {
                                *removeActions
                                    + hSlot().autoWidth().vCenter()[
                                        SNew(SButton)
                                            .text("Remove")
                                            .padding(6, 1)
                                            .color(glm::vec4(0.28f, 0.14f, 0.14f, 0.95f))
                                            .onClicked([editor, removeKey]() {
                                                s_PendingRemoveKey = removeKey;
                                                DetailsPanel::Refresh(editor);
                                            })
                                    ];
                            }

                            auto removeRow = SNew(SHorizontalBox).vCenter()
                                + hSlot().fill().vCenter()[
                                    SNew(STextBlock).text(entry.ComponentName).fontSize(10).color(glm::vec4(0.50f, 0.54f, 0.60f, 0.90f))
                                ]
                                + hSlot().autoWidth().vCenter()[ removeActions ];
                            *detailsContent + vSlot().autoHeight().padding(0, 2, 0, 0)[ removeRow ];
                        }
                        *detailsContent + vSlot().autoHeight()[ compContainer ];
                    }
                }
            }

            if (!multiSelect) {
                AddComponentCustomization::Draw(primaryEntity, editor, detailsContent);
            }

            *wrapper + vSlot().fill()[
                SNew(SScrollBox).p(6)[detailsContent]
            ];
        } 
        else if (s_ActiveTab == DetailsTab::Signals) {
            // Draw Godot-Style Signals and Slots Panel!
            auto signalsContent = SNew(SVerticalBox).spacing(10);
            DrawSignalsPanel(primaryEntity, editor, signalsContent);

            *wrapper + vSlot().fill()[
                SNew(SScrollBox).p(10)[signalsContent]
            ];
        }
    }

    Ref<Engivix::UI::SWidget> DetailsPanel::Build(EditorUI* editor) {
        using namespace Engivix::UI;
        DetailCustomizationRegistry::InitDefaultCustomizations();

        auto detailsWrapper = SNew(SVerticalBox).widget;
        editor->GetState().DetailsContent = detailsWrapper;
        editor->GetState().Selection->onSelectionChanged = [editor]() { Refresh(editor); };

        Refresh(editor);
        return detailsWrapper;
    }
}
