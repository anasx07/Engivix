#include "SkyBuilderPanel.h"
#include "Editor/EditorUI.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "Editor/Panels/DetailsPanel/DetailsPanel.h"
#include "Editor/Panels/OutlinerPanel/OutlinerPanel.h"
#include "EditorApp.h"
#include "Engivix/Application.h"
#include "Engivix/Scene/Entity.h"
#include "Engivix/Scene/Components.h"
#include "Engivix/Renderer/Renderer3D.h"
#include "Engivix/Renderer/Texture.h"
#include "Engivix/Core/CommandHistory.h"
#include "Engivix/Core/EnvironmentAtmosphereManager.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SCurveEditor.h"
#include "EngivixUI/Runtime/Widgets/Input/SGradientRamp.h"
#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Text/SLabel.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"

namespace Engivix {

    static void ApplyPreset(EditorUI* editor, const std::string& name) {
        auto scene = Application::Get().GetActiveScene();
        if (!scene) {
            Engivix::UI::UILogger::warn("Sky Builder: No active scene to apply preset.");
            return;
        }

        EnvironmentAtmosphereManager::ApplyNamedPreset(scene, name);

        DetailsPanel::Refresh(editor);
        OutlinerPanel::Refresh(editor);
        Engivix::UI::UILogger::info("Sky Builder: Applied '{}' atmospheric preset.", name);
    }

