#include "AnimSequenceEditorPanel.h"
#include "EngivixUI/Runtime/Core/Declarative/Declarative.h"
#include "Editor/EditorUI.h"
#include "Editor/ContentBrowser/SContentBrowser.h"
#include "Editor/UI/Widgets/EditorCommonWidgets.h"
#include "EditorApp.h"
#include "Engivix/Application.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockNode.h"
#include "EngivixUI/Editor/Widgets/Docking/SDockTab.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Editor/Viewport/AssetViewportClient.h"
#include "Editor/ContentBrowser/SContentBrowser.h"

#if __has_include("Editor/Viewport/AnimViewportClient.h")
#include "Editor/Viewport/AnimViewportClient.h"
#define HAS_ANIM_VIEWPORT_CLIENT 1
#else
#define HAS_ANIM_VIEWPORT_CLIENT 0
#endif

#if __has_include("Engivix/Animation/SkeletalAnimation.h")
#include "Engivix/Animation/SkeletalAnimation.h"
#define HAS_SKELETAL_ANIMATION 1
#else
#define HAS_SKELETAL_ANIMATION 0
#endif

#include "EngivixUI/Runtime/Widgets/Layout/SVerticalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SHorizontalBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSplitter.h"
#include "EngivixUI/Runtime/Widgets/Layout/SScrollBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBorder.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"
#include "EngivixUI/Runtime/Widgets/Text/STextBlock.h"
#include "EngivixUI/Runtime/Widgets/Buttons/SButton.h"
#include "EngivixUI/Runtime/Widgets/Input/SSlider.h"
#include "EngivixUI/Runtime/Widgets/Input/SEditableText.h"
#include "EngivixUI/Runtime/Widgets/Input/SCheckbox.h"
#include "EngivixUI/Runtime/Widgets/Input/SComboBox.h"
#include "EngivixUI/Runtime/Widgets/Visual/SIcon.h"

#include <nlohmann/json.hpp>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cmath>

namespace Engivix {

    namespace fs = std::filesystem;

    std::unordered_map<std::string, std::shared_ptr<AnimSequenceEditorPanel::State>> AnimSequenceEditorPanel::s_ActiveEditors;

    void AnimSequenceEditorPanel::State::MarkDirty() {
        IsDirty = true;
        if (auto tab = DockTab.lock()) {
            tab->setDirty(true);
        }
    }

    void AnimSequenceEditorPanel::State::SetTime(float t) {
        if (Duration > 0.0f) {
            CurrentTime = std::clamp(t, 0.0f, Duration);
        } else {
            CurrentTime = std::max(0.0f, t);
        }
        CurrentFrame = std::clamp(static_cast<int>(std::round(CurrentTime * TicksPerSecond)), 0, TotalFrames);

        if (ScrubberSlider) {
            ScrubberSlider->value(CurrentTime);
            ScrubberSlider->invalidate(Engivix::UI::EInvalidateReason::Paint, false);
        }

        std::stringstream ssTime;
        ssTime << std::fixed << std::setprecision(2) << CurrentTime << "s / " 
               << std::fixed << std::setprecision(2) << Duration << "s (" 
               << static_cast<int>(TicksPerSecond) << " FPS)";
        if (TimeIndicatorText) {
            TimeIndicatorText->text("Time: " + ssTime.str());
        }

        if (FrameIndicatorText) {
            FrameIndicatorText->text("Frame: " + std::to_string(CurrentFrame) + " / " + std::to_string(TotalFrames));
        }

#if HAS_ANIM_VIEWPORT_CLIENT
        if (ViewportClient) {
            auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(ViewportClient);
            if (animClient) {
                animClient->SetTime(CurrentTime);
            }
        }
#endif
    }

    void AnimSequenceEditorPanel::State::StepFrame(int deltaFrames) {
        float frameDt = (TicksPerSecond > 0.0f) ? (1.0f / TicksPerSecond) : (1.0f / 30.0f);
        float newTime = CurrentTime + deltaFrames * frameDt;
        if (IsLooping && Duration > 0.0f) {
            if (newTime > Duration) newTime = 0.0f;
            else if (newTime < 0.0f) newTime = Duration;
        }
        SetTime(newTime);
    }

    void AnimSequenceEditorPanel::State::TogglePlay() {
        IsPlaying = !IsPlaying;
        if (PlayPauseBtn) {
            PlayPauseBtn->text(IsPlaying ? "|| PAUSE" : "> PLAY");
            PlayPauseBtn->color(IsPlaying ? glm::vec4(0.70f, 0.40f, 0.10f, 1.0f) : glm::vec4(0.12f, 0.58f, 0.28f, 1.0f));
        }
#if HAS_ANIM_VIEWPORT_CLIENT
        if (ViewportClient) {
            auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(ViewportClient);
            if (animClient) {
                if (IsPlaying) animClient->Play();
                else animClient->Pause();
            }
        }
#endif
    }

