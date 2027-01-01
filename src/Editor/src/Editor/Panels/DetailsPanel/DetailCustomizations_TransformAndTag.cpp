#include "DetailCustomizations_Internal.h"
#include "Editor/Viewport/SViewportWidget.h"
#include "Engivix/Core/Log.h"
#include "EngivixUI/Runtime/Widgets/Input/SSpinBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SBox.h"
#include "EngivixUI/Runtime/Widgets/Layout/SExpandableSection.h"
#include "EngivixUI/Runtime/Widgets/Layout/SSpacer.h"

namespace Engivix {
    class STransformDetailsPanel : public Engivix::UI::SCompoundWidget {
    public:
        void Construct(Entity entity, EditorUI* editor) {
            using namespace Engivix::UI;
            m_entity = entity;
            m_entityID = entity.GetHandle();
            m_editor = editor;

            if (!entity.HasComponent<TransformComponent>()) return;
            auto& tc = entity.GetComponent<TransformComponent>();
            m_lastLoc = tc.Translation;
            m_lastRot = glm::degrees(tc.Rotation);
            m_lastScale = tc.Scale;

            // 1. Location Input
            m_locInput = SNew(SVectorInput).components(SVectorInput::EComponents::XYZ).value({m_lastLoc.x, m_lastLoc.y, m_lastLoc.z}).widget;
            m_locInput->onValueChanged([this](const std::vector<float>& v) {
                if (m_isInternalUpdate || v.size() < 3) return;
                glm::vec3 val{v[0], v[1], v[2]};
                m_lastLoc = val;
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(m_entityID)) {
                        auto comp = s->GetRegistry().get<TransformComponent>(m_entityID);
                        comp.Translation = val;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<TransformComponent>>(s, m_entityID, comp));
                    }
                }
                updateResetStates();
                invalidateViewport();
            });

            // 2. Rotation Input
            m_rotInput = SNew(SVectorInput).components(SVectorInput::EComponents::XYZ).value({m_lastRot.x, m_lastRot.y, m_lastRot.z}).widget;
            m_rotInput->onValueChanged([this](const std::vector<float>& v) {
                if (m_isInternalUpdate || v.size() < 3) return;
                glm::vec3 deg{v[0], v[1], v[2]};
                m_lastRot = deg;
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(m_entityID)) {
                        auto comp = s->GetRegistry().get<TransformComponent>(m_entityID);
                        comp.Rotation = glm::radians(deg);
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<TransformComponent>>(s, m_entityID, comp));
                    }
                }
                updateResetStates();
                invalidateViewport();
            });

            // 3. Scale Input
            m_scaleInput = SNew(SVectorInput).components(SVectorInput::EComponents::XYZ).value({m_lastScale.x, m_lastScale.y, m_lastScale.z}).widget;
            m_scaleInput->onValueChanged([this](const std::vector<float>& v) {
                if (m_isInternalUpdate || v.size() < 3) return;
                glm::vec3 val{v[0], v[1], v[2]};
                if (m_isScaleLocked && glm::length(m_lastScale) > 0.0001f) {
                    if (std::abs(val.x - m_lastScale.x) > 0.0001f && std::abs(m_lastScale.x) > 0.0001f) {
                        float ratio = val.x / m_lastScale.x;
                        val.y = m_lastScale.y * ratio;
                        val.z = m_lastScale.z * ratio;
                    } else if (std::abs(val.y - m_lastScale.y) > 0.0001f && std::abs(m_lastScale.y) > 0.0001f) {
                        float ratio = val.y / m_lastScale.y;
                        val.x = m_lastScale.x * ratio;
                        val.z = m_lastScale.z * ratio;
                    } else if (std::abs(val.z - m_lastScale.z) > 0.0001f && std::abs(m_lastScale.z) > 0.0001f) {
                        float ratio = val.z / m_lastScale.z;
                        val.x = m_lastScale.x * ratio;
                        val.y = m_lastScale.y * ratio;
                    }
                    m_isInternalUpdate = true;
                    m_scaleInput->value({val.x, val.y, val.z});
                    m_isInternalUpdate = false;
                }
                m_lastScale = val;
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(m_entityID)) {
                        auto comp = s->GetRegistry().get<TransformComponent>(m_entityID);
                        comp.Scale = val;
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<TransformComponent>>(s, m_entityID, comp));
                    }
                }
                updateResetStates();
                invalidateViewport();
            });

            // Helper for Reset buttons
            auto createResetButton = [](Ref<SButton>& outBtn, Ref<SIcon>& outIcon, std::function<void()> onReset) {
                outIcon = SNew(SIcon).iconName("rotate-ccw").iconSize(11).color(glm::vec4(0.95f, 0.75f, 0.20f, 1.0f)).widget;
                outBtn = SNew(SButton).padding(2, 1).widthOverride(16.0f).heightOverride(16.0f)
                    .content(outIcon)
                    .onClicked(onReset).widget;
                outBtn->color(glm::vec4(0.0f));
                outBtn->normal().color(glm::vec4(0.0f));
                outBtn->hovered().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.08f));
                outBtn->clicked().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.15f));
            };

            createResetButton(m_resetLocBtn, m_resetLocIcon, [this]() {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(m_entityID)) {
                        auto comp = s->GetRegistry().get<TransformComponent>(m_entityID);
                        comp.Translation = {0.0f, 0.0f, 0.0f};
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<TransformComponent>>(s, m_entityID, comp));
                        m_lastLoc = {0.0f, 0.0f, 0.0f};
                        m_isInternalUpdate = true;
                        m_locInput->value({0.0f, 0.0f, 0.0f});
                        m_isInternalUpdate = false;
                        updateResetStates();
                        invalidateViewport();
                    }
                }
            });

            createResetButton(m_resetRotBtn, m_resetRotIcon, [this]() {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(m_entityID)) {
                        auto comp = s->GetRegistry().get<TransformComponent>(m_entityID);
                        comp.Rotation = {0.0f, 0.0f, 0.0f};
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<TransformComponent>>(s, m_entityID, comp));
                        m_lastRot = {0.0f, 0.0f, 0.0f};
                        m_isInternalUpdate = true;
                        m_rotInput->value({0.0f, 0.0f, 0.0f});
                        m_isInternalUpdate = false;
                        updateResetStates();
                        invalidateViewport();
                    }
                }
            });

            createResetButton(m_resetScaleBtn, m_resetScaleIcon, [this]() {
                if (auto s = Application::Get().GetActiveScene()) {
                    if (s->GetRegistry().valid(m_entityID)) {
                        auto comp = s->GetRegistry().get<TransformComponent>(m_entityID);
                        comp.Scale = {1.0f, 1.0f, 1.0f};
                        CommandHistory::ExecuteCommand(std::make_shared<ComponentReplaceCommand<TransformComponent>>(s, m_entityID, comp));
                        m_lastScale = {1.0f, 1.0f, 1.0f};
                        m_isInternalUpdate = true;
                        m_scaleInput->value({1.0f, 1.0f, 1.0f});
                        m_isInternalUpdate = false;
                        updateResetStates();
                        invalidateViewport();
                    }
                }
            });

            // Lock Aspect Ratio Button (UE5 Slate ComponentTransformDetails pattern: in label column next to Scale)
            m_lockIcon = SNew(SIcon).iconName("unlock").iconSize(12).color(editor::EditorColors::TextSecondary).widget;
            m_lockBtn = SNew(SButton).padding(2, 1).widthOverride(16.0f).heightOverride(16.0f)
                .content(m_lockIcon)
                .tooltip("When locked, all axis values scale together so the object maintains its proportions in all directions.")
                .onClicked([this]() {
                    m_isScaleLocked = !m_isScaleLocked;
                    if (m_lockIcon) {
                        m_lockIcon->iconName(m_isScaleLocked ? "lock" : "unlock", 12);
                        m_lockIcon->color(m_isScaleLocked ? glm::vec4(0.95f, 0.75f, 0.20f, 1.0f) : editor::EditorColors::TextSecondary);
                    }
                }).widget;
            m_lockBtn->color(glm::vec4(0.0f));
            m_lockBtn->normal().color(glm::vec4(0.0f));
            m_lockBtn->hovered().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.08f));
            m_lockBtn->clicked().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.15f));

            updateResetStates();

            auto transformContent = SNew(SVerticalBox).spacing(6);
            *transformContent
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(4)
                    + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Location").color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[m_locInput]
                    + hSlot().autoWidth().vCenter()[m_resetLocBtn]
                ]
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(4)
                    + hSlot().basis(PropertyLabelWidth).vCenter()[ SNew(SLabel).text("Rotation").color(editor::EditorColors::TextSecondary) ]
                    + hSlot().fill().vCenter()[m_rotInput]
                    + hSlot().autoWidth().vCenter()[m_resetRotBtn]
                ]
                + vSlot().autoHeight()[
                    SNew(SHorizontalBox).spacing(4)
                    + hSlot().basis(PropertyLabelWidth).vCenter()[
                        SNew(SHorizontalBox).spacing(3).vCenter()
                        + hSlot().autoWidth().vCenter()[ SNew(SLabel).text("Scale").color(editor::EditorColors::TextSecondary) ]
                        + hSlot().autoWidth().vCenter()[ m_lockBtn ]
                    ]
                    + hSlot().fill().vCenter()[m_scaleInput]
                    + hSlot().autoWidth().vCenter()[m_resetScaleBtn]
                ];

            // Mobility Segmented Control (UE5 Slate SSegmentedControl pattern)
            auto mobilityControl = SNew(SSegmentedBox<std::string>);
            mobilityControl->item("Static", "Static", "", "Static: Does not move in game. Precomputes lighting.")
                .item("Stationary", "Stationary", "", "Stationary: Can change intensity/color, but cannot move.")
                .item("Movable", "Movable", "", "Movable: Can be transformed and animated freely in game.")
                .selected("Movable")
                .onSelectionChanged([](const std::string& /*val*/) {});

            auto mobilityRow = SNew(SHorizontalBox).spacing(4).vCenter();
            *mobilityRow
                + hSlot().basis(PropertyLabelWidth).vCenter()[
                    SNew(STextBlock).text("Mobility").color(editor::EditorColors::TextSecondary).fontSize(11)
                ]
                + hSlot().fill().vCenter()[mobilityControl];
            *transformContent << vSlot().autoHeight().padding(0, 2, 0, 0)[mobilityRow];

            setContent(transformContent);
        }

        virtual bool needsTick() const override { return true; }

        virtual void onTick(float deltaTime) override {
            SCompoundWidget::onTick(deltaTime);

            auto s = Application::Get().GetActiveScene();
            if (!s || !s->GetRegistry().valid(m_entityID)) return;
            if (!s->GetRegistry().all_of<TransformComponent>(m_entityID)) return;

            const auto& tc = s->GetRegistry().get<TransformComponent>(m_entityID);
            glm::vec3 curLoc = tc.Translation;
            glm::vec3 curRot = glm::degrees(tc.Rotation);
            glm::vec3 curScale = tc.Scale;

            auto inputRouter = Engivix::UI::UIApplication::isSet() ? Engivix::UI::UIApplication::get().getInputRouter() : nullptr;
            auto focused = inputRouter ? inputRouter->getFocusedWidget() : nullptr;
            bool bAnyFocused = false;
            if (focused) {
                bAnyFocused = (focused.get() == this) || focused->hasAncestor(this);
            }

            if (!bAnyFocused) {
                if (glm::length(curLoc - m_lastLoc) > 0.0001f) {
                    m_lastLoc = curLoc;
                    m_isInternalUpdate = true;
                    if (m_locInput) m_locInput->value({curLoc.x, curLoc.y, curLoc.z});
                    m_isInternalUpdate = false;
                }
                if (glm::length(curRot - m_lastRot) > 0.0001f) {
                    m_lastRot = curRot;
                    m_isInternalUpdate = true;
                    if (m_rotInput) m_rotInput->value({curRot.x, curRot.y, curRot.z});
                    m_isInternalUpdate = false;
                }
                if (glm::length(curScale - m_lastScale) > 0.0001f) {
                    m_lastScale = curScale;
                    m_isInternalUpdate = true;
                    if (m_scaleInput) m_scaleInput->value({curScale.x, curScale.y, curScale.z});
                    m_isInternalUpdate = false;
                }
            }

            updateResetStates();
        }

    private:
        void invalidateViewport() {
            if (m_editor) {
                if (auto vp = m_editor->GetState().Viewport.lock()) {
                    vp->invalidate(Engivix::UI::SWidget::EInvalidateReason::Paint);
                }
            }
        }

        void updateResetStates() {
            using namespace Engivix::UI;
            bool bLocMod = (glm::length(m_lastLoc) > 0.0001f);
            bool bRotMod = (glm::length(m_lastRot) > 0.0001f);
            bool bScaleMod = (glm::length(m_lastScale - glm::vec3(1.0f)) > 0.0001f);

            auto updateBtn = [](Ref<SButton>& btn, Ref<SIcon>& icon, bool isMod, const std::string& tooltip) {
                if (!btn) return;
                btn->visibility(isMod ? EVisibility::Visible : EVisibility::Hidden);
                btn->enabled(isMod);
                btn->tooltip(isMod ? tooltip : "");
                if (icon) {
                    icon->color(isMod ? glm::vec4(0.95f, 0.75f, 0.20f, 1.0f) : glm::vec4(0.0f));
                }
            };

            updateBtn(m_resetLocBtn, m_resetLocIcon, bLocMod, "Reset Location to (0, 0, 0)");
            updateBtn(m_resetRotBtn, m_resetRotIcon, bRotMod, "Reset Rotation to (0, 0, 0)");
            updateBtn(m_resetScaleBtn, m_resetScaleIcon, bScaleMod, "Reset Scale to (1, 1, 1)");
        }

        Entity m_entity;
        entt::entity m_entityID = entt::null;
        EditorUI* m_editor = nullptr;

        Ref<Engivix::UI::SVectorInput> m_locInput;
        Ref<Engivix::UI::SVectorInput> m_rotInput;
        Ref<Engivix::UI::SVectorInput> m_scaleInput;

        Ref<Engivix::UI::SButton> m_resetLocBtn;
        Ref<Engivix::UI::SButton> m_resetRotBtn;
        Ref<Engivix::UI::SButton> m_resetScaleBtn;
        Ref<Engivix::UI::SIcon> m_resetLocIcon;
        Ref<Engivix::UI::SIcon> m_resetRotIcon;
        Ref<Engivix::UI::SIcon> m_resetScaleIcon;

        Ref<Engivix::UI::SButton> m_lockBtn;
        Ref<Engivix::UI::SIcon> m_lockIcon;
        bool m_isScaleLocked = false;

        glm::vec3 m_lastLoc{0.0f};
        glm::vec3 m_lastRot{0.0f};
        glm::vec3 m_lastScale{1.0f};
        bool m_isInternalUpdate = false;
    };

    void TransformCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        if (entity.HasComponent<TransformComponent>()) {
            ENG_INFO("DetailsPanel: Found TransformComponent");
            
            auto transformPanel = SNew(STransformDetailsPanel, entity, editor);

            auto transformSection = SNew(SExpandableSection);
            transformSection->title("Transform")
                .expanded(true)
                .headerColor(glm::vec4{0.145f, 0.145f, 0.155f, 1.0f})
                .contentWidget(
                    SNew(SBox).padding(6, 4, 4, 4)[transformPanel]
                );

            *detailsContent << vSlot().autoHeight()[transformSection];
        }
    }

    void TransformCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        std::weak_ptr<Scene> weakScene = scene;
        auto activeScene = DetailEditUtils::ResolveScene(weakScene);
        if (!activeScene || entities.empty()) return;

        auto& reg = activeScene->GetRegistry();
        std::vector<entt::entity> validEntities;
        validEntities.reserve(entities.size());
        for (entt::entity e : entities) {
            if (reg.valid(e) && reg.all_of<TransformComponent>(e)) {
                validEntities.push_back(e);
            }
        }
        if (validEntities.empty()) return;

        // Compute average transform values & mixed flags
        glm::vec3 sumPos(0.0f), sumRot(0.0f), sumScale(0.0f);
        const auto& firstTc = reg.get<TransformComponent>(validEntities.front());
        bool isMixedLoc = false, isMixedRot = false, isMixedScale = false;
        for (auto e : validEntities) {
            const auto& tc = reg.get<TransformComponent>(e);
            sumPos += tc.Translation;
            sumRot += tc.Rotation;
            sumScale += tc.Scale;
            if (glm::length(tc.Translation - firstTc.Translation) > 1e-4f) isMixedLoc = true;
            if (glm::length(tc.Rotation - firstTc.Rotation) > 1e-4f) isMixedRot = true;
            if (glm::length(tc.Scale - firstTc.Scale) > 1e-4f) isMixedScale = true;
        }
        const float invCount = 1.0f / static_cast<float>(validEntities.size());
        auto baselineAvgLoc = std::make_shared<glm::vec3>(sumPos * invCount);
        auto baselineAvgRotDeg = std::make_shared<glm::vec3>(glm::degrees(sumRot * invCount));
        auto baselineAvgScale = std::make_shared<glm::vec3>(sumScale * invCount);
        auto isInternalUpdate = std::make_shared<bool>(false);

        auto locSession = std::make_shared<DetailEditUtils::MultiEditSession<TransformComponent>>();
        auto rotSession = std::make_shared<DetailEditUtils::MultiEditSession<TransformComponent>>();
        auto sclSession = std::make_shared<DetailEditUtils::MultiEditSession<TransformComponent>>();

        auto locInput = SNew(SVectorInput).components(SVectorInput::EComponents::XYZ).value({baselineAvgLoc->x, baselineAvgLoc->y, baselineAvgLoc->z}).widget;
        auto rotInput = SNew(SVectorInput).components(SVectorInput::EComponents::XYZ).value({baselineAvgRotDeg->x, baselineAvgRotDeg->y, baselineAvgRotDeg->z}).widget;
        auto sclInput = SNew(SVectorInput).components(SVectorInput::EComponents::XYZ).value({baselineAvgScale->x, baselineAvgScale->y, baselineAvgScale->z}).widget;

        auto applyLocDelta = [weakScene, validEntities, locSession, baselineAvgLoc](const glm::vec3& val) {
            auto s = DetailEditUtils::ResolveScene(weakScene);
            if (!s) return;
            locSession->CaptureIfIdle(s, validEntities);
            const glm::vec3 delta = val - *baselineAvgLoc;
            auto& r = s->GetRegistry();
            for (const auto& [e, oldTc] : locSession->Baselines) {
                if (r.valid(e) && r.all_of<TransformComponent>(e)) {
                    r.get<TransformComponent>(e).Translation = oldTc.Translation + delta;
                    r.patch<TransformComponent>(e);
                }
            }
        };
        locInput->onValueChanged([applyLocDelta, isInternalUpdate](const std::vector<float>& v) {
            if (*isInternalUpdate || v.size() < 3) return;
            applyLocDelta(glm::vec3(v[0], v[1], v[2]));
        });
        locInput->onValueCommitted([weakScene, applyLocDelta, locSession, baselineAvgLoc, isInternalUpdate](const std::vector<float>& v) {
            if (*isInternalUpdate || v.size() < 3) return;
            glm::vec3 val(v[0], v[1], v[2]);
            applyLocDelta(val);
            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                locSession->CommitAndReset(s, "Multi-Edit Location");
                *baselineAvgLoc = val;
            }
        });

        auto applyRotDelta = [weakScene, validEntities, rotSession, baselineAvgRotDeg](const glm::vec3& deg) {
            auto s = DetailEditUtils::ResolveScene(weakScene);
            if (!s) return;
            rotSession->CaptureIfIdle(s, validEntities);
            const glm::vec3 deltaRad = glm::radians(deg - *baselineAvgRotDeg);
            auto& r = s->GetRegistry();
            for (const auto& [e, oldTc] : rotSession->Baselines) {
                if (r.valid(e) && r.all_of<TransformComponent>(e)) {
                    r.get<TransformComponent>(e).Rotation = oldTc.Rotation + deltaRad;
                    r.patch<TransformComponent>(e);
                }
            }
        };
        rotInput->onValueChanged([applyRotDelta, isInternalUpdate](const std::vector<float>& v) {
            if (*isInternalUpdate || v.size() < 3) return;
            applyRotDelta(glm::vec3(v[0], v[1], v[2]));
        });
        rotInput->onValueCommitted([weakScene, applyRotDelta, rotSession, baselineAvgRotDeg, isInternalUpdate](const std::vector<float>& v) {
            if (*isInternalUpdate || v.size() < 3) return;
            glm::vec3 deg(v[0], v[1], v[2]);
            applyRotDelta(deg);
            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                rotSession->CommitAndReset(s, "Multi-Edit Rotation");
                *baselineAvgRotDeg = deg;
            }
        });

        auto applyScaleDelta = [weakScene, validEntities, sclSession, baselineAvgScale](const glm::vec3& val) {
            auto s = DetailEditUtils::ResolveScene(weakScene);
            if (!s) return;
            sclSession->CaptureIfIdle(s, validEntities);
            const glm::vec3 delta = val - *baselineAvgScale;
            auto& r = s->GetRegistry();
            for (const auto& [e, oldTc] : sclSession->Baselines) {
                if (r.valid(e) && r.all_of<TransformComponent>(e)) {
                    r.get<TransformComponent>(e).Scale = oldTc.Scale + delta;
                    r.patch<TransformComponent>(e);
                }
            }
        };
        sclInput->onValueChanged([applyScaleDelta, isInternalUpdate](const std::vector<float>& v) {
            if (*isInternalUpdate || v.size() < 3) return;
            applyScaleDelta(glm::vec3(v[0], v[1], v[2]));
        });
        sclInput->onValueCommitted([weakScene, applyScaleDelta, sclSession, baselineAvgScale, isInternalUpdate](const std::vector<float>& v) {
            if (*isInternalUpdate || v.size() < 3) return;
            glm::vec3 val(v[0], v[1], v[2]);
            applyScaleDelta(val);
            if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                sclSession->CommitAndReset(s, "Multi-Edit Scale");
                *baselineAvgScale = val;
            }
        });

        auto resetLocMulti = [weakScene, validEntities, locInput, baselineAvgLoc, isInternalUpdate]() {
            auto s = DetailEditUtils::ResolveScene(weakScene);
            if (!s) return;
            DetailEditUtils::MultiEditSession<TransformComponent> session;
            session.CaptureIfIdle(s, validEntities);
            auto& r = s->GetRegistry();
            for (auto e : validEntities) {
                if (r.valid(e) && r.all_of<TransformComponent>(e)) {
                    r.get<TransformComponent>(e).Translation = glm::vec3(0.0f);
                    r.patch<TransformComponent>(e);
                }
            }
            session.CommitAndReset(s, "Reset Multi-Selection Location");
            *baselineAvgLoc = glm::vec3(0.0f);
            *isInternalUpdate = true;
            locInput->value({0.0f, 0.0f, 0.0f});
            *isInternalUpdate = false;
        };
        auto resetRotMulti = [weakScene, validEntities, rotInput, baselineAvgRotDeg, isInternalUpdate]() {
            auto s = DetailEditUtils::ResolveScene(weakScene);
            if (!s) return;
            DetailEditUtils::MultiEditSession<TransformComponent> session;
            session.CaptureIfIdle(s, validEntities);
            auto& r = s->GetRegistry();
            for (auto e : validEntities) {
                if (r.valid(e) && r.all_of<TransformComponent>(e)) {
                    r.get<TransformComponent>(e).Rotation = glm::vec3(0.0f);
                    r.patch<TransformComponent>(e);
                }
            }
            session.CommitAndReset(s, "Reset Multi-Selection Rotation");
            *baselineAvgRotDeg = glm::vec3(0.0f);
            *isInternalUpdate = true;
            rotInput->value({0.0f, 0.0f, 0.0f});
            *isInternalUpdate = false;
        };
        auto resetScaleMulti = [weakScene, validEntities, sclInput, baselineAvgScale, isInternalUpdate]() {
            auto s = DetailEditUtils::ResolveScene(weakScene);
            if (!s) return;
            DetailEditUtils::MultiEditSession<TransformComponent> session;
            session.CaptureIfIdle(s, validEntities);
            auto& r = s->GetRegistry();
            for (auto e : validEntities) {
                if (r.valid(e) && r.all_of<TransformComponent>(e)) {
                    r.get<TransformComponent>(e).Scale = glm::vec3(1.0f);
                    r.patch<TransformComponent>(e);
                }
            }
            session.CommitAndReset(s, "Reset Multi-Selection Scale");
            *baselineAvgScale = glm::vec3(1.0f);
            *isInternalUpdate = true;
            sclInput->value({1.0f, 1.0f, 1.0f});
            *isInternalUpdate = false;
        };

        auto makeMultiResetBtn = [](std::function<void()> onReset, const std::string& tip) {
            auto btn = SNew(SButton).padding(3, 2).widthOverride(18.0f).heightOverride(18.0f)
                .tooltip(tip)
                .content(Icon("rotate-ccw").iconSize(12).color(glm::vec4(0.95f, 0.75f, 0.20f, 1.0f)))
                .onClicked(onReset).widget;
            btn->color(glm::vec4(0.0f));
            btn->normal().color(glm::vec4(0.0f));
            btn->hovered().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.08f));
            btn->clicked().color(glm::vec4(1.0f, 1.0f, 1.0f, 0.15f));
            return btn;
        };

        auto makeMultiTransformLabel = [](const std::string& name, bool isMixed) {
            auto lbl = SNew(SLabel)
                .text(isMixed ? (name + " *") : name)
                .color(isMixed ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f) : editor::EditorColors::TextSecondary)
                .widget;
            if (isMixed) {
                lbl->tooltip("Multiple values across selected entities (Relative Delta active)");
            }
            return lbl;
        };

        auto multiContent = SNew(SVerticalBox).spacing(6);
        *multiContent
            + vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(4)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ makeMultiTransformLabel("Location", isMixedLoc) ]
                + hSlot().fill().vCenter()[locInput]
                + hSlot().autoWidth().vCenter()[makeMultiResetBtn(resetLocMulti, "Reset Location to (0, 0, 0)")]
            ]
            + vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(4)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ makeMultiTransformLabel("Rotation", isMixedRot) ]
                + hSlot().fill().vCenter()[rotInput]
                + hSlot().autoWidth().vCenter()[makeMultiResetBtn(resetRotMulti, "Reset Rotation to (0, 0, 0)")]
            ]
            + vSlot().autoHeight()[
                SNew(SHorizontalBox).spacing(4)
                + hSlot().basis(PropertyLabelWidth).vCenter()[ makeMultiTransformLabel("Scale", isMixedScale) ]
                + hSlot().fill().vCenter()[sclInput]
                + hSlot().autoWidth().vCenter()[makeMultiResetBtn(resetScaleMulti, "Reset Scale to (1, 1, 1)")]
            ];

        auto transformSection = SNew(SExpandableSection);
        transformSection->title("Transform (" + std::to_string(validEntities.size()) + " selected)")
            .expanded(true)
            .headerColor(glm::vec4{0.145f, 0.145f, 0.155f, 1.0f})
            .contentWidget(
                SNew(SBox).padding(6, 4, 4, 4)[multiContent]
            );

        *detailsContent << vSlot().autoHeight()[transformSection];
    }

    void TagCustomization::CustomizeDetails(Entity entity, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        // Tag is now edited prominently in the UE5 Actor Header banner at the top of the Details Panel
    }

    void TagCustomization::CustomizeDetailsMulti(const std::vector<entt::entity>& entities, std::shared_ptr<Scene> scene, EditorUI* editor, Ref<Engivix::UI::SVerticalBox> detailsContent) {
        using namespace Engivix::UI;
        std::weak_ptr<Scene> weakScene = scene;
        auto activeScene = DetailEditUtils::ResolveScene(weakScene);
        if (!activeScene || entities.empty()) return;

        auto& reg = activeScene->GetRegistry();
        std::vector<entt::entity> validEntities;
        for (entt::entity e : entities) {
            if (reg.valid(e) && reg.all_of<TagComponent>(e)) validEntities.push_back(e);
        }
        if (validEntities.empty()) return;

        const std::string& firstTag = reg.get<TagComponent>(validEntities.front()).Tag;
        bool isMixed = false;
        for (size_t i = 1; i < validEntities.size(); ++i) {
            if (reg.get<TagComponent>(validEntities[i]).Tag != firstTag) {
                isMixed = true;
                break;
            }
        }

        auto tagInput = SNew(SEditableText)
            .text(isMixed ? std::string("<Multiple Values>") : firstTag)
            .onTextCommitted([weakScene, validEntities](const std::string& txt) {
                if (txt == "<Multiple Values>") return;
                if (auto s = DetailEditUtils::ResolveScene(weakScene)) {
                    DetailEditUtils::MultiEditSession<TagComponent> session;
                    session.CaptureIfIdle(s, validEntities);
                    auto& r = s->GetRegistry();
                    for (entt::entity e : validEntities) {
                        if (r.valid(e) && r.all_of<TagComponent>(e)) {
                            r.get<TagComponent>(e).Tag = txt;
                            r.patch<TagComponent>(e);
                        }
                    }
                    session.CommitAndReset(s, "Multi-Edit Entity Name");
                }
            });

        auto row = SNew(SHorizontalBox).spacing(6)
            + hSlot().basis(PropertyLabelWidth).vCenter()[
                SNew(SLabel)
                    .text(isMixed ? "Tag *" : "Tag")
                    .color(isMixed ? glm::vec4(0.95f, 0.75f, 0.25f, 1.0f) : editor::EditorColors::TextSecondary)
            ]
            + hSlot().fill()[tagInput];

        *detailsContent <<
            SNew(SBorder).backgroundColor(editor::EditorColors::PanelBackground).padding(8).cornerRadius(4)
            [
                SNew(SVerticalBox).spacing(6)
                + vSlot().autoHeight()[ SNew(STextBlock).text("Tag (" + std::to_string(validEntities.size()) + " selected)").bold().fontSize(13) ]
                + vSlot().autoHeight()[ row ]
            ];
    }
}