    Ref<Engivix::UI::SWidget> SkyBuilderPanel::Build(EditorUI* editor) {
        using namespace Engivix::UI;

        auto container = SNew(SVerticalBox).spacing(12).padding(10);

        // 1. Spawning section
        auto spawnBox = SNew(SVerticalBox).spacing(6);
        *spawnBox << SNew(STextBlock).text("SPAWN ATMOSPHERE").bold().fontSize(12).color(editor::EditorColors::TextPrimary);
        *spawnBox << SNew(SButton).text("Spawn Sky Atmosphere Actor").onClicked([editor]() {
            auto scene = Application::Get().GetActiveScene();
            if (scene) {
                auto view = scene->GetRegistry().view<SkySphereComponent>();
                if (view.empty()) {
                    auto entity = scene->CreateEntity("Sky Atmosphere");
                    entity.AddComponent<SkySphereComponent>();
                    ApplyPreset(editor, "Sunny AAA Day");
                } else {
                    Engivix::UI::UILogger::warn("Sky Sphere already exists in the active scene!");
                }
            }
        });

        *container << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8).cornerRadius(4)[spawnBox]
        ];

        // 2. Presets section
        auto presetBox = SNew(SVerticalBox).spacing(8);
        *presetBox << SNew(STextBlock).text("ATMOSPHERIC PRESETS").bold().fontSize(12).color(editor::EditorColors::TextPrimary);

        std::vector<std::string> presets = { "Sunny AAA Day", "Cyberpunk Night", "Golden Hour Sunset", "Horror Fog" };
        for (const auto& preset : presets) {
            *presetBox << SNew(SButton).text(preset).onClicked([editor, preset]() {
                ApplyPreset(editor, preset);
            });
        }

        *container << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8).cornerRadius(4)[presetBox]
        ];

        // 3. Profile Sharing section
        auto profileBox = SNew(SVerticalBox).spacing(8);
        *profileBox << SNew(STextBlock).text("ENVIRONMENT & POST-PROCESS PROFILES").bold().fontSize(12).color(editor::EditorColors::TextPrimary);

        auto profileButtons = SNew(SHorizontalBox).spacing(8)
            + hSlot().fill()[
                SNew(SButton).text("Save Preset / Profile").padding(8, 5).color(glm::vec4(0.18f, 0.38f, 0.60f, 1.0f))
                    .onClicked([editor]() {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene && EnvironmentAtmosphereManager::SavePostProcessProfile(scene, "Saved/PostProcessProfile.json")) {
                            editor->ShowNotification("Saved Profile to Saved/PostProcessProfile.json", 1);
                        } else {
                            editor->ShowNotification("Failed to save profile", 2);
                        }
                    })
            ]
            + hSlot().fill()[
                SNew(SButton).text("Load Profile").padding(8, 5).color(glm::vec4(0.24f, 0.50f, 0.35f, 1.0f))
                    .onClicked([editor]() {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene && EnvironmentAtmosphereManager::LoadPostProcessProfile(scene, "Saved/PostProcessProfile.json")) {
                            DetailsPanel::Refresh(editor);
                            editor->ShowNotification("Loaded Profile from Saved/PostProcessProfile.json", 1);
                        } else {
                            editor->ShowNotification("No profile found at Saved/PostProcessProfile.json", 2);
                        }
                    })
            ];
        *profileBox << vSlot().autoHeight()[profileButtons];

        *container << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8).cornerRadius(4)[profileBox]
        ];

        // Helper: Convert Sun Pitch [-90, +90] to normalized Day Cycle [0.0, 1.0]
        auto calcNormalizedTime = [](float pitch) -> float {
            return std::clamp((pitch + 90.0f) / 180.0f, 0.0f, 1.0f);
        };

        // Query initial pitch
        float initialPitch = -45.0f;
        auto activeScene = Application::Get().GetActiveScene();
        if (activeScene) {
            entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(activeScene);
            if (sun != entt::null && activeScene->GetRegistry().all_of<TransformComponent>(sun)) {
                initialPitch = glm::degrees(activeScene->GetRegistry().get<TransformComponent>(sun).Rotation.x);
            }
        }
        float initialTime = calcNormalizedTime(initialPitch);

        // 4. Power Widgets: SGradientRamp & SCurveEditor
        auto gradientRamp = SNew(SGradientRamp)
            .gradient(FColorGradient::SkyDayNight())
            .showScrubber(true)
            .scrubberTime(initialTime);

        FRichCurve sunCurve;
        sunCurve.name = "Sun Intensity Curve";
        int k0 = sunCurve.addKey(0.0f, 0.0f, ECurveInterpMode::CubicBezier); // Midnight
        sunCurve.keys[k0].leaveTangent = { 0.15f, 0.0f };
        int k1 = sunCurve.addKey(0.25f, 6.0f, ECurveInterpMode::CubicBezier); // Sunrise
        int k2 = sunCurve.addKey(0.50f, 32.0f, ECurveInterpMode::CubicBezier); // Midday Zenith
        sunCurve.keys[k2].arriveTangent = { -0.1f, 0.0f };
        sunCurve.keys[k2].leaveTangent = { 0.1f, 0.0f };
        int k3 = sunCurve.addKey(0.75f, 8.0f, ECurveInterpMode::CubicBezier); // Sunset
        int k4 = sunCurve.addKey(1.00f, 0.0f, ECurveInterpMode::CubicBezier); // Midnight
        sunCurve.keys[k4].arriveTangent = { -0.15f, 0.0f };

        auto curveEditor = SNew(SCurveEditor)
            .curve(sunCurve)
            .showGrid(true)
            .showScrubber(true)
            .scrubberTime(initialTime);

        auto pRamp = gradientRamp.widget;
        auto pCurve = curveEditor.widget;

        gradientRamp.onGradientChanged([pRamp, calcNormalizedTime](const FColorGradient& grad) {
            auto scene = Application::Get().GetActiveScene();
            if (scene) {
                auto view = scene->GetRegistry().view<SkySphereComponent>();
                if (!view.empty()) {
                    float currentPitch = -45.0f;
                    entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
                    if (sun != entt::null && scene->GetRegistry().all_of<TransformComponent>(sun)) {
                        currentPitch = glm::degrees(scene->GetRegistry().get<TransformComponent>(sun).Rotation.x);
                    }
                    float t = calcNormalizedTime(currentPitch);
                    glm::vec4 currentSky = grad.evaluate(t);
                    auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                    sky.SkyTint = glm::vec3(currentSky.r, currentSky.g, currentSky.b);
                    sky.HorizonTint = glm::vec3(currentSky.r * 1.15f, currentSky.g * 0.95f, currentSky.b * 0.75f);
                    Renderer3D::SetEnvironment(sky);
                    static_cast<EditorApp&>(Application::Get()).SetSceneDirty(true);
                }
            }
        });

        curveEditor.onCurveChanged([pCurve, calcNormalizedTime](const FRichCurve& curve) {
            auto scene = Application::Get().GetActiveScene();
            if (scene) {
                auto view = scene->GetRegistry().view<SkySphereComponent>();
                if (!view.empty()) {
                    float currentPitch = -45.0f;
                    entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
                    if (sun != entt::null && scene->GetRegistry().all_of<TransformComponent>(sun)) {
                        currentPitch = glm::degrees(scene->GetRegistry().get<TransformComponent>(sun).Rotation.x);
                    }
                    float t = calcNormalizedTime(currentPitch);
                    float evalVal = std::max(0.0f, curve.evaluate(t));
                    auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                    sky.SunIntensity = evalVal;
                    Renderer3D::SetEnvironment(sky);

                    if (sun != entt::null && scene->GetRegistry().all_of<DirectionalLightComponent>(sun)) {
                        scene->GetRegistry().get<DirectionalLightComponent>(sun).Intensity = std::max(0.05f, evalVal / 16.0f);
                    }
                    static_cast<EditorApp&>(Application::Get()).SetSceneDirty(true);
                }
            }
        });

        // 5. Customizer section (4 simple sliders)
        auto customizerBox = SNew(SVerticalBox).spacing(8);
        *customizerBox << SNew(STextBlock).text("4 SIMPLE ENVIRONMENT CONTROLS").bold().fontSize(12).color(editor::EditorColors::TextPrimary);

        // Slider 1: Time of Day (Sun Pitch)
        auto sunPitchBox = SNew(SHorizontalBox)
            + hSlot().basis(130).vCenter()[SNew(SLabel).text("Time of Day (Sun Pitch)").color(editor::EditorColors::TextSecondary)]
            + hSlot().fill()[
                SNew(SSlider).min(-90.0f).max(90.0f)
                .value(
                    []() -> float {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
                            if (sun != entt::null && scene->GetRegistry().all_of<TransformComponent>(sun)) {
                                return glm::degrees(scene->GetRegistry().get<TransformComponent>(sun).Rotation.x);
                            }
                        }
                        return -45.0f;
                    },
                    [pRamp, pCurve, calcNormalizedTime](const float& v) {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            float yaw = 35.0f;
                            entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
                            if (sun != entt::null && scene->GetRegistry().all_of<TransformComponent>(sun)) {
                                yaw = glm::degrees(scene->GetRegistry().get<TransformComponent>(sun).Rotation.y);
                            }
                            EnvironmentAtmosphereManager::SetSunAngles(scene, v, yaw);

                            float normTime = calcNormalizedTime(v);
                            if (pRamp) {
                                pRamp->setScrubberTime(normTime);
                                auto view = scene->GetRegistry().view<SkySphereComponent>();
                                if (!view.empty()) {
                                    glm::vec4 curCol = pRamp->getGradient().evaluate(normTime);
                                    auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                                    sky.SkyTint = glm::vec3(curCol.r, curCol.g, curCol.b);
                                    sky.HorizonTint = glm::vec3(curCol.r * 1.15f, curCol.g * 0.95f, curCol.b * 0.75f);
                                    Renderer3D::SetEnvironment(sky);
                                }
                            }
                            if (pCurve) {
                                pCurve->setScrubberTime(normTime);
                                auto view = scene->GetRegistry().view<SkySphereComponent>();
                                if (!view.empty()) {
                                    float evalVal = std::max(0.0f, pCurve->getCurve().evaluate(normTime));
                                    auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                                    sky.SunIntensity = evalVal;
                                    Renderer3D::SetEnvironment(sky);
                                    if (sun != entt::null && scene->GetRegistry().all_of<DirectionalLightComponent>(sun)) {
                                        scene->GetRegistry().get<DirectionalLightComponent>(sun).Intensity = std::max(0.05f, evalVal / 16.0f);
                                    }
                                }
                            }
                            static_cast<EditorApp&>(Application::Get()).SetSceneDirty(true);
                        }
                    }
                )
            ];
        *customizerBox << vSlot().autoHeight()[sunPitchBox];

        // Slider 2: Sun Brightness / Intensity
        auto sunIntensityBox = SNew(SHorizontalBox)
            + hSlot().basis(130).vCenter()[SNew(SLabel).text("Sun Brightness").color(editor::EditorColors::TextSecondary)]
            + hSlot().fill()[
                SNew(SSlider).min(0.0f).max(50.0f)
                .value(
                    []() -> float {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            auto view = scene->GetRegistry().view<SkySphereComponent>();
                            if (!view.empty()) return scene->GetRegistry().get<SkySphereComponent>(view.front()).SunIntensity;
                        }
                        return 20.0f;
                    },
                    [](const float& v) {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            auto view = scene->GetRegistry().view<SkySphereComponent>();
                            if (!view.empty()) {
                                auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                                sky.SunIntensity = v;
                                Renderer3D::SetEnvironment(sky);

                                entt::entity sun = EnvironmentAtmosphereManager::FindPrimarySun(scene);
                                if (sun != entt::null && scene->GetRegistry().all_of<DirectionalLightComponent>(sun)) {
                                    scene->GetRegistry().get<DirectionalLightComponent>(sun).Intensity = std::max(0.05f, v / 16.0f);
                                }
                                static_cast<EditorApp&>(Application::Get()).SetSceneDirty(true);
                            }
                        }
                    }
                )
            ];
        *customizerBox << vSlot().autoHeight()[sunIntensityBox];

        // Slider 3: Fog / Haze Density
        auto fogDensityBox = SNew(SHorizontalBox)
            + hSlot().basis(130).vCenter()[SNew(SLabel).text("Fog / Haze Density").color(editor::EditorColors::TextSecondary)]
            + hSlot().fill()[
                SNew(SSlider).min(0.0f).max(2.0f)
                .value(
                    []() -> float {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            auto view = scene->GetRegistry().view<SkySphereComponent>();
                            if (!view.empty()) {
                                float mie = scene->GetRegistry().get<SkySphereComponent>(view.front()).MieScattering;
                                return std::clamp((mie * 1e6f - 10.0f) / 100.0f, 0.0f, 2.0f);
                            }
                        }
                        return 0.2f;
                    },
                    [](const float& v) {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            auto view = scene->GetRegistry().view<SkySphereComponent>();
                            if (!view.empty()) {
                                auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                                sky.MieScattering = (v * 100.0f + 10.0f) * 1e-6f;
                                Renderer3D::SetEnvironment(sky);
                                static_cast<EditorApp&>(Application::Get()).SetSceneDirty(true);
                            }
                        }
                    }
                )
            ];
        *customizerBox << vSlot().autoHeight()[fogDensityBox];

        // Slider 4: Clouds Density / Coverage
        auto cloudsDensityBox = SNew(SHorizontalBox)
            + hSlot().basis(130).vCenter()[SNew(SLabel).text("Cloud Coverage").color(editor::EditorColors::TextSecondary)]
            + hSlot().fill()[
                SNew(SSlider).min(0.0f).max(1.0f)
                .value(
                    []() -> float {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            auto view = scene->GetRegistry().view<SkySphereComponent>();
                            if (!view.empty()) return scene->GetRegistry().get<SkySphereComponent>(view.front()).CloudsDensity;
                        }
                        return 0.2f;
                    },
                    [](const float& v) {
                        auto scene = Application::Get().GetActiveScene();
                        if (scene) {
                            auto view = scene->GetRegistry().view<SkySphereComponent>();
                            if (!view.empty()) {
                                auto& sky = scene->GetRegistry().get<SkySphereComponent>(view.front());
                                sky.CloudsDensity = v;
                                Renderer3D::SetEnvironment(sky);
                                static_cast<EditorApp&>(Application::Get()).SetSceneDirty(true);
                            }
                        }
                    }
                )
            ];
        *customizerBox << vSlot().autoHeight()[cloudsDensityBox];

        *container << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8).cornerRadius(4)[customizerBox]
        ];

        // 6. Interactive Day/Night Gradient Ramp & Sun Brightness Curve Section
        auto powerWidgetsBox = SNew(SVerticalBox).spacing(8);
        *powerWidgetsBox << SNew(STextBlock).text("PROCEDURAL DAY/NIGHT SKY CYCLE").bold().fontSize(12).color(editor::EditorColors::TextPrimary);
        *powerWidgetsBox << SNew(SLabel).text("Live color ramp driving sky & horizon hues across Midnight, Dawn, Midday & Dusk").color(editor::EditorColors::TextSecondary);
        *powerWidgetsBox << vSlot().autoHeight()[gradientRamp];

        *powerWidgetsBox << SNew(STextBlock).text("SUN BRIGHTNESS SPLINE CURVE").bold().fontSize(12).color(editor::EditorColors::TextPrimary).padding(0, 6, 0, 0);
        *powerWidgetsBox << SNew(SLabel).text("Interactive cubic Bezier spline shaping sun illumination intensity over the 24h cycle").color(editor::EditorColors::TextSecondary);
        *powerWidgetsBox << vSlot().autoHeight()[curveEditor];

        *container << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8).cornerRadius(4)[powerWidgetsBox]
        ];

        // 7. Reflection Probes section
        auto probeBox = SNew(SVerticalBox).spacing(6);
        *probeBox << SNew(STextBlock).text("REFLECTION PROBES").bold().fontSize(12).color(editor::EditorColors::TextPrimary);
        *probeBox << SNew(SButton).text("Bake Scene Reflection Probes").onClicked([editor]() {
            auto scene = Application::Get().GetActiveScene();
            if (scene) {
                auto probeView = scene->GetRegistry().view<ReflectionProbeComponent>();
                int count = 0;
                for (auto ent : probeView) {
                    auto& rpc = scene->GetRegistry().get<ReflectionProbeComponent>(ent);
                    if (!rpc.CapturedProbe || rpc.CapturedProbe->GetWidth() != (uint32_t)rpc.Resolution) {
                        rpc.CapturedProbe = CreateRef<TextureCube>((uint32_t)rpc.Resolution);
                    }
                    glm::vec3 pos(0.0f);
                    if (scene->GetRegistry().all_of<TransformComponent>(ent)) {
                        pos = scene->GetRegistry().get<TransformComponent>(ent).Translation;
                    }
                    Renderer3D::CaptureReflectionProbe(pos, scene.get(), rpc.CapturedProbe);
                    count++;
                }
                if (count > 0) {
                    Engivix::UI::UILogger::info("Sky Builder: Baked {} reflection probe(s).", count);
                } else {
                    Engivix::UI::UILogger::warn("Sky Builder: No reflection probes found in scene to bake!");
                }
            }
        });

        *container << vSlot().autoHeight()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundLight).padding(8).cornerRadius(4)[probeBox]
        ];

        // Description / Guide
        auto helpBox = SNew(SVerticalBox).spacing(4);
        *helpBox << SNew(STextBlock).text("Sky Builder Tool").bold().fontSize(13).color(editor::EditorColors::TextSecondary);
        *helpBox << SNew(STextBlock).text("Quickly customize procedural atmospheric lighting, apply cinematic presets ('Sunny AAA Day', 'Cyberpunk Night', 'Golden Hour Sunset', 'Horror Fog'), or export/import PostProcessProfile.json profiles across scenes.").color(editor::EditorColors::TextDisabled);

        *container << vSlot().autoHeight()[helpBox];

        auto scrollBox = SNew(SScrollBox);
        scrollBox->setContent(container.widget);

        return SNew(SVerticalBox)
            + vSlot().autoHeight()[
                SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(8)[
                    SNew(STextBlock).text("SKY BUILDER").bold().color(editor::EditorColors::TextSecondary)
                ]
            ]
            + vSlot().fill()[scrollBox];
    }

    void SkyBuilderPanel::ShowInTab(EditorUI* editor) {
        using namespace Engivix::UI;
        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) return;

        std::string tabId = "SkyBuilderTab";
        auto existing = mainNode->findTabById(tabId);
        if (existing) {
            mainNode->setActiveTab(existing);
            return;
        }

        auto content = SkyBuilderPanel::Build(editor);
        auto tab = SNew(SDockTab).tabId(tabId).title("Sky Builder").icon("sun").content(content).majorTab(true).widget;
        mainNode->addTab(tab, true);
    }

}