    void AnimSequenceEditorPanel::State::AddNotify(const std::string& name, float time, const std::string& payload) {
        AnimNotifyUIItem item;
        item.Name = name;
        item.TimeStamp = std::clamp(time, 0.0f, Duration);
        item.Payload = payload;
        Notifies.push_back(item);
        MarkDirty();

        // Refresh notify UI container
        if (NotifiesBox) {
            using namespace Engivix::UI;
            NotifiesBox->clearSlots();
            for (size_t i = 0; i < Notifies.size(); ++i) {
                const auto& notif = Notifies[i];
                auto badge = SNew(SHorizontalBox).spacing(6);

                badge->addSlot(
                    SNew(SIcon).iconName("bell").iconSize(13).color(glm::vec4(0.95f, 0.70f, 0.15f, 1.0f))
                ).autoWidth().vCenter();

                badge->addSlot(
                    SNew(STextBlock).text(notif.Name).fontSize(11).bold().color(editor::EditorColors::TextPrimary)
                ).autoWidth().vCenter();

                std::stringstream ssT;
                ssT << "@ " << std::fixed << std::setprecision(2) << notif.TimeStamp << "s";
                badge->addSlot(
                    SNew(STextBlock).text(ssT.str()).fontSize(10).color(editor::EditorColors::TextSecondary)
                ).autoWidth().vCenter();

                if (!notif.Payload.empty()) {
                    badge->addSlot(
                        SNew(STextBlock).text("[" + notif.Payload + "]").fontSize(10).color(glm::vec4(0.4f, 0.8f, 0.5f, 1.0f))
                    ).autoWidth().vCenter();
                }

                badge->addSlot(SNew(SSpacer)).fill();

                size_t idx = i;
                auto thisState = this;
                badge->addSlot(
                    SNew(SButton).text("x").padding(4, 1).color(glm::vec4(0.45f, 0.15f, 0.15f, 1.0f))
                    .onClicked([thisState, idx]() {
                        thisState->RemoveNotify(idx);
                    })
                ).autoWidth().vCenter();

                auto border = SNew(SBorder)
                    .backgroundColor(glm::vec4(0.14f, 0.15f, 0.18f, 1.0f))
                    .borderColor(glm::vec4(0.25f, 0.28f, 0.35f, 1.0f))
                    .cornerRadius(3)
                    .padding(6, 3);
                border->setContent(badge);

                *NotifiesBox << vSlot().autoHeight()[border];
            }
        }
    }

    void AnimSequenceEditorPanel::State::RemoveNotify(size_t index) {
        if (index < Notifies.size()) {
            Notifies.erase(Notifies.begin() + index);
            MarkDirty();
            AddNotify("", 0.0f); // trigger rebuild of UI list without adding new
            Notifies.pop_back();
        }
    }

    // Default Humanoid Bone Roster (UE5 / Persona style)
    static const std::vector<std::pair<std::string, int>> s_DefaultHumanoidBones = {
        { "Root", 0 },
        { "Hips", 1 },
        { "Spine", 2 },
        { "Spine1", 3 },
        { "Spine2", 4 },
        { "Chest", 5 },
        { "Neck", 6 },
        { "Head", 7 },
        { "LeftShoulder", 5 },
        { "LeftArm", 6 },
        { "LeftForeArm", 7 },
        { "LeftHand", 8 },
        { "RightShoulder", 5 },
        { "RightArm", 6 },
        { "RightForeArm", 7 },
        { "RightHand", 8 },
        { "LeftUpLeg", 2 },
        { "LeftLeg", 3 },
        { "LeftFoot", 4 },
        { "LeftToeBase", 5 },
        { "RightUpLeg", 2 },
        { "RightLeg", 3 },
        { "RightFoot", 4 },
        { "RightToeBase", 5 }
    };

    Ref<Engivix::UI::SWidget> AnimSequenceEditorPanel::Build(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;

        state->Editor = editor;

        // Ensure default bones if empty
        if (state->BoneNames.empty()) {
            for (const auto& [name, depth] : s_DefaultHumanoidBones) {
                state->BoneNames.push_back(name);
            }
        }

        // =========================================================================
        // 1. Top Ribbon / Menu & Title Bar
        // =========================================================================
        auto ribbonBox = SNew(SHorizontalBox).spacing(8);

        ribbonBox->addSlot(
            SNew(SIcon).iconName("film").iconSize(18).color(editor::EditorColors::PrimaryBlue)
        ).autoWidth().vCenter();

        std::string fileName = fs::path(state->CurrentFilePath).filename().string();
        if (fileName.empty()) fileName = state->AnimName + ".exanim";
        ribbonBox->addSlot(
            SNew(STextBlock).text("Persona Studio: " + fileName).fontSize(13).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();

        ribbonBox->addSlot(SNew(SSpacer)).fill();

        // Save Sequence button
        ribbonBox->addSlot(
            SNew(SButton).text("Save Sequence").padding(10, 4).color(glm::vec4(0.12f, 0.50f, 0.28f, 1.0f))
            .onClicked([state]() {
                SaveAsset(state);
            })
        ).autoWidth().vCenter();

        // Reimport button
        ribbonBox->addSlot(
            SNew(SButton).text("Reimport").padding(8, 4).color(glm::vec4(0.20f, 0.22f, 0.26f, 1.0f))
            .onClicked([state, editor]() {
                if (!state->CurrentFilePath.empty() && fs::exists(state->CurrentFilePath)) {
                    OpenAsset(editor, state->CurrentFilePath);
                }
            })
        ).autoWidth().vCenter();

        // Add Notify button
        ribbonBox->addSlot(
            SNew(SButton).text("+ Add Notify").padding(8, 4).color(glm::vec4(0.80f, 0.50f, 0.12f, 1.0f))
            .onClicked([state]() {
                std::string notifName = "Notify_" + std::to_string(state->Notifies.size() + 1);
                state->AddNotify(notifName, state->CurrentTime, "");
            })
        ).autoWidth().vCenter();

        auto ribbonBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundLight)
            .borderColor(editor::EditorColors::BorderSubtle)
            .borderThickness(1.0f)
            .cornerRadius(4)
            .padding(10, 6);
        ribbonBorder->setContent(ribbonBox);

        // =========================================================================
        // 2. Left Column: Skeleton Tree & Selected Bone Inspector
        // =========================================================================
        auto leftColumn = SNew(SVerticalBox).spacing(8).padding(6);

        auto skeletonHeader = SNew(SHorizontalBox).spacing(6);
        skeletonHeader->addSlot(
            SNew(SIcon).iconName("git-branch").iconSize(14).color(editor::EditorColors::PrimaryBlue)
        ).autoWidth().vCenter();
        skeletonHeader->addSlot(
            SNew(STextBlock).text("SKELETON TREE").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();
        skeletonHeader->addSlot(SNew(SSpacer)).fill();
        skeletonHeader->addSlot(
            SNew(STextBlock).text("(" + std::to_string(state->BoneNames.size()) + " bones)").fontSize(10).color(editor::EditorColors::TextSecondary)
        ).autoWidth().vCenter();
        *leftColumn << vSlot().autoHeight()[skeletonHeader];

        // Search Filter Field
        auto searchBox = SNew(SEditableText)
            .placeholder("Search bones...")
            .widget;
        auto searchBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(3)
            .padding(6, 4);
        searchBorder->setContent(searchBox);
        *leftColumn << vSlot().autoHeight()[searchBorder];

        // Bone Hierarchy Tree Box
        state->SkeletonTreeBox = SNew(SVerticalBox).spacing(2).widget;

        auto selectedBoneNameLabel = SNew(STextBlock)
            .text("Selected: " + state->SelectedBone)
            .fontSize(11).bold().color(glm::vec4(0.35f, 0.85f, 1.0f, 1.0f))
            .widget;

        for (const auto& boneName : state->BoneNames) {
            int depth = 0;
            for (const auto& [name, d] : s_DefaultHumanoidBones) {
                if (name == boneName) { depth = d; break; }
            }

            auto boneRow = SNew(SHorizontalBox).spacing(4);
            if (depth > 0) {
                boneRow->addSlot(SNew(SSpacer).width(static_cast<float>(depth * 12))).autoWidth();
                boneRow->addSlot(
                    SNew(STextBlock).text("|--").fontSize(10).color(editor::EditorColors::TextDisabled)
                ).autoWidth().vCenter();
            }

            boneRow->addSlot(
                SNew(SIcon).iconName("circle").iconSize(8).color(depth == 0 ? editor::EditorColors::PrimaryBlue : glm::vec4(0.4f, 0.7f, 0.9f, 0.8f))
            ).autoWidth().vCenter();

            bool isSelected = (boneName == state->SelectedBone);
            glm::vec4 textColor = isSelected ? glm::vec4(0.30f, 0.85f, 1.0f, 1.0f) : editor::EditorColors::TextPrimary;

            boneRow->addSlot(
                SNew(SButton).text(boneName).padding(4, 2)
                .color(isSelected ? glm::vec4(0.12f, 0.35f, 0.60f, 0.8f) : glm::vec4(0.0f))
                .onClicked([state, boneName, selectedBoneNameLabel]() {
                    state->SelectedBone = boneName;
                    selectedBoneNameLabel->text("Selected: " + boneName);
#if HAS_ANIM_VIEWPORT_CLIENT
                    if (state->ViewportClient) {
                        auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(state->ViewportClient);
                        if (animClient) animClient->SetHighlightedBone(boneName);
                    }
#endif
                })
            ).fill().vCenter();

            *state->SkeletonTreeBox << vSlot().autoHeight()[boneRow];
        }

        auto treeScrollBox = SNew(SScrollBox)[state->SkeletonTreeBox];
        *leftColumn << vSlot().fill()[
            SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(6)[treeScrollBox]
        ];

        // Selected Bone Transform Details Card
        auto boneCard = SNew(SVerticalBox).spacing(4);
        *boneCard << vSlot().autoHeight()[selectedBoneNameLabel];
        *boneCard << vSlot().autoHeight()[
            SNew(STextBlock).text("Loc: (0.00, 0.00, 0.00)").fontSize(10).color(editor::EditorColors::TextSecondary)
        ];
        *boneCard << vSlot().autoHeight()[
            SNew(STextBlock).text("Rot: (0.00 deg, 0.00 deg, 0.00 deg)").fontSize(10).color(editor::EditorColors::TextSecondary)
        ];
        *boneCard << vSlot().autoHeight()[
            SNew(STextBlock).text("Scale: (1.00, 1.00, 1.00)").fontSize(10).color(editor::EditorColors::TextSecondary)
        ];

        auto boneCardBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::PanelBackground)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(8, 6);
        boneCardBorder->setContent(boneCard);
        *leftColumn << vSlot().autoHeight()[boneCardBorder];

        // =========================================================================
        // 3. Center Column: 3D AnimViewport (Top) + Interactive Timeline (Bottom)
        // =========================================================================
        auto centerTopViewportSection = SNew(SVerticalBox).spacing(4);

        // Viewport Toolbar
        auto vpToolbar = SNew(SHorizontalBox).spacing(6);

        vpToolbar->addSlot(
            SNew(SIcon).iconName("eye").iconSize(14).color(editor::EditorColors::TextSecondary)
        ).autoWidth().vCenter();
        vpToolbar->addSlot(
            SNew(STextBlock).text("3D Animation Viewport").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();

        vpToolbar->addSlot(SNew(SSpacer)).fill();

        // Show Bones Toggle Button
        auto showBonesBtn = SNew(SButton).text(state->ShowBones ? "Bones: ON" : "Bones: OFF").padding(8, 3)
            .color(state->ShowBones ? glm::vec4(0.12f, 0.45f, 0.85f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([state]() {
                state->ShowBones = !state->ShowBones;
#if HAS_ANIM_VIEWPORT_CLIENT
                if (state->ViewportClient) {
                    auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(state->ViewportClient);
                    if (animClient) animClient->SetShowBones(state->ShowBones);
                }
#endif
            });
        vpToolbar->addSlot(showBonesBtn).autoWidth().vCenter();

        // Grid Toggle Button
        auto gridBtn = SNew(SButton).text(state->ShowGrid ? "Grid: ON" : "Grid: OFF").padding(8, 3)
            .color(state->ShowGrid ? glm::vec4(0.15f, 0.40f, 0.65f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([state]() {
                state->ShowGrid = !state->ShowGrid;
#if HAS_ANIM_VIEWPORT_CLIENT
                if (state->ViewportClient) {
                    auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(state->ViewportClient);
                    if (animClient) animClient->SetShowGrid(state->ShowGrid);
                }
#endif
            });
        vpToolbar->addSlot(gridBtn).autoWidth().vCenter();

        // View Mode Toggle (Lit / Unlit / Wireframe)
        auto viewModeBtn = SNew(SButton).text("View: Lit").padding(8, 3)
            .color(glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([state]() {
                state->ViewMode = (state->ViewMode + 1) % 3;
#if HAS_ANIM_VIEWPORT_CLIENT
                if (state->ViewportClient) {
                    auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(state->ViewportClient);
                    if (animClient) animClient->SetViewMode(static_cast<EAnimViewportViewMode>(state->ViewMode));
                }
#endif
            });
        vpToolbar->addSlot(viewModeBtn).autoWidth().vCenter();

        // Reset Camera Button
        auto resetCamBtn = SNew(SButton).text("Reset Camera").padding(8, 3)
            .color(glm::vec4(0.20f, 0.22f, 0.25f, 1.0f))
            .onClicked([state]() {
#if HAS_ANIM_VIEWPORT_CLIENT
                if (state->ViewportClient) {
                    auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(state->ViewportClient);
                    if (animClient) animClient->ResetCamera();
                }
#endif
            });
        vpToolbar->addSlot(resetCamBtn).autoWidth().vCenter();

        auto vpToolbarBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundLight)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(3)
            .padding(6, 4);
        vpToolbarBorder->setContent(vpToolbar);
        *centerTopViewportSection << vSlot().autoHeight()[vpToolbarBorder];

        // 3D Viewport Client & Widget Instantiation
        std::shared_ptr<IViewportClient> client;
#if HAS_ANIM_VIEWPORT_CLIENT
        client = std::make_shared<AnimViewportClient>();
        if (!state->CurrentFilePath.empty()) {
            auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(client);
            if (animClient) {
                animClient->LoadAnimationClip(state->CurrentFilePath);
                animClient->SetShowBones(state->ShowBones);
            }
        }
#else
        client = std::make_shared<AssetViewportClient>();
#endif
        state->ViewportClient = client;

        Engivix::FramebufferSpecification fbSpec;
        fbSpec.Width = 800;
        fbSpec.Height = 600;
        fbSpec.Attachments = { Engivix::FramebufferTextureFormat::RGBA8, Engivix::FramebufferTextureFormat::Depth };
        auto fb = Engivix::Framebuffer::Create(fbSpec);
        state->ViewportWidget = SNew(SViewportWidget, client, fb).widget;

        auto vpBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.04f, 0.05f, 0.07f, 1.0f))
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(2);
        vpBorder->setContent(state->ViewportWidget);
        *centerTopViewportSection << vSlot().fill()[vpBorder];

        // =========================================================================
        // Center Bottom: Interactive Timeline, Transport & Notifies
        // =========================================================================
        auto centerBottomTimelineSection = SNew(SVerticalBox).spacing(8).padding(6);

        // Transport Controls Row
        auto transportRow = SNew(SHorizontalBox).spacing(6);

        // [ |<< ] First Frame
        transportRow->addSlot(
            SNew(SButton).text("|<<").padding(8, 4).color(glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
            .onClicked([state]() {
                state->SetTime(0.0f);
            })
        ).autoWidth().vCenter();

        // [ < ] Step Frame Back
        transportRow->addSlot(
            SNew(SButton).text("<").padding(8, 4).color(glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
            .onClicked([state]() {
                state->StepFrame(-1);
            })
        ).autoWidth().vCenter();

        // [ > PLAY / || PAUSE ]
        state->PlayPauseBtn = SNew(SButton)
            .text(state->IsPlaying ? "|| PAUSE" : "> PLAY")
            .padding(14, 5)
            .color(state->IsPlaying ? glm::vec4(0.70f, 0.40f, 0.10f, 1.0f) : glm::vec4(0.12f, 0.58f, 0.28f, 1.0f))
            .onClicked([state]() {
                state->TogglePlay();
            }).widget;
        transportRow->addSlot(state->PlayPauseBtn).autoWidth().vCenter();

        // [ > ] Step Frame Forward
        transportRow->addSlot(
            SNew(SButton).text(">").padding(8, 4).color(glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
            .onClicked([state]() {
                state->StepFrame(1);
            })
        ).autoWidth().vCenter();

        // [ >>| ] Last Frame
        transportRow->addSlot(
            SNew(SButton).text(">>|").padding(8, 4).color(glm::vec4(0.18f, 0.20f, 0.24f, 1.0f))
            .onClicked([state]() {
                state->SetTime(state->Duration);
            })
        ).autoWidth().vCenter();

        // [ LOOP ] Toggle
        transportRow->addSlot(
            SNew(SButton).text("LOOP").padding(8, 4)
            .color(state->IsLooping ? glm::vec4(0.15f, 0.45f, 0.75f, 1.0f) : glm::vec4(0.20f, 0.22f, 0.24f, 1.0f))
            .onClicked([state]() {
                state->IsLooping = !state->IsLooping;
            })
        ).autoWidth().vCenter();

        transportRow->addSlot(SNew(SSpacer).width(10.0f)).autoWidth();

        // Playback Speed Pills: 0.1x, 0.25x, 0.5x, 1.0x, 2.0x
        transportRow->addSlot(
            SNew(STextBlock).text("Speed:").fontSize(11).color(editor::EditorColors::TextSecondary)
        ).autoWidth().vCenter();

        std::vector<float> speeds = { 0.1f, 0.25f, 0.5f, 1.0f, 2.0f };
        for (float spd : speeds) {
            std::stringstream ssSpd;
            ssSpd << spd << "x";
            transportRow->addSlot(
                SNew(SButton).text(ssSpd.str()).padding(6, 2)
                .color(std::abs(state->PlaybackSpeed - spd) < 0.01f ? glm::vec4(0.12f, 0.50f, 0.85f, 1.0f) : glm::vec4(0.18f, 0.20f, 0.22f, 1.0f))
                .onClicked([state, spd]() {
                    state->PlaybackSpeed = spd;
#if HAS_ANIM_VIEWPORT_CLIENT
                    if (state->ViewportClient) {
                        auto animClient = std::dynamic_pointer_cast<AnimViewportClient>(state->ViewportClient);
                        if (animClient) animClient->SetPlaybackSpeed(spd);
                    }
#endif
                })
            ).autoWidth().vCenter();
        }

        transportRow->addSlot(SNew(SSpacer)).fill();

        // Frame and Time Indicators
        state->FrameIndicatorText = SNew(STextBlock)
            .text("Frame: " + std::to_string(state->CurrentFrame) + " / " + std::to_string(state->TotalFrames))
            .fontSize(11).bold().color(editor::EditorColors::TextPrimary).widget;
        transportRow->addSlot(state->FrameIndicatorText).autoWidth().vCenter();

        std::stringstream ssT;
        ssT << std::fixed << std::setprecision(2) << state->CurrentTime << "s / " 
            << std::fixed << std::setprecision(2) << state->Duration << "s (" 
            << static_cast<int>(state->TicksPerSecond) << " FPS)";
        state->TimeIndicatorText = SNew(STextBlock)
            .text("Time: " + ssT.str())
            .fontSize(11).bold().color(glm::vec4(0.35f, 0.85f, 1.0f, 1.0f)).widget;
        transportRow->addSlot(state->TimeIndicatorText).autoWidth().vCenter();

        *centerBottomTimelineSection << vSlot().autoHeight()[transportRow];

        // Scrubber Slider
        state->ScrubberSlider = SNew(SSlider)
            .min(0.0f)
            .max(state->Duration > 0.0f ? state->Duration : 1.0f)
            .value(state->CurrentTime)
            .onValueChanged([state](float val) {
                state->SetTime(val);
            }).widget;

        auto sliderBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::BackgroundDark)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(3)
            .padding(6, 4);
        sliderBorder->setContent(state->ScrubberSlider);
        *centerBottomTimelineSection << vSlot().autoHeight()[sliderBorder];

        // Notifies Track Section
        auto notifHeaderRow = SNew(SHorizontalBox).spacing(6);
        notifHeaderRow->addSlot(
            SNew(SIcon).iconName("bell").iconSize(14).color(glm::vec4(0.95f, 0.70f, 0.15f, 1.0f))
        ).autoWidth().vCenter();
        notifHeaderRow->addSlot(
            SNew(STextBlock).text("NOTIFIES TRACK").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();
        notifHeaderRow->addSlot(SNew(SSpacer)).fill();

        notifHeaderRow->addSlot(
            SNew(SButton).text("+ Add Notify Here").padding(6, 2).color(glm::vec4(0.70f, 0.45f, 0.10f, 1.0f))
            .onClicked([state]() {
                std::string notifName = "Footstep_" + std::to_string(state->Notifies.size() + 1);
                state->AddNotify(notifName, state->CurrentTime, "");
            })
        ).autoWidth().vCenter();
        *centerBottomTimelineSection << vSlot().autoHeight()[notifHeaderRow];

        // Notifies Visual Box
        state->NotifiesBox = SNew(SVerticalBox).spacing(4).widget;
        if (state->Notifies.empty()) {
            // Default sample notifies
            AnimNotifyUIItem n1; n1.Name = "Footstep_L"; n1.TimeStamp = 0.50f;
            AnimNotifyUIItem n2; n2.Name = "Footstep_R"; n2.TimeStamp = 1.50f;
            state->Notifies.push_back(n1);
            state->Notifies.push_back(n2);
        }
        state->AddNotify("", 0.0f); // Triggers visual rebuild of NotifiesBox
        state->Notifies.pop_back();

        auto notifScroll = SNew(SScrollBox)[state->NotifiesBox];
        auto notifTrackBorder = SNew(SBorder)
            .backgroundColor(glm::vec4(0.10f, 0.11f, 0.13f, 1.0f))
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(6);
        notifTrackBorder->setContent(notifScroll);
        *centerBottomTimelineSection << vSlot().fill()[notifTrackBorder];

        // Assemble Center Column Vertical Splitter
        auto centerColumn = SNew(SSplitter).orientation(ESplitDirection::Vertical)
            + sSlot().fill(0.68f)[centerTopViewportSection]
            + sSlot().fill(0.32f)[centerBottomTimelineSection];

        // =========================================================================
        // 4. Right Column: Asset Details Inspector
        // =========================================================================
        auto rightColumn = SNew(SVerticalBox).spacing(10).padding(8);

        auto detailsHeader = SNew(SHorizontalBox).spacing(6);
        detailsHeader->addSlot(
            SNew(SIcon).iconName("sliders").iconSize(14).color(editor::EditorColors::PrimaryBlue)
        ).autoWidth().vCenter();
        detailsHeader->addSlot(
            SNew(STextBlock).text("ASSET DETAILS").fontSize(11).bold().color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();
        *rightColumn << vSlot().autoHeight()[detailsHeader];

        // Animation Name
        auto nameCol = SNew(SVerticalBox).spacing(3);
        *nameCol << vSlot().autoHeight()[
            SNew(STextBlock).text("Animation Name:").fontSize(10).bold().color(editor::EditorColors::TextSecondary)
        ];
        auto nameEdit = SNew(SEditableText)
            .text(state->AnimName)
            .onTextChanged([state](const std::string& val) {
                state->AnimName = val;
                state->MarkDirty();
            }).widget;
        auto nameBorder = SNew(SBorder).backgroundColor(editor::EditorColors::BackgroundDark).padding(6, 4)[nameEdit];
        *nameCol << vSlot().autoHeight()[nameBorder];
        *rightColumn << vSlot().autoHeight()[nameCol];

        // File Path
        auto pathCol = SNew(SVerticalBox).spacing(3);
        *pathCol << vSlot().autoHeight()[
            SNew(STextBlock).text("File Path:").fontSize(10).bold().color(editor::EditorColors::TextSecondary)
        ];
        std::string dispPath = state->CurrentFilePath.empty() ? "(Unsaved New Sequence)" : state->CurrentFilePath;
        *pathCol << vSlot().autoHeight()[
            SNew(STextBlock).text(dispPath).fontSize(10).color(editor::EditorColors::TextDisabled)
        ];
        *rightColumn << vSlot().autoHeight()[pathCol];

        // Metrics Grid (Duration, Frame Count, Sample Rate)
        auto metricsBorder = SNew(SBorder)
            .backgroundColor(editor::EditorColors::PanelBackground)
            .borderColor(editor::EditorColors::BorderSubtle)
            .cornerRadius(4)
            .padding(8);
        auto metricsBox = SNew(SVerticalBox).spacing(4);

        std::stringstream ssDur;
        ssDur << std::fixed << std::setprecision(2) << state->Duration << " s";
        *metricsBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Duration: " + ssDur.str()).fontSize(10).color(editor::EditorColors::TextPrimary)
        ];
        *metricsBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Frame Count: " + std::to_string(state->TotalFrames) + " frames").fontSize(10).color(editor::EditorColors::TextPrimary)
        ];
        *metricsBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Sample Rate: " + std::to_string(static_cast<int>(state->TicksPerSecond)) + " FPS").fontSize(10).color(editor::EditorColors::TextPrimary)
        ];
        *metricsBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Bone Channels: " + std::to_string(state->BoneNames.size()) + " bones").fontSize(10).color(editor::EditorColors::TextPrimary)
        ];
        metricsBorder->setContent(metricsBox);
        *rightColumn << vSlot().autoHeight()[metricsBorder];

        // Root Motion Toggle
        auto rmRow = SNew(SHorizontalBox).spacing(6);
        auto rmCheckbox = SNew(SCheckbox).widget;
        rmCheckbox->isChecked(state->RootMotion);
        rmCheckbox->onCheckStateChanged([state](bool checked) {
            state->RootMotion = checked;
            state->MarkDirty();
        });
        rmRow->addSlot(rmCheckbox).autoWidth().vCenter();
        rmRow->addSlot(
            SNew(STextBlock).text("Enable Root Motion").fontSize(11).color(editor::EditorColors::TextPrimary)
        ).autoWidth().vCenter();
        *rightColumn << vSlot().autoHeight()[rmRow];

        // Target Skeleton Selector
        auto skelBox = SNew(SVerticalBox).spacing(3);
        *skelBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Target Skeleton:").fontSize(10).bold().color(editor::EditorColors::TextSecondary)
        ];
        auto skelCombo = SNew(SComboBox).widget;
        skelCombo->addItem("SMPL-X Humanoid (52 Bones)");
        skelCombo->addItem("Unitree G1 Humanoid Robot (29 DoF)");
        skelCombo->addItem("Unitree H1 Robot (19 DoF)");
        skelCombo->addItem("Custom Humanoid Skeleton");
        skelCombo->selectIndex(0);
        *skelBox << vSlot().autoHeight()[skelCombo];
        *rightColumn << vSlot().autoHeight()[skelBox];

        // Preview Mesh Selector
        auto meshBox = SNew(SVerticalBox).spacing(3);
        *meshBox << vSlot().autoHeight()[
            SNew(STextBlock).text("Preview Mesh:").fontSize(10).bold().color(editor::EditorColors::TextSecondary)
        ];
        auto meshCombo = SNew(SComboBox).widget;
        meshCombo->addItem("Default Humanoid Character");
        meshCombo->addItem("Unitree G1 Robot Rig");
        meshCombo->addItem("Skeleton Wireframe Bones");
        meshCombo->selectIndex(0);
        *meshBox << vSlot().autoHeight()[meshCombo];
        *rightColumn << vSlot().autoHeight()[meshBox];

        *rightColumn << vSlot().fill()[SNew(SSpacer)];

        // Save Sequence Button at bottom of Right Column
        *rightColumn << vSlot().autoHeight()[
            SNew(SButton).text("Save Sequence (.exanim)").padding(10, 8).color(glm::vec4(0.06f, 0.52f, 0.28f, 1.0f))
            .onClicked([state]() {
                SaveAsset(state);
            })
        ];

        auto rightScrollBox = SNew(SScrollBox)[rightColumn];

        // =========================================================================
        // 5. Assemble Main 3-Column Horizontal Workspace Splitter
        // =========================================================================
        auto mainWorkspace = SNew(SSplitter).orientation(ESplitDirection::Horizontal)
            + sSlot().fill(0.20f)[
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(4)[leftColumn]
            ]
            + sSlot().fill(0.60f)[centerColumn.widget]
            + sSlot().fill(0.20f)[
                SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(4)[rightScrollBox]
            ];

        // Overall Root Layout
        auto rootVertical = SNew(SVerticalBox).spacing(6).padding(8);
        *rootVertical << vSlot().autoHeight()[ribbonBorder];
        *rootVertical << vSlot().fill()[mainWorkspace.widget];

        return rootVertical;
    }

    void AnimSequenceEditorPanel::ShowInTab(std::shared_ptr<State> state, EditorUI* editor) {
        using namespace Engivix::UI;

        if (!editor) return;

        auto mainNode = editor->GetState().MainDockNode.lock();
        if (!mainNode) {
            ENG_CORE_ERROR("AnimSequenceEditorPanel::ShowInTab: MainDockNode is null");
            return;
        }

        std::string fileName = fs::path(state->CurrentFilePath).filename().string();
        if (fileName.empty()) fileName = state->AnimName;
        std::string tabTitle = "Persona: " + fileName;
        std::string tabId = "AnimSeq_" + (state->CurrentFilePath.empty() ? state->AnimName : state->CurrentFilePath);

        if (auto existing = mainNode->findTabById(tabId)) {
            mainNode->setActiveTab(existing);
            return;
        }

        auto content = Build(state, editor);
        auto tab = SNew(SDockTab)
            .tabId(tabId)
            .title(tabTitle)
            .icon("film")
            .content(content)
            .majorTab(true)
            .widget;

        tab->setDirty(state->IsDirty);
        state->DockTab = tab;

        std::string curPath = state->CurrentFilePath;
        tab->onClosed([curPath](Ref<Engivix::UI::SDockTab>) {
            AnimSequenceEditorPanel::CloseAsset(curPath);
        });

        mainNode->addTab(tab, true);
    }

    void AnimSequenceEditorPanel::OpenAsset(EditorUI* editor, const std::string& filePath) {
        std::string absolutePath = filePath.empty() ? "" : fs::absolute(filePath).string();
        std::replace(absolutePath.begin(), absolutePath.end(), '\\', '/');

        if (!absolutePath.empty()) {
            auto it = s_ActiveEditors.find(absolutePath);
            if (it != s_ActiveEditors.end()) {
                ShowInTab(it->second, editor);
                return;
            }
        }

        auto state = std::make_shared<State>();
        state->CurrentFilePath = absolutePath;
        state->Editor = editor;

        if (!absolutePath.empty() && fs::exists(absolutePath)) {
            std::string ext = fs::path(absolutePath).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);

            state->AnimName = fs::path(absolutePath).stem().string();

            if (ext == ".exanim" || ext == ".anim") {
                try {
                    std::ifstream f(absolutePath);
                    if (f.is_open()) {
                        nlohmann::json j;
                        f >> j;

                        if (j.contains("name") && j["name"].is_string()) {
                            state->AnimName = j["name"].get<std::string>();
                        }
                        if (j.contains("duration") && j["duration"].is_number()) {
                            state->Duration = j["duration"].get<float>();
                        }
                        if (j.contains("fps") && j["fps"].is_number()) {
                            state->TicksPerSecond = j["fps"].get<float>();
                        }
                        if (j.contains("root_motion") && j["root_motion"].is_boolean()) {
                            state->RootMotion = j["root_motion"].get<bool>();
                        }
                        if (j.contains("tracks") && j["tracks"].is_object()) {
                            state->BoneNames.clear();
                            for (auto itTrack = j["tracks"].begin(); itTrack != j["tracks"].end(); ++itTrack) {
                                state->BoneNames.push_back(itTrack.key());
                            }
                        }
                        if (j.contains("notifies") && j["notifies"].is_array()) {
                            state->Notifies.clear();
                            for (const auto& item : j["notifies"]) {
                                AnimNotifyUIItem notif;
                                if (item.contains("name")) notif.Name = item["name"].get<std::string>();
                                if (item.contains("time")) notif.TimeStamp = item["time"].get<float>();
                                if (item.contains("payload")) notif.Payload = item["payload"].get<std::string>();
                                state->Notifies.push_back(notif);
                            }
                        }
                    }
                } catch (...) {
                    ENG_CORE_ERROR("AnimSequenceEditorPanel: Error parsing JSON animation file: {0}", absolutePath);
                }
            } else if (ext == ".bvh") {
                try {
                    std::ifstream f(absolutePath);
                    std::string line;
                    bool inMotion = false;
                    state->BoneNames.clear();

                    while (std::getline(f, line)) {
                        // Trim leading whitespace
                        size_t first = line.find_first_not_of(" \t\r\n");
                        if (first == std::string::npos) continue;
                        std::string trimmed = line.substr(first);

                        if (trimmed.rfind("ROOT", 0) == 0 || trimmed.rfind("JOINT", 0) == 0) {
                            std::stringstream ss(trimmed);
                            std::string token, bone;
                            ss >> token >> bone;
                            if (!bone.empty()) state->BoneNames.push_back(bone);
                        } else if (trimmed.rfind("Frames:", 0) == 0) {
                            inMotion = true;
                            std::stringstream ss(trimmed);
                            std::string token;
                            int totalF = 0;
                            ss >> token >> totalF;
                            state->TotalFrames = totalF;
                        } else if (trimmed.rfind("Frame Time:", 0) == 0) {
                            std::stringstream ss(trimmed);
                            std::string token1, token2;
                            float ft = 0.033333f;
                            ss >> token1 >> token2 >> ft;
                            if (ft > 0.0f) {
                                state->TicksPerSecond = 1.0f / ft;
                                state->Duration = state->TotalFrames * ft;
                            }
                        }
                    }
                } catch (...) {
                    ENG_CORE_ERROR("AnimSequenceEditorPanel: Error parsing BVH animation file: {0}", absolutePath);
                }
            }
        }

        // Calculate total frames if not parsed
        if (state->TotalFrames <= 0) {
            state->TotalFrames = static_cast<int>(std::round(state->Duration * state->TicksPerSecond));
        }

        if (!absolutePath.empty()) {
            s_ActiveEditors[absolutePath] = state;
        }

        ShowInTab(state, editor);
    }

    void AnimSequenceEditorPanel::SaveAsset(std::shared_ptr<State> state) {
        if (!state) return;

        std::string savePath = state->CurrentFilePath;
        if (savePath.empty()) {
            savePath = "Content/Animations/" + state->AnimName + ".exanim";
            if (Application::HasInstance() && Application::Get().IsEditor()) {
                auto& app = static_cast<EditorApp&>(Application::Get());
                std::string projPath = app.GetProjectManager().GetActiveProjectPath();
                if (!projPath.empty()) {
                    savePath = (fs::path(projPath).parent_path() / "Content" / "Animations" / (state->AnimName + ".exanim")).string();
                }
            }
            std::replace(savePath.begin(), savePath.end(), '\\', '/');
            state->CurrentFilePath = savePath;
        }

        try {
            fs::path parent = fs::path(savePath).parent_path();
            if (!parent.empty() && !fs::exists(parent)) {
                fs::create_directories(parent);
            }

            nlohmann::json j;
            j["name"] = state->AnimName;
            j["duration"] = state->Duration;
            j["fps"] = state->TicksPerSecond;
            j["root_motion"] = state->RootMotion;

            nlohmann::json tracksObj = nlohmann::json::object();
            for (const auto& bone : state->BoneNames) {
                nlohmann::json trackData;
                trackData["keyframes"] = {
                    { 0.0, 0, 1.0, 0 },
                    { state->Duration, 0, 1.0, 0 }
                };
                tracksObj[bone] = trackData;
            }
            j["tracks"] = tracksObj;

            nlohmann::json notifArray = nlohmann::json::array();
            for (const auto& notif : state->Notifies) {
                nlohmann::json n;
                n["name"] = notif.Name;
                n["time"] = notif.TimeStamp;
                n["payload"] = notif.Payload;
                notifArray.push_back(n);
            }
            j["notifies"] = notifArray;

            std::ofstream out(savePath);
            if (out.is_open()) {
                out << j.dump(2);
                out.close();

                state->IsDirty = false;
                if (auto tab = state->DockTab.lock()) {
                    tab->setDirty(false);
                }

                if (state->Editor) {
                    state->Editor->ShowNotification("Saved Persona Animation: " + state->AnimName, 1);
                    if (auto cb = state->Editor->GetContentBrowser()) {
                        cb->refresh();
                    }
                }
            }
        } catch (...) {
            ENG_CORE_ERROR("AnimSequenceEditorPanel::SaveAsset: Failed to save {0}", savePath);
            if (state->Editor) {
                state->Editor->ShowNotification("Failed to save animation sequence!", 2);
            }
        }
    }

    void AnimSequenceEditorPanel::CloseAsset(const std::string& filePath) {
        if (!filePath.empty()) {
            s_ActiveEditors.erase(filePath);
        }
    }

    void AnimSequenceEditorPanel::ClearActiveEditors() {
        s_ActiveEditors.clear();
    }

} // namespace Engivix